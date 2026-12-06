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
cd build_tools
# --update 1 clones every component repo (core, sdkjs, web-apps, desktop-apps, ...) at the same tag.
python3 ./configure.py --module desktop --update 1 --branch "tags/$TAG" \
  --branding kryoffice-branding --branding-name kryoffice --platform native
python3 ./make.py
echo "Build finished. Output: $WORK/build_tools/out/ (see scripts/package.sh)"
