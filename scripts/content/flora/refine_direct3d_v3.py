#!/usr/bin/env python3
"""Optional Stage 2b geometry refiner: TRELLIS.2 raw.npz -> Direct3D-V3 (MIT, latent-free SDF cascade) -> refined raw.npz.

Runs on the GPU host (`dev-ubuntu`, RTX 3090 24 GB) inside `~/gothic-ai/mesh3d/.venv-direct3d-v3`:
  1. Converts TRELLIS.2 Z-up `raw.npz` -> Direct3D-V3 Y-up coarse mesh.
  2. Runs Direct3D-V3 latent-free SDF refinement (512 -> 1024 or 1536), moving one stage to CUDA at a time
     to stay comfortably inside 24 GB VRAM (skipping VecShape and Qwen -> 100% MIT).
  3. Maps the refined mesh back into the exact TRELLIS.2 Z-up frame and transfers native TRELLIS.2 PBR
     (`color`, `roughness`, `metallic`) via nearest-vertex lookup, outputting a drop-in `raw.npz` + `refined.glb`
     + `refine_stats.json` (wall time, peak VRAM, triangle counts).

Usage (on dev-ubuntu):
  PYTHONPATH=~/gothic-ai/mesh3d/repos/Direct3D-V3 \
  ~/gothic-ai/mesh3d/.venv-direct3d-v3/bin/python refine_direct3d_v3.py \
      --raw-npz raw/plantain/raw.npz --image rgba/plantain.png --background-removed \
      --out-dir refined/plantain --resolution 1024 --max-tokens 100000
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image


def trellis_zup_to_d3d_yup(v_zup: np.ndarray) -> np.ndarray:
    """TRELLIS.2 Z-up (x, y, z) -> Direct3D-V3 Y-up (x, z, -y)."""
    v = np.empty_like(v_zup, dtype=np.float32)
    v[:, 0] = v_zup[:, 0]
    v[:, 1] = v_zup[:, 2]
    v[:, 2] = -v_zup[:, 1]
    return v


def d3d_yup_to_trellis_zup(v_yup: np.ndarray) -> np.ndarray:
    """Direct3D-V3 Y-up (x, y, z) -> TRELLIS.2 Z-up (x, -z, y)."""
    v = np.empty_like(v_yup, dtype=np.float32)
    v[:, 0] = v_yup[:, 0]
    v[:, 1] = -v_yup[:, 2]
    v[:, 2] = v_yup[:, 1]
    return v


def align_refined_to_coarse(v_ref: np.ndarray, v_coarse: np.ndarray) -> np.ndarray:
    """Map Direct3D-V3's normalized output [-1, 1] back onto the exact bbox center & extent of the coarse mesh."""
    c_min, c_max = v_coarse.min(axis=0), v_coarse.max(axis=0)
    r_min, r_max = v_ref.min(axis=0), v_ref.max(axis=0)
    c_center = 0.5 * (c_min + c_max)
    r_center = 0.5 * (r_min + r_max)
    c_ext = float((c_max - c_min).max())
    r_ext = float(max((r_max - r_min).max(), 1e-6))
    return ((v_ref - r_center) * (c_ext / r_ext) + c_center).astype(np.float32)


