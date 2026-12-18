# SCREW OS bootable ISO (Phase 7)

`scripts/build-iso.sh` builds a live + installer ISO. Everything in "Verified" below was executed in this repository's
sandbox (QEMU 8.2, **no KVM**, TCG emulation); nothing was run on real hardware.

## Base: Ubuntu 24.04 LTS (noble)
SCREW OS 0.8 is built from **Ubuntu 24.04 LTS** packages (kernel 6.8, systemd 255, Qt 6.4, labwc 0.7.1, PipeWire,
NetworkManager, Polkit) with APT + dpkg as the system package manager, Wayland (labwc) and the custom Qt 6 `screw-shell`.
The pipeline is `debootstrap`-based; only `SUITE=noble` with an Ubuntu mirror is supported and tested (the script warns
otherwise). Repositories in the image: `noble`, `noble-updates`, `noble-security`, components `main universe`
(`/etc/apt/sources.list.d/ubuntu.sources`). `/etc/os-release` keeps `ID=ubuntu`, `VERSION_ID=24.04`, `UBUNTU_CODENAME=noble`
(apt, Wine and third-party `.deb` tooling depend on them) and sets `NAME="SCREW OS"`, `PRETTY_NAME="SCREW OS <version> (Ubuntu 24.04 LTS)"`,
`ID_LIKE="ubuntu debian"` and `SCREW_VERSION`. The version comes from the `VERSION` file at the repository root.

## Result
| | |
|---|---|
| ISO | `build/iso/screwos-<date>-amd64.iso` (not committed) |
| Size | 742,942,720 bytes (708.5 MiB) - inside the 400-800 MB target |
| Boot | BIOS (GRUB i386-pc) and UEFI (GRUB x86_64-efi, hybrid ISO via `grub-mkrescue`) |
| SHA256 | `77c2279c3791e35796f28caf11ef8d72726022f24b35d42eb5d3b2514a8c29f0` (this exact build; builds differ) |
| Installed size | about 1.3 GB used on the root partition |

## Contents
Kernel `linux-image-generic` 6.8 (with its module set and a pruned `linux-firmware`), systemd, casper (live boot),
NetworkManager + wpa_supplicant, PipeWire/WirePlumber + alsa-utils, labwc (Wayland compositor) + Xwayland, Qt 6 runtime
(Widgets/Gui/Network/Svg/Wayland), Mesa DRI drivers, GRUB (BIOS+EFI, signed shim), polkit, sudo, rsync, parted, e2fsprogs,
dosfstools, openssl, curl, nano. SCREW OS components (Release build, stripped): `screw-shell` (desktop), `screw-ai` (CLI),
`screw-aid` (system AI daemon, systemd unit, dedicated unprivileged `screw-aid` user, `screw-ai` group), `screw-appfs`,
`screw-control-center`, `screw-explorer`, `screw-root-helper` + polkit policy, `screw-install`, `screw-install-model`.
llama.cpp is linked into `screw-aid`/`screw-ai`. **No model weights are in the ISO.**

Firmware pruned to save space (hardware using these will not work on the ISO): nvidia, mellanox, mrvl, qcom, netronome, qed,
dpaa2, cxgb4, bnx2x, ti-connectivity, cirrus, xe, ath12k, liquidio, mediatek mt79xx, intel/ipu, intel/vsc. Locales other than
`en*`, man pages and docs are removed (SCREW OS docs are in `/usr/share/doc/screw-os`).

## Filesystem
`/screwos/program-files` (root, 0700) is created by the build and by the installer and initialised with
`screw-appfs --root /screwos/program-files init`. (Spelled exactly as requested, "screwos".) Per-user stores remain at
`~/.local/share/screw/program-files`. Debian/Ubuntu's FHS layout and dpkg/apt are untouched.

