#include "AppConfig.h"
#include "LlamaClient.h"
#include "LlamaStreamReply.h"
#include "SpeechPipeline.h"
#include "VoicevoxClient.h"
#include "VoiceAssistant.h"

#include <QDebug>
#include <QTimer>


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
    m_utf8Pending.clear();      // ★ 保留バッファをクリア
    m_currentSentence.clear();  // ★ 現在の文バッファをクリア

    const QString systemPrompt =
        QStringLiteral(
            "あなたは日本語を話す音声アシスタントです。\n"
            "以下のルールを絶対に守ってください。\n"
            "- 必ず日本語（ひらがな、カタカナ、漢字）のみで回答すること。\n"
            "- 絶対に韓国語（ハングル）、中国語（簡体字・繁体字）を使用しないこと。\n"
            "- 回答はマークダウン（**や#、箇条書きなど）を使わず、プレーンテキストで出力すること。\n"
            "- 回答は3文以内の簡潔な話し言葉で出力すること。\n"
            "- 誤字を修正して回答すること。");

    m_llamaReply = m_llama.generateAsync(systemPrompt, text, /*stream=*/true);

    connect(m_llamaReply, &LlamaStreamReply::readyRead,
        this, &VoiceAssistant::onLlamaStreamReadyRead);
    connect(m_llamaReply, &LlamaStreamReply::finished,
        this, &VoiceAssistant::onLlamaStreamFinished);
}


void VoiceAssistant::onLlamaStreamReadyRead()
{
    


    if (!m_llamaReply) return;

    QByteArray rawData = m_llamaReply->readAll();
    // ★追加：LlamaClientから届いた生のバイト列を16進数で出力
    qDebug() << "[VoiceAssistant] received raw bytes:" << rawData.toHex();

    m_utf8Pending.append(rawData);

    // --- 完全な UTF-8 シーケンスだけ切り出す ---
    qsizetype safeEnd = 0;
    qsizetype i = 0;
    while (i < m_utf8Pending.size()) {
        const unsigned char c = static_cast<unsigned char>(m_utf8Pending[i]);
        qsizetype len = 1;
        if (c < 0x80)               len = 1;
        else if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        else                         len = 1;   // 不正バイト

        if (i + len > m_utf8Pending.size()) break;   // 途中で切れている → 保留
        i += len;
        safeEnd = i;
    }

    if (safeEnd == 0) return;

    const QByteArray complete = m_utf8Pending.left(safeEnd);
    m_utf8Pending = m_utf8Pending.mid(safeEnd);

    QString text = QString::fromUtf8(complete);

    text.replace(QChar('\n'), QChar(' '));
    text.replace(QChar('\r'), QChar(' '));

    // 特殊トークン文字列が漏れ出した場合のフィルター
    text.remove("<end_of_turn>");
    text.remove("<start_of_turn>");
    text.remove("<eos>");
    text.remove("<bos>");
    text.remove("<|im_end|>");
    text.remove("<|im_start|>");

    m_currentSentence += text;
    checkSentenceBoundary();
    qDebug().noquote() << "[VoiceAssistant] decoded text:" << text;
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
    QString clean = sentence;
    clean.remove("<|im_end|>");
    clean.remove("|im_end|");
    clean.remove("<|im_start|>");
    clean.remove("<end_of_turn>");
    clean.remove("<start_of_turn>");
    clean = clean.trimmed();

    if (!hasContent(clean)) return;

    m_hadContent = true;

    if (m_speakerId < 0) {
        qDebug().noquote() << "[Assistant]" << clean;
        return;
    }

    qDebug().noquote() << "[VOICEVOX]" << clean;
    m_speakStartedAny = true;
    m_voicevox.speak(clean, m_speakerId);
}

// ★ 消えていた onLlamaStreamFinished を復元し、保留分のフラッシュをここで行う
void VoiceAssistant::onLlamaStreamFinished()
{
    m_llamaDone = true;

    // 生成終了時に不完全な UTF-8 が残っていたら、置換文字として確定させる
    if (!m_utf8Pending.isEmpty()) {
        m_currentSentence += QString::fromUtf8(m_utf8Pending);
        m_utf8Pending.clear();
    }

    // 残っている文（句点未満で終わった分）を enqueue
    flushSentence();

    if (m_llamaReply) {
        m_llamaReply->deleteLater();
        m_llamaReply = nullptr;
    }

    // LLM の生成が完全に終わったので入力終了を宣言
    m_voicevox.finishInput();

    if (!m_speakStartedAny) {
        if (!m_hadContent) {
            qWarning() << "[llama.cpp] 応答が空でした。";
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

    maybeFinishSession();
}

void VoiceAssistant::maybeFinishSession()
{
    if (!m_llamaDone) return;
    if (m_speakStartedAny && !m_speakDone) return;

    // ★ ここには UTF-8 フラッシュ処理は不要（onLlamaStreamFinished に移動したため）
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