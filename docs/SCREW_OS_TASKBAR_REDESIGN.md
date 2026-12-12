# Windows 10 taskbar + Windows 11 Start menu redesign

Modified in place (desktop/shell); no second panel was created.

## Implemented and tested
- **Screw-head logo**: `assets/logo/screw-head.svg` (ring, bevel ring, cross slot, `currentColor`) and the same geometry painted by `screw_logo.cpp` (no SVG runtime dependency). White on dark, dark on light. Hover glow (140 ms), press shrink, one quarter turn on click (320 ms, never continuous); animations follow the motion settings. Rootfs icon copy in `usr/share/icons/hicolor/scalable/apps/screw-os.svg`.
- **Layout (left to right)**: Start, search box (button when the screen is under 1000 px or by setting), Task View, apps; right: keyboard layout (from /etc/default/keyboard), Bluetooth (only if an adapter exists), network, volume, battery, clipboard, clock, notifications, show-desktop strip.
- **Taskbar settings** (Settings > Personalization > Taskbar, persisted): theme auto/dark/light, position bottom/top, alignment left/center, search box/button, height 36-64, icon size 16-32, transparency, auto-hide, visibility of search, Task View, tray, notifications, desktop strip, clock format, lock taskbar, pinned apps. Right-click menu: Taskbar settings, Task Manager, Search, Task View, Show desktop, Lock, Auto-hide, Position, Restart taskbar.
- **Auto-hide**: slides away, returns at the screen edge; windows use the full screen while hidden.
- **Light/dark chrome** for taskbar, Start, flyouts, notification centre, Task View.
- **Task View** (button or Meta+Tab): live window thumbnails, switch, close, move to desktop; virtual desktops: create, rename (double-click, saved), switch, close (windows move, none lost).
- **Start menu**: centered, new placeholder text, Recommended section (recent apps + recent files, can be turned off), power row: Log out, Suspend, Lock, Restart, Shut down.
- Tests: `test_logo` (3), `screw-shell --smoke` block (Task View, desktops, theme, height, position, alignment, search style, hiding items, auto-hide), full ctest 61/61.

## Limits (not done / not verified)
- Taskbar on the left or right edge: not implemented (top/bottom only).
- Multiple monitors: the shell is one full-screen Qt window; no per-monitor taskbar. Not tested.
- Virtual desktops are the shell's own; windows of separate Wayland processes are not moved by them.
- Lock needs swaylock, gtklock or waylock, which the ISO does not ship; the button is disabled with a tooltip. Suspend, Log out, Restart, Shut down were not executed in the sandbox (they would end it).
- Recently *installed* apps in Recommended, background-app (tray) indicators and a live keyboard-layout switcher: not implemented.
- Not run in QEMU, on hardware, or after an ISO rebuild (Phase 6 is deferred). Reboot persistence rests on the settings file; the save/load path is exercised, a reboot was not.
- Taskbar shadow not drawn.
