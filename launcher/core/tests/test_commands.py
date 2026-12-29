import json
import os
import shutil
import sys
import time
from dataclasses import replace
from pathlib import Path
from zipfile import ZipFile

import pytest

from gothic_launcher import checks, cli, commands
from gothic_launcher.commands import (
    LaunchError,
    Layout,
    Ports,
    child_env,
    content_env,
    default_game_bin,
    default_hd_textures,
    default_log_root,
    find_layout,
    game,
    latest_save,
    preparation,
    services,
)
from gothic_launcher.settings import Config
from gothic_launcher.state import SessionFile
from tests.test_checks import _ready_base

# POSIX path literals, symlinks and the Linux credential path; Windows has test_windows.py
posix_only = pytest.mark.skipif(sys.platform == "win32", reason="POSIX paths")

PORTS = Ports(server=50001, asr=50002, tts=50003)
LAYOUT = Layout(
    Path("/repo"), Path("/bin/uv"), Path("/repo/Gothic2Notr"), Path("/games/G2"), Path("/home/game")
)


@pytest.fixture
def config(tmp_path):
    return Config.load(tmp_path)


def by_name(procs):
    return {p.name: p for p in procs}


@posix_only
def test_services_get_their_settings_and_find_each_other(config, tmp_path):
    config.set("voice.provider", "voxtral")
    config.set("voice.voxtral_url", "http://gpu:47830")
    config.set("voice.laughter_url", "http://laughter:47838")
    config.set("tts.provider", "voxcpm")
    config.set("tts.fallback", "none")
    config.set("tts.loudness", "-16")
    config.set("llm.model", "gpt-6.1-sol")
    config.set("llm.decider_url", "ws://gpu:47832")
    config.set("llm.embed_url", "http://gpu:47837")
    config.set("llm.quick_url", "http://gpu:47834/v1")
    config.set("llm.body_url", "tcp://gpu:47835")
    config.set("secrets.inworld_api_key", "iw-secret")
    config.set("secrets.openai_api_key", "sk-secret")
    config.set("tts.a2f_url", "http://gpu:47839")
    config.set("tts.a2f_emotions", {"friendly": "joy:0.4", "pain": ""})

    procs = services(config, LAYOUT, PORTS, tmp_path)

    assert [p.name for p in procs] == ["asr", "tts", "server"]
    asr, tts, server = by_name(procs).values()
    assert asr.argv[:5] == ["/bin/uv", "run", "--project", "/repo/asr-service", "gothic-asr"]
    assert asr.argv[5:] == [
        "serve", "--port", "50002", "--provider", "voxtral", "--fallback", "chatgpt",
        "--laughter-url", "http://laughter:47838",
    ]
    assert asr.env["GOTHIC_VOXTRAL_URL"] == "http://gpu:47830"
    assert tts.argv[5:] == [
        "serve",
        "--port",
        "50003",
        "--provider",
        "voxcpm",
        "--fallback",
        "none",
        "--game-dir",
        "/games/G2",
        "--loudness=-16",
    ]
    assert tts.env["INWORLD_API_KEY"] == "iw-secret"
    assert server.env["GOTHIC_DUB_LANG"] == "ru"
    polish = replace(LAYOUT, stock_program=commands.POLISH_STOCK_PROGRAM)
    automatic = game(config, polish, PORTS)
    assert automatic.env["GOTHIC_DUB_LANG"] == "pl" and "GAME_LANG" not in automatic.env
    config.set("game.language", "ru")
    engine = game(config, polish, PORTS)
    assert engine.env["GOTHIC_DUB_LANG"] == "pl" and engine.env["GAME_LANG"] == "ru"
    for service in services(config, polish, PORTS, tmp_path):
        assert service.env["GOTHIC_DUB_LANG"] == "pl"
        assert service.env["GAME_LANG"] == "ru"
    assert server.health == "http://127.0.0.1:50001/health" and server.cwd == tmp_path
    args = server.argv
    assert args[args.index("--asr-url") + 1] == "ws://127.0.0.1:50002"
    assert args[args.index("--tts-url") + 1] == "ws://127.0.0.1:50003"
    assert args[args.index("--model") + 1] == "gpt-6.1-sol" and "--no-console" in args
    assert args[args.index("--decider-url") + 1] == "ws://gpu:47832"
    assert args[args.index("--embed-url") + 1] == "http://gpu:47837"
    assert args[args.index("--quick-url") + 1] == "http://gpu:47834/v1" and "--no-quick" not in args
    assert args[args.index("--body-url") + 1] == "tcp://gpu:47835"
    assert args[args.index("--game-dir") + 1] == "/games/G2"
    assert args[args.index("--a2f") + 1] == "service" and args[args.index("--a2f-timeout") + 1] == "1"
    assert args[args.index("--a2f-timeout-per-s") + 1] == "0.2"
    assert args[args.index("--a2f-url") + 1] == "http://gpu:47839"
    assert [a for a in args if a.startswith("--a2f-emotion")] == [
        "--a2f-emotion=friendly=joy:0.4", "--a2f-emotion=pain=",
    ]
    for p in procs:  # keys never in argv: they would end up in logs and `ps`
        assert not any("secret" in a for a in p.argv)
    config.set("tts.original_voices", False)
    disabled = by_name(services(config, LAYOUT, PORTS, tmp_path))["tts"]
    assert "--no-original-voices" in disabled.argv
    assert disabled.argv[disabled.argv.index("--game-dir") + 1] == "/games/G2"


