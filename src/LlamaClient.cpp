#include "LlamaClient.h"
#include "LlamaStreamReply.h"
#include <QDebug>
#include <QThread>

LlamaClient::LlamaClient(QObject* parent) : QObject(parent) {
    llama_backend_init();
}

LlamaClient::~LlamaClient() {
    if (m_ctx)   llama_free(m_ctx);
    if (m_model) llama_model_free(m_model);
    llama_backend_free();
}

bool LlamaClient::loadModel(const QString& ggufPath) {
    if (m_ctx) { llama_free(m_ctx); m_ctx = nullptr; }
    if (m_model) { llama_model_free(m_model); m_model = nullptr; }

    llama_model_params mparams = llama_model_default_params();
    mparams.n_gpu_layers = 99;  // 可能な限り GPU にオフロード（CUDA ビルド時）

    m_model = llama_model_load_from_file(ggufPath.toUtf8().constData(), mparams);
    if (!m_model) {
        qCritical() << "llama.cpp: モデルの読み込みに失敗:" << ggufPath;
        return false;
    }

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = 2048;   // コンテキスト長
    cparams.n_threads = std::min(8, QThread::idealThreadCount());

    m_ctx = llama_init_from_model(m_model, cparams);
    if (!m_ctx) {
        qCritical() << "llama.cpp: コンテキストの作成に失敗";
        llama_model_free(m_model);
        m_model = nullptr;
        return false;
    }

    qDebug() << "llama.cpp: モデルを読み込みました:" << ggufPath;
    return true;
}

LlamaStreamReply* LlamaClient::generateAsync(const QString& systemPrompt,
    const QString& userPrompt,
    bool stream) {
    auto* reply = new LlamaStreamReply(this);
    llama_memory_clear(llama_get_memory(m_ctx), true);

    // --- プロンプト構築 (Gemma用) ---
    std::string promptStr;
    // 手動の <bos> を削除（二重BOS防止）
    promptStr += "<end_of_turn>user\n";
    promptStr += "<start_of_turn>user\n";
    promptStr += systemPrompt.toStdString() + "\n\n" + userPrompt.toStdString();
    promptStr += "<end_of_turn>\n<start_of_turn>model\n";

    QThread* thread = QThread::create([this, reply, promptStr]() {
        const llama_vocab* vocab = llama_model_get_vocab(m_model);

        // 第二引数群: add_special は true にして、トークナイザに任せる
        int n_tokens = -llama_tokenize(vocab, promptStr.c_str(),
            promptStr.size(), nullptr, 0, true, true);
        std::vector<llama_token> tokens(n_tokens);
        if (llama_tokenize(vocab, promptStr.c_str(), promptStr.size(),
            tokens.data(), tokens.size(), true, true) < 0) {
            qWarning() << "llama.cpp: トークン化に失敗";
            QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); }, Qt::QueuedConnection);
            return;
        }

        llama_batch batch = llama_batch_get_one(tokens.data(), tokens.size());
        if (llama_decode(m_ctx, batch) != 0) {
            qWarning() << "llama.cpp: プロンプトのデコードに失敗";
            QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); }, Qt::QueuedConnection);
            return;
        }

        auto* smpl = llama_sampler_chain_init(llama_sampler_chain_default_params());
        llama_sampler_chain_add(smpl, llama_sampler_init_top_k(40));
        llama_sampler_chain_add(smpl, llama_sampler_init_top_p(0.9f, 1));
        llama_sampler_chain_add(smpl, llama_sampler_init_temp(0.2f));
        llama_sampler_chain_add(smpl, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

        const int max_new_tokens = 70;
        for (int i = 0; i < max_new_tokens; ++i) {
            llama_token id = llama_sampler_sample(smpl, m_ctx, -1);
            llama_sampler_accept(smpl, id);

            // ★修正2: 本来の終了トークン(eog)だけでループを抜ける
            if (llama_vocab_is_eog(vocab, id)) break;

            char buf[256];
            int len = llama_token_to_piece(vocab, id, buf, sizeof(buf), 0, false);
            if (len > 0) {
                QByteArray piece(buf, len);
                QMetaObject::invokeMethod(reply, [reply, piece]() {
                    reply->appendData(piece);
                    }, Qt::QueuedConnection);
            }

            llama_batch next = llama_batch_get_one(&id, 1);
            if (llama_decode(m_ctx, next) != 0) break;
        }

        llama_sampler_free(smpl);
        QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); }, Qt::QueuedConnection);
        });

    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    thread->start();
    return reply;
}