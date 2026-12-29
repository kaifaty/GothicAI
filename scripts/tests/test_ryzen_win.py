"""Unit tests for scripts/ryzen_win.py host resolution, manifest sync filters, and fallback wiring."""

from __future__ import annotations

import base64
import importlib.util
import os
import shutil
import subprocess
from pathlib import Path
from unittest import mock

import pytest

SPEC = importlib.util.spec_from_file_location("ryzen_win", Path(__file__).resolve().parents[1] / "ryzen_win.py")
ryzen_win = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(ryzen_win)


def test_resolve_host_prefers_linux_ryzen_when_reachable():
    with mock.patch.object(ryzen_win, "ssh_reachable", side_effect=[True]) as probe:
        assert ryzen_win.resolve_host("") == ("linux", "ryzen")
        probe.assert_called_once_with("ryzen", is_windows=False)


def test_resolve_host_falls_back_to_ryzen_win_when_linux_unreachable():
    with mock.patch.object(ryzen_win, "ssh_reachable", side_effect=[False, True]) as probe:
        assert ryzen_win.resolve_host("", "desk-win", "desk-linux") == ("windows", "desk-win")
        assert probe.call_args_list == [
            mock.call("desk-linux", is_windows=False),
            mock.call("desk-win", is_windows=True),
        ]


def test_resolve_host_explicit_windows_and_non_ryzen_hosts():
    with mock.patch.object(ryzen_win, "ssh_reachable", return_value=True):
        assert ryzen_win.resolve_host("ryzen-win") == ("windows", "ryzen-win")
    with mock.patch.object(ryzen_win, "ssh_reachable", return_value=False):
        assert ryzen_win.resolve_host("dev-ubuntu") == ("linux", "dev-ubuntu")
        with pytest.raises(RuntimeError, match="unreachable"):
            ryzen_win.resolve_host("ryzen-win")
        with pytest.raises(RuntimeError, match="Neither ryzen nor ryzen-win"):
            ryzen_win.resolve_host("ryzen")


def test_collect_local_manifest_excludes_build_and_private_dirs(tmp_path):
    (tmp_path / "Jivat/island/program").mkdir(parents=True)
    (tmp_path / "Jivat/island/program/main.cpp").write_text("int main(){}\n")
    (tmp_path / "scripts").mkdir()
    (tmp_path / "scripts/island.sh").write_text("#!/bin/sh\n")
    # Excluded directories and files
    for rel in (
        ".git/HEAD",
        "Jivat/build/a.obj",
        "Jivat/build-win/a.obj",
        "server/.venv/bin/python",
        "game/Gothic.ini",
        "data/foo.bin",
        ".bench/clip.mp4",
        ".bench-out/heavy.glb",
        ".claude/worktrees/w1/a.txt",
        "site/_build/index.html",
        ".DS_Store",
    ):
        p = tmp_path / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text("x")

    manifest = ryzen_win.collect_local_manifest(tmp_path)
    assert sorted(manifest.keys()) == [
        "Jivat/island/program/main.cpp",
        "scripts/island.sh",
    ]


def test_validate_worktree_and_perf_checkout_name(tmp_path):
    assert ryzen_win.validate_worktree("feat-win_1.0") == "feat-win_1.0"
    for bad in ("", "../evil", "a/b", "with space", "-leading"):
        with pytest.raises(ValueError):
            ryzen_win.validate_worktree(bad)

    wt = tmp_path / "worktrees" / "my-wt" / "repo"
    wt.mkdir(parents=True)
    checkout = ryzen_win.perf_checkout_name(wt)
    assert checkout.startswith("my-wt-") and len(checkout) == len("my-wt-") + 12


