#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace screw::core {

/// A parsed JSON document node. Objects keep member order; duplicate keys are rejected at parse time.
struct JsonValue {
  enum class Type { Null, Bool, Number, String, Array, Object };

  Type type = Type::Null;
  bool boolean = false;
  std::string text;  ///< String contents, or the exact decimal text of a Number.
  std::vector<JsonValue> items;                            ///< Array elements.
  std::vector<std::pair<std::string, JsonValue>> members;  ///< Object members, in order.

  static JsonValue makeNull() { return {}; }
  static JsonValue makeBool(bool b);
  static JsonValue makeString(std::string s);
  static JsonValue makeInt(std::int64_t n);
  static JsonValue makeArray();
  static JsonValue makeObject();

  bool isString() const noexcept { return type == Type::String; }
  bool isObject() const noexcept { return type == Type::Object; }
  bool isArray() const noexcept { return type == Type::Array; }
  bool isBool() const noexcept { return type == Type::Bool; }
  bool isNumber() const noexcept { return type == Type::Number; }

  /// Member lookup (objects only); nullptr if absent or not an object.
  const JsonValue* find(std::string_view key) const noexcept;
  /// The number as an integer, if it is an integer literal that fits in int64 (no fraction/exponent).
  std::optional<std::int64_t> asInt() const noexcept;

  JsonValue& set(std::string key, JsonValue value);  ///< Object: replaces or appends; returns the stored value.
  JsonValue& push(JsonValue value);                  ///< Array: appends.
};

struct JsonParseResult {
  std::optional<JsonValue> value;
  std::string error;  ///< Empty on success; otherwise a message with the byte offset.
  bool ok() const noexcept { return value.has_value(); }
};

/// Strict RFC 8259 parser: no comments, no trailing commas, no NaN/Infinity, no leading zeros,
/// valid UTF-8 only, escapes validated (lone surrogates rejected), no raw control characters in
/// strings, duplicate object keys rejected, nesting limited to `maxDepth` (default 32), and
/// nothing but whitespace after the value. Never throws and never recurses deeper than maxDepth.
JsonParseResult parseJson(std::string_view text, std::size_t maxDepth = 32);

/// Serialises a value. Compact by default; `pretty` indents with two spaces. Strings are escaped
/// with escapeJsonString (invalid UTF-8 becomes U+FFFD).
std::string toJson(const JsonValue& value, bool pretty = false);

}  // namespace screw::core
