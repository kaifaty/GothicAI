"""Fit ICT-FaceKit (MIT, 26,719 verts, 52 ARKit expressions) directly to Tripo 3.5 full + bald meshes.

Key design goals (1:1 likeness from Tripo 3.5, 100% Mark-free MIT):
  1. Align tripo35_bald rigidly onto tripo35_full's bare face (< 0.4 mm residual) so both live in one frame.
  2. Project MediaPipe 478 facial landmarks directly onto tripo35_full's 3D surface -> ICT's 68 iBUG landmarks.
  3. Pass 1: Similarity + 100-D ICT Light Stage PCA identity solve (all 26,719 verts deform anatomically).
  4. Pass 2: Coarse-to-fine Laplacian NRICP fitting M_Face directly onto tripo35_full bare skin and
     M_BackHead + ears + hair/beard-covered zones onto aligned tripo35_bald (< 0.3 mm median face error).
  5. Pass 3: Exact Sumner-Popovic triangle-gradient Deformation Transfer of all 52 MIT ARKit blendshapes
     onto the fitted head, plus rigid spherical eyeball centering and eyelid-over-eyeball clearance guard.

Usage:
  python ict_fit.py <full_raw.npz> <bald_raw.npz> <out_dir> [--ict-dir <FaceXModel>]
"""
import json
import os
import subprocess
import sys
import numpy as np
from PIL import Image
from scipy import sparse
from scipy.sparse.linalg import splu, spsolve
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.realpath(__file__))
HEAD_DIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, HEAD_DIR)

import ict_io
from head_paths import MPFB, executable

MPY = executable('MEDIAPIPE_PYTHON', os.path.join(MPFB, 'venv-mp/bin/python'))
FACE_POINTS = os.path.join(HEAD_DIR, 'face_points.py')


def _splat_zbuffer(u, v, z_a, rgb, idx_vals, sz, radius=1):
    """Exact Z-buffered (2*radius+1)x(2*radius+1) point splat (frontmost Z wins at EVERY pixel!)."""
    order = np.argsort(z_a)
    u_o = u[order]
    v_o = v[order]
    z_o = z_a[order].astype(np.float32)
    rgb_o = rgb[order]
    id_o = idx_vals[order] if idx_vals is not None else None

    z_buf = np.full((sz, sz), -1e30, dtype=np.float32)
    img = np.full((sz, sz, 3), 128, dtype=np.uint8)
    idx_buf = np.full((sz, sz), -1, dtype=np.int32) if idx_vals is not None else None

    # Center pixels first (exact), then neighbor offsets only where strictly closer in Z!
    offsets = [(0, 0)]
    for dv in range(-radius, radius + 1):
        for du in range(-radius, radius + 1):
            if dv != 0 or du != 0:
                offsets.append((dv, du))
    for dv, du in offsets:
        vv = np.clip(v_o + dv, 0, sz - 1)
        uu = np.clip(u_o + du, 0, sz - 1)
        # Apply back-to-front within this offset, then merge via exact Z-buffer!
        z_pass = np.full((sz, sz), -1e30, dtype=np.float32)
        z_pass[vv, uu] = z_o
        # Slightly penalize neighbor splats so exact (0,0) front hits always beat ±1 px neighbors at same depth
        z_cmp = z_pass - (0.0 if (dv == 0 and du == 0) else 1e-4)
        better = z_cmp > z_buf
        if not better.any():
            continue
        img_pass = np.empty_like(img)
        img_pass[vv, uu] = rgb_o
        img[better] = img_pass[better]
        z_buf[better] = z_cmp[better]
        if idx_buf is not None:
            id_pass = np.full((sz, sz), -1, dtype=np.int32)
            id_pass[vv, uu] = id_o
            idx_buf[better] = id_pass[better]
    return img, idx_buf


def _render_ortho_with_3d(V, N, C_lin, out_png, sz=1024):
    """Render front ortho (+Z toward camera) with exact Z-buffer and return per-pixel vertex index."""
    lo, hi = V.min(0), V.max(0)
    ctr = 0.5 * (lo + hi)
    span = float(max(hi[0] - lo[0], hi[1] - lo[1])) * 1.12
    # Keep front-facing hemisphere so back-of-head vertices can never leak through micro-gaps
    vis = np.flatnonzero(N[:, 2] > -0.15)
    Vv = V[vis]
    u = np.clip(np.round(((Vv[:, 0] - ctr[0]) / span + 0.5) * (sz - 1)).astype(int), 0, sz - 1)
    v = np.clip(np.round((0.5 - (Vv[:, 1] - ctr[1]) / span) * (sz - 1)).astype(int), 0, sz - 1)
    srgb = np.clip(np.clip(C_lin[vis], 0.0, 1.0) ** (1.0 / 2.2) * 255.0, 0, 255).astype(np.uint8)
    img, idx_buf = _splat_zbuffer(u, v, Vv[:, 2], srgb, vis.astype(np.int32), sz, radius=1)
    Image.fromarray(img).save(out_png)
    return idx_buf, ctr, span


def _detect_3d_landmarks(V, N, C_lin, work_dir, tag):
    """Render ortho front, run MediaPipe 478, and project exact 3D points on mesh surface."""
    png = os.path.join(work_dir, f'{tag}_ortho_front.png')
    pts_dir = os.path.join(work_dir, 'points')
    os.makedirs(pts_dir, exist_ok=True)
    idx_buf, ctr, span = _render_ortho_with_3d(V, N, C_lin, png, sz=1024)
    subprocess.run([MPY, FACE_POINTS, pts_dir, f'{tag}={png}'], check=True)
    mp = np.asarray(json.load(open(os.path.join(pts_dir, f'{tag}.json')))['points'], dtype=np.float64)
    sz = idx_buf.shape[0]

    def sample_3d(px, py):
        ix = int(np.clip(round(px), 0, sz - 1))
        iy = int(np.clip(round(py), 0, sz - 1))
        for r in (2, 5, 10):
            patch = idx_buf[max(0, iy - r):min(sz, iy + r + 1), max(0, ix - r):min(sz, ix + r + 1)]
            valid = patch[patch >= 0]
            if len(valid) > 0:
                p = V[valid]
                return p[np.argmax(p[:, 2])]
        return np.array([(px / (sz - 1) - 0.5) * span + ctr[0], (0.5 - py / (sz - 1)) * span + ctr[1], ctr[2]])

    lm68 = np.array([sample_3d(mp[i, 0], mp[i, 1]) for i in ict_io.MP_TO_IBUG68], dtype=np.float64)
    # Iris centers (468 = subject right in image? Wait: check x sign!)
    iris_a = sample_3d(mp[468, 0], mp[468, 1])
    iris_b = sample_3d(mp[473, 0], mp[473, 1])
    eye_l = iris_a if iris_a[0] > iris_b[0] else iris_b
    eye_r = iris_b if iris_a[0] > iris_b[0] else iris_a
    # Ensure landmark 0..16 jaw runs from subject right (-X) to subject left (+X)
    if lm68[0, 0] > lm68[16, 0]:
        raise RuntimeError(f'Unexpected jaw X polarity: lm[0]={lm68[0,0]:.3f}, lm[16]={lm68[16,0]:.3f}')
    return lm68, eye_l, eye_r, mp


def _umeyama_similarity(src, dst, weights=None, with_scale=True):
    """Weighted Procrustes similarity transform: dst ~ s * (src @ R.T) + t."""
    if weights is None:
        w = np.ones(len(src), dtype=np.float64)
    else:
        w = np.asarray(weights, dtype=np.float64)
    w = w / np.maximum(w.sum(), 1e-12)
    mu_s = (src * w[:, None]).sum(0)
    mu_d = (dst * w[:, None]).sum(0)
    xs = src - mu_s
    xd = dst - mu_d
    cov = (xd * w[:, None]).T @ xs
    U, S, Vt = np.linalg.svd(cov)
    d = np.sign(np.linalg.det(U @ Vt))
    D = np.diag([1.0, 1.0, d])
    R = U @ D @ Vt
    if with_scale:
        var_s = (w[:, None] * (xs ** 2)).sum()
        s = float(np.trace(np.diag(S) @ D) / max(var_s, 1e-12))
    else:
        s = 1.0
    t = mu_d - s * (mu_s @ R.T)
    return s, R, t


