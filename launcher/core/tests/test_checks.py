import hashlib
import json
import os
import re
from dataclasses import replace
from pathlib import Path

import httpx
import pytest

from gothic_launcher import checks
from gothic_launcher.settings import Config, Secrets, Settings

NO_CREDITS = "You have no credits remaining. Please add credits to continue using the service."


def _ready_base(tmp_path, monkeypatch, text="Привет, герой!", explicit=False, native=False,
                ou_version=1, catalog=None, source_sha=None, program_pair=None, language=-1,
                polish_media=False, bad_media=None):
    game = tmp_path / "game-settings"
    (game / "system").mkdir(parents=True)
    (game / "system/Gothic.ini").write_text("[GAME]\n")
    directory = tmp_path / "base"
    directory.mkdir()
    library = json.dumps({
        "format": ou_version, "kind": "cutscene_library", "blocks": [{
            "object_id": 0, "class": "zCCSBlock", "name": "TEST", "block": {
                "object_id": 1, "class": "zCCSAtomicBlock", "message": {
                    "object_id": 2, "class": "oCMsgConversation",
                    "name": "DIA_TEST_14_00.WAV",
                    "text": text.encode("cp1251").decode("latin1") if ou_version == 1 else text,
                },
            },
        }],
    }).encode()
    record = hashlib.sha256(library).hexdigest()
    files = {
        f"outputunits/{record}.json": library,
        "outputunits/outputunits.json": json.dumps({
            "format": "gothic-outputunits", "version": 1,
            "server": {"ou_py": None if (catalog and catalog["version"] >= 10) or program_pair else 0},
            "sources": [{"record": record, "sha256": source_sha}], "records": {record: record},
            "selections": [{"language": language, "source": 0}],
        }).encode(),
        "unread-payload.bin": b"payload",
    }
    if polish_media:
        font = "FONT_OLD_10_WHITE"
        fonts = {f"{font}.FNT": f"{font}.FNT.json"}
        textures = {font: f"{font}.dds"}
        files["content/fonts/fonts.json"] = json.dumps({"fonts": fonts}).encode()
        files["content/textures/textures.json"] = json.dumps({"textures": textures}).encode()
        for marker, path in (
            ("POLISH_FONT", f"content/fonts/{font}.FNT.json"),
            ("POLISH_GLYPHS", f"content/fonts/{font}.FNT.bin"),
            ("POLISH_ATLAS", f"content/textures/{font}.dds"),
        ):
            content = marker.encode()
            monkeypatch.setattr(checks, marker, hashlib.sha256(content).hexdigest())
            files[path] = b"foreign pixels" if bad_media == "atlas" and marker == "POLISH_ATLAS" else content
        voice = hashlib.sha256(b"Polish voice").hexdigest()
        monkeypatch.setattr(checks, "POLISH_VOICE", voice)
        wav = f"{voice[:2]}/{voice}.wav"
        files["content/audio/audio.json"] = json.dumps({
            "sounds": {"DIA_LOBART_MOREWORK_05_01.WAV": {"payload": voice, "source_sha256": voice}},
            "payloads": {voice: {"file": wav, "size": len(b"Polish voice")}},
        }).encode()
        sample = b"foreign voice" if bad_media == "voice" else b"Polish voice"
        files[f"content/audio/{wav}"] = sample
    if program_pair:
        game_record, menu_record = program_pair
        files["programs/programs.json"] = json.dumps({
            "format": "gothic-programs", "version": 1,
            "sources": [{"program": "g"}, {"program": "m"}], "programs": {"g": game_record, "m": menu_record},
            "selections": [{"language": language, "request": "GOTHIC.DAT", "source": 0},
                           {"language": language, "request": "MENU.DAT", "source": 1}],
        }).encode()
    fingerprint = "a" * 64
    metadata = {"format": "gothic-base", "version": 2}
    if native or catalog:
        files["storygraph/story.json"] = b"{}"
        catalog = catalog or {"format": "gothic-native-base-catalog", "version": 7}
        version = catalog["version"]
        files["definitions/native-catalog.json"] = json.dumps(catalog, separators=(",", ":")).encode()
        metadata["native_script_base"] = {
            "version": 3,
            "catalog_version": version,
            "source_fingerprint": "a" * 64,
            "source_manifest_sha256": "b" * 64,
        }
        fingerprint_source = f"native-script-base-v3\ncatalog-v{version}\n{'a' * 64}\n{'b' * 64}".encode()
        fingerprint = hashlib.sha256(fingerprint_source).hexdigest()
    for name, raw in files.items():
        path = directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(raw)
    manifest = json.dumps({
        "format": "gothic-base-files", "version": 1,
        "files": [{"path": name, "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}
                  for name, raw in files.items()],
    }).encode()
    (directory / "base-files.json").write_bytes(manifest)
    (directory / "base.json").write_text(json.dumps({
        **metadata, "fingerprint": fingerprint,
        "manifest": {"path": "base-files.json", "size": len(manifest),
                     "sha256": hashlib.sha256(manifest).hexdigest()},
    }))
    cache = tmp_path / "cache"
    pointer = cache / "current" / f"{hashlib.sha256(str(game.resolve()).encode()).hexdigest()}.json"
    pointer.parent.mkdir(parents=True)
    pointer.write_text(json.dumps({
        "version": 1, "gothic": str(game.resolve()),
        "native_base" if native or catalog else "base": {
            "path": str(directory.resolve()), "fingerprint": fingerprint,
        },
    }))
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(cache))
    monkeypatch.setenv("JIVAT_BASE", str(directory) if explicit else "")
    return game, directory, pointer


