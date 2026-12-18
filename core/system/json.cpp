#include "screw/core/json.h"

#include <algorithm>
#include <charconv>

#include "screw/core/flat_json.h"

namespace screw::core {

JsonValue JsonValue::makeBool(bool b) {
  JsonValue v;
  v.type = Type::Bool;
  v.boolean = b;
  return v;
}
JsonValue JsonValue::makeString(std::string s) {
  JsonValue v;
  v.type = Type::String;
  v.text = std::move(s);
  return v;
}
JsonValue JsonValue::makeInt(std::int64_t n) {
  JsonValue v;
  v.type = Type::Number;
  v.text = std::to_string(n);
  return v;
}
JsonValue JsonValue::makeArray() {
  JsonValue v;
  v.type = Type::Array;
  return v;
}
JsonValue JsonValue::makeObject() {
  JsonValue v;
  v.type = Type::Object;
  return v;
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
  if (type != Type::Object) return nullptr;
  for (const auto& m : members) {
    if (m.first == key) return &m.second;
  }
  return nullptr;
}

std::optional<std::int64_t> JsonValue::asInt() const noexcept {
  if (type != Type::Number || text.find_first_of(".eE") != std::string::npos) return std::nullopt;
  std::int64_t v = 0;
  const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
  if (r.ec != std::errc() || r.ptr != text.data() + text.size()) return std::nullopt;
  return v;
}

JsonValue& JsonValue::set(std::string key, JsonValue value) {
  for (auto& m : members) {
    if (m.first == key) {
      m.second = std::move(value);
      return m.second;
    }
  }
  members.emplace_back(std::move(key), std::move(value));
  return members.back().second;
}

JsonValue& JsonValue::push(JsonValue value) {
  items.push_back(std::move(value));
  return items.back();
}

namespace {

class Parser {
 public:
  Parser(std::string_view text, std::size_t maxDepth) : s_(text), maxDepth_(maxDepth) {}

  JsonParseResult run() {
    JsonParseResult result;
    skipWs();
    JsonValue v;
    if (!value(v, 0)) {
      result.error = error_;
      return result;
    }
    skipWs();
    if (pos_ != s_.size()) {
      fail("unexpected data after the JSON value");
      result.error = error_;
      return result;
    }
    result.value = std::move(v);
    return result;
  }

 private:
  bool fail(const std::string& message) {
    if (error_.empty()) error_ = message + " (at byte " + std::to_string(pos_) + ")";
    return false;
  }
  void skipWs() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
  }
  bool literal(std::string_view word) {
    if (s_.substr(pos_, word.size()) != word) return fail("invalid literal");
    pos_ += word.size();
    return true;
  }

  bool value(JsonValue& out, std::size_t depth) {
    if (pos_ >= s_.size()) return fail("unexpected end of input");
    const char c = s_[pos_];
    if (c == '{' || c == '[') {
      if (depth >= maxDepth_) return fail("nesting is too deep");
      return c == '{' ? object(out, depth) : array(out, depth);
    }
    if (c == '"') {
      out = JsonValue::makeString({});
      return string(out.text);
    }
    if (c == 't') {
      out = JsonValue::makeBool(true);
      return literal("true");
    }
    if (c == 'f') {
      out = JsonValue::makeBool(false);
      return literal("false");
    }
    if (c == 'n') {
      out = JsonValue::makeNull();
      return literal("null");
    }
    if (c == '-' || (c >= '0' && c <= '9')) return number(out);
    return fail("unexpected character");
  }

  bool number(JsonValue& out) {
    const std::size_t start = pos_;
    if (s_[pos_] == '-') ++pos_;
    if (pos_ >= s_.size()) return fail("incomplete number");
    if (s_[pos_] == '0') {
      ++pos_;
      if (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') return fail("leading zeros are not allowed");
    } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
      while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
    } else {
      return fail("invalid number");
    }
    if (pos_ < s_.size() && s_[pos_] == '.') {
      ++pos_;
      const std::size_t digits = pos_;
      while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
      if (pos_ == digits) return fail("digits expected after the decimal point");
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      const std::size_t digits = pos_;
      while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
      if (pos_ == digits) return fail("digits expected in the exponent");
    }
    if (pos_ - start > 64) return fail("number is too long");
    out.type = JsonValue::Type::Number;
    out.text = std::string(s_.substr(start, pos_ - start));
    return true;
  }

