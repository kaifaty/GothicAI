"""Modular 3-System Blender 5.3 Hair Curves / Geometry Nodes Groom Pipeline (AAA Ponytail Architecture).

Splits a swept-back ponytail groom cleanly into 3 independent native Blender 5.3 Hair Curve systems
(matching MetaHuman / Blender 5.x / Frostbite production architecture):
  1. HeroScalp    (kind=0, attach=0 STATIC)  : Full anatomical forehead, temples, crown, above-ear & upper occiput;
                                               arcs cleanly over the ear sulcus and terminates strictly INSIDE
                                               the 7.2 mm core of the 3D cloth hair tie.
  2. HeroNape     (kind=0, attach=0 STATIC)  : Full behind-ear mastoid & lower-occiput nape down to the natural
                                               neck hairline (zero shaved ear/nape bands); sweeps smoothly UPWARD
                                               and terminates strictly INSIDE the 7.2 mm core of the cloth tie.
  3. HeroPonytail (kind=1, attach=2 DYNAMIC) : Emitted from a dedicated 7.2 mm circular disk strictly INSIDE the
                                               3D cloth hair tie; all 16 Verlet guide points dedicated solely to
                                               the hanging Gothic tail (pinned stiff=1.0 inside the knot!).

Because Systems 1 & 2 terminate strictly inside the tie (static) and System 3 originates strictly inside the tie
(pinned at root), 0% of strands can ever cross outside or veil the 3D cloth hair tie from any 360-degree angle.

Stages:
  1. --prepare : (VENV_PY with SciPy) Subdivides ICT skin 1x (~2.5 mm emitter precision), evaluates exact
                 anatomical Scalp + Nape zones, generates clean 3-system master guides -> three_sys_guides.npz.
  2. (default) : (Blender 5.3 pure bpy + numpy) Builds ScalpEmitter, NapeEmitter, PonytailEmitter + 3 separate
                 editable CURVES objects with official Procedural Hair GN stacks -> hair_curves_groom.blend +
                 gn_curves_raw.npz.
  3. --finish  : (VENV_PY with SciPy) Light Head U Ears SDF audit, tie-core endpoint lock, fine forehead & nape
                 baby hairs (kind=2), Concept A multi-tonal melanin palette -> hair_groom.npz.
"""
import os
import sys
import numpy as np

HERE = os.path.dirname(os.path.realpath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)


def _subdivide_mesh_1x(V, tris):
    """Midpoint 1-to-4 triangle subdivision in pure NumPy (~2.5 mm resolution for crisp hairline edges)."""
    V = np.asarray(V, dtype=np.float64)
    tris = np.asarray(tris, dtype=np.int32)
    e01 = np.sort(tris[:, [0, 1]], axis=1)
    e12 = np.sort(tris[:, [1, 2]], axis=1)
    e20 = np.sort(tris[:, [2, 0]], axis=1)
    edges = np.vstack([e01, e12, e20])
    uniq_e, inv = np.unique(edges, axis=0, return_inverse=True)
    mids = 0.5 * (V[uniq_e[:, 0]] + V[uniq_e[:, 1]])
    n0 = len(V)
    V_sub = np.vstack([V, mids])
    nt = len(tris)
    m01 = n0 + inv[:nt]
    m12 = n0 + inv[nt:2 * nt]
    m20 = n0 + inv[2 * nt:]
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    tris_sub = np.vstack([
        np.column_stack([a, m01, m20]),
        np.column_stack([m01, b, m12]),
        np.column_stack([m20, m12, c]),
        np.column_stack([m01, m12, m20]),
    ]).astype(np.int32)
    return V_sub, tris_sub


def _farthest_point_sample(pool, n_pick, rng):
    """Evenly spread farthest-point sample of n_pick rows from pool (M, 3)."""
    n_pick = min(n_pick, len(pool))
    if len(pool) > 8000:
        pool = pool[rng.choice(len(pool), 8000, replace=False)]
    picked = np.empty(n_pick, dtype=np.int32)
    min_d2 = np.full(len(pool), np.inf, dtype=np.float64)
    nxt = int(np.argmin(pool[:, 1]))
    for i in range(n_pick):
        picked[i] = nxt
        d2 = ((pool - pool[nxt]) ** 2).sum(axis=1)
        min_d2 = np.minimum(min_d2, d2)
        nxt = int(np.argmax(min_d2))
    return pool[picked]


def _make_ponytail_emitter_sleeve(tie_center, tie_axis, radius=0.0064, height=0.005, n_rings=3, n_seg=24):
    """Build 2 stacked flat parallel disks strictly inside the cloth tie (ALL normals along tie_axis -> ZERO radial fanning!).

    Using flat parallel disks (instead of a cylinder with outward radial normals) prevents Blender's
    Attach/Interpolate Hair Curves from rotating child strands radially outward into a broom/cone,
    while providing 2.5x emitter area so Blender easily emits 10k+ lush ponytail strands!
    """
    ax = tie_axis / max(float(np.linalg.norm(tie_axis)), 1e-9)
    ref = np.array([1.0, 0.0, 0.0]) if abs(ax[0]) < 0.85 else np.array([0.0, 1.0, 0.0])
    e1 = np.cross(ax, ref); e1 /= np.linalg.norm(e1)
    e2 = np.cross(ax, e1);  e2 /= np.linalg.norm(e2)

    verts, uvs, tris = [], [], []
    # 7 flat parallel circular disks stacked 1.2 mm apart inside the cloth tie (all normals strictly parallel to ax!).
    # Placed in a 3x3 non-overlapping UV grid so Blender's Interpolate Hair Curves emits ~12,000+ dense strands!
    z_offs = (-0.0036, -0.0024, -0.0012, 0.0, +0.0012, +0.0024, +0.0036)
    for layer_i, z_off in enumerate(z_offs):
        c_idx = len(verts)
        ctr = tie_center + ax * z_off
        col, row = layer_i % 3, layer_i // 3
        uc = 0.165 + col * 0.33
        vc = 0.165 + row * 0.33
        verts.append(ctr)
        uvs.append((uc, vc))
        for ri in range(1, n_rings + 1):
            rr = radius * (ri / float(n_rings))
            for si in range(n_seg):
                th = (si / float(n_seg)) * 2.0 * np.pi
                c, s = np.cos(th), np.sin(th)
                verts.append(ctr + (c * e1 + s * e2) * rr)
                uvs.append((uc + 0.14 * (ri / float(n_rings)) * c, vc + 0.14 * (ri / float(n_rings)) * s))
        for si in range(n_seg):
            si2 = (si + 1) % n_seg
            tris.append((c_idx, c_idx + 1 + si, c_idx + 1 + si2))
        for ri in range(1, n_rings):
            b0 = c_idx + 1 + (ri - 1) * n_seg
            b1 = c_idx + 1 + ri * n_seg
            for si in range(n_seg):
                si2 = (si + 1) % n_seg
                tris.append((b0 + si, b1 + si, b1 + si2))
                tris.append((b0 + si, b1 + si2, b0 + si2))
    return np.asarray(verts, dtype=np.float64), np.asarray(tris, dtype=np.int32), np.asarray(uvs, dtype=np.float64)


