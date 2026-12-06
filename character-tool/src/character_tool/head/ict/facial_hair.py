"""Canonical AAA Facial Hair Groom Generator on ICT-FaceKit Topology (MIT, universal for any character).

Architecture (follows UE5 MetaHuman Groom / RDR2 / TLOU2 best practices):
  1. Works in canonical ICT-FaceKit anatomical zones anchored to the fitted 68 facial landmarks
     (brows, mustache, unified chin-to-jaw-to-sideburn beard & stubble) — automatically adapts to
     any head shape/proportions with zero hardcoded character coordinates.
  2. Reads continuous, spatially smoothed density & darkness fields directly from the Concept-projected
     4K skin atlas (skin_game.png) in M_Face UV space — ZERO hard binary cutoffs or vertical cheek seams!
  3. Exact 3D jawline floor curve interpolated from fitted landmarks lm68[2..14] eliminates stray stubble
     patches on the lower neck/throat, and strict lip/nostril guards keep vermilion & alar wings spotless.
  4. Strict anatomical eyebrow corridor along lm68[17..26] prevents jagged stray hairs on the forehead,
     while shallow skin-hugging emergence angles (10..22 deg), micro-clumping, and multi-tonal melanin
     variation deliver lifelike close-up facial hair.
"""
import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree


def _smooth_skin_darkness_map(skin_png, ict, V_m, skin_end, face_end, lm68_m):
    """Build continuous, smooth [0, 1] facial-hair contrast fields over outer skin vertices from skin_game.png.

    Detects BOTH dark facial hair (lower luminance than cheek skin) AND silver/grey/white facial hair
    (lower red-blue warmth than cheek skin at non-shadow luminance), so brown/black and silver beards both work!
    """
    sk_im = np.asarray(Image.open(skin_png).convert('RGB'), dtype=np.float32) / 255.0
    sk_lin = np.where(sk_im > 0.04045, ((sk_im + 0.055) / 1.055) ** 2.4, sk_im / 12.92)
    lum_full = sk_lin @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    rb_full = sk_im[..., 0] - sk_im[..., 2]  # warm skin R-B > 0.14; silver/white hair R-B ~ 0.00..0.05
    fw_half = lum_full.shape[1] // 2
    face_lum = lum_full[:, :fw_half]
    face_rb = rb_full[:, :fw_half]
    # Bilaterally balance left/right in M_Face UV (u -> 1 - u): real facial hair density is
    # anatomically symmetric, whereas 2D concept photo shadows (e.g. dark oral commissure on one side) are not!
    face_lum_sym = 0.80 * 0.5 * (face_lum + face_lum[:, ::-1]) + 0.20 * face_lum
    face_rb_sym = 0.80 * 0.5 * (face_rb + face_rb[:, ::-1]) + 0.20 * face_rb
    lum_crisp = ndimage.gaussian_filter(face_lum_sym, sigma=1.8)
    lum_fine = ndimage.gaussian_filter(face_lum_sym, sigma=6.5)
    lum_soft = ndimage.gaussian_filter(face_lum_sym, sigma=20.0)
    rb_fine = ndimage.gaussian_filter(face_rb_sym, sigma=6.5)
    rb_soft = ndimage.gaussian_filter(face_rb_sym, sigma=18.0)
    fh, fw = face_lum.shape

    v_crisp = np.full(skin_end, 0.35, dtype=np.float32)
    v_fine = np.full(skin_end, 0.35, dtype=np.float32)
    v_soft = np.full(skin_end, 0.35, dtype=np.float32)
    vr_fine = np.full(skin_end, 0.18, dtype=np.float32)
    vr_soft = np.full(skin_end, 0.18, dtype=np.float32)
    uvs = ict['uvs']
    for pi, pm in enumerate(ict['poly_mats']):
        if pm != 'M_Face':
            continue
        for vi, ti in zip(ict['polys_v'][pi], ict['polys_uv'][pi]):
            if vi < face_end:
                u, v = uvs[ti]
                ix = int(np.clip(round(u * (fw - 1)), 0, fw - 1))
                iy = int(np.clip(round((1.0 - v) * (fh - 1)), 0, fh - 1))
                v_crisp[vi] = lum_crisp[iy, ix]
                v_fine[vi] = lum_fine[iy, ix]
                v_soft[vi] = lum_soft[iy, ix]
                vr_fine[vi] = rb_fine[iy, ix]
                vr_soft[vi] = rb_soft[iy, ix]

    eye_mid = 0.5 * (lm68_m[39] + lm68_m[42])
    nose_base = lm68_m[33]
    cheek_m = (
        (np.abs(V_m[:face_end, 0]) > 0.024) & (np.abs(V_m[:face_end, 0]) < 0.054)
        & (V_m[:face_end, 1] < eye_mid[1] + 0.025)
        & (V_m[:face_end, 2] > nose_base[2] + 0.002) & (V_m[:face_end, 2] < eye_mid[2] - 0.012)
    )
    bare_lum = float(np.median(v_fine[:face_end][cheek_m])) if cheek_m.any() else 0.32
    bare_rb = float(np.median(vr_fine[:face_end][cheek_m])) if cheek_m.any() else 0.18

    # Soft-saturate darkness so deep shadow pockets (mouth corners, nasolabial folds) never pile up 3x extra hair!
    dark_crisp = np.tanh(np.clip((bare_lum - v_crisp) / max(bare_lum, 1e-4), 0.0, 1.0) / 0.32)
    dark_fine = np.tanh(np.clip((bare_lum - v_fine) / max(bare_lum, 1e-4), 0.0, 1.0) / 0.36)
    dark_soft = np.tanh(np.clip((bare_lum - v_soft) / max(bare_lum, 1e-4), 0.0, 1.0) / 0.38)
    # Silver/grey/white facial hair detector: sharp drop in R-B warmth vs bare cheek skin at non-shadow luminance
    not_shadow_f = np.clip((v_fine - 0.30 * bare_lum) / max(0.35 * bare_lum, 1e-4), 0.0, 1.0)
    not_shadow_s = np.clip((v_soft - 0.30 * bare_lum) / max(0.35 * bare_lum, 1e-4), 0.0, 1.0)
    silv_fine = np.tanh(np.clip((bare_rb - vr_fine - 0.025) / max(bare_rb, 0.06), 0.0, 1.0) / 0.38) * not_shadow_f
    silv_soft = np.tanh(np.clip((bare_rb - vr_soft - 0.025) / max(bare_rb, 0.06), 0.0, 1.0) / 0.40) * not_shadow_s
    return np.maximum(dark_fine, silv_fine), np.maximum(dark_soft, silv_soft), dark_crisp


def _point_to_polyline_dist_xz(pts_xz, poly_xz):
    """Exact minimum 2D (X, Z) distance, signed vertical offset (+ above spine), and arc parameter t in [0,1]."""
    n = len(pts_xz)
    m = len(poly_xz) - 1
    best_d2 = np.full(n, 1e9, dtype=np.float64)
    best_t = np.zeros(n, dtype=np.float64)
    best_dz = np.zeros(n, dtype=np.float64)
    best_tx = np.ones(n, dtype=np.float64)
    best_tz = np.zeros(n, dtype=np.float64)
    seg_lens = np.linalg.norm(np.diff(poly_xz, axis=0), axis=1)
    cum = np.concatenate([[0.0], np.cumsum(seg_lens)])
    tot = max(float(cum[-1]), 1e-6)
    for i in range(m):
        a = poly_xz[i]
        ab = poly_xz[i + 1] - a
        ab_len = max(float(np.linalg.norm(ab)), 1e-6)
        ab2 = ab_len * ab_len
        proj = np.clip(((pts_xz - a) @ ab) / ab2, 0.0, 1.0)
        closest = a[None, :] + proj[:, None] * ab[None, :]
        d2 = ((pts_xz - closest) ** 2).sum(axis=1)
        better = d2 < best_d2
        best_d2[better] = d2[better]
        best_t[better] = (cum[i] + proj[better] * seg_lens[i]) / tot
        best_dz[better] = pts_xz[better, 1] - closest[better, 1]
        best_tx[better] = ab[0] / ab_len
        best_tz[better] = ab[1] / ab_len
    return np.sqrt(best_d2), best_t, best_dz, best_tx, best_tz


def _jitter_roots_continuous(roots, norms, head_tree, P_head, N_head, radius_m, rng):
    """Spread discrete P_head samples continuously across local skin tangent planes so every strand has a unique pore."""
    n = len(roots)
    ref = np.where(
        np.abs(norms[:, 2:3]) < 0.9,
        np.array([[0.0, 0.0, 1.0]], dtype=np.float64),
        np.array([[1.0, 0.0, 0.0]], dtype=np.float64),
    )
    t1 = np.cross(norms, ref)
    t1 /= np.maximum(np.linalg.norm(t1, axis=1, keepdims=True), 1e-9)
    t2 = np.cross(norms, t1)
    ang = rng.uniform(0.0, 2.0 * np.pi, size=n)
    rad = radius_m * np.sqrt(rng.uniform(0.0, 1.0, size=n))
    p = roots + (rad * np.cos(ang))[:, None] * t1 + (rad * np.sin(ang))[:, None] * t2
    _, hi = head_tree.query(p)
    nh, ph = N_head[hi], P_head[hi]
    p = p - ((p - ph) * nh).sum(axis=1, keepdims=True) * nh
    return p, nh


