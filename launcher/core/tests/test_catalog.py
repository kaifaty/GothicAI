from __future__ import annotations

import hashlib
import io
import json
import sys
import zipfile
from pathlib import Path

import pytest

from gothic_launcher import catalog, checks, cli
from gothic_launcher.catalog import (
    DEFAULT_CATALOG_URL,
    fetch_catalog,
    install_from_catalog,
    resolve_catalog_install_plan,
    resolve_catalog_url,
)
from gothic_launcher.control import Control
from gothic_launcher.mods import ModError, inspect_mods
from gothic_launcher.settings import Config
from tests.test_control import Window, call


class _FakeResp:
    def __init__(self, payload: bytes) -> None:
        self._buf = io.BytesIO(payload)
        self.headers = {"Content-Length": str(len(payload))}

    def read(self, n: int = -1) -> bytes:
        return self._buf.read(n)

    def __enter__(self) -> _FakeResp:
        return self

    def __exit__(self, *_exc) -> None:
        self._buf.close()


def _make_gmod_bytes(mod_id: str, version: str = "1.0.0", **extra) -> tuple[bytes, str]:
    buf = io.BytesIO()
    manifest = {"id": mod_id, "version": version, "sdk_api": "^1.4", **extra}
    with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr(f"{mod_id}/mod.json", json.dumps(manifest))
        zf.writestr(f"{mod_id}/scripts/main.luau", f'-- {mod_id} {version}\n')
    raw = buf.getvalue()
    return raw, hashlib.sha256(raw).hexdigest()


def test_resolve_catalog_url_variants() -> None:
    assert resolve_catalog_url(None) == DEFAULT_CATALOG_URL
    assert resolve_catalog_url("   ") == DEFAULT_CATALOG_URL
    assert (
        resolve_catalog_url("github:kaifaty/GothicAI")
        == "https://github.com/kaifaty/GothicAI/releases/download/mods-catalog/catalog.json"
    )
    assert (
        resolve_catalog_url("github:alice/gothic-mods@v2.0")
        == "https://github.com/alice/gothic-mods/releases/download/v2.0/catalog.json"
    )
    assert (
        resolve_catalog_url("https://mods.example.invalid/catalog.json")
        == "https://mods.example.invalid/catalog.json"
    )
    with pytest.raises(ModError, match="https://"):
        resolve_catalog_url("http://mods.example.invalid/catalog.json")
    with pytest.raises(ModError, match="https://"):
        resolve_catalog_url("file:///etc/passwd")
    with pytest.raises(ModError, match="GitHub"):
        resolve_catalog_url("github:badformat")


