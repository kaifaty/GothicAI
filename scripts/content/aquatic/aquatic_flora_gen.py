"""Blender 5.x procedural 3D generator for Gothic aquatic & lakeside flora.

Replaces all 8 legacy 2002 low-poly aquatic vob meshes with sculpted, high-detail
3D botanical meshes authored via pure `bmesh` (zero `bpy.ops` mesh mutations) and
exported as glTF-binary (`.glb`, +Y up, meters) for OpenGothic `meshes.json`.

Usage:
    blender -b --factory-startup --python scripts/content/aquatic/aquatic_flora_gen.py -- \
        --out-dir /path/to/meshes/aquatic \
        --preview-dir /path/to/previews
"""
from __future__ import annotations

import argparse
import math
import random
import sys
from pathlib import Path
from typing import Dict, List, Sequence, Tuple

import bpy
import bmesh
from mathutils import Matrix, Vector


# ---------------------------------------------------------------------------
# Coordinate conversion: Gothic meters -> Blender meters
#
# Blender (bx, by, bz) --[glTF export_yup]--> (bx, bz, -by)
# --[OpenGothic gltfmesh.cpp (-x, y, z)*100]--> Gothic (-bx, bz, -by) * 100
#
# Therefore: bx = -gx, by = -gz, bz = gy gives an exact identity round-trip!
# ---------------------------------------------------------------------------

def g2b(gx: float, gy: float, gz: float) -> Vector:
    return Vector((-gx, -gz, gy))


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def get_or_create_material(name: str, preview_rgb: Tuple[float, float, float]) -> bpy.types.Material:
    mat = bpy.data.materials.get(name)
    if mat is not None:
        return mat
    mat = bpy.data.materials.new(name=name)
    if mat.node_tree is not None:
        bsdf = mat.node_tree.nodes.get("Principled BSDF")
        if bsdf is not None:
            bsdf.inputs["Base Color"].default_value = (*preview_rgb, 1.0)
            bsdf.inputs["Roughness"].default_value = 0.35
    mat.diffuse_color = (*preview_rgb, 1.0)
    # OpenGothic sound/physics material group stored in glTF material extras
    mat["group"] = "UNDEF"
    return mat


MATERIAL_PREVIEW_COLORS: Dict[str, Tuple[float, float, float]] = {
    "OWN_AQUATIC_LILYPAD": (0.24, 0.44, 0.14),
    "OWN_AQUATIC_LILYPAD_STEM": (0.18, 0.28, 0.10),
    "OWN_AQUATIC_LOTUS_WHITE": (0.94, 0.93, 0.89),
    "OWN_AQUATIC_LOTUS_RED": (0.82, 0.30, 0.40),
    "OWN_AQUATIC_LOTUS_STAMEN": (0.94, 0.72, 0.14),
    "OWN_AQUATIC_WATERGRASS": (0.26, 0.47, 0.16),
    "OWN_AQUATIC_CATTAIL_REED": (0.34, 0.20, 0.11),
    "NW_MISC_DUCKWEED_01": (0.20, 0.36, 0.10),
}


class MeshBuilder:
    """Pure-bmesh builder that accumulates multi-material geometry cleanly."""

    def __init__(self, name: str) -> None:
        self.name = name
        self.bm = bmesh.new()
        self.uv_layer = self.bm.loops.layers.uv.new("UVMap")
        self.mat_names: List[str] = []
        self._mat_index: Dict[str, int] = {}

    def mat_idx(self, mat_name: str) -> int:
        idx = self._mat_index.get(mat_name)
        if idx is None:
            idx = len(self.mat_names)
            self.mat_names.append(mat_name)
            self._mat_index[mat_name] = idx
        return idx

    def add_grid(
        self,
        verts_2d: List[List[Vector]],
        uvs_2d: List[List[Tuple[float, float]]],
        mat_name: str,
        wrap_u: bool = False,
        flip_winding: bool = False,
    ) -> None:
        """Create smooth quad strip grid from a 2D array [row][col] of Blender Vectors."""
        m_idx = self.mat_idx(mat_name)
        n_rows = len(verts_2d)
        n_cols = len(verts_2d[0])
        bm_verts = [[self.bm.verts.new(p) for p in row] for row in verts_2d]

        col_end = n_cols if wrap_u else n_cols - 1
        for r in range(n_rows - 1):
            for c in range(col_end):
                c1 = (c + 1) % n_cols
                v00 = bm_verts[r][c]
                v01 = bm_verts[r][c1]
                v11 = bm_verts[r + 1][c1]
                v10 = bm_verts[r + 1][c]
                uv00 = uvs_2d[r][c]
                uv01 = uvs_2d[r][c1] if (not wrap_u or c + 1 < n_cols) else (1.0, uvs_2d[r][0][1])
                uv11 = uvs_2d[r + 1][c1] if (not wrap_u or c + 1 < n_cols) else (1.0, uvs_2d[r + 1][0][1])
                uv10 = uvs_2d[r + 1][c]
                quad = (v00, v10, v11, v01) if flip_winding else (v00, v01, v11, v10)
                quv = (uv00, uv10, uv11, uv01) if flip_winding else (uv00, uv01, uv11, uv10)
                try:
                    face = self.bm.faces.new(quad)
                except ValueError:
                    continue
                face.material_index = m_idx
                face.smooth = True
                for loop, uv in zip(face.loops, quv):
                    loop[self.uv_layer].uv = uv

    def to_object(self, ensure_up_normals: bool = False) -> bpy.types.Object:
        if ensure_up_normals:
            self.bm.normal_update()
            for face in self.bm.faces:
                if face.normal.z < 0.0:
                    face.normal_flip()
        else:
            bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mesh = bpy.data.meshes.new(self.name)
        self.bm.to_mesh(mesh)
        self.bm.free()

        for mname in self.mat_names:
            mesh.materials.append(get_or_create_material(mname, MATERIAL_PREVIEW_COLORS[mname]))

        mesh.shade_smooth()
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.collection.objects.link(obj)
        return obj


# ---------------------------------------------------------------------------
# Botanical 3D primitives (all coordinates passed in Gothic meters gx, gy, gz)
# ---------------------------------------------------------------------------

