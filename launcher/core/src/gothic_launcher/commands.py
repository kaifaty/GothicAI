"""What the launcher starts: the AI services from the repository and the game, built from the settings.

Services run with `uv run --project <service>` from the repository, so code changes are picked up without
rebuilding anything. Their working directory is the session's log directory, where they find no `.env`,
and the variables the launcher manages (GOTHIC_*, API keys) are dropped from the inherited environment:
the settings are the only source of their configuration. API keys travel in the environment, never in
argv, so they stay out of logs and `ps`.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import zipfile
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from urllib.parse import urlsplit

from . import base
from .mods import ModError, effective_mods_dir, has_installed_mods, resolve_game_profile
from .settings import CONFIG_DIR, Config

GAME_HOME = Path.home() / ".local" / "share" / "gothic-ai" / "game"


def default_hd_textures() -> Path:
    if sys.platform == "linux":
        return Path.home() / "gothic-ai" / "hd-textures" / "textures"
    return Path.home() / ".local" / "share" / "gothic-ai" / "hd-textures" / "textures"


def default_log_root() -> Path:
    if sys.platform == "linux":
        return Path.home() / ".local" / "state" / "gothic-ai" / "logs"
    if sys.platform == "win32":
        return local_app_data() / "GothicAI" / "Logs"
    return Path.home() / "Library" / "Logs" / "GothicAI"


def local_app_data() -> Path:
    """Windows' per-user, non-roaming folder (%LOCALAPPDATA%)."""
    return Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")


def base_cache_env() -> dict[str, str]:
    """Windows: the engine's own base cache, %LOCALAPPDATA%\\gothic-ai\\base (common/basestore.cpp), named
    for this launcher and everything it starts; the Python base readers would look in ~/.cache. Resolved,
    so the game, the converter and the services get the folder's physical path also in a shell whose
    AppData a packaged app redirects. An explicit JIVAT_BASE_CACHE takes precedence."""
    if sys.platform != "win32" or "JIVAT_BASE_CACHE" in os.environ:
        return {}
    return {"JIVAT_BASE_CACHE": str((local_app_data() / "gothic-ai" / "base").resolve())}


# sharper textures of the characters, made from the game's own by scripts/hd-textures.sh (never in git)
HD_TEXTURES = default_hd_textures()
FRACTURE_CACHE = Path.home() / ".local" / "share" / "gothic-ai" / "fracture"
CONVEX_PARTS_CACHE = Path.home() / ".local" / "share" / "gothic-ai" / "convex-parts"
PLAY_CONTENT = Path.home() / ".local" / "share" / "gothic-ai" / "play-content"
LOG_ROOT = default_log_root()
KEEP_LOGS = 20
UV_CANDIDATES = ("~/.local/bin/uv", "/opt/homebrew/bin/uv", "/usr/local/bin/uv", "~/.cargo/bin/uv")
# uv's standalone installer, its older default, and WinGet's links
UV_CANDIDATES_WINDOWS = (
    "~/.local/bin/uv.exe",
    "~/.cargo/bin/uv.exe",
    "%LOCALAPPDATA%/Microsoft/WinGet/Links/uv.exe",
)
MANAGED_ENV = (
    "OPENAI_API_KEY",
    "INWORLD_API_KEY",
    "JIVAT_BODY_NET",
    "JIVAT_MODS",
    "JIVAT_MODS_DISABLED",
    "JIVAT_GAME",
    "JIVAT_ENGINE_CORE",
)
FOREIGN_ENV = ("VIRTUAL_ENV",)  # the launcher's own venv: `uv run` of a service would warn and ignore it
SAVE_RE = re.compile(r"save_slot_(\d+)\.sav")
SAVE_TAG = b"OpenGothic/Save\0"
SAVE_VERSION = 65  # SaveArchive::Current
SLOT_DIRECTORY = "world-components"  # SaveArchive::SlotDirectory
LEGACY_STOCK_PROGRAM = "a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c"
POLISH_STOCK_PROGRAM = "ba64515104cd3c0d77e047c7ee2727d6c6ec423d9932e0071a8c9cc639cd6240"


