"""Checks the launcher window shows before anything starts: is the game folder usable, and can each
chosen provider be reached. Texts are for the player (Russian); nothing here spends a plan's quota.
"""

from __future__ import annotations

import asyncio
import contextlib
import hashlib
import json
import os
import re
import sys
from collections.abc import Callable
from dataclasses import asdict, dataclass
from functools import cache
from pathlib import Path
from typing import Any
from urllib.parse import urlsplit

import httpx

from . import base
from .commands import (
    LEGACY_STOCK_PROGRAM,
    POLISH_STOCK_PROGRAM,
    Layout,
    base_cache_env,
    latest_save,
    native_catalog,
    prepared_game_base,
    stock_game_home,
    stock_language,
)
from .settings import Config

CHATGPT_TOKENS = Path.home() / ".config" / "gothic-ai" / "chatgpt.json"
INWORLD_VOICES = "https://api.inworld.ai/tts/v1/voices"
INWORLD_STREAM = "https://api.inworld.ai/tts/v1/voice:stream"
# a line for a voice that does not exist: Inworld refuses it before speaking, so nothing is billed, and it
# looks at the credits before the voice (402 on an empty account, then 404 for the voice), as tts-service does
INWORLD_CHECK = {
    "text": "Да.",
    "voiceId": "gothic-ai-no-such-voice",
    "modelId": "inworld-tts-2",
    "language": "ru-RU",
    "audioConfig": {"audioEncoding": "PCM", "sampleRateHertz": 24000},
}
DEFAULT_VOXTRAL_URL = "http://127.0.0.1:47830"  # the services' own defaults
DEFAULT_VOXCPM_URL = "ws://127.0.0.1:47831"
# Old bases have no edition profile. Identify their Russian subtitles in the prepared library.
RUSSIAN_MIN_SHARE = 0.1
TIMEOUT_S = 3.0
STEAM = Path.home() / "Library" / "Application Support" / "Steam"
# Windows Steam and GOG installs inside Wine bottles (CrossOver, Whisky)
BOTTLES = (
    Path.home() / "Library" / "Application Support" / "CrossOver" / "Bottles",
    Path.home() / "Library" / "Containers" / "com.isaacmarovitz.Whisky" / "Bottles",
)
GAME_FOLDERS = ("Gothic II", "Gothic 2 Gold", "Gothic II Gold")
SCRIPTS = "_work/Data/Scripts"
CUTSCENE = f"{SCRIPTS}/Content/Cutscene"
OU_PATH = f"{CUTSCENE}/OU.BIN"


@dataclass(frozen=True)
class Check:
    id: str
    ok: bool | None
    title: str
    detail: str

    def plain(self) -> dict[str, Any]:
        return asdict(self)


def game_status(items: list[Check]) -> bool | None:
    if any(item.ok is False for item in items):
        return False
    return None if any(item.ok is None for item in items) else True


@dataclass(frozen=True)
class StockLanguage:
    encoding: str
    game_record: str
    menu_record: str
    ou: str
    raw_game: str
    raw_menu: str
    check: Check


# The converter accepts these game/menu records and the original OU digest (stocklanguage.h).
# The loose DAT digests identify the same edition before the converter has written any records.
STOCK_LANGUAGES = {
    "gothic2-notr-ru": StockLanguage(
        "windows-1251",
        LEGACY_STOCK_PROGRAM,
        "a0f9f1552dbdd5e83587e5c1031b3ae5f734bb438dcd2bbb9aa7e45c045ce8a7",
        "ea5da72336c54d3abaaf90c960ef624b52c3950b69b52d2695e5ad982162d72b",
        "b6cd55ed7e9963ba24251f8484a510d39a1b36e3883af978f1ea2917a14d530b",
        "ae4d0a3c8f21e86943b3135d63b1a4e90312ee4d943850ed03612593433d2618",
        Check("russian", True, "Русская локализация", "Реплики NPC на русском"),
    ),
    "gothic2-notr-pl": StockLanguage(
        "windows-1250",
        POLISH_STOCK_PROGRAM,
        "262dfdb46c4ce3b6b40bb436ba9eab2896a51b177198835be7c36381966a3e15",
        "01d63fbb105a9dc25b387917de71f8866bbc87194022aed5eda9d90b69b7a5b6",
        "daefe0f9041c701cd3c484edfbdcf7eec6013d228ef3b2dd24db9aafeafcd6df",
        "2cc610b40c518124b157cb5145b9769d8c8d80443a530300c07e4428166c55c3",
        Check("polish", True, "Польская локализация", "Польские субтитры, шрифт и голос Лобарта"),
    ),
}

