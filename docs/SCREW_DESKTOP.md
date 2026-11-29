# SCREW desktop shell (GUI slice 1)

`screw-shell` is the desktop: wallpaper, top bar, dock and application windows.

## Layout
- `desktop/core` (`screw::desktop`, Qt-free, unit-tested): `WindowManager` (window model, focus stack,
  snapping, drag/resize, workspaces), `Theme` (light/dark, solid/glass/minimal, accent, radius, dock and bar
  settings, wallpaper), `system_status` (battery/network/backlight read from sysfs).
- `desktop/shell` (Qt 6): `ShellWindow`, `AppFrame` (title bar, resize, snap preview, animations), `Dock`
  (magnification, running dots, pin/unpin, reorder), `TopBar`, `DesktopView` (real ~/Desktop icons),
  built-in apps in `builtin_apps.cpp`.

## Built-in apps so far
Finder (Explorer), System (Control Center), Task Manager, Appearance, Applications (ScrewAppFS), About.

## Behaviour notes (honest limits)
- Backdrop blur needs compositor support: the setting is saved but not drawn.
- Wi-Fi/Bluetooth/brightness are read-only status; items are hidden when the hardware is not detected.
- No sound indicator, dock auto-hide or UI sounds yet; no lock screen, login or shutdown yet.
- Not built yet: Terminal, Browser, Notes, Calculator, etc., SCREW AI/AI Studio, App Store catalogue.
- Settings persist in the SCREW config file (`--config FILE` to override).

## Testing
- Unit: `test_window_manager`, `test_theme`, `test_system_status`.
- Offscreen: `shell_offscreen_smoke` (ctest) opens three apps and checks they are visible.
- Manual (NOT YET RUN on a real Wayland/labwc session): fullscreen startup, Alt+Tab/Alt+F4/Meta+arrows,
  snapping by dragging to edges, dock magnification with a mouse, workspace switching, launching an
  installed .screwapp from the dock.
