"""Pack fixed receivers from GI shots, then summarize their paired PT replay."""
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "2026-12-28-probe-origin"))
from measure import GAME, Y, read, normalize


def pixels(label, box):
    x, y, w, h = box
    v, u = np.mgrid[y:y+h, x:x+w].reshape(2, -1)
    if label == "shelf":
        keep = ~(((v >= 348) & (v < 432) & (u < 1750)) | ((v >= 480) & (v < 530) & (u < 1714)))
        v, u = v[keep], u[keep]
    return v, u


def receivers(label, shot, box, count, batch):
    root = Path("gi/run")
    v, u = pixels(label, box)
    taps = read(root / f"taps{shot}.bin", (1080, 480, 4, 4))[v, u % 480].astype(float)
    audit = read(root / f"audit{shot}.bin", (540, 248, 26, 4))
    if not np.isfinite(taps).all() or np.any(taps[:, 1, 3] <= 1e-6):
        raise ValueError("Invalid taps or fallback")
    bx, by = taps[:, 3, 2:].astype(int).T
    px = np.clip(bx[:, None] + [0, 1, 0, 1], 0, 959)
    py = np.clip(by[:, None] + [0, 0, 1, 1], 0, 539)
    coeff = np.zeros((540, 248, 4))
    weights = normalize(taps[:, 2])
    gain = taps[:, 0, :3]*taps[:, 0, 3:4]
    np.add.at(coeff, (py, np.where(px < 124, px, px-712)),
              weights[:, :, None]*np.column_stack((gain, np.ones(len(v))))[:, None, :])
    r, c = np.nonzero(coeff[:, :, 3])
    a = audit[r, c].astype(float)
    if not np.isfinite(a).all() or np.any(a[:, 2, 3] != 1) or np.any(a[:, 4, 3]):
        raise ValueError("Invalid grid")
    mass = coeff[r, c, 3]
    scale = coeff[r, c, :3]/mass[:, None]
    stored = (coeff[r, c, :3]*a[:, 2, :3]).sum(axis=0)/len(v)
    if not np.allclose(stored, (gain*taps[:, 1, :3]).mean(axis=0), rtol=.002, atol=.00002):
        raise ValueError("Tap reconstruction failed")
    ref = (coeff[r, c, :3]*a[:, 3, :3]).sum(axis=0)/len(v)
    rng = np.random.default_rng(2849+shot+batch*100)
    ids = np.searchsorted(mass.cumsum(), (np.arange(count)+rng.random(count))*mass.sum()/count)
    a, scale = a[ids], scale[ids]
    slots = a[:, 9:24:2]
    ideal, actual = normalize(slots[:, :, 0]), normalize(slots[:, :, 1])
    if np.any((ideal>0) & (slots[:, :, 2]==0)) or np.any(actual.sum(axis=1)==0):
        raise ValueError("Missing or fallback probe")
    rows = np.zeros((count, 10, 2, 4), dtype="<f4")
    rows[:, 0, 0, :3] = a[:, 0, :3]
    rows[:, 1, 0, :3] = a[:, 0, :3]+.1*a[:, 1, :3]
    rows[:, 2:, 0, :3] = a[:, 8:24:2, :3]
    rows[:, :2, 0, 3] = 1
    rows[:, 2:, 0, 3] = ideal > 0
    rows[:, :, 1, :3] = a[:, None, 1, :3]
    return rows, scale, ideal, actual, ref, (scale*a[:, 3, :3]).mean(axis=0)


