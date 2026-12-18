#!/usr/bin/env bash
# Boot the ISO (or an installed disk) in QEMU with a VGA display and a monitor socket for screenshots/keystrokes.
#   scripts/qemu-boot.sh [-u] [-d DISK.qcow2] [-n] ISO     -u = UEFI (OVMF), -n = boot the disk only (no ISO)
# Env: SCREW_QEMU_MEM (MB, 2048), SCREW_QEMU_CPU (TCG cpu model, qemu64; "max" makes Qt crash in TCG AVX2 emulation)
# Monitor: socat - UNIX-CONNECT:/tmp/screw-qemu.mon   (screendump FILE.ppm, sendkey ...)
set -euo pipefail
UEFI=0; DISK=""; NOISO=0; MON="${SCREW_QEMU_MON:-/tmp/screw-qemu.mon}"
while getopts "ud:n" o; do case $o in u) UEFI=1;; d) DISK="$OPTARG";; n) NOISO=1;; esac; done; shift $((OPTIND-1))
ISO="${1:-}"
ARGS=(-m "${SCREW_QEMU_MEM:-2048}" -smp 2 -display none -vga std -serial file:/tmp/screw-serial.log -monitor "unix:$MON,server,nowait"
      -nic user,model=virtio-net-pci -device virtio-rng-pci -device qemu-xhci -device usb-kbd -device usb-tablet
      -audiodev none,id=snd0 -device intel-hda -device hda-duplex,audiodev=snd0)   # null audio backend: a sound card exists, nothing is played on the host
[ -r /dev/kvm ] && ARGS+=(-enable-kvm -cpu host) || ARGS+=(-cpu "${SCREW_QEMU_CPU:-qemu64}")
if [ "$UEFI" = 1 ]; then
  cp /usr/share/OVMF/OVMF_VARS_4M.fd /tmp/screw-vars.fd
  ARGS+=(-drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd -drive if=pflash,format=raw,file=/tmp/screw-vars.fd)
fi
[ -n "$DISK" ] && ARGS+=(-drive file="$DISK",if=virtio,format=qcow2)
[ "$NOISO" = 0 ] && ARGS+=(-cdrom "$ISO" -boot d)
exec qemu-system-x86_64 "${ARGS[@]}"
