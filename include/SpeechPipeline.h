#pragma once
#include <QByteArray>
#include <QObject>

class QIODevice;
class WhisperTranscriber;

// QIODevice から来る PCM をバッファリングし、しきい値到達で推論を回す。
class SpeechPipeline : public QObject {
    Q_OBJECT
public:
    explicit SpeechPipeline(WhisperTranscriber& transcriber,
        int targetBufferSize = 96000, // 約3秒 (16k * 2byte)
        QObject* parent = nullptr);

    void attach(QIODevice* stream);

signals:
    void transcriptionReady(const QString& text);

private slots:
    void onReadyRead();

private:
    void processChunk(const QByteArray& buffer);

    WhisperTranscriber& m_transcriber;
    int                 m_targetBufferSize;
    QByteArray          m_buffer;
    QMetaObject::Connection m_connection;
};
