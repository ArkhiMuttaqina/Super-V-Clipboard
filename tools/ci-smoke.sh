#!/usr/bin/env bash
# End-to-end smoke test of daemon + overlay without a desktop session.
#   tools/ci-smoke.sh [BIN_DIR]        (default: target/release)
# Starts a daemon on a throw-away DB/HOME, seeds 100 text rows and 4 images over
# the real socket, runs the overlay under Xvfb with SUPER_V_SELFTEST_PAGING and
# The daemon socket path is fixed (/tmp/super-v-clipboard.sock): on a machine
# with a live daemon run this inside `unshare -rm` with a tmpfs on /tmp.
# checks that pagination really pages: the list starts below the full history,
# then reaches all 104 rows with "Load more" gone.
set -euo pipefail
bin="$(cd "${1:-target/release}" && pwd)"
work="$(mktemp -d)"
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$work"' EXIT

export HOME="$work/home"; mkdir -p "$HOME"
export SUPER_V_DB="$work/test.db" SUPER_V_IDLE_EXIT_SECONDS=0
export NO_AT_BRIDGE=1 GTK_A11Y=none GDK_BACKEND=x11
unset WAYLAND_DISPLAY
[ -e /tmp/super-v-clipboard.sock ] && { echo "a daemon already owns /tmp/super-v-clipboard.sock" >&2; exit 2; }

run() {
  trap 'kill $(jobs -p) 2>/dev/null || true; rm -f /tmp/super-v-clipboard.sock /tmp/super-v-ui-clip-smoke-*' EXIT
  "$bin/super-v-daemon" >"$work/daemon.log" 2>&1 &
  for _ in $(seq 100); do [ -S /tmp/super-v-clipboard.sock ] && break; sleep 0.1; done
  [ -S /tmp/super-v-clipboard.sock ] || { cat "$work/daemon.log"; echo "daemon did not start" >&2; exit 1; }

  for i in 0 1 2 3; do
    magick -size 1280x720 "plasma:fractal" "/tmp/super-v-ui-clip-smoke-$i.png"
    printf 'x%.0s' $(seq $((i + 1))) >> "/tmp/super-v-ui-clip-smoke-$i.png"
  done
  python3 - <<'PY'
import json, socket
def req(o):
    s = socket.socket(socket.AF_UNIX); s.connect("/tmp/super-v-clipboard.sock")
    s.sendall((json.dumps(o) + "\n").encode()); r = s.makefile().readline(); s.close(); return json.loads(r)
for i in range(100):
    req({"type": "Ingest", "payload": {"mime": "text/plain", "text": f"smoke row {i}"}})
for i in range(4):
    req({"type": "IngestFile", "payload": {"mime": "image/png", "path": f"/tmp/super-v-ui-clip-smoke-{i}.png"}})
page = req({"type": "GetHistory", "payload": {"limit": 10, "offset": 95}})["payload"]
assert len(page) == 9, f"offset paging broke: {len(page)} rows at offset 95 of 104"
print("daemon: seeded 104 rows, offset paging ok")
PY

  SUPER_V_SELFTEST_PAGING=1 "$bin/super-v-ui" >"$work/ui.out" 2>"$work/ui.err" &
  ui=$!
  for _ in $(seq 40); do grep -q 'PAGING step=5' "$work/ui.out" 2>/dev/null && break; sleep 0.5; done
  kill "$ui" 2>/dev/null || true
  cat "$work/ui.out"

  first=$(sed -n 's/^PAGING step=0 rows=\([0-9]*\).*/\1/p' "$work/ui.out")
  last=$(sed -n 's/^PAGING step=5 rows=\([0-9]*\) has_more=\([01]\) load_more_visible=\([01]\).*/\1 \2 \3/p' "$work/ui.out")
  [ -n "$first" ] && [ -n "$last" ] || { cat "$work/ui.err"; echo "overlay produced no PAGING output" >&2; exit 1; }
  [ "$first" -lt 104 ] || { echo "first page already showed everything ($first rows): not paginated" >&2; exit 1; }
  set -- $last
  [ "$1" -eq 104 ] && [ "$2" -eq 0 ] && [ "$3" -eq 0 ] || { echo "scrolling did not load the whole history: rows=$1 has_more=$2 button=$3" >&2; exit 1; }
  echo "smoke ok: first page $first rows -> $1 rows after scrolling"
}

# Own X server + session bus, so no desktop is needed (or touched).
xvfb-run -a --server-args="-screen 0 1280x900x24" dbus-run-session -- bash -c "$(declare -f run); bin='$bin'; work='$work'; run"
