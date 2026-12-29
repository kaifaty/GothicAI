"""Write a local texture substitution without changing source triangle data."""
from copy import deepcopy
from pathlib import Path
from tempfile import TemporaryDirectory
import json

import numpy as np

import chunk_canon as canon
import chunk_glb
import world_manifest


def substitute(src, dst, choices, index):
    doc, rows = canon._primitives(src)
    if len(doc['meshes']) != 1 or len(doc['nodes']) != 1 or doc['nodes'][0].get('scale') != [.01]*3:
        raise ValueError(f'Expected native coordinates in {src}')
    parts, groups, changed = [], [], {}
    start = 0
    for primitive, (material, tris, order, flags, light) in zip(doc['meshes'][0]['primitives'], rows, strict=True):
        if order is None or flags is None or light is None:
            raise ValueError(f'Expected source attributes in {src}')
        mi = primitive['material']
        key = material['extras']['gothic'].get('texture', '').upper()
        select = np.array([i in choices for i in range(start, start+len(tris))], dtype=bool)
        if select.any():
            targets = {choices[start+i] for i in np.flatnonzero(select)}
            if len(targets) != 1:
                raise ValueError('Conflicting texture assignments')
            expected, alias = targets.pop()
            if key != expected:
                raise ValueError(f'Expected {expected}, found {key}')
            variant = deepcopy(material)
            gothic = variant['extras']['gothic']
            gothic.pop('index')
            gothic['texture'] = alias
            doc['materials'].append(variant)
            for i in np.flatnonzero(select):
                changed[int(order[i])] = alias
        start += len(tris)
        for mask, slot in ((~select, mi), (select, len(doc['materials'])-1)):
            if mask.any():
                parts.append(tris[mask].reshape(-1))
                groups.append((slot, order[mask], flags[mask], light[mask]))
    corners = np.concatenate(parts)
    _, first, ids = np.unique(corners.view(f'V{canon.CORNER.itemsize}'), return_index=True, return_inverse=True)
    runs = np.split(ids.reshape(-1), np.cumsum([len(p) for p in parts])[:-1])
    prims = [(mi, run, *attrs) for (mi, *attrs), run in zip(groups, runs, strict=True)]
    canon._write(dst, doc, doc, corners[first], prims)
    report = chunk_glb.check(src, dst, material_indexes=[index])
    if not report.ok or report.summary['source']['exact'] != start:
        raise ValueError(chunk_glb.format_report(report))
    assigned = {}
    for material, _, order, _, _ in canon._primitives(dst)[1]:
        key = material['extras']['gothic'].get('texture', '').upper()
        if key in changed.values():
            assigned.update((int(i), key) for i in order)
    if len(changed) != len(choices) or assigned != changed:
        raise ValueError('Unexpected texture assignment')
    print(src.name, chunk_glb.format_report(report), changed)


def apply(world, content, choices, variants, *, assets=()):
    """choices maps inventory IDs to (source key, new texture key) pairs."""
    output = content / 'worlds' / world.name
    if (not choices or output.resolve().is_relative_to(world.resolve())
            or not output.resolve().is_relative_to(content.resolve()) or (output/'chunks.wci').exists()):
        raise ValueError('Expected a nonempty edit in a separate uncooked content copy')
    index = content / 'materials/materials.json'
    if not index.resolve().is_relative_to(content.resolve()):
        raise ValueError('Material index outside staging copy')
    for _, path in assets:
        if path.exists() or not path.resolve().is_relative_to(index.parent.resolve()):
            raise ValueError(f'Expected a fresh map under materials: {path}')
    records = json.loads(index.read_text())
    if records.keys() & variants.keys() or {alias for _, alias in choices.values()} != variants.keys():
        raise ValueError('Expected distinct local texture keys')
    with TemporaryDirectory(dir=content) as tmp:
        manifest = Path(tmp) / 'materials.json'
        manifest.write_text(json.dumps(records | variants, indent=2, sort_keys=True)+'\n')
        edits = []
        start = 0
        for cell in world_manifest.cells(world):
            src = world / cell.draw
            doc, _ = chunk_glb.read_glb(src)
            end = start + sum(doc['accessors'][p['indices']]['count']//3
                              for mesh in doc['meshes'] for p in mesh['primitives'])
            local = {i-start: v for i, v in choices.items() if start <= i < end}
            if local:
                dst = output / cell.draw
                if not dst.resolve().is_relative_to(output.resolve()) or dst.resolve() == src.resolve():
                    raise ValueError('Expected a separate staging cell')
                if dst.exists() and dst.read_bytes() != src.read_bytes():
                    raise ValueError(f'Existing edit in {dst}')
                candidate = Path(tmp) / dst.name
                substitute(src, candidate, local, manifest)
                edits.append((candidate, dst))
            start = end
        if min(choices) < 0 or max(choices) >= start:
            raise ValueError('Face outside inventory')
        for candidate, dst in [*assets, *edits]:
            dst.parent.mkdir(parents=True, exist_ok=True)
            candidate.replace(dst)
        manifest.replace(index)
