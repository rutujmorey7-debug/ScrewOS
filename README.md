# SCREW OS 0.8

SCREW OS is a bootable desktop operating system built on **Ubuntu 24.04 LTS (noble)**, with its own Qt 6 desktop shell
and applications. It uses APT/dpkg for packages (no second package database), systemd, NetworkManager, PipeWire and
Polkit, and runs on Wayland (labwc) with XWayland for older apps.

**Download:** [SCREW OS 0.8 release](https://github.com/rutujmorey7-debug/ScrewOS/releases/tag/v0.8) ·
[ISO (831 MiB)](https://github.com/rutujmorey7-debug/ScrewOS/releases/download/v0.8/screwos-20261218-amd64.iso)

## Screenshots

All images below were taken from the published v0.8 ISO booted in QEMU (UEFI, software rendering) and are unedited.

| | |
|---|---|
| ![Desktop](docs/screenshots/01-desktop.png) **Desktop** with taskbar, search, tray and clock | ![Start menu](docs/screenshots/02-start-menu.png) **Start menu** with pinned apps |
| ![Settings](docs/screenshots/03-settings.png) **Settings** home: device overview, System, Network, Personalization | ![File Explorer](docs/screenshots/04-file-explorer.png) **File Explorer** with tabs, Quick access and drives |
| ![SCREW PLAY STORE](docs/screenshots/05-store.png) **SCREW PLAY STORE**, shown before a store server is configured | ![Media Player](docs/screenshots/06-media-player.png) **SCREW Media Player**: library, queue and transport controls |
| ![Terminal](docs/screenshots/07-terminal.png) **Terminal** (line-oriented shell) | ![Task Manager](docs/screenshots/08-task-manager.png) **Task Manager** listing the system's 89 processes |

## What is in the ISO

- **Desktop shell:** taskbar, Start menu with search, window switcher, notifications, clipboard history, tray.
- **Apps:** File Explorer, Settings, SCREW PLAY STORE, SCREW Media Player, Terminal, Notepad, Paint, Calculator,
  Task Manager, SCREW AI (local model backend), and a Windows-compatibility launcher.
- **Base:** Ubuntu 24.04 LTS packages, Qt 6.4, PipeWire audio, NetworkManager, BIOS and UEFI boot.

Not included in the published v0.8 ISO: **KryOffice** and **Kry Browse** (not built into that image). The web browser **SCREW Browser** (`browser/screw-browser`) replaces Kry Browse and is part of ISOs built from the current source and an image viewer (no such app
exists yet).

## Verify the download

```bash
sha256sum -c screwos-20261218-amd64.iso.sha256
# expected: 2826d6730749d3836777a625119373d3d970988aa48fc54ae45dcca4227ad440  screwos-20261218-amd64.iso
```

The `.sha256` and package manifest files are attached to the release.

## Try it

It is a live ISO: boot it in a virtual machine (VirtualBox, VMware, QEMU) or write it to a USB stick and boot from it.
It logs in automatically as the user `screw`. **Back up your data before booting it on a real computer, and do not
install it over a disk you care about.**

```bash
qemu-system-x86_64 -m 3072 -cpu qemu64 -smp 2 -cdrom screwos-20261218-amd64.iso -boot d   # BIOS
```

Use a plain CPU model such as `qemu64`: with QEMU's emulated `-cpu max` the Qt graphics library crashed when opening
Settings in my tests. Without KVM the VM is slow; the desktop took roughly 3–4 minutes to appear in my tests.

## Build it yourself

Releases are built by GitHub Actions ([`.github/workflows/build-iso.yml`](.github/workflows/build-iso.yml)) on Ubuntu 24.04:
push a `v*` tag, or run the workflow manually. Locally, on Ubuntu 24.04 with root:

```bash
scripts/build-iso.sh --check          # validate the configuration (no build)
sudo scripts/build-iso.sh             # full build; output in build/iso/ with SHA-256 and package manifest
```

A rebuild downloads current Ubuntu packages, so its checksum will differ from the release. The older, step-by-step
build guide is kept in [`docs/BUILD_FROM_SOURCE_0.7.md`](docs/BUILD_FROM_SOURCE_0.7.md).

## Documentation

[Package architecture](docs/SCREW_PACKAGE_ARCHITECTURE.md) ·
[0.8 report](docs/SCREW_OS_0.8_REPORT.md) · [Changelog](CHANGELOG.md) ·
[Media Player](docs/SCREW_MEDIA_PLAYER.md) · [Play Store](docs/SCREW_PLAY_STORE.md) ·
[Settings](docs/SCREW_SETTINGS.md) · [File Explorer](docs/SCREW_OS_FILE_EXPLORER.md) ·
[Keyboard shortcuts](docs/SCREW_OS_KEYBOARD_SHORTCUTS.md) · [Roadmap](docs/ROADMAP.md)

## Known issues

- The SCREW Terminal is a basic line-oriented shell (no full-screen programs such as vim or top).
- In the live session, `/cdrom` always shows as full because it is the read-only ISO.
- Tested only in QEMU, not on physical hardware.
