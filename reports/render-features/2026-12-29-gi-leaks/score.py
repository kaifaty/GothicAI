"""Measure the moving room captures and the repeated game views."""
import csv
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from measure import GAME, Y, shots, rounded


def load(scene, variant, count, shape, names):
    root = Path(f'motion{variant}-{scene}-gi')
    labels, frames = shots(root, count)
    if labels != names:
        raise ValueError(labels)
    if scene == 'room' and (root/'log.txt').read_text(errors='replace').count('partition event ') != count:
        raise ValueError(root)
    for i, (idx, size, _) in enumerate(frames, 1):
        if int(idx) != i or size != f'{shape[1]}x{shape[0]}':
            raise ValueError((root,i,size))
        def read(target):
            path = root/'run'/f'{target}-{i}.rgba16f'
            rgb = np.fromfile(path, dtype='<f2').reshape(*shape,4)[:,:,:3].astype('f')
            if not np.isfinite(rgb).all():
                raise ValueError(path)
            return rgb
        rgb = read('linear')
        with Image.open(root/f'{labels[i-1]}.png') as img:
            display = np.asarray(img.convert('RGB'), dtype='f') @ Y
        yield rgb, read('direct') @ Y, display


def cells(a):
    return a.reshape(75,8,100,8).mean(axis=(1,3), dtype='d')


def score(scene):
    rooms = ('wall','thin','door','floor')
    stages = ['lit1','lit2']+[s+p+r for s in ('on','move','off') for r in '12' for p in 'ab']
    if scene == 'room':
        names = [room+'-'+stage for room in rooms for stage in stages]
        shape = (600,800)
    elif scene == 'game':
        names = [s+r for s in ('interior-night-2','hut-day-2','leak-sun-day') for r in ('','-b')]
        shape = (1080,1920)
    else:
        raise ValueError(scene)
    streams = {v: load(scene,v,len(names),shape,names) for v in ('A','C')}
    values, colors = {}, {}
    for i, name in enumerate(names,1):
        for v, stream in streams.items():
            rgb, direct, display = next(stream)
            if scene == 'room':
                values[v,name] = [cells(rgb @ Y)]
                values[v,name] += [cells(direct),cells(display)]
                if '-lit' in name or name.startswith('door-'):
                    colors[v,name] = rgb.mean(axis=(0,1), dtype='d')
            else:
                for mask, start, (x,y,w,h) in GAME:
                    if i in (start,start+1):
                        colors[v,mask+str(i-start+1)] = rgb[y:y+h,x:x+w].mean(axis=(0,1),dtype='d')
    with open(f'{scene}-colors.csv','w',newline='') as out:
        writer = csv.writer(out,lineterminator='\n')
        writer.writerow(['view','variant','r','g','b','y'])
        for (v,name), rgb in colors.items():
            writer.writerow([name,v,*rounded(rgb),*rounded([rgb@Y])])
    if scene != 'room':
        return
    with open('sweep.csv','w',newline='') as out:
        writer = csv.writer(out,lineterminator='\n')
        writer.writerow(['room','pose','lamp','variant','visible','x','y','gi','direct','display','band'])
        for room in rooms:
            for pose in 'ab':
                for state in ('on','move'):
                    def delta(v):
                        def pair(s):
                            return np.array([values[v,room+'-'+s+pose+r] for r in '12'])
                        a,b = pair(state),pair('off')
                        return (a-b).mean(axis=0),np.maximum(abs(a[0,0]-a[1,0]),abs(b[0,0]-b[1,0]))
                    if room == 'door':
                        continue
                    for v in ('A','C'):
                        response,spread = delta(v)
                        gi,direct,display = response
                        band = np.maximum(.0004,3*spread)
                        visible = (gi>band) & (display>=2) & (abs(direct)<.0004)
                        y,x = np.unravel_index(gi.argmax(),gi.shape)
                        writer.writerow([room,pose,state,v,visible.sum(),x*8,y*8,
                                         *rounded([a[y,x] for a in (*response,band)])])


if __name__ == '__main__':
    score(sys.argv[1])