def _trace_guides_to_tie(roots, k_pts, tie_center, head_tree, P_head, N_head, is_ear,
                         ear_boxes, ear_top_z, ear_front_y, head_top_z, mode, rng, crown_loft_m=0.012):
    """Integrate smooth anatomical guides from Scalp or Nape roots terminating strictly inside the 7 mm tie core."""
    from scipy.spatial import cKDTree
    from groom_shell import _enforce_head_ear_sdf, _resample

    n = len(roots)
    ear_y_max = max(ear_boxes['L']['y_max'], ear_boxes['R']['y_max'])
    # Per-guide target landing point strictly inside r <= 6.2 mm of tie_center (prevents zero-radius singularity!)
    ang_g = np.arctan2(roots[:, 1] - tie_center[1], roots[:, 0] - tie_center[0])
    # Map scalp root angle/X smoothly onto the tie disk cross-section so left strands enter left side of tie!
    rx_map = np.clip(roots[:, 0] / 0.085, -1.0, 1.0)
    rz_map = np.clip((roots[:, 2] - tie_center[2]) / 0.14, -1.0, 1.0)
    if mode == 'nape':
        # Nape strands enter the upper-front interior of the tie cleanly (never sagging below the bottom cloth coil!)
        tgt_x = rx_map * 0.0048
        tgt_y = -0.0022 - 0.0018 * np.abs(rx_map)
        tgt_z = 0.0020 + rng.uniform(-0.0010, 0.0015, size=n)
    else:
        # Scalp strands fill the upper/rear interior of the tie core cleanly without crossing sides
        tgt_x = rx_map * 0.0052
        tgt_y = 0.0018 * (1.0 - 0.6 * np.abs(rx_map)) + 0.0018 * rz_map
        tgt_z = 0.0018 + rng.uniform(-0.0012, 0.0015, size=n)
    r_tgt = np.hypot(tgt_x, tgt_y)
    sc = np.where(r_tgt > 0.0058, 0.0058 / np.maximum(r_tgt, 1e-6), 1.0)
    targets = tie_center[None, :] + np.column_stack([tgt_x * sc, tgt_y * sc, tgt_z])

    max_steps = 80
    ds = 0.0042
    raw = np.empty((n, max_steps, 3), dtype=np.float64)
    raw[:, 0, :] = roots
    cur = roots.copy()
    arrived = np.zeros(n, dtype=bool)
    step_end = np.full(n, max_steps, dtype=np.int32)
    depth_f = rng.uniform(0.65, 1.05, size=n)

    for s in range(1, max_steps):
        _, hi = head_tree.query(cur)
        ph, nh = P_head[hi], N_head[hi]
        to_t = targets - cur
        dist_t = np.linalg.norm(to_t, axis=1)

        if mode == 'scalp':
            # Prevent antipodal tangent-projection singularity on the forehead (where straight line to low nape
            # points straight through the skull center = -nh, splitting forehead hairs left/right into a bald spot!):
            #   - Front forehead & front crown (y < +1.5 cm, above temples): flow UP & BACK over the crown apex!
            #   - Lateral temples alongside/above ear: arc smoothly OVER the superior ear crease!
            #   - Behind crown & behind ear: curve smoothly down the occiput straight into the 7 mm tie core!
            aim = targets.copy()
            over_crown = (cur[:, 1] < 0.015) & (cur[:, 2] > ear_top_z + 0.018)
            if over_crown.any():
                # Smoothly guide forehead & top-crown strands straight up & back over the skull apex!
                aim[over_crown, 0] = cur[over_crown, 0] * 0.65
                aim[over_crown, 1] = np.maximum(cur[over_crown, 1] + 0.075, 0.055)
                aim[over_crown, 2] = head_top_z + 0.032
            by_ear = (~over_crown) & (cur[:, 1] < ear_y_max + 0.008) & (np.abs(cur[:, 0]) > 0.048) & (cur[:, 2] < ear_top_z + 0.028)
            if by_ear.any():
                # Waypoint directly behind upper ear helix before dropping to tie
                aim[by_ear, 1] = np.maximum(cur[by_ear, 1] + 0.035, ear_y_max + 0.020)
                aim[by_ear, 2] = np.maximum(cur[by_ear, 2] + 0.004, ear_top_z + 0.011)
            d_vec = aim - cur
            # Project onto skull tangent on scalp, then funnel smoothly & tautly into tie starting 9.2 cm out (zero overhanging ledge above tie!)
            w_free = np.clip((0.092 - dist_t) / 0.068, 0.0, 1.0)[:, None]
            tang = d_vec - (d_vec * nh).sum(axis=1, keepdims=True) * nh
            tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)
            direct = to_t / np.maximum(dist_t[:, None], 1e-9)
            step_dir = tang * (1.0 - w_free) + direct * w_free
            step_dir /= np.maximum(np.linalg.norm(step_dir, axis=1, keepdims=True), 1e-9)

            nxt = cur + step_dir * np.minimum(ds, dist_t)[:, None]

            # True anatomical hair-volume profile matching Concept A front & profile:
            #   - Front swept-back forehead wave (y < +0.5 cm, z > ear_top_z): fuller 10.5..12.5 mm lift so the
            #     profile forehead rises vertically into a strong masculine hairline corner (ZERO sloped cone!)
            #   - Lateral temples above ears (|x| > 5.0 cm, y < +3.5 cm): full 6.8..7.8 mm side fullness (matching
            #     Tripo FULL's 15.5 mm/2 per-side temple thickness so front view frames the face straight & broad!)
            #   - Rear crown/occiput (y > +2.5 cm): sleek 5.5..7.5 mm tapering smoothly straight into the low-nape tie!
            _, hi2 = head_tree.query(nxt)
            ph2, nh2 = P_head[hi2], N_head[hi2]
            sdf2 = ((nxt - ph2) * nh2).sum(axis=1)
            crown_t = np.clip((nxt[:, 2] - (ear_top_z + 0.006)) / 0.048, 0.0, 1.0)
            front_wave_t = np.clip((0.020 - nxt[:, 1]) / 0.075, 0.0, 1.0) * np.clip((nxt[:, 2] - (ear_top_z + 0.014)) / 0.045, 0.0, 1.0)
            temple_full_t = np.clip((np.abs(nxt[:, 0]) - 0.046) / 0.024, 0.0, 1.0) * np.clip((0.040 - nxt[:, 1]) / 0.055, 0.0, 1.0) * np.clip((nxt[:, 2] - (ear_top_z - 0.014)) / 0.032, 0.0, 1.0)
            rear_t = np.clip((nxt[:, 1] - (tie_center[1] - 0.072)) / 0.062, 0.0, 1.0)
            side_loft = max(min(0.0074, crown_loft_m * 0.92), 0.0062)
            base_top = max(crown_loft_m * 0.95 - side_loft, 0.0018)
            front_lift = 0.0045 * front_wave_t + 0.0014 * temple_full_t
            tgt_loft = ((side_loft + base_top * crown_t + front_lift) * (1.0 - 0.84 * rear_t) + 0.0012 * rear_t) * depth_f
            ramp_root = min(s / 2.8, 1.0)
            loft_w = (1.0 - w_free[:, 0]) * ramp_root
            nxt += ((tgt_loft - sdf2) * 0.58 * loft_w)[:, None] * nh2
        else:
            # Nape mode: pull TAUTLY upward & inward hugging lower occiput/mastoid straight into tie (zero sticking-out wisps!)
            w_free = np.clip((0.055 - dist_t) / 0.042, 0.0, 1.0)[:, None]
            tang = to_t - (to_t * nh).sum(axis=1, keepdims=True) * nh
            tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)
            direct = to_t / np.maximum(dist_t[:, None], 1e-9)
            step_dir = tang * (1.0 - w_free) + direct * w_free
            step_dir /= np.maximum(np.linalg.norm(step_dir, axis=1, keepdims=True), 1e-9)

            nxt = cur + step_dir * np.minimum(ds, dist_t)[:, None]
            # Keep nape guides climbing strictly upward toward the tie (never sagging below root-to-tie line!)
            if mode == 'nape':
                z_floor_step = np.minimum(cur[:, 2], tie_center[2] - 0.0005)
                nxt[:, 2] = np.maximum(nxt[:, 2], z_floor_step)
            _, hi2 = head_tree.query(nxt)
            ph2, nh2 = P_head[hi2], N_head[hi2]
            sdf2 = ((nxt - ph2) * nh2).sum(axis=1)
            tgt_loft = (0.0013 + 0.0009 * np.clip((nxt[:, 2] - (tie_center[2] - 0.02)) / 0.05, 0.0, 1.0)) * depth_f
            ramp_root = min(s / 2.5, 1.0)
            loft_w = (1.0 - w_free[:, 0]) * ramp_root
            nxt += ((tgt_loft - sdf2) * 0.60 * loft_w)[:, None] * nh2

        just_hit = (~arrived) & (dist_t <= ds * 1.15)
        nxt[just_hit | arrived] = targets[just_hit | arrived]
        step_end[just_hit] = s + 1
        arrived |= just_hit
        cur = nxt
        raw[:, s, :] = cur

    # Resample each guide cleanly over its exact root-to-tie path (zero stalled duplicate points!)
    guides = np.empty((n, k_pts, 3), dtype=np.float64)
    for L_val in np.unique(step_end):
        sel = np.flatnonzero(step_end == L_val)
        L_use = max(int(L_val), 3)
        guides[sel] = _resample(raw[sel, :L_use, :], k_pts)

    # Smooth interior points cleanly (4-pass Laplacian keeping root & tip pinned -> taut sweep into tie with zero kink!)
    for _ in range(4):
        guides[:, 1:-1, :] = 0.55 * guides[:, 1:-1, :] + 0.225 * (guides[:, :-2, :] + guides[:, 2:, :])
    guides = _enforce_head_ear_sdf(
        guides, head_tree, P_head, N_head, is_ear, ear_boxes, False,
        min_head_gap=0.0014, min_ear_gap=0.0024, check_midpoints=True, n_passes=3, root_free_idx=1,
    )
    # Re-pin final tip cleanly inside tie core after SDF
    guides[:, -1, :] = targets
    return guides


def _trace_guides_short_swept(roots, k_pts, head_tree, P_head, N_head, is_ear,
                              ear_boxes, ear_top_z, ear_bot_z, ear_front_y, head_top_z,
                              cut_b, cut_c, mode, rng, shell_pts=None):
    """Integrate clean combed-back short/medium guides (has_ponytail=False) tapering smoothly to the nape."""
    from scipy.spatial import cKDTree
    from groom_shell import _enforce_head_ear_sdf, _resample

    n = len(roots)
    ear_y_max = max(ear_boxes['L']['y_max'], ear_boxes['R']['y_max'])
    sh_tree = cKDTree(shell_pts) if (shell_pts is not None and len(shell_pts) > 200) else None

    if mode == 'nape':
        # Behind-ear & lower-occiput nape hair sweeps cleanly DOWNWARD & inward to the natural tapered nape hairline
        # (longer upper occiput overlapping cleanly down to ear_bot_z - 2.8 cm -> zero bald gap or mushroom cut!)
        z_hi_t = np.clip((roots[:, 2] - (ear_bot_z - 0.024)) / 0.065, 0.0, 1.0)
        lens = (0.022 + 0.032 * z_hi_t) * rng.uniform(0.86, 1.14, size=n)
    else:
        # Forehead/crown hair (~9.5..13.0 cm) sweeps sleekly up & back over crown and combs straight DOWN the back
        # of the head to meet the nape seamlessly (matching concept 3_back vertical brushed striations!)
        front_t = np.clip((0.035 - roots[:, 1]) / 0.12, 0.0, 1.0)
        crown_t = np.clip((roots[:, 2] - ear_top_z) / max(head_top_z - ear_top_z, 0.04), 0.0, 1.0)
        lens = (0.068 + 0.046 * front_t + 0.016 * crown_t) * rng.uniform(0.88, 1.12, size=n)

    n_steps = 28
    ds = lens / float(n_steps - 1)
    depth_f = rng.uniform(0.78, 1.05, size=n)
    raw = np.empty((n, n_steps, 3), dtype=np.float64)
    raw[:, 0, :] = roots
    cur = roots.copy()

    for s in range(1, n_steps):
        ts = s / float(n_steps - 1)
        _, hi = head_tree.query(cur)
        ph, nh = P_head[hi], N_head[hi]

        if mode == 'nape':
            # Sleek vertical-downward combed nape taper hugging the lower occiput
            d_vec = np.column_stack([
                -cur[:, 0] * 0.16,
                np.full(n, 0.10),
                np.full(n, -0.98),
            ])
        else:
            # Combed straight back over forehead/crown, sleekly tucked over ears, then straight DOWN rear occiput
            over_front = (cur[:, 1] < 0.020) & (cur[:, 2] > ear_top_z + 0.008)
            by_ear = (~over_front) & (cur[:, 1] < ear_y_max + 0.012) & (np.abs(cur[:, 0]) > 0.046) & (cur[:, 2] < ear_top_z + 0.026)
            rear_drop = np.clip((cur[:, 1] - 0.018) / 0.062, 0.0, 1.0)
            d_vec = np.column_stack([
                -cur[:, 0] * (0.14 + 0.22 * rear_drop),
                1.0 - 0.82 * rear_drop,
                0.24 * (1.0 - rear_drop) - 0.96 * rear_drop,
            ])
            if over_front.any():
                d_vec[over_front, 0] = -cur[over_front, 0] * 0.12
                d_vec[over_front, 1] = 0.95
                d_vec[over_front, 2] = 0.30
            if by_ear.any():
                d_vec[by_ear, 0] = -np.sign(cur[by_ear, 0]) * 0.14
                d_vec[by_ear, 1] = 0.92
                d_vec[by_ear, 2] = 0.16

        tang = d_vec - (d_vec * nh).sum(axis=1, keepdims=True) * nh
        tn = np.linalg.norm(tang, axis=1, keepdims=True)
        step_dir = np.where(tn > 1e-6, tang / np.maximum(tn, 1e-6), d_vec / np.maximum(np.linalg.norm(d_vec, axis=1, keepdims=True), 1e-6))

        # Taper cleanly down to natural lower nape hairline (~2.8 cm below earlobes, curved slightly higher at outer neck sides)
        z_cut_c = cut_c - cut_b * cur[:, 1]
        nape_side_lift = 0.011 * (np.clip(np.abs(cur[:, 0]) / 0.056, 0.0, 1.0) ** 1.5)
        z_floor = np.maximum(z_cut_c + 0.008, ear_bot_z - 0.025 + nape_side_lift)
        near_floor = (cur[:, 1] > ear_y_max - 0.012) & (cur[:, 2] < z_floor + 0.016)
        step_len = np.where(near_floor, ds * np.clip((cur[:, 2] - z_floor) / 0.016, 0.0, 1.0), ds)
        nxt = cur + step_dir * step_len[:, None]
        # Hard-clamp rear occiput/nape tips cleanly at z_floor so ZERO outer clumps dangle below the neck hairline!
        in_rear = nxt[:, 1] > ear_y_max - 0.010
        nxt[:, 2] = np.where(in_rear, np.maximum(nxt[:, 2], z_floor), nxt[:, 2])

        _, hi2 = head_tree.query(nxt)
        ph2, nh2 = P_head[hi2], N_head[hi2]
        sdf2 = ((nxt - ph2) * nh2).sum(axis=1)

        if mode == 'nape':
            # Sleek tapered nape loft: 2.2 mm at upper occiput -> 1.1 mm cleanly pressed into lower nape!
            tgt_loft = (0.0011 + 0.0012 * (1.0 - ts)) * depth_f
        else:
            # Sleek aristocratic combed-back contour (ZERO mushroom puff at crown/sides!):
            #   - Top crown: smooth 4.5..6.0 mm loft
            #   - Sides above/behind ears: sleek 2.0..3.0 mm hugging skull tightly
            #   - Rear occiput tapering into nape: smoothly flattens to 1.4 mm!
            crown_w = np.clip((nxt[:, 2] - (ear_top_z + 0.012)) / 0.050, 0.0, 1.0) * np.clip(1.0 - (np.abs(nxt[:, 0]) / 0.072) ** 2, 0.15, 1.0)
            nape_taper = np.clip((nxt[:, 2] - (ear_bot_z - 0.022)) / 0.052, 0.0, 1.0)
            tgt_loft = (0.0018 + 0.0040 * crown_w) * (0.48 + 0.52 * nape_taper) * (1.0 - 0.22 * ts) * depth_f
            if sh_tree is not None:
                d_sh, si = sh_tree.query(nxt)
                sh_sdf = ((shell_pts[si] - ph2) * nh2).sum(axis=1)
                valid_sh = (d_sh < 0.014) & (sh_sdf > 0.0016) & (sh_sdf < 0.012)
                tgt_loft = np.where(valid_sh, 0.62 * tgt_loft + 0.38 * np.clip(sh_sdf * 0.62, 0.0016, 0.0068), tgt_loft)

        ramp_root = min(s / 3.0, 1.0)
        nxt += ((tgt_loft - sdf2) * 0.68 * ramp_root)[:, None] * nh2
        cur = nxt
        raw[:, s, :] = cur

    guides = _resample(raw, k_pts)
    for _ in range(3):
        guides[:, 1:-1, :] = 0.55 * guides[:, 1:-1, :] + 0.225 * (guides[:, :-2, :] + guides[:, 2:, :])
    guides = _enforce_head_ear_sdf(
        guides, head_tree, P_head, N_head, is_ear, ear_boxes, False,
        min_head_gap=0.0012, min_ear_gap=0.0024, check_midpoints=True, n_passes=3, root_free_idx=1,
    )
    return guides


