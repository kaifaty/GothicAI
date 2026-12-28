#!/usr/bin/env python3
"""Do different compilers cook the same .wcb files? One synthetic world, cooked by each build of content-convert.

The game rejects a set of cooked chunks whose cluster hierarchy differs from a rebuild, so a set cooked by one
compiler has to come out the same, byte for byte, from the others (docs/landscape-plan.md). The world is written
from integers alone, so its files are the same on every machine:

  world/      three cells as the converter writes them: noisy ground under the plain 0.01 node scale;
  edit/       an override set that replaces two of them: chunks/1_0.glb hangs under two rotated and unevenly scaled
              nodes, chunks/2_0.glb under a mirrored, sheared matrix. These go through the reader's full transform.

  wcb_compilers.py set DIR                    write the world and the override set
  wcb_compilers.py cook CONVERT DIR OUT       cook it into OUT with that content-convert, then verify the result
  wcb_compilers.py verify CONVERT DIR OUT     check a set cooked elsewhere against a rebuild by this content-convert
  wcb_compilers.py compare OUT OUT [OUT...]   SHA-256 of every hierarchy section of every cell; fails on a difference
                                              in any section or in the index, world cloth and far tile bundles

.github/workflows/wcb-compilers.yml runs MSVC and GCC on PRs and adds AppleClang on manual dispatch. Standard library only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import subprocess
import sys
from pathlib import Path

SIDE = 64                 # quads along a side of a cell
STEP = 100                # centimetres between grid vertices
CELL = 6400
CELLS = ('0_0', '1_0', '2_0')
EDITED = ('1_0', '2_0')
SECTIONS = {1: ('positions', 16), 2: ('features', 28), 3: ('triangles', 40), 4: ('materials', 88), 5: ('strings', 1),
            6: ('clusters', 48), 7: ('groups', 20), 8: ('indices', 1), 9: ('vertex indices', 4),
            10: ('vertex references', 8), 11: ('texture input', 48), 12: ('contacts', 8), 13: ('BVH nodes', 192),
            14: ('page headers', 48), 15: ('page data', 1)}
BUNDLES = ('chunks.wci', 'cloth.wcl', 'fartiles.wft')
HIERARCHY = (6, 7, 8, 9, 10)   # what verify-cooked-world rebuilds from the GLB and compares


def noise(*key: int) -> int:
    """32 mixed bits of integers: the same on every machine, unlike random or the C library's functions."""
    h = 0x9E3779B9
    for k in key:
        h = (h ^ (k & 0xFFFFFFFF)) * 0x85EBCA6B & 0xFFFFFFFF
        h = (h ^ (h >> 13)) * 0xC2B2AE35 & 0xFFFFFFFF
        h ^= h >> 16
    return h


def material(index: int, name: str) -> dict:
    # No texture: without a base's textures.json the cook keeps textured triangles as they are, with no levels.
    return {'index': index, 'name': name, 'group': 0, 'color': [128, 128, 128, 255], 'smooth_angle': 60,
            'texture': '', 'texture_scale': [100, 100], 'texture_anim_fps': 0, 'texture_anim_map_mode': 0,
            'texture_anim_map_dir': [0, 0], 'disable_collision': False, 'disable_lightmap': False,
            'dont_collapse': False, 'detail_object': '', 'detail_object_scale': 1, 'force_occluder': False,
            'environment_mapping': False, 'environment_mapping_strength': 0, 'wave_mode': 0, 'wave_speed': 0,
            'wave_max_amplitude': 0, 'wave_grid_size': 0, 'ignore_sun': False, 'alpha_func': 0,
            'default_mapping': [0, 0]}


MATERIALS = [material(0, 'COMPILERS_GROUND'), material(1, 'COMPILERS_ROCK')]


def ground(x: int, z: int) -> list[float]:
    """A grid vertex of the ground, in centimetres. Hills of 8 m with 20 cm of noise, in 1/64 cm."""
    bx, fx = divmod(x, 16)
    bz, fz = divmod(z, 16)
    corners = [noise(bx + i, bz + j, 1) % 51200 for j in (0, 1) for i in (0, 1)]
    hill = (corners[0] * (16 - fx) * (16 - fz) + corners[1] * fx * (16 - fz) +
            corners[2] * (16 - fx) * fz + corners[3] * fx * fz) // 256
    side = [noise(x, z, axis) % 2048 - 1024 for axis in (2, 3)]
    inner = 0 < x % SIDE and 0 < z % SIDE    # border vertices stay on the cell's border
    return [x * STEP + (side[0] / 64 if inner else 0), (hill + noise(x, z, 4) % 1280) / 64,
            z * STEP + (side[1] / 64 if inner else 0)]


# Normals of chunks/2_0.glb, in 1/2^20, whose length libstdc++'s three-argument std::hypot rounds to another float
# than sqrt(x*x + y*y + z*z) does, after that cell's matrix. About one in 4e8 does.
HARD_NORMALS = [(-95118, 433771, -25751), (282354, 365947, 89765), (325539, 191663, -247704), (-521161, 81853, 62621)]


