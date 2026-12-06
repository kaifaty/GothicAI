"""Re-seat shifted base vobs onto edited terrain by writing an atomic vob layer (step Д2 of docs/landscape-plan.md).

    python3 scripts/content/world/world_reseat.py NEWWORLD --content DIR [--base DIR]
        [--chunks 8_-4,8_-3 | --rect X0,Z0,X1,Z1] [--objects PATH]
        [--layer reseat.json | --out PATH]
        [--tolerance 0.05] [--max-shift 1.5]
        [--dry-run] [--report DIR] [--verify] [--converter PATH]

Compares ground heights under world objects between base (A) and base + content (B) — either directly from the world
chunks (using the exact collision ray of world_walk_check.py) or from a precomputed <WORLD>_walk_objects.json — and
emits a valid vob layer (`worlds/<WORLD>/vobs.d/<layer>`) with `"move"` entries that preserve each object's original
burial/clearance relative to the ground (`y_new = y_orig + (ground_b - ground_a)`), its horizontal position and its
3x3 rotation matrix.

Every rule of OpenGothic/common/world/voblayer.cpp is enforced before writing:
- only base `zCVob` nodes without save-bound classes, movable physics (`OpenGothic/data/movable-vobs.csv`) or
  save-bound descendants are moved; all others (lamps, items, mobs, triggers, movable furniture, parents with
  save-bound children, layer-added meshes) are left untouched and listed under `skipped` with an explicit reason;
- earlier layers in `vobs.d/` (`filename < target`) are replayed in order (removals, moves, visual swaps), while the
  target layer itself and later files are ignored so re-running the tool is idempotent;
- small Spacer float drift in base rotation matrices (< 0.05) is projected to the nearest proper orthonormal rotation
  (`R^T R = I`, `det = 1`) so `voblayer.cpp` accepts it; genuinely scaled or reflected matrices are skipped;
- ground shifts exceeding `--max-shift` (default 1.5 m) or missing ground in A or B are skipped for manual review.

With `--verify`, runs `content-convert check-vob-layer` on the emitted layer and exits non-zero on any engine error.
"""
from __future__ import annotations

import argparse
import errno
import json
import math
import os
import re
import shutil
import stat
import subprocess
import sys
import time
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
import world_census as census
import world_classes as wc
import world_walk_check as walk

MOVABLE_VOBS_CSV = REPO_ROOT / 'OpenGothic' / 'data' / 'movable-vobs.csv'
DEFAULT_LAYER = 'reseat.json'
DEFAULT_TOLERANCE_M = walk.OBJECT_TOLERANCE_M
DEFAULT_MAX_SHIFT_M = 1.5
ORTHO_TOL = 0.001           # OpenGothic/common/world/voblayer.cpp:126,132
DRIFT_SNAP_MAX = 0.05       # max singular-value drift from 1.0 we safely orthonormalize
MESH_EXTS = ('.3DS', '.MRM')


# --- MovableVobs::classify (OpenGothic/common/world/movablevobs.cpp)

@dataclass(frozen=True)
class MovableRule:
    pattern: str
    regex: re.Pattern
    class_name: str


def _glob_to_regex(pattern: str) -> re.Pattern:
    """Exact '*' and '?' glob matching OpenGothic/common/world/movablevobs.cpp:matches."""
    parts = []
    for ch in pattern:
        if ch == '*':
            parts.append('.*')
        elif ch == '?':
            parts.append('.')
        else:
            parts.append(re.escape(ch))
    return re.compile('^' + ''.join(parts) + '$')


def load_movable_rules(csv_path: Path = MOVABLE_VOBS_CSV) -> list[MovableRule]:
    """Read MovableVobs rules from OpenGothic/data/movable-vobs.csv."""
    rules: list[MovableRule] = []
    if not csv_path.is_file():
        return rules
    for raw in csv_path.read_text(encoding='utf-8').splitlines():
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        cols = line.split(',')
        if len(cols) < 4:
            continue
        pat, cls_name, mult_s = cols[0].strip(), cols[1].strip(), cols[2].strip()
        try:
            mult = float(mult_s)
        except ValueError:
            continue
        if mult > 0.0:
            rules.append(MovableRule(pat, _glob_to_regex(pat), cls_name))
    return rules


def classify_visual(visual: str, rules: list[MovableRule]) -> str | None:
    """Match a visual name against MovableVobs rules (same stem/uppercase logic as movablevobs.cpp)."""
    name = visual.replace('\\', '/').rsplit('/', 1)[-1]
    dot = name.rfind('.')
    if dot != -1:
        name = name[:dot]
    upper = name.upper()
    for rule in rules:
        if rule.regex.match(upper):
            return rule.class_name
    return None


# --- Full vob tree and earlier-layer replay

@dataclass
class VobNode:
    id: int
    vob_class: str
    visual_name: str
    visual_type: str
    show_visual: bool
    anim_mode: str
    anim_strength: float
    position: tuple[float, float, float]
    rotation: list[list[float]] | None
    source: str
    children: list[VobNode] = field(default_factory=list)


@dataclass
class LayerAddedVob:
    key: str | None
    source: str
    kind: str
    visual: str
    position: tuple[float, float, float]


