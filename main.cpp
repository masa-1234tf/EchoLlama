#include <QDebug>
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QProcess>
#include <QThread>
#include <QJsonArray>
#include <QStringList>
#include <iostream>
#include <string>

#include "AppConfig.h"
#include "AudioCapture.h"
#include "OllamaClient.h"
#include "SpeechPipeline.h"
#include "WhisperTranscriber.h"


//*==================================================================
// void transcriptionReady(const QString& text);にマイクから
// 入力された音声の文字列が返ってくる
//*==================================================================
// answerにOllamaの応答が返ってくる
//*==================================================================


int main(int argc, char* argv[]) {

    QCoreApplication app(argc, argv);

    // --- Ollama モデル一覧取得・選択・接続テスト ---
    OllamaClient ollama;

    qDebug() << "Ollama モデル一覧を取得中...";
    QStringList models = ollama.listModels();
    if (models.isEmpty()) {
        qWarning() << "利用可能な Ollama モデルが見つかりません。";
        qWarning() << "`ollama serve` が起動しているか、`ollama pull <model>` でモデルを取得済みか確認してください。";
        return 1;
    }

    qDebug() << "\n利用可能なモデル:";
    for (int i = 0; i < models.size(); ++i) {
        qDebug().noquote() << QString("  %1) %2").arg(i + 1).arg(models.at(i));
    }

    // --- 標準入力から番号を取得（QTextStream を使わない） ---
    qDebug() << "使用するモデルの番号を入力してください: ";
    std::cout << std::flush;

    std::string line;
    if (!std::getline(std::cin, line)) {
        qCritical() << "標準入力の読み取りに失敗しました。";
        return 1;
    }
    // 入力は UTF-8 / ロケール依存を明示的に QString 化
    const QString input = QString::fromLocal8Bit(line.c_str()).trimmed();

    bool ok = false;
    int index = input.toInt(&ok) - 1;
    if (!ok || index < 0 || index >= models.size()) {
        qCritical() << "無効な選択です。";
        return 1;
    }

    const QString selectedModel = models.at(index);
    qDebug().noquote() << QString::fromUtf8("選択されたモデル: ") << selectedModel;

    // 接続テスト
    qDebug() << "Ollama 接続テストを実行中...";
    QString error;
    if (!ollama.testConnection(selectedModel, &error)) {
        qCritical().noquote() << "Ollama 接続テストに失敗しました:" << error;
        return 1;
    }
    qDebug() << "Ollama 接続テスト成功。";

    // 1. モデルファイル確認
    QString modelError;
    if (!AppConfig::checkModelFiles(&modelError)) {
        qCritical().noquote() << modelError;
        return 1;
    }

    // 3. デバイス選択
    const QAudioDevice device = AudioCapture::selectDeviceFromStdin();
    if (device.isNull()) return 1;

    // 4. フォーマット決定
    const QAudioFormat format = AudioCapture::determineFormat(device);

    // 5. Whisper 初期化
    WhisperTranscriber transcriber;
    if (!transcriber.load(AppConfig::whisperModelPath(), AppConfig::vadModelPath()))
        return 1;

    // 7. オーディオ入力
    AudioCapture capture;
    if (!capture.start(device, format, &app)) return 1;

    // 8. パイプライン接続
    SpeechPipeline pipeline(transcriber);
    pipeline.attach(capture.stream());


    // 9. Whisper の結果を Ollama に渡す
    //    ※ transcriptionReady の発信元が transcriber の場合は &transcriber に変更
    auto busy = std::make_shared<bool>(false);

    QObject::connect(&pipeline, &SpeechPipeline::transcriptionReady,
        &app,                                       // ここは OK
        [&ollama, &selectedModel, busy, &app](const QString& text) {  // ← &app を追加、busy は値キャプチャ
            if (text.trimmed().isEmpty())
                return;

            if (*busy) {
                qDebug().noquote() << "[skip] Ollama 応答中のため無視:" << text;
                return;
            }
            *busy = true;
            qDebug().noquote() << "[Whisper] " << text;

            QNetworkReply* reply = ollama.generateAsync(selectedModel, text);

            // 内側のラムダでは app を参照している
            QObject::connect(reply, &QNetworkReply::finished, &app,   // ← ここで &app を使用
                [reply, busy]() {                                     // 内側のラムダは busy を値キャプチャ
                    // ① 先にデータを読む
                    const QByteArray data = reply->readAll();
                    const auto err = reply->error();
                    const QString errStr = reply->errorString();
                    reply->deleteLater();

                    // ② busy を解除 → 次の発話待機に復帰
                    *busy = false;

                    if (err != QNetworkReply::NoError) {
                        qWarning().noquote() << "[Ollama] エラー:" << errStr;
                        return;
                    }

                    QJsonParseError pe;
                    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
                    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
                        qWarning() << "[Ollama] 不正な JSON 応答";
                        return;
                    }
                    const QString answer = doc.object().value("response").toString();
                    qDebug().noquote() << "[Ollama] " << answer;
                    qDebug() << "→ 次の発話を待機中...";
                });
        });

    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";
    return app.exec();
}