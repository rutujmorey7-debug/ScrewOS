# SCREW OS application design system (Windows 11 / Fluent-inspired)

Scope: application windows and their content only. The desktop (taskbar, Start menu, wallpaper, tray, desktop icons, window
manager logic `desktop::WindowManager`, compositor, boot/login) is **not** restyled; the desktop's global style sheet is unchanged.

## Pieces
- `desktop/shell/ui/fluent.{h,cpp}` - `screw::ui::Tokens` (light/dark colours from the desktop theme, accent from the theme accent,
  mica-style window surface), `Tokens::baseStyleSheet()` (buttons incl. `#accent`/`#danger`, tool buttons, fields, search boxes,
  combo boxes, check/radio, sliders, progress bars, lists/tables/trees, menus, tabs, thin scroll bars, status/tool bars, group boxes,
  tooltips) and `applyFluentStyle()`.
- `desktop/shell/app_frame.{h,cpp}` - the application window frame: 8 px rounded corners, hairline border, soft drop shadow (off when
  maximised or in "reduced graphics" mode), 32 px title bar with the app tile (same colours as the taskbar tile), 46 px caption buttons
  (red close hover). It applies the shared style to **every** app's content when the window is created, so new apps get the look without
  extra code. Apps that compose their own sheet (Settings) set the property `screwOwnStyle`.
- Settings builds on the same tokens (`settings/settings_style.h`); Settings-only rules stay there.
- App tweaks: Calculator (accent "=", no custom colours), Paint (tool button size, rounded swatches), Terminal (rounded dark panes).

## Verified
Pixel comparison of the desktop with no windows and of the taskbar strip with each app open, before vs after: identical (only the clock
digits differ). `screw-shell --smoke` checks every open app window has the style, the Settings sheet is not replaced, both generated
sheets parse, text contrast >= 7:1 (light/dark) and white-on-accent >= 4.5:1, and the maximise/restore/minimise buttons work.

## Limits
- Window corners and shadows are drawn by the frame inside the shell window; nothing is changed in the compositor, so top-level dialogs
  (QMessageBox etc.) keep the window manager's frame and cannot be rounded.
- No acrylic/blur: it would need compositor support. "Mica" is a solid, accent-tinted surface.
- The standalone `screw-explorer` binary (outside the shell) keeps its own dark sheet; Explorer inside the shell uses the shared style.
- Not styled because they do not exist in this repository: Screw Browser, Image Viewer. KryOffice keeps ONLYOFFICE's own interface.
- Shadow cost on slow hardware was not measured; "reduced graphics" turns it off.
