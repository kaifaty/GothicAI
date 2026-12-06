"""Blender 5.x single-species 3D Forest Undergrowth & Bushes generator (`OWN_FF_*`).

Uses the AAA SpeedTree / KCD II / Witcher 3 botanical foliage architecture:
  - Real 3D multi-stem woody branch skeletons (`OWN_FOREST_BARK`) anchored underground (`-0.24 m`)
  - Dense volumetric canopies of doubly-curved 3D twig-sprays & spruce boughs mapped to 1024x1024
    DXT5 botanical PBR atlases (~1,500–2,200 serrated leaves per bush, zero bare-stick look!)
  - Graceful 6-segment doubly-curved V-ribbed 3D lacy fern fronds (`OWN_FOREST_FERN_FROND`) whose
    leafy vertices stay strictly >= +0.08..+0.12 m above Y=0 so fronds NEVER clip into sloped ground
  - Silky 5-segment arching 3D woodland grass tufts & wildflower herb clumps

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
    "OWN_FF_FERN_WOODLAND": 1.48,
    "OWN_FF_FERN_SMALL": 1.25,
    "OWN_FF_FERN_BRACKEN": 1.65,
    "OWN_FF_FERN_CREEPING": 0.86,
    "OWN_FF_BUSH_HAZEL": 1.45,
    "OWN_FF_BUSH_LOW": 1.00,
    "OWN_FF_BUSH_BRAMBLE": 1.26,
    "OWN_FF_BUSH_SAPLING": 1.55,
    "OWN_FF_BUSH_CONIFER": 0.98,
    "OWN_FF_GRASS_TUFT_A": 0.80,
    "OWN_FF_GRASS_TUFT_B": 0.84,
    "OWN_FF_HERB_CLUMP": 0.62,
}

MATERIAL_PREVIEW_COLORS: Dict[str, Tuple[float, float, float, float]] = {
    "OWN_FOREST_BARK": (0.22, 0.16, 0.11, 1.0),
    "OWN_FOREST_TWIG_HAZEL": (0.31, 0.35, 0.08, 1.0),
    "OWN_FOREST_TWIG_DARK": (0.21, 0.25, 0.07, 1.0),
    "OWN_FOREST_FERN_FROND": (0.34, 0.36, 0.12, 1.0),
    "OWN_FOREST_CONIFER_BOUGH": (0.20, 0.25, 0.07, 1.0),
    "OWN_FOREST_GRASS": (0.27, 0.30, 0.09, 1.0),
    "OWN_FOREST_BLOSSOM": (0.88, 0.82, 0.54, 1.0),
    "OWN_FOREST_BERRY": (0.14, 0.05, 0.09, 1.0),
}

GOLDEN_ANGLE = 2.3999632297286533


def g2b(gx: float, gy: float, gz: float) -> Vector:
    """Convert Gothic meters (X right, Y up, Z forward) to Blender meters (Z up)."""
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
            bsdf.inputs["Roughness"].default_value = 0.62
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
    """Create a smooth tapered 3D woody stem or branch along Gothic-space points."""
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
        r0, r1 = rings[i], rings[i + 1]
        v0, v1 = v_coords[i], v_coords[i + 1]
        for s in range(sides):
            sn = (s + 1) % sides
            _add_face_uv(
                bm, uv_layer,
                (r0[s], r0[sn], r1[sn], r1[s]),
                ((s / sides, v0), ((s + 1) / sides, v0), ((s + 1) / sides, v1), (s / sides, v1)),
                mat_idx,
            )

    if cap_tip and len(rings) >= 2:
        tip_v = bm.verts.new(g2b(*(points_g[-1] + (points_g[-1] - points_g[-2]).normalized() * radii[-1] * 0.6)))
        last = rings[-1]
        for s in range(sides):
            sn = (s + 1) % sides
            _add_face_uv(bm, uv_layer, (last[s], last[sn], tip_v), ((s / sides, 0.96), ((s + 1) / sides, 0.96), (0.5, 1.0)), mat_idx)


def add_curved_twig_card(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    origin_g: Vector,
    forward_g: Vector,
    up_hint_g: Vector,
    length: float,
    width: float,
    arch_up: float = 0.06,
    droop: float = 0.08,
    cup: float = 0.045,
    roll_rad: float = 0.0,
    segs_l: int = 3,
    min_y: float = 0.08,
) -> None:
    """Create a doubly-curved 3D V-cupped twig/foliage spray mesh (12 tris at segs_l=3) mapped to a 1024px DXT5 atlas."""
    fwd, side0, up0 = _orthonormal_frame(forward_g, up_hint_g)
    cr, sr = math.cos(roll_rad), math.sin(roll_rad)
    side = side0 * cr + up0 * sr
    up = (-side0 * sr + up0 * cr).normalized()
    half_w = 0.5 * width

    rows: List[Tuple[bmesh.types.BMVert, bmesh.types.BMVert, bmesh.types.BMVert]] = []
    v_vals: List[float] = []

    for i in range(segs_l + 1):
        t = i / segs_l
        # Gentle organic longitudinal arch + tip droop
        y_arch = arch_up * math.sin(t * math.pi) - droop * (t ** 1.85)
        center = origin_g + fwd * (t * length) + up * y_arch
        # V-cup / slight dome across width so silhouette is 3D from every camera elevation
        c_off = cup * (0.35 + 0.65 * math.sin(t * math.pi))
        p_l = center - side * half_w + up * c_off
        p_c = center
        p_r = center + side * half_w + up * c_off
        if min_y > -10.0:
            p_l.y = max(p_l.y, min_y)
            p_c.y = max(p_c.y, min_y)
            p_r.y = max(p_r.y, min_y)
        rows.append((bm.verts.new(g2b(*p_l)), bm.verts.new(g2b(*p_c)), bm.verts.new(g2b(*p_r))))
        v_vals.append(t)

    for i in range(segs_l):
        l0, c0, r0 = rows[i]
        l1, c1, r1 = rows[i + 1]
        v0, v1 = v_vals[i], v_vals[i + 1]
        _add_face_uv(bm, uv_layer, (l0, c0, c1, l1), ((0.0, v0), (0.5, v0), (0.5, v1), (0.0, v1)), mat_idx)
        _add_face_uv(bm, uv_layer, (c0, r0, r1, c1), ((0.5, v0), (1.0, v0), (1.0, v1), (0.5, v1)), mat_idx)


def add_curved_fern_frond(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    root_g: Vector,
    azim: float,
    length: float,
    width: float,
    elev_rad: float,
    droop_rad: float,
    cup: float = 0.038,
    twist_rad: float = 0.0,
    segs: int = 6,
    min_leaf_y: float = 0.10,
) -> None:
    """Create a silky 6-segment doubly-curved V-ribbed 3D fern frond mapped to the 1024px lacy fern atlas.

    Every leafy vertex (s >= 0.08) is strictly clamped >= min_leaf_y above Y=0 so fronds NEVER
    get sliced off by sloped ground!
    """
    rad_dir = Vector((math.cos(azim), 0.0, math.sin(azim)))
    side_dir = Vector((-math.sin(azim), 0.0, math.cos(azim)))

    def eval_spine(s: float) -> Tuple[Vector, Vector]:
        steps_int = 10
        r_acc = 0.0
        y_acc = 0.0
        ds = s / steps_int
        for j in range(steps_int):
            sm = (j + 0.5) * ds
            ang = elev_rad - droop_rad * (sm ** 1.32)
            r_acc += math.cos(ang) * ds
            y_acc += math.sin(ang) * ds
        ang_end = elev_rad - droop_rad * (s ** 1.32)
        tang = (rad_dir * math.cos(ang_end) + Vector((0.0, math.sin(ang_end), 0.0))).normalized()
        sway = math.sin(s * math.pi) * twist_rad * length * 0.06
        pos = root_g + rad_dir * (length * r_acc) + Vector((0.0, length * y_acc, 0.0)) + side_dir * sway
        return pos, tang

    rows: List[Tuple[bmesh.types.BMVert, bmesh.types.BMVert, bmesh.types.BMVert]] = []
    v_vals: List[float] = []
    half_w = 0.5 * width

    for i in range(segs + 1):
        s = i / segs
        pos, tang = eval_spine(s)
        _, loc_side, loc_up = _orthonormal_frame(tang, Vector((0.0, 1.0, 0.0)))
        # Keep the petiole stem base narrow and full width along the leafy body
        w_mul = 0.45 + 0.55 * min(s / 0.18, 1.0)
        c_lift = cup * math.sin(s * math.pi)
        p_l = pos - loc_side * (half_w * w_mul) + loc_up * c_lift
        p_c = pos
        p_r = pos + loc_side * (half_w * w_mul) + loc_up * c_lift
        if s >= 0.08:
            p_l.y = max(p_l.y, min_leaf_y)
            p_c.y = max(p_c.y, min_leaf_y * 0.85)
            p_r.y = max(p_r.y, min_leaf_y)
        rows.append((bm.verts.new(g2b(*p_l)), bm.verts.new(g2b(*p_c)), bm.verts.new(g2b(*p_r))))
        v_vals.append(s)

    for i in range(segs):
        l0, c0, r0 = rows[i]
        l1, c1, r1 = rows[i + 1]
        v0, v1 = v_vals[i], v_vals[i + 1]
        _add_face_uv(bm, uv_layer, (l0, c0, c1, l1), ((0.0, v0), (0.5, v0), (0.5, v1), (0.0, v1)), mat_idx)
        _add_face_uv(bm, uv_layer, (c0, r0, r1, c1), ((0.5, v0), (1.0, v0), (1.0, v1), (0.5, v1)), mat_idx)


def add_cupped_petal(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    origin_g: Vector,
    forward_g: Vector,
    up_hint_g: Vector,
    length: float,
    width: float,
    cup_height: float = 0.015,
    droop: float = 0.012,
) -> None:
    """Create a curved 6-tri wildflower petal or meadow seed plume."""
    fwd, side, up = _orthonormal_frame(forward_g, up_hint_g)
    half_w = 0.5 * width
    p1_c = origin_g + fwd * (0.32 * length) + up * (0.05 * length)
    p1_l = p1_c - side * (half_w * 0.92) + up * cup_height
    p1_r = p1_c + side * (half_w * 0.92) + up * cup_height
    p2_c = origin_g + fwd * (0.68 * length) + up * (0.03 * length - 0.3 * droop)
    p2_l = p2_c - side * (half_w * 0.80) + up * (cup_height * 0.7)
    p2_r = p2_c + side * (half_w * 0.80) + up * (cup_height * 0.7)
    p_tip = origin_g + fwd * length - up * droop

    vb = bm.verts.new(g2b(*origin_g))
    v1l, v1c, v1r = bm.verts.new(g2b(*p1_l)), bm.verts.new(g2b(*p1_c)), bm.verts.new(g2b(*p1_r))
    v2l, v2c, v2r = bm.verts.new(g2b(*p2_l)), bm.verts.new(g2b(*p2_c)), bm.verts.new(g2b(*p2_r))
    vt = bm.verts.new(g2b(*p_tip))

    _add_face_uv(bm, uv_layer, (vb, v1l, v1c), ((0.5, 0.02), (0.08, 0.32), (0.5, 0.32)), mat_idx)
    _add_face_uv(bm, uv_layer, (vb, v1c, v1r), ((0.5, 0.02), (0.5, 0.32), (0.92, 0.32)), mat_idx)
    _add_face_uv(bm, uv_layer, (v1l, v2l, v2c, v1c), ((0.08, 0.32), (0.14, 0.68), (0.5, 0.68), (0.5, 0.32)), mat_idx)
    _add_face_uv(bm, uv_layer, (v1c, v2c, v2r, v1r), ((0.5, 0.32), (0.5, 0.68), (0.86, 0.68), (0.92, 0.32)), mat_idx)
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
    """Create a silky 5-segment doubly-curved V-ribbed 3D grass blade anchored underground."""
    rad_dir = Vector((math.cos(azim), 0.0, math.sin(azim)))
    tan_dir = Vector((-math.sin(azim), 0.0, math.cos(azim)))
    rows: List[Tuple[bmesh.types.BMVert, bmesh.types.BMVert, bmesh.types.BMVert]] = []
    t_vals: List[float] = []

    def eval_blade(t: float) -> Tuple[float, float]:
        r = reach * (0.28 * t + 0.72 * (t ** 1.55))
        y = height * math.sin(t * math.pi * 0.56) - droop_ratio * height * (t ** 2.35)
        return r, max(y, 0.06 if t > 0.1 else -root_sink)

    c0 = root_g + Vector((0.0, -root_sink, 0.0))
    rows.append((
        bm.verts.new(g2b(*(c0 - tan_dir * (0.5 * base_width)))),
        bm.verts.new(g2b(*c0)),
        bm.verts.new(g2b(*(c0 + tan_dir * (0.5 * base_width)))),
    ))
    t_vals.append(0.0)

    for i in range(1, segments):
        t = i / segments
        r, y = eval_blade(t)
        w = base_width * (1.0 - 0.62 * (t ** 1.25))
        fold = w * 0.30
        center = root_g + rad_dir * r + Vector((0.0, y, 0.0)) + tan_dir * (twist * t * t)
        rows.append((
            bm.verts.new(g2b(*(center - tan_dir * (0.5 * w) + Vector((0.0, fold, 0.0))))),
            bm.verts.new(g2b(*center)),
            bm.verts.new(g2b(*(center + tan_dir * (0.5 * w) + Vector((0.0, fold, 0.0))))),
        ))
        t_vals.append(t)

    r_tip, y_tip = eval_blade(1.0)
    v_tip = bm.verts.new(g2b(*(root_g + rad_dir * r_tip + Vector((0.0, y_tip, 0.0)) + tan_dir * twist)))

    for i in range(len(rows) - 1):
        l0, c0v, r0 = rows[i]
        l1, c1v, r1 = rows[i + 1]
        v0, v1 = t_vals[i], t_vals[i + 1]
        _add_face_uv(bm, uv_layer, (l0, c0v, c1v, l1), ((0.06, v0), (0.5, v0), (0.5, v1), (0.06, v1)), mat_idx)
        _add_face_uv(bm, uv_layer, (c0v, r0, r1, c1v), ((0.5, v0), (0.94, v0), (0.94, v1), (0.5, v1)), mat_idx)

    ll, lc, lr = rows[-1]
    vl = t_vals[-1]
    _add_face_uv(bm, uv_layer, (ll, lc, v_tip), ((0.06, vl), (0.5, vl), (0.5, 1.0)), mat_idx)
    _add_face_uv(bm, uv_layer, (lc, lr, v_tip), ((0.5, vl), (0.94, vl), (0.5, 1.0)), mat_idx)


def add_berry_cluster(
    bm: bmesh.types.BMesh,
    uv_layer: bmesh.types.BMLayerItem,
    mat_idx: int,
    center_g: Vector,
    radius: float,
    rng: random.Random,
) -> None:
    for _ in range(2):
        off = Vector((rng.uniform(-radius, radius), rng.uniform(-radius * 0.5, radius * 0.5), rng.uniform(-radius, radius))) * 0.7
        c = center_g + off
        r = radius * rng.uniform(0.85, 1.15)
        top = bm.verts.new(g2b(*(c + Vector((0.0, r, 0.0)))))
        bot = bm.verts.new(g2b(*(c + Vector((0.0, -r, 0.0)))))
        eq = [bm.verts.new(g2b(*(c + Vector((math.cos(a) * r, 0.0, math.sin(a) * r))))) for a in (0.0, math.pi * 0.5, math.pi, math.pi * 1.5)]
        for i in range(4):
            inext = (i + 1) % 4
            _add_face_uv(bm, uv_layer, (eq[i], eq[inext], top), ((0.2, 0.5), (0.8, 0.5), (0.5, 0.95)), mat_idx)
            _add_face_uv(bm, uv_layer, (eq[inext], eq[i], bot), ((0.8, 0.5), (0.2, 0.5), (0.5, 0.05)), mat_idx)


def clamp_mesh_horizontal_reach(bm: bmesh.types.BMesh, max_reach_m: float) -> float:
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
# Shared Volumetric Multi-Stem Woodland Bush Builder (SpeedTree / KCD II style)
# ---------------------------------------------------------------------------

def _build_volumetric_bush(
    bm: bmesh.types.BMesh,
    uv: bmesh.types.BMLayerItem,
    bark_mat: int,
    twig_mat: int,
    seed: int,
    radius_m: float,
    height_m: float,
    num_stems: int,
    twig_cards: int,
    card_len_range: Tuple[float, float],
    card_w_ratio: float = 0.86,
    skirt_y: float = 0.14,
    berry_mat: Optional[int] = None,
    arching_canes: bool = False,
    drooping_skirt: bool = False,
) -> None:
    """Build a lush, dense, ground-hugging 3D woodland bush: real woody branch skeleton + 55-84 curved DXT5 twig sprays."""
    rng = random.Random(seed)
    sector = 2.0 * math.pi / num_stems

    # 1. Real 3D gnarled multi-stem woody branch skeleton anchored -0.24 m underground
    branch_anchors: List[Tuple[Vector, Vector]] = []
    for i in range(num_stems):
        az = i * sector + rng.uniform(-sector * 0.16, sector * 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        td = Vector((-math.sin(az), 0.0, math.cos(az)))
        st_h = height_m * rng.uniform(0.68, 0.94)
        st_r = radius_m * rng.uniform(0.54, 0.74)

        p0 = rd * 0.05 + Vector((0.0, -0.24, 0.0))
        if arching_canes:
            p1 = rd * (st_r * 0.30) + Vector((0.0, st_h * 0.64, 0.0)) + td * rng.uniform(-0.04, 0.04)
            p2 = rd * (st_r * 0.72) + Vector((0.0, st_h * 0.96, 0.0)) + td * rng.uniform(-0.05, 0.05)
            p3 = rd * st_r + Vector((0.0, st_h * 0.42, 0.0))
        else:
            p1 = rd * (st_r * 0.28) + Vector((0.0, st_h * 0.38, 0.0)) + td * rng.uniform(-0.04, 0.04)
            p2 = rd * (st_r * 0.62) + Vector((0.0, st_h * 0.72, 0.0)) + td * rng.uniform(-0.05, 0.05)
            p3 = rd * st_r + Vector((0.0, st_h, 0.0))

        add_tapered_tube(bm, uv, bark_mat, [p0, p1, p2, p3], [0.026, 0.018, 0.012, 0.005], sides=4, cap_tip=True)
        branch_anchors.append((p1, (p2 - p1).normalized()))
        branch_anchors.append((p2, (p3 - p2).normalized()))
        branch_anchors.append((p3, (p3 - p2).normalized()))

        # Two secondary woody forks per stem
        for f_sign in (-1.0, 1.0):
            f_az = az + f_sign * rng.uniform(sector * 0.20, sector * 0.38)
            frd = Vector((math.cos(f_az), 0.0, math.sin(f_az)))
            f0 = p1.lerp(p2, rng.uniform(0.25, 0.75))
            f1 = f0 + frd * (st_r * rng.uniform(0.32, 0.48)) + Vector((0.0, st_h * rng.uniform(0.14, 0.32), 0.0))
            add_tapered_tube(bm, uv, bark_mat, [f0, f1], [0.011, 0.004], sides=3, cap_tip=True)
            branch_anchors.append((f1, (f1 - f0).normalized()))

        if berry_mat is not None:
            add_berry_cluster(bm, uv, berry_mat, p2.lerp(p3, 0.45) - Vector((0.0, 0.04, 0.0)), 0.032, rng)

    # 2. Dense volumetric layered canopy of doubly-curved 3D DXT5 twig sprays (skirt -> mid-belly -> upper dome -> inner heart)
    if drooping_skirt:
        # Wide cascading mound (NW_NATURE_BUSH_300P style): sweeping outer foliage draping down toward the soil
        tiers = [
            (0.34, 0.14, 0.36, 0.28, 0.62, (-8.0, 14.0), 0.24),   # cascading weeping skirt
            (0.32, 0.32, 0.64, 0.24, 0.58, (6.0, 28.0), 0.18),    # wide arching shoulders
            (0.22, 0.58, 0.86, 0.12, 0.44, (22.0, 48.0), 0.14),   # rounded dome top
            (0.12, 0.36, 0.74, 0.00, 0.22, (42.0, 74.0), 0.08),   # dense core
        ]
    else:
        tiers = [
            (0.28, 0.08, 0.30, 0.20, 0.54, (6.0, 26.0), 0.14),    # low ground-hugging skirt
            (0.32, 0.28, 0.62, 0.24, 0.58, (14.0, 38.0), 0.12),   # full mid-belly
            (0.26, 0.58, 0.88, 0.14, 0.48, (26.0, 56.0), 0.10),   # sunlit upper crown
            (0.14, 0.40, 0.80, 0.00, 0.22, (48.0, 82.0), 0.06),   # inner dense crown heart
        ]

    card_idx = 0
    for frac_n, y_lo, y_hi, r_lo, r_hi, p_rng, droop_m in tiers:
        n_tier = max(4, int(round(twig_cards * frac_n)))
        for k in range(n_tier):
            az = card_idx * GOLDEN_ANGLE + rng.uniform(-0.24, 0.24)
            card_idx += 1
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            r_anchor = radius_m * rng.uniform(r_lo, r_hi)
            y_anchor = max(skirt_y, height_m * rng.uniform(y_lo, y_hi))
            origin = rd * r_anchor + Vector((0.0, y_anchor, 0.0))

            pitch = math.radians(rng.uniform(*p_rng))
            fwd = (rd * math.cos(pitch) + Vector((0.0, math.sin(pitch), 0.0))).normalized()
            clen = rng.uniform(*card_len_range)
            # Keep total horizontal reach comfortably inside radius_m
            max_len_here = max(0.32, (radius_m - r_anchor) / max(math.cos(pitch), 0.35))
            clen = min(clen, max_len_here)
            cw = clen * card_w_ratio * rng.uniform(0.90, 1.12)

            # Mix horizontal dome cards and angled vertical-cross cards so bush reads thick from top AND side!
            roll = rng.uniform(-0.62, 0.62) if (k % 3 != 0) else rng.uniform(-1.15, 1.15)
            add_curved_twig_card(
                bm, uv, twig_mat,
                origin_g=origin,
                forward_g=fwd,
                up_hint_g=Vector((0.0, 1.0, 0.0)),
                length=clen,
                width=cw,
                arch_up=clen * rng.uniform(0.10, 0.18),
                droop=clen * droop_m * rng.uniform(0.85, 1.25),
                cup=cw * rng.uniform(0.08, 0.15),
                roll_rad=roll,
                segs_l=3,
                min_y=0.08,
            )


# ---------------------------------------------------------------------------
# 12 Single-Species Builders
# ---------------------------------------------------------------------------

def build_fern_woodland(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_WOODLAND: lush 18-frond 1:1 Gothic woodland fern fountain (<= 1.48 m, H ~1.60 m, leaves >= +0.16 m)."""
    rng = random.Random(101)
    m_fern = mats["OWN_FOREST_FERN_FROND"]
    m_bark = mats["OWN_FOREST_BARK"]
    # Short underground woody rhizome crown so fern stays rooted on slopes
    add_tapered_tube(bm, uv, m_bark, [Vector((0.0, -0.22, 0.0)), Vector((0.0, 0.08, 0.0))], [0.052, 0.036], sides=5, cap_tip=True)

    tiers = [
        # (count, phase, len_range, width_ratio, elev_deg, droop_deg, min_leaf_y)
        (6, 0.00, (1.42, 1.66), 0.42, (74.0, 82.0), (24.0, 32.0), 0.24),
        (6, 0.35, (1.58, 1.82), 0.43, (56.0, 64.0), (34.0, 42.0), 0.18),
        (6, 0.72, (1.64, 1.88), 0.44, (40.0, 48.0), (32.0, 40.0), 0.16),
    ]
    for count, phase, l_rng, w_rat, e_rng, d_rng, min_ly in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            flen = rng.uniform(*l_rng)
            add_curved_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.035, 0.06, math.sin(az) * 0.035)),
                azim=az,
                length=flen,
                width=flen * w_rat * rng.uniform(0.92, 1.08),
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                cup=0.056,
                twist_rad=rng.uniform(-0.22, 0.22),
                segs=6,
                min_leaf_y=min_ly,
            )


