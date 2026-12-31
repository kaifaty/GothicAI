"""Frame budget of runs with JIVAT_FRAME_PROFILE: python3 frame120.py OUT.csv RUN_DIR... from the root of the repository."""
from concurrent.futures import ProcessPoolExecutor
import csv
import json
from pathlib import Path
import statistics
import sys

sys.path.insert(0, "scripts")
from perf_report import percentile, samples_from_profile  # noqa: E402

BUDGET_MS = 1000 / 120
STAGES = ("gi", "shadows", "gbuffer", "lights", "culling", "reflections", "ssao", "sun_lookup", "async_wait", "swapchain_wait")
COLUMNS = ("run", "view", "frames", "frame_p50", "frame_p95", "frame_p99", "frame_max", "frame_max_with_bench", "over_pct",
           "cpu_p50", "cpu_p99", "gpu_p50", "gpu_p99", "cpu_waits", *STAGES, "ram_mib", "vram_mib")


def stage(label):
    """The stage of a pass. GI and SSAO run on the second queue beside the others."""
    exact = {"Async-wait": "async_wait", "Swapchain-wait": "swapchain_wait", "DirectSunLight-VSM": "sun_lookup",
             "Point lights": "lights", "GBuffer": "gbuffer"}
    if label in exact:
        return exact[label]
    if label.startswith("GI"):
        return "gi"
    if label.startswith("SSAO"):
        return "ssao"
    if label.startswith("VSM"):
        return "shadows"
    if "eflection" in label or label.startswith("SurfaceRefl"):
        return "reflections"
    if "HiZ" in label or "Cull" in label or label.startswith("Visibility"):
        return "culling"
    return None


def rows_of(run):
    run = Path(run)
    meta = json.loads((run / "run_meta.json").read_text(encoding="utf-8-sig"))
    samples, warnings = samples_from_profile(run / "frameprofile.csv")
    if warnings:
        raise SystemExit("\n".join(warnings))
    result = []
    for (place, view), rows in sorted(samples.items()):
        # Every ten seconds the bench writes its heartbeat file for some 8 ms inside one frame. It is not the game
        game = [row for row in rows if row["zones"].get("bench", 0) < 1]
        frame = [row["frame_ms"] for row in rows]
        waits = [row["zones"].get("fence_poll", 0) + row["zones"].get("limiter", 0) for row in rows]
        cpu = [row["cpu_ms"] - wait for row, wait in zip(rows, waits)]
        gpu = [row["gpu_ms"] for row in rows if row["gpu_ms"] is not None]
        stages = dict.fromkeys(STAGES, 0)
        for row in rows:
            for label, value in (row.get("gpu_passes") or {}).items():
                if stage(label):
                    stages[stage(label)] += value / len(rows)
        numbers = [percentile(frame, .5), percentile(frame, .95), percentile(frame, .99), max(row["frame_ms"] for row in game),
                   max(frame), 100 * sum(value > BUDGET_MS for value in frame) / len(frame), percentile(cpu, .5),
                   percentile(cpu, .99), percentile(gpu, .5), percentile(gpu, .99), statistics.fmean(waits), *stages.values()]
        result.append([run.name, f"{place}/{view}", len(rows), *(f"{value:.2f}" for value in numbers),
                       meta["peak_working_set_bytes"] // 2**20, meta["nvidia_smi_peak_used_mib"]])
    return result


if __name__ == "__main__":
    with open(sys.argv[1], "w", newline="") as stream, ProcessPoolExecutor() as pool:
        out = csv.writer(stream, lineterminator="\n")
        out.writerow(COLUMNS)
        for lines in pool.map(rows_of, sys.argv[2:]):
            out.writerows(lines)
