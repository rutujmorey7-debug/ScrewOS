#include "screw/ai/text_filter.h"

namespace screw::ai {
namespace {

bool allowedCodePoint(char32_t cp) {
  if (cp == '\n' || cp == '\t') return true;
  if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) return false;  // C0, DEL, C1
  if (cp == 0xFFFD || cp == 0xFEFF) return false;                              // replacement char, BOM
  if (cp >= 0xFDD0 && cp <= 0xFDEF) return false;                              // non-characters
  if ((cp & 0xFFFE) == 0xFFFE) return false;                                   // U+xxFFFE / U+xxFFFF
  if (cp >= 0x200B && cp <= 0x200F) return false;                              // zero width, direction marks
  if (cp >= 0x202A && cp <= 0x202E) return false;                              // bidi embedding/override
  if (cp >= 0x2060 && cp <= 0x2064) return false;                              // word joiner, invisible operators
  if (cp >= 0x2066 && cp <= 0x2069) return false;                              // bidi isolates
  if (cp >= 0xE000 && cp <= 0xF8FF) return false;                              // private use
  return true;
}

/// Decodes one character at s[i]. Returns its length (>0) and sets *cp, 0 if the sequence is invalid,
/// or -1 if more bytes are needed.
int decodeOne(std::string_view s, std::size_t i, char32_t* cp) {
  const unsigned char c = static_cast<unsigned char>(s[i]);
  if (c < 0x80) {
    *cp = c;
    return 1;
  }
  int need = 0;
  char32_t v = 0;
  char32_t min = 0;
  if ((c & 0xE0) == 0xC0) { need = 2; v = c & 0x1Fu; min = 0x80; }
  else if ((c & 0xF0) == 0xE0) { need = 3; v = c & 0x0Fu; min = 0x800; }
  else if ((c & 0xF8) == 0xF0) { need = 4; v = c & 0x07u; min = 0x10000; }
  else return 0;  // stray continuation byte or 0xF8..0xFF
  for (int k = 1; k < need; ++k) {
    if (i + static_cast<std::size_t>(k) >= s.size()) return -1;
    const unsigned char cc = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
    if ((cc & 0xC0) != 0x80) return 0;
    v = (v << 6) | (cc & 0x3Fu);
  }
  if (v < min || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
  *cp = v;
  return need;
}

}  // namespace

std::string TextFilter::feed(std::string_view bytes) {
  pending_.append(bytes.data(), bytes.size());
  std::string out;
  std::size_t i = 0;
  while (i < pending_.size()) {
    char32_t cp = 0;
    const int n = decodeOne(pending_, i, &cp);
    if (n < 0) break;  // incomplete character at the end: wait for more bytes
    if (n == 0) {
      ++removed_;
      ++i;
      continue;
    }
    if (allowedCodePoint(cp)) out.append(pending_, i, static_cast<std::size_t>(n));
    else ++removed_;
    i += static_cast<std::size_t>(n);
  }
  pending_.erase(0, i);
  return out;
}

void TextFilter::finish() {
  if (!pending_.empty()) ++removed_;
  pending_.clear();
}

std::string cleanModelText(std::string_view bytes) {
  TextFilter f;
  std::string out = f.feed(bytes);
  f.finish();
  return out;
}

}  // namespace screw::ai
