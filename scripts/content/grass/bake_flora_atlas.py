#!/usr/bin/env python3
"""Blender 5.3.0 Cycles 3D Botanical Meadow Flora PBR Atlas Baker (1024x1024, 4x2 grid).

Sculpts 8 real 3D Central European meadow flora species in Blender bmesh and renders
3 pixel-aligned orthographic Cycles passes (linear EXR -> coverage-preserving DXT5/DXT1 DDS):
  Cell 0 (0,0): Wild Oxeye Daisy / Chamomile spray (Leucanthemum)
  Cell 1 (1,0): Meadow Buttercup spray (Ranunculus acris)
  Cell 2 (2,0): Red Clover / Meadow Knapweed clump (Trifolium pratense)
  Cell 3 (3,0): Wild Cornflower spray (Centaurea cyanus)
  Cell 4 (0,1): Field Red Poppy spray + nodding bud (Papaver rhoeas)
  Cell 5 (1,1): Broadleaf Clover & Ribwort Plantain ground forb tuft
  Cell 6 (2,1): Wild Yarrow / Meadow Umbel herb (Achillea millefolium)
  Cell 7 (3,1): Tall Wild Meadow Grass Panicle / Seedhead (Arrhenatherum / Dactylis)

Outputs in --out-dir:
  albedo.dds  - 1024x1024 linear RGBA DXT5 with cutout_mip_chain (coverage-preserving alpha + EDT RGB dilation)
  normal.dds  - 1024x1024 linear tangent-space normal RGB (nx, ny_up, nz_front) DXT1 (dilated)
  orm.dds     - 1024x1024 linear (R=Cycles AO, G=Roughness, B=SSS) DXT1 (dilated)
  preview_sheet.png, preview_albedo.png, preview_normal.png, preview_orm.png

Usage:
  /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup \
      --python scripts/content/grass/bake_flora_atlas.py -- \
      --out-dir /path/to/out [--res 1024] [--samples 16]
"""
from __future__ import annotations

import argparse
import math
import random
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Sequence, Tuple

import bpy
import bmesh
from mathutils import Euler, Matrix, Vector
import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "character-tool" / "src"))


def _parse_args() -> argparse.Namespace:
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out-dir", type=Path, required=True)
    p.add_argument("--res", type=int, default=2048)
    p.add_argument("--samples", type=int, default=16)
    p.add_argument("--keep-exr", action="store_true")
    return p.parse_args(argv)


# ---------------------------------------------------------------------------
# Material library (supports 3 exact emission/Cycles-AO bake modes)
# ---------------------------------------------------------------------------

MAT_SPECS: Dict[str, Dict[str, object]] = {
    "stem_green": {
        "col_a": (0.095, 0.185, 0.048),
        "col_b": (0.145, 0.245, 0.068),
        "rough": 0.60,
        "sss": 0.42,
        "noise_scale": 14.0,
        "bump": 0.08,
    },
    "stem_sage": {
        "col_a": (0.115, 0.185, 0.095),
        "col_b": (0.175, 0.245, 0.135),
        "rough": 0.66,
        "sss": 0.40,
        "noise_scale": 16.0,
        "bump": 0.10,
    },
    "leaf_meadow": {
        "col_a": (0.075, 0.165, 0.042),
        "col_b": (0.140, 0.245, 0.064),
        "rough": 0.46,
        "sss": 0.58,
        "noise_scale": 12.0,
        "bump": 0.18,
    },
    "leaf_dark": {
        "col_a": (0.055, 0.130, 0.036),
        "col_b": (0.105, 0.195, 0.052),
        "rough": 0.42,
        "sss": 0.52,
        "noise_scale": 11.0,
        "bump": 0.16,
    },
    "leaf_clover": {
        "col_a": (0.062, 0.145, 0.040),
        "col_b": (0.210, 0.295, 0.140),  # crisp botanical sage-cream V-chevron
        "rough": 0.44,
        "sss": 0.58,
        "noise_scale": 14.0,
        "bump": 0.16,
        "chevron": True,
    },
    "leaf_plantain": {
        "col_a": (0.068, 0.155, 0.038),
        "col_b": (0.148, 0.245, 0.060),
        "rough": 0.38,
        "sss": 0.56,
        "noise_scale": 18.0,
        "bump": 0.28,
        "ribbed": True,
    },
    "calyx": {
        "col_a": (0.065, 0.130, 0.034),
        "col_b": (0.130, 0.185, 0.058),
        "rough": 0.64,
        "sss": 0.35,
        "noise_scale": 22.0,
        "bump": 0.20,
    },
    "petal_daisy": {
        "col_a": (0.48, 0.47, 0.38),   # warm-greenish shadow near base
        "col_b": (0.76, 0.74, 0.66),   # luminous warm ivory toward tip
        "rough": 0.52,
        "sss": 0.86,
        "noise_scale": 28.0,
        "bump": 0.16,
        "petal_veins": True,
    },
    "disk_daisy": {
        "col_a": (0.38, 0.21, 0.025),
        "col_b": (0.68, 0.46, 0.065),
        "rough": 0.84,
        "sss": 0.24,
        "noise_scale": 55.0,
        "bump": 0.42,
    },
    "petal_buttercup": {
        "col_a": (0.42, 0.25, 0.020),  # deep honey nectar base
        "col_b": (0.78, 0.58, 0.065),  # satin meadow gold outer cup
        "rough": 0.24,  # real buttercups have waxy satin petals!
        "sss": 0.82,
        "noise_scale": 24.0,
        "bump": 0.12,
        "petal_veins": True,
    },
    "disk_buttercup": {
        "col_a": (0.24, 0.19, 0.032),
        "col_b": (0.48, 0.34, 0.055),
        "rough": 0.72,
        "sss": 0.35,
        "noise_scale": 44.0,
        "bump": 0.32,
    },
    "floret_clover": {
        "col_a": (0.24, 0.085, 0.16),  # deep rosy-magenta base
        "col_b": (0.56, 0.26, 0.38),   # dusty heather-rose tips
        "rough": 0.66,
        "sss": 0.74,
        "noise_scale": 34.0,
        "bump": 0.24,
    },
    "floret_white_clover": {
        "col_a": (0.38, 0.38, 0.28),
        "col_b": (0.68, 0.66, 0.57),
        "rough": 0.68,
        "sss": 0.76,
        "noise_scale": 36.0,
        "bump": 0.24,
    },
    "petal_cornflower": {
        "col_a": (0.075, 0.11, 0.34),  # deep indigo-violet throat
        "col_b": (0.24, 0.36, 0.66),   # dusty wild cornflower blue tip
        "rough": 0.56,
        "sss": 0.80,
        "noise_scale": 26.0,
        "bump": 0.18,
        "petal_veins": True,
    },
    "disk_cornflower": {
        "col_a": (0.05, 0.05, 0.16),
        "col_b": (0.14, 0.12, 0.30),
        "rough": 0.78,
        "sss": 0.30,
        "noise_scale": 40.0,
        "bump": 0.28,
    },
    "petal_poppy": {
        "col_a": (0.14, 0.022, 0.024), # dramatic dark crimson-black basal blotch!
        "col_b": (0.56, 0.095, 0.058), # papery earthy poppy crimson
        "rough": 0.64,
        "sss": 0.90,
        "noise_scale": 26.0,
        "bump": 0.28,
        "petal_veins": True,
        "basal_blotch": True,
    },
    "disk_poppy": {
        "col_a": (0.020, 0.018, 0.022),
        "col_b": (0.065, 0.050, 0.055),
        "rough": 0.84,
        "sss": 0.10,
        "noise_scale": 48.0,
        "bump": 0.34,
    },
    "floret_yarrow": {
        "col_a": (0.44, 0.41, 0.31),
        "col_b": (0.72, 0.68, 0.56),
        "rough": 0.64,
        "sss": 0.78,
        "noise_scale": 34.0,
        "bump": 0.22,
    },
    "culm_straw": {
        "col_a": (0.14, 0.19, 0.062),
        "col_b": (0.32, 0.31, 0.125),
        "rough": 0.54,
        "sss": 0.60,
        "noise_scale": 18.0,
        "bump": 0.14,
    },
    "panicle_seed": {
        "col_a": (0.20, 0.22, 0.080),  # olive-green glume base
        "col_b": (0.54, 0.47, 0.220),  # golden-oat translucent tip
        "rough": 0.62,
        "sss": 0.82,
        "noise_scale": 30.0,
        "bump": 0.26,
    },
}


