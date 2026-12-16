# ScrewAppFS: the SCREW application filesystem

Library `screw::appfs` (`program-files/`), CLI `screw-appfs`, package format in `packaging/`.
Everything below describes code that exists and is covered by `tests/test_appfs*.cpp` unless
stated otherwise under "Limitations".

## Filesystem structure

Root: `$XDG_DATA_HOME/screw/program-files` (default `~/.local/share/screw/program-files`), or any
path passed to `Options::root`. Every folder is mode 0700 and owned by the user; `initialize()`
refuses a layout folder that is a symbolic link or belongs to someone else.

```
apps/<id>/{bin,resources,modules,assets,manifest.json}   installed files, read-only to the API
data/<id>/{documents,database,saved,user-settings,state}  user data
config/<id>/        app settings          cache/<id>/   disposable cache
shared/             reserved (folder only; no sharing API yet)
registry/<id>.json  install record: version, grants, system flag, timestamps, SHA-256 of manifest and package
logs/appfs.log      install/update/uninstall/repair/backup/restore/launch (rotates at 1 MiB)
runtime/{journal,staging,lock}   in-flight operations (crash recovery), flock lock file
recovery/packages/<id>/<version>.screwapp   original package, used by repair
recovery/backups/<id>/<time>-<version>-{app|data}.screwbak
system/fs.json      format marker      system/index/<id>.json   per-file size + SHA-256 + exec flag
```

Package (`.screwapp`) and backup (`.screwbak`) are one archive container: magic, version, per-file
records, SHA-256 trailer. Decoding bounds-checks every length before allocating. The hash detects
corruption; it is **not a signature**.

## Manifest

```json
{ "id": "com.example.notes", "name": "Notes", "version": "1.2.3", "author": "Ada",
  "description": "...", "entry": "bin/notes", "icon": "resources/icon.png",
  "permissions": ["storage"], "storage": { "persistent": true, "quota": 500 } }
```
Unknown keys are errors. `quota` is MiB for data+config+cache (default 512). Known permissions:
storage, filesystem.documents, filesystem.home, network, audio, camera, notifications, clipboard,
system.info. `persistent: false` means data and config are deleted on uninstall.

## API (C++, `#include <screw/appfs/screw_appfs.h>`)

Spec names are kept exactly. All mutating calls take the `runtime/lock` flock; all return `Status`
or `Result<T>` (`ok()`, `error()`, `value`). Nothing throws.

| Call | Behaviour |
|---|---|
| `initialize()` | Creates the layout, then recovers interrupted operations (`recovery_report()`). Required first. |
| `install_app(pkgPath \| Package, InstallOptions)` | Validates, stages, swaps in atomically via journal. Refuses duplicates, downgrades, grants the app did not request. Stores the original package. Never runs the app. |
| `update_app(...)` | Must be newer (or same with `allowSameVersion`). Backs up the old version first, keeps data, never widens permissions. |
| `uninstall_app(id, {deleteData, allowSystem})` | Removes app, record, index, package, cache, launcher. Data+config kept unless `deleteData` (or `persistent:false`). System apps refused without `allowSystem`. |
| `app_exists`, `get_app_info`, `list_installed_apps` | Registry-based; broken records are reported in `problems`, not hidden. |
| `get_app_data_path / _config_path / _cache_path` | Absolute paths. |
| `create_app_storage`, `remove_app_storage(parts)`, `get_storage_usage` | Idempotent create; usage = apparent sizes. |
| `read_app_file / write_app_file / move_app_file / delete_app_file / list_app_files (id, Area, rel)` | `Area::{Apps,Data,Config,Cache}`. Needs the granted `storage` permission (Apps area readable without). Apps area is read-only. Path traversal and symlink escapes are blocked (descriptor-relative, `O_NOFOLLOW`). Writes are atomic and quota-checked. |
| `verify_app_integrity(id)` | Missing/modified/unexpected files, symlinks, lost exec bit, missing folders/storage, manifest vs record. |
| `repair_app(id)` | Restores from the stored package; reports what it could not fix. User data untouched. Not itself journaled (idempotent: run again). |
| `backup_app(id, includeData)`, `list_backups`, `delete_backup`, `restore_app(id, name, {restoreData})` | Size-bounded (default 512 MiB total). Restore is journaled like install and takes a safety backup first; works for uninstalled apps. |
| `launch_app(id, {args, wait, allowRunAsRoot})` | fork, `setsid`, `PR_SET_NO_NEW_PRIVS`, cwd = data dir, env `SCREW_APP_ID/DIR/DATA/CONFIG/CACHE`. Refuses uid 0 by default and refuses if the entry file no longer matches its recorded hash. Exec failures are reported. |
| `for_app(id)` → `AppStorage` | Developer handle: `data_path()`, `write(Area, rel, text)`, `usage()`, ... |

Explorer integration: `appfs::program_files_protection_reason(root, path)` plus
`explorer::setExtraProtection(cb)`; `screw-explorer` installs it at start-up and has a
"Program Files" toolbar button. It protects the root, top-level folders, registry/system/recovery/
runtime/logs, `apps/**` and the `data|config|cache/<id>` folders themselves; files *inside* an app's
data stay user-editable.

## Crash safety

Install/update/restore: write journal `staged` → create storage → rename old aside, rename new in →
journal `swapped` → journal `committed` (the commit point) → write registry, index, launcher →
delete journal and staging. On start, `initialize()` rolls back anything not committed (decided from
what is on disk, not only the journal state), rolls forward anything committed, quarantines
unreadable/untrusted journals as `*.bad`, and removes orphaned staging. Journal paths are validated
against what the code would have generated, so a doctored journal cannot make recovery touch other
paths. Uninstall is journal-first and always rolls forward. Tested by injecting a "crash" at every
step (`Options::faultHook`).

## CLI

`screw-appfs [--root DIR] init | pack DIR OUT | install PKG [--grant a,b|--grant-all] [--system] |
update PKG | uninstall ID [--delete-data] [--allow-system] | list | info ID | paths ID | verify ID |
repair ID | backup ID [--no-data] | backups ID | restore ID NAME [--no-data] | delete-backup ID NAME |
launch ID [--wait] [--allow-root] [-- ARGS]`. Exit codes: 0 ok, 1 failed, 2 usage.

## Limitations (honest list)

* **No kernel sandbox.** Apps run as the same user; a malicious binary can call `open(2)` directly.
  The layer protects the API, the on-disk structure, and detects tampering. Namespaces/Landlock/
  seccomp confinement is future work.
* Only `storage` is enforced. The other permissions are recorded and shown, nothing more.
* Packages are unsigned; SHA-256 catches corruption, not a malicious publisher.
* Quota is checked at write time on apparent sizes by the API; an app writing directly can exceed it.
* Backups are built in memory (bounded by `backupLimits`); executable bits are kept for app files only.
  Backups survive uninstall, including `--delete-data` (delete them with `delete_backup`).
* Backups are not pruned automatically. `repair_app` is not journaled.
* `shared/` has no API yet. `.desktop` launchers are written only if `desktopDir` is set.
* Verified on a cloud sandbox as root without systemd/polkit/a desktop. The manual plan in
  `docs/INTEGRATION_TESTS.md` ("ScrewAppFS") is **not yet run** on a real Ubuntu 24.04 desktop.