def _align_bald_to_full(Vf, Nf, lmf, Vb, Nb, lmb):
    """Rigidly + uniformly align tripo35_bald onto tripo35_full using bare-face landmarks + ICP."""
    # Core hair/beard-free landmarks: brows (17..26), nose (27..35), eyes (36..47), upper mouth (48..54)
    core = list(range(17, 48))
    s, R, t = _umeyama_similarity(lmb[core], lmf[core], with_scale=True)
    Vb_a = s * (Vb @ R.T) + t
    Nb_a = Nb @ R.T
    lmb_a = s * (lmb @ R.T) + t

    # Refine alignment with 10 iterations of rigid ICP strictly on the upper bare-face mask
    eye_mid = 0.5 * (lmf[39] + lmf[42])
    nose_tip = lmf[30]
    face_scale = float(np.linalg.norm(lmf[45] - lmf[36]))
    # Upper-face box: eyes, bridge, cheekbones, forehead below hairline (zero beard, zero hair!)
    def bare_upper(V, N):
        return (
            (np.abs(V[:, 0] - eye_mid[0]) < 0.72 * face_scale)
            & (V[:, 1] > nose_tip[1] - 0.10 * face_scale)
            & (V[:, 1] < eye_mid[1] + 0.42 * face_scale)
            & (V[:, 2] > eye_mid[2] - 0.35 * face_scale)
            & (N[:, 2] > 0.35)
        )

    mf = bare_upper(Vf, Nf)
    mb = bare_upper(Vb_a, Nb_a)
    rng = np.random.default_rng(1)
    pf_sub = Vf[mf]
    pb_sub = Vb_a[mb]
    if len(pb_sub) > 12000:
        pb_sub = pb_sub[rng.choice(len(pb_sub), 12000, replace=False)]
    tf = cKDTree(pf_sub)
    s_tot, R_tot, t_tot = s, R, t
    for _ in range(10):
        d, ii = tf.query(pb_sub)
        ok = d < np.percentile(d, 75)
        si, Ri, ti = _umeyama_similarity(pb_sub[ok], pf_sub[ii[ok]], with_scale=True)
        pb_sub = si * (pb_sub @ Ri.T) + ti
        s_tot = si * s_tot
        R_tot = Ri @ R_tot
        t_tot = si * (t_tot @ Ri.T) + ti

    Vb_out = s_tot * (Vb @ R_tot.T) + t_tot
    Nb_out = Nb @ R_tot.T
    lmb_out = s_tot * (lmb @ R_tot.T) + t_tot
    d_chk, _ = tf.query(pb_sub)
    print(f'BALD->FULL align: scale={s_tot:.4f}, upper-face median={np.median(d_chk)*10:.2f} mm, p90={np.percentile(d_chk, 90)*10:.2f} mm', flush=True)
    return Vb_out, Nb_out, lmb_out, (s_tot, R_tot, t_tot)


def _build_laplacian(n_verts, tris):
    """Uniform graph Laplacian (n_verts x n_verts) in CSR format."""
    e0 = tris[:, [0, 1]]
    e1 = tris[:, [1, 2]]
    e2 = tris[:, [2, 0]]
    edges = np.vstack([e0, e1, e2, e0[:, ::-1], e1[:, ::-1], e2[:, ::-1]])
    edges = np.unique(edges, axis=0)
    deg = np.bincount(edges[:, 0], minlength=n_verts).astype(np.float64)
    w = 1.0 / np.maximum(deg[edges[:, 0]], 1.0)
    row = np.concatenate([edges[:, 0], np.arange(n_verts)])
    col = np.concatenate([edges[:, 1], np.arange(n_verts)])
    val = np.concatenate([-w, np.ones(n_verts)])
    return sparse.csr_matrix((val, (row, col)), shape=(n_verts, n_verts))


def _deformation_transfer(V_src, V_dst, tris, expr_dict, anchor_idx):
    """Exact Sumner-Popovic (2004) triangle-gradient deformation transfer from V_src -> V_dst.

    Solves min_X ||G_dst X - S_target||^2 + eps ||X[anchors] - dst[anchors]||^2
    Factorizes G_dst^T G_dst ONCE and transfers all 52 ARKit expressions in ~2 seconds!
    """
    n_v = len(V_src)
    n_t = len(tris)

    def tri_frame(V):
        v0 = V[tris[:, 0]]
        e1 = V[tris[:, 1]] - v0
        e2 = V[tris[:, 2]] - v0
        n = np.cross(e1, e2)
        ln = np.linalg.norm(n, axis=1, keepdims=True)
        n = n / np.maximum(np.sqrt(ln), 1e-8)
        # M = [e1, e2, n] as columns: shape (T, 3, 3)
        return np.stack([e1, e2, n], axis=-1)

    M_src = tri_frame(V_src)
    M_dst = tri_frame(V_dst)

    # Filter degenerate triangles safely
    det_s = np.abs(np.linalg.det(M_src))
    det_d = np.abs(np.linalg.det(M_dst))
    good = (det_s > 1e-10) & (det_d > 1e-10)
    tris_g = tris[good]
    n_g = len(tris_g)

    M_src_inv = np.linalg.inv(M_src[good])   # (G, 3, 3)
    M_dst_inv = np.linalg.inv(M_dst[good])   # (G, 3, 3)

    # Triangle area weights on destination mesh
    area = 0.5 * np.linalg.norm(np.cross(V_dst[tris_g[:, 1]] - V_dst[tris_g[:, 0]],
                                         V_dst[tris_g[:, 2]] - V_dst[tris_g[:, 0]]), axis=1)
    sqrt_w = np.sqrt(np.maximum(area, 1e-8))

    # Build sparse gradient operator G_dst (3*G x n_v) mapping vertex coords -> [df/du, df/dv, df/dw]
    # For row r in {0,1,2} of M_dst_inv[:, :2, :]:
    #   (V[v1] - V[v0]) * inv[0, r] + (V[v2] - V[v0]) * inv[1, r]
    #   = V[v0] * (-inv[0,r] - inv[1,r]) + V[v1] * inv[0,r] + V[v2] * inv[1,r]
    inv0 = M_dst_inv[:, 0, :]  # (G, 3)
    inv1 = M_dst_inv[:, 1, :]  # (G, 3)
    c0 = (-inv0 - inv1) * sqrt_w[:, None]
    c1 = inv0 * sqrt_w[:, None]
    c2 = inv1 * sqrt_w[:, None]

    base_rows = np.arange(n_g, dtype=np.int32)[:, None] * 3 + np.arange(3, dtype=np.int32)[None, :]
    rows = np.concatenate([base_rows.ravel(), base_rows.ravel(), base_rows.ravel()])
    cols = np.concatenate([
        np.repeat(tris_g[:, 0], 3),
        np.repeat(tris_g[:, 1], 3),
        np.repeat(tris_g[:, 2], 3),
    ])
    vals = np.concatenate([c0.ravel(), c1.ravel(), c2.ravel()])
    G = sparse.csr_matrix((vals, (rows, cols)), shape=(3 * n_g, n_v))

    # Add weak positional anchors on back-head/rigid neck vertices + tiny Tikhonov regularization for isolated verts
    anchor_w = np.zeros(n_v, dtype=np.float64)
    anchor_w[anchor_idx] = 10.0
    anchor_w += 1e-6
    A = (G.T @ G + sparse.diags(anchor_w)).tocsc()
    lu = splu(A)
    GT = G.T.tocsr()

    # Precompute constant source-triangle frame on neutral
    M_src_g = M_src[good]
    out_expr = {}
    for name, d_src in expr_dict.items():
        # Express delta directly: T_delta = (M_def - M_src) @ M_src_inv  (exact linear transfer of displacement!)
        V_def = V_src + d_src
        e1_d = V_def[tris_g[:, 1]] - V_def[tris_g[:, 0]]
        e2_d = V_def[tris_g[:, 2]] - V_def[tris_g[:, 0]]
        n_d = np.cross(e1_d, e2_d)
        n_d = n_d / np.maximum(np.sqrt(np.linalg.norm(n_d, axis=1, keepdims=True)), 1e-8)
        M_def = np.stack([e1_d, e2_d, n_d], axis=-1)
        # Deformation gradient S = M_def @ M_src_inv - I  (displacement gradient!)
        S = np.einsum('gij,gjk->gik', M_def, M_src_inv) - np.eye(3)[None]
        # Target RHS for displacement d_dst: G @ d_dst = S^T (rows = coordinate gradient components)
        # Notice G maps scalar field f -> row r = df/dx_r, so for 3D vector d_dst[:, c], row r is d(d_dst_c)/dx_r = S[:, c, r]
        rhs_g = (S.transpose(0, 2, 1) * sqrt_w[:, None, None]).reshape(3 * n_g, 3)
        rhs = GT @ rhs_g
        # Softly anchor back-of-head vertices to their direct scaled source displacement (usually ~0)
        rhs[anchor_idx] += anchor_w[anchor_idx, None] * d_src[anchor_idx]
        d_dst = np.column_stack([lu.solve(rhs[:, c]) for c in range(3)])
        out_expr[name] = d_dst
    return out_expr


def _fit_sphere_lsq(pts):
    A = np.c_[2.0 * pts, np.ones(len(pts))]
    x = np.linalg.lstsq(A, (pts ** 2).sum(1), rcond=None)[0]
    ctr = x[:3]
    rad = float(np.sqrt(max(x[3] + float(ctr @ ctr), 1e-9)))
    return ctr, rad


