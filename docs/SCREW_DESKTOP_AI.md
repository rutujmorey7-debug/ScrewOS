# SCREW AI on the desktop (Phase 6)

The desktop AI is a **client of the screw-aid service** (Phase 5). It owns no model, runs no tools and decides no permissions.
Everything below was built and tested in this repository's Linux container (offscreen Qt, scripted engine); see "Verified" and
"Limitations" at the end.

## Architecture

```
 SCREW AI window ── Task tab = AgentPanel (GUI thread)
        │  queued signals                      ▲ answers (confirm / desktop result)
        ▼                                      │
   AidConnection ── worker QThread ── AidClient ══ /run/screw-ai/aid.sock ══ screw-aid
                                                                   (agent loop, ToolHost, sandbox, audit)
   desktop_* requests ─► DesktopControl ─► DesktopHost (ShellWindow adapter) ─► real windows
                              │
                              └─► AiCursor (overlay) + AiControlBar (Pause / Stop)
```

* `desktop/shell/aid_connection.*` – blocking `AidClient` calls run on one worker thread; the GUI only sees queued signals, so it
  never blocks on the model. `cancel`, `answerConfirm`, `answerDesktop` are thread-safe and callable while a request is running.
  `abort()` shuts the socket down to unblock a waiting read (used on reconnect/exit).
* `desktop/shell/agent_panel.*` – the Task tab: connection status + Reconnect, permission-mode selector, "let the AI operate the
  desktop" switch (off by default), transcript with tool states (`ok` / `REFUSED` / `FAILED`) and errors, Send / Cancel,
  New session, Clear conversation, History (read-only list / view / delete), and the confirmation dialog.
* `desktop/shell/desktop_control.*` – the **only** way the AI touches desktop windows (see below).
* `desktop/shell/ai_cursor.*` – the AI cursor overlay and the control bar.
* `ShellWindow` implements `DesktopHost` (apps from the registry, windows from the window manager) and owns the above.
* The old local-chat tab (own llama.cpp engine in the GUI process) is unchanged and independent; the Task tab never uses it.

## IPC (protocol v1, unchanged shape, additive)

JSON lines over the Unix socket, request ≤ 64 KiB. Phase 6 additions: `hello` may carry `desktop:true` (the client can perform
desktop actions; the daemon replies with the flag it accepted), server frame `desktop_request{id,tool,args}`, client frame
`desktop_result{id,ok,text}`, session ops `new_session`, `clear`, `history`, `view_session`, `delete_session`. A client that did
not announce `desktop` neither sees the desktop tools nor ever receives desktop requests. Replies that are not valid JSON or are
oversized make the client drop the connection and report "not connected" (tested with a fake server).

## Permission flow

1. The model proposes a call in the strict `<tool_call>` format; the daemon parses and validates it against the tool table.
2. The daemon's `ToolHost` decides: allow / needs confirmation / refuse, from the user's mode (ReadOnly, User, Admin; never
   Root; capped by the administrator's `max_mode`) and the taint rule (after reading untrusted content, changes need a
   confirmation). The model can write the word "admin" but cannot change the mode: only the user's `set_mode` request can, and
   the service clamps it (shown in the transcript, tested).
3. If confirmation is needed the daemon sends `confirm`; the panel opens a **non-modal dialog** with the tool, why you are asked
   (the daemon's reason), every argument, the affected path/window/app or "runs a program as your user account", and
   **Approve / Deny / Cancel request**. Deny is the default button; closing the dialog denies. Cancel request ends the whole
   request on the service (no further model steps). An optional tick "allow all desktop actions until this request ends"
   exists for `desktop_*` tools only; files and commands always ask.
4. Approved desktop actions arrive as `desktop_request`; `DesktopControl` performs them (second, local check) and answers with a
   cleaned result. Everything is audited by the daemon (`ai:desktop_*`, confirmed/denied). File and command tools still run only
   inside the daemon's sandbox as the requesting user.

## AI cursor and desktop control

* Visual identity: an orange arrow with an "AI" tag, clearly unlike the system cursor; it appears only while a request is
  running and glides (160 ms) to whatever it acts on. It ignores mouse events (never steals clicks).
* `DesktopControl` is deliberately small. It never synthesizes mouse or keyboard events. Actions: list apps/windows, open a
  registered app (an argument only for Explorer, only an existing absolute directory), focus a window, close a window (the app
  may refuse for unsaved work), click a push button/checkbox whose text matches **exactly** (calls the widget's own `click()`),
  and insert ≤ 4096 characters (no control characters except newline/tab) into the Notepad editor.
* Only **Notepad and Calculator** can be clicked/typed into. Terminal, Task Manager, Settings, Explorer etc. cannot, so the AI
  cannot reach a shell or change settings through the UI; it can use only the audited ToolHost tools.
* **Pause / Resume / Stop**: buttons on the bar above the taskbar, the panel's Pause and Stop buttons, and the global shortcut
  **Ctrl+Alt+Esc** (stop). While paused, or after stop, every action is refused with a message; Stop also cancels the request.
  With no active request every action is refused.

## Conversations

New session keeps the old conversation (read-only in History); Clear deletes the open one on the service; History lists, views
and deletes past conversations (the open one cannot be deleted from the list). Storage is per user, directory 0700, files 0600
(tested). **Resuming a past conversation is not implemented** and the UI says so.

## Performance

No polling: the worker blocks in the socket; GUI work is event-driven. The transcript is capped at ~2000 blocks, the action log
at 200 entries, the cursor animates only while active. The Task tab creates no model or engine in the GUI process.

## Verified (container, 2026-12-02)

* `build/gui` (Qt, offscreen): 40/40 ctest, including the new `test_desktop_ai` (15 tests) and `shell_offscreen_smoke`.
* `build/debug`: 33/33. `build/ai`: 33/33. `build/asan` (ASan+UBSan): 33/33.
* `test_desktop_ai` runs a real `AidServer` with a scripted engine, the real panel/connection/control/cursor, and a fake desktop
  of real widgets. It covers: connect + answer, no daemon, daemon disappearing and reconnecting, garbage and oversized server
  replies, confirmation approve / deny / close-dialog / cancel-request, read-only mode refusal, mode clamping, cursor
  pause/resume/stop, request end, interaction restrictions (Terminal, exact labels, control chars, length, unknown windows,
  app arguments), no desktop requests when not enabled, and session new/history/clear.

## Limitations (honest)

* The model is a **scripted test engine** in all tests. No real Gemma/LLM has been run with this panel; how a real model
  behaves with the tool format is unknown. Not booted under real systemd/Wayland; only offscreen Qt.
* The visual appearance of the Task tab, dialog and cursor was not inspected on a real display; only behaviour is tested.
* Conversation resume is not implemented. Only Notepad and Calculator are controllable. No drag, scroll or keyboard shortcuts.
* File management by the AI is the Phase 5 file tools (daemon sandbox), not the Explorer UI.
* Ctrl+Alt+Esc depends on the compositor not grabbing the combination.
