"""Audit slow submitted intervals with existing profiles. Zones may overlap."""
import csv
from pathlib import Path
import statistics
import sys
import gc

from perf_report import percentile, samples_from_profile

zones = ['tick', 'fence_poll', 'encode', 'record_join', 'pipe_submit', 'pipe_present', 'bench', 'world_logic']
with open('intervals.csv', 'w', newline='') as out:
    w = csv.writer(out, lineterminator='\n')
    w.writerow(['run', 'view', 'group', 'count', 'over8.33pct', 'retry_pct', 'mean', 'p50', 'p95', 'p99',
                'mean_gpu', 'mean_cpu', 'mean_outside_attempts', *zones])
    for folder in sys.argv[1:]:
        data, warnings = samples_from_profile(Path(folder)/'frameprofile.csv')
        if warnings:
            raise ValueError(warnings)
        for (view, _), frames in data.items():
            cut = percentile([f['frame_ms'] for f in frames], .95)
            for label, rows in [('all', frames), ('tail', [f for f in frames if f['frame_ms'] >= cut]),
                                ('single', [f for f in frames if f['attempts'] == 1]),
                                ('retry', [f for f in frames if f['attempts'] > 1])]:
                if not rows:
                    continue
                times = [f['frame_ms'] for f in rows]
                mean = statistics.mean
                vals = [100*mean(t>1000/120 for t in times), 100*mean(f['attempts']>1 for f in rows), mean(times),
                        *(percentile(times, p) for p in (.5,.95,.99)), mean(f['gpu_ms'] for f in rows if f['gpu_ms']),
                        mean(f['cpu_ms'] for f in rows), mean(f['frame_ms']-f['cpu_ms'] for f in rows),
                        *(mean(f['zones'][z] for f in rows) for z in zones)]
                w.writerow([folder,view,label,len(rows),*(round(v,5) for v in vals)])
        del data
        gc.collect()
