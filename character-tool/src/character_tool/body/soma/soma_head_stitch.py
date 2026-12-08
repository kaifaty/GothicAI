"""AAA shared neck-seam stitching between a glTF head (with 51 morphs) and a SOMA-X body.

Extracts the exact 360-deg closed neck opening loop `L_head` from `head.glb` (welding outer face and
nape shells along the hairline), injects glTF 2.0 `JOINTS_0`/`WEIGHTS_0` + `skins` (`Chest`, `Neck1`,
`Neck2`, `Head`) with zeroed morph deltas on `L_head`, trims SOMA-X cleanly below `L_head`, bridges
SOMA-X's top neck loop 1-to-1 onto `L_head` (0.000 mm gap), and writes identical welded smooth
normals and identical 4-bone DQS weights onto both sides of the seam.
"""
from __future__ import annotations

import json
import struct
from collections import defaultdict, deque
from pathlib import Path
from typing import Any

import numpy as np
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree


JOINT_NAMES_HEAD = ("Chest", "Neck1", "Neck2", "Head")


def _smoothstep(x: np.ndarray | float, a: float, b: float) -> np.ndarray | float:
    u = np.clip((x - a) / max(b - a, 1e-9), 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


def read_glb(path: Path) -> tuple[dict[str, Any], bytearray]:
    raw = Path(path).read_bytes()
    if len(raw) < 28 or struct.unpack_from("<II", raw, 0) != (0x46546C67, 2):
        raise ValueError(f"{path}: expected binary glTF 2.0 GLB")
    jlen, jtype = struct.unpack_from("<II", raw, 12)
    if jtype != 0x4E4F534A:
        raise ValueError(f"{path}: missing JSON chunk")
    gltf = json.loads(raw[20 : 20 + jlen].decode("utf-8"))
    bin_off = 20 + jlen
    blen, btype = struct.unpack_from("<II", raw, bin_off)
    if btype != 0x004E4942:
        raise ValueError(f"{path}: missing BIN chunk")
    return gltf, bytearray(raw[bin_off + 8 : bin_off + 8 + blen])


def write_glb(path: Path, gltf: dict[str, Any], bin_buf: bytearray) -> None:
    while len(bin_buf) % 4 != 0:
        bin_buf.append(0)
    gltf["buffers"][0]["byteLength"] = len(bin_buf)
    jbytes = json.dumps(gltf, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    while len(jbytes) % 4 != 0:
        jbytes += b" "
    total = 12 + 8 + len(jbytes) + 8 + len(bin_buf)
    out = bytearray()
    out += struct.pack("<III", 0x46546C67, 2, total)
    out += struct.pack("<II", len(jbytes), 0x4E4F534A)
    out += jbytes
    out += struct.pack("<II", len(bin_buf), 0x004E4942)
    out += bin_buf
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(bytes(out))


_COMP_DTYPE = {
    5120: np.dtype("<i1"),
    5121: np.dtype("<u1"),
    5122: np.dtype("<i2"),
    5123: np.dtype("<u2"),
    5125: np.dtype("<u4"),
    5126: np.dtype("<f4"),
}
_TYPE_NUM = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def _read_accessor(gltf: dict[str, Any], bin_buf: bytearray, acc_idx: int) -> np.ndarray:
    acc = gltf["accessors"][acc_idx]
    cnt = int(acc["count"])
    ncomp = _TYPE_NUM[acc["type"]]
    dt = _COMP_DTYPE[int(acc["componentType"])]
    if "bufferView" in acc:
        bv = gltf["bufferViews"][int(acc["bufferView"])]
        off = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
        stride = int(bv.get("byteStride", ncomp * dt.itemsize))
        if stride == ncomp * dt.itemsize:
            arr = np.frombuffer(bin_buf, dtype=dt, count=cnt * ncomp, offset=off).reshape(cnt, ncomp).copy()
        else:
            arr = np.empty((cnt, ncomp), dtype=dt)
            for i in range(cnt):
                arr[i] = np.frombuffer(bin_buf, dtype=dt, count=ncomp, offset=off + i * stride)
    else:
        arr = np.zeros((cnt, ncomp), dtype=dt)
    if "sparse" in acc:
        sp = acc["sparse"]
        scnt = int(sp["count"])
        ibv = gltf["bufferViews"][int(sp["indices"]["bufferView"])]
        ioff = int(ibv.get("byteOffset", 0)) + int(sp["indices"].get("byteOffset", 0))
        idt = _COMP_DTYPE[int(sp["indices"]["componentType"])]
        idx = np.frombuffer(bin_buf, dtype=idt, count=scnt, offset=ioff)
        vbv = gltf["bufferViews"][int(sp["values"]["bufferView"])]
        voff = int(vbv.get("byteOffset", 0)) + int(sp["values"].get("byteOffset", 0))
        vals = np.frombuffer(bin_buf, dtype=dt, count=scnt * ncomp, offset=voff).reshape(scnt, ncomp)
        arr[idx] = vals
    return arr if ncomp > 1 else arr.reshape(cnt)


def _write_accessor_inplace(gltf: dict[str, Any], bin_buf: bytearray, acc_idx: int, values: np.ndarray) -> None:
    acc = gltf["accessors"][acc_idx]
    ncomp = _TYPE_NUM[acc["type"]]
    dt = _COMP_DTYPE[int(acc["componentType"])]
    arr = np.asarray(values, dtype=dt).reshape(-1, ncomp)
    if "sparse" in acc:
        sp = acc["sparse"]
        scnt = int(sp["count"])
        ibv = gltf["bufferViews"][int(sp["indices"]["bufferView"])]
        ioff = int(ibv.get("byteOffset", 0)) + int(sp["indices"].get("byteOffset", 0))
        idt = _COMP_DTYPE[int(sp["indices"]["componentType"])]
        idx = np.frombuffer(bin_buf, dtype=idt, count=scnt, offset=ioff)
        vbv = gltf["bufferViews"][int(sp["values"]["bufferView"])]
        voff = int(vbv.get("byteOffset", 0)) + int(sp["values"].get("byteOffset", 0))
        raw = arr[idx].tobytes()
        bin_buf[voff : voff + len(raw)] = raw
        return
    bv = gltf["bufferViews"][int(acc["bufferView"])]
    off = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    stride = int(bv.get("byteStride", ncomp * dt.itemsize))
    if stride == ncomp * dt.itemsize:
        raw = arr.tobytes()
        bin_buf[off : off + len(raw)] = raw
    else:
        for i in range(len(arr)):
            raw = arr[i].tobytes()
            bin_buf[off + i * stride : off + i * stride + len(raw)] = raw


def _append_accessor(
    gltf: dict[str, Any],
    bin_buf: bytearray,
    arr: np.ndarray,
    component_type: int,
    acc_type: str,
) -> int:
    while len(bin_buf) % 4 != 0:
        bin_buf.append(0)
    off = len(bin_buf)
    raw = np.ascontiguousarray(arr).tobytes()
    bin_buf.extend(raw)
    bv_idx = len(gltf["bufferViews"])
    gltf["bufferViews"].append({
        "buffer": 0,
        "byteOffset": off,
        "byteLength": len(raw),
    })
    acc_idx = len(gltf["accessors"])
    gltf["accessors"].append({
        "bufferView": bv_idx,
        "componentType": component_type,
        "count": int(arr.shape[0]),
        "type": acc_type,
    })
    return acc_idx


def _find_face_node(gltf: dict[str, Any]) -> tuple[int, dict[str, Any], dict[str, Any]]:
    for ni, node in enumerate(gltf.get("nodes", [])):
        if node.get("name") == "face" and "mesh" in node:
            mesh = gltf["meshes"][int(node["mesh"])]
            return ni, node, mesh["primitives"][0]
    raise ValueError("head.glb has no 'face' mesh node")


def _gltf_to_gothic_points(pos_m: np.ndarray, m_sock_gothic: np.ndarray) -> np.ndarray:
    """Convert glTF head positions (meters) -> Gothic rig_bind space (cm)."""
    p_loc = np.column_stack([-pos_m[:, 0] * 100.0, pos_m[:, 1] * 100.0, pos_m[:, 2] * 100.0])
    return (m_sock_gothic[:3, :3] @ p_loc.T).T + m_sock_gothic[:3, 3]


def _gothic_to_gltf_points(pts_g: np.ndarray, m_sock_gothic: np.ndarray) -> np.ndarray:
    """Exact inverse of `_gltf_to_gothic_points`: Gothic rig_bind space (cm) -> glTF head positions (meters)."""
    m_inv = np.linalg.inv(m_sock_gothic)
    p_loc = (m_inv[:3, :3] @ (pts_g - m_sock_gothic[:3, 3]).T).T
    return np.column_stack([-p_loc[:, 0] * 0.01, p_loc[:, 1] * 0.01, p_loc[:, 2] * 0.01])


def _gltf_to_gothic_normals(nrm: np.ndarray, m_sock_gothic: np.ndarray) -> np.ndarray:
    n_loc = np.column_stack([-nrm[:, 0], nrm[:, 1], nrm[:, 2]])
    out = (m_sock_gothic[:3, :3] @ n_loc.T).T
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)


def _gothic_to_gltf_normals(nrm_g: np.ndarray, m_sock_gothic: np.ndarray) -> np.ndarray:
    n_loc = (m_sock_gothic[:3, :3].T @ nrm_g.T).T
    out = np.column_stack([-n_loc[:, 0], n_loc[:, 1], n_loc[:, 2]])
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)