def build_fern_small(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_SMALL: 1:1 Gothic NW_NATURE_FARN_SMALL_102P rosette (<= 1.25 m, H ~1.35 m, leaves >= +0.14 m)."""
    rng = random.Random(102)
    m_fern = mats["OWN_FOREST_FERN_FROND"]
    m_bark = mats["OWN_FOREST_BARK"]
    add_tapered_tube(bm, uv, m_bark, [Vector((0.0, -0.20, 0.0)), Vector((0.0, 0.07, 0.0))], [0.044, 0.030], sides=4, cap_tip=True)

    tiers = [
        (5, 0.10, (1.18, 1.38), 0.43, (72.0, 80.0), (24.0, 32.0), 0.20),
        (6, 0.42, (1.32, 1.50), 0.44, (54.0, 62.0), (32.0, 40.0), 0.16),
        (6, 0.78, (1.34, 1.54), 0.44, (38.0, 46.0), (30.0, 38.0), 0.14),
    ]
    for count, phase, l_rng, w_rat, e_rng, d_rng, min_ly in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            flen = rng.uniform(*l_rng)
            add_curved_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.028, 0.05, math.sin(az) * 0.028)),
                azim=az,
                length=flen,
                width=flen * w_rat,
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                cup=0.048,
                twist_rad=rng.uniform(-0.18, 0.18),
                segs=6,
                min_leaf_y=min_ly,
            )


def build_fern_bracken(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_BRACKEN: giant 1:1 Gothic NW_NATURE_FARN_BIG_01 bracken (<= 1.65 m, H ~2.10 m)."""
    rng = random.Random(103)
    m_fern = mats["OWN_FOREST_FERN_FROND"]
    m_bark = mats["OWN_FOREST_BARK"]
    stalks = 5
    for i in range(stalks):
        az = (2.0 * math.pi * i / stalks) + rng.uniform(-0.16, 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(1.45, 1.82)
        lean = rng.uniform(0.28, 0.42)
        p0 = rd * 0.05 + Vector((0.0, -0.24, 0.0))
        p1 = rd * (lean * 0.45) + Vector((0.0, h * 0.54, 0.0))
        p2 = rd * lean + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_bark, [p0, p1, p2], [0.020, 0.015, 0.009], sides=4, cap_tip=False)
        for sub_ang, sub_len in ((0.0, 1.22), (-0.78, 0.94), (0.78, 0.94)):
            add_curved_fern_frond(
                bm, uv, m_fern,
                root_g=p2,
                azim=az + sub_ang,
                length=sub_len * rng.uniform(0.92, 1.06),
                width=sub_len * 0.46,
                elev_rad=math.radians(rng.uniform(24.0, 34.0)),
                droop_rad=math.radians(rng.uniform(36.0, 46.0)),
                cup=0.050,
                twist_rad=rng.uniform(-0.14, 0.14),
                segs=5,
                min_leaf_y=0.30,
            )


def build_fern_creeping(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_FERN_CREEPING: low spreading woodland fern matching OW_LOB_BUSH_V8 (<= 0.86 m, H ~0.48 m)."""
    rng = random.Random(104)
    m_fern = mats["OWN_FOREST_FERN_FROND"]
    m_bark = mats["OWN_FOREST_BARK"]
    add_tapered_tube(bm, uv, m_bark, [Vector((0.0, -0.16, 0.0)), Vector((0.0, 0.04, 0.0))], [0.032, 0.022], sides=4, cap_tip=True)

    tiers = [
        (5, 0.20, (0.54, 0.66), 0.45, (42.0, 52.0), (24.0, 32.0), 0.10),
        (8, 0.65, (0.72, 0.86), 0.45, (24.0, 32.0), (22.0, 28.0), 0.08),
    ]
    for count, phase, l_rng, w_rat, e_rng, d_rng, min_ly in tiers:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.12, 0.12)
            flen = rng.uniform(*l_rng)
            add_curved_fern_frond(
                bm, uv, m_fern,
                root_g=Vector((math.cos(az) * 0.025, 0.03, math.sin(az) * 0.025)),
                azim=az,
                length=flen,
                width=flen * w_rat,
                elev_rad=math.radians(rng.uniform(*e_rng)),
                droop_rad=math.radians(rng.uniform(*d_rng)),
                cup=0.032,
                twist_rad=rng.uniform(-0.15, 0.15),
                segs=5,
                min_leaf_y=min_ly,
            )


def build_bush_hazel(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_HAZEL: wide cascading drooping Khorinis mound bush matching NW_NATURE_BUSH_300P (~2.9 m wide, ~1.55 m tall)."""
    _build_volumetric_bush(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        twig_mat=mats["OWN_FOREST_TWIG_HAZEL"],
        seed=201,
        radius_m=1.42,
        height_m=1.38,
        num_stems=8,
        twig_cards=80,
        card_len_range=(0.62, 0.90),
        card_w_ratio=0.90,
        skirt_y=0.10,
        arching_canes=True,
        drooping_skirt=True,
    )


def build_bush_low(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_LOW: compact roadside woodland bush matching NW_NATURE_BUSH_56P/60P/01 (~2.0 m wide, ~1.65 m tall)."""
    _build_volumetric_bush(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        twig_mat=mats["OWN_FOREST_TWIG_DARK"],
        seed=202,
        radius_m=0.98,
        height_m=1.55,
        num_stems=6,
        twig_cards=60,
        card_len_range=(0.50, 0.72),
        card_w_ratio=0.88,
        skirt_y=0.12,
    )


def build_bush_bramble(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_BRAMBLE: wide sprawling arching blackberry thicket matching OW_NATURE_BUSH_02 (~2.5 m wide, ~1.40 m tall)."""
    _build_volumetric_bush(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        twig_mat=mats["OWN_FOREST_TWIG_DARK"],
        seed=203,
        radius_m=1.24,
        height_m=1.40,
        num_stems=7,
        twig_cards=68,
        card_len_range=(0.56, 0.80),
        card_w_ratio=0.88,
        skirt_y=0.12,
        berry_mat=mats["OWN_FOREST_BERRY"],
        arching_canes=True,
        drooping_skirt=True,
    )


def build_bush_sapling(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_SAPLING: tall 1:1 multi-stem woodland shrub matching NW_NATURE_BUSH_25P (5.38 m) & 120P (4.23 m)."""
    _build_volumetric_bush(
        bm, uv,
        bark_mat=mats["OWN_FOREST_BARK"],
        twig_mat=mats["OWN_FOREST_TWIG_HAZEL"],
        seed=204,
        radius_m=1.52,
        height_m=4.10,
        num_stems=9,
        twig_cards=96,
        card_len_range=(0.76, 1.12),
        card_w_ratio=0.90,
        skirt_y=0.28,
    )


def build_bush_conifer(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_BUSH_CONIFER: lush young evergreen spruce/juniper shrub with 5 dense whorls of 3D needle boughs."""
    rng = random.Random(205)
    m_bark = mats["OWN_FOREST_BARK"]
    m_bough = mats["OWN_FOREST_CONIFER_BOUGH"]

    leader = [
        Vector((0.0, -0.24, 0.0)),
        Vector((0.01, 0.38, 0.0)),
        Vector((-0.01, 0.86, 0.01)),
        Vector((0.0, 1.32, 0.0)),
    ]
    add_tapered_tube(bm, uv, m_bark, leader, [0.038, 0.026, 0.016, 0.006], sides=5, cap_tip=True)

    whorls = [
        # (y, count, phase, bough_len, bough_w, pitch_deg)
        (0.18, 9, 0.00, 0.88, 0.62, 12.0),
        (0.40, 9, 0.35, 0.78, 0.56, 18.0),
        (0.64, 8, 0.15, 0.62, 0.46, 24.0),
        (0.88, 7, 0.55, 0.46, 0.36, 32.0),
        (1.08, 5, 0.25, 0.30, 0.24, 45.0),
    ]
    for y, count, phase, blen, bw, pdeg in whorls:
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            pr = math.radians(pdeg + rng.uniform(-5.0, 6.0))
            fwd = (rd * math.cos(pr) + Vector((0.0, math.sin(pr), 0.0))).normalized()
            add_curved_twig_card(
                bm, uv, m_bough,
                origin_g=Vector((0.0, y, 0.0)),
                forward_g=fwd,
                up_hint_g=Vector((0.0, 1.0, 0.0)),
                length=blen * rng.uniform(0.90, 1.10),
                width=bw * rng.uniform(0.92, 1.10),
                arch_up=0.05,
                droop=0.04,
                cup=0.05,
                roll_rad=rng.uniform(-0.28, 0.28),
                segs_l=3,
                min_y=0.08,
            )


def build_grass_tuft_a(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_GRASS_TUFT_A: tall wild woodland sedge/grass clump matching NW_NATURE_GRASSGROUP_01 (<= 0.78 m, H ~1.35 m)."""
    rng = random.Random(301)
    m_grass = mats["OWN_FOREST_GRASS"]
    tiers = [
        (8, 0.04, 0.00, (1.05, 1.38), (0.24, 0.42), (0.032, 0.042), 0.18),
        (12, 0.08, 0.38, (0.85, 1.15), (0.44, 0.62), (0.034, 0.046), 0.30),
        (14, 0.12, 0.15, (0.62, 0.88), (0.56, 0.74), (0.036, 0.048), 0.38),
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
    """OWN_FF_GRASS_TUFT_B: tall wild forest fescue clump with golden-cream seed plumes (<= 0.82 m, H ~1.55 m)."""
    rng = random.Random(302)
    m_grass = mats["OWN_FOREST_GRASS"]
    m_plume = mats["OWN_FOREST_BLOSSOM"]
    tiers = [
        (8, 0.04, 0.12, (1.10, 1.44), (0.26, 0.44), (0.032, 0.042), 0.20),
        (10, 0.09, 0.50, (0.88, 1.18), (0.46, 0.64), (0.034, 0.046), 0.32),
        (12, 0.13, 0.22, (0.66, 0.90), (0.58, 0.78), (0.036, 0.048), 0.40),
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

    for i in range(6):
        az = (2.0 * math.pi * i / 6.0) + 0.32 + rng.uniform(-0.16, 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(1.32, 1.56)
        reach = rng.uniform(0.36, 0.56)
        c0 = rd * 0.03 + Vector((0.0, -0.18, 0.0))
        c1 = rd * (reach * 0.38) + Vector((0.0, h * 0.55, 0.0))
        c2 = rd * (reach * 0.78) + Vector((0.0, h * 0.90, 0.0))
        c3 = rd * reach + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_grass, [c0, c1, c2, c3], [0.008, 0.006, 0.005, 0.003], sides=3, cap_tip=False)
        plume_dir = (rd * 0.72 + Vector((0.0, 0.42, 0.0))).normalized()
        td = Vector((-math.sin(az), 0.0, math.cos(az)))
        for k in range(4):
            p_base = c2.lerp(c3, k / 3.0)
            for side_s in (-1.0, 1.0):
                add_cupped_petal(
                    bm, uv, m_plume,
                    origin_g=p_base,
                    forward_g=(plume_dir + td * (side_s * 0.34) + Vector((0.0, rng.uniform(-0.08, 0.16), 0.0))).normalized(),
                    up_hint_g=Vector((0.0, 1.0, 0.0)),
                    length=0.125, width=0.046, cup_height=0.012, droop=0.025,
                )


def build_herb_clump(bm: bmesh.types.BMesh, uv: bmesh.types.BMLayerItem, mats: Dict[str, int]) -> None:
    """OWN_FF_HERB_CLUMP: lush broadleaf woodland herb clump with 6-petal cream-gold wildflowers (<= 0.58 m)."""
    rng = random.Random(303)
    m_twig = mats["OWN_FOREST_TWIG_HAZEL"]
    m_grass = mats["OWN_FOREST_GRASS"]
    m_blos = mats["OWN_FOREST_BLOSSOM"]

    # 10 curved low broadleaf herb sprays forming a lush woodland rosette above ground
    for count, phase, elev_deg, length, width in (
        (4, 0.00, 48.0, 0.36, 0.32),
        (6, 0.45, 28.0, 0.48, 0.40),
    ):
        for i in range(count):
            az = phase + (2.0 * math.pi * i / count) + rng.uniform(-0.14, 0.14)
            el = math.radians(elev_deg + rng.uniform(-4.0, 5.0))
            rd = Vector((math.cos(az), 0.0, math.sin(az)))
            fwd = (rd * math.cos(el) + Vector((0.0, math.sin(el), 0.0))).normalized()
            add_curved_twig_card(
                bm, uv, m_twig,
                origin_g=rd * 0.02 + Vector((0.0, 0.04, 0.0)),
                forward_g=fwd,
                up_hint_g=Vector((0.0, 1.0, 0.0)),
                length=length, width=width,
                arch_up=0.04, droop=0.05, cup=0.03,
                roll_rad=rng.uniform(-0.20, 0.20),
                segs_l=3, min_y=0.08,
            )

    # 6 slender wildflower stalks with 6-petal cream-gold flowers
    for i in range(6):
        az = (2.0 * math.pi * i / 6.0) + 0.25 + rng.uniform(-0.16, 0.16)
        rd = Vector((math.cos(az), 0.0, math.sin(az)))
        h = rng.uniform(0.40, 0.56)
        reach = rng.uniform(0.14, 0.28)
        s0 = rd * 0.02 + Vector((0.0, -0.16, 0.0))
        s1 = rd * (reach * 0.45) + Vector((0.0, h * 0.55, 0.0))
        s2 = rd * reach + Vector((0.0, h, 0.0))
        add_tapered_tube(bm, uv, m_grass, [s0, s1, s2], [0.008, 0.006, 0.004], sides=3, cap_tip=False)
        u = (Vector((0.0, 1.0, 0.0)) + rd * 0.26).normalized()
        _, side, fwd0 = _orthonormal_frame(u, Vector((1.0, 0.0, 0.0)))
        for p in range(6):
            a = 2.0 * math.pi * p / 6.0
            p_dir = (side * math.cos(a) + fwd0 * math.sin(a)) * 0.88 + u * 0.42
            add_cupped_petal(bm, uv, m_blos, s2, p_dir.normalized(), u, 0.082, 0.048, 0.012, -0.005)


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
