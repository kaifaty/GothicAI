"""Compare the packed nearest candidate with A, the two C runs and M."""
import csv
import json
from pathlib import Path
from statistics import median

from mask_perf import segments, summarize


def profile(name):
    meta = json.loads((Path(name)/'run_meta.json').read_text(encoding='utf-8-sig'))
    if (meta['exit_code'] or not meta['bench_done'] or not meta['drawable_verified']
            or set(meta['drawable_history']) != {'1920x1080'} or meta['final_drawable'] != '1920x1080'
            or meta['oom_detected'] or meta['timed_out']):
        raise ValueError(name)
    views = list(segments(name))
    results = summarize(views)
    frames, = (valid for view, _, valid in views if view == 'relight')
    return meta['exe_path'], results, frames


def read(name):
    path, results, frames = profile(name)
    tail = [f for f in frames if f['gpu_ms'] >= results['relight', 'gpu', 95]]
    for label, group in [('all', frames), ('tail', tail)]:
        depth = [f['gpu_passes']['SSAO-depth'] for f in group]
        wait = [f['gpu_passes']['Async-wait'] for f in group]
        print(name, label, len(group), median(depth), median(wait),
              sum(d > .1 for d in depth), sum(w > .7 for w in wait),
              sum(d > .1 and w > .7 for d, w in zip(depth, wait)))
    return path, results


if __name__ == '__main__':
    print("run group frames median_depth median_wait depth_gt_0.1 wait_gt_0.7 both")
    paths, runs = zip(*(read(name) for name in ('costA-1', 'costC-1', 'costM-1', 'costP-1', 'costC-2')))
    if paths[1] != paths[4] or len(set(paths)) != 4:
        raise ValueError('Check the four runtimes and C repeat')
    if len(runs[0]) != 112 or any(run.keys() != runs[0].keys() for run in runs):
        raise ValueError('Expected eight metrics at two percentiles across seven segments')
    groups = {}
    with open('packed-perf.csv', 'w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['view', 'metric', 'p', 'A', 'C1', 'M', 'P', 'C2',
                         'P-A', 'P-C_mean', 'P-M', 'C_spread'])
        for key in runs[0]:
            a, b, m, p, c = (run[key] for run in runs)
            delta = p-a, p-(b+c)/2, p-m, abs(b-c)
            groups.setdefault(key[1:], []).append(delta)
            writer.writerow([*key, *(f'{x:.6f}' for x in (a, b, m, p, c, *delta))])
    print('metric p P-A P-C_mean P-M C_spread faster_A above_C_spread faster_M')
    for key, rows in groups.items():
        print(*key, *(f'{median(v):.5f}' for v in zip(*rows)),
              sum(a < 0 for a, c, m, s in rows), sum(c > s for a, c, m, s in rows),
              sum(m < 0 for a, c, m, s in rows))
