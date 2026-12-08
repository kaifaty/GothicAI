#!/usr/bin/env python3
"""3-Layer Automated Flora Critic CLI (mirrors character_tool/head/ict/verify_likeness.py).

Layers:
  1. Local CPU 3D/LOD/PBR Critic (`flora_verify_geom.py`, ~1-2s, zero GPU)
  2. Neural DINOv2 + Silhouette + CIELAB Critic (`POST <GOTHIC_LIKENESS_URL>/compare-dino`, 0 MB extra VRAM)
  3. Optional Multimodal VLM Critic (`--vlm`, reviews 6-panel `flora_audit_sheet.jpg` via botanical rubric)

Usage:
  python3 verify_flora.py --gflm meshes.bin --species fern \
      --albedo albedo.png --normal normal.png --orm orm.png \
      --concept ref.jpg --out <dir> [--render-sheet] [--vlm] [--strict]
  python3 verify_flora.py --glb model.glb --albedo albedo.png --normal normal.png --orm orm.png \
      --concept ref.jpg --out <dir> [--render-sheet] [--vlm]

Produces in <out>:
  - flora_report.json       Machine-readable PASS/WARN/FAIL metrics + actionable defect diagnoses
  - flora_report.md         Compact Markdown table ready for PR / human review
  - flora_audit_sheet.jpg   6-panel visual comparison sheet (stamped with overall verdict)
"""
from __future__ import annotations

import argparse
import base64
import io
import json
import os
import shutil
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import flora_verify_geom as geom  # noqa: E402

# Calibrated Layer-2 DINOv2 + Silhouette + CIELAB thresholds for flora (calibrated on v2..v5 real assets)
DEFAULT_NEURAL_THRESHOLDS: dict[str, tuple[float, float, bool]] = {
    # metric_key: (warn, fail, higher_is_worse)
    "dinov2_global_cls": (0.62, 0.48, False),
    "dinov2_patch_fg": (0.44, 0.32, False),
    "dinov2_top_canopy": (0.40, 0.28, False),
    "silhouette_iou": (0.28, 0.18, False),
    "silhouette_aspect_dev": (0.36, 0.58, True),
    "silhouette_fill_diff": (0.18, 0.30, True),
    "palette_delta_e": (28.0, 40.0, True),
    "palette_chroma_de": (26.0, 38.0, True),
}

FLOWER_SPECIES = {"daisy", "buttercup", "clover", "cornflower", "poppy", "yarrow"}

VLM_RUBRIC_PROMPT = """You are a strict AAA botanical 3D environment art critic for a Gothic II remaster (weathered Central European medieval woodland/meadow style — realistic earthy tones, never plastic or cartoon neon).

Inspect the 6-panel Flora Audit Sheet:
  Top row: [Concept/Ref | 3D Front (Sunlit) | 3D Side 90 deg]
  Bottom row: [3D Top-Down 82 deg | 2x Close-Up Macro | Forest Shade Test]

Also consider these objective Layer 1/2 metrics:
{metrics_summary}

Return ONLY valid JSON with this exact schema:
{{
  "verdict": "PASS" | "WARN" | "FAIL",
  "scores": {{
    "volume_3d": 1-5,
    "silhouette_and_stems": 1-5,
    "texture_realism": 1-5,
    "gothic_palette": 1-5
  }},
  "defects": ["concise concrete defect string, or empty list"],
  "fix_plan": ["concise actionable fix string, or empty list"]
}}

Fail criteria:
- Flat billboard / banana-leaf merged sheet seen in Side or Top-Down panel
- Floating detached shards/glumes in mid-air
- Smooth plastic / neon-green procedural look lacking veins/weathering in Macro panel
- Crushed black unreadable silhouette in Forest Shade panel
"""


