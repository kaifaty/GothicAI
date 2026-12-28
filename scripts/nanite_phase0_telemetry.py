#!/usr/bin/env python3
"""Summarize Phase 0 1440p GPU pass and VRAM telemetry for Nanite Virtual Geometry.

Parses frameprofile.csv, frameprofile.csv.gpu.csv (or frameprofile.gpu.csv),
optional perf.csv, log.txt / game.log / bench.log, optional streaming.csv /
events.jsonl, optional nvidia-smi.csv, and optional run_meta.json.
"""

import argparse
import csv
import json
import math
from pathlib import Path
import re
import statistics
import sys


EXPECTED_DEFAULT_RESOLUTION = "2560x1440"
PHASE0_TARGET_FPS = 120.0
PHASE0_TARGET_FRAME_MS = 8.33

# Category ordering for Phase 0 reporting tables.
CATEGORY_ORDER = (
    "Visibility#0",
    "Visibility#1",
    "HiZ",
    "GBuffer",
    "VSM",
    "RT-TLAS",
    "GI",
    "Other/Post",
)

PROFILE_METADATA_COLUMNS = {
    "attempt",
    "cmd_id",
    "dt",
    "segment",
    "frame",
    "begin_ns",
    "observer_ns",
    "end_ns",
    "outcome",
    "flags",
    "overflow",
    "gpu_ns",
    "gpu_done",
    "gpu_buffers",
    "triangles",
    "geometry_done",
    "drawable_width",
    "drawable_height",
    "width",
    "height",
}

AMOUNT_KEYS = (
    "main_clusters",
    "main_meshlets",
    "rt_tlas_builds",
    "rt_dirty_slots",
    "gi_probes_live",
    "gi_probes_traced",
    "mesh_level0",
    "mesh_level1",
    "mesh_level2",
    "mesh_level3",
    "mesh_level4",
    "mesh_impostors",
)

LOD_ABALATION_CONFOUND_NOTE = (
    "JIVAT_CLUSTER_LOD=0 disables .wcb/.clod hierarchy loading "
    "(CookedChunkSource::readHierarchy=false), changing both selectClusterLodCut "
    "and the V_HiZ workload inside Visibility#0. Under 0 render edits, "
    "Delta Visibility#0 is a paired visibility/hierarchy ablation rather than "
    "an isolated cluster_lod_cut-only GPU timer."
)

OOM_PATTERNS = (
    re.compile(r"VK_ERROR_OUT_OF_DEVICE_MEMORY", re.IGNORECASE),
    re.compile(r"VK_ERROR_OUT_OF_HOST_MEMORY", re.IGNORECASE),
    re.compile(r"OutOfDeviceMemory", re.IGNORECASE),
    re.compile(r"OutOfHostMemory", re.IGNORECASE),
    re.compile(r"\bout of (?:device |video |gpu )?memory\b", re.IGNORECASE),
    re.compile(r"std::bad_alloc", re.IGNORECASE),
)


def percentile(values, fraction):
    """Linear interpolation at (n - 1) * fraction, matching scripts/perf_report.py."""
    ordered = sorted(values)
    if not ordered:
        return None
    position = (len(ordered) - 1) * fraction
    low = math.floor(position)
    high = math.ceil(position)
    return ordered[low] + (ordered[high] - ordered[low]) * (position - low)


def describe(values):
    """Return mean, p50, p95, p99, max for a non-empty list, else None."""
    if not values:
        return None
    return {
        "mean": statistics.fmean(values),
        "p50": percentile(values, 0.50),
        "p95": percentile(values, 0.95),
        "p99": percentile(values, 0.99),
        "max": max(values),
    }


def parse_optional_float(text):
    """Parse float or return None for [N/A], [Not Supported], empty, or non-finite."""
    if text is None:
        return None
    stripped = str(text).strip()
    if not stripped:
        return None
    try:
        value = float(stripped)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def parse_int_field(raw, field_name, path, line_no, default=None):
    value = raw.get(field_name)
    if value is None or value == "":
        if default is not None:
            return default
        raise ValueError(f"{path}:{line_no}: missing integer field {field_name!r}")
    try:
        return int(value)
    except (TypeError, ValueError) as exc:
        raise ValueError(f"{path}:{line_no}: invalid integer field {field_name!r}: {value!r}") from exc


def _classify_single_label(label):
    if label == "Visibility#0":
        return "Visibility#0"
    if label == "Visibility#1":
        return "Visibility#1"
    if label.startswith("Visibility"):
        return "Other/Post"
    if label.startswith("HiZ-"):
        return "HiZ"
    if label in {"GBuffer", "GBuffer-Objects", "GBuffer-Landscape", "GBuffer-Impostors"}:
        return "GBuffer"
    if (
        label in {"VSM-pages", "VSM-pages-epipolar", "VSM-pages-alloc", "VSM-visibility", "VSM-rendering", "VSM-frame-stats", "VSM-dbg"}
        or label.startswith("VSM-pages")
        or label.startswith("ShadowMap")
    ):
        return "VSM"
    if label == "RT-TLAS":
        return "RT-TLAS"
    if label.startswith("GI-") or label in {"Surfels", "LightsTree"}:
        return "GI"
    return "Other/Post"


def classify_gpu_pass_label(label):
    """Map a normalized GPU pass label (including Visibility#0/#1) to Phase 0 category."""
    if " | " not in label:
        return _classify_single_label(label)
    parts = [p.strip() for p in label.split(" | ") if p.strip()]
    if not parts:
        return "Other/Post"
    cats = {_classify_single_label(p) for p in parts}
    if len(cats) == 1:
        return next(iter(cats))
    if "GBuffer" in cats:
        return "GBuffer"
    return "Other/Post"


