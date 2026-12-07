#!/usr/bin/env python3
"""GPU cuBVH + xatlas zero-miss PBR baker for standalone Gothic vob plants (`target: "vob"`).

Runs on `dev-ubuntu` (RTX 3090, `.venv-trellis2`, zero nvdiffrast):
    ~/gothic-ai/mesh3d/.venv-trellis2/bin/python bake_vob_pbr.py \\
        --raw-dir ~/gothic-ai/mesh3d/tmp/itpl_19/refined \\
        --qem-dir ~/gothic-ai/mesh3d/tmp/itpl_19/qem_lods \\
        --out-dir ~/gothic-ai/mesh3d/tmp/itpl_19/baked \\
        --tex-size 1024

For each `<name>_lod0.npz` in `--qem-dir` (already in OpenGothic Y-up coordinates), bakes
closest-point albedo, tangent-space normal, Fibonacci-hemisphere dual-sided AO, and true
per-vertex `roughness` from `<raw-dir>/<name>/raw.npz` (TRELLIS.2 / Direct3D-V3 Z-up) into:
  - `<name>_baked.npz`   (v, f, n, t, tsign, uv)
  - `<name>_albedo.png`  (sRGB RGB)
  - `<name>_normal.png`  (tangent-space OpenGL +Y RGB)
  - `<name>_orm.png`     (linear RGBA: R=AO, G=Roughness, B=SSS, A=Harmony)
"""
from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image


def extract_roughness(raw: dict[str, np.ndarray] | np.lib.npyio.NpzFile, n_verts: int, default: float = 0.62) -> np.ndarray:
    """Read per-vertex roughness from TRELLIS.2 / Direct3D-V3 raw.npz (`roughness` or legacy `rough`)."""
    if "roughness" in raw:
        return np.asarray(raw["roughness"], dtype=np.float32).reshape(-1)
    if "rough" in raw:
        return np.asarray(raw["rough"], dtype=np.float32).reshape(-1)
    return np.full(n_verts, default, dtype=np.float32)


def trellis_zup_to_yup(verts: np.ndarray) -> np.ndarray:
    """Convert TRELLIS.2 Z-up vertices to OpenGothic right-handed Y-up `(x, z, -y)`."""
    v = np.empty_like(verts, dtype=np.float32)
    v[:, 0] = verts[:, 0]
    v[:, 1] = verts[:, 2]
    v[:, 2] = -verts[:, 1]
    return v


