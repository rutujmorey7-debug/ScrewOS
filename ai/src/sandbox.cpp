#include "screw/ai/sandbox.h"

#include <poll.h>
#include <signal.h>
#include <linux/capability.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <grp.h>

#include "screw/ai/text_filter.h"
#include "screw/core/json.h"

namespace screw::ai {

namespace {
using core::JsonValue;

bool writeAll(int fd, const std::string& s) {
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

void sendLine(int fd, const JsonValue& v) { (void)writeAll(fd, core::toJson(v) + "\n"); }

/// Blocking line read with a deadline; returns false on EOF/timeout/overlong line.
bool readLine(int fd, std::string& buf, std::string* line, std::chrono::steady_clock::time_point deadline) {
  while (true) {
    const std::size_t nl = buf.find('\n');
    if (nl != std::string::npos) {
      *line = buf.substr(0, nl);
      buf.erase(0, nl + 1);
      return true;
    }
    if (buf.size() > 2 * 1024 * 1024) return false;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    if (left <= 0) return false;
    pollfd p{fd, POLLIN, 0};
    const int pr = ::poll(&p, 1, static_cast<int>(std::min<long long>(left, 1000)));
    if (pr < 0 && errno != EINTR) return false;
    if (pr > 0) {
      char tmp[8192];
      const ssize_t n = ::read(fd, tmp, sizeof tmp);
      if (n == 0) return false;
      if (n < 0) {
        if (errno == EINTR || errno == EAGAIN) continue;
        return false;
      }
      buf.append(tmp, static_cast<std::size_t>(n));
    }
  }
}

JsonValue callToJson(const ToolCall& c) {
  JsonValue o = JsonValue::makeObject();
  o.set("tool", JsonValue::makeString(c.tool));
  JsonValue a = JsonValue::makeObject();
  for (const auto& [k, v] : c.args) a.set(k, JsonValue::makeString(v));
  o.set("args", std::move(a));
  JsonValue av = JsonValue::makeArray();
  for (const auto& x : c.argv) av.push(JsonValue::makeString(x));
  o.set("argv", std::move(av));
  return o;
}

std::string str(const JsonValue& v, const char* k) {
  const JsonValue* f = v.find(k);
  return f != nullptr && f->isString() ? f->text : std::string();
}

[[noreturn]] void childMain(int fd, ToolHost& host, const ToolCall& call, const SandboxIdentity& who, const SandboxLimits& limits) {
  ::setpgid(0, 0);  // so the parent can kill the whole tree on timeout
  auto die = [&](const std::string& why) {
    JsonValue d = JsonValue::makeObject();
    d.set("t", JsonValue::makeString("done"));
    d.set("ok", JsonValue::makeBool(false));
    d.set("denied", JsonValue::makeBool(true));
    d.set("text", JsonValue::makeString("refused: " + why));
    d.set("tainted", JsonValue::makeBool(host.tainted()));
    sendLine(fd, d);
    ::_exit(0);
  };
  if (who.uid == 0) die("tools never run as root");
  if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) die("cannot lock privileges");
  auto lim = [](int res, unsigned long long v) {
    rlimit r{static_cast<rlim_t>(v), static_cast<rlim_t>(v)};
    return ::setrlimit(res, &r) == 0;
  };
  if (!lim(RLIMIT_CPU, limits.cpuSeconds) || (limits.addressSpaceBytes != 0 && !lim(RLIMIT_AS, limits.addressSpaceBytes)) || !lim(RLIMIT_FSIZE, limits.fileSizeBytes) ||
      !lim(RLIMIT_CORE, 0)) die("cannot apply resource limits");
  if (who.uid != ::getuid() || who.uid != ::geteuid()) {
    if (::setgroups(0, nullptr) != 0 || ::setresgid(who.gid, who.gid, who.gid) != 0 || ::setresuid(who.uid, who.uid, who.uid) != 0)
      die("cannot switch to the requesting user (the AI service lacks permission to act as that user)");
  }
  if (::getuid() != who.uid || ::geteuid() != who.uid) die("identity switch did not take effect");
  // The service holds CAP_SETUID/CAP_SETGID (ambient) only to be able to switch user. A process that changes between
  // non-root users keeps its capabilities, so they MUST be dropped explicitly or the tool could become root again.
  ::prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0);
  __user_cap_header_struct hdr{};
  __user_cap_data_struct data[2]{};
  hdr.version = _LINUX_CAPABILITY_VERSION_3;
  hdr.pid = 0;
  if (::syscall(SYS_capset, &hdr, data) != 0) die("cannot drop capabilities");
  __user_cap_data_struct check[2]{};
  hdr.version = _LINUX_CAPABILITY_VERSION_3;
  if (::syscall(SYS_capget, &hdr, check) != 0 || check[0].effective != 0 || check[0].permitted != 0 || check[1].effective != 0 || check[1].permitted != 0)
    die("capabilities were not dropped");
  if (::setuid(0) == 0 && who.uid != 0) die("privilege drop failed");  // must NOT be possible
  lim(RLIMIT_NPROC, limits.maxProcesses);  // after the switch: counts that user's processes