def build_materials(mode: str) -> Dict[str, bpy.types.Material]:
    """Create or rebuild all botanical materials for pass `mode` in {'albedo', 'normal', 'orm'}."""
    mats: Dict[str, bpy.types.Material] = {}
    for name, spec in MAT_SPECS.items():
        mat = bpy.data.materials.get(name)
        if mat is None:
            mat = bpy.data.materials.new(name=name)
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()

        out = nt.nodes.new("ShaderNodeOutputMaterial")
        emis = nt.nodes.new("ShaderNodeEmission")
        emis.inputs["Strength"].default_value = 1.0
        nt.links.new(emis.outputs["Emission"], out.inputs["Surface"])

        tex_coord = nt.nodes.new("ShaderNodeTexCoord")
        uv_sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        nt.links.new(tex_coord.outputs["UV"], uv_sep.inputs["Vector"])

        noise = nt.nodes.new("ShaderNodeTexNoise")
        noise.inputs["Scale"].default_value = float(spec["noise_scale"])
        noise.inputs["Detail"].default_value = 5.0
        noise.inputs["Roughness"].default_value = 0.62
        nt.links.new(tex_coord.outputs["Object"], noise.inputs["Vector"])

        if mode == "albedo":
            # Blend base color A->B by UV.y gradient + organic noise (+ optional clover chevron or plantain ribs)
            mix_fac = nt.nodes.new("ShaderNodeMath")
            mix_fac.operation = "ADD"
            n_scale = nt.nodes.new("ShaderNodeMath")
            n_scale.operation = "MULTIPLY"
            n_scale.inputs[1].default_value = 0.55
            nt.links.new(noise.outputs["Fac"], n_scale.inputs[0])

            v_scale = nt.nodes.new("ShaderNodeMath")
            v_scale.operation = "MULTIPLY"
            v_scale.inputs[1].default_value = 0.65
            nt.links.new(uv_sep.outputs["Y"], v_scale.inputs[0])

            nt.links.new(n_scale.outputs["Value"], mix_fac.inputs[0])
            nt.links.new(v_scale.outputs["Value"], mix_fac.inputs[1])
            mix_fac.use_clamp = True

            # Optional pale V-chevron on clover leaflets using UV (u in [0..1], v in [0..1])
            final_fac = mix_fac.outputs["Value"]
            if spec.get("chevron"):
                # Chevron band around v ~ 0.42 + 0.25*abs(u-0.5)
                u_sub = nt.nodes.new("ShaderNodeMath")
                u_sub.operation = "SUBTRACT"
                u_sub.inputs[1].default_value = 0.5
                nt.links.new(uv_sep.outputs["X"], u_sub.inputs[0])
                u_abs = nt.nodes.new("ShaderNodeMath")
                u_abs.operation = "ABSOLUTE"
                nt.links.new(u_sub.outputs["Value"], u_abs.inputs[0])
                u_mul = nt.nodes.new("ShaderNodeMath")
                u_mul.operation = "MULTIPLY"
                u_mul.inputs[1].default_value = 0.38
                nt.links.new(u_abs.outputs["Value"], u_mul.inputs[0])
                v_shift = nt.nodes.new("ShaderNodeMath")
                v_shift.operation = "ADD"
                nt.links.new(uv_sep.outputs["Y"], v_shift.inputs[0])
                nt.links.new(u_mul.outputs["Value"], v_shift.inputs[1])
                d_band = nt.nodes.new("ShaderNodeMath")
                d_band.operation = "SUBTRACT"
                d_band.inputs[1].default_value = 0.58
                nt.links.new(v_shift.outputs["Value"], d_band.inputs[0])
                d_abs = nt.nodes.new("ShaderNodeMath")
                d_abs.operation = "ABSOLUTE"
                nt.links.new(d_band.outputs["Value"], d_abs.inputs[0])
                ramp = nt.nodes.new("ShaderNodeMapRange")
                ramp.inputs["From Min"].default_value = 0.0
                ramp.inputs["From Max"].default_value = 0.09
                ramp.inputs["To Min"].default_value = 0.85
                ramp.inputs["To Max"].default_value = 0.0
                ramp.clamp = True
                nt.links.new(d_abs.outputs["Value"], ramp.inputs["Value"])
                add_ch = nt.nodes.new("ShaderNodeMath")
                add_ch.operation = "MAXIMUM"
                nt.links.new(final_fac, add_ch.inputs[0])
                nt.links.new(ramp.outputs["Result"], add_ch.inputs[1])
                final_fac = add_ch.outputs["Value"]
            elif spec.get("ribbed"):
                # Parallel rib highlights on plantain leaves
                u_freq = nt.nodes.new("ShaderNodeMath")
                u_freq.operation = "MULTIPLY"
                u_freq.inputs[1].default_value = 31.4159
                nt.links.new(uv_sep.outputs["X"], u_freq.inputs[0])
                u_cos = nt.nodes.new("ShaderNodeMath")
                u_cos.operation = "COSINE"
                nt.links.new(u_freq.outputs["Value"], u_cos.inputs[0])
                rib = nt.nodes.new("ShaderNodeMapRange")
                rib.inputs["From Min"].default_value = -1.0
                rib.inputs["From Max"].default_value = 1.0
                rib.inputs["To Min"].default_value = -0.18
                rib.inputs["To Max"].default_value = 0.25
                nt.links.new(u_cos.outputs["Value"], rib.inputs["Value"])
                add_r = nt.nodes.new("ShaderNodeMath")
                add_r.operation = "ADD"
                add_r.use_clamp = True
                nt.links.new(final_fac, add_r.inputs[0])
                nt.links.new(rib.outputs["Result"], add_r.inputs[1])
                final_fac = add_r.outputs["Value"]

            elif spec.get("petal_veins"):
                # Delicate longitudinal silk veins + optional dark poppy basal blotch
                u_freq = nt.nodes.new("ShaderNodeMath")
                u_freq.operation = "MULTIPLY"
                u_freq.inputs[1].default_value = 37.699
                nt.links.new(uv_sep.outputs["X"], u_freq.inputs[0])
                u_cos = nt.nodes.new("ShaderNodeMath")
                u_cos.operation = "COSINE"
                nt.links.new(u_freq.outputs["Value"], u_cos.inputs[0])
                vein = nt.nodes.new("ShaderNodeMapRange")
                vein.inputs["From Min"].default_value = -1.0
                vein.inputs["From Max"].default_value = 1.0
                vein.inputs["To Min"].default_value = -0.10
                vein.inputs["To Max"].default_value = 0.12
                nt.links.new(u_cos.outputs["Value"], vein.inputs["Value"])
                base_grad = nt.nodes.new("ShaderNodeMapRange")
                base_grad.inputs["From Min"].default_value = 0.08 if spec.get("basal_blotch") else 0.0
                base_grad.inputs["From Max"].default_value = 0.34 if spec.get("basal_blotch") else 0.78
                base_grad.inputs["To Min"].default_value = 0.0
                base_grad.inputs["To Max"].default_value = 0.92
                base_grad.clamp = True
                nt.links.new(uv_sep.outputs["Y"], base_grad.inputs["Value"])
                add_pv = nt.nodes.new("ShaderNodeMath")
                add_pv.operation = "ADD"
                add_pv.use_clamp = True
                nt.links.new(base_grad.outputs["Result"], add_pv.inputs[0])
                nt.links.new(vein.outputs["Result"], add_pv.inputs[1])
                final_fac = add_pv.outputs["Value"]

            mix_col = nt.nodes.new("ShaderNodeMix")
            mix_col.data_type = "RGBA"
            mix_col.inputs["A"].default_value = (*spec["col_a"], 1.0)
            mix_col.inputs["B"].default_value = (*spec["col_b"], 1.0)
            nt.links.new(final_fac, mix_col.inputs["Factor"])
            nt.links.new(mix_col.outputs["Result"], emis.inputs["Color"])

        elif mode == "normal":
            # True 3D geometric smooth normal + micro-bump vein detail -> camera tangent space:
            # R = world N.x * 0.5 + 0.5 (right, +U)
            # G = world N.z * 0.5 + 0.5 (up along stem, +B)
            # B = max(-world N.y, 0.05) * 0.5 + 0.5 (toward orthographic camera, +N)
            geom = nt.nodes.new("ShaderNodeNewGeometry")
            bump = nt.nodes.new("ShaderNodeBump")
            bump.inputs["Strength"].default_value = float(spec["bump"])
            bump.inputs["Distance"].default_value = 0.015
            nt.links.new(geom.outputs["Normal"], bump.inputs["Normal"])

            if spec.get("ribbed") or spec.get("petal_veins"):
                u_freq = nt.nodes.new("ShaderNodeMath")
                u_freq.operation = "MULTIPLY"
                u_freq.inputs[1].default_value = 31.4159 if spec.get("ribbed") else 37.699
                nt.links.new(uv_sep.outputs["X"], u_freq.inputs[0])
                u_cos = nt.nodes.new("ShaderNodeMath")
                u_cos.operation = "COSINE"
                nt.links.new(u_freq.outputs["Value"], u_cos.inputs[0])
                nt.links.new(u_cos.outputs["Value"], bump.inputs["Height"])
            else:
                nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])

            # Flip backfacing normals so both sides of thin petals/leaves face the orthographic camera (+N_cam)
            flip_n = nt.nodes.new("ShaderNodeVectorMath")
            flip_n.operation = "SCALE"
            flip_n.inputs["Scale"].default_value = -1.0
            nt.links.new(bump.outputs["Normal"], flip_n.inputs[0])

            mix_bf = nt.nodes.new("ShaderNodeMix")
            mix_bf.data_type = "VECTOR"
            nt.links.new(geom.outputs["Backfacing"], mix_bf.inputs["Factor"])
            nt.links.new(bump.outputs["Normal"], mix_bf.inputs["A"])
            nt.links.new(flip_n.outputs["Vector"], mix_bf.inputs["B"])

            sep_n = nt.nodes.new("ShaderNodeSeparateXYZ")
            nt.links.new(mix_bf.outputs["Result"], sep_n.inputs["Vector"])

            # Map X -> R, Z -> G, -Y -> B, each *0.5 + 0.5
            def _enc(sock, sign=1.0):
                m = nt.nodes.new("ShaderNodeMath")
                m.operation = "MULTIPLY_ADD"
                m.inputs[1].default_value = 0.5 * sign
                m.inputs[2].default_value = 0.5
                m.use_clamp = True
                nt.links.new(sock, m.inputs[0])
                return m.outputs["Value"]

            comb = nt.nodes.new("ShaderNodeCombineColor")
            nt.links.new(_enc(sep_n.outputs["X"], 1.0), comb.inputs["Red"])
            nt.links.new(_enc(sep_n.outputs["Z"], 1.0), comb.inputs["Green"])
            nt.links.new(_enc(sep_n.outputs["Y"], -1.0), comb.inputs["Blue"])
            nt.links.new(comb.outputs["Color"], emis.inputs["Color"])

        elif mode == "orm":
            # R = raytraced Cycles Ambient Occlusion, G = Roughness (+ subtle micro-variation), B = SSS
            ao = nt.nodes.new("ShaderNodeAmbientOcclusion")
            ao.samples = 16
            ao.inputs["Distance"].default_value = 0.34

            ao_pow = nt.nodes.new("ShaderNodeMath")
            ao_pow.operation = "POWER"
            ao_pow.inputs[1].default_value = 1.35
            ao_pow.use_clamp = True
            nt.links.new(ao.outputs["AO"], ao_pow.inputs[0])

            # Map AO into [0.30..1.0] so crevices stay rich without turning jet black
            ao_map = nt.nodes.new("ShaderNodeMapRange")
            ao_map.inputs["From Min"].default_value = 0.0
            ao_map.inputs["From Max"].default_value = 1.0
            ao_map.inputs["To Min"].default_value = 0.30
            ao_map.inputs["To Max"].default_value = 1.0
            ao_map.clamp = True
            nt.links.new(ao_pow.outputs["Value"], ao_map.inputs["Value"])

            r_var = nt.nodes.new("ShaderNodeMapRange")
            r_var.inputs["From Min"].default_value = 0.0
            r_var.inputs["From Max"].default_value = 1.0
            base_r = float(spec["rough"])
            r_var.inputs["To Min"].default_value = max(0.18, base_r - 0.09)
            r_var.inputs["To Max"].default_value = min(0.95, base_r + 0.09)
            r_var.clamp = True
            nt.links.new(noise.outputs["Fac"], r_var.inputs["Value"])

            comb = nt.nodes.new("ShaderNodeCombineColor")
            nt.links.new(ao_map.outputs["Result"], comb.inputs["Red"])
            nt.links.new(r_var.outputs["Result"], comb.inputs["Green"])
            comb.inputs["Blue"].default_value = float(spec["sss"])
            nt.links.new(comb.outputs["Color"], emis.inputs["Color"])

        mats[name] = mat
    return mats


