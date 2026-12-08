#include "WhisperTranscriber.h"
#include <QDebug>
#include <QMutexLocker>
#include <algorithm>

WhisperTranscriber::~WhisperTranscriber() {
    if (m_vadCtx) { whisper_vad_free(m_vadCtx); m_vadCtx = nullptr; }
    if (m_ctx) {whisper_free(m_ctx);m_ctx = nullptr;
    }
}

bool WhisperTranscriber::load(const QString& modelPath, const QString& vadModelPath) {
    if (m_ctx) {whisper_free(m_ctx);m_ctx = nullptr;}
    if (m_vadCtx) { whisper_vad_free(m_vadCtx); m_vadCtx = nullptr; }
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = true;

    const QByteArray modelPathUtf8 = modelPath.toUtf8();
    m_ctx = whisper_init_from_file_with_params(modelPathUtf8.constData(), cparams);
    if (!m_ctx) {
        qCritical() << "モデルの読み込みに失敗:" << modelPath;
        return false;
    }

    // whisper_full 実行中ずっと有効な領域として保持する。
    m_vadModelPath = vadModelPath.toUtf8();
    whisper_vad_context_params vparams = whisper_vad_default_context_params();
    m_vadCtx = whisper_vad_init_from_file_with_params(m_vadModelPath.constData(), vparams);
    if (!m_vadCtx) {
        qWarning() << "VADモデルの読み込みに失敗（VADなしで動作します）:" << vadModelPath;
        // VAD が無くても Whisper は動くので致命的ではない
    }

    qDebug() << "Whisperモデルの読み込みに成功しました。";
    return true;
}

QString WhisperTranscriber::transcribe(const std::vector<float>& pcmf32) {
    QMutexLocker locker(&m_mutex);
    if (!m_ctx || pcmf32.empty()) return {};

    whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    params.language = "ja";
    params.no_context = true;
    params.print_progress = false;
    params.n_threads = 4;
    params.no_timestamps = true;
    params.suppress_nst = true;
    params.suppress_blank = true;
    params.no_speech_thold = 0.6f;
    params.entropy_thold = 2.4f;
    params.logprob_thold = -1.0f;
    params.temperature = 0.0f;
    params.beam_search.beam_size = 3;

    // Silero VAD
    params.vad = true;
    params.vad_model_path = m_vadModelPath.constData();   // 元のコード
    params.vad_params.threshold = 0.5f;
    params.vad_params.min_speech_duration_ms = 250;
    params.vad_params.min_silence_duration_ms = 100;
    params.vad_params.speech_pad_ms = 30;

    if (whisper_full(m_ctx, params, pcmf32.data(),
        static_cast<int>(pcmf32.size())) != 0) {
        qWarning() << "Whisper推論に失敗しました。";
        return {};
    }

    QString text;
    const int n = whisper_full_n_segments(m_ctx);
    for (int i = 0; i < n; ++i) {
        text += QString::fromUtf8(whisper_full_get_segment_text(m_ctx, i));
    }
    return text.trimmed();
}