def add_curved_stem(
    mb: MeshBuilder,
    top_g: Tuple[float, float, float],
    depth: float,
    radius_top: float,
    radius_bot: float,
    drift_x: float,
    drift_z: float,
    mat_name: str = "OWN_AQUATIC_LILYPAD_STEM",
    n_sides: int = 6,
    n_rings: int = 5,
) -> None:
    """Submerged slender organic 3D stem curving gently downward from top_g."""
    tx, ty, tz = top_g
    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []
    for ri in range(n_rings + 1):
        t = ri / n_rings
        gx = tx + drift_x * (t * t)
        gy = ty - depth * t
        gz = tz + drift_z * (t * t)
        rad = radius_top * (1.0 - t) + radius_bot * t
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for si in range(n_sides):
            a = 2.0 * math.pi * si / n_sides
            px = gx + math.cos(a) * rad
            pz = gz + math.sin(a) * rad
            row_v.append(g2b(px, gy, pz))
            row_uv.append((si / n_sides, t))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)
    mb.add_grid(verts_2d, uvs_2d, mat_name, wrap_u=True)


def add_lily_pad(
    mb: MeshBuilder,
    center_g: Tuple[float, float, float],
    radius: float,
    notch_angle: float,
    rng: random.Random,
    with_stem: bool = True,
) -> None:
    """Sculpted 3D Nymphaea floating lily pad with V-sinus cleft, upturned rim & 3D thickness."""
    cx, cy, cz = center_g
    aspect = rng.uniform(0.92, 1.07)
    rim_curl = rng.uniform(0.014, 0.026) * (0.75 + 0.35 * radius)
    lobe_phase = rng.uniform(0.0, 2.0 * math.pi)
    lobe_freq = rng.choice((5, 6, 7))
    tilt_x = rng.uniform(-0.025, 0.025)
    tilt_z = rng.uniform(-0.025, 0.025)

    # Narrow botanical Nymphaea sinus cleft (~7..13 deg half-angle) with smooth rounded lobes
    notch_half = math.radians(rng.uniform(7.5, 13.0))
    n_ang = 44
    # Radial profile: starts at r=0.002 (zero center pinhole!), gentle concave saucer,
    # upturned hydrophobic rim, and curled underside lip for visible 3D thickness from low angles!
    rings = [
        (0.002, -0.005, 0.005),
        (0.14, -0.002, 0.14),
        (0.36, 0.003, 0.36),
        (0.62, 0.008, 0.62),
        (0.84, rim_curl * 0.62, 0.84),
        (0.96, rim_curl * 0.96, 0.96),
        (1.00, rim_curl, 0.985),
        (1.012, rim_curl * 0.20 - 0.012, 1.00),
    ]

    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []

    span = 2.0 * math.pi - 2.0 * notch_half
    for r_frac, h_base, uv_v in rings:
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for ai in range(n_ang + 1):
            u = ai / n_ang
            ang = notch_angle + notch_half + u * span
            # Smooth rounded basal lobes flanking the V-cleft
            cleft_pinch = 1.0 - 0.08 * math.exp(-((u * 10.0) ** 2)) - 0.08 * math.exp(-(((1.0 - u) * 10.0) ** 2))
            # Subtle organic radial margin wave
            edge_wave = 1.0 + 0.028 * math.sin(ang * lobe_freq + lobe_phase) * (r_frac ** 1.4)
            rr = radius * r_frac * edge_wave * cleft_pinch
            lx = math.cos(ang) * rr
            lz = math.sin(ang) * rr * aspect
            # Subtle radial rib undulation across leaf surface
            rib_ripple = 0.0055 * math.sin(u * 14.0 * math.pi) * math.sin(min(r_frac, 1.0) * math.pi)
            # Cleft edges gently lift slightly above water
            cleft_lift = 0.008 * (math.exp(-((u * 7.0) ** 2)) + math.exp(-(((1.0 - u) * 7.0) ** 2))) * min(r_frac, 1.0)
            gy = cy + h_base + rib_ripple + cleft_lift + lx * tilt_x + lz * tilt_z
            row_v.append(g2b(cx + lx, gy, cz + lz))
            row_uv.append((u, uv_v))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)

    mb.add_grid(verts_2d, uvs_2d, "OWN_AQUATIC_LILYPAD", wrap_u=False)

    # Close center depression cap cleanly with a tiny fan-free inner strip
    if with_stem:
        add_curved_stem(
            mb,
            top_g=(cx, cy - 0.004, cz),
            depth=rng.uniform(0.32, 0.56),
            radius_top=0.013 + 0.006 * radius,
            radius_bot=0.009,
            drift_x=rng.uniform(-0.14, 0.14),
            drift_z=rng.uniform(-0.14, 0.14),
        )


def _add_cupped_petal(
    mb: MeshBuilder,
    origin_g: Tuple[float, float, float],
    azimuth: float,
    tilt_from_up: float,
    length: float,
    max_width: float,
    cup_depth: float,
    arch_curl: float,
    mat_name: str,
    n_u: int = 4,
    n_v: int = 5,
) -> None:
    """Sculpted doubly-curved lanceolate 3D lotus petal (or green calyx sepal)."""
    ox, oy, oz = origin_g
    ca, sa = math.cos(azimuth), math.sin(azimuth)
    # Local basis in Gothic coords:
    # radial_dir = (ca, 0, sa), tangent_dir = (-sa, 0, ca), up = (0, 1, 0)
    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []

    for vi in range(n_v + 1):
        v = vi / n_v
        # Botanical Nymphaea petal envelope: plump curved belly -> graceful pointed tip
        width_env = (math.sin(v * math.pi) ** 0.62) * (1.0 - 0.12 * v)
        if vi == n_v:
            width_env = 0.004
        elif vi == 0:
            width_env = 0.24
        half_w = 0.5 * max_width * width_env

        # Longitudinal curve: petal tilts outward from vertical, then gently curves upward/inward near tip
        local_ang = tilt_from_up + arch_curl * (v * v - 0.35 * v)
        s = v * length
        # Integrate approximate smooth arc
        rad_dist = s * math.sin(local_ang)
        up_dist = s * math.cos(local_ang)

        # Normal perpendicular to petal spine (pointing inward toward flower center)
        in_rad = -math.cos(local_ang)
        in_up = math.sin(local_ang)

        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for ui in range(n_u + 1):
            u = ui / n_u
            w_signed = (u - 0.5) * 2.0  # [-1..1]
            # Spoon-shaped transverse cupping: edges curl inward toward flower center
            cup = cup_depth * (w_signed * w_signed) * math.sin(v * math.pi)
            # Subtle central keel crease
            keel = -0.006 * (1.0 - abs(w_signed)) * math.sin(v * math.pi)
            r_eff = rad_dist + (cup + keel) * in_rad
            y_eff = up_dist + (cup + keel) * in_up
            t_eff = w_signed * half_w

            gx = ox + ca * r_eff - sa * t_eff
            gy = oy + y_eff
            gz = oz + sa * r_eff + ca * t_eff
            row_v.append(g2b(gx, gy, gz))
            row_uv.append((u, v))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)

    mb.add_grid(verts_2d, uvs_2d, mat_name, wrap_u=False)