def test_base_helper_matches_server_contract():
    import gothic_common.base as common_base

    import gothic_launcher.base as launcher_base

    assert launcher_base.Base is common_base.Base
    assert launcher_base.resolve is common_base.resolve


def test_launcher_profiles_match_the_native_converter():
    header = Path(__file__).resolve().parents[3] / "sdk/content/native/common/stocklanguage.h"
    source = header.read_text()
    registered = re.search(r"\bprofiles\[\]\s*=\s*\{([^}]*)\}", source)
    assert registered
    definitions = {
        symbol: (name, f"windows-{page}", game, menu, ou)
        for symbol, name, page, game, menu, ou in re.findall(
            r'\bProfile\s+(\w+)\s*=\s*\{\s*"([^"]+)",\s*GothicText::Codepage::Windows(\d+),\s*'
            r'"([0-9a-f]{64})",\s*"([0-9a-f]{64})",\s*"([0-9a-f]{64})"\s*\}', source,
        )
    }
    assert {definitions[s] for s in re.findall(r"&\s*(\w+)", registered[1])} == {
        (name, p.encoding, p.game_record, p.menu_record, p.ou) for name, p in checks.STOCK_LANGUAGES.items()
    }
    store = header.parent.joinpath("polishmedia.cpp").read_text()
    assert dict(re.findall(r'check\("([^"]+)",\s*"([0-9a-f]{64})"\)', store)) == {
        "content/fonts/FONT_OLD_10_WHITE.FNT.json": checks.POLISH_FONT,
        "content/fonts/FONT_OLD_10_WHITE.FNT.bin": checks.POLISH_GLYPHS,
        "content/textures/FONT_OLD_10_WHITE.dds": checks.POLISH_ATLAS,
    }
    assert checks.POLISH_VOICE in store


@pytest.mark.parametrize("explicit,ou_version", [(False, 1), (True, 2)])
@pytest.mark.parametrize("text,russian", [("Привет, герой!", True), ("Hello, hero!", False)])
def test_ready_base_without_installation_checks_ou_and_never_opens_game_files(
    tmp_path, monkeypatch, explicit, ou_version, text, russian,
):
    game, directory, _ = _ready_base(tmp_path, monkeypatch, text, explicit, ou_version=ou_version)
    original = Path.open

    def guarded(path, *args, **kwargs):
        assert not path.is_relative_to(game)
        assert path != directory / "unread-payload.bin"
        return original(path, *args, **kwargs)

    monkeypatch.setattr(Path, "open", guarded)
    items = checks.game_folder(game)
    assert [item.id for item in items] == ["base", "russian" if russian else "localization"]
    assert items[0].ok and items[0].title == "База игры готова" and items[0].detail == "a" * 64
    assert items[1].ok is russian


def _stock_installation(game, monkeypatch, edition="gothic2-notr-ru"):
    (game / "Data").mkdir(parents=True)
    (game / "Data/Worlds.vdf").touch()
    (game / "Data/Addon.vdf").touch()
    compiled = game / "_work/Data/Scripts/_compiled"
    compiled.mkdir(parents=True)
    (compiled / "GOTHIC.DAT").write_bytes(b"game")
    (compiled / "MENU.DAT").write_bytes(b"menu")
    ou = game / checks.OU_PATH
    ou.parent.mkdir(parents=True)
    lines = ("Привет, герой!".encode("cp1251") if edition == "gothic2-notr-ru" else "Cześć!".encode("cp1250"))
    ou.write_bytes(lines)
    profile = checks.STOCK_LANGUAGES[edition]
    monkeypatch.setitem(checks.STOCK_LANGUAGES, edition, replace(
        profile, raw_game=hashlib.sha256(b"game").hexdigest(), raw_menu=hashlib.sha256(b"menu").hexdigest(),
        ou=hashlib.sha256(lines).hexdigest(),
    ))
    return game


