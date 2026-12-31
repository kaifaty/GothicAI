"""Medians of each view of scripts/bench/light-turn.bench: python3 turn.py OUT.csv RUN_DIR..."""
import collections
import csv
from pathlib import Path
import statistics
import sys

PASSES = {"ssao": ("SSAO",), "gi": ("GI",), "clouds": ("Clouds",), "wait": ("Async-wait",)}
COUNTS = ("live", "integrated", "traced")


def frames(run):
    """(row, next row, passes) of the submitted frames, pairs within one view only."""
    with open(run / "frameprofile.csv", newline="") as stream:
        rows = [row for row in csv.DictReader(stream)
                if row["segment"].startswith("perf-turn") and row["outcome"] == "1"]
    passes = collections.defaultdict(list)
    path = run / "frameprofile.csv.gpu.csv"
    if path.exists():
        with open(path, newline="") as stream:
            for row in csv.DictReader(stream):
                if row["valid"] == "1" and row["begin_ns"]:
                    passes[row["attempt"]].append(row)
    for left, right in zip(rows, rows[1:]):
        if left["segment"] == right["segment"]:
            yield left, right, passes[left["attempt"]]


def summary(run):
    views = collections.defaultdict(lambda: collections.defaultdict(list))
    for left, right, passes in frames(run):
        view = views[left["segment"]]
        view["frame"].append((int(right["begin_ns"]) - int(left["begin_ns"])) / 1e6)
        if int(left["gpu_ns"]) > 0:
            view["gpu"].append(int(left["gpu_ns"]) / 1e6)
        for name in COUNTS:
            view["probes_" + name].append(int(left["gi_probes_" + name]))
        for name, prefixes in PASSES.items():
            view[name].append(sum(int(p["gpu_ns"]) for p in passes if p["labels"].startswith(prefixes)) / 1e6)
        second = [(int(p["begin_ns"]), int(p["gpu_ns"])) for p in passes if p["queue"] == "async"]
        wait = [int(p["begin_ns"]) for p in passes if p["labels"] == "Async-wait"]
        if second and wait:
            start = min(begin for begin, _ in second)
            view["span"].append((max(begin + length for begin, length in second) - start) / 1e6)
            view["alongside"].append((wait[0] - start) / 1e6)
    return views


def main():
    names = ["frame", "gpu", "span", "alongside", *PASSES, *("probes_" + name for name in COUNTS)]
    with open(sys.argv[1], "w", newline="") as stream:
        out = csv.writer(stream, lineterminator="\n")
        out.writerow(["run", "view", "frames", "gpu_p95", "gpu_max", *names])
        for run in map(Path, sys.argv[2:]):
            for segment, view in sorted(summary(run).items()):
                gpu = sorted(view["gpu"])
                out.writerow([run.name, segment.removeprefix("perf-turn-"), len(view["frame"]),
                              f"{gpu[int(len(gpu) * .95)]:.3f}", f"{gpu[-1]:.3f}",
                              *(f"{statistics.median(view[name]):.3f}".rstrip("0").rstrip(".") if view[name] else ""
                                for name in names)])


main()
