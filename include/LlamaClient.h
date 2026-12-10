#pragma once

#include <QObject>
#include <QString>
#include <QThread>
#include <QList>

#include "llama.h"

class LlamaStreamReply;

class LlamaClient : public QObject
{
    Q_OBJECT
public:
    explicit LlamaClient(QObject* parent = nullptr);
    ~LlamaClient();

    bool loadModel(const QString& ggufPath);

    // 会話履歴を保持したまま生成する
    LlamaStreamReply* generateAsync(const QString& systemPrompt,
        const QString& userPrompt,
        bool stream = true);

    // 履歴をリセットする（次の generateAsync から新しい会話になる）
    void resetHistory() { m_history.clear(); }


private:
    struct ChatTurn {
        QString role;      // "user" / "assistant"
        QString content;
    };

    llama_model* m_model = nullptr;
    llama_context* m_ctx = nullptr;
    int            m_nCtx = 4096;
    // 完了済みの会話ターン（[user1, assistant1, user2, assistant2, ...]）
    QList<ChatTurn> m_history;
    static constexpr int kMaxHistoryTurns = 10;
    QThread* m_workerThread = nullptr;
};