# ISO test results (2026-12-03, QEMU 8.2.2, TCG without KVM, 2 vCPU, 2 GB RAM, VGA std, virtio net/disk)
Method: boot through scripts/qemu-boot.sh, drive with the QEMU monitor (sendkey/screendump), read screenshots. Manual, not
automated; each row was observed.

| Test | Result |
|---|---|
| ISO generation, `sha256sum -c` | PASS (742,942,720 bytes) |
| Live boot, BIOS (SeaBIOS/GRUB) | PASS (casper, systemd, login prompt "SCREW OS screwos tty2") |
| Live boot, UEFI (OVMF) | PASS (`/sys/firmware/efi` present) |
| Desktop starts automatically (labwc + screw-shell) | PASS (after fixing `labwc -S`, unsupported in 0.7.1) |
| Keyboard | PASS (login, Ctrl+Esc opens Start, menu navigation) |
| Application launching | PASS: SCREW AI window opened from Start menu |
| Mouse | NOT VERIFIED: kernel received events from PS/2 and USB tablet, desktop clicks did not register in tests |
| Networking | PASS after fix (NetworkManager wired profile): DHCP 10.0.2.15, ping gateway, taskbar shows LAN |
| AI daemon | PASS: `screw-aid` active, `screw-ai status`: running, no model loaded |
| `/screwos/program-files` | PASS: exists, root 0700 |
| Install to blank 8 GB virtual disk (UEFI session) | PASS (screw-install finished) |
| Reboot installed disk, UEFI | PASS on third attempt: first two attempts dropped to `grub>` (fixed: ESP stub configs); final run boots unattended to login and desktop |
| Reboot installed disk, BIOS | PASS (login prompt) |
| Installed system: desktop, NM, screw-aid, real update-initramfs | PASS (live-system initramfs diversion found and removed by installer) |
| Safe-graphics / Recovery shell menu entries | NOT TESTED |
| Model download (`screw-install-model`) | NOT TESTED (no access to Hugging Face) |
| Audio, USB storage, Wi-Fi, real hardware | NOT TESTED |