@pytest.mark.parametrize(
    "decider,expected",
    [(None, None), ("ws://gpu:47832/decide", "http://gpu:47838"),
     ("ws://[::1]:47832/decide", "http://[::1]:47838")],
)
def test_laughter_address_defaults_to_the_decider_host(config, tmp_path, decider, expected):
    config.set("llm.decider_url", decider)
    asr = by_name(services(config, LAYOUT, PORTS, tmp_path))["asr"]
    if expected is None:
        assert "--laughter-url" not in asr.argv
    else:
        assert asr.argv[asr.argv.index("--laughter-url") + 1] == expected


@pytest.mark.parametrize("key", [None, "iw-secret"])
def test_inworld_asr_gets_the_shared_key_when_set(config, tmp_path, key):
    config.set("voice.provider", "inworld")
    config.set("secrets.inworld_api_key", key)
    procs = by_name(services(config, LAYOUT, PORTS, tmp_path))
    asr = procs["asr"]
    assert asr.argv[5:] == ["serve", "--port", "50002", "--provider", "inworld", "--fallback", "chatgpt"]
    for name in ("asr", "tts"):
        if key:
            assert procs[name].env["INWORLD_API_KEY"] == key
        else:
            assert "INWORLD_API_KEY" not in procs[name].env
        assert not any("secret" in arg for arg in procs[name].argv)


def test_saved_voxtral_provider_is_not_replaced_or_rewritten(tmp_path):
    settings_file = tmp_path / "settings.toml"
    saved = '[voice]\nprovider = "voxtral"\nvoxtral_url = "http://gpu:47830"\n'
    settings_file.write_text(saved)
    config, imported = commands.load_config(tmp_path)
    assert imported is None
    assert config.settings.voice.provider == "voxtral"
    assert settings_file.read_text() == saved
    asr = by_name(services(config, LAYOUT, PORTS, tmp_path))["asr"]
    assert asr.argv[asr.argv.index("--provider") + 1] == "voxtral"
    assert asr.env["GOTHIC_VOXTRAL_URL"] == "http://gpu:47830"


def test_voice_and_npc_voices_can_be_off(config, tmp_path):
    config.set("voice.enabled", "false")
    config.set("tts.enabled", "false")
    procs = services(config, LAYOUT, PORTS, tmp_path)
    assert [p.name for p in procs] == ["server"]
    assert "--no-voice" in procs[0].argv and "--no-tts" in procs[0].argv
    assert "--no-player-face" not in procs[0].argv
    config.set("voice.player_face", False)
    assert "--no-player-face" in services(config, LAYOUT, PORTS, tmp_path)[0].argv


def test_the_quick_model_is_on_unless_turned_off(config, tmp_path):
    assert "--no-quick" not in by_name(services(config, LAYOUT, PORTS, tmp_path))["server"].argv
    config.set("llm.quick", "false")
    assert "--no-quick" in by_name(services(config, LAYOUT, PORTS, tmp_path))["server"].argv


@pytest.mark.parametrize("policy", ["engine", "service"])
def test_body_policy_is_passed_without_requiring_a_service_url(config, tmp_path, policy):
    config.set("llm.body_policy", policy)
    args = by_name(services(config, LAYOUT, PORTS, tmp_path))["server"].argv
    assert args[args.index("--body-policy") + 1] == policy
    assert "--body-url" not in args and "--no-neural-body" not in args


