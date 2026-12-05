# SCREW Desktop (classic Win32-style shell)

`screw-shell` is a Qt 6 desktop in the style of Windows 2000/XP: simple, small, fast. No blur, no translucency, no
animations by default.

## What is there
- **Desktop**: solid colour, gradient or image wallpaper; small aligned icons you can drag (positions are not saved yet);
  right-click menu (New folder/text file, Refresh, Open Terminal, Appearance, Display).
- **Taskbar**: Start button (bottom-left), one button per window, tray with network state, notifications and a clock.
  A volume indicator appears only when /proc/asound/cards lists a sound card; it shows status only.
- **Window manager** (`screw::desktop::WindowManager`, Qt-free and unit-tested): classic title bars with
  minimise/maximise/close, drag, 8-way resize, borders, focus and stacking, double-click title to maximise, restore, snap
  to edges/corners, taskbar buttons that raise/minimise windows.
- **Start menu**: Programs, File Explorer, SCREW AI, Settings, Terminal, Notepad, Paint, Calculator, Task Manager, Power,
  Restart, Shut Down. Restart and Shut Down ask first; `SCREW_POWER_DRY_RUN=1` skips the real command (tests).
- **Apps**: File Explorer (address bar, back/forward, refresh, folder tree, Details/List/Icon views, context menu,
  create/rename/delete/copy; shows the real filesystem with the permissions of the running user), Notepad (strict UTF-8,
  atomic save), Calculator, Paint (pen, eraser, shapes, fill, PNG save), Terminal (pipes, not a pty: no vim/top), Task
  Manager, Settings/Control Center, Appearance, System Information, SCREW AI.

## Taskbar and Start menu (Windows 11 inspired)

Bottom bar, fixed 48 px (the Appearance "top bar height" setting no longer affects it). Dark navy/neutral palette in
`shell_style.h`, rounded buttons, one level of subtle transparency (opaque in reduced-graphics mode), no animation.

- **Left:** Start button, then pinned and running apps as icon buttons. One button per app; several windows share it
  (click cycles through them). Indicator under the icon: dot = running, bar = active. Click a pinned app that is not
  running to launch it; right-click for window list, New window, Close, Pin/Unpin.
- **Right:** network (Wi-Fi/LAN/offline), volume, battery, notifications, clock. Indicators only appear if the hardware
  exists (`/sys`). Network flyout is **status only** (join Wi-Fi with `nmtui`/`nmcli`). Volume flyout uses `wpctl`, else
  `amixer`; with neither it says so. Clock opens a calendar flyout.
- **Start menu** (Start, Meta, or Ctrl+Esc): search (Enter opens first match, Esc closes), Pinned grid, All apps (A-Z,
  includes ScrewAppFS apps), user profile (real login name), Settings, Power (Exit desktop / Restart / Shut down, via the
  existing confirmed power path). Right-click an entry to pin/unpin on Start or the taskbar.
- Pinned lists persist in the settings file: `dock.pinned` (taskbar) and `start.pinned` (Start). Nothing stored = defaults;
  an explicitly empty list is stored as `none`.

**Quick settings** (click Wi-Fi/volume/battery tray icon): tiles for Wi-Fi, Airplane mode, Battery saver, Dark mode and
Do not disturb; Volume and Brightness sliders; a Wi-Fi networks page (scan, connect with password, disconnect).
Wi-Fi/airplane use `nmcli` (password sent on stdin, never in the command line); airplane turns off NetworkManager's radios
only (Wi-Fi and mobile broadband, not Bluetooth). Battery saver uses `powerprofilesctl`. Brightness writes
`/sys/class/backlight` and says so when the account lacks permission. Do not disturb stops pop-ups (history still records).
Anything whose tool/hardware is missing shows "Not installed" / a reason instead of fake state. Night light, screen
rotation and Bluetooth are not implemented. Tests: `test_system_controls` (fake nmcli/powerprofilesctl, fake sysfs).

**Notification center** (bell, or Meta+N): notifications grouped by source with timestamps, dismiss one, clear a group,
clear all, and the Do-not-disturb switch. History is in memory only (lost on restart) and covers notifications raised by
the SCREW desktop and its apps; it does not yet receive desktop-wide D-Bus (`org.freedesktop.Notifications`) messages.
**Clock:** 12/24-hour switch and Today button in the calendar flyout (`clock.format`); "Open calendar app" appears only if
gnome-calendar/korganizer/kalendar/evolution is installed. Time-zone settings are not implemented.
**Taskbar right-click:** Task Manager, appearance settings, Settings, Show desktop (also Meta+D; again to restore), Lock the
taskbar (`taskbar.locked`, blocks pin changes), Restart taskbar (closes flyouts, re-reads windows, tray and settings).
Middle-click an app button closes its active window. Auto-hide and position choices are not implemented yet.
Tests: `test_notification_model`, smoke (center, dismiss/clear, DND, Show desktop, lock, middle-click, clock format).

**Search** (magnifier button, Meta+S, or just type in the Start menu): results grouped into Apps, Settings, Commands,
Recent and Files; Up/Down move the selection, Enter opens, Esc closes. Apps come from the registry and ScrewAppFS;
Settings are Appearance/Applications/Control Center/System information (also found by keywords such as "wallpaper");
Commands are a fixed list (shut down, restart, exit, show desktop, dark mode, Do not disturb, Quick settings,
notifications, clipboard). **Typed text is only matched against these lists - it is never run as a command.** Files are
searched by name under your home folder, in small slices on the UI thread (depth <= 5, <= 3000 folders, 8 results, hidden
entries and symlinks skipped); Recent reads `~/.local/share/recently-used.xbel`. Files open in Notepad (text), Paint
(images) or File Explorer (folders, and the containing folder for other types). No file-content search yet.
**Clipboard history** (tray icon or Meta+V): recent copied text, search, copy again, remove, clear, on/off
(`clipboard.enabled`, `clipboard.max`). In memory only, text only, never saved to disk; password-manager copies
(`x-kde-passwordManagerHint`) and password-like tokens are skipped. On Wayland a normal app only sees clipboard changes
while it has focus, so copies made in other windows can be missed without compositor support; this is untested on a real
Wayland session.
Tests: `test_search_engine`, `test_clipboard_history`, smoke (grouped search, arrow keys, commands, file open, clipboard).

Not done: window previews, drag-and-drop pinning, auto-hide, other positions, Bluetooth/brightness/clipboard widgets,
Quick Settings, weather, notification center (the bell still opens the simple history menu).
Tests: `test_volume_control` (parsers + fake wpctl/amixer scripts) and the offscreen smoke test, which drives the real
buttons (Start toggle, search, All apps, pin/unpin, taskbar click/minimize/restore/launch, flyouts, Power dry-run).
Mouse clicks on a real display are not verified yet (see ISO test notes).

## Honest limits
- The shell runs as the current user. The Terminal warns when that is root. Wi-Fi/Bluetooth/brightness panels are read-only.
- Backdrop blur is not implemented. Desktop icon positions are not persisted yet.
- Verified on a real Wayland session: `screw-shell --smoke` passes fullscreen under headless labwc (pixman renderer, Qt wayland plugin). Not yet tried on physical hardware or with a real GPU.

## Testing
`shell_offscreen_smoke` (ctest, GUI build) opens the apps, drives Notepad/Calculator/Paint/Terminal, checks the Start menu
and taskbar. `screw-shell --smoke-ai MODEL.gguf` drives the SCREW AI window with a real GGUF.
