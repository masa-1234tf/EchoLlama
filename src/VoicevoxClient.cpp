#include "VoicevoxClient.h"
#include "AppConfig.h"
#include <QJsonParseError>
#include <QEventLoop>
#include <QTimer>
#include <QUrlQuery>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QThread>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QAudioSink>
#include <QAudioFormat>
#include <QMutexLocker>
#include <cstring>
#include <limits>

// =====================================================================
// AppendableSilenceDevice 実装（ヘッダー宣言分）
// =====================================================================

AppendableSilenceDevice::AppendableSilenceDevice(QObject* parent)
    : QIODevice(parent)
{
    m_silenceChunk = QByteArray(4096, 0);
}

qint64 AppendableSilenceDevice::bytesAvailable() const
{
    // sink に EOF を悟らせない（無音を供給し続ける）
    return std::numeric_limits<qint64>::max() / 2;
}

void AppendableSilenceDevice::appendPcm(const QByteArray& pcm)
{
    if (pcm.isEmpty()) return;
    QMutexLocker lock(&m_mutex);
    m_realPcm.append(pcm);
    m_totalRealBytesWritten += pcm.size();
}

qint64 AppendableSilenceDevice::totalRealBytesWritten() const
{
    QMutexLocker lock(&m_mutex);
    return m_totalRealBytesWritten;
}

qint64 AppendableSilenceDevice::totalRealBytesServed() const
{
    QMutexLocker lock(&m_mutex);
    return m_totalRealBytesServed;
}

bool AppendableSilenceDevice::allRealDataServed() const
{
    QMutexLocker lock(&m_mutex);
    return m_totalRealBytesServed >= m_totalRealBytesWritten;
}

qint64 AppendableSilenceDevice::readData(char* data, qint64 maxSize)
{
    QMutexLocker lock(&m_mutex);

    if (m_realPcmServedPos < m_realPcm.size()) {
        const qint64 toRead =
            qMin<qint64>(maxSize, m_realPcm.size() - m_realPcmServedPos);
        std::memcpy(data, m_realPcm.constData() + m_realPcmServedPos,
            static_cast<size_t>(toRead));
        m_realPcmServedPos += toRead;
        m_totalRealBytesServed += toRead;

        // 消費済み領域を時々トリム（長時間セッションで肥大化させない）
        if (m_realPcmServedPos > 1024 * 1024) {
            m_realPcm.remove(0, static_cast<int>(m_realPcmServedPos));
            m_realPcmServedPos = 0;
        }
        return toRead;
    }

    const qint64 toRead = qMin<qint64>(maxSize, m_silenceChunk.size());
    std::memcpy(data, m_silenceChunk.constData(), static_cast<size_t>(toRead));
    return toRead;
}

// =====================================================================
// 匿名 namespace: WAV パースのみ
// =====================================================================

namespace {

    inline bool tagMatch(const char* p, const char* tag) {
        return p[0] == tag[0] && p[1] == tag[1]
            && p[2] == tag[2] && p[3] == tag[3];
    }
    inline quint32 readLE32(const char* p) {
        return static_cast<quint8>(p[0])
            | (static_cast<quint32>(static_cast<quint8>(p[1])) << 8)
            | (static_cast<quint32>(static_cast<quint8>(p[2])) << 16)
            | (static_cast<quint32>(static_cast<quint8>(p[3])) << 24);
    }
    inline quint16 readLE16(const char* p) {
        return static_cast<quint8>(p[0])
            | (static_cast<quint16>(static_cast<quint8>(p[1])) << 8);
    }

    struct WavInfo {
        bool valid = false;
        int sampleRate = 0;
        int channels = 0;
        int bitsPerSample = 0;
        QByteArray pcmData;
    };

