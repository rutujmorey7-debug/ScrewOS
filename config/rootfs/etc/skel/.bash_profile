# Start the SCREW OS desktop on the first console (tty1) unless recovery/text mode was requested.
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ "$(tty)" = "/dev/tty1" ] && ! grep -qw 'screw.recovery=1' /proc/cmdline; then
  export XDG_SESSION_TYPE=wayland QT_QPA_PLATFORM=wayland WLR_RENDERER_ALLOW_SOFTWARE=1
  # Keyboard layout chosen during setup (or later) lives in /etc/default/keyboard.
  XKBLAYOUT=us XKBVARIANT=
  [ -r /etc/default/keyboard ] && . /etc/default/keyboard
  export XKB_DEFAULT_LAYOUT="${XKBLAYOUT:-us}" XKB_DEFAULT_VARIANT="${XKBVARIANT:-}"
  if [ "$(id -un)" = screw-hello ]; then
    # First boot: only the setup assistant runs; no desktop until an account exists.
    exec labwc -s 'sh -c "screw-hello; labwc -e"' > "$HOME/.labwc.log" 2>&1
  fi
  exec labwc -s 'sh -c "command -v lxqt-policykit-agent >/dev/null && lxqt-policykit-agent & screw-shell; labwc -e"' > "$HOME/.labwc.log" 2>&1
fi
[ -f ~/.bashrc ] && . ~/.bashrc
