#!/usr/bin/env bash
# Build KryOffice from the real ONLYOFFICE sources using upstream's build_tools plus the branding overlay in ../branding.
# Needs a build machine: Ubuntu 24.04 amd64, >= 4 cores, 8 GB RAM + 4 GB swap, ~100 GB disk, several hours (upstream's figures).
# NOT RUN in the SCREW OS dev sandbox (2 cores / 7 GB / 23 GB free). See kryoffice/BUILD_STATUS.md.
#   kryoffice/scripts/build.sh [workdir]      # default workdir: kryoffice/work
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${1:-$HERE/work}"
TAG="${KRYOFFICE_UPSTREAM_TAG:-v9.4.0}"          # upstream release the fork is based on
BT_TAG="${KRYOFFICE_BUILD_TOOLS_TAG:-v9.4.0.131}" # a build_tools tag of that release
mkdir -p "$WORK"; cd "$WORK"
[ -d build_tools ] || git clone --branch "$BT_TAG" --depth 1 https://github.com/ONLYOFFICE/build_tools.git
rm -rf kryoffice-branding && cp -a "$HERE/branding" kryoffice-branding
# Pre-clone the two repositories we patch at the pinned tag and apply our patches (idempotent).
cd "$WORK"
for r in desktop-apps web-apps; do
  [ -d "$r" ] || git clone --branch "$TAG" --depth 1 "https://github.com/ONLYOFFICE/$r.git" "$r"
done
apply() { # repo patch
  if git -C "$1" apply --check "$2" 2>/dev/null; then git -C "$1" apply "$2"; echo "applied $(basename "$2")"
  elif git -C "$1" apply --check -R "$2" 2>/dev/null; then echo "already applied: $(basename "$2")"
  else echo "error: $(basename "$2") does not apply to $1 - rebase the patch on the new upstream tag" >&2; exit 1; fi
}
apply desktop-apps "$HERE/patches/0001-desktop-apps-kryoffice-branding.patch"
apply web-apps "$HERE/patches/0002-web-apps-kryoffice-titles-and-loading-animations.patch"
cd build_tools
# --update 1 clones every component repo (core, sdkjs, web-apps, desktop-apps, ...) at the same tag.
python3 ./configure.py --module desktop --update 1 --update-light 1 --branch "tags/$TAG" \
  --branding kryoffice-branding --branding-name kryoffice --platform native
python3 ./make.py
echo "Build finished. Output: $WORK/build_tools/out/ (see scripts/package.sh)"
