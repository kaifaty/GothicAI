"""Offline rock study #3185. Local metres, Y up, positive offset outwards.

These are shape fields, not Euclidean distances. The caller supplies the
envelope, protected boundaries and the face/edge exposure mask for the cuts.
"""
import numpy as np


def _random(seed, *indices):
    """Stable cell values in [0, 1), independent of point order and batch size."""
    h = np.full(indices[0].shape, seed & 0xffffffff, dtype=np.uint32)
    for index in indices:
        h ^= index.astype(np.uint32)
        h ^= h >> 16
        h *= np.uint32(0x7feb352d)
        h ^= h >> 15
        h *= np.uint32(0x846ca68b)
        h ^= h >> 16
    return h * (1.0 / 4294967296.0)


def _joint_cells(u, along, height, bed, pitch, seed):
    # The two intervals next to the nearest nominal plane include every
    # competing block. Jitter stays below 18% of the nominal spacing.
    nearest = np.floor(u / pitch + .5).astype(np.int64)
    planes = []
    for j in (nearest - 1, nearest, nearest + 1):
        centre = pitch * (j + .36 * (_random(seed, bed, j) - .5))
        # Taper the aperture both along strike and towards a tip inside
        # the bed. Long fractures can intersect both bedding planes.
        tip = .2 + .6 * _random(seed + 1, bed, j)
        reach = .26 + .8 * _random(seed + 2, bed, j)
        vertical = np.clip((reach - np.abs(height - tip)) * 5, 0, 1)
        phase = 2 * np.pi * _random(seed + 3, bed, j)
        length = 2.5 + 3.8 * _random(seed + 4, bed, j)
        lateral = np.clip(.7 + 1.4 * np.sin(along * (2 * np.pi / length) + phase), 0, 1)
        gap = (.14 + .09 * _random(seed + 5, bed, j)) * vertical * lateral
        planes.append((u - centre, gap))
    for j, (left, g0), (right, g1) in zip((nearest - 1, nearest), planes, planes[1:]):
        yield j, np.minimum(left - g0, -right - g1)


def _blocks(x, h, z, seed):
    # Intersect six inward-facing half spaces with each block's local
    # protrusion limit (min), then union the neighbouring solids (max).
    nearest = np.floor(h / 1.1 + .5).astype(np.int64)
    result = np.full_like(h, -np.inf)
    for bed in (nearest - 1, nearest):
        bottom = 1.1 * bed + .42 * (_random(seed, bed) - .5)
        top = 1.1 * (bed + 1) + .42 * (_random(seed, bed + 1) - .5)
        height = (h - bottom) / (top - bottom)
        slab = np.minimum(h - bottom, top - h) - .12 - .08 * _random(seed + 1, bed)
        u = x + .32 * z + .13 * h + 1.8 * _random(seed + 2, bed)
        v = z - .64 * x - .24 * h + 1.5 * _random(seed + 3, bed)
        first = _joint_cells(u, v, height, bed, 1.85, seed + 10)
        second = list(_joint_cells(v, u, height, bed, 1.54, seed + 20))
        for i, a in first:
            for j, b in second:
                face = -.035 + .115 * _random(seed + 30, bed, i, j)
                solid = np.minimum(slab, np.minimum(a, b))
                result = np.maximum(result, np.minimum(face, .09 + solid))
    return result


def _cuts(x, h, z, seed):
    # GROT-inspired slanted clipping planes. Chip only short portions
    # of their edges where a second, oblique cut crosses the first.
    phase, tilt, cross = np.random.default_rng(seed & 0xffffffff).uniform(0, 2 * np.pi, 3)
    plane = h + .09 * x - .14 * z + .065 * np.sin(1.7 * x + z + tilt)
    side = .81 * x + .57 * z - .36 * h
    t = (plane / 1.19 + phase) % 1
    edge = np.minimum(t, 1 - t)
    facet = np.minimum(.04, .86 * edge - .045)
    mask = np.clip(.65 + .5 * np.cos(2.3 * side + phase), 0, 1)
    bevel = np.abs(np.sin(2.1 * side + .65 * plane + cross))
    chip = np.maximum(0, .055 - .32 * edge - .11 * bevel)
    return facet * mask - chip


def field(method: str, xyz: np.ndarray, seed: int, exposure=1.) -> np.ndarray:
    """Return one signed offset per point. Exposure is a scalar or N weights in [0, 1]."""
    x, y, z = np.asarray(xyz, dtype=float).T
    h = y - .14 * x + .06 * z
    if method == 'C':
        return _blocks(x, h, z, seed)
    if method in ('B', 'E'):
        cuts = _cuts(x, h, z, seed) * np.broadcast_to(exposure, h.shape)
        return cuts if method == 'B' else _blocks(x, h, z, seed) + cuts
    raise ValueError(f'Unsupported rock field: {method}')
