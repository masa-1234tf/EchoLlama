#pragma once
#include <QCoreApplication>
#include <QString>

namespace AppConfig {
    QString whisperModelPath();
    QString vadModelPath();

    bool checkModelFiles(QString* errorMessage);
    // ---- Ollama  ----
    inline QString ollamaExecutablePath() {
        return qEnvironmentVariable("OLLAMA_PATH", "ollama");
    }
    inline constexpr int kOllamaHealthCheckMs = 1000;
    inline constexpr int kOllamaStartupPollMs = 1000;
    inline constexpr int kOllamaStartupMaxPolls = 30;
    inline constexpr int kOllamaConnectionTestTimeout = 30000;
    inline constexpr int kOllamaRetryCount = 3;
    inline constexpr int kOllamaRetryBaseDelayMs = 1500;
    inline constexpr int kOllamaKeepAliveMinutes = 30;

    // ---- VOICEVOX �֘A
    inline QString voicevoxExecutablePath() {
        const QString defaultPath = QCoreApplication::applicationDirPath()
            + "/VOICEVOX/windows-directml/run.exe";
        return qEnvironmentVariable("VOICEVOX_PATH", defaultPath);
    }
    inline constexpr int kVoicevoxHealthCheckMs = 1000;
    inline constexpr int kVoicevoxStartupPollMs = 1500;
    inline constexpr int kVoicevoxStartupMaxPolls = 30;
    inline constexpr int kVoicevoxStartupTimeoutMs = 5000;
    inline constexpr int kPostSpeechCooldownMs = 2000;
}