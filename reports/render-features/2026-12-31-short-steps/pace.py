"""The pace of frames and of the world in them: pace.py OUT.csv RUN_FOLDER... (frameprofile.csv in each)."""
import csv
import sys
from collections import defaultdict
from pathlib import Path
from statistics import mean

HEAD = ('run view frames begin_p50 begin_p95 begin_p99 begin_max over_8.33_pct no_step_pct '
        'step_error_ms tick_ms cpu_ms gpu_p50 gpu_p95').split()


def percentile(values, fraction):
    values = sorted(values)
    return values[min(len(values)-1, int(fraction*len(values)))]


def rows(folder):
    views = defaultdict(list)
    with (Path(folder)/'frameprofile.csv').open() as stream:
        for r in csv.DictReader(stream):
            view = r['segment'].split('/')[0]
            if view.startswith('perf-') and r['outcome'] == '1':
                views[view].append(r)
    for view, frames in views.items():
        pairs = [(a, b) for a, b in zip(frames, frames[1:]) if int(b['attempt']) == int(a['attempt'])+1]
        begin = [(int(b['begin_ns'])-int(a['begin_ns']))/1e6 for a, b in pairs]
        step = [int(a['dt']) for a, b in pairs]
        # how far the world moves in a frame against how long the frame before it took to come
        error = [abs(s-(int(b['tick_first_ns'])-int(a['tick_first_ns']))/1e6)
                 for (a, b), s in zip(pairs, step[1:]+step[-1:])]
        gpu = [int(a['gpu_ns'])/1e6 for a, b in pairs if int(a['gpu_ns'])]
        cpu = [(int(a['end_ns'])-int(a['begin_ns'])-int(a['fence_poll_ns'])-int(a['present_ns']))/1e6 for a, b in pairs]
        yield [Path(folder).name, view, len(begin), percentile(begin, .5), percentile(begin, .95), percentile(begin, .99),
               max(begin), 100*mean(x > 8.33 for x in begin), 100*mean(s == 0 for s in step),
               mean(error), mean(int(a['tick_ns']) for a, b in pairs)/1e6, percentile(cpu, .5),
               percentile(gpu, .5) if gpu else '', percentile(gpu, .95) if gpu else '']


if __name__ == '__main__':
    with open(sys.argv[1], 'w', newline='') as out:
        table = csv.writer(out, lineterminator='\n')
        table.writerow(HEAD)
        for folder in sys.argv[2:]:
            for row in rows(folder):
                table.writerow([round(x, 3) if isinstance(x, float) else x for x in row])
