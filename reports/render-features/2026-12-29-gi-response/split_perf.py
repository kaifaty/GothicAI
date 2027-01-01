"""Measure P, split blur R, GI-first Q and P in one reservation."""
import csv
from collections import defaultdict
from statistics import median

from order_dispatch import compare
from order_perf import measure


if __name__ == '__main__':
    names = ('costP-5', 'costR-1', 'costQ-2', 'costP-6')
    paths, runs = zip(*(measure(name) for name in names))
    if paths[0] != paths[3] or len(set(paths)) != 3:
        raise ValueError('Runtime mismatch')
    groups = defaultdict(list)
    with open('split-perf.csv', 'w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['view', 'metric', 'p', 'P5', 'R', 'Q', 'P6', 'R-P_mean', 'R-Q', 'P_spread'])
        for key in runs[0]:
            a, r, q, b = (run[key] for run in runs)
            delta = r-(a+b)/2, r-q, abs(a-b)
            if key[0] != 'early':
                groups[key[1:]].append(delta)
            writer.writerow([*key, *(f'{x:.6f}' for x in (a, r, q, b, *delta))])
    print('metric p R-P_mean R-Q below_P_spread above_P_spread')
    for key, rows in groups.items():
        print(*key, round(median(p for p, q, s in rows), 6), round(median(q for p, q, s in rows), 6),
              sum(p < -s for p, q, s in rows), sum(p > s for p, q, s in rows))
    compare(names[1], (names[0], names[2], names[3]))
