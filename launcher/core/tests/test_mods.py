import ast
import errno
import hashlib
import io
import json
import os
import subprocess
import sys
import zipfile
from dataclasses import replace
from pathlib import Path

import pytest

from gothic_launcher import checks, cli, mod_archives, mod_patches, mods
from gothic_launcher.commands import Layout, Ports, child_env, game, services
from gothic_launcher.control import Control
from gothic_launcher.mods import (
    FORBIDDEN_PACK_EXTS,
    ModError,
    canonical_alias_id,
    export_mod,
    fields_conflict,
    inspect_mods,
    install_archive,
    install_from_url,
    is_field_prefix_conflict,
    remove_mod,
    scan_patch_provenance,
    toggle_mod,
    verify_archive,
)
from gothic_launcher.settings import Config
from gothic_launcher.versions import is_version_range, version_satisfies
from tests.test_control import Window, call

# Also read by Jivat/tests/manifest_contract.cpp.
MOD_RULES = json.loads((Path(__file__).parents[3] / "Jivat/tests/mod_rules.json").read_text(encoding="utf-8"))

PORTS = Ports(server=50001, asr=50002, tts=50003)
LAYOUT = Layout(
    Path("/repo"), Path("/bin/uv"), Path("/repo/Gothic2Notr"), Path("/games/G2"), Path("/home/game")
)


