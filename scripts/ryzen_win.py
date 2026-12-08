#!/usr/bin/env python3
"""Run island acceptance, worktree cleanup and disk overview on Windows Ryzen (ryzen-win).

Used by scripts/island.sh and scripts/ryzen.sh when RYZEN_HOST=ryzen-win or when the Linux
host `ryzen` is unreachable and `ryzen-win` responds over SSH.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tarfile
import time
from pathlib import Path

WIN_HOST_DEFAULT = "ryzen-win"
WIN_ROOT_DEFAULT = r"D:\gothic-ai"

SYNC_EXCLUDE_DIRS = {
    ".git",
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


def ssh_base(host: str, timeout: int = 10) -> list[str]:
    return ["ssh", "-T", "-o", "BatchMode=yes", "-o", f"ConnectTimeout={timeout}", host]


def run_ps(host: str, script: str, *, check: bool = False, capture: bool = True, timeout: int | None = None) -> subprocess.CompletedProcess:
    wrapped = "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8\n" + script
    cmd = ssh_base(host) + [
        "powershell", "-NoProfile", "-NonInteractive", "-OutputFormat", "Text",
        "-EncodedCommand", encode_ps(wrapped),
    ]
    return subprocess.run(
        cmd, text=True, encoding="utf-8", errors="replace",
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


def resolve_host(requested: str | None, win_host: str = WIN_HOST_DEFAULT) -> tuple[str, str]:
    """Return (platform, host) where platform is 'linux' or 'windows'."""
    host = (requested or "ryzen").strip()
    if host == win_host:
        if ssh_reachable(win_host, is_windows=True):
            return ("windows", win_host)
        raise RuntimeError(f"Windows host {win_host} is unreachable")
    if host != "ryzen":
        return ("linux", host)
    if ssh_reachable("ryzen", is_windows=False):
        return ("linux", "ryzen")
    if ssh_reachable(win_host, is_windows=True):
        print(f"Ryzen: Linux host ryzen unreachable, using {win_host}", file=sys.stderr)
        return ("windows", win_host)
    raise RuntimeError(f"Neither ryzen nor {win_host} is reachable over SSH")


def perf_checkout_name(root: Path) -> str:
    resolved = root.resolve()
    name = resolved.parent.name if "/worktrees/" in str(resolved.parent) else resolved.name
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
        self.remote_pid: int | None = None

    def acquire(self) -> int:
        script = f"""
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$lockPath = {ps_quote(self.lock_path)}
$parent = Split-Path -Parent $lockPath
if (-not (Test-Path -LiteralPath $parent)) {{ New-Item -ItemType Directory -Force -Path $parent | Out-Null }}
try {{
    $fs = [System.IO.File]::Open($lockPath, [System.IO.FileMode]::OpenOrCreate, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
}} catch [System.IO.IOException] {{
    Write-Output 'busy'
    exit 75
}}
try {{
    $stdout = [Console]::OpenStandardOutput()
    $hello = [System.Text.Encoding]::ASCII.GetBytes("locked $PID`n")
    $stdout.Write($hello, 0, $hello.Length)
    $stdout.Flush()
    $hb = [System.Text.Encoding]::ASCII.GetBytes("hb`n")
    while ($true) {{
        Start-Sleep -Milliseconds 500
        try {{
            $stdout.Write($hb, 0, $hb.Length)
            $stdout.Flush()
        }} catch {{
            break
        }}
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
            cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace",
        )
        assert self.proc.stdout is not None
        deadline = time.monotonic() + 20.0
        line = ""
        while time.monotonic() < deadline:
            line = self.proc.stdout.readline().strip()
            if line:
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.05)
        if line == "locked" or line.startswith("locked "):
            parts = line.split()
            if len(parts) >= 2 and parts[1].isdigit():
                self.remote_pid = int(parts[1])
            return 0
        rc = self.release()
        if line == "busy" or rc == 75:
            return 75
        return 76

    def release(self) -> int:
        proc = self.proc
        remote_pid = self.remote_pid
        self.proc = None
        self.remote_pid = None
        rc = 0
        if proc is not None:
            try:
                if proc.stdout and not proc.stdout.closed:
                    proc.stdout.close()
            except OSError:
                pass
            try:
                proc.terminate()
            except OSError:
                pass
            try:
                rc = proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                rc = proc.wait()
        if remote_pid is not None:
            # Ensure the remote lock holder has already exited before the caller returns.
            stop_ps = f"Stop-Process -Id {remote_pid} -Force -ErrorAction SilentlyContinue"
            try:
                run_ps(self.host, stop_ps, timeout=15)
            except (OSError, subprocess.SubprocessError):
                return rc
        return rc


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
            if fname == ".DS_Store":
                continue
            fpath = Path(dirpath) / fname
            if fpath.is_symlink() or not fpath.is_file():
                continue
            rel_file = f"{rel_posix}/{fname}" if rel_posix else fname
            manifest[rel_file] = hashlib.sha256(fpath.read_bytes()).hexdigest()
    return manifest


def sync_source(host: str, root: Path, state_dir: str) -> tuple[int, int]:
    """Incremental SHA-256 sync from Mac to ryzen-win preserving unchanged mtimes for Ninja."""
    source_dir = state_dir + r"\source"
    manifest_path = state_dir + r"\.sync-manifest.json"
    local_manifest = collect_local_manifest(root)

    read_script = f"""
$src = {ps_quote(source_dir)}
$man = {ps_quote(manifest_path)}
if ((Test-Path -LiteralPath $src) -and (Test-Path -LiteralPath $man)) {{
    Get-Content -LiteralPath $man -Raw -Encoding UTF8
}} else {{
    Write-Output '{{}}'
}}
"""
    res = run_ps(host, read_script)
    if res.returncode != 0:
        raise RuntimeError(f"Failed to read remote sync manifest: {res.stderr.strip()}")
    try:
        remote_manifest = json.loads(res.stdout.strip() or "{}")
        if not isinstance(remote_manifest, dict):
            remote_manifest = {}
    except json.JSONDecodeError:
        remote_manifest = {}

    to_upload = sorted(k for k, h in local_manifest.items() if remote_manifest.get(k) != h)
    to_delete = sorted(k for k in remote_manifest if k not in local_manifest)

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
    if (Test-Path -LiteralPath $target) {{ Remove-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue }}
}}
"""
    prep = run_ps(host, prep_script)
    if prep.returncode != 0:
        raise RuntimeError(f"Failed to prepare remote source dir: {prep.stderr.strip()}")

    if to_upload or not remote_manifest:
        sync_mtime = int(time.time())

        def stamp_mtime(info: tarfile.TarInfo) -> tarfile.TarInfo:
            # Stamp changed files with the sync time (like rsync --no-times on Linux) so Ninja
            # rebuilds sources edited before the previous build while unchanged files keep old mtimes.
            info.mtime = sync_mtime
            return info

        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:gz", compresslevel=3) as tf:
            for rel in to_upload:
                tf.add(root / rel, arcname="source/" + rel, recursive=False, filter=stamp_mtime)
            manifest_bytes = (json.dumps(local_manifest, sort_keys=True) + "\n").encode("utf-8")
            info = tarfile.TarInfo(name=".sync-manifest.json")
            info.size = len(manifest_bytes)
            info.mtime = sync_mtime
            tf.addfile(info, io.BytesIO(manifest_bytes))
        payload = buf.getvalue()
        tar_cmd = ssh_base(host) + [f'tar -xzf - -C "{state_dir}"']
        upload = subprocess.run(tar_cmd, input=payload, capture_output=True, check=False)
        if upload.returncode != 0:
            raise RuntimeError(f"Remote tar extract failed: {upload.stderr.decode(errors='replace').strip()}")
    elif to_delete:
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:gz", compresslevel=1) as tf:
            manifest_bytes = (json.dumps(local_manifest, sort_keys=True) + "\n").encode("utf-8")
            info = tarfile.TarInfo(name=".sync-manifest.json")
            info.size = len(manifest_bytes)
            info.mtime = int(time.time())
            tf.addfile(info, io.BytesIO(manifest_bytes))
        tar_cmd = ssh_base(host) + [f'tar -xzf - -C "{state_dir}"']
        upload = subprocess.run(tar_cmd, input=buf.getvalue(), capture_output=True, check=False)
        if upload.returncode != 0:
            raise RuntimeError(f"Remote manifest write failed: {upload.stderr.decode(errors='replace').strip()}")
    return (len(to_upload), len(to_delete))


def download_dir(host: str, remote_dir: str, local_out: Path) -> None:
    tar_cmd = ssh_base(host) + [f'tar -cf - -C "{remote_dir}" .']
    res = subprocess.run(tar_cmd, capture_output=True, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"Failed to download {remote_dir}: {res.stderr.decode(errors='replace').strip()}")
    with tarfile.open(fileobj=io.BytesIO(res.stdout), mode="r:*") as tf:
        tf.extractall(local_out)


def cmd_island(args: argparse.Namespace) -> int:
    root = Path(args.root).resolve()
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if any(out.iterdir()):
        print("island: result directory must be empty", file=sys.stderr)
        return 76

    worktree = validate_worktree(args.worktree)
    host = args.host
    win_root = args.win_root.rstrip("\\")
    worktree_state = rf"{win_root}\e2e\{worktree}"
    state_dir = rf"{worktree_state}\island"
    lock_path = rf"{worktree_state}.lock"
    run_id = time.strftime("run-%Y%m%dT%H%M%S", time.gmtime()) + f"-{os.getpid()}"
    run_dir = rf"{state_dir}\{run_id}"
    started = time.monotonic()

    lock = RemoteWinLock(host, lock_path)
    lock_rc = lock.acquire()
    if lock_rc != 0:
        if lock_rc == 75:
            print(f"island: worktree {worktree} is busy on {host}", file=sys.stderr)
        else:
            print(f"island: failed to acquire lock on {host}", file=sys.stderr)
        return lock_rc

    run_started = False
    downloaded = False
    try:
        t0 = time.monotonic()
        uploaded, deleted = sync_source(host, root, state_dir)
        print(f"island ({host}): synced +{uploaded}/-{deleted} files in {time.monotonic() - t0:.1f}s", flush=True)

        remote_ps = rf"{state_dir}\source\scripts\windows\island-remote.ps1"
        t1 = time.monotonic()
        build_script = f"""
$ErrorActionPreference = 'Continue'
& powershell -NoProfile -ExecutionPolicy Bypass -File {ps_quote(remote_ps)} -Action build -StateDir {ps_quote(state_dir)} -RunDir {ps_quote(run_dir)}
exit $LASTEXITCODE
"""
        b_res = run_ps(host, build_script, capture=False)
        if b_res.returncode != 0:
            return b_res.returncode if b_res.returncode in (1, 75, 76) else 76
        print(f"island ({host}): build + contract ok in {time.monotonic() - t1:.1f}s", flush=True)

        t2 = time.monotonic()
        run_started = True
        run_script = f"""
$ErrorActionPreference = 'Continue'
& powershell -NoProfile -ExecutionPolicy Bypass -File {ps_quote(remote_ps)} -Action run -StateDir {ps_quote(state_dir)} -RunDir {ps_quote(run_dir)}
exit $LASTEXITCODE
"""
        r_res = run_ps(host, run_script, capture=False)
        if r_res.returncode not in (0, 1):
            return 75 if r_res.returncode == 75 else 76
        print(f"island ({host}): run finished (exit {r_res.returncode}) in {time.monotonic() - t2:.1f}s", flush=True)

        download_dir(host, rf"{run_dir}\output", out)
        downloaded = True

        report_path = out / "report.json"
        if report_path.is_file():
            report = json.loads(report_path.read_text(encoding="utf-8"))
            report["total_seconds"] = int(time.monotonic() - started)
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

        check_script = root / "scripts" / "island_check.py"
        chk = subprocess.run([sys.executable, str(check_script), str(out)], check=False)
        return chk.returncode
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, tarfile.TarError) as exc:
        print(f"island ({host}): {exc}", file=sys.stderr)
        return 76
    finally:
        if downloaded or not run_started:
            cleanup_script = f"""
if (Test-Path -LiteralPath {ps_quote(run_dir)}) {{
    Remove-Item -LiteralPath {ps_quote(run_dir)} -Recurse -Force -ErrorAction SilentlyContinue
}}
"""
        else:
            # Preserve run_dir\output when download fails so evidence is not lost.
            print(f"island ({host}): preserving remote output at {run_dir}\\output", file=sys.stderr)
            cleanup_script = f"""
foreach ($sub in 'frames', 'home', 'data') {{
    $p = Join-Path {ps_quote(run_dir)} $sub
    if (Test-Path -LiteralPath $p) {{
        Remove-Item -LiteralPath $p -Recurse -Force -ErrorAction SilentlyContinue
    }}
}}
"""
        try:
            run_ps(host, cleanup_script, timeout=30)
        except (OSError, subprocess.SubprocessError):
            print(f"island ({host}): warning: failed to remove remote run dir {run_dir}", file=sys.stderr)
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
        platform, host = resolve_host(args.requested, args.win_host)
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

    p_clean = sub.add_parser("clean")
    p_clean.add_argument("root")
    p_clean.add_argument("worktree")
    p_clean.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_clean.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    p_clean.set_defaults(func=cmd_clean)

    p_du = sub.add_parser("du")
    p_du.add_argument("--host", default=os.environ.get("RYZEN_WIN_HOST", WIN_HOST_DEFAULT))
    p_du.add_argument("--win-root", default=os.environ.get("RYZEN_WIN_ROOT", WIN_ROOT_DEFAULT))
    p_du.set_defaults(func=cmd_du)

    parsed = parser.parse_args(argv)
    return parsed.func(parsed)


if __name__ == "__main__":
    raise SystemExit(main())
