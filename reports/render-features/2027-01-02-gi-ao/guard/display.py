from pathlib import Path
import numpy as np
from PIL import Image
import re
for scenario,count in [('room',16),('game',24)]:
    roots=[Path(build+'-'+scenario+'-gi') for build in ['base','fix']]
    def shots(root):
        log=(root/'bench.log').read_text(errors='replace')
        assert log.rstrip().endswith('done')
        assert 'gi = 1,' in (root/'log.txt').read_text(errors='replace')
        return re.findall(r'^shot (\S+)$',log,re.M)
    logs = [(r/"bench.log").read_text(errors="replace").splitlines()[1:] for r in roots]
    if logs[0] != logs[1]:
        raise ValueError(f"{scenario}: benchmark events differ")
    names=shots(roots[0])
    assert len(names)==count and names==shots(roots[1])
    last=None
    for name in names:
        a,b=[np.asarray(Image.open(r/(name+'.png')).convert('RGB'),dtype='f') for r in roots]
        d=(b-a)@np.array([.2126,.7152,.0722],dtype='f')
        h,w=d.shape
        cells=d.reshape(h//8,8,w//8,8).mean(axis=(1,3))
        motion=abs(d-last).mean() if last is not None else 0
        print(name, *(f'{x:.4f}' for x in [d.mean(),abs(d).mean(),np.percentile(abs(d),95),abs(cells).max(),motion]))
        last=d
