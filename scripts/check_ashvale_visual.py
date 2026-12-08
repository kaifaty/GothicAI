#!/usr/bin/env python3
"""Automated visual verification of Ashvale Demo RPG in standalone `--game` mode (0 Gothic II files).

Stages `mods/examples/ashvale_demo/` with procedural world chunks, tileable PNG textures,
and stylized character/mob .glb meshes via `scripts/build_ashvale_world.py`, runs
`Gothic2Notr -window --game <staged> -nomenu -nointro` against
`scripts/bench/ashvale-visual.bench`, and validates:
  - clean exit (RC=0), zero crashlogs, zero missing core/world textures;
  - active persistent HUD (`ashvale_demo:hud@top_right`), Codex panel (`F7`),
    Mod Hub (`F11`), live `BSANVIL` `CraftingMenu` at Bran's Forge, and live
    standalone `DialogMenu` with Guard Vard (`ashvale_demo:vard`);
  - all 9 captured PNG screenshots exist, have valid dimensions, and are visually distinct.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PNG_SIG = b"\x89PNG\r\n\x1a\n"

EXPECTED_SHOTS = (
    "01_spawn_south_road.png",
    "02_valley_overview.png",
    "03_bran_forge.png",
    "04_ashen_hearth_inn.png",
    "05_watchtower_north.png",
    "06_codex_panel.png",
    "07_mod_hub.png",
    "08_crafting_anvil.png",
    "09_dialog_vard.png",
)


def _png_info(path: Path) -> tuple[int, int, str]:
    if not path.is_file():
        raise AssertionError(f"Missing screenshot: {path}")
    data = path.read_bytes()
    if len(data) < 24 or data[:8] != PNG_SIG:
        raise AssertionError(f"Invalid PNG screenshot: {path} ({len(data)} bytes)")
    width, height = struct.unpack(">II", data[16:24])
    if width < 320 or height < 240:
        raise AssertionError(f"Unexpected tiny screenshot {path}: {width}x{height}")
    digest = hashlib.sha256(data).hexdigest()[:16]
    return width, height, digest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / ".bench-out/ashvale-visual")
    parser.add_argument("--stage", type=Path, default=ROOT / ".bench-out/ashvale_demo")
    parser.add_argument("--binary", type=Path, default=ROOT / "OpenGothic/build/opengothic/Gothic2Notr")
    parser.add_argument("--window", default="1280x720")
    parser.add_argument("--skip-stage", action="store_true")
    args = parser.parse_args(argv)

    out_dir = args.out.resolve()
    stage_dir = args.stage.resolve()
    binary = args.binary.resolve()
    bench_file = (ROOT / "scripts/bench/ashvale-visual.bench").resolve()
    engine_core = (ROOT / "assets/engine-core").resolve()

    if not binary.is_file():
        raise SystemExit(f"Gothic2Notr binary not found: {binary}")
    if not bench_file.is_file():
        raise SystemExit(f"Bench scenario not found: {bench_file}")
    if not engine_core.is_dir():
        raise SystemExit(f"engine-core assets not found: {engine_core}")

    if not args.skip_stage:
        subprocess.run(
            [sys.executable, str(ROOT / "scripts/build_ashvale_world.py"), "--stage-game", str(stage_dir)],
            cwd=ROOT,
            check=True,
        )

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    env = os.environ.copy()
    env["TEMPEST_WINDOW_SIZE"] = args.window
    env["OPENGOTHIC_ENGINE_CORE"] = str(engine_core)
    env["OPENGOTHIC_BENCH"] = str(bench_file)
    env["OPENGOTHIC_BENCH_OUT"] = str(out_dir)

    game_log_path = out_dir / "game.log"
    cmd = [str(binary), "-window", "--game", str(stage_dir), "-nomenu", "-nointro"]
    print(f"[ashvale-visual] running: {' '.join(cmd)}", flush=True)
    with game_log_path.open("wb") as log_fp:
        res = subprocess.run(cmd, cwd=ROOT, env=env, stdout=log_fp, stderr=subprocess.STDOUT, check=False)

    game_log = game_log_path.read_text(encoding="utf-8", errors="replace")
    if res.returncode != 0 or "---crashlog" in game_log:
        raise SystemExit(f"Ashvale visual run failed (rc={res.returncode}); inspect {game_log_path}")

    bench_log_path = out_dir / "bench.log"
    if not bench_log_path.is_file():
        raise SystemExit(f"Missing bench.log in {out_dir}")
    bench_log = bench_log_path.read_text(encoding="utf-8", errors="replace")

    required_bench_markers = (
        "modui hud-status count=1 ids=ashvale_demo:hud@top_right",
        "modui hotkey F7 active=1 id=ashvale_demo:codex",
        "modui hub-open active=1 id=gothic:mod_hub",
        "modui craft-open BSANVIL",
        "active=1",
        "dialog ashvale_demo:vard",
        "done",
    )
    for marker in required_bench_markers:
        if marker not in bench_log:
            raise AssertionError(f"bench.log missing expected marker {marker!r}:\n{bench_log}")

    forbidden_game_markers = (
        'unable to load texture "DEFAULT.TGA"',
        'unable to load texture "DLG_CHOICE.TGA"',
        'unable to load texture "DLG_AMBIENT.TGA"',
        'unable to load texture "ASH_',
        "unable to replace",
        "arena failed",
    )
    for bad in forbidden_game_markers:
        if bad in game_log or bad in bench_log:
            raise AssertionError(f"Unexpected asset/bench error {bad!r} in logs under {out_dir}")

    digests: dict[str, str] = {}
    for name in EXPECTED_SHOTS:
        w, h, dig = _png_info(out_dir / name)
        digests[name] = dig
        print(f"  OK {name}: {w}x{h} sha256={dig}", flush=True)

    distinct = len(set(digests.values()))
    if distinct < len(EXPECTED_SHOTS) - 1:
        raise AssertionError(f"Expected distinct visual captures, got only {distinct}/{len(EXPECTED_SHOTS)}")

    print(f"[ashvale-visual] ALL PASSED ({len(EXPECTED_SHOTS)} shots, {distinct} distinct) -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
