#!/bin/bash
# Drives the real wizard offscreen against the real helper in a scratch root; then checks the resulting "system".
# usage: hello_wizard_smoke.sh screw-hello screw-hello-helper [screenshot-dir]
WIZ="$1"; HELPER="$2"; OUT="${3:-$(mktemp -d)}"
[ "$(id -u)" = 0 ] || { echo SKIP; exit 77; }
R=$(mktemp -d); mkdir -p "$R"/etc/skel "$R"/home "$R"/var/lib
printf 'root:x:0:0:root:/root:/bin/bash\nscrew-hello:x:998:998::/var/lib/screw-hello:/bin/bash\n' >"$R/etc/passwd"
printf 'root:x:0:\nsudo:x:27:\nscrew-hello:x:998:\n' >"$R/etc/group"
printf 'root:*:19000:0:99999:7:::\n' >"$R/etc/shadow"; printf 'root:*::\n' >"$R/etc/gshadow"
cp /etc/login.defs "$R/etc/"; echo "127.0.0.1 localhost" >"$R/etc/hosts"
W=$(mktemp); printf '#!/bin/sh\nexec "%s" --root "%s" "$@"\n' "$HELPER" "$R" >"$W"; chmod +x "$W"
QT_QPA_PLATFORM=offscreen SCREW_HELLO_HELPER="$W" "$WIZ" --smoke "$OUT" || exit 1
fail=0
chk() { if eval "$2"; then echo "ok   - $1"; else echo "FAIL - $1"; fail=1; fi; }
chk "linux user created" "grep -q '^testuser:' $R/etc/passwd"
chk "password hashed in shadow" "grep -q '^testuser:\\\$6\\\$' $R/etc/shadow"
chk "password not stored in plain text" "! grep -rq 'Corr3ct-Horse' $R"
chk "home directory exists" "[ -d $R/home/testuser ]"
chk "dark theme saved for the user" "grep -q 'mode = dark' $R/home/testuser/.config/screw/screw.conf"
chk "accent saved" "grep -q 'accent = #7a5cff' $R/home/testuser/.config/screw/screw.conf"
chk "hostname written" "[ \"\$(cat $R/etc/hostname)\" = testuser-pc ]"
chk "setup marked done" "[ -f $R/var/lib/screw/hello.done ]"
chk "autologin stays off" "[ ! -e $R/etc/screw/autologin ]"
chk "helper now reports done" "[ \"\$($HELPER --root $R status)\" = done ]"
rm -rf "$R" "$W"
[ $fail = 0 ] && echo "WIZARD E2E PASSED"; exit $fail
