"""Automatic character likeness verifier CLI for the ICT-FaceKit head & groom pipeline (issue #2071).

Usage:
  python3 verify_likeness.py --stage pre-game --concept concept_front.png --build-dir <work/build> --out <dir>
  python3 verify_likeness.py --stage in-game  --concept concept_front.png --render front.png --out <dir>
  python3 verify_likeness.py --stage both     --concept concept_front.png --build-dir <work/build> --render front.png --out <dir>

Produces:
  - <out>/likeness_report.json       Machine-readable PASS/WARN/FAIL metrics per layer
  - <out>/likeness_report.md         Compact Markdown table ready for human or grounded VLM review
  - <out>/likeness_audit_sheet.jpg   Visual comparison sheet (Concept | 50/50 | Render | Parsing diff + 3x zones)
"""
from __future__ import annotations

import argparse
import base64
import io
import json
import os
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

_ICT_DIR = Path(__file__).resolve().parent
if str(_ICT_DIR) not in sys.path:
    sys.path.insert(0, str(_ICT_DIR))

import ict_verify_geom as geom  # noqa: E402

# Calibrated neural scoring thresholds (Hero v29, Xardas v4, Diego v6-v10 & cross-character negatives)
DEFAULT_THRESHOLDS: dict[str, tuple[float, float, bool]] = {
    # metric_key: (warn, fail, higher_is_worse)
    "identity_cosine": (0.50, 0.36, False),
    "dinov2_global_cls": (0.74, 0.70, False),
    "dinov2_eyes": (0.87, 0.85, False),
    "dinov2_nasolabial": (0.86, 0.83, False),
    "dinov2_lips_mustache": (0.87, 0.84, False),
    "dinov2_forehead_hairline": (0.65, 0.55, False),
    "parsing_hair_iou": (0.56, 0.45, False),
    "parsing_eyes_iou": (0.55, 0.40, False),
    "parsing_lips_iou": (0.50, 0.36, False),
    "parsing_forehead_skin_leak": (0.18, 0.35, True),
    "parsing_cheek_hair_leak": (0.04, 0.12, True),
    "parsing_head_area_ratio_dev": (0.08, 0.13, True),
    "parsing_head_width_ratio_dev": (0.055, 0.085, True),
    "color_skin_chroma_de": (9.0, 15.0, True),
    "color_skin_delta_e": (22.0, 32.0, True),
    "color_lips_delta_e": (20.0, 30.0, True),
    "color_hair_delta_e": (20.0, 30.0, True),
    "lm_nme_all_ipd": (0.085, 0.130, True),
    "lm_jaw_nme_ipd": (0.085, 0.115, True),
    "lm_chin_height_ratio_dev": (0.045, 0.070, True),
    "lm_jaw_width_ratio_dev": (0.055, 0.085, True),
    "lm_eye_lr_height_asym_ipd": (0.025, 0.045, True),
}


def discover_likeness_url(explicit: str | None = None) -> str | None:
    """Resolve GOTHIC_LIKENESS_URL from CLI arg, env, or nearest repository .env."""
    if explicit:
        return explicit.rstrip("/")
    env_val = os.environ.get("GOTHIC_LIKENESS_URL", "").strip()
    if env_val:
        return env_val.rstrip("/")
    # Walk up from cwd and from script dir looking for .env
    for start in (Path.cwd(), Path(__file__).resolve()):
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


