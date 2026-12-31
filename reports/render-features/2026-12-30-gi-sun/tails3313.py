import csv
from pathlib import Path
from statistics import mean,correlation
from perf_report import percentile, samples_from_profile
with open('tails3313.csv','w',newline='') as stream:
    w=csv.writer(stream,lineterminator='\n')
    w.writerow(['run','view','n','lag1','pair95','prev','frame','fence','tick','gpu','wait','integrate','light','vsm','sun','trace'])
    for run in 'a3313-1 c3313-1 c3313-2 a3313-2'.split():
        data,warnings=samples_from_profile(Path(run)/'frameprofile.csv')
        if warnings: raise ValueError(warnings)
        for (view,_),fs in data.items():
            if view not in ('market','forest'): continue
            if view=='forest': fs=[f for f in fs if f['gpu_ms'] and 'GI-Integrate' in f['gpu_passes'] and 'GI-Ambient-Half' in f['gpu_passes']]
            x=[f['frame_ms'] for f in fs]
            y=x if view=='market' else [f['gpu_ms'] for f in fs]
            lo,hi=percentile(y,.94),percentile(y,.96)
            ids=[i for i in range(1,len(x)) if lo<=y[i]<=hi]
            subset=[fs[i] for i in ids]
            row=[correlation(x[:-1],x[1:]),percentile([(a+b)/2 for a,b in zip(x,x[1:])],.95),mean(x[i-1] for i in ids),mean(x[i] for i in ids)]
            row += [mean(f['zones'][z] for f in subset) for z in ('fence_poll','tick')]
            row += [mean(f['gpu_ms'] for f in subset)]
            for key in ('Async-wait','GI-Integrate','GI-Lighting','VSM-','DirectSunLight','GI-Trace'):
                row.append(mean(sum(v for k,v in f['gpu_passes'].items() if k.startswith(key)) for f in subset))
            w.writerow([run,view,len(ids),*(round(v,5) for v in row)])
