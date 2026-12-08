#pragma once
#include <QByteArray>
#include <QString>
#include <QByteArray>
#include <QMutex>
#include <QString>
#include <vector>
#include "whisper.h"

// whisper_context を RAII で管理する薄いラッパー。API を簡潔に扱う。
class WhisperTranscriber {
public:
    WhisperTranscriber() = default;
    ~WhisperTranscriber();

    WhisperTranscriber(const WhisperTranscriber&) = delete;
    WhisperTranscriber& operator=(const WhisperTranscriber&) = delete;

    bool load(const QString& modelPath, const QString& vadModelPath);

    // pcmf32 ([-1,1] float) を Whisper に渡して文字起こしする。空文字列を返す場合あり。
    QString transcribe(const std::vector<float>& pcmf32);

private:
    whisper_context* m_ctx = nullptr;
    whisper_vad_context* m_vadCtx = nullptr;
    // whisper_full_params.vad_model_path (const char*) として参照されるために保持。
    QByteArray m_vadModelPath;
    mutable QMutex   m_mutex;
};