def add_lotus_blossom(
    mb: MeshBuilder,
    center_g: Tuple[float, float, float],
    scale: float,
    petal_mat: str,
    rng: random.Random,
    is_bud: bool = False,
) -> None:
    """Full sculpted 3D multi-tier Nymphaea blossom (sepals + 3 petal tiers + golden stamens)."""
    cx, cy, cz = center_g
    rot0 = rng.uniform(0.0, 2.0 * math.pi)

    # 1. Submerged stem
    add_curved_stem(
        mb,
        top_g=(cx, cy - 0.01, cz),
        depth=rng.uniform(0.30, 0.52),
        radius_top=0.015 * scale,
        radius_bot=0.010 * scale,
        drift_x=rng.uniform(-0.10, 0.10),
        drift_z=rng.uniform(-0.10, 0.10),
    )

    if is_bud:
        # Half-open pointed bud: 4 green outer sepals + 6 tightly cupped petals
        for i in range(4):
            a = rot0 + i * (2.0 * math.pi / 4.0) + rng.uniform(-0.08, 0.08)
            _add_cupped_petal(
                mb, (cx, cy + 0.008, cz), a,
                tilt_from_up=math.radians(32.0 + rng.uniform(-3.0, 4.0)),
                length=0.19 * scale, max_width=0.082 * scale,
                cup_depth=0.022 * scale, arch_curl=-0.38,
                mat_name="OWN_AQUATIC_LILYPAD_STEM", n_u=3, n_v=4,
            )
        for i in range(6):
            a = rot0 + 0.52 + i * (2.0 * math.pi / 6.0) + rng.uniform(-0.06, 0.06)
            _add_cupped_petal(
                mb, (cx, cy + 0.014, cz), a,
                tilt_from_up=math.radians(20.0 + rng.uniform(-3.0, 3.0)),
                length=0.22 * scale, max_width=0.095 * scale,
                cup_depth=0.026 * scale, arch_curl=-0.42,
                mat_name=petal_mat, n_u=4, n_v=5,
            )
        return

    # 2. Outer green calyx (4 pointed sepals resting near waterline)
    for i in range(4):
        a = rot0 + i * (2.0 * math.pi / 4.0) + rng.uniform(-0.08, 0.08)
        _add_cupped_petal(
            mb, (cx, cy + 0.004, cz), a,
            tilt_from_up=math.radians(76.0 + rng.uniform(-3.0, 4.0)),
            length=0.23 * scale, max_width=0.088 * scale,
            cup_depth=0.016 * scale, arch_curl=-0.16,
            mat_name="OWN_AQUATIC_LILYPAD_STEM", n_u=3, n_v=4,
        )

    # 3. Three staggered tiers of cupped, doubly-curved 3D petals (22 petals total)
    # Flared open enough to reveal the glowing golden stamen crown from 3/4 view!
    tiers = [
        # (count, angle_offset, tilt_deg, length, max_width, cup_depth, arch_curl, y_off)
        (8, 0.20, 70.0, 0.260, 0.114, 0.025, -0.26, 0.010),
        (8, 0.59, 49.0, 0.240, 0.102, 0.028, -0.32, 0.018),
        (6, 0.96, 28.0, 0.195, 0.084, 0.026, -0.36, 0.026),
    ]
    for count, a_off, tilt_deg, plen, pwid, cup, curl, y_off in tiers:
        for i in range(count):
            a = rot0 + a_off + i * (2.0 * math.pi / count) + rng.uniform(-0.09, 0.09)
            jitter = rng.uniform(0.93, 1.07)
            _add_cupped_petal(
                mb,
                (cx + math.cos(a) * 0.016 * scale, cy + y_off * scale, cz + math.sin(a) * 0.016 * scale),
                a,
                tilt_from_up=math.radians(tilt_deg + rng.uniform(-4.5, 4.5)),
                length=plen * scale * jitter,
                max_width=pwid * scale * jitter,
                cup_depth=cup * scale,
                arch_curl=curl + rng.uniform(-0.06, 0.06),
                mat_name=petal_mat,
                n_u=4,
                n_v=7,
            )

    # 4. Golden central receptacle dome
    n_s = 10
    dome_rings = [(0.004, 0.088), (0.032, 0.084), (0.056, 0.064), (0.062, 0.030)]
    d_verts: List[List[Vector]] = []
    d_uvs: List[List[Tuple[float, float]]] = []
    for ri, (rr, hh) in enumerate(dome_rings):
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for si in range(n_s):
            a = 2.0 * math.pi * si / n_s
            row_v.append(g2b(cx + math.cos(a) * rr * scale, cy + hh * scale, cz + math.sin(a) * rr * scale))
            row_uv.append((si / n_s, 1.0 - ri / (len(dome_rings) - 1)))
        d_verts.append(row_v)
        d_uvs.append(row_uv)
    mb.add_grid(d_verts, d_uvs, "OWN_AQUATIC_LOTUS_STAMEN", wrap_u=True)

    # 5. Two concentric rings of sculpted golden stamens arching around the heart
    for ring_idx, (n_st, r_base, tilt_d, st_len, st_w) in enumerate([
        (14, 0.048, 28.0, 0.118, 0.019),
        (9, 0.030, 14.0, 0.102, 0.017),
    ]):
        for i in range(n_st):
            a = rot0 + ring_idx * 0.35 + i * (2.0 * math.pi / n_st) + rng.uniform(-0.1, 0.1)
            _add_cupped_petal(
                mb,
                (cx + math.cos(a) * r_base * scale, cy + 0.032 * scale, cz + math.sin(a) * r_base * scale),
                a,
                tilt_from_up=math.radians(tilt_d + rng.uniform(-5.0, 5.0)),
                length=st_len * scale * rng.uniform(0.88, 1.12),
                max_width=st_w * scale,
                cup_depth=0.004 * scale,
                arch_curl=-0.45,
                mat_name="OWN_AQUATIC_LOTUS_STAMEN",
                n_u=2,
                n_v=3,
            )


