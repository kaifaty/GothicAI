#!/usr/bin/env bash
# Source on Ryzen before configuring CMake. Keep address-to-line debug information
# and GCC's -O2: -O3 triggers false-positive -Werror=stringop-overflow diagnostics.
RYZEN_CMAKE_FLAGS=(
  '-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O2 -g1 -DNDEBUG'
  '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -g1 -DNDEBUG'
  '-DJIVAT_ENABLE_LTO=ON'
)

ryzen_ccache=
if [[ "${RYZEN_CCACHE:-1}" != 0 ]] && ryzen_ccache=$(command -v ccache); then
  export CCACHE_DIR="${CCACHE_DIR-$HOME/.cache/gothic-ai/ccache}"
  export CCACHE_MAXSIZE=20G
  export CCACHE_BASEDIR="$HOME/gothic-ai"
  export CCACHE_NOHASHDIR=true
  mkdir -p "$CCACHE_DIR"
else
  ryzen_ccache=
fi
RYZEN_CACHE_FLAGS=(
  "-DCMAKE_C_COMPILER_LAUNCHER=$ryzen_ccache"
  "-DCMAKE_CXX_COMPILER_LAUNCHER=$ryzen_ccache"
)
RYZEN_CMAKE_FLAGS+=("${RYZEN_CACHE_FLAGS[@]}")
unset ryzen_ccache

# Only the configure/build pair holds descriptor 7. Children inherit the lock,
# so a surviving compiler still excludes the next user after a lost SSH job.
ryzen_configure() {
  local pool="$HOME/gothic-ai/.build-pool" slot index rc kind=engine preference
  [[ "$1" == -S && "$3" == -B && -n "$4" && -z "${ryzen_slot:-}" ]] || return 76
  [[ "$2" != */storygraph ]] || kind=storygraph
  [[ ! -L "$pool" && ! -e "$pool/.keep" && ! -L "$pool/.keep" ]] || return 76
  mkdir -p "$pool" || return 76
  # Prefer a matching Ninja tree, then an empty slot. Recheck under flock:
  # another job can finish between looking at the stamp and opening the lock.
  preference=$(python3 - "$pool" "$kind" "$2" "${@:5}" <<'PY_ORDER'
import json, sys
from pathlib import Path

pool, kind, source = map(Path, sys.argv[1:4])
key = json.dumps([str(source.resolve()), *sys.argv[4:]])
def rank(index):
    slot = pool / f'slot-{index}'
    build = slot / kind
    stamp = build / '.runner-config'
    try:
        if slot.is_symlink() or build.is_symlink() or stamp.is_symlink() or (slot / '.keep').exists():
            return 3
        if not build.exists():
            return 1
        return 0 if stamp.read_text() == key else 2
    except OSError:
        return 3

print(*sorted((1, 2), key=rank), key)
PY_ORDER
  ) || return 76
  local first second key
  IFS=' ' read -r first second key <<< "$preference"
  for index in "$first" "$second"; do
    slot="$pool/slot-$index"
    [[ ! -L "$slot.lock" ]] || return 76
    exec 7>>"$slot.lock" || return 76
    rc=0
    python3 - "$slot" "$kind" "$key" <<'PY_SLOT' || rc=$?
import fcntl, shutil, sys
from pathlib import Path

try:
    fcntl.flock(7, fcntl.LOCK_EX | fcntl.LOCK_NB)
except BlockingIOError:
    sys.exit(75)
slot = Path(sys.argv[1])
marker = slot / '.runner-slot'
if slot.is_symlink() or (slot / '.keep').exists() or (slot / '.keep').is_symlink() or marker.is_symlink():
    sys.exit(f'Ryzen: protected slot {slot}')
if not slot.exists():
    slot.mkdir()
    marker.write_text('v1')
if not marker.is_file() or marker.read_text() != 'v1':
    sys.exit(f'Ryzen: unmanaged slot {slot}')
build = slot / sys.argv[2]
stamp = build / '.runner-config'
key = sys.argv[3]
if build.is_symlink():
    sys.exit(f'Ryzen: protected build {build}')
if build.exists():
    size = 0
    for path in build.rglob('*'):
        if path.name == '.keep' or path.is_symlink():
            sys.exit(f'Ryzen: protected entry {path}')
        size += path.stat().st_size
    if not stamp.is_file():
        sys.exit(f'Ryzen: unmanaged build {build}')
    if stamp.read_text() != key or size > 16 * 1024**3:
        print(f'Ryzen: recycling {build} ({size} bytes)', file=sys.stderr)
        shutil.rmtree(build)
build.mkdir(exist_ok=True)
stamp.write_text(key)
PY_SLOT
    if [[ "$rc" == 75 ]]; then exec 7>&-; continue; fi
    if [[ "$rc" != 0 ]]; then exec 7>&-; return 76; fi
    ryzen_slot="$slot/$kind"
    ryzen_dest="$4"
    echo "Ryzen: configuring $ryzen_slot for $ryzen_dest" >&2
    cmake -S "$2" -B "$ryzen_slot" "${@:5}" && return 0
    exec 7>&-
    unset ryzen_slot ryzen_dest
    return 76
  done
  echo 'Ryzen: both build slots are busy' >&2
  return 75
}

