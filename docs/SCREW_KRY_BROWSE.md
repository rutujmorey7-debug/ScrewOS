# Kry Browse (default browser)

Kry Browse is the Falkon (KDE, GPLv3) source rebranded for SCREW OS in `browser/kry-browse/` (display names, icons, desktop/appdata only; internal identifiers such as plugin IIDs, `org.kde.falkon.desktop`, binary `falkon` are unchanged to keep it compatible; see `KRY_BROWSE_REBRAND.md`).

## Build and package
```
browser/build.sh      # apt deps, cmake/ninja Release, DESTDIR stage (needs Qt6 WebEngine + KF6)
browser/package.sh    # kry-browse_<ver>_amd64.deb (symlink kry-browse, x-www-browser alternative)
KRYBROWSE_DEB=path/to/kry-browse.deb scripts/build-iso.sh   # 'browser' stage installs it in the ISO
```
`config/rootfs/etc/xdg/mimeapps.list` makes it the default for http/https/html.

## What the 0.8 ISO ships (current)
Ubuntu 24.04 has no KDE Frameworks 6, so the Falkon 27 source in `browser/kry-browse/` cannot be built there. The ISO therefore installs Ubuntu's
own `falkon` package (24.01, Qt5 WebEngine) and presents it as **Kry Browse**: `config/rootfs/usr/local/share/applications/org.kde.falkon.desktop`
overrides the stock launcher (name, icon, actions), `kry-browse` is a command alias, and `mimeapps.list` makes it the default browser.
**Limit:** the window title, About page and menus inside the browser still say "Falkon", because those strings live in the program itself.

## Status of the source rebrand (older, honest)
Qt WebEngine and KF6 were not available in the development container, so Kry Browse has **not been compiled or run**; the .deb script was only verified with a stub binary. Without `KRYBROWSE_DEB` the ISO prints that it contains no browser. The default-browser setting is configuration only until the .deb is built.
