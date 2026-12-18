# screw-aid - the SCREW OS system AI service

`screw-aid` is a background service that holds the language model and the tool layer. It does not need the GUI. The
terminal client (`screw-ai`), the desktop AI window and the future AI cursor are all clients of the same service and the
same permission system.

```
 screw-ai CLI ─┐                       ┌── inference (llama.cpp, one request at a time)
 desktop window ├─ Unix socket ─ screw-aid ── agent loop (strict tool-call parser, step/command limits)
 AI cursor (future) ┘  (SO_PEERCRED)     └── per tool call: fork → drop to the asking user → ToolHost → result
```

## Security model
| Rule | How it is enforced |
|---|---|
| Service is not root | systemd runs it as the `screw-aid` account (`packaging/systemd/screw-aid.service`, `.sysusers`). It keeps only ambient `CAP_SETUID`/`CAP_SETGID`, bounding set limited to those two, `NoNewPrivileges`. |
| Tools never run as root | Each tool call runs in a forked child that switches to the **requesting user's** uid/gid, clears all capabilities (verified with `capget`), sets `no_new_privs`, rlimits (CPU, file size, processes, address space), and is killed after a wall-clock timeout (whole process group). A request for uid 0 is refused in code. |
| The model never picks its permission level | Mode comes from the client's `hello`/`set_mode`, is clamped to `max_mode` in `/etc/screw/aid.conf` (`root` is not accepted at all), and the parser rejects any tool call with an unknown field such as `"mode"`. |
| Policy lives in `ToolHost` | Same code as before (`ai/src/tools.cpp`): path resolution (symlinks, `..`), protected `/boot /media /mnt /proc /sys /dev`, secret files need confirmation, hard-blocked commands (mkfs, dd to devices, bootloader tools, rm of system dirs), no shell for commands, taint after reading untrusted content. |
| Client authorization | Socket mode 0660 group `screw-ai` is the first gate; then the kernel-reported peer uid (`SO_PEERCRED`) must be root, in group `screw-ai`, or in `allowed_uids`. Refusals are logged. |
| Trusted confirmations | The daemon sends `confirm` frames only on the connection that made the request; only `{"op":"confirm","id":N,"allow":..}` from that connection answers them. Timeout, cancel or disconnect = deny. Model output cannot produce a confirmation. |
| Everything is logged | Allowed, refused, confirmed, cancelled and timed-out actions, connects, denied connects and mode changes go to the audit log (`/var/log/screw-ai/audit.log`, one JSON object per line, written by the daemon, never by the tool child). |
| Malformed tool calls | Only `<tool_call>{json}</tool_call>`, one per reply, nothing after it, strict JSON, known tool, exact argument names, string values. Anything else is **not executed**; the model is told why, at most 2 times per request. |
| Loops / excess | Per request: max 6 model steps, 8 tool calls, 3 commands (config), identical repeated calls refused, 300 s total. One AI request at a time service-wide; other clients get "busy". |
| Untrusted data | Tool output and file contents are wrapped as `[tool-result ...]` data blocks that cannot close their own delimiter, and any change after reading untrusted content requires confirmation. |

## Protocol (version 1)
One JSON object per line over `/run/screw-ai/aid.sock`; requests ≤ 64 KiB. Client ops: `hello` (first, with `mode`),
`status`, `tools`, `set_mode`, `chat`, `confirm`, `cancel`, `bye`. Server types: `hello`, `status`, `tools`, `mode`,
`piece`, `notice`, `tool_request`, `confirm`, `tool_result`, `done`, `error`. C++ client: `screw::ai::AidClient`
(`ai/include/screw/ai/aid.h`); the Qt window and the AI cursor will use it too.

