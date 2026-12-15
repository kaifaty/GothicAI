"""Validate the paired captures or report independent offscreen frame intervals."""
import csv
from datetime import datetime
import json
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parent
scene = json.loads((root / 'Forest59/SourceData/forest.json').read_bytes())
views = [view['name'] for view in scene['static_views']] + ['pass']
stills = views[:-1] + ['pass0', 'pass60', 'pass']



def read_run(path):
    with (path / 'cadence.csv').open() as f:
        rows = list(csv.DictReader(f))
    check = len(rows) == 151
    expected = [(v, i) for v in views for i in range(121 if v == 'pass' else (6 if check else 180))]
    if [(r['view'], int(r['frame'])) for r in rows] != expected:
        raise ValueError(f'{path}: invalid frame sequence')
    if set(p.stem for p in path.glob('*.png')) != (set(stills) if check else set()):
        raise ValueError(f'{path}: invalid screenshot set')
    times = {}
    for v in views:
        x = np.array([float(r['elapsed_ms']) for r in rows if r['view'] == v])
        if (not check and x[0] != 0) or not np.isfinite(x).all() or not (np.diff(x) > 0).all():
            raise ValueError(f'{path}: invalid time series in {v}')
        times[v] = np.diff(x)
    _, engine, mode = path.name.rsplit('-', 2)
    if engine not in ('game', 'editor', 'native') or mode not in ('empty', 'forest'):
        raise ValueError(f'{path}: invalid pass name')
    count = 1024 if mode == 'forest' else 0
    digest = scene['instance_sha256']
    if engine == 'native':
        log = (path / 'stdout.log').read_text(errors='replace')
        receipt = f'Forest: count={count} fov=67.5 wind=0 ssao=0 shafts=0 source={digest}'
        status = (path / 'stderr.log').read_text(errors='replace')
        if re.search(r'\boverflow=[1-9]', status):
            raise ValueError(f'{path}: overflow')
        if count and not all(token in status for token in
                             ('[shoots] slot=0 placements=7175', '[cluster-pool] summary', 'voxels=1')):
            raise ValueError(f'{path}: missing native geometry')
    else:
        log = (path / 'unreal.log').read_text(errors='replace')
        receipt = f'Forest input {digest} trees={count} '
        if 'missing usage flag' in log or 'Failed to compile Material' in log:
            raise ValueError(f'{path}: material failure')
        if count and re.findall(r'Nanite proxy confirmed: ([\w-]+)', log) != views:
            raise ValueError(f'{path}: missing Nanite proxy')
    if 'Forest complete' not in log or receipt not in log:
        raise ValueError(f'{path}: missing completion record or wrong input')
    if check:
        for name in stills:
            with Image.open(path / (name + '.png')) as im:
                if tuple(scene['frame_pixels']) != im.size or len(set(im.convert('L').getextrema())) != 2:
                    raise ValueError(f'{path}: invalid {name} capture')
        print(path.name, len(rows), 'timestamps and 8 nonconstant 2560x1440 frames')
        return []
    starts = [(v, int(start)) for v, start in re.findall(r'View ([\w-]+) start_ms=(\d+)', log)]
    if [v for v, _ in starts] != views:
        raise ValueError(f'{path}: missing view markers')
    offset = (path / 'utc-offset.txt').read_text().strip()
    local_time = datetime.strptime(offset, '%z').tzinfo
    with (path / 'clocks.csv').open() as f:
        clocks = list(csv.reader(f, skipinitialspace=True))
    ts = np.array([datetime.strptime(r[0], '%Y/%m/%d %H:%M:%S.%f').replace(tzinfo=local_time).timestamp() * 1000 for r in clocks])
    sensors = np.array([r[1:] for r in clocks], dtype=float)
    print(path.name, 'initial GPU load', sensors[0, 1], 'peak MiB', sensors[:, 2].max(), 'peak C', sensors[:, 3].max())
    result = []
    for v, start in starts:
        dt = times[v]
        samples = sensors[(ts >= start) & (ts <= start + dt.sum())]
        med = np.median(samples, axis=0) if len(samples) else [''] * 5
        result.append([path.name, v, len(dt), dt.mean(), np.median(dt), np.percentile(dt, 95),
                       dt.max(), 1000 / dt.mean(), len(samples), *med])
    return result


if __name__ == '__main__':
    if not sys.argv[1:]:
        raise SystemExit('Pass benchmark directories relative to this file')
    result = []
    for name in sys.argv[1:]:
        result.extend(read_run(root / name))
    if result:
        with (root / 'intervals.csv').open('w', newline='') as out:
            write = csv.writer(out)
            write.writerow(['run', 'view', 'intervals', 'mean_ms', 'median_ms', 'p95_ms', 'max_ms',
                            'fps', 'clock_samples', 'clock_mhz', 'gpu_pct', 'memory_mib', 'temp_c', 'power_w'])
            for row in result:
                write.writerow([round(x, 4) if isinstance(x, float) else x for x in row])
