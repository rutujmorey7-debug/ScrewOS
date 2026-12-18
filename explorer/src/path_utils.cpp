#include "screw/explorer/path_utils.h"

#include <cctype>

namespace screw::explorer {

namespace {

std::vector<std::string_view> splitComponents(std::string_view path) {
  std::vector<std::string_view> parts;
  std::size_t pos = 0;
  while (pos <= path.size()) {
    std::size_t end = path.find('/', pos);
    if (end == std::string_view::npos) end = path.size();
    parts.push_back(path.substr(pos, end - pos));
    pos = end + 1;
  }
  return parts;
}

}  // namespace

std::optional<std::string> normalizePath(std::string_view path) {
  if (path.empty() || path.front() != '/') return std::nullopt;
  if (path.find('\0') != std::string_view::npos) return std::nullopt;

  std::vector<std::string_view> stack;
  for (const std::string_view part : splitComponents(path)) {
    if (part.empty() || part == ".") continue;
    if (part == "..") {
      if (!stack.empty()) stack.pop_back();
      continue;
    }
    stack.push_back(part);
  }
  if (stack.empty()) return std::string("/");
  std::string out;
  for (const std::string_view part : stack) {
    out.push_back('/');
    out.append(part);
  }
  return out;
}

std::optional<std::string> joinPath(std::string_view directory, std::string_view name) {
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string_view::npos ||
      name.find('\0') != std::string_view::npos) {
    return std::nullopt;
  }
  const auto base = normalizePath(directory);
  if (!base) return std::nullopt;
  return *base == "/" ? "/" + std::string(name) : *base + "/" + std::string(name);
}

std::string parentPath(std::string_view path) {
  const auto normalized = normalizePath(path);
  if (!normalized || *normalized == "/") return "/";
  const std::size_t slash = normalized->rfind('/');
  return slash == 0 ? std::string("/") : normalized->substr(0, slash);
}

std::string baseName(std::string_view path) {
  const auto normalized = normalizePath(path);
  if (!normalized || *normalized == "/") return "/";
  return normalized->substr(normalized->rfind('/') + 1);
}

std::vector<Breadcrumb> breadcrumbs(std::string_view path) {
  std::vector<Breadcrumb> crumbs;
  const auto normalized = normalizePath(path);
  if (!normalized) return crumbs;
  crumbs.push_back({"/", "/"});
  if (*normalized == "/") return crumbs;

  std::string accumulated;
  // A named view: substr() on std::string returns a temporary that would die before the loop body.
  const std::string_view rest = std::string_view(*normalized).substr(1);
  for (const std::string_view part : splitComponents(rest)) {
    accumulated += "/";
    accumulated.append(part);
    crumbs.push_back({std::string(part), accumulated});
  }
  return crumbs;
}

int naturalCompare(std::string_view a, std::string_view b) {
  const auto isDigit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
  std::size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (isDigit(a[i]) && isDigit(b[j])) {
      std::size_t ai = i, bj = j;
      while (ai < a.size() && a[ai] == '0') ++ai;  // leading zeros do not change the value
      while (bj < b.size() && b[bj] == '0') ++bj;
      std::size_t aEnd = ai, bEnd = bj;
      while (aEnd < a.size() && isDigit(a[aEnd])) ++aEnd;
      while (bEnd < b.size() && isDigit(b[bEnd])) ++bEnd;
      const std::size_t aLen = aEnd - ai, bLen = bEnd - bj;
      if (aLen != bLen) return aLen < bLen ? -1 : 1;
      const int c = a.compare(ai, aLen, b, bj, bLen);
      if (c != 0) return c < 0 ? -1 : 1;
      i = aEnd;
      j = bEnd;
      continue;
    }
    const int la = std::tolower(static_cast<unsigned char>(a[i]));
    const int lb = std::tolower(static_cast<unsigned char>(b[j]));
    if (la != lb) return la < lb ? -1 : 1;
    ++i;
    ++j;
  }
  if (i < a.size()) return 1;
  if (j < b.size()) return -1;
  return 0;
}

NavigationHistory::NavigationHistory(std::string_view initial) {
  entries_.push_back(normalizePath(initial).value_or("/"));
}

core::Status NavigationHistory::navigate(std::string_view path) {
  std::string target;
  if (!path.empty() && path.front() == '/') {
    target = std::string(path);
  } else if (!path.empty()) {
    target = (current() == "/" ? "" : current()) + "/" + std::string(path);  // relative to here
  }
  const auto normalized = normalizePath(target);
  if (!normalized) return core::Status::failure("invalid path '" + std::string(path) + "'");
  if (*normalized == current()) return core::Status::success();

  entries_.resize(index_ + 1);  // drop the forward part
  entries_.push_back(*normalized);
  if (entries_.size() > kMaxEntries) entries_.erase(entries_.begin());
  index_ = entries_.size() - 1;
  return core::Status::success();
}

bool NavigationHistory::back() {
  if (!canGoBack()) return false;
  --index_;
  return true;
}

bool NavigationHistory::forward() {
  if (!canGoForward()) return false;
  ++index_;
  return true;
}

bool NavigationHistory::up() {
  if (!canGoUp()) return false;
  return navigate(parentPath(current())).isOk();
}

}  // namespace screw::explorer