def discover_likeness_url(explicit: str | None = None) -> str | None:
    """Resolve GOTHIC_LIKENESS_URL from CLI arg, env, or nearest .env file."""
    if explicit:
        return explicit.rstrip("/")
    env_val = os.environ.get("GOTHIC_LIKENESS_URL", "").strip()
    if env_val:
        return env_val.rstrip("/")
    for start in (Path.cwd(), Path(__file__).resolve(), Path("/Volumes/DevSSD/Dev/projects/gothic")):
        d = start if start.is_dir() else start.parent
        while d != d.parent:
            env_f = d / ".env"
            if env_f.is_file():
                for line in env_f.read_text(errors="ignore").splitlines():
                    s = line.strip()
                    if s.startswith("export "):
                        s = s[7:].strip()
                    if s.startswith("GOTHIC_LIKENESS_URL="):
                        val = s.split("=", 1)[1].strip().strip('"').strip("'")
                        if val:
                            return val.rstrip("/")
            d = d.parent
    return None


def _encode_file_b64(path: Path, max_side: int = 1280) -> str:
    with Image.open(path) as im:
        rgb = im.convert("RGB")
        if max(rgb.size) > max_side:
            rgb.thumbnail((max_side, max_side), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        rgb.save(buf, format="JPEG", quality=92)
        return base64.b64encode(buf.getvalue()).decode("ascii")


def call_remote_compare_dino(
    url: str,
    concept_path: Path,
    render_path: Path,
    *,
    timeout: float = 25.0,
) -> dict[str, Any]:
    """Call `POST <url>/compare-dino` on the dev-ubuntu GPU likeness microservice (0 MB extra VRAM)."""
    payload = json.dumps({
        "concept_b64": _encode_file_b64(concept_path),
        "render_b64": _encode_file_b64(render_path),
    }).encode("utf-8")
    req = urllib.request.Request(
        f"{url}/compare-dino",
        data=payload,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


def evaluate_neural_checks(
    remote: dict[str, Any],
    thresholds: dict[str, tuple[float, float, bool]] = DEFAULT_NEURAL_THRESHOLDS,
) -> list[dict[str, Any]]:
    """Convert raw `/compare-dino` response into structured PASS/WARN/FAIL checks."""
    checks: list[dict[str, Any]] = []

    def _add(key: str, val: float | None, detail: str = "") -> None:
        if val is None or key not in thresholds:
            return
        warn, fail, hi_bad = thresholds[key]
        op = "<=" if hi_bad else ">="
        checks.append({
            "name": key,
            "value": round(float(val), 4),
            "threshold": f"{op} {warn} (FAIL {'>' if hi_bad else '<'} {fail})",
            "status": geom.status_of(float(val), warn=warn, fail=fail, higher_is_worse=hi_bad),
            "detail": detail,
        })

    dino = remote.get("dinov2") or {}
    _add("dinov2_global_cls", dino.get("global_cls_cosine"), "DINOv2-small global CLS cosine vs concept")
    _add("dinov2_patch_fg", dino.get("patch_fg_cosine"), "DINOv2-small foreground patch cosine")
    bands = dino.get("band_cosines") or {}
    _add("dinov2_top_canopy", bands.get("top_canopy"), "DINOv2-small top canopy band cosine")

    sil = remote.get("silhouette") or {}
    _add("silhouette_iou", sil.get("iou"), "tight-framed silhouette IoU")
    _add("silhouette_aspect_dev", sil.get("aspect_ratio_dev"), "aspect ratio deviation vs concept")
    _add("silhouette_fill_diff", sil.get("fill_ratio_diff"), "silhouette density diff (catches solid vs lacy)")

    col = remote.get("color_lab") or {}
    _add("palette_delta_e", col.get("delta_e"), "foreground median CIELAB Delta-E")
    _add("palette_chroma_de", col.get("chroma_de"), "foreground chromatic Delta-E (a*, b*)")
    return checks


def call_vlm_critic(
    sheet_path: Path,
    metrics_summary: str,
    *,
    api_url: str | None = None,
    model: str | None = None,
    timeout: float = 60.0,
) -> dict[str, Any]:
    """Optional Layer-3 VLM botanical critic over an OpenAI-compatible vision chat endpoint."""
    url = (api_url or os.environ.get("GOTHIC_FLORA_VLM_URL", "")).strip()
    api_key = os.environ.get("GOTHIC_FLORA_VLM_API_KEY") or os.environ.get("OPENAI_API_KEY") or ""
    if not url and api_key:
        url = "https://api.openai.com/v1/chat/completions"
    if not url:
        return {"status": "SKIPPED", "reason": "No VLM endpoint configured (set GOTHIC_FLORA_VLM_URL or OPENAI_API_KEY)"}

    mdl = model or os.environ.get("GOTHIC_FLORA_VLM_MODEL", "gpt-4o-mini")
    img_b64 = _encode_file_b64(sheet_path, max_side=1536)
    prompt = VLM_RUBRIC_PROMPT.format(metrics_summary=metrics_summary)
    body = {
        "model": mdl,
        "temperature": 0.0,
        "max_tokens": 500,
        "messages": [
            {
                "role": "user",
                "content": [
                    {"type": "text", "text": prompt},
                    {"type": "image_url", "image_url": {"url": f"data:image/jpeg;base64,{img_b64}"}},
                ],
            }
        ],
    }
    headers = {"Content-Type": "application/json"}
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    req = urllib.request.Request(url, data=json.dumps(body).encode("utf-8"), headers=headers, method="POST")
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        raw = json.loads(resp.read().decode("utf-8"))
    content = raw["choices"][0]["message"]["content"]
    # Strip optional markdown code fences
    text = content.strip()
    if text.startswith("```"):
        lines = text.splitlines()
        text = "\n".join(lines[1:-1] if lines[-1].strip().startswith("```") else lines[1:]).strip()
    parsed = json.loads(text)
    parsed["model"] = mdl
    return parsed


def _crop_gflm_tile(atlas_path: Path, species_idx: int) -> np.ndarray:
    """Slice one 1024x1024 LOD0 tile from a 4x4 4K GFLM atlas (species 0..9)."""
    arr = geom.load_image_array(atlas_path, mode="RGBA" if "orm" in atlas_path.name.lower() else "RGB")
    h, w = arr.shape[:2]
    if h >= 2048 and w >= 2048:
        ts = w // 4
        r, c = divmod(species_idx, 4)
        return arr[r * ts : (r + 1) * ts, c * ts : (c + 1) * ts]
    return arr


def _remap_gflm_uv_to_tile(uv: np.ndarray, species_idx: int) -> np.ndarray:
    """Map global 4K atlas UVs for LOD0 cell (0..9) back into local [0..1] tile coordinates."""
    r, c = divmod(species_idx, 4)
    u = np.clip(uv[:, 0] * 4.0 - c, 0.0, 1.0)
    # In build_flora_mesh_pack.py: row 0 is at top of PNG -> atlas V in [0..0.25] (or flipped in shader)
    v_top = uv[:, 1]
    if float(v_top.mean()) > 0.5 and r < 2:
        v_top = 1.0 - v_top
    v = np.clip(v_top * 4.0 - r, 0.0, 1.0)
    return np.stack([u, 1.0 - v], axis=-1)


def _compose_audit_sheet(out_dir: Path, panels: list[tuple[str, Path | None]], size: int, title: str) -> Path:
    cols, rows = 3, 2
    header_h = 34
    cell_h = size + 26
    sheet = Image.new("RGB", (cols * size, header_h + rows * cell_h), (28, 30, 32))
    draw = ImageDraw.Draw(sheet)
    draw.text((12, 9), title, fill=(235, 240, 232))

    for idx, (label, path) in enumerate(panels[:6]):
        r, c = divmod(idx, cols)
        x0, y0 = c * size, header_h + r * cell_h
        if path is not None and path.is_file():
            with Image.open(path) as im:
                rgb = im.convert("RGB")
                rgb.thumbnail((size, size), Image.Resampling.LANCZOS)
                tile = Image.new("RGB", (size, size), (85, 85, 85))
                ox = (size - rgb.width) // 2
                oy = (size - rgb.height) // 2
                tile.paste(rgb, (ox, oy))
        else:
            tile = Image.new("RGB", (size, size), (56, 58, 60))
            td = ImageDraw.Draw(tile)
            td.text((size // 2 - 48, size // 2 - 6), "(no reference)", fill=(180, 180, 180))
        sheet.paste(tile, (x0, y0 + 26))
        draw.rectangle([x0, y0, x0 + size - 1, y0 + 25], fill=(40, 44, 42))
        draw.text((x0 + 10, y0 + 6), label, fill=(225, 232, 220))

    out_path = out_dir / "flora_audit_sheet.jpg"
    sheet.save(out_path, format="JPEG", quality=92)
    return out_path


def _stamp_verdict_banner(sheet_path: Path, verdict: str, checks: list[dict[str, Any]]) -> None:
    if not sheet_path.is_file():
        return
    palette = {"PASS": (34, 130, 62), "WARN": (184, 128, 22), "FAIL": (185, 42, 42)}
    bg = palette.get(verdict, (70, 70, 70))
    n_pass = sum(1 for c in checks if c["status"] == "PASS")
    n_warn = sum(1 for c in checks if c["status"] == "WARN")
    n_fail = sum(1 for c in checks if c["status"] == "FAIL")
    with Image.open(sheet_path) as im:
        rgb = im.convert("RGB")
        draw = ImageDraw.Draw(rgb)
        tag = f" {verdict}  ({n_pass} pass / {n_warn} warn / {n_fail} fail) "
        tw = len(tag) * 7 + 16
        x0 = max(0, rgb.width - tw - 10)
        draw.rectangle([x0, 4, rgb.width - 6, 28], fill=bg)
        draw.text((x0 + 8, 9), tag, fill=(255, 255, 255))
        rgb.save(sheet_path, format="JPEG", quality=92)


def _format_markdown(report: dict[str, Any]) -> str:
    lines = [
        f"# Flora Critic Report — `{report['subject']}`",
        "",
        f"**Overall verdict:** `{report['verdict']}`  ",
        f"**Checks:** {report['counts']['PASS']} PASS · {report['counts']['WARN']} WARN · {report['counts']['FAIL']} FAIL",
        "",
        "## Metrics",
        "",
        "| Layer | Metric | Value | Threshold | Status | Detail |",
        "|---|---|---|---|---|---|",
    ]
    for c in report["checks"]:
        lines.append(
            f"| {c.get('layer', 'L1')} | `{c['name']}` | `{c['value']}` | `{c['threshold']}` | **{c['status']}** | {c.get('detail', '')} |"
        )
    if report["diagnoses"]:
        lines += ["", "## Actionable Diagnoses", ""]
        for d in report["diagnoses"]:
            lines.append(f"- **[{d['severity']}] `{d['code']}`**: {d['action']}")
    if report.get("vlm") and report["vlm"].get("verdict"):
        vlm = report["vlm"]
        lines += [
            "",
            f"## Layer 3 — VLM Critic (`{vlm.get('model', 'vlm')}`)",
            "",
            f"- Verdict: **{vlm['verdict']}**, scores: `{vlm.get('scores')}`",
        ]
        for df in vlm.get("defects") or []:
            lines.append(f"- Defect: {df}")
        for fp in vlm.get("fix_plan") or []:
            lines.append(f"- Fix: {fp}")
    lines.append("")
    return "\n".join(lines)


def run_verify(args: argparse.Namespace) -> dict[str, Any]:
    out_dir: Path = args.out
    out_dir.mkdir(parents=True, exist_ok=True)
    all_checks: list[dict[str, Any]] = []
    geom_summary: dict[str, Any] = {}
    pbr_summary: dict[str, Any] = {}

    subject_label = args.label
    species_idx: int | None = None
    v0 = f0 = uv0 = v1 = f1 = None
    is_flower = bool(args.is_flower)

    # 1. Load 3D geometry
    if args.gflm is not None:
        s = args.species.strip().lower()
        species_idx = int(s) if s.isdigit() else geom.SPECIES_NAMES.index(s)
        sp_name = geom.SPECIES_NAMES[species_idx]
        subject_label = subject_label or f"gflm:{sp_name}"
        if sp_name in FLOWER_SPECIES:
            is_flower = True
        g = geom.load_gflm_species(args.gflm, species_idx)
        v0, f0, uv0 = g["lod0"]["v"], g["lod0"]["f"], g["lod0"]["uv"]
        v1, f1 = g["lod1"]["v"], g["lod1"]["f"]
    elif args.npz is not None:
        subject_label = subject_label or args.npz.parent.name
        d = np.load(args.npz)
        v0, f0, uv0 = d["v"], d["f"], d["uv"]
        if args.lod1_npz is not None and args.lod1_npz.is_file():
            d1 = np.load(args.lod1_npz)
            v1, f1 = d1["v"], d1["f"]
    elif args.glb is not None:
        subject_label = subject_label or args.glb.stem
        v0, f0, uv0 = geom.load_glb_mesh(args.glb)
        if args.lod1_glb is not None and args.lod1_glb.is_file():
            v1, f1, _ = geom.load_glb_mesh(args.lod1_glb)
    else:
        subject_label = subject_label or "render-only"

    # Layer 1A: 3D Geometry & LOD1
    if v0 is not None and f0 is not None:
        g_checks, geom_summary = geom.check_mesh_geometry(v0, f0, v_lod1=v1, f_lod1=f1)
        for c in g_checks:
            c["layer"] = "L1-Geom"
        all_checks.extend(g_checks)

    # Layer 1B: PBR Texture calibration
    alb_arr = nrm_arr = orm_arr = None
    uv_local = uv0
    if args.npz is not None:
        d = np.load(args.npz)
        if "alb" in d:
            alb_arr = d["alb"]
        if "nrm" in d:
            nrm_arr = d["nrm"]
        if "orm" in d:
            orm_arr = d["orm"]
    if args.albedo is not None and args.albedo.is_file():
        if species_idx is not None:
            alb_arr = _crop_gflm_tile(args.albedo, species_idx)
            uv_local = _remap_gflm_uv_to_tile(uv0, species_idx) if uv0 is not None else None
        else:
            alb_arr = geom.load_image_array(args.albedo, "RGB")
    if args.normal is not None and args.normal.is_file():
        nrm_arr = _crop_gflm_tile(args.normal, species_idx) if species_idx is not None else geom.load_image_array(args.normal, "RGB")
    if args.orm is not None and args.orm.is_file():
        orm_arr = _crop_gflm_tile(args.orm, species_idx) if species_idx is not None else geom.load_image_array(args.orm, "RGBA")

    if alb_arr is not None:
        p_checks, pbr_summary = geom.check_pbr_textures(
            alb_arr, nrm_arr, orm_arr, uv=uv_local, faces=f0, is_flower=is_flower
        )
        for c in p_checks:
            c["layer"] = "L1-PBR"
        all_checks.extend(p_checks)

    # Optional: render 6-panel audit sheet via headless Blender
    sheet_path = out_dir / "flora_audit_sheet.jpg"
    front_render = args.render
    if args.render_sheet and (args.glb is not None or args.gflm is not None or args.npz is not None):
        blender = os.environ.get("BLENDER", shutil.which("blender") or "/opt/homebrew/bin/blender")
        cmd = [
            blender, "-b", "--python-exit-code", "1", "-P", str(_HERE / "flora_render_sheet.py"), "--",
            "--out-dir", str(out_dir), "--size", str(args.sheet_size), "--label", subject_label,
        ]
        if args.glb is not None:
            cmd += ["--glb", str(args.glb)]
        elif args.gflm is not None:
            cmd += ["--gflm", str(args.gflm), "--species", str(args.species)]
        elif args.npz is not None:
            cmd += ["--npz", str(args.npz)]
        # Write temporary local PNGs if textures came from NPZ only
        alb_for_render = args.albedo
        nrm_for_render = args.normal
        orm_for_render = args.orm
        if alb_for_render is None and alb_arr is not None:
            alb_for_render = out_dir / "_tile_albedo.png"
            Image.fromarray((np.clip(alb_arr, 0, 1) * 255).astype(np.uint8)).save(alb_for_render)
        if nrm_for_render is None and nrm_arr is not None:
            nrm_for_render = out_dir / "_tile_normal.png"
            Image.fromarray((np.clip(nrm_arr, 0, 1) * 255).astype(np.uint8)).save(nrm_for_render)
        if orm_for_render is None and orm_arr is not None:
            orm_for_render = out_dir / "_tile_orm.png"
            Image.fromarray((np.clip(orm_arr, 0, 1) * 255).astype(np.uint8)).save(orm_for_render)
        if alb_for_render is not None and alb_for_render.is_file():
            cmd += ["--albedo", str(alb_for_render)]
        if nrm_for_render is not None and nrm_for_render.is_file():
            cmd += ["--normal", str(nrm_for_render)]
        if orm_for_render is not None and orm_for_render.is_file():
            cmd += ["--orm", str(orm_for_render)]
        if args.concept is not None and args.concept.is_file():
            cmd += ["--concept", str(args.concept)]
        subprocess.run(cmd, check=True)
        first_panel = ("Concept / Ref", args.concept) if (args.concept and args.concept.is_file()) else ("Albedo Tile", alb_for_render)
        panels = [
            first_panel,
            ("3D Front (Sunlit)", out_dir / "front.png"),
            ("3D Side 90 deg", out_dir / "side.png"),
            ("3D Top-Down 82 deg", out_dir / "top.png"),
            ("2x Close-Up Macro", out_dir / "macro.png"),
            ("Forest Shade Test", out_dir / "shade.png"),
        ]
        _compose_audit_sheet(out_dir, panels, args.sheet_size, f"Flora Audit Sheet - {subject_label}")
        if front_render is None and (out_dir / "front.png").is_file():
            front_render = out_dir / "front.png"

    # Layer 2: Remote DINOv2 + Silhouette + CIELAB Critic via gothic-likeness (/compare-dino)
    neural_raw: dict[str, Any] | None = None
    likeness_url = None if args.no_neural else discover_likeness_url(args.likeness_url)
    if likeness_url and args.concept is not None and args.concept.is_file() and front_render is not None and front_render.is_file():
        try:
            neural_raw = call_remote_compare_dino(likeness_url, args.concept, front_render)
            n_checks = evaluate_neural_checks(neural_raw)
            for c in n_checks:
                c["layer"] = "L2-DINOv2"
            all_checks.extend(n_checks)
        except Exception as exc:
            all_checks.append({
                "layer": "L2-DINOv2",
                "name": "likeness_service_reachable",
                "value": 0.0,
                "threshold": "HTTP 200",
                "status": "WARN",
                "detail": f"{likeness_url}/compare-dino error: {exc}",
            })

    diagnoses = geom.diagnose_defects(all_checks)
    if any(c["name"] == "silhouette_fill_diff" and c["status"] == "FAIL" for c in all_checks):
        diagnoses.append({
            "code": "SILHOUETTE_DENSITY_MISMATCH",
            "severity": "FAIL",
            "action": "3D silhouette fill density diverges sharply from concept (e.g., solid merged sheet instead of lacy fronds). Switch to route='lacy_photo'.",
        })

    # Layer 3: Optional VLM Critic over the 6-panel audit sheet
    vlm_res: dict[str, Any] | None = None
    if args.vlm and sheet_path.is_file():
        summary_txt = "\n".join(f"- {c['name']}: {c['value']} ({c['status']})" for c in all_checks)
        try:
            vlm_res = call_vlm_critic(sheet_path, summary_txt, api_url=args.vlm_url, model=args.vlm_model)
            if vlm_res.get("verdict") in ("PASS", "WARN", "FAIL"):
                all_checks.append({
                    "layer": "L3-VLM",
                    "name": "vlm_visual_verdict",
                    "value": vlm_res.get("scores", {}),
                    "threshold": "PASS",
                    "status": vlm_res["verdict"],
                    "detail": "; ".join(vlm_res.get("defects") or ["no defects"]),
                })
        except Exception as exc:
            vlm_res = {"status": "ERROR", "error": str(exc)}

    verdict = geom.overall_verdict(all_checks)
    counts = {
        "PASS": sum(1 for c in all_checks if c["status"] == "PASS"),
        "WARN": sum(1 for c in all_checks if c["status"] == "WARN"),
        "FAIL": sum(1 for c in all_checks if c["status"] == "FAIL"),
    }
    report: dict[str, Any] = {
        "subject": subject_label,
        "verdict": verdict,
        "counts": counts,
        "geometry": geom_summary,
        "pbr": pbr_summary,
        "neural": neural_raw,
        "vlm": vlm_res,
        "checks": all_checks,
        "diagnoses": diagnoses,
        "audit_sheet": str(sheet_path) if sheet_path.is_file() else None,
    }

    if sheet_path.is_file():
        _stamp_verdict_banner(sheet_path, verdict, all_checks)
    (out_dir / "flora_report.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    (out_dir / "flora_report.md").write_text(_format_markdown(report))
    return report


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="3-Layer Automated Flora Critic")
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--gflm", type=Path, default=None, help="Path to GFLM meshes.bin")
    p.add_argument("--species", type=str, default="0", help="Species name or index 0..9 for --gflm")
    p.add_argument("--npz", type=Path, default=None, help="Path to single-species override.npz")
    p.add_argument("--lod1-npz", type=Path, default=None)
    p.add_argument("--glb", type=Path, default=None, help="Path to standalone vob model.glb")
    p.add_argument("--lod1-glb", type=Path, default=None)
    p.add_argument("--albedo", type=Path, default=None)
    p.add_argument("--normal", type=Path, default=None)
    p.add_argument("--orm", type=Path, default=None)
    p.add_argument("--concept", type=Path, default=None, help="Concept / studio reference image")
    p.add_argument("--render", type=Path, default=None, help="Optional pre-rendered front/in-game image")
    p.add_argument("--render-sheet", action="store_true", help="Render 6-panel audit sheet in headless Blender")
    p.add_argument("--sheet-size", type=int, default=512)
    p.add_argument("--label", type=str, default="")
    p.add_argument("--is-flower", action="store_true", help="Enable vivid petal harmony-leak check")
    p.add_argument("--likeness-url", type=str, default=None)
    p.add_argument("--no-neural", action="store_true", help="Skip Layer-2 remote DINOv2 check")
    p.add_argument("--vlm", action="store_true", help="Enable optional Layer-3 VLM critic on audit sheet")
    p.add_argument("--vlm-url", type=str, default=None)
    p.add_argument("--vlm-model", type=str, default=None)
    p.add_argument("--strict", action="store_true", help="Exit non-zero on WARN as well as FAIL")
    return p.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    report = run_verify(args)
    print(
        f"[verify_flora] {report['subject']}: {report['verdict']} "
        f"({report['counts']['PASS']} PASS / {report['counts']['WARN']} WARN / {report['counts']['FAIL']} FAIL)",
        flush=True,
    )
    for d in report["diagnoses"]:
        print(f"  -> [{d['severity']}] {d['code']}: {d['action']}", flush=True)
    if report["verdict"] == "FAIL":
        return 1
    if args.strict and report["verdict"] == "WARN":
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
