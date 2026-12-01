#!/usr/bin/env python3
"""Procedural 100x100 m Ashvale valley (.glb) generator & world staging helper.

Why a generator instead of committing .glb files to git?
Repository CI (`scripts/large_files.py`) forbids binary 3D formats (.glb, .dds,
.blend) in git history. This script deterministically synthesizes the 100x100 m
Ashvale valley scene (terrain, cobblestone square & roads, Bran's Forge, Ashen
Hearth Inn, Watchtower, north pine forest, raider camp, and Blender-convention
marker empties), procedural tileable PNG textures, stylized low-poly character &
interactive mob .glb meshes, and builds `content/worlds/ASHVALE/` via
`gothic-mod build-world`.
"""

from __future__ import annotations

import argparse
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
ASHVALE_SRC = REPO_ROOT / "mods" / "examples" / "ashvale_demo"
EXAMPLES_SRC = REPO_ROOT / "mods" / "examples"

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942


def _clamp8(v: float) -> int:
    return 0 if v <= 0.0 else (255 if v >= 255.0 else int(v))


def _hash2(x: int, y: int, seed: int) -> float:
    n = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _tile_noise(u: float, v: float, freq: int, seed: int) -> float:
    fx = (u % 1.0) * freq
    fy = (v % 1.0) * freq
    ix = math.floor(fx)
    iy = math.floor(fy)
    tx = fx - ix
    ty = fy - iy
    sx = tx * tx * (3.0 - 2.0 * tx)
    sy = ty * ty * (3.0 - 2.0 * ty)
    x0 = ix % freq
    x1 = (ix + 1) % freq
    y0 = iy % freq
    y1 = (iy + 1) % freq
    a = _hash2(x0, y0, seed)
    b = _hash2(x1, y0, seed)
    c = _hash2(x0, y1, seed)
    d = _hash2(x1, y1, seed)
    return (a + (b - a) * sx) * (1.0 - sy) + (c + (d - c) * sx) * sy


def _fbm(u: float, v: float, base_freq: int, octaves: int, seed: int) -> float:
    total = 0.0
    amp = 0.5
    norm = 0.0
    freq = base_freq
    for o in range(octaves):
        total += amp * _tile_noise(u, v, freq, seed + o * 97)
        norm += amp
        amp *= 0.5
        freq *= 2
    return total / norm


def _write_png_rgba(path: Path, width: int, height: int, rows: list[bytes]) -> None:
    def _chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    raw = b"".join(b"\x00" + r for r in rows)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(raw, level=6)
    png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat) + _chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def _gen_texture(
    path: Path,
    size: int,
    pixel_fn: Callable[[float, float], tuple[int, int, int]],
) -> None:
    rows: list[bytes] = []
    inv = 1.0 / size
    for y in range(size):
        v = y * inv
        row = bytearray(size * 4)
        off = 0
        for x in range(size):
            r, g, b = pixel_fn(x * inv, v)
            row[off] = r
            row[off + 1] = g
            row[off + 2] = b
            row[off + 3] = 255
            off += 4
        rows.append(bytes(row))
    _write_png_rgba(path, size, size, rows)


