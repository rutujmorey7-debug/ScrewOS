#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "screw/ai/engine.h"

namespace screw::ai {

/// A saved chat. Persisted as one JSON file per conversation.
struct Conversation {
  std::string id;      ///< [a-z0-9-], 1..64 characters; also the file name.
  std::string title;
  std::string systemPrompt;
  std::vector<ChatMessage> messages;  ///< Never contains the system prompt.
  std::int64_t createdAt = 0;         ///< Unix seconds.
  std::int64_t updatedAt = 0;
};

struct ConversationSummary {
  std::string id;
  std::string title;
  std::int64_t updatedAt = 0;
  std::size_t messageCount = 0;
};

bool isValidConversationId(const std::string& id) noexcept;

/// File-backed conversation storage. Writes are atomic; a corrupt file is reported, never replaced silently.
class ConversationStore {
 public:
  explicit ConversationStore(std::string directory);

  /// New empty conversation with a fresh unique id (not saved until save()).
  Conversation create(const std::string& title = "New chat", const std::string& systemPrompt = {}) const;
  core::Status save(const Conversation& c) const;
  core::Status load(const std::string& id, Conversation* out) const;
  core::Status remove(const std::string& id) const;
  /// Newest first. Unreadable files are skipped and named in `*skipped` (if given).
  std::vector<ConversationSummary> list(std::vector<std::string>* skipped = nullptr) const;
  const std::string& directory() const noexcept { return dir_; }

 private:
  std::string pathFor(const std::string& id) const;
  std::string dir_;
};

struct TurnOptions {
  SamplingParams sampling;
  int contextSize = 2048;  ///< Must match what the engine was loaded with.
};

struct TurnResult {
  core::Status status = core::Status::success();
  GenerationResult generation;
  std::size_t droppedMessages = 0;  ///< Oldest messages left out of the prompt to fit the context.
  int promptBudget = 0;             ///< Tokens available for the prompt.
};

/// Chooses the most recent messages that fit in the prompt budget (context size minus the reply
/// allowance). Always keeps the system prompt and the final message; fails if even those do not fit.
core::Status buildPrompt(const InferenceEngine& engine, const Conversation& c, int contextSize, int maxReplyTokens,
                         std::string* prompt, std::size_t* dropped, int* budget);

/// Appends the user's message, generates the reply (streaming through `onPiece`) and appends it.
/// A stopped reply is kept and marked `incomplete`. If generation fails before producing anything,
/// the user's message is removed again so the conversation is left as it was.
TurnResult runTurn(InferenceEngine& engine, Conversation& c, const std::string& userText, const TurnOptions& options,
                   const TokenCallback& onPiece, const std::atomic<bool>* cancel);

}  // namespace screw::ai
