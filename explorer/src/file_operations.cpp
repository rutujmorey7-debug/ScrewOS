#include "screw/explorer/file_operations.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>

#include "screw/core/permissions.h"
#include "screw/explorer/path_utils.h"

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1 << 0)
#endif

namespace screw::explorer {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kChunk = 1024 * 1024;

std::string errnoText(int err) { return std::strerror(err); }

std::string realPathOf(const std::string& p) {
  char buf[PATH_MAX];
  return ::realpath(p.c_str(), buf) != nullptr ? std::string(buf) : std::string();
}

std::string homeDirectory() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] != '/') return {};
  return normalizePath(home).value_or("");
}

std::size_t depthOf(const std::string& normalized) {
  return static_cast<std::size_t>(std::count(normalized.begin(), normalized.end(), '/'));
}

bool isSameOrInside(const std::string& path, const std::string& dir) {
  return path == dir || (path.size() > dir.size() && path.compare(0, dir.size(), dir) == 0 &&
                         (dir == "/" || path[dir.size()] == '/'));
}

/// rename that refuses to replace an existing destination (race-free where the kernel supports it).
int renameNoReplace(const std::string& from, const std::string& to) {
#ifdef SYS_renameat2
  if (::syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0) return 0;
  if (errno != ENOSYS && errno != EINVAL) return -1;
#endif
  struct stat st {};
  if (::lstat(to.c_str(), &st) == 0) {
    errno = EEXIST;
    return -1;
  }
  return ::rename(from.c_str(), to.c_str());
}

bool validName(const std::string& name) {
  return !name.empty() && name != "." && name != ".." && name.size() <= 255 &&
         name.find('/') == std::string::npos && name.find('\0') == std::string::npos;
}

struct Context {
  const OperationOptions& options;
  OperationResult& result;
  Progress progress;

  bool cancelled() {
    if (options.cancel != nullptr && options.cancel->load()) {
      result.cancelled = true;
      return true;
    }
    return false;
  }
  void report(const std::string& current) {
    progress.current = current;
    if (options.progress) options.progress(progress);
  }
  void error(const std::string& message) { result.errors.push_back(message); }
};

std::string uniqueName(const std::string& directory, const std::string& name, bool isDirectory) {
  std::string stem = name, ext;
  if (!isDirectory) {
    const auto dot = name.rfind('.');
    if (dot != std::string::npos && dot > 0) {
      stem = name.substr(0, dot);
      ext = name.substr(dot);
    }
  }
  for (int i = 1; i < 10000; ++i) {
    const std::string candidate = stem + (i == 1 ? " (copy)" : " (copy " + std::to_string(i) + ")") + ext;
    struct stat st {};
    if (::lstat((directory + (directory == "/" ? "" : "/") + candidate).c_str(), &st) != 0 && errno == ENOENT) {
      return candidate;
    }
  }
  return {};
}

void prescan(const std::string& path, Progress& totals) {
  struct stat st {};
  if (::lstat(path.c_str(), &st) != 0) return;
  ++totals.itemsTotal;
  if (S_ISREG(st.st_mode)) totals.bytesTotal += static_cast<std::uint64_t>(st.st_size);
  if (!S_ISDIR(st.st_mode)) return;
  std::error_code ec;
  for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
       it.increment(ec)) {
    prescan(it->path().string(), totals);
  }
}

