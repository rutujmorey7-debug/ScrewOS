# Source after env.sh. Input is injected with xdotool into the real compositor window (X11 backend) – real mouse/keyboard events.
click() { xdotool mousemove "$1" "$2"; sleep 0.2; xdotool click "${3:-1}"; sleep "${4:-0.8}"; }
typeit() { xdotool type --delay 40 -- "$1"; sleep 0.6; }
press() { xdotool key "$@"; sleep 0.8; }
start_shell() { export HOME=/tmp/audit-home; QT_QPA_PLATFORM=wayland "$SHELLBIN" "$@" >/tmp/audit-shell-run.log 2>&1 & SHELL_PID=$!; sleep 5; }
stop_shell() { kill -TERM $SHELL_PID 2>/dev/null; sleep 1; }
