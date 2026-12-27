"""Extend the two blind drifts in the regional Gothic II terrain cook.

Geometry in this module uses global centimetres, with Y up. Only the two
original maps checked by oretrail.trim have the openings measured here.
"""
import numpy as np

import chunk_canon

# Follow the ridge to the west of the lake, then turn into the Valley adit.
# The shared ring is under the pass at Z -455 m.
SPINE = np.array([
    [27597, 5404, -37560], [27786, 5320, -38600], [28010, 5080, -40500],
    [27710, 4800, -42500], [27830, 4420, -45500], [27940, 4120, -47300],
    [27595, 3850, -49600], [27900, 3730, -51400], [29150, 3750, -53700],
    [30200, 4020, -55500], [30350, 4210, -57700], [30710, 4310, -59500],
    [30740, 4330, -60200], [30620, 4330, -60780], [30360, 4330, -61150],
    [29956, 4330, -61315],
], dtype=float)
AXES = np.array([-1., 1., 1.])
UP = np.array([0., 1., 0.])
WOOD = 'NW_CITY_WOOD_01'
IRON = 'NW_HARBOUR_BLACKIRON_01'


def centreline():
    """Sample a cubic through the surveyed points at about one sleeper per metre."""
    steps = np.diff(SPINE, axis=0)
    lengths = np.linalg.norm(steps, axis=1)
    directions = steps / lengths[:, None]
    tangent = np.vstack([directions[0], (directions[1:]+directions[:-1])*.5, directions[-1]])
    samples = []
    for i, length in enumerate(lengths):
        t = np.arange(round(length/105.))[:, None] / round(length/105.)
        samples.append(SPINE[i] + t*t*(3-2*t)*steps[i] +
                       length*t*(1-t)*((1-t)*tangent[i]-t*tangent[i+1]))
    return np.vstack([*samples, SPINE[-1]])


def open_end(cells, target, north, origin):
    """Remove only the end cap and recover the original floor and wall corners."""
    ring = set()
    removed = 0
    for stem in (['4_-6'] if north else ['0_4', '1_4']):
        path = target / 'chunks' / (stem + '.glb')
        doc, groups = chunk_canon._primitives(path)
        retained = []
        for mat, tris, order, flags, light in groups:
            p = tris['pos'] * AXES + origin
            if north:
                # The nine triangles of the tapered end have one common tip.
                tip = np.linalg.norm(p - [27860, 5365, -38871], axis=2) < 2
                cut = tip.any(1)
                ring.update(map(tuple, p[cut][~tip[cut]]))
            elif mat['name'].startswith('S:OWCAVE01_'):
                # The last six-sided section and its four closing triangles.
                cut = (p[:, :, 0].max(1) > 30400) & (p[:, :, 2].mean(1) < -60300)
                ring.update(map(tuple, p[cut][p[cut, :, 0] < 30100]))
            else:
                retained.append((mat, tris, order, flags, light))
                continue
            removed += cut.sum()
            if not cut.all():
                retained.append((mat, tris[~cut], order[~cut], flags[~cut], light[~cut]))
        cells[path] = (doc, retained)
    if (removed, len(ring)) != ((9, 9) if north else (16, 6)):
        raise ValueError('Unexpected abandoned mine end cap')
    points = np.array(sorted(ring))
    side = points[:, 0] if north else -points[:, 2]
    angle = np.arctan2(points[:, 1]-points[:, 1].mean(), side-side.mean())
    # Unwrap at the middle of the floor, from the left sill over the crown.
    return points[np.argsort((1.5*np.pi-angle) % (2*np.pi))]


