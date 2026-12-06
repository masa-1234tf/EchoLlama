# third_party

外部ライブラリのソースを配置するディレクトリです。
`CMakeLists.txt` で `add_subdirectory(third_party/whisper.cpp)` を呼び出しています。

## whisper.cpp の取得

以下いずれかの方法で配置してください。

### 方法 1: git submodule（推奨）

```bash
git submodule add https://github.com/ggerganov/whisper.cpp third_party/whisper.cpp
git submodule update --init --recursive

## VOICEVOX ENGINE

VOICEVOX ENGINE は**ビルド済みバイナリ**を配置します。ソースからのビルドは行いません。

### 配置場所
third_party/
└── VOICEVOX/
└── windows-directml/
├── run.exe
├── vv-engine.exe
├── resources/
└── ...（多数の DLL / モデルファイル）

`AppConfig.h` では以下のパスを既定値として参照しています。

```cpp
// src/AppConfig.h
const QString defaultPath = QCoreApplication::applicationDirPath()
    + "/VOICEVOX/windows-directml/run.exe";

    取得手順
VOICEVOX ENGINE Releases から
windows-directml 版のアーカイブ（例: voicevox_engine-windows-directml-*.7z.exe）をダウンロード

展開して third_party/VOICEVOX/windows-directml/ に配置

展開後のフォルダ構成が run.exe 直下になるよう調整してください

ビルド時に CMake の POST_BUILD で {出力ディレクトリ}/VOICEVOX/windows-directml/ へ自動コピーされます

注意: DirectML 版は DirectX 12 対応 GPU（NVIDIA / AMD / Intel の主要 GPU）で動作します。
CUDA 版・CPU 版を使いたい場合は、windows-directml の部分を該当ディレクトリ名に置き換え、
AppConfig.h の voicevoxExecutablePath() も合わせて修正してください。