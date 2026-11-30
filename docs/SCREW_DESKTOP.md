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

## Honest limits
- The shell runs as the current user. The Terminal warns when that is root. Wi-Fi/Bluetooth/brightness panels are read-only.
- Backdrop blur is not implemented. Desktop icon positions are not persisted yet.
- Verified on a real Wayland session: `screw-shell --smoke` passes fullscreen under headless labwc (pixman renderer, Qt wayland plugin). Not yet tried on physical hardware or with a real GPU.

## Testing
`shell_offscreen_smoke` (ctest, GUI build) opens the apps, drives Notepad/Calculator/Paint/Terminal, checks the Start menu
and taskbar. `screw-shell --smoke-ai MODEL.gguf` drives the SCREW AI window with a real GGUF.
