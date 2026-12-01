#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <string>

#include "screw/ai/conversation.h"
#include "screw/ai/tools.h"

namespace screw::ai {

/// The ONLY tool-call format SCREW accepts from a model:
///
///   <tool_call>{"tool":"read_file","args":{"path":"/etc/hostname"}}</tool_call>
///   <tool_call>{"tool":"run_command","argv":["ls","-l","/tmp"]}</tool_call>
///
/// One call per reply, nothing after the closing tag, strict JSON, a known tool, exactly the argument names that tool
/// takes, all values strings. Anything else is rejected and never executed (the model is told why and may retry a
/// limited number of times).
struct ParsedReply {
  enum class Kind { Final, Call, Invalid };
  Kind kind = Kind::Final;
  std::string prose;  ///< Text before the call (or the whole reply for Final).
  ToolCall call;
  std::string error;  ///< For Invalid: what was wrong, safe to show to the model.
};
ParsedReply parseModelReply(const std::string& reply);

/// System prompt that teaches the format. Contains no way to change permissions: the mode is not the model's to pick.
std::string agentSystemPrompt(const std::vector<ToolInfo>& tools, PermissionMode mode);

struct AgentLimits {
  int maxSteps = 6;       ///< Model replies per request.
  int maxToolCalls = 8;   ///< Tool executions per request.
  int maxCommands = 3;    ///< run_command executions per request.
  int maxInvalid = 2;     ///< Malformed calls tolerated per request.
  std::chrono::seconds maxTime{300};
};

struct AgentEvent {
  enum class Kind { Piece, ToolRequested, ToolFinished, Notice };
  Kind kind = Kind::Notice;
  std::string text;    ///< Piece text, notice, or tool output.
  ToolCall call;       ///< For ToolRequested / ToolFinished.
  bool ok = false;     ///< For ToolFinished.
  bool denied = false;
};
using AgentEventSink = std::function<void(const AgentEvent&)>;
/// Executes one validated call. Policy, confirmation and sandboxing live behind this function (ToolHost).
using ToolExecutor = std::function<ToolResult(const ToolCall&)>;

struct AgentResult {
  core::Status status = core::Status::success();
  std::string finalText;     ///< The model's last prose (the answer), or a note why the run stopped.
  std::string stopReason;    ///< "answer", "step-limit", "tool-limit", "command-limit", "invalid-calls", "repeat", "time", "cancelled", "error".
  int steps = 0;
  int toolCalls = 0;
  int invalidCalls = 0;
};

/// Runs the model/tool loop for one user request. The conversation gets every model reply and every (wrapped) tool
/// result, so what the model sees next is exactly what is saved.
AgentResult runAgent(InferenceEngine& engine, Conversation& conv, const std::string& userText, const TurnOptions& options,
                     const ToolExecutor& execute, const AgentLimits& limits, const AgentEventSink& onEvent, const std::atomic<bool>* cancel);

}  // namespace screw::ai
