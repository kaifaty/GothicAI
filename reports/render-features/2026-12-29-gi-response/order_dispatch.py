"""Align GI stats as in #3313 and match the actual integration dispatch."""
import csv
from collections import defaultdict
from itertools import groupby
from pathlib import Path
from statistics import mean

from match3313 import pairs
from perf_report import QUEUE_WAITS, common_length


def span(row):
    t = int(row['begin_ns'])
    return t, t+int(row['gpu_ns'])


def dispatches(name):
    folder = Path(name)
    with (folder/'frameprofile.csv').open() as stream:
        frames = {r['attempt']: r for r in csv.DictReader(stream)}
    pending = {}
    with (folder/'frameprofile.csv.gpu.csv').open() as stream:
        for i, group in groupby(csv.DictReader(stream), lambda r: r['attempt']):
            frame = frames[i]
            rows = list(group)
            slot = frame['cmd_id']
            view = frame['segment'].split('/')[0]
            prev = pending.pop(slot, None)
            if (not view.startswith('perf-') or frame['outcome'] != '1' or
                    any(r['valid'] != '1' or not r['begin_ns'] for r in rows) or
                    not any(r['labels'] == 'GI-Stats' for r in rows)):
                continue
            # The next use of this command slot reports the previous writer's counts.
            if prev and prev['view'] == view:
                yield dict(prev, probes=int(frame['gi_probes_integrated']))
            work = [span(r) for r in rows if r['queue'] == 'async'
                    and r['labels'] == 'GI-Integrate' and int(r['dispatch_calls'])]
            if len(work) != 1:
                continue
            gfx = [r for r in rows if r['queue'] == 'graphics' and r['labels'] not in QUEUE_WAITS]
            pending[slot] = dict(view=view, duration=work[0][1]-work[0][0],
                                 overlap=common_length(work, [span(r) for r in gfx]),
                                 vsm=common_length(work, [span(r) for r in gfx if r['labels'].startswith('VSM-')]),
                                 fog=common_length(work, [span(r) for r in gfx if r['labels'].startswith('Fog-')]))


def compare(candidate, controls):
    data = defaultdict(list)
    for name in (candidate, *controls):
        for record in dispatches(name):
            data[name, record['view']].append(record)
    print(candidate, 'view control pairs candidate-control_ms(duration overlap vsm fog)')
    for view in sorted({v for _, v in data}):
        for control in controls:
            matched = list(pairs(data[candidate, view], data[control, view]))
            delta = [round(mean(q[k]-p[k] for q, p in matched)/1e6, 5)
                     for k in ('duration', 'overlap', 'vsm', 'fog')] if matched else []
            print(view, control, len(matched), *delta)


if __name__ == '__main__':
    compare('costQ-1', ('costP-3', 'costP-4'))
