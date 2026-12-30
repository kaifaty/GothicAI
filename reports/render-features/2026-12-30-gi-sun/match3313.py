"""Pair frames by integrated count, without reusing frames in a comparison."""
import csv
from collections import defaultdict
from statistics import mean
import sys


def pairs(left,right):
    buckets = defaultdict(list)
    for r in right:
        buckets[r['probes']].append(r)
    for r in left:
        same = buckets[r['probes']]
        if same:
            yield r, same.pop(0)


def report(name):
    data = defaultdict(list)
    with open(name+'.csv') as stream:
        for row in csv.DictReader(stream):
            data[row['view'],row['run']].append(row)
    keys = ['probes','new','integrate','sun','sun_overlap','vsm_overlap','sun_offset','wait']
    def avg(rows,key):
        return round(mean(int(r[key]) for r in rows) / (1 if key in ['probes','new'] else 1e6),6)
    with open(name+'-runs.csv','w',newline='') as stream:
        w = csv.writer(stream,lineterminator='\n')
        w.writerow(['view','run','n','mhz']+keys)
        for (view,run),rows in sorted(data.items()):
            w.writerow([view,run,len(rows),rows[0]['mhz']]+[avg(rows,k) for k in keys])
    comparisons = [('control-a','late-b'),('control-d','late-c'),('read-u','late-b'),('read-u','late-c')] if name.startswith('archive') else [
        ('a3313-1','j3313-1'),('a3313-2','j3313-2'),('u3313-1','b3313-1'),
        ('a3313-1','c3313-1'),('a3313-2','c3313-2'),('a3313-1','u3313-1'),('a3313-2','u3313-1')]
    with open(name+'-matched.csv','w',newline='') as stream:
        w = csv.writer(stream,lineterminator='\n')
        w.writerow(['view','base','test','n','probes']+['delta_'+k for k in keys[1:]])
        for view in sorted(set(k[0] for k in data)):
            for a,b in comparisons:
                matches = list(pairs(data[view,a],data[view,b]))
                if not matches:
                    continue
                left,right = zip(*matches)
                w.writerow([view,a,b,len(left),avg(left,'probes')]+[round(avg(right,k)-avg(left,k),6) for k in keys[1:]])


if __name__=='__main__':
    report(sys.argv[1])
