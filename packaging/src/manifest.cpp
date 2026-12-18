#include "screw/packaging/manifest.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <set>

#include "screw/core/json.h"

namespace screw::packaging {

const std::vector<PermissionInfo>& knownPermissions() {
  static const std::vector<PermissionInfo> kPermissions = {
      {"storage", "Store files in the app's own private storage", false},
      {"filesystem.documents", "Read and write the user's Documents folder", false},
      {"filesystem.home", "Read and write anywhere in the user's home folder", true},
      {"network", "Connect to the internet and local network", true},
      {"audio", "Play and record sound", false},
      {"camera", "Use the camera", true},
      {"notifications", "Show desktop notifications", false},
      {"clipboard", "Read and write the clipboard", true},
      {"system.info", "Read system information (CPU, memory, processes)", false},
  };
  return kPermissions;
}

const PermissionInfo* findPermission(std::string_view name) {
  for (const auto& p : knownPermissions()) {
    if (name == p.name) return &p;
  }
  return nullptr;
}

bool isValidAppId(std::string_view id) {
  if (id.size() < 5 || id.size() > 100) return false;
  std::size_t segments = 1;
  bool segmentStart = true;
  for (const char c : id) {
    if (c == '.') {
      if (segmentStart) return false;  // empty segment, leading dot, or ".."
      segmentStart = true;
      ++segments;
      continue;
    }
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!ok) return false;
    if (segmentStart && (c == '-' || c == '_')) return false;
    segmentStart = false;
  }
  return !segmentStart && segments >= 2;
}

namespace {
bool parseNumber(std::string_view s, unsigned long& out) {
  if (s.empty() || s.size() > 9 || (s.size() > 1 && s[0] == '0')) return false;
  const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
  return r.ec == std::errc() && r.ptr == s.data() + s.size();
}
bool splitVersion(std::string_view v, unsigned long (&parts)[3]) {
  for (int i = 0; i < 3; ++i) {
    const auto dot = v.find('.');
    if ((i < 2) != (dot != std::string_view::npos)) return false;
    if (!parseNumber(v.substr(0, dot), parts[i])) return false;
    if (i < 2) v.remove_prefix(dot + 1);
  }
  return true;
}
}  // namespace

bool isValidVersion(std::string_view version) {
  unsigned long p[3];
  return splitVersion(version, p);
}

int compareVersions(std::string_view a, std::string_view b) {
  unsigned long pa[3], pb[3];
  if (!splitVersion(a, pa) || !splitVersion(b, pb)) return 0;
  for (int i = 0; i < 3; ++i) {
    if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
  }
  return 0;
}