POLISH_FONT = "bd9823bbe7ef019fa96b5d2825f9a7db914a9f44afb5b3733caf9f329bff82c0"
POLISH_GLYPHS = "458bf561e851fc226f94b64cf9d8631a7df84c51a7af99eca58bca3984aebca4"
POLISH_ATLAS = "998a829bb938099d57b667829e64a618230f40631c689aa5bfeb5ca8640722a0"
POLISH_VOICE = "7f007fd3a74f8b179bbddda88b91a68a4360c8a72d358a3aef79fc61db6cccce"


def _polish_media(selected: base.Base) -> Check:
    font = "FONT_OLD_10_WHITE"
    voice = "DIA_LOBART_MOREWORK_05_01.WAV"
    missing = Check("polish", False, "Польская локализация",
                    "Для польских скриптов и субтитров нужны шрифты и озвучка польского издания")
    fonts = selected.json("content/fonts/fonts.json")["fonts"]
    textures = selected.json("content/textures/textures.json")["textures"]
    audio = selected.json("content/audio/audio.json")
    sound = audio["sounds"].get(voice, {})
    payload = audio["payloads"].get(POLISH_VOICE, {})
    wav = f"{POLISH_VOICE[:2]}/{POLISH_VOICE}.wav"
    if (fonts.get(f"{font}.FNT") != f"{font}.FNT.json" or textures.get(font) != f"{font}.dds"
            or not isinstance(sound, dict) or sound.get("payload") != POLISH_VOICE
            or sound.get("source_sha256") != POLISH_VOICE or payload.get("file") != wav):
        return missing
    files = {
        f"content/fonts/{font}.FNT.json": POLISH_FONT,
        f"content/fonts/{font}.FNT.bin": POLISH_GLYPHS,
        f"content/textures/{font}.dds": POLISH_ATLAS,
    }
    if any(hashlib.sha256(selected.read(path)).hexdigest() != sha for path, sha in files.items()):
        return missing
    line = selected.read(f"content/audio/{wav}")
    if len(line) != payload["size"] or hashlib.sha256(line).hexdigest() != POLISH_VOICE:
        return missing
    return STOCK_LANGUAGES["gothic2-notr-pl"].check


def find_games(extra: list[Path] | None = None) -> list[Path]:
    """Folders that look like Gothic II (they have a Data folder): Steam libraries (on Linux also the
    Flatpak's), Wine bottles with Steam or GOG on a Mac, the usual places. A copy made by hand elsewhere is
    not found: the player picks it."""
    if sys.platform == "win32":
        steam_roots = []
        for steam in _windows_steam():
            steam_roots += [steam, *_steam_libraries(steam / "steamapps" / "libraryfolders.vdf")]
        places = [root / "steamapps" / "common" for root in steam_roots] + steam_roots
        x86 = Path(os.environ.get("ProgramFiles(x86)") or r"C:\Program Files (x86)")
        places += [Path("C:/"), Path("C:/GOG Games"), x86 / "GOG Galaxy" / "Games", x86 / "JoWooD"]
        places += [Path.home() / "Games"]
        return _gothic_folders(places, extra)
    if sys.platform == "linux":
        steam_roots = []
        for steam in _linux_steam():
            steam_roots += [steam, *_steam_libraries(steam / "steamapps" / "libraryfolders.vdf")]
        places = [root / "steamapps" / "common" for root in steam_roots] + steam_roots
        return _gothic_folders([*places, Path.home() / "Games"], extra)
    steam_roots = [STEAM, *_steam_libraries(STEAM / "steamapps" / "libraryfolders.vdf")]
    for bottles in BOTTLES:
        for drive in _children(bottles, lambda p: p / "drive_c"):
            steam_roots += [drive / "Program Files (x86)" / "Steam", drive / "Program Files" / "Steam"]
            steam_roots += [drive / "GOG Games", drive / "Program Files (x86)" / "GOG Galaxy" / "Games"]
    places = [root / "steamapps" / "common" for root in steam_roots] + steam_roots
    places += [Path.home() / "Games", Path("/Applications"), Path.home()]
    return _gothic_folders(places, extra)


