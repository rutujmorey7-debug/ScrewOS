# SCREW OS 2 – Phase 2: Linux Package Installer / Application Launcher

`screw-pkg-installer FILE` (and `--launcher` for the "Linux Application Launcher" entry) identifies a file **by content**, shows what it is
(name, version, architecture, maintainer, dependencies, SHA-256, location, size), lists warnings and blockers, and offers only the actions
that can work. Every action asks for confirmation (Cancel is the default button). Nothing is ever run automatically.

| Format | Detection | Info | Action |
|---|---|---|---|
| .deb | ar magic `debian-binary` | dpkg-deb fields, maintainer scripts, arch, already-installed version | `deb-install` via pkexec helper (staged copy, `apt-get install`) |
| AppImage | ELF + type-1/2 magic or .AppImage | ELF arch/bits | copy to ~/Applications, launcher entry, optional "Run once" |
| Flatpak .flatpakref/.flatpak | magic/extension | name, branch, URL, http warning | `flatpak install --user` (needs flatpak) |
| Snap | squashfs magic + .snap | snap.yaml, classic/devmode warning | `snap-install --dangerous` via helper (needs snapd) |
| tar.gz/xz/bz2/zst source | compression magic + name | entries, build system hint | extract to a NEW folder; hostile archives refused; never builds |
| ELF | `\x7fELF` | arch/bits/type, wrong-arch blocker | Run (after confirm), add to launcher |

Security: the helper copies the file into a root-owned staging folder (no TOCTOU), requires absolute paths without `..`, no symlinks,
correct magic, and that the caller owns the file or it is world-readable; every request is audited. Launcher paths with `" $ \` \ %` are
refused rather than escaped. Tarballs with absolute/`..` paths, escaping links or device files are refused before extraction.

Not verified: real `.deb` installation through pkexec (no Polkit agent in the sandbox; the helper's `deb-install` is tested in simulate mode),
Flatpak and Snap installs (neither tool is installed here), icon/name extraction from inside AppImages (the file name is used), and the
window uses the default widget style (the Fluent/dark theme is not applied to this standalone app yet).