# ---------------------------------------------------------------------------
# 3D Botanical BMesh Primitives (Blender Z-up, camera looks along +Y)
# ---------------------------------------------------------------------------

def _frame(tangent: Vector, hint: Vector = Vector((0.0, -1.0, 0.0))) -> Tuple[Vector, Vector, Vector]:
    t = tangent.normalized()
    if abs(t.dot(hint)) > 0.92:
        hint = Vector((1.0, 0.0, 0.0))
    side = t.cross(hint).normalized()
    up = side.cross(t).normalized()
    return t, side, up


def _add_face(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    verts: Sequence[bmesh.types.BMVert],
    uvs: Sequence[Tuple[float, float]],
    mat_idx: int,
) -> None:
    try:
        f = bm.faces.new(verts)
    except ValueError:
        return
    f.material_index = mat_idx
    f.smooth = True
    for loop, uv in zip(f.loops, uvs):
        loop[uv_layer].uv = uv


def add_stem(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    pts: Sequence[Vector],
    r0: float,
    r1: float,
    sides: int = 6,
) -> None:
    rings: List[List[bmesh.types.BMVert]] = []
    n = len(pts)
    for i, p in enumerate(pts):
        t_val = i / max(n - 1, 1)
        tang = (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)])
        if tang.length < 1e-6:
            tang = Vector((0.0, 0.0, 1.0))
        _, s, u = _frame(tang)
        rad = r0 * (1.0 - t_val) + r1 * t_val
        ring = []
        for k in range(sides):
            ang = 2.0 * math.pi * k / sides
            ring.append(bm.verts.new(p + (s * math.cos(ang) + u * math.sin(ang)) * rad))
        rings.append(ring)
    for i in range(n - 1):
        v0, v1 = i / (n - 1), (i + 1) / (n - 1)
        for k in range(sides):
            kn = (k + 1) % sides
            _add_face(
                bm, uv_layer,
                (rings[i][k], rings[i][kn], rings[i + 1][kn], rings[i + 1][k]),
                ((k / sides, v0), ((k + 1) / sides, v0), ((k + 1) / sides, v1), (k / sides, v1)),
                mat_idx,
            )


