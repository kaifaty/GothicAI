"""Smart garment skin-weight refinement, semantic bone masks, auto rigid-locking, and hierarchical top-4 folding.

Implements:
- Hierarchical Top-4 Weight Folding: discarded 5th+ bone influences fold into their nearest ancestor
  among the kept 4 bones instead of blind truncation + uniform renormalization.
- Semantic Bone Exclusion Masks:
  * Garments never inherit Head / Neck1 / Neck2 weights (reassigned to Chest so tunic collars never
    stretch up onto the neck during head turns or combat hunch).
  * Limb/side garments block cross-side Left* <-> Right* bleed across the midline (|x| > 1.5 cm).
- Topology-Aware Laplacian Weight Smoothing: smooths weights along garment mesh edges weighted by
  normal continuity so cloth folds deform cleanly without bleeding across separate shells.
- Automatic Rigid-Element Locking: samples the baked metallic texture at garment UVs to locate
  connected metallic clusters (belt buckles, clasps, rivets, plates) and locks each cluster 100%
  rigidly to its single dominant non-twist bone.
"""
from __future__ import annotations

from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import sparse


def fold_top4_weights(
    joint_indices: np.ndarray,
    joint_weights: np.ndarray,
    parent_indices: list[int] | np.ndarray,
    *,
    min_weight: float = 1e-4,
    fallback_joint: int = 0,
) -> tuple[np.ndarray, np.ndarray]:
    """Fold arbitrary-K per-vertex weights into top-4 influences via skeleton hierarchy.

    For each vertex:
    1. Deduplicates identical bone indices and discards weights < ``min_weight``.
    2. Keeps the top-4 highest-weight bones.
    3. For each remaining discarded bone ``(ji, w)``, walks ``parent_indices`` upward to find
       the nearest ancestor among the kept 4 bones and adds ``w`` to it. If no ancestor is
       kept, checks siblings (same parent) among the kept 4. Only truly orphaned weights fall
       back to final renormalization.
    4. Sorts the kept 4 descending and normalizes to sum == 1.0.
    """
    ji_arr = np.asarray(joint_indices, dtype=np.int32)
    jw_arr = np.asarray(joint_weights, dtype=np.float64)
    parents = [int(p) for p in parent_indices]
    n_v = ji_arr.shape[0]
    out_j = np.zeros((n_v, 4), dtype=np.int32)
    out_w = np.zeros((n_v, 4), dtype=np.float32)

    for vi in range(n_v):
        acc: dict[int, float] = {}
        for j, w in zip(ji_arr[vi], jw_arr[vi]):
            wf = float(w)
            if wf >= min_weight:
                ji = int(j)
                acc[ji] = acc.get(ji, 0.0) + wf
        if not acc:
            out_j[vi, 0] = fallback_joint
            out_w[vi, 0] = 1.0
            continue

        ranked = sorted(acc.items(), key=lambda kv: -kv[1])
        kept = dict(ranked[:4])
        dropped = ranked[4:]

        for dj, dw in dropped:
            target: int | None = None
            # 1. Walk ancestors upward
            cur = parents[dj] if 0 <= dj < len(parents) else -1
            hops = 0
            while cur >= 0 and hops < len(parents):
                if cur in kept:
                    target = cur
                    break
                cur = parents[cur]
                hops += 1
            # 2. Fallback: sibling sharing the same parent (highest-weighted kept sibling)
            if target is None and 0 <= dj < len(parents) and parents[dj] >= 0:
                dp = parents[dj]
                sibs = [kj for kj in kept if 0 <= kj < len(parents) and parents[kj] == dp]
                if sibs:
                    target = max(sibs, key=lambda kj: kept[kj])
            if target is not None:
                kept[target] += dw

        final = sorted(kept.items(), key=lambda kv: -kv[1])[:4]
        tot = sum(w for _, w in final)
        if tot <= 0.0:
            out_j[vi, 0] = fallback_joint
            out_w[vi, 0] = 1.0
            continue
        for k, (kj, kw) in enumerate(final):
            out_j[vi, k] = kj
            out_w[vi, k] = float(kw / tot)

    return out_j, out_w