def _yaw_matrix(yaw_deg: float) -> list[list[float]]:
    """Row-major 3x3 rotation for yaw_deg, matching voblayer.cpp:113-116."""
    rad = math.radians(yaw_deg)
    c, s = math.cos(rad), math.sin(rad)
    return [[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]]


def _parse_vob_node(obj: dict, source: str) -> VobNode:
    if 'class' in obj or 'type' in obj:
        vob_class = str(obj.get('class') or obj.get('type') or '')
    else:
        # Minimal synthetic test fixtures (test_world_census.make_world) omit 'class' and 'type'.
        vob_class = 'zCVob'
    visual_name = str(obj.get('visual_name') or '')
    visual_obj = obj.get('visual') if isinstance(obj.get('visual'), dict) else None
    if visual_obj and visual_obj.get('type'):
        visual_type = str(visual_obj['type'])
        if not visual_name and visual_obj.get('name'):
            visual_name = str(visual_obj['name'])
    elif obj.get('associated_visual_type'):
        visual_type = str(obj['associated_visual_type'])
    elif visual_name.upper().endswith(MESH_EXTS):
        visual_type = 'MULTI_RESOLUTION_MESH'
    else:
        visual_type = ''
    pos_raw = obj.get('position')
    pos = tuple(float(c) for c in pos_raw) if isinstance(pos_raw, list) and len(pos_raw) == 3 else (0.0, 0.0, 0.0)
    rot_raw = obj.get('rotation')
    rot = [[float(v) for v in row] for row in rot_raw] if isinstance(rot_raw, list) and len(rot_raw) == 3 else None
    node = VobNode(
        id=int(obj['id']),
        vob_class=vob_class,
        visual_name=visual_name,
        visual_type=visual_type,
        show_visual=bool(obj.get('show_visual', True)),
        anim_mode=str(obj.get('anim_mode') or 'NONE'),
        anim_strength=float(obj.get('anim_strength') or 0.0),
        position=pos,
        rotation=rot,
        source=source,
    )
    node.children = [_parse_vob_node(ch, source) for ch in (obj.get('children') or []) if ch.get('id') is not None]
    return node


def _index_nodes(roots: list[VobNode], out: dict[int, VobNode]) -> None:
    for node in roots:
        out[node.id] = node
        _index_nodes(node.children, out)


def load_vob_state(
    base: Path,
    world: str,
    content: Path | None,
    target_layer_name: str | None,
) -> tuple[dict[int, VobNode], dict[int, tuple[float, float, float]], set[int], dict[int, str], list[LayerAddedVob], list[dict]]:
    """Load base vobs.json (or content override) and replay earlier vobs.d layers (`filename < target_layer_name`).

    Returns `(by_id, base_positions, removed_ids, moved_by_earlier, added_vobs, layer_summaries)`. `base_positions`
    always stores the positions from `<base>/worlds/<WORLD>/vobs.json` so A-side ground sampling and target heights
    never double-count vertical displacement already applied in a content `vobs.json` override.
    """
    base_path = base / 'worlds' / world / 'vobs.json'
    path = base_path
    source = 'base'
    has_override = content is not None and (content / 'worlds' / world / 'vobs.json').is_file()
    if has_override:
        path, source = content / 'worlds' / world / 'vobs.json', 'content vobs.json'
    roots = [_parse_vob_node(o, source) for o in json.loads(path.read_text(encoding='utf-8'))['vobs']
             if o.get('id') is not None]
    by_id: dict[int, VobNode] = {}
    _index_nodes(roots, by_id)
    if has_override:
        base_roots = [_parse_vob_node(o, 'base') for o in json.loads(base_path.read_text(encoding='utf-8'))['vobs']
                      if o.get('id') is not None]
        base_by_id: dict[int, VobNode] = {}
        _index_nodes(base_roots, base_by_id)
        base_positions = {vid: node.position for vid, node in base_by_id.items()}
    else:
        base_positions = {vid: node.position for vid, node in by_id.items()}
    removed: set[int] = set()
    moved_by_earlier: dict[int, str] = {}
    added: list[LayerAddedVob] = []
    layers: list[dict] = []
    ldir = content / 'worlds' / world / 'vobs.d' if content is not None else None
    if ldir is None or not ldir.is_dir():
        return by_id, base_positions, removed, moved_by_earlier, added, layers
    for f in sorted(ldir.glob('*.json')):
        if target_layer_name is not None and f.name == target_layer_name:
            continue
        is_earlier = target_layer_name is None or f.name < target_layer_name
        doc = json.loads(f.read_text(encoding='utf-8'))
        row = {'file': f.name, 'applied_before_target': is_earlier, 'removed': 0, 'moved': 0,
               'swapped': 0, 'added_meshes': 0, 'rejected': []}
        remove = list(doc.get('remove', []))
        move = [m.get('id') for m in doc.get('move', [])]
        visual_ids = [s.get('id') for s in doc.get('visual', [])]
        for i in remove + move + visual_ids:
            if i not in by_id or i in removed:
                row['rejected'].append(f'unknown or removed id {i}')
        row['rejected'] += [f'id {i} removed twice' for i in sorted({i for i in remove if remove.count(i) > 1})]
        row['rejected'] += [f'id {i} removed and moved' for i in sorted(set(remove) & set(move))]
        row['rejected'] += [f'id {i} visual and removed' for i in sorted(set(remove) & set(visual_ids))]
        if row['rejected']:
            layers.append(row)
            continue
        for a in doc.get('add', []):
            if a.get('kind') == 'mesh':
                pos_raw = a.get('position', (0.0, 0.0, 0.0))
                added.append(LayerAddedVob(
                    key=a.get('key'),
                    source=f.name,
                    kind='mesh',
                    visual=str(a.get('visual', '')).upper(),
                    position=(float(pos_raw[0]), float(pos_raw[1]), float(pos_raw[2])),
                ))
                row['added_meshes'] += 1
        if is_earlier:
            for s in doc.get('visual', []):
                node = by_id[s['id']]
                node.visual_name = str(s.get('visual', node.visual_name))
                node.visual_type = 'MESH'
            row['swapped'] = len(visual_ids)
            removed.update(remove)
            row['removed'] = len(remove)
            for m in doc.get('move', []):
                node = by_id[m['id']]
                if 'position' in m:
                    p = m['position']
                    node.position = (float(p[0]), float(p[1]), float(p[2]))
                if 'rotation' in m:
                    node.rotation = [[float(v) for v in r_row] for r_row in m['rotation']]
                elif 'yaw_deg' in m:
                    node.rotation = _yaw_matrix(float(m['yaw_deg']))
                moved_by_earlier[m['id']] = f.name
            row['moved'] = len(move)
        layers.append(row)
    return by_id, base_positions, removed, moved_by_earlier, added, layers


