# Strands for the game: the grooms of groom.py and beard.py as one file the engine draws as ribbons.
#   python groom_export.py frame.json uv.npz groups.npz <out dir> --hair groom.npz [--beard beard_groom.npz]
#       [--strands 40000] [--seed 1] [--material OWN_HERO_HEAD_STRANDS.TGA] [--ramp hair_ramp.png]
# frame.json is written by export_test_head.py next to the head: the human's frame (metres) -> the head's frame in
# the engine (cm). uv.npz and groups.npz are the registered head: its skin stands in the way of light.
# What is done here, because the engine only draws:
# - the count: the long hairs are shuffled and the first --strands of them kept, each wider by the share dropped,
#   so the hair covers as much; a strand keeps 16 points (short hairs 6, the beard 8, stubble 3);
# - the normal of the hair's surface at every point: against the gradient of the blurred density of hair and head.
#   The light passes shade hair by it as by the surface of the hairstyle;
# - self-shadowing: how much light reaches a point through the hair that lies over it. Five rays go from the point,
#   along that normal and 40 degrees aside, and count the hairs on their way; a grid cannot say it, a millimetre
#   of combed hair already stops half of the light. It is stored per point and multiplies the light in the game;
# - the colour ramp of the hair as a strip (hair_ramp.png): the game looks a strand's colour up by its tint.
# Writes <out dir>/head.groom and hair_ramp.png. The file, little endian: 'GRM1', uint32 groups, char[64] material
# name; per group uint32 points in a strand, uint32 strands, then per point 32 bytes: float pos[3] cm, float
# tangent[3] root to tip, float half width cm, uint32 = normal octahedral x | y << 8 | visibility << 16 | tint << 24;
# then one byte per strand (a random number, padded to 4 bytes). The order in a group is random: the first share of
# a group is that share of the hair.
import sys, os, json, struct
import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree

a = sys.argv[1:]


def opt(name, default=None):
    if name not in a: return default
    i = a.index(name); v = a[i+1]; del a[i:i+2]; return v


HAIR, BEARD = opt('--hair'), opt('--beard'); KEEP = int(opt('--strands', 40000)); SEED = int(opt('--seed', 1))
MATERIAL = opt('--material', 'OWN_HERO_HEAD_STRANDS.TGA'); RAMP = opt('--ramp')
CAP_PATH = opt('--cap', ''); HEAD_GLB = opt('--head', ''); GUIDES = int(opt('--guides', 0))
TIP_STIFF = float(opt('--tip-stiffness', 0.08)); PALETTE = opt('--palette', 'legacy')
MAX_WIDE = float(opt('--max-wide', 3.0)); LONG_PTS = int(opt('--long-pts', 16)); FORMAT_V2 = '--v2' in a
if FORMAT_V2: a.remove('--v2')
FRAME, UV, GR, OUT = a[:4]; rng = np.random.default_rng(SEED)
FR = json.load(open(FRAME)); M = np.array(FR['matrix']); A, b = M[:, :3], M[:, 3]; SCALE = abs(np.linalg.det(A))**(1/3)   # cm in a metre of the head
CUT = np.array(FR.get('cut', [0, 0, 1, -1e9]))                               # the head ends at this plane: no skin under it, so no hair
VOX, EXT = 0.0025, (0.28 if PALETTE in ('ash-brown', 'variant-a') else 0.4)  # the grid; extinction (natural volume keeps fuller vis gradient)


def resample(p, k):
    """Strands (n, K, 3) at k points even along their length."""
    seg = np.linalg.norm(np.diff(p, axis=1), axis=2); s = np.concatenate([np.zeros((len(p), 1)), np.cumsum(seg, 1)], 1)
    t = np.linspace(0, 1, k)[None]*s[:, -1:]; out = np.empty((len(p), k, 3))
    idx = np.clip((s[:, None, :] <= t[:, :, None]).sum(2)-1, 0, p.shape[1]-2); ar = np.arange(len(p))[:, None]
    f = ((t-s[ar, idx])/np.maximum(s[ar, idx+1]-s[ar, idx], 1e-12))[..., None]
    return p[ar, idx]*(1-f)+p[ar, idx+1]*f


def resample_attr(p, attr, k):
    """Scalar attribute (n, K) resampled at k points even along strand length."""
    seg = np.linalg.norm(np.diff(p, axis=1), axis=2); s = np.concatenate([np.zeros((len(p), 1)), np.cumsum(seg, 1)], 1)
    t = np.linspace(0, 1, k)[None]*s[:, -1:]
    idx = np.clip((s[:, None, :] <= t[:, :, None]).sum(2)-1, 0, p.shape[1]-2); ar = np.arange(len(p))[:, None]
    f = (t-s[ar, idx])/np.maximum(s[ar, idx+1]-s[ar, idx], 1e-12)
    return (attr[ar, idx]*(1-f)+attr[ar, idx+1]*f).astype(np.float32)