def test_installation_without_base_promises_first_launch_import(tmp_path, monkeypatch):
    monkeypatch.setenv("JIVAT_BASE", "")
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(tmp_path / "cache"))
    game = _stock_installation(tmp_path / "game", monkeypatch)
    items = checks.game_folder(game)
    assert all(item.ok for item in items)
    assert items[0].title == "Лаунчер подготовит базу перед запуском (несколько минут)"
    # The directory selects a source. The files identify its language, even in Scripts_PL.
    localized = game / "_work/Data/Scripts_PL"
    localized.mkdir()
    (game / "_work/Data/Scripts/_compiled").rename(localized / "_compiled")
    (game / checks.OU_PATH).rename(localized / "ou.dat")
    assert checks.game_folder(game)[-1].id == "russian"
    (localized / "ou.dat").write_bytes("Сохрани мои старые субтитры.".encode("cp1251"))
    assert checks.game_folder(game)[-1].ok
    (localized / "ou.dat").write_bytes("Zażółć gęślą jaźń".encode("cp1250"))
    assert not checks.game_folder(game)[-1].ok


def test_first_polish_install_can_prepare_before_media_is_verified(tmp_path, monkeypatch):
    monkeypatch.setenv("JIVAT_BASE", "")
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(tmp_path / "cache"))
    game = _stock_installation(tmp_path / "game", monkeypatch, "gothic2-notr-pl")
    items = checks.game_folder(game)
    assert items[-1].id == "polish" and items[-1].ok is None
    cfg = Config.load(tmp_path)
    cfg.settings.game.dir = game
    assert checks.conversation_language(cfg, checks.preview_program(cfg)) == "pl"
    assert checks.game_status(items) is None
    (game / "Data/Addon.vdf").unlink()
    assert checks.game_status(checks.game_folder(game)) is False


@pytest.mark.parametrize("edition", checks.STOCK_LANGUAGES)
@pytest.mark.parametrize("mismatch", [None, "game_sha256", "menu_sha256", "text_encoding", "profile", "ou"])
def test_v10_checks_selected_game_menu_and_ou_without_loose_server_files(
    tmp_path, monkeypatch, edition, mismatch,
):
    profile = checks.STOCK_LANGUAGES[edition]
    catalog = {
        "format": "gothic-native-base-catalog", "version": 10, "language": -1, "profile": edition,
        "text_encoding": profile.encoding,
        "game_sha256": profile.game_record, "menu_sha256": profile.menu_record,
        "output_units_sha256": profile.ou,
    }
    if mismatch and mismatch != "ou":
        catalog[mismatch] = "unknown"
    game, _, _ = _ready_base(
        tmp_path, monkeypatch, ou_version=2, catalog=catalog, polish_media=edition.endswith("-pl"),
        source_sha="0" * 64 if mismatch == "ou" else profile.ou,
    )
    check = checks.game_folder(game)[-1]
    assert check.ok == (mismatch is None)
    assert check.id == (profile.check.id if mismatch is None else "localization")


@pytest.mark.parametrize("text,accepted", [("Новая реплика!", True), ("Zażółć gęślą jaźń", False)])
def test_v10_preserves_custom_russian_subtitles(tmp_path, monkeypatch, text, accepted):
    profile = checks.STOCK_LANGUAGES["gothic2-notr-ru"]
    digest = hashlib.sha256(text.encode()).hexdigest()
    catalog = {
        "format": "gothic-native-base-catalog", "version": 10, "language": -1, "profile": "gothic2-notr-ru",
        "text_encoding": profile.encoding, "game_sha256": profile.game_record,
        "menu_sha256": profile.menu_record, "output_units_sha256": digest,
    }
    game, _, _ = _ready_base(tmp_path, monkeypatch, text=text, ou_version=2, catalog=catalog,
                             source_sha=digest)
    assert checks.game_folder(game)[-1].ok is accepted


