#!/bin/bash
# Real mount/umount tests for screw-admin-helper using loop devices. Needs root and loop support; otherwise prints SKIPPED (never "passed").
# usage: admin_mount.sh /path/to/screw-admin-helper
H="$1"; fails=0
ok(){ echo "ok   - $1"; }; bad(){ echo "FAIL - $1"; fails=$((fails+1)); }
[ "$(id -u)" = 0 ] || { echo "SKIPPED: needs root"; exit 0; }
L=$(losetup -f 2>/dev/null) || { echo "SKIPPED: no loop devices"; exit 0; }
D=$(mktemp -d); R=$D/root; mkdir -p "$R"
export PKEXEC_UID=0
LOOPS=()
cleanup(){ for m in $(findmnt -rn -o TARGET | grep "^$R/" | sort -r); do umount "$m" 2>/dev/null; done; for l in "${LOOPS[@]}"; do losetup -d "$l" 2>/dev/null; done; rm -rf "$D"; }
trap cleanup EXIT
mkimg(){ truncate -s "$2" "$D/$1.img"; LAST=$(losetup -f --show "$D/$1.img"); LOOPS+=("$LAST"); }  # sets $LAST (no subshell, so cleanup sees it)
run(){ "$H" --test-root "$R" "$@"; }
mounted_at(){ findmnt -rn -o TARGET "$1" 2>/dev/null; }

