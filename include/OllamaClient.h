#ifndef OLLAMACLIENT_H
#define OLLAMACLIENT_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <QEventLoop>
#include <QTimer>

class OllamaClient : public QObject
{
    Q_OBJECT
public:
    explicit OllamaClient(QObject* parent = nullptr);
    ~OllamaClient();

    // 同期版: モデル一覧を取得（タイムアウト付き）
    QStringList listModels(int timeoutMs = 5000);

    // 同期版: 接続テスト（簡易的な生成を試行）
    bool testConnection(const QString& model, QString* errorMessage = nullptr,
        int timeoutMs = 10000);

    QString generate(const QString& model, const QString& prompt, QString* errorMessage, int timeoutMs);
    // public に追加
    QNetworkReply* generateAsync(const QString& model, const QString& prompt);

signals:
    void modelsListed(const QStringList& models);
    void modelsError(const QString& error);

private:
    QNetworkAccessManager* m_manager;
    const QUrl m_baseUrl{ "http://localhost:11434" };
};
QString generate(const QString& model,
    const QString& prompt,
    QString* errorMessage = nullptr,
    int timeoutMs = 60000);

#endif // OLLAMACLIENT_H