@pytest.mark.parametrize("mismatch", [None, "game", "ou", "atlas", "voice"])
def test_full_base_selects_only_the_registered_polish_edition(tmp_path, monkeypatch, mismatch):
    profile = checks.STOCK_LANGUAGES["gothic2-notr-pl"]
    russian = checks.STOCK_LANGUAGES["gothic2-notr-ru"]
    game_record = russian.game_record if mismatch == "game" else profile.game_record
    game, _, _ = _ready_base(
        tmp_path, monkeypatch, text="Zażółć gęślą jaźń", ou_version=2, language=2,
        source_sha=russian.ou if mismatch == "ou" else profile.ou,
        program_pair=(game_record, profile.menu_record),
        polish_media=True, bad_media=mismatch,
    )
    check = checks.game_folder(game)[-1]
    assert check.ok == (mismatch is None)
    assert check.id == ("localization" if mismatch in ("ou", "game") else "polish")


def test_missing_installation_or_foreign_pointer_requests_one_time_installation(tmp_path, monkeypatch):
    game, _, pointer = _ready_base(tmp_path, monkeypatch)
    current = json.loads(pointer.read_text())
    current["gothic"] = str(tmp_path / "other-game")
    pointer.write_text(json.dumps(current))
    [foreign] = checks.game_folder(game)
    assert not foreign.ok and "foreign" in foreign.detail
    pointer.unlink()
    [missing] = checks.game_folder(game)
    assert not missing.ok and "Укажите папку установленной Gothic II один раз" in missing.detail


def test_check_command_checks_an_explicit_directory_without_config(tmp_path, monkeypatch, capsys):
    from gothic_launcher import cli

    game, _, _ = _ready_base(tmp_path, monkeypatch)
    monkeypatch.setattr(cli.sys, "argv", ["gothic-launcher", "check", str(game)])
    with pytest.raises(SystemExit) as error:
        cli.main()
    assert error.value.code == 0
    assert [item["id"] for item in json.loads(capsys.readouterr().out)] == ["base", "russian"]


class Inworld:
    """Answers as the real one does: the key first, then the credits, then the voice. Records requests."""

    def __init__(self) -> None:
        self.key = "good-key"
        self.credits = True
        self.stream: tuple[int, dict] | None = None  # an answer the check does not know
        self.requests: list[httpx.Request] = []

    def __call__(self, request: httpx.Request) -> httpx.Response:
        self.requests.append(request)
        if request.headers.get("Authorization") != f"Basic {self.key}":
            return httpx.Response(401, json={"code": 16, "message": "Invalid authorization credentials"})
        if request.url.path == "/tts/v1/voices":
            return httpx.Response(200, json={"voices": [{"voiceId": "Dmitry"}]})
        assert request.url.path == "/tts/v1/voice:stream"
        if self.stream is not None:
            return httpx.Response(self.stream[0], json=self.stream[1])
        if not self.credits:
            return httpx.Response(402, json={"error": {"code": 7, "message": NO_CREDITS, "details": []}})
        voice = json.loads(request.content)["voiceId"]
        return httpx.Response(404, json={"code": 5, "message": f"Unknown voice: {voice}"})


@pytest.fixture
def api() -> Inworld:
    return Inworld()


@pytest.fixture(params=["voice", "speech"])
def part(request) -> str:
    return request.param


def config(tmp_path, part: str, key: str | None = "good-key") -> Config:
    settings = Settings()
    settings.voice.provider, settings.voice.fallback = "chatgpt", "none"
    settings.tts.provider, settings.tts.fallback = "openai", "none"
    selected = settings.voice if part == "voice" else settings.tts
    selected.provider = "inworld"
    return Config(settings, Secrets(inworld_api_key=key), tmp_path)


async def provider(api: Inworld, cfg: Config, part: str) -> dict:
    found = await checks.providers(cfg, transport=httpx.MockTransport(api))
    [inworld] = found[part]["providers"]
    return inworld


def inworld_requests(api: Inworld) -> list[httpx.Request]:
    return [r for r in api.requests if r.url.host == "api.inworld.ai"]


async def test_inworld_with_credits_is_available(api, tmp_path, part):
    assert await provider(api, config(tmp_path, part), part) == {
        "id": "inworld",
        "ok": True,
        "title": "Inworld",
        "detail": "Доступен",
    }
    [request] = inworld_requests(api)  # one line for a voice that does not exist, nothing else
    assert request.method == "POST"
    assert json.loads(request.content)["voiceId"] == checks.INWORLD_CHECK["voiceId"]


