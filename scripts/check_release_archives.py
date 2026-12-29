"""Reopen a freshly packed game/tools pair. Only release CI runs the unpacked programs."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import sys
import tarfile
import tempfile
import zipfile


SCRIPTS = Path(__file__).resolve().parent
BIN = "Jivat/build/jivat"
READER = "sdk/content/validate.py"
LICENSES = {
    "Jivat/LICENSE", "Jivat/THIRD_PARTY_NOTICES.md",
    "converters/zengin/vendor/ZenKit/license.md",
    "converters/zengin/vendor/ZenKit/vendor/libsquish/LICENSE.txt",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def unpack(archive, root, windows):
    # Accept only regular files in the single named root emitted by the packer.
    with (zipfile.ZipFile(archive) if windows else tarfile.open(archive)) as source:
        if windows:
            names = source.namelist()
        else:
            for member in source:
                require(member.isfile() or member.isdir(), f"unexpected archive entry: {member.name}")
            names = source.getnames()
        require(len(names) == len(set(names)), f"duplicate archive entry in {archive}")
        for name in names:
            require(name.split("/")[0] == root.name and ".." not in name.split("/")
                    and "\\" not in name and ":" not in name, f"invalid archive path: {name}")
        if windows:
            source.extractall(root.parent)
        else:
            source.extractall(root.parent, filter="data")


def check_manifest(root, manifest, windows, tools):
    require(manifest["name"] == root.name, f"wrong manifest name for {root}")
    paths = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    if windows:
        rows = manifest["binaries"] + manifest["resources"]
        require(manifest["files"] == len(paths), f"wrong file count for {root}")
        binaries = {p for p in paths if p.lower().endswith((".exe", ".dll"))}
        require({r["path"] for r in manifest["binaries"]} == binaries, f"wrong binary list for {root}")
    else:
        rows = manifest["files"]
    require(len(rows) == len(paths) and {r["path"] for r in rows} == paths, f"wrong inventory for {root}")
    for row in rows:
        file = root / row["path"]
        require(row["bytes"] == file.stat().st_size and row["sha256"] == sha256(file), f"bad file: {file}")

    licenses = {p.removeprefix("licenses/") for p in paths if p.startswith("licenses/")}
    require(licenses == set(manifest["licenses"]) and LICENSES | {"SOURCE.txt"} <= licenses,
            f"incomplete license inventory for {root}")
    for path in LICENSES:
        require(sha256(root / "licenses" / path) == sha256(SCRIPTS.parent / path), f"wrong license: {path}")

    exe = ".exe" if windows else ""
    common = {"LICENSE", f"Jivat/ai_bridge/storygraph/build/storygraph{exe}"}
    offline = {f"{BIN}/content-convert{exe}", f"{BIN}/gothic2-import{exe}", f"{BIN}/content-validate.py"}
    game = {f"{BIN}/Gothic2Notr{exe}", f"{BIN}/native-catalog-version.txt", READER,
            f"tools/uv/uv{exe}", "tools/uv/LICENSE-MIT", "tools/uv/LICENSE-APACHE"}
    required = common | (offline if tools else game)
    require(required <= paths, f"missing from {root}: {required - paths}")
    if tools:
        extra = {p for p in paths - required
                 if not p.startswith("licenses/") and not (windows and p.lower().endswith(".dll"))}
        require(not extra, f"unexpected tools files: {extra}")
    else:
        forbidden = {Path(p).name.lower() for p in offline}
        require(not any(Path(p).name.lower() in forbidden for p in paths), "offline tool in game archive")
    reader = root / (f"{BIN}/content-validate.py" if tools else READER)
    require(sha256(reader) == sha256(SCRIPTS.parent / READER), f"stale reader: {reader}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dist", type=Path)
    parser.add_argument("name")
    parser.add_argument("--smoke", action="store_true", help="run the native tools from the archives")
    args = parser.parse_args()
    windows = (args.dist / f"{args.name}.zip").is_file()
    suffix = ".zip" if windows else ".tar.gz"
    names = (args.name, args.name + "-tools")
    expected = [f"{sha256(args.dist / file)}  {file}" for name in names
                for file in (name + suffix, name + ".manifest.json")]
    lines = (args.dist / "SHA256SUMS").read_text(encoding="utf-8").splitlines()
    require(sorted(lines) == sorted(expected), "wrong SHA256SUMS")

    with tempfile.TemporaryDirectory() as tmp:
        game, tools = (Path(tmp) / name for name in names)
        for root in (game, tools):
            unpack(args.dist / (root.name + suffix), root, windows)
            manifest = json.loads((args.dist / (root.name + ".manifest.json")).read_bytes())
            check_manifest(root, manifest, windows, root == tools)
        if args.smoke:
            exe = ".exe" if windows else ""
            result = subprocess.run([tools / BIN / ("gothic2-import" + exe)], cwd=tools,
                                    capture_output=True, timeout=30)
            require(result.returncode == 1 and b"usage: gothic2-import" in result.stderr,
                    f"packaged importer failed its usage check: {result}")
            check_package = runpy.run_path(str(SCRIPTS / "check_content_tools.py"))["check_package"]
            convert = tools / BIN / ("content-convert" + exe)
            check_package(convert, game / READER)
            tool = SCRIPTS / "content/world/wcb_compilers.py"
            for command in (["set", "world-set"], ["cook", convert, "world-set", "cooked"]):
                subprocess.run([sys.executable, "-I", tool, *command], cwd=tmp, check=True)
    print(f"Checked game and tools archives for {args.name}")


if __name__ == "__main__":
    main()