def _build_smoothing_matrix(
    n_verts: int,
    tri_v: np.ndarray,
    co: np.ndarray,
    vnorm: np.ndarray | None = None,
) -> tuple[sparse.csr_matrix, list[set[int]]]:
    """Build row-normalized sparse neighbor-averaging matrix weighted by inverse distance & normal continuity."""
    t = np.asarray(tri_v, dtype=np.int64)
    u = np.concatenate([t[:, 0], t[:, 1], t[:, 2]])
    v = np.concatenate([t[:, 1], t[:, 2], t[:, 0]])
    lo = np.minimum(u, v)
    hi = np.maximum(u, v)
    valid = lo != hi
    pairs = np.unique(np.stack([lo[valid], hi[valid]], axis=1), axis=0)
    eu, ev = pairs[:, 0], pairs[:, 1]

    raw_adj: list[set[int]] = [set() for _ in range(n_verts)]
    for a, b in zip(eu.tolist(), ev.tolist()):
        raw_adj[a].add(b)
        raw_adj[b].add(a)

    dist = np.linalg.norm(co[eu] - co[ev], axis=1)
    ew = 1.0 / np.maximum(dist, 0.25)
    if vnorm is not None:
        ndot = np.sum(vnorm[eu] * vnorm[ev], axis=1)
        ew = ew * np.where(ndot < 0.2, 0.15, 0.35 + 0.65 * np.maximum(0.0, ndot))

    rows = np.concatenate([eu, ev])
    cols = np.concatenate([ev, eu])
    vals = np.concatenate([ew, ew]).astype(np.float32)
    M = sparse.csr_matrix((vals, (rows, cols)), shape=(n_verts, n_verts), dtype=np.float32)
    row_tot = np.asarray(M.sum(axis=1)).ravel()
    inv_row = np.where(row_tot > 1e-8, 1.0 / np.maximum(row_tot, 1e-8), 0.0).astype(np.float32)
    M = sparse.diags(inv_row) @ M
    return M, raw_adj


