#!/usr/bin/env bash
# Build the SCREW OS live/installer ISO (Ubuntu 24.04 "noble" base, debootstrap pipeline).
#
#   sudo scripts/build-iso.sh                      # all stages
#   sudo STAGES="install configure prune squashfs iso verify checksum" scripts/build-iso.sh   # re-run later stages
#   scripts/build-iso.sh --check                   # validate configuration only (no root needed, builds nothing)
#   sudo scripts/build-iso.sh --clean              # remove the work tree (WORK, default build/iso-work); ISOs and build/iso-release are kept
#
# Stages: tools bootstrap packages compile install kryoffice browser configure prune squashfs iso verify checksum
# Output: build/iso/screwos-<date>-<arch>.iso (+ screwos-<arch>.iso link), .sha256, .manifest; log: build/logs/build-iso-<timestamp>.log
#
# Environment (all optional): ARCH (amd64 default | arm64) SUITE (noble) MIRROR (per ARCH) WORK OUT STAGES PFROOT
# ARCH=arm64 builds the AArch64 UEFI edition and must run on an arm64 host (no cross-building; CI uses an arm64 runner).
#   SOURCE_DATE_EPOCH (stable timestamps)  MIN_FREE_GB (10)  ALLOW_OTHER_HOST=1  SKIP_APT_CHECK=1 (--check without apt metadata)  SCREW_LLAMA_DIR  KRYOFFICE_DEB  KRYBROWSE_DEB
# The base is Ubuntu 24.04 LTS. Do not point SUITE/MIRROR at Debian: package names, casper and the kernel differ.
set -Eeuo pipefail
umask 022

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="$(head -n1 "$ROOT/VERSION" | tr -d '[:space:]')"
WORK="${WORK:-$ROOT/build/iso-work}"; OUT="${OUT:-$ROOT/build/iso}"
ARCH="${ARCH:-amd64}"
case "$ARCH" in
  amd64) DEF_MIRROR="http://archive.ubuntu.com/ubuntu" ;;
  arm64) DEF_MIRROR="http://ports.ubuntu.com/ubuntu-ports" ;;   # Ubuntu serves arm64 from the ports archive
  *) echo "ERROR: unsupported ARCH '$ARCH' (amd64 or arm64)" >&2; exit 1 ;;
esac
SUITE="${SUITE:-noble}"; MIRROR="${MIRROR:-$DEF_MIRROR}"
PFROOT="${PFROOT:-/screwos/program-files}"
MIN_FREE_GB="${MIN_FREE_GB:-10}"
R="$WORK/rootfs"
if [ -n "${SOURCE_DATE_EPOCH:-}" ]; then DATE="$(date -u -d "@$SOURCE_DATE_EPOCH" +%Y%m%d)"; else DATE="$(date -u +%Y%m%d)"; fi
ALL_STAGES="tools bootstrap packages compile install kryoffice browser configure prune squashfs iso verify checksum"
STAGES="${STAGES:-$ALL_STAGES}"
MODE=build
if [ "$ARCH" = amd64 ]; then GRUB_CFG="$ROOT/iso/grub.cfg"; else GRUB_CFG="$ROOT/iso/grub-$ARCH.cfg"; fi   # amd64 keeps its original file
LIST_ISO="$ROOT/config/packages-iso.list"; LIST_ISO_ARCH="$ROOT/config/packages-iso-$ARCH.list"; LIST_BUILD="$ROOT/config/packages-build.list"

log()  { echo "==> $*"; }
warn() { echo "WARNING: $*" >&2; }
die()  { echo "ERROR: $*" >&2; exit 1; }
has()  { [[ " $STAGES " == *" $1 "* ]]; }
pkglist() { grep -hvE '^\s*(#|$)' "$@" | tr -s '[:space:]' '\n'; }
iso_pkgs() { pkglist "$LIST_ISO" "$LIST_ISO_ARCH"; }   # common list + the ARCH-specific boot packages

usage() { sed -n '2,10p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; }
for a in "$@"; do
  case "$a" in
    --check) MODE=check ;;
    --clean) MODE=clean ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $a (see --help)" ;;
  esac
done

