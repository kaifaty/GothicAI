"""Five offline rock constructions, metres, Y up. No changes to native cells."""
import numpy as np
from scipy.spatial import Delaunay

from rock_fields import field


def carve(xyz, distance, seed):
    """Subtract finite, slanted wedges from a solid and wear the cut lips."""
    x, y, z = xyz.T
    layer = y - .14*x + .06*z
    for rise, tilt, centre in np.random.default_rng(seed).uniform(
            [.25, -.22, -1.6], [.75, .22, 1.6], (5, 3)):
        # Fold the cutter across alternating beds. Negative is inside the cut.
        height = np.abs((layer + tilt*x + rise) % 1.55 - .775)
        wedge = np.maximum(height - .105 - .45*distance, .22*(np.abs(x-centre)-1.4))
        distance = np.maximum(distance, -wedge)
    # A shallow second set of cuts across the beds.
    crack = np.abs((x + .35*z - .32*y + seed*.17) % 1.9 - .95)
    return np.maximum(distance, .048 - crack + .55*distance)


def block_distance(xyz, seed):
    """A tapered rock with a shoulder above the foot. Positive outside."""
    x, y, z = xyz.T
    lean = np.random.default_rng(seed).uniform(-.12, .12)
    shoulder = np.clip((y - 1.25)*3, 0, 1) * np.clip((2.5-y)*2, 0, 1)
    q = np.stack((np.abs(x + lean*y) - 2.85 + .21*y,
                  np.abs(y - 1.7) - 1.95 + .14*x - .06*z,
                  np.abs(z + .18*shoulder) - 1.86 + .15*y), axis=1) + .36
    distance = np.linalg.norm(np.maximum(q, 0), axis=1) + np.minimum(0, q.max(axis=1)) - .36
    exposure = .35 + .65*np.clip(1 - (np.abs(y - 1.7)-1.3), 0, 1)
    return distance, exposure


def refine(v, f, seed):
    """Split long edges once on both sides, then project their new points."""
    for _ in range(2):
        points = list(v)
        splits = {}
        for face in f:
            for i, j in zip(face, np.roll(face, -1)):
                edge = tuple(sorted((i, j)))
                if edge in splits or np.linalg.norm(v[i] - v[j]) <= .85:
                    continue
                splits[edge] = len(points)
                points.append((v[i] + v[j]) * .5)
        if not splits:
            break
        new = np.array(points[len(v):])
        free = new[:, 1] > .01
        p = new[free]
        eps = np.eye(3) * .001
        grad = np.stack([block_distance(p+d, seed)[0] - block_distance(p-d, seed)[0]
                         for d in eps], axis=1)
        grad /= np.maximum(1e-8, np.linalg.norm(grad, axis=1, keepdims=True))
        new[free] -= grad * np.clip(block_distance(p, seed)[0], -.08, .08)[:, None]
        v = np.vstack((v, new))
        faces = []
        todo = list(f)
        while todo:
            tri = todo.pop()
            for k in range(3):
                a, b, c = np.roll(tri, -k)
                mid = splits.get(tuple(sorted((a, b))))
                if mid is not None:
                    todo.extend(((a, mid, c), (mid, b, c)))
                    break
            else:
                faces.append(tri)
        f = np.array(faces)
    return v, f


def standalone(method, seed):
    """Extract one connected solid with a flat base from a 6 cm grid."""
    import fast_simplification
    import trimesh
    from skimage.measure import marching_cubes

    step = .06
    origin = np.array([-3.8, -.23, -2.7])
    shape = (129, 83, 91)
    points = np.indices(shape).reshape(3, -1).T * step + origin
    values = np.empty(len(points))
    for start in range(0, len(points), 60000):
        p = points[start:start+60000]
        sdf, weight = block_distance(p, seed)
        if method == 'D':
            sdf = carve(p, sdf, seed)
        elif method in ('B', 'C', 'E'):
            sdf -= field(method, p, seed, weight)
        elif method not in ('base', 'A'):
            raise ValueError(method)
        values[start:start+len(p)] = np.maximum(sdf, -p[:, 1])
    v, f, _, _ = marching_cubes(values.reshape(shape), 0, allow_degenerate=False)
    mesh = trimesh.Trimesh(v.astype(float)*step + origin, f, process=False)
    mesh = max(mesh.split(only_watertight=False), key=lambda m: m.area)
    if mesh.volume < 0:
        mesh.invert()
    # Use a coarse procedural block for A. Refine long edges with a
    # shared midpoint, moving them back towards the rounded surface.
    target = 160 if method in ('base', 'A') else 4000
    v, f = fast_simplification.simplify(np.array(mesh.vertices, dtype=float), np.array(mesh.faces, dtype=np.int32),
                                        target_count=target)
    if method == 'A':
        v, f = refine(v, f, seed)
    v[v[:, 1] < .012, 1] = 0
    return v[f]


def patch(faces, method, seed):
    """Sample trial relief on face interiors, keeping every boundary edge."""
    if method == 'base':
        return faces
    if method == 'A':
        from akil_profile import profile
        return np.concatenate([profile(faces[0, ::-1], .04)[:, ::-1], faces[1:]])

    # Interior lattice with unsplit source edges. Delaunay is evaluated
    # on the actual triangle to avoid direction bias on elongated faces.
    n = 22
    bary = np.array([(i, j, n-i-j) for i in range(1, n) for j in range(1, n-i)]) / n
    result = []
    for face in faces:
        a, b, c = face
        normal = np.cross(b-a, c-a)
        normal /= np.linalg.norm(normal)
        u = (b-a) / np.linalg.norm(b-a)
        frame = np.array([u, np.cross(normal, u)])
        points = np.vstack((face, bary @ face))
        indices = Delaunay((points - a) @ frame.T).simplices
        p = points[3:]
        if method == 'D':
            # Trace into a 40 cm triangular slab along its inward normal.
            # A cut can leave a thin skin. Sample from outside first,
            # then refine only the first occupied 2 mm interval.
            depth = np.linspace(0, -.4, 201)
            samples = p[:, None, :] + depth[:, None]*normal
            occupied = carve(samples.reshape(-1, 3), np.tile(depth, len(p)), seed).reshape(len(p), -1) <= 0
            first = np.where(occupied.any(1), occupied.argmax(1), len(depth)-1)
            lo, hi = depth[first], depth[np.maximum(first-1, 0)]
            for _ in range(5):
                mid = (lo + hi) / 2
                inside = carve(p + mid[:, None]*normal, mid, seed) <= 0
                lo = np.where(inside, mid, lo)
                hi = np.where(inside, hi, mid)
            raw = lo
        else:
            raw = field(method, p, seed, .35 + .65*(1-abs(normal[1])))
        weight = np.minimum(1, 8*bary.min(axis=1))
        points[3:] += (weight * np.clip(raw, -.08, .08))[:, None] * normal
        result.append(points[indices])
    return np.concatenate(result)
