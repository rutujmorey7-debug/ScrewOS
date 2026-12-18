#include "screw/appfs/protection.h"

#include <filesystem>
#include <vector>

namespace screw::appfs {

namespace fs = std::filesystem;

std::string program_files_protection_reason(const std::string& root, const std::string& path) {
  if (root.empty() || path.empty() || path[0] != '/') return {};
  std::error_code ec;
  const fs::path realRoot = fs::weakly_canonical(root, ec);
  if (ec) return {};
  const fs::path real = fs::weakly_canonical(path, ec);
  if (ec) return {};
  // A path that is an ancestor of the root would take the whole tree with it.
  const fs::path rel = real.lexically_relative(realRoot);
  const fs::path inverse = realRoot.lexically_relative(real);
  const bool isAncestor = !inverse.empty() && *inverse.begin() != ".." && inverse != ".";
  if (isAncestor) return "contains the SCREW program files, which are managed by ScrewAppFS";
  if (rel.empty() || *rel.begin() == "..") return {};  // outside the tree
  if (rel == ".") return "this is the SCREW program files root";

  std::vector<std::string> parts;
  for (const auto& p : rel) parts.push_back(p.string());
  const std::string& top = parts[0];
  if (parts.size() == 1) return "'" + top + "' is part of the program files layout";
  if (top == "registry" || top == "system" || top == "recovery" || top == "runtime" || top == "logs") {
    return "'" + top + "' holds ScrewAppFS bookkeeping; changing it can break installed apps";
  }
  if (top == "apps") return "installed app files are managed by ScrewAppFS; uninstall or repair the app instead";
  if ((top == "data" || top == "config" || top == "cache") && parts.size() == 2) {
    return "this is an app's storage folder; remove it by uninstalling the app and choosing to delete its data";
  }
  return {};
}

}  // namespace screw::appfs
