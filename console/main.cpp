#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <iostream>
#include <string>

#include "AppConfig.h"
#include "AudioCapture.h"
#include "LlamaClient.h"
#include "SpeechPipeline.h"
#include "VoiceAssistant.h"
#include "VoicevoxClient.h"
#include "WhisperTranscriber.h"

namespace {

    QString selectLlamaModel() {
        // アプリケーションディレクトリ内の models フォルダ
        QDir modelDir(QDir(QCoreApplication::applicationDirPath()).filePath("models"));

        // .gguf ファイルを検索
        QStringList filters;
        filters << "*.gguf";
        QFileInfoList files = modelDir.entryInfoList(filters, QDir::Files);

        if (files.isEmpty()) {
            qWarning() << "models フォルダ内に .gguf モデルが見つかりません。パスを入力してください: ";
            std::cout << std::flush;
            std::string line;
            if (!std::getline(std::cin, line)) return {};
            const QString path = QString::fromLocal8Bit(line.c_str()).trimmed();
            if (QFileInfo::exists(path)) return path;
            return {};
        }

        qDebug() << "\n利用可能な Llama モデル:";
        for (int i = 0; i < files.size(); ++i) {
            qDebug().noquote() << QString("  %1) %2").arg(i + 1).arg(files.at(i).fileName());
        }

        qDebug() << "使用するモデルの番号を入力してください: ";
        std::cout << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) return {};
        bool ok = false;
        const int idx = QString::fromLocal8Bit(line.c_str()).trimmed().toInt(&ok) - 1;
        if (!ok || idx < 0 || idx >= files.size()) {
            qCritical() << "無効な選択です。";
            return {};
        }
        return files.at(idx).absoluteFilePath();
    }

    int selectSpeaker(VoicevoxClient& voicevox) {
        // 話者一覧を取得
        const QList<VoicevoxClient::SpeakerStyle> speakers = voicevox.listSpeakers();
        if (speakers.isEmpty()) {
            qWarning() << "話者情報が取得できませんでした。";
            return -1;
        }

        qDebug() << "\n利用可能な VOICEVOX 話者:";
        for (int i = 0; i < speakers.size(); ++i) {
            const auto& s = speakers.at(i);
            qDebug().noquote() << QString("  %1) %2（%3, ID:%4）")
                .arg(i + 1)
                .arg(s.speakerName)
                .arg(s.styleName)
                .arg(s.styleId);
        }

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
}

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    // 1. VOICEVOX ENGINE (順番を入れ替え)
    VoicevoxClient voicevox;
    int speakerId = -1;
    if (VoicevoxClient::ensureEngineRunning()) {
        speakerId = selectSpeaker(voicevox);                // ★ 先に話者を選ぶ
        if (speakerId < 0) {
            qCritical() << "話者の選択に失敗しました。終了します。";
            return 1;
        }
        voicevox.warmup(speakerId);                         // ★ 選んだ話者で温める
    }
    else {
        qWarning() << "==================================================================";
        qWarning() << "VOICEVOX が起動していないため、音声合成なしで動作します。";
        qWarning() << "応答テキストはコンソールに表示されますが、読み上げは行われません。";
        qWarning() << "読み上げを有効にするには、VOICEVOX ENGINE を起動してください。";
        qWarning() << "==================================================================";
    }

    // 2. Whisperモデルの確認
    QString err;
    if (!AppConfig::checkModelFiles(&err)) {
        qCritical().noquote() << err;
        return 1;
    }

    // 3. 入力デバイス・フォーマット
    const QAudioDevice device = AudioCapture::selectDeviceFromStdin();
    if (device.isNull()) return 1;

    QAudioFormat format;
    if (!AudioCapture::determineFormat(device, &format))
        return 1;

    // 4. Whisper
    WhisperTranscriber transcriber;
    if (!transcriber.load(AppConfig::whisperModelPath(), AppConfig::vadModelPath()))
        return 1;

    // 5. 入力ストリーム + パイプライン
    AudioCapture capture;
    if (!capture.start(device, format, &app)) return 1;

    SpeechPipeline pipeline(transcriber);
    pipeline.attach(capture.stream());

    // 6. LlamaClient の初期化
    LlamaClient llama;
    const QString ggufPath = selectLlamaModel();
    if (ggufPath.isEmpty()) {
        qCritical() << "Llama モデルが選択されませんでした。終了します。";
        return 1;
    }
    qDebug().noquote() << "選択された Llama モデルをロード中:" << ggufPath;
    if (!llama.loadModel(ggufPath)) {
        qCritical() << "Llama モデルのロードに失敗しました。終了します。";
        return 1;
    }

    // 7. アシスタント
    VoiceAssistant assistant(llama, voicevox, pipeline, speakerId);

    if (speakerId < 0) {
        qDebug() << "\n喋ってみてください... (音声合成なしモード, Ctrl+C で終了)";
    }
    else {
        qDebug() << "\n喋ってみてください... (Ctrl+C で終了)";
    }

    return app.exec();
}