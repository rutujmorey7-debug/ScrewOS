#include "screw/core/backup_store.h"

#include <fcntl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "screw/core/atomic_write.h"
#include "screw/core/file_utils.h"
#include "screw/core/flat_json.h"
#include "screw/core/sha256.h"

namespace screw::core {

namespace fs = std::filesystem;

namespace {

std::string makeId(std::chrono::system_clock::time_point now) {
  const std::time_t tt = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
  gmtime_r(&tt, &tm);
  std::uint32_t random = 0;
  if (::getrandom(&random, sizeof random, 0) != static_cast<ssize_t>(sizeof random)) {
    random = static_cast<std::uint32_t>(::getpid()) ^ static_cast<std::uint32_t>(now.time_since_epoch().count());
  }
  char buf[128];  // sized for the worst case of every int field, which the compiler cannot bound
  std::snprintf(buf, sizeof buf, "%04d%02d%02dT%02d%02d%02dZ-%08x", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                tm.tm_hour, tm.tm_min, tm.tm_sec, random);
  return buf;
}

std::optional<std::uint64_t> parseU64(const std::string& s) {
  if (s.empty()) return std::nullopt;
  char* end = nullptr;
  errno = 0;
  const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
  if (errno != 0 || *end != '\0') return std::nullopt;
  return v;
}

std::string metaJson(const BackupRecord& r) {
  return toFlatJson({JsonField::string("id", r.id), JsonField::string("path", r.originalPath),
                     JsonField::number("mode", r.mode), JsonField::number("uid", r.uid),
                     JsonField::number("gid", r.gid), JsonField::number("size", r.sizeBytes),
                     JsonField::string("sha256", r.sha256), JsonField::string("reason", r.reason),
                     JsonField::number("time", static_cast<std::uint64_t>(
                                                    std::chrono::system_clock::to_time_t(r.time)))});
}

std::optional<BackupRecord> parseMeta(std::string_view text, const std::string& expectedId) {
  const auto f = parseFlatJson(text);
  if (!f) return std::nullopt;
  for (const char* key : {"id", "path", "mode", "uid", "gid", "size", "sha256", "reason", "time"}) {
    if (f->find(key) == f->end()) return std::nullopt;
  }
  BackupRecord r;
  r.id = f->at("id");
  if (r.id != expectedId) return std::nullopt;  // the meta file must describe itself
  r.originalPath = f->at("path");
  const auto mode = parseU64(f->at("mode"));
  const auto uid = parseU64(f->at("uid"));
  const auto gid = parseU64(f->at("gid"));
  const auto size = parseU64(f->at("size"));
  const auto time = parseU64(f->at("time"));
  if (!mode || !uid || !gid || !size || !time || *mode > 07777 || *uid > 0xFFFFFFFFULL || *gid > 0xFFFFFFFFULL) {
    return std::nullopt;
  }
  r.mode = static_cast<unsigned>(*mode);
  r.uid = static_cast<std::uint32_t>(*uid);
  r.gid = static_cast<std::uint32_t>(*gid);
  r.sizeBytes = *size;
  r.sha256 = f->at("sha256");
  if (r.sha256.size() != 64) return std::nullopt;
  r.reason = f->at("reason");
  r.time = std::chrono::system_clock::from_time_t(static_cast<std::time_t>(*time));
  return r;
}

}  // namespace

BackupStore::BackupStore(std::string rootDir, std::uint64_t maxFileBytes)
    : root_(std::move(rootDir)), maxFileBytes_(maxFileBytes) {
  while (root_.size() > 1 && root_.back() == '/') root_.pop_back();
}

bool BackupStore::isValidId(std::string_view id) noexcept {
  // YYYYMMDDTHHMMSSZ-xxxxxxxx
  if (id.size() != 25) return false;
  for (std::size_t i = 0; i < id.size(); ++i) {
    const char c = id[i];
    if (i == 8) {
      if (c != 'T') return false;
    } else if (i == 15) {
      if (c != 'Z') return false;
    } else if (i == 16) {
      if (c != '-') return false;
    } else if (i < 16) {
      if (c < '0' || c > '9') return false;
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

Status BackupStore::ensureRoot() const {
  if (root_.empty()) return Status::failure("backup directory is empty");
  std::error_code ec;
  const bool existed = fs::exists(root_, ec);
  fs::create_directories(root_, ec);
  if (ec) return Status::failure("cannot create backup directory '" + root_ + "': " + ec.message());
  if (!existed) ::chmod(root_.c_str(), 0700);
  struct stat st {};
  if (::stat(root_.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
    return Status::failure("'" + root_ + "' is not a directory");
  }
  return Status::success();
}

Status BackupStore::backupFile(const std::string& path, const std::string& reason, BackupRecord& out) {
  if (path.empty() || path.front() != '/') return Status::failure("backup path must be absolute: '" + path + "'");
  if (Status s = ensureRoot(); !s) return s;

  // O_NOFOLLOW: a symlink is refused rather than silently backing up its target.
  const int src = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  if (src < 0) {
    const int err = errno;
    if (err == ELOOP) return Status::failure("cannot back up '" + path + "': it is a symbolic link");
    return Status::failure("cannot open '" + path + "' for backup: " + std::strerror(err));
  }
  struct stat st {};
  if (::fstat(src, &st) != 0 || !S_ISREG(st.st_mode)) {
    ::close(src);
    return Status::failure("cannot back up '" + path + "': not a regular file");
  }
  if (static_cast<std::uint64_t>(st.st_size) > maxFileBytes_) {
    ::close(src);
    return Status::failure("cannot back up '" + path + "': larger than the " + std::to_string(maxFileBytes_) +
                           "-byte limit");
  }

  BackupRecord rec;
  rec.id = makeId(std::chrono::system_clock::now());
  rec.originalPath = path;
  rec.mode = static_cast<unsigned>(st.st_mode) & 07777U;
  rec.uid = st.st_uid;
  rec.gid = st.st_gid;
  rec.reason = reason;
  rec.time = std::chrono::system_clock::now();

  const std::string finalData = dataPath(rec.id);
  const std::string tmpData = finalData + ".tmp";
  const int dst = ::open(tmpData.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (dst < 0) {
    const int err = errno;
    ::close(src);
    return Status::failure("cannot create backup file in '" + root_ + "': " + std::strerror(err));
  }

  const auto abort = [&](const std::string& why) {
    ::close(src);
    ::close(dst);
    ::unlink(tmpData.c_str());
    return Status::failure(why);
  };

  Sha256 hash;
  std::uint64_t total = 0;
  char buffer[65536];
  for (;;) {
    const ssize_t n = ::read(src, buffer, sizeof buffer);
    if (n < 0) {
      if (errno == EINTR) continue;
      return abort("cannot read '" + path + "': " + std::strerror(errno));
    }
    if (n == 0) break;
    total += static_cast<std::uint64_t>(n);
    if (total > maxFileBytes_) return abort("cannot back up '" + path + "': it grew beyond the size limit");
    hash.update(buffer, static_cast<std::size_t>(n));
    const char* p = buffer;
    std::size_t left = static_cast<std::size_t>(n);
    while (left > 0) {
      const ssize_t w = ::write(dst, p, left);
      if (w < 0) {
        if (errno == EINTR) continue;
        return abort(std::string("cannot write backup: ") + std::strerror(errno));
      }
      p += w;
      left -= static_cast<std::size_t>(w);
    }
  }
  if (::fsync(dst) != 0) return abort(std::string("cannot sync backup: ") + std::strerror(errno));
  ::close(src);
  if (::close(dst) != 0) {
    ::unlink(tmpData.c_str());
    return Status::failure(std::string("cannot close backup: ") + std::strerror(errno));
  }
  rec.sizeBytes = total;  // what was actually read, which may differ from the earlier stat
  rec.sha256 = hash.finalHex();

  if (::rename(tmpData.c_str(), finalData.c_str()) != 0) {
    const int err = errno;
    ::unlink(tmpData.c_str());
    return Status::failure(std::string("cannot finalize backup: ") + std::strerror(err));
  }

  AtomicWriteOptions options;
  options.mode = 0600;
  const Status meta = atomicWriteFile(metaPath(rec.id), metaJson(rec) + "\n", options);
  if (!meta) {
    ::unlink(finalData.c_str());
    return Status::failure("cannot write backup metadata: " + meta.message());
  }
  out = std::move(rec);
  return Status::success();
}

Status BackupStore::find(const std::string& id, BackupRecord& out) const {
  if (!isValidId(id)) return Status::failure("invalid backup id '" + id + "'");
  const std::optional<std::string> text = readTextFile(metaPath(id), 1U << 20);
  if (!text) return Status::failure("backup '" + id + "' not found");
  std::string_view line(*text);
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
  const std::optional<BackupRecord> rec = parseMeta(line, id);
  if (!rec) return Status::failure("backup '" + id + "' has damaged metadata");
  out = *rec;
  return Status::success();
}

Status BackupStore::list(std::vector<BackupRecord>& out, std::size_t* skipped) const {
  out.clear();
  if (skipped != nullptr) *skipped = 0;
  std::error_code ec;
  if (!fs::exists(root_, ec)) return Status::success();  // nothing backed up yet

  fs::directory_iterator it(root_, ec);
  if (ec) return Status::failure("cannot read backup directory '" + root_ + "': " + ec.message());
  for (const fs::directory_iterator end; it != end; it.increment(ec)) {
    if (ec) break;
    const std::string name = it->path().filename().string();
    if (name.size() <= 5 || name.substr(name.size() - 5) != ".meta") continue;
    const std::string id = name.substr(0, name.size() - 5);
    BackupRecord rec;
    if (find(id, rec)) {
      out.push_back(std::move(rec));
    } else if (skipped != nullptr) {
      ++*skipped;
    }
  }
  std::sort(out.begin(), out.end(), [](const BackupRecord& a, const BackupRecord& b) {
    return a.id > b.id;  // ids start with the UTC time, so this is newest first
  });
  return Status::success();
}

Status BackupStore::listFor(const std::string& originalPath, std::vector<BackupRecord>& out) const {
  std::vector<BackupRecord> all;
  if (Status s = list(all); !s) return s;
  out.clear();
  for (BackupRecord& r : all) {
    if (r.originalPath == originalPath) out.push_back(std::move(r));
  }
  return Status::success();
}

Status BackupStore::restore(const std::string& id, const RestoreOptions& options, RestoreResult& result) {
  BackupRecord rec;
  if (Status s = find(id, rec); !s) return s;

  const std::string target = options.targetOverride ? *options.targetOverride : rec.originalPath;
  if (target.empty() || target.front() != '/') return Status::failure("restore target must be absolute");

  // Verify the stored content before touching anything.
  const std::string data = dataPath(id);
  struct stat st {};
  if (::lstat(data.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
    return Status::failure("backup '" + id + "' is missing its data file");
  }
  if (static_cast<std::uint64_t>(st.st_size) != rec.sizeBytes || rec.sizeBytes > maxFileBytes_) {
    return Status::failure("backup '" + id + "' is damaged (size mismatch)");
  }
  const std::optional<std::string> content = readTextFile(data, static_cast<std::size_t>(rec.sizeBytes) + 1);
  if (!content || content->size() != rec.sizeBytes || sha256Hex(*content) != rec.sha256) {
    return Status::failure("backup '" + id + "' is damaged (checksum mismatch); nothing was restored");
  }

  struct stat targetStat {};
  const bool targetExists = ::lstat(target.c_str(), &targetStat) == 0;
  if (targetExists && !S_ISREG(targetStat.st_mode)) {
    return Status::failure("refusing to restore over '" + target + "': it is not a regular file");
  }

  RestoreResult out;
  out.restoredTo = target;
  if (targetExists && options.backupCurrent) {
    BackupRecord pre;
    if (Status s = backupFile(target, "before restore of " + id, pre); !s) {
      return Status::failure("cannot save the current version first: " + s.message());
    }
    out.preRestoreBackupId = pre.id;
  }

  AtomicWriteOptions write;
  write.mode = rec.mode;
  write.uid = rec.uid;
  write.gid = rec.gid;
  if (Status s = atomicWriteFile(target, *content, write); !s) return s;
  result = std::move(out);
  return Status::success();
}

Status BackupStore::remove(const std::string& id) {
  if (!isValidId(id)) return Status::failure("invalid backup id '" + id + "'");
  std::error_code ec;
  if (!fs::exists(metaPath(id), ec)) return Status::failure("backup '" + id + "' not found");
  // Remove the meta file first so the backup disappears from listings atomically.
  if (::unlink(metaPath(id).c_str()) != 0) {
    return Status::failure(std::string("cannot remove backup metadata: ") + std::strerror(errno));
  }
  if (::unlink(dataPath(id).c_str()) != 0 && errno != ENOENT) {
    return Status::failure(std::string("cannot remove backup data: ") + std::strerror(errno));
  }
  return Status::success();
}

}  // namespace screw::core
