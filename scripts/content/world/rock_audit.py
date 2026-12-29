"""Offline rock diagnostics in metres, Y up. Requires NumPy and SciPy."""
import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import ConvexHull, QhullError, cKDTree


def _dot(a, b):
    return np.einsum('...i,...i->...', a, b)


def _mesh(points):
    t = np.asarray(points, dtype=float)
    if t.ndim != 3 or t.shape[1:] != (3, 3) or not len(t) or not np.isfinite(t).all():
        raise ValueError('Expected finite nonempty triangle positions (F, 3, 3)')
    v, ids = np.unique(t.reshape(-1, 3), axis=0, return_inverse=True)
    f = ids.reshape(-1, 3)
    directed = np.stack((f, np.roll(f, -1, axis=1)), axis=2).reshape(-1, 2)
    edges, first, count = np.unique(np.sort(directed, axis=1), axis=0,
                                    return_index=True, return_counts=True)
    border = {tuple(v[e].flat) for e in directed[first[count == 1]]}
    return v, f, directed, edges, count, border


def _near(tree, centres, radii):
    groups = tree.query_ball_point(centres, radii)
    return np.repeat(np.arange(len(groups)), list(map(len, groups))), np.concatenate(groups).astype(int)


def _components(f):
    # Link faces and corresponding corners across each common edge. Extra
    # corner components mean disconnected fans welded at a single position.
    corners = np.arange(f.size).reshape(f.shape)
    ends = np.stack((corners, np.roll(corners, -1, axis=1)), axis=2).reshape(-1, 2)
    ids = f.ravel()[ends]
    ends = np.take_along_axis(ends, np.argsort(ids, axis=1), axis=1)
    ids.sort(axis=1)
    order = np.lexsort(ids.T)
    same = (ids[order[1:]] == ids[order[:-1]]).all(1)
    a, b = ends[order[:-1][same]].ravel(), ends[order[1:][same]].ravel()

    def count(step):
        n = f.size // step
        graph = coo_matrix((np.ones(len(a)), (a//step, b//step)), shape=(n, n))
        return int(connected_components(graph, directed=False, return_labels=False))

    return count(3), count(1)-len(np.unique(f))


def _junctions(v, edges, eps):
    a, b = v[edges].transpose(1, 0, 2)
    i, j = _near(cKDTree(v), (a+b)/2, np.linalg.norm(b-a, axis=1)/2 + eps)
    d, p = (b-a)[i], v[j]-a[i]
    u = _dot(d, p) / np.maximum(_dot(d, d), eps**2)
    distance = np.linalg.norm(p-u[:, None]*d, axis=1)
    return int(np.count_nonzero((u > 0) & (u < 1) & (distance <= eps)
                                & (edges[i, 0] != j) & (edges[i, 1] != j)))


def _pierces(a, b, normal, eps):
    # A noncoplanar intersection ends on at least one edge. Ignore intersections
    # confined to an endpoint shared by the two triangles.
    hit = np.zeros(len(a), dtype=bool)
    height = _dot(a-b[:, :1], normal[:, None])
    height[(a[:, :, None] == b[:, None]).all(3).any(2)] = 0
    for k in range(3):
        p, q = a[:, k], a[:, k-1]
        delta = height[:, k]-height[:, k-1]
        u = np.divide(height[:, k], delta, out=np.zeros_like(delta), where=delta != 0)
        x = p + u[:, None]*(q-p)
        ok = (delta != 0) & (u >= 0) & (u <= 1)
        for j in range(3):
            y = b[:, j]
            ok &= _dot(np.cross(y-b[:, j-1], x-y), normal) >= -eps*np.linalg.norm(y-b[:, j-1], axis=1)
            ok &= _dot(x-y, x-y) > eps**2
        hit |= ok
    return hit


def _overlap(a, b, normal, eps):
    # Coplanar pairs: strict separation test on each in-plane edge normal.
    hit = np.ones(len(a), dtype=bool)
    for t in (a, b):
        for k in range(3):
            axis = np.cross(normal, t[:, k]-t[:, k-1])
            x, y = _dot(a, axis[:, None]), _dot(b, axis[:, None])
            hit &= np.minimum(x.max(1), y.max(1))-np.maximum(x.min(1), y.min(1)) > eps*np.linalg.norm(axis, axis=1)
    return hit


def _intersections(t, normals, eps):
    if not len(t):
        return 0
    lo, hi = t.min(1), t.max(1)
    centres = (lo+hi)/2
    radius = np.linalg.norm(hi-lo, axis=1)/2
    # The larger box's sphere spans both centres at twice its radius.
    i, j = _near(cKDTree(centres), centres, 2*radius + eps)
    keep = ((radius[i] > radius[j]) | ((radius[i] == radius[j]) & (i < j)))
    keep &= ((lo[i] <= hi[j]) & (lo[j] <= hi[i])).all(1)
    a, b = t[i[keep]], t[j[keep]]
    na, nb = normals[i[keep]], normals[j[keep]]
    flat = (np.abs(_dot(a-b[:, :1], nb[:, None])) <= eps).all(1)
    count = _overlap(a[flat], b[flat], na[flat], eps).sum()
    shared = (a[:, :, None] == b[:, None]).all(3).any(2).sum(1)
    test = ~flat & (shared < 2)
    return int(count + (_pierces(a[test], b[test], nb[test], eps)
                        | _pierces(b[test], a[test], na[test], eps)).sum())


def audit(triangles: np.ndarray, boundary=None) -> dict:
    """Compare an open patch to source triangles, or check a closed rock on Y=0.

    Weld exactly. Metric tolerance is 1e-9 of the largest extent (floor 1 nm).
    Exclude degenerate faces, shared vertices and coplanar edge-only contacts.
    LOD candidate means clean topology with interior vertices, before decimation.
    """
    v, f, directed, edges, count, border = _mesh(triangles)
    t = v[f]
    size = np.ptp(v, axis=0)
    eps = 1e-9*max(float(size.max()), 1.)
    sides = np.roll(t, -1, axis=1)-t
    lengths = np.linalg.norm(sides, axis=2)
    cross = np.cross(sides[:, 0], sides[:, 1])
    twice = np.linalg.norm(cross, axis=1)
    good = twice > eps*lengths.max(1)
    area = float(twice.sum()/2)
    angles = np.degrees(np.arctan2(twice[:, None], -_dot(sides, np.roll(sides, 1, axis=1)))).min(1)
    angles[~good] = 0
    duplicate = len(t)-len(np.unique(np.sort(f, axis=1), axis=0))
    _, freq = np.unique(directed, axis=0, return_counts=True)
    winding = int((freq > 1).sum())
    junctions = _junctions(v, edges, eps)
    intersections = _intersections(t[good], cross[good]/twice[good, None], eps)
    components, extra_fans = _components(f)
    closed = boundary is None
    watertight = bool(np.all(count == 2) and not extra_fans)
    clean = (good.all() and not (duplicate or winding or junctions or intersections)
             and not extra_fans and not np.any(count > 2))
    volume = support = margin = changed = None
    if closed:
        weights = _dot(t[:, 0], cross)/6
        volume = float(weights.sum())
        foot = (np.abs(t[:, :, 1]) <= eps).all(1)
        support = float(np.abs(cross[foot, 1]).sum()/2)
        if watertight and support > eps**2 and abs(volume) > eps**3:
            centre = weights @ t.sum(1)/(4*volume)
            try:
                hull = ConvexHull(t[foot].reshape(-1, 3)[:, ::2])
            except QhullError:
                margin = None
            else:
                margin = float(-(hull.equations[:, :2] @ centre[::2] + hull.equations[:, 2]).max())
        valid = (clean and watertight and components == 1 and volume > 0
                 and v[:, 1].min() >= -eps and margin is not None and margin > 0)
    else:
        _, source, _, _, _, original = _mesh(boundary)
        changed = len(border ^ original)
        valid = clean and changed == 0 and bool(border) and components == _components(source)[0]
    interior = len(v)-len(np.unique(edges[count == 1]))
    return dict(triangles=len(f), vertices=len(v), area_m2=area, triangles_m2=len(f)/area if area else None,
                size_x_m=float(size[0]), size_y_m=float(size[1]), size_z_m=float(size[2]),
                min_y_m=float(v[:, 1].min()), volume_m3=volume, support_m2=support, support_margin_m=margin,
                watertight=watertight, boundary_edges=len(border), boundary_changed=changed,
                components=components, extra_vertex_fans=extra_fans,
                nonmanifold_edges=int((count > 2).sum()), winding_errors=winding,
                degenerate=int((~good).sum()), duplicates=duplicate, t_junctions=junctions,
                self_intersections=intersections, min_angle_deg=float(angles.min()), slivers=int((angles < 5).sum()),
                lod_candidate=bool(valid and interior > 0), valid=bool(valid))
