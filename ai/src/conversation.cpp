#include "screw/ai/conversation.h"

#include <sys/stat.h>

#include <filesystem>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>

#include "screw/core/atomic_write.h"
#include "screw/core/file_utils.h"
#include "screw/core/json.h"

namespace screw::ai {

namespace {
constexpr std::size_t kMaxConversationBytes = 16U << 20;
constexpr std::size_t kMaxTitleBytes = 200;

std::int64_t nowSeconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool validRole(const std::string& r) { return r == "user" || r == "assistant"; }

std::string clampTitle(std::string t) {
  if (t.size() > kMaxTitleBytes) t.resize(kMaxTitleBytes);
  return t;
}
}  // namespace

const char* toString(StopReason r) noexcept {
  switch (r) {
    case StopReason::EndOfText: return "end of text";
    case StopReason::MaxTokens: return "token limit";
    case StopReason::Cancelled: return "cancelled";
    case StopReason::ContextFull: return "context full";
    case StopReason::Error: return "error";
  }
  return "unknown";
}

bool isValidConversationId(const std::string& id) noexcept {
  if (id.empty() || id.size() > 64) return false;
  return std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

ConversationStore::ConversationStore(std::string directory) : dir_(std::move(directory)) {}

std::string ConversationStore::pathFor(const std::string& id) const { return dir_ + "/" + id + ".json"; }

Conversation ConversationStore::create(const std::string& title, const std::string& systemPrompt) const {
  static const char* kHex = "0123456789abcdef";
  std::random_device rd;
  std::string id = "chat-";
  for (int i = 0; i < 12; ++i) id.push_back(kHex[rd() % 16]);
  Conversation c;
  c.id = id;
  c.title = clampTitle(title);
  c.systemPrompt = systemPrompt;
  c.createdAt = c.updatedAt = nowSeconds();
  return c;
}

core::Status ConversationStore::save(const Conversation& c) const {
  if (!isValidConversationId(c.id)) return core::Status::failure("invalid conversation id");
  {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);  // creates missing parents too (first run under ~/.local/share)
    if (ec) return core::Status::failure("cannot create " + dir_ + ": " + ec.message());
    ::chmod(dir_.c_str(), 0700);
  }
  using core::JsonValue;
  JsonValue root = JsonValue::makeObject();
  root.set("version", JsonValue::makeInt(1));
  root.set("id", JsonValue::makeString(c.id));
  root.set("title", JsonValue::makeString(clampTitle(c.title)));
  root.set("system", JsonValue::makeString(c.systemPrompt));
  root.set("created", JsonValue::makeInt(c.createdAt));
  root.set("updated", JsonValue::makeInt(c.updatedAt));
  JsonValue msgs = JsonValue::makeArray();
  for (const ChatMessage& m : c.messages) {
    JsonValue o = JsonValue::makeObject();
    o.set("role", JsonValue::makeString(m.role));
    o.set("content", JsonValue::makeString(m.content));
    if (m.incomplete) o.set("incomplete", JsonValue::makeBool(true));
    msgs.push(std::move(o));
  }
  root.set("messages", std::move(msgs));
  core::AtomicWriteOptions opts;
  opts.mode = 0600;
  return core::atomicWriteFile(pathFor(c.id), core::toJson(root, true), opts);
}

core::Status ConversationStore::load(const std::string& id, Conversation* out) const {
  if (!isValidConversationId(id)) return core::Status::failure("invalid conversation id");
  const auto text = core::readTextFile(pathFor(id), kMaxConversationBytes + 1);
  if (!text) return core::Status::failure("cannot read conversation " + id);
  if (text->size() > kMaxConversationBytes) return core::Status::failure("conversation file is too large");
  const auto parsed = core::parseJson(*text);
  if (!parsed.ok() || !parsed.value->isObject()) return core::Status::failure("conversation " + id + " is not valid JSON: " + parsed.error);
  const core::JsonValue& root = *parsed.value;
  Conversation c;
  const core::JsonValue* jid = root.find("id");
  if (jid == nullptr || !jid->isString() || jid->text != id) return core::Status::failure("conversation id does not match its file name");
  c.id = id;
  if (const auto* t = root.find("title"); t != nullptr && t->isString()) c.title = clampTitle(t->text);
  if (const auto* s = root.find("system"); s != nullptr && s->isString()) c.systemPrompt = s->text;
  if (const auto* v = root.find("created"); v != nullptr) c.createdAt = v->asInt().value_or(0);
  if (const auto* v = root.find("updated"); v != nullptr) c.updatedAt = v->asInt().value_or(0);
  const core::JsonValue* msgs = root.find("messages");
  if (msgs == nullptr || !msgs->isArray()) return core::Status::failure("conversation has no message list");
  for (const core::JsonValue& m : msgs->items) {
    const auto* role = m.find("role");
    const auto* content = m.find("content");
    if (role == nullptr || content == nullptr || !role->isString() || !content->isString() || !validRole(role->text))
      return core::Status::failure("conversation contains an invalid message");
    ChatMessage cm{role->text, content->text, false};
    if (const auto* inc = m.find("incomplete"); inc != nullptr && inc->isBool()) cm.incomplete = inc->boolean;
    c.messages.push_back(std::move(cm));
  }
  *out = std::move(c);
  return core::Status::success();
}

core::Status ConversationStore::remove(const std::string& id) const {
  if (!isValidConversationId(id)) return core::Status::failure("invalid conversation id");
  if (std::remove(pathFor(id).c_str()) != 0) return core::Status::failure("cannot delete conversation " + id);
  return core::Status::success();
}

std::vector<ConversationSummary> ConversationStore::list(std::vector<std::string>* skipped) const {
  std::vector<ConversationSummary> out;
  DIR* d = ::opendir(dir_.c_str());
  if (d == nullptr) return out;
  while (const dirent* e = ::readdir(d)) {
    const std::string name = e->d_name;
    if (name.size() < 6 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
    const std::string id = name.substr(0, name.size() - 5);
    Conversation c;
    if (!isValidConversationId(id) || !load(id, &c).isOk()) {
      if (skipped != nullptr) skipped->push_back(name);
      continue;
    }
    out.push_back({c.id, c.title, c.updatedAt, c.messages.size()});
  }
  ::closedir(d);
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.updatedAt != b.updatedAt ? a.updatedAt > b.updatedAt : a.id < b.id; });
  return out;
}

