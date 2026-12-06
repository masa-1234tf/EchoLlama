#pragma once
#include <QByteArray>
#include <QString>
#include <vector>
#include "whisper.h"

// whisper_context �̎����� RAII �ŊǗ����A���_ API ���܂Ƃ߂�B
class WhisperTranscriber {
public:
    WhisperTranscriber() = default;
    ~WhisperTranscriber();

    WhisperTranscriber(const WhisperTranscriber&) = delete;
    WhisperTranscriber& operator=(const WhisperTranscriber&) = delete;

    bool load(const QString& modelPath, const QString& vadModelPath);
    bool isLoaded() const { return m_ctx != nullptr; }

    // pcmf32 ([-1,1] float) �� Whisper �ɓ����ĕ������Ԃ��B��Ȃ�󕶎��B
    QString transcribe(const std::vector<float>& pcmf32);

private:
    whisper_context* m_ctx = nullptr;
    // whisper_full_params.vad_model_path (const char*) �̐����ۏؗp�B
    QByteArray m_vadModelPath;
};