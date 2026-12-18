#!/usr/bin/env bash
# Build Kry Browse (rebranded KDE Falkon, GPL-3.0-or-later) from browser/kry-browse and stage it for packaging.
#   browser/build.sh [build-dir]      -> <build-dir>/stage/ (DESTDIR install tree, prefix /usr)
# Needs Qt 6.4+ WebEngine and KDE Frameworks 6 development packages (see docs/SCREW_KRY_BROWSE.md).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; B="${1:-$HERE/../build/kry-browse}"
sudo apt-get install -y --no-install-recommends cmake ninja-build g++ extra-cmake-modules qt6-base-dev qt6-webengine-dev qt6-declarative-dev \
  qt6-l10n-tools libkf6coreaddons-dev libkf6crash-dev libkf6wallet-dev libkf6i18n-dev libkf6purpose-dev libxcb1-dev libxcb-util-dev libssl-dev 2>/dev/null || true
cmake -S "$HERE/kry-browse" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF -DNO_X11=ON -DENABLE_PYTHON_PLUGINS=OFF
cmake --build "$B" -j"$(nproc)"
DESTDIR="$B/stage" cmake --install "$B" --strip
echo "staged: $B/stage"
