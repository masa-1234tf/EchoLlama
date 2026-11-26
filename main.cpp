#include <QCoreApplication>
#include <QDebug>

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QProcess>
#include <QThread>

#include "include/AppConfig.h"
#include "include/AudioCapture.h"
//#include "include/OllamaClient.h" 
#include "include/SpeechPipeline.h"
#include "include/WhisperTranscriber.h"

//================================================================
// Ollama 接続テスト
//================================================================
bool testOllamaConnection(const QString & model = "qwen2.5:7b") {
    QNetworkAccessManager manager;
    const QUrl baseUrl("http://localhost:11434");

    {
        QNetworkRequest req(baseUrl.resolved(QUrl("/api/version")));
        req.setTransferTimeout(3000); // 3秒でタイムアウト

        QNetworkReply* reply = manager.get(req);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();

        if (reply->error() != QNetworkReply::NoError) {
            qWarning().noquote() << "Ollama 接続失敗:" << reply->errorString();
            reply->deleteLater();
            return false;
        }

        const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        qInfo().noquote() << "Ollama 接続OK (version:" << obj.value("version").toString() << ")";
        reply->deleteLater();
    }
    return true;
}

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
    if (device.isNull()) 
        return 1;

    // 3. フォーマット決定
    const QAudioFormat format = AudioCapture::determineFormat(device);

    // 4. Whisper 初期化
    WhisperTranscriber transcriber;
    if (!transcriber.load(AppConfig::whisperModelPath(), AppConfig::vadModelPath())) {
        return 1;
    }

    // Ollama 接続テスト（疎通確認 + 生成テスト）
    testOllamaConnection();

    // 5. オーディオ入力開始
    AudioCapture capture;
    if (!capture.start(device, format, &app)) return 1;

    // 6. パイプライン接続
    SpeechPipeline pipeline(transcriber);
    pipeline.attach(capture.stream());

    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";
    return app.exec();
}