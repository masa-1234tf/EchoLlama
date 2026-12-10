#include "LlamaClient.h"
#include "LlamaStreamReply.h"

#include <vector>
#include <string>
#include <QDebug>
#include <QThread>

LlamaClient::LlamaClient(QObject* parent) : QObject(parent) {
    llama_backend_init();
}

LlamaClient::~LlamaClient() {
    // スレッドが動いている場合は安全に終了を待つ（クラッシュ防止）
    if (m_workerThread) {
        m_workerThread->wait();
        m_workerThread->deleteLater();
        m_workerThread = nullptr;
    }
    if (m_ctx)   llama_free(m_ctx);
    if (m_model) llama_model_free(m_model);
    llama_backend_free();
}

bool LlamaClient::loadModel(const QString& ggufPath) {
    if (m_ctx) { llama_free(m_ctx); m_ctx = nullptr; }
    if (m_model) { llama_model_free(m_model); m_model = nullptr; }

    llama_model_params mparams = llama_model_default_params();
    mparams.n_gpu_layers = 99;  // 可能な限り GPU にオフロード

    m_model = llama_model_load_from_file(ggufPath.toUtf8().constData(), mparams);
    if (!m_model) {
        qCritical() << "llama.cpp: モデルの読み込みに失敗:" << ggufPath;
        return false;
    }

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = 2048;
    cparams.n_threads = std::max(1, std::min(8, QThread::idealThreadCount()));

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

// llama_tokenize_single の代替として、llama_tokenize を使って "<|im_end|>" をトークン化し、最初のトークンを取得する
static llama_token get_im_end_token(const llama_vocab* vocab) {
    const char* im_end_str = "<|im_end|>";
    llama_token token_buf[8];
    int n = llama_tokenize(vocab, im_end_str, static_cast<int>(strlen(im_end_str)), token_buf, 8, /*add_special=*/true, /*parse_special=*/true);
    if (n > 0) {
        return token_buf[0];
    }
    return LLAMA_TOKEN_NULL;
}


LlamaStreamReply* LlamaClient::generateAsync(const QString& systemPrompt,
    const QString& userPrompt,
    bool stream) {
    auto* reply = new LlamaStreamReply(this);

    if (!m_model || !m_ctx) {
        qWarning() << "LlamaClient: モデルがロードされていません";
        QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); }, Qt::QueuedConnection);
        return reply;
    }

    // 既に前のスレッドが動いている場合は安全に終了を待つ
    if (m_workerThread) {
        m_workerThread->wait();
        m_workerThread->deleteLater();
        m_workerThread = nullptr;
    }

    llama_memory_clear(llama_get_memory(m_ctx), true);

    // ------------------------------------------------------------------
    // 1. チャットメッセージを構築
    // ------------------------------------------------------------------
    const std::string systemStr = systemPrompt.toStdString();
    const std::string userStr = userPrompt.toStdString();

    std::vector<llama_chat_message> messages = {
        { "system", systemStr.c_str() },
        { "user",   userStr.c_str()   },
    };

    // ------------------------------------------------------------------
    // 2. テンプレートの取得
    // ------------------------------------------------------------------
    std::string tmplStr;
    const char* tmpl = nullptr;

    if (!m_chatTemplate.isEmpty()) {
        tmplStr = m_chatTemplate.toStdString();
        tmpl = tmplStr.c_str();
    }
    else {
        const char* modelTmpl = llama_model_chat_template(m_model, nullptr);
        if (modelTmpl) {
            tmplStr = modelTmpl;
            tmpl = tmplStr.c_str();
        }
        else {
            // モデルにテンプレートが無い場合は ChatML をフォールバック
            qWarning() << "LlamaClient: モデルにチャットテンプレートがありません。ChatML でフォールバックします。";
            tmplStr =
                "{% for message in messages %}"
                "{{'<|im_start|>' + message['role'] + '\n' + message['content'] + '<|im_end|>' + '\n'}}"
                "{% endfor %}"
                "{% if add_generation_prompt %}{{ '<|im_start|>assistant\n' }}{% endif %}";
            tmpl = tmplStr.c_str();
        }
    }

    // ------------------------------------------------------------------
    // 3. プロンプトの適用（最新の llama.cpp API 仕様）
    // ------------------------------------------------------------------
    const bool addAssistantPrompt = true;

    // 第1引数に m_model を渡す最新の形式
    int32_t requiredSize = llama_chat_apply_template(
        tmpl, messages.data(), messages.size(),
        addAssistantPrompt, nullptr, 0);

    std::string promptStr;

    // ------------------------------------------------------------------
    // 4. プロンプト構築とフォールバック
    // ------------------------------------------------------------------
    if (requiredSize < 0) {
        qWarning() << "LlamaClient: テンプレート適用に失敗 (size query)。手動フォールバックします。";

        // テンプレート文字列に Gemma 特有のトークンが含まれているか判定
        if (tmplStr.find("start_of_turn") != std::string::npos || tmplStr.find("end_of_turn") != std::string::npos) {
            qDebug() << "  -> Gemma 形式でフォールバック";
            promptStr = "<start_of_turn>user\n";
            promptStr += systemStr + "\n\n" + userStr;
            promptStr += "<end_of_turn>\n<start_of_turn>model\n";
        }
        else {
            qDebug() << "  -> ChatML 形式でフォールバック";
            promptStr = "<|im_start|>system\n" + systemStr + "<|im_end|>\n"
                "<|im_start|>user\n" + userStr + "<|im_end|>\n"
                "<|im_start|>assistant\n";
        }
    }
    else {
        promptStr.resize(static_cast<size_t>(requiredSize));
        int32_t written = llama_chat_apply_template(
            tmpl, messages.data(), messages.size(),
            addAssistantPrompt, promptStr.data(), requiredSize);

        if (written < 0) {
            qWarning() << "LlamaClient: テンプレート適用に失敗 (apply)。手動フォールバックします。";
            if (tmplStr.find("start_of_turn") != std::string::npos) {
                promptStr = "<start_of_turn>user\n" + systemStr + "\n\n" + userStr + "<end_of_turn>\n<start_of_turn>model\n";
            }
            else {
                promptStr = "<|im_start|>system\n" + systemStr + "<|im_end|>\n"
                    "<|im_start|>user\n" + userStr + "<|im_end|>\n"
                    "<|im_start|>assistant\n";
            }
        }
        else {
            promptStr.resize(static_cast<size_t>(written));
        }
    }

    qDebug().noquote() << "[LlamaClient] formatted prompt:\n" << QString::fromStdString(promptStr);

    // ------------------------------------------------------------------
    // 5. 非同期生成処理
    // ------------------------------------------------------------------
    m_workerThread = QThread::create([this, reply, promptStr = std::move(promptStr)]() {
        const llama_vocab* vocab = llama_model_get_vocab(m_model);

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
        const std::vector<std::string> stop_words = {
            "<|im_end|>",
            "<|im_start|>",
            "<end_of_turn>",
            "<start_of_turn>"
        };
        for (int i = 0; i < max_new_tokens; ++i) {
            llama_token id = llama_sampler_sample(smpl, m_ctx, -1);
            llama_sampler_accept(smpl, id);

            if (llama_vocab_is_eog(vocab, id)) break;
            static const llama_token im_end_token = get_im_end_token(vocab);
            if (id == im_end_token) {
                break;
            }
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

    connect(m_workerThread, &QThread::finished, this, [this]() {
        // スレッド終了時にポインタをクリア（必要に応じて deleteLater してもよい）
        m_workerThread = nullptr;
        });

    m_workerThread->start();
    return reply;
}