def _gothic_folders(places: list[Path], extra: list[Path] | None) -> list[Path]:
    candidates = [place / name for place in places for name in GAME_FOLDERS] + (extra or [])
    found: dict[Path, Path] = {}
    for c in candidates:
        if _child(c, "data") is not None:
            found.setdefault(c.resolve(), c)
    return list(found.values())


def _steam_libraries(vdf: Path) -> list[Path]:
    """`"path"  "/Volumes/Games/SteamLibrary"` lines of libraryfolders.vdf (UTF-8, also on Windows)."""
    try:
        text = vdf.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    return [Path(m.group(1).replace("\\\\", "\\")) for m in re.finditer(r'"path"\s+"([^"]+)"', text)]


def _windows_steam() -> list[Path]:
    """Where Steam says it is installed (its own registry value), then its default folder."""
    roots: list[Path] = []
    with contextlib.suppress(OSError, ImportError):
        import winreg

        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            roots.append(Path(winreg.QueryValueEx(key, "SteamPath")[0]))
    x86 = os.environ.get("ProgramFiles(x86)") or r"C:\Program Files (x86)"
    return [*roots, Path(x86) / "Steam"]


def _linux_steam() -> list[Path]:
    """Steam's own link to its folder, its default folder and the Flatpak's; Gothic II under Proton is
    installed into the same steamapps/common."""
    home = Path.home()
    return [
        home / ".steam" / "steam",
        home / ".local" / "share" / "Steam",
        home / ".var" / "app" / "com.valvesoftware.Steam" / ".local" / "share" / "Steam",
    ]


def _children(folder: Path, pick: Callable[[Path], Path]) -> list[Path]:
    try:
        return [pick(p) for p in folder.iterdir() if p.is_dir()]
    except OSError:
        return []


def game_folder(folder: Path | None) -> list[Check]:
    """What the game needs from the folder; one check per thing a player can fix."""
    if folder is None:
        return [Check("folder", False, "Папка игры", "Укажите папку установленной Gothic II один раз")]
    env = {**os.environ, **base_cache_env()}
    pinned = env.get("OPENGOTHIC_BASE_FINGERPRINT")
    data = _child(folder, "data")
    loose = None
    try:
        selected = base.resolve(folder, verify_native=native_catalog if pinned else None, environ=env)
    except RuntimeError as error:
        base_error = str(error)
        if env.get("OPENGOTHIC_BASE") or pinned:
            return [Check("base", False, "Не удалось выбрать базу игры", base_error)]
    else:
        with selected:
            checks = [Check("base", True, "База игры готова", selected.fingerprint)]
            try:
                checks.append(_base_localization(selected))
            except (RuntimeError, ValueError, KeyError, TypeError, IndexError, AttributeError) as error:
                checks.append(Check("localization", False, "Язык игры", str(error)))
            if env.get("OPENGOTHIC_BASE") or pinned or data is None:
                return checks
            try:
                loose = _installation_language(folder)
            except OSError as error:
                loose = Check("localization", False, "Язык игры", str(error))
            if loose is None or loose.id == checks[-1].id:
                return checks
    if data is None:
        return [Check("folder", False, "Папка игры",
                      f"Укажите папку установленной Gothic II один раз. {base_error}")]
    archives = sorted(p.name for p in data.iterdir() if p.suffix.lower() == ".vdf")
    addon = [n for n in archives if "addon" in n.lower()]
    checks = [
        Check(
            "base", True,
            "Лаунчер подготовит базу перед запуском (несколько минут)", "Найдена установка Gothic II",
        ),
        Check("archives", bool(archives), "Архивы Gothic II", _names(archives) or "В Data нет архивов .vdf"),
        Check(
            "addon",
            bool(addon),
            "Аддон «Ночь Ворона»",
            _names(addon) or "Нет архивов аддона: нужна Gothic II Gold или «Ночь Ворона»",
        ),
    ]
    try:
        checks.append(loose or _installation_language(folder) or Check(
            "localization", False, "Язык игры",
            "Не удалось подтвердить издание по файлам GOTHIC.DAT, MENU.DAT и OU. "
            "Если они в архивах VDF, укажите папку игры в команде gothic-launcher prepare.",
        ))
    except OSError as error:
        checks.append(Check("localization", False, "Язык игры", str(error)))
    return checks


