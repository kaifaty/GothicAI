"""Clean loader and canonical utilities for ICT-FaceKit (MIT, USC ICT).

ICT-FaceKit neutral coordinate system:
  +X = subject's left, +Y = up, +Z = forward (nose), units = centimetres.
Canonical OpenGothic head-tool coordinate system:
  +X = subject's left, +Y = back (-Y = forward), +Z = up, units = metres.
Conversion:
  canonical_m(v_cm) = [v_x, -v_z, v_y] / 100.0
"""
import json
import os
import numpy as np

ICT_DEFAULT_DIR = os.path.expanduser('~/.local/share/gothic-ai/face-sources/ict-facekit/FaceXModel')

# Semantic vertex index ranges from ICT-FaceKit/README.md (26,719 total vertices)
PARTS = {
    'face':           (0, 9409),      # full face + ears + front neck (M_Face)
    'backhead':       (9409, 11248),  # cranium + back neck (M_BackHead)
    'mouth_socket':   (11248, 13294), # inner mouth cavity
    'eye_socket_l':   (13294, 13678),
    'eye_socket_r':   (13678, 14062),
    'gums_tongue':    (14062, 17039),
    'teeth':          (17039, 21451),
    'eye_l':          (21451, 23021), # sclera_l [21451:22221] + iris_l [22221:23021]
    'eye_r':          (23021, 24591), # sclera_r [23021:23791] + iris_r [23791:24591]
    'lacrimal_l':     (24591, 24795),
    'lacrimal_r':     (24795, 24999),
    'eye_blend_l':    (24999, 25023),
    'eye_blend_r':    (25023, 25047),
    'eye_occ_l':      (25047, 25199),
    'eye_occ_r':      (25199, 25351),
    'lashes_l':       (25351, 26035),
    'lashes_r':       (26035, 26719),
}

# Standard MediaPipe 478 -> 68 iBUG/dlib facial landmarks mapping (matches ICT idx_to_landmark_verts!)
MP_TO_IBUG68 = [
    # 0..16: jaw contour (viewer left = subject right -> chin -> viewer right = subject left)
    162, 234, 93, 132, 58, 172, 136, 150, 152, 379, 365, 397, 288, 361, 323, 454, 389,
    # 17..21: subject right brow (outer -> inner)
    70, 63, 105, 66, 107,
    # 22..26: subject left brow (inner -> outer)
    336, 296, 334, 293, 300,
    # 27..30: nose bridge -> tip
    168, 6, 197, 1,
    # 31..35: nose base / alar wings
    98, 97, 2, 326, 327,
    # 36..41: subject right eye (outer -> upper -> inner -> lower)
    33, 160, 158, 133, 153, 144,
    # 42..47: subject left eye (inner -> upper -> outer -> lower)
    362, 385, 387, 263, 373, 380,
    # 48..59: outer lip contour
    61, 40, 37, 0, 267, 270, 291, 321, 314, 17, 84, 91,
    # 60..67: inner lip contour
    78, 81, 13, 311, 308, 402, 14, 178,
]


def ict_cm_to_canon_m(v_cm):
    """Convert ICT (cm, +X left, +Y up, +Z fwd) -> canonical (m, +X left, -Y fwd, +Z up)."""
    return np.stack([v_cm[..., 0], -v_cm[..., 2], v_cm[..., 1]], axis=-1) * 0.01


def canon_m_to_ict_cm(v_m):
    """Inverse of ict_cm_to_canon_m."""
    return np.stack([v_m[..., 0], v_m[..., 2], -v_m[..., 1]], axis=-1) * 100.0


def load_obj_verts(path):
    """Fast vertex-only parser for ICT-FaceKit .obj files (returns (N, 3) float64)."""
    pts = []
    with open(path, 'r') as f:
        for line in f:
            if line.startswith('v '):
                p = line.split()
                pts.append((float(p[1]), float(p[2]), float(p[3])))
    return np.asarray(pts, dtype=np.float64)