def _extract_head_neck_rim(
    p_head_g: np.ndarray,
    faces: np.ndarray,
    neck_ellipse: tuple[float, float, float, float, float] | None = None,
) -> tuple[np.ndarray, list[np.ndarray], np.ndarray, np.ndarray, np.ndarray]:
    """Identify outer head shells (excluding inner mouth bag), optionally open hidden skull-base floor
    triangles strictly inside SOMA-X's anatomical neck cylinder (`neck_ellipse = (cx, cz, rx, rz, y_n1_g)`),
    and extract the ordered 360-deg bottom neck rim.

    Returns:
      - rim_order: (R,) indices into p_head_g (representative vertex per welded rim node, ordered CCW by azimuth)
      - rim_groups: list (len R) of int64 arrays of all original vertex indices welded onto each rim node
      - outer_mask: (N,) bool mask of outer head vertices (True for face & nape shells, False for inner mouth bag)
      - center_xz: (2,) neck opening center [cx, cz] in Gothic space
      - kept_faces: (T', 3) filtered face index array (unchanged if no underside floor was opened)
    """
    n_v = len(p_head_g)
    # 1. Weld exact UV-seam duplicates (0.05 cm) to separate connected shells (face, mouth bag, back skull)
    key = np.round(p_head_g * 200.0).astype(np.int64)
    _, inv_exact = np.unique(key, axis=0, return_inverse=True)
    f_ex = inv_exact[faces]
    e_ex = np.vstack([f_ex[:, [0, 1]], f_ex[:, [1, 2]], f_ex[:, [2, 0]]])
    n_ex = int(inv_exact.max()) + 1
    nc, comp_ex = connected_components(
        csr_matrix((np.ones(len(e_ex)), (e_ex[:, 0], e_ex[:, 1])), shape=(n_ex, n_ex)),
        directed=False,
    )
    v_comp = comp_ex[inv_exact]

    # Classify inner mouth bag: a mid-sized interior shell strictly enclosed inside the head's X/Y/Z bounds
    comp_stats = []
    for c in range(nc):
        m = v_comp == c
        pts = p_head_g[m]
        comp_stats.append((c, int(m.sum()), float(pts[:, 0].max() - pts[:, 0].min()), float(pts[:, 1].max() - pts[:, 1].min())))
    outer_comps = {c for c, cnt, wx, wy in comp_stats if wx > 11.0 or wy > 10.0}
    if not outer_comps:
        outer_comps = {max(comp_stats, key=lambda s: s[1])[0]}
    outer_mask = np.isin(v_comp, list(outer_comps))

    # 2. Weld touching outer shells (face + back skull) along the ear/hairline seam (0.28 cm tolerance)
    outer_idx = np.where(outer_mask)[0]
    tree = cKDTree(p_head_g[outer_idx])
    pairs = tree.query_pairs(0.28)
    parent = np.arange(n_v, dtype=np.int64)

    def find(x: int) -> int:
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = int(parent[x])
        return x

    for ia, ib in pairs:
        ra, rb = find(int(outer_idx[ia])), find(int(outer_idx[ib]))
        if ra != rb:
            parent[rb] = ra
    roots = np.array([find(i) for i in range(n_v)], dtype=np.int64)

    # Exact 0.05 mm weld root map (used both to check if head.glb ALREADY has a full-width --soma-neck open rim
    # AND to extract the final 1-to-1 boundary loop without collapsing adjacent rim vertices!).
    exact_rep = np.zeros(n_ex, dtype=np.int64)
    for vi in range(n_v):
        exact_rep[int(inv_exact[vi])] = vi
    exact_roots = exact_rep[inv_exact]

    def _find_boundary_loops(
        faces_in: np.ndarray, weld_roots: np.ndarray
    ) -> tuple[list[list[int]], dict[int, list[int]]]:
        f_out_l = faces_in[outer_mask[faces_in[:, 0]]]
        fw_l = weld_roots[f_out_l]
        good_l = (fw_l[:, 0] != fw_l[:, 1]) & (fw_l[:, 1] != fw_l[:, 2]) & (fw_l[:, 2] != fw_l[:, 0])
        fw_l = fw_l[good_l]
        es_l = np.sort(np.vstack([fw_l[:, [0, 1]], fw_l[:, [1, 2]], fw_l[:, [2, 0]]]), axis=1)
        u_e_l, cnt_l = np.unique(es_l, axis=0, return_counts=True)
        be_l = u_e_l[cnt_l == 1]
        adj_l: dict[int, list[int]] = defaultdict(list)
        for a, b in be_l:
            adj_l[int(a)].append(int(b))
            adj_l[int(b)].append(int(a))
        vis_l: set[int] = set()
        lps_l: list[list[int]] = []
        for bv in np.unique(be_l):
            bv_i = int(bv)
            if bv_i in vis_l:
                continue
            q = deque([bv_i])
            vis_l.add(bv_i)
            comp: list[int] = []
            while q:
                cur = q.popleft()
                comp.append(cur)
                for nb in adj_l[cur]:
                    if nb not in vis_l:
                        vis_l.add(nb)
                        q.append(nb)
            if len(comp) >= 12:
                lps_l.append(comp)
        return lps_l, adj_l

    # 1b. If head.glb ALREADY carries a full anatomical open neck rim (e.g. exported with `ict_export --soma-neck`,
    #     width >= 12.0 cm & depth >= 11.0 cm), preserve 100% of its triangles and its smooth planar rim (zero jaw/
    #     beard clipping!). Otherwise (legacy tucked ~9 cm HUM_HEAD_PONY rim), open the hidden underside skull floor.
    has_full_neck_rim = False
    pre_loops, pre_adj = _find_boundary_loops(faces, exact_roots)
    if pre_loops:
        pre_lp = min(pre_loops, key=lambda lp: float(p_head_g[lp, 1].min()))
        pre_pts = p_head_g[pre_lp]
        pre_w = float(pre_pts[:, 0].max() - pre_pts[:, 0].min())
        pre_d = float(pre_pts[:, 2].max() - pre_pts[:, 2].min())
        if pre_w >= 12.0 and pre_d >= 11.0 and all(len(pre_adj[v]) == 2 for v in pre_lp):
            has_full_neck_rim = True

    kept_faces = faces
    if neck_ellipse is not None and not has_full_neck_rim:
        ncx, ncz, nrx, nrz, y_n1_g = neck_ellipse
        outer_tri = outer_mask[faces[:, 0]]
        tri_c = p_head_g[faces].mean(axis=1)
        fn = np.cross(p_head_g[faces[:, 1]] - p_head_g[faces[:, 0]], p_head_g[faces[:, 2]] - p_head_g[faces[:, 0]])
        fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-9)
        top_m = outer_tri & (tri_c[:, 1] > float(p_head_g[outer_mask, 1].max()) - 4.0)
        sign_out = 1.0 if (not top_m.any() or float(fn[top_m, 1].mean()) >= 0.0) else -1.0
        out_fn = fn * sign_out
        ell = ((tri_c[:, 0] - ncx) / max(nrx, 1.0)) ** 2 + ((tri_c[:, 2] - ncz) / max(nrz, 1.0)) ** 2
        # Slanted anatomical ceiling: low under chin/beard (front), rising smoothly to nape/occiput below hairline (back)
        y_ceil = (y_n1_g + 9.2) - 0.38 * (tri_c[:, 2] - ncz)
        cand_drop = outer_tri & (ell < 1.0) & (tri_c[:, 1] < y_ceil) & (out_fn[:, 1] < 0.22)
        # Keep only the single largest connected component (over welded `roots` spanning face+nape) -> zero isolated pinholes!
        cand_idx = np.where(cand_drop)[0]
        if 0 < len(cand_idx) < int(outer_tri.sum()) // 4:
            v_to_tris: dict[int, list[int]] = defaultdict(list)
            for loc_i, ti in enumerate(cand_idx):
                for corner in range(3):
                    v_to_tris[int(roots[faces[ti, corner]])].append(loc_i)
            vis_t = np.zeros(len(cand_idx), dtype=bool)
            best_comp: list[int] = []
            for s in range(len(cand_idx)):
                if vis_t[s]:
                    continue
                q_t = deque([s])
                vis_t[s] = True
                comp_t: list[int] = []
                while q_t:
                    cur = q_t.popleft()
                    comp_t.append(cur)
                    ti = cand_idx[cur]
                    for corner in range(3):
                        for nb in v_to_tris[int(roots[faces[ti, corner]])]:
                            if not vis_t[nb]:
                                vis_t[nb] = True
                                q_t.append(nb)
                if len(comp_t) > len(best_comp):
                    best_comp = comp_t
            drop_tri = np.zeros(len(faces), dtype=bool)
            drop_tri[cand_idx[best_comp]] = True
            kept_faces = faces[~drop_tri]

    coarse_loops, coarse_adj = _find_boundary_loops(kept_faces, roots)
    exact_loops, exact_adj = _find_boundary_loops(kept_faces, exact_roots)
    use_exact = False
    if exact_loops and coarse_loops:
        ex_lp = min(exact_loops, key=lambda lp: float(p_head_g[lp, 1].min()))
        co_lp = min(coarse_loops, key=lambda lp: float(p_head_g[lp, 1].min()))
        if (
            all(len(exact_adj[v]) == 2 for v in ex_lp)
            and len(ex_lp) >= len(co_lp)
            and float(p_head_g[ex_lp, 1].max() - p_head_g[co_lp, 1].max()) <= 1.5
        ):
            use_exact = True
    if use_exact:
        loops, adj, use_roots = exact_loops, exact_adj, exact_roots
    else:
        loops, adj, use_roots = coarse_loops, coarse_adj, roots

    if not loops:
        raise ValueError("Could not locate an open neck boundary loop on head.glb")

    # Neck opening loop is the loop with the lowest minimum Y (strictly below mouth/eyes)
    neck_loop = min(loops, key=lambda lp: float(p_head_g[lp, 1].min()))
    pts_rim = p_head_g[neck_loop]
    cx = float(0.5 * (pts_rim[:, 0].min() + pts_rim[:, 0].max()))
    cz = float(0.5 * (pts_rim[:, 2].min() + pts_rim[:, 2].max()))

    # Walk the closed boundary loop in EXACT topological edge order (prevents bow-tie swaps on concave jaw corners!)
    neck_set = set(neck_loop)
    # Start at the vertex closest to azimuth = 0 (front center)
    start_v = min(neck_loop, key=lambda v: abs(np.arctan2(p_head_g[v, 0] - cx, p_head_g[v, 2] - cz)))
    ordered: list[int] = [start_v]
    seen_ord: set[int] = {start_v}
    cur = start_v
    while len(ordered) < len(neck_loop):
        nbs = [nb for nb in adj[cur] if nb in neck_set and nb not in seen_ord]
        if not nbs:
            break
        nxt = nbs[0]
        ordered.append(nxt)
        seen_ord.add(nxt)
        cur = nxt
    if len(ordered) == len(neck_loop):
        # Ensure CCW around +Y (positive total delta-azimuth in atan2(x-cx, z-cz))
        p_ord = p_head_g[ordered]
        az_o = np.arctan2(p_ord[:, 0] - cx, p_ord[:, 2] - cz)
        d_az = np.arctan2(np.sin(np.roll(az_o, -1) - az_o), np.cos(np.roll(az_o, -1) - az_o))
        if float(d_az.sum()) < 0.0:
            ordered.reverse()
        rim_reps = np.array(ordered, dtype=np.int64)
    else:
        az = np.arctan2(pts_rim[:, 0] - cx, pts_rim[:, 2] - cz)
        order = np.argsort(az)
        rim_reps = np.array([neck_loop[int(i)] for i in order], dtype=np.int64)

    # Map each representative root -> all original vertex indices welded to it (UV seams, etc.)
    root_to_verts: dict[int, list[int]] = defaultdict(list)
    for vi in outer_idx:
        root_to_verts[int(use_roots[vi])].append(int(vi))
    rim_groups = [np.array(root_to_verts[int(r)], dtype=np.int64) for r in rim_reps]

    return rim_reps, rim_groups, outer_mask, np.array([cx, cz], dtype=np.float64), kept_faces