def movable_class(node: VobNode, rules: list[MovableRule]) -> str | None:
    """Exact mirror of MovableVobs::classify (OpenGothic/common/world/movablevobs.cpp:62-73)."""
    if node.vob_class != 'zCVob' or not node.show_visual or not node.visual_name:
        return None
    if node.visual_type not in ('MESH', 'MULTI_RESOLUTION_MESH'):
        return None
    if node.anim_mode != 'NONE' and node.anim_strength > 0.0:
        return None
    return classify_visual(node.visual_name, rules)


def save_bound_reason(node: VobNode, removed: set[int], rules: list[MovableRule],
                      is_root: bool = True) -> tuple[str, str | None] | None:
    """Exact mirror of saveBound() in OpenGothic/common/world/voblayer.cpp:340-345.

    Returns None if `node` can be moved by a vob layer, otherwise `(reason_key, optional_detail)`.
    """
    if node.vob_class != 'zCVob':
        cls = node.vob_class or 'UNKNOWN'
        return (f'save_bound_class:{cls}', None) if is_root else (f'save_bound_child:{cls}', f'child id {node.id}')
    mcls = movable_class(node, rules)
    if mcls is not None:
        return (f'movable_vob:{mcls}', None) if is_root else (f'save_bound_child:movable:{mcls}', f'child id {node.id}')
    for child in node.children:
        if child.id in removed:
            # removeLayerVob promotes children of a removed node, so check the grandchildren too.
            for grand in child.children:
                found = save_bound_reason(grand, removed, rules, is_root=False)
                if found is not None:
                    return found
            continue
        found = save_bound_reason(child, removed, rules, is_root=False)
        if found is not None:
            return found
    return None


def prepare_rotation(rot: list[list[float]] | None) -> tuple[list[list[float]] | None, bool, str | None]:
    """Validate/orthonormalize a 3x3 rotation matrix for voblayer.cpp.

    Returns `(matrix_or_none, was_orthonormalized, error_reason)`.
    """
    if rot is None:
        return [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]], False, None
    R = np.asarray(rot, dtype=np.float64)
    if R.shape != (3, 3) or not np.all(np.isfinite(R)):
        return None, False, 'non_orthonormal_rotation'
    ortho_err = float(np.max(np.abs(R.T @ R - np.eye(3))))
    det = float(np.linalg.det(R))
    if ortho_err < ORTHO_TOL and abs(det - 1.0) < ORTHO_TOL:
        rounded = [[round(float(v), 6) for v in row] for row in R]
        Rr = np.asarray(rounded, dtype=np.float64)
        if float(np.max(np.abs(Rr.T @ Rr - np.eye(3)))) < ORTHO_TOL and abs(float(np.linalg.det(Rr)) - 1.0) < ORTHO_TOL:
            return rounded, False, None
    # Small Spacer drift (e.g. 0.001..0.02 in NEWWORLD): project onto nearest SO(3) rotation.
    if det <= 0.0:
        return None, False, 'non_orthonormal_rotation'
    u, s, vt = np.linalg.svd(R)
    if float(np.max(np.abs(s - 1.0))) >= DRIFT_SNAP_MAX:
        return None, False, 'non_orthonormal_rotation'
    d = 1.0 if float(np.linalg.det(u @ vt)) >= 0.0 else -1.0
    R_clean = u @ np.diag([1.0, 1.0, d]) @ vt
    rounded = [[round(float(v), 6) for v in row] for row in R_clean]
    Rr = np.asarray(rounded, dtype=np.float64)
    if float(np.max(np.abs(Rr.T @ Rr - np.eye(3)))) >= ORTHO_TOL or abs(float(np.linalg.det(Rr)) - 1.0) >= ORTHO_TOL:
        return None, False, 'non_orthonormal_rotation'
    return rounded, True, None