def _build_ashvale_textures(tex_dir: Path) -> None:
    """Generate crisp, tileable medieval procedural PNG textures (zero external deps)."""
    tex_dir.mkdir(parents=True, exist_ok=True)
    sz = 128

    def grass(u: float, v: float) -> tuple[int, int, int]:
        n1 = _fbm(u, v, 4, 3, 11)
        n2 = _tile_noise(u, v, 24, 19)
        blade = (n2 - 0.5) * 28.0
        moss = max(0.0, n1 - 0.55) * 35.0
        r = _clamp8(58 + n1 * 34 + blade * 0.6 + moss * 0.5)
        g = _clamp8(88 + n1 * 48 + blade + moss * 0.4)
        b = _clamp8(42 + n1 * 22 + blade * 0.4)
        return r, g, b

    def cobble(u: float, v: float) -> tuple[int, int, int]:
        rows_n, cols_n = 6, 4
        fy = v * rows_n
        row_i = math.floor(fy)
        ty = fy - row_i
        fx = u * cols_n + (0.5 if (row_i % 2) else 0.0)
        col_i = math.floor(fx)
        tx = fx - col_i
        mortar = (tx < 0.08 or tx > 0.92 or ty < 0.10 or ty > 0.90)
        grain = (_fbm(u, v, 8, 2, 31) - 0.5) * 24.0
        if mortar:
            return _clamp8(62 + grain * 0.4), _clamp8(58 + grain * 0.4), _clamp8(52 + grain * 0.4)
        tone = _hash2(col_i % cols_n, row_i % rows_n, 37)
        warm = (tone - 0.5) * 28.0
        r = _clamp8(126 + warm + grain)
        g = _clamp8(118 + warm * 0.9 + grain)
        b = _clamp8(104 + warm * 0.7 + grain)
        return r, g, b

    def timber(u: float, v: float) -> tuple[int, int, int]:
        plank = math.floor(v * 6)
        tv = (v * 6) - plank
        seam = tv < 0.05 or tv > 0.95
        grain = _fbm(u * 0.5, v * 4.0, 4, 3, 43)
        shade = (_hash2(0, plank, 47) - 0.5) * 20.0
        if seam:
            return 46, 30, 18
        r = _clamp8(108 + grain * 36 + shade)
        g = _clamp8(72 + grain * 26 + shade * 0.7)
        b = _clamp8(42 + grain * 16 + shade * 0.5)
        return r, g, b

    def roof(u: float, v: float) -> tuple[int, int, int]:
        rows_n, cols_n = 8, 6
        fy = v * rows_n
        ri = math.floor(fy)
        ty = fy - ri
        fx = u * cols_n + (0.5 if (ri % 2) else 0.0)
        ci = math.floor(fx)
        tx = fx - ci
        lip = ty < 0.14 or tx < 0.06
        tone = _hash2(ci % cols_n, ri % rows_n, 59)
        n = (_fbm(u, v, 8, 2, 61) - 0.5) * 20.0
        mul = 0.62 if lip else 1.0
        r = _clamp8((124 + tone * 28 + n) * mul)
        g = _clamp8((64 + tone * 18 + n * 0.7) * mul)
        b = _clamp8((48 + tone * 14 + n * 0.6) * mul)
        return r, g, b

    def stone(u: float, v: float) -> tuple[int, int, int]:
        rows_n, cols_n = 5, 3
        fy = v * rows_n
        ri = math.floor(fy)
        ty = fy - ri
        fx = u * cols_n + (0.5 if (ri % 2) else 0.0)
        ci = math.floor(fx)
        tx = fx - ci
        mortar = tx < 0.05 or tx > 0.95 or ty < 0.07 or ty > 0.93
        n = (_fbm(u, v, 6, 3, 71) - 0.5) * 30.0
        if mortar:
            return _clamp8(74 + n * 0.3), _clamp8(72 + n * 0.3), _clamp8(68 + n * 0.3)
        blk = (_hash2(ci % cols_n, ri % rows_n, 73) - 0.5) * 24.0
        r = _clamp8(136 + blk + n)
        g = _clamp8(131 + blk + n)
        b = _clamp8(122 + blk + n)
        return r, g, b

    def metal(u: float, v: float) -> tuple[int, int, int]:
        n = _fbm(u, v, 8, 3, 83)
        streak = _tile_noise(u, v * 0.3, 16, 89)
        val = 58 + n * 38 + streak * 18
        return _clamp8(val), _clamp8(val + 3), _clamp8(val + 10)

    def foliage(u: float, v: float) -> tuple[int, int, int]:
        n = _fbm(u, v, 6, 3, 101)
        needles = _tile_noise(u, v, 24, 107)
        r = _clamp8(28 + n * 24 + needles * 12)
        g = _clamp8(64 + n * 42 + needles * 24)
        b = _clamp8(32 + n * 18 + needles * 10)
        return r, g, b

    def rocks(u: float, v: float) -> tuple[int, int, int]:
        n = _fbm(u, v, 5, 3, 113)
        cr = _tile_noise(u, v, 16, 127)
        v0 = 84 + n * 48 + (cr - 0.5) * 26
        return _clamp8(v0 + 4), _clamp8(v0), _clamp8(v0 - 4)

    def ember(u: float, v: float) -> tuple[int, int, int]:
        n = _fbm(u, v, 6, 3, 131)
        hot = max(0.0, n - 0.38) / 0.62
        r = _clamp8(70 + hot * 185)
        g = _clamp8(26 + (hot ** 1.5) * 145)
        b = _clamp8(16 + (hot ** 2.4) * 55)
        return r, g, b

    def make_cloth(base: tuple[int, int, int], seed: int) -> Callable[[float, float], tuple[int, int, int]]:
        def _fn(u: float, v: float) -> tuple[int, int, int]:
            n = (_fbm(u, v, 6, 2, seed) - 0.5) * 28.0
            weave = (_tile_noise(u, v, 24, seed + 7) - 0.5) * 12.0
            return (
                _clamp8(base[0] + n + weave),
                _clamp8(base[1] + n + weave),
                _clamp8(base[2] + n + weave),
            )
        return _fn

    specs: list[tuple[str, int, Callable[[float, float], tuple[int, int, int]]]] = [
        ("ASH_GRASS.PNG", sz, grass),
        ("ASH_COBBLE.PNG", sz, cobble),
        ("ASH_TIMBER.PNG", sz, timber),
        ("ASH_ROOF.PNG", sz, roof),
        ("ASH_STONE.PNG", sz, stone),
        ("ASH_METAL.PNG", sz, metal),
        ("ASH_FOLIAGE.PNG", sz, foliage),
        ("ASH_ROCKS.PNG", sz, rocks),
        ("ASH_EMBER.PNG", 64, ember),
        ("ASH_SKIN.PNG", 64, make_cloth((206, 164, 132), 149)),
        ("ASH_NPC_HERO.PNG", 64, make_cloth((58, 92, 132), 151)),
        ("ASH_NPC_BRAN.PNG", 64, make_cloth((118, 66, 42), 157)),
        ("ASH_NPC_MIRA.PNG", 64, make_cloth((142, 68, 78), 163)),
        ("ASH_NPC_VARD.PNG", 64, make_cloth((92, 102, 114), 167)),
        ("ASH_NPC_KALE.PNG", 64, make_cloth((56, 102, 66), 173)),
        ("ASH_NPC_WOLF.PNG", 64, make_cloth((88, 86, 84), 179)),
        ("ASH_NPC_RAIDER.PNG", 64, make_cloth((112, 42, 38), 181)),
    ]
    for name, dim, fn in specs:
        _gen_texture(tex_dir / name, dim, fn)


