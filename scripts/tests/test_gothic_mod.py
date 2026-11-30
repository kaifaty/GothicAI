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
    assert "v1.1.0" in luau_defs
    assert "world.transaction" in md_ref
    assert "trade.quote" in luau_defs


def test_pack_deterministic_and_rejects_forbidden_assets(tmp_path: Path) -> None:
    assert gothic_mod.main(["new", "visual_mod", "--dir", str(tmp_path)]) == 0
    mod_dir = tmp_path / "visual_mod"
    (mod_dir / "content" / "meshes").mkdir(parents=True)
    (mod_dir / "content" / "meshes" / "meshes.json").write_text('{"OWN_TEST": {"glb": "test.glb"}}\n', encoding="utf-8")

    out1 = tmp_path / "dist" / "v1.gmod"
    out2 = tmp_path / "dist" / "v2.gmod"
    assert gothic_mod.main(["check", "--python-only", str(mod_dir)]) == 0
    assert gothic_mod.main(["pack", str(mod_dir), str(out1)]) == 0
    assert gothic_mod.main(["pack", str(mod_dir), str(out2)]) == 0
    assert out1.read_bytes() == out2.read_bytes()

    with zipfile.ZipFile(out1) as zf:
        assert "visual_mod/content/meshes/meshes.json" in zf.namelist()

    # Forbidden original Gothic archive format must be rejected.
    (mod_dir / "content" / "stolen.vdf").write_bytes(b"VDF")
    assert gothic_mod.main(["validate", "--python-only", str(mod_dir)]) != 0
    assert gothic_mod.main(["pack", str(mod_dir), str(tmp_path / "bad.gmod")]) != 0


def test_inspect_save_reads_mod_sections(tmp_path: Path, capsys) -> None:
    sav = tmp_path / "save_slot_1.sav"
    with zipfile.ZipFile(sav, "w") as zf:
        zf.writestr("header", gothic_mod.SAVE_TAG + (58).to_bytes(2, "little") + b"\x00\x00")
        zf.writestr(
            "mods/manifest.json",
            json.dumps({"mods": [{"id": "ember_smithing", "version": "1.0.0", "state_schema": 2}]}),
        )
        zf.writestr("mods/state/ember_smithing.json", json.dumps({"blades_forged": 3}))
        zf.writestr("mods/quests.json", json.dumps({"forge_trial:trial_of_embers": {"status": "success"}}))

    assert gothic_mod.main(["inspect-save", "--json", str(sav)]) == 0
    captured = json.loads(capsys.readouterr().out)
    assert captured["version"] == 58
    assert captured["mods"]["mods/state/ember_smithing.json"]["blades_forged"] == 3
    assert "mods/quests.json" in captured["mod_files"]

    assert gothic_mod.main(["inspect-save", str(sav)]) == 0
    text = capsys.readouterr().out
    assert "ember_smithing@1.0.0" in text
