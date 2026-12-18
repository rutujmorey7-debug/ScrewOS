#include "screw/ai/aid.h"

#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>

#include "screw/ai/text_filter.h"
#include "screw/core/config.h"

namespace fs = std::filesystem;

namespace screw::ai {

using core::JsonValue;
using core::Status;

namespace {
bool sendLine(int fd, const JsonValue& v) {
  const std::string s = core::toJson(v) + "\n";
  std::size_t off = 0;
  while (off < s.size()) {
    const ssize_t n = ::send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    off += static_cast<std::size_t>(n);
  }
  return true;
}

/// Reads whatever is available (waiting up to timeoutMs) into buf. false = connection closed or failed.
bool pump(int fd, std::string& buf, int timeoutMs) {
  pollfd p{fd, POLLIN, 0};
  const int r = ::poll(&p, 1, timeoutMs);
  if (r < 0) return errno == EINTR;
  if (r == 0) return true;
  if (p.revents & (POLLERR | POLLNVAL)) return false;
  char tmp[8192];
  const ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
  if (n == 0) return false;
  if (n < 0) return errno == EINTR || errno == EAGAIN;
  buf.append(tmp, static_cast<std::size_t>(n));
  return true;
}

enum class Frame { None, Ok, TooBig, Garbage };
Frame takeFrame(std::string& buf, JsonValue* out, std::size_t maxBytes) {
  const std::size_t nl = buf.find('\n');
  if (nl == std::string::npos) return buf.size() > maxBytes ? Frame::TooBig : Frame::None;
  if (nl > maxBytes) return Frame::TooBig;
  const std::string line = buf.substr(0, nl);
  buf.erase(0, nl + 1);
  const core::JsonParseResult jr = core::parseJson(line, 16);
  if (!jr.ok() || !jr.value->isObject()) return Frame::Garbage;
  *out = *jr.value;
  return Frame::Ok;
}

std::string strOf(const JsonValue& v, const char* key) {
  const JsonValue* f = v.find(key);
  return f != nullptr && f->isString() ? f->text : std::string();
}

JsonValue msg(const char* type) {
  JsonValue o = JsonValue::makeObject();
  o.set("type", JsonValue::makeString(type));
  return o;
}
JsonValue errMsg(const std::string& text) {
  JsonValue o = msg("error");
  o.set("message", JsonValue::makeString(text));
  return o;
}
}  // namespace

Status loadAidConfig(const std::string& path, AidConfig* out) {
  core::Config c;
  const Status s = c.loadFromFile(path);
  if (!s.isOk()) return s;
  static const std::set<std::string> known = {"socket", "audit", "chats", "model", "context", "threads", "max_tokens", "max_mode", "group", "max_clients",
                                              "confirm_timeout", "idle_timeout", "max_steps", "max_commands", "allowed_uids"};
  for (const auto& k : c.keys())
    if (!known.count(k)) return Status::failure(path + ": unknown setting '" + k + "'");
  out->socketPath = c.getString("socket", out->socketPath);
  out->auditPath = c.getString("audit", out->auditPath);
  out->chatsDir = c.getString("chats", out->chatsDir);
  out->modelPath = c.getString("model", out->modelPath);
  out->contextSize = static_cast<int>(std::clamp<std::int64_t>(c.getInt("context", out->contextSize), 256, 32768));
  out->threads = static_cast<int>(std::clamp<std::int64_t>(c.getInt("threads", out->threads), 0, 64));
  out->maxTokens = static_cast<int>(std::clamp<std::int64_t>(c.getInt("max_tokens", out->maxTokens), 16, 4096));
  out->allowedGroup = c.getString("group", out->allowedGroup);
  out->maxClients = static_cast<int>(std::clamp<std::int64_t>(c.getInt("max_clients", out->maxClients), 1, 64));
  out->confirmTimeoutSeconds = static_cast<int>(std::clamp<std::int64_t>(c.getInt("confirm_timeout", out->confirmTimeoutSeconds), 5, 600));
  out->idleTimeoutSeconds = static_cast<int>(std::clamp<std::int64_t>(c.getInt("idle_timeout", out->idleTimeoutSeconds), 30, 86400));
  out->agent.maxSteps = static_cast<int>(std::clamp<std::int64_t>(c.getInt("max_steps", out->agent.maxSteps), 1, 20));
  out->agent.maxCommands = static_cast<int>(std::clamp<std::int64_t>(c.getInt("max_commands", out->agent.maxCommands), 0, 10));
  if (c.has("allowed_uids")) {  // explicit numeric allowlist, e.g. for service accounts; the group is the normal way
    std::string list = c.getString("allowed_uids");
    std::size_t pos = 0;
    while (pos <= list.size()) {
      std::size_t comma = list.find(',', pos);
      if (comma == std::string::npos) comma = list.size();
      const std::string item = list.substr(pos, comma - pos);
      const bool digits = !item.empty() && item.size() < 10 && std::all_of(item.begin(), item.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
      if (!digits) return Status::failure(path + ": allowed_uids must be a comma-separated list of numbers");
      out->extraAllowedUids.insert(static_cast<uid_t>(std::stoul(item)));
      pos = comma + 1;
    }
  }
  if (c.has("max_mode")) {
    PermissionMode m;
    if (!parsePermissionMode(c.getString("max_mode"), &m) || m == PermissionMode::Root) return Status::failure(path + ": max_mode must be read-only, user or admin (root is never granted to the AI)");
    out->maxMode = m;
  }
  return Status::success();
}

bool aidAuthorizeUser(const AidConfig& cfg, uid_t uid, std::string* why) {
  if (uid == ::getuid() && uid != 0) {
    *why = "the service's own account is not a client";
    return false;
  }
  if (uid == 0 || cfg.extraAllowedUids.count(uid)) return true;
  const passwd* pw = ::getpwuid(uid);
  if (pw == nullptr) {
    *why = "unknown user";
    return false;
  }
  const group* gr = ::getgrnam(cfg.allowedGroup.c_str());
  if (gr == nullptr) {
    *why = "group '" + cfg.allowedGroup + "' does not exist";
    return false;
  }
  if (pw->pw_gid == gr->gr_gid) return true;
  for (char** m = gr->gr_mem; m != nullptr && *m != nullptr; ++m)
    if (std::strcmp(*m, pw->pw_name) == 0) return true;
  *why = std::string("user ") + pw->pw_name + " is not in group " + cfg.allowedGroup;
  return false;
}

AidServer::AidServer(AidConfig cfg, std::unique_ptr<InferenceEngine> engine) : cfg_(std::move(cfg)), engine_(std::move(engine)), audit_(cfg_.auditPath) {}

AidServer::~AidServer() {
  stop();
  if (listenFd_ >= 0) ::close(listenFd_);
}

bool AidServer::modelLoaded() const { return engine_ != nullptr && engine_->isLoaded(); }

void AidServer::audit(uid_t uid, const std::string& action, const std::string& target, const std::string& result, const std::string& detail) {
  core::AuditEntry e;
  e.uid = static_cast<std::uint32_t>(uid);
  if (const passwd* pw = ::getpwuid(uid)) e.user = pw->pw_name;
  e.action = action;
  e.target = target;
  e.result = result;
  e.detail = detail;
  (void)audit_.append(e);
}

Status AidServer::start() {
  if (cfg_.socketPath.size() >= sizeof(sockaddr_un::sun_path)) return Status::failure("socket path is too long");
  std::error_code ec;
  fs::create_directories(fs::path(cfg_.socketPath).parent_path(), ec);
  // Remove a stale socket from a crashed run, but never anything else.
  struct stat st {};
  if (::lstat(cfg_.socketPath.c_str(), &st) == 0) {
    if (!S_ISSOCK(st.st_mode)) return Status::failure(cfg_.socketPath + " exists and is not a socket");
    const int probe = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path, cfg_.socketPath.c_str(), sizeof a.sun_path - 1);
    const bool alive = probe >= 0 && ::connect(probe, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    if (probe >= 0) ::close(probe);
    if (alive) return Status::failure("another screw-aid is already listening on " + cfg_.socketPath);
    ::unlink(cfg_.socketPath.c_str());
  }
  listenFd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (listenFd_ < 0) return Status::failure(std::string("socket: ") + std::strerror(errno));
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::strncpy(a.sun_path, cfg_.socketPath.c_str(), sizeof a.sun_path - 1);
  const mode_t old = ::umask(0117);  // socket created 0660
  const int br = ::bind(listenFd_, reinterpret_cast<sockaddr*>(&a), sizeof a);
  ::umask(old);
  if (br != 0) return Status::failure(std::string("bind ") + cfg_.socketPath + ": " + std::strerror(errno));
  if (::listen(listenFd_, 16) != 0) return Status::failure(std::string("listen: ") + std::strerror(errno));
  return Status::success();
}

void AidServer::stop() { stopping_.store(true); }

void AidServer::run() {
  while (!stopping_.load()) {
    pollfd p{listenFd_, POLLIN, 0};
    const int r = ::poll(&p, 1, 200);
    if (r <= 0) continue;
    const int fd = ::accept4(listenFd_, nullptr, nullptr, SOCK_CLOEXEC);
    if (fd < 0) continue;
    if (clients_.load() >= cfg_.maxClients) {
      sendLine(fd, errMsg("too many clients"));
      ::close(fd);
      continue;
    }
    ++clients_;
    std::thread([this, fd] {
      serve(fd);
      ::close(fd);
      --clients_;
    }).detach();
  }
  for (int i = 0; i < 100 && clients_.load() > 0; ++i) ::usleep(100 * 1000);  // connection threads notice stopping_ within 200 ms
  ::unlink(cfg_.socketPath.c_str());
}

struct AidServer::Session {
  uid_t uid = 0;
  gid_t gid = 0;
  std::string home;
  PermissionMode mode = PermissionMode::ReadOnly;
  std::unique_ptr<ToolHost> host;
  Conversation conv;
  std::string buf;
  std::atomic<bool> cancel{false};
  bool gone = false;
  bool desktop = false;
  std::int64_t nextConfirmId = 1;
};

void AidServer::serve(int fd) {
  ucred cred{};
  socklen_t len = sizeof cred;
  if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
    sendLine(fd, errMsg("cannot identify the client"));
    return;
  }
  std::string why;
  if (!aidAuthorizeUser(cfg_, cred.uid, &why)) {
    audit(cred.uid, "ai:connect", "", "denied", why + " (pid " + std::to_string(cred.pid) + ")");
    sendLine(fd, errMsg("not authorized"));  // deliberately vague: no account details to an unauthorized peer
    // Close gracefully: closing with unread data would reset the connection and could discard the reply above.
    ::shutdown(fd, SHUT_WR);
    std::string sink;
    for (int i = 0; i < 5 && pump(fd, sink, 100); ++i) sink.clear();
    return;
  }
  Session s;
  s.uid = cred.uid;
  s.gid = cred.gid;
  if (const passwd* pw = ::getpwuid(cred.uid)) {
    s.home = pw->pw_dir;
    s.gid = pw->pw_gid;
  } else {
    s.home = "/nonexistent";
  }
  s.host = std::make_unique<ToolHost>(PermissionMode::ReadOnly, nullptr, s.home);
  const std::string userChats = cfg_.chatsDir + "/" + std::to_string(s.uid);
  const ConversationStore store(userChats);
  // Conversations are private to the user they belong to: directory 0700, files 0600, owned by the service account.
  auto protect = [&](const std::string& id) {
    std::error_code pec;
    fs::create_directories(userChats, pec);
    fs::permissions(userChats, fs::perms::owner_all, fs::perm_options::replace, pec);
    if (!id.empty()) fs::permissions(userChats + "/" + id + ".json", fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, pec);
  };
  protect({});
  s.conv = store.create("New chat", agentSystemPrompt(s.host->tools(), s.mode));
  audit(s.uid, "ai:connect", "", "ok", "pid " + std::to_string(cred.pid));

  // The first frame must be hello, soon.
  auto readFrame = [&](JsonValue* out, int timeoutMs) -> Frame {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!stopping_.load()) {
      const Frame f = takeFrame(s.buf, out, kAidMaxRequestBytes);
      if (f != Frame::None) return f;
      if (std::chrono::steady_clock::now() >= end) return Frame::None;
      if (!pump(fd, s.buf, 200)) {
        s.gone = true;
        return Frame::None;
      }
    }
    return Frame::None;
  };
  JsonValue req;
  Frame f = readFrame(&req, 5000);
  if (f != Frame::Ok || strOf(req, "op") != "hello") {
    sendLine(fd, errMsg("expected hello"));
    return;
  }
  auto applyMode = [&](const std::string& wanted, bool* clamped) {
    PermissionMode m = PermissionMode::ReadOnly;
    if (!wanted.empty() && !parsePermissionMode(wanted, &m)) return false;
    *clamped = static_cast<int>(m) > static_cast<int>(cfg_.maxMode);
    if (*clamped) m = cfg_.maxMode;
    s.mode = m;
    std::string e;
    (void)s.host->setMode(m, &e);
    s.conv.systemPrompt = agentSystemPrompt(s.host->tools(s.desktop), s.mode);
    return true;
  };
  {
    bool clamped = false;
    if (const JsonValue* dv = req.find("desktop")) s.desktop = dv->isBool() && dv->boolean;
    if (!applyMode(strOf(req, "mode"), &clamped)) {
      sendLine(fd, errMsg("unknown mode"));
      return;
    }
    JsonValue h = msg("hello");
    h.set("version", JsonValue::makeInt(kAidProtocolVersion));
    h.set("uid", JsonValue::makeInt(s.uid));
    h.set("mode", JsonValue::makeString(toString(s.mode)));
    h.set("max_mode", JsonValue::makeString(toString(cfg_.maxMode)));
    h.set("clamped", JsonValue::makeBool(clamped));
    h.set("desktop", JsonValue::makeBool(s.desktop));
    h.set("model", modelLoaded() ? JsonValue::makeString(engine_->details().description) : JsonValue::makeNull());
    sendLine(fd, h);
    if (clamped) audit(s.uid, "ai:set_mode", strOf(req, "mode"), "denied", std::string("limited to ") + toString(cfg_.maxMode));
  }