def _grow_surface_hugging_strands(roots, norms, flow_dirs, lengths, lift_deg, droop_m, curl_amp,
                                  head_tree, P_head, N_head, n_pts=8, rng=None, clump_k=0, clump_strength=0.0):
    """Grow realistic curved strands hugging the face surface at a shallow anatomical emergence angle."""
    n = len(roots)
    t = np.linspace(0.0, 1.0, n_pts)[None, :, None]

    tang = flow_dirs - (flow_dirs * norms).sum(axis=1, keepdims=True) * norms
    tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)

    lift_rad = np.radians(lift_deg)
    d0 = tang * np.cos(lift_rad)[:, None] + norms * np.sin(lift_rad)[:, None]
    d0 /= np.maximum(np.linalg.norm(d0, axis=1, keepdims=True), 1e-9)

    pts = np.empty((n, n_pts, 3), dtype=np.float64)
    # Sub-dermal root embedding (-0.55 mm INSIDE head.glb opaque skin) so every follicle emerges cleanly out of
    # its skin pore with 0.0 mm floating gap from any camera angle or macro zoom!
    pts[:, 0, :] = roots - norms * 0.00055
    cur = roots.copy()
    ds = lengths / float(n_pts - 1)
    side = np.cross(tang, norms)
    side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-9)
    bend_phase = rng.uniform(-1.0, 1.0, size=n) if rng is not None else np.zeros(n)

    for s in range(1, n_pts):
        ts = s / float(n_pts - 1)
        _, hi = head_tree.query(cur)
        nh = N_head[hi]
        step_dir = d0 * (1.0 - 0.58 * ts) + tang * (0.58 * ts)
        step_dir += np.array([0.0, 0.0, -1.0])[None, :] * (droop_m * ts / np.maximum(lengths, 1e-4))[:, None]
        step_dir += side * (bend_phase * curl_amp * np.sin(ts * np.pi))[:, None]
        nd = (step_dir * nh).sum(axis=1, keepdims=True)
        step_dir = np.where(nd < 0.02, step_dir - (nd - 0.02) * nh, step_dir)
        step_dir /= np.maximum(np.linalg.norm(step_dir, axis=1, keepdims=True), 1e-9)

        cur = cur + step_dir * ds[:, None]
        _, hi2 = head_tree.query(cur)
        nh2, ph2 = N_head[hi2], P_head[hi2]
        sdf2 = ((cur - ph2) * nh2).sum(axis=1)
        min_gap = 0.00032 + 0.00042 * ts
        cur += np.maximum(min_gap - sdf2, 0.0)[:, None] * nh2
        pts[:, s, :] = cur

    if clump_k > 0 and clump_strength > 0.0 and n > clump_k * 2:
        g_idx = rng.choice(n, clump_k, replace=False)
        gt = cKDTree(roots[g_idx])
        _, assign = gt.query(roots)
        cw = clump_strength * (t ** 1.15) * (1.0 - 0.16 * (t ** 3))
        stray = rng.random(n) < 0.08
        cw_full = np.repeat(cw, n, axis=0)
        cw_full[stray] *= 0.15
        pts = pts * (1.0 - cw_full) + pts[g_idx[assign]] * cw_full
        pts[:, 0, :] = roots - norms * 0.00025
        body = pts[:, 1:, :].reshape(-1, 3)
        _, bi = head_tree.query(body)
        sdf_b = ((body - P_head[bi]) * N_head[bi]).sum(axis=1)
        need = sdf_b < 0.00032
        if need.any():
            body[need] += (0.00038 - sdf_b[need])[:, None] * N_head[bi[need]]
        pts[:, 1:, :] = body.reshape(n, n_pts - 1, 3)

    return pts


def _barber_trim_mustache_strands(pts, ux_s, uz_s, lip_xmin, lip_xmax, wing_floor_z, rng,
                                  overhang_m=0.0007, jitter_m=0.0005, min_len_m=0.0014):
    """Barber-trim long combed mustache strands cleanly along the upper-lip vermilion border and wing floor.

    Instead of deleting whole follicles whose tips reach the upper lip (which leaves bald holes and forces
    stubby 2 mm fuzz), smoothly clip each strand at its exact intersection with the upper-lip curve (with
    organic per-hair scissor feathering) and resample all k points evenly from root to trimmed tip.
    """
    n, k = pts.shape[:2]
    if n == 0:
        return pts, np.zeros(0, dtype=bool)
    overhang = overhang_m + rng.normal(0.0, jitter_m, size=n)
    wing_lim = wing_floor_z + rng.normal(0.0, jitter_m * 1.4, size=n)

    px = pts[:, :, 0]
    pz = pts[:, :, 2]
    in_mouth_x = (px >= lip_xmin - 0.0006) & (px <= lip_xmax + 0.0006)
    z_lip = np.interp(px, ux_s, uz_s) - overhang[:, None]
    # Inside mouth X-span: trim along upper-lip contour; outside (descending wings): trim cleanly at wing floor
    z_lim = np.where(in_mouth_x, z_lip, wing_lim[:, None])
    signed = pz - z_lim  # >= 0 above trim line, < 0 crossed past trim line

    out = pts.copy()
    keep = np.ones(n, dtype=bool)
    # Only process strands that actually cross below z_lim at any point s >= 1 (fast vectorized pre-filter)
    crossed = np.any(signed[:, 1:] < 0.0, axis=1)
    idxs = np.nonzero(crossed)[0]
    t_grid = np.linspace(0.0, 1.0, k)
    for i in idxs:
        si = signed[i]
        # Root itself is already below the trim line inside the mouth -> drop
        if si[0] < -0.0004 and in_mouth_x[i, 0]:
            keep[i] = False
            continue
        p = pts[i]
        seg = np.linalg.norm(np.diff(p, axis=0), axis=1)
        cum = np.concatenate([[0.0], np.cumsum(seg)])
        # Find first point s >= 1 that crosses below trim line
        bad_s = np.nonzero(si[1:] < 0.0)[0]
        if len(bad_s) == 0:
            continue
        j = int(bad_s[0]) + 1
        d0, d1 = float(si[j - 1]), float(si[j])
        frac = float(np.clip(d0 / max(d0 - d1, 1e-9), 0.0, 1.0)) if d0 > 0.0 else 0.0
        s_cut = float(cum[j - 1] + frac * seg[j - 1])
        if s_cut < min_len_m:
            keep[i] = False
            continue
        tq = t_grid * s_cut
        for c in range(3):
            out[i, :, c] = np.interp(tq, cum, p[:, c])
    return out[keep], keep