# ---------------------------------------------------------------- configuration validation (works without root)
validate_config() {
  local rc=0 f p
  [[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "VERSION file is not MAJOR.MINOR.PATCH: '$VERSION'" >&2; rc=1; }
  for f in "$LIST_ISO" "$LIST_ISO_ARCH" "$LIST_BUILD" "$ROOT/iso/grub.cfg" "$GRUB_CFG" "$ROOT/config/rootfs/usr/sbin/screw-install" \
           "$ROOT/config/rootfs/usr/sbin/screw-install-model" "$ROOT/config/rootfs/usr/lib/screw/tty1-login" \
           "$ROOT/config/rootfs/etc/casper.conf"; do
    [ -f "$f" ] || { echo "missing required file: ${f#$ROOT/}" >&2; rc=1; }
  done
  for f in "$LIST_ISO" "$LIST_ISO_ARCH" "$LIST_BUILD"; do
    [ -f "$f" ] || continue
    while read -r p; do
      [[ "$p" =~ ^[a-z0-9][a-z0-9+.-]+$ ]] || { echo "${f#$ROOT/}: invalid package name '$p'" >&2; rc=1; }
    done < <(pkglist "$f")
    local dup; dup="$(pkglist "$f" | sort | uniq -d | tr '\n' ' ')"
    [ -z "$dup" ] || { echo "${f#$ROOT/}: duplicate entries: $dup" >&2; rc=1; }
  done
  # The ISO must never carry the build toolchain or Debian-only live packages.
  for p in live-boot linux-image-amd64 ifupdown build-essential qt6-base-dev; do
    pkglist "$LIST_ISO" | grep -qx "$p" && { echo "packages-iso.list contains '$p' (not valid for the Ubuntu runtime image)" >&2; rc=1; }
  done
  for p in casper linux-image-generic labwc qt6-wayland pipewire network-manager polkitd; do
    iso_pkgs | grep -qx "$p" || { echo "packages-iso.list is missing required package '$p'" >&2; rc=1; }
  done
  # Architecture-specific boot packages: an edition must never carry another architecture's bootloader.
  case "$ARCH" in
    amd64) pkglist "$LIST_ISO_ARCH" | grep -qx grub-efi-amd64-bin || { echo "packages-iso-amd64.list lacks grub-efi-amd64-bin" >&2; rc=1; } ;;
    arm64) x86="$(pkglist "$LIST_ISO" "$LIST_ISO_ARCH" | grep -E 'amd64|grub-pc|i386|x86' || true)"
           [ -z "$x86" ] || { echo "arm64 edition lists x86 package(s): $(tr '\n' ' ' <<<"$x86")" >&2; rc=1; }
           pkglist "$LIST_ISO_ARCH" | grep -qx grub-efi-arm64-bin || { echo "packages-iso-arm64.list lacks grub-efi-arm64-bin" >&2; rc=1; } ;;
  esac
  [[ "$SUITE" == noble ]] || warn "SUITE=$SUITE: only Ubuntu 24.04 (noble) is supported and tested"
  [[ "$MIRROR" == *ubuntu* ]] || warn "MIRROR=$MIRROR does not look like an Ubuntu mirror"
  return $rc
}

# Check that every listed package can be installed (real or virtual/Provides, e.g. libqt6core6 -> libqt6core6t64 on noble).
# Uses an apt simulation, so it needs no root and changes nothing. On failure, names the offending entries.
validate_packages_host() {
  command -v apt-get >/dev/null || { warn "apt-get not found: package names not checked against the archive"; return 0; }
  local f p bad="" rc=0
  [ "$(dpkg --print-architecture)" = "$ARCH" ] || { warn "host is $(dpkg --print-architecture), ARCH=$ARCH: package names not simulated here (use scripts/audit-arch-packages.py $ARCH)"; return 0; }
  for f in "$LIST_ISO" "$LIST_ISO_ARCH" "$LIST_BUILD"; do
    # shellcheck disable=SC2046
    if apt-get -s -qq --no-install-recommends install $(pkglist "$f") >/dev/null 2>&1; then continue; fi
    rc=1
    while read -r p; do apt-get -s -qq --no-install-recommends install "$p" >/dev/null 2>&1 || bad+=" $p"; done < <(pkglist "$f")
    echo "${f#$ROOT/}: not installable from the configured archive:${bad:- (individually fine, but together they conflict)}" >&2
  done
  return $rc
}

