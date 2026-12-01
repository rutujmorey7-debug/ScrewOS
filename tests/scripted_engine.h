#pragma once
// A SCRIPTED test double for InferenceEngine: replays fixed replies. It exists to test safety logic deterministically;
// it says nothing about how any real model behaves.
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "screw/ai/engine.h"

namespace screw_test {
class ScriptedEngine : public screw::ai::InferenceEngine {
 public:
  std::deque<std::string> replies;
  std::mutex mutex;
  std::vector<std::string> prompts;
  screw::core::Status load(const screw::ai::EngineConfig&) override { return screw::core::Status::success(); }
  void unload() override {}
  bool isLoaded() const noexcept override { return true; }
  screw::ai::ModelDetails details() const override { screw::ai::ModelDetails d; d.contextSize = 8192; d.description = "scripted test engine"; return d; }
  int countTokens(const std::string& t) const override { return static_cast<int>(t.size() / 4) + 1; }
  screw::core::Status formatChat(const std::vector<screw::ai::ChatMessage>& m, std::string* out) const override {
    out->clear();
    for (const auto& x : m) *out += x.role + ": " + x.content + "\n";
    return screw::core::Status::success();
  }
  screw::ai::GenerationResult generate(const std::string& prompt, const screw::ai::SamplingParams&, const screw::ai::TokenCallback& cb, const std::atomic<bool>*) override {
    std::lock_guard<std::mutex> lg(mutex);
    prompts.push_back(prompt);
    screw::ai::GenerationResult g;
    g.text = replies.empty() ? "done" : replies.front();
    if (!replies.empty()) replies.pop_front();
    if (cb) cb(g.text);
    g.generatedTokens = 1;
    return g;
  }
};
}  // namespace screw_test
