# SCREW OS application icon system

Source of truth: `assets/icons/gen_svg.py` (hand-composed vector artwork, 256x256, rounded-square tile, gradient + gloss, soft shadow; no text, letters or emoji).
`assets/icons/build_icons.sh` renders `svg/*.svg` to transparent PNGs at 16/32/48/64/128/256 (`png/<size>/screw-<name>.png`, optipng when installed) and regenerates `appicons.qrc`.
No raster image-generation model is available in the build environment, so the logos are vector illustrations authored in code, not AI-rendered bitmaps.

Logos (25): explorer, settings, terminal, taskmanager, appearance, applications, sysinfo, ai, notepad, calculator, paint, wincompat, wincompat-open,
appimage-launcher, pkg-installer, kryoffice (+ -writer, -sheets, -slides, -pdf), file, and browser, mediaplayer, imageviewer, store (artwork only: those apps do not exist yet).

Runtime: `screw::appicons` (`assets/icons/app_icons.*`, embedded Qt resource) resolves an app id (`org.screwos.explorer`), icon name (`screw-explorer`, legacy `wine`) or desktop file to a logo.
Used by the taskbar, Start menu (pinned, all apps, search, recommended), window title bars, Alt+Tab switcher, Task View, desktop `.desktop` shortcuts, Settings > Apps lists, Explorer "Open with".
Apps with no bundled logo (third-party packages) fall back to the old letter tile. Installed to the ISO as `hicolor/<size>x<size>/apps/screw-*.png` and `scalable/apps/screw-*.svg`; `.desktop` files use `Icon=screw-<name>`.
Test: `test_app_icons` (all sizes present, transparent corners, unique images, every built-in app id and launcher `Icon=` resolves).
