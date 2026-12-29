#!/usr/bin/env python3
"""Run pooled engine builds, island acceptance, worktree cleanup and disk overview on Windows Ryzen (ryzen-win).

Used by scripts/island.sh and scripts/ryzen.sh when RYZEN_HOST=ryzen-win or when the Linux
host `ryzen` is unreachable and `ryzen-win` responds over SSH.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import io
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import threading
import time
import uuid
from pathlib import Path, PureWindowsPath

WIN_HOST_DEFAULT = "ryzen-win"
WIN_ROOT_DEFAULT = r"D:\gothic-ai"
ISLAND_REMOTE = r"source\scripts\windows\island-remote.ps1"
STORAGE = Path(__file__).with_name("windows") / "ryzen-storage.ps1"

SYNC_EXCLUDE_DIRS = {
    ".git",
    ".codex",
    "secrets",
    ".venv",
    "venv",
    "__pycache__",
    ".pytest_cache",
    ".ruff_cache",
    ".mypy_cache",
    "node_modules",
}
SYNC_EXCLUDE_ROOT_DIRS = {
    ".bench",
    ".bench-out",
    ".shorts",
    ".ryzen",
    "game",
    "data",
    "tts-samples",
}
SYNC_EXCLUDE_SUBPATHS = {
    ".claude/worktrees",
    "site/_build",
}


def encode_ps(script: str) -> str:
    return base64.b64encode(script.encode("utf-16le")).decode("ascii")


def ps_quote(value: str) -> str:
    return "'" + value.replace("'", "''") + "'"


# Under Windows OpenSSH a console read issued before a byte arrives never wakes
# up, even after the data comes. Only read what PeekNamedPipe reports.
PIPE_PS = """
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class RunnerPipe {
 [DllImport("kernel32.dll")] public static extern IntPtr GetStdHandle(int n);
 [DllImport("kernel32.dll")] public static extern bool PeekNamedPipe(IntPtr h, IntPtr b, uint n, IntPtr r, out uint avail, IntPtr left);
}
'@
$handle=[RunnerPipe]::GetStdHandle(-10)
$stream=[Console]::OpenStandardInput()
""".strip()


def read_script_ps(size: int) -> str:
    """Read exactly size bytes of base64 from stdin without waiting for its end, then run them."""
    return PIPE_PS + f"""
