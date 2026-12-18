#!/usr/bin/env bash
# Starts the REAL screw-aid binary (real llama.cpp engine, real GGUF) the way systemd does - an unprivileged account
# with only ambient CAP_SETUID/CAP_SETGID - and talks to it with the real screw-ai client as another user. Checks
# startup, authorization, chat round trip, SIGTERM shutdown, and recovery after kill -9.
# Usage: aid_service_smoke.sh SCREW_AID SCREW_AI MODEL.gguf [SANDBOX_PROBE]
set -u
AID=$1; CLI=$2; MODEL=$3; PROBE=${4:-}
[ "$(id -u)" = 0 ] || { echo "SKIP: needs root to switch accounts"; exit 0; }
command -v setpriv >/dev/null || { echo "SKIP: setpriv missing"; exit 0; }
T=$(mktemp -d /tmp/screw-aid-smoke.XXXXXX); chmod 755 "$T"
DAEMON_UID=65534; USER_UID=12345; STRANGER_UID=4242
mkdir -p "$T/run" "$T/state" "$T/log"; chown $DAEMON_UID "$T/run" "$T/state" "$T/log"; chmod 755 "$T/run"
cp "$AID" "$CLI" "$T/"; cp "$MODEL" "$T/model.gguf"; chmod 755 "$T"/screw-ai* "$T"/screw-aid; chmod 644 "$T/model.gguf"
cat > "$T/aid.conf" <<CONF
socket = $T/run/aid.sock
audit = $T/log/audit.log
chats = $T/state/chats
model = $T/model.gguf
context = 2048
max_tokens = 24
allowed_uids = $USER_UID
CONF
fail() { echo "FAIL: $*"; [ -f "$T/daemon.log" ] && sed 's/^/  daemon: /' "$T/daemon.log"; kill -9 "${PID:-0}" 2>/dev/null; rm -rf "$T"; exit 1; }
as() { local u=$1; shift; setpriv --reuid="$u" --regid="$u" --clear-groups "$@"; }
start() {
  setpriv --reuid=$DAEMON_UID --regid=$DAEMON_UID --clear-groups --inh-caps=+setuid,+setgid --ambient-caps=+setuid,+setgid \
    --bounding-set=-all,+setuid,+setgid "$T/screw-aid" --config "$T/aid.conf" >"$T/daemon.log" 2>&1 &
  PID=$!
  for _ in $(seq 1 100); do grep -q "listening on" "$T/daemon.log" && [ -S "$T/run/aid.sock" ] && return 0; kill -0 $PID 2>/dev/null || return 1; sleep 0.1; done
  return 1
}
chmod_sock() { chmod 666 "$T/run/aid.sock"; }   # stand-in for the screw-ai group ownership systemd gives the socket

"$T/screw-aid" --config "$T/aid.conf" --check-config >/dev/null || fail "--check-config"
start || fail "daemon did not start"; chmod_sock
grep -q "model loaded" "$T/daemon.log" || fail "model was not loaded"
grep -E '^Cap(Amb|Eff):' /proc/$PID/status | tr '\n' ' '; echo "(daemon caps)"
[ "$(awk '/^Uid:/{print $2}' /proc/$PID/status)" = $DAEMON_UID ] || fail "daemon is not the unprivileged account"

OUT=$(as $USER_UID "$T/screw-ai" status --socket "$T/run/aid.sock" 2>&1) || fail "status: $OUT"
echo "$OUT" | grep -q "screw-aid: running" || fail "status output: $OUT"
echo "status ok: $(echo "$OUT" | sed -n 2p)"
OUT=$(as $STRANGER_UID "$T/screw-ai" status --socket "$T/run/aid.sock" 2>&1) && fail "stranger was allowed"
echo "$OUT" | grep -q "not authorized" || fail "stranger message: $OUT"; echo "unauthorized client refused"
OUT=$(as $USER_UID "$T/screw-ai" ask --socket "$T/run/aid.sock" --mode user "Say hello." 2>&1 </dev/null); RC=$?
if [ $RC = 0 ]; then
  echo "chat round trip ok: $(echo "$OUT" | tail -1)"
  [ -n "$(ls "$T/state/chats/$USER_UID" 2>/dev/null)" ] || fail "conversation was not saved"
elif [ "${SCREW_AID_REAL_MODEL:-0}" != 1 ] && echo "$OUT" | grep -q "does not fit in the context window"; then
  # The 256-token-context random-weight test model cannot hold the agent system prompt. That is the engine's honest
  # answer, delivered through the real daemon, real llama.cpp and the real client - it proves the path, not model quality.
  echo "chat path ok (tiny test model: honest context-size error): $(echo "$OUT" | tail -1)"
else
  fail "ask failed: $OUT"
fi
grep -q '"result":"ok"' "$T/log/audit.log" || fail "audit log has no entries"
grep -q '"result":"denied"' "$T/log/audit.log" || fail "audit log missed the denied connection"

if [ -n "$PROBE" ]; then
  cp "$PROBE" "$T/probe"; chmod 755 "$T/probe"
  P=$(setpriv --reuid=$DAEMON_UID --regid=$DAEMON_UID --clear-groups --inh-caps=+setuid,+setgid --ambient-caps=+setuid,+setgid \
        --bounding-set=-all,+setuid,+setgid "$T/probe" $USER_UID 2>&1) || fail "probe: $P"
  echo "$P" | grep -q "^$USER_UID\$" || fail "tool did not run as the requesting user: $P"
  [ "$(echo "$P" | grep -c 'CapEff:.0000000000000000')" = 1 ] || fail "tool process kept capabilities: $P"
  echo "$P" | grep -q "root-request (denied=1)" || fail "root request was not refused: $P"
  echo "sandbox as unprivileged service account ok: tools run as uid $USER_UID with no capabilities"
fi

kill -TERM $PID; for _ in $(seq 1 50); do kill -0 $PID 2>/dev/null || break; sleep 0.1; done
kill -0 $PID 2>/dev/null && fail "daemon ignored SIGTERM"
wait $PID; RC=$?; [ $RC = 0 ] || fail "exit code $RC after SIGTERM"
[ -e "$T/run/aid.sock" ] && fail "socket left behind after clean stop"; echo "clean shutdown ok"

start || fail "restart"; chmod_sock; kill -9 $PID; wait $PID 2>/dev/null
[ -S "$T/run/aid.sock" ] || fail "expected a stale socket after kill -9"
start || fail "daemon did not recover from a stale socket"; chmod_sock
as $USER_UID "$T/screw-ai" status --socket "$T/run/aid.sock" >/dev/null 2>&1 || fail "no service after crash recovery"
echo "crash recovery ok"
kill -TERM $PID; wait $PID 2>/dev/null
rm -rf "$T"; echo "AID SERVICE SMOKE OK"