def read_frame_profile(path):
    """Parse frameprofile.csv and validate attempt ordering and overflow == 0."""
    path = Path(path)
    if not path.exists():
        raise ValueError(f"{path}: missing frameprofile.csv")
    with path.open(newline="", encoding="utf-8", errors="replace") as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames or []
        required = {"begin_ns", "end_ns", "segment", "outcome"}
        if not required.issubset(fields):
            raise ValueError(f"{path}: missing columns: {', '.join(sorted(required - set(fields)))}")
        rows = []
        previous_begin = None
        for line_no, raw in enumerate(reader, 2):
            row = {}
            for name, value in raw.items():
                if name is None:
                    continue
                if name == "segment":
                    row[name] = value or ""
                else:
                    try:
                        row[name] = int(value) if value != "" else 0
                    except (TypeError, ValueError) as exc:
                        raise ValueError(f"{path}:{line_no}: invalid numeric field {name!r}: {value!r}") from exc
            if row["begin_ns"] < 0 or row["end_ns"] < row["begin_ns"]:
                raise ValueError(f"{path}:{line_no}: invalid attempt timestamps")
            if previous_begin is not None and row["begin_ns"] < previous_begin:
                raise ValueError(f"{path}:{line_no}: attempt timestamps went backwards")
            previous_begin = row["begin_ns"]
            overflow = row.get("overflow", 0)
            if overflow != 0:
                raise ValueError(f"{path}:{line_no}: profiler overflow {overflow}; recording is truncated")
            rows.append(row)
    return rows, fields


def find_gpu_passes_path(profile_path, run_dir):
    candidates = [
        Path(str(profile_path) + ".gpu.csv"),
        run_dir / "frameprofile.csv.gpu.csv",
        run_dir / "frameprofile.gpu.csv",
    ]
    for candidate in candidates:
        if candidate.exists():
            return candidate
    return None


def _split_labels(raw_labels):
    """Normalize a label cell; keeps single markers intact and handles empty labels."""
    text = (raw_labels or "").strip()
    return text if text else "unlabelled"


def read_gpu_passes(path):
    """Parse .gpu.csv preserving chronological Visibility#0 / Visibility#1 per attempt key.

    Groups rows by (attempt, cmd_id, segment, frame), assigns Visibility#0 / Visibility#1
    in chronological (encoder, row_index) order across ALL rows of the key BEFORE filtering
    valid == 1, counts valid vs invalid rows separately, and sums multiple dispatches/encoders
    with the same normalized label within each (attempt, cmd_id, segment, frame).
    """
    path = Path(path)
    if not path.exists():
        raise ValueError(f"{path}: missing GPU passes sidecar")
    with path.open(newline="", encoding="utf-8", errors="replace") as stream:
        reader = csv.DictReader(stream)
        fields = set(reader.fieldnames or [])
        required = {"attempt", "labels", "gpu_ns", "valid"}
        if not required.issubset(fields):
            raise ValueError(f"{path}: missing required GPU pass columns: {', '.join(sorted(required - fields))}")
        has_cmd_id = "cmd_id" in fields
        has_segment = "segment" in fields
        has_frame = "frame" in fields
        has_encoder = "encoder" in fields

        grouped_rows = {}
        total_rows = 0
        for row_idx, raw in enumerate(reader):
            line_no = row_idx + 2
            total_rows += 1
            attempt = parse_int_field(raw, "attempt", path, line_no)
            cmd_id = parse_int_field(raw, "cmd_id", path, line_no, default=0) if has_cmd_id else None
            segment = (raw.get("segment") or "") if has_segment else None
            frame = parse_int_field(raw, "frame", path, line_no, default=0) if has_frame else None
            encoder = parse_int_field(raw, "encoder", path, line_no, default=row_idx) if has_encoder else row_idx
            gpu_ns = parse_int_field(raw, "gpu_ns", path, line_no)
            valid = parse_int_field(raw, "valid", path, line_no)
            label = _split_labels(raw.get("labels"))
            key = (attempt, cmd_id, segment, frame)
            grouped_rows.setdefault(key, []).append((encoder, row_idx, label, gpu_ns, valid))

    valid_rows = 0
    invalid_rows = 0
    by_key = {}
    by_attempt = {}

    for key, entries in grouped_rows.items():
        entries.sort(key=lambda item: (item[0], item[1]))
        vis_occ = 0
        pass_sums_ns = {}
        key_valid = 0
        key_invalid = 0
        for _, _, label, gpu_ns, valid in entries:
            if label == "Visibility":
                norm_label = f"Visibility#{vis_occ}"
                vis_occ += 1
            else:
                norm_label = label
            if valid == 1 and gpu_ns >= 0:
                valid_rows += 1
                key_valid += 1
                pass_sums_ns[norm_label] = pass_sums_ns.get(norm_label, 0) + gpu_ns
            else:
                invalid_rows += 1
                key_invalid += 1
        pass_sums_ms = {lbl: ns / 1e6 for lbl, ns in pass_sums_ns.items()}
        entry_info = {
            "passes_ms": pass_sums_ms,
            "valid_rows": key_valid,
            "invalid_rows": key_invalid,
        }
        by_key[key] = entry_info
        by_attempt.setdefault(key[0], []).append((key, entry_info))

    return {
        "path": str(path),
        "total_rows": total_rows,
        "valid_rows": valid_rows,
        "invalid_rows": invalid_rows,
        "has_cmd_id": has_cmd_id,
        "has_segment": has_segment,
        "has_frame": has_frame,
        "by_key": by_key,
        "by_attempt": by_attempt,
    }


def _lookup_gpu_pass_entry(gpu_data, attempt_row, default_idx):
    """Match a frameprofile.csv row to its .gpu.csv (attempt, cmd_id, segment, frame) entry."""
    attempt = attempt_row.get("attempt", default_idx)
    cmd_id = attempt_row.get("cmd_id", 0) if gpu_data["has_cmd_id"] else None
    segment = attempt_row.get("segment", "") if gpu_data["has_segment"] else None
    frame = attempt_row.get("frame", 0) if gpu_data["has_frame"] else None
    key = (attempt, cmd_id, segment, frame)
    entry = gpu_data["by_key"].get(key)
    if entry is not None:
        return entry
    # Fallback by attempt if synthetic sidecar omitted cmd_id/segment/frame matching.
    candidates = gpu_data["by_attempt"].get(attempt, [])
    if len(candidates) == 1:
        _, info = candidates[0]
        if (segment is None or candidates[0][0][2] in (None, segment)):
            return info
    return None


