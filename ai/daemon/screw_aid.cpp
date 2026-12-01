// screw-aid: the SCREW OS system AI service. Runs as the unprivileged account "screw-aid" (see
// packaging/systemd/screw-aid.service), holds the model and the agent loop, and serves authorized clients on a Unix
// socket. See docs/SCREW_AID.md.
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "screw/ai/aid.h"
#include "screw/core/version.h"

using namespace screw;

namespace {
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop.store(true); }

/// systemd Type=notify without libsystemd: one datagram to $NOTIFY_SOCKET.
void notifySystemd(const char* state) {
  const char* path = std::getenv("NOTIFY_SOCKET");
  if (path == nullptr || (path[0] != '/' && path[0] != '@')) return;
  const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::strncpy(a.sun_path, path, sizeof a.sun_path - 1);
  if (a.sun_path[0] == '@') a.sun_path[0] = '\0';
  const socklen_t len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + std::strlen(path));
  (void)::sendto(fd, state, std::strlen(state), MSG_NOSIGNAL, reinterpret_cast<sockaddr*>(&a), len);
  ::close(fd);
}
}  // namespace

int main(int argc, char** argv) {
  std::string configPath = "/etc/screw/aid.conf";
  bool checkOnly = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--config" && i + 1 < argc) configPath = argv[++i];
    else if (a == "--check-config") checkOnly = true;
    else if (a == "--version") { std::printf("screw-aid %s\n", core::kVersionString); return 0; }
    else { std::fprintf(stderr, "usage: screw-aid [--config FILE] [--check-config] [--version]\n"); return 2; }
  }
  ai::AidConfig cfg;
  if (::access(configPath.c_str(), R_OK) == 0) {
    const core::Status s = ai::loadAidConfig(configPath, &cfg);
    if (!s.isOk()) {
      std::fprintf(stderr, "screw-aid: %s\n", s.message().c_str());
      return 1;
    }
  } else {
    std::fprintf(stderr, "screw-aid: no config at %s, using defaults\n", configPath.c_str());
  }
  if (checkOnly) {
    std::printf("config ok: socket=%s model=%s max_mode=%s group=%s\n", cfg.socketPath.c_str(), cfg.modelPath.empty() ? "(none)" : cfg.modelPath.c_str(),
                ai::toString(cfg.maxMode), cfg.allowedGroup.c_str());
    return 0;
  }
  if (::geteuid() == 0) std::fprintf(stderr, "screw-aid: WARNING running as root. Tools never run as root, but the service should run as the 'screw-aid' account.\n");

  std::unique_ptr<ai::InferenceEngine> engine;
  if (!cfg.modelPath.empty()) {
    if (!ai::llamaBackendAvailable()) {
      std::fprintf(stderr, "screw-aid: this build has no inference backend; starting without a model\n");
    } else {
      engine = ai::createLlamaEngine();
      ai::EngineConfig ec;
      ec.modelPath = cfg.modelPath;
      ec.contextSize = cfg.contextSize;
      ec.threads = cfg.threads;
      const core::Status s = engine->load(ec);
      if (!s.isOk()) {
        std::fprintf(stderr, "screw-aid: cannot load model %s: %s (starting without a model)\n", cfg.modelPath.c_str(), s.message().c_str());
        engine.reset();
      } else {
        std::fprintf(stderr, "screw-aid: model loaded: %s\n", engine->details().description.c_str());
      }
    }
  } else {
    std::fprintf(stderr, "screw-aid: no model configured; chat requests will be answered with an error\n");
  }

  struct sigaction sa {};
  sa.sa_handler = onSignal;
  sigemptyset(&sa.sa_mask);
  ::sigaction(SIGTERM, &sa, nullptr);
  ::sigaction(SIGINT, &sa, nullptr);
  ::signal(SIGPIPE, SIG_IGN);

  ai::AidServer server(cfg, std::move(engine));
  const core::Status st = server.start();
  if (!st.isOk()) {
    std::fprintf(stderr, "screw-aid: %s\n", st.message().c_str());
    return 1;
  }
  std::thread watcher([&] {
    while (!g_stop.load()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    server.stop();
  });
  std::fprintf(stderr, "screw-aid: listening on %s (max mode %s)\n", cfg.socketPath.c_str(), ai::toString(cfg.maxMode));
  notifySystemd("READY=1\nSTATUS=serving\n");
  server.run();
  g_stop.store(true);
  watcher.join();
  notifySystemd("STOPPING=1\n");
  std::fprintf(stderr, "screw-aid: stopped\n");
  return 0;
}
