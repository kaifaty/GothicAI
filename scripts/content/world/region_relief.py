"""Stage the three-world relief bake on a separate snapshot of installed content."""
import argparse
import csv
import json
import shutil
from pathlib import Path
from tempfile import TemporaryDirectory

import relief_shape
from khorinis_relief import checksum
from relief_objects import write_objects
from relief_sets import SETS, map_paths


def build(base, installed, regional, output):
    if any(output.resolve().is_relative_to(root.resolve()) for root in (base, installed, regional)):
        raise ValueError("Output must be outside the input directories")
    source = regional / "materials"
    index = source / "materials.json"
    manifest = json.loads((regional / "relief.json").read_text())
    records = json.loads(index.read_text())
    prior = json.loads((installed / "materials/materials.json").read_text())
    if (manifest["keys"] != SETS or checksum(index) != manifest["files"]["materials.json"][0]
            or records.keys() - prior.keys() != SETS.keys()
            or any(records[k] != prior[k] for k in records.keys() & prior.keys())):
        raise ValueError("Regional index or installed materials conflict with the bake")

    with TemporaryDirectory() as temp:
        for world in ("NEWWORLD", "OLDWORLD", "ADDONWORLD"):
            write_objects(base, world, Path(temp), set(SETS))
            with (Path(temp) / f"{world}_objects.csv").open(newline="", encoding="utf-8") as file:
                unsafe = {r["material"] for r in csv.DictReader(file)
                          if r["movement_risk"] != "none"} & SETS.keys()
            if unsafe:
                raise ValueError(f"{world} has moving copies: {sorted(unsafe)}")

    arch = Path("worlds/NEWWORLD/chunks/4_-1.glb")
    if (installed / arch).exists():
        raise ValueError("Installed arch already modified")
    shutil.copytree(installed, output, ignore=shutil.ignore_patterns("bakeoff", ".DS_Store", "._*"))
    with TemporaryDirectory() as temp:
        relief_shape.build(base, Path(temp))
        (output / arch).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(Path(temp) / arch, output / arch)

    root = output / "materials"
    # Retain the original snow slopes until the streaks are resolved in #3140.
    held = {key for key, palette in SETS.items() if palette == "ice"}
    records = {key: value for key, value in records.items() if key not in held}
    paths = set(map_paths(records))
    for name in sorted(paths):
        dest = root / name
        if not dest.exists():
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / name, dest)
        if [checksum(dest), dest.stat().st_size] != manifest["files"][name]:
            raise ValueError(f"Map does not match the bake: {name}")
    package = prior | records
    (root / "materials.json").write_text(json.dumps(package, sort_keys=True, indent=2) + "\n",
                                         encoding="utf-8")
    print(f"{len(package) - len(prior)} rock keys, {len(package)} records, {len(paths)} regional maps")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("base", type=Path, help="Base content directory")
    cli.add_argument("installed", type=Path, help="Installed content snapshot")
    cli.add_argument("regional", type=Path, help="Output of world_relief.py")
    cli.add_argument("output", type=Path, help="Fresh content directory outside the inputs")
    build(**vars(cli.parse_args()))
