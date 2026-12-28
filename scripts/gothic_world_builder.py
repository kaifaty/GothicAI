"""Pure-Python GLB -> standalone GothicAI world package builder.

Used by `scripts/gothic_mod.py build-world` as a portable fallback when the C++
`gothic-mod-runner` binary is not built (or when `--python-only` is passed).
Produces the exact `gothic-world` v2 format consumed by `Jivat`
(`world.json`, `chunks/<x>_<z>.glb`, `unreferenced.bin`) plus extracted
`START`/`WP_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*` metadata and an
optional SDK v4.0 `data/worlds.json` template.
"""

from __future__ import annotations

import json
import math
import struct
import zlib
from pathlib import Path
from typing import Any

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942

_COMP_FORMATS: dict[int, tuple[str, int]] = {
    5120: ("b", 1),
    5121: ("B", 1),
    5122: ("h", 2),
    5123: ("H", 2),
    5125: ("I", 4),
    5126: ("f", 4),
}

_TYPE_COUNTS: dict[str, int] = {
    "SCALAR": 1,
    "VEC2": 2,
    "VEC3": 3,
    "VEC4": 4,
    "MAT4": 16,
}

_MAT_GROUP_MAP = {
    "WATER": 4,
    "RIVER": 4,
    "LAKE": 4,
    "WOOD": 2,
    "PLANK": 2,
    "TIMBER": 2,
    "STONE": 1,
    "ROCK": 1,
    "BRICK": 1,
    "COBBLE": 1,
    "METAL": 3,
    "IRON": 3,
    "STEEL": 3,
    "SNOW": 5,
}


def _slug(name: str) -> str:
    out = []
    for ch in name:
        if ch.isalnum():
            out.append(ch.lower())
        elif ch in ("_", "-", " ", "."):
            out.append("_")
    res = "".join(out).strip("_")
    return res or "unnamed"


def _guess_mat_group(name: str) -> int:
    up = name.upper()
    for token, group_id in _MAT_GROUP_MAP.items():
        if token in up:
            return group_id
    return 0  # EARTH