# Runs in a subshell: sourcing os-release defines VERSION, NAME, ID ... and must never leak into this script's variables.
host_is_noble() ( . /etc/os-release 2>/dev/null; [ "${ID:-}" = ubuntu ] && [ "${VERSION_CODENAME:-}" = noble ] )

if [ "$MODE" = check ]; then
  log "validating configuration (SCREW OS $VERSION, $SUITE)"
  validate_config
  if [ "${SKIP_APT_CHECK:-0}" = 1 ]; then warn "SKIP_APT_CHECK=1: package names not resolved against the archive"
  elif host_is_noble; then
    validate_packages_host || die "package validation failed"
    log "every listed package is installable from the host's Ubuntu noble archive (apt simulation)"
  else warn "host is not Ubuntu 24.04: package names were not resolved against the archive"; fi
  log "configuration OK (SCREW OS $VERSION)"; exit 0
fi

[ "$(id -u)" = 0 ] || die "run as root (the build uses chroot and mounts); use --check to validate without root"

# ---------------------------------------------------------------- logging, locking, cleanup
mkdir -p "$ROOT/build/logs" "$WORK" "$OUT"
LOGFILE="${LOGFILE:-$ROOT/build/logs/build-iso-$(date -u +%Y%m%dT%H%M%SZ).log}"
exec > >(tee -a "$LOGFILE") 2>&1
log "SCREW OS $VERSION ISO build, log: $LOGFILE"

exec 9>"$WORK/.lock"
flock -n 9 || die "another build-iso.sh run is using $WORK"

CURRENT_STAGE="(setup)"
umount_tree() {
  # Unmount everything below $R, deepest first. Never touches anything outside the work tree.
  local m
  while read -r m; do umount "$m" 2>/dev/null || umount -l "$m" 2>/dev/null || warn "could not unmount $m"; done \
    < <(awk -v r="$R/" 'index($2, r) == 1 {print $2}' /proc/self/mounts | sort -r)
}
on_exit() {
  local rc=$?
  umount_tree
  if [ $rc -ne 0 ]; then
    echo "ERROR: build failed in stage '$CURRENT_STAGE' (exit $rc). Log: $LOGFILE" >&2
    echo "       Completed stages are kept; fix the problem and re-run with STAGES=\"<failed stage> ...\"." >&2
  fi
}
trap on_exit EXIT
trap 'die "interrupted"' INT TERM

if [ "$MODE" = clean ]; then
  umount_tree; rm -rf --one-file-system "$WORK"
  log "removed $WORK (finished ISOs in $OUT and the release build tree build/iso-release are untouched)"; exit 0
fi

validate_config || die "configuration is invalid (run with --check for details)"

marker()      { echo "$WORK/.done-$1"; }
stage_done()  { date -u +%FT%TZ > "$(marker "$1")"; }
need_rootfs() {
  [ ! -e "$WORK/.bootstrapping" ] || die "a previous bootstrap was interrupted: re-run the 'bootstrap' stage"
  [ -f "$R/etc/os-release" ] && [ -f "$R/var/lib/dpkg/status" ] || die "stage '$CURRENT_STAGE' needs a complete rootfs: run the 'bootstrap' and 'packages' stages first"
}
stage() { CURRENT_STAGE="$1"; log "$1"; }

sh_chroot() {
  umount_tree
  mount --bind /dev "$R/dev"; mount -t proc proc "$R/proc"; mount -t sysfs sys "$R/sys"
  cp /etc/resolv.conf "$R/etc/resolv.conf" 2>/dev/null || true
  local rc=0
  chroot "$R" /usr/bin/env DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8 bash -c "$1" || rc=$?
  umount_tree
  return $rc
}