def normal(x: int, z: int) -> list[float]:
    n = [noise(x, z, 5) % 2048 - 1024, 1024 + noise(x, z, 6) % 1024, noise(x, z, 7) % 2048 - 1024]
    length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])    # sqrt is exact to the last bit everywhere
    return [c / length for c in n]


def grid_id(x: int, z: int) -> int:
    return x * (SIDE + 1) + z


class Glb:
    def __init__(self) -> None:
        self.data = bytearray()
        self.views: list[dict] = []
        self.accessors: list[dict] = []

    def add(self, rows: list, code: str, component: int, kind: str, target: int = 0, **more) -> int:
        self.data += b'\0' * (-len(self.data) % 4)
        start = len(self.data)
        for row in rows:
            self.data += struct.pack('<' + code, *(row if isinstance(row, (list, tuple)) else [row]))
        view = {'buffer': 0, 'byteOffset': start, 'byteLength': len(self.data) - start}
        self.views.append({**view, 'target': target} if target else view)
        self.accessors.append({'bufferView': len(self.views) - 1, 'componentType': component, 'count': len(rows),
                               'type': kind, **more})
        return len(self.accessors) - 1

    def write(self, path: Path, nodes: list[dict], root: int, primitives: list[dict], materials: list[dict]) -> None:
        self.data += b'\0' * (-len(self.data) % 4)
        doc = {'asset': {'version': '2.0', 'generator': 'gothic-ai wcb_compilers'}, 'scene': 0,
               'scenes': [{'nodes': [root]}], 'nodes': nodes, 'meshes': [{'primitives': primitives}],
               'materials': [{'name': m['name'], 'extras': {'gothic': m}} for m in materials],
               'accessors': self.accessors, 'bufferViews': self.views, 'buffers': [{'byteLength': len(self.data)}]}
        text = json.dumps(doc, separators=(',', ':')).encode()
        text += b' ' * (-len(text) % 4)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(struct.pack('<4sIIII', b'glTF', 2, 28 + len(text) + len(self.data), len(text), 0x4E4F534A) +
                         text + struct.pack('<II', len(self.data), 0x004E4942) + bytes(self.data))