def test_ps_quoting_and_utf16le_encoding():
    assert ryzen_win.ps_quote("it's ok") == "'it''s ok'"
    encoded = ryzen_win.encode_ps("Write-Output 'hi'")
    import base64
    assert base64.b64decode(encoded).decode("utf-16le") == "Write-Output 'hi'"
    # A long script travels on stdin and must end by length, not at the end of the stream.
    with mock.patch.object(ryzen_win.subprocess, "run") as run:
        ryzen_win.run_ps("ryzen-win", "#" * 10000)
    command, payload = run.call_args.args[0], run.call_args.kwargs["input"]
    assert len(" ".join(command)) < 8191
    reader = base64.b64decode(command[-1]).decode("utf-16le")
    assert f"$got -lt {len(payload)}" in reader and "PeekNamedPipe" in reader and "ReadToEnd" not in reader


@pytest.mark.skipif(os.name == "nt" or shutil.which("bash") is None,
                    reason="ryzen.sh needs Bash and a POSIX executable ssh fixture on PATH")
def test_shell_fallback_on_unreachable_linux_ryzen(tmp_path):
    """When Linux ryzen fails SSH, ryzen.sh du/clean fall back to ryzen-win."""

    repo_root = Path(__file__).resolve().parents[2]
    fake_bin = tmp_path / "bin"
    fake_bin.mkdir()
    log_file = tmp_path / "ssh.log"
    fake_ssh = fake_bin / "ssh"
    fake_ssh.write_text(
        "#!/bin/sh\n"
        f'echo "$@" >> "{log_file}"\n'
        'for arg in "$@"; do\n'
        '  if [ "$arg" = "ryzen-win" ]; then\n'
        '    # Probe or PowerShell call\n'
        '    for a in "$@"; do\n'
        '      if [ "$a" = "exit 0" ]; then exit 0; fi\n'
        '    done\n'
        '    echo "Ryzen (ryzen-win): disk D: free 500GiB; e2e worktrees: none"\n'
        '    exit 0\n'
        '  fi\n'
        'done\n'
        "exit 255\n"
    )
    fake_ssh.chmod(0o755)
    cfg = tmp_path / ".config/gothic-ai/gq.json"
    cfg.parent.mkdir(parents=True)
    cfg.write_text('{"hosts":{"ryzen":{"machine":"pc","ssh":["ryzen"]},'
                   '"ryzen-win":{"machine":"pc","ssh":["ryzen-win"]}}}')
    env = dict(os.environ, HOME=str(tmp_path), PATH=f"{fake_bin}:{os.environ['PATH']}")
    env.pop("RYZEN_HOST", None)

    res_du = subprocess.run(
        ["bash", str(repo_root / "scripts/ryzen.sh"), "du"],
        env=env, capture_output=True, text=True, check=False,
    )
    assert res_du.returncode == 0, res_du.stdout + res_du.stderr
    assert "falling back to ryzen-win" in res_du.stderr
    assert "Ryzen (ryzen-win):" in res_du.stdout


def test_island_remote_ps1_is_ascii_for_powershell_51():
    root = Path(__file__).resolve().parents[2]
    for path in ("scripts/windows/island-remote.ps1", "scripts/windows/ryzen-storage.ps1"):
        assert (root / path).read_bytes().isascii(), f"{path} must stay ASCII for PowerShell 5.1"


