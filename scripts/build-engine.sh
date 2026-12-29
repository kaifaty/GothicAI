#!/usr/bin/env bash
# Builds the game and adjacent content-convert (Jivat/build/jivat/). Everything it needs is in the repository,
# including libraries in Jivat/lib and sdk/content/native/lib (see Jivat/lib/VENDORED.md).
#
#   scripts/build-engine.sh                 # RelWithDebInfo
#   BUILD_TYPE=Debug scripts/build-engine.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RYZEN_CMAKE_FLAGS=()
builder=cmake
if [[ "$(uname -s)" == Linux ]]; then
  source "$ROOT/scripts/ryzen-build.sh"
  if [[ "${RYZEN_HOST:-}" == dev-ubuntu || "$ROOT" == "$HOME/gothic-ai/"* ]]; then builder=ryzen_cmake; fi
fi
"$builder" -S "$ROOT/Jivat" -B "$ROOT/Jivat/build" -G Ninja -DJIVAT_BUILD_TOOLS=ON -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}" \
  ${RYZEN_CMAKE_FLAGS[@]+"${RYZEN_CMAKE_FLAGS[@]}"}
"$builder" --build "$ROOT/Jivat/build" --target Gothic2Notr content-convert