$data = New-Object byte[] {size}
$got = 0
$timer = [Diagnostics.Stopwatch]::StartNew()
while ($got -lt {size}) {{
    $avail = [uint32]0
    $open = [RunnerPipe]::PeekNamedPipe($handle,[IntPtr]::Zero,0,[IntPtr]::Zero,[ref]$avail,[IntPtr]::Zero)
    if ($avail -gt 0) {{
        $got += $stream.Read($data, $got, [Math]::Min([int]$avail, {size} - $got))
        $timer.Restart()
    }} elseif (!$open -or $timer.ElapsedMilliseconds -gt 45000) {{
        [Console]::Error.WriteLine("Script input stopped at $got of {size} bytes")
        exit 76
    }} else {{ Start-Sleep -Milliseconds 20 }}
}}
$src = [Convert]::FromBase64String([Text.Encoding]::ASCII.GetString($data))
& ([scriptblock]::Create([Text.Encoding]::Unicode.GetString($src)))
"""


def ssh_base(host: str, timeout: int = 10) -> list[str]:
    return ["ssh", "-T", "-o", "BatchMode=yes", "-o", f"ConnectTimeout={timeout}", host]


def run_ps(host: str, script: str, *, check: bool = False, capture: bool = True, timeout: int | None = None) -> subprocess.CompletedProcess:
    wrapped = "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8\n" + script
    # Windows OpenSSH via cmd.exe has an 8191 character command line limit.
    # A branch switch can remove hundreds of paths in a single sync.
    payload = None
    encoded = encode_ps(wrapped)
    if len(encoded) > 7500:
        payload = encoded
        encoded = encode_ps(read_script_ps(len(payload)))
    cmd = ssh_base(host) + [
        "powershell", "-NoProfile", "-NonInteractive", "-OutputFormat", "Text",
        "-EncodedCommand", encoded,
    ]
    return subprocess.run(
        cmd, input=payload, text=True, encoding="utf-8", errors="replace",
        capture_output=capture, check=check, timeout=timeout,
    )


def ssh_reachable(host: str, is_windows: bool = False, timeout: int = 5) -> bool:
    probe = "exit 0" if is_windows else "true"
    try:
        res = subprocess.run(
            ssh_base(host, timeout=timeout) + [probe],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            timeout=timeout + 3, check=False,
        )
        return res.returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        return False


def resolve_host(requested: str | None, win_host: str = WIN_HOST_DEFAULT,
                 linux_host: str = "ryzen") -> tuple[str, str]:
    """Return (platform, host) where platform is 'linux' or 'windows'."""
    host = (requested or linux_host).strip()
    if host == win_host:
        if win_host and ssh_reachable(win_host, is_windows=True):
            return ("windows", win_host)
        raise RuntimeError(f"Windows host {win_host} is unreachable")
    if host != linux_host:
        return ("linux", host)
    if ssh_reachable(linux_host, is_windows=False):
        return ("linux", linux_host)
    if win_host and ssh_reachable(win_host, is_windows=True):
        print(f"Ryzen: Linux host {linux_host} unreachable, using {win_host}", file=sys.stderr)
        return ("windows", win_host)
    if not win_host:
        raise RuntimeError(f"Linux host {linux_host} is unreachable")
    raise RuntimeError(f"Neither {linux_host} nor {win_host} is reachable over SSH")


def perf_checkout_name(root: Path) -> str:
    resolved = root.resolve()
    name = resolved.parent.name if "worktrees" in resolved.parent.parts else resolved.name
    return name + "-" + hashlib.sha256(str(resolved).encode()).hexdigest()[:12]


def validate_worktree(name: str) -> str:
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9._-]*", name):
        raise ValueError(f"Unsafe worktree name: {name}")
    return name


class RemoteWinLock:
    """Exclusive worktree lock on ryzen-win held by a live SSH session (exit 75 if busy)."""

    def __init__(self, host: str, lock_path: str):
        self.host = host
        self.lock_path = lock_path
        self.proc: subprocess.Popen | None = None
        self.stop = threading.Event()
        self.writer: threading.Thread | None = None

    def acquire(self) -> int:
        script = rf"""
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
{PIPE_PS}
$lockPath = {ps_quote(self.lock_path)}
$parent = Split-Path -Parent $lockPath
if (-not (Test-Path -LiteralPath $parent)) {{ New-Item -ItemType Directory -Force -Path $parent | Out-Null }}
try {{
    $fs = [System.IO.File]::Open($lockPath, [System.IO.FileMode]::OpenOrCreate, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
    # A previous controller may have disconnected during its build or run.
    # Both slot reuse and worktree clean must respect the surviving phase.
    $active = [IO.Path]::ChangeExtension($lockPath, '.active')
    if ($lockPath.EndsWith('.lock') -and [IO.File]::Exists($active)) {{
        [IO.File]::Open($active, 'Open', 'ReadWrite', 'None').Dispose()
    }}
}} catch [System.IO.IOException] {{
    Write-Output 'busy'
    exit 75
}}
try {{
    Write-Output 'locked'
    # Windows OpenSSH can leave stdin open after a disconnect. Never leave a
    # slot occupied forever, and never stop a remote process by a recycled PID.
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.ElapsedMilliseconds -lt 45000) {{
      $avail = [uint32]0
      if (![RunnerPipe]::PeekNamedPipe($handle,[IntPtr]::Zero,0,[IntPtr]::Zero,[ref]$avail,[IntPtr]::Zero)) {{ break }}
      if ($avail -gt 0) {{
        if ($stream.ReadByte() -ne 49) {{ break }}
        $timer.Restart()
      }}
      Start-Sleep -Milliseconds 250
    }}
}} finally {{
    $fs.Dispose()
}}
"""
        cmd = ssh_base(self.host) + [
            "powershell", "-NoProfile", "-NonInteractive", "-OutputFormat", "Text",
            "-EncodedCommand", encode_ps(script),
        ]
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace",
        )
        assert self.proc.stdout is not None
        line = self.proc.stdout.readline().strip()
        if line == "locked":
            self.stop.clear()
            self.writer = threading.Thread(target=self.keep_alive, daemon=True)
            self.writer.start()
            return 0
        rc = self.release()
        return 75 if line == "busy" or rc == 75 else 76

    def keep_alive(self) -> None:
        assert self.proc and self.proc.stdin
        while not self.stop.wait(10):
            try:
                self.proc.stdin.write("1")
                self.proc.stdin.flush()
            except OSError:
                self.stop.set()

    def check(self) -> None:
        if self.stop.is_set() or self.proc is None or self.proc.poll() is not None:
            raise RuntimeError(f"Lost remote lock {self.lock_path}")

    def release(self) -> int:
        proc = self.proc
        if proc is None:
            return 0
        self.stop.set()
        if self.writer:
            self.writer.join()
            self.writer = None
            try:
                # Keep the pipe open until Windows has consumed the release.
                proc.stdin.write("0")
                proc.stdin.flush()
                proc.wait(timeout=5)
            except (OSError, subprocess.TimeoutExpired):
                pass
        self.proc = None
        try:
            proc.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.communicate()
        return proc.returncode


def collect_local_manifest(root: Path) -> dict[str, str]:
    manifest: dict[str, str] = {}
    root = root.resolve()
    for dirpath, dirnames, filenames in os.walk(root):
        rel_dir = Path(dirpath).relative_to(root)
        rel_posix = "" if rel_dir == Path(".") else rel_dir.as_posix()
        kept = []
        for d in sorted(dirnames):
            if d in SYNC_EXCLUDE_DIRS or d == "build" or d.startswith(("build-", "cmake-build-")):
                continue
            if not rel_posix and d in SYNC_EXCLUDE_ROOT_DIRS:
                continue
            sub = f"{rel_posix}/{d}" if rel_posix else d
            if sub in SYNC_EXCLUDE_SUBPATHS:
                continue
            kept.append(d)
        dirnames[:] = kept
        for fname in sorted(filenames):
            if fname == ".DS_Store" or fname.startswith(".env") or fname.endswith((".local.toml", ".sav")):
                continue
            fpath = Path(dirpath) / fname
            if fpath.is_symlink() or not fpath.is_file():
                continue
            rel_file = f"{rel_posix}/{fname}" if rel_posix else fname
            manifest[rel_file] = hashlib.sha256(fpath.read_bytes()).hexdigest()
    return manifest


def sync_source(host: str, root: Path, state_dir: str, *, slot_files: dict[str, str] | None = None) -> tuple[int, int]:
    """Incremental SHA-256 sync from Mac to ryzen-win preserving unchanged mtimes for Ninja."""
    source_dir = state_dir + r"\source"
    manifest_path = state_dir + r"\.sync-manifest.json"
    local_manifest = collect_local_manifest(root)
    # A previous worktree may predate the pool entirely. Use the controller's
    # matched PowerShell files without changing anything in the source checkout.
    controller = STORAGE.resolve().parents[2]
    overrides = {}
    if slot_files is not None and root.resolve() != controller:
        for name in ("common.ps1", "messages.ru.json", "ryzen-storage.ps1", "island-remote.ps1"):
            rel = f"scripts/windows/{name}"
            overrides[rel] = controller / rel
            local_manifest[rel] = hashlib.sha256(overrides[rel].read_bytes()).hexdigest()

    read_script = f"""
$src = {ps_quote(source_dir)}
$man = {ps_quote(manifest_path)}
if ((Test-Path -LiteralPath $src) -and (Test-Path -LiteralPath $man)) {{
    Get-Content -LiteralPath $man -Raw -Encoding UTF8
}} else {{
    Write-Output '{{}}'
}}
"""
    if slot_files is not None:
        remote_manifest = slot_files
    else:
        res = run_ps(host, read_script)
        if res.returncode != 0:
            raise RuntimeError(f"Failed to read remote sync manifest: {res.stderr.strip()}")
        remote_manifest = json.loads(res.stdout.strip() or "{}")
    if not isinstance(remote_manifest, dict):
        raise ValueError("Invalid source manifest")
    for rel in (*remote_manifest, *local_manifest):
        path = PureWindowsPath(rel)
        if path.anchor or ".." in path.parts or ":" in rel or not path.name:
            raise ValueError(f"Invalid source path: {rel!r}")

    to_upload = sorted(k for k, h in local_manifest.items() if remote_manifest.get(k) != h)
    to_delete = sorted(k for k in remote_manifest if k not in local_manifest)
    if slot_files is not None and not to_upload and not to_delete:
        return (0, 0)

    prep_script = f"""