def load_ict_mesh(ict_dir=ICT_DEFAULT_DIR):
    """Load ICT neutral mesh with full quad/tri topology, UVs, material tags, and vertex_indices.json."""
    obj_path = os.path.join(ict_dir, 'generic_neutral_mesh.obj')
    vi_path = os.path.join(ict_dir, 'vertex_indices.json')
    vi = json.load(open(vi_path, 'r'))

    verts, uvs = [], []
    faces_v, faces_uv, face_mats = [], [], []
    cur_m = 'M_Face'
    with open(obj_path, 'r') as f:
        for line in f:
            if line.startswith('v '):
                p = line.split()
                verts.append((float(p[1]), float(p[2]), float(p[3])))
            elif line.startswith('vt '):
                p = line.split()
                uvs.append((float(p[1]), float(p[2])))
            elif line.startswith('usemtl '):
                cur_m = line.split()[1].strip()
            elif line.startswith('f '):
                toks = line.split()[1:]
                fv = [int(t.split('/')[0]) - 1 for t in toks]
                ft = [int(t.split('/')[1]) - 1 for t in toks]
                faces_v.append(fv)
                faces_uv.append(ft)
                face_mats.append(cur_m)

    V = np.asarray(verts, dtype=np.float64)
    UV = np.asarray(uvs, dtype=np.float64)

    # Triangulate quads cleanly (preserving material & UV per triangle)
    tris_v, tris_uv, tri_mats = [], [], []
    for fv, ft, fm in zip(faces_v, faces_uv, face_mats):
        for k in range(1, len(fv) - 1):
            tris_v.append((fv[0], fv[k], fv[k + 1]))
            tris_uv.append((ft[0], ft[k], ft[k + 1]))
            tri_mats.append(fm)

    return {
        'verts_cm': V,
        'verts_m': ict_cm_to_canon_m(V),
        'uvs': UV,
        'polys_v': faces_v,
        'polys_uv': faces_uv,
        'poly_mats': face_mats,
        'tris_v': np.asarray(tris_v, dtype=np.int32),
        'tris_uv': np.asarray(tris_uv, dtype=np.int32),
        'tri_mats': np.asarray(tri_mats),
        'vi': vi,
        'ict_dir': ict_dir,
    }


def load_ict_identities(ict_dir=ICT_DEFAULT_DIR, n_modes=100):
    """Load ICT 100 PCA identity displacement modes (n_modes, N, 3) in cm relative to neutral."""
    neutral = load_obj_verts(os.path.join(ict_dir, 'generic_neutral_mesh.obj'))
    modes = []
    for i in range(n_modes):
        p = os.path.join(ict_dir, f'identity{i:03d}.obj')
        if not os.path.exists(p):
            break
        modes.append(load_obj_verts(p) - neutral)
    return np.asarray(modes, dtype=np.float64)


def ict_expr_to_arkit52(expr_deltas):
    """Map ICT-FaceKit's 53 expression deltas dict {ict_name: (N,3)} -> standard ARKit 52 camelCase dict.

    Combines browInnerUp_L+R -> browInnerUp and cheekPuff_L+R -> cheekPuff, renames _L/_R -> Left/Right.
    """
    out = {}
    for name, d in expr_deltas.items():
        if name in ('browInnerUp_L', 'browInnerUp_R'):
            out['browInnerUp'] = out.get('browInnerUp', 0.0) + d
        elif name in ('cheekPuff_L', 'cheekPuff_R'):
            out['cheekPuff'] = out.get('cheekPuff', 0.0) + d
        elif name.endswith('_L'):
            out[name[:-2] + 'Left'] = d
        elif name.endswith('_R'):
            out[name[:-2] + 'Right'] = d
        else:
            out[name] = d
    return out


def load_ict_expressions(ict_dir=ICT_DEFAULT_DIR):
    """Load ICT's 53 MIT expression displacements in cm relative to neutral -> ARKit 52 dict."""
    vi = json.load(open(os.path.join(ict_dir, 'vertex_indices.json'), 'r'))
    neutral = load_obj_verts(os.path.join(ict_dir, 'generic_neutral_mesh.obj'))
    raw = {}
    for name in vi['expressions']:
        p = os.path.join(ict_dir, f'{name}.obj')
        if os.path.exists(p):
            raw[name] = load_obj_verts(p) - neutral
    return ict_expr_to_arkit52(raw)


def part_mask(n_verts, *names):
    m = np.zeros(n_verts, dtype=bool)
    for name in names:
        a, b = PARTS[name]
        m[a:b] = True
    return m


def compute_vertex_normals(V, tris):
    v0, v1, v2 = V[tris[:, 0]], V[tris[:, 1]], V[tris[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    vn = np.zeros_like(V)
    for k in range(3):
        np.add.at(vn, tris[:, k], fn)
    return vn / np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12)


def _gltf_node_matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=np.float64).reshape(4, 4).T
    t = np.array(node.get('translation', [0.0, 0.0, 0.0]), dtype=np.float64)
    q = np.array(node.get('rotation', [0.0, 0.0, 0.0, 1.0]), dtype=np.float64)
    s = np.array(node.get('scale', [1.0, 1.0, 1.0]), dtype=np.float64)
    x, y, z, w = q
    R = np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ], dtype=np.float64)
    M = np.eye(4, dtype=np.float64)
    M[:3, :3] = R * s[None, :]
    M[:3, 3] = t
    return M


def _gltf_read_accessor(gltf, bin_data, acc_idx):
    acc = gltf['accessors'][acc_idx]
    bv = gltf['bufferViews'][acc['bufferView']]
    comp_map = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
    ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[acc['type']]
    dt = comp_map[acc['componentType']]
    byte_off = bv.get('byteOffset', 0) + acc.get('byteOffset', 0)
    stride = bv.get('byteStride', 0)
    item = np.dtype(dt).itemsize * ncomp
    count = acc['count']
    if stride in (0, item):
        arr = np.frombuffer(bin_data, dtype=dt, count=count * ncomp, offset=byte_off).reshape(count, ncomp)
    else:
        arr = np.empty((count, ncomp), dtype=dt)
        for i in range(count):
            arr[i] = np.frombuffer(bin_data, dtype=dt, count=ncomp, offset=byte_off + i * stride)
    return arr.squeeze(-1) if ncomp == 1 else arr


