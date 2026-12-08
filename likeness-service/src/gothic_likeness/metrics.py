"""Pure-NumPy/SciPy geometric, colorimetric, and semantic-parsing likeness metrics."""
from __future__ import annotations

import base64
import io
from typing import Any

import numpy as np
from PIL import Image
from scipy import ndimage

# CelebAMask-HQ 19-class semantic label map used by jonathandinu/face-parsing (SegFormer)
SEG_BG = 0
SEG_SKIN = 1
SEG_NOSE = 2
SEG_EYE_G = 3
SEG_L_EYE = 4
SEG_R_EYE = 5
SEG_L_BROW = 6
SEG_R_BROW = 7
SEG_L_EAR = 8
SEG_R_EAR = 9
SEG_MOUTH = 10
SEG_U_LIP = 11
SEG_L_LIP = 12
SEG_HAIR = 13
SEG_HAT = 14
SEG_EAR_R = 15
SEG_NECK_L = 16
SEG_NECK = 17
SEG_CLOTH = 18

# Standard ArcFace 5-point canonical destination on 112x112
ARCFACE_DST_112 = np.array(
    [
        [38.2946, 51.6963],
        [73.5318, 51.5014],
        [56.0252, 71.7366],
        [41.5493, 92.3655],
        [70.7299, 92.2041],
    ],
    dtype=np.float64,
)

# Canonical portrait frame (512x512) with generous crown/hair & jaw/neck margin:
# Eyes placed at y=224, x=256 +/- 62 (IPD = 124 px -> ~24.2% of frame width).
PORTRAIT_SIZE = 512
PORTRAIT_EYE_Y = 224.0
PORTRAIT_IPD = 124.0
PORTRAIT_EYE_L = np.array([256.0 - PORTRAIT_IPD * 0.5, PORTRAIT_EYE_Y], dtype=np.float64)
PORTRAIT_EYE_R = np.array([256.0 + PORTRAIT_IPD * 0.5, PORTRAIT_EYE_Y], dtype=np.float64)

# InsightFace 2d106det landmark index groups (subject's right eye is viewer-left, etc.)
LM106_GROUPS: dict[str, list[int]] = {
    "jaw": list(range(0, 33)),
    "eye_left_img": list(range(33, 43)),    # viewer-left eye (subject right)
    "brow_left_img": list(range(43, 52)),
    "lips": list(range(52, 72)),
    "nose": list(range(72, 87)),
    "eye_right_img": list(range(87, 97)),   # viewer-right eye (subject left)
    "brow_right_img": list(range(97, 106)),
}

# Canonical normalized boxes (x0, y0, x1, y1 in [0, 1]) on the 512x512 IPD-aligned portrait
# for DINOv2 localized patch-token comparison.
PORTRAIT_ZONES_NORM: dict[str, tuple[float, float, float, float]] = {
    "forehead_hairline": (0.24, 0.14, 0.76, 0.36),
    "eyes": (0.28, 0.37, 0.72, 0.50),
    "nose_bridge": (0.40, 0.40, 0.60, 0.61),
    "nasolabial": (0.29, 0.52, 0.71, 0.70),
    "lips_mustache": (0.35, 0.59, 0.65, 0.75),
    "jaw_chin": (0.27, 0.69, 0.73, 0.87),
}


def decode_image_b64(b64_str: str) -> np.ndarray:
    """Decode base64-encoded PNG/JPEG into an (H, W, 3) uint8 RGB array."""
    raw = base64.b64decode(b64_str)
    with Image.open(io.BytesIO(raw)) as im:
        return np.asarray(im.convert("RGB"), dtype=np.uint8)


def encode_image_b64(rgb: np.ndarray, fmt: str = "JPEG", quality: int = 88) -> str:
    """Encode an (H, W, 3) uint8 RGB array to base64."""
    buf = io.BytesIO()
    im = Image.fromarray(np.asarray(rgb, dtype=np.uint8))
    if fmt.upper() == "JPEG":
        im.save(buf, format="JPEG", quality=quality, optimize=True)
    else:
        im.save(buf, format=fmt)
    return base64.b64encode(buf.getvalue()).decode("ascii")


