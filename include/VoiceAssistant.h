#pragma once
#include <QObject>
#include <QString>
#include <QByteArray>

class OllamaClient;
class VoicevoxClient;
class SpeechPipeline;
class QNetworkReply;

class VoiceAssistant : public QObject {
    Q_OBJECT
public:
    VoiceAssistant(OllamaClient& ollama,
        VoicevoxClient& voicevox,
        SpeechPipeline& pipeline,
        QString model,
        int speakerId,
        QObject* parent = nullptr);
    ~VoiceAssistant();

private:
    enum class State { Idle, WaitingOllama, Speaking, CoolingDown };

    void onTranscriptionReady(const QString& text);
    void onOllamaStreamReadyRead();
    void onOllamaStreamFinished();
    void onSpeakFinished();
    void onSpeakError(const QString& error);

    void processStreamLine(const QByteArray& line);
    void checkSentenceBoundary();
    void flushSentence();
    void enqueueSentence(const QString& sentence);
    void maybeFinishSession();

    OllamaClient& m_ollama;
    VoicevoxClient& m_voicevox;
    SpeechPipeline& m_pipeline;
    QString         m_model;
    int             m_speakerId;
    State           m_state = State::Idle;

    QNetworkReply* m_ollamaReply = nullptr;
    QByteArray     m_ollamaBytes;
    QString        m_currentSentence;

    bool           m_ollamaDone = false;
    bool           m_speakDone = false;
    bool           m_speakStartedAny = false;
    bool           m_hadContent = false;
};