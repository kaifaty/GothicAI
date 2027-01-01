"""Summarize A, C, mask, C in one quiet reservation."""
import csv
import json
from pathlib import Path

from perf_report import percentile, samples_from_profile


def segments(name):
    folder = Path(name)
    events = [json.loads(s) for s in (folder/'events.jsonl').read_text(encoding='utf-8').splitlines() if s]
    ends = [e for e in events if e.get('kind') == 'route_end']
    if (len(ends) != 1 or not ends[0]['pass'] or abs(ends[0]['length_cm']-54618) > 100 or
            abs(ends[0]['elapsed_ms']-27310) > 500 or sum(e['kind'] == 'perf_segment' for e in events) != 7 or
            any(e['kind'].endswith('error') or e.get('pass') is False for e in events)):
        raise ValueError(name)
    samples, warnings = samples_from_profile(folder/'frameprofile.csv')
    if warnings or {s[0] for s in samples} != set('entry interior relight market forest turn fast'.split()):
        raise ValueError((warnings, list(samples)))
    for (view, _), frames in samples.items():
        valid = [f for f in frames if f['gpu_ms'] and 'GI-Integrate' in f['gpu_passes']
                 and 'GI-Ambient-Half' in f['gpu_passes']]
        if len(valid) < .95*len(frames) or not valid:
            raise ValueError((view, len(valid), len(frames)))
        yield view, frames, valid


def summarize(segments):
    result = {}
    for view, frames, valid in segments:
        times = {'frame': [f['frame_ms'] for f in frames], 'gpu': [f['gpu_ms'] for f in valid]}
        for k in ('SSAO', 'SSAO-blur', 'SSAO-depth', 'Async-wait', 'GI-Integrate', 'GI-Ambient-Half'):
            times[k] = [f['gpu_passes'][k] for f in valid if k in f['gpu_passes']]
        for metric, values in times.items():
            if values:
                for p in (50, 95):
                    result[view, metric, p] = percentile(values, p/100)
    return result


def measure(name):
    return summarize(segments(name))


if __name__ == '__main__':
    runs = [measure(name) for name in ('maskA-1', 'maskC-1', 'maskM-1', 'maskC-2')]
    with open('mask-perf.csv', 'w', newline='') as out:
        writer = csv.writer(out, lineterminator='\n')
        writer.writerow(['view', 'metric', 'p', 'A', 'C1', 'M', 'C2', 'M-A', 'M-C_mean', 'C_spread'])
        for key in runs[0]:
            a, c, m, d = (run[key] for run in runs)
            writer.writerow([*key, *(f'{x:.6f}' for x in (a, c, m, d, m-a, m-(c+d)/2, abs(c-d)))])
