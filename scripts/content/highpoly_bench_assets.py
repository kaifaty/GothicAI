#!/usr/bin/env python3
"""Procedural High-Poly World stress-stand generator (Phase 0, step 0.2).

Generates three seamless macro-assets decomposed into <=65,535-vertex GLB tiles:
  - Cliff:  16 tiles (4x4, 20m x 20m), 2,000,000 unique triangles at N=250
  - Wall:    8 tiles (4x2, 20m x 10m), 1,000,000 unique triangles at N=250
  - Plaza:  32 tiles (8x4, 40m x 20m), 4,000,000 unique triangles at N=250

Plus BC1 albedo, DXT5nm normal, and BC3 linear-alpha ORM+height (`orm.a`) DDS
textures, `materials/materials.json` with POM enabled, `meshes/meshes.json`,
and `worlds/NEWWORLD/vobs.d/highpoly-nanite.json` placed in Khorinis harbour.

Usage:
    uv run --no-project --with numpy python scripts/content/highpoly_bench_assets.py
"""
from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "character-tool" / "src"))
from character_tool.body.dds import write_dds

MRM_LIMIT = 65535
DEFAULT_OUT = REPO_ROOT / ".bench-out" / "highpoly-nanite"
DEFAULT_SEED = 73013
DEFAULT_TILE_GRID = 250
DEFAULT_TEX_SIZE = 512
DEFAULT_INSTANCES = 12
TILE_SIZE_M = 5.0

HERO_ANCHOR_CM = (4700.0, 320.0, -6150.0)


def validate_output_path(raw_path: Path) -> Path:
    """Resolve and validate --out, refusing symlinks and tracked repo directories."""
    expanded = raw_path.expanduser()
    if expanded.is_symlink():
        raise ValueError(f"--out refuses symlinked path: {raw_path}")

    for ancestor in expanded.parents:
        if ancestor == REPO_ROOT:
            break
        if ancestor.is_symlink() and REPO_ROOT in ancestor.parents:
            raise ValueError(f"--out refuses symlinked repo ancestor: {ancestor}")

    bench_out_root = REPO_ROOT / ".bench-out"
    if bench_out_root.is_symlink():
        raise ValueError(f"refusing symlinked .bench-out directory: {bench_out_root}")

    resolved = expanded.resolve()
    working_content = (Path.home() / ".local" / "share" / "gothic-ai" / "content").resolve()
    if resolved == working_content or working_content in resolved.parents:
        raise ValueError(f"refusing to write into working content directory: {resolved}")

    repo_resolved = REPO_ROOT.resolve()
    bench_out_resolved = bench_out_root.resolve()
    if resolved == repo_resolved or repo_resolved in resolved.parents:
        if not (resolved == bench_out_resolved or bench_out_resolved in resolved.parents):
            raise ValueError(
                f"refusing to write inside tracked repository directory outside .bench-out/: {resolved}"
            )
    return resolved


def fnv1a_layer_id(key: str) -> int:
    h = 2166136261
    for b in key.encode("utf-8"):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return 0x80000000 | (h & 0x7FFFFFFE)