# --- Ground sampling (live mode) and candidate gathering

def _load_columns(base: Path, world: str, content: Path | None, region: set[tuple[int, int]] | None) -> walk.Columns:
    mesh = census.load_world(base, world, content, region)
    return walk.Columns(mesh.positions[walk.collision_mask(mesh)])


def _chunk_of_pos(pos_cm: tuple[float, float, float]) -> tuple[int, int]:
    return (math.floor(pos_cm[0] / (census.CHUNK_M * 100.0)),
            math.floor(pos_cm[2] / (census.CHUNK_M * 100.0)))


def _candidates_live(
    base: Path,
    world: str,
    content: Path,
    region: set[tuple[int, int]] | None,
    by_id: dict[int, VobNode],
    base_positions: dict[int, tuple[float, float, float]],
    removed: set[int],
    added: list[LayerAddedVob],
    tolerance_m: float,
) -> tuple[list[dict], list[str], int]:
    """Compare ground A vs B under every active vob in the affected region."""
    changed = {f.coords for f in census.chunk_files(base, world, content)
               if f.from_content and (region is None or f.coords in region)}
    if region is None:
        if not changed:
            return [], [], 0
        inspect = walk.ring(changed)
    else:
        inspect = set(region)
    load = walk.ring(inspect)

    active_base = [n for i, n in sorted(by_id.items()) if i not in removed]
    entries: list[tuple[int | None, str | None, str, str, str, tuple[float, float, float], tuple[float, float, float]]] = []
    orig_chunks: set[tuple[int, int]] = set()
    for n in active_base:
        ch = _chunk_of_pos(n.position)
        if ch in inspect:
            pos_a = base_positions.get(n.id, n.position)
            orig_ch = _chunk_of_pos(pos_a)
            if orig_ch not in load:
                orig_chunks.add(orig_ch)
            entries.append((n.id, None, n.source, n.vob_class, n.visual_name.upper(), n.position, pos_a))
    for a in added:
        ch = _chunk_of_pos(a.position)
        if ch in inspect:
            entries.append((None, a.key, a.source, a.kind, a.visual, a.position, a.position))
    if not entries:
        return [], sorted(walk.chunk_name(c) for c in changed), 0

    load_a = load | walk.ring(orig_chunks) if orig_chunks else load
    colA_tree = _load_columns(base, world, None, load_a)
    colB_tree = _load_columns(base, world, content, load)

    pos_b_m = np.array([e[5] for e in entries], dtype=np.float64) / 100.0
    pos_a_m = np.array([e[6] for e in entries], dtype=np.float64) / 100.0
    ga, _ = colA_tree.column(-pos_a_m[:, 0], pos_a_m[:, 2]).below(pos_a_m[:, 1] + walk.OBJECT_REACH_M)
    gb, _ = colB_tree.column(-pos_b_m[:, 0], pos_b_m[:, 2]).below(pos_b_m[:, 1] + walk.OBJECT_REACH_M)
    d = gb - ga
    shifted = (np.abs(d) > tolerance_m) | (np.isfinite(ga) != np.isfinite(gb))
    out: list[dict] = []
    for idx in np.nonzero(shifted)[0]:
        vid, key, source, kind, visual, pos_cm, _ = entries[int(idx)]
        ch = _chunk_of_pos(pos_cm)
        out.append({
            'id': vid,
            'key': key,
            'source': source,
            'kind': kind,
            'visual': visual,
            'class': wc.object_class(visual) if visual else None,
            'chunk': walk.chunk_name(ch),
            'position_cm': [round(float(c), 2) for c in pos_cm],
            'ground_a_m': float(ga[idx]) if np.isfinite(ga[idx]) else None,
            'ground_b_m': float(gb[idx]) if np.isfinite(gb[idx]) else None,
            'change_m': float(d[idx]) if np.isfinite(d[idx]) else None,
        })
    return out, sorted(walk.chunk_name(c) for c in changed), len(entries)


def _candidates_from_objects(
    objects_path: Path,
    world: str,
    region: set[tuple[int, int]] | None,
) -> tuple[list[dict], dict]:
    doc = json.loads(objects_path.read_text(encoding='utf-8'))
    if doc.get('world') and doc['world'] != world:
        raise ValueError(f'{objects_path}: objects file is for {doc["world"]}, expected {world}')
    rows = list(doc.get('objects', []))
    if region is not None:
        names = {walk.chunk_name(c) for c in region}
        rows = [o for o in rows if o.get('chunk') in names]
    return rows, doc


def _safe_rel_name(name: str, label: str) -> str:
    if not name or name in ('.', '..') or Path(name).name != name or '/' in name or '\\' in name:
        raise ValueError(f'invalid {label} {name!r}')
    return name


