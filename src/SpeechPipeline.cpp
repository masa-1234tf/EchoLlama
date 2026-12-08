#include "SpeechPipeline.h"
#include "WhisperTranscriber.h"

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

    // 16kHz mono Int16 前提
    constexpr int kSampleRate = 16000;
    constexpr int kFrameMs = 20;                       // 20ms フレーム
    constexpr int kFrameBytes = kSampleRate * 2 * kFrameMs / 1000;   // 640 bytes
    constexpr int kSilenceEndMs = 300;   // この長さの無音で発話終了と判定
    constexpr int kMinVoicedMs = 400;   // これ未満の有音はノイズとして捨てる
    constexpr int kMaxUtteranceMs = 15000; // 15秒を超えたら強制確定
    constexpr int kMaxUtteranceBytes = kSampleRate * 2 * kMaxUtteranceMs / 1000;

    // Int16 RMS の閾値。マイク環境に応じて 300〜1500 で調整。
    constexpr double kRmsThreshold = 500.0;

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

    while (m_buffer.size() >= kFrameBytes) {
        const QByteArray frame = m_buffer.left(kFrameBytes);
        m_buffer.remove(0, kFrameBytes);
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
    const bool voiced = rms > kRmsThreshold;

    if (voiced) {
        m_utterance.append(frame);
        m_voicedMs += kFrameMs;
        m_silenceMs = 0;
    }
    else {
        if (m_voicedMs > 0) {
            // 発話中の無音は語尾の余韻として保持
            m_utterance.append(frame);
            m_silenceMs += kFrameMs;

            if (m_silenceMs >= kSilenceEndMs) {
                if (m_voicedMs >= kMinVoicedMs) {
                    submitUtterance();
                }
                else {
                    resetUtterance();   // 短すぎる雑音は捨てる
                }
            }
        }
        // else: 無音が継続中で発話未開始 → 何もしない
    }

    if (m_utterance.size() >= kMaxUtteranceBytes) {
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