@dataclass
class _MeshBuilder:
    name: str
    material_index: int
    tile_m: float = 2.5
    positions: list[tuple[float, float, float]] = field(default_factory=list)
    normals: list[tuple[float, float, float]] = field(default_factory=list)
    uvs: list[tuple[float, float]] = field(default_factory=list)
    indices: list[int] = field(default_factory=list)

    def add_tri(
        self,
        p0: tuple[float, float, float],
        p1: tuple[float, float, float],
        p2: tuple[float, float, float],
        uv0: tuple[float, float] = (0.0, 0.0),
        uv1: tuple[float, float] = (1.0, 0.0),
        uv2: tuple[float, float] = (0.5, 1.0),
    ) -> None:
        ux, uy, uz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
        vx, vy, vz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
        nx = uy * vz - uz * vy
        ny = uz * vx - ux * vz
        nz = ux * vy - uy * vx
        length = math.sqrt(nx * nx + ny * ny + nz * nz)
        if length < 1e-8:
            return
        n = (nx / length, ny / length, nz / length)
        base = len(self.positions)
        self.positions.extend([p0, p1, p2])
        self.normals.extend([n, n, n])
        self.uvs.extend([uv0, uv1, uv2])
        self.indices.extend([base, base + 1, base + 2])

    def add_quad(
        self,
        p0: tuple[float, float, float],
        p1: tuple[float, float, float],
        p2: tuple[float, float, float],
        p3: tuple[float, float, float],
    ) -> None:
        du = math.dist(p0, p1) / max(0.1, self.tile_m)
        dv = math.dist(p0, p3) / max(0.1, self.tile_m)
        self.add_tri(p0, p1, p2, (0.0, 0.0), (du, 0.0), (du, dv))
        self.add_tri(p0, p2, p3, (0.0, 0.0), (du, dv), (0.0, dv))

    def add_box(
        self,
        cx: float,
        cy: float,
        cz: float,
        sx: float,
        sy: float,
        sz: float,
    ) -> None:
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        # Outward CCW faces in right-handed Y-up space.
        self.add_quad((x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0))  # +Y
        self.add_quad((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1))  # -Y
        self.add_quad((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1))  # +Z
        self.add_quad((x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0))  # -Z
        self.add_quad((x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1))  # +X
        self.add_quad((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0))  # -X

    def add_pitched_roof(
        self,
        cx: float,
        base_y: float,
        cz: float,
        sx: float,
        ridge_h: float,
        sz: float,
    ) -> None:
        hx, hz = sx * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        z0, z1 = cz - hz, cz + hz
        ry = base_y + ridge_h
        # Two sloped roof planes running along Z + front/back gables.
        self.add_quad((x0, base_y, z0), (x0, base_y, z1), (cx, ry, z1), (cx, ry, z0))
        self.add_quad((x1, base_y, z1), (x1, base_y, z0), (cx, ry, z0), (cx, ry, z1))
        tw = sx / max(0.1, self.tile_m)
        th = ridge_h / max(0.1, self.tile_m)
        self.add_tri((x0, base_y, z1), (x1, base_y, z1), (cx, ry, z1), (0.0, 0.0), (tw, 0.0), (tw * 0.5, th))
        self.add_tri((x1, base_y, z0), (x0, base_y, z0), (cx, ry, z0), (0.0, 0.0), (tw, 0.0), (tw * 0.5, th))

    def add_cone(
        self,
        cx: float,
        base_y: float,
        cz: float,
        radius: float,
        height: float,
        sides: int = 6,
    ) -> None:
        apex = (cx, base_y + height, cz)
        ring: list[tuple[float, float, float]] = []
        for i in range(sides):
            ang = 2.0 * math.pi * i / sides
            ring.append((cx + math.cos(ang) * radius, base_y, cz + math.sin(ang) * radius))
        u_scale = (2.0 * math.pi * radius) / max(0.1, self.tile_m)
        v_scale = height / max(0.1, self.tile_m)
        for i in range(sides):
            p0 = ring[i]
            p1 = ring[(i + 1) % sides]
            u0 = (i / sides) * u_scale
            u1 = ((i + 1) / sides) * u_scale
            self.add_tri(p0, apex, p1, (u0, 0.0), (0.5 * (u0 + u1), v_scale), (u1, 0.0))


def _gx(gothic_x_m: float) -> float:
    """Convert Gothic world X (metres) to glTF right-handed X so gltfToGothicCm (-x*100) lands at gothic_x_m."""
    return -gothic_x_m


def _valley_height(x: float, z: float) -> float:
    """Flat central village bowl (|x|<=20, -24<=z<=24), gently rising perimeter hills."""
    rx = max(0.0, abs(x) - 22.0) / 28.0
    rz = max(0.0, abs(z - 4.0) - 28.0) / 22.0
    rim = math.sqrt(rx * rx + rz * rz)
    hill = (rim * rim) * 5.2
    ripple = 0.25 * math.sin(x * 0.14) * math.cos(z * 0.14) * min(1.0, rim * 1.5)
    return round(hill + ripple, 4)