preflight() {
  local c miss=""
  for c in chroot mount umount flock awk sha256sum tee; do command -v "$c" >/dev/null || miss+=" $c"; done
  has bootstrap && { command -v debootstrap >/dev/null || has tools || miss+=" debootstrap"; }
  has squashfs  && { command -v mksquashfs >/dev/null || has tools || miss+=" mksquashfs(squashfs-tools)"; }
  has iso       && { command -v grub-mkrescue >/dev/null || has tools || miss+=" grub-mkrescue"; }
  has compile   && { for c in cmake ninja g++; do command -v "$c" >/dev/null || has tools || miss+=" $c"; done; }
  [ -z "$miss" ] || die "missing required tools:$miss (the 'tools' stage installs them on Ubuntu 24.04)"
  if has bootstrap || has packages || has compile || has install || has configure || has prune; then
    [ "$(dpkg --print-architecture)" = "$ARCH" ] || die "ARCH=$ARCH must be built on a $ARCH host (this host is $(dpkg --print-architecture)); cross-building is not supported"
  fi
  host_is_noble || { [ "${ALLOW_OTHER_HOST:-0}" = 1 ] || die "host must be Ubuntu 24.04 (noble); set ALLOW_OTHER_HOST=1 to override at your own risk"; }
  local free; free=$(df --output=avail -BG "$WORK" | tail -1 | tr -dc '0-9')
  [ "${free:-0}" -ge "$MIN_FREE_GB" ] || die "only ${free:-0} GB free in $WORK; need at least $MIN_FREE_GB GB (MIN_FREE_GB)"
  if has bootstrap || has packages; then
    curl -fsI --max-time 20 "$MIRROR/dists/$SUITE/Release" >/dev/null 2>&1 \
      || die "cannot reach $MIRROR/dists/$SUITE/Release (network or mirror problem)"
  fi
}
CURRENT_STAGE=preflight; preflight

PKGS="$(iso_pkgs | tr '\n' ' ')"
HOST_BUILD_PKGS="$(pkglist "$LIST_BUILD" | tr '\n' ' ')"
# grub-mkrescue needs the platform images of the edition it assembles (arm64: UEFI only).
case "$ARCH" in amd64) HOST_GRUB_PKGS="grub-pc-bin grub-efi-amd64-bin" ;; arm64) HOST_GRUB_PKGS="grub-efi-arm64-bin" ;; esac
case "$ARCH" in amd64) SQ_BCJ="-Xbcj x86" ;; *) SQ_BCJ="" ;; esac

# ---------------------------------------------------------------- stages
has tools && { stage tools
  DEBIAN_FRONTEND=noninteractive apt-get update -qq
  # shellcheck disable=SC2086
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    debootstrap squashfs-tools xorriso $HOST_GRUB_PKGS grub-common mtools dosfstools curl $HOST_BUILD_PKGS
  stage_done tools; }

has bootstrap && { stage bootstrap
  rm -f "$(marker bootstrap)" "$(marker packages)"; umount_tree; rm -rf --one-file-system "$R"; mkdir -p "$WORK"
  touch "$WORK/.bootstrapping"   # removed only after debootstrap succeeds, so an interrupted run is detected
  debootstrap --variant=minbase --arch="$ARCH" --include=systemd-sysv,dbus,ca-certificates "$SUITE" "$R" "$MIRROR"
  rm -f "$WORK/.bootstrapping"; stage_done bootstrap; }

has packages && { stage packages; need_rootfs
  rm -f "$(marker packages)"
  printf 'Types: deb\nURIs: %s\nSuites: %s %s-updates %s-security\nComponents: main universe\nSigned-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg\n' \
    "$MIRROR" "$SUITE" "$SUITE" "$SUITE" > "$R/etc/apt/sources.list.d/ubuntu.sources"
  rm -f "$R/etc/apt/sources.list"; echo 'APT::Install-Recommends "false";' > "$R/etc/apt/apt.conf.d/90norecommends"
  # Validate every package name inside the target chroot before installing anything.
  sh_chroot "apt-get update -qq
    if ! apt-get -s -qq install $PKGS >/dev/null 2>/tmp/apt-sim.err; then
      bad=''; for p in $PKGS; do apt-get -s -qq install \"\$p\" >/dev/null 2>&1 || bad=\"\$bad \$p\"; done
      echo \"ERROR: packages not installable in $SUITE:\$bad\" >&2; cat /tmp/apt-sim.err >&2; exit 3
    fi
    apt-get install -y -qq $PKGS"
  stage_done packages; }

