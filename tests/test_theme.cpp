#include <cstdio>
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
  CHECK_EQ(t.accent, Theme{}.accent);
  CHECK_EQ(t.windowRadius, 28);
  CHECK_EQ(t.dockSize, 52);
  CHECK(t.windowOpacity >= 0.5);
  CHECK(t.dockPosition == DockPosition::Bottom);
  CHECK_EQ(t.wallpaper, Theme{}.wallpaper);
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
  CHECK(buildStyleSheet(t).find("rgba(") == std::string::npos);  // the classic style sheet never uses translucent colours
}

SCREW_TEST(theme_classicDefaultsAreWin32Style) {
  const Theme d;
  CHECK(d.mode == ThemeMode::Light);
  CHECK_EQ(d.windowRadius, 0);
  CHECK_EQ(d.blurRadius, 0);
  CHECK(d.windowOpacity == 1.0);
  CHECK_EQ(d.fontFamily, std::string("Tahoma"));
  CHECK_EQ(d.fontSize, 9);
  CHECK_EQ(resolvePalette(d).background, std::string("#D4D0C8"));  // classic grey face
  CHECK_EQ(resolvePalette(d).surface, std::string("#FFFFFF"));     // white content
  const std::string css = buildStyleSheet(d);
  CHECK(css.find("2px outset") != std::string::npos);  // bevelled buttons
  CHECK(css.find("2px inset") != std::string::npos);   // sunken text boxes
  CHECK(css.find("Tahoma") != std::string::npos);
  Theme flat = d;
  flat.style = SurfaceStyle::Minimal;
  CHECK(buildStyleSheet(flat).find("outset") == std::string::npos);
}

SCREW_TEST(theme_presetsAreValidAndDistinct) {
  Theme dark, light, minimal;
  CHECK(themePreset("midnight", dark));
  Theme classic, xp;
  CHECK(themePreset("classic", classic));
  CHECK(themePreset("xp", xp));
  CHECK(xp.accent != classic.accent);
  CHECK(themePreset("daylight", light));
  CHECK(themePreset("minimal", minimal));
  Theme x;
  CHECK(themePreset("glass", x));
  CHECK(themePreset("contrast", x));
  CHECK(!themePreset("nope", x));
  CHECK(light.mode == ThemeMode::Light);
  CHECK(minimal.style == SurfaceStyle::Minimal);
  CHECK(resolvePalette(light).background == "#D4D0C8");
  CHECK(resolvePalette(dark).background == "#3A3A3A");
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

// The default wallpaper must be a valid image spec that points at a picture shipped in the ISO overlay.
SCREW_TEST(theme_defaultWallpaperIsShippedPicture) {
  std::string err;
  const auto w = parseWallpaper(Theme{}.wallpaper, &err);
  CHECK(err.empty());
  CHECK(w.kind == WallpaperSpec::Kind::Image);
  const std::string prefix = "/usr/share/backgrounds/screw/";
  CHECK(w.value.rfind(prefix, 0) == 0);
  const std::string file = std::string(SCREW_SOURCE_DIR) + "/config/rootfs" + w.value;
  std::FILE* f = std::fopen(file.c_str(), "rb");
  CHECK(f != nullptr);
  if (f) {
    unsigned char sig[2] = {0, 0};
    CHECK(std::fread(sig, 1, 2, f) == 2 && sig[0] == 0xFF && sig[1] == 0xD8);  // JPEG
    std::fclose(f);
  }
}
