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


def measure(scene, label, shot, box, values, energy):
    game = scene in ("1", "2")
    h, w = (1080, 1920) if game else (480, 640)
    n = 240*812 if game else h*w
    pilot, pt = [Path(name+scene) / ("run" if game else ".") for name in ("pilot", "pt")]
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
    noise = {}
    paths = load(pilot/f"incident{shot}.bin", (n, 2, 8, 4))
    for model, indices, allow in (("cell", idx(u//4*4+2, v//4*4+2), gate),
                                  ("pixel", idx(u, v), np.ones_like(gate))):
        data = raw[indices].astype(float)
        path = paths[indices].astype(float)
        status = data[..., :8, 3]
        active = status > 0
        path[~active.any(-1)] = 0
        if not np.isfinite(path).all() or not np.isfinite(data).all():
            raise ValueError((scene, label, model))
        rt, _, along, lateral = np.moveaxis(data[..., 8:16, :], -1, 0)
        hit = (rt >= 0) & active
        first = path[..., 0, :, 3]
        np.testing.assert_array_equal(first, path[..., 1, :, 3])
        np.testing.assert_array_equal(hit, active & (first <= 45))
        np.testing.assert_allclose(rt[hit], first[hit], rtol=0, atol=.01)
        distance = np.hypot(rt-along, lateral)
        accepted = (status == 6) & allow[..., None]
        matched = accepted & hit & (distance <= 5)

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
        modes[model+"_sector"] = a + integrate(accepted, screen-directional) + cap

        def ymean(x):
            return (x[mask] @ Y).mean()

        batches = path[..., :3]*gain[..., None, None, :]
        for group, t in (("half1", batches[..., 0, :, :]), ("half2", batches[..., 1, :, :]),
                         ("both", batches.mean(axis=-3))):
            mu = t.mean(axis=-2)
            light_error = integrate(accepted, screen-t)
            level = p*(mu-diffuse)
            selection = integrate(accepted, t-mu[..., None, :])
            np.testing.assert_allclose(a+light_error+level+selection+cap, replay, atol=1e-8)
            for name, subset in (("accepted", accepted), ("match5", matched),
                                 ("far", accepted & hit & ~matched), ("false", accepted & ~hit),
                                 ("missed", ~accepted & hit), ("rt", hit), ("all", active)):
                share = subset.mean(axis=-1, keepdims=True)
                terms = [integrate(subset, x) for x in (base, directional, screen, t)]
                bias = integrate(subset, t-mu[..., None, :])
                error = terms[2]-terms[3]
                if name in ("rt", "all", "missed"):
                    # No screen estimate exists for rejected rays.
                    error = terms[2] = None
                energy.writerow([scene, label, model, group, name, subset[mask].sum(),
                                 *[f"{ymean(x):.10g}" if x is not None else "" for x in
                                   (*terms, error, share*(mu-diffuse), bias)],
                                 f"{ymean(cap):.10g}" if name == "accepted" else ""])
            if group == "both":
                half_diff = (batches[..., 0, :, :]-batches[..., 1, :, :])*.5
                for suffix, use in (("_incoming", accepted), ("_both", accepted),
                                    ("_rt", hit), ("_rt_mean", hit), ("_full", active)):
                    noise[model+suffix] = (integrate(use, half_diff)[mask] @ Y).std()
                modes[model+"_incoming"] = a + integrate(accepted, t-base)
                modes[model+"_both"] = a + integrate(accepted, t-directional)
                modes[model+"_rt"] = a + integrate(hit, t-directional)
                modes[model+"_rt_mean"] = a + integrate(hit, t-base)
                modes[model+"_full"] = a + integrate(active, t-directional)

    target = ref[mask].mean(axis=0)
    for name, val in {**modes, "PT": ref}.items():
        rgb = val[mask].mean(axis=0)
        lum = val[mask] @ Y
        scaled = (a[mask] @ Y) * ((rgb @ Y)/(a[mask].mean(axis=0) @ Y))
        stats = (*rgb, rgb @ Y, *errors(rgb, target), (lum-ref[mask]@Y).std(),
                 (scaled-ref[mask]@Y).std(), (lum < 0).mean(), noise.get(name, 0.))
        values.writerow([scene, label, name, *[f"{x:.10g}" for x in stats]])


if __name__ == "__main__":
    group, = sys.argv[1:]
    scenes = {"game": ("1", "2"), "room": ("red", "white")}[group]
    regions = GAME if group == "game" else [(key, 1, box, None) for key, box, *_ in ROOM] + [
        ("corner", 1, (190, 335, 20, 16), None), ("lip", 1, (220, 180, 160, 12), None)]
    with open(group+"-energy.csv", "w", newline="") as e, open(group+".csv", "w", newline="") as f:
        values, energy = [csv.writer(file, lineterminator="\n") for file in (f, e)]
        energy.writerow(["run","region","model","batch","subset","rays","mean_removed","sector_removed",
                         "screen","pt","screen_minus_pt","level","selection","cap"])
        values.writerow(["run","region","mode","r","g","b","y","y_pct","rgb_pct","centered","uniform","negative","continuation_noise"])
        for scene in scenes:
            for label, shot, box, _ in regions:
                print(scene, label, flush=True)
                measure(scene, label, shot, box, values, energy)
