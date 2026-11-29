// llama.cpp backend. Compiled only when SCREW_LLAMA_DIR points at a built llama.cpp tree
// (see ai/CMakeLists.txt); otherwise stub_engine.cpp is used and createLlamaEngine() returns nullptr.

#include <llama.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

#include "screw/ai/engine.h"

namespace screw::ai {

namespace {

void silentLog(ggml_log_level level, const char* text, void*) {
  if (level >= GGML_LOG_LEVEL_ERROR) std::fputs(text, stderr);  // errors only; llama.cpp is very chatty otherwise
}

bool abortRequested(void* data) {
  const auto* flag = static_cast<const std::atomic<bool>*>(data);
  return flag != nullptr && flag->load();
}

/// Length of the longest prefix of `s` that ends on a complete UTF-8 character.
std::size_t completeUtf8Prefix(const std::string& s) {
  std::size_t i = s.size();
  std::size_t back = 0;
  while (i > 0 && back < 4) {
    const unsigned char c = static_cast<unsigned char>(s[i - 1]);
    ++back;
    --i;
    if ((c & 0xC0) == 0x80) continue;  // continuation byte: keep looking for the lead byte
    std::size_t need = 1;
    if ((c & 0xE0) == 0xC0) need = 2;
    else if ((c & 0xF0) == 0xE0) need = 3;
    else if ((c & 0xF8) == 0xF0) need = 4;
    return back >= need ? s.size() : i;
  }
  return s.size();
}

class LlamaEngine final : public InferenceEngine {
 public:
  ~LlamaEngine() override { unload(); }

  core::Status load(const EngineConfig& cfg) override {
    unload();
    if (cfg.modelPath.empty()) return core::Status::failure("no model path given");
    if (cfg.contextSize < 128 || cfg.contextSize > 131072) return core::Status::failure("context size must be between 128 and 131072");
    llama_log_set(silentLog, nullptr);
    static bool backendReady = false;
    if (!backendReady) {
      llama_backend_init();
      backendReady = true;
    }
    llama_model_params mp = llama_model_default_params();
    mp.n_gpu_layers = 0;  // CPU only: SCREW targets machines where the GPU is not usable for this
    mp.load_mode = cfg.useMmap ? LLAMA_LOAD_MODE_MMAP : LLAMA_LOAD_MODE_NONE;
    model_ = llama_model_load_from_file(cfg.modelPath.c_str(), mp);
    if (model_ == nullptr) return core::Status::failure("llama.cpp could not load " + cfg.modelPath + " (not a supported GGUF model, or out of memory)");
    const int train = llama_model_n_ctx_train(model_);
    int ctx = cfg.contextSize;
    if (train > 0 && ctx > train) ctx = train;
    threads_ = cfg.threads > 0 ? cfg.threads : static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    llama_context_params cp = llama_context_default_params();
    cp.n_ctx = static_cast<uint32_t>(ctx);
    cp.n_batch = static_cast<uint32_t>(std::clamp(cfg.batchSize, 1, ctx));
    cp.n_ubatch = cp.n_batch;
    cp.n_threads = threads_;
    cp.n_threads_batch = threads_;
    ctx_ = llama_init_from_model(model_, cp);
    if (ctx_ == nullptr) {
      llama_model_free(model_);
      model_ = nullptr;
      return core::Status::failure("cannot create a context of " + std::to_string(ctx) + " tokens (not enough memory?)");
    }
    nCtx_ = static_cast<int>(llama_n_ctx(ctx_));
    batch_ = static_cast<int>(cp.n_batch);
    char desc[256] = {};
    llama_model_desc(model_, desc, sizeof desc);
    details_.description = desc;
    details_.sizeBytes = llama_model_size(model_);
    details_.trainContext = train;
    details_.contextSize = nCtx_;
    details_.threads = threads_;
    return core::Status::success();
  }

