"""Unit tests for character_tool.head.head_install."""
from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "character-tool" / "src"))

from character_tool.head import head_install  # noqa: E402


def _make_staged(base: Path, npc: str = "PC_HERO", slug: str = "hero", mat_folder: str = "head") -> Path:
    staged = base / f"staged-{slug}"
    (staged / "characters" / slug).mkdir(parents=True)
    (staged / "materials" / mat_folder).mkdir(parents=True)
    (staged / "characters" / slug / "head.glb").write_bytes(b"glTF")
    (staged / "characters" / slug / "head.face.json").write_text("{}")
    (staged / "characters" / slug / "head.frame.json").write_text("{}")
    (staged / "characters" / slug / "head.groom").write_bytes(b"GRM2")
    (staged / "characters" / "characters.json").write_text(json.dumps({
        npc: {
            "head": f"{slug}/head.glb",
            "face": f"{slug}/head.face.json",
            "groom": f"{slug}/head.groom",
        }
    }))
    prefix = f"OWN_{slug.upper()}_HEAD"
    (staged / "materials" / mat_folder / "skin.dds").write_bytes(b"DDS ")
    (staged / "materials" / mat_folder / "hair_ramp.dds").write_bytes(b"DDS ")
    (staged / "materials" / "materials.json").write_text(json.dumps({
        f"{prefix}_SKIN.TGA": {"albedo": f"{mat_folder}/skin.dds", "skin": True},
        f"{prefix}_STRANDS.TGA": {"albedo": f"{mat_folder}/hair_ramp.dds", "hair": True, "strand": True},
    }))
    return staged


def test_full_install_merges_existing_characters_and_materials(tmp_path: Path) -> None:
    target = tmp_path / "content"
    (target / "characters" / "diego").mkdir(parents=True)
    (target / "characters" / "diego" / "head.glb").write_bytes(b"old")
    (target / "characters" / "characters.json").write_text(json.dumps({
        "PC_THIEF": {"head": "diego/head.glb", "face": "diego/head.face.json"}
    }))
    (target / "materials").mkdir(parents=True)
    (target / "materials" / "materials.json").write_text(json.dumps({
        "OWN_HERO_BODY_MPFB.TGA": {"albedo": "own-hero-body-mpfb/albedo.dds"}
    }))

    staged = _make_staged(tmp_path)
    head_install.install(staged, target)

    chars = json.loads((target / "characters" / "characters.json").read_text())
    assert set(chars) == {"PC_THIEF", "PC_HERO"}
    assert (target / "characters" / "diego" / "head.glb").read_bytes() == b"old"
    assert (target / "characters" / "hero" / "head.glb").read_bytes() == b"glTF"
    assert (target / "characters" / "hero" / "head.groom").read_bytes() == b"GRM2"

    mats = json.loads((target / "materials" / "materials.json").read_text())
    assert "OWN_HERO_BODY_MPFB.TGA" in mats
    assert mats["OWN_HERO_HEAD_SKIN.TGA"]["skin"] is True
    assert (target / "materials" / "head" / "skin.dds").read_bytes() == b"DDS "


def test_characters_only_requires_materials_first(tmp_path: Path) -> None:
    target = tmp_path / "content"
    (target / "materials").mkdir(parents=True)
    (target / "materials" / "materials.json").write_text("{}")
    staged = _make_staged(tmp_path)

    with pytest.raises(SystemExit, match="lacks the head's materials"):
        head_install.install(staged, target, characters_only=True)
    assert not (target / "characters").exists()

    # Once the working set provides the materials, --characters-only installs only characters/
    (target / "materials" / "materials.json").write_text(
        (staged / "materials" / "materials.json").read_text()
    )
    head_install.install(staged, target, characters_only=True)
    assert (target / "characters" / "hero" / "head.glb").is_file()
    assert not (target / "materials" / "head").exists()


def test_dry_run_writes_nothing(tmp_path: Path) -> None:
    target = tmp_path / "content"
    staged = _make_staged(tmp_path, npc="MIL_311_ANDRE", slug="andre", mat_folder="head_andre")
    head_install.install(staged, target, dry=True)
    assert not target.exists()
