#!/bin/bash
# One real screenshot per registered SCREW OS app: fresh shell on the real compositor, app opened with --open, capture, stop.
# usage: capture_apps.sh OUTDIR     (results appended to OUTDIR/audit.tsv: id<TAB>launched<TAB>file<TAB>note)
OUT=$(realpath "$1"); cd "$(dirname "$0")"; source ./env.sh
SHELLBIN=${SHELLBIN:-$(realpath ../../build/gui/desktop/shell/screw-shell)}
export HOME=/tmp/audit-home; rm -rf $HOME; mkdir -p $HOME
declare -A DIR=( [org.screwos.explorer]=file-manager [org.screwos.settings]=settings [org.screwos.taskmanager]=task-manager
  [org.screwos.appearance]=system-apps [org.screwos.applications]=system-apps [org.screwos.sysinfo]=system-apps [org.screwos.ai]=system-apps
  [org.screwos.notepad]=other-apps [org.screwos.calculator]=other-apps [org.screwos.paint]=other-apps [org.screwos.terminal]=system-apps )
audit_start
launch() { # id
  QT_QPA_PLATFORM=wayland "$SHELLBIN" --open "$1" >/tmp/audit-shell-$1.log 2>&1 & echo $! >/tmp/audit-shell.pid; }
for id in "${!DIR[@]}"; do
  d=${DIR[$id]}; f="$d/${id#org.screwos.}-window.png"
  launch $id; sleep 5
  if kill -0 "$(cat /tmp/audit-shell.pid)" 2>/dev/null; then
    if import -display :98 -window root "$OUT/$f" 2>/dev/null && [ -s "$OUT/$f" ]; then echo -e "$id\tyes\t$f\t" >>"$OUT/audit.tsv"
    else echo -e "$id\tyes\t-\tlaunched but the screenshot could not be written" >>"$OUT/audit.tsv"; fi
  else echo -e "$id\tno\t-\tshell exited: $(tail -1 /tmp/audit-shell-$id.log)" >>"$OUT/audit.tsv"; fi
  kill -TERM "$(cat /tmp/audit-shell.pid)" 2>/dev/null; sleep 1
done
audit_stop
