#include "screw/explorer/file_search.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "screw/explorer/path_utils.h"

namespace screw::explorer {

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

/// Matches one bracket set starting at pattern[i]=='['. Returns false if malformed.
bool matchSet(const std::string& p, std::size_t& i, char ch, bool& matched) {
  std::size_t j = i + 1;
  bool negate = false;
  if (j < p.size() && (p[j] == '!' || p[j] == '^')) {
    negate = true;
    ++j;
  }
  bool any = false;
  bool first = true;
  while (j < p.size() && (p[j] != ']' || first)) {
    first = false;
    char lo = p[j];
    if (lo == '\\' && j + 1 < p.size()) lo = p[++j];
    char hi = lo;
    if (j + 2 < p.size() && p[j + 1] == '-' && p[j + 2] != ']') {
      hi = p[j + 2];
      j += 2;
    }
    if (lower(lo) <= ch && ch <= lower(hi)) any = true;
    ++j;
  }
  if (j >= p.size()) return false;  // no closing ']'
  matched = any != negate;
  i = j + 1;
  return true;
}

bool hasGlobChars(const std::string& s) { return s.find_first_of("*?[") != std::string::npos; }

std::string lowerCopy(std::string s) {
  for (char& c : s) c = lower(c);
  return s;
}

}  // namespace

bool globMatch(const std::string& pattern, const std::string& name) {
  std::size_t p = 0, n = 0;
  std::size_t starP = std::string::npos, starN = 0;
  while (n < name.size()) {
    const char ch = lower(name[n]);
    bool advanced = false;
    if (p < pattern.size()) {
      const char pc = pattern[p];
      if (pc == '*') {
        starP = p++;
        starN = n;
        continue;
      }
      if (pc == '?') {
        ++p;
        ++n;
        advanced = true;
      } else if (pc == '[') {
        std::size_t next = p;
        bool matched = false;
        if (matchSet(pattern, next, ch, matched)) {
          if (matched) {
            p = next;
            ++n;
            advanced = true;
          }
        } else if (ch == '[') {  // malformed set: treat '[' literally
          ++p;
          ++n;
          advanced = true;
        }
      } else {
        char lit = pc;
        std::size_t used = 1;
        if (pc == '\\' && p + 1 < pattern.size()) {
          lit = pattern[p + 1];
          used = 2;
        }
        if (lower(lit) == ch) {
          p += used;
          ++n;
          advanced = true;
        }
      }
    }
    if (!advanced) {
      if (starP == std::string::npos) return false;
      p = starP + 1;
      n = ++starN;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

core::Status searchFiles(const SearchOptions& options, const std::atomic<bool>& cancel,
                         std::vector<SearchHit>& hits, SearchSummary& summary,
                         const std::function<void(const SearchHit&)>& onHit) {
  hits.clear();
  summary = {};
  const auto root = normalizePath(options.root);
  if (!root) return core::Status::failure("search root must be an absolute path");
  if (options.query.empty()) return core::Status::failure("empty search query");
  struct stat rootStat {};
  if (::stat(root->c_str(), &rootStat) != 0) {
    return core::Status::failure("cannot search '" + *root + "': " + std::strerror(errno));
  }
  if (!S_ISDIR(rootStat.st_mode)) return core::Status::failure("'" + *root + "' is not a directory");
  if (core::isVirtualFilesystemPath(*root) && !options.searchVirtualFilesystems) {
    return core::Status::failure("'" + *root + "' is a kernel interface (procfs/sysfs); searching it is "
                                 "disabled unless explicitly requested");
  }

  const bool glob = hasGlobChars(options.query);
  const std::string needle = glob ? options.query : lowerCopy(options.query);
  const auto matches = [&](const std::string& name) {
    return glob ? globMatch(needle, name) : lowerCopy(name).find(needle) != std::string::npos;
  };

  struct Frame {
    std::string path;
    std::size_t depth;
  };
  std::vector<Frame> stack{{*root, 0}};  // explicit stack: no recursion depth limit from deep trees
  const dev_t rootDev = rootStat.st_dev;

  while (!stack.empty()) {
    if (cancel.load()) {
      summary.cancelled = true;
      break;
    }
    const Frame frame = stack.back();
    stack.pop_back();
    DIR* dir = ::opendir(frame.path.c_str());
    if (dir == nullptr) {
      ++summary.skippedUnreadable;
      continue;
    }
    ++summary.directoriesVisited;
    const int dfd = ::dirfd(dir);
    std::vector<Frame> children;
    while (const dirent* ent = ::readdir(dir)) {
      if (cancel.load()) {
        summary.cancelled = true;
        break;
      }
      const std::string name = ent->d_name;
      if (name == "." || name == "..") continue;
      if (!options.includeHidden && name[0] == '.') continue;
      struct stat st {};
      if (::fstatat(dfd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;  // vanished or denied
      const std::string full = *root == "/" && frame.path == "/" ? "/" + name : frame.path + "/" + name;
      if (matches(name)) {
        SearchHit hit;
        hit.path = full;
        hit.type = S_ISDIR(st.st_mode)   ? core::FileType::Directory
                   : S_ISLNK(st.st_mode) ? core::FileType::Symlink
                   : S_ISREG(st.st_mode) ? core::FileType::Regular
                                         : core::FileType::Unknown;
        hit.sizeBytes = S_ISREG(st.st_mode) ? static_cast<std::uint64_t>(st.st_size) : 0;
        hits.push_back(hit);
        if (onHit) onHit(hit);
        if (hits.size() >= options.maxResults) {
          summary.truncated = true;
          break;
        }
      }
      if (S_ISDIR(st.st_mode) && frame.depth < options.maxDepth) {
        if (!options.crossMountPoints && st.st_dev != rootDev) {
          ++summary.skippedMounts;
        } else if (!options.searchVirtualFilesystems && core::isVirtualFilesystemPath(full)) {
          ++summary.skippedVirtual;
        } else {
          children.push_back({full, frame.depth + 1});
        }
      }
    }
    ::closedir(dir);
    if (summary.truncated || summary.cancelled) break;
    // Reverse so that the stack pops in directory order.
    for (auto it = children.rbegin(); it != children.rend(); ++it) stack.push_back(*it);
  }
  return core::Status::success();
}

}  // namespace screw::explorer
