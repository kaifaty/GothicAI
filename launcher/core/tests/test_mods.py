import ast
import hashlib
import io
import json
import sys
import zipfile
from dataclasses import replace
from pathlib import Path

import pytest

from gothic_launcher import checks, cli, mods
from gothic_launcher.commands import Layout, Ports, child_env, game, services
from gothic_launcher.control import Control
from gothic_launcher.mods import (
    FORBIDDEN_PACK_EXTS,
    ModError,
    export_mod,
    inspect_mods,
    install_archive,
    install_from_url,
    remove_mod,
    toggle_mod,
    verify_archive,
)
from gothic_launcher.settings import Config
from tests.test_control import Window, call

PORTS = Ports(server=50001, asr=50002, tts=50003)
LAYOUT = Layout(
    Path("/repo"), Path("/bin/uv"), Path("/repo/Gothic2Notr"), Path("/games/G2"), Path("/home/game")
)


def _write_mod(root: Path, mod_id: str, **extra) -> Path:
    mod_dir = root / mod_id
    mod_dir.mkdir(parents=True, exist_ok=True)
    manifest = {"id": mod_id, "version": "1.0.0", "sdk_api": "1.0.0", **extra}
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


def test_install_archive_validates_replaces_and_rejects_unsafe(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    archive = _pack_zip(
        tmp_path / "ember_v1.gmod",
        {
            "ember_mod/mod.json": json.dumps({"id": "ember_mod", "version": "1.0.0", "sdk_api": "1.0.0"}),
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
            "mod.json": json.dumps({"id": "ember_mod", "version": "1.1.0", "sdk_api": "1.0.0"}),
            "scripts/init.luau": "-- v2\n",
        },
    )
    info2 = install_archive(archive_v2, mods_dir)
    assert info2.version == "1.1.0" and info2.has_content is False
    assert (mods_dir / "ember_mod" / "scripts" / "init.luau").read_text(encoding="utf-8") == "-- v2\n"

    # Reject path traversal.
    bad_traversal = _pack_zip(
        tmp_path / "traversal.gmod",
        {
            "evil/mod.json": json.dumps({"id": "evil", "version": "1.0.0", "sdk_api": "1.0.0"}),
            "../outside.txt": "nope",
        },
    )
    with pytest.raises(ModError, match="Небезопасный путь"):
        install_archive(bad_traversal, mods_dir)

    # Reject forbidden original/source asset formats.
    bad_asset = _pack_zip(
        tmp_path / "forbidden.gmod",
        {
            "stolen/mod.json": json.dumps({"id": "stolen", "version": "1.0.0", "sdk_api": "1.0.0"}),
            "stolen/content/Worlds.vdf": b"VDF",
        },
    )
    with pytest.raises(ModError, match="запрещённый формат"):
        install_archive(bad_asset, mods_dir)

    # Reject broken JSON inside archive.
    bad_json = _pack_zip(
        tmp_path / "broken_json.gmod",
        {
            "broken/mod.json": json.dumps({"id": "broken", "version": "1.0.0", "sdk_api": "1.0.0"}),
            "broken/content/meshes/meshes.json": "{not json",
        },
    )
    with pytest.raises(ModError, match="Некорректный JSON"):
        install_archive(bad_json, mods_dir)

    # Reject symlink member.
    symlink_zip = tmp_path / "symlink.gmod"
    with zipfile.ZipFile(symlink_zip, "w") as zf:
        zf.writestr("sym/mod.json", json.dumps({"id": "sym", "version": "1.0.0", "sdk_api": "1.0.0"}))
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

    # Game gets OPENGOTHIC_MODS + OPENGOTHIC_MODS_DISABLED; server does NOT get --no-mods.
    g = game(reloaded, LAYOUT, PORTS)
    assert g.env["OPENGOTHIC_MODS"] == str(mods_dir)
    assert g.env["OPENGOTHIC_MODS_DISABLED"] == "faulty_listener"
    srv = next(p for p in services(reloaded, LAYOUT, PORTS, tmp_path) if p.name == "server")
    assert "--no-mods" not in srv.argv

    # Disabling master switch omits OPENGOTHIC_MODS and passes --no-mods to server.
    reloaded.set("mods.enabled", False)
    g_off = game(reloaded, replace(LAYOUT, mods_dir=mods_dir), PORTS)
    assert "OPENGOTHIC_MODS" not in g_off.env
    assert "OPENGOTHIC_MODS_DISABLED" not in g_off.env
    srv_off = next(p for p in services(reloaded, LAYOUT, PORTS, tmp_path) if p.name == "server")
    assert "--no-mods" in srv_off.argv

    # Inherited shell OPENGOTHIC_MODS* are stripped by child_env.
    monkeypatch.setenv("OPENGOTHIC_MODS", "/shell/mods")
    monkeypatch.setenv("OPENGOTHIC_MODS_DISABLED", "shell_mod")
    env = child_env({})
    assert "OPENGOTHIC_MODS" not in env and "OPENGOTHIC_MODS_DISABLED" not in env

    # .env import maps OPENGOTHIC_MODS -> mods.dir.
    dotenv = tmp_path / ".env"
    dotenv.write_text(f"OPENGOTHIC_MODS={mods_dir}\n", encoding="utf-8")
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
        {"forge_mod/mod.json": json.dumps({"id": "forge_mod", "version": "1.0.0", "sdk_api": "1.0.0"})},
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
        {"demo_mod/mod.json": json.dumps({"id": "demo_mod", "version": "1.2.0", "sdk_api": "1.0.0"})},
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
        "ember_smithing", "guild_renown", "faulty_listener", "forge_trial", "ember_combat",
    }
    assert inv.load_order.index("ember_smithing") < inv.load_order.index("forge_trial")
    assert inv.load_order.index("forge_trial") < inv.load_order.index("ember_combat")
    by_id = {m.id: m for m in inv.mods}
    assert by_id["ember_smithing"].has_content is True
    assert by_id["forge_trial"].sdk_api == "^1.0"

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

    # Dict-style dependencies + base_gothic always-first ordering match C++ ContentRegistry.
    custom = tmp_path / "custom"
    _write_mod(custom, "zeta_mod", sdk_api="^1.0", dependencies={"alpha_dep": "^1.0"})
    _write_mod(custom, "alpha_dep", sdk_api="1.0")
    _write_mod(custom, "base_gothic", sdk_api="1.0.0")
    inv2 = inspect_mods(custom)
    assert inv2.errors == []
    assert inv2.load_order == ["base_gothic", "alpha_dep", "zeta_mod"]


async def test_mods_dir_pointing_to_file_is_rejected_and_ensure_dir_creates(
    tmp_path: Path, monkeypatch
) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    pkg = _pack_zip(
        tmp_path / "ember.gmod",
        {"ember_mod/mod.json": json.dumps({"id": "ember_mod", "version": "1.0.0", "sdk_api": "1.0.0"})},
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
        sdk_api="^1.3",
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
        {"remote_mod/mod.json": json.dumps({"id": "remote_mod", "version": "1.0.0", "sdk_api": "^1.3"})},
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
    _write_mod(mods_dir, "valoria_addon", version="0.1.0", sdk_api="^2.0", title="Valoria Addon")
    _write_mod(mods_dir, "valoria_exact", version="0.1.0", sdk_api="2.0.0", title="Valoria Exact")
    inv = inspect_mods(mods_dir)
    assert inv.errors == []
    assert sorted(inv.load_order) == ["valoria_addon", "valoria_exact"]