  void unload() override {
    if (ctx_ != nullptr) llama_free(ctx_);
    if (model_ != nullptr) llama_model_free(model_);
    ctx_ = nullptr;
    model_ = nullptr;
    details_ = {};
  }

  bool isLoaded() const noexcept override { return model_ != nullptr && ctx_ != nullptr; }
  ModelDetails details() const override { return details_; }

  int countTokens(const std::string& text) const override {
    if (!isLoaded()) return -1;
    const llama_vocab* vocab = llama_model_get_vocab(model_);
    const int n = -llama_tokenize(vocab, text.c_str(), static_cast<int32_t>(text.size()), nullptr, 0, false, true);
    return n >= 0 ? n : -1;
  }

  core::Status formatChat(const std::vector<ChatMessage>& messages, std::string* out) const override {
    if (!isLoaded()) return core::Status::failure("no model is loaded");
    std::vector<llama_chat_message> chat;
    chat.reserve(messages.size());
    for (const auto& m : messages) chat.push_back({m.role.c_str(), m.content.c_str()});
    const char* tmpl = llama_model_chat_template(model_, nullptr);
    if (tmpl == nullptr) tmpl = "gemma";  // Gemma-family files normally embed their own template; this is the fallback
    std::string buf(1024, '\0');
    for (int attempt = 0; attempt < 2; ++attempt) {
      const int n = llama_chat_apply_template(tmpl, chat.data(), chat.size(), true, buf.data(), static_cast<int32_t>(buf.size()));
      if (n < 0) return core::Status::failure("the model's chat template could not be applied");
      if (static_cast<std::size_t>(n) <= buf.size()) {
        buf.resize(static_cast<std::size_t>(n));
        break;
      }
      buf.resize(static_cast<std::size_t>(n));
    }
    // The prompt is tokenised without automatic special tokens, so make sure BOS is present exactly once.
    const llama_vocab* vocab = llama_model_get_vocab(model_);
    if (llama_vocab_get_add_bos(vocab)) {
      const char* bos = llama_vocab_get_text(vocab, llama_vocab_bos(vocab));
      if (bos != nullptr && *bos != '\0' && buf.compare(0, std::strlen(bos), bos) != 0) buf.insert(0, bos);
    }
    *out = std::move(buf);
    return core::Status::success();
  }