def _pack_glb(
    out_glb: Path,
    materials: list[dict[str, Any]],
    meshes: list[_MeshBuilder],
    markers: list[dict[str, Any]] | None = None,
    textures: list[dict[str, Any]] | None = None,
    images: list[dict[str, Any]] | None = None,
) -> Path:
    bin_buf = bytearray()
    buffer_views: list[dict[str, Any]] = []
    accessors: list[dict[str, Any]] = []
    gltf_meshes: list[dict[str, Any]] = []
    nodes: list[dict[str, Any]] = []

    def _append_view(data: bytes, target: int) -> int:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        offset = len(bin_buf)
        bin_buf.extend(data)
        view_idx = len(buffer_views)
        buffer_views.append(
            {
                "buffer": 0,
                "byteOffset": offset,
                "byteLength": len(data),
                "target": target,
            }
        )
        return view_idx

    for mb in meshes:
        if not mb.indices:
            continue
        pos_bytes = bytearray()
        min_v = [float("inf"), float("inf"), float("inf")]
        max_v = [float("-inf"), float("-inf"), float("-inf")]
        for x, y, z in mb.positions:
            pos_bytes.extend(struct.pack("<fff", x, y, z))
            min_v[0] = min(min_v[0], x)
            min_v[1] = min(min_v[1], y)
            min_v[2] = min(min_v[2], z)
            max_v[0] = max(max_v[0], x)
            max_v[1] = max(max_v[1], y)
            max_v[2] = max(max_v[2], z)
        nrm_bytes = bytearray()
        for nx, ny, nz in mb.normals:
            nrm_bytes.extend(struct.pack("<fff", nx, ny, nz))
        uv_bytes = bytearray()
        for u, v in mb.uvs:
            uv_bytes.extend(struct.pack("<ff", u, v))
        idx_bytes = bytearray()
        for i in mb.indices:
            idx_bytes.extend(struct.pack("<I", i))

        v_pos = _append_view(bytes(pos_bytes), 34962)
        v_nrm = _append_view(bytes(nrm_bytes), 34962)
        v_uv = _append_view(bytes(uv_bytes), 34962)
        v_idx = _append_view(bytes(idx_bytes), 34963)

        a_pos = len(accessors)
        accessors.append(
            {
                "bufferView": v_pos,
                "componentType": 5126,
                "count": len(mb.positions),
                "type": "VEC3",
                "min": [round(v, 4) for v in min_v],
                "max": [round(v, 4) for v in max_v],
            }
        )
        a_nrm = len(accessors)
        accessors.append(
            {
                "bufferView": v_nrm,
                "componentType": 5126,
                "count": len(mb.normals),
                "type": "VEC3",
            }
        )
        a_uv = len(accessors)
        accessors.append(
            {
                "bufferView": v_uv,
                "componentType": 5126,
                "count": len(mb.uvs),
                "type": "VEC2",
            }
        )
        a_idx = len(accessors)
        accessors.append(
            {
                "bufferView": v_idx,
                "componentType": 5125,
                "count": len(mb.indices),
                "type": "SCALAR",
            }
        )

        mesh_idx = len(gltf_meshes)
        gltf_meshes.append(
            {
                "name": mb.name,
                "primitives": [
                    {
                        "attributes": {
                            "POSITION": a_pos,
                            "NORMAL": a_nrm,
                            "TEXCOORD_0": a_uv,
                        },
                        "indices": a_idx,
                        "material": mb.material_index,
                        "mode": 4,
                    }
                ],
            }
        )
        nodes.append({"name": mb.name, "mesh": mesh_idx})

    if markers:
        nodes.extend(markers)

    while len(bin_buf) % 4 != 0:
        bin_buf.append(0)

    gltf: dict[str, Any] = {
        "asset": {"version": "2.0", "generator": "build_ashvale_world.py"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": gltf_meshes,
        "materials": materials,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_buf)}],
    }
    if textures:
        gltf["textures"] = textures
    if images:
        gltf["images"] = images

    json_bytes = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_buf)
    header = struct.pack("<III", GLB_MAGIC, 2, total_len)
    c_json = struct.pack("<II", len(json_bytes), CHUNK_JSON) + json_bytes
    c_bin = struct.pack("<II", len(bin_buf), CHUNK_BIN) + bytes(bin_buf)

    out_glb.parent.mkdir(parents=True, exist_ok=True)
    out_glb.write_bytes(header + c_json + c_bin)
    return out_glb


