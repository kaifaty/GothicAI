"""Compare the white-side PT captures to the paired moved9 shots."""
import csv
from pathlib import Path
import re
import sys

import numpy as np

from scan import ROOM, Y


def read(folder, index, label):
    bench = (folder/'bench.log').read_text(errors='replace')
    names = re.findall(r'^shot (\S+)$', bench, re.M)
    log = (folder/'log.txt').read_text(errors='replace')
    frames = re.findall(r'linear: linear-(\d+).rgba16f (\d+x\d+) PT frames (\d+)', log)
    if not bench.rstrip().endswith('done') or len(names) != len(frames) or names[index-1] != label:
        raise ValueError(folder)
    idx, size, samples = frames[index-1]
    if int(idx) != index or size != '800x600' or (label != 'moved9' and int(samples) < 400):
        raise ValueError((folder, idx, size, samples))
    rgb = np.fromfile(folder/'run'/f'linear-{index}.rgba16f', dtype='<f2').reshape(600,800,4)[:,:,:3]
    if not np.isfinite(rgb).all():
        raise ValueError(folder)
    return rgb.astype('f')


def means(image):
    result = {}
    for region, rect in ROOM.items():
        x,y,w,h = [round(v*1.25) for v in rect]
        result[region] = image[y:y+h,x:x+w].mean(axis=(0,1), dtype='d')
    return result


def error(rgb, ref, region):
    a,b = rgb[region],ref[region]
    ratio = (a @ Y)/(rgb['back'] @ Y)
    target = (b @ Y)/(ref['back'] @ Y)
    return 100*np.array([abs((a @ Y)/(b @ Y)-1), abs(a-b).sum()/b.sum(), abs(ratio/target-1)])


def compare(output):
    gi = [means(read(Path(f'resp{v}-room-gi'),11,'moved9')) for v in 'AC']
    pt = [means(read(Path('gap-room-pt'),i,f'white{i}')) for i in (1,2)]
    ref = {r: (pt[0][r]+pt[1][r])/2 for r in ROOM}
    writer = csv.writer(output,lineterminator='\n')
    writer.writerow(['region','variant','r','g','b','y','ratio_to_back','y_error_pct','rgb_error_pct',
                     'contrast_error_pct','y_band_pp','rgb_band_pp','contrast_band_pp'])
    for r in ROOM:
        spread = [abs(error(a,pt[0],r)-error(a,pt[1],r)) for a in gi]
        band = np.maximum(2,np.maximum(*spread))
        for name, rgb in zip(('A','C','PT1','PT2','PT'),[*gi,*pt,ref]):
            y = rgb[r] @ Y
            values = [*rgb[r],y,y/(rgb['back'] @ Y),*error(rgb,ref,r),*band]
            writer.writerow([r,name,*(f'{value:.8f}' for value in values)])


if __name__ == '__main__':
    compare(sys.stdout)
