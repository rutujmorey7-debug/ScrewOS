#!/usr/bin/env bash
# Regression (found booting the 0.8 ISO): File Explorer opens files with xdg-open, which was missing from the image, so media
# could not be opened from the file manager. This checks (1) xdg-utils is in the ISO package list and (2) with the shipped
# desktop entry + mimeapps.list, the real xdg-open hands a video and an audio file to screw-media.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
grep -qx 'xdg-utils' "$ROOT/config/packages-iso.list" || { echo "FAIL: xdg-utils missing from config/packages-iso.list"; exit 1; }
command -v xdg-open >/dev/null || { echo "SKIP: xdg-open not installed on this host"; exit 0; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/share/applications" "$T/home/.config"
printf '#!/bin/sh\nfor a in "$@"; do echo "$a"; done >> "%s/launched.txt"\n' "$T" > "$T/bin/screw-media"; chmod +x "$T/bin/screw-media"
cp "$ROOT/config/rootfs/usr/share/applications/screw-media.desktop" "$T/share/applications/"
cp "$ROOT/config/rootfs/etc/xdg/mimeapps.list" "$T/home/.config/mimeapps.list"   # the system defaults, as the first user would see them
cp "$ROOT/tests/data/silence.wav" "$T/a.wav" 2>/dev/null || printf 'RIFF$\0\0\0WAVEfmt \20\0\0\0\1\0\1\0\100\37\0\0\200>\0\0\2\0\20\0data\0\0\0\0' > "$T/a.wav"
printf '\0\0\0\30ftypmp42\0\0\0\0mp42isom' > "$T/v.mp4"
export HOME="$T/home" XDG_CONFIG_HOME="$T/home/.config" XDG_DATA_HOME="$T/share" XDG_DATA_DIRS="$T/share:/usr/share" PATH="$T/bin:$PATH" DE=generic BROWSER=false WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland
for f in a.wav v.mp4; do
  rm -f "$T/launched.txt"; xdg-open "$T/$f" >/dev/null 2>&1; sleep 1
  grep -q "$T/$f" "$T/launched.txt" 2>/dev/null || { echo "FAIL: xdg-open did not start screw-media for $f"; xdg-mime query filetype "$T/$f"; xdg-mime query default "$(xdg-mime query filetype "$T/$f")"; exit 1; }
done
echo "PASS: xdg-open hands audio and video files to screw-media"
