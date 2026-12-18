#!/usr/bin/env bash
# scripts/qemu-click.sh X Y [double]  - left-click at pixel X,Y of the guest screen (1280x800 assumed) via the USB tablet (absolute pointer; HMP takes console pixels)
set -e; MON="${SCREW_QEMU_MON:-/tmp/screw-qemu.mon}"; W="${SCREW_QEMU_W:-1280}"; H="${SCREW_QEMU_H:-800}"
idx=$(echo "info mice" | socat - "UNIX-CONNECT:$MON" | tr -d '\r' | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' | sed -n 's/.*Mouse #\([0-9]*\): QEMU HID Tablet.*/\1/p' | tail -1)
[ -n "$idx" ] || { echo "no USB tablet in this QEMU instance" >&2; exit 1; }
ax=$1; ay=$2   # HMP mouse_move scales console pixels to the tablet range itself
{ echo "mouse_set $idx"; echo "mouse_move $ax $ay"; sleep 0.4
  for n in $(seq 1 "$([ "${3:-}" = double ] && echo 2 || echo 1)"); do echo "mouse_button 1"; sleep 0.1; echo "mouse_button 0"; sleep 0.15; done
  sleep 0.3; } | socat - "UNIX-CONNECT:$MON" >/dev/null
