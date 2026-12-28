#!/usr/bin/env python3
"""Analyze and compare Jivat JIVAT_ANIM_COVERAGE JSON dumps.

Classifies played animations into migration waves/categories, separates human (HUMANS*/LOCOMATCH/PARKOUR)
from monster skeletons, computes cumulative visible-time coverage for remaining legacy-bip01 clips,
and optionally diffs before/after runs.

Examples:
    python3 scripts/xsoma_anim_coverage.py run1/anim_coverage.json --humans-only --top 40
    python3 scripts/xsoma_anim_coverage.py market/cov.json combat/cov.json --humans-only
    python3 scripts/xsoma_anim_coverage.py --compare before.json after.json --humans-only
"""
from __future__ import annotations

import argparse
import json
import re
from collections import defaultdict
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

PATHS = ("motionmatch", "xsoma-native", "legacy-bip01")


def is_human_key(key: str) -> bool:
    upper = key.upper()
    return upper.startswith(("HUMANS:", "HUMANS_", "LOCOMATCH:", "PARKOUR:"))


def classify_clip(key: str) -> str:
    """Classify a STEM:ANI_NAME coverage key into a migration wave category."""
    upper = key.upper()
    if upper.startswith(("LOCOMATCH:", "PARKOUR:")):
        return "locomotion-2a"
    stem, _, ani = upper.partition(":")
    if not ani:
        ani = stem
    if not (stem == "HUMANS" or stem.startswith("HUMANS_")):
        return "monster"

    # Combat 1H / 2H / Fist / Ranged / Magic
    if stem.startswith("HUMANS_1H") or re.search(r"(_1H|^S_1H|^T_1H)", ani):
        return "combat-1h"
    if stem.startswith("HUMANS_2H") or re.search(r"(_2H|^S_2H|^T_2H)", ani):
        return "combat-2h"
    if stem.startswith(("HUMANS_BOW", "HUMANS_CBOW")) or re.search(r"(BOW|CBOW|SHOOT|RELOAD|AIM)", ani):
        return "combat-ranged"
    if stem.startswith("HUMANS_MAGE") or re.search(r"(_MAG|^S_MAG|^T_MAG|CAST|RUNE_)", ani):
        return "combat-magic"
    if "FIST" in ani:
        return "combat-fist"

    # Dialog gestures & overlays
    if (
        "DIALOGGESTURE" in ani
        or "GESTURE" in ani
        or ani.startswith(("T_YES", "T_NO", "T_GREET", "T_WATCHFIGHT", "T_BORING", "T_DONTKNOW", "T_PLUNDER"))
        or ani in ("T_SEARCH", "T_LOOKAROUND", "T_STAND_2_LGUARD", "T_LGUARD_2_STAND", "S_LGUARD", "S_HGUARD", "T_STAND_2_HGUARD", "T_HGUARD_2_STAND")
    ):
        return "dialog-gesture" if ("GESTURE" in ani or ani.startswith(("T_YES", "T_NO", "T_GREET", "T_WATCHFIGHT", "T_BORING", "T_DONTKNOW"))) else "mobsi-routine"

    if stem == "HUMANS_TORCH" or re.search(r"(TORCH|POTION|FOOD|JOINT|DRINK|EAT|ITMGET|APPLE|BREAD|CHEESE|MEAT|HAM|BEER|WINE|WATER|HERB)", ani):
        return "item-overlay"

    # Reactions, falls, stumbles, death, acrobatics
    if re.search(r"(STUMBLE|DEAD|WOUNDED|FALL|BRACE|GOT_HIT|PARADE|DODGE|ROLL|DASH|JUMP|CLIMB)", ani):
        return "reactions-acrobatics"

    # MobSI / routines / crafts / sitting / sleeping / guard / trade
    if re.search(
        r"(CHAIR|BENCH|BED|THRONE|BSANVIL|BSCOOL|BSFIRE|BSSHARP|CAULDRON|CHEST|DOOR|LADDER|LEVER|PICK|PAN|SAW|SMITH|STOVE|SMOKE|PEE|PRAY|STAND_2_|_2_STAND|GUARD|ARMS|WASH|SWEEP|RAKE|HOE|HAMMER|SIT|SLEEP|BOOK|ALCHEMY|RUNE|LUTE|DRUM|CELLO|REPAIR|PRACTISE|BARREL|STAMP|TROUGH|WELL|BAUMSAEGE|BROOM)",
        ani,
    ):
        return "mobsi-routine"

    # Free locomotion / stance / turns / swim
    if re.search(r"(^S_RUN|^T_RUN|^S_WALK|^T_WALK|^S_SNEAK|^T_SNEAK|STRAFE|TURNL|TURNR|SWIM|DIVE|READY|STAND|IDLE)", ani):
        return "locomotion-legacy"

    return "other"


