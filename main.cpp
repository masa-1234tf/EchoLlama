#include <QCoreApplication>
#include <QDebug>

#include "AppConfig.h"
#include "AudioCapture.h"
#include "SpeechPipeline.h"
#include "WhisperTranscriber.h"

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    // 1. モデルファイル確認
    QString modelError;
    if (!AppConfig::checkModelFiles(&modelError)) {
        qCritical().noquote() << modelError;
        return 1;
    }

    // 2. デバイス選択
    const QAudioDevice device = AudioCapture::selectDeviceFromStdin();
    if (device.isNull()) return 1;

    // 3. フォーマット決定
    const QAudioFormat format = AudioCapture::determineFormat(device);

    // 4. Whisper 初期化
    WhisperTranscriber transcriber;
    if (!transcriber.load(AppConfig::whisperModelPath(), AppConfig::vadModelPath())) {
        return 1;
    }

    // 5. オーディオ入力開始
    AudioCapture capture;
    if (!capture.start(device, format, &app)) return 1;

    // 6. パイプライン接続
    SpeechPipeline pipeline(transcriber);
    pipeline.attach(capture.stream());

    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";
    return app.exec();
}