def _enforce_eyeball_clearance(V_neutral, expr_dict, eye_mask_l, eye_mask_r, skin_idx, min_gap_cm=0.035):
    """Ensure eyelids slide cleanly over fitted eyeball spheres (never penetrate cornea in any expression).

    Uses least-squares sphere fit on the eyeball surface (NOT mean+max, which overestimates radius on
    front-dense meshes) and clamps r_min <= d0 so rest/inactive vertices NEVER get a spurious offset!
    """
    for mask_e in (eye_mask_l, eye_mask_r):
        ep = V_neutral[mask_e]
        ctr, rad = _fit_sphere_lsq(ep)
        rel0 = V_neutral[skin_idx] - ctr
        d0 = np.linalg.norm(rel0, axis=1)
        # Front hemisphere vertices near the eyeball surface (within 6 mm)
        near = (d0 < rad + 0.6) & (rel0[:, 2] > -0.2 * rad)
        if not near.any():
            continue
        near_idx = skin_idx[near]
        # Never push a vertex further out than its own rest distance d0 when d == 0!
        r_min = np.minimum(d0[near], rad + min_gap_cm)
        for name, d in expr_dict.items():
            # Skip expressions that don't touch this eye region at all
            if np.abs(d[near_idx]).max() < 1e-5:
                continue
            p = V_neutral[near_idx] + d[near_idx]
            rel = p - ctr
            dist = np.linalg.norm(rel, axis=1)
            hit = dist < r_min - 1e-5
            if hit.any():
                u = rel[hit] / np.maximum(dist[hit, None], 1e-9)
                d[near_idx[hit]] = (ctr + u * r_min[hit, None]) - V_neutral[near_idx[hit]]


