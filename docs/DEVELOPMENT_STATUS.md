# SCREW OS

> YOUR SYSTEM. YOUR RULES. YOUR OS.

SCREW OS is an Ubuntu 24.04 LTS (noble) based, Linux-kernel operating system with a custom Qt 6 / Wayland
desktop (labwc compositor initially), Btrfs snapshots and systemd. This repository is the
development tree. **Current version: 0.3.0 (Phase 3 complete: Root Manager and Explorer; Phase 4 not started). It is not yet a bootable OS.**

## Status (0.3.0-dev)

| Area | State |
|---|---|
| Build system (CMake + Ninja, C++17) | Working |
| SCREW Core: logging, configuration, system information | Working, unit-tested |
| SCREW Core: event bus, process monitor, resource monitor (CPU/load/memory) | Working, unit-tested against fixture and real `/proc` |
| SCREW Core: filesystem monitor (inotify), permissions/ownership inspection | Working, unit-tested on a real filesystem |
| SCREW Core: service management (systemd via `systemctl`) | Parsers and logic unit-tested; **live systemd not yet tested** (see `docs/INTEGRATION_TESTS.md`) |
| SCREW Root Manager: privileged helper (`screw-root-helper`), unprivileged client, path policy, atomic edits, backups, audit log, polkit policy | Logic unit- and end-to-end tested in-process and as `nobody`; **never run through real pkexec/polkit yet** (see `docs/INTEGRATION_TESTS.md`) |
| SCREW Control Center (Qt 6): live System overview page only | Working, smoke-tested offscreen |
| Everything else (shell, dock, plugins, recovery, ISO, ...) | Not started - directories hold `.gitkeep` only |

Nothing in the UI is mocked: every value is read from `/proc`, `/etc/os-release` and `uname`.
Anything the OS cannot report is shown as "unavailable".

## Application filesystem

`screw-appfs` manages apps in `~/.local/share/screw/program-files` (install, update, uninstall, launch, verify, repair, backup, restore). Design, API and honest limitations: `docs/SCREW_APPFS.md`.

## Building (Ubuntu 24.04 / WSL2)

```sh
sudo apt install build-essential cmake ninja-build git gdb clang \
                 qt6-base-dev qt6-base-dev-tools libgl1-mesa-dev
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Options: `-DSCREW_BUILD_GUI=OFF` (core only, no Qt), `-DSCREW_BUILD_TESTS=OFF`,
`-DSCREW_WARNINGS_AS_ERRORS=ON`.

Run the app: `build/control-center/screw-control-center` (needs a display; under WSLg it just works).
Headless helpers: `--print-info`, `--version`, `--smoke`, `--screenshot out.png`
(the last two with `QT_QPA_PLATFORM=offscreen`).

## Layout

```
core/             SCREW Core static library (screw::core)
  include/screw/core/   public headers
  logging/ configuration/ system/    implementations
  permissions/ events/               permissions inspection, event bus
control-center/   Qt 6 application (first native SCREW app)
tests/            unit tests (dependency-free framework) + ctest wiring
root-manager/     privileged helper, client library, path policy (polkit action in packages/polkit)
boot/ kernel/ desktop/ explorer/ terminal/ theme-studio/
plugin-engine/ security/ recovery/ packages/ installer/   planned (empty)
docs/             roadmap
```

## Configuration

`$XDG_CONFIG_HOME/screw/screw.conf` (or `~/.config/screw/screw.conf`), INI format:

```ini
[appearance]
theme = dark          # dark | light
corner_radius = 14
[logging]
level = info          # trace | debug | info | warning | error | critical
```

## Safety rules for development

WSL2 is for development only. Never touch Windows partitions or bootloaders; boot and
installer work is tested in a VM or on dedicated hardware. See `docs/ROADMAP.md`.

## Root Manager security model

The desktop never runs as root. Privileged changes go through `screw-root-helper`, started by
`pkexec`; polkit asks for administrator authentication on **every** call. The helper:
- refuses relative/non-normalized paths, `/proc`, `/sys`, and its own audit log and backup store;
- requires explicit confirmation for critical paths (`/etc/passwd`, `/etc/shadow`, sudoers, PAM, ssh,
  `/boot`, `/dev`, system binaries) and for setting setuid/setgid bits;
- writes an audit entry *before* acting and refuses to act if it cannot (fail-closed);
- backs up an existing file before editing and refuses to edit if the backup fails;
- replaces files atomically and refuses symlinks, directories, hard-linked files and virtual filesystems.

It is a guard rail and record-keeper, not a sandbox against an administrator who chooses to use
another root shell. Extended attributes and ACLs are not preserved by edits.