def _write_text_nofollow(parent_fd: int, filename: str, text: str) -> None:
    """Create or replace `filename` inside `parent_fd` without following symlinks."""
    _safe_rel_name(filename, 'filename')
    try:
        st = os.lstat(filename, dir_fd=parent_fd)
    except FileNotFoundError:
        st = None
    if st is not None and not stat.S_ISREG(st.st_mode):
        raise ValueError(f'refusing to write non-regular or symlinked target {filename!r}')
    flags = os.O_WRONLY | os.O_CREAT | os.O_TRUNC | getattr(os, 'O_NOFOLLOW', 0)
    try:
        fd = os.open(filename, flags, 0o644, dir_fd=parent_fd)
    except OSError as exc:
        if exc.errno in (errno.ELOOP, errno.EMLINK):
            raise ValueError(f'refusing to write through symlink {filename!r}') from exc
        raise
    with os.fdopen(fd, 'w', encoding='utf-8') as handle:
        handle.write(text)


def _open_subdir_nofollow(root_fd: int, parts: tuple[str, ...], create: bool) -> int:
    """Walk/create relative directory components under `root_fd` with O_NOFOLLOW at every hop."""
    cur_fd = os.dup(root_fd)
    dir_flags = os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0) | getattr(os, 'O_NOFOLLOW', 0)
    try:
        for part in parts:
            _safe_rel_name(part, 'path component')
            try:
                nxt = os.open(part, dir_flags, dir_fd=cur_fd)
            except FileNotFoundError:
                if not create:
                    raise
                os.mkdir(part, 0o755, dir_fd=cur_fd)
                nxt = os.open(part, dir_flags, dir_fd=cur_fd)
            except OSError as exc:
                if exc.errno in (errno.ELOOP, errno.ENOTDIR, errno.EMLINK):
                    raise ValueError(f'refusing symlink or non-directory component {part!r}') from exc
                raise
            os.close(cur_fd)
            cur_fd = nxt
        return cur_fd
    except Exception:
        os.close(cur_fd)
        raise


def write_layer_file(layer_path: Path, text: str, *, content_root: Path | None = None, world: str | None = None) -> None:
    """Write layer JSON safely, refusing symlinks at the target and (under content_root) every relative component."""
    if content_root is not None and world is not None:
        resolved_root = content_root.resolve(strict=True)
        rel = Path('worlds') / _safe_rel_name(world, 'world') / 'vobs.d' / _safe_rel_name(layer_path.name, 'layer')
        root_fd = os.open(resolved_root, os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0))
        try:
            vobs_d_fd = _open_subdir_nofollow(root_fd, rel.parts[:-1], create=True)
            try:
                _write_text_nofollow(vobs_d_fd, rel.name, text)
            finally:
                os.close(vobs_d_fd)
        finally:
            os.close(root_fd)
        if not layer_path.resolve(strict=True).is_relative_to(resolved_root):
            raise ValueError(f'layer path {layer_path} escapes content root {resolved_root}')
        return
    if layer_path.is_symlink():
        raise ValueError(f'refusing to write through symlink {layer_path}')
    layer_path.parent.mkdir(parents=True, exist_ok=True)
    parent_fd = os.open(layer_path.parent.resolve(strict=True), os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0))
    try:
        _write_text_nofollow(parent_fd, layer_path.name, text)
    finally:
        os.close(parent_fd)


def _read_existing_moves(path: Path | None, *, content_root: Path | None = None) -> list[dict]:
    if path is None:
        return []
    if path.is_symlink():
        raise ValueError(f'refusing symlinked layer file {path}')
    if content_root is not None:
        resolved_root = content_root.resolve(strict=True)
        try:
            rel_parts = path.relative_to(content_root).parts
        except ValueError:
            rel_parts = None
        if rel_parts is not None:
            cur = content_root
            for part in rel_parts:
                cur = cur / part
                if cur.is_symlink():
                    raise ValueError(f'refusing symlinked path component {cur}')
            if path.exists() and not path.resolve(strict=True).is_relative_to(resolved_root):
                raise ValueError(f'layer path {path} escapes content root {resolved_root}')
    if not path.is_file():
        return []
    try:
        doc = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return []
    moves = doc.get('move')
    return list(moves) if isinstance(moves, list) else []


# --- Core reseat planner

