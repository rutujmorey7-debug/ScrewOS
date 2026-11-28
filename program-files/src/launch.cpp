#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#include <cerrno>
#include <cstring>

#include "internal.h"

extern char** environ;

namespace screw::appfs {

using core::Status;

namespace {

template <class T>
Result<T> failure(std::string message) {
  Result<T> r;
  r.status = Status::failure(std::move(message));
  return r;
}

int exitCodeOf(int wstatus) {
  if (WIFEXITED(wstatus)) return WEXITSTATUS(wstatus);
  if (WIFSIGNALED(wstatus)) return 128 + WTERMSIG(wstatus);
  return -1;
}

}  // namespace

Result<LaunchResult> ScrewAppFS::launch_app(const std::string& id, const LaunchOptions& options) {
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) return failure<LaunchResult>(s.message());
  if (::geteuid() == 0 && !options.allowRunAsRoot) {
    return failure<LaunchResult>("refusing to start an app as root (uid 0); run SCREW OS as a normal user");
  }

  // Quick integrity check: the program that is about to run must be the one that was installed.
  std::vector<IndexEntry> index;
  if (auto s = read_index(id, index); !s.isOk()) return failure<LaunchResult>(s.message());
  const auto entry = std::find_if(index.begin(), index.end(), [&](const IndexEntry& e) { return e.path == info.manifest.entry; });
  if (entry == index.end()) return failure<LaunchResult>("entry point '" + info.manifest.entry + "' is not in the file index");
  {
    SafeRoot apps;
    std::string content;
    if (auto s = SafeRoot::open(info.appDir, apps); !s.isOk()) return failure<LaunchResult>(s.message());
    if (auto s = apps.readFile(entry->path, 256ULL * 1024 * 1024, content); !s.isOk()) {
      return failure<LaunchResult>("cannot read the entry point: " + s.message());
    }
    if (content.size() != entry->size || core::sha256Hex(content) != entry->sha256) {
      log("WARN", "launch of " + id + " refused: entry point was modified");
      return failure<LaunchResult>("the entry point was modified since installation; run repair first");
    }
  }
  const std::string program = info.appDir + "/" + entry->path;
  struct stat st {};
  if (::lstat(program.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || (st.st_mode & 0100) == 0) {
    return failure<LaunchResult>("the entry point is not an executable file");
  }
  if (auto s = create_storage_dirs(id, nullptr); !s.isOk()) return failure<LaunchResult>(s.message());

  // Everything the child needs is prepared before fork(): no allocation between fork and exec.
  std::vector<std::string> args{program};
  args.insert(args.end(), options.args.begin(), options.args.end());
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);

  std::vector<std::string> env;
  for (char** e = environ; e != nullptr && *e != nullptr; ++e) {
    if (std::strncmp(*e, "SCREW_APP_", 10) != 0) env.emplace_back(*e);
  }
  env.push_back("SCREW_APP_ID=" + id);
  env.push_back("SCREW_APP_DIR=" + info.appDir);
  env.push_back("SCREW_APP_DATA=" + info.dataDir);
  env.push_back("SCREW_APP_CONFIG=" + info.configDir);
  env.push_back("SCREW_APP_CACHE=" + info.cacheDir);
  std::vector<char*> envp;
  for (auto& e : env) envp.push_back(e.data());
  envp.push_back(nullptr);

  int pipeFds[2];
  if (::pipe2(pipeFds, O_CLOEXEC) != 0) return failure<LaunchResult>(std::string("pipe: ") + std::strerror(errno));
  const pid_t pid = ::fork();
  if (pid < 0) {
    const int err = errno;
    ::close(pipeFds[0]);
    ::close(pipeFds[1]);
    return failure<LaunchResult>(std::string("fork: ") + std::strerror(err));
  }
  if (pid == 0) {
    ::setsid();
    sigset_t none;
    sigemptyset(&none);
    ::sigprocmask(SIG_SETMASK, &none, nullptr);
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
#ifdef SYS_close_range
    // Do not leak descriptors of this process into the app (everything but the error pipe).
    if (pipeFds[1] > 3) ::syscall(SYS_close_range, 3U, static_cast<unsigned>(pipeFds[1]) - 1U, 4U /*CLOSE_RANGE_CLOEXEC*/);
    ::syscall(SYS_close_range, static_cast<unsigned>(pipeFds[1]) + 1U, ~0U, 4U);
#endif
    if (::chdir(info.dataDir.c_str()) == 0) ::execve(program.c_str(), argv.data(), envp.data());
    const int err = errno;
    const ssize_t ignored = ::write(pipeFds[1], &err, sizeof err);
    (void)ignored;
    ::_exit(127);
  }
  ::close(pipeFds[1]);
  int childErrno = 0;
  ssize_t got;
  do {
    got = ::read(pipeFds[0], &childErrno, sizeof childErrno);
  } while (got < 0 && errno == EINTR);
  ::close(pipeFds[0]);
  if (got == static_cast<ssize_t>(sizeof childErrno)) {
    int ws = 0;
    while (::waitpid(pid, &ws, 0) < 0 && errno == EINTR) {
    }
    log("ERROR", "launch " + id + " failed: " + std::strerror(childErrno));
    return failure<LaunchResult>(std::string("cannot start the app: ") + std::strerror(childErrno));
  }

  LaunchResult result;
  result.pid = pid;
  log("INFO", "launch " + id + " pid " + std::to_string(pid));
  if (options.wait) {
    int ws = 0;
    while (::waitpid(pid, &ws, 0) < 0) {
      if (errno != EINTR) return failure<LaunchResult>(std::string("waitpid: ") + std::strerror(errno));
    }
    result.exited = true;
    result.exitCode = exitCodeOf(ws);
  }
  Result<LaunchResult> r;
  r.status = Status::success();
  r.value = result;
  return r;
}

}  // namespace screw::appfs