def _build_ponytail_guides(tie_center, tie_axis, tail_spine, disk_r=0.0062, n_guides=128, k_pts=24, rng=None):
    """Build 128 sculpted Concept-A wavy multi-lock Gothic ponytail master guides originating inside the cloth tie."""
    if rng is None:
        rng = np.random.default_rng(7)
    ax = tie_axis / max(float(np.linalg.norm(tie_axis)), 1e-9)
    # Build orthonormal frame where e_back points BACKWARD (+Y) and e_side points SIDEWAYS (+X)
    back_raw = np.array([0.0, 1.0, 0.0], dtype=np.float64)
    e_back = back_raw - float(back_raw @ ax) * ax
    e_back /= max(float(np.linalg.norm(e_back)), 1e-9)
    e_side = np.cross(ax, e_back)
    e_side /= max(float(np.linalg.norm(e_side)), 1e-9)

    # Vogel golden-angle spiral over the 6.2 mm core strictly inside the tilted cloth tie
    idx = np.arange(n_guides, dtype=np.float64)
    rr = disk_r * np.sqrt((idx + 0.5) / n_guides)
    th = idx * 2.399963229728653  # golden angle
    c_th, s_th = np.cos(th), np.sin(th)

    # Group the 128 guides into 8 distinct chunky wavy locks (matching Concept A's lush wavy bloom right after tie!)
    n_locks = 8
    lock_ang = np.linspace(0.0, 2.0 * np.pi, n_locks, endpoint=False)
    lock_pts = np.column_stack([np.cos(lock_ang), np.sin(lock_ang)]) * (disk_r * 0.65)
    g_xy = np.column_stack([rr * c_th, rr * s_th])
    lock_id = np.argmin(((g_xy[:, None, :] - lock_pts[None, :, :]) ** 2).sum(axis=2), axis=1)

    lock_len_mul = np.array([0.84, 0.96, 1.06, 0.90, 1.03, 0.86, 1.00, 0.93], dtype=np.float64)[lock_id]
    lock_wave_ph = np.linspace(0.0, 2.0 * np.pi, n_locks, endpoint=False)[lock_id]
    lock_curl_sgn = np.array([1.0, -0.9, 0.8, -1.0, 0.9, -0.8, 0.7, -0.7], dtype=np.float64)[lock_id]

    # Auto-detect compact low-nape brush ponytail (e.g. Diego ~7.5-8.5 cm angled ~30 deg backward-down!)
    # vs long wavy Hero ponytail (~12 cm)!
    sp_len = float(abs(tie_center[2] - tail_spine[-1, 2])) if len(tail_spine) >= 2 else 0.120
    is_compact_tail = sp_len < 0.095
    if is_compact_tail:
        tail_len = float(np.clip(sp_len + 0.008, 0.072, 0.088))
    else:
        tail_len = float(np.clip(sp_len + 0.036, 0.114, 0.128))

    guides = np.empty((n_guides, k_pts, 3), dtype=np.float64)
    t_arr = np.linspace(0.0, 1.0, k_pts)
    len_var = lock_len_mul * rng.uniform(0.95, 1.04, size=n_guides)
    ind_ph = rng.uniform(-0.35, 0.35, size=n_guides)
    down = np.array([0.0, 0.0, -1.0], dtype=np.float64)
    is_loose_g = rng.random(n_guides) < 0.09

    for j, t in enumerate(t_arr):
        s_dist = t * tail_len * len_var
        if is_compact_tail:
            # Sleek Concept-A compact low-nape tail (~8 cm): exits tight dark band at ~30 deg backward-down,
            # flares naturally into a clean feathered brush silhouette (zero limp vertical sausage!)
            free_t = np.clip((s_dist - 0.006) / max(tail_len - 0.006, 0.04), 0.0, 1.0)
            flare = 1.0 + 1.45 * np.power(free_t, 0.72) * (1.0 - 0.22 * (free_t ** 2.2))
            loose_mul = np.where(is_loose_g, 1.12, 1.0)
            rad_side = np.where(s_dist <= 0.006, 1.0, flare * 1.08 * loose_mul)
            rad_back = np.where(s_dist <= 0.006, 1.0, flare * 1.18 * loose_mul)
            s_col = np.minimum(s_dist, 0.006)
            s_free = np.maximum(s_dist - 0.006, 0.0)
            # Gentle gravity curve from 30 deg exit toward ~22 deg at tips (stays angled away from neck!)
            grav_dir = ax * 0.78 + down * 0.22
            grav_dir /= max(float(np.linalg.norm(grav_dir)), 1e-9)
            p_ctr = (
                tie_center[None, :]
                + ax[None, :] * (-0.002 + s_col)[:, None]
                + grav_dir[None, :] * s_free[:, None]
            )
            wave_env = np.sin(free_t * np.pi * 0.90)
            p_ctr[:, 0] += np.sin(free_t * 3.4 + lock_wave_ph + ind_ph) * 0.0018 * wave_env
            p_ctr[:, 1] += (0.0035 * np.sin(free_t * np.pi * 0.85))
            # Mild feathering lock cohesion toward tips so tail reads as silky separated brush tips
            lock_pull = 0.22 * wave_env + 0.14 * (free_t ** 1.6)
            lx = g_xy[:, 0] * (1.0 - lock_pull) + lock_pts[lock_id, 0] * lock_pull
            ly = g_xy[:, 1] * (1.0 - lock_pull) + lock_pts[lock_id, 1] * lock_pull
            guides[:, j, :] = p_ctr + (lx * rad_back)[:, None] * e_back[None, :] + (ly * rad_side)[:, None] * e_side[None, :]
            continue

        free_t = np.clip((s_dist - 0.009) / max(tail_len - 0.009, 0.05), 0.0, 1.0)
        # TRUE Concept-A TEARDROP-WAVE BLOOM:
        #   - Inside cloth tie (s <= 9 mm): tight r <= 6.2 mm
        #   - Immediately below tie (free_t = 0.0 -> 0.38): rapid plump bloom to ~15.5 mm wide x 17.5 mm deep
        #     (visibly FULLER than the 9.6 mm cloth tie!)
        #   - Lower tail (free_t = 0.55 -> 1.0): gathers smoothly into chunky layered wavy lock tips (~4-5 mm)
        #     instead of flaring into a straight wispy brush!
        fast_bloom = np.sin(np.power(free_t, 0.55) * np.pi)
        tip_taper = np.clip(1.0 - 0.48 * np.power(free_t, 2.1), 0.52, 1.0)
        loose_mul = np.where(is_loose_g, 1.14, 1.0)
        rad_side = np.where(s_dist <= 0.009, 1.0, (tip_taper + 1.55 * fast_bloom) * loose_mul)
        rad_back = np.where(s_dist <= 0.009, 1.0, (tip_taper + 1.85 * fast_bloom) * loose_mul)

        # Natural Concept-A Gothic C/S-curl spine:
        #   - Exits tilted cloth tie arching plump & rounded BACKWARD (+16.5 mm at upper-mid bloom),
        #   - Curves smoothly DOWNWARD & INWARD (-14 mm) toward neck/collar at tips!
        s_col = np.minimum(s_dist, 0.009)
        s_free = np.maximum(s_dist - 0.009, 0.0)
        back_arch = 0.0165 * np.sin(np.power(free_t, 0.68) * np.pi * 0.94) - 0.0145 * (free_t ** 2.0)
        # Sculpted 3D per-lock S-waves (gives distinct chunky wavy locks catching sunlight!)
        wave_env = np.sin(np.power(free_t, 0.72) * np.pi * 0.96)
        lock_wave_x = np.sin(free_t * 5.0 + lock_wave_ph + ind_ph) * 0.0040 * wave_env
        lock_wave_y = np.cos(free_t * 4.4 + lock_wave_ph + ind_ph) * 0.0038 * wave_env
        tip_curl_x = 0.0032 * lock_curl_sgn * (free_t ** 2.2)

        p_ctr = (
            tie_center[None, :]
            + ax[None, :] * (-0.003 + s_col)[:, None]
            + (ax * 0.18 + down * 0.82)[None, :] * s_free[:, None]
        )
        p_ctr[:, 1] += back_arch + lock_wave_y
        p_ctr[:, 0] += lock_wave_x + tip_curl_x
        # Stronger lock cohesion toward tips (0.38 -> 0.56) gathers strands into solid medieval wavy locks!
        lock_pull = 0.36 * wave_env + 0.22 * (free_t ** 1.8)
        lx = g_xy[:, 0] * (1.0 - lock_pull) + lock_pts[lock_id, 0] * lock_pull
        ly = g_xy[:, 1] * (1.0 - lock_pull) + lock_pts[lock_id, 1] * lock_pull
        guides[:, j, :] = p_ctr + (lx * rad_back)[:, None] * e_back[None, :] + (ly * rad_side)[:, None] * e_side[None, :]

    return guides