# ext4 with an awkward label
mkimg ext4 64M; E=$LAST; mkfs.ext4 -q -L 'My Disk!' "$E"
out=$(run mount "$E" 2>&1); rc=$?
MP=$(echo "$out" | sed -n 's/^MOUNTED //p')
[ $rc = 0 ] && [ -n "$MP" ] && ok "ext4 mounts" || { bad "ext4 mount: $out"; }
case "$MP" in "$R"/media/*/My_Disk_) ok "label is sanitised into the folder name";; *) bad "folder name: $MP";; esac
[ "$(mounted_at "$MP")" = "$E" ] || [ -n "$(findmnt -rn "$MP")" ] && ok "device really is mounted" || bad "not in mount table"
findmnt -rn -o OPTIONS "$MP" | grep -q nosuid && findmnt -rn -o OPTIONS "$MP" | grep -q nodev && ok "nosuid,nodev applied" || bad "mount options"
echo hi >"$MP/f.txt" && ok "ext4 is writable (rw default)" || bad "ext4 write"
run mount "$E" >/dev/null 2>&1 && bad "double mount accepted" || ok "mounting an already-mounted device is refused"
run umount "/proc" >/dev/null 2>&1 && bad "umount /proc accepted" || ok "umount outside the drive folder refused"
run umount "$MP/../.." >/dev/null 2>&1 && bad "umount .. accepted" || ok "umount with .. refused"
run umount "$R/media/0/nonexistent" >/dev/null 2>&1 && bad "umount of a non-mount accepted" || ok "umount of a folder that is not a mount is refused"
run umount "$MP" >/dev/null 2>&1 && [ ! -d "$MP" ] && [ -z "$(findmnt -rn "$MP")" ] && ok "umount works and removes the empty folder" || bad "umount"
mount -t ext4 -o ro "$E" "$D/x" 2>/dev/null || { mkdir -p "$D/x"; mount -t ext4 -o ro "$E" "$D/x"; }
[ "$(cat "$D/x/f.txt")" = hi ] && ok "data written through the helper's mount persisted" || bad "data persisted"
umount "$D/x"

# ro request
run mount "$E" ro >"$D/o" 2>&1; MP=$(sed -n 's/^MOUNTED //p' "$D/o")
(echo x >"$MP/g.txt") 2>/dev/null && bad "ro mount is writable" || ok "explicit ro mount is read-only"
run umount "$MP" >/dev/null 2>&1

# system-style protection: a device mounted elsewhere is refused
mount -t ext4 "$E" "$D/x" && { run mount "$E" >/dev/null 2>&1 && bad "device mounted at /x was accepted" || ok "device already mounted elsewhere is refused"; umount "$D/x"; }

# XFS and Btrfs
if command -v mkfs.xfs >/dev/null; then mkimg xfs 320M; X=$LAST; mkfs.xfs -q "$X"; out=$(run mount "$X" 2>&1) && MP=$(echo "$out" | sed -n 's/^MOUNTED //p') && echo y >"$MP/a" && ok "xfs mounts and is writable" && run umount "$MP" >/dev/null 2>&1 || bad "xfs: $out"; else echo "SKIPPED xfs: mkfs.xfs missing"; fi
if command -v mkfs.btrfs >/dev/null; then mkimg btrfs 128M; B=$LAST; mkfs.btrfs -q "$B" >/dev/null; out=$(run mount "$B" 2>&1) && MP=$(echo "$out" | sed -n 's/^MOUNTED //p') && echo y >"$MP/a" && ok "btrfs mounts and is writable" && run umount "$MP" >/dev/null 2>&1 || bad "btrfs: $out"; else echo "SKIPPED btrfs: mkfs.btrfs missing"; fi

# A blank device is never formatted
mkimg blank 32M; Z=$LAST; before=$(sha256sum "$D/blank.img" | cut -d' ' -f1)
run mount "$Z" >"$D/o" 2>&1 && bad "blank device mounted" || ok "device without a filesystem is refused"
grep -q "never formats" "$D/o" && ok "refusal explains that nothing is formatted" || bad "refusal text"
[ "$before" = "$(sha256sum "$D/blank.img" | cut -d' ' -f1)" ] && ok "blank device is byte-for-byte unchanged" || bad "device was modified"

# FAT: works if the kernel has vfat, otherwise fails cleanly and leaves no folder behind
mkimg vfat 64M; V=$LAST; mkfs.vfat -F 32 -n USBSTICK "$V" >/dev/null
out=$(run mount "$V" 2>&1); rc=$?
if [ $rc = 0 ]; then MP=$(echo "$out" | sed -n 's/^MOUNTED //p'); ok "vfat mounts (kernel has vfat)"; run umount "$MP" >/dev/null 2>&1
else ok "vfat failure is clean (kernel here has no vfat): $(echo "$out" | tail -1 | cut -c1-80)"; [ ! -d "$R/media/0/USBSTICK" ] && ok "no leftover mount folder after a failed mount" || bad "leftover folder"; fi

# NTFS: read-only by default, writable only on request (ntfs-3g through fuse needed)
if command -v mkntfs >/dev/null && [ -e /dev/fuse ]; then
  mkimg ntfs 64M; N=$LAST; mkntfs -F -q -L WINDATA "$N" >/dev/null 2>&1
  out=$(run mount "$N" 2>&1); rc=$?
  if [ $rc = 0 ]; then MP=$(echo "$out" | sed -n 's/^MOUNTED //p'); findmnt -rn -o OPTIONS "$MP" | grep -q '\bro\b' && ok "ntfs is mounted read-only by default" || bad "ntfs not ro"; run umount "$MP" >/dev/null 2>&1
    out=$(run mount "$N" rw 2>&1); MP=$(echo "$out" | sed -n 's/^MOUNTED //p'); echo z >"$MP/w" 2>/dev/null && ok "ntfs writable only when rw is requested" || bad "ntfs rw"; run umount "$MP" >/dev/null 2>&1
  else echo "SKIPPED ntfs mount: $(echo "$out" | tail -1 | cut -c1-100)"; fi
else echo "SKIPPED ntfs: mkntfs or /dev/fuse missing"; fi

# not-a-block-device inputs
for d in /etc/passwd /dev/null "/dev/../etc/passwd" "/dev/loop0/../sda" "dev/loop0" "/dev/sda;id" "/dev/zero"; do
  run mount "$d" >/dev/null 2>&1 && bad "accepted $d" || ok "refused: $d"
done
run mount >/dev/null 2>&1 && bad "mount without args" || ok "mount needs a device"
run mount "$E" rwx >/dev/null 2>&1 && bad "bad mode accepted" || ok "mode must be ro or rw"
run --simulate mount "$E" >/dev/null 2>&1; true
"$H" --simulate --test-root "$R" mount "$E" >"$D/o" 2>&1 && grep -q simulated "$D/o" && [ -z "$(findmnt -rn -S "$E")" ] && ok "simulate mode mounts nothing" || bad "simulate"
grep -c "mount" "$R/var/log/screw/admin.log" | grep -qv '^0$' && ok "mount actions are audited" || bad "audit"
[ $fails = 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; exit 1; }
