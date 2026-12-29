"""Validate a portable content directory without loading game code."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys


def require(condition, record, message):
    if not condition:
        raise ValueError(f"{record}: {message}")


def invalid_constant(token):
    raise ValueError(f"invalid JSON number {token}")


def unique_object(pairs):
    obj = {}
    for key, value in pairs:
        require(key not in obj, key, "duplicate JSON member")
        obj[key] = value
    return obj


def records(data, group, seen):
    rows = data.get(group)
    require(isinstance(rows, list), group, "expected array")
    result = {}
    for i, row in enumerate(rows):
        label = f"{group}[{i}]"
        require(isinstance(row, dict), label, "expected object")
        key = row.get("id")
        require(isinstance(key, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,63}:[a-z0-9_./-]{1,128}", key),
                label, "invalid id")
        require(key not in seen, key, "duplicate id")
        seen.add(key)
        result[key] = row
    return result


def check_resource(root, key, row, paths, locales):
    path = row.get("path")
    require(isinstance(path, str) and all(
        re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]*", part) and not part.endswith(".")
        for part in path.split("/")), key, "invalid relative path")
    require(path.lower() not in paths, key, "duplicate path")
    paths.add(path.lower())
    codec = row.get("codec")
    require(isinstance(codec, str) and codec.strip(), key, "missing codec")
    if "locale" in row:
        require(row["locale"] in locales, key, "undeclared locale")
    target = root
    for part in path.split("/"):
        target /= part
        require(not target.is_symlink(), key, "symlink in resource path")
    digest = hashlib.sha256()
    try:
        require(target.resolve().is_relative_to(root) and target.is_file(), key, "invalid file")
        with target.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(chunk)
    except (OSError, RuntimeError) as error:
        raise ValueError(f"{key}: {error}") from error
    require(row.get("sha256") == digest.hexdigest(), key, "SHA-256 mismatch")


def validate(root):
    """Return the manifest after checking its graph and all declared payloads."""
    root = root.resolve()
    manifest = root / "manifest.json"
    require(not manifest.is_symlink(), "manifest.json", "unexpected symlink")
    data = json.loads(manifest.read_text(encoding="utf-8"), object_pairs_hook=unique_object,
                      parse_constant=invalid_constant)
    require(isinstance(data, dict), "manifest", "expected object")
    require(type(data.get("schema")) is int and data["schema"] == 1, "schema", "expected version 1")
    require(data.get("coordinates") == "right-handed-y-up-cm", "coordinates", "unsupported basis")
    locales = data.get("locales")
    require(isinstance(locales, list) and all(isinstance(s, str) and re.fullmatch(
        r"[a-zA-Z]{2,8}(-[a-zA-Z0-9]{1,8})*", s) for s in locales), "locales", "invalid language tag")
    require(len({s.lower() for s in locales}) == len(locales), "locales", "duplicate tag")

    seen = set()
    resources = records(data, "resources", seen)
    templates = records(data, "templates", seen)
    instances = records(data, "instances", seen)
    extensions = records(data, "extensions", seen)
    paths = {"manifest.json"}
    for key, row in resources.items():
        check_resource(root, key, row, paths, locales)
    for key, row in extensions.items():
        require(type(row.get("version")) is int and row["version"] > 0, key, "invalid extension version")
        require(type(row.get("required")) is bool, key, "expected required flag")
        require(not row["required"], key, "unsupported required extension")
    for group in (templates, extensions):
        for key, row in group.items():
            refs = row.get("resources")
            require(isinstance(refs, list), key, "expected resources array")
            for ref in refs:
                require(isinstance(ref, str) and ref in resources, key, f"unknown resource {ref}")

    for key, row in instances.items():
        template = row.get("template")
        require(isinstance(template, str) and template in templates, key, f"unknown template {template}")
        if "parent" in row:
            parent = row["parent"]
            require(isinstance(parent, str) and parent in instances, key, f"unknown parent {parent}")
        matrix = row.get("transform")
        require(isinstance(matrix, list) and len(matrix) == 16 and all(
            type(x) in (float, int) and -sys.float_info.max <= x <= sys.float_info.max
            for x in matrix) and matrix[3::4] == [0, 0, 0, 1], key, "invalid affine transform")

    checked = set()
    for key in instances:
        chain = set()
        while key is not None and key not in checked:
            require(key not in chain, key, "parent cycle")
            chain.add(key)
            key = instances[key].get("parent")
        checked.update(chain)
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        validate(args.directory)
    except (ValueError, OSError, RecursionError) as error:
        parser.exit(1, f"manifest.json: {error}\n")
    print("Content package valid")