$ErrorActionPreference = 'Stop'
$src = {ps_quote(source_dir)}
if (-not (Test-Path -LiteralPath $src)) {{ New-Item -ItemType Directory -Force -Path $src | Out-Null }}
"""
    if to_delete:
        del_json = json.dumps(to_delete)
        prep_script += f"""
$delList = {ps_quote(del_json)} | ConvertFrom-Json
foreach ($rel in $delList) {{
    $target = Join-Path $src ($rel -replace '/', '\\')
    if (Test-Path -LiteralPath $target -PathType Leaf) {{ Remove-Item -LiteralPath $target -Force }}
}}
"""
    prep = run_ps(host, prep_script)
    if prep.returncode != 0:
        raise RuntimeError(f"Failed to prepare remote source dir: {prep.stderr.strip()}")

    if to_upload or (slot_files is None and (to_delete or not remote_manifest)):
        sync_mtime = int(time.time())

        def stamp_mtime(info: tarfile.TarInfo) -> tarfile.TarInfo:
            # Stamp changed files with the sync time (like rsync --no-times on Linux) so Ninja
            # rebuilds sources edited before the previous build while unchanged files keep old mtimes.
            info.mtime = sync_mtime
            return info

        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:gz", compresslevel=3) as tf:
            for rel in to_upload:
                tf.add(overrides.get(rel, root / rel), arcname="source/" + rel, recursive=False, filter=stamp_mtime)
            if slot_files is None:
                manifest_bytes = (json.dumps(local_manifest, sort_keys=True) + "\n").encode("utf-8")
                info = tarfile.TarInfo(name=".sync-manifest.json")
                info.size = len(manifest_bytes)
                info.mtime = sync_mtime
                tf.addfile(info, io.BytesIO(manifest_bytes))
        payload = buf.getvalue()
        # Use the builder's clock for Ninja, including when the client clock lags.
        tar_cmd = ssh_base(host) + [f'tar -xmzf - -C "{state_dir}"']
        upload = subprocess.run(tar_cmd, input=payload, capture_output=True, check=False)
        if upload.returncode != 0:
            raise RuntimeError(f"Remote tar extract failed: {upload.stderr.decode(errors='replace').strip()}")
    return (len(to_upload), len(to_delete))


def storage_ps(host: str, command: str, *, timeout: int | None = None) -> str:
    script = "$ErrorActionPreference = 'Stop'\n" + STORAGE.read_text(encoding="ascii") + "\n" + command
    result = run_ps(host, script, timeout=timeout)
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or f"Storage command failed ({result.returncode})")
    return result.stdout.strip()


def result_hashes(root: Path) -> dict[str, str]:
    def failed(error: OSError) -> None:
        raise error

    hashes = {}
    for directory, dirs, files in os.walk(root, onerror=failed):
        for name in dirs + files:
            path = Path(directory) / name
            if path.is_symlink() or name == ".keep" or not (path.is_dir() or path.is_file()):
                raise ValueError(f"Protected result entry: {path}")
            if path.is_file():
                with path.open("rb") as stream:
                    hashes[path.relative_to(root).as_posix()] = hashlib.file_digest(stream, "sha256").hexdigest()
    if not hashes:
        raise ValueError(f"Empty result directory: {root}")
    return hashes


def verify_archive(directory: Path, expected: dict[str, str]) -> None:
    actual = result_hashes(directory)
    # macOS on SMB writes AppleDouble metadata alongside regular files. Never
    # skip a source file, an orphan ._ file or an unrecognized sidecar.
    for extra in actual.keys() - expected.keys():
        path = Path(extra)
        if path.name.startswith("._") and path.name[2:] and path.with_name(path.name[2:]).as_posix() in expected:
            with (directory / path).open("rb") as stream:
                if stream.read(8) == bytes.fromhex("00051607 00020000"):
                    del actual[extra]
    if actual != expected:
        raise RuntimeError(f"NAS copy differs from source: {directory}")


def archive_results(local_out: Path, relative: Path) -> dict[str, str]:
    """Write to the controller's mounted NAS, not the Windows player's read-only share."""
    default = "/Volumes/shared/gothic-ai" if sys.platform == "darwin" else "/mnt/shared/gothic-ai"
    root = Path(os.environ.get("GOTHIC_NAS_ROOT", default)).expanduser().absolute()
    dest = root / "archive" / "ryzen-win" / relative
    if ".." in relative.parts or relative.is_absolute() or any(p.is_symlink() for p in (dest, *dest.parents)):
        raise ValueError(f"Unsafe NAS path: {dest}")
    if not root.is_dir() or not any(p.is_mount() for p in (root, *root.parents) if p.parent != p):
        raise RuntimeError(f"NAS is not mounted: {root}")
    source = result_hashes(local_out)
    staging = dest.with_name(f".{dest.name}-{uuid.uuid4().hex}.partial")
    if not dest.exists():
        shutil.copytree(local_out, staging, symlinks=True, copy_function=shutil.copyfile)
        verify_archive(staging, source)
        staging.rename(dest)
    else:
        verify_archive(dest, source)
    print(f"Ryzen: verified {len(source)} files at {dest}", flush=True)
    return source


def retire_results(host: str, root: str, remote: str, hashes: dict[str, str]) -> None:
    # A previous bench may have handed this path to another run. Compare the
    # actual bytes again immediately before removing the archived copy.
    storage_ps(host, f"""
