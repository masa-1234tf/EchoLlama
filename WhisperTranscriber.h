#pragma once
#include <QByteArray>
#include <QString>
#include <vector>
#include "whisper.h"

// whisper_context の寿命を RAII で管理し、推論 API をまとめる。
class WhisperTranscriber {
public:
    WhisperTranscriber() = default;
    ~WhisperTranscriber();

    WhisperTranscriber(const WhisperTranscriber&) = delete;
    WhisperTranscriber& operator=(const WhisperTranscriber&) = delete;

    bool load(const QString& modelPath, const QString& vadModelPath);
    bool isLoaded() const { return m_ctx != nullptr; }

    // pcmf32 ([-1,1] float) を Whisper に投げて文字列を返す。空なら空文字。
    QString transcribe(const std::vector<float>& pcmf32);

private:
    whisper_context* m_ctx = nullptr;
    // whisper_full_params.vad_model_path (const char*) の生存保証用。
    QByteArray m_vadModelPath;
};