def plan_reseat(
    base: Path,
    world: str,
    content: Path | None = None,
    *,
    region: set[tuple[int, int]] | None = None,
    objects_path: Path | None = None,
    target_layer_name: str | None = DEFAULT_LAYER,
    existing_layer_path: Path | None = None,
    tolerance_m: float = DEFAULT_TOLERANCE_M,
    max_shift_m: float = DEFAULT_MAX_SHIFT_M,
    movable_csv: Path = MOVABLE_VOBS_CSV,
) -> tuple[dict, dict]:
    """Compute the vob layer JSON dict and a detailed report dict.

    Returns `(layer_doc, report)`. Does not write any files. When `region` is given and an existing target layer
    already holds moves outside `region`, those out-of-region moves are preserved (provided their base IDs remain
    active and untouched by earlier layers).
    """
    t0 = time.time()
    if objects_path is None and content is None:
        raise ValueError('either --content or --objects is required')
    if existing_layer_path is None and content is not None and target_layer_name is not None:
        existing_layer_path = content / 'worlds' / world / 'vobs.d' / target_layer_name
    existing_moves = _read_existing_moves(existing_layer_path, content_root=content)

    pre_candidates: list[dict] | None = None
    if objects_path is not None:
        pre_candidates, objects_doc = _candidates_from_objects(objects_path, world, region)
        if content is None and objects_doc.get('content'):
            raise ValueError(
                f'{objects_path}: walk report was generated for content folder {objects_doc["content"]!r}; '
                f'pass --content so vobs.json overrides and earlier vobs.d layers are preserved'
            )
        applied_layers = objects_doc.get('applied_move_layers')
        if target_layer_name is not None and isinstance(applied_layers, list) and target_layer_name in applied_layers:
            raise ValueError(
                f'{objects_path}: walk report was generated with layer {target_layer_name!r} already applied; '
                f'run world_reseat.py directly against --content for idempotent re-seating, or regenerate the '
                f'walk report without {target_layer_name!r}'
            )
        if (applied_layers is None and existing_moves and content is not None
                and existing_layer_path is not None
                and existing_layer_path.parent.resolve() == (content / 'worlds' / world / 'vobs.d').resolve()
                and objects_doc.get('content') is not None
                and Path(objects_doc['content']).resolve() == content.resolve()):
            raise ValueError(
                f'{objects_path}: target layer {existing_layer_path.name!r} already has {len(existing_moves)} '
                f'moves in {content}; run world_reseat.py directly against --content instead of a report that '
                f'may already reflect it'
            )

    rules = load_movable_rules(movable_csv)
    by_id, base_positions, removed, moved_by_earlier, added, layers = load_vob_state(
        base, world, content, target_layer_name
    )

    if pre_candidates is not None:
        candidates = pre_candidates
        content_chunks = []
        inspected = len(candidates)
    else:
        assert content is not None
        candidates, content_chunks, inspected = _candidates_live(
            base, world, content, region, by_id, base_positions, removed, added, tolerance_m
        )

    moves: list[dict] = []
    moved_rows: list[dict] = []
    skipped_rows: list[dict] = []
    seen_ids: set[int] = set()

    def skip(cand: dict, reason: str, detail: str | None = None) -> None:
        row = {
            'id': cand.get('id'),
            'key': cand.get('key'),
            'source': cand.get('source'),
            'kind': cand.get('kind'),
            'visual': cand.get('visual'),
            'chunk': cand.get('chunk'),
            'position_cm': cand.get('position_cm'),
            'ground_a_m': walk.r(cand['ground_a_m']) if cand.get('ground_a_m') is not None else None,
            'ground_b_m': walk.r(cand['ground_b_m']) if cand.get('ground_b_m') is not None else None,
            'change_m': walk.r(cand['change_m']) if cand.get('change_m') is not None else None,
            'reason': reason,
        }
        if detail is not None:
            row['detail'] = detail
        skipped_rows.append(row)

    for cand in candidates:
        vid = cand.get('id')
        ga = cand.get('ground_a_m')
        gb = cand.get('ground_b_m')
        if vid is None:
            skip(cand, f'layer_added:{cand.get("source") or "unknown"}')
            continue
        vid = int(vid)
        if vid in seen_ids:
            continue
        seen_ids.add(vid)
        if vid in removed:
            skip(cand, 'removed_by_earlier_layer')
            continue
        if vid in moved_by_earlier:
            skip(cand, f'moved_by_earlier_layer:{moved_by_earlier[vid]}')
            continue
        node = by_id.get(vid)
        if node is None:
            skip(cand, 'unknown_base_id')
            continue
        if ga is None and gb is None:
            continue
        if ga is not None and gb is None:
            skip(cand, 'ground_lost')
            continue
        if ga is None and gb is not None:
            skip(cand, 'ground_appeared')
            continue
        delta_m = float(gb) - float(ga)
        ox, oy, oz = node.position
        base_y = base_positions.get(vid, node.position)[1]
        ny = base_y + delta_m * 100.0
        residual_m = (ny - oy) / 100.0
        if abs(delta_m) <= tolerance_m or abs(residual_m) <= tolerance_m:
            continue
        if max_shift_m > 0.0 and math.isfinite(max_shift_m) and abs(delta_m) > max_shift_m:
            skip(cand, 'exceeds_max_shift')
            continue
        bound = save_bound_reason(node, removed, rules)
        if bound is not None:
            skip(cand, bound[0], bound[1])
            continue
        rot_out, orthonormalized, rot_err = prepare_rotation(node.rotation)
        if rot_err is not None or rot_out is None:
            skip(cand, rot_err or 'non_orthonormal_rotation')
            continue
        new_pos = [round(ox, 2), round(ny, 2), round(oz, 2)]
        moves.append({'id': vid, 'position': new_pos, 'rotation': rot_out})
        moved_rows.append({
            'id': vid,
            'visual': node.visual_name.upper(),
            'class': wc.object_class(node.visual_name.upper()) if node.visual_name else None,
            'chunk': walk.chunk_name(_chunk_of_pos(node.position)),
            'old_position_cm': [round(ox, 2), round(oy, 2), round(oz, 2)],
            'new_position_cm': new_pos,
            'ground_a_m': walk.r(float(ga)),
            'ground_b_m': walk.r(float(gb)),
            'change_m': walk.r(residual_m),
            'rotation_orthonormalized': orthonormalized,
        })

    retained_count = 0
    if region is not None and existing_moves:
        new_ids = {m['id'] for m in moves}
        for entry in existing_moves:
            vid = entry.get('id')
            if (not isinstance(vid, int) or isinstance(vid, bool) or vid in new_ids
                    or vid in removed or vid in moved_by_earlier):
                continue
            node = by_id.get(vid)
            if node is None:
                continue
            if _chunk_of_pos(node.position) not in region:
                moves.append(entry)
                new_ids.add(vid)
                retained_count += 1

    moves.sort(key=lambda m: m['id'])
    moved_rows.sort(key=lambda row: (-abs(row['change_m']), row['id']))
    skipped_rows.sort(key=lambda row: (row['reason'], -(abs(row['change_m']) if row['change_m'] is not None else 1e9),
                                       row['id'] if row['id'] is not None else -1))

    layer_doc = {'format': 1, 'move': moves}
    reasons = Counter(row['reason'] for row in skipped_rows)
    report = {
        'world': world,
        'base': str(base),
        'content': str(content) if content else None,
        'objects_input': str(objects_path) if objects_path else None,
        'region': sorted(walk.chunk_name(c) for c in region) if region is not None else None,
        'content_chunks': content_chunks,
        'target_layer': target_layer_name,
        'limits': {
            'tolerance_m': tolerance_m,
            'max_shift_m': max_shift_m if math.isfinite(max_shift_m) and max_shift_m > 0 else None,
        },
        'inspected': inspected,
        'moved_count': len(moved_rows),
        'retained_count': retained_count,
        'total_layer_moves': len(moves),
        'skipped_count': len(skipped_rows),
        'skipped_by_reason': dict(sorted(reasons.items())),
        'moved': moved_rows,
        'skipped': skipped_rows,
        'earlier_layers': layers,
        'seconds': round(time.time() - t0, 2),
    }
    return layer_doc, report


