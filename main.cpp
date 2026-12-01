#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QIcon> 
#include <iostream>
#include <string>

#include "AppConfig.h"
#include "AudioCapture.h"
#include "OllamaClient.h"
#include "SpeechPipeline.h"
#include "VoiceAssistant.h"
#include "VoicevoxClient.h"
#include "WhisperTranscriber.h"

namespace {

    QString selectOllamaModel(OllamaClient& ollama) {
        const QStringList models = ollama.listModels();
        if (models.isEmpty()) {
            qWarning() << "利用可能な Ollama モデルが見つかりません。";
            return {};
        }
        qDebug() << "\n利用可能なモデル:";
        for (int i = 0; i < models.size(); ++i)
            qDebug().noquote() << QString("  %1) %2").arg(i + 1).arg(models.at(i));

        qDebug() << "使用するモデルの番号を入力してください: ";
        std::cout << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) return {};
        bool ok = false;
        const int idx = QString::fromLocal8Bit(line.c_str()).trimmed().toInt(&ok) - 1;
        if (!ok || idx < 0 || idx >= models.size()) {
            qCritical() << "無効な選択です。";
            return {};
        }
        return models.at(idx);
    }

    int selectSpeaker(VoicevoxClient& voicevox) {
        const auto speakers = voicevox.listSpeakers();
        if (speakers.isEmpty()) {
            qWarning() << "利用可能なVOICEVOX話者が見つかりません (http://localhost:50021)。";
            return -1;
        }
        qDebug() << "\n利用可能な話者:";
        for (int i = 0; i < speakers.size(); ++i)
            qDebug().noquote() << QString("  %1) %2 - %3 (ID: %4)")
            .arg(i + 1).arg(speakers.at(i).speakerName)
            .arg(speakers.at(i).styleName).arg(speakers.at(i).styleId);

        qDebug() << "使用する話者の番号を入力してください: ";
        std::cout << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) return -1;
        bool ok = false;
        const int idx = QString::fromLocal8Bit(line.c_str()).trimmed().toInt(&ok) - 1;
        if (!ok || idx < 0 || idx >= speakers.size()) {
            qCritical() << "無効な選択です。";
            return -1;
        }
        return speakers.at(idx).styleId;
    }

} // namespace

int main(int argc, char* argv[]) {
    //QIcon appIcon(":/echo_llama.ico");
    QCoreApplication app(argc, argv);

    // 0. VOICEVOX ENGINE
    if (!VoicevoxClient::ensureEngineRunning())
        qWarning() << "VOICEVOXが起動していないため、読み上げ機能が利用できません。";

    // 1. Ollama モデル選択 + 接続テスト
    OllamaClient ollama;
    const QString model = selectOllamaModel(ollama);
    if (model.isEmpty()) return 1;
    qDebug().noquote() << "選択されたモデル:" << model;

    QString err;
    if (!ollama.testConnection(model, &err)) {
        qCritical().noquote() << "Ollama 接続テスト失敗:" << err;
        return 1;
    }

    // 2. VOICEVOX 話者選択
    VoicevoxClient voicevox;
    const int speakerId = selectSpeaker(voicevox);
    if (speakerId < 0) return 1;

    // 3. モデルファイル
    if (!AppConfig::checkModelFiles(&err)) {
        qCritical().noquote() << err;
        return 1;
    }

    // 4. 入力デバイス・フォーマット
    const QAudioDevice device = AudioCapture::selectDeviceFromStdin();
    if (device.isNull()) return 1;
    const QAudioFormat format = AudioCapture::determineFormat(device);

    // 5. Whisper
    WhisperTranscriber transcriber;
    if (!transcriber.load(AppConfig::whisperModelPath(), AppConfig::vadModelPath()))
        return 1;

    // 6. 入力ストリーム + パイプライン
    AudioCapture capture;
    if (!capture.start(device, format, &app)) return 1;

    SpeechPipeline pipeline(transcriber);
    pipeline.attach(capture.stream());

    // 7. アシスタント（結線と状態管理は内部に隠蔽）
    VoiceAssistant assistant(ollama, voicevox, pipeline, model, speakerId);

    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";
    return app.exec();
}