has compile && { stage compile
  cmake -S "$ROOT" -B "$ROOT/build/iso-release" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSCREW_BUILD_TESTS=OFF \
    -DCMAKE_INSTALL_PREFIX=/usr ${SCREW_LLAMA_DIR:+-DSCREW_LLAMA_DIR=$SCREW_LLAMA_DIR}
  cmake --build "$ROOT/build/iso-release"
  stage_done compile; }

has install && { stage install; need_rootfs
  [ -f "$ROOT/build/iso-release/build.ninja" ] || die "no release build found: run the 'compile' stage first"
  DESTDIR="$R" cmake --install "$ROOT/build/iso-release" --strip >/dev/null
  cp -a --remove-destination "$ROOT/config/rootfs/." "$R/"   # --remove-destination: never write through an existing symlink in the rootfs
  chmod 0755 "$R"/usr/sbin/screw-install "$R"/usr/sbin/screw-install-model "$R"/usr/lib/screw/tty1-login
  stage_done install; }

has kryoffice && { stage kryoffice; need_rootfs
  # KryOffice (kryoffice/) is a separate, long build: point KRYOFFICE_DEB at the .deb made by kryoffice/scripts/package.sh.
  if [ -n "${KRYOFFICE_DEB:-}" ] && [ -f "$KRYOFFICE_DEB" ]; then
    cp "$KRYOFFICE_DEB" "$R/tmp/kryoffice.deb"
    sh_chroot "apt-get install -y -qq /tmp/kryoffice.deb && rm -f /tmp/kryoffice.deb"
  else echo "    KRYOFFICE_DEB not set: this ISO will NOT contain KryOffice (see docs/KRYOFFICE.md)"; fi
  stage_done kryoffice; }

has browser && { stage browser; need_rootfs
  # Kry Browse (browser/kry-browse) needs Qt WebEngine: build it with browser/build.sh + browser/package.sh and pass KRYBROWSE_DEB.
  if [ -n "${KRYBROWSE_DEB:-}" ] && [ -f "$KRYBROWSE_DEB" ]; then
    cp "$KRYBROWSE_DEB" "$R/tmp/kry-browse.deb"
    sh_chroot "apt-get install -y -qq /tmp/kry-browse.deb && rm -f /tmp/kry-browse.deb"
  else echo "    KRYBROWSE_DEB not set: Kry Browse is Ubuntu's falkon package presented under the Kry Browse name (docs/SCREW_KRY_BROWSE.md)"; fi
  stage_done browser; }

