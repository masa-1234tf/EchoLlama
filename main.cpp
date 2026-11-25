#include <QCoreApplication>
#include <QMediaDevices>
#include <QAudioSource>
#include <QAudioDevice>
#include <QFile>
#include <QDebug>
#include <QDir>
#include <QTextStream>
#include <vector>
#include <cmath>
#include "whisper.h"

// ========================================================================
// 1. 音声入力デバイスの選択
// ========================================================================
QAudioDevice selectAudioDevice() {
    const QList<QAudioDevice> inputs = QMediaDevices::audioInputs();
    QAudioDevice defaultDevice = QMediaDevices::defaultAudioInput();

    if (inputs.isEmpty()) {
        qCritical() << "利用可能な音声入力デバイスが見つかりません。";
        return QAudioDevice();
    }

    for (int i = 0; i < inputs.size(); ++i) {
        bool isDefault = (inputs[i] == defaultDevice);
        qDebug() << i << ":" << inputs[i].description() << "default:" << (isDefault ? "Yes" : "No");
    }

    QTextStream qin(stdin);
    qDebug() << "使用するデバイスの番号を入力してください (0 - " << inputs.size() - 1 << "): ";
    QString inputStr = qin.readLine();

    bool ok = false;
    int selectedIndex = inputStr.toInt(&ok);
    if (!ok || selectedIndex < 0 || selectedIndex >= inputs.size()) {
        qCritical() << "無効な番号が入力されました。";
        return QAudioDevice();
    }

    QAudioDevice selectedDevice = inputs[selectedIndex];
    qDebug() << "\n【選択されたデバイス】";
    qDebug() << "番号:" << selectedIndex;
    qDebug() << "説明:" << selectedDevice.description();
    qDebug() << "ID/システム名:" << selectedDevice.id();
    return selectedDevice;
}

// ========================================================================
// 2. オーディオフォーマットの決定
// ========================================================================
QAudioFormat determineAudioFormat(const QAudioDevice& device) {
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    if (!device.isFormatSupported(format)) {
        format = device.preferredFormat();
        qWarning() << "16kHz mono Int16 not supported, falling back to:" << format;
    }
    else {
        qDebug() << "指定したフォーマットはサポートされています。";
    }
    return format;
}

// ========================================================================
// 3. モデルパス
// ========================================================================
QString getModelPath() {
    return QDir(QCoreApplication::applicationDirPath())
        .filePath("models/ggml-large-v3-turbo.bin");
}

QString getVadModelPath() {
    return QDir(QCoreApplication::applicationDirPath())
        .filePath("models/ggml-silero-v5.1.2.bin");
}

// ========================================================================
// 4. Whisperモデルの初期化
// ========================================================================
whisper_context* initWhisperContext(const QString& modelPath) {
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = true;
    whisper_context* ctx = whisper_init_from_file_with_params(
        modelPath.toUtf8().constData(), cparams);
    if (!ctx) {
        qCritical() << "モデルの読み込みに失敗:" << modelPath;
    }
    else {
        qDebug() << "Whisperモデルの読み込みに成功しました。";
    }
    return ctx;
}

// ========================================================================
// 5. オーディオソースの生成と開始
// ========================================================================
QAudioSource* createAudioSource(const QAudioDevice& device,
    const QAudioFormat& format,
    QObject* parent,
    QIODevice** outStream) {
    QAudioSource* source = new QAudioSource(device, format, parent);
    QIODevice* stream = source->start();
    if (!stream) {
        qCritical() << "オーディオストリームの開始に失敗しました。";
        delete source;
        if (outStream) *outStream = nullptr;
        return nullptr;
    }
    if (outStream) *outStream = stream;
    return source;
}

// ========================================================================
// 6. Int16 → float 変換
// ========================================================================
std::vector<float> convertToFloat(const QByteArray& buffer) {
    const int numSamples = buffer.size() / sizeof(int16_t);
    const int16_t* pcmData = reinterpret_cast<const int16_t*>(buffer.constData());
    std::vector<float> pcmf32(numSamples);
    for (int i = 0; i < numSamples; ++i) {
        pcmf32[i] = static_cast<float>(pcmData[i]) / 32768.0f;
    }
    return pcmf32;
}