# --- Converter verification

def find_converter(given: Path | None = None) -> Path | None:
    if given is not None:
        return given if given.is_file() else None
    candidates = [
        REPO_ROOT / 'OpenGothic' / 'build' / 'opengothic' / 'content-convert',
        REPO_ROOT / 'OpenGothic' / 'build' / 'content-convert',
        REPO_ROOT / 'scripts' / 'convert' / 'build' / 'content-convert',
    ]
    for path in candidates:
        if path.is_file():
            return path
    found = shutil.which('content-convert')
    return Path(found) if found else None


def verify_layer(
    base: Path,
    world: str,
    layer_path: Path,
    content: Path | None = None,
    converter: Path | None = None,
) -> tuple[bool, str]:
    """Run `content-convert check-vob-layer <base_world> <layer> [<content>]`."""
    exe = find_converter(converter)
    if exe is None:
        return False, 'content-convert not found (pass --converter PATH)'
    cmd = [str(exe), 'check-vob-layer', str(base / 'worlds' / world), str(layer_path)]
    if content is not None:
        cmd.append(str(content))
    proc = subprocess.run(cmd, check=False, capture_output=True, text=True)
    output = (proc.stdout + proc.stderr).strip()
    return proc.returncode == 0, output


# --- Markdown report & CLI

def markdown(R: dict, layer_path: Path | None = None, dry_run: bool = False) -> str:
    out = [f'# Re-seat of {R["world"]}\n']
    mode = f'from `{R["objects_input"]}`' if R['objects_input'] else f'live against `{R["content"]}`'
    region = 'whole world' if R['region'] is None else f'{len(R["region"])} chunks: {", ".join(R["region"])}'
    out.append(f'Base `{R["base"]}`; {mode}; region {region}.')
    if layer_path is not None:
        status = 'dry-run (not written)' if dry_run else 'written'
        out.append(f'Layer `{layer_path}` ({status}).')
    lim = R['limits']
    max_s = f'{lim["max_shift_m"]} m' if lim['max_shift_m'] is not None else 'none'
    retained_note = f', retained outside region {R["retained_count"]:,}' if R.get('retained_count') else ''
    out.append(f'Limits: tolerance {lim["tolerance_m"]} m, max shift {max_s}. '
               f'Inspected {R["inspected"]:,}; **moved {R["moved_count"]:,}**{retained_note}, '
               f'skipped {R["skipped_count"]:,}.\n')

    if R['moved']:
        out.append('## Moved\n')
        out.append(census.table(
            ['id', 'visual', 'chunk', 'old y cm', 'new y cm', 'ground A', 'ground B', 'change m'],
            [[row['id'], row['visual'], row['chunk'], row['old_position_cm'][1], row['new_position_cm'][1],
              row['ground_a_m'], row['ground_b_m'], row['change_m']] for row in R['moved'][:40]],
        ))
        if len(R['moved']) > 40:
            out.append(f'{len(R["moved"]) - 40} more in the JSON.\n')

    if R['skipped']:
        out.append('## Skipped (manual review)\n')
        out.append(census.table(['reason', 'count'], [[k, v] for k, v in R['skipped_by_reason'].items()]))
        out.append(census.table(
            ['id / key', 'source', 'kind', 'visual', 'chunk', 'change m', 'reason'],
            [[row['id'] if row['id'] is not None else row['key'], row['source'], row['kind'], row['visual'],
              row['chunk'], row['change_m'],
              f'{row["reason"]} ({row["detail"]})' if row.get('detail') else row['reason']]
             for row in R['skipped'][:40]],
        ))
        if len(R['skipped']) > 40:
            out.append(f'{len(R["skipped"]) - 40} more in the JSON.\n')

    if R.get('verified') is not None:
        v = R['verified']
        verdict = 'PASSED' if v['ok'] else 'FAILED'
        out.append(f'## Engine verification (`check-vob-layer`): **{verdict}**\n')
        if v['output']:
            out.append(f'```\n{v["output"]}\n```\n')

    out.append(f'Done in {R["seconds"]} s.\n')
    return '\n'.join(out)