has configure && { stage configure; need_rootfs
  sh_chroot "
    set -e
    systemd-sysusers
    id screw >/dev/null 2>&1 || useradd -m -s /bin/bash -G sudo,audio,video,plugdev,netdev,screw-ai screw
    passwd -d screw >/dev/null
    id screw-hello >/dev/null 2>&1 || useradd -r -m -d /var/lib/screw-hello -s /bin/bash -G video,audio,netdev -c 'SCREW OS Setup' screw-hello
    passwd -l screw-hello >/dev/null
    cp -a /etc/skel/.bash_profile /var/lib/screw-hello/ && chown screw-hello:screw-hello /var/lib/screw-hello/.bash_profile
    install -d -m 0755 $PFROOT; screw-appfs --root $PFROOT init >/dev/null 2>&1 || true
    systemctl enable screw-aid.service NetworkManager.service systemd-resolved.service
    # motd-news phones home to Canonical for a login banner SCREW OS never shows.
    systemctl disable motd-news.timer >/dev/null 2>&1 || true
    # The stock Ubuntu login banner (help.ubuntu.com, Landscape, Ubuntu Pro ads) is not SCREW OS; /etc/issue carries the identity.
    [ -d /etc/update-motd.d ] && chmod -x /etc/update-motd.d/* 2>/dev/null || true
    echo screwos > /etc/hostname
    cp -a /etc/skel/.bash_profile /home/screw/ && chown -R screw:screw /home/screw
    # Animated SCREW boot splash: the theme must be selected before the initramfs is rebuilt so it is embedded in it.
    # (Ubuntu's plymouth has no plymouth-set-default-theme; its initramfs hook follows the default.plymouth alternative.)
    update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth /usr/share/plymouth/themes/screw/screw.plymouth 200
    update-alternatives --set default.plymouth /usr/share/plymouth/themes/screw/screw.plymouth
    update-initramfs -u -k all"
  # Identity: SCREW OS on an Ubuntu 24.04 base. ID/VERSION_ID/UBUNTU_CODENAME stay Ubuntu's on purpose
  # (apt, Wine and third-party .deb tooling key off them); every key is written exactly once.
  osr="$R/etc/os-release"; [ -f "$osr" ] || die "rootfs has no /etc/os-release"
  grep -vE '^(NAME|PRETTY_NAME|VERSION|ID_LIKE|SCREW_VERSION|SCREW_BASE)=' "$osr" > "$osr.new"
  {
    echo "NAME=\"SCREW OS\""
    echo "PRETTY_NAME=\"SCREW OS $VERSION (Ubuntu 24.04 LTS)\""
    echo "VERSION=\"$VERSION (based on Ubuntu 24.04 LTS, Noble Numbat)\""
    echo "ID_LIKE=\"ubuntu debian\""
    echo "SCREW_VERSION=\"$VERSION\""
    echo "SCREW_BASE=\"Ubuntu 24.04 LTS\""
  } >> "$osr.new"
  mv "$osr.new" "$osr"
  [ "$(grep -c '^ID_LIKE=' "$osr")" = 1 ] || die "os-release has duplicate ID_LIKE lines"
  sed -i "s/^DISTRIB_DESCRIPTION=.*/DISTRIB_DESCRIPTION=\"SCREW OS $VERSION (Ubuntu 24.04 LTS)\"/" "$R/etc/lsb-release" 2>/dev/null || true
  stage_done configure; }

