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
rm -rf "$R" "$G"
[ $fails = 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; exit 1; }