@posix_only
def test_the_game_runs_in_its_home_and_finds_the_server(config):
    config.set("game.chat_scale", "1.5")
    g = game(config, LAYOUT, PORTS)
    assert g.argv == ["/repo/Gothic2Notr", "-g", "/games/G2"]
    assert g.cwd == Path("/home/game") and not g.restart and g.health is None
    assert g.env == {
        "GOTHIC_AI_URL": "ws://127.0.0.1:50001",
        "GOTHIC_AI_CHAT_SCALE": "1.5",
        "GOTHIC_DUB_LANG": "ru",
    }
    assert game(config, LAYOUT, PORTS, save="3").argv[-2:] == ["-save", "3"]
    assert game(config, LAYOUT, PORTS, new=True).argv[-1] == "-nomenu"
    config.set("game.dev_mode", "true")
    assert game(config, LAYOUT, PORTS).argv[-1] == "-devmode"
    config.set("llm.body_net", "/nets/p30.bodynet")
    assert game(config, LAYOUT, PORTS).env["JIVAT_BODY_NET"] == "/nets/p30.bodynet"


def test_the_game_gets_the_sharper_textures_when_they_are_made(config, tmp_path):
    assert "JIVAT_TEXTURES" not in game(config, LAYOUT, PORTS).env
    with_hd = Layout(LAYOUT.repo, LAYOUT.uv, LAYOUT.game_bin, LAYOUT.game_dir, LAYOUT.game_home, tmp_path)
    assert game(config, with_hd, PORTS).env["JIVAT_TEXTURES"] == str(tmp_path)


@pytest.mark.parametrize(
    "field,variable",
    [
        ("fracture_cache", "JIVAT_FRACTURE"),
        ("convex_parts_cache", "JIVAT_CONVEX_PARTS"),
    ],
)
def test_the_game_gets_the_physics_cache_when_made(config, tmp_path, monkeypatch, field, variable):
    monkeypatch.delenv(variable, raising=False)
    assert variable not in game(config, LAYOUT, PORTS).env
    layout = replace(LAYOUT, **{field: tmp_path})
    assert game(config, layout, PORTS).env[variable] == str(tmp_path)


@pytest.mark.parametrize(
    "field,variable",
    [
        ("fracture_cache", "JIVAT_FRACTURE"),
        ("convex_parts_cache", "JIVAT_CONVEX_PARTS"),
    ],
)
@pytest.mark.parametrize("override", ["/another/cache", ""])
def test_the_game_preserves_an_explicit_physics_cache_override(
    config, tmp_path, monkeypatch, override, field, variable
):
    monkeypatch.setenv(variable, override)
    layout = replace(LAYOUT, **{field: tmp_path})
    assert game(config, layout, PORTS).env[variable] == override


@pytest.mark.parametrize("override", ["/another/content", ""])
def test_content_preserves_an_explicit_override(config, tmp_path, monkeypatch, override):
    (tmp_path / "materials").mkdir()
    (tmp_path / "materials" / "materials.json").write_text("{}")
    layout = replace(LAYOUT, play_content=tmp_path)
    monkeypatch.setenv("JIVAT_CONTENT", override)
    assert content_env(layout) == {"JIVAT_CONTENT": override}
    assert game(config, layout, PORTS).env["JIVAT_CONTENT"] == override


def test_the_game_gets_the_personal_content_when_enabled(config, tmp_path, monkeypatch):
    monkeypatch.delenv("JIVAT_CONTENT", raising=False)
    (tmp_path / "materials").mkdir()
    (tmp_path / "materials" / "materials.json").write_text("{}")
    layout = replace(LAYOUT, play_content=tmp_path)
    assert content_env(layout) == {"JIVAT_CONTENT": str(tmp_path)}
    assert game(config, layout, PORTS).env["JIVAT_CONTENT"] == str(tmp_path)


@pytest.mark.parametrize("exists", [False, True])
def test_content_without_materials_is_not_enabled(tmp_path, monkeypatch, exists):
    monkeypatch.delenv("JIVAT_CONTENT", raising=False)
    content = tmp_path / "play-content"
    if exists:
        content.mkdir()
    assert content_env(replace(LAYOUT, play_content=content)) == {}
    assert content_env(LAYOUT) == {}


