"""Reproduce the assigned/free decomposition in docs/society-sim.md (#3028)."""

import argparse
import csv
import hashlib
import subprocess
from pathlib import Path

from society_factor_report import summarize
from society_village import comparable, village
from society_worldgen import encode


def variants(seed):
    assigned = village(seed, False, "full")
    free = village(seed, True, "full")
    if comparable(assigned) != comparable(free):
        raise ValueError(f"unpaired village inputs for {seed}")
    source = assigned["world.json"]["npcs"]
    rules = assigned["config.json"]["social"]
    changed = [i for i, npc in enumerate(free["world.json"]["npcs"])
               if npc["routine"] != source[i]["routine"]]
    if changed != list(range(11)) or rules["merchant_ids"] != [source[i]["id"] for i in (6, 7)]:
        raise ValueError("unexpected assignment layout")

    yield "assigned", assigned
    yield "free", free
    for name in ("field", "seller", "square", "service", "low_pay", "seller_square"):
        files = village(seed, True, "full")
        world = files["world.json"]
        social = files["config.json"]["social"]
        slots = ()
        if name == "field":
            slots = range(6)
        if name in ("seller", "seller_square"):
            social["merchant_ids"] = rules["merchant_ids"]
        if name in ("square", "seller_square"):
            slots = (6, 7)
        if name in ("service", "low_pay"):
            slots = (8, 9, 10)
            social["guild_roles"] = rules["guild_roles"]
            if name == "low_pay":
                social["default_shift_pay"] = 1
        for i in slots:
            world["npcs"][i]["routine"] = source[i]["routine"]
        del world["data_fingerprint"]
        world["data_fingerprint"] = hashlib.sha256(encode(world).encode()).hexdigest()
        yield name, files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    with (args.out / "daily.csv").open("w", newline="") as stream:
        run(args.runner.resolve(), args.out, stream)


def run(runner, root, stream):
    writer = None
    for seed in (1, 41, 73, 101, 102, 103):
        for name, files in variants(seed):
            folder = root / str(seed) / name
            folder.mkdir(parents=True)
            for filename, value in files.items():
                (folder / filename).write_text(encode(value), encoding="utf-8")
            print(seed, name, flush=True)
            subprocess.run([runner, "--world", folder / "world.json", "--config",
                            folder / "config.json", "--policy", "teacher", "--seed", str(seed),
                            "--days", "365", "--summary-only", "--flows", "--access", "--out", folder],
                           check=True)
            for day in summarize(folder):
                row = dict(seed=seed, variant=name, **day)
                if writer is None:
                    writer = csv.DictWriter(stream, fieldnames=row, lineterminator="\n")
                    writer.writeheader()
                writer.writerow(row)
            stream.flush()


if __name__ == "__main__":
    main()
