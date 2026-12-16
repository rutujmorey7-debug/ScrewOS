# SCREW OS Roadmap

Phases run in order; a phase is done only when its code builds and its tests pass.

| Phase | Scope | Status |
|---|---|---|
| 1 | Repository and build foundation | **Done (0.1.0)** |
| 2 | SCREW Core services: process/resource monitoring, event bus, permissions, service management, filesystem monitoring (inotify) | **Done except live-systemd verification** (`docs/INTEGRATION_TESTS.md`). Not done: privileged writes (chmod/chown) - deliberately deferred to Root Manager, Phase 3 |
| 3 | Root Manager (polkit-based elevation, audit log, backup before edits) **then** Explorer file manager | Root Manager **done except real-pkexec verification** (`docs/INTEGRATION_TESTS.md`); **Explorer library and window done** (listing, navigation, previews, permission report, search, disk usage, copy/move/rename/mkdir/trash/delete). Not done in Explorer: root mode in the UI (RootClient not wired), drag and drop, grid view, pixel image previews, background threads for search/disk-usage/operations (they run on the UI thread), trash browsing/restore, GUI-level automated tests beyond an offscreen smoke test, and the manual plan in `docs/INTEGRATION_TESTS.md` has not been run. Not done in Root Manager: service administration UI, recursive chmod/chown, remote/WORM audit shipping |
| 4 | Desktop shell and labwc/Wayland integration (layer-shell). **User-revised scope (Motion Revolution + SCREW Studio + native apps) is being delivered in slices:** 4.1 motion engine + animation settings dialog **done** (`motion/`, Control Center > Animation settings). Not started: 4.2 animated dock/window effects (need a compositor/shell, not testable headless here), 4.3 SCREW Studio + AI provider architecture + app package format, 4.4 Terminal/Settings/Browser/Notes/Task Manager apps | In progress |
| 5 | Dock, panels, window management | Planned |
| 6 | Customization engine and Theme Studio (import/export) | Planned |
| 7 | Control Center pages | Planned |
| 8 | Terminal and plugin engine (sandboxed) | Planned |
| 9 | Security and recovery (Btrfs snapshots, rollback) | Planned |
| 10 | Ubuntu 24.04 integration, kernel config, GRUB, bootable ISO | Planned |
| 11 | Hardware testing (i5-10210U / MX130 target) | Planned |
| 12 | 1.0 release | Planned |

## Needs a real Linux environment (not testable in WSL2)

Test later in a VM or on spare hardware: systemd service control, Wayland compositor
sessions, Btrfs snapshots, GRUB/boot, kernel modules, installer, NVIDIA MX130 behaviour.
Each will get a written integration test plan in `docs/` when its phase starts.

## 0.1.0 verification record

- GCC 13.3 and Clang 18.1.3, `-Wall -Wextra -Wpedantic -Wshadow -Wold-style-cast`, warnings as errors.
- Clang with AddressSanitizer + UBSan: all tests pass.
- Tests are run in a Linux VM, not WSL2 on the target laptop; hardware-specific behaviour is unverified.

**Application filesystem (ScrewAppFS)** — done and unit/crash-tested: `program-files/`, `packaging/`, `screw-appfs` CLI, Explorer protection hook. See `docs/SCREW_APPFS.md`. Not done: kernel sandboxing, permission enforcement beyond `storage`, package signing, GUI App Store.

**SCREW AI (offline inference)** - engine, model manager, conversations and tests done (`docs/SCREW_AI.md`); verified only with a random-weight test model. Gemma 3 270M itself not downloaded/tested (Hugging Face unreachable from the build environment). Not started: AI side panel, AI tools and permission modes, AI cursor, app builder, compatibility layers.


## Phase 5 - System AI daemon (screw-aid)
Done and tested: ToolHost (permission modes), strict tool-call parser + agent loop, sandboxed per-user executor, Unix-socket
IPC with SO_PEERCRED authorization and trusted confirmations, `screw-aid` daemon, systemd unit/sysusers, `screw-ai status|ask|probe-toolcalls`.
Open: run Gemma 3 270M and measure tool-call reliability, grammar-constrained decoding, desktop window and AI cursor as
daemon clients, conversation resume, per-user helper instead of CAP_SETUID, booting the unit under real systemd. See docs/SCREW_AID.md.

## Phase 6 - Desktop AI integration

Done (see docs/SCREW_DESKTOP_AI.md): panel as screw-aid client, permission dialog, AI cursor with pause/stop, controlled desktop actions, session management. Not done: real-model validation, conversation resume, wider app control.
