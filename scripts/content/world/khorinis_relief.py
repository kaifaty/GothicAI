"""Assemble the NEWWORLD relief overlay from the verified regional bake and pilot."""
import argparse
import csv
import hashlib
import json
import shutil
from pathlib import Path
from tempfile import TemporaryDirectory

import relief_shape
import world_manifest
from relief_objects import write_objects
from relief_sets import SETS, map_paths


def checksum(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def build(base, pilot, regional, output):
    manifest = json.loads((regional / "relief.json").read_text())
    source = regional / "materials"
    index = source / "materials.json"
    original = pilot / "materials.json"
    if (manifest["keys"] != SETS or checksum(original) != manifest["pilot_sha256"]
            or checksum(index) != manifest["files"]["materials.json"][0]):
        raise ValueError("Regional index or pilot does not match the bake")

    output.mkdir(parents=True, exist_ok=False)
    landscape = relief_shape.build(base, output)
    selected = landscape & SETS.keys()
    # Include object-only keys when scanning all scene placements for motion.
    with TemporaryDirectory() as temp:
        write_objects(base, "NEWWORLD", Path(temp), set(SETS))
        with (Path(temp) / "NEWWORLD_objects.csv").open(newline="", encoding="utf-8") as file:
            objects = list(csv.DictReader(file))
    selected.update(r["material"] for r in objects
                    if r["static_boulder"] == "1" and r["material"] in SETS)
    unsafe = {r["material"] for r in objects if r["movement_risk"] != "none"} & selected
    if unsafe:
        raise ValueError(f"Check moving copies before staging: {sorted(unsafe)}")

    prior = json.loads(original.read_text())
    records = json.loads(index.read_text())
    rollback = {key: prior.get(key) for key in selected}
    package = prior | {key: records[key] for key in selected}
    root = output / "materials"
    paths = set(map_paths(package))
    for name in sorted(paths):
        dest = root / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / name, dest)
        if [checksum(dest), dest.stat().st_size] != manifest["files"][name]:
            raise ValueError(f"Map does not match the bake: {name}")

    world = Path("worlds/NEWWORLD")
    for cell in world_manifest.cells(base / world):
        dest = output / world / cell.draw
        if not dest.exists():  # Keep the repaired arch.
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(base / world / cell.draw, dest)
    for path, data in [(root / "materials.json", package), (output / "rollback.json", rollback)]:
        path.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    print(f"{len(selected)} rock keys, {len(package)} records, {len(paths)} maps")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("base", type=Path, help="Base content directory")
    cli.add_argument("pilot", type=Path, help="Pilot materials directory")
    cli.add_argument("regional", type=Path, help="Output of world_relief.py")
    cli.add_argument("output", type=Path, help="Fresh content directory")
    build(**vars(cli.parse_args()))
