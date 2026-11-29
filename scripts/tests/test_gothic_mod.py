from __future__ import annotations

import json
import zipfile
import sys
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import gothic_mod

REPO_ROOT = SCRIPTS_DIR.parent


def test_new_validate_and_pack(tmp_path: Path) -> None:
    rc = gothic_mod.main(["new", "sample_craft", "--dir", str(tmp_path)])
    assert rc == 0
    mod_dir = tmp_path / "sample_craft"
    assert (mod_dir / "mod.json").is_file()
    assert (mod_dir / "data" / "items.json").is_file()
    assert (mod_dir / "scripts" / "main.luau").is_file()

    assert gothic_mod.main(["validate", "--python-only", str(tmp_path)]) == 0

    out_zip = tmp_path / "dist" / "sample_craft.zip"
    assert gothic_mod.main(["pack", str(mod_dir), str(out_zip)]) == 0
    assert out_zip.is_file()
    with zipfile.ZipFile(out_zip) as zf:
        names = set(zf.namelist())
        assert "sample_craft/mod.json" in names
        assert "sample_craft/scripts/main.luau" in names


def test_rejects_foreign_namespace(tmp_path: Path) -> None:
    mod_dir = tmp_path / "bad_mod"
    (mod_dir / "data").mkdir(parents=True)
    (mod_dir / "mod.json").write_text(
        json.dumps({"id": "bad_mod", "version": "1.0.0", "data": ["data/items.json"]}),
        encoding="utf-8",
    )
    (mod_dir / "data" / "items.json").write_text(
        json.dumps({"items": [{"id": "other_mod:stolen_sword", "name": "Stolen"}]}),
        encoding="utf-8",
    )
    assert gothic_mod.main(["validate", "--python-only", str(tmp_path)]) != 0


def test_example_mods_validate_static() -> None:
    examples_dir = REPO_ROOT / "mods" / "examples"
    assert examples_dir.is_dir()
    assert gothic_mod.main(["validate", "--python-only", str(examples_dir)]) == 0


def test_sdk_files_exist_and_match_version() -> None:
    luau_defs = (REPO_ROOT / "sdk" / "v1" / "gothic_sdk.d.luau").read_text(encoding="utf-8")
    md_ref = (REPO_ROOT / "sdk" / "v1" / "api-v1.md").read_text(encoding="utf-8")
    assert "v1.0.0" in luau_defs
    assert "world.transaction" in md_ref
    assert "trade.quote" in luau_defs