def test_latest_save(tmp_path):
    assert latest_save(tmp_path) is None
    russian = checks.STOCK_LANGUAGES["gothic2-notr-ru"].game_record
    polish = checks.STOCK_LANGUAGES["gothic2-notr-pl"].game_record
    directory = tmp_path / "world-components"
    directory.mkdir()
    slots = [
        ("1", 65, None),
        ("0", 65, polish),
        ("11", 65, russian),
        ("12", 65, polish + "\n"),
        ("13", 64, polish),
        ("14", 66, polish),
    ]
    for i, (slot, version, program) in enumerate(slots):
        p = directory / f"save_slot_{slot}.sav"
        with ZipFile(p, "w") as archive:
            archive.writestr("header", b"OpenGothic/Save\0" + version.to_bytes(2, "little"))
            if program is not None:
                archive.writestr("game/stock-program.sha256", program.encode("ascii"))
        os.utime(p, (time.time() + i, time.time() + i))
    corrupt = directory / "save_slot_15.sav"
    corrupt.write_bytes(b"broken archive")
    os.utime(corrupt, (time.time() + 10, time.time() + 10))
    (directory / "save_slot_x.sav").write_bytes(b"")
    assert latest_save(tmp_path) == "1"
    assert latest_save(tmp_path, russian) == "11"
    assert latest_save(tmp_path, polish) == "0"
    # An old slot in the game home is invisible, even when it is newer.
    v60 = tmp_path / "save_slot_7.sav"
    with ZipFile(v60, "w") as archive:
        archive.writestr("header", b"OpenGothic/Save\0" + (60).to_bytes(2, "little"))
    os.utime(v60, (time.time() + 20, time.time() + 20))
    assert latest_save(tmp_path) == "1"
    assert latest_save(tmp_path, russian) == "11"
    assert latest_save(tmp_path, polish) == "0"

    regional = directory / "save_slot_16.sav"
    blocks = directory / "save_slot_16.sav.regions"
    blocks.mkdir()
    digest = "a" * 64
    with ZipFile(regional, "w") as archive:
        archive.writestr("header", b"OpenGothic/Save\0" + (65).to_bytes(2, "little"))
        archive.writestr("worlds/NEWWORLD.ZEN.zip.ref", digest)
    os.utime(regional, (time.time() + 30, time.time() + 30))
    assert latest_save(tmp_path) == "1"
    (blocks / digest).write_bytes(b"presence check only")
    assert latest_save(tmp_path) == "16"
    with ZipFile(regional, "a") as archive:
        archive.writestr("worlds/ADDONWORLD.ZEN.zip.ref", "x" * 64)
    (blocks / ("x" * 64)).write_bytes(b"not a digest")
    os.utime(regional, (time.time() + 30, time.time() + 30))
    assert latest_save(tmp_path) == "1"


def test_the_inherited_environment_cannot_override_the_settings(monkeypatch):
    monkeypatch.setenv("GOTHIC_TTS_PROVIDER", "codex")
    monkeypatch.setenv("INWORLD_API_KEY", "from-the-shell")
    monkeypatch.setenv("JIVAT_BODY_NET", "/shell/p30.bodynet")
    monkeypatch.setenv("HOME_TEST_VALUE", "kept")
    monkeypatch.setenv("VIRTUAL_ENV", "/launcher/.venv")
    env = child_env({"GOTHIC_AI_URL": "ws://127.0.0.1:1"})
    assert "GOTHIC_TTS_PROVIDER" not in env and "INWORLD_API_KEY" not in env and "VIRTUAL_ENV" not in env
    assert "JIVAT_BODY_NET" not in env
    assert env["HOME_TEST_VALUE"] == "kept" and env["GOTHIC_AI_URL"] == "ws://127.0.0.1:1"
    assert env["PYTHONUNBUFFERED"] == "1"


