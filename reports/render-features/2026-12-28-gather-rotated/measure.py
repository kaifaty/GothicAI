"""Paired screen gather measurements for the rotated probe baseline."""
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "2026-12-27-screen-gather"))
from compare import GAME, ROOM, Y, errors


def measure(scene, values, coverage):
    game = scene in ("one", "two")
    h, w = (1080, 1920) if game else (480, 640)
    regions = GAME if game else [(key, 1, box, None) for key, box, *_ in ROOM] + [
        ("corner", 1, (190, 335, 20, 16), None), ("lip", 1, (220, 180, 160, 12), None)]
    for shot in (1, 2, 3) if game else (1,):
        def read(mode, name="linear", stride=1):
            folder = Path(scene, mode, "run") if game else Path(mode + scene)
            path = folder / f"{name}-{shot}.rgba16f"
            image = np.fromfile(path, dtype="<f2").reshape(h//stride, w//stride, 4)
            if not np.isfinite(image).all():
                raise ValueError(path)
            return image.astype(float)

        masks = {}
        for label, index, (x, y, width, height), _ in regions:
            if index != shot:
                continue
            mask = np.zeros((h, w), bool)
            mask[y:y+height, x:x+width] = True
            if label == "shelf":
                mask[348:432, 1680:1750] = False
                mask[480:530, 1680:1714] = False
            masks[label] = mask
        pt, stock = [read(mode)[:, :, :3] for mode in ("pt", "stock")]
        for variant in ("bounce", "direct"):
            hits = read(variant, "gather", 4)[:, :, 3]
            if not np.isin(hits, np.arange(9)/8).all() or not hits.any():
                raise ValueError("Invalid ray count")
            a, b, c = [read(variant, name)[:, :, :3] for name in ("linear", "screen", "both")]
            misses = hits.repeat(4, axis=0).repeat(4, axis=1) == 0
            if not a.any() or any(np.any(a[misses] != v[misses]) for v in (b, c)):
                raise ValueError("Invalid fallback")
            change = np.abs((b-a) @ Y)
            edge = np.ones_like(misses)
            edge[16:-16, 16:-16] = False
            sides = (change[:16], change[-16:], change[:, :16], change[:, -16:])
            # The last phase crosses 4x4 cell boundaries.
            def steps(image):
                y = image @ Y
                dx, dy = abs(np.diff(y, axis=1)), abs(np.diff(y, axis=0))
                return [np.r_[dx[:, i::4].ravel(), dy[i::4, :].ravel()].mean() for i in range(4)]

            coverage.writerow([scene, variant, shot, hits.size, np.sum(hits == 0),
                               np.sum((hits > 0) & (hits < 1)), hits.mean(), (change > 0).mean(),
                               (change[edge] > 0).mean(), *[np.quantile(side, .99) for side in sides], *steps(a), *steps(b)])
            for label, mask in masks.items():
                ref = pt[mask].mean(axis=0)
                original, candidate = a[mask], b[mask]
                luminance = original @ Y
                d = original * np.divide(candidate @ Y, luminance, out=np.ones_like(luminance),
                                         where=luminance > 0)[:, None]
                uniform = original * ((candidate @ Y).mean() / luminance.mean())
                for mode, value in zip("PSABCDE", (pt[mask], stock[mask], original, candidate, c[mask], d, uniform)):
                    rgb = value.mean(axis=0)
                    if ref.min() <= 0 or not rgb.any():
                        raise ValueError(label)
                    delta = (value - pt[mask]) @ Y
                    stats = (*rgb, rgb @ Y, *errors(rgb, ref), delta.std(),
                             np.quantile(abs((value-original) @ Y), .99))
                    values.writerow([scene, variant, label, mode, *[f"{v:.9f}" for v in stats]])


if __name__ == "__main__":
    group, = sys.argv[1:]
    scenes = {"game": ("one", "two"), "room": ("red", "white")}[group]
    with open(group+".csv", "w", newline="") as f, open(group+"-coverage.csv", "w", newline="") as g:
        values, coverage = [csv.writer(file, lineterminator="\n") for file in (f, g)]
        values.writerow(["scene","variant","region","mode","r","g","b","y","y_error_pct","rgb_error_pct",
                         "centered_y_rmse","p99_abs_y_change_from_a"])
        coverage.writerow(["scene","variant","shot","cells","zero","partial","hit_fraction","changed",
                           "border_changed","top_p99","bottom_p99","left_p99","right_p99",
                           *[f"{mode}_step_{i}" for mode in "AB" for i in range(4)]])
        for scene in scenes:
            measure(scene, values, coverage)