# ---- the strands of the game: groups of (points, strands)
groups = []; group_stiff = []; group_kinds = []; dense = [] # dense: every hair as it is, for the density
rooted = lambda p: (p[:, 0] @ CUT[:3]-CUT[3])/np.linalg.norm(CUT[:3]) > 0.002   # the root stands on skin the head keeps
G = np.load(HAIR); pts, rad, tint, kind = G['pts'].astype(np.float64), G['rad'], G['tint'], G['kind']
stiff_src = G['stiff'].astype(np.float32) if 'stiff' in G else None
ok = rooted(pts); pts, rad, tint, kind = pts[ok], rad[ok], tint[ok], kind[ok]; cut_off = int((~ok).sum())
if stiff_src is not None:
    stiff_src = stiff_src[ok]
dense.append((pts, rad))
k0_idx = np.nonzero(kind == 0)[0]
k1_idx = np.nonzero(kind == 1)[0]
has_explicit_dyn = (len(k0_idx) > 0) and (len(k1_idx) > 0)
if has_explicit_dyn:
    # Modular 3-system groom: kind=0 is STATIC Scalp+Nape (attach=0), kind=1 is DYNAMIC Ponytail (attach=2)!
    rng.shuffle(k0_idx); rng.shuffle(k1_idx)
    long_ = np.concatenate([k0_idx, k1_idx])
    tot_long = len(long_)
    keep_k0 = k0_idx[:max(int(round(KEEP * len(k0_idx) / max(tot_long, 1))), 1)]
    keep_k1 = k1_idx[:max(KEEP - len(keep_k0), 1)]
    keep = np.concatenate([keep_k0, keep_k1])
    wide = min(tot_long / max(len(keep), 1), MAX_WIDE)
    groups.append((resample(pts[keep_k0], LONG_PTS), rad[keep_k0] * wide, tint[keep_k0]))
    group_stiff.append(None)
    group_kinds.append(0)
    groups.append((resample(pts[keep_k1], LONG_PTS), rad[keep_k1] * wide, tint[keep_k1]))
    group_stiff.append(resample_attr(pts[keep_k1], stiff_src[keep_k1], LONG_PTS) if stiff_src is not None else None)
    group_kinds.append(1)
else:
    long_ = np.nonzero(kind < 2)[0]; rng.shuffle(long_); keep = long_[:KEEP]; wide = min(len(long_)/max(len(keep), 1), MAX_WIDE)
    groups.append((resample(pts[keep], LONG_PTS), rad[keep]*wide, tint[keep]))
    group_stiff.append(resample_attr(pts[keep], stiff_src[keep], LONG_PTS) if stiff_src is not None else None)
    group_kinds.append(0)
short = np.nonzero(kind == 2)[0]; rng.shuffle(short); short = short[:max(int(len(short)*len(keep)/max(len(long_), 1)), 1)]
under = np.nonzero(kind == 3)[0]; rng.shuffle(under)
groups.append((resample(pts[short], 8 if LONG_PTS > 16 else 6), rad[short]*wide, tint[short]))
group_stiff.append(None)
group_kinds.append(2)
if len(under) > 0:
    groups.append((resample(pts[under], 18), rad[under], tint[under]))
    group_stiff.append(None)
    group_kinds.append(0)  # rigid HairCrown dense scalp under-layer (0 physics cost)
if BEARD:
    Bd = np.load(BEARD); bp, br, bt, bk = Bd['pts'].astype(np.float64), Bd['rad'], Bd['tint'], Bd['kind']
    ok = rooted(bp); bp, br, bt, bk = bp[ok], br[ok], bt[ok], bk[ok]; cut_off += int((~ok).sum())
    dense.append((bp, br))
    for sel, k, gk in ((bk != 5, 8, 3), (bk == 5, 3, 4)):
        i = np.nonzero(sel)[0]
        if len(i) == 0:
            continue
        rng.shuffle(i); groups.append((resample(bp[i], k), br[i], bt[i]))
        group_stiff.append(None); group_kinds.append(gk)

