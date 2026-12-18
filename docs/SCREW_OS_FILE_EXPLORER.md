# SCREW OS File Explorer

A native C++17 / Qt 6 file manager with a Windows 11 style layout. It is the `org.screwos.explorer` app of the desktop shell and also
runs alone as `screw-explorer`. All file operations go through the `screw_explorer` backend library (copy, move, trash, delete, rename,
ZIP, Recycle Bin) and never overwrite or delete anything without the rules described below.

## Layout

| Area | What it does |
| --- | --- |
| Tabs | Each tab keeps its own location, history, sort, grouping and view. New: `+`, Ctrl+T; close: x, Ctrl+W; switch: Ctrl+Tab. Closing the last tab closes the window. |
| Navigation bar | Back / Forward / Up / Refresh, breadcrumb address bar (every segment navigates, every chevron lists sub-folders, a long path collapses into "…"), search box. Click the empty part, Ctrl+L, F4 or Alt+D to type a path (completion included). |
| Command bar | New (folder, text document, templates from `~/Templates`), Cut, Copy, Paste, Rename, Share, Delete, Sort and Group, View, Filter, "…" (selection, ZIP, Properties, new window, Terminal, Options), preview-pane toggle. Buttons that do not apply to the current location are hidden or disabled. |
| Sidebar | Home, Gallery, Quick access (pinned folders), This PC (standard folders and every real mounted drive with a usage bar), Network, Linux Files (`/`), Recycle Bin. |
| Content | Details, List, Tiles and Icons (small / medium / large / extra large, slider or Ctrl+wheel). Thumbnails for pictures, a picture peek on folders that contain pictures. |
| Preview pane | `Preview` tab (picture, text, first page of a PDF, ZIP contents, folder summary) and `Details` tab (name, type, size, location, dates, permissions, owner, MIME type, image dimensions, PDF page count, media duration). |
| Status bar | Item count, selection count and size, free space of the folder's volume, icon-size slider, view buttons. |

## Locations

* **Folder** – any readable directory. A folder that cannot be opened keeps you where you were and shows the reason.
* **Home** – Quick access folders and recently opened files.
* **Gallery** – pictures found (up to 3000) in your Pictures folder.
* **This PC** – real mounts only (`QStorageInfo`), named `Local Disk (/mount)`. There are no invented `C:` / `D:` drives.
* **Network** – network file systems that are actually mounted (NFS, SMB/CIFS, SSHFS, WebDAV, GVFS). Empty state explains how to mount.
* **Recycle Bin** – the freedesktop trash (`$XDG_DATA_HOME/Trash`): Restore, Restore all, Empty, Delete permanently.
* **ZIP archives** – opened like folders (never extracted to browse). Extract all / Extract to… / Extract here. ZIP64, multi-disk and encrypted archives are reported as unsupported.
* **Search** – recursive, cancellable, runs on a worker thread.

## File operations

* Run on worker threads with a progress panel (speed, remaining time, Cancel). The panel only appears after half a second.
* Name conflicts are checked first: Replace / Skip / Keep both / Cancel. Copying into the same folder silently makes `name (copy)`.
* Delete moves to the Recycle Bin. If an item cannot be trashed (different file system) you are asked before it is deleted permanently. Shift+Delete and deleting inside the bin always ask.
* Clipboard uses `text/uri-list`, `x-special/gnome-copied-files` and `application/x-kde-cutselection`, so copy/paste works with other file managers.
* Drag and drop: same disk moves, other disk copies, Ctrl copies, Shift moves. Drop on a folder row, a sidebar folder, or the background. Dropping folders on *Quick access* pins them.
* Share: copy path, copy file link, send by email (needs `xdg-email`; only files).
* Properties: General, Details, Security. Folder sizes are measured in the background. The owner can change the nine rwx permission bits (applied with `chmod`).

## Keyboard

Alt+Left/Right/Up, Backspace, F5, Ctrl+L / F4 / Alt+D, Ctrl+E / Ctrl+F (search), Ctrl+T / W / Tab, Ctrl+N (new window), Ctrl+Shift+N (new folder),
Ctrl+C / X / V / A, F2, Delete, Shift+Delete, Enter, Alt+Enter (Properties), Alt+P (preview pane), Ctrl+Shift+1..7 (view modes).

## Settings

Settings > Apps > **File Explorer**: start location, hidden items, extensions, thumbnails, default view, preview pane, confirm Recycle Bin,
animations, clear recent files. The values live in the desktop settings file under `explorer.*`; open windows follow changes. Standalone
`screw-explorer` keeps them in `~/.config/screw-os/explorer.json`. The desktop's Motion setting also switches the Explorer's animations off.

## Honest limits

* Mica / Acrylic is imitated with layered, tinted surfaces; Qt widgets cannot blur what is behind a window, and there are no real drop shadows.
* The context-menu fade uses window opacity, which some Wayland compositors ignore (the menu then just appears).
* Group headers appear in Details only; icon views keep the group order without header rows.
* Only ZIP is browsable. Other archives open with their default app. No thumbnails for non-image documents.
* PDF preview needs `pdftoppm`; PDF page count needs `pdfinfo`; media duration needs `ffprobe`. Without them that part is simply absent.
* Restoring an item whose original name is taken reports the conflict instead of renaming silently.

## Tests

`test_explorer_zip_trash` (backend: Recycle Bin, ZIP read/write, hostile archives) and `test_explorer_ui` (19 tests on real temp files:
navigation, tabs, sorting/grouping/filter, new/rename, copy/cut/paste with conflicts, Recycle Bin round trip, ZIP, search, drag and drop,
sidebar pins, preview/details, properties, menus, thumbnails, 3000-item folder).
