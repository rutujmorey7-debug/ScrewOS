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
# Ubuntu APT Play Store backend: the root service, its D-Bus/polkit/systemd files and runtime libraries must ship.
for f in org.screwos.PackageManager.conf org.screwos.PackageManager.service screw-pkgd.service org.screwos.packagemanager.policy; do [ -s "$ROOT/pkgd/data/$f" ] || { echo "FAIL: pkgd/data/$f missing"; fail=1; }; done
grep -q '^Exec=/usr/libexec/screw-pkgd$' "$ROOT/pkgd/data/org.screwos.PackageManager.service" || { echo "FAIL: D-Bus activation must start /usr/libexec/screw-pkgd"; fail=1; }
grep -q '^User=root' "$ROOT/pkgd/data/org.screwos.PackageManager.service" || { echo "FAIL: activation file must name User=root"; fail=1; }
grep -q 'allow_active>auth_admin_keep' "$ROOT/pkgd/data/org.screwos.packagemanager.policy" && ! grep -q '<allow_any>yes\|<allow_inactive>yes\|<allow_active>yes' "$ROOT/pkgd/data/org.screwos.packagemanager.policy" || { echo "FAIL: polkit action must require administrator authentication"; fail=1; }
for p in libqt6dbus6 libapt-pkg6.0t64 appstream polkitd; do grep -qx "$p" "$ROOT/config/packages-iso.list" || { echo "FAIL: $p missing from packages-iso.list"; fail=1; }; done
grep -qx libapt-pkg-dev "$ROOT/config/packages-build.list" || { echo "FAIL: libapt-pkg-dev missing from packages-build.list"; fail=1; }
if grep -rIl -e 'allow-unauthenticated' -e 'AllowUnauthenticated=true' -e 'force-yes' "$ROOT/pkgd" "$ROOT/store/app" 2>/dev/null | grep -v '/tests/' | grep .; then echo "FAIL: signature checks must never be disabled"; fail=1; fi
# --- multi-architecture: amd64 stays the default; the arm64 edition never carries x86 boot packages
for a in amd64 arm64; do [ -f "$ROOT/config/packages-iso-$a.list" ] || { echo "FAIL: config/packages-iso-$a.list missing"; fail=1; }; done
grep -qx grub-efi-amd64-bin "$ROOT/config/packages-iso-amd64.list" && grep -qx grub-pc-bin "$ROOT/config/packages-iso-amd64.list" || { echo "FAIL: amd64 boot packages missing"; fail=1; }
grep -qx grub-efi-arm64-bin "$ROOT/config/packages-iso-arm64.list" || { echo "FAIL: grub-efi-arm64-bin missing from the arm64 list"; fail=1; }
if cat "$ROOT/config/packages-iso.list" "$ROOT/config/packages-iso-arm64.list" | grep -E 'amd64|grub-pc|i386|x86' | grep .; then echo "FAIL: x86 package in the arm64 edition"; fail=1; fi
if grep -E 'amd64|grub-pc|x86' "$ROOT/config/packages-iso.list" | grep .; then echo "FAIL: arch-specific package in the common list"; fail=1; fi
grep -q 'ARCH="${ARCH:-amd64}"' "$ROOT/scripts/build-iso.sh" || { echo "FAIL: amd64 is not the default ARCH"; fail=1; }
[ -f "$ROOT/iso/grub-arm64.cfg" ] && grep -q ttyAMA0 "$ROOT/iso/grub-arm64.cfg" || { echo "FAIL: iso/grub-arm64.cfg (serial console for VMs) missing"; fail=1; }
ARCH=arm64 SKIP_APT_CHECK=1 bash "$ROOT/scripts/build-iso.sh" --check >/dev/null 2>&1 || { echo "FAIL: ARCH=arm64 build-iso.sh --check"; fail=1; }
ARCH=riscv64 bash "$ROOT/scripts/build-iso.sh" --check >/dev/null 2>&1 && { echo "FAIL: unsupported ARCH accepted"; fail=1; }
# arm64 images run under software emulation: every boot entry must carry the systemd timeout options, and the stamps stop ldconfig re-running
n=$(grep -c '^  linux ' "$ROOT/iso/grub-arm64.cfg"); t=$(grep '^  linux ' "$ROOT/iso/grub-arm64.cfg" | grep -c 'systemd.default_timeout_start_sec=900')
[ "$n" = "$t" ] || { echo "FAIL: not every arm64 boot entry sets systemd.default_timeout_start_sec"; fail=1; }
grep -q 'systemd-update-done' "$ROOT/scripts/build-iso.sh" || { echo "FAIL: arm64 update stamps missing from build-iso.sh"; fail=1; }
[ $fail = 0 ] && echo PASS; exit $fail
