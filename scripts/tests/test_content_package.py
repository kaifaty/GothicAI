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
