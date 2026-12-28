"""Exercise the standalone content validator outside the source tree."""
import json
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


CONTENT = Path(__file__).resolve().parents[2] / "sdk" / "content"


@pytest.fixture
def package(tmp_path):
    shutil.copy(CONTENT / "validate.py", tmp_path)
    return shutil.copytree(CONTENT / "example", tmp_path / "package")


def validate(package):
    return subprocess.run(
        [sys.executable, "-I", "validate.py", package.name],
        cwd=package.parent, capture_output=True, text=True,
    )


def test_author_package(package):
    result = validate(package)
    assert result.returncode == 0, result.stderr


def test_corrupt_resource(package):
    manifest = json.loads((package / "manifest.json").read_text(encoding="utf-8"))
    resource = manifest["resources"][0]
    (package / resource["path"]).write_bytes(b"changed")
    result = validate(package)
    assert result.returncode != 0
    assert resource["id"] in result.stderr


@pytest.mark.parametrize("change", ["duplicate", "dangling", "cycle", "required", "optional"])
def test_manifest_compatibility(package, change):
    path = package / "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if change == "duplicate":
        record = manifest["templates"][0]
        manifest["templates"].append(record)
    elif change == "dangling":
        record = manifest["instances"][0]
        record["template"] = "sample:missing"
    elif change == "cycle":
        record = manifest["instances"][0]
        record["parent"] = record["id"]
    else:
        record = {"id": "sample:extra", "version": 1, "required": change == "required", "resources": []}
        manifest["extensions"].append(record)
        manifest["instances"][0]["futureField"] = 42
    path.write_text(json.dumps(manifest), encoding="utf-8")
    result = validate(package)
    if change == "optional":
        assert result.returncode == 0, result.stderr
    else:
        assert result.returncode != 0
        assert record["id"] in result.stderr


def test_gothic2_package(tmp_path):
    import hashlib
    import runpy

    module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic2/package.py"))
    root = tmp_path / "output"
    base = root / "base"
    files = []

    def store(name, data):
        path = base / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data), encoding="utf-8")
        files.append(dict(path=name, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))

    store("programs/programs.json", dict(programs={}, sources=[]))
    store("outputunits/outputunits.json", dict(records={}, sources=[]))
    store("content/audio/audio.json", dict(sounds={}))
    store("content/textures/test file.json", {})
    store("data/quests.json", dict(quests=[]))
    store("storygraph/story.json", dict(nodes=[]))
    rotation = [[0, 0, 1], [0, 1, 0], [-1, 0, 0]]
    store("content/worlds/DEMO/scene.json", dict(source=dict(world="DEMO.ZEN"), placements=[
        dict(key="DEMO.ZEN/test/17", parent=0xffffffff, position=[2, 0, 7], rotation=rotation),
        dict(key="DEMO.ZEN/test/41", parent=0, position=[2, 0, 5], rotation=rotation),
    ]))
    (base / "base.json").write_text("{}")
    (base / "base-files.json").write_text(json.dumps(dict(files=files)))
    (root / "videos").mkdir()
    (root / "videos/videos.json").write_text('{"videos":[]}')
    report = module["write_package"](root, "gothic2-notr-pl", 0)
    runpy.run_path(str(CONTENT / "validate.py"))["validate"](root)
    manifest = json.loads((root / "manifest.json").read_bytes())
    assert report["resources"] == len(manifest["resources"])
    parent, child = manifest["instances"]
    assert child["parent"] == parent["id"] == "gothic2:demo.zen/test/17"
    assert parent["transform"][12:15] == [-2, 0, 7]
    assert child["transform"][12:15] == [-2, 0, 0]