    WavInfo parseWav(const QByteArray& wav) {
        WavInfo info;
        if (wav.size() < 44) return info;

        const char* data = wav.constData();
        if (!tagMatch(data, "RIFF")) return info;
        if (!tagMatch(data + 8, "WAVE")) return info;

        quint64 pos = 12;
        while (pos + 8 <= static_cast<quint64>(wav.size())) {
            const char* chunkId = data + pos;
            quint32 chunkSize = readLE32(data + pos + 4);
            pos += 8;

            if (tagMatch(chunkId, "fmt ")) {
                if (pos + 16 > static_cast<quint64>(wav.size())) return info;
                const quint16 audioFormat = readLE16(data + pos);
                if (audioFormat != 1) return info; // PCM のみ
                info.channels = readLE16(data + pos + 2);
                info.sampleRate = static_cast<int>(readLE32(data + pos + 4));
                info.bitsPerSample = readLE16(data + pos + 14);
            }
            else if (tagMatch(chunkId, "data")) {
                const quint64 available = static_cast<quint64>(wav.size()) - pos;
                const quint64 toRead = qMin<quint64>(chunkSize, available);
                info.pcmData = wav.mid(static_cast<int>(pos),
                    static_cast<int>(toRead));
                info.valid = true;
                return info;
            }

            pos += chunkSize;
            if (chunkSize & 1) ++pos;
        }
        return info;
    }

} // namespace

// =====================================================================
// VoicevoxClient
// =====================================================================