$dir = {ps_quote(remote)}
Assert-RunnerPath $dir {ps_quote(root)}
$expected = {ps_quote(json.dumps(hashes))} | ConvertFrom-Json
$actual = Get-RunnerHashes $dir
if ($actual.Count -ne {len(hashes)}) {{ throw "Result file count changed: $dir" }}
foreach ($prop in $expected.PSObject.Properties) {{
    if ($actual[$prop.Name] -ne $prop.Value) {{ throw "Result changed: $($prop.Name)" }}
}}
Remove-Item -LiteralPath $dir -Recurse -Force
""")


def download_dir(host: str, remote_dir: str, local_out: Path) -> None:
    empty = not local_out.exists() or not any(local_out.iterdir())
    tar_cmd = ssh_base(host) + [f'tar -cf - -C "{remote_dir}" .']
    with subprocess.Popen(tar_cmd, stdout=subprocess.PIPE) as proc:
        assert proc.stdout is not None
        with tarfile.open(fileobj=proc.stdout, mode="r|*") as tf:
            for entry in tf:
                if not (entry.isfile() or entry.isdir()):
                    raise ValueError(f"Unsupported result entry: {entry.name}")
                tf.extract(entry, local_out, filter="data")
        while proc.stdout.read(65536):
            pass
        if proc.wait():
            raise RuntimeError(f"Failed to download {remote_dir}")

    # Only new, single-run output directories marked by run_perf_1440p.ps1
    # participate. Preserve legacy downloads and arbitrary user directories.
    meta = local_out / "run_meta.json"
    remote = PureWindowsPath(remote_dir)
    root = PureWindowsPath(os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    if not empty or not meta.is_file() or not remote.is_relative_to(root) or ".." in remote.parts:
        return
    parts = remote.relative_to(root).parts
    if len(parts) != 4 or parts[1] != "runs":
        return
    try:
        record = json.loads(meta.read_text(encoding="utf-8-sig"))
        token = record.get("ryzen_archive_id") if isinstance(record, dict) else None
        if isinstance(token, str) and re.fullmatch("[0-9a-f]{32}", token) and record.get("out_dir") == str(remote):
            hashes = archive_results(local_out, Path("perf", *parts, token))
            retire_results(host, str(root), remote_dir, hashes)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        print(f"Ryzen: preserving {remote_dir}: {exc}", file=sys.stderr)


def island_phase(action: str, slot: str, worktree_state: str, run_dir: str, queue: list[str],
                 target: str | None = None, benchmark: bool = False) -> int:
    remote_ps = rf"{slot}\{ISLAND_REMOTE}"
    options = f"-Target {ps_quote(target)}" if target else ""
    if benchmark:
        options += " -Benchmark"
    script = f"""