/// Copies one regular file; returns false (after reporting) on failure.
bool copyRegularFile(Context& ctx, const std::string& src, const std::string& dst, bool overwrite) {
  const int in = ::open(src.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (in < 0) {
    ctx.error("cannot read '" + src + "': " + errnoText(errno));
    return false;
  }
  struct stat st {};
  if (::fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) {
    ::close(in);
    ctx.error("'" + src + "' changed while copying or is not a regular file");
    return false;
  }
  const std::string dir = parentPath(dst);
  static std::atomic<unsigned> counter{0};
  const std::string tmp = dir + (dir == "/" ? "" : "/") + ".screw-copy." + std::to_string(::getpid()) + "." +
                          std::to_string(counter.fetch_add(1));
  const int out = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (out < 0) {
    ::close(in);
    ctx.error("cannot create a file in '" + dir + "': " + errnoText(errno));
    return false;
  }
  bool ok = true;
  std::string failure;
  std::unique_ptr<char[]> buffer(new char[kChunk]);
  std::uint64_t sinceReport = 0;
  while (true) {
    if (ctx.cancelled()) {
      ok = false;
      break;
    }
    const ssize_t n = ::read(in, buffer.get(), kChunk);
    if (n < 0) {
      if (errno == EINTR) continue;
      failure = "read error on '" + src + "': " + errnoText(errno);
      ok = false;
      break;
    }
    if (n == 0) break;
    std::size_t written = 0;
    while (written < static_cast<std::size_t>(n)) {
      const ssize_t w = ::write(out, buffer.get() + written, static_cast<std::size_t>(n) - written);
      if (w < 0) {
        if (errno == EINTR) continue;
        failure = "write error in '" + dir + "': " + errnoText(errno);
        ok = false;
        break;
      }
      written += static_cast<std::size_t>(w);
    }
    if (!ok) break;
    ctx.progress.bytesDone += static_cast<std::uint64_t>(n);
    sinceReport += static_cast<std::uint64_t>(n);
    if (sinceReport >= kChunk) {
      ctx.report(src);
      sinceReport = 0;
    }
  }
  if (ok) {
    const mode_t mode = st.st_mode & 0777U;  // setuid/setgid/sticky are deliberately dropped
    if (::fchmod(out, mode) != 0) {
      failure = "cannot set permissions on '" + dst + "': " + errnoText(errno);
      ok = false;
    }
  }
  if (ok) {
    const struct timespec times[2] = {st.st_atim, st.st_mtim};
    (void)::futimens(out, times);  // best effort: not preserving times is not a failure
    if (::fsync(out) != 0) {
      failure = "cannot flush '" + dst + "' to disk: " + errnoText(errno);
      ok = false;
    }
  }
  ::close(in);
  if (::close(out) != 0 && ok) {
    failure = "cannot finish writing '" + dst + "': " + errnoText(errno);
    ok = false;
  }
  if (ok) {
    const int rc = overwrite ? ::rename(tmp.c_str(), dst.c_str()) : renameNoReplace(tmp, dst);
    if (rc != 0) {
      failure = "cannot put '" + dst + "' in place: " + errnoText(errno);
      ok = false;
    }
  }
  if (!ok) {
    ::unlink(tmp.c_str());
    if (!failure.empty()) ctx.error(failure);
  }
  return ok;
}

/// Copies `src` to exactly `dst` (conflicts already resolved at the top level; nested conflicts
/// are resolved here). `merge` = dst is an existing directory that src's contents go into.
void copyEntry(Context& ctx, const std::string& src, const std::string& dst, bool overwriteTop) {
  if (ctx.cancelled()) return;
  struct stat st {};
  if (::lstat(src.c_str(), &st) != 0) {
    ctx.error("cannot inspect '" + src + "': " + errnoText(errno));
    return;
  }
  struct stat dstSt {};
  const bool dstExists = ::lstat(dst.c_str(), &dstSt) == 0;
  if (dstExists && dstSt.st_dev == st.st_dev && dstSt.st_ino == st.st_ino) {
    ctx.error("'" + src + "' and '" + dst + "' are the same item");
    return;
  }

  if (S_ISDIR(st.st_mode)) {
    bool created = false;
    if (dstExists) {
      if (!S_ISDIR(dstSt.st_mode)) {
        ctx.error("cannot replace '" + dst + "' (not a directory) with a directory");
        return;
      }
    } else if (::mkdir(dst.c_str(), 0700) != 0) {
      ctx.error("cannot create directory '" + dst + "': " + errnoText(errno));
      return;
    } else {
      created = true;
    }
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(src, ec), end; !ec && it != end; it.increment(ec)) {
      names.push_back(it->path().filename().string());
    }
    if (ec) ctx.error("cannot list '" + src + "': " + ec.message());
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
      if (ctx.cancelled()) return;
      const std::string childSrc = src + (src == "/" ? "" : "/") + name;
      std::string childDst = dst + "/" + name;
      struct stat childDstSt {};
      if (::lstat(childDst.c_str(), &childDstSt) == 0) {
        switch (ctx.options.conflict) {
          case ConflictPolicy::Skip:
            ++ctx.result.itemsSkipped;
            continue;
          case ConflictPolicy::KeepBoth: {
            struct stat cs {};
            const bool childIsDir = ::lstat(childSrc.c_str(), &cs) == 0 && S_ISDIR(cs.st_mode);
            const std::string alt = uniqueName(dst, name, childIsDir);
            if (alt.empty()) {
              ctx.error("no free name for '" + childDst + "'");
              continue;
            }
            childDst = dst + "/" + alt;
            break;
          }
          case ConflictPolicy::Fail:
            ctx.error("'" + childDst + "' already exists");
            continue;
          case ConflictPolicy::Overwrite:
            break;
        }
      }
      copyEntry(ctx, childSrc, childDst, ctx.options.conflict == ConflictPolicy::Overwrite);
    }
    if (created && !ctx.result.cancelled) {
      if (::chmod(dst.c_str(), st.st_mode & 0777U) != 0) {
        ctx.error("cannot set permissions on '" + dst + "': " + errnoText(errno));
      }
      const struct timespec times[2] = {st.st_atim, st.st_mtim};
      (void)::utimensat(AT_FDCWD, dst.c_str(), times, AT_SYMLINK_NOFOLLOW);
    }
    ++ctx.result.itemsDone;
    ++ctx.progress.itemsDone;
    ctx.report(dst);
    return;
  }

  if (dstExists && S_ISDIR(dstSt.st_mode)) {
    ctx.error("cannot replace directory '" + dst + "' with a file");
    return;
  }
  if (S_ISLNK(st.st_mode)) {
    char target[PATH_MAX];
    const ssize_t n = ::readlink(src.c_str(), target, sizeof target - 1);
    if (n < 0) {
      ctx.error("cannot read link '" + src + "': " + errnoText(errno));
      return;
    }
    target[n] = '\0';
    // Create under a temporary name, then rename: an overwrite never leaves the name missing.
    static std::atomic<unsigned> linkCounter{0};
    const std::string tmp = parentPath(dst) + "/.screw-link." + std::to_string(::getpid()) + "." +
                            std::to_string(linkCounter.fetch_add(1));
    if (::symlink(target, tmp.c_str()) != 0) {
      ctx.error("cannot create link '" + dst + "': " + errnoText(errno));
      return;
    }
    const int rc = (overwriteTop || dstExists) && ctx.options.conflict == ConflictPolicy::Overwrite
                       ? ::rename(tmp.c_str(), dst.c_str())
                       : renameNoReplace(tmp, dst);
    if (rc != 0) {
      ctx.error("cannot put link '" + dst + "' in place: " + errnoText(errno));
      ::unlink(tmp.c_str());
      return;
    }
  } else if (S_ISREG(st.st_mode)) {
    const bool overwrite = dstExists && ctx.options.conflict == ConflictPolicy::Overwrite;
    if (!copyRegularFile(ctx, src, dst, overwrite)) return;
  } else {
    ctx.error("'" + src + "' is a device, pipe or socket and is not copied");
    return;
  }
  ++ctx.result.itemsDone;
  ++ctx.progress.itemsDone;
  ctx.report(dst);
}

