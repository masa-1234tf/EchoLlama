#pragma once
#include <QAudioDevice>
#include <QAudioFormat>
#include <QObject>

class QAudioSource;
class QIODevice;

// デバイス選択と QAudioSource のライフサイクル管理。
class AudioCapture {
public:
    AudioCapture() = default;
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // 標準入力から対話的にデバイスを選ぶ。キャンセル時は null デバイス。
    static QAudioDevice selectDeviceFromStdin();
    static QAudioFormat determineFormat(const QAudioDevice& device);

    bool start(const QAudioDevice& device, const QAudioFormat& format,
        QObject* parent = nullptr);
    void stop();

    QIODevice* stream() const { return m_stream; }

private:
    QAudioSource* m_source = nullptr;
    QIODevice* m_stream = nullptr;
};