#!/usr/bin/env bash
# Regression: build-iso.sh must write md5sum.txt (casper-md5check), verify it, and silence the stock Ubuntu MOTD.
S="$(cd "$(dirname "$0")/../.." && pwd)/scripts/build-iso.sh"; fail=0
grep -q 'md5sum.txt' "$S" && grep -q "/md5sum.txt; do" "$S" || { echo "FAIL: md5sum.txt not generated/verified"; fail=1; }
grep -q 'chmod -x /etc/update-motd.d' "$S" || { echo "FAIL: stock MOTD not disabled"; fail=1; }
ROOT="$(dirname "$(dirname "$(dirname "$S")")")"; [ -d "$ROOT/config" ] || ROOT="$(cd "$(dirname "$S")/.." && pwd)"
T="$ROOT/config/rootfs/usr/share/plymouth/themes/screw"
for f in screw.plymouth screw.script background.png mark.png wordmark.png bar-bg.png bar-fill.png; do [ -s "$T/$f" ] || { echo "FAIL: boot splash file $f missing"; fail=1; }; done
grep -q '^ModuleName=script' "$T/screw.plymouth" || { echo "FAIL: splash theme module"; fail=1; }
grep -q 'update-alternatives --set default.plymouth /usr/share/plymouth/themes/screw/screw.plymouth' "$S" || { echo "FAIL: build does not select the screw splash theme (default.plymouth alternative) before update-initramfs"; fail=1; }
grep -q "^Theme=screw" "$ROOT/config/rootfs/etc/plymouth/plymouthd.conf" || { echo "FAIL: plymouthd.conf must select Theme=screw"; fail=1; }
grep -qx plymouth "$ROOT/config/packages-iso.list" || { echo "FAIL: plymouth not in packages-iso.list"; fail=1; }
[ "$(grep -c 'quiet splash' "$ROOT/iso/grub.cfg")" -ge 2 ] || { echo "FAIL: live boot entries lack 'splash'"; fail=1; }
# SCREW Browser (browser/screw-browser): Qt 6 WebEngine runtime in the image, launcher, default-browser mapping, compat command.
for pk in libqt6webenginewidgets6 libqt6webenginecore6-bin libqt6sql6-sqlite libqt6svg6; do grep -qx "$pk" "$ROOT/config/packages-iso.list" || { echo "FAIL: $pk missing from packages-iso.list (SCREW Browser runtime)"; fail=1; }; done
grep -qx qt6-webengine-dev "$ROOT/config/packages-build.list" || { echo "FAIL: qt6-webengine-dev missing from packages-build.list"; fail=1; }
grep -qxE 'falkon|qtwayland5' "$ROOT/config/packages-iso.list" && { echo "FAIL: Falkon is still in packages-iso.list"; fail=1; }
D="$ROOT/browser/screw-browser/data/org.screwos.browser.desktop"
grep -q '^Name=SCREW Browser$' "$D" && grep -q '^Exec=screw-browser %U$' "$D" && grep -q '^X-Screw-StartMenu=true$' "$D" || { echo "FAIL: SCREW Browser launcher wrong"; fail=1; }
grep -q 'x-scheme-handler/https=org.screwos.browser.desktop' "$ROOT/config/rootfs/etc/xdg/mimeapps.list" || { echo "FAIL: SCREW Browser is not the default browser in mimeapps.list"; fail=1; }
[ ! -e "$ROOT/config/rootfs/usr/local/share/applications/org.kde.falkon.desktop" ] || { echo "FAIL: stale Falkon launcher override"; fail=1; }
grep -q 'exec screw-browser' "$ROOT/config/rootfs/usr/local/bin/kry-browse" && [ -x "$ROOT/config/rootfs/usr/local/bin/kry-browse" ] || { echo "FAIL: kry-browse compat command"; fail=1; }
grep -q 'add_subdirectory(browser/screw-browser)' "$ROOT/CMakeLists.txt" || { echo "FAIL: browser is not part of the release build"; fail=1; }
rm -rf "$wt"
grep -q 'bg.SetImage(bg_full)' "$T/screw.script" || { echo "FAIL: splash must repaint its full-screen background"; fail=1; }
grep -q 'cp -a --remove-destination "$ROOT/config/rootfs/."' "$S" || { echo "FAIL: overlay copy must not write through existing symlinks"; fail=1; }
# Every wallpaper offered in Settings must ship in the image.
for f in $(grep -oE 'backgrounds/screw/screw-[a-z]+\.jpg' "$ROOT/desktop/shell/settings/pages_personalization.cpp" | sort -u); do
  [ -s "$ROOT/config/rootfs/usr/share/$f" ] || { echo "FAIL: wallpaper $f offered in Settings but not shipped"; fail=1; }
done
# mksquashfs aborts if SOURCE_DATE_EPOCH is combined with explicit timestamp options.
grep -vE '^[[:space:]]*#' "$S" | grep -E -- '(-all-time|-mkfs-time)' >/dev/null && { echo "FAIL: mksquashfs timestamp options conflict with SOURCE_DATE_EPOCH"; fail=1; }
if command -v mksquashfs >/dev/null; then
  d="$(mktemp -d)"; echo x > "$d/f"
  SOURCE_DATE_EPOCH=1700000000 mksquashfs "$d" "$d.sq" -comp xz -noappend -quiet >/dev/null 2>&1 || { echo "FAIL: mksquashfs rejects SOURCE_DATE_EPOCH alone"; fail=1; }
  rm -rf "$d" "$d.sq"
fi
[ $fail = 0 ] && echo PASS; exit $fail