def _write_mod(root: Path, mod_id: str, **extra) -> Path:
    mod_dir = root / mod_id
    mod_dir.mkdir(parents=True, exist_ok=True)
    manifest = {"id": mod_id, "version": "1.0.0", "sdk_api": "^4.0", **extra}
    (mod_dir / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
    return mod_dir


def _pack_zip(target: Path, entries: dict[str, str | bytes]) -> Path:
    with zipfile.ZipFile(target, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for name, data in entries.items():
            zf.writestr(name, data.encode("utf-8") if isinstance(data, str) else data)
    return target


def test_forbidden_exts_match_gothic_mod_cli() -> None:
    source = Path(__file__).resolve().parents[3] / "scripts/gothic_mod.py"
    for node in ast.parse(source.read_text(encoding="utf-8")).body:
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name):
            if node.targets[0].id == "FORBIDDEN_PACK_EXTS":
                assert isinstance(node.value, ast.Call)
                cli_exts = frozenset(ast.literal_eval(node.value.args[0]))
                assert cli_exts == FORBIDDEN_PACK_EXTS
                return
    pytest.fail("FORBIDDEN_PACK_EXTS not found in scripts/gothic_mod.py")


def test_inspect_mods_resolves_topological_order_and_content(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    mod_a = _write_mod(mods_dir, "alpha_base", title="Alpha Base")
    (mod_a / "content" / "meshes").mkdir(parents=True)
    _write_mod(mods_dir, "beta_addon", dependencies=["alpha_base"])
    _write_mod(mods_dir, "gamma_patch", load_after=["beta_addon"])
    _write_mod(mods_dir, "delta_disabled")

    inv = inspect_mods(mods_dir, disabled=["delta_disabled"])
    assert inv.errors == []
    assert inv.load_order == ["alpha_base", "beta_addon", "gamma_patch"]
    assert [m.id for m in inv.mods] == ["alpha_base", "beta_addon", "gamma_patch", "delta_disabled"]
    by_id = {m.id: m for m in inv.mods}
    assert by_id["alpha_base"].has_content is True
    assert by_id["alpha_base"].load_order == 0
    assert by_id["beta_addon"].load_order == 1
    assert by_id["gamma_patch"].load_order == 2
    assert by_id["delta_disabled"].enabled is False
    assert by_id["delta_disabled"].load_order is None


def test_inspect_mods_reports_missing_disabled_conflict_and_cycle(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    _write_mod(mods_dir, "core_mod")
    _write_mod(mods_dir, "needs_core", dependencies=["core_mod"])
    _write_mod(mods_dir, "needs_ghost", dependencies=["missing_mod"])
    _write_mod(mods_dir, "conflict_a", conflicts=["conflict_b"])
    _write_mod(mods_dir, "conflict_b")
    _write_mod(mods_dir, "cyc_a", dependencies=["cyc_b"])
    _write_mod(mods_dir, "cyc_b", dependencies=["cyc_a"])

    inv = inspect_mods(mods_dir, disabled=["core_mod"])
    by_id = {m.id: m for m in inv.mods}
    assert any("отключённый мод 'core_mod'" in e for e in by_id["needs_core"].errors)
    assert any("отсутствующий мод 'missing_mod'" in e for e in by_id["needs_ghost"].errors)
    assert any("Конфликтует" in e for e in by_id["conflict_a"].errors)
    assert any("Конфликтует" in e for e in by_id["conflict_b"].errors)
    assert any("Циклическая" in e for e in by_id["cyc_a"].errors)
    assert any("Циклическая" in e for e in by_id["cyc_b"].errors)
    assert inv.errors


def test_prepared_install_pins_active_generation(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    root = tmp_path / "mods"
    prepared = {"profile": "jivat-1", "files": {}, "models": {}, "clips": {}, "script_models": []}
    world = {
        "content/worlds/demo/world.json": json.dumps({
            "format": "gothic-world", "version": 2, "source": {"world": "DEMO.ZEN"},
            "unreferenced": "unreferenced.bin", "chunks": ["chunks/0_0.glb"], "navmesh": "navmesh.bin",
        }).encode(),
        "content/worlds/demo/chunks/0_0.glb": b"glTF",
        "content/worlds/demo/unreferenced.bin": b"GWUR",
        "content/worlds/demo/navmesh.bin": b"navigation",
    }
    files = {path: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
             for path, data in world.items()}
    game = {"id": "demo", "version": "1.0.0", "sdk_api": "^4.0", "kind": "game",
            "game": {"entry_world": "DEMO.ZEN"}, "prepared": dict(prepared, files=files)}
    mod = {"id": "extra", "version": "1.0.0", "sdk_api": "^4.0", "kind": "mod",
           "dependencies": {"demo": "1.0.0"}, "prepared": prepared}

    def install(manifest: dict) -> mods.ModInfo:
        payload = {"mod.json": json.dumps(manifest)}
        if manifest["kind"] == "game":
            payload.update(world)
        archive = _pack_zip(tmp_path / "release.gmod", payload)
        return install_archive(archive, root)

    with pytest.raises(ModError, match="demo"):
        install(mod)
    with pytest.raises(ModError, match="missing/world.json"):
        install(dict(game, game={"entry_world": "missing.zen"}))
    original = install(game)
    install(mod)
    assert inspect_mods(root, include_games=True).load_order == ["demo", "extra"]
    assert any("demo" in error for error in inspect_mods(root).errors)
    assert not inspect_mods(root, active_game_dir=Path(original.path)).errors
    cfg = Config.load(tmp_path / "cfg")
    cfg.set("mods.dir", str(root))
    cfg.set("game.profile", "demo")
    monkeypatch.setattr(cli, "_config", lambda: cfg)
    monkeypatch.setattr(sys, "argv", ["gothic-launcher", "mods", "list"])
    with pytest.raises(SystemExit) as result:
        cli.main()
    assert result.value.code == 0
    pointer = root / "demo" / "current"
    token = pointer.read_bytes()
    with pytest.raises(ModError, match="extra"):
        install(dict(game, version="2.0.0"))
    with pytest.raises(ModError, match="profile"):
        install(dict(game, prepared=dict(prepared, profile="foreign")))
    corrupt = dict(game, scripts=["scripts/main.luau"],
                   prepared=dict(prepared, files={"scripts/main.luau": {"sha256": "0" * 64, "size": 1}}))
    archive = _pack_zip(tmp_path / "corrupt.gmod", {
        "mod.json": json.dumps(corrupt), "scripts/main.luau": "!"
    })
    with pytest.raises(ModError, match="demo.*scripts/main.luau.*digest"):
        install_archive(archive, root)
    with pytest.raises(ModError, match="loose"):
        install({k: v for k, v in game.items() if k != "prepared"})

    def out_of_space(_fd: int) -> None:
        raise OSError(errno.ENOSPC, "disk full")

    def interrupt(_src: Path, _dst: Path) -> None:
        raise InterruptedError("interrupted")

    with monkeypatch.context() as patch:
        patch.setattr(os, "fsync", out_of_space)
        with pytest.raises(ModError, match="demo/mod.json.*disk full"):
            install(game)
    with monkeypatch.context() as patch:
        patch.setattr(os, "replace", interrupt)
        with pytest.raises(ModError, match="demo/current.*interrupted"):
            install(game)
    assert pointer.read_bytes() == token
    assert mods.resolve_game_profile("demo", root)[0] == Path(original.path)
    updated = install(dict(game, title="Updated"))
    assert updated.path != original.path and updated.title == "Updated"
    assert (Path(original.path) / "mod.json").is_file()
    assert mods.resolve_game_profile(str(pointer.parent), root)[0] == Path(updated.path)
    exported = export_mod("demo", root, tmp_path / "active.gmod")
    assert verify_archive(Path(exported.path)).file_count == 1 + len(world)
    pointer.write_bytes(b"../extra")
    assert any("demo/current" in error for error in inspect_mods(root).errors)


def test_install_archive_validates_replaces_and_rejects_unsafe(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    archive = _pack_zip(
        tmp_path / "ember_v1.gmod",
        {
            "ember_mod/mod.json": json.dumps({"id": "ember_mod", "version": "1.0.0", "sdk_api": "^4.0"}),
            "ember_mod/content/meshes/meshes.json": '{"OWN_BLADE":{"glb":"blade.glb"}}',
            "ember_mod/scripts/init.luau": "-- hello\n",
        },
    )
    info = install_archive(archive, mods_dir)
    assert info.id == "ember_mod" and info.version == "1.0.0" and info.has_content is True
    assert (mods_dir / "ember_mod" / "scripts" / "init.luau").is_file()

    # Root-level mod.json archive updates existing version cleanly.
    archive_v2 = _pack_zip(
        tmp_path / "ember_v2.zip",
        {
            "mod.json": json.dumps({"id": "ember_mod", "version": "1.1.0", "sdk_api": "^4.0"}),
            "scripts/init.luau": "-- v2\n",
        },
    )
    info2 = install_archive(archive_v2, mods_dir)
    assert info2.version == "1.1.0" and info2.has_content is False
    assert (mods_dir / "ember_mod" / "scripts" / "init.luau").read_text(encoding="utf-8") == "-- v2\n"

    folder = _write_mod(mods_dir, "fixture", data=["data/placements.json"])
    (folder / "data").mkdir()
    entity = {"kind": "entity", "id": "fixture:box", "world_id": "TEST.ZEN", "pos": [0, 0, 0],
              "components": {"model": "BOX", "mass_kg": 18}}
    payload = json.dumps({"placements": [entity]})
    (folder / "data/placements.json").write_text(payload, encoding="utf-8")
    archive = _pack_zip(tmp_path / "fixture.gmod", {
        "mod.json": (folder / "mod.json").read_bytes(), "data/placements.json": payload,
    })
    with pytest.raises(ModError, match="mass_kg") as rejected:
        install_archive(archive, mods_dir)
    assert any(str(rejected.value) in err for err in inspect_mods(mods_dir).errors)
    _write_mod(mods_dir, "old_mod", sdk_api="^3.0")
    assert any("sdk_api" in err for err in inspect_mods(mods_dir).errors)
    assert not inspect_mods(mods_dir, disabled=["old_mod", "fixture"]).errors

    # Reject path traversal.
    bad_traversal = _pack_zip(
        tmp_path / "traversal.gmod",
        {
            "evil/mod.json": json.dumps({"id": "evil", "version": "1.0.0", "sdk_api": "^4.0"}),
            "../outside.txt": "nope",
        },
    )
    with pytest.raises(ModError, match="Небезопасный путь"):
        install_archive(bad_traversal, mods_dir)

    # Reject forbidden original/source asset formats.
    bad_asset = _pack_zip(
        tmp_path / "forbidden.gmod",
        {
            "stolen/mod.json": json.dumps({"id": "stolen", "version": "1.0.0", "sdk_api": "^4.0"}),
            "stolen/content/Worlds.vdf": b"VDF",
        },
    )
    with pytest.raises(ModError, match="запрещённый формат"):
        install_archive(bad_asset, mods_dir)

    # Reject broken JSON inside archive.
    bad_json = _pack_zip(
        tmp_path / "broken_json.gmod",
        {
            "broken/mod.json": json.dumps({"id": "broken", "version": "1.0.0", "sdk_api": "^4.0"}),
            "broken/content/meshes/meshes.json": "{not json",
        },
    )
    with pytest.raises(ModError, match="Некорректный JSON"):
        install_archive(bad_json, mods_dir)

    # Reject symlink member.
    symlink_zip = tmp_path / "symlink.gmod"
    with zipfile.ZipFile(symlink_zip, "w") as zf:
        zf.writestr("sym/mod.json", json.dumps({"id": "sym", "version": "1.0.0", "sdk_api": "^4.0"}))
        zi = zipfile.ZipInfo("sym/link")
        zi.external_attr = (0o120777 << 16)
        zf.writestr(zi, "/etc/passwd")
    with pytest.raises(ModError, match="Символические ссылки"):
        install_archive(symlink_zip, mods_dir)

    # Remove mod cleans folder cleanly.
    remove_mod("ember_mod", mods_dir)
    assert not (mods_dir / "ember_mod").exists()
    with pytest.raises(ModError, match="не найден"):
        remove_mod("ember_mod", mods_dir)


def test_settings_and_commands_wire_mods_env_and_no_mods(tmp_path: Path, monkeypatch) -> None:
    mods_dir = tmp_path / "mods"
    _write_mod(mods_dir, "ember_smithing")
    _write_mod(mods_dir, "faulty_listener")

    config = Config.load(tmp_path / "cfg")
    config.set("mods.dir", str(mods_dir))
    config.set("mods.disabled", "faulty_listener, faulty_listener")
    config.save()

    reloaded = Config.load(tmp_path / "cfg")
    assert reloaded.settings.mods.enabled is True
    assert reloaded.settings.mods.dir == mods_dir
    assert reloaded.settings.mods.disabled == ["faulty_listener"]

    # Game gets JIVAT_MODS + JIVAT_MODS_DISABLED; server does NOT get --no-mods.
    g = game(reloaded, LAYOUT, PORTS)
    assert g.env["JIVAT_MODS"] == str(mods_dir)
    assert g.env["JIVAT_MODS_DISABLED"] == "faulty_listener"
    srv = next(p for p in services(reloaded, LAYOUT, PORTS, tmp_path) if p.name == "server")
    assert "--no-mods" not in srv.argv

    # Disabling master switch omits JIVAT_MODS and passes --no-mods to server.
    reloaded.set("mods.enabled", False)
    g_off = game(reloaded, replace(LAYOUT, mods_dir=mods_dir), PORTS)
    assert "JIVAT_MODS" not in g_off.env
    assert "JIVAT_MODS_DISABLED" not in g_off.env
    srv_off = next(p for p in services(reloaded, LAYOUT, PORTS, tmp_path) if p.name == "server")
    assert "--no-mods" in srv_off.argv

    # Inherited shell JIVAT_MODS* are stripped by child_env.
    monkeypatch.setenv("JIVAT_MODS", "/shell/mods")
    monkeypatch.setenv("JIVAT_MODS_DISABLED", "shell_mod")
    env = child_env({})
    assert "JIVAT_MODS" not in env and "JIVAT_MODS_DISABLED" not in env

    # .env import maps JIVAT_MODS -> mods.dir.
    dotenv = tmp_path / ".env"
    dotenv.write_text(f"JIVAT_MODS={mods_dir}\n", encoding="utf-8")
    fresh = Config.load(tmp_path / "cfg2")
    imported, skipped = fresh.import_env(dotenv)
    assert imported == ["mods.dir"] and skipped == []
    assert fresh.settings.mods.dir == mods_dir


async def test_control_rpc_mods_lifecycle(tmp_path: Path, monkeypatch) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    mods_dir = tmp_path / "mods"
    config_dir = tmp_path / "cfg"
    config_dir.mkdir()
    (config_dir / "settings.toml").write_text(
        f'[mods]\ndir = "{mods_dir.as_posix()}"\n[paths]\ngame_home = "{(tmp_path / "game").as_posix()}"\n',
        encoding="utf-8",
    )

    window = Window()
    c = Control(
        window, config_dir=config_dir, state_file=tmp_path / "launcher.json", log_root=tmp_path / "logs"
    )

    state = await call(c, "state")
    assert Path(state["paths"]["mods"]) == mods_dir

    inv = await call(c, "mods.list")
    assert inv["mods"] == [] and inv["enabled"] is True

    pkg = _pack_zip(
        tmp_path / "forge.gmod",
        {"forge_mod/mod.json": json.dumps({"id": "forge_mod", "version": "1.0.0", "sdk_api": "^4.0"})},
    )
    res = await call(c, "mods.install", path=str(pkg))
    assert res["installed"]["id"] == "forge_mod"
    assert [m["id"] for m in res["inventory"]["mods"]] == ["forge_mod"]

    toggled = await call(c, "mods.toggle", id="forge_mod", enabled=False)
    assert toggled["mods"][0]["enabled"] is False
    assert toggled["load_order"] == []

    removed = await call(c, "mods.remove", id="forge_mod")
    assert removed["mods"] == []
    assert Config.load(config_dir).settings.mods.disabled == []


def test_cli_mods_subcommands(tmp_path: Path, monkeypatch, capsys) -> None:
    mods_dir = tmp_path / "mods"
    config_dir = tmp_path / "cfg"
    cfg = Config.load(config_dir)
    cfg.set("mods.dir", str(mods_dir))
    cfg.save()
    monkeypatch.setattr(cli, "_config", lambda: Config.load(config_dir))

    pkg = _pack_zip(
        tmp_path / "demo.gmod",
        {"demo_mod/mod.json": json.dumps({"id": "demo_mod", "version": "1.2.0", "sdk_api": "^4.0"})},
    )

    for argv in (
        ["gothic-launcher", "mods", "install", str(pkg)],
        ["gothic-launcher", "mods", "disable", "demo_mod"],
        ["gothic-launcher", "mods", "list", "--json"],
        ["gothic-launcher", "mods", "enable", "demo_mod"],
        ["gothic-launcher", "mods", "remove", "demo_mod"],
    ):
        monkeypatch.setattr(sys, "argv", argv)
        with pytest.raises(SystemExit) as exc:
            cli.main()
        assert exc.value.code == 0

    out = capsys.readouterr().out
    assert "Installed demo_mod@1.2.0" in out
    assert '"id": "demo_mod"' in out
    assert "Removed demo_mod" in out
    assert not (mods_dir / "demo_mod").exists()
    assert toggle_mod(Config.load(config_dir), "demo_mod", True) == []
    assert mods.effective_mods_dir(None) == mods.MODS_DIR


def test_inspect_real_repo_example_mods_and_manifest_variants(tmp_path: Path) -> None:
    examples_dir = Path(__file__).resolve().parents[3] / "mods/examples"
    inv = inspect_mods(examples_dir)
    assert inv.errors == []
    assert set(inv.load_order) == {
        "ember_smithing", "guild_renown", "faulty_listener", "forge_trial", "ember_combat", "sluice_demo",
    }
    assert inv.load_order.index("ember_smithing") < inv.load_order.index("forge_trial")
    assert inv.load_order.index("forge_trial") < inv.load_order.index("ember_combat")
    by_id = {m.id: m for m in inv.mods}
    assert by_id["ember_smithing"].has_content is True
    assert by_id["forge_trial"].sdk_api == "^4.0"

    # Standalone game packages (kind="game") are excluded from regular Gothic mod discovery,
    # and sorted first when include_games=True (matching C++ ContentRegistry).
    inv_empty = inspect_mods(examples_dir, disabled=["ashvale_demo"], include_games=True)
    assert inv_empty.errors == []
    assert inv_empty.load_order[0] == "empty_game"
    assert {m.id: m.kind for m in inv_empty.mods}["empty_game"] == "game"

    inv_ashvale = inspect_mods(examples_dir, disabled=["empty_game"], include_games=True)
    assert inv_ashvale.errors == []
    assert inv_ashvale.load_order[0] == "ashvale_demo"
    assert {m.id: m.kind for m in inv_ashvale.mods}["ashvale_demo"] == "game"

    # Enabling two standalone games simultaneously is reported as an error.
    inv_both = inspect_mods(examples_dir, include_games=True)
    assert any("несколько игровых пакетов" in err for err in inv_both.errors)


def test_version_ranges_match_the_engine() -> None:
    for version, requirement, ok in MOD_RULES["ranges"]:
        assert is_version_range(requirement), requirement
        assert version_satisfies(version, requirement) is ok, (version, requirement)
    for bad in (*MOD_RULES["invalid_ranges"], 1, None):
        assert not is_version_range(bad), bad


@pytest.mark.parametrize("case", MOD_RULES["sets"], ids=lambda case: case["name"])
def test_load_order_matches_the_engine(case: dict, tmp_path: Path) -> None:
    for i, manifest in enumerate(case["mods"]):
        (tmp_path / f"{i:02}").mkdir()
        (tmp_path / f"{i:02}" / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
    inv = inspect_mods(tmp_path, case.get("disabled", ()), include_games=True)
    assert inv.errors == case.get("launcher", [])
    assert ("engine" in case) == bool(inv.errors)
    if "order" in case:
        assert inv.load_order == case["order"]


def test_mods_resolve_with_the_active_game(tmp_path: Path) -> None:
    game = _write_mod(tmp_path / "games", "zoo", version="2.1.0", kind="game",
                      game={"entry_world": "MEADOW.ZEN"}, conflicts=["foe"])
    root = tmp_path / "mods"
    _write_mod(root, "for_gothic", dependencies={"base_gothic": "^1.0"})
    _write_mod(root, "for_zoo", dependencies={"zoo": "^2.0"})
    _write_mod(root, "foe")
    gothic = inspect_mods(root)
    assert gothic.errors == ["for_zoo: Требует отсутствующий мод 'zoo'"]
    zoo = inspect_mods(root, active_game_dir=game)
    assert zoo.errors == ["for_gothic: Требует отсутствующий мод 'base_gothic'",
                          "zoo: Конфликтует с включённым модом 'foe'"]
    for inv in (gothic, zoo):
        assert inv.load_order == [m.id for m in inv.mods] == ["foe", "for_gothic", "for_zoo"]


def test_inspect_mods_names_the_dependency_of_a_wrong_version(tmp_path: Path) -> None:
    example = Path(__file__).resolve().parents[3] / "mods" / "upgrade_example"
    assert inspect_mods(example / "old").errors == []
    assert inspect_mods(example / "new").errors == []
    inv = inspect_mods(example / "mismatch")
    expected = "Требует мод 'upgrade_core' версии ^1.1, установлена 1.0.0"
    assert inv.errors == [f"upgrade_addon: {expected}"]
    assert {m.id: m.errors for m in inv.mods} == {"upgrade_core": [], "upgrade_addon": [expected]}

    _write_mod(tmp_path, "typo_mod", dependencies={"alpha_dep": "~1"})
    assert any("'~1'" in e and "'alpha_dep'" in e for e in inspect_mods(tmp_path).errors)


async def test_mods_dir_pointing_to_file_is_rejected_and_ensure_dir_creates(
    tmp_path: Path, monkeypatch
) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    pkg = _pack_zip(
        tmp_path / "ember.gmod",
        {"ember_mod/mod.json": json.dumps({"id": "ember_mod", "version": "1.0.0", "sdk_api": "^4.0"})},
    )

    # inspect_mods and install_archive produce friendly errors when mods_dir is a file.
    inv_file = inspect_mods(pkg)
    assert inv_file.mods == []
    assert any("файл вместо каталога" in e for e in inv_file.errors)
    with pytest.raises(ModError, match="файл вместо каталога"):
        install_archive(pkg, pkg)

    # Control RPC rejects setting mods.dir to a file and creates a missing directory via mods.ensure_dir.
    mods_dir = tmp_path / "fresh_mods"
    config_dir = tmp_path / "cfg"
    config_dir.mkdir()
    (config_dir / "settings.toml").write_text(
        f'[mods]\ndir = "{mods_dir.as_posix()}"\n[paths]\ngame_home = "{(tmp_path / "game").as_posix()}"\n',
        encoding="utf-8",
    )
    window = Window()
    c = Control(
        window, config_dir=config_dir, state_file=tmp_path / "launcher.json", log_root=tmp_path / "logs"
    )

    await c.handle({"id": 99, "method": "settings.set", "params": {"key": "mods.dir", "value": str(pkg)}})
    err_reply = next(m for m in window.messages if m.get("id") == 99)
    assert "каталогом, а не файлом" in err_reply["error"]
    assert Config.load(config_dir).settings.mods.dir == mods_dir

    assert not mods_dir.exists()
    ensured = await call(c, "mods.ensure_dir")
    assert Path(ensured["dir"]) == mods_dir
    assert mods_dir.is_dir()


class _FakeHttpResponse:
    def __init__(self, payload: bytes, headers: dict[str, str] | None = None) -> None:
        self._stream = io.BytesIO(payload)
        self.headers = headers or {"Content-Length": str(len(payload))}

    def read(self, n: int = -1) -> bytes:
        return self._stream.read(n)

    def __enter__(self) -> "_FakeHttpResponse":
        return self

    def __exit__(self, *_exc) -> None:
        self._stream.close()


def test_verify_export_and_install_from_url(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    mod_dir = _write_mod(
        mods_dir,
        "ember_dist",
        version="1.2.3",
        sdk_api="^4.0",
        title="Ember Dist",
        description="Distribution test mod",
    )
    (mod_dir / "scripts").mkdir(parents=True)
    (mod_dir / "scripts" / "main.luau").write_text('log.info("hi")\n', encoding="utf-8")

    # Deterministic export (two exports produce identical bytes & SHA-256).
    out1 = tmp_path / "out" / "ember_dist-1.2.3.gmod"
    out2 = tmp_path / "out" / "ember_dist-copy.gmod"
    exp1 = export_mod("ember_dist", mods_dir, out1)
    exp2 = export_mod("ember_dist", mods_dir, out2)
    assert exp1.sha256 == exp2.sha256
    assert out1.read_bytes() == out2.read_bytes()
    assert exp1.size_bytes == out1.stat().st_size

    # verify_archive checks manifest & optional SHA-256.
    meta = verify_archive(out1, expected_sha256=f"sha256:{exp1.sha256.upper()}")
    assert meta.id == "ember_dist" and meta.version == "1.2.3" and meta.file_count == 2
    with pytest.raises(ModError, match="Несовпадение SHA-256"):
        verify_archive(out1, expected_sha256="0" * 64)
    with pytest.raises(ModError, match="Некорректный SHA-256"):
        verify_archive(out1, expected_sha256="not-hex")

    # install_from_url enforces HTTPS, checks SHA-256, rejects oversized downloads, cleans up temp files.
    target_dir = tmp_path / "installed_via_url"
    raw = out1.read_bytes()

    def fake_open(_req, timeout=30.0):
        return _FakeHttpResponse(raw)

    installed, digest = install_from_url(
        "https://example.invalid/releases/ember_dist-1.2.3.gmod",
        target_dir,
        expected_sha256=exp1.sha256,
        _opener=fake_open,
    )
    assert installed.id == "ember_dist" and installed.version == "1.2.3"
    assert digest == exp1.sha256
    assert not list(target_dir.glob(".download-*"))

    with pytest.raises(ModError, match="только защищённые ссылки https://"):
        install_from_url("http://example.invalid/mod.gmod", target_dir, _opener=fake_open)
    with pytest.raises(ModError, match="только защищённые ссылки https://"):
        install_from_url("file:///etc/passwd", target_dir, _opener=fake_open)
    with pytest.raises(ModError, match="Несовпадение SHA-256"):
        install_from_url(
            "https://example.invalid/releases/ember_dist-1.2.3.gmod",
            target_dir,
            expected_sha256="f" * 64,
            _opener=fake_open,
        )
    assert not list(target_dir.glob(".download-*"))

    with pytest.raises(ModError, match="превышает лимит"):
        install_from_url(
            "https://example.invalid/releases/huge.gmod",
            target_dir,
            max_bytes=16,
            _opener=lambda _req, timeout=30.0: _FakeHttpResponse(raw, headers={}),
        )
    assert not list(target_dir.glob(".download-*"))

    # Export rejects forbidden asset extensions inside mod folder.
    (mod_dir / "bad.vdf").write_bytes(b"VDF")
    with pytest.raises(ModError, match="запрещённый формат"):
        export_mod("ember_dist", mods_dir, tmp_path / "out" / "bad.gmod")


async def test_control_rpc_and_cli_export_and_url_install(tmp_path: Path, monkeypatch, capsys) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    mods_dir = tmp_path / "mods"
    config_dir = tmp_path / "cfg"
    config_dir.mkdir()
    (config_dir / "settings.toml").write_text(
        f'[mods]\ndir = "{mods_dir.as_posix()}"\n[paths]\ngame_home = "{(tmp_path / "game").as_posix()}"\n',
        encoding="utf-8",
    )

    pkg = _pack_zip(
        tmp_path / "remote_mod.gmod",
        {"remote_mod/mod.json": json.dumps({"id": "remote_mod", "version": "1.0.0", "sdk_api": "^4.0"})},
    )
    raw = pkg.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    monkeypatch.setattr(
        mods.urllib.request,
        "urlopen",
        lambda _req, timeout=30.0: _FakeHttpResponse(raw),
    )

    window = Window()
    c = Control(
        window, config_dir=config_dir, state_file=tmp_path / "launcher.json", log_root=tmp_path / "logs"
    )
    res = await call(
        c,
        "mods.install_url",
        url="https://example.invalid/remote_mod-1.0.0.gmod",
        sha256=digest,
    )
    assert res["installed"]["id"] == "remote_mod"
    assert res["sha256"] == digest

    exported_path = tmp_path / "exports" / "remote_mod.gmod"
    exp = await call(c, "mods.export", id="remote_mod", path=str(exported_path))
    assert exp["id"] == "remote_mod" and exp["version"] == "1.0.0"
    assert exported_path.is_file()
    assert verify_archive(exported_path, expected_sha256=exp["sha256"]).id == "remote_mod"

    # CLI install from HTTPS URL + export.
    monkeypatch.setattr(cli, "_config", lambda: Config.load(config_dir))
    cli_out = tmp_path / "exports" / "cli_remote.gmod"
    for argv in (
        [
            "gothic-launcher",
            "mods",
            "install",
            "https://example.invalid/remote_mod-1.0.0.gmod",
            "--sha256",
            digest,
        ],
        ["gothic-launcher", "mods", "export", "remote_mod", str(cli_out)],
    ):
        monkeypatch.setattr(sys, "argv", argv)
        with pytest.raises(SystemExit) as exc:
            cli.main()
        assert exc.value.code == 0

    out = capsys.readouterr().out
    assert f"sha256={digest}" in out
    assert "Exported remote_mod@1.0.0" in out
    assert cli_out.read_bytes() == exported_path.read_bytes()


def test_sdk_v2_manifest_accepted_by_launcher(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods_v2"
    _write_mod(mods_dir, "valoria_addon", version="0.1.0", sdk_api="^4.0", title="Valoria Addon")
    _write_mod(mods_dir, "valoria_exact", version="0.1.0", sdk_api="^4.0", title="Valoria Exact")
    inv = inspect_mods(mods_dir)
    assert inv.errors == []
    assert sorted(inv.load_order) == ["valoria_addon", "valoria_exact"]


def test_sdk_v4_manifest_compat_and_rejection(tmp_path: Path) -> None:
    mods_ok = tmp_path / "mods_v4_ok"
    _write_mod(mods_ok, "next_v4", sdk_api="^4.0")
    _write_mod(mods_ok, "exact_v4", sdk_api="4.0.0")
    inv = inspect_mods(mods_ok)
    assert inv.errors == []
    assert sorted(inv.load_order) == ["exact_v4", "next_v4"]

    for idx, bad_ver in enumerate(("0.9.0", "^1.0", "^2.0", "^3.0", "4.1.0", "v4.0")):
        mods_bad = tmp_path / f"mods_bad_{idx}"
        _write_mod(mods_bad, f"bad_mod_{idx}", version="1.0.0", sdk_api=bad_ver)
        inv_bad = inspect_mods(mods_bad)
        assert inv_bad.load_order == []
        assert any("sdk_api" in err for err in inv_bad.errors)


def test_patch_provenance_parity_and_conflicts(tmp_path: Path) -> None:
    assert canonical_alias_id("gothic:itmw_1h_sld_sword") == "base_gothic:itmw_1h_sld_sword"
    assert canonical_alias_id("base_gothic:itmw_1h_sld_sword") == "base_gothic:itmw_1h_sld_sword"
    assert is_field_prefix_conflict("damage", "damage.edge")
    assert is_field_prefix_conflict("ingredients", "ingredients[ore]")
    assert not is_field_prefix_conflict("damage", "damage_total")
    assert fields_conflict("damage", "damage.edge")
    assert fields_conflict("damage.edge", "*")

    mods_dir = tmp_path / "mods_patch"
    mod_a = _write_mod(mods_dir, "patch_a", version="1.0.0", sdk_api="^4.0", patches=["patches/01_a.json"])
    mod_b = _write_mod(
        mods_dir,
        "patch_b",
        version="1.0.0",
        sdk_api="^4.0",
        load_after=["patch_a"],
        patches=["patches/02_b.json"],
    )

    (mod_a / "patches").mkdir()
    (mod_b / "patches").mkdir()
    (mod_a / "patches" / "01_a.json").write_text(
        json.dumps(
            {
                "patches": [
                    {
                        "domain": "items",
                        "target": "gothic:itmw_1h_sld_sword",
                        "op": "merge",
                        "set": {"damage": {"edge": 55, "blunt": 5}, "value": 120},
                    },
                    {
                        "domain": "items",
                        "target": "base_gothic:itmi_apple",
                        "op": "set",
                        "field": "damage",
                        "value": {"edge": 1},
                    },
                    {
                        "domain": "recipes",
                        "target": "base_gothic:rec_sword",
                        "op": "add_ingredient",
                        "item": "base_gothic:itmi_ore",
                        "count": 2,
                    },
                    {
                        "domain": "rules",
                        "target": "rules",
                        "op": "merge",
                        "set": {"progression": {"lp_per_level": 12}},
                    },
                    {
                        "domain": "guilds",
                        "target": "gothic:guild_config",
                        "op": "merge",
                        "set": {"max_guilds": 66},
                    },
                    {
                        "domain": "ou",
                        "target": "base_gothic:str_greet",
                        "op": "merge",
                        "set": {"text": "Hello"},
                    },
                ]
            }
        ),
        encoding="utf-8",
    )
    (mod_b / "patches" / "02_b.json").write_text(
        json.dumps(
            {
                "patches": [
                    {
                        "domain": "items",
                        "target": "base_gothic:itmw_1h_sld_sword",
                        "op": "merge",
                        "set": {"damage": {"edge": 70}},
                    },
                    {
                        "domain": "items",
                        "target": "gothic:itmi_apple",
                        "op": "merge",
                        "set": {"damage": {"edge": 3}},
                    },
                    {
                        "domain": "recipes",
                        "target": "base_gothic:rec_sword",
                        "op": "remove_ingredient",
                        "item": "base_gothic:itmi_ore",
                    },
                    {
                        "domain": "rules",
                        "target": "base_gothic:rules",
                        "op": "set",
                        "field": "progression.lp_per_level",
                        "value": 15,
                    },
                    {
                        "domain": "guilds",
                        "target": "base_gothic:guild_config",
                        "op": "set",
                        "field": "max_guilds",
                        "value": 70,
                    },
                    {
                        "domain": "strings",
                        "target": "base_gothic:str_greet",
                        "op": "disable",
                    },
                    {
                        "domain": "items",
                        "target": "gothic:itmw_1h_sld_sword",
                        "op": "remove",
                    },
                ]
            }
        ),
        encoding="utf-8",
    )

    inv = inspect_mods(mods_dir)
    assert inv.errors == []
    assert inv.load_order == ["patch_a", "patch_b"]
    diag = inv.patches
    assert diag.total_edits == 15
    conflict_keys = {(c.domain, c.target_id, c.field, c.previous_mod_id, c.mod_id) for c in diag.conflicts}
    assert ("items", "base_gothic:itmw_1h_sld_sword", "damage.edge", "patch_a", "patch_b") in conflict_keys
    assert ("items", "base_gothic:itmi_apple", "damage.edge", "patch_a", "patch_b") in conflict_keys
    assert (
        "recipes",
        "base_gothic:rec_sword",
        "ingredients[base_gothic:itmi_ore]",
        "patch_a",
        "patch_b",
    ) in conflict_keys
    assert ("rules", "base_gothic:rules", "progression.lp_per_level", "patch_a", "patch_b") in conflict_keys
    assert ("guilds", "guild_config", "max_guilds", "patch_a", "patch_b") in conflict_keys

    # strings default text normalization (`ou` -> `strings`, `text` -> `text.default`) and `disable`
    str_entries = [p for p in diag.provenance if p.target_id == "base_gothic:str_greet"]
    assert [(p.domain, p.field, p.op) for p in str_entries] == [
        ("strings", "text.default", "merge"),
        ("strings", "disabled", "disable"),
    ]

    # Per-mod counts and plain() serialization
    by_id = {m.id: m for m in inv.mods}
    assert by_id["patch_a"].patch_count == 8
    assert by_id["patch_b"].patch_count == 7
    assert by_id["patch_a"].conflict_count >= 5
    assert by_id["patch_b"].conflict_count >= 5
    plain = inv.plain()
    assert plain["patches"]["conflict_count"] == diag.conflict_count
    assert plain["patches"]["total_edits"] == 15
    assert len(plain["patches"]["conflicts"]) == diag.conflict_count

    # Direct scan_patch_provenance with `remove` `*` conflicting with another mod's field
    rem_a = tmp_path / "rem_a"
    rem_b = tmp_path / "rem_b"
    (rem_a / "patches").mkdir(parents=True)
    (rem_b / "patches").mkdir(parents=True)
    (rem_a / "patches" / "p.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmi_gold",
                "op": "set",
                "field": "value",
                "value": 2,
            }]
        }),
        encoding="utf-8",
    )
    (rem_b / "patches" / "p.json").write_text(
        json.dumps({"patches": [{"domain": "items", "target": "gothic:itmi_gold", "op": "remove"}]}),
        encoding="utf-8",
    )
    rem_diag = scan_patch_provenance([("rem_a", rem_a), ("rem_b", rem_b)])
    assert rem_diag.conflict_count == 1
    assert rem_diag.conflicts[0].field == "*"
    assert rem_diag.conflicts[0].previous_field == "value"
    assert rem_diag.conflicts[0].previous_mod_id == "rem_a"
    assert rem_diag.conflicts[0].mod_id == "rem_b"

    # Active standalone game package patches are included before add-ons so overrides surface as conflicts.
    sg_mods = tmp_path / "sg_mods"
    game_dir = _write_mod(
        sg_mods,
        "my_game",
        version="1.0.0",
        sdk_api="^4.0",
        kind="game",
        game={"entry_world": "w.zen"},
        patches=["patches/game_balance.json"],
    )
    addon_dir = _write_mod(
        sg_mods,
        "my_addon",
        version="1.0.0",
        sdk_api="^4.0",
        patches=["patches/addon_balance.json"],
    )
    (game_dir / "patches").mkdir()
    (addon_dir / "patches").mkdir()
    (game_dir / "patches" / "game_balance.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "my_game:sword",
                "op": "set",
                "field": "value",
                "value": 100,
            }]
        }),
        encoding="utf-8",
    )
    (addon_dir / "patches" / "addon_balance.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "my_game:sword",
                "op": "set",
                "field": "value",
                "value": 250,
            }]
        }),
        encoding="utf-8",
    )
    sg_inv = inspect_mods(sg_mods, active_game_dir=game_dir)
    assert sg_inv.patches.total_edits == 2
    assert sg_inv.patches.conflict_count == 1
    assert sg_inv.patches.conflicts[0].previous_mod_id == "my_game"
    assert sg_inv.patches.conflicts[0].mod_id == "my_addon"
    assert sg_inv.patches.conflicts[0].target_id == "my_game:sword"

    # Regression 1: Same-mod child edit before parent `set` still detects earlier cross-mod child conflict.
    pc_mods = tmp_path / "pc_mods"
    pc_a = _write_mod(pc_mods, "pc_a", version="1.0.0", sdk_api="^4.0", patches=["patches/a.json"])
    pc_b = _write_mod(
        pc_mods, "pc_b", version="1.0.0", sdk_api="^4.0", load_after=["pc_a"], patches=["patches/b.json"]
    )
    (pc_a / "patches").mkdir()
    (pc_b / "patches").mkdir()
    (pc_a / "patches" / "a.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmw_1h_sld_sword",
                "op": "merge",
                "set": {"damage": {"edge": 50}},
            }]
        }),
        encoding="utf-8",
    )
    (pc_b / "patches" / "b.json").write_text(
        json.dumps({
            "patches": [
                {
                    "domain": "items",
                    "target": "base_gothic:itmw_1h_sld_sword",
                    "op": "merge",
                    "set": {"damage": {"blunt": 10}},
                },
                {
                    "domain": "items",
                    "target": "base_gothic:itmw_1h_sld_sword",
                    "op": "set",
                    "field": "damage",
                    "value": {"edge": 90, "blunt": 20},
                },
            ]
        }),
        encoding="utf-8",
    )
    pc_inv = inspect_mods(pc_mods)
    assert pc_inv.patches.conflict_count == 1
    assert pc_inv.patches.conflicts[0].field == "damage"
    assert pc_inv.patches.conflicts[0].previous_field == "damage.edge"
    assert pc_inv.patches.conflicts[0].previous_mod_id == "pc_a"
    assert pc_inv.patches.conflicts[0].mod_id == "pc_b"

    # Regression 2: Domain inference reads manifest-declared custom filenames (e.g. data/weapons.json).
    inf_mods = tmp_path / "inf_mods"
    inf_base = _write_mod(inf_mods, "inf_base", version="1.0.0", sdk_api="^4.0", data=["data/weapons.json"])
    inf_p1 = _write_mod(
        inf_mods,
        "inf_p1",
        version="1.0.0",
        sdk_api="^4.0",
        load_after=["inf_base"],
        patches=["patches/p1.json"],
    )
    inf_p2 = _write_mod(
        inf_mods,
        "inf_p2",
        version="1.0.0",
        sdk_api="^4.0",
        load_after=["inf_p1"],
        patches=["patches/p2.json"],
    )
    (inf_base / "data").mkdir()
    (inf_base / "data" / "weapons.json").write_text(
        json.dumps({"items": [{"id": "inf_base:claymore", "name": "Claymore"}]}),
        encoding="utf-8",
    )
    (inf_p1 / "patches").mkdir()
    (inf_p2 / "patches").mkdir()
    # p1 omits `domain`; p2 specifies `domain: "items"` -> must infer "items" and detect conflict.
    (inf_p1 / "patches" / "p1.json").write_text(
        json.dumps({
            "patches": [{
                "target": "inf_base:claymore",
                "op": "set",
                "field": "base_value",
                "value": 300,
            }]
        }),
        encoding="utf-8",
    )
    (inf_p2 / "patches" / "p2.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "inf_base:claymore",
                "op": "set",
                "field": "base_value",
                "value": 450,
            }]
        }),
        encoding="utf-8",
    )
    inf_inv = inspect_mods(inf_mods)
    assert inf_inv.patches.conflict_count == 1
    assert inf_inv.patches.conflicts[0].domain == "items"
    assert inf_inv.patches.conflicts[0].target_id == "inf_base:claymore"
    assert inf_inv.patches.conflicts[0].previous_mod_id == "inf_p1"
    assert inf_inv.patches.conflicts[0].mod_id == "inf_p2"

    # Regression 3: Ingredient alias normalization (gothic:* vs base_gothic:*) detects conflict.
    ing_a = tmp_path / "ing_a"
    ing_b = tmp_path / "ing_b"
    (ing_a / "patches").mkdir(parents=True)
    (ing_b / "patches").mkdir(parents=True)
    (ing_a / "patches" / "p.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "recipes",
                "target": "base_gothic:rec_x",
                "op": "add_ingredient",
                "item": "gothic:itmi_gold",
                "count": 1,
            }]
        }),
        encoding="utf-8",
    )
    (ing_b / "patches" / "p.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "recipes",
                "target": "base_gothic:rec_x",
                "op": "remove_ingredient",
                "item": "base_gothic:itmi_gold",
            }]
        }),
        encoding="utf-8",
    )
    ing_diag = scan_patch_provenance([("ing_a", ing_a), ("ing_b", ing_b)])
    assert ing_diag.conflict_count == 1
    assert ing_diag.conflicts[0].field == "ingredients[base_gothic:itmi_gold]"

    # Regression 4: Security bound — 8,000 distinct keys on one target complete cleanly and stay capped.
    huge_dir = tmp_path / "huge_mod"
    (huge_dir / "patches").mkdir(parents=True)
    huge_set = {f"k_{i}": i for i in range(8000)}
    (huge_dir / "patches" / "huge.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmi_gold",
                "op": "merge",
                "set": huge_set,
            }]
        }),
        encoding="utf-8",
    )
    huge_diag = scan_patch_provenance([("huge_mod", huge_dir)])
    assert huge_diag.total_edits == mods.MAX_PATCH_PROVENANCE_EDITS
    assert huge_diag.conflict_count == 0

    # Regression 5: Undeclared files in patches/ are ignored when mod.json omits `patches`.
    un_mods = tmp_path / "undeclared_mods"
    un_a = _write_mod(un_mods, "un_a", version="1.0.0", sdk_api="^4.0", patches=["patches/a.json"])
    un_b = _write_mod(un_mods, "un_b", version="1.0.0", sdk_api="^4.0", load_after=["un_a"])
    (un_a / "patches").mkdir()
    (un_b / "patches").mkdir()
    (un_a / "patches" / "a.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmi_gold",
                "op": "set",
                "field": "value",
                "value": 5,
            }]
        }),
        encoding="utf-8",
    )
    (un_b / "patches" / "scratch.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmi_gold",
                "op": "set",
                "field": "value",
                "value": 99,
            }]
        }),
        encoding="utf-8",
    )
    un_inv = inspect_mods(un_mods)
    assert un_inv.patches.total_edits == 1
    assert un_inv.patches.conflict_count == 0

    # Regression 6: Security bound — 16 KB deep dotted field path stays bounded in length & depth.
    deep_dir = tmp_path / "deep_mod"
    (deep_dir / "patches").mkdir(parents=True)
    deep_field = ".".join(["a"] * 8000)
    (deep_dir / "patches" / "deep.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "items",
                "target": "base_gothic:itmi_gold",
                "op": "set",
                "field": deep_field,
                "value": 1,
            }]
        }),
        encoding="utf-8",
    )
    deep_diag = scan_patch_provenance([("deep_mod", deep_dir)], max_edits=1)
    assert deep_diag.total_edits == 1
    assert len(deep_diag.provenance[0].field) == mods.MAX_PATCH_FIELD_LEN

    # Regression 7: Standalone active `rules.id` (`demo:rules`) resolves `rules` alias to `demo:rules`.
    rules_mods = tmp_path / "rules_mods"
    r_game = _write_mod(
        rules_mods,
        "demo",
        version="1.0.0",
        sdk_api="^4.0",
        kind="game",
        game={"entry_world": "w.zen"},
        data=["data/rules.json"],
    )
    (r_game / "data").mkdir()
    (r_game / "data" / "rules.json").write_text(
        json.dumps({"rules": {"id": "demo:rules", "lp_per_level": 10}}),
        encoding="utf-8",
    )
    r_a = _write_mod(rules_mods, "r_a", version="1.0.0", sdk_api="^4.0", patches=["patches/a.json"])
    r_b = _write_mod(
        rules_mods, "r_b", version="1.0.0", sdk_api="^4.0", load_after=["r_a"], patches=["patches/b.json"]
    )
    (r_a / "patches").mkdir()
    (r_b / "patches").mkdir()
    (r_a / "patches" / "a.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "rules",
                "target": "rules",
                "op": "merge",
                "set": {"lp_per_level": 12},
            }]
        }),
        encoding="utf-8",
    )
    (r_b / "patches" / "b.json").write_text(
        json.dumps({
            "patches": [{
                "domain": "rules",
                "target": "demo:rules",
                "op": "set",
                "field": "lp_per_level",
                "value": 15,
            }]
        }),
        encoding="utf-8",
    )
    r_inv = inspect_mods(rules_mods, active_game_dir=r_game)
    assert r_inv.patches.conflict_count == 1
    assert r_inv.patches.conflicts[0].target_id == "demo:rules"
    assert r_inv.patches.conflicts[0].previous_mod_id == "r_a"
    assert r_inv.patches.conflicts[0].mod_id == "r_b"

    # Regression 8 (#2191): _expand_patch_fields respects remaining max_edits budget,
    # and oversized patch files are skipped.
    huge_set = {f"k{i}": i for i in range(500)}
    bounded_fields = mods._expand_patch_fields(
        "items", "merge", {"target": "base_gothic:itmi_gold", "set": huge_set}, max_fields=7
    )
    assert len(bounded_fields) == 7

    big_dir = tmp_path / "big_patch_mod"
    (big_dir / "patches").mkdir(parents=True)
    big_file = big_dir / "patches" / "huge.json"
    big_file.write_bytes(b" " * (mods.MAX_PATCH_FILE_BYTES + 16))
    big_diag = scan_patch_provenance([("big_patch_mod", big_dir)])
    assert big_diag.total_edits == 0