def _build_ashvale_meshes() -> tuple[list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]], list[_MeshBuilder]]:
    tex_names = [
        ("EARTH_GRASS", "ASH_GRASS.TGA", [0.88, 0.94, 0.84, 1.0], 0.92, 0.0),
        ("STONE_COBBLE", "ASH_COBBLE.TGA", [0.95, 0.94, 0.90, 1.0], 0.85, 0.0),
        ("WOOD_TIMBER", "ASH_TIMBER.TGA", [0.95, 0.90, 0.84, 1.0], 0.80, 0.0),
        ("STONE_TOWER", "ASH_STONE.TGA", [0.95, 0.94, 0.92, 1.0], 0.88, 0.0),
        ("METAL_ANVIL", "ASH_METAL.TGA", [0.85, 0.86, 0.90, 1.0], 0.35, 0.85),
        ("FOLIAGE_PINE", "ASH_FOLIAGE.TGA", [0.88, 0.95, 0.88, 1.0], 0.90, 0.0),
        ("ROCK_CLIFF", "ASH_ROCKS.TGA", [0.92, 0.90, 0.88, 1.0], 0.95, 0.0),
        ("WOOD_ROOF", "ASH_ROOF.TGA", [0.95, 0.88, 0.84, 1.0], 0.84, 0.0),
        ("FIRE_EMBER", "ASH_EMBER.TGA", [1.0, 0.92, 0.82, 1.0], 0.60, 0.0),
    ]
    materials: list[dict[str, Any]] = []
    textures: list[dict[str, Any]] = []
    images: list[dict[str, Any]] = []
    for i, (mname, img_name, bcf, rough, metal_f) in enumerate(tex_names):
        images.append({"name": img_name, "uri": img_name})
        textures.append({"source": i})
        pbr: dict[str, Any] = {
            "baseColorFactor": bcf,
            "baseColorTexture": {"index": i},
            "roughnessFactor": rough,
        }
        if metal_f > 0.0:
            pbr["metallicFactor"] = metal_f
        materials.append({"name": mname, "pbrMetallicRoughness": pbr})

    terrain = _MeshBuilder("Terrain", 0, tile_m=4.0)
    cobble = _MeshBuilder("VillageCobble", 1, tile_m=2.2)
    timber = _MeshBuilder("VillageTimber", 2, tile_m=2.4)
    stone = _MeshBuilder("WatchtowerStone", 3, tile_m=2.6)
    metal = _MeshBuilder("ForgeMetal", 4, tile_m=1.2)
    foliage = _MeshBuilder("ForestFoliage", 5, tile_m=2.0)
    rocks = _MeshBuilder("ValleyRocks", 6, tile_m=2.2)
    roof = _MeshBuilder("VillageRoofs", 7, tile_m=2.0)
    ember = _MeshBuilder("ForgeEmbers", 8, tile_m=1.0)

    # 1. 100x100 m rolling valley terrain (20x20 grid, 5 m step).
    grid_n = 20
    half = 50.0
    step = (2.0 * half) / grid_n
    for iz in range(grid_n):
        for ix in range(grid_n):
            x0 = -half + ix * step
            x1 = x0 + step
            z0 = -half + iz * step
            z1 = z0 + step
            p00 = (x0, _valley_height(x0, z0), z0)
            p10 = (x1, _valley_height(x1, z0), z0)
            p01 = (x0, _valley_height(x0, z1), z1)
            p11 = (x1, _valley_height(x1, z1), z1)
            uv00 = (x0 / 4.0, z0 / 4.0)
            uv10 = (x1 / 4.0, z0 / 4.0)
            uv01 = (x0 / 4.0, z1 / 4.0)
            uv11 = (x1 / 4.0, z1 / 4.0)
            terrain.add_tri(p00, p01, p10, uv00, uv01, uv10)
            terrain.add_tri(p10, p01, p11, uv10, uv01, uv11)

    # 2. Cobblestone Village Square & Roads (slightly above ground at Y=0.03).
    def add_road(gx0: float, gz0: float, gx1: float, gz1: float) -> None:
        xa, xb = min(_gx(gx0), _gx(gx1)), max(_gx(gx0), _gx(gx1))
        cobble.add_quad((xa, 0.03, gz0), (xa, 0.03, gz1), (xb, 0.03, gz1), (xb, 0.03, gz0))

    add_road(-9.0, -6.0, 9.0, 9.0)     # Central square
    add_road(-2.5, -22.0, 2.5, -6.0)   # South road
    add_road(-2.2, 9.0, 2.2, 21.0)     # North road to watchtower
    add_road(-16.0, 3.0, -9.0, 8.5)    # West lane to Bran's Forge
    add_road(9.0, 2.5, 16.0, 7.5)      # East lane to Ashen Hearth Inn

    # 3. Bran's Forge at Gothic (-14, 0, 6) m: open pavilion + stone hearth + glowing coals.
    for px, pz in [(-17.0, 3.5), (-11.0, 3.5), (-17.0, 8.5), (-11.0, 8.5)]:
        timber.add_box(_gx(px), 1.75, pz, 0.35, 3.5, 0.35)
    roof.add_pitched_roof(_gx(-14.0), 3.4, 6.0, 7.4, 1.9, 6.4)
    stone.add_box(_gx(-16.7), 1.3, 6.0, 1.3, 2.6, 2.5)  # Forge hearth & chimney base
    stone.add_box(_gx(-16.7), 3.8, 6.0, 0.85, 2.5, 0.95)  # Chimney
    ember.add_box(_gx(-15.9), 1.02, 6.0, 0.6, 0.25, 1.3)  # Glowing forge fire bed
    metal.add_box(_gx(-14.8), 0.12, 5.5, 1.1, 0.24, 0.8)  # Anvil plinth

    # 4. Ashen Hearth Inn at Gothic (14, 0, 5) m: timber hall + stone foundation + porch.
    stone.add_box(_gx(14.0), 0.45, 5.0, 7.4, 0.9, 9.4)
    timber.add_box(_gx(14.0), 2.25, 5.0, 7.0, 2.7, 9.0)
    roof.add_pitched_roof(_gx(14.0), 3.6, 5.0, 8.2, 2.4, 10.2)
    stone.add_box(_gx(16.8), 3.2, 5.2, 1.1, 6.4, 1.1)  # Tavern chimney

    # 5. Watchtower at Gothic (2, 0, 19) m: 7 m stone tower + battlements.
    stone.add_box(_gx(2.0), 3.5, 19.0, 4.6, 7.0, 4.6)
    for bx, bz in [(0.1, 17.1), (3.9, 17.1), (0.1, 20.9), (3.9, 20.9)]:
        stone.add_box(_gx(bx), 7.45, bz, 0.9, 0.9, 0.9)
    ember.add_box(_gx(2.0), 7.15, 19.0, 1.0, 0.35, 1.0)  # Tower signal brazier

    # 6. North Forest Edge pine trees & boulders + Raider camp at Gothic (18, 0, 35) m.
    pine_coords = [
        (-22.0, 28.0), (-18.0, 36.0), (-13.0, 38.0), (-8.0, 33.0),
        (-24.0, 34.0), (-4.0, 38.0), (5.0, 37.0), (11.0, 36.0),
        (22.0, 31.0), (24.0, 38.0), (-19.0, 22.0), (20.0, 24.0),
        (-12.0, -14.0), (13.0, -15.0), (-21.0, -4.0), (22.0, -5.0),
    ]
    for tx, tz in pine_coords:
        g_x = _gx(tx)
        ty = _valley_height(g_x, tz)
        timber.add_box(g_x, ty + 1.1, tz, 0.45, 2.2, 0.45)
        foliage.add_cone(g_x, ty + 1.8, tz, 2.1, 3.4, sides=7)
        foliage.add_cone(g_x, ty + 3.6, tz, 1.5, 2.8, sides=7)

    boulder_coords = [
        (-15.0, 35.0, 1.6), (-10.0, 37.0, 2.0), (15.0, 34.0, 1.7),
        (20.5, 36.5, 2.2), (0.0, 39.0, 2.4), (-22.0, 14.0, 1.8),
    ]
    for rx, rz, rs in boulder_coords:
        g_x = _gx(rx)
        ry = _valley_height(g_x, rz)
        rocks.add_box(g_x, ry + rs * 0.35, rz, rs, rs * 0.7, rs * 0.9)

    # Raider camp tent & campfire stones at Gothic (18, 0, 35) m.
    roof.add_pitched_roof(_gx(19.5), 0.0, 36.0, 3.2, 2.0, 3.4)
    rocks.add_box(_gx(17.5), 0.2, 34.2, 1.1, 0.4, 1.1)
    ember.add_box(_gx(17.5), 0.42, 34.2, 0.5, 0.16, 0.5)

    return materials, textures, images, [terrain, cobble, timber, stone, metal, foliage, rocks, roof, ember]