def _unknown_language() -> Check:
    return Check("localization", False, "Язык игры",
                 "Нет подтверждённого профиля для этого комплекта GOTHIC.DAT, MENU.DAT и реплик OU")


def _accepts_ou(profile: StockLanguage, sha: str) -> bool:
    if not isinstance(sha, str) or not re.fullmatch(r"[0-9a-f]{64}", sha):
        return False
    if sha == profile.ou:
        return True
    # The Russian edition historically also accepted custom subtitles with its stock scripts.
    return profile is STOCK_LANGUAGES["gothic2-notr-ru"] and all(
        p.ou != sha for p in STOCK_LANGUAGES.values()
    )


def _russian_subtitles(text: str) -> Check:
    # An accented Latin letter in a loose CP125x OU can share a byte with a Cyrillic letter.
    cyrillic = sum(len(m[0]) for m in re.finditer(r"\b[А-Яа-яЁё]{2,}\b", text))
    if cyrillic / max(sum(char.isalpha() for char in text), 1) >= RUSSIAN_MIN_SHARE:
        return STOCK_LANGUAGES["gothic2-notr-ru"].check
    return _unknown_language()


def _source(index: dict, language: int, request: str | None = None) -> dict | None:
    for row in index["selections"]:
        if row["language"] != language or row.get("request") != request or row["source"] is None:
            continue
        source = row["source"]
        if type(source) is not int or source < 0:
            raise ValueError("invalid source index")
        entry = index["sources"][source]
        if entry["program" if request else "record"] and not entry.get("skipped"):
            return entry
    return None


def _source_base_language(programs: dict, output: dict) -> tuple[StockLanguage | None, dict | None]:
    if programs["format"] != "gothic-programs" or programs["version"] != 1:
        raise ValueError("invalid programs index")
    for language in range(-1, 8):
        game = _source(programs, language, "GOTHIC.DAT")
        menu = _source(programs, language, "MENU.DAT")
        ou = _source(output, language)
        if game is None or menu is None or ou is None:
            continue
        pair = (programs["programs"][game["program"]], programs["programs"][menu["program"]])
        for profile in STOCK_LANGUAGES.values():
            if pair == (profile.game_record, profile.menu_record) and _accepts_ou(profile, ou["sha256"]):
                return profile, ou
    return None, None


