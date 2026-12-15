"""Check the empty far-100 camera against the analytic upper edge of the common ground."""
import json
from pathlib import Path
import struct
import sys
import numpy as np
from PIL import Image

root = Path(__file__).resolve().parent
data = root / 'Forest59/SourceData'
scene = json.loads((data / 'forest.json').read_bytes())
cam = next(v for v in scene['static_views'] if v['name'] == 'far-100')
w, h = scene['frame_pixels']
focal = .5 * h / np.tan(np.deg2rad(scene['vertical_fov']) * .5)
fwd = np.subtract(cam['target'], cam['eye'])
fwd = fwd / np.linalg.norm(fwd)
right = np.cross([0., 0., 1.], fwd)
right /= np.linalg.norm(right)
up = np.cross(fwd, right)
buf = (data / 'Ground.bin').read_bytes()
nv, nt = struct.unpack_from('<II', buf)
verts = np.frombuffer(buf, '<f4', nv * 8, 8).reshape(-1, 8)[:, :3] - cam['eye']
tris = np.frombuffer(buf, '<u4', nt * 3, 8 + nv * 32).reshape(-1, 3)
xyz = verts @ np.stack([right, up, fwd]).T
ridge = np.full(w, np.inf)
# A projected triangle's upper boundary is on an edge. The camera is above the ground.
for a, b in set(tuple(sorted((i, j))) for tri in tris for i, j in zip(tri, np.roll(tri, 1))):
    p, q = sorted((xyz[a], xyz[b]), key=lambda v: v[2])
    if q[2] <= 10:
        continue
    if p[2] < 10:
        p = p + (q - p) * ((10 - p[2]) / (q[2] - p[2]))
    (x0, y0), (x1, y1) = sorted((w/2 + focal * v[0]/v[2], h/2 - focal * v[1]/v[2]) for v in (p, q))
    lo, hi = max(0, int(np.ceil(x0 - .5))), min(w, int(np.ceil(x1 - .5)))
    if hi > lo:
        y = y0 + (np.arange(lo, hi) + .5 - x0) * (y1 - y0) / (x1 - x0)
        ridge[lo:hi] = np.minimum(ridge[lo:hi], y)
if not np.isfinite(ridge).all() or ridge.min() <= 60 or ridge.max() >= h - 60:
    raise ValueError('Expected an unobstructed horizon')
y_pred = np.rint(ridge).astype(int)
for name in (sys.argv[1:] if __name__ == "__main__" else []):
    image = np.asarray(Image.open(root / name / 'far-100.png').convert('RGB'), dtype=float)
    step = np.abs(np.diff(image, axis=0)).max(axis=2)
    x = np.arange(w)
    y = y_pred + np.arange(-48, 49)[:, None]
    # The horizon has a second strong edge into dark blue. The ground is warmer
    # than the sky above, including the areas that are desaturated by fog.
    warmer = np.diff(image[:, :, 0] - image[:, :, 2], axis=0) > 0
    scores = np.where(warmer[y-1, x], step[y-1, x], 0.)
    mismatch = np.abs(scores.argmax(axis=0) - 48)
    visible = scores.max(axis=0) >= 12
    print(name, 'columns', w, 'visible', int(visible.sum()), 'within 1px', int((visible & (mismatch <= 1)).sum()),
          'median, p95, max (px)', np.percentile(mismatch[visible], [50, 95, 100]) if visible.any() else 'none')
