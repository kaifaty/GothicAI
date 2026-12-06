"""Local CPU 3D-geometry, texture-bake, groom, and 2D eye-line checks for ICT-FaceKit heads.

Reuses `eye_lines.fit_iris` and skull/proportion checks from `character_tool.head` so every
pre-game and in-game verification catches structural defects (pinched skull, collapsed jaw,
eyelid vertex notch, eyeball penetration, exploded lip Cycles normals, shifted ORM UVs,
misplaced ponytail tie, stray facial hair speckles) in ~2 seconds with zero GPU usage.
"""
from __future__ import annotations

import os
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image
from scipy import ndimage, sparse
from scipy.spatial import cKDTree

_HEAD_DIR = Path(__file__).resolve().parent.parent
_ICT_DIR = Path(__file__).resolve().parent
for _p in (str(_HEAD_DIR), str(_ICT_DIR)):
    if _p not in sys.path:
        sys.path.insert(0, _p)

import eye_lines  # noqa: E402
import ict_io  # noqa: E402

# Canonical ICT-FaceKit iBUG-68 landmark vertex indices (standard fixed ICT topology)
ICT_LM_JAW_LEGACY = (4, 5, 6, 10, 11, 12)
ICT_LM_JAW_CONTOUR = (3, 4, 5, 6, 7, 9, 10, 11, 12, 13)
ICT_LM_EYE_R = slice(36, 42)
ICT_LM_EYE_L = slice(42, 48)
ICT_LM_CHIN = 8


def _status(val: float, warn: float, fail: float, *, higher_is_worse: bool = True) -> str:
    if higher_is_worse:
        if val >= fail:
            return "FAIL"
        if val >= warn:
            return "WARN"
        return "PASS"
    if val <= fail:
        return "FAIL"
    if val <= warn:
        return "WARN"
    return "PASS"


def _graph_laplacian(n_verts: int, tris: np.ndarray) -> sparse.csr_matrix:
    """Uniform graph Laplacian L where (L @ V)[i] = V[i] - mean(neighbors(i))."""
    edges = np.vstack([
        tris[:, [0, 1]], tris[:, [1, 0]],
        tris[:, [1, 2]], tris[:, [2, 1]],
        tris[:, [2, 0]], tris[:, [0, 2]],
    ])
    edges = np.unique(edges, axis=0)
    rows, cols = edges[:, 0], edges[:, 1]
    deg = np.bincount(rows, minlength=n_verts).astype(np.float64)
    inv_deg = np.where(deg > 0, 1.0 / np.maximum(deg, 1.0), 0.0)
    adj = sparse.csr_matrix((inv_deg[rows], (rows, cols)), shape=(n_verts, n_verts))
    return sparse.eye(n_verts, format="csr") - adj


def _load_ict_landmark_indices() -> np.ndarray | None:
    """Load canonical ICT-FaceKit 68-landmark vertex indices if local ICT template is present."""
    candidates = [
        Path(ict_io.ICT_DEFAULT_DIR) / "vertex_indices.json",
        Path.home() / ".local/share/gothic-ai/ict-facekit/FaceXModel/vertex_indices.json",
    ]
    env_dir = os.environ.get("ICT_FACEKIT_DIR")
    if env_dir:
        candidates.insert(0, Path(env_dir) / "vertex_indices.json")
        candidates.insert(1, Path(env_dir) / "FaceXModel/vertex_indices.json")
    for p in candidates:
        if p.is_file():
            import json
            data = json.loads(p.read_text())
            return np.asarray(data["idx_to_landmark_verts"], dtype=np.int32)
    return None


