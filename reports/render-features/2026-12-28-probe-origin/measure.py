"""Reconstruct the half-resolution pass under identical full-resolution tap weights."""
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / '2026-12-27-screen-gather'))
from compare import GAME, Y


def normalize(a):
    s = a.sum(axis=-1, keepdims=True)
    return np.divide(a, s, out=np.zeros_like(a), where=s > 0)


def read(path, shape, dtype='<f4'):
    return np.fromfile(path, dtype=dtype).reshape(shape)


def region(root, label, shot, box):
    x, y, w, h = box
    v, u = np.mgrid[y:y+h, x:x+w].reshape(2, -1)
    if label == "shelf":
        keep = ~(((v >= 348) & (v < 432) & (u < 1750)) | ((v >= 480) & (v < 530) & (u < 1714)))
        v, u = v[keep], u[keep]
    linear = read(root / f"linear-{shot}.rgba16f", (1080, 1920, 4), "<f2")[v, u, :3].astype(float)
    taps = read(root / f"taps{shot}.bin", (1080, 480, 4, 4))[v, u % 480].astype(float)
    audit = read(root / f"audit{shot}.bin", (540, 248, 26, 4))
    if not np.isfinite(taps).all() or not linear.any():
        raise ValueError(label)
    material, ao = taps[:, 0, :3], taps[:, 0, 3:4]
    ambient = taps[:, 1, :3]
    low = taps[:, 1, 3] <= 1e-6
    weights = normalize(taps[:, 2])
    weights[low] = [1, 0, 0, 0]
    tx, ty, bx, by = taps[:, 3].astype(int).T
    if np.any(low & (tx < 0)):
        raise ValueError("No half-resolution receiver")
    px = np.clip(bx[:, None] + [0, 1, 0, 1], 0, 959)
    py = np.clip(by[:, None] + [0, 0, 1, 1], 0, 539)
    px[low, 0], py[low, 0] = tx[low], ty[low]
    counts = np.zeros(audit.shape[:2])
    np.add.at(counts, (py, np.where(px < 124, px, px-712)), weights)
    r, c = np.nonzero(counts)
    a = audit[r, c].astype(float)
    if not np.isfinite(a).all() or not (a[:, 2, 3] == 1).all() or a[:, 4, 3].any():
        raise ValueError("Invalid probe data")
    tap = counts[r, c] / len(v)
    nodes = a[:, 8:24:2, :3]
    slots = a[:, 9:24:2]
    ideal, actual = normalize(slots[:, :, 0]), normalize(slots[:, :, 1])
    bad, valid = slots[:, :, 3], slots[:, :, 2]
    dist = np.linalg.norm(nodes-a[:, None, 0, :3], axis=2)
    if not np.allclose(slots[:, :, 1].sum(axis=1), a[:, 3, 3], atol=1e-10):
        raise ValueError("Weight mismatch")

    def avg(value):
        return np.sum(tap * value)

    def mix(k):
        source = audit[py, np.where(px < 124, px, px-712), k, :3].astype(float)
        return (source * weights[:, :, None]).sum(axis=1)

    stored = mix(2)
    if not np.allclose(stored, ambient, rtol=.002, atol=.00002):
        raise ValueError(("Half reconstruction", np.max(abs(stored-ambient))))
    data = {"applied": linear, "diffuse": material*ambient*ao, "no_ao": material*ambient}
    ref = Path("pt" if root.parent.name == "one" else "ptlong") / "run"
    data["pt"] = read(ref / f"linear-{shot}.rgba16f", (1080, 1920, 4), "<f2")[v, u, :3].astype(float)
    if shot == 3:
        late = Path("ptlate" if root.parent.name == "one" else "ptlatelong") / "run"
        data["late"] = read(late / "linear-3.rgba16f", (1080, 1920, 4), "<f2")[v, u, :3].astype(float)
        if not np.isfinite(data["late"]).all() or not data["late"].any():
            raise ValueError("Invalid late reference")
    data["gap"] = data["applied"] - data["pt"]
    if not np.isfinite(data["pt"]).all() or not data["pt"].any():
        raise ValueError("Invalid reference")
    for name, k in (("stored", 2), ("cosine", 3), ("l2", 4), ("rear", 5), ("sky", 6),
                    ("raw", 7), ("point", 24), ("sun_origin", 25)):
        data[name] = material * mix(k) * ao
    data["before_sh"] = data["cosine"] - data["pt"]
    for name, pre, post in (("sh", "cosine", "l2"), ("history", "l2", "stored"),
                            ("material", "diffuse", "applied"), ("ao", "no_ao", "diffuse"),
                            ("renorm", "raw", "cosine"), ("spot", "point", "cosine"),
                            ("sun_bias", "sun_origin", "point")):
        data[name] = data[post] - data[pre]
    stats = dict(lod_min=a[:, 0, 3].min(), lod_max=a[:, 0, 3].max(),
                 lod=avg(a[:, 0, 3]), distance_cm=avg((actual*dist).sum(axis=1)),
                 missing=avg((ideal*(1-valid)).sum(axis=1)), bad=avg((actual*bad).sum(axis=1)),
                 fallback=avg(a[:, 3, 3] == 0), best=low.mean(),
                 total_variation=avg(.5*abs(actual-ideal).sum(axis=1)),
                 max_weight=avg(actual.max(axis=1)))
    i = np.argmax(tap)
    examples = [[int(c[i]) if c[i] < 124 else int(c[i])+712, int(r[i]), *a[i, 0],
                 *a[i, 8+j*2], valid[i,j], bad[i,j], ideal[i,j], actual[i,j]] for j in range(8)]
    return {key: value.mean(axis=0) for key, value in data.items()}, stats, examples


def main(runs):
    with open("light.csv", "w", newline="") as light, open("grid.csv", "w", newline="") as grid, open("nodes.csv", "w", newline="") as nodes:
        lw, gw, nw = [csv.writer(f, lineterminator="\n") for f in (light, grid, nodes)]
        lw.writerow(["run","region","term","r","g","b","y"])
        nw.writerow(["run","region","u","v","px","py","pz","lod","x","y","z","id","valid","bad","ideal","actual"])
        first = True
        for run in runs:
            for label, shot, box, _ in GAME:
                if label == "detail":
                    continue
                data, stats, examples = region(Path(run)/"run", label, shot, box)
                if first:
                    gw.writerow(["run","region",*stats])
                    first = False
                gw.writerow([run,label,*[f"{v:.9f}" for v in stats.values()]])
                for row in examples:
                    nw.writerow([run,label,*[f"{v:.9g}" for v in row]])
                for term, rgb in data.items():
                    lw.writerow([run,label,term,*[f"{v:.9f}" for v in (*rgb,rgb @ Y)]])
                print(run, label, {k:round(float(v @ Y),7) for k,v in data.items()})


if __name__ == "__main__":
    main(sys.argv[1:])
