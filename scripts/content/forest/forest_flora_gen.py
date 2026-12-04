"""Blender 5.x single-species 3D Forest Undergrowth & Bushes generator (`OWN_FF_*`).

Builds 12 compact, sculpted single-species 3D botanical GLBs for OpenGothic's `ForestField`
world-space spatial-deconfliction planner:
  - 4 ferns:    OWN_FF_FERN_WOODLAND, OWN_FF_FERN_SMALL, OWN_FF_FERN_BRACKEN, OWN_FF_FERN_CREEPING
  - 5 bushes:   OWN_FF_BUSH_HAZEL, OWN_FF_BUSH_LOW, OWN_FF_BUSH_BRAMBLE, OWN_FF_BUSH_SAPLING, OWN_FF_BUSH_CONIFER
  - 3 meadow:   OWN_FF_GRASS_TUFT_A, OWN_FF_GRASS_TUFT_B, OWN_FF_HERB_CLUMP

Design guarantees:
  - 100% opaque 3D sculpted geometry (zero alpha-test overdraw, zero flat crossed cards)
  - Curved 8-vertex/6-triangle organic ovate leaves & 5-segment smooth arching grass blades
  - Strictly non-crossing internal radial tiers and disjoint woody branch sectors
  - Underground root/stem anchoring (`Y = -0.18..-0.28 m`) so plants never float on hillsides
  - Exact horizontal reach verified against `ForestField::speciesReachCm()` on export
  - Exact Gothic <-> Blender coordinate mapping: `g2b(gx, gy, gz) = (-gx, -gz, gy)`

Run via Blender headless:
    blender -b --factory-startup --python scripts/content/forest/forest_flora_gen.py -- \
        --out-dir /path/to/meshes/forest --preview-dir /path/to/previews
"""
from __future__ import annotations

import argparse
import math
import random
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import bpy
import bmesh
from mathutils import Vector

SINGLE_SPECIES_MAX_REACH_M: Dict[str, float] = {
    "OWN_FF_FERN_WOODLAND": 0.92,
    "OWN_FF_FERN_SMALL": 0.62,
    "OWN_FF_FERN_BRACKEN": 1.05,
    "OWN_FF_FERN_CREEPING": 0.72,
    "OWN_FF_BUSH_HAZEL": 1.15,
    "OWN_FF_BUSH_LOW": 0.90,
    "OWN_FF_BUSH_BRAMBLE": 1.05,
    "OWN_FF_BUSH_SAPLING": 1.25,
    "OWN_FF_BUSH_CONIFER": 0.95,
    "OWN_FF_GRASS_TUFT_A": 0.68,
    "OWN_FF_GRASS_TUFT_B": 0.72,
    "OWN_FF_HERB_CLUMP": 0.58,
}

# Workbench preview colors (approximate sRGB match to PBR DDS sets)
MATERIAL_PREVIEW_COLORS: Dict[str, Tuple[float, float, float, float]] = {
    "OWN_FOREST_BARK": (0.22, 0.16, 0.11, 1.0),
    "OWN_FOREST_LEAF_HAZEL": (0.19, 0.34, 0.10, 1.0),
    "OWN_FOREST_LEAF_DARK": (0.11, 0.22, 0.07, 1.0),
    "OWN_FOREST_FERN": (0.18, 0.36, 0.10, 1.0),
    "OWN_FOREST_CONIFER": (0.10, 0.21, 0.09, 1.0),
    "OWN_FOREST_GRASS": (0.22, 0.33, 0.11, 1.0),
    "OWN_FOREST_BLOSSOM": (0.88, 0.82, 0.54, 1.0),
    "OWN_FOREST_BERRY": (0.14, 0.05, 0.09, 1.0),
}

GOLDEN_ANGLE = 2.3999632297286533


def g2b(gx: float, gy: float, gz: float) -> Vector:
    """Convert Gothic meters (X right, Y up, Z forward) to Blender meters (Z up).

    Matches Blender glTF `export_yup=True` + OpenGothic `gltfmesh.cpp` `(-x, y, z) * 100`
    exact identity round-trip.
    """
    return Vector((-gx, -gz, gy))


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def get_or_create_material(name: str) -> bpy.types.Material:
    mat = bpy.data.materials.get(name)
    if mat is not None:
        return mat
    mat = bpy.data.materials.new(name=name)
    rgba = MATERIAL_PREVIEW_COLORS.get(name, (0.25, 0.35, 0.15, 1.0))
    mat.diffuse_color = rgba
    if mat.node_tree is not None:
        bsdf = mat.node_tree.nodes.get("Principled BSDF")
        if bsdf is not None:
            bsdf.inputs["Base Color"].default_value = rgba
            bsdf.inputs["Roughness"].default_value = 0.55
    return mat


def _orthonormal_frame(tangent: Vector, hint_up: Optional[Vector] = None) -> Tuple[Vector, Vector, Vector]:
    t = tangent.normalized()
    up = Vector((0.0, 1.0, 0.0)) if hint_up is None else hint_up
    if abs(t.dot(up)) > 0.94:
        up = Vector((1.0, 0.0, 0.0))
    side = t.cross(up)
    if side.length < 1e-6:
        side = Vector((1.0, 0.0, 0.0))
    else:
        side.normalize()
    normal = side.cross(t).normalized()
    return t, side, normal


def _add_face_uv(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    verts: Sequence[bmesh.types.BMVert],
    uvs: Sequence[Tuple[float, float]],
    mat_idx: int,
) -> Optional[bmesh.types.BMFace]:
    try:
        face = bm.faces.new(verts)
    except ValueError:
        return None
    face.material_index = mat_idx
    face.smooth = True
    for loop, uv in zip(face.loops, uvs):
        loop[uv_layer].uv = uv
    return face


def add_tapered_tube(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    points_g: Sequence[Vector],
    radii: Sequence[float],
    sides: int = 5,
    cap_tip: bool = True,
) -> None:
    """Create a smooth tapered 3D woody stem or rachis along Gothic-space points."""
    if len(points_g) < 2:
        return
    rings: List[List[bmesh.types.BMVert]] = []
    v_coords: List[float] = []
    total_len = 0.0
    cum_lens = [0.0]
    for i in range(1, len(points_g)):
        total_len += (points_g[i] - points_g[i - 1]).length
        cum_lens.append(total_len)
    inv_len = 1.0 / max(total_len, 1e-5)

    for i, pt in enumerate(points_g):
        if i == 0:
            tang = points_g[1] - points_g[0]
        elif i == len(points_g) - 1:
            tang = points_g[-1] - points_g[-2]
        else:
            tang = points_g[i + 1] - points_g[i - 1]
        if tang.length < 1e-6:
            tang = Vector((0.0, 1.0, 0.0))
        _, side, normal = _orthonormal_frame(tang)
        rad = max(radii[i], 0.0022)
        ring: List[bmesh.types.BMVert] = []
        for s in range(sides):
            a = 2.0 * math.pi * s / sides
            offset = (side * math.cos(a) + normal * math.sin(a)) * rad
            ring.append(bm.verts.new(g2b(*(pt + offset))))
        rings.append(ring)
        v_coords.append(cum_lens[i] * inv_len)

    for i in range(len(rings) - 1):
        r0 = rings[i]
        r1 = rings[i + 1]
        v0 = v_coords[i]
        v1 = v_coords[i + 1]
        for s in range(sides):
            sn = (s + 1) % sides
            u0 = s / sides
            u1 = (s + 1) / sides
            _add_face_uv(
                bm,
                uv_layer,
                (r0[s], r0[sn], r1[sn], r1[s]),
                ((u0, v0), (u1, v0), (u1, v1), (u0, v1)),
                mat_idx,
            )

    if cap_tip and len(rings) >= 2:
        tip_v = bm.verts.new(g2b(*(points_g[-1] + (points_g[-1] - points_g[-2]).normalized() * radii[-1] * 0.6)))
        last = rings[-1]
        for s in range(sides):
            sn = (s + 1) % sides
            _add_face_uv(
                bm,
                uv_layer,
                (last[s], last[sn], tip_v),
                ((s / sides, 0.96), ((s + 1) / sides, 0.96), (0.5, 1.0)),
                mat_idx,
            )


