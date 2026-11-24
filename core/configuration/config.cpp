#include "screw/core/config.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "screw/core/file_utils.h"

namespace screw::core {

namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

bool hasControlChars(std::string_view s) {
  return std::any_of(s.begin(), s.end(), [](char c) {
    const auto u = static_cast<unsigned char>(c);
    return u < 0x20 || u == 0x7f;
  });
}

/// Returns an error description, or an empty string if the key is valid.
std::string validateKey(std::string_view key) {
  if (key.empty()) return "key is empty";
  if (key != trim(key)) return "key has leading or trailing whitespace";
  if (hasControlChars(key)) return "key contains control characters";
  if (key.find('=') != std::string_view::npos) return "key contains '='";
  if (key.front() == '#' || key.front() == ';' || key.front() == '[') {
    return "key starts with a reserved character";
  }
  return {};
}

bool needsQuoting(std::string_view value) {
  if (value.empty()) return false;
  return value != trim(value) || value.front() == '"';
}

std::string lowerCopy(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

Config Config::withDefaults() {
  Config config;
  // Defaults are compile-time constants known to be valid; set() cannot fail.
  (void)config.set("appearance.theme", "dark");
  (void)config.set("appearance.accent", "#FF6A38");
  (void)config.set("appearance.secondary", "#8DDAE5");
  (void)config.set("appearance.font_family", "sans-serif");
  (void)config.set("appearance.font_size", "13");
  (void)config.set("appearance.corner_radius", "14");
  (void)config.set("desktop.animations", "true");
  (void)config.set("logging.level", "info");
  return config;
}

std::string Config::defaultUserConfigPath() {
  namespace fs = std::filesystem;
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  if (xdg != nullptr && *xdg != '\0' && fs::path(xdg).is_absolute()) {
    return (fs::path(xdg) / "screw" / "screw.conf").string();
  }
  const char* home = std::getenv("HOME");
  if (home != nullptr && *home != '\0') {
    return (fs::path(home) / ".config" / "screw" / "screw.conf").string();
  }
  return {};
}

Status Config::loadFromString(std::string_view text) {
  std::map<std::string, std::string, std::less<>> parsed;
  std::string section;
  std::size_t lineNo = 0;
  std::size_t pos = 0;

  while (pos <= text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = trim(text.substr(pos, end - pos));
    pos = end + 1;
    ++lineNo;

    if (line.empty() || line.front() == '#' || line.front() == ';') continue;

    const std::string where = "line " + std::to_string(lineNo) + ": ";

    if (line.front() == '[') {
      if (line.back() != ']') return Status::failure(where + "unterminated section header");
      const std::string_view name = trim(line.substr(1, line.size() - 2));
      if (name.empty()) return Status::failure(where + "empty section name");
      if (name.find_first_of("[]=") != std::string_view::npos || hasControlChars(name)) {
        return Status::failure(where + "invalid section name");
      }
      section = std::string(name);
      continue;
    }

    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) return Status::failure(where + "expected 'key = value'");

    const std::string_view key = trim(line.substr(0, eq));
    std::string_view value = trim(line.substr(eq + 1));
    if (const std::string problem = validateKey(key); !problem.empty()) {
      return Status::failure(where + problem);
    }
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
      value = value.substr(1, value.size() - 2);
    }

    std::string fullKey = section.empty() ? std::string(key) : section + "." + std::string(key);
    parsed[std::move(fullKey)] = std::string(value);
  }

  for (auto& [key, value] : parsed) values_[key] = std::move(value);
  return Status::success();
}

Status Config::loadFromFile(const std::string& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    return Status::failure("config file '" + path + "' does not exist or is not a regular file");
  }
  const std::optional<std::string> contents = readTextFile(path);
  if (!contents) return Status::failure("cannot read config file '" + path + "'");
  Status status = loadFromString(*contents);
  if (!status) return Status::failure(path + ": " + status.message());
  return status;
}

