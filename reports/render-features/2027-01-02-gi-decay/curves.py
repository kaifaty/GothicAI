"""Extract the gap curve from scan.py output, in actual GI frames."""
import csv
import sys
from pathlib import Path

writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('run', 'frames', 'seconds', 'ambient_y', 'remaining_pct', 'display_255'))
for path in sorted(map(Path, sys.argv[1:])):
    with path.open() as stream:
        samples = [r for r in csv.DictReader(stream) if r['region']=='gap']
    base = samples[10]
    assert base['shot']=='moved9' and samples[-1]['shot']=='tail3'
    hz = int(path.stem.split('-')[1])
    for row in samples[10:]:
        frames = int(row['frame']) - int(base['frame'])
        seconds = frames/hz
        assert abs(seconds - (int(row['world_ms'])-int(base['world_ms']))/14500)<.002
        assert not frames or float(row['lamp'])==0
        pct = 100*float(row['ambient'])/float(base['ambient'])
        writer.writerow((path.stem, frames, f'{seconds:.4f}', row['ambient'], f'{pct:.4f}', row['display_255']))