def run_storage_script(tmp_path, body):
    script = r"""
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
. $env:STORAGE
function Assert-RunnerSpace([string]$Path) {}
$root = $env:TEST_RUNNER
""" + body
    result = subprocess.run(["pwsh", "-NoProfile", "-NonInteractive", "-Command", script],
                            env=dict(os.environ, STORAGE=str(ryzen_win.STORAGE), TEST_RUNNER=str(tmp_path)),
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_runner_base_delegates_installation_selection_to_converter(tmp_path):
    part = tmp_path / "base-cache" / ("a" * 64)
    part.mkdir(parents=True)
    (part / "base.json").write_text("{}")
    (tmp_path / "content-convert.ps1").write_text(r"""
if ($args.Count -ne 2 -or $args[0] -ne 'resolve' -or $args[1] -ne 'Gothic II') { throw 'Wrong invocation' }
if ($env:JIVAT_BASE -or $env:JIVAT_BASE_FINGERPRINT -or
    $env:JIVAT_BASE_STORE -or $env:JIVAT_VIDEOS_FINGERPRINT) { throw 'Leaked player settings' }
Join-Path $env:JIVAT_BASE_CACHE ('a' * 64)
exit 0
""")
    run_storage_script(tmp_path, r"""
# Run the converter stub on both Unix and Windows.
function Join-Path($Path, $ChildPath) {
    if ($ChildPath -eq 'content-convert.exe') { $ChildPath = 'content-convert.ps1' }
    [IO.Path]::Combine($Path, $ChildPath)
}
foreach ($key in 'JIVAT_BASE','JIVAT_BASE_FINGERPRINT','JIVAT_VIDEOS_FINGERPRINT','JIVAT_BASE_STORE') {
    Set-Item "Env:$key" 'player'
}
$selected = Resolve-RunnerBase $root (Join-Path $root 'Gothic2Notr.exe') 'Gothic II'
if ($selected -ne (Join-Path (Join-Path $root 'base-cache') ('a' * 64))) { throw 'Ignored runner cache' }
""")


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_scratch_cleanup_requires_closed_lease_and_idle_tree(tmp_path):
    run_storage_script(tmp_path, r"""
$env:TEMP = 'original'
$active = Open-RunnerTemp $root
$live = $env:TEMP
if ($env:TMP -ne $live -or $env:TMPDIR -ne $live -or (Split-Path $live) -ne (Join-Path $root 'scratch')) {
    throw 'Wrong temporary path'
}
$paths = @{}
foreach ($key in 'expired','busy','keep','changed','unmanaged','recent') {
    $job = Open-RunnerTemp $root
    $paths[$key] = $env:TEMP
    [IO.File]::WriteAllText("$env:TEMP/data", 'payload')
    Close-RunnerTemp $job
    if ($env:TEMP -ne $live) { throw 'Nested job changed the outer TEMP' }
}
[IO.File]::WriteAllText("$($paths.keep)/.keep", '')
[IO.File]::WriteAllText("$($paths.unmanaged)/.runner-temp", 'unknown')
$old = [datetime]::UtcNow.AddDays(-3)
foreach ($key in $paths.Keys) {
    if ($key -eq 'recent') { continue }
    foreach ($file in [IO.Directory]::GetFiles($paths[$key])) {
        [IO.File]::SetLastWriteTimeUtc($file, $old)
    }
    [IO.Directory]::SetLastWriteTimeUtc($paths[$key], $old)
}
[IO.Directory]::SetLastWriteTimeUtc($live, $old)
[IO.File]::SetLastWriteTimeUtc("$($paths.changed)/data", [datetime]::UtcNow)
$busy = [IO.File]::Open("$($paths.busy)/data", 'Open', 'Read', 'None')
try {
    Remove-ExpiredRunnerTemp $root -WhatIf
    if (!(Test-Path -LiteralPath $paths.expired)) { throw 'Preview removed data' }
    $next = Open-RunnerTemp $root
    Close-RunnerTemp $next
    foreach ($key in $paths.Keys) {
        if ((Test-Path -LiteralPath "$($paths[$key])/data") -ne ($key -ne 'expired')) { throw $key }
    }
    if (!(Test-Path -LiteralPath $live)) { throw 'Removed active job' }
} finally {
    $busy.Dispose()
    Close-RunnerTemp $active
}
if ($env:TEMP -ne 'original') { throw 'Failed to restore TEMP' }
""")


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_windows_slot_order_and_busy_fallback(tmp_path):
    run_storage_script(tmp_path, r"""
$source = Join-Path $root 'engine'
$normal = @(Get-RunnerOptions RelWithDebInfo)
$profile = @(Get-RunnerOptions RelWithDebInfo -Benchmark)
foreach ($index in 1, 2) {
    $options = if ($index -eq 1) { $normal } else { $profile }
    $lease = Open-RunnerSlot $root $source $options
    try {
        if ((Split-Path -Leaf $lease.Slot) -ne "slot-$index") { throw 'Recycled a populated slot' }
        Get-RunnerBuildDirectory $lease.Slot $source $options | Out-Null
    } finally { Close-RunnerSlot $lease }
}
$warm = Open-RunnerSlot $root $source $profile
try {
    if ((Split-Path -Leaf $warm.Slot) -ne 'slot-2') { throw 'Ignored compatible slot' }
    $fallback = Open-RunnerSlot $root $source $profile
    try {
        if ((Split-Path -Leaf $fallback.Slot) -ne 'slot-1') { throw 'Reused busy slot' }
    } finally { Close-RunnerSlot $fallback }
} finally { Close-RunnerSlot $warm }
# A directory without a marker is not ours: use the other slot, whatever its configuration.
$pool = Join-Path $root 'island-pool'
Remove-Item -Recurse -Force -LiteralPath "$pool/slot-1"
[void][IO.Directory]::CreateDirectory("$pool/slot-1/sccache")
$managed = Open-RunnerSlot $root $source $normal
try {
    if ((Split-Path -Leaf $managed.Slot) -ne 'slot-2') { throw 'Preferred an unmanaged slot' }
} finally { Close-RunnerSlot $managed }
[IO.File]::WriteAllText("$pool/slot-2/.island-slot", 'unknown')
$refused = $null
try { Close-RunnerSlot (Open-RunnerSlot $root $source $normal) } catch { $refused = "$_" }
if ($refused -notlike '*unmanaged slot*') { throw "Took an unmanaged slot: $refused" }
if (Test-Path -LiteralPath "$pool/slot-1/.island-slot") { throw 'Claimed an unmanaged slot' }
""")


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_ninja_dependency_check_and_old_tree_rebuild(tmp_path):
    run_storage_script(tmp_path, r"""
$slot = Join-Path (Join-Path $root 'island-pool') 'slot-1'
Initialize-RunnerSlot $slot
$source = Join-Path $root 'engine'
$options = @(Get-RunnerOptions RelWithDebInfo)
$build = Join-Path $slot 'build'
[void][IO.Directory]::CreateDirectory($build)
# Trees built before headers were recorded have the unversioned key or no stamp.
foreach ($stamp in $null, ((@([IO.Path]::GetFullPath($source)) + $options) -join '|')) {
    [IO.File]::WriteAllText("$build/stale.obj", '')
    if ($stamp) { [IO.File]::WriteAllText("$build/.runner-config", $stamp) }
    Get-RunnerBuildDirectory $slot $source $options | Out-Null
    if (Test-Path -LiteralPath "$build/stale.obj") { throw 'Reused a tree without headers' }
}
[IO.File]::WriteAllText("$build/good.obj", '')
Get-RunnerBuildDirectory $slot $source $options | Out-Null
if (!(Test-Path -LiteralPath "$build/good.obj")) { throw 'Recycled a current tree' }

function ninja.exe { $args[-1] }  # the batch of objects stands for their commands
function Test-CompilerIncludes([string]$Command) { $Command -eq 'local.cpp.obj' }
function cmd.exe { $script:listing }
function Test-Deps([string[]]$Lines, [string]$Expected) {
    $script:listing = $Lines
    [IO.File]::WriteAllText("$build/.runner-config", 'current')
    $message = ''
    try { Assert-RunnerDeps $build } catch { $message = "$_" }
    if ($Expected) {
        if (!$message.Contains($Expected)) { throw "Expected '$Expected', got '$message'" }
    } elseif ($message) { throw $message }
    # A rejected tree loses its stamp and is recycled by the next build.
    if ([IO.File]::Exists("$build/.runner-config") -eq [bool]$Expected) { throw "Wrong stamp: $Expected" }
}
$good = 'npc.cpp.obj: #deps 7, deps mtime 5 (VALID)'
Test-Deps @() ''
Test-Deps @($good, 'system.cpp.obj: #deps 0, deps mtime 5 (VALID)', 'local.cpp.obj: #deps 0, deps mtime 5 (STALE)') ''
Test-Deps @($good, 'local.cpp.obj: #deps 0, deps mtime 5 (VALID)') 'no headers recorded: local.cpp.obj'
$many = @(1..45 | ForEach-Object { "system$_.cpp.obj: #deps 0, deps mtime 5 (VALID)" })
Test-Deps ($many + 'local.cpp.obj: #deps 0, deps mtime 5 (VALID)') 'no headers recorded: local.cpp.obj'
Test-Deps @($good, '    ../../slot-2/source/npc.h') 'header from the other slot'
# cmd leaves a space after the marker in a piped block.
Test-Deps @('#failed ') 'ninja -t deps failed'
""")


def test_sync_source_stamps_uploaded_files_with_current_time(tmp_path):
    """Changed files with old mtimes must be stamped with sync time so Ninja rebuilds them."""
    import hashlib
    import io
    import tarfile
    import time

    src = tmp_path / "src.cpp"
    src.write_text("int v = 2;\n")
    old_mtime = 1577836800  # 2020-01-01
    os.utime(src, (old_mtime, old_mtime))

    captured_payloads: list[bytes] = []

    def fake_run_ps(host, script, **kwargs):
        if ".sync-manifest.json" in script:
            return subprocess.CompletedProcess([], 0, stdout='{"src.cpp":"oldhash"}\n', stderr="")
        return subprocess.CompletedProcess([], 0, stdout="", stderr="")

    def fake_subproc_run(cmd, **kwargs):
        captured_payloads.append(kwargs["input"])
        return subprocess.CompletedProcess(cmd, 0, stdout=b"", stderr=b"")

    before = int(time.time())
    with (
        mock.patch.object(ryzen_win, "run_ps", side_effect=fake_run_ps),
        mock.patch.object(ryzen_win.subprocess, "run", side_effect=fake_subproc_run),
    ):
        uploaded, deleted = ryzen_win.sync_source("ryzen-win", tmp_path, r"D:\gothic-ai\e2e\wt\island")
    assert (uploaded, deleted) == (1, 0)
    assert len(captured_payloads) == 1
    with tarfile.open(fileobj=io.BytesIO(captured_payloads[0]), mode="r:gz") as tf:
        member = tf.getmember("source/src.cpp")
        assert member.mtime >= before, f"expected stamped mtime >= {before}, got {member.mtime}"

    # Slot reuse compares real files, including leftovers from interrupted branch switches.
    slot = r"D:\gothic-ai\island-pool\slot-1"
    old = tmp_path / "scripts/windows/island-remote.ps1"
    old.parent.mkdir(parents=True)
    old.write_text("stale")
    with (
        mock.patch.object(ryzen_win, "run_ps", side_effect=fake_run_ps),
        mock.patch.object(ryzen_win.subprocess, "run", side_effect=fake_subproc_run),
    ):
        ryzen_win.sync_source("ryzen-win", tmp_path, slot, slot_files={})
    files = {}
    with tarfile.open(fileobj=io.BytesIO(captured_payloads[-1]), mode="r:gz") as tf:
        for member in tf:
            body = tf.extractfile(member).read()
            files[member.name.removeprefix("source/")] = hashlib.sha256(body).hexdigest()
    assert old.read_text() == "stale"
    assert files["scripts/windows/island-remote.ps1"] == hashlib.sha256(
        ryzen_win.STORAGE.with_name("island-remote.ps1").read_bytes()).hexdigest()
    with mock.patch.object(ryzen_win, "run_ps", side_effect=fake_run_ps) as remote:
        assert ryzen_win.sync_source("ryzen-win", tmp_path, slot, slot_files=files) == (0, 0)
        remote.assert_not_called()
        files["obsolete.cpp"] = "oldhash"
        assert ryzen_win.sync_source("ryzen-win", tmp_path, slot, slot_files=files) == (0, 1)
        assert "obsolete.cpp" in remote.call_args.args[1]


def test_cmd_island_preserves_remote_output_on_download_failure(tmp_path, capsys, monkeypatch):
    """If download_dir fails, cleanup removes only frames/home/data and preserves output."""
    import argparse

    monkeypatch.delenv("GQ_HOME", raising=False)  # Set when the tests run in a queue job.
    out = tmp_path / "out"
    cleanup_scripts: list[str] = []
    held = set()

    class FakeLock:
        def __init__(self, host, path):
            self.path = path

        def acquire(self):
            if self.path in held:
                return 75
            held.add(self.path)
            return 0

        def release(self):
            held.discard(self.path)
            return 0

        def check(self):
            if self.path not in held:
                raise RuntimeError("lost lock")

    def fake_run_ps(host, script, **kwargs):
        if "Get-RunnerSlotOrder '" in script:
            return subprocess.CompletedProcess([], 0, stdout="2\n1\n", stderr="")
        if "Initialize-IslandSlot '" in script:
            return subprocess.CompletedProcess([], 0, stdout='{"old.cpp":"old"}', stderr="")
        assert "-Action run " not in script and "-Action build " not in script
        if "-Action stop-trace " in script:
            stopped.append(script)
        if "Remove-Item" in script:
            cleanup_scripts.append(script)
        return subprocess.CompletedProcess([], 0, stdout="", stderr="")

    queued = []
    stopped = []
    queue_codes = {}

    def fake_gq(cmd, *, env, check):
        assert Path(cmd[1]).name == "gq" and cmd[2:5] == ["run", "--class", "quick"]
        assert env["GQ_OWNER"] == "wt" and cmd[cmd.index("--wait-max") + 1] == "5"
        name = cmd[cmd.index("--name") + 1]
        script = base64.b64decode(cmd[-1]).decode("utf-16le")
        target = name.removeprefix("build-") if name.startswith("build-") else None
        assert f"-Action {'build' if target else name.removeprefix('island-')} " in script
        assert cmd[cmd.index("--max") + 1] == ("2h" if target else "30m")
        assert (f"-Target '{target}' -Benchmark" in script) == bool(target)
        assert (r"\e2e\wt\runtime\run-" in script) == bool(target)
        assert r"D:\gothic-ai\e2e\wt.active" in script
        assert r"D:\gothic-ai\island-pool\slot-2.active" in script
        assert ("--display" in cmd) == (name == "island-run")
        queued.append(name)
        code = queue_codes.get(name, 0)
        if code == "lost":
            held.discard(r"D:\gothic-ai\island-pool\slot-2.lock")
            code = 0
        return subprocess.CompletedProcess(cmd, code)

    args = argparse.Namespace(
        root=str(tmp_path), worktree="wt", out=str(out),
        host="ryzen-win", win_root=r"D:\gothic-ai",
    )
    with (
        mock.patch.object(ryzen_win, "RemoteWinLock", FakeLock),
        mock.patch.object(ryzen_win, "sync_source", return_value=(1, 0)) as sync,
        mock.patch.object(ryzen_win, "run_ps", side_effect=fake_run_ps),
        mock.patch.object(ryzen_win, "download_dir", side_effect=RuntimeError("network drop")),
        mock.patch.object(ryzen_win.subprocess, "run", side_effect=fake_gq),
        mock.patch.dict(os.environ, RYZEN_LOCK_WAIT="5"),
        mock.patch.dict("sys.modules", gq=mock.Mock(routes=lambda: {"ryzen-win": {"ssh": ["test-win"]}})),
        mock.patch.object(ryzen_win.signal, "signal") as handler,
    ):
        first = r"D:\gothic-ai\island-pool\slot-1"
        second = r"D:\gothic-ai\island-pool\slot-2"
        held.update((first + ".lock", second + ".lock"))
        assert ryzen_win.cmd_island(args) == 75
        sync.assert_not_called()
        held.clear()
        build = ["build", str(tmp_path), "wt", "Gothic2Notr", "--benchmark", "--host"]
        with pytest.raises(SystemExit):
            ryzen_win.main([*build, "other-win"])
        with mock.patch.dict(os.environ, GQ_HOME="job"):
            assert ryzen_win.main([*build, "test-win"]) == 76
        assert ryzen_win.signal.SIGTERM in [call.args[0] for call in handler.call_args_list]
        assert not queued
        sync.assert_not_called()
        for target in ("Gothic2Notr", "check-navmesh"):
            build[3] = target
            for code, expected in ((0, 0), (1, 1), (75, 75), (76, 76), (2, 76), (124, 76), (143, 76), ("lost", 76)):
                queue_codes[f"build-{target}"] = code
                queued.clear()
                assert ryzen_win.main([*build, "test-win"]) == expected
                assert queued == [f"build-{target}"]
                assert not held
        assert all(call.args[2] == second for call in sync.call_args_list)
        held.add(first + ".lock")
        for phase, code, expected in (("build", 75, 75), ("build", 76, 76), ("build", 1, 1), ("build", 143, 76),
                                      ("build", "lost", 76), ("run", 75, 75), ("run", 124, 76), ("run", "lost", 76)):
            queue_codes.update({"island-build": 0, "island-run": 0, f"island-{phase}": code})
            queued.clear()
            stopped.clear()
            assert ryzen_win.cmd_island(args) == expected
            assert queued == ["island-build", "island-run"][:1 if phase == "build" else 2]
            assert len(stopped) == (phase == "run" and code != 75)
            assert held == {first + ".lock"}
        queue_codes.clear()
        sync.reset_mock()
        rc = ryzen_win.cmd_island(args)
        sync.assert_called_once_with("ryzen-win", tmp_path.resolve(), second, slot_files={"old.cpp": "old"})
        assert held == {first + ".lock"}
    assert rc == 76
    err = capsys.readouterr().err
    assert "preserving remote output" in err
    assert cleanup_scripts and "'frames', 'home', 'data'" in cleanup_scripts[-1]
    assert "Remove-Item -LiteralPath 'D:\\gothic-ai\\e2e\\wt\\island\\run-" not in cleanup_scripts[-1]


def test_archive_requires_verified_copy_and_preserves_local_results(tmp_path, monkeypatch):
    root = tmp_path / "share"
    root.mkdir()
    monkeypatch.setenv("GOTHIC_NAS_ROOT", str(root))
    out = tmp_path / "output"
    out.mkdir()
    (out / "clip.mp4").write_bytes(b"frames")
    relative = Path("island/wt/run-1")
    monkeypatch.setattr(Path, "is_mount", lambda p: False)
    with pytest.raises(RuntimeError, match="not mounted"):
        ryzen_win.archive_results(out, relative)
    monkeypatch.setattr(Path, "is_mount", lambda p: p == root)
    assert ryzen_win.archive_results(out, relative) == ryzen_win.result_hashes(out)
    dest = root / "archive/ryzen-win" / relative / "clip.mp4"
    assert dest.read_bytes() == b"frames"
    sidecar = dest.with_name("._clip.mp4")
    sidecar.write_bytes(b"unexpected")
    with pytest.raises(RuntimeError, match="differs"):
        ryzen_win.archive_results(out, relative)
    sidecar.write_bytes(bytes.fromhex("00051607 00020000"))
    assert ryzen_win.archive_results(out, relative) == ryzen_win.result_hashes(out)
    dest.write_bytes(b"broken")
    with pytest.raises(RuntimeError, match="differs"):
        ryzen_win.archive_results(out, relative)
    assert (out / "clip.mp4").read_bytes() == b"frames"

    # A failed copy must never publish an incomplete result.
    with mock.patch.object(ryzen_win.shutil, "copytree", side_effect=OSError("disk full")):
        with pytest.raises(OSError, match="disk full"):
            ryzen_win.archive_results(out, Path("island/wt/run-2"))
    assert not (dest.parent.parent / "run-2").exists()
