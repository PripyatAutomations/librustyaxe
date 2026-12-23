#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Non-destructive guard: diagnostic TTL choices and restart sentinel.
set -eu
cd "$(dirname "$0")/.."
python3 - <<'PY'
from pathlib import Path
src = Path("logger.c").read_text()
assert "seconds != 1800" in src
assert "seconds != G_MAXUINT" in src
assert "seconds == G_MAXUINT ? G_MAXINT64" in src
assert "rr_diag_deadline_us == G_MAXINT64 ?" in src
assert "G_MAXUINT : rr_diag_count && remaining > 0" in src
assert "rr_diag_count && rr_diag_deadline_us > g_get_monotonic_time()" in src
assert "strlen(spec) > 2048" in src
assert "rr_diag_name_allowed(name)" in src
print("PASS: 30-minute and process-lifetime logging choices stay protected")
PY
