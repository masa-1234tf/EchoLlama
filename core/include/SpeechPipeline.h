#pragma once
#include <QByteArray>
#include <QObject>

class QIODevice;
class WhisperTranscriber;

class SpeechPipeline : public QObject {
    Q_OBJECT
public:
    explicit SpeechPipeline(WhisperTranscriber& transcriber,
        QObject* parent = nullptr);

    void attach(QIODevice* stream);
    void pause();
    void resume();
    bool isPaused() const { return m_paused; }

signals:
    void transcriptionReady(const QString& text);

private slots:
    void onReadyRead();

private:
    void processFrame(const QByteArray& frame);
    void submitUtterance();
    void resetUtterance();

    WhisperTranscriber& m_transcriber;

    QByteArray m_buffer;      // 20ms フレームに切り出す作業バッファ
    QByteArray m_utterance;   // 現在の発話バッファ

    int  m_voicedMs = 0;
    int  m_silenceMs = 0;

    QMetaObject::Connection m_connection;
    bool m_paused = false;
};