def _num(d: dict, *keys: str, default: float = 0.0) -> float:
    for k in keys:
        if k in d and d[k] is not None:
            return float(d[k])
    return default


def _int(d: dict, *keys: str, default: int = 0) -> int:
    for k in keys:
        if k in d and d[k] is not None:
            return int(d[k])
    return default


def load_coverage(paths: Sequence[Path], *, humans_only: bool = False) -> dict:
    """Load and merge one or more gothic-anim-coverage JSON files (camelCase or snake_case).

    Preserves actor-frame backend totals from `doc["paths"]` whenever no non-human entries are
    filtered out (including all-human dumps with simultaneous upper_body overlays). When
    `humans_only=True` filters out monster entries from a mixed world dump, per-clip human
    layer totals are computed separately and tagged with `metric_scope = "human-clip-layers"`.
    """
    actor_paths = {p: {"visible_time_sec": 0.0, "active_time_sec": 0.0, "visible_frames": 0} for p in PATHS}
    clip_paths = {p: {"visible_time_sec": 0.0, "active_time_sec": 0.0, "visible_frames": 0} for p in PATHS}
    merged_entries: Dict[Tuple[str, str], dict] = {}
    actor_total_vis = 0.0
    clip_total_vis = 0.0
    filtered_non_human = False

    for path in paths:
        doc = json.loads(path.read_text(encoding="utf-8"))
        if doc.get("format") != "gothic-anim-coverage":
            raise ValueError(f"unsupported coverage format in {path}: {doc.get('format')}")
        actor_total_vis += _num(doc, "totalVisibleSec", "total_visible_sec")
        p_map = doc.get("paths", {})
        for p in PATHS:
            info = p_map.get(p, {})
            actor_paths[p]["visible_time_sec"] += _num(info, "visibleTimeSec", "visible_time_sec")
            actor_paths[p]["active_time_sec"] += _num(info, "activeTimeSec", "active_time_sec")
            actor_paths[p]["visible_frames"] += _int(info, "visibleFrames", "visible_frames")
        for e in doc.get("entries", []):
            key = str(e.get("key", ""))
            if humans_only and not is_human_key(key):
                filtered_non_human = True
                continue
            epath = str(e.get("path", "legacy-bip01"))
            if epath not in clip_paths:
                epath = "legacy-bip01"
            eval_c = _int(e, "evalCount", "eval_count")
            vis_f = _int(e, "visibleFrames", "visible_frames")
            act_s = _num(e, "activeTimeSec", "active_time_sec")
            vis_s = _num(e, "visibleTimeSec", "visible_time_sec")
            cur = merged_entries.setdefault(
                (key, epath),
                {"key": key, "path": epath, "eval_count": 0, "visible_frames": 0, "active_time_sec": 0.0, "visible_time_sec": 0.0},
            )
            cur["eval_count"] += eval_c
            cur["visible_frames"] += vis_f
            cur["active_time_sec"] += act_s
            cur["visible_time_sec"] += vis_s
            clip_paths[epath]["visible_time_sec"] += vis_s
            clip_paths[epath]["active_time_sec"] += act_s
            clip_paths[epath]["visible_frames"] += vis_f
            clip_total_vis += vis_s

    entries = sorted(
        merged_entries.values(),
        key=lambda x: (-x["visible_time_sec"], -x["active_time_sec"], x["key"]),
    )
    use_clip_layers = humans_only and filtered_non_human
    return {
        "metric_scope": "human-clip-layers" if use_clip_layers else "actor-frames",
        "total_visible_sec": clip_total_vis if use_clip_layers else actor_total_vis,
        "paths": clip_paths if use_clip_layers else actor_paths,
        "clip_total_visible_sec": clip_total_vis,
        "clip_paths": clip_paths,
        "all_actors_total_visible_sec": actor_total_vis,
        "all_actors_paths": actor_paths,
        "entries": entries,
    }