def _cliff_surface(gx: np.ndarray, gy: np.ndarray, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    rng = np.random.default_rng(seed + 101)
    p = rng.uniform(0.0, math.tau, size=7)

    w0 = 0.45 * gx + p[0]
    s0 = np.sin(w0)
    ds0_dx = 0.45 * np.cos(w0)

    arg0 = 0.95 * gy + 0.35 * s0 + p[1]
    z0 = 0.36 * np.sin(arg0)
    dz0_dx = 0.36 * np.cos(arg0) * 0.35 * ds0_dx
    dz0_dy = 0.36 * np.cos(arg0) * 0.95

    w1 = 0.70 * gx + p[2]
    arg1 = 2.40 * gy + 0.50 * np.cos(w1) + p[3]
    z1 = 0.15 * np.sin(arg1)
    dz1_dx = 0.15 * np.cos(arg1) * (-0.50 * 0.70 * np.sin(w1))
    dz1_dy = 0.15 * np.cos(arg1) * 2.40

    arg2 = 0.55 * gx - 0.25 * gy + p[4]
    z2 = 0.26 * np.cos(arg2)
    dz2_dx = -0.26 * np.sin(arg2) * 0.55
    dz2_dy = 0.26 * np.sin(arg2) * 0.25

    ax3 = 1.70 * gx + p[5]
    ay3 = 1.50 * gy + p[6]
    z3 = 0.12 * np.sin(ax3) * np.cos(ay3)
    dz3_dx = 0.12 * 1.70 * np.cos(ax3) * np.cos(ay3)
    dz3_dy = -0.12 * 1.50 * np.sin(ax3) * np.sin(ay3)

    arg4 = 4.80 * gx + 1.30 * gy + p[0]
    arg5 = 6.20 * gx - 5.10 * gy + p[2]
    z4 = 0.04 * np.sin(arg4) + 0.025 * np.cos(arg5)
    dz4_dx = 0.04 * 4.80 * np.cos(arg4) - 0.025 * 6.20 * np.sin(arg5)
    dz4_dy = 0.04 * 1.30 * np.cos(arg4) + 0.025 * 5.10 * np.sin(arg5)

    # Gentle natural taper toward outer side edges so relief stays within [0, 1.5] m
    z = 0.65 + 0.65 * (z0 + z1 + z2 + z3 + z4)
    dz_dx = 0.65 * (dz0_dx + dz1_dx + dz2_dx + dz3_dx + dz4_dx)
    dz_dy = 0.65 * (dz0_dy + dz1_dy + dz2_dy + dz3_dy + dz4_dy)
    return z.astype(np.float32), dz_dx.astype(np.float32), dz_dy.astype(np.float32)


def _wall_surface(gx: np.ndarray, gy: np.ndarray, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    rng = np.random.default_rng(seed + 202)
    p = rng.uniform(0.0, math.tau, size=4)

    course_h = 0.50
    block_w = 1.00
    ky = math.pi / course_h
    kx = math.pi / block_w

    sin_y = np.sin(ky * gy)
    cos_y = np.cos(ky * gy)
    sy = sin_y * sin_y
    dsy_dy = 2.0 * ky * sin_y * cos_y
    mask_y = 1.0 - np.exp(-18.0 * sy)
    dmask_y_dy = 18.0 * np.exp(-18.0 * sy) * dsy_dy

    # Smooth row stagger: shifts 0.5 block between odd and even courses with zero slope at course centers
    stagger = 0.25 * (1.0 - sin_y)
    dstagger_dy = -0.25 * ky * cos_y

    phase_x = kx * (gx + block_w * stagger)
    sin_x = np.sin(phase_x)
    cos_x = np.cos(phase_x)
    sx = sin_x * sin_x
    dsx_dx = 2.0 * kx * sin_x * cos_x
    dsx_dy = 2.0 * kx * block_w * sin_x * cos_x * dstagger_dy
    mask_x = 1.0 - np.exp(-20.0 * sx)
    exp_x = 20.0 * np.exp(-20.0 * sx)
    dmask_x_dx = exp_x * dsx_dx
    dmask_x_dy = exp_x * dsx_dy

    block_amp = 0.055
    block_z = block_amp * mask_x * mask_y
    dblock_dx = block_amp * dmask_x_dx * mask_y
    dblock_dy = block_amp * (dmask_x_dy * mask_y + mask_x * dmask_y_dy)

    und_arg = 0.65 * gx + 0.45 * gy + p[0]
    chip_arg1 = 4.2 * gx + 2.7 * gy + p[1]
    chip_arg2 = 5.7 * gx - 3.9 * gy + p[2]
    und = 0.045 * np.sin(und_arg) + 0.012 * np.sin(chip_arg1) + 0.008 * np.cos(chip_arg2)
    dund_dx = 0.045 * 0.65 * np.cos(und_arg) + 0.012 * 4.2 * np.cos(chip_arg1) - 0.008 * 5.7 * np.sin(chip_arg2)
    dund_dy = 0.045 * 0.45 * np.cos(und_arg) + 0.012 * 2.7 * np.cos(chip_arg1) + 0.008 * 3.9 * np.sin(chip_arg2)

    z = 0.08 + block_z + und
    dz_dx = dblock_dx + dund_dx
    dz_dy = dblock_dy + dund_dy
    return z.astype(np.float32), dz_dx.astype(np.float32), dz_dy.astype(np.float32)


def _plaza_surface(gx: np.ndarray, gz: np.ndarray, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    rng = np.random.default_rng(seed + 303)
    p = rng.uniform(0.0, math.tau, size=4)

    cobble_w = 0.40
    cobble_l = 0.25
    kx = math.pi / cobble_w
    kz = math.pi / cobble_l

    sin_z = np.sin(kz * gz)
    cos_z = np.cos(kz * gz)
    sz = sin_z * sin_z
    dsz_dz = 2.0 * kz * sin_z * cos_z
    dome_z = 1.0 - np.exp(-9.0 * sz)
    ddome_z_dz = 9.0 * np.exp(-9.0 * sz) * dsz_dz

    stagger = 0.25 * (1.0 - sin_z)
    dstagger_dz = -0.25 * kz * cos_z

    phase_x = kx * (gx + cobble_w * stagger)
    sin_x = np.sin(phase_x)
    cos_x = np.cos(phase_x)
    sx = sin_x * sin_x
    dsx_dx = 2.0 * kx * sin_x * cos_x
    dsx_dz = 2.0 * kx * cobble_w * sin_x * cos_x * dstagger_dz
    dome_x = 1.0 - np.exp(-9.0 * sx)
    exp_x = 9.0 * np.exp(-9.0 * sx)
    ddome_x_dx = exp_x * dsx_dx
    ddome_x_dz = exp_x * dsx_dz

    cobble_amp = 0.028
    cobble_y = cobble_amp * dome_x * dome_z
    dcobble_dx = cobble_amp * ddome_x_dx * dome_z
    dcobble_dz = cobble_amp * (ddome_x_dz * dome_z + dome_x * ddome_z_dz)

    camber = 0.045 * np.cos(0.15 * gx + p[0]) * np.cos(0.28 * gz + p[1])
    dcamber_dx = -0.045 * 0.15 * np.sin(0.15 * gx + p[0]) * np.cos(0.28 * gz + p[1])
    dcamber_dz = -0.045 * 0.28 * np.cos(0.15 * gx + p[0]) * np.sin(0.28 * gz + p[1])

    wear = 0.008 * np.sin(2.3 * gx + 1.9 * gz + p[2]) + 0.005 * np.cos(3.7 * gx - 2.9 * gz + p[3])
    dwear_dx = 0.008 * 2.3 * np.cos(2.3 * gx + 1.9 * gz + p[2]) - 0.005 * 3.7 * np.sin(3.7 * gx - 2.9 * gz + p[3])
    dwear_dz = 0.008 * 1.9 * np.cos(2.3 * gx + 1.9 * gz + p[2]) + 0.005 * 2.9 * np.sin(3.7 * gx - 2.9 * gz + p[3])

    y = 0.05 + cobble_y + camber + wear
    dy_dx = dcobble_dx + dcamber_dx + dwear_dx
    dy_dz = dcobble_dz + dcamber_dz + dwear_dz
    return y.astype(np.float32), dy_dx.astype(np.float32), dy_dz.astype(np.float32)


def _grid_indices(n: int, ccw_x_then_y: bool) -> np.ndarray:
    """Build manifold triangle index buffer for an (n+1)x(n+1) grid."""
    stride = n + 1
    row = np.arange(n, dtype=np.uint16)[:, None]
    col = np.arange(n, dtype=np.uint16)[None, :]
    v00 = row * stride + col
    v10 = v00 + np.uint16(1)
    v01 = v00 + np.uint16(stride)
    v11 = v01 + np.uint16(1)
    tris = np.empty((n, n, 2, 3), dtype=np.uint16)
    if ccw_x_then_y:
        tris[:, :, 0, 0] = v00
        tris[:, :, 0, 1] = v10
        tris[:, :, 0, 2] = v11
        tris[:, :, 1, 0] = v00
        tris[:, :, 1, 1] = v11
        tris[:, :, 1, 2] = v01
    else:
        tris[:, :, 0, 0] = v00
        tris[:, :, 0, 1] = v01
        tris[:, :, 0, 2] = v11
        tris[:, :, 1, 0] = v00
        tris[:, :, 1, 1] = v11
        tris[:, :, 1, 2] = v10
    return tris.reshape(-1)


def _pack_glb(
    positions: np.ndarray,
    normals: np.ndarray,
    uvs: np.ndarray,
    indices: np.ndarray,
    *,
    node_name: str,
    material_name: str,
) -> bytes:
    """Pack numpy float32/uint16 buffers into an aligned glTF 2.0 GLB."""
    pos_f32 = np.ascontiguousarray(positions, dtype="<f4")
    nrm_f32 = np.ascontiguousarray(normals, dtype="<f4")
    uv_f32 = np.ascontiguousarray(uvs, dtype="<f4")
    idx_u16 = np.ascontiguousarray(indices, dtype="<u2")

    binary = bytearray()
    views = []
    accessors = []

    def add_accessor(arr: np.ndarray, component_type: int, acc_type: str, target: int) -> int:
        pad = (-len(binary)) % 4
        if pad:
            binary.extend(b"\x00" * pad)
        offset = len(binary)
        raw = arr.tobytes()
        binary.extend(raw)
        views.append({
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(raw),
            "target": target,
        })
        if arr.ndim == 1:
            mn = [int(arr.min())]
            mx = [int(arr.max())]
        else:
            mn = [float(v) for v in arr.min(axis=0)]
            mx = [float(v) for v in arr.max(axis=0)]
        accessors.append({
            "bufferView": len(views) - 1,
            "componentType": component_type,
            "count": int(arr.shape[0]),
            "type": acc_type,
            "min": mn,
            "max": mx,
        })
        return len(accessors) - 1

    a_pos = add_accessor(pos_f32, 5126, "VEC3", 34962)
    a_nrm = add_accessor(nrm_f32, 5126, "VEC3", 34962)
    a_uv = add_accessor(uv_f32, 5126, "VEC2", 34962)
    a_idx = add_accessor(idx_u16, 5123, "SCALAR", 34963)
    end_pad = (-len(binary)) % 4
    if end_pad:
        binary.extend(b"\x00" * end_pad)

    document = {
        "asset": {"version": "2.0", "generator": "highpoly_bench_assets.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": node_name, "mesh": 0}],
        "meshes": [{
            "name": node_name,
            "primitives": [{
                "attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv},
                "indices": a_idx,
                "material": 0,
                "mode": 4,
            }],
        }],
        "materials": [{
            "name": material_name,
            "alphaMode": "OPAQUE",
            "extras": {"group": "STONE"},
            "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.85},
        }],
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views,
        "accessors": accessors,
    }
    json_bytes = json.dumps(document, separators=(",", ":"), allow_nan=False).encode("utf-8")
    json_pad = (-len(json_bytes)) % 4
    if json_pad:
        json_bytes += b" " * json_pad

    total_len = 12 + 8 + len(json_bytes) + 8 + len(binary)
    return (
        struct.pack("<4sII", b"glTF", 2, total_len)
        + struct.pack("<I4s", len(json_bytes), b"JSON")
        + json_bytes
        + struct.pack("<I4s", len(binary), b"BIN\x00")
        + bytes(binary)
    )


def _generate_tile_buffers(
    asset_kind: str,
    tx: int,
    ty: int,
    n: int,
    seed: int,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Generate (positions, normals, uvs) for a single tile with bitwise-exact seams."""
    step = TILE_SIZE_M / float(n)
    ix = tx * n + np.arange(n + 1, dtype=np.int64)[None, :]
    iy = ty * n + np.arange(n + 1, dtype=np.int64)[:, None]

    if asset_kind == "cliff":
        gx = (-10.0 + ix.astype(np.float64) * step).astype(np.float32)
        gy = (iy.astype(np.float64) * step).astype(np.float32)
        gx_b, gy_b = np.broadcast_arrays(gx, gy)
        gz, dz_dx, dz_dy = _cliff_surface(gx_b, gy_b, seed)
        positions = np.stack((gx_b, gy_b, gz), axis=-1).reshape(-1, 3)
        normals = np.stack((-dz_dx, -dz_dy, np.ones_like(dz_dx)), axis=-1).reshape(-1, 3)
        u = (ix.astype(np.float64) / float(n)).astype(np.float32)
        v = (4.0 - iy.astype(np.float64) / float(n)).astype(np.float32)
    elif asset_kind == "wall":
        gx = (-10.0 + ix.astype(np.float64) * step).astype(np.float32)
        gy = (iy.astype(np.float64) * step).astype(np.float32)
        gx_b, gy_b = np.broadcast_arrays(gx, gy)
        gz, dz_dx, dz_dy = _wall_surface(gx_b, gy_b, seed)
        positions = np.stack((gx_b, gy_b, gz), axis=-1).reshape(-1, 3)
        normals = np.stack((-dz_dx, -dz_dy, np.ones_like(dz_dx)), axis=-1).reshape(-1, 3)
        u = ((ix.astype(np.float64) / float(n)) * 2.0).astype(np.float32)
        v = (4.0 - (iy.astype(np.float64) / float(n)) * 2.0).astype(np.float32)
    elif asset_kind == "plaza":
        gx = (-20.0 + ix.astype(np.float64) * step).astype(np.float32)
        gz = (-10.0 + iy.astype(np.float64) * step).astype(np.float32)
        gx_b, gz_b = np.broadcast_arrays(gx, gz)
        gy, dy_dx, dy_dz = _plaza_surface(gx_b, gz_b, seed)
        positions = np.stack((gx_b, gy, gz_b), axis=-1).reshape(-1, 3)
        normals = np.stack((-dy_dx, np.ones_like(dy_dx), -dy_dz), axis=-1).reshape(-1, 3)
        u = ((ix.astype(np.float64) / float(n)) * 2.0).astype(np.float32)
        v = ((iy.astype(np.float64) / float(n)) * 2.0).astype(np.float32)
    else:
        raise ValueError(f"unknown asset kind: {asset_kind}")

    norms = np.linalg.norm(normals, axis=1, keepdims=True)
    normals = (normals / np.maximum(norms, 1e-8)).astype(np.float32)
    u_b, v_b = np.broadcast_arrays(u, v)
    uvs = np.stack((u_b, v_b), axis=-1).reshape(-1, 2).astype(np.float32)
    return positions.astype(np.float32), normals, uvs


def _smoothstep(x: np.ndarray) -> np.ndarray:
    t = np.clip(x, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _generate_material_maps(kind: str, size: int, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Generate seamless periodic albedo, normal, and ORM+height (orm.a) arrays."""
    y, x = np.mgrid[:size, :size].astype(np.float32)
    u = (x + 0.5) / float(size)
    v = (y + 0.5) / float(size)
    rng = np.random.default_rng(seed + {"cliff": 11, "wall": 22, "plaza": 33}[kind])
    ph = rng.uniform(0.0, math.tau, size=6).astype(np.float32)

    micro = (
        0.50 * np.sin(math.tau * (u * 13.0 + v * 7.0) + ph[0])
        + 0.30 * np.cos(math.tau * (u * 23.0 - v * 19.0) + ph[1])
        + 0.20 * np.sin(math.tau * (u * 41.0 + v * 37.0) + ph[2])
    )

    if kind == "cliff":
        strata = 0.5 + 0.5 * np.sin(math.tau * (v * 6.0 + 0.14 * np.sin(math.tau * u * 2.0 + ph[3])) + ph[4])
        fracture = 0.5 + 0.5 * np.cos(math.tau * (u * 4.0 - v * 2.0 + 0.10 * np.sin(math.tau * v * 5.0)))
        height = np.clip(0.55 * strata + 0.30 * fracture + 0.15 * (0.5 + 0.5 * micro), 0.0, 1.0)
        strength = 0.045
        tone = 0.36 + 0.14 * height + 0.03 * micro
        albedo = np.stack((tone * 0.94, tone * 0.90, tone * 0.83), axis=2)
        ao = np.clip(0.45 + 0.55 * height, 0.0, 1.0)
        roughness = np.clip(0.88 - 0.14 * height + 0.04 * micro, 0.45, 0.98)
    elif kind == "wall":
        row = np.floor(v * 4.0)
        bx = (u * 4.0 + (row % 2.0) * 0.5) % 1.0
        by = (v * 4.0) % 1.0
        edge = np.minimum(np.minimum(bx, 1.0 - bx), np.minimum(by, 1.0 - by))
        block = _smoothstep((edge - 0.035) / 0.11)
        height = np.clip(block * (0.85 + 0.15 * (0.5 + 0.5 * micro)), 0.0, 1.0)
        strength = 0.050
        block_var = 0.04 * np.sin(math.tau * ((np.floor(u * 4.0 + (row % 2.0) * 0.5)) * 0.37 + row * 0.61) + ph[5])
        tone = 0.44 + 0.14 * block + block_var + 0.025 * micro
        albedo = np.stack((tone * 1.02, tone * 0.95, tone * 0.82), axis=2)
        ao = np.clip(0.28 + 0.72 * _smoothstep((edge - 0.02) / 0.16), 0.0, 1.0)
        roughness = np.clip(0.84 - 0.16 * block + 0.04 * micro, 0.40, 0.96)
    elif kind == "plaza":
        row = np.floor(v * 8.0)
        bx = (u * 6.0 + (row % 2.0) * 0.5) % 1.0
        by = (v * 8.0) % 1.0
        dx = (bx - 0.5) * 2.0
        dy = (by - 0.5) * 2.0
        dist = np.sqrt(dx * dx + dy * dy)
        dome = _smoothstep((0.96 - dist) / 0.42)
        height = np.clip(dome * (0.88 + 0.12 * (0.5 + 0.5 * micro)), 0.0, 1.0)
        strength = 0.055
        stone_var = 0.05 * np.cos(math.tau * ((np.floor(u * 6.0 + (row % 2.0) * 0.5)) * 0.29 + row * 0.43) + ph[4])
        tone = 0.34 + 0.18 * dome + stone_var + 0.025 * micro
        albedo = np.stack((tone * 0.93, tone * 0.91, tone * 0.88), axis=2)
        ao = np.clip(0.24 + 0.76 * _smoothstep((0.98 - dist) / 0.45), 0.0, 1.0)
        roughness = np.clip(0.78 - 0.22 * dome + 0.04 * micro, 0.32, 0.95)
    else:
        raise ValueError(f"unknown material kind: {kind}")

    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * size * 0.5
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * size * 0.5
    normal = np.stack((-du * strength, -dv * strength, np.ones_like(du)), axis=2)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-8)

    metal = np.zeros_like(ao)
    orm = np.stack((ao, roughness, metal, height), axis=2).astype(np.float32)
    return np.clip(albedo, 0.0, 1.0).astype(np.float32), normal.astype(np.float32), orm


def generate_assets(
    out_dir: Path,
    *,
    seed: int = DEFAULT_SEED,
    tile_grid: int = DEFAULT_TILE_GRID,
    tex_size: int = DEFAULT_TEX_SIZE,
    instances: int = DEFAULT_INSTANCES,
    cook_lod: bool = False,
    converter: Path | None = None,
    base_dir: Path | None = None,
    summary_json: Path | None = None,
) -> dict:
    if tile_grid < 1 or (tile_grid + 1) ** 2 > MRM_LIMIT:
        raise ValueError(
            f"--tile-grid {tile_grid} produces {(tile_grid + 1) ** 2} vertices/tile, exceeding OpenGothic mrmLimit {MRM_LIMIT}"
        )
    if not 64 <= tex_size <= 2048 or (tex_size & (tex_size - 1)) != 0:
        raise ValueError(f"--tex-size must be a power of two in 64..2048, got {tex_size}")
    if instances < 1:
        raise ValueError(f"--instances must be >= 1, got {instances}")

    out_dir = validate_output_path(out_dir)
    meshes_dir = out_dir / "meshes" / "highpoly"
    materials_dir = out_dir / "materials" / "highpoly"
    vobs_dir = out_dir / "worlds" / "NEWWORLD" / "vobs.d"
    meshes_dir.mkdir(parents=True, exist_ok=True)
    materials_dir.mkdir(parents=True, exist_ok=True)
    vobs_dir.mkdir(parents=True, exist_ok=True)

    verts_per_tile = (tile_grid + 1) ** 2
    tris_per_tile = 2 * tile_grid * tile_grid

    indices_xy = _grid_indices(tile_grid, ccw_x_then_y=True)
    indices_xz = _grid_indices(tile_grid, ccw_x_then_y=False)

    asset_specs = (
        ("cliff", "OWN_HP_CLIFF", 4, 4, indices_xy),
        ("wall", "OWN_HP_WALL", 4, 2, indices_xy),
        ("plaza", "OWN_HP_PLAZA", 8, 4, indices_xz),
    )

    meshes_index: dict[str, dict[str, str]] = {}
    tiles_meta: list[dict] = []
    asset_totals: dict[str, dict[str, int]] = {}
    tile_keys_by_kind: dict[str, list[str]] = {"cliff": [], "wall": [], "plaza": []}

    for kind, prefix, cols, rows, indices in asset_specs:
        count = cols * rows
        asset_totals[kind] = {
            "tiles": count,
            "unique_vertices": count * verts_per_tile,
            "unique_triangles": count * tris_per_tile,
        }
        for ty in range(rows):
            for tx in range(cols):
                idx = ty * cols + tx
                key = f"{prefix}_{idx:02d}"
                assert key == key.upper()
                rel_glb = f"highpoly/{key.lower()}.glb"
                positions, normals, uvs = _generate_tile_buffers(kind, tx, ty, tile_grid, seed)
                glb_bytes = _pack_glb(
                    positions,
                    normals,
                    uvs,
                    indices,
                    node_name=key,
                    material_name=prefix,
                )
                (out_dir / "meshes" / rel_glb).write_bytes(glb_bytes)
                meshes_index[key] = {"glb": rel_glb}
                tile_keys_by_kind[kind].append(key)
                tiles_meta.append({
                    "key": key,
                    "asset": kind,
                    "glb": f"meshes/{rel_glb}",
                    "vertices": int(positions.shape[0]),
                    "triangles": int(indices.size // 3),
                    "bbox_gltf_m": {
                        "min": [round(float(v), 6) for v in positions.min(axis=0)],
                        "max": [round(float(v), 6) for v in positions.max(axis=0)],
                    },
                })

    (out_dir / "meshes" / "meshes.json").write_text(
        json.dumps(meshes_index, indent=2) + "\n", encoding="utf-8"
    )

    materials_index: dict[str, dict] = {}
    materials_meta: dict[str, dict] = {}
    for kind, prefix, _, _, _ in asset_specs:
        albedo, normal, orm = _generate_material_maps(kind, tex_size, seed)
        albedo_rel = f"highpoly/{kind}_albedo.dds"
        normal_rel = f"highpoly/{kind}_normal.dds"
        orm_rel = f"highpoly/{kind}_orm.dds"
        write_dds(out_dir / "materials" / albedo_rel, albedo)
        write_dds(out_dir / "materials" / normal_rel, normal, normal=True)
        write_dds(out_dir / "materials" / orm_rel, orm, linear_alpha=True)
        mat_key = f"{prefix}.TGA"
        entry = {
            "albedo": albedo_rel,
            "normal": normal_rel,
            "orm": orm_rel,
            "scale": 1.0,
            "parallax": {"scale": 0.035, "source": "alpha"},
        }
        materials_index[mat_key] = entry
        materials_meta[mat_key] = {
            "albedo": f"materials/{albedo_rel}",
            "normal": f"materials/{normal_rel}",
            "orm": f"materials/{orm_rel}",
            "parallax": entry["parallax"],
            "tex_size": tex_size,
        }

    (out_dir / "materials" / "materials.json").write_text(
        json.dumps(materials_index, indent=2) + "\n", encoding="utf-8"
    )

    # Assembly placements:
    # #0: primary hero complex on the open Khorinis harbour shelf (4700, 320, -6150 cm)
    # #1..N-1: dense assemblies across the open Khorinis harbour bay west of the quay
    additions: list[dict] = []
    seen_layer_ids: set[int] = set()
    placements_meta: list[dict] = []

    for inst in range(instances):
        if inst == 0:
            ax, ay, az = HERO_ANCHOR_CM
        else:
            k = inst - 1
            col = k % 4
            row = k // 4
            ax = -2500.0 - float(col) * 4500.0
            ay = 180.0
            az = -4500.0 + float(row) * 2800.0

        parts = (
            ("plaza", [ax, ay, az], 0.0),
            ("wall", [ax, ay, az - 1000.0], 0.0),
            ("cliff", [ax + 1000.0, ay, az], 90.0),
        )
        inst_vobs = 0
        for kind, pos, yaw in parts:
            for tile_key in tile_keys_by_kind[kind]:
                vob_key = f"hp.{inst:02d}.{tile_key.lower()}"
                layer_id = fnv1a_layer_id(vob_key)
                if layer_id in seen_layer_ids:
                    raise RuntimeError(f"vob layer ID collision on key {vob_key}")
                seen_layer_ids.add(layer_id)
                additions.append({
                    "key": vob_key,
                    "kind": "mesh",
                    "visual": tile_key,
                    "collision": "none",
                    "position": pos,
                    "yaw_deg": yaw,
                })
                inst_vobs += 1
        placements_meta.append({
            "instance": inst,
            "anchor_cm": [ax, ay, az],
            "vob_count": inst_vobs,
            "bounds_cm": {
                "min": [ax - 2000.0, ay, az - 1000.0],
                "max": [ax + 2000.0, ay + 2000.0, az + 1000.0],
            },
        })

    vob_layer_path = vobs_dir / "highpoly-nanite.json"
    vob_layer_path.write_text(
        json.dumps({"format": 1, "add": additions}, indent=2) + "\n", encoding="utf-8"
    )

    unique_tris = sum(v["unique_triangles"] for v in asset_totals.values())
    unique_verts = sum(v["unique_vertices"] for v in asset_totals.values())
    cook_info = {"enabled": False, "clod_count": 0, "clod_bytes": 0}

    if cook_lod:
        conv_bin = _resolve_converter(converter)
        env = os.environ.copy()
        if base_dir is not None:
            env["OPENGOTHIC_BASE"] = str(base_dir.expanduser().resolve())
        subprocess.run([str(conv_bin), "cook-mesh-lod", str(out_dir)], check=True, env=env)
        clods = sorted(meshes_dir.glob("*.clod"))
        cook_info = {
            "enabled": True,
            "converter": str(conv_bin),
            "clod_count": len(clods),
            "clod_bytes": sum(p.stat().st_size for p in clods),
        }

    manifest = {
        "seed": seed,
        "tile_grid": tile_grid,
        "tex_size": tex_size,
        "instances": instances,
        "vertices_per_tile": verts_per_tile,
        "triangles_per_tile": tris_per_tile,
        "total_tiles": len(tiles_meta),
        "unique_vertices": unique_verts,
        "unique_triangles": unique_tris,
        "instanced_triangles": unique_tris * instances,
        "vob_count": len(additions),
        "hero_anchor_cm": list(HERO_ANCHOR_CM),
        "assets": asset_totals,
        "materials": materials_meta,
        "placements": placements_meta,
        "tiles": tiles_meta,
        "cook_lod": cook_info,
    }
    manifest_text = json.dumps(manifest, indent=2) + "\n"
    (out_dir / "manifest.json").write_text(manifest_text, encoding="utf-8")
    if summary_json is not None:
        summary_path = summary_json.expanduser().resolve()
        summary_path.parent.mkdir(parents=True, exist_ok=True)
        summary_path.write_text(manifest_text, encoding="utf-8")
    return manifest


def _resolve_converter(explicit: Path | None) -> Path:
    if explicit is not None:
        p = explicit.expanduser().resolve()
        if not p.is_file():
            raise FileNotFoundError(f"converter binary not found: {p}")
        return p
    found = shutil.which("content-convert")
    if found:
        return Path(found)
    for candidate in (
        REPO_ROOT / "OpenGothic" / "build" / "opengothic" / "content-convert",
        REPO_ROOT / "OpenGothic" / "build" / "opengothic" / "content-convert.exe",
    ):
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(
        "content-convert executable not found; pass --converter <path> (or --content-convert <path>)"
    )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=DEFAULT_OUT,
        help="output OPENGOTHIC_CONTENT root (default: %(default)s)",
    )
    parser.add_argument("--seed", type=int, default=DEFAULT_SEED, help="deterministic PRNG seed (default: %(default)s)")
    parser.add_argument(
        "--tile-grid",
        type=int,
        default=DEFAULT_TILE_GRID,
        help="quads per tile edge N; (N+1)^2 <= 65535 (default: %(default)s)",
    )
    parser.add_argument(
        "--tex-size",
        type=int,
        default=DEFAULT_TEX_SIZE,
        help="DDS texture dimension (power of two in 64..2048, default: %(default)s)",
    )
    parser.add_argument(
        "--instances",
        type=int,
        default=DEFAULT_INSTANCES,
        help="number of 7M-tri complex assemblies placed in Khorinis harbour (default: %(default)s)",
    )
    parser.add_argument(
        "--cook-lod",
        action="store_true",
        help="invoke `content-convert cook-mesh-lod <out>` to generate .clod sidecars",
    )
    parser.add_argument(
        "--converter",
        "--content-convert",
        dest="converter",
        type=Path,
        default=None,
        help="path to content-convert binary for --cook-lod",
    )
    parser.add_argument(
        "--base",
        type=Path,
        default=None,
        help="ready base directory exported as OPENGOTHIC_BASE when running --cook-lod",
    )
    parser.add_argument(
        "--summary-json",
        type=Path,
        default=None,
        help="optional extra path to write manifest summary JSON",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        manifest = generate_assets(
            args.out,
            seed=args.seed,
            tile_grid=args.tile_grid,
            tex_size=args.tex_size,
            instances=args.instances,
            cook_lod=args.cook_lod,
            converter=args.converter,
            base_dir=args.base,
            summary_json=args.summary_json,
        )
    except (OSError, ValueError, FileNotFoundError, subprocess.CalledProcessError) as error:
        print(f"highpoly_bench_assets: {error}", file=sys.stderr)
        return 1

    print(
        f"Generated {manifest['total_tiles']} GLB tiles ({manifest['unique_triangles']:,} unique tris, "
        f"{manifest['instanced_triangles']:,} instanced tris across {manifest['instances']} assemblies, "
        f"{manifest['vob_count']} vobs) in {args.out.expanduser()}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
