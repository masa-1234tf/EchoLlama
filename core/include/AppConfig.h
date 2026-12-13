#pragma once
#include <QCoreApplication>
#include <QString>

namespace AppConfig {
    QString whisperModelPath();
    QString vadModelPath();
    bool checkModelFiles(QString* errorMessage);

    // ---- 共通オーディオ関連 ----
    inline constexpr int kAudioSampleRate = 16000;

    // ---- Llama 関連 ----
    inline constexpr int   kLlamaGpuLayers = 99;
    inline constexpr int   kLlamaContextSize = 4096;
    inline constexpr int   kLlamaMaxNewTokens = 70;     // 生成するトークンの上限
    inline constexpr int   kLlamaMaxHistoryTurns = 10;     // 記憶する会話の往復数(ユーザー+アシスタント)
    inline constexpr int   kLlamaTopK = 40;
    inline constexpr float kLlamaTopP = 0.9f;
    inline constexpr float kLlamaTemperature = 0.2f;

    // ---- SpeechPipeline (音声区間検出 VAD) 関連 ----
    inline constexpr int    kSpeechFrameMs = 20;       // 20ms フレーム
    inline constexpr int    kSpeechSilenceEndMs = 300;      // この長さの無音で発話終了と判定
    inline constexpr int    kSpeechMinVoicedMs = 400;      // これ未満の有音はノイズとして捨てる
    inline constexpr int    kSpeechMaxUtteranceMs = 15000;    // 15秒を超えたら強制確定
    inline constexpr double kSpeechRmsThreshold = 500.0;    // Int16 RMS の閾値 (300〜1500で調整)

    // ---- Whisper 推論関連 ----
    inline constexpr int   kWhisperThreads = 4;
    inline constexpr float kWhisperNoSpeechThold = 0.6f;
    inline constexpr float kWhisperEntropyThold = 2.4f;
    inline constexpr float kWhisperLogprobThold = -1.0f;
    inline constexpr float kWhisperTemperature = 0.0f;
    inline constexpr int   kWhisperBeamSize = 3;

    // ---- Whisper VAD パラメータ ----
    inline constexpr float kWhisperVadThreshold = 0.5f;
    inline constexpr int   kWhisperVadMinSpeechMs = 250;
    inline constexpr int   kWhisperVadMinSilenceMs = 100;
    inline constexpr int   kWhisperVadSpeechPadMs = 30;

    // ---- VOICEVOX 関連 ----
    inline QString voicevoxExecutablePath() {
        const QString defaultPath = QCoreApplication::applicationDirPath()
            + "/VOICEVOX/windows-directml/run.exe";
        return qEnvironmentVariable("VOICEVOX_PATH", defaultPath);
    }
    inline constexpr int kVoicevoxHealthCheckMs = 1000;
    inline constexpr int kVoicevoxStartupPollMs = 1500;
    inline constexpr int kVoicevoxStartupMaxPolls = 30;
    inline constexpr int kVoicevoxBufferMarginMs = 150;   // 再生完了判定の余裕(ms)
    inline constexpr int kPostSpeechCooldownMs = 2000;
}