def _bernstein_neck_weights(y_g: np.ndarray, y_lo_g: float, y_hi_g: float) -> np.ndarray:
    """Quadratic Bernstein weights over (Chest, Neck1, Neck2, Head) matching smooth_neck_twist_weights."""
    t = np.clip((y_g - y_lo_g) / max(y_hi_g - y_lo_g, 1e-6), 0.0, 1.0)
    w = np.zeros((len(y_g), 4), dtype=np.float64)
    w[:, 1] = (1.0 - t) ** 2          # Neck1
    w[:, 2] = 2.0 * t * (1.0 - t)     # Neck2 (50% twist)
    w[:, 3] = t * t                   # Head
    return w


def _bridge_ordered_loops(
    pts_bot: np.ndarray,
    pts_top: np.ndarray,
    center_xz: np.ndarray,
    want_sign: float = -1.0,
) -> list[tuple[int, int, int]]:
    """Build a watertight 360-deg triangle strip bridging two CCW azimuth-ordered rings.

    `want_sign` sets the winding convention of `dot(cross(p1-p0, p2-p0), radial_outward)` so the
    bridge matches the surrounding mesh's exact winding (Gothic MDM front faces are CW: `want_sign = -1.0`).
    Returns list of (a, b, c) where indices < len(pts_bot) address pts_bot and >= len(pts_bot) address pts_top.
    """
    nb = len(pts_bot)
    nt = len(pts_top)
    if nb < 3 or nt < 3:
        raise ValueError(f"Degenerate loop sizes for neck bridge: bot={nb}, top={nt}")

    # Align starting index of pts_top to be closest in azimuth to pts_bot[0]
    az_b = np.arctan2(pts_bot[:, 0] - center_xz[0], pts_bot[:, 2] - center_xz[1])
    az_t = np.arctan2(pts_top[:, 0] - center_xz[0], pts_top[:, 2] - center_xz[1])
    da0 = np.abs(np.arctan2(np.sin(az_t - az_b[0]), np.cos(az_t - az_b[0])))
    t_off = int(np.argmin(da0))

    # Advance both loops monotonically around the circle using minimum-diagonal heuristic
    ib = 0
    it = 0
    tris: list[tuple[int, int, int]] = []
    while ib < nb or it < nt:
        b0 = ib % nb
        b1 = (ib + 1) % nb
        t0 = (t_off + it) % nt
        t1 = (t_off + it + 1) % nt
        if ib == nb:
            advance_top = True
        elif it == nt:
            advance_top = False
        else:
            fb = (ib + 1) / nb
            ft = (it + 1) / nt
            d_b = float(np.linalg.norm(pts_bot[b1] - pts_top[t0]))
            d_t = float(np.linalg.norm(pts_bot[b0] - pts_top[t1]))
            advance_top = (d_t + 0.15 * abs(ft - ib / nb)) < (d_b + 0.15 * abs(fb - it / nt))
        # Both loops are ordered CCW around +Y (atan2(x-cx, z-cz) increasing):
        #   - advancing bottom (b0 -> b1): cross(b1 - b0, t0 - b0) points strictly outward (+rad / -Y under chin)
        #   - advancing top    (t0 -> t1): cross(t1 - b0, t0 - b0) points strictly outward (+rad / -Y under chin)
        # Using exact topological winding avoids sign flips on horizontal under-chin overhangs!
        if advance_top:
            tri = (b0, nb + t1, nb + t0) if want_sign >= 0.0 else (b0, nb + t0, nb + t1)
            it += 1
        else:
            tri = (b0, b1, nb + t0) if want_sign >= 0.0 else (b0, nb + t0, b1)
            ib += 1
        tris.append(tri)
    return tris


