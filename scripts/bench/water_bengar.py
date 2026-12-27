"""Report whole-water CPU and GPU cost by frame, route segment and contact state."""

import argparse
import csv
import json
import math
from pathlib import Path


def percentile(values, p):
    ordered = sorted(values)
    i = p * (len(ordered) - 1) / 100
    lo = int(i)
    return (ordered[lo] + (ordered[math.ceil(i)] - ordered[lo]) * (i - lo)) / 1e6


# These timers have disjoint ownership. Waves, skin, uploads and wake are
# nested in preparation or simulation and must not be added a second time.
CPU = ("water", "water_contacts", "water_setup", "water_prepare", "water_record")
DETAIL = ("water_visual", "water_foam", "falls_skin", "shore_map", "river_map")
EXPAND = {"Waterfall expand", "Waterfall prefix", "Waterfall scatter"}
REFLECTION = {"Reflections-trace", "Reflections-taa", "Reflections-apply"}


def measure(path, bench=None, *, compute=False, dry=False):
    meta = json.loads((path / "run_meta.json").read_text(encoding="utf-8-sig"))
    if (meta["exit_code"] != 0 or not meta["drawable_verified"]
            or meta["final_drawable"] != "1920x1080"
            or "done" not in (path / "bench.log").read_text().splitlines()
            or "arena failed:" in (path / "bench.log").read_text()):
        raise ValueError(f"{path}: incomplete run or wrong resolution")
    frames = {}
    groups = {}
    with (path / "frameprofile.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            segment = row["segment"]
            if not segment:
                continue
            key = row["attempt"]
            if (key in frames or row["overflow"] != "0"
                    or row["outcome"] != "1" or row["gpu_done"] != "1"):
                raise ValueError(f"{path}: invalid attempt {key}")
            frame = {name: int(row[name]) for name in (
                "begin_ns", "water_ns", "falls_upload_ns", "falls_wait_ns", "falls_bytes"
            )}
            if "water_prepare_ns" in row:
                for zone in CPU + DETAIL:
                    frame[zone + "_ns"] = int(row[zone + "_ns"])
                frame["cpu_ns"] = sum(frame[k + "_ns"] for k in CPU)
                if "water_task_ns" in row:
                    frame["water_task_ns"] = int(row["water_task_ns"])
                for counter in ("water_steps", "water_hits", "water_flying"):
                    frame[counter] = int(row[counter])
            elif compute:
                raise ValueError(f"{path}: missing whole-water counters")
            frame["resident"] = int(row.get("falls_resident_bytes", 0))
            frame["detail"] = int(row.get("falls_detail_mask", 0))
            frame["identity"] = (row["cmd_id"], row["frame"], segment)
            frame["passes"] = {}
            frames[key] = frame
            groups.setdefault(segment, []).append(frame)
    bench = bench or Path(__file__).with_name("water-bengar.bench")
    expected = [s.split()[-1] for s in bench.read_text().splitlines() if s.startswith("perf sample ")]
    if list(groups) != expected:
        raise ValueError(f"{path}: expected segments {expected}, found {list(groups)}")
    with (path / "frameprofile.csv.gpu.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            label = row["labels"]
            if not row["segment"] or not label.startswith(("GWater", "Reflections-", "Waterfall", "RiverSim", "WaterS", "Underwater")):
                continue
            frame = frames[row["attempt"]]
            if (frame["identity"] != (row["cmd_id"], row["frame"], row["segment"])
                    or row["valid"] != "1" or label in frame["passes"]):
                raise ValueError(f"{path}: inconsistent GPU pass {row}")
            frame["passes"][label] = int(row["gpu_ns"])
    for segment, samples in groups.items():
        duration = samples[-1]["begin_ns"] - samples[0]["begin_ns"]
        if duration < 1_000_000_000:
            raise ValueError(f"{path}: incomplete samples in {segment}")
        for r in samples:
            passes = r["passes"].keys()
            if dry:
                if "GWater-clear" not in passes or "GWater" in passes:
                    raise ValueError(f"{path}: diagnostic control drew water")
                continue
            if "GWater" not in passes:
                raise ValueError(f"{path}: missing GWater in {r['identity']}")
            if "cpu_ns" not in r:
                continue  # Historical CSVs only recorded the physics subset.
            required = REFLECTION.copy()
            if "Reflections-reduce" not in passes:
                required.update(("Reflections-mip", "Reflections-mip2"))
            if compute and r["detail"]:
                required.update(EXPAND)
            if EXPAND & passes:
                required.update(EXPAND)
            if "Waterfall streams" in passes:
                required.update(("Waterfall spray", "Waterfall detail", "Waterfall resolve"))
            if required - passes:
                raise ValueError(f"{path}: missing {required - passes} in {r['identity']}")
    return groups


def selections(groups):
    yield from groups.items()
    for name in ("active", "hit", "two_steps"):
        if name != "two_steps" and ("contact" not in groups or "water_hits" not in groups["contact"][0]):
            continue
        def matches(r):
            if name == "two_steps":
                return r.get("water_steps") == 2
            return r.get("water_hits", 0) > 0 or (name == "active" and r.get("water_flying", 0) > 0)
        source = groups.values() if name == "two_steps" else (groups["contact"],)
        rows = [r for samples in source for r in samples if matches(r)]
        if rows:
            yield name, rows
        elif name != "two_steps":
            raise ValueError(f"contact scenario has no {name} frames")


def report(path, bench, compute):
    groups = measure(path, bench, compute=compute)
    complete = "cpu_ns" in next(iter(groups.values()))[0]
    print(path, "whole water" if complete else "legacy physics only")
    print("segment frames cpu_p50 cpu_p95 cpu_p99 cpu_max gpu_p50 gpu_p95 gpu_p99 gpu_max "
          "frame_p99 frame_max fps task_sum_p95 upload_max wait_max transfer_max_MiB resident_max_MiB detail_masks")
    for segment, samples in selections(groups):
        gpu = [sum(r["passes"].values()) for r in samples]
        cpu = [r["cpu_ns" if complete else "water_ns"] for r in samples]
        values = [percentile(series, p) for series in (cpu, gpu) for p in (50, 95, 99, 100)]
        if segment in groups:
            dt = [b["begin_ns"] - a["begin_ns"] for a, b in zip(samples, samples[1:])]
            values.extend((percentile(dt, 99), max(dt) / 1e6, len(dt) * 1e9 / sum(dt)))
        else:
            values.extend((math.nan, math.nan, math.nan))  # Non-consecutive frames.
        # Worker time overlaps the step and includes tasks run by the caller.
        values.append(percentile([r["water_task_ns"] for r in samples], 95)
                      if "water_task_ns" in samples[0] else math.nan)
        values.extend(max(r[key] for r in samples) / 1e6 for key in ("falls_upload_ns", "falls_wait_ns"))
        values.extend(max(r[key] for r in samples) / 2**20 for key in ("falls_bytes", "resident"))
        print(segment, len(samples), *(f"{v:.4f}" for v in values), sorted({r["detail"] for r in samples}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bench", type=Path, help="Scenario used to collect the named segments")
    parser.add_argument("--compute", action="store_true", help="Require the GPU particle passes")
    parser.add_argument("runs", type=Path, nargs="+")
    args = parser.parse_args()
    for run in args.runs:
        report(run, args.bench, args.compute)