def summarize_coverage(cov: dict, top_n: int = 30) -> dict:
    total_vis = max(float(cov["total_visible_sec"]), 1e-12)
    path_summary = {}
    for p in PATHS:
        info = cov["paths"][p]
        vis = float(info["visible_time_sec"])
        path_summary[p] = {
            "visible_time_sec": round(vis, 4),
            "active_time_sec": round(float(info["active_time_sec"]), 4),
            "visible_frames": int(info["visible_frames"]),
            "visible_pct": round(100.0 * vis / total_vis, 2),
        }

    xsoma_total_pct = path_summary["motionmatch"]["visible_pct"] + path_summary["xsoma-native"]["visible_pct"]

    legacy_entries = [e for e in cov["entries"] if e["path"] == "legacy-bip01"]
    legacy_vis_total = sum(e["visible_time_sec"] for e in legacy_entries)
    legacy_denom = max(legacy_vis_total, 1e-12)

    by_cat: Dict[str, dict] = defaultdict(lambda: {"clips": 0, "visible_time_sec": 0.0, "active_time_sec": 0.0, "eval_count": 0})
    for e in legacy_entries:
        cat = classify_clip(e["key"])
        c = by_cat[cat]
        c["clips"] += 1
        c["visible_time_sec"] += e["visible_time_sec"]
        c["active_time_sec"] += e["active_time_sec"]
        c["eval_count"] += e["eval_count"]

    categories = []
    for cat, c in sorted(by_cat.items(), key=lambda kv: (-kv[1]["visible_time_sec"], kv[0])):
        categories.append({
            "category": cat,
            "clips": c["clips"],
            "visible_time_sec": round(c["visible_time_sec"], 4),
            "legacy_pct": round(100.0 * c["visible_time_sec"] / legacy_denom, 2),
            "total_pct": round(100.0 * c["visible_time_sec"] / total_vis, 2),
        })

    top_legacy = []
    cum = 0.0
    for e in legacy_entries[:top_n]:
        cum += e["visible_time_sec"]
        top_legacy.append({
            "key": e["key"],
            "category": classify_clip(e["key"]),
            "visible_time_sec": round(e["visible_time_sec"], 4),
            "active_time_sec": round(e["active_time_sec"], 4),
            "visible_frames": e["visible_frames"],
            "eval_count": e["eval_count"],
            "total_pct": round(100.0 * e["visible_time_sec"] / total_vis, 2),
            "cum_legacy_pct": round(100.0 * cum / legacy_denom, 2),
        })

    top_xsoma = [
        {
            "key": e["key"],
            "path": e["path"],
            "visible_time_sec": round(e["visible_time_sec"], 4),
            "visible_frames": e["visible_frames"],
            "total_pct": round(100.0 * e["visible_time_sec"] / total_vis, 2),
        }
        for e in cov["entries"]
        if e["path"] != "legacy-bip01"
    ][:top_n]

    return {
        "metric_scope": cov.get("metric_scope", "actor-frames"),
        "total_visible_sec": round(float(cov["total_visible_sec"]), 4),
        "xsoma_total_pct": round(xsoma_total_pct, 2),
        "unique_clips": len(cov["entries"]),
        "legacy_unique_clips": len(legacy_entries),
        "paths": path_summary,
        "legacy_categories": categories,
        "top_legacy": top_legacy,
        "top_xsoma": top_xsoma,
    }


def _with_scope(cov: dict, scope: str) -> dict:
    cur_scope = cov.get("metric_scope", "actor-frames")
    if cur_scope == scope:
        return cov
    if scope == "human-clip-layers" and "clip_paths" in cov and "clip_total_visible_sec" in cov:
        return {
            **cov,
            "metric_scope": "human-clip-layers",
            "total_visible_sec": cov["clip_total_visible_sec"],
            "paths": cov["clip_paths"],
        }
    raise ValueError(f"cannot compare coverage snapshots with incompatible scopes: {cur_scope!r} vs {scope!r}")


def compare_coverage(before: dict, after: dict) -> dict:
    scope_b = before.get("metric_scope", "actor-frames")
    scope_a = after.get("metric_scope", "actor-frames")
    if scope_b != scope_a:
        # If one side filtered out non-human entries (human-clip-layers) and the other was all-human
        # (actor-frames), normalize both sides to human-clip-layers for an apples-to-apples delta.
        target_scope = "human-clip-layers" if "human-clip-layers" in (scope_b, scope_a) else scope_b
        before = _with_scope(before, target_scope)
        after = _with_scope(after, target_scope)
        scope = target_scope
    else:
        scope = scope_b

    sb = summarize_coverage(before, top_n=50)
    sa = summarize_coverage(after, top_n=50)
    delta_paths = {}
    for p in PATHS:
        delta_paths[p] = round(sa["paths"][p]["visible_pct"] - sb["paths"][p]["visible_pct"], 2)
    before_legacy = {e["key"] for e in before["entries"] if e["path"] == "legacy-bip01"}
    before_native = {e["key"] for e in before["entries"] if e["path"] == "xsoma-native"}
    after_native = {e["key"] for e in after["entries"] if e["path"] == "xsoma-native"}
    migrated = sorted((before_legacy & after_native) - before_native)
    return {
        "metric_scope": scope,
        "before_xsoma_pct": sb["xsoma_total_pct"],
        "after_xsoma_pct": sa["xsoma_total_pct"],
        "delta_xsoma_pct": round(sa["xsoma_total_pct"] - sb["xsoma_total_pct"], 2),
        "delta_path_pct": delta_paths,
        "newly_native_clips": migrated,
    }


