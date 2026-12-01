#!/usr/bin/env python3
"""Procedural 100x100 m Ashvale valley (.glb) generator & world staging helper.

Why a generator instead of committing .glb files to git?
Repository CI (`scripts/large_files.py`) forbids binary 3D formats (.glb, .dds,
.blend) in git history. This script deterministically synthesizes the 100x100 m
Ashvale valley scene (terrain, cobblestone square & roads, Bran's Forge, Ashen
Hearth Inn, Watchtower, north pine forest, raider camp, and Blender-convention
marker empties) and builds `content/worlds/ashvale/` via `gothic-mod build-world`.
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
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
ASHVALE_SRC = REPO_ROOT / "mods" / "examples" / "ashvale_demo"
EXAMPLES_SRC = REPO_ROOT / "mods" / "examples"

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942


@dataclass
class _MeshBuilder:
    name: str
    material_index: int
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
        self.add_tri(p0, p1, p2, (0.0, 0.0), (1.0, 0.0), (1.0, 1.0))
        self.add_tri(p0, p2, p3, (0.0, 0.0), (1.0, 1.0), (0.0, 1.0))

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
        self.add_tri((x0, base_y, z1), (x1, base_y, z1), (cx, ry, z1))
        self.add_tri((x1, base_y, z0), (x0, base_y, z0), (cx, ry, z0))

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
        for i in range(sides):
            p0 = ring[i]
            p1 = ring[(i + 1) % sides]
            # Right-handed Y-up outward winding: p1 -> p0 -> apex.
            self.add_tri(p1, p0, apex)


def _valley_height(x: float, z: float) -> float:
    """Flat playable basin [-26..26] x [-24..39] m with gentle rim hills outside."""
    dx = max(0.0, abs(x) - 26.0)
    dz_south = max(0.0, -24.0 - z)
    dz_north = max(0.0, z - 39.0)
    rim = math.sqrt(dx * dx + dz_south * dz_south + dz_north * dz_north)
    if rim <= 0.0:
        return 0.0
    t = min(1.0, rim / 24.0)
    return 4.5 * (t * t)


def _build_ashvale_meshes() -> tuple[list[dict[str, Any]], list[_MeshBuilder]]:
    materials = [
        {"name": "EARTH_GRASS", "pbrMetallicRoughness": {"baseColorFactor": [0.28, 0.38, 0.22, 1.0], "roughnessFactor": 0.92}},
        {"name": "STONE_COBBLE", "pbrMetallicRoughness": {"baseColorFactor": [0.46, 0.45, 0.42, 1.0], "roughnessFactor": 0.85}},
        {"name": "WOOD_TIMBER", "pbrMetallicRoughness": {"baseColorFactor": [0.42, 0.27, 0.16, 1.0], "roughnessFactor": 0.80}},
        {"name": "STONE_TOWER", "pbrMetallicRoughness": {"baseColorFactor": [0.52, 0.50, 0.48, 1.0], "roughnessFactor": 0.88}},
        {"name": "METAL_ANVIL", "pbrMetallicRoughness": {"baseColorFactor": [0.22, 0.23, 0.26, 1.0], "metallicFactor": 0.85, "roughnessFactor": 0.35}},
        {"name": "FOLIAGE_PINE", "pbrMetallicRoughness": {"baseColorFactor": [0.15, 0.31, 0.16, 1.0], "roughnessFactor": 0.90}},
        {"name": "ROCK_CLIFF", "pbrMetallicRoughness": {"baseColorFactor": [0.36, 0.35, 0.34, 1.0], "roughnessFactor": 0.95}},
    ]

    terrain = _MeshBuilder("Terrain", 0)
    cobble = _MeshBuilder("VillageCobble", 1)
    timber = _MeshBuilder("VillageTimber", 2)
    stone = _MeshBuilder("WatchtowerStone", 3)
    metal = _MeshBuilder("ForgeMetal", 4)
    foliage = _MeshBuilder("ForestFoliage", 5)
    rocks = _MeshBuilder("ValleyRocks", 6)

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
            # Upward +Y normal in right-handed Y-up space.
            terrain.add_tri(p00, p01, p10)
            terrain.add_tri(p10, p01, p11)

    # 2. Cobblestone Village Square & Roads (slightly above ground at Y=0.03).
    cobble.add_quad((-9.0, 0.03, -6.0), (-9.0, 0.03, 9.0), (9.0, 0.03, 9.0), (9.0, 0.03, -6.0))
    cobble.add_quad((-2.5, 0.03, -22.0), (-2.5, 0.03, -6.0), (2.5, 0.03, -6.0), (2.5, 0.03, -22.0))
    cobble.add_quad((-2.2, 0.03, 9.0), (-2.2, 0.03, 21.0), (2.2, 0.03, 21.0), (2.2, 0.03, 9.0))
    cobble.add_quad((-16.0, 0.03, 3.0), (-16.0, 0.03, 8.5), (-9.0, 0.03, 8.5), (-9.0, 0.03, 3.0))
    cobble.add_quad((9.0, 0.03, 2.5), (9.0, 0.03, 7.5), (16.0, 0.03, 7.5), (16.0, 0.03, 2.5))

    # 3. Bran's Forge at (-14, 0, 6) m: open pavilion + stone hearth + metal anvil.
    for px, pz in [(-17.0, 3.5), (-11.0, 3.5), (-17.0, 8.5), (-11.0, 8.5)]:
        timber.add_box(px, 1.75, pz, 0.35, 3.5, 0.35)
    timber.add_pitched_roof(-14.0, 3.4, 6.0, 7.2, 1.8, 6.2)
    stone.add_box(-16.7, 1.3, 6.0, 1.2, 2.6, 2.4)  # Forge hearth & chimney base
    stone.add_box(-16.7, 3.8, 6.0, 0.8, 2.5, 0.9)  # Chimney
    metal.add_box(-15.0, 0.45, 5.5, 0.9, 0.9, 0.5)  # Blacksmith anvil block

    # 4. Ashen Hearth Inn at (14, 0, 5) m: timber hall + stone foundation + porch.
    stone.add_box(14.0, 0.45, 5.0, 7.4, 0.9, 9.4)
    timber.add_box(14.0, 2.25, 5.0, 7.0, 2.7, 9.0)
    timber.add_pitched_roof(14.0, 3.6, 5.0, 8.0, 2.3, 10.0)
    stone.add_box(16.8, 3.2, 5.2, 1.1, 6.4, 1.1)  # Tavern chimney

    # 5. Watchtower at (2, 0, 19) m: 7 m stone tower + battlements + supply chest.
    stone.add_box(2.0, 3.5, 19.0, 4.6, 7.0, 4.6)
    for bx, bz in [(0.1, 17.1), (3.9, 17.1), (0.1, 20.9), (3.9, 20.9)]:
        stone.add_box(bx, 7.45, bz, 0.9, 0.9, 0.9)
    timber.add_box(4.2, 0.4, 18.5, 1.1, 0.8, 0.7)  # Watchtower supply chest

    # 6. Signpost near South Road at (1.2, 0, -11.0) m.
    timber.add_box(1.2, 1.2, -11.0, 0.18, 2.4, 0.18)
    timber.add_box(1.2, 2.05, -11.0, 1.3, 0.25, 0.08)

    # 7. North Forest Edge pine trees & boulders + Raider camp at (18, 0, 35) m.
    pine_coords = [
        (-22.0, 28.0), (-18.0, 36.0), (-13.0, 38.0), (-8.0, 33.0),
        (-24.0, 34.0), (-4.0, 38.0), (5.0, 37.0), (11.0, 36.0),
        (22.0, 31.0), (24.0, 38.0), (-19.0, 22.0), (20.0, 24.0),
    ]
    for tx, tz in pine_coords:
        ty = _valley_height(tx, tz)
        timber.add_box(tx, ty + 1.1, tz, 0.45, 2.2, 0.45)
        foliage.add_cone(tx, ty + 1.8, tz, 2.1, 3.4, sides=6)
        foliage.add_cone(tx, ty + 3.6, tz, 1.5, 2.8, sides=6)

    boulder_coords = [
        (-15.0, 35.0, 1.6), (-10.0, 37.0, 2.0), (15.0, 34.0, 1.7),
        (20.5, 36.5, 2.2), (0.0, 39.0, 2.4), (-22.0, 14.0, 1.8),
    ]
    for rx, rz, rs in boulder_coords:
        ry = _valley_height(rx, rz)
        rocks.add_box(rx, ry + rs * 0.35, rz, rs, rs * 0.7, rs * 0.9)

    # Raider camp tent & campfire stones at (18, 0, 35) m.
    timber.add_pitched_roof(19.5, 0.0, 36.0, 3.2, 2.0, 3.4)
    rocks.add_box(17.5, 0.2, 34.2, 1.1, 0.4, 1.1)

    return materials, [terrain, cobble, timber, stone, metal, foliage, rocks]


def _ashvale_markers() -> list[dict[str, Any]]:
    """Blender-convention marker empties matching mods/examples/ashvale_demo/data/worlds.json."""
    return [
        {"name": "WP_ASH_START", "translation": [0.0, 0.5, -18.0]},
        {"name": "WP_ASH_SQUARE", "translation": [0.0, 0.5, 0.0]},
        {"name": "WP_ASH_FORGE", "translation": [-14.0, 0.5, 6.0]},
        {"name": "WP_ASH_INN", "translation": [14.0, 0.5, 5.0]},
        {"name": "WP_ASH_TOWER", "translation": [2.0, 0.5, 19.0]},
        {"name": "WP_ASH_FOREST", "translation": [-16.0, 0.5, 32.0]},
        {"name": "WP_ASH_CAMP", "translation": [18.0, 0.5, 35.0]},
        {"name": "FP_ASH_GUARD", "translation": [2.5, 0.5, 4.0]},
        {"name": "FP_ASH_SCOUT", "translation": [-12.0, 0.5, 29.0]},
        {"name": "ZONE_VILLAGE_SQUARE", "translation": [0.0, 1.5, 2.0], "scale": [11.0, 4.0, 11.0]},
        {"name": "ZONE_BRAN_FORGE", "translation": [-14.0, 1.5, 6.0], "scale": [5.5, 3.5, 5.5]},
        {"name": "ZONE_FOREST_EDGE", "translation": [0.0, 1.0, 34.0], "scale": [24.0, 6.0, 24.0]},
        {"name": "SPAWN_BRAN", "translation": [-14.0, 0.5, 6.0]},
        {"name": "SPAWN_MIRA", "translation": [14.0, 0.5, 5.0]},
        {"name": "SPAWN_VARD", "translation": [2.0, 0.5, 19.0]},
        {"name": "SPAWN_KALE", "translation": [-16.0, 0.5, 32.0]},
        {"name": "SPAWN_WOLF", "translation": [-9.0, 0.5, 36.0]},
        {"name": "SPAWN_RAIDER", "translation": [18.0, 0.5, 35.0]},
        {"name": "MOB_ANVIL", "translation": [-15.0, 0.0, 5.5]},
        {"name": "MOB_HEARTH", "translation": [15.5, 0.0, 5.2]},
        {"name": "MOB_CHEST", "translation": [4.2, 0.0, 18.5]},
        {"name": "MOB_SIGNPOST", "translation": [1.2, 0.0, -11.0]},
        {"name": "LIGHT_FORGE_FIRE", "translation": [-16.0, 1.8, 6.0], "scale": [8.0, 8.0, 8.0]},
        {"name": "LIGHT_INN_LANTERN", "translation": [10.0, 2.6, 5.0], "scale": [9.0, 9.0, 9.0]},
        {"name": "LIGHT_TOWER_BRAZIER", "translation": [2.0, 7.6, 19.0], "scale": [12.0, 12.0, 12.0]},
    ]


def write_ashvale_scene_glb(out_glb: Path) -> Path:
    """Synthesize the deterministic 100x100 m Ashvale valley glTF 2.0 .glb file."""
    materials, meshes = _build_ashvale_meshes()
    markers = _ashvale_markers()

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
    """Copy mods/examples/ashvale_demo/ to `dest_dir` and populate content/worlds/ASHVALE/."""
    if dest_dir.exists():
        shutil.rmtree(dest_dir)
    shutil.copytree(ASHVALE_SRC, dest_dir)
    build_ashvale_world(dest_dir / "content" / "worlds" / "ASHVALE", python_only=python_only)
    return dest_dir


def stage_catalog_sources(dest_dir: Path, *, python_only: bool = True) -> Path:
    """Copy mods/examples/ to `dest_dir` with compiled Ashvale valley for catalog packing."""
    if dest_dir.exists():
        shutil.rmtree(dest_dir)
    shutil.copytree(EXAMPLES_SRC, dest_dir)
    ashvale_world = dest_dir / "ashvale_demo" / "content" / "worlds" / "ASHVALE"
    build_ashvale_world(ashvale_world, python_only=python_only)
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