ryzen_publish() {
  # Jobs may queue for a display after compilation. Publish independent runtime
  # files under the task lock, never a link into a reusable slot.
  python3 - "$ryzen_slot" "$ryzen_dest" "$@" <<'PY_OUTPUT'
import os, shutil, sys, tempfile
from pathlib import Path

build, dest = map(Path, sys.argv[1:3])
def publish(path, name=None):
    out = dest / (name or path.relative_to(build))
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temp:
        os.replace(shutil.copy2(path, temp), out)

targets = set(sys.argv[3:])
if 'content-convert' in targets:
    targets.update(('gothic2-import', 'content-validate.py'))
# These two check targets produce binaries consumed by later teacher jobs.
if 'check-navmemoryteacher' in targets:
    targets.add('gothic-navmemoryteacher-contract')
if 'check-navmemoryteacher-diagnostics' in targets:
    targets.add('gothic-navmemoryteacher-diagnostics')
# Historical navigation baselines use the same pool but the former output directory.
runtime = build / 'jivat'
if not runtime.is_dir():
    runtime = build / 'opengothic'
for path in runtime.glob('*'):
    if path.is_file() and (path.name in targets or '.so' in path.suffixes
                           or not os.access(path, os.X_OK)):
        publish(path)
for name in ('storygraph', 'storygraph-ou', 'raybench', 'libnavsim_stand.so', 'compile_commands.json'):
    path = build / name
    if path.is_file():
        publish(path)
if 'engine-island' in targets:
    shutil.copytree(build / 'island', dest / 'island', dirs_exist_ok=True)
# The body suites archive engine libraries as evidence with each runner.
if dest.parent.name in {'body-api', 'body-headless'}:
    for path in build.rglob('*.a'):
        if path.name != 'libminiz.a' and not {'lib', '_deps'}.intersection(path.relative_to(build).parts):
            publish(path)
# Keep configuration evidence separate from legacy CMake trees.
if (build / 'CMakeCache.txt').is_file():
    publish(build / 'CMakeCache.txt', 'runner-settings.txt')
PY_OUTPUT
}

ryzen_cmake() {
  if [[ "${RYZEN_HOST:-}" == dev-ubuntu ]]; then
    cmake "$@"
    return
  fi
  if [[ "$1" == -S ]]; then
    ryzen_configure "$@"
    return
  fi
  [[ "$1" == --build && -n "${ryzen_slot:-}" && "$2" == "$ryzen_dest" ]] || {
    echo 'Ryzen: configure the matching output before building' >&2
    return 76
  }
  local rc=0
  cmake --build "$ryzen_slot" "${@:3}" && ryzen_publish "${@:3}" || rc=$?
  exec 7>&-
  unset ryzen_slot ryzen_dest
  return "$rc"
}