def add_v_blade(
    mb: MeshBuilder,
    root_g: Tuple[float, float, float],
    azimuth: float,
    length: float,
    base_width: float,
    start_tilt_deg: float,
    droop_deg: float,
    v_depth: float,
    twist_rad: float = 0.0,
    mat_name: str = "OWN_AQUATIC_WATERGRASS",
    n_seg: int = 6,
) -> None:
    """Sculpted 3D V-ribbed arching sword/sedge/reed leaf blade tapering to a sharp tip."""
    rx, ry, rz = root_g
    ca, sa = math.cos(azimuth), math.sin(azimuth)
    # 3 vertices across width (left margin, central midrib keel, right margin) for crisp 3D V-fold!
    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []

    cur_r = 0.0
    cur_y = 0.0
    ds = length / n_seg
    start_tilt = math.radians(start_tilt_deg)
    droop = math.radians(droop_deg)

    for si in range(n_seg + 1):
        t = si / n_seg
        ang = start_tilt + droop * (t ** 1.45)
        if si > 0:
            prev_t = (si - 0.5) / n_seg
            mid_ang = start_tilt + droop * (prev_t ** 1.45)
            cur_r += ds * math.sin(mid_ang)
            cur_y += ds * math.cos(mid_ang)

        # Botanical sword-blade taper: slight swell above sheath, then smooth taper to sharp spear tip
        w_env = (1.0 - t * t) * (0.85 + 0.30 * math.sin(min(t * 2.2, 1.0) * math.pi * 0.5))
        if si == n_seg:
            w_env = 0.015
        half_w = 0.5 * base_width * max(w_env, 0.01)

        # Twist blade subtly along its axis
        tw = twist_rad * t
        ctw, stw = math.cos(tw), math.sin(tw)
        # Normal perpendicular to blade spine
        nr = -math.cos(ang)
        ny = math.sin(ang)

        keel_d = v_depth * math.sin((1.0 - t * 0.85) * math.pi * 0.5)
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for u_idx, (u_val, side, depth_sign) in enumerate([(0.0, -1.0, 1.0), (0.5, 0.0, -1.0), (1.0, 1.0, 1.0)]):
            lat = side * half_w * ctw
            norm_off = depth_sign * keel_d * 0.5 + side * half_w * stw * 0.35
            r_eff = cur_r + norm_off * nr
            y_eff = cur_y + norm_off * ny
            gx = rx + ca * r_eff - sa * lat
            gy = ry + y_eff
            gz = rz + sa * r_eff + ca * lat
            row_v.append(g2b(gx, gy, gz))
            row_uv.append((u_val, t))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)

    mb.add_grid(verts_2d, uvs_2d, mat_name, wrap_u=False)


def add_cattail_stalk(
    mb: MeshBuilder,
    root_g: Tuple[float, float, float],
    height: float,
    lean_azimuth: float,
    lean_amount: float,
    has_spike: bool,
    rng: random.Random,
) -> None:
    """Slender 3D cylindrical reed stalk + optional velvety chocolate-brown Typha cattail spike."""
    rx, ry, rz = root_g
    ca, sa = math.cos(lean_azimuth), math.sin(lean_azimuth)
    n_sides = 6
    n_seg = 6
    r_bot = rng.uniform(0.014, 0.020)
    r_top = rng.uniform(0.007, 0.010)

    def spine(t: float) -> Tuple[float, float, float]:
        bend = lean_amount * (t * t)
        return (rx + ca * bend, ry + height * t, rz + sa * bend)

    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []
    for si in range(n_seg + 1):
        t = si / n_seg
        cx, cy, cz = spine(t)
        rad = r_bot * (1.0 - t) + r_top * t
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for k in range(n_sides):
            a = 2.0 * math.pi * k / n_sides
            row_v.append(g2b(cx + math.cos(a) * rad, cy, cz + math.sin(a) * rad))
            row_uv.append((k / n_sides, t))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)
    mb.add_grid(verts_2d, uvs_2d, "OWN_AQUATIC_WATERGRASS", wrap_u=True)

    if not has_spike:
        return

    # Velvety cylindrical Typha cattail spike near top (t = 0.78..0.93)
    t0 = rng.uniform(0.75, 0.81)
    t1 = min(t0 + rng.uniform(0.11, 0.16), 0.94)
    spike_r = rng.uniform(0.026, 0.036)
    profile = [
        (0.00, 0.25),
        (0.10, 0.88),
        (0.28, 1.00),
        (0.72, 1.00),
        (0.90, 0.88),
        (1.00, 0.22),
    ]
    sp_v: List[List[Vector]] = []
    sp_uv: List[List[Tuple[float, float]]] = []
    n_sp = 8
    for frac, r_mul in profile:
        t = t0 + (t1 - t0) * frac
        cx, cy, cz = spine(t)
        rad = spike_r * r_mul
        row_v = []
        row_uv = []
        for k in range(n_sp):
            a = 2.0 * math.pi * k / n_sp
            row_v.append(g2b(cx + math.cos(a) * rad, cy, cz + math.sin(a) * rad))
            row_uv.append((k / n_sp, frac))
        sp_v.append(row_v)
        sp_uv.append(row_uv)
    mb.add_grid(sp_v, sp_uv, "OWN_AQUATIC_CATTAIL_REED", wrap_u=True)


# ---------------------------------------------------------------------------
# Cluster / Asset Generators (exact Gothic bboxes & waterlines)
# ---------------------------------------------------------------------------

def _scatter_non_overlapping(
    centers: List[Tuple[float, float, float]],
    x_rad: float,
    z_rad: float,
    count: int,
    r_min: float,
    r_max: float,
    rng: random.Random,
    sub_colonies: Sequence[Tuple[float, float, float]],
    gap_factor: float = 0.86,
) -> List[Tuple[float, float, float]]:
    """Organic colony-biased scatter with soft non-overlapping spacing."""
    placed = list(centers)
    for _ in range(count * 35):
        if len(placed) >= count:
            break
        col_x, col_z, spread = rng.choice(sub_colonies)
        ang = rng.uniform(0.0, 2.0 * math.pi)
        dist = spread * (rng.random() ** 0.65)
        x = col_x + math.cos(ang) * dist
        z = col_z + math.sin(ang) * dist
        if abs(x) > x_rad or abs(z) > z_rad:
            continue
        rad = rng.uniform(r_min, r_max)
        ok = True
        for px, pz, pr in placed:
            d = math.hypot(x - px, z - pz)
            if d < (rad + pr) * gap_factor:
                ok = False
                break
        if ok:
            placed.append((x, z, rad))
    return placed


