# SCREW OS Settings

The Settings app (`org.screwos.settings`) is a Windows 11-style application inside the desktop shell: sidebar with the
user's name and account type, header with Back/Forward, breadcrumb and search, a Home page and categorised pages.
Code: `desktop/shell/settings/`.

## Status

Only pages that are fully working are registered; the sidebar never lists an empty page. Pages in the original
12-category plan that are **not yet built** (and therefore not shown): Display, Sound, Power & Battery, Bluetooth &
Devices, Network & Internet, Apps, Accounts, Time & Language, Gaming, Accessibility, Privacy & Security,
SCREW OS Update/Recovery, SCREW OS-specific pages, and the remaining System pages. They need real backends
(wlr-randr, wpctl, nmcli, BlueZ, UPower, apt, Polkit) and are planned for the following phases.

| Category | Page | What is real |
|---|---|---|
| System | Notifications | Do-not-disturb, pop-up duration (2-30 s), clear history (asks first) |
| System | Storage | Mounted volumes via QStorageInfo, temp/thumbnail cleanup and Empty Trash (confirmed, bounded to the user's cache dirs, symlinks never followed), large-file scan with "Show in Files" |
| System | Clipboard | History on/off, history size, clear (asks first) |
| System | About | OS, kernel, CPU, memory, uptime, host from /etc and /proc; "Unknown" when a source is missing |
| Personalization | Background, Colors, Themes, Fonts, Start, Taskbar | Wallpaper (validated image), light/dark, accent, low-graphics mode, theme presets, fonts, Start pins, taskbar clock format / tray icon visibility / lock / reset pins |

Home: profile card (from passwd/groups), "Recommended" computed from live state (a volume above 85 %, DND on,
low memory), and overview cards for the implemented pages only.

## Architecture

- `settings_style.h` - design tokens (light/dark + the desktop accent), one style sheet for the whole app.
- `settings_components.*` - SettingsToggle, SettingsDropdown, SettingsSlider, SettingsCard (hover, expandable
  advanced area), DeviceInformationCard, UsageBar, SettingsDialog (confirm/error), SettingsPage.
- `settings_catalog.*` - page registry, global search (categories, pages, single settings, keywords), NavigationHistory.
- `settings_window.*` - SettingsWindow (sidebar, header, search suggestions, shortcuts) and the Home page.
- `settings_sysinfo.*`, `settings_storage.*` - system readers and safe filesystem operations (unit tested with fake trees).
- `pages_system.cpp`, `pages_personalization.cpp` - the pages.

Shortcuts: Ctrl+F search, Alt+Left / Alt+Right back/forward, Up/Down/Enter/Esc in search results.

## Persistence

All settings go through `ThemeManager` into the user's config file (`~/.config/screw/...`), so they survive restarts and
are shared with the Appearance app, quick settings and taskbar. Keys: `notify.dnd`, `notify.timeout`, `clipboard.enabled`,
`clipboard.max`, `clock.format`, `taskbar.locked`, `taskbar.show.<item>`, `dock.pinned`, `start.pinned` plus the theme.
`ThemeManager::settingChanged(key)` lets the taskbar react immediately. Privileged/system settings are not used yet; when
added they will go through Polkit (`pkexec`), never by running the shell as root.

## Tests

- `tests/test_settings_logic.cpp` - search, navigation history, sysinfo parsing, dirSize/cleanContents safety, large-file scan.
- `screw-shell --smoke` - opens the window, visits every registered page, back/forward, search -> page, toggles persisting,
  24-hour clock reaching the taskbar, declined confirmation changing nothing.