def _ashvale_markers() -> list[dict[str, Any]]:
    """Blender-convention marker empties matching mods/examples/ashvale_demo/data/worlds.json."""
    return [
        {"name": "WP_ASH_START", "translation": [_gx(0.0), 0.5, -15.0]},
        {"name": "WP_ASH_SQUARE", "translation": [_gx(0.0), 0.5, 0.0]},
        {"name": "WP_ASH_FORGE", "translation": [_gx(-12.8), 0.5, 5.6]},
        {"name": "WP_ASH_INN", "translation": [_gx(9.0), 0.5, 5.0]},
        {"name": "WP_ASH_TOWER", "translation": [_gx(1.2), 0.5, 15.2]},
        {"name": "WP_ASH_FOREST", "translation": [_gx(-16.0), 0.5, 32.0]},
        {"name": "WP_ASH_CAMP", "translation": [_gx(18.0), 0.5, 35.0]},
        {"name": "FP_ASH_GUARD", "translation": [_gx(2.5), 0.5, 4.0]},
        {"name": "FP_ASH_SCOUT", "translation": [_gx(-12.0), 0.5, 29.0]},
        {"name": "ZONE_VILLAGE_SQUARE", "translation": [_gx(0.0), 1.5, 2.0], "scale": [11.0, 4.0, 11.0]},
        {"name": "ZONE_BRAN_FORGE", "translation": [_gx(-14.0), 1.5, 6.0], "scale": [5.5, 3.5, 5.5]},
        {"name": "ZONE_FOREST_EDGE", "translation": [_gx(0.0), 1.0, 34.0], "scale": [24.0, 6.0, 24.0]},
        {"name": "SPAWN_BRAN", "translation": [_gx(-12.8), 0.5, 5.6]},
        {"name": "SPAWN_MIRA", "translation": [_gx(9.0), 0.5, 5.0]},
        {"name": "SPAWN_VARD", "translation": [_gx(1.2), 0.5, 15.2]},
        {"name": "SPAWN_KALE", "translation": [_gx(-16.0), 0.5, 32.0]},
        {"name": "SPAWN_WOLF", "translation": [_gx(-9.0), 0.5, 36.0]},
        {"name": "SPAWN_RAIDER", "translation": [_gx(18.0), 0.5, 35.0]},
        {"name": "MOB_ANVIL", "translation": [_gx(-15.0), 0.0, 5.5]},
        {"name": "MOB_HEARTH", "translation": [_gx(9.4), 0.0, 7.6]},
        {"name": "MOB_CHEST", "translation": [_gx(4.8), 0.0, 16.2]},
        {"name": "MOB_SIGNPOST", "translation": [_gx(1.2), 0.0, -11.0]},
        {"name": "LIGHT_FORGE_FIRE", "translation": [_gx(-16.0), 1.8, 6.0], "scale": [9.0, 9.0, 9.0]},
        {"name": "LIGHT_INN_LANTERN", "translation": [_gx(9.6), 2.4, 5.8], "scale": [10.0, 10.0, 10.0]},
        {"name": "LIGHT_TOWER_BRAZIER", "translation": [_gx(2.0), 7.6, 19.0], "scale": [13.0, 13.0, 13.0]},
    ]


def _write_humanoid_glb(out_glb: Path, cloth_mat: str, accent_mat: str, prop: str = "blade") -> None:
    """Build a stylized low-poly medieval RPG character .glb (1.78 m tall, Y=0 ground)."""
    mats = [
        {"name": cloth_mat, "alphaMode": "OPAQUE"},
        {"name": "ASH_SKIN", "alphaMode": "OPAQUE"},
        {"name": accent_mat, "alphaMode": "OPAQUE"},
        {"name": "ASH_METAL", "alphaMode": "OPAQUE"},
    ]
    cloth = _MeshBuilder("Cloth", 0, tile_m=0.8)
    skin = _MeshBuilder("Skin", 1, tile_m=0.5)
    accent = _MeshBuilder("Accent", 2, tile_m=0.8)
    metal = _MeshBuilder("Metal", 3, tile_m=0.6)

    # Boots & legs
    accent.add_box(-0.14, 0.22, 0.0, 0.16, 0.44, 0.20)
    accent.add_box(0.14, 0.22, 0.0, 0.16, 0.44, 0.20)
    cloth.add_box(-0.14, 0.62, 0.0, 0.17, 0.38, 0.19)
    cloth.add_box(0.14, 0.62, 0.0, 0.17, 0.38, 0.19)
    # Tunic / armor torso + belt + shoulder pads
    cloth.add_box(0.0, 1.08, 0.0, 0.50, 0.58, 0.28)
    accent.add_box(0.0, 0.84, 0.0, 0.53, 0.10, 0.31)
    accent.add_box(-0.30, 1.30, 0.0, 0.18, 0.16, 0.26)
    accent.add_box(0.30, 1.30, 0.0, 0.18, 0.16, 0.26)
    # Arms & hands
    cloth.add_box(-0.33, 1.04, 0.0, 0.13, 0.40, 0.14)
    cloth.add_box(0.33, 1.04, 0.0, 0.13, 0.40, 0.14)
    skin.add_box(-0.33, 0.80, 0.02, 0.10, 0.12, 0.10)
    skin.add_box(0.33, 0.80, 0.02, 0.10, 0.12, 0.10)
    # Neck, head, hair/helm
    skin.add_box(0.0, 1.42, 0.0, 0.14, 0.10, 0.14)
    skin.add_box(0.0, 1.58, 0.02, 0.24, 0.26, 0.25)
    accent.add_box(0.0, 1.72, 0.0, 0.27, 0.10, 0.28)
    # Cloak or backpack/sword silhouette
    if prop == "blade":
        metal.add_box(-0.26, 0.92, -0.18, 0.06, 0.88, 0.04)  # Sword slung on back
        accent.add_box(0.0, 1.05, -0.17, 0.44, 0.62, 0.06)   # Cloak
    elif prop == "hammer":
        accent.add_box(0.0, 0.88, 0.15, 0.44, 0.56, 0.05)    # Blacksmith apron
        metal.add_box(0.35, 0.72, 0.16, 0.12, 0.14, 0.24)    # Hammer head
    elif prop == "guard":
        metal.add_box(0.0, 1.12, 0.0, 0.54, 0.46, 0.31)      # Cuirass
        metal.add_box(0.0, 1.72, 0.01, 0.28, 0.14, 0.29)     # Steel helm
        metal.add_box(0.36, 1.15, 0.08, 0.05, 1.45, 0.05)    # Halberd/spear
    elif prop == "hood":
        cloth.add_box(0.0, 1.66, -0.04, 0.30, 0.24, 0.30)    # Ranger hood
        accent.add_box(0.0, 1.08, -0.18, 0.42, 0.52, 0.12)   # Scout pack

    _pack_glb(out_glb, mats, [cloth, skin, accent, metal])


