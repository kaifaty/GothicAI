"""Measure pacing at successive boundaries of serial rendering."""
import csv
from collections import defaultdict
from pathlib import Path
from statistics import mean, correlation
import sys

from perf_report import percentile


def samples(folder):
    groups = defaultdict(list)
    with (Path(folder)/'frameprofile.csv').open() as stream:
        for r in csv.DictReader(stream):
            view = r['segment'].split('/')[0]
            if view not in ('perf-turn','perf-fast','perf-market','perf-forest'):
                continue
            if int(r['overflow']) or r['outcome']!='1':
                raise ValueError((folder,view,r['attempt'],r['outcome']))
            row = {k:int(r[k]) for k in ('attempt','cmd_id','begin_ns','fence_poll_last_ns','submit_first_ns',
                   'present_first_ns','present_last_ns','fence_poll_ns','tick_ns','encode_ns','submit_ns',
                   'present_ns','limiter_ns','gpu_ns','record_join_ns')}
            stamps = [row[k] for k in ('begin_ns','fence_poll_last_ns','submit_first_ns','present_first_ns','present_last_ns')]
            if sorted(stamps)!=stamps or not row['gpu_ns']:
                raise ValueError(row)
            groups[view].append(row)
    if len(groups)!=4:
        raise ValueError(groups.keys())
    return groups


def rounded(values):
    return [round(v,6) for v in values]


def report(prefix,runs):
    with open(prefix+'-cadence.csv','w',newline='') as out, open(prefix+'-slots.csv','w',newline='') as slots:
        w = csv.writer(out,lineterminator='\n')
        s = csv.writer(slots,lineterminator='\n')
        w.writerow(['run','view','edge','n','p50','p95','over_8.33_pct','lag1','lag2','slot0','slot1'])
        zones = ['fence_poll','tick','record_join','encode','submit','present','limiter','gpu']
        s.writerow(['run','view','group','n','begin','post_wait','present_start','previous_begin']+zones)
        for run in runs:
            for view,rows in samples(run).items():
                if any(b['attempt']!=a['attempt']+1 or a['cmd_id']==b['cmd_id'] for a,b in zip(rows,rows[1:])):
                    raise ValueError((run,view,'slot gap'))
                ids = range(len(rows)-1)
                def delta(k):
                    return [(rows[i+1][k]-rows[i][k])/1e6 for i in ids]
                start = delta('begin_ns')
                post = delta('fence_poll_last_ns')
                present = delta('present_first_ns')
                for edge,x in [('begin',start),('post_wait',post),('submit',delta('submit_first_ns')),
                               ('present',present),('returned',delta('present_last_ns')),
                               ('gpu',[rows[i]['gpu_ns']/1e6 for i in ids])]:
                    if min(x)<=0:
                        raise ValueError((run,view,edge,min(x)))
                    stats = [percentile(x,.5),percentile(x,.95),100*sum(v>8.33 for v in x)/len(x),
                             correlation(x[:-1],x[1:]),correlation(x[:-2],x[2:])]
                    stats.extend(mean(x[i] for i in ids if rows[i]['cmd_id']==slot) for slot in (0,1))
                    w.writerow([run,view,edge,len(x),*rounded(stats)])
                lo,hi = percentile(start,.94),percentile(start,.96)
                median = percentile(start,.5)
                for group,which in [('all',list(ids)[1:]),('near95',[i for i in ids if i and lo<=start[i]<=hi]),
                                    ('short',[i for i in ids if i and start[i]<median])]:
                    values = [mean(x[i] for i in which) for x in (start,post,present)]
                    values.append(mean(start[i-1] for i in which))
                    values.extend(mean(rows[i][z+'_ns'] for i in which)/1e6 for z in zones)
                    s.writerow([run,view,group,len(which),*rounded(values)])


if __name__=='__main__':
    report(sys.argv[1],sys.argv[2:])
