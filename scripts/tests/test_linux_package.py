"""The Linux release archive (scripts/linux/package.sh) on a synthetic build: what it packs and what it refuses.

The binaries are stand-ins: an ELF magic and a JSON line, which a fake readelf (READELF) prints in readelf's
own format, so the checks run on any machine with bash and tar.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile

import pytest


SCRIPT = Path(__file__).resolve().parents[1] / "linux" / "package.sh"
ENGINE_LICENSES = ("Jivat/LICENSE", "Jivat/THIRD_PARTY_NOTICES.md",
                   "converters/zengin/vendor/ZenKit/license.md",
                   "converters/zengin/vendor/ZenKit/vendor/libsquish/LICENSE.txt")
MIC_SCRIPT = Path(__file__).resolve().parents[1] / "linux" / "microphone_check.py"
MIC_ENTRYPOINT = Path(__file__).resolve().parents[2] / "Check-Microphone.sh"
pytestmark = pytest.mark.skipif(shutil.which("bash") is None or shutil.which("tar") is None,
                                reason="package.sh needs bash and tar")

FAKE_READELF = r'''
import json, sys
args = [a for a in sys.argv[1:] if not a.startswith("--")]
flag, path = args[0], args[-1]
elf = json.loads(open(path, "rb").read()[4:])
if flag == "-h":
    print("ELF Header:")
    print("  Machine:                           " + elf["machine"])
elif flag == "-d":
    for lib in elf["needed"]:
        print(f" 0x0000000000000001 (NEEDED)             Shared library: [{lib}]")
elif flag == "-V":
    print("Version symbols section '.gnu.version' contains 9 entries:")
    print("  000:   0 (*local*)       2 (GLIBC_2.2.5)")
    print()
    print("Version needs section '.gnu.version_r' contains 1 entry:")
    print(" Addr: 0x0000000000000a18  Offset: 0x000a18  Link: 7 (.dynstr)")
    for file, versions in elf["versions"].items():
        print(f"  000000: Version: 1  File: {file}  Cnt: {len(versions)}")
        for i, version in enumerate(versions):
            print(f"  0x{16 * (i + 1):04x}:   Name: {version}  Flags: none  Version: {i + 3}")
'''

GOOD = {"machine": "Advanced Micro Devices X86-64", "needed": ["libvulkan.so.1", "libm.so.6", "libc.so.6"],
        "versions": {"libc.so.6": ["GLIBC_2.2.5", "GLIBC_2.34"], "libm.so.6": ["GLIBC_2.29"]}}


def elf(path: Path, **change) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x7fELF" + json.dumps({**GOOD, **change}).encode())
    path.chmod(0o755)


def write(root: Path, relative: str, text: str = "x\n") -> None:
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


@pytest.fixture
def tree(tmp_path):
    root = tmp_path / "repo"
    for relative in ("Setup-GothicAI.sh", "Start-GothicAI.sh", "Check-Microphone.sh"):
        write(root, relative, "#!/usr/bin/env bash\n")
        (root / relative).chmod(0o755)
    for relative in ("START_HERE.linux.ru.md", "START_HERE.linux.en.md", "LICENSE", "scripts/linux/common.sh",
                     "scripts/linux/microphone_check.py",
                     "Jivat/lib/VENDORED.md", "assets/engine-core/fonts/OFL.txt",
                     "Jivat/common/utils/Unicode-LICENSE.txt", "Jivat/build/_deps/ixwebsocket-src/LICENSE.txt"):
        write(root, relative)
    for relative in ENGINE_LICENSES:
        (root / relative).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(SCRIPT.parents[2] / relative, root / relative)
    for project in ("launcher/core", "server", "asr-service", "tts-service", "libs/chatgpt-auth", "libs/gothic-common"):
        for relative in ("pyproject.toml", "uv.lock", ".python-version", "src/pkg/__init__.py"):
            write(root, f"{project}/{relative}")
        write(root, f"{project}/tests/test_x.py")  # not packed
    write(root, "server/src/pkg/__pycache__/x.pyc")  # not packed
    elf(root / "Jivat/build/jivat/Gothic2Notr")
    write(root, "Jivat/build/jivat/native-catalog-version.txt", "7\n")
    elf(root / "Jivat/build/jivat/content-convert")
    elf(root / "Jivat/build/jivat/gothic2-import")
    reader = root / "sdk/content/validate.py"
    reader.parent.mkdir(parents=True)
    shutil.copyfile(SCRIPT.parents[2] / "sdk/content/validate.py", reader)
    shutil.copyfile(reader, root / "Jivat/build/jivat/content-validate.py")
    elf(root / "Jivat/build/jivat/engine-platform-link")
    elf(root / "Jivat/build/jivat/engine-island")
    elf(root / "Jivat/build/jivat/gothic-body-runner")
    elf(root / "Jivat/ai_bridge/storygraph/build/storygraph", offline=True)
    elf(root / "Jivat/ai_bridge/storygraph/build/storygraph-ou", native_ou=True)
    uv = tmp_path / "uv"
    elf(uv / "uv-x86_64-unknown-linux-gnu/uv", needed=["libgcc_s.so.1", "libc.so.6"],
        versions={"libc.so.6": ["GLIBC_2.17"], "libgcc_s.so.1": ["GCC_4.2.0"]})
    with tarfile.open(tmp_path / "uv.tar.gz", "w:gz") as archive:
        archive.add(uv / "uv-x86_64-unknown-linux-gnu", arcname="uv-x86_64-unknown-linux-gnu")
    for name in ("LICENSE-MIT", "LICENSE-APACHE"):
        write(tmp_path / "uv-licenses", name)
    readelf = tmp_path / "readelf"
    readelf.write_text(f"#!{sys.executable}\n{FAKE_READELF}", encoding="utf-8")
    readelf.chmod(0o755)
    return root


def package(tree: Path):
    tmp = tree.parent
    return subprocess.run(
        ["bash", str(SCRIPT), "--root", str(tree), "--uv-tar", str(tmp / "uv.tar.gz"),
         "--uv-licenses", str(tmp / "uv-licenses"), "--out-dir", str(tmp / "dist"), "--name", "GothicAI-test",
         "--commit", "abc", "--compiler", "g++-12 (test) 12.3.0"],
        capture_output=True, text=True, env={**os.environ, "READELF": str(tmp / "readelf")},
    )


def test_packs_the_game_with_its_manifest_and_checksums(tree):
    result = package(tree)
    assert result.returncode == 0, result.stderr
    dist = tree.parent / "dist"
    with tarfile.open(dist / "GothicAI-test.tar.gz") as archive:
        members = {m.name: m for m in archive.getmembers() if m.isfile()}
        for relative in ENGINE_LICENSES:
            assert archive.extractfile(f"GothicAI-test/licenses/{relative}").read() == (tree / relative).read_bytes()
        graph_reader = "GothicAI-test/Jivat/ai_bridge/storygraph/build/storygraph"
        assert json.loads(archive.extractfile(graph_reader).read()[4:])["native_ou"] is True
        engine = "GothicAI-test/Jivat/build/jivat/"
        assert archive.extractfile(engine + "native-catalog-version.txt").read() == b"7\n"
        reader = "sdk/content/validate.py"
        assert archive.extractfile(f"GothicAI-test/{reader}").read() == (tree / reader).read_bytes()
    assert {name.removeprefix(engine) for name in members if name.startswith(engine)} == {
        "Gothic2Notr", "native-catalog-version.txt",
    }
    assert members[engine + "Gothic2Notr"].mode & 0o111
    assert members["GothicAI-test/tools/uv/uv"].mode & 0o111
    assert members["GothicAI-test/Check-Microphone.sh"].mode & 0o111
    assert "GothicAI-test/scripts/linux/microphone_check.py" in members
    assert "GothicAI-test/licenses/ixwebsocket/LICENSE.txt" in members
    assert "GothicAI-test/licenses/ptserif/OFL.txt" in members
    assert "GothicAI-test/licenses/unicode/Unicode-LICENSE.txt" in members
    assert not [name for name in members if "/tests/" in name or name.endswith(".pyc")]
    manifest = json.loads((dist / "GothicAI-test.manifest.json").read_text(encoding="utf-8"))
    assert {entry["path"] for entry in manifest["files"]} == {
        name.removeprefix("GothicAI-test/") for name in members
    }
    game = next(f for f in manifest["files"] if f["path"] == "Jivat/build/jivat/Gothic2Notr")
    assert game["needed"] == GOOD["needed"] and game["glibc"] == "2.34"
    tools_name = "GothicAI-test-tools"
    with tarfile.open(dist / f"{tools_name}.tar.gz") as archive:
        tools = {m.name.removeprefix(f"{tools_name}/"): m for m in archive.getmembers() if m.isfile()}
        converter = "Jivat/build/jivat/content-convert"
        offline = "Jivat/ai_bridge/storygraph/build/storygraph"
        provider = "Jivat/build/jivat/gothic2-import"
        validator = "Jivat/build/jivat/content-validate.py"
        assert tools[provider].mode & 0o111
        assert all(f"GothicAI-test/{path}" not in members for path in (provider, validator))
        assert tools[converter].mode & 0o111 and tools[offline].mode & 0o111
        assert json.loads(archive.extractfile(tools[offline]).read()[4:])["offline"] is True
        assert "licenses/SOURCE.txt" in tools
        for relative in ENGINE_LICENSES:
            assert archive.extractfile(tools[f"licenses/{relative}"]).read() == (tree / relative).read_bytes()
        assert {path for path in tools if not path.startswith("licenses/")} == {converter, provider, validator, offline, "LICENSE"}
    tools_manifest = json.loads((dist / f"{tools_name}.manifest.json").read_text())
    assert {entry["path"] for entry in tools_manifest["files"]} == set(tools)
    for package_manifest in (manifest, tools_manifest):
        assert set(ENGINE_LICENSES) <= set(package_manifest["licenses"])
    sums = dict(line.split()[::-1] for line in (dist / "SHA256SUMS").read_text().splitlines())
    assert set(sums) == {"GothicAI-test.tar.gz", "GothicAI-test.manifest.json",
                         f"{tools_name}.tar.gz", f"{tools_name}.manifest.json"}
    assert all(hashlib.sha256((dist / name).read_bytes()).hexdigest() == digest for name, digest in sums.items())


@pytest.mark.parametrize("spoil, refusal", [
    (lambda root: write(root, "Jivat/build/jivat/Gothic2Notr.log"),
     "not for the archive: Jivat/build/jivat/Gothic2Notr.log"),
    (lambda root: elf(root / "Jivat/build/jivat/content-convert", needed=["libfoo.so.1", "libc.so.6"]),
     "content-convert needs libfoo.so.1"),
    (lambda root: elf(root / "Jivat/ai_bridge/storygraph/build/storygraph-ou",
                      versions={"libc.so.6": ["GLIBC_2.2.5", "GLIBC_2.36"]}),
     "storygraph needs GLIBC_2.36, newer than glibc 2.35"),
    (lambda root: elf(root / "Jivat/build/jivat/Gothic2Notr",
                      versions={"libc.so.6": ["GLIBC_2.34"], "libstdc++.so.6": ["GLIBCXX_3.4.30"]}),
     "Gothic2Notr needs libstdc++ (GLIBCXX_3.4.30)"),
    (lambda root: elf(root / "Jivat/build/jivat/Gothic2Notr", machine="AArch64"),
     "not an x86-64 binary: Jivat/build/jivat/Gothic2Notr"),
    (lambda root: write(root, "Jivat/build/jivat/content-validate.py"), "stale reader"),
], ids=["forbidden-file", "foreign-library", "glibc-2.36", "glibcxx", "aarch64", "stale-reader"])
def test_refuses(tree, spoil, refusal):
    spoil(tree)
    result = package(tree)
    assert result.returncode != 0
    assert refusal in result.stderr
    dist = tree.parent / "dist"
    assert not list(dist.glob("GothicAI-test*.tar.gz"))
    assert not (dist / "SHA256SUMS").exists()


def test_setup_finds_a_library_in_a_long_ldconfig_cache(tmp_path):
    """Setup-GothicAI.sh runs under pipefail: a grep that stops at the first line must not lose the match."""
    fake = tmp_path / "bin" / "ldconfig"
    fake.parent.mkdir()
    fake.write_text('#!/bin/sh\necho "\tlibvulkan.so.1 (libc6,x86-64) => /usr/lib/libvulkan.so.1"\n'
                    'yes "\tlibother.so.1 (libc6,x86-64) => /usr/lib/libother.so.1" | head -n 200000\n')
    fake.chmod(0o755)
    common = SCRIPT.parent / "common.sh"
    probe = (f'set -euo pipefail; GOTHIC_ROOT={tmp_path}; source "{common}"; '
             'have_library libvulkan.so.1 && echo found; have_library libnothere.so.9 || echo missing')
    result = subprocess.run(["bash", "-c", probe], capture_output=True, text=True, timeout=60,
                            env={**os.environ, "PATH": f"{fake.parent}{os.pathsep}{os.environ['PATH']}"})
    assert result.returncode == 0, result.stderr
    assert result.stdout.split() == ["found", "missing"]


def _run_mic_check(tmp_path: Path, fake_sounddevice: str) -> subprocess.CompletedProcess[str]:
    fake_pkg = tmp_path / "fake_sd"
    fake_pkg.mkdir(exist_ok=True)
    (fake_pkg / "sounddevice.py").write_text(fake_sounddevice, encoding="utf-8")
    env = {**os.environ, "PYTHONPATH": str(fake_pkg), "PYTHONUTF8": "1"}
    return subprocess.run(
        [sys.executable, str(MIC_SCRIPT)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        env=env,
        timeout=30,
    )


def test_microphone_check_reports_supported_format_without_recording(tmp_path):
    checked = tmp_path / "checked.json"
    result = _run_mic_check(
        tmp_path,
        "import json\n"
        "from pathlib import Path\n"
        "def query_devices(kind=None):\n"
        "    assert kind == 'input'\n"
        "    return {'index': 3, 'name': 'USB Headset Mic', 'max_input_channels': 1}\n"
        "def check_input_settings(device=None, samplerate=None, channels=None, dtype=None):\n"
        f"    Path({str(checked)!r}).write_text(json.dumps(\n"
        "        {'device': device, 'samplerate': samplerate, 'channels': channels, 'dtype': dtype}\n"
        "    ), encoding='utf-8')\n"
        "class RawInputStream:\n"
        "    def __init__(self, *args, **kwargs):\n"
        "        raise AssertionError('must not open an audio stream')\n"
        "def rec(*args, **kwargs):\n"
        "    raise AssertionError('must not record audio')\n",
    )
    assert result.returncode == 0, result.stderr
    assert result.stderr == ""
    assert json.loads(checked.read_text(encoding="utf-8")) == {
        "device": 3,
        "samplerate": 16000,
        "channels": 1,
        "dtype": "int16",
    }
    assert "USB Headset Mic" in result.stdout
    assert "16 кГц, 1 канал, int16" in result.stdout
    assert "не проверяет громкость" in result.stdout


@pytest.mark.parametrize("fake_sounddevice, expected", [
    (
        "raise OSError('PortAudio library not found')\n",
        ("PortAudio", "sudo apt install libportaudio2"),
    ),
    (
        "def query_devices(kind=None):\n"
        "    raise RuntimeError('Error querying device -1')\n",
        ("устройство ввода по умолчанию", "настройках звука"),
    ),
    (
        "def query_devices(kind=None):\n"
        "    return {'index': 0, 'name': 'Studio DAC', 'max_input_channels': 2}\n"
        "def check_input_settings(**kwargs):\n"
        "    raise RuntimeError('Invalid sample rate')\n",
        ("Studio DAC", "16 кГц, 1 канал, int16", "Invalid sample rate"),
    ),
], ids=["missing-portaudio", "no-default-input", "unsupported-format"])
def test_microphone_check_handles_failures_with_russian_hints(tmp_path, fake_sounddevice, expected):
    result = _run_mic_check(tmp_path, fake_sounddevice)
    assert result.returncode != 0
    assert result.stdout == ""
    for fragment in expected:
        assert fragment in result.stderr


def test_check_microphone_entrypoint_runs_helper_through_uv(tmp_path):
    stage = tmp_path / "GothicAI-linux"
    (stage / "scripts" / "linux").mkdir(parents=True)
    (stage / "tools" / "uv").mkdir(parents=True)
    shutil.copy2(MIC_ENTRYPOINT, stage / "Check-Microphone.sh")
    shutil.copy2(SCRIPT.parent / "common.sh", stage / "scripts" / "linux" / "common.sh")
    shutil.copy2(MIC_SCRIPT, stage / "scripts" / "linux" / "microphone_check.py")

    fake_bin = tmp_path / "bin"
    fake_bin.mkdir()
    ldconfig = fake_bin / "ldconfig"
    ldconfig.write_text('#!/bin/sh\necho "\tlibportaudio.so.2 (libc6,x86-64) => /usr/lib/libportaudio.so.2"\n')
    ldconfig.chmod(0o755)

    uv_args = tmp_path / "uv-args.json"
    fake_sd = tmp_path / "fake_sd"
    fake_sd.mkdir()
    (fake_sd / "sounddevice.py").write_text(
        "def query_devices(kind=None):\n"
        "    return {'index': 1, 'name': 'PipeWire Default', 'max_input_channels': 1}\n"
        "def check_input_settings(device=None, samplerate=None, channels=None, dtype=None):\n"
        "    assert (device, samplerate, channels, dtype) == (1, 16000, 1, 'int16')\n",
        encoding="utf-8",
    )
    fake_uv = stage / "tools" / "uv" / "uv"
    fake_uv.write_text(
        f"#!{sys.executable}\n"
        "import json, os, subprocess, sys\n"
        "from pathlib import Path\n"
        f"Path({str(uv_args)!r}).write_text(json.dumps(sys.argv[1:]), encoding='utf-8')\n"
        "idx = sys.argv.index('python')\n"
        f"env = {{**os.environ, 'PYTHONPATH': {str(fake_sd)!r}, 'PYTHONUTF8': '1'}}\n"
        "raise SystemExit(subprocess.run([sys.executable, *sys.argv[idx + 1:]], env=env).returncode)\n",
        encoding="utf-8",
    )
    fake_uv.chmod(0o755)

    env = {**os.environ, "PATH": f"{fake_bin}{os.pathsep}{os.environ['PATH']}"}
    result = subprocess.run(
        ["bash", str(stage / "Check-Microphone.sh")],
        capture_output=True,
        text=True,
        encoding="utf-8",
        env=env,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr
    assert "PipeWire Default" in result.stdout
    assert json.loads(uv_args.read_text(encoding="utf-8")) == [
        "run", "--locked", "--project", str(stage / "server"),
        "python", str(stage / "scripts" / "linux" / "microphone_check.py"),
    ]
