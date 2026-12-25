# SCREW Browser

Native web browser for SCREW OS: C++17, Qt 6 Widgets and the system **Qt WebEngine** (Chromium). No Electron, no bundled Chromium.
Executable `screw-browser`, desktop entry `org.screwos.browser`. It replaces the earlier "Kry Browse" (rebranded Falkon).

## Features
- Tabs (drag to reorder, middle-click to close, Ctrl+Shift+T reopens), rounded address bar with suggestions from bookmarks and history, lock / "not secure" indicator, bookmark star
- Back / forward / reload-stop / home, find in page, zoom, full screen (F11 and page-requested), context menus (open in new tab, view source, ...)
- Private windows: separate off-the-record profile; nothing is written to history, cookies or cache
- Downloads: saved to `~/Downloads`, names sanitised and made unique, never opened automatically; scripts and packages are never opened from the browser
- Certificate errors: a warning dialog, "Back to safety" is the default; non-overridable errors cannot be bypassed
- Light / dark / follow-system theme (browser UI and kry:// pages), reduce-motion option
- Search: DuckDuckGo (default), Google, Bing or a custom URL template with `%s`. The address bar tells apart `kry://` pages, website addresses and search text.
- Single instance: opening a link from another app opens a tab in the running browser

## kry:// pages
`kry://home` (clock, search, bookmarks, frequently visited, wallpaper), `kry://history` (grouped Today/Yesterday/dates, search, delete one or all),
`kry://news` (cards from RSS/Atom feeds, categories Technology, Science, Business, World, Gaming, search, refresh),
`kry://bookmarks`, `kry://downloads`, `kry://settings`, `kry://about`.

News feeds are **not hard-coded news**: they are fetched live from the feeds in `~/.config/screw-browser/news-feeds.json`
(edit them in `kry://settings`). A feed that is offline or invalid is listed as a warning and the others still load.
Default feeds are BBC, Ars Technica, NASA, Al Jazeera, Rock Paper Shotgun and Eurogamer.

## Security notes
- `kry://` is a registered secure scheme served from resources inside the binary. Pages run with a strict CSP (own scripts only, no inline script, no remote connections).
- The page API (`/api/...`) answers only requests started by a `kry://` page on the same host; changes need POST. Websites cannot reach it (not CORS-enabled, different initiator) and cannot navigate the user to `kry://` pages by link.
- Nothing from a page is ever passed to a shell. The one command the settings page can start is `xdg-settings set default-web-browser org.screwos.browser.desktop`, with fixed arguments.
- Camera, microphone, location and notification requests are denied. Chromium's sandbox and security features are left on. (Running as root needs `QTWEBENGINE_CHROMIUM_FLAGS=--no-sandbox`; don't browse as root.)

## Build and install
```sh
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-webengine-dev qt6-svg-dev libqt6sql6-sqlite
browser/screw-browser/scripts/install.sh --user --default     # or: sudo .../install.sh
```
In the SCREW OS tree it is built by the normal release build (`cmake -S . -B build`, target `screw-browser`) and installed into the ISO by `scripts/build-iso.sh`.

## Tests
`ctest` in the build directory (needs no display: they use `QT_QPA_PLATFORM=offscreen`):
`test_urlutil` (address classification), `test_storage` (SQLite history/bookmarks/settings), `test_newsfeed` (RSS/Atom parsing, config, parallel fetch with failures),
`test_downloads_util`, `test_kry_pages` (real Chromium loading every kry:// page, API security, CSP, theme, news, real downloads) and
`test_window` (tabs, shortcuts, bookmarks, history, private mode, find, theme through the real window).

## Limits
Session restore (reopening last session's tabs) and extensions are not implemented. Websites are not force-darkened in dark mode.
