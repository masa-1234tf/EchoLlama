# OllamaリアルタイムトークEchoLlana

## 概要
マイク音声を文字起こしし、OllamaのAPIを利用し解答をVOICEVOXで読み上げるリアルタイムトークアプリケーションです。

### 動作環境・前提条件
- **GPU**: NVIDIA GPU（CUDA Toolkit がインストールされていること）
    - [NVIDIA CUDA Toolkit](https://developer.nvidia.com/cuda/toolkit) のインストールが必要です。
- **Ollama**: ローカルでOllamaがインストールされ、起動していること。
    - [Ollama](https://ollama.com/)をインストールし、事前に使用したいモデルをダウンロードしてください。
    - 例: ターミナルで `ollama pull qwen2.5:7b` を実行
- **VOICEVOX**: [VOICEVOX ENGINE](https://github.com/VOICEVOX/voicevox_engine/releases) がインストールされていること。
- RTX 3070 以上のGPU（推奨）
### 使い方
1. Ollamaのモデルを選択します。
2. アプリ上で使用するマイクを選択します。
3. VOICEVOXの話者（キャラクター）を選択します。
4. マイクに向かって話しかけます。
5. 音声が認識され、Ollamaが応答を生成し、VOICEVOXが読み上げます。

### 開発者向け
ソースコードからビルドする場合は、以下の環境が必要です。
- Visual Studio 2022 (C++によるデスクトップ開発)
- CMake 3.16 以上
- Qt 6 (Core, Multimedia, LinguistTools, Svg)
- CUDA Toolkit
### Whisper.cpp の CUDA 設定

本プロジェクトは Whisper.cpp を `third_party/whisper.cpp` として取り込み、
`CMakeLists.txt` 内で以下の CUDA 設定を有効化しています。

| CMake 変数 | 設定値 | 意味 |
|---|---|---|
| `GGML_CUDA` | `ON` | Whisper.cpp の CUDA バックエンド（`ggml-cuda`）をビルド |
| `CMAKE_CUDA_ARCHITECTURES` | `86` | Compute Capability 8.6（Ampere 世代）向けにコンパイル |

```cmake
# CMakeLists.txt より抜粋
set(GGML_CUDA ON CACHE BOOL "Enable CUDA backend" FORCE)
set(CMAKE_CUDA_ARCHITECTURES 86)
add_subdirectory(third_party/whisper.cpp)