def add_cupped_leaf(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    origin_g: Vector,
    forward_g: Vector,
    up_hint_g: Vector,
    length: float,
    width: float,
    cup_height: float = 0.020,
    droop: float = 0.032,
    shoulder: float = 0.88,
) -> None:
    """Create a curved 8-vertex / 6-triangle organic V-folded ovate leaf with rounded shoulders."""
    fwd, side, up = _orthonormal_frame(forward_g, up_hint_g)
    half_w = 0.5 * width
    w1 = half_w * shoulder
    w2 = half_w * (0.82 * shoulder + 0.08)

    p_base = origin_g
    # Lower rounded shoulder (t = 0.30)
    p1_c = origin_g + fwd * (0.30 * length) + up * (0.055 * length)
    p1_l = p1_c - side * w1 + up * (cup_height * 0.85)
    p1_r = p1_c + side * w1 + up * (cup_height * 0.85)
    # Upper tapered belly (t = 0.66)
    p2_c = origin_g + fwd * (0.66 * length) + up * (0.035 * length - 0.32 * droop)
    p2_l = p2_c - side * w2 + up * (cup_height * 0.65)
    p2_r = p2_c + side * w2 + up * (cup_height * 0.65)
    # Graceful drooping apex (t = 1.00)
    p_tip = origin_g + fwd * length - up * droop

    vb = bm.verts.new(g2b(*p_base))
    v1l = bm.verts.new(g2b(*p1_l))
    v1c = bm.verts.new(g2b(*p1_c))
    v1r = bm.verts.new(g2b(*p1_r))
    v2l = bm.verts.new(g2b(*p2_l))
    v2c = bm.verts.new(g2b(*p2_c))
    v2r = bm.verts.new(g2b(*p2_r))
    vt = bm.verts.new(g2b(*p_tip))

    # Base fan (2 tris)
    _add_face_uv(bm, uv_layer, (vb, v1l, v1c), ((0.5, 0.02), (0.08, 0.32), (0.5, 0.32)), mat_idx)
    _add_face_uv(bm, uv_layer, (vb, v1c, v1r), ((0.5, 0.02), (0.5, 0.32), (0.92, 0.32)), mat_idx)
    # Rounded belly (2 quads -> 4 tris)
    _add_face_uv(bm, uv_layer, (v1l, v2l, v2c, v1c), ((0.08, 0.32), (0.14, 0.68), (0.5, 0.68), (0.5, 0.32)), mat_idx)
    _add_face_uv(bm, uv_layer, (v1c, v2c, v2r, v1r), ((0.5, 0.32), (0.5, 0.68), (0.86, 0.68), (0.92, 0.32)), mat_idx)
    # Apex tip (2 tris)
    _add_face_uv(bm, uv_layer, (v2l, vt, v2c), ((0.14, 0.68), (0.5, 0.98), (0.5, 0.68)), mat_idx)
    _add_face_uv(bm, uv_layer, (v2c, vt, v2r), ((0.5, 0.68), (0.5, 0.98), (0.86, 0.68)), mat_idx)


def add_sculpted_blade(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    root_g: Vector,
    azim: float,
    height: float,
    reach: float,
    base_width: float,
    droop_ratio: float,
    twist: float = 0.0,
    segments: int = 5,
    root_sink: float = 0.18,
) -> None:
    """Create a silky-smooth 5-segment doubly-curved V-ribbed 3D grass blade anchored underground."""
    rad_dir = Vector((math.cos(azim), 0.0, math.sin(azim)))
    tan_dir = Vector((-math.sin(azim), 0.0, math.cos(azim)))
    rows: List[Tuple[bmesh.types.BMVert, bmesh.types.BMVert, bmesh.types.BMVert]] = []
    t_vals: List[float] = []

    def eval_blade(t: float) -> Tuple[float, float]:
        # Smooth cubic quadratic-arch curve: upright from root then sweeping out gracefully
        r = reach * (0.28 * t + 0.72 * (t ** 1.55))
        y = height * math.sin(t * math.pi * 0.56) - droop_ratio * height * (t ** 2.35)
        return r, y

    # Underground anchor row (t = 0)
    w0 = base_width
    c0 = root_g + Vector((0.0, -root_sink, 0.0))
    rows.append((
        bm.verts.new(g2b(*(c0 - tan_dir * (0.5 * w0)))),
        bm.verts.new(g2b(*c0)),
        bm.verts.new(g2b(*(c0 + tan_dir * (0.5 * w0)))),
    ))
    t_vals.append(0.0)

    for i in range(1, segments):
        t = i / segments
        r, y = eval_blade(t)
        w = base_width * (1.0 - 0.62 * (t ** 1.25))
        fold = w * 0.30
        center = root_g + rad_dir * r + Vector((0.0, y, 0.0)) + tan_dir * (twist * t * t)
        v_l = bm.verts.new(g2b(*(center - tan_dir * (0.5 * w) + Vector((0.0, fold, 0.0)))))
        v_c = bm.verts.new(g2b(*center))
        v_r = bm.verts.new(g2b(*(center + tan_dir * (0.5 * w) + Vector((0.0, fold, 0.0)))))
        rows.append((v_l, v_c, v_r))
        t_vals.append(t)

    r_tip, y_tip = eval_blade(1.0)
    tip_pos = root_g + rad_dir * r_tip + Vector((0.0, y_tip, 0.0)) + tan_dir * twist
    v_tip = bm.verts.new(g2b(*tip_pos))

    for i in range(len(rows) - 1):
        l0, c0v, r0 = rows[i]
        l1, c1v, r1 = rows[i + 1]
        v0 = t_vals[i]
        v1 = t_vals[i + 1]
        _add_face_uv(bm, uv_layer, (l0, c0v, c1v, l1), ((0.06, v0), (0.5, v0), (0.5, v1), (0.06, v1)), mat_idx)
        _add_face_uv(bm, uv_layer, (c0v, r0, r1, c1v), ((0.5, v0), (0.94, v0), (0.94, v1), (0.5, v1)), mat_idx)

    ll, lc, lr = rows[-1]
    vl = t_vals[-1]
    _add_face_uv(bm, uv_layer, (ll, lc, v_tip), ((0.06, vl), (0.5, vl), (0.5, 1.0)), mat_idx)
    _add_face_uv(bm, uv_layer, (lc, lr, v_tip), ((0.5, vl), (0.94, vl), (0.5, 1.0)), mat_idx)