def pack(shot, batch):
    regions = [(name, box) for name, i, box, _ in GAME if i == shot and name != "detail"]
    group = {}
    for name, box in regions:
        group[name] = receivers(name, shot, box, 512//len(regions), batch)
    return np.concatenate([g[0] for g in group.values()]), group


def prepare(batch=0):
    for shot in (1, 2, 3):
        rows, group = pack(shot, batch)
        rows.tofile(f"receivers{shot}.bin")
        for label, (_, _, _, _, ref, sample) in group.items():
            print(label, "GI cosine full and sampled Y", ref @ Y, sample @ Y)


def summarize(root, shot, group, out):
    raw = read(root / f"results{shot}.bin", (512, 10, 6, 32, 6, 4))
    accum = read(root / f"accum{shot}.bin", (1080, 480, 4))
    linear = read(root / f"linear-{shot}.rgba16f", (1080, 1920, 4), "<f2")
    start = 0
    for label, (rows, scale, ideal, actual, ref, sample) in group.items():
        def emit(key, rgb, turn=-1):
            if not np.isfinite(rgb).all():
                raise ValueError(key)
            out.writerow([root.parent.name, label, turn, key, *[f"{v:.10f}" for v in (*rgb, rgb @ Y)]])

        v, u = pixels(label, next(b for name, _, b, _ in GAME if name == label))
        acc = accum[v, u % 480].astype(float)
        if np.ptp(acc[:, 3]) or acc[0, 3] < 1:
            raise ValueError(("Accumulation count", label, acc[:, 3].min(), acc[:, 3].max()))
        print(root, label, "frames", acc[0, 3])
        fp32 = (acc[:, :3]/acc[:, 3:4]).mean(axis=0)
        fp16 = linear[v, u, :3].astype(float).mean(axis=0)
        emit("fp32", fp32)
        emit("fp16", fp16)
        emit("precision", fp16-fp32)
        emit("gi_full", ref)
        emit("gi_sample", sample)
        part = raw[start:start+len(rows)]
        start += len(rows)
        active = rows[:, :, 0, 3] > 0
        if not (part[active][..., 3] == 1).all():
            raise ValueError(("Missing lane or inconsistent light trees", label, np.unique(part[active][..., 3])))
        part[~active] = 0
        total = part[..., :3].sum(axis=3, dtype=float)
        # Use the renderer's probePositionKey to pick one stable orientation per node.
        x, y, z = np.rint(rows[:, 2:, 0, :3]/25).astype(np.uint32).transpose(2, 0, 1)
        key = x*374761393 + y*668265263 + z*2147483647
        key = (key ^ (key >> 15))*0x85EBCA6B
        key = (key ^ (key >> 13))*0xC2B2AE35
        key ^= key >> 16
        i, j = np.indices(key.shape)
        fixed = total[i, j+2, key % 6]
        emit("per_node", np.einsum("ij,ijc,ic->c", actual, fixed[:, :, 0]+fixed[:, :, 1], scale)/len(rows))
        for turn in range(6):
            def mix(w):
                return np.einsum("ij,ijkc,ic->kc", w, total[:, 2:, turn], scale)/len(rows)

            def pixel(i):
                return (total[:, i, turn]*scale[:, None, :]).mean(axis=0)

            def full(rgb):
                return rgb[0]+rgb[1]

            grid = mix(actual)
            surface, offset, equal = pixel(0), pixel(1), mix(ideal)
            for key, value in (("surface", surface), ("offset", offset), ("ideal", equal), ("grid", grid)):
                emit(key, full(value), turn)
            emit("shift", full(equal)-full(surface), turn)
            emit("bad", full(grid)-full(equal), turn)
            for prefix, vals in (("grid", grid), ("surface", surface)):
                other, soft, hard, visible, cut, chosen = vals
                for name, rgb in (("other", other), ("soft", soft), ("hard", hard),
                                  ("visibility", visible-hard), ("cosine", soft-visible),
                                  ("removed", cut), ("choice", chosen-(soft-cut))):
                    emit(prefix+"_"+name, rgb, turn)


def report():
    with open("measurements.csv", "w", newline="") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow(["run","region","turn","term","r","g","b","y"])
        for shot in (1, 2, 3):
            for run, batch in (("pt", 0), ("ptlong", 0), ("b1", 1), ("b2", 2), ("b3", 3), ("b4", 4)):
                rows, group = pack(shot, batch)
                root = Path(run)/"run"
                if rows.tobytes() != (root / f"receivers{shot}.bin").read_bytes():
                    raise ValueError("Receiver mismatch")
                summarize(root, shot, group, out)


def pilot():
    # Compare both applied GI captures with the same FP32 stream.
    errors = {}
    with open("pilot.csv", "w", newline="") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow(["ref","region","mode","r","g","b","y","y_error_pct","rgb_error_pct"])
        for run in ("pt","ptlong"):
            errors[run] = []
            for name, shot, box, _ in GAME:
                if name == "detail":
                    continue
                v, u = pixels(name, box)
                sums = read(Path(run)/"run"/f"accum{shot}.bin", (1080, 480, 4))[v, u % 480].astype(float)
                ref = (sums[:, :3]/sums[:, 3:4]).mean(axis=0)
                pair = []
                for mode in ("ref","gi","turned"):
                    rgb = ref
                    if mode != "ref":
                        image = read(Path(mode)/"run"/f"linear-{shot}.rgba16f", (1080, 1920, 4), "<f2")
                        rgb = image[v, u, :3].astype(float).mean(axis=0)
                        if not np.isfinite(rgb).all() or not rgb.any():
                            raise ValueError(mode)
                    y = rgb @ Y
                    err = 100*abs(y/(ref @ Y)-1)
                    diff = 100*abs(rgb-ref).sum()/ref.sum()
                    out.writerow([run,name,mode,*[f"{a:.9f}" for a in (*rgb,y,err,diff)]])
                    if mode != "ref":
                        pair.append(err)
                errors[run].append(pair)
            old, new = np.median(errors[run], axis=0)
            print(run, old, new, "relative gain", 100*(1-new/old))


if __name__ == "__main__":
    {"prepare": prepare, "report": report, "pilot": pilot}[sys.argv[1]](*map(int, sys.argv[2:]))