bool isSafeRelativePath(std::string_view path) {
  if (path.empty() || path.size() > 255 || path.front() == '/' || path.back() == '/') return false;
  std::size_t start = 0;
  while (start <= path.size()) {
    const auto slash = path.find('/', start);
    const auto segment = path.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
    if (segment.empty() || segment == "." || segment == "..") return false;
    if (slash == std::string_view::npos) break;
    start = slash + 1;
  }
  return std::none_of(path.begin(), path.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
}

namespace {

bool hasControlChars(std::string_view s) {
  return std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
}

}  // namespace

ManifestResult parseManifest(std::string_view json) {
  ManifestResult result;
  const auto parsed = core::parseJson(json);
  if (!parsed.ok()) {
    result.errors.push_back("manifest.json is not valid JSON: " + parsed.error);
    return result;
  }
  const core::JsonValue& root = *parsed.value;
  if (!root.isObject()) {
    result.errors.push_back("manifest.json must contain a JSON object");
    return result;
  }
  static const std::set<std::string> kKnown = {"id", "name", "version", "author", "description",
                                               "entry", "icon", "permissions", "storage"};
  for (const auto& [key, value] : root.members) {
    (void)value;
    if (kKnown.count(key) == 0) result.errors.push_back("unknown manifest key '" + key + "'");
  }
  Manifest m;
  const auto text = [&](const char* key, bool required, std::string& out, std::size_t maxLen) {
    const core::JsonValue* v = root.find(key);
    if (v == nullptr) {
      if (required) result.errors.push_back(std::string("missing required key '") + key + "'");
      return false;
    }
    if (!v->isString() || (required && v->text.empty())) {
      result.errors.push_back(std::string("'") + key + "' must be a " + (required ? "non-empty " : "") + "string");
      return false;
    }
    if (v->text.size() > maxLen || hasControlChars(v->text)) {
      result.errors.push_back(std::string("'") + key + "' must be at most " + std::to_string(maxLen) +
                              " characters without control characters");
      return false;
    }
    out = v->text;
    return true;
  };
  if (text("id", true, m.id, 100) && !isValidAppId(m.id)) {
    result.errors.push_back("id '" + m.id + "' must be lower-case reverse-DNS (e.g. com.example.notes): "
                            "letters, digits, '-', '_', at least two dot-separated parts");
  }
  text("name", true, m.name, 60);
  if (text("version", true, m.version, 32) && !isValidVersion(m.version)) {
    result.errors.push_back("version '" + m.version + "' must look like 1.2.3");
  }
  text("author", false, m.author, 100);
  text("description", false, m.description, 500);
  if (text("entry", true, m.entry, 255)) {
    if (!isSafeRelativePath(m.entry)) {
      result.errors.push_back("entry must be a relative path inside the package (no '..', no leading '/')");
    } else if (m.entry.rfind("bin/", 0) != 0) {
      result.errors.push_back("entry must be inside the app's bin/ folder");
    }
  }
  if (text("icon", false, m.icon, 255) && !m.icon.empty() && !isSafeRelativePath(m.icon)) {
    result.errors.push_back("icon must be a relative path inside the package");
  }
  if (const core::JsonValue* perms = root.find("permissions")) {
    if (!perms->isArray()) {
      result.errors.push_back("'permissions' must be an array of strings");
    } else {
      std::set<std::string> seen;
      for (const auto& item : perms->items) {
        if (!item.isString()) {
          result.errors.push_back("'permissions' must contain only strings");
        } else if (item.text == "root" || item.text.rfind("root.", 0) == 0) {
          result.errors.push_back("apps cannot request root access");
        } else if (findPermission(item.text) == nullptr) {
          result.errors.push_back("unknown permission '" + item.text + "'");
        } else if (seen.insert(item.text).second) {
          m.permissions.push_back(item.text);
        }
      }
    }
  }
  if (const core::JsonValue* storage = root.find("storage")) {
    if (!storage->isObject()) {
      result.errors.push_back("'storage' must be an object");
    } else {
      for (const auto& [key, value] : storage->members) {
        if (key == "persistent") {
          if (!value.isBool()) result.errors.push_back("storage.persistent must be true or false");
          else m.persistent = value.boolean;
        } else if (key == "quota") {
          const auto q = value.asInt();
          if (!q || *q < 1 || static_cast<std::uint64_t>(*q) > kMaxQuotaMb) {
            result.errors.push_back("storage.quota must be a whole number of MB between 1 and " + std::to_string(kMaxQuotaMb));
          } else {
            m.quotaMb = static_cast<std::uint64_t>(*q);
          }
        } else {
          result.errors.push_back("unknown storage key '" + key + "'");
        }
      }
    }
  }
  if (result.errors.empty()) result.manifest = std::move(m);
  return result;
}

std::string manifestToJson(const Manifest& m) {
  core::JsonValue o = core::JsonValue::makeObject();
  o.set("id", core::JsonValue::makeString(m.id));
  o.set("name", core::JsonValue::makeString(m.name));
  o.set("version", core::JsonValue::makeString(m.version));
  if (!m.author.empty()) o.set("author", core::JsonValue::makeString(m.author));
  if (!m.description.empty()) o.set("description", core::JsonValue::makeString(m.description));
  o.set("entry", core::JsonValue::makeString(m.entry));
  if (!m.icon.empty()) o.set("icon", core::JsonValue::makeString(m.icon));
  core::JsonValue& perms = o.set("permissions", core::JsonValue::makeArray());
  for (const auto& p : m.permissions) perms.push(core::JsonValue::makeString(p));
  core::JsonValue& storage = o.set("storage", core::JsonValue::makeObject());
  storage.set("persistent", core::JsonValue::makeBool(m.persistent));
  storage.set("quota", core::JsonValue::makeInt(static_cast<std::int64_t>(m.quotaMb)));
  return core::toJson(o, true);
}

}  // namespace screw::packaging
