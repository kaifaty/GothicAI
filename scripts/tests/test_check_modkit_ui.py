"""Unit tests for scripts/check_modkit_ui.py helper validation."""

from __future__ import annotations

import struct
import sys
from pathlib import Path

import pytest

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import check_modkit_ui


def _write_fake_png(path: Path, width: int, height: int, payload: bytes = b"abcd") -> Path:
    ihdr = struct.pack(">II", width, height) + b"\x08\x02\x00\x00\x00"
    path.write_bytes(check_modkit_ui.PNG_SIG + struct.pack(">I", len(ihdr)) + b"IHDR" + ihdr + payload)
    return path


def test_png_info_accepts_valid_and_rejects_invalid(tmp_path: Path) -> None:
    good = _write_fake_png(tmp_path / "good.png", 1280, 720, b"frame1")
    good2 = _write_fake_png(tmp_path / "good2.png", 1280, 720, b"frame2")
    w1, h1, d1 = check_modkit_ui._png_info(good)
    w2, h2, d2 = check_modkit_ui._png_info(good2)
    assert (w1, h1) == (1280, 720)
    assert (w2, h2) == (1280, 720)
    assert d1 != d2

    tiny = _write_fake_png(tmp_path / "tiny.png", 64, 64)
    with pytest.raises(AssertionError, match="tiny screenshot"):
        check_modkit_ui._png_info(tiny)

    broken = tmp_path / "broken.png"
    broken.write_bytes(b"not-a-png")
    with pytest.raises(AssertionError, match="Invalid PNG"):
        check_modkit_ui._png_info(broken)

    with pytest.raises(AssertionError, match="Missing screenshot"):
        check_modkit_ui._png_info(tmp_path / "missing.png")


def test_max_preview_draws_uses_peak_count() -> None:
    log = (
        "modui craft-open BSANVIL -> active=1 recipes=1 preview_draws=0\n"
        "modui craft-status -> active=1 recipes=1 preview_draws=15\n"
        "modui craft-status -> active=1 recipes=1 preview_draws=39\n"
    )
    assert check_modkit_ui._max_preview_draws(log) == 39
    assert check_modkit_ui._max_preview_draws("no preview lines here") == 0


def test_modkit_ui_bench_scenarios_exist() -> None:
    root = Path(__file__).resolve().parents[2]
    craft = root / "scripts/bench/modkit-crafting-ui.bench"
    mismatch = root / "scripts/bench/modkit-save-mismatch-ui.bench"
    v11 = root / "scripts/bench/modkit-ui-v11.bench"
    assert craft.is_file() and "modui craft-open BSANVIL" in craft.read_text(encoding="utf-8")
    assert mismatch.is_file() and "shot save_mismatch_banner" in mismatch.read_text(encoding="utf-8")
    v11_txt = v11.read_text(encoding="utf-8")
    assert (
        v11.is_file()
        and "shot mod_hub_panels" in v11_txt
        and "shot mod_hub_settings" in v11_txt
        and "shot mod_hub_mods" in v11_txt
        and "modui hotkey F6" in v11_txt
        and "shot mod_panel_v11" in v11_txt
        and "shot mod_panel_v12_tuning" in v11_txt
        and "shot mod_panel_v12_list" in v11_txt
        and "shot mod_hud_v11" in v11_txt
    )
