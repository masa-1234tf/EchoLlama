#include "VoicevoxClient.h"
#include <QJsonParseError>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include <QUrlQuery>
#include <QDebug>
#include <QDir>

VoicevoxClient::VoicevoxClient(QObject* parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
    , m_player(new QMediaPlayer(this))
    , m_audioOutput(new QAudioOutput(this))
    , m_tempFile(nullptr)
{
    m_player->setAudioOutput(m_audioOutput);

    // 再生が停止したら（最後まで再生された、またはエラー等で止まった）シグナルを出す
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        if (state == QMediaPlayer::StoppedState) {
            emit speakFinished();
        }
        });
}

VoicevoxClient::~VoicevoxClient()
{
    if (m_tempFile) {
        m_tempFile->deleteLater();
    }
}

QList<VoicevoxClient::SpeakerStyle> VoicevoxClient::listSpeakers(int timeoutMs)
{
    QList<SpeakerStyle> result;
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/speakers")));
    QNetworkReply* reply = m_manager->get(request);

    // 同期的に待機（タイムアウト付き）
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    timer.start(timeoutMs);
    loop.exec();

    if (!reply->isFinished()) {
        reply->abort();
        reply->deleteLater();
        qWarning() << "VOICEVOX speakers request timed out";
        return result;
    }

    if (reply->error() != QNetworkReply::NoError) {
        qWarning() << "VOICEVOX speakers request error:" << reply->errorString();
        reply->deleteLater();
        return result;
    }

    const QByteArray data = reply->readAll();
    reply->deleteLater();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        qWarning() << "Invalid JSON from /speakers";
        return result;
    }

    const QJsonArray speakers = doc.array();
    for (const QJsonValue& speakerVal : speakers) {
        const QJsonObject speakerObj = speakerVal.toObject();
        const QString speakerName = speakerObj.value("name").toString();
        const QJsonArray styles = speakerObj.value("styles").toArray();

        for (const QJsonValue& styleVal : styles) {
            const QJsonObject styleObj = styleVal.toObject();
            const QString styleName = styleObj.value("name").toString();
            const int styleId = styleObj.value("id").toInt();
            const QString type = styleObj.value("type").toString(); // "talk", "singing_teacher" など

            // 読み上げ用途に適したスタイルのみを抽出（歌唱用などを除外）
            if (type != "talk" && type != "streaming_talk") {
                continue;
            }

            if (!speakerName.isEmpty() && !styleName.isEmpty() && styleId > 0) {
                result.append({ speakerName, styleName, styleId });
            }
        }
    }

    return result;
}

void VoicevoxClient::speak(const QString& text, int speakerId)
{
    if (text.trimmed().isEmpty()) return;
    emit speakStarted();
    synthesize(text, speakerId);
}

void VoicevoxClient::synthesize(const QString& text, int speakerId)
{
    // 1. /audio_query で音声合成用のクエリを作成
    QUrl url = m_baseUrl.resolved(QUrl("/audio_query"));
    QUrlQuery query;
    query.addQueryItem("text", text);
    query.addQueryItem("speaker", QString::number(speakerId));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    // audio_query は POST でリクエスト（bodyは空）
    QNetworkReply* reply = m_manager->post(request, QByteArray());

    connect(reply, &QNetworkReply::finished, this, [this, reply, speakerId]() {
        if (reply->error() != QNetworkReply::NoError) {
            emit speakError(reply->errorString());
            reply->deleteLater();
            return;
        }

        const QByteArray json = reply->readAll();
        reply->deleteLater();

        // 2. /synthesis で音声データ（WAV）を生成
        QUrl synthUrl = m_baseUrl.resolved(QUrl("/synthesis"));
        QUrlQuery synthQuery;
        synthQuery.addQueryItem("speaker", QString::number(speakerId));
        synthUrl.setQuery(synthQuery);

        QNetworkRequest synthRequest(synthUrl);
        synthRequest.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

        // audio_query のレスポンスJSONをそのまま body として送信
        QNetworkReply* synthReply = m_manager->post(synthRequest, json);

        connect(synthReply, &QNetworkReply::finished, this, [this, synthReply]() {
            if (synthReply->error() != QNetworkReply::NoError) {
                emit speakError(synthReply->errorString());
                synthReply->deleteLater();
                return;
            }

            const QByteArray wavData = synthReply->readAll();
            synthReply->deleteLater();

            playAudio(wavData);
            });
        });
}

void VoicevoxClient::playAudio(const QByteArray& wavData)
{
    // 前回の一時ファイルがあれば削除
    if (m_tempFile) {
        m_tempFile->deleteLater();
        m_tempFile = nullptr;
    }

    // WAVデータを一時ファイルに書き出す
    m_tempFile = new QTemporaryFile(this);
    m_tempFile->setFileTemplate(QDir::tempPath() + "/voicevox_XXXXXX.wav");

    if (!m_tempFile->open()) {
        emit speakError("Failed to create temp file for audio");
        return;
    }

    m_tempFile->write(wavData);
    m_tempFile->flush(); // バッファをディスクに書き込む
    m_tempFile->close(); // QMediaPlayerがファイルを開けるように一旦閉じる

    // 再生開始
    m_player->setSource(QUrl::fromLocalFile(m_tempFile->fileName()));
    m_player->play();
}