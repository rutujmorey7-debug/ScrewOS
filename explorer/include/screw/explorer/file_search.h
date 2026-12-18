#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "screw/core/permissions.h"
#include "screw/core/status.h"

namespace screw::explorer {

/// True if `name` matches the shell-style glob `pattern` ('*' any run, '?' one character,
/// '[abc]' / '[a-z]' / '[!x]' sets). Case-insensitive for ASCII. '\' escapes the next character.
/// Matching is iterative (no exponential backtracking on patterns like "*a*a*a*b").
bool globMatch(const std::string& pattern, const std::string& name);

struct SearchOptions {
  std::string root;                 ///< Absolute directory to search below.
  std::string query;                ///< Substring (case-insensitive), or a glob if it has * ? [.
  bool includeHidden = false;       ///< Descend into / match dot-names.
  bool searchVirtualFilesystems = false;  ///< Allow descending into /proc and /sys.
  bool crossMountPoints = false;    ///< Stay on the root's device unless true.
  std::size_t maxResults = 10000;
  std::size_t maxDepth = 64;
};

struct SearchHit {
  std::string path;
  core::FileType type = core::FileType::Unknown;
  std::uint64_t sizeBytes = 0;
};

struct SearchSummary {
  std::size_t directoriesVisited = 0;
  std::size_t skippedUnreadable = 0;  ///< Directories that could not be opened.
  std::size_t skippedMounts = 0;
  std::size_t skippedVirtual = 0;
  bool truncated = false;   ///< maxResults reached.
  bool cancelled = false;
};

/// Searches file names below `options.root`. Symbolic links are reported but never followed, so
/// loops are impossible. `cancel` may be set from another thread; it is checked per entry.
/// `onHit` (optional) is called for every match as it is found.
core::Status searchFiles(const SearchOptions& options, const std::atomic<bool>& cancel,
                         std::vector<SearchHit>& hits, SearchSummary& summary,
                         const std::function<void(const SearchHit&)>& onHit = {});

}  // namespace screw::explorer
