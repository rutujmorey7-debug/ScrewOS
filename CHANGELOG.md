# SCREW OS changelog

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