def add_leaf_blade(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    origin: Vector,
    direction: Vector,
    normal_hint: Vector,
    length: float,
    width: float,
    *,
    arch: float = 0.16,
    v_fold: float = 0.18,
    segs_l: int = 8,
    taper_base: float = 0.20,
    tip_round: float = 0.0,
    serrate: float = 0.0,
    crinkle: float = 0.0,
) -> None:
    """Create a smooth 3D doubly-curved, cupped/V-folded botanical leaf or petal (5 verts across for zero faceting)."""
    fwd = direction.normalized()
    side = fwd.cross(normal_hint)
    if side.length < 1e-5:
        side = fwd.cross(Vector((0.0, 0.0, 1.0)))
    if side.length < 1e-5:
        side = Vector((1.0, 0.0, 0.0))
    side.normalize()
    up = side.cross(fwd).normalized()  # faces normal_hint hemisphere

    rows: List[List[bmesh.types.BMVert]] = []
    vs: List[float] = []
    cols = (-1.0, -0.5, 0.0, 0.5, 1.0)
    for i in range(segs_l + 1):
        t = i / segs_l
        if tip_round > 0.0:
            # Smooth obovate / spoon-shaped botanical petal or oval clover leaflet (zero corner kink!)
            base_w = math.pow(math.sin(math.pow(max(t, 1e-5), 0.62) * math.pi), 0.58)
            cap = math.sqrt(max(0.0, 1.0 - max(0.0, (t - 0.56) / 0.44) ** 2)) if t > 0.56 else 1.0
            env = base_w * (1.0 - tip_round * 0.25) + tip_round * 0.25 * math.sin(t * math.pi) * cap
            env = max(env, (1.0 - t) * taper_base * (1.0 - t)) if t < 0.25 else env
            if i == segs_l:
                env = 0.0
        else:
            env = math.pow(math.sin(t * math.pi), 0.78)
            env = max(env, (1.0 - t) * taper_base * (1.0 - t))
        if serrate > 0.0 and 0.14 < t < 0.92:
            env *= 1.0 + serrate * math.sin(t * math.pi * 8.0)
        hw = 0.5 * width * env
        bend = arch * length * (t * t)
        center = origin + fwd * (length * t) - up * bend
        row_v = []
        for s in cols:
            a_s = abs(s)
            # Smooth parabolic cup/V-fold across width + optional papery poppy crinkle
            cup_h = up * (v_fold * hw * (0.45 * a_s + 0.55 * a_s * a_s))
            if crinkle > 0.0:
                cup_h += up * (crinkle * hw * math.sin(s * 6.5 + t * 9.0) * math.sin(t * math.pi))
            row_v.append(bm.verts.new(center + side * (s * hw) + cup_h))
        rows.append(row_v)
        vs.append(t)

    u_vals = (0.0, 0.25, 0.5, 0.75, 1.0)
    for i in range(segs_l):
        v0, v1 = vs[i], vs[i + 1]
        for c in range(4):
            _add_face(
                bm, uv_layer,
                (rows[i][c], rows[i][c + 1], rows[i + 1][c + 1], rows[i + 1][c]),
                ((u_vals[c], v0), (u_vals[c + 1], v0), (u_vals[c + 1], v1), (u_vals[c], v1)),
                mat_idx,
            )


def add_dome(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    center: Vector,
    axis: Vector,
    radius: float,
    height: float,
    rings_n: int = 4,
    segs: int = 12,
) -> None:
    """Create a 3D domed pollen disk / calyx cup oriented along `axis`."""
    ax = axis.normalized()
    _, s, u = _frame(ax)
    ring_verts: List[List[bmesh.types.BMVert]] = []
    for r_i in range(rings_n):
        frac = r_i / rings_n
        rad = radius * math.cos(frac * math.pi * 0.48)
        h = height * math.sin(frac * math.pi * 0.5)
        ring = []
        for k in range(segs):
            a = 2.0 * math.pi * k / segs
            p = center + (s * math.cos(a) + u * math.sin(a)) * rad + ax * h
            ring.append(bm.verts.new(p))
        ring_verts.append(ring)
    apex = bm.verts.new(center + ax * height)
    for r_i in range(rings_n - 1):
        v0, v1 = r_i / rings_n, (r_i + 1) / rings_n
        for k in range(segs):
            kn = (k + 1) % segs
            _add_face(
                bm, uv_layer,
                (ring_verts[r_i][k], ring_verts[r_i][kn], ring_verts[r_i + 1][kn], ring_verts[r_i + 1][k]),
                ((k / segs, v0), ((k + 1) / segs, v0), ((k + 1) / segs, v1), (k / segs, v1)),
                mat_idx,
            )
    top = ring_verts[-1]
    for k in range(segs):
        kn = (k + 1) % segs
        _add_face(bm, uv_layer, (top[k], top[kn], apex), ((k / segs, 0.9), ((k + 1) / segs, 0.9), (0.5, 1.0)), mat_idx)


def add_blossom_daisy(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: Dict[str, int],
    center: Vector,
    face_dir: Vector,
    radius: float,
    rng: random.Random,
    *,
    petal_mat: str = "petal_daisy",
    disk_mat: str = "disk_daisy",
    petals: int = 16,
    petal_width_k: float = 0.24,
    cup_rad: float = 0.28,
    tip_round: float = 0.65,
    disk_r: float = 0.30,
) -> None:
    ax = face_dir.normalized()
    _, s, u = _frame(ax)
    # Green calyx cup behind the blossom
    add_dome(bm, uv_layer, mat_idx["calyx"], center - ax * (radius * 0.04), -ax, radius * disk_r * 1.15, radius * 0.24, 3, 10)
    # Domed pollen center
    add_dome(bm, uv_layer, mat_idx[disk_mat], center, ax, radius * disk_r, radius * 0.24, 4, 14)
    # Layered 3D petals around the disk
    rot0 = rng.uniform(0.0, 2.0 * math.pi)
    for i in range(petals):
        a = rot0 + 2.0 * math.pi * (i + rng.uniform(-0.12, 0.12)) / petals
        radial = s * math.cos(a) + u * math.sin(a)
        cup = cup_rad + rng.uniform(-0.10, 0.12)
        p_dir = (radial * math.cos(cup) + ax * math.sin(cup)).normalized()
        p_len = radius * rng.uniform(0.88, 1.05)
        p_w = radius * petal_width_k * rng.uniform(0.90, 1.10)
        p_orig = center + radial * (radius * disk_r * 0.68) + ax * (0.008 * (i % 2))
        add_leaf_blade(
            bm, uv_layer, mat_idx[petal_mat],
            p_orig, p_dir, ax, p_len, p_w,
            arch=rng.uniform(0.08, 0.22), v_fold=0.16, segs_l=8,
            taper_base=0.22, tip_round=tip_round,
            crinkle=0.18 if petal_mat == "petal_poppy" else 0.0,
        )


def _curve_pts(p0: Vector, p1: Vector, p2: Vector, n: int = 7) -> List[Vector]:
    out = []
    for i in range(n):
        t = i / (n - 1)
        mt = 1.0 - t
        out.append(p0 * (mt * mt) + p1 * (2.0 * mt * t) + p2 * (t * t))
    return out


# ---------------------------------------------------------------------------
# 8 Botanical Meadow Species Generators (each cell X in [col..col+1], Z in [row*2..row*2+2])
# ---------------------------------------------------------------------------

