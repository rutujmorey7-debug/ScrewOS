#!/usr/bin/env bash
# Run this on ANY machine with internet and Docker (or on a Debian host as root).
# It downloads every .deb the SCREW OS ISO build needs from the Debian Stable mirrors into one tarball:
#   screwos-debian-bundle.tar.zst
# The build then runs offline from that bundle (see scripts/make-local-repo.sh). Nothing here is installed on your machine.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$PWD/screwos-debian-bundle.tar.zst}"
inner='set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends debootstrap ca-certificates zstd tar
pk=$(grep -hv "^#" /cfg/packages-runtime.list /cfg/packages-build.list | tr "\n" " ")
mkdir -p /bundle/archives
# Base system (what debootstrap will ask for) + everything we want, with dependencies, downloaded but not installed.
debootstrap --download-only --variant=minbase --include=systemd,systemd-sysv,udev,dbus,initramfs-tools stable /tmp/base http://deb.debian.org/debian
cp /tmp/base/var/cache/apt/archives/*.deb /bundle/archives/
apt-get install -y --download-only --no-install-recommends $pk
cp /var/cache/apt/archives/*.deb /bundle/archives/
cp /etc/os-release /bundle/debian-os-release
tar -C /bundle -cf - . | zstd -19 -T0 -o /out/$(basename "$OUT")'
if command -v docker >/dev/null; then
  docker run --rm -e OUT="$out" -v "$here/config:/cfg:ro" -v "$(dirname "$out"):/out" debian:stable bash -c "$inner"
else
  echo "Docker not found. Run this script inside a Debian stable system as root instead." >&2; exit 1
fi
sha256sum "$out" | tee "$out.sha256"
ls -lh "$out"