@posix_only
def test_find_layout_lists_everything_missing(config, tmp_path, monkeypatch):
    repo = tmp_path / "repo"
    (repo / "server").mkdir(parents=True)
    (repo / "server" / "pyproject.toml").write_text("")
    config.set("paths.repo", str(repo))
    config.set("paths.uv", "/bin/sh")
    with pytest.raises(LaunchError) as err:
        find_layout(config)
    assert "not built" in str(err.value) and "game folder is not set" in str(err.value)

    game_dir = tmp_path / "Gothic II"
    (game_dir / "DATA").mkdir(parents=True)  # case differs between installs
    binary = repo / "Jivat" / "build" / "jivat" / "Gothic2Notr"
    binary.parent.mkdir(parents=True)
    binary.write_text("#!/bin/sh\n")
    binary.chmod(0o755)
    config.set("game.dir", str(game_dir))
    content = tmp_path / "play-content"
    (content / "materials").mkdir(parents=True)
    (content / "materials" / "materials.json").write_text("{}")
    monkeypatch.setattr(commands, "PLAY_CONTENT", content)
    monkeypatch.setattr(commands.sys, "platform", "linux")
    monkeypatch.delenv("JIVAT_CONTENT", raising=False)
    with pytest.raises(LaunchError, match="no ready base"):
        find_layout(config)
    converter = binary.with_name("content-convert")
    converter.touch(mode=0o755)
    monkeypatch.setenv("JIVAT_BASE_FINGERPRINT", "0" * 64)
    with pytest.raises(LaunchError, match="no ready base"):
        find_layout(config)
    monkeypatch.delenv("JIVAT_BASE_FINGERPRINT")
    layout = find_layout(config)
    assert layout.game_bin == binary and layout.game_dir == game_dir and layout.uv == Path("/bin/sh")
    assert layout.play_content == content

    bundled = binary.parent / "Jivat Dev.app" / "Contents" / "MacOS" / "Gothic2Notr"
    bundled.parent.mkdir(parents=True)
    bundled.symlink_to("../../../Gothic2Notr")  # as scripts/make-dev-app.sh makes it
    (bundled.parent / "content-convert").symlink_to("../../../content-convert")
    monkeypatch.setattr(commands.sys, "platform", "darwin")
    monkeypatch.setenv("GOTHIC_DIR", "/Volumes/x")
    layout = find_layout(config)
    assert layout.game_bin == bundled  # the game gets its own name and icon in the Dock
    assert layout.game_dir == game_dir
    assert game(config, layout, PORTS).argv[1:3] == ["-g", str(game_dir)]
    assert layout.play_content is None and content_env(layout) == {}
    monkeypatch.setattr(commands.sys, "platform", "linux")
    assert default_game_bin(repo) == binary  # Linux never chooses a stray macOS bundle
    converter.unlink()
    version_file = binary.with_name("native-catalog-version.txt")
    version_file.write_text("7\n")
    monkeypatch.setenv("HOME", str(tmp_path))
    settings, native, _ = _ready_base(tmp_path / "gothic-ai", monkeypatch, native=True)
    config.set("game.dir", str(settings))
    layout = find_layout(config)
    assert layout.game_dir == settings
    assert preparation(binary, settings, tmp_path) is None
    assert game(config, layout, PORTS).env["JIVAT_BASE"] == str(native)
    config.set("voice.enabled", "true")
    config.set("tts.provider", "inworld")
    for name in ("server", "tts"):
        assert by_name(services(config, layout, PORTS, tmp_path))[name].env["JIVAT_BASE"] == str(native)
    version_file.write_text("8\n7\n")
    assert commands.prepared_game_environment(binary, settings)["JIVAT_BASE"] == str(native)
    version_file.write_text("6\n5\n")
    with pytest.raises(RuntimeError, match="native catalog version is 7, game requires 5 through 6"):
        commands.prepared_game_environment(binary, settings)
    version_file.write_text("8\n")
    with pytest.raises(LaunchError, match="native catalog version is 7, game requires 8"):
        find_layout(config)
    metadata = json.loads((native / "base.json").read_bytes())
    metadata["native_script_base"]["version"] = 2
    (native / "base.json").write_text(json.dumps(metadata))
    monkeypatch.setenv("JIVAT_BASE", str(native))
    config.set("game.dir", str(game_dir))
    with pytest.raises(LaunchError, match="needs a prepared native v3 profile"):
        find_layout(config)


def test_pinned_native_base_can_use_store_when_cached_catalog_is_invalid(tmp_path, monkeypatch):
    game_dir, fixture, _ = _ready_base(tmp_path, monkeypatch, native=True)
    fingerprint = json.loads((fixture / "base.json").read_bytes())["fingerprint"]
    cache = tmp_path / "cache" / fingerprint
    store_root = tmp_path / "store"
    stored = store_root / "base" / fingerprint
    shutil.copytree(fixture, cache)
    shutil.copytree(fixture, stored)
    binary = tmp_path / "Gothic2Notr"
    binary.with_name("native-catalog-version.txt").write_text("7\n")
    monkeypatch.setenv("JIVAT_BASE_FINGERPRINT", fingerprint)
    monkeypatch.setenv("JIVAT_BASE_STORE", str(store_root))

    assert commands.prepared_game_environment(binary, game_dir)["JIVAT_BASE"] == str(cache)
    catalog = cache / "definitions/native-catalog.json"
    catalog.write_bytes(catalog.read_bytes().replace(b'"version":7', b'"version":8'))
    assert commands.prepared_game_environment(binary, game_dir)["JIVAT_BASE"] == str(stored)


