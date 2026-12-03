#!/usr/bin/env bash
# scripts/qemu-click.sh X Y  - left-click at pixel X,Y (guest 1280x800) using the PS/2 mouse (relative moves from the top-left corner)
set -e; MON="${SCREW_QEMU_MON:-/tmp/screw-qemu.mon}"
{ echo "mouse_set 2"
  for i in $(seq 1 12); do echo "mouse_move -200 -200"; sleep 0.1; done
  x=$1; y=$2
  while [ $x -gt 0 ] || [ $y -gt 0 ]; do dx=$(( x>100 ? 100 : x )); dy=$(( y>100 ? 100 : y )); echo "mouse_move $dx $dy"; sleep 0.1; x=$((x-dx)); y=$((y-dy)); done
  sleep 0.5; echo "mouse_button 1"; sleep 0.2; echo "mouse_button 0"; sleep 0.3; } | socat - "UNIX-CONNECT:$MON" >/dev/null
