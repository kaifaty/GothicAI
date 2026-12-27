"""Compare two opposite-order 4K Vulkan runs. Print Markdown with equal weights per scene and run."""

import argparse
import csv
import json
from collections import Counter, defaultdict
from pathlib import Path
from statistics import fmean, median, quantiles


SCENES = ("ship", "forest", "market", "torch")
ENGINE = ("taa", "taau", "half")
NVIDIA = ("dlaa", "dlss", "perf")
INPUT = {"taa": "3840x2160", "dlaa": "3840x2160", "taau": "2560x1440",
         "dlss": "2560x1440", "half": "1920x1080", "perf": "1920x1080"}
WAIT = "Swapchain-wait"


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["segment"].startswith("aa/"):
                yield row


def check_run(path, mode):
    meta = json.loads((path / "run_meta.json").read_text(encoding="utf-8-sig"))
    if (not meta["bench_done"] or meta["final_drawable"] != "3840x2160" or meta["timed_out"]
            or not meta["drawable_verified"] or meta["oom_detected"] or meta["exit_code"] != 0):
        raise ValueError(f"{path}: incomplete run or wrong output size")
    log = (path / "log.txt").read_text(encoding="utf-8", errors="replace")
    if mode == "taa":
        expected = "render: upscale = off, render scale = 1.000000"
        required = {"TAA"}
    else:
        backend = "dlss" if mode in NVIDIA else "taau"
        expected = f"render: temporal upscale ({backend}) {INPUT[mode]} -> 3840x2160"
        required = ({"Upscale-motion", "Upscale-temporal", "Upscale-NGX", "Upscale-restore"}
                    if mode in NVIDIA else {"TAAU-foliage", "TAAU-prepare", "TAAU"})
    checks = [expected, "render: taa = 1,", "ray query = 1,", "gi = 1,", "reflections = rt ",
              "render: vsm = 0", "motion blur = on (strength 1.000000)"]
    if mode in NVIDIA:
        name = {"dlaa": "dlaa", "dlss": "quality", "perf": "performance"}[mode]
        checks.extend([f"dlss: {name}, ", "-> 3840x2160, preset = 11,"])
    for check in checks:
        if check not in log:
            raise ValueError(f"{path}: missing {check}")
    errors = ("render: dynamic scale ", "no DLSS in this build", "render: unsupported DLSS mode",
              "dlss: no mode for", "dlss: create:", "dlss: evaluate:")
    if any(error in log for error in errors):
        raise ValueError(f"{path}: expected fixed {expected}")

    return required


