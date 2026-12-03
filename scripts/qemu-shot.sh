#!/usr/bin/env bash
# scripts/qemu-shot.sh OUT.png  - screenshot of the running QEMU guest
set -e; MON="${SCREW_QEMU_MON:-/tmp/screw-qemu.mon}"
echo "screendump /tmp/screw-shot.ppm" | socat - "UNIX-CONNECT:$MON" >/dev/null; sleep 1
python3 -c "from PIL import Image; Image.open('/tmp/screw-shot.ppm').save('$1')" 2>/dev/null || convert /tmp/screw-shot.ppm "$1"
