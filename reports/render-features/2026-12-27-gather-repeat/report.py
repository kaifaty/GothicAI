"""Measure the repeated gather variants with fresh reference captures."""
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / '2026-12-27-screen-gather'))
from compare import GAME, ROOM, Y, errors


def measure(scene, variants):
    game = scene == "game"
    h, w = (1080, 1920) if game else (480, 640)
    regions = GAME if game else [(name, 1, box, None) for name, box, *_ in ROOM]
    directory = Path(scene + ".csv")
    with directory.open("w", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(["variant", "region", "mode", "r", "g", "b", "y", "y_error_pct", "rgb_error_pct"])
        for shot in (1, 2, 3) if game else (1,):
            def load(folder, name="linear", stride=1):
                path = Path(folder) / ("run" if game else ".") / f"{name}-{shot}.rgba16f"
                image = np.fromfile(path, dtype="<f2").reshape(h//stride, w//stride, 4)
                if not np.isfinite(image).all():
                    raise ValueError(path)
                return image.astype(float)

            pt = load("pt1" if game else "pt" + scene)[:, :, :3]
            masks = {}
            for name, index, (x, y, width, height), _ in regions:
                if index != shot:
                    continue
                mask = np.zeros((h, w), bool)
                mask[y:y+height, x:x+width] = True
                if name == "shelf":
                    mask[348:432, 1680:1750] = False
                    mask[480:530, 1680:1714] = False
                masks[name] = mask
            if not game:
                for name, x, y, width, height in (("corner",190,335,20,16), ("lip",220,180,160,12), ("left",0,0,16,h)):
                    mask = np.zeros((h, w), bool)
                    mask[y:y+height, x:x+width] = True
                    masks[name] = mask
            if game:
                moved = load("shift")[:, :, :3]
                for label, mask in masks.items():
                    print("shift", label, *moved[mask].mean(axis=0))
            for variant in variants:
                folder = variant if game else variant + scene
                hits = load(folder, "gather", 4)[:, :, 3]
                a, b, c = [load(folder, name)[:, :, :3] for name in ("linear", "screen", "both")]
                misses = hits.repeat(4, axis=0).repeat(4, axis=1) == 0
                changed = np.any(a != b, axis=2)
                if changed[misses].any() or not a.any():
                    raise ValueError(folder)
                edge = np.ones_like(changed)
                edge[16:-16,16:-16] = False
                print(folder, shot, "hits, changed, changed edge", hits.mean(), changed.mean(), changed[edge].mean())
                for label, mask in masks.items():
                    ref = pt[mask].mean(axis=0)
                    original, candidate = a[mask], b[mask]
                    luma = original @ Y
                    matched = original * np.divide(candidate @ Y, luma, out=np.ones_like(luma), where=luma>0)[:,None]
                    for mode, value in zip("PABCD", (pt[mask], original, candidate, c[mask], matched)):
                        rgb = value.mean(axis=0)
                        writer.writerow([variant, label, mode, *[f"{v:.9f}" for v in (*rgb, rgb @ Y, *errors(rgb, ref))]])
                    print(folder, label, "p99", np.quantile(abs(candidate - original), .99))
    if game:
        with directory.open() as f:
            rows = list(csv.DictReader(f))
        for variant in variants:
            for stat in ("y_error_pct", "rgb_error_pct"):
                med = np.array([np.median([float(r[stat]) for r in rows if r["variant"] == variant and
                                          r["region"] != "detail" and r["mode"] == mode]) for mode in "ABCD"])
                print(variant, stat, "median", med, "gain", 100*(1-med/med[0]))


if __name__ == "__main__":
    for side in sys.argv[1:]:
        measure(side, ("bounce", "direct"))
