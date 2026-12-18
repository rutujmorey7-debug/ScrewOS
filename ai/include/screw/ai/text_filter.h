#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace screw::ai {

/// Turns the raw bytes a model emits into text that is safe and readable to show.
/// It is a streaming filter: token pieces may split a UTF-8 character, so an incomplete tail is held
/// back until the next piece. Removed: bytes that are not valid UTF-8 (overlong forms, surrogates,
/// values above U+10FFFF, stray continuation bytes), control characters other than newline and tab
/// (including NUL, ESC, DEL and the C1 range), carriage returns, the replacement character U+FFFD,
/// non-characters, and invisible/bidirectional formatting characters that could disguise text.
class TextFilter {
 public:
  /// Appends `bytes`; returns the clean text that is complete so far.
  std::string feed(std::string_view bytes);
  /// Ends the stream: an unfinished character at the end is dropped. Returns nothing more to show.
  void finish();
  /// Number of bytes/characters removed so far (diagnostics).
  std::size_t removed() const noexcept { return removed_; }

 private:
  std::string pending_;
  std::size_t removed_ = 0;
};

/// One-shot version for whole strings (e.g. loading older saved conversations).
std::string cleanModelText(std::string_view bytes);

}  // namespace screw::ai
