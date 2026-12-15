#!/usr/bin/env bash
# Build the SCREW OS live/installer ISO.  Run as root on Ubuntu 24.04 (noble) with network access to archive.ubuntu.com.
#   scripts/build-iso.sh                 # all stages
#   STAGES="squashfs iso checksum" scripts/build-iso.sh
# Stages: tools bootstrap packages compile install kryoffice browser configure prune squashfs iso checksum
# Output: build/iso/screwos-<date>-amd64.iso + .sha256.  The base is Ubuntu 24.04 because Debian mirrors were not
# reachable where this was developed; the pipeline is debootstrap-based and takes SUITE/MIRROR from the environment.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/build/iso-work}"; OUT="$ROOT/build/iso"
SUITE="${SUITE:-noble}"; MIRROR="${MIRROR:-http://archive.ubuntu.com/ubuntu}"
PFROOT="${PFROOT:-/screwos/program-files}"
R="$WORK/rootfs"; DATE="${SOURCE_DATE_EPOCH:+$(date -u -d @"$SOURCE_DATE_EPOCH" +%Y%m%d)}"; DATE="${DATE:-$(date -u +%Y%m%d)}"
STAGES="${STAGES:-tools bootstrap packages compile install kryoffice browser configure prune squashfs iso checksum}"
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
has() { [[ " $STAGES " == *" $1 "* ]]; }
log() { echo "==> $*"; }
sh_chroot() {
  mount --bind /dev "$R/dev"; mount -t proc proc "$R/proc"; mount -t sysfs sys "$R/sys"
  cp /etc/resolv.conf "$R/etc/resolv.conf" 2>/dev/null || true
  local rc=0; chroot "$R" /usr/bin/env DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8 bash -c "$1" || rc=$?
  umount "$R/dev" "$R/proc" "$R/sys"; return $rc
}
PKGS="$(grep -hv '^#' "$ROOT/config/packages-iso.list" | tr '\n' ' ')"

has tools && { log tools; DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends debootstrap squashfs-tools xorriso grub-pc-bin grub-efi-amd64-bin grub-common mtools dosfstools cmake ninja-build g++ pkg-config qt6-base-dev qt6-wayland-dev libqt6svg6-dev libpolkit-gobject-1-dev libsystemd-dev qt6-multimedia-dev libtag1-dev; }
has bootstrap && { log bootstrap; rm -rf "$R"; mkdir -p "$WORK"; debootstrap --variant=minbase --arch=amd64 --include=systemd-sysv,dbus,ca-certificates "$SUITE" "$R" "$MIRROR"; }
has packages && { log packages
  printf 'Types: deb\nURIs: %s\nSuites: %s %s-updates %s-security\nComponents: main universe\nSigned-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg\n' "$MIRROR" "$SUITE" "$SUITE" "$SUITE" > "$R/etc/apt/sources.list.d/ubuntu.sources"
  rm -f "$R/etc/apt/sources.list"; echo 'APT::Install-Recommends "false";' > "$R/etc/apt/apt.conf.d/90norecommends"
  sh_chroot "apt-get update -qq && apt-get install -y -qq $PKGS"; }
has compile && { log compile; cmake -S "$ROOT" -B "$ROOT/build/iso-release" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSCREW_BUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX=/usr ${SCREW_LLAMA_DIR:+-DSCREW_LLAMA_DIR=$SCREW_LLAMA_DIR}; cmake --build "$ROOT/build/iso-release"; }
has install && { log install; DESTDIR="$R" cmake --install "$ROOT/build/iso-release" --strip >/dev/null
  cp -a "$ROOT/config/rootfs/." "$R/"; chmod 0755 "$R"/usr/sbin/screw-install "$R"/usr/sbin/screw-install-model "$R"/usr/lib/screw/tty1-login; }
