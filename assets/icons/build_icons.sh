#!/bin/bash
# Renders assets/icons/svg/*.svg to PNGs at 16/32/48/64/128/256 into assets/icons/png/<size>/screw-<name>.png (transparent, sRGB).
set -e
cd "$(dirname "$0")"
python3 gen_svg.py
rm -rf png; for s in 16 32 48 64 128 256; do mkdir -p png/$s; for f in svg/*.svg; do n=$(basename "$f" .svg); rsvg-convert -w $s -h $s "$f" -o png/$s/screw-$n.png; done; done
if command -v optipng >/dev/null; then optipng -quiet -o3 png/*/*.png; fi
# Qt resource file (aliases :/screw-icons/<size>/<name>.png, name without the screw- prefix)
{ echo '<RCC><qresource prefix="/screw-icons">'; for s in 16 32 48 64 128 256; do for f in png/$s/screw-*.png; do n=$(basename "$f" .png); echo "  <file alias=\"$s/${n#screw-}.png\">$f</file>"; done; done; echo '</qresource></RCC>'; } > appicons.qrc
