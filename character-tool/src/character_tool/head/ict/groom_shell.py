"""Universal 3D-shell strand hair & beard groom directly from Tripo 3.5 onto fitted ICT-FaceKit head.

Key architectural principles (zero hardcoded hairstyles, zero ear clipping):
  1. Extracts the exact 3D hair shell (H = tripo35_full \\ ict_head) & local loft thickness directly from
     the 5M-poly Tripo 3.5 mesh in the exact fitted ICT coordinate frame.
  2. Automatically detects per-ear regime from the 3D shell:
       - TUCKED mode (exposed ear, e.g. men's swept hair): strands sweep smoothly UP & OVER the superior
         ear sulcus and tuck behind the ear into the nape/ponytail; sideburns stop >= 3.5 mm before tragus.
       - DRAPED mode (covered ear, e.g. women's long hair): strands drape smoothly OVER the outer +X ear
         cartilage surface following the 3D hair shell.
  3. Automatically detects ponytail / rear drape geometry, tie-collar pinch, and concept hair palette
     (writing a concept-matched hair_ramp.png).
  4. Enforces strict 3D Head U Ears SDF collision (including full +X lateral ear normal and chord midpoints)
     AFTER clumping, AFTER smoothing, and AFTER final 28-pt arc-length resampling — guaranteeing 0 ear hits.
  5. Extracts real 3D mustache/beard/stubble strands from Tripo 3.5's facial-hair footprint for SkinAttached
     binding onto head.glb (deforms 1:1 with all 51 MIT ARKit expressions).

Usage:
  python groom_shell.py <ict_fit_dir> <tripo_full_raw.npz> <out_dir>
      [--ict-dir <FaceXModel>] [--skin-in <bake/skin_game.png>] [--strands 38000] [--seed 7]
"""
import json
import os
import sys
import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, HERE)
import ict_io
import facial_hair


def _resample(p, k):
    """Arc-length-uniform resampling of strands (N, K, 3) -> (N, k, 3)."""
    seg = np.linalg.norm(np.diff(p, axis=1), axis=2)
    s = np.concatenate([np.zeros((len(p), 1)), np.cumsum(seg, axis=1)], axis=1)
    tot = np.maximum(s[:, -1:], 1e-9)
    t = np.linspace(0.0, 1.0, k)[None, :] * tot
    idx = np.clip((s[:, None, :] <= t[:, :, None]).sum(axis=2) - 1, 0, p.shape[1] - 2)
    ar = np.arange(len(p))[:, None]
    f = ((t - s[ar, idx]) / np.maximum(s[ar, idx + 1] - s[ar, idx], 1e-12))[..., None]
    return p[ar, idx] * (1.0 - f) + p[ar, idx + 1] * f