def _format_layer(layer_doc: dict) -> str:
    return json.dumps(layer_doc, indent=1, ensure_ascii=False) + '\n'


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('world')
    ap.add_argument('--base')
    ap.add_argument('--content', type=Path, help='content folder (required unless --objects and --out are given)')
    where = ap.add_mutually_exclusive_group()
    where.add_argument('--chunks', help='chunk names, e.g. 8_-4,8_-3')
    where.add_argument('--rect', help='X0,Z0,X1,Z1 in chunk coordinates, inclusive')
    ap.add_argument('--objects', type=Path, help='precomputed <WORLD>_walk_objects.json from world_walk_check.py')
    ap.add_argument('--layer', default=DEFAULT_LAYER,
                    help=f'layer file name inside <content>/worlds/<WORLD>/vobs.d/ (default {DEFAULT_LAYER})')
    ap.add_argument('--out', type=Path, help='explicit output path for the layer JSON (overrides --layer)')
    ap.add_argument('--tolerance', type=float, default=DEFAULT_TOLERANCE_M,
                    help=f'metres, ignore smaller ground shifts (default {DEFAULT_TOLERANCE_M})')
    ap.add_argument('--max-shift', type=float, default=DEFAULT_MAX_SHIFT_M,
                    help=f'metres, skip larger jumps for manual review; 0 disables (default {DEFAULT_MAX_SHIFT_M})')
    ap.add_argument('--dry-run', action='store_true', help='print the plan without writing the layer file')
    ap.add_argument('--report', type=Path, help='write <WORLD>_reseat.md and <WORLD>_reseat.json here')
    ap.add_argument('--verify', action='store_true', help='validate the layer with content-convert check-vob-layer')
    ap.add_argument('--converter', type=Path, help='explicit path to content-convert binary for --verify')

    argv = list(sys.argv[1:] if argv is None else argv)
    for k, arg in enumerate(argv[:-1]):
        if arg in ('--chunks', '--rect'):
            argv[k:k + 2] = [f'{arg}={argv[k + 1]}']
            break
    a = ap.parse_args(argv)

    base = census.resolve_base(a.base)
    try:
        _safe_rel_name(a.world, 'world')
    except ValueError as exc:
        raise SystemExit(str(exc)) from exc
    if not (base / 'worlds' / a.world / 'vobs.json').is_file():
        raise SystemExit(f'no world {a.world} in {base}')
    if a.objects is None and a.content is None:
        raise SystemExit('--content is required unless --objects is given')
    if a.content is not None and not a.content.is_dir():
        raise SystemExit(f'no content folder {a.content}')
    if a.objects is not None and not a.objects.is_file():
        raise SystemExit(f'no objects file {a.objects}')
    write_under_content = False
    if a.out is None:
        if a.content is None:
            raise SystemExit('pass --out when --content is not given')
        if Path(a.layer).name != a.layer or not a.layer.endswith('.json'):
            raise SystemExit(f'invalid --layer name {a.layer!r}: expected a plain .json filename')
        layer_path = a.content / 'worlds' / a.world / 'vobs.d' / a.layer
        write_under_content = True
    else:
        layer_path = a.out

    region = census.parse_chunks(a.chunks) if a.chunks else census.parse_rect(a.rect) if a.rect else None
    layer_doc, report = plan_reseat(
        base, a.world, a.content,
        region=region,
        objects_path=a.objects,
        target_layer_name=layer_path.name,
        existing_layer_path=layer_path,
        tolerance_m=a.tolerance,
        max_shift_m=a.max_shift,
    )

    rc = 0
    if not a.dry_run:
        write_layer_file(
            layer_path,
            _format_layer(layer_doc),
            content_root=a.content if write_under_content else None,
            world=a.world if write_under_content else None,
        )
        if a.verify:
            ok, output = verify_layer(base, a.world, layer_path, a.content, a.converter)
            report['verified'] = {'ok': ok, 'output': output}
            if not ok:
                rc = 1
    elif a.verify:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            tmp_layer = Path(tmp) / layer_path.name
            tmp_layer.write_text(_format_layer(layer_doc), encoding='utf-8')
            ok, output = verify_layer(base, a.world, tmp_layer, a.content, a.converter)
            report['verified'] = {'ok': ok, 'output': output}
            if not ok:
                rc = 1

    text = markdown(report, layer_path=layer_path, dry_run=a.dry_run)
    print(text)
    if a.report is not None:
        a.report.mkdir(parents=True, exist_ok=True)
        (a.report / f'{a.world}_reseat.md').write_text(text, encoding='utf-8')
        (a.report / f'{a.world}_reseat.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    return rc


if __name__ == '__main__':
    sys.exit(main())
