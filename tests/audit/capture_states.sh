#!/bin/bash
# Multiple real states: Settings pages, taskbar popups, Explorer menus. Each state = real input events into the real shell, then a screen capture.
# usage: capture_states.sh OUTDIR  (appends to OUTDIR/audit.tsv: state<TAB>ok<TAB>file<TAB>note)
OUT=$(realpath "$1"); cd "$(dirname "$0")"; source ./env.sh; source ./drive.sh
SHELLBIN=${SHELLBIN:-$(realpath ../../build/gui/desktop/shell/screw-shell)}
export HOME=/tmp/audit-home; rm -rf $HOME; mkdir -p $HOME/Documents $HOME/Pictures $HOME/Downloads
printf 'Quarterly notes\nline two\n' >$HOME/Documents/notes.txt; printf '# Readme\n' >$HOME/Documents/README.md
head -c 40960 /dev/urandom >$HOME/Downloads/sample.bin; cp /usr/share/pixmaps/*.png $HOME/Pictures/ 2>/dev/null; echo 'hello' >$HOME/todo.txt
audit_start
PREV=""
rec() { # state file note  -- a state only counts if the screen really changed since the previous capture of the sequence
  import -display :98 -window root "$OUT/$2" 2>/dev/null
  if [ ! -s "$OUT/$2" ]; then echo -e "$1\tno\t-\tcapture failed" >>"$OUT/audit.tsv"
  elif [ -n "$PREV" ] && [ "$(cmp -s "$PREV" "$OUT/$2" && echo same)" = same ]; then rm -f "$OUT/$2"; echo -e "$1\tno\t-\tstate not reached: screen identical to the previous capture" >>"$OUT/audit.tsv"
  else echo -e "$1\tyes\t$2\t$3" >>"$OUT/audit.tsv"; PREV="$OUT/$2"; fi; }
# ---- Settings pages (search box navigates; Ctrl+F is the app's own shortcut) ----
start_shell --open org.screwos.settings
rec settings-home settings/settings-home.png
for p in "Display:display" "Personalization:personalization" "Wi-Fi:network" "Accounts:accounts" "About:about" "Time:time-language" "Apps:apps" "Storage:storage"; do
  q=${p%%:*}; n=${p##*:}
  click 480 73; xdotool key ctrl+a; typeit "$q"; press Return; sleep 1
  rec "settings-$n" "settings/settings-$n.png" "query '$q'"
done
stop_shell
# ---- Taskbar / shell UI ----
PREV=""; start_shell
rec desktop-normal desktop/desktop-normal.png
click 28 1055; rec start-menu taskbar/taskbar-start-menu.png; press Escape
click 77 1055; rec search taskbar/taskbar-search.png; press Escape
click 1768 1055; rec quick-settings taskbar/taskbar-quick-settings.png; press Escape
click 1804 1055; rec notification-center taskbar/taskbar-notification-center.png; press Escape
click 1868 1055; rec calendar taskbar/taskbar-calendar.png; press Escape
click 1731 1055; rec clipboard taskbar/taskbar-clipboard.png; press Escape
stop_shell
# ---- File Manager states ----
PREV=""; start_shell --open org.screwos.explorer
rec explorer-home file-manager/file-manager-home.png "opens in the home folder"
click 250 200 1 0.3; xdotool click --repeat 2 --delay 120 1; sleep 1; rec explorer-documents file-manager/file-manager-listing.png "double-clicked Documents/"
click 250 200 1 0.6; rec explorer-properties file-manager/file-manager-properties-pane.png "selected file: properties shown in the right-hand pane (no separate dialog exists)"
click 250 200 3 1; rec explorer-context-menu file-manager/file-manager-context-menu.png "right-click on a file"
press Escape; stop_shell
# ---- Standalone executables (real Wayland clients, no shell) ----
for spec in "screw-control-center:build/gui/control-center/screw-control-center:system-apps/control-center.png:" "screw-explorer:build/gui/explorer/app/screw-explorer:file-manager/file-manager-standalone.png:" "screw-ai:build/gui/ai/screw-ai:system-apps/screw-ai-standalone.png:" "screw-hello:build/gui/hello/app/screw-hello:system-apps/screw-hello-setup.png:--force"; do
  IFS=: read -r name bin f arg <<<"$spec"; PREV=""
  (cd ../.. && QT_QPA_PLATFORM=wayland "$bin" $arg >/tmp/audit-$name.log 2>&1 & echo $! >/tmp/audit-app.pid); sleep 5
  if kill -0 "$(cat /tmp/audit-app.pid)" 2>/dev/null; then rec "$name" "$f" "standalone"; else echo -e "$name\tno\t-\texited: $(tail -1 /tmp/audit-$name.log)" >>"$OUT/audit.tsv"; fi
  kill -TERM "$(cat /tmp/audit-app.pid)" 2>/dev/null; sleep 1
done
audit_stop
