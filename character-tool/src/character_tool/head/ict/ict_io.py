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
