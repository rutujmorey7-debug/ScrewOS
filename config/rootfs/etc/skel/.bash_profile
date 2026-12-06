# Start the SCREW OS desktop on the first console (tty1) unless recovery/text mode was requested.
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ "$(tty)" = "/dev/tty1" ] && ! grep -qw 'screw.recovery=1' /proc/cmdline; then
  export XDG_SESSION_TYPE=wayland QT_QPA_PLATFORM=wayland WLR_RENDERER_ALLOW_SOFTWARE=1 XKB_DEFAULT_LAYOUT=us
  exec labwc -s 'sh -c "command -v lxqt-policykit-agent >/dev/null && lxqt-policykit-agent & screw-shell; labwc -e"' > "$HOME/.labwc.log" 2>&1
fi
[ -f ~/.bashrc ] && . ~/.bashrc