class LaunchError(Exception):
    """Something needed to start is missing; the message says what to set or build."""


@dataclass(frozen=True)
class Proc:
    name: str
    argv: list[str]
    cwd: Path
    env: dict[str, str] = field(default_factory=dict)  # on top of the inherited environment, cleaned
    health: str | None = None  # answers when the process is ready; None: started is ready
    restart: bool = True  # restarted when it exits during the session (the game ends the session instead)
    stamp: bool = False  # prefix log lines with the time (the game's own lines have none)


@dataclass(frozen=True)
class Layout:
    repo: Path
    uv: Path
    game_bin: Path
    game_dir: Path
    game_home: Path
    hd_textures: Path | None = None  # the game loads them instead of its own (JIVAT_TEXTURES)
    fracture_cache: Path | None = None  # pre-cut breakable meshes (JIVAT_FRACTURE)
    play_content: Path | None = None  # the personal Linux install's content (JIVAT_CONTENT)
    game_env: dict[str, str] = field(default_factory=dict)
    convex_parts_cache: Path | None = None  # offline furniture collision (JIVAT_CONVEX_PARTS)
    mods_dir: Path | None = None  # installed Luau/content mods (JIVAT_MODS)
    standalone_game: Path | None = None  # standalone RPG package (--game <dir>)
    standalone_game_id: str | None = None
    world_pack: Path | None = None  # standalone AI WorldPack (--world-pack <dir>)
    stock_program: str | None = None  # canonical GOTHIC.DAT identity of the selected native base


@dataclass(frozen=True)
class Ports:
    server: int
    asr: int
    tts: int

    @classmethod
    def free(cls) -> Ports:
        """Ports nobody listens on now (kept for the whole session, so a restarted service keeps its
        address and the game reconnects to the same url)."""
        socks = [socket.socket() for _ in range(3)]
        try:
            for s in socks:
                s.bind(("127.0.0.1", 0))
            return cls(*(s.getsockname()[1] for s in socks))
        finally:
            for s in socks:
                s.close()


@dataclass(frozen=True)
class EnvImport:
    path: Path
    imported: list[str]
    skipped: list[str]


def load_config(config_dir: Path = CONFIG_DIR) -> tuple[Config, EnvImport | None]:
    """The settings. On the first run (no settings.toml yet) they start from the repository's `.env` and
    are saved; the second value then says what came from it."""
    config = Config.load(config_dir)
    if config.settings_path.exists():
        return config, None
    taken = None
    repo = repo_dir(config)
    env = repo / ".env" if repo is not None else None
    if env is not None and env.is_file():
        taken = EnvImport(env, *config.import_env(env))
    config.save()
    return config, taken


def new_log_dir(root: Path = LOG_ROOT) -> Path:
    """A folder for this session's logs (made by the supervisor); the oldest ones beyond KEEP_LOGS go."""
    root.mkdir(parents=True, exist_ok=True)
    old = sorted(p for p in root.iterdir() if p.is_dir())
    for p in old[: max(0, len(old) - KEEP_LOGS + 1)]:
        shutil.rmtree(p, ignore_errors=True)
    return root / time.strftime("%Y-%m-%d_%H-%M-%S")


