# SCREW OS 0.8 foundation: report

Foundation (confirmed from the repository and the 0.7 rootfs, unchanged): Ubuntu 24.04 LTS noble, kernel 6.8,
systemd 255, APT + dpkg, Wayland + labwc 0.7.1, Qt 6.4 `screw-shell`, PipeWire + WirePlumber, NetworkManager, Polkit, Xwayland.

## Measurements (0.7 image on disk, 2026-12-08 build; 0.8 ISO not built)
| Item | Value | Note |
|---|---|---|
| ISO | 718.9 MiB (0.7), 708.5 MiB (earlier) | |
| Root filesystem | 1.3 GB, 517 packages | largest: libllvm20 140 MB (llvmpipe software rendering), linux-modules-extra 110 MB |
| Firmware | big `linux-firmware-*` packages | the `prune` stage already deletes nvidia/mellanox/marvell/qualcomm... trees |
| screw-shell idle RSS | 47 MB (shell alone), 79 MB with Media Player open | offscreen QPA, debug build, 6 s after start; not a Wayland measurement |
| Boot time | **not measured** | no KVM/QEMU boot was run for 0.8; earlier boots were TCG (2-4 min, meaningless as a benchmark) |
Findings acted on: `motd-news.timer` disabled. Findings left alone (functionality over numbers): llvmpipe (needed without GPU
drivers), `linux-modules-extra` (hardware coverage), apt-daily timers (list refresh only), wpa_supplicant (Wi-Fi).

## Verification
* `build-iso.sh --check`: config + package validation (apt simulation of both lists on Ubuntu noble), negative cases (unknown
  package, duplicate entry) fail as intended.
* Guards exercised for real: disk-space check, missing-rootfs check, concurrency lock, `--clean`.
* Dependency closure of `packages-iso.list` (+ essential/required) covers the shared libraries of all 14 SCREW executables.
* ctest on the full tree: 71 tests, all pass (the one autostart test was made hermetic).
## Not tested
* The new `verify`/`checksum` stages, the `.partial` ISO path, os-release rewriting and `motd-news` disable have **not run**:
  they need a real build (root, ~10 GB, network). The `bootstrap`..`iso` stages were not executed at all.
* QEMU boot, installer run, Wine/XWayland app launches, real hardware: not done (no ISO was built, as instructed).
## Build command
    sudo scripts/build-iso.sh                  # after: scripts/build-iso.sh --check
