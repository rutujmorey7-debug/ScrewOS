#include "screw/explorer/trash_bin.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "screw/explorer/path_utils.h"

namespace screw::explorer {
namespace fs = std::filesystem;

std::string defaultTrashDirectory() {
  const char* xdg = std::getenv("XDG_DATA_HOME");
  if (xdg != nullptr && xdg[0] == '/') return std::string(xdg) + "/Trash";
  const char* home = std::getenv("HOME");
  return (home != nullptr && home[0] == '/') ? std::string(home) + "/.local/share/Trash" : std::string();
}

std::string percentDecode(const std::string& s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() + 0 && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
      out.push_back(static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)));
      i += 2;
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

namespace {
std::string rootOf(const std::string& r) { return r.empty() ? defaultTrashDirectory() : r; }

std::int64_t parseDate(const std::string& v) {
  std::tm tm{};
  if (std::sscanf(v.c_str(), "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6) return 0;
  tm.tm_year -= 1900;
  tm.tm_mon -= 1;
  tm.tm_isdst = -1;
  const std::time_t t = std::mktime(&tm);
  return t == static_cast<std::time_t>(-1) ? 0 : static_cast<std::int64_t>(t);
}
}  // namespace

std::vector<TrashEntry> listTrash(const std::string& trashRootIn) {
  std::vector<TrashEntry> out;
  const std::string root = rootOf(trashRootIn);
  if (root.empty()) return out;
  const std::string files = root + "/files", info = root + "/info";
  DIR* d = ::opendir(files.c_str());
  if (d == nullptr) return out;
  while (const dirent* e = ::readdir(d)) {
    const std::string name = e->d_name;
    if (name == "." || name == "..") continue;
    TrashEntry t;
    t.storedName = name;
    t.storedPath = files + "/" + name;
    t.infoPath = info + "/" + name + ".trashinfo";
    struct stat st {};
    if (::lstat(t.storedPath.c_str(), &st) == 0) {
      t.isDirectory = S_ISDIR(st.st_mode);
      t.sizeBytes = t.isDirectory ? 0 : static_cast<std::uint64_t>(st.st_size);
    }
    std::ifstream in(t.infoPath);
    std::string line;
    while (std::getline(in, line)) {
      if (line.rfind("Path=", 0) == 0) t.originalPath = percentDecode(line.substr(5));
      else if (line.rfind("DeletionDate=", 0) == 0) t.deletedAt = parseDate(line.substr(13));
    }
    if (!t.originalPath.empty() && t.originalPath[0] != '/') t.originalPath.clear();  // relative paths belong to other trash dirs
    t.originalName = t.originalPath.empty() ? name : baseName(t.originalPath);
    out.push_back(std::move(t));
  }
  ::closedir(d);
  std::sort(out.begin(), out.end(), [](const TrashEntry& a, const TrashEntry& b) {
    return a.deletedAt != b.deletedAt ? a.deletedAt > b.deletedAt : a.storedName < b.storedName;
  });
  return out;
}

namespace {
bool exists(const std::string& p) {
  struct stat st {};
  return ::lstat(p.c_str(), &st) == 0;
}
std::string copyName(const std::string& dir, const std::string& name) {
  std::string stem = name, ext;
  const auto dot = name.rfind('.');
  if (dot != std::string::npos && dot > 0) {
    stem = name.substr(0, dot);
    ext = name.substr(dot);
  }
  for (int i = 1; i < 10000; ++i) {
    const std::string c = stem + (i == 1 ? " (copy)" : " (copy " + std::to_string(i) + ")") + ext;
    if (!exists(dir + "/" + c)) return c;
  }
  return {};
}
}  // namespace

OperationResult restoreFromTrash(const std::vector<TrashEntry>& entries, ConflictPolicy conflict, const std::string&) {
  OperationResult r;
  for (const auto& e : entries) {
    if (e.originalPath.empty()) {
      r.errors.push_back("'" + e.storedName + "' has no record of its original location, so it cannot be restored");
      continue;
    }
    const std::string parent = parentPath(e.originalPath);
    std::string target = e.originalPath;
    if (!exists(e.storedPath)) {
      r.errors.push_back("'" + e.originalName + "' is no longer in the trash");
      continue;
    }
    std::error_code ec;
    if (!fs::exists(parent, ec)) {
      fs::create_directories(parent, ec);
      if (ec) {
        r.errors.push_back("cannot re-create '" + parent + "': " + ec.message());
        continue;
      }
    }
    if (exists(target)) {
      if (conflict == ConflictPolicy::Skip) {
        ++r.itemsSkipped;
        continue;
      }
      if (conflict == ConflictPolicy::KeepBoth) {
        const std::string n = copyName(parent, e.originalName);
        if (n.empty()) {
          r.errors.push_back("no free name for '" + e.originalName + "'");
          continue;
        }
        target = parent + "/" + n;
      } else {
        r.errors.push_back("'" + target + "' already exists");
        continue;
      }
    }
    if (::rename(e.storedPath.c_str(), target.c_str()) != 0) {
      r.errors.push_back("cannot restore '" + e.originalName + "': " + std::strerror(errno));
      continue;
    }
    ::unlink(e.infoPath.c_str());
    ++r.itemsDone;
    r.created.push_back(target);
  }
  return r;
}

OperationResult deleteFromTrash(const std::vector<TrashEntry>& entries, const std::string& trashRoot) {
  OperationResult r;
  const std::string root = rootOf(trashRoot);
  for (const auto& e : entries) {
    // Only ever delete inside <trash>/files: a forged entry must not point anywhere else.
    if (root.empty() || e.storedName.empty() || e.storedName.find('/') != std::string::npos || e.storedName == "." || e.storedName == "..") {
      r.errors.push_back("refusing to delete '" + e.storedName + "': not a trash item");
      continue;
    }
    const std::string path = root + "/files/" + e.storedName;
    std::error_code ec;
    if (exists(path)) {
      const auto n = fs::remove_all(path, ec);  // never follows symlinks
      (void)n;
      if (ec) {
        r.errors.push_back("cannot delete '" + e.originalName + "': " + ec.message());
        continue;
      }
    }
    ::unlink((root + "/info/" + e.storedName + ".trashinfo").c_str());
    ++r.itemsDone;
  }
  return r;
}

OperationResult emptyTrash(const std::string& trashRoot) { return deleteFromTrash(listTrash(trashRoot), trashRoot); }

}  // namespace screw::explorer