  std::string inbuf;
  host.setAuditSink([&](const core::AuditEntry& e) {
    JsonValue m = JsonValue::makeObject();
    m.set("t", JsonValue::makeString("audit"));
    m.set("action", JsonValue::makeString(e.action));
    m.set("target", JsonValue::makeString(e.target));
    m.set("result", JsonValue::makeString(e.result));
    m.set("detail", JsonValue::makeString(e.detail));
    sendLine(fd, m);
  });
  host.setConfirmer([&](const ToolCall& c, const std::string& why) {
    JsonValue m = JsonValue::makeObject();
    m.set("t", JsonValue::makeString("confirm"));
    m.set("call", callToJson(c));
    m.set("why", JsonValue::makeString(why));
    sendLine(fd, m);
    std::string line;
    if (!readLine(fd, inbuf, &line, std::chrono::steady_clock::now() + std::chrono::seconds(120))) return false;
    return line == "Y";
  });
  const ToolResult r = host.execute(call);
  JsonValue d = JsonValue::makeObject();
  d.set("t", JsonValue::makeString("done"));
  d.set("ok", JsonValue::makeBool(r.ok));
  d.set("denied", JsonValue::makeBool(r.denied));
  d.set("text", JsonValue::makeString(r.text));
  d.set("tainted", JsonValue::makeBool(host.tainted()));
  sendLine(fd, d);
  ::_exit(0);
}
}  // namespace

ToolResult executeSandboxed(ToolHost& host, const ToolCall& call, const SandboxIdentity& who, const SandboxLimits& limits, const Confirmer& confirm,
                            const std::function<void(const core::AuditEntry&)>& audit) {
  ToolResult res;
  res.denied = true;
  if (who.uid == 0) {
    res.text = "refused: tools never run as root";
    return res;
  }
  int sv[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
    res.denied = false;
    res.text = std::string("cannot start the tool process: ") + std::strerror(errno);
    return res;
  }
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(sv[0]);
    ::close(sv[1]);
    res.denied = false;
    res.text = std::string("cannot start the tool process: ") + std::strerror(errno);
    return res;
  }
  if (pid == 0) {
    ::close(sv[0]);
    childMain(sv[1], host, call, who, limits);
  }
  ::close(sv[1]);
  const int fd = sv[0];
  const auto deadline = std::chrono::steady_clock::now() + limits.wallTime;
  std::string buf, line;
  bool finished = false;
  std::string failure;
  while (true) {
    if (!readLine(fd, buf, &line, deadline)) {
      failure = std::chrono::steady_clock::now() >= deadline ? "the tool took too long and was stopped" : "the tool process ended unexpectedly";
      break;
    }
    const core::JsonParseResult jr = core::parseJson(line, 8);
    if (!jr.ok() || !jr.value->isObject()) continue;  // ignore garbage from the child
    const JsonValue& m = *jr.value;
    const std::string t = str(m, "t");
    if (t == "audit") {
      core::AuditEntry e;
      e.uid = static_cast<std::uint32_t>(who.uid);
      e.user = "screw-ai";
      e.action = str(m, "action");
      e.target = str(m, "target");
      e.result = str(m, "result");
      e.detail = str(m, "detail");
      if (audit) audit(e);
    } else if (t == "confirm") {
      ToolCall shown;
      if (const JsonValue* c = m.find("call")) {
        shown.tool = str(*c, "tool");
        if (const JsonValue* a = c->find("args"))
          for (const auto& [k, v] : a->members) shown.args[k] = v.text;
        if (const JsonValue* av = c->find("argv"))
          for (const auto& x : av->items) shown.argv.push_back(x.text);
      }
      const bool yes = confirm && confirm(shown, str(m, "why"));
      (void)writeAll(fd, yes ? "Y\n" : "N\n");
    } else if (t == "done") {
      res.ok = m.find("ok") != nullptr && m.find("ok")->boolean;
      res.denied = m.find("denied") != nullptr && m.find("denied")->boolean;
      res.text = cleanModelText(str(m, "text"));
      if (const JsonValue* ta = m.find("tainted")) host.setTainted(ta->boolean);
      finished = true;
      break;
    }
  }
  if (!finished) {
    ::kill(-pid, SIGKILL);  // the child's whole process group
    ::kill(pid, SIGKILL);
    res.ok = false;
    res.denied = false;
    res.text = failure;
    if (audit) {
      core::AuditEntry e;
      e.uid = static_cast<std::uint32_t>(who.uid);
      e.user = "screw-ai";
      e.action = "ai:" + call.tool;
      e.target = call.args.count("path") ? call.args.at("path") : (call.argv.empty() ? "" : call.argv[0]);
      e.result = "failed";
      e.detail = failure;
      audit(e);
    }
  }
  ::close(fd);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (finished && WIFSIGNALED(status)) {
    res.ok = false;
    res.text = "the tool process was killed by signal " + std::to_string(WTERMSIG(status));
  }
  return res;
}

}  // namespace screw::ai
