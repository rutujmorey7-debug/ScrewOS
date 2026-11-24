# Integration test plans (need a real Linux environment)

These cover behaviour that cannot be verified in the cloud sandbox or WSL2 (no systemd
as PID 1). Run them in a Debian/Ubuntu VM booted with systemd, then record the result here.

## Phase 2: ServiceManager against live systemd

Status: **NOT YET RUN.** Unit tests cover parsing, name validation, argument layout,
event publication and error paths using injected command output only.

Prerequisites: VM booted with systemd; `systemctl is-system-running` prints `running` or `degraded`.

| # | Step | Expected |
|---|---|---|
| 1 | Call `isSystemdBooted()` | `true` |
| 2 | `listServices()` as normal user | OK; contains `systemd-journald.service`; count equals `systemctl list-units --type=service --all --no-legend --plain \| wc -l` |
| 3 | `status("ssh")` (or `cron`) | Fields equal `systemctl show` output; `mainPid` equals `systemctl show -p MainPID` |
| 4 | `status("does-not-exist")` | Failure containing "not found" |
| 5 | `start()` / `stop()` as normal user | Failure carrying systemctl's own "Access denied"/authentication message; no `service.*` event |
| 6 | Same as root, on a harmless unit (`cron.service`) | OK; `service.stopped` then `service.started` events; `systemctl is-active` agrees |
| 7 | Names such as `--now`, `a;b` | Rejected before systemctl runs |
| 8 | Kill systemd's bus (not recommended) / `systemctl` missing | Clear failure message, no hang (10 s query timeout) |

## Phase 2: FilesystemMonitor limits

| # | Step | Expected |
|---|---|---|
| 1 | Watch a tree larger than `fs.inotify.max_user_watches` (recursive) | `addWatch` fails with the limit hint and leaves no partial watches |
| 2 | Watch a directory on NFS/9p/WSL `/mnt/c` | Document which events arrive; 9p/NFS changes from other hosts are expected to be missed |
| 3 | Flood 100k file creations | An `fs.overflow` event is delivered; no crash |
