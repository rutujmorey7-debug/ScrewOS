#!/bin/sh
# Double-clicking a file in the Explorer must hand it to xdg-open (fake one here); a missing opener must not crash.
set -eu
EXE="$1"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir "$T/bin" "$T/docs"
printf 'hello' > "$T/docs/report.docx"
printf '#!/bin/sh\necho "$@" > "%s/opened.txt"\n' "$T" > "$T/bin/xdg-open"; chmod +x "$T/bin/xdg-open"
PATH="$T/bin:$PATH" QT_QPA_PLATFORM=offscreen "$EXE" --smoke-open "$T/docs" >/dev/null
grep -q "report.docx" "$T/opened.txt" || { echo "FAIL: xdg-open was not called with the file"; exit 1; }
# unreadable-opener case: PATH without any opener must still exit cleanly
rm -f "$T/opened.txt"
PATH="/nonexistent" QT_QPA_PLATFORM=offscreen "$EXE" --smoke-open "$T/docs" >/dev/null || { echo "FAIL: crashed without an opener"; exit 1; }
echo "explorer open-file ok"