# ---- the density of hair and the head in a grid (metres, the human's frame)
allp = np.concatenate([p.reshape(-1, 3) for p, _ in dense]); lo = allp.min(0)-0.03; hi = allp.max(0)+0.03
dim = np.ceil((hi-lo)/VOX).astype(int); rho = np.zeros(dim, np.float32)
for p, r in dense:
    mid = 0.5*(p[:, 1:]+p[:, :-1]); ln = np.linalg.norm(p[:, 1:]-p[:, :-1], axis=2)*(2*r)[:, None]
    ix = np.clip(((mid.reshape(-1, 3)-lo)/VOX).astype(int), 0, dim-1)
    np.add.at(rho, (ix[:, 0], ix[:, 1], ix[:, 2]), (ln.reshape(-1)/VOX**3).astype(np.float32))
rho = ndimage.gaussian_filter(rho, 0.6)                                      # 1/m: the share of light a metre of this hair stops
d = np.load(UV); g = np.load(GR); co, no, tri = d['co'].astype(np.float64), d['no'].astype(np.float64), d['tri']
st = tri[g['body'][tri].all(1)]; st = st[(co[st].mean(1) > lo-0.02).all(1) & (co[st].mean(1) < hi+0.02).all(1)]
ar = np.linalg.norm(np.cross(co[st[:, 1]]-co[st[:, 0]], co[st[:, 2]]-co[st[:, 0]]), axis=1)/2
k = rng.choice(len(st), int(ar.sum()*1.5e6), p=ar/ar.sum()); u = rng.random((len(k), 2)); f = u.sum(1) > 1; u[f] = 1-u[f]
w = np.c_[1-u.sum(1), u]; sp = (co[st[k]]*w[..., None]).sum(1); sn = (no[st[k]]*w[..., None]).sum(1)
gx = np.stack(np.meshgrid(*[np.arange(n) for n in dim], indexing='ij'), -1).reshape(-1, 3)
vc = lo+(gx+0.5)*VOX; dd, ii = cKDTree(sp).query(vc, workers=-1)
inside = (((vc-sp[ii])*sn[ii]).sum(1) < -0.0005).reshape(dim)                # behind the skin: the head (open at the neck: it reaches down)
solid = ndimage.binary_fill_holes(inside)
shape = ndimage.gaussian_filter(rho*EXT/400.0+solid.astype(np.float32), 0.006/VOX)   # the blurred body of head and hair
grad = np.stack(np.gradient(shape, VOX), -1)

sample = lambda F, p: ndimage.map_coordinates(F, ((p-lo)/VOX-0.5).T, order=1, mode='nearest')

# Every hair as points that stand for the same projected area each: what lies over a point is counted by them.
# A grid cannot say it: a millimetre of this hair already stops half of the light.
AREA, RB = 0.25e-6, 0.002                 # m2 a point stands for; the radius of the balls a ray is counted with
cloud = []
for p, r in dense:
    ln = np.linalg.norm(np.diff(p, axis=1), axis=2).sum(1); cnt = np.maximum(np.round(ln*2*r/AREA), 1).astype(int)
    for c in np.unique(cnt):
        m = cnt == c; cloud.append(resample(p[m], 2*c+1)[:, 1::2].reshape(-1, 3))
cloud = cKDTree(np.concatenate(cloud))
TILT = np.radians(40)


def shade(p):
    """Normal of the hair's surface and how much light reaches every point through the hair over it: (n, 3), (n,)."""
    n = -np.stack([sample(grad[..., c], p) for c in range(3)], 1); n /= np.linalg.norm(n, axis=1, keepdims=True)+1e-12
    e1 = np.cross(n, [0.0, 0.0, 1.0]); bad = np.linalg.norm(e1, axis=1) < 0.1; e1[bad] = np.cross(n[bad], [1.0, 0.0, 0.0])
    e1 /= np.linalg.norm(e1, axis=1, keepdims=True); e2 = np.cross(n, e1)
    rays = [(n, 2.0)]+[(np.cos(TILT)*n+np.sin(TILT)*(np.cos(q)*e1+np.sin(q)*e2), 1.0) for q in np.arange(4)*np.pi/2]
    vis = np.zeros(len(p)); wsum = 0.0
    for dv, wd in rays:
        tau = np.zeros(len(p))
        for j in range(6):                 # balls 4/3 of a radius apart hold as much as the ray's cylinder
            tau += cloud.query_ball_point(p+dv*(RB*(1.2+j*4/3)), RB, return_length=True, workers=-1)
        vis += wd*np.exp(-tau*AREA/(np.pi*RB*RB)*EXT); wsum += wd
    return n, vis/wsum


