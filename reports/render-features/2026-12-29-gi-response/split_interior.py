"""Locate concentrated GPU timing outliers without changing the route result."""
import csv
from collections import Counter, defaultdict
from pathlib import Path
from statistics import median

from perf_report import percentile


def inspect(name):
    folder = Path(name)
    with (folder/'frameprofile.csv').open() as stream:
        frames = [r for r in csv.DictReader(stream)
                  if r['segment'] == 'perf-interior/view-1' and r['outcome'] == '1']
    gpu = {r['attempt']: int(r['gpu_ns'])/1e6 for r in frames[:-1]
           if r['gpu_done'] == '1' and int(r['gpu_ns']) > 0}
    numbers = {r['attempt']: int(r['frame']) for r in frames}
    markers = defaultdict(Counter)
    with (folder/'frameprofile.csv.gpu.csv').open() as stream:
        for r in csv.DictReader(stream):
            if r['attempt'] in gpu and r['queue'] == 'graphics' and r['valid'] == '1':
                markers[r['attempt']][r['labels']] += int(r['gpu_ns'])/1e6
    cutoff = percentile(list(gpu.values()), .95)
    tail = [i for i in gpu if gpu[i] >= cutoff]
    body = [i for i in gpu if gpu[i] < cutoff]
    labels = set().union(*(m.keys() for m in markers.values()))
    normal = {k: median(markers[i][k] for i in body) for k in labels}
    largest = {i: max((markers[i][k]-normal[k], k) for k in labels) for i in gpu}
    print(name, len(gpu), round(cutoff, 6), len(tail), min(numbers[i] for i in tail),
          max(numbers[i] for i in tail), round(median(largest[i][0] for i in tail), 6))
    print(Counter(largest[i][1] for i in tail if largest[i][0] > .5))
    for group in (gpu, tail):
        print('above 0.5 ms inside and outside frames 604-731',
              sum(largest[i][0] > .5 and 604 <= numbers[i] <= 731 for i in group),
              sum(largest[i][0] > .5 and not 604 <= numbers[i] <= 731 for i in group))


if __name__ == '__main__':
    for run in ('costP-5', 'costR-1', 'costQ-2', 'costP-6'):
        inspect(run)
