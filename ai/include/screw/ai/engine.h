#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/status.h"

namespace screw::ai {

/// One chat turn. `role` is "system", "user" or "assistant".
struct ChatMessage {
  std::string role;
  std::string content;
  bool incomplete = false;  ///< Assistant reply that was stopped (cancel/limit/error) before it finished.
};

/// How to load a model. Everything is validated by the engine; nothing here is trusted.
struct EngineConfig {
  std::string modelPath;
  int contextSize = 2048;  ///< Tokens of context to allocate (clamped to the model's trained context).
  int threads = 0;         ///< 0 = pick from the number of hardware threads.
  int batchSize = 256;     ///< Prompt tokens processed per decode call.
  bool useMmap = true;     ///< Map the file instead of copying it into RAM (lower memory use).
};

struct SamplingParams {
  float temperature = 0.7f;  ///< 0 = greedy.
  int topK = 40;
  float topP = 0.95f;
  float minP = 0.05f;
  float repeatPenalty = 1.1f;
  std::uint32_t seed = 0xFFFFFFFFu;  ///< Default = random seed.
  int maxTokens = 512;               ///< Upper bound on generated tokens.
};

enum class StopReason { EndOfText, MaxTokens, Cancelled, ContextFull, Error };
const char* toString(StopReason r) noexcept;

struct GenerationResult {
  core::Status status = core::Status::success();
  std::string text;
  int promptTokens = 0;
  int generatedTokens = 0;
  StopReason stop = StopReason::EndOfText;
  double tokensPerSecond = 0.0;  ///< Measured generation speed (not prompt processing).
};

/// Called with each decoded piece of text as it is produced. Return false to stop generation.
using TokenCallback = std::function<bool(std::string_view piece)>;

struct ModelDetails {
  std::string description;  ///< As reported by the model file (architecture, size class, quantisation).
  std::uint64_t sizeBytes = 0;
  int trainContext = 0;
  int contextSize = 0;  ///< Context actually allocated.
  int threads = 0;
};

/// A text-generation backend. One instance owns at most one loaded model and is not thread-safe:
/// use it from one thread at a time (cancellation is the one cross-thread operation, through the
/// atomic flag passed to generate()).
class InferenceEngine {
 public:
  virtual ~InferenceEngine() = default;

  virtual core::Status load(const EngineConfig& config) = 0;
  virtual void unload() = 0;
  virtual bool isLoaded() const noexcept = 0;
  virtual ModelDetails details() const = 0;

  /// Number of tokens `text` occupies, or -1 if no model is loaded or tokenisation failed.
  virtual int countTokens(const std::string& text) const = 0;

  /// Renders messages with the model's own chat template, ending with the assistant prompt.
  /// The result already contains any beginning-of-sequence marker the model needs.
  virtual core::Status formatChat(const std::vector<ChatMessage>& messages, std::string* out) const = 0;

  /// Generates a continuation of `prompt` (as produced by formatChat). Streams pieces to `onPiece`.
  /// Stops on end of text, maxTokens, a full context, `onPiece` returning false, or `*cancel` becoming true.
  virtual GenerationResult generate(const std::string& prompt, const SamplingParams& params, const TokenCallback& onPiece,
                                    const std::atomic<bool>* cancel) = 0;
};

/// True when this build links the llama.cpp backend (cmake -DSCREW_LLAMA_DIR=...).
bool llamaBackendAvailable() noexcept;
/// The llama.cpp backend, or nullptr when it was not compiled in.
std::unique_ptr<InferenceEngine> createLlamaEngine();

}  // namespace screw::ai