def build_cell_daisy(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 0: Wild Oxeye Daisy / Chamomile spray with basal foliage and 4 tilted 3D blooms."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    stems = [
        (Vector((ox + 0.52, -0.02, oz + 0.90)), Vector((ox + 0.48, -0.06, oz + 1.72)), Vector((-0.10, -0.92, 0.36)), 0.21, 16),
        (Vector((ox + 0.32,  0.03, oz + 0.72)), Vector((ox + 0.24, -0.03, oz + 1.38)), Vector((-0.45, -0.82, 0.35)), 0.17, 14),
        (Vector((ox + 0.70,  0.04, oz + 0.78)), Vector((ox + 0.76, -0.02, oz + 1.44)), Vector(( 0.42, -0.84, 0.34)), 0.18, 15),
        (Vector((ox + 0.44, -0.05, oz + 0.52)), Vector((ox + 0.58, -0.09, oz + 1.06)), Vector(( 0.18, -0.94, 0.26)), 0.15, 13),
    ]
    for p1, p2, face, rad, n_pet in stems:
        pts = _curve_pts(base + Vector((rng.uniform(-0.04, 0.04), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 8)
        add_stem(bm, uv, mi["stem_green"], pts, 0.017, 0.010, 6)
        add_blossom_daisy(bm, uv, mi, p2, face, rad, rng, petals=n_pet, petal_width_k=0.22, cup_rad=0.14)
        # Feathery lower/mid stem leaves
        for idx in (2, 4):
            side_sign = -1.0 if (idx % 2 == 0) else 1.0
            ldir = Vector((side_sign * rng.uniform(0.65, 0.95), rng.uniform(-0.25, 0.15), rng.uniform(0.35, 0.75)))
            add_leaf_blade(bm, uv, mi["leaf_meadow"], pts[idx], ldir, Vector((0.0, -1.0, 0.3)),
                           rng.uniform(0.24, 0.36), rng.uniform(0.08, 0.12), arch=0.28, v_fold=0.22, segs_l=5, serrate=0.24)
    # Basal leaf rosette anchored at soil
    for k in range(7):
        sx = -0.85 + 1.70 * (k / 6.0)
        ldir = Vector((sx, rng.uniform(-0.25, 0.20), rng.uniform(0.35, 0.85)))
        add_leaf_blade(bm, uv, mi["leaf_dark"] if k % 2 else mi["leaf_meadow"],
                       base + Vector((sx * 0.06, rng.uniform(-0.04, 0.04), 0.03)),
                       ldir, Vector((0.0, -1.0, 0.4)),
                       rng.uniform(0.30, 0.44), rng.uniform(0.09, 0.14), arch=0.32, v_fold=0.24, segs_l=5, serrate=0.28)


def build_cell_buttercup(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 1: Glossy Meadow Buttercup spray (5 cupped golden-satin blooms + palmately-lobed leaves)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    blooms = [
        (Vector((ox + 0.46, -0.02, oz + 0.95)), Vector((ox + 0.48, -0.06, oz + 1.74)), Vector((-0.05, -0.90, 0.42)), 0.165),
        (Vector((ox + 0.28,  0.02, oz + 0.80)), Vector((ox + 0.23, -0.04, oz + 1.48)), Vector((-0.38, -0.86, 0.34)), 0.150),
        (Vector((ox + 0.68,  0.03, oz + 0.84)), Vector((ox + 0.77, -0.02, oz + 1.50)), Vector(( 0.42, -0.84, 0.34)), 0.155),
        (Vector((ox + 0.56, -0.04, oz + 0.60)), Vector((ox + 0.64, -0.08, oz + 1.15)), Vector(( 0.20, -0.92, 0.32)), 0.135),
        (Vector((ox + 0.36, -0.04, oz + 0.55)), Vector((ox + 0.31, -0.08, oz + 1.02)), Vector((-0.24, -0.92, 0.30)), 0.130),
    ]
    for p1, p2, face, rad in blooms:
        pts = _curve_pts(base + Vector((rng.uniform(-0.04, 0.04), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 8)
        add_stem(bm, uv, mi["stem_green"], pts, 0.015, 0.009, 6)
        # Cupped 5-petal satin buttercup blossom
        add_blossom_daisy(
            bm, uv, mi, p2, face, rad, rng,
            petal_mat="petal_buttercup", disk_mat="disk_buttercup",
            petals=5, petal_width_k=0.72, cup_rad=0.46, tip_round=0.88, disk_r=0.25,
        )
    # Palmately lobed buttercup basal leaves (3-lobe fans; keep petiole Z strictly >= oz + 0.02)
    for k in range(6):
        cx = ox + 0.18 + 0.64 * (k / 5.0)
        cz = oz + rng.uniform(0.24, 0.62)
        petiole = _curve_pts(base + Vector((0.0, 0.0, 0.02)),
                             Vector(((base.x + cx) * 0.5, rng.uniform(-0.04, 0.04), oz + (cz - oz) * 0.55)),
                             Vector((cx, rng.uniform(-0.05, 0.04), cz)), 5)
        add_stem(bm, uv, mi["stem_green"], petiole, 0.012, 0.008, 5)
        leaf_orig = petiole[-1]
        for lobe_a in (-0.65, 0.0, 0.65):
            ldir = Vector((math.sin(lobe_a + (cx - ox - 0.5)), rng.uniform(-0.22, 0.12), math.cos(lobe_a) * 0.85))
            add_leaf_blade(bm, uv, mi["leaf_dark"], leaf_orig, ldir, Vector((0.0, -1.0, 0.35)),
                           rng.uniform(0.17, 0.24), rng.uniform(0.10, 0.14), arch=0.20, v_fold=0.22, segs_l=6, serrate=0.16)


def add_clover_leaf(bm, uv, mi, origin: Vector, dir_v: Vector, scale: float, rng: random.Random) -> None:
    """Create a realistic smooth 3-leaflet oval trifoliate clover leaf with pale V-chevron."""
    ax = dir_v.normalized()
    _, s, u = _frame(ax, Vector((0.0, -1.0, 0.2)))
    for ang in (-1.15, 0.0, 1.15):
        ldir = (ax * math.cos(ang) + s * math.sin(ang) + u * 0.15).normalized()
        add_leaf_blade(
            bm, uv, mi["leaf_clover"],
            origin, ldir, Vector((0.0, -1.0, 0.35)),
            scale * rng.uniform(0.92, 1.08), scale * 0.78,
            arch=0.12, v_fold=0.18, segs_l=8, taper_base=0.16, tip_round=0.95,
        )


def add_clover_head(bm, uv, mi, center: Vector, axis: Vector, radius: float, mat_name: str, rng: random.Random) -> None:
    """Create a plump rounded 3D ovoid clover flower head from ~46 soft rounded tubular florets."""
    ax = axis.normalized()
    _, s, u = _frame(ax)
    # Calyx cup + solid floral core so head reads plump and botanical (never a spiky star!)
    add_dome(bm, uv, mi["calyx"], center - ax * (radius * 0.18), -ax, radius * 0.72, radius * 0.32, 3, 12)
    add_dome(bm, uv, mi[mat_name], center - ax * (radius * 0.10), ax, radius * 0.68, radius * 0.82, 4, 12)
    golden = 2.39996323
    for i in range(46):
        f = (i + 0.5) / 46.0
        elev = math.asin(min(1.0, max(-0.20, -0.20 + 1.18 * f)))
        az = i * golden + rng.uniform(-0.14, 0.14)
        r_dir = (s * math.cos(az) + u * math.sin(az)) * math.cos(elev) + ax * math.sin(elev)
        f_orig = center + r_dir * (radius * 0.38) + ax * (radius * 0.14 * f)
        add_leaf_blade(
            bm, uv, mi[mat_name],
            f_orig, r_dir, Vector((0.0, -1.0, 0.25)),
            radius * rng.uniform(0.50, 0.68), radius * 0.34,
            arch=0.10, v_fold=0.22, segs_l=5, taper_base=0.35, tip_round=0.92,
        )


def build_cell_clover(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 2: Red Clover & Meadow Knapweed clump (broad trifoliate leaves + 3 mauve 3D flower heads)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    heads = [
        (Vector((ox + 0.52, -0.02, oz + 0.90)), Vector((ox + 0.50, -0.05, oz + 1.66)), Vector(( 0.02, -0.32, 0.94)), 0.155),
        (Vector((ox + 0.30,  0.02, oz + 0.76)), Vector((ox + 0.24, -0.03, oz + 1.38)), Vector((-0.26, -0.35, 0.90)), 0.135),
        (Vector((ox + 0.70,  0.03, oz + 0.80)), Vector((ox + 0.76, -0.02, oz + 1.42)), Vector(( 0.28, -0.30, 0.91)), 0.140),
    ]
    for p1, p2, ax, rad in heads:
        pts = _curve_pts(base + Vector((rng.uniform(-0.04, 0.04), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 7)
        add_stem(bm, uv, mi["stem_green"], pts, 0.018, 0.012, 6)
        add_clover_head(bm, uv, mi, p2, ax, rad, "floret_clover", rng)
        # Pair of collar leaflets right beneath each clover head
        add_clover_leaf(bm, uv, mi, pts[-2], Vector((ax.x * 0.8, -0.3, 0.65)), 0.15, rng)
    # Lush lower trifoliate clover foliage (petiole midpoints properly offset by oz!)
    for k in range(7):
        px = ox + 0.18 + 0.64 * (k / 6.0)
        pz = oz + rng.uniform(0.28, 0.94)
        pet = _curve_pts(base + Vector((0.0, 0.0, 0.02)),
                         Vector(((base.x + px) * 0.5, rng.uniform(-0.04, 0.04), oz + (pz - oz) * 0.52)),
                         Vector((px, rng.uniform(-0.06, 0.04), pz)), 5)
        add_stem(bm, uv, mi["stem_green"], pet, 0.014, 0.009, 5)
        add_clover_leaf(bm, uv, mi, pet[-1], Vector(((px - ox - 0.5) * 0.8, -0.22, 0.75)), rng.uniform(0.15, 0.21), rng)


def build_cell_cornflower(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 3: Wild Cornflower / Field Chicory (dusty slate-blue ragged starry blooms + slender sage foliage)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    blooms = [
        (Vector((ox + 0.50, -0.01, oz + 0.96)), Vector((ox + 0.52, -0.05, oz + 1.76)), Vector(( 0.06, -0.88, 0.45)), 0.195),
        (Vector((ox + 0.30,  0.02, oz + 0.78)), Vector((ox + 0.24, -0.03, oz + 1.46)), Vector((-0.38, -0.84, 0.38)), 0.165),
        (Vector((ox + 0.70,  0.03, oz + 0.82)), Vector((ox + 0.76, -0.02, oz + 1.48)), Vector(( 0.36, -0.84, 0.40)), 0.170),
        (Vector((ox + 0.44, -0.04, oz + 0.56)), Vector((ox + 0.42, -0.08, oz + 1.12)), Vector((-0.14, -0.92, 0.36)), 0.145),
    ]
    for p1, p2, face, rad in blooms:
        pts = _curve_pts(base + Vector((rng.uniform(-0.03, 0.03), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 8)
        add_stem(bm, uv, mi["stem_sage"], pts, 0.016, 0.010, 6)
        add_blossom_daisy(
            bm, uv, mi, p2, face, rad, rng,
            petal_mat="petal_cornflower", disk_mat="disk_cornflower",
            petals=11, petal_width_k=0.34, cup_rad=0.36, tip_round=0.45, disk_r=0.28,
        )
        for idx in (2, 4, 5):
            side = -1.0 if (idx % 2 == 0) else 1.0
            ldir = Vector((side * rng.uniform(0.45, 0.80), rng.uniform(-0.20, 0.15), rng.uniform(0.55, 0.90)))
            add_leaf_blade(bm, uv, mi["stem_sage"], pts[idx], ldir, Vector((0.0, -1.0, 0.25)),
                           rng.uniform(0.24, 0.36), rng.uniform(0.055, 0.085), arch=0.20, v_fold=0.22, segs_l=4)


def build_cell_poppy(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 4: Wild Field Red Poppy (2 crumpled crimson cupped blooms + dark heart + nodding hairy bud)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    # Main high crimson bloom (¾ open)
    p_main = _curve_pts(base, Vector((ox + 0.44, -0.02, oz + 0.95)), Vector((ox + 0.54, -0.06, oz + 1.68)), 9)
    add_stem(bm, uv, mi["stem_green"], p_main, 0.018, 0.011, 6)
    add_blossom_daisy(
        bm, uv, mi, p_main[-1], Vector((0.12, -0.84, 0.52)), 0.24, rng,
        petal_mat="petal_poppy", disk_mat="disk_poppy",
        petals=5, petal_width_k=0.92, cup_rad=0.58, tip_round=0.92, disk_r=0.28,
    )
    # Second side-tilted crimson bloom
    p_side = _curve_pts(base + Vector((-0.03, 0.02, 0.0)), Vector((ox + 0.26, 0.02, oz + 0.72)),
                        Vector((ox + 0.25, -0.03, oz + 1.32)), 8)
    add_stem(bm, uv, mi["stem_green"], p_side, 0.016, 0.010, 6)
    add_blossom_daisy(
        bm, uv, mi, p_side[-1], Vector((-0.44, -0.78, 0.44)), 0.20, rng,
        petal_mat="petal_poppy", disk_mat="disk_poppy",
        petals=4, petal_width_k=0.96, cup_rad=0.62, tip_round=0.92, disk_r=0.26,
    )
    # Characteristic hooked nodding green bud!
    p_bud = _curve_pts(base + Vector((0.03, 0.01, 0.0)), Vector((ox + 0.72, 0.02, oz + 1.24)),
                       Vector((ox + 0.78, -0.02, oz + 1.18)), 9)
    add_stem(bm, uv, mi["stem_green"], p_bud, 0.014, 0.009, 6)
    add_dome(bm, uv, mi["calyx"], p_bud[-1], Vector((0.35, -0.2, -0.92)), 0.055, 0.12, 4, 10)
    add_dome(bm, uv, mi["calyx"], p_bud[-1], Vector((-0.35, 0.2, 0.92)), 0.055, 0.04, 2, 10)
    # Pinnatifid jagged basal poppy leaves
    for k in range(7):
        sx = -0.82 + 1.64 * (k / 6.0)
        ldir = Vector((sx, rng.uniform(-0.22, 0.18), rng.uniform(0.32, 0.85)))
        add_leaf_blade(bm, uv, mi["leaf_dark"] if k % 2 else mi["leaf_meadow"],
                       base + Vector((sx * 0.05, rng.uniform(-0.04, 0.04), 0.03)),
                       ldir, Vector((0.0, -1.0, 0.38)),
                       rng.uniform(0.34, 0.50), rng.uniform(0.11, 0.16), arch=0.34, v_fold=0.26, segs_l=6, serrate=0.34)


def build_cell_broadleaf(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 5: Broadleaf Clover & Ribwort Plantain ground forb tuft (lush non-grass meadow understory)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.02))
    # 7 arching ribbed lanceolate plantain leaves fanning gracefully within the cell bounds
    for k in range(7):
        sx = -0.80 + 1.60 * (k / 6.0)
        elev = 0.58 + 0.62 * (1.0 - abs(sx))
        ldir = Vector((sx * 0.72, rng.uniform(-0.22, 0.18), elev))
        add_leaf_blade(
            bm, uv, mi["leaf_plantain"],
            base + Vector((sx * 0.05, rng.uniform(-0.04, 0.04), 0.02)),
            ldir, Vector((0.0, -1.0, 0.45)),
            rng.uniform(0.46, 0.72), rng.uniform(0.13, 0.18),
            arch=0.34, v_fold=0.26, segs_l=8, taper_base=0.18,
        )
    # 7 dense lush trifoliate clover clusters intermixed across lower & mid height
    for k in range(7):
        px = ox + 0.20 + 0.60 * (k / 6.0) + rng.uniform(-0.03, 0.03)
        pz = oz + rng.uniform(0.28, 0.96)
        pet = _curve_pts(base, Vector(((base.x + px) * 0.5, rng.uniform(-0.05, 0.04), oz + (pz - oz) * 0.55)),
                         Vector((px, rng.uniform(-0.07, 0.04), pz)), 5)
        add_stem(bm, uv, mi["stem_green"], pet, 0.014, 0.009, 5)
        add_clover_leaf(bm, uv, mi, pet[-1], Vector(((px - ox - 0.5) * 0.60, -0.25, 0.78)), rng.uniform(0.17, 0.23), rng)
    # 2 modest small plump white clover heads peeking slightly above the broadleaf mat
    for px, pz in ((ox + 0.36, oz + 1.28), (ox + 0.64, oz + 1.18)):
        pts = _curve_pts(base, Vector(((base.x + px) * 0.5, -0.02, oz + (pz - oz) * 0.58)), Vector((px, -0.05, pz)), 6)
        add_stem(bm, uv, mi["stem_green"], pts, 0.013, 0.009, 5)
        add_clover_head(bm, uv, mi, pts[-1], Vector(((px - ox - 0.5) * 0.5, -0.25, 0.92)), 0.105, "floret_white_clover", rng)


def build_cell_yarrow(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 6: Wild Yarrow / White Meadow Umbel (feathery foliage + 3 flat-domed creamy floret umbels)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.0))
    umbels = [
        (Vector((ox + 0.50, -0.01, oz + 0.96)), Vector((ox + 0.50, -0.05, oz + 1.72)), 0.24, 22),
        (Vector((ox + 0.30,  0.02, oz + 0.78)), Vector((ox + 0.25, -0.03, oz + 1.44)), 0.19, 16),
        (Vector((ox + 0.70,  0.03, oz + 0.80)), Vector((ox + 0.75, -0.02, oz + 1.48)), 0.19, 16),
    ]
    for p1, p2, span, n_fl in umbels:
        pts = _curve_pts(base + Vector((rng.uniform(-0.04, 0.04), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 8)
        add_stem(bm, uv, mi["stem_green"], pts, 0.018, 0.012, 6)
        # Flat-domed umbel cluster made of tiny branched pedicels + creamy multi-petal florets
        for i in range(n_fl):
            f = (i + 0.5) / n_fl
            rad = span * math.sqrt(f)
            ang = i * 2.39996323
            dx = math.cos(ang) * rad
            dy = math.sin(ang) * rad * 0.35 - 0.02
            dz = 0.08 * (1.0 - (rad / max(span, 1e-4)) ** 2) + rng.uniform(-0.018, 0.022)
            fl_pos = p2 + Vector((dx, dy, dz))
            add_stem(bm, uv, mi["stem_green"], [p2 - Vector((0.0, 0.0, 0.11)), fl_pos], 0.008, 0.005, 4)
            add_blossom_daisy(
                bm, uv, mi, fl_pos, Vector((dx * 0.8, -0.82, 0.55)),
                rng.uniform(0.052, 0.072), rng,
                petal_mat="floret_yarrow", disk_mat="disk_daisy",
                petals=5, petal_width_k=0.68, cup_rad=0.22, tip_round=0.85, disk_r=0.28,
            )
        # Feathery finely-divided yarrow leaves along stem
        for idx in (2, 4, 5):
            side = -1.0 if (idx % 2 == 0) else 1.0
            ldir = Vector((side * rng.uniform(0.60, 0.90), rng.uniform(-0.20, 0.15), rng.uniform(0.35, 0.70)))
            add_leaf_blade(bm, uv, mi["leaf_dark"], pts[idx], ldir, Vector((0.0, -1.0, 0.3)),
                           rng.uniform(0.26, 0.38), rng.uniform(0.11, 0.15), arch=0.26, v_fold=0.24, segs_l=6, serrate=0.40)


def build_cell_panicle(bm, uv, mi, ox: float, oz: float, rng: random.Random) -> None:
    """Cell 7: Tall Wild Meadow Grass Panicle / Seedhead (3 slender arching culms + airy feathery oat spikelets)."""
    base = Vector((ox + 0.50, 0.0, oz + 0.02))
    culms = [
        (Vector((ox + 0.46, -0.02, oz + 1.05)), Vector((ox + 0.56, -0.05, oz + 1.90)), 0.50, 30),
        (Vector((ox + 0.36,  0.02, oz + 0.92)), Vector((ox + 0.22, -0.02, oz + 1.62)), 0.45, 22),
        (Vector((ox + 0.64,  0.03, oz + 0.96)), Vector((ox + 0.78, -0.02, oz + 1.66)), 0.45, 22),
    ]
    for p1, p2, pan_start, n_sp in culms:
        pts = _curve_pts(base + Vector((rng.uniform(-0.03, 0.03), rng.uniform(-0.02, 0.02), 0.0)), p1, p2, 12)
        add_stem(bm, uv, mi["culm_straw"], pts, 0.012, 0.005, 5)
        # Graceful narrow sheathing grass blades at lower culm
        for idx in (2, 4):
            side = -1.0 if idx == 2 else 1.0
            ldir = Vector((side * rng.uniform(0.45, 0.78), rng.uniform(-0.18, 0.15), rng.uniform(0.65, 0.95)))
            add_leaf_blade(bm, uv, mi["leaf_meadow"], pts[idx], ldir, Vector((0.0, -1.0, 0.25)),
                           rng.uniform(0.36, 0.52), rng.uniform(0.042, 0.058), arch=0.38, v_fold=0.22, segs_l=6)
        # Delicate airy wild-oat / fescue branching spikelets along upper half
        for k in range(n_sp):
            frac = k / max(n_sp - 1, 1)
            t = pan_start + (1.0 - pan_start) * frac
            fi = t * (len(pts) - 1)
            i0 = min(int(fi), len(pts) - 2)
            pos = pts[i0].lerp(pts[i0 + 1], fi - i0)
            tang = (pts[i0 + 1] - pts[i0]).normalized()
            side_sign = -1.0 if (k % 2 == 0) else 1.0
            branch_len = (0.14 * (1.0 - 0.76 * frac) + 0.025) * rng.uniform(0.70, 1.25)
            b_dir = (tang * 0.82 + Vector((side_sign * 0.68, rng.uniform(-0.24, 0.24), -0.10 * frac))).normalized()
            tip = pos + b_dir * branch_len
            add_stem(bm, uv, mi["culm_straw"], [pos, tip], 0.0045, 0.0028, 4)
            # Slender lance-shaped papery golden-olive glumes nodding gracefully
            for sub in (0.58, 1.0):
                sp_pos = pos.lerp(tip, sub)
                sp_dir = (b_dir * 0.65 + Vector((side_sign * 0.28, -0.15, -0.58))).normalized()
                add_leaf_blade(
                    bm, uv, mi["panicle_seed"],
                    sp_pos, sp_dir, Vector((0.0, -1.0, 0.2)),
                    rng.uniform(0.082, 0.125), rng.uniform(0.024, 0.036),
                    arch=0.14, v_fold=0.35, segs_l=4, taper_base=0.22,
                )


def build_scene(res: int, samples: int) -> Tuple[bpy.types.Object, List[str]]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 2
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 0
    scene.cycles.transmission_bounces = 0
    scene.cycles.transparent_max_bounces = 4
    scene.render.resolution_x = res
    scene.render.resolution_y = res
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.filter_size = 1.1
    scene.view_settings.view_transform = "Raw"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0
    scene.view_settings.gamma = 1.0

    # Build orthographic camera covering X in [0..4], Z in [0..4] (4 cols x 2 rows, each cell 1.0 x 2.0)
    cam_data = bpy.data.cameras.new("AtlasCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = 4.0
    cam_data.clip_start = 0.1
    cam_data.clip_end = 20.0
    cam_obj = bpy.data.objects.new("AtlasCam", cam_data)
    scene.collection.objects.link(cam_obj)
    cam_obj.location = (2.0, -4.0, 2.0)
    cam_obj.rotation_euler = Euler((math.radians(90.0), 0.0, 0.0), "XYZ")
    scene.camera = cam_obj

    # Build combined bmesh for all 8 cells
    mat_names = list(MAT_SPECS.keys())
    mi = {name: idx for idx, name in enumerate(mat_names)}
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.new("UVMap")

    # Top row in rendered image is Z in [2..4] (Row 0 in DDS/PNG, cells 0..3);
    # Bottom row in rendered image is Z in [0..2] (Row 1 in DDS/PNG, cells 4..7).
    builders = [
        (0, 1, build_cell_daisy, 101),
        (1, 1, build_cell_buttercup, 202),
        (2, 1, build_cell_clover, 303),
        (3, 1, build_cell_cornflower, 404),
        (0, 0, build_cell_poppy, 505),
        (1, 0, build_cell_broadleaf, 606),
        (2, 0, build_cell_yarrow, 707),
        (3, 0, build_cell_panicle, 808),
    ]
    for col, z_row, fn, seed in builders:
        v_start = len(bm.verts)
        ox, oz = float(col), float(z_row * 2)
        fn(bm, uv_layer, mi, ox, oz, random.Random(seed))
        bm.verts.ensure_lookup_table()
        # Strictly enforce per-cell safe margins so no leaf or stem ever leaks across atlas cell seams
        for v in bm.verts[v_start:]:
            v.co.x = min(max(v.co.x, ox + 0.030), ox + 0.970)
            v.co.z = min(max(v.co.z, oz + 0.015), oz + 1.970)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("MeadowFloraAtlas")
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new("MeadowFloraAtlas", mesh)
    scene.collection.objects.link(obj)

    mats = build_materials("albedo")
    for name in mat_names:
        mesh.materials.append(mats[name])

    return obj, mat_names


def render_pass_exr(out_path: Path, samples: int) -> np.ndarray:
    scene = bpy.context.scene
    scene.cycles.samples = samples
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "32"
    scene.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)

    img = bpy.data.images.load(str(out_path), check_existing=False)
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    bpy.data.images.remove(img)
    # Blender image pixels are bottom-to-top; flip vertically so row 0 is top (Z=4, Vulkan/PNG row 0)
    arr = buf.reshape(h, w, 4)[::-1].copy()
    return arr


def dilate_by_alpha(rgb: np.ndarray, alpha: np.ndarray, cutoff: float = 0.35, passes: int = 36) -> np.ndarray:
    """Pure-NumPy morphological RGB dilation into transparent texels (zero scipy dependency)."""
    out = rgb.copy()
    filled = alpha >= cutoff
    if not filled.any() or filled.all():
        return out
    for _ in range(passes):
        if filled.all():
            break
        acc = np.zeros_like(out)
        cnt = np.zeros(alpha.shape, dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, 1), (-1, 1), (1, -1)):
            s_fill = np.roll(np.roll(filled, dy, axis=0), dx, axis=1)
            s_rgb = np.roll(np.roll(out, dy, axis=0), dx, axis=1)
            w = s_fill.astype(np.float32)
            acc += s_rgb * w[..., None]
            cnt += w
        grow = (~filled) & (cnt > 0.0)
        if not grow.any():
            break
        out[grow] = acc[grow] / cnt[grow][..., None]
        filled[grow] = True
    return out


def write_cutout_dds_numpy(path: Path, rgba: np.ndarray, cutoff: float = 0.5, cov_loss: float = 0.14) -> None:
    """Smooth anti-aliased BC3 cutout DDS mip chain with gentle coverage preservation (never fuses airy stems/panicles)."""
    import struct
    from character_tool.body.dds import bc3, blocks, quantize

    img = np.asarray(rgba, dtype=np.float64).copy()
    size = img.shape[0]
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels]
    header += [0] * 11
    header += [32, 4, int.from_bytes(b"DXT5", "little"), 0, 0, 0, 0, 0]
    header += [0x401008, 0, 0, 0, 0]
    target = float((img[..., 3] >= cutoff).mean())

    with path.open("wb") as output:
        output.write(b"DDS " + struct.pack("<31I", *header))
        for level in range(levels):
            img[..., :3] = dilate_by_alpha(img[..., :3].astype(np.float32), img[..., 3].astype(np.float32),
                                           cutoff=0.25, passes=max(4, 20 >> min(level, 3)))
            output.write(bc3(blocks(quantize(img))).tobytes())
            if level + 1 == levels:
                break
            h, w, ch = img.shape
            img = img.reshape(h // 2, 2, w // 2, 2, ch).mean(axis=(1, 3))
            a = img[..., 3]
            cov = float((a >= cutoff).mean())
            if cov + 1e-12 < target - cov_loss and cov > 0.0:
                # Gently boost smooth alpha (capped at 1.25x) so stems stay visible at distance without fusing airy panicles
                gain = min(1.25, math.sqrt(target / max(cov, 1e-4)))
                img[..., 3] = np.clip(a * gain, 0.0, 1.0)


def linear_to_srgb_u8(arr: np.ndarray) -> np.ndarray:
    x = np.clip(arr, 0.0, 1.0)
    s = np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-8), 1.0 / 2.4) - 0.055)
    return np.rint(np.clip(s, 0.0, 1.0) * 255.0).astype(np.uint8)


def save_png(path: Path, rgba_u8: np.ndarray) -> None:
    h, w, c = rgba_u8.shape
    img = bpy.data.images.new("tmp_png", width=w, height=h, alpha=(c == 4))
    arr = rgba_u8.astype(np.float32) / 255.0
    if c == 3:
        arr = np.concatenate([arr, np.ones((h, w, 1), dtype=np.float32)], axis=2)
    # Flip back to Blender bottom-up before saving
    img.pixels.foreach_set(arr[::-1].reshape(-1))
    img.filepath_raw = str(path)
    img.file_format = "PNG"
    img.save()
    bpy.data.images.remove(img)


def main() -> None:
    args = _parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    from character_tool.body.dds import write_dds

    obj, _ = build_scene(args.res, args.samples)
    print(f"[flora-atlas] Built 8 3D species: {len(obj.data.vertices)} verts, {len(obj.data.polygons)} faces")

    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        if args.keep_exr:
            tmp_dir = args.out_dir

        # Pass 1: Albedo + Alpha
        build_materials("albedo")
        albedo_exr = render_pass_exr(tmp_dir / "albedo.exr", max(args.samples, 16))

        # Pass 2: 3D Tangent-Space Normal
        build_materials("normal")
        normal_exr = render_pass_exr(tmp_dir / "normal.exr", max(args.samples, 12))

        # Pass 3: Cycles Raytraced AO + Roughness + SSS
        build_materials("orm")
        orm_exr = render_pass_exr(tmp_dir / "orm.exr", max(args.samples * 2, 24))

    alpha = np.clip(albedo_exr[..., 3], 0.0, 1.0)
    # Unpremultiply anti-aliased edge RGB safely before dilation
    safe_a = np.where(alpha > 0.05, alpha, 1.0)[..., None]
    albedo_rgb = np.clip(albedo_exr[..., :3] / safe_a, 0.0, 1.0)
    normal_rgb = np.clip(normal_exr[..., :3] / safe_a, 0.0, 1.0)
    orm_rgb = np.clip(orm_exr[..., :3] / safe_a, 0.0, 1.0)

    # Re-normalize decoded normal vectors so anti-aliased edges stay unit-length
    n_vec = normal_rgb * 2.0 - 1.0
    n_vec[..., 2] = np.maximum(n_vec[..., 2], 0.12)
    n_len = np.maximum(np.linalg.norm(n_vec, axis=2, keepdims=True), 1e-6)
    normal_rgb = np.clip((n_vec / n_len) * 0.5 + 0.5, 0.0, 1.0)

    # Dilate foreground RGB/normal/ORM into transparent background (eliminates dark halo at mip seams!)
    albedo_dil = dilate_by_alpha(albedo_rgb, alpha, cutoff=0.35)
    normal_dil = dilate_by_alpha(normal_rgb, alpha, cutoff=0.35)
    orm_dil = dilate_by_alpha(orm_rgb, alpha, cutoff=0.35)

    albedo_rgba = np.concatenate([albedo_dil, alpha[..., None]], axis=2).astype(np.float32)

    # Write DDS maps for OpenGothic (loaded via Resources::loadOptionalLinearTexture -> TextureKind::Orm)
    # albedo.dds: DXT5 with coverage-preserving cutout mip chain (linear RGB + binary cutout alpha)
    write_cutout_dds_numpy(args.out_dir / "albedo.dds", albedo_rgba)
    # normal.dds: DXT1 linear RGB (nx, ny_up, nz_front in [0..1])
    write_dds(args.out_dir / "normal.dds", normal_dil.astype(np.float32), normal=False, linear_alpha=False)
    # orm.dds: DXT1 linear RGB (R=AO, G=Roughness, B=SSS)
    write_dds(args.out_dir / "orm.dds", orm_dil.astype(np.float32), normal=False, linear_alpha=False)

    # Save visual inspection PNG previews
    bg = np.array([0.08, 0.10, 0.07], dtype=np.float32)[None, None, :]
    comp = albedo_dil * alpha[..., None] + bg * (1.0 - alpha[..., None])
    save_png(args.out_dir / "preview_sheet.png", linear_to_srgb_u8(comp))
    save_png(args.out_dir / "preview_normal.png", np.rint(normal_dil * 255.0).astype(np.uint8))
    save_png(args.out_dir / "preview_orm.png", np.rint(orm_dil * 255.0).astype(np.uint8))

    cov = float((alpha >= 0.5).mean())
    print(f"[flora-atlas] Done -> {args.out_dir} (alpha coverage={cov*100:.1f}%, "
          f"albedo={(args.out_dir/'albedo.dds').stat().st_size//1024}KB, "
          f"normal={(args.out_dir/'normal.dds').stat().st_size//1024}KB, "
          f"orm={(args.out_dir/'orm.dds').stat().st_size//1024}KB)")


if __name__ == "__main__":
    main()
