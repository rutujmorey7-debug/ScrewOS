# SCREW OS 2 — Phase 4: Drives and filesystems

**Where:** Settings → System → *Drives and filesystems* (`system.drives`). Privileged work is done by
`screw-admin-helper` ops `mount DEVICE [ro|rw]` and `umount MOUNTPOINT` via pkexec (Polkit action `org.screwos.admin.run`).

## Behaviour
- Drive list comes from `lsblk -J -b`, read when the page opens and after each action (no polling).
  Per volume: name, device, size, filesystem, used/free, mount point, writable or read-only.
- Supported: ext2/3/4, Btrfs, XFS, FAT32 (vfat), exFAT, NTFS. Driver availability is read from `/proc/filesystems`;
  if a driver is missing the page says so (NTFS offers "Install driver…" for ntfs-3g).
- Mount point: `/media/<user>/<label|uuid|device>`, label sanitised; options `nosuid,nodev`; FAT/exFAT owned by the caller.
- NTFS mounts **read-only by default**; read-write only after an explicit checkbox and confirmation dialog.
- Unmount: only under `/media/<user>/`, plain `umount` (no force/lazy), `sync` first, empty folder removed.
- System, boot, live, swap and already-mounted volumes are shown as "In use by the system" with no controls.
- **No format, mkfs or partition operation exists** anywhere (UI or helper). Unknown filesystems are left untouched
  and the page says so. Every operation is audited in `/var/log/screw/admin.log`.

## Verified here
- `tests/scripts/admin_mount.sh`: 33 real loop-device checks (ext4, XFS, Btrfs, NTFS via ntfs-3g; refusals; blank device byte-identical; audit).
- `test_drives`: lsblk parsing (real + synthetic laptop layout), driver matrix, real mount/umount round trip through AdminClient.
- `admin_helper.sh` still passes; `screw-shell --smoke` opens the page; screenshot inspected with real lsblk data.

## Not verified
- FAT32/exFAT mounting (sandbox kernel has no vfat/exfat drivers; only the clean-failure path ran).
- Real pkexec/Polkit prompt; lsblk filesystem/label detection (needs udev, absent here); real USB hot-plug.
- File Explorer sidebar does not yet list mounted drives.