def check_3d_geometry(build_dir: Path) -> list[dict[str, Any]]:
    """Run 3D skull, jaw, eyeball, and eyelid-notch checks on `<build_dir>`."""
    checks: list[dict[str, Any]] = []
    fit_p = build_dir / "ict_fitted.npz"
    if not fit_p.is_file():
        return [{"name": "geom_3d_present", "status": "WARN", "value": None, "detail": f"missing {fit_p}"}]

    fit = np.load(fit_p, allow_pickle=True)
    v_cm = fit["verts_cm"].astype(np.float64)
    v_pca_cm = fit["verts_pca_cm"].astype(np.float64)
    skin_end = ict_io.PARTS["backhead"][1]
    v_skin = v_cm[:skin_end]
    rest_p = build_dir / "head_rest_skin.npz"
    if rest_p.is_file():
        rs = np.load(rest_p, allow_pickle=True)
        if "V_skin_rest" in rs:
            v_skin_rest = ict_io.canon_m_to_ict_cm(rs["V_skin_rest"].astype(np.float64))
            if v_skin_rest.shape == v_skin.shape:
                v_skin = v_skin_rest

    lm_idx = _load_ict_landmark_indices()
    eye_l_a, eye_l_b = ict_io.PARTS["eye_l"]
    eye_r_a, eye_r_b = ict_io.PARTS["eye_r"]
    eye_l_pts = v_cm[eye_l_a:eye_l_b]
    eye_r_pts = v_cm[eye_r_a:eye_r_b]
    eye_l_c = eye_l_pts.mean(axis=0)
    eye_r_c = eye_r_pts.mean(axis=0)
    eye_y_cm = float(0.5 * (eye_l_c[1] + eye_r_c[1]))

    # 1. Cranial vault parietal width (catches pinched cone-head < 14.85 cm like Diego v9!)
    par_mask = (v_skin[:, 1] > eye_y_cm + 2.5) & (v_skin[:, 1] < eye_y_cm + 7.5)
    if par_mask.any():
        par_w = float(v_skin[par_mask, 0].max() - v_skin[par_mask, 0].min())
        checks.append({
            "name": "skull_parietal_width_cm",
            "value": round(par_w, 2),
            "threshold": ">= 14.55 cm (FAIL < 14.25)",
            "status": _status(par_w, warn=14.55, fail=14.25, higher_is_worse=False),
            "detail": "upper cranial vault width above eyes",
        })

    # 2. Skull-above-eyes / face-below-eyes proportion (reusing skull_check.py ratio; requires ICT chin landmark
    # because M_Face extends down the front neck and below-cut vertices would corrupt a mesh-min fallback)
    if lm_idx is not None:
        top_y = float(v_skin[:, 1].max())
        chin_y = float(v_skin[lm_idx[ICT_LM_CHIN], 1])
        skull_ratio = (top_y - eye_y_cm) / max(eye_y_cm - chin_y, 1.0)
        ratio_dev = abs(skull_ratio - 0.96)
        checks.append({
            "name": "skull_above_over_face_below",
            "value": round(skull_ratio, 3),
            "threshold": "0.78..1.18 (ideal ~0.96)",
            "status": _status(ratio_dev, warn=0.18, fail=0.26, higher_is_worse=True),
            "detail": "skull_check vertical head proportion",
        })

    # 3. Eyeball L/R radius symmetry (catches asymmetric eyeballs!)
    r_l = float(np.linalg.norm(eye_l_pts - eye_l_c, axis=1).mean()) * 10.0
    r_r = float(np.linalg.norm(eye_r_pts - eye_r_c, axis=1).mean()) * 10.0
    r_diff = abs(r_l - r_r)
    checks.append({
        "name": "eyeball_lr_radius_diff_mm",
        "value": round(r_diff, 3),
        "threshold": "<= 0.15 mm (FAIL > 0.35)",
        "status": _status(r_diff, warn=0.15, fail=0.35, higher_is_worse=True),
        "detail": f"L={r_l:.2f} mm, R={r_r:.2f} mm",
    })

    # 4. Jaw angle width vs target landmarks & eyelid rim Laplacian spike (catches Diego v9!)
    if lm_idx is not None:
        # Lower jaw gonion span (using exact exported jaw anchors when lm_sel is present)
        if "lm_target_cm" in fit:
            lm_tgt = fit["lm_target_cm"].astype(np.float64)
            jaw_ids: list[int] | None = None
            jaw_tgt_pts = None
            if "lm_sel" in fit:
                lm_sel_arr = fit["lm_sel"].astype(np.int32)
                sel_mask = np.isin(lm_sel_arr, list(ICT_LM_JAW_CONTOUR))
                if int(sel_mask.sum()) >= 4:
                    jaw_ids = lm_sel_arr[sel_mask].tolist()
                    jaw_tgt_pts = lm_tgt[sel_mask]
            elif len(lm_tgt) == 58:  # legacy 52 base + 6 jaw anchors (4,5,6,10,11,12)
                jaw_ids = list(ICT_LM_JAW_LEGACY)
                jaw_tgt_pts = lm_tgt[-6:]
            if jaw_ids is not None and jaw_tgt_pts is not None:
                jaw_fit_w = float(v_skin[lm_idx[jaw_ids], 0].max() - v_skin[lm_idx[jaw_ids], 0].min())
                jaw_tgt_w = float(jaw_tgt_pts[:, 0].max() - jaw_tgt_pts[:, 0].min())
                if jaw_tgt_w > 7.5:
                    jaw_err_mm = abs(jaw_fit_w - jaw_tgt_w) * 10.0
                    checks.append({
                        "name": "jaw_angle_width_err_mm",
                        "value": round(jaw_err_mm, 2),
                        "threshold": "<= 5.0 mm (FAIL > 9.0)",
                        "status": _status(jaw_err_mm, warn=5.0, fail=9.0, higher_is_worse=True),
                        "detail": f"fit={jaw_fit_w:.2f} cm vs target={jaw_tgt_w:.2f} cm",
                    })

        # Eyelid opening L/R height asymmetry on fitted 3D skin
        def _lid_h_mm(sl: slice) -> float:
            pts = v_skin[lm_idx[sl]]
            up_y = 0.5 * (pts[1, 1] + pts[2, 1])
            lo_y = 0.5 * (pts[4, 1] + pts[5, 1])
            return float(up_y - lo_y) * 10.0

        h_l_mm = _lid_h_mm(ICT_LM_EYE_L)
        h_r_mm = _lid_h_mm(ICT_LM_EYE_R)
        lid_asym = abs(h_l_mm - h_r_mm)
        checks.append({
            "name": "eyelid_opening_lr_asym_mm",
            "value": round(lid_asym, 2),
            "threshold": "<= 1.0 mm (FAIL > 1.6)",
            "status": _status(lid_asym, warn=1.0, fail=1.6, higher_is_worse=True),
            "detail": f"L={h_l_mm:.2f} mm, R={h_r_mm:.2f} mm",
        })

        # Eyelid single-vertex spike detector (Laplacian displacement around eye slits)
        mg_p = build_dir / "groom" / "master_guides.npz"
        if mg_p.is_file():
            mg = np.load(mg_p, allow_pickle=True)
            tris_skin = mg["tris_skin"].astype(np.int32)
            lap = _graph_laplacian(skin_end, tris_skin)
            disp_mm = (v_skin - v_pca_cm[:skin_end]) * 10.0
            lap_mag = np.linalg.norm(lap @ disp_mm, axis=1)
            slit_l = v_skin[lm_idx[ICT_LM_EYE_L]].mean(axis=0)
            slit_r = v_skin[lm_idx[ICT_LM_EYE_R]].mean(axis=0)
            # Visible front eyelid margin (z > eye_center + 6.5 mm excludes hidden inner conjunctiva fold)
            eye_rim = (
                ((np.abs(v_skin[:, 0] - slit_l[0]) < 1.35) & (np.abs(v_skin[:, 1] - slit_l[1]) < 0.65)
                 & (v_skin[:, 2] > eye_l_c[2] + 0.65))
                | ((np.abs(v_skin[:, 0] - slit_r[0]) < 1.35) & (np.abs(v_skin[:, 1] - slit_r[1]) < 0.65)
                   & (v_skin[:, 2] > eye_r_c[2] + 0.65))
            )
            if eye_rim.any():
                max_spike = float(lap_mag[eye_rim].max())
                checks.append({
                    "name": "eyelid_rim_spike_max_mm",
                    "value": round(max_spike, 2),
                    "threshold": "<= 1.6 mm (FAIL > 2.3)",
                    "status": _status(max_spike, warn=1.6, fail=2.3, higher_is_worse=True),
                    "detail": "max single-vertex Laplacian displacement on eyelid margin",
                })

    return checks


