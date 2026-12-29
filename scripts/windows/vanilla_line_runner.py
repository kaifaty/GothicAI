"""Isolated Windows runner for the GIVEN e2e scenario vanilla_line.

Runs the real server (--llm off, GIVEN only) and the real Gothic2Notr.exe with
a prepared base under an isolated run directory.  The scenario's own result
lines, the server exit code, the save/load artifact and the absence of changes
to the user's saves are all verified; any missing or failed check is an error.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import math
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import zipfile
from datetime import UTC, datetime
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR.parent))
import winproc

REQUIRED_ARCHIVES = (
    "Anims.vdf", "Anims_Addon.vdf", "Meshes.vdf", "Meshes_Addon.vdf",
    "Sounds.vdf", "Sounds_Addon.vdf", "Speech1.vdf", "Speech2.vdf",
    "Speech_Addon.vdf", "Textures.vdf", "Textures_Addon.vdf",
    "Worlds.vdf", "Worlds_Addon.vdf",
)
REQUIRED_CHECKS = (
    "prepared", "vanilla_taken", "vanilla_success", "neighbor", "book",
    "quest_requires", "giver_knows", "give_open", "completed",
    "line_after_load", "book_after_load",
)
RESULT_LINE = re.compile(
    r"^\d{2}:\d{2}:\d{2} [A-Z] gothic_ai\.scenarios(?:\.[a-z0-9_]+)?:\s+"
    r"([a-z][a-z0-9_]*)\s+(done\b.*|failed\b.*)$"
)
LOG_PREFIX = r"^\d{2}:\d{2}:\d{2} [A-Z] gothic_ai(?:\.[a-z0-9_]+)*:\s+"
STARTED_LINE = re.compile(LOG_PREFIX + r"scenario vanilla_line: checks started\b")
SUMMARY_LINE = re.compile(LOG_PREFIX + r"scenario vanilla_line: (\d+) checks, (\d+) failed\b")
GIVEN_LINE = re.compile(LOG_PREFIX + r"scenario vanilla_line: (model_off|givens_used): (done\b.*|failed\b.*)$")


def utc_now():
    return datetime.now(UTC).isoformat(timespec="seconds")


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def ensure_empty_dir(path: Path, label: str) -> None:
    """Never overwrite an existing result directory or another run's files."""
    if path.exists():
        if not path.is_dir() or any(path.iterdir()):
            raise ValueError(f"{label} directory must be empty: {path}")
    else:
        path.mkdir(parents=True, exist_ok=True)


def _free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return int(sock.getsockname()[1])


def _base_cache_dir() -> Path:
    if os.environ.get("JIVAT_BASE_CACHE"):
        return Path(os.environ["JIVAT_BASE_CACHE"])
    if os.name == "nt":
        local = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
        return Path(local) / "gothic-ai" / "base"
    return Path.home() / ".cache" / "gothic-ai" / "base"


def converter_formats(converter: Path) -> dict:
    result = subprocess.run(
        [str(converter), "formats"], capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=90, check=False,
    )
    if result.returncode != 0:
        detail = (result.stderr or result.stdout or "").strip()
        raise ValueError(f"content-convert formats failed with code {result.returncode}: {detail}")
    try:
        data = json.loads(result.stdout.strip())
    except json.JSONDecodeError as error:
        raise ValueError(f"content-convert formats returned invalid JSON: {error}") from error
    if not isinstance(data, dict) or not re.fullmatch(r"[0-9a-f]{64}", str(data.get("base", ""))):
        raise ValueError("content-convert formats returned no base fingerprint")
    return data


def base_problem(path: Path, formats: dict) -> str | None:
    if not path.is_dir():
        return f"base directory does not exist: {path}"
    meta_path = path / "base.json"
    if not meta_path.is_file():
        return f"base.json is missing: {path}"
    try:
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return f"cannot read {meta_path}: {error}"
    if not isinstance(meta, dict) or meta.get("format") != "gothic-base":
        return f"not a gothic-base directory: {path}"
    if meta.get("format_sha256") != formats.get("base"):
        return (f"base format {meta.get('format_sha256')} does not match engine "
                f"{formats.get('base')}: {path}")
    if not (path / "base-files.json").is_file():
        return f"base-files.json is missing in {path}"
    if formats.get("script_base") == "native":
        native = meta.get("native_script_base")
        if not isinstance(native, dict) or native.get("version") != 3:
            return f"base has no native script catalog v3: {path}"
        if formats.get("catalog_version") is not None and native.get("catalog_version") != formats.get("catalog_version"):
            return (f"base native catalog {native.get('catalog_version')} does not match engine "
                    f"{formats.get('catalog_version')}: {path}")
    return None