def _estimate_vertex_normals(co: np.ndarray, tri_v: np.ndarray) -> np.ndarray:
    v0 = co[tri_v[:, 0]]
    v1 = co[tri_v[:, 1]]
    v2 = co[tri_v[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    vn = np.zeros_like(co, dtype=np.float64)
    np.add.at(vn, tri_v[:, 0], fn)
    np.add.at(vn, tri_v[:, 1], fn)
    np.add.at(vn, tri_v[:, 2], fn)
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-9)
    return vn


def _sample_vertex_metallic(
    n_verts: int,
    tri_v: np.ndarray,
    tri_l: np.ndarray,
    uv: np.ndarray,
    metallic_img: np.ndarray,
) -> np.ndarray:
    """Sample max metallic value [0..1] per vertex across all UV corners."""
    H, W = metallic_img.shape[:2]
    v_met = np.zeros(n_verts, dtype=np.float32)
    flat_v = tri_v.ravel()
    flat_l = tri_l.ravel()
    u = np.clip(uv[flat_l, 0], 0.0, 1.0)
    v = np.clip(1.0 - uv[flat_l, 1], 0.0, 1.0)
    px = np.clip(np.round(u * (W - 1)).astype(np.int64), 0, W - 1)
    py = np.clip(np.round(v * (H - 1)).astype(np.int64), 0, H - 1)
    vals = metallic_img[py, px].astype(np.float32)
    np.maximum.at(v_met, flat_v, vals)
    return v_met


def refine_garment_weights(
    co_soma: np.ndarray,
    tri_v: np.ndarray,
    joint_indices: np.ndarray,
    joint_weights: np.ndarray,
    joint_names: list[str],
    parent_indices: list[int],
    *,
    tri_l: np.ndarray | None = None,
    uv: np.ndarray | None = None,
    metallic_path: Path | None = None,
    metallic_img: np.ndarray | None = None,
    metallic_threshold: float = 0.45,
    smooth_iters: int = 8,
    midline_margin_cm: float = 1.5,
) -> tuple[np.ndarray, np.ndarray, dict]:
    """Refine garment skinning weights with semantic masks, fold-aware smoothing, auto rigid lock, and top-4 folding.

    Returns ``(j4, w4, stats)``.
    """
    co = np.asarray(co_soma, dtype=np.float64)
    nv = len(co)
    nj = len(joint_names)
    sidx = {n: i for i, n in enumerate(joint_names)}

    # Dense working weight matrix (nv, nj) — compact (~16 MB for 37k verts x 110 joints)
    W = np.zeros((nv, nj), dtype=np.float32)
    ji_in = np.asarray(joint_indices, dtype=np.int32)
    jw_in = np.asarray(joint_weights, dtype=np.float32)
    for k in range(ji_in.shape[1]):
        valid = (jw_in[:, k] > 1e-5) & (ji_in[:, k] >= 0) & (ji_in[:, k] < nj)
        rows = np.where(valid)[0]
        np.add.at(W, (rows, ji_in[rows, k]), jw_in[rows, k])

    # --- 1. Semantic Bone Exclusion Masks ---
    # 1a) Never allow Head / Neck1 / Neck2 weights on garments -> fold to Chest
    neck_ids = [sidx[n] for n in ("Head", "Neck1", "Neck2") if n in sidx]
    chest_id = sidx.get("Chest", sidx.get("Spine2", 0))
    neck_stripped = 0
    if neck_ids:
        neck_sum = W[:, neck_ids].sum(axis=1)
        neck_stripped = int((neck_sum > 1e-4).sum())
        W[:, chest_id] += neck_sum
        W[:, neck_ids] = 0.0

    # 1b) Block cross-side Left* <-> Right* bleed on limbs/legs/sleeves beyond midline_margin_cm
    #     In SOMA-X coordinates: +X is Character Left, -X is Character Right!
    left_ids = [i for i, n in enumerate(joint_names) if n.startswith("Left")]
    right_ids = [i for i, n in enumerate(joint_names) if n.startswith("Right")]
    mirror_map: dict[int, int] = {}
    for li in left_ids:
        rn = "Right" + joint_names[li][4:]
        if rn in sidx:
            mirror_map[li] = sidx[rn]
            mirror_map[sidx[rn]] = li
    hips_id = sidx.get("Hips", 0)

    cross_fixed = 0
    # Left side (x > +margin): strip Right* weights
    m_left_verts = np.where(co[:, 0] > midline_margin_cm)[0]
    if len(m_left_verts) and right_ids:
        bleed = W[np.ix_(m_left_verts, right_ids)]
        has_bleed = bleed.sum(axis=1) > 1e-4
        cross_fixed += int(has_bleed.sum())
        for ri in right_ids:
            col = W[m_left_verts, ri]
            nz = col > 1e-5
            if not np.any(nz):
                continue
            rows = m_left_verts[nz]
            # Redirect cross-side limb bleed to the matching same-side bone if it already carries weight,
            # else to Hips/Chest depending on height.
            mi = mirror_map.get(ri, hips_id)
            W[rows, mi] += col[nz]
            W[rows, ri] = 0.0

    # Right side (x < -margin): strip Left* weights
    m_right_verts = np.where(co[:, 0] < -midline_margin_cm)[0]
    if len(m_right_verts) and left_ids:
        bleed = W[np.ix_(m_right_verts, left_ids)]
        has_bleed = bleed.sum(axis=1) > 1e-4
        cross_fixed += int(has_bleed.sum())
        for li in left_ids:
            col = W[m_right_verts, li]
            nz = col > 1e-5
            if not np.any(nz):
                continue
            rows = m_right_verts[nz]
            mi = mirror_map.get(li, hips_id)
            W[rows, mi] += col[nz]
            W[rows, li] = 0.0

    # Normalize before smoothing
    row_sum = W.sum(axis=1, keepdims=True)
    zero_rows = row_sum[:, 0] <= 1e-6
    if np.any(zero_rows):
        W[zero_rows, hips_id] = 1.0
        row_sum[zero_rows, 0] = 1.0
    W /= row_sum

    # --- 2. Topology-Aware Fold Smoothing ---
    vnorm = _estimate_vertex_normals(co, tri_v)
    smooth_mat, raw_adj = _build_smoothing_matrix(nv, tri_v, co, vnorm)

    # Adaptive per-vertex smoothing factor: stronger on loose tunic/skirt/hip folds (0.42),
    # gentler on tight forearms/wrists/knees (0.18) so joint creases stay crisp.
    is_tight = (np.abs(co[:, 0]) > 28.0) | ((co[:, 1] > 42.0) & (co[:, 1] < 58.0))
    has_nbr = np.diff(smooth_mat.indptr) > 0
    alpha = np.where(has_nbr, np.where(is_tight, 0.18, 0.42), 0.0).astype(np.float32)[:, None]

    for _ in range(max(0, smooth_iters)):
        nbr_avg = smooth_mat @ W
        W_next = (1.0 - alpha) * W + alpha * nbr_avg
        # Re-enforce semantic masks after smoothing so nothing leaks back across seams!
        if neck_ids:
            W_next[:, chest_id] += W_next[:, neck_ids].sum(axis=1)
            W_next[:, neck_ids] = 0.0
        if len(m_left_verts) and right_ids:
            W_next[np.ix_(m_left_verts, right_ids)] = 0.0
        if len(m_right_verts) and left_ids:
            W_next[np.ix_(m_right_verts, left_ids)] = 0.0
        rs = W_next.sum(axis=1, keepdims=True)
        W = np.where(rs > 1e-6, W_next / np.maximum(rs, 1e-6), W)

    # --- 3. Automatic Rigid-Element Locking (Metallic Mask + Connected Clusters) ---
    if metallic_img is None and metallic_path is not None and metallic_path.is_file():
        metallic_img = np.asarray(Image.open(metallic_path).convert("L"), dtype=np.float32) / 255.0

    rigid_clusters: list[dict] = []
    if metallic_img is not None and tri_l is not None and uv is not None:
        v_met = _sample_vertex_metallic(nv, tri_v, tri_l, uv, metallic_img)
        # Expand 1 topological ring around high-metallic cores so metallic bevel edges stay rigid too
        core = v_met >= metallic_threshold
        met_mask = core.copy()
        for vi in np.where(core)[0]:
            for nb in raw_adj[vi]:
                if v_met[nb] >= metallic_threshold * 0.5:
                    met_mask[nb] = True

        # Find connected components of metallic vertices
        visited = np.zeros(nv, dtype=bool)
        twist_ids = {i for i, n in enumerate(joint_names) if "Twist" in n}
        for start in np.where(met_mask)[0]:
            if visited[start]:
                continue
            comp: list[int] = []
            q = deque([int(start)])
            visited[start] = True
            while q:
                cur = q.popleft()
                comp.append(cur)
                for nb in raw_adj[cur]:
                    if met_mask[nb] and not visited[nb]:
                        visited[nb] = True
                        q.append(nb)
            # Lock realistic discrete hardware pieces (buckles, clasps, rings, rivets, plates: 4..900 verts)
            if 4 <= len(comp) <= 900:
                comp_arr = np.array(comp, dtype=np.int64)
                mean_w = W[comp_arr].mean(axis=0)
                # Prefer non-twist structural bone for rigid hardware
                for ti in twist_ids:
                    if parents_valid := (0 <= ti < len(parent_indices) and parent_indices[ti] >= 0):
                        mean_w[parent_indices[ti]] += mean_w[ti]
                        mean_w[ti] = 0.0
                dom_bone = int(np.argmax(mean_w))
                W[comp_arr] = 0.0
                W[comp_arr, dom_bone] = 1.0
                rigid_clusters.append({
                    "verts": len(comp),
                    "bone": joint_names[dom_bone],
                    "center_cm": co[comp_arr].mean(axis=0).round(1).tolist(),
                })

    # --- 4. Hierarchical Top-4 Weight Folding ---
    # Extract up to 12 non-zero candidates per vertex, then fold hierarchically to top-4
    top_k = min(12, nj)
    order_k = np.argpartition(-W, top_k - 1, axis=1)[:, :top_k]
    wk = np.take_along_axis(W, order_k, axis=1)
    j4, w4 = fold_top4_weights(order_k, wk, parent_indices, min_weight=1e-4, fallback_joint=hips_id)

    stats = {
        "verts": nv,
        "neck_head_stripped": neck_stripped,
        "cross_side_fixed": cross_fixed,
        "smooth_iters": smooth_iters,
        "rigid_clusters": rigid_clusters,
        "rigid_verts_total": sum(c["verts"] for c in rigid_clusters),
    }
    return j4, w4, stats


def smooth_neck_twist_weights(
    co_soma: np.ndarray,
    joint_indices: np.ndarray,
    joint_weights: np.ndarray,
    joint_names: list[str],
    bind_transforms: np.ndarray,
) -> tuple[np.ndarray, np.ndarray]:
    """Re-distribute SOMA-X neck skin weights along a smooth Bernstein gradient (Neck1 -> Neck2 -> Head).

    SOMA-X's native neck weights concentrate almost all 60-deg head yaw into a narrow 3 cm band under
    the jaw (jumping from Neck1=0.45 / Neck2=0.17 at y=157 cm to Jaw=0.50 at y=160 cm), which creates
    a visual pinch under the jaw on head turns. Redistributing the neck-chain weight share via the
    quadratic Bernstein basis ``((1-t)^2, 2*t*(1-t), t^2)`` over ``(Neck1, Neck2, Head)`` (with ``Neck2``
    taking 50% twist) produces an exact linear twist angle ``theta(t) = t * theta_head`` across the full
    neck height while preserving Chest/Shoulder base weights at the collarbone.
    """
    sidx = {n: i for i, n in enumerate(joint_names)}
    if not all(k in sidx for k in ("Neck1", "Neck2", "Head")):
        return joint_indices, joint_weights

    n1_i, n2_i, hd_i = sidx["Neck1"], sidx["Neck2"], sidx["Head"]
    jaw_i = sidx.get("Jaw", -1)
    co = np.asarray(co_soma, dtype=np.float64)
    bt = np.asarray(bind_transforms, dtype=np.float64)
    y_n1 = float(bt[n1_i, 1, 3])
    y_lo = y_n1 - 1.5
    y_hi = max(y_n1 + 12.0, 163.5)

    ji_in = np.asarray(joint_indices, dtype=np.int32)
    jw_in = np.asarray(joint_weights, dtype=np.float64)
    nv, k_in = ji_in.shape
    k_out = max(k_in, 8)
    out_j = np.zeros((nv, k_out), dtype=np.int32)
    out_w = np.zeros((nv, k_out), dtype=np.float32)
    out_j[:, :k_in] = ji_in
    out_w[:, :k_in] = jw_in.astype(np.float32)

    neck_chain = {n1_i, n2_i, hd_i}
    if jaw_i >= 0:
        neck_chain.add(jaw_i)

    # Affect neck cylinder & upper trapezius transition (sy >= y_lo and |x| < 11.5 cm)
    neck_mask = (co[:, 1] >= y_lo) & (np.abs(co[:, 0]) < 11.5)
    for vi in np.where(neck_mask)[0]:
        acc: dict[int, float] = {}
        chain_w = 0.0
        for j, w in zip(ji_in[vi], jw_in[vi]):
            wf = float(w)
            if wf <= 1e-5:
                continue
            jj = int(j)
            if jj in neck_chain:
                chain_w += wf
            else:
                acc[jj] = acc.get(jj, 0.0) + wf
        if chain_w <= 1e-4:
            continue
        t = float(np.clip((co[vi, 1] - y_lo) / max(y_hi - y_lo, 1e-6), 0.0, 1.0))
        acc[n1_i] = acc.get(n1_i, 0.0) + chain_w * ((1.0 - t) ** 2)
        acc[n2_i] = acc.get(n2_i, 0.0) + chain_w * (2.0 * t * (1.0 - t))
        acc[hd_i] = acc.get(hd_i, 0.0) + chain_w * (t * t)
        pairs = sorted(acc.items(), key=lambda kv: -kv[1])[:k_out]
        tot = sum(w for _, w in pairs) or 1.0
        out_j[vi] = 0
        out_w[vi] = 0.0
        for k, (jj, ww) in enumerate(pairs):
            out_j[vi, k] = jj
            out_w[vi, k] = float(ww / tot)

    return out_j, out_w

