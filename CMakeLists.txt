#TOP
cmake_minimum_required(VERSION 3.16)

project(EchoLlama LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Qt の検出（Qt6 優先、Qt5 フォールバック） ---
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core LinguistTools Multimedia Svg)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core LinguistTools Multimedia Svg)

# --- CUDA設定 ---
set(GGML_CUDA ON CACHE BOOL "Enable CUDA backend" FORCE)
set(CMAKE_CUDA_ARCHITECTURES 86)
# --- llama.cpp をサブディレクトリとして取り込む ---
add_subdirectory(third_party/llama.cpp)
# --- whisper.cpp ---
add_subdirectory(third_party/whisper.cpp)
# --- 翻訳ファイル ---
set(TS_FILES EchoLlama_ja_JP.ts)
# VOICEVOXのコピー元とコピー先のディレクトリを設定
set(VOICEVOX_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/VOICEVOX/windows-directml")
set(VOICEVOX_DST_DIR "$<TARGET_FILE_DIR:EchoLlama>/VOICEVOX/windows-directml")
set(LLAMA_LLAMAFILE OFF CACHE BOOL "Disable llamafile SGEMM" FORCE)

# --- 実行ファイル ---
add_executable(EchoLlama
    console/main.cpp

    core/src/AppConfig.cpp
    core/src/WhisperTranscriber.cpp
    core/include/WhisperTranscriber.h
    core/include/AudioCapture.h
    core/src/AudioCapture.cpp
    core/include/SpeechPipeline.h
    core/src/SpeechPipeline.cpp
    core/include/LlamaClient.h
    core/src/LlamaClient.cpp
    core/include/VoicevoxClient.h
    core/src/VoicevoxClient.cpp
    core/include/VoiceAssistant.h
    core/src/VoiceAssistant.cpp
    core/include/LlamaStreamReply.h
)

target_link_libraries(EchoLlama PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Multimedia
    whisper
    llama
)

if (MSVC)
    add_compile_options(/utf-8)
endif()

# --- 翻訳の生成 ---
if(COMMAND qt_add_translations)
    qt_add_translations(EchoLlama TS_FILES ${TS_FILES})
elseif(COMMAND qt_create_translation)
    qt_create_translation(QM_FILES ${CMAKE_SOURCE_DIR} ${TS_FILES})
    add_dependencies(EchoLlama ${QM_FILES})
elseif(COMMAND qt5_create_translation)
    qt5_create_translation(QM_FILES ${CMAKE_SOURCE_DIR} ${TS_FILES})
    add_dependencies(EchoLlama ${QM_FILES})
endif()

# --- インストール ---
include(GNUInstallDirs)

# ★ ヘッダーファイルの検索パスを core/include に変更
target_include_directories(EchoLlama PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)

install(TARGETS EchoLlama
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# whisper.cpp のビルドディレクトリから DLL を探してコピーする
add_custom_command(TARGET EchoLlama POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:EchoLlama>/models"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-large-v3-turbo-q5_0.bin"
        "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-silero-v5.1.2.bin"
        "$<TARGET_FILE_DIR:EchoLlama>/models/"
    COMMENT "Copying required model files to output directory"
)

if (MSVC)
    add_compile_options(/utf-8 /source-charset:utf-8 /execution-charset:utf-8)
endif()

# 2. Qt の DLL をコピー (windeployqt を使用)
if(WIN32)
    get_target_property(QT_QMAKE_EXECUTABLE Qt${QT_VERSION_MAJOR}::qmake IMPORTED_LOCATION)
    get_filename_component(QT_BIN_DIR "${QT_QMAKE_EXECUTABLE}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT_BIN_DIR}")

    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET EchoLlama POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                $<TARGET_FILE:EchoLlama>
            COMMENT "Deploying Qt DLLs using windeployqt"
        )
    else()
        message(WARNING "windeployqt が見つかりませんでした。手動で Qt の DLL を配置してください。")
    endif()
endif()

# --- DLL自動コピー ---
if(WIN32)
    add_custom_command(TARGET EchoLlama POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:EchoLlama>
            $<TARGET_FILE_DIR:EchoLlama>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs"
    )

    if(TARGET ggml-cuda)
        add_custom_command(TARGET EchoLlama POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:ggml-cuda>"
                "$<TARGET_FILE_DIR:EchoLlama>"
            COMMAND_EXPAND_LISTS
            COMMENT "Copying CUDA backend"
        )

        add_custom_command(TARGET EchoLlama POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:ggml-cuda>
                "$<TARGET_FILE_DIR:EchoLlama>"
            COMMAND_EXPAND_LISTS
            COMMENT "Copying CUDA dependencies"
        )
    endif()
endif()

if(EXISTS "${VOICEVOX_SRC_DIR}")
    add_custom_command(TARGET EchoLlama POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${VOICEVOX_DST_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${VOICEVOX_SRC_DIR}" "${VOICEVOX_DST_DIR}"
        COMMENT "Copying VOICEVOX engine to output directory..."
    )
endif()