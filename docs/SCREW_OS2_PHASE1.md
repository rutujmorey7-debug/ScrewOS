# SCREW OS 2 – Phase 1: foundations

## Implemented
- `screw-admin-helper` (/usr/libexec, pkexec, polkit action `org.screwos.admin.run`, auth_admin_keep): allow-listed package sets only,
  no shell, fixed paths, audit log `/var/log/screw/admin.log`. Ops: pkg-install, pkg-remove, apt-update, vscode-setup, list-sets.
- Settings > Developer: "Developer tools" (real version probes, install/remove with confirmation, live log) and "Visual Studio Code"
  (install via Microsoft's signed apt repo, uninstall, default editor for 19 code extensions, `code` command info, choose folder).
- File Manager right-click: "Open with" (installed apps declaring the file's MIME type, terminal apps excluded), "Always open .x files with",
  file type line, and "Open in Visual Studio Code" (files and folders; shown only when `code` is installed).

## Not verified
- Real VS Code install: packages.microsoft.com is unreachable from the build sandbox. The pinned key fingerprint in the helper was NOT cross-checked
  against Microsoft's published key; verify it before relying on it. VS Code is never shipped in the ISO.
- Explorer "Open in VS Code" was exercised with a stub `code` script, not the real editor.
- `.ts` is mapped to TypeScript (user MIME type); MPEG-TS videos named .ts will open as code.