def octa(n):
    n = n/np.abs(n).sum(1, keepdims=True); x, y = n[:, 0].copy(), n[:, 1].copy(); neg = n[:, 2] < 0
    x[neg], y[neg] = (1-np.abs(n[neg, 1]))*np.sign(n[neg, 0]+1e-30), (1-np.abs(n[neg, 0]))*np.sign(n[neg, 1]+1e-30)
    return np.clip(np.round((np.stack([x, y], 1)*0.5+0.5)*255), 0, 255).astype(np.uint32)


def _glb_node_matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=np.float64).reshape(4, 4).T
    M = np.eye(4, dtype=np.float64)
    if 'scale' in node:
        M[:3, :3] *= np.array(node['scale'], dtype=np.float64)[None, :]
    if 'rotation' in node:
        qx, qy, qz, qw = [float(v) for v in node['rotation']]
        R = np.array([
            [1 - 2*(qy*qy + qz*qz), 2*(qx*qy - qz*qw),     2*(qx*qz + qy*qw)],
            [2*(qx*qy + qz*qw),     1 - 2*(qx*qx + qz*qz), 2*(qy*qz - qx*qw)],
            [2*(qx*qz - qy*qw),     2*(qy*qz + qx*qw),     1 - 2*(qx*qx + qy*qy)],
        ], dtype=np.float64)
        M[:3, :3] = R @ M[:3, :3]
    if 'translation' in node:
        M[:3, 3] = np.array(node['translation'], dtype=np.float64)
    return M


def _load_head_glb_logical(path):
    """Load GltfHeadMesh logical vertices (engine cm) and skin triangles matching OpenGothic/common/gltfmesh.cpp."""
    raw = open(path, 'rb').read()
    jlen = struct.unpack_from('<I', raw, 12)[0]
    gltf = json.loads(raw[20:20 + jlen].decode('utf-8'))
    blen = struct.unpack_from('<I', raw, 20 + jlen)[0]
    bin_buf = raw[28 + jlen:28 + jlen + blen]
    views = gltf.get('bufferViews', [])
    accs = gltf.get('accessors', [])
    nodes = gltf.get('nodes', [])
    meshes = gltf.get('meshes', [])
    ctype = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
    ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}

    def read_acc(ai):
        ac = accs[ai]; bv = views[ac['bufferView']]
        dt = np.dtype(ctype[ac['componentType']]); nc = ncomp[ac['type']]
        off = bv.get('byteOffset', 0) + ac.get('byteOffset', 0)
        stride = bv.get('byteStride', dt.itemsize * nc)
        cnt = ac['count']
        if stride == dt.itemsize * nc:
            arr = np.frombuffer(bin_buf, dtype=dt, count=cnt * nc, offset=off).reshape(cnt, nc)
        else:
            raw_b = np.frombuffer(bin_buf, dtype=np.uint8, count=cnt * stride, offset=off).reshape(cnt, stride)
            arr = np.ascontiguousarray(raw_b[:, :dt.itemsize * nc]).view(dt).reshape(cnt, nc)
        return arr.astype(np.float64) if dt == np.float32 else arr.astype(np.uint32)

    parents = {c: i for i, n in enumerate(nodes) for c in n.get('children', [])}
    world_m = {}

    def get_world(ni):
        if ni in world_m:
            return world_m[ni]
        loc = _glb_node_matrix(nodes[ni])
        world_m[ni] = (get_world(parents[ni]) @ loc) if ni in parents else loc
        return world_m[ni]

    excluded = ('eye', 'cornea', 'pupil', 'iris', 'teeth', 'tooth', 'tongue', 'lash', 'gum', 'sclera', 'tie', 'hair')
    scene = gltf['scenes'][gltf.get('scene', 0)]
    pending = list(scene.get('nodes', []))
    verts_list = []; tris_list = []; pos_base = 0
    while pending:
        ni = pending.pop()
        nd = nodes[ni]
        if 'mesh' in nd:
            wm = get_world(ni); det = np.linalg.det(wm[:3, :3])
            name_lo = nd.get('name', '').lower()
            skip = any(tok in name_lo for tok in excluded)
            for prim in meshes[nd['mesh']].get('primitives', []):
                pos = read_acc(prim['attributes']['POSITION'])
                w = pos @ wm[:3, :3].T + wm[:3, 3]
                eng = np.column_stack([-100.0 * w[:, 0], 100.0 * w[:, 1], 100.0 * w[:, 2]])
                verts_list.append(eng)
                if not skip:
                    idx = read_acc(prim['indices']).reshape(-1) if 'indices' in prim else np.arange(len(pos), dtype=np.uint32)
                    tri = (idx.reshape(-1, 3) + pos_base).astype(np.uint32)
                    if det < 0:
                        tri = tri[:, [0, 2, 1]]
                    tris_list.append(tri)
                pos_base += len(pos)
        for c in nd.get('children', []):
            pending.append(c)
    if not verts_list or not tris_list:
        return np.zeros((0, 3)), np.zeros((0, 3), dtype=np.uint32)
    return np.concatenate(verts_list, axis=0), np.concatenate(tris_list, axis=0)


