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


def steps(lum, mask, u, v):
    result = []
    for axis, coord in ((0, v), (1, u)):
        diff = abs(np.diff(lum, axis=axis))
        valid = (mask & np.roll(mask, -1, axis=axis)).take(range(diff.shape[axis]), axis=axis)
        phase = coord.take(range(diff.shape[axis]), axis=axis) % 4
        result.append([diff[valid & (phase == i)] for i in range(4)])
    return [np.concatenate(a).mean() for a in zip(*result)]


def measure(scene, label, shot, box, values, counts, energy):
    game = scene in ("1", "2")
    h, w = (1080, 1920) if game else (480, 640)
    n = 240*812 if game else h*w
    pilot, pt = [Path(name+scene) / ("run" if game else ".") for name in ("pilot", "pt")]
    x, y, width, height = box
    v, u = np.mgrid[y:y+height, x:x+width]
    mask = np.ones_like(v, bool)
    if label == "shelf":
        mask &= ~(((v >= 348) & (v < 432) & (u < 1750)) | ((v >= 480) & (v < 530) & (u < 1714)))
    center = (u % 4 == 2) & (v % 4 == 2)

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
    for model, indices, allow in (("cell", idx(u//4*4+2, v//4*4+2), gate),
                                  ("pixel", idx(u, v), np.ones_like(gate))):
        data = raw[indices].astype(float)
        if not np.isfinite(data).all():
            raise ValueError((scene, label, model))
        status = data[..., :8, 3]
        screen = status == 6
        rt, step, along, lateral = np.moveaxis(data[..., 8:16, :], -1, 0)
        active = status > 0
        hit = (rt >= 0) & active
        distance = np.hypot(rt-along, lateral)
        match = screen & hit & (distance <= 5)
        if model == "pixel":
            for group, subset in (("center", center), ("neighbour", ~center)):
                m = mask & subset
                def count(flag):
                    return np.count_nonzero(flag[m])
                counts.writerow([scene, label, group, m.sum(), count(active), count(hit), count(screen),
                                 count(screen & hit), count(match), count(screen & hit & (distance <= 2)),
                                 count(screen & hit & (rt > step + .5)),
                                 *[count((status == k) & hit) for k in range(1, 6)],
                                 count(~depth), count(depth & ~normal)])
        light = data[..., :8, :3]
        accepted = screen & allow[..., None]
        def terms(selected):
            removed = diffuse * selected.mean(axis=-1, keepdims=True)
            incoming = (light * selected[..., None]).mean(axis=-2)
            cap = 4*ambient*selected.mean(axis=-1, keepdims=True)
            return removed, gain*np.minimum(incoming, cap)

        removed, added = terms(accepted)
        recon = a - removed + added
        if model == "cell" and np.any(a[~accepted.any(-1)] != b[~accepted.any(-1)]):
            raise ValueError("Fallback mismatch")
        if model == "cell":
            modes["ungated"] = a-terms(screen)[0]+terms(screen)[1]
        modes[model] = recon
        for key, selected in (("binary", screen & hit), ("near", match),
                              ("tight", match & (distance <= 2))):
            sub, inc = terms(selected & allow[..., None])
            modes[model+"_"+key] = a-sub+inc

        # A directional proxy at the ray origin. Preserve the measured diffuse
        # total, even if the full-resolution grid differs from the half taps.
        sectors = data[..., 16:, :]
        radiance = divide(sectors[..., :3], sectors[..., 3:])
        mean = divide(radiance.sum(axis=-2, keepdims=True),
                      (sectors[..., 3:] > 0).sum(axis=-2, keepdims=True))
        fractions = divide(np.where(sectors[..., 3:] > 0, radiance, mean), mean, 1.)
        total = np.zeros_like(a)
        for shift in range(8):
            f = (fractions*np.roll(accepted, shift, axis=-1)[..., None]).mean(axis=-2)
            result = a - diffuse*f + added
            total += result
            modes[model+"_s"+str(shift)] = result
        np.testing.assert_allclose(total/8, recon, atol=1e-8)
        m = mask
        good = match & allow[..., None]
        _, near_added = terms(good)
        near_fraction = (fractions*good[..., None]).mean(axis=-2)
        modes[model+"_near_s0"] = a - diffuse*near_fraction + near_added
        selected = screen & allow[..., None]
        missing = (sectors[..., 3:] == 0).any(axis=-2)[..., 0]
        if model == "cell":
            counts.writerow([scene, label, "transferred", mask.sum(), *[
                np.count_nonzero(flag[mask]) for flag in (
                    active, hit, screen, screen & hit, match, screen & hit & (distance <= 2),
                    screen & hit & (rt > step + .5), *[(status == k) & hit for k in range(1, 6)],
                    ~depth, depth & ~normal)]])
        def avg(value):
            return (value[mask] @ Y).mean()

        for key, keep in (("all", selected), ("no_rt", selected & ~hit),
                          ("far", selected & hit & ~match), ("close", good)):
            sub, inc = terms(keep)
            net = inc-sub
            # A second marginal includes the interaction with the aggregate incoming clamp.
            other_sub, other_inc = terms(selected & ~keep)
            marginal = added-removed-(other_inc-other_sub)
            energy.writerow([scene, label, model, key, np.count_nonzero(keep[mask]),
                             np.count_nonzero(keep[mask].any(-1)), missing[mask].sum(),
                             *[f"{avg(val):.10g}" for val in (sub, inc, net, marginal)]])
        print(scene, label, model, "removed, added, missing sectors, mismatched pixels",
              (removed[m]@Y).mean(), (added[m]@Y).mean(),
              (sectors[m, :, 3] == 0).mean(), (accepted & ~match)[m].any(-1).mean())

    target = ref[mask].mean(axis=0)
    for name, val in modes.items():
        rgb = val[mask].mean(axis=0)
        lum = val @ Y
        residual = lum[mask] - ref[mask] @ Y
        scaled = (a[mask] @ Y) * ((rgb @ Y)/(a[mask].mean(axis=0) @ Y))
        delta = abs(lum - b @ Y)
        stats = (*rgb, rgb @ Y, *errors(rgb, target), residual.std(), (scaled-ref[mask]@Y).std(),
                 *steps(lum, mask, u, v), delta[mask].mean(), delta[mask & center].mean(),
                 delta[mask & ~center].mean(), (lum[mask] < 0).mean())
        values.writerow([scene,label,name,*[f"{x:.10g}" for x in stats]])
    values.writerow([scene,label,"PT",*target,target@Y,0,0,0,"",*steps(ref@Y,mask,u,v),"","","",""])


if __name__ == "__main__":
    group, = sys.argv[1:]
    scenes = {"game": ("1", "2"), "room": ("red", "white")}[group]
    regions = GAME if group == "game" else [(key, 1, box, None) for key, box, *_ in ROOM] + [
        ("corner", 1, (190, 335, 20, 16), None), ("lip", 1, (220, 180, 160, 12), None)]
    with open(group+"-energy.csv","w",newline="") as e, open(group+".csv", "w", newline="") as f, open(group+"-rays.csv", "w", newline="") as g:
        values, counts = [csv.writer(file, lineterminator="\n") for file in (f, g)]
        energy = csv.writer(e, lineterminator="\n")
        energy.writerow(["run","region","model","group","accepted","pixels","empty_bins_pixels","removed","added","net","marginal"])
        values.writerow(["run","region","mode","r","g","b","y","y_pct","rgb_pct","centered","uniform",
                         "step0","step1","step2","step3","mae_b","center_mae_b","other_mae_b","negative"])
        counts.writerow(["run","region","group","pixels","rays","rt","screen","both","match5","match2",
                         "rt_after_step","no_cross","exit","gap","facing","half_depth","depth_gate","normal_gate"])
        for scene in scenes:
            for label, shot, box, _ in regions:
                measure(scene, label, shot, box, values, counts, energy)
