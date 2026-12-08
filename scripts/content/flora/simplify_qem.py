#!/usr/bin/env python3
"""Two-stage Garland-Heckbert QEM simplification for botanical 3D meshes.

Why two stages:
  - Direct 1-step GPU CuMesh simplification from ~5M tris to 5.4k collapses smooth cylindrical
    cattail heads and hair-thin yarrow/flower stems.
  - Stage A (GPU on dev-ubuntu): CuMesh simplify(40k) + remove_duplicate_faces() + repair_non_manifold_edges()
  - Stage B (headless Blender): sequential Garland-Heckbert Decimate(COLLAPSE) to LOD0 (5.4k) and LOD1 (2.2k).

Usage (Stage B in Blender):
  blender -b --python-exit-code 1 -P simplify_qem.py -- \
      --in-npz mid40k.npz --out-lod0 lod0.npz --out-lod1 lod1.npz --lod0-faces 5400 --lod1-faces 2200
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np


def _decimate_in_blender(in_npz: Path, out_npz: Path, target_faces: int) -> tuple[int, int]:
    import bmesh  # type: ignore
    import bpy  # type: ignore

    d = np.load(in_npz)
    v = (d["vertices"] if "vertices" in d else d["v"]).astype(np.float32)
    f = (d["faces"] if "faces" in d else d["f"]).astype(np.int32)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    mesh = bpy.data.meshes.new("FloraQEM")
    mesh.from_pydata(v.tolist(), [], f.tolist())
    mesh.update()
    obj = bpy.data.objects.new("FloraQEM", mesh)
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj

    cur_tris = len(f)
    if cur_tris > target_faces:
        mod = obj.modifiers.new("Decimate", type="DECIMATE")
        mod.decimate_type = "COLLAPSE"
        mod.ratio = max(0.005, min(1.0, float(target_faces) / float(max(cur_tris, 1))))
        mod.use_collapse_triangulate = True
        bpy.ops.object.modifier_apply(modifier=mod.name)

    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()

    out_v = np.array([[vt.co.x, vt.co.y, vt.co.z] for vt in bm.verts], dtype=np.float32)
    out_f = np.array([[vt.index for vt in fc.verts] for fc in bm.faces if len(fc.verts) == 3], dtype=np.uint32)
    bm.free()
    # Drop degenerate zero-area slivers produced by aggressive collapse
    if len(out_f) > 0:
        v0, v1, v2 = out_v[out_f[:, 0]], out_v[out_f[:, 1]], out_v[out_f[:, 2]]
        areas = 0.5 * np.linalg.norm(np.cross(v1 - v0, v2 - v0), axis=-1)
        out_f = out_f[areas >= 1e-10]

    out_npz.parent.mkdir(parents=True, exist_ok=True)
    np.savez(out_npz, vertices=out_v, faces=out_f, v=out_v, f=out_f)
    return len(out_v), len(out_f)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else sys.argv[1:]
    p = argparse.ArgumentParser(description="Sequential Blender QEM decimation for flora LOD0/LOD1")
    p.add_argument("--in-npz", type=Path, required=True)
    p.add_argument("--out-lod0", type=Path, required=True)
    p.add_argument("--out-lod1", type=Path, default=None)
    p.add_argument("--lod0-faces", type=int, default=5400)
    p.add_argument("--lod1-faces", type=int, default=2200)
    args = p.parse_args(argv)

    v0, f0 = _decimate_in_blender(args.in_npz, args.out_lod0, args.lod0_faces)
    print(f"[simplify_qem] LOD0 -> {args.out_lod0} ({v0} v, {f0} tris)", flush=True)
    if args.out_lod1 is not None:
        v1, f1 = _decimate_in_blender(args.in_npz, args.out_lod1, args.lod1_faces)
        print(f"[simplify_qem] LOD1 -> {args.out_lod1} ({v1} v, {f1} tris)", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
