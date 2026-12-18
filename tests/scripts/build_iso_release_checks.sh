#!/usr/bin/env bash
# Regression: build-iso.sh must write md5sum.txt (casper-md5check), verify it, and silence the stock Ubuntu MOTD.
S="$(cd "$(dirname "$0")/../.." && pwd)/scripts/build-iso.sh"; fail=0
grep -q 'md5sum.txt' "$S" && grep -q "/md5sum.txt; do" "$S" || { echo "FAIL: md5sum.txt not generated/verified"; fail=1; }
grep -q 'chmod -x /etc/update-motd.d' "$S" || { echo "FAIL: stock MOTD not disabled"; fail=1; }
[ $fail = 0 ] && echo PASS; exit $fail
