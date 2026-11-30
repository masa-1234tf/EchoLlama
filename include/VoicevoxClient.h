#ifndef VOICEVOXCLIENT_H
#define VOICEVOXCLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QTemporaryFile>
#include <QUrl>
#include <QList>
#include <QString>

class VoicevoxClient : public QObject
{
    Q_OBJECT
public:
    static bool ensureEngineRunning();
    // 話者とスタイルの情報を保持する構造体
    struct SpeakerStyle {
        QString speakerName; // 例: "四国めたん"
        QString styleName;   // 例: "ノーマル"
        int styleId;         // 例: 2
    };

    explicit VoicevoxClient(QObject* parent = nullptr);
    ~VoicevoxClient();

    // 同期版: 話者一覧を取得（タイムアウト付き）
    QList<SpeakerStyle> listSpeakers(int timeoutMs = 5000);

    // 非同期版: テキストを音声合成して再生する
    void speak(const QString& text, int speakerId = 1);

signals:
    void speakStarted();
    void speakFinished();
    void speakError(const QString& error);

private slots:
    void playAudio(const QByteArray& wavData);

private:
    void synthesize(const QString& text, int speakerId);

    QNetworkAccessManager* m_manager;
    QMediaPlayer* m_player;
    QAudioOutput* m_audioOutput;
    QTemporaryFile* m_tempFile;
    const QUrl m_baseUrl{ "http://127.0.0.1:50021" };
};

#endif // VOICEVOXCLIENT_H