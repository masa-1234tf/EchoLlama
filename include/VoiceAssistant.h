
#pragma once
#include <QObject>
#include <QString>

class OllamaClient;
class VoicevoxClient;
class SpeechPipeline;
class QNetworkReply;

// ‰¹º”F¯¨Ollama¨VOICEVOX ‚ÌŒ‹ü‚Æó‘Ô‘JˆÚ‚ğ’S‚¤B
// ó‘Ô: Idle ¨ WaitingOllama ¨ Speaking ¨ CoolingDown ¨ Idle
class VoiceAssistant : public QObject {
    Q_OBJECT
public:
    VoiceAssistant(OllamaClient& ollama,
        VoicevoxClient& voicevox,
        SpeechPipeline& pipeline,
        QString model,
        int speakerId,
        QObject* parent = nullptr);

private:
    enum class State { Idle, WaitingOllama, Speaking, CoolingDown };

    void onTranscriptionReady(const QString& text);
    void handleOllamaReply(QNetworkReply* reply);
    void onSpeakFinished();
    void onSpeakError(const QString& error);

    OllamaClient& m_ollama;
    VoicevoxClient& m_voicevox;
    SpeechPipeline& m_pipeline;
    QString         m_model;
    int             m_speakerId;
    State           m_state = State::Idle;
};