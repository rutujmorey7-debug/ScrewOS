#!/bin/sh
# Build and install SCREW Browser.
#   scripts/install.sh              install to /usr/local (needs root: run with sudo)
#   scripts/install.sh --user       install to ~/.local (no root)
#   scripts/install.sh --default    also make it the default web browser for the current user
# Needs: cmake, a C++17 compiler, ninja or make, qt6-base-dev, qt6-webengine-dev, qt6-svg-dev (Ubuntu 24.04 package names).
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
PREFIX=/usr/local; DEFAULT=0
for a in "$@"; do
  case "$a" in
    --user) PREFIX="$HOME/.local" ;;
    --default) DEFAULT=1 ;;
    -h|--help) sed -n '2,7p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done
GEN=""; command -v ninja >/dev/null 2>&1 && GEN="-G Ninja"
B="$(mktemp -d)"; trap 'rm -rf "$B"' EXIT
# shellcheck disable=SC2086
cmake -S "$HERE" -B "$B" $GEN -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DSCREW_BUILD_TESTS=OFF -DSCREWB_STANDALONE_INSTALL=ON
cmake --build "$B" --parallel
cmake --install "$B"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$PREFIX/share/applications" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$PREFIX/share/icons/hicolor" 2>/dev/null || true
if [ "$DEFAULT" = 1 ]; then
  xdg-settings set default-web-browser org.screwos.browser.desktop && echo "SCREW Browser is now your default browser."
fi
echo "Installed to $PREFIX. Start it from the menu or run: screw-browser"
