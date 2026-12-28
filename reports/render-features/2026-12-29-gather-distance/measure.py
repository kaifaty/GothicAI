"""Compare the pilot and counterfactuals on the same captured receivers."""
import csv
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "2026-12-27-screen-gather"))
from compare import GAME, ROOM, Y, errors


def load(path, shape, dtype="<f4"):
    return np.fromfile(path, dtype=dtype).reshape(shape)


def divide(a, b, fallback=0.):
    return np.divide(a, b, out=np.full_like(a, fallback, dtype=float), where=b > 0)


def measure(scene, phase, label, shot, box, values, energy):
    game = scene == "game"
    h, w = (1080, 1920) if game else (480, 640)
    n = 240*812 if game else h*w
    pilot = Path(phase)/"run" if game else Path(phase+scene)
    pt = Path("pt2" if phase == "repeat" else "pt1")/"run" if game else Path("pt"+scene)
    x, y, width, height = box
    v, u = np.mgrid[y:y+height, x:x+width]
    mask = np.ones_like(v, bool)
    if label == "shelf":
        mask &= ~(((v >= 348) & (v < 432) & (u < 1750)) | ((v >= 480) & (v < 530) & (u < 1714)))

    def idx(u, v):
        if game:
            return np.where(u < 240, (v-540)*240+u, (v-268+540)*240+u-1680)
        return v*w+u

    def image(folder, name):
        return load(folder/f"{name}-{shot}.rgba16f", (h, w, 4), "<f2")[v, u, :3].astype(float)

    a, b, ref = image(pilot, "linear"), image(pilot, "screen"), image(pt, "linear")
    raw = load(pilot/f"audit{shot}.bin", (n, 24, 4))
    taps = load(pilot/f"taps{shot}.bin", (n, 3, 4))[idx(u, v)].astype(float)
    gain, ao = taps[..., 0, :3], taps[..., 0, 3:]
    ambient = taps[..., 1, :3]
    depth = taps[..., 1, 3] == 1
    normal = taps[..., 2, 3] > .92
    gate = depth & normal
    diffuse = gain*ambient*ao
    if not all(np.isfinite(val).all() for val in (a, b, ref, taps)) or not a.any():
        raise ValueError((scene, label))
    modes = {"A": a, "B": b}
    paths = load(pilot/f"incident{shot}.bin", (n, 2, 8, 4))
    split = load(pilot/f"split{shot}.bin", (n, 2, 8, 4))
    for model, indices, allow in (("cell", idx(u//4*4+2, v//4*4+2), gate),
                                  ("pixel", idx(u, v), np.ones_like(gate))):
        data = raw[indices].astype(float)
        path = paths[indices].astype(float)
        status = data[..., :8, 3]
        active = status > 0
        path[~active.any(-1)] = 0
        if not np.isfinite(path).all() or not np.isfinite(data).all():
            raise ValueError((scene, label, model))
        rt = data[..., 8:16, 0]
        hit = (rt >= 0) & active
        first = path[..., 0, :, 3]
        np.testing.assert_array_equal(first, path[..., 1, :, 3])
        # Classify the incoming estimate by its own first hit. Audit the
        # independent short query, including disagreements at the cutoff.
        pt_hit = active & (first <= 45)
        mismatch = (hit != pt_hit) | (hit & pt_hit & (abs(rt-first) > .01))
        if mismatch.any():
            print("query", scene, phase, label, model, mismatch.sum(),
                  rt[mismatch][:6], first[mismatch][:6], flush=True)
        hit = pt_hit
        accepted = (status == 6) & allow[..., None]

        # Each ray carries one eighth of cosine-weighted diffuse irradiance.
        def integrate(selection, signal):
            return (selection[..., None]*signal).mean(axis=-2)

        base = diffuse[..., None, :]
        screen = data[..., :8, :3]*gain[..., None, :]
        p = accepted.mean(axis=-1, keepdims=True)
        uncapped = integrate(accepted, screen)
        cap = np.minimum(uncapped, 4*gain*ambient*p) - uncapped
        replay = a + uncapped - p*diffuse + cap
        if model == "cell":
            if abs(replay-b)[mask].mean() > 0.0001:
                raise ValueError("Inaccurate replay")
            modes["replay"] = replay

        sectors = data[..., 16:, :]
        radiance = divide(sectors[..., :3], sectors[..., 3:])
        mean = divide(radiance.sum(axis=-2, keepdims=True),
                      (sectors[..., 3:] > 0).sum(axis=-2, keepdims=True))
        directional = base*divide(np.where(sectors[..., 3:] > 0, radiance, mean), mean, 1.)
        np.testing.assert_allclose(directional.mean(axis=-2), diffuse, atol=1e-8)
        def ymean(x):
            return (x[mask] @ Y).mean()

        near_bins = split[indices].astype(float)
        near_bins[~active.any(-1)] = 0
        if not np.isfinite(near_bins).all() or (near_bins < 0).any():
            raise ValueError("Invalid distance bins")
        if (near_bins > sectors[..., None, :, :]*1.00001).any():
            raise ValueError("Near exceeds total")
        batches = path[..., :3]*gain[..., None, None, :]
        t = batches.mean(axis=-3)
        delta = (batches[..., 0, :, :]-batches[..., 1, :, :])*.5
        use = hit if model == "pixel" else accepted
        source = t if model == "pixel" else screen
        incoming = integrate(use, source)
        if model == "cell":
            incoming += cap
        modes[model+"_mean"] = a + incoming - integrate(use, base)
        modes[model+"_sector"] = a + incoming - integrate(use, directional)
        if model == "pixel":
            modes["full"] = a + integrate(active, t-directional)

        for column, origin in enumerate(("node", "receiver")):
            bins = near_bins[..., column, :, :]
            fraction = divide(bins, sectors)
            near = directional*fraction[..., :3]
            far = directional-near
            q = fraction[..., 3:]
            np.testing.assert_allclose(a-diffuse+(near+far).mean(axis=-2), a, atol=1e-8)
            prefix = model+"_"+origin
            debit = integrate(use, near)
            modes[prefix+"_selected"] = a + incoming - debit
            modes[prefix+"_weighted"] = a + integrate(use, q*source) - debit
            if model == "cell":
                # Keep the pilot cap on the weighted screen estimate.
                modes[prefix+"_weighted"] = a + np.minimum(
                    integrate(use, q*source), 4*gain*ambient*integrate(use, q)) - debit
            else:
                full_debit = integrate(active, near)
                modes[prefix+"_replace"] = a + incoming - full_debit
                modes[prefix+"_ao"] = a + incoming*ao - full_debit
                np.testing.assert_allclose(modes[prefix+"_replace"]-modes["pixel_sector"],
                                           integrate(hit, far)-integrate(active & ~hit, near), atol=1e-8)
            terms = (diffuse, integrate(active, near), integrate(use, base),
                     integrate(use, directional), debit, incoming, incoming*ao,
                     integrate(use, q*source), integrate(use, delta),
                     integrate(active, t), integrate(active, delta))
            energy.writerow([scene, phase, label, model, origin, use[mask].sum(), mismatch[mask].sum(),
                             (sectors[mask][..., 3] == 0).sum(),
                             *[f"{ymean(x):.10g}" for x in terms]])

    target = ref[mask].mean(axis=0)
    for name, val in {**modes, "PT": ref}.items():
        rgb = val[mask].mean(axis=0)
        lum = val[mask] @ Y
        scaled = (a[mask] @ Y) * ((rgb @ Y)/(a[mask].mean(axis=0) @ Y))
        stats = (*rgb, rgb @ Y, *errors(rgb, target), (lum-ref[mask]@Y).std(),
                 (scaled-ref[mask]@Y).std(), (lum < 0).mean())
        values.writerow([scene, phase, label, name, *[f"{x:.10g}" for x in stats]])


if __name__ == "__main__":
    group, = sys.argv[1:]
    scenes = {"game": ("game",), "room": ("red", "white")}[group]
    phases = ["p0", "p1", "p2", "p3"] + (["repeat"] if group == "game" else [])
    regions = GAME if group == "game" else [(key, 1, box, None) for key, box, *_ in ROOM] + [
        ("corner", 1, (190, 335, 20, 16), None), ("lip", 1, (220, 180, 160, 12), None)]
    with open(group+"-energy.csv", "w", newline="") as e, open(group+".csv", "w", newline="") as f:
        values, energy = [csv.writer(file, lineterminator="\n") for file in (f, e)]
        energy.writerow(["scene","phase","region","model","origin","rays","mismatch","empty_bins","base","near",
                         "uniform_debit","sector_debit","near_debit","incoming","incoming_ao",
                         "weighted_raw","pt_half_diff","pt_full","full_half_diff"])
        values.writerow(["scene","phase","region","mode","r","g","b","y","y_pct","rgb_pct",
                         "centered","uniform","negative"])
        for scene in scenes:
            for phase in phases:
                for label, shot, box, _ in regions:
                    print(scene, phase, label, flush=True)
                    measure(scene, phase, label, shot, box, values, energy)