def format_markdown(summary: dict) -> str:
    lines: List[str] = []
    scope_label = (
        "Итого времени клип-слоёв (люди)"
        if summary.get("metric_scope") == "human-clip-layers"
        else "Итого видимого времени"
    )
    lines.append(
        f"**{scope_label}:** `{summary['total_visible_sec']:.2f} s` | "
        f"**X-SOMA (2A + 2B):** `{summary['xsoma_total_pct']:.2f}%` | "
        f"**Уникальных клипов:** `{summary['unique_clips']}` (legacy: `{summary['legacy_unique_clips']}`)"
    )
    lines.append("")
    lines.append("### Распределение по бэкендам")
    lines.append("| Путь | Видимое время, с | Активное время, с | Кадров | Доля, % |")
    lines.append("| --- | ---: | ---: | ---: | ---: |")
    for p in PATHS:
        info = summary["paths"][p]
        lines.append(
            f"| `{p}` | {info['visible_time_sec']:.3f} | {info['active_time_sec']:.3f} | "
            f"{info['visible_frames']} | {info['visible_pct']:.2f}% |"
        )
    if summary["legacy_categories"]:
        lines.append("")
        lines.append("### Оставшийся `legacy-bip01` по категориям")
        lines.append("| Категория | Клипов | Видимое время, с | Доля legacy, % | Доля всего, % |")
        lines.append("| --- | ---: | ---: | ---: | ---: |")
        for c in summary["legacy_categories"]:
            lines.append(
                f"| `{c['category']}` | {c['clips']} | {c['visible_time_sec']:.3f} | "
                f"{c['legacy_pct']:.2f}% | {c['total_pct']:.2f}% |"
            )
    if summary["top_legacy"]:
        lines.append("")
        lines.append(f"### Топ-{len(summary['top_legacy'])} клипов `legacy-bip01` по видимому времени")
        lines.append("| # | Ключ | Категория | Видимое, с | Вызовов | Доля всего, % | Накопл. legacy, % |")
        lines.append("| ---: | --- | --- | ---: | ---: | ---: | ---: |")
        for idx, e in enumerate(summary["top_legacy"], 1):
            lines.append(
                f"| {idx} | `{e['key']}` | `{e['category']}` | {e['visible_time_sec']:.3f} | "
                f"{e['eval_count']} | {e['total_pct']:.2f}% | {e['cum_legacy_pct']:.2f}% |"
            )
    if summary["top_xsoma"]:
        lines.append("")
        lines.append("### Активные X-SOMA клипы (`motionmatch` / `xsoma-native`)")
        lines.append("| Ключ | Путь | Видимое, с | Кадров | Доля всего, % |")
        lines.append("| --- | --- | ---: | ---: | ---: |")
        for e in summary["top_xsoma"]:
            lines.append(
                f"| `{e['key']}` | `{e['path']}` | {e['visible_time_sec']:.3f} | "
                f"{e['visible_frames']} | {e['total_pct']:.2f}% |"
            )
    return "\n".join(lines)


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Analyze Jivat JIVAT_ANIM_COVERAGE JSON dumps")
    ap.add_argument("files", nargs="*", type=Path, help="One or more gothic-anim-coverage JSON files")
    ap.add_argument("--compare", nargs=2, type=Path, metavar=("BEFORE", "AFTER"), help="Compare two coverage dumps")
    ap.add_argument("--humans-only", action="store_true", help="Filter strictly to HUMANS*/LOCOMATCH/PARKOUR keys")
    ap.add_argument("--top", type=int, default=30, help="Number of top clips to display (default: 30)")
    ap.add_argument("--json", action="store_true", help="Emit JSON instead of markdown")
    args = ap.parse_args(argv)

    if args.compare:
        diff = compare_coverage(
            load_coverage([args.compare[0]], humans_only=args.humans_only),
            load_coverage([args.compare[1]], humans_only=args.humans_only),
        )
        print(json.dumps(diff, ensure_ascii=False, indent=2))
        return 0

    if not args.files:
        ap.error("provide at least one coverage JSON file or --compare BEFORE AFTER")

    cov = load_coverage(args.files, humans_only=args.humans_only)
    summary = summarize_coverage(cov, top_n=args.top)
    if args.json:
        print(json.dumps(summary, ensure_ascii=False, indent=2))
    else:
        print(format_markdown(summary))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
