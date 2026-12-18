#!/usr/bin/env bash
# Regression: the session script must choose the pixman renderer when no GPU render node exists, and keep the
# default (unset) when one does or when the user set WLR_RENDERER. Runs the real skel .bash_profile with a stub labwc.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/dri-none" "$T/dri-gpu" "$T/home"; touch "$T/dri-gpu/renderD128"
printf '#!/bin/sh\necho "R=${WLR_RENDERER-unset}" > "$OUT"\n' > "$T/bin/labwc"; chmod +x "$T/bin/labwc"
run() { # dri-dir [WLR_RENDERER]
  env ${2:+WLR_RENDERER=$2} OUT="$T/out" HOME="$T/home" PATH="$T/bin:$PATH" SCREW_DRI_DIR="$1" \
  bash -c 'tty(){ echo /dev/tty1; }; id(){ echo tester; }; export -f tty id; . "'"$ROOT"'/config/rootfs/etc/skel/.bash_profile"' >/dev/null 2>&1
  cat "$T/out" 2>/dev/null; rm -f "$T/out"; }
fail=0
[ "$(run "$T/dri-none")" = "R=pixman" ] || { echo "FAIL: no render node should select pixman"; fail=1; }
[ "$(run "$T/dri-gpu")" = "R=unset" ] || { echo "FAIL: GPU present must keep the default renderer"; fail=1; }
[ "$(run "$T/dri-none" gles2)" = "R=gles2" ] || { echo "FAIL: explicit WLR_RENDERER must be kept"; fail=1; }
[ $fail = 0 ] && echo PASS; exit $fail
