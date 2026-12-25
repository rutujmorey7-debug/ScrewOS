# SCREW OS 0.9

SCREW OS is a bootable desktop operating system built on **Ubuntu 24.04 LTS (noble)**, with its own Qt 6 desktop shell
and applications. It uses APT/dpkg for packages (no second package database), systemd, NetworkManager, PipeWire and
Polkit, and runs on Wayland (labwc) with XWayland for older apps.

**Download:** [SCREW OS 0.9 release](https://github.com/rutujmorey7-debug/ScrewOS/releases/tag/v0.9) (ISO, `.sha256` and package
manifest are attached to the release; direct link: [screwos-20261225-amd64.iso (898 MiB)](https://github.com/rutujmorey7-debug/ScrewOS/releases/download/v0.9/screwos-20261225-amd64.iso); the older [0.8](https://github.com/rutujmorey7-debug/ScrewOS/releases/tag/v0.8) stays available).

## What is new in 0.9

- **Ubuntu Apps in SCREW PLAY STORE:** search and install software from the official Ubuntu 24.04 repositories
  (main, restricted, universe, multiverse), in eight categories, with Available / Installed / Updates views. Before anything
  changes you see every package that will be installed, updated or removed; the change then needs your administrator password.
- **SCREW Browser:** a native Qt 6 / Chromium (WebEngine) browser with its own `kry://` start, history, news, bookmarks,
  downloads and settings pages and private windows. It replaces Kry Browse.
- Six SCREW wallpapers, an animated boot splash and smoother window/menu animations (follow Settings > Motion).

## Screenshots

The first eight were taken from the published v0.8 ISO booted in QEMU. The last two are **offscreen renders of the 0.9
code** from the automated tests (not a booted ISO); unedited.

| | |
|---|---|
| ![Desktop](docs/screenshots/01-desktop.png) **Desktop** with taskbar, search, tray and clock | ![Start menu](docs/screenshots/02-start-menu.png) **Start menu** with pinned apps |
| ![Settings](docs/screenshots/03-settings.png) **Settings** home | ![File Explorer](docs/screenshots/04-file-explorer.png) **File Explorer** with tabs, Quick access and drives |
| ![SCREW PLAY STORE](docs/screenshots/05-store.png) **SCREW PLAY STORE** (0.8, before Ubuntu Apps) | ![Media Player](docs/screenshots/06-media-player.png) **SCREW Media Player** |
| ![Terminal](docs/screenshots/07-terminal.png) **Terminal** (line-oriented shell) | ![Task Manager](docs/screenshots/08-task-manager.png) **Task Manager** |
| ![Ubuntu Apps](docs/screenshots/09-ubuntu-apps.png) **Ubuntu Apps** (0.9, test render) | ![SCREW Browser](docs/screenshots/10-screw-browser.png) **SCREW Browser** start page (0.9, test render) |

## What is in the ISO

- **Desktop shell:** taskbar, Start menu with search, window switcher, notifications, clipboard history, tray.
- **Apps:** File Explorer, Settings, SCREW PLAY STORE, SCREW Browser, SCREW Media Player, Terminal, Notepad, Paint, Calculator,
  Task Manager, SCREW AI (local model backend), and a Windows-compatibility launcher.
- **Base:** Ubuntu 24.04 LTS packages, Qt 6.4, PipeWire audio, NetworkManager, BIOS and UEFI boot.

Not included: **KryOffice** (not built into the image) and an image viewer (no such app exists yet).

## Verify the download

Each release attaches `screwos-<date>-amd64.iso`, a matching `.sha256` file and a package manifest:

```bash
sha256sum -c screwos-20261225-amd64.iso.sha256
# GitHub reports the uploaded ISO as: a3888bbd54dd70662774d2c6434bf8328f44d23763d1effc962179ecca1bfc5c
```

## Try it

It is a live ISO: boot it in a virtual machine (VirtualBox, VMware, QEMU) or write it to a USB stick and boot from it.
It logs in automatically as the user `screw`. **Back up your data before booting it on a real computer, and do not
install it over a disk you care about.** The live session has no administrator password set up for software changes
beyond what the image defines; installing apps from Ubuntu Apps asks polkit for authentication.

```bash
qemu-system-x86_64 -m 3072 -cpu qemu64 -smp 2 -cdrom screwos-20261225-amd64.iso -boot d   # BIOS
```

Use a plain CPU model such as `qemu64`: with QEMU's emulated `-cpu max` the Qt graphics library crashed when opening
Settings in my tests. Without KVM the VM is slow; the desktop took roughly 3-4 minutes to appear in my tests.
Ubuntu Apps needs network access and downloaded package lists: press **Refresh package lists** the first time.

## Build it yourself

Releases are built by GitHub Actions ([`.github/workflows/build-iso.yml`](.github/workflows/build-iso.yml)) on Ubuntu 24.04:
push a `v*` tag, or run the workflow manually. Locally, on Ubuntu 24.04 with root:

```bash
scripts/build-iso.sh --check          # validate the configuration (no build)
sudo scripts/build-iso.sh             # full build; output in build/iso/ with SHA-256 and package manifest
```

A rebuild downloads current Ubuntu packages, so its checksum will differ from the release.

## Documentation

[Package architecture (APT, pkgd)](docs/SCREW_PACKAGE_ARCHITECTURE.md) · [Changelog](CHANGELOG.md) ·
[SCREW Browser](browser/screw-browser/README.md) · [Media Player](docs/SCREW_MEDIA_PLAYER.md) · [Play Store](docs/SCREW_PLAY_STORE.md) ·
[Settings](docs/SCREW_SETTINGS.md) · [File Explorer](docs/SCREW_OS_FILE_EXPLORER.md) ·
[Keyboard shortcuts](docs/SCREW_OS_KEYBOARD_SHORTCUTS.md) · [Roadmap](docs/ROADMAP.md)

## Known issues

- The SCREW Terminal is a basic line-oriented shell (no full-screen programs such as vim or top).
- In the live session, `/cdrom` always shows as full because it is the read-only ISO.
- Ubuntu Apps shows generated letter tiles instead of app icons; an APT operation cannot be cancelled once started.
- Tested only in QEMU and automated tests, not on physical hardware.