def find_layout(config: Config) -> Layout:
    """Raises LaunchError listing everything that is missing."""
    paths = config.settings.paths
    problems: list[str] = []
    try:
        repo, uv = tools(config)
    except LaunchError as err:
        problems.append(str(err))
        repo, uv = repo_dir(config) or Path(), Path("uv")
    game_bin = (paths.game_bin or default_game_bin(repo)).absolute()
    if not os.access(game_bin, os.X_OK):
        problems.append(f"the game is not built: no {game_bin} (see README, «Сборка и запуск»)")
    mods_root = effective_mods_dir(config.settings.mods.dir)
    standalone_game: Path | None = None
    standalone_game_id: str | None = None
    world_pack: Path | None = None
    game_dir = config.settings.game.dir
    if game_dir is not None:
        game_dir = game_dir.absolute()  # children run in the log directory or the edition's save directory
    game_env: dict[str, str] = {}
    stock_program = None

    profile = config.settings.game.profile
    if profile and profile.strip() and profile.strip().lower() != "gothic2":
        try:
            resolved = resolve_game_profile(profile, mods_root, repo if repo != Path() else None)
        except ModError as err:
            problems.append(str(err))
            resolved = None
        if resolved is not None:
            standalone_game, info = resolved
            standalone_game_id = info.id
            game_dir = standalone_game
            engine_core = repo / "assets" / "engine-core"
            if engine_core.is_dir():
                game_env["JIVAT_ENGINE_CORE"] = str(engine_core)
            try:
                manifest = json.loads((standalone_game / "mod.json").read_text(encoding="utf-8"))
                game_meta = manifest.get("game") if isinstance(manifest, dict) else None
                ai_rel = (
                    game_meta.get("ai_pack")
                    if isinstance(game_meta, dict) and isinstance(game_meta.get("ai_pack"), str)
                    else "ai"
                )
            except (OSError, ValueError):
                ai_rel = "ai"
            candidate_pack = standalone_game / ai_rel
            if candidate_pack.is_dir():
                world_pack = candidate_pack
    elif game_dir is None:
        problems.append("game folder is not set: gothic-launcher config set game.dir '/path/to/Gothic II'")
        game_dir = Path()
    else:
        converter = content_converter(game_bin)
        ryzen_helper = repo / "scripts/ryzen_game.py"
        ryzen_settings = sys.platform == "linux" and game_dir == Path.home() / "gothic-ai/game-settings"
        if ryzen_settings and ryzen_helper.is_file():
            argv = [sys.executable, str(ryzen_helper), "--json", f"--assets={game_dir}"]
            if converter.is_file() and os.access(converter, os.X_OK):
                argv.extend(["--converter", str(converter)])
            try:
                result = subprocess.run(
                    argv,
                    capture_output=True, text=True, check=True,
                )
                game_env = json.loads(result.stdout)
            except subprocess.CalledProcessError as error:
                raise LaunchError(error.stderr.strip()) from error
        can_prepare = converter.is_file() and os.access(converter, os.X_OK)
        explicit = game_env.get("JIVAT_BASE") or os.environ.get("JIVAT_BASE")
        pinned = not ryzen_settings and os.environ.get("JIVAT_BASE_FINGERPRINT")
        installed = not (explicit or pinned) and _has_child(game_dir, "data")
        # Steam replaces files in place. Let the converter validate the installation snapshot
        # before choosing its game and save slots, even when the path has a cached native base.
        if not (installed and can_prepare):
            try:
                selected, stock_program = prepared_game_base(game_bin, game_dir, game_env)
                if installed:
                    from .checks import loose_stock_program

                    if loose_stock_program(game_dir) != stock_program:
                        raise RuntimeError(f"cannot confirm the cached edition: add {converter} to prepare "
                                           "this installation or select a prepared base with JIVAT_BASE")
                game_env["JIVAT_BASE"] = str(selected)
            except (OSError, RuntimeError) as error:
                if explicit or pinned or not can_prepare:
                    problems.append(str(error))
                elif not game_env.get("JIVAT_BASE_FINGERPRINT"):
                    problems.append(f"select an installed Gothic II folder once: {error}")
    if problems:
        raise LaunchError("\n".join(problems))
    if standalone_game is not None:
        hd = fracture = convex_parts = content = None
    else:
        hd = HD_TEXTURES if HD_TEXTURES.is_dir() else None
        fracture = FRACTURE_CACHE if FRACTURE_CACHE.is_dir() else None
        convex_parts = CONVEX_PARTS_CACHE if CONVEX_PARTS_CACHE.is_dir() else None
        content = PLAY_CONTENT if sys.platform == "linux" else None
    mods_dir = mods_root if config.settings.mods.enabled and has_installed_mods(mods_root) else None
    return Layout(
        repo,
        uv,
        game_bin,
        game_dir if game_dir is not None else Path(),
        paths.game_home or GAME_HOME,
        hd,
        fracture,
        content,
        game_env,
        convex_parts,
        mods_dir,
        standalone_game,
        standalone_game_id,
        world_pack,
        stock_program,
    )