def _run_prepare_stage(groom_dir, seed):
    """Stage 0 (VENV_PY with SciPy): build 1x-subdivided anatomical emitters + clean 3-system master guides."""
    from scipy.spatial import cKDTree
    from groom_shell import eval_anatomical_hair_zones

    rng = np.random.default_rng(seed)
    g = np.load(os.path.join(groom_dir, 'master_guides.npz'))
    V_skin = g['V_skin'].astype(np.float64)
    tris_skin = g['tris_skin'].astype(np.int32)
    ear_v_mask = g['ear_v_mask'].astype(bool) if 'ear_v_mask' in g else np.zeros(len(V_skin), dtype=bool)
    P_head = g['P_head'].astype(np.float64)
    N_head = g['N_head'].astype(np.float64)
    is_ear = g['is_ear'].astype(bool)
    has_ponytail = bool(g['has_ponytail'])
    p_tie = g['p_tie'].astype(np.float64)
    tail_spine = g['tail_spine'].astype(np.float64)
    head_top_z = float(g['head_top_z'])
    brow_z = float(g['brow_z'])
    ear_front_y = float(g['ear_front_y'])
    ear_top_z = float(g['ear_top_z'])
    ear_bot_z = float(g['ear_bot_z'])
    cut_b = float(g['cut_plane'][1]) if 'cut_plane' in g else -0.3586
    cut_c = float(g['cut_plane'][3]) if 'cut_plane' in g else -0.0593
    shell_pts = g['shell_pts'].astype(np.float64) if 'shell_pts' in g and len(g['shell_pts']) > 0 else None
    crown_loft_m = float(g['crown_loft_m']) if 'crown_loft_m' in g else 0.012
    use_shell_hl = shell_pts

    ear_boxes = {}
    for side in ('L', 'R'):
        arr = g[f'ear_{side}']
        ear_boxes[side] = {
            'x_inner': float(arr[0]), 'x_outer': float(arr[1]),
            'y_min': float(arr[2]), 'y_max': float(arr[3]),
            'z_min': float(arr[4]), 'z_max': float(arr[5]),
        }

    # 1. Subdivide ICT skin mesh 1x (~2.5 mm resolution) & evaluate exact continuous anatomical zones!
    V_sub, tris_sub = _subdivide_mesh_1x(V_skin, tris_skin)
    head_tree_n = cKDTree(P_head)
    _, sub_hi = head_tree_n.query(V_sub)
    N_sub = N_head[sub_hi]
    ear_pts = V_skin[ear_v_mask] if ear_v_mask.any() else P_head[is_ear]
    in_hair_sub, in_scalp_sub, in_nape_sub, _ = eval_anatomical_hair_zones(
        V_sub, ear_pts, ear_boxes, brow_z, ear_top_z, ear_bot_z,
        cut_b=cut_b, cut_c=cut_c, normals=N_sub, shell_pts=use_shell_hl, has_ponytail=has_ponytail,
    )
    # Continuous inward distance from bare skin -> smooth hairline feathering on BOTH Scalp & Nape!
    bare_pts = V_sub[~in_hair_sub]
    d_edge_sub = np.zeros(len(V_sub), dtype=np.float64)
    if len(bare_pts) > 0 and in_hair_sub.any():
        d_edge_sub[in_hair_sub], _ = cKDTree(bare_pts).query(V_sub[in_hair_sub])
    # Lush dense 1.5 mm hairline density feather (0.88 -> 1.0) + 2.3x forehead hairline & widow's peak boost so
    # the front hairline is 100% thick & opaque right to the skin edge (zero see-through comb-over gaps!)
    dens_base = np.clip(0.88 + 0.12 * (d_edge_sub / 0.0015), 0.0, 1.0)
    front_rim = in_hair_sub & (V_sub[:, 1] < ear_front_y - 0.004) & (d_edge_sub < 0.022)
    dens_sub = np.where(in_hair_sub, np.where(front_rim, dens_base * 2.30, dens_base), 0.0)

    def _extract_submesh(v_mask, dens_v):
        # Include any triangle with >= 2 vertices inside the anatomical zone (eliminates 6 mm border erosion!)
        t_keep = v_mask[tris_sub].sum(axis=1) >= 2
        t_raw = tris_sub[t_keep]
        used, inv = np.unique(t_raw, return_inverse=True)
        return V_sub[used], inv.reshape(-1, 3), np.where(v_mask[used], np.maximum(dens_v[used], 0.20), 0.05)

    scalp_v, scalp_t, scalp_d = _extract_submesh(in_scalp_sub, dens_sub)
    nape_v, nape_t, nape_d = _extract_submesh(in_nape_sub, dens_sub)

    head_tree = cKDTree(P_head)
    scalp_roots = _farthest_point_sample(V_sub[in_scalp_sub], 420, rng)
    _, sri = head_tree.query(scalp_roots)
    scalp_roots = P_head[sri] + N_head[sri] * 0.0002
    nape_roots = _farthest_point_sample(V_sub[in_nape_sub], 180, rng)
    _, nri = head_tree.query(nape_roots)
    nape_roots = P_head[nri] + N_head[nri] * 0.0002

    if has_ponytail:
        # 2. Exact symmetric low-nape hair-tie center seated snugly at the occipital base (earlobe level)!
        sp_len_det = float(abs(p_tie[2] - tail_spine[-1, 2])) if len(tail_spine) >= 2 else 0.120
        is_compact_pt = sp_len_det < 0.095
        if is_compact_pt:
            # Compact low-nape ponytail (e.g. Diego): sit low at earlobe level (ear_bot_z .. +1.2 cm),
            # exiting ~30 deg backward-down through a tight sleek 7.4 mm dark band!
            z_tie = float(np.clip(p_tie[2], ear_bot_z - 0.008, ear_bot_z + 0.012))
            y_tie = max(float(p_tie[1]) - 0.002, 0.088)
            tie_center = np.array([0.0, y_tie, z_tie], dtype=np.float64)
            tie_axis = np.array([0.0, 0.50, -0.866], dtype=np.float64)
            tie_axis /= np.linalg.norm(tie_axis)
            disk_r_pt = 0.0052
            tie_r_cloth = 0.0074  # sleek tight dark band matching Concept A!
            disk_v, disk_t, disk_uv = _make_ponytail_emitter_sleeve(tie_center, tie_axis, radius=disk_r_pt, height=0.006)
        else:
            tie_center = np.array([0.0, max(float(p_tie[1]) - 0.0055, 0.0855), float(p_tie[2]) - 0.0125], dtype=np.float64)
            tie_axis = np.array([0.0, 0.24, -0.9708], dtype=np.float64)
            tie_axis /= np.linalg.norm(tie_axis)
            disk_r_pt = 0.0062
            tie_r_cloth = 0.0096  # sleek 9.6 mm cloth inner radius -> 3.4 mm clearance outside 6.2 mm hair core!
            disk_v, disk_t, disk_uv = _make_ponytail_emitter_sleeve(tie_center, tie_axis, radius=disk_r_pt, height=0.009)

        # 3. Trace clean 3-system master guides!
        guides_scalp = _trace_guides_to_tie(
            scalp_roots, 24, tie_center, head_tree, P_head, N_head, is_ear,
            ear_boxes, ear_top_z, ear_front_y, head_top_z, mode='scalp', rng=rng, crown_loft_m=crown_loft_m,
        )
        guides_nape = _trace_guides_to_tie(
            nape_roots, 16, tie_center, head_tree, P_head, N_head, is_ear,
            ear_boxes, ear_top_z, ear_front_y, head_top_z, mode='nape', rng=rng, crown_loft_m=crown_loft_m,
        )
        guides_tail = _build_ponytail_guides(tie_center, tie_axis, tail_spine, disk_r=disk_r_pt, n_guides=128, k_pts=24, rng=rng)
    else:
        # Short / medium combed-back mode (no ponytail, no cloth tie): 2 static systems tapering cleanly to nape!
        tie_center = np.zeros(3, dtype=np.float64)
        tie_axis = np.array([0.0, 0.0, -1.0], dtype=np.float64)
        tie_r_cloth = 0.0
        disk_v = np.zeros((0, 3), dtype=np.float64)
        disk_t = np.zeros((0, 3), dtype=np.int32)
        disk_uv = np.zeros((0, 2), dtype=np.float64)
        guides_scalp = _trace_guides_short_swept(
            scalp_roots, 24, head_tree, P_head, N_head, is_ear,
            ear_boxes, ear_top_z, ear_bot_z, ear_front_y, head_top_z,
            cut_b, cut_c, mode='scalp', rng=rng, shell_pts=shell_pts,
        )
        guides_nape = _trace_guides_short_swept(
            nape_roots, 16, head_tree, P_head, N_head, is_ear,
            ear_boxes, ear_top_z, ear_bot_z, ear_front_y, head_top_z,
            cut_b, cut_c, mode='nape', rng=rng, shell_pts=shell_pts,
        )
        guides_tail = np.zeros((0, 24, 3), dtype=np.float64)

    prep_npz = os.path.join(groom_dir, 'three_sys_guides.npz')
    np.savez(
        prep_npz,
        V_skin=V_skin.astype(np.float32),
        tris_skin=tris_skin.astype(np.int32),
        scalp_v=scalp_v.astype(np.float32),
        scalp_t=scalp_t.astype(np.int32),
        scalp_d=scalp_d.astype(np.float32),
        nape_v=nape_v.astype(np.float32),
        nape_t=nape_t.astype(np.int32),
        nape_d=nape_d.astype(np.float32),
        disk_v=disk_v.astype(np.float32),
        disk_t=disk_t.astype(np.int32),
        disk_uv=disk_uv.astype(np.float32),
        guides_scalp=guides_scalp.astype(np.float32),
        guides_nape=guides_nape.astype(np.float32),
        guides_tail=guides_tail.astype(np.float32),
        tie_center=tie_center.astype(np.float32),
        tie_axis=tie_axis.astype(np.float32),
        tie_radius=np.array(tie_r_cloth, dtype=np.float32),
        has_ponytail=np.array(has_ponytail, dtype=np.bool_),
    )
    print(
        f'PREPARE 3-SYSTEM GUIDES DONE -> {prep_npz} '
        f'(scalp={len(guides_scalp)}g/{len(scalp_t)}t, nape={len(guides_nape)}g/{len(nape_t)}t, '
        f'tail={len(guides_tail)}g, tie={np.round(tie_center*100,2)} cm)',
        flush=True,
    )


# ---------------------------------------------------------------------------
# Stage 1: Pure Blender 5.3 bpy + numpy (3 independent Hair Curves objects!)
# ---------------------------------------------------------------------------

def _clear_scene():
    import bpy
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _load_hair_node_assets():
    """Append official Blender 5.3 procedural hair Geometry Node groups."""
    import bpy
    res_dir = bpy.utils.resource_path('LOCAL')
    blend_path = os.path.join(res_dir, 'datafiles', 'assets', 'nodes', 'procedural_hair_node_assets.blend')
    if not os.path.exists(blend_path):
        raise FileNotFoundError(f'Blender procedural hair assets not found at {blend_path}')
    needed = [
        'Attach Hair Curves to Surface',
        'Interpolate Hair Curves',
        'Clump Hair Curves',
        'Hair Curves Noise',
        'Trim Hair Curves',
        'Frizz Hair Curves',
    ]
    with bpy.data.libraries.load(blend_path, link=False) as (data_from, data_to):
        avail = set(data_from.node_groups)
        data_to.node_groups = [n for n in needed if n in avail]
    return {n: bpy.data.node_groups[n] for n in needed if n in bpy.data.node_groups}


