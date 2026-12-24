#pragma once

#include <string>

#include "screw/core/config.h"
#include "screw/core/palette.h"
#include "screw/core/status.h"

namespace screw::desktop {

enum class ThemeMode { Dark, Light };
/// Solid = opaque surfaces; Glass = translucent surfaces with blur ("liquid glass"); Minimal = flat,
/// no shadows, thin borders.
enum class SurfaceStyle { Solid, Glass, Minimal };
enum class DockPosition { Bottom, Left, Right };

const char* toString(ThemeMode) noexcept;
const char* toString(SurfaceStyle) noexcept;
const char* toString(DockPosition) noexcept;

/// Everything the user can customize about the look of the desktop. Persisted under "theme.*".
struct Theme {
  ThemeMode mode = ThemeMode::Light;       ///< Light = classic grey, Dark = dark grey.
  SurfaceStyle style = SurfaceStyle::Solid;  ///< Solid = bevelled 3-D controls, Minimal = flat. (Glass is not drawn by the classic shell.)
  std::string accent = "#0A246A";    ///< "#RRGGBB": active title bars and selections.
  int windowRadius = 0;              ///< 0..28 px (kept for old settings files; the classic shell draws square windows).
  double windowOpacity = 1.0;        ///< 0.5..1.
  int blurRadius = 0;                ///< 0..60 px (0 = no blur).
  int dockSize = 52;                 ///< Icon size at rest, 32..96 px.
  DockPosition dockPosition = DockPosition::Bottom;
  double dockOpacity = 0.72;         ///< 0.2..1.
  int dockSpacing = 8;               ///< 0..24 px.
  double dockMagnification = 1.7;    ///< Peak scale, 1..2.5 (1 = off).
  bool dockAutoHide = false;
  int topBarHeight = 30;             ///< Taskbar height, 22..44 px.
  bool topBarTranslucent = true;
  std::string fontFamily = "Tahoma";  ///< Falls back to Segoe UI / DejaVu Sans when not installed. Empty = system default.
  int fontSize = 9;                  ///< 8..20 pt.
  /// Low-end hardware mode: no blur, no translucency, no shadows, flat surfaces.
  bool reducedGraphics = false;
  bool uiSounds = false;
  /// "gradient:ember" | "gradient:aurora" | "gradient:graphite" | "solid:#RRGGBB" | "image:/absolute/path".
  std::string wallpaper = "image:/usr/share/backgrounds/screw/screw-default.jpg";  ///< Shipped in the ISO; the desktop shows #3A6EA5 if the file is missing.
};

bool isValidHexColor(const std::string& text) noexcept;

/// Reads "theme.*" keys. Missing keys keep the defaults; invalid or out-of-range values are replaced
/// by the nearest valid value or the default and described in `warnings` (when non-null).
Theme themeFromConfig(const core::Config& config, std::string* warnings = nullptr);
core::Status saveTheme(const Theme& theme, core::Config& config);

/// The theme as it should actually be drawn: reducedGraphics switches blur, translucency and glass off.
Theme effectiveTheme(const Theme& theme);

/// Built-in presets: "classic" (default grey, navy title bars), "xp" (blue title bars), "classic-dark",
/// "midnight" (dark glass, legacy), "daylight", "glass", "minimal" (flat), "contrast" (high contrast). Returns false for an unknown name.
bool themePreset(const std::string& name, Theme& out);

core::Palette resolvePalette(const Theme& theme);

struct WallpaperSpec {
  enum class Kind { Gradient, Solid, Image } kind = Kind::Gradient;
  std::string value;  ///< Gradient name, "#RRGGBB" or an absolute path.
};
/// Parses `Theme::wallpaper`; falls back to the default gradient (and sets `error`) if malformed.
WallpaperSpec parseWallpaper(const std::string& text, std::string* error = nullptr);

/// "rgba(r, g, b, a)" for a "#RRGGBB" color; opaque black for malformed input.
std::string rgba(const std::string& hex, double alpha);

/// Qt style sheet for the whole desktop (windows' contents, controls, menus, scrollbars).
std::string buildStyleSheet(const Theme& theme);

}  // namespace screw::desktop
