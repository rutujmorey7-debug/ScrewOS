# Source me. Starts a virtual X display (Xvfb) and the REAL labwc compositor on it (wlroots x11 backend, software renderer).
# Screenshots are taken of that display with ImageMagick `import`, i.e. real compositor output, not widget renders.
export XDG_RUNTIME_DIR=/tmp/rt-audit; mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
export DISPLAY=:98 WAYLAND_DISPLAY=wayland-0
export AUDIT_W=${AUDIT_W:-1920} AUDIT_H=${AUDIT_H:-1080}
audit_start() {
  audit_stop
  Xvfb :98 -screen 0 ${AUDIT_W}x${AUDIT_H}x24 >/tmp/audit-xvfb.log 2>&1 & sleep 1.5
  export DISPLAY=:98
  WLR_BACKENDS=x11 WLR_RENDERER=pixman WLR_NO_HARDWARE_CURSORS=1 labwc >/tmp/audit-labwc.log 2>&1 & sleep 3
  export WAYLAND_DISPLAY=wayland-0
  wlr-randr --output X11-1 --custom-mode ${AUDIT_W}x${AUDIT_H} >/dev/null 2>&1; sleep 1.5
}
audit_stop() { pkill -x screw-shell 2>/dev/null; pkill -x labwc 2>/dev/null; pkill -x Xvfb 2>/dev/null; sleep 0.5; rm -rf "$XDG_RUNTIME_DIR"/wayland-0* 2>/dev/null; true; }
audit_shot() { sleep "${2:-1.5}"; import -display :98 -window root "$1"; }
