"""Compare paired full GI runs to a fresh indirect PT reference."""
import csv
from pathlib import Path
import sys

import numpy as np

from study import GAME, Y, pixels, read
from compare import ROOM


def measure(scene):
    game = scene == "game"
    regions = GAME if game else [(name, 1, box, None) for name, box, *_ in ROOM]
    shape = (1080, 1920, 4) if game else (480, 640, 4)
    for repeat in (("1", "2") if game else (scene,)):
        scores = []
        for name, shot, box, _ in regions:
            v, u = pixels(name, box)
            pair = []
            for mode in ("ref", "stock", "cand"):
                folder = Path(mode + repeat)
                if game:
                    folder /= "run"
                image = read(folder / f"linear-{shot}.rgba16f", shape, "<f2")
                rgb = image[v, u, :3].astype(float).mean(axis=0)
                if not np.isfinite(rgb).all() or not rgb.any():
                    raise ValueError(folder)
                if mode == "ref":
                    ref = rgb
                dy = 100 * abs((rgb-ref) @ Y) / (ref @ Y)
                dc = 100 * np.abs(rgb-ref).sum() / ref.sum()
                if mode != "ref":
                    pair.append(dy)
                yield [repeat, name, mode, *[f"{x:.8f}" for x in (*rgb, rgb @ Y, dy, dc)]]
            if name != "detail":
                scores.append(pair)
        a, b = np.median(scores, axis=0)
        print(repeat, a, b, 100*(1-b/a))


if __name__ == "__main__":
    for scene in sys.argv[1:]:
        with open(f"full-{scene}.csv", "w", newline="") as f:
            writer = csv.writer(f, lineterminator="\n")
            writer.writerow(["run","region","mode","r","g","b","y","y_error_pct","rgb_error_pct"])
            writer.writerows(measure(scene))