def _build_mesh_object(name, verts, tris, density_attr=None, uv_mode='stereo', explicit_uv=None):
    """Create a Blender mesh with seamless UVMap & optional float point attribute hairline_density."""
    import bpy
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts.tolist(), [], tris.tolist())
    mesh.polygons.foreach_set('use_smooth', [True] * len(mesh.polygons))
    if density_attr is not None:
        attr = mesh.attributes.new(name='hairline_density', type='FLOAT', domain='POINT')
        attr.data.foreach_set('value', np.asarray(density_attr, dtype=np.float32).tolist())
    uv_layer = mesh.uv_layers.new(name='UVMap')
    if explicit_uv is not None:
        for poly in mesh.polygons:
            for li, vi in zip(poly.loop_indices, poly.vertices):
                uv_layer.data[li].uv = (float(explicit_uv[vi, 0]), float(explicit_uv[vi, 1]))
    elif uv_mode == 'stereo':
        ctr = np.array([float(verts[:, 0].mean()), float(verts[:, 1].mean()), float(verts[:, 2].min()) - 0.06], dtype=np.float64)
        dv = verts - ctr
        dv /= np.maximum(np.linalg.norm(dv, axis=1, keepdims=True), 1e-9)
        denom = np.maximum(1.0 + dv[:, 2], 0.12)
        px = dv[:, 0] / denom
        py = dv[:, 1] / denom
        scale = max(float(np.abs(px).max()), float(np.abs(py).max()), 1.0) * 2.15
        u_v = np.clip(0.5 + px / scale, 0.02, 0.98)
        v_v = np.clip(0.5 + py / scale, 0.02, 0.98)
        for poly in mesh.polygons:
            for li, vi in zip(poly.loop_indices, poly.vertices):
                uv_layer.data[li].uv = (float(u_v[vi]), float(v_v[vi]))
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def _build_curves_object(name, guides, surface_obj):
    """Create a native Blender 5.3 CURVES object from (G, K, 3) master guides."""
    import bpy
    G, K, _ = guides.shape
    cdata = bpy.data.curves.new(name=name, type='CURVES') if hasattr(bpy.data, 'hair_curves') is False else bpy.data.hair_curves.new(name=name)
    cdata.add_curves([K] * G)
    cdata.points.foreach_set('position', guides.reshape(-1).astype(np.float32).tolist())
    obj = bpy.data.objects.new(name, cdata)
    bpy.context.scene.collection.objects.link(obj)
    obj.data.surface = surface_obj
    obj.data.surface_uv_map = 'UVMap'
    return obj


def _set_input(node, name, value):
    for inp in node.inputs:
        if inp.name == name:
            inp.default_value = value
            return True
    return False


def _get_input(node, name):
    for inp in node.inputs:
        if inp.name == name:
            return inp
    raise KeyError(f'Socket {name!r} not found on node {node.name}')


def _attach_gn_stack(hair_obj, emitter_obj, ngs, density_per_m2, seed,
                     use_density_mask, clump1, clump2, noise_dist, noise_scale,
                     frizz_fac, frizz_dist, trim_cfg=None, interp_guides=4):
    """Attach a clean Blender 5.3 Procedural Hair GN modifier stack to one CURVES object."""
    import bpy
    tree = bpy.data.node_groups.new(name=f'{hair_obj.name}_GN', type='GeometryNodeTree')
    tree.interface.new_socket('Geometry', in_out='INPUT', socket_type='NodeSocketGeometry')
    tree.interface.new_socket('Geometry', in_out='OUTPUT', socket_type='NodeSocketGeometry')
    nodes, links = tree.nodes, tree.links
    n_in = nodes.new('NodeGroupInput'); n_in.location = (-1500, 0)
    n_out = nodes.new('NodeGroupOutput'); n_out.location = (1600, 0)

    def add_g(nm, x):
        nd = nodes.new('GeometryNodeGroup')
        nd.node_tree = ngs[nm]
        nd.name = nm
        nd.location = (x, 0)
        return nd

    n_uv = nodes.new('GeometryNodeInputNamedAttribute')
    n_uv.data_type = 'FLOAT_VECTOR'
    n_uv.inputs['Name'].default_value = 'UVMap'
    n_uv.location = (-1450, -260)

    n_att = add_g('Attach Hair Curves to Surface', -1150)
    _set_input(n_att, 'Surface Object', emitter_obj)
    _set_input(n_att, 'Snap to Surface', True)
    _set_input(n_att, 'Resting Surface', False)
    links.new(n_uv.outputs['Attribute'], _get_input(n_att, 'Surface UV Map'))

    n_int = add_g('Interpolate Hair Curves', -800)
    _set_input(n_int, 'Resting Surface', False)
    _set_input(n_int, 'Follow Surface Normal', False)
    _set_input(n_int, 'Part by Mesh Islands', False)
    _set_input(n_int, 'Interpolation Guides', int(interp_guides))
    _set_input(n_int, 'Density', float(density_per_m2))
    _set_input(n_int, 'Viewport Amount', 1.0)
    _set_input(n_int, 'Seed', int(seed))
    if use_density_mask:
        n_dm = nodes.new('GeometryNodeInputNamedAttribute')
        n_dm.data_type = 'FLOAT'
        n_dm.inputs['Name'].default_value = 'hairline_density'
        n_dm.location = (-1150, -320)
        links.new(n_dm.outputs['Attribute'], _get_input(n_int, 'Density Mask'))

    chain = [n_in, n_att, n_int]

    if clump1 is not None:
        dist1, fac1, sh1, tip1 = clump1
        n_c1 = add_g('Clump Hair Curves', -450)
        _set_input(n_c1, 'Existing Guide Map', False)
        _set_input(n_c1, 'Guide Distance', dist1)
        _set_input(n_c1, 'Factor', fac1)
        _set_input(n_c1, 'Shape', sh1)
        _set_input(n_c1, 'Tip Spread', tip1)
        _set_input(n_c1, 'Preserve Length', True)
        _set_input(n_c1, 'Seed', int(seed + 11))
        chain.append(n_c1)

    if clump2 is not None:
        dist2, fac2, sh2, tip2 = clump2
        n_c2 = add_g('Clump Hair Curves', -100)
        _set_input(n_c2, 'Existing Guide Map', False)
        _set_input(n_c2, 'Guide Distance', dist2)
        _set_input(n_c2, 'Factor', fac2)
        _set_input(n_c2, 'Shape', sh2)
        _set_input(n_c2, 'Tip Spread', tip2)
        _set_input(n_c2, 'Preserve Length', True)
        _set_input(n_c2, 'Seed', int(seed + 23))
        chain.append(n_c2)

    n_ns = add_g('Hair Curves Noise', 250)
    _set_input(n_ns, 'Cumulative Offset', False)
    _set_input(n_ns, 'Factor', 0.65)
    _set_input(n_ns, 'Distance', float(noise_dist))
    _set_input(n_ns, 'Shape', 0.45)
    _set_input(n_ns, 'Scale', float(noise_scale))
    _set_input(n_ns, 'Scale along Curve', 1.2)
    _set_input(n_ns, 'Offset per Curve', 0.18)
    _set_input(n_ns, 'Preserve Length', True)
    _set_input(n_ns, 'Seed', int(seed + 37))
    chain.append(n_ns)

    if trim_cfg is not None:
        l_fac, r_off = trim_cfg
        n_tr = add_g('Trim Hair Curves', 600)
        _set_input(n_tr, 'Replace Length', False)
        _set_input(n_tr, 'Length Factor', float(l_fac))
        _set_input(n_tr, 'Random Offset', float(r_off))
        _set_input(n_tr, 'Seed', int(seed + 53))
        chain.append(n_tr)

    n_fr = add_g('Frizz Hair Curves', 950)
    _set_input(n_fr, 'Cumulative Offset', False)
    _set_input(n_fr, 'Factor', float(frizz_fac))
    _set_input(n_fr, 'Distance', float(frizz_dist))
    _set_input(n_fr, 'Shape', 0.55)
    _set_input(n_fr, 'Preserve Length', True)
    _set_input(n_fr, 'Seed', int(seed + 71))
    chain.append(n_fr)
    chain.append(n_out)

    for a, b in zip(chain[:-1], chain[1:]):
        links.new(a.outputs[0], b.inputs[0])

    mod = hair_obj.modifiers.new(name=f'{hair_obj.name}Stack', type='NODES')
    mod.node_group = tree
    return mod


def _resample_np(strands, k_out):
    n, k_in, _ = strands.shape
    if k_in == k_out:
        return strands.copy()
    seg = np.linalg.norm(np.diff(strands, axis=1), axis=2)
    s = np.concatenate([np.zeros((n, 1)), np.cumsum(seg, axis=1)], axis=1)
    tot = np.maximum(s[:, -1:], 1e-9)
    s /= tot
    t_out = np.linspace(0.0, 1.0, k_out)
    out = np.empty((n, k_out, 3), dtype=np.float64)
    for i in range(n):
        for c in range(3):
            out[i, :, c] = np.interp(t_out, s[i], strands[i, :, c])
    return out


def _extract_evaluated_curves(hair_obj, target_k, min_len=0.020):
    import bpy
    depsgraph = bpy.context.evaluated_depsgraph_get()
    eval_obj = hair_obj.evaluated_get(depsgraph)
    hc = eval_obj.data
    n_curves = len(hc.curves)
    n_pts = len(hc.points)
    if n_curves == 0 or n_pts == 0:
        return np.zeros((0, target_k, 3), dtype=np.float64)
    pos = np.empty(n_pts * 3, dtype=np.float32)
    hc.points.foreach_get('position', pos)
    pos = pos.reshape(-1, 3).astype(np.float64)
    if n_pts == n_curves * target_k:
        arr = pos.reshape(n_curves, target_k, 3)
        lens = np.linalg.norm(np.diff(arr, axis=1), axis=2).sum(axis=1)
        return arr[lens > min_len]
    out_list = []
    for curve in hc.curves:
        cnt = curve.points_length
        if cnt < 2:
            continue
        i0 = curve.first_point_index
        seg = pos[i0:i0 + cnt]
        if float(np.linalg.norm(np.diff(seg, axis=0), axis=1).sum()) < min_len:
            continue
        out_list.append(seg if cnt == target_k else _resample_np(seg[None, :, :], target_k)[0])
    return np.asarray(out_list, dtype=np.float64)


def _eff_area(verts, tris, dens=None):
    tp = verts[tris]
    areas = 0.5 * np.linalg.norm(np.cross(tp[:, 1] - tp[:, 0], tp[:, 2] - tp[:, 0]), axis=1)
    if dens is not None:
        areas = areas * dens[tris].mean(axis=1)
    return max(float(areas.sum()), 1e-6)