def run_refine(args: argparse.Namespace) -> dict:
    import torch
    import trimesh
    from scipy.spatial import cKDTree

    if args.direct3d_repo is not None:
        sys.path.insert(0, str(args.direct3d_repo))
    from direct3d import Direct3DV3Pipeline  # type: ignore

    t0 = time.perf_counter()
    raw = np.load(args.raw_npz)
    v_zup_in = raw["vertices"].astype(np.float32)
    f_in = raw["faces"].astype(np.int32)
    col_in = raw["color"].astype(np.float32)
    rgh_in = raw["roughness"].astype(np.float32) if "roughness" in raw else np.full(len(v_zup_in), 0.55, dtype=np.float32)
    met_in = raw["metallic"].astype(np.float32) if "metallic" in raw else np.zeros(len(v_zup_in), dtype=np.float32)

    v_yup_in = trellis_zup_to_d3d_yup(v_zup_in)
    coarse_mesh = trimesh.Trimesh(vertices=v_yup_in, faces=f_in, process=False)

    device = torch.device(args.device)
    torch.cuda.reset_peak_memory_stats(device)

    # Load ONLY the stages needed up to args.resolution (saves 4.76 GB download/RAM when resolution <= 1024)
    active_stages = tuple(r for r in (512, 1024, 1536) if r <= args.resolution)
    pipe = Direct3DV3Pipeline(
        args.model,
        image_encoder=None,
        torch_dtype=torch.float16,
        revision=None,
        local_files_only=False,
        stages=active_stages,
    )
    pipe.device = device
    img = Image.open(args.image)
    if args.background_removed:
        img = img.convert("RGBA")
    else:
        img = img.convert("RGB")

    # Stream encoder and denoiser STRICTLY sequentially on CUDA (never overlap 3.2 GB DINOv3 + 4.7 GB denoiser!)
    def _streaming_stage(vertices, faces, pixels, stage, sampling, generator, threshold, max_tokens, on_sampling_step):
        from direct3d.schedulers import sample_x0  # type: ignore
        from direct3d.utils.sparse_mc import sparse_mc_infer  # type: ignore
        from direct3d.utils.voxelization import mesh_patches  # type: ignore

        config, denoiser = pipe._denoisers[stage]
        patch_size = config["denoiser"]["patch_size"]
        coords = mesh_patches(vertices, faces, stage, patch_size, max_tokens)

        pipe._encoder.to(device)
        try:
            with torch.autocast("cuda", dtype=pipe.dtype):
                context = pipe._encoder(pixels, config["image_size"])
        finally:
            pipe._encoder.cpu()
            torch.cuda.empty_cache()

        denoiser.to(device)
        try:
            with torch.autocast("cuda", dtype=pipe.dtype):
                sdf = sample_x0(
                    denoiser, coords.int(), context, generator, patch_size=patch_size, resolution=stage,
                    on_sampling_step=on_sampling_step, **sampling
                )
        finally:
            denoiser.cpu()
            torch.cuda.empty_cache()

        if threshold is None:
            threshold = config["mc_threshold"]
        return sparse_mc_infer(sdf.float(), coords[:, 1:], stage, patch_size, mc_threshold=threshold)

    pipe._generate_stage = _streaming_stage  # type: ignore[method-assign]

    t_gen0 = time.perf_counter()
    refined = pipe(
        img,
        coarse_mesh,
        resolution=args.resolution,
        seed=args.seed,
        max_tokens=args.max_tokens,
        target_faces=args.target_faces,
        background_removed=args.background_removed,
    )
    gen_s = time.perf_counter() - t_gen0
    peak_vram_mb = torch.cuda.max_memory_allocated(device) / (1024.0 * 1024.0)

    v_yup_ref = align_refined_to_coarse(np.asarray(refined.vertices, dtype=np.float32), v_yup_in)
    f_ref = np.asarray(refined.faces, dtype=np.uint32)
    v_zup_ref = d3d_yup_to_trellis_zup(v_yup_ref)

    # Transfer native TRELLIS.2 PBR attributes (color, roughness, metallic) onto refined vertices via 3-NN smooth IDW
    tree = cKDTree(v_zup_in)
    dists, idxs = tree.query(v_zup_ref, k=3, workers=-1)
    w = 1.0 / np.maximum(dists, 1e-6)
    w /= w.sum(axis=-1, keepdims=True)
    col_ref = np.einsum("ij,ijk->ik", w, col_in[idxs]).astype(np.float32)
    rgh_ref = np.einsum("ij,ij->i", w, rgh_in[idxs]).astype(np.float32)
    met_ref = np.einsum("ij,ij->i", w, met_in[idxs]).astype(np.float32)

    args.out_dir.mkdir(parents=True, exist_ok=True)
    np.savez(
        args.out_dir / "raw.npz",
        vertices=v_zup_ref,
        faces=f_ref,
        color=col_ref,
        roughness=rgh_ref,
        metallic=met_ref,
    )
    trimesh.Trimesh(vertices=v_yup_ref, faces=f_ref, process=False).export(args.out_dir / "refined.glb")

    stats = {
        "input_raw": str(args.raw_npz),
        "resolution": args.resolution,
        "max_tokens": args.max_tokens,
        "in_verts": int(len(v_zup_in)),
        "in_faces": int(len(f_in)),
        "out_verts": int(len(v_zup_ref)),
        "out_faces": int(len(f_ref)),
        "mean_transfer_dist": round(float(dists[:, 0].mean()), 5),
        "p95_transfer_dist": round(float(np.percentile(dists[:, 0], 95)), 5),
        "refine_s": round(gen_s, 2),
        "total_s": round(time.perf_counter() - t0, 2),
        "peak_vram_mb": round(peak_vram_mb, 1),
    }
    (args.out_dir / "refine_stats.json").write_text(json.dumps(stats, indent=2) + "\n")
    print(
        f"[refine_direct3d_v3] {args.raw_npz.parent.name}: "
        f"{stats['in_faces']:,} -> {stats['out_faces']:,} tris in {stats['refine_s']}s "
        f"(peak VRAM {stats['peak_vram_mb']:.0f} MiB, p95 shift={stats['p95_transfer_dist']:.4f})",
        flush=True,
    )
    return stats


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Refine a TRELLIS.2 raw.npz mesh with Direct3D-V3")
    p.add_argument("--raw-npz", type=Path, required=True)
    p.add_argument("--image", type=Path, required=True)
    p.add_argument("--out-dir", type=Path, required=True)
    p.add_argument("--model", type=str, default="wushuang98/Direct3D-V3")
    p.add_argument("--direct3d-repo", type=Path, default=Path.home() / "gothic-ai/mesh3d/repos/Direct3D-V3")
    p.add_argument("--resolution", type=int, choices=(512, 1024, 1536), default=1024)
    p.add_argument("--max-tokens", type=int, default=100_000)
    p.add_argument("--target-faces", type=int, default=500_000)
    p.add_argument("--seed", type=int, default=2026)
    p.add_argument("--background-removed", action="store_true")
    p.add_argument("--device", type=str, default="cuda")
    args = p.parse_args(argv)
    run_refine(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
