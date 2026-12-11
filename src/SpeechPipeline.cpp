#include "SpeechPipeline.h"
#include "WhisperTranscriber.h"
#include "AppConfig.h"
#include <QDebug>
#include <QIODevice>
#include <QMetaObject>
#include <QPointer>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
    std::vector<float> convertInt16ToFloat(const QByteArray& buffer) {
        const int numSamples = buffer.size() / static_cast<int>(sizeof(int16_t));
        const int16_t* pcm = reinterpret_cast<const int16_t*>(buffer.constData());
        std::vector<float> out(static_cast<size_t>(numSamples));
        for (int i = 0; i < numSamples; ++i) {
            out[i] = static_cast<float>(pcm[i]) / 32768.0f;
        }
        return out;
    }

} // namespace

SpeechPipeline::SpeechPipeline(WhisperTranscriber& transcriber, QObject* parent)
    : QObject(parent)
    , m_transcriber(transcriber) {
}

void SpeechPipeline::attach(QIODevice* stream) {
    if (!stream) return;
    m_connection = connect(stream, &QIODevice::readyRead,
        this, &SpeechPipeline::onReadyRead);
}

void SpeechPipeline::pause() {
    m_paused = true;
    resetUtterance();
    m_buffer.clear();
}

void SpeechPipeline::resume() {
    m_paused = false;
    resetUtterance();
    m_buffer.clear();
}

void SpeechPipeline::resetUtterance() {
    m_utterance.clear();
    m_voicedMs = 0;
    m_silenceMs = 0;
}

void SpeechPipeline::onReadyRead() {
    auto* stream = qobject_cast<QIODevice*>(sender());
    if (!stream) return;

    if (m_paused) {
        stream->readAll();
        return;
    }

    m_buffer.append(stream->readAll());
    const int frameBytes = AppConfig::kAudioSampleRate * 2 * AppConfig::kSpeechFrameMs / 1000;
    while (m_buffer.size() >= frameBytes) {
        const QByteArray frame = m_buffer.left(frameBytes);
        m_buffer.remove(0, frameBytes);
        processFrame(frame);
    }
}

void SpeechPipeline::processFrame(const QByteArray& frame) {
    // --- RMS 計算 ---
    const int16_t* pcm = reinterpret_cast<const int16_t*>(frame.constData());
    const int n = frame.size() / 2;
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const double v = static_cast<double>(pcm[i]);
        sum += v * v;
    }
    const double rms = std::sqrt(sum / std::max(1, n));
    const bool voiced = rms > AppConfig::kSpeechRmsThreshold;

    if (voiced) {
        m_utterance.append(frame);
        m_voicedMs += AppConfig::kSpeechFrameMs;
        m_silenceMs = 0;
    }
    else {
        if (m_voicedMs > 0) {
            m_utterance.append(frame);
            m_silenceMs += AppConfig::kSpeechFrameMs;

            if (m_silenceMs >= AppConfig::kSpeechSilenceEndMs) {
                if (m_voicedMs >= AppConfig::kSpeechMinVoicedMs) {
                    submitUtterance();
                }
                else {
                    resetUtterance();
                }
            }
        }
    }

    const int maxUtteranceBytes = AppConfig::kAudioSampleRate * 2 * AppConfig::kSpeechMaxUtteranceMs / 1000;
    if (m_utterance.size() >= maxUtteranceBytes) {
        submitUtterance();
    }
}

void SpeechPipeline::submitUtterance() {
    if (m_utterance.isEmpty()) {
        resetUtterance();
        return;
    }

    QByteArray chunk = std::move(m_utterance);
    m_utterance.clear();
    m_voicedMs = 0;
    m_silenceMs = 0;

    QPointer<SpeechPipeline> self(this);
    WhisperTranscriber* transcriberPtr = &m_transcriber;

    QtConcurrent::run([self, transcriberPtr, chunk = std::move(chunk)]() {
        const auto pcmf32 = convertInt16ToFloat(chunk);
        const QString text = transcriberPtr->transcribe(pcmf32);
        if (text.isEmpty()) return;
        if (!self) return;   // パイプラインが破棄されていたら諦める

        QMetaObject::invokeMethod(self.data(), [self, text]() {
            if (self) emit self->transcriptionReady(text);
            }, Qt::QueuedConnection);
        });
}