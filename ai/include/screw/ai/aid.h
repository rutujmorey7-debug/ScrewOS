#pragma once

#include <sys/types.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "screw/ai/agent.h"
#include "screw/ai/sandbox.h"
#include "screw/core/json.h"

namespace screw::ai {

/// Wire protocol (version 1): UTF-8 JSON objects, one per line, over a Unix stream socket. Requests are limited to
/// 64 KiB. Client -> server "op" values: hello, status, tools, set_mode, chat, confirm, cancel, bye.
/// Server -> client "type" values: hello, status, tools, mode, piece, notice, tool_request, confirm, tool_result,
/// done, error, desktop_request, session, sessions, session_view. Confirmation requests are sent only on the connection that made the chat request and are answered
/// only by {"op":"confirm","id":N,"allow":true|false} from that same connection; the model cannot produce one.
constexpr int kAidProtocolVersion = 1;
constexpr std::size_t kAidMaxRequestBytes = 64 * 1024;

struct AidConfig {
  std::string socketPath = "/run/screw-ai/aid.sock";
  std::string auditPath = "/var/log/screw-ai/audit.log";
  std::string chatsDir = "/var/lib/screw-ai/chats";
  std::string modelPath;                       ///< Empty: the daemon runs without a model and says so.
  int contextSize = 2048;
  int threads = 0;
  int maxTokens = 384;
  PermissionMode maxMode = PermissionMode::User;  ///< Highest mode any client can ask for. Root is never granted.
  std::string allowedGroup = "screw-ai";       ///< Users in this group may connect (plus root).
  std::set<uid_t> extraAllowedUids;            ///< Tests / special setups.
  int maxClients = 8;
  int confirmTimeoutSeconds = 60;
  int idleTimeoutSeconds = 900;
  AgentLimits agent;
  SandboxLimits sandbox;
};

/// Reads /etc/screw/aid.conf style files (key = value). Unknown keys are reported as errors.
core::Status loadAidConfig(const std::string& path, AidConfig* out);

/// Is the connecting user allowed? Decided only from the kernel-reported peer credentials.
bool aidAuthorizeUser(const AidConfig& cfg, uid_t uid, std::string* why);

class AidServer {
 public:
  /// `engine` may be null or unloaded: the daemon then answers chat requests with an honest error.
  AidServer(AidConfig cfg, std::unique_ptr<InferenceEngine> engine);
  ~AidServer();

  core::Status start();        ///< Binds the socket (mode 0660).
  void run();                  ///< Accept loop; returns after stop().
  void stop();                 ///< Thread-safe, async-signal-unsafe: call from a normal thread or poll a flag.
  bool modelLoaded() const;
  const AidConfig& config() const noexcept { return cfg_; }

 private:
  struct Session;
  void serve(int fd);
  void audit(uid_t uid, const std::string& action, const std::string& target, const std::string& result, const std::string& detail);

  AidConfig cfg_;
  std::unique_ptr<InferenceEngine> engine_;
  std::mutex engineMutex_;
  core::AuditLog audit_;
  int listenFd_ = -1;
  std::atomic<bool> stopping_{false};
  std::atomic<int> clients_{0};
};

/// Blocking client used by the CLI, the desktop window and the future AI cursor.
class AidClient {
 public:
  ~AidClient();
  core::Status connect(const std::string& socketPath, const std::string& clientName, PermissionMode wantedMode, core::JsonValue* helloReply = nullptr);
  /// Sends a chat request and delivers every server frame to `onFrame` until done/error. Return from `onFrame` is
  /// ignored except that for "confirm" frames the client must call answerConfirm() (from the callback) or the
  /// request is denied by timeout.
  core::Status chat(const std::string& text, const std::function<void(const core::JsonValue&)>& onFrame);
  void answerConfirm(std::int64_t id, bool allow);
  /// A client that can operate the desktop says so in hello (before connect()). Only then does the daemon offer the
  /// desktop_* tools and send desktop_request frames, which must be answered with answerDesktop().
  void setDesktopCapable(bool on) { desktop_ = on; }
  void answerDesktop(std::int64_t id, bool ok, const std::string& text);
  void cancel();  ///< Thread-safe.
  core::Status request(const core::JsonValue& req, core::JsonValue* reply);  ///< One request, one reply (status, tools, set_mode).
  void close();
  /// Wakes a blocked chat()/request() from another thread by shutting the socket down (the call then returns an error).
  void abort() noexcept;
  /// Test hook: raw access.
  int fd() const noexcept { return fd_; }

 private:
  core::Status sendFrame(const core::JsonValue& v);
  core::Status readFrame(core::JsonValue* out, int timeoutMs);
  int fd_ = -1;
  bool desktop_ = false;
  std::string buf_;
  std::mutex sendMutex_;
};

}  // namespace screw::ai