def _mat4_identity() -> list[float]:
    return [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def _mat4_mul(a: list[float], b: list[float]) -> list[float]:
    out = [0.0] * 16
    for col in range(4):
        for row in range(4):
            out[col * 4 + row] = sum(a[k * 4 + row] * b[col * 4 + k] for k in range(4))
    return out


def _node_local_matrix(node: dict[str, Any]) -> list[float]:
    if "matrix" in node and len(node["matrix"]) == 16:
        return [float(v) for v in node["matrix"]]
    tx, ty, tz = [float(v) for v in node.get("translation", [0.0, 0.0, 0.0])]
    qx, qy, qz, qw = [float(v) for v in node.get("rotation", [0.0, 0.0, 0.0, 1.0])]
    sx, sy, sz = [float(v) for v in node.get("scale", [1.0, 1.0, 1.0])]

    xx, yy, zz = qx * qx, qy * qy, qz * qz
    xy, xz, yz = qx * qy, qx * qz, qy * qz
    wx, wy, wz = qw * qx, qw * qy, qw * qz

    return [
        (1.0 - 2.0 * (yy + zz)) * sx, (2.0 * (xy + wz)) * sx, (2.0 * (xz - wy)) * sx, 0.0,
        (2.0 * (xy - wz)) * sy, (1.0 - 2.0 * (xx + zz)) * sy, (2.0 * (yz + wx)) * sy, 0.0,
        (2.0 * (xz + wy)) * sz, (2.0 * (yz - wx)) * sz, (1.0 - 2.0 * (xx + yy)) * sz, 0.0,
        tx, ty, tz, 1.0,
    ]


def _det3x3(m: list[float]) -> float:
    return (
        m[0] * (m[5] * m[10] - m[6] * m[9])
        - m[4] * (m[1] * m[10] - m[2] * m[9])
        + m[8] * (m[1] * m[6] - m[2] * m[5])
    )


def _transform_point(m: list[float], x: float, y: float, z: float) -> tuple[float, float, float]:
    return (
        m[0] * x + m[4] * y + m[8] * z + m[12],
        m[1] * x + m[5] * y + m[9] * z + m[13],
        m[2] * x + m[6] * y + m[10] * z + m[14],
    )


def _transform_dir(m: list[float], x: float, y: float, z: float) -> tuple[float, float, float]:
    return (
        m[0] * x + m[4] * y + m[8] * z,
        m[1] * x + m[5] * y + m[9] * z,
        m[2] * x + m[6] * y + m[10] * z,
    )


def _normalize(v: tuple[float, float, float], fallback: tuple[float, float, float]) -> tuple[float, float, float]:
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < 1e-6:
        return fallback
    return (v[0] / length, v[1] / length, v[2] / length)


def _gltf_to_gothic_cm(p: tuple[float, float, float]) -> list[float]:
    return [-p[0] * 100.0, p[1] * 100.0, p[2] * 100.0]


def _parse_glb(path: Path) -> tuple[dict[str, Any], bytes, bytes]:
    raw = path.read_bytes()
    if len(raw) < 20:
        raise ValueError(f"{path}: GLB file too small")
    magic, version, _total = struct.unpack_from("<III", raw, 0)
    if magic != GLB_MAGIC or version != 2:
        raise ValueError(f"{path}: not a glTF 2.0 GLB")
    offset = 12
    gltf_json: dict[str, Any] | None = None
    bin_blob = b""
    while offset + 8 <= len(raw):
        clen, ctype = struct.unpack_from("<II", raw, offset)
        offset += 8
        payload = raw[offset : offset + clen]
        offset += clen
        if ctype == CHUNK_JSON:
            gltf_json = json.loads(payload.decode("utf-8"))
        elif ctype == CHUNK_BIN:
            bin_blob = payload
    if gltf_json is None:
        raise ValueError(f"{path}: missing JSON chunk")
    return gltf_json, bin_blob, raw


def _read_accessor(gltf: dict[str, Any], bin_blob: bytes, accessor_index: int) -> list[tuple[float, ...]]:
    acc = gltf["accessors"][accessor_index]
    bv = gltf["bufferViews"][acc["bufferView"]]
    fmt_char, comp_bytes = _COMP_FORMATS[acc["componentType"]]
    num_comps = _TYPE_COUNTS[acc["type"]]
    count = int(acc["count"])
    base_offset = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    stride = int(bv.get("byteStride", comp_bytes * num_comps))
    unpack_fmt = "<" + (fmt_char * num_comps)
    normalized = bool(acc.get("normalized", False))
    norm_div = 255.0 if (normalized and acc["componentType"] == 5121) else 1.0
    out: list[tuple[float, ...]] = []
    for i in range(count):
        vals = struct.unpack_from(unpack_fmt, bin_blob, base_offset + i * stride)
        if norm_div != 1.0:
            out.append(tuple(float(v) / norm_div for v in vals))
        else:
            out.append(tuple(float(v) for v in vals))
    return out


def _material_gothic_extras(mat: dict[str, Any], idx: int) -> dict[str, Any]:
    return {
        "index": idx,
        "name": mat["name"],
        "group": mat["group"],
        "color": mat["color"],
        "smooth_angle": 60.0,
        "texture": mat["texture"],
        "texture_scale": [1.0, 1.0],
        "texture_anim_fps": 0.0,
        "texture_anim_map_mode": 0,
        "texture_anim_map_dir": [0.0, 0.0],
        "disable_collision": False,
        "disable_lightmap": False,
        "dont_collapse": False,
        "detail_object": "",
        "detail_object_scale": 0.0,
        "force_occluder": False,
        "environment_mapping": False,
        "environment_mapping_strength": 0.0,
        "wave_mode": 0,
        "wave_speed": 0,
        "wave_max_amplitude": 0.0,
        "wave_grid_size": 0.0,
        "ignore_sun": False,
        "alpha_func": 0,
        "default_mapping": [1.0, 1.0],
    }


def _pack_glb(json_obj: dict[str, Any], bin_data: bytes) -> bytes:
    json_bytes = json.dumps(json_obj, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "
    padded_bin = bytearray(bin_data)
    while len(padded_bin) % 4 != 0:
        padded_bin.append(0)
    total = 12 + 8 + len(json_bytes) + 8 + len(padded_bin)
    header = struct.pack("<III", GLB_MAGIC, 2, total)
    j_hdr = struct.pack("<II", len(json_bytes), CHUNK_JSON)
    b_hdr = struct.pack("<II", len(padded_bin), CHUNK_BIN)
    return header + j_hdr + json_bytes + b_hdr + bytes(padded_bin)


def build_world_python(
    glb_path: Path,
    out_dir: Path,
    *,
    world_name: str | None = None,
    chunk_size: int = 6400,
    worlds_json_path: Path | None = None,
    mod_id: str = "my_game",
    world_id: str | None = None,
) -> dict[str, Any]:
    gltf, bin_blob, raw_glb = _parse_glb(glb_path)
    wname = (world_name or f"{glb_path.stem.upper()}.ZEN").upper()

    nodes = gltf.get("nodes", [])
    parent_of: dict[int, int] = {}
    for idx, node in enumerate(nodes):
        for child in node.get("children", []):
            parent_of[int(child)] = idx

    world_mats: dict[int, list[float]] = {}

    def get_world_mat(idx: int) -> list[float]:
        if idx in world_mats:
            return world_mats[idx]
        local = _node_local_matrix(nodes[idx])
        if idx in parent_of:
            res = _mat4_mul(get_world_mat(parent_of[idx]), local)
        else:
            res = local
        world_mats[idx] = res
        return res

    materials: list[dict[str, Any]] = []
    mat_index_map: dict[int, int] = {}

    def intern_material(gltf_mat_idx: int | None) -> int:
        key = -1 if gltf_mat_idx is None else int(gltf_mat_idx)
        if key in mat_index_map:
            return mat_index_map[key]
        src_mats = gltf.get("materials", [])
        src = src_mats[key] if (0 <= key < len(src_mats)) else {}
        name = str(src.get("name") or f"MAT_{len(materials)}")
        pbr = src.get("pbrMetallicRoughness", {})
        bcf = pbr.get("baseColorFactor", [0.8, 0.8, 0.8, 1.0])
        color = [max(0, min(255, int(round(float(c) * 255.0)))) for c in bcf[:4]]
        while len(color) < 4:
            color.append(255)
        tex = "DEFAULT.TGA"
        bct = pbr.get("baseColorTexture")
        if isinstance(bct, dict) and "index" in bct:
            textures = gltf.get("textures", [])
            images = gltf.get("images", [])
            t_idx = int(bct["index"])
            if 0 <= t_idx < len(textures) and "source" in textures[t_idx]:
                im = images[int(textures[t_idx]["source"])]
                if im.get("uri"):
                    tex = Path(str(im["uri"])).name
                elif im.get("name"):
                    tex = str(im["name"])
        idx = len(materials)
        materials.append({
            "name": name,
            "group": _guess_mat_group(name),
            "color": color,
            "texture": tex,
        })
        mat_index_map[key] = idx
        return idx

    vertices: list[list[float]] = []
    normals: list[list[float]] = []
    uvs: list[list[float]] = []
    colors: list[tuple[int, int, int, int]] = []
    triangles: list[tuple[int, int, int, int]] = []  # (v0, v1, v2, mat_idx)

    waypoints: list[dict[str, Any]] = []
    zones: list[dict[str, Any]] = []
    spawns: list[dict[str, Any]] = []
    mobs: list[dict[str, Any]] = []
    lights: list[dict[str, Any]] = []
    start_point: list[float] | None = None
    start_waypoint = "START"

    meshes = gltf.get("meshes", [])
    bmin = [float("inf")] * 3
    bmax = [float("-inf")] * 3

    for ni, node in enumerate(nodes):
        wmat = get_world_mat(ni)
        name = str(node.get("name") or "")
        up = name.upper()
        pos_cm = _gltf_to_gothic_cm((wmat[12], wmat[13], wmat[14]))
        fwd_gltf = _normalize(_transform_dir(wmat, 0.0, 0.0, 1.0), (0.0, 0.0, 1.0))
        fwd_gothic = _normalize((-fwd_gltf[0], fwd_gltf[1], fwd_gltf[2]), (0.0, 0.0, 1.0))
        scale_cm = [
            max(1.0, math.sqrt(wmat[c * 4] ** 2 + wmat[c * 4 + 1] ** 2 + wmat[c * 4 + 2] ** 2) * 100.0)
            for c in range(3)
        ]

        if up in ("START", "WP_START"):
            start_point = pos_cm
            start_waypoint = up
            waypoints.append({"name": up, "pos": pos_cm, "dir": list(fwd_gothic), "free_point": False})
            continue
        if up.startswith("WP_"):
            waypoints.append({"name": up, "pos": pos_cm, "dir": list(fwd_gothic), "free_point": False})
            continue
        if up.startswith("FP_"):
            waypoints.append({"name": up, "pos": pos_cm, "dir": list(fwd_gothic), "free_point": True})
            continue
        if up.startswith("ZONE_"):
            center = pos_cm
            half_ext = scale_cm
            if "mesh" in node:
                zm = meshes[int(node["mesh"])]
                zbmin = [float("inf")] * 3
                zbmax = [float("-inf")] * 3
                found = False
                for prim in zm.get("primitives", []):
                    pos_acc = prim.get("attributes", {}).get("POSITION")
                    if pos_acc is None:
                        continue
                    for p in _read_accessor(gltf, bin_blob, int(pos_acc)):
                        wp = _gltf_to_gothic_cm(_transform_point(wmat, p[0], p[1], p[2]))
                        for ax in range(3):
                            zbmin[ax] = min(zbmin[ax], wp[ax])
                            zbmax[ax] = max(zbmax[ax], wp[ax])
                        found = True
                if found:
                    center = [0.5 * (zbmin[ax] + zbmax[ax]) for ax in range(3)]
                    half_ext = [max(50.0, 0.5 * (zbmax[ax] - zbmin[ax])) for ax in range(3)]
            zones.append({"id": _slug(name[5:]), "shape": "box", "center": center, "half_extents": half_ext})
            continue
        if up.startswith("SPAWN_"):
            spawns.append({"name": name, "archetype": _slug(name[6:]), "pos": pos_cm, "count": 1})
            continue
        if up.startswith("MOB_"):
            yaw = math.degrees(math.atan2(fwd_gothic[0], fwd_gothic[2]))
            mobs.append({"name": name, "mob": _slug(name[4:]), "pos": pos_cm, "yaw": yaw})
            continue
        if up.startswith("LIGHT_"):
            lights.append({"key": name, "name": name, "pos": pos_cm, "range": max(300.0, scale_cm[0])})
            continue

        if "mesh" not in node:
            continue

        mesh_def = meshes[int(node["mesh"])]
        flip = _det3x3(wmat) < 0.0
        for prim in mesh_def.get("primitives", []):
            if prim.get("mode", 4) != 4:
                continue
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            pos_list = _read_accessor(gltf, bin_blob, int(attrs["POSITION"]))
            nrm_list = _read_accessor(gltf, bin_blob, int(attrs["NORMAL"])) if "NORMAL" in attrs else None
            uv_list = _read_accessor(gltf, bin_blob, int(attrs["TEXCOORD_0"])) if "TEXCOORD_0" in attrs else None
            col_list = _read_accessor(gltf, bin_blob, int(attrs["COLOR_0"])) if "COLOR_0" in attrs else None

            mat_idx = intern_material(prim.get("material"))
            base_v = len(vertices)
            for vi, p in enumerate(pos_list):
                wp = _gltf_to_gothic_cm(_transform_point(wmat, p[0], p[1], p[2]))
                vertices.append(wp)
                for ax in range(3):
                    bmin[ax] = min(bmin[ax], wp[ax])
                    bmax[ax] = max(bmax[ax], wp[ax])
                if nrm_list is not None and vi < len(nrm_list):
                    n = _normalize(_transform_dir(wmat, nrm_list[vi][0], nrm_list[vi][1], nrm_list[vi][2]), (0.0, 1.0, 0.0))
                    normals.append([-n[0], n[1], n[2]])
                else:
                    normals.append([0.0, 1.0, 0.0])
                if uv_list is not None and vi < len(uv_list):
                    uvs.append([uv_list[vi][0], uv_list[vi][1]])
                else:
                    uvs.append([0.0, 0.0])
                if col_list is not None and vi < len(col_list):
                    c = col_list[vi]
                    r = max(0, min(255, int(round(c[0] * 255.0))))
                    g = max(0, min(255, int(round(c[1] * 255.0))))
                    b = max(0, min(255, int(round(c[2] * 255.0))))
                    a = max(0, min(255, int(round((c[3] if len(c) > 3 else 1.0) * 255.0))))
                    colors.append((r, g, b, a))
                else:
                    colors.append((255, 255, 255, 255))

            if "indices" in prim:
                indices = [int(x[0]) for x in _read_accessor(gltf, bin_blob, int(prim["indices"]))]
            else:
                indices = list(range(len(pos_list)))
            for ti in range(0, len(indices) - 2, 3):
                i0, i1, i2 = indices[ti], indices[ti + 1], indices[ti + 2]
                if flip:
                    i1, i2 = i2, i1
                triangles.append((base_v + i0, base_v + i1, base_v + i2, mat_idx))

    if not triangles:
        raise ValueError(f"{glb_path}: contains no world mesh triangles")

    if start_point is None:
        start_point = [0.5 * (bmin[0] + bmax[0]), bmax[1] + 50.0, 0.5 * (bmin[2] + bmax[2])]

    chunks_by_cell: dict[tuple[int, int], list[int]] = {}
    for tri_idx, (v0, v1, v2, _m) in enumerate(triangles):
        cx = (vertices[v0][0] + vertices[v1][0] + vertices[v2][0]) / 3.0
        cz = (vertices[v0][2] + vertices[v1][2] + vertices[v2][2]) / 3.0
        cell = (int(math.floor(cx / chunk_size)), int(math.floor(cz / chunk_size)))
        chunks_by_cell.setdefault(cell, []).append(tri_idx)

    (out_dir / "chunks").mkdir(parents=True, exist_ok=True)
    chunk_files: list[str] = []

    for (cx, cz), tri_list in sorted(chunks_by_cell.items()):
        local_map: dict[int, int] = {}
        pos_buf: list[float] = []
        nrm_buf: list[float] = []
        uv_buf: list[float] = []
        col_buf: list[int] = []
        vid_buf: list[float] = []
        by_mat: dict[int, list[int]] = {}
        for t in tri_list:
            by_mat.setdefault(triangles[t][3], []).append(t)

        def local_v(src_v: int) -> int:
            if src_v in local_map:
                return local_map[src_v]
            idx = len(local_map)
            local_map[src_v] = idx
            pv = vertices[src_v]
            nv = normals[src_v]
            pos_buf.extend([-pv[0], pv[1], pv[2]])
            nrm_buf.extend([-nv[0], nv[1], nv[2]])
            uv_buf.extend(uvs[src_v])
            col_buf.extend(colors[src_v])
            vid_buf.append(float(src_v))
            return idx

        prims_data = []
        for mat_idx, m_tris in sorted(by_mat.items()):
            idx_list: list[int] = []
            ord_list: list[float] = []
            flg_list: list[int] = []
            lm_list: list[float] = []
            for t in m_tris:
                v0, v1, v2, _ = triangles[t]
                idx_list.extend([local_v(v0), local_v(v1), local_v(v2)])
                ord_list.append(float(t))
                flg_list.extend([1 << 5, 0xFFFF])  # is_outdoor=1, sector_index=-1
                lm_list.append(-1.0)
            prims_data.append((mat_idx, idx_list, ord_list, flg_list, lm_list))

        bin_out = bytearray()
        views: list[dict[str, Any]] = []
        accessors: list[dict[str, Any]] = []

        def add_acc(
            raw_bytes: bytes,
            count: int,
            comp_type: int,
            atype: str,
            *,
            target: int | None = None,
            normalized: bool = False,
            bounds: tuple[list[float], list[float]] | None = None,
        ) -> int:
            while len(bin_out) % 4 != 0:
                bin_out.append(0)
            off = len(bin_out)
            bin_out.extend(raw_bytes)
            bv: dict[str, Any] = {"buffer": 0, "byteOffset": off, "byteLength": len(raw_bytes)}
            if target is not None:
                bv["target"] = target
            bv_idx = len(views)
            views.append(bv)
            acc: dict[str, Any] = {
                "bufferView": bv_idx,
                "componentType": comp_type,
                "count": count,
                "type": atype,
            }
            if normalized:
                acc["normalized"] = True
            if bounds is not None:
                acc["min"] = bounds[0]
                acc["max"] = bounds[1]
            acc_idx = len(accessors)
            accessors.append(acc)
            return acc_idx

        vcount = len(local_map)
        pmin = [min(pos_buf[ax::3]) for ax in range(3)]
        pmax = [max(pos_buf[ax::3]) for ax in range(3)]
        a_pos = add_acc(struct.pack(f"<{len(pos_buf)}f", *pos_buf), vcount, 5126, "VEC3", target=34962, bounds=(pmin, pmax))
        a_nrm = add_acc(struct.pack(f"<{len(nrm_buf)}f", *nrm_buf), vcount, 5126, "VEC3", target=34962)
        a_uv = add_acc(struct.pack(f"<{len(uv_buf)}f", *uv_buf), vcount, 5126, "VEC2", target=34962)
        a_col = add_acc(bytes(col_buf), vcount, 5121, "VEC4", target=34962, normalized=True)
        a_vid = add_acc(struct.pack(f"<{len(vid_buf)}f", *vid_buf), vcount, 5126, "SCALAR", target=34962)
        a_fid = add_acc(struct.pack(f"<{len(vid_buf)}f", *vid_buf), vcount, 5126, "SCALAR", target=34962)
        shared_attrs = {
            "POSITION": a_pos,
            "NORMAL": a_nrm,
            "TEXCOORD_0": a_uv,
            "COLOR_0": a_col,
            "_VERTEX": a_vid,
            "_FEATURE": a_fid,
        }

        gltf_mats = []
        gltf_prims = []
        for local_mi, (mat_idx, idx_list, ord_list, flg_list, lm_list) in enumerate(prims_data):
            a_idx = add_acc(struct.pack(f"<{len(idx_list)}I", *idx_list), len(idx_list), 5125, "SCALAR", target=34963)
            a_ord = add_acc(struct.pack(f"<{len(ord_list)}f", *ord_list), len(ord_list), 5126, "SCALAR")
            a_flg = add_acc(struct.pack(f"<{len(flg_list)}H", *flg_list), len(ord_list), 5123, "VEC2")
            a_lm = add_acc(struct.pack(f"<{len(lm_list)}f", *lm_list), len(lm_list), 5126, "SCALAR")
            mat = materials[mat_idx]
            gltf_mats.append({
                "name": mat["name"],
                "extras": {"gothic": _material_gothic_extras(mat, mat_idx)},
            })
            gltf_prims.append({
                "attributes": shared_attrs,
                "indices": a_idx,
                "material": local_mi,
                "mode": 4,
                "extras": {"gothic": {"order": a_ord, "flags": a_flg, "lightmap": a_lm}},
            })

        cname = f"{cx}_{cz}"
        chunk_json = {
            "asset": {
                "version": "2.0",
                "generator": "gothic-ai worldchunks",
                "extras": {
                    "gothic": {
                        "format": "gothic-world-chunk",
                        "version": 2,
                        "world": wname,
                        "chunk": [cx, cz],
                    }
                },
            },
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"name": cname, "mesh": 0, "scale": [0.01, 0.01, 0.01]}],
            "meshes": [{"name": cname, "primitives": gltf_prims}],
            "materials": gltf_mats,
            "accessors": accessors,
            "bufferViews": views,
            "buffers": [{"byteLength": len(bin_out)}],
        }
        rel_chunk = f"chunks/{cname}.glb"
        (out_dir / rel_chunk).write_bytes(_pack_glb(chunk_json, bytes(bin_out)))
        chunk_files.append(rel_chunk)

    # unreferenced.bin (empty table: magic 'GWUR', version 2, 0 unreferenced vertices, 0 unreferenced features)
    (out_dir / "unreferenced.bin").write_bytes(b"GWUR" + struct.pack("<III", 2, 0, 0))

    crc32 = zlib.crc32(raw_glb) & 0xFFFFFFFF
    world_manifest = {
        "format": "gothic-world",
        "provider": (world_id or mod_id).split(":", 1)[0],
        "version": 2,
        "source": {"world": wname, "size": len(raw_glb), "crc32": crc32},
        "chunk_size_cm": chunk_size,
        "triangles": len(triangles),
        "vertices": len(vertices),
        "features": len(vertices),
        "unreferenced": "unreferenced.bin",
        "materials": [_material_gothic_extras(m, i) for i, m in enumerate(materials)],
        "chunks": chunk_files,
        "start_point": start_point,
        "start_waypoint": start_waypoint,
        "waypoints": waypoints,
        "zones": zones,
        "spawns": spawns,
        "mobs": mobs,
        "lights": lights,
    }
    (out_dir / "world.json").write_text(json.dumps(world_manifest, indent=2) + "\n", encoding="utf-8")

    if worlds_json_path is not None:
        worlds_json_path.parent.mkdir(parents=True, exist_ok=True)
        wid = world_id or f"{mod_id}:{_slug(glb_path.stem)}"
        rel_dir = f"content/worlds/{out_dir.name}" if out_dir.name else "content/worlds/world"
        worlds_doc = {
            "worlds": [
                {
                    "id": wid,
                    "world_file": wname,
                    "content_dir": rel_dir,
                    "start_waypoint": start_waypoint,
                    "start_point": start_point,
                    "zones": zones,
                    "spawns": [
                        {
                            "npc_id": s["archetype"] if ":" in s["archetype"] else f"{mod_id}:{s['archetype']}",
                            "pos": s["pos"],
                            "count": s["count"],
                        }
                        for s in spawns
                    ],
                }
            ]
        }
        worlds_json_path.write_text(json.dumps(worlds_doc, indent=2) + "\n", encoding="utf-8")

    return {
        "world_name": wname,
        "triangles": len(triangles),
        "vertices": len(vertices),
        "chunks": len(chunk_files),
        "materials": len(materials),
        "waypoints": len(waypoints),
        "zones": len(zones),
        "spawns": len(spawns),
        "mobs": len(mobs),
        "lights": len(lights),
    }
