"""Unit tests for scripts/ryzen_win.py host resolution, manifest sync filters, and fallback wiring."""

from __future__ import annotations

import importlib.util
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
        assert ryzen_win.resolve_host("ryzen") == ("windows", "ryzen-win")
        assert probe.call_args_list == [
            mock.call("ryzen", is_windows=False),
            mock.call("ryzen-win", is_windows=True),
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
    (tmp_path / "OpenGothic/island/program").mkdir(parents=True)
    (tmp_path / "OpenGothic/island/program/main.cpp").write_text("int main(){}\n")
    (tmp_path / "scripts").mkdir()
    (tmp_path / "scripts/island.sh").write_text("#!/bin/sh\n")
    # Excluded directories and files
    for rel in (
        ".git/HEAD",
        "OpenGothic/build/a.obj",
        "OpenGothic/build-win/a.obj",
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
        "OpenGothic/island/program/main.cpp",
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


def test_shell_fallback_on_unreachable_linux_ryzen(tmp_path):
    """When Linux ryzen fails SSH, ryzen.sh du/clean fall back to ryzen-win."""
    import os
    import subprocess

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
    env = dict(os.environ, PATH=f"{fake_bin}:{os.environ['PATH']}")
    env.pop("RYZEN_HOST", None)

    res_du = subprocess.run(
        ["bash", str(repo_root / "scripts/ryzen.sh"), "du"],
        env=env, capture_output=True, text=True, check=False,
    )
    assert res_du.returncode == 0, res_du.stdout + res_du.stderr
    assert "falling back to ryzen-win" in res_du.stderr
    assert "Ryzen (ryzen-win):" in res_du.stdout


def test_island_remote_ps1_is_ascii_for_powershell_51():
    ps1 = Path(__file__).resolve().parents[2] / "scripts/windows/island-remote.ps1"
    raw = ps1.read_bytes()
    assert all(b < 128 for b in raw), "scripts/windows/island-remote.ps1 must stay ASCII for PowerShell 5.1"


def test_sync_source_stamps_uploaded_files_with_current_time(tmp_path):
    """Changed files with old mtimes must be stamped with sync time so Ninja rebuilds them."""
    import io
    import os
    import subprocess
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


def test_cmd_island_preserves_remote_output_on_download_failure(tmp_path, capsys):
    """If download_dir fails, cleanup removes only frames/home/data and preserves output."""
    import argparse
    import subprocess

    out = tmp_path / "out"
    cleanup_scripts: list[str] = []

    class FakeLock:
        def __init__(self, host, path):
            pass

        def acquire(self):
            return 0

        def release(self):
            return 0

    def fake_run_ps(host, script, **kwargs):
        if "Remove-Item" in script:
            cleanup_scripts.append(script)
        return subprocess.CompletedProcess([], 0, stdout="", stderr="")

    args = argparse.Namespace(
        root=str(tmp_path), worktree="wt", out=str(out),
        host="ryzen-win", win_root=r"D:\gothic-ai",
    )
    with (
        mock.patch.object(ryzen_win, "RemoteWinLock", FakeLock),
        mock.patch.object(ryzen_win, "sync_source", return_value=(1, 0)),
        mock.patch.object(ryzen_win, "run_ps", side_effect=fake_run_ps),
        mock.patch.object(ryzen_win, "download_dir", side_effect=RuntimeError("network drop")),
    ):
        rc = ryzen_win.cmd_island(args)
    assert rc == 76
    err = capsys.readouterr().err
    assert "preserving remote output" in err
    assert cleanup_scripts and "'frames', 'home', 'data'" in cleanup_scripts[-1]
    assert "Remove-Item -LiteralPath 'D:\\gothic-ai\\e2e\\wt\\island\\run-" not in cleanup_scripts[-1]
