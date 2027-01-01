"""Measure P, GI-first Q and P within a single reservation."""
import csv
from collections import defaultdict
from pathlib import Path
from statistics import median

from perf_report import percentile
from reverse_perf import aligned


def windows(folder, frames, variant):
    # Join by attempt. Neither the marker that starts the queue nor its
    # position relative to the graphics work is fixed across builds.
    with (folder/'frameprofile.csv').open() as stream:
        wanted = {f['begin_ns'] for f in frames}
        ids = {r['attempt'] for r in csv.DictReader(stream)
               if r['segment'] == 'perf-relight/view-1' and int(r['begin_ns']) in wanted}
    if len(ids) != len(frames):
        raise ValueError('Missing relight attempts')
    events = defaultdict(dict)
    with (folder/'frameprofile.csv.gpu.csv').open() as stream:
        for r in csv.DictReader(stream):
            if r['attempt'] not in ids or (r['queue'] != 'async' and r['labels'] != 'Async-wait'):
                continue
            if r['valid'] != '1':
                raise ValueError('Missing GPU timestamp')
            events[r['attempt']].setdefault(r['labels'], int(r['begin_ns']))
    for attempt in ids:
        markers = events[attempt]
        wait = markers.pop('Async-wait')
        first = min(markers.values())
        depth, ao, blur = (markers[k] for k in ('SSAO-depth', 'SSAO', 'SSAO-blur'))
        alloc, integrate, ambient = (markers[k] for k in ('GI-Alloc', 'GI-Integrate', 'GI-Ambient-Half'))
        ordered = {
            'costP': first == depth < ao < blur < alloc < integrate < ambient,
            'costQ': first <= alloc < integrate < depth < ao < blur < ambient,
            'costR': first == depth < ao < alloc < integrate < blur < ambient,
        }[variant]
        if not ordered:
            raise ValueError((folder, attempt, markers))
        yield (wait-first)/1e6


def measure(name):
    path, metrics, frames, start = aligned(name)
    folder = Path(name)
    early = [f for f in frames if 0 <= f['begin_ns']-start < 320_000_000]
    values = {'gpu': [f['gpu_ms'] for f in early],
              'window': list(windows(folder, early, name.split('-')[0]))}
    for key in ('async_ms', 'overlap_ms', 'wait_ms'):
        values[key] = [f['queues'][key] for f in early]
    for key, series in values.items():
        for p in (50, 95):
            metrics['early', key, p] = percentile(series, p/100)
    print(name, 'early frames', len(early))
    return path, metrics


if __name__ == '__main__':
    paths, runs = zip(*(measure(name) for name in ('costP-3', 'costQ-1', 'costP-4')))
    if paths[0] != paths[2] or paths[0] == paths[1]:
        raise ValueError('Runtime mismatch')
    groups = defaultdict(list)
    with open('order-perf.csv', 'w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['view', 'metric', 'p', 'P3', 'Q', 'P4', 'Q-P_mean', 'P_spread'])
        for key in runs[0]:
            a, q, b = (run[key] for run in runs)
            delta, spread = q-(a+b)/2, abs(a-b)
            if key[0] != 'early':
                groups[key[1:]].append((delta, spread))
            writer.writerow([*key, *(f'{x:.6f}' for x in (a, q, b, delta, spread))])
    print('metric p median_delta below_spread above_spread')
    for key, pairs in groups.items():
        print(*key, round(median(d for d, s in pairs), 6),
              sum(d < -s for d, s in pairs), sum(d > s for d, s in pairs))
