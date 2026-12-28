#!/usr/bin/env python3
"""Automated visual verification of Modkit in-game UI with PNG screenshots.

Runs three deterministic bench passes via `scripts/bench.sh`:
  1. `modkit-crafting-ui.bench` with `mods/examples` (excluding `faulty_listener`):
     opens CraftingMenu at Harad's anvil with 4x ItMiSwordRaw, verifies 3D preview draws,
     captures `craft_ready.png`, crafts twice (`craft_after_1.png`, `craft_empty.png`),
     asserts inventory counts (2x ember_blade, 0x itmiswordraw), and writes `save_slot_7.sav`.
  2. `modkit-save-mismatch-ui.bench` loading that save with `ember_smithing` disabled:
     verifies the `Missing gameplay packages` log and captures `save_mismatch_banner.png`.
  3. `modkit-ui-v11.bench` with `mods/examples` (excluding `faulty_listener`):
     forges & equips Ember Blade, opens `ember_combat:smith_codex` (v1.1 declarative widget tree +
     3D `item_preview`), captures `mod_panel_v11.png`, closes the panel, verifies persistent
     `ember_combat:ember_hud@top_right`, and captures `mod_hud_v11.png`.

Outputs screenshots and logs into `--out` (default: `.bench-out/modkit-ui`).
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PNG_SIG = b"\x89PNG\r\n\x1a\n"


def _max_preview_draws(bench_log: str) -> int:
    draws = [int(v) for v in re.findall(r"preview_draws=(\d+)", bench_log)]
    return max(draws) if draws else 0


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


def _run_bench(
    scenario: str,
    out_dir: Path,
    extra_env: dict[str, str],
    *,
    host: str,
    window: str,
    no_build: bool,
) -> None:
    env = os.environ.copy()
    env["BENCH_HOST"] = host
    env["TEMPEST_WINDOW_SIZE"] = window
    if no_build:
        env["NO_BUILD"] = "1"
    env.update(extra_env)
    cmd = [str(ROOT / "scripts/bench.sh"), scenario, str(out_dir)]
    print(f"[modkit-ui] running: {' '.join(cmd)}", flush=True)
    res = subprocess.run(cmd, cwd=ROOT, env=env, check=False)
    if res.returncode != 0:
        raise SystemExit(f"bench failed ({res.returncode}): {scenario} -> {out_dir}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / ".bench-out/modkit-ui")
    parser.add_argument("--host", choices=("local", "ryzen", "auto"), default="local")
    parser.add_argument("--window", default="1280x720")
    parser.add_argument("--no-build", action="store_true")
    args = parser.parse_args(argv)

    out_root = args.out.resolve()
    craft_out = out_root / "crafting"
    mismatch_out = out_root / "save-mismatch"
    ui_v11_out = out_root / "ui-v11"
    mods_dir = ROOT / "mods/examples"

    # Pass 1: CraftingMenu 3D preview + craft flow and save
    _run_bench(
        "modkit-crafting-ui",
        craft_out,
        {
            "WORLD": "NEWWORLD.ZEN",
            "JIVAT_MODS": str(mods_dir),
            "JIVAT_MODS_DISABLED": "faulty_listener",
        },
        host=args.host,
        window=args.window,
        no_build=args.no_build,
    )

    craft_game_log = (craft_out / "game.log").read_text(encoding="utf-8", errors="replace")
    craft_bench_log = (craft_out / "bench.log").read_text(encoding="utf-8", errors="replace")

    if not re.search(r"\[modkit\] loaded [45] mod\(s\)", craft_game_log):
        raise AssertionError("Pass 1 game.log missing '[modkit] loaded 4/5 mod(s)'")
    if _max_preview_draws(craft_bench_log) <= 0:
        raise AssertionError(f"Pass 1 did not record 3D preview_draws > 0 in {craft_out / 'bench.log'}")
    if "modui assert-item ember_smithing:ember_blade have=2 want=2" not in craft_bench_log:
        raise AssertionError("Pass 1 missing ember_blade=2 assertion in bench.log")
    if "modui assert-item gothic:itmiswordraw have=0 want=0" not in craft_bench_log:
        raise AssertionError("Pass 1 missing itmiswordraw=0 assertion in bench.log")

    shot_ready = craft_out / "craft_ready.png"
    shot_after_1 = craft_out / "craft_after_1.png"
    shot_empty = craft_out / "craft_empty.png"
    w1, h1, d1 = _png_info(shot_ready)
    w2, h2, d2 = _png_info(shot_after_1)
    w3, h3, d3 = _png_info(shot_empty)
    if len({d1, d2, d3}) < 3:
        raise AssertionError(
            f"Expected 3 visually distinct CraftingMenu screenshots, got digests {d1}, {d2}, {d3}"
        )

    saved_slot = craft_out / "run/world-components/save_slot_7.sav"
    if not saved_slot.is_file():
        raise AssertionError(f"Pass 1 did not produce the save: {saved_slot}")

    inspect_res = subprocess.run(
        [sys.executable, str(ROOT / "scripts/gothic_mod.py"), "inspect-save", str(saved_slot)],
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    if inspect_res.returncode != 0 or "ember_smithing" not in inspect_res.stdout:
        raise AssertionError(
            f"Save inspection failed ({inspect_res.returncode}): {inspect_res.stdout}\n{inspect_res.stderr}"
        )

    # Pass 2: Load the save with ember_smithing disabled -> verify mismatch log & on-screen warning banner
    _run_bench(
        "modkit-save-mismatch-ui",
        mismatch_out,
        {
            "WORLD": "NEWWORLD.ZEN",
            "SAVE": str(saved_slot),
            "JIVAT_MODS": str(mods_dir),
            "JIVAT_MODS_DISABLED": "faulty_listener,ember_smithing,forge_trial,ember_combat",
        },
        host=args.host,
        window=args.window,
        no_build=True,
    )

    mismatch_game_log = (mismatch_out / "game.log").read_text(encoding="utf-8", errors="replace")
    mismatch_bench = (mismatch_out / "bench.log").read_text(encoding="utf-8", errors="replace")
    if mismatch_bench.count("modui reject-load: current session preserved") != 2:
        raise AssertionError("Incompatible quick or regular load replaced or closed the active game")
    for slot in (0, 1):
        copied = mismatch_out / f"run/world-components/save_slot_{slot}.sav"
        if copied.read_bytes() != saved_slot.read_bytes():
            raise AssertionError(f"Incompatible load changed slot {slot}")
    if "Missing gameplay packages:" not in mismatch_game_log:
        raise AssertionError("Pass 2 game.log missing 'Missing gameplay packages:'")
    if "package/ember_smithing" not in mismatch_game_log:
        raise AssertionError("Pass 2 game.log mismatch warning did not mention ember_smithing")

    shot_mismatch = mismatch_out / "save_mismatch_banner.png"
    w4, h4, d4 = _png_info(shot_mismatch)

    # Pass 3: Mod-UI v1.1 declarative panel (cards/bars/badges/3D item_preview) + persistent HUD overlay
    _run_bench(
        "modkit-ui-v11",
        ui_v11_out,
        {
            "WORLD": "NEWWORLD.ZEN",
            "JIVAT_MODS": str(mods_dir),
            "JIVAT_MODS_DISABLED": "faulty_listener",
        },
        host=args.host,
        window=args.window,
        no_build=True,
    )

    v11_bench_log = (ui_v11_out / "bench.log").read_text(encoding="utf-8", errors="replace")
    if _max_preview_draws(v11_bench_log) <= 0:
        raise AssertionError(f"Pass 3 did not record ModPanelMenu 3D preview_draws > 0 in {ui_v11_out / 'bench.log'}")
    if "ember_combat:ember_hud@top_right" not in v11_bench_log:
        raise AssertionError("Pass 3 bench.log missing active 'ember_combat:ember_hud@top_right' HUD widget")

    shot_hub_panels = ui_v11_out / "mod_hub_panels.png"
    shot_hub_settings = ui_v11_out / "mod_hub_settings.png"
    shot_hub_mods = ui_v11_out / "mod_hub_mods.png"
    shot_panel = ui_v11_out / "mod_panel_v11.png"
    shot_tuning = ui_v11_out / "mod_panel_v12_tuning.png"
    shot_list = ui_v11_out / "mod_panel_v12_list.png"
    shot_hud = ui_v11_out / "mod_hud_v11.png"
    wh1, hh1, dh1 = _png_info(shot_hub_panels)
    whs, hhs, dhs = _png_info(shot_hub_settings)
    wh2, hh2, dh2 = _png_info(shot_hub_mods)
    w5, h5, d5 = _png_info(shot_panel)
    w6, h6, d6 = _png_info(shot_tuning)
    w7, h7, d7 = _png_info(shot_list)
    w8, h8, d8 = _png_info(shot_hud)
    if len({dh1, dhs, dh2, d5, d6, d7, d8}) < 7:
        raise AssertionError(
            f"Expected 7 visually distinct Mod-UI Hub/v1.1-v1.4 screenshots, got digests {dh1}, {dhs}, {dh2}, {d5}, {d6}, {d7}, {d8}"
        )

    print("PASS: Modkit visual UI verification")
    print(f"  craft_ready:          {shot_ready} ({w1}x{h1}, sha256:{d1})")
    print(f"  craft_after_1:        {shot_after_1} ({w2}x{h2}, sha256:{d2})")
    print(f"  craft_empty:          {shot_empty} ({w3}x{h3}, sha256:{d3})")
    print(f"  save_mismatch_banner: {shot_mismatch} ({w4}x{h4}, sha256:{d4})")
    print(f"  mod_hub_panels:       {shot_hub_panels} ({wh1}x{hh1}, sha256:{dh1})")
    print(f"  mod_hub_settings:     {shot_hub_settings} ({whs}x{hhs}, sha256:{dhs})")
    print(f"  mod_hub_mods:         {shot_hub_mods} ({wh2}x{hh2}, sha256:{dh2})")
    print(f"  mod_panel_v11:        {shot_panel} ({w5}x{h5}, sha256:{d5})")
    print(f"  mod_panel_v12_tuning: {shot_tuning} ({w6}x{h6}, sha256:{d6})")
    print(f"  mod_panel_v12_list:   {shot_list} ({w7}x{h7}, sha256:{d7})")
    print(f"  mod_hud_v11:          {shot_hud} ({w8}x{h8}, sha256:{d8})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