/// Common validation of a destination directory; returns an error message or empty.
std::string checkDestination(const std::string& dest) {
  if (dest.empty() || dest[0] != '/') return "destination must be an absolute path";
  if (core::isVirtualFilesystemPath(dest)) return "'" + dest + "' is a kernel interface; nothing can be stored there";
  struct stat st {};
  if (::stat(dest.c_str(), &st) != 0) return "cannot use '" + dest + "': " + errnoText(errno);
  if (!S_ISDIR(st.st_mode)) return "'" + dest + "' is not a directory";
  return {};
}

struct Plan {
  std::string src;
  std::string dst;
  bool exists = false;
  bool skip = false;
};

/// Resolves top-level conflicts for all sources before anything is touched. Returns false if
/// the whole operation must be refused.
bool planTransfers(Context& ctx, const std::vector<std::string>& sources, const std::string& destRaw,
                   bool destructiveSource, std::vector<Plan>& plans, std::string& destOut) {
  const auto dest = normalizePath(destRaw);
  if (!dest) {
    ctx.error("destination must be an absolute path");
    return false;
  }
  if (const auto problem = checkDestination(*dest); !problem.empty()) {
    ctx.error(problem);
    return false;
  }
  destOut = *dest;
  const std::string destReal = realPathOf(*dest);
  std::vector<std::string> used;
  for (const auto& raw : sources) {
    const auto src = normalizePath(raw);
    if (!src) {
      ctx.error("'" + raw + "' is not an absolute path");
      return false;
    }
    const std::string reason = destructiveSource ? protectionReason(*src)
                                                 : (*src == "/" ? "the root directory cannot be copied"
                                                    : core::isVirtualFilesystemPath(*src)
                                                        ? "kernel interfaces are not real files and are not copied"
                                                        : "");
    if (!reason.empty()) {
      ctx.error("'" + *src + "': " + reason);
      return false;
    }
    struct stat st {};
    if (::lstat(src->c_str(), &st) != 0) {
      ctx.error("cannot inspect '" + *src + "': " + errnoText(errno));
      return false;
    }
    if (S_ISDIR(st.st_mode)) {
      const std::string srcReal = realPathOf(*src);
      if (!srcReal.empty() && !destReal.empty() && isSameOrInside(destReal, srcReal)) {
        ctx.error("cannot copy or move '" + *src + "' into itself ('" + *dest + "')");
        return false;
      }
    }
    Plan plan;
    plan.src = *src;
    const std::string name = baseName(*src);
    plan.dst = *dest + (*dest == "/" ? "" : "/") + name;
    struct stat dstSt {};
    plan.exists = ::lstat(plan.dst.c_str(), &dstSt) == 0;
    if (plan.exists) {
      const bool same = dstSt.st_dev == st.st_dev && dstSt.st_ino == st.st_ino;
      switch (ctx.options.conflict) {
        case ConflictPolicy::Fail:
          ctx.error("'" + plan.dst + "' already exists");
          return false;
        case ConflictPolicy::Skip:
          plan.skip = true;
          break;
        case ConflictPolicy::Overwrite:
          if (same) {
            ctx.error("'" + *src + "' is already in '" + *dest + "'");
            return false;
          }
          break;
        case ConflictPolicy::KeepBoth: {
          const std::string alt = uniqueName(*dest, name, S_ISDIR(st.st_mode));
          if (alt.empty()) {
            ctx.error("no free name for '" + plan.dst + "'");
            return false;
          }
          plan.dst = *dest + (*dest == "/" ? "" : "/") + alt;
          plan.exists = false;
          break;
        }
      }
    }
    if (std::find(used.begin(), used.end(), plan.dst) != used.end()) {
      ctx.error("two sources would both become '" + plan.dst + "'");
      return false;
    }
    used.push_back(plan.dst);
    plans.push_back(std::move(plan));
  }
  return true;
}