$ErrorActionPreference = 'Stop'
$guard = [IO.File]::Open({ps_quote(slot + '.active')}, 'OpenOrCreate', 'ReadWrite', 'None')
try {{
    $worktreeGuard = [IO.File]::Open({ps_quote(worktree_state + '.active')}, 'OpenOrCreate', 'ReadWrite', 'None')
    & powershell -NoProfile -ExecutionPolicy Bypass -File {ps_quote(remote_ps)} -Action {action} -StateDir {ps_quote(slot)} -RunDir {ps_quote(run_dir)} {options}
    exit $LASTEXITCODE
}} finally {{
    if ($worktreeGuard) {{ $worktreeGuard.Dispose() }}
    $guard.Dispose()
}}
"""
    # Full game builds have taken more than an hour on a loaded machine.
    limit, name = ("2h", f"build-{target}") if target else ("30m", f"island-{action}")
    # The .exe name routes the job to the Windows queue. gq returns 75 when the
    # wait expires and 76 when the runner is offline.
    return subprocess.run([
        sys.executable, str(Path(__file__).with_name("gq")), "run", "--class", "quick", *queue,
        "--max", limit, "--wait-max", os.environ.get("RYZEN_LOCK_WAIT", "900"), "--name", name,
        "--", "powershell.exe", "-NoProfile", "-NonInteractive", "-OutputFormat", "Text",
        "-EncodedCommand", encode_ps("[Console]::OutputEncoding = [System.Text.Encoding]::UTF8\n" + script),
    ], env={**os.environ, "GQ_OWNER": PureWindowsPath(worktree_state).name}, check=False).returncode


def git_revision(root: Path) -> dict:
    """Record the exact checkout state: HEAD, manifest digest and patch digest."""
    def git(*args):
        return subprocess.run(["git", "-C", str(root), *args], capture_output=True, check=True).stdout

    head = git("rev-parse", "HEAD")
    status = git("status", "--porcelain")
    diff = git("diff", "--binary", "HEAD")
    manifest = collect_local_manifest(root)
    manifest_bytes = json.dumps(manifest, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return {
        "revision": head.decode().strip(),
        "dirty": bool(status.strip()),
        "diff_sha256": hashlib.sha256(diff).hexdigest(),
        "manifest_sha256": hashlib.sha256(manifest_bytes).hexdigest(),
    }


def sender_save(root: Path) -> tuple[str | None, str | None]:
    """Resolve SAVE like scripts/e2e.sh: unset means the default slot 1 file."""
    if "SAVE" in os.environ:
        value = os.environ["SAVE"]
        if value == "":
            return None, None  # explicit new-game mode, SAVE=
        path = Path(value).expanduser()
    else:
        common = subprocess.run(
            ["git", "-C", str(root), "rev-parse", "--path-format=absolute", "--git-common-dir"],
            capture_output=True, text=True, check=False,
        )
        if common.returncode != 0:
            raise RuntimeError("cannot resolve the default SAVE path from git")
        path = Path(common.stdout.strip()).parent / "world-components" / "save_slot_1.sav"
    path = path.resolve()
    if not path.is_file():
        raise RuntimeError(f"Missing SAVE: {path} (use SAVE= for the documented new-game mode)")
    return str(path), hashlib.sha256(path.read_bytes()).hexdigest()


def windows_gq_env(owner_name: str) -> dict[str, str]:
    """Environment for the local shared Windows queue (no per-worktree queue)."""
    return {**os.environ, "GQ_OWNER": owner_name, "GQ_PROFILE": "ryzen-win", "PYTHONUTF8": "1"}


def runner_arguments(args, *, source_root: str, run_dir: str | None,
                     game_dir: str, base: str | None, engine: str,
                     server_exe: str, converter: str | None, storygraph_tool: str | None,
                     save: str | None, revision: dict | None = None) -> list[str]:
    argv = [
        "--source-root", source_root,
        "--engine", engine,
        "--game-dir", game_dir,
        "--server-exe", server_exe,
        "--timeout", f"{args.timeout:g}",
    ]
    if revision is not None:
        argv += ["--revision", revision["revision"], "--dirty", "1" if revision["dirty"] else "0",
                 "--diff-sha", revision["diff_sha256"], "--manifest-sha", revision["manifest_sha256"]]
    if run_dir:
        argv += ["--run-dir", run_dir]
    if base:
        argv += ["--base", base]
    if converter:
        argv += ["--converter", converter]
    if storygraph_tool:
        argv += ["--storygraph-tool", storygraph_tool]
    if save:
        argv += ["--save", save]
    return argv


def local_game_dir(args) -> str:
    if args.game_dir:
        return args.game_dir
    if os.environ.get("GOTHIC_DIR"):
        return os.environ["GOTHIC_DIR"]
    settings = Path.home() / ".config" / "gothic-ai" / "settings.toml"
    try:
        import tomllib
        data = tomllib.loads(settings.read_text(encoding="utf-8"))
        value = data.get("game", {}).get("dir")
        if value:
            return str(value)
    except (OSError, ValueError):
        pass
    return r"C:\Games\Steam\steamapps\common\Gothic II"


def queue_timing(gq_home: Path, owner_name: str, not_before: float) -> dict | None:
    """Read the last finished queue event for this run from the shared journal."""
    journal = gq_home / "journal.jsonl"
    found = None
    try:
        with journal.open(encoding="utf-8") as source:
            for line in source:
                try:
                    record = json.loads(line)
                except ValueError:
                    continue
                if (record.get("event") == "finished"
                        and record.get("owner") == owner_name
                        and record.get("name") == "e2e vanilla_line"
                        and float(record.get("time", 0)) >= not_before):
                    found = record
    except (OSError, ValueError):
        return None
    if found is None:
        return None
    return {
        "id": found.get("id"),
        "wait_seconds": round(float(found.get("wait", 0)), 2),
        "run_seconds": round(float(found.get("duration", 0)), 2),
        "reason": found.get("reason"),
        "code": found.get("code"),
        "submitted": found.get("submitted"),
        "start": found.get("start"),
        "end": found.get("time"),
    }


def cmd_vanilla_line(args) -> int:
    """Run the supported local Windows vanilla_line e2e through the shared queue."""
    root = Path(args.root).resolve()
    if os.name != "nt":
        print("vanilla-line is only supported on local Windows", file=sys.stderr)
        return 2
    worktree = args.worktree or (root.parent.name if "worktrees" in root.parts else root.name)
    try:
        worktree = validate_worktree(worktree)
    except ValueError as error:
        print(str(error), file=sys.stderr)
        return 2
    stamp = time.strftime("%Y%m%dT%H%M%SZ", time.gmtime())
    out = (Path(args.out).expanduser().resolve() if args.out else
           Path.home() / "gothic-ai" / "vanilla-line" / f"{stamp}-{worktree}")
    if out.exists() and (not out.is_dir() or any(out.iterdir())):
        print(f"vanilla-line: output directory must be empty: {out}", file=sys.stderr)
        return 2
    out.mkdir(parents=True, exist_ok=True)
    if getattr(args, "new_game", False):
        save_path = None
    elif getattr(args, "save_file", None):
        path = Path(args.save_file).expanduser().resolve()
        if not path.is_file():
            print(f"vanilla-line: Missing SAVE: {path}", file=sys.stderr)
            return 2
        save_path = str(path)
    else:
        try:
            save_path, _ = sender_save(root)
        except (OSError, RuntimeError) as error:
            print(f"vanilla-line: {error}", file=sys.stderr)
            return 2
    try:
        timeout = args.timeout if args.timeout is not None else float(os.environ.get("TIMEOUT", "420"))
    except ValueError:
        print("vanilla-line: invalid TIMEOUT", file=sys.stderr)
        return 2
    if not math.isfinite(timeout) or timeout <= 0:
        print("vanilla-line: timeout must be positive", file=sys.stderr)
        return 2
    args.timeout = timeout
    wait_max = args.wait_max if args.wait_max is not None else 600.0
    if not math.isfinite(wait_max) or wait_max < 0:
        print("vanilla-line: wait-max must be nonnegative", file=sys.stderr)
        return 2
    game_dir = local_game_dir(args)
    base = args.base or os.environ.get("JIVAT_BASE")
    engine = args.engine or os.environ.get("GOTHIC_ENGINE") or str(
        root / "Jivat" / "build" / "jivat" / "Gothic2Notr.exe")
    converter = args.converter or os.environ.get("CONTENT_CONVERT") or str(Path(engine).with_name("content-convert.exe"))
    server_exe = args.server_exe or os.environ.get("GOTHIC_AI_SERVER_EXE") or str(
        root / "server" / ".venv" / "Scripts" / "gothic-ai.exe")
    storygraph_tool = args.storygraph_tool or os.environ.get("STORYGRAPH_TOOL")
    source_root = str(root)
    runner_script = str(root / "scripts" / "windows" / "vanilla_line_runner.py")
    local_run_dir = out / "run"
    common = {"game_dir": game_dir, "base": base, "engine": engine, "server_exe": server_exe,
              "converter": converter, "storygraph_tool": storygraph_tool}
    preflight_argv = runner_arguments(
        args, source_root=source_root, run_dir=None, save=save_path, **common)
    preflight_argv.append("--preflight")
    gq_env = windows_gq_env(worktree)
    preflight = subprocess.run([sys.executable, runner_script, *preflight_argv], env=gq_env,
                               capture_output=True, text=True, encoding="utf-8",
                               errors="replace", check=False)
    pre_stdout, pre_stderr, pre_rc = preflight.stdout, preflight.stderr, preflight.returncode
    (out / "preflight.log").write_text(
        f"exit: {pre_rc}\n--- stdout ---\n{pre_stdout}\n--- stderr ---\n{pre_stderr}\n",
        encoding="utf-8")
    if pre_rc != 0:
        print(f"vanilla-line: preflight failed (exit {pre_rc}); see {out / 'preflight.log'}", file=sys.stderr)
        if pre_stderr.strip():
            print(pre_stderr.strip(), file=sys.stderr)
        return 2
    try:
        pre_data = json.loads(pre_stdout)
        if not pre_data.get("ok"):
            raise ValueError("preflight reported ok=false")
    except (ValueError, TypeError) as error:
        print(f"vanilla-line: invalid preflight result: {error}", file=sys.stderr)
        return 2
    (out / "preflight.json").write_text(pre_stdout, encoding="utf-8")
    try:
        revision = git_revision(root)
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"vanilla-line: cannot record the source revision: {error}", file=sys.stderr)
        return 2
    # The installation's current pointer may change while this job waits.
    common["base"] = pre_data["resources"]["base"]
    job_argv = runner_arguments(
        args, source_root=source_root, run_dir=str(local_run_dir), save=save_path, revision=revision, **common)
    job_max = max(60.0, timeout + 60.0)
    gq_cmd = [
        sys.executable, str(root / "scripts" / "gq"), "--local",
        "run", "--class", "quick", "--threads", "4", "--mem", "5G", "--gpu-mem", "2G",
        "--display", "--display-shared", "--display-layout", "2",
        "--max", f"{job_max:g}", "--wait-max", f"{wait_max:g}",
        "--name", "e2e vanilla_line", "--",
        sys.executable, runner_script, *job_argv,
    ]
    gq_log = out / "gq.log"
    queue_started = time.time()
    with gq_log.open("ab") as log:
        proc = subprocess.Popen(gq_cmd, env=gq_env, stdin=subprocess.PIPE,
                                stdout=log, stderr=subprocess.STDOUT)
        try:
            gq_rc = proc.wait()
        finally:
            if proc.stdin is not None:
                proc.stdin.close()
    queue_elapsed = time.time() - queue_started
    print(f"vanilla-line: gq exit {gq_rc}, log {gq_log}", flush=True)
    gq_home = Path(os.environ.get("GQ_HOME") or Path.home() / "gothic-ai" / "queue").expanduser()
    timing = queue_timing(gq_home, worktree, queue_started - 1.0)
    result_path = local_run_dir / "result.json"
    summary = {
        "scenario": "vanilla_line",
        "passed": False,
        "gq_exit_code": gq_rc,
        "revision": revision["revision"],
        "dirty": revision["dirty"],
        "manifest_sha256": revision["manifest_sha256"],
        "diff_sha256": revision["diff_sha256"],
        "engine": engine,
        "engine_sha256": None,
        "base": base or (pre_data.get("resources") or {}).get("base"),
        "local_out": str(out),
        "result": str(result_path),
        "queue": timing,
        "queue_elapsed_seconds": round(queue_elapsed, 2),
        "failures": [],
    }
    if not result_path.is_file():
        summary["failures"] = [f"result.json is missing at {result_path}"]
        (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
                                          encoding="utf-8")
        print(f"vanilla-line: result.json is missing at {result_path}", file=sys.stderr)
        return gq_rc if gq_rc not in (0, None) else 1
    try:
        result = json.loads(result_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        print(f"vanilla-line: cannot read result.json: {error}", file=sys.stderr)
        return 1
    passed = (gq_rc == 0 and result.get("passed") is True
              and result.get("outcome") == "passed"
              and result.get("scenario") == "vanilla_line"
              and result.get("execution") == "real")
    summary.update({
        "passed": passed,
        "revision": result.get("revision", revision["revision"]),
        "dirty": result.get("dirty", revision["dirty"]),
        "manifest_sha256": result.get("source_manifest_sha256", revision["manifest_sha256"]),
        "diff_sha256": result.get("diff_sha256", revision["diff_sha256"]),
        "engine_sha256": result.get("engine_sha256"),
        "base": (pre_data.get("resources") or {}).get("base") or base,
        "base_fingerprint": result.get("base_fingerprint"),
        "failures": result.get("failures", []),
    })
    (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
                                      encoding="utf-8")
    print(f"vanilla-line: {'PASSED' if passed else 'FAILED'} "
          f"revision={summary['revision']} dirty={summary['dirty']} "
          f"engine={summary['engine_sha256']} artifacts={out} "
          f"queue={timing['wait_seconds'] if timing else '?'}s", flush=True)
    for failure in summary["failures"]:
        print(f"  - {failure}", file=sys.stderr)
    return 0 if passed else 1


def cmd_island(args: argparse.Namespace) -> int:
    root = Path(args.root).resolve()
    target = getattr(args, "target", None)
    if "GQ_HOME" in os.environ:
        print("island: start this outside a queue job, it queues its own work", file=sys.stderr)
        return 76
    if target is None:
        out = Path(args.out).resolve()
        out.mkdir(parents=True, exist_ok=True)
        if any(out.iterdir()):
            print("island: result directory must be empty", file=sys.stderr)
            return 76

    worktree = validate_worktree(args.worktree)
    host = args.host
    win_root = args.win_root.rstrip("\\")
    worktree_state = rf"{win_root}\e2e\{worktree}"
    lock_path = rf"{worktree_state}.lock"
    run_id = time.strftime("run-%Y%m%dT%H%M%S", time.gmtime()) + f"-{uuid.uuid4().hex}"
    kind = "runtime" if target else "island"
    run_dir = rf"{worktree_state}\{kind}\{run_id}"
    started = time.monotonic()

    lock = RemoteWinLock(host, lock_path)
    lock_rc = lock.acquire()
    if lock_rc != 0:
        if lock_rc == 75:
            print(f"island: worktree {worktree} is busy on {host}", file=sys.stderr)
        else:
            print(f"island: failed to acquire lock on {host}", file=sys.stderr)
        return lock_rc

    slot_lock = None
    run_started = False
    run_finished = False
    archived = False
    try:
        profile = "-Benchmark" if getattr(args, "benchmark", False) else ""
        if target:
            profile += " -Tools"
        order = storage_ps(host, f"Get-RunnerSlotOrder {ps_quote(win_root)} '' "
                           f"@(Get-RunnerOptions RelWithDebInfo {profile})").split()
        if sorted(order) != ["1", "2"]:
            raise RuntimeError(f"Invalid slot order: {order}")
        for index in order:
            slot = rf"{win_root}\island-pool\slot-{index}"
            candidate = RemoteWinLock(host, slot + ".lock")
            rc = candidate.acquire()
            if rc == 0:
                slot_lock = candidate
                break
            if rc != 75:
                raise RuntimeError(f"Cannot lock {slot}")
        if slot_lock is None:
            print(f"island ({host}): both build slots are busy", file=sys.stderr)
            return 75
        print(f"island ({host}): {worktree} using {slot}", flush=True)
        t0 = time.monotonic()
        files = json.loads(storage_ps(host, f"Initialize-IslandSlot {ps_quote(slot)}"))
        slot_lock.check()
        uploaded, deleted = sync_source(host, root, slot, slot_files=files)
        print(f"island ({host}): synced +{uploaded}/-{deleted} files in {time.monotonic() - t0:.1f}s", flush=True)

        t1 = time.monotonic()
        slot_lock.check()
        lock.check()
        rc = island_phase("build", slot, worktree_state, run_dir, ["--threads", "12", "--mem", "10G"],
                          target, getattr(args, "benchmark", False))
        if rc not in (0, 1):
            return 75 if rc == 75 else 76
        # The queue wait can outlive the locks. Another worktree may own the slot by now.
        slot_lock.check()
        lock.check()
        if rc or target:
            return rc
        print(f"island ({host}): build + contract ok in {time.monotonic() - t1:.1f}s", flush=True)

        t2 = time.monotonic()
        run_started = True
        rc = island_phase("run", slot, worktree_state, run_dir,
                          ["--threads", "4", "--mem", "5G", "--gpu-mem", "3G", "--display"])
        if rc not in (0, 1):
            print(f"island ({host}): preserving interrupted run at {run_dir}", file=sys.stderr)
            run_started = rc != 75
            return 75 if rc == 75 else 76
        slot_lock.check()
        lock.check()
        run_finished = True
        slot_lock.release()
        slot_lock = None
        print(f"island ({host}): run finished (exit {rc}) in {time.monotonic() - t2:.1f}s", flush=True)

        remote_output = rf"{run_dir}\output"
        download_dir(host, remote_output, out)
        try:
            hashes = archive_results(out, Path("island", worktree, run_id))
            retire_results(host, win_root, remote_output, hashes)
            archived = True
        except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
            print(f"island ({host}): archive incomplete: {exc}", file=sys.stderr)

        report_path = out / "report.json"
        if report_path.is_file():
            report = json.loads(report_path.read_text(encoding="utf-8"))
            report["total_seconds"] = int(time.monotonic() - started)
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

        check_script = Path(__file__).with_name("island_check.py")
        chk = subprocess.run([sys.executable, str(check_script), str(out)], check=False)
        return chk.returncode
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, tarfile.TarError) as exc:
        print(f"island ({host}): {exc}", file=sys.stderr)
        return 76
    finally:
        if run_started and not run_finished:
            # The queue kills a cancelled job before it can stop its machine-wide trace.
            remote_ps = rf"{slot}\{ISLAND_REMOTE}"
            stop = (f"& powershell -NoProfile -ExecutionPolicy Bypass -File "
                    f"{ps_quote(remote_ps)} -Action stop-trace "
                    f"-StateDir {ps_quote(slot)} -RunDir {ps_quote(run_dir)}\nexit $LASTEXITCODE")
            try:
                run_ps(host, stop, check=True, capture=False, timeout=90)
            except (OSError, subprocess.SubprocessError):
                print(f"island ({host}): the ETW session of {run_dir} may still be running", file=sys.stderr)
        if slot_lock is not None:
            slot_lock.release()
        try:
            if run_finished:
                if not archived:
                    print(f"island ({host}): preserving remote output at {run_dir}\\output", file=sys.stderr)
                # Remove only known scratch data. Preserve any other files left in the run.
                storage_ps(host, f"""