def discover_base(explicit: str | None, formats: dict, game_dir: Path,
                  cache: Path | None = None) -> tuple[Path | None, list[str]]:
    """Select an explicit base or the installation's current pointer.

    Never scans base directories or sorts by mtime: the pointer at
    <cache>/current/<sha256(installation)>.json names the base prepared for
    this installation, preferring its native-script base when required.
    """
    explicit = explicit or os.environ.get("JIVAT_BASE")
    if explicit:
        path = Path(explicit).expanduser().resolve()
        problem = base_problem(path, formats)
        if problem:
            return None, [problem]
        return path, []
    cache = (cache or _base_cache_dir()).expanduser().resolve()
    game_dir = game_dir.expanduser().resolve()
    pointer_path = cache / "current" / f"{hashlib.sha256(str(game_dir).encode()).hexdigest()}.json"
    try:
        pointer = json.loads(pointer_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return None, [f"no current base pointer for {game_dir}: {pointer_path}: {error}"]
    if not isinstance(pointer, dict) or pointer.get("version") != 1 or pointer.get("gothic") != str(game_dir):
        return None, [f"invalid or foreign current base pointer: {pointer_path}"]
    native_required = formats.get("script_base") == "native"
    part = pointer.get("native_base") if native_required or pointer.get("native_base") is not None else pointer.get("base")
    if not isinstance(part, dict):
        key = "native_base" if native_required else "base"
        return None, [f"current base pointer has no {key}: {pointer_path}"]
    raw_path = part.get("path")
    fingerprint = part.get("fingerprint")
    if (not isinstance(raw_path, str) or not Path(raw_path).is_absolute()
            or not isinstance(fingerprint, str) or not re.fullmatch(r"[0-9a-f]{64}", fingerprint)):
        return None, [f"invalid base in current pointer: {pointer_path}"]
    path = Path(raw_path).expanduser().resolve()
    problem = base_problem(path, formats)
    if problem:
        return None, [problem]
    try:
        meta = json.loads((path / "base.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return None, [f"cannot read {path / 'base.json'}: {error}"]
    if "import_sha256" in formats and meta.get("import_sha256") != formats["import_sha256"]:
        return None, [f"current base was prepared by a different importer, run content-convert resolve: {path}"]
    if meta.get("fingerprint") != fingerprint:
        return None, [(f"current pointer fingerprint {fingerprint} != base fingerprint "
                       f"{meta.get('fingerprint')}: {path}")]
    return path, []


def check_resources(args) -> tuple[dict, list[str]]:
    errors: list[str] = []
    source_root = Path(args.source_root).expanduser().resolve()
    engine = Path(args.engine).expanduser().resolve()
    game_dir = Path(args.game_dir).expanduser().resolve()
    server_exe = Path(args.server_exe).expanduser().resolve()
    converter = Path(args.converter).expanduser().resolve() if args.converter else engine.with_name("content-convert.exe")
    if not (source_root / "server" / "pyproject.toml").is_file():
        errors.append(f"server sources are missing under {source_root / 'server'}")
    if not engine.is_file() or engine.stat().st_size == 0:
        errors.append(f"engine executable is missing: {engine}")
    else:
        with engine.open("rb") as stream:
            magic = stream.read(2)
        if magic != b"MZ":
            errors.append(f"engine is not a Windows PE executable: {engine}")
    if not converter.is_file():
        errors.append(f"content-convert.exe is missing next to the engine: {converter}")
    if not server_exe.is_file():
        errors.append(f"server executable is missing: {server_exe}")
    if not game_dir.is_dir():
        errors.append(f"Gothic II installation is missing: {game_dir}")
    else:
        data = game_dir / "Data"
        present = {p.name.lower() for p in data.iterdir() if p.is_file()} if data.is_dir() else set()
        missing = [name for name in REQUIRED_ARCHIVES if name.lower() not in present]
        if missing:
            errors.append(f"Gothic II archives are missing in {data}: {', '.join(missing)}")
    formats = None
    base = None
    if converter.is_file() and not any("content-convert" in item for item in errors):
        try:
            formats = converter_formats(converter)
        except (OSError, subprocess.SubprocessError, ValueError) as error:
            errors.append(str(error))
    if formats is not None:
        base, base_errors = discover_base(args.base, formats, game_dir)
        errors.extend(base_errors)
    storygraph_tool = Path(args.storygraph_tool).expanduser().resolve() if args.storygraph_tool else None
    if storygraph_tool is None:
        for candidate in (
            Path(os.environ.get("STORYGRAPH_TOOL", engine.with_name("storygraph.exe"))),
            source_root / "Jivat" / "ai_bridge" / "storygraph" / "build" / "storygraph.exe",
            engine.parent / "storygraph.exe",
        ):
            if candidate.is_file():
                storygraph_tool = candidate.resolve()
                break
    if storygraph_tool is None or not storygraph_tool.is_file():
        errors.append("storygraph.exe is missing; pass --storygraph-tool")
    save = Path(args.save).expanduser().resolve() if args.save else None
    if save is not None:
        if not save.is_file() or save.stat().st_size == 0:
            errors.append(f"save fixture is missing: {save}")
        else:
            try:
                with zipfile.ZipFile(save) as archive:
                    if "header" not in archive.namelist():
                        errors.append(f"save fixture has no header record: {save}")
            except (OSError, zipfile.BadZipFile) as error:
                errors.append(f"cannot read Gothic save archive {save}: {error}")
    info = {
        "source_root": str(source_root),
        "engine": str(engine),
        "engine_sha256": sha256_file(engine) if engine.is_file() else None,
        "converter": str(converter),
        "server_exe": str(server_exe),
        "game_dir": str(game_dir),
        "base": str(base) if base else None,
        "base_fingerprint": None,
        "base_format": formats,
        "storygraph_tool": str(storygraph_tool) if storygraph_tool else None,
        "save": str(save) if save else None,
        "save_sha256": sha256_file(save) if save and save.is_file() else None,
    }
    if base is not None:
        info["base_fingerprint"] = json.loads((base / "base.json").read_text(encoding="utf-8")).get("fingerprint")
    return info, errors


def snapshot_user_saves(game_dir: Path) -> dict:
    """Record the user's save slots without reading unrelated files."""
    roots = [Path.home() / ".local" / "share" / "gothic-ai" / "game"]
    roots.append(game_dir / "Saves")
    snapshot = {}
    for root in roots:
        if not root.is_dir():
            snapshot[str(root)] = None
            continue
        items = {}
        for path in sorted(root.rglob("*.sav")):
            if not path.is_file():
                continue
            try:
                stat = path.stat()
                items[str(path.relative_to(root))] = [stat.st_size, stat.st_mtime_ns, sha256_file(path)]
            except OSError:
                items[str(path.relative_to(root))] = ["unreadable"]
        snapshot[str(root)] = items
    return snapshot


def verify_server_log(text: str) -> dict:
    results = {}
    summary = None
    started = False
    givens = {}
    failures = []
    for line in text.splitlines():
        if STARTED_LINE.search(line):
            if started:
                failures.append("duplicate scenario start")
            started = True
        match = SUMMARY_LINE.search(line)
        if match:
            if summary is not None:
                failures.append("duplicate scenario summary")
            summary = (int(match.group(1)), int(match.group(2)))
        match = GIVEN_LINE.search(line)
        if match:
            if match.group(1) in givens:
                failures.append(f"duplicate scenario line {match.group(1)}")
            givens[match.group(1)] = match.group(2).strip()
        match = RESULT_LINE.match(line)
        if match:
            key, value = match.group(1), match.group(2).strip()
            if key in results:
                failures.append(f"duplicate check {key}")
            results[key] = value
    if not started:
        failures.append("scenario vanilla_line did not report checks started")
    if summary is None:
        failures.append("scenario vanilla_line reported no checks summary")
    else:
        count, failed = summary
        actual_failed = sum(1 for value in results.values() if not value.startswith("done"))
        if failed != 0:
            failures.append(f"scenario reported {failed} failed checks")
        if failed != actual_failed:
            failures.append(f"scenario summary reported {failed} failed != parsed failed checks {actual_failed}")
        if count != len(results):
            failures.append(f"scenario summary count {count} != parsed result lines {len(results)}")
        if count <= 0:
            failures.append("scenario reported zero checks")
    for key in REQUIRED_CHECKS:
        value = results.get(key)
        if value is None:
            failures.append(f"missing check {key}")
        elif not value.startswith("done"):
            failures.append(f"check {key}: {value}")
    if not any(key.startswith("passage_") for key in results):
        failures.append("missing passage_* check")
    for key, value in results.items():
        if not value.startswith("done"):
            failures.append(f"check {key}: {value}")
    # The scenario emits after_load only when _save() refused the save; it is
    # not part of a successful log and must never be required there.
    if "after_load" in results:
        failures.append("unexpected after_load check (appears only when the save is refused)")
    for key in ("model_off", "givens_used"):
        value = givens.get(key)
        if value is None:
            failures.append(f"missing scenario line {key}")
        elif not value.startswith("done"):
            failures.append(f"{key}: {value}")
    return {
        "passed": not failures,
        "checks_started": started,
        "summary": {"checks": summary[0], "failed": summary[1]} if summary else None,
        "results": results,
        "givens": givens,
        "failures": failures,
    }


def write_gothic_ini(path: Path) -> None:
    path.write_text("[ENGINE]\nzMaxFps=30\n", encoding="utf-8")


def _child_env(extra: dict) -> dict:
    env = {k: v for k, v in os.environ.items() if not k.startswith(("GOTHIC_", "JIVAT_", "TEMPEST_"))}
    env.update(extra)
    env["PYTHONUTF8"] = "1"
    env["PYTHONUNBUFFERED"] = "1"
    return env


def _start_child(command: list[str], cwd: Path, env: dict, log_path: Path):
    flags = (getattr(subprocess, "CREATE_NO_WINDOW", 0)
             | getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0)) if os.name == "nt" else 0
    job = winproc.JobObject().create(kill_on_close=True) if os.name == "nt" else None
    with log_path.open("ab", buffering=0) as log:
        if job is not None:
            proc = winproc.spawn_in_job(
                job, command, cwd=str(cwd), env=env,
                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                creationflags=flags,
            )
        else:
            proc = subprocess.Popen(
                [str(part) for part in command], cwd=str(cwd), env=env,
                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                creationflags=flags,
            )
    return proc, job


def _stop_child(proc, job) -> None:
    if job is not None:
        with contextlib.suppress(OSError):
            job.terminate(1)
    if proc is not None and proc.poll() is None:
        with contextlib.suppress(OSError):
            proc.terminate()
        try:
            proc.wait(timeout=8)
        except subprocess.TimeoutExpired:
            with contextlib.suppress(OSError):
                proc.kill()
            with contextlib.suppress(subprocess.TimeoutExpired):
                proc.wait(timeout=5)
    if job is not None:
        with contextlib.suppress(OSError):
            job.close()


def read_log_bytes(path: Path) -> bytes | None:
    """Read the complete log after its process has exited; None if missing."""
    deadline = time.monotonic() + 2.0
    while True:
        try:
            return path.read_bytes()
        except FileNotFoundError:
            return None
        except OSError:
            if time.monotonic() >= deadline:
                return None
            time.sleep(0.1)


def _wait_port(port: int, proc, timeout: float = 45.0) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            return False
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.2)
    return False


def run_scenario(args, info: dict) -> tuple[dict, int]:
    run_dir = Path(args.run_dir).expanduser().resolve()
    ensure_empty_dir(run_dir, "run")
    work_game = run_dir / "game"
    slots = work_game / "world-components"
    slots.mkdir(parents=True)
    data_dir = run_dir / "data"
    data_dir.mkdir()
    traces_dir = run_dir / "traces"
    traces_dir.mkdir()
    server_log = run_dir / "server.log"
    game_log = run_dir / "game.log"
    write_gothic_ini(work_game / "Gothic.ini")
    save_fixture = Path(info["save"]) if info.get("save") else None
    if save_fixture is not None:
        shutil.copyfile(save_fixture, slots / "save_slot_1.sav")
        if sha256_file(slots / "save_slot_1.sav") != info["save_sha256"]:
            raise ValueError("copied save fixture checksum mismatch")
    port = args.port or _free_port()
    started_at = utc_now()
    started = time.monotonic()
    server_proc = game_proc = None
    server_job = game_job = None
    before_saves = snapshot_user_saves(Path(info["game_dir"]))
    server_code = game_code = None
    timed_out = False
    game_exited_early = False
    server_log_text = ""
    result = {
        "schema": 1,
        "scenario": "vanilla_line",
        "execution": "real",
        "started_at": started_at,
        "finished_at": None,
        "revision": args.revision or os.environ.get("GQ_REVISION"),
        "dirty": str(args.dirty).lower() in ("1", "true", "yes"),
        "diff_sha256": args.diff_sha,
        "source_manifest_sha256": args.manifest_sha,
        "save_mode": "save" if save_fixture is not None else "new_game",
        "save_fixture_sha256": info.get("save_sha256"),
        "base_fingerprint": info.get("base_fingerprint"),
        "base_format": info.get("base_format"),
        "engine_sha256": info.get("engine_sha256"),
        "port": port,
        "timeout_seconds": args.timeout,
        "run_dir": str(run_dir),
        "paths": {
            "server_log": str(server_log),
            "game_log": str(game_log),
            "engine_log": str(work_game / "log.txt"),
            "game_working_directory": str(work_game),
            "save_written": str(slots / "save_slot_7.sav"),
            "data": str(data_dir),
        },
    }
    # BaseStore updates the installation's current pointer even for an explicit base.
    base_env = {
        "JIVAT_BASE": info["base"],
        "JIVAT_BASE_CACHE": str(run_dir / "base-cache"),
        "JIVAT_BASE_STORE": "",
    }
    try:
        server_env = _child_env({
            **base_env,
            "GOTHIC_DIR": info["game_dir"],
            "GOTHIC_AI_DATA": str(data_dir),
            "STORYGRAPH_TOOL": info["storygraph_tool"],
        })
        server_command = [
            info["server_exe"], "serve", "--port", str(port), "--scenario", "vanilla_line",
            "--llm", "off", "--exit-after", "--no-console",
            "--memory-db", str(run_dir / "memory.sqlite3"),
            "--trace-dir", str(traces_dir),
            "--no-voice", "--no-tts", "--a2f", "fake", "--no-brain", "--no-quick",
            "--no-neural-body", "--game-dir", info["game_dir"],
        ]
        server_proc, server_job = _start_child(
            server_command, Path(info["source_root"]) / "server", server_env, server_log)
        if not _wait_port(port, server_proc):
            if server_proc.poll() is None:
                raise RuntimeError("server did not listen within 45s")
            raise RuntimeError(f"server exited before listening with code {server_proc.returncode}")
        game_env = _child_env({
            **base_env,
            "GOTHIC_AI_URL": f"ws://127.0.0.1:{port}",
            "JIVAT_FPS_LOG": "1",
            "ALSOFT_DRIVERS": "null",
            "TEMPEST_WINDOW_SIZE": "640x360",
        })
        game_start = ["-g", info["game_dir"]]
        first = [str(part) for part in game_start] + ["-nointro", "-devmode"]
        if save_fixture is not None:
            first += ["-save", "1"]
        else:
            first += ["-nomenu"]
        game_proc, game_job = _start_child(
            [info["engine"], *first], work_game, game_env, game_log)
        deadline = time.monotonic() + args.timeout
        while True:
            server_code = server_proc.poll()
            game_code = game_proc.poll()
            if server_code is not None:
                break
            if game_code is not None:
                game_exited_early = True
                break
            if time.monotonic() >= deadline:
                timed_out = True
                break
            time.sleep(0.25)
        _stop_child(game_proc, game_job)
        game_job = None
        _stop_child(server_proc, server_job)
        server_job = None
        server_code = server_proc.returncode
        game_code = game_proc.returncode
        # The game/server processes are closed before logs are read, so the
        # engine log and both hash values cover all written raw bytes.
        server_raw = read_log_bytes(server_log)
        game_raw = read_log_bytes(game_log)
        engine_raw = read_log_bytes(work_game / "log.txt")
        server_log_text = (server_raw or b"").decode("utf-8", errors="replace")
        checks = verify_server_log(server_log_text)
        failures = list(checks["failures"])
        if server_raw is None:
            failures.append("server.log is missing")
        if engine_raw is None:
            failures.append("engine log game/log.txt is missing")
        if timed_out:
            failures.append(f"scenario timed out after {args.timeout:g}s")
        if server_code != 0:
            failures.append(f"server exited with code {server_code}")
        if game_exited_early:
            failures.append(f"game exited early with code {game_code}")
        save_written = slots / "save_slot_7.sav"
        save_info = None
        if not save_written.is_file() or save_written.stat().st_size == 0:
            failures.append("scenario did not leave world-components/save_slot_7.sav in the isolated game directory")
        else:
            save_info = {"path": str(save_written), "size": save_written.stat().st_size,
                         "sha256": sha256_file(save_written)}
        after_saves = snapshot_user_saves(Path(info["game_dir"]))
        if after_saves != before_saves:
            failures.append("user save directories changed during the isolated run")
        if not game_raw and not engine_raw:
            failures.append("game.log and the engine log are empty; the real game produced no log")
        engine_connected = bool(engine_raw and b"[ai] connected" in engine_raw)
        if not engine_connected:
            failures.append("engine log has no '[ai] connected' evidence of the real game session")
        def raw_hash(raw: bytes | None) -> str | None:
            return hashlib.sha256(raw).hexdigest() if raw is not None else None

        result.update({
            "finished_at": utc_now(),
            "duration_seconds": round(time.monotonic() - started, 1),
            "server_exit_code": server_code,
            "game_exit_code": game_code,
            "timed_out": timed_out,
            "game_exited_early": game_exited_early,
            "checks": checks,
            "save_written": save_info,
            "user_saves_unchanged": after_saves == before_saves,
            "engine_log_has_ai_connected": engine_connected,
            "log_bytes": {
                "server.log": len(server_raw) if server_raw is not None else None,
                "game.log": len(game_raw) if game_raw is not None else None,
                "engine_log.txt": len(engine_raw) if engine_raw is not None else None,
            },
            "log_sha256": {
                "server.log": raw_hash(server_raw),
                "game.log": raw_hash(game_raw),
                "engine_log.txt": raw_hash(engine_raw),
            },
            "failures": failures,
            "passed": not failures,
            "outcome": "passed" if not failures else ("timeout" if timed_out else "failed"),
        })
        return result, 0 if not failures else 1
    except Exception as error:  # noqa: BLE001 - record every runner failure in result.json
        result.update({
            "finished_at": utc_now(),
            "duration_seconds": round(time.monotonic() - started, 1),
            "server_exit_code": server_code,
            "game_exit_code": game_code,
            "timed_out": timed_out,
            "failures": [f"{type(error).__name__}: {error}"],
            "passed": False,
            "outcome": "timeout" if timed_out else "failed",
        })
        return result, 1
    finally:
        _stop_child(game_proc, game_job)
        _stop_child(server_proc, server_job)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", required=True)
    parser.add_argument("--run-dir")
    parser.add_argument("--engine", required=True)
    parser.add_argument("--game-dir", required=True)
    parser.add_argument("--base")
    parser.add_argument("--converter")
    parser.add_argument("--server-exe", required=True)
    parser.add_argument("--storygraph-tool")
    parser.add_argument("--save", help="save fixture to load; omit for the explicit new-game SAVE= mode")
    parser.add_argument("--timeout", type=float, default=420.0)
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--revision")
    parser.add_argument("--dirty", default="0")
    parser.add_argument("--diff-sha")
    parser.add_argument("--manifest-sha")
    parser.add_argument("--preflight", action="store_true",
                        help="check resources and data without starting the server or game")
    args = parser.parse_args(argv)
    if not math.isfinite(args.timeout) or args.timeout <= 0:
        print("vanilla_line: --timeout must be positive", file=sys.stderr)
        return 2
    info, errors = check_resources(args)
    if args.preflight:
        print(json.dumps({"ok": not errors, "errors": errors, "resources": info}, ensure_ascii=False, indent=2))
        return 0 if not errors else 2
    if not args.run_dir:
        print("vanilla_line: --run-dir is required unless --preflight is used", file=sys.stderr)
        return 2
    run_dir = Path(args.run_dir).expanduser().resolve()
    try:
        ensure_empty_dir(run_dir, "run")
    except ValueError as error:
        print(f"vanilla_line: {error}", file=sys.stderr)
        return 2
    if errors:
        print("vanilla_line: preflight failed:\n  " + "\n  ".join(errors), file=sys.stderr)
        payload = {"schema": 1, "scenario": "vanilla_line", "execution": "real",
                   "passed": False, "outcome": "setup_error",
                   "failures": errors, "resources": info,
                   "finished_at": utc_now(), "revision": args.revision or os.environ.get("GQ_REVISION")}
        (run_dir / "result.json").write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
                                              encoding="utf-8")
        return 2
    result, code = run_scenario(args, info)
    (run_dir / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n",
                                         encoding="utf-8")
    print(f"vanilla_line: {result.get('outcome')} passed={result.get('passed')} "
          f"checks={result.get('checks', {}).get('summary')} failures={len(result.get('failures', []))}")
    for item in result.get("failures", []):
        print(f"  - {item}", file=sys.stderr)
    print(f"result: {run_dir / 'result.json'}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
