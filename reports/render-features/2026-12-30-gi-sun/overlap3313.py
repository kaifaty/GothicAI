"""Measure GPU marker intersections and align probe readback to its writer."""
import csv
from itertools import groupby
from pathlib import Path
from statistics import median
import sys


def load(run):
    folder = Path(run)
    with (folder/'nvidia-smi.csv').open() as stream:
        samples = [r for r in csv.reader(stream) if len(r)==6 and r[4].strip().isdigit() and r[5].strip().isdigit() and int(r[5])>=90]
    print(run, len(samples), 'busy samples', flush=True)
    clock = median(int(r[4]) for r in samples) if samples else ''
    with (folder/'frameprofile.csv').open() as stream:
        frames = {r['attempt']:r for r in csv.DictReader(stream)}
    pending = {}
    with (folder/'frameprofile.csv.gpu.csv').open() as stream:
        for i, group in groupby(csv.DictReader(stream), lambda r:r['attempt']):
            rows = list(group)
            f = frames[i]
            slot = f['cmd_id']
            view = f['segment'].split('/')[0]
            prev = pending.pop(slot, None)
            if f['outcome']!='1' or any(r['valid']!='1' or not r['begin_ns'] for r in rows):
                continue
            if not any(r['labels']=='GI-Stats' for r in rows):
                continue
            if prev and prev['view']==view:
                yield dict(prev, probes=int(f['gi_probes_integrated']), new=int(f['gi_probes_traced']))
            if view not in ('perf-turn','perf-forest','perf-fast'):
                continue
            def span(r):
                t = int(r['begin_ns'])
                return t,t+int(r['gpu_ns'])
            work = [span(r) for r in rows if r['labels']=='GI-Integrate' and r['queue']=='async' and int(r['dispatch_calls'])]
            sun = [span(r) for r in rows if r['labels'].startswith('DirectSunLight') and int(r['draw_calls'])]
            vsm = [span(r) for r in rows if r['labels'].startswith('VSM-') and r['queue']=='graphics']
            if len(work)!=1 or len(sun)!=1 or not vsm:
                continue
            a,b = work[0]
            s,t = sun[0]
            def overlap(intervals):
                return sum(max(0,min(y,b)-max(x,a)) for x,y in intervals)
            pending[slot] = dict(run=run, view=view, mhz=clock, integrate=b-a, sun=t-s,
                                 sun_overlap=overlap(sun), vsm_overlap=overlap(vsm),
                                 sun_offset=s-a, wait=sum(int(r['gpu_ns']) for r in rows if r['labels']=='Async-wait'))


def main(name, *runs):
    with open(name+'.csv','w',newline='') as stream:
        w = None
        for run in runs:
            rows = list(load(run))
            if not rows:
                raise ValueError(run)
            if not w:
                w = csv.DictWriter(stream, fieldnames=rows[0], lineterminator='\n')
                w.writeheader()
            w.writerows(rows)
            print(run,len(rows),rows[0],flush=True)


if __name__=='__main__':
    main(*sys.argv[1:])