has prune && { stage prune; need_rootfs
  rm -rf "$R"/usr/lib/firmware/{nvidia,mellanox,mrvl,qcom,netronome,qed,dpaa2,cxgb4,bnx2x,ti-connectivity,cirrus,xe,ath12k,liquidio,mediatek/mt79*,intel/ipu,intel/vsc}
  rm -rf "$R"/usr/share/doc/* "$R"/usr/share/man/* "$R"/usr/share/info/* "$R"/var/lib/apt/lists/* "$R"/var/cache/apt/*.bin "$R"/var/cache/apt/archives/*.deb
  find "$R"/usr/share/locale -mindepth 1 -maxdepth 1 ! -name 'en*' -exec rm -rf {} +
  mkdir -p "$R/usr/share/doc/screw-os"; cp "$ROOT"/docs/*.md "$R/usr/share/doc/screw-os/"
  rm -f "$R/etc/resolv.conf"; ln -s ../run/systemd/resolve/stub-resolv.conf "$R/etc/resolv.conf"; : > "$R/etc/machine-id"
  if [ "$ARCH" = arm64 ]; then
    # Without these stamps systemd treats /usr as freshly updated on EVERY live boot and re-runs ldconfig, the journal catalogue
    # and hwdb updates (16 minutes of ldconfig alone under software emulation). Build the caches once, then record the update.
    sh_chroot "ldconfig; /usr/lib/systemd/systemd-update-done" || die "cannot create the systemd update stamps"
    [ -s "$R/etc/.updated" ] && [ -s "$R/var/.updated" ] || die "systemd update stamps missing after prune"
  fi
  stage_done prune; }

has squashfs && { stage squashfs; need_rootfs
  mkdir -p "$WORK/iso/casper" "$WORK/iso/boot/grub"
  shopt -s nullglob; k=("$R"/boot/vmlinuz-*); i=("$R"/boot/initrd.img-*); shopt -u nullglob
  [ "${#k[@]}" -ge 1 ] && [ "${#i[@]}" -ge 1 ] || die "rootfs has no kernel/initrd in /boot: run the 'packages' and 'configure' stages"
  cp "${k[-1]}" "$WORK/iso/casper/vmlinuz"; cp "${i[-1]}" "$WORK/iso/casper/initrd"
  rm -f "$WORK/iso/casper/filesystem.squashfs"
  # mksquashfs reads SOURCE_DATE_EPOCH itself and refuses it together with -mkfs-time/-all-time (this broke the CI build).
  mksquashfs "$R" "$WORK/iso/casper/filesystem.squashfs" -comp xz $SQ_BCJ -b 1M -noappend \
    -e boot/vmlinuz-* -e boot/initrd.img-* -no-progress >/dev/null
  # Integrity: the squashfs must be readable and contain what the live system needs.
  unsquashfs -s "$WORK/iso/casper/filesystem.squashfs" >/dev/null || die "filesystem.squashfs is corrupt"
  stage_done squashfs; }

ISO="$OUT/screwos-$DATE-$ARCH.iso"

has iso && { stage iso
  [ -f "$WORK/iso/casper/filesystem.squashfs" ] || die "no filesystem.squashfs: run the 'squashfs' stage first"
  mkdir -p "$OUT" "$WORK/iso/boot/grub"; cp "$GRUB_CFG" "$WORK/iso/boot/grub/grub.cfg"
  # casper-md5check.service verifies /cdrom/md5sum.txt on every live boot; without it the unit fails.
  # Lists only files we own (boot images added by grub-mkrescue are not covered, matching Ubuntu's own exclusions).
  ( cd "$WORK/iso" && rm -f md5sum.txt && find . -type f ! -name md5sum.txt -print0 | LC_ALL=C sort -z | xargs -0 md5sum > md5sum.txt ) \
    || die "cannot write md5sum.txt"
  ISO_PART="$ISO.partial"; rm -f "$ISO_PART"
  # Build to a .partial name so an interrupted run never leaves something that looks like a finished ISO.
  grub-mkrescue -o "$ISO_PART" "$WORK/iso" -- -volid SCREWOS >/dev/null 2>&1 || { rm -f "$ISO_PART"; die "grub-mkrescue failed"; }
  mv "$ISO_PART" "$ISO"; ln -sf "$(basename "$ISO")" "$OUT/screwos-$ARCH.iso"; ls -l "$ISO"
  stage_done iso; }

# PE/COFF machine type (hex, lower-case) of an EFI binary: 8664 = x86-64, aa64 = AArch64.
pe_machine() { local off; off=$(od -An -tu4 -j60 -N4 "$1" | tr -d ' '); od -An -tx2 -j$((off+4)) -N2 "$1" | tr -d ' '; }

has verify && { stage verify
  [ -f "$ISO" ] || die "no ISO to verify at $ISO (run the 'iso' stage)"
  need_x() { command -v "$1" >/dev/null || die "verification needs $1"; }; need_x xorriso; need_x unsquashfs
  listing="$(xorriso -indev "$ISO" -find / -maxdepth 3 2>/dev/null)" || die "cannot read $ISO"
  for f in /casper/vmlinuz /casper/initrd /casper/filesystem.squashfs /boot/grub/grub.cfg /md5sum.txt; do
    grep -qF "'$f'" <<<"$listing" || die "ISO is missing $f"
  done
  et="$(xorriso -indev "$ISO" -report_el_torito plain 2>/dev/null)"
  grep -qi 'UEFI' <<<"$et" || die "ISO has no UEFI boot catalog entry"
  if [ "$ARCH" = amd64 ]; then grep -qi 'BIOS' <<<"$et" || die "ISO has no BIOS boot catalog entry"
  else ! grep -qi 'BIOS' <<<"$et" || die "$ARCH ISO has an x86 BIOS boot entry (an x86 GRUB platform leaked into the build)"; fi
  # The EFI System Partition image must hold this architecture's fallback loader and no other architecture's.
  case "$ARCH" in amd64) efi_name=BOOTX64.EFI; efi_mach=8664; other_name=BOOTAA64.EFI ;; arm64) efi_name=BOOTAA64.EFI; efi_mach=aa64; other_name=BOOTX64.EFI ;; esac
  need_x mdir; need_x mcopy
  # Path of the El Torito UEFI image as recorded in the boot catalog (grub-mkrescue uses /efi.img).
  efiidx="$(awk '/boot img :/ && /UEFI/ {print $6; exit}' <<<"$et")"
  efipath="$(awk -v n="$efiidx" '/img path :/ && $6==n {print $7; exit}' <<<"$et")"
  [ -n "$efiidx" ] && [ -n "$efipath" ] || die "cannot find the UEFI image in the ISO boot catalog"
  efiimg="$(mktemp)"; xorriso -osirrox on -indev "$ISO" -extract "$efipath" "$efiimg" >/dev/null 2>&1 || { rm -f "$efiimg"; die "cannot extract $efipath from the ISO"; }
  efils="$(mdir -b -i "$efiimg" ::EFI/BOOT 2>/dev/null || true)"
  grep -qi "/$efi_name\$" <<<"$efils" || { rm -f "$efiimg"; die "EFI image has no EFI/BOOT/$efi_name"; }
  ! grep -qi "/$other_name\$" <<<"$efils" || { rm -f "$efiimg"; die "EFI image carries $other_name (wrong architecture for $ARCH)"; }
  ldr="$(mktemp)"; mcopy -n -i "$efiimg" "::EFI/BOOT/$efi_name" "$ldr" 2>/dev/null || { rm -f "$efiimg" "$ldr"; die "cannot read $efi_name from the EFI image"; }
  mach="$(pe_machine "$ldr")"; rm -f "$efiimg" "$ldr"
  [ "$mach" = "$efi_mach" ] || die "$efi_name is PE machine 0x$mach, expected 0x$efi_mach for $ARCH"
  sq="$WORK/iso/casper/filesystem.squashfs"
  files="$(unsquashfs -l "$sq")"
  for f in etc/os-release usr/bin/screw-shell usr/bin/labwc usr/bin/screw-media usr/sbin/screw-install; do
    grep -q "squashfs-root/$f\$" <<<"$files" || die "filesystem.squashfs is missing /$f"
  done
  tmp="$(mktemp -d)"; unsquashfs -q -d "$tmp/x" "$sq" etc/os-release >/dev/null
  want="$(head -n1 "$ROOT/VERSION" | tr -d '[:space:]')"; grep -qx "SCREW_VERSION=\"$want\"" "$tmp/x/etc/os-release" || { rm -rf "$tmp"; die "os-release in the image does not carry SCREW_VERSION=$VERSION"; }
  [ "$(grep -c '^ID_LIKE=' "$tmp/x/etc/os-release")" = 1 ] || { rm -rf "$tmp"; die "os-release has duplicate ID_LIKE"; }
  rm -rf "$tmp"
  echo "    ISO structure, boot catalog, $efi_name ($ARCH PE machine 0x$efi_mach), squashfs integrity and os-release verified"
  stage_done verify; }

has checksum && { stage checksum
  [ -f "$ISO" ] || die "no ISO at $ISO"
  (cd "$OUT" && sha256sum "$(basename "$ISO")" > "$(basename "$ISO").sha256" && sha256sum -c "$(basename "$ISO").sha256" \
     && sha256sum screwos-*-"$ARCH".iso > "SHA256SUMS-$ARCH" && sha256sum -c "SHA256SUMS-$ARCH")
  # Manifest: what exactly went into this image.
  {
    echo "screwos_version=$VERSION"
    echo "architecture=$ARCH"
    echo "base=Ubuntu 24.04 LTS ($SUITE) mirror=$MIRROR"
    echo "git_commit=$(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)$(git -C "$ROOT" diff --quiet 2>/dev/null || echo -dirty)"
    echo "source_date_epoch=${SOURCE_DATE_EPOCH:-unset}"
    echo "packages_iso_sha256=$(cat "$LIST_ISO" "$LIST_ISO_ARCH" | sha256sum | cut -d' ' -f1)"
    echo "iso_sha256=$(cut -d' ' -f1 "$ISO.sha256")"
    echo "--- installed packages (dpkg) ---"
    [ -d "$R/var/lib/dpkg" ] && dpkg-query --admindir="$R/var/lib/dpkg" -W -f='${Package} ${Version}\n' | sort
  } > "${ISO%.iso}.manifest"
  log "ISO: $ISO"; log "SHA256: $(cut -d' ' -f1 "$ISO.sha256")"; log "manifest: ${ISO%.iso}.manifest"
  stage_done checksum; }

CURRENT_STAGE=done
log "done"
