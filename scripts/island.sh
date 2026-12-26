#!/usr/bin/env bash
# One acceptance run on Ryzen (Linux, with automatic fallback to Windows ryzen-win), including build, clean launch, evidence and verification.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
ROOT="${RYZEN_SOURCE_ROOT:-$ROOT}"
runner="${RYZEN_RUNNER:-$ROOT/scripts}"
OUT="${1:?usage: scripts/island.sh RESULT_DIRECTORY}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd -P)"
[[ -z "$(ls -A "$OUT")" ]] || { echo 'island: result directory must be empty' >&2; exit 76; }
started=$SECONDS
# Match ryzen.sh so clean and the janitor own the island along with this worktree.
WORKTREE="$(basename "$ROOT")"
if [[ "$ROOT" == */worktrees/*/* ]]; then WORKTREE="$(basename "$(dirname "$ROOT")")"; fi
WORKTREE="${RYZEN_WORKTREE:-$WORKTREE}"
[[ "$WORKTREE" =~ ^[a-zA-Z0-9][a-zA-Z0-9._-]*$ ]] || { echo 'Unsafe worktree name' >&2; exit 76; }
RYZEN_WIN_HOST="${RYZEN_WIN_HOST:-$("$runner/gq" resolve ryzen-win 2>/dev/null || true)}"
if [[ -z "${RYZEN_HOST:-}" ]]; then
  RYZEN_HOST=$("$runner/gq" resolve ryzen 2>/dev/null || "$runner/gq" resolve ryzen-win)
fi
if [[ "$RYZEN_HOST" == "$RYZEN_WIN_HOST" ]] || "$runner/gq" resolve ryzen-win "$RYZEN_HOST" 2>/dev/null; then
  exec python3 "$runner/ryzen_win.py" island "$ROOT" "$WORKTREE" "$OUT" --host "$RYZEN_HOST"
fi
REMOTE="gothic-ai/e2e/$WORKTREE"
if ! remote_parent="$(ssh -T -o BatchMode=yes -o ConnectTimeout=10 "$RYZEN_HOST" 'set -e; mkdir -p ~/gothic-ai/e2e; cd ~/gothic-ai/e2e; pwd -P')"; then
  if [[ -n "$RYZEN_WIN_HOST" ]] && "$runner/gq" resolve ryzen "$RYZEN_HOST" 2>/dev/null && python3 "$runner/ryzen_win.py" resolve-host --requested "$RYZEN_WIN_HOST" --win-host "$RYZEN_WIN_HOST" >/dev/null 2>&1; then
    echo "island: Linux host ryzen unreachable, falling back to $RYZEN_WIN_HOST" >&2
    exec python3 "$runner/ryzen_win.py" island "$ROOT" "$WORKTREE" "$OUT" --host "$RYZEN_WIN_HOST"
  fi
  exit 76
fi
worktree_state="$remote_parent/$WORKTREE"
state="$worktree_state/island"
run="$state/run-$(date -u +%Y%m%dT%H%M%S)-$$"
locked=0
# Keep this worktree source and runtime stable across both queue jobs.
# A nonblocking lock is held by this SSH connection through synchronization, build and capture.
lockdir=$(mktemp -d)
cleanup() {
  if [[ -n "${lockpid:-}" ]]; then
    if [[ "$locked" == 1 ]]; then ssh -T "$RYZEN_HOST" "rm -rf -- '$run'" || true; fi
    exec 8>&-
    wait "$lockpid" || true
  fi
  rm -rf -- "$lockdir"
}
trap cleanup EXIT
trap 'exit 76' INT TERM HUP
mkfifo "$lockdir/input"
ssh -T -o BatchMode=yes -o ConnectTimeout=10 "$RYZEN_HOST" "command -v flock >/dev/null || exit 76; exec 9>'$worktree_state.lock' || exit 76; flock -n 9 || exit 75; mkdir -p '$state/source' || exit 76; echo locked; cat >/dev/null" \
  <"$lockdir/input" >"$lockdir/lock.log" 2>&1 &
lockpid=$!
exec 8>"$lockdir/input"
for ((n=0; n<100; n++)); do
  if [[ -s "$lockdir/lock.log" ]]; then break; fi
  sleep 0.1
done
if ! grep -qx locked "$lockdir/lock.log"; then
  cat "$lockdir/lock.log"
  exec 8>&-
  rc=0
  wait "$lockpid" || rc=$?
  lockpid=''
  [[ "$rc" == 75 ]] && exit 75
  exit 76
fi
locked=1
rsync -a --checksum --no-times --delete \
  --exclude=.git --exclude=build/ --exclude='build-*/' --exclude='cmake-build-*/' \
  --exclude=.venv/ --exclude=venv/ --exclude=__pycache__/ --exclude=.pytest_cache/ \
  --exclude=/.claude/worktrees/ --exclude=/.bench/ --exclude=/.bench-out/ --exclude=/.shorts/ --exclude=/.ryzen/ \
  --exclude=/game/ --exclude=/data/ --exclude=/tts-samples/ --exclude=/site/_build/ \
  "$ROOT/" "$RYZEN_HOST:$state/source/" || exit 76
if [[ "$runner" != "$ROOT/scripts" ]]; then
  rsync -ac "$runner/island-remote.sh" "$runner/ryzen-build.sh" "$RYZEN_HOST:$state/source/scripts/" || exit 76
fi
queue=(--host "$RYZEN_HOST" --class quick --wait-max "${RYZEN_LOCK_WAIT:-900}" --max 30m)
export GQ_OWNER="$WORKTREE"
rc=0
"$runner/gq" run "${queue[@]}" --threads 12 --mem 10G --name island-build -- \
  bash "$state/source/scripts/island-remote.sh" build "$state" "$run" || rc=$?
if [[ "$rc" != 0 ]]; then
  case "$rc" in
    1|75|76) exit "$rc" ;;
    *) exit 76 ;;
  esac
fi
rc=0
"$runner/gq" run "${queue[@]}" --threads 4 --mem 5G --gpu-mem 3G \
  --display --display-shared --archive "$run/output" --name island-acceptance -- \
  bash "$state/source/scripts/island-remote.sh" run "$state" "$run" || rc=$?
[[ "$rc" != 75 ]] || exit 75
# gq archives only output; the large PNG sequence and the temporary HOME are removed by cleanup.
remote_output="$run/output"
if ! ssh -T "$RYZEN_HOST" "test -d '$remote_output'"; then
  remote_output="/mnt/shared/$REMOTE/island/${run##*/}/output"
fi
rsync -a "$RYZEN_HOST:$remote_output/" "$OUT/" || exit 76
[[ "$rc" == 0 || "$rc" == 1 ]] || exit 76
python3 - "$OUT/report.json" "$((SECONDS-started))" <<'PY'
import json, sys
from pathlib import Path
p = Path(sys.argv[1])
report = json.loads(p.read_text())
report['total_seconds'] = int(sys.argv[2])
p.write_text(json.dumps(report, indent=2) + '\n')
PY
python3 "$runner/island_check.py" "$OUT"