def umeyama_similarity_2d(src: np.ndarray, dst: np.ndarray) -> np.ndarray:
    """Compute 2x3 similarity transform M mapping 2D points src -> dst."""
    src = np.asarray(src, dtype=np.float64)
    dst = np.asarray(dst, dtype=np.float64)
    mean_s = src.mean(axis=0)
    mean_d = dst.mean(axis=0)
    s_c = src - mean_s
    d_c = dst - mean_d
    var_s = float((s_c * s_c).sum() / len(src))
    if var_s < 1e-12:
        m = np.eye(2, 3, dtype=np.float64)
        m[:, 2] = mean_d - mean_s
        return m
    cov = (d_c.T @ s_c) / len(src)
    u, s_vals, vt = np.linalg.svd(cov)
    d_sign = np.ones(2, dtype=np.float64)
    if np.linalg.det(u) * np.linalg.det(vt) < 0:
        d_sign[-1] = -1.0
    rot = u @ np.diag(d_sign) @ vt
    scale = float((s_vals * d_sign).sum() / var_s)
    t = mean_d - scale * (rot @ mean_s)
    out = np.zeros((2, 3), dtype=np.float64)
    out[:, :2] = scale * rot
    out[:, 2] = t
    return out


def warp_affine_rgb(img: np.ndarray, mat_2x3: np.ndarray, out_size: tuple[int, int]) -> np.ndarray:
    """Warp (H, W, 3) uint8 image with 2x3 forward affine matrix into (out_w, out_h) via PIL."""
    out_w, out_h = out_size
    m3 = np.eye(3, dtype=np.float64)
    m3[:2, :] = mat_2x3
    inv = np.linalg.inv(m3)
    coeffs = (inv[0, 0], inv[0, 1], inv[0, 2], inv[1, 0], inv[1, 1], inv[1, 2])
    pil = Image.fromarray(img, mode="RGB")
    warped = pil.transform((out_w, out_h), Image.Transform.AFFINE, coeffs, resample=Image.Resampling.BICUBIC)
    return np.asarray(warped, dtype=np.uint8)


def transform_points_2d(pts: np.ndarray, mat_2x3: np.ndarray) -> np.ndarray:
    """Apply 2x3 affine matrix to (N, 2) points."""
    p = np.asarray(pts, dtype=np.float64)
    return p @ mat_2x3[:, :2].T + mat_2x3[:, 2][None, :]


def align_portrait_by_eyes(
    img: np.ndarray, kps5: np.ndarray, out_size: int = PORTRAIT_SIZE
) -> tuple[np.ndarray, np.ndarray]:
    """IPD-align face using the 2 eye centers from 5-pt landmarks into canonical 512x512 portrait."""
    eye_l = np.asarray(kps5[0], dtype=np.float64)
    eye_r = np.asarray(kps5[1], dtype=np.float64)
    if eye_l[0] > eye_r[0]:
        eye_l, eye_r = eye_r, eye_l
    scale_ratio = out_size / float(PORTRAIT_SIZE)
    dst_eyes = np.vstack([PORTRAIT_EYE_L, PORTRAIT_EYE_R]) * scale_ratio
    mat = umeyama_similarity_2d(np.vstack([eye_l, eye_r]), dst_eyes)
    aligned = warp_affine_rgb(img, mat, (out_size, out_size))
    return aligned, mat