has kryoffice && { log kryoffice
  # KryOffice (kryoffice/) is a separate, long build: point KRYOFFICE_DEB at the .deb made by kryoffice/scripts/package.sh.
  if [ -n "${KRYOFFICE_DEB:-}" ] && [ -f "$KRYOFFICE_DEB" ]; then
    cp "$KRYOFFICE_DEB" "$R/tmp/kryoffice.deb"
    sh_chroot "apt-get install -y -qq /tmp/kryoffice.deb && rm -f /tmp/kryoffice.deb"
  else echo "    KRYOFFICE_DEB not set: this ISO will NOT contain KryOffice (see docs/KRYOFFICE.md)"; fi; }
has browser && { log browser
  # Kry Browse (browser/kry-browse) needs Qt WebEngine: build it with browser/build.sh + browser/package.sh and pass KRYBROWSE_DEB.
  if [ -n "${KRYBROWSE_DEB:-}" ] && [ -f "$KRYBROWSE_DEB" ]; then
    cp "$KRYBROWSE_DEB" "$R/tmp/kry-browse.deb"
    sh_chroot "apt-get install -y -qq /tmp/kry-browse.deb && rm -f /tmp/kry-browse.deb"
  else echo "    KRYBROWSE_DEB not set: this ISO will NOT contain Kry Browse (see docs/SCREW_KRY_BROWSE.md)"; fi; }
has configure && { log configure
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
    echo screwos > /etc/hostname
    sed -i 's/^PRETTY_NAME=.*/PRETTY_NAME=\"SCREW OS 0.7 (live)\"/;s/^NAME=.*/NAME=\"SCREW OS\"/' /etc/os-release
    echo 'ID_LIKE=\"ubuntu debian\"' >> /etc/os-release
    cp -a /etc/skel/.bash_profile /home/screw/ && chown -R screw:screw /home/screw
    update-initramfs -u -k all"; }
has prune && { log prune
  rm -rf "$R"/usr/lib/firmware/{nvidia,mellanox,mrvl,qcom,netronome,qed,dpaa2,cxgb4,bnx2x,ti-connectivity,cirrus,xe,ath12k,liquidio,mediatek/mt79*,intel/ipu,intel/vsc}
  rm -rf "$R"/usr/share/doc/* "$R"/usr/share/man/* "$R"/usr/share/info/* "$R"/var/lib/apt/lists/* "$R"/var/cache/apt/*.bin "$R"/var/cache/apt/archives/*.deb
  find "$R"/usr/share/locale -mindepth 1 -maxdepth 1 ! -name 'en*' -exec rm -rf {} +
  mkdir -p "$R/usr/share/doc/screw-os"; cp "$ROOT"/docs/*.md "$R/usr/share/doc/screw-os/"
  rm -f "$R/etc/resolv.conf"; ln -s ../run/systemd/resolve/stub-resolv.conf "$R/etc/resolv.conf"; : > "$R/etc/machine-id"; }
has squashfs && { log squashfs; mkdir -p "$WORK/iso/casper" "$WORK/iso/boot/grub"
  cp "$R"/boot/vmlinuz-* "$WORK/iso/casper/vmlinuz"; cp "$R"/boot/initrd.img-* "$WORK/iso/casper/initrd"
  rm -f "$WORK/iso/casper/filesystem.squashfs"
  mksquashfs "$R" "$WORK/iso/casper/filesystem.squashfs" -comp xz -Xbcj x86 -b 1M -noappend -e boot/vmlinuz-* -e boot/initrd.img-* -no-progress >/dev/null; }
has iso && { log iso; mkdir -p "$OUT"; cp "$ROOT/iso/grub.cfg" "$WORK/iso/boot/grub/grub.cfg"
  ISO="$OUT/screwos-$DATE-amd64.iso"; rm -f "$ISO"
  grub-mkrescue -o "$ISO" "$WORK/iso" -- -volid SCREWOS >/dev/null 2>&1; ls -l "$ISO"; }
has checksum && { log checksum; (cd "$OUT" && sha256sum screwos-*.iso > SHA256SUMS && sha256sum -c SHA256SUMS); }
log done