## Build
Requires Ubuntu 24.04, root, network, about 12 GB free, and a built llama.cpp (optional):
```
sudo SCREW_LLAMA_DIR=/path/to/llama.cpp scripts/build-iso.sh          # all stages
sudo STAGES="install configure prune squashfs iso checksum" scripts/build-iso.sh   # re-run later stages
```
Stages: tools, bootstrap, packages, compile, install, kryoffice, browser, configure, prune, squashfs, iso, verify, checksum.
Output goes to `build/iso/` (ISO, `.sha256`, `SHA256SUMS`, `.manifest` with the exact package versions), work files to
`build/iso-work` (override with `WORK=`), logs to `build/logs/`.
`scripts/build-iso.sh --check` validates configuration and package names (apt simulation) without root and builds nothing;
`--clean` removes the work tree. The script refuses to run on a non-noble host, with too little disk (`MIN_FREE_GB`, default 10),
or without network access to the mirror; it holds a lock, unmounts its chroot mounts on exit/interrupt, writes the ISO as
`.partial` first, and `verify` checks the ISO file list, BIOS+UEFI boot catalog, squashfs integrity and os-release. Reproducibility: package versions come from the live Ubuntu archive,
so two builds on different days are **not** bit-identical; the scripts and package list are reproducible, the ISO is not.

## Boot and live use
Menu entries: SCREW OS (live), live with safe graphics (`nomodeset`), "Install" (live, text mode), Recovery shell (live, text
only). The live user is `screw` (no password; autologin on tty1 starts `labwc` + `screw-shell`). Other consoles: Ctrl+Alt+F2.
Installed systems get a GRUB menu with Ubuntu's own recovery entries.

## Install
From the live system, on tty2 (Ctrl+Alt+F2, log in as `screw`):
```
sudo screw-install --disk /dev/sdX --user NAME          # asks for a password and for the disk name to confirm
sudo screw-install --disk /dev/vda --user NAME --password-hash "$(openssl passwd -6)" --yes   # unattended
```
It repartitions the whole target disk (GPT: BIOS-boot, 256 MiB ESP, ext4 root), copies the live system with rsync, creates
the user (never root; root login is locked), writes fstab/hostname, regenerates the initramfs, installs GRUB for BIOS and
UEFI (UEFI uses the removable path, **no firmware boot entries are written**), and refuses mounted disks. It cannot
resize or dual-boot with an existing OS; it does not touch other disks.

## AI model (optional)
The OS runs without a model (`screw-ai status` -> "model: none loaded"). After installation, with network:
`sudo screw-install-model` downloads Gemma 3 270M (GGUF, from Hugging Face by default, magic-checked) into
`/var/lib/screw-ai/models`, sets `model =` in `/etc/screw/aid.conf` and restarts `screw-aid`. **Not tested here** (the sandbox
cannot reach Hugging Face), and no real model has ever been run on SCREW OS.

## QEMU testing
```
scripts/qemu-boot.sh [-u] [-d disk.qcow2] build/iso/screwos-*.iso     # -u = UEFI (OVMF); disk is a qcow2 target
scripts/qemu-boot.sh [-u] -n -d disk.qcow2                              # boot the installed disk only
scripts/qemu-shot.sh out.png      # screenshot via the QEMU monitor      scripts/qemu-keys.sh "text" enter
```
Without KVM boot takes 2-4 minutes. Add `-enable-kvm` (automatic when /dev/kvm exists) for normal speed.

## Verified (executed in this sandbox)
See `tests/iso/TEST_RESULTS.md`. In short: ISO built and checksummed; BIOS and UEFI live boot; desktop autostart; keyboard;
Start menu; launching SCREW AI; networking (DHCP, ping); `screw-aid` active and answering `screw-ai status`; installation to a
blank virtual disk; reboot of the installed disk under UEFI and BIOS reaching the login prompt and the desktop.

## Known limitations
* **Mouse not verified at desktop level:** QEMU delivered tablet/PS2 events to the guest kernel, but clicks on desktop widgets
  did not register in my automated attempts, so I cannot claim the mouse works; this may be a test-harness problem
  or a real bug and needs checking on a VM with a real display.
* No graphical installer, no boot splash/Plymouth (branding is the GRUB entries, login banner and os-release).
* Not tested: audio, USB storage, Wi-Fi, real hardware, Secure Boot, KVM speed, the "Recovery shell" and "safe graphics"
  menu entries, model download, installer on NVMe/`sdX` naming, installing next to another OS.
* The installed system keeps casper packages (harmless) and the live user's tty1 autologin is removed on install.
* `/screwos/program-files` is a root-owned system store; normal users cannot install into it (use per-user store or sudo).
* ISO is not bit-reproducible (see Build). ISO size excludes broad firmware coverage (see pruned list).