def texture_env(layout: Layout) -> dict[str, str]:
    """The game's environment for the sharper textures, when they have been made."""
    return {"JIVAT_TEXTURES": str(layout.hd_textures)} if layout.hd_textures is not None else {}


def fracture_env(layout: Layout) -> dict[str, str]:
    """An explicit override, including empty, takes precedence over the generated cache."""
    if "JIVAT_FRACTURE" in os.environ:
        return {"JIVAT_FRACTURE": os.environ["JIVAT_FRACTURE"]}
    return {"JIVAT_FRACTURE": str(layout.fracture_cache)} if layout.fracture_cache is not None else {}


def convex_parts_env(layout: Layout) -> dict[str, str]:
    """An explicit override, including empty, takes precedence over the generated cache."""
    if "JIVAT_CONVEX_PARTS" in os.environ:
        return {"JIVAT_CONVEX_PARTS": os.environ["JIVAT_CONVEX_PARTS"]}
    if layout.convex_parts_cache is not None:
        return {"JIVAT_CONVEX_PARTS": str(layout.convex_parts_cache)}
    return {}


def content_env(layout: Layout) -> dict[str, str]:
    """An explicit override, including empty, takes precedence over the personal content set."""
    if "JIVAT_CONTENT" in os.environ:
        return {"JIVAT_CONTENT": os.environ["JIVAT_CONTENT"]}
    content = layout.play_content
    if content is not None and (content / "materials" / "materials.json").is_file():
        return {"JIVAT_CONTENT": str(content)}
    return {}


def mods_env(config: Config, layout: Layout) -> dict[str, str]:
    """Pass JIVAT_MODS / JIVAT_MODS_DISABLED when mods are enabled and present."""
    if not config.settings.mods.enabled:
        return {}
    target = layout.mods_dir
    if target is None and config.settings.mods.dir is not None:
        candidate = config.settings.mods.dir.expanduser()
        if has_installed_mods(candidate):
            target = candidate
    if target is None:
        return {}
    env = {"JIVAT_MODS": str(target)}
    if config.settings.mods.disabled:
        env["JIVAT_MODS_DISABLED"] = ",".join(config.settings.mods.disabled)
    return env


def tools(config: Config) -> tuple[Path, Path]:
    """The repository and uv: enough for `uv run` of a service's own commands (login, tests)."""
    repo, uv = repo_dir(config), uv_path(config)
    problems = []
    if repo is None or not (repo / "server" / "pyproject.toml").is_file():
        problems.append(f"no GothicAI repository at {repo}: gothic-launcher config set paths.repo <path>")
    if uv is None:
        problems.append("uv not found: install it, or gothic-launcher config set paths.uv <path>")
    if problems:
        raise LaunchError("\n".join(problems))
    assert repo is not None and uv is not None
    return repo, uv


def repo_dir(config: Config) -> Path | None:
    """Set in the settings, or the checkout this launcher runs from."""
    if config.settings.paths.repo:
        return config.settings.paths.repo
    for d in Path(__file__).resolve().parents:
        if (d / "server" / "pyproject.toml").is_file() and (d / "launcher").is_dir():
            return d
    return None


def uv_path(config: Config) -> Path | None:
    """Set in the settings, on PATH, or where installers put it (apps started from the Dock get a short
    PATH without Homebrew and ~/.local/bin)."""
    if config.settings.paths.uv:
        return config.settings.paths.uv
    if found := shutil.which("uv"):
        return Path(found)
    windows = sys.platform == "win32"
    for c in UV_CANDIDATES_WINDOWS if windows else UV_CANDIDATES:
        p = Path(os.path.expandvars(c) if windows else c).expanduser()
        if os.access(p, os.X_OK):
            return p
    return None


def default_game_bin(repo: Path) -> Path:
    """The build's Gothic2Notr; from inside `Jivat Dev.app` (scripts/make-dev-app.sh) when that bundle
    exists, so the game has its own name and icon in the Dock. Windows: Gothic2Notr.exe, next to the
    Tempest and shader compiler DLLs of the build (scripts/build-engine.ps1)."""
    build = repo / "Jivat" / "build" / "jivat"
    if sys.platform == "win32":
        return build / "Gothic2Notr.exe"
    bundled = build / "Jivat Dev.app" / "Contents" / "MacOS" / "Gothic2Notr"
    return bundled if sys.platform == "darwin" and os.access(bundled, os.X_OK) else build / "Gothic2Notr"


