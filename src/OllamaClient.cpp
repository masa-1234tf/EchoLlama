#include "OllamaClient.h"

OllamaClient::OllamaClient(QObject* parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
{
}

OllamaClient::~OllamaClient() = default;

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

bool OllamaClient::testConnection(const QString& model, QString* errorMessage, int timeoutMs)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload["model"] = model;
    payload["prompt"] = "Reply with exactly: OK";
    payload["stream"] = false;

    QNetworkReply* reply = m_manager->post(request, QJsonDocument(payload).toJson());

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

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

    return true; // 接続成功
}
QString OllamaClient::generate(const QString& model,
    const QString& prompt,
    QString* errorMessage,
    int timeoutMs)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload["model"] = model;
    payload["prompt"] = prompt;   // ← transcriptionReady の text がそのまま入る
    payload["stream"] = false;

    QNetworkReply* reply = m_manager->post(request, QJsonDocument(payload).toJson());

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    timer.start(timeoutMs);
    loop.exec();

    QString result;

    if (!reply->isFinished()) {
        reply->abort();
        reply->deleteLater();
        if (errorMessage) *errorMessage = "Generation timed out";
        return result;
    }

    if (reply->error() != QNetworkReply::NoError) {
        if (errorMessage) *errorMessage = reply->errorString();
        reply->deleteLater();
        return result;
    }

    const QByteArray data = reply->readAll();
    reply->deleteLater();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = "Invalid JSON response from /api/generate";
        return result;
    }

    result = doc.object().value("response").toString();
    if (result.isEmpty() && errorMessage)
        *errorMessage = "Empty response from model";

    return result;
}
QNetworkReply* OllamaClient::generateAsync(const QString& model, const QString& prompt)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl("/api/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload["model"] = model;

    // マークダウンを禁止し、簡潔な口語で答えるように指示します。
    QString systemInstruction =
        "あなたは音声アシスタントです。以下のルールを厳守してください。\n"
        "- 回答はマークダウン（**や#、箇条書きなど）を使わず、プレーンテキストで出力する。\n"
        "- 回答は3文以内の簡潔な話し言葉で出力する。\n"
        "- 前置きや挨拶は不要。\n\n"
        "ユーザーの質問: ";

    payload["prompt"] = systemInstruction + prompt;
    payload["stream"] = false;

    // 長文を物理的に生成させないことで、応答時間と音声合成時間を短縮します。
    QJsonObject options;
    options["num_predict"] = 150; // 最大約150トークン（日本語で100〜150文字程度）に制限
    // 必要に応じて温度（創造性）を下げると安定した回答になります
    // options["temperature"] = 0.3; 
    payload["options"] = options;

    return m_manager->post(request, QJsonDocument(payload).toJson());
}