"""Frame percentiles and stage costs of perf-forest.bench and perf-trees.bench: python3 forest.py OUT.csv RUN_DIR..."""
import collections
import csv
from pathlib import Path
import sys

STAGES = ("occlusion", "crowns", "materials", "shadows", "shadow_lookup", "gbuffer", "gi", "ssao", "wait", "other")


def stage(label):
    """The stage of a pass. GI and SSAO run on the second queue beside the others."""
    if label == "Async-wait":
        return "wait"
    if label.startswith("GI"):
        return "gi"
    if label.startswith("SSAO"):
        return "ssao"
    if label == "DirectSunLight-VSM":
        return "shadow_lookup"
    if label.startswith("VSM"):
        return "shadows"
    if "HiZ" in label or "Cull" in label or label.startswith("Visibility"):
        return "occlusion"
    if label in ("VisBuffer-Resolve", "VisBuffer-TileClassify"):
        return "materials"
    if label.startswith("VisBuffer"):
        return "crowns"
    return "gbuffer" if label in ("GBuffer", "Grass") else "other"


def percentiles(values):
    values = sorted(values)
    return [values[min(len(values) - 1, int(len(values) * p))] for p in (.5, .95, .99)]


def main():
    with open(sys.argv[1], "w", newline="") as stream:
        out = csv.writer(stream, lineterminator="\n")
        out.writerow(["run", "view", "frames", *(f"{kind}_{p}" for kind in ("frame", "gpu") for p in ("p50", "p95", "p99")),
                      *STAGES])
        for run in map(Path, sys.argv[2:]):
            views = collections.defaultdict(list)
            with open(run / "frameprofile.csv", newline="") as source:
                for row in csv.DictReader(source):
                    if row["segment"].startswith("perf-") and row["outcome"] == "1":
                        views[row["segment"]].append(row)
            passes = collections.defaultdict(collections.Counter)
            with open(run / "frameprofile.csv.gpu.csv", newline="") as source:
                for row in csv.DictReader(source):
                    if row["valid"] == "1":
                        passes[row["attempt"]][stage(row["labels"])] += int(row["gpu_ns"]) / 1e6
            for view, rows in sorted(views.items()):
                begin = [int(row["begin_ns"]) / 1e6 for row in rows]
                numbers = percentiles(b - a for a, b in zip(begin, begin[1:]))
                numbers += percentiles(int(row["gpu_ns"]) / 1e6 for row in rows if int(row["gpu_ns"]) > 0)
                # A mean, not a median: a page of the shadows is redrawn once in several frames
                numbers += [sum(passes[row["attempt"]][name] for row in rows) / len(rows) for name in STAGES]
                out.writerow([run.name, view.removeprefix("perf-"), len(rows), *(f"{n:.2f}" for n in numbers)])


main()