def content_converter(game_bin: Path) -> Path:
    """The base and video converter (scripts/convert) the engine build puts beside the game."""
    return game_bin.parent / ("content-convert.exe" if sys.platform == "win32" else "content-convert")


def native_catalog(selected: base.Base) -> dict:
    """Read the catalog bound to the source fingerprint and manifest of the selected native base."""
    marker = selected.native_profile
    required = ("definitions/native-catalog.json", "storygraph/story.json", "outputunits/outputunits.json")
    if (
        not isinstance(marker, dict)
        or marker.get("version") != 3
        or type(marker.get("catalog_version")) is not int
        or marker["catalog_version"] <= 0
        or not all(re.fullmatch(r"[0-9a-f]{64}", str(marker.get(key)))
                   for key in ("source_fingerprint", "source_manifest_sha256"))
        or not all(selected.has_file(name) and (selected.path / name).is_file() for name in required)
    ):
        raise RuntimeError(f"base {selected.path} needs a prepared native v3 profile")
    version = marker["catalog_version"]
    source = (
        f"native-script-base-v3\ncatalog-v{version}\n"
        f"{marker['source_fingerprint']}\n{marker['source_manifest_sha256']}"
    )
    if hashlib.sha256(source.encode()).hexdigest() != selected.fingerprint:
        raise RuntimeError(f"base {selected.path}: native profile fingerprint differs")
    catalog = selected.json(required[0])
    if (not isinstance(catalog, dict) or catalog.get("format") != "gothic-native-base-catalog"
            or catalog.get("version") != version):
        raise RuntimeError(f"base {selected.path}: native catalog version differs")
    return catalog


def prepared_game_base(
    game_bin: Path, game_dir: Path, env: dict[str, str] | None = None,
) -> tuple[Path, str]:
    """Resolve the base accepted by the binary and the program that owns its save slots."""
    program = None

    def verify(selected: base.Base) -> None:
        nonlocal program
        catalog = native_catalog(selected)
        version = catalog["version"]
        version_file = game_bin.resolve().with_name("native-catalog-version.txt")
        try:
            versions = [int(line) for line in version_file.read_text(encoding="ascii").splitlines()]
            if len(versions) not in (1, 2) or not 0 < versions[-1] <= versions[0]:
                raise ValueError("invalid catalog version range")
            newest, oldest = versions[0], versions[-1]
        except (OSError, ValueError) as error:
            raise RuntimeError(f"missing game catalog version in {version_file}") from error
        if not oldest <= version <= newest:
            expected = str(newest) if oldest == newest else f"{oldest} through {newest}"
            raise RuntimeError(
                f"base {selected.path}: native catalog version is {version}, game requires {expected}"
            )
        program = LEGACY_STOCK_PROGRAM if version < 10 else catalog.get("game_sha256")
        if program not in (LEGACY_STOCK_PROGRAM, POLISH_STOCK_PROGRAM):
            raise RuntimeError(f"base {selected.path}: unknown native stock program")

    environ = child_env({**base_cache_env(), **(env or {})})
    with base.resolve(game_dir, verify_native=verify, environ=environ) as selected:
        assert program is not None
        return selected.path, program


def prepared_game_environment(
    game_bin: Path, game_dir: Path, env: dict[str, str] | None = None,
) -> dict[str, str]:
    """Keep the game and its services on the same prepared native base."""
    selected, _ = prepared_game_base(game_bin, game_dir, env)
    return {"JIVAT_BASE": str(selected)}


def storygraph_tool(repo: Path) -> Path:
    """The story graph converter of the repository's build (the services look there by themselves)."""
    name = "storygraph.exe" if sys.platform == "win32" else "storygraph"
    return repo / "Jivat" / "ai_bridge" / "storygraph" / "build" / name