def build_waterlily_cluster(
    name: str,
    pad_y: float,
    x_extent: float,
    z_extent: float,
    pad_count: int,
    blossom_positions: Sequence[Tuple[float, float, float]],
    bud_positions: Sequence[Tuple[float, float, float]],
    sub_colonies: Sequence[Tuple[float, float, float]],
    petal_mat: str,
    seed: int,
) -> bpy.types.Object:
    rng = random.Random(seed)
    mb = MeshBuilder(name)

    # Place blossoms & buds first so we keep tiny clearings around them for realistic framing
    reserved: List[Tuple[float, float, float]] = []
    for bx, bz, bscale in blossom_positions:
        add_lotus_blossom(mb, (bx, pad_y + 0.008, bz), bscale, petal_mat, rng, is_bud=False)
        reserved.append((bx, bz, 0.28 * bscale))
    for bx, bz, bscale in bud_positions:
        add_lotus_blossom(mb, (bx, pad_y + 0.008, bz), bscale, petal_mat, rng, is_bud=True)
        reserved.append((bx, bz, 0.18 * bscale))

    # Scatter sculpted 3D lily pads organically around the blossoms and sub-colonies
    all_pads = _scatter_non_overlapping(
        reserved,
        x_rad=x_extent - 0.75,
        z_rad=z_extent - 0.75,
        count=len(reserved) + pad_count,
        r_min=0.38,
        r_max=0.92,
        rng=rng,
        sub_colonies=sub_colonies,
        gap_factor=0.97,
    )
    for px, pz, prad in all_pads[len(reserved):]:
        # Tiny vertical variation (±4 mm) so adjacent leaves sit organically on water meniscus
        py = pad_y + rng.uniform(-0.004, 0.005)
        add_lily_pad(mb, (px, py, pz), prad, rng.uniform(0.0, 2.0 * math.pi), rng, with_stem=True)

    return mb.to_object()


def build_nw_waterlili_white_32p() -> bpy.types.Object:
    # Exact Gothic bbox: [-6.68, -0.41, -6.77] .. [+6.68, +0.41, +6.77], padY = -0.405 m
    # Original blossoms in [-1.6..+2.1, -3.2..+1.3] — keep prominent lush white blooms right there!
    blossoms = [
        (0.15, -0.55, 1.35),
        (-1.45, -1.65, 1.25),
        (1.75, -2.10, 1.30),
        (1.25, 1.05, 1.22),
        (-0.85, 1.65, 1.18),
        (-3.25, -0.45, 1.15),
        (3.15, 0.65, 1.15),
    ]
    buds = [
        (-0.45, -2.45, 1.05),
        (2.35, -0.65, 1.00),
        (-2.10, 2.40, 1.02),
    ]
    colonies = [
        (0.2, -0.6, 3.0),
        (-2.8, -1.4, 2.8),
        (2.8, 1.2, 2.9),
        (-1.2, 2.8, 2.6),
        (2.2, -3.0, 2.5),
    ]
    return build_waterlily_cluster(
        "NW_NATURE_WATERLILI_WHITE_32P",
        pad_y=-0.313,
        x_extent=6.4,
        z_extent=6.4,
        pad_count=36,
        blossom_positions=blossoms,
        bud_positions=buds,
        sub_colonies=colonies,
        petal_mat="OWN_AQUATIC_LOTUS_WHITE",
        seed=202601,
    )


def build_nw_waterlili_white_64p() -> bpy.types.Object:
    # Exact Gothic bbox: [-10.81, -0.44, -10.20] .. [+10.81, +0.44, +10.20], padY = -0.435 m
    blossoms = [
        (0.4, -0.5, 1.40),
        (-3.2, -2.4, 1.32),
        (3.6, -2.8, 1.30),
        (-3.8, 2.9, 1.28),
        (3.4, 3.1, 1.35),
        (-0.8, 4.2, 1.20),
        (0.9, -4.4, 1.22),
        (-6.2, -0.5, 1.18),
        (6.4, 0.6, 1.20),
        (-5.2, -4.8, 1.15),
        (5.1, 5.2, 1.16),
    ]
    buds = [
        (-1.6, -1.8, 1.05),
        (2.1, 1.5, 1.08),
        (-4.8, 1.2, 1.00),
        (4.8, -1.4, 1.02),
        (0.2, 6.4, 1.00),
    ]
    colonies = [
        (0.0, 0.0, 4.2),
        (-5.2, -3.2, 4.0),
        (5.4, -3.0, 4.0),
        (-4.8, 4.2, 4.0),
        (5.0, 4.4, 4.0),
        (0.0, -6.2, 3.4),
        (0.0, 6.2, 3.4),
    ]
    return build_waterlily_cluster(
        "NW_NATURE_WATERLILI_WHITE_64P",
        pad_y=-0.343,
        x_extent=10.2,
        z_extent=9.6,
        pad_count=58,
        blossom_positions=blossoms,
        bud_positions=buds,
        sub_colonies=colonies,
        petal_mat="OWN_AQUATIC_LOTUS_WHITE",
        seed=202602,
    )


def build_nw_waterlili_red_32p() -> bpy.types.Object:
    # Exact Gothic bbox: [-5.41, -0.38, -5.57] .. [+5.41, +0.38, +5.57], padY = -0.375 m
    # Original blossoms near [-1.4..+2.3, +0.2..+3.7]
    blossoms = [
        (0.35, 1.45, 1.38),
        (-1.15, 0.65, 1.28),
        (1.85, 2.25, 1.32),
        (-0.35, 3.10, 1.24),
        (1.65, -0.85, 1.22),
        (-2.35, -1.45, 1.18),
        (0.15, -2.55, 1.20),
    ]
    buds = [
        (0.95, 0.55, 1.06),
        (-1.75, 2.15, 1.02),
        (2.45, 0.45, 1.04),
    ]
    colonies = [
        (0.4, 1.5, 2.8),
        (-2.0, -1.2, 2.6),
        (2.2, -1.4, 2.5),
        (-1.6, 2.4, 2.4),
    ]
    return build_waterlily_cluster(
        "NW_NATURE_WATERLILI_RED_32P",
        pad_y=-0.312,
        x_extent=5.2,
        z_extent=5.3,
        pad_count=30,
        blossom_positions=blossoms,
        bud_positions=buds,
        sub_colonies=colonies,
        petal_mat="OWN_AQUATIC_LOTUS_RED",
        seed=202603,
    )