def _write_wolf_glb(out_glb: Path) -> None:
    """Build a stylized quadruped Ash Wolf .glb (Y=0 ground)."""
    mats = [
        {"name": "ASH_NPC_WOLF", "alphaMode": "OPAQUE"},
        {"name": "ASH_ROCKS", "alphaMode": "OPAQUE"},
    ]
    fur = _MeshBuilder("WolfFur", 0, tile_m=0.6)
    dark = _MeshBuilder("WolfAccent", 1, tile_m=0.5)

    # Torso, chest, neck, head, snout, ears, tail, 4 legs
    fur.add_box(0.0, 0.58, 0.0, 0.38, 0.34, 0.96)
    fur.add_box(0.0, 0.72, 0.52, 0.28, 0.26, 0.30)
    dark.add_box(0.0, 0.68, 0.72, 0.16, 0.14, 0.22)  # Snout
    dark.add_box(-0.10, 0.89, 0.48, 0.07, 0.12, 0.06)
    dark.add_box(0.10, 0.89, 0.48, 0.07, 0.12, 0.06)
    fur.add_box(0.0, 0.64, -0.62, 0.10, 0.12, 0.38)  # Tail
    for lx, lz in [(-0.14, 0.34), (0.14, 0.34), (-0.14, -0.34), (0.14, -0.34)]:
        fur.add_box(lx, 0.24, lz, 0.11, 0.48, 0.11)

    _pack_glb(out_glb, mats, [fur, dark])


def _write_mob_glbs(mesh_dir: Path) -> dict[str, dict[str, str]]:
    """Build stylized interactive mob .glb props and return meshes.json entries."""
    entries: dict[str, dict[str, str]] = {}

    # 1. Blacksmith Anvil
    mats_anvil = [
        {"name": "ASH_METAL", "alphaMode": "OPAQUE"},
        {"name": "ASH_TIMBER", "alphaMode": "OPAQUE"},
    ]
    iron = _MeshBuilder("AnvilIron", 0, tile_m=0.8)
    wood = _MeshBuilder("AnvilStump", 1, tile_m=0.8)
    wood.add_box(0.0, 0.24, 0.0, 0.72, 0.48, 0.58)
    iron.add_box(0.0, 0.58, 0.0, 0.46, 0.22, 0.34)
    iron.add_box(0.0, 0.78, 0.0, 0.82, 0.20, 0.38)
    iron.add_box(0.52, 0.78, 0.0, 0.30, 0.14, 0.18)  # Horn
    _pack_glb(mesh_dir / "anvil.glb", mats_anvil, [iron, wood])
    entries["ANVIL"] = {"glb": "anvil.glb"}

    # 2. Watchtower Supply Chest
    mats_chest = [
        {"name": "ASH_TIMBER", "alphaMode": "OPAQUE"},
        {"name": "ASH_METAL", "alphaMode": "OPAQUE"},
    ]
    cw = _MeshBuilder("ChestWood", 0, tile_m=0.8)
    cm = _MeshBuilder("ChestBands", 1, tile_m=0.6)
    cw.add_box(0.0, 0.36, 0.0, 1.06, 0.72, 0.64)
    cm.add_box(-0.36, 0.37, 0.0, 0.08, 0.75, 0.68)
    cm.add_box(0.36, 0.37, 0.0, 0.08, 0.75, 0.68)
    cm.add_box(0.0, 0.46, 0.33, 0.16, 0.16, 0.05)  # Lock clasp
    _pack_glb(mesh_dir / "chest.glb", mats_chest, [cw, cm])
    entries["CHEST"] = {"glb": "chest.glb"}

    # 3. Inn Hearth Brazier
    mats_hearth = [
        {"name": "ASH_STONE", "alphaMode": "OPAQUE"},
        {"name": "ASH_EMBER", "alphaMode": "OPAQUE"},
    ]
    hs = _MeshBuilder("HearthStone", 0, tile_m=1.0)
    he = _MeshBuilder("HearthFire", 1, tile_m=0.6)
    hs.add_box(0.0, 0.32, 0.0, 1.15, 0.64, 1.15)
    he.add_box(0.0, 0.68, 0.0, 0.72, 0.18, 0.72)
    _pack_glb(mesh_dir / "hearth.glb", mats_hearth, [hs, he])
    entries["HEARTH"] = {"glb": "hearth.glb"}

    # 4. Valley Signpost
    mats_sign = [
        {"name": "ASH_TIMBER", "alphaMode": "OPAQUE"},
        {"name": "ASH_STONE", "alphaMode": "OPAQUE"},
    ]
    sw = _MeshBuilder("SignWood", 0, tile_m=1.0)
    sb = _MeshBuilder("SignBase", 1, tile_m=0.8)
    sb.add_box(0.0, 0.16, 0.0, 0.55, 0.32, 0.55)
    sw.add_box(0.0, 1.25, 0.0, 0.18, 2.30, 0.18)
    sw.add_box(0.24, 2.08, 0.0, 1.15, 0.28, 0.08)
    sw.add_box(-0.20, 1.72, 0.0, 0.96, 0.24, 0.08)
    _pack_glb(mesh_dir / "signpost.glb", mats_sign, [sw, sb])
    entries["SIGNPOST"] = {"glb": "signpost.glb"}

    return entries


