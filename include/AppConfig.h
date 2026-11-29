#pragma once
#include <QString>

namespace AppConfig {
	QString whisperModelPath();
	QString vadModelPath();

	bool checkModelFiles(QString* errorMessage);
    inline QString voicevoxExecutablePath() {
        return qEnvironmentVariable("VOICEVOX_PATH",
            "C:/Users/Masataka/AppData/Local/Programs/VOICEVOX/VOICEVOX.exe");
    }
    inline constexpr int kVoicevoxHealthCheckMs = 1000;
    inline constexpr int kVoicevoxStartupPollMs = 1500;
    inline constexpr int kVoicevoxStartupMaxPolls = 30;
    inline constexpr int kVoicevoxStartupTimeoutMs = 5000;
    inline constexpr int kPostSpeechCooldownMs = 2000;
}
