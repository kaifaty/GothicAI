"""Test whether a skipped world step predicts a short frame."""
import csv
from statistics import mean, correlation
from pathlib import Path
import sys
from perf_report import percentile

def report(prefix,runs):
    with open(prefix+'-step.csv','w',newline='') as stream:
        w=csv.writer(stream,lineterminator='\n')
        w.writerow('run view n skipped below_threshold mismatch transitions skip_begin_correlation p95_skipped prev_skip_p95 tick0 tick1 fence0 fence1 begin0 begin1 present0 present1 end0 end1'.split())
        for run in runs:
            threshold = 4 if run.startswith('d3202-') else 5
            with (Path(run)/'frameprofile.csv').open() as source:
                groups={}
                for r in csv.DictReader(source):
                    view=r['segment'].split('/')[0]
                    if view not in ('perf-turn','perf-fast','perf-market','perf-forest'): continue
                    if any(int(r[k+'_calls'])!=1 for k in ('tick','fence_poll','submit','present')):
                        raise ValueError([run,view,r['attempt'],[r[k+'_calls'] for k in ('tick','fence_poll','submit','present')]])
                    groups.setdefault(view,[]).append({k:int(r[k]) for k in ('dt','tick_first_ns','tick_ns','begin_ns','fence_poll_ns','present_first_ns','present_last_ns')})
            for view,fs in groups.items():
                ids=range(1,len(fs)-1)
                last=None
                gaps={}
                for i,r in enumerate(fs):
                    t=r['tick_first_ns']//1000000
                    if last is not None: gaps[i]=t-last
                    if r['dt']: last=t
                def delta(k,i):return (fs[i+1][k]-fs[i][k])/1e6
                skip=[int(r['dt']==0) for r in fs]
                x=[delta('begin_ns',i) for i in ids]
                lo=percentile(x,.95)
                tail=[i for i in ids if delta('begin_ns',i)>=lo]
                vals=[len(ids),sum(skip[i] for i in ids),sum(g<threshold for g in gaps.values()),sum((g<threshold)!=bool(skip[i]) for i,g in gaps.items()),
                      sum(skip[i]!=skip[i-1] for i in ids),correlation(skip[1:-1],x) if len(set(skip[1:-1]))>1 else '',
                      mean(skip[i] for i in tail),mean(skip[i-1] for i in tail)]
                for k in ('tick_ns','fence_poll_ns','begin_ns','present_first_ns','present_last_ns'):
                    for flag in (1,0):
                        xs=[fs[i][k]/1e6 if k in ('tick_ns','fence_poll_ns') else delta(k,i) for i in ids if skip[i]==flag]
                        vals.append(mean(xs) if xs else '')
                w.writerow([run,view]+[round(v,5) if isinstance(v,float) else v for v in vals])

if __name__=='__main__':
    report(sys.argv[1],sys.argv[2:])
