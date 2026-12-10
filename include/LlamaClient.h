#pragma once

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QThread>

#include "llama.h"

class LlamaStreamReply;

class LlamaClient : public QObject
{
    Q_OBJECT
public:
    explicit LlamaClient(QObject* parent = nullptr);
    ~LlamaClient();

    // モデルのロード（アプリ起動時に一度呼ぶ）
    bool loadModel(const QString& ggufPath);

    // チャットテンプレートの設定（省略時はモデル内蔵テンプレートを使用）
    void setChatTemplate(const QString& tmpl) { m_chatTemplate = tmpl; }

    // モデル一覧（GGUF ファイルをスキャンするなど、必要に応じて実装）
    QStringList listModels();

    // 非同期生成。VoiceAssistant が readyRead / finished を購読できる
    LlamaStreamReply* generateAsync(const QString& systemPrompt,
        const QString& userPrompt,
        bool stream = true);

private:
    llama_model* m_model = nullptr;
    llama_context* m_ctx = nullptr;
    QString        m_chatTemplate;

    QThread* m_workerThread = nullptr;
    friend class LlamaStreamReply;
};