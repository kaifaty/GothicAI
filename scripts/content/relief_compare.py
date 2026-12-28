"""Measure registered tileable PBR maps or audit a synthesized tile on its own.

Inputs are albedo.png (sRGB), normal.png (OpenGL RGB), height.png (linear
8/16-bit), roughness.png and ao.png (linear grayscale). White is high.
The tile width is in metres, with square texels. The specified height range
maps black to white. Reference and candidate must cover the same region.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import uniform_filter


def read(path, size, rgb=False):
    with Image.open(path) as image:
        if image.format != "PNG" or image.width * size[1] != image.height * size[0]:
            raise ValueError(f"{path}: expected a PNG with the same aspect ratio as height")
        if rgb and image.mode == "RGB":
            data = np.asarray(image, dtype=np.float32) / 255
        elif not rgb and image.mode in ("L", "I", "I;16"):
            data = np.asarray(image, dtype=np.float32) / (255 if image.mode == "L" else 65535)
        else:
            raise ValueError(f"{path}: expected {'RGB' if rgb else 'grayscale'}, got {image.mode}")
    if path.name == "albedo.png":
        data = np.where(data <= .04045, data / 12.92, ((data + .055) / 1.055) ** 2.4)
    if image.size == size:
        return data

    def resize(channel):
        return np.asarray(Image.fromarray(channel).resize(size, Image.Resampling.BOX))

    if rgb:
        return np.stack([resize(channel) for channel in data.transpose(2, 0, 1)], axis=2)
    return resize(data)


def unit(v):
    lengths = np.linalg.norm(v, axis=-1, keepdims=True)
    if np.any(lengths < .01):
        raise ValueError("Degenerate normal. Check RGB encoding and mip filtering.")
    return v / lengths


def angle(a, b):
    # Chord distance avoids acos rounding errors near zero.
    return np.degrees(2 * np.arcsin(np.minimum(np.linalg.norm(a - b, axis=-1) / 2, 1)))


def errors(delta):
    return dict(mae=float(np.abs(delta).mean()), rmse=float(np.sqrt(np.mean(delta**2))),
                p95_abs=float(np.percentile(np.abs(delta), 95)))


def seams(data, angular=False):
    """Compare the wrap step to all interior steps along the same axis."""
    result = {}
    for axis, key in enumerate(("v", "u")):
        x = np.moveaxis(data, axis, 0)
        edge = angle(x[0], x[-1]) if angular else np.abs(x[0] - x[-1])
        interior = angle(x[1:], x[:-1]) if angular else np.abs(x[1:] - x[:-1])
        result[key] = dict(wrap_mean=float(edge.mean()), wrap_p95=float(np.percentile(edge, 95)),
                           interior_mean=float(interior.mean()))
    return result


def height_normal(mm, pitch_mm):
    # Rows increase downwards. OpenGL tangent +Y points up the image.
    x = (np.roll(mm, 1, 1) - np.roll(mm, -1, 1)) / (2 * pitch_mm)
    y = (np.roll(mm, -1, 0) - np.roll(mm, 1, 0)) / (2 * pitch_mm)
    return unit(np.stack((x, y, np.ones_like(x)), axis=2))


def false_relief(height, reference, span, mask):
    """A proxy for highlights or stains converted to relief. Use a labeled mask for known shadows."""
    window = 2 * max(1, round(min(height.shape) / 64)) + 1

    def local(field):
        return field - uniform_filter(field, size=window, mode="wrap")

    truth = local(reference["height_mm"])
    if mask is None:
        luma = reference["albedo_linear"] @ np.array([.2126, .7152, .0722], dtype=np.float32)
        selected = (np.abs(local(luma)) >= .05) & (np.abs(truth) <= .01 * span)
    else:
        selected = read(mask, height.shape[::-1]) >= .5
    delta = (local(height) - truth)[selected]
    result = dict(region="mask" if mask else "contrast_flat_proxy", pixels=int(delta.size),
                  window_px=window, threshold_mm=.02 * span)
    if delta.size:
        result.update(peak_fraction=float(np.mean(delta > .02 * span)),
                      pit_fraction=float(np.mean(delta < -.02 * span)), local_error_mm=errors(delta))
    return result


def compare(candidate, reference, tile_m, range_cm, mask=None):
    roots = {"candidate": candidate}
    if reference is not None:
        roots["reference"] = reference
    elif mask is not None:
        raise ValueError("--mask requires --reference")
    if not all(np.isfinite(v) and v > 0 for v in (tile_m, range_cm)):
        raise ValueError("Tile width and height range must be finite and positive")
    sizes = {}
    for label, root in roots.items():
        with Image.open(root / "height.png") as image:
            sizes[label] = image.size
    size = min(sizes.values())
    if min(size) < 3:
        raise ValueError("Expected at least three texels per axis")
    span = range_cm * 10
    result = dict(input_sizes=sizes, comparison_size=size, tile_m=tile_m, range_cm=range_cm)
    maps = {}
    for label, root in roots.items():
        height = read(root / "height.png", size) * span
        normal = unit(read(root / "normal.png", size, rgb=True) * 2 - 1)
        maps[label] = dict(height_mm=height, normal_deg=normal,
                           albedo_linear=read(root / "albedo.png", size, rgb=True),
                           roughness=read(root / "roughness.png", size), ao=read(root / "ao.png", size))
        result[label] = dict(
            height_p01_p99_mm=np.percentile(height, [1, 99]).tolist(),
            height_normal_deg=errors(angle(normal, height_normal(height, tile_m * 1000 / size[0]))),
            seams={k: seams(v, angular=k == "normal_deg") for k, v in maps[label].items()})
    if reference is not None:
        a, b = maps["candidate"], maps["reference"]
        pair = {k: errors(angle(a[k], b[k]) if k == "normal_deg" else a[k] - b[k]) for k in a}
        # Align the robust range, retaining polarity. Flat maps have no identifiable gain.
        lo, hi = result["candidate"]["height_p01_p99_mm"]
        ref_lo, ref_hi = result["reference"]["height_p01_p99_mm"]
        gain = (ref_hi - ref_lo) / (hi - lo) if hi > lo and ref_hi > ref_lo else 1.
        offset = ref_lo - gain * lo
        aligned = a["height_mm"] * gain + offset
        pair["height_alignment"] = dict(gain=gain, offset_mm=offset)
        pair["aligned_height_mm"] = errors(aligned - b["height_mm"])
        pair["false_relief"] = false_relief(aligned, b, span, mask)
        result["pair"] = pair
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--tile-m", type=float, required=True, help="Physical width of one repeat")
    parser.add_argument("--range-cm", type=float, required=True, help="Height difference from black to white")
    parser.add_argument("--mask", type=Path, help="White pixels mark known stains or shadows")
    args = parser.parse_args()
    print(json.dumps(compare(**vars(args)), indent=2, allow_nan=False))