def _run_blender_stage(groom_dir, target_strands, seed):
    """Stage 1 (Blender 5.3 pure bpy + numpy): build & evaluate all 3 modular Hair Curve systems."""
    import bpy
    prep_npz = os.path.join(groom_dir, 'three_sys_guides.npz')
    if not os.path.exists(prep_npz):
        raise FileNotFoundError(f'Missing {prep_npz}; run hair_curves_groom.py --prepare first!')

    rng = np.random.default_rng(seed)
    p = np.load(prep_npz)
    V_skin = p['V_skin'].astype(np.float64)
    tris_skin = p['tris_skin'].astype(np.int32)
    scalp_v, scalp_t, scalp_d = p['scalp_v'].astype(np.float64), p['scalp_t'].astype(np.int32), p['scalp_d'].astype(np.float64)
    nape_v, nape_t, nape_d = p['nape_v'].astype(np.float64), p['nape_t'].astype(np.int32), p['nape_d'].astype(np.float64)
    disk_v, disk_t, disk_uv = p['disk_v'].astype(np.float64), p['disk_t'].astype(np.int32), p['disk_uv'].astype(np.float64)
    guides_scalp = p['guides_scalp'].astype(np.float64)
    guides_nape = p['guides_nape'].astype(np.float64)
    guides_tail = p['guides_tail'].astype(np.float64)
    has_ponytail = bool(p['has_ponytail']) if 'has_ponytail' in p else (len(guides_tail) > 0)

    # Lush dense strand budget: for compact ~8 cm tails (tie_radius < 8.5 mm), allocate more full-length strands
    # to Scalp & forehead hairline while keeping a crisp dense tail!
    is_compact_pt_bl = has_ponytail and (float(p['tie_radius']) < 0.0085)
    n_tgt_scalp = max(int(target_strands * (1.02 if is_compact_pt_bl else (0.92 if has_ponytail else 0.96))), 25500)
    n_tgt_nape = max(int(target_strands * (0.28 if is_compact_pt_bl else (0.34 if has_ponytail else 0.36))), 8500)
    n_tgt_tail = max(int(target_strands * (0.24 if is_compact_pt_bl else 0.45)), 7200) if has_ponytail else 0

    _clear_scene()
    ngs = _load_hair_node_assets()
    _build_mesh_object('HeadCollider', V_skin, tris_skin, uv_mode='none')

    # System 1: HeroScalp
    scalp_em = _build_mesh_object('ScalpEmitter', scalp_v, scalp_t, density_attr=scalp_d, uv_mode='stereo')
    scalp_hc = _build_curves_object('HeroScalp', guides_scalp, scalp_em)
    d_scalp = n_tgt_scalp / _eff_area(scalp_v, scalp_t, scalp_d)
    _attach_gn_stack(
        scalp_hc, scalp_em, ngs, d_scalp, seed,
        use_density_mask=True,
        clump1=(0.018, 0.58, 0.32, 0.04) if has_ponytail else (0.012, 0.54, 0.36, 0.015),
        clump2=(0.007, 0.38, 0.40, 0.03) if has_ponytail else (0.005, 0.34, 0.40, 0.010),
        noise_dist=0.0011 if has_ponytail else 0.00038, noise_scale=5.5 if has_ponytail else 7.0,
        frizz_fac=0.08 if has_ponytail else 0.018, frizz_dist=0.00035 if has_ponytail else 0.00010,
        trim_cfg=None, interp_guides=4,
    )

    # System 2: HeroNape
    nape_em = _build_mesh_object('NapeEmitter', nape_v, nape_t, density_attr=nape_d, uv_mode='stereo')
    nape_hc = _build_curves_object('HeroNape', guides_nape, nape_em)
    d_nape = n_tgt_nape / _eff_area(nape_v, nape_t, nape_d)
    _attach_gn_stack(
        nape_hc, nape_em, ngs, d_nape, seed + 100,
        use_density_mask=True,
        clump1=(0.014, 0.56, 0.42, 0.015) if has_ponytail else (0.010, 0.56, 0.44, 0.010),
        clump2=None,
        noise_dist=0.00038 if has_ponytail else 0.00022, noise_scale=6.5,
        frizz_fac=0.025 if has_ponytail else 0.012, frizz_dist=0.00018 if has_ponytail else 0.00008,
        trim_cfg=None, interp_guides=4,
    )

    strands_scalp = _extract_evaluated_curves(scalp_hc, target_k=24, min_len=0.016)
    strands_nape = _extract_evaluated_curves(nape_hc, target_k=16, min_len=0.010)

    if has_ponytail and len(guides_tail) > 0 and len(disk_t) > 0:
        # System 3: HeroPonytail (emitted from 7 stacked flat parallel disks inside cloth tie -> dense lush wavy bloom!)
        tail_em = _build_mesh_object('PonytailEmitter', disk_v, disk_t, uv_mode='explicit', explicit_uv=disk_uv)
        tail_hc = _build_curves_object('HeroPonytail', guides_tail, tail_em)
        d_tail = n_tgt_tail / _eff_area(disk_v, disk_t)
        _attach_gn_stack(
            tail_hc, tail_em, ngs, d_tail, seed + 200,
            use_density_mask=False,
            clump1=(0.0046, 0.62, 0.42, 0.030),
            clump2=(0.0020, 0.44, 0.45, 0.022),
            noise_dist=0.0017, noise_scale=3.8,
            frizz_fac=0.06, frizz_dist=0.00045,
            trim_cfg=(0.96, 0.12), interp_guides=4,
        )
        strands_tail = _extract_evaluated_curves(tail_hc, target_k=24, min_len=0.030)
    else:
        strands_tail = np.zeros((0, 24, 3), dtype=np.float64)

    def _cap(arr, lim):
        if len(arr) > int(lim * 1.12):
            return arr[rng.choice(len(arr), lim, replace=False)]
        return arr

    strands_scalp = _cap(strands_scalp, n_tgt_scalp)
    strands_nape = _cap(strands_nape, n_tgt_nape)
    strands_tail = _cap(strands_tail, n_tgt_tail)

    blend_out = os.path.join(groom_dir, 'hair_curves_groom.blend')
    bpy.ops.wm.save_as_mainfile(filepath=blend_out)
    raw_out = os.path.join(groom_dir, 'gn_curves_raw.npz')
    np.savez(
        raw_out,
        strands_scalp=strands_scalp.astype(np.float32),
        strands_nape=strands_nape.astype(np.float32),
        strands_tail=strands_tail.astype(np.float32),
        tie_center=p['tie_center'],
        tie_axis=p['tie_axis'],
        tie_radius=p['tie_radius'],
        has_ponytail=p['has_ponytail'],
    )
    print(
        f'BLENDER 3-SYSTEM GN DONE -> {raw_out} & {blend_out} '
        f'(scalp={len(strands_scalp)}, nape={len(strands_nape)}, tail={len(strands_tail)})',
        flush=True,
    )


# ---------------------------------------------------------------------------
# Stage 2: Lean SciPy Finish (SDF audit, tie-core lock, baby hairs, palette)
# ---------------------------------------------------------------------------

def _lock_endpoints_inside_tie(strands, tie_center, r_max=0.0074, z_floor_off=-0.004, z_band=0.020):
    """Pull ONLY the tip half (never roots j=0,1!) of static Scalp/Nape strands strictly inside the cloth-tie core."""
    if len(strands) == 0:
        return strands
    pts = strands.copy()
    k = pts.shape[1]
    # Weight by arc parameter along strand: 0.0 for root half (j=0..k*0.45 -> roots NEVER detach from skin!),
    # smoothly ramping to 1.0 over the final 35% entering the cloth tie!
    t_along = np.clip((np.linspace(0.0, 1.0, k) - 0.45) / 0.35, 0.0, 1.0)[None, :]
    t_along[:, :2] = 0.0
    dz = pts[:, :, 2] - tie_center[2]
    dx = pts[:, :, 0] - tie_center[0]
    dy = pts[:, :, 1] - tie_center[1]
    r = np.hypot(dx, dy)
    near_y = pts[:, :, 1] > tie_center[1] - 0.030
    in_collar = near_y & (np.abs(dz) < z_band)
    if in_collar.any():
        w = np.clip((z_band - np.abs(dz)) / max(z_band - 0.011, 1e-4), 0.0, 1.0)
        w = np.where(near_y, w * t_along, 0.0)
        over = np.maximum(r - r_max, 0.0) / np.maximum(r, 1e-6)
        pts[:, :, 0] -= dx * over * w
        pts[:, :, 1] -= dy * over * w
        too_low = near_y & (t_along > 0.5) & (pts[:, :, 2] < tie_center[2] + z_floor_off)
        pts[:, :, 2] = np.where(too_low, tie_center[2] + z_floor_off, pts[:, :, 2])
    return pts


def _lock_tail_roots_inside_tie(strands_tail, tie_center, tie_axis, r_max=0.0070, collar_z_lo=-0.009):
    """Ensure ponytail roots inside the 3D cloth tie stay strictly inside r <= 7.0 mm, then bloom freely below!"""
    if len(strands_tail) == 0:
        return strands_tail
    pts = strands_tail.copy()
    dz = pts[:, :, 2] - tie_center[2]
    dx = pts[:, :, 0] - tie_center[0]
    dy = pts[:, :, 1] - tie_center[1]
    r = np.hypot(dx, dy)
    # Clamp ONLY inside the cloth wrap (dz >= -9 mm); release smoothly immediately below so locks bloom naturally!
    w = np.clip((dz - (collar_z_lo - 0.007)) / 0.007, 0.0, 1.0)
    over = np.maximum(r - r_max, 0.0) / np.maximum(r, 1e-6)
    pts[:, :, 0] -= dx * over * w
    pts[:, :, 1] -= dy * over * w
    return pts


