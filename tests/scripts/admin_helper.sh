#!/bin/bash
# Tests screw-admin-helper: allow-list enforcement, audit log, simulated apt runs, VS Code repo key pinning (with a throw-away key).
H="$1"; fails=0
ok() { echo "ok   - $1"; }; bad() { echo "FAIL - $1"; fails=$((fails+1)); }
R=$(mktemp -d); G=$(mktemp -d); chmod 700 "$G"
"$H" list-sets | grep -q '^vscode' && ok "list-sets shows the allow-list" || bad "list-sets"
for args in "bogus" "pkg-install" "pkg-install git extra" "pkg-install nonexistent" "pkg-install git;id" "pkg-install ../etc" "pkg-remove \$(id)" "apt-update now" "--bogus list-sets"; do
  # shellcheck disable=SC2086
  "$H" --simulate --test-root "$R" $args >/dev/null 2>&1 && bad "accepted: $args" || ok "refused: $args"
done
"$H" --simulate --test-root "$R" pkg-install git >"$R/out" 2>&1 && grep -q "git" "$R/out" && ok "simulated install of 'git' runs apt-get -s" || { bad "simulated install"; cat "$R/out"; }
"$H" --simulate --test-root "$R" pkg-install build-essential >/dev/null 2>&1 && ok "simulated install of build-essential" || bad "simulated build-essential"
grep -q "pkg-install git OK" "$R/var/log/screw/admin.log" && grep -q "FAILED" "$R/var/log/screw/admin.log" && ok "audit log has accepted and refused requests" || bad "audit log"
# non-root, non-simulated must refuse (only if we can drop privileges)
if command -v setpriv >/dev/null && setpriv --reuid=65534 --regid=65534 --clear-groups true 2>/dev/null; then
  setpriv --reuid=65534 --regid=65534 --clear-groups "$H" pkg-install git >/dev/null 2>&1 && bad "ran as non-root" || ok "refuses to run without root"
fi
# VS Code repo setup with a throw-away key
export GNUPGHOME="$G"
gpg --batch --quiet --passphrase '' --quick-generate-key "Test Key <t@example.invalid>" rsa2048 sign never 2>/dev/null
FPR=$(gpg --with-colons --fingerprint | awk -F: '/^fpr:/{print $10; exit}'); gpg --armor --export "$FPR" >"$R/key.asc"; unset GNUPGHOME
"$H" --test-root "$R" --key-file "$R/key.asc" --pin 0000000000000000000000000000000000000000 vscode-setup >/dev/null 2>&1 && bad "wrong fingerprint accepted" || ok "wrong key fingerprint refused"
[ ! -e "$R/etc/apt/sources.list.d/vscode.sources" ] && ok "nothing written after refusal" || bad "files written after refusal"
"$H" --test-root "$R" --key-file "$R/key.asc" --pin "$FPR" vscode-setup >/dev/null 2>&1 && ok "matching fingerprint accepted" || bad "matching fingerprint"
grep -q "Signed-By: /usr/share/keyrings/microsoft.gpg" "$R/etc/apt/sources.list.d/vscode.sources" && [ -s "$R/usr/share/keyrings/microsoft.gpg" ] && ok "repository file and keyring written" || bad "repo files"
"$H" --test-root "$R" --key-file /etc/hostname --pin "$FPR" vscode-setup >/dev/null 2>&1 && bad "non-key accepted" || ok "non-key file refused"
"$H" key-file-without-root >/dev/null 2>&1; "$H" --key-file x vscode-setup >/dev/null 2>&1 && bad "test option without test-root" || ok "test options need --test-root"
"$H" --simulate --test-root "$R" wine32-setup >/dev/null 2>&1 && ok "wine32-setup (simulated)" || bad "wine32-setup"
"$H" --simulate --test-root "$R" wine32-setup x >/dev/null 2>&1 && bad "wine32-setup accepted args" || ok "wine32-setup takes no arguments"
"$H" --simulate --test-root "$R" pkg-install wine >/dev/null 2>&1 && ok "simulated install of wine set" || bad "wine set"
# deb-install / snap-install: staging, validation, refusal of look-alikes
D=$(mktemp -d); mkdir -p "$D/pkg/DEBIAN"
printf 'Package: screw-test-pkg\nVersion: 1.0\nArchitecture: all\nMaintainer: t <t@example.invalid>\nDescription: test\n' >"$D/pkg/DEBIAN/control"
dpkg-deb --build "$D/pkg" "$D/good.deb" >/dev/null 2>&1
"$H" --simulate --test-root "$R" deb-install "$D/good.deb" >"$R/out2" 2>&1 && ok "deb-install (simulated) accepts a real .deb" || { bad "deb-install real deb"; cat "$R/out2"; }
[ -z "$(ls "$R/var/lib/screw/staging" 2>/dev/null)" ] && ok "staged copy is removed afterwards" || bad "staging not cleaned"
echo "not a package" >"$D/fake.deb"; ln -s "$D/good.deb" "$D/link.deb"; cp "$D/good.deb" "$D/good.txt"
for f in "$D/fake.deb" "$D/link.deb" "$D/good.txt" "good.deb" "$D/../$(basename "$D")/good.deb" "$D/missing.deb" "/etc"; do
  "$H" --simulate --test-root "$R" deb-install "$f" >/dev/null 2>&1 && bad "deb-install accepted: $f" || ok "deb-install refused: $f"
done
"$H" --simulate --test-root "$R" deb-install >/dev/null 2>&1 && bad "deb-install without path" || ok "deb-install needs exactly one path"
if command -v mksquashfs >/dev/null; then
  mkdir "$D/sq" && echo x >"$D/sq/f" && mksquashfs "$D/sq" "$D/t.snap" -quiet -no-progress >/dev/null 2>&1
  "$H" --simulate --test-root "$R" snap-install "$D/t.snap" >/dev/null 2>&1 && ok "snap-install (simulated) validates a squashfs" || bad "snap-install real squashfs"
  cp "$D/good.deb" "$D/bad.snap"; "$H" --simulate --test-root "$R" snap-install "$D/bad.snap" >/dev/null 2>&1 && bad "deb accepted as snap" || ok "snap-install refuses a non-squashfs"
fi
grep -q "deb-install FAILED refused" "$R/var/log/screw/admin.log" && ok "refusals are audited" || bad "refusal audit"
rm -rf "$D"
rm -rf "$R" "$G"
[ $fails = 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; exit 1; }