@pytest.mark.parametrize("platform", ["linux", "darwin"])
def test_platform_log_and_texture_paths(monkeypatch, platform):
    monkeypatch.setattr(commands.sys, "platform", platform)
    home = Path.home()
    if platform == "linux":
        assert default_log_root() == home / ".local/state/gothic-ai/logs"
        assert default_hd_textures() == home / "gothic-ai/hd-textures/textures"
    else:
        assert default_log_root() == home / "Library/Logs/GothicAI"
        assert default_hd_textures() == home / ".local/share/gothic-ai/hd-textures/textures"


@posix_only
def test_ryzen_settings_load_shared_fingerprints_before_preparation(config, tmp_path, monkeypatch):
    home = tmp_path / "home"
    repo = home / "repo"
    (repo / "server").mkdir(parents=True)
    (repo / "server/pyproject.toml").touch()
    (repo / "scripts").mkdir()
    source = Path(__file__).resolve().parents[3] / "scripts/ryzen_game.py"
    shutil.copyfile(source, repo / "scripts/ryzen_game.py")
    binary = repo / "Gothic2Notr"
    binary.touch(mode=0o755)
    converter = repo / "content-convert"
    converter.touch(mode=0o755)
    config.set("paths.repo", str(repo))
    config.set("paths.uv", "/bin/sh")
    config.set("paths.game_bin", str(binary))
    settings = home / "gothic-ai/game-settings"
    config.set("game.dir", str(settings))
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.setattr(commands.sys, "platform", "linux")
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(tmp_path / "cache"))
    monkeypatch.setenv("JIVAT_BASE_STORE", str(tmp_path / "store"))
    for key in (
        "GOTHIC_DIR", "JIVAT_BASE", "JIVAT_BASE_FINGERPRINT", "JIVAT_VIDEOS_FINGERPRINT"
    ):
        monkeypatch.delenv(key, raising=False)
    monkeypatch.setenv("GOTHIC_DIR", "/Volumes/x")
    with pytest.raises(LaunchError, match="Run scripts/ryzen.sh setup first"):
        find_layout(config)
    assert not settings.exists()
    (settings / "system").mkdir(parents=True)
    for name in ("Gothic.ini", "SystemPack.ini"):
        (settings / "system" / name).touch()
    (home / "gothic-ai/game-base.json").write_text(json.dumps({"base": "a" * 64, "videos": "b" * 64}))
    layout = find_layout(config)
    selected = game(config, layout, PORTS, save="1")
    assert layout.game_dir == settings
    assert selected.argv[1:3] == ["-g", str(settings)]
    assert selected.env["GOTHIC_DIR"] == str(settings)
    assert selected.argv[-2:] == ["-save", "1"]
    assert selected.cwd == layout.game_home
    assert selected.env["JIVAT_BASE_FINGERPRINT"] == "a" * 64
    assert selected.env["JIVAT_VIDEOS_FINGERPRINT"] == "b" * 64
    prepared = preparation(binary, settings, tmp_path, selected.env)
    assert prepared.argv == [str(converter), "resolve", str(settings)]
    assert prepared.env["JIVAT_BASE_FINGERPRINT"] == "a" * 64
    assert not (home / ".cache/gothic-ai/base/current").exists()
    monkeypatch.setenv("JIVAT_BASE_FINGERPRINT", "c" * 64)
    assert find_layout(config).game_env["JIVAT_BASE_FINGERPRINT"] == "c" * 64
    monkeypatch.setenv("JIVAT_BASE", "/explicit/base")
    with pytest.raises(LaunchError, match="no ready base"):
        find_layout(config)


