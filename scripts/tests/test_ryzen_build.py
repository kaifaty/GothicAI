"""Shared Ryzen build flags enable ccache only when it is available and wanted."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


HELPER = Path(__file__).resolve().parents[1] / "ryzen-build.sh"
BUILD_FLAGS = [
    "-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O2 -g1 -DNDEBUG",
    "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -g1 -DNDEBUG",
    "-DJIVAT_ENABLE_LTO=ON",
]
SOURCE = r'''
set -euo pipefail
options=$-
shell_options=$SHELLOPTS
source "$1"
[[ "$options" == "$-" && "$shell_options" == "$SHELLOPTS" ]]
"$2" -c 'import json, os, sys; print(json.dumps({
    "flags": sys.argv[1:],
    "ccache": {key: value for key, value in os.environ.items()
               if key.startswith("CCACHE_")},
}))' "${RYZEN_CMAKE_FLAGS[@]}"
'''


@pytest.mark.parametrize("has_ccache,disabled,custom_dir", [
    (True, False, False),
    (False, False, False),
    (True, True, False),
    (True, False, True),
])
def test_ccache_flags_and_environment(tmp_path, has_ccache, disabled, custom_dir):
    home = tmp_path / "home"
    home.mkdir()
    binaries = tmp_path / "bin"
    binaries.mkdir()
    (binaries / "mkdir").symlink_to(shutil.which("mkdir"))
    ccache = binaries / "ccache"
    if has_ccache:
        ccache.write_text("#!/bin/sh\nexit 0\n")
        ccache.chmod(0o755)
    environment = {"HOME": str(home), "PATH": str(binaries)}
    cache_dir = home / ".cache/gothic-ai/ccache"
    if custom_dir:
        cache_dir = tmp_path / "custom cache"
        environment["CCACHE_DIR"] = str(cache_dir)
    if disabled:
        environment["RYZEN_CCACHE"] = "0"

    result = subprocess.run(
        [shutil.which("bash"), "-c", SOURCE, "test-ryzen-build", str(HELPER),
         sys.executable],
        env=environment, capture_output=True, text=True, timeout=10,
    )
    assert result.returncode == 0, result.stderr
    assert result.stderr == ""
    output = json.loads(result.stdout)
    enabled = has_ccache and not disabled
    launcher = str(ccache) if enabled else ""
    assert output["flags"] == BUILD_FLAGS + [
        f"-DCMAKE_C_COMPILER_LAUNCHER={launcher}",
        f"-DCMAKE_CXX_COMPILER_LAUNCHER={launcher}",
    ]
    assert output["ccache"] == ({
        "CCACHE_DIR": str(cache_dir),
        "CCACHE_MAXSIZE": "20G",
        "CCACHE_BASEDIR": str(home / "gothic-ai"),
        "CCACHE_NOHASHDIR": "true",
    } if enabled else {})
    assert cache_dir.is_dir() == enabled


@pytest.mark.skipif(os.name == "nt", reason="Linux pool uses POSIX locks")
def test_pool_contention_reuse_and_runtime_isolation(tmp_path):
    import fcntl

    pool = tmp_path / "gothic-ai/.build-pool"
    pool.mkdir(parents=True)
    source = tmp_path / "engine"
    source.mkdir()
    harness = r"""
set -euo pipefail
source "$1"
cmake() {
    if [[ "$1" == -S ]]; then
        [[ "$4" == "$HOME/gothic-ai/.build-pool/slot-2/engine" ]] || return 1
        mkdir -p "$4/jivat"
        echo "$5" > "$4/jivat/game"
    else
        [[ "$2" == "$HOME/gothic-ai/.build-pool/slot-2/engine" ]] || return 1
        chmod +x "$2/jivat/game"
    fi
}
ryzen_cmake -S "$HOME/engine" -B "$HOME/$2" "$3"
ryzen_cmake --build "$HOME/$2" --target game
"""

    def build(task, option):
        return subprocess.run(["bash", "-c", harness, "test", str(HELPER), task, option],
                              env={"HOME": str(tmp_path), "PATH": os.environ["PATH"]},
                              capture_output=True, text=True, timeout=10)

    slot = pool / "slot-2/engine"
    with (pool / "slot-1.lock").open("a") as first:
        fcntl.flock(first, fcntl.LOCK_EX)
        with (pool / "slot-2.lock").open("a") as second:
            fcntl.flock(second, fcntl.LOCK_EX)
            assert build("busy", "-DA=1").returncode == 75
            assert not (tmp_path / "busy").exists()
        result = build("one", "-DA=1")
        assert result.returncode == 0, result.stderr
        (slot / "object.o").touch()
        assert build("two", "-DA=1").returncode == 0
        assert (slot / "object.o").exists()
        assert build("two", "-DA=2").returncode == 0
        assert not (slot / "object.o").exists()
        assert (tmp_path / "one/jivat/game").read_text() == "-DA=1\n"
        assert (tmp_path / "two/jivat/game").read_text() == "-DA=2\n"
        (slot / ".keep").touch()
        assert build("other", "-DA=3").returncode == 76
        assert (slot / ".keep").exists()
    (slot / ".keep").unlink()
    (slot / "warm.o").touch()
    # Both slots are available. An empty first slot must not displace a warm second one.
    assert build("three", "-DA=2").returncode == 0
    assert (slot / "warm.o").exists()
    assert not (pool / "slot-1").exists()


@pytest.mark.skipif(os.name == "nt", reason="controller runs on the POSIX client")
def test_historical_checkout_uses_controller_from_main(tmp_path):
    scripts = tmp_path / "scripts"
    scripts.mkdir()
    checkout = tmp_path / "Jivat"
    checkout.mkdir()
    (checkout / "CMakeLists.txt").touch()
    (checkout / "main.cpp").write_text("local edits")
    for name in ("ryzen-run", "ryzen-build.sh", "island.sh"):
        shutil.copyfile(HELPER.with_name(name), scripts / name)
    for name in ("ryzen.sh", "ryzen-lock.py", "ryzen_game.py", "bench.sh", "gq", "gq.py", "gq_pool.py", "island-remote.sh", "island_check.py",
                 "perf.sh", "perf_lock.py", "perf_report.py", "perf_gpu_log.py", "base-ensure.sh"):
        (scripts / name).touch()
    (scripts / "windows").mkdir()
    shutil.copyfile(HELPER.parent / "windows/ryzen-storage.ps1", scripts / "windows/ryzen-storage.ps1")
    (scripts / "ryzen_win.py").write_text(
        "import sys, pathlib\n"
        "root = pathlib.Path(sys.argv[2])\n"
        "assert (root / 'Jivat/main.cpp').read_text() == 'local edits'\n"
        "assert pathlib.Path(__file__).parent != root / 'scripts'\n"
        "print('controller from main')\n")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("GIT_", "RYZEN_"))}
    env["RYZEN_HOST"] = env["RYZEN_WIN_HOST"] = "test-windows"

    def git(*args):
        return subprocess.check_output(["git", *args], cwd=tmp_path, env=env)

    git("init", "-q")
    git("add", "scripts")
    git("update-ref", "refs/remotes/origin/main", git("write-tree").decode().strip())
    (scripts / "ryzen_win.py").write_text("raise SystemExit(99)")
    result = subprocess.run(["bash", "-s", "--", "island", "out"], cwd=tmp_path, env=env,
                            input=git("show", "origin/main:scripts/ryzen-run"), capture_output=True, timeout=15)
    assert result.returncode == 0, result.stderr
    assert b"controller from main" in result.stdout
    assert (scripts / "ryzen_win.py").read_text() == "raise SystemExit(99)"