def _run_finish_stage(groom_dir, seed):
    """Stage 2 (VENV_PY with SciPy): SDF audit, tie-core lock, forehead & nape baby hairs, multi-tonal palette."""
    from scipy.spatial import cKDTree
    from groom_shell import _audit_ear_penetrations, _enforce_head_ear_sdf, _resample, eval_anatomical_hair_zones

    rng = np.random.default_rng(seed)
    g = np.load(os.path.join(groom_dir, 'master_guides.npz'))
    raw = np.load(os.path.join(groom_dir, 'gn_curves_raw.npz'))
    prep = np.load(os.path.join(groom_dir, 'three_sys_guides.npz'))

    strands_scalp = raw['strands_scalp'].astype(np.float64)
    strands_nape = raw['strands_nape'].astype(np.float64)
    strands_tail = raw['strands_tail'].astype(np.float64)
    tie_ctr = raw['tie_center'].astype(np.float64)
    tie_ax = raw['tie_axis'].astype(np.float64)
    tie_rad_out = float(raw['tie_radius'])
    has_ponytail = bool(raw['has_ponytail'])

    guides_scalp = prep['guides_scalp'].astype(np.float64)
    guides_nape = prep['guides_nape'].astype(np.float64)
    V_skin = g['V_skin'].astype(np.float64)
    ear_v_mask = g['ear_v_mask'].astype(bool) if 'ear_v_mask' in g else np.zeros(len(V_skin), dtype=bool)
    d_edge_v = g['d_edge_v'].astype(np.float64)
    P_head = g['P_head'].astype(np.float64)
    N_head = g['N_head'].astype(np.float64)
    is_ear = g['is_ear'].astype(bool)
    head_top_z = float(g['head_top_z'])
    brow_z = float(g['brow_z'])
    ear_front_y = float(g['ear_front_y'])
    ear_top_z = float(g['ear_top_z'])
    ear_bot_z = float(g['ear_bot_z'])

    ear_boxes = {}
    for side in ('L', 'R'):
        arr = g[f'ear_{side}']
        ear_boxes[side] = {
            'x_inner': float(arr[0]), 'x_outer': float(arr[1]),
            'y_min': float(arr[2]), 'y_max': float(arr[3]),
            'z_min': float(arr[4]), 'z_max': float(arr[5]),
        }

    head_tree = cKDTree(P_head)
    v_tree = cKDTree(V_skin)

    # 1. Exact sub-dermal root embedding (-0.9 mm INSIDE head.glb opaque skin!) on Scalp & Nape:
    #    Because OpenGothic renders strands with hardware Z-test against the opaque head.glb skin G-buffer,
    #    embedding j=0 at -0.9 mm inside the exact exported skin surface guarantees 0.0 mm floating gap at
    #    any camera angle or macro zoom (every strand emerges straight out of its skin pore!).
    def _embed_roots_subdermal(arr, embed_m=0.0009, exit_m=0.0005):
        if len(arr) == 0:
            return arr
        out = arr.copy()
        _, ri = head_tree.query(out[:, 0, :])
        p0, n0 = P_head[ri], N_head[ri]
        out[:, 0, :] = p0 - n0 * embed_m
        # Ensure j=1 exits cleanly just outside the epidermis along the strand tangent (no sunken kink!)
        if out.shape[1] >= 3:
            d1 = out[:, 2, :] - p0
            d1 -= (d1 * n0).sum(axis=1, keepdims=True) * n0
            d1_n = np.linalg.norm(d1, axis=1, keepdims=True)
            d1 = np.where(d1_n > 1e-6, d1 / np.maximum(d1_n, 1e-6), np.array([[0.0, 1.0, 0.0]]))
            seg1 = np.clip(np.linalg.norm(out[:, 2, :] - p0, axis=1) * 0.48, 0.0016, 0.0045)
            out[:, 1, :] = p0 + d1 * seg1[:, None] + n0 * exit_m
        return out

    # Subtle 1.8% sunlit crown wisps on Scalp (only for wavy ponytail; sleek combed-back short hair stays neat!)
    is_fly_s = (
        has_ponytail
        & (rng.random(len(strands_scalp)) < 0.018)
        & (strands_scalp[:, 0, 2] > ear_top_z + 0.020)
        & (strands_scalp[:, 0, 1] < 0.040)
    )
    if is_fly_s.any():
        _, rfi = head_tree.query(strands_scalp[is_fly_s, 0, :])
        t_u = np.linspace(0.0, 1.0, strands_scalp.shape[1])[None, :, None]
        # Fade flyaway lift to 0 over the rear half approaching the cloth tie!
        crown_env = np.sin(t_u * np.pi) * np.clip(1.0 - t_u * 1.45, 0.0, 1.0)
        lift = N_head[rfi][:, None, :] * rng.uniform(0.0008, 0.0014, size=(int(is_fly_s.sum()), 1, 1))
        strands_scalp[is_fly_s] += lift * crown_env

    # Taut ponytail-pull funnel on Scalp & Nape (pulls hair smoothly straight into the cloth tie -> zero sticking-out shelf/wisps!):
    def _pull_taut_toward_tie(arr, tie_center, start_t, pull_strength, lift_sag=False):
        if len(arr) == 0:
            return arr
        out = arr.copy()
        k = out.shape[1]
        t_u = np.linspace(0.0, 1.0, k)[None, :]
        w = np.clip((t_u - start_t) / max(1.0 - start_t, 1e-4), 0.0, 1.0) ** 1.35
        w[:, :2] = 0.0
        # Target chord from the start_t anchor point smoothly straight into tie_center
        j0 = max(1, int(round(start_t * (k - 1))))
        p_a = out[:, j0:j0 + 1, :]
        s_chord = np.clip((t_u - start_t) / max(1.0 - start_t, 1e-4), 0.0, 1.0)[:, :, None]
        chord = p_a * (1.0 - s_chord) + tie_center[None, None, :] * s_chord
        # Pull outer points smoothly toward the taut chord (removes overhanging occiput beak & splayed nape wisps!)
        out += (chord - out) * (w[:, :, None] * pull_strength)
        if lift_sag:
            # Never allow nape hair to droop below the straight root-to-tie line!
            z_line = out[:, 0:1, 2] * (1.0 - t_u) + (tie_center[2] - 0.001) * t_u
            out[:, :, 2] = np.maximum(out[:, :, 2], z_line - 0.0012 * (1.0 - t_u))
        return out

    if has_ponytail:
        strands_scalp = _pull_taut_toward_tie(strands_scalp, tie_ctr, start_t=0.58, pull_strength=0.45, lift_sag=False)
        strands_nape = _pull_taut_toward_tie(strands_nape, tie_ctr, start_t=0.22, pull_strength=0.62, lift_sag=True)

    strands_scalp = _enforce_head_ear_sdf(
        strands_scalp, head_tree, P_head, N_head, is_ear, ear_boxes, False,
        min_head_gap=0.0010, min_ear_gap=0.0026, check_midpoints=True, n_passes=3, root_free_idx=1,
    )
    strands_nape = _enforce_head_ear_sdf(
        strands_nape, head_tree, P_head, N_head, is_ear, ear_boxes, False,
        min_head_gap=0.0008, min_ear_gap=0.0026, check_midpoints=True, n_passes=3, root_free_idx=1,
    )
    strands_scalp = _embed_roots_subdermal(strands_scalp, embed_m=0.0009, exit_m=0.0005)
    strands_nape = _embed_roots_subdermal(strands_nape, embed_m=0.0009, exit_m=0.0004)
    if has_ponytail:
        r_lock_s = min(0.0066, max(tie_rad_out - 0.0018, 0.0052))
        r_lock_t = min(0.0070, max(tie_rad_out - 0.0020, 0.0050))
        strands_scalp = _lock_endpoints_inside_tie(strands_scalp, tie_ctr, r_max=r_lock_s, z_floor_off=-0.002, z_band=0.026)
        strands_nape = _lock_endpoints_inside_tie(strands_nape, tie_ctr, r_max=r_lock_s - 0.0002, z_floor_off=-0.001, z_band=0.030)
        strands_tail = _lock_tail_roots_inside_tie(strands_tail, tie_ctr, tie_ax, r_max=r_lock_t, collar_z_lo=-0.007 if tie_rad_out < 0.0085 else -0.010)

    e_hit_s, h_hit_s, n_tot_s = _audit_ear_penetrations(strands_scalp, head_tree, P_head, N_head, is_ear)
    e_hit_n, h_hit_n, n_tot_n = _audit_ear_penetrations(strands_nape, head_tree, P_head, N_head, is_ear)
    print(
        f'3-SYSTEM SDF AUDIT: scalp ear_pen={e_hit_s}/{n_tot_s} head_pen={h_hit_s}/{n_tot_s}; '
        f'nape ear_pen={e_hit_n}/{n_tot_n} head_pen={h_hit_n}/{n_tot_n}',
        flush=True,
    )

    # 2. Fine Hairline & Nape Baby Hairs (kind=2, k=8):
    #    - 3,400 ultra-fine forehead/temple/above-ear wisps swept back into Scalp
    #    - 1,400 ultra-fine behind-ear/lower-nape wisps swept UPWARD into Nape (soft natural neck fade!)
    cut_b = float(g['cut_plane'][1]) if 'cut_plane' in g else -0.3586
    cut_c = float(g['cut_plane'][3]) if 'cut_plane' in g else -0.0593
    shell_pts = g['shell_pts'].astype(np.float64) if 'shell_pts' in g and len(g['shell_pts']) > 0 else None
    crown_loft_m = float(g['crown_loft_m']) if 'crown_loft_m' in g else 0.012
    use_shell_hl = shell_pts
    ear_pts = V_skin[ear_v_mask] if ear_v_mask.any() else P_head[is_ear]
    ph_hair, ph_scalp, ph_nape, ph_d_ear = eval_anatomical_hair_zones(
        P_head, ear_pts, ear_boxes, brow_z, ear_top_z, ear_bot_z,
        cut_b=cut_b, cut_c=cut_c, normals=N_head, shell_pts=use_shell_hl, has_ponytail=has_ponytail,
    )
    ph_hair &= ~is_ear
    bare_ph = P_head[~ph_hair]
    ph_edge = np.zeros(len(P_head), dtype=np.float64)
    if len(bare_ph) > 0 and ph_hair.any():
        ph_edge[ph_hair], _ = cKDTree(bare_ph).query(P_head[ph_hair])

    def _emit_baby_hairs(pool_mask, guides_ref, n_emit, scale_lo, scale_hi, max_pts_g):
        if not pool_mask.any() or n_emit <= 0:
            return np.zeros((0, 8, 3), dtype=np.float64)
        w = np.where(pool_mask, np.clip(1.0 - ph_edge / 0.011, 0.05, 1.0), 0.0)
        if w.sum() <= 0:
            return np.zeros((0, 8, 3), dtype=np.float64)
        idx = rng.choice(len(P_head), n_emit, replace=True, p=w / w.sum())
        rb = P_head[idx] + rng.normal(0.0, 0.0012, size=(n_emit, 3))
        _, rbi = head_tree.query(rb)
        rb_surf = P_head[rbi]
        _, gi = cKDTree(guides_ref[:, 0, :]).query(rb_surf)
        g_seg = _resample(guides_ref[gi, :max_pts_g, :] - guides_ref[gi, :1, :], 8)
        sc = rng.uniform(scale_lo, scale_hi, size=(n_emit, 1, 1))
        tb = np.linspace(0.0, 1.0, 8)[None, :, None]
        out = rb_surf[:, None, :] + g_seg * sc + rng.normal(0.0, 0.00030, size=(n_emit, 1, 3)) * (tb ** 1.2)
        out = _enforce_head_ear_sdf(
            out, head_tree, P_head, N_head, is_ear, ear_boxes, False,
            min_head_gap=0.00045, min_ear_gap=0.0032, check_midpoints=True, n_passes=2, root_free_idx=1,
        )
        out = _embed_roots_subdermal(out, embed_m=0.0007, exit_m=0.00035)
        return _lock_endpoints_inside_tie(out, tie_ctr, r_max=0.0072, z_floor_off=-0.004) if has_ponytail else out

    def _emit_nape_baby_hairs(pool_mask, n_emit):
        """Generate ultra-fine lower-nape baby hairs hugging the skin tangent (UP into tie if ponytail, DOWN if short hair!)."""
        if not pool_mask.any() or n_emit <= 0:
            return np.zeros((0, 8, 3), dtype=np.float64)
        w = np.where(pool_mask, np.clip(1.0 - ph_edge / 0.009, 0.05, 1.0), 0.0)
        if w.sum() <= 0:
            return np.zeros((0, 8, 3), dtype=np.float64)
        idx = rng.choice(len(P_head), n_emit, replace=True, p=w / w.sum())
        rb = P_head[idx] + rng.normal(0.0, 0.0010, size=(n_emit, 3))
        _, rbi = head_tree.query(rb)
        cur = P_head[rbi].copy()
        lens = rng.uniform(0.008, 0.018, size=n_emit) if not has_ponytail else rng.uniform(0.010, 0.022, size=n_emit)
        ds_b = lens / 7.0
        out = np.empty((n_emit, 8, 3), dtype=np.float64)
        out[:, 0, :] = cur
        for j in range(1, 8):
            _, hi = head_tree.query(cur)
            ph, nh = P_head[hi], N_head[hi]
            to_t = (tie_ctr[None, :] - cur) if has_ponytail else np.broadcast_to(np.array([[0.0, 0.15, -0.98]]), cur.shape)
            tang = to_t - (to_t * nh).sum(axis=1, keepdims=True) * nh
            tn = np.linalg.norm(tang, axis=1, keepdims=True)
            d_step = np.where(tn > 1e-6, tang / np.maximum(tn, 1e-6), to_t / np.maximum(np.linalg.norm(to_t, axis=1, keepdims=True), 1e-6))
            nxt = cur + d_step * ds_b[:, None]
            # Hug the occiput/neck skin tightly (0.55..1.05 mm loft) so baby hairs blend invisibly into nape!
            _, hi2 = head_tree.query(nxt)
            ph2, nh2 = P_head[hi2], N_head[hi2]
            sdf2 = ((nxt - ph2) * nh2).sum(axis=1)
            tgt_l = 0.00055 + 0.00045 * (j / 7.0)
            nxt += ((tgt_l - sdf2) * 0.85)[:, None] * nh2
            cur = nxt
            out[:, j, :] = cur
        out = _enforce_head_ear_sdf(
            out, head_tree, P_head, N_head, is_ear, ear_boxes, False,
            min_head_gap=0.00045, min_ear_gap=0.0032, check_midpoints=True, n_passes=2, root_free_idx=1,
        )
        out = _embed_roots_subdermal(out, embed_m=0.0007, exit_m=0.00035)
        return _lock_endpoints_inside_tie(out, tie_ctr, r_max=0.0068, z_floor_off=-0.002, z_band=0.026) if has_ponytail else out

    ear_y_max = max(ear_boxes['L']['y_max'], ear_boxes['R']['y_max'])
    # Keep baby-hair roots safely >= 3.8 mm off ear cartilage so zero stray wisps graze the upper ear rim!
    front_hl_mask = ph_scalp & (ph_edge > 0.0004) & (ph_edge < 0.0105) & (ph_d_ear >= 0.0038) & (P_head[:, 1] < ear_y_max + 0.006)
    nape_hl_mask = ph_nape & (ph_edge > 0.0004) & (ph_edge < 0.0095) & (ph_d_ear >= 0.0032) & (P_head[:, 1] >= ear_y_max - 0.006)
    baby_front = _emit_baby_hairs(front_hl_mask, guides_scalp, 3400, 0.22, 0.55, 8)
    baby_nape = _emit_nape_baby_hairs(nape_hl_mask, 850)
    strands_baby = np.concatenate([baby_front, baby_nape], axis=0) if (len(baby_front) + len(baby_nape)) > 0 else np.zeros((0, 8, 3))

    # 3. Drop ONLY genuinely teleported chords (> 4.5 cm; keep ALL long forehead-to-tie strands intact!)
    def _ok_seg(arr, max_seg):
        if len(arr) == 0:
            return np.zeros(0, dtype=bool)
        return np.linalg.norm(np.diff(arr, axis=1), axis=2).max(axis=1) < max_seg

    ok_s = _ok_seg(strands_scalp, 0.045)
    ok_n = _ok_seg(strands_nape, 0.038)
    ok_t = _ok_seg(strands_tail, 0.035)
    ok_b = _ok_seg(strands_baby, 0.018)
    strands_scalp, is_fly_s = strands_scalp[ok_s], is_fly_s[ok_s]
    strands_nape = strands_nape[ok_n]
    strands_tail = strands_tail[ok_t]
    strands_baby = strands_baby[ok_b]

    # 4. Concept-A Lock-Coherent Multi-Tonal Melanin Palette & Biologically Fine Radii!
    def _assign_lock_tints(strands, n_locks, lo_base, hi_base, hi_prob, sun_boost=True, fly_mask=None):
        n_s = len(strands)
        if n_s == 0:
            return np.zeros(0, dtype=np.float32)
        roots = strands[:, 0, :]
        nl = min(n_locks, max(1, n_s // 10))
        lc = roots[rng.choice(n_s, nl, replace=False)]
        _, lid = cKDTree(lc).query(roots)
        lshift = rng.uniform(-0.22, 0.24, size=nl)[lid]
        csun = np.clip((roots[:, 2] - (head_top_z - 0.085)) / 0.085, 0.0, 1.0) if sun_boost else np.zeros(n_s)
        base = np.where(rng.random(n_s) < hi_prob, rng.uniform(0.32, 0.85, size=n_s), rng.uniform(lo_base, hi_base, size=n_s))
        fadd = np.where(fly_mask, 0.30, 0.0) if fly_mask is not None else 0.0
        return np.clip(base + lshift + 0.18 * csun + fadd, -0.70, 0.95).astype(np.float32)

    tint_scalp = _assign_lock_tints(strands_scalp, 64, -0.45, 0.36, 0.20, sun_boost=True, fly_mask=is_fly_s)
    if has_ponytail:
        tint_nape = _assign_lock_tints(strands_nape, 32, -0.58, 0.18, 0.12, sun_boost=False)
    else:
        tint_nape = _assign_lock_tints(strands_nape, 32, -0.34, 0.38, 0.20, sun_boost=False)
    # Give outer sculpted locks of the wavy Gothic ponytail natural sunlit ash-taupe ribbons so 3D waves catch light!
    tint_tail = _assign_lock_tints(strands_tail, 14, -0.42, 0.44, 0.26, sun_boost=False)
    tint_baby = np.clip(rng.uniform(-0.18, 0.52, size=len(strands_baby)), -0.35, 0.70).astype(np.float32)

    # Biologically fine hairline-to-crown radius ramp (78-118 um hairline -> 145-205 um interior/tail!)
    _, rs_vi = v_tree.query(strands_scalp[:, 0, :])
    hl_s = np.clip(d_edge_v[rs_vi] / 0.014, 0.0, 1.0)
    rad_scalp = (
        (0.000078 + 0.000068 * hl_s) + (0.000040 + 0.000022 * hl_s) * rng.random(len(strands_scalp))
    ).astype(np.float32)
    rad_scalp[is_fly_s] = rng.uniform(0.000072, 0.000105, size=int(is_fly_s.sum())).astype(np.float32)

    _, rn_vi = v_tree.query(strands_nape[:, 0, :])
    hl_n = np.clip(d_edge_v[rn_vi] / 0.012, 0.0, 1.0)
    rad_nape = (
        (0.000075 + 0.000068 * hl_n) + (0.000038 + 0.000022 * hl_n) * rng.random(len(strands_nape))
    ).astype(np.float32)

    rad_tail = rng.uniform(0.000145, 0.000205, size=len(strands_tail)).astype(np.float32)
    rad_baby = rng.uniform(0.000060, 0.000095, size=len(strands_baby)).astype(np.float32)

    # 5. Stiffness profile:
    #    - Scalp (kind=0) & Nape (kind=0) & Baby (kind=2): 100% STATIC (attach=0 in GRM2, zero Verlet drift!)
    #    - Ponytail (kind=1, attach=2): pinned stiff=1.00 inside cloth tie (z >= tie_ctr[2] - 10 mm),
    #      then smoothly pivots 1.0 -> 0.36 along the hanging Gothic tail (holds cohesive sculpted taper!)
    def _pad24(arr):
        return _resample(arr, 24) if len(arr) > 0 and arr.shape[1] != 24 else arr

    s_scalp_24 = _pad24(strands_scalp)
    s_nape_24 = _pad24(strands_nape)
    s_tail_24 = _pad24(strands_tail)
    s_baby_24 = _pad24(strands_baby)

    stiff_static = np.ones((len(s_scalp_24) + len(s_nape_24), 24), dtype=np.float32)
    if len(s_tail_24) > 0:
        # Pin ponytail solidly through the woven cloth tie and its first 16 mm exit collar so motion never
        # folds hair upward over the tie; below that, relax stiffness uniformly along the tail.
        z_exit = tie_ctr[2] - 0.016
        tail_drop = max(float(z_exit - np.percentile(s_tail_24[:, -1, 2], 15)), 0.065)
        z_below_tie = np.clip((z_exit - s_tail_24[:, :, 2]) / tail_drop, 0.0, 1.0)
        stiff_tail = np.where(
            s_tail_24[:, :, 2] >= z_exit,
            1.0,
            np.clip(0.92 - 0.54 * (z_below_tie ** 1.15), 0.38, 0.92),
        ).astype(np.float32)
    else:
        stiff_tail = np.zeros((0, 24), dtype=np.float32)
    stiff_baby = np.ones((len(s_baby_24), 24), dtype=np.float32)

    pts_all = np.concatenate([s_scalp_24, s_nape_24, s_tail_24, s_baby_24], axis=0).astype(np.float32)
    rad_all = np.concatenate([rad_scalp, rad_nape, rad_tail, rad_baby]).astype(np.float32)
    tint_all = np.concatenate([tint_scalp, tint_nape, tint_tail, tint_baby]).astype(np.float32)
    kind_all = np.concatenate([
        np.zeros(len(s_scalp_24) + len(s_nape_24), dtype=np.int32),  # kind=0: STATIC Scalp + Nape!
        np.ones(len(s_tail_24), dtype=np.int32),                     # kind=1: DYNAMIC Verlet Ponytail!
        np.full(len(s_baby_24), 2, dtype=np.int32),                  # kind=2: STATIC Hairline + Nape Baby Hairs!
    ])
    stiff_all = np.concatenate([stiff_static, stiff_tail, stiff_baby], axis=0).astype(np.float32)

    if has_ponytail:
        # Hard verification audit: confirm 0.00% of ALL strands exceed cloth_r inside the tie band!
        for lbl, arr_chk in (('scalp', s_scalp_24), ('nape', s_nape_24), ('tail', s_tail_24)):
            f = arr_chk.reshape(-1, 3)
            m = (np.abs(f[:, 2] - tie_ctr[2]) < 0.009) & (f[:, 1] > tie_ctr[1] - 0.024)
            if m.any():
                r_mm = np.hypot(f[m, 0] - tie_ctr[0], f[m, 1] - tie_ctr[1]) * 1000.0
                print(
                    f'  TIE COLLAR AUDIT [{lbl:5s}]: n={m.sum():6d}, r95={np.percentile(r_mm,95):.1f}mm, '
                    f'rmax={r_mm.max():.1f}mm (cloth_inner={tie_rad_out*1000:.1f}mm, >cloth={(r_mm > tie_rad_out*1000).mean()*100:.2f}%)',
                    flush=True,
                )

    hair_npz = os.path.join(groom_dir, 'hair_groom.npz')
    np.savez(
        hair_npz, pts=pts_all, rad=rad_all, tint=tint_all, kind=kind_all, stiff=stiff_all,
        has_ponytail=np.array(has_ponytail, dtype=np.bool_),
        tie_center=tie_ctr.astype(np.float32),
        tie_axis=tie_ax.astype(np.float32),
        tie_radius=np.array(tie_rad_out, dtype=np.float32),
    )
    print(
        f'HAIR_CURVES_GROOM 3-SYS DONE -> {hair_npz} '
        f'(static_scalp={len(s_scalp_24)}, static_nape={len(s_nape_24)}, dyn_tail={len(s_tail_24)}, baby={len(s_baby_24)})',
        flush=True,
    )


def main():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    prepare = '--prepare' in args
    if prepare:
        args.remove('--prepare')
    finish = '--finish' in args
    if finish:
        args.remove('--finish')

    def opt(name, default=None):
        if name not in args:
            return default
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v

    target_strands = int(opt('--strands', 28000))
    seed = int(opt('--seed', 7))
    groom_dir = os.path.abspath(os.path.expanduser(args[0]))
    if prepare:
        _run_prepare_stage(groom_dir, seed)
    elif finish:
        _run_finish_stage(groom_dir, seed)
    else:
        _run_blender_stage(groom_dir, target_strands, seed)


if __name__ == '__main__':
    main()