@posix_only
def test_ryzen_settings_replace_stale_base_with_engine_format(config, tmp_path, monkeypatch):
    home = tmp_path / "home"
    repo = home / "repo"
    (repo / "server").mkdir(parents=True)
    (repo / "server/pyproject.toml").touch()
    (repo / "scripts").mkdir()
    source = Path(__file__).resolve().parents[3] / "scripts/ryzen_game.py"
    shutil.copyfile(source, repo / "scripts/ryzen_game.py")
    binary = repo / "Gothic2Notr"
    binary.touch(mode=0o755)
    converter = repo / "content-convert"
    converter.write_text(
        f"#!{sys.executable}\nimport json, sys\nassert sys.argv[1:] == ['formats']\n"
        f"print(json.dumps({{'base': {'2' * 64!r}, 'videos': {'3' * 64!r}}}))\n"
    )
    converter.chmod(0o755)
    settings = home / "gothic-ai/game-settings"
    (settings / "system").mkdir(parents=True)
    for name in ("Gothic.ini", "SystemPack.ini"):
        (settings / "system" / name).touch()
    (home / "gothic-ai/game-base.json").write_text(json.dumps({"base": "a" * 64, "videos": ""}))
    cache = tmp_path / "cache"
    for fingerprint, format_sha256 in (("a" * 64, "1" * 64), ("b" * 64, "2" * 64)):
        directory = cache / fingerprint
        directory.mkdir(parents=True)
        (directory / "base.json").write_text(json.dumps({
            "fingerprint": fingerprint, "format_sha256": format_sha256,
            "archives": [{"name": "GOTHIC.DAT", "sha256": "4" * 64}],
            "loose_files": [], "sources": {"gothic": "Gothic II"},
        }))
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.setattr(commands.sys, "platform", "linux")
    for key in tuple(os.environ):
        if key.startswith("JIVAT_BASE") or key in ("GOTHIC_DIR", "JIVAT_VIDEOS_FINGERPRINT"):
            monkeypatch.delenv(key)
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(cache))
    monkeypatch.setenv("JIVAT_BASE_STORE", str(tmp_path / "store"))
    config.set("paths.repo", str(repo))
    config.set("paths.uv", "/bin/sh")
    config.set("paths.game_bin", str(binary))
    config.set("game.dir", str(settings))

    assert find_layout(config).game_env["JIVAT_BASE_FINGERPRINT"] == "b" * 64