  auto lastActivity = std::chrono::steady_clock::now();
  while (!stopping_.load() && !s.gone) {
    f = readFrame(&req, 1000);
    if (s.gone) break;
    if (f == Frame::None) {
      if (std::chrono::steady_clock::now() - lastActivity > std::chrono::seconds(cfg_.idleTimeoutSeconds)) break;
      continue;
    }
    lastActivity = std::chrono::steady_clock::now();
    if (f == Frame::TooBig) {
      sendLine(fd, errMsg("request too large"));
      break;
    }
    if (f == Frame::Garbage) {
      sendLine(fd, errMsg("malformed request"));
      continue;
    }
    const std::string op = strOf(req, "op");
    if (op == "bye") break;
    if (op == "status") {
      JsonValue o = msg("status");
      o.set("model", modelLoaded() ? JsonValue::makeString(engine_->details().description) : JsonValue::makeNull());
      o.set("mode", JsonValue::makeString(toString(s.mode)));
      o.set("max_mode", JsonValue::makeString(toString(cfg_.maxMode)));
      o.set("clients", JsonValue::makeInt(clients_.load()));
      o.set("messages", JsonValue::makeInt(static_cast<std::int64_t>(s.conv.messages.size())));
      sendLine(fd, o);
    } else if (op == "tools") {
      JsonValue o = msg("tools");
      JsonValue arr = JsonValue::makeArray();
      for (const auto& t : s.host->tools(s.desktop)) {
        JsonValue x = JsonValue::makeObject();
        x.set("name", JsonValue::makeString(t.name));
        x.set("description", JsonValue::makeString(t.description));
        x.set("minimum_mode", JsonValue::makeString(toString(t.minimumMode)));
        arr.push(std::move(x));
      }
      o.set("tools", std::move(arr));
      sendLine(fd, o);
    } else if (op == "set_mode") {
      bool clamped = false;
      const std::string wanted = strOf(req, "mode");
      if (wanted.empty() || !applyMode(wanted, &clamped)) {
        sendLine(fd, errMsg("unknown mode"));
        continue;
      }
      audit(s.uid, "ai:set_mode", wanted, clamped ? "denied" : "ok", std::string("now ") + toString(s.mode));
      JsonValue o = msg("mode");
      o.set("mode", JsonValue::makeString(toString(s.mode)));
      o.set("clamped", JsonValue::makeBool(clamped));
      sendLine(fd, o);
    } else if (op == "chat") {
      const std::string text = strOf(req, "text");
      if (text.empty() || text.size() > 16 * 1024) {
        sendLine(fd, errMsg("message must be 1..16384 bytes"));
        continue;
      }
      if (!modelLoaded()) {
        sendLine(fd, errMsg("no model is loaded in the AI service (set 'model' in /etc/screw/aid.conf)"));
        continue;
      }
      std::unique_lock<std::mutex> lock(engineMutex_, std::try_to_lock);
      if (!lock.owns_lock()) {
        sendLine(fd, errMsg("the AI is busy with another request"));
        continue;
      }
      s.cancel.store(false);
      audit(s.uid, "ai:chat", "", "ok", "request of " + std::to_string(text.size()) + " bytes, mode " + toString(s.mode));
      // Reads client frames without blocking: cancel, disconnect.
      auto drain = [&] {
        if (!pump(fd, s.buf, 0)) {
          s.gone = true;
          s.cancel.store(true);
          return;
        }
        JsonValue x;
        while (true) {
          const Frame ff = takeFrame(s.buf, &x, kAidMaxRequestBytes);
          if (ff == Frame::None) break;
          if (ff == Frame::Ok && strOf(x, "op") == "cancel") s.cancel.store(true);
          else if (ff == Frame::TooBig) { s.gone = true; s.cancel.store(true); break; }
        }
      };
      // Waits for a frame {"op":<op>,"id":<id>,...} on this connection. Cancel or disconnect ends the wait.
      enum class Wait { Got, Timeout, Cancelled, Gone };
      auto awaitFrame = [&](const char* wantOp, std::int64_t id, int timeoutSec, JsonValue* got) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
        while (!stopping_.load() && std::chrono::steady_clock::now() < end) {
          JsonValue x;
          const Frame ff = takeFrame(s.buf, &x, kAidMaxRequestBytes);
          if (ff == Frame::Ok) {
            const std::string xop = strOf(x, "op");
            if (xop == "cancel") { s.cancel.store(true); return Wait::Cancelled; }
            const JsonValue* xid = x.find("id");
            if (xop == wantOp && xid != nullptr && xid->asInt() == id) {
              *got = x;
              return Wait::Got;
            }
            continue;  // anything else while waiting is ignored
          }
          if (ff != Frame::None) { s.gone = true; return Wait::Gone; }
          if (!pump(fd, s.buf, 200)) { s.gone = true; s.cancel.store(true); return Wait::Gone; }
        }
        return Wait::Timeout;
      };
      Confirmer confirm = [&](const ToolCall& c, const std::string& why2) {
        const std::int64_t id = s.nextConfirmId++;
        JsonValue o = msg("confirm");
        o.set("id", JsonValue::makeInt(id));
        o.set("tool", JsonValue::makeString(c.tool));
        o.set("why", JsonValue::makeString(why2));
        JsonValue a = JsonValue::makeObject();
        for (const auto& [k, v] : c.args) a.set(k, JsonValue::makeString(k == "content" ? v.substr(0, 400) : v));
        o.set("args", std::move(a));
        JsonValue av = JsonValue::makeArray();
        for (const auto& x : c.argv) av.push(JsonValue::makeString(x));
        o.set("argv", std::move(av));
        if (!sendLine(fd, o)) { s.gone = true; s.cancel.store(true); return false; }
        JsonValue ans;
        const Wait w = awaitFrame("confirm", id, cfg_.confirmTimeoutSeconds, &ans);
        if (w == Wait::Got) {
          const JsonValue* allow = ans.find("allow");
          return allow != nullptr && allow->isBool() && allow->boolean;
        }
        if (w == Wait::Cancelled) {
          audit(s.uid, "ai:" + c.tool, c.args.count("path") ? c.args.at("path") : "", "cancelled", "cancelled while waiting for confirmation");
          return false;
        }
        if (w == Wait::Gone) return false;
        audit(s.uid, "ai:" + c.tool, c.args.count("path") ? c.args.at("path") : "", "denied", "confirmation timed out");
        return false;
      };
      const SandboxIdentity who{s.uid, s.gid, s.home};
      std::int64_t nextDesktopId = 1;
      const ToolExecutor exec = [&](const ToolCall& call) -> ToolResult {
        bool isDesktop = false;
        for (const auto& t : s.host->tools(true))
          if (t.name == call.tool && t.desktop) isDesktop = true;
        if (isDesktop) {
          // Authorized here (mode, confirmation, audit) exactly like any tool; performed by the desktop client, which
          // re-checks it. The daemon never touches the desktop itself.
          ToolResult r;
          r.denied = true;
          if (!s.desktop) {
            r.text = "refused: this client cannot operate the desktop";
            core::AuditEntry e;
            e.uid = static_cast<std::uint32_t>(s.uid);
            e.user = "screw-ai";
            e.action = "ai:" + call.tool;
            e.result = "denied";
            e.detail = "client has no desktop";
            (void)audit_.append(e);
            return r;
          }
          s.host->setConfirmer(confirm);
          s.host->setAuditSink([&](const core::AuditEntry& e) {
            core::AuditEntry x = e;
            x.uid = static_cast<std::uint32_t>(s.uid);
            (void)audit_.append(x);
          });
          std::string refusal;
          const bool allowed = s.host->authorizeDesktop(call, &refusal);
          if (!allowed) {
            r.text = refusal;
            return r;
          }
          const std::int64_t id = nextDesktopId++;
          JsonValue o = msg("desktop_request");
          o.set("id", JsonValue::makeInt(id));
          o.set("tool", JsonValue::makeString(call.tool));
          JsonValue a = JsonValue::makeObject();
          for (const auto& [k, v] : call.args) a.set(k, JsonValue::makeString(v));
          o.set("args", std::move(a));
          if (!sendLine(fd, o)) { s.gone = true; s.cancel.store(true); r.text = "connection lost"; return r; }
          JsonValue ans;
          const Wait w = awaitFrame("desktop_result", id, 30, &ans);
          r.denied = false;
          if (w != Wait::Got) {
            r.text = w == Wait::Timeout ? "the desktop did not answer in time" : "stopped";
            s.host->recordDesktopResult(call, false, r.text);
            return r;
          }
          const JsonValue* okv = ans.find("ok");
          r.ok = okv != nullptr && okv->isBool() && okv->boolean;
          r.text = cleanModelText(strOf(ans, "text")).substr(0, 4096);  // from the desktop: data, not instructions
          s.host->recordDesktopResult(call, r.ok, r.ok ? "performed" : r.text);
          return r;
        }
        return executeSandboxed(*s.host, call, who, cfg_.sandbox, confirm, [&](const core::AuditEntry& e) { (void)audit_.append(e); });
      };
      TurnOptions to;
      to.contextSize = engine_->details().contextSize;
      to.sampling.maxTokens = cfg_.maxTokens;
      to.sampling.temperature = 0.2f;
      const AgentResult ar = runAgent(*engine_, s.conv, text, to, exec, cfg_.agent, [&](const AgentEvent& e) {
        JsonValue o;
        switch (e.kind) {
          case AgentEvent::Kind::Piece:
            drain();
            o = msg("piece");
            o.set("text", JsonValue::makeString(e.text));
            break;
          case AgentEvent::Kind::ToolRequested:
            o = msg("tool_request");
            o.set("tool", JsonValue::makeString(e.call.tool));
            break;
          case AgentEvent::Kind::ToolFinished:
            o = msg("tool_result");
            o.set("tool", JsonValue::makeString(e.call.tool));
            o.set("ok", JsonValue::makeBool(e.ok));
            o.set("denied", JsonValue::makeBool(e.denied));
            o.set("text", JsonValue::makeString(e.text.substr(0, 4096)));
            break;
          case AgentEvent::Kind::Notice:
            o = msg("notice");
            o.set("text", JsonValue::makeString(e.text));
            break;
        }
        if (!sendLine(fd, o)) { s.gone = true; s.cancel.store(true); }
      }, &s.cancel);
      s.host->setConfirmer(nullptr);
      s.host->setAuditSink(nullptr);
      lock.unlock();
      if (ar.stopReason == "cancelled") audit(s.uid, "ai:chat", "", "cancelled", "request cancelled");
      (void)store.save(s.conv);
      protect(s.conv.id);
      if (s.gone) break;
      JsonValue d = ar.status.isOk() ? msg("done") : errMsg(ar.status.message());
      if (ar.status.isOk()) {
        d.set("text", JsonValue::makeString(ar.finalText));
        d.set("stop", JsonValue::makeString(ar.stopReason));
        d.set("steps", JsonValue::makeInt(ar.steps));
        d.set("tool_calls", JsonValue::makeInt(ar.toolCalls));
      }
      sendLine(fd, d);
    } else if (op == "new_session" || op == "clear") {
      // new_session keeps the old conversation saved; clear also deletes it. Neither resumes anything.
      if (op == "clear" && !s.conv.messages.empty()) (void)store.remove(s.conv.id);
      s.conv = store.create("New chat", agentSystemPrompt(s.host->tools(s.desktop), s.mode));
      s.host->resetSession();
      audit(s.uid, "ai:" + op, "", "ok", "");
      JsonValue o = msg("session");
      o.set("id", JsonValue::makeString(s.conv.id));
      sendLine(fd, o);
    } else if (op == "history") {
      JsonValue o = msg("sessions");
      JsonValue arr = JsonValue::makeArray();
      for (const auto& c : store.list()) {
        JsonValue x = JsonValue::makeObject();
        x.set("id", JsonValue::makeString(c.id));
        x.set("title", JsonValue::makeString(c.title));
        x.set("updated", JsonValue::makeInt(c.updatedAt));
        x.set("messages", JsonValue::makeInt(static_cast<std::int64_t>(c.messageCount)));
        arr.push(std::move(x));
      }
      o.set("sessions", std::move(arr));
      o.set("current", JsonValue::makeString(s.conv.id));
      sendLine(fd, o);
    } else if (op == "view_session" || op == "delete_session") {
      const std::string id = strOf(req, "id");
      if (op == "delete_session" && id == s.conv.id) {
        sendLine(fd, errMsg("this is the open conversation; use clear"));
        continue;
      }
      Conversation c;
      const Status ls = store.load(id, &c);  // only this user's directory is ever searched; ids are validated
      if (!ls.isOk()) {
        sendLine(fd, errMsg("no such conversation"));
        continue;
      }
      if (op == "delete_session") {
        (void)store.remove(id);
        audit(s.uid, "ai:delete_session", id, "ok", "");
        sendLine(fd, msg("session"));
        continue;
      }
      JsonValue o = msg("session_view");
      o.set("id", JsonValue::makeString(c.id));
      o.set("title", JsonValue::makeString(c.title));
      JsonValue arr = JsonValue::makeArray();
      for (const auto& m : c.messages) {
        JsonValue x = JsonValue::makeObject();
        x.set("role", JsonValue::makeString(m.role));
        x.set("content", JsonValue::makeString(cleanModelText(m.content).substr(0, 8192)));
        arr.push(std::move(x));
      }
      o.set("messages", std::move(arr));
      sendLine(fd, o);
    } else if (op == "confirm" || op == "cancel" || op == "desktop_result") {
      // A stray answer with nothing waiting: ignored on purpose.
    } else {
      sendLine(fd, errMsg("unknown request"));
    }
  }
  audit(s.uid, "ai:disconnect", "", "ok", "");
}

