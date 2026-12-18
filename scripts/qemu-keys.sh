#!/usr/bin/env bash
# scripts/qemu-keys.sh "text to type" [enter]   - type into the guest via the QEMU monitor
set -e; MON="${SCREW_QEMU_MON:-/tmp/screw-qemu.mon}"; txt="$1"
for ((i=0;i<${#txt};i++)); do c="${txt:$i:1}"; case "$c" in
  " ") k=spc;; "/") k=slash;; "-") k=minus;; ".") k=dot;; "_") k=shift-minus;; "=") k=equal;; "|") k=shift-backslash;; ">") k=shift-dot;; "\$") k=shift-4;; ":") k=shift-semicolon;; "'") k=apostrophe;; "\"") k=shift-apostrophe;; ",") k=comma;; ";") k=semicolon;; "*") k=shift-8;; "(") k=shift-9;; ")") k=shift-0;; "&") k=shift-7;; "<") k=shift-comma;; "~") k=shift-grave_accent;; "#") k=shift-3;; "!") k=shift-1;; "@") k=shift-2;; "%") k=shift-5;; [A-Z]) k="shift-${c,,}";; *) k="$c";; esac
  echo "sendkey $k" | socat - "UNIX-CONNECT:$MON" >/dev/null; sleep "${SCREW_KEY_DELAY:-0.25}"; done
[ "${2:-}" = enter ] && echo "sendkey ret" | socat - "UNIX-CONNECT:$MON" >/dev/null || true
