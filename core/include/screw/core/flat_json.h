#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace screw::core {

/// One member of a flat JSON object: a string or an unsigned integer.
struct JsonField {
  std::string key;
  std::string value;     ///< Raw text for numbers, unescaped text for strings.
  bool isNumber = false;

  static JsonField string(std::string key, std::string value) {
    return JsonField{std::move(key), std::move(value), false};
  }
  static JsonField number(std::string key, std::uint64_t value) {
    return JsonField{std::move(key), std::to_string(value), true};
  }
};

/// Escapes `text` for use inside a JSON string literal (without the quotes).
///
/// Quotes, backslashes and control characters (including newlines and DEL) are escaped, so
/// the result never contains a raw line break. Bytes that are not valid UTF-8 are replaced by
/// U+FFFD, which keeps the output valid JSON; such file names do not round-trip exactly.
std::string escapeJsonString(std::string_view text);

/// Serializes fields as a single-line JSON object, in the given order.
std::string toFlatJson(const std::vector<JsonField>& fields);

/// Parses a single-line object of string and unsigned-integer values, such as toFlatJson()
/// produces. Numbers are returned as their decimal text. Returns nullopt for anything else:
/// nesting, arrays, booleans, null, negative or fractional numbers, UTF-16 surrogate escapes,
/// duplicate keys, malformed escapes or trailing characters.
std::optional<std::map<std::string, std::string>> parseFlatJson(std::string_view text);

}  // namespace screw::core
