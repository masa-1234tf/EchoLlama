# リアルタイム音声対話アプリ EchoLlama 

## 概要
マイク音声を文字起こしし、ローカルに組み込まれた `llama.cpp` を用いて回答を生成し、VOICEVOXで読み上げるリアルタイムトークアプリケーションです。
外部API（Ollama等）に依存せず、すべてローカル環境（インプロセス）で完結して動作します。

### 動作環境・前提条件
- **GPU**: NVIDIA GPU（CUDA Toolkit がインストールされていること）
    - [NVIDIA CUDA Toolkit](https://developer.nvidia.com/cuda/toolkit) のインストールが必要です。
- **Llamaモデル**: `llama.cpp` で動作する GGUF 形式のモデルファイルが必要です。
    - [Hugging Face](https://huggingface.co/models?library=gguf) などから好みのモデル（例: `Llama-3.2-3B-Instruct-Q4_K_M.gguf` や `Qwen2.5-7B-Instruct-Q4_K_M.gguf`）をダウンロードし、アプリケーションの実行ディレクトリにある `models` フォルダ内に配置してください。
- **VOICEVOX**: [VOICEVOX ENGINE](https://github.com/VOICEVOX/voicevox_engine/releases) がインストールされていること。
    - アプリ起動時に自動で起動を試みます。
- VRAM8GB以上のGPU推奨　（例　RTX3070

### 使い方
1. [リリースページからダウンロード](https://github.com/masa-1234tf/EchoLlama/archive/refs/tags/v1.0.0.zip)
2. ダウンロード解凍後[こちら](https://github.com/masa-1234tf/EchoLlama/releases/tag/v1.0.0)のページを読んで適切にファイルを配置してください。
3. アプリを起動すると、`models` フォルダ内の GGUF モデルの一覧が表示されるので、使用するモデルを選択します。
4. 使用するマイク（音声入力デバイス）を選択します。
5. VOICEVOXの話者（キャラクター）を選択します。
6. マイクに向かって話しかけます。
7. 音声が認識され、LLMが応答を生成し、VOICEVOXが読み上げます。
### 開発者向け
ソースコードからビルドする場合は、以下の環境が必要です。
- Visual Studio 2022 (C++によるデスクトップ開発)
- CMake 3.16 以上
- Qt 6 (Core, Multimedia, LinguistTools, Svg)
- CUDA Toolkit

#### ビルド手順
1. リポジトリをクローンします。`whisper.cpp` と `llama.cpp` をサブモジュールとして使用しているため、`--recursive` オプションを付けてください。
   ```bash
   git clone --recursive https://github.com/masa-1234tf/EchoLlama.git