def build_nw_plant_02() -> bpy.types.Object:
    """Sculpted 3D V-ribbed sword-iris / shoreline fan rosette (NW_NATURE_PLANT_02).

    Exact Gothic bbox: X[-1.88..+1.52], Y[-0.19..+1.36], Z[-1.61..+1.89] m.
    Visible directly behind Xardas's white lilies in the user's screenshot!
    """
    rng = random.Random(202604)
    mb = MeshBuilder("NW_NATURE_PLANT_02")

    # Three tightly clustered organic root crowns centered around Gothic (-0.16, -0.18, +0.12)
    crowns = [
        (-0.16, -0.18, 0.12, 24, 1.00),
        (0.28, -0.16, -0.22, 13, 0.86),
        (-0.52, -0.16, 0.36, 13, 0.84),
    ]
    for cx, cy, cz, n_leaves, sc in crowns:
        for i in range(n_leaves):
            # Golden-angle phyllotaxis so leaves radiate naturally with zero X-card symmetry!
            az = i * 2.399963 + rng.uniform(-0.18, 0.18)
            layer = i / max(n_leaves - 1, 1)  # 0 = inner upright spear, 1 = outer arching blade
            r_off = 0.04 + 0.16 * layer
            rx = cx + math.cos(az) * r_off
            rz = cz + math.sin(az) * r_off
            length = (0.95 + 0.72 * layer) * sc * rng.uniform(0.90, 1.12)
            start_tilt = 10.0 + 38.0 * layer + rng.uniform(-5.0, 5.0)
            droop = 22.0 + 42.0 * layer + rng.uniform(-6.0, 8.0)
            width = (0.14 + 0.08 * (1.0 - 0.35 * layer)) * sc * rng.uniform(0.88, 1.14)
            add_v_blade(
                mb,
                root_g=(rx, cy, rz),
                azimuth=az,
                length=length,
                base_width=width,
                start_tilt_deg=start_tilt,
                droop_deg=droop,
                v_depth=0.036 * sc,
                twist_rad=rng.uniform(-0.35, 0.35),
                n_seg=9,
            )
    return mb.to_object()


def _add_sedge_tussock(
    mb: MeshBuilder,
    center_g: Tuple[float, float, float],
    radius: float,
    height_min: float,
    height_max: float,
    blade_count: int,
    blade_width: float,
    rng: random.Random,
) -> None:
    cx, cy, cz = center_g
    for i in range(blade_count):
        az = i * 2.399963 + rng.uniform(-0.22, 0.22)
        layer = i / max(blade_count - 1, 1)
        rr = radius * (layer ** 0.7) * rng.uniform(0.75, 1.05)
        rx = cx + math.cos(az) * rr
        rz = cz + math.sin(az) * rr
        length = rng.uniform(height_min, height_max) * (0.85 + 0.30 * layer)
        start_tilt = 6.0 + 30.0 * layer + rng.uniform(-5.0, 5.0)
        droop = 20.0 + 48.0 * layer + rng.uniform(-8.0, 10.0)
        add_v_blade(
            mb,
            root_g=(rx, cy, rz),
            azimuth=az,
            length=length,
            base_width=blade_width * rng.uniform(0.82, 1.18),
            start_tilt_deg=start_tilt,
            droop_deg=droop,
            v_depth=blade_width * 0.24,
            twist_rad=rng.uniform(-0.45, 0.45),
            n_seg=8,
        )


def build_nw_watergrass_02_100p() -> bpy.types.Object:
    """Lakeside emergent watergrass & sedge patch (NW_NATURE_WATERGRASS_02_100P).

    Exact Gothic bbox: [-3.63, -1.74, -4.34] .. [+3.63, +1.75, +4.34] m.
    Roots extend down to -1.45 m so plants remain anchored on sloped pond floors.
    """
    rng = random.Random(202605)
    mb = MeshBuilder("NW_NATURE_WATERGRASS_02_100P")

    tussocks = [
        (0.0, -1.30, 0.2, 0.65, 2.35, 3.05, 30),
        (-1.75, -1.35, -1.55, 0.58, 2.15, 2.85, 24),
        (1.80, -1.35, -1.85, 0.55, 2.10, 2.80, 22),
        (-1.60, -1.35, 1.95, 0.58, 2.15, 2.90, 24),
        (1.65, -1.30, 1.85, 0.55, 2.20, 2.85, 22),
        (-0.20, -1.40, -3.05, 0.48, 2.05, 2.65, 18),
        (0.35, -1.40, 3.15, 0.48, 2.05, 2.65, 18),
    ]
    for tx, ty, tz, rad, hmin, hmax, count in tussocks:
        _add_sedge_tussock(mb, (tx, ty, tz), rad, hmin, hmax, count, blade_width=0.068, rng=rng)
        # Add 2 slender rush culms per tussock
        for _ in range(2):
            add_cattail_stalk(
                mb,
                root_g=(tx + rng.uniform(-rad * 0.4, rad * 0.4), ty, tz + rng.uniform(-rad * 0.4, rad * 0.4)),
                height=rng.uniform(hmin * 0.92, hmax * 0.96),
                lean_azimuth=rng.uniform(0.0, 2.0 * math.pi),
                lean_amount=rng.uniform(0.18, 0.45),
                has_spike=False,
                rng=rng,
            )
    return mb.to_object()


def build_nw_watergrass_56p() -> bpy.types.Object:
    """Wide Jarkendar / Old World swamp sedge stand (NW_NATURE_WATERGRASS_56P).

    Exact Gothic bbox: [-9.73, -4.79, -12.02] .. [+7.11, +4.43, +11.40] m.
    """
    rng = random.Random(202606)
    mb = MeshBuilder("NW_NATURE_WATERGRASS_56P")

    # 13 broad swamp tussocks covering the original asymmetric footprint
    tussocks = [
        (-1.2, -3.2, -0.4, 1.45, 5.4, 7.2, 26),
        (-5.2, -3.5, -5.8, 1.35, 5.2, 6.8, 22),
        (2.8, -3.4, -6.2, 1.30, 5.0, 6.6, 20),
        (-6.0, -3.6, 1.5, 1.35, 5.1, 6.7, 22),
        (3.8, -3.4, 1.2, 1.30, 5.0, 6.6, 20),
        (-4.5, -3.5, 7.4, 1.25, 4.9, 6.5, 20),
        (3.2, -3.5, 7.2, 1.25, 4.9, 6.4, 20),
        (-1.0, -3.6, -9.2, 1.15, 4.7, 6.2, 18),
        (-0.8, -3.6, 9.0, 1.15, 4.7, 6.2, 18),
        (-7.6, -3.7, -2.5, 1.10, 4.6, 6.0, 16),
        (5.2, -3.7, -2.2, 1.10, 4.6, 6.0, 16),
        (-2.2, -3.3, 3.8, 1.25, 5.1, 6.8, 20),
        (1.4, -3.3, -3.6, 1.25, 5.1, 6.8, 20),
    ]
    for tx, ty, tz, rad, hmin, hmax, count in tussocks:
        _add_sedge_tussock(mb, (tx, ty, tz), rad, hmin, hmax, count, blade_width=0.22, rng=rng)
    return mb.to_object()