VoicevoxClient::VoicevoxClient(QObject* parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
{
}

VoicevoxClient::~VoicevoxClient()
{
    if (m_pollTimer) { m_pollTimer->stop();     delete m_pollTimer;     m_pollTimer = nullptr; }
    if (m_fallbackTimer) { m_fallbackTimer->stop(); delete m_fallbackTimer; m_fallbackTimer = nullptr; }
    if (m_audioSink) {
        m_audioSink->disconnect();
        m_audioSink->stop();
        delete m_audioSink;
        m_audioSink = nullptr;
    }
    if (m_audioSource) {
        m_audioSource->close();
        delete m_audioSource;
        m_audioSource = nullptr;
    }
}

void VoicevoxClient::cleanupSink()
{
    if (m_pollTimer) {
        m_pollTimer->stop();
        m_pollTimer->deleteLater();
        m_pollTimer = nullptr;
    }
    if (m_fallbackTimer) {
        m_fallbackTimer->stop();
        m_fallbackTimer->deleteLater();
        m_fallbackTimer = nullptr;
    }
    if (m_audioSink) {
        m_audioSink->disconnect();
        m_audioSink->stop();
        m_audioSink->deleteLater();
        m_audioSink = nullptr;
    }
    if (m_audioSource) {
        m_audioSource->close();
        m_audioSource->deleteLater();
        m_audioSource = nullptr;
    }
    m_sinkBufferDelayMs = 0;
}

QList<VoicevoxClient::SpeakerStyle> VoicevoxClient::listSpeakers(int timeoutMs)
{
    QList<SpeakerStyle> result;
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/speakers")));
    QNetworkReply* reply = m_manager->get(request);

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
            const QString type = styleObj.value("type").toString();

            if (type != "talk" && type != "streaming_talk") continue;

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
    if (!m_sessionActive) {
        m_sessionActive = true;
        m_inputFinished = false;
        emit speakStarted();
    }
    m_textQueue.enqueue({ text, speakerId });
    pump();
}

void VoicevoxClient::finishInput()
{
    m_inputFinished = true;
    pump();
}

void VoicevoxClient::pump()
{
    if (!m_synthesizing && !m_textQueue.isEmpty()) {
        m_synthesizing = true;
        startSynthesis(m_textQueue.dequeue());
    }
    if (!m_playing && !m_wavQueue.isEmpty()) {
        m_playing = true;
        startPlayback(m_wavQueue.dequeue());
    }
    maybeEmitFinished();
}

void VoicevoxClient::maybeEmitFinished()
{
    if (!m_sessionActive) return;
    if (!m_inputFinished) return;
    if (m_synthesizing || m_playing) return;
    if (!m_textQueue.isEmpty() || !m_wavQueue.isEmpty()) return;

    m_sessionActive = false;
    cleanupSink();              // ★ セッション終了時のみデバイス解放
    emit speakFinished();
}

void VoicevoxClient::startSynthesis(const TextItem& item)
{
    QUrl url = m_baseUrl.resolved(QUrl("/audio_query"));
    QUrlQuery query;
    query.addQueryItem("text", item.text);
    query.addQueryItem("speaker", QString::number(item.speakerId));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QNetworkReply* reply = m_manager->post(request, QByteArray());
    const int speakerId = item.speakerId;

    connect(reply, &QNetworkReply::finished, this, [this, reply, speakerId]() {
        if (reply->error() != QNetworkReply::NoError) {
            const QString errStr = reply->errorString();
            reply->deleteLater();
            m_synthesizing = false;
            emit speakError(errStr);
            pump();
            return;
        }
        const QByteArray json = reply->readAll();
        reply->deleteLater();

        QUrl synthUrl = m_baseUrl.resolved(QUrl("/synthesis"));
        QUrlQuery synthQuery;
        synthQuery.addQueryItem("speaker", QString::number(speakerId));
        synthUrl.setQuery(synthQuery);

        QNetworkRequest synthRequest(synthUrl);
        synthRequest.setHeader(QNetworkRequest::ContentTypeHeader,
            "application/json");

        QNetworkReply* synthReply = m_manager->post(synthRequest, json);
        connect(synthReply, &QNetworkReply::finished, this, [this, synthReply]() {
            if (synthReply->error() != QNetworkReply::NoError) {
                const QString errStr = synthReply->errorString();
                synthReply->deleteLater();
                m_synthesizing = false;
                emit speakError(errStr);
                pump();
                return;
            }
            const QByteArray wavData = synthReply->readAll();
            synthReply->deleteLater();

            m_synthesizing = false;
            m_wavQueue.enqueue(wavData);
            pump();
            });
        });
}

void VoicevoxClient::startPlayback(const QByteArray& wavData)
{
    // 前回タイマの停止
    if (m_pollTimer) { m_pollTimer->stop();     m_pollTimer->deleteLater();     m_pollTimer = nullptr; }
    if (m_fallbackTimer) { m_fallbackTimer->stop(); m_fallbackTimer->deleteLater(); m_fallbackTimer = nullptr; }

    const WavInfo info = parseWav(wavData);
    if (!info.valid) { emit speakError("Invalid WAV data"); m_playing = false; pump(); return; }

    QAudioFormat format;
    format.setSampleRate(info.sampleRate);
    format.setChannelCount(info.channels);
    switch (info.bitsPerSample) {
    case  8: format.setSampleFormat(QAudioFormat::UInt8);  break;
    case 16: format.setSampleFormat(QAudioFormat::Int16);  break;
    case 32: format.setSampleFormat(QAudioFormat::Int32);  break;
    default:
        emit speakError(QString("Unsupported bitsPerSample: %1").arg(info.bitsPerSample));
        m_playing = false; pump(); return;
    }

    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) { emit speakError("No audio output device"); m_playing = false; pump(); return; }

    const qint64 bytesPerSec = format.bytesForDuration(1000000);
    const qint64 audioDurationUs = (info.pcmData.size() * 1000000LL) / bytesPerSec;

    // --- 既存 sink を再利用できるか判定 ---
    const bool formatChanged = m_audioSink
        && (m_audioSink->format().sampleRate() != format.sampleRate()
            || m_audioSink->format().channelCount() != format.channelCount()
            || m_audioSink->format().sampleFormat() != format.sampleFormat());

    qint64 baseUs = 0;   // この utterance の processedUSecs 基準値

    if (!m_audioSink || !m_audioSource || formatChanged) {
        cleanupSink();

        m_audioSink = new QAudioSink(device, format, this);
        m_audioSink->setBufferSize(
            static_cast<int>(format.bytesForDuration(30000)));

        m_audioSource = new AppendableSilenceDevice(this);
        m_audioSource->open(QIODevice::ReadOnly);
        m_audioSource->appendPcm(info.pcmData);   // 初回分

        QAudioSink* sinkCapture = m_audioSink;
        connect(m_audioSink, &QAudioSink::stateChanged, this,
            [this, sinkCapture](QAudio::State state) {
                if (m_audioSink != sinkCapture) return;
                if (state == QAudio::StoppedState
                    && m_audioSink->error() != QAudio::NoError) {
                    const auto err = m_audioSink->error();
                    qWarning() << "[Voicevox] sink error:" << static_cast<int>(err);
                    QMetaObject::invokeMethod(this, [this, err]() {
                        cleanupSink();
                        m_playing = false;
                        emit speakError(QString("Audio error: %1")
                            .arg(static_cast<int>(err)));
                        pump();
                        }, Qt::QueuedConnection);
                }
            });

        m_audioSink->start(m_audioSource);

        // ★ 実バッファ長を取得（setBufferSize はあくまで希望値）
        m_sinkBufferDelayMs =
            static_cast<int>((m_audioSink->bufferSize() * 1000LL) / bytesPerSec);
        baseUs = m_audioSink->processedUSecs();   // ~0

        qDebug() << "[Voicevox] sink created: bufferBytes ="
            << m_audioSink->bufferSize()
            << "bufferDelayMs =" << m_sinkBufferDelayMs;
    }
    else {
        // ★ 追記前に baseline をキャプチャ（重要）
        baseUs = m_audioSink->processedUSecs();
        m_audioSource->appendPcm(info.pcmData);
        qDebug() << "[Voicevox] sink reused, appended bytes ="
            << info.pcmData.size();
    }

    const qint64 bufferDelayUs = m_sinkBufferDelayMs * 1000LL;
    // 旧コードと同じ発想: 実再生時間 + 実バッファ + 余裕(150ms)
    const qint64 targetUs = baseUs + audioDurationUs + bufferDelayUs + 150000;

    qDebug() << "[Voicevox] playback: audioDurationMs =" << (audioDurationUs / 1000)
        << "baseUs =" << baseUs
        << "targetUs =" << targetUs
        << "sinkBufferDelayMs =" << m_sinkBufferDelayMs;

    // --- 完了検知: processedUSecs が target に達したら終わり ---
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(20);
    connect(m_pollTimer, &QTimer::timeout, this, [this, targetUs]() {
        if (!m_audioSink || !m_playing) {
            if (m_pollTimer) m_pollTimer->stop();
            return;
        }
        if (m_audioSink->processedUSecs() >= targetUs) {
            if (m_pollTimer) m_pollTimer->stop();
            qDebug() << "[Voicevox] playback done: processedUSecs ="
                << m_audioSink->processedUSecs()
                << "target =" << targetUs;
            onPlaybackEnded();
        }
        });
    m_pollTimer->start();

    // --- フェールセーフ ---
    const int fallbackMs =
        static_cast<int>(audioDurationUs / 1000) + m_sinkBufferDelayMs + 2000;
    m_fallbackTimer = new QTimer(this);
    m_fallbackTimer->setSingleShot(true);
    connect(m_fallbackTimer, &QTimer::timeout, this, [this, targetUs]() {
        if (!m_playing) return;
        const qint64 cur = m_audioSink ? m_audioSink->processedUSecs() : -1;
        qWarning() << "[Voicevox] fallback timeout: processedUSecs ="
            << cur << "target =" << targetUs;
        if (m_pollTimer) m_pollTimer->stop();
        onPlaybackEnded();
        });
    m_fallbackTimer->start(fallbackMs);
}