def storygraph_env(layout: Layout) -> dict[str, str]:
    """Windows: the services' own default has no .exe, so they are told where it is. An explicit
    STORYGRAPH_TOOL takes precedence (the services read it as it is)."""
    if sys.platform != "win32" or "STORYGRAPH_TOOL" in os.environ:
        return {}
    return {"STORYGRAPH_TOOL": str(storygraph_tool(layout.repo))}


def stock_language(program: str | None) -> str:
    return "pl" if program == POLISH_STOCK_PROGRAM else "ru"


def services(config: Config, layout: Layout, ports: Ports, cwd: Path) -> list[Proc]:
    """In start order: ASR and TTS (when on), then the AI server that uses them."""
    s, keys = config.settings, config.secrets
    procs: list[Proc] = []
    backend = "off" if s.llm.backend == "fake" else s.llm.backend
    server_args = [
        "--port", str(ports.server), "--no-console", "--journal",
    ]
    if layout.standalone_game is not None:
        if layout.world_pack is not None:
            server_args += ["--world-pack", str(layout.world_pack)]
    else:
        server_args += ["--game-dir", str(layout.game_dir)]
    server_args += ["--llm", backend, "--reasoning-effort", s.llm.reasoning_effort]
    server_args += _opt("--model", s.llm.model) + _opt("--base-url", s.llm.base_url)
    server_args += _opt("--decider-url", s.llm.decider_url) + _opt("--quick-url", s.llm.quick_url)
    server_args += _opt("--embed-url", s.llm.embed_url)
    server_args += ["--body-policy", s.llm.body_policy] + _opt("--body-url", s.llm.body_url)
    server_args += [] if s.voice.player_face else ["--no-player-face"]
    server_args += [] if s.llm.quick else ["--no-quick"]  # on by default, next to the decider
    server_args += [] if s.mods.enabled else ["--no-mods"]
    openai_key = {"OPENAI_API_KEY": keys.openai_api_key} if keys.openai_api_key else {}

    if s.voice.enabled:
        env = dict(openai_key)
        if s.voice.voxtral_url:
            env["GOTHIC_VOXTRAL_URL"] = s.voice.voxtral_url
        if keys.inworld_api_key:
            env["INWORLD_API_KEY"] = keys.inworld_api_key
        argv = ["--port", str(ports.asr), "--provider", s.voice.provider, "--fallback", s.voice.fallback]
        laughter_url = s.voice.laughter_url
        if not laughter_url and s.llm.decider_url:
            host = urlsplit(s.llm.decider_url).hostname
            if host and ":" in host:
                host = f"[{host}]"
            laughter_url = f"http://{host}:47838" if host else None
        argv += _opt("--laughter-url", laughter_url)
        procs.append(_service(layout, "asr", "asr-service", "gothic-asr", argv, env, ports.asr, cwd))
        server_args += ["--asr-url", f"ws://127.0.0.1:{ports.asr}"] + _opt("--mic-device", s.voice.mic_device)
    else:
        server_args.append("--no-voice")

    if s.tts.enabled:
        # the original voices read prepared output units through it
        env = {**openai_key, **storygraph_env(layout)}
        if s.tts.voxcpm_url:
            env["GOTHIC_VOXCPM_URL"] = s.tts.voxcpm_url
        if keys.inworld_api_key:
            env["INWORLD_API_KEY"] = keys.inworld_api_key
        argv = ["--port", str(ports.tts), "--provider", s.tts.provider, "--fallback", s.tts.fallback]
        if layout.standalone_game is None:
            argv += ["--game-dir", str(layout.game_dir)]
        if layout.standalone_game is not None or not s.tts.original_voices:
            argv.append("--no-original-voices")
        if s.tts.loudness is not None:
            level = s.tts.loudness if isinstance(s.tts.loudness, str) else f"{s.tts.loudness:g}"
            argv.append(f"--loudness={level}")  # one argument: a negative level is not an option
        procs.append(_service(layout, "tts", "tts-service", "gothic-tts", argv, env, ports.tts, cwd))
        server_args += ["--tts-url", f"ws://127.0.0.1:{ports.tts}"]
        # a line's face from its voice (v63); without an address the server asks the decider's host
        server_args += ["--a2f", s.tts.a2f, "--a2f-timeout", f"{s.tts.a2f_timeout:g}"]
        server_args += ["--a2f-timeout-per-s", f"{s.tts.a2f_timeout_per_s:g}"]
        server_args += _opt("--a2f-url", s.tts.a2f_url)
        for mood, label in s.tts.a2f_emotions.items():
            server_args.append(f"--a2f-emotion={mood}={label}")
    else:
        server_args.append("--no-tts")

    server_env = {**openai_key, **storygraph_env(layout)}
    procs.append(
        _service(layout, "server", "server", "gothic-ai", server_args, server_env, ports.server, cwd)
    )
    for proc in procs:
        proc.env["GOTHIC_DUB_LANG"] = stock_language(layout.stock_program)
        if s.game.language:
            proc.env["GAME_LANG"] = s.game.language
    return procs


