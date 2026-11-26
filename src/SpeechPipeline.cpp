#include "../include/SpeechPipeline.h"
#include "../include/WhisperTranscriber.h"

#include <QDebug>
#include <QIODevice>

#include <cstdint>
#include <vector>

namespace {

    // Int16 LE を [-1,1] float に変換。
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

SpeechPipeline::SpeechPipeline(WhisperTranscriber& transcriber,
    int targetBufferSize, QObject* parent)
    : QObject(parent)
    , m_transcriber(transcriber)
    , m_targetBufferSize(targetBufferSize) {
}

void SpeechPipeline::attach(QIODevice* stream) {
    if (!stream) return;
    m_connection = connect(stream, &QIODevice::readyRead,
        this, &SpeechPipeline::onReadyRead);
}

void SpeechPipeline::onReadyRead() {
    auto* stream = qobject_cast<QIODevice*>(sender());
    if (!stream) return;

    m_buffer.append(stream->readAll());
    if (m_buffer.size() >= m_targetBufferSize) {
        processChunk(m_buffer);
        m_buffer.clear();
    }
}

void SpeechPipeline::processChunk(const QByteArray& buffer) {
    const auto pcmf32 = convertInt16ToFloat(buffer);
    const QString text = m_transcriber.transcribe(pcmf32);
    if (!text.isEmpty()) {
        qDebug().noquote() << "\n[文字起こし結果]:" << text;
        emit transcriptionReady(text);
    }
}
