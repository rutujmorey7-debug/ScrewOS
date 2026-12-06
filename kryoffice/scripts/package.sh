#!/usr/bin/env bash
# Wrap a built KryOffice tree into kryoffice_<version>_amd64.deb for SCREW OS.
#   kryoffice/scripts/package.sh <built-desktopeditors-dir> <version> [out-dir]
# The tree must contain the DesktopEditors binary. Nothing here refers to the developer's machine.
set -euo pipefail
SRC="${1:?built tree (contains DesktopEditors)}"; VER="${2:?version}"; OUT="${3:-$PWD}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"; REPO="$(cd "$HERE/.." && pwd)"
[ -x "$SRC/DesktopEditors" ] || { echo "error: $SRC/DesktopEditors not found - build first" >&2; exit 1; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
install -d "$T/opt" "$T/usr/bin" "$T/usr/share/applications" "$T/etc/xdg" "$T/DEBIAN" \
  "$T/usr/share/doc/kryoffice/patches" "$T/usr/share/icons/hicolor/scalable/apps"
cp -a "$SRC" "$T/opt/kryoffice"
install -m0755 "$HERE/data/kryoffice" "$T/usr/bin/kryoffice"
install -m0644 "$HERE"/data/*.desktop "$T/usr/share/applications/"
install -m0644 "$HERE/data/mimeapps.list" "$T/etc/xdg/mimeapps.list"
for s in 16 32 48 64 128 256; do install -Dm0644 "$HERE/data/icons/kryoffice-$s.png" "$T/usr/share/icons/hicolor/${s}x${s}/apps/kryoffice.png"; done
install -m0644 "$HERE/data/icons/kryoffice.svg" "$T/usr/share/icons/hicolor/scalable/apps/kryoffice.svg"
install -m0644 "$HERE/branding/ABOUT_NOTICE.txt" "$HERE/MODIFICATIONS.md" "$T/usr/share/doc/kryoffice/"
cp "$HERE/UPSTREAM_LICENSE" "$T/usr/share/doc/kryoffice/LICENSE"
[ -d "$HERE/patches" ] && cp -a "$HERE/patches/." "$T/usr/share/doc/kryoffice/patches/" || true
SIZE=$(du -sk "$T/opt" "$T/usr" | awk '{s+=$1} END{print s}')
cat > "$T/DEBIAN/control" <<CTL
Package: kryoffice
Version: $VER
Architecture: amd64
Maintainer: KRYVONIX <noreply@kryvonix.invalid>
Installed-Size: $SIZE
Section: editors
Priority: optional
Depends: libc6, libstdc++6, libgtk-3-0t64, libxcb1, libgl1, fonts-dejavu-core, shared-mime-info, desktop-file-utils
Replaces: onlyoffice-desktopeditors
Conflicts: onlyoffice-desktopeditors
Description: KryOffice - office suite for SCREW OS
 Modified version of ONLYOFFICE Desktop Editors (Ascensio System SIA, AGPLv3):
 documents, spreadsheets, presentations and PDF.
CTL
printf '#!/bin/sh\nset -e\nupdate-desktop-database -q /usr/share/applications 2>/dev/null || true\ngtk-update-icon-cache -q -t /usr/share/icons/hicolor 2>/dev/null || true\n' > "$T/DEBIAN/postinst"
cp "$T/DEBIAN/postinst" "$T/DEBIAN/postrm"; chmod 0755 "$T/DEBIAN/postinst" "$T/DEBIAN/postrm"
dpkg-deb --root-owner-group -Zxz -b "$T" "$OUT/kryoffice_${VER}_amd64.deb"