// ---- recursive removal ------------------------------------------------------------------

bool removeAt(Context& ctx, int parentFd, const std::string& name, const std::string& path, dev_t dev) {
  if (ctx.cancelled()) return false;
  struct stat st {};
  if (::fstatat(parentFd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
    if (errno == ENOENT) return true;
    ctx.error("cannot inspect '" + path + "': " + errnoText(errno));
    return false;
  }
  if (!S_ISDIR(st.st_mode)) {
    if (::unlinkat(parentFd, name.c_str(), 0) != 0) {
      ctx.error("cannot delete '" + path + "': " + errnoText(errno));
      return false;
    }
    ++ctx.result.itemsDone;
    return true;
  }
  if (st.st_dev != dev) {
    ctx.error("'" + path + "' is another filesystem (mount point); it is not deleted");
    return false;
  }
  const int fd = ::openat(parentFd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) {
    ctx.error("cannot open '" + path + "': " + errnoText(errno));
    return false;
  }
  DIR* dir = ::fdopendir(fd);
  if (dir == nullptr) {
    ::close(fd);
    ctx.error("cannot read '" + path + "': " + errnoText(errno));
    return false;
  }
  std::vector<std::string> names;
  while (const dirent* ent = ::readdir(dir)) {
    const std::string n = ent->d_name;
    if (n != "." && n != "..") names.push_back(n);
  }
  bool ok = true;
  for (const auto& n : names) {
    if (!removeAt(ctx, ::dirfd(dir), n, path + "/" + n, dev)) ok = false;
    if (ctx.result.cancelled) {
      ::closedir(dir);
      return false;
    }
  }
  ::closedir(dir);
  if (!ok) return false;  // directory is not empty; do not try
  if (::unlinkat(parentFd, name.c_str(), AT_REMOVEDIR) != 0) {
    ctx.error("cannot remove directory '" + path + "': " + errnoText(errno));
    return false;
  }
  ++ctx.result.itemsDone;
  ctx.report(path);
  return true;
}

bool removeTree(Context& ctx, const std::string& path) {
  const std::string parent = parentPath(path);
  const int pfd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (pfd < 0) {
    ctx.error("cannot open '" + parent + "': " + errnoText(errno));
    return false;
  }
  struct stat st {};
  if (::fstatat(pfd, baseName(path).c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
    const int err = errno;
    ::close(pfd);
    ctx.error("cannot inspect '" + path + "': " + errnoText(err));
    return false;
  }
  const bool ok = removeAt(ctx, pfd, baseName(path), path, st.st_dev);
  ::close(pfd);
  return ok;
}

std::string defaultTrashRoot() {
  const char* xdg = std::getenv("XDG_DATA_HOME");
  if (xdg != nullptr && xdg[0] == '/') return std::string(xdg) + "/Trash";
  const std::string home = homeDirectory();
  return home.empty() ? std::string() : home + "/.local/share/Trash";
}

std::string percentEncode(const std::string& s) {
  std::string out;
  for (const char c : s) {
    const auto u = static_cast<unsigned char>(c);
    if (std::isalnum(u) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(c);
    } else {
      char buf[4];
      std::snprintf(buf, sizeof buf, "%%%02X", static_cast<unsigned>(u));
      out += buf;
    }
  }
  return out;
}

bool makeDirs(const std::string& path) {
  std::error_code ec;
  fs::create_directories(path, ec);
  if (ec) return false;
  (void)::chmod(path.c_str(), 0700);
  return true;
}

}  // namespace

namespace {
std::function<std::string(const std::string&)>& extraProtection() {
  static std::function<std::string(const std::string&)> callback;
  return callback;
}
}  // namespace

void setExtraProtection(std::function<std::string(const std::string&)> callback) { extraProtection() = std::move(callback); }

std::string protectionReason(const std::string& raw) {
  const auto path = normalizePath(raw);
  if (!path) return "not an absolute path";
  if (*path == "/") return "the root directory is protected";
  if (core::isVirtualFilesystemPath(*path)) return "kernel interfaces (procfs/sysfs) are not files you can change";
  if (depthOf(*path) < 2) return "top-level system directories such as /usr, /home or /etc are protected";
  const std::string home = homeDirectory();
  if (!home.empty() && isSameOrInside(home, *path)) {
    return *path == home ? "your home directory is protected" : "contains your home directory";
  }
  if (extraProtection()) {
    if (std::string reason = extraProtection()(*path); !reason.empty()) return reason;
  }
  return {};
}

OperationResult copyItems(const std::vector<std::string>& sources, const std::string& destinationDirectory,
                          const OperationOptions& options) {
  OperationResult result;
  Context ctx{options, result, {}};
  if (sources.empty()) {
    ctx.error("nothing to copy");
    return result;
  }
  std::vector<Plan> plans;
  std::string dest;
  if (!planTransfers(ctx, sources, destinationDirectory, false, plans, dest)) return result;
  for (const auto& p : plans) {
    if (!p.skip) prescan(p.src, ctx.progress);
  }
  for (const auto& plan : plans) {
    if (ctx.cancelled()) break;
    if (plan.skip) {
      ++result.itemsSkipped;
      continue;
    }
    const std::size_t errorsBefore = result.errors.size();
    copyEntry(ctx, plan.src, plan.dst, ctx.options.conflict == ConflictPolicy::Overwrite);
    if (result.errors.size() == errorsBefore && !result.cancelled) result.created.push_back(plan.dst);
  }
  return result;
}

OperationResult moveItems(const std::vector<std::string>& sources, const std::string& destinationDirectory,
                          const OperationOptions& options) {
  OperationResult result;
  Context ctx{options, result, {}};
  if (sources.empty()) {
    ctx.error("nothing to move");
    return result;
  }
  std::vector<Plan> plans;
  std::string dest;
  if (!planTransfers(ctx, sources, destinationDirectory, true, plans, dest)) return result;
  for (const auto& plan : plans) {
    if (ctx.cancelled()) break;
    if (plan.skip) {
      ++result.itemsSkipped;
      continue;
    }
    struct stat srcSt {}, dstSt {};
    const bool needsMerge = plan.exists && ::lstat(plan.src.c_str(), &srcSt) == 0 &&
                            ::lstat(plan.dst.c_str(), &dstSt) == 0 && (S_ISDIR(srcSt.st_mode) || S_ISDIR(dstSt.st_mode));
    if (!needsMerge) {
      const int rc = plan.exists ? ::rename(plan.src.c_str(), plan.dst.c_str())  // Overwrite of a file
                                 : renameNoReplace(plan.src, plan.dst);
      if (rc == 0) {
        ++result.itemsDone;
        result.created.push_back(plan.dst);
        continue;
      }
      if (errno != EXDEV) {
        ctx.error("cannot move '" + plan.src + "' to '" + plan.dst + "': " + errnoText(errno));
        continue;
      }
    }
    // Different filesystem (or directory merge): copy everything, delete the source only if complete.
    prescan(plan.src, ctx.progress);
    const std::size_t errorsBefore = result.errors.size();
    const std::uint64_t skippedBefore = result.itemsSkipped;
    copyEntry(ctx, plan.src, plan.dst, ctx.options.conflict == ConflictPolicy::Overwrite);
    if (result.cancelled) break;
    if (result.errors.size() != errorsBefore || result.itemsSkipped != skippedBefore) {
      ctx.error("'" + plan.src + "' was copied only partly, so it was NOT removed from its old location");
      continue;
    }
    OperationOptions noProgress;
    noProgress.cancel = options.cancel;
    OperationResult removal;
    Context removeCtx{noProgress, removal, {}};
    if (removeTree(removeCtx, plan.src)) {
      result.created.push_back(plan.dst);
    } else {
      for (const auto& e : removal.errors) ctx.error("copied, but the original could not be removed: " + e);
      result.cancelled = result.cancelled || removal.cancelled;
    }
  }
  return result;
}

OperationResult renameItem(const std::string& path, const std::string& newName) {
  OperationResult result;
  const auto norm = normalizePath(path);
  if (!norm) {
    result.errors.push_back("path must be absolute");
    return result;
  }
  if (const auto reason = protectionReason(*norm); !reason.empty()) {
    result.errors.push_back("'" + *norm + "': " + reason);
    return result;
  }
  if (!validName(newName)) {
    result.errors.push_back("'" + newName + "' is not a valid file name");
    return result;
  }
  const std::string target = parentPath(*norm) + (parentPath(*norm) == "/" ? "" : "/") + newName;
  if (target == *norm) {
    result.itemsDone = 1;
    return result;
  }
  if (renameNoReplace(*norm, target) != 0) {
    result.errors.push_back(errno == EEXIST ? "'" + newName + "' already exists"
                                            : "cannot rename '" + *norm + "': " + errnoText(errno));
    return result;
  }
  result.itemsDone = 1;
  result.created.push_back(target);
  return result;
}

OperationResult makeDirectory(const std::string& parent, const std::string& name) {
  OperationResult result;
  const auto dir = normalizePath(parent);
  if (!dir) {
    result.errors.push_back("parent must be an absolute path");
    return result;
  }
  if (const auto problem = checkDestination(*dir); !problem.empty()) {
    result.errors.push_back(problem);
    return result;
  }
  if (!validName(name)) {
    result.errors.push_back("'" + name + "' is not a valid folder name");
    return result;
  }
  const std::string target = *dir + (*dir == "/" ? "" : "/") + name;
  if (::mkdir(target.c_str(), 0777) != 0) {
    result.errors.push_back(errno == EEXIST ? "'" + name + "' already exists"
                                            : "cannot create '" + target + "': " + errnoText(errno));
    return result;
  }
  result.itemsDone = 1;
  result.created.push_back(target);
  return result;
}

OperationResult makeFile(const std::string& parent, const std::string& name) {
  OperationResult result;
  const auto dir = normalizePath(parent);
  if (!dir) {
    result.errors.push_back("parent must be an absolute path");
    return result;
  }
  if (const auto problem = checkDestination(*dir); !problem.empty()) {
    result.errors.push_back(problem);
    return result;
  }
  if (!validName(name)) {
    result.errors.push_back("'" + name + "' is not a valid file name");
    return result;
  }
  const std::string target = *dir + (*dir == "/" ? "" : "/") + name;
  const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0666);
  if (fd < 0) {
    result.errors.push_back(errno == EEXIST ? "'" + name + "' already exists" : "cannot create '" + target + "': " + errnoText(errno));
    return result;
  }
  ::close(fd);
  result.itemsDone = 1;
  result.created.push_back(target);
  return result;
}