def _save_fit_verify(Vf, Cf, Vb, V_ict, tris_skin, out_jpg):
    """Save 3-panel visual sanity check: Tripo full | Fitted ICT shaded | Signed error heatmap (mm)."""
    sz = 640
    # Shared bounding box around ICT head
    lo, hi = V_ict.min(0), V_ict.max(0)
    ctr = 0.5 * (lo + hi)
    span = float(max(hi[0] - lo[0], hi[1] - lo[1])) * 1.15

    def proj(V):
        u = np.clip(np.round(((V[:, 0] - ctr[0]) / span + 0.5) * (sz - 1)).astype(int), 0, sz - 1)
        v = np.clip(np.round((0.5 - (V[:, 1] - ctr[1]) / span) * (sz - 1)).astype(int), 0, sz - 1)
        return u, v

    # Panel 1: Tripo full front + profile (exact Z-buffer, zero pinhole speckles!)
    def render_cloud(V, rgb, view='front'):
        if view == 'front':
            xa, ya, za = V[:, 0] - ctr[0], V[:, 1] - ctr[1], V[:, 2]
        else:
            xa, ya, za = -(V[:, 2] - ctr[2]), V[:, 1] - ctr[1], V[:, 0]
        u = np.clip(np.round((xa / span + 0.5) * (sz - 1)).astype(int), 0, sz - 1)
        v = np.clip(np.round((0.5 - ya / span) * (sz - 1)).astype(int), 0, sz - 1)
        img, _ = _splat_zbuffer(u, v, za, rgb, None, sz, radius=1)
        return Image.fromarray(img)

    # Dense sample ICT skin triangles for crisp clay render & error map
    v0, v1, v2 = V_ict[tris_skin[:, 0]], V_ict[tris_skin[:, 1]], V_ict[tris_skin[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    fa = 0.5 * np.linalg.norm(fn, axis=1)
    fn = fn / np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)
    rng = np.random.default_rng(0)
    k = rng.choice(len(tris_skin), 250000, p=fa / fa.sum())
    r1 = rng.random((len(k), 2))
    fl = r1.sum(1) > 1.0
    r1[fl] = 1.0 - r1[fl]
    w = np.c_[1.0 - r1.sum(1), r1]
    ps = (V_ict[tris_skin[k]] * w[..., None]).sum(1)
    ns = fn[k]

    # Clay shading (key + fill light)
    L1 = np.array([0.35, 0.45, 0.82]); L1 /= np.linalg.norm(L1)
    L2 = np.array([-0.55, 0.15, 0.82]); L2 /= np.linalg.norm(L2)
    shade = np.clip(0.18 + 0.62 * np.clip(ns @ L1, 0, 1) + 0.25 * np.clip(ns @ L2, 0, 1), 0, 1)
    clay_rgb = np.clip(shade[:, None] * np.array([225, 200, 185])[None], 0, 255).astype(np.uint8)

    # Distance to nearest Tripo surface (full or bald) in mm (0=white, 2mm=green/yellow, 5mm=red)
    df = cKDTree(Vf[::6]).query(ps)[0] * 10.0
    db = cKDTree(Vb).query(ps)[0] * 10.0
    d_mm = np.minimum(df, db)
    t_err = np.clip(d_mm / 3.0, 0.0, 1.0)
    err_rgb = np.stack([
        np.full_like(t_err, 240.0),
        240.0 * (1.0 - 0.85 * t_err),
        240.0 * (1.0 - 0.95 * t_err),
    ], axis=1).astype(np.uint8)
    err_rgb = np.clip(err_rgb * (0.45 + 0.55 * shade[:, None]), 0, 255).astype(np.uint8)

    cf_srgb = np.clip(np.clip(Cf, 0, 1) ** (1.0 / 2.2) * 255.0, 0, 255).astype(np.uint8)
    sheet = Image.new('RGB', (sz * 3, sz * 2), (96, 96, 96))
    for row, vw in enumerate(('front', 'profile')):
        sheet.paste(render_cloud(Vf, cf_srgb, vw), (0, row * sz))
        sheet.paste(render_cloud(ps, clay_rgb, vw), (sz, row * sz))
        sheet.paste(render_cloud(ps, err_rgb, vw), (2 * sz, row * sz))
    sheet.save(out_jpg, quality=92)
    print(f'Saved fit verification: {out_jpg} (surface err med={np.median(d_mm):.2f} mm, p95={np.percentile(d_mm, 95):.2f} mm)', flush=True)


def _detect_concept_2d_landmarks(concept_img_path, work_dir):
    """Crop front portrait from concept sheet (if turnaround W > 1.2*H) and run MediaPipe 478."""
    im = Image.open(concept_img_path).convert('RGB')
    w, h = im.size
    if w > int(h * 1.2):
        # Turnaround sheet (front portrait on left, profile on right): crop left 58%
        im = im.crop((0, 0, int(w * 0.58), h))
    front_png = os.path.join(work_dir, 'concept_front.png')
    im.save(front_png)
    pts_dir = os.path.join(work_dir, 'points')
    os.makedirs(pts_dir, exist_ok=True)
    subprocess.run([MPY, FACE_POINTS, pts_dir, f'concept_front={front_png}'], check=True)
    pts_json = os.path.join(pts_dir, 'concept_front.json')
    mp = np.asarray(json.load(open(pts_json))['points'], dtype=np.float64)[:, :2]
    return front_png, pts_json, mp


def _align_concept_2d_to_tripo_cm(mp_c, lmf_cm, eyel_cm, eyer_cm):
    """Align Concept 2D MediaPipe 478 landmarks into fitted Tripo 3.5 cm (X right->left, Y up)."""
    # Concept image: +x right (subject left in front photo!), +y down -> flip Y to match ICT +Y up!
    c_xy = np.column_stack([mp_c[:, 0], -mp_c[:, 1]])
    c68 = c_xy[ict_io.MP_TO_IBUG68]
    # Ensure X polarity matches lmf_cm (lm[0] = subject right < lm[16] = subject left)
    if (c68[0, 0] > c68[16, 0]) != (lmf_cm[0, 0] > lmf_cm[16, 0]):
        c_xy[:, 0] = -c_xy[:, 0]
        c68 = c_xy[ict_io.MP_TO_IBUG68]

    # Fit 2D similarity strictly anchored on eye centers + eye contours + upper nose bridge so a
    # shorter Tripo nose/mouth/chin NEVER shrinks Concept A's vertical proportions relative to IPD!
    c_eyel = c_xy[468] if c_xy[468, 0] > c_xy[473, 0] else c_xy[473]
    c_eyer = c_xy[473] if c_xy[468, 0] > c_xy[473, 0] else c_xy[468]
    eye_core = list(range(36, 48)) + [27, 28, 29]
    src = np.vstack([c_eyel, c_eyer, c68[eye_core]])
    dst = np.vstack([eyel_cm[:2], eyer_cm[:2], lmf_cm[eye_core, :2]])
    w = np.ones(len(src), dtype=np.float64)
    w[:2] = 12.0   # lock IPD & eye midpoint 1:1
    w[2:14] = 2.0  # lock eye corners & lids
    w /= w.sum()
    mu_s = (src * w[:, None]).sum(0)
    mu_d = (dst * w[:, None]).sum(0)
    xs, xd = src - mu_s, dst - mu_d
    cov = (xd * w[:, None]).T @ xs
    U, S, Vt = np.linalg.svd(cov)
    d = np.sign(np.linalg.det(U @ Vt))
    D = np.diag([1.0, d])
    R2 = U @ D @ Vt
    s2 = float(np.trace(np.diag(S) @ D) / max((w[:, None] * (xs ** 2)).sum(), 1e-12))
    t2 = mu_d - s2 * (mu_s @ R2.T)

    c_all_cm = s2 * (c_xy @ R2.T) + t2
    c68_cm = c_all_cm[ict_io.MP_TO_IBUG68]
    core = list(range(27, 68))
    err_mm = np.linalg.norm(c68_cm[core] - lmf_cm[core, :2], axis=1) * 10.0
    print(f'CONCEPT->TRIPO 2D align: interior core med={np.median(err_mm):.2f} mm, max={err_mm.max():.2f} mm', flush=True)
    return c68_cm, c_all_cm


def main():
    args = sys.argv[1:]
    ict_dir = ict_io.ICT_DEFAULT_DIR
    if '--ict-dir' in args:
        i = args.index('--ict-dir')
        ict_dir = args[i + 1]
        del args[i:i + 2]
    concept_img = ''
    if '--concept' in args:
        i = args.index('--concept')
        concept_img = os.path.abspath(os.path.expanduser(args[i + 1]))
        del args[i:i + 2]
    full_npz, bald_npz, out_dir = args[:3]
    os.makedirs(out_dir, exist_ok=True)

    print('Loading ICT-FaceKit (MIT, 26,719 verts, 100 PCA identities, 52 ARKit expressions)...', flush=True)
    ict = ict_io.load_ict_mesh(ict_dir)
    V0 = ict['verts_cm'].copy()   # (26719, 3) cm
    n_v = len(V0)
    tris = ict['tris_v']
    tri_mats = ict['tri_mats']
    lm_idx = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    modes = ict_io.load_ict_identities(ict_dir, n_modes=100)  # (100, N, 3) cm
    exprs = ict_io.load_ict_expressions(ict_dir)              # dict of 52 ARKit (N, 3) cm

    print('Loading Tripo 3.5 full + bald meshes...', flush=True)
    rf = np.load(full_npz)
    rb = np.load(bald_npz)
    Vf_raw = rf['vertices'].astype(np.float64)
    Ff_raw = rf['faces'].astype(np.int32)
    Cf_raw = rf['color'].astype(np.float32)
    Vb_raw = rb['vertices'].astype(np.float64)
    Fb_raw = rb['faces'].astype(np.int32)
    Cb_raw = rb['color'].astype(np.float32)

    Nf_raw = ict_io.compute_vertex_normals(Vf_raw, Ff_raw)
    Nb_raw = ict_io.compute_vertex_normals(Vb_raw, Fb_raw)

    # 1. Detect exact 3D landmarks directly on Tripo 3.5 full and bald surfaces
    lmf_raw, eyel_f, eyer_f, _ = _detect_3d_landmarks(Vf_raw, Nf_raw, Cf_raw, out_dir, 'tripo_full')
    lmb_raw, eyel_b, eyer_b, _ = _detect_3d_landmarks(Vb_raw, Nb_raw, Cb_raw, out_dir, 'tripo_bald')

    # 2. Scale Tripo full into real human centimetres (matching ICT's IPD = 6.39 cm)
    ict_eyel = V0[ict_io.PARTS['eye_l'][0]:ict_io.PARTS['eye_l'][1]].mean(0)
    ict_eyer = V0[ict_io.PARTS['eye_r'][0]:ict_io.PARTS['eye_r'][1]].mean(0)
    ict_ipd = float(np.linalg.norm(ict_eyel - ict_eyer))
    tripo_ipd = float(np.linalg.norm(eyel_f - eyer_f))
    scale_to_cm = ict_ipd / max(tripo_ipd, 1e-6)

    # Center Tripo full on ICT's neutral eye midpoint
    tripo_eye_mid = 0.5 * (eyel_f + eyer_f)
    ict_eye_mid = 0.5 * (ict_eyel + ict_eyer)

    Vf = (Vf_raw - tripo_eye_mid) * scale_to_cm + ict_eye_mid
    lmf = (lmf_raw - tripo_eye_mid) * scale_to_cm + ict_eye_mid
    eyel_cm = (eyel_f - tripo_eye_mid) * scale_to_cm + ict_eye_mid
    eyer_cm = (eyer_f - tripo_eye_mid) * scale_to_cm + ict_eye_mid

    Vb_0 = (Vb_raw - tripo_eye_mid) * scale_to_cm + ict_eye_mid
    lmb_0 = (lmb_raw - tripo_eye_mid) * scale_to_cm + ict_eye_mid

    # 3. Rigidly align Tripo bald -> Tripo full on bare upper face (< 0.4 mm!)
    Vb, Nb, lmb, bald_xform = _align_bald_to_full(Vf, Nf_raw, lmf, Vb_0, Nb_raw, lmb_0)

    # Subsample 2.5M Tripo clouds cleanly (~400k pts = ~0.3 mm spacing) for fast, deadlock-free KD-trees!
    Vb_k = Vb[::6]
    Nb_k = Nb[::6]
    Vf_k = Vf[::6]
    Nf_k = Nf_raw[::6]
    tree_b = cKDTree(Vb_k)
    d_fb, nn_fb = tree_b.query(Vf_k)
    # Signed protrusion of full outside bald (> 0.18 cm = 1.8 mm means hair or thick beard!)
    signed_fb = ((Vf_k - Vb_k[nn_fb]) * Nb_k[nn_fb]).sum(1)
    # Bare face on full: forward-facing, tight to bald (<= 1.4 mm protrusion so temple hair edge NEVER pulls skin!)
    # Exception: central bare nose (bridge + tip + alae) allows up to 4.5 mm protrusion so Tripo FULL's exact
    # aquiline nose length/hump is NEVER discarded as "hair" if Tripo BALD sculpted a slightly shorter nose!
    in_nose_f = (
        (np.abs(Vf_k[:, 0] - ict_eye_mid[0]) < 2.8)
        & (Vf_k[:, 1] > lmf[33, 1] - 0.15) & (Vf_k[:, 1] < ict_eye_mid[1] + 0.8)
        & (Vf_k[:, 2] > ict_eye_mid[2] - 1.5)
    )
    bare_f_mask = (
        ((signed_fb < 0.14) | (in_nose_f & (signed_fb < 0.45)))
        & (Vf_k[:, 2] > ict_eye_mid[2] - 7.5)
        & (Vf_k[:, 1] > lmf[8, 1] - 4.0)
    )
    Vf_bare = Vf_k[bare_f_mask]
    Nf_bare = Nf_k[bare_f_mask]
    Vb = Vb_k
    Nb = Nb_k
    tree_f_bare = cKDTree(Vf_bare)
    print(f'Tripo full bare-skin pts: {len(Vf_bare)} / {len(Vf_k)} ({100*bare_f_mask.mean():.1f}%)', flush=True)

    # Save exact Tripo -> ICT cm transform metadata so ict_bake.py loads original model.glb in the EXACT same frame!
    meta_xform = {
        'tripo_full_scale_to_cm': scale_to_cm,
        'tripo_full_eye_mid': tripo_eye_mid.tolist(),
        'ict_eye_mid': ict_eye_mid.tolist(),
        'bald_to_full_s': float(bald_xform[0]),
        'bald_to_full_R': bald_xform[1].tolist(),
        'bald_to_full_t': bald_xform[2].tolist(),
        'eye_l_cm': eyel_cm.tolist(),
        'eye_r_cm': eyer_cm.tolist(),
    }

    # 4. Pass 1: Similarity + 100-D ICT PCA Identity Fit (anatomical statistical fit!)
    # Use true 3D interior anatomical landmarks (chin=8, brows=17..26, nose=27..35, eyes=36..47, lips=48..67);
    # when --concept is provided, lock 2D frontal proportions (hooded lids, low straight brows, narrow nose,
    # lip contour, plus zygomatic & gonion jaw width) directly to the original Concept portrait while keeping
    # Tripo 3.5's full 3D depth Z!
    lm_sel_base = [8] + list(range(17, 68))
    lm_w_base = [2.0] + [3.5] * 10 + [4.5] * 9 + [6.5] * 12 + [4.5] * 20
    lm_target_base = lmf[lm_sel_base].copy()
    lm_target_base[0] = 0.50 * lmb[8] + 0.50 * lmf[8]
    # Fix silhouette-grazing Z on chin landmark #8: on an ortho front Z-buffer, MediaPipe #152 hits the
    # deep under-chin/neck junction (~3.5 cm behind lower lip) instead of ICT's front-bottom menton vertex
    # (~1.1 cm behind lower lip). Anchor chin Z to the actual front-bottom chin pad on Tripo bald!
    chin_y0 = float(lm_target_base[0, 1])
    chin_band = Vb[(np.abs(Vb[:, 0] - lm_target_base[0, 0]) < 1.2) & (Vb[:, 1] >= chin_y0 - 0.2) & (Vb[:, 1] <= chin_y0 + 1.4)]
    if len(chin_band) >= 10:
        z_chin_front = float(np.percentile(chin_band[:, 2], 85))
        print(f'Chin lm[8] Z fix: silhouette {lm_target_base[0, 2]:.2f} -> front-bottom {z_chin_front:.2f} cm', flush=True)
        lm_target_base[0, 2] = z_chin_front

    if concept_img and not os.path.exists(concept_img):
        raise FileNotFoundError(f'Concept image not found: {concept_img}')
    if concept_img:
        c_front_png, c_pts_json, mp_c = _detect_concept_2d_landmarks(concept_img, out_dir)
        c68_cm, c478_cm = _align_concept_2d_to_tripo_cm(mp_c, lmf, eyel_cm, eyer_cm)
        meta_xform['concept_front_png'] = c_front_png
        meta_xform['concept_pts_json'] = c_pts_json
        meta_xform['concept_68_cm'] = c68_cm.tolist()

        # Blend interior facial features (brows, nose, eyes, lips) lightly toward Concept A 2D X/Y while
        # preserving Tripo 3.5's true 3D geometry & chin/jaw surface (ZERO artificial skull warp!).
        lm_target_base[1:, :2] = 0.72 * c68_cm[lm_sel_base[1:]] + 0.28 * lm_target_base[1:, :2]
        lm_target_base[0, :2] = 0.50 * c68_cm[8] + 0.50 * lm_target_base[0, :2]

        # Coarse jaw-width anchors for Pass 0 / Pass 1 PCA initialization ONLY (decayed to 0 in fine NRICP
        # stages so Tripo's true 3D chin & jaw surface is never distorted by 2D silhouette rays!).
        jaw_sel = [3, 5, 7, 9, 11, 13]
        jaw_tgt = lmb[jaw_sel].copy()
        jaw_tgt[:, :2] = 0.50 * c68_cm[jaw_sel] + 0.50 * jaw_tgt[:, :2]
        lm_sel = np.array(lm_sel_base + jaw_sel, dtype=np.int32)
        lm_w = np.array(lm_w_base + [1.2] * len(jaw_sel), dtype=np.float64)
        lm_target = np.vstack([lm_target_base, jaw_tgt])
    else:
        lm_sel = np.array(lm_sel_base, dtype=np.int32)
        lm_w = np.array(lm_w_base, dtype=np.float64)
        lm_target = lm_target_base

    lm_idx_all = lm_idx
    lm_idx = lm_idx_all[lm_sel]

    # Start with Procrustes similarity on the 52 interior 3D landmarks
    s_ict, R_ict, t_ict = _umeyama_similarity(V0[lm_idx], lm_target, weights=lm_w, with_scale=True)
    # Apply similarity to ICT neutral and PCA basis so we work directly in target cm space!
    V_cur = s_ict * (V0 @ R_ict.T) + t_ict
    modes_t = s_ict * np.einsum('mnj,kj->mnk', modes, R_ict)
    lm_err_0 = np.linalg.norm(V_cur[lm_idx] - lm_target, axis=1) * 10.0
    print(f'Pass 0 (Procrustes 52 interior lms): med={np.median(lm_err_0):.2f} mm, max={lm_err_0.max():.2f} mm', flush=True)

    # Outer skin mask (M_Face + M_BackHead outer shell ONLY = verts 0..11247; sockets are 11248..14061)
    skin_end = ict_io.PARTS['backhead'][1]
    skin_idx = np.arange(skin_end, dtype=np.int32)
    face_end = ict_io.PARTS['face'][1]
    tris_skin = tris[((tri_mats == 'M_Face') | (tri_mats == 'M_BackHead')) & (tris < skin_end).all(1)]

    # Identify ICT ear region (sides of M_Face where |x| > 6.5 cm and z < 4 cm) so ears target clean Tripo bald!
    ict_ear = (np.abs(V0[:skin_end, 0]) > 6.6) & (V0[:skin_end, 2] < 4.5) & (V0[:skin_end, 1] > -4.5) & (V0[:skin_end, 1] < 6.0)
    # Identify ICT forehead/cranium/backhead/jaw-under-beard vs open bare face
    ict_back = np.arange(skin_end) >= face_end
    # Eye opening exclusion (vertices right on the inner eyelid crease/socket edge)
    eye_l_c = V_cur[ict_io.PARTS['eye_l'][0]:ict_io.PARTS['eye_l'][1]].mean(0)
    eye_r_c = V_cur[ict_io.PARTS['eye_r'][0]:ict_io.PARTS['eye_r'][1]].mean(0)

    # Subsample 2500 outer skin vertices for fast 100-D PCA ridge regression (4 alternating iterations)
    rng = np.random.default_rng(7)
    surf_sample = rng.choice(skin_idx[V_cur[skin_idx, 1] > lmf[8, 1] - 3.5], 2800, replace=False)
    # Exclude eye-opening vicinity from blind nearest-point pull during PCA
    near_eye_s = (
        (np.linalg.norm(V_cur[surf_sample] - eye_l_c, axis=1) < 1.9)
        | (np.linalg.norm(V_cur[surf_sample] - eye_r_c, axis=1) < 1.9)
    )
    surf_sample = surf_sample[~near_eye_s]

    w_id = np.zeros(len(modes_t), dtype=np.float64)
    V_pca_base = V_cur.copy()
    for it in range(5):
        V_cur = V_pca_base + np.tensordot(w_id, modes_t, axes=(0, 0))
        Vn = ict_io.compute_vertex_normals(V_cur, tris_skin)
        # Query targets: bare face -> tripo full bare; cranium/ears/beard -> tripo bald
        p_s = V_cur[surf_sample]
        n_s = Vn[surf_sample]
        df_s, if_s = tree_f_bare.query(p_s)
        db_s, ib_s = tree_b.query(p_s)
        # Prefer full bare skin on front face when close and normal agrees; else aligned bald
        use_full = (surf_sample < face_end) & (~ict_ear[surf_sample]) & (df_s < 0.8) & ((n_s * Nf_bare[if_s]).sum(1) > 0.4)
        tgt_s = np.where(use_full[:, None], Vf_bare[if_s], Vb[ib_s])
        dist_s = np.where(use_full, df_s, db_s)
        n_ok = np.where(use_full, (n_s * Nf_bare[if_s]).sum(1), (n_s * Nb[ib_s]).sum(1)) > 0.35
        ok_s = n_ok & (dist_s < 1.8)

        # Solve linear ridge system for w_id: min ||B_lm w - r_lm||^2 + ||B_s w - r_s||^2 + lam ||w||^2
        B_lm = modes_t[:, lm_idx, :].reshape(len(modes_t), -1).T   # (52*3, M)
        r_lm = (lm_target - V_pca_base[lm_idx]).reshape(-1)
        w_lm3 = np.repeat(np.sqrt(lm_w * 4.0), 3)

        sel_s = surf_sample[ok_s]
        B_s = modes_t[:, sel_s, :].reshape(len(modes_t), -1).T
        r_s = (tgt_s[ok_s] - V_pca_base[sel_s]).reshape(-1)
        w_s3 = np.full(len(r_s), np.sqrt(0.25))

        A_m = (B_lm * w_lm3[:, None]).T @ (B_lm * w_lm3[:, None]) + (B_s * w_s3[:, None]).T @ (B_s * w_s3[:, None])
        rhs_m = (B_lm * w_lm3[:, None]).T @ (r_lm * w_lm3) + (B_s * w_s3[:, None]).T @ (r_s * w_s3)
        lam = 60.0 if it < 2 else 25.0
        w_id = np.linalg.solve(A_m + lam * np.eye(len(modes_t)), rhs_m)
        w_id = np.clip(w_id, -3.0, 3.0)

    V_pca = V_pca_base + np.tensordot(w_id, modes_t, axes=(0, 0))
    lm_err_pca = np.linalg.norm(V_pca[lm_idx] - lm_target, axis=1) * 10.0
    print(f'Pass 1 (100-D ICT PCA): lm err med={np.median(lm_err_pca):.2f} mm, max={lm_err_pca.max():.2f} mm, ||w||={np.linalg.norm(w_id):.2f}', flush=True)

    # 5. Pass 2: Coarse-to-Fine Laplacian NRICP on outer skin (M_Face -> Tripo full, M_BackHead+ears -> Tripo bald)
    V_skin = V_pca[:skin_end].copy()
    L = _build_laplacian(skin_end, tris_skin)
    LTL = (L.T @ L).tocsc()

    # Smooth rest-Laplacian preservation (preserves ICT's clean ear/lip/lid differential geometry!)
    L_rest = L @ V_skin

    # Tight eyelid-margin mask strictly around the eye aperture slit (0.52 cm keeps ALL upper/lower lash-line
    # margin vertices like 1575 protected from noisy Tripo lashes WITHOUT freezing the brow ridge or under-eye bags!)
    eye_l_c = V_pca[ict_io.PARTS['eye_l'][0]:ict_io.PARTS['eye_l'][1]].mean(0)
    eye_r_c = V_pca[ict_io.PARTS['eye_r'][0]:ict_io.PARTS['eye_r'][1]].mean(0)
    slit_l = V_pca[lm_idx_all[42:48]].mean(0)
    slit_r = V_pca[lm_idx_all[36:42]].mean(0)
    in_eye_open = (
        ((np.abs(V_skin[:, 0] - slit_l[0]) < 1.35) & (np.abs(V_skin[:, 1] - slit_l[1]) < 0.52) & (V_skin[:, 2] > eye_l_c[2] + 0.15))
        | ((np.abs(V_skin[:, 0] - slit_r[0]) < 1.35) & (np.abs(V_skin[:, 1] - slit_r[1]) < 0.52) & (V_skin[:, 2] > eye_r_c[2] + 0.15))
    )
    # Lip seam guard: protect ONLY the tight 4.4 mm inner mouth slit so NRICP still fits the character's
    # exact Concept upper/lower lip thickness & vermilion ridge instead of keeping generic puffy ICT lips!
    lip_c = 0.5 * (lmf[51] + lmf[57])
    in_lip_slit = (np.abs(V_skin[:, 0] - lip_c[0]) < 2.6) & (np.abs(V_skin[:, 1] - lip_c[1]) < 0.22) & (V_skin[:, 2] > lip_c[2] - 1.5)
    # Inner nostril cavity guard: Tripo 3.5 is watertight (no deep nostril cavities), so ICT's internal
    # nasal-cavity lining vertices MUST NOT be pulled outward onto the outer nose wings (prevents self-intersection!).
    Vn0_skin = ict_io.compute_vertex_normals(V0[:skin_end], tris_skin)
    in_nostril_cavity = (
        (np.abs(V0[:skin_end, 0]) < 1.32)
        & (V0[:skin_end, 1] > -0.95) & (V0[:skin_end, 1] < 0.85)
        & (V0[:skin_end, 2] > 9.35) & (V0[:skin_end, 2] < 11.85)
        & ((Vn0_skin[:, 2] < 0.12) | ((Vn0_skin[:, 1] > 0.05) & (V0[:skin_end, 2] < 11.35)) | (V0[:skin_end, 2] < 10.65))
    )

    # Collar / below-neck anchor: keep lower shoulder flare smooth
    y_collar = float(lmf[8, 1] - 4.5)
    below_collar = V_skin[:, 1] < y_collar

    # Dense vertex-level hair/beard classification relative to bald
    # On face bare skin (nose, cheeks, forehead, brows, chin front if shaved, upper/lower lip outer): use Tripo full!
    # On scalp/backhead/ears/heavy beard: use aligned Tripo bald!
    # Coarse-to-fine 6-stage NRICP: stages 1-4 lock global/regional anatomy with L_rest = L @ V_pca;
    # stages 5-6 progressively relax L_rest toward current geometry and drop alpha to 0.38 so Tripo 3.5's
    # true sculpted nose bridge/hump, narrow alar wings, brow ridge, cheekbones, nasolabial folds & chin cleft
    # transfer crisply onto ICT's ~9,000-vertex face mesh instead of melting back into generic ICT PCA!
    sched = [
        (32.0, 2.8, 2.6,  0.00, 1.0),
        (14.0, 2.0, 1.2,  0.10, 1.0),
        (6.0,  1.4, 0.4,  0.25, 1.15),
        (2.8,  1.0, 0.0,  0.48, 1.35),
        (1.1,  0.85, 0.0, 0.72, 1.60),
        (0.35, 0.65, 0.0, 0.86, 2.00),
    ]
    for stage_i, (alpha, d_max, lm_mult, relax_rest, face_boost) in enumerate(sched):
        L_stage_rest = (1.0 - relax_rest) * L_rest + relax_rest * (L @ V_skin) if relax_rest > 0.0 else L_rest
        for _ in range(3):
            Vn = ict_io.compute_vertex_normals(V_skin, tris_skin)
            df, idf = tree_f_bare.query(V_skin)
            db, idb = tree_b.query(V_skin)
            nf_agree = (Vn * Nf_bare[idf]).sum(1)
            nb_agree = (Vn * Nb[idb]).sum(1)

            # Face bare skin -> Tripo full; ears, backhead, scalp, outer temples, mustache/beard -> Tripo bald.
            # Keep bare cheeks & nasolabial folds outside the central mustache/chin-beard locked strictly onto
            # Tripo FULL (which carries Concept's crisp sculpted nasolabial folds & cheek overhang!), while
            # smoothly fading into bald wherever Tripo FULL protrudes with mustache/beard hair!
            lip_hw_cm = float(0.5 * abs(lmf[54, 0] - lmf[48, 0]))
            # Only treat the upper-lip mustache band as beard-protruding when full protrudes outside bald;
            # bare chin/jaw (signed_fb < 0.14 cm) stays cleanly eligible for Vf_bare!
            in_beard = (
                (V_skin[:, 1] < lmf[33, 1] + 0.15)
                & (V_skin[:, 1] > lmf[57, 1] - 0.6)
                & (V_skin[:, 2] > ict_eye_mid[2] - 4.5)
                & (np.abs(V_skin[:, 0] - lip_c[0]) < lip_hw_cm + 1.0)
            )
            in_nose_v = (
                (np.abs(V_skin[:, 0] - ict_eye_mid[0]) < 2.6)
                & (V_skin[:, 1] > lmf[33, 1] - 0.05) & (V_skin[:, 1] < ict_eye_mid[1] + 0.6)
                & (V_skin[:, 2] > ict_eye_mid[2] - 1.2)
            )
            temple_fade = np.clip((6.2 - np.abs(V_skin[:, 0])) / 1.4, 0.0, 1.0)
            # Soft blend weight t_full in [0, 1] avoids any hard 1-mm step at the hairline or mustache border!
            full_valid = (~ict_back) & (~ict_ear) & (df < d_max) & (nf_agree > 0.35)
            t_full = np.where(full_valid, np.clip((0.20 - (df - db)) / 0.18, 0.0, 1.0) * temple_fade, 0.0)
            t_full = np.where(in_nose_v & full_valid, 1.0, t_full)
            t_full = np.where(in_beard, np.clip((0.06 - (df - db)) / 0.12, 0.0, 1.0) * full_valid * temple_fade, t_full)

            tgt = t_full[:, None] * Vf_bare[idf] + (1.0 - t_full[:, None]) * Vb[idb]
            dist = t_full * df + (1.0 - t_full) * db
            nag = t_full * nf_agree + (1.0 - t_full) * nb_agree

            w_face_mul = np.where((~ict_back) & (~ict_ear), face_boost, 1.0)
            w_data = np.where((dist < d_max) & (nag > 0.30) & (~below_collar), w_face_mul, 0.0)
            # Stronger ear detail lock in final stages so ICT's 500-quad ear captures Tripo 3.5's exact helix/lobe!
            w_data = np.where(ict_ear & (db < d_max) & (nb_agree > 0.15), 1.8, w_data)
            w_data = np.where(in_eye_open | in_lip_slit, 0.14, w_data)
            w_data = np.where(in_nostril_cavity, 0.0, w_data)
            # Weakly anchor below-collar shoulders to PCA rest so neck stays cleanly shaped
            w_rest = np.where(below_collar, 0.6, 0.0)

            w_lm_v = np.zeros(skin_end, dtype=np.float64)
            tgt_lm = np.zeros_like(V_skin)
            # Decay jaw/chin silhouette anchors cleanly to 0 by stage 3 so Tripo's true 3D chin & jawline
            # surface drives the final fit directly (< 1 mm error, zero silhouette-Z chin recession!).
            stage_lm_w = lm_w.copy()
            stage_lm_w[0] *= [0.8, 0.4, 0.15, 0.0, 0.0, 0.0][min(stage_i, 5)]
            if len(stage_lm_w) > len(lm_w_base):
                jaw_decay = [0.8, 0.35, 0.1, 0.0, 0.0, 0.0][min(stage_i, 5)]
                stage_lm_w[len(lm_w_base):] *= jaw_decay
            w_lm_v[lm_idx] = stage_lm_w * lm_mult
            # Keep ONLY interior anatomical landmarks (eyes 36..47, nose 27..35, lips 48..67) lightly anchored
            # in stages 4-6; jaw & chin follow Tripo 3.5's exact 3D surface!
            if lm_mult == 0.0:
                is_eye_lm = (lm_sel >= 36) & (lm_sel <= 47)
                is_nose_lm = (lm_sel >= 27) & (lm_sel <= 35)
                is_lip_lm = (lm_sel >= 48) & (lm_sel <= 67)
                w_lm_v[lm_idx[is_eye_lm]] = stage_lm_w[is_eye_lm] * 0.22
                w_lm_v[lm_idx[is_nose_lm]] = stage_lm_w[is_nose_lm] * 0.25
                w_lm_v[lm_idx[is_lip_lm]] = stage_lm_w[is_lip_lm] * 0.30
            tgt_lm[lm_idx] = lm_target

            # Solve (alpha * L^T L + diag(w_data + w_lm_v + w_rest)) V = alpha * L^T L_stage_rest + w_data*tgt + w_lm*tgt_lm + w_rest*V_pca
            A_sp = alpha * LTL + sparse.diags(w_data + w_lm_v + w_rest)
            rhs_sp = alpha * (L.T @ L_stage_rest) + w_data[:, None] * tgt + w_lm_v[:, None] * tgt_lm + w_rest[:, None] * V_pca[:skin_end]
            V_skin = np.column_stack([spsolve(A_sp, rhs_sp[:, c]) for c in range(3)])

        lm_e = np.linalg.norm(V_skin[lm_idx] - lm_target, axis=1) * 10.0
        face_d = np.minimum(tree_f_bare.query(V_skin[:face_end])[0],
                            tree_b.query(V_skin[:face_end])[0]) * 10.0
        print(f'Pass 2 stage {stage_i+1} (alpha={alpha:4.2f}): face med={np.median(face_d):.2f} mm, p95={np.percentile(face_d,95):.2f} mm, lm med={np.median(lm_e):.2f} mm', flush=True)

    # Smooth ONLY the tight lash-line rim centered on the ACTUAL fitted eye slits (V_skin, 0.62 cm vertically),
    # pinning ONLY the 4 canthal corners (36, 39, 42, 45) so ALL upper/lower margin vertices stay 100% silky-smooth!
    slit_l_fit = V_skin[lm_idx_all[42:48]].mean(0)
    slit_r_fit = V_skin[lm_idx_all[36:42]].mean(0)
    eye_rim_l = (np.abs(V_skin[:, 0] - slit_l_fit[0]) < 1.45) & (np.abs(V_skin[:, 1] - slit_l_fit[1]) < 0.62) & (V_skin[:, 2] > eye_l_c[2] + 0.15)
    eye_rim_r = (np.abs(V_skin[:, 0] - slit_r_fit[0]) < 1.45) & (np.abs(V_skin[:, 1] - slit_r_fit[1]) < 0.62) & (V_skin[:, 2] > eye_r_c[2] + 0.15)
    eye_rim = eye_rim_l | eye_rim_r
    eye_rim[lm_idx_all[[36, 39, 42, 45]]] = False
    disp_lid = (V_skin - V_pca[:skin_end]).copy()
    for _ in range(3):
        avg_d = disp_lid - (L @ disp_lid)
        disp_lid[eye_rim] = 0.55 * disp_lid[eye_rim] + 0.45 * avg_d[eye_rim]
    V_skin[eye_rim] = V_pca[:skin_end][eye_rim] + disp_lid[eye_rim]

    # Differential Laplacian spike guard: relax ONLY true isolated single-vertex spikes > 1.6 mm
    # (preserving real sharp aquiline nose wings, nasolabial creases, and deep chin clefts!)
    disp_all = (V_skin - V_pca[:skin_end]).copy()
    for _ in range(4):
        lap_d = L @ disp_all
        mag = np.linalg.norm(lap_d, axis=1)
        spike = (mag > 0.16) & (~ict_ear) & (~below_collar)
        if not spike.any():
            break
        avg_d = disp_all - lap_d
        disp_all[spike] = 0.25 * disp_all[spike] + 0.75 * avg_d[spike]
    V_skin = V_pca[:skin_end] + disp_all

    # Anatomical cranial vault & temporal fullness guard:
    # Some Tripo BALD reconstructions pinch the bare parietal/temple skull vault narrower than natural male
    # anatomy (< 15.3 cm parietal width -> narrow cone-head above the cheekbones in front view!). Smoothly
    # restore upper cranial vault width to >= 15.45 cm (max +4.5% lateral, fading smoothly to 0 below eyes!).
    eye_y_v = float(V_skin[lm_idx_all[36:48], 1].mean())
    par_mask = (V_skin[:, 1] > eye_y_v + 2.5) & (V_skin[:, 1] < eye_y_v + 7.5)
    if par_mask.any():
        par_w_cm = float(V_skin[par_mask, 0].max() - V_skin[par_mask, 0].min())
        if par_w_cm < 14.20:
            cx_v = float(np.median(V_skin[:, 0]))
            scale_x = min(14.50 / max(par_w_cm, 12.0), 1.045)
            w_up = np.clip((V_skin[:, 1] - (eye_y_v + 0.5)) / 3.5, 0.0, 1.0)
            # Keep ears untouched laterally while smoothly broadening upper temples & parietal vault
            w_vault = w_up * (~ict_ear).astype(np.float64)
            V_skin[:, 0] = cx_v + (V_skin[:, 0] - cx_v) * (1.0 + (scale_x - 1.0) * w_vault)
            print(f'Cranial vault width guard: parietal {par_w_cm:.2f} -> {par_w_cm*scale_x:.2f} cm (x{scale_x:.3f})', flush=True)

    # Concept-driven lower-face micro-sculpt (cheekbones, jaw angles & chin height):
    # Tripo 3.5 occasionally sculpts the lower cheekbones/jaw 2-4% slimmer and the chin 2-4 mm higher
    # than the 2D Concept portrait. Measure exact ratios on the fitted ICT skin vs Concept A 68-pt landmarks
    # and apply a smooth, bounded (<= 5%) anatomical adjustment strictly BELOW eye level (0.0 mm change to
    # eyes, brows, forehead, ears, or scalp!), keeping Cycles bake & hair/mustache grooms 100% locked.
    if concept_img:
        eye_y_fit = float(0.5 * (V_skin[lm_idx_all[42:48], 1].mean() + V_skin[lm_idx_all[36:42], 1].mean()))
        # Measure fitted vs Concept widths at cheekbones (2..14), mid-cheek (4..12), jaw angle (5..11), and chin height (8)
        c_zyg = float(abs(c68_cm[14, 0] - c68_cm[2, 0]))
        f_zyg = float(abs(V_skin[lm_idx_all[14], 0] - V_skin[lm_idx_all[2], 0]))
        c_jaw = float(abs(c68_cm[11, 0] - c68_cm[5, 0]))
        f_jaw = float(abs(V_skin[lm_idx_all[11], 0] - V_skin[lm_idx_all[5], 0]))
        c_chin_h = max(eye_y_fit - float(c68_cm[8, 1]), 6.0)
        f_chin_h = max(eye_y_fit - float(V_skin[lm_idx_all[8], 1]), 6.0)
        # Include subtle 2.5% lower-face projection compensation (chin sits behind corneas in 3D game camera)
        r_zyg = float(np.clip(c_zyg / max(f_zyg, 6.0) * 1.015, 0.96, 1.055))
        r_jaw = float(np.clip(c_jaw / max(f_jaw, 5.0) * 1.020, 0.96, 1.065))
        r_chin = float(np.clip(c_chin_h / max(f_chin_h, 6.0) * 1.032, 0.96, 1.060))
        y_s = V_skin[:, 1].copy()
        x_s = V_skin[:, 0].copy()
        z_s = V_skin[:, 2].copy()
        # Smooth lateral cheekbone & jaw fullness strictly below eye level and in front of ears
        front_face = np.clip((z_s - (ict_eye_mid[2] - 8.5)) / 3.5, 0.0, 1.0) * (~ict_ear).astype(np.float64)
        w_below_eye = np.clip((eye_y_fit - 1.2 - y_s) / 2.4, 0.0, 1.0)
        w_low_jaw = np.clip((eye_y_fit - 4.8 - y_s) / 3.6, 0.0, 1.0)
        w_lat = np.clip((np.abs(x_s) - 2.2) / 2.6, 0.0, 1.0)
        sx_local = (1.0 - w_low_jaw) * r_zyg + w_low_jaw * r_jaw
        V_skin[:, 0] = x_s * (1.0 + (sx_local - 1.0) * w_below_eye * w_lat * front_face)
        # Smooth vertical lower-face & chin drop (0 at eyes, smoothly increasing below nose to full chin height)
        dy_dn = np.maximum(eye_y_fit - y_s, 0.0)
        w_vert = np.clip((dy_dn - 1.8) / 4.2, 0.0, 1.0) * np.clip((z_s - (ict_eye_mid[2] - 9.5)) / 4.0, 0.0, 1.0)
        V_skin[:, 1] = y_s - dy_dn * (r_chin - 1.0) * w_vert
        print(
            f'CONCEPT LOWER-FACE MICRO-SCULPT: zyg x{r_zyg:.3f}, jaw x{r_jaw:.3f}, chin_h x{r_chin:.3f} '
            f'(chin drop={(V_skin[lm_idx_all[8], 1] - y_s[lm_idx_all[8]])*10:+.1f} mm)',
            flush=True,
        )

    # 6. Propagate smooth non-rigid delta (V_skin - V_pca[:skin_end]) cleanly to ALL interior parts (26,719 verts!)
    V_fitted = V_pca.copy()
    delta_skin = V_skin - V_pca[:skin_end]
    V_fitted[:skin_end] = V_skin

    # Nearest-K IDW smooth interpolation from skin onto sockets & lashes ONLY (NEVER warp rigid teeth/gums!)
    skin_tree = cKDTree(V_pca[:skin_end])
    for pname in ('mouth_socket', 'eye_socket_l', 'eye_socket_r',
                  'lacrimal_l', 'lacrimal_r', 'eye_blend_l', 'eye_blend_r', 'eye_occ_l', 'eye_occ_r',
                  'lashes_l', 'lashes_r'):
        a, b = ict_io.PARTS[pname]
        k_nn = 4 if 'lashes' in pname or 'socket' in pname or 'lacrimal' in pname else 12
        dd, ii = skin_tree.query(V_pca[a:b], k=k_nn)
        ww = 1.0 / np.maximum(dd, 1e-4) ** 2
        ww /= ww.sum(1, keepdims=True)
        V_fitted[a:b] = V_pca[a:b] + (delta_skin[ii] * ww[..., None]).sum(1)

    # Teeth & gums/tongue: keep STRICTLY UN-WARPED anatomical proportions scaled to fitted mouth width & seated
    # behind the fitted inner upper lip (prevents IDW from inflating incisors or crushing gums into teeth!)
    g_a, t_b = ict_io.PARTS['gums_tongue'][0], ict_io.PARTS['teeth'][1]
    oral_raw = V0[g_a:t_b].copy()
    lip_w_raw = max(float(V0[lm_idx_all[54], 0] - V0[lm_idx_all[48], 0]), 3.5)
    lip_w_fit = float(V_fitted[lm_idx_all[54], 0] - V_fitted[lm_idx_all[48], 0])
    s_or = float(np.clip(lip_w_fit / lip_w_raw, 0.80, 1.05))
    inc_raw = np.array([0.0, -3.35, 10.79], dtype=np.float64)
    lip_u_fit = V_fitted[lm_idx_all[62]]
    inc_tgt = np.array([0.5 * (V_fitted[lm_idx_all[48], 0] + V_fitted[lm_idx_all[54], 0]),
                        lip_u_fit[1] - 0.12, lip_u_fit[2] - 0.55], dtype=np.float64)
    V_fitted[g_a:t_b] = (oral_raw - inc_raw) * s_or + inc_tgt

    # Eyeballs: STRICTLY RIGID, BILATERALLY IDENTICAL-DIAMETER SPHERES seated tightly against inner eyelid margins!
    # Using one shared mean eye scale prevents 5-6% L/R eyeball size asymmetry from noisy lid landmarks.
    eye_scales = []
    for lm_slice in (slice(42, 48), slice(36, 42)):
        lid_pca = V_pca[lm_idx_all[lm_slice]]
        lid_fit = V_fitted[lm_idx_all[lm_slice]]
        eye_scales.append(
            np.linalg.norm(lid_fit[3] - lid_fit[0]) / max(np.linalg.norm(lid_pca[3] - lid_pca[0]), 1e-6)
        )
    scale_e_sym = float(np.clip(0.5 * (eye_scales[0] + eye_scales[1]), 0.90, 1.10))
    for pname, lm_slice in (('eye_l', slice(42, 48)), ('eye_r', slice(36, 42))):
        a, b = ict_io.PARTS[pname]
        ep0 = V_pca[a:b]
        c0 = ep0.mean(0)
        lid_pca = V_pca[lm_idx_all[lm_slice]]
        lid_fit = V_fitted[lm_idx_all[lm_slice]]
        c_shift = lid_fit.mean(0) - lid_pca.mean(0)
        V_fitted[a:b] = (ep0 - c0) * scale_e_sym + (c0 + c_shift)

    # 7. Pass 3: Mark-Free 52 ARKit Blendshapes via Sumner-Popovic Deformation Transfer!
    print('Pass 3: Transferring all 52 MIT ARKit blendshapes via Sumner-Popovic Deformation Transfer...', flush=True)
    # Anchor backhead vertices (where expressions are zero).
    # Run Sumner-Popovic ONLY on the connected skin shell (M_Face | M_BackHead): disconnected islands
    # (M_GumsTongue, M_Teeth, M_EyeLashes) have an un-anchored translation nullspace in G^T G and would drift
    # during jawOpen! Transfer gums & teeth directly via scaled ICT deltas, and bind lashes to nearest eyelid verts.
    anchor_back = np.arange(face_end, skin_end, dtype=np.int32)
    tris_deform = tris[(tri_mats == 'M_Face') | (tri_mats == 'M_BackHead')]
    # Transfer in scaled neutral frame (V_pca_base -> V_fitted)
    expr_scaled = {k: s_ict * (d @ R_ict.T) for k, d in exprs.items()}
    transferred = _deformation_transfer(V_pca_base, V_fitted, tris_deform, expr_scaled, anchor_back)

    # Zero out any numerical drift on rigid eyeballs & far backhead; restore exact analytical ICT deltas on
    # disconnected gums/teeth islands, and bind eyelashes to their nearest M_Face eyelid vertices!
    eye_l_m = ict_io.part_mask(n_v, 'eye_l')
    eye_r_m = ict_io.part_mask(n_v, 'eye_r')
    gums_a, gums_b = ict_io.PARTS['gums_tongue']
    teeth_a, teeth_b = ict_io.PARTS['teeth']
    lash_a, lash_b = ict_io.PARTS['lashes_l'][0], ict_io.PARTS['lashes_r'][1]
    _, lash_near_face = cKDTree(V_fitted[:face_end]).query(V_fitted[lash_a:lash_b])
    for k in transferred:
        transferred[k][eye_l_m | eye_r_m] = 0.0
        transferred[k][face_end:skin_end] = expr_scaled[k][face_end:skin_end]
        transferred[k][gums_a:gums_b] = expr_scaled[k][gums_a:gums_b]
        transferred[k][teeth_a:teeth_b] = expr_scaled[k][teeth_a:teeth_b]
        transferred[k][lash_a:lash_b] = transferred[k][lash_near_face]

    # Enforce strict eyelid sliding over the fitted rigid eyeball spheres (zero cornea penetration!)
    _enforce_eyeball_clearance(V_fitted, transferred, eye_l_m, eye_r_m, skin_idx, min_gap_cm=0.04)

    # Save fitted head + 52 ARKit blendshapes + alignment metadata
    expr_names = sorted(transferred.keys())
    expr_stack = np.stack([transferred[k].astype(np.float32) for k in expr_names], axis=0)

    np.savez(
        os.path.join(out_dir, 'ict_fitted.npz'),
        verts_cm=V_fitted.astype(np.float32),
        verts_m=ict_io.ict_cm_to_canon_m(V_fitted).astype(np.float32),
        verts_pca_cm=V_pca.astype(np.float32),
        expr_names=np.asarray(expr_names),
        expr_deltas_cm=expr_stack,
        expr_deltas_m=ict_io.ict_cm_to_canon_m(expr_stack).astype(np.float32),
        w_id=w_id.astype(np.float32),
        lm_target_cm=lm_target.astype(np.float32),
        lm_sel=lm_sel.astype(np.int32),
        eye_l_cm=V_fitted[eye_l_m].mean(0).astype(np.float32),
        eye_r_cm=V_fitted[eye_r_m].mean(0).astype(np.float32),
    )
    json.dump(meta_xform, open(os.path.join(out_dir, 'xform.json'), 'w'), indent=2)

    # Save visual verification sheet
    _save_fit_verify(Vf, Cf_raw, Vb, V_fitted, tris_skin, os.path.join(out_dir, 'fit_verify.jpg'))
    print(f'ICT_FIT DONE -> {out_dir}/ict_fitted.npz ({len(expr_names)} MIT ARKit shapes)', flush=True)


if __name__ == '__main__':
    main()