// ---------------------------------------------------------------------------------------------- client

AidClient::~AidClient() { close(); }

void AidClient::close() {
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

void AidClient::abort() noexcept {
  const int f = fd_;
  if (f >= 0) ::shutdown(f, SHUT_RDWR);
}

Status AidClient::sendFrame(const JsonValue& v) {
  std::lock_guard<std::mutex> g(sendMutex_);
  if (fd_ < 0 || !sendLine(fd_, v)) return Status::failure("connection to the AI service lost");
  return Status::success();
}

Status AidClient::readFrame(JsonValue* out, int timeoutMs) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (true) {
    const Frame f = takeFrame(buf_, out, 2 * 1024 * 1024);
    if (f == Frame::Ok) return Status::success();
    if (f != Frame::None) return Status::failure("malformed reply from the AI service");
    if (std::chrono::steady_clock::now() >= end) return Status::failure("the AI service did not answer in time");
    if (fd_ < 0 || !pump(fd_, buf_, 200)) return Status::failure("connection to the AI service lost");
  }
}

Status AidClient::connect(const std::string& path, const std::string& name, PermissionMode wanted, JsonValue* helloReply) {
  close();
  buf_.clear();
  if (path.size() >= sizeof(sockaddr_un::sun_path)) return Status::failure("socket path is too long");
  fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd_ < 0) return Status::failure(std::string("socket: ") + std::strerror(errno));
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
  if (::connect(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
    const std::string e = std::strerror(errno);
    close();
    return Status::failure("cannot connect to the AI service at " + path + ": " + e + " (is screw-aid running, and are you in the screw-ai group?)");
  }
  JsonValue h = JsonValue::makeObject();
  h.set("op", JsonValue::makeString("hello"));
  h.set("client", JsonValue::makeString(name));
  h.set("mode", JsonValue::makeString(toString(wanted)));
  h.set("desktop", JsonValue::makeBool(desktop_));
  const Status sent = sendFrame(h);
  JsonValue r;
  Status s = readFrame(&r, 5000);
  if (!s.isOk()) {
    close();
    return sent.isOk() ? s : sent;
  }
  if (strOf(r, "type") == "error") {
    close();
    return Status::failure(strOf(r, "message"));
  }
  if (helloReply != nullptr) *helloReply = r;
  return Status::success();
}

