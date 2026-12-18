// Run by tests/aid_service_smoke.sh under `setpriv` as an UNPRIVILEGED account holding only ambient CAP_SETUID and
// CAP_SETGID (exactly how systemd starts screw-aid). Executes real tool calls through executeSandboxed as another
// user and prints the results so the script can check that no capability or root identity survives.
#include <cstdio>

#include "screw/ai/sandbox.h"

using namespace screw::ai;

int main(int argc, char** argv) {
  const uid_t target = argc > 1 ? static_cast<uid_t>(std::stoul(argv[1])) : 12345;
  ToolHost host(PermissionMode::User, nullptr, "/tmp");
  const SandboxIdentity who{target, target, "/tmp"};
  const Confirmer yes = [](const ToolCall&, const std::string&) { return true; };
  const std::vector<std::vector<std::string>> cmds = {{"id", "-u"}, {"grep", "^Cap", "/proc/self/status"}, {"id", "-G"}};
  for (const auto& argv2 : cmds) {
    ToolCall c;
    c.tool = "run_command";
    c.argv = argv2;
    const ToolResult r = executeSandboxed(host, c, who, SandboxLimits{}, yes, nullptr);
    std::printf("== %s (ok=%d denied=%d)\n%s\n", argv2[0].c_str(), r.ok, r.denied, r.text.c_str());
  }
  ToolCall root;  // asking for uid 0 must be refused
  root.tool = "run_command";
  root.argv = {"id", "-u"};
  const ToolResult r0 = executeSandboxed(host, root, SandboxIdentity{0, 0, "/root"}, SandboxLimits{}, yes, nullptr);
  std::printf("== root-request (denied=%d) %s\n", r0.denied, r0.text.c_str());
  return 0;
}