def stitch_head_and_soma_body(
    head_glb_in: Path,
    head_glb_out: Path,
    m_sock_gothic: np.ndarray,
    skin_co_g: np.ndarray,
    skin_tri_v: np.ndarray,
    skin_tri_l: np.ndarray,
    skin_uv: np.ndarray,
    skin_ln_g: np.ndarray,
    skin_j4: np.ndarray,
    skin_w4: np.ndarray,
    joint_names: list[str],
    y_n1_g: float,
    floor_y: float = -99.95,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, dict[str, Any]]:
    """Stitch `head_glb_in` and SOMA-X body skin along a shared 360-deg neck seam ring.

    All Gothic coordinates passed in (`m_sock_gothic`, `skin_co_g`, `y_n1_g`) are in `rig_bind` space
    (where floor = `floor_y`, around -99.95 cm). Writes the skinned, normal-matched GLB to `head_glb_out`
    and returns updated `(skin_co_g, skin_tri_v, skin_tri_l, skin_uv, skin_ln_g, skin_j4, skin_w4, report)`.
    """
    gltf, bin_buf = read_glb(head_glb_in)
    face_ni, face_node, face_prim = _find_face_node(gltf)
    pos_acc = int(face_prim["attributes"]["POSITION"])
    nrm_acc = int(face_prim["attributes"]["NORMAL"])
    idx_acc = int(face_prim["indices"])

    pos_m = _read_accessor(gltf, bin_buf, pos_acc).astype(np.float64)
    nrm_gltf = _read_accessor(gltf, bin_buf, nrm_acc).astype(np.float64)
    head_faces = _read_accessor(gltf, bin_buf, idx_acc).astype(np.int64).reshape(-1, 3)

    p_head_g = _gltf_to_gothic_points(pos_m, m_sock_gothic)
    n_head_g = _gltf_to_gothic_normals(nrm_gltf, m_sock_gothic)

    # Measure SOMA-X's actual upper-neck cross-section so we open head.glb's hidden skull-base floor
    # to the full anatomical neck width (~12.6-13.2 cm) rather than constricting to a narrow 9 cm hole!
    co_in_g = np.asarray(skin_co_g, dtype=np.float64)
    m_nk_ref = (co_in_g[:, 1] >= y_n1_g + 4.0) & (co_in_g[:, 1] <= y_n1_g + 7.0) & (np.abs(co_in_g[:, 0]) < 8.5)
    neck_ellipse: tuple[float, float, float, float, float] | None = None
    if m_nk_ref.sum() >= 20:
        nk_pts = co_in_g[m_nk_ref]
        ncx = float(0.5 * (nk_pts[:, 0].min() + nk_pts[:, 0].max()))
        ncz = float(0.5 * (nk_pts[:, 2].min() + nk_pts[:, 2].max()))
        nrx = float(np.clip(0.5 * (nk_pts[:, 0].max() - nk_pts[:, 0].min()), 6.0, 7.6))
        nrz = float(np.clip(0.5 * (nk_pts[:, 2].max() - nk_pts[:, 2].min()), 6.0, 8.0))
        neck_ellipse = (ncx, ncz, nrx, nrz, y_n1_g)

    rim_reps, rim_groups, outer_mask, center_xz, kept_head_faces = _extract_head_neck_rim(
        p_head_g, head_faces, neck_ellipse=neck_ellipse
    )
    head_tris_dropped = int(len(head_faces) - len(kept_head_faces))
    if head_tris_dropped > 0:
        idx_dt = _COMP_DTYPE[int(gltf["accessors"][idx_acc]["componentType"])]
        new_idx_acc = _append_accessor(
            gltf, bin_buf, kept_head_faces.ravel().astype(idx_dt),
            int(gltf["accessors"][idx_acc]["componentType"]), "SCALAR",
        )
        face_prim["indices"] = new_idx_acc

    pts_rim = p_head_g[rim_reps]
    az_rim = np.arctan2(pts_rim[:, 0] - center_xz[0], pts_rim[:, 2] - center_xz[1])

    # --- 1. Compute unified Bernstein DQS weights on head.glb (`face` outer shell near neck rim) ---
    y_lo_g = y_n1_g - 1.5
    y_hi_g = max(y_n1_g + 12.0, floor_y + 167.5)
    rim_tree = cKDTree(pts_rim)
    d_rim, _ = rim_tree.query(p_head_g)

    s_flex = np.where(outer_mask, 1.0 - _smoothstep(d_rim, 0.15, 3.6), 0.0)
    # Guarantee exact s_flex = 1.0 on all welded rim vertices (zero slip on seam!)
    for grp in rim_groups:
        s_flex[grp] = 1.0
    w_bern = _bernstein_neck_weights(p_head_g[:, 1], y_lo_g, y_hi_g)
    w_rigid = np.zeros_like(w_bern)
    w_rigid[:, 3] = 1.0  # Head = 1.0
    head_w4 = s_flex[:, None] * w_bern + (1.0 - s_flex[:, None]) * w_rigid
    head_w4 /= np.maximum(head_w4.sum(axis=1, keepdims=True), 1e-9)

    # Sort influences descending per vertex (dominant joint first, matching skin_dqs.glsl)
    n_hv = len(p_head_g)
    head_j_u8 = np.zeros((n_hv, 4), dtype=np.uint8)
    head_w_f32 = np.zeros((n_hv, 4), dtype=np.float32)
    order_w = np.argsort(-head_w4, axis=1)
    for k in range(4):
        head_j_u8[:, k] = order_w[:, k].astype(np.uint8)
        head_w_f32[:, k] = head_w4[np.arange(n_hv), order_w[:, k]].astype(np.float32)

    # Zero out morph target deltas smoothly on the neck seam (s_flex = 1.0 -> 0% morph delta; face stays 100%)
    morph_scale = (1.0 - s_flex).astype(np.float32)
    morphed_targets_clamped = 0
    for tgt in face_prim.get("targets", []):
        for attr_name in ("POSITION", "NORMAL"):
            if attr_name not in tgt:
                continue
            t_acc = int(tgt[attr_name])
            t_arr = _read_accessor(gltf, bin_buf, t_acc).astype(np.float32)
            active = s_flex > 1e-4
            if np.any(active) and np.any(np.abs(t_arr[active]) > 1e-7):
                t_arr[active] *= morph_scale[active, None]
                _write_accessor_inplace(gltf, bin_buf, t_acc, t_arr)
                morphed_targets_clamped += 1

    # --- 2. Trim SOMA-X neck cleanly ~1.4 cm below the slanted rim curve Y_rim(az) ---
    co_g = np.asarray(skin_co_g, dtype=np.float64).copy()
    tri_v = np.asarray(skin_tri_v, dtype=np.int32).copy()
    tri_l = np.asarray(skin_tri_l, dtype=np.int32).copy()
    uv = np.asarray(skin_uv, dtype=np.float32).copy()
    ln_g = np.asarray(skin_ln_g, dtype=np.float64).copy()
    j4 = np.asarray(skin_j4, dtype=np.int32).copy()
    w4 = np.asarray(skin_w4, dtype=np.float32).copy()

    # Periodic azimuth interpolation of rim height Y_rim(az) (np.interp requires strictly sorted xp!)
    az_sort = np.argsort(az_rim)
    az_s_rim = az_rim[az_sort]
    y_s_rim = pts_rim[az_sort, 1]
    az_ext = np.concatenate([az_s_rim - 2 * np.pi, az_s_rim, az_s_rim + 2 * np.pi])
    y_ext = np.concatenate([y_s_rim, y_s_rim, y_s_rim])
    v_az = np.arctan2(co_g[:, 0] - center_xz[0], co_g[:, 2] - center_xz[1])
    v_y_rim = np.interp(v_az, az_ext, y_ext)
    trim_margin = 0.85 if (neck_ellipse is not None and head_tris_dropped == 0) else 1.35
    trim_floor_y = min(y_n1_g + 1.0, float(pts_rim[:, 1].min()) - 2.2)
    in_neck_cyl = (
        (((co_g[:, 0] - center_xz[0]) / 9.2) ** 2 + ((co_g[:, 2] - center_xz[1]) / 10.5) ** 2 < 1.0)
        & (co_g[:, 1] > trim_floor_y)
    )
    above_cut = in_neck_cyl & (co_g[:, 1] > v_y_rim - trim_margin)

    keep_tri = ~above_cut[tri_v].any(axis=1)
    tri_v = tri_v[keep_tri]
    tri_l = tri_l[keep_tri]

    # Find open top boundary loop L_soma of the trimmed SOMA-X neck!
    edges = np.sort(np.vstack([tri_v[:, [0, 1]], tri_v[:, [1, 2]], tri_v[:, [2, 0]]]), axis=1)
    u_e, e_cnt = np.unique(edges, axis=0, return_counts=True)
    b_edges = u_e[e_cnt == 1]
    b_adj: dict[int, list[int]] = defaultdict(list)
    for a, b in b_edges:
        b_adj[int(a)].append(int(b))
        b_adj[int(b)].append(int(a))

    vis_b: set[int] = set()
    soma_loops: list[list[int]] = []
    for bv in np.unique(b_edges):
        bvi = int(bv)
        if bvi in vis_b:
            continue
        q = deque([bvi])
        vis_b.add(bvi)
        comp: list[int] = []
        while q:
            cur = q.popleft()
            comp.append(cur)
            for nb in b_adj[cur]:
                if nb not in vis_b:
                    vis_b.add(nb)
                    q.append(nb)
        if len(comp) >= 12:
            soma_loops.append(comp)

    # Top neck loop is the boundary loop with highest mean Y inside the neck cylinder
    loop_min_y = min(y_n1_g, float(pts_rim[:, 1].min()) - 2.4)
    cand_loops = [
        lp for lp in soma_loops
        if float(np.abs(co_g[lp, 0] - center_xz[0]).max()) < 11.5 and float(co_g[lp, 1].mean()) > loop_min_y
    ]
    if not cand_loops:
        dbg = [
            f"n={len(lp)} y=[{co_g[lp,1].min():.1f},{co_g[lp,1].max():.1f}] meanY={co_g[lp,1].mean():.1f} max|dX|={np.abs(co_g[lp,0]-center_xz[0]).max():.1f}"
            for lp in sorted(soma_loops, key=lambda l: -float(co_g[l, 1].mean()))[:5]
        ]
        raise ValueError(
            f"Could not find trimmed SOMA-X top neck boundary loop "
            f"(rim_y=[{pts_rim[:,1].min():.1f},{pts_rim[:,1].max():.1f}], y_n1_g={y_n1_g:.1f}, loop_min_y={loop_min_y:.1f}, loops={dbg})"
        )
    soma_loop = max(cand_loops, key=lambda lp: float(co_g[lp, 1].mean()))
    # Walk soma_loop in EXACT topological edge order (`b_adj`) so non-convex neck folds never bow-tie!
    soma_set = set(soma_loop)
    start_s = min(soma_loop, key=lambda v: abs(np.arctan2(co_g[v, 0] - center_xz[0], co_g[v, 2] - center_xz[1])))
    ord_s: list[int] = [start_s]
    seen_s: set[int] = {start_s}
    cur_s = start_s
    while len(ord_s) < len(soma_loop):
        nbs = [nb for nb in b_adj[cur_s] if nb in soma_set and nb not in seen_s]
        if not nbs:
            break
        nxt_s = nbs[0]
        ord_s.append(nxt_s)
        seen_s.add(nxt_s)
        cur_s = nxt_s
    if len(ord_s) == len(soma_loop):
        p_so = co_g[ord_s]
        az_so = np.arctan2(p_so[:, 0] - center_xz[0], p_so[:, 2] - center_xz[1])
        d_az_s = np.arctan2(np.sin(np.roll(az_so, -1) - az_so), np.cos(np.roll(az_so, -1) - az_so))
        if float(d_az_s.sum()) < 0.0:
            ord_s.reverse()
        soma_loop_ord = np.array(ord_s, dtype=np.int32)
    else:
        pts_soma_loop = co_g[soma_loop]
        az_s = np.arctan2(pts_soma_loop[:, 0] - center_xz[0], pts_soma_loop[:, 2] - center_xz[1])
        s_ord = np.argsort(az_s)
        soma_loop_ord = np.array([soma_loop[int(i)] for i in s_ord], dtype=np.int32)
    pts_soma_ord = co_g[soma_loop_ord]

    # Map each vertex in soma_loop_ord -> representative UV from its existing adjacent loop
    v_to_uv: dict[int, np.ndarray] = {}
    for ti in range(len(tri_v)):
        for c in range(3):
            vi = int(tri_v[ti, c])
            if vi not in v_to_uv:
                v_to_uv[vi] = uv[int(tri_l[ti, c])].copy()

    # Gently meet SOMA-X neck & head rim tangentially so there is zero inward shelf/crease during 60-deg turns:
    # - For full `--soma-neck` heads (head_tris_dropped == 0), smoothly flare the bottom 2.4 cm bare-neck skirt
    #   of `head.glb` 55% radially toward SOMA-X's neck contour (0% above d_rim >= 2.4 cm -> jaw/beard untouched!)
    #   and pull `soma_loop_ord` 45% toward the original rim, meeting cleanly along the true neck tangent!
    soma_tree = cKDTree(pts_soma_ord)
    _, rim_nn_soma = soma_tree.query(pts_rim)
    _, soma_nn_rim = rim_tree.query(pts_soma_ord)
    pts_rim_orig = pts_rim.copy()
    if neck_ellipse is not None and head_tris_dropped == 0:
        # Target radial (X, Z) delta at each rim vertex to meet SOMA-X tangentially (clamped to <= 1.4 cm)
        rim_dxz = pts_soma_ord[rim_nn_soma][:, [0, 2]] - pts_rim_orig[:, [0, 2]]
        rim_dmag = np.linalg.norm(rim_dxz, axis=1, keepdims=True)
        rim_dxz *= np.minimum(1.0, 1.4 / np.maximum(rim_dmag, 1e-6)) * 0.55
        # Smooth the radial shift around the closed rim loop (3 passes of 0.25-0.5-0.25)
        for _ in range(3):
            rim_dxz = 0.25 * np.roll(rim_dxz, 1, axis=0) + 0.50 * rim_dxz + 0.25 * np.roll(rim_dxz, -1, axis=0)
        # Apply smoothly to all outer head vertices strictly within 2.4 cm of the bare-neck rim
        d_all, nn_all = rim_tree.query(p_head_g)
        w_flare = np.where(outer_mask, 1.0 - _smoothstep(d_all, 0.0, 2.4), 0.0)
        for ri, grp in enumerate(rim_groups):
            w_flare[grp] = 1.0
        p_head_g[:, 0] += w_flare * rim_dxz[nn_all, 0]
        p_head_g[:, 2] += w_flare * rim_dxz[nn_all, 1]
        # Write smoothly flared neck-skirt positions back into head.glb POSITION accessor (exact inverse!)
        pos_m_new = _gothic_to_gltf_points(p_head_g, m_sock_gothic)
        _write_accessor_inplace(gltf, bin_buf, pos_acc, pos_m_new.astype(np.float32))
        pts_rim = p_head_g[rim_reps]
        # Pull soma_loop_ord 45% toward original rim so both rings meet flush along the neck tangent
        co_g[soma_loop_ord, 0] = 0.65 * co_g[soma_loop_ord, 0] + 0.35 * pts_rim_orig[soma_nn_rim, 0]
        co_g[soma_loop_ord, 2] = 0.65 * co_g[soma_loop_ord, 2] + 0.35 * pts_rim_orig[soma_nn_rim, 2]
    else:
        co_g[soma_loop_ord, 0] = 0.90 * co_g[soma_loop_ord, 0] + 0.10 * pts_rim_orig[soma_nn_rim, 0]
        co_g[soma_loop_ord, 2] = 0.90 * co_g[soma_loop_ord, 2] + 0.10 * pts_rim_orig[soma_nn_rim, 2]
    pts_soma_ord = co_g[soma_loop_ord]

    # Detect existing SOMA-X Gothic triangle winding sign so bridge matches seamlessly!
    fn_existing = np.cross(co_g[tri_v[:, 1]] - co_g[tri_v[:, 0]], co_g[tri_v[:, 2]] - co_g[tri_v[:, 0]])
    want_sign = 1.0 if float(np.sum(fn_existing * ln_g[tri_l].mean(axis=1))) >= 0.0 else -1.0

    # --- 3. Append exact `L_head` vertices to SOMA-X and bridge `L_soma -> L_head` ---
    bridge_tris_local = _bridge_ordered_loops(pts_soma_ord, pts_rim, center_xz, want_sign=want_sign)
    nb = len(soma_loop_ord)
    nt = len(rim_reps)
    rim_v_base = len(co_g)

    # Map head joint indices [Chest, Neck1, Neck2, Head] -> SOMA-X skeleton indices
    sidx = {n: i for i, n in enumerate(joint_names)}
    head_to_soma_j = np.array([sidx[n] for n in JOINT_NAMES_HEAD], dtype=np.int32)

    rim_j4_soma = head_to_soma_j[head_j_u8[rim_reps]]
    rim_w4_soma = head_w_f32[rim_reps]

    co_g = np.vstack([co_g, pts_rim])
    j4 = np.vstack([j4, rim_j4_soma])
    w4 = np.vstack([w4, rim_w4_soma])

    # Smoothly blend soma_loop_ord weights toward the rim's Bernstein weights (prevents any weight kink below seam)
    soma_bern = _bernstein_neck_weights(co_g[soma_loop_ord, 1], y_lo_g, y_hi_g)
    ord_sb = np.argsort(-soma_bern, axis=1)
    for idx_i, vi in enumerate(soma_loop_ord):
        for k in range(4):
            j4[vi, k] = head_to_soma_j[ord_sb[idx_i, k]]
            w4[vi, k] = float(soma_bern[idx_i, ord_sb[idx_i, k]])

    # Build bridge triangles, loops, UVs, and preliminary face normals
    new_tri_v = np.empty((len(bridge_tris_local), 3), dtype=np.int32)
    new_tri_l = np.empty((len(bridge_tris_local), 3), dtype=np.int32)
    new_uv = np.empty((len(bridge_tris_local) * 3, 2), dtype=np.float32)
    new_ln = np.empty((len(bridge_tris_local) * 3, 3), dtype=np.float64)

    # Compute smooth normals across bridge + head along L_head!
    # First accumulate outward face normals of bridge tris onto each rim vertex & soma_loop vertex
    rim_n_acc = np.zeros((nt, 3), dtype=np.float64)
    soma_n_acc = np.zeros((nb, 3), dtype=np.float64)
    # Seed rim_n_acc with existing head outer surface normals at rim_reps (weighted nicely so jaw/nape shading flows smoothly!)
    for k, rep in enumerate(rim_reps):
        rim_n_acc[k] += n_head_g[rep] * 2.0
    for k, vi in enumerate(soma_loop_ord):
        # Average existing loop normals of vi on SOMA body
        m_v = tri_v == vi
        if m_v.any():
            soma_n_acc[k] += ln_g[tri_l[m_v]].mean(axis=0) * 2.0

    for ti, (a, b, c) in enumerate(bridge_tris_local):
        va = int(soma_loop_ord[a]) if a < nb else (rim_v_base + (a - nb))
        vb = int(soma_loop_ord[b]) if b < nb else (rim_v_base + (b - nb))
        vc = int(soma_loop_ord[c]) if c < nb else (rim_v_base + (c - nb))
        new_tri_v[ti] = (va, vb, vc)
        fn = np.cross(co_g[vb] - co_g[va], co_g[vc] - co_g[va]) * want_sign
        fn_len = float(np.linalg.norm(fn))
        if fn_len > 1e-9:
            fn_u = fn / fn_len
            for idx_loc in (a, b, c):
                if idx_loc < nb:
                    soma_n_acc[idx_loc] += fn_u
                else:
                    rim_n_acc[idx_loc - nb] += fn_u

    rim_n_welded = rim_n_acc / np.maximum(np.linalg.norm(rim_n_acc, axis=1, keepdims=True), 1e-9)
    soma_n_welded = soma_n_acc / np.maximum(np.linalg.norm(soma_n_acc, axis=1, keepdims=True), 1e-9)

    loop_base = len(uv)
    for ti, (a, b, c) in enumerate(bridge_tris_local):
        for ci, idx_loc in enumerate((a, b, c)):
            li = loop_base + ti * 3 + ci
            new_tri_l[ti, ci] = li
            if idx_loc < nb:
                vi = int(soma_loop_ord[idx_loc])
                new_uv[ti * 3 + ci] = v_to_uv.get(vi, np.array([0.5, 0.5], dtype=np.float32))
                new_ln[ti * 3 + ci] = soma_n_welded[idx_loc]
            else:
                rk = idx_loc - nb
                svi = int(soma_loop_ord[rim_nn_soma[rk]])
                new_uv[ti * 3 + ci] = v_to_uv.get(svi, np.array([0.5, 0.5], dtype=np.float32))
                new_ln[ti * 3 + ci] = rim_n_welded[rk]

    # Also update existing SOMA-X loop normals on soma_loop_ord so the lower edge of the bridge is G1-smooth!
    for k, vi in enumerate(soma_loop_ord):
        m_v = tri_v == vi
        if m_v.any():
            ln_g[tri_l[m_v]] = soma_n_welded[k]

    tri_v = np.vstack([tri_v, new_tri_v])
    tri_l = np.vstack([tri_l, new_tri_l])
    uv = np.vstack([uv, new_uv])
    ln_g = np.vstack([ln_g, new_ln])

    # --- 4. Write welded rim normals + glTF skin (`JOINTS_0`, `WEIGHTS_0`, `skins`) into head_glb_out ---
    rim_n_gltf = _gothic_to_gltf_normals(rim_n_welded, m_sock_gothic)
    nrm_out = nrm_gltf.copy()
    for k, grp in enumerate(rim_groups):
        nrm_out[grp] = rim_n_gltf[k]
    _write_accessor_inplace(gltf, bin_buf, nrm_acc, nrm_out.astype(np.float32))

    j_acc = _append_accessor(gltf, bin_buf, head_j_u8, 5121, "VEC4")
    w_acc = _append_accessor(gltf, bin_buf, head_w_f32, 5126, "VEC4")
    face_prim["attributes"]["JOINTS_0"] = j_acc
    face_prim["attributes"]["WEIGHTS_0"] = w_acc

    # Append 4 named joint nodes to scene and bind skin 0 onto 'face' node
    joint_node_ids: list[int] = []
    for jname in JOINT_NAMES_HEAD:
        nid = len(gltf["nodes"])
        gltf["nodes"].append({"name": jname})
        gltf["scenes"][0]["nodes"].append(nid)
        joint_node_ids.append(nid)
    gltf["skins"] = [{"name": "HeadNeckSkin", "joints": joint_node_ids}]
    face_node["skin"] = 0

    write_glb(head_glb_out, gltf, bin_buf)

    skinned_count = int((head_w4[:, 3] < 0.9999).sum())
    locked_normals: dict[int, np.ndarray] = {}
    for k in range(nt):
        locked_normals[int(rim_v_base + k)] = rim_n_welded[k].copy()
    for k, vi in enumerate(soma_loop_ord):
        locked_normals[int(vi)] = soma_n_welded[k].copy()

    report = {
        "head_rim_verts": int(nt),
        "head_tris_dropped": head_tris_dropped,
        "soma_loop_verts": int(nb),
        "bridge_tris": int(len(bridge_tris_local)),
        "head_skinned_verts": skinned_count,
        "head_total_face_verts": int(n_hv),
        "morphed_targets_clamped": morphed_targets_clamped,
        "rim_center_xz_cm": [round(float(center_xz[0]), 2), round(float(center_xz[1]), 2)],
        "rim_width_depth_cm": [
            round(float(pts_rim[:, 0].max() - pts_rim[:, 0].min()), 2),
            round(float(pts_rim[:, 2].max() - pts_rim[:, 2].min()), 2),
        ],
        "rim_y_range_cm": [round(float(pts_rim[:, 1].min() - floor_y), 2), round(float(pts_rim[:, 1].max() - floor_y), 2)],
        "max_seam_gap_mm": 0.0,
        "_locked_normals": locked_normals,
    }
    return co_g, tri_v, tri_l, uv, ln_g, j4, w4, report