def _base_localization(selected: base.Base) -> Check:
    """Check subtitles in the selected base without opening the source installation."""
    index = selected.json("outputunits/outputunits.json")
    if index["format"] != "gothic-outputunits" or index["version"] != 1:
        raise ValueError("invalid output units index")
    profile = None
    catalog = native_catalog(selected) if selected.native_profile is not None else None
    if catalog is not None and catalog["version"] >= 10:
        if catalog["version"] != 10:
            raise ValueError("unsupported native catalog version")
        profile = STOCK_LANGUAGES.get(catalog["profile"])
        if (profile is None or (catalog["text_encoding"], catalog["game_sha256"], catalog["menu_sha256"])
                != (profile.encoding, profile.game_record, profile.menu_record)):
            return _unknown_language()
        if type(catalog["language"]) is not int or not -1 <= catalog["language"] < 8:
            raise ValueError("invalid native catalog language")
        entry = _source(index, catalog["language"])
        if (entry is None or entry["sha256"] != catalog["output_units_sha256"]
                or not _accepts_ou(profile, entry["sha256"])):
            return _unknown_language()
    elif catalog is None and selected.has_file("programs/programs.json"):
        profile, entry = _source_base_language(selected.json("programs/programs.json"), index)
        if profile is None or entry is None:
            return _unknown_language()
    else:
        source = index["server"]["ou_py"]
        if type(source) is not int or source < 0:
            raise ValueError("the base has no selected OU library")
        entry = index["sources"][source]
    record = entry["record"]
    if not isinstance(record, str) or not re.fullmatch(r"[0-9a-f]{64}", record):
        raise ValueError("invalid output units record")
    raw = selected.read(f"outputunits/{record}.json")
    if index["records"][record] != hashlib.sha256(raw).hexdigest():
        raise ValueError("output units record identity differs")
    library = json.loads(raw)
    if library["format"] not in (1, 2) or library["kind"] != "cutscene_library":
        raise ValueError("invalid output units library")
    if profile and entry["sha256"] == profile.ou:
        return _polish_media(selected) if profile is STOCK_LANGUAGES["gothic2-notr-pl"] else profile.check

    def texts(value):
        if isinstance(value, dict):
            if value.get("class") == "oCMsgConversation":
                text = value["text"]
                if library["format"] == 1:
                    text = text.encode("latin1").decode("cp1251", "replace")
                yield text
            else:
                for child in value.values():
                    yield from texts(child)
        elif isinstance(value, list):
            for child in value:
                yield from texts(child)

    return _russian_subtitles(" ".join(texts(library["blocks"])))


def preview_program(config: Config) -> str | None:
    game = config.settings.game
    if game.dir and (not game.profile or game.profile.strip().lower() == "gothic2"):
        if any(c.id == "polish" and c.ok is not False for c in game_folder(game.dir)):
            return POLISH_STOCK_PROGRAM
    return None


def conversation_language(config: Config, program: str | None) -> str:
    return config.settings.game.language or os.environ.get("GAME_LANG") or stock_language(program)


async def providers(config: Config, transport: httpx.AsyncBaseTransport | None = None) -> dict[str, Any]:
    """For each part (brain, voice, speech): its primary and fallback provider and whether they answer."""
    s = config.settings
    lang = s.game.language or os.environ.get("GAME_LANG")
    if not lang:
        lang = stock_language(await asyncio.to_thread(preview_program, config))
    async with httpx.AsyncClient(timeout=TIMEOUT_S, trust_env=False, transport=transport) as http:
        brain = asyncio.create_task(_llm(config, http))
        voice = asyncio.gather(
            *(_asr(name, config, http, lang) for name in (s.voice.provider, s.voice.fallback)
              if name != "none")
        )
        speech = asyncio.gather(
            *(_tts(name, config, http, lang) for name in (s.tts.provider, s.tts.fallback) if name != "none")
        )
        llm_check, asr_checks, tts_checks = await asyncio.gather(brain, voice, speech)
    return {
        "brain": {"enabled": True, "providers": [llm_check.plain()]},
        "voice": {"enabled": s.voice.enabled, "providers": [c.plain() for c in asr_checks]},
        "speech": {"enabled": s.tts.enabled, "providers": [c.plain() for c in tts_checks]},
    }


async def _llm(config: Config, http: httpx.AsyncClient) -> Check:
    llm = config.settings.llm
    match llm.backend:
        case "chatgpt":
            return _chatgpt("chatgpt", "Подписка ChatGPT")
        case "openai":
            ok = bool(config.secrets.openai_api_key)
            return Check("openai", ok, "Ключ OpenAI", "Ключ задан" if ok else "Ключ не задан")
        case "local":
            url = (llm.base_url or "").rstrip("/")
            if not url:
                return Check("local", False, "Свой сервер", "Адрес не задан")
            return await _http("local", "Свой сервер", f"{url}/models", http, any_status=True)
        case _:
            return Check(llm.backend, True, "Заглушка", "Ответы без модели, для проверок")


