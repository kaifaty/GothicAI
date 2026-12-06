#!/usr/bin/env bash
# LIKENESS_HOST/LIKENESS_PORT come from GOTHIC_LIKENESS_URL through scripts/deploy-gpu.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
exec .venv/bin/gothic-likeness serve \
  --host "${LIKENESS_HOST:-127.0.0.1}" --port "${LIKENESS_PORT:-47836}" "$@"
