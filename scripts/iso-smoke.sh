#!/usr/bin/env bash
# Architecture smoke test for a finished SCREW OS ISO. Needs root (unsquashfs of device nodes, chroot).
# usage: sudo scripts/iso-smoke.sh ARCH ISO
# Checks, for ARCH=amd64|arm64: kernel+initramfs present, every installed package is ARCH or "all", ELF machine type of the
# desktop binaries, the EFI loader architecture, and (when the host runs ARCH natively) uname -m and that the desktop
# applications' shared-library dependencies all resolve inside the image.
set -Eeuo pipefail
ARCH="${1:?ARCH}"; ISO="${2:?ISO}"
case "$ARCH" in amd64) UNAME=x86_64; ELF="x86-64"; EFI=BOOTX64.EFI; MACH=8664 ;;
                arm64) UNAME=aarch64; ELF="aarch64"; EFI=BOOTAA64.EFI; MACH=aa64 ;; *) echo "bad ARCH" >&2; exit 2 ;; esac
fail=0; ok() { echo "PASS: $*"; }; bad() { echo "FAIL: $*" >&2; fail=1; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/iso"
xorriso -osirrox on -indev "$ISO" -extract /casper "$T/iso" >/dev/null 2>&1 || { echo "cannot read $ISO" >&2; exit 1; }

# 1. kernel and initramfs
KF="$(file -b "$T/iso/vmlinuz")"
case "$KF" in *gzip*) KF="$(zcat "$T/iso/vmlinuz" 2>/dev/null | file -b - || true)" ;; esac   # arm64 kernels are shipped gzip-compressed
case "$ARCH" in
  arm64) grep -qiE 'ARM64|aarch64' <<<"$KF" && ok "kernel is arm64: $KF" || bad "kernel is not arm64: $KF" ;;
  amd64) grep -qiE 'x86|bzImage' <<<"$KF" && ok "kernel is x86: $KF" || bad "kernel is not x86: $KF" ;;
esac
unmkinitramfs "$T/iso/initrd" "$T/initrd" 2>/dev/null || bad "initramfs cannot be unpacked"
init="$(find "$T/initrd" -path '*/bin/busybox' -o -path '*/usr/bin/busybox' 2>/dev/null | head -1)"
[ -n "$init" ] && file -b "$init" | grep -qi "$ELF" && ok "initramfs busybox is $ARCH" || bad "initramfs binaries are not $ARCH (${init:-no busybox found})"
find "$T/initrd" -name 'overlay.ko*' -o -name 'squashfs.ko*' | grep -q . && ok "initramfs has squashfs/overlay modules (or they are built in)" || echo "note: squashfs/overlay modules not in initramfs (may be built in)"

# 2. root filesystem
unsquashfs -q -f -d "$T/root" "$T/iso/filesystem.squashfs" >/dev/null
R="$T/root"
bad_pk="$(dpkg-query --admindir="$R/var/lib/dpkg" -W -f='${Package} ${Architecture}\n' | awk -v a="$ARCH" '$2!=a && $2!="all"')"
[ -z "$bad_pk" ] && ok "every installed package is $ARCH or all" || bad "wrong-architecture packages: $(echo "$bad_pk" | head -5 | tr '\n' ';')"
if [ -f "$R/var/lib/dpkg/arch" ]; then grep -vx "$ARCH" "$R/var/lib/dpkg/arch" | grep -q . && bad "foreign dpkg architectures enabled" || ok "no foreign dpkg architectures"; fi
for b in usr/bin/screw-shell usr/bin/labwc usr/bin/screw-media usr/sbin/screw-install-model; do
  [ -e "$R/$b" ] || { bad "missing /$b"; continue; }
  f="$(file -bL "$R/$b")"; case "$f" in *ELF*) grep -qi "$ELF" <<<"$f" && ok "/$b is $ARCH ELF" || bad "/$b is not $ARCH: $f" ;; *) ok "/$b is a script" ;; esac
done
# every screw-* ELF binary
n=0; while IFS= read -r b; do f="$(file -bL "$b")"; case "$f" in *ELF*) n=$((n+1)); grep -qi "$ELF" <<<"$f" || bad "${b#$R} is not $ARCH";; esac; done < <(find "$R/usr/bin" "$R/usr/sbin" "$R/usr/lib/screw" -type f -name 'screw*' 2>/dev/null)
ok "$n screw-* ELF binaries checked for $ARCH"

# 3. EFI loader architecture
mkdir -p "$T/efi"; xorriso -osirrox on -indev "$ISO" -extract /efi.img "$T/efi/efi.img" >/dev/null 2>&1 || bad "no /efi.img"
mcopy -n -i "$T/efi/efi.img" "::EFI/BOOT/$EFI" "$T/efi/l.efi" 2>/dev/null && ok "EFI/BOOT/$EFI present" || bad "EFI/BOOT/$EFI missing"
if [ -f "$T/efi/l.efi" ]; then off=$(od -An -tu4 -j60 -N4 "$T/efi/l.efi" | tr -d ' '); m=$(od -An -tx2 -j$((off+4)) -N2 "$T/efi/l.efi" | tr -d ' ')
  [ "$m" = "$MACH" ] && ok "$EFI PE machine 0x$m" || bad "$EFI PE machine 0x$m, want 0x$MACH"; fi

# 4. native-only checks (uname, dependency resolution)
if [ "$(dpkg --print-architecture)" = "$ARCH" ]; then
  mount -t proc proc "$R/proc"; trap 'umount "$R/proc" 2>/dev/null; rm -rf "$T"' EXIT
  [ "$(chroot "$R" uname -m)" = "$UNAME" ] && ok "uname -m in the image = $UNAME" || bad "uname -m in the image is not $UNAME"
  for b in usr/bin/screw-shell usr/bin/screw-media usr/bin/labwc; do
    [ -e "$R/$b" ] || continue
    miss="$(chroot "$R" ldd "/$b" 2>&1 | grep -E 'not found|wrong ELF' || true)"
    [ -z "$miss" ] && ok "/$b: all shared libraries resolve" || bad "/$b: $miss"
  done
  for b in $(cd "$R" && ls usr/bin/screw-* 2>/dev/null); do
    case "$(file -bL "$R/$b")" in *ELF*) miss="$(chroot "$R" ldd "/$b" 2>&1 | grep -E 'not found' || true)"; [ -z "$miss" ] || bad "/$b: $miss";; esac
  done
else
  echo "note: host is $(dpkg --print-architecture); native uname/ldd checks skipped (ELF header and package checks above still ran)"
fi
[ $fail = 0 ] && echo "SMOKE OK ($ARCH)" || echo "SMOKE FAILED ($ARCH)" >&2
exit $fail
