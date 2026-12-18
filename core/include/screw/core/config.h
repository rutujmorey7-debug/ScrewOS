#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/status.h"

namespace screw::core {

/// Hierarchical key/value configuration with an INI-style file format.
///
/// File format:
///   # comment            (';' also starts a comment line)
///   [appearance]         (section header)
///   accent = #FF6A38     (key = value; stored as "appearance.accent")
///   title = " padded "   (double quotes preserve leading/trailing spaces)
///
/// Keys before the first section header have no prefix. Inline comments are
/// not supported, so '#' inside a value is literal. Malformed lines are
/// reported with their line number rather than silently skipped.
class Config {
 public:
  /// Built-in defaults for SCREW OS 0.1.0 (appearance, logging, desktop).
  static Config withDefaults();

  /// $XDG_CONFIG_HOME/screw/screw.conf, falling back to ~/.config/screw/screw.conf.
  /// Returns an empty string if neither location can be determined.
  static std::string defaultUserConfigPath();

  /// Parses `text` and merges the values over the current contents.
  /// On failure the configuration is left unchanged.
  Status loadFromString(std::string_view text);

  /// Reads and parses a file (see loadFromString).
  Status loadFromFile(const std::string& path);

  /// Serializes to the file format, sections sorted alphabetically.
  std::string toString() const;

  /// Writes the configuration atomically (temporary file + rename), creating
  /// parent directories as needed. An existing file is replaced only after the
  /// new contents were written successfully.
  Status saveToFile(const std::string& path) const;

  bool has(std::string_view key) const;
  std::optional<std::string> get(std::string_view key) const;

  std::string getString(std::string_view key, const std::string& fallback = {}) const;
  std::int64_t getInt(std::string_view key, std::int64_t fallback = 0) const;
  double getDouble(std::string_view key, double fallback = 0.0) const;
  /// Accepts true/false, yes/no, on/off, 1/0 (case-insensitive).
  bool getBool(std::string_view key, bool fallback = false) const;

  /// Sets a value. Fails if the key is invalid or the value contains a newline.
  Status set(std::string_view key, std::string_view value);
  Status setInt(std::string_view key, std::int64_t value);
  Status setDouble(std::string_view key, double value);
  Status setBool(std::string_view key, bool value);

  /// Removes a key. Returns true if it existed.
  bool remove(std::string_view key);

  /// All keys in sorted order.
  std::vector<std::string> keys() const;
  std::size_t size() const noexcept { return values_.size(); }

 private:
  std::map<std::string, std::string, std::less<>> values_;
};

}  // namespace screw::core