## Setup
```
cmake -S . -B build -DSCREW_LLAMA_DIR=/path/to/llama.cpp && cmake --build build && sudo cmake --install build
sudo systemd-sysusers                       # creates account screw-aid and group screw-ai
sudo install -D packaging/systemd/aid.conf /etc/screw/aid.conf   # then edit: model = ...
sudo usermod -aG screw-ai $USER             # log in again
sudo systemctl enable --now screw-aid
screw-ai status
screw-ai ask --mode user "What files are in my Documents folder?"
screw-ai probe-toolcalls --model /path/gemma-3-270m-it-Q8_0.gguf   # measure tool-call reliability (executes nothing)
```
Gemma 3 270M: download the GGUF yourself (or with `screw-ai download`, which requires a pinned SHA-256) and set `model`.

The unit uses `ProtectSystem=strict`; tools can therefore write only under `/home`, `/tmp`, `/var/tmp` even in admin mode.
No network for the service (`RestrictAddressFamilies=AF_UNIX`).

## Verified (built and run in this repository's Linux container, 2026-12-01)
- 14 tests in `tests/test_aid.cpp` against a real socket and real forked tool children as uid 65534: config strictness,
  authorization (incl. unauthorized peer refused + logged), mode clamping, malformed/oversized frames, honest "no model",
  tools run as the asking user (OS permissions apply, root-only file unreadable), read-only mode cannot write, command
  injection (`;`, `$(...)` are inert; command ran as nobody and could not write `/etc`), capabilities of tool = 0,
  allow/deny/cancel confirmations and their audit entries, hung tool killed within the wall time, crashing tool does
  not hurt the daemon, one request at a time, shutdown, stale-socket recovery, refusing to remove a non-socket.
- `tests/test_ai_agent.cpp`: 19 malformed call shapes rejected, loop/budget/step limits, prompt-injection scenario.
- `tests/aid_service_smoke.sh`: the **real `screw-aid` binary with real llama.cpp** started like systemd does
  (unprivileged uid, ambient CAP_SETUID/SETGID only): model load, status, stranger refused, chat path, audit log,
  SIGTERM clean exit with socket removed, `kill -9` then restart, tools executed as another uid with zero capabilities.
- Whole suites pass in debug, GUI and AI trees; ASan/UBSan tree passes (ASan builds skip the address-space rlimit).

## NOT verified / limitations (be honest)
- **Gemma 3 270M has not been run.** The sandbox cannot reach Hugging Face. Only a tiny random-weight GGUF (256-token
  context) was used, so the real-engine tests prove loading, the daemon path and error handling, **not** that the model can
  emit valid tool calls. The scripted-engine tests prove the validator/loop, not model behaviour. Run
  `screw-ai probe-toolcalls` on your machine to measure; a 270M model may often fail to follow the format, in which case
  the validator simply refuses to execute and the model is told why. Constrained decoding (grammar) is not implemented.
- Not run under a real systemd: the unit passes `systemd-analyze verify` except for the missing installed binary, and the
  smoke test reproduces its account/capability setup with `setpriv`, but the unit itself has not been booted here.
- The service holds `CAP_SETUID`: a compromise of the daemon could impersonate any non-root user. Mitigation: no network,
  strict sandboxing, minimal code. Switching to per-user helper processes would remove this and is future work.
- The capability **bounding set** of tools still contains SETUID/SETGID (cannot be dropped without CAP_SETPCAP); with zero
  permitted capabilities and `no_new_privs` it cannot be used.
- Forking from a multi-threaded process: the child only runs ToolHost code; a deadlock would be caught by the wall timeout.
- One intermittent failure of `aid_hungToolIsKilledAndServiceKeepsServing` was seen once in ~12 parallel ASan runs and could
  not be reproduced (diagnostics added); cause unknown.
- Conversations are saved per user under `/var/lib/screw-ai/chats/<uid>/` but there is no resume yet. The desktop AI window and the AI
  cursor are not yet clients; the client library they will use exists and is tested through `screw-ai`.
- The audit log is not tamper-proof against root.

Desktop integration: see [SCREW_DESKTOP_AI.md](SCREW_DESKTOP_AI.md).