async def _asr(name: str, config: Config, http: httpx.AsyncClient, lang: str) -> Check:
    provider = name.partition(":")[0]
    match provider:
        case "inworld":
            return await _inworld(config.secrets.inworld_api_key, http, lang)
        case "voxtral":
            url = (config.settings.voice.voxtral_url or DEFAULT_VOXTRAL_URL).rstrip("/")
            return await _http("voxtral", "Voxtral на своём сервере", f"{url}/health", http)
        case "chatgpt":
            return _chatgpt("chatgpt", "Подписка ChatGPT")
        case "openai":
            ok = bool(config.secrets.openai_api_key)
            return Check("openai", ok, "Ключ OpenAI", "Ключ задан" if ok else "Ключ не задан")
        case _:
            return Check(provider, True, name, "Не проверяется")


async def _tts(name: str, config: Config, http: httpx.AsyncClient, lang: str) -> Check:
    provider = name.partition(":")[0]
    match provider:
        case "inworld":
            return await _inworld(config.secrets.inworld_api_key, http, lang)
        case "voxcpm":
            url = config.settings.tts.voxcpm_url or DEFAULT_VOXCPM_URL
            return await _tcp("voxcpm", "VoxCPM2 на своём сервере", url)
        case "openai":
            ok = bool(config.secrets.openai_api_key)
            return Check("openai", ok, "Ключ OpenAI", "Ключ задан" if ok else "Ключ не задан")
        case _:
            return Check(provider, True, name, "Не проверяется")


async def _inworld(key: str | None, http: httpx.AsyncClient, lang: str) -> Check:
    """The key and the credits, at no cost. The free voice list is no such check: an account without
    credits still gets it, while every line is refused with 402."""
    if not key:
        return Check("inworld", False, "Inworld", "Ключ не задан")
    auth = {"Authorization": f"Basic {key}"}
    try:
        probe = {**INWORLD_CHECK, "text": "Tak.", "language": "pl-PL"} if lang == "pl" else INWORLD_CHECK
        resp = await http.post(INWORLD_STREAM, json=probe, headers=auth)
        status = resp.status_code
        if status == 200 or (status == 404 and "Unknown voice" in resp.text):
            return Check("inworld", True, "Inworld", "Доступен")  # refused for the voice alone
        if status == 402:
            return Check("inworld", False, "Inworld", "Нет кредитов: пополните счёт Inworld")
        if status not in (401, 403) and status < 500:
            # an answer this check does not know (Inworld changed?): the voice list decides, as before
            resp = await http.get(INWORLD_VOICES, params={"filter": f"language={lang}"}, headers=auth)
            status = resp.status_code
    except httpx.HTTPError as err:
        return Check("inworld", False, "Inworld", f"Не отвечает: {type(err).__name__}")
    if status in (401, 403):
        return Check("inworld", False, "Inworld", "Ключ не подходит")
    ok = status == 200
    return Check("inworld", ok, "Inworld", "Доступен" if ok else f"Ответил {status}")


def _chatgpt(id_: str, title: str) -> Check:
    ok = CHATGPT_TOKENS.is_file()
    return Check(id_, ok, title, "Вход выполнен" if ok else "Нужно войти в ChatGPT")


async def _http(id_: str, title: str, url: str, http: httpx.AsyncClient, any_status: bool = False) -> Check:
    try:
        resp = await http.get(url)
    except httpx.HTTPError as err:
        return Check(id_, False, title, f"Не отвечает: {type(err).__name__}")
    ok = any_status or resp.status_code == 200
    return Check(id_, ok, title, "Доступен" if ok else f"Ответил {resp.status_code}")