def check_textures(build_dir: Path, *, eye_style: str = "auto") -> list[dict[str, Any]]:
    """Sanitize baked 4K skin_normal, skin_orm, and eye textures against known Cycles/UV failures."""
    checks: list[dict[str, Any]] = []
    bake_dir = build_dir / "bake"

    # 1. skin_normal.png: OpenGothic DXT5 layout when RGBA (R=G=B=ny, A=nx) or tangent RGB (R=nx, G=ny)
    nrm_p = bake_dir / "skin_normal.png"
    if nrm_p.is_file():
        with Image.open(nrm_p) as im:
            raw = np.asarray(im, dtype=np.float32) / 255.0 * 2.0 - 1.0
        if raw.ndim == 3 and raw.shape[2] == 4:
            nx_map, ny_map = raw[..., 3], raw[..., 1]
        else:
            nx_map, ny_map = raw[..., 0], raw[..., 1]
        h, w = nx_map.shape
        fw = w // 2  # left half is M_Face (2048x2048)
        sx, sy = fw / 2048.0, h / 2048.0

        # Inner closed-lip vermilion core: x=[835..1213], y=[1105..1210] in 2048x2048 M_Face
        lx0, lx1 = int(round(835 * sx)), int(round(1213 * sx))
        ly0, ly1 = int(round(1105 * sy)), int(round(1210 * sy))
        lip_mag = np.hypot(nx_map[ly0:ly1, lx0:lx1], ny_map[ly0:ly1, lx0:lx1])
        exploded_pct = float((lip_mag > 0.70).mean() * 100.0)
        checks.append({
            "name": "lip_normal_exploded_pct",
            "value": round(exploded_pct, 2),
            "threshold": "<= 2.5% (FAIL > 6.0%)",
            "status": _status(exploded_pct, warn=2.5, fail=6.0, higher_is_worse=True),
            "detail": "fraction of inner closed-lip pixels with |nx,ny| > 0.70 (Cycles missed-ray spike)",
        })

        # Bilateral nasolabial fold zones: x=[680..860] & [1188..1368], y=[860..1120]
        ny0, ny1 = int(round(860 * sy)), int(round(1120 * sy))
        nl_l = np.hypot(
            nx_map[ny0:ny1, int(round(680 * sx)):int(round(860 * sx))],
            ny_map[ny0:ny1, int(round(680 * sx)):int(round(860 * sx))],
        )
        nl_r = np.hypot(
            nx_map[ny0:ny1, int(round(1188 * sx)):int(round(1368 * sx))],
            ny_map[ny0:ny1, int(round(1188 * sx)):int(round(1368 * sx))],
        )
        nl_rms = float(np.sqrt(0.5 * (np.mean(nl_l ** 2) + np.mean(nl_r ** 2))))
        checks.append({
            "name": "nasolabial_normal_rms",
            "value": round(nl_rms, 4),
            "threshold": ">= 0.025 (FAIL < 0.014)",
            "status": _status(nl_rms, warn=0.025, fail=0.014, higher_is_worse=False),
            "detail": "sculpted normal relief in bilateral nasolabial fold zone",
        })

    # 2. skin_orm.png: verify lip seam AO / roughness dip is centered near true ICT lip y=289.2 (not y=251!)
    orm_p = bake_dir / "skin_orm.png"
    if orm_p.is_file():
        with Image.open(orm_p) as im:
            orm = np.asarray(im.convert("RGB"), dtype=np.float32)
        oh, ow = orm.shape[:2]
        sy_o = oh / 512.0
        sx_o = (ow // 2) / 512.0
        # Inspect central mouth column x=[220..292], y=[235..315]
        cx0, cx1 = int(round(220 * sx_o)), int(round(292 * sx_o))
        cy0, cy1 = int(round(235 * sy_o)), int(round(315 * sy_o))
        rough_prof = orm[cy0:cy1, cx0:cx1, 1].mean(axis=1)
        min_y_512 = (cy0 + int(np.argmin(rough_prof))) / max(sy_o, 1e-6)
        lip_y_err = abs(min_y_512 - 289.2)
        checks.append({
            "name": "skin_orm_lip_y_err_px",
            "value": round(lip_y_err, 1),
            "threshold": "<= 14.0 px (FAIL > 24.0)",
            "status": _status(lip_y_err, warn=14.0, fail=24.0, higher_is_worse=True),
            "detail": f"lip roughness trough at y={min_y_512:.1f} vs ICT true y=289.2",
        })

    # 3. eye.png: check central pupil darkness (skipped for intentionally pale/glowing necromancer eyes)
    eye_p = bake_dir / "eye.png"
    if eye_p.is_file() and eye_style != "pale":
        with Image.open(eye_p) as im:
            eim = np.asarray(im.convert("RGB"), dtype=np.float32)
        eh, ew = eim.shape[:2]
        c_patch = eim[eh // 2 - 8:eh // 2 + 8, ew // 2 - 8:ew // 2 + 8]
        pupil_lum = float((c_patch @ np.array([0.2126, 0.7152, 0.0722])).mean())
        checks.append({
            "name": "eye_pupil_center_lum",
            "value": round(pupil_lum, 1),
            "threshold": "<= 28.0 (FAIL > 55.0)",
            "status": _status(pupil_lum, warn=28.0, fail=55.0, higher_is_worse=True),
            "detail": "central pupil sRGB luminance in eye.png",
        })

    return checks


def check_groom(build_dir: Path, beard_style: str = "auto") -> list[dict[str, Any]]:
    """Sanitize 3D Hair Curves & facial hair groom: ponytail tie height, ear collision, stray cheek dots."""
    checks: list[dict[str, Any]] = []
    groom_dir = build_dir / "groom"
    mg_p = groom_dir / "master_guides.npz"
    hg_p = groom_dir / "hair_groom.npz"
    bg_p = groom_dir / "beard_groom.npz"
    if not mg_p.is_file():
        return []

    mg = np.load(mg_p, allow_pickle=True)
    ear_bot_z = float(mg["ear_bot_z"])
    p_head = mg["P_head"].astype(np.float64)
    n_head = mg["N_head"].astype(np.float64)
    is_ear = mg["is_ear"].astype(bool)

    if hg_p.is_file():
        hg = np.load(hg_p, allow_pickle=True)
        pts = hg["pts"].astype(np.float64)
        has_pt = bool(hg["has_ponytail"]) if "has_ponytail" in hg else False
        if has_pt and "tie_center" in hg:
            tie_c = hg["tie_center"].astype(np.float64)
            tie_rel_cm = (float(tie_c[2]) - ear_bot_z) * 100.0
            checks.append({
                "name": "ponytail_tie_rel_earlobe_cm",
                "value": round(tie_rel_cm, 2),
                "threshold": "-1.5..+2.4 cm (FAIL > 3.2)",
                "status": _status(abs(tie_rel_cm - 0.5), warn=2.0, fail=2.7, higher_is_worse=True),
                "detail": f"tie_z - ear_bot_z = {tie_rel_cm:+.2f} cm (low-nape earlobe band)",
            })

        # Sample up to 6,000 scalp/nape strands for fast ear-penetration check
        if len(pts) > 0 and is_ear.any():
            rng = np.random.default_rng(0)
            sel = rng.choice(len(pts), min(len(pts), 4000), replace=False)
            sample_pts = pts[sel, 1:, :].reshape(-1, 3)
            tree = cKDTree(p_head)
            _, idx = tree.query(sample_pts)
            near_ear = is_ear[idx]
            sdf = ((sample_pts - p_head[idx]) * n_head[idx]).sum(axis=1)
            pen_pct = float((near_ear & (sdf < -0.0015)).mean() * 100.0)
            checks.append({
                "name": "groom_ear_penetration_pct",
                "value": round(pen_pct, 3),
                "threshold": "<= 0.50% (FAIL > 2.00%)",
                "status": _status(pen_pct, warn=0.50, fail=2.00, higher_is_worse=True),
                "detail": "fraction of sampled hair points penetrating ear mesh > 1.5 mm",
            })

    # Stray facial hair check in nasolabial/cheek zone for mustache-only builds
    if bg_p.is_file() and beard_style == "mustache":
        bg = np.load(bg_p, allow_pickle=True)
        bpts = bg["pts"].astype(np.float64)
        if len(bpts) > 0:
            roots = bpts[:, 0, :]
            # Mustache roots sit below nose; stray dots appear on lateral cheeks (|x| in 3.2..5.4 cm)
            # at nose-to-lip height (z between ear_bot_z - 1.5 cm and ear_bot_z + 2.5 cm, front face y < -0.04)
            stray_zone = (
                (np.abs(roots[:, 0]) > 0.032) & (np.abs(roots[:, 0]) < 0.054)
                & (roots[:, 1] < -0.040)
                & (roots[:, 2] > ear_bot_z - 0.012) & (roots[:, 2] < ear_bot_z + 0.025)
            )
            stray_pct = float(stray_zone.mean() * 100.0)
            checks.append({
                "name": "mustache_stray_cheek_pct",
                "value": round(stray_pct, 3),
                "threshold": "<= 0.80% (FAIL > 2.50%)",
                "status": _status(stray_pct, warn=0.80, fail=2.50, higher_is_worse=True),
                "detail": "facial hair roots landing in bare lateral nasolabial/cheek zone",
            })

            # Isolated stray dot/pimple clusters disconnected from main mustache body (e.g. nasolabial/mouth-corner speckles)
            ms_mask = (np.abs(roots[:, 0]) < 0.050) & (roots[:, 1] < -0.040) & (roots[:, 2] < ear_bot_z + 0.025)
            rm = roots[ms_mask]
            if len(rm) >= 500:
                from scipy.sparse.csgraph import connected_components

                mt = cKDTree(rm)
                graph = mt.sparse_distance_matrix(mt, max_distance=0.0018, output_type="coo_matrix")
                _, labels = connected_components(graph, directed=False)
                counts = np.bincount(labels)
                big = counts >= max(200, int(0.05 * len(rm)))
                island_pct = float(counts[~big].sum() / len(rm) * 100.0)
                n_islands = int((~big).sum())
                checks.append({
                    "name": "mustache_stray_island_pct",
                    "value": round(island_pct, 3),
                    "threshold": "<= 0.05% (FAIL > 0.25%)",
                    "status": _status(island_pct, warn=0.05, fail=0.25, higher_is_worse=True),
                    "detail": f"{n_islands} disconnected speckle islands outside main mustache body",
                })

    return checks


def check_2d_eye_lines(
    aligned_c: np.ndarray,
    aligned_r: np.ndarray,
    lm106_c: np.ndarray,
    lm106_r: np.ndarray,
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    """Measure subpixel iris seating (IrisX, IrisY, radius, color) reusing `eye_lines.fit_iris`."""
    lum_w = np.array([0.2126, 0.7152, 0.0722], dtype=np.float64)
    # InsightFace 2d106det eye corner indices: viewer-left (35=outer, 39=inner), viewer-right (89=inner, 93=outer)
    eye_specs = (
        ("right_subj", list(range(33, 43)), 39, 35),  # viewer-left eye
        ("left_subj", list(range(87, 97)), 89, 93),   # viewer-right eye
    )

    ang_coarse = np.radians(np.r_[np.arange(-30, 31, 6), np.arange(150, 211, 6)])
    ca_c, sa_c = np.cos(ang_coarse), np.sin(ang_coarse)

    def _iris_coarse_seed(l_img: np.ndarray, c0: np.ndarray, r0: float, eye_w: float, eye_h: float) -> np.ndarray:
        """Locate iris center across +/-0.22 eye widths so fit_iris (±0.15*r0) can track large gaze shifts."""
        step = max(0.22 * r0, 1.2)
        d = max(0.10 * r0, 0.8)
        x_lim = max(0.22 * eye_w, 0.30 * r0)
        y_lim = max(0.16 * eye_h, 0.15 * r0)
        best_s = -1e9
        best_c = c0
        for r in (0.85 * r0, r0, 1.15 * r0):
            for dx in np.arange(-x_lim, x_lim + 0.5 * step, step):
                for dy in np.arange(-y_lim, y_lim + 0.5 * step, step):
                    x, y = float(c0[0] + dx), float(c0[1] + dy)
                    out = ndimage.map_coordinates(l_img, [y + (r + d) * sa_c, x + (r + d) * ca_c], order=1)
                    inn = ndimage.map_coordinates(l_img, [y + (r - d) * sa_c, x + (r - d) * ca_c], order=1)
                    s = float(np.sort(out - inn)[len(ang_coarse) // 4:].mean()) - 0.02 * abs(dy)
                    if s > best_s:
                        best_s = s
                        best_c = np.array([x, y], dtype=np.float64)
        return best_c

    def _measure(rgb: np.ndarray, lm: np.ndarray) -> dict[str, dict[str, Any]]:
        img_f = rgb.astype(np.float64)
        l_img = ndimage.gaussian_filter(img_f @ lum_w, 0.6)
        h, w = l_img.shape
        yy, xx = np.mgrid[:h, :w]
        out: dict[str, dict[str, Any]] = {}
        for side, idxs, ic_i, oc_i in eye_specs:
            pts = lm[idxs]
            ic, oc = lm[ic_i], lm[oc_i]
            eye_w = float(np.linalg.norm(oc - ic))
            eye_h = float(pts[:, 1].max() - pts[:, 1].min())
            c0 = pts.mean(axis=0)
            r0 = max(eye_w * 0.24, 4.5)
            c_seed = _iris_coarse_seed(l_img, c0, r0, eye_w, eye_h)
            cx, cy, r = eye_lines.fit_iris(l_img, c_seed, r0)
            # Horizontal fraction from inner canthus (0.0) to outer canthus (1.0)
            e_dir = (oc - ic) / max(eye_w, 1e-6)
            iris_x = float(np.dot(np.array([cx, cy]) - ic, e_dir) / max(eye_w, 1e-6))
            y_top, y_bot = float(pts[:, 1].min()), float(pts[:, 1].max())
            iris_y = float((cy - y_top) / max(y_bot - y_top, 1e-6))
            rr = np.hypot(xx - cx, yy - cy)
            ring = (rr > 0.42 * r) & (rr < 0.85 * r) & (yy >= cy - 0.1 * r)
            iris_rgb = [int(v) for v in np.median(img_f[ring], axis=0).round()] if ring.any() else [0, 0, 0]
            out[side] = {
                "iris_x": round(iris_x, 3),
                "iris_y": round(iris_y, 3),
                "radius_px": round(float(r), 2),
                "eye_w_px": round(eye_w, 2),
                "eye_h_px": round(eye_h, 2),
                "iris_srgb": iris_rgb,
                "center": [round(float(cx), 2), round(float(cy), 2)],
            }
        return out

    ec = _measure(aligned_c, np.asarray(lm106_c, dtype=np.float64))
    er = _measure(aligned_r, np.asarray(lm106_r, dtype=np.float64))

    ix_err = max(abs(er["left_subj"]["iris_x"] - ec["left_subj"]["iris_x"]),
                 abs(er["right_subj"]["iris_x"] - ec["right_subj"]["iris_x"]))
    ix_asym = abs(er["left_subj"]["iris_x"] - er["right_subj"]["iris_x"])
    iy_asym = abs(er["left_subj"]["iris_y"] - er["right_subj"]["iris_y"])
    r_ratio = 0.5 * (
        er["left_subj"]["radius_px"] / max(ec["left_subj"]["radius_px"], 1.0)
        + er["right_subj"]["radius_px"] / max(ec["right_subj"]["radius_px"], 1.0)
    )
    iris_rgb_diff = float(np.mean([
        np.linalg.norm(np.array(er[s]["iris_srgb"], dtype=np.float64) - np.array(ec[s]["iris_srgb"], dtype=np.float64))
        for s in ("left_subj", "right_subj")
    ]))

    checks = [
        {
            "name": "eye_iris_x_shift",
            "value": round(ix_err, 3),
            "threshold": "<= 0.035 (FAIL > 0.050)",
            "status": _status(ix_err, warn=0.035, fail=0.050, higher_is_worse=True),
            "detail": (
                f"render IrisX L={er['left_subj']['iris_x']:.3f}/R={er['right_subj']['iris_x']:.3f} "
                f"vs concept L={ec['left_subj']['iris_x']:.3f}/R={ec['right_subj']['iris_x']:.3f}"
            ),
        },
        {
            "name": "eye_iris_lr_asym",
            "value": round(max(ix_asym, iy_asym), 3),
            "threshold": "<= 0.035 (FAIL > 0.055)",
            "status": _status(max(ix_asym, iy_asym), warn=0.035, fail=0.055, higher_is_worse=True),
            "detail": f"dIrisX={ix_asym:.3f}, dIrisY={iy_asym:.3f}",
        },
        {
            "name": "eye_iris_radius_ratio",
            "value": round(r_ratio, 3),
            "threshold": "0.80..1.25",
            "status": _status(abs(r_ratio - 1.0), warn=0.22, fail=0.32, higher_is_worse=True),
            "detail": f"render/concept iris radius ratio = {r_ratio:.3f}",
        },
        {
            "name": "eye_iris_srgb_dist",
            "value": round(iris_rgb_diff, 1),
            "threshold": "<= 45.0 (FAIL > 75.0)",
            "status": _status(iris_rgb_diff, warn=45.0, fail=75.0, higher_is_worse=True),
            "detail": f"render={er['left_subj']['iris_srgb']} vs concept={ec['left_subj']['iris_srgb']}",
        },
    ]
    return checks, {"concept": ec, "render": er}