std::string Config::toString() const {
  std::ostringstream out;
  const auto emit = [&out](std::string_view key, const std::string& value) {
    out << key << " = ";
    if (needsQuoting(value)) {
      out << '"' << value << '"';
    } else {
      out << value;
    }
    out << '\n';
  };

  // Keys without a dot have no section and must precede all section headers.
  for (const auto& [key, value] : values_) {
    if (key.find('.') == std::string::npos) emit(key, value);
  }

  std::string currentSection;
  bool inSection = false;
  for (const auto& [key, value] : values_) {
    const std::size_t dot = key.find('.');
    if (dot == std::string::npos) continue;
    const std::string section = key.substr(0, dot);
    if (!inSection || section != currentSection) {
      if (out.tellp() > 0) out << '\n';
      out << '[' << section << "]\n";
      currentSection = section;
      inSection = true;
    }
    emit(std::string_view(key).substr(dot + 1), value);
  }
  return out.str();
}

Status Config::saveToFile(const std::string& path) const {
  namespace fs = std::filesystem;
  if (path.empty()) return Status::failure("config path is empty");

  const fs::path target(path);
  if (target.has_parent_path()) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    if (ec) {
      return Status::failure("cannot create directory '" + target.parent_path().string() +
                             "': " + ec.message());
    }
  }

  const std::string tmpPath = path + ".tmp";
  {
    std::ofstream out(tmpPath, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!out.is_open()) {
      const int err = errno;
      return Status::failure("cannot write '" + tmpPath + "': " + std::strerror(err));
    }
    out << toString();
    out.flush();
    if (!out) {
      std::error_code ignored;
      fs::remove(tmpPath, ignored);
      return Status::failure("write to '" + tmpPath + "' failed");
    }
  }

  std::error_code ec;
  fs::rename(tmpPath, target, ec);
  if (ec) {
    std::error_code ignored;
    fs::remove(tmpPath, ignored);
    return Status::failure("cannot replace '" + path + "': " + ec.message());
  }
  return Status::success();
}

bool Config::has(std::string_view key) const { return values_.find(key) != values_.end(); }

std::optional<std::string> Config::get(std::string_view key) const {
  const auto it = values_.find(key);
  if (it == values_.end()) return std::nullopt;
  return it->second;
}

std::string Config::getString(std::string_view key, const std::string& fallback) const {
  const auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

std::int64_t Config::getInt(std::string_view key, std::int64_t fallback) const {
  const auto it = values_.find(key);
  if (it == values_.end()) return fallback;
  const std::string& s = it->second;
  std::int64_t value = 0;
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
  if (ec != std::errc() || ptr != s.data() + s.size()) return fallback;
  return value;
}

double Config::getDouble(std::string_view key, double fallback) const {
  const auto it = values_.find(key);
  if (it == values_.end()) return fallback;
  const std::string& s = it->second;
  double value = 0.0;
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
  if (ec != std::errc() || ptr != s.data() + s.size()) return fallback;
  return value;
}

bool Config::getBool(std::string_view key, bool fallback) const {
  const auto it = values_.find(key);
  if (it == values_.end()) return fallback;
  const std::string v = lowerCopy(it->second);
  if (v == "true" || v == "yes" || v == "on" || v == "1") return true;
  if (v == "false" || v == "no" || v == "off" || v == "0") return false;
  return fallback;
}

Status Config::set(std::string_view key, std::string_view value) {
  if (const std::string problem = validateKey(key); !problem.empty()) {
    return Status::failure("invalid key '" + std::string(key) + "': " + problem);
  }
  if (value.find_first_of("\r\n") != std::string_view::npos) {
    return Status::failure("value for '" + std::string(key) + "' contains a newline");
  }
  values_[std::string(key)] = std::string(value);
  return Status::success();
}

Status Config::setInt(std::string_view key, std::int64_t value) {
  return set(key, std::to_string(value));
}

Status Config::setDouble(std::string_view key, double value) {
  char buf[64];
  const auto [ptr, ec] = std::to_chars(buf, buf + sizeof buf, value);
  if (ec != std::errc()) return Status::failure("cannot format number for '" + std::string(key) + "'");
  return set(key, std::string_view(buf, static_cast<std::size_t>(ptr - buf)));
}

Status Config::setBool(std::string_view key, bool value) {
  return set(key, value ? "true" : "false");
}

bool Config::remove(std::string_view key) {
  const auto it = values_.find(key);
  if (it == values_.end()) return false;
  values_.erase(it);
  return true;
}

std::vector<std::string> Config::keys() const {
  std::vector<std::string> out;
  out.reserve(values_.size());
  for (const auto& entry : values_) out.push_back(entry.first);
  return out;
}

}  // namespace screw::core
