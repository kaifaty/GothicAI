"""Summarize paired captures with the project's submitted-interval reader."""
import csv
import gc
from pathlib import Path
import statistics
import sys

from perf_report import percentile, samples_from_profile

passes = ['GI-Trace', 'GI-Lighting', 'GI-RelightNew', 'GI-Integrate', 'GI-Alloc', 'GI-HashMap', 'GI-Stats']
counters = ['gi_probes_' + n for n in ('live', 'traced', 'relit', 'integrated', 'from_hits', 'freed')]
metrics = ['update', 'all_passes', 'gpu_ms', 'frame_ms', *passes, *counters]


def read(folder):
    samples, errors = samples_from_profile(folder/'frameprofile.csv')
    if errors:
        raise ValueError(errors)
    if {s[0] for s in samples} != {'entry', 'interior', 'relight', 'market', 'forest', 'turn', 'fast'}:
        raise ValueError(list(samples))
    for (segment, _), frames in samples.items():
        valid = [f for f in frames if f['gpu_ms'] and 'GI-Integrate' in f['gpu_passes']]
        if len(valid) < .95*len(frames):
            raise ValueError((folder, segment, len(valid), len(frames)))
        values = {k: [f['gpu_passes'].get(k, 0.) for f in valid] for k in passes}
        values.update({k: [f['amounts'][k] for f in frames] for k in counters})
        values['update'] = [sum(f['gpu_passes'].get(k, 0.) for k in passes[:4]) for f in valid]
        values['all_passes'] = [sum(f['gpu_passes'].get(k, 0.) for k in passes) for f in valid]
        values['gpu_ms'] = [f['gpu_ms'] for f in frames if f['gpu_ms']]
        values['frame_ms'] = [f['frame_ms'] for f in frames]
        for metric in metrics:
            for p in (50, 95):
                yield segment, metric, p, len(values[metric]), percentile(values[metric], p/100)


if __name__ == '__main__':
    rows = {}
    folders = [Path(p) for p in sys.argv[1:]]
    if len(folders) != 4:
        raise ValueError('Pass two baseline folders followed by two candidate folders')
    with open('runs.csv', 'w', newline='') as out:
        writer = csv.writer(out, lineterminator='\n')
        writer.writerow(['run', 'view', 'metric', 'p', 'count', 'value'])
        for folder in folders:
            for view, metric, p, count, value in read(folder):
                rows.setdefault((view, metric, p), []).append(value)
                writer.writerow([folder.name, view, metric, p, count, round(value, 7)])
            out.flush()
            gc.collect()
    writer = csv.writer(open('summary.csv', 'w', newline=''), lineterminator='\n')
    writer.writerow(['view', 'metric', 'p', 'base', 'candidate', 'delta', 'spread'])
    for key, values in rows.items():
        a = statistics.median(values[:2])
        b = statistics.median(values[2:])
        writer.writerow([*key, *(round(x, 7) for x in (a, b, b-a, max(values[:2])-min(values[:2])))])
