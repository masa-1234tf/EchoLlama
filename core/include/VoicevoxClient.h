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
#include <QIODevice>
#include <QMutex>
#include <QTimer>
#include <memory>

class QAudioSink;

class AppendableSilenceDevice : public QIODevice
{
public:
    explicit AppendableSilenceDevice(QObject* parent = nullptr);
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override;

    void appendPcm(const QByteArray& pcm);
    qint64 totalRealBytesWritten() const;
    qint64 totalRealBytesServed() const;
    bool allRealDataServed() const;   

protected:
    qint64 readData(char* data, qint64 maxSize) override;
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    mutable QMutex m_mutex;
    QByteArray m_realPcm;
    qint64 m_realPcmServedPos = 0;
    qint64 m_totalRealBytesWritten = 0;
    qint64 m_totalRealBytesServed = 0;
    QByteArray m_silenceChunk;
};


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
    void cleanupSink();

    QNetworkAccessManager* m_manager;
    QAudioSink* m_audioSink = nullptr;

    QQueue<TextItem>   m_textQueue;   // テキスト待ちキュー
    QQueue<QByteArray> m_wavQueue;    // WAV 待ちキュー
    QTimer* m_pollTimer = nullptr;
    QTimer* m_fallbackTimer = nullptr;

    bool m_synthesizing = false;
    bool m_playing = false;
    bool m_inputFinished = false;
    bool m_sessionActive = false;

    const QUrl m_baseUrl{ "http://127.0.0.1:50021" };
    AppendableSilenceDevice* m_audioSource = nullptr;
    int m_sinkBufferDelayMs = 0;
};

#endif // VOICEVOXCLIENT_H