def _summarize_gpu_pass_frames(frame_pass_maps):
    """Compute per-category and per-raw-label stats from per-attempt summed pass maps."""
    total_frames = len(frame_pass_maps)
    raw_labels = sorted({label for pmap in frame_pass_maps for label in pmap})
    raw_passes = {}
    for label in raw_labels:
        active_vals = [pmap[label] for pmap in frame_pass_maps if label in pmap]
        all_vals = [pmap.get(label, 0.0) for pmap in frame_pass_maps]
        raw_passes[label] = {
            "active_frames": len(active_vals),
            "total_frames": total_frames,
            "occurrence_rate": (len(active_vals) / total_frames) if total_frames else 0.0,
            "conditional": describe(active_vals),
            "unconditional": describe(all_vals) if total_frames else None,
        }

    # Sum raw passes per category within each attempt BEFORE computing cross-frame percentiles.
    per_attempt_cats = []
    for pmap in frame_pass_maps:
        cat_totals = {}
        for label, ms in pmap.items():
            cat = classify_gpu_pass_label(label)
            cat_totals[cat] = cat_totals.get(cat, 0.0) + ms
        per_attempt_cats.append(cat_totals)

    categories = {}
    for cat in CATEGORY_ORDER:
        active_vals = [ct[cat] for ct in per_attempt_cats if cat in ct]
        all_vals = [ct.get(cat, 0.0) for ct in per_attempt_cats]
        active_n = len(active_vals)
        occ = (active_n / total_frames) if total_frames else 0.0
        if cat == "RT-TLAS":
            categories[cat] = {
                "present": active_n > 0,
                "active_frames": active_n,
                "total_frames": total_frames,
                "occurrence_rate": occ,
                "conditional": describe(active_vals),
                "unconditional": describe(all_vals) if total_frames else None,
            }
        else:
            categories[cat] = {
                "present": active_n > 0,
                "active_frames": active_n,
                "total_frames": total_frames,
                "occurrence_rate": occ,
                "stats": describe(active_vals),
                "unconditional": describe(all_vals) if total_frames else None,
            }

    total_pass_vals = [sum(pmap.values()) for pmap in frame_pass_maps]
    categories["TotalPassSum"] = {
        "present": total_frames > 0,
        "active_frames": total_frames,
        "total_frames": total_frames,
        "occurrence_rate": 1.0 if total_frames else 0.0,
        "stats": describe(total_pass_vals),
        "unconditional": describe(total_pass_vals),
    }

    return categories, raw_passes


def _summarize_segment(segment_records, gpu_fields_present):
    """Summarize one segment (or overall pooled records)."""
    intervals = segment_records["intervals"]
    if not intervals:
        raise ValueError("No complete submitted frame intervals in measurement segment")
    frames = len(intervals)
    frame_ms_vals = [item["frame_ms"] for item in intervals]
    cpu_ms_vals = [item["cpu_ms"] for item in intervals]
    elapsed_ms = sum(frame_ms_vals)

    gpu_ms_vals = [item["gpu_ms"] for item in intervals if item["gpu_ms"] is not None]
    tri_vals = [item["triangles"] for item in intervals if item["triangles"] is not None]

    amounts = {}
    for key in AMOUNT_KEYS:
        if any(key in item["amounts"] for item in intervals):
            vals = [item["amounts"].get(key, 0) for item in intervals]
            amounts[key] = {
                "total": sum(vals),
                "per_frame": sum(vals) / frames,
                "stats": describe(vals),
            }

    pass_maps = segment_records["pass_maps"]
    categories, raw_passes = _summarize_gpu_pass_frames(pass_maps)

    return {
        "frames": frames,
        "attempts": sum(item["attempts"] for item in intervals),
        "submitted_attempts": segment_records["submitted_attempts"],
        "profiled_gpu_attempts": len(pass_maps),
        "valid_gpu_rows": segment_records["valid_gpu_rows"],
        "invalid_gpu_rows": segment_records["invalid_gpu_rows"],
        "elapsed_s": elapsed_ms / 1000.0,
        "fps": (frames * 1000.0 / elapsed_ms) if elapsed_ms > 0 else 0.0,
        "frame_ms": describe(frame_ms_vals),
        "cpu_ms": describe(cpu_ms_vals),
        "gpu_ms": describe(gpu_ms_vals) if (gpu_fields_present and gpu_ms_vals) else None,
        "gpu_completed_frames": len(gpu_ms_vals),
        "triangles": describe(tri_vals) if tri_vals else None,
        "amounts": amounts,
        "categories": categories,
        "raw_passes": raw_passes,
    }


def read_perf_csv(path):
    """Optionally parse perf.csv if present."""
    path = Path(path)
    if not path.exists():
        return None
    with path.open(newline="", encoding="utf-8", errors="replace") as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames or []
        if not fields:
            return None
        rows = list(reader)
    if not rows:
        return {"path": str(path), "rows": 0, "columns": fields, "segments": {}}

    by_seg = {}
    has_seg = "segment" in fields
    for raw in rows:
        seg = (raw.get("segment") or "overall") if has_seg else "overall"
        bucket = by_seg.setdefault(seg, {})
        for col in fields:
            if col == "segment":
                continue
            val = parse_optional_float(raw.get(col))
            if val is not None:
                bucket.setdefault(col, []).append(val)

    segments = {}
    for seg, cols in by_seg.items():
        segments[seg] = {col: describe(vals) for col, vals in cols.items() if vals}
    return {"path": str(path), "rows": len(rows), "columns": fields, "segments": segments}