def _encode_file_b64(path: Path) -> str:
    with Image.open(path) as im:
        rgb = im.convert("RGB")
        # Cap longest side to 1600 px so network payload stays compact without losing detail
        if max(rgb.size) > 1600:
            rgb.thumbnail((1600, 1600), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        rgb.save(buf, format="JPEG", quality=93)
        return base64.b64encode(buf.getvalue()).decode("ascii")


def _decode_b64_rgb(b64_str: str) -> np.ndarray:
    with Image.open(io.BytesIO(base64.b64decode(b64_str))) as im:
        return np.asarray(im.convert("RGB"), dtype=np.uint8)


def call_remote_compare(
    url: str,
    concept_path: Path,
    render_path: Path,
    *,
    return_overlays: bool = True,
    timeout: float = 30.0,
) -> dict[str, Any]:
    """Call `POST <url>/compare` on the dev-ubuntu GPU likeness microservice."""
    payload = json.dumps({
        "concept_b64": _encode_file_b64(concept_path),
        "render_b64": _encode_file_b64(render_path),
        "return_overlays": return_overlays,
    }).encode("utf-8")
    req = urllib.request.Request(
        f"{url}/compare",
        data=payload,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


def evaluate_neural_checks(
    remote: dict[str, Any],
    thresholds: dict[str, tuple[float, float, bool]] = DEFAULT_THRESHOLDS,
    *,
    beard_style: str = "auto",
) -> list[dict[str, Any]]:
    """Turn raw GPU microservice response into structured PASS/WARN/FAIL checks."""
    eff_thresholds = dict(thresholds)
    if beard_style.lower() in ("mustache", "full", "beard"):
        # Thick mustache/beard occludes upper lip in CelebAMask-HQ SegFormer; rely on dinov2_lips_mustache for detail
        eff_thresholds["parsing_lips_iou"] = (0.35, 0.22, False)
    checks: list[dict[str, Any]] = []

    def _add(key: str, val: float | None, detail: str = "") -> None:
        if val is None or key not in eff_thresholds:
            return
        warn, fail, hi_bad = eff_thresholds[key]
        op = "<=" if hi_bad else ">="
        checks.append({
            "name": key,
            "value": round(float(val), 4),
            "threshold": f"{op} {warn} (FAIL {'>' if hi_bad else '<'} {fail})",
            "status": geom._status(float(val), warn=warn, fail=fail, higher_is_worse=hi_bad),
            "detail": detail,
        })

    _add("identity_cosine", remote.get("identity_cosine"), "ArcFace w600k_r50 cosine")

    dino = remote.get("dinov2") or {}
    _add("dinov2_global_cls", dino.get("global_cls_cosine"), "DINOv2-small global CLS")
    zcos = dino.get("zone_cosines") or {}
    for zkey in ("eyes", "nasolabial", "lips_mustache", "forehead_hairline"):
        _add(f"dinov2_{zkey}", zcos.get(zkey), f"DINOv2-small {zkey} patch cosine")

    parsing = remote.get("parsing") or {}
    ious = parsing.get("part_iou") or {}
    for pkey in ("hair", "eyes", "lips"):
        _add(f"parsing_{pkey}_iou", ious.get(pkey), f"SegFormer {pkey} mask IoU")
    _add("parsing_forehead_skin_leak", parsing.get("forehead_skin_leak"), "bare skin inside Concept forehead hair band")
    _add("parsing_cheek_hair_leak", parsing.get("cheek_hair_leak"), "hair/beard pixels on Concept bare cheek")
    if parsing.get("head_area_ratio") is not None:
        har = float(parsing["head_area_ratio"])
        _add("parsing_head_area_ratio_dev", abs(har - 1.0), f"render/concept IPD-aligned head mask area = {har:.3f}")
    if parsing.get("head_width_ratio") is not None:
        hwr = float(parsing["head_width_ratio"])
        _add("parsing_head_width_ratio_dev", abs(hwr - 1.0), f"render/concept IPD-aligned head width = {hwr:.3f}")

    clab = parsing.get("color_lab") or {}
    skin_info = clab.get("skin")
    if isinstance(skin_info, dict) and skin_info.get("chroma_de") is not None:
        _add(
            "color_skin_chroma_de",
            skin_info.get("chroma_de"),
            f"illumination-invariant hue da={skin_info.get('delta_a'):+.1f}, db={skin_info.get('delta_b'):+.1f}",
        )
    for ckey in ("skin", "lips", "hair"):
        info = clab.get(ckey)
        if isinstance(info, dict):
            _add(
                f"color_{ckey}_delta_e",
                info.get("delta_e"),
                f"dL={info.get('delta_l'):+.1f}, da={info.get('delta_a'):+.1f}, db={info.get('delta_b'):+.1f}",
            )

    lmg = remote.get("landmarks_geom") or {}
    _add("lm_nme_all_ipd", lmg.get("nme_all_ipd"), "106-pt NME / IPD")
    gnme = lmg.get("group_nme_ipd") or {}
    if "jaw" in gnme:
        _add("lm_jaw_nme_ipd", gnme["jaw"], "33-pt jaw+chin contour NME / IPD")
    props = lmg.get("proportions") or {}
    if "eye_to_chin_ratio" in props:
        ecr = float(props["eye_to_chin_ratio"])
        _add("lm_chin_height_ratio_dev", abs(ecr - 1.0), f"render/concept eye-to-chin height = {ecr:.3f}")
    if "lower_jaw_width_ratio" in props:
        _add(
            "lm_jaw_width_ratio_dev",
            abs(float(props["lower_jaw_width_ratio"]) - 1.0),
            f"render/concept lower jaw width = {props['lower_jaw_width_ratio']:.3f}",
        )
    if "eye_lr_height_asym_ipd" in props:
        _add("lm_eye_lr_height_asym_ipd", props["eye_lr_height_asym_ipd"], "L/R eye opening height diff / IPD")

    return checks


def overall_verdict(checks: list[dict[str, Any]]) -> str:
    if not checks:
        return "FAIL"
    statuses = [c.get("status", "PASS") for c in checks]
    if "FAIL" in statuses:
        return "FAIL"
    if "WARN" in statuses:
        return "WARN"
    return "PASS"


def build_audit_sheet(
    aligned_c: np.ndarray,
    aligned_r: np.ndarray,
    parsing_overlay: np.ndarray | None,
    checks: list[dict[str, Any]],
    verdict: str,
    out_jpg: Path,
) -> None:
    """Save a compact (<1.5 MB) forensic audit sheet: Concept | 50/50 | Render | Parsing + 3 zoomed bands."""
    sz = 512
    split = aligned_c.copy()
    split[:, sz // 2:] = aligned_r[:, sz // 2:]
    split[:, sz // 2 - 1:sz // 2 + 1] = [255, 220, 60]
    p_ov = parsing_overlay if parsing_overlay is not None else aligned_r

    # Top row: 4x 512x512 = 2048x512; Header: 48 px; Bottom row: 3 zoomed strips (eyes, nasolabial, lips)
    header_h = 52
    band_h = 220
    canvas_w = sz * 4
    canvas_h = header_h + sz + band_h + 16
    sheet = Image.new("RGB", (canvas_w, canvas_h), (24, 24, 28))
    draw = ImageDraw.Draw(sheet)

    v_col = {"PASS": (70, 215, 110), "WARN": (240, 185, 50), "FAIL": (235, 75, 75)}.get(verdict, (200, 200, 200))
    n_fail = sum(1 for c in checks if c["status"] == "FAIL")
    n_warn = sum(1 for c in checks if c["status"] == "WARN")
    draw.rectangle([0, 0, canvas_w, header_h], fill=(32, 34, 40))
    draw.text((18, 16), f"LIKENESS VERIFIER: {verdict}  (FAIL={n_fail}, WARN={n_warn}, TOTAL={len(checks)})", fill=v_col)

    tiles = [
        ("CONCEPT (IPD-aligned)", aligned_c),
        ("50/50 SPLIT", split),
        ("RENDER (IPD-aligned)", aligned_r),
        ("PARSING DIFF (G=missing hair, M=extra)", p_ov),
    ]
    for i, (lbl, arr) in enumerate(tiles):
        sheet.paste(Image.fromarray(arr), (i * sz, header_h))
        draw.rectangle([i * sz, header_h, i * sz + sz, header_h + 24], fill=(18, 18, 22))
        draw.text((i * sz + 10, header_h + 5), lbl, fill=(235, 235, 240))

    # Bottom zoomed bands: side-by-side Concept vs Render for Eyes, Nasolabial, Lips
    bands = [
        ("EYES 2.5x", (110, 175, 402, 265)),
        ("NASOLABIAL / CHEEKS", (115, 255, 397, 355)),
        ("LIPS / MUSTACHE", (145, 295, 367, 395)),
    ]
    col_w = canvas_w // 3
    y0_b = header_h + sz + 8
    for bi, (blbl, (x0, y0, x1, y1)) in enumerate(bands):
        bx = bi * col_w
        half_w = (col_w - 16) // 2
        ch = band_h - 28
        crop_c = Image.fromarray(aligned_c[y0:y1, x0:x1]).resize((half_w, ch), Image.Resampling.BICUBIC)
        crop_r = Image.fromarray(aligned_r[y0:y1, x0:x1]).resize((half_w, ch), Image.Resampling.BICUBIC)
        draw.text((bx + 8, y0_b + 2), f"{blbl}  [Concept | Render]", fill=(220, 220, 225))
        sheet.paste(crop_c, (bx + 4, y0_b + 22))
        sheet.paste(crop_r, (bx + 8 + half_w, y0_b + 22))

    sheet.save(out_jpg, format="JPEG", quality=86, optimize=True)


def format_markdown_report(report: dict[str, Any]) -> str:
    lines = [
        f"# Отчёт верификатора похожести: **{report['verdict']}**",
        "",
        f"- Режим: `{report['stage']}`",
        f"- Концепт: `{report['inputs'].get('concept')}`",
    ]
    if report["inputs"].get("render"):
        lines.append(f"- Рендер: `{report['inputs']['render']}`")
    if report["inputs"].get("build_dir"):
        lines.append(f"- Сборка: `{report['inputs']['build_dir']}`")
    if report.get("remote_elapsed_ms") is not None:
        lines.append(f"- GPU-сервис (`dev-ubuntu`): `{report['remote_elapsed_ms']} мс`")
    lines.extend(["", "| Слой / метрика | Значение | Порог | Статус | Детали |", "|---|---:|---|---|---|"])
    for c in report["checks"]:
        val_s = "—" if c["value"] is None else str(c["value"])
        lines.append(f"| `{c['name']}` | `{val_s}` | {c.get('threshold', '')} | **{c['status']}** | {c.get('detail', '')} |")

    fails = [c for c in report["checks"] if c["status"] == "FAIL"]
    warns = [c for c in report["checks"] if c["status"] == "WARN"]
    lines.append("")
    if fails:
        lines.append("## Критичные провалы (FAIL)")
        for c in fails:
            lines.append(f"- **`{c['name']}` = `{c['value']}`** ({c.get('threshold', '')}): {c.get('detail', '')}")
    if warns:
        lines.append("## Предупреждения (WARN)")
        for c in warns:
            lines.append(f"- `{c['name']}` = `{c['value']}` ({c.get('threshold', '')}): {c.get('detail', '')}")
    if not fails and not warns:
        lines.append("Все проверки пройдены (`PASS`).")
    lines.append("")
    return "\n".join(lines)


def run_verification(
    *,
    stage: str,
    concept_path: Path,
    out_dir: Path,
    build_dir: Path | None = None,
    render_path: Path | None = None,
    beard_style: str = "auto",
    eye_style: str = "auto",
    url: str | None = None,
    no_remote: bool = False,
    remote_fn=call_remote_compare,
) -> dict[str, Any]:
    if stage in ("pre-game", "both"):
        if build_dir is None or not build_dir.is_dir():
            raise ValueError(f"--stage {stage} requires an existing --build-dir")
    if stage in ("in-game", "both"):
        if render_path is None or not render_path.is_file():
            raise ValueError(f"--stage {stage} requires an existing --render image")
    if render_path is not None and not render_path.is_file():
        raise ValueError(f"--render image not found: {render_path}")
    if not concept_path.is_file():
        raise ValueError(f"--concept image not found: {concept_path}")

    out_dir.mkdir(parents=True, exist_ok=True)
    checks: list[dict[str, Any]] = []
    remote_raw: dict[str, Any] | None = None
    eye_2d_detail: dict[str, Any] | None = None

    # 1. Pre-game local CPU geometry + texture + groom sanitizers
    if stage in ("pre-game", "both") and build_dir is not None:
        checks.extend(geom.check_3d_geometry(build_dir))
        checks.extend(geom.check_textures(build_dir, eye_style=eye_style))
        checks.extend(geom.check_groom(build_dir, beard_style=beard_style))

    # 2. Remote neural comparison (dev-ubuntu GPU service) — only on an explicit finished portrait render
    target_img = render_path
    resolved_url = None if no_remote else discover_likeness_url(url)
    if target_img is not None and resolved_url:
        remote_raw = remote_fn(resolved_url, concept_path, target_img, return_overlays=True)
        checks.extend(evaluate_neural_checks(remote_raw, beard_style=beard_style))
        # Reuse eye_lines.fit_iris on the IPD-aligned Concept & Render pair
        ov = remote_raw.get("overlays") or {}
        lms = remote_raw.get("aligned_lm106") or {}
        if "aligned_concept_b64" in ov and "aligned_render_b64" in ov and "concept" in lms and "render" in lms:
            al_c = _decode_b64_rgb(ov["aligned_concept_b64"])
            al_r = _decode_b64_rgb(ov["aligned_render_b64"])
            eye_checks, eye_2d_detail = geom.check_2d_eye_lines(al_c, al_r, lms["concept"], lms["render"])
            checks.extend(eye_checks)
            p_ov = _decode_b64_rgb(ov["parsing_overlay_b64"]) if "parsing_overlay_b64" in ov else None
            verdict_now = overall_verdict(checks)
            build_audit_sheet(al_c, al_r, p_ov, checks, verdict_now, out_dir / "likeness_audit_sheet.jpg")
    elif target_img is not None and not no_remote and not resolved_url:
        checks.append({
            "name": "remote_service_url",
            "value": None,
            "threshold": "GOTHIC_LIKENESS_URL configured",
            "status": "WARN",
            "detail": "GOTHIC_LIKENESS_URL not set; skipped GPU ArcFace/Parsing/DINOv2 checks",
        })

    verdict = overall_verdict(checks)
    # Strip bulky base64 overlays from saved JSON report
    remote_clean = None
    if remote_raw is not None:
        remote_clean = {k: v for k, v in remote_raw.items() if k not in ("overlays", "aligned_lm106")}
    report: dict[str, Any] = {
        "verdict": verdict,
        "stage": stage,
        "inputs": {
            "concept": str(concept_path),
            "render": str(target_img) if target_img else None,
            "build_dir": str(build_dir) if build_dir else None,
            "beard_style": beard_style,
        },
        "remote_elapsed_ms": remote_raw.get("elapsed_ms") if remote_raw else None,
        "checks": checks,
        "remote": remote_clean,
        "eye_lines_2d": eye_2d_detail,
    }
    (out_dir / "likeness_report.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    (out_dir / "likeness_report.md").write_text(format_markdown_report(report))
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description="Verify NPC head likeness (pre-game & in-game gates)")
    parser.add_argument("--stage", choices=("pre-game", "in-game", "both"), required=True)
    parser.add_argument("--concept", required=True, help="Path to concept_front.png/jpg")
    parser.add_argument("--build-dir", default=None, help="Path to ICT build dir (for pre-game/both)")
    parser.add_argument("--render", default=None, help="Path to in-game front screenshot (for in-game/both)")
    parser.add_argument("--beard-style", default="auto", choices=("auto", "full", "goatee", "mustache", "none"))
    parser.add_argument("--eye-style", default="auto", choices=("auto", "pale"))
    parser.add_argument("--url", default=None, help="Override GOTHIC_LIKENESS_URL")
    parser.add_argument("--out", required=True, help="Output directory for JSON/MD/sheet")
    parser.add_argument("--no-remote", action="store_true", help="Run local CPU checks only")
    parser.add_argument("--no-fail-exit", action="store_true", help="Exit 0 even when verdict is FAIL")
    args = parser.parse_args()

    if args.stage in ("pre-game", "both") and not args.build_dir:
        parser.error(f"--stage {args.stage} requires --build-dir")
    if args.stage in ("in-game", "both") and not args.render:
        parser.error(f"--stage {args.stage} requires --render")

    try:
        report = run_verification(
            stage=args.stage,
            concept_path=Path(args.concept),
            out_dir=Path(args.out),
            build_dir=Path(args.build_dir) if args.build_dir else None,
            render_path=Path(args.render) if args.render else None,
            beard_style=args.beard_style,
            eye_style=args.eye_style,
            url=args.url,
            no_remote=args.no_remote,
        )
    except ValueError as exc:
        parser.error(str(exc))
    except urllib.error.URLError as exc:
        sys.exit(f"verify_likeness: GPU likeness service unreachable: {exc}")

    print(format_markdown_report(report))
    if report["verdict"] == "FAIL" and not args.no_fail_exit:
        sys.exit(2)


if __name__ == "__main__":
    main()
