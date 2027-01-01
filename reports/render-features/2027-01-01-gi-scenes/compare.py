"""Score paired game captures and save private inspection sheets."""
import csv
from pathlib import Path
import re
import sys

import numpy as np
from PIL import Image

Y = np.array([.2126, .7152, .0722], dtype='f')


def read(root):
    bench = (root/'bench.log').read_text(errors='replace')
    names = re.findall(r'^shot (\S+)$', bench, re.M)
    log = (root/'log.txt').read_text(errors='replace')
    shots = [x.split() for x in re.findall(r'pair (\d+ .+ rain [0-9.e+-]+)', log)]
    if not bench.rstrip().endswith('done') or len(names) != 48 or len(shots) != 48:
        raise ValueError((root, len(names), len(shots)))
    return names, shots


def cells(y):
    return y[:704].reshape(22, 32, 40, 32).mean(axis=(1, 3))


def sample(root, name, n):
    img = Image.open(root/(name+'.png')).convert('RGB')
    if img.size != (1280, 720):
        raise ValueError(name)
    rgb = np.fromfile(root/'run'/f'indirect-{n}.rgba16f', dtype='<f2').reshape(720, 1280, 4)
    if not np.isfinite(rgb).all():
        raise ValueError((name, 'nonfinite'))
    return img, cells(np.asarray(img, dtype='f') @ Y), cells(rgb[:, :, :3].astype('f') @ Y)


def compare(gi, pt, out):
    out.mkdir(exist_ok=True)
    names, a = read(gi)
    other, b = read(pt)
    if names != other:
        raise ValueError('shot names')
    with (out/'views.csv').open('w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow('view aligned x y z dx dy dz time rain gi_y pt_y mean_abs stable large px py delta noise gi_linear pt_linear linear_noise'.split())
        for i in range(0, len(names), 2):
            for j in (i, i+1):
                if int(a[j][0]) != j+1 or int(a[j][3]) or int(b[j][3]) != j+1:
                    raise ValueError((names[j], a[j], b[j]))
            aligned = all(a[j][:3]+a[j][4:] == b[j][:3]+b[j][4:] for j in (i, i+1))
            if not aligned:
                print(names[i], a[i:i+2], b[i:i+2])
            raw = [sample(f, names[j], j+1) for f in (gi, pt) for j in (i, i+1)]
            images, values, linear = zip(*raw)
            g, p = np.array(values).reshape(2, 2, 22, 40)
            lg, lp = np.array(linear).reshape(2, 2, 22, 40).mean(axis=1)
            linear_noise = abs(linear[0]-linear[1])+abs(linear[2]-linear[3])
            d = g.mean(axis=0)-p.mean(axis=0)
            noise = abs(g[0]-g[1])+abs(p[0]-p[1])
            stable = abs(d) > np.maximum(3, 3*noise)
            y, x = np.unravel_index((abs(d)*stable).argmax() if stable.any() else abs(d).argmax(), d.shape)
            writer.writerow([names[i], int(aligned), *a[i][4:10], a[i][2], a[i][-1],
                             *[round(float(k), 3) for k in (g.mean(), p.mean(), abs(d).mean())],
                             stable.sum(), (stable & (abs(d)>=10)).sum(), x*32, y*32,
                             *[round(float(k[y, x]), 6) for k in (d, noise, lg, lp, linear_noise)]])
            if i%8 == 0:
                sheet = Image.new('RGB', (960, 1080))
                crops = Image.new('RGB', (896, 640))
            for k, img in enumerate(images):
                if k%2 == 0:
                    sheet.paste(img.resize((480, 270)), (480*(k//2), 270*((i//2)%4)))
                left = min(1056, max(0, x*32-96))
                top = min(560, max(0, y*32-64))
                crops.paste(img.crop((left, top, left+224, top+160)), (224*k, 160*((i//2)%4)))
            if i%8 == 6:
                sheet.save(out/f'sheet{i//8}.jpg', quality=94)
                crops.save(out/f'crop{i//8}.png')


if __name__ == '__main__':
    compare(*map(Path, sys.argv[1:]))
