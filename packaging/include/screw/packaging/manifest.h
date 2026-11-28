#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace screw::packaging {

/// Permissions an app may request. They are RECORDED and SHOWN to the user at install time and
/// stored as grants. Only "storage" is enforced today (by ScrewAppFS, for the app's own storage
/// API); the others are statements of intent until a sandbox exists. There is deliberately no
/// "root" permission.
struct PermissionInfo {
  const char* name;
  const char* description;
  bool sensitive;  ///< Shown with a warning at install time.
};
const std::vector<PermissionInfo>& knownPermissions();
const PermissionInfo* findPermission(std::string_view name);

constexpr std::uint64_t kDefaultQuotaMb = 512;
constexpr std::uint64_t kMaxQuotaMb = 1024 * 1024;

/// Application metadata: the contents of `manifest.json`.
///
///   {
///     "id": "com.screwos.browser", "name": "Screw Browser", "version": "1.0.0",
///     "author": "SCREW OS", "description": "Native SCREW OS browser",
///     "entry": "bin/main", "icon": "resources/icon.png",
///     "permissions": ["storage", "network"],
///     "storage": { "persistent": true, "quota": 500 }      // quota in MB
///   }
struct Manifest {
  std::string id;           ///< Reverse-DNS style, lower case.
  std::string name;
  std::string version;      ///< "MAJOR.MINOR.PATCH".
  std::string author;
  std::string description;
  std::string entry;        ///< Package-relative path of the executable; must be below bin/.
  std::string icon;         ///< Optional package-relative image path.
  std::vector<std::string> permissions;
  bool persistent = true;   ///< Keep user data when the app is updated or uninstalled with "keep data".
  std::uint64_t quotaMb = kDefaultQuotaMb;  ///< Limit for data+config+cache.
};

struct ManifestResult {
  std::optional<Manifest> manifest;  ///< Set only if there are no errors.
  std::vector<std::string> errors;   ///< All problems found, not just the first.
  bool ok() const noexcept { return manifest.has_value() && errors.empty(); }
};

/// Parses and validates manifest JSON. Unknown keys are errors so typos are not silently ignored.
ManifestResult parseManifest(std::string_view json);
/// Pretty-printed JSON that parses back to an equal manifest.
std::string manifestToJson(const Manifest& manifest);

bool isValidAppId(std::string_view id);
bool isValidVersion(std::string_view version);
/// -1 / 0 / 1 for a < b, equal, a > b. Both must be valid versions; otherwise returns 0.
int compareVersions(std::string_view a, std::string_view b);
/// A package-relative path: non-empty, no leading '/', no "." or ".." segments, no empty
/// segments, no control characters, at most 255 bytes.
bool isSafeRelativePath(std::string_view path);

}  // namespace screw::packaging
