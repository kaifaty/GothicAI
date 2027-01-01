"""Recheck packed AO in reverse order with the same C, M and P builds."""
import csv
from pathlib import Path
from statistics import median

from packed_perf import profile


def aligned(name):
    path, metrics, frames = profile(name)
    with (Path(name)/'frameprofile.csv').open() as stream:
        first = next(r for r in csv.DictReader(stream) if r['segment'] == 'perf-relight/view-1')
    start = int(first['bench_last_ns'])
    begin = int(first['bench_first_ns'])
    if (first['frame'] != '0' or first['bench_calls'] != '1' or
            not int(first['begin_ns']) <= begin <= start <= int(first['end_ns']) or
            frames[0]['begin_ns'] != int(first['begin_ns'])):
        raise ValueError(f'Cannot align relight in {name}')
    print(name, 'bench_ms', (start-begin)/1e6)
    if len(metrics) != 112:
        raise ValueError(name)
    return path, metrics, frames, start


def measure(name):
    path, metrics, frames, start = aligned(name)
    p95 = metrics['relight', 'gpu', 95]
    for lo, hi in [(-float('inf'), 0), (0, 320), (320, 1900), (1900, float('inf'))]:
        group = [f for f in frames if lo <= (f['begin_ns']-start)/1e6 < hi]
        if lo == 0:
            print(name, 'early_async_overlap_wait_ms',
                  *(round(median(f['queues'][key] for f in group), 5)
                    for key in ('async_ms', 'overlap_ms', 'wait_ms')))
        passes = [f['gpu_passes'] for f in group]
        print(name, lo, len(group), round(median(f['gpu_ms'] for f in group), 5),
              sum(f['gpu_ms'] >= p95 for f in group),
              sum(g['SSAO-depth'] > .1 for g in passes),
              sum(g['Async-wait'] > .7 for g in passes),
              sum(g['SSAO-depth'] > .1 and g['Async-wait'] > .7 for g in passes))
    return path, metrics


if __name__ == '__main__':
    print('run start_ms frames median_gpu tail depth_gt_0.1 wait_gt_0.7 both')
    names = ('costC-1', 'costM-1', 'costP-1', 'costC-2', 'costC-3', 'costP-2', 'costM-2', 'costC-4')
    paths, runs = zip(*(measure(name) for name in names))
    c, m, p = paths[:3]
    if len({c, m, p}) != 3 or paths != (c, m, p, c, c, p, m, c):
        raise ValueError('Runtime mismatch')
    groups = {}
    with open('reverse-perf.csv', 'w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['view', 'metric', 'p', 'C3', 'P', 'M', 'C4', 'P-C_mean', 'P-M', 'C_spread'])
        for key in runs[0]:
            a, packed, mask, b = (run[key] for run in runs[4:])
            delta = packed-(a+b)/2, packed-mask, abs(a-b)
            groups.setdefault(key[1:], []).append(delta)
            writer.writerow([*key, *(f'{x:.6f}' for x in (a, packed, mask, b, *delta))])
    print('metric p P-C_mean P-M C_spread above_C_spread faster_M')
    for key, rows in groups.items():
        print(*key, *(f'{median(v):.5f}' for v in zip(*rows)),
              sum(c > s for c, m, s in rows), sum(m < 0 for c, m, s in rows))
