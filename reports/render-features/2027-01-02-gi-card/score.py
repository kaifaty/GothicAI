"""Summarize paired receiver/probe shots on the survey band."""
import re
import sys
from pathlib import Path

import numpy as np

root = Path(sys.argv[1])
log = (root.parent / 'log.txt').read_text(errors='replace')
crop = [int(x) for x in re.findall(r'grain texture (\d+) NW_NATURE_PLANT_03\.TGA ', log)]
if 'gi ambient half res = on' not in log:
    raise ValueError('Half-resolution GI required')
if "render: foliage = 3 " not in log:
    raise ValueError("Wind and foliage lighting required")
if not crop:
    raise ValueError('Missing crop mapping')
y, x = np.indices((192, 1280))
peak = (y >= 32) & (y < 64) & (x >= 480) & (x < 512)
weights = np.array([.2126, .7152, .0722], dtype='f')
print('shot region total supported GI full noAO raster aligned large shading probe nearR nearA '
      'nearP planeR planeA cap capNoAO aboveCap replaced behind flipped depth')
print('rays shot region origin valid sameNear planeNear triangle plane within2')
print('pair shot region common union GI1 GI2 raster1 raster2 aligned1 aligned2')
print("ao shot region withoutAO mae maeWithout p95 p95Without improved")
print('excluded shot region pixels GI raster')
for shot in (1, 2, 43, 44, 45, 46, 47, 48):
    def read(mode):
        raw = np.fromfile(root / f'indirect-{shot}-{mode}.rgba16f', dtype='<f2')
        band = raw.reshape(720, 1280, 4)[352:544, :, :3].astype('f')
        if not np.isfinite(band).all():
            raise ValueError((shot, mode))
        return band

    low, delta, bits = read(10).transpose(2, 0, 1)
    ids = low.astype(int) + (bits.astype(int) // 16) * 2048
    flags = bits.astype(int) % 16
    tag = read(12)[:, :, 0].round()
    corners, bad, step = read(24).transpose(2, 0, 1)
    selected = (read(4)[:, :, 0] < 20000) & (corners > 0)
    match = (ids >= 0) & (abs(delta) < 2)
    dot, side, valid = read(26).transpose(2, 0, 1)
    foliage = tag == 68
    grain = foliage & (flags == 8) & np.isin(ids, crop) & match & (valid == 1)
    gi, full, no_ao, raster, aligned, large, shading, probe, nr, na, npb, pr, pa, cap, raw_cap = [
        read(i) @ weights for i in (1, 3, 5, 6, 7, 8, 25, 9, 19, 20, 27, 21, 22, 18, 23)]
    without = read(2) @ weights
    errors = [abs(a - aligned) for a in (gi, without)]
    metrics = [gi, full, no_ao, raster, aligned, large, shading, probe, nr, na, npb, pr, pa,
               cap, raw_cap, aligned > cap, probe - npb + na, side < 0, dot < 0, delta]
    changes = [np.dstack((read(a), read(b))) for a, b in ((11, 15), (13, 16), (14, 17))]
    for stats in changes:
        counts = stats[selected] * 32
        if not np.array_equal(counts, counts.round()) or not np.array_equal(
                stats[:, :, 0][selected], valid[selected]):
            raise ValueError((shot, 'Invalid ray counts'))
    regions = {'grain': grain, 'tile': grain & peak, 'behind': grain & (side < 0),
               'front': grain & (side >= 0), 'soil': (flags == 9) & (tag == 10) & match & (valid == 1)}
    if shot <= 2:
        regions = {'interior': (tag > 0) & match & (valid == 1)}
    else:
        for name, mask in [('band', foliage), ('tile', foliage & peak)]:
            m = mask & ~(grain & selected)
            if m.any():
                print('excluded', shot, name, m.sum(), *(f'{a[m].mean():.6f}' for a in (gi, raster)))
    if shot % 2:
        previous = {}
    for name, region in regions.items():
        m = region & selected
        if not m.any():
            continue
        print(shot, name, region.sum(), m.sum(), *(f'{a[m].mean():.6f}' for a in metrics))
        e, f = (a[m] for a in errors)
        ao = [without[m].mean(), e.mean(), f.mean(), np.percentile(e, 95), np.percentile(f, 95), (f < e).mean()]
        print("ao", shot, name, *(f"{v:.6f}" for v in ao))
        for location, stats in zip(('raster', 'aligned', 'probe'), changes):
            print('rays', shot, name, location, *(f'{v:.6f}' for v in stats[m].mean(axis=0, dtype='d')))
        if shot % 2:
            previous[name] = m, gi, raster, aligned
        elif name in previous:
            before, *light = previous[name]
            common = before & m
            if common.any():
                print('pair', shot, name, common.sum(), (before | m).sum(),
                      *(f'{a[common].mean():.6f}' for pair in zip(light, (gi, raster, aligned)) for a in pair))