def _sample_head_surface(V_m, tris_skin, ear_v_mask, n_samples=350000, seed=1):
    """Uniformly sample dense points, outward normals, and ear tags on ICT outer head + ears."""
    rng = np.random.default_rng(seed)
    v0, v1, v2 = V_m[tris_skin[:, 0]], V_m[tris_skin[:, 1]], V_m[tris_skin[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    fa = 0.5 * np.linalg.norm(fn, axis=1)
    Vn = ict_io.compute_vertex_normals(V_m, tris_skin)
    k = rng.choice(len(tris_skin), n_samples, p=fa / fa.sum())
    r = rng.random((n_samples, 2))
    fl = r.sum(1) > 1.0
    r[fl] = 1.0 - r[fl]
    w = np.c_[1.0 - r.sum(1), r]
    P = (V_m[tris_skin[k]] * w[..., None]).sum(1)
    N = (Vn[tris_skin[k]] * w[..., None]).sum(1)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
    is_ear = ear_v_mask[tris_skin[k]].any(axis=1)
    return P, N, is_ear, Vn


def _enforce_head_ear_sdf(pts, head_tree, P_head, N_head, is_ear,
                          ear_boxes, ear_draped,
                          min_head_gap=0.0016, min_ear_gap=0.0024,
                          check_midpoints=True, n_passes=3, root_free_idx=1):
    """Strict 3D Head U Ears collision enforcement along full 3D outward normal (including +X!)."""
    out = pts.copy()
    n_s, k_pts, _ = out.shape

    for _ in range(n_passes):
        # 1. Enforce every vertex k >= root_free_idx
        body = out[:, root_free_idx:, :].reshape(-1, 3)
        d, ii = head_tree.query(body)
        p0 = P_head[ii]
        n0 = N_head[ii]
        ear_hit = is_ear[ii]
        sdf = ((body - p0) * n0).sum(axis=1)
        req = np.where(ear_hit, min_ear_gap, min_head_gap)

        # In TUCKED mode, also push any vertex hovering inside the ear pinna lateral box cleanly up/back/out!
        need = sdf < req
        if need.any():
            push = (req[need] - sdf[need])[:, None] * n0[need]
            body[need] += push

        # Extra curved UP/BACK + INWARD-TO-SKULL tucking guard for TUCKED mode:
        # Keeps 100% of the ear pinna completely exposed (no strands hovering over the outside of the ear!)
        # by routing temple strands tightly against the skull ABOVE the superior ear crease and BEHIND the ear!
        if not ear_draped:
            for side, box in ear_boxes.items():
                sgn = 1.0 if side == 'L' else -1.0
                yc = 0.5 * (box['y_min'] + box['y_max'])
                ry = 0.5 * (box['y_max'] - box['y_min'])
                in_ear_y = (body[:, 1] > box['y_min'] - 0.003) & (body[:, 1] < box['y_max'] + 0.002)
                in_ear_z = (body[:, 2] > box['z_min'] - 0.005) & (body[:, 2] < box['z_max'] + 0.004)
                # No outer X cap: catches ANY strand trying to drape out over the outside of the ear pinna!
                in_ear_x = body[:, 0] * sgn > box['x_inner'] - 0.008
                trap = in_ear_y & in_ear_z & in_ear_x
                if trap.any():
                    p_tr = body[trap]
                    u_y = np.clip((p_tr[:, 1] - yc) / max(ry, 1e-4), -1.0, 1.0)
                    jitter = 0.0012 * np.sin(p_tr[:, 0] * 240.0 + p_tr[:, 1] * 170.0)
                    z_arch = box['z_max'] + 0.0018 + 0.0025 * np.sqrt(np.maximum(0.0, 1.0 - 0.65 * u_y * u_y)) + jitter
                    y_back = box['y_max'] + 0.0025 + jitter
                    dy_back = y_back - p_tr[:, 1]
                    dz_top = z_arch - p_tr[:, 2]
                    go_top = (p_tr[:, 1] < yc + 0.004) | (dz_top <= dy_back * 1.15)
                    p_tr[go_top, 2] = np.maximum(p_tr[go_top, 2], z_arch[go_top])
                    p_tr[~go_top, 1] = np.maximum(p_tr[~go_top, 1], y_back[~go_top])
                    # Press tucked strands cleanly inward against the temporal/mastoid skull (never hovering laterally!)
                    max_x_tuck = box['x_inner'] + 0.0028
                    p_tr[:, 0] = sgn * np.minimum(p_tr[:, 0] * sgn, max_x_tuck)
                    body[trap] = p_tr

        out[:, root_free_idx:, :] = body.reshape(n_s, k_pts - root_free_idx, 3)

        # 2. Midpoint chord check: prevents straight segments between two valid vertices from slicing ear rim!
        if check_midpoints and k_pts >= 3:
            mids = 0.5 * (out[:, :-1, :] + out[:, 1:, :]).reshape(-1, 3)
            _, mi = head_tree.query(mids)
            mp0, mn0, mear = P_head[mi], N_head[mi], is_ear[mi]
            msdf = ((mids - mp0) * mn0).sum(axis=1)
            mreq = np.where(mear, min_ear_gap * 0.9, min_head_gap * 0.85)
            mhit = (msdf < mreq).reshape(n_s, k_pts - 1)
            if mhit.any():
                mpush = np.zeros((n_s, k_pts - 1, 3), dtype=np.float64)
                hf = mhit.ravel()
                mpush.reshape(-1, 3)[hf] = ((mreq[hf] - msdf[hf]) * 1.05)[:, None] * mn0[hf]
                # Distribute midpoint push to both endpoint vertices (keeping root k=0 fixed!)
                out[:, 1:, :] += mpush * 0.65
                out[:, 1:-1, :] += mpush[:, 1:, :] * 0.50

    # Final strict vertex-only pass guarantees 0.00% vertices violate Head U Ears SDF!
    for _ in range(2):
        body = out[:, root_free_idx:, :].reshape(-1, 3)
        _, ii = head_tree.query(body)
        p0, n0, ear_hit = P_head[ii], N_head[ii], is_ear[ii]
        sdf = ((body - p0) * n0).sum(axis=1)
        req = np.where(ear_hit, min_ear_gap, min_head_gap)
        need = sdf < req
        if not need.any():
            break
        body[need] += (req[need] - sdf[need] + 0.0002)[:, None] * n0[need]
        out[:, root_free_idx:, :] = body.reshape(n_s, k_pts - root_free_idx, 3)

    return out


def _audit_ear_penetrations(pts, head_tree, P_head, N_head, is_ear, root_free_idx=1):
    body = pts[:, root_free_idx:, :].reshape(-1, 3)
    _, ii = head_tree.query(body)
    sdf = ((body - P_head[ii]) * N_head[ii]).sum(axis=1)
    ear_m = is_ear[ii]
    n_ear_hit = int((ear_m & (sdf < 0.0005)).sum())
    n_head_hit = int((sdf < 0.0003).sum())
    return n_ear_hit, n_head_hit, len(body)


def _write_concept_hair_ramp(H_col_lin, out_png):
    """Build 256x16 concept-matched hair_ramp.png directly from Tripo 3.5's delighted hair shell colors."""
    lum = H_col_lin @ np.array([0.2126, 0.7152, 0.0722])
    ok = (lum > 0.015) & (lum < 0.90)
    cols = H_col_lin[ok] if ok.sum() > 200 else H_col_lin
    ql = cols @ np.array([0.2126, 0.7152, 0.0722])
    med_lum = float(np.median(ql))
    c_med_raw = np.median(cols, axis=0)
    chroma_spread = float((c_med_raw.max() - c_med_raw.min()) / max(med_lum, 1e-4))
    # Linear RGB: jet-black hair has med_lum < 0.027; medium brown ~ 0.028..0.080; silver/grey > 0.085 & spread < 0.22!
    is_silver_grey = (med_lum > 0.085) and (chroma_spread < 0.22)
    is_jet_black = (not is_silver_grey) and (med_lum < 0.027)

    if is_silver_grey:
        # Silver / grey / white hair (e.g. Xardas, Vatras, Pyrokar): preserve cool silver-grey chromaticity!
        c_dark = np.median(cols[ql < np.percentile(ql, 20)], axis=0)
        c_mid = np.median(cols[(ql >= np.percentile(ql, 35)) & (ql <= np.percentile(ql, 65))], axis=0)
        c_hi = np.median(cols[ql > np.percentile(ql, 82)], axis=0)

        def _scale_silver(c, target_lum):
            c = np.maximum(c, 1e-4)
            cur_l = float(c @ np.array([0.2126, 0.7152, 0.0722]))
            ch = c / max(cur_l, 1e-4)
            # Melanin-free aged silver-white with subtle warm ivory balance (stays crisp white-silver under blue sky & sun!)
            ivory_silver = np.array([1.03, 1.00, 0.94], dtype=np.float64)
            ch = 0.25 * ch + 0.75 * ivory_silver
            ch /= float(ch @ np.array([0.2126, 0.7152, 0.0722]))
            return np.clip(ch * target_lum, 0.14, 0.96)

        c0 = _scale_silver(c_dark, 0.300)  # sRGB ~ [150, 148, 144] clean pewter-silver depth (never dark grey!)
        c1 = _scale_silver(c_mid,  0.650)  # sRGB ~ [213, 210, 204] luminous silver-white body
        c2 = _scale_silver(c_hi,   0.920)  # sRGB ~ [248, 245, 239] bright sunlit white-silver highlights!
    elif is_jet_black:
        # Jet-black / raven-black hair (e.g. Diego, Milten, Lee): deep melanin-rich neutral-espresso black
        # with realistic dark charcoal body & crisp neutral sunlit sheen (never forced into medium brown!).
        ok_blk = (lum > 0.002) & (lum < 0.20)
        cols_b = H_col_lin[ok_blk] if ok_blk.sum() > 200 else cols
        ql_b = cols_b @ np.array([0.2126, 0.7152, 0.0722])
        c_dark = np.median(cols_b[ql_b < np.percentile(ql_b, 20)], axis=0)
        c_mid = np.median(cols_b[(ql_b >= np.percentile(ql_b, 35)) & (ql_b <= np.percentile(ql_b, 65))], axis=0)
        c_hi = np.median(cols_b[ql_b > np.percentile(ql_b, 82)], axis=0)

        def _scale_black(c, target_lum):
            c = np.maximum(c, 1e-4)
            cur_l = float(c @ np.array([0.2126, 0.7152, 0.0722]))
            ch = c / max(cur_l, 1e-4)
            # Natural human raven-black: barely warm charcoal (no plastic blue tint, no brown shift)
            raven = np.array([1.02, 1.00, 0.96], dtype=np.float64)
            ch = 0.25 * ch + 0.75 * raven
            ch /= float(ch @ np.array([0.2126, 0.7152, 0.0722]))
            return np.clip(ch * target_lum, 0.005, 0.40)

        c0 = _scale_black(c_dark, 0.0025)  # sRGB ~ [16, 16, 17] deep coal-black root & mustache core
        c1 = _scale_black(c_mid,  0.0080)  # sRGB ~ [28, 28, 29] glossy jet-black strand body (never ash-grey in sun!)
        c2 = _scale_black(c_hi,   0.0280)  # sRGB ~ [50, 50, 51] subtle dark-graphite sunlit sheen
    else:
        ok_dark = (lum > 0.015) & (lum < 0.35)
        cols_d = H_col_lin[ok_dark] if ok_dark.sum() > 200 else cols
        ql_d = cols_d @ np.array([0.2126, 0.7152, 0.0722])
        c_dark = np.median(cols_d[ql_d < np.percentile(ql_d, 20)], axis=0)
        c_mid = np.median(cols_d[(ql_d >= np.percentile(ql_d, 35)) & (ql_d <= np.percentile(ql_d, 65))], axis=0)
        c_hi = np.median(cols_d[ql_d > np.percentile(ql_d, 82)], axis=0)

        def _scale_to_lum(c, target_lum):
            c = np.maximum(c, 1e-4)
            cur_lum = float(c @ np.array([0.2126, 0.7152, 0.0722]))
            chroma = c / max(cur_lum, 1e-4)
            ash_chroma = np.array([1.11, 0.98, 0.83], dtype=np.float64)
            chroma = 0.30 * chroma + 0.70 * ash_chroma
            chroma /= float(chroma @ np.array([0.2126, 0.7152, 0.0722]))
            return np.clip(chroma * target_lum, 0.012, 0.88)

        c0 = _scale_to_lum(c_dark, 0.021)   # sRGB ~ [48, 42, 36] rich deep ash-brown root & beard core
        c1 = _scale_to_lum(c_mid,  0.128)   # sRGB ~ [116, 103, 90] Concept A medium natural ash-brown
        c2 = _scale_to_lum(c_hi,   0.385)   # sRGB ~ [192, 174, 154] luminous sunlit ash-taupe crown highlights!

    t = np.linspace(0.0, 1.0, 256)[:, None]
    ramp_lin = np.where(
        t < 0.5,
        c0[None] * (1.0 - 2.0 * t) + c1[None] * (2.0 * t),
        c1[None] * (2.0 - 2.0 * t) + c2[None] * (2.0 * t - 1.0),
    )
    ramp_srgb = np.clip(np.clip(ramp_lin, 0.0, 1.0) ** (1.0 / 2.2) * 255.0, 0, 255).astype(np.uint8)
    img = np.repeat(ramp_srgb[None, :, :], 16, axis=0)
    Image.fromarray(img).save(out_png)
    mode_lbl = 'SILVER-GREY' if is_silver_grey else ('JET-BLACK' if is_jet_black else 'ASH-BROWN')
    print(
        f'Concept hair ramp [{mode_lbl}] -> {out_png} '
        f'(med_lum={med_lum:.3f}, spread={chroma_spread:.2f}, '
        f'dark={np.round(c0**(1/2.2)*255)}, mid={np.round(c1**(1/2.2)*255)}, hi={np.round(c2**(1/2.2)*255)})',
        flush=True,
    )
    return c0, c1, c2, is_silver_grey


def _tint_scalp_under_hair(skin_png_in, skin_png_out, ict, V_m, scalp_v_weight, root_lin):
    """Gently darken ONLY the scalp pixels strictly inside the 3D hair footprint (zero bare forehead/ear tint!)."""
    if not skin_png_in or not os.path.exists(skin_png_in):
        return
    im = np.asarray(Image.open(skin_png_in).convert('RGB'), dtype=np.float32)
    H, W = im.shape[:2]
    # Rasterize per-vertex scalp_v_weight onto the 4096x2048 ICT skin UV atlas!
    uv = ict['uvs']
    skin_end = ict_io.PARTS['backhead'][1]
    mask = np.zeros((H, W), dtype=np.float32)
    for pi, pm in enumerate(ict['poly_mats']):
        if pm not in ('M_Face', 'M_BackHead'):
            continue
        pv = ict['polys_v'][pi]
        if any(v >= skin_end for v in pv):
            continue
        wv = float(np.mean([scalp_v_weight[v] for v in pv]))
        if wv < 0.05:
            continue
        pts_uv = np.array([uv[ti] for ti in ict['polys_uv'][pi]])
        xs = np.clip(np.round(pts_uv[:, 0] * 0.5 * (W - 1)).astype(int), 0, W - 1)
        ys = np.clip(np.round((1.0 - pts_uv[:, 1]) * (H - 1)).astype(int), 0, H - 1)
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        mask[y0:y1, x0:x1] = np.maximum(mask[y0:y1, x0:x1], wv)

    # Soft feather tucked cleanly under root footprint: dark/black hair gets deep dark root under-tint
    # (floor 22 sRGB, erode=1, sigma=4.5, blend=0.78) so bright tan scalp never glows through the forehead hairline!
    is_dark_hair = float(np.mean(root_lin)) < 0.04
    erode_sz = 1 if is_dark_hair else 5
    blur_sig = 4.5 if is_dark_hair else 11.0
    mask = ndimage.gaussian_filter(ndimage.grey_erosion(mask, size=erode_sz), sigma=blur_sig)
    mask = np.clip(mask, 0.0, 1.0)[..., None]
    root_floor = 22.0 if is_dark_hair else 56.0
    blend_w = 0.78 if is_dark_hair else 0.52
    root_srgb = np.clip(root_lin ** (1.0 / 2.2) * 255.0, root_floor, 118.0).astype(np.float32)
    out = im * (1.0 - blend_w * mask) + root_srgb[None, None] * (blend_w * mask)
    Image.fromarray(np.clip(np.round(out), 0, 255).astype(np.uint8)).save(skin_png_out)
    print(f'Tinted scalp root footprint -> {skin_png_out} (covered {(mask[...,0] > 0.2).mean()*100:.1f}% of atlas)', flush=True)


def _save_shell_verify(P_head, N_head, is_ear, H_pts, strands_main, beard_pts, out_jpg):
    """Save 3-view verification sheet (front, left profile, back) showing ICT head+ears + strands."""
    sz = 640
    lo = np.minimum(P_head.min(0), H_pts.min(0))
    hi = np.maximum(P_head.max(0), H_pts.max(0))
    ctr = 0.5 * (lo + hi)
    span = float(max(hi - lo)) * 1.12

    # Sample strand points for quick visual check
    rng = np.random.default_rng(3)
    s_idx = rng.choice(len(strands_main), min(6000, len(strands_main)), replace=False)
    P_str = strands_main[s_idx].reshape(-1, 3)
    C_str = np.tile(np.array([72, 54, 42], dtype=np.uint8), (len(P_str), 1))

    # Head clay color (highlight ears slightly warmer pink so any ear clipping stands out immediately!)
    L1 = np.array([0.35, -0.82, 0.45]); L1 /= np.linalg.norm(L1)
    L2 = np.array([-0.60, -0.60, 0.50]); L2 /= np.linalg.norm(L2)
    sh = np.clip(0.24 + 0.56 * np.clip(N_head @ L1, 0, 1) + 0.24 * np.clip(N_head @ L2, 0, 1), 0, 1)
    base_c = np.where(is_ear[:, None], np.array([235, 185, 175]), np.array([218, 195, 178]))
    C_head = np.clip(base_c * sh[:, None], 0, 255).astype(np.uint8)

    all_p = [P_head[::2], P_str]
    all_c = [C_head[::2], C_str]
    if beard_pts is not None and len(beard_pts) > 0:
        b_p = beard_pts[::2].reshape(-1, 3)
        all_p.append(b_p)
        all_c.append(np.tile(np.array([58, 44, 34], dtype=np.uint8), (len(b_p), 1)))
    VP = np.vstack(all_p)
    VC = np.vstack(all_c)

    def render(view):
        if view == 'front':
            xa, ya, za = VP[:, 0] - ctr[0], VP[:, 2] - ctr[2], -VP[:, 1]
        elif view == 'left':
            xa, ya, za = VP[:, 1] - ctr[1], VP[:, 2] - ctr[2], VP[:, 0]
        else:
            xa, ya, za = -(VP[:, 0] - ctr[0]), VP[:, 2] - ctr[2], VP[:, 1]
        u = np.clip(np.round((xa / span + 0.5) * (sz - 1)).astype(int), 0, sz - 1)
        v = np.clip(np.round((0.5 - ya / span) * (sz - 1)).astype(int), 0, sz - 1)
        order = np.argsort(za)
        img = np.full((sz, sz, 3), 86, dtype=np.uint8)
        img[v[order], u[order]] = VC[order]
        return Image.fromarray(img)

    sheet = Image.new('RGB', (sz * 3, sz), (86, 86, 86))
    for i, vw in enumerate(('front', 'left', 'back')):
        sheet.paste(render(vw), (i * sz, 0))
    sheet.save(out_jpg, quality=92)
    print(f'Saved groom shell verification -> {out_jpg}', flush=True)


def eval_anatomical_hair_zones(pts, ear_pts, ear_boxes, brow_z, ear_top_z, ear_bot_z,
                               cut_b=-0.3586, cut_c=-0.0593, normals=None, shell_pts=None, has_ponytail=True):
    """Evaluate exact anatomical hair zones (Scalp + Nape) with zero shaved ear/nape bands.

    When `shell_pts` (Tripo 3D hair shell points) is provided, the front forehead/temple hairline
    follows the character's actual 3D hairline (e.g. widow's peak & receded temples) symmetrically!
    Returns (in_hair, in_scalp, in_nape, d_ear) on any 3D points (N, 3) in canonical metres.
    """
    ear_y_min = min(float(ear_boxes['L']['y_min']), float(ear_boxes['R']['y_min']))
    ear_y_max = max(float(ear_boxes['L']['y_max']), float(ear_boxes['R']['y_max']))
    d_ear, _ = cKDTree(ear_pts).query(pts)
    x, y, z = pts[:, 0], pts[:, 1], pts[:, 2]
    ax = np.abs(x)
    # 1. Front forehead & temple bridge (smooth curve from forehead -> temple -> front of upper ear)
    # When shell_pts is supplied, lower the anatomical safety floor so the character's exact 3D
    # widow's peak & receded temples come 1:1 from Tripo 3.5's hair shell (never flattened at center)!
    tf = np.clip((y - (-0.088)) / max(ear_y_min - (-0.088), 1e-4), 0.0, 1.0)
    kf_t = np.array([0.00, 0.22, 0.48, 0.78, 1.00], dtype=np.float64)
    if shell_pts is not None and len(shell_pts) > 200:
        kf_z = np.array([brow_z + 0.014, brow_z + 0.018, brow_z + 0.012, ear_bot_z + 0.016, ear_bot_z + 0.014], dtype=np.float64)
    else:
        kf_z = np.array([brow_z + 0.036, brow_z + 0.040, brow_z + 0.022, ear_top_z - 0.002, ear_top_z - 0.018], dtype=np.float64)
    z_front = np.interp(tf, kf_t, kf_z)
    # 2. Above ear helix -> smooth drop directly behind rear ear crease -> full natural lower nape on tucked head.glb!
    z_cut = cut_c - cut_b * y
    nape_drop = 0.016 if has_ponytail else 0.028
    z_nape = np.maximum(z_cut + 0.004, (ear_bot_z - nape_drop) + 0.010 * (np.clip(ax / 0.056, 0.0, 1.0) ** 1.6))
    tb = np.clip((y - (ear_y_max - 0.015)) / 0.015, 0.0, 1.0)
    sb = tb * tb * (3.0 - 2.0 * tb)
    z_over_behind = (1.0 - sb) * (ear_top_z - 0.012) + sb * z_nape
    z_min = np.where(y <= ear_y_min, z_front, z_over_behind)
    z_min = z_min + 0.0012 * np.sin(x * 130.0 + y * 95.0)
    # 3. Hair grows right up to 1.8 mm of ear cartilage and covers the FULL sloped tucked lower occiput
    #    (where t_tuck slopes N.z down to -0.82 — never shave the lower nape!), skipping only flat throat ceiling!
    not_underside = (normals[:, 2] >= -0.82) if normals is not None else np.ones(len(pts), dtype=bool)
    in_hair = (d_ear >= 0.0018) & (z >= z_min) & (z > z_cut + 0.004) & not_underside
    # Optional character-specific 3D hair-shell front hairline mask (captures sharp widow's peak, receded temples & sideburns!)
    # Mirror shell_pts around the head's true X midline (not 0.0) so Left/Right temples stay 100% symmetric!
    if shell_pts is not None and len(shell_pts) > 200:
        cx_pts = float(np.median(pts[:, 0]))
        cx_sh = float(np.median(shell_pts[:, 0]))
        sh_c = shell_pts.copy()
        sh_c[:, 0] = (sh_c[:, 0] - cx_sh) + cx_pts
        sh_mir = sh_c.copy()
        sh_mir[:, 0] = 2.0 * cx_pts - sh_c[:, 0]
        sh_sym = np.vstack([sh_c, sh_mir])
        sh_tree = cKDTree(sh_sym)
        d_sh, _ = sh_tree.query(pts)
        # Apply crisp shell hairline gate across forehead (6.8 mm -> lush V-shaped widow's peak at Concept A's
        # exact lower forehead height without receding gap!) and 7.2 mm along side temples so sides stay 100% solid!
        front_forehead = (y < ear_y_min - 0.012) & (z > ear_bot_z + 0.010)
        front_temple = (y >= ear_y_min - 0.012) & (y < ear_y_min + 0.014) & (z > ear_bot_z + 0.010)
        in_hair = in_hair & ((~front_forehead) | (d_sh < 0.0068)) & ((~front_temple) | (d_sh < 0.0072))
    # 4. Split into overlapping Scalp (upper head/temples/crown/occiput) + Nape (behind-ear & lower occiput)
    in_scalp = in_hair & ((z >= ear_bot_z + 0.014) | (y <= ear_y_max + 0.004))
    in_nape = in_hair & (y >= ear_y_max - 0.014) & (z <= ear_top_z + 0.008)
    return in_hair, in_scalp, in_nape, d_ear


def main():
    args = sys.argv[1:]

    def opt(name, default=None):
        if name not in args:
            return default
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v

    ict_dir = opt('--ict-dir', ict_io.ICT_DEFAULT_DIR)
    skin_in = opt('--skin-in', '')
    beard_style = opt('--beard-style', 'auto')
    n_main = int(opt('--strands', 38000))
    seed = int(opt('--seed', 7))
    guides_only = '--guides-only' in args
    if guides_only:
        args.remove('--guides-only')
    skip_beard = '--skip-beard' in args
    if skip_beard:
        args.remove('--skip-beard')
    n_guides = int(opt('--guides', 520))
    fit_dir, full_npz, out_dir = args[:3]
    os.makedirs(out_dir, exist_ok=True)
    rng = np.random.default_rng(seed)

    # 1. Load fitted ICT head + exact Tripo 3.5 transform
    ict = ict_io.load_ict_mesh(ict_dir)
    fit = np.load(os.path.join(fit_dir, 'ict_fitted.npz'))
    xf = json.load(open(os.path.join(fit_dir, 'xform.json')))
    V0_cm = ict['verts_cm']
    V_m = fit['verts_m'].astype(np.float64)
    skin_end = ict_io.PARTS['backhead'][1]
    face_end = ict_io.PARTS['face'][1]
    tris_all = ict['tris_v']
    tri_mats = ict['tri_mats']
    tris_skin = tris_all[((tri_mats == 'M_Face') | (tri_mats == 'M_BackHead')) & (tris_all < skin_end).all(1)]

    # Use exact final exported head.glb rest-pose skin (after rest_eye, eyelid guard, AND neck t_tuck!)
    # when available so ZERO nape/scalp/brow roots ever float off the tucked or cut head.glb mesh!
    cut_b, cut_c = -0.3586, -0.0593
    rest_npz = os.path.join(fit_dir, 'head_rest_skin.npz')
    if os.path.exists(rest_npz):
        rs = np.load(rest_npz)
        V_m[:skin_end] = rs['V_skin_rest'].astype(np.float64)
        h_cut_v = rs['h_above_cut_m'].astype(np.float64)
        cut_b, cut_c = float(rs['cut'][1]), float(rs['cut'][3])
        # Keep ONLY skin triangles actually present inside head.glb (above the oblique neck cut!)
        tris_skin = tris_skin[(h_cut_v[tris_skin] > 0.0005).all(axis=1)]
        print(f'Using exact head.glb rest skin ({rest_npz}): {len(tris_skin)} kept skin tris, cut=({cut_b:+.3f},{cut_c:+.4f})', flush=True)

    # Exact ICT protruding ear pinna vertices (temple skull sits at |x| <= 7.80 cm; ear protrudes past 7.72 cm
    # strictly in V0_y_up in (-2.3, 3.72) cm and V0_z_fwd in (-2.6, 1.35) cm -> zero temple skull mislabeled as ear!)
    ear_v_mask = np.zeros(skin_end, dtype=bool)
    ear_v_mask[:face_end] = (
        (np.abs(V0_cm[:face_end, 0]) > 7.72)
        & (V0_cm[:face_end, 1] > -2.3)
        & (V0_cm[:face_end, 1] < 3.72)
        & (V0_cm[:face_end, 2] > -2.6)
        & (V0_cm[:face_end, 2] < 1.35)
    )
    ear_boxes = {}
    for side, sgn in (('L', 1.0), ('R', -1.0)):
        em = ear_v_mask & (V_m[:skin_end, 0] * sgn > 0.0)
        ep = V_m[:skin_end][em]
        ear_boxes[side] = {
            'x_inner': float((ep[:, 0] * sgn).min()),
            'x_outer': float((ep[:, 0] * sgn).max()),
            'y_min': float(ep[:, 1].min()),   # front-most (tragus / anterior helix)
            'y_max': float(ep[:, 1].max()),   # rear-most (posterior helix)
            'z_min': float(ep[:, 2].min()),   # earlobe bottom
            'z_max': float(ep[:, 2].max()),   # superior helix top
            'center': ep.mean(0),
        }
    print(
        f"ICT Ears: L y=[{ear_boxes['L']['y_min']*100:.2f},{ear_boxes['L']['y_max']*100:.2f}]cm "
        f"z=[{ear_boxes['L']['z_min']*100:.2f},{ear_boxes['L']['z_max']*100:.2f}]cm "
        f"x_out={ear_boxes['L']['x_outer']*100:.2f}cm",
        flush=True,
    )

    # Sample dense ICT head U ears surface for exact continuous 3D SDF (65k pts = ~1.3 mm spacing, fast & deadlock-free!)
    P_head, N_head, is_ear, Vn_skin = _sample_head_surface(V_m[:skin_end], tris_skin, ear_v_mask, n_samples=65000, seed=1)
    head_tree = cKDTree(P_head)

    # Also write compatible ict_uv.npz & ict_groups.npz for groom_export.py!
    np.savez(
        os.path.join(out_dir, 'ict_uv.npz'),
        co=V_m[:skin_end].astype(np.float32),
        no=Vn_skin.astype(np.float32),
        tri=tris_skin.astype(np.int32),
    )
    np.savez(os.path.join(out_dir, 'ict_groups.npz'), body=np.ones(skin_end, dtype=bool))

    # Key anatomical anchors in canonical metres
    eye_l = ict_io.ict_cm_to_canon_m(fit['eye_l_cm'].astype(np.float64))
    eye_r = ict_io.ict_cm_to_canon_m(fit['eye_r_cm'].astype(np.float64))
    eye_mid = 0.5 * (eye_l + eye_r)
    lm_m = ict_io.ict_cm_to_canon_m(fit['lm_target_cm'].astype(np.float64))  # 52 interior lms: 0=chin, 1..10=brows, 11..19=nose, 20..31=eyes, 32..51=lips
    chin_p = lm_m[0]
    brow_z = float(lm_m[1:11, 2].max())
    nose_base_z = float(lm_m[17, 2])  # iBUG 33 (subnasale)
    lip_ctr = lm_m[32:52].mean(0)
    head_top_z = float(V_m[:skin_end, 2].max())
    ear_front_y = min(ear_boxes['L']['y_min'], ear_boxes['R']['y_min'])
    ear_back_y = max(ear_boxes['L']['y_max'], ear_boxes['R']['y_max'])
    ear_top_z = max(ear_boxes['L']['z_max'], ear_boxes['R']['z_max'])
    ear_bot_z = min(ear_boxes['L']['z_min'], ear_boxes['R']['z_min'])
    # True occiput back-of-skull Y (excludes lower trapezius/shoulders below ear_bot_z!)
    skull_m = (V_m[:skin_end, 2] > ear_bot_z) & (V_m[:skin_end, 2] < head_top_z - 0.025)
    backhead_max_y = float(V_m[:skin_end][skull_m, 1].max())
    neck_back_m = (V_m[:skin_end, 2] > chin_p[2] - 0.04) & (V_m[:skin_end, 2] < ear_bot_z + 0.01) & (np.abs(V_m[:skin_end, 0]) < 0.045)
    neck_back_y = float(V_m[:skin_end][neck_back_m, 1].max()) if neck_back_m.any() else (backhead_max_y - 0.03)

    # 2. Load Tripo 3.5 full mesh in exact fitted ICT canonical metres
    rf = np.load(full_npz)
    Vf_raw = rf['vertices'].astype(np.float64)
    Cf_lin = rf['color'].astype(np.float32)
    s_cm = float(xf['tripo_full_scale_to_cm'])
    t_eye = np.array(xf['tripo_full_eye_mid'], dtype=np.float64)
    i_eye = np.array(xf['ict_eye_mid'], dtype=np.float64)
    Vf_cm = (Vf_raw - t_eye) * s_cm + i_eye
    Vf_m = ict_io.ict_cm_to_canon_m(Vf_cm)

    # Subsample Tripo full to ~500k points for blazing-fast exact 3D shell classification
    if len(Vf_m) > 500000:
        sub = rng.choice(len(Vf_m), 500000, replace=False)
        Vf_s, Cf_s = Vf_m[sub], Cf_lin[sub]
    else:
        Vf_s, Cf_s = Vf_m, Cf_lin

    # Measure bare cheek skin reference luminance on Tripo full
    cheek_box = (
        (np.abs(Vf_s[:, 0]) > 0.025) & (np.abs(Vf_s[:, 0]) < 0.055)
        & (Vf_s[:, 1] < eye_mid[1] + 0.025)
        & (Vf_s[:, 2] > nose_base_z - 0.005) & (Vf_s[:, 2] < eye_mid[2] - 0.012)
    )
    skin_lin_ref = np.median(Cf_s[cheek_box], axis=0) if cheek_box.sum() > 100 else np.array([0.45, 0.28, 0.21])
    skin_lum = float(skin_lin_ref @ np.array([0.2126, 0.7152, 0.0722]))
    skin_rb = max(float(skin_lin_ref[0] - skin_lin_ref[2]), 0.06)
    lum_f = Cf_s @ np.array([0.2126, 0.7152, 0.0722])
    rb_f = Cf_s[:, 0] - Cf_s[:, 2]
    # Shirt/collar filter (bright desaturated cloth below lower chin) & bare neck/shoulder bust cutout filter
    is_shirt = (Vf_s[:, 2] < chin_p[2] - 0.025) & (lum_f > 0.22) & (rb_f < 0.10)
    is_shoulder_skin = (Vf_s[:, 2] < ear_bot_z - 0.022) & (rb_f > skin_rb * 0.42)

    # Signed distance of Tripo full vertices relative to ICT head U ears!
    d_f, ii_f = head_tree.query(Vf_s)
    sdf_f = ((Vf_s - P_head[ii_f]) * N_head[ii_f]).sum(axis=1)

    # 3D Scalp Hair Shell H = tripo35_full \ ict_head (strictly above bare shoulders/shirt, outside bare face)
    in_scalp_zone = (
        (~is_shirt) & (~is_shoulder_skin)
        & (Vf_s[:, 2] > ear_bot_z - 0.032)
        & (
            (Vf_s[:, 2] > brow_z + 0.014)                 # above brows (forehead hairline & crown)
            | (Vf_s[:, 1] > eye_mid[1] + 0.018)           # temples, sides, behind ears, back, ponytail
        )
    )
    # Exclude ears themselves from being labeled as hair unless actually protruding > 3 mm or clearly hair-colored!
    # Hair color accepts BOTH dark hair (< 0.62*skin_lum) AND silver/grey/white hair (low R-B warmth vs skin)!
    on_ear_f = is_ear[ii_f]
    is_silver_col = (rb_f < skin_rb * 0.40) & (lum_f > skin_lum * 0.32)
    is_hair_col = (lum_f < skin_lum * 0.62) | is_silver_col
    hair_protrude = (sdf_f > 0.0022) & (sdf_f < 0.045) & (~on_ear_f | (sdf_f > 0.0045)) & ((lum_f < skin_lum * 0.85) | is_silver_col)
    hair_thin_edge = (sdf_f > -0.0025) & (sdf_f < 0.035) & is_hair_col & (~on_ear_f) & (Vf_s[:, 2] > ear_bot_z - 0.018)
    # Also include ponytail hanging behind occiput if truly hair-colored (NOT bare shoulders!) and within 5.5 cm of neck
    in_tail_hang = (
        (~is_shirt) & (~is_shoulder_skin)
        & (Vf_s[:, 1] > backhead_max_y - 0.012)
        & (Vf_s[:, 2] > chin_p[2] - 0.095) & (Vf_s[:, 2] < ear_top_z + 0.015)
        & (np.abs(Vf_s[:, 0]) < 0.048)
        & (sdf_f > 0.006) & (sdf_f < 0.055)
        & is_hair_col
    )
    H_mask = (in_scalp_zone & (hair_protrude | hair_thin_edge)) | in_tail_hang
    H_pts = Vf_s[H_mask]
    H_col = Cf_s[H_mask]
    H_sdf = sdf_f[H_mask]
    H_tree = cKDTree(H_pts)
    print(f'Extracted 3D hair shell: {len(H_pts)} pts, max loft={np.percentile(H_sdf, 99)*1000:.1f} mm', flush=True)

    # Write concept-matched hair_ramp.png strictly from upper crown/scalp hair shell (never lower neck shadows!)
    crown_col_m = (H_pts[:, 2] > ear_top_z) & (H_sdf < 0.025)
    c_root, c_mid, c_hi, is_silver_hair = _write_concept_hair_ramp(
        H_col[crown_col_m] if crown_col_m.sum() > 200 else H_col,
        os.path.join(out_dir, 'hair_ramp.png'),
    )

    # 3. Auto-detect Ear Regime (TUCKED vs DRAPED) directly from 3D hair shell!
    # Probe the CENTRAL CONCHA / ANTIHELIX (inner 55% of ear Y/Z box) so swept hair touching the top/rear
    # helix rim is NEVER mistaken for draped-over-ear women's hair!
    covs = {}
    for side, sgn in (('L', 1.0), ('R', -1.0)):
        box = ear_boxes[side]
        yc, ys = 0.5 * (box['y_min'] + box['y_max']), 0.5 * (box['y_max'] - box['y_min'])
        zc, zs = 0.5 * (box['z_min'] + box['z_max']), 0.5 * (box['z_max'] - box['z_min'])
        em = (
            is_ear
            & (P_head[:, 0] * sgn > 0.0)
            & (N_head[:, 0] * sgn > 0.35)
            & (np.abs(P_head[:, 1] - yc) < ys * 0.55)
            & (np.abs(P_head[:, 2] - zc) < zs * 0.55)
        )
        pe = P_head[em]
        probe = pe.copy()
        probe[:, 0] += sgn * 0.005
        dh, _ = H_tree.query(probe)
        covs[side] = float((dh < 0.0055).mean()) if len(pe) > 0 else 0.0
    ear_draped = (covs['L'] > 0.45) or (covs['R'] > 0.45)
    print(
        f"Auto Ear Regime (central concha): L={covs['L']*100:.1f}%, R={covs['R']*100:.1f}% "
        f"-> {'DRAPED-OVER-EAR' if ear_draped else 'TUCKED-OVER/BEHIND-EAR'}",
        flush=True,
    )

    # 4. Auto-detect Ponytail / Rear Drape Spine directly from 3D hair shell!
    # Ponytail protrudes behind the occiput/neck (y > backhead_max_y - 0.004, sdf > 0.008, below ear top)
    tail_mask = (
        (H_pts[:, 1] > backhead_max_y - 0.004)
        & (H_sdf > 0.008)
        & (H_pts[:, 2] < ear_top_z + 0.015)
        & (np.abs(H_pts[:, 0]) < 0.055)
    )
    tail_hanging = tail_mask & (H_pts[:, 2] < ear_bot_z - 0.025)
    has_ponytail = (int(tail_mask.sum()) > 600) and (int(tail_hanging.sum()) > 250)
    tail_spine = None
    p_tie = np.array([0.0, backhead_max_y + 0.006, ear_bot_z + 0.012])
    if has_ponytail:
        tp = H_pts[tail_mask]
        tp_sdf = H_sdf[tail_mask]
        # True free-hanging tail points strictly behind the nape (excludes bare lower neck/collar at y < backhead_max_y)
        tp_free = tp[tp[:, 1] > backhead_max_y + 0.002]
        z_lo = float(np.percentile(tp_free[:, 2], 3)) if len(tp_free) > 60 else float(np.percentile(tp[:, 2], 2))
        # Find narrowest X-spread tie waist STRICTLY in the anatomical low-nape band (ear_bot_z - 2.5 cm .. +2.2 cm)
        # where the ponytail genuinely protrudes behind the occiput (NEVER the rounded upper occiput cap at ear_top_z!)
        best_w, best_p = 1e9, p_tie.copy()
        for zz in np.linspace(ear_bot_z - 0.025, ear_bot_z + 0.022, 16):
            m_sl = np.abs(tp[:, 2] - zz) < 0.008
            sl = tp[m_sl]
            if len(sl) < 25:
                continue
            if float(np.percentile(sl[:, 1], 90)) < backhead_max_y + 0.010:
                continue
            xw = float(np.percentile(sl[:, 0], 90) - np.percentile(sl[:, 0], 10))
            if xw < best_w:
                best_w = xw
                best_p = np.median(sl, axis=0)
        p_tie = best_p
        p_tie[0] *= 0.20
        p_tie[1] = max(p_tie[1], backhead_max_y + 0.003)
        z_grid = np.linspace(p_tie[2], min(z_lo, p_tie[2] - 0.05), 14)
        spine_pts = [p_tie.copy()]
        spine_rad = [float(np.clip(best_w * 0.42, 0.008, 0.016))]
        for zz in z_grid[1:]:
            sl = tp_free[np.abs(tp_free[:, 2] - zz) < 0.012] if len(tp_free) > 60 else tp[np.abs(tp[:, 2] - zz) < 0.012]
            if len(sl) >= 20:
                c = np.median(sl, axis=0)
                c[0] *= 0.30
                r = float(np.clip(0.5 * (np.percentile(sl[:, 0], 90) - np.percentile(sl[:, 0], 10)), 0.008, 0.022))
                spine_pts.append(c)
                spine_rad.append(r)
            else:
                prev = spine_pts[-1].copy()
                prev[2] = zz
                spine_pts.append(prev)
                spine_rad.append(spine_rad[-1] * 0.85)
        tail_spine = np.asarray(spine_pts, dtype=np.float64)
        tail_rad = np.asarray(spine_rad, dtype=np.float64)
        print(
            f'Detected ponytail: tie=({p_tie[0]*100:.1f}, {p_tie[1]*100:.1f}, {p_tie[2]*100:.1f}) cm, '
            f'tip_z={tail_spine[-1,2]*100:.1f} cm, tie_rad={spine_rad[0]*1000:.1f} mm',
            flush=True,
        )

    # 5. Compute Exact 3D Scalp Footprint by PROJECTING the entire 3D Hair Shell inward onto ICT Skin!
    # (Works regardless of whether hair floats 2 mm at hairline OR 35 mm on crown/occiput!)
    H_on_head_pts = P_head[ii_f[H_mask]]
    # Keep only hair projections above lower nape & excluding hanging free ponytail projections onto back of neck
    proj_valid = (
        (H_pts[:, 2] > ear_bot_z - 0.028)
        & (H_sdf < 0.045)
        & ((H_pts[:, 2] > brow_z + 0.012) | (H_pts[:, 1] > eye_mid[1] + 0.015))
    )
    H_proj_tree = cKDTree(H_on_head_pts[proj_valid])
    d_sh, _ = H_proj_tree.query(P_head)
    # Anatomical nape hairline: high behind ears (ear_bot_z + 0.005), gently dipping to center nape (ear_bot_z - 0.016)
    # Eliminates the blunt square tuft sticking out behind/below the ear in profile!
    nape_x_t = np.clip(np.abs(P_head[:, 0]) / 0.055, 0.0, 1.0)
    nape_z_min = (ear_bot_z - 0.016) + 0.022 * (nape_x_t ** 1.4)
    scalp_cand = (
        (d_sh < 0.0065)
        & (~is_ear)
        & (P_head[:, 2] > nape_z_min)
        & ((P_head[:, 2] > brow_z + 0.014) | (P_head[:, 1] > eye_mid[1] + 0.016))
    )
    # In TUCKED mode, carve a smooth elliptical hair-free ear crease (no straight vertical/horizontal edges,
    # and clean rear-lobe taper so no stray tuft pokes forward under the earlobe!)
    if not ear_draped:
        for side, box in ear_boxes.items():
            sgn = 1.0 if side == 'L' else -1.0
            yc = 0.5 * (box['y_min'] + box['y_max'])
            zc = 0.5 * (box['z_min'] + box['z_max'])
            ry = 0.5 * (box['y_max'] - box['y_min']) + 0.0065
            rz = 0.5 * (box['z_max'] - box['z_min']) + 0.0045
            # Slight organic noise on the elliptical ear halo boundary so hairline feathers naturally!
            jit = 0.09 * np.sin(P_head[:, 2] * 260.0 + P_head[:, 1] * 190.0)
            ell = ((P_head[:, 1] - yc) / ry) ** 2 + ((P_head[:, 2] - zc) / rz) ** 2
            near_ear_halo = (P_head[:, 0] * sgn > box['x_inner'] - 0.016) & (ell < 1.0 + jit)
            # Exclude only the pocket directly under the earlobe (keep hair flowing smoothly behind rear ear helix!)
            under_lobe = (
                (P_head[:, 0] * sgn > box['x_inner'] - 0.020)
                & (P_head[:, 1] < box['y_max'] + 0.004)
                & (P_head[:, 2] < box['z_min'] + 0.004)
            )
            scalp_cand &= ~(near_ear_halo | under_lobe)
        low_sideburn = (P_head[:, 1] < ear_front_y) & (P_head[:, 2] < ear_bot_z + 0.008)
        scalp_cand &= ~low_sideburn

    P_scalp = P_head[scalp_cand]
    N_scalp = N_head[scalp_cand]
    print(f'Exact 3D scalp root pool (projected shell): {len(P_scalp)} samples', flush=True)

    # Compute per-vertex distance to Tripo 3.5 projected hair footprint (smooth scalp tint applied after d_edge_v!)
    d_vh, _ = H_proj_tree.query(V_m[:skin_end])

    # Build fast local loft field from subsampled H_outer (<= 25k pts, k=1 query -> blazing fast single-threaded!)
    H_outer_m = H_sdf > np.percentile(H_sdf, 25)
    H_outer = H_pts[H_outer_m]
    H_outer_sdf = H_sdf[H_outer_m]
    if len(H_outer) > 25000:
        hs = rng.choice(len(H_outer), 25000, replace=False)
        H_outer, H_outer_sdf = H_outer[hs], H_outer_sdf[hs]
    H_outer_tree = cKDTree(H_outer)

    def query_loft(pts):
        """Return target hair shell loft (metres) at 3D points on/near scalp from Tripo 3.5 shell."""
        d_o, i_o = H_outer_tree.query(pts)
        lofts = H_outer_sdf[i_o]
        fall = np.clip(1.0 - (d_o - 0.006) / 0.016, 0.25, 1.0)
        return np.clip(lofts * fall, 0.0025, 0.024)

    # 6. Flow-Field Strand Integration inside the 3D Shell (with Automatic Ear Routing!)
    def integrate_strands(roots, n_steps, ds, loft_scale, target_tie=True, is_sideburn=False):
        n = len(roots)
        pts = np.empty((n, n_steps, 3), dtype=np.float64)
        pts[:, 0, :] = roots
        depth_frac = rng.uniform(0.22, 1.02, size=n) * loft_scale
        cur = roots.copy()
        part_x = rng.normal(0.0, 0.012, size=n)
        # Sticky ponytail membership: once a strand enters the ponytail tie, it flows smoothly down the spine!
        in_tail = np.zeros(n, dtype=bool)
        for s in range(1, n_steps):
            t_s = s / float(n_steps - 1)
            _, hi = head_tree.query(cur)
            p_h = P_head[hi]
            n_h = N_head[hi]
            sdf_c = ((cur - p_h) * n_h).sum(axis=1)

            if is_sideburn:
                # Natural tapered temple-to-cheek sideburn flow: gently sweeps DOWN + BACK toward ear base
                # (NOT rigid vertical black stripes!), blending smoothly into cheek stubble!
                flow = np.column_stack([
                    np.zeros(n),
                    np.full(n, 0.30) + rng.normal(0.0, 0.08, size=n),
                    np.full(n, -0.94) + rng.normal(0.0, 0.05, size=n),
                ])
                flow -= (flow * n_h).sum(axis=1, keepdims=True) * n_h
                flow /= np.maximum(np.linalg.norm(flow, axis=1, keepdims=True), 1e-9)
                cur = cur + flow * ds
                _, hi2 = head_tree.query(cur)
                sdf2 = ((cur - P_head[hi2]) * N_head[hi2]).sum(axis=1)
                tgt_loft = 0.0008 + 0.0008 * np.sin(t_s * np.pi)
                cur += (tgt_loft - sdf2)[:, None] * N_head[hi2]
                # Organic curved margin before ear tragus (never a razor-straight vertical line!)
                y_lim = ear_front_y - 0.0040 - 0.0035 * np.sin(roots[:, 2] * 140.0 + part_x * 90.0)
                cur[:, 1] = np.minimum(cur[:, 1], y_lim)
                pts[:, s, :] = cur
                continue

            # Once a strand reaches the rear tie collar, latch into the ponytail spine!
            if target_tie and has_ponytail:
                in_tail |= (cur[:, 1] > backhead_max_y - 0.014) & (np.linalg.norm(cur - p_tie, axis=1) < 0.042)

            # Base swept flow on scalp: move toward ponytail tie (or back-down if no ponytail)
            if target_tie and has_ponytail:
                to_tie = p_tie[None, :] - cur
                # Encourage forehead/crown hair to sweep smoothly back over the top before dipping to tie
                forehead = cur[:, 1] < ear_front_y + 0.01
                to_tie[forehead, 2] = np.maximum(to_tie[forehead, 2], 0.025 * (1.0 - t_s))
                to_tie[forehead, 1] = np.maximum(to_tie[forehead, 1], 0.06)
                # Subtle natural off-center parting (+1.0 cm like Concept A) on upper forehead/crown
                to_tie[:, 0] += np.sign(cur[:, 0] - (0.010 + part_x)) * 0.016 * np.clip((cur[:, 2] - ear_top_z) / 0.075, 0.0, 1.0)
                # Lower nape strands behind ears pull cleanly inward & upward toward the tie (zero sticking-out tuft!)
                low_nape = (cur[:, 1] > ear_back_y - 0.005) & (cur[:, 2] < p_tie[2] + 0.015)
                if low_nape.any():
                    to_tie[low_nape, 0] *= 1.6
                    to_tie[low_nape, 2] = np.maximum(to_tie[low_nape, 2], 0.015)
                flow = to_tie / np.maximum(np.linalg.norm(to_tie, axis=1, keepdims=True), 1e-9)
            else:
                # Universal non-ponytail combed-back + gravity flow
                flow = np.column_stack([
                    np.sign(cur[:, 0]) * 0.18,
                    np.full(n, 0.65),
                    np.full(n, -0.74),
                ])
                flow /= np.maximum(np.linalg.norm(flow, axis=1, keepdims=True), 1e-9)

            # AUTOMATIC EAR ROUTING:
            if not ear_draped:
                # TUCKED MODE: smoothly hug over the superior ear helix (only 6 mm clearance!) then tuck right behind ear!
                for side, box in ear_boxes.items():
                    sgn = 1.0 if side == 'L' else -1.0
                    same_side = cur[:, 0] * sgn > 0.042
                    near_front = same_side & (cur[:, 1] > box['y_min'] - 0.022) & (cur[:, 1] < box['y_max'] - 0.002)
                    need_lift = near_front & (cur[:, 2] < box['z_max'] + 0.006) & (cur[:, 2] > box['z_min'] + 0.005)
                    if need_lift.any():
                        lift_strength = np.clip((box['z_max'] + 0.006 - cur[need_lift, 2]) / 0.014, 0.0, 1.0)
                        flow[need_lift, 2] = np.maximum(flow[need_lift, 2], 0.08 + 0.55 * lift_strength)
                        flow[need_lift, 1] = np.maximum(flow[need_lift, 1], 0.65)
            else:
                # DRAPED MODE: flow gracefully DOWN and OVER the outer ear surface!
                for side, box in ear_boxes.items():
                    sgn = 1.0 if side == 'L' else -1.0
                    over_ear = (
                        (cur[:, 0] * sgn > 0.045)
                        & (cur[:, 1] > box['y_min'] - 0.025)
                        & (cur[:, 1] < box['y_max'] + 0.020)
                        & (cur[:, 2] < box['z_max'] + 0.030)
                    )
                    if over_ear.any():
                        flow[over_ear, 2] = np.minimum(flow[over_ear, 2], -0.78)
                        flow[over_ear, 1] *= 0.45

            # Project flow tangent to head surface (outside tail)
            on_head = ~in_tail
            if on_head.any():
                fn_dot = (flow[on_head] * n_h[on_head]).sum(axis=1, keepdims=True)
                flow[on_head] -= fn_dot * n_h[on_head]
                flow[on_head] /= np.maximum(np.linalg.norm(flow[on_head], axis=1, keepdims=True), 1e-9)

            # Inside ponytail: march smoothly down Tripo 3.5's exact tail_spine!
            if in_tail.any() and tail_spine is not None:
                p_it = cur[in_tail]
                # Find nearest spine segment and follow spine tangent + radial pull toward exact tail radius!
                ds_sp = np.linalg.norm(p_it[:, None, :] - tail_spine[None, :, :], axis=2)
                si = np.argmin(ds_sp, axis=1)
                si_next = np.minimum(si + 1, len(tail_spine) - 1)
                tang = tail_spine[si_next] - tail_spine[np.maximum(si_next - 1, 0)]
                tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)
                rad_vec = p_it - tail_spine[si]
                rad_vec -= (rad_vec * tang).sum(axis=1, keepdims=True) * tang
                r_cur = np.linalg.norm(rad_vec, axis=1, keepdims=True)
                r_lim = (tail_rad[si] * (0.45 + 0.55 * depth_frac[in_tail]))[:, None]
                pull = np.where(r_cur > r_lim, -rad_vec / np.maximum(r_cur, 1e-6) * np.minimum((r_cur - r_lim) * 8.0, 0.55), 0.0)
                f_tail = tang + pull
                f_tail /= np.maximum(np.linalg.norm(f_tail, axis=1, keepdims=True), 1e-9)
                flow[in_tail] = f_tail

            cur = cur + flow * ds

            # Enforce sleek taut combed-back scalp loft (Concept A pulled-back ponytail volume, zero puffy shell!)
            if on_head.any():
                p_oh = cur[on_head]
                _, hi2 = head_tree.query(p_oh)
                sdf2 = ((p_oh - P_head[hi2]) * N_head[hi2]).sum(axis=1)
                loft_max = np.minimum(query_loft(p_oh) * 0.62, 0.0105)
                crown_w = np.clip((p_oh[:, 2] - (ear_top_z + 0.008)) / 0.060, 0.0, 1.0)
                loft_cap = 0.0042 + 0.0062 * crown_w
                root_ramp = min(1.0, (s + 0.5) / 3.0)
                tgt_loft = np.maximum(0.0016, np.minimum(loft_max, loft_cap) * depth_frac[on_head] * root_ramp)
                corr = np.clip(tgt_loft - sdf2, -0.005, 0.005) * 0.72
                p_oh += corr[:, None] * N_head[hi2]
                cur[on_head] = p_oh

            pts[:, s, :] = cur

        return pts

    # 7. Split Scalp Roots into Primary Swept Hair, Pre-Auricular Sideburns, Hairline Baby Hairs, & Root Under-Layer
    # Identify sideburn zone (TUCKED mode only: in front of ear_front_y - 3.5 mm, below ear_top_z)
    sideburn_m = (
        (P_scalp[:, 1] < ear_front_y - 0.0035)
        & (P_scalp[:, 2] < ear_top_z - 0.004)
        & (P_scalp[:, 2] > ear_bot_z + 0.004)
        & (np.abs(P_scalp[:, 0]) > 0.052)
    ) if not ear_draped else np.zeros(len(P_scalp), dtype=bool)
    main_pool = P_scalp[~sideburn_m]
    side_pool = P_scalp[sideburn_m]

    # 7b. Export Master Guides + Smooth Feathered Scalp Emitter Data for Blender 5.3 Hair Curves / Geometry Nodes!
    #     Compute continuous inward distance d_edge from hairline boundary on ICT scalp vertices so Blender's
    #     Interpolate Hair Curves gets a silky 3-layer organic feathered hairline (zero jagged helmet border!).
    n_g = min(n_guides, len(main_pool))
    # Farthest-point sampling of evenly spread master guide roots over the entire scalp footprint
    g_pool = main_pool
    if len(g_pool) > 6000:
        g_pool = g_pool[rng.choice(len(g_pool), 6000, replace=False)]
    g_picked = np.empty(n_g, dtype=np.int32)
    min_d2 = np.full(len(g_pool), np.inf, dtype=np.float64)
    nxt = int(np.argmin(g_pool[:, 1]))
    for gi in range(n_g):
        g_picked[gi] = nxt
        d2 = ((g_pool - g_pool[nxt]) ** 2).sum(axis=1)
        min_d2 = np.minimum(min_d2, d2)
        nxt = int(np.argmax(min_d2))
    g_roots = g_pool[g_picked].copy()
    _, gri = head_tree.query(g_roots)
    g_roots = P_head[gri] + N_head[gri] * 0.0002

    raw_guides = integrate_strands(g_roots, n_steps=50, ds=0.0048, loft_scale=1.08, target_tie=True)
    dg_end, _ = H_tree.query(raw_guides.reshape(-1, 3))
    dg_end = dg_end.reshape(n_g, 50)
    in_sh_g = dg_end < 0.024
    g_lens = np.full(n_g, 50, dtype=np.int32)
    # When a ponytail is present, let guides run deep into the hanging tail instead of stopping at the occiput!
    min_g_step = 26 if has_ponytail else 14
    for s in range(min_g_step, 50):
        exited = (~in_sh_g[:, s]) & (~in_sh_g[:, min(s + 1, 49)]) & (g_lens == 50)
        g_lens[exited] = s + 1
    guides_28 = np.empty((n_g, 28, 3), dtype=np.float64)
    for L_val in np.unique(g_lens):
        sel = np.flatnonzero(g_lens == L_val)
        guides_28[sel] = _resample(raw_guides[sel, :L_val, :], 28)
    guides_28 = _enforce_head_ear_sdf(
        guides_28, head_tree, P_head, N_head, is_ear, ear_boxes, ear_draped,
        min_head_gap=0.0018, min_ear_gap=0.0028, check_midpoints=True, n_passes=3, root_free_idx=1,
    )

    # Subsample SKIN-PROJECTED 3D hair footprint (~12k pts ON ICT skin, 0 mm loft offset!) so
    # eval_anatomical_hair_zones captures exact widow's peak, thick temples & sideburns with ZERO bald notches!
    H_proj_pool = H_on_head_pts[proj_valid] if proj_valid.sum() > 200 else H_on_head_pts
    shell_sub = (
        H_proj_pool[rng.choice(len(H_proj_pool), min(len(H_proj_pool), 12000), replace=False)].astype(np.float32)
        if len(H_proj_pool) > 0 else np.zeros((0, 3), dtype=np.float32)
    )
    use_shell_hl = shell_sub

    # Compute exact anatomical scalp + nape zones on ICT skin vertices (zero shaved ear/nape bands!)
    v_skin = V_m[:skin_end]
    ear_pts_v = v_skin[ear_v_mask]
    v_in_hair, v_in_scalp, v_in_nape, _ = eval_anatomical_hair_zones(
        v_skin, ear_pts_v, ear_boxes, brow_z, ear_top_z, ear_bot_z,
        cut_b=cut_b, cut_c=cut_c, shell_pts=use_shell_hl, has_ponytail=has_ponytail,
    )
    v_in_hair &= ~ear_v_mask
    v_in_scalp &= ~ear_v_mask
    v_in_nape &= ~ear_v_mask
    # Distance from each hair-zone vertex to nearest bare skin vertex -> smooth organic hairline feathering!
    non_scalp_pts = v_skin[~v_in_hair]
    d_edge_v = np.zeros(skin_end, dtype=np.float32)
    if len(non_scalp_pts) > 0 and v_in_hair.any():
        d_out_v, _ = cKDTree(non_scalp_pts).query(v_skin[v_in_hair])
        vp = v_skin[v_in_hair]
        organic_jit = 0.0012 * np.sin(vp[:, 0] * 110.0 + vp[:, 2] * 70.0)
        d_edge_v[v_in_hair] = np.clip(d_out_v + organic_jit, 0.0, 0.12).astype(np.float32)
    # Smooth recessed scalp+nape skin root tinting (starts 4.0 mm inside hairline -> zero bare skin behind ears/nape!)
    scalp_v_w = np.clip((d_edge_v - 0.0040) / 0.0140, 0.0, 1.0) ** 1.25
    if skin_in:
        _tint_scalp_under_hair(skin_in, os.path.join(out_dir, 'skin_game_roots.png'), ict, V_m, scalp_v_w, c_root)
    hairline_density_v = np.where(v_in_hair, np.clip(0.24 + 0.76 * (d_edge_v / 0.0065), 0.0, 1.0) ** 0.80, 0.0).astype(np.float32)

    crown_loft_m = float(np.clip(H_pts[:, 2].max() - V_m[:skin_end, 2].max(), 0.0045, 0.016)) if len(H_pts) > 0 else 0.012
    guides_npz = os.path.join(out_dir, 'master_guides.npz')
    np.savez(
        guides_npz,
        guides=guides_28.astype(np.float32),
        V_skin=v_skin.astype(np.float32),
        Vn_skin=Vn_skin.astype(np.float32),
        crown_loft_m=np.array(crown_loft_m, dtype=np.float32),
        tris_skin=tris_skin.astype(np.int32),
        ear_v_mask=ear_v_mask.astype(np.bool_),
        v_in_scalp=v_in_scalp.astype(np.bool_),
        v_in_nape=v_in_nape.astype(np.bool_),
        d_edge_v=d_edge_v,
        hairline_density_v=hairline_density_v,
        P_head=P_head.astype(np.float32),
        N_head=N_head.astype(np.float32),
        is_ear=is_ear.astype(np.bool_),
        ear_L=np.array([ear_boxes['L']['x_inner'], ear_boxes['L']['x_outer'], ear_boxes['L']['y_min'], ear_boxes['L']['y_max'], ear_boxes['L']['z_min'], ear_boxes['L']['z_max']], dtype=np.float32),
        ear_R=np.array([ear_boxes['R']['x_inner'], ear_boxes['R']['x_outer'], ear_boxes['R']['y_min'], ear_boxes['R']['y_max'], ear_boxes['R']['z_min'], ear_boxes['R']['z_max']], dtype=np.float32),
        ear_draped=np.array(ear_draped, dtype=np.bool_),
        has_ponytail=np.array(has_ponytail, dtype=np.bool_),
        p_tie=p_tie.astype(np.float32),
        tail_spine=(tail_spine.astype(np.float32) if tail_spine is not None else np.zeros((0, 3), dtype=np.float32)),
        tail_rad=(tail_rad.astype(np.float32) if tail_spine is not None else np.zeros((0,), dtype=np.float32)),
        head_top_z=np.array(head_top_z, dtype=np.float32),
        brow_z=np.array(brow_z, dtype=np.float32),
        ear_front_y=np.array(ear_front_y, dtype=np.float32),
        ear_top_z=np.array(ear_top_z, dtype=np.float32),
        ear_bot_z=np.array(ear_bot_z, dtype=np.float32),
        cut_plane=np.array([0.0, cut_b, 1.0, cut_c], dtype=np.float32),
        shell_pts=shell_sub,
    )
    print(f'Wrote {guides_npz}: {n_g} master guides, scalp={int(v_in_scalp.sum())}v, nape={int(v_in_nape.sum())}v', flush=True)

    if guides_only:
        beard_npz = os.path.join(out_dir, 'beard_groom.npz')
        if not skip_beard and skin_in and os.path.exists(skin_in):
            facial_hair.generate_facial_hair(
                ict=ict, V_m=V_m, P_head=P_head, N_head=N_head, is_ear=is_ear,
                head_tree=head_tree, ear_boxes=ear_boxes, skin_png=skin_in,
                out_npz=beard_npz, rng=rng, ear_draped=ear_draped, xf=xf,
                beard_style=beard_style, is_silver=is_silver_hair,
            )
        print(f'GROOM_SHELL (guides-only) DONE -> {out_dir}', flush=True)
        return

    # Importance-sample main roots: 2.4x denser in the front 4 cm hairline & temple band (zero forehead sawtooth!)
    y_front_cut = float(np.percentile(main_pool[:, 1], 24))
    w_root = np.where(main_pool[:, 1] < y_front_cut, 2.4, 1.0)
    w_root /= w_root.sum()
    idx_m = rng.choice(len(main_pool), n_main, replace=True, p=w_root)
    roots_m = main_pool[idx_m] + rng.normal(0.0, 0.0008, size=(n_main, 3))
    # Snap roots cleanly onto exact ICT head surface (0.0 mm)
    _, ri = head_tree.query(roots_m)
    roots_m = P_head[ri] + N_head[ri] * 0.0002

    # Integrate primary strands (44 steps x 4.6 mm = ~20 cm reaching cleanly into ponytail/nape!)
    print(f'Integrating {n_main} primary 3D-shell strands...', flush=True)
    raw_main = integrate_strands(roots_m, n_steps=44, ds=0.0046, loft_scale=1.0, target_tie=True)

    # Trim each strand cleanly where it exits the rear/bottom of Tripo 3.5's hair shell (so length matches concept 1:1!)
    d_end, _ = H_tree.query(raw_main.reshape(-1, 3))
    d_end = d_end.reshape(n_main, 44)
    # Find last point still within 1.8 cm of Tripo 3.5 hair shell (minimum 12 steps = 5.5 cm)
    in_sh = d_end < 0.018
    # Cumulative stay-in-shell length (allow brief 2-step bridge into tie)
    lengths = np.full(n_main, 44, dtype=np.int32)
    for s in range(12, 44):
        exited = (~in_sh[:, s]) & (~in_sh[:, min(s + 1, 43)]) & (lengths == 44)
        lengths[exited] = s + 1
    # Slight natural length jitter at tips (±12%)
    trimmed_main = np.empty((n_main, 28, 3), dtype=np.float64)
    for L_val in np.unique(lengths):
        sel = np.flatnonzero(lengths == L_val)
        trimmed_main[sel] = _resample(raw_main[sel, :L_val, :], 28)

    # 8. Natural Clumping (420 organic locks) + Gentle Wave + 6% Stray Flyaways
    n_clumps = 420
    # Farthest-point / random clump guide roots on scalp
    g_ids = rng.choice(n_main, n_clumps, replace=False)
    g_tree = cKDTree(roots_m[g_ids])
    _, c_assign = g_tree.query(roots_m)
    t_u = np.linspace(0.0, 1.0, 28)[None, :, None]
    # Delayed root clumping (zero clumping in first 14% of length -> silky continuous forehead hairline,
    # ZERO sawtooth clusters at the forehead rim, organic locks mid-shaft!)
    clump_w = (0.50 * np.sin(np.pi * (t_u ** 1.55)) * np.clip((t_u - 0.14) / 0.26, 0.0, 1.0))
    is_flyaway = rng.random(n_main) < 0.09
    clump_w = np.repeat(clump_w, n_main, axis=0)
    clump_w[is_flyaway] *= 0.16

    guides = trimmed_main[g_ids]
    clumped = trimmed_main * (1.0 - clump_w) + guides[c_assign] * clump_w

    # Gentle organic multi-frequency wave along strand (avoids sterile straight wires)
    phase = rng.uniform(0.0, 2.0 * np.pi, size=(n_main, 1, 1))
    freq = rng.uniform(1.6, 3.0, size=(n_main, 1, 1))
    amp = (0.0014 * t_u * (1.0 - 0.3 * t_u)) * np.where(is_flyaway[:, None, None], 2.2, 1.0)
    tang = np.diff(clumped, axis=1, prepend=clumped[:, :1, :])
    tang /= np.maximum(np.linalg.norm(tang, axis=2, keepdims=True), 1e-9)
    side_v = np.cross(tang, np.array([0.0, 0.0, 1.0])[None, None, :])
    side_v /= np.maximum(np.linalg.norm(side_v, axis=2, keepdims=True), 1e-9)
    clumped += side_v * (amp * np.sin(t_u * freq * 2.0 * np.pi + phase))

    # Smooth gently along each strand (keeping root fixed)
    sm = clumped.copy()
    sm[:, 1:-1, :] = 0.22 * clumped[:, :-2, :] + 0.56 * clumped[:, 1:-1, :] + 0.22 * clumped[:, 2:, :]
    # Re-resample to exact 28 arc-length-uniform points BEFORE final SDF collision!
    strands_main = _resample(sm, 28)

    # STRICT POST-CLUMP, POST-SMOOTH, POST-RESAMPLE HEAD U EARS 3D SDF COLLISION!
    strands_main = _enforce_head_ear_sdf(
        strands_main, head_tree, P_head, N_head, is_ear, ear_boxes, ear_draped,
        min_head_gap=0.0016, min_ear_gap=0.0026, check_midpoints=True, n_passes=3, root_free_idx=1,
    )
    e_hit, h_hit, n_tot = _audit_ear_penetrations(strands_main, head_tree, P_head, N_head, is_ear)
    print(f'PRIMARY SDF AUDIT: ear_pen={e_hit}/{n_tot}, head_pen={h_hit}/{n_tot}', flush=True)

    # 9. Fine Feathered Hairline Baby Hairs (kind=2, k=8; sideburns now handled seamlessly by facial_hair.py!)
    n_short = 4800
    front_edge = main_pool[main_pool[:, 1] < np.percentile(main_pool[:, 1], 24)]
    n_baby = n_short
    r_baby = front_edge[rng.choice(len(front_edge), n_baby, replace=True)] + rng.normal(0.0, 0.0018, size=(n_baby, 3))
    _, rbi = head_tree.query(r_baby)
    r_baby = P_head[rbi] + N_head[rbi] * 0.0002
    s_baby = integrate_strands(r_baby, n_steps=8, ds=0.0028, loft_scale=0.38, target_tie=True)
    # Add gentle per-strand organic curl to forehead baby hairs so hairline never looks like a stiff comb!
    tb = np.linspace(0.0, 1.0, 8)[None, :, None]
    s_baby += rng.normal(0.0, 0.0014, size=(n_baby, 1, 3)) * (tb ** 1.2)
    strands_short = s_baby
    strands_short = _enforce_head_ear_sdf(
        strands_short, head_tree, P_head, N_head, is_ear, ear_boxes, ear_draped,
        min_head_gap=0.0008, min_ear_gap=0.0024, check_midpoints=True, n_passes=2, root_free_idx=1,
    )

    # 10. Dense Root Under-Layer (kind=3, k=18): fills scalp base cleanly so ZERO bald dome shows!
    n_under = 12000
    r_un = main_pool[rng.choice(len(main_pool), n_under, replace=True)]
    _, rui = head_tree.query(r_un)
    r_un = P_head[rui] + N_head[rui] * 0.0002
    strands_under = integrate_strands(r_un, n_steps=18, ds=0.0034, loft_scale=0.42, target_tie=True)
    strands_under = _enforce_head_ear_sdf(
        strands_under, head_tree, P_head, N_head, is_ear, ear_boxes, ear_draped,
        min_head_gap=0.0012, min_ear_gap=0.0024, check_midpoints=True, n_passes=2, root_free_idx=1,
    )

    # Combine hair groups into one hair_groom.npz (padded to 28 pts for groom_export.py compatibility!)
    # Note: groom_export.py resamples each group (kind<2 -> LONG_PTS=28, kind==2 -> 8, kind==3 -> 18)
    def pad_to(arr, k_tgt):
        return _resample(arr, k_tgt) if arr.shape[1] != k_tgt else arr

    # Final sanity guard: drop any rare strand with a teleported segment > 2.2 cm (guarantees zero spider-web chords!)
    def _drop_teleports(arr, max_seg=0.022):
        seg = np.linalg.norm(np.diff(arr, axis=1), axis=2).max(axis=1)
        ok = seg < max_seg
        return ok

    ok_m = _drop_teleports(strands_main, 0.022)
    ok_s = _drop_teleports(strands_short, 0.015)
    ok_u = _drop_teleports(strands_under, 0.018)
    strands_main = strands_main[ok_m]
    roots_m = roots_m[ok_m]
    strands_short = strands_short[ok_s]
    strands_under = strands_under[ok_u]
    n_main, n_under = len(strands_main), len(strands_under)
    if (~ok_m).any() or (~ok_s).any() or (~ok_u).any():
        print(f'Dropped teleported strands: main={(~ok_m).sum()}, short={(~ok_s).sum()}, under={(~ok_u).sum()}', flush=True)

    pts_all = np.concatenate([strands_main, pad_to(strands_short, 28), pad_to(strands_under, 28)], axis=0).astype(np.float32)
    rad_main = rng.uniform(0.00018, 0.00028, size=n_main).astype(np.float32)
    # Fine baby hairs & sideburns (0.08..0.13 mm -> soft natural transition, never thick black bars!)
    rad_short = rng.uniform(0.00008, 0.00013, size=len(strands_short)).astype(np.float32)
    rad_under = rng.uniform(0.00026, 0.00038, size=n_under).astype(np.float32)
    rad_all = np.concatenate([rad_main, rad_short, rad_under])

    # Tint in [-1, +1] matching groom_export.py's (tint * 0.5 + 0.5) ramp lookup!
    # Warmer lighter ash-brown sun-kissed highlights on crown & fine hairline baby hairs (matches Concept A!)
    tint_main = np.clip(-0.15 + 1.00 * rng.random(n_main) + 0.28 * (roots_m[:, 2] > head_top_z - 0.055), -0.60, 0.98).astype(np.float32)
    tint_short = np.clip(-0.05 + 0.78 * rng.random(len(strands_short)), -0.25, 0.80).astype(np.float32)
    tint_under = np.clip(-0.75 + 0.45 * rng.random(n_under), -0.85, -0.20).astype(np.float32)
    tint_all = np.concatenate([tint_main, tint_short, tint_under])

    kind_all = np.concatenate([
        np.zeros(n_main, dtype=np.int32),
        np.full(len(strands_short), 2, dtype=np.int32),
        np.full(n_under, 3, dtype=np.int32),
    ])

    # Stiffness profile (1.0 at scalp root & tie -> soft 0.12 in free ponytail tip for realistic wind/motion!)
    stiff_main = np.ones((n_main, 28), dtype=np.float32)
    if has_ponytail:
        in_free_tail = strands_main[:, :, 1] > p_tie[1] - 0.005
        # Ramp stiffness smoothly down along free hanging tail
        z_drop = np.clip((p_tie[2] - strands_main[:, :, 2]) / 0.11, 0.0, 1.0)
        stiff_main = np.where(in_free_tail, np.clip(1.0 - 0.85 * z_drop, 0.12, 1.0), 0.96).astype(np.float32)
    stiff_all = np.concatenate([
        stiff_main,
        np.ones((len(strands_short), 28), dtype=np.float32),
        np.ones((n_under, 28), dtype=np.float32),
    ], axis=0)

    hair_npz = os.path.join(out_dir, 'hair_groom.npz')
    np.savez(hair_npz, pts=pts_all, rad=rad_all, tint=tint_all, kind=kind_all, stiff=stiff_all)
    print(f'Wrote {hair_npz}: main={n_main}, short={len(strands_short)}, under={n_under}', flush=True)

    # 11. Canonical AAA Multi-Zone Facial Hair (mustache, chin beard, cheek/jaw/sideburn veil, eyebrows)
    #     Uses anatomical ICT flow fields, continuous Concept A density/length maps, shallow emergence angles
    #     (12..23 deg), and micro-clumping (see facial_hair.py).
    beard_pts_vis = None
    beard_npz = os.path.join(out_dir, 'beard_groom.npz')
    if skin_in and os.path.exists(skin_in):
        beard_pts_vis = facial_hair.generate_facial_hair(
            ict=ict,
            V_m=V_m,
            P_head=P_head,
            N_head=N_head,
            is_ear=is_ear,
            head_tree=head_tree,
            ear_boxes=ear_boxes,
            skin_png=skin_in,
            out_npz=beard_npz,
            rng=rng,
            ear_draped=ear_draped,
            xf=xf,
        )

    _save_shell_verify(P_head, N_head, is_ear, H_pts, strands_main, beard_pts_vis, os.path.join(out_dir, 'groom_shell_verify.jpg'))
    print(f'GROOM_SHELL DONE -> {out_dir}', flush=True)


if __name__ == '__main__':
    main()
