# SCREW OS keyboard shortcuts

All desktop shortcuts are declared in one place, `ShortcutManager` (`desktop/shell/shortcut_manager.{h,cpp}`).
`declareDefaultShortcuts()` lists every action with its default keys; `ShellWindow::installShortcuts()` binds each action to its
handler. The manager creates the application-wide `QShortcut`s, so the keys work in every app that runs inside the shell.

## Defaults (Win = the Meta/Super key)

| Keys | Action |
|---|---|
| Win, Ctrl+Esc | Start menu |
| Win+S, Win+Q | Search |
| Win+R | Run (programs, folders, documents, built-in app names; history kept) |
| Win+E / Win+I | File Explorer / Settings |
| Win+L | Lock (needs swaylock, gtklock or waylock; otherwise a notice says so) |
| Win+X | Quick link menu above the Start button |
| Ctrl+Shift+Esc | Task Manager |
| Ctrl+Alt+T | Terminal |
| Win+N, Win+A | Notification center |
| Win+V | Clipboard history |
| Win+P / Win+U / Win+Pause | Display / Accessibility / About settings pages |
| Win+D | Show desktop (again = bring windows back) |
| Win+M / Win+Shift+M | Minimize all / restore |
| Alt+Tab, Alt+Shift+Tab | App Switcher (hold Alt, Tab moves, release Alt switches, Esc cancels) |
| Win+Tab | Task View |
| Alt+F4 / F11 | Close window / full screen |
| Win+Left/Right/Up/Down | Snap, quarter-snap, maximize, restore, minimize (Windows 11 behaviour) |
| Win+Ctrl+D / Win+Ctrl+F4 | New desktop / close desktop |
| Win+Ctrl+Left/Right (also Ctrl+Alt+Left/Right) | Previous / next desktop |
| Win+Ctrl+Shift+Left/Right | Move window to previous / next desktop |
| Win+1 … Win+9 | Start or switch to the n-th taskbar app |
| Ctrl+Alt+Esc | Emergency stop for the AI |

## Settings > System > Keyboard shortcuts
Searchable by title, category or key ("snap", "win+e"). Click a key, press the new combination. A key owned by another action
asks before being reassigned. Per row: Reset (default) and Remove; one button resets everything. Keys are stored as
`shortcuts.<id>` in the settings file. A combination must use Ctrl, Alt or Win (function keys may stand alone); Ctrl+C/V/X/Z/Y/A,
bare modifiers, bare letters, F1 and F2 are refused so typing and editing keep working.

## Compositor
The shell is one full-screen Wayland client, so labwc must not grab the same keys. `config/rootfs/etc/xdg/labwc/rc.xml`
removes labwc's built-in keybindings (otherwise Alt+Tab shows labwc's own switcher, Alt+F4 would close the shell and Win+Arrows are
swallowed). labwc re-adds its defaults if no keybind exists, so one inert binding (W-F24) is declared.

## Limits (honest)
* Shortcuts cover apps inside the shell. Separate Wayland programs (a web browser, Wine apps) receive their own keys; Win+key
  combinations pressed while one has focus still reach the shell only if the compositor forwards them, which was not tested.
* Win+L needs a locker; none is installed here. Win+P opens Display settings (no projector mode). No keyboard layout switch (Win+Space).
* Only single key combinations (no two-step chords).
* The 'Win' key on its own opens Start only through the same path as before (key release behaviour unchanged).
* Tested: unit tests, offscreen smoke, and real key presses via xdotool into labwc (X11 backend, pixman). Not tested on hardware,
  in QEMU, or from a rebuilt ISO.