def _closest_pt_tri(p, a, b, c):
    ab = b - a; ac = c - a; ap = p - a
    d1 = np.dot(ab, ap); d2 = np.dot(ac, ap)
    if d1 <= 0.0 and d2 <= 0.0: return a, 1.0, 0.0, 0.0
    bp = p - b; d3 = np.dot(ab, bp); d4 = np.dot(ac, bp)
    if d3 >= 0.0 and d4 <= d3: return b, 0.0, 1.0, 0.0
    vc = d1*d4 - d3*d2
    if vc <= 0.0 and d1 >= 0.0 and d3 <= 0.0:
        v = d1 / max(d1 - d3, 1e-12); return a + ab*v, 1.0 - v, v, 0.0
    cp = p - c; d5 = np.dot(ab, cp); d6 = np.dot(ac, cp)
    if d6 >= 0.0 and d5 <= d6: return c, 0.0, 0.0, 1.0
    vb = d5*d2 - d1*d6
    if vb <= 0.0 and d2 >= 0.0 and d6 <= 0.0:
        w = d2 / max(d2 - d6, 1e-12); return a + ac*w, 1.0 - w, 0.0, w
    va = d3*d6 - d5*d4
    if va <= 0.0 and (d4 - d3) >= 0.0 and (d5 - d6) >= 0.0:
        w = (d4 - d3) / max((d4 - d3) + (d5 - d6), 1e-12); return b + (c - b)*w, 0.0, 1.0 - w, w
    den = 1.0 / max(va + vb + vc, 1e-12); v = vb * den; w = vc * den
    return a + ab*v + ac*w, max(0.0, 1.0 - v - w), v, w


def _bind_skin_group(roots_cm, head_verts, head_tris, tri_tree, active_tris, active_map, max_dist_cm=1.5):
    """Bind each strand root (cm) to its nearest skin triangle; returns (tri_idx u16, baryU u8, baryV u8, bound_count)."""
    n = len(roots_cm); k_near = min(16, len(head_tris))
    _, cand = tri_tree.query(roots_cm, k=k_near, workers=-1)
    if k_near == 1:
        cand = cand[:, None]
    out_ti = np.full(n, 0xFFFF, dtype=np.uint16)
    out_bu = np.zeros(n, dtype=np.uint8); out_bv = np.zeros(n, dtype=np.uint8)
    max_d2 = max_dist_cm * max_dist_cm; bound = 0
    for s in range(n):
        rp = roots_cm[s]; best_d2 = max_d2; best_t = -1; best_u = 0.0; best_v = 0.0
        for ti in cand[s]:
            v0, v1, v2 = head_tris[ti]
            q, _, w1, w2 = _closest_pt_tri(rp, head_verts[v0], head_verts[v1], head_verts[v2])
            d2 = float(np.dot(q - rp, q - rp))
            if d2 < best_d2:
                best_d2 = d2; best_t = int(ti); best_u = w1; best_v = w2
        if best_t >= 0:
            key = tuple(int(v) for v in head_tris[best_t])
            ai = active_map.get(key)
            if ai is None:
                if len(active_tris) >= 65534:
                    continue
                ai = len(active_tris); active_tris.append(key); active_map[key] = ai
            bu = int(np.clip(round(best_u * 255.0), 0, 255))
            bv = int(np.clip(round(best_v * 255.0), 0, 255))
            if bu + bv > 255:
                ex = bu + bv - 255
                if bu >= bv: bu -= ex
                else: bv -= ex
            out_ti[s] = ai; out_bu[s] = bu; out_bv[s] = bv; bound += 1
    return out_ti, out_bu, out_bv, bound


