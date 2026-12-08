"""Automated AAA pass/fail garment verification gate for SOMA-X outfits and armors.

Evaluates a fitted garment mesh + 6-pose DQS audit report against explicit engineering budgets:
- Rest-pose skin-to-garment clearance & torso depth envelope
- Rigid metallic hardware edge strain (belt buckles / plates <= 2.0%)
- 6-pose extreme DQS deformation audit (post-tuck penetration & edge stretch ratio)
- Engine mesh budgets (triangles <= 45k, vertices <= 65,535 16-bit MDM limit, draw calls <= 4)

Usage (standalone gate on an exported run directory):
    python3 -m character_tool.body.soma.verify_garment --run ~/.local/share/gothic-ai/soma-x/hero-run-1 --fail-on-error
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .soma_garment_fit import BodySurfaceSDF, find_rigid_clusters, measure_rigid_cluster_strain


@dataclass(frozen=True)
class GarmentGateThresholds:
    """Pass/fail acceptance thresholds for SOMA-X medieval garments & armors."""

    max_tris: int = 45000
    max_verts: int = 65535
    max_draw_calls: int = 4
    max_torso_depth_cm: float = 29.0
    max_rigid_strain_pct: float = 2.0
    max_rest_penetration_pct: float = 1.5
    max_pose_penetration_mm: float = 16.0
    max_pose_stretch_p99: float = 5.5


def verify_garment(
    outfit_co_orig: np.ndarray,
    outfit_co_fitted: np.ndarray,
    outfit_tri_v: np.ndarray,
    body_co: np.ndarray,
    *,
    body_tris: np.ndarray | None = None,
    pose_audit: dict | None = None,
    tri_l: np.ndarray | None = None,
    uv: np.ndarray | None = None,
    metallic_path: Path | None = None,
    metallic_img: np.ndarray | None = None,
    draw_calls: int = 2,
    thresholds: GarmentGateThresholds = GarmentGateThresholds(),
) -> dict:
    """Evaluate a fitted garment against AAA clearance, hardware-rigidity, pose, and budget gates."""
    orig = np.asarray(outfit_co_orig, dtype=np.float64)
    fitted = np.asarray(outfit_co_fitted, dtype=np.float64)
    tri_v = np.asarray(outfit_tri_v, dtype=np.int64)
    body = np.asarray(body_co, dtype=np.float64)

    n_verts = len(fitted)
    n_tris = len(tri_v)
    if tri_l is not None and uv is not None:
        flat_v = tri_v.ravel()
        flat_uv = np.round(np.asarray(uv, dtype=np.float64)[np.asarray(tri_l, dtype=np.int64).ravel()] * 1e5)
        wedge_key = np.c_[flat_v, flat_uv]
        n_wedges = int(len(np.unique(wedge_key, axis=0)))
    else:
        n_wedges = n_verts

    # 1. Rest-pose SDF clearance & torso depth
    sdf = BodySurfaceSDF(body, body_tris)
    signed_d, p_near, _ = sdf.query(fitted, k=4)
    near_m = np.linalg.norm(fitted - p_near, axis=1) < 8.5
    rest_pen_count = int(((signed_d < -0.15) & near_m).sum())
    rest_pen_pct = round(100.0 * rest_pen_count / max(int(near_m.sum()), 1), 3)
    p01_clear_mm = round(float(np.percentile(signed_d[near_m], 1.0) * 10.0) if near_m.any() else 0.0, 2)

    y_min_b, y_max_b = float(body[:, 1].min()), float(body[:, 1].max())
    b_h = max(y_max_b - y_min_b, 50.0)
    y_norm = (fitted[:, 1] - y_min_b) / b_h
    mc = (y_norm >= 0.69) & (y_norm <= 0.81) & (np.abs(fitted[:, 0]) <= 18.0)
    torso_depth_cm = (
        round(float(np.percentile(fitted[mc, 2], 98.0) - np.percentile(fitted[mc, 2], 2.0)), 2)
        if mc.any()
        else 0.0
    )

    # 2. Metallic hardware rigid-cluster strain
    clusters = find_rigid_clusters(
        n_verts,
        tri_v,
        orig,
        tri_l=tri_l,
        uv=uv,
        metallic_path=metallic_path,
        metallic_img=metallic_img,
    )
    rigid_strain_pct = measure_rigid_cluster_strain(orig, fitted, tri_v, clusters)

    # 3. 6-pose DQS audit summary
    max_pose_pen_mm = 0.0
    max_pose_stretch_p99 = 1.0
    if pose_audit and isinstance(pose_audit.get("after"), dict):
        for pstats in pose_audit["after"].values():
            max_pose_pen_mm = max(max_pose_pen_mm, float(pstats.get("max_penetration_mm", 0.0)))
            g_str = pstats.get("garment_stretch")
            if isinstance(g_str, dict) and "p99" in g_str:
                max_pose_stretch_p99 = max(max_pose_stretch_p99, float(g_str["p99"]))
            elif "max_stretch_ratio" in pstats:
                max_pose_stretch_p99 = max(max_pose_stretch_p99, float(pstats["max_stretch_ratio"]))

    # 4. Gate evaluation
    failures: list[str] = []
    if n_tris > thresholds.max_tris:
        failures.append(f"tris {n_tris} > {thresholds.max_tris}")
    if n_verts > thresholds.max_verts:
        failures.append(f"verts {n_verts} > {thresholds.max_verts}")
    if n_wedges > thresholds.max_verts:
        failures.append(f"wedges {n_wedges} > {thresholds.max_verts}")
    if draw_calls > thresholds.max_draw_calls:
        failures.append(f"draw_calls {draw_calls} > {thresholds.max_draw_calls}")
    if torso_depth_cm > thresholds.max_torso_depth_cm:
        failures.append(f"torso_depth_cm {torso_depth_cm} > {thresholds.max_torso_depth_cm}")
    if rigid_strain_pct > thresholds.max_rigid_strain_pct:
        failures.append(f"rigid_strain_pct {rigid_strain_pct} > {thresholds.max_rigid_strain_pct}")
    if rest_pen_pct > thresholds.max_rest_penetration_pct:
        failures.append(f"rest_penetration_pct {rest_pen_pct} > {thresholds.max_rest_penetration_pct}")
    if pose_audit and max_pose_pen_mm > thresholds.max_pose_penetration_mm:
        failures.append(f"pose_max_penetration_mm {max_pose_pen_mm:.2f} > {thresholds.max_pose_penetration_mm}")
    if pose_audit and max_pose_stretch_p99 > thresholds.max_pose_stretch_p99:
        failures.append(f"pose_garment_stretch_p99 {max_pose_stretch_p99:.2f} > {thresholds.max_pose_stretch_p99}")

    return {
        "passed": len(failures) == 0,
        "failures": failures,
        "metrics": {
            "verts": n_verts,
            "wedges": n_wedges,
            "tris": n_tris,
            "draw_calls": int(draw_calls),
            "torso_depth_cm": torso_depth_cm,
            "rest_penetration_verts": rest_pen_count,
            "rest_penetration_pct": rest_pen_pct,
            "p01_clearance_mm": p01_clear_mm,
            "rigid_clusters": len(clusters),
            "rigid_max_strain_pct": rigid_strain_pct,
            "pose_max_penetration_mm": round(max_pose_pen_mm, 2),
            "pose_garment_stretch_p99": round(max_pose_stretch_p99, 3),
        },
    }


def write_garment_verify(report: dict, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    ap = argparse.ArgumentParser(description="Verify SOMA-X fitted garment clearance, hardware rigidity, and pose budgets.")
    ap.add_argument("--run", type=Path, required=True, help="SOMA-X run directory containing fitted_soma.npz & outfit_v9.npz")
    ap.add_argument("--outfit-npz", type=str, default="outfit_v9.npz", help="Garment NPZ filename inside --run")
    ap.add_argument("--layer", default="leather", choices=("cloth", "leather", "armor"))
    ap.add_argument("--refit", action="store_true", help="Dry-run auto fitting instead of checking exported outfit_fitted.npz")
    ap.add_argument("--out", type=Path, default=None, help="Output JSON report path (default: <run>/garment_verify.json)")
    ap.add_argument("--fail-on-error", action="store_true", help="Exit with code 1 if any verification gate fails")
    args = ap.parse_args()

    from .soma_garment_fit import fit_garment_to_body

    fitted = np.load(args.run / "fitted_soma.npz", allow_pickle=True)
    outfit = np.load(args.run / args.outfit_npz, allow_pickle=True)
    met_path = args.run / "bake" / "outfit_metallic.png"
    exported_fit_path = args.run / "outfit_fitted.npz"
    pose_path = args.run / "pose_audit.json"

    fit_rep: dict | None = None
    if not args.refit and exported_fit_path.is_file():
        exp_d = np.load(exported_fit_path, allow_pickle=True)
        co_fit = exp_d["co"]
        pose_audit = json.loads(pose_path.read_text(encoding="utf-8")) if pose_path.is_file() else None
        source_meta = {
            "source": "outfit_fitted.npz",
            "garment_fit": str(exp_d["garment_fit"]) if "garment_fit" in exp_d else "unknown",
            "garment_layer": str(exp_d["garment_layer"]) if "garment_layer" in exp_d else args.layer,
            "archetype": str(exp_d["archetype"]) if "archetype" in exp_d else "unknown",
        }
    else:
        pre_path = args.run / "fitted_soma_pre_sculpt.npz"
        pre_body = np.load(pre_path, allow_pickle=True)["verts_outfit"] if pre_path.is_file() else None
        co_fit, fit_rep = fit_garment_to_body(
            outfit["co"],
            outfit["tri_v"],
            fitted["verts_outfit"],
            body_tris=fitted["triangles"] if "triangles" in fitted else None,
            body_src_co=pre_body,
            layer=args.layer,
            tri_l=outfit["tri_l"],
            uv=outfit["uv"],
            metallic_path=met_path if met_path.is_file() else None,
        )
        # Do not cross-contaminate a dry-run refit with a pose_audit.json from a different export configuration!
        pose_audit = None
        source_meta = {"source": "refit_dry_run", "garment_fit": "auto", "garment_layer": args.layer}

    verdict = verify_garment(
        outfit["co"],
        co_fit,
        outfit["tri_v"],
        fitted["verts_outfit"],
        body_tris=fitted["triangles"] if "triangles" in fitted else None,
        pose_audit=pose_audit,
        tri_l=outfit["tri_l"],
        uv=outfit["uv"],
        metallic_path=met_path if met_path.is_file() else None,
    )
    verdict["export_meta"] = source_meta
    if fit_rep is not None:
        verdict["fit_report"] = fit_rep
    out_path = args.out or (args.run / "garment_verify.json")
    write_garment_verify(verdict, out_path)
    print(json.dumps(verdict, indent=2))
    if args.fail_on_error and not verdict["passed"]:
        sys.exit(1)


if __name__ == "__main__":
    main()
