"""Compare contact AO against the aligned foliage reference."""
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
candidate = Path(sys.argv[2]) if len(sys.argv) > 2 else None
if candidate is not None:
    other = (candidate.parent / "log.txt").read_text(errors="replace")
    pairs = r"^pair 4[3-8] .*$"
    frames = re.findall(pairs, log, re.M)
    if (len(frames) != 6 or frames != re.findall(pairs, other, re.M)
            or "ssao: study bits = 4 " not in other or "gi ambient half res = on" not in other
            or "render: foliage = 3 " not in other):
        raise ValueError("Check settings, frame numbers and camera states")
y, x = np.indices((192, 1280))
peak = (y >= 32) & (y < 64) & (x >= 480) & (x < 512)
weights = np.array([.2126, .7152, .0722], dtype="f")
print('shot region count variant mean bias mae p95')
print('pair shot region common variant meanChange maeChange p95Change')
for shot in (43, 44, 45, 46, 47, 48):
    def read(mode, folder=root):
        raw = np.fromfile(folder / f'indirect-{shot}-{mode}.rgba16f', dtype='<f2')
        band = raw.reshape(720, 1280, 4)[352:544, :, :3].astype('f')
        if not np.isfinite(band).all():
            raise ValueError((shot, mode))
        return band

    low, delta, bits = read(10).transpose(2, 0, 1)
    ids = low.astype(int) + (bits.astype(int) // 16) * 2048
    flags = bits.astype(int) % 16
    tag = read(12)[:, :, 0].round()
    corners = read(24)[:, :, 0]
    selected = (read(4)[:, :, 0] < 20000) & (corners > 0)
    match = (ids >= 0) & (abs(delta) < 2)
    valid = read(26)[:, :, 2]
    foliage = tag == 68
    grain = foliage & (flags == 8) & np.isin(ids, crop) & match & (valid == 1)
    gi, off, raster, pt = [read(i) @ weights for i in (1, 2, 6, 7)]
    variants = {'base': gi, 'half': (gi + off) * .5, 'off': off}
    if candidate is not None:
        # RT bucket numbers are local to the run. Compare the decoded classes.
        buckets = [int(x) for x in re.findall(r'grain texture (\d+) NW_NATURE_PLANT_03\.TGA ', other)]
        a, dz, b = read(10, candidate).transpose(2, 0, 1)
        new_ids = a.astype(int) + (b.astype(int) // 16) * 2048
        new_flags = b.astype(int) % 16
        new_match = (new_ids >= 0) & (abs(dz) < 2)
        new_crop = foliage & (new_flags == 8) & np.isin(new_ids, buckets) & new_match & (valid == 1)
        if (not np.array_equal(grain, new_crop) or not np.array_equal(read(26), read(26, candidate))
                or not np.array_equal((flags == 9) & match, (new_flags == 9) & new_match)
                or not np.array_equal(tag, read(12, candidate)[:, :, 0].round())):
            raise ValueError((shot, 'Changed receiver'))
        variants['plant'] = read(1, candidate) @ weights
        drift = abs(read(2, candidate) @ weights - off)
        # Reapply only the measured change in the AO factor to the same light.
        variants['fixed'] = gi + off * (read(12, candidate)[:, :, 1] - read(12)[:, :, 1])

    regions = {'grain': grain & selected, 'tile': grain & selected & peak,
               'soil': (flags == 9) & (tag == 10) & match & (valid == 1) & selected,
               'other': foliage & ~(grain & selected)}
    if shot % 2:
        previous = {}
    for region, mask in regions.items():
        if not mask.any():
            continue
        if candidate is not None:
            print("drift", shot, region, f"{drift[mask].mean():.8f}", f"{drift[mask].max():.8f}")
        reference = raster if region == 'other' else pt
        for name, image in variants.items():
            error = image - reference
            a = error[mask]
            values = image[mask].mean(), a.mean(), abs(a).mean(), np.percentile(abs(a), 95)
            print(shot, region, mask.sum(), name, *(f'{x:.7f}' for x in values))
            key = region, name
            if shot % 2:
                previous[key] = mask, error
            elif key in previous:
                before, old = previous[key]
                common = before & mask
                if common.any():
                    change = (error - old)[common]
                    values = change.mean(), abs(change).mean(), np.percentile(abs(change), 95)
                    print('pair', shot, region, common.sum(), name, *(f'{x:.7f}' for x in values))
