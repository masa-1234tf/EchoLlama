#pragma once
#include <QCoreApplication>
#include <QString>

namespace AppConfig {
    QString whisperModelPath();
    QString vadModelPath();

    bool checkModelFiles(QString* errorMessage);


    // ---- VOICEVOX 関連 ----
    inline QString voicevoxExecutablePath() {
        const QString defaultPath = QCoreApplication::applicationDirPath()
            + "/VOICEVOX/windows-directml/run.exe";
        return qEnvironmentVariable("VOICEVOX_PATH", defaultPath);
    }
    // VOICEVOX のヘルスチェック間隔: 1000ms = 1秒
    inline constexpr int kVoicevoxHealthCheckMs = 1000;
    // VOICEVOX 起動待ちのポーリング間隔: 1500ms = 1.5秒
    inline constexpr int kVoicevoxStartupPollMs = 1500;
    // VOICEVOX 起動待ちの最大ポーリング回数: 30回
    // 1.5秒 × 30回 = 最大約45秒待つ想定
    inline constexpr int kVoicevoxStartupMaxPolls = 30;
    // 連続発話や音声認識の誤反応を防ぐための待ち時間
    inline constexpr int kPostSpeechCooldownMs = 2000;
}