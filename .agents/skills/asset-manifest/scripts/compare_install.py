"""Compare a GothicAI content installation with the repository manifest (read-only)."""

import argparse
import hashlib
import json
import os
from pathlib import Path


def raise_walk_error(error):
    raise error


def installed_files(root):
    files = {}
    for directory, subdirs, names in os.walk(root, onerror=raise_walk_error):
        directory = Path(directory)
        if directory == root and "bakeoff" in subdirs:
            subdirs.remove("bakeoff")
        for name in names:
            if name == ".DS_Store" or name.startswith("._"):
                continue
            path = directory / name
            with path.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
                size = os.fstat(stream.fileno()).st_size
            files[path.relative_to(root).as_posix()] = [digest, size]
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("content_root", type=Path)
    args = parser.parse_args()
    manifest = json.loads(Path("data/content/manifest.json").read_text())
    expected = {}
    for component in manifest["components"].values():
        for path, record in component["files"].items():
            if path in expected:
                parser.error(f"multiple components own {path}")
            expected[path] = record

    actual = installed_files(args.content_root)
    different = False
    for path in sorted(expected.keys() | actual.keys()):
        if path not in actual:
            print("missing", path, sep="\t")
        elif expected.get(path) != actual[path]:
            status = "changed" if path in expected else "added"
            print(status, path, json.dumps(actual[path]), sep="\t")
        else:
            continue
        different = True

    totals = {
        "files": len(actual),
        "bytes": sum(size for _, size in actual.values()),
        "unique_objects": len({digest for digest, _ in actual.values()}),
    }
    print(json.dumps(totals))
    for key, value in totals.items():
        recorded = manifest["installed_snapshot"][key]
        if recorded != value:
            print(f"{key}: manifest={recorded}, installation={value}")
            different = True
    return int(different)


if __name__ == "__main__":
    raise SystemExit(main())