def read_logs(run_dir):
    """Parse log.txt / game.log / bench.log for resolution, [bench] done, OOM, RtScene, loadprobe, cluster-lod."""
    run_dir = Path(run_dir)
    candidates = [
        run_dir / "log.txt",
        run_dir / "run" / "log.txt",
        run_dir / "game.log",
        run_dir / "bench.log",
    ]
    seen = set()
    log_files = []
    for cand in candidates:
        resolved = cand.resolve() if cand.exists() else None
        if resolved is not None and resolved not in seen:
            seen.add(resolved)
            log_files.append(cand)

    drawables = []
    bench_done = False
    oom_reasons = []
    rt_scene_events = []
    rt_landscape_events = []
    loadprobe_stages = []
    cluster_lod_events = []
    far_tiles_events = []
    content_loads = []

    re_drawable = re.compile(r"\[bench\]\s+drawable\s+(\d+x\d+)")
    re_done = re.compile(r"(?:\[bench\]\s+done\b|^done$)")
    re_rt_scene = re.compile(
        r"render:\s+rt scene\s+(.*)"
    )
    re_rt_land = re.compile(
        r"render:\s+rt landscape\s+(.*)"
    )
    re_loadprobe = re.compile(r"\[loadprobe\]\s+(.*)")
    re_cluster_lod = re.compile(r"\[cluster-lod\]\s+(.*)")
    re_far_tiles = re.compile(r"\[world-far-tiles\]\s+(.*)")
    re_content = re.compile(r'^(?:materials|meshes):\s+\d+\s+entries\s+from\s+"([^"]+)"')
    re_kv = re.compile(r"([A-Za-z0-9_]+)=([^\s]+)")

    def parse_kv(text):
        parsed = {}
        for k, v in re_kv.findall(text):
            num = parse_optional_float(v)
            if num is not None:
                parsed[k] = int(num) if re.fullmatch(r"-?\d+", v) else num
            else:
                parsed[k] = v
        return parsed

    for path in log_files:
        text = path.read_text(encoding="utf-8", errors="replace")
        for line in text.splitlines():
            stripped = line.strip()
            m = re_drawable.search(stripped)
            if m:
                drawables.append(m.group(1))
            if re_done.search(stripped):
                bench_done = True
            for pat in OOM_PATTERNS:
                if pat.search(stripped):
                    oom_reasons.append(f"{path.name}: {stripped}")
                    break
            m = re_rt_scene.search(stripped)
            if m:
                rt_scene_events.append(parse_kv(m.group(1)))
            m = re_rt_land.search(stripped)
            if m:
                rt_landscape_events.append(parse_kv(m.group(1)))
            m = re_loadprobe.search(stripped)
            if m:
                loadprobe_stages.append(parse_kv(m.group(1)))
            m = re_cluster_lod.search(stripped)
            if m:
                cluster_lod_events.append(parse_kv(m.group(1)))
            m = re_far_tiles.search(stripped)
            if m:
                far_tiles_events.append(parse_kv(m.group(1)))
            m = re_content.search(stripped)
            if m:
                content_loads.append(stripped)

    # Deduplicate cluster_lod_events fields into peak/end summaries
    def peak_and_end(events, keys):
        out = {}
        for k in keys:
            vals = [ev[k] for ev in events if k in ev and isinstance(ev[k], (int, float)) and ev[k] >= 0]
            if vals:
                out[k] = {"peak": max(vals), "end": vals[-1]}
        return out

    rt_scene_summary = {}
    if rt_scene_events or rt_landscape_events:
        rt_scene_summary = {
            **peak_and_end(rt_scene_events, ("instances", "blas", "triangles", "tlas_bytes", "blas_bytes", "landscape_triangles", "landscape_blas_bytes", "build_ms")),
            "landscape": peak_and_end(rt_landscape_events, ("slots", "triangles", "blas_bytes", "tlas_bytes", "instances")),
            "events": len(rt_scene_events),
        }

    loadprobe_summary = {}
    if loadprobe_stages:
        loadprobe_summary = {
            **peak_and_end(loadprobe_stages, ("gpu_mb", "rss_mb", "footprint_mb", "tex_mb", "tex_n")),
            "stages": [
                {k: st[k] for k in ("stage", "gpu_mb", "rss_mb", "footprint_mb", "tex_mb", "tex_n") if k in st}
                for st in loadprobe_stages
            ],
        }

    cluster_lod_summary = peak_and_end(
        cluster_lod_events,
        ("live_geom_bytes", "reserved_geom_bytes", "live_meshlets", "near_geom_bytes", "near_meshlets", "level_buffer_bytes_prior_frame"),
    )
    far_tiles_summary = peak_and_end(far_tiles_events, ("live_tiles", "covered_cells", "tile_meshlets", "detail_cells", "detail_meshlets"))

    return {
        "files": [str(p) for p in log_files],
        "drawables": drawables,
        "final_drawable": drawables[-1] if drawables else None,
        "bench_done": bench_done,
        "oom_detected": bool(oom_reasons),
        "oom_reasons": oom_reasons,
        "rt_scene": rt_scene_summary,
        "loadprobe": loadprobe_summary,
        "cluster_lod": cluster_lod_summary,
        "far_tiles": far_tiles_summary,
        "content_loads": content_loads,
    }


def read_streaming_metrics(run_dir):
    """Optionally extract geometry & texture residency metrics from streaming.csv and events.jsonl."""
    run_dir = Path(run_dir)
    result = {}
    streaming_csv = run_dir / "streaming.csv"
    if streaming_csv.exists():
        with streaming_csv.open(newline="", encoding="utf-8", errors="replace") as stream:
            reader = csv.DictReader(stream)
            rows = list(reader)
        if rows:
            metric_cols = (
                "live_geom_bytes",
                "reserved_geom_bytes",
                "live_meshlets",
                "tile_meshlets",
                "gpu_bytes",
                "tex_live_bytes",
                "tex_peak_bytes",
                "tex_device_usage_bytes",
                "tex_device_budget_bytes",
                "page_used_bytes",
                "page_free_bytes",
                "page_retired_bytes",
                "update_ms",
                "work_ms",
                "vob_near",
                "vob_pending",
            )
            csv_summary = {"samples": len(rows)}
            for col in metric_cols:
                vals = [v for v in (parse_optional_float(r.get(col)) for r in rows) if v is not None]
                if vals:
                    csv_summary[col] = {"peak": max(vals), "end": vals[-1], "mean": statistics.fmean(vals)}
            result["streaming_csv"] = csv_summary

    events_jsonl = run_dir / "events.jsonl"
    if events_jsonl.exists():
        streaming_ends = []
        perf_segments = []
        for line in events_jsonl.read_text(encoding="utf-8", errors="replace").splitlines():
            if not line.strip():
                continue
            try:
                ev = json.loads(line)
            except ValueError:
                continue
            kind = ev.get("kind")
            if kind == "streaming_end":
                streaming_ends.append(ev)
            elif kind == "perf_segment":
                perf_segments.append(ev)
        if streaming_ends or perf_segments:
            gpu_mbs = [
                ev["gpu_mb"]
                for ev in streaming_ends
                if isinstance(ev.get("gpu_mb"), (int, float)) and math.isfinite(ev["gpu_mb"])
            ]
            result["events"] = {
                "perf_segments": [ev.get("segment") for ev in perf_segments if ev.get("segment")],
                "streaming_end_segments": [ev.get("segment") for ev in streaming_ends if ev.get("segment")],
                "streaming_end_gpu_mb_peak": max(gpu_mbs) if gpu_mbs else None,
                "streaming_end_gpu_mb_end": gpu_mbs[-1] if gpu_mbs else None,
            }
    return result or None