OperationResult trashItems(const std::vector<std::string>& paths, const OperationOptions& options) {
  OperationResult result;
  Context ctx{options, result, {}};
  if (paths.empty()) {
    ctx.error("nothing to move to the trash");
    return result;
  }
  const std::string trash = options.trashRoot.empty() ? defaultTrashRoot() : options.trashRoot;
  if (trash.empty() || trash[0] != '/') {
    ctx.error("cannot locate the trash (HOME is not set)");
    return result;
  }
  const std::string filesDir = trash + "/files", infoDir = trash + "/info";
  if (!makeDirs(filesDir) || !makeDirs(infoDir)) {
    ctx.error("cannot create the trash folders in '" + trash + "'");
    return result;
  }
  const std::string trashReal = realPathOf(trash);
  for (const auto& raw : paths) {
    if (ctx.cancelled()) break;
    const auto path = normalizePath(raw);
    if (!path) {
      ctx.error("'" + raw + "' is not an absolute path");
      continue;
    }
    if (const auto reason = protectionReason(*path); !reason.empty()) {
      ctx.error("'" + *path + "': " + reason);
      continue;
    }
    struct stat st {};
    if (::lstat(path->c_str(), &st) != 0) {
      ctx.error("cannot inspect '" + *path + "': " + errnoText(errno));
      continue;
    }
    const std::string pathReal = S_ISLNK(st.st_mode) ? *path : realPathOf(*path);
    if (!trashReal.empty() && !pathReal.empty() && isSameOrInside(trashReal, pathReal)) {
      ctx.error("'" + *path + "' contains the trash itself");
      continue;
    }
    if (!trashReal.empty() && isSameOrInside(pathReal, trashReal)) {
      ctx.error("'" + *path + "' is already in the trash");
      continue;
    }
    // Reserve a unique name by creating its .trashinfo exclusively, then move the item.
    const std::string base = baseName(*path);
    std::string chosen, infoPath;
    int infoFd = -1;
    for (int i = 0; i < 10000 && infoFd < 0; ++i) {
      chosen = i == 0 ? base : base + "." + std::to_string(i + 1);
      infoPath = infoDir + "/" + chosen + ".trashinfo";
      infoFd = ::open(infoPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
      struct stat existing {};
      if (infoFd < 0 && errno != EEXIST) break;
      if (infoFd >= 0 && ::lstat((filesDir + "/" + chosen).c_str(), &existing) == 0) {  // orphaned file
        ::close(infoFd);
        ::unlink(infoPath.c_str());
        infoFd = -1;
      }
    }
    if (infoFd < 0) {
      ctx.error("cannot reserve a name in the trash for '" + *path + "'");
      continue;
    }
    char date[32];
    const std::time_t now = std::time(nullptr);
    struct tm tmv {};
    ::localtime_r(&now, &tmv);
    std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &tmv);
    const std::string body = "[Trash Info]\nPath=" + percentEncode(*path) + "\nDeletionDate=" + date + "\n";
    const bool infoWritten = ::write(infoFd, body.data(), body.size()) == static_cast<ssize_t>(body.size());
    ::close(infoFd);
    if (!infoWritten || renameNoReplace(*path, filesDir + "/" + chosen) != 0) {
      const int err = errno;
      ::unlink(infoPath.c_str());
      ctx.error(!infoWritten ? "cannot write trash info for '" + *path + "'"
                : err == EXDEV ? "'" + *path + "' is on a different filesystem than the trash; it was not deleted "
                                 "(use permanent delete if you really want it gone)"
                               : "cannot move '" + *path + "' to the trash: " + errnoText(err));
      continue;
    }
    ++result.itemsDone;
    result.created.push_back(filesDir + "/" + chosen);
  }
  return result;
}

OperationResult deletePermanently(const std::vector<std::string>& paths, const OperationOptions& options) {
  OperationResult result;
  Context ctx{options, result, {}};
  if (paths.empty()) {
    ctx.error("nothing to delete");
    return result;
  }
  std::vector<std::string> targets;
  for (const auto& raw : paths) {  // validate everything before deleting anything
    const auto path = normalizePath(raw);
    if (!path) {
      ctx.error("'" + raw + "' is not an absolute path");
      return result;
    }
    if (const auto reason = protectionReason(*path); !reason.empty()) {
      ctx.error("refusing to delete '" + *path + "': " + reason);
      return result;
    }
    targets.push_back(*path);
  }
  for (const auto& t : targets) {
    if (ctx.cancelled()) break;
    removeTree(ctx, t);
  }
  return result;
}

}  // namespace screw::explorer