def build_ow_bush_reed_v1() -> bpy.types.Object:
    """Tall shoreline Typha cattail & marsh reed stand (OW_LOB_BUSH_REED_V1).

    Exact Gothic bbox: [-2.50, 0.0, -3.74] .. [+2.64, +4.38, +3.94] m.
    """
    rng = random.Random(202607)
    mb = MeshBuilder("OW_LOB_BUSH_REED_V1")

    colonies = [
        (0.0, -0.08, 0.0, 0.85, 6, 4, 24),
        (-1.25, -0.08, -1.95, 0.72, 5, 3, 20),
        (1.30, -0.08, -1.65, 0.72, 5, 3, 20),
        (-1.15, -0.08, 2.05, 0.75, 6, 3, 20),
        (1.25, -0.08, 1.90, 0.72, 5, 3, 20),
    ]
    for cx, cy, cz, rad, n_stalks, n_cattails, n_blades in colonies:
        for i in range(n_stalks):
            a = rng.uniform(0.0, 2.0 * math.pi)
            rr = rad * (rng.random() ** 0.6)
            add_cattail_stalk(
                mb,
                root_g=(cx + math.cos(a) * rr, cy, cz + math.sin(a) * rr),
                height=rng.uniform(2.75, 4.25),
                lean_azimuth=rng.uniform(0.0, 2.0 * math.pi),
                lean_amount=rng.uniform(0.15, 0.48),
                has_spike=(i < n_cattails),
                rng=rng,
            )
        _add_sedge_tussock(mb, (cx, cy, cz), rad * 0.95, 1.65, 3.05, n_blades, blade_width=0.11, rng=rng)
    return mb.to_object()


def build_ow_bush_water_v1() -> bpy.types.Object:
    """Broad-leaf riparian water bush / marsh flag (OW_LOB_BUSH_WATER_V1).

    Exact Gothic bbox: X[-3.86..+0.38], Y[-0.02..+2.48], Z[-1.49..+1.86] m.
    Note asymmetric Gothic X centered near -1.74 m — handled cleanly via g2b().
    """
    rng = random.Random(202608)
    mb = MeshBuilder("OW_LOB_BUSH_WATER_V1")

    clumps = [
        (-1.74, -0.04, 0.15, 0.75, 1.65, 2.42, 30, 3),
        (-2.95, -0.04, -0.45, 0.62, 1.45, 2.15, 24, 2),
        (-0.55, -0.04, 0.65, 0.60, 1.40, 2.10, 22, 2),
        (-2.10, -0.04, 0.95, 0.58, 1.35, 2.05, 20, 1),
    ]
    for cx, cy, cz, rad, hmin, hmax, n_blades, n_stalks in clumps:
        _add_sedge_tussock(mb, (cx, cy, cz), rad, hmin, hmax, n_blades, blade_width=0.14, rng=rng)
        for i in range(n_stalks):
            a = rng.uniform(0.0, 2.0 * math.pi)
            rr = rad * 0.5 * rng.random()
            add_cattail_stalk(
                mb,
                root_g=(cx + math.cos(a) * rr, cy, cz + math.sin(a) * rr),
                height=rng.uniform(1.85, 2.40),
                lean_azimuth=rng.uniform(0.0, 2.0 * math.pi),
                lean_amount=rng.uniform(0.15, 0.35),
                has_spike=(i == 0),
                rng=rng,
            )
    return mb.to_object()


def _add_flat_duckweed_disk(
    mb: MeshBuilder,
    center_g: Tuple[float, float, float],
    radius: float,
    rng: random.Random,
) -> None:
    """Flat, smoothly subdivided organic duckweed patch resting strictly on water film."""
    cx, cy, cz = center_g
    n_ang = 18
    rings = (0.01, 0.38, 0.72, 1.00)
    phase = rng.uniform(0.0, 2.0 * math.pi)
    lobe_f = rng.choice((4, 5, 6))
    aspect = rng.uniform(0.84, 1.18)
    # Match Gothic's original NW_MISC_DUCKWEED_01 UV scale (~2.5 m per tile)
    uv_scale = 0.40

    verts_2d: List[List[Vector]] = []
    uvs_2d: List[List[Tuple[float, float]]] = []
    for rf in rings:
        row_v: List[Vector] = []
        row_uv: List[Tuple[float, float]] = []
        for ai in range(n_ang):
            ang = 2.0 * math.pi * ai / n_ang
            wobble = 1.0 + 0.14 * math.sin(ang * lobe_f + phase) * (rf ** 1.2)
            rr = radius * rf * wobble
            gx = cx + math.cos(ang) * rr
            gz = cz + math.sin(ang) * rr * aspect
            row_v.append(g2b(gx, cy, gz))
            # Soft radial UV inset near outer boundary keeps organic texture coverage
            row_uv.append((0.5 + (gx - cx) * uv_scale, 0.5 + (gz - cz) * uv_scale))
        verts_2d.append(row_v)
        uvs_2d.append(row_uv)
    mb.add_grid(verts_2d, uvs_2d, "NW_MISC_DUCKWEED_01", wrap_u=True)


def build_nw_duckweed_72p() -> bpy.types.Object:
    """Flat, water-hugging duckweed colony replacing 2002 28.4 cm pyramid tents (NW_NATURE_DUCKWEED_72P).

    Places 9 organic flat floating mats at the exact centers of the original 9 Gothic patches
    at y = -0.105 m (+1.3 cm above calm lake water, strictly beneath floating 3D lily pads).
    """
    rng = random.Random(202609)
    mb = MeshBuilder("NW_NATURE_DUCKWEED_72P")
    # Exact 9 patch centers converted from base GLB (gx = -base_x/100, gz = base_z/100)
    centers = [
        (6.23, 3.75, 2.55),
        (6.36, 8.73, 2.50),
        (5.07, -0.43, 2.45),
        (1.38, 4.30, 2.65),
        (1.36, 9.10, 2.55),
        (0.00, 0.00, 2.60),
        (3.27, 7.08, 2.50),
        (3.14, 2.11, 2.55),
        (1.97, -2.08, 2.45),
    ]
    for cx, cz, rad in centers:
        _add_flat_duckweed_disk(mb, (cx, -0.107, cz), rad, rng)
    return mb.to_object(ensure_up_normals=True)