// ========================================================================
// 7. Whisperによる推論とテキスト抽出（Silero VAD 有効）
// ========================================================================
QString transcribeAudio(whisper_context* ctx, const std::vector<float>& pcmf32) {
    whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    params.language = "ja";
    params.no_context = true;
    params.print_progress = false;
    params.n_threads = 4;
    params.no_timestamps = true;
    params.suppress_nst = true;
    params.suppress_blank = true;
    params.no_speech_thold = 0.6f;
    params.entropy_thold = 2.4f;
    params.logprob_thold = -1.0f;
    params.temperature = 0.0f;

    // ---- Silero VAD の有効化 ----
    // vad_model_path は const char* を保持する。
    // QByteArray の一時オブジェクトの constData() を渡すと、
    // フルエクスプレッション終了時に解放されダングリングポインタになる。
    // static にして whisper_full 実行中ずっと有効な領域を指すようにする。
    static const QByteArray vadModelPath = getVadModelPath().toUtf8();
    params.vad = true;
    params.vad_model_path = vadModelPath.constData();

    params.vad_params.threshold = 0.5f;   // 音声確率のしきい値
    params.vad_params.min_speech_duration_ms = 250;    // 最小音声区間長
    params.vad_params.min_silence_duration_ms = 100;    // 音声分割の無音長
    params.vad_params.speech_pad_ms = 30;     // 前後のパディング

    if (whisper_full(ctx, params, pcmf32.data(), pcmf32.size()) != 0) {
        qWarning() << "Whisper推論に失敗しました。";
        return QString();
    }

    const int n_segments = whisper_full_n_segments(ctx);
    QString recognizedText;
    for (int i = 0; i < n_segments; ++i) {
        recognizedText += QString::fromUtf8(whisper_full_get_segment_text(ctx, i));
    }
    return recognizedText.trimmed();
}

// ========================================================================
// 8. 1チャンク分の処理（変換 → 推論 → 出力）
//    VAD は Whisper 側で実行されるため、RMS ベースの事前判定は不要。
// ========================================================================
void processAudioChunk(const QByteArray& buffer, whisper_context* ctx) {
    std::vector<float> pcmf32 = convertToFloat(buffer);
    QString recognizedText = transcribeAudio(ctx, pcmf32);
    if (!recognizedText.isEmpty()) {
        qDebug().noquote() << "\n[文字起こし結果]:" << recognizedText;
    }
}

// ========================================================================
// 9. オーディオストリームの処理接続
// ========================================================================
void setupAudioProcessing(QIODevice* audioStream, whisper_context* ctx) {
    const int targetBufferSize = 96000; // 約3秒分 (16kHz * 2bytes)
    auto* audioBuffer = new QByteArray();

    QObject::connect(audioStream, &QIODevice::readyRead,
        [audioStream, audioBuffer, targetBufferSize, ctx]() {
            audioBuffer->append(audioStream->readAll());
            if (audioBuffer->size() >= targetBufferSize) {
                processAudioChunk(*audioBuffer, ctx);
                audioBuffer->clear();
            }
        });

    QObject::connect(audioStream, &QObject::destroyed,
        [audioBuffer]() { delete audioBuffer; });
}

// ========================================================================
// メイン関数
// ========================================================================
int main(int argc, char* argv[])
{
    QCoreApplication a(argc, argv);

    // 1. デバイス選択
    QAudioDevice selectedDevice = selectAudioDevice();
    if (selectedDevice.isNull()) return 1;

    // 2. フォーマット決定
    QAudioFormat format = determineAudioFormat(selectedDevice);

    // 3. モデルファイルの存在チェック
    if (!QFile::exists(getModelPath())) {
        qCritical() << "Whisperモデルが見つかりません:" << getModelPath();
        return 1;
    }
    if (!QFile::exists(getVadModelPath())) {
        qCritical() << "VADモデルが見つかりません:" << getVadModelPath();
        return 1;
    }

    // 4. Whisperモデル初期化
    whisper_context* ctx = initWhisperContext(getModelPath());
    if (!ctx) return 1;

    // 5. オーディオ入力開始
    QIODevice* audioStream = nullptr;
    QAudioSource* audioSource = createAudioSource(selectedDevice, format, &a, &audioStream);
    if (!audioSource) {
        whisper_free(ctx);
        return 1;
    }

    // 6. コールバック設定
    setupAudioProcessing(audioStream, ctx);

    qDebug() << "\n喋ってみてください... (Ctrl+Cで終了)";
    int ret = a.exec();

    whisper_free(ctx);
    return ret;
}