  static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }
  bool hex4(std::uint32_t& out) {
    if (pos_ + 4 > s_.size()) return fail("incomplete \\u escape");
    out = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      const int h = hexValue(s_[pos_ + i]);
      if (h < 0) return fail("invalid \\u escape");
      out = out * 16 + static_cast<std::uint32_t>(h);
    }
    pos_ += 4;
    return true;
  }
  static void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  /// Length of the valid UTF-8 sequence at pos_, or 0 if invalid.
  std::size_t utf8Sequence() const {
    const auto b0 = static_cast<unsigned char>(s_[pos_]);
    std::size_t need = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) need = 2;
    else if (b0 >= 0xE0 && b0 <= 0xEF) need = 3;
    else if (b0 >= 0xF0 && b0 <= 0xF4) need = 4;
    else return 0;
    if (pos_ + need > s_.size()) return 0;
    for (std::size_t k = 1; k < need; ++k) {
      if ((static_cast<unsigned char>(s_[pos_ + k]) & 0xC0U) != 0x80U) return 0;
    }
    const auto b1 = static_cast<unsigned char>(s_[pos_ + 1]);
    if ((b0 == 0xE0 && b1 < 0xA0) || (b0 == 0xED && b1 >= 0xA0) || (b0 == 0xF0 && b1 < 0x90) || (b0 == 0xF4 && b1 >= 0x90)) return 0;
    return need;
  }

  bool string(std::string& out) {
    ++pos_;  // opening quote
    while (true) {
      if (pos_ >= s_.size()) return fail("unterminated string");
      const auto c = static_cast<unsigned char>(s_[pos_]);
      if (c == '"') {
        ++pos_;
        return true;
      }
      if (c < 0x20) return fail("raw control character in string");
      if (c == '\\') {
        ++pos_;
        if (pos_ >= s_.size()) return fail("unterminated escape");
        const char e = s_[pos_++];
        switch (e) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            std::uint32_t cp = 0;
            if (!hex4(cp)) return false;
            if (cp >= 0xDC00 && cp <= 0xDFFF) return fail("lone low surrogate");
            if (cp >= 0xD800 && cp <= 0xDBFF) {
              if (s_.substr(pos_, 2) != "\\u") return fail("lone high surrogate");
              pos_ += 2;
              std::uint32_t low = 0;
              if (!hex4(low)) return false;
              if (low < 0xDC00 || low > 0xDFFF) return fail("invalid surrogate pair");
              cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            }
            if (cp == 0) return fail("NUL characters are not allowed");
            appendUtf8(out, cp);
            break;
          }
          default:
            --pos_;
            return fail("invalid escape");
        }
        continue;
      }
      if (c < 0x80) {
        out.push_back(static_cast<char>(c));
        ++pos_;
        continue;
      }
      const std::size_t n = utf8Sequence();
      if (n == 0) return fail("invalid UTF-8");
      out.append(s_.substr(pos_, n));
      pos_ += n;
    }
  }

  bool array(JsonValue& out, std::size_t depth) {
    out = JsonValue::makeArray();
    ++pos_;
    skipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (true) {
      skipWs();
      JsonValue item;
      if (!value(item, depth + 1)) return false;
      out.items.push_back(std::move(item));
      skipWs();
      if (pos_ >= s_.size()) return fail("unterminated array");
      if (s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (s_[pos_] == ']') {
        ++pos_;
        return true;
      }
      return fail("expected ',' or ']'");
    }
  }

  bool object(JsonValue& out, std::size_t depth) {
    out = JsonValue::makeObject();
    ++pos_;
    skipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (true) {
      skipWs();
      if (pos_ >= s_.size() || s_[pos_] != '"') return fail("object key expected");
      std::string key;
      if (!string(key)) return false;
      if (out.find(key) != nullptr) return fail("duplicate key '" + key + "'");
      skipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':') return fail("':' expected");
      ++pos_;
      skipWs();
      JsonValue member;
      if (!value(member, depth + 1)) return false;
      out.members.emplace_back(std::move(key), std::move(member));
      skipWs();
      if (pos_ >= s_.size()) return fail("unterminated object");
      if (s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      return fail("expected ',' or '}'");
    }
  }

  std::string_view s_;
  std::size_t maxDepth_;
  std::size_t pos_ = 0;
  std::string error_;
};

void write(const JsonValue& v, bool pretty, std::size_t indent, std::string& out) {
  const auto newline = [&](std::size_t level) {
    if (!pretty) return;
    out.push_back('\n');
    out.append(level * 2, ' ');
  };
  switch (v.type) {
    case JsonValue::Type::Null: out += "null"; break;
    case JsonValue::Type::Bool: out += v.boolean ? "true" : "false"; break;
    case JsonValue::Type::Number: out += v.text.empty() ? "0" : v.text; break;
    case JsonValue::Type::String: out += '"' + escapeJsonString(v.text) + '"'; break;
    case JsonValue::Type::Array:
      out.push_back('[');
      for (std::size_t i = 0; i < v.items.size(); ++i) {
        if (i) out.push_back(',');
        newline(indent + 1);
        write(v.items[i], pretty, indent + 1, out);
      }
      if (!v.items.empty()) newline(indent);
      out.push_back(']');
      break;
    case JsonValue::Type::Object:
      out.push_back('{');
      for (std::size_t i = 0; i < v.members.size(); ++i) {
        if (i) out.push_back(',');
        newline(indent + 1);
        out += '"' + escapeJsonString(v.members[i].first) + "\":";
        if (pretty) out.push_back(' ');
        write(v.members[i].second, pretty, indent + 1, out);
      }
      if (!v.members.empty()) newline(indent);
      out.push_back('}');
      break;
  }
}

}  // namespace

JsonParseResult parseJson(std::string_view text, std::size_t maxDepth) { return Parser(text, maxDepth).run(); }

std::string toJson(const JsonValue& value, bool pretty) {
  std::string out;
  write(value, pretty, 0, out);
  if (pretty) out.push_back('\n');
  return out;
}

}  // namespace screw::core