def rgb_to_lab(rgb_u8: np.ndarray) -> np.ndarray:
    """Convert uint8 RGB (..., 3) to CIE L*a*b* (D65) in pure NumPy."""
    srgb = np.asarray(rgb_u8, dtype=np.float64) / 255.0
    lin = np.where(srgb <= 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)
    r, g, b = lin[..., 0], lin[..., 1], lin[..., 2]
    x = (0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047
    y = 0.2126729 * r + 0.7151522 * g + 0.0721750 * b
    z = (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883

    eps = 216.0 / 24389.0
    kappa = 24389.0 / 27.0

    def _f(t: np.ndarray) -> np.ndarray:
        return np.where(t > eps, np.cbrt(np.maximum(t, 0.0)), (kappa * t + 16.0) / 116.0)

    fx, fy, fz = _f(x), _f(y), _f(z)
    l_star = 116.0 * fy - 16.0
    a_star = 500.0 * (fx - fy)
    b_star = 200.0 * (fy - fz)
    return np.stack([l_star, a_star, b_star], axis=-1)


def mask_iou(m_a: np.ndarray, m_b: np.ndarray) -> float | None:
    """Intersection-over-Union for two boolean masks; None if both empty."""
    inter = int(np.logical_and(m_a, m_b).sum())
    union = int(np.logical_or(m_a, m_b).sum())
    if union == 0:
        return None
    return round(inter / float(union), 4)


def compute_parsing_and_color_metrics(
    aligned_c: np.ndarray,
    aligned_r: np.ndarray,
    seg_c: np.ndarray,
    seg_r: np.ndarray,
) -> dict[str, Any]:
    """Compute per-part semantic IoU, forehead hairline leak, and per-zone CIELAB ΔE."""
    part_defs: dict[str, tuple[int, ...]] = {
        "skin": (SEG_SKIN,),
        "nose": (SEG_NOSE,),
        "eyes": (SEG_L_EYE, SEG_R_EYE),
        "brows": (SEG_L_BROW, SEG_R_BROW),
        "lips": (SEG_U_LIP, SEG_L_LIP),
        "hair": (SEG_HAIR,),
        "ears": (SEG_L_EAR, SEG_R_EAR),
    }
    ious: dict[str, float | None] = {}
    for name, labels in part_defs.items():
        mc = np.isin(seg_c, labels)
        mr = np.isin(seg_r, labels)
        ious[name] = mask_iou(mc, mr)

    # Forehead hairline leak: pixels inside Concept's front forehead hair band (near top of forehead)
    # that Render classifies as bare skin (detects sparse/see-through hairline gaps!).
    h, w = seg_c.shape
    yy, xx = np.mgrid[:h, :w]
    front_band = (xx >= int(0.28 * w)) & (xx <= int(0.72 * w)) & (yy >= int(0.12 * h)) & (yy <= int(0.38 * h))
    hair_c = seg_c == SEG_HAIR
    skin_c = seg_c == SEG_SKIN
    # 14 px band of Concept hair immediately bordering Concept forehead skin
    skin_c_dil = ndimage.binary_dilation(skin_c, iterations=14)
    hairline_band = front_band & hair_c & skin_c_dil
    if int(hairline_band.sum()) > 50:
        forehead_skin_leak = round(float((seg_r[hairline_band] == SEG_SKIN).mean()), 4)
    else:
        forehead_skin_leak = None

    # Stray hair/beard on bare cheeks: pixels in Concept's bare cheek/nasolabial zone (where Concept has skin)
    # that Render classifies as hair or abnormally dark pixels compared to Render's own cheek median.
    cheek_box = (xx >= int(0.28 * w)) & (xx <= int(0.72 * w)) & (yy >= int(0.50 * h)) & (yy <= int(0.70 * h))
    bare_cheek_c = cheek_box & skin_c
    lab_c = rgb_to_lab(aligned_c)
    lab_r = rgb_to_lab(aligned_r)
    if int(bare_cheek_c.sum()) > 100:
        cheek_hair_leak = round(float((seg_r[bare_cheek_c] == SEG_HAIR).mean()), 4)
    else:
        cheek_hair_leak = None

    # Per-zone CIELAB ΔE (median LAB of each zone in Concept vs Render)
    color_metrics: dict[str, dict[str, float] | None] = {}
    for zone, labels in (("skin", (SEG_SKIN,)), ("lips", (SEG_U_LIP, SEG_L_LIP)),
                         ("hair", (SEG_HAIR,)), ("brows", (SEG_L_BROW, SEG_R_BROW))):
        mc = np.isin(seg_c, labels)
        mr = np.isin(seg_r, labels)
        if zone == "skin":
            # Restrict skin tone comparison to central cheeks/forehead/nose (avoiding shadows at edges)
            core = (
                (xx >= int(0.28 * w)) & (xx <= int(0.72 * w))
                & (yy >= int(0.26 * h)) & (yy <= int(0.76 * h))
            )
            mc = mc & core
            mr = mr & core
        if int(mc.sum()) < 40 or int(mr.sum()) < 40:
            color_metrics[zone] = None
            continue
        med_c = np.median(lab_c[mc], axis=0)
        med_r = np.median(lab_r[mr], axis=0)
        delta_e = float(np.linalg.norm(med_r - med_c))
        chroma_de = float(np.hypot(med_r[1] - med_c[1], med_r[2] - med_c[2]))
        color_metrics[zone] = {
            "delta_e": round(delta_e, 2),
            "chroma_de": round(chroma_de, 2),
            "delta_l": round(float(med_r[0] - med_c[0]), 2),
            "delta_a": round(float(med_r[1] - med_c[1]), 2),
            "delta_b": round(float(med_r[2] - med_c[2]), 2),
            "concept_lab": [round(float(v), 1) for v in med_c],
            "render_lab": [round(float(v), 1) for v in med_r],
        }

    # Overall head silhouette scale relative to IPD (catches small/narrow skull or shortened chin!)
    head_labels = (SEG_SKIN, SEG_NOSE, SEG_L_EYE, SEG_R_EYE, SEG_L_BROW, SEG_R_BROW,
                   SEG_L_EAR, SEG_R_EAR, SEG_MOUTH, SEG_U_LIP, SEG_L_LIP, SEG_HAIR)
    head_c = np.isin(seg_c, head_labels)
    head_r = np.isin(seg_r, head_labels)
    head_area_ratio = (
        round(float(head_r.sum()) / max(float(head_c.sum()), 1.0), 4)
        if int(head_c.sum()) > 500
        else None
    )
    widths_c, widths_r = [], []
    for row_y in range(int(0.20 * h), int(0.76 * h), 4):
        xc = np.nonzero(head_c[row_y])[0]
        xr = np.nonzero(head_r[row_y])[0]
        if len(xc) > 20 and len(xr) > 20:
            widths_c.append(int(xc[-1] - xc[0]))
            widths_r.append(int(xr[-1] - xr[0]))
    head_width_ratio = (
        round(float(np.median(widths_r)) / max(float(np.median(widths_c)), 1.0), 4)
        if len(widths_c) >= 10
        else None
    )

    return {
        "part_iou": ious,
        "forehead_skin_leak": forehead_skin_leak,
        "cheek_hair_leak": cheek_hair_leak,
        "head_area_ratio": head_area_ratio,
        "head_width_ratio": head_width_ratio,
        "color_lab": color_metrics,
    }


def compute_landmark_geometry(
    lm106_c_aligned: np.ndarray,
    lm106_r_aligned: np.ndarray,
    ipd_px: float = PORTRAIT_IPD,
) -> dict[str, Any]:
    """Compare IPD-aligned 106-pt landmarks for proportions, eye shape, jaw width, and NME."""
    c = np.asarray(lm106_c_aligned, dtype=np.float64)
    r = np.asarray(lm106_r_aligned, dtype=np.float64)
    dists = np.linalg.norm(c - r, axis=1) / max(ipd_px, 1.0)

    group_nme: dict[str, float] = {}
    for gname, idxs in LM106_GROUPS.items():
        group_nme[gname] = round(float(dists[idxs].mean()), 4)

    def _span_x(pts: np.ndarray, idxs: list[int]) -> float:
        return float(pts[idxs, 0].max() - pts[idxs, 0].min()) / max(ipd_px, 1.0)

    def _span_y(pts: np.ndarray, idxs: list[int]) -> float:
        return float(pts[idxs, 1].max() - pts[idxs, 1].min()) / max(ipd_px, 1.0)

    eye_l_w_c, eye_r_w_c = _span_x(c, LM106_GROUPS["eye_left_img"]), _span_x(c, LM106_GROUPS["eye_right_img"])
    eye_l_w_r, eye_r_w_r = _span_x(r, LM106_GROUPS["eye_left_img"]), _span_x(r, LM106_GROUPS["eye_right_img"])
    eye_l_h_c, eye_r_h_c = _span_y(c, LM106_GROUPS["eye_left_img"]), _span_y(c, LM106_GROUPS["eye_right_img"])
    eye_l_h_r, eye_r_h_r = _span_y(r, LM106_GROUPS["eye_left_img"]), _span_y(r, LM106_GROUPS["eye_right_img"])

    jaw_c, jaw_r = _span_x(c, LM106_GROUPS["jaw"]), _span_x(r, LM106_GROUPS["jaw"])
    # Lower jaw gonion width (middle third of jaw contour: indices 5..12 & 20..27 in 0..32)
    low_jaw_idx = list(range(6, 27))
    low_jaw_c = _span_x(c, low_jaw_idx)
    low_jaw_r = _span_x(r, low_jaw_idx)
    lip_w_c, lip_w_r = _span_x(c, LM106_GROUPS["lips"]), _span_x(r, LM106_GROUPS["lips"])
    lip_h_c, lip_h_r = _span_y(c, LM106_GROUPS["lips"]), _span_y(r, LM106_GROUPS["lips"])
    nose_h_c, nose_h_r = _span_y(c, LM106_GROUPS["nose"]), _span_y(r, LM106_GROUPS["nose"])

    el_i, er_i = LM106_GROUPS["eye_left_img"], LM106_GROUPS["eye_right_img"]
    eye_y_c = 0.5 * (float(c[el_i, 1].mean()) + float(c[er_i, 1].mean()))
    eye_y_r = 0.5 * (float(r[el_i, 1].mean()) + float(r[er_i, 1].mean()))
    chin_h_c = max(float(c[LM106_GROUPS["jaw"], 1].max()) - eye_y_c, 1.0)
    chin_h_r = max(float(r[LM106_GROUPS["jaw"], 1].max()) - eye_y_r, 1.0)
    lip_drop_c = max(float(c[LM106_GROUPS["lips"], 1].mean()) - eye_y_c, 1.0)
    lip_drop_r = max(float(r[LM106_GROUPS["lips"], 1].mean()) - eye_y_r, 1.0)

    return {
        "nme_all_ipd": round(float(dists.mean()), 4),
        "group_nme_ipd": group_nme,
        "proportions": {
            "jaw_width_ratio": round(jaw_r / max(jaw_c, 1e-6), 4),
            "lower_jaw_width_ratio": round(low_jaw_r / max(low_jaw_c, 1e-6), 4),
            "eye_to_chin_ratio": round(chin_h_r / chin_h_c, 4),
            "eye_to_lip_ratio": round(lip_drop_r / lip_drop_c, 4),
            "lip_width_ratio": round(lip_w_r / max(lip_w_c, 1e-6), 4),
            "lip_height_ratio": round(lip_h_r / max(lip_h_c, 1e-6), 4),
            "nose_height_ratio": round(nose_h_r / max(nose_h_c, 1e-6), 4),
            "eye_width_ratio": round(
                0.5 * (eye_l_w_r + eye_r_w_r) / max(0.5 * (eye_l_w_c + eye_r_w_c), 1e-6), 4
            ),
            "eye_height_ratio": round(
                0.5 * (eye_l_h_r + eye_r_h_r) / max(0.5 * (eye_l_h_c + eye_r_h_c), 1e-6), 4
            ),
            "eye_lr_height_asym_ipd": round(abs(eye_l_h_r - eye_r_h_r), 4),
            "eye_lr_width_asym_ipd": round(abs(eye_l_w_r - eye_r_w_r), 4),
        },
    }


def compute_dinov2_zone_cosines(
    cls_c: np.ndarray,
    cls_r: np.ndarray,
    patches_c: np.ndarray,
    patches_r: np.ndarray,
) -> dict[str, Any]:
    """Compute global CLS cosine and per-zone patch cosine from DINOv2 (G, G, D) patch grids."""
    c_cls = np.asarray(cls_c, dtype=np.float64)
    r_cls = np.asarray(cls_r, dtype=np.float64)
    c_cls = c_cls / max(float(np.linalg.norm(c_cls)), 1e-9)
    r_cls = r_cls / max(float(np.linalg.norm(r_cls)), 1e-9)
    global_cos = float(np.dot(c_cls, r_cls))

    pc = np.asarray(patches_c, dtype=np.float64)
    pr = np.asarray(patches_r, dtype=np.float64)
    pc = pc / np.maximum(np.linalg.norm(pc, axis=-1, keepdims=True), 1e-9)
    pr = pr / np.maximum(np.linalg.norm(pr, axis=-1, keepdims=True), 1e-9)
    grid_cos = np.sum(pc * pr, axis=-1)  # (G, G)
    gh, gw = grid_cos.shape

    zones: dict[str, float] = {}
    for zname, (x0, y0, x1, y1) in PORTRAIT_ZONES_NORM.items():
        ix0 = max(0, int(np.floor(x0 * gw)))
        ix1 = min(gw, max(ix0 + 1, int(np.ceil(x1 * gw))))
        iy0 = max(0, int(np.floor(y0 * gh)))
        iy1 = min(gh, max(iy0 + 1, int(np.ceil(y1 * gh))))
        zones[zname] = round(float(grid_cos[iy0:iy1, ix0:ix1].mean()), 4)

    return {
        "global_cls_cosine": round(global_cos, 4),
        "patch_mean_cosine": round(float(grid_cos.mean()), 4),
        "zone_cosines": zones,
    }


def mask_head_foreground(
    aligned_rgb: np.ndarray, seg: np.ndarray, bg_rgb: tuple[int, int, int] = (96, 96, 96)
) -> np.ndarray:
    """Replace background and clothing pixels with neutral studio grey before DINOv2 feature extraction."""
    fg = (seg != SEG_BG) & (seg != SEG_CLOTH) & (seg != SEG_NECK_L)
    out = np.empty_like(aligned_rgb)
    out[...] = np.asarray(bg_rgb, dtype=np.uint8)
    out[fg] = aligned_rgb[fg]
    return out


def render_parsing_overlay(
    aligned_c: np.ndarray, aligned_r: np.ndarray, seg_c: np.ndarray, seg_r: np.ndarray
) -> np.ndarray:
    """Create a 512x512 diagnostic overlay showing Render with Concept vs Render parsing contour diffs."""
    out = aligned_r.astype(np.float32).copy()
    # Highlight hair mismatch: green = Concept hair missing in Render (gap), magenta = extra Render hair
    hc, hr = (seg_c == SEG_HAIR), (seg_r == SEG_HAIR)
    miss_hair = hc & (~hr)
    extra_hair = hr & (~hc)
    out[miss_hair] = 0.55 * out[miss_hair] + 0.45 * np.array([40.0, 230.0, 90.0], dtype=np.float32)
    out[extra_hair] = 0.55 * out[extra_hair] + 0.45 * np.array([230.0, 60.0, 210.0], dtype=np.float32)
    # Outline Concept eyes & lips in cyan/yellow for direct 1:1 geometric alignment check
    contour_specs = (
        ((SEG_L_EYE, SEG_R_EYE), [40.0, 220.0, 255.0]),
        ((SEG_U_LIP, SEG_L_LIP), [255.0, 210.0, 40.0]),
    )
    for labels, col in contour_specs:
        mc = np.isin(seg_c, labels)
        edge = mc & (~ndimage.binary_erosion(mc, iterations=2))
        out[edge] = np.array(col, dtype=np.float32)
    return np.clip(np.round(out), 0, 255).astype(np.uint8)


def extract_subject_mask(rgb: np.ndarray, *, tol: float = 22.0) -> np.ndarray:
    """Estimate foreground subject mask against a uniform studio backdrop sampled from corners."""
    arr = rgb.astype(np.float32)
    h, w = arr.shape[:2]
    pad = max(4, min(h, w) // 24)
    corners = np.concatenate([
        arr[:pad, :pad].reshape(-1, 3),
        arr[:pad, w - pad :].reshape(-1, 3),
        arr[h - pad :, :pad].reshape(-1, 3),
        arr[h - pad :, w - pad :].reshape(-1, 3),
    ], axis=0)
    bg = np.median(corners, axis=0)
    dist = np.linalg.norm(arr - bg[None, None, :], axis=-1)
    # Border-connected flood fill marks true background while keeping interior dark/bright plant details
    bg_seed = dist < tol
    lbl, _ = ndimage.label(bg_seed)
    border_labels = set(np.unique(np.concatenate([lbl[0, :], lbl[-1, :], lbl[:, 0], lbl[:, -1]]))) - {0}
    if not border_labels:
        return dist >= tol
    is_bg = np.isin(lbl, list(border_labels))
    return ~is_bg


def frame_subject_square(
    rgb: np.ndarray,
    mask: np.ndarray,
    *,
    out_size: int = 448,
    margin: float = 0.08,
    bg_rgb: tuple[int, int, int] = (96, 96, 96),
) -> tuple[np.ndarray, np.ndarray, float]:
    """Crop foreground subject tightly into a square canvas on neutral grey; returns (rgb, mask, aspect_wh)."""
    ys, xs = np.nonzero(mask)
    if len(ys) < 32:
        im = np.asarray(Image.fromarray(rgb).resize((out_size, out_size), Image.Resampling.BICUBIC), dtype=np.uint8)
        m = np.ones((out_size, out_size), dtype=bool)
        return im, m, float(rgb.shape[1]) / max(float(rgb.shape[0]), 1.0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    bw, bh = max(1, x1 - x0), max(1, y1 - y0)
    aspect_wh = bw / float(bh)
    crop_rgb = rgb[y0:y1, x0:x1].copy()
    crop_m = mask[y0:y1, x0:x1]
    crop_rgb[~crop_m] = np.asarray(bg_rgb, dtype=np.uint8)

    usable = max(16, int(round(out_size * (1.0 - 2.0 * margin))))
    scale = usable / float(max(bw, bh))
    nw, nh = max(1, int(round(bw * scale))), max(1, int(round(bh * scale)))
    im_rs = np.asarray(Image.fromarray(crop_rgb).resize((nw, nh), Image.Resampling.BICUBIC), dtype=np.uint8)
    m_rs = np.asarray(
        Image.fromarray(crop_m.astype(np.uint8) * 255).resize((nw, nh), Image.Resampling.NEAREST),
        dtype=np.uint8,
    ) > 127

    canvas = np.empty((out_size, out_size, 3), dtype=np.uint8)
    canvas[...] = np.asarray(bg_rgb, dtype=np.uint8)
    m_canvas = np.zeros((out_size, out_size), dtype=bool)
    ox = (out_size - nw) // 2
    oy = (out_size - nh) // 2
    canvas[oy : oy + nh, ox : ox + nw] = np.where(m_rs[..., None], im_rs, np.asarray(bg_rgb, dtype=np.uint8))
    m_canvas[oy : oy + nh, ox : ox + nw] = m_rs
    return canvas, m_canvas, aspect_wh


def compute_object_dino_metrics(
    cls_c: np.ndarray,
    cls_r: np.ndarray,
    patches_c: np.ndarray,
    patches_r: np.ndarray,
    rgb_c: np.ndarray,
    rgb_r: np.ndarray,
    mask_c: np.ndarray,
    mask_r: np.ndarray,
    aspect_c: float,
    aspect_r: float,
) -> dict[str, Any]:
    """Compare non-face botanical/prop subjects via DINOv2 CLS + foreground patches, silhouette, and CIELAB."""
    c_cls = np.asarray(cls_c, dtype=np.float64)
    r_cls = np.asarray(cls_r, dtype=np.float64)
    c_cls /= max(float(np.linalg.norm(c_cls)), 1e-9)
    r_cls /= max(float(np.linalg.norm(r_cls)), 1e-9)
    global_cos = float(np.dot(c_cls, r_cls))

    pc = np.asarray(patches_c, dtype=np.float64)
    pr = np.asarray(patches_r, dtype=np.float64)
    pc /= np.maximum(np.linalg.norm(pc, axis=-1, keepdims=True), 1e-9)
    pr /= np.maximum(np.linalg.norm(pr, axis=-1, keepdims=True), 1e-9)
    grid_cos = np.sum(pc * pr, axis=-1)
    gh, gw = grid_cos.shape

    union_m = np.logical_or(mask_c, mask_r)
    m_grid = np.asarray(
        Image.fromarray(union_m.astype(np.uint8) * 255).resize((gw, gh), Image.Resampling.BILINEAR),
        dtype=np.uint8,
    ) > 64
    fg_patch_cos = float(grid_cos[m_grid].mean()) if m_grid.any() else float(grid_cos.mean())

    band_defs = {
        "top_canopy": (0.0, 0.36),
        "mid_body": (0.33, 0.70),
        "base_stems": (0.66, 1.0),
    }
    bands: dict[str, float] = {}
    for bname, (y0, y1) in band_defs.items():
        iy0, iy1 = int(np.floor(y0 * gh)), max(int(np.ceil(y1 * gh)), 1)
        bm = m_grid[iy0:iy1, :]
        vals = grid_cos[iy0:iy1, :][bm] if bm.any() else grid_cos[iy0:iy1, :]
        bands[bname] = round(float(vals.mean()), 4)

    sil_iou = mask_iou(mask_c, mask_r)
    fill_c = float(mask_c.mean())
    fill_r = float(mask_r.mean())
    aspect_dev = abs(aspect_r - aspect_c) / max(aspect_c, 1e-4)

    color_info: dict[str, Any] | None = None
    if int(mask_c.sum()) >= 32 and int(mask_r.sum()) >= 32:
        lab_c = rgb_to_lab(rgb_c)[mask_c]
        lab_r = rgb_to_lab(rgb_r)[mask_r]
        med_c = np.median(lab_c, axis=0)
        med_r = np.median(lab_r, axis=0)
        color_info = {
            "delta_e": round(float(np.linalg.norm(med_r - med_c)), 2),
            "chroma_de": round(float(np.hypot(med_r[1] - med_c[1], med_r[2] - med_c[2])), 2),
            "delta_l": round(float(med_r[0] - med_c[0]), 2),
            "delta_a": round(float(med_r[1] - med_c[1]), 2),
            "delta_b": round(float(med_r[2] - med_c[2]), 2),
            "concept_lab": [round(float(v), 1) for v in med_c],
            "render_lab": [round(float(v), 1) for v in med_r],
        }

    return {
        "dinov2": {
            "global_cls_cosine": round(global_cos, 4),
            "patch_fg_cosine": round(fg_patch_cos, 4),
            "patch_mean_cosine": round(float(grid_cos.mean()), 4),
            "band_cosines": bands,
        },
        "silhouette": {
            "iou": sil_iou,
            "aspect_ratio_concept": round(aspect_c, 4),
            "aspect_ratio_render": round(aspect_r, 4),
            "aspect_ratio_dev": round(aspect_dev, 4),
            "fill_concept": round(fill_c, 4),
            "fill_render": round(fill_r, 4),
            "fill_ratio_diff": round(abs(fill_r - fill_c), 4),
        },
        "color_lab": color_info,
    }
