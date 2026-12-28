"""Cross-check world texture keys against converted scene placements.

Count a placement once per texture in the CSV and once in each applicable
summary total. Static boulders are name-based candidates under the stock
movement rules. Scripts, mod layers and runtime overrides are out of scope.
"""
from __future__ import annotations

import csv
import json
import re
import sys
from collections import Counter
from fnmatch import fnmatchcase
from pathlib import Path

import chunk_glb as cg
import world_classes as wc

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scene_records import placements  # noqa: E402


def texture_keys(path: Path) -> set[str]:
    # Match readBaseMesh: only submeshes referenced by primitives are drawn.
    doc, _ = cg.read_glb(path)
    if len(doc['meshes']) != 1 or len(doc['nodes']) != 1 or doc['nodes'][0]['mesh'] != 0:
        raise ValueError(f'{path}: expected one node with one converted mesh')
    mesh = doc['meshes'][0]
    meta = mesh['extras']['gothic']
    if meta['format'] != 'gothic-mesh' or meta['version'] != 1:
        raise ValueError(f'{path}: expected gothic-mesh version 1')
    subs = meta['submeshes']
    used = set()
    for primitive in mesh['primitives']:
        index = primitive['extras']['gothic']['submesh']
        if type(index) is not int or not 0 <= index < len(subs) or index in used:
            raise ValueError(f'{path}: invalid or duplicate submesh index {index!r}')
        used.add(index)
    return {subs[i]['texture'].upper() for i in used if subs[i]['texture']}


def movement_risk(row, stem, patterns, parent_risk):
    # "fixed" describes collision, not a guarantee of a fixed transform.
    if parent_risk:
        return 'parent'
    # A level component anchors whole districts, including thousands of static props.
    if row['role'] == 'Anchor' and row['model'].get('type') == 'MESH':
        return 'none'
    if row['role'] != 'Model':
        return 'role'
    if row['wind'] != 'NONE' and row['strength'] > 0:
        return 'wind'
    if row['facing'] != 'NONE':
        return 'facing'
    if not stem:
        return 'none'
    if row['model']['type'] not in ('MESH', 'MULTI_RESOLUTION_MESH'):
        return 'model_type'
    if row['visible'] and any(fnmatchcase(stem, pattern) for pattern in patterns):
        return 'movable'
    return 'none'


def write_objects(base: Path, world: str, outdir: Path, world_keys: set[str]):
    rules = Path(__file__).resolve().parents[3] / 'Jivat/data/movable-vobs.csv'
    with rules.open(encoding='utf-8') as file:
        patterns = [r[0] for r in csv.reader(file) if r and not r[0].startswith('#') and float(r[2]) > 0]

    groups = Counter()
    gaps = Counter()
    risks = []
    for row in placements(base / 'worlds' / world / 'scene.json'):
        visual = row['visual_name'].upper()
        stem = Path(visual.replace('\\', '/')).stem
        parent = row['parent']
        risk = movement_risk(row, stem, patterns, parent != 0xffffffff and risks[parent])
        risks.append(risk != 'none')
        role = row['role']
        kind = wc.object_class(visual)
        if kind is None:
            gaps['non_mesh' if visual else 'no_visual', visual, role] += 1
            continue
        # The general census includes carved stones, windows and altars.
        natural = re.match(r'^(?:ADDON_STONES_|MIN_[CLM]OB_|NW_NATURE_STONE_(?:BIG|MANY))', stem)
        boulder = bool(natural and kind == 'rocks' and row['visible'] and risk == 'none')
        groups[stem, visual, role, risk, boulder] += 1

    totals = dict(placements=len(risks), textured=0, overlap=0, overlap_at_risk=0, static_boulders=0)
    cache = {}
    outdir.mkdir(parents=True, exist_ok=True)
    with (outdir / f'{world}_objects.csv').open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(['material', 'visual', 'count', 'role', 'movement_risk', 'static_boulder', 'world_overlap'])
        for (stem, visual, role, risk, boulder), count in sorted(groups.items()):
            if stem not in cache:
                path = base / 'meshes' / f'{stem}.glb'
                cache[stem] = texture_keys(path) if path.is_file() else None
            keys = cache[stem]
            if not keys:
                gaps['missing_glb' if keys is None else 'no_texture', visual, role] += count
                continue
            totals['textured'] += count
            if boulder:
                totals['static_boulders'] += count
            shared = keys & world_keys
            if shared:
                totals['overlap'] += count
                if risk != 'none':
                    totals['overlap_at_risk'] += count
            for key in sorted(keys if boulder else shared):
                writer.writerow([key, visual, count, role, risk, int(boulder), int(key in shared)])

    skipped = Counter()
    with (outdir / f'{world}_object_gaps.csv').open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(['reason', 'visual', 'role', 'count'])
        for (reason, visual, role), count in sorted(gaps.items()):
            writer.writerow([reason, visual, role, count])
            skipped[reason] += count
    totals['skipped'] = dict(skipped)
    (outdir / f'{world}_objects.json').write_text(json.dumps(totals, indent=2) + '\n', encoding='utf-8')
    return totals
