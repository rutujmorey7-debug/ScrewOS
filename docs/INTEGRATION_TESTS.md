# Integration test plans (need a real Linux environment)

These cover behaviour that cannot be verified in the cloud sandbox or WSL2 (no systemd
as PID 1). Run them in an Ubuntu 24.04 VM booted with systemd, then record the result here.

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

## Phase 3: Root Manager with real polkit/pkexec

Status: **NOT YET RUN.** Unit and end-to-end tests drive the helper logic in-process (including
the client's stdin/JSON protocol, exit-code handling, and dropped-privilege runs as `nobody`), but
no test has ever executed `pkexec` or a polkit authentication agent.

Prerequisites: Ubuntu 24.04 VM with a desktop session, a normal user in the `sudo` group, and
SCREW installed with `-DCMAKE_INSTALL_PREFIX=/usr` (polkit only reads `/usr/share/polkit-1/actions`).
`pkaction --action-id org.screwos.root.helper --verbose` must list the action.

| # | Step (as the normal user, graphical session) | Expected |
|---|---|---|
| 1 | `pkaction --action-id org.screwos.root.helper --verbose` | Shows `implicit active: auth_admin`, `implicit any/inactive: no`, and `exec.path` equal to the installed helper |
| 2 | `RootClient::editFile("/etc/hostname-test", ...)` or `pkexec /usr/libexec/screw/screw-root-helper edit /etc/screw-test` with text on stdin | Authentication dialog appears; after approval the file exists and stdin content arrived intact (compare `sha256sum`) |
| 3 | Repeat step 2 immediately | Asked to authenticate **again** (auth_admin, not auth_admin_keep) |
| 4 | Dismiss the dialog / enter a wrong password | Client reports `cancelled`, file unchanged, no audit "ok" entry |
| 5 | Same call from an SSH session or an inactive VT | Refused without a dialog (`allow_any`/`allow_inactive` = no) |
| 6 | Edit `/etc/fstab` without `--confirm-critical`, then with it | First: `denied`, file untouched. Second: succeeds, backup id returned, audit line notes "critical path confirmed" |
| 7 | `/var/log/screw/audit.jsonl` | Owner root, mode 0640, directory 0750; every call has a `started` line then `ok`/`failed`/`denied`; `uid`/`user` are the **desktop user**, not root |
| 8 | Try `edit /var/log/screw/audit.jsonl` and `edit /var/lib/screw/backups/x` | `denied` even with `--confirm-critical` |
| 9 | Make `/var/log/screw` unwritable (`chattr +i` on the log) and try an edit | Refused: "audit log is unavailable"; target file unchanged |
| 10 | `restore` a backup of a file edited in step 2 | Original content, mode and owner back; a pre-restore backup id is reported |
| 11 | Run `ps` during a call | Only `screw-root-helper` runs as root; the desktop/Control Center process stays unprivileged |
| 12 | `chmod 4755` via helper without, then with confirmation | Denied, then allowed; `chown` clears setuid on regular files (kernel behaviour) |
| 13 | Edit a file on a filesystem with SELinux/ACL/xattrs | Content and mode correct; **xattrs/ACLs are not preserved** (documented limitation) |

## Phase 3: Explorer (manual GUI and real-filesystem checks)

Status: **NOT YET RUN.** The library is unit-tested on temp directories (GCC and Clang+ASan/UBSan),
and `screw-explorer --smoke` renders offscreen, but no human has clicked through the window, and
no test has used a second real disk, Btrfs, or the user's real trash.

Prerequisites: desktop session, a scratch folder `~/explorer-test`, a USB stick or second partition
(ext4 or FAT), and a Btrfs volume if available.

| # | Step | Expected |
|---|---|---|
| 1 | `screw-explorer ~` ; open `/proc` and `/sys` | Status bar says kernel interface; Size column shows "—" |
| 2 | Select a text file, an ELF binary, a PNG | Text preview / hex dump + MIME / format and pixel size |
| 3 | Select a `chmod 4755` file and a world-writable file | Warnings listed in the properties panel |
| 4 | Copy a 2 GB folder to the USB stick, cancel midway (not available yet: no cancel button; use `kill`) | No `.screw-copy.*` file named under the final name; known gap: temp file may remain after SIGKILL |
| 5 | Cut a folder and paste onto the other filesystem | Copied, then removed from the source only after full success |
| 6 | Paste a name that already exists | Conflict dialog: Keep both / Replace / Skip each behave as labelled |
| 7 | Trash a file; look in `~/.local/share/Trash/files` and `info` | File and `.trashinfo` with percent-encoded Path and DeletionDate; GNOME/KDE can restore it |
| 8 | Trash a file on the USB stick | Refused with a clear message; file NOT deleted |
| 9 | Delete a folder containing a symlink to another folder | Link removed, target folder intact; confirmation dialog shown first |
| 10 | Try to delete `/usr`, `~`, `/` from the UI | Refused with a reason |
| 11 | Disk usage on a Btrfs subvolume with compressed files | On-disk and Apparent differ; hard links counted once; snapshot/reflink sharing is NOT detected (documented limitation) |
| 12 | Search a large tree (`/usr`) | Works; known gap: UI freezes during the search because it runs on the UI thread |

## ScrewAppFS (manual checks on a real Ubuntu 24.04 desktop)

Status: **NOT YET RUN.** Unit and crash-injection tests pass on temp directories (GCC `-Werror`,
Clang ASan/UBSan) in a root-owned sandbox; nothing below has been done on a real user session.

Prerequisites: normal (non-root) user, desktop session, `screw-appfs` and `screw-explorer` built, a
sample package from `screw-appfs pack`.

| # | Step | Expected |
|---|---|---|
| 1 | `screw-appfs init`, `ls -la ~/.local/share/screw/program-files` | All folders mode 0700 |
| 2 | Install the sample with `--grant-all`; run `screw-appfs launch <id> --wait` as your user | Runs; data dir written; no root involved. `launch` as root without `--allow-root` is refused |
| 3 | Find the app in the desktop launcher (`~/.local/share/applications/screw-<id>.desktop`) and click it | Starts via `screw-appfs launch`; uninstall removes the entry |
| 4 | `kill -9` the `screw-appfs install` of a large package at random moments (loop 50x), then `screw-appfs init` | Either old state or new state; `verify` OK; `runtime/` empty |
| 5 | Pull the power (VM hard reset) during an update | Same as above after next `init` |
| 6 | Edit a file in `apps/<id>/` by hand; `verify`, `launch`, `repair` | Detected; launch refused for a modified entry; repair restores |
| 7 | In `screw-explorer`: press Program Files; try to delete `apps/<id>`, `registry`, `data/<id>` | Refused with a reason; files inside `data/<id>/documents` can be trashed |
| 8 | Fill the quota via the API; check `df` on a Btrfs volume with compression | API refuses at the quota (apparent sizes); on-disk use differs (documented) |
| 9 | Put the root on a different filesystem (bind mount, Btrfs subvolume) and repeat 2, 4 | Renames stay atomic only within one filesystem: **verify install does not span mounts** |
| 10 | Run two `screw-appfs install` of different apps at once | Serialised by the flock; both succeed |
| 11 | Symlink `data/<id>/documents/x` to `/etc`; read/write through the API | Refused |
