from __future__ import annotations

import hashlib
import json
import os
import shutil
import struct
import sys
import zipfile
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
    manifest = json.loads((mod_dir / "mod.json").read_text(encoding="utf-8"))
    assert manifest["sdk_api"] == "^4.0"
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
        json.dumps({"id": "bad_mod", "sdk_api": "^4.0", "version": "1.0.0", "data": ["data/items.json"]}),
        encoding="utf-8",
    )
    (mod_dir / "data" / "items.json").write_text(
        json.dumps({"items": [{"id": "other_mod:stolen_sword", "name": "Stolen"}]}),
        encoding="utf-8",
    )
    assert gothic_mod.main(["validate", "--python-only", str(tmp_path)]) != 0


def test_entity_components_in_folder_and_archive(tmp_path: Path) -> None:
    folder = tmp_path / "props"
    (folder / "data").mkdir(parents=True)
    manifest = {"id": "props", "version": "1.0", "sdk_api": "^4.0", "data": ["data/placements.json"]}
    (folder / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
    row = {"kind": "entity", "id": "props:crate", "world_id": "TEST.ZEN", "pos": [0, 0, 0]}
    for parts in ({"model": "BOX", "mass_kg": 18}, {"collision": "BOX", "mass_multiplier": 18}):
        payload = json.dumps({"placements": [{**row, "components": parts}]})
        (folder / "data/placements.json").write_text(payload, encoding="utf-8")
        assert gothic_mod.validate_mod_dir_python(folder)
        archive = tmp_path / "props.gmod"
        with zipfile.ZipFile(archive, "w") as package:
            package.writestr("mod.json", json.dumps(manifest))
            package.writestr("data/placements.json", payload)
        assert gothic_mod.main(["verify", str(archive)]) != 0


def test_example_mods_validate_static() -> None:
    examples_dir = REPO_ROOT / "mods" / "examples"
    assert examples_dir.is_dir()
    assert gothic_mod.main(["validate", "--python-only", str(examples_dir)]) == 0


def test_sdk_files_exist_and_match_version() -> None:
    luau_defs = (REPO_ROOT / "sdk" / "v4" / "gothic_sdk.d.luau").read_text(encoding="utf-8")
    md_ref = (REPO_ROOT / "sdk" / "v4" / "api.md").read_text(encoding="utf-8")
    assert "v4.0.0" in luau_defs
    assert "v4.0.0" in md_ref
    assert "register_setting" in luau_defs
    assert "register_hotkey" in luau_defs
    assert "spawn_npc" in luau_defs
    assert "combat.formula" in luau_defs
    assert "level.up" in luau_defs
    assert "routine.enter" in luau_defs
    assert "dialog.exec" in luau_defs
    assert "declare status:" in luau_defs
    assert "world.transaction" in md_ref
    assert "trade.quote" in luau_defs


def test_sdk_api_compatibility_versions(tmp_path: Path) -> None:
    for idx, ver in enumerate(("4.0", "4.0.0", "^4.0", "^4.0.0")):
        mod_dir = tmp_path / f"ok_{idx}"
        mod_dir.mkdir(parents=True)
        (mod_dir / "mod.json").write_text(
            json.dumps({"id": f"ok_{idx}", "version": "1.0.0", "sdk_api": ver}),
            encoding="utf-8",
        )
        assert gothic_mod.validate_mod_dir_python(mod_dir) == [], f"expected {ver!r} to be accepted"

    for idx, ver in enumerate(("0.9.0", "^1.0", "^2.0", "^3.0", "4.1.0", "10.0.0", "3", "v3.0", "^3.0\n", 3)):
        mod_dir = tmp_path / f"bad_{idx}"
        mod_dir.mkdir(parents=True)
        (mod_dir / "mod.json").write_text(
            json.dumps({"id": f"bad_{idx}", "version": "1.0.0", "sdk_api": ver}),
            encoding="utf-8",
        )
        errs = gothic_mod.validate_mod_dir_python(mod_dir)
        assert errs, f"expected {ver!r} to be rejected"


def test_validate_reports_schema_path_and_type_errors(tmp_path: Path) -> None:
    mod_dir = tmp_path / "broken_schema"
    (mod_dir / "data").mkdir(parents=True)
    (mod_dir / "patches").mkdir(parents=True)
    (mod_dir / "mod.json").write_text(
        json.dumps({
            "id": "broken_schema",
            "version": "1.0.0",
            "sdk_api": "^4.0",
            "data": ["data/items.json"],
            "patches": ["patches/bad.json"],
        }),
        encoding="utf-8",
    )
    (mod_dir / "data" / "items.json").write_text(
        json.dumps({"items": [{"id": "broken_schema:blade", "base_value": "not_an_int"}]}),
        encoding="utf-8",
    )
    (mod_dir / "patches" / "bad.json").write_text(
        json.dumps({"patches": [{"target": "broken_schema:blade", "op": "bogus_op"}]}),
        encoding="utf-8",
    )

    errs = gothic_mod.validate_mod_dir_python(mod_dir)
    assert any("$.items[0].base_value" in e and "integer" in e for e in errs), errs
    assert any("$.patches[0].op" in e and "bogus_op" in e for e in errs), errs
    assert gothic_mod.main(["validate", "--python-only", str(mod_dir)]) != 0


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


def test_prepared_packages(tmp_path: Path) -> None:
    import pytest

    from build_ashvale_world import _SkinnedMeshBuilder, _pack_skinned_glb

    converter = os.environ.get("GOTHIC_CONTENT_CONVERT")
    meadow = os.environ.get("GOTHIC_TEST_MEADOW")
    if not converter or not meadow:
        pytest.skip("set GOTHIC_CONTENT_CONVERT and GOTHIC_TEST_MEADOW to run the compiled package contract")

    def write_json(path: Path, obj: dict) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(obj), encoding="utf-8")

    mods = tmp_path / "mods"
    for package, material, color, duration in (
        ("sample_game", "CLOTH", 0x07E0, 0.5),
        ("mod_a", "RED", 0xF800, 1.0),
        ("mod_b", "BLUE", 0x001F, 1.5),
    ):
        project = tmp_path / "sources" / package
        game = package == "sample_game"
        models = ["HERO", "ALIAS"] if game else ["HERO"]
        distribution = {"profile": "jivat-1", "redistributable": True, "models": [] if game else models}
        manifest = {
            "id": package,
            "version": "1.0.0",
            "sdk_api": "^4.0",
            "kind": "game" if game else "mod",
            "distribution": distribution,
        }
        if game:
            distribution["script_models"] = ["ALIAS", "HERO"]
            manifest["game"] = {"entry_world": "meadow.zen", "player_archetype": "sample_game:hero"}
            manifest["game"]["rules"] = "data/rules.json"
            write_json(project / "data/rules.json", {"rules": {}})
            manifest["data"] = ["data/npcs.json"]
            manifest["scripts"] = ["scripts/main.luau"]
            write_json(project / "data/npcs.json", {
                "npcs": [{"id": "sample_game:hero", "name": "Hero", "model": "HERO.GLB"}],
            })
            (project / "scripts").mkdir()
            (project / "scripts/main.luau").write_text(
                'events.on("sample_game:probe", function(_) log.info("HERO.GLB") end)\n', encoding="utf-8"
            )
            shutil.copytree(meadow, project / "content/worlds/meadow")
        else:
            manifest["dependencies"] = {"sample_game": "1.0.0"}
        write_json(project / "mod.json", manifest)

        meshes = project / "content/meshes"
        mesh = _SkinnedMeshBuilder("Box", 0)
        mesh.add_skinned_box(0, 0.5, 0, duration, 1, 1, 0)
        track = (0, "translation", [0.0, duration], [(0, 0, 0), (0, 0.1, 0)])
        _pack_skinned_glb(
            meshes / "box.glb", [{"name": material}], [mesh], [("root", -1, (0, 0, 0))], [("S_RUN", [track])]
        )
        write_json(meshes / "meshes.json", {name: {"glb": "box.glb"} for name in models})
        (meshes / "unused.glb").write_bytes(b"unreferenced author data")

        # A single opaque 4x4 DXT1 block with a distinct RGB565 colour per layer.
        materials = project / "content/materials"
        write_json(materials / "materials.json", {material + ".TGA": {"albedo": "paint.dds"}})
        header = [0] * 32
        header[:8] = [0x20534444, 124, 0x81007, 4, 4, 8, 0, 1]
        header[19:22] = [32, 4, 0x31545844]
        header[27] = 0x1000
        (materials / "paint.dds").write_bytes(struct.pack("<32IHHI", *header, color, 0, 0))

        archive = tmp_path / f"{package}.gmod"
        assert gothic_mod.main(["pack", str(project), str(archive), "--converter", converter]) == 0
        if game:
            repeat = tmp_path / "repeat.gmod"
            assert gothic_mod.main(["pack", str(project), str(repeat), "--converter", converter]) == 0
            assert repeat.read_bytes() == archive.read_bytes()
            undeclared = {k: v for k, v in distribution.items() if k != "script_models"}
            write_json(project / "mod.json", {**manifest, "distribution": undeclared})
            rejected = tmp_path / "undeclared.gmod"
            assert gothic_mod.main(["pack", str(project), str(rejected), "--converter", converter]) != 0
            write_json(project / "mod.json", manifest)
        if package == "mod_a":
            write_json(project / "mod.json", {**manifest, "load_after": ["mod_b"]})
            reordered = tmp_path / "mod_a_last.gmod"
            assert gothic_mod.main(["pack", str(project), str(reordered), "--converter", converter]) == 0
            assert gothic_mod.main(["verify", str(reordered)]) == 0
        assert gothic_mod.main(["verify", str(archive)]) == 0
        with zipfile.ZipFile(archive) as zf:
            prefix = f"{package}/content/meshes/"
            names = zf.namelist()
            assert not any(Path(name).suffix.lower() in gothic_mod.FORBIDDEN_PACK_EXTS for name in names)
            if game:
                assert f"{package}/data/rules.json" in names
            assert not any(name.startswith(prefix) and name.lower().endswith(".glb") for name in names)
            assert all(str(tmp_path).encode() not in zf.read(name) for name in names)
            table = json.loads(zf.read(prefix + "meshes.json"))
            assert set(table) == set(models)
            model = table["HERO"]["glb"]
            assert all(entry["glb"] == model for entry in table.values())
            assert [name for name in names if name.endswith(".jsk")] == [prefix + model]
            prepared = json.loads(zf.read(f"{package}/mod.json"))["prepared"]
            clip = prepared["clips"][Path(model).name]["S_RUN"]
            with zf.open(prefix + model) as stream:
                assert zf.getinfo(prefix + model).compress_type == zipfile.ZIP_STORED
                assert stream.read(4) == b"JSK1"
                stream.seek(clip["offset"])
                data = stream.read(clip["size"])
                assert len(data) == clip["size"] > 0
                assert hashlib.sha256(data).hexdigest() == clip["sha256"]
            if game:
                # The converter wrote one multi-frame S_RUN on a single-bone rig.
                block = zf.read(prefix + model)
                first_node = clip["offset"] + 4 + len("S_RUN") + 12
                for offset, reason in ((clip["offset"] - 8, "idle"), (first_node, "node")):
                    changed = bytearray(block[:-64])
                    struct.pack_into("<I", changed, offset, 1)
                    changed.extend(hashlib.sha256(changed).hexdigest().encode())
                    with pytest.raises(ValueError, match=reason):
                        gothic_mod.prepared.clip_index(bytes(changed))
        assert gothic_mod.main(["install", str(archive), str(mods)]) == 0
    assert gothic_mod.main(["validate", "--python-only", str(mods)]) == 0
    assert gothic_mod.main(["install", str(tmp_path / "mod_a_last.gmod"), str(mods)]) == 0
    assert gothic_mod.main(["check", str(mods / "mod_a")]) == 0
    assert gothic_mod.main(["install", str(tmp_path / "mod_a.gmod"), str(mods)]) == 0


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