@posix_only
def test_linux_missing_credentials_is_a_short_cli_error(config, tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(cli.sys, "platform", "linux")
    monkeypatch.setattr(cli.sys, "argv", ["gothic-launcher", "up", "--continue"])
    monkeypatch.setattr(cli, "_config", lambda: config)
    monkeypatch.setattr(cli, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    monkeypatch.setattr(cli, "SessionFile", lambda: SessionFile(tmp_path / "launcher.json"))
    with pytest.raises(SystemExit) as err:
        cli.main()
    assert err.value.code == 2
    error = capsys.readouterr().err
    assert "gothic-launcher login" in error
    assert "gothic-launcher config set secrets.inworld_api_key" in error
    assert "Traceback" not in error


def test_openai_credentials_are_checked_only_when_selected(config, tmp_path, monkeypatch):
    monkeypatch.setattr(cli, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    config.set("llm.backend", "openai")
    config.set("voice.enabled", False)
    config.set("tts.enabled", False)
    with pytest.raises(LaunchError, match="config set secrets.openai_api_key"):
        cli._require_credentials(config)
    config.set("secrets.openai_api_key", "test-key")
    cli._require_credentials(config)


def test_smoke_overrides_never_spend_model_quota_or_change_saved_settings(config, tmp_path, monkeypatch):
    config.set("llm.decider_url", "ws://gpu:47832")
    config.set("llm.embed_url", "http://gpu:47837")
    config.set("llm.quick_url", "http://gpu:47834/v1")
    config.set("llm.body_url", "tcp://gpu:47835")
    config.save()
    saved = config.settings_path.read_text()
    cli._smoke_settings(config)
    monkeypatch.setattr(cli, "CHATGPT_TOKENS", tmp_path / "chatgpt.json")
    cli._require_credentials(config)
    [server] = services(config, LAYOUT, PORTS, tmp_path)
    assert server.name == "server"
    assert server.argv[server.argv.index("--llm") + 1] == "off"
    assert {"--no-quick", "--no-voice", "--no-tts"}.issubset(server.argv)
    assert not {"--decider-url", "--quick-url", "--body-url", "--embed-url"}.intersection(server.argv)
    assert server.argv[server.argv.index("--body-policy") + 1] == "service"
    assert config.settings_path.read_text() == saved


def test_free_ports_differ():
    ports = Ports.free()
    assert len({ports.server, ports.asr, ports.tts}) == 3


@posix_only
def test_preparation_uses_the_converter_beside_the_selected_game(tmp_path, monkeypatch):
    monkeypatch.delenv("JIVAT_BASE", raising=False)
    monkeypatch.setenv("JIVAT_BASE_FINGERPRINT", "")
    binary = tmp_path / "Jivat Dev.app/Contents/MacOS/Gothic2Notr"
    binary.parent.mkdir(parents=True)
    binary.symlink_to("/another/build/Gothic2Notr")
    converter = binary.with_name("content-convert")
    converter.write_text("#!/bin/sh\nexit 0\n")
    converter.chmod(0o755)
    game_dir = tmp_path / "Gothic II"
    proc = preparation(binary, game_dir, tmp_path, {"JIVAT_BASE": ""})
    assert proc is not None
    assert proc.argv == [str(converter), "resolve", str(game_dir)]
    assert proc.name == "prepare" and proc.cwd == tmp_path and not proc.restart


@pytest.mark.parametrize("key", ["JIVAT_BASE", "JIVAT_BASE_FINGERPRINT"])
@pytest.mark.parametrize("inherited", [True, False])
def test_preparation_skips_explicit_game_bases(tmp_path, monkeypatch, key, inherited):
    monkeypatch.delenv("JIVAT_BASE", raising=False)
    monkeypatch.delenv("JIVAT_BASE_FINGERPRINT", raising=False)
    env = {}
    if inherited:
        monkeypatch.setenv(key, "selected-base")
    else:
        env[key] = "selected-base"
    assert preparation(tmp_path / "Gothic2Notr", tmp_path, tmp_path, env) is None


@posix_only
@pytest.mark.parametrize("exists", [False, True])
def test_preparation_requires_an_executable_converter(tmp_path, monkeypatch, exists):
    monkeypatch.delenv("JIVAT_BASE", raising=False)
    monkeypatch.delenv("JIVAT_BASE_FINGERPRINT", raising=False)
    converter = tmp_path / "content-convert"
    if exists:
        converter.write_text("#!/bin/sh\n")
        converter.chmod(0o644)
    with pytest.raises(LaunchError) as error:
        preparation(tmp_path / "Gothic2Notr", tmp_path, tmp_path)
    assert str(converter) in str(error.value)
    assert "scripts/build-engine.sh" in str(error.value)


@posix_only
def test_standalone_game_profile_layout_and_commands(tmp_path, monkeypatch):
    repo = tmp_path / "repo"
    (repo / "server").mkdir(parents=True)
    (repo / "server" / "pyproject.toml").write_text("[project]\nname='gothic-ai'\n")
    (repo / "assets" / "engine-core").mkdir(parents=True)
    uv = tmp_path / "uv"
    uv.write_text("#!/bin/sh\nexit 0\n")
    uv.chmod(0o755)
    game_bin = tmp_path / "Gothic2Notr"
    game_bin.write_text("#!/bin/sh\nexit 0\n")
    game_bin.chmod(0o755)

    mods_dir = tmp_path / "mods"
    ash = mods_dir / "ashvale_demo"
    (ash / "ai").mkdir(parents=True)
    (ash / "mod.json").write_text(
        '{"id":"ashvale_demo","version":"1.0.0","kind":"game","sdk_api":"^4.0",'
        '"title":"Долина Эшвейл","game":{"entry_world":"ASHVALE.ZEN","ai_pack":"ai"}}',
        encoding="utf-8",
    )
    (ash / "ai" / "world.json").write_text('{"id":"ashvale_demo","title":"Долина Эшвейл"}', encoding="utf-8")

    cfg = Config.load(tmp_path / "cfg")
    cfg.settings.paths.repo = repo
    cfg.settings.paths.uv = uv
    cfg.settings.paths.game_bin = game_bin
    cfg.settings.paths.game_home = tmp_path / "home"
    cfg.settings.mods.dir = mods_dir
    cfg.settings.game.dir = None  # zero Gothic II directory configured!
    cfg.settings.game.profile = "ashvale_demo"

    layout = find_layout(cfg)
    assert layout.standalone_game == ash.resolve()
    assert layout.standalone_game_id == "ashvale_demo"
    assert layout.world_pack == (ash / "ai").resolve()
    assert layout.game_env["JIVAT_ENGINE_CORE"] == str(repo / "assets" / "engine-core")
    assert layout.hd_textures is None and layout.fracture_cache is None

    g = game(cfg, layout, PORTS)
    assert g.argv == [str(game_bin), "--game", str(ash.resolve())]
    assert "-g" not in g.argv
    assert g.env["JIVAT_ENGINE_CORE"] == str(repo / "assets" / "engine-core")

    procs = by_name(services(cfg, layout, PORTS, tmp_path))
    srv_argv = procs["server"].argv
    assert "--world-pack" in srv_argv
    assert srv_argv[srv_argv.index("--world-pack") + 1] == str((ash / "ai").resolve())
    assert "--game-dir" not in srv_argv
    tts_argv = procs["tts"].argv
    assert "--game-dir" not in tts_argv
    assert "--no-original-voices" in tts_argv

    assert preparation(layout.game_bin, layout.game_dir, tmp_path, g.env) is None

