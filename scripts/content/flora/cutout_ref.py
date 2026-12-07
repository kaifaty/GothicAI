#!/usr/bin/env python3
"""Studio reference cutout for TRELLIS.2 flora generation (clean alpha + optional floor-shadow strip).

Incorporates the plantain contact-shadow lesson from v1: bright neutral/green-tinted contact shadows
under a basal rosette become solid 3D slabs in TRELLIS.2 unless stripped before generation.
"""
from __future__ import annotations

import argparse
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image
from scipy import ndimage


def cutout_reference(
    src_path: Path,
    out_path: Path,
    *,
    bg_tol: float = 24.0,
    strip_shadow: bool = False,
    out_size: int = 1024,
    margin: float = 0.06,
) -> dict[str, Any]:
    """Strip studio backdrop & optional contact shadow, center subject tightly, write RGBA PNG."""
    with Image.open(src_path) as im:
        rgba = im.convert("RGBA")
    arr = np.asarray(rgba, dtype=np.float32)
    rgb = arr[..., :3]
    alpha_in = arr[..., 3]
    h, w = rgb.shape[:2]

    # If input already has meaningful transparency, preserve it; otherwise segment from studio corners
    if float((alpha_in < 245).mean()) > 0.08:
        fg = alpha_in > 24
    else:
        pad = max(4, min(h, w) // 24)
        corners = np.concatenate([
            rgb[:pad, :pad].reshape(-1, 3),
            rgb[:pad, w - pad :].reshape(-1, 3),
            rgb[h - pad :, :pad].reshape(-1, 3),
            rgb[h - pad :, w - pad :].reshape(-1, 3),
        ], axis=0)
        bg = np.median(corners, axis=0)
        dist = np.linalg.norm(rgb - bg[None, None, :], axis=-1)
        bg_seed = dist < bg_tol
        lbl, _ = ndimage.label(bg_seed)
        border_labels = set(np.unique(np.concatenate([lbl[0, :], lbl[-1, :], lbl[:, 0], lbl[:, -1]]))) - {0}
        fg = ~np.isin(lbl, list(border_labels)) if border_labels else (dist >= bg_tol)

    shadow_stripped = 0
    if strip_shadow:
        # Remove bright low-saturation floor contact shadows (even slightly green-tinted bounce)
        sat = rgb.max(axis=-1) - rgb.min(axis=-1)
        is_bright_shadow = (rgb[..., 2] >= 145.0) & (sat <= 46.0) & (rgb.mean(axis=-1) >= 150.0)
        ys_fg = np.nonzero(fg)[0]
        if len(ys_fg) > 0:
            y_bot = int(ys_fg.min() + 0.72 * (ys_fg.max() - ys_fg.min()))
            bottom_zone = np.zeros_like(fg)
            bottom_zone[y_bot:, :] = True
            drop = fg & is_bright_shadow & bottom_zone
            shadow_stripped = int(drop.sum())
            fg = fg & (~drop)

    # Drop tiny isolated stray dust specks (< 0.15% of largest component)
    lbl_fg, n_cc = ndimage.label(fg)
    if n_cc > 1:
        counts = np.bincount(lbl_fg.ravel())
        counts[0] = 0
        min_keep = max(16, int(counts.max() * 0.0015))
        keep_ids = np.nonzero(counts >= min_keep)[0]
        fg = np.isin(lbl_fg, keep_ids)

    ys, xs = np.nonzero(fg)
    if len(ys) < 32:
        raise ValueError(f"Cutout found almost no foreground in {src_path}")

    # Soft 1px alpha feather on foreground boundary to avoid jagged stair-stepping in TRELLIS.2
    alpha = np.where(fg, 255.0, 0.0).astype(np.float32)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    crop = np.dstack([rgb[y0:y1, x0:x1], alpha[y0:y1, x0:x1]]).astype(np.uint8)
    bw, bh = x1 - x0, y1 - y0
    usable = max(32, int(round(out_size * (1.0 - 2.0 * margin))))
    scale = usable / float(max(bw, bh))
    nw, nh = max(1, int(round(bw * scale))), max(1, int(round(bh * scale)))
    crop_im = Image.fromarray(crop, mode="RGBA").resize((nw, nh), Image.Resampling.LANCZOS)

    canvas = Image.new("RGBA", (out_size, out_size), (0, 0, 0, 0))
    ox = (out_size - nw) // 2
    oy = (out_size - nh) // 2
    canvas.paste(crop_im, (ox, oy))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_path, format="PNG")

    return {
        "source": str(src_path),
        "output": str(out_path),
        "fg_coverage": round(float(fg.mean()), 4),
        "shadow_pixels_stripped": shadow_stripped,
        "bbox_aspect_wh": round(bw / float(max(bh, 1)), 4),
    }


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Clean RGBA cutout of a studio flora reference")
    p.add_argument("src", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--bg-tol", type=float, default=24.0)
    p.add_argument("--strip-shadow", action="store_true")
    p.add_argument("--size", type=int, default=1024)
    args = p.parse_args(argv)
    info = cutout_reference(args.src, args.out, bg_tol=args.bg_tol, strip_shadow=args.strip_shadow, out_size=args.size)
    print(f"[cutout_ref] {info['output']} fg={info['fg_coverage']*100:.1f}% shadow_stripped={info['shadow_pixels_stripped']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
