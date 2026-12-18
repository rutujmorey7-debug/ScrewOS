#!/usr/bin/env bash
# Wrap a staged Kry Browse tree (browser/build.sh) into kry-browse_<version>_amd64.deb.
#   browser/package.sh <stage-dir> <version> [out-dir]
set -euo pipefail
SRC="${1:?stage dir}"; VER="${2:?version}"; OUT="${3:-$PWD}"
HERE="$(cd "$(dirname "$0")" && pwd)"
[ -x "$SRC/usr/bin/falkon" ] || { echo "error: $SRC/usr/bin/falkon not found - run browser/build.sh first" >&2; exit 1; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
cp -a "$SRC/." "$T/"; install -d "$T/DEBIAN" "$T/usr/share/doc/kry-browse"
# "kry-browse" command name (the upstream binary keeps its internal name so plugin and data paths keep working)
ln -sf falkon "$T/usr/bin/kry-browse"
cp "$HERE/kry-browse/COPYING" "$T/usr/share/doc/kry-browse/LICENSE"; cp "$HERE/kry-browse/KRY_BROWSE_REBRAND.md" "$T/usr/share/doc/kry-browse/"
SIZE=$(du -sk "$T/usr" | cut -f1)
cat > "$T/DEBIAN/control" <<CTL
Package: kry-browse
Version: $VER
Architecture: amd64
Maintainer: KRYVONIX <noreply@kryvonix.invalid>
Installed-Size: $SIZE
Section: web
Priority: optional
Depends: libc6, libstdc++6, libqt6webenginewidgets6, libqt6widgets6, libkf6wallet6, libkf6i18n6, libkf6coreaddons6, libkf6crash6, shared-mime-info, desktop-file-utils
Provides: www-browser, x-www-browser, gnome-www-browser
Conflicts: falkon
Replaces: falkon
Description: Kry Browse - web browser for SCREW OS
 Rebranded KDE Falkon (GPL-3.0-or-later) built on QtWebEngine.
CTL
printf '#!/bin/sh\nset -e\nupdate-desktop-database -q /usr/share/applications 2>/dev/null || true\ngtk-update-icon-cache -q -t /usr/share/icons/hicolor 2>/dev/null || true\n[ "$1" = configure ] && update-alternatives --install /usr/bin/x-www-browser x-www-browser /usr/bin/kry-browse 200 2>/dev/null || true\n' > "$T/DEBIAN/postinst"
printf '#!/bin/sh\nset -e\n[ "$1" = remove ] && update-alternatives --remove x-www-browser /usr/bin/kry-browse 2>/dev/null || true\nupdate-desktop-database -q /usr/share/applications 2>/dev/null || true\n' > "$T/DEBIAN/postrm"
chmod 0755 "$T/DEBIAN/postinst" "$T/DEBIAN/postrm"
dpkg-deb --root-owner-group -Zxz -b "$T" "$OUT/kry-browse_${VER}_amd64.deb"