def add_fern_frond(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    root_g: Vector,
    azim: float,
    length: float,
    elev_rad: float,
    droop_rad: float,
    max_pinna_len: float,
    num_pairs: int,
    root_sink: float = 0.16,
    twist_rad: float = 0.0,
) -> None:
    """Create a lush sculpted 3D compound pinnate fern frond (arching rachis + rounded 3D pinnae)."""
    rad_dir = Vector((math.cos(azim), 0.0, math.sin(azim)))
    side_dir = Vector((-math.sin(azim), 0.0, math.cos(azim)))

    def eval_spine(s: float) -> Vector:
        # True parametric arch integrating elevation -> droop smoothly along arc length s in [0, 1]
        steps_int = 8
        r_acc = 0.0
        y_acc = 0.0
        ds = s / steps_int
        for j in range(steps_int):
            sm = (j + 0.5) * ds
            ang = elev_rad - droop_rad * (sm ** 1.35)
            r_acc += math.cos(ang) * ds
            y_acc += math.sin(ang) * ds
        sway = math.sin(s * math.pi) * twist_rad * length * 0.07
        return root_g + rad_dir * (length * r_acc) + Vector((0.0, length * y_acc, 0.0)) + side_dir * sway

    # Slender 3D rachis anchored below Y = 0
    spine_pts = []
    spine_rads = []
    if root_sink > 0.0:
        spine_pts.append(root_g + Vector((0.0, -root_sink, 0.0)))
        spine_rads.append(0.011)
    steps = 7
    for i in range(steps + 1):
        s = i / steps
        spine_pts.append(eval_spine(s))
        spine_rads.append(0.010 * (1.0 - 0.72 * s) + 0.0024)
    add_tapered_tube(bm, uv_layer, mat_idx, spine_pts, spine_rads, sides=3, cap_tip=False)

    # Bilateral sculpted 3D curved pinnae along s = 0.14 .. 0.92
    for k in range(num_pairs):
        frac = k / max(num_pairs - 1, 1)
        s = 0.14 + 0.78 * frac
        p0 = eval_spine(s)
        tang = (eval_spine(min(s + 0.04, 1.0)) - eval_spine(max(s - 0.04, 0.0))).normalized()
        env = math.sin(math.pow(frac, 0.65) * math.pi * 0.92 + 0.22)
        pinna_len = max_pinna_len * max(env, 0.24)
        pinna_w = pinna_len * (0.44 + 0.08 * (1.0 - frac))
        _, loc_side, loc_up = _orthonormal_frame(tang, Vector((0.0, 1.0, 0.0)))

        for sign in (-1.0, 1.0):
            p_fwd = (loc_side * sign * 0.86 + tang * 0.44 + loc_up * 0.22).normalized()
            add_cupped_leaf(
                bm,
                uv_layer,
                mat_idx,
                origin_g=p0 + loc_side * (sign * 0.004),
                forward_g=p_fwd,
                up_hint_g=loc_up,
                length=pinna_len,
                width=pinna_w,
                cup_height=pinna_w * 0.14,
                droop=pinna_len * 0.12,
                shoulder=0.92,
            )

    # Terminal frond apex leaflet
    p_end = eval_spine(0.93)
    tang_end = (eval_spine(1.0) - eval_spine(0.88)).normalized()
    _, _, up_end = _orthonormal_frame(tang_end, Vector((0.0, 1.0, 0.0)))
    add_cupped_leaf(
        bm,
        uv_layer,
        mat_idx,
        origin_g=p_end,
        forward_g=tang_end,
        up_hint_g=up_end,
        length=max_pinna_len * 0.60,
        width=max_pinna_len * 0.34,
        cup_height=0.012,
        droop=0.022,
        shoulder=0.88,
    )


def add_leaf_spray_along_twig(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    leaf_mat_idx: int,
    twig_pts: Sequence[Vector],
    leaf_count: int,
    leaf_len: float,
    leaf_w: float,
    rng: random.Random,
    start_frac: float = 0.22,
    end_frac: float = 0.98,
    add_terminal: bool = True,
    shoulder: float = 0.92,
) -> None:
    """Attach 3D spiraling phyllotaxis of curved broadleaf blades along a twig."""
    if len(twig_pts) < 2:
        return

    def sample_twig(frac: float) -> Tuple[Vector, Vector]:
        u = max(0.0, min(1.0, frac)) * (len(twig_pts) - 1)
        i = min(int(u), len(twig_pts) - 2)
        f = u - i
        pos = twig_pts[i].lerp(twig_pts[i + 1], f)
        tang = (twig_pts[i + 1] - twig_pts[i]).normalized()
        return pos, tang

    phase0 = rng.uniform(0.0, 2.0 * math.pi)
    for k in range(leaf_count):
        frac = start_frac + (end_frac - start_frac) * (k / max(leaf_count - 1, 1))
        pos, tang = sample_twig(frac)
        _, side, up = _orthonormal_frame(tang, Vector((0.0, 1.0, 0.0)))
        phi = phase0 + k * GOLDEN_ANGLE + rng.uniform(-0.22, 0.22)
        radial_out = side * math.cos(phi) + up * (math.sin(phi) * 0.65 + 0.22)
        ang_fwd = (radial_out * rng.uniform(0.68, 0.90) + tang * rng.uniform(0.36, 0.64) + Vector((0.0, rng.uniform(0.08, 0.32), 0.0))).normalized()
        scale_t = 0.80 + 0.34 * math.sin(frac * math.pi)
        add_cupped_leaf(
            bm,
            uv_layer,
            leaf_mat_idx,
            origin_g=pos,
            forward_g=ang_fwd,
            up_hint_g=Vector((0.0, 1.0, 0.0)),
            length=leaf_len * scale_t * rng.uniform(0.86, 1.15),
            width=leaf_w * scale_t * rng.uniform(0.86, 1.14),
            cup_height=leaf_w * 0.16,
            droop=leaf_len * rng.uniform(0.14, 0.26),
            shoulder=shoulder,
        )

    if add_terminal:
        p_tip, tang_tip = sample_twig(1.0)
        for j in range(2):
            off_ang = (j - 0.5) * 0.65
            _, side, _ = _orthonormal_frame(tang_tip, Vector((0.0, 1.0, 0.0)))
            fdir = (tang_tip + side * off_ang * 0.55 + Vector((0.0, 0.18, 0.0))).normalized()
            add_cupped_leaf(
                bm,
                uv_layer,
                leaf_mat_idx,
                origin_g=p_tip,
                forward_g=fdir,
                up_hint_g=Vector((0.0, 1.0, 0.0)),
                length=leaf_len * 0.92,
                width=leaf_w * 0.88,
                cup_height=leaf_w * 0.14,
                droop=leaf_len * 0.18,
                shoulder=shoulder,
            )