def build_nw_duckweed_144p() -> bpy.types.Object:
    """Flat, water-hugging wide duckweed colony (NW_NATURE_DUCKWEED_144P)."""
    rng = random.Random(202610)
    mb = MeshBuilder("NW_NATURE_DUCKWEED_144P")
    for iz in range(3):
        for ix in range(6):
            cx = -18.5 + ix * 7.4 + rng.uniform(-1.2, 1.2)
            cz = -9.5 + iz * 9.5 + rng.uniform(-1.4, 1.4)
            _add_flat_duckweed_disk(mb, (cx, -0.107, cz), rng.uniform(3.4, 4.4), rng)
    return mb.to_object(ensure_up_normals=True)


BUILDERS = {
    "NW_NATURE_WATERLILI_WHITE_32P": build_nw_waterlili_white_32p,
    "NW_NATURE_WATERLILI_WHITE_64P": build_nw_waterlili_white_64p,
    "NW_NATURE_WATERLILI_RED_32P": build_nw_waterlili_red_32p,
    "NW_NATURE_DUCKWEED_72P": build_nw_duckweed_72p,
    "NW_NATURE_DUCKWEED_144P": build_nw_duckweed_144p,
    "NW_NATURE_PLANT_02": build_nw_plant_02,
    "NW_NATURE_WATERGRASS_02_100P": build_nw_watergrass_02_100p,
    "NW_NATURE_WATERGRASS_56P": build_nw_watergrass_56p,
    "OW_LOB_BUSH_REED_V1": build_ow_bush_reed_v1,
    "OW_LOB_BUSH_WATER_V1": build_ow_bush_water_v1,
}


# ---------------------------------------------------------------------------
# Export & Workbench Preview Rendering
# ---------------------------------------------------------------------------

def export_glb(obj: bpy.types.Object, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    for o in bpy.data.objects:
        o.select_set(o == obj)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(
        filepath=str(out_path),
        export_format="GLB",
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_normals=True,
        export_texcoords=True,
        export_materials="EXPORT",
        export_extras=True,
    )


def render_workbench_preview(obj: bpy.types.Object, out_png: Path, cam_dir: Vector, dist_mul: float = 1.65) -> None:
    """Fast headless Workbench preview render (solid shaded + cavities + material colors)."""
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.render.resolution_x = 960
    scene.render.resolution_y = 720
    scene.render.image_settings.file_format = "PNG"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.show_cavity = True
    scene.display.shading.cavity_type = "BOTH"

    # Compute world bounding box
    pts = [obj.matrix_world @ Vector(corner) for corner in obj.bound_box]
    bmin = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    bmax = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    center = 0.5 * (bmin + bmax)
    radius = max((bmax - bmin).length * 0.5, 0.25)

    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 45.0
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    scene.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    direction = cam_dir.normalized()
    cam_obj.location = center + direction * (radius * dist_mul)
    rot_quat = (center - cam_obj.location).to_track_quat("-Z", "Y")
    cam_obj.rotation_euler = rot_quat.to_euler()

    out_png.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)

    bpy.data.objects.remove(cam_obj, do_unlink=True)
    bpy.data.cameras.remove(cam_data, do_unlink=True)


def main() -> None:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(description="Generate 3D aquatic flora GLBs in Blender.")
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--preview-dir", type=Path, default=None)
    parser.add_argument("--only", nargs="*", default=None)
    args = parser.parse_args(argv)

    targets = args.only if args.only else list(BUILDERS.keys())
    args.out_dir.mkdir(parents=True, exist_ok=True)

    preview_meshes = {
        "NW_NATURE_WATERLILI_WHITE_32P": (Vector((1.0, -1.2, 0.85)), 1.35),
        "NW_NATURE_WATERLILI_RED_32P": (Vector((1.0, -1.2, 0.85)), 1.35),
        "NW_NATURE_PLANT_02": (Vector((1.1, -1.1, 0.65)), 1.65),
        "NW_NATURE_WATERGRASS_02_100P": (Vector((1.2, -1.2, 0.55)), 1.55),
        "OW_LOB_BUSH_REED_V1": (Vector((1.2, -1.2, 0.45)), 1.65),
        "OW_LOB_BUSH_WATER_V1": (Vector((1.2, -1.2, 0.55)), 1.65),
    }

    for name in targets:
        if name not in BUILDERS:
            raise SystemExit(f"Unknown aquatic mesh: {name}")
        clear_scene()
        obj = BUILDERS[name]()
        mesh = obj.data
        verts = len(mesh.vertices)
        polys = len(mesh.polygons)
        out_glb = args.out_dir / f"{name}.glb"
        export_glb(obj, out_glb)
        print(f"[aquatic_flora_gen] {name}: verts={verts}, faces={polys}, size={out_glb.stat().st_size // 1024} KB")

        if args.preview_dir is not None and name in preview_meshes:
            cam_dir, dmul = preview_meshes[name]
            render_workbench_preview(obj, args.preview_dir / f"{name}_34.png", cam_dir, dmul)
            if name == "NW_NATURE_WATERLILI_WHITE_32P":
                # Also render a tight hero close-up of the center lotus blossom + lily pads!
                cam_data = bpy.data.cameras.new("HeroCam")
                cam_data.lens = 55.0
                cam_obj = bpy.data.objects.new("HeroCam", cam_data)
                bpy.context.scene.collection.objects.link(cam_obj)
                bpy.context.scene.camera = cam_obj
                target_pt = g2b(0.15, -0.32, -0.55)
                cam_obj.location = g2b(1.45, 0.65, -2.05)
                cam_obj.rotation_euler = (target_pt - cam_obj.location).to_track_quat("-Z", "Y").to_euler()
                bpy.context.scene.render.filepath = str(args.preview_dir / "hero_lotus_closeup.png")
                bpy.ops.render.render(write_still=True)
                bpy.data.objects.remove(cam_obj, do_unlink=True)
                bpy.data.cameras.remove(cam_data, do_unlink=True)


if __name__ == "__main__":
    main()
