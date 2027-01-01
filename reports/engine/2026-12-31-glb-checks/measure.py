"""Time the chunk checks of scripts/content/world and compare same_geometry of two versions (#2879).

    python measure.py time <world scripts> <base chunks> <edited chunks> [repeats]
    python measure.py parity <old world scripts> <new world scripts> <base chunks> <edited chunks>
"""
import csv
import importlib.util
import sys
import time
from pathlib import Path

import numpy as np


def module(folder, name, alias=None):
    spec = importlib.util.spec_from_file_location(alias or name, Path(folder)/f'{name}.py')
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


def pairs(base, edited):
    return [(Path(base)/p.name, p) for p in sorted(Path(edited).glob('*.glb')) if (Path(base)/p.name).exists()]


def timing(scripts, base, edited, repeats=5):
    cg, cc = module(scripts, 'chunk_glb'), module(scripts, 'chunk_canon')
    out = csv.writer(sys.stdout, lineterminator='\n')
    out.writerow(['chunk', 'base_triangles', 'edited_triangles', 'stage', 'min_ms', 'max_ms', 'cpu_min_ms'])
    for b, e in pairs(base, edited):
        old, new, shared = cg.read_chunk(b), cg.read_chunk(e), cg.shared_vertex_ids(b)
        stages = {
            'read both': lambda: (cg.read_chunk(b), cg.read_chunk(e)),
            'neighbour ids': lambda: cg.shared_vertex_ids(b),
            'border': lambda: cg.border_violations(old, new, shared),
            'vertex light': lambda: cg.light_violations(old, new),
            'source triangles': lambda: cc.source_violations(b, e),
            'open edges': lambda: (cg.open_edges(old), cg.open_edges(new)),
            'check, whole': lambda: cg.check(b, e),
            'same_geometry, base and edited': lambda: cg.same_geometry(b, e, full=True),
            'same_geometry, equal': lambda: cg.same_geometry(e, e, full=True)}
        for name, run in stages.items():
            wall, cpu = [], []
            for _ in range(int(repeats)):
                w, c = time.perf_counter(), time.process_time()
                run()
                cpu.append(time.process_time()-c)
                wall.append(time.perf_counter()-w)
            out.writerow([b.stem, old.triangles, new.triangles, name, *(f'{1000*v:.1f}' for v in (min(wall), max(wall), min(cpu)))])


def parity(old_scripts, new_scripts, base, edited):
    """Both versions over real pairs and over chunks damaged at random: the same text is expected every time."""
    old, new = module(old_scripts, 'chunk_glb', 'old_glb'), module(new_scripts, 'chunk_glb', 'new_glb')
    rng = np.random.default_rng(2879)

    def damage(chunk):
        done = []
        for p in chunk.primitives:
            n = len(p.positions)
            if not n:
                continue
            what = rng.integers(0, 9)
            rows = rng.integers(0, n, max(1, n//50))
            arrays = ('positions', 'uvs', 'vertex_ids', 'normals', 'colors', 'feature_ids')
            if what == 0:      # another order of triangles
                order = rng.permutation(n)
                for a in arrays:
                    setattr(p, a, getattr(p, a)[order])
            elif what == 1:    # another first corner
                for a in arrays:
                    v = getattr(p, a).copy()
                    v[rows] = np.roll(v[rows], int(rng.integers(1, 3)), axis=1)
                    setattr(p, a, v)
            elif what == 2:    # the other winding
                for a in arrays:
                    v = getattr(p, a).copy()
                    v[rows] = v[rows][:, ::-1]
                    setattr(p, a, v)
            elif what == 3:    # triangles twice
                for a in arrays:
                    v = getattr(p, a)
                    setattr(p, a, np.concatenate([v, v[rows]]))
            elif what == 4:    # a corner twice in a triangle
                p.positions = p.positions.copy()
                p.positions[rows, 1] = p.positions[rows, 0]
            elif what == 5:    # one bit of a texture coordinate
                p.uvs = p.uvs.copy()
                p.uvs[rows, 2] = np.nextafter(p.uvs[rows, 2], np.float32(9))
            elif what == 6:    # the sign of zero
                p.positions = np.where(p.positions == 0, np.float32(-0.0), p.positions)
                p.uvs = np.where(p.uvs == 0, np.float32(-0.0), p.uvs)
            elif what == 7:    # what only the full comparison sees
                p.normals, p.colors, p.vertex_ids = p.normals.copy(), p.colors.copy(), p.vertex_ids.copy()
                p.normals[rows, 0] *= -1
                p.colors[rows, 1, 3] = .5
                p.vertex_ids[rows, 2] = -1
            else:              # another material
                p.material = {**p.material, 'name': 'OTHER'}
            done.append(int(what))
        return done

    counts, seen, differing = [0]*9, 0, 0
    files = pairs(base, edited)
    small = sorted(Path(base).glob('*.glb'))[::8]
    for a, b in files+[(p, p) for p in small]:
        for round_ in range(4):
            for full in (False, True):
                state = rng.bit_generator.state
                results = []
                for mod in (old, new):
                    rng.bit_generator.state = state
                    read = mod.read_chunk

                    def loaded(path, second=[False], read=read):
                        chunk = read(path)
                        if second[0] and round_:
                            for w in damage(chunk):
                                counts[w] += mod is new
                        second[0] = not second[0]
                        return chunk
                    mod.read_chunk = loaded
                    results.append(mod.same_geometry(a, b, full))
                    mod.read_chunk = read
                if results[0] != results[1]:
                    raise SystemExit(f'{a.name} full={full}: {results}')
                seen += 1
                differing += bool(results[0])
    print(f'{seen} comparisons with the same answer, {differing} of them with differences; damaged primitives by kind {counts}')


if __name__ == '__main__':
    {'time': timing, 'parity': parity}[sys.argv[1]](*sys.argv[2:])
