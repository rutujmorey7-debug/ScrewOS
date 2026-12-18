#!/bin/bash
# Integration test for screw-hello-helper against a scratch root (needs root + useradd/chpasswd).
# usage: hello_helper.sh /path/to/screw-hello-helper
H="$1"; fails=0
[ "$(id -u)" = 0 ] || { echo "SKIP: needs root"; exit 77; }
mkroot() {
  R=$(mktemp -d); mkdir -p "$R"/etc/skel "$R"/home "$R"/var/lib "$R"/usr
  printf 'root:x:0:0:root:/root:/bin/bash\nscrew-hello:x:998:998::/var/lib/screw-hello:/bin/bash\nnobody:x:65534:65534::/nonexistent:/usr/sbin/nologin\n' >"$R/etc/passwd"
  printf 'root:x:0:\nsudo:x:27:\naudio:x:29:\nscrew-hello:x:998:\n' >"$R/etc/group"
  printf 'root:*:19000:0:99999:7:::\n' >"$R/etc/shadow"; printf 'root:*::\n' >"$R/etc/gshadow"
  cp /etc/login.defs "$R/etc/" ; echo "127.0.0.1 localhost" >"$R/etc/hosts"; echo "x" >"$R/etc/skel/.profile"
}
ok() { echo "ok   - $1"; }
bad() { echo "FAIL - $1"; fails=$((fails+1)); }
good_input() { printf 'username=alice\nfullname=Alice Example\nhostname=alice-pc\npassword=Corr3ct-Horse-Battery\nlocale=en_US.UTF-8\ntimezone=UTC\nkeyboard=us\nautologin=0\npref.theme.mode=dark\npref.theme.accent=#0078d4\npref.default.browser=firefox.desktop\n'; }
run() { "$H" --root "$R" apply 2>"$R/err"; }

mkroot
[ "$("$H" --root "$R" status)" = first-boot ] && ok "status first-boot" || bad "status first-boot"
good_input | run && ok "apply succeeds" || { bad "apply succeeds"; cat "$R/err"; }
grep -q '^alice:' "$R/etc/passwd" && ok "user in passwd" || bad "user in passwd"
grep -q '^alice:\$' "$R/etc/shadow" && ok "password hashed in shadow" || bad "password hashed"
grep -q 'Corr3ct' -r "$R/etc" "$R/var" "$R/err" && bad "password leaked" || ok "password not written/logged anywhere"
[ -d "$R/home/alice" ] && ok "home created" || bad "home created"
[ "$(cat "$R/etc/hostname")" = alice-pc ] && ok "hostname" || bad "hostname"
grep -q 'LANG=en_US.UTF-8' "$R/etc/default/locale" && ok "locale" || bad "locale"
[ "$(readlink "$R/etc/localtime")" = /usr/share/zoneinfo/UTC ] && ok "timezone" || bad "timezone"
grep -q 'mode = dark' "$R/home/alice/.config/screw/screw.conf" && ok "prefs ini" || bad "prefs ini"
U=$(awk -F: '$1=="alice"{print $3}' "$R/etc/passwd"); [ "$(stat -c %u "$R/home/alice/.config/screw/screw.conf")" = "$U" ] && [ "$(stat -c %u "$R/home/alice/.config")" = "$U" ] && ok "prefs owned by user" || bad "prefs owner"
grep -q 'text/html=firefox.desktop' "$R/home/alice/.config/mimeapps.list" && ok "default browser" || bad "default browser"
[ ! -e "$R/etc/screw/autologin" ] && ok "autologin off by default" || bad "autologin"
grep -q "^screw-hello:.*nologin" "$R/etc/passwd" && ok "setup account locked to nologin" || bad "setup account nologin"
[ -f "$R/var/lib/screw/hello.done" ] && ok "done marker" || bad "done marker"
[ "$("$H" --root "$R" status)" = done ] && ok "status done" || bad "status done"
good_input | sed 's/alice/bob/' | run && bad "refused after done" || ok "refused after done"
grep -q '^bob:' "$R/etc/passwd" && bad "bob created after done" || ok "no second user after done"
rm -rf "$R"

# rejection cases: nothing may be created
for bad_in in 'username=root' 'username=Al ice' 'username=a;rm' 'username=screw' 'password=short' 'hostname=-bad' 'hostname=a b' 'fullname=A:B' 'timezone=../../etc/passwd' 'locale=en_US;x' 'keyboard=us;ls' 'autologin=2' 'pref.theme.mode=<x>' 'evil.key=1' 'pref.foo.bar=1'; do
  mkroot; k=${bad_in%%=*}
  good_input | grep -v "^$k=" | { cat; echo "$bad_in"; } >"$R/in"
  "$H" --root "$R" apply <"$R/in" 2>/dev/null && bad "accepted: $bad_in" || ok "rejected: $bad_in"
  grep -q '^alice:' "$R/etc/passwd" && bad "user created despite: $bad_in"
  rm -rf "$R"
done

# existing human user -> refuse (migration safety)
mkroot; echo 'old:x:1000:1000::/home/old:/bin/bash' >>"$R/etc/passwd"
[ "$("$H" --root "$R" status)" = done ] && ok "existing user => no wizard" || bad "existing user status"
good_input | run && bad "refused with existing user" || ok "refused with existing user"
rm -rf "$R"

# resume after interrupted run: account created by hello, no done marker
mkroot; good_input | run; rm "$R/var/lib/screw/hello.done"; printf 'alice\n' >"$R/var/lib/screw/hello-user"
good_input | run && ok "resume of own account" || { bad "resume"; cat "$R/err"; }
rm -rf "$R"
# duplicate name not created by hello
mkroot; printf 'alice:x:5000:5000::/home/alice:/usr/sbin/nologin\n' >>"$R/etc/passwd"
good_input | run && bad "duplicate refused" || ok "duplicate name refused"
rm -rf "$R"
[ $fails = 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; exit 1; }