$run = {ps_quote(run_dir)}
Assert-RunnerPath $run {ps_quote(win_root)}
foreach ($sub in 'frames', 'home', 'data') {{
    $p = Join-Path $run $sub
    if (Test-Path -LiteralPath $p) {{
        Get-RunnerFiles ([IO.DirectoryInfo]::new($p)) | Out-Null
        Remove-Item -LiteralPath $p -Recurse -Force
    }}
}}
if ({int(archived)}) {{
    [IO.File]::Delete((Join-Path $run 'route.txt'))
    [IO.Directory]::Delete($run, $false)
}}
""", timeout=30)
        except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
            print(f"island ({host}): cleanup failed for {run_dir}: {exc}", file=sys.stderr)
        finally:
            lock.release()


def cmd_clean(args: argparse.Namespace) -> int:
    root = Path(args.root).resolve()
    worktree = validate_worktree(args.worktree)
    host = args.host
    win_root = args.win_root.rstrip("\\")
    worktree_state = rf"{win_root}\e2e\{worktree}"
    perf_state = rf"{win_root}\perf-stand\{perf_checkout_name(root)}"
    lock_path = rf"{worktree_state}.lock"

    lock = RemoteWinLock(host, lock_path)
    lock_rc = lock.acquire()
    if lock_rc != 0:
        if lock_rc == 75:
            print(f"Ryzen ({host}): worktree {worktree} is busy", file=sys.stderr)
        return lock_rc

    try:
        clean_script = f"""
