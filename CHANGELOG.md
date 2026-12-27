# SCREW OS changelog

## Unreleased

## 0.9.1 (arm64 edition rebuild)
### Added
- **ARM64 edition** (UEFI, AArch64 VMs): separate ISO built natively on an arm64 runner; `ARCH=arm64 scripts/build-iso.sh`. CI checks the image architecture and boots it under QEMU before publishing.
### Changed (arm64 only)
- Boot entries raise systemd's start/device timeouts (900 s) so a slow software-emulated VM (e.g. QEMU without KVM on a phone) does not fail udevd/resolved; the default entry skips the live-ISO checksum pass, "with ISO checksum check" keeps it.
- The image is built with ldconfig caches and systemd update stamps so they are not rebuilt on every boot.
### Notes
- Boot speed on a phone was not measured; the CI boot test only proves the image still boots.

### Fixed
- Ubuntu Apps: category buttons are laid out in a grid so labels are never clipped; the Updates list shows each package's summary.
- Play Store headings were dark-on-dark in the dark theme (a per-widget style sheet shadowed the app-wide text colour).
### Tests
- Browser: every internal page is rendered in both themes; Ubuntu Apps UI test can capture screenshots (`SCREW_SHOT_DIR`).

## 0.9.0
### Added
- **Ubuntu Apps** in SCREW PLAY STORE (first page): browse and search the Ubuntu 24.04 (noble) repositories, eight categories
  (Internet, Development, Education, Graphics, Multimedia, Office, System Utilities, Accessories), Available / Installed / Updates,
  details with version and sizes, confirmation dialog with the exact packages to install/update/remove, download and install
  progress, Update all, Refresh package lists. Backed by libapt-pkg (read-only, in the user session) and the new root D-Bus
  service `screw-pkgd` (`pkgd/`): polkit administrator authentication, plan re-check by hash, one operation at a time, fixed
  `apt-get` argv with signature checks forced on, audit log `/var/log/screw/pkgd.log`. See `docs/SCREW_PACKAGE_ARCHITECTURE.md`.
- **SCREW Browser** (`browser/screw-browser`): native Qt 6 WebEngine browser with `kry://` pages (home, history, news, bookmarks,
  downloads, settings, about), private windows, SQLite storage; replaces Kry Browse (Falkon) as the default browser.
- Six SCREW wallpapers, animated Plymouth boot splash, shell animations (follow the Motion setting).
### Changed
- ISO package list: `libqt6webenginewidgets6`, `libqt6webenginecore6(-bin)`, `libqt6sql6-sqlite`, `libqt6dbus6`, `libapt-pkg6.0t64`, `appstream`
  (so `apt update` also fetches AppStream data); `falkon` and `qtwayland5` removed. Build: `qt6-webengine-dev`, `libapt-pkg-dev`, `zlib1g-dev`.
### Known limits
- App icons in Ubuntu Apps are generated tiles unless the AppStream icon cache exists; an APT operation cannot be cancelled once started.
- polkit authentication was not exercised with a real password dialog; nothing has been tested on physical hardware.

## 0.8.0 (in preparation; no 0.8 ISO has been built yet)
### Added
- `VERSION` file: single version source for CMake (`project(ScrewOS VERSION ...)`), `scripts/build-iso.sh` and tests.
- SCREW Media Player (`org.screwos.mediaplayer`, `screw-media`): native Qt 6 music/video player, default for audio/video,
  media keys (labwc `XF86Audio*`), library, playlists, subtitles, resume; Store lists it as part of SCREW OS.
- SCREW PLAY STORE and Kry Browse packaging (earlier in the 0.7 -> 0.8 cycle).
- `docs/SCREW_PACKAGE_ARCHITECTURE.md`: APT/dpkg stay the only system package authority.
- `build-iso.sh`: `--check` (config + package validation, no root), `--clean`, preflight (tools, host, disk, mirror),
  build log in `build/logs/`, lock, mount cleanup on exit/interrupt, stage markers and interrupted-bootstrap detection,
  package installability check inside the target chroot, `verify` stage (ISO files, BIOS+UEFI boot catalog, squashfs
  integrity, os-release), `.partial` ISO output, per-ISO `.sha256`, `SHA256SUMS` and a `.manifest` of exact package versions.
### Changed
- os-release is written once and correctly: `NAME="SCREW OS"`, `PRETTY_NAME="SCREW OS 0.8.0 (Ubuntu 24.04 LTS)"`, a single
  `ID_LIKE="ubuntu debian"`, `SCREW_VERSION`, `SCREW_BASE`; `ID=ubuntu`/`VERSION_ID=24.04` intentionally unchanged.
- Version string reported by the Control Center is now 0.8.0 (was a stale 0.3.0).
- `config/packages-build.list` is the build-dependency list used by the `tools` stage (no more hard-coded copy).
- `packages-iso.list` gains `pipewire-alsa` (ALSA-only applications and Wine reach PipeWire) and the Media Player runtime
  (`libqt6multimedia6`, `libqt6multimediawidgets6`, `libtag1v5`, GStreamer plugin sets, `pipewire-pulse`).
- Documentation describes Ubuntu 24.04 everywhere (no "Debian-based" claims).
- `configure` stage disables `motd-news.timer` (it contacted Canonical for a banner SCREW OS never shows).
- Tests: `build_iso_config` / `build_iso_packages` (ctest) validate the ISO build configuration; `test_apps_backend`
  autostart test no longer reads the host's `/etc/xdg/autostart` (it failed on hosts with extra autostart entries).
### Removed
- `config/packages-runtime.list` (Debian package names, `live-boot`; referenced by nothing but the Debian script).
- `scripts/fetch-debian-bundle.sh` (Debian-only; called a non-existent `make-local-repo.sh`).

## 0.7.x
Ubuntu 24.04 live/installer ISO (kernel 6.8, labwc, screw-shell, ScrewAppFS, AI daemon). See `docs/SCREW_ISO.md`.