def test_dependency_versions_and_upgrade_example(tmp_path: Path, capsys) -> None:
    example = REPO_ROOT / "mods" / "upgrade_example"
    for pair in ("old", "new", "mismatch"):
        assert gothic_mod.main(["validate", "--python-only", str(example / pair)]) == 0, pair
    mod_dir = tmp_path / "needy"
    mod_dir.mkdir()
    for requirement, ok in (("*", True), ("1.2.3", True), ("^1.2", True), (">=1", True), ("~1.2", False), ("", False)):
        manifest = {"id": "needy", "version": "1.0.0", "sdk_api": "^4.0", "dependencies": {"core": requirement}}
        (mod_dir / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
        assert (gothic_mod.main(["validate", "--python-only", str(tmp_path)]) == 0) is ok, requirement
    capsys.readouterr()


def test_upgrade_commands_call_the_runner(tmp_path: Path, monkeypatch, capsys) -> None:
    monkeypatch.setattr(gothic_mod, "find_runner", lambda: Path(sys.executable))
    calls: list[list[str]] = []

    def run(cmd, check):
        calls.append(cmd[1:])
        return gothic_mod.subprocess.CompletedProcess(cmd, 7)

    monkeypatch.setattr(gothic_mod.subprocess, "run", run)
    save, mods, out = str(tmp_path / "old.sav"), str(tmp_path / "mods"), str(tmp_path / "new.sav")
    assert gothic_mod.main(["make-save", mods, save]) == 7
    assert gothic_mod.main(["check-upgrade", save, mods]) == 7
    assert gothic_mod.main(["check-upgrade", save, mods, "--out", out, "--game", mods]) == 7
    assert calls == [
        ["--make-save", mods, save],
        ["--check-upgrade", save, mods],
        ["--check-upgrade", save, mods, "--game", mods, "--out", out],
    ]
    monkeypatch.setattr(gothic_mod, "find_runner", lambda: None)
    assert gothic_mod.main(["check-upgrade", save, mods]) == 1
    assert "gothic-mod-runner" in capsys.readouterr().err


def test_verify_and_pack_catalog_examples(tmp_path: Path, capsys) -> None:
    examples_dir = REPO_ROOT / "mods" / "examples"
    dist_dir = tmp_path / "release"
    assert (
        gothic_mod.main(
            [
                "pack-catalog",
                str(examples_dir),
                str(dist_dir),
                "--base-url",
                "https://example.invalid/releases/v1.3",
            ]
        )
        == 0
    )
    capsys.readouterr()

    catalog_path = dist_dir / "catalog.json"
    assert catalog_path.is_file()
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    assert catalog["schema_version"] == 1
    by_id = {m["id"]: m for m in catalog["mods"]}
    assert {"ember_smithing", "guild_renown", "ember_combat", "forge_trial"}.issubset(by_id.keys())

    ember = by_id["ember_combat"]
    assert ember["url"] == f"https://example.invalid/releases/v1.3/{ember['file']}"
    pkg_path = dist_dir / ember["file"]
    assert pkg_path.is_file()

    # Verify succeeds with matching SHA-256 and fails on mismatch.
    assert gothic_mod.main(["verify", str(pkg_path), "--sha256", ember["sha256"], "--json"]) == 0
    verified = json.loads(capsys.readouterr().out)
    assert verified["id"] == "ember_combat"
    assert verified["sha256"] == ember["sha256"]

    assert gothic_mod.main(["verify", str(pkg_path), "--sha256", "0" * 64]) != 0
    capsys.readouterr()

    # Verify rejects zip-slip archive.
    evil = tmp_path / "evil.gmod"
    with zipfile.ZipFile(evil, "w") as zf:
        zf.writestr("evil/mod.json", json.dumps({"id": "evil", "version": "1.0.0"}))
        zf.writestr("../escape.txt", "nope")
    assert gothic_mod.main(["verify", str(evil)]) != 0


def test_pack_catalog_exclude_merge_and_validate_community_catalog(tmp_path: Path, capsys) -> None:
    # Repo community catalog must always be valid.
    community = REPO_ROOT / "mods" / "community-catalog.json"
    assert community.is_file()
    assert gothic_mod.main(["validate-catalog", str(community)]) == 0
    capsys.readouterr()

    extra = tmp_path / "extra.json"
    extra.write_text(
        json.dumps(
            {
                "schema_version": 1,
                "mods": [
                    {
                        "id": "community_pack",
                        "version": "1.0.0",
                        "sdk_api": "^4.0",
                        "title": "Community Pack",
                        "url": "https://github.com/alice/community-pack/releases/download/v1.0.0/community_pack-1.0.0.gmod",
                        "sha256": "a" * 64,
                        "size_bytes": 4096,
                    }
                ],
            }
        ),
        encoding="utf-8",
    )

    out_dir = tmp_path / "store"
    assert (
        gothic_mod.main(
            [
                "pack-catalog",
                str(REPO_ROOT / "mods" / "examples"),
                str(out_dir),
                "--exclude",
                "faulty_listener",
                "--merge-catalog",
                str(extra),
                "--base-url",
                "https://github.com/kaifaty/GothicAI/releases/download/mods-catalog",
            ]
        )
        == 0
    )
    capsys.readouterr()

    cat_path = out_dir / "catalog.json"
    assert gothic_mod.main(["validate-catalog", str(cat_path)]) == 0
    cat = json.loads(cat_path.read_text(encoding="utf-8"))
    by_id = {m["id"]: m for m in cat["mods"]}
    assert "faulty_listener" not in by_id
    assert {"ember_smithing", "guild_renown", "ember_combat", "forge_trial", "empty_game", "ashvale_demo", "sluice_demo", "community_pack"} == set(by_id)
    assert by_id["empty_game"]["kind"] == "game"
    assert by_id["empty_game"]["game"]["entry_world"] == "meadow.zen"
    assert by_id["ember_smithing"]["kind"] == "mod"


def _write_test_scene_glb(path: Path) -> None:
    positions = [
        -10.0, 0.0, -10.0,
         10.0, 0.0, -10.0,
        -10.0, 0.0,  10.0,
         10.0, 0.0,  10.0,
    ]
    normals = [0.0, 1.0, 0.0] * 4
    uvs = [0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 1.0, 1.0]
    indices = [0, 2, 1, 1, 2, 3]

    pos_b = struct.pack(f"<{len(positions)}f", *positions)
    nrm_b = struct.pack(f"<{len(normals)}f", *normals)
    uv_b = struct.pack(f"<{len(uvs)}f", *uvs)
    idx_b = struct.pack(f"<{len(indices)}I", *indices)
    bin_data = pos_b + nrm_b + uv_b + idx_b

    gltf = {
        "asset": {"version": "2.0", "generator": "test_gothic_mod"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1, 2, 3, 4, 5, 6, 7]}],
        "nodes": [
            {"name": "Ground", "mesh": 0},
            {"name": "WP_START", "translation": [0.0, 0.5, 0.0]},
            {"name": "WP_FORGE", "translation": [-4.0, 0.0, 3.0]},
            {"name": "FP_GUARD", "translation": [2.0, 0.0, -2.0]},
            {"name": "ZONE_SQUARE", "translation": [0.0, 1.0, 5.0], "scale": [3.0, 2.0, 3.0]},
            {"name": "SPAWN_BLACKSMITH", "translation": [-3.0, 0.0, 3.0]},
            {"name": "MOB_ANVIL", "translation": [-4.0, 0.0, 3.0]},
            {"name": "LIGHT_LANTERN", "translation": [0.0, 3.0, 1.0], "scale": [5.0, 5.0, 5.0]},
        ],
        "meshes": [
            {
                "name": "Ground",
                "primitives": [
                    {
                        "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                        "indices": 3,
                        "material": 0,
                        "mode": 4,
                    }
                ],
            }
        ],
        "materials": [{"name": "STONE_FLOOR", "pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.5, 0.5, 1.0]}}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": len(pos_b), "target": 34962},
            {"buffer": 0, "byteOffset": len(pos_b), "byteLength": len(nrm_b), "target": 34962},
            {"buffer": 0, "byteOffset": len(pos_b) + len(nrm_b), "byteLength": len(uv_b), "target": 34962},
            {"buffer": 0, "byteOffset": len(pos_b) + len(nrm_b) + len(uv_b), "byteLength": len(idx_b), "target": 34963},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [-10, 0, -10], "max": [10, 0, 10]},
            {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5125, "count": 6, "type": "SCALAR"},
        ],
        "buffers": [{"byteLength": len(bin_data)}],
    }
    json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "
    while len(bin_data) % 4 != 0:
        bin_data += b"\x00"
    total = 12 + 8 + len(json_bytes) + 8 + len(bin_data)
    path.write_bytes(
        struct.pack("<III", 0x46546C67, 2, total)
        + struct.pack("<II", len(json_bytes), 0x4E4F534A)
        + json_bytes
        + struct.pack("<II", len(bin_data), 0x004E4942)
        + bin_data
    )


