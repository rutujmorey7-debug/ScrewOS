#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "screw/core/status.h"

namespace screw::explorer {

/// Lexically normalizes an absolute path: collapses "//" and ".", resolves ".." against the text
/// (never above "/"). Returns nullopt for empty, relative or NUL-containing input.
///
/// Purely textual: it does not look at the filesystem, so "a/link/.." is resolved as if "link"
/// were a real directory (which differs from the kernel's answer when "link" is a symlink).
std::optional<std::string> normalizePath(std::string_view path);

/// "/a/b" + "c" -> "/a/b/c"; "/" + "c" -> "/c". `name` must not contain '/' or be empty, "." or "..".
std::optional<std::string> joinPath(std::string_view directory, std::string_view name);

/// Parent of a normalized absolute path; "/" has no parent (returns "/").
std::string parentPath(std::string_view path);

/// Last component of a path ("/" for the root).
std::string baseName(std::string_view path);

/// One clickable segment of a path bar.
struct Breadcrumb {
  std::string label;  ///< "/" for the root, otherwise the component name.
  std::string path;   ///< Absolute path up to and including this segment.
};

/// Segments from the root to `path` (which is normalized first). Empty for invalid input.
std::vector<Breadcrumb> breadcrumbs(std::string_view path);

/// Case-insensitive "natural" comparison: digit runs compare by numeric value, so "file2" sorts
/// before "file10". Returns <0, 0 or >0. Names that differ only in case or leading zeros compare
/// equal here; callers break ties with a byte comparison.
int naturalCompare(std::string_view a, std::string_view b);

/// Back/forward/up navigation for one file-manager pane or tab.
///
/// The history keeps at most `kMaxEntries` locations; going somewhere new discards the forward
/// part, like a web browser.
class NavigationHistory {
 public:
  static constexpr std::size_t kMaxEntries = 100;

  /// `initial` must be a valid absolute path (it is normalized); otherwise "/" is used.
  explicit NavigationHistory(std::string_view initial = "/");

  const std::string& current() const noexcept { return entries_[index_]; }
  bool canGoBack() const noexcept { return index_ > 0; }
  bool canGoForward() const noexcept { return index_ + 1 < entries_.size(); }
  bool canGoUp() const noexcept { return current() != "/"; }

  /// Goes to `path` (absolute, or relative to the current location). Navigating to the current
  /// location does nothing and succeeds.
  core::Status navigate(std::string_view path);

  /// Steps back/forward; returns false (and stays) if there is nowhere to go.
  bool back();
  bool forward();

  /// Navigates to the parent directory; returns false at "/".
  bool up();

 private:
  std::vector<std::string> entries_;
  std::size_t index_ = 0;
};

}  // namespace screw::explorer
