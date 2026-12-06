#!/usr/bin/env bash
# Installs character likeness verification as a systemd user service on the GPU server.
# Run scripts/deploy-gpu.sh likeness from the repository; uv must be in ~/.local/bin.
# The first start downloads and warms up models. Logs: journalctl --user -u gothic-likeness -f
set -euo pipefail
cd "$(dirname "$0")/.."
UV="${UV:-$HOME/.local/bin/uv}"

"$UV" sync --locked --extra gpu --no-dev --python 3.12

mkdir -p ~/.config/systemd/user
cp deploy/gothic-likeness.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable gothic-likeness.service
systemctl --user restart gothic-likeness.service
echo "started; ready when the log says 'listening on'"
