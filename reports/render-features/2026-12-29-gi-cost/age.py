"""Summarize the diagnostic frame stamps independently of timing runs."""
import csv
from pathlib import Path
import re
import sys

fields = ['live','traced','relit','integrated','newList','useAge','shAge','shGap','dirAge','dirGap','seenDirAge']
with open('age.csv','w',newline='') as out:
    w = csv.writer(out,lineterminator='\n')
    w.writerow(['run','selection','frames','first','last','missing','periods',*fields,'stale','mismatch'])
    for arg in sys.argv[1:]:
        folder = Path(arg)
        text = (folder/'log.txt').read_text(errors='replace')
        bench = (folder/'bench.log').read_text(errors='replace')
        if 'arena failed' in bench or not bench.rstrip().endswith('done'):
            raise ValueError(arg)
        rows = [dict((k,int(v)) for k,v in re.findall(r'(\w+)=(\d+)',line))
                for line in text.splitlines() if 'GIAGE frame=' in line]
        rows.sort(key=lambda r:r['frame'])
        if not rows or len(set(r['frame'] for r in rows))!=len(rows):
            raise ValueError('Missing or duplicate frames in '+arg)
        groups = {'all':rows,'first32':rows[:32]}
        for r in rows:
            if r['reset']:
                groups['reset'+str(r['frame'])]=[r]
        for shot, frame in re.findall(r'lamp: shot (1|11) frame (\d+)',text):
            groups['afterShot'+shot]=[r for r in rows if int(frame)<=r['frame']<int(frame)+32]
        for label, group in groups.items():
            first,last = group[0]['frame'],group[-1]['frame']
            w.writerow([arg,label,len(group),first,last,last-first+1-len(group),
                        '/'.join(str(p) for p in sorted(set(r['period'] for r in group))),
                        *(max(r[k] for r in group) for k in fields),
                        *(sum(r[k] for r in group) for k in ('stale','mismatch'))])
