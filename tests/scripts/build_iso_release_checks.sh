#!/usr/bin/env bash
# Regression: build-iso.sh must write md5sum.txt (casper-md5check), verify it, and silence the stock Ubuntu MOTD.
S="$(cd "$(dirname "$0")/../.." && pwd)/scripts/build-iso.sh"; fail=0
grep -q 'md5sum.txt' "$S" && grep -q "/md5sum.txt; do" "$S" || { echo "FAIL: md5sum.txt not generated/verified"; fail=1; }
grep -q 'chmod -x /etc/update-motd.d' "$S" || { echo "FAIL: stock MOTD not disabled"; fail=1; }
# mksquashfs aborts if SOURCE_DATE_EPOCH is combined with explicit timestamp options.
grep -vE '^[[:space:]]*#' "$S" | grep -E -- '(-all-time|-mkfs-time)' >/dev/null && { echo "FAIL: mksquashfs timestamp options conflict with SOURCE_DATE_EPOCH"; fail=1; }
if command -v mksquashfs >/dev/null; then
  d="$(mktemp -d)"; echo x > "$d/f"
  SOURCE_DATE_EPOCH=1700000000 mksquashfs "$d" "$d.sq" -comp xz -noappend -quiet >/dev/null 2>&1 || { echo "FAIL: mksquashfs rejects SOURCE_DATE_EPOCH alone"; fail=1; }
  rm -rf "$d" "$d.sq"
fi
[ $fail = 0 ] && echo PASS; exit $fail
