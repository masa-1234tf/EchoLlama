#include "VoiceAssistant.h"

#include <QDebug>
#include <QTimer>

#include "AppConfig.h"
#include "LlamaClient.h"
#include "LlamaStreamReply.h"
#include "SpeechPipeline.h"
#include "VoicevoxClient.h"

namespace {

    // 文境界として扱う文字
    bool isSentenceTerminator(QChar c) {
        return c == QChar(u'。') || c == QChar(u'！') || c == QChar(u'？')
            || c == QChar(u'!') || c == QChar(u'?');
    }

    // 句読点だけの文を弾く
    bool hasContent(const QString& s) {
        for (QChar c : s) {
            if (c.isLetterOrNumber()) return true;
        }
        return false;
    }

} // namespace

VoiceAssistant::VoiceAssistant(LlamaClient& llama,
    VoicevoxClient& voicevox,
    SpeechPipeline& pipeline,
    int speakerId,
    QObject* parent)
    : QObject(parent)
    , m_llama(llama)
    , m_voicevox(voicevox)
    , m_pipeline(pipeline)
    , m_speakerId(speakerId)
{
    connect(&m_pipeline, &SpeechPipeline::transcriptionReady,
        this, &VoiceAssistant::onTranscriptionReady);

    connect(&m_voicevox, &VoicevoxClient::speakStarted, this, [this]() {
        if (m_state == State::WaitingOllama) {
            m_state = State::Speaking;
            m_pipeline.pause();
        }
        });

    connect(&m_voicevox, &VoicevoxClient::speakFinished,
        this, &VoiceAssistant::onSpeakFinished);
    connect(&m_voicevox, &VoicevoxClient::speakError,
        this, &VoiceAssistant::onSpeakError);
}

VoiceAssistant::~VoiceAssistant()
{
    if (m_llamaReply) {
        m_llamaReply->deleteLater();
        m_llamaReply = nullptr;
    }
}

void VoiceAssistant::onTranscriptionReady(const QString& text)
{
    if (text.trimmed().isEmpty()) return;
    if (m_state != State::Idle) {
        qDebug().noquote() << "[skip]" << text;
        return;
    }

    qDebug().noquote() << "[Whisper]" << text;
    m_state = State::WaitingOllama;

    m_llamaDone = false;
    m_speakDone = false;
    m_speakStartedAny = false;
    m_hadContent = false;
    m_currentSentence.clear();
    m_llamaBytes.clear();

    const QString systemPrompt =
        QStringLiteral(
            "あなたは音声アシスタントです。以下のルールを厳守してください。\n"
            "- 回答はマークダウン（**や#、箇条書きなど）を使わず、プレーンテキストで出力する。\n"
            "- 回答は3文以内の簡潔な話し言葉で出力する。\n"
            "- 誤字を修正して回答する。");

    m_llamaReply = m_llama.generateAsync(systemPrompt, text, /*stream=*/true);

    connect(m_llamaReply, &LlamaStreamReply::readyRead,
        this, &VoiceAssistant::onLlamaStreamReadyRead);
    connect(m_llamaReply, &LlamaStreamReply::finished,
        this, &VoiceAssistant::onLlamaStreamFinished);
}

void VoiceAssistant::onLlamaStreamReadyRead()
{
    if (!m_llamaReply) return;

    const QByteArray piece = m_llamaReply->readAll();
    if (piece.isEmpty()) return;

    QString text = QString::fromUtf8(piece);
    text.replace(QChar('\n'), QChar(' '));
    text.replace(QChar('\r'), QChar(' '));

    m_currentSentence += text;
    checkSentenceBoundary();
}

// ★ processStreamLine 関数は完全に削除しました

void VoiceAssistant::checkSentenceBoundary()
{
    int start = 0;
    for (int i = 0; i < m_currentSentence.size(); ++i) {
        if (isSentenceTerminator(m_currentSentence.at(i))) {
            const QString sentence =
                m_currentSentence.mid(start, i - start + 1).trimmed();
            if (hasContent(sentence)) {
                enqueueSentence(sentence);
            }
            start = i + 1;
        }
    }
    if (start > 0) {
        m_currentSentence = m_currentSentence.mid(start);
    }
}

void VoiceAssistant::flushSentence()
{
    const QString sentence = m_currentSentence.trimmed();
    m_currentSentence.clear();
    if (hasContent(sentence)) {
        enqueueSentence(sentence);
    }
}

void VoiceAssistant::enqueueSentence(const QString& sentence)
{
    m_hadContent = true;

    if (m_speakerId < 0) {
        qDebug().noquote() << "[Assistant]" << sentence;
        return;
    }

    qDebug().noquote() << "[VOICEVOX]" << sentence;
    m_speakStartedAny = true;
    m_voicevox.speak(sentence, m_speakerId);
    if (!m_speakStartedAny) {
        if (!m_hadContent) {
            qWarning() << "[llama.cpp] 応答が空でした。";
            m_state = State::Idle;
            return;
        }
        m_state = State::CoolingDown;
        QTimer::singleShot(AppConfig::kPostSpeechCooldownMs, this, [this]() {
            if (m_state != State::CoolingDown) return;
            m_state = State::Idle;
            m_pipeline.resume();
            qDebug() << "→ 次の発話を待機中...";
            });
        return;
    }

    m_voicevox.finishInput();
    maybeFinishSession();
}

void VoiceAssistant::onLlamaStreamFinished()
{
    m_llamaDone = true;

    flushSentence();

    if (m_llamaReply) {
        m_llamaReply->deleteLater();
        m_llamaReply = nullptr;
    }

    if (!m_speakStartedAny) {
        if (!m_hadContent) {
            qWarning() << "[llama.cpp] 応答が空でした。";
            m_state = State::Idle;
            return;
        }
        m_state = State::CoolingDown;
        QTimer::singleShot(AppConfig::kPostSpeechCooldownMs, this, [this]() {
            if (m_state != State::CoolingDown) return;
            m_state = State::Idle;
            m_pipeline.resume();
            qDebug() << "→ 次の発話を待機中...";
            });
        return;
    }

    m_voicevox.finishInput();
    maybeFinishSession();
}

void VoiceAssistant::maybeFinishSession()
{
    // ★ ここを m_ollamaDone から m_llamaDone に修正しました
    if (!m_llamaDone) return;
    if (m_speakStartedAny && !m_speakDone) return;

    m_state = State::CoolingDown;
    qDebug() << QString("再生終了。残響クールダウン中(%1秒)...")
        .arg(AppConfig::kPostSpeechCooldownMs / 1000.0);

    QTimer::singleShot(AppConfig::kPostSpeechCooldownMs, this, [this]() {
        if (m_state != State::CoolingDown) return;
        m_state = State::Idle;
        m_pipeline.resume();
        qDebug() << "→ 次の発話を待機中...";
        });
}

void VoiceAssistant::onSpeakFinished()
{
    m_speakDone = true;
    maybeFinishSession();
}

void VoiceAssistant::onSpeakError(const QString& error)
{
    qWarning().noquote() << "[Voicevox] エラー:" << error;
}