def game(config: Config, layout: Layout, ports: Ports, save: str | None = None, new: bool = False) -> Proc:
    """`save`: slot to load (`world-components/save_slot_<save>.sav` in the game home); `new`: start a new game at once."""
    s = config.settings.game
    if layout.standalone_game is not None:
        argv = [str(layout.game_bin), "--game", str(layout.standalone_game)]
    else:
        argv = [str(layout.game_bin), "-g", str(layout.game_dir)]
    if save is not None:
        argv += ["-save", save]
    elif new:
        argv.append("-nomenu")
    if s.dev_mode:
        argv.append("-devmode")
    env = {
        **layout.game_env,
        "GOTHIC_AI_URL": f"ws://127.0.0.1:{ports.server}",
        **({} if layout.standalone_game is not None else {
            **texture_env(layout),
            **fracture_env(layout),
            **convex_parts_env(layout),
            **content_env(layout),
        }),
        **mods_env(config, layout),
    }
    env["GOTHIC_DUB_LANG"] = stock_language(layout.stock_program)
    if s.language:
        env["GAME_LANG"] = s.language
    if s.chat_scale is not None:
        env["GOTHIC_AI_CHAT_SCALE"] = f"{s.chat_scale:g}"
    if config.settings.llm.body_net is not None:
        env["JIVAT_BODY_NET"] = str(config.settings.llm.body_net)
    return Proc("game", argv, stock_game_home(layout.game_home, layout.stock_program), env,
                restart=False, stamp=True)


def preparation(
    game_bin: Path, game_dir: Path, cwd: Path, env: dict[str, str] | None = None, *, repo: Path | None = None
) -> Proc | None:
    """Prepare content with the adjacent converter when the game has one."""
    if (game_dir / "mod.json").is_file():
        return None  # standalone RPG package (kind="game") needs no Gothic II base conversion
    inherited = child_env(env or {})
    if inherited.get("JIVAT_BASE") or inherited.get("JIVAT_ENGINE_CORE"):
        return None
    # Services read the game's current pointer before the engine starts. Resolve
    # the prepared Ryzen fingerprints to publish it, without an installation import.
    ryzen_settings = str(Path.home() / "gothic-ai/game-settings")
    if inherited.get("JIVAT_BASE_FINGERPRINT") and inherited.get("GOTHIC_DIR") != ryzen_settings:
        return None
    converter = content_converter(game_bin)
    if not converter.is_file() or not os.access(converter, os.X_OK):
        try:
            prepared_game_environment(game_bin, game_dir, env)
        except RuntimeError as error:
            build = "scripts/build-engine.ps1" if sys.platform == "win32" else "scripts/build-engine.sh"
            raise LaunchError(
                f"{error}. Prepare the native base with the offline content-convert resolve tool "
                f"and set JIVAT_BASE. For source builds, {build} installs the converter at {converter}"
            ) from error
        return None
    return resolve_content(converter, game_dir, cwd, env, repo=repo)


def resolve_content(
    converter: Path, source: Path, cwd: Path, env: dict[str, str] | None = None, *,
    game: str | None = None, repo: Path | None = None,
) -> Proc:
    argv = [str(converter), "resolve", str(source)]
    if game:
        argv.extend(["--game", game])
    # The converter runs from the log directory, outside the checkout.
    environment = dict(env or {})
    if repo and repo != Path() and game in (None, "gothic2"):
        data = repo / "server/src/gothic_ai/gamedata"
        if data.is_dir():
            environment["GOTHIC_AI_GAMEDATA"] = str(data.resolve())
    return Proc("prepare", argv, cwd, environment, restart=False)