def bake_vob_dir(
    raw_dir: Path,
    qem_dir: Path,
    out_dir: Path,
    *,
    tex_size: int = 1024,
    target_faces: int = 5000,
    sss_base: float = 0.68,
    species_filter: list[str] | None = None,
    force: bool = False,
) -> list[dict[str, object]]:
    import torch
    import cumesh

    grass_dir = Path(__file__).resolve().parents[1] / "grass"
    for cand in (grass_dir, Path.home() / "gothic-ai/mesh3d"):
        if (cand / "build_flora_mesh_pack.py").is_file() and str(cand) not in sys.path:
            sys.path.insert(0, str(cand))
    import build_flora_mesh_pack as bfmp  # type: ignore

    out_dir.mkdir(parents=True, exist_ok=True)
    wanted = set(species_filter) if species_filter else None
    results: list[dict[str, object]] = []

    for qpath in sorted(qem_dir.glob("*_lod0.npz")):
        name = qpath.stem.removesuffix("_lod0")
        if wanted is not None and name not in wanted:
            continue
        out_npz = out_dir / f"{name}_baked.npz"
        if not force and out_npz.is_file() and (out_dir / f"{name}_albedo.png").is_file():
            print(f"[bake_vob_pbr] SKIP {name}", flush=True)
            continue
        raw_p = raw_dir / name / "raw.npz"
        if not raw_p.is_file():
            raise FileNotFoundError(f"Missing raw mesh for {name!r}: {raw_p}")

        t0 = time.monotonic()
        raw = np.load(raw_p)
        rv_in = raw["vertices"].astype(np.float32) if "vertices" in raw else raw["v"].astype(np.float32)
        rf = raw["faces"].astype(np.int32) if "faces" in raw else raw["f"].astype(np.int32)
        rc = raw["color"].astype(np.float32)
        rr = extract_roughness(raw, len(rv_in))
        rv = trellis_zup_to_yup(rv_in)

        raw_v_t = torch.tensor(rv, dtype=torch.float32, device="cuda")
        raw_f_t = torch.tensor(rf, dtype=torch.long, device="cuda")
        raw_c_t = torch.tensor(rc, dtype=torch.float32, device="cuda")
        raw_r_t = torch.tensor(rr, dtype=torch.float32, device="cuda")
        raw_vn = bfmp.compute_vertex_normals(raw_v_t, raw_f_t)
        bvh = cumesh.cuBVH(raw_v_t, raw_f_t.int())

        ymax = float(max(rv[:, 1].max() - rv[:, 1].min(), 0.25))
        res = bfmp.bake_species_lod(
            raw_v_t, raw_f_t, raw_c_t, raw_r_t, raw_vn, bvh,
            target_faces=target_faces, tex_size=tex_size, max_y=ymax,
            sss_base=sss_base, cattail_mode=False,
            pre_simplified=qpath,
        )
        alb = np.nan_to_num(res["alb"], nan=0.0, posinf=1.0, neginf=0.0)
        nrm = np.nan_to_num(res["nrm"], nan=0.5, posinf=1.0, neginf=0.0)
        orm = np.nan_to_num(res["orm"], nan=0.6, posinf=1.0, neginf=0.0)
        Image.fromarray((np.clip(alb, 0, 1) * 255).astype(np.uint8)).save(out_dir / f"{name}_albedo.png")
        Image.fromarray((np.clip(nrm, 0, 1) * 255).astype(np.uint8)).save(out_dir / f"{name}_normal.png")
        Image.fromarray((np.clip(orm, 0, 1) * 255).astype(np.uint8)).save(out_dir / f"{name}_orm.png")
        np.savez_compressed(
            out_npz,
            v=res["v"], f=res["f"], n=res["n"], t=res["t"], tsign=res["tsign"], uv=res["uv"],
        )
        rstd = float(orm[..., 1].std())
        dt = time.monotonic() - t0
        del raw_v_t, raw_f_t, raw_c_t, raw_r_t, raw_vn, bvh
        torch.cuda.empty_cache()
        info = {
            "name": name,
            "tris": int(len(res["f"])),
            "verts": int(len(res["v"])),
            "uv_cov_pct": round(float(res["cov"]), 2),
            "rough_std": round(rstd, 4),
            "seconds": round(dt, 2),
        }
        results.append(info)
        print(
            f"[bake_vob_pbr] {name:24s} {info['tris']:5d} tris, UV={info['uv_cov_pct']:4.1f}%, "
            f"rough_std={info['rough_std']:.4f} ({info['seconds']:.1f}s)",
            flush=True,
        )
    return results


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="GPU cuBVH 1024 PBR baker for standalone Gothic flora vobs")
    p.add_argument("--raw-dir", type=Path, required=True)
    p.add_argument("--qem-dir", type=Path, required=True)
    p.add_argument("--out-dir", type=Path, required=True)
    p.add_argument("--tex-size", type=int, default=1024)
    p.add_argument("--target-faces", type=int, default=5000)
    p.add_argument("--sss-base", type=float, default=0.68)
    p.add_argument("--species", nargs="*", default=None)
    p.add_argument("--force", action="store_true")
    args = p.parse_args(argv)
    bake_vob_dir(
        args.raw_dir, args.qem_dir, args.out_dir,
        tex_size=args.tex_size, target_faces=args.target_faces,
        sss_base=args.sss_base, species_filter=args.species, force=args.force,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
