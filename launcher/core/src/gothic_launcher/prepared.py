"""Index and check the portable, authored JSK1 + DDS package profile."""

from __future__ import annotations

import hashlib
import json
import re
import struct
from pathlib import PurePosixPath
from typing import Any

PROFILE = "jivat-1"
MESHES = "content/meshes/meshes.json"
MATERIALS = "content/materials/materials.json"


def record(data: bytes | memoryview) -> dict:
    return {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def clip_index(data: bytes) -> dict:
    """JSK1 length-prefixed rig, mesh, name and lossless xyz + wxyz sample records."""
    payload = memoryview(data)[:-64]
    if data[:4] != b"JSK1" or hashlib.sha256(payload).hexdigest().encode() != data[-64:]:
        raise ValueError("invalid JSK1 digest")
    cursor = 4

    def take(size: int) -> memoryview:
        nonlocal cursor
        cursor += size
        if not size or cursor > len(payload):
            raise ValueError("invalid JSK1 range")
        return payload[cursor - size : cursor]

    def number() -> int:
        return int.from_bytes(take(4), "little")

    def text() -> bytes:
        size = number()
        if not 1 <= size <= 4096:
            raise ValueError("invalid JSK1 text length")
        return bytes(take(size))

    # SkinRig stores the palette size immediately after its magic. Check each
    # track against it before indexing the sample range, as CookedGlb does.
    rig = take(number())
    if len(rig) < 8 or rig[:4] != b"JSR1":
        raise ValueError("invalid JSR1 block")
    palette = int.from_bytes(rig[4:8], "little")
    if not 1 <= palette <= 255:
        raise ValueError("invalid JSR1 node count")
    if take(number())[:4] != b"SKB1":
        raise ValueError("invalid SKB1 block")
    text()  # skeleton name
    idle, count = number(), number()
    if idle > 1 or not 1 <= count <= 65535:
        raise ValueError("invalid JSK1 header")
    clips = {}
    for _ in range(count):
        start = cursor
        raw_name = text()
        name = raw_name.decode().upper()
        frames, fps, nodes = struct.unpack("<IfI", take(12))
        if name in clips or not frames or not 0 < fps < float("inf"):
            raise ValueError(f"invalid JSK1 clip {name}")
        if not 1 <= nodes <= palette:
            raise ValueError(f"invalid JSK1 node count for {name}")
        previous = -1
        for _ in range(nodes):
            node = number()
            if not previous < node < palette:
                raise ValueError(f"invalid JSK1 node {node} for {name}")
            previous = node
        if idle and (count != 1 or raw_name != b"S_RUN" or frames != 1 or nodes != 1 or previous != 0):
            raise ValueError("invalid JSK1 synthesized idle clip")
        take(nodes * frames * 28)
        clips[name] = {"offset": start, **record(payload[start:cursor])}
    if cursor != len(payload):
        raise ValueError("trailing JSK1 data")
    return clips


def model_key(name: str) -> str:
    key = name.upper().removesuffix(".GLB")
    if not re.fullmatch(r"[A-Z0-9_-]+", key):
        raise ValueError(f"invalid model name {name!r}")
    return key


def model_roots(data: Any) -> set[str]:
    if isinstance(data, dict):
        result = set()
        for key, value in data.items():
            if isinstance(value, str) and (key == "model" or value.lower().endswith(".glb")):
                result.add(model_key(value))
            else:
                result.update(model_roots(value))
        return result
    if isinstance(data, list):
        return {key for value in data for key in model_roots(value)}
    return set()


def declared_files(manifest: dict) -> set[str]:
    files = set()
    for field in ("data", "patches", "ui", "scripts"):
        if not isinstance(manifest.get(field, []), list):
            raise ValueError(f"{field} must be a list")
        for path in manifest.get(field, []):
            suffix = ".luau" if field == "scripts" else ".json"
            if not path.endswith(suffix) or path == "mod.json":
                raise ValueError(f"invalid {field} resource {path}")
            files.add(path)
    game = manifest.get("game", {})
    if game.get("ai_pack"):
        raise ValueError("jivat-1 does not support game.ai_pack")
    if rules := game.get("rules"):
        if not rules.endswith(".json") or rules == "mod.json":
            raise ValueError(f"invalid game.rules {rules}")
        files.add(rules)
    return files


def entry_folder(manifest: dict) -> str:
    name = manifest["game"]["entry_world"].lower()
    if not re.fullmatch(r"[a-z0-9_-]+[.]zen", name):
        raise ValueError(f"invalid game.entry_world {name!r}")
    return "content/worlds/" + name.removesuffix(".zen")


def world_files(folder: str, world: dict) -> set[str]:
    if world["format"] != "gothic-world" or world["version"] != 2 or not world["chunks"]:
        raise ValueError(f"{folder}: unsupported world")
    if world["source"]["world"].lower() != PurePosixPath(folder).name + ".zen":
        raise ValueError(f"{folder}/world.json: wrong entry world")
    paths = {f"{folder}/world.json", f"{folder}/unreferenced.bin"}
    if world["unreferenced"] != "unreferenced.bin":
        raise ValueError(f"{folder}: unsupported world table")
    if "navmesh" in world:
        if world["navmesh"] != "navmesh.bin":
            raise ValueError(f"{folder}: unsupported navigation mesh")
        paths.add(f"{folder}/navmesh.bin")
    for path in world["chunks"]:
        if not re.fullmatch(r"chunks/-?\d+_-?\d+\.glb", path):
            raise ValueError(f"{folder}: invalid world cell {path}")
        paths.add(f"{folder}/{path}")
    return paths


def _check_texture(path: str, data: bytes) -> None:
    if len(data) < 128 or data[:4] != b"DDS ":
        raise ValueError(f"{path}: missing DDS header")
    size, _, height, width, _, _, levels = struct.unpack_from("<7I", data, 4)
    fmt = data[84:88]
    stride = {b"DXT1": 8, b"DXT3": 16, b"DXT5": 16, b"ATI2": 16, b"BC5U": 16}.get(fmt)
    if size != 124 or not stride or not (0 < height <= 16384 and 0 < width <= 16384):
        raise ValueError(f"{path}: invalid dimensions or unsupported DDS format {fmt!r}")
    if levels > max(width, height).bit_length():
        raise ValueError(f"{path}: invalid mip count")
    total = 128
    for _ in range(max(1, levels)):
        total += ((width + 3) // 4) * ((height + 3) // 4) * stride
        width, height = max(1, width // 2), max(1, height // 2)
    if len(data) != total:
        raise ValueError(f"{path}: invalid DDS length")


def _validate(manifest: dict, contents: dict[str, bytes]) -> None:
    index = manifest["prepared"]
    if index["profile"] != PROFILE:
        raise ValueError(f"unsupported profile {index['profile']!r}")
    if not re.fullmatch(r"[0-9]+[.][0-9]+[.][0-9]+", manifest["version"]):
        raise ValueError("expected an exact package version")
    if manifest["id"] == "base_gothic":
        raise ValueError("local imports cannot be distributed")
    deps = manifest.get("dependencies", {})
    if manifest.get("kind") == "game":
        if deps:
            raise ValueError("a standalone game cannot depend on another package")
    elif not isinstance(deps, dict) or len(deps) != 1 or not all(
        re.fullmatch(r"[a-z][a-z0-9_]{0,63}", key) and re.fullmatch(r"\d+\.\d+\.\d+", version)
        for key, version in deps.items()
    ):
        raise ValueError("expected one game dependency with an exact version")

    files = index["files"]
    if not isinstance(files, dict) or not isinstance(index["models"], dict):
        raise ValueError("files and models must be objects")
    if not isinstance(index["script_models"], list):
        raise ValueError("script_models must be a list")
    if set(contents) != set(files) | {"mod.json"} or "mod.json" in files:
        raise ValueError(f"incomplete file list {sorted((set(contents) - {'mod.json'}) ^ set(files))}")
    for path, expected in files.items():
        rel = PurePosixPath(path)
        if rel.is_absolute() or ".." in rel.parts or rel.as_posix() != path or "\\" in path or ":" in path:
            raise ValueError(f"invalid path {path!r}")
        if record(contents[path]) != expected:
            raise ValueError(f"{path}: size or digest mismatch")

    needed = declared_files(manifest)
    if "scripts/migrations.luau" in files:
        needed.add("scripts/migrations.luau")
    scripts = set(index["script_models"])
    roots = set(scripts)
    for path in sorted(needed):
        if path.endswith(".luau"):
            literals = re.findall(r"""["']([^"'\n]+\.glb)["']""", contents[path].decode(), re.I)
            for name in literals:
                if model_key(name) not in scripts:
                    raise ValueError(f"{path}: declare {name} in distribution.script_models")
        else:
            roots.update(model_roots(json.loads(contents[path])))
    models = index["models"]
    if roots - models.keys():
        raise ValueError(f"unresolved models {sorted(roots - models.keys())}")
    clips = {}
    if models:
        needed.update((MESHES, MATERIALS))
        meshes = json.loads(contents[MESHES])
        materials = json.loads(contents[MATERIALS])
        if meshes.keys() != models.keys():
            raise ValueError(f"{MESHES}: model list mismatch")
        used = set()
        for key, refs in models.items():
            if model_key(key) != key or not isinstance(refs, list) or not refs:
                raise ValueError(f"invalid model {key}")
            used.update(refs)
            name = meshes[key]["glb"]
            path = "content/meshes/" + name
            needed.add(path)
            if meshes[key] != {"glb": files[path]["sha256"] + ".jsk", "animations": False}:
                raise ValueError(f"{key}: invalid model block {path}")
            if name not in clips:
                try:
                    clips[name] = clip_index(contents[path])
                except ValueError as exc:
                    raise ValueError(f"{key}: {path}: {exc}") from exc
        if used != materials.keys():
            raise ValueError(f"{MATERIALS}: unresolved materials {sorted(used ^ materials.keys())}")
        for key, maps in materials.items():
            if "albedo" not in maps or maps.keys() - {"albedo", "normal", "orm"}:
                raise ValueError(f"invalid material {key}")
            for name in maps.values():
                path = "content/materials/" + name
                needed.add(path)
                if name != files[path]["sha256"] + ".dds":
                    raise ValueError(f"{key}: invalid DDS block {path}")
                _check_texture(path, contents[path])
    if index["clips"] != clips:
        raise ValueError(f"{MESHES}: invalid clip index")
    if manifest.get("kind") == "game":
        folder = entry_folder(manifest)
        needed.update(world_files(folder, json.loads(contents[folder + "/world.json"])))
    if needed != files.keys():
        raise ValueError(f"missing or unexpected resources {sorted(needed ^ files.keys())}")


def validate_prepared(manifest: dict, contents: dict[str, bytes]) -> None:
    if "distribution" in manifest:
        raise ValueError(f"{manifest['id']}: build the project before distribution")
    if "prepared" not in manifest:
        return
    try:
        _validate(manifest, contents)
    except (AttributeError, KeyError, TypeError, ValueError, RecursionError) as exc:
        raise ValueError(f"{manifest['id']}: invalid prepared package: {exc}") from exc