def tripo_glb_to_raw(glb_path, out_npz):
    """Convert a Tripo 3.5 GLB into raw.npz (vertices, faces, color) matching ict_bake.py's exact transform."""
    import io
    import struct
    from PIL import Image

    data = open(glb_path, 'rb').read()
    jlen = struct.unpack_from('<I', data, 12)[0]
    gltf = json.loads(data[20:20 + jlen].decode('utf-8'))
    blen = struct.unpack_from('<I', data, 20 + jlen)[0]
    bin_data = data[28 + jlen:28 + jlen + blen]

    nodes = gltf.get('nodes', [])
    parents = {}
    for pi, n in enumerate(nodes):
        for ci in n.get('children', []):
            parents[ci] = pi

    def world_mat(ni):
        chain = []
        cur = ni
        while cur is not None:
            chain.append(_gltf_node_matrix(nodes[cur]))
            cur = parents.get(cur)
        M = np.eye(4, dtype=np.float64)
        for m in reversed(chain):
            M = M @ m
        return M

    # Decode baseColorTexture per material (if present) for linear vertex colors
    mat_textures = {}
    for mi, mat in enumerate(gltf.get('materials', [])):
        pbr = mat.get('pbrMetallicRoughness', {})
        if 'baseColorTexture' in pbr:
            tex = gltf['textures'][pbr['baseColorTexture']['index']]
            im_def = gltf['images'][tex['source']]
            bv = gltf['bufferViews'][im_def['bufferView']]
            off = bv.get('byteOffset', 0)
            raw_bytes = bin_data[off:off + bv['byteLength']]
            im_rgb = np.asarray(Image.open(io.BytesIO(raw_bytes)).convert('RGB'), dtype=np.float32) / 255.0
            im_lin = np.where(im_rgb > 0.04045, ((im_rgb + 0.055) / 1.055) ** 2.4, im_rgb / 12.92).astype(np.float32)
            mat_textures[mi] = im_lin

    all_v, all_f, all_c = [], [], []
    v_base = 0
    for ni, node in enumerate(nodes):
        if 'mesh' not in node:
            continue
        M = world_mat(ni)
        mesh = gltf['meshes'][node['mesh']]
        for prim in mesh['primitives']:
            attrs = prim['attributes']
            pos = _gltf_read_accessor(gltf, bin_data, attrs['POSITION']).astype(np.float64)
            pos = (pos @ M[:3, :3].T) + M[:3, 3]
            idx = _gltf_read_accessor(gltf, bin_data, prim['indices']).astype(np.int32).reshape(-1, 3)
            mi = prim.get('material')
            if mi in mat_textures and 'TEXCOORD_0' in attrs:
                uv = _gltf_read_accessor(gltf, bin_data, attrs['TEXCOORD_0']).astype(np.float64)
                tex = mat_textures[mi]
                th, tw = tex.shape[:2]
                u = np.mod(uv[:, 0], 1.0)
                v = np.mod(uv[:, 1], 1.0)
                ix = np.clip(np.round(u * (tw - 1)).astype(np.int32), 0, tw - 1)
                iy = np.clip(np.round(v * (th - 1)).astype(np.int32), 0, th - 1)
                col = tex[iy, ix]
            elif 'COLOR_0' in attrs:
                c0 = _gltf_read_accessor(gltf, bin_data, attrs['COLOR_0']).astype(np.float32)
                col = c0[:, :3] / (255.0 if c0.max() > 1.5 else 1.0)
            else:
                col = np.full((len(pos), 3), 0.5, dtype=np.float32)
            all_v.append(pos)
            all_f.append(idx + v_base)
            all_c.append(col)
            v_base += len(pos)

    V = np.vstack(all_v)
    F = np.vstack(all_f).astype(np.int32)
    C = np.vstack(all_c).astype(np.float32)

    # Exact Tripo GLB (+X forward) -> raw.npz (+Z forward) rotation & 0.96 span normalization (matches ict_bake.py!)
    V = np.stack([-V[:, 2], V[:, 1], V[:, 0]], axis=1)
    lo, hi = V.min(0), V.max(0)
    ctr = 0.5 * (lo + hi)
    span = float((hi - lo).max())
    V_raw = ((V - ctr) / max(span, 1e-6) * 0.96).astype(np.float32)

    os.makedirs(os.path.dirname(os.path.abspath(out_npz)), exist_ok=True)
    np.savez(out_npz, vertices=V_raw, faces=F, color=C)
    print(f'TRIPO_GLB_TO_RAW: {os.path.basename(glb_path)} -> {out_npz} (verts={len(V_raw)}, tris={len(F)})', flush=True)
    return out_npz