def read_nvidia_smi_csv(path):
    """Parse optional nvidia-smi.csv handling [N/A], [Not Supported], empty, and non-finite cells."""
    path = Path(path)
    if not path.exists():
        return None
    with path.open(newline="", encoding="utf-8", errors="replace") as stream:
        raw_lines = [line for line in stream if line.strip()]
    if not raw_lines:
        return None

    reader = csv.reader(raw_lines)
    headers_raw = next(reader, [])
    if not headers_raw:
        return None

    def norm_header(col):
        token = col.strip().split(" ")[0].lower()
        aliases = {
            "memory.used": "memory_used_mib",
            "memory.free": "memory_free_mib",
            "temperature.gpu": "temperature_c",
            "clocks.current.sm": "clocks_sm_mhz",
            "clocks.sm": "clocks_sm_mhz",
            "utilization.gpu": "utilization_gpu_pct",
            "timestamp": "timestamp",
        }
        return aliases.get(token, token)

    headers = [norm_header(col) for col in headers_raw]
    columns = {h: [] for h in headers if h != "timestamp"}
    samples = 0
    for row in reader:
        if len(row) != len(headers):
            continue
        samples += 1
        for h, cell in zip(headers, row):
            if h == "timestamp":
                continue
            val = parse_optional_float(cell)
            if val is not None:
                columns[h].append(val)

    def col_stats(vals):
        if not vals:
            return None
        return {
            "valid_samples": len(vals),
            "mean": statistics.fmean(vals),
            "min": min(vals),
            "max": max(vals),
            "peak": max(vals),
        }

    return {
        "path": str(path),
        "samples": samples,
        "memory_used_mib": col_stats(columns.get("memory_used_mib", [])),
        "memory_free_mib": col_stats(columns.get("memory_free_mib", [])),
        "temperature_c": col_stats(columns.get("temperature_c", [])),
        "clocks_sm_mhz": col_stats(columns.get("clocks_sm_mhz", [])),
        "utilization_gpu_pct": col_stats(columns.get("utilization_gpu_pct", [])),
    }


def read_run_meta(run_dir):
    path = Path(run_dir) / "run_meta.json"
    if not path.exists():
        return None
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except ValueError:
        return None


def summarize_run(run_dir, expected_resolution=EXPECTED_DEFAULT_RESOLUTION):
    """Load and summarize a single Phase 0 telemetry run directory."""
    run_dir = Path(run_dir)
    if not run_dir.is_dir():
        raise ValueError(f"{run_dir}: run directory does not exist")

    profile_path = run_dir / "frameprofile.csv"
    rows, profile_fields = read_frame_profile(profile_path)
    has_gpu_col = "gpu_ns" in profile_fields
    has_tri_col = "triangles" in profile_fields

    gpu_path = find_gpu_passes_path(profile_path, run_dir)
    if gpu_path is None:
        raise ValueError(f"{run_dir}: missing frameprofile.csv.gpu.csv (JIVAT_GPU_PASSES=1 required)")
    gpu_data = read_gpu_passes(gpu_path)

    logs = read_logs(run_dir)
    run_meta = read_run_meta(run_dir)

    if expected_resolution:
        final_drawable = logs["final_drawable"]
        if final_drawable is None and run_meta and run_meta.get("final_drawable"):
            final_drawable = run_meta.get("final_drawable")
        if final_drawable != expected_resolution:
            raise ValueError(
                f"{run_dir}: expected [bench] drawable {expected_resolution}, got {final_drawable or 'missing'}"
            )

    # Group contiguous non-empty segments from frameprofile.csv
    segments_raw = {}
    overall_raw = {
        "intervals": [],
        "pass_maps": [],
        "submitted_attempts": 0,
        "valid_gpu_rows": 0,
        "invalid_gpu_rows": 0,
    }

    start = 0
    while start < len(rows):
        end = start + 1
        seg = rows[start]["segment"]
        while end < len(rows) and rows[end]["segment"] == seg:
            end += 1
        if seg:
            selected = [idx for idx in range(start, end) if rows[idx]["outcome"] == 1]
            if len(selected) >= 2:
                seg_rec = segments_raw.setdefault(
                    seg,
                    {
                        "intervals": [],
                        "pass_maps": [],
                        "submitted_attempts": 0,
                        "valid_gpu_rows": 0,
                        "invalid_gpu_rows": 0,
                    },
                )
                for left, right in zip(selected, selected[1:]):
                    elapsed = rows[right]["begin_ns"] - rows[left]["begin_ns"]
                    if elapsed <= 0:
                        raise ValueError(f"{profile_path}: non-positive submitted frame interval in {seg}")
                    attempts = rows[left:right]
                    submitted = rows[left]
                    gpu_ok = has_gpu_col and submitted.get("gpu_done", 1) != 0 and submitted["gpu_ns"] > 0
                    tri_ok = has_tri_col and submitted.get("geometry_done", 1) != 0 and submitted["triangles"] > 0
                    interval = {
                        "frame_ms": elapsed / 1e6,
                        "cpu_ms": sum(r["end_ns"] - r["begin_ns"] for r in attempts) / 1e6,
                        "gpu_ms": (submitted["gpu_ns"] / 1e6) if gpu_ok else None,
                        "triangles": submitted["triangles"] if tri_ok else None,
                        "attempts": len(attempts),
                        "amounts": {
                            k: sum(r[k] for r in attempts)
                            for k in AMOUNT_KEYS
                            if k in profile_fields
                        },
                    }
                    seg_rec["intervals"].append(interval)
                    overall_raw["intervals"].append(interval)

                for idx in selected:
                    seg_rec["submitted_attempts"] += 1
                    overall_raw["submitted_attempts"] += 1
                    entry = _lookup_gpu_pass_entry(gpu_data, rows[idx], idx)
                    if entry is not None:
                        seg_rec["valid_gpu_rows"] += entry["valid_rows"]
                        seg_rec["invalid_gpu_rows"] += entry["invalid_rows"]
                        overall_raw["valid_gpu_rows"] += entry["valid_rows"]
                        overall_raw["invalid_gpu_rows"] += entry["invalid_rows"]
                        if entry["valid_rows"] > 0:
                            seg_rec["pass_maps"].append(entry["passes_ms"])
                            overall_raw["pass_maps"].append(entry["passes_ms"])
        start = end

    if not segments_raw:
        raise ValueError(f"{profile_path}: no complete submitted frame intervals in any measurement segment")

    if overall_raw["valid_gpu_rows"] == 0 or gpu_data["valid_rows"] == 0:
        raise ValueError(
            f"{gpu_path}: zero valid == 1 GPU pass rows for submitted attempts "
            f"(total_rows={gpu_data['total_rows']}, invalid_rows={gpu_data['invalid_rows']}; "
            "verify JIVAT_GPU_PASSES=1)"
        )

    segments = {
        seg: _summarize_segment(rec, has_gpu_col)
        for seg, rec in segments_raw.items()
    }
    overall = _summarize_segment(overall_raw, has_gpu_col)

    streaming = read_streaming_metrics(run_dir)
    nvidia_smi = read_nvidia_smi_csv(run_dir / "nvidia-smi.csv")
    perf_csv = read_perf_csv(run_dir / "perf.csv")

    oom_detected = logs["oom_detected"] or bool(run_meta and run_meta.get("oom_detected"))
    oom_reasons = list(logs["oom_reasons"])
    if run_meta and run_meta.get("oom_reasons"):
        for r in run_meta["oom_reasons"]:
            if r not in oom_reasons:
                oom_reasons.append(r)

    # Unified VRAM & geometry residency summary
    vram = {
        "nvidia_smi": nvidia_smi,
        "loadprobe": logs["loadprobe"] or None,
        "rt_scene": logs["rt_scene"] or None,
        "cluster_lod": logs["cluster_lod"] or None,
        "far_tiles": logs["far_tiles"] or None,
        "streaming": streaming,
        "process_peak_working_set_bytes": run_meta.get("peak_working_set_bytes") if run_meta else None,
        "process_peak_private_bytes": run_meta.get("peak_private_bytes") if run_meta else None,
    }

    return {
        "schema_version": 1,
        "run_dir": str(run_dir),
        "expected_resolution": expected_resolution,
        "drawable_resolution": logs["final_drawable"] or (run_meta.get("final_drawable") if run_meta else None),
        "drawable_history": logs["drawables"],
        "drawable_verified": (logs["final_drawable"] == expected_resolution) if expected_resolution else True,
        "bench_done": logs["bench_done"] or bool(run_meta and run_meta.get("bench_done")),
        "oom_detected": oom_detected,
        "oom_reasons": oom_reasons,
        "content_loads": logs["content_loads"],
        "run_meta": run_meta,
        "perf_csv": perf_csv,
        "gpu_passes_summary": {
            "path": gpu_data["path"],
            "total_rows": gpu_data["total_rows"],
            "valid_rows": gpu_data["valid_rows"],
            "invalid_rows": gpu_data["invalid_rows"],
            "submitted_attempts_matched_valid": overall_raw["valid_gpu_rows"],
            "submitted_attempts_matched_invalid": overall_raw["invalid_gpu_rows"],
        },
        "overall": overall,
        "segments": segments,
        "vram": vram,
    }