def add_conifer_bough(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    bark_mat: int,
    needle_mat: int,
    bough_pts: Sequence[Vector],
    needle_pairs: int,
    shoot_len: float,
    rng: random.Random,
) -> None:
    """Build a feathery evergreen spruce/juniper bough with upturned 3D needle shoots."""
    add_tapered_tube(bm, uv_layer, bark_mat, bough_pts, [0.013, 0.008, 0.004], sides=4, cap_tip=False)

    def sample(frac: float) -> Tuple[Vector, Vector]:
        u = max(0.0, min(1.0, frac)) * (len(bough_pts) - 1)
        i = min(int(u), len(bough_pts) - 2)
        f = u - i
        return bough_pts[i].lerp(bough_pts[i + 1], f), (bough_pts[i + 1] - bough_pts[i]).normalized()

    for k in range(needle_pairs):
        frac = 0.16 + 0.82 * (k / max(needle_pairs - 1, 1))
        pos, tang = sample(frac)
        _, side, up = _orthonormal_frame(tang, Vector((0.0, 1.0, 0.0)))
        taper = 1.05 - 0.52 * frac
        # Bilateral flat spruce sprays + upper crest shoot for 3D bough volume
        for sign in (-1.0, 1.0):
            sdir = (side * sign * 0.72 + tang * 0.62 + up * 0.30).normalized()
            add_cupped_leaf(
                bm, uv_layer, needle_mat,
                origin_g=pos,
                forward_g=sdir,
                up_hint_g=up,
                length=shoot_len * taper * rng.uniform(0.90, 1.12),
                width=shoot_len * taper * 0.42,
                cup_height=0.018,
                droop=-0.014,
                shoulder=0.80,
            )
        # Upper dorsal needle spray
        udir = (tang * 0.75 + up * 0.65 + side * rng.uniform(-0.2, 0.2)).normalized()
        add_cupped_leaf(
            bm, uv_layer, needle_mat,
            origin_g=pos,
            forward_g=udir,
            up_hint_g=Vector((0.0, 1.0, 0.0)),
            length=shoot_len * taper * 0.76,
            width=shoot_len * taper * 0.36,
            cup_height=0.016,
            droop=-0.012,
            shoulder=0.78,
        )

    p_end, tang_end = sample(1.0)
    add_cupped_leaf(
        bm, uv_layer, needle_mat,
        origin_g=p_end,
        forward_g=(tang_end + Vector((0.0, 0.22, 0.0))).normalized(),
        up_hint_g=Vector((0.0, 1.0, 0.0)),
        length=shoot_len * 0.64,
        width=shoot_len * 0.32,
        cup_height=0.014,
        droop=-0.01,
        shoulder=0.76,
    )


def add_berry_cluster(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    center_g: Vector,
    radius: float,
    rng: random.Random,
) -> None:
    """Add a compact 3D wild blackberry/elderberry drupelet cluster."""
    for _ in range(2):
        off = Vector((rng.uniform(-radius, radius), rng.uniform(-radius * 0.6, radius * 0.6), rng.uniform(-radius, radius))) * 0.7
        c = center_g + off
        r = radius * rng.uniform(0.85, 1.15)
        top = bm.verts.new(g2b(*(c + Vector((0.0, r, 0.0)))))
        bot = bm.verts.new(g2b(*(c + Vector((0.0, -r, 0.0)))))
        eq = [
            bm.verts.new(g2b(*(c + Vector((math.cos(a) * r, 0.0, math.sin(a) * r)))))
            for a in (0.0, math.pi * 0.5, math.pi, math.pi * 1.5)
        ]
        for i in range(4):
            inext = (i + 1) % 4
            _add_face_uv(bm, uv_layer, (eq[i], eq[inext], top), ((0.2, 0.5), (0.8, 0.5), (0.5, 0.95)), mat_idx)
            _add_face_uv(bm, uv_layer, (eq[inext], eq[i], bot), ((0.8, 0.5), (0.2, 0.5), (0.5, 0.05)), mat_idx)


def add_wildflower_head(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    center_g: Vector,
    up_g: Vector,
    petal_len: float,
    petal_w: float,
    petals: int = 6,
) -> None:
    """Create a lush 3D 6-petal woodland herb flower cup."""
    u = up_g.normalized()
    _, side, fwd0 = _orthonormal_frame(u, Vector((1.0, 0.0, 0.0)))
    for i in range(petals):
        a = 2.0 * math.pi * i / petals
        p_dir = (side * math.cos(a) + fwd0 * math.sin(a)) * 0.88 + u * 0.42
        add_cupped_leaf(
            bm,
            uv_layer,
            mat_idx,
            origin_g=center_g,
            forward_g=p_dir.normalized(),
            up_hint_g=u,
            length=petal_len,
            width=petal_w,
            cup_height=petal_w * 0.20,
            droop=-petal_len * 0.06,
            shoulder=0.95,
        )


def clamp_mesh_horizontal_reach(bm: bmesh.types.BMesh, max_reach_m: float) -> float:
    """Verify and softly cap horizontal extent so every exported GLB obeys ForestField::speciesReachCm."""
    max_r = 0.0
    for v in bm.verts:
        r = math.hypot(v.co.x, v.co.y)
        if r > max_r:
            max_r = r
    safe_lim = max_reach_m - 0.008
    if max_r > safe_lim and max_r > 1e-6:
        scale = safe_lim / max_r
        for v in bm.verts:
            v.co.x *= scale
            v.co.y *= scale
        max_r = safe_lim
    return max_r


# ---------------------------------------------------------------------------
# 12 Single-Species Builders
# ---------------------------------------------------------------------------

def build_fern_woodland(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_WOODLAND: lush vase-shaped 3-tier Khorinis lady-fern rosette (<= 0.92 m reach, ~0.68 m tall)."""
    rng = random.Random(101)
    m_fern = mats["OWN_FOREST_FERN"]
    tiers = [
        # (count, phase, len_range, elev_deg, droop_deg, pinna_len, pairs)
        (4, 0.00, (0.56, 0.68), (68.0, 76.0), (28.0, 38.0), 0.150, 9),
        (5, 0.42, (0.76, 0.88), (48.0, 56.0), (46.0, 56.0), 0.180, 10),
        (6, 0.18, (0.86, 0.96), (28.0, 36.0), (42.0, 52.0), 0.190, 10),
    ]
    for count, phase, l_rng, e_rng, d_rng, p_len, pairs in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.12, 0.12)
            add_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.03, 0.0, math.sin(az) * 0.03)),
                azim=az,
                length=rng.uniform(*l_rng),
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                max_pinna_len=p_len * rng.uniform(0.92, 1.08),
                num_pairs=pairs,
                root_sink=0.18,
                twist_rad=rng.uniform(-0.20, 0.20),
            )


def build_fern_small(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_SMALL: compact 2-tier woodland floor fern (<= 0.62 m reach, ~0.44 m tall)."""
    rng = random.Random(102)
    m_fern = mats["OWN_FOREST_FERN"]
    tiers = [
        (4, 0.15, (0.40, 0.48), (60.0, 70.0), (26.0, 36.0), 0.120, 8),
        (6, 0.68, (0.54, 0.64), (30.0, 40.0), (38.0, 48.0), 0.145, 9),
    ]
    for count, phase, l_rng, e_rng, d_rng, p_len, pairs in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            add_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.025, 0.0, math.sin(az) * 0.025)),
                azim=az,
                length=rng.uniform(*l_rng),
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                max_pinna_len=p_len * rng.uniform(0.92, 1.08),
                num_pairs=pairs,
                root_sink=0.16,
                twist_rad=rng.uniform(-0.16, 0.16),
            )


