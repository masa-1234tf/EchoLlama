#pragma once
#include <QAudioDevice>
#include <QAudioFormat>
#include <QObject>

class QAudioSource;
class QIODevice;

// デバイス入力を QAudioSource でキャプチャするクラス。
class AudioCapture {
public:
    AudioCapture() = default;
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // 標準入力からデバイスを選択する。キャンセルされた場合は null デバイスを返す。
    static QAudioDevice selectDeviceFromStdin();
    static QAudioFormat determineFormat(const QAudioDevice& device);
    static bool determineFormat(const QAudioDevice& device, QAudioFormat* outFormat);

    bool start(const QAudioDevice& device, const QAudioFormat& format,
        QObject* parent = nullptr);
    void stop();

    QIODevice* stream() const { return m_stream; }

private:
    QAudioSource* m_source = nullptr;
    QIODevice* m_stream = nullptr;
};