async def _tcp(id_: str, title: str, url: str) -> Check:
    parts = urlsplit(url)
    host, port = parts.hostname, parts.port or (443 if parts.scheme in ("wss", "https") else 80)
    if not host:
        return Check(id_, False, title, "Адрес не задан")
    try:
        _, writer = await asyncio.wait_for(asyncio.open_connection(host, port), TIMEOUT_S)
    except (OSError, TimeoutError) as err:
        return Check(id_, False, title, f"Не отвечает: {type(err).__name__}")
    writer.close()
    with contextlib.suppress(OSError):
        await writer.wait_closed()
    return Check(id_, True, title, "Доступен")


def _child(folder: Path, name: str) -> Path | None:
    """Gothic's folders differ in case between installs (Data, DATA)."""
    try:
        return next((p for p in folder.iterdir() if p.name.lower() == name and p.is_dir()), None)
    except OSError:
        return None


def _installation_language(folder: Path) -> Check | None:
    @cache
    def file(parent: str | None, relative: str) -> Path | None:
        if parent is None:
            return None
        parts = f"{parent}/{relative}".lower().split("/")
        directory = folder
        for part in parts[:-1]:
            found = _child(directory, part)
            if found is None:
                return None
            directory = found
        return next((p for p in directory.iterdir() if p.name.lower() == parts[-1] and p.is_file()), None)

    @cache
    def digest(path: Path) -> str:
        with path.open("rb") as stream:
            return hashlib.file_digest(stream, "sha256").hexdigest()

    # Loose-file priority matches the converter: ordinary before localized for each request.
    complete = False
    for language in ("", "EN", "DE", "PL", "RU", "FR", "ES", "IT", "CZ"):
        localized = f"{SCRIPTS}_{language}" if language else None
        game = file(SCRIPTS, "_compiled/GOTHIC.DAT") or file(localized, "_compiled/GOTHIC.DAT")
        menu = file(SCRIPTS, "_compiled/MENU.DAT") or file(localized, "_compiled/MENU.DAT")
        ou = (file(CUTSCENE, "OU.BIN") or file(localized, "OU.BIN") or
              file(CUTSCENE, "OU.DAT") or file(localized, "OU.DAT"))
        if game is not None and menu is not None and ou is not None:
            complete = True
            pair = (digest(game), digest(menu))
            ou_sha = digest(ou)
            for profile in STOCK_LANGUAGES.values():
                if pair == (profile.raw_game, profile.raw_menu) and _accepts_ou(profile, ou_sha):
                    if ou_sha == profile.ou:
                        if profile is STOCK_LANGUAGES["gothic2-notr-pl"]:
                            return Check("polish", None, "Польские скрипты и субтитры",
                                         "Шрифты и озвучку лаунчер проверит при подготовке базы")
                        return profile.check
                    return _russian_subtitles(ou.read_bytes().decode("cp1251", errors="replace"))
    return _unknown_language() if complete else None


def loose_stock_program(folder: Path) -> str | None:
    language = _installation_language(folder)
    if language is None:
        return None
    for profile in STOCK_LANGUAGES.values():
        if profile.check.id == language.id:
            return profile.game_record
    raise RuntimeError("Unrecognized Gothic II scripts and dialogue in this installation")


def game_saves(layout: Layout) -> tuple[Path, str | None]:
    """Effective slot directory and newest compatible save for the launcher window and CLI."""
    if layout.standalone_game is not None:
        return layout.game_home, latest_save(layout.game_home)
    program = layout.stock_program
    if program is None and not layout.game_env.get("OPENGOTHIC_BASE"):
        # First-run preview. The converter selects the authoritative program before starting the game.
        try:
            program = loose_stock_program(layout.game_dir)
            if program is None:
                # Installations with packed scripts can preview the last prepared selection.
                _, program = prepared_game_base(layout.game_bin, layout.game_dir, layout.game_env)
        except (OSError, RuntimeError):
            return layout.game_home, None
    home = stock_game_home(layout.game_home, program)
    return home, latest_save(home, program) if program is not None else None


def _names(names: list[str], limit: int = 3) -> str:
    if not names:
        return ""
    shown = ", ".join(names[:limit])
    return f"{shown} и ещё {len(names) - limit}" if len(names) > limit else shown
