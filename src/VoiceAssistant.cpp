#include "VoiceAssistant.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QTimer>

#include "AppConfig.h"
#include "OllamaClient.h"
#include "SpeechPipeline.h"
#include "VoicevoxClient.h"

VoiceAssistant::VoiceAssistant(OllamaClient& ollama,
    VoicevoxClient& voicevox,
    SpeechPipeline& pipeline,
    QString model,
    int speakerId,
    QObject* parent)
    : QObject(parent)
    , m_ollama(ollama)
    , m_voicevox(voicevox)
    , m_pipeline(pipeline)
    , m_model(std::move(model))
    , m_speakerId(speakerId)
{
    connect(&m_pipeline, &SpeechPipeline::transcriptionReady,
        this, &VoiceAssistant::onTranscriptionReady);
    connect(&m_voicevox, &VoicevoxClient::speakFinished,
        this, &VoiceAssistant::onSpeakFinished);
    connect(&m_voicevox, &VoicevoxClient::speakError,
        this, &VoiceAssistant::onSpeakError);
}

void VoiceAssistant::onTranscriptionReady(const QString& text) {
    if (text.trimmed().isEmpty()) return;

    if (m_state != State::Idle) {
        qDebug().noquote() << "[skip]" << text;
        return;
    }

    qDebug().noquote() << "[Whisper]" << text;
    m_state = State::WaitingOllama;

    QNetworkReply* reply = m_ollama.generateAsync(m_model, text);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        handleOllamaReply(reply);
        });
}

void VoiceAssistant::handleOllamaReply(QNetworkReply* reply) {
    const QByteArray data = reply->readAll();
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (err != QNetworkReply::NoError) {
        qWarning().noquote() << "[Ollama] エラー:" << errStr;
        m_state = State::Idle;
        return;
    }

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        m_state = State::Idle;
        return;
    }

    const QString answer = doc.object().value("response").toString();
    qDebug().noquote() << "[Ollama]" << answer;

    if (answer.trimmed().isEmpty()) {
        m_state = State::Idle;
        return;
    }

    m_state = State::Speaking;
    m_voicevox.speak(answer, m_speakerId);
}

void VoiceAssistant::onSpeakFinished() {
    // setSource 等に起因する不要な StoppedState を弾く
    if (m_state != State::Speaking) return;

    qDebug() << QString("再生終了。残響クールダウン中(%1秒)...")
        .arg(AppConfig::kPostSpeechCooldownMs / 1000.0);
    m_state = State::CoolingDown;

    QTimer::singleShot(AppConfig::kPostSpeechCooldownMs, this, [this]() {
        if (m_state != State::CoolingDown) return;
        m_state = State::Idle;
        qDebug() << "→ 次の発話を待機中...";
        });
}

void VoiceAssistant::onSpeakError(const QString& error) {
    qWarning().noquote() << "[Voicevox] エラー:" << error;
    if (m_state == State::Speaking || m_state == State::CoolingDown)
        m_state = State::Idle;
}