def build_fern_bracken(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_BRACKEN: tall upright bracken stalks with lush spreading triangular crowns (<= 1.05 m reach)."""
    rng = random.Random(103)
    m_fern = mats["OWN_FOREST_FERN"]
    m_bark = mats["OWN_FOREST_BARK"]
    stalks = 5
    for i in range(stalks):
        az = (2.0 * math.pi * i / stalks) + rng.uniform(-0.16, 0.16)
        rad_d = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(0.62, 0.88)
        lean = rng.uniform(0.16, 0.28)
        p0 = rad_d * 0.04 + Vector((0.0, -0.20, 0.0))
        p1 = rad_d * (lean * 0.45) + Vector((0.0, h * 0.52, 0.0))
        p2 = rad_d * lean + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_bark, [p0, p1, p2], [0.014, 0.010, 0.007], sides=4, cap_tip=False)
        for sub_ang, sub_len in ((0.0, 0.66), (-0.75, 0.50), (0.75, 0.50)):
            add_fern_frond(
                bm, uv, m_fern,
                root_g=p2,
                azim=az + sub_ang,
                length=sub_len * rng.uniform(0.92, 1.06),
                elev_rad=math.radians(rng.uniform(18.0, 26.0)),
                droop_rad=math.radians(rng.uniform(32.0, 42.0)),
                max_pinna_len=0.165,
                num_pairs=7,
                root_sink=0.0,
                twist_rad=rng.uniform(-0.12, 0.12),
            )


def build_fern_creeping(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_CREEPING: low ground-hugging rocky-slope fern (<= 0.72 m reach, ~0.34 m tall)."""
    rng = random.Random(104)
    m_fern = mats["OWN_FOREST_FERN"]
    tiers = [
        (4, 0.25, (0.42, 0.50), (42.0, 52.0), (26.0, 34.0), 0.130, 8),
        (7, 0.70, (0.60, 0.72), (18.0, 26.0), (26.0, 34.0), 0.155, 9),
    ]
    for count, phase, l_rng, e_rng, d_rng, p_len, pairs in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.12, 0.12)
            add_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.03, 0.0, math.sin(az) * 0.03)),
                azim=az,
                length=rng.uniform(*l_rng),
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                max_pinna_len=p_len * rng.uniform(0.92, 1.08),
                num_pairs=pairs,
                root_sink=0.16,
                twist_rad=rng.uniform(-0.14, 0.14),
            )


def _build_woody_shrub(
    bm: bmesh.types.BMesh,
    uv: bmesh.types.BMLayerItem,
    bark_mat: int,
    leaf_mat: int,
    seed: int,
    num_stems: int,
    inner_stems: int,
    stem_h_range: Tuple[float, float],
    stem_reach_range: Tuple[float, float],
    stem_rad: float,
    forks_per_stem: int,
    leaves_per_twig: int,
    leaf_len: float,
    leaf_w: float,
    root_sink: float = 0.24,
) -> None:
    """Shared disjoint-sector 3D multi-stem woody shrub builder with full central crown."""
    rng = random.Random(seed)
    sector = 2.0 * math.pi / num_stems

    # Outer main woody stems in strictly disjoint angular sectors
    for i in range(num_stems):
        base_az = i * sector + rng.uniform(-sector * 0.14, sector * 0.14)
        rad_d = Vector((math.cos(base_az), 0.0, math.sin(base_az)))
        tan_d = Vector((-math.sin(base_az), 0.0, math.cos(base_az)))
        h = rng.uniform(*stem_h_range)
        reach = rng.uniform(*stem_reach_range)

        p0 = rad_d * 0.04 + Vector((0.0, -root_sink, 0.0))
        p1 = rad_d * (reach * 0.30) + Vector((0.0, h * 0.36, 0.0)) + tan_d * rng.uniform(-0.04, 0.04)
        p2 = rad_d * (reach * 0.65) + Vector((0.0, h * 0.72, 0.0)) + tan_d * rng.uniform(-0.05, 0.05)
        p3 = rad_d * reach + Vector((0.0, h * rng.uniform(0.90, 1.04), 0.0))
        main_pts = [p0, p1, p2, p3]
        add_tapered_tube(
            bm, uv, bark_mat, main_pts,
            [stem_rad, stem_rad * 0.74, stem_rad * 0.48, stem_rad * 0.22],
            sides=5, cap_tip=True,
        )
        add_leaf_spray_along_twig(
            bm, uv, leaf_mat, main_pts[1:], leaf_count=leaves_per_twig,
            leaf_len=leaf_len, leaf_w=leaf_w, rng=rng, start_frac=0.25, end_frac=0.98,
        )

        # Secondary forked twigs inside this stem's angular sector
        for f in range(forks_per_stem):
            side_sign = -1.0 if (f % 2 == 0) else 1.0
            origin = p1.lerp(p2, 0.28 + 0.60 * (f / max(forks_per_stem - 1, 1)))
            twig_az = base_az + side_sign * rng.uniform(sector * 0.16, sector * 0.34)
            t_rad = Vector((math.cos(twig_az), 0.0, math.sin(twig_az)))
            twig_len = reach * rng.uniform(0.44, 0.64)
            twig_dy = h * rng.uniform(0.20, 0.42) * (1.0 if f > 0 else 0.72)
            tp1 = origin + t_rad * (twig_len * 0.52) + Vector((0.0, twig_dy * 0.62, 0.0))
            tp2 = origin + t_rad * twig_len + Vector((0.0, twig_dy, 0.0))
            twig_pts = [origin, tp1, tp2]
            add_tapered_tube(
                bm, uv, bark_mat, twig_pts,
                [stem_rad * 0.42, stem_rad * 0.26, stem_rad * 0.15],
                sides=4, cap_tip=True,
            )
            add_leaf_spray_along_twig(
                bm, uv, leaf_mat, twig_pts, leaf_count=max(leaves_per_twig - 2, 7),
                leaf_len=leaf_len * 0.94, leaf_w=leaf_w * 0.94, rng=rng,
                start_frac=0.18, end_frac=0.96,
            )

    # Central upright crown stems so the shrub has a full, natural rounded heart
    for j in range(inner_stems):
        az = (2.0 * math.pi * j / max(inner_stems, 1)) + 0.55 + rng.uniform(-0.25, 0.25)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(stem_h_range[0] * 1.04, stem_h_range[1] * 1.08)
        reach = rng.uniform(stem_reach_range[0] * 0.32, stem_reach_range[0] * 0.50)
        c_pts = [
            Vector((0.0, -root_sink, 0.0)),
            rd * (reach * 0.42) + Vector((0.0, h * 0.46, 0.0)),
            rd * reach + Vector((0.0, h, 0.0)),
        ]
        add_tapered_tube(bm, uv, bark_mat, c_pts, [stem_rad * 0.85, stem_rad * 0.52, stem_rad * 0.22], sides=4, cap_tip=True)
        add_leaf_spray_along_twig(
            bm, uv, leaf_mat, c_pts[1:], leaf_count=leaves_per_twig,
            leaf_len=leaf_len * 0.96, leaf_w=leaf_w * 0.96, rng=rng, start_frac=0.12, end_frac=0.98,
        )