def _diff_stats(on_stats, off_stats):
    if on_stats is None or off_stats is None:
        return None
    out = {}
    for metric in ("mean", "p50", "p95", "p99", "max"):
        if metric in on_stats and metric in off_stats:
            out[metric] = on_stats[metric] - off_stats[metric]
    return out


def _ablate_section(on_sec, off_sec):
    vis0_on = on_sec["categories"]["Visibility#0"]["stats"]
    vis0_off = off_sec["categories"]["Visibility#0"]["stats"]
    vis1_on = on_sec["categories"]["Visibility#1"]["stats"]
    vis1_off = off_sec["categories"]["Visibility#1"]["stats"]
    gbuf_on = on_sec["categories"]["GBuffer"]["stats"]
    gbuf_off = off_sec["categories"]["GBuffer"]["stats"]
    tot_on = on_sec["categories"]["TotalPassSum"]["stats"]
    tot_off = off_sec["categories"]["TotalPassSum"]["stats"]
    return {
        "visibility0_lod_on_ms": vis0_on,
        "visibility0_lod_off_ms": vis0_off,
        "delta_visibility0_ms": _diff_stats(vis0_on, vis0_off),
        "visibility1_lod_on_ms": vis1_on,
        "visibility1_lod_off_ms": vis1_off,
        "delta_visibility1_ms": _diff_stats(vis1_on, vis1_off),
        "gbuffer_lod_on_ms": gbuf_on,
        "gbuffer_lod_off_ms": gbuf_off,
        "delta_gbuffer_ms": _diff_stats(gbuf_on, gbuf_off),
        "total_pass_sum_lod_on_ms": tot_on,
        "total_pass_sum_lod_off_ms": tot_off,
        "delta_total_pass_sum_ms": _diff_stats(tot_on, tot_off),
    }


def compare_lod_runs(lod_on_summary, lod_off_summary):
    """Compare JIVAT_CLUSTER_LOD=1 vs 0 runs with explicit V_HiZ confound note."""
    on_segments = lod_on_summary["segments"]
    off_segments = lod_off_summary["segments"]
    on_keys = set(on_segments)
    off_keys = set(off_segments)
    if not on_keys or not off_keys or on_keys != off_keys:
        raise ValueError(
            "cannot compare mismatched or empty LOD ablation segments: "
            f"lod_on ({lod_on_summary['run_dir']})={sorted(on_keys)}, "
            f"lod_off ({lod_off_summary['run_dir']})={sorted(off_keys)}"
        )
    segments = {
        seg: _ablate_section(on_segments[seg], off_segments[seg])
        for seg in on_segments
    }
    return {
        "lod_on_dir": lod_on_summary["run_dir"],
        "lod_off_dir": lod_off_summary["run_dir"],
        "confound_note": LOD_ABALATION_CONFOUND_NOTE,
        "overall": _ablate_section(lod_on_summary["overall"], lod_off_summary["overall"]),
        "segments": segments,
    }


def _fmt_num(val, digits=3):
    if val is None:
        return "[N/A]"
    return f"{val:.{digits}f}"


