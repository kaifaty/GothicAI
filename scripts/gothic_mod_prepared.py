"""Build the portable resource closure of an SDK project using the engine compiler."""

from __future__ import annotations

import hashlib
import json
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path, PurePosixPath

from gothic_launcher import prepared


def _json(data: dict) -> bytes:
    return json.dumps(data, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode()


def _read(root: Path, name: str) -> bytes:
    path = root / name
    if not name or PurePosixPath(name).is_absolute() or ":" in name or "\\" in name or not path.resolve().is_relative_to(root.resolve()):
        raise ValueError(f"invalid project resource {name!r}")
    if not path.is_file() or PurePosixPath(name).as_posix() != name or ".." in PurePosixPath(name).parts:
        raise ValueError(f"missing or invalid resource {name!r}")
    return path.read_bytes()


def _material_keys(data: bytes) -> list[str]:
    # The glTF skin importer uses the material name as the texture key.
    size, tag = struct.unpack_from("<I4s", data, 12)
    if data[:4] != b"glTF" or tag != b"JSON" or size > len(data) - 20:
        raise ValueError("invalid GLB header")
    doc = json.loads(data[20:20 + size])
    keys = set()
    for mesh in doc["meshes"]:
        for primitive in mesh["primitives"]:
            name = doc["materials"][primitive["material"]]["name"].upper()
            if not re.fullmatch(r"[\w .-]+", name):
                raise ValueError(f"invalid material name {name!r}")
            keys.add(name if PurePosixPath(name).suffix else name + ".TGA")
    return sorted(keys)


def _skin(converter: str, data: bytes) -> bytes:
    tool = shutil.which(converter)
    if not tool:
        raise ValueError("provide the engine build of content-convert with --converter")
    with tempfile.TemporaryDirectory(prefix="gmod-skin-") as tmp:
        # Keep the JSK1 internal skeleton name independent of the authoring path.
        source = Path(tmp) / "model.glb"
        output = source.with_suffix(".jsk")
        source.write_bytes(data)
        proc = subprocess.run([tool, "build-skin", str(source), str(output)], capture_output=True, text=True)
        if proc.returncode:
            raise ValueError((proc.stderr or proc.stdout).strip() or "build-skin failed")
        return output.read_bytes()


def build(root: Path, manifest: dict, converter: str) -> dict[str, bytes]:
    settings = manifest.pop("distribution")
    if settings.get("profile") != prepared.PROFILE or settings.get("redistributable") is not True:
        raise ValueError("expected jivat-1 profile and explicit redistribution permission")
    if manifest["id"] == "base_gothic" or "prepared" in manifest:
        raise ValueError("expected an authored project, not a local import or installed package")
    if settings.keys() - {"profile", "redistributable", "models", "script_models"}:
        raise ValueError("unknown distribution field")
    if not manifest.get("scripts"):
        manifest["scripts"] = [
            f"scripts/{stem}.luau" for stem in ("items", "spells", "main")
            if (root / "scripts" / f"{stem}.luau").is_file()
        ]
    contents = {path: _read(root, path) for path in prepared.declared_files(manifest)}
    if (root / "scripts/migrations.luau").is_file():
        contents["scripts/migrations.luau"] = _read(root, "scripts/migrations.luau")
    scripts = sorted({prepared.model_key(name) for name in settings.get("script_models", [])})
    roots = set(scripts) | {prepared.model_key(name) for name in settings.get("models", [])}
    for path, data in contents.items():
        if path.endswith(".json"):
            roots.update(prepared.model_roots(json.loads(data)))
    if manifest.get("kind") == "game":
        folder = prepared.entry_folder(manifest)
        scene = json.loads(_read(root, folder + "/world.json"))
        for path in prepared.world_files(folder, scene):
            contents[path] = _read(root, path)

    models, clips, meshes, materials, compiled = {}, {}, {}, {}, {}
    if roots:
        catalog = json.loads(_read(root, prepared.MESHES))
        bindings = json.loads(_read(root, prepared.MATERIALS))
        for key in sorted(roots):
            try:
                entry = catalog[key]
                if entry.keys() - {"glb", "animations"} or entry.get("animations", False) is not False:
                    raise ValueError("expected a skin with embedded animations")
                source = _read(root / "content/meshes", entry["glb"])
                digest = hashlib.sha256(source).digest()
                if digest not in compiled:
                    payload = _skin(converter, source)
                    name = hashlib.sha256(payload).hexdigest() + ".jsk"
                    contents["content/meshes/" + name] = payload
                    clips[name] = prepared.clip_index(payload)
                    compiled[digest] = name, _material_keys(source)
                name, models[key] = compiled[digest]
                meshes[key] = {"glb": name, "animations": False}
                for material in models[key]:
                    if material in materials:
                        continue
                    maps = {}
                    for channel, texture in bindings[material].items():
                        block = _read(root / "content/materials", texture)
                        file = hashlib.sha256(block).hexdigest() + ".dds"
                        contents["content/materials/" + file] = block
                        maps[channel] = file
                    materials[material] = maps
            except (ValueError, KeyError, IndexError, struct.error) as exc:
                raise ValueError(f"{prepared.MESHES}: {key}: {exc}") from exc
        contents[prepared.MESHES] = _json(meshes)
        contents[prepared.MATERIALS] = _json(materials)

    manifest["prepared"] = {
        "profile": prepared.PROFILE, "models": models, "script_models": scripts, "clips": clips,
        "files": {path: prepared.record(data) for path, data in contents.items()},
    }
    contents["mod.json"] = _json(manifest)
    prepared.validate_prepared(manifest, contents)
    return contents
