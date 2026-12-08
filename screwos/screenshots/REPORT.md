# SCREW OS screenshot audit – report

## How these were captured
Real SCREW OS stack, no mock-ups: the **real labwc compositor** (wlroots, software pixman renderer, X11 backend inside a virtual
Xvfb display, 1920×1080) running the **real `screw-shell`** and the real standalone binaries as Wayland clients. Windows were opened with the
shell's own `--open APP_ID` option; menus, popups and Settings pages were reached with **real mouse/keyboard events** (`xdotool`) and the
whole screen was captured with ImageMagick `import`. The files are unedited PNGs. A state is only recorded when the screen really differed
from the previous capture.

**Limits (please read):** this is a sandbox, not a physical PC or VM boot. There is no GPU, no NetworkManager, no systemd, no audio, no
Bluetooth and no battery, so those areas show their honest "unavailable" states. The user was `root`, the home folder was a throw-away
directory (`/tmp/audit-home`, seeded with a few sample files) – no real user data or system settings were touched. The compositor's
output is a window on Xvfb, so GPU compositing effects and real-hardware scaling were not exercised. Source code was not modified;
the audit scripts are in `tests/audit/` (`capture_apps.sh`, `capture_states.sh`, `env.sh`, `drive.sh`).

## Results
| Application | Launched | Screenshot | Visual Status |
|---|---|---|---|
| Desktop (wallpaper + taskbar) | Yes | desktop/desktop-normal.png | Pass |
| File Manager (in shell) | Yes | file-manager/file-manager-home.png | Pass |
| Settings | Yes | settings/settings-home.png | Fail |
| Task Manager | Yes | task-manager/taskmanager-window.png | Pass |
| Terminal | Yes | system-apps/terminal-window.png | Pass |
| SCREW AI Assistant (in shell) | Yes | system-apps/ai-window.png | Pass |
| Notepad | Yes | other-apps/notepad-window.png | Pass |
| Calculator | Yes | other-apps/calculator-window.png | Pass |
| Paint | Yes | other-apps/paint-window.png | Pass |
| Appearance | Yes | system-apps/appearance-window.png | Fail |
| Applications (installer / app list) | Yes | system-apps/applications-window.png | Pass |
| System Information | Yes | system-apps/sysinfo-window.png | Pass |
| Control Center (standalone) | Yes | system-apps/control-center.png | Fail |
| File Explorer (standalone binary) | Yes | file-manager/file-manager-standalone.png | Pass |
| SCREW OS HELLO (first-boot setup) | Yes | system-apps/screw-hello-setup.png | Pass |
| Start Menu | Yes | taskbar/taskbar-start-menu.png | Pass |
| Search | Yes | taskbar/taskbar-search.png | Pass |
| Quick Settings | Yes | taskbar/taskbar-quick-settings.png | Pass |
| Notification Center | Yes | taskbar/taskbar-notification-center.png | Pass |
| Calendar | Yes | taskbar/taskbar-calendar.png | Pass |
| Clipboard history | Yes | taskbar/taskbar-clipboard.png | Pass |

Notes per row:

- **Desktop (wallpaper + taskbar)** – Plain solid-blue wallpaper; taskbar renders correctly
- **File Manager (in shell)** – Default window is small; only the Name column fits
- **Settings** – Search box clipped at right edge, breadcrumb overlaps it, page headings/values clipped at default size
- **Task Manager** – Only a Processes list exists (last column clipped at default size)
- **Terminal** – Pipe-based shell; shows a warning because the session runs as root (sandbox)
- **SCREW AI Assistant (in shell)** – No model installed in the audit profile, so the chat is empty
- **Appearance** – 'Reset appearance to defaults' button is cut off at the bottom edge; spin-box arrows are tiny
- **Applications (installer / app list)** – Empty list: no .screwapp packages in the audit profile
- **Control Center (standalone)** – Does not use the SCREW OS design system: dark theme, tiny text, compositor-default title bar; text says 'Settings pages arrive in Phase 7'
- **SCREW OS HELLO (first-boot setup)** – Captured with --force; locale list shows only the notice because only C.UTF-8 exists in this sandbox
- **Search** – Same panel as the Start Menu (search box at the top) – not a separate surface
- **Quick Settings** – Wi-Fi/Airplane/Volume entries show honest 'unavailable' states: no NetworkManager/audio in this sandbox
- **Notification Center** – Empty ('No new notifications')
- **Clipboard history** – Empty

## Additional states captured
- Settings pages: Home, Display, Personalization (Background), Network (Wi-Fi), Accounts (Your info), About, Date & time, Installed apps, Storage.
- File Manager: home, folder listing (Documents), selected file with the Properties pane, right-click menu.
- Taskbar: normal desktop, Start Menu, Search, Quick Settings, Notification Center, Calendar, Clipboard.

## Totals
- Applications and surfaces discovered: **22** (11 in-shell apps, 4 standalone executables, 6 shell surfaces, plus the `screw-ai` command-line tool).
- Launched and captured: **21** (every row of the table above). The 22nd, `screw-ai`, is a CLI with no window.
- Screenshots captured: **32** PNG files (1920×1080 each) in `screwos/screenshots/`.

## Failed / not launchable
- `screw-ai` standalone: command-line tool (`status | ask`), no window to capture.
- Not installed in SCREW OS at all (nothing to launch): **Browser, KryOffice** (source/patches only, never built – `kryoffice/BUILD_STATUS.md`), Image Viewer, Media Player, Software Store, Archive Manager, Bluetooth Manager (only a Settings page exists), Network Manager GUI (only the Settings Wi-Fi page), Calendar app (only the taskbar flyout), Text Editor other than Notepad, System Monitor other than Task Manager. Their folders `browser/` and `kryoffice/` are therefore empty. No screenshots of them were faked.

## Missing features seen in the running system
- Task Manager has only a process list: no Performance, Startup Apps or Services tabs (Startup apps exist under Settings → Apps).
- File Manager has no separate Properties dialog (properties appear in the side pane) and its context menu has no "Properties" entry.
- No browser, media/image viewer, archive manager or store; KryOffice not built.
- Start and Search are one panel.

## Visual inconsistencies
1. **Default window size** is about 640×440 and windows stack at the top-left of a 1920×1080 screen; Settings, Task Manager and Explorer clip content at that size (Settings search box, breadcrumb/search overlap, Date & time heading, Task Manager last column, Explorer columns).
2. **Control Center** (standalone) is a different design: dark, small type, default compositor title bar.
3. **Appearance** page: clipped reset button, tiny spin-box arrows.
4. **Dark taskbar flyouts vs light app windows** – two themes at once with the default settings.
5. **Storage** page bars render as dashed lines rather than filled bars (looks like a rendering/style issue).
6. Plain solid-blue default wallpaper.
Consistent and fine: caption buttons (46 px), 1 px border, rounded corners and soft shadow on every in-shell window, title-bar height, Fluent-style controls in Settings/Explorer/AI/HELLO.

## Recommended improvements
1. Open windows at a sensible size for the screen (e.g. 70% of the work area, centred/cascaded) and set minimum sizes so content cannot clip.
2. Restyle Control Center with the shared Fluent design system, or fold it into Settings.
3. Fix the Settings header row (search box width, breadcrumb elision) and the Appearance page bottom padding.
4. Add Performance/Startup/Services to Task Manager, or hide the claim of them.
5. Decide between one dark or one light default for flyouts and windows.
6. Re-capture on real hardware or a VM once the ISO boots, to cover GPU effects, scaling, Wi-Fi, volume and battery states.
