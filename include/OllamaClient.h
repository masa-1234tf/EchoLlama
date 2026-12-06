#ifndef OLLAMACLIENT_H
#define OLLAMACLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QStringList>
#include <QEventLoop>
#include <QTimer>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonParseError>

class OllamaClient : public QObject
{
    Q_OBJECT
public:
    explicit OllamaClient(QObject* parent = nullptr);
    ~OllamaClient();

    // Ollama 未起動なら自動起動して疎通するまで待機
    static bool ensureRunning();
    // 同期版: モデル一覧を取得（タイムアウト付き）
    QStringList listModels(int timeoutMs = 10000);

    // 同期版: 接続テスト（簡易的な生成を試行）
    bool testConnection(const QString& model, QString* errorMessage = nullptr,
        int timeoutMs = 30000);

    QString generate(const QString& model, const QString& prompt, QString* errorMessage, int timeoutMs);
    // public に追加
    QNetworkReply* generateAsync(const QString& model, const QString& prompt,
        bool stream = false);

signals:
    void modelsListed(const QStringList& models);
    void modelsError(const QString& error);

private:
    static bool healthCheck(int timeoutMs = 1000);
    QNetworkAccessManager* m_manager;
    const QUrl m_baseUrl{ "http://127.0.0.1:11434" };
};
QString generate(const QString& model,
    const QString& prompt,
    QString* errorMessage = nullptr,
    int timeoutMs = 60000);

#endif // OLLAMACLIENT_H