def write_cell(path: Path, nodes: list[dict], edited: bool) -> int:
    """One cell's GLB. A base cell stores glTF centimetres (-x, y, z of Gothic) with source ids; an edited one
    stores them around its centre, without ids, for the nodes to place. Returns its triangles."""
    cell = int(path.stem.split('_')[0])
    glb = Glb()
    primitives = []
    for index in range(len(MATERIALS)):
        triangles, order = [], []
        for x in range(cell * SIDE, (cell + 1) * SIDE):
            for z in range(SIDE):
                if (noise(x // 11, z // 11, 8) % 3 == 0) != (index == 1):
                    continue
                corners = [(x, z), (x, z + 1), (x + 1, z + 1), (x + 1, z)]
                first = 2 * (x * SIDE + z)
                triangles += [(corners[0], corners[1], corners[2]), (corners[0], corners[2], corners[3])]
                order += [first, first + 1]
        used = sorted({c for t in triangles for c in t})
        slot = {c: i for i, c in enumerate(used)}
        middle = cell * CELL + CELL // 2 if edited else 0
        positions = []
        for x, z in used:
            p = ground(x, z)
            positions.append([-(p[0] - middle), p[1], p[2] - (CELL // 2 if edited else 0)])
        normals = [[-n[0], n[1], n[2]] for n in (normal(x, z) for x, z in used)]
        if edited and path.stem == '2_0':
            normals[:len(HARD_NORMALS)] = [[c / 2 ** 20 for c in n] for n in HARD_NORMALS]
        exact = [struct.unpack('<3f', struct.pack('<3f', *p)) for p in positions]
        attributes = {
            'POSITION': glb.add(positions, '3f', 5126, 'VEC3', 34962, min=[min(c) for c in zip(*exact)],
                                max=[max(c) for c in zip(*exact)]),
            'NORMAL': glb.add(normals, '3f', 5126, 'VEC3', 34962),
            'TEXCOORD_0': glb.add([[x / 4, z / 4] for x, z in used], '2f', 5126, 'VEC2', 34962)}
        extras = {}
        if not edited:
            ids = [grid_id(x, z) for x, z in used]
            attributes['_VERTEX'] = glb.add(ids, 'f', 5126, 'SCALAR', 34962)
            attributes['_FEATURE'] = glb.add(ids, 'f', 5126, 'SCALAR', 34962)
            extras = {'extras': {'gothic': {'order': glb.add(order, 'f', 5126, 'SCALAR')}}}
        primitives.append({'attributes': attributes, 'mode': 4, 'material': index, **extras,
                           'indices': glb.add([slot[c] for t in triangles for c in t], 'I', 5125, 'SCALAR', 34963)})
    glb.write(path, nodes, len(nodes) - 1, primitives, MATERIALS)
    return 2 * SIDE * SIDE


def write_set(root: Path) -> None:
    world, edit = root / 'world', root / 'edit'
    plain = [{'name': 'cell', 'mesh': 0, 'scale': [0.01, 0.01, 0.01]}]
    triangles = sum(write_cell(world / f'chunks/{c}.glb', plain, False) for c in CELLS)
    count = grid_id(len(CELLS) * SIDE, SIDE) + 1
    (world / 'unreferenced.bin').write_bytes(struct.pack('<4sIII', b'GWUR', 2, 0, 0))
    manifest = {'format': 'gothic-world', 'version': 2,
                'source': {'world': 'COMPILERS.ZEN', 'size': 1, 'crc32': 1}, 'chunk_size_cm': CELL,
                'triangles': triangles, 'vertices': count, 'features': count, 'unreferenced': 'unreferenced.bin',
                'chunks': [f'chunks/{c}.glb' for c in CELLS], 'materials': MATERIALS}
    (world / 'world.json').write_bytes(json.dumps(manifest, indent=1).encode() + b'\n')
    write_cell(edit / 'chunks/1_0.glb', [
        {'name': 'ground', 'mesh': 0, 'rotation': [0.0871, 0.3713, -0.0329, 0.9239], 'scale': [0.0101, 0.0097, 0.0103],
         'translation': [0.37, -1.13, 0.71]},
        {'name': 'yard', 'children': [0], 'rotation': [-0.0523, -0.2419, 0.0436, 0.9679], 'scale': [1.03, 0.98, 1.01],
         'translation': [-96.3, 2.7, 32.9]}], True)
    # Column-major. A mirror in x, so the reader also turns the triangles over.
    write_cell(edit / 'chunks/2_0.glb', [
        {'name': 'mirror', 'mesh': 0, 'matrix': [-0.0099, 0.0003, 0.0011, 0, 0.0007, 0.0102, -0.0004, 0,
                                                 0.0013, -0.0002, 0.0098, 0, -159.7, 1.9, 31.3, 1]}], True)


def read_sections(path: Path) -> dict[int, bytes]:
    data = path.read_bytes()
    count, start = struct.unpack_from('<IQ', data, 124)
    if data[:4] != b'GWCB' or struct.unpack_from('<I', data, 4)[0] != 7:
        raise SystemExit(f'{path}: not a .wcb v7')
    out = {}
    for i in range(count):
        kind, stride, _, _, offset, length = struct.unpack_from('<IIIIQQ', data, start + 32 * i)
        if SECTIONS.get(kind, ('', 0))[1] != stride:
            raise SystemExit(f'{path}: section {kind} has a stride of {stride}, not the one this script knows')
        out[kind] = data[offset:offset + length]
    return out


def first_difference(a: bytes, b: bytes, stride: int) -> str:
    at = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
    record = at // stride
    where = f'{len(a)} and {len(b)} bytes, first at record {record}, byte {at % stride}'
    return f'{where}: {a[record * stride:][:stride][:48].hex()} and {b[record * stride:][:stride][:48].hex()}'


def compare(sets: list[Path]) -> int:
    different = 0

    def check(what: str, blobs: list[bytes], stride: int) -> None:
        nonlocal different
        for path, blob in zip(sets[1:], blobs[1:]):
            if blob != blobs[0]:
                different += 1
                print(f'{what}: {sets[0]} and {path} differ: {first_difference(blobs[0], blob, stride)}')

    for cell in CELLS:
        cooked = [read_sections(s / f'chunks/{cell}.wcb') for s in sets]
        for kind, (name, stride) in SECTIONS.items():
            blobs = [c.get(kind) for c in cooked]
            if any(b is None for b in blobs):
                raise SystemExit(f'cell {cell}: a set has no section {name}')
            if kind in HIERARCHY:
                print(f'{cell} {name:<18} {hashlib.sha256(blobs[0]).hexdigest()} {len(blobs[0])} bytes')
            check(f'{cell} {name}', blobs, stride)
    for name in BUNDLES:
        check(name, [(s / name).read_bytes() for s in sets], 16)
    print(f'{different} differences' if different else f'{len(sets)} sets are the same, byte for byte')
    return 1 if different else 0


def convert(binary: Path, command: str, root: Path, out: Path) -> int:
    return subprocess.run([str(binary.resolve()), command, str(root / 'world'), '--content', str(root / 'edit'),
                           '--out', str(out)]).returncode


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('set').add_argument('dir', type=Path)
    for name in ('cook', 'verify'):
        sub = commands.add_parser(name)
        for argument in ('convert', 'dir', 'out'):
            sub.add_argument(argument, type=Path)
    commands.add_parser('compare').add_argument('out', type=Path, nargs='+')
    args = parser.parse_args(argv)
    if args.command == 'set':
        write_set(args.dir)
        return 0
    if args.command == 'compare':
        if len(args.out) < 2:
            parser.error('compare needs two sets')
        return compare(args.out)
    if args.command == 'cook':
        args.out.mkdir(parents=True, exist_ok=True)
        code = convert(args.convert, 'cook-world', args.dir, args.out)
        if code:
            return code
    return convert(args.convert, 'verify-cooked-world', args.dir, args.out)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
