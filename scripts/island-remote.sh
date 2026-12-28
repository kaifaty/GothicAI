#!/usr/bin/env bash
# Called only inside the launcher's gq jobs.
set -euo pipefail
action=$1 state=$2 run=$3
source "$state/source/scripts/ryzen-build.sh"
if [[ "$action" == build ]]; then
  export VULKAN_SDK="$HOME/gothic-ai/body-baseline/toolchain/vulkan-1.4.341.0"
  export PATH="$HOME/.local/bin:$VULKAN_SDK/bin:$PATH"
  for tool in cmake ninja gcc g++ glslangValidator python3; do
    command -v "$tool" >/dev/null || { echo "island: missing tool: $tool" >&2; exit 76; }
  done
  ryzen_cmake -S "$state/source/Jivat" -B "$run/runtime" -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    "${RYZEN_CMAKE_FLAGS[@]}" \
    -DCMAKE_CXX_FLAGS="-I$VULKAN_SDK/include" -DCMAKE_EXE_LINKER_FLAGS="-L$VULKAN_SDK/lib" \
    >"$state/configure.log" 2>&1 || { rc=$?; tail -80 "$state/configure.log"; [[ "$rc" != 75 ]] || exit 75; exit 76; }
  ryzen_cmake --build "$run/runtime" --target engine-island gothic-island-program-test --parallel 12 \
    >"$state/build.log" 2>&1 || { tail -80 "$state/build.log"; exit 1; }
  "$run/runtime/jivat/gothic-island-program-test" || exit 1
  exit
fi
[[ "$action" == run ]] || exit 76
for tool in strace ffmpeg xdpyinfo gzip python3; do
  command -v "$tool" >/dev/null || { echo "island: missing tool: $tool" >&2; exit 76; }
done
mkdir -p "$run"/{home,output,frames}
mv "$run/runtime/island" "$run/data"
cp "$state/source/Jivat/island/scripts/route.txt" "$run/route.txt"
export XDG_RUNTIME_DIR="/run/user/$(id -u)"
display='' auth=''
for candidate in "$XDG_RUNTIME_DIR"/.mutter-Xwaylandauth.* "$HOME/.Xauthority"; do
  [[ -r "$candidate" ]] || continue
  for socket in /tmp/.X11-unix/X*; do
    [[ -S "$socket" ]] || continue
    if DISPLAY=":${socket##*/X}" XAUTHORITY="$candidate" xdpyinfo >/dev/null 2>&1; then
      display=":${socket##*/X}" auth="$candidate"
      break 2
    fi
  done
done
[[ -n "$display" ]] || { echo 'island: no usable Xwayland display'; exit 76; }
cp "$auth" "$run/home/Xauthority"
cd "$run"
set +e
# Nothing from the shell's game/model environment reaches the child. The window and GPU use only these paths.
strace -f -yy -s 65535 -o "$run/output/strace.log" \
  -e trace=%file,clone,clone3,fork,vfork \
  /usr/bin/env -i \
  HOME="$run/home" XDG_CONFIG_HOME="$run/home/config" XDG_CACHE_HOME="$run/home/cache" \
  XDG_DATA_HOME="$run/home/data" XDG_STATE_HOME="$run/home/state" \
  DISPLAY="$display" XAUTHORITY="$run/home/Xauthority" XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" \
  VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json \
  VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/nvidia_icd.json \
  JIVAT_CENSUS="$run/output/census.json" \
  "$run/runtime/jivat/engine-island" --data "$run/data" --script "$run/route.txt" \
  --events "$run/output/events.jsonl" --capture "$run/frames" --capture-every 2 --size 1280x720 \
  >"$run/output/program.log" 2>&1
rc=$?
set -e
python3 - "$run/output/report.json" "$run" "$run/runtime/jivat" "$(id -u)" "$rc" <<'PY'
import json, sys
from pathlib import Path
p, root, binary, uid, code = sys.argv[1:]
Path(p).write_text(json.dumps(dict(run_root=root, binary_dir=binary, uid=int(uid), program_exit=int(code)), indent=2)+'\n')
PY
# Shots are written beside frames, then collected without copying the full sequence to the Mac.
for name in beach rocks hill; do
  [[ ! -f "$run/$name.png" ]] || mv "$run/$name.png" "$run/output/"
done
gzip "$run/output/strace.log"
# A failed program may leave no PNGs. Preserve its failure for the checker instead of treating missing video as
# an encoder/stand failure. The report and trace still reach the caller after gq's verified archive move.
if [[ "$rc" != 0 ]]; then exit 1; fi
ffmpeg -hide_banner -loglevel error -framerate 15 -i "$run/frames/frame-%05d.png" \
  -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -r 30 "$run/output/clip.mp4" || exit 76