def stock_game_home(root: Path, program: str | None) -> Path:
    # The engine writes numbered slots, including F5, relative to its working directory.
    return root / "saves" / "pl" if program == POLISH_STOCK_PROGRAM else root


def _has_region_blocks(path: Path, archive: zipfile.ZipFile) -> bool:
    # Listing slots only checks references. The engine verifies block contents at load time.
    directory = path.with_suffix(".sav.regions")
    seen = set()
    for entry in archive.infolist():
        name = entry.filename
        if not (name.startswith("worlds/") and name.endswith(".zip.ref")):
            continue
        if entry.file_size != 64 or name in seen:
            return False
        try:
            archive.getinfo(name.removesuffix(".ref"))
        except KeyError:
            pass
        else:
            return False
        seen.add(name)
        digest = archive.read(entry)
        if not re.fullmatch(rb"[0-9a-f]{64}", digest):
            return False
        block = directory / digest.decode("ascii")
        if directory.is_symlink() or block.is_symlink() or not block.is_file():
            return False
    return True


def latest_save(game_home: Path, stock_program: str | None = None) -> str | None:
    """Newest slot readable by this build and, for Gothic II, by its selected stock program."""
    latest: tuple[float, str] | None = None
    header_len = len(SAVE_TAG) + 2
    for path in (game_home / SLOT_DIRECTORY).glob("save_slot_*.sav"):
        slot = SAVE_RE.fullmatch(path.name)
        if slot is None:
            continue
        try:
            modified = path.stat().st_mtime
            if latest is not None and modified <= latest[0]:
                continue
            with zipfile.ZipFile(path) as archive, archive.open("header") as header:
                raw = header.read(header_len)
                if len(raw) != header_len or not raw.startswith(SAVE_TAG):
                    continue
                version = int.from_bytes(raw[len(SAVE_TAG):], "little")
                if version != SAVE_VERSION:
                    continue
                marker_name = "game/stock-program.sha256"
                if stock_program is None:
                    if marker_name in archive.namelist():
                        continue
                else:
                    marker = archive.getinfo(marker_name)
                    if marker.file_size != 64 or archive.read(marker) != stock_program.encode("ascii"):
                        continue
                if _has_region_blocks(path, archive):
                    latest = modified, slot.group(1)
        except (OSError, KeyError, RuntimeError, zipfile.BadZipFile, zlib.error):
            continue
    return latest[1] if latest else None


def child_env(extra: dict[str, str]) -> dict[str, str]:
    env = {
        k: v
        for k, v in os.environ.items()
        if not k.startswith("GOTHIC_") and k not in MANAGED_ENV and k not in FOREIGN_ENV
    }
    env["PYTHONUNBUFFERED"] = "1"  # service output reaches the log as it happens
    if sys.platform == "win32":
        # UTF-8 files and pipes instead of the ANSI code page: Russian lines and paths stay intact
        env.setdefault("PYTHONUTF8", "1")
    env.update(extra)
    return env


def _service(
    layout: Layout,
    name: str,
    project: str,
    script: str,
    args: list[str],
    env: dict[str, str],
    port: int,
    cwd: Path,
) -> Proc:
    argv = [str(layout.uv), "run", "--project", str(layout.repo / project), script, "serve", *args]
    if name in ("server", "tts") and (selected := layout.game_env.get("JIVAT_BASE")):
        env = {**env, "JIVAT_BASE": selected}
    return Proc(name, argv, cwd, env, health=f"http://127.0.0.1:{port}/health")


def _opt(flag: str, value: str | None) -> list[str]:
    return [flag, value] if value else []


def _has_child(folder: Path, name: str) -> bool:
    """Gothic's folders differ in case between installs (Data, DATA)."""
    try:
        return any(p.name.lower() == name and p.is_dir() for p in folder.iterdir())
    except OSError:
        return False
