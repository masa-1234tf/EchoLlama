# models

Whisper.cpp が使用するモデルファイルを配置するディレクトリです。
`src/AppConfig.cpp` で以下のファイル名を参照しています。

| ファイル名 | 用途 | 取得元 |
|---|---|---|
| `ggml-large-v3-turbo.bin` | 音声認識モデル | https://huggingface.co/ggerganov/whisper.cpp |
| `ggml-silero-v5.1.2.bin` | VAD モデル | https://huggingface.co/ggml-org/whisper-vad |

### 取得例

```bash
cd models
curl -L -O https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo.bin
curl -L -O https://huggingface.co/ggml-org/whisper-vad/resolve/main/ggml-silero-v5.1.2.bin