async def test_inworld_without_credits_says_so(api, tmp_path, part):
    """The free voice list still answers 200 on an empty account; the check line gets 402."""
    api.credits = False
    found = await provider(api, config(tmp_path, part), part)
    assert not found["ok"]
    assert found["detail"].startswith("Нет кредитов")
    assert [r.method for r in inworld_requests(api)] == ["POST"]  # not saved by the voice list


async def test_inworld_wrong_key(api, tmp_path, part):
    found = await provider(api, config(tmp_path, part, key="old-key"), part)
    assert (found["ok"], found["detail"]) == (False, "Ключ не подходит")
    assert [r.method for r in inworld_requests(api)] == ["POST"]


@pytest.mark.parametrize("language,locale", [("ru", "ru-RU"), ("pl", "pl-PL")])
async def test_inworld_unknown_answer_falls_back_to_the_voice_list(api, tmp_path, part, language, locale):
    api.stream = (400, {"code": 3, "message": "something new"})
    cfg = config(tmp_path, part)
    cfg.set("game.language", language)
    found = await provider(api, cfg, part)
    probe, voices = inworld_requests(api)
    assert json.loads(probe.content)["language"] == locale
    assert voices.url.params["filter"] == f"language={language}"
    assert (found["ok"], found["detail"]) == (True, "Доступен")
    assert [(r.method, r.url.path) for r in inworld_requests(api)] == [
        ("POST", "/tts/v1/voice:stream"),
        ("GET", "/tts/v1/voices"),
    ]


async def test_inworld_down(api, tmp_path, part):
    api.stream = (503, {"message": "unavailable"})
    found = await provider(api, config(tmp_path, part), part)
    assert (found["ok"], found["detail"]) == (False, "Ответил 503")
    assert len(inworld_requests(api)) == 1


async def test_inworld_without_key_asks_nothing(api, tmp_path, part):
    found = await provider(api, config(tmp_path, part, key=None), part)
    assert (found["ok"], found["detail"]) == (False, "Ключ не задан")
    assert inworld_requests(api) == []


async def test_voxtral_checks_health_at_the_configured_address(tmp_path):
    cfg = Config.load(tmp_path)
    cfg.set("voice.provider", "voxtral")
    cfg.set("voice.voxtral_url", "http://gpu:47830/")
    cfg.set("voice.fallback", "none")
    cfg.set("tts.provider", "openai")
    cfg.set("tts.fallback", "none")
    requests = []

    def health(request: httpx.Request) -> httpx.Response:
        requests.append(request)
        return httpx.Response(200, json={"ok": True})

    found = await checks.providers(cfg, transport=httpx.MockTransport(health))
    assert found["voice"]["providers"] == [
        {"id": "voxtral", "ok": True, "title": "Voxtral на своём сервере", "detail": "Доступен"}
    ]
    [request] = requests
    assert request.method == "GET"
    assert str(request.url) == "http://gpu:47830/health"


def test_linux_finds_gothic_in_steam_flatpak_and_a_second_library(tmp_path, monkeypatch):
    monkeypatch.setattr(checks.sys, "platform", "linux")
    monkeypatch.setattr(Path, "home", classmethod(lambda cls: tmp_path))

    def gothic(steam: Path, name: str = "Gothic II") -> Path:
        folder = steam / "steamapps" / "common" / name
        (folder / "Data").mkdir(parents=True)
        return folder

    native = tmp_path / ".local/share/Steam"
    found_native = gothic(native)
    (tmp_path / ".steam").mkdir()
    steam_link = tmp_path / ".steam/steam"
    if os.name == "nt":
        # sys.platform emulates Linux above. A Windows junction needs no symlink privilege.
        import _winapi

        _winapi.CreateJunction(str(native), str(steam_link))
    else:
        steam_link.symlink_to(native, target_is_directory=True)
    assert steam_link.samefile(native)
    flatpak = tmp_path / ".var/app/com.valvesoftware.Steam/.local/share/Steam"
    found_flatpak = gothic(flatpak, "Gothic 2 Gold")
    library = tmp_path / "disk/SteamLibrary"
    found_library = gothic(library, "Gothic II Gold")
    (flatpak / "steamapps/libraryfolders.vdf").write_text(
        f'"libraryfolders"\n{{\n\t"1"\n\t{{\n\t\t"path"\t\t"{library}"\n\t}}\n}}\n', encoding="utf-8"
    )

    found = checks.find_games()

    assert sorted(p.resolve() for p in found) == sorted(
        p.resolve() for p in (found_native, found_flatpak, found_library)
    )