def extend(edits, out, north, south, valley):
    origins = {north: np.zeros(3), south: valley}
    ends = [open_end(edits[r], out / r, r == north, origins[r]) for r in (north, south)]
    added = {north: [], south: []}
    path = centreline()
    seam, = np.flatnonzero(path[:, 2] == -45500)
    distance = np.r_[0., np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]
    right = np.cross(np.gradient(path, axis=0), UP)
    right /= np.linalg.norm(right, axis=1)[:, None]
    # The Valley sill falls 19 cm across the track. Carry that cross slope
    # through the fan at each opening, easing it out over the next six metres.
    for rim, end in zip(ends, (0, -1)):
        sill = rim[-1]-rim[0]
        slope = sill[1] / np.dot(sill, right[end])
        right[:, 1] += slope * np.clip((700-abs(distance-distance[end]))/600, 0, 1)
    rng = np.random.default_rng(73028)

    def publish(region, material, points, uv, light):
        # The glTF X reflection reverses the winding. Normals are stored in glTF space.
        p = (np.asarray(points)-origins[region])*AXES
        n = np.cross(p[1]-p[0], p[2]-p[0])
        if np.linalg.norm(n) < 1:
            raise ValueError('Degenerate mine triangle')
        tri = np.empty(3, dtype=chunk_canon.CORNER)
        tri['pos'], tri['uv'], tri['nrm'] = p, uv, n / np.linalg.norm(n)
        tri['col'][:, :3] = np.asarray(light).reshape(-1, 1)
        tri['col'][:, 3] = 255
        tri['vid'] = tri['fid'] = -1
        added[region].append((material, tri))

    def support(region, centre, side, shade):
        # Squared pit props, cap and two diagonal braces. Ends enter the rock.
        forward = np.cross(UP, side)

        def beam(x, y, xx, yy, width):
            a, b = centre+side*x+UP*y, centre+side*xx+UP*yy
            span = np.hypot(xx-x, yy-y)
            half = (side*(yy-y)-UP*(xx-x))*(width*.5/span)
            depth = forward*(width*.5)
            offsets = [half+depth, half-depth, -half-depth, depth-half]
            uv = np.array([[0, 0], [span/630, 0], [span/630, width/158], [0, width/158]])
            for j, v in enumerate(offsets):
                u = offsets[j-1]
                box = np.array([a+u, b+u, b+v, a+v])
                for ids in ([0, 2, 1], [0, 3, 2]):
                    publish(region, WOOD, box[ids], uv[ids], shade)

        for sign in (-1, 1):
            x = sign*rng.uniform(151, 164)
            beam(x, -16, sign*139, 280, 21)
            beam(sign*145, 207, sign*76, 284, 16)
        beam(-210, 282, 210, 282, 25)

    def section(i):
        centre, side = path[i], right[i]
        # Sills are shared by the wall and track bed. The rails have a shallow
        # bevel and sleepers are flush so the floor has only one collision skin.
        widths = rng.uniform(182, 199, 2)
        arch = np.array([[-widths[0], 0], [-207, 53], [-213, 184], [-165, 295],
                         [-62, 348], [60, 350], [160, 300], [216, 184], [204, 53], [widths[1], 0]])
        arch[1:-1] += rng.uniform(-12, 12, size=(8, 2))
        # Taper the rail tops into the ground before the unsplit entrance
        # edges. Carrying their bevel into the triangle fan creates steep faces.
        h = 0 if i in (1, len(path)-2) else 1
        bed = np.array([[-widths[0], 0], [-90, 0], [-58, 0], [-55, h], [-49, h], [-46, 0],
                        [46, 0], [49, h], [55, h], [58, 0], [90, 0], [widths[1], 0]])
        if i in (0, len(path)-1):
            rim = ends[0 if i == 0 else 1]
            return rim, rim[[0, -1]]

        def points(offsets):
            p = centre + offsets[:, :1]*side + offsets[:, 1:]*UP
            if i == seam:
                local = p.astype(np.float32) - valley
                p = (local + valley).astype(float)
                if not np.array_equal(p.astype(np.float32)-valley, local):
                    raise ValueError('Mine seam does not round-trip between regions')
            return p
        return points(arch), points(bed)

    def strip(region, a, b, start, end, lights, floor=False, sleeper=False):
        # The old openings have fewer corners. Walk both chains monotonically,
        # retaining every boundary edge, including the unsplit original sill.
        rock = 'NW_NATURE_STEIN_07' if region == north else 'OW_STONEDRAGON_CAVEWALL_10'
        ground = 'NW_NATURE_KIES_01' if region == north else 'OW_SURFACE_PATHGREENSTONES_01'
        def mapping(ring, along):
            length = np.r_[0., np.cumsum(np.linalg.norm(np.diff(ring, axis=0), axis=1))]
            return np.column_stack((length-length[-1]*.5, np.full(len(ring), along)))
        u, v = mapping(a, start), mapping(b, end)
        i = j = 0
        while i+1 < len(a) or j+1 < len(b):
            advance = j+1 == len(b) or (i+1 < len(a) and (i+1)*(len(b)-1) <= (j+1)*(len(a)-1))
            if advance:
                p, uv, light = [a[i], a[i+1], b[j]], [u[i], u[i+1], v[j]], [lights[0], lights[0], lights[1]]
                k = i
                i += 1
            else:
                p, uv, light = [a[i], b[j+1], b[j]], [u[i], v[j+1], v[j]], [lights[0], lights[1], lights[1]]
                k = j
                j += 1
            if not floor:
                publish(region, rock, p, np.array(uv)/512., light)
                continue
            material, scale = ground, 840.
            if len(a) == len(b):
                if k in (2, 3, 4, 6, 7, 8):
                    material, scale = IRON, 110.
                    light = np.array(light) * (1.72 if k in (3, 7) else .85)
                elif sleeper and 1 <= k <= 9:
                    material, scale = WOOD, [620., 155.]
                    light = np.array(light) * .78
            publish(region, material, p[::-1], np.array(uv[::-1])/scale, light[::-1])

    wall, floor = section(0)
    # Vary baked light between sets of timber. Keep both portals at their
    # original levels and a readable silhouette in the unlit central gallery.
    light = np.interp(distance, [0, 750, distance[-1]-750, distance[-1]], [71, 51, 51, 33])
    light += 9*np.sin(distance/480) + 6*np.sin(distance/135)
    next_support = 3
    for i in range(1, len(path)):
        region = north if i <= seam else south
        rim, bed = section(i)
        start, end = distance[i-1:i+1]
        l, r = light[i-1:i+1]
        if i == next_support and i+2 < len(path):
            support(region, path[i], right[i], r*1.12)
            next_support += rng.integers(4, 8)
        if len(floor) == len(bed):
            t = rng.uniform(.14, .22)
            mid, shade = start+(end-start)*t, l+(r-l)*t
            for a, b, is_floor in ((floor, bed, True), (wall, rim, False)):
                row = a + t*(b-a)
                strip(region, a, row, start, mid, (l, shade), is_floor, True)
                strip(region, row, b, mid, end, (shade, r), is_floor)
        else:
            strip(region, wall, rim, start, end, (l, r))
            strip(region, floor, bed, start, end, (l, r), True)
        wall, floor = rim, bed
    return added
