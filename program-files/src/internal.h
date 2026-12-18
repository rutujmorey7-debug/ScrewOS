#pragma once

// Private to the ScrewAppFS implementation files.
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "screw/appfs/screw_appfs.h"
#include "screw/core/json.h"
#include "screw/core/sha256.h"

namespace screw::appfs {

struct ScrewAppFS::Record {
  std::string id;
  std::string version;
  std::int64_t installedAt = 0;
  std::int64_t updatedAt = 0;
  bool system = false;
  std::vector<std::string> granted;
  std::string manifestSha256;
  std::string packageSha256;
};

struct ScrewAppFS::IndexEntry {
  std::string path;
  std::uint64_t size = 0;
  std::string sha256;
  bool executable = false;
};

struct ScrewAppFS::Lock {
  int fd = -1;
  Lock() = default;
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;
  ~Lock() {
    if (fd >= 0) ::close(fd);  // closing releases the flock
  }
};

/// One multi-step state change (install, update, restore), recorded in a journal so that a crash
/// at any point can be rolled back or completed on the next start.
struct ScrewAppFS::Txn {
  struct Swap {
    std::string finalPath;    ///< e.g. "apps/<id>" (relative to the root)
    std::string stagingPath;  ///< new content, below runtime/staging/
    std::string backupPath;   ///< where the old content is parked during the swap
    bool hadOld = false;
  };
  std::string op;  ///< "install" | "update" | "restore"
  std::string opId;
  std::string id;
  std::string oldVersion, newVersion;
  std::string packagePath;  ///< stored original package (relative), empty if none
  bool packageIsNew = false;
  std::vector<std::string> createdStorage;  ///< subset of "data", "config", "cache" created by this op
  std::vector<Swap> swaps;
  std::optional<std::string> oldRegistry, oldIndex;  ///< previous file contents (for rollback)
  std::string newRegistry, newIndex;                 ///< contents to write at commit
  std::string stagingRoot;                           ///< runtime/staging/<opId>
  std::string packageBytes;                          ///< encoded package to store (not journaled)
};

namespace detail {

inline std::int64_t nowSeconds() { return static_cast<std::int64_t>(std::time(nullptr)); }

inline std::string compactTimestamp(std::int64_t seconds) {
  const std::time_t t = static_cast<std::time_t>(seconds);
  struct tm tmv {};
  ::gmtime_r(&t, &tmv);
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y%m%dT%H%M%SZ", &tmv);
  return buf;
}

inline std::string isoTimestamp(std::int64_t seconds) {
  const std::time_t t = static_cast<std::time_t>(seconds);
  struct tm tmv {};
  ::gmtime_r(&t, &tmv);
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tmv);
  return buf;
}

std::string newOperationId();

/// Writes `content` as `dirAbsolute`/`name` atomically using SafeRoot (so links cannot redirect it).
core::Status writeIn(const std::string& dirAbsolute, const std::string& name, const std::string& content,
                     unsigned mode = 0600);
core::Status readIn(const std::string& dirAbsolute, const std::string& name, std::size_t maxBytes, std::string& out);

std::string recordToJson(const ScrewAppFS::Record& record);
bool recordFromJson(const std::string& text, ScrewAppFS::Record& out, std::string& error);
std::string indexToJson(const std::vector<ScrewAppFS::IndexEntry>& entries);
bool indexFromJson(const std::string& text, std::vector<ScrewAppFS::IndexEntry>& out, std::string& error);

std::string txnToJson(const ScrewAppFS::Txn& txn, const std::string& state);
bool txnFromJson(const std::string& text, ScrewAppFS::Txn& txn, std::string& state, std::string& error);

std::string desktopExecQuote(const std::string& path);
std::vector<ScrewAppFS::IndexEntry> buildIndex(const std::vector<packaging::ArchiveFile>& files);

}  // namespace detail
}  // namespace screw::appfs
