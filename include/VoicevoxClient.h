#ifndef VOICEVOXCLIENT_H
#define VOICEVOXCLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <QQueue>
#include <QBuffer>
#include <memory>
#include <QTimer>

class QAudioSink;

class VoicevoxClient : public QObject
{
    Q_OBJECT
public:
    static bool ensureEngineRunning();

    struct SpeakerStyle {
        QString speakerName;
        QString styleName;
        int styleId;
    };

    explicit VoicevoxClient(QObject* parent = nullptr);
    ~VoicevoxClient();

    QList<SpeakerStyle> listSpeakers(int timeoutMs = 5000);

    // テキストをキューに追加する。順次再生される。複数回呼ぶと順番に読み上げる。
    void speak(const QString& text, int speakerId = 1);

    // 入力終了を通知する。全キューの再生終了後に speakFinished が一度だけ発火。
    void finishInput();

    // ウォームアップ: VOICEVOX エンジン + オーディオデバイスのウォームアップ
    void warmup(int speakerId, int timeoutMs = 5000);

signals:
    void speakStarted();
    void speakFinished();
    void speakError(const QString& error);

private:
    struct TextItem {
        QString text;
        int speakerId;
    };

    void startSynthesis(const TextItem& item);
    void startPlayback(const QByteArray& wavData);
    void onPlaybackEnded();
    void pump();
    void maybeEmitFinished();

    QNetworkAccessManager* m_manager;
    QAudioSink* m_audioSink = nullptr;
    QBuffer                m_audioBuffer;   // 未使用: QMediaPlayer/tempFile 用

    QQueue<TextItem>   m_textQueue;   // テキスト待ちキュー
    QQueue<QByteArray> m_wavQueue;    // WAV 待ちキュー
    QTimer* m_pollTimer = nullptr;
    QTimer* m_fallbackTimer = nullptr;

    bool m_synthesizing = false;
    bool m_playing = false;
    bool m_inputFinished = false;
    bool m_sessionActive = false;

    const QUrl m_baseUrl{ "http://127.0.0.1:50021" };
};

#endif // VOICEVOXCLIENT_H