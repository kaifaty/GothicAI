"""Measure the three simultaneous ambient outputs against fixed PT means."""
import argparse
from pathlib import Path

import numpy as np


Y = np.array([.2126, .7152, .0722])
GAME = [
    ("shelf", 1, (1680, 270, 240, 270), [.00734311, .00248615, .00037493]),
    ("wheel", 2, (1680, 270, 240, 270), [.008389, .00506952, .00142592]),
    ("detail", 2, (1766, 380, 23, 40), [.00705801, .00453336, .00115013]),
    ("upper", 3, (0, 540, 240, 270), [.01047892, .00716383, .00235952]),
    ("lower", 3, (0, 810, 240, 270), [.00569333, .00383699, .00122187]),
]
ROOM = [
    ("short", (220, 192, 160, 7), [.065543, .048227, .047518], [.015317, .012183, .012054]),
    ("wide", (220, 216, 160, 18), [.109432, .069594, .067972], [.030959, .023765, .023466]),
    ("back", (300, 110, 100, 35), [.090182, .049643, .048023], [.057392, .047295, .046875]),
    ("blue", (355, 84, 20, 6), [.082619, .047477, .046088], [.057399, .048558, .048192]),
    ("near", (388, 84, 18, 6), [.073182, .041488, .040204], [.065555, .057482, .057163]),
]


def errors(rgb, ref):
    return 100 * np.array([abs(rgb @ Y / (ref @ Y) - 1), abs(rgb - ref).sum() / ref.sum()])


def compare(folder, side):
    game = side == "game"
    w, h = (1920, 1080) if game else (640, 480)
    regions = GAME if game else [(key, 1, box, red if side == "red" else white)
                                 for key, box, red, white in ROOM]
    primary = []
    for shot in sorted({item[1] for item in regions}):
        def read(name, scale=1):
            path = folder / f"{name}-{shot}.rgba16f"
            image = np.fromfile(path, dtype="<f2").reshape(h//scale, w//scale, 4)
            if not np.isfinite(image).all():
                raise ValueError(path)
            return image

        hits = read("gather", 4)[:, :, 3].astype(float)
        base, screen, both = [read(key)[:, :, :3].astype(float)
                              for key in ("linear", "screen", "both")]
        changed = (screen != base).any(axis=2)
        misses = hits.repeat(4, axis=0).repeat(4, axis=1) == 0
        edge = np.ones_like(changed)
        edge[16:-16, 16:-16] = False
        print(side, shot, "hit%, changed%, changed edge%, changes on miss",
              *np.round([100*hits.mean(), 100*changed.mean(), 100*changed[edge].mean()], 3),
              changed[misses].sum())
        if not base.any() or changed[misses].any():
            raise ValueError("Invalid baseline or changed fallback")
        for label, index, (x, y, width, height), ref in regions:
            if shot != index:
                continue
            mask = np.zeros_like(changed)
            mask[y:y+height, x:x+width] = True
            if label == "shelf":
                mask[348:432, 1680:1750] = False
                mask[480:530, 1680:1714] = False
            a, b, c = [image[mask] for image in (base, screen, both)]
            # Keep each original pixel's chromaticity at the candidate luminance.
            matched = a * np.divide(b @ Y, a @ Y, out=np.ones(len(a)), where=a @ Y > 0)[:, None]
            values = np.array([errors(rgb.mean(axis=0), np.array(ref))
                               for rgb in (a, b, c, matched)])
            print(label, "changed%, base Y/RGB, screen, both, matched",
                  round(100*changed[mask].mean(), 2), values.round(3).ravel())
            if game and label != "detail":
                primary.append(values)
    if game:
        med = np.median(primary, axis=0)
        print("median", med.round(3), "Y gain %", (100*(1-med[:, 0]/med[0, 0])).round(3))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("side", choices=["red", "white", "game"])
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    compare(args.folder, args.side)