def measure(path, mode):
    required = check_run(path, mode)
    passes = defaultdict(Counter)
    marker_end = {}
    for row in rows(path / "frameprofile.csv.gpu.csv"):
        label = row["labels"]
        if label == WAIT or label.startswith(("TAA", "Upscale-")):
            if row["valid"] != "1" or row["queue"] != "graphics":
                raise ValueError(f"{path}: invalid pass {row}")
            key = row["segment"], row["attempt"]
            if not row["begin_ns"] or label in passes[key]:
                raise ValueError(f"{path}: missing offset or duplicate {label} on {key}")
            duration = int(row["gpu_ns"])
            passes[key][label] = duration
            marker_end[key] = max(marker_end.get(key, 0), int(row["begin_ns"]) + duration)

    samples = {}
    previous = None
    for row in rows(path / "frameprofile.csv"):
        segment, attempt = row["segment"], row["attempt"]
        if row["overflow"] != "0" or row["outcome"] not in ("1", "2"):
            raise ValueError(f"{path}: invalid attempt {attempt} in {segment}")
        if row["gpu_done"] == "1" and row["outcome"] != "1":
            raise ValueError(f"{path}: ambiguous GPU span on attempt {attempt}")
        if row["outcome"] == "2":  # Fence polls contribute time, never a new frame.
            continue
        scene = segment[3:]
        if scene != previous:
            if scene in samples:
                raise ValueError(f"{path}: repeated segment {segment}")
            samples[scene] = ([], [], [])
            previous = scene
        recon, gpu, starts = samples[scene]
        starts.append(int(row["begin_ns"]))
        if row["gpu_done"] != "1":
            continue
        markers = passes.pop((segment, attempt), {})
        missing = (required | {WAIT}) - markers.keys()
        if missing:
            raise ValueError(f"{path}: missing {missing} on attempt {attempt}")
        # Vulkan rounds the offset and duration separately.
        if marker_end[segment, attempt] > int(row["gpu_ns"]) + 1:
            raise ValueError(f"{path}: marker outside GPU span on attempt {attempt}")
        gpu.append(int(row["gpu_ns"]) - markers.pop(WAIT))
        recon.append(sum(markers.values()))
    if tuple(samples) != SCENES:
        raise ValueError(f"{path}: expected {SCENES}, found {tuple(samples)}")

    result = {}
    for scene, (recon, gpu, starts) in samples.items():
        intervals = [b - a for a, b in zip(starts, starts[1:])]
        if len(gpu) < 2 or min(gpu) <= 0 or min(recon) <= 0 or len(intervals) < 2 or min(intervals) <= 0:
            raise ValueError(f"{path}: incomplete timing for {scene}")
        metrics = []
        for values in (recon, gpu, intervals):
            metrics.extend((median(values) / 1e6, quantiles(values, n=20, method="inclusive")[-1] / 1e6))
        for values in (gpu, intervals):
            metrics.append(100 * fmean(ns * 120 > 1_000_000_000 for ns in values))
        result[scene] = (len(gpu), len(starts), metrics)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    root = parser.parse_args().root
    runs = {(m, r): measure(root / (r + m), m) for m in INPUT for r in "ab"}
    print("Equal-weight means of per-run, per-scene statistics. Budget = 1000/120 ms. "
          "Intervals span consecutive submitted frame starts. GPU excludes Swapchain-wait.\n")
    clocks = []
    for mode in INPUT:
        for run in "ab":
            with (root / (run + mode) / "nvidia-smi.csv").open(encoding="utf-8-sig") as f:
                rows = csv.DictReader(f, skipinitialspace=True)
                samples = [int(r["clocks.current.sm [MHz]"]) for r in rows]
            clocks.append(median(samples))
    print(f"SM clock, range of run medians including warm-up: {min(clocks):g}-{max(clocks):g} MHz.\n")
    print("|Scene|Mode|GPU / submitted a, b|Recon P50/P95 ms|GPU P50/P95 ms|Interval P50/P95 ms|"
          "GPU > budget %|Intervals > budget %|GPU P50 a/b ms|Spread P50 recon/GPU/interval, GPU P95 ms|"
          "Nearest counterpart (GPU P50 gap ms)|")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for scene in (*SCENES, "all"):
        windows = SCENES if scene == "all" else (scene,)
        means, repeats, counts = {}, {}, {}
        for mode in INPUT:
            groups = [[runs[mode, r][s] for s in windows] for r in "ab"]
            counts[mode] = ", ".join(f"{sum(g for g, _, _ in group)}/{sum(n for _, n, _ in group)}"
                                     for group in groups)
            repeats[mode] = [list(map(fmean, zip(*(v for _, _, v in group)))) for group in groups]
            means[mode] = list(map(fmean, zip(*repeats[mode])))
        for mode, metrics in means.items():
            if mode in ("taa", "dlaa"):
                peers = ("dlaa",) if mode == "taa" else ("taa",)
            else:
                peers = NVIDIA[1:] if mode in ENGINE else ENGINE[1:]
            gap, nearest = min((abs(metrics[2] - means[p][2]), p) for p in peers)
            a, b = repeats[mode]
            spread = "/".join(f"{abs(a[i] - b[i]):.3f}" for i in (0, 2, 4, 3))
            pairs = "|".join(f"{x:.3f}/{y:.3f}" for x, y in zip(metrics[:6:2], metrics[1:6:2]))
            print(f"|{scene}|{mode}|{counts[mode]}|{pairs}|{metrics[6]:.2f}|{metrics[7]:.2f}|"
                  f"{a[2]:.3f}/{b[2]:.3f}|{spread}|{nearest} ({gap:.3f})|")


if __name__ == "__main__":
    main()
