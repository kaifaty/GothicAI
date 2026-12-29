"""Measure the lit and unlit sides of partitions and the fixed game masks."""
import csv
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image

Y = np.array([.2126, .7152, .0722], dtype='f')
GAME = [('shelf', 1, (1680,270,240,270)), ('wheel', 3, (1680,270,240,270)),
        ('detail', 3, (1766,380,23,40)), ('upper', 5, (0,540,240,270)), ('lower', 5, (0,810,240,270))]


def read(path, shape):
    rgb = np.fromfile(path, dtype='<f2').reshape(*shape,4)[:,:,:3].astype('f')
    if not np.isfinite(rgb).all():
        raise ValueError(path)
    return rgb @ Y


def shots(folder, count):
    bench = (folder/'bench.log').read_text(errors='replace')
    if not bench.rstrip().endswith('done') or 'arena failed' in bench:
        raise ValueError(folder)
    names = re.findall(r'^shot (\S+)$', bench, re.M)
    log = (folder/'log.txt').read_text(errors='replace')
    frames = re.findall(r'linear: linear-(\d+).rgba16f (\d+x\d+) PT frames (\d+)',log)
    if len(names)!=count or len(frames)!=count:
        raise ValueError(folder)
    if count==32 and len(re.findall(r'partition event ',log))!=32:
        raise ValueError(folder)
    return names, frames


def pair(prefix, scene):
    gi, pt = [Path(f'{prefix}-{scene}-{mode}') for mode in ('gi','pt')]
    count, shape = (32,(600,800)) if scene=='room' else (6,(1080,1920))
    names, gi_frames = shots(gi,count)
    other, frames = shots(pt,count)
    if scene=='game':
        expected = [s+r for s in ('interior-night-2','hut-day-2','leak-sun-day') for r in ('','-b')]
    else:
        expected = [s+'-'+r for s in ('wall','thin','door','floor')
                    for r in ('lit','on1','on2','side','move1','move2','off1','off2')]
    if other!=names or names!=expected:
        raise ValueError('Mismatched frames')
    for i, (name,(idx,size,n)) in enumerate(zip(names,frames),1):
        if gi_frames[i-1][:2]!=(idx,size) or int(idx)!=i or size!=f'{shape[1]}x{shape[0]}' or int(n)<90:
            raise ValueError((name,idx,size,n))
        with Image.open(gi/f'{name}.png') as image:
            display = np.asarray(image.convert('RGB')) @ Y
        a = read(gi/'run'/f'linear-{i}.rgba16f',shape)
        d = read(gi/'run'/f'direct-{i}.rgba16f',shape)
        b = read(pt/'run'/f'linear-{i}.rgba16f',shape)
        yield i, name, n, np.stack((a,b,d,display))


def cells(img):
    return img.reshape(4,75,8,100,8).mean(axis=(2,4),dtype='d')


def rounded(values):
    return [round(float(v),8) for v in values]


def measure(prefix, scene):
    with open(f'{prefix}-{scene}.csv','w',newline='') as out:
        w = csv.writer(out,lineterminator='\n')
        w.writerow(['shot','pt_frames','region','gi','pt','lamp','display'])
        groups = {}
        for i,name,n,img in pair(prefix,scene):
            if scene=='game':
                for label,start,box in GAME:
                    if i in (start,start+1):
                        x,y,width,height = box
                        v,u = np.mgrid[y:y+height,x:x+width].reshape(2,-1)
                        if label=='shelf':
                            keep = ~(((v>=348)&(v<432)&(u<1750))|((v>=480)&(v<530)&(u<1714)))
                            v,u = v[keep],u[keep]
                        w.writerow([name,n,label,*rounded(img[:,v,u].mean(axis=1,dtype='d'))])
                continue
            room,step = name.split('-')
            c = cells(img)
            groups.setdefault(room,{})[step]=c
            for label,region in [('all',c),('center',c[:,30:45,40:60])]:
                w.writerow([name,n,label,*rounded(region.mean(axis=(1,2)))])
    if scene=='game':
        return
    with open(f'{prefix}-diff.csv','w',newline='') as out:
        w = csv.writer(out,lineterminator='\n')
        w.writerow(['room','setting','above_noise','visible','max_x','max_y','gi_delta','pt_delta',
                    'lamp_delta','display_delta','excess','noise','display_peak','max_lamp','max_pt'])
        for room,a in groups.items():
            for step in ('on','move'):
                light = (a[step+'1']+a[step+'2'])/2
                off = (a['off1']+a['off2'])/2
                delta = light-off
                noise = np.maximum(abs(a[step+'1']-a[step+'2']),abs(a['off1']-a['off2']))
                excess = delta[0]-delta[1]
                band = np.maximum(.0004,3*(noise[0]+noise[1]))
                suspect = excess>band
                visible = suspect & (delta[3]>=2) & (abs(delta[2])<.0004)
                y,x = np.unravel_index(excess.argmax(),excess.shape)
                w.writerow([room,step,suspect.sum(),visible.sum(),x*8,y*8,*rounded(delta[:,y,x]),
                            *rounded([excess[y,x],band[y,x],delta[3].max(),abs(delta[2]).max(),abs(delta[1]).max()])])


if __name__=='__main__':
    measure(*sys.argv[1:])