void VoicevoxClient::onPlaybackEnded()
{
    if (m_pollTimer) { m_pollTimer->stop();     m_pollTimer->deleteLater();     m_pollTimer = nullptr; }
    if (m_fallbackTimer) { m_fallbackTimer->stop(); m_fallbackTimer->deleteLater(); m_fallbackTimer = nullptr; }

    // ★ sink / source は破棄せず再利用する。無音供給を続け、次 PCM は追記のみ。
    m_playing = false;
    pump();
}

bool VoicevoxClient::ensureEngineRunning()
{
    QNetworkAccessManager manager;

    auto checkHealth = [&]() -> bool {
        QNetworkRequest request(QUrl("http://127.0.0.1:50021/version"));
        QNetworkReply* reply = manager.get(request);
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timer.start(AppConfig::kVoicevoxHealthCheckMs);
        loop.exec();

        bool ok = false;
        if (reply->isFinished()) {
            ok = (reply->error() == QNetworkReply::NoError) &&
                (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                    .toInt() == 200);
        }
        else {
            reply->abort();
        }
        reply->deleteLater();
        return ok;
        };

    if (checkHealth()) {
        qDebug() << "VOICEVOX ENGINEは既に起動しています。";
        return true;
    }

    qDebug() << "VOICEVOX ENGINEが起動していないため、自動起動を試みます...";
    const QString path = AppConfig::voicevoxExecutablePath();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        qCritical() << "VOICEVOXの実行ファイルが見つかりません:" << path;
        return false;
    }

    const QDir workingDir = QFileInfo(path).absoluteDir();
    qDebug() << "起動パス:" << path;
    qDebug() << "作業ディレクトリ:" << workingDir.absolutePath();

    QProcess* process = new QProcess();
    process->setWorkingDirectory(workingDir.absolutePath());

    QObject::connect(process, &QProcess::readyReadStandardError, [process]() {
        qDebug().noquote() << "[VOICEVOX Error]"
            << QString::fromLocal8Bit(process->readAllStandardError());
        });

    process->start(path, QStringList());
    if (!process->waitForStarted(3000)) {
        qCritical() << "プロセスの起動に失敗しました:" << process->errorString();
        delete process;
        return false;
    }

    qDebug() << "VOICEVOX ENGINEの起動を待機中...";
    for (int i = 0; i < AppConfig::kVoicevoxStartupMaxPolls; ++i) {
        QThread::msleep(AppConfig::kVoicevoxStartupPollMs);

        if (process->state() == QProcess::NotRunning) {
            qCritical() << "VOICEVOXプロセスが予期せず終了しました。コード:"
                << process->exitCode();
            qCritical().noquote() << "エラー出力:\n"
                << QString::fromLocal8Bit(process->readAllStandardError());
            delete process;
            return false;
        }
        if (checkHealth()) {
            qDebug() << "VOICEVOX ENGINEの起動が完了しました。";
            process->setParent(nullptr);
            return true;
        }
    }

    qCritical() << "VOICEVOX ENGINEの起動がタイムアウトしました。";
    process->kill();
    process->waitForFinished();
    delete process;
    return false;
}

