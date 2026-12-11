#include "LlamaClient.h"
#include "LlamaStreamReply.h"
#include "AppConfig.h"

#include <vector>
#include <string>
#include <QDebug>
#include <QThread>
#include <cstring>
#include <algorithm>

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
    mparams.n_gpu_layers = AppConfig::kLlamaGpuLayers;;  // 可能な限り GPU にオフロード

    m_model = llama_model_load_from_file(ggufPath.toUtf8().constData(), mparams);
    if (!m_model) {
        qCritical() << "llama.cpp: モデルの読み込みに失敗:" << ggufPath;
        return false;
    }

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = AppConfig::kLlamaContextSize;
    m_nCtx = cparams.n_ctx;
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

LlamaStreamReply* LlamaClient::generateAsync(const QString& systemPrompt,
    const QString& userPrompt,
    bool stream)
{
    auto* reply = new LlamaStreamReply(this);

    if (!m_model || !m_ctx) {
        qWarning() << "LlamaClient: モデルがロードされていません";
        QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); },
            Qt::QueuedConnection);
        return reply;
    }

    if (m_workerThread) {
        m_workerThread->wait();
        m_workerThread->deleteLater();
        m_workerThread = nullptr;
    }

    // 1. 今回のユーザー発話を履歴に追加
    if (!userPrompt.trimmed().isEmpty()) {
        m_history.append({ "user", userPrompt });
    }
    while (m_history.size() > AppConfig::kLlamaMaxHistoryTurns) {
        m_history.removeFirst();
    }

    // 2. 履歴からプロンプトを組み立てるヘルパー
    auto buildPrompt = [&]() -> std::string {
        std::string sysStr = systemPrompt.toStdString();

        std::vector<std::string> contentStorage;
        contentStorage.reserve(m_history.size());
        for (const auto& t : m_history)
            contentStorage.push_back(t.content.toStdString());

        std::vector<llama_chat_message> messages;
        messages.reserve(m_history.size() + 1);
        messages.push_back({ "system", sysStr.c_str() });
        for (size_t i = 0; i < m_history.size(); ++i) {
            const char* role = (m_history[i].role == "user") ? "user" : "assistant";
            messages.push_back({ role, contentStorage[i].c_str() });
        }

        std::string tmplStr;
        const char* tmpl = nullptr;
        const char* modelTmpl = llama_model_chat_template(m_model, nullptr);
        if (modelTmpl) {
            tmplStr = modelTmpl;
            tmpl = tmplStr.c_str();
        }
        else {
            qWarning() << "LlamaClient: モデルにチャットテンプレートがありません。ChatML でフォールバックします。";
            tmplStr =
                "{% for message in messages %}"
                "{{'<|im_start|>' + message['role'] + '\n' + message['content'] + '<|im_end|>' + '\n'}}"
                "{% endfor %}"
                "{% if add_generation_prompt %}{{ '<|im_start|>assistant\n' }}{% endif %}";
            tmpl = tmplStr.c_str();
        }

        const bool addAssistantPrompt = true;
        int32_t requiredSize = llama_chat_apply_template(
            tmpl, messages.data(), messages.size(),
            addAssistantPrompt, nullptr, 0);

        std::string prompt;
        if (requiredSize < 0) {
            qWarning() << "LlamaClient: テンプレート適用に失敗 (size query)。手動フォールバックします。";
            const bool gemma =
                tmplStr.find("start_of_turn") != std::string::npos ||
                tmplStr.find("end_of_turn") != std::string::npos;
            if (gemma) {
                bool firstUser = true;
                for (const auto& t : m_history) {
                    if (t.role == "user") {
                        prompt += "<start_of_turn>user\n";
                        if (firstUser) {
                            prompt += sysStr + "\n\n";
                            firstUser = false;
                        }
                        prompt += t.content.toStdString() + "<end_of_turn>\n";
                    }
                    else {
                        prompt += "<start_of_turn>model\n"
                            + t.content.toStdString() + "<end_of_turn>\n";
                    }
                }
                prompt += "<start_of_turn>model\n";
            }
            else {
                prompt = "<|im_start|>system\n" + sysStr + "<|im_end|>\n";
                for (const auto& t : m_history) {
                    prompt += "<|im_start|>"
                        + std::string(t.role == "user" ? "user" : "assistant")
                        + "\n" + t.content.toStdString() + "<|im_end|>\n";
                }
                prompt += "<|im_start|>assistant\n";
            }
        }
        else {
            prompt.resize(requiredSize);
            int32_t written = llama_chat_apply_template(
                tmpl, messages.data(), messages.size(),
                addAssistantPrompt, prompt.data(), requiredSize);
            if (written < 0) {
                qWarning() << "LlamaClient: テンプレート適用に失敗 (apply)。手動フォールバックします。";
                // 同じフォールバックを再構築
                const bool gemma =
                    tmplStr.find("start_of_turn") != std::string::npos;
                if (gemma) {
                    bool firstUser = true;
                    for (const auto& t : m_history) {
                        if (t.role == "user") {
                            prompt += "<start_of_turn>user\n";
                            if (firstUser) { prompt += sysStr + "\n\n"; firstUser = false; }
                            prompt += t.content.toStdString() + "<end_of_turn>\n";
                        }
                        else {
                            prompt += "<start_of_turn>model\n"
                                + t.content.toStdString() + "<end_of_turn>\n";
                        }
                    }
                    prompt += "<start_of_turn>model\n";
                }
                else {
                    prompt = "<|im_start|>system\n" + sysStr + "<|im_end|>\n";
                    for (const auto& t : m_history) {
                        prompt += "<|im_start|>"
                            + std::string(t.role == "user" ? "user" : "assistant")
                            + "\n" + t.content.toStdString() + "<|im_end|>\n";
                    }
                    prompt += "<|im_start|>assistant\n";
                }
            }
            else {
                prompt.resize(written);
            }
        }
        return prompt;
        };

    // 3. プロンプト生成 + コンテキスト超過なら履歴を古い順に間引く
    const llama_vocab* vocab = llama_model_get_vocab(m_model);
    const int max_new_tokens = AppConfig::kLlamaMaxNewTokens; // 上限設定

    std::string promptStr = buildPrompt();
    int n_prompt_tokens = -llama_tokenize(
        vocab, promptStr.c_str(), promptStr.size(), nullptr, 0, true, true);

    while (n_prompt_tokens + max_new_tokens > m_nCtx && m_history.size() > 1) {
        m_history.removeFirst();
        promptStr = buildPrompt();
        n_prompt_tokens = -llama_tokenize(
            vocab, promptStr.c_str(), promptStr.size(), nullptr, 0, true, true);
    }

    if (n_prompt_tokens <= 0) {
        qWarning() << "LlamaClient: プロンプトのトークン化に失敗";
        QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); },
            Qt::QueuedConnection);
        return reply;
    }

    qDebug().noquote() << "[LlamaClient] formatted prompt:\n"
        << QString::fromStdString(promptStr);
    qDebug() << "[LlamaClient] history turns =" << m_history.size()
        << " prompt tokens =" << n_prompt_tokens;

    // 4. 生成（KV キャッシュは全再デコードなので毎回クリア）
    llama_memory_clear(llama_get_memory(m_ctx), true);

    m_workerThread = QThread::create(
        [this, reply, promptStr = std::move(promptStr), max_new_tokens]() {
            const llama_vocab* v = llama_model_get_vocab(m_model);

            int n_tokens = -llama_tokenize(v, promptStr.c_str(), promptStr.size(),
                nullptr, 0, true, true);
            if (n_tokens <= 0) {
                qWarning() << "llama.cpp: トークン化に失敗 (worker)";
                QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); }, Qt::QueuedConnection);
                return;
            }

            std::vector<llama_token> tokens(n_tokens);
            if (llama_tokenize(v, promptStr.c_str(), promptStr.size(),
                tokens.data(), tokens.size(), true, true) < 0) {
                qWarning() << "llama.cpp: トークン化に失敗 (worker)";
                QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); },
                    Qt::QueuedConnection);
                return;
            }

            llama_batch batch = llama_batch_get_one(tokens.data(), tokens.size());
            if (llama_decode(m_ctx, batch) != 0) {
                qWarning() << "llama.cpp: プロンプトのデコードに失敗";
                QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); },
                    Qt::QueuedConnection);
                return;
            }

            auto* smpl = llama_sampler_chain_init(llama_sampler_chain_default_params());
            llama_sampler_chain_add(smpl, llama_sampler_init_top_k(AppConfig::kLlamaTopK));
            llama_sampler_chain_add(smpl, llama_sampler_init_top_p(AppConfig::kLlamaTopP, 1));
            llama_sampler_chain_add(smpl, llama_sampler_init_temp(AppConfig::kLlamaTemperature));
            llama_sampler_chain_add(smpl, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

            const std::vector<std::string> stopStrings = {
                "<|im_end|>", "<|im_start|>",
                "<|eot_id|>", "<|eom_id|>",
                "<end_of_turn>", "<start_of_turn>",
                "<|end|>", "<|user|>", "<|assistant|>", "<|system|>",
                "<|endoftext|>",
            };

            QByteArray pending;        // 断片保留バッファ
            QByteArray fullResponse;   // 履歴保存用のクリーンな応答

            auto processPending = [&](bool flush) -> bool {
                while (!pending.isEmpty()) {
                    const std::string pendStr(pending.constData(), pending.size());

                    // 停止文字列を検索
                    size_t earliest = std::string::npos;
                    for (const auto& stop : stopStrings) {
                        size_t pos = pendStr.find(stop);
                        if (pos != std::string::npos &&
                            (earliest == std::string::npos || pos < earliest)) {
                            earliest = pos;
                        }
                    }

                    if (earliest != std::string::npos) {
                        if (earliest > 0) {
                            QByteArray chunk = pending.left(static_cast<int>(earliest));
                            fullResponse.append(chunk);
                            QMetaObject::invokeMethod(reply, [reply, chunk]() {
                                reply->appendData(chunk);
                                }, Qt::QueuedConnection);
                        }
                        pending.clear();
                        return false; // 停止検出
                    }

                    if (flush) {
                        if (!pending.isEmpty()) {
                            QByteArray chunk = pending;
                            pending.clear();
                            fullResponse.append(chunk);
                            QMetaObject::invokeMethod(reply, [reply, chunk]() {
                                reply->appendData(chunk);
                                }, Qt::QueuedConnection);
                        }
                        return true;
                    }

                    // 末尾が停止文字列の prefix になっているか確認
                    int safeLen = static_cast<int>(pending.size());
                    for (const auto& stop : stopStrings) {
                        for (size_t plen = 1; plen <= stop.size() &&
                            static_cast<int>(plen) <= pending.size(); ++plen) {
                            if (std::memcmp(pending.constData() + pending.size() - plen,
                                stop.data(), plen) == 0) {
                                int remaining = static_cast<int>(pending.size()) - static_cast<int>(plen);
                                safeLen = std::min(safeLen, remaining);
                            }
                        }
                    }

                    // UTF-8 境界を保つ
                    while (safeLen > 0 && safeLen < static_cast<int>(pending.size()) &&
                        (static_cast<unsigned char>(pending.at(safeLen)) & 0xC0) == 0x80) {
                        --safeLen;
                    }

                    if (safeLen == 0) return true;  // すべて保留

                    QByteArray chunk = pending.left(safeLen);
                    pending = pending.mid(safeLen);
                    fullResponse.append(chunk);
                    QMetaObject::invokeMethod(reply, [reply, chunk]() {
                        reply->appendData(chunk);
                        }, Qt::QueuedConnection);
                }
                return true;
                };

            bool stoppedByStopString = false;

            for (int i = 0; i < max_new_tokens; ++i) {
                llama_token id = llama_sampler_sample(smpl, m_ctx, -1);
                llama_sampler_accept(smpl, id);

                if (llama_vocab_is_eog(v, id)) break;

                char buf[256];
                int len = llama_token_to_piece(v, id, buf, sizeof(buf), 0, false);
                if (len > 0) {
                    pending.append(buf, len);
                    if (!processPending(false)) {
                        stoppedByStopString = true;
                        break;
                    }
                }

                llama_batch next = llama_batch_get_one(&id, 1);
                if (llama_decode(m_ctx, next) != 0) break;
            }

            if (!stoppedByStopString) {
                processPending(true);
            }

            llama_sampler_free(smpl);

            // 生成結果を履歴に追加（クリーンな fullResponse を使用）
            const QString response = QString::fromUtf8(fullResponse).trimmed();
            if (!response.isEmpty()) {
                m_history.append({ "assistant", response });
                while (m_history.size() > kMaxHistoryTurns)
                    m_history.removeFirst();
            }

            QMetaObject::invokeMethod(reply, [reply]() { reply->finish(); },
                Qt::QueuedConnection);
        });

    connect(m_workerThread, &QThread::finished, this, [this]() {
        m_workerThread = nullptr;
        });

    m_workerThread->start();
    return reply;
}