def test_build_world_python_and_v2_data_validation(tmp_path: Path, capsys) -> None:
    scene = tmp_path / "hamlet.glb"
    _write_test_scene_glb(scene)

    out_world = tmp_path / "my_rpg" / "content" / "worlds" / "HAMLET"
    worlds_json = tmp_path / "my_rpg" / "data" / "worlds.json"
    rc = gothic_mod.main(
        [
            "build-world",
            str(scene),
            "--out",
            str(out_world),
            "--worlds-json",
            str(worlds_json),
            "--mod-id",
            "my_rpg",
            "--python-only",
        ]
    )
    assert rc == 0
    capsys.readouterr()

    manifest = json.loads((out_world / "world.json").read_text(encoding="utf-8"))
    assert manifest["format"] == "gothic-world"
    assert manifest["version"] == 2
    assert manifest["triangles"] == 2
    assert manifest["start_waypoint"] == "WP_START"
    assert len(manifest["chunks"]) >= 1
    assert (out_world / "unreferenced.bin").is_file()
    for ch in manifest["chunks"]:
        assert (out_world / ch).is_file()

    wp_names = {w["name"] for w in manifest["waypoints"]}
    assert {"WP_START", "WP_FORGE", "FP_GUARD"} == wp_names
    assert any(w["name"] == "FP_GUARD" and w["free_point"] for w in manifest["waypoints"])
    assert manifest["zones"][0]["id"] == "square"
    assert manifest["spawns"][0]["archetype"] == "blacksmith"
    assert manifest["mobs"][0]["mob"] == "anvil"
    assert manifest["lights"][0]["name"] == "LIGHT_LANTERN"

    # Build a full SDK v2.0 game mod using the generated worlds.json and validate it.
    game_dir = tmp_path / "my_rpg"
    (game_dir / "mod.json").write_text(
        json.dumps(
            {
                "id": "my_rpg",
                "version": "0.1.0",
                "sdk_api": "^4.0",
                "kind": "game",
                "game": {"entry_world": "HAMLET.ZEN", "start_waypoint": "WP_START"},
                "data": [
                    "data/worlds.json",
                    "data/npcs.json",
                    "data/mobs.json",
                    "data/spells.json",
                    "data/rules.json",
                ],
            }
        ),
        encoding="utf-8",
    )
    (game_dir / "data" / "npcs.json").write_text(
        json.dumps({"npcs": [{"id": "my_rpg:blacksmith", "name": "Smith"}]}),
        encoding="utf-8",
    )
    (game_dir / "data" / "mobs.json").write_text(
        json.dumps({"mobs": [{"id": "my_rpg:anvil", "name": "Anvil", "scheme": "BSANVIL"}]}),
        encoding="utf-8",
    )
    (game_dir / "data" / "spells.json").write_text(
        json.dumps({"spells": [{"id": "my_rpg:spark", "name": "Spark", "cost_mana": 5, "damage": 20}]}),
        encoding="utf-8",
    )
    (game_dir / "data" / "rules.json").write_text(
        json.dumps({"rules": {"lp_per_level": 10, "hp_per_level": 15}}),
        encoding="utf-8",
    )

    assert gothic_mod.main(["validate", str(game_dir), "--python-only"]) == 0
    capsys.readouterr()

    # Namespace mismatch in SDK v2.0 section must fail validation.
    (game_dir / "data" / "spells.json").write_text(
        json.dumps({"spells": [{"id": "other_mod:spark", "name": "Bad"}]}),
        encoding="utf-8",
    )
    assert gothic_mod.main(["validate", str(game_dir), "--python-only"]) != 0
    capsys.readouterr()


