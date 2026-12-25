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

## About the screenshots

Be clear about where each picture comes from:

- **Booted v0.9 ISO (real):** the two pictures under "Booting the ISO". The ISO was downloaded from the release, its SHA-256
  matched, and it was booted in QEMU (software emulation, no KVM).
- **Rendered from the 0.9 source (not a booted ISO):** Ubuntu Apps and SCREW Browser pictures. They are produced by the
  project's automated tests, which draw the real windows off-screen: Ubuntu Apps against the real Ubuntu package lists of the
  build machine, the browser against real Chromium. Icons are generated letter tiles because Ubuntu's icon files are not
  installed by default. Browser history shows the test pages the tests visited.
- Apps that did not change in 0.9 (File Explorer, Settings, Media Player, Terminal, Task Manager) are shown in the
  [0.8 screenshots](#screenshots-from-the-08-iso) further down.

I could not drive the 0.9 desktop by mouse/keyboard inside the VM during testing (input did not reach the guest), so
interactive behaviour of the 0.9 apps *inside the ISO* is not demonstrated here.

## Booting the ISO

<table>
<tr><td align="center"><img src="docs/screenshots/v0.9/iso/boot-splash.png" alt="Boot splash" width="480"><br><sub>New animated boot splash</sub></td><td align="center"><img src="docs/screenshots/v0.9/iso/desktop.png" alt="Desktop" width="480"><br><sub>Desktop with the default wallpaper</sub></td></tr>
</table>

## Ubuntu Apps (SCREW PLAY STORE)

<table>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-all-light.png" alt="All apps, light" width="480"><br><sub>All apps, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-all-dark.png" alt="All apps, dark" width="480"><br><sub>All apps, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-internet-light.png" alt="Internet" width="480"><br><sub>Internet</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-development-light.png" alt="Development" width="480"><br><sub>Development</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-education-light.png" alt="Education" width="480"><br><sub>Education</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-graphics-light.png" alt="Graphics" width="480"><br><sub>Graphics</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-multimedia-light.png" alt="Multimedia" width="480"><br><sub>Multimedia</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-office-light.png" alt="Office" width="480"><br><sub>Office</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-system-light.png" alt="System Utilities" width="480"><br><sub>System Utilities</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-accessories-light.png" alt="Accessories" width="480"><br><sub>Accessories</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-search-light.png" alt="Search ("editor"), light" width="480"><br><sub>Search ("editor"), light</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-search-dark.png" alt="Search, dark" width="480"><br><sub>Search, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-installed-light.png" alt="Installed view, light" width="480"><br><sub>Installed view, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-installed-dark.png" alt="Installed view, dark" width="480"><br><sub>Installed view, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-updates-light.png" alt="Updates view with "Update all", light" width="480"><br><sub>Updates view with "Update all", light</sub></td><td align="center"><img src="docs/screenshots/v0.9/ubuntu-apps/apt-updates-dark.png" alt="Updates view, dark" width="480"><br><sub>Updates view, dark</sub></td></tr>
</table>

## SCREW Browser

<table>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/home-light.png" alt="Start page, light" width="480"><br><sub>Start page, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/home-dark.png" alt="Start page, dark" width="480"><br><sub>Start page, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/history-light.png" alt="History, light" width="480"><br><sub>History, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/history-dark.png" alt="History, dark" width="480"><br><sub>History, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/bookmarks-light.png" alt="Bookmarks, light" width="480"><br><sub>Bookmarks, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/bookmarks-dark.png" alt="Bookmarks, dark" width="480"><br><sub>Bookmarks, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/downloads-light.png" alt="Downloads, light" width="480"><br><sub>Downloads, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/downloads-dark.png" alt="Downloads, dark" width="480"><br><sub>Downloads, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/settings-light.png" alt="Settings, light" width="480"><br><sub>Settings, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/settings-dark.png" alt="Settings, dark" width="480"><br><sub>Settings, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/about-light.png" alt="About, light" width="480"><br><sub>About, light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/about-dark.png" alt="About, dark" width="480"><br><sub>About, dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/news-light.png" alt="News (feeds blocked in the test sandbox, so this is the offline state), light" width="480"><br><sub>News (feeds blocked in the test sandbox, so this is the offline state), light</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/news-dark.png" alt="News (feeds blocked in the test sandbox, so this is the offline state), dark" width="480"><br><sub>News (feeds blocked in the test sandbox, so this is the offline state), dark</sub></td></tr>
<tr><td align="center"><img src="docs/screenshots/v0.9/browser/website-find.png" alt="A website with find-in-page" width="480"><br><sub>A website with find-in-page</sub></td><td align="center"><img src="docs/screenshots/v0.9/browser/private.png" alt="Private window" width="480"><br><sub>Private window</sub></td></tr>
</table>

## Small apps

<table>
<tr><td align="center"><img src="docs/screenshots/v0.9/apps/calculator.png" alt="Calculator" width="360"><br><sub>Calculator</sub></td><td align="center"><img src="docs/screenshots/v0.9/apps/notepad.png" alt="Notepad" width="360"><br><sub>Notepad</sub></td><td align="center"><img src="docs/screenshots/v0.9/apps/paint.png" alt="Paint" width="360"><br><sub>Paint</sub></td></tr>
</table>

## Screenshots from the 0.8 ISO

Taken from the published v0.8 ISO booted in QEMU; these apps are unchanged in 0.9.

| | |
|---|---|
| ![Desktop](docs/screenshots/01-desktop.png) **Desktop** with taskbar, search, tray and clock | ![Start menu](docs/screenshots/02-start-menu.png) **Start menu** with pinned apps |
| ![Settings](docs/screenshots/03-settings.png) **Settings** home | ![File Explorer](docs/screenshots/04-file-explorer.png) **File Explorer** with tabs, Quick access and drives |
| ![SCREW PLAY STORE](docs/screenshots/05-store.png) **SCREW PLAY STORE** (0.8, before Ubuntu Apps) | ![Media Player](docs/screenshots/06-media-player.png) **SCREW Media Player** |
| ![Terminal](docs/screenshots/07-terminal.png) **Terminal** (line-oriented shell) | ![Task Manager](docs/screenshots/08-task-manager.png) **Task Manager** |

## What is in the ISO

- **Desktop shell:** taskbar, Start menu with search, window switcher, notifications, clipboard history, tray.
- **Apps:** File Explorer, Settings, SCREW PLAY STORE (Ubuntu Apps + SCREW Store), SCREW Browser, SCREW Media Player, Terminal,
  Notepad, Paint, Calculator, Task Manager, SCREW AI (local model backend), and a Windows-compatibility launcher.
- **Base:** Ubuntu 24.04 LTS packages, Qt 6.4, PipeWire audio, NetworkManager, BIOS and UEFI boot.

Not included: **KryOffice** (not built into the image) and an image viewer (no such app exists yet).

## Verify the download

```bash
sha256sum -c screwos-20261225-amd64.iso.sha256
# GitHub reports the uploaded ISO as: a3888bbd54dd70662774d2c6434bf8328f44d23763d1effc962179ecca1bfc5c
```

The ISO I downloaded from the release matched that value.

## Try it

It is a live ISO: boot it in a virtual machine (VirtualBox, VMware, QEMU) or write it to a USB stick and boot from it.
It logs in automatically as the user `screw`. **Back up your data before booting it on a real computer, and do not
install it over a disk you care about.** Installing apps from Ubuntu Apps asks polkit for administrator authentication.

```bash
qemu-system-x86_64 -m 3072 -cpu qemu64 -smp 2 -cdrom screwos-20261225-amd64.iso -boot d   # BIOS
```

Use a plain CPU model such as `qemu64`: with QEMU's emulated `-cpu max` the Qt graphics library crashed when opening
Settings in my tests. Without KVM the VM is slow: the desktop appeared after roughly 4-5 minutes in my tests.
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

- In the 0.9 ISO, the Ubuntu Apps category buttons overlap and clip their labels at the default window size (found while testing the ISO; fixed in the source after the release, together with dark-theme headings in the Play Store).
- The SCREW Terminal is a basic line-oriented shell (no full-screen programs such as vim or top).
- In the live session, `/cdrom` always shows as full because it is the read-only ISO.
- Ubuntu Apps shows generated letter tiles instead of app icons; an APT operation cannot be cancelled once started.
- Tested only in QEMU and automated tests, not on physical hardware.
