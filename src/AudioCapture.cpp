#include "../include/AudioCapture.h"
#include <QAudioSource>
#include <QDebug>
#include <QMediaDevices>
#include <QTextStream>

AudioCapture::~AudioCapture() {
    stop();
}

QAudioDevice AudioCapture::selectDeviceFromStdin() {
    const QList<QAudioDevice> inputs = QMediaDevices::audioInputs();
    const QAudioDevice defaultDevice = QMediaDevices::defaultAudioInput();

    if (inputs.isEmpty()) {
        qCritical() << "利用可能な音声入力デバイスが見つかりません。";
        return {};
    }

    for (int i = 0; i < inputs.size(); ++i) {
        const bool isDefault = (inputs[i] == defaultDevice);
        qDebug() << i << ":" << inputs[i].description()
            << "default:" << (isDefault ? "Yes" : "No");
    }

    QTextStream qin(stdin);
    qDebug() << "使用するデバイスの番号を入力してください (0 - "
        << inputs.size() - 1 << "): ";

    bool ok = false;
    const int idx = qin.readLine().toInt(&ok);
    if (!ok || idx < 0 || idx >= inputs.size()) {
        qCritical() << "無効な番号が入力されました。";
        return {};
    }

    qDebug() << "\n【選択されたデバイス】";
    qDebug() << "番号:" << idx;
    qDebug() << "説明:" << inputs[idx].description();
    qDebug() << "ID/システム名:" << inputs[idx].id();
    return inputs[idx];
}

QAudioFormat AudioCapture::determineFormat(const QAudioDevice& device) {
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    if (!device.isFormatSupported(format)) {
        format = device.preferredFormat();
        qWarning() << "16kHz mono Int16 not supported, falling back to:" << format;
    }
    else {
        qDebug() << "指定したフォーマットはサポートされています。";
    }
    return format;
}

bool AudioCapture::start(const QAudioDevice& device, const QAudioFormat& format,
    QObject* parent) {
    if (m_source) return false;

    m_source = new QAudioSource(device, format, parent);
    m_stream = m_source->start();
    if (!m_stream) {
        qCritical() << "オーディオストリームの開始に失敗しました。";
        delete m_source;
        m_source = nullptr;
        return false;
    }
    return true;
}

void AudioCapture::stop() {
    if (m_source) {
        m_source->stop();
        delete m_source;
        m_source = nullptr;
    }
    m_stream = nullptr;
}