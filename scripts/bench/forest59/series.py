"""Pool like-for-like intervals across the mirrored benchmark series."""
import csv
import re

import numpy as np

from measure import read_run, root, views

output = {}
devices = set()
for series in ('test1', 'test2'):
    for engine in ('native', 'game'):
        for mode in ('empty', 'forest'):
            folder = root / 'passes' / f'{series}-{engine}-{mode}'
            if len(read_run(folder)) != 6:
                raise ValueError(f"Missing timing data in {folder}")
            with (folder / 'cadence.csv').open() as file:
                frames = list(csv.DictReader(file))
            if engine == 'game':
                log = (folder / 'unreal.log').read_text(errors='replace')
                device = re.search(r'LogRHI:\s+Name: (NVIDIA[^\n]+)', log)
                with (folder / 'gpu.csv').open() as file:
                    gpu = list(csv.DictReader(file))
                valid = ([(r['view'], r['receipt_frame']) for r in gpu] == [(r['view'], r['frame']) for r in frames]
                         and all(r['disjoint'] == '0' and 0 < float(r['busy_ms']) < np.inf for r in gpu))
                if not valid:
                    raise ValueError(f'Incomplete GPU history in {folder}')
            else:
                log = (folder / 'stderr.log').read_text(errors='replace')
                device = re.search(r'^GPU = (NVIDIA[^\n]+)', log, re.MULTILINE)
            if not device:
                raise ValueError(f'Missing active adapter in {folder}')
            devices.add(device[1].strip())
            if len(devices) > 1:
                raise ValueError(f'GPU mismatch: {devices}')
            for view in views:
                dt = np.diff([float(r['elapsed_ms']) for r in frames if r['view'] == view])
                output.setdefault((engine, mode, view), []).append(dt)

with (root / 'comparison.csv').open('w', newline='') as file:
    table = csv.writer(file)
    table.writerow(['view', 'engine', 'intervals', 'mean_ms', 'median_ms', 'p95_ms', 'max_ms',
                    'fps', 'empty_mean_ms', 'increment_ms', 'first_ms', 'second_ms'])
    for view in views:
        for engine in ('native', 'game'):
            a, b = output[engine, 'forest', view]
            samples = np.concatenate((a, b))
            control = np.concatenate(output[engine, 'empty', view])
            values = [samples.mean(), np.median(samples), np.percentile(samples, 95), samples.max(),
                      1000 / samples.mean(), control.mean(), samples.mean() - control.mean(), a.mean(), b.mean()]
            table.writerow([view, engine, len(samples), *(f'{n:.4f}' for n in values)])