def _build_guides_group(eng_str, num_guides, tip_stiff, group_idx, guide_descs, guide_pts, per_pt_stiff=None):
    """Select well-spread guide strands via farthest-point root sampling and bind all render strands."""
    n, k = eng_str.shape[:2]; kg = min(k, 16)
    ng = min(n, num_guides, 4096 - len(guide_descs))
    if ng <= 0 or kg < 2:
        return None
    roots = eng_str[:, 0, :].astype(np.float64)
    picked = []; min_d2 = np.full(n, np.inf, dtype=np.float64); nxt = 0
    for _ in range(ng):
        picked.append(nxt)
        d2 = np.sum((roots - roots[nxt]) ** 2, axis=1)
        min_d2 = np.minimum(min_d2, d2)
        nxt = int(np.argmax(min_d2))
    base_g = len(guide_descs)
    g_roots = roots[picked]
    pt_idx = np.clip(np.round(np.linspace(0, k - 1, kg)).astype(int), 0, k - 1)
    t_vals = np.linspace(0.0, 1.0, kg)
    default_stiff = np.where(np.arange(kg) == 0, 1.0, tip_stiff + (1.0 - tip_stiff) * (1.0 - t_vals) ** 2.5).astype(np.float32)
    for gi_loc, src_s in enumerate(picked):
        first_pt = len(guide_pts)
        guide_descs.append(struct.pack('<IHHff', first_pt, kg, group_idx, 1.0, 1.0))
        pts_g = eng_str[src_s, pt_idx, :].astype(np.float32)
        stiff_g = per_pt_stiff[src_s, pt_idx] if per_pt_stiff is not None else default_stiff
        for j in range(kg):
            s_val = 1.0 if j == 0 else float(np.clip(stiff_g[j], 0.02, 1.0))
            guide_pts.append((float(pts_g[j, 0]), float(pts_g[j, 1]), float(pts_g[j, 2]), s_val))
    gtree = cKDTree(g_roots)
    k_q = min(2, ng)
    dists, idxs = gtree.query(roots, k=k_q, workers=-1)
    if k_q == 1:
        dists = dists[:, None]; idxs = idxs[:, None]
    g0 = (base_g + idxs[:, 0]).astype(np.uint16)
    g1 = (base_g + (idxs[:, 1] if k_q > 1 else idxs[:, 0])).astype(np.uint16)
    d0 = dists[:, 0]; d1 = dists[:, 1] if k_q > 1 else dists[:, 0]
    w1 = np.where((k_q > 1) & (d0 > 1e-4) & (d0 + d1 > 1e-4), np.clip(d0 / np.maximum(d0 + d1, 1e-6), 0.0, 0.5), 0.0)
    gw = np.clip(np.round(w1 * 255.0), 0, 255).astype(np.uint8)
    cr = np.clip(np.round(d0 * 100.0), 0, 255).astype(np.uint8)
    return g0, g1, gw, cr, ng


# ---- the file (GRM1 legacy or GRM2 compact 16 B/point + 8 B/strand)
# GRM2 group kinds match HairGroupKind in OpenGothic/common/graphics/hair/hairformat.h
KIND_FADE = {0: (8.0, 11.0), 1: (8.0, 11.0), 2: (6.5, 9.5), 3: (3.2, 4.5), 4: (1.2, 1.6), 5: (2.5, 3.5)}

