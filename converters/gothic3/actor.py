"""Read the primary XACT rig, skin and material bindings of an animated model."""

import math
import struct

from world import Reader, genome


def _primary_actor(data):
    source = genome(data)
    source.expect("H", 54)
    source.take(44)  # Resource metadata and bounding box.
    source.take(30 * source.number())  # Look-at constraints.
    lods = source.number()
    if lods > 32:
        raise ValueError("Invalid XACT level count")
    # Reduced levels precede the primary actor. Each has its own material table.
    for _ in range(lods + 1):
        source.expect("4s", b"gena")
        source.expect("H", 4)
        actor = Reader(source.take(source.number()))
        actor.expect("4s", b"FXA ")
        actor.expect("H", 0x0101)
        materials = {}
        for _ in range(source.number()):
            slot = source.number("2xH")
            name = source.text()
            if slot in materials and materials[slot] != name:
                raise ValueError(f"Ambiguous XACT material slot {slot}")
            materials[slot] = name
        tangents = 0
        for _ in range(source.number("xI")):
            count = source.number("xI")
            source.take(count * 4)
            tangents += count
        source.take(tangents * 12)
    source.finish()
    return actor, materials


def _string(block):
    return bytes(block.take(block.number())).decode("latin1")


def _hierarchy(bones):
    parents = {bone["name"]: bone["parent"] for bone in bones}
    if not parents or "" in parents or len(parents) != len(bones):
        raise ValueError("Missing or duplicate XACT bone")
    checked = set()
    for name in parents:
        branch = set()
        while name is not None and name not in checked:
            if name in branch or name not in parents:
                raise ValueError(f"Invalid XACT bone ancestry at {name}")
            branch.add(name)
            name = parents[name]
        checked.update(branch)
    return parents


def _mesh(block, slots, bounds):
    node, original, vertices, indices, parts, uv_sets, collision = block.read("6IB3x")
    if collision:
        return None
    triangles = indices // 3
    for _ in range(parts):
        slot, ni, nv = block.read("B3xII")
        if ni % 3 or ni > indices or nv > vertices:
            raise ValueError("Invalid XACT submesh counts")
        slots.append(slot)
        for _ in range(nv):
            index, *vectors = block.read("I6f")
            if index >= original or not all(map(math.isfinite, vectors)):
                raise ValueError("Invalid XACT vertex")
            for axis, value in enumerate(vectors[:3]):
                bounds[0][axis] = min(bounds[0][axis], value)
                bounds[1][axis] = max(bounds[1][axis], value)
            if not all(math.isfinite(value) for value, in struct.iter_unpack("<f", block.take(uv_sets * 8))):
                raise ValueError("Invalid XACT texture coordinate")
        if any(index >= nv for index, in struct.iter_unpack("<I", block.take(ni * 4))):
            raise ValueError("Invalid XACT triangle index")
        vertices -= nv
        indices -= ni
    if vertices or indices or block.pos != len(block.data):
        raise ValueError("Inconsistent XACT mesh size")
    return node, original, triangles


def _skin(block, count, bones, weighted):
    influences = 0
    for _ in range(count):
        size = block.number("B")
        total = 0.0
        for index, weight in struct.iter_unpack("<H2xf", block.take(size * 8)):
            if index >= len(bones) or not 0 <= weight <= 1:
                raise ValueError("Invalid XACT skin influence")
            weighted.add(bones[index]["name"])
            total += weight
        if abs(total - 1) > 1e-4:
            raise ValueError("XACT vertex weights do not sum to one")
        influences += size
    block.finish()
    return influences


def parse_actor(data: bytes) -> dict:
    actor, bindings = _primary_actor(data)
    bones, defaults, slots = [], [], []
    meshes, skins = {}, {}
    triangles = 0
    bounds = [[math.inf] * 3, [-math.inf] * 3]
    versions = {0: 3, 3: 3, 4: 1, 6: 5}
    while actor.pos < len(actor.data):
        kind, length, version = actor.read("III")
        block = Reader(actor.take(length))
        if kind in versions and versions[kind] != version:
            raise ValueError(f"Unsupported FXA chunk {kind} version {version}")
        if kind == 0:
            block.floats(17)
            bones.append({"name": _string(block), "parent": _string(block) or None})
            block.finish()
        elif kind == 3:
            mesh = _mesh(block, slots, bounds)
            if mesh is None:
                continue
            node, count, faces = mesh
            if node in meshes:
                raise ValueError(f"Duplicate XACT mesh for node {node}")
            meshes[node] = count
            triangles += faces
        elif kind == 4:
            node = block.number()
            if node in skins:
                raise ValueError(f"Duplicate XACT skin for node {node}")
            skins[node] = block
        elif kind == 6:
            block.take(68)
            defaults.append(_string(block).replace("|", ""))
            _string(block)  # Shader name.
            block.finish()
    _hierarchy(bones)
    if any(node >= len(bones) for node in meshes) or skins.keys() != meshes.keys():
        raise ValueError("Missing XACT mesh, skin or bone")
    weighted = set()
    influences = sum(_skin(block, meshes[node], bones, weighted) for node, block in skins.items())
    materials = []
    for slot in slots:
        name = bindings.get(slot)
        if not name and slot < len(defaults) and defaults[slot]:
            name = defaults[slot] + ".xshmat"
        if not name:
            raise ValueError(f"Missing XACT material slot {slot}")
        materials.append(name)
    return {"bones": bones, "materials": materials, "triangles": triangles,
            "bounds": bounds if triangles else None,
            "vertices": sum(meshes.values()), "influences": influences, "weighted": sorted(weighted)}


def validate_skin(skeleton, part):
    """Verify that the component follows the primary rig, allowing extra mesh nodes."""
    rig = _hierarchy(skeleton["bones"])
    nodes = _hierarchy(part["bones"])
    for name, parent in rig.items():
        if name not in nodes or nodes[name] != parent:
            raise ValueError(f"Missing or incompatible rig bone {name}")
    for name in part["weighted"]:
        if name not in rig:
            raise ValueError(f"Unknown weighted bone {name}")