def test_build_ashvale_world_and_catalog_game_kind(tmp_path: Path, capsys) -> None:
    import build_ashvale_world

    stage_dir = tmp_path / "stage"
    dist_dir = tmp_path / "dist"
    build_ashvale_world.stage_catalog_sources(stage_dir, python_only=True)

    assert (stage_dir / "ashvale_demo" / "content" / "worlds" / "ASHVALE" / "world.json").is_file()
    assert gothic_mod.main(["validate", str(stage_dir / "ashvale_demo"), "--python-only"]) == 0
    capsys.readouterr()

    rc = gothic_mod.main(
        [
            "pack-catalog",
            str(stage_dir),
            str(dist_dir),
            "--exclude",
            "faulty_listener",
            "--exclude",
            "empty_game",
            "--base-url",
            "https://example.invalid/mods",
        ]
    )
    assert rc == 0
    capsys.readouterr()

    cat = json.loads((dist_dir / "catalog.json").read_text(encoding="utf-8"))
    by_id = {m["id"]: m for m in cat["mods"]}
    assert "ashvale_demo" in by_id
    assert by_id["ashvale_demo"]["kind"] == "game"
    assert by_id["ember_smithing"]["kind"] == "mod"
    assert gothic_mod.main(["validate-catalog", str(dist_dir / "catalog.json")]) == 0

    gmod = dist_dir / "ashvale_demo-1.0.0.gmod"
    assert gmod.is_file()
    assert gothic_mod.main(["verify", str(gmod)]) == 0
    with zipfile.ZipFile(gmod) as zf:
        names = set(zf.namelist())
    assert "ashvale_demo/mod.json" in names
    assert "ashvale_demo/content/worlds/ASHVALE/world.json" in names
    assert "ashvale_demo/ai/world.json" in names
    assert "ashvale_demo/scripts/main.luau" in names

