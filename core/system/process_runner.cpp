#include "screw/core/process_runner.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

extern char** environ;

namespace screw::core {

namespace {

constexpr std::size_t kMaxOutputBytes = 1U << 20;

void closeFd(int& fd) {
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

std::vector<std::string> buildEnvironment() {
  std::vector<std::string> env;
  for (char** e = environ; e != nullptr && *e != nullptr; ++e) {
    const std::string entry(*e);
    if (entry.rfind("LC_ALL=", 0) == 0 || entry.rfind("LANGUAGE=", 0) == 0) continue;
    env.push_back(entry);
  }
  env.emplace_back("LC_ALL=C");
  return env;
}

}  // namespace

CommandResult runCommand(const std::vector<std::string>& argv, std::chrono::milliseconds timeout) {
  CommandResult result;
  if (argv.empty() || argv[0].empty()) {
    result.startError = "empty command";
    return result;
  }

  int outPipe[2] = {-1, -1};
  int errPipe[2] = {-1, -1};
  if (::pipe2(outPipe, O_CLOEXEC) != 0 || ::pipe2(errPipe, O_CLOEXEC) != 0) {
    result.startError = std::string("pipe2 failed: ") + std::strerror(errno);
    closeFd(outPipe[0]); closeFd(outPipe[1]); closeFd(errPipe[0]); closeFd(errPipe[1]);
    return result;
  }

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&actions, outPipe[1], 1);
  posix_spawn_file_actions_adddup2(&actions, errPipe[1], 2);

  std::vector<char*> args;
  for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);

  const std::vector<std::string> envStrings = buildEnvironment();
  std::vector<char*> envp;
  for (const std::string& e : envStrings) envp.push_back(const_cast<char*>(e.c_str()));
  envp.push_back(nullptr);

  pid_t pid = 0;
  const int rc = ::posix_spawnp(&pid, argv[0].c_str(), &actions, nullptr, args.data(), envp.data());
  posix_spawn_file_actions_destroy(&actions);
  closeFd(outPipe[1]);
  closeFd(errPipe[1]);

  if (rc != 0) {
    result.startError = "cannot run '" + argv[0] + "': " + std::strerror(rc);
    closeFd(outPipe[0]);
    closeFd(errPipe[0]);
    return result;
  }
  result.started = true;

  const auto deadline = std::chrono::steady_clock::now() + timeout;
  int fds[2] = {outPipe[0], errPipe[0]};
  std::string* sinks[2] = {&result.stdoutText, &result.stderrText};

  while (fds[0] >= 0 || fds[1] >= 0) {
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    if (remaining.count() <= 0) {
      result.timedOut = true;
      break;
    }

    struct pollfd pfds[2];
    for (int i = 0; i < 2; ++i) {
      pfds[i].fd = fds[i];  // a negative fd is ignored by poll()
      pfds[i].events = POLLIN;
      pfds[i].revents = 0;
    }
    const int ready = ::poll(pfds, 2, static_cast<int>(remaining.count()));
    if (ready < 0) {
      if (errno == EINTR) continue;
      break;
    }
    for (int i = 0; i < 2; ++i) {
      if (fds[i] < 0 || pfds[i].revents == 0) continue;
      char buffer[4096];
      const ssize_t n = ::read(fds[i], buffer, sizeof buffer);
      if (n > 0) {
        if (sinks[i]->size() < kMaxOutputBytes) {
          const std::size_t room = kMaxOutputBytes - sinks[i]->size();
          sinks[i]->append(buffer, std::min(static_cast<std::size_t>(n), room));
          if (static_cast<std::size_t>(n) > room) result.outputTruncated = true;
        } else {
          result.outputTruncated = true;
        }
      } else if (n == 0 || errno != EINTR) {
        closeFd(fds[i]);
      }
    }
  }

  if (result.timedOut) ::kill(pid, SIGKILL);
  closeFd(fds[0]);
  closeFd(fds[1]);

  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) {
    result.exitCode = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    result.exitCode = -WTERMSIG(status);
  }
  return result;
}

}  // namespace screw::core