@pytest.mark.parametrize(
    "order",
    [
        ("gothic_launcher.mod_patches", "gothic_launcher.mod_archives"),
        ("gothic_launcher.mod_archives", "gothic_launcher.mod_patches"),
    ],
)
def test_mods_split_imports_reexports_and_all(order: tuple[str, str]) -> None:
    src_dir = str(Path(__file__).resolve().parents[1] / "src")
    existing_py_path = os.environ.get("PYTHONPATH")
    py_path = os.pathsep.join([src_dir, existing_py_path]) if existing_py_path else src_dir
    script = (
        "import importlib, sys; "
        f"first, second = {order!r}; "
        "importlib.import_module(first); "
        "assert 'gothic_launcher.mods' not in sys.modules; "
        "importlib.import_module(second); "
        "assert 'gothic_launcher.mods' not in sys.modules; "
        "mods_mod = importlib.import_module('gothic_launcher.mods'); "
        "assert hasattr(mods_mod, 'inspect_mods')"
    )
    subprocess.run(
        [sys.executable, "-c", script],
        check=True,
        env={**os.environ, "PYTHONPATH": py_path},
        capture_output=True,
        text=True,
    )

    patch_public = (
        "MAX_INFER_JSON_BYTES",
        "MAX_PATCH_FIELD_DEPTH",
        "MAX_PATCH_FIELD_LEN",
        "MAX_PATCH_FILE_BYTES",
        "MAX_PATCH_PROVENANCE_EDITS",
        "PatchConflictEntry",
        "PatchDiagnostics",
        "PatchProvenanceEntry",
        "canonical_alias_id",
        "fields_conflict",
        "is_field_prefix_conflict",
        "scan_patch_provenance",
    )
    archive_public = (
        "ArchiveMeta",
        "DETERMINISTIC_ZIP_TIME",
        "ExportResult",
        "FORBIDDEN_PACK_EXTS",
        "MAX_ARCHIVE_DOWNLOAD_BYTES",
        "MAX_ARCHIVE_UNCOMPRESSED_BYTES",
        "SHA256_RE",
        "export_mod",
        "install_archive",
        "install_from_url",
        "normalize_sha256",
        "remove_mod",
        "sha256_file",
        "verify_archive",
    )
    retained_public = (
        "MODS_DIR",
        "MOD_ID_RE",
        "SDK_API_RE",
        "ModError",
        "ModInfo",
        "ModInventory",
        "effective_mods_dir",
        "ensure_mods_dir",
        "has_installed_mods",
        "installed_games",
        "resolve_game_profile",
        "inspect_mods",
        "toggle_mod",
    )

    for name in (*patch_public, "_expand_patch_fields"):
        assert getattr(mods, name) is getattr(mod_patches, name)
    for name in (*archive_public, "urllib"):
        assert getattr(mods, name) is getattr(mod_archives, name)
    assert mods.urllib.request is mod_archives.urllib.request

    expected_all = set(retained_public) | set(patch_public) | set(archive_public)
    assert set(mods.__all__) == expected_all
    assert all(hasattr(mods, name) for name in mods.__all__)
    assert "_expand_patch_fields" not in mods.__all__
    assert "urllib" not in mods.__all__