core::Status buildPrompt(const InferenceEngine& engine, const Conversation& c, int contextSize, int maxReplyTokens, std::string* prompt,
                         std::size_t* dropped, int* budget) {
  if (c.messages.empty()) return core::Status::failure("nothing to send");
  const int allowance = contextSize - maxReplyTokens;
  if (budget != nullptr) *budget = allowance;
  if (allowance < 16) return core::Status::failure("context size is too small for the requested reply length");
  auto render = [&](std::size_t first, std::string* text) {
    std::vector<ChatMessage> msgs;
    if (!c.systemPrompt.empty()) msgs.push_back({"system", c.systemPrompt, false});
    for (std::size_t i = first; i < c.messages.size(); ++i) msgs.push_back(c.messages[i]);
    return engine.formatChat(msgs, text);
  };
  // Drop the oldest messages until the rendered prompt fits; the newest message is always kept.
  for (std::size_t first = 0; first < c.messages.size(); ++first) {
    std::string text;
    const core::Status s = render(first, &text);
    if (!s.isOk()) return s;
    const int n = engine.countTokens(text);
    if (n < 0) return core::Status::failure("cannot count tokens");
    if (n <= allowance) {
      *prompt = std::move(text);
      if (dropped != nullptr) *dropped = first;
      return core::Status::success();
    }
  }
  return core::Status::failure("the latest message (with the system prompt) does not fit in the context window; "
                               "shorten it or raise the context size");
}

TurnResult runTurn(InferenceEngine& engine, Conversation& c, const std::string& userText, const TurnOptions& options,
                   const TokenCallback& onPiece, const std::atomic<bool>* cancel) {
  TurnResult r;
  if (!engine.isLoaded()) {
    r.status = core::Status::failure("no model is loaded");
    return r;
  }
  if (userText.empty()) {
    r.status = core::Status::failure("empty message");
    return r;
  }
  c.messages.push_back({"user", userText, false});
  std::string prompt;
  r.status = buildPrompt(engine, c, options.contextSize, options.sampling.maxTokens, &prompt, &r.droppedMessages, &r.promptBudget);
  if (!r.status.isOk()) {
    c.messages.pop_back();
    return r;
  }
  r.generation = engine.generate(prompt, options.sampling, onPiece, cancel);
  r.status = r.generation.status;
  const bool failed = !r.generation.status.isOk() || r.generation.stop == StopReason::Error;
  if (failed && r.generation.text.empty()) {
    c.messages.pop_back();
    return r;
  }
  ChatMessage reply{"assistant", r.generation.text, false};
  reply.incomplete = r.generation.stop != StopReason::EndOfText;
  c.messages.push_back(std::move(reply));
  c.updatedAt = nowSeconds();
  if (c.title == "New chat" && c.messages.size() <= 2) {
    std::string t = userText.substr(0, 48);
    std::replace(t.begin(), t.end(), '\n', ' ');
    c.title = t;
  }
  return r;
}

}  // namespace screw::ai
