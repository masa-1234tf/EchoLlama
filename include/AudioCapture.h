#pragma once
#include <QAudioDevice>
#include <QAudioFormat>
#include <QObject>

class QAudioSource;
class QIODevice;

// �f�o�C�X�I���� QAudioSource �̃��C�t�T�C�N���Ǘ��B
class AudioCapture {
public:
    AudioCapture() = default;
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // �W�����͂���Θb�I�Ƀf�o�C�X��I�ԁB�L�����Z������ null �f�o�C�X�B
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