"""Find the first stable samples of repeated runs, after checking that the runs are comparable.

python settle.py jump rows.csv jump-1 jump-2
python settle.py torch rows.csv torch-1 torch-2 --control dark-1 dark-2
"""
import argparse
import csv
import sys
from collections import defaultdict

import numpy as np

FLOOR = .0004                       # linear Y, the acceptance floor of the study
BEFORE = {'jump': ('noon', 'before'), 'torch': ('base', 'still')}
START = {'jump': 'now', 'torch': 'hold5'}


def load(path):
    rows = defaultdict(lambda: defaultdict(list))
    with open(path, newline='') as file:
        for r in csv.DictReader(file):
            rows[r['run']][r['region']].append(
                (r['shot'], int(r['frame']), int(r['world_ms']), float(r['ambient']), float(r['lamp'])))
    return rows


def column(samples, k):
    return np.array([s[k] for s in samples])


def comparable(rows, runs, shots):
    """The largest difference before the event.  Another build or content set shows up here."""
    worst = 0
    for region, first in rows[runs[0]].items():
        for run in runs[1:]:
            other = rows[run][region]
            if [s[:3] for s in first] != [s[:3] for s in other]:
                sys.exit(f'{runs[0]} and {run} differ in shots, frames or clocks')
            for a, b in zip(first, other):
                if a[0] in shots:
                    worst = max(worst, abs(a[3]-b[3]), abs(a[4]-b[4]))
    if worst > FLOOR/4:
        sys.exit(f'{", ".join(runs)} differ by {worst:.6f} before the event: '
                 'check the build and the content set')
    return worst


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument('test', choices=START)
    parser.add_argument('rows')
    parser.add_argument('runs', nargs='+')
    parser.add_argument('--control', nargs='+', default=[])
    args = parser.parse_args()
    if (args.test == 'torch') != bool(args.control):
        parser.error('the torch needs an unlit control, the jump has none')
    rows = load(args.rows)
    if missing := [r for r in args.runs+args.control if r not in rows]:
        parser.error(f'no such run: {", ".join(missing)}')
    before = comparable(rows, args.runs+args.control, BEFORE[args.test])

    shots = [s[0] for s in next(iter(rows[args.runs[0]].values()))]
    start = shots.index(START[args.test])
    frames = column(next(iter(rows[args.runs[0]].values())), 1)
    spread, table = 0, []
    for region in rows[args.runs[0]]:
        signals = np.array([column(rows[r][region], 3) for r in args.runs])
        spread = max(spread, np.ptp(signals, axis=0).max())
        if args.control:
            excess = signals-np.mean([column(rows[r][region], 3) for r in args.control], axis=0)
            initial = excess[:, start]
        else:
            excess = signals-np.median(signals[:, -3:], axis=1, keepdims=True)
            initial = excess[:, [shots.index(s) for s in BEFORE['jump']]].mean(axis=1)
        band = np.maximum(np.maximum(FLOOR, .1*abs(initial)), 3*excess[:, -3:].std(axis=1))
        if not (abs(initial) > band).all():
            continue
        stable = []
        for e, b in zip(excess, band):
            outside = np.flatnonzero(abs(e[start:]) > b)
            k = start+(outside[-1]+1 if outside.size else 0)
            stable.append(frames[k]-frames[start] if k < len(shots) else None)
        cov = signals[:, -3:].std(axis=1)/signals[:, -3:].mean(axis=1)
        table.append((region, initial, band, stable, cov))

    print(f'largest difference before the event {before:.6f}, between repeats {spread:.6f}')
    print(f'{len(table)} of {len(rows[args.runs[0]])} regions respond in every repeat')
    print('region,initial excess,band,first stable GI frame,variation %')
    for region, *values, cov in table:
        cells = ['/'.join(f'{x:.5f}' for x in v) for v in values[:2]]
        print(region, *cells, '/'.join(map(str, values[2])), '/'.join(f'{100*c:.2f}' for c in cov), sep=',')


if __name__ == '__main__':
    main()