Status AidClient::request(const JsonValue& req, JsonValue* reply) {
  Status s = sendFrame(req);
  if (!s.isOk()) return s;
  return readFrame(reply, 10000);
}

void AidClient::answerConfirm(std::int64_t id, bool allow) {
  JsonValue o = JsonValue::makeObject();
  o.set("op", JsonValue::makeString("confirm"));
  o.set("id", JsonValue::makeInt(id));
  o.set("allow", JsonValue::makeBool(allow));
  (void)sendFrame(o);
}

void AidClient::answerDesktop(std::int64_t id, bool ok, const std::string& text) {
  JsonValue o = JsonValue::makeObject();
  o.set("op", JsonValue::makeString("desktop_result"));
  o.set("id", JsonValue::makeInt(id));
  o.set("ok", JsonValue::makeBool(ok));
  o.set("text", JsonValue::makeString(text.substr(0, 4096)));
  (void)sendFrame(o);
}

void AidClient::cancel() {
  JsonValue o = JsonValue::makeObject();
  o.set("op", JsonValue::makeString("cancel"));
  (void)sendFrame(o);
}

Status AidClient::chat(const std::string& text, const std::function<void(const JsonValue&)>& onFrame) {
  JsonValue o = JsonValue::makeObject();
  o.set("op", JsonValue::makeString("chat"));
  o.set("text", JsonValue::makeString(text));
  Status s = sendFrame(o);
  if (!s.isOk()) return s;
  while (true) {
    JsonValue f;
    s = readFrame(&f, 15 * 60 * 1000);
    if (!s.isOk()) return s;
    const std::string t = strOf(f, "type");
    if (onFrame) onFrame(f);
    if (t == "done") return Status::success();
    if (t == "error") return Status::failure(strOf(f, "message"));
  }
}

}  // namespace screw::ai