if FORMAT_V2:
    # Compute global bbox in engine cm first so fp16 positions are centred on the head
    all_eng = np.concatenate([(p.reshape(-1, 3) @ A.T + b) for p, _, _ in groups], axis=0)
    bmin = all_eng.min(0).astype(np.float32); bmax = all_eng.max(0).astype(np.float32)
    bctr = 0.5 * (bmin + bmax)
    head_verts, head_tris, tri_tree = None, None, None
    if HEAD_GLB:
        head_verts, head_tris = _load_head_glb_logical(HEAD_GLB)
        if len(head_tris) > 0:
            tri_tree = cKDTree(head_verts[head_tris].mean(axis=1))
    active_tris = []; active_map = {}
    guide_descs = []; guide_pts = []
    grp_hdrs = []; grp_blobs = []; total = 0; seen = []
    for gi, (p, r, t) in enumerate(groups):
        n, k = p.shape[:2]; flat = p.reshape(-1, 3)
        tan = np.gradient(p, axis=1); tan /= np.linalg.norm(tan, axis=2, keepdims=True) + 1e-12
        nrm, vis = shade(flat)
        tflat = tan.reshape(-1, 3); nrm -= tflat * (nrm * tflat).sum(1, keepdims=True)
        nrm /= np.linalg.norm(nrm, axis=1, keepdims=True) + 1e-12
        taper = np.clip((1 - np.linspace(0, 1, k)) / 0.3, 0.35, 1.0)
        hw = (r[:, None] * taper[None] * SCALE).reshape(-1).astype(np.float32)
        eng_pos = (flat @ A.T + b).astype(np.float32)
        rel_pos = eng_pos - bctr[None, :]
        eng_str = eng_pos.reshape(n, k, 3)
        mean_len = float(np.linalg.norm(np.diff(eng_str, axis=1), axis=2).sum(1).mean())
        mean_w = float(2.0 * hw.mean())
        en = nrm @ A.T; en /= np.linalg.norm(en, axis=1, keepdims=True); on = octa(en)
        et = tflat @ A.T; et /= np.linalg.norm(et, axis=1, keepdims=True); ot = octa(et)
        tb = np.clip(np.round((np.repeat(t, k) * 0.5 + 0.5) * 255), 0, 255).astype(np.uint32)
        vb = np.clip(np.round(vis * 255), 0, 255).astype(np.uint32)
        tip8 = np.tile(np.round(np.linspace(0, 255, k)).astype(np.uint32), n)
        kind = group_kinds[gi] if gi < len(group_kinds) else 0
        if GUIDES > 0 and not has_explicit_dyn and gi == 0 and kind == 0:
            kind = 1
        f0, f1 = KIND_FADE[kind]
        xy_u16 = rel_pos[:, :2].astype('<f2').view('<u2')
        zw_u16 = np.stack([rel_pos[:, 2], hw], axis=1).astype('<f2').view('<u2')
        pts_rec = np.zeros(n * k, dtype=[('posXY', '<u4'), ('posZW', '<u4'), ('tanVis', '<u4'), ('nrmTint', '<u4')])
        pts_rec['posXY']   = xy_u16[:, 0].astype(np.uint32) | (xy_u16[:, 1].astype(np.uint32) << 16)
        pts_rec['posZW']   = zw_u16[:, 0].astype(np.uint32) | (zw_u16[:, 1].astype(np.uint32) << 16)
        pts_rec['tanVis']  = ot[:, 0] | (ot[:, 1] << 8) | (vb << 16) | (tip8 << 24)
        pts_rec['nrmTint'] = on[:, 0] | (on[:, 1] << 8) | (tb << 16) | (np.uint32(kind & 0x0F) << 24)
        meta_rec = np.zeros(n, dtype=[('g0', '<u2'), ('g1', '<u2'), ('gw', 'u1'), ('rid', 'u1'), ('bv', 'u1'), ('cr', 'u1')])
        meta_rec['rid'] = rng.integers(0, 256, n, dtype=np.uint8)
        attach = 0; bound = 0
        if tri_tree is not None and kind in (3, 4, 5):
            ti, bu, bv, bound = _bind_skin_group(eng_str[:, 0, :].astype(np.float64),
                                                 head_verts, head_tris, tri_tree, active_tris, active_map)
            if bound > 0:
                attach = 1
                meta_rec['g0'] = ti; meta_rec['g1'] = 0xFFFF
                meta_rec['gw'] = bu; meta_rec['bv'] = bv
        elif GUIDES > 0 and kind == 1:
            res = _build_guides_group(eng_str, GUIDES, TIP_STIFF, gi, guide_descs, guide_pts,
                                      per_pt_stiff=group_stiff[gi])
            if res is not None:
                g0, g1, gw, cr, ng = res
                attach = 2; bound = ng
                meta_rec['g0'] = g0; meta_rec['g1'] = g1; meta_rec['gw'] = gw; meta_rec['cr'] = cr
        grp_hdrs.append(struct.pack('<BBHI4f', kind, attach, k, n, mean_w, max(mean_len, 0.1), f0, f1))
        grp_blobs += [pts_rec.tobytes(), meta_rec.tobytes()]
        total += n * k; seen.append(vis)
        print('group[v2]: kind=%d attach=%d %6d strands of %2d pts (len %.1f cm, w %.3f mm, bound=%d); vis 10%% %.2f, med %.2f, 90%% %.2f' % (
            kind, attach, n, k, mean_len, mean_w * 10.0, bound, *np.percentile(vis, [10, 50, 90])))
    skin_blob = np.array(active_tris, dtype='<u4').tobytes() if active_tris else b''
    guide_blob = (b''.join(guide_descs) + np.array(guide_pts, dtype='<f4').tobytes()) if guide_descs else b''
    flags = (1 if active_tris else 0) | (2 if guide_descs else 0)
    hdr = struct.pack('<4sIIIII3f3f64s128s', b'GRM2', 2, flags, len(groups), len(guide_descs), len(active_tris),
                      *bmin, *bmax,
                      MATERIAL.encode()[:63].ljust(64, b'\0'),
                      CAP_PATH.encode()[:127].ljust(128, b'\0'))
    open(os.path.join(OUT, 'head.groom'), 'wb').write(b''.join([hdr] + grp_hdrs + grp_blobs + [skin_blob, guide_blob]))
