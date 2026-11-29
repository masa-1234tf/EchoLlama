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
#include <QTimer>
#include "AppConfig.h"
#include "AudioCapture.h"
#include "OllamaClient.h"
#include "SpeechPipeline.h"
#include "WhisperTranscriber.h"
#include "VoicevoxClient.h"


//*==================================================================
// void transcriptionReady(const QString& text);にマイクから
// 入力された音声の文字列が返ってくる
//*==================================================================
// answerにOllamaの応答が返ってくる
//*==================================================================


// VOICEVOXが起動しているか確認し、なければ起動する関数
bool ensureVoicevoxRunning() {
    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl("http://localhost:50021/version"));
    QNetworkReply* reply = manager.get(request);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    timer.start(1000); // 1秒待機
    loop.exec();

    bool isRunning = (reply->error() == QNetworkReply::NoError);
    reply->deleteLater();

    if (isRunning) {
        qDebug() << "VOICEVOX ENGINEは既に起動しています。";
        return true;
    }

    qDebug() << "VOICEVOX ENGINEが起動していないため、自動起動を試みます...";

    // ※環境に合わせてパスを変更してください
	//ここはユーザーが指定できる形にするのが望ましいが、今回は簡略化のため固定パスを使用
    QString voicevoxPath = "C:/Users/Masataka/AppData/Local/Programs/VOICEVOX/VOICEVOX.exe";

    QProcess* process = new QProcess();
    process->start(voicevoxPath);

    if (!process->waitForStarted(5000)) {
        qCritical() << "VOICEVOXのプロセス起動に失敗しました。パスを確認してください:" << voicevoxPath;
        delete process;
        return false;
    }

    // エンジンがAPIリクエストを受け付けるまでポーリング（最大30秒）
    qDebug() << "VOICEVOX ENGINEの起動を待機中...";
    for (int i = 0; i < 30; ++i) {
		QThread::msleep(1500); // 1.5秒待機

        QNetworkReply* checkReply = manager.get(QNetworkRequest(QUrl("http://localhost:50021/version")));
        QEventLoop checkLoop;
        QObject::connect(checkReply, &QNetworkReply::finished, &checkLoop, &QEventLoop::quit);
        checkLoop.exec();

        if (checkReply->error() == QNetworkReply::NoError) {
            qDebug() << "VOICEVOX ENGINEの起動が完了しました。";
            checkReply->deleteLater();
            return true;
        }
        checkReply->deleteLater();
    }

    qCritical() << "VOICEVOX ENGINEの起動がタイムアウトしました。";
    return false;
}



int main(int argc, char* argv[]) {

    QCoreApplication app(argc, argv);

    //1.  --- Ollama モデル一覧取得・選択・接続テスト ---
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
    QString input = QString::fromLocal8Bit(line.c_str()).trimmed();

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

    // --- 2. VOICEVOX 話者選択 ---
    VoicevoxClient voicevox;
    qDebug() << "\nVOICEVOX 話者一覧を取得中...";
    QList<VoicevoxClient::SpeakerStyle> speakers = voicevox.listSpeakers();

    if (speakers.isEmpty()) {
        qWarning() << "利用可能なVOICEVOX話者が見つかりません。";
        qWarning() << "VOICEVOX ENGINEが起動しているか確認してください (http://localhost:50021)。";
        return 1;
    }

    qDebug() << "\n利用可能な話者:";
    for (int i = 0; i < speakers.size(); ++i) {
        qDebug().noquote() << QString("  %1) %2 - %3 (ID: %4)")
            .arg(i + 1)
            .arg(speakers.at(i).speakerName)
            .arg(speakers.at(i).styleName)
            .arg(speakers.at(i).styleId);
    }

    qDebug() << "使用する話者の番号を入力してください: ";
    std::cout << std::flush;


    if (!std::getline(std::cin, line)) {
        qCritical() << "標準入力の読み取りに失敗しました。";
        return 1;
    }
    input = QString::fromLocal8Bit(line.c_str()).trimmed();

    int speakerIndex = input.toInt(&ok) - 1;
    if (!ok || speakerIndex < 0 || speakerIndex >= speakers.size()) {
        qCritical() << "無効な選択です。";
        return 1;
    }

    const int selectedSpeakerId = speakers.at(speakerIndex).styleId;
    qDebug().noquote() << QString::fromUtf8("選択された話者: %1 %2 (ID: %3)")
        .arg(speakers.at(speakerIndex).speakerName)
        .arg(speakers.at(speakerIndex).styleName)
        .arg(selectedSpeakerId);

    // 2. モデルファイル確認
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


    
    // 9. Whisper の結果を Ollama に非同期で渡す
    auto busy = std::make_shared<bool>(false);
    auto isSpeaking = std::make_shared<bool>(false); 

    QObject::connect(&pipeline, &SpeechPipeline::transcriptionReady,
        &app,
        [&ollama, &selectedModel, &voicevox, busy, isSpeaking, &app, selectedSpeakerId](const QString& text) { // ★selectedSpeakerIdをキャプチャ
            if (text.trimmed().isEmpty()) return;

            // ★発話中、またはOllama応答中は入力を無視
            if (*busy || *isSpeaking) {
                qDebug().noquote() << "[skip] 無視:" << text;
                return;
            }
            *busy = true;
            qDebug().noquote() << "[Whisper] " << text;

            QNetworkReply* reply = ollama.generateAsync(selectedModel, text);

            QObject::connect(reply, &QNetworkReply::finished, &app,
                [reply, busy, isSpeaking, &voicevox, selectedSpeakerId]() { // ★selectedSpeakerIdをキャプチャ
                    const QByteArray data = reply->readAll();
                    const auto err = reply->error();
                    const QString errStr = reply->errorString();
                    reply->deleteLater();

                    *busy = false;

                    if (err != QNetworkReply::NoError) {
                        qWarning().noquote() << "[Ollama] エラー:" << errStr;
                        return;
                    }

                    QJsonParseError pe;
                    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
                    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return;

                    const QString answer = doc.object().value("response").toString();
                    qDebug().noquote() << "[Ollama] " << answer;

                    // ★発話開始
                    *isSpeaking = true;
                    voicevox.speak(answer, selectedSpeakerId);
                });
        });
    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";

    QObject::connect(&voicevox, &VoicevoxClient::speakFinished, &app, [isSpeaking]() {
        qDebug() << "再生終了。残響クールダウン中(2秒)...";
        // 2秒待ってから次の入力を許可する
        QTimer::singleShot(2000, [isSpeaking]() {
            *isSpeaking = false;
            qDebug() << "→ 次の発話を待機中...";
            });
        });
    return app.exec();
}