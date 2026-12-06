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

    // 最初の speak() で WaitingOllama → Speaking に遷移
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
    if (m_ollamaReply) {
        m_ollamaReply->abort();
        m_ollamaReply->deleteLater();
        m_ollamaReply = nullptr;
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

    m_ollamaDone = false;
    m_speakDone = false;
    m_speakStartedAny = false;
    m_hadContent = false;
    m_currentSentence.clear();
    m_ollamaBytes.clear();

    m_ollamaReply = m_ollama.generateAsync(m_model, text, /*stream=*/true);

    connect(m_ollamaReply, &QNetworkReply::readyRead,
        this, &VoiceAssistant::onOllamaStreamReadyRead);
    connect(m_ollamaReply, &QNetworkReply::finished,
        this, &VoiceAssistant::onOllamaStreamFinished);
}

void VoiceAssistant::onOllamaStreamReadyRead()
{
    if (!m_ollamaReply) return;

    m_ollamaBytes.append(m_ollamaReply->readAll());

    // NDJSON を1行ずつ処理
    int idx;
    while ((idx = m_ollamaBytes.indexOf('\n')) >= 0) {
        QByteArray line = m_ollamaBytes.left(idx);
        m_ollamaBytes.remove(0, idx + 1);
        if (line.endsWith('\r')) line.chop(1);
        processStreamLine(line);
    }
}

void VoiceAssistant::processStreamLine(const QByteArray& line)
{
    qDebug().noquote() << "[Ollama raw]" << QString::fromUtf8(line);  // ★ 一時追加
    if (line.trimmed().isEmpty()) return;

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning().noquote() << "[Ollama] 不正なJSON行:" << line;
        return;
    }

    const QJsonObject obj = doc.object();
    if (obj.value("done").toBool()) return;

    QString piece = obj.value("response").toString();
    if (piece.isEmpty()) return;

    // ★ 改行は文中に残さない（スペースに潰す）
    piece.replace(QChar('\n'), QChar(' '));
    piece.replace(QChar('\r'), QChar(' '));

    m_currentSentence += piece;
    checkSentenceBoundary();
}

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
    m_hadContent = true;                   // ← 追加: 文が来たことを記録

    if (m_speakerId < 0) {
        // 音声合成なしモード: コンソールに表示するだけ
        qDebug().noquote() << "[Assistant]" << sentence;
        return;
    }

    qDebug().noquote() << "[VOICEVOX]" << sentence;
    m_speakStartedAny = true;
    m_voicevox.speak(sentence, m_speakerId);
    if (!m_speakStartedAny) {
        if (!m_hadContent) {
            // 本当に空の応答
            qWarning() << "[Ollama] 応答が空でした。";
            m_state = State::Idle;
            return;
        }
        // 無音モードで文は来た（表示済み）→ クールダウンして次へ
        m_state = State::CoolingDown;
        QTimer::singleShot(AppConfig::kPostSpeechCooldownMs, this, [this]() {
            if (m_state != State::CoolingDown) return;
            m_state = State::Idle;
            m_pipeline.resume();   // 無音モードでは pause されていないが害なし
            qDebug() << "→ 次の発話を待機中...";
            });
        return;
    }

    // 「もう文は来ない」を通知 → キュー全消化で speakFinished が発火する
    m_voicevox.finishInput();
    maybeFinishSession();
}

void VoiceAssistant::onOllamaStreamFinished()
{
    m_ollamaDone = true;

    // 改行で終わっていない最終行を処理
    if (!m_ollamaBytes.isEmpty()) {
        const QList<QByteArray> tail = m_ollamaBytes.split('\n');
        for (const QByteArray& line : tail) {
            if (line.trimmed().isEmpty()) continue;
            processStreamLine(line);
        }
        m_ollamaBytes.clear();
    }

    // 句点で終わっていない末尾文を確定
    flushSentence();

    if (m_ollamaReply) {
        if (m_ollamaReply->error() != QNetworkReply::NoError) {
            qWarning().noquote() << "[Ollama] stream error:"
                << m_ollamaReply->errorString();
        }
        m_ollamaReply->deleteLater();
        m_ollamaReply = nullptr;
    }

    if (!m_speakStartedAny) {
        qWarning() << "[Ollama] 応答が空でした。";
        m_state = State::Idle;
        return;
    }

    // 「もう文は来ない」を通知 → キュー全消化で speakFinished が発火する
    m_voicevox.finishInput();
    maybeFinishSession();
}

void VoiceAssistant::maybeFinishSession()
{
    if (!m_ollamaDone) return;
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
    // 状態遷移は speakFinished に任せる（エラーでもキュー消化後に必ず発火する）
}