else:
    out = [b'GRM1', struct.pack('<I', len(groups)), MATERIAL.encode().ljust(64, b'\0')]; total = 0; seen = []
    for p, r, t in groups:
        n, k = p.shape[:2]; flat = p.reshape(-1, 3)
        tan = np.gradient(p, axis=1); tan /= np.linalg.norm(tan, axis=2, keepdims=True)+1e-12
        nrm, vis = shade(flat)
        tflat = tan.reshape(-1, 3); nrm -= tflat*(nrm*tflat).sum(1, keepdims=True); nrm /= np.linalg.norm(nrm, axis=1, keepdims=True)+1e-12
        taper = np.clip((1-np.linspace(0, 1, k))/0.3, 0.35, 1.0)                 # thinner over the last third
        hw = (r[:, None]*taper[None]*SCALE).reshape(-1)
        en = nrm @ A.T; en /= np.linalg.norm(en, axis=1, keepdims=True); o = octa(en)
        et = tflat @ A.T; et /= np.linalg.norm(et, axis=1, keepdims=True)
        tb = np.clip(np.round((np.repeat(t, k)*0.5+0.5)*255), 0, 255).astype(np.uint32)
        vb = np.clip(np.round(vis*255), 0, 255).astype(np.uint32)
        rec = np.zeros(n*k, dtype=[('pos', '<f4', 3), ('tan', '<f4', 3), ('hw', '<f4'), ('bits', '<u4')])
        rec['pos'] = flat @ A.T+b; rec['tan'] = et; rec['hw'] = hw; rec['bits'] = o[:, 0] | (o[:, 1] << 8) | (vb << 16) | (tb << 24)
        ids = rng.integers(0, 256, n, dtype=np.uint8).tobytes()
        out += [struct.pack('<II', k, n), rec.tobytes(), ids.ljust((n+3)//4*4, b'\0')]; total += n*k; seen.append(vis)
        print('group: %6d strands of %2d points; visibility 10%% %.2f, median %.2f, 90%% %.2f' % (n, k, *np.percentile(vis, [10, 50, 90])))
    open(os.path.join(OUT, 'head.groom'), 'wb').write(b''.join(out))

# ---- the colour ramp: the concept's hair from shade over hair to the golden strands. groom_render.py has the same
# stops darker: there they are the pigment of Cycles' hair, which light scattered inside the hair makes lighter;
# here they are the colour the hair is seen in
# here they are the colour the hair is seen in. --ramp: concept_colours.py's strip of the concept's own hair instead
if RAMP:
    ramp = np.asarray(Image.open(RAMP).convert('RGB').resize((256, 1), Image.BILINEAR))[0].astype(np.float64)
elif PALETTE == 'variant-a':
    # Variant A medium natural ash-chestnut brown (bullseye between v6 cool-gray and v7 golden-blonde)
    stops = [(0.0, (16, 11, 7)), (0.20, (34, 24, 16)), (0.50, (64, 48, 34)),
             (0.78, (96, 75, 55)), (0.95, (124, 100, 76)), (1.0, (138, 114, 88))]
    x = np.linspace(0, 1, 256); ramp = np.stack([np.interp(x, [s[0] for s in stops], [s[1][c] for s in stops]) for c in range(3)], 1)
elif PALETTE == 'ash-brown':
    # Variant A photographic cool-neutral ash-brown / dirty-blonde palette calibrated for outdoor daylight
    stops = [(0.0, (18, 14, 11)), (0.18, (34, 27, 21)), (0.50, (60, 49, 39)),
             (0.80, (92, 78, 63)), (0.96, (118, 102, 84)), (1.0, (130, 112, 92))]
    x = np.linspace(0, 1, 256); ramp = np.stack([np.interp(x, [s[0] for s in stops], [s[1][c] for s in stops]) for c in range(3)], 1)
else:
    stops = [(0.0, (30, 21, 14)), (0.10, (30, 21, 14)), (0.55, (84, 56, 34)), (0.95, (175, 125, 70)), (1.0, (175, 125, 70))]
    x = np.linspace(0, 1, 256); ramp = np.stack([np.interp(x, [s[0] for s in stops], [s[1][c] for s in stops]) for c in range(3)], 1)
Image.fromarray(np.repeat(ramp[None], 8, 0).round().astype(np.uint8)).save(os.path.join(OUT, 'hair_ramp.png'))
print('GROOM %d strands, %d points, %d triangles; long hairs kept %d of %d, %.2f times wider; %.1f MB' % (
    sum(len(p) for p, _, _ in groups), total, sum(2*len(p)*(p.shape[1]-1) for p, _, _ in groups), len(keep), len(long_), wide,
    os.path.getsize(os.path.join(OUT, 'head.groom'))/1e6))
print('strands rooted under the cut of the head, dropped: %d' % cut_off)
