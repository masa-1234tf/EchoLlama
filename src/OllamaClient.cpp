#include "OllamaClient.h"
#include "AppConfig.h"
#include <QDebug>
#include <QProcess>
#include <QThread>
#include <QFileInfo>
OllamaClient::OllamaClient(QObject* parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
{
}

OllamaClient::~OllamaClient() = default;

//  軽量エンドポイントでのヘルスチェック
bool OllamaClient::healthCheck(int timeoutMs)
{
    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl("http://127.0.0.1:11434/api/version"));
    QNetworkReply* reply = manager.get(request);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    bool ok = false;
    if (reply->isFinished()) {
        ok = (reply->error() == QNetworkReply::NoError) &&
            (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200);
    }
    else {
        reply->abort();
    }
    reply->deleteLater();
    return ok;
}

// 起動検知＋自動起動（VOICEVOX の ensureEngineRunning と対称）
bool OllamaClient::ensureRunning()
{
    if (healthCheck(AppConfig::kOllamaHealthCheckMs)) {
        qDebug() << "Ollama は既に起動しています。";
        return true;
    }

    qDebug() << "Ollama が起動していないため、自動起動を試みます...";
    const QString path = AppConfig::ollamaExecutablePath();

    QProcess* process = new QProcess();
    QObject::connect(process, &QProcess::readyReadStandardError, [process]() {
        qDebug().noquote() << "[Ollama stderr]"
            << QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        });
    process->start(path, { "serve" });

    if (!process->waitForStarted(3000)) {
        qCritical() << "Ollama プロセスの起動に失敗:" << process->errorString();
        delete process;
        return false;
    }

    qDebug() << "Ollama の起動を待機中...";
    for (int i = 0; i < AppConfig::kOllamaStartupMaxPolls; ++i) {
        QThread::msleep(AppConfig::kOllamaStartupPollMs);

        if (healthCheck(AppConfig::kOllamaHealthCheckMs)) {
            qDebug() << "Ollama の起動が完了しました。";
            // プロセスオブジェクトは意図的にリークさせ、子プロセスを生存させる
            process->setParent(nullptr);
            return true;
        }

        if (process->state() == QProcess::NotRunning) {
            // 別インスタンスが既に応答している可能性を再確認
            if (healthCheck(AppConfig::kOllamaHealthCheckMs)) {
                qDebug() << "Ollama の別インスタンスが既に起動しています。";
                delete process;
                return true;
            }
            qCritical() << "Ollama プロセスが予期せず終了しました。コード:"
                << process->exitCode();
            qCritical().noquote() << "エラー出力:\n"
                << QString::fromLocal8Bit(process->readAllStandardError());
            delete process;
            return false;
        }
    }

    qCritical() << "Ollama の起動がタイムアウトしました。";
    process->kill();
    process->waitForFinished();
    delete process;
    return false;
}


QStringList OllamaClient::listModels(int timeoutMs)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/tags")));
    QNetworkReply* reply = m_manager->get(request);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    timer.start(timeoutMs);
    loop.exec();

    QStringList modelNames;
    if (!reply->isFinished()) {
        reply->abort();
        reply->deleteLater();
        emit modelsError("Request timed out");
        return modelNames;
    }

    if (reply->error() != QNetworkReply::NoError) {
        emit modelsError(reply->errorString());
        reply->deleteLater();
        return modelNames;
    }

    const QByteArray data = reply->readAll();
    reply->deleteLater();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        emit modelsError("Invalid JSON response");
        return modelNames;
    }

    const QJsonArray models = doc.object().value("models").toArray();
    for (const QJsonValue& value : models) {
        const QJsonObject obj = value.toObject();
        const QString name = obj.value("name").toString();
        if (!name.isEmpty())
            modelNames.append(name);
    }

    if (modelNames.isEmpty())
        emit modelsError("No models found. Is Ollama running and models pulled?");
    else
        emit modelsListed(modelNames);

    return modelNames;
}

// testConnection
bool OllamaClient::testConnection(const QString& model,
    QString* errorMessage, int timeoutMs)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload["model"] = model;
    payload["prompt"] = "Reply with exactly: OK";
    payload["stream"] = false;
    payload["keep_alive"] = QString::number(AppConfig::kOllamaKeepAliveMinutes) + "m";

    QJsonObject options;
    options["num_predict"] = 5;
    options["temperature"] = 0.0;
    payload["options"] = options;

    QNetworkReply* reply = m_manager->post(request, QJsonDocument(payload).toJson());

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    if (!reply->isFinished()) {
        reply->abort();
        reply->deleteLater();
        if (errorMessage) *errorMessage = "Connection test timed out";
        return false;
    }

    if (reply->error() != QNetworkReply::NoError) {
        if (errorMessage) *errorMessage = reply->errorString();
        reply->deleteLater();
        return false;
    }

    const QByteArray data = reply->readAll();
    reply->deleteLater();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = "Invalid JSON response from /api/generate";
        return false;
    }

    const QString response = doc.object().value("response").toString();
    if (response.isEmpty()) {
        if (errorMessage) *errorMessage = "Empty response from model";
        return false;
    }
    return true;
}

QNetworkReply* OllamaClient::generateAsync(const QString& model, const QString& prompt, bool stream)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload["model"] = model;

    QString systemInstruction =
        "あなたは音声アシスタントです。以下のルールを厳守してください。\n"
        "- 回答はマークダウン（**や#、箇条書きなど）を使わず、プレーンテキストで出力する。\n"
        "- 回答は3文以内の簡潔な話し言葉で出力する。\n"
        "- 誤字を修正して回答する。\n"
        "ユーザーの質問: ";

    payload["prompt"] = systemInstruction + prompt;
    payload["stream"] = stream;
    // ★ 追加: モデルを保持して次回のコールドロードを防ぐ
    payload["keep_alive"] = QString::number(AppConfig::kOllamaKeepAliveMinutes) + "m";

    QJsonObject options;
    options["num_predict"] = 70;
    payload["options"] = options;

    return m_manager->post(request, QJsonDocument(payload).toJson());
}