$ErrorActionPreference = 'Stop'
foreach ($p in @({ps_quote(worktree_state)}, {ps_quote(perf_state)})) {{
    if (Test-Path -LiteralPath $p) {{
        Remove-Item -LiteralPath $p -Recurse -Force
    }}
}}
"""
        res = run_ps(host, clean_script)
        if res.returncode != 0:
            print(res.stderr.strip() or res.stdout.strip(), file=sys.stderr)
            return 1
    finally:
        lock.release()

    # Best-effort removal of now-released lock file.
    rm_lock = f"Remove-Item -LiteralPath {ps_quote(lock_path)} -Force -ErrorAction SilentlyContinue"
    try:
        run_ps(host, rm_lock, timeout=15)
    except (OSError, subprocess.SubprocessError):
        print(f"Ryzen ({host}): warning: could not remove lock file {lock_path}", file=sys.stderr)
    print(f"Ryzen ({host}): removed {worktree_state} and {perf_state}")
    return 0


def cmd_du(args: argparse.Namespace) -> int:
    host = args.host
    win_root = args.win_root.rstrip("\\")
    drive = win_root[0].upper()
    du_script = f"""
$ProgressPreference = 'SilentlyContinue'
$drv = Get-PSDrive -Name {ps_quote(drive)} -ErrorAction SilentlyContinue
$freeGiB = if ($drv) {{ [math]::Round($drv.Free / 1GB, 1) }} else {{ '?' }}
$system = [IO.DriveInfo]::new($env:SystemDrive)
Write-Output "System $($system.Name) free $([math]::Round($system.AvailableFreeSpace / 1GB, 2))GiB (minimum 4GiB)"
$e2eRoot = {ps_quote(win_root + r'\e2e')}
$items = @()
if (Test-Path -LiteralPath $e2eRoot) {{
    foreach ($d in (Get-ChildItem -LiteralPath $e2eRoot -Directory -ErrorAction SilentlyContinue | Sort-Object Name)) {{
        $bytes = (Get-ChildItem -LiteralPath $d.FullName -Recurse -File -ErrorAction SilentlyContinue | Measure-Object -Property Length -Sum).Sum
        if ($null -eq $bytes) {{ $bytes = 0 }}
        $mib = [math]::Round($bytes / 1MB, 1)
        $items += "$($d.Name)=$($mib)MiB"
    }}
}}
$summary = if ($items.Count -gt 0) {{ $items -join ', ' }} else {{ 'none' }}
$root = {ps_quote(win_root)}
foreach ($name in 'island-pool\\slot-1', 'island-pool\\slot-2', 'island-pool\\sccache', 'base-cache', 'scratch') {{
    $dir = Join-Path $root $name
    if (Test-Path -LiteralPath $dir) {{
        $size = (Get-ChildItem -LiteralPath $dir -File -Recurse -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum
        Write-Output "$name=$([math]::Round($size / 1MB, 1))MiB"
    }}
}}
Write-Output "Ryzen ({host}): disk {drive}: free ${{freeGiB}}GiB; e2e worktrees: $summary"
"""
    res = run_ps(host, du_script)
    if res.returncode != 0:
        print(res.stderr.strip() or res.stdout.strip(), file=sys.stderr)
        return 1
    print(res.stdout.strip())
    return 0


def cmd_resolve(args: argparse.Namespace) -> int:
    try:
        platform, host = resolve_host(args.requested, args.win_host, args.linux_host)
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 76
    print(f"{platform} {host}")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_res = sub.add_parser("resolve-host")
    p_res.add_argument("--requested", default=os.environ.get("RYZEN_HOST", ""))
    p_res.add_argument("--win-host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_res.set_defaults(func=cmd_resolve)

    p_isl = sub.add_parser("island")
    p_isl.add_argument("root")
    p_isl.add_argument("worktree")
    p_isl.add_argument("out")
    p_isl.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_isl.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    p_isl.set_defaults(func=cmd_island)

    build = sub.add_parser("build", help="Build one engine executable or run a check-* target in a shared slot")
    build.add_argument("root")
    build.add_argument("worktree")
    build.add_argument("target", type=validate_worktree)
    build.add_argument("--benchmark", action="store_true", help="Enable frame and cadence profiling")
    build.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    build.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    build.set_defaults(func=cmd_island)

    p_clean = sub.add_parser("clean")
    p_clean.add_argument("root")
    p_clean.add_argument("worktree")
    p_clean.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_clean.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    p_clean.set_defaults(func=cmd_clean)

    p_vanilla = sub.add_parser("vanilla-line",
                               help="run e2e vanilla_line locally on Windows through gq")
    p_vanilla.add_argument("root", nargs="?", default=str(Path(__file__).resolve().parents[1]))
    p_vanilla.add_argument("--local", action="store_true",
                           help="accepted for compatibility; vanilla-line is local Windows only")
    p_vanilla.add_argument("--out", help="local artifact directory (must be empty or absent)")
    p_vanilla.add_argument("--worktree", help="owner/worktree name for the queue")
    p_vanilla.add_argument("--game-dir", help="Gothic II installation directory")
    start = p_vanilla.add_mutually_exclusive_group()
    start.add_argument("--new-game", action="store_true",
                       help="explicit SAVE= mode: no save fixture, game starts with -nomenu -nointro")
    start.add_argument("--save-file", help="save fixture to load (otherwise SAVE env or common-dir slot 1)")
    p_vanilla.add_argument("--base", help="prepared base directory (otherwise current pointer for the installation)")
    p_vanilla.add_argument("--engine", help="Gothic2Notr.exe")
    p_vanilla.add_argument("--converter", help="content-convert.exe")
    p_vanilla.add_argument("--server-exe", help="gothic-ai.exe from the server virtual environment")
    p_vanilla.add_argument("--storygraph-tool", help="storygraph.exe")
    p_vanilla.add_argument("--timeout", type=float, default=None,
                           help="scenario timeout seconds (default TIMEOUT or 420)")
    p_vanilla.add_argument("--wait-max", type=float, default=None,
                           help="queue wait limit seconds (default 600)")
    p_vanilla.set_defaults(func=cmd_vanilla_line)

    p_du = sub.add_parser("du")
    p_du.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_du.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    p_du.set_defaults(func=cmd_du)

    parsed = parser.parse_args(argv)
    if parsed.cmd != "vanilla-line":
        try:
            if parsed.cmd == "resolve-host":
                parsed.linux_host = "ryzen"
                if parsed.requested != parsed.win_host or parsed.win_host == WIN_HOST_DEFAULT:
                    import gq
                    routes = gq.routes()
                    if parsed.win_host == WIN_HOST_DEFAULT:
                        parsed.win_host = routes["ryzen-win"]["ssh"][0] if "ryzen-win" in routes else ""
                    if not parsed.win_host and (parsed.requested == WIN_HOST_DEFAULT or "ryzen" not in routes):
                        raise ValueError("No matching desktop route")
                    if "ryzen" in routes:
                        parsed.linux_host = routes["ryzen"]["ssh"][0]
                    if not parsed.requested or parsed.requested == "ryzen":
                        parsed.requested = parsed.linux_host if "ryzen" in routes else parsed.win_host
                    elif parsed.requested == WIN_HOST_DEFAULT:
                        parsed.requested = parsed.win_host
            elif parsed.host == WIN_HOST_DEFAULT:
                import gq
                parsed.host = gq.routes()["ryzen-win"]["ssh"][0]
            elif parsed.cmd in ("island", "build"):
                import gq
                # The queue picks the machine from the route. The files must be on the same one.
                if parsed.host not in gq.routes()["ryzen-win"]["ssh"]:
                    raise ValueError(f"{parsed.host} is not a ryzen-win alias")
        except (ValueError, KeyError, OSError) as exc:
            parser.error(f"Check queue routes in gq.json ({exc})")
    if parsed.cmd in ("island", "build"):
        # Leave through the cleanup and take the queued job along.
        signals = [getattr(signal, name) for name in ("SIGTERM", "SIGHUP") if hasattr(signal, name)]

        def leave(*_):
            for signum in signals:
                signal.signal(signum, signal.SIG_IGN)
            sys.exit(76)

        for signum in signals:
            signal.signal(signum, leave)
    return parsed.func(parsed)


if __name__ == "__main__":
    raise SystemExit(main())
