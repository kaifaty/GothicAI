"""Anatomical 3-layer swept-back low-ponytail groom generator (Variant A — Natural Classic).

Pure 3D Cartesian surface integration directly on the real 3D head mesh (uv.npz + groups.npz) —
ZERO spherical pole singularities, ZERO legacy cap.npz, ZERO neck-hole leaks:
  - Roots sampled directly on real head mesh triangles inside a soft, rounded Variant A hairline SDF;
  - Smooth 3D tangent flow field (soft off-center part, low-angle diagonal sweep, smooth ear-wrap,
    natural crown S-waves, clean convergence into low nape ponytail tie);
  - Layer 1 (kind=3, HairCrown): dense snug scalp under-layer (seals 100% of gaps between upper locks);
  - Layer 2 (kind=0/1, HairDynamic): multi-scale silky layered locks + lush tousled low ponytail + leather tie;
  - Layer 3 (kind=2, HairShort): fine tangent-hugging hairline baby hairs, sideburns, and nape wisps;
  - Optional --scalp-in/--scalp-out: paints matching soft dark root AO strictly >= 5 mm inside the hairline.

Usage:
  python groom_natural.py uv.npz groups.npz views.json <out_dir> [--strands 44000] [--under 16000]
      [--short 8000] [--seed 1] [--ears ears.npz] [--scalp-in skin_game.png --scalp-out skin_dark_scalp.png]
"""
import json
import os
import sys
import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree


def _sstep(a, b, x):
    d = b - a
    if abs(d) < 1e-9:
        return np.where(x >= b, 1.0, 0.0)
    t = np.clip((x - a) / d, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _opt(argv, name, default=None):
    if name not in argv:
        return default
    i = argv.index(name)
    val = argv[i + 1]
    del argv[i:i + 2]
    return val


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def _detect_ear_vertices(co, tri, body_v, eye):
    """Exact morphological side depth-map ear detector (from ear_points.py).

    Finds every real ear pinna vertex independently on left (+x) and right (-x) sides,
    regardless of head width or asymmetry — never clips upper temple skin and never misses the ear helix.
    """
    CELL = 0.001
    Y0, Y1, Z0, Z1 = 0.02, 0.16, -0.085, 0.06
    DISC = 0.023
    OVER = 0.003
    CLIFF = 0.005
    ny = int(round((Y1 - Y0) / CELL))
    nz = int(round((Z1 - Z0) / CELL))
    yy, zz = np.mgrid[-23:24, -23:24]
    FOOT = np.hypot(yy, zz) <= DISC / CELL

    # Dense triangle sampling (~0.8 mm spacing) on lateral head sides only
    tc = co[tri].mean(1)
    q_tc = tc - eye
    side_tri = tri[(np.abs(q_tc[:, 0]) > 0.04) & (q_tc[:, 1] > Y0 - 0.01) & (q_tc[:, 1] < Y1 + 0.01)
                   & (q_tc[:, 2] > Z0 - 0.01) & (q_tc[:, 2] < Z1 + 0.01)]
    a, b, c = co[side_tri[:, 0]], co[side_tri[:, 1]], co[side_tri[:, 2]]
    n_sub = np.ceil(np.maximum(np.linalg.norm(b - a, axis=1), np.linalg.norm(c - a, axis=1)) / 0.0008).astype(int).clip(1, 30)
    dense_list = []
    for k in np.unique(n_sub):
        s = n_sub == k
        u, v = np.mgrid[0:k + 1, 0:k + 1]
        ok = u + v <= k
        u, v = u[ok] / k, v[ok] / k
        dense_list.append((a[s][:, None] + (b[s] - a[s])[:, None] * u[None, :, None] + (c[s] - a[s])[:, None] * v[None, :, None]).reshape(-1, 3))
    dense = np.concatenate(dense_list) if dense_list else co[body_v]

    earv = np.zeros(len(co), dtype=bool)
    ear_boxes = []
    for side in (1.0, -1.0):
        qd = dense - eye
        sel = (side * qd[:, 0] > 0.03) & (qd[:, 1] > Y0) & (qd[:, 1] < Y1) & (qd[:, 2] > Z0) & (qd[:, 2] < Z1)
        qs = qd[sel]
        ii = ((qs[:, 1] - Y0) / CELL).astype(int)
        jj = ((qs[:, 2] - Z0) / CELL).astype(int)
        M = np.full((ny, nz), -1.0)
        np.maximum.at(M, (ii, jj), side * qs[:, 0])
        hole = M < 0
        if hole.any():
            idx_h = ndimage.distance_transform_edt(hole, return_distances=False, return_indices=True)
            M = M[idx_h[0], idx_h[1]]
        M = ndimage.median_filter(M, 3)
        over = M - ndimage.grey_opening(M, footprint=FOOT)
        rim = (over > OVER) & (M - ndimage.minimum_filter(M, 7) > CLIFF) & ~ndimage.binary_dilation(hole, iterations=3)
        lab, n_l = ndimage.label(rim, np.ones((3, 3)))
        if n_l:
            rim &= np.isin(lab, 1 + np.nonzero(ndimage.sum(rim, lab, range(1, n_l + 1)) >= 40)[0])
        lab, n_l = ndimage.label(ndimage.binary_dilation(rim, iterations=2))
        if not n_l:
            continue
        rim &= (lab == 1 + np.argmax(ndimage.sum(rim, lab, range(1, n_l + 1))))
        lab2, _ = ndimage.label(ndimage.binary_opening(over > OVER))
        whole = ndimage.binary_fill_holes(np.isin(lab2, np.unique(lab2[rim & (lab2 > 0)])) | rim)
        whole_dil = ndimage.binary_dilation(whole, iterations=1)

        q = co - eye
        vi = ((q[:, 1] - Y0) / CELL).astype(int)
        vj = ((q[:, 2] - Z0) / CELL).astype(int)
        inside = body_v & (side * q[:, 0] > 0.03) & (vi >= 0) & (vi < ny) & (vj >= 0) & (vj < nz)
        v_cand = np.nonzero(inside)[0]
        v_cand = v_cand[whole_dil[vi[v_cand], vj[v_cand]]]
        # Include outer pinna & helix (to 6 mm beneath outer rim — keeps scalp crease right above the ear growable!)
        v_ear_side = v_cand[side * q[v_cand, 0] > M[vi[v_cand], vj[v_cand]] - 0.006]
        earv[v_ear_side] = True
        if len(v_ear_side) > 0:
            ep = co[v_ear_side]
            ear_boxes.append({
                'side': side,
                'center': ep.mean(0),
                'min': ep.min(0),
                'max': ep.max(0),
                'pts': ep,
            })
    return earv, ear_boxes


def main():
    argv = sys.argv[1:]
    n_main = int(_opt(argv, '--strands', 44000))
    n_under = int(_opt(argv, '--under', 24000))
    n_short = int(_opt(argv, '--short', 8000))
    seed = int(_opt(argv, '--seed', 1))
    ears_path = _opt(argv, '--ears', None)
    scalp_in = _opt(argv, '--scalp-in', None)
    scalp_out = _opt(argv, '--scalp-out', None)

    uv_path, grp_path, views_path, out_dir = argv[:4]
    rng = np.random.default_rng(seed)

    uvd = np.load(uv_path)
    grp = np.load(grp_path)
    views = json.load(open(views_path))
    ex, ey, ez = [float(v) for v in views['eye']]

    co = uvd['co'].astype(np.float64)
    no = _unit(uvd['no'].astype(np.float64))
    body_v = grp['body'].astype(bool)

    # Keep all head/upper-neck body triangles (z > eye - 16 cm)
    keep_tri = body_v[uvd['tri']].all(1) & (co[uvd['tri']][:, :, 2].mean(1) > ez - 0.16)
    tri = uvd['tri'][keep_tri]
    tuv = uvd['tuv'][keep_tri]
    tri_c = co[tri].mean(1)
    tri_n = _unit(np.cross(co[tri[:, 1]] - co[tri[:, 0]], co[tri[:, 2]] - co[tri[:, 0]]))
    tri_a = 0.5 * np.linalg.norm(np.cross(co[tri[:, 1]] - co[tri[:, 0]], co[tri[:, 2]] - co[tri[:, 0]]), axis=1)

    # Identify exact real ear pinna vertices using morphological side-map detector (or external --ears mask)
    eye_v = np.array([ex, ey, ez], dtype=np.float64)
    if ears_path and os.path.exists(ears_path):
        ear_v = np.load(ears_path)['ear'].astype(bool)
        ear_boxes = []
        for sgn in (1.0, -1.0):
            ep = co[ear_v & (sgn * co[:, 0] > 0.02)]
            if len(ep) > 0:
                ear_boxes.append({'side': sgn, 'center': ep.mean(0), 'min': ep.min(0), 'max': ep.max(0), 'pts': ep})
    else:
        ear_v, ear_boxes = _detect_ear_vertices(co, tri, body_v, eye_v)
    ear_tri = ear_v[tri].any(1)
    # Dense ear surface points (triangle vertices + centroids) for exact clearance checks
    ear_pts = np.vstack([co[ear_v], tri_c[ear_tri]]) if ear_v.any() else np.zeros((0, 3))
    ear_tree = cKDTree(ear_pts) if len(ear_pts) > 0 else None
    for eb in ear_boxes:
        tag = 'L' if eb['side'] > 0 else 'R'
        print(f"EAR[{tag}]: {len(eb['pts'])} verts, X=[{eb['min'][0]:.4f},{eb['max'][0]:.4f}], "
              f"Y=[{eb['min'][1]:.4f},{eb['max'][1]:.4f}], Z=[{eb['min'][2]:.4f},{eb['max'][2]:.4f}]")

    # Build dense smooth cranium surface point cloud (EXCLUDING protruding ear triangles) for fast 3D projection!
    cranium_tri = tri[~ear_tri]
    cranium_a = tri_a[~ear_tri]
    n_cloud = 60000
    ti_c = rng.choice(len(cranium_tri), size=n_cloud, p=cranium_a / cranium_a.sum())
    u_c = rng.random((n_cloud, 2))
    flip = u_c.sum(1) > 1.0
    u_c[flip] = 1.0 - u_c[flip]
    w_c = np.c_[1.0 - u_c.sum(1), u_c]
    cloud_p = (co[cranium_tri[ti_c]] * w_c[..., None]).sum(1)
    cloud_n = _unit((no[cranium_tri[ti_c]] * w_c[..., None]).sum(1))
    # Smooth normals gently over 6 mm neighborhood so surface loft & tangent flow are silk-smooth
    cloud_tree = cKDTree(cloud_p)
    _, nn_sm = cloud_tree.query(cloud_p, k=16, workers=-1)
    cloud_n = _unit(cloud_n[nn_sm].mean(1))

    # Head center C (for gentle radial reference only)
    C = np.array([0.0, ey + 0.084, ez + 0.020], dtype=np.float64)

    # Low ponytail tie center (slightly lower & looser at lower occiput / upper nape, matching Variant A profile!)
    back_m = (np.abs(co[:, 0]) < 0.015) & body_v & (np.abs(co[:, 2] - (ez - 0.052)) < 0.008) & (co[:, 1] > C[1])
    y_nape_skin = float(co[back_m, 1].max()) if back_m.any() else (ey + 0.142)
    knot3 = np.array([0.0, y_nape_skin + 0.020, ez - 0.052], dtype=np.float64)

    # Multi-frequency 3D noise for soft, organic human hairline irregularity (never a stiff painted shelf!)
    noise_dirs = _unit(rng.normal(size=(24, 3)))
    noise_ph = rng.uniform(0.0, 2.0 * np.pi, size=24)
    noise_freq = rng.uniform(28.0, 140.0, size=24)
    noise_amp = 0.00105 * (55.0 / noise_freq)

    def hairline_noise(p):
        proj = p @ noise_dirs.T  # (..., 18)
        return (np.sin(proj * noise_freq + noise_ph) * noise_amp).sum(-1)

    # ---- 1. Anatomical Variant A Hairline SDF directly in 3D metres (> 0 inside hair, < 0 bare face/neck)
    def hairline_sdf(p, with_noise=True):
        x = p[..., 0]
        y = p[..., 1]
        z = p[..., 2]
        ax_ = np.abs(x)

        # Soft natural Variant A hairline: gently rounded arch (matching Variant A forehead height & rounded temple corners,
        # NO flat low shelf, NO harsh M-recession!), curving gracefully around temples into light sideburns.
        z_fore = (
            ez + 0.0558
            + 0.0062 * (np.clip(ax_ / 0.044, 0.0, 1.0) ** 1.7)
            - 0.0220 * _sstep(0.044, 0.075, ax_)
            - 0.0195 * _sstep(0.065, 0.085, ax_)
        )
        # Temple forward boundary framing the upper temple and tapering smoothly into a natural sideburn in front of the ear
        y_temple = (
            ey + 0.028
            + 0.024 * _sstep(ez + 0.045, ez + 0.004, z)
            + 0.010 * _sstep(ez + 0.004, ez - 0.016, z)
        )
        d_fore = z - z_fore
        d_side = np.minimum(y - y_temple, z - (ez - 0.016))
        side_blend = _sstep(0.056, 0.072, ax_) * _sstep(ez - 0.020, ez - 0.004, z)
        d_front = np.where(side_blend > 0.01, np.maximum(d_fore, d_side - 0.010 * (1.0 - side_blend)), d_fore)

        # Clean rounded nape boundary above neck cut plane
        z_nape = ez - 0.074 + 0.022 * _sstep(0.032, 0.074, ax_)
        d_back = z - z_nape

        fw = _sstep(ey + 0.080, ey + 0.032, y)
        d = fw * d_front + (1.0 - fw) * d_back
        # Strictly exclude central face below forehead line
        face_guard = (y < ey + 0.036) & (ax_ < 0.062)
        d = np.where(face_guard, np.minimum(d, d_fore), d)
        # Strictly exclude under-chin / front throat
        throat_guard = (y < ey + 0.095) & (z < ez - 0.018) & (ax_ < 0.068)
        d = np.where(throat_guard, -0.05, d)
        if with_noise:
            d = d + hairline_noise(p)
        return d

    # ---- 2. Paint soft dark scalp base + root AO onto skin_game.png (strictly >= +6 mm inside hairline!)
    if scalp_in and scalp_out:
        _paint_dark_scalp(scalp_in, scalp_out, co, tri, tuv, tri_c, hairline_sdf, ear_tree)

    # ---- 3. Sculpted Variant A Volume Thickness Envelope loft(p) in metres
    x_part = -0.012  # gentle off-center natural part (viewer's left / character's right)

    def hair_loft(p, sd_val):
        x, y, z = p[..., 0], p[..., 1], p[..., 2]
        ax_ = np.abs(x)
        # Sleek, natural, low-profile Variant A silhouette (NO puffy helmet!):
        # 11..14 mm soft rounded oval on top crown, sleek 6..8 mm along sides above ears,
        # fuller relaxed 15..20 mm drape over occiput & behind ears gathering loosely into the low tie.
        up_w = _sstep(ez + 0.022, ez + 0.092, z)
        crown_round = 1.0 - 0.55 * _sstep(0.026, 0.070, ax_)
        occip_w = _sstep(ey + 0.078, ey + 0.148, y) * _sstep(ez - 0.058, ez + 0.040, z)
        asym = 1.0 + 0.05 * np.tanh((x - x_part) / 0.050)
        edge_ramp = 0.16 + 0.84 * _sstep(0.0, 0.036, sd_val)

        l_m = (
            0.0046
            + 0.0088 * up_w * crown_round * asym
            + 0.0102 * occip_w
        ) * edge_ramp
        l_m = np.clip(l_m, 0.0018, 0.0185)
        if ear_tree is not None:
            d_e = ear_tree.query(p, workers=-1)[0]
            l_m = np.minimum(l_m, 0.0020 + 0.44 * d_e)
        return l_m

    # ---- 4. Sample roots DIRECTLY on valid scalp triangles (0 neck-hole roots, 0 ear roots!)
    t_sd = hairline_sdf(tri_c, with_noise=True)
    # Exclude exact morphological ear triangles + tight 1.5 mm clearance (hair grows right to the ear crease!)
    if ear_tree is not None:
        t_de = ear_tree.query(tri_c, workers=-1)[0]
    else:
        t_de = np.full(len(tri), 1.0)
    # Also ensure outward normal points away from head center (excludes inner mouth/nostril/neck-cap geometry)
    outward_ok = ((tri_c - C) * tri_n).sum(1) > 0.0
    valid_scalp_tri = (~ear_tri) & (t_de > 0.0015) & outward_ok & (t_sd > -0.004)
    v_idx = np.nonzero(valid_scalp_tri)[0]
    v_areas = tri_a[v_idx]
    v_prob = v_areas / v_areas.sum()

    def sample_roots_mesh(n, test_fn):
        pts_out = []
        nrm_out = []
        got = 0
        while got < n:
            batch = max(4 * (n - got), 4096)
            pick = v_idx[rng.choice(len(v_idx), size=batch, p=v_prob)]
            u = rng.random((batch, 2))
            fl = u.sum(1) > 1.0
            u[fl] = 1.0 - u[fl]
            w = np.c_[1.0 - u.sum(1), u]
            p = (co[tri[pick]] * w[..., None]).sum(1)
            nrm = _unit((no[tri[pick]] * w[..., None]).sum(1))
            sd = hairline_sdf(p, with_noise=True)
            if ear_tree is not None:
                de = ear_tree.query(p, workers=-1)[0]
                sd = np.where(de < 0.0015, -0.02, sd)
            ok = test_fn(sd, p)
            if ok.any():
                pts_out.append(p[ok])
                nrm_out.append(nrm[ok])
                got += int(ok.sum())
        return np.vstack(pts_out)[:n], np.vstack(nrm_out)[:n]

    # Soft density feathering at the hairline edge & natural tapered sideburns framing the front of the ear
    def soft_edge_accept(sd, p):
        p_edge = 0.25 + 0.75 * _sstep(0.0, 0.010, sd)
        is_sb = (np.abs(p[:, 0]) > 0.062) & (p[:, 1] < ey + 0.072) & (p[:, 2] < ez + 0.012)
        p_sb = np.where(is_sb, 0.18 + 0.52 * _sstep(ez - 0.016, ez + 0.012, p[:, 2]), 1.0)
        return (sd > 0.0) & (rng.uniform(size=len(sd)) < (p_edge * p_sb))

    # Sample 3 anatomical layers with soft hairline transition (under-layer densely seals interior scalp against WBOIT dome-arc!)
    n_front_boost = n_main // 5
    p_m1, n_m1 = sample_roots_mesh(n_main - n_front_boost, soft_edge_accept)
    p_m2, n_m2 = sample_roots_mesh(n_front_boost, lambda sd, p: soft_edge_accept(sd, p) & (sd < 0.034) & (p[:, 1] < ey + 0.085))
    n_u_front = n_under // 3
    p_u1, n_u1 = sample_roots_mesh(n_under - n_u_front, lambda sd, p: (sd > 0.004) & (p[:, 2] > ez - 0.020))
    p_u2, n_u2 = sample_roots_mesh(n_u_front, lambda sd, p: (sd > 0.003) & (sd < 0.055) & (p[:, 1] < ey + 0.085) & (p[:, 2] > ez + 0.010))
    p_under, n_under_r = np.vstack([p_u1, p_u2]), np.vstack([n_u1, n_u2])
    p_short, n_short_r = sample_roots_mesh(n_short, lambda sd, p: (sd > -0.001) & (sd < 0.014) & (rng.uniform(size=len(sd)) < np.where((np.abs(p[:, 0]) > 0.062) & (p[:, 1] < ey + 0.072) & (p[:, 2] < ez + 0.012), 0.50, 1.0)))

    root3 = np.vstack([p_m1, p_m2, p_under, p_short])
    root_n = np.vstack([n_m1, n_m2, n_under_r, n_short_r])
    kind = np.r_[
        np.zeros(n_main, dtype=int),
        np.full(n_under, 3, dtype=int),
        np.full(n_short, 2, dtype=int),
    ]
    n_all = len(root3)
    # 12% of main strands become soft wispy flyaway / layered strands (breaks up helmet silhouette!)
    kind[:n_main][rng.uniform(size=n_main) < 0.12] = 1
    # Sideburns (right in front of the ear below eye + 1.5 cm) stay short & light
    sideburn = (np.abs(root3[:, 0]) > 0.064) & (root3[:, 1] < ey + 0.068) & (root3[:, 2] < ez + 0.016)
    kind[sideburn] = 2

    # ---- 5. Vectorized 3D Cartesian Surface Integration (ZERO pole singularities!)
    # Exact detected left/right ear centers & bounds for crisp, hair-free ear wrapping!
    ear_detours = [
        (eb['center'], eb['min'], eb['max'], eb['side']) for eb in ear_boxes
    ] if ear_boxes else [
        (np.array([0.084, ey + 0.082, ez - 0.012]), np.array([0.075, ey + 0.055, ez - 0.045]), np.array([0.102, ey + 0.112, ez + 0.022]), 1.0),
        (np.array([-0.084, ey + 0.082, ez - 0.012]), np.array([-0.102, ey + 0.055, ez - 0.045]), np.array([-0.075, ey + 0.112, ez + 0.022]), -1.0),
    ]
    BACK_DIR = _unit(np.array([0.0, 1.0, -0.20], dtype=np.float64))

    def project_surface(p):
        """Project 3D points cleanly onto smooth cranium surface cloud (returns p_surf, n_surf)."""
        _, nn = cloud_tree.query(p, workers=-1)
        ps = cloud_p[nn]
        ns = cloud_n[nn]
        # Project along local tangent plane of nearest cloud point for C1-smooth trajectories
        p_proj = p - ns * ((p - ps) * ns).sum(-1, keepdims=True)
        # Re-snap softly toward ps if drifted > 2 mm off mesh
        d_ps = np.linalg.norm(p_proj - ps, axis=-1, keepdims=True)
        p_proj = np.where(d_ps > 0.002, ps + (p_proj - ps) * (0.002 / np.maximum(d_ps, 1e-9)), p_proj)
        return p_proj, ns

    def flow_3d(p, n_surf):
        """Smooth unit tangent flow vector on the head surface toward knot3."""
        to_k = knot3 - p
        dist_k = np.linalg.norm(to_k, axis=-1, keepdims=True)
        to_k = _unit(to_k - n_surf * (to_k * n_surf).sum(-1, keepdims=True))

        back_t = _unit(BACK_DIR - n_surf * (n_surf @ BACK_DIR)[..., None])
        # Far from the knot (> 6 cm), comb smoothly back; approaching the knot, converge cleanly to knot3!
        flow = _unit(to_k + (back_t - to_k) * np.clip((dist_k - 0.050) / 0.095, 0.0, 1.0))

        # Soft natural forehead sweep (gentle off-center brushed-back arch — NO sharp center V-part!)
        front_env = (
            _sstep(ey + 0.100, ey + 0.022, p[:, 1])
            * _sstep(ez + 0.018, ez + 0.056, p[:, 2])
            * _sstep(0.060, 0.030, np.abs(p[:, 0]))
        )
        side_s = np.tanh((p[:, 0] - x_part) / 0.036)
        side_s = np.where(np.abs(p[:, 0] - x_part) < 0.012, 0.18, side_s)
        lat = np.stack([side_s, np.zeros_like(side_s), np.zeros_like(side_s)], -1)
        lat = _unit(lat - n_surf * (lat * n_surf).sum(-1, keepdims=True))
        flow = flow + (0.20 * front_env)[:, None] * lat

        # Snug contour-hugging detour right along the top/back crease of each ear (NO 2-cm bald arch above the ear!)
        for ec, emin, emax, eside in ear_detours:
            on_side = _sstep(0.042, 0.064, eside * p[:, 0])
            yc = 0.5 * (emin[1] + emax[1])
            zc = 0.5 * (emin[2] + emax[2])
            ry = max(0.5 * (emax[1] - emin[1]), 0.018)
            rz = max(0.5 * (emax[2] - emin[2]), 0.026)
            dy = (p[:, 1] - yc) / (ry + 0.004)
            dz = (p[:, 2] - zc) / (rz + 0.004)
            ell = np.sqrt(dy * dy + dz * dz)
            # Only activates within ~6 mm of the ear rim so hair hugs right down to the ear attachment crease!
            near_e = on_side * _sstep(1.18, 0.85, ell)
            in_front = _sstep(yc + 0.010, yc - 0.012, p[:, 1])
            detour = np.stack([
                np.zeros_like(ell),
                0.82 + 0.12 * (1.0 - in_front),
                0.62 * in_front - 0.35 * (1.0 - in_front),
            ], -1)
            detour = _unit(detour - n_surf * (detour * n_surf).sum(-1, keepdims=True))
            flow = flow + (0.72 * near_e)[:, None] * detour

        # Project back to surface tangent plane and normalize
        flow = _unit(flow - n_surf * (flow * n_surf).sum(-1, keepdims=True))
        return flow

    H = 0.0040  # 4 mm Cartesian step along head surface
    MAX_STEPS = 86  # up to 34.4 cm scalp arc
    STOP = 0.018

    surf_p = np.zeros((n_all, MAX_STEPS + 1, 3), dtype=np.float32)
    surf_n = np.zeros((n_all, MAX_STEPS + 1, 3), dtype=np.float32)
    surf_p[:, 0] = root3.astype(np.float32)
    surf_n[:, 0] = root_n.astype(np.float32)
    steps = np.zeros(n_all, dtype=int)

    cur_p = root3.copy()
    cur_n = root_n.copy()
    active = np.ones(n_all, dtype=bool)

    for k in range(MAX_STEPS):
        # Short hairline/sideburn hairs stop after 4..10 steps (1.6..4.0 cm)
        if k >= 10:
            active &= (kind != 2)
        dist_k = np.linalg.norm(cur_p - knot3, axis=1)
        active &= (dist_k > STOP)
        if not active.any():
            break
        idx_a = np.nonzero(active)[0]
        pa = cur_p[idx_a]
        na = cur_n[idx_a]
        f1 = flow_3d(pa, na)
        pm, nm = project_surface(pa + 0.5 * H * f1)
        f2 = flow_3d(pm, nm)
        pn, nn = project_surface(pa + H * f2)
        cur_p[idx_a] = pn
        cur_n[idx_a] = nn
        surf_p[idx_a, k + 1] = pn.astype(np.float32)
        surf_n[idx_a, k + 1] = nn.astype(np.float32)
        # Keep inactive strands parked at their last position
        inact = ~active
        if inact.any():
            surf_p[inact, k + 1] = surf_p[inact, k]
            surf_n[inact, k + 1] = surf_n[inact, k]
        steps[idx_a] += 1

    # Fill any remaining columns after early break
    last_k = int(steps.max())
    surf_p = surf_p[:, :last_k + 1]
    surf_n = surf_n[:, :last_k + 1]
    S = last_k

    # Verify knot reach: only strands that smoothly converged to knot3 attach to the hanging ponytail
    end_p = surf_p[np.arange(n_all), steps].astype(np.float64)
    reached_knot = np.linalg.norm(end_p - knot3, axis=1) <= (STOP + 0.016)
    kind[(kind == 0) & ~reached_knot] = 1

    # ---- 6. Multi-scale Photographic Clumping in 3D Cartesian Space (zero cross-head/ear jumps!)
    def clump_3d(members, lead_pool, share, strength, free_m):
        if len(members) == 0 or len(lead_pool) == 0:
            return np.array([], dtype=int)
        n_l = max(1, int(len(lead_pool) * share))
        lead = lead_pool[rng.choice(len(lead_pool), n_l, replace=False)]
        # Match by root + mid-strand 3D position so strands ONLY clump with neighbors flowing along the SAME path!
        mid_m = surf_p[members, np.maximum(steps[members] // 2, 1)].astype(np.float64)
        mid_l = surf_p[lead, np.maximum(steps[lead] // 2, 1)].astype(np.float64)
        L = lead[cKDTree(np.hstack([root3[lead], 0.8 * mid_l])).query(np.hstack([root3[members], 0.8 * mid_m]), workers=-1)[1]]

        m = (steps[L] - steps[members])[:, None] + np.arange(S + 1)[None]
        mc = np.clip(m, 0, steps[L][:, None])
        f0 = np.floor(mc).astype(int)
        f1 = np.minimum(f0 + 1, S)
        w = (mc - f0)[..., None].astype(np.float32)
        p_t = surf_p[L[:, None], f0] * (1.0 - w) + surf_p[L[:, None], f1] * w
        c = (strength[:, None] * _sstep(0.0, free_m, np.arange(S + 1)[None] * H) * _sstep(0.0, 0.014, m * H)).astype(np.float32)
        surf_p[members] = surf_p[members] + (p_t - surf_p[members]) * c[..., None]
        return L

    main_idx = np.nonzero((kind == 0) | (kind == 1))[0]
    main_leaders = np.nonzero(kind == 0)[0]
    under_idx = np.nonzero(kind == 3)[0]
    under_leaders = np.nonzero((kind == 3) & reached_knot)[0]
    if len(under_leaders) < 50:
        under_leaders = under_idx

    # Loose, natural interwoven locks (gentle macro clumping eliminates thick sculpted cornrow ridges!)
    big_m = clump_3d(main_idx, main_leaders, 1.0 / 180.0, rng.uniform(0.14, 0.34, len(main_idx)), 0.045)
    sub_m = clump_3d(main_idx, main_leaders, 1.0 / 45.0, rng.uniform(0.22, 0.44, len(main_idx)), 0.025)
    # Calm even weave for under-layer (0 gaps between upper locks!)
    sub_u = clump_3d(under_idx, under_leaders, 1.0 / 160.0, rng.uniform(0.10, 0.22, len(under_idx)), 0.025)

    lock_of = np.arange(n_all)
    fine_of = np.arange(n_all)
    lock_of[main_idx] = big_m
    fine_of[main_idx] = sub_m
    lock_of[under_idx] = sub_u
    fine_of[under_idx] = sub_u

    # Re-project clumped scalp points cleanly back onto the cranium surface so chords never cut inside skull!
    flat_p = surf_p.reshape(-1, 3).astype(np.float64)
    proj_p, proj_n = project_surface(flat_p)
    surf_p = proj_p.reshape(n_all, S + 1, 3)
    surf_n = proj_n.reshape(n_all, S + 1, 3)

    # ---- 7. Depth Lanes, Loft Elevation & Organic Flowing Waves (LOW-ANGLE root emergence!)
    u_lock = rng.uniform(size=n_all)
    n_lock = rng.normal(size=n_all)
    n_fine = rng.normal(size=n_all)
    lane = np.clip(0.14 + 0.82 * u_lock[lock_of] + 0.12 * n_lock[fine_of] + rng.normal(0.0, 0.03, n_all), 0.05, 1.0)
    lane = np.where(kind == 3, rng.uniform(0.04, 0.30, n_all), lane)

    # Variant A photographic sunlit ash-brown / dirty-blonde highlight variation
    crown_sun = _sstep(ez - 0.02, ez + 0.08, root3[:, 2]) * 0.45 - 0.12
    tint = np.clip(
        0.52 * n_lock[lock_of] + 0.48 * n_fine[fine_of] + 0.24 * rng.normal(size=n_all)
        + crown_sun + 0.30 * (lane - 0.5),
        -1.55, 1.55,
    ) / 1.55
    tint = np.where(kind == 3, np.clip(tint * 0.5 - 0.40, -1.0, 0.15), tint)

    loose = kind == 1
    steps[loose] = np.maximum((steps[loose] * rng.uniform(0.48, 0.92, loose.sum())).astype(int), 4)
    short = kind == 2
    steps[short] = np.minimum(steps[short], rng.integers(3, 9, short.sum()))

    # Compute local loft thickness across all scalp points
    flat_sd = hairline_sdf(surf_p.reshape(-1, 3), with_noise=False)
    loft_all = hair_loft(surf_p.reshape(-1, 3), flat_sd).reshape(n_all, S + 1)

    kk = np.arange(S + 1)[None]
    s_arc = kk * H
    fr = np.clip(kk / np.maximum(steps[:, None], 1), 0.0, 1.0)

    # Smooth low-angle emergence (RISE=0.018 m): hair glides smoothly out along forehead tangent at ~15 deg!
    rise_env = 1.0 - np.exp(-s_arc / 0.018)
    lev = 0.0007 + rise_env * loft_all * (0.18 + 0.82 * lane[:, None])
    # Gentle flowing macro wave in height along crown & sides (catches directional highlights like Variant A!)
    wave_env = _sstep(0.012, 0.055, s_arc) * _sstep(1.0, 0.82, fr)
    wave_h = (0.0018 * (0.35 + 0.65 * lane))[:, None] * np.sin(s_arc / 0.080 * 2.0 * np.pi + u_lock[lock_of][:, None] * 6.283) * wave_env
    lev = np.maximum(lev + wave_h, 0.0008)
    # Short hairline baby hairs & sideburns hug skin cleanly along the sweep flow (0 spiky tufts!)
    lev = np.where(short[:, None], np.minimum(lev, 0.0014), lev)
    # Soft wispy loose hairs & subtle silhouette-softening flyaways (removes sculpted-helmet look!)
    lift_tip = np.where(loose, rng.uniform(0.0015, 0.0052, n_all), 0.0)
    # Subtle natural height variation across locks so top profile feels airy and human, never molded
    lock_loft_jit = (0.0014 * n_fine[fine_of] + 0.0010 * rng.normal(size=n_all))[:, None] * _sstep(0.015, 0.060, s_arc)
    lev = np.maximum(lev + lock_loft_jit + lift_tip[:, None] * (fr ** 1.3), 0.0007)
    # Ensure root pt 0..2 clear convex forehead curvature smoothly
    lev[:, 0] = 0.0006
    lev[:, 1] = np.maximum(lev[:, 1], 0.0014)
    lev[:, 2] = np.maximum(lev[:, 2], 0.0022)

    surf_3d = surf_p + surf_n * lev[..., None]

    # Subtle lateral S-wave along the crown & side locks (perpendicular to tangent & normal)
    main_w_m = (kind < 2)
    if main_w_m.any():
        pm = surf_3d[main_w_m]
        tm = _unit(np.gradient(pm, axis=1))
        nm = surf_n[main_w_m]
        lat_m = _unit(np.cross(nm, tm))
        w_lat = (
            (0.0032 * (0.4 + 0.6 * lane[main_w_m]))[:, None]
            * np.sin(s_arc / 0.120 * 2.0 * np.pi + u_lock[lock_of[main_w_m]][:, None] * 6.283)
            * _sstep(0.012, 0.048, s_arc)
            * _sstep(1.0, 0.78, fr[main_w_m])
        )
        surf_3d[main_w_m] = pm + lat_m * w_lat[..., None]

    # Snug ear-cartilage clearance pushout (2.0 mm): zero hair clips through ear rim, zero bald gap above ear!
    if ear_tree is not None and ear_boxes:
        flat_3d = surf_3d.reshape(-1, 3)
        d_ear_3d, nn_ear = ear_tree.query(flat_3d, workers=-1)
        hit_e = d_ear_3d < 0.0022
        if hit_e.any():
            hi_idx = np.nonzero(hit_e)[0]
            hp = flat_3d[hi_idx].copy()
            for eb in ear_boxes:
                eside = eb['side']
                m_s = (eside * hp[:, 0]) > 0.03
                if not m_s.any():
                    continue
                p_s = hp[m_s]
                yc = 0.5 * (eb['min'][1] + eb['max'][1])
                zc = 0.5 * (eb['min'][2] + eb['max'][2])
                push = np.stack([
                    np.zeros(len(p_s)),
                    np.maximum(p_s[:, 1] - yc, 0.002),
                    np.where(p_s[:, 2] >= zc - 0.005, np.maximum(p_s[:, 2] - zc + 0.012, 0.012), p_s[:, 2] - zc),
                ], -1)
                push = _unit(push)
                need = np.maximum(0.0025 - d_ear_3d[hi_idx[m_s]], 0.0)
                hp[m_s] = p_s + push * need[:, None]
            flat_3d[hi_idx] = hp
            surf_3d = flat_3d.reshape(n_all, S + 1, 3)

    # Smoothly guide the last 12% of knot-reaching strands into the ponytail tie ring around knot3
    to_tail = (kind == 0)
    if to_tail.any():
        ti_ = np.nonzero(to_tail)[0]
        for i in ti_:
            ns_i = int(steps[i])
            if ns_i >= 4:
                tail_blend = _sstep(max(ns_i - 5, 1), ns_i, np.arange(ns_i + 1))
                # Pull end smoothly onto a small ring around knot3 so entry into leather tie is seamless
                dir_r = surf_3d[i, ns_i] - knot3
                dir_r /= max(np.linalg.norm(dir_r), 1e-6)
                target_entry = knot3 + dir_r * 0.009
                surf_3d[i, :ns_i + 1] = surf_3d[i, :ns_i + 1] * (1.0 - 0.65 * tail_blend[:, None]) + target_entry * (0.65 * tail_blend[:, None])

    # ---- 8. Variant A Lush Tousled Loose Low Ponytail (full wavy soft bunch clearly visible in 3/4 & profile!)
    ax_t = _unit(np.array([0.0, 0.34, -0.940], dtype=np.float64))
    e1_t = _unit(np.array([0.0, -ax_t[2], -ax_t[1]], dtype=np.float64))
    e2_t = np.cross(ax_t, e1_t)

    ring = surf_3d[np.arange(n_all), steps] - knot3
    a_t = np.arctan2(ring @ e2_t, ring @ e1_t) + rng.normal(0.0, 0.35, n_all)
    q_t = np.sqrt(rng.uniform(0.03, 1.0, n_all))

    tail_len = 0.112  # full, lush, tousled wavy bunch sitting behind the neck like Variant A!
    l_end = tail_len * (1.0 - 0.38 * (rng.uniform(size=n_all) ** 1.15)) + rng.normal(0.0, 0.008, n_all)
    l_end = np.clip(l_end, 0.045, tail_len + 0.020)

    TN = 24
    ut = np.linspace(0.0, 1.0, TN) ** 1.04
    lt = ut[None] * l_end[:, None]
    u_tail = np.clip(lt / tail_len, 0.0, 1.0)

    # Full, loose, messy tousled Variant A ponytail:
    # 13 mm leather cinch -> flares immediately to ~38 mm wide x 32 mm deep soft wavy bunch -> curling layered ends!
    r_cinch = 0.0130
    flare = np.sin(np.pi * np.clip((u_tail - 0.01) / 0.88, 0.0, 1.0)) ** 0.52
    r_body = (r_cinch + 0.0255 * flare) * (1.0 - 0.18 * (u_tail ** 1.4))
    r_body = np.maximum(r_body, 0.0125)
    squeeze = 1.0 - 0.24 * np.exp(-((lt - 0.006) / 0.0050) ** 2)
    rt = r_body * squeeze * q_t[:, None]

    # Broad lush oval cross-section (1.55x horizontal!) so the tousled wavy ponytail shows behind the neck in 3/4 view!
    radv = np.cos(a_t)[:, None] * (1.12 * e1_t)[None] + np.sin(a_t)[:, None] * (1.55 * e2_t)[None]
    tang = _unit(np.cross(ax_t[None], radv))

    # Rich organic tousled curls & waves inside the ponytail (matches Variant A's loose wavy bunch!)
    wave_t = 0.0115 * (u_tail ** 0.78) * np.sin(u_tail * 2.2 * np.pi + u_lock[lock_of][:, None] * 6.283)
    wave_r = 0.0075 * (u_tail ** 0.78) * np.cos(u_tail * 1.9 * np.pi + u_lock[fine_of][:, None] * 6.283)
    # Soft natural S-curl: billows backward past the tie, then curls warmly inward/forward at the tips
    drape = (0.024 * np.sin(np.pi * u_tail) - 0.020 * (u_tail ** 1.85))[..., None] * e1_t[None, None]
    tail = (
        knot3[None, None]
        + lt[..., None] * ax_t[None, None]
        + (rt + wave_r)[..., None] * radv[:, None]
        + wave_t[..., None] * tang[:, None]
        + drape
    )
    # Natural wavy tousled sub-locks (keeps layered curling waves without splitting into a V-fork)
    tail = tail + (tail[fine_of] - tail) * ((0.22 + 0.24 * (u_tail ** 1.1))[..., None])
    tail = tail + (tail[lock_of] - tail) * ((0.06 * (u_tail ** 1.3))[..., None])

    # ---- 9. Resample to K=48 smooth points + anatomical per-point physics stiffness
    K = 48
    ui_lin = np.linspace(0.0, 1.0, K)
    pts = np.zeros((n_all, K, 3), dtype=np.float32)
    knot_frac = np.ones(n_all, dtype=np.float32)
    for i in range(n_all):
        n_s = int(steps[i]) + 1
        c = np.vstack([surf_3d[i, :n_s], tail[i]]) if kind[i] == 0 else surf_3d[i, :n_s]
        if len(c) < 2:
            c = np.vstack([c, c + np.array([0.0, 0.003, 0.0])])
        seg_l = np.linalg.norm(np.diff(c, axis=0), axis=1)
        s_cum = np.r_[0.0, np.cumsum(seg_l)]
        s_norm = s_cum / max(float(s_cum[-1]), 1e-9)
        if kind[i] == 0:
            knot_frac[i] = float(s_norm[min(n_s - 1, len(s_norm) - 1)])
        pts[i] = np.stack([np.interp(ui_lin, s_norm, c[:, j]) for j in range(3)], 1)

    for _ in range(2):
        pts[:, 1:-1] = 0.25 * pts[:, :-2] + 0.50 * pts[:, 1:-1] + 0.25 * pts[:, 2:]

    # Per-point physics stiffness: 1.0 on scalp (0 skull penetration in rain/wind!), free 0.76->0.08 on ponytail
    stiff = np.ones((n_all, K), dtype=np.float32)
    for i in range(n_all):
        if kind[i] == 0:
            kf = float(knot_frac[i])
            after = np.clip((ui_lin - kf) / max(1.0 - kf, 0.08), 0.0, 1.0)
            stiff[i] = np.where(ui_lin <= kf + 0.015, 1.0, 0.68 * ((1.0 - after) ** 1.55) + 0.08)
        elif kind[i] == 1:
            after = np.clip((ui_lin - 0.55) / 0.45, 0.0, 1.0)
            stiff[i] = np.where(ui_lin <= 0.55, 1.0, 1.0 - 0.35 * (after ** 1.5))
    stiff[:, 0] = 1.0

    # Micro-fiber organic waviness
    NC = 10
    ctrl = rng.normal(0.0, 1.0, (n_all, NC, 3)).astype(np.float32)
    ctrl[:, 0] = 0.0
    wm = np.zeros((K, NC), dtype=np.float32)
    x_c = ui_lin * (NC - 1)
    i0 = np.minimum(x_c.astype(int), NC - 2)
    wm[np.arange(K), i0] = 1.0 - (x_c - i0)
    wm[np.arange(K), i0 + 1] = x_c - i0
    amp_scale = np.where(kind == 1, 1.35, np.where(kind == 2, 0.55, np.where(kind == 3, 0.65, 1.0)))
    amp = (0.00006 + 0.00022 * ui_lin)[None] * amp_scale[:, None]
    pts += np.einsum('kc,ncj->nkj', wm, ctrl) * amp[..., None]

    # Strand radii: silky main fibers (0.042 mm), opaque gap-sealing interior under-layer (0.105 mm), soft baby hairs (0.026 mm)
    base_rad = np.where(kind == 3, 0.000105, np.where(kind == 2, 0.000026, 0.000042))
    rad = (base_rad * rng.uniform(0.84, 1.16, n_all)).astype(np.float32)

    # Dark brown wrapped leather cord around the ponytail tie (clean 360-deg wrapped tie)
    n_cord = 96
    cord_pts = np.zeros((n_cord, K, 3), dtype=np.float32)
    c_u = np.linspace(0.0, 1.0, K)
    r_cord_wrap = r_cinch * 1.03
    for ci in range(n_cord):
        z_off = -0.002 + (ci / max(n_cord - 1, 1)) * 0.010
        a0 = rng.uniform(0.0, 2.0 * np.pi)
        ang_c = a0 + c_u * (2.0 * np.pi)
        r_w = r_cord_wrap * (1.0 + 0.03 * np.sin(ci * 1.7)) + rng.normal(0.0, 0.00018)
        ring_v = np.cos(ang_c)[:, None] * (0.98 * e1_t)[None] + np.sin(ang_c)[:, None] * (1.04 * e2_t)[None]
        cord_pts[ci] = (knot3 + z_off * ax_t)[None] + r_w * ring_v

    pts = np.concatenate([pts, cord_pts], axis=0)
    rad = np.concatenate([rad, np.full(n_cord, 0.00048, dtype=np.float32)], axis=0)
    tint = np.concatenate([tint.astype(np.float32), np.full(n_cord, -0.82, dtype=np.float32)], axis=0)
    kind = np.concatenate([kind, np.full(n_cord, 2, dtype=kind.dtype)], axis=0)
    stiff = np.concatenate([stiff, np.ones((n_cord, K), dtype=np.float32)], axis=0)

    os.makedirs(out_dir, exist_ok=True)
    np.savez(
        os.path.join(out_dir, 'groom.npz'),
        pts=pts, rad=rad, tint=tint, kind=kind, stiff=stiff,
        cord=np.r_[knot3, ax_t, r_cinch, 0.001, 0.013],
    )

    p_m = pts[kind == 0]
    front_m = (p_m[:, 0, 1] < ey + 0.040) & (p_m[:, 0, 2] > ez + 0.035)
    d01 = _unit(p_m[front_m, 2] - p_m[front_m, 0])
    lengths = np.linalg.norm(np.diff(p_m, axis=1), axis=2).sum(1)
    print(
        f'GROOM_NATURAL_3D main={(kind==0).sum()} (+{(kind==1).sum()} wispy) under={(kind==3).sum()} '
        f'short={(kind==2).sum()}; len cm med={100*np.median(lengths):.1f}; '
        f'front root dir (|x|,y,z)=({np.abs(d01[:,0]).mean():.3f}, {d01[:,1].mean():+.3f}, {d01[:,2].mean():+.3f})'
    )


def _paint_dark_scalp(skin_in, skin_out, co, tri, tuv, tri_c, hairline_sdf, ear_tree):
    """Darken scalp interior of skin_game.png strictly >= 6 mm inside the hairline SDF (AAA root AO)."""
    img = np.asarray(Image.open(skin_in).convert('RGB'), dtype=np.float32)
    h, w = img.shape[:2]

    v_sdf = hairline_sdf(co[tri], with_noise=False)  # (T, 3)
    t_sdf = v_sdf.mean(1)
    if ear_tree is not None:
        # Tight 7 mm exclusion around ear pinna so ear skin stays clean while scalp crease right above ear gets root AO!
        d_ear_v = ear_tree.query(co[tri].reshape(-1, 3), workers=-1)[0].reshape(-1, 3)
        v_sdf = np.where(d_ear_v < 0.007, -0.02, v_sdf)
        t_sdf = np.where(d_ear_v.min(1) < 0.007, -0.02, t_sdf)

    scalp_w = _sstep(0.006, 0.022, t_sdf)
    active = np.nonzero(scalp_w > 0.002)[0]

    mw = 512
    mask_uv = np.zeros((mw, mw), dtype=np.float32)
    cnt_uv = np.zeros((mw, mw), dtype=np.float32)
    for ti in active:
        uv3 = tuv[ti]
        px = uv3[:, 0] * (mw - 1)
        py = (1.0 - uv3[:, 1]) * (mw - 1)
        x0 = max(int(np.floor(px.min())) - 1, 0)
        x1 = min(int(np.ceil(px.max())) + 1, mw - 1)
        y0 = max(int(np.floor(py.min())) - 1, 0)
        y1 = min(int(np.ceil(py.max())) + 1, mw - 1)
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        v0x, v0y = px[1] - px[0], py[1] - py[0]
        v1x, v1y = px[2] - px[0], py[2] - py[0]
        denom = v0x * v1y - v1x * v0y
        if abs(denom) < 1e-8:
            continue
        v2x, v2y = gx - px[0], gy - py[0]
        bu = (v2x * v1y - v1x * v2y) / denom
        bv = (v0x * v2y - v2x * v0y) / denom
        bw = 1.0 - bu - bv
        hit = (bu >= -0.02) & (bv >= -0.02) & (bw >= -0.02)
        if hit.any():
            vw = _sstep(0.006, 0.022, bw * v_sdf[ti, 0] + bu * v_sdf[ti, 1] + bv * v_sdf[ti, 2])
            mask_uv[gy[hit], gx[hit]] += vw[hit]
            cnt_uv[gy[hit], gx[hit]] += 1.0

    filled = cnt_uv > 0
    mask_uv[filled] /= cnt_uv[filled]
    mask_uv = ndimage.gaussian_filter(mask_uv, sigma=1.6)
    mask_full = np.asarray(
        Image.fromarray(np.clip(mask_uv * 255.0, 0, 255).astype(np.uint8)).resize((w, h), Image.BILINEAR),
        dtype=np.float32,
    ) / 255.0

    root_tone = np.array([34.0, 22.0, 13.0], dtype=np.float32)
    darkened = img * 0.28 + root_tone * 0.72
    out = img * (1.0 - mask_full[..., None]) + darkened * mask_full[..., None]
    os.makedirs(os.path.dirname(os.path.abspath(skin_out)), exist_ok=True)
    Image.fromarray(np.clip(np.round(out), 0, 255).astype(np.uint8)).save(skin_out)
    print(f'SCALP_AO painted {skin_out}: affected UV pixels={(mask_full > 0.1).mean()*100:.1f}%')


if __name__ == '__main__':
    main()
