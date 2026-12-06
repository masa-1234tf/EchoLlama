#pragma once
#include <QCoreApplication>
#include <QString>

namespace AppConfig {
    QString whisperModelPath();
    QString vadModelPath();

    bool checkModelFiles(QString* errorMessage);
    // ---- Ollama 関連 ----
    inline QString ollamaExecutablePath() {
        return qEnvironmentVariable("OLLAMA_PATH", "ollama");
    }

    // Ollama のヘルスチェック間隔: 1000ms = 1秒
    inline constexpr int kOllamaHealthCheckMs = 1000;
    // Ollama 起動待ちのポーリング間隔: 1000ms = 1秒
    inline constexpr int kOllamaStartupPollMs = 1000;
    // Ollama 起動待ちの最大ポーリング回数: 30回
    // 1秒 × 30回 = 最大約30秒待つ想定
    inline constexpr int kOllamaStartupMaxPolls = 30;
    // Ollama 接続テストのタイムアウト: 30000ms = 30秒
    inline constexpr int kOllamaConnectionTestTimeout = 30000;
    // Ollama 接続失敗時のリトライ回数: 3回
    inline constexpr int kOllamaRetryCount = 3;
    // Ollama リトライ時の基本待機時間: 1500ms = 1.5秒
    // リトライごとに遅延を増やす場合の基準値
    inline constexpr int kOllamaRetryBaseDelayMs = 1500;
    // Ollama のモデルをメモリに保持する時間: 30分
    inline constexpr int kOllamaKeepAliveMinutes = 30;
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
    // VOICEVOX 起動確認・接続時のタイムアウト: 5000ms = 5秒
    inline constexpr int kVoicevoxStartupTimeoutMs = 5000;
    // 発話終了後のクールダウン時間: 2000ms = 2秒
    // 連続発話や音声認識の誤反応を防ぐための待ち時間
    inline constexpr int kPostSpeechCooldownMs = 2000;
}