# SCREW OS Settings

The Settings app (`org.screwos.settings`) is a Windows 11-style application inside the desktop shell: sidebar with the
user's name and account type, header with Back/Forward, breadcrumb and search, a Home page and categorised pages.
Code: `desktop/shell/settings/`.

## Status

Only pages that are fully working are registered; the sidebar never lists an empty page. Pages in the original
12-category plan that are **not yet built** (and therefore not shown): Power & Battery,
Devices, Network & Internet, Accounts, Time & Language, Gaming, Accessibility, Privacy & Security,
SCREW OS Update/Recovery, SCREW OS-specific pages, and the remaining System pages. They need real backends
(wlr-randr, wpctl, nmcli, BlueZ, UPower, apt, Polkit) and are planned for the following phases.

| Category | Page | What is real |
|---|---|---|
| System | Display | Monitors from `wlr-randr`: resolution, refresh rate (when the compositor reports it), scale, orientation, on/off, arrangement of several monitors. Each change asks "Keep these display settings?" and reverts after 15 s or on No |
| System | Sound | Output/input devices, volume, mute, default-device switching and live device list from `wpctl`; test sound; interface-sound switch with per-event preview |
| Bluetooth & Devices | Bluetooth & devices | Power, scan, pair (pair + trust + connect), connect/disconnect, remove (confirmed) through `bluetoothctl`; clear states for missing tool, stopped bluetoothd and no adapter |
| Network & Internet | Wi-Fi | Radio on/off, scan, connect (password asked only for new secured networks and sent over stdin), disconnect, saved networks with Forget (confirmed) |
| Network & Internet | Ethernet, Advanced network settings | Adapter status, MAC, IPv4/IPv6, gateway, DNS, MTU from `nmcli device show` |
| Network & Internet | VPN | Connect/disconnect NetworkManager VPN and WireGuard profiles (creating profiles is not supported yet) |
| Network & Internet | Airplane mode | Turns off NetworkManager radios (Wi-Fi, mobile broadband); Bluetooth has its own switch |
| System | Notifications | Do-not-disturb, pop-up duration (2-30 s), clear history (asks first) |
| System | Storage | Mounted volumes via QStorageInfo, temp/thumbnail cleanup and Empty Trash (confirmed, bounded to the user's cache dirs, symlinks never followed), large-file scan with "Show in Files" |
| System | Clipboard | History on/off, history size, clear (asks first) |
| System | About | OS, kernel, CPU, memory, uptime, host from /etc and /proc; "Unknown" when a source is missing |
| Accounts | Your info | Name, user name, account type (sudo/admin/wheel group), uid, home, computer name, groups. No password/picture change (shown as an honest note) |
| Accounts | Other users | Read-only list of other login accounts (uid 1000-59999, real shell) from passwd/group; no add/remove |
| Time & Language | Date & time | Live clock, clock format (local setting `clock.format`), time zone and automatic time through `timedatectl` (changes via `pkexec`, values validated against `timedatectl list-timezones`). Without systemd the zone/NTP controls are replaced by the real error |
| Time & Language | Language & region | System language from the UTF-8 locales that are generated (`locale -a`), set with `pkexec localectl set-locale`, applies at next sign-in; keyboard layout is shown, not changed |
| Apps | Installed apps | freedesktop `.desktop` apps plus SCREW OS apps (not removable). Package uninstall: `dpkg -S` finds the owner, `apt-get -s remove` simulates, protected/system packages and removals pulling in more than 8 others are refused, extra removals are listed in the confirmation, then `pkexec apt-get remove -y`. User launchers in `~/.local/share/applications` can be removed (confirmed) |
| Apps | Default apps | Web browser, email, text, image, PDF, music, video; written to `~/.config/mimeapps.list` (other content preserved, atomic save); only mime types the chosen app declares are set |
| Apps | Startup apps | freedesktop autostart: system entries are switched off through a user override (system files untouched), user entries can be added/removed; master switch `startup.run`. labwc ignores XDG autostart, so screw-shell runs the entries itself 2.5 s after start |
| Personalization | Background, Colors, Themes, Fonts, Start, Taskbar | Wallpaper (validated image), light/dark, accent, low-graphics mode, theme presets, fonts, Start pins, taskbar clock format / tray icon visibility / lock / reset pins |

Home: profile card (from passwd/groups), "Recommended" computed from live state (a volume above 85 %, DND on,
low memory), and overview cards for the implemented pages only.

### Display and Sound details

- Tools: `wlr-randr` (parsed from its text output, which works on 0.3 and newer) and `wpctl status/set-volume/set-mute/set-default`.
  Both run asynchronously with timeouts (`tool_runner`). Anything that cannot be read gives an explicit "not available" card with
  the reason (tool missing, compositor/PipeWire unreachable, no devices) - no values are invented.
- Display changes affect the running session only and are not restored after a restart yet. Wayland/labwc has no primary-display
  concept, so none is offered. Audio profiles are not offered (wpctl cannot set them).
- Interface sounds (`sound_player`) play bundled Ogg files with `pw-play`, `paplay` or `ffplay`. They are used for slider volume
  changes and unmute in quick settings and in Sound, notifications (not under Do not disturb), and device connect/remove while the
  Sound page is open. Setting: `sound.ui.enabled`. The Test button ignores that setting.
- Sounds: `desktop/shell/sounds/` (7 files, ~67 KB) from Ubuntu's `sound-theme-freedesktop` (CC-BY-SA-3.0 / CC-BY-3.0);
  attribution in `sounds/LICENSES.md`, upstream copyright file alongside. Installed to `share/screw/sounds`.
  Freesound/Mixkit/Pixabay were not reachable from the build environment, so they are not used.
- ISO package lists gained `wlr-randr` and `pipewire-bin` (provides `pw-play`).

### Network and Bluetooth details

- `network_control` / `bluetooth_control` wrap `nmcli` and `bluetoothctl` asynchronously. Only profile UUIDs, known adapter names and
  validated MAC addresses reach the command line (no option injection); failures show the tool's own message.
- Not built yet (no honest backend): Proxy (no system-wide setting that apps honour), Dial-up, Mobile Hotspot, Data Usage, Printers,
  Mouse, Keyboard, Touchpad, USB, Cameras, VPN profile creation.
- Verified against a real NetworkManager in a container (no Wi-Fi hardware, `eth0` unmanaged): real device/profile/detail output
  parses, WireGuard activation failure ("Operation not supported") is shown, profile delete by UUID works. BlueZ could not start
  there (no Bluetooth adapter/mgmt socket), so the page showed its honest "service not running" state; real pairing is untested.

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
`clipboard.max`, `clock.format`, `startup.run`, `taskbar.locked`, `taskbar.show.<item>`, `dock.pinned`, `start.pinned` plus the theme.
`ThemeManager::settingChanged(key)` lets the taskbar react immediately. Privileged/system settings are not used yet; when
added they will go through Polkit (`pkexec`), never by running the shell as root.

## Tests

- `tests/test_settings_logic.cpp` - search, navigation history, sysinfo parsing, dirSize/cleanContents safety, large-file scan.
- `tests/test_display_sound.cpp` - wlr-randr/wpctl parsing, command construction, validation (refused requests never run the tool),
  failures (tool missing, unreachable, bad output, non-zero exit, timeout), sound assets/licence entries/sizes, player behaviour.
- Smoke also drives the Display and Sound pages with fake tools: controls send exact commands, declined confirmation reverts,
  mute/unmute/test sounds play, interface sounds off silences events, device removal is noticed, not-available states.
- `tests/test_network_bluetooth.cpp` - nmcli/bluetoothctl parsing (real formats), exact commands, injection refusals, missing tool,
  dead service, hung bluetoothctl, failures reported on stdout.
- Smoke drives Wi-Fi/Ethernet/VPN/Airplane/Advanced/Bluetooth pages with fake tools (password over stdin only, cancelled prompts,
  declined confirmations, unmanaged adapter not connectable, no-adapter and not-available states).
- `screw-shell --smoke` - opens the window, visits every registered page, back/forward, search -> page, toggles persisting,
  24-hour clock reaching the taskbar, declined confirmation changing nothing.

### Apps details and limitations

- Optional Features, Archive Apps, App Execution Aliases, Offline Maps, Advanced App Settings and Lock Screen/Device Usage are not built.
- ISO: `pkexec` and `lxqt-policykit` are in the package lists and `.bash_profile` starts `lxqt-policykit-agent` before screw-shell.
  **Untested**: no real session could be booted here, so the authentication dialog for uninstalling was not seen. The uninstall flow
  was tested with fake dpkg/apt-get/pkexec only; real `dpkg -S` and `apt-get -s remove` output was parsed correctly for a normal and a protected package.

### Accounts / Time & Language limitations

- Verified with fake timedatectl/localectl/locale/pkexec (unit + smoke tests) and, for the unavailable state, against this sandbox that has no systemd (real error shown). **Not verified on a real systemd system**: the pkexec authentication dialogs and real time zone/locale changes.
- Not built: manual date/time, region formats, typing/keyboard layout switching, add/remove users, password and picture change, sign-in options, family, email accounts.
