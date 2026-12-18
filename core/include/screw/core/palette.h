#pragma once

#include <string>
#include <string_view>

namespace screw::core {

/// Colors used by SCREW applications, as "#RRGGBB" strings (toolkit-neutral).
struct Palette {
  std::string background;
  std::string surface;
  std::string text;
  std::string mutedText;
  std::string accent;
  std::string secondary;
  bool dark = true;
};

/// The default SCREW OS dark palette (#080A0B, #14191C, #F0EEE7, #A9B2B7,
/// #FF6A38, #8DDAE5).
inline Palette darkPalette() {
  return Palette{"#080A0B", "#14191C", "#F0EEE7", "#A9B2B7", "#FF6A38", "#8DDAE5", true};
}

/// Light variant derived from the same palette: the warm off-white becomes the
/// background and the near-black becomes the text color. The surface (#FFFFFF)
/// and muted text (#5A6469) are SCREW additions for the light theme only.
inline Palette lightPalette() {
  return Palette{"#F0EEE7", "#FFFFFF", "#080A0B", "#5A6469", "#FF6A38", "#8DDAE5", false};
}

/// "light" selects the light palette; anything else yields the dark palette.
inline Palette paletteForTheme(std::string_view name) {
  return name == "light" ? lightPalette() : darkPalette();
}

}  // namespace screw::core