def build_ashvale_assets(game_dir: Path) -> None:
    """Populate procedural textures and character/mob .glb meshes under `game_dir/content/`."""
    tex_dir = game_dir / "content" / "textures"
    mesh_dir = game_dir / "content" / "meshes"
    mesh_dir.mkdir(parents=True, exist_ok=True)

    _build_ashvale_textures(tex_dir)

    mesh_entries = _write_mob_glbs(mesh_dir)
    humanoids = [
        ("ASH_HERO", "ash_hero.glb", "ASH_NPC_HERO", "ASH_TIMBER", "blade"),
        ("ASH_BRAN", "ash_bran.glb", "ASH_NPC_BRAN", "ASH_ROCKS", "hammer"),
        ("ASH_MIRA", "ash_mira.glb", "ASH_NPC_MIRA", "ASH_TIMBER", "none"),
        ("ASH_VARD", "ash_vard.glb", "ASH_NPC_VARD", "ASH_METAL", "guard"),
        ("ASH_KALE", "ash_kale.glb", "ASH_NPC_KALE", "ASH_TIMBER", "hood"),
        ("ASH_RAIDER", "ash_raider.glb", "ASH_NPC_RAIDER", "ASH_ROCKS", "blade"),
    ]
    for key, fname, cloth, accent, prop in humanoids:
        _write_humanoid_glb(mesh_dir / fname, cloth, accent, prop=prop)
        mesh_entries[key] = {"glb": fname}

    _write_wolf_glb(mesh_dir / "ash_wolf.glb")
    mesh_entries["ASH_WOLF"] = {"glb": "ash_wolf.glb"}

    (mesh_dir / "meshes.json").write_text(
        json.dumps(mesh_entries, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )


def write_ashvale_scene_glb(out_glb: Path) -> Path:
    """Synthesize the deterministic 100x100 m Ashvale valley glTF 2.0 .glb file."""
    materials, textures, images, meshes = _build_ashvale_meshes()
    markers = _ashvale_markers()
    return _pack_glb(out_glb, materials, meshes, markers=markers, textures=textures, images=images)


def build_ashvale_world(out_world: Path, *, python_only: bool = False) -> Path:
    """Generate Ashvale .glb into a temp dir and compile it into `out_world`."""
    with tempfile.TemporaryDirectory(prefix="ashvale-glb-") as tmp:
        glb_path = Path(tmp) / "ashvale_scene.glb"
        write_ashvale_scene_glb(glb_path)
        cmd = [
            sys.executable,
            str(REPO_ROOT / "scripts" / "gothic_mod.py"),
            "build-world",
            str(glb_path),
            "--out",
            str(out_world),
            "--world-id",
            "ashvale_demo:valley",
            "--world-name",
            "ASHVALE.ZEN",
        ]
        if python_only:
            cmd.append("--python-only")
        subprocess.run(cmd, check=True)
    return out_world


def stage_ashvale_game(dest_dir: Path, *, python_only: bool = False) -> Path:
    """Copy mods/examples/ashvale_demo/ to `dest_dir` and populate content/worlds, textures, meshes."""
    if dest_dir.exists():
        shutil.rmtree(dest_dir)
    shutil.copytree(ASHVALE_SRC, dest_dir)
    build_ashvale_assets(dest_dir)
    build_ashvale_world(dest_dir / "content" / "worlds" / "ASHVALE", python_only=python_only)
    return dest_dir


def stage_catalog_sources(dest_dir: Path, *, python_only: bool = True) -> Path:
    """Copy mods/examples/ to `dest_dir` with compiled Ashvale valley & assets for catalog packing."""
    if dest_dir.exists():
        shutil.rmtree(dest_dir)
    shutil.copytree(EXAMPLES_SRC, dest_dir)
    ashvale_dir = dest_dir / "ashvale_demo"
    build_ashvale_assets(ashvale_dir)
    build_ashvale_world(ashvale_dir / "content" / "worlds" / "ASHVALE", python_only=python_only)
    return dest_dir


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the procedural 100x100 m Ashvale valley world (zero Gothic II assets)."
    )
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write-glb", type=Path, help="Write only the source ashvale_scene.glb")
    mode.add_argument("--out-world", type=Path, help="Build content/worlds/ashvale/ into this directory")
    mode.add_argument("--stage-game", type=Path, help="Stage a full runnable ashvale_demo game directory")
    mode.add_argument(
        "--stage-catalog",
        type=Path,
        help="Stage mods/examples/ with built ashvale_demo world for `gothic-mod pack-catalog`",
    )
    parser.add_argument(
        "--python-only",
        action="store_true",
        help="Force pure-Python world builder even if C++ gothic-mod-runner is built",
    )
    args = parser.parse_args(argv)

    if args.write_glb:
        out = write_ashvale_scene_glb(args.write_glb)
        print(f"Wrote Ashvale scene GLB: {out} ({out.stat().st_size} bytes)")
        return 0
    if args.out_world:
        out = build_ashvale_world(args.out_world, python_only=args.python_only)
        print(f"Built Ashvale world package: {out}")
        return 0
    if args.stage_game:
        out = stage_ashvale_game(args.stage_game, python_only=args.python_only)
        print(f"Staged standalone game: {out}")
        return 0
    if args.stage_catalog:
        out = stage_catalog_sources(args.stage_catalog, python_only=args.python_only)
        print(f"Staged catalog source tree: {out}")
        return 0
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