def test_fetch_catalog_validates_and_marks_statuses(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    # Pre-install mod_base v1.0.0 and mod_old v0.9.0
    for mid, ver in (("mod_base", "1.0.0"), ("mod_old", "0.9.0")):
        d = mods_dir / mid
        d.mkdir(parents=True)
        (d / "mod.json").write_text(
            json.dumps({"id": mid, "version": ver, "sdk_api": "^1.4"}), encoding="utf-8"
        )

    payload = json.dumps(
        {
            "schema_version": 1,
            "mods": [
                {
                    "id": "mod_base",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "title": "Base Mod",
                    "url": "https://example.invalid/mod_base-1.0.0.gmod",
                    "sha256": "a" * 64,
                    "size_bytes": 1024,
                },
                {
                    "id": "mod_old",
                    "version": "1.2.0",
                    "sdk_api": "^1.4",
                    "title": "Updatable Mod",
                    "url": "https://example.invalid/mod_old-1.2.0.gmod",
                    "sha256": "b" * 64,
                    "size_bytes": 2048,
                },
                {
                    "id": "mod_new",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "title": "Brand New",
                    "dependencies": ["mod_base"],
                    "url": "https://example.invalid/mod_new-1.0.0.gmod",
                    "sha256": "c" * 64,
                    "size_bytes": 512,
                },
            ],
        }
    ).encode("utf-8")

    view = fetch_catalog(
        "github:kaifaty/GothicAI", mods_dir, _opener=lambda _req, timeout=15.0: _FakeResp(payload)
    )
    by_id = {m.id: m for m in view.mods}
    assert by_id["mod_base"].status == "installed"
    assert by_id["mod_old"].status == "update_available"
    assert by_id["mod_old"].installed_version == "0.9.0"
    assert by_id["mod_new"].status == "not_installed"

    # Reject non-HTTPS package URL inside catalog.
    bad_http = json.dumps(
        {
            "schema_version": 1,
            "mods": [
                {
                    "id": "evil_mod",
                    "version": "1.0.0",
                    "url": "http://example.invalid/evil.gmod",
                    "sha256": "a" * 64,
                }
            ],
        }
    ).encode("utf-8")
    with pytest.raises(ModError, match="https://"):
        fetch_catalog(None, mods_dir, _opener=lambda _req, timeout=15.0: _FakeResp(bad_http))

    # Reject missing SHA-256.
    no_sha = json.dumps(
        {
            "schema_version": 1,
            "mods": [{"id": "nosha", "version": "1.0.0", "url": "https://example.invalid/nosha.gmod"}],
        }
    ).encode("utf-8")
    with pytest.raises(ModError, match="sha256"):
        fetch_catalog(None, mods_dir, _opener=lambda _req, timeout=15.0: _FakeResp(no_sha))

    # Reject oversized catalog.
    with pytest.raises(ModError, match="превышает лимит"):
        fetch_catalog(
            None,
            mods_dir,
            max_bytes=16,
            _opener=lambda _req, timeout=15.0: _FakeResp(payload),
        )


def test_install_from_catalog_resolves_dependencies_and_detects_cycles(tmp_path: Path) -> None:
    mods_dir = tmp_path / "mods"
    base_bytes, base_sha = _make_gmod_bytes("core_lib", "1.0.0", title="Core Lib")
    mid_bytes, mid_sha = _make_gmod_bytes("forge_mid", "1.0.0", title="Forge Mid", dependencies=["core_lib"])
    top_bytes, top_sha = _make_gmod_bytes("ember_top", "2.0.0", title="Ember Top", dependencies=["forge_mid"])

    cat_payload = json.dumps(
        {
            "schema_version": 1,
            "mods": [
                {
                    "id": "core_lib",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "title": "Core Lib",
                    "url": "https://example.invalid/core_lib.gmod",
                    "sha256": base_sha,
                    "size_bytes": len(base_bytes),
                },
                {
                    "id": "forge_mid",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "title": "Forge Mid",
                    "dependencies": ["core_lib"],
                    "url": "https://example.invalid/forge_mid.gmod",
                    "sha256": mid_sha,
                    "size_bytes": len(mid_bytes),
                },
                {
                    "id": "ember_top",
                    "version": "2.0.0",
                    "sdk_api": "^1.4",
                    "title": "Ember Top",
                    "dependencies": ["forge_mid"],
                    "url": "https://example.invalid/ember_top.gmod",
                    "sha256": top_sha,
                    "size_bytes": len(top_bytes),
                },
                {
                    "id": "cyc_a",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "dependencies": ["cyc_b"],
                    "url": "https://example.invalid/cyc_a.gmod",
                    "sha256": "1" * 64,
                },
                {
                    "id": "cyc_b",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "dependencies": ["cyc_a"],
                    "url": "https://example.invalid/cyc_b.gmod",
                    "sha256": "2" * 64,
                },
                {
                    "id": "broken_dep",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "dependencies": ["ghost_mod"],
                    "url": "https://example.invalid/broken.gmod",
                    "sha256": "3" * 64,
                },
            ],
        }
    ).encode("utf-8")

    routes = {
        DEFAULT_CATALOG_URL: cat_payload,
        "https://example.invalid/core_lib.gmod": base_bytes,
        "https://example.invalid/forge_mid.gmod": mid_bytes,
        "https://example.invalid/ember_top.gmod": top_bytes,
    }

    def fake_open(req, timeout=30.0):
        return _FakeResp(routes[req.full_url])

    installed, view = install_from_catalog(None, "ember_top", mods_dir, _opener=fake_open)
    assert [m.id for m in installed] == ["core_lib", "forge_mid", "ember_top"]
    inv = inspect_mods(mods_dir)
    assert inv.load_order == ["core_lib", "forge_mid", "ember_top"]
    by_id = {m.id: m for m in view.mods}
    assert by_id["ember_top"].status == "installed"
    assert by_id["core_lib"].status == "installed"

    with pytest.raises(ModError, match="Циклическая"):
        resolve_catalog_install_plan(view, "cyc_a", set())
    with pytest.raises(ModError, match="отсутствующую зависимость"):
        resolve_catalog_install_plan(view, "broken_dep", set())


async def test_control_rpc_and_cli_catalog(tmp_path: Path, monkeypatch, capsys) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    mods_dir = tmp_path / "mods"
    config_dir = tmp_path / "cfg"
    config_dir.mkdir()
    (config_dir / "settings.toml").write_text(
        f'[mods]\ndir = "{mods_dir.as_posix()}"\ncatalog_url = "github:kaifaty/GothicAI"\n'
        f'[paths]\ngame_home = "{(tmp_path / "game").as_posix()}"\n',
        encoding="utf-8",
    )

    mod_bytes, mod_sha = _make_gmod_bytes("store_demo", "1.0.0", title="Store Demo")
    cat_payload = json.dumps(
        {
            "schema_version": 1,
            "mods": [
                {
                    "id": "store_demo",
                    "version": "1.0.0",
                    "sdk_api": "^1.4",
                    "title": "Store Demo",
                    "url": "https://example.invalid/store_demo-1.0.0.gmod",
                    "sha256": mod_sha,
                    "size_bytes": len(mod_bytes),
                }
            ],
        }
    ).encode("utf-8")
    routes = {
        DEFAULT_CATALOG_URL: cat_payload,
        "https://example.invalid/store_demo-1.0.0.gmod": mod_bytes,
    }
    monkeypatch.setattr(
        catalog.urllib.request, "urlopen", lambda req, timeout=30.0: _FakeResp(routes[req.full_url])
    )
    from gothic_launcher import mods as mods_mod
    monkeypatch.setattr(
        mods_mod.urllib.request, "urlopen", lambda req, timeout=30.0: _FakeResp(routes[req.full_url])
    )

    window = Window()
    c = Control(
        window, config_dir=config_dir, state_file=tmp_path / "launcher.json", log_root=tmp_path / "logs"
    )
    listed = await call(c, "mods.catalog")
    assert listed["mods"][0]["id"] == "store_demo"
    assert listed["mods"][0]["status"] == "not_installed"

    inst = await call(c, "mods.install_catalog", id="store_demo")
    assert [m["id"] for m in inst["installed"]] == ["store_demo"]
    assert inst["catalog"]["mods"][0]["status"] == "installed"
    assert [m["id"] for m in inst["inventory"]["mods"]] == ["store_demo"]

    monkeypatch.setattr(cli, "_config", lambda: Config.load(config_dir))
    for argv in (
        ["gothic-launcher", "mods", "catalog", "--json"],
        ["gothic-launcher", "mods", "install-catalog", "store_demo"],
    ):
        monkeypatch.setattr(sys, "argv", argv)
        with pytest.raises(SystemExit) as exc:
            cli.main()
        assert exc.value.code == 0

    out = capsys.readouterr().out
    assert '"id": "store_demo"' in out
    assert "Installed store_demo@1.0.0" in out


async def test_catalog_game_kind_install_and_control_games_list(tmp_path: Path, monkeypatch) -> None:
    monkeypatch.setattr(checks, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    mods_dir = tmp_path / "mods"
    config_dir = tmp_path / "cfg"
    config_dir.mkdir()
    (config_dir / "settings.toml").write_text(
        f'[mods]\ndir = "{mods_dir.as_posix()}"\ncatalog_url = "github:kaifaty/GothicAI"\n'
        f'[paths]\ngame_home = "{(tmp_path / "game").as_posix()}"\n',
        encoding="utf-8",
    )

    game_buf = io.BytesIO()
    with zipfile.ZipFile(game_buf, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr(
            "ashvale_demo/mod.json",
            json.dumps(
                {
                    "id": "ashvale_demo",
                    "version": "1.0.0",
                    "kind": "game",
                    "sdk_api": "^2.0",
                    "title": "Долина Эшвейл",
                    "game": {"entry_world": "ASHVALE.ZEN", "ai_pack": "ai"},
                }
            ),
        )
        zf.writestr(
            "ashvale_demo/ai/world.json",
            json.dumps({"id": "ashvale_demo", "title": "Долина Эшвейл"}),
        )
    game_bytes = game_buf.getvalue()
    game_sha = hashlib.sha256(game_bytes).hexdigest()

    cat_payload = json.dumps(
        {
            "schema_version": 1,
            "mods": [
                {
                    "id": "ashvale_demo",
                    "version": "1.0.0",
                    "sdk_api": "^2.0",
                    "kind": "game",
                    "title": "Долина Эшвейл",
                    "url": "https://example.invalid/ashvale_demo-1.0.0.gmod",
                    "sha256": game_sha,
                    "size_bytes": len(game_bytes),
                }
            ],
        }
    ).encode("utf-8")
    routes = {
        DEFAULT_CATALOG_URL: cat_payload,
        "https://example.invalid/ashvale_demo-1.0.0.gmod": game_bytes,
    }
    monkeypatch.setattr(
        catalog.urllib.request, "urlopen", lambda req, timeout=30.0: _FakeResp(routes[req.full_url])
    )
    from gothic_launcher import mods as mods_mod
    monkeypatch.setattr(
        mods_mod.urllib.request, "urlopen", lambda req, timeout=30.0: _FakeResp(routes[req.full_url])
    )

    window = Window()
    c = Control(
        window, config_dir=config_dir, state_file=tmp_path / "launcher.json", log_root=tmp_path / "logs"
    )
    listed = await call(c, "mods.catalog")
    assert listed["mods"][0]["id"] == "ashvale_demo"
    assert listed["mods"][0]["kind"] == "game"
    assert listed["mods"][0]["status"] == "not_installed"

    inst = await call(c, "mods.install_catalog", id="ashvale_demo")
    assert [m["id"] for m in inst["installed"]] == ["ashvale_demo"]
    assert inst["installed"][0]["kind"] == "game"
    assert inst["catalog"]["mods"][0]["status"] == "installed"
    assert [g["id"] for g in inst["inventory"]["games"]] == ["ashvale_demo"]
    assert inst["inventory"]["mods"] == []

    st = await call(c, "settings.set", key="game.profile", value="ashvale_demo")
    assert st["settings"]["game"]["profile"] == "ashvale_demo"

    # Removing the active standalone game resets game.profile back to None.
    after_rm = await call(c, "mods.remove", id="ashvale_demo")
    assert after_rm["games"] == []
    assert Config.load(config_dir).settings.game.profile is None