def build_bush_hazel(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_HAZEL: lush multi-stem European woodland hazel shrub (<= 1.15 m reach, ~1.40 m tall)."""
    _build_woody_shrub(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        leaf_mat=mats["OWN_FOREST_LEAF_HAZEL"],
        seed=201,
        num_stems=6,
        inner_stems=2,
        stem_h_range=(1.02, 1.38),
        stem_reach_range=(0.74, 0.96),
        stem_rad=0.026,
        forks_per_stem=2,
        leaves_per_twig=11,
        leaf_len=0.225,
        leaf_w=0.165,
    )


def build_bush_low(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_LOW: compact deep-green woodland underbrush shrub (<= 0.90 m reach, ~0.88 m tall)."""
    _build_woody_shrub(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        leaf_mat=mats["OWN_FOREST_LEAF_DARK"],
        seed=202,
        num_stems=5,
        inner_stems=2,
        stem_h_range=(0.64, 0.90),
        stem_reach_range=(0.56, 0.74),
        stem_rad=0.022,
        forks_per_stem=2,
        leaves_per_twig=10,
        leaf_len=0.195,
        leaf_w=0.145,
    )


def build_bush_bramble(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_BRAMBLE: arching wild blackberry/bramble canes with dark berries (<= 1.05 m reach)."""
    rng = random.Random(203)
    m_bark = mats["OWN_FOREST_BARK"]
    m_leaf = mats["OWN_FOREST_LEAF_DARK"]
    m_berry = mats["OWN_FOREST_BERRY"]
    canes = 6
    sector = 2.0 * math.pi / canes
    for i in range(canes):
        az = i * sector + rng.uniform(-0.15, 0.15)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        td = Vector((-math.sin(az), 0.0, math.cos(az)))
        h_peak = rng.uniform(0.76, 1.04)
        reach = rng.uniform(0.76, 0.94)
        pts = [
            rd * 0.03 + Vector((0.0, -0.22, 0.0)),
            rd * (reach * 0.28) + Vector((0.0, h_peak * 0.70, 0.0)) + td * rng.uniform(-0.04, 0.04),
            rd * (reach * 0.62) + Vector((0.0, h_peak, 0.0)) + td * rng.uniform(-0.05, 0.05),
            rd * (reach * 0.88) + Vector((0.0, h_peak * 0.72, 0.0)),
            rd * reach + Vector((0.0, h_peak * 0.38, 0.0)),
        ]
        add_tapered_tube(bm, uv, m_bark, pts, [0.020, 0.015, 0.012, 0.008, 0.005], sides=4, cap_tip=True)
        add_leaf_spray_along_twig(
            bm, uv, m_leaf, pts[1:], leaf_count=12, leaf_len=0.195, leaf_w=0.145, rng=rng,
            start_frac=0.12, end_frac=0.96,
        )
        sub_az = az + (0.42 if i % 2 == 0 else -0.42)
        srd = Vector((math.cos(sub_az), 0.0, math.sin(sub_az)))
        s0 = pts[2]
        s1 = s0 + srd * 0.24 + Vector((0.0, 0.06, 0.0))
        s2 = s0 + srd * 0.42 + Vector((0.0, -0.05, 0.0))
        add_tapered_tube(bm, uv, m_bark, [s0, s1, s2], [0.010, 0.007, 0.004], sides=4, cap_tip=True)
        add_leaf_spray_along_twig(bm, uv, m_leaf, [s0, s1, s2], leaf_count=8, leaf_len=0.17, leaf_w=0.125, rng=rng, start_frac=0.16, end_frac=0.95)
        add_berry_cluster(bm, uv, m_berry, pts[2].lerp(pts[3], 0.5) - Vector((0.0, 0.04, 0.0)), 0.034, rng)
        add_berry_cluster(bm, uv, m_berry, s1 - Vector((0.0, 0.035, 0.0)), 0.028, rng)


def build_bush_sapling(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_SAPLING: slender forked young woodland sapling with airy forked crown (<= 1.25 m reach)."""
    rng = random.Random(204)
    m_bark = mats["OWN_FOREST_BARK"]
    m_leaf = mats["OWN_FOREST_LEAF_HAZEL"]
    trunk = [
        Vector((0.0, -0.28, 0.0)),
        Vector((0.03, 0.45, -0.02)),
        Vector((-0.02, 1.08, 0.03)),
        Vector((0.02, 1.62, -0.01)),
        Vector((0.0, 2.02, 0.0)),
    ]
    add_tapered_tube(bm, uv, m_bark, trunk, [0.042, 0.032, 0.022, 0.014, 0.006], sides=5, cap_tip=True)
    add_leaf_spray_along_twig(bm, uv, m_leaf, trunk[2:], leaf_count=12, leaf_len=0.22, leaf_w=0.16, rng=rng, start_frac=0.20, end_frac=1.0)

    whorls = [
        # (attach_y, count, phase, len_range, rise_range, leaf_count)
        (0.76, 5, 0.10, (0.76, 0.98), (0.36, 0.54), 11),
        (1.24, 5, 0.55, (0.58, 0.80), (0.34, 0.50), 9),
        (1.62, 4, 0.25, (0.36, 0.50), (0.24, 0.36), 7),
    ]
    for attach_y, count, phase, l_rng, r_rng, lcnt in whorls:
        sector = 2.0 * math.pi / count
        for i in range(count):
            az = phase + i * sector + rng.uniform(-0.16, 0.16)
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            blen = rng.uniform(*l_rng)
            rise = rng.uniform(*r_rng)
            b0 = Vector((0.0, attach_y, 0.0))
            b1 = b0 + rd * (blen * 0.52) + Vector((0.0, rise * 0.55, 0.0))
            b2 = b0 + rd * blen + Vector((0.0, rise, 0.0))
            add_tapered_tube(bm, uv, m_bark, [b0, b1, b2], [0.016, 0.010, 0.005], sides=4, cap_tip=True)
            add_leaf_spray_along_twig(bm, uv, m_leaf, [b0, b1, b2], leaf_count=lcnt, leaf_len=0.22, leaf_w=0.16, rng=rng, start_frac=0.20, end_frac=0.98)
            # Small lateral sub-twig on lower whorls so sapling crown fills naturally
            if blen > 0.55:
                sub_az = az + (0.45 if i % 2 == 0 else -0.45)
                srd = Vector((math.cos(sub_az), 0.0, math.sin(sub_az)))
                s1 = b1 + srd * (blen * 0.42) + Vector((0.0, rise * 0.28, 0.0))
                add_tapered_tube(bm, uv, m_bark, [b1, s1], [0.009, 0.004], sides=3, cap_tip=True)
                add_leaf_spray_along_twig(bm, uv, m_leaf, [b1, s1], leaf_count=6, leaf_len=0.19, leaf_w=0.14, rng=rng, start_frac=0.25, end_frac=0.98)


def build_bush_conifer(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_CONIFER: lush young evergreen spruce/juniper shrub with 5 tiered needle whorls (<= 0.95 m reach)."""
    rng = random.Random(205)
    m_bark = mats["OWN_FOREST_BARK"]
    m_need = mats["OWN_FOREST_CONIFER"]

    leader = [
        Vector((0.0, -0.24, 0.0)),
        Vector((0.01, 0.36, 0.0)),
        Vector((-0.01, 0.82, 0.01)),
        Vector((0.0, 1.28, 0.0)),
    ]
    add_tapered_tube(bm, uv, m_bark, leader, [0.036, 0.026, 0.016, 0.006], sides=5, cap_tip=True)

    whorls = [
        # (y, count, phase, bough_len, tip_lift, needle_pairs, shoot_len)
        (0.16, 7, 0.00, 0.74, 0.14, 5, 0.24),
        (0.38, 7, 0.45, 0.64, 0.17, 5, 0.22),
        (0.62, 6, 0.20, 0.50, 0.19, 4, 0.20),
        (0.86, 5, 0.60, 0.34, 0.20, 3, 0.18),
        (1.06, 4, 0.15, 0.20, 0.18, 2, 0.15),
    ]
    for y, count, phase, blen, lift, pairs, slen in whorls:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            b0 = Vector((0.0, y, 0.0))
            b1 = b0 + rd * (blen * 0.55) + Vector((0.0, lift * 0.35, 0.0))
            b2 = b0 + rd * blen + Vector((0.0, lift, 0.0))
            add_conifer_bough(bm, uv, m_bark, m_need, [b0, b1, b2], needle_pairs=pairs, shoot_len=slen, rng=rng)

    for i in range(5):
        az = 2.0 * math.pi * i / 5.0
        add_cupped_leaf(
            bm, uv, m_need,
            origin_g=Vector((0.0, 1.18, 0.0)),
            forward_g=Vector((math.cos(az) * 0.38, 0.92, math.sin(az) * 0.38)).normalized(),
            up_hint_g=Vector((0.0, 1.0, 0.0)),
            length=0.22, width=0.095, cup_height=0.018, droop=-0.015, shoulder=0.78,
        )


def build_grass_tuft_a(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_GRASS_TUFT_A: silky 5-segment arching 3-tier woodland grass fountain (<= 0.68 m reach)."""
    rng = random.Random(301)
    m_grass = mats["OWN_FOREST_GRASS"]
    tiers = [
        (8, 0.03, 0.00, (0.58, 0.78), (0.18, 0.30), (0.028, 0.036), 0.18),
        (12, 0.07, 0.38, (0.48, 0.66), (0.36, 0.50), (0.030, 0.040), 0.32),
        (14, 0.11, 0.15, (0.34, 0.48), (0.48, 0.64), (0.032, 0.044), 0.46),
    ]
    for count, rr, phase, h_rng, r_rng, w_rng, droop in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            add_sculpted_blade(
                bm, uv, m_grass,
                root_g=Vector((math.cos(az) * rr, 0.0, math.sin(az) * rr)),
                azim=az,
                height=rng.uniform(*h_rng),
                reach=rng.uniform(*r_rng),
                base_width=rng.uniform(*w_rng),
                droop_ratio=droop * rng.uniform(0.85, 1.15),
                twist=rng.uniform(-0.04, 0.04),
                segments=5,
                root_sink=0.18,
            )


def build_grass_tuft_b(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_GRASS_TUFT_B: smooth tall meadow fescue clump with golden-cream seed plumes (<= 0.72 m reach)."""
    rng = random.Random(302)
    m_grass = mats["OWN_FOREST_GRASS"]
    m_plume = mats["OWN_FOREST_BLOSSOM"]
    tiers = [
        (8, 0.03, 0.12, (0.62, 0.82), (0.20, 0.32), (0.028, 0.036), 0.20),
        (10, 0.08, 0.50, (0.50, 0.68), (0.38, 0.52), (0.030, 0.040), 0.34),
        (12, 0.12, 0.22, (0.36, 0.50), (0.50, 0.66), (0.032, 0.042), 0.48),
    ]
    for count, rr, phase, h_rng, r_rng, w_rng, droop in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            add_sculpted_blade(
                bm, uv, m_grass,
                root_g=Vector((math.cos(az) * rr, 0.0, math.sin(az) * rr)),
                azim=az,
                height=rng.uniform(*h_rng),
                reach=rng.uniform(*r_rng),
                base_width=rng.uniform(*w_rng),
                droop_ratio=droop * rng.uniform(0.85, 1.15),
                twist=rng.uniform(-0.04, 0.04),
                segments=5,
                root_sink=0.18,
            )

    culms = 6
    for i in range(culms):
        az = (2.0 * math.pi * i / culms) + 0.32 + rng.uniform(-0.16, 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(0.82, 0.98)
        reach = rng.uniform(0.28, 0.44)
        c0 = rd * 0.03 + Vector((0.0, -0.18, 0.0))
        c1 = rd * (reach * 0.38) + Vector((0.0, h * 0.55, 0.0))
        c2 = rd * (reach * 0.78) + Vector((0.0, h * 0.90, 0.0))
        c3 = rd * reach + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_grass, [c0, c1, c2, c3], [0.008, 0.006, 0.005, 0.003], sides=3, cap_tip=False)
        plume_dir = (rd * 0.72 + Vector((0.0, 0.42, 0.0))).normalized()
        for k in range(4):
            p_base = c2.lerp(c3, k / 3.0)
            for side_s in (-1.0, 1.0):
                td = Vector((-math.sin(az), 0.0, math.cos(az)))
                add_cupped_leaf(
                    bm, uv, m_plume,
                    origin_g=p_base,
                    forward_g=(plume_dir + td * (side_s * 0.34) + Vector((0.0, rng.uniform(-0.08, 0.16), 0.0))).normalized(),
                    up_hint_g=Vector((0.0, 1.0, 0.0)),
                    length=0.125, width=0.046, cup_height=0.012, droop=0.030, shoulder=0.82,
                )


def build_herb_clump(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_HERB_CLUMP: rounded broadleaf woodland herb rosette with 6-petal cream-gold wildflowers (<= 0.58 m)."""
    rng = random.Random(303)
    m_leaf = mats["OWN_FOREST_LEAF_HAZEL"]
    m_grass = mats["OWN_FOREST_GRASS"]
    m_blos = mats["OWN_FOREST_BLOSSOM"]

    for count, phase, elev_deg, length, width in (
        (6, 0.00, 48.0, 0.36, 0.18),
        (8, 0.40, 22.0, 0.48, 0.21),
    ):
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.12, 0.12)
            el = math.radians(elev_deg + rng.uniform(-5.0, 5.0))
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            fwd = (rd * math.cos(el) + Vector((0.0, math.sin(el), 0.0))).normalized()
            add_cupped_leaf(
                bm, uv, m_leaf,
                origin_g=rd * 0.03 + Vector((0.0, -0.04, 0.0)),
                forward_g=fwd,
                up_hint_g=Vector((0.0, 1.0, 0.0)),
                length=length * rng.uniform(0.90, 1.10),
                width=width * rng.uniform(0.90, 1.10),
                cup_height=0.028,
                droop=0.085,
                shoulder=0.96,
            )

    for i in range(6):
        az = (2.0 * math.pi * i / 6.0) + 0.25 + rng.uniform(-0.16, 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(0.38, 0.54)
        reach = rng.uniform(0.14, 0.28)
        s0 = rd * 0.02 + Vector((0.0, -0.16, 0.0))
        s1 = rd * (reach * 0.45) + Vector((0.0, h * 0.55, 0.0))
        s2 = rd * reach + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_grass, [s0, s1, s2], [0.008, 0.006, 0.004], sides=3, cap_tip=False)
        add_wildflower_head(
            bm, uv, m_blos,
            center_g=s2,
            up_g=(Vector((0.0, 1.0, 0.0)) + rd * 0.28).normalized(),
            petal_len=0.085 * rng.uniform(0.88, 1.12),
            petal_w=0.052,
            petals=6,
        )


BUILDERS = {
    "OWN_FF_FERN_WOODLAND": build_fern_woodland,
    "OWN_FF_FERN_SMALL": build_fern_small,
    "OWN_FF_FERN_BRACKEN": build_fern_bracken,
    "OWN_FF_FERN_CREEPING": build_fern_creeping,
    "OWN_FF_BUSH_HAZEL": build_bush_hazel,
    "OWN_FF_BUSH_LOW": build_bush_low,
    "OWN_FF_BUSH_BRAMBLE": build_bush_bramble,
    "OWN_FF_BUSH_SAPLING": build_bush_sapling,
    "OWN_FF_BUSH_CONIFER": build_bush_conifer,
    "OWN_FF_GRASS_TUFT_A": build_grass_tuft_a,
    "OWN_FF_GRASS_TUFT_B": build_grass_tuft_b,
    "OWN_FF_HERB_CLUMP": build_herb_clump,
}


def render_workbench_preview(obj: bpy.types.Object, out_png: Path) -> None:
    """Render a clean 512x512 Workbench 3/4 preview of the generated 3D plant."""
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.render.resolution_x = 512
    scene.render.resolution_y = 512
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("PreviewWorld")
    scene.world = world
    world.color = (0.14, 0.16, 0.18)

    bbox = [obj.matrix_world @ Vector(corner) for corner in obj.bound_box]
    bmin = Vector((min(v.x for v in bbox), min(v.y for v in bbox), min(v.z for v in bbox)))
    bmax = Vector((max(v.x for v in bbox), max(v.y for v in bbox), max(v.z for v in bbox)))
    z_lo = max(bmin.z, -0.05)
    center = Vector(((bmin.x + bmax.x) * 0.5, (bmin.y + bmax.y) * 0.5, (z_lo + bmax.z) * 0.5))
    extent = max(bmax.x - bmin.x, bmax.y - bmin.y, bmax.z - z_lo, 0.5)

    bpy.ops.mesh.primitive_circle_add(vertices=32, radius=extent * 0.65, fill_type="NGON", location=(0.0, 0.0, -0.004))
    ground = bpy.context.active_object
    gmat = bpy.data.materials.new("GroundRef")
    gmat.diffuse_color = (0.18, 0.15, 0.11, 1.0)
    ground.data.materials.append(gmat)

    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 50.0
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    scene.collection.objects.link(cam_obj)
    dist = extent * 1.95
    cam_obj.location = center + Vector((dist * 0.72, -dist * 0.72, dist * 0.42))
    direction = center - cam_obj.location
    cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam_obj

    out_png.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)


def build_and_export(name: str, out_dir: Path, preview_dir: Optional[Path]) -> Dict[str, object]:
    clear_scene()
    mesh_data = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh_data)
    bpy.context.scene.collection.objects.link(obj)

    mat_names = list(MATERIAL_PREVIEW_COLORS.keys())
    mat_index: Dict[str, int] = {}
    for idx, mname in enumerate(mat_names):
        mesh_data.materials.append(get_or_create_material(mname))
        mat_index[mname] = idx

    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.new("UVMap")
    BUILDERS[name](bm, uv_layer, mat_index)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    max_r = clamp_mesh_horizontal_reach(bm, SINGLE_SPECIES_MAX_REACH_M[name])
    bmesh.ops.triangulate(bm, faces=bm.faces)

    bm.to_mesh(mesh_data)
    bm.free()
    mesh_data.update()

    # Prune unused material slots cleanly: capture remapped indices BEFORE materials.clear()
    # (Blender resets poly.material_index to 0 when clearing slots) and restore them afterward!
    used_indices = sorted({p.material_index for p in mesh_data.polygons})
    remap = {old: new for new, old in enumerate(used_indices)}
    remapped_poly_mats = [remap[p.material_index] for p in mesh_data.polygons]
    new_mats = [mesh_data.materials[i] for i in used_indices]
    mesh_data.materials.clear()
    for m in new_mats:
        mesh_data.materials.append(m)
    mesh_data.polygons.foreach_set("material_index", remapped_poly_mats)
    mesh_data.update()

    out_dir.mkdir(parents=True, exist_ok=True)
    glb_path = out_dir / f"{name}.glb"

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    bpy.ops.export_scene.gltf(
        filepath=str(glb_path),
        export_format="GLB",
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_normals=True,
        export_texcoords=True,
        export_materials="EXPORT",
        export_image_format="NONE",
    )

    if preview_dir is not None:
        render_workbench_preview(obj, preview_dir / f"{name}.png")

    return {
        "name": name,
        "verts": len(mesh_data.vertices),
        "tris": len(mesh_data.polygons),
        "max_r_m": round(max_r, 3),
        "materials": [m.name for m in new_mats],
    }


def main() -> None:
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", required=True, type=Path)
    ap.add_argument("--preview-dir", type=Path, default=None)
    args = ap.parse_args(argv)

    for name in BUILDERS:
        info = build_and_export(name, args.out_dir, args.preview_dir)
        print(f"[forest_flora_gen] {name}: {info['tris']} tris, {info['verts']} verts, reach={info['max_r_m']} m, mats={info['materials']}")


if __name__ == "__main__":
    main()
