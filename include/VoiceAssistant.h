#pragma once
#include <QObject>
#include <QString>
#include <QByteArray>

class LlamaClient;
class LlamaStreamReply;
class VoicevoxClient;
class SpeechPipeline;

class VoiceAssistant : public QObject {
    Q_OBJECT
public:
    VoiceAssistant(LlamaClient& llama,
        VoicevoxClient& voicevox,
        SpeechPipeline& pipeline,
        int speakerId,
        QObject* parent = nullptr);
    ~VoiceAssistant();

private:
    enum class State { Idle, WaitingOllama, Speaking, CoolingDown };

    void onTranscriptionReady(const QString& text);
    void onLlamaStreamReadyRead();
    void onLlamaStreamFinished();
    void onSpeakFinished();
    void onSpeakError(const QString& error);

    // ★ エラーの原因だった関数宣言（これが無いと .cpp でエラーになります）
    void checkSentenceBoundary();
    void flushSentence();
    void enqueueSentence(const QString& sentence);
    void maybeFinishSession();

    LlamaClient& m_llama;
    VoicevoxClient& m_voicevox;
    SpeechPipeline& m_pipeline;
    int m_speakerId;

    State m_state = State::Idle;

    LlamaStreamReply* m_llamaReply = nullptr;
    QByteArray m_llamaBytes;
    QString m_currentSentence;  // ★ エラーの原因だった変数

    bool m_llamaDone = false;   // ★ m_ollamaDone から変更
    bool m_speakDone = false;
    bool m_speakStartedAny = false;
    bool m_hadContent = false;
};