void VoicevoxClient::warmup(int speakerId, int timeoutMs)
{
    qDebug() << "VOICEVOX 合成エンジンのウォームアップ中 (speakerId ="
        << speakerId << ")...";
    {
        QUrl url = m_baseUrl.resolved(QUrl("/audio_query"));
        QUrlQuery query;
        query.addQueryItem("text", "ウォームアップ");
        query.addQueryItem("speaker", QString::number(speakerId));
        url.setQuery(query);

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QNetworkReply* reply = m_manager->post(req, QByteArray());

        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timer.start(timeoutMs);
        loop.exec();

        bool ok = reply->isFinished()
            && reply->error() == QNetworkReply::NoError;
        if (!ok) {
            qWarning() << "  audio_query ウォームアップ失敗:" << reply->errorString();
            reply->abort();
            reply->deleteLater();
        }
        else {
            const QByteArray json = reply->readAll();
            reply->deleteLater();

            QUrl synthUrl = m_baseUrl.resolved(QUrl("/synthesis"));
            QUrlQuery sq;
            sq.addQueryItem("speaker", QString::number(speakerId));
            synthUrl.setQuery(sq);

            QNetworkRequest sreq(synthUrl);
            sreq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            QNetworkReply* sr = m_manager->post(sreq, json);

            QEventLoop loop2;
            QTimer timer2;
            timer2.setSingleShot(true);
            QObject::connect(&timer2, &QTimer::timeout, &loop2, &QEventLoop::quit);
            QObject::connect(sr, &QNetworkReply::finished, &loop2, &QEventLoop::quit);
            timer2.start(timeoutMs);
            loop2.exec();

            bool ok2 = sr->isFinished()
                && sr->error() == QNetworkReply::NoError;
            if (!ok2) {
                qWarning() << "  synthesis ウォームアップ失敗:" << sr->errorString();
                sr->abort();
            }
            else {
                sr->readAll();
                qDebug() << "  VOICEVOX 合成エンジンのウォームアップ完了";
            }
            sr->deleteLater();
        }
    }

    qDebug() << "オーディオデバイスのウォームアップ中...";
    {
        QAudioFormat format;
        format.setSampleRate(24000);
        format.setChannelCount(1);
        format.setSampleFormat(QAudioFormat::Int16);

        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull()) {
            qWarning() << "  デフォルト出力デバイスが見つかりません";
            return;
        }

        QAudioSink* sink = new QAudioSink(device, format, this);
        sink->setBufferSize(static_cast<int>(format.bytesForDuration(50000)));

        QByteArray silence(static_cast<int>(format.bytesForDuration(50000)), 0);
        QBuffer buf;
        buf.setData(silence);
        buf.open(QIODevice::ReadOnly);

        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(sink, &QAudioSink::stateChanged, &loop,
            [&loop](QAudio::State s) { if (s == QAudio::IdleState) loop.quit(); });
        timer.start(1000);

        sink->start(&buf);
        loop.exec();

        sink->disconnect();
        sink->stop();
        delete sink;

        qDebug() << "  オーディオデバイスのウォームアップ完了";
    }
}