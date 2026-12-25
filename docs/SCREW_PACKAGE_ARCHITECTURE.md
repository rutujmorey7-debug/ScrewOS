# SCREW OS package management architecture (0.8)

**Rule: APT + dpkg are the only authority for system packages.** SCREW OS adds front-ends and a separate store for
SCREW-native apps. It does **not** keep a second database of Ubuntu packages.

```
                       user actions (Settings > Apps, Explorer, Store, Start menu)
                                         |
      +----------------+-----------------+------------------+----------------------+
      | Ubuntu repos   | native .deb file | SCREW Play Store | other formats         |
      | (apt sets)     | (screw-pkg-inst.)| (.screwapp)      | AppImage/Flatpak/snap |
      +-------+--------+--------+---------+--------+---------+-----------+----------+
              |                 |                  |                     |
   screw-admin-helper (pkexec, root, audited)       |           linuxpkg: inspect + safe steps
   apt-get update / upgrade / install / remove      |           (AppImage copy+launcher, no exec)
   `apt-get install ./file.deb` (deps resolved)     v
              |                       ScrewAppFS (per-user or /screwos/program-files)
              v                       manifest + files, own uninstall
        /var/lib/dpkg  <-- the system package database (authority)
```

## Layers and what owns what

| Layer | Package kind | Database / authority | Privilege | Code |
|---|---|---|---|---|
| Ubuntu repositories | system packages, SCREW package sets (e.g. Wine, VS Code repo) | **dpkg/apt** | `screw-admin-helper` via pkexec | `admin/helper`, `desktop/shell/settings` |
| Native `.deb` | local `.deb` file | **dpkg/apt** (`apt-get install ./pkg.deb` resolves dependencies from the Ubuntu repos) | helper op `deb-install` (staged copy, `!<arch>\ndebian-binary` magic checked) | `linuxpkg`, `admin/helper` |
| ScrewAppFS | `.screwapp` per-app packages (manifest validated) | ScrewAppFS manifests under `~/.local/share/screw/program-files` or `/screwos/program-files` | user (system store: root) | `program-files/` |
| SCREW Play Store | signed `.screwapp` + catalogue, reviews, updates | store server DB for the *catalogue*; installed state lives in ScrewAppFS | user | `store/` |
| Other formats | AppImage (copied + launcher), Flatpak/snap (only if the tool exists) | their own tools | user / helper | `linuxpkg` |

Consequences of the rule:
* An app is in exactly one place: a dpkg package **or** a ScrewAppFS app. The Store marks OS components
  (`availability=system`, e.g. Media Player, Explorer) as "Part of SCREW OS": they are installed by the ISO packages,
  not by the Store, so there is no double bookkeeping.
* Dependencies: dpkg-level dependencies are resolved by apt only. ScrewAppFS/Store dependencies are other `.screwapp`
  ids or `org.screwos.*` OS components (`Installer::dependencySatisfied`); the store never installs apt packages behind the user's back.
* Removal: `.deb` and package-set removal go through `apt-get remove` (helper `pkg-remove`); ScrewAppFS apps through
  `ScrewAppFS::uninstall` (optionally deleting data); the "Apps" uninstaller (`desktop/shell/settings/app_uninstall.*`)
  removes via apt, refuses protected system packages and removals that would take many other packages with them (`isProtected`).
* Updates: system updates = `apt-get update` / `apt-get upgrade` (helper `apt-update`, `apt-upgrade`; `--force-confold`
  keeps local configuration); Store/ScrewAppFS updates are per app with signature + version checks.
* Progress and errors: every helper op streams the tool output and finishes with a one-line `finish(op, rc, message)`;
  the UI shows it (nothing is reported as installed unless the exit code was 0).
* Repositories: only `noble`, `noble-updates`, `noble-security` (`main universe`) in the image. Package sets that need
  another repository (VS Code) add their own signed `.sources` file at the user's request.

## Safety properties (unchanged in 0.8, relied upon)
* The GUI never runs as root; privileged steps are fixed operations in `screw-admin-helper` (no shell, argument-checked,
  audited, `--simulate` mode used by the tests).
* Downloaded files are inspected without executing them (`linuxpkg::inspect`), staged, and only then handed to apt.
* ScrewAppFS packages are validated (layout, manifest, id/version) and signature-checked for Store installs.

## Gaps (honest list)
* No single "all updates" view merging apt updates and Store updates; they are separate pages.
* Flatpak and snap are not installed in the ISO, so those file types report "tool missing" instead of installing.
* Dependency *display* for Store apps is limited to `.screwapp`/OS component ids; apt dependency trees are shown only
  for `.deb` inspection.
* The helper's apt operations are tested with `--simulate`, not against a live archive transaction in this sandbox.

## Ubuntu APT in the Play Store (`pkgd/`)

The Play Store's first page, **Ubuntu Apps**, is backed by the Ubuntu 24.04 (noble) repositories already configured on the machine. Nothing is mocked: it reads the real APT database and runs the real `apt-get`.

| Part | Runs as | What it does |
|---|---|---|
| `pkgd/core` (`screw_pkg_core`) | the user (inside `screw-store`) | libapt-pkg, read-only, no lock. Application list from Ubuntu's AppStream (DEP-11) metadata, search by name/summary, the eight categories, details (version, download/installed size, origin), updates. Computes install/remove/upgrade **plans** in memory (dependencies included) and a SHA-256 of the transaction. |
| `pkgd/service` (`screw-pkgd`) | root, system D-Bus `org.screwos.PackageManager` | D-Bus-activated, exits after 60 s idle. Validates names, asks polkit (`org.screwos.packagemanager.modify`, `auth_admin_keep`) about the *calling bus name*, recomputes the plan itself and refuses on any hash mismatch, allows one operation at a time (`Busy`), then runs a fixed `apt-get` argv (`install -- name=version`, `remove`, `install --only-upgrade`, `upgrade`, `update`) with a minimal environment. Signature checks are forced on (`AllowUnauthenticated=false`, `AllowInsecureRepositories=false`). Progress comes from `APT::Status-Fd`; every request and result is logged to `/var/log/screw/pkgd.log`. |
| `pkgd/client` | the user | D-Bus proxy used by the UI (`Started/Progress/Log/Finished` signals). |
| `store/app/pages_apt.*` | the user | The page: Available / Installed / Updates, category chips, search, details, a confirmation dialog listing every package to be installed, updated or removed, download and install progress, "Refresh package lists", "Update all". |

Safety rules enforced in code (and tested):

* The GUI never runs as root and never builds a command line; the service only accepts `op` from a fixed set, Debian-policy package names and a 64-hex plan hash.
* Only packages whose candidate comes from an `Origin: Ubuntu` archive (`noble*`, main/restricted/universe/multiverse) can be installed or updated; PPAs and other sources are never added or offered.
* Base-system packages (essential/important/required priority and the protected list: `apt`, `dpkg`, `systemd*`, `screw*`, `polkit*`, `qt6-*`, ...) cannot be removed, nor can an operation that would remove one as a side effect. Installs and updates never remove anything.
* Authorisation is checked before the plan is recomputed; there is no "skip authentication" switch in the shipped binary (tests inject their own `Authorizer`).

Known limits: icons come from the AppStream icon cache when it exists (Ubuntu's icon tarballs are not downloaded by default), otherwise a letter tile is drawn; an operation cannot be cancelled once apt-get started (interrupting dpkg is unsafe); apps without AppStream metadata (command-line tools, libraries) are not listed, except through "Updates", which shows every upgradable package.
