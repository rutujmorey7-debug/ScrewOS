#include "screw/desktop/theme.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace screw::desktop {

const char* toString(ThemeMode m) noexcept { return m == ThemeMode::Light ? "light" : "dark"; }
const char* toString(SurfaceStyle s) noexcept {
  switch (s) {
    case SurfaceStyle::Solid: return "solid";
    case SurfaceStyle::Glass: return "glass";
    case SurfaceStyle::Minimal: return "minimal";
  }
  return "glass";
}
const char* toString(DockPosition p) noexcept {
  switch (p) {
    case DockPosition::Bottom: return "bottom";
    case DockPosition::Left: return "left";
    case DockPosition::Right: return "right";
  }
  return "bottom";
}

bool isValidHexColor(const std::string& t) noexcept {
  if (t.size() != 7 || t[0] != '#') return false;
  return std::all_of(t.begin() + 1, t.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

namespace {

void note(std::string* warnings, const std::string& text) {
  if (warnings == nullptr) return;
  if (!warnings->empty()) *warnings += "; ";
  *warnings += text;
}

int clampInt(const core::Config& c, const char* key, int fallback, int lo, int hi, std::string* w) {
  if (!c.has(key)) return fallback;
  const std::string raw = c.getString(key);
  char* end = nullptr;
  const long v = std::strtol(raw.c_str(), &end, 10);
  if (raw.empty() || end == nullptr || *end != '\0') {
    note(w, std::string(key) + " is not a number; using " + std::to_string(fallback));
    return fallback;
  }
  const int clamped = static_cast<int>(std::max<long>(lo, std::min<long>(hi, v)));
  if (clamped != v) note(w, std::string(key) + " out of range; using " + std::to_string(clamped));
  return clamped;
}

double clampDouble(const core::Config& c, const char* key, double fallback, double lo, double hi, std::string* w) {
  if (!c.has(key)) return fallback;
  const std::string raw = c.getString(key);
  char* end = nullptr;
  const double v = std::strtod(raw.c_str(), &end);
  if (raw.empty() || end == nullptr || *end != '\0' || v != v) {
    note(w, std::string(key) + " is not a number; using " + std::to_string(fallback));
    return fallback;
  }
  const double clamped = std::max(lo, std::min(hi, v));
  if (clamped != v) note(w, std::string(key) + " out of range; using " + std::to_string(clamped));
  return clamped;
}

template <class E>
E choice(const core::Config& c, const char* key, E fallback, std::initializer_list<E> options, std::string* w) {
  if (!c.has(key)) return fallback;
  const std::string raw = c.getString(key);
  for (const E o : options) {
    if (raw == toString(o)) return o;
  }
  note(w, std::string(key) + " has unknown value '" + raw + "'; using " + toString(fallback));
  return fallback;
}

}  // namespace

Theme themeFromConfig(const core::Config& c, std::string* w) {
  Theme t;
  t.mode = choice(c, "theme.mode", t.mode, {ThemeMode::Dark, ThemeMode::Light}, w);
  t.style = choice(c, "theme.style", t.style, {SurfaceStyle::Solid, SurfaceStyle::Glass, SurfaceStyle::Minimal}, w);
  if (c.has("theme.accent")) {
    const std::string a = c.getString("theme.accent");
    if (isValidHexColor(a)) t.accent = a;
    else note(w, "theme.accent '" + a + "' is not #RRGGBB; using " + t.accent);
  }
  t.windowRadius = clampInt(c, "theme.window_radius", t.windowRadius, 0, 28, w);
  t.windowOpacity = clampDouble(c, "theme.window_opacity", t.windowOpacity, 0.5, 1.0, w);
  t.blurRadius = clampInt(c, "theme.blur_radius", t.blurRadius, 0, 60, w);
  t.dockSize = clampInt(c, "theme.dock_size", t.dockSize, 32, 96, w);
  t.dockPosition = choice(c, "theme.dock_position", t.dockPosition, {DockPosition::Bottom, DockPosition::Left, DockPosition::Right}, w);
  t.dockOpacity = clampDouble(c, "theme.dock_opacity", t.dockOpacity, 0.2, 1.0, w);
  t.dockSpacing = clampInt(c, "theme.dock_spacing", t.dockSpacing, 0, 24, w);
  t.dockMagnification = clampDouble(c, "theme.dock_magnification", t.dockMagnification, 1.0, 2.5, w);
  t.dockAutoHide = c.getBool("theme.dock_auto_hide", t.dockAutoHide);
  t.topBarHeight = clampInt(c, "theme.top_bar_height", t.topBarHeight, 22, 44, w);
  t.topBarTranslucent = c.getBool("theme.top_bar_translucent", t.topBarTranslucent);
  t.fontFamily = c.getString("theme.font_family", t.fontFamily);
  if (t.fontFamily.size() > 80 || t.fontFamily.find_first_of("\"';{}\n") != std::string::npos) {
    note(w, "theme.font_family contains unsafe characters; using the system font");
    t.fontFamily.clear();
  }
  t.fontSize = clampInt(c, "theme.font_size", t.fontSize, 8, 20, w);
  t.reducedGraphics = c.getBool("theme.reduced_graphics", t.reducedGraphics);
  t.uiSounds = c.getBool("theme.ui_sounds", t.uiSounds);
  if (c.has("theme.wallpaper")) {
    std::string err;
    parseWallpaper(c.getString("theme.wallpaper"), &err);
    if (err.empty()) t.wallpaper = c.getString("theme.wallpaper");
    else note(w, "theme.wallpaper: " + err);
  }
  return t;
}

core::Status saveTheme(const Theme& t, core::Config& c) {
  const std::pair<const char*, std::string> text[] = {
      {"theme.mode", toString(t.mode)},           {"theme.style", toString(t.style)},
      {"theme.accent", t.accent},                 {"theme.dock_position", toString(t.dockPosition)},
      {"theme.font_family", t.fontFamily},        {"theme.wallpaper", t.wallpaper}};
  for (const auto& [k, v] : text) {
    if (auto s = c.set(k, v); !s.isOk()) return s;
  }
  const std::pair<const char*, int> ints[] = {{"theme.window_radius", t.windowRadius}, {"theme.blur_radius", t.blurRadius},
                                              {"theme.dock_size", t.dockSize},         {"theme.dock_spacing", t.dockSpacing},
                                              {"theme.top_bar_height", t.topBarHeight}, {"theme.font_size", t.fontSize}};
  for (const auto& [k, v] : ints) {
    if (auto s = c.setInt(k, v); !s.isOk()) return s;
  }
  const std::pair<const char*, double> doubles[] = {{"theme.window_opacity", t.windowOpacity},
                                                    {"theme.dock_opacity", t.dockOpacity},
                                                    {"theme.dock_magnification", t.dockMagnification}};
  for (const auto& [k, v] : doubles) {
    if (auto s = c.setDouble(k, v); !s.isOk()) return s;
  }
  const std::pair<const char*, bool> bools[] = {{"theme.dock_auto_hide", t.dockAutoHide},
                                                {"theme.top_bar_translucent", t.topBarTranslucent},
                                                {"theme.reduced_graphics", t.reducedGraphics},
                                                {"theme.ui_sounds", t.uiSounds}};
  for (const auto& [k, v] : bools) {
    if (auto s = c.setBool(k, v); !s.isOk()) return s;
  }
  return core::Status::success();
}

Theme effectiveTheme(const Theme& in) {
  Theme t = in;
  if (t.reducedGraphics) {
    t.blurRadius = 0;
    t.windowOpacity = 1.0;
    t.dockOpacity = 1.0;
    t.topBarTranslucent = false;
    if (t.style == SurfaceStyle::Glass) t.style = SurfaceStyle::Solid;
  }
  return t;
}

bool themePreset(const std::string& name, Theme& out) {
  Theme t;
  if (name == "classic") {
  } else if (name == "xp") {
    t.accent = "#0A5FD9";
    t.wallpaper = "solid:#5A7EDC";
  } else if (name == "classic-dark") {
    t.mode = ThemeMode::Dark;
    t.accent = "#2F5FA8";
    t.wallpaper = "solid:#1E2A38";
  } else if (name == "midnight") {
    t.mode = ThemeMode::Dark;
    t.accent = "#FF6A38";
    t.wallpaper = "gradient:ember";
  } else if (name == "daylight") {
    t.mode = ThemeMode::Light;
    t.wallpaper = "gradient:aurora";
  } else if (name == "glass") {
    t.style = SurfaceStyle::Glass;
    t.windowOpacity = 0.82;
    t.blurRadius = 40;
    t.dockOpacity = 0.55;
    t.windowRadius = 18;
  } else if (name == "minimal") {
    t.style = SurfaceStyle::Minimal;
    t.windowRadius = 4;
    t.blurRadius = 0;
    t.windowOpacity = 1.0;
    t.dockOpacity = 1.0;
    t.dockMagnification = 1.0;
    t.topBarTranslucent = false;
    t.wallpaper = "gradient:graphite";
  } else if (name == "contrast") {
    t.style = SurfaceStyle::Solid;
    t.blurRadius = 0;
    t.windowOpacity = 1.0;
    t.dockOpacity = 1.0;
    t.topBarTranslucent = false;
    t.accent = "#FFD400";
    t.wallpaper = "solid:#000000";
  } else {
    return false;
  }
  out = t;
  return true;
}

core::Palette resolvePalette(const Theme& t) {
  // Classic desktop colours: grey window face, white content, black text; selections use the accent.
  core::Palette p;
  if (t.mode == ThemeMode::Light) {
    p = core::Palette{"#D4D0C8", "#FFFFFF", "#000000", "#505050", t.accent, "#808080", false};
  } else {
    p = core::Palette{"#3A3A3A", "#232323", "#EDEDED", "#A8A8A8", t.accent, "#707070", true};
  }
  return p;
}

WallpaperSpec parseWallpaper(const std::string& text, std::string* error) {
  WallpaperSpec spec{WallpaperSpec::Kind::Gradient, "ember"};
  auto bad = [&](const std::string& why) {
    if (error != nullptr) *error = why;
    return WallpaperSpec{WallpaperSpec::Kind::Gradient, "ember"};
  };
  const auto colon = text.find(':');
  if (colon == std::string::npos) return bad("expected 'kind:value'");
  const std::string kind = text.substr(0, colon), value = text.substr(colon + 1);
  if (kind == "gradient") {
    if (value != "ember" && value != "aurora" && value != "graphite") return bad("unknown gradient '" + value + "'");
    return {WallpaperSpec::Kind::Gradient, value};
  }
  if (kind == "solid") {
    if (!isValidHexColor(value)) return bad("solid wallpaper needs #RRGGBB");
    return {WallpaperSpec::Kind::Solid, value};
  }
  if (kind == "image") {
    if (value.empty() || value[0] != '/' || value.find('\n') != std::string::npos) return bad("image wallpaper needs an absolute path");
    return {WallpaperSpec::Kind::Image, value};
  }
  return bad("unknown wallpaper kind '" + kind + "'");
}

std::string rgba(const std::string& hex, double alpha) {
  unsigned r = 0, g = 0, b = 0;
  if (isValidHexColor(hex)) std::sscanf(hex.c_str(), "#%2x%2x%2x", &r, &g, &b);
  char buf[64];
  std::snprintf(buf, sizeof buf, "rgba(%u, %u, %u, %.2f)", r, g, b, std::max(0.0, std::min(1.0, alpha)));
  return buf;
}

std::string buildStyleSheet(const Theme& in) {
  const Theme t = effectiveTheme(in);
  const core::Palette p = resolvePalette(t);
  const bool flat = t.style == SurfaceStyle::Minimal;
  // Bevels: Qt draws "outset"/"inset" borders from one colour (light top-left, dark bottom-right).
  const std::string raised = flat ? "1px solid " + p.secondary : "2px outset " + p.background;
  const std::string sunken = flat ? "1px solid " + p.secondary : "2px inset " + p.background;
  const std::string face = p.background;
  const std::string white = p.surface;
  const std::string selText = "#FFFFFF";
  std::string css;
  if (!t.fontFamily.empty()) css += "* { font-family: \"" + t.fontFamily + "\", \"Segoe UI\", \"DejaVu Sans\", sans-serif; }\n";
  css += "* { font-size: " + std::to_string(t.fontSize) + "pt; }\n";
  css += "QWidget { background: " + face + "; color: " + p.text + "; }\n";
  css += "QLabel, QCheckBox, QRadioButton, QGroupBox { background: transparent; }\n";
  css += "QPushButton, QToolButton { background: " + face + "; border: " + raised + "; padding: 2px 10px; min-height: 17px; }\n";
  css += "QToolButton { padding: 1px 4px; }\n";
  css += "QPushButton:pressed, QToolButton:pressed, QToolButton:checked { border: " + sunken + "; background: " + p.background + "; }\n";
  css += "QPushButton:default { border: 2px solid " + p.text + "; }\n";
  css += "QPushButton:disabled, QToolButton:disabled { color: " + p.secondary + "; }\n";
  css += "QPushButton:focus { outline: 1px dotted " + p.text + "; }\n";
  css += "QLineEdit, QPlainTextEdit, QTextEdit, QTextBrowser, QComboBox, QSpinBox, QDoubleSpinBox { background: " + white + "; color: " + p.text + "; border: " +
         sunken + "; padding: 1px 2px; selection-background-color: " + p.accent + "; selection-color: " + selText + "; }\n";
  css += "QComboBox::drop-down { border: " + raised + "; width: 14px; background: " + face + "; }\n";
  css += "QComboBox QAbstractItemView { background: " + white + "; border: 1px solid " + p.text + "; selection-background-color: " + p.accent + "; selection-color: " + selText + "; }\n";
  css += "QTableView, QTreeView, QListView, QListWidget { background: " + white + "; alternate-background-color: " + white + "; border: " + sunken +
         "; selection-background-color: " + p.accent + "; selection-color: " + selText + "; }\n";
  css += "QHeaderView::section { background: " + face + "; color: " + p.text + "; border: " + raised + "; padding: 1px 4px; }\n";
  css += "QToolBar { background: " + face + "; border: none; spacing: 2px; }\n";
  css += "QStatusBar { background: " + face + "; color: " + p.text + "; }\n";
  css += "QStatusBar::item { border: none; }\n";
  css += "QMenuBar { background: " + face + "; }\nQMenuBar::item:selected { background: " + p.accent + "; color: " + selText + "; }\n";
  css += "QMenu { background: " + face + "; border: " + raised + "; padding: 2px; }\n";
  css += "QMenu::item { padding: 3px 22px 3px 22px; }\nQMenu::item:selected { background: " + p.accent + "; color: " + selText + "; }\n"
         "QMenu::item:disabled { color: " + p.secondary + "; }\nQMenu::separator { height: 2px; background: " + p.secondary + "; margin: 3px 2px; }\n";
  css += "QTabWidget::pane { border: " + raised + "; top: -1px; }\n";
  css += "QTabBar::tab { background: " + face + "; border: " + raised + "; border-bottom: none; padding: 2px 10px; margin-right: 1px; }\n";
  css += "QTabBar::tab:selected { padding-bottom: 4px; }\n";
  css += "QScrollBar:vertical { background: " + white + "; width: 16px; margin: 0; }\nQScrollBar:horizontal { background: " + white + "; height: 16px; margin: 0; }\n"
         "QScrollBar::handle { background: " + face + "; border: " + raised + "; min-height: 20px; min-width: 20px; }\n"
         "QScrollBar::add-line, QScrollBar::sub-line { background: none; border: none; height: 0; width: 0; }\n"
         "QScrollBar::add-page, QScrollBar::sub-page { background: none; }\n";
  css += "QProgressBar { background: " + white + "; border: " + sunken + "; text-align: center; }\n"
         "QProgressBar::chunk { background: " + p.accent + "; width: 8px; margin: 1px; }\n";
  css += "QCheckBox::indicator, QRadioButton::indicator { width: 13px; height: 13px; background: " + white + "; border: " + sunken + "; }\n"
         "QCheckBox::indicator:checked { background: " + p.accent + "; }\nQRadioButton::indicator { border-radius: 7px; }\nQRadioButton::indicator:checked { background: " + p.accent + "; }\n";
  css += "QGroupBox { border: 1px solid " + p.secondary + "; margin-top: 8px; padding-top: 6px; }\nQGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }\n";
  css += "QToolTip { background: #FFFFE1; color: #000000; border: 1px solid #000000; padding: 1px; }\n";
  css += "QSplitter::handle { background: " + face + "; }\n";
  return css;
}

}  // namespace screw::desktop
