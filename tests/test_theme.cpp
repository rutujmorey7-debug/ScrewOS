#include "screw/desktop/theme.h"
#include "test_framework.h"

using namespace screw::desktop;

SCREW_TEST(theme_defaultsRoundTripThroughConfig) {
  Theme t;
  t.mode = ThemeMode::Light;
  t.style = SurfaceStyle::Minimal;
  t.accent = "#8DDAE5";
  t.windowRadius = 6;
  t.windowOpacity = 0.8;
  t.dockSize = 64;
  t.dockPosition = DockPosition::Left;
  t.dockAutoHide = true;
  t.fontFamily = "Inter";
  t.wallpaper = "solid:#112233";
  screw::core::Config c = screw::core::Config::withDefaults();
  CHECK(saveTheme(t, c).isOk());
  std::string warnings;
  const Theme back = themeFromConfig(c, &warnings);
  CHECK(warnings.empty());
  CHECK(back.mode == ThemeMode::Light);
  CHECK(back.style == SurfaceStyle::Minimal);
  CHECK_EQ(back.accent, std::string("#8DDAE5"));
  CHECK_EQ(back.windowRadius, 6);
  CHECK(back.windowOpacity > 0.799 && back.windowOpacity < 0.801);
  CHECK(back.dockPosition == DockPosition::Left);
  CHECK(back.dockAutoHide);
  CHECK_EQ(back.fontFamily, std::string("Inter"));
  CHECK_EQ(back.wallpaper, std::string("solid:#112233"));
  // Round-trip through the file text too.
  screw::core::Config again;
  CHECK(again.loadFromString(c.toString()).isOk());
  CHECK_EQ(themeFromConfig(again).dockSize, 64);
}

SCREW_TEST(theme_invalidValuesAreClampedOrRejectedWithWarnings) {
  screw::core::Config c;
  CHECK(c.set("theme.accent", "red").isOk());
  CHECK(c.set("theme.window_radius", "9999").isOk());
  CHECK(c.set("theme.dock_size", "abc").isOk());
  CHECK(c.set("theme.window_opacity", "-3").isOk());
  CHECK(c.set("theme.dock_position", "ceiling").isOk());
  CHECK(c.set("theme.wallpaper", "image:relative/path").isOk());
  CHECK(c.set("theme.font_family", "Evil\"; } * { display:none").isOk());
  std::string warnings;
  const Theme t = themeFromConfig(c, &warnings);
  CHECK_EQ(t.accent, std::string("#FF6A38"));
  CHECK_EQ(t.windowRadius, 28);
  CHECK_EQ(t.dockSize, 52);
  CHECK(t.windowOpacity >= 0.5);
  CHECK(t.dockPosition == DockPosition::Bottom);
  CHECK_EQ(t.wallpaper, std::string("gradient:ember"));
  CHECK(t.fontFamily.empty());  // would have broken out of the style sheet
  for (const char* key : {"theme.accent", "theme.window_radius", "theme.dock_size", "theme.window_opacity", "theme.dock_position",
                          "theme.wallpaper", "theme.font_family"}) {
    CHECK(warnings.find(key) != std::string::npos);
  }
}

SCREW_TEST(theme_reducedGraphicsTurnsOffBlurAndTranslucency) {
  Theme t;
  t.style = SurfaceStyle::Glass;
  t.blurRadius = 40;
  t.windowOpacity = 0.7;
  t.reducedGraphics = true;
  const Theme e = effectiveTheme(t);
  CHECK_EQ(e.blurRadius, 0);
  CHECK(e.windowOpacity == 1.0);
  CHECK(e.style == SurfaceStyle::Solid);
  CHECK(!e.topBarTranslucent);
  CHECK_EQ(t.blurRadius, 40);  // the user's setting itself is untouched
  CHECK(buildStyleSheet(t).find("rgba(20, 25, 28, 0.70)") == std::string::npos);  // no translucent surface colour
  Theme glass;
  glass.windowOpacity = 0.7;
  CHECK(buildStyleSheet(glass).find("rgba(20, 25, 28, 0.70)") != std::string::npos);
}

SCREW_TEST(theme_presetsAreValidAndDistinct) {
  Theme dark, light, minimal;
  CHECK(themePreset("midnight", dark));
  CHECK(themePreset("daylight", light));
  CHECK(themePreset("minimal", minimal));
  Theme x;
  CHECK(themePreset("glass", x));
  CHECK(themePreset("contrast", x));
  CHECK(!themePreset("nope", x));
  CHECK(light.mode == ThemeMode::Light);
  CHECK(minimal.style == SurfaceStyle::Minimal);
  CHECK(resolvePalette(light).background == "#F0EEE7");
  CHECK(resolvePalette(dark).background == "#080A0B");
  screw::core::Config c;
  CHECK(saveTheme(x, c).isOk());
  std::string w;
  themeFromConfig(c, &w);
  CHECK(w.empty());  // every preset survives validation untouched
}

SCREW_TEST(theme_accentAndFontFlowIntoTheStyleSheet) {
  Theme t;
  t.accent = "#8DDAE5";
  t.fontFamily = "Inter";
  t.fontSize = 12;
  const std::string css = buildStyleSheet(t);
  CHECK(css.find("#8DDAE5") != std::string::npos);
  CHECK(css.find("font-family: \"Inter\"") != std::string::npos);
  CHECK(css.find("font-size: 12pt") != std::string::npos);
  CHECK(css.find("#FF6A38") == std::string::npos);
  CHECK(isValidHexColor("#a1B2c3"));
  CHECK(!isValidHexColor("#12345"));
  CHECK(!isValidHexColor("123456"));
  CHECK(!isValidHexColor("#12345g"));
  CHECK_EQ(rgba("#FF6A38", 0.5), std::string("rgba(255, 106, 56, 0.50)"));
  CHECK_EQ(rgba("garbage", 2.0), std::string("rgba(0, 0, 0, 1.00)"));
}

SCREW_TEST(theme_wallpaperParsing) {
  std::string err;
  CHECK(parseWallpaper("gradient:aurora", &err).kind == WallpaperSpec::Kind::Gradient && err.empty());
  CHECK(parseWallpaper("solid:#000000", &err).kind == WallpaperSpec::Kind::Solid && err.empty());
  CHECK(parseWallpaper("image:/usr/share/x.png", &err).kind == WallpaperSpec::Kind::Image && err.empty());
  for (const char* bad : {"", "gradient:nope", "solid:red", "image:", "image:rel.png", "video:/x", "nocolon"}) {
    err.clear();
    const auto w = parseWallpaper(bad, &err);
    CHECK(!err.empty());
    CHECK(w.kind == WallpaperSpec::Kind::Gradient);  // a safe fallback is always returned
  }
}
