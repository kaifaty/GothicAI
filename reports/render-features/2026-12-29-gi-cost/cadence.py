"""Look for short/long alternation and decompose intervals near the failed quantiles."""
import csv
from pathlib import Path
import statistics
import sys

from perf_report import percentile, samples_from_profile

mean = statistics.mean
with open('cadence.csv', 'w', newline='') as out:
    w = csv.writer(out, lineterminator='\n')
    w.writerow(['run','view','p','count','lag1','pair_p95','ms','previous','next','outside','fence','tick',
                'record_join','rest','gpu','queue_wait'])
    for folder in sys.argv[1:]:
        data, warnings = samples_from_profile(Path(folder)/'frameprofile.csv')
        if warnings:
            raise ValueError(warnings)
        for (view, _), frames in data.items():
            if view not in ('market','turn','fast','forest'):
                continue
            t = [f['frame_ms'] for f in frames]
            lag = statistics.correlation(t[:-1],t[1:])
            paired = percentile([(a+b)/2 for a,b in zip(t,t[1:])],.95)
            p = 50 if view=='market' else 95
            lo, hi = [percentile(t,(p+i)/100) for i in (-1,1)]
            ids = [i for i in range(1,len(t)-1) if lo<=t[i]<=hi]
            subset = [frames[i] for i in ids]
            zones = [mean(f['zones'][z] for f in subset) for z in ('fence_poll','tick','record_join')]
            cpu = mean(f['cpu_ms'] for f in subset)
            ms = mean(t[i] for i in ids)
            waits = [f['queues']['wait_ms'] for f in subset]
            vals = [lag,paired,ms,mean(t[i-1] for i in ids),mean(t[i+1] for i in ids),ms-cpu,*zones,
                    cpu-sum(zones),mean(f['gpu_ms'] for f in subset)]
            w.writerow([folder,view,p,len(ids),*(round(v,5) for v in vals),'' if None in waits else round(mean(waits),5)])
        del data
