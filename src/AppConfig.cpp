#include "AppConfig.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>

namespace {
    QString modelDir() {
        return QDir(QCoreApplication::applicationDirPath()).filePath("models");
    }
}

namespace AppConfig {

    QString whisperModelPath() {
        //return QDir(modelDir()).filePath("ggml-large-v3-turbo.bin");
        return QDir(modelDir()).filePath("ggml-large-v3-turbo-q5_0.bin");
    }

    QString vadModelPath() {
        return QDir(modelDir()).filePath("ggml-silero-v5.1.2.bin");
    }

    bool checkModelFiles(QString* errorMessage) {
        if (!QFile::exists(whisperModelPath())) {
            if (errorMessage)
                *errorMessage = QStringLiteral("Whisperモデルが見つかりません: ") + whisperModelPath();
            return false;
        }
        if (!QFile::exists(vadModelPath())) {
            if (errorMessage)
                *errorMessage = QStringLiteral("VADモデルが見つかりません: ") + vadModelPath();
            return false;
        }
        return true;
    }

} // namespace AppConfig