  GenerationResult generate(const std::string& prompt, const SamplingParams& sp, const TokenCallback& onPiece, const std::atomic<bool>* cancel) override {
    GenerationResult res;
    if (!isLoaded()) {
      res.status = core::Status::failure("no model is loaded");
      res.stop = StopReason::Error;
      return res;
    }
    const llama_vocab* vocab = llama_model_get_vocab(model_);
    std::vector<llama_token> toks(prompt.size() + 8);
    int n = llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()), toks.data(), static_cast<int32_t>(toks.size()), false, true);
    if (n < 0) {
      toks.resize(static_cast<std::size_t>(-n));
      n = llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()), toks.data(), static_cast<int32_t>(toks.size()), false, true);
    }
    if (n <= 0) {
      res.status = core::Status::failure("the prompt could not be tokenised");
      res.stop = StopReason::Error;
      return res;
    }
    toks.resize(static_cast<std::size_t>(n));
    res.promptTokens = n;
    if (n >= nCtx_) {
      res.status = core::Status::failure("the prompt (" + std::to_string(n) + " tokens) does not fit in the " + std::to_string(nCtx_) + "-token context");
      res.stop = StopReason::ContextFull;
      return res;
    }

    // Let llama.cpp abort a running decode as soon as the caller's cancel flag is set.
    llama_set_abort_callback(ctx_, abortRequested, const_cast<std::atomic<bool>*>(cancel));
    auto cancelled = [&] { return cancel != nullptr && cancel->load(); };

    llama_memory_clear(llama_get_memory(ctx_), true);
    for (int i = 0; i < n; i += batch_) {
      if (cancelled()) {
        res.stop = StopReason::Cancelled;
        return res;
      }
      const int len = std::min(batch_, n - i);
      const int rc = llama_decode(ctx_, llama_batch_get_one(toks.data() + i, len));
      if (rc == 2 || (rc != 0 && cancelled())) {
        res.stop = StopReason::Cancelled;
        return res;
      }
      if (rc != 0) {
        res.status = core::Status::failure("llama_decode failed while reading the prompt (code " + std::to_string(rc) + ")");
        res.stop = StopReason::Error;
        return res;
      }
    }

    llama_sampler* chain = llama_sampler_chain_init(llama_sampler_chain_default_params());
    if (sp.repeatPenalty > 1.0f) llama_sampler_chain_add(chain, llama_sampler_init_penalties(llama_vocab_n_tokens(vocab), 64, sp.repeatPenalty, 0.0f, 0.0f));
    if (sp.temperature <= 0.0f) {
      llama_sampler_chain_add(chain, llama_sampler_init_greedy());
    } else {
      if (sp.topK > 0) llama_sampler_chain_add(chain, llama_sampler_init_top_k(sp.topK));
      if (sp.topP < 1.0f) llama_sampler_chain_add(chain, llama_sampler_init_top_p(sp.topP, 1));
      if (sp.minP > 0.0f) llama_sampler_chain_add(chain, llama_sampler_init_min_p(sp.minP, 1));
      llama_sampler_chain_add(chain, llama_sampler_init_temp(sp.temperature));
      llama_sampler_chain_add(chain, llama_sampler_init_dist(sp.seed));
    }

    std::string pending;  // bytes of an incomplete UTF-8 character
    int pos = n;
    const auto start = std::chrono::steady_clock::now();
    res.stop = StopReason::MaxTokens;
    for (int i = 0; i < sp.maxTokens; ++i) {
      if (cancelled()) {
        res.stop = StopReason::Cancelled;
        break;
      }
      llama_token tok = llama_sampler_sample(chain, ctx_, -1);
      if (llama_vocab_is_eog(vocab, tok)) {
        res.stop = StopReason::EndOfText;
        break;
      }
      llama_sampler_accept(chain, tok);
      char piece[256];
      const int pn = llama_token_to_piece(vocab, tok, piece, sizeof piece, 0, false);
      if (pn > 0) {
        pending.append(piece, static_cast<std::size_t>(pn));
        const std::size_t ok = completeUtf8Prefix(pending);
        if (ok > 0) {
          const std::string out = pending.substr(0, ok);
          pending.erase(0, ok);
          res.text += out;
          if (onPiece && !onPiece(out)) {
            ++res.generatedTokens;
            res.stop = StopReason::Cancelled;
            break;
          }
        }
      }
      ++res.generatedTokens;
      if (pos + 1 >= nCtx_) {
        res.stop = StopReason::ContextFull;
        break;
      }
      const int rc = llama_decode(ctx_, llama_batch_get_one(&tok, 1));
      ++pos;
      if (rc == 2 || (rc != 0 && cancelled())) {
        res.stop = StopReason::Cancelled;
        break;
      }
      if (rc != 0) {
        res.status = core::Status::failure("llama_decode failed while generating (code " + std::to_string(rc) + ")");
        res.stop = StopReason::Error;
        break;
      }
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (secs > 0.0 && res.generatedTokens > 0) res.tokensPerSecond = res.generatedTokens / secs;
    llama_sampler_free(chain);
    return res;
  }

 private:
  llama_model* model_ = nullptr;
  llama_context* ctx_ = nullptr;
  ModelDetails details_;
  int nCtx_ = 0;
  int batch_ = 256;
  int threads_ = 1;
};

}  // namespace

bool llamaBackendAvailable() noexcept { return true; }
std::unique_ptr<InferenceEngine> createLlamaEngine() { return std::make_unique<LlamaEngine>(); }

}  // namespace screw::ai
