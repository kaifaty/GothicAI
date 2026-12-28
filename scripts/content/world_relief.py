"""Build the #2944 staging layer from local Poly Haven PNGs and a verified pilot."""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
from pathlib import Path

import numpy as np
from PIL import Image

from landscape_probe import WALLS, sibling
from rock_relief import write_maps
from world.relief_sets import HOLD, SETS

# Scan period (m), range (cm), regional colour references. The stored
# supertile spans two repeats on both axes, including the periodic warp.
SCANS = {
    "marble_cliff_01": (4.30, 18, {"grey": "OW_SURFACE_MOUNTAIN_01",
                                    "ice": "OW_ICEDRAGON_MOUNTAIN_04"}),
    "marble_cliff_02": (6.80, 22, {"dark": "OW_SURFACE_MOUNTAINDARK_02",
                                    "brown": "OMWABROWN10"}),
    "marble_cliff_06": (8.14, 24, {"mountain": "NW_SEQ_MOUNTAIN_03_XL",
                                    "moss": "NW_SEQ_MOUNTAIN_02_XL"}),
    "rock_face": (2.38, 12, {"volcanic": "OW_FIREDRAGON_VOLCANO_01",
                              "cave": "NW_MISC_CAVEWALL_02"}),
    "rock_face_03": (2.70, 14, {"green": "OW_FOREST_ROCK_02",
                                 "maya": "NW_SEQ_MAYA_NATURESTONE_04_XL",
                                 "red": "NW_SEQ_MAYA_NATURESTONE_02_XL"}),
    "cliff_side": (1.83, 10, {"canyon": "NW_SEQ_CANYONWALL_10",
                             "ochre": "NW_SEQ_CANYONWALL_01"}),
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def reader(sources, scan, origin):
    def read(name):
        path = sources / scan / (name + ".png")
        origin["sha256"][name] = digest(path)
        with Image.open(path) as image:
            if image.size != (2048, 2048) or image.format != "PNG":
                raise ValueError(f"{path}: expected a square 2K PNG")
            if scan == "marble_cliff_01":
                # Rotate vertical veins into beds. Rotate the OpenGL tangent vector below.
                image = image.transpose(Image.Transpose.ROTATE_90)
            if scan in ("cliff_side", "rock_face", "rock_face_03"):
                image = image.resize((1024, 1024), Image.Resampling.BOX)
            if name == "Displacement":
                if image.mode == "RGBA":
                    rgba = np.asarray(image)
                    if np.all(rgba[:, :, 3] == 255) and np.all(rgba[:, :, :3] == rgba[:, :, :1]):
                        return rgba[:, :, 0].astype(np.float32)
                if image.mode not in ("I", "I;16", "L"):
                    raise ValueError(f"{path}: expected grayscale displacement")
                return np.asarray(image, dtype=np.float32)
            data = np.asarray(image.convert("RGB"), dtype=np.float32)
            if scan == "marble_cliff_01" and name == "nor_gl":
                data = np.stack((255 - data[..., 1], data[..., 0], data[..., 2]), axis=-1)
            return data

    return read


def snow_layer(root, sources, provenance):
    scan = "snow_02"
    folder = root / "relief" / scan
    folder.mkdir(parents=True)
    origin = {"url": f"https://polyhaven.com/a/{scan}", "license": "CC0-1.0", "sha256": {}}
    provenance[scan] = origin
    read = reader(sources, scan, origin)
    dds = sibling("test-material.py")
    dds.write_dds(folder / "albedo.dds", read("Diffuse") / 255)
    normal = read("nor_gl") / 127.5 - 1
    normal[:, :, 1] *= -1
    dds.write_dds(folder / "normal.dds", normal, normal=True)
    orm = read("arm")
    height = read("Displacement")
    if np.ptp(height) == 0:
        raise ValueError("Flat snow mask")
    orm[:, :, 2] = 255 * (height - height.min()) / np.ptp(height)
    sibling("landscape_fringe.py").write_orm(dds, folder / "orm.dds", orm)
    paths = {m: f"relief/{scan}/{m}.dds" for m in ("albedo", "normal", "orm")}
    return dict(paths, tile_m=2.)


def build(sources: Path, textures: Path, pilot: Path, output: Path):
    reference = sibling("megascans_pilot.py")
    old = json.loads((pilot / "materials.json").read_text(encoding="utf-8"))
    originals = {k: old.get(k) for k in SETS}
    unknown = (SETS.keys() & old.keys()) - {name + ".TGA" for name in WALLS}
    if unknown or SETS.keys() & HOLD.keys():
        raise ValueError(f"Conflicting material records: {sorted(unknown | (SETS.keys() & HOLD.keys()))}")
    output.mkdir(parents=True, exist_ok=False)
    root = output / "materials"
    records, provenance = {}, {}
    # Reuse the accepted scale, UV fallback, grass masks and 8K maps of the warm pilot.
    warm = old["NW_NATURE_STEIN_03.TGA"]
    if (warm.get("projection") != {"tile_m": 11.5}
            or warm.get("displacement") != dict(source="alpha", scale_cm=24, center=.5, max_subdiv=8)):
        raise ValueError("Expected the #2857 pilot")
    for name in WALLS:
        record = old[name + ".TGA"]
        for field in ("albedo", "normal", "orm", "projection", "displacement"):
            if record[field] != warm[field]:
                raise ValueError(f"Incompatible pilot field {field} on {name}")
    with Image.open(pilot / warm["orm"]) as orm:
        if orm.size != (8192, 8192):
            raise ValueError("Expected 8K pilot ORM")
    for key, family in SETS.items():
        if family == "warm":
            records[key] = originals[key] or dict(warm, scale=1.)
    provenance["marble_cliff_03"] = dict(url="https://polyhaven.com/a/marble_cliff_03",
                                         license="CC0-1.0", recipe="rock_relief.py #2857")
    snow = snow_layer(root, sources, provenance)
    # The snow and forest bands replace the surface at authored UV edges.
    fringes = {
        "OW_ICEDRAGON_MOUNTAIN_02.TGA": dict(snow, top=[.26, .48]),
        "OW_ICEDRAGON_MOUNTAIN_03.TGA": dict(snow, top=[.25, .48], bottom=[.20, .42]),
        "OW_ICEDRAGON_MOUNTAIN_06.TGA": dict(snow, top=[.23, .42]),
        "NW_NATURE_DARKWOOD_FELS_01.TGA": old["NW_NATURE_STEIN_02.TGA"]["fringe"],
        "NW_NATURE_DARKWOOD_STEIN_04.TGA": old["NW_NATURE_STEIN_04.TGA"]["fringe"],
    }
    for scan, (tile, span, families) in SCANS.items():
        folder = root / "relief" / scan
        folder.mkdir(parents=True)
        origin = {"url": f"https://polyhaven.com/a/{scan}", "license": "CC0-1.0", "sha256": {}}
        provenance[scan] = origin

        read = reader(sources, scan, origin)
        colours = {}
        origin["references"] = {}
        for family, key in families.items():
            path = textures / (key + ".dds")
            origin["references"][family] = [path.name, digest(path)]
            with Image.open(path) as image:
                target = reference.linear(np.asarray(image.convert("RGB"))).mean(axis=(0, 1))
            colours[folder / (family + ".dds")] = target * .75

        write_maps(folder, colours, reference.linear(read("Diffuse")).astype(np.float32),
                   read("arm") / 255, read("Displacement"), read("nor_gl"), tile, span)
        for key, family in SETS.items():
            if family not in families:
                continue
            if key in records:
                raise ValueError(f"Multiple scans for {key}")
            previous = originals[key] or {}
            entry = dict(albedo=f"relief/{scan}/{family}.dds", normal=f"relief/{scan}/normal.dds",
                         orm=f"relief/{scan}/orm.dds", projection=dict(tile_m=2*tile),
                         displacement=dict(source="alpha", scale_cm=span, center=.5, max_subdiv=8),
                         scale=previous.get("scale", 1.))
            if key in fringes:
                entry["fringe"] = fringes[key]
            records[key] = entry
    if records.keys() != SETS.keys():
        raise ValueError(f"Unmapped keys: {sorted(SETS.keys() - records.keys())}")

    def save(path, data):
        path.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8")

    # Copy the referenced pilot layers only. Keep this staging root self-contained.
    def inherit(value):
        if isinstance(value, dict):
            for item in value.values():
                inherit(item)
        elif isinstance(value, str) and value.lower().endswith(".dds"):
            if Path(value).is_absolute() or ".." in Path(value).parts:
                raise ValueError(f"Invalid pilot path {value}")
            dest = root / value
            if not dest.exists():
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(pilot / value, dest)

    inherit(old)
    save(output / "rollback.json", originals)
    save(root / "materials.json", old | records)
    files = {f.relative_to(root).as_posix(): [digest(f), f.stat().st_size]
             for f in root.rglob("*") if f.is_file()}
    save(output / "relief.json", dict(sources=provenance, keys=SETS, retained=HOLD, files=files,
                                      pilot_sha256=digest(pilot / "materials.json")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path)
    parser.add_argument("textures", type=Path, help="Local base content/textures directory")
    parser.add_argument("pilot", type=Path, help="Pilot materials directory for composition")
    parser.add_argument("output", type=Path, help="New staging directory")
    build(**vars(parser.parse_args()))