def generate_facial_hair(ict, V_m, P_head, N_head, is_ear, head_tree, ear_boxes,
                         skin_png, out_npz, rng, ear_draped=False, xf=None, beard_style='auto', is_silver=False):
    """Generate seamless AAA multi-zone anatomical facial hair (mustache, unified beard/jaw/stubble/sideburns, brows)."""
    import ict_io
    skin_end = ict_io.PARTS['backhead'][1]
    face_end = ict_io.PARTS['face'][1]
    lm68_idx = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    lm68_m = V_m[lm68_idx]

    eye_l = lm68_m[42:48].mean(0)
    eye_r = lm68_m[36:42].mean(0)
    eye_mid = 0.5 * (eye_l + eye_r)
    nose_base = lm68_m[33]
    nose_w = float(0.5 * abs(lm68_m[35, 0] - lm68_m[31, 0]))
    lip_l, lip_r = lm68_m[54], lm68_m[48]
    lip_ctr = lm68_m[48:68].mean(0)
    lip_top_z = float(lm68_m[50:53, 2].max())
    lip_bot_z = float(lm68_m[56:59, 2].min())
    lip_half_w = float(0.5 * abs(lip_l[0] - lip_r[0]))
    chin_p = lm68_m[8]
    ear_front_y = min(ear_boxes['L']['y_min'], ear_boxes['R']['y_min'])
    ear_top_z = max(ear_boxes['L']['z_max'], ear_boxes['R']['z_max'])
    ear_bot_z = min(ear_boxes['L']['z_min'], ear_boxes['R']['z_min'])

    # Continuous darkness fields sampled from Concept-projected 4K skin atlas (4-NN inverse-distance
    # interpolation eliminates 2-3 mm Voronoi stair-steps on high-res facial hair boundaries!)
    v_tree = cKDTree(V_m[:skin_end])
    dark_fine_v, dark_soft_v, dark_crisp_v = _smooth_skin_darkness_map(skin_png, ict, V_m, skin_end, face_end, lm68_m)
    ph_vd, ph_vi4 = v_tree.query(P_head, k=4)
    ph_vw = 1.0 / np.maximum(ph_vd, 1e-5)
    ph_vw /= ph_vw.sum(axis=1, keepdims=True)
    d_fine = (dark_fine_v[ph_vi4] * ph_vw).sum(axis=1)
    d_soft = (dark_soft_v[ph_vi4] * ph_vw).sum(axis=1)
    d_crisp = (dark_crisp_v[ph_vi4] * ph_vw).sum(axis=1)

    # True 3D anatomical mandibular jawline floor z_jaw_true(y):
    # NOTE: ICT lm68[2..4] climbs almost vertically up the 2D cheek silhouette to mid-ear (which previously
    # chopped off the entire rear cheek & jaw angle along a vertical wall at y = -4 cm!).
    # Instead, interpolate cleanly along the TRUE 3D mandible border:
    #   chin (lm68[8]) -> mid jaw body (lm68[5/11]) -> gonion / jaw angle directly below the ear (ear_front_y, ear_bot_z - 3.6 cm)!
    jaw_y_pts = np.array([
        float(chin_p[1]) - 0.010,
        float(chin_p[1]),
        0.5 * float(lm68_m[5, 1] + lm68_m[11, 1]),
        float(ear_front_y) - 0.005,
        float(ear_front_y) + 0.010,
    ], dtype=np.float64)
    jaw_z_pts = np.array([
        float(chin_p[2]) - 0.009,
        float(chin_p[2]) - 0.009,
        0.5 * float(lm68_m[5, 2] + lm68_m[11, 2]) - 0.011,
        float(ear_bot_z) - 0.036,
        float(ear_bot_z) - 0.022,
    ], dtype=np.float64)
    ord_j = np.argsort(jaw_y_pts)
    jaw_y_s, jaw_z_s = jaw_y_pts[ord_j], jaw_z_pts[ord_j]
    z_jaw_floor = np.interp(P_head[:, 1], jaw_y_s, jaw_z_s)
    # Soft 11 mm feathered fade along the underside of the jaw & neck border (zero harsh line or neck patches!)
    jaw_bottom_fade = np.clip((P_head[:, 2] - z_jaw_floor) / 0.011, 0.0, 1.0) ** 0.85
    above_jaw = (P_head[:, 2] > z_jaw_floor) & (N_head[:, 2] > -0.68)

    # Exact anatomical lip vermilion exclusion from fitted outer lip contour lm68[48..59]
    # (follows actual Cupid's bow & lower-lip curve tightly so mustache meets upper lip cleanly and soul patch stays full!)
    up_lip_x = lm68_m[48:55, 0]
    up_lip_z = lm68_m[48:55, 2]
    lo_lip_idx = [48, 59, 58, 57, 56, 55, 54]
    lo_lip_x = lm68_m[lo_lip_idx, 0]
    lo_lip_z = lm68_m[lo_lip_idx, 2]
    u_ord = np.argsort(up_lip_x)
    l_ord = np.argsort(lo_lip_x)
    ux_s, uz_s = up_lip_x[u_ord], up_lip_z[u_ord]
    lx_s, lz_s = lo_lip_x[l_ord], lo_lip_z[l_ord]
    lip_xmin = float(min(ux_s[0], lx_s[0]))
    lip_xmax = float(max(ux_s[-1], lx_s[-1]))

    def _in_lip_vermilion(pts_3d, pad_z=0.0014, pad_x=0.0018):
        px = pts_3d[..., 0]
        pz = pts_3d[..., 2]
        in_x = (px >= lip_xmin - pad_x) & (px <= lip_xmax + pad_x)
        # Taper vertical pad gracefully to 0 right past the mouth corners so corners never get a giant bald oval!
        t_x = np.clip(1.0 - ((px - lip_ctr[0]) / max(lip_half_w + pad_x, 0.020)) ** 2, 0.0, 1.0)
        z_hi = np.interp(px, ux_s, uz_s) + pad_z * np.sqrt(t_x)
        z_lo = np.interp(px, lx_s, lz_s) - pad_z * np.sqrt(t_x)
        return in_x & (pz <= z_hi) & (pz >= z_lo)

    in_lips = _in_lip_vermilion(P_head, pad_z=0.0014, pad_x=0.0016)
    # Tight curved nostril-base mask (keeps hairs OFF actual nose wings/nostrils while letting philtrum mustache
    # grow naturally right up to 1 mm under the nose — ZERO flat horizontal cutoff!)
    nose_arch_z = nose_base[2] - 0.0008 + 0.0032 * np.clip(np.abs(P_head[:, 0] - nose_base[0]) / max(nose_w, 0.012), 0.0, 1.5) ** 2
    in_nostrils = (
        (P_head[:, 2] > nose_arch_z)
        & (np.abs(P_head[:, 0] - nose_base[0]) < nose_w + 0.0075)
        & (P_head[:, 1] < eye_mid[1] - 0.002)
    )
    # Smooth posterior ramus / pre-auricular boundary (hugs front of ear & tapers softly down behind jaw angle!)
    ramus_back_shift = np.clip((ear_bot_z - P_head[:, 2]) / 0.040, 0.0, 1.0) * 0.006
    ear_lim_y = (ear_front_y - 0.0015 - ramus_back_shift) - 0.0018 * np.sin(P_head[:, 2] * 140.0 + P_head[:, 0] * 100.0)
    rear_fade = np.clip((ear_lim_y - P_head[:, 1]) / 0.008, 0.0, 1.0) ** 0.85

    b_parts, b_rads, b_tints, b_kinds = [], [], [], []
    is_goatee = (beard_style == 'goatee')
    is_mustache_only = (beard_style == 'mustache')
    is_none_beard = (beard_style == 'none')
    if beard_style == 'auto':
        # Auto-detect clean-center-lip goatee (e.g. Xardas) or mustache-only (e.g. Diego) from concept skin contrast!
        phil_m = (
            (np.abs(P_head[:, 0] - lip_ctr[0]) < 0.009)
            & (P_head[:, 2] > lip_top_z + 0.001) & (P_head[:, 2] < nose_base[2] - 0.002)
            & (P_head[:, 1] < eye_mid[1] - 0.005)
        )
        chin_m = (
            (np.abs(P_head[:, 0] - chin_p[0]) < 0.022)
            & (P_head[:, 2] < lip_bot_z - 0.006) & (P_head[:, 2] > chin_p[2] - 0.005)
            & (P_head[:, 1] < eye_mid[1])
        )
        p_val = float(np.median(d_fine[phil_m])) if phil_m.any() else 0.0
        c_val = float(np.median(d_fine[chin_m])) if chin_m.any() else 0.0
        if c_val > 0.35 and p_val < 0.45 * c_val:
            is_goatee = True
        elif p_val > 0.35 and c_val < 0.25:
            is_mustache_only = True
        det_lbl = 'goatee' if is_goatee else ('mustache' if is_mustache_only else 'full')
        print(f'  FacialHair auto-detect: philtrum={p_val:.2f}, chin={c_val:.2f} -> style={det_lbl}', flush=True)

    # ------------------------------------------------------------------
    # ZONE 1: MUSTACHE (independent fine follicles, smoothly feathered up to nose base & balanced left/right!)
    # ------------------------------------------------------------------
    stache_z_ceil = (nose_arch_z - 0.0028) if is_mustache_only else nose_arch_z
    # In groomed mustache-only mode (horseshoe/chevron), wings terminate cleanly right at the bottom of the
    # lower lip (matching Concept A) instead of drooping toward the chin!
    stache_z_floor = (lip_bot_z + 0.0005) if is_mustache_only else (lip_ctr[2] - 0.009)
    stache_max_hw = (lip_half_w + 0.0102) if is_mustache_only else (lip_half_w + 0.014)
    stache_box = (
        (~is_ear) & (~in_lips) & (~in_nostrils)
        & (P_head[:, 2] <= stache_z_ceil)
        & (P_head[:, 2] >= stache_z_floor)
        & (np.abs(P_head[:, 0] - lip_ctr[0]) < stache_max_hw)
        & (P_head[:, 1] < eye_mid[1] + 0.002)
        & (N_head[:, 1] < -0.15)
    )
    # Smooth feathered fade directly under the nose arch (zero ruler-flat horizontal cut!)
    nose_feather = np.clip((stache_z_ceil - P_head[:, 2]) / (0.0020 if is_mustache_only else 0.0045), 0.0, 1.0) ** 0.75
    # Smooth lateral falloff past mouth corners so mustache blends cleanly without cheek/nasolabial blobs
    corner_fade = np.clip((stache_max_hw - np.abs(P_head[:, 0] - lip_ctr[0])) / (0.0055 if is_mustache_only else 0.008), 0.0, 1.0)
    # Balanced density: combine symmetrized photo contrast with a gentle anatomical mustache core so philtrum & corners
    # stay cohesive and even (or carve out clean central philtrum in goatee / horseshoe mode!)
    stache_core = np.clip((d_fine - 0.10) / 0.42, 0.0, 1.0) ** 0.75
    stache_arch = np.exp(-((P_head[:, 0] - lip_ctr[0]) / max(lip_half_w * 1.18, 0.028)) ** 4)
    if is_none_beard:
        w_st = np.zeros(len(P_head), dtype=np.float64)
    elif is_mustache_only:
        # Sleek groomed horseshoe/chevron mustache (e.g. Diego):
        # 1. Use smooth 4-NN interpolated Concept darkness (eliminates 2-3 mm vertex stair-step bumps!).
        # 2. Tight corner-hugging lip exclusion (pad_z=0.3 mm, pad_x=0.3 mm) removes concave corner notches.
        # 3. Clean wing taper down to lip_bot_z - 2.2 mm keeps horseshoe tips sleek & sharp (never droopy blobs!).
        ms_thr = 0.54 if is_silver else 0.78
        ms_src = d_fine if is_silver else (0.68 * d_crisp + 0.32 * d_fine)
        abs_dx_p = np.abs(P_head[:, 0] - lip_ctr[0])
        # Taper outer wing width gracefully as it descends below mouth corners so tips end pointed & sleek
        drop_below_corner = np.clip((lip_ctr[2] - P_head[:, 2]) / max(lip_ctr[2] - stache_z_floor, 0.007), 0.0, 1.0)
        wing_outer_lim = lip_half_w + 0.0092 - 0.0036 * (drop_below_corner ** 1.30)
        wing_outer_fade = np.clip((wing_outer_lim - abs_dx_p) / 0.0030, 0.0, 1.0)
        wing_floor_fade = np.clip((P_head[:, 2] - stache_z_floor) / 0.0026, 0.0, 1.0) ** 0.75
        below_lip = P_head[:, 2] < lip_ctr[2] - 0.0005
        # Hug mouth corners tightly (lip_half_w - 0.4 mm) instead of carving a wide bald scoop at the commissure!
        wing_inner_gate = np.where(
            below_lip,
            np.clip((abs_dx_p - (lip_half_w - 0.0004)) / 0.0024, 0.0, 1.0),
            1.0,
        )
        dark_gate = np.clip((ms_src - ms_thr) / (1.0 - ms_thr), 0.0, 1.0) ** 1.05
        in_lips_ms = _in_lip_vermilion(P_head, pad_z=0.0003, pad_x=0.0003)
        stache_box_ms = (
            (~is_ear) & (~in_lips_ms) & (~in_nostrils)
            & (P_head[:, 2] <= stache_z_ceil)
            & (P_head[:, 2] >= stache_z_floor)
            & (abs_dx_p < stache_max_hw)
            & (P_head[:, 1] < eye_mid[1] + 0.002)
            & (N_head[:, 1] < -0.15)
        )
        w_st = np.where(stache_box_ms, dark_gate * wing_inner_gate * wing_outer_fade * wing_floor_fade * nose_feather * corner_fade, 0.0)
        # 3D morphological opening + largest connected component filter: eliminates ALL isolated dark
        # speckle/pimple dots in the nasolabial fold & beside mouth corners while preserving the solid mustache!
        act_idx = np.nonzero(w_st > 0.04)[0]
        if len(act_idx) > 80:
            from scipy.sparse.csgraph import connected_components

            act_pts = P_head[act_idx]
            at = cKDTree(act_pts)
            nbr_cnt = np.array([len(x) for x in at.query_ball_point(act_pts, 0.0025)])
            dense_local = nbr_cnt >= 4
            if int(dense_local.sum()) > 60:
                keep_idx = act_idx[dense_local]
                kt = cKDTree(P_head[keep_idx])
                kg = kt.sparse_distance_matrix(kt, max_distance=0.0022, output_type='coo_matrix')
                _, klab = connected_components(kg, directed=False)
                kcnt = np.bincount(klab)
                main_lab = int(np.argmax(kcnt))
                clean_mask = np.zeros(len(P_head), dtype=bool)
                clean_mask[keep_idx[klab == main_lab]] = True
                w_st = np.where(clean_mask, w_st, 0.0)
                # Compute smooth distance-from-bare-skin edge weight (excluding lips) for natural upper-arch feathering!
                bare_skin_mask = (~clean_mask) & (~in_lips_ms) & (~is_ear) & (P_head[:, 1] < eye_mid[1] + 0.010)
                if bare_skin_mask.any():
                    d_to_bare = np.zeros(len(P_head), dtype=np.float64)
                    d_to_bare[clean_mask], _ = cKDTree(P_head[bare_skin_mask]).query(P_head[clean_mask])
                    edge_ramp = np.clip(0.18 + 0.82 * (d_to_bare / 0.0030), 0.0, 1.0)
                    w_st = np.where(clean_mask, np.maximum(w_st, 0.48 * edge_ramp) * edge_ramp, 0.0)
    elif is_goatee:
        # Clean-shaven central upper lip, keeping sleek lateral horseshoe sides framing mouth corners into chin!
        lat_horse = np.clip((np.abs(P_head[:, 0] - lip_ctr[0]) - lip_half_w * 0.46) / 0.010, 0.0, 1.0)
        w_st = np.where(stache_box, np.maximum(stache_core, 0.45 * stache_arch) * lat_horse * nose_feather * corner_fade, 0.0)
    else:
        w_st = np.where(stache_box, np.maximum(stache_core, 0.52 * stache_arch) * nose_feather * corner_fade, 0.0)
    if (w_st > 0.05).sum() > 80:
        n_ms = 17500 if is_mustache_only else (4200 if is_goatee else 8500)
        idx = rng.choice(len(P_head), n_ms, replace=True, p=w_st / w_st.sum())
        jit_r = 0.00050 if is_mustache_only else 0.0014
        r_ms, n_ms_v = _jitter_roots_continuous(P_head[idx], N_head[idx], head_tree, P_head, N_head, jit_r, rng)
        dw_ms = w_st[idx]
        nose_arch_r = nose_base[2] - 0.0008 + 0.0032 * np.clip(np.abs(r_ms[:, 0] - nose_base[0]) / max(nose_w, 0.012), 0.0, 1.5) ** 2
        if is_mustache_only:
            r_vd, r_vi4 = v_tree.query(r_ms, k=4)
            r_vw = 1.0 / np.maximum(r_vd, 1e-5)
            r_vw /= r_vw.sum(axis=1, keepdims=True)
            r_dark_src = dark_fine_v if is_silver else (0.68 * dark_crisp_v + 0.32 * dark_fine_v)
            r_dark = (r_dark_src[r_vi4] * r_vw).sum(axis=1)
            r_thr = 0.52 if is_silver else 0.77
            keep_r = (
                (~_in_lip_vermilion(r_ms, pad_z=0.0002, pad_x=0.0003))
                & (r_ms[:, 2] <= nose_arch_r - 0.0026)
                & (r_ms[:, 2] >= stache_z_floor)
                & (r_dark >= r_thr)
            )
        else:
            keep_r = (~_in_lip_vermilion(r_ms, pad_z=0.0012, pad_x=0.0014)) & (r_ms[:, 2] <= nose_arch_r)
        r_ms, n_ms_v, dw_ms = r_ms[keep_r], n_ms_v[keep_r], dw_ms[keep_r]
        if is_mustache_only and len(r_ms) > 500:
            from scipy.sparse.csgraph import connected_components

            rt = cKDTree(r_ms)
            # Strip sparse fringe speckles (< 18 roots in 2.0 mm) & keep single cohesive mustache body!
            rcnt = np.array([len(x) - 1 for x in rt.query_ball_point(r_ms, 0.0020)])
            dense_r = rcnt >= 18
            if int(dense_r.sum()) > 500:
                r_ms, n_ms_v, dw_ms = r_ms[dense_r], n_ms_v[dense_r], dw_ms[dense_r]
                rt2 = cKDTree(r_ms)
                rg2 = rt2.sparse_distance_matrix(rt2, max_distance=0.0014, output_type='coo_matrix')
                _, rlab = connected_components(rg2, directed=False)
                rmain = int(np.argmax(np.bincount(rlab)))
                keep_c = rlab == rmain
                r_ms, n_ms_v, dw_ms = r_ms[keep_c], n_ms_v[keep_c], dw_ms[keep_c]
        n_ms = len(r_ms)
        dx = r_ms[:, 0] - lip_ctr[0]
        lat = np.clip(np.abs(dx) / max(lip_half_w, 0.020), 0.0, 1.0)
        sx = np.sign(dx + rng.normal(0.0, 0.001, size=n_ms))
        if is_mustache_only:
            # AAA Groomed Combed Horseshoe/Chevron Mustache:
            # - Long overlapping 5.5-9.8 mm combed strands (shingled like roof tiles -> silky flow, zero Velcro dots!)
            # - Shorter 3.0-4.8 mm transition hairs along the top arch & pointed wing tips for soft pore feathering
            # - Live outward arch sweep (22-34 deg across upper lip) converging downward into sleek tapered wings
            # - Pillowy 3D lift (13-21 deg in lush core, 7-11 deg at rims) for authentic self-shadowing & volume
            # - Subtle directional micro-clumping (280 locks, 0.28 strength) + exact barber-trim along upper lip!
            in_tail = np.clip((lip_ctr[2] + 0.002 - r_ms[:, 2]) / max(lip_ctr[2] + 0.002 - stache_z_floor, 0.008), 0.0, 1.0)
            z_top_ms = (
                nose_base[2] - 0.0030 + 0.0030 * np.clip(np.abs(r_ms[:, 0] - nose_base[0]) / max(nose_w, 0.012), 0.0, 1.5) ** 2
            )
            # Distance down from top arch (0 at top feather edge -> 1 inside lush core)
            t_from_top = np.clip((z_top_ms - r_ms[:, 2]) / 0.0042, 0.0, 1.0)
            # Gentle inward convergence on outer wing perimeter so wing edges stay sleek & never splay onto cheeks
            outer_wing_t = np.clip((np.abs(dx) - (lip_half_w + 0.0050)) / 0.0055, 0.0, 1.0)
            lat_sweep = (0.09 + 0.42 * (lat ** 0.85)) * (1.0 - 0.82 * in_tail) - 0.14 * outer_wing_t * (0.4 + 0.6 * in_tail)
            f_ms = np.column_stack([
                sx * lat_sweep,
                np.full(n_ms, 0.08),
                -(0.98 - 0.20 * lat * (1.0 - 0.85 * in_tail)),
            ]) + rng.normal(0.0, 0.042, size=(n_ms, 3))
            # Natural groomed lengths: 2.6 mm feathered top border -> 5.8-8.8 mm silky overlapping curtain -> 2.8-4.5 mm sleek wing tips
            core_w = np.clip(dw_ms, 0.18, 1.0) * (0.38 + 0.62 * t_from_top)
            tail_len_taper = 1.0 - 0.52 * (in_tail ** 1.15)
            len_ms = (0.0026 + 0.0062 * core_w) * tail_len_taper * rng.uniform(0.82, 1.18, size=n_ms)
            # Natural 3D arch volume: 11-18 deg emergence in dense center, flatter 6-10 deg at upper border & wing tips
            lift_core = (6.2 + 10.5 * core_w * (1.0 - 0.45 * in_tail)) + rng.uniform(-1.5, 2.2, size=n_ms)
            pts_ms = _grow_surface_hugging_strands(
                r_ms, n_ms_v, f_ms, len_ms, lift_core, droop_m=0.00048, curl_amp=0.055,
                head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
                clump_k=min(240, max(n_ms // 45, 0)), clump_strength=0.22,
            )
            # Barber-trim strands cleanly along the upper lip vermilion border & wing floor with organic scissor feathering!
            pts_ms, _ = _barber_trim_mustache_strands(
                pts_ms, ux_s, uz_s, lip_xmin, lip_xmax,
                wing_floor_z=stache_z_floor - 0.0006, rng=rng,
                overhang_m=0.0006, jitter_m=0.00065, min_len_m=0.0014,
            )
        else:
            f_ms = np.column_stack([
                sx * (0.16 + 0.62 * lat),
                np.full(n_ms, 0.14),
                -(0.96 - 0.34 * lat),
            ]) + rng.normal(0.0, 0.095, size=(n_ms, 3))
            t_vert = np.clip((nose_base[2] - r_ms[:, 2]) / max(nose_base[2] - lip_top_z, 0.010), 0.0, 1.0)
            # Feathered length: short soft 1.1 mm directly under nostrils -> 3.3 mm sweeping toward upper lip
            len_ms = (0.0011 + 0.0022 * (0.25 + 0.75 * t_vert) * (0.50 + 0.50 * dw_ms)) * rng.uniform(0.76, 1.18, size=n_ms)
            pts_ms = _grow_surface_hugging_strands(
                r_ms, n_ms_v, f_ms, len_ms, rng.uniform(13.0, 21.0, size=n_ms), droop_m=0.00045, curl_amp=0.14,
                head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
                clump_k=0, clump_strength=0.0,
            )
            ok_ms = ~_in_lip_vermilion(pts_ms[:, -1, :], pad_z=0.0003, pad_x=0.0005)
            pts_ms = pts_ms[ok_ms]
        n_ms = len(pts_ms)
        b_parts.append(pts_ms)
        if is_silver:
            b_rads.append(rng.uniform(0.000066, 0.000094, size=n_ms).astype(np.float32))
            t_ms = np.where(rng.random(n_ms) < 0.30, rng.uniform(0.45, 0.85, size=n_ms), rng.uniform(-0.08, 0.55, size=n_ms))
        elif is_mustache_only:
            # Fine crisp individual mustache fibers (72-104 um) with subtle charcoal-to-espresso highlight variation
            # so combed strands separate visually under sunlight instead of merging into a flat black bar!
            b_rads.append(rng.uniform(0.000036, 0.000052, size=n_ms).astype(np.float32))
            u_m = rng.random(n_ms)
            t_ms = np.where(
                u_m < 0.08,
                rng.uniform(0.40, 0.80, size=n_ms),
                np.where(u_m < 0.30, rng.uniform(-0.15, 0.40, size=n_ms), rng.uniform(-0.74, -0.15, size=n_ms)),
            )
        else:
            b_rads.append(rng.uniform(0.000048, 0.000074, size=n_ms).astype(np.float32))
            t_ms = np.where(rng.random(n_ms) < 0.18, rng.uniform(0.42, 0.72, size=n_ms), rng.uniform(-0.36, 0.42, size=n_ms))
        b_tints.append(t_ms.astype(np.float32))
        b_kinds.append(np.full(n_ms, 3, dtype=np.int32))
        print(f'  FacialHair mustache: {n_ms} continuous fine strands', flush=True)

    # ------------------------------------------------------------------
    # ZONE 1b: SLEEK PRE-AURICULAR SIDEBURNS (mustache-only characters like Diego!)
    # Scalp hair sweeps upward/back above the ear, so clean downward-tapered sideburns directly in front
    # of both ears (down to mid-ear / tragus) complete the authentic Mediterranean rogue profile!
    # ------------------------------------------------------------------
    if is_mustache_only:
        sb_box = (
            (~is_ear)
            & (np.abs(P_head[:, 0]) > 0.056)
            & (P_head[:, 1] > ear_front_y - 0.018) & (P_head[:, 1] < ear_front_y - 0.001)
            & (P_head[:, 2] > ear_bot_z + 0.013) & (P_head[:, 2] < ear_top_z + 0.006)
        )
        # Smooth organic tapered sideburn silhouette (fuller at upper temple, tapering cleanly to mid-ear tip!)
        sb_z_t = np.clip((P_head[:, 2] - (ear_bot_z + 0.013)) / max((ear_top_z + 0.006) - (ear_bot_z + 0.013), 0.02), 0.0, 1.0)
        sb_front_y = (ear_front_y - 0.016) + 0.005 * (1.0 - sb_z_t)
        sb_w_y = np.clip((P_head[:, 1] - sb_front_y) / 0.004, 0.0, 1.0) * np.clip((ear_front_y - 0.001 - P_head[:, 1]) / 0.003, 0.0, 1.0)
        sb_w_z = np.clip(sb_z_t / 0.18, 0.0, 1.0)
        w_sb = np.where(sb_box, sb_w_y * sb_w_z, 0.0)
        if (w_sb > 0.05).sum() > 40:
            n_sb = 3400
            idx_sb = rng.choice(len(P_head), n_sb, replace=True, p=w_sb / w_sb.sum())
            r_sb, n_sb_v = _jitter_roots_continuous(P_head[idx_sb], N_head[idx_sb], head_tree, P_head, N_head, 0.0013, rng)
            f_sb = np.column_stack([
                np.zeros(len(r_sb)),
                np.full(len(r_sb), 0.10),
                np.full(len(r_sb), -0.99),
            ]) + rng.normal(0.0, 0.05, size=(len(r_sb), 3))
            z_sb_t = np.clip((r_sb[:, 2] - (ear_bot_z + 0.013)) / 0.035, 0.0, 1.0)
            len_sb = (0.0030 + 0.0045 * z_sb_t) * rng.uniform(0.80, 1.18, size=len(r_sb))
            pts_sb = _grow_surface_hugging_strands(
                r_sb, n_sb_v, f_sb, len_sb, rng.uniform(7.0, 12.0, size=len(r_sb)), droop_m=0.0002, curl_amp=0.04,
                head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
                clump_k=0, clump_strength=0.0,
            )
            b_parts.append(pts_sb)
            b_rads.append(rng.uniform(0.000052, 0.000078, size=len(pts_sb)).astype(np.float32))
            b_tints.append(rng.uniform(-0.75, -0.05, size=len(pts_sb)).astype(np.float32))
            b_kinds.append(np.full(len(pts_sb), 3, dtype=np.int32))
            print(f'  FacialHair sideburns: {len(pts_sb)} sleek pre-auricular strands', flush=True)

    # ------------------------------------------------------------------
    # ZONE 2: DENSE CHIN + SOUL PATCH + LOWER FRONT JAW BEARD (kind=3, 8 pts, 1.4-2.9 mm)
    # Concentrated strictly on mustache/chin/front jawline; smoothly hands off to crisp short stubble on cheeks & temples!
    # ------------------------------------------------------------------
    # Single smooth concave upper cheek line: mustache corner -> cheek hollow -> gentle rise to pre-auricular bridge!
    chk_y_pts = np.array([
        float(lip_ctr[1]) - 0.005,
        float(lip_ctr[1]) + 0.028,
        float(ear_front_y) - 0.020,
        float(ear_front_y) - 0.002,
    ], dtype=np.float64)
    chk_z_pts = np.array([
        float(nose_base[2]) - 0.004,
        float(lip_ctr[2]) + 0.015,
        float(ear_bot_z) + 0.022,
        float(ear_bot_z) + 0.036,
    ], dtype=np.float64)
    ord_c = np.argsort(chk_y_pts)
    cheek_line_z = np.interp(P_head[:, 1], chk_y_pts[ord_c], chk_z_pts[ord_c])
    # Wide 24 mm organic density fade across the upper cheek & pre-auricular temple (zero hard border or fur block!)
    cheek_fade = np.clip((cheek_line_z + 0.014 - P_head[:, 2]) / 0.026, 0.0, 1.0) ** 1.30
    # Soft fade-out of Zone 2 inside the mustache box so mouth corners NEVER double-stack Zone 1 + Zone 2!
    in_stache_core = (
        (P_head[:, 2] <= nose_arch_z)
        & (P_head[:, 2] >= lip_ctr[2] - 0.004)
        & (np.abs(P_head[:, 0] - lip_ctr[0]) < lip_half_w + 0.011)
        & (P_head[:, 1] < eye_mid[1] + 0.002)
    )
    beard_region = (
        (~is_ear) & (~in_lips) & (~in_nostrils) & above_jaw & (~in_stache_core)
        & (P_head[:, 1] < ear_lim_y)
        & (P_head[:, 2] < cheek_line_z + 0.014)
    )
    chin_prominence = np.exp(-((P_head[:, 0] - chin_p[0]) / 0.056) ** 2) * np.clip((lip_ctr[2] - P_head[:, 2]) / 0.018, 0.0, 1.0)
    # Natural soul patch under lower lip (lm68[57]) so there's zero bald gap between lower lip and chin!
    soul_patch = (
        np.exp(-((P_head[:, 0] - lip_ctr[0]) / 0.016) ** 2)
        * np.exp(-((P_head[:, 2] - (lip_bot_z - 0.008)) / 0.012) ** 2)
        * (P_head[:, 1] < eye_mid[1] + 0.002)
    )
    # Longer beard hairs (Zone 2) stay focused on chin, soul patch, and lower jaw ridge — fading smoothly OUT
    # on mid/upper cheeks & pre-auricular temples so cheeks/temples render cleanly!
    jaw_ridge = np.clip((z_jaw_floor + (0.024 if is_goatee else 0.036) - P_head[:, 2]) / (0.018 if is_goatee else 0.026), 0.0, 1.0)
    front_jaw_focus = np.clip((ear_front_y - 0.018 - P_head[:, 1]) / 0.045, 0.12, 1.0)
    if is_none_beard or is_mustache_only:
        w_bd = np.zeros(len(P_head), dtype=np.float64)
    elif is_goatee:
        # Sculpted pointed chin goatee + dense soul patch + tight jawline strap (keeping hollow upper cheeks clean!)
        goatee_v = np.exp(-((P_head[:, 0] - chin_p[0]) / 0.034) ** 2) * np.clip((lip_bot_z - 0.002 - P_head[:, 2]) / 0.014, 0.0, 1.0)
        base_dens_bd = np.maximum.reduce([
            1.00 * goatee_v,
            0.85 * soul_patch,
            0.52 * jaw_ridge * np.clip((d_fine - 0.08) / 0.35, 0.25, 1.0),
        ])
        w_bd = np.where(beard_region, base_dens_bd * cheek_fade * jaw_bottom_fade * rear_fade, 0.0)
    else:
        base_dens_bd = np.maximum.reduce([
            0.95 * chin_prominence,
            0.65 * soul_patch,
            0.58 * jaw_ridge * front_jaw_focus * (0.45 + 0.55 * np.clip((d_soft - 0.06) / 0.40, 0.0, 1.0)),
        ])
        w_bd = np.where(beard_region, base_dens_bd * cheek_fade * jaw_bottom_fade * rear_fade, 0.0)

    if (w_bd > 0.03).sum() > 150:
        n_bd = (24000 if is_silver else 18500) if is_goatee else 15500
        idx = rng.choice(len(P_head), n_bd, replace=True, p=w_bd / w_bd.sum())
        r_bd, n_bd_v = _jitter_roots_continuous(P_head[idx], N_head[idx], head_tree, P_head, N_head, 0.0016, rng)
        dw_bd = w_bd[idx]
        cp_bd = chin_prominence[idx]
        z_jaw_r = np.interp(r_bd[:, 1], jaw_y_s, jaw_z_s)
        keep_r = (~_in_lip_vermilion(r_bd, pad_z=0.0012, pad_x=0.0014)) & (r_bd[:, 2] > z_jaw_r)
        r_bd, n_bd_v, dw_bd, cp_bd, z_jaw_r = (
            r_bd[keep_r], n_bd_v[keep_r], dw_bd[keep_r], cp_bd[keep_r], z_jaw_r[keep_r]
        )
        n_bd = len(r_bd)
        lat_t = np.clip(np.abs(r_bd[:, 0] - chin_p[0]) / 0.055, 0.0, 1.0)
        # Anatomical chin & lower-jawline flow: downward converging into pointed goatee tip when is_goatee!
        inward_x = -r_bd[:, 0] * (5.2 if is_goatee else 1.8) * (1.0 - lat_t) - np.sign(r_bd[:, 0]) * 0.08 * lat_t
        f_bd = np.column_stack([
            inward_x,
            (0.04 if is_goatee else 0.08) * (1.0 - lat_t) - 0.14 * lat_t + np.where(r_bd[:, 2] < z_jaw_r + 0.014, 0.18, 0.0),
            np.full(n_bd, -0.96 if is_goatee else -0.94),
        ]) + rng.normal(0.0, 0.11 if is_goatee else 0.13, size=(n_bd, 3))
        if is_goatee:
            # Pointed sculpted chin goatee: longer 8..18 mm at central chin tip tapering sharply in a V-point
            # and hanging naturally downward off the lower chin instead of wrapping underneath into the throat!
            chin_v_x = np.exp(-((r_bd[:, 0] - chin_p[0]) / 0.017) ** 2)
            chin_v_z = np.clip((lip_bot_z - 0.006 - r_bd[:, 2]) / 0.026, 0.0, 1.0)
            chin_tip_w = chin_v_x * chin_v_z
            len_bd = (0.0018 + 0.0016 * dw_bd + 0.0145 * chin_tip_w) * rng.uniform(0.78, 1.22, size=n_bd)
            # Grow normal surface-hugging strands first, then let the central V-goatee tip hang cleanly downward
            # converging gently toward X=0 so Xardas gets his iconic sharp necromancer goatee silhouette!
            pts_bd = _grow_surface_hugging_strands(
                r_bd, n_bd_v, f_bd, len_bd, rng.uniform(14.0, 24.0, size=n_bd), droop_m=0.0014, curl_amp=0.10,
                head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
                clump_k=0, clump_strength=0.0,
            )
            hang_m = chin_tip_w > 0.25
            if hang_m.any():
                # Free-hanging V-tuft for central chin strands: root anchored sub-dermally, body drapes straight down & slightly forward
                r_h = r_bd[hang_m]
                n_h = n_bd_v[hang_m]
                l_h = len_bd[hang_m]
                w_h = chin_tip_w[hang_m]
                t_u = np.linspace(0.0, 1.0, 8)[None, :, None]
                # Straight downward-and-slightly-forward pointed tuft converging inward toward x=chin_p[0]
                dir_h = np.column_stack([
                    -(r_h[:, 0] - chin_p[0]) * 18.0,
                    np.full(len(r_h), -0.14),
                    np.full(len(r_h), -0.98),
                ]) + rng.normal(0.0, 0.06, size=(len(r_h), 3))
                dir_h /= np.maximum(np.linalg.norm(dir_h, axis=1, keepdims=True), 1e-9)
                free_pts = (
                    (r_h - n_h * 0.00055)[:, None, :]
                    + dir_h[:, None, :] * (l_h[:, None, None] * t_u)
                    + n_h[:, None, :] * (0.0014 * np.sin(t_u * np.pi) * w_h[:, None, None])
                )
                # Blend smoothly from surface-hugging (edge) to free-hanging pointed V-tip (center)
                bw = np.clip((w_h - 0.25) / 0.45, 0.0, 1.0)[:, None, None] * (t_u ** 0.85)
                pts_bd[hang_m] = pts_bd[hang_m] * (1.0 - bw) + free_pts * bw
        else:
            len_bd = (0.0013 + 0.0011 * dw_bd + 0.0011 * cp_bd) * rng.uniform(0.75, 1.22, size=n_bd)
            pts_bd = _grow_surface_hugging_strands(
                r_bd, n_bd_v, f_bd, len_bd, rng.uniform(16.0, 26.0, size=n_bd), droop_m=0.00035, curl_amp=0.14,
                head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
                clump_k=0, clump_strength=0.0,
            )
        ok_bd = ~_in_lip_vermilion(pts_bd[:, -1, :], pad_z=0.0005, pad_x=0.0008)
        pts_bd = pts_bd[ok_bd]
        n_bd = len(pts_bd)
        b_parts.append(pts_bd)
        if is_silver:
            b_rads.append(rng.uniform(0.000068, 0.000098, size=n_bd).astype(np.float32))
            t_bd = np.where(rng.random(n_bd) < 0.32, rng.uniform(0.48, 0.86, size=n_bd), rng.uniform(-0.08, 0.56, size=n_bd))
        else:
            b_rads.append(rng.uniform(0.000046, 0.000068, size=n_bd).astype(np.float32))
            t_bd = np.where(rng.random(n_bd) < 0.18, rng.uniform(0.40, 0.70, size=n_bd), rng.uniform(-0.38, 0.40, size=n_bd))
        b_tints.append(t_bd.astype(np.float32))
        b_kinds.append(np.full(n_bd, 3, dtype=np.int32))
        print(f'  FacialHair chin/soul/front-jaw beard: {n_bd} continuous fine strands', flush=True)

    # ------------------------------------------------------------------
    # ZONE 3: CONTINUOUS ANATOMICAL 2-3 DAY STUBBLE (kind=5->4, 3 pts, 0.75-1.70 mm)
    # Seamless chin -> lower cheek -> jaw angle (gonion) -> light pre-auricular sideburn fade!
    # True anatomical grain: straight down at sideburns, downward & slightly forward on cheeks,
    # crisp 22-38 deg bristle emergence with organic micro-angle jitter (real stubble, zero fur!).
    # ------------------------------------------------------------------
    # Continuous anatomical base density (never collapses into bald cheek islands if skin lighting varies!)
    # High on chin/jawline (0.85), medium on cheek/gonion (0.50), light & sparse on upper cheek/temple (0.14..0.28)
    anat_stubble = (
        0.48
        + 0.36 * jaw_ridge
        + 0.28 * chin_prominence
        - 0.24 * np.clip((P_head[:, 1] - (-0.040)) / 0.035, 0.0, 1.0) * np.clip((P_head[:, 2] - (ear_bot_z - 0.010)) / 0.032, 0.0, 1.0)
    )
    # Gentle modulation from Concept skin contrast (keeps natural patchy realism without carving vertical walls!)
    photo_mod = 0.65 + 0.45 * np.clip((d_soft - 0.08) / 0.45, 0.0, 1.0)
    if is_none_beard or is_mustache_only:
        w_vl = np.zeros(len(P_head), dtype=np.float64)
    elif is_goatee:
        # In goatee mode, restrict short stubble strictly to the lower jawline & pre-auricular sideburn edge (clean gaunt cheeks!)
        jaw_edge_only = np.clip((z_jaw_floor + 0.022 - P_head[:, 2]) / 0.014, 0.0, 1.0)
        pre_ear_sb = np.clip((P_head[:, 1] - (ear_front_y - 0.020)) / 0.014, 0.0, 1.0) * np.clip((ear_top_z - P_head[:, 2]) / 0.020, 0.0, 1.0)
        w_vl = np.where(
            beard_region,
            np.maximum(jaw_edge_only, 0.65 * pre_ear_sb) * np.clip((d_fine - 0.06) / 0.30, 0.15, 1.0) * cheek_fade * jaw_bottom_fade * rear_fade,
            0.0,
        )
    else:
        w_vl = np.where(
            beard_region,
            np.clip(anat_stubble * photo_mod, 0.0, 1.0) * cheek_fade * jaw_bottom_fade * rear_fade,
            0.0,
        )
    if (w_vl > 0.02).sum() > 150:
        n_st = 14000 if is_goatee else 32000
        idx = rng.choice(len(P_head), n_st, replace=True, p=w_vl / w_vl.sum())
        r_st, n_st_v = _jitter_roots_continuous(P_head[idx], N_head[idx], head_tree, P_head, N_head, 0.0016, rng)
        dw_st = w_vl[idx]
        z_jaw_s_r = np.interp(r_st[:, 1], jaw_y_s, jaw_z_s)
        keep_s = (~_in_lip_vermilion(r_st, pad_z=0.0012, pad_x=0.0014)) & (r_st[:, 2] > z_jaw_s_r)
        r_st, n_st_v, dw_st, z_jaw_s_r = r_st[keep_s], n_st_v[keep_s], dw_st[keep_s], z_jaw_s_r[keep_s]
        n_st = len(r_st)
        # True anatomical facial-hair grain:
        #   - Pre-auricular / sideburn (y > -2.8 cm): strictly vertical downward (y_dir ~ +0.06)
        #   - Mid & lower cheeks (y < -2.8 cm): downward & slightly FORWARD toward jawline (y_dir ~ -0.18)
        #   - Under jaw border: subtle outward/backward watershed transition
        is_pre_ear = np.clip((r_st[:, 1] - (-0.034)) / 0.016, 0.0, 1.0)
        y_grain = (1.0 - is_pre_ear) * (-0.18) + is_pre_ear * 0.06 + np.where(r_st[:, 2] < z_jaw_s_r + 0.012, 0.16, 0.0)
        f_st = np.column_stack([
            -np.sign(r_st[:, 0]) * 0.08 * (1.0 - is_pre_ear),
            y_grain,
            np.full(n_st, -0.96),
        ]) + rng.normal(0.0, 0.20, size=(n_st, 3))
        # Crisp 2-3 day stubble lengths: 0.72 mm on upper cheek/temple -> 1.65 mm on lower cheek/jawline!
        len_st = (0.00072 + 0.00095 * np.clip(dw_st, 0.0, 1.0)) * rng.uniform(0.72, 1.28, size=n_st)
        pts_st = _grow_surface_hugging_strands(
            r_st, n_st_v, f_st, len_st, rng.uniform(22.0, 38.0, size=n_st), droop_m=0.00008, curl_amp=0.06,
            head_tree=head_tree, P_head=P_head, N_head=N_head, n_pts=8, rng=rng,
            clump_k=0, clump_strength=0.0,
        )
        b_parts.append(pts_st)
        if is_silver:
            b_rads.append(rng.uniform(0.000052, 0.000076, size=n_st).astype(np.float32))
            b_tints.append(rng.uniform(-0.06, 0.62, size=n_st).astype(np.float32))
        else:
            b_rads.append(rng.uniform(0.000038, 0.000058, size=n_st).astype(np.float32))
            b_tints.append(rng.uniform(-0.34, 0.38, size=n_st).astype(np.float32))
        b_kinds.append(np.full(n_st, 5, dtype=np.int32))
        print(f'  FacialHair continuous anatomical stubble: {n_st} crisp short bristles', flush=True)

    # ------------------------------------------------------------------
    # ZONE 4: EYEBROWS (Exact Concept/landmark centerline spline + live-curved hair integration!)
    # ------------------------------------------------------------------
    # MediaPipe/iBUG brow landmarks 17..26 trace the UPPER margin of the eyebrow; shifting down by ~2.5 mm
    # puts the spine dead-center along the real painted eyebrow from inner head through the curved outer tail!
    front_b = (~is_ear) & (P_head[:, 1] < eye_mid[1] + 0.015) & (N_head[:, 1] < -0.18)
    if xf and 'concept_68_cm' in xf:
        c68 = np.asarray(xf['concept_68_cm'], dtype=np.float64) * 0.01  # m: col 0 = X, col 1 = Z_up
        x_raw = 0.5 * (np.abs(c68[22:27, 0]) + np.abs(c68[21:16:-1, 0]))
        z_raw = 0.5 * (c68[22:27, 1] + c68[21:16:-1, 1]) - 0.0025
    else:
        x_raw = 0.5 * (np.abs(lm68_m[22:27, 0]) + np.abs(lm68_m[21:16:-1, 0]))
        z_raw = 0.5 * (lm68_m[22:27, 2] + lm68_m[21:16:-1, 2]) - 0.0038
    # Smooth cubic spline upsampling (5 -> 17 pts) so arch & downward outer tail curve cleanly with zero kinks!
    from scipy.interpolate import CubicSpline
    t5 = np.linspace(0.0, 1.0, len(x_raw))
    t17 = np.linspace(0.0, 1.0, 17)
    xs_sp = CubicSpline(t5, x_raw, bc_type='natural')(t17)
    zs_sp = CubicSpline(t5, z_raw, bc_type='natural')(t17)
    br_poly_l = np.column_stack([xs_sp, zs_sp])               # inner (0) -> outer (1)
    br_poly_r = np.column_stack([-xs_sp[::-1], zs_sp[::-1]])  # outer (0) -> inner (1)
    eye_z_mid = float(eye_mid[2])
    print(
        f'  FacialHair Concept brow centerline Z above eye (mm): '
        f'{[round((z - eye_z_mid) * 1000.0, 1) for z in zs_sp[::4]]}',
        flush=True,
    )

    def _eval_brow_frame(pts_xz):
        dr_, tr_, dz_r_, tx_r_, tz_r_ = _point_to_polyline_dist_xz(pts_xz, br_poly_r)
        dl_, tl_, dz_l_, tx_l_, tz_l_ = _point_to_polyline_dist_xz(pts_xz, br_poly_l)
        ul_ = dl_ < dr_
        d_ = np.where(ul_, dl_, dr_)
        ua_ = np.where(ul_, tl_, 1.0 - tr_)
        dz_ = np.where(ul_, dz_l_, dz_r_)
        stx_ = np.where(ul_, tx_l_, -tx_r_)
        stz_ = np.where(ul_, tz_l_, -tz_r_)
        hw_base = 0.0043 if is_mustache_only else 0.0054
        hw_ = hw_base * (1.0 - 0.56 * (ua_ ** 1.65))
        return d_, ua_, dz_, stx_, stz_, hw_

    d_br, u_arch, dz_br, spine_tx, spine_tz, br_hw = _eval_brow_frame(P_head[:, [0, 2]])
    r_norm = np.clip(d_br / np.maximum(br_hw, 1e-4), 0.0, 1.0)
    in_corridor = (1.0 - r_norm ** 2) ** 1.30
    head_fade = 0.28 + 0.72 * np.clip(u_arch / 0.20, 0.0, 1.0)
    tail_fade = 0.22 + 0.78 * np.clip((1.0 - u_arch) / 0.24, 0.0, 1.0)
    w_br = np.where(
        front_b & (r_norm < 1.0),
        in_corridor * head_fade * tail_fade * (0.45 + 0.55 * np.clip((d_fine - 0.06) / 0.34, 0.0, 1.0)),
        0.0,
    )
    if (w_br > 0.04).sum() > 80:
        n_br = 2900 if is_mustache_only else 2800
        idx = rng.choice(len(P_head), n_br, replace=True, p=w_br / w_br.sum())
        r_br, n_br_v = _jitter_roots_continuous(P_head[idx], N_head[idx], head_tree, P_head, N_head, 0.0012, rng)
        d0_b, ua0, dz0, _, _, hw0 = _eval_brow_frame(r_br[:, [0, 2]])
        # Drop any jittered root outside the exact brow corridor
        in_b = d0_b < hw0 * 0.98
        r_br, n_br_v, ua0, dz0, hw0 = r_br[in_b], n_br_v[in_b], ua0[in_b], dz0[in_b], hw0[in_b]
        n_br = len(r_br)

        # Shorter at inner head & outer tail (3.0-4.6 mm), sleek 4.5-6.6 mm in body so EVERY hair stays inside brow!
        end_taper = np.clip(ua0 / 0.22, 0.56, 1.0) * np.clip((1.0 - ua0) / 0.28, 0.48, 1.0)
        core_l = 0.76 + 0.24 * np.sqrt(np.clip(1.0 - (dz0 / np.maximum(hw0, 1e-4)) ** 2, 0.0, 1.0))
        len_br = (0.0030 + 0.0036 * end_taper * core_l) * rng.uniform(0.80, 1.15, size=n_br)

        # Integrate eyebrow strands along the LIVE curved brow spline tangent field so hairs follow the exact
        # arch & downward-curving outer tail instead of shooting off straight into the temple or forehead!
        n_pts = 8
        pts_br = np.empty((n_br, n_pts, 3), dtype=np.float64)
        pts_br[:, 0, :] = r_br - n_br_v * 0.00022
        cur = r_br.copy()
        ds = len_br / float(n_pts - 1)
        lift_rad = np.radians(rng.uniform(4.0, 7.5, size=n_br))
        jitter = rng.normal(0.0, 0.045, size=(n_br, 3))
        for s in range(1, n_pts):
            ts = s / float(n_pts - 1)
            _, hi = head_tree.query(cur)
            nh = N_head[hi]
            _, ua_s, dz_s, stx_s, stz_s, hw_s = _eval_brow_frame(cur[:, [0, 2]])
            v_rel = np.clip(dz_s / np.maximum(hw_s, 1e-4), -1.2, 1.2)
            # Gentle medial upward sweep (+26..36 deg, never vertical!), subtle upper/lower convergence (-0.28*v_rel)
            # that pulls rim hairs gently inward toward the brow centerline so tips never poke out of the brow!
            inner_up = 0.48 * np.clip(1.0 - ua_s / 0.22, 0.0, 1.0) ** 1.4
            conv_z = -0.32 * v_rel * (1.0 - 0.35 * np.clip(1.0 - ua_s / 0.20, 0.0, 1.0))
            f_step = np.column_stack([
                stx_s * (1.0 - 0.18 * inner_up),
                np.full(n_br, 0.06),
                stz_s + inner_up + conv_z,
            ]) + jitter
            tang = f_step - (f_step * nh).sum(axis=1, keepdims=True) * nh
            tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)
            l_eff = lift_rad * (1.0 - 0.72 * ts)
            step_dir = tang * np.cos(l_eff)[:, None] + nh * np.sin(l_eff)[:, None]
            step_dir /= np.maximum(np.linalg.norm(step_dir, axis=1, keepdims=True), 1e-9)
            cur = cur + step_dir * ds[:, None]
            _, hi2 = head_tree.query(cur)
            nh2, ph2 = N_head[hi2], P_head[hi2]
            sdf2 = ((cur - ph2) * nh2).sum(axis=1)
            min_gap = 0.00028 + 0.00028 * ts
            cur += np.maximum(min_gap - sdf2, 0.0)[:, None] * nh2
            pts_br[:, s, :] = cur

        b_parts.append(pts_br)
        if is_silver:
            b_rads.append(rng.uniform(0.000048, 0.000072, size=n_br).astype(np.float32))
            t_br = np.where(rng.random(n_br) < 0.32, rng.uniform(0.58, 0.92, size=n_br), rng.uniform(0.08, 0.68, size=n_br))
        elif is_mustache_only:
            # Refined, sculpted dark eyebrows (never heavy solid marker bars!)
            b_rads.append(rng.uniform(0.000034, 0.000048, size=n_br).astype(np.float32))
            t_br = np.where(rng.random(n_br) < 0.18, rng.uniform(-0.05, 0.28, size=n_br), rng.uniform(-0.68, -0.08, size=n_br))
        else:
            b_rads.append(rng.uniform(0.000032, 0.000046, size=n_br).astype(np.float32))
            t_br = np.where(rng.random(n_br) < 0.24, rng.uniform(0.55, 0.90, size=n_br), rng.uniform(0.05, 0.72, size=n_br))
        b_tints.append(t_br.astype(np.float32))
        b_kinds.append(np.full(n_br, 3, dtype=np.int32))
        print(f'  FacialHair eyebrows: {n_br} live-curved strands locked to Concept brow centerline', flush=True)

    if not b_parts:
        return None

    b_all = np.concatenate(b_parts, axis=0).astype(np.float32)
    np.savez(
        out_npz,
        pts=b_all,
        rad=np.concatenate(b_rads),
        tint=np.concatenate(b_tints),
        kind=np.concatenate(b_kinds),
    )
    print(f'Wrote AAA facial hair -> {out_npz} ({len(b_all)} total strands)', flush=True)
    return b_parts[0]