def _fmt_pair(stats, digits=3):
    if stats is None:
        return "[N/A]"
    return f"{stats['mean']:.{digits}f} / {stats['p95']:.{digits}f}"


def _fmt_triple(stats, digits=3):
    if stats is None:
        return "[N/A]"
    return f"{stats['mean']:.{digits}f} / {stats['p95']:.{digits}f} / {stats['p99']:.{digits}f}"


def _fmt_bytes_mib(num_bytes, digits=1):
    if num_bytes is None:
        return "[N/A]"
    return f"{num_bytes / 1048576.0:.{digits}f} MiB"


def render_markdown(report):
    """Render Phase 0 telemetry report as Markdown tables."""
    lines = [
        "# Nanite Phase 0 GPU & VRAM Telemetry",
        "",
        f"- **Target game context:** {PHASE0_TARGET_FPS:.0f} FPS ({PHASE0_TARGET_FRAME_MS:.2f} ms full frame, 0 render edits in Phase 0)",
        f"- **Run dir:** `{report['run_dir']}`",
        f"- **Drawable resolution:** `{report['drawable_resolution'] or '[N/A]'}` (verified={report['drawable_verified']})",
        f"- **Bench done:** `{report['bench_done']}` | **OOM detected:** `{report['oom_detected']}`",
    ]
    gp = report["gpu_passes_summary"]
    lines.append(
        f"- **`.gpu.csv` rows:** valid=`{gp['valid_rows']}`, invalid=`{gp['invalid_rows']}`, total=`{gp['total_rows']}`"
    )
    if report["oom_reasons"]:
        lines.append(f"- **OOM reasons:** {'; '.join(report['oom_reasons'])}")
    if report["content_loads"]:
        lines.append(f"- **Content loads:** {'; '.join(report['content_loads'])}")
    lines.append("")

    # Table 1: GPU pass breakdown
    lines.extend([
        "## GPU Pass Breakdown (ms)",
        "",
        "| Segment | Frames | FPS | Frame GPU (mean/p95/p99) | Visibility#0 (mean/p95) | Visibility#1 (mean/p95) | HiZ (mean/p95) | GBuffer (mean/p95) | VSM (mean/p95) | RT-TLAS cond (occ, mean/p95) | RT-TLAS uncond (mean/p95) | GI (mean/p95) | Other/Post (mean/p95) |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ])
    rows_to_render = [("overall", report["overall"])] + list(report["segments"].items())
    for name, sec in rows_to_render:
        cats = sec["categories"]
        rt = cats["RT-TLAS"]
        if rt["active_frames"] > 0 and rt["conditional"] is not None:
            rt_cond_str = f"{rt['active_frames']}/{rt['total_frames']} ({100.0 * rt['occurrence_rate']:.1f}%), {_fmt_pair(rt['conditional'])}"
        else:
            rt_cond_str = f"0/{rt['total_frames']} (0.0%), [N/A]"
        gpu_col = _fmt_triple(sec["gpu_ms"]) if sec["gpu_ms"] is not None else _fmt_triple(cats["TotalPassSum"]["stats"])
        lines.append(
            f"| {name} | {sec['frames']} | {sec['fps']:.2f} | {gpu_col} | "
            f"{_fmt_pair(cats['Visibility#0']['stats'])} | "
            f"{_fmt_pair(cats['Visibility#1']['stats'])} | "
            f"{_fmt_pair(cats['HiZ']['stats'])} | "
            f"{_fmt_pair(cats['GBuffer']['stats'])} | "
            f"{_fmt_pair(cats['VSM']['stats'])} | "
            f"{rt_cond_str} | "
            f"{_fmt_pair(rt['unconditional'])} | "
            f"{_fmt_pair(cats['GI']['stats'])} | "
            f"{_fmt_pair(cats['Other/Post']['stats'])} |"
        )
    lines.append("")

    # Table 2: Scene & Geometry Counters
    lines.extend([
        "## Scene & Frame Counters (per-frame mean)",
        "",
        "| Segment | main_clusters | main_meshlets | rt_tlas_builds | rt_dirty_slots | gi_probes_live | gi_probes_traced |",
        "|---|---:|---:|---:|---:|---:|---:|",
    ])
    for name, sec in rows_to_render:
        am = sec["amounts"]
        cells = [
            _fmt_num(am[k]["per_frame"], 1) if k in am else "[N/A]"
            for k in ("main_clusters", "main_meshlets", "rt_tlas_builds", "rt_dirty_slots", "gi_probes_live", "gi_probes_traced")
        ]
        lines.append(f"| {name} | " + " | ".join(cells) + " |")
    lines.append("")

    # Table 3: VRAM & Residency
    vram = report["vram"]
    smi = vram.get("nvidia_smi") or {}
    lp = vram.get("loadprobe") or {}
    rt = vram.get("rt_scene") or {}
    cl = vram.get("cluster_lod") or {}
    ft = vram.get("far_tiles") or {}
    sc = (vram.get("streaming") or {}).get("streaming_csv") or {}
    ev = (vram.get("streaming") or {}).get("events") or {}

    live_geom = cl.get("live_geom_bytes") or sc.get("live_geom_bytes") or {}
    res_geom = cl.get("reserved_geom_bytes") or sc.get("reserved_geom_bytes") or {}
    live_mesh = cl.get("live_meshlets") or sc.get("live_meshlets") or {}
    tile_mesh = ft.get("tile_meshlets") or sc.get("tile_meshlets") or {}
    lp_gpu_peak = (lp.get("gpu_mb") or {}).get("peak")
    if lp_gpu_peak is None and sc.get("gpu_bytes"):
        lp_gpu_peak = sc["gpu_bytes"]["peak"] / 1048576.0
    if lp_gpu_peak is None and ev.get("streaming_end_gpu_mb_peak") is not None:
        lp_gpu_peak = ev.get("streaming_end_gpu_mb_peak")
    lp_gpu_end = (lp.get("gpu_mb") or {}).get("end")
    if lp_gpu_end is None and sc.get("gpu_bytes"):
        lp_gpu_end = sc["gpu_bytes"]["end"] / 1048576.0
    if lp_gpu_end is None and ev.get("streaming_end_gpu_mb_end") is not None:
        lp_gpu_end = ev.get("streaming_end_gpu_mb_end")

    lines.extend([
        "## VRAM & Geometry Residency",
        "",
        "| Metric | Peak | End / Mean | Notes |",
        "|---|---:|---:|---|",
        f"| nvidia-smi memory.used | {_fmt_num((smi.get('memory_used_mib') or {}).get('peak'), 1)} MiB | {_fmt_num((smi.get('memory_used_mib') or {}).get('mean'), 1)} MiB (mean) | samples={smi.get('samples', 0)} |",
        f"| nvidia-smi memory.free (min/mean) | {_fmt_num((smi.get('memory_free_mib') or {}).get('min'), 1)} MiB (min) | {_fmt_num((smi.get('memory_free_mib') or {}).get('mean'), 1)} MiB (mean) | temp_max={_fmt_num((smi.get('temperature_c') or {}).get('max'), 1)} C, sm_mean={_fmt_num((smi.get('clocks_sm_mhz') or {}).get('mean'), 0)} MHz |",
        f"| [loadprobe] / streaming gpu_mb | {_fmt_num(lp_gpu_peak, 1)} MiB | {_fmt_num(lp_gpu_end, 1)} MiB (end) | rss_peak={_fmt_num((lp.get('rss_mb') or {}).get('peak'), 1)} MiB |",
        f"| RtScene BLAS / TLAS | {_fmt_bytes_mib((rt.get('blas_bytes') or {}).get('peak'))} / {_fmt_bytes_mib((rt.get('tlas_bytes') or {}).get('peak'))} | {_fmt_bytes_mib((rt.get('blas_bytes') or {}).get('end'))} / {_fmt_bytes_mib((rt.get('tlas_bytes') or {}).get('end'))} | tris_peak={_fmt_num((rt.get('triangles') or {}).get('peak'), 0)}, landscape_blas={_fmt_bytes_mib((rt.get('landscape_blas_bytes') or {}).get('peak'))} |",
        f"| Geometry live / reserved | {_fmt_bytes_mib(live_geom.get('peak'))} / {_fmt_bytes_mib(res_geom.get('peak'))} | {_fmt_bytes_mib(live_geom.get('end'))} / {_fmt_bytes_mib(res_geom.get('end'))} | live_meshlets={_fmt_num(live_mesh.get('peak'), 0)}, tile_meshlets={_fmt_num(tile_mesh.get('peak'), 0)} |",
    ])
    if sc.get("tex_live_bytes") or sc.get("tex_peak_bytes"):
        lines.append(
            f"| streaming.csv textures | {_fmt_bytes_mib((sc.get('tex_peak_bytes') or {}).get('peak'))} | {_fmt_bytes_mib((sc.get('tex_live_bytes') or {}).get('end'))} (live end) | dev_usage_peak={_fmt_bytes_mib((sc.get('tex_device_usage_bytes') or {}).get('peak'))} |"
        )
    if vram.get("process_peak_working_set_bytes") is not None:
        lines.append(
            f"| Process WorkingSet / Private | {_fmt_bytes_mib(vram.get('process_peak_working_set_bytes'))} | {_fmt_bytes_mib(vram.get('process_peak_private_bytes'))} | From run_meta.json |"
        )
    lines.append("")

    # Table 4: Optional paired LOD=1 vs LOD=0 ablation
    if "lod_ablation" in report:
        ab = report["lod_ablation"]
        lines.extend([
            "## Paired Visibility / Hierarchy Ablation (JIVAT_CLUSTER_LOD=1 vs 0)",
            "",
            f"> **Confound Note:** {ab['confound_note']}",
            "",
            "| Segment | Vis#0 LOD=1 (mean/p95) | Vis#0 LOD=0 (mean/p95) | Delta Vis#0 (mean/p95) | Vis#1 LOD=1 (mean/p95) | Vis#1 LOD=0 (mean/p95) | Delta Vis#1 (mean/p95) |",
            "|---|---:|---:|---:|---:|---:|---:|",
        ])
        ab_rows = [("overall", ab["overall"])] + list(ab["segments"].items())
        for name, item in ab_rows:
            d0 = item["delta_visibility0_ms"]
            d1 = item["delta_visibility1_ms"]
            d0_str = f"{d0['mean']:+.3f} / {d0['p95']:+.3f}" if d0 is not None else "[N/A]"
            d1_str = f"{d1['mean']:+.3f} / {d1['p95']:+.3f}" if d1 is not None else "[N/A]"
            lines.append(
                f"| {name} | "
                f"{_fmt_pair(item['visibility0_lod_on_ms'])} | "
                f"{_fmt_pair(item['visibility0_lod_off_ms'])} | "
                f"{d0_str} | "
                f"{_fmt_pair(item['visibility1_lod_on_ms'])} | "
                f"{_fmt_pair(item['visibility1_lod_off_ms'])} | "
                f"{d1_str} |"
            )
        lines.append("")

    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    sum_p = subparsers.add_parser("summarize", help="Summarize Phase 0 GPU pass and VRAM telemetry")
    sum_p.add_argument("run_dir", type=Path, help="Run directory containing frameprofile.csv and logs")
    sum_p.add_argument("--lod-off-dir", type=Path, default=None, help="Optional JIVAT_CLUSTER_LOD=0 run dir for paired ablation")
    sum_p.add_argument("--expected-resolution", default=EXPECTED_DEFAULT_RESOLUTION, help="Expected [bench] drawable WxH (default 2560x1440; empty disables)")
    sum_p.add_argument("--json", dest="json_out", type=Path, default=None, help="Write structured JSON summary to path")
    sum_p.add_argument("--md", dest="md_out", type=Path, default=None, help="Write Markdown report to path")

    args = parser.parse_args(argv)
    try:
        report = summarize_run(args.run_dir, expected_resolution=args.expected_resolution)
        if args.lod_off_dir is not None:
            lod_off = summarize_run(args.lod_off_dir, expected_resolution=args.expected_resolution)
            report["lod_ablation"] = compare_lod_runs(report, lod_off)
        md = render_markdown(report)
        if args.json_out is not None:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
        if args.md_out is not None:
            args.md_out.parent.mkdir(parents=True, exist_ok=True)
            args.md_out.write_text(md, encoding="utf-8")
        print(md)
    except (OSError, ValueError) as exc:
        print(f"nanite_phase0_telemetry: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
