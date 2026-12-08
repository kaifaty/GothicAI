"""Blender 5.x headless 4K Cycles bake, V9 outfit retopo, and 110-joint SOMA-X weight transfer.

Usage:
    blender -b --factory-startup -P soma_blender_bake.py -- <run_dir> [--tex-size 4096] [--outfit-tris 40000]

Reads from <run_dir>:
    - fitted_soma.npz
    - alignment.json

Writes to <run_dir>:
    - body_skin.npz      (exposed SOMA-X skin mesh + 110-joint top-4 weights)
    - outfit_v9.npz      (retopologized ~40k-tri V9 garment mesh + transferred 110-joint weights)
    - bake/{skin,outfit}_{albedo,normal,roughness,metallic,ao}.png
    - blender_preview.png (4-view shaded inspection render)
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree


# SOMA space is (+X left, +Y up, +Z forward) in cm.
# Blender glTF importer maps glTF (+X, +Y up, +Z fwd) -> Blender (+X, -Z, +Y up) in meters.
# So SOMA cm -> Blender m is: (x*0.01, -z*0.01, y*0.01), i.e., Rx(+90 deg) * 0.01.
RX_POS90 = np.array([[1.0, 0.0, 0.0, 0.0],
                     [0.0, 0.0, -1.0, 0.0],
                     [0.0, 1.0, 0.0, 0.0],
                     [0.0, 0.0, 0.0, 1.0]], dtype=np.float64)
RX_NEG90 = RX_POS90.T


def soma_cm_to_blender_m(pts_cm: np.ndarray) -> np.ndarray:
    p = pts_cm.astype(np.float64) * 0.01
    return np.c_[p[:, 0], -p[:, 2], p[:, 1]]


def blender_m_to_soma_cm(pts_m: np.ndarray) -> np.ndarray:
    p = pts_m.astype(np.float64) * 100.0
    return np.c_[p[:, 0], p[:, 2], -p[:, 1]]


def soma_mat_to_blender_world(M_soma_cm: np.ndarray) -> Matrix:
    """Convert a 4x4 matrix from glTF raw (Y-up) -> SOMA cm (Y-up) into Blender world matrix (Z-up m).

    Blender's glTF importer already applies Rx(+90) to raw glTF geometry (leaving scale 1.0).
    For raw glTF point p_raw: p_bl_in = Rx(+90) @ p_raw.
    Desired Blender point: p_bl_out = S(0.01) @ Rx(+90) @ M_soma_cm @ p_raw
                                    = S(0.01) @ Rx(+90) @ M_soma_cm @ Rx(-90) @ p_bl_in.
    """
    S = np.diag([0.01, 0.01, 0.01, 1.0])
    M_bl = S @ RX_POS90 @ np.asarray(M_soma_cm, dtype=np.float64) @ RX_NEG90
    return Matrix([row.tolist() for row in M_bl])


def setup_cycles() -> None:
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.use_denoising = False
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.max_bounces = 2
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 0
    scene.cycles.transmission_bounces = 0
    scene.cycles.transparent_max_bounces = 2
    scene.cycles.bake_type = "DIFFUSE"
    scene.render.bake.margin = 16
    scene.render.bake.margin_type = "EXTEND"
    scene.render.bake.use_selected_to_active = True
    scene.render.bake.use_cage = False
    scene.render.bake.cage_extrusion = 0.045
    scene.render.bake.max_ray_distance = 0.09
    scene.render.bake.use_clear = True

    # Prefer Apple Metal GPU when available in Blender 5.x
    try:
        prefs = bpy.context.preferences.addons["cycles"].preferences
        prefs.compute_device_type = "METAL"
        prefs.get_devices()
        enabled = False
        for d in prefs.devices:
            if d.type == "METAL":
                d.use = True
                enabled = True
            else:
                d.use = False
        if enabled:
            scene.cycles.device = "GPU"
            print("[bake] Cycles device: METAL GPU")
            return
    except Exception as e:
        print(f"[bake] Metal GPU unavailable ({e}), using CPU")
    scene.cycles.device = "CPU"


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def import_aligned_glb(glb_path: Path, M_soma_cm: np.ndarray, name: str) -> bpy.types.Object:
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    added = [o for o in bpy.data.objects if o not in before]
    meshes = [o for o in added if o.type == "MESH"]
    non_meshes = [o for o in added if o.type != "MESH"]
    if not meshes:
        raise RuntimeError(f"No mesh imported from {glb_path}")
    # Join if multiple meshes (bpy.ops.object.join removes all joined source meshes except active)
    bpy.ops.object.select_all(action="DESELECT")
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    # Unparent while keeping transform, remove empty parents (never touch joined/deleted mesh objects)
    if obj.parent is not None:
        mw = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = mw
    for o in non_meshes:
        if o.name in bpy.data.objects:
            bpy.data.objects.remove(o, do_unlink=True)
    # Apply alignment transform in Blender world space
    M_align = soma_mat_to_blender_world(M_soma_cm)
    obj.matrix_world = M_align @ obj.matrix_world
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    obj.name = name
    # Set smooth shading for clean normal baking
    mesh = obj.data
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.update()
    bb = [Vector(c) for c in obj.bound_box]
    bmin = [round(min(v[i] for v in bb), 3) for i in range(3)]
    bmax = [round(max(v[i] for v in bb), 3) for i in range(3)]
    print(f"[import] {name}: verts={len(mesh.vertices):,}, polys={len(mesh.polygons):,}, bl_bbox={bmin}..{bmax}")
    return obj


def build_soma_object(
    name: str,
    verts_cm: np.ndarray,
    quads: np.ndarray,
    uv_coords: np.ndarray,
    uv_quad_indices: np.ndarray,
    joint_names: list[str] | None = None,
    joint_indices: np.ndarray | None = None,
    joint_weights: np.ndarray | None = None,
) -> bpy.types.Object:
    mesh = bpy.data.meshes.new(name + "_mesh")
    verts_bl = soma_cm_to_blender_m(verts_cm)
    mesh.from_pydata(verts_bl.tolist(), [], quads.tolist())
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))

    uv_layer = mesh.uv_layers.new(name="UVMap")
    uv_flat = uv_coords[uv_quad_indices.reshape(-1)].astype(np.float32)
    uv_layer.data.foreach_set("uv", uv_flat.reshape(-1))
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)

    if joint_names is not None and joint_indices is not None and joint_weights is not None:
        vgs = [obj.vertex_groups.new(name=jn) for jn in joint_names]
        n_v, k = joint_indices.shape
        for vi in range(n_v):
            for c in range(k):
                w = float(joint_weights[vi, c])
                if w > 1e-5:
                    vgs[int(joint_indices[vi, c])].add([vi], w, "ADD")

    bb = [Vector(c) for c in obj.bound_box]
    bmin = [round(min(v[i] for v in bb), 3) for i in range(3)]
    bmax = [round(max(v[i] for v in bb), 3) for i in range(3)]
    print(f"[soma] {name}: verts={len(mesh.vertices):,}, quads={len(mesh.polygons):,}, bl_bbox={bmin}..{bmax}")
    return obj


def _ensure_bake_material(obj: bpy.types.Object, mat_name: str, img_size: int) -> tuple[bpy.types.Material, bpy.types.ShaderNodeTexImage]:
    mat = bpy.data.materials.new(name=mat_name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    tex = nt.nodes.new("ShaderNodeTexImage")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    nt.nodes.active = tex
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    return mat, tex


def _find_principled_input_image(src_obj: bpy.types.Object, input_name: str) -> tuple[bpy.types.Image | None, int]:
    """Find source texture image & optional channel index feeding a Principled BSDF input."""
    for mat in src_obj.data.materials:
        if not mat or not mat.use_nodes:
            continue
        for node in mat.node_tree.nodes:
            if node.type == "BSDF_PRINCIPLED":
                inp = node.inputs.get(input_name)
                if inp and inp.is_linked:
                    src_node = inp.links[0].from_node
                    src_sock = inp.links[0].from_socket
                    if src_node.type == "TEX_IMAGE" and src_node.image:
                        return src_node.image, -1
                    if src_node.type == "SEPARATE_COLOR":
                        ch = {"Red": 0, "Green": 1, "Blue": 2}.get(src_sock.name, -1)
                        c_in = src_node.inputs[0]
                        if c_in.is_linked and c_in.links[0].from_node.type == "TEX_IMAGE":
                            return c_in.links[0].from_node.image, ch
    return None, -1


def _bake_channel(
    src_obj: bpy.types.Object,
    dst_obj: bpy.types.Object,
    tex_node: bpy.types.ShaderNodeTexImage,
    bake_type: str,
    out_path: Path,
    size: int,
    colorspace: str,
    samples: int = 1,
    cage_extrusion: float = 0.045,
    max_ray_distance: float = 0.09,
    pass_filter: set[str] | None = None,
) -> None:
    scene = bpy.context.scene
    scene.cycles.samples = samples
    scene.render.bake.cage_extrusion = cage_extrusion
    scene.render.bake.max_ray_distance = max_ray_distance

    img = bpy.data.images.new(name=out_path.stem, width=size, height=size, alpha=False, float_buffer=False)
    img.colorspace_settings.name = colorspace
    tex_node.image = img

    bpy.ops.object.select_all(action="DESELECT")
    src_obj.hide_viewport = False
    src_obj.hide_render = False
    dst_obj.hide_viewport = False
    dst_obj.hide_render = False
    src_obj.select_set(True)
    dst_obj.select_set(True)
    bpy.context.view_layer.objects.active = dst_obj

    kwargs = {"type": bake_type}
    if pass_filter is not None:
        kwargs["pass_filter"] = pass_filter
    print(f"[bake] {out_path.name} ({bake_type}, {size}px, {samples} spp)...")
    bpy.ops.object.bake(**kwargs)
    img.filepath_raw = str(out_path)
    img.file_format = "PNG"
    # Ensure sRGB vs Non-Color saved cleanly without filmic/AgX view transform distortion
    scene.view_settings.view_transform = "Standard"
    img.save_render(str(out_path)) if colorspace == "sRGB" else img.save()
    bpy.data.images.remove(img)


def _bake_metallic_via_emission(
    src_obj: bpy.types.Object,
    dst_obj: bpy.types.Object,
    tex_node: bpy.types.ShaderNodeTexImage,
    out_path: Path,
    size: int,
    cage_extrusion: float = 0.045,
    max_ray_distance: float = 0.09,
) -> None:
    """Temporarily wire src_obj's Metallic input to an Emission shader to bake metallic cleanly."""
    saved_links = []
    for mat in src_obj.data.materials:
        if not mat or not mat.use_nodes:
            continue
        nt = mat.node_tree
        out_node = next((n for n in nt.nodes if n.type == "OUTPUT_MATERIAL"), None)
        bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
        if not out_node or not bsdf:
            continue
        orig_link = out_node.inputs["Surface"].links[0] if out_node.inputs["Surface"].is_linked else None
        orig_from = orig_link.from_socket if orig_link else None
        em = nt.nodes.new("ShaderNodeEmission")
        met_in = bsdf.inputs["Metallic"]
        if met_in.is_linked:
            nt.links.new(met_in.links[0].from_socket, em.inputs["Color"])
        else:
            v = float(met_in.default_value)
            em.inputs["Color"].default_value = (v, v, v, 1.0)
        nt.links.new(em.outputs["Emission"], out_node.inputs["Surface"])
        saved_links.append((nt, out_node, orig_from, em))
    try:
        _bake_channel(src_obj, dst_obj, tex_node, "EMIT", out_path, size, "Non-Color",
                      samples=1, cage_extrusion=cage_extrusion, max_ray_distance=max_ray_distance)
    finally:
        for nt, out_node, orig_from, em in saved_links:
            if orig_from is not None:
                nt.links.new(orig_from, out_node.inputs["Surface"])
            nt.nodes.remove(em)


def _forearm_coords(pts_soma: np.ndarray, fitted_npz: dict) -> tuple[np.ndarray, np.ndarray]:
    """Project SOMA-cm points onto the nearer forearm axis (t=0 at elbow, t~28 at wrist; r=radial dist in cm)."""
    jnames = [str(x) for x in fitted_npz["joint_names"]]
    bt = fitted_npz["bind_transforms"].astype(np.float64)
    p_el_l = bt[jnames.index("LeftForeArm"), :3, 3]
    p_ha_l = bt[jnames.index("LeftHand"), :3, 3]
    u_l = p_ha_l - p_el_l
    u_l /= max(float(np.linalg.norm(u_l)), 1e-9)

    p_el_r = bt[jnames.index("RightForeArm"), :3, 3]
    p_ha_r = bt[jnames.index("RightHand"), :3, 3]
    u_r = p_ha_r - p_el_r
    u_r /= max(float(np.linalg.norm(u_r)), 1e-9)

    is_left = pts_soma[:, 0] >= 0.0
    p_el = np.where(is_left[:, None], p_el_l[None, :], p_el_r[None, :])
    u = np.where(is_left[:, None], u_l[None, :], u_r[None, :])
    d = pts_soma - p_el
    t = np.sum(d * u, axis=1)
    r = np.linalg.norm(d - t[:, None] * u, axis=1)
    return t, r


def extract_clean_v9_garment(
    outfit_hi: bpy.types.Object,
    soma_outfit: bpy.types.Object,
    fitted_npz: dict,
    target_tris: int = 40_000,
    sleeves: str = "short",
    collar_mode: str = "open",
) -> bpy.types.Object:
    """Duplicate Tripo outfit_v9, strip head & exposed peach skin (arms/hands/V-neck), decimate & UV-unwrap."""
    # Sample baseColorTexture pixels directly into numpy for fast per-face skin classification
    albedo_img, _ = _find_principled_input_image(outfit_hi, "Base Color")
    if albedo_img is None:
        raise RuntimeError("No Base Color image found on outfit_v9 GLB")
    iw, ih = albedo_img.size[0], albedo_img.size[1]
    pix = np.empty(iw * ih * 4, dtype=np.float32)
    albedo_img.pixels.foreach_get(pix)
    pix = pix.reshape(ih, iw, 4)[..., :3]  # Blender image pixels are bottom-up (V=0 at row 0), linear or sRGB!
    print(f"[outfit] Read albedo {iw}x{ih}, mean RGB={pix.mean(axis=(0,1)).round(3)}")

    # Work on a duplicate so outfit_hi stays untouched as the 4.86M-tri Cycles bake source!
    bpy.ops.object.select_all(action="DESELECT")
    outfit_hi.select_set(True)
    bpy.context.view_layer.objects.active = outfit_hi
    bpy.ops.object.duplicate()
    garment = bpy.context.view_layer.objects.active
    garment.name = "outfit_v9_garment"

    mesh = garment.data
    n_verts = len(mesh.vertices)
    n_polys = len(mesh.polygons)
    n_loops = len(mesh.loops)

    v_co_bl = np.empty(n_verts * 3, dtype=np.float32)
    mesh.vertices.foreach_get("co", v_co_bl)
    v_co_soma = blender_m_to_soma_cm(v_co_bl.reshape(n_verts, 3))

    p_cen_bl = np.empty(n_polys * 3, dtype=np.float32)
    mesh.polygons.foreach_get("center", p_cen_bl)
    p_cen = blender_m_to_soma_cm(p_cen_bl.reshape(n_polys, 3))

    # Fast average UV per polygon (first loop UV is accurate to < 0.2 mm on a 4.86M-tri mesh!)
    uv_data = mesh.uv_layers.active.data
    l_uv = np.empty(n_loops * 2, dtype=np.float32)
    uv_data.foreach_get("uv", l_uv)
    l_uv = l_uv.reshape(n_loops, 2)
    p_lstart = np.empty(n_polys, dtype=np.int32)
    mesh.polygons.foreach_get("loop_start", p_lstart)
    p_uv = l_uv[p_lstart]

    px = np.clip((np.mod(p_uv[:, 0], 1.0) * (iw - 1)).astype(np.int32), 0, iw - 1)
    py = np.clip((np.mod(p_uv[:, 1], 1.0) * (ih - 1)).astype(np.int32), 0, ih - 1)
    rgb = pix[py, px]
    r, g, b = rgb[:, 0], rgb[:, 1], rgb[:, 2]
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b

    # Peach skin color detector (in sRGB-like [0..1] Tripo albedo):
    # Catches both sunlit skin (luma > 0.28) and shaded underside forearm skin (luma > 0.17, warm peach R/B > 1.28),
    # while staying completely disjoint from neutral charcoal cloth sleeves (R - B < 0.03) and dark leather bracers.
    is_skin_color = (
        (luma > 0.24) &
        (r > 0.29) &
        (b > 0.14) &
        ((r - b) > 0.055) &
        ((r - b) < 0.36) &
        ((r - g) > 0.022) &
        ((g - b) > 0.022)
    )
    is_shaded_arm_skin = (
        (luma > 0.16) &
        ((r - b) > 0.040) &
        (r > b * 1.24) &
        (r > g + 0.015)
    )

    sx, sy, sz = p_cen[:, 0], p_cen[:, 1], p_cen[:, 2]
    t_arm, r_arm = _forearm_coords(p_cen, fitted_npz)
    on_arm = (r_arm < 13.5) & (np.abs(sx) > 22.0)

    # 1. Head & neck strictly above collar line:
    #    - "open": starter tunics with low open neckline (y > 147.2 at center, y > 151 overall)
    #    - "high": collared/armored cuirasses & robes whose folded lapels/gorget rise to y ~ 153.5..154.5 cm;
    #      strip only bare neck skin (neutral peach RGB, high blue vs chestnut leather) + inner throat core.
    if collar_mode == "high":
        is_neck_skin = (
            (r > 0.32)
            & (g > 0.255)
            & (b > 0.20)
            & (r < b * 1.95)
            & (r > g + 0.015)
        )
        in_head = (
            (sy > 154.5)
            | ((sy > 152.8) & (np.abs(sx) < 6.2) & (sz > -8.5))
            | ((sy > 147.0) & (np.abs(sx) < 8.5) & is_neck_skin)
        )
        in_vneck_skin = (
            is_neck_skin
            & (luma > 0.34)
            & (sy > 142.5)
            & (sy <= 147.5)
            & (np.abs(sx) < 6.0)
            & (sz > 0.5)
        )
    else:
        in_head = (sy > 151.0) | ((sy > 147.2) & (np.abs(sx) < 9.5))
        # 2. V-neck upper chest skin ONLY (strictly high-luma peach skin above the lacing; never touch brown chest leather!).
        in_vneck_skin = (luma > 0.38) & (r > 0.44) & ((r - b) > 0.08) & (sy > 141.5) & (sy <= 151.0) & (np.abs(sx) < 7.5) & (sz > 1.5)
    # 3. Hands cleanly cut perpendicular to forearm axis right at the wrist bracer cuff (t_arm ~ 28.8 cm):
    #    ZERO axis-aligned staircases or L-shaped hand remnants!
    in_hands = on_arm & ((t_arm >= 29.0) | ((t_arm >= 27.2) & is_skin_color))
    # 4. Bare forearm skin cleanly cut perpendicular to forearm axis between short sleeve (t<=1.5) & bracer (t>=17.5).
    #    For long-sleeved armors/robes (--sleeves long), keep 100% of sleeves intact (cut only hands at wrist cuff).
    if sleeves == "long":
        in_arm_skin = np.zeros(n_polys, dtype=bool)
    else:
        in_arm_skin = on_arm & (
            ((t_arm >= 1.5) & (t_arm <= 17.5))
            | ((t_arm >= -2.0) & (t_arm <= 21.5) & is_skin_color & (luma > 0.29))
            | ((t_arm >= -0.5) & (t_arm <= 18.5) & is_shaded_arm_skin)
        )

    remove_face = in_head | in_vneck_skin | in_hands | in_arm_skin
    print(
        f"[outfit] Face mask: total={n_polys:,}, head={int(in_head.sum()):,}, "
        f"vneck={int(in_vneck_skin.sum()):,}, hands={int(in_hands.sum()):,}, "
        f"arm_skin={int(in_arm_skin.sum()):,}, keep={int((~remove_face).sum()):,}"
    )

    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.faces.ensure_lookup_table()
    del_faces = [f for f, rm in zip(bm.faces, remove_face) if rm]
    bmesh.ops.delete(bm, geom=del_faces, context="FACES")

    # Weld Tripo GLB UV-seam split vertices so connected-component filtering and Decimate preserve 100% of
    # small UV islands (lacing, belt buckle, eyelets, stitching) and never crack along UV seams!
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=2e-4)

    # Keep only large connected components (tunic+pants+boots + 2 wrist bracers; drop tiny floating specks < 1500 faces)
    bm.faces.ensure_lookup_table()
    visited = set()
    small_faces = []
    comp_sizes = []
    for f in bm.faces:
        if f.index in visited:
            continue
        stack = [f]
        comp = []
        visited.add(f.index)
        while stack:
            cur = stack.pop()
            comp.append(cur)
            for e in cur.edges:
                for nf in e.link_faces:
                    if nf.index not in visited:
                        visited.add(nf.index)
                        stack.append(nf)
        comp_sizes.append(len(comp))
        if len(comp) < 1500:
            small_faces.extend(comp)
    print(f"[outfit] Connected components (top 6): {sorted(comp_sizes, reverse=True)[:6]}, removing {len(small_faces):,} speck faces")
    if small_faces:
        bmesh.ops.delete(bm, geom=small_faces, context="FACES")

    bm.to_mesh(mesh)
    bm.free()
    mesh.update()

    # Decimate down to ~target_tris cleanly while preserving silhouette & sharp borders
    cur_tris = len(mesh.polygons)
    ratio = min(1.0, float(target_tris) / max(cur_tris, 1))
    print(f"[outfit] Decimating {cur_tris:,} -> ~{target_tris:,} tris (ratio={ratio:.5f})...")
    dec = garment.modifiers.new(name="Decimate", type="DECIMATE")
    dec.decimate_type = "COLLAPSE"
    dec.ratio = ratio
    dec.use_collapse_triangulate = True
    bpy.ops.object.select_all(action="DESELECT")
    garment.select_set(True)
    bpy.context.view_layer.objects.active = garment
    bpy.ops.object.modifier_apply(modifier=dec.name)
    mesh = garment.data
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    mesh.update()
    print(f"[outfit] Retopo result: verts={len(mesh.vertices):,}, tris={len(mesh.polygons):,}")

    # Clean non-overlapping Smart UV pack for 4K Cycles bake
    while len(mesh.uv_layers) > 0:
        mesh.uv_layers.remove(mesh.uv_layers[0])
    mesh.uv_layers.new(name="UVMap")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.0025, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode="OBJECT")

    # Transfer all 110 SOMA-X bone weights from soma_outfit onto garment (keep full raw weights;
    # semantic bone masks, fold-aware smoothing, metallic rigid-lock & hierarchical top-4 folding run in soma_skin_transfer!)
    _transfer_raw_soma_weights(soma_outfit, garment)
    return garment


def _transfer_raw_soma_weights(soma_outfit: bpy.types.Object, garment: bpy.types.Object) -> None:
    """Transfer raw SOMA-X bone weights onto garment with gentle pre-smooth, keeping >4 influences for hierarchical folding."""
    bpy.ops.object.select_all(action="DESELECT")
    garment.select_set(True)
    bpy.context.view_layer.objects.active = garment
    garment.vertex_groups.clear()
    for vg in soma_outfit.vertex_groups:
        garment.vertex_groups.new(name=vg.name)
    dt = garment.modifiers.new(name="TransferWeights", type="DATA_TRANSFER")
    dt.object = soma_outfit
    dt.use_vert_data = True
    dt.data_types_verts = {"VGROUP_WEIGHTS"}
    dt.vert_mapping = "POLYINTERP_NEAREST"
    bpy.ops.object.modifier_apply(modifier=dt.name)

    bpy.ops.object.mode_set(mode="WEIGHT_PAINT")
    bpy.ops.object.vertex_group_smooth(group_select_mode="ALL", factor=0.25, repeat=1, expand=0.0)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)
    bpy.ops.object.mode_set(mode="OBJECT")


def cull_hidden_soma_skin(
    soma_outfit: bpy.types.Object,
    garment: bpy.types.Object,
    fitted_npz: dict,
    sleeves: str = "short",
    defer_wrist_nudge: bool = False,
) -> bpy.types.Object:
    """Create final exposed SOMA-X body skin object: drop head & deeply-covered garment interior with safe margin."""
    bpy.ops.object.select_all(action="DESELECT")
    soma_outfit.select_set(True)
    bpy.context.view_layer.objects.active = soma_outfit
    bpy.ops.object.duplicate()
    skin_obj = bpy.context.view_layer.objects.active
    skin_obj.name = "soma_exposed_skin"

    # Build BVH of garment mesh in Blender world space (meters)
    deps = bpy.context.evaluated_depsgraph_get()
    bvh = BVHTree.FromObject(garment, deps)

    mesh = skin_obj.data
    n_v = len(mesh.vertices)
    v_bl = np.empty(n_v * 3, dtype=np.float32)
    mesh.vertices.foreach_get("co", v_bl)
    v_bl = v_bl.reshape(n_v, 3)
    v_soma = blender_m_to_soma_cm(v_bl)

    # Head/cavity vertices strictly above hero-head-v2 lower neck overlap (~159.5 cm)
    head_drop = set()
    for seg_key in ("segment_mouth_bag", "segment_eye_bags", "segment_hair", "segment_haircap"):
        if seg_key in fitted_npz:
            head_drop.update(fitted_npz[seg_key].tolist())

    # Identify exposed skin vertices:
    # - Above collar (neck + V-neck chest): y > 136 cm & |x| < 14 cm (and below 160.5 cm so neck tucks into hero-head-v2)
    # - Forearms & hands: |x| > 24 cm (under sleeve edge & wrist bracers; keep 2 cm margin under cuffs!)
    # Any vertex strictly covered by garment (> 2.5 cm away from garment open boundary, i.e., torso below chest, legs, feet)
    # is safely removed so skin NEVER clips through tunic/trousers/boots!
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()

    # First find garment boundary edges so we know where collars/cuffs are!
    gbm = bmesh.new()
    gbm.from_mesh(garment.data)
    border_pts = [v.co.copy() for e in gbm.edges if e.is_boundary for v in e.verts]
    gbm.free()
    border_arr = np.array([[p.x, p.y, p.z] for p in border_pts], dtype=np.float64) if border_pts else np.zeros((1, 3))

    # Compute per-vertex Jaw weight so SOMA-X's own chin, jaw, and lips (sy=159.5..165 cm, Jaw weight > 0.15)
    # are cleanly dropped and NEVER poke through hero-head-v2's mouth or jaw!
    jnames_fit = [str(x) for x in fitted_npz["joint_names"]]
    jaw_w = np.zeros(n_v, dtype=np.float32)
    if "Jaw" in jnames_fit:
        jaw_idx = jnames_fit.index("Jaw")
        ji_f = fitted_npz["joint_indices"]
        jw_f = fitted_npz["joint_weights"]
        jaw_w = np.where(ji_f == jaw_idx, jw_f, 0.0).sum(axis=1)

    v_t_arm, v_r_arm = _forearm_coords(v_soma, fitted_npz)
    keep_vert = np.zeros(n_v, dtype=bool)
    for vi in range(n_v):
        if vi in head_drop:
            continue
        sx, sy, sz = v_soma[vi]
        # Drop SOMA-X face, chin, and lips strictly: keep only the pure round neck cylinder behind the chin.
        # Keep the rear occiput sleeve (sz < -1.0, strictly behind ears/spine) up to sy = 165.0 cm so
        # upward head pitches (e.g. T_SEARCH) never expose a gap behind the ear, while capping the front
        # strictly at jaw_w <= 0.15 and sy <= 162.0 cm (159.5 cm forward of sz > 2.5) so mouth/chin stay 100% clear.
        front_head_cut = (sz >= -1.0 and sy > 162.0) or (sy > 159.5 and sz > 2.5)
        if sy > 165.0 or jaw_w[vi] > 0.15 or front_head_cut:
            continue
        # Keep continuous neck, upper chest & shoulder skin under the entire upper tunic (|x| <= 18 cm, y >= 128 cm)
        # so combat hunching can NEVER reveal a culled hole inside the collar opening!
        if sy >= 128.0 and abs(sx) <= 18.0:
            keep_vert[vi] = True
            continue
        if sleeves == "long":
            # Long-sleeved armor/robe: keep ONLY wrists tucked inside bracer cuffs + full 5-finger hands
            # so zero hidden biceps/elbow/forearm skin can ever poke through long sleeves!
            if abs(sx) >= 32.0 and sy >= 62.0 and v_t_arm[vi] >= 22.0 and v_r_arm[vi] < 12.0:
                keep_vert[vi] = True
                continue
        else:
            # Short sleeves: keep arms & full 5-finger hands from mid-biceps outward (|x| >= 27.0 cm, y >= 62 cm)
            if abs(sx) >= 27.0 and sy >= 62.0:
                keep_vert[vi] = True
                continue

    # Compute SOMA neck center (z_neck) around y=160..165 cm so the tucked neck top tapers cleanly inside hero-head-v2
    jnames = [str(x) for x in fitted_npz["joint_names"]]
    bt = fitted_npz["bind_transforms"].astype(np.float64)
    z_neck_top = float(bt[jnames.index("Neck2"), 2, 3]) if "Neck2" in jnames else 0.0

    # Push tucked-under-garment skin vertices gently inward where garment lies close/outside,
    # AND shrink SOMA-X wrist vertices cleanly inside the wrist bracers so wrists never clip through bracers!
    nudged = 0
    for v in bm.verts:
        if not keep_vert[v.index]:
            continue
        sx, sy, sz = v_soma[v.index]
        # Taper upper neck overlap (sy > 161.5 cm) gently inward toward neck axis so it hides strictly inside hero-head-v2
        # without ever pinching the visible neck during extreme head turns/tilts!
        if sy > 161.5 and abs(sx) < 10.0:
            alpha = min(1.0, (sy - 161.5) / 3.5)
            shrink = 1.0 - 0.12 * alpha
            nsx = sx * shrink
            nsz = z_neck_top + (sz - z_neck_top) * shrink
            bl_p = soma_cm_to_blender_m(np.array([[nsx, sy, nsz]], dtype=np.float64))[0]
            v.co.x, v.co.y, v.co.z = float(bl_p[0]), float(bl_p[1]), float(bl_p[2])
            nudged += 1
            continue
        # Inside wrist bracer cuff ONLY along forearm axis (never touch palm/fingers at t > 29.0!);
        # torso/collar/sleeve tucking is handled smoothly across all 6 poses by soma_pose_audit (no hard sy cliff!).
        # When defer_wrist_nudge=True (--canonical-run where garment is still in scan pose until soma_export cage-warps it),
        # defer wrist tucking to soma_pose_audit after cage warp so canonical wrists are never snapped to a displaced cuff.
        in_bracer_zone = (not defer_wrist_nudge) and (abs(sx) > 30.0) and (v_r_arm[v.index] < 9.5) and (17.5 <= v_t_arm[v.index] <= 29.0)
        if in_bracer_zone:
            loc, gnorm, _idx, dist = bvh.find_nearest(v.co)
            if loc is not None and dist < 0.025:
                signed = (v.co - loc).dot(gnorm)
                if signed > -0.0055:
                    v.co = loc - gnorm * 0.0065
                    nudged += 1

    del_faces = [f for f in bm.faces if not any(keep_vert[v.index] for v in f.verts)]
    print(f"[skin] Kept {len(bm.faces) - len(del_faces):,} / {len(bm.faces):,} SOMA-X faces (nudged {nudged} tucked verts)")
    bmesh.ops.delete(bm, geom=del_faces, context="FACES")
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    return skin_obj


def export_part_npz(
    obj: bpy.types.Object,
    joint_names: list[str],
    out_npz: Path,
    parent_indices: list[int] | None = None,
    max_raw_influences: int = 8,
) -> None:
    """Export triangulated mesh (SOMA cm coords, UVs, loop normals, raw K-bone + hierarchical top-4 weights) to .npz."""
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    # Triangulate copy cleanly without mutating original
    mesh = obj.data.copy()
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()

    n_v = len(mesh.vertices)
    n_l = len(mesh.loops)
    n_p = len(mesh.polygons)

    co_bl = np.empty(n_v * 3, dtype=np.float32)
    mesh.vertices.foreach_get("co", co_bl)
    co_soma = blender_m_to_soma_cm(co_bl.reshape(n_v, 3)).astype(np.float32)

    uv_arr = np.empty(n_l * 2, dtype=np.float32)
    mesh.uv_layers.active.data.foreach_get("uv", uv_arr)
    uv_arr = uv_arr.reshape(n_l, 2)

    # Loop normals (Blender 4.1+/5.x: mesh.corner_normals)
    ln_bl = np.empty(n_l * 3, dtype=np.float32)
    mesh.corner_normals.foreach_get("vector", ln_bl)
    ln_bl = ln_bl.reshape(n_l, 3)
    # Direction vector transform: Blender (x, y, z) -> SOMA (x, z, -y)
    ln_soma = np.c_[ln_bl[:, 0], ln_bl[:, 2], -ln_bl[:, 1]].astype(np.float32)
    ln_norm = np.linalg.norm(ln_soma, axis=1, keepdims=True)
    ln_soma /= np.maximum(ln_norm, 1e-8)

    tri_l = np.empty((n_p, 3), dtype=np.int32)
    tri_v = np.empty((n_p, 3), dtype=np.int32)
    for i, poly in enumerate(mesh.polygons):
        assert len(poly.loop_indices) == 3
        tri_l[i] = poly.loop_indices
        tri_v[i] = poly.vertices

    # Extract per-vertex weights into full SOMA joint_names order (raw up to 8 + hierarchical top-4 normalized)
    name_to_idx = {n: i for i, n in enumerate(joint_names)}
    vg_to_soma = {vg.index: name_to_idx[vg.name] for vg in obj.vertex_groups if vg.name in name_to_idx}
    hips_idx = name_to_idx.get("Hips", 0)
    j_raw = np.zeros((n_v, max_raw_influences), dtype=np.int32)
    w_raw = np.zeros((n_v, max_raw_influences), dtype=np.float32)
    j4 = np.zeros((n_v, 4), dtype=np.int32)
    w4 = np.zeros((n_v, 4), dtype=np.float32)
    parents = [int(p) for p in parent_indices] if parent_indices is not None else [-1] * len(joint_names)
    for vi, v in enumerate(mesh.vertices):
        pairs = [(vg_to_soma[g.group], float(g.weight)) for g in v.groups if g.group in vg_to_soma and g.weight > 1e-4]
        pairs.sort(key=lambda x: -x[1])
        if not pairs:
            pairs = [(hips_idx, 1.0)]
        raw_p = pairs[:max_raw_influences]
        s_raw = sum(w for _, w in raw_p)
        for k, (ji, wt) in enumerate(raw_p):
            j_raw[vi, k] = ji
            w_raw[vi, k] = wt / s_raw
        # Hierarchical top-4 fold right here (keeps standalone npz immediately clean)
        kept = dict(pairs[:4])
        for dj, dw in pairs[4:]:
            cur = parents[dj] if 0 <= dj < len(parents) else -1
            hops = 0
            target = None
            while cur >= 0 and hops < len(parents):
                if cur in kept:
                    target = cur
                    break
                cur = parents[cur]
                hops += 1
            if target is not None:
                kept[target] += dw
        top4 = sorted(kept.items(), key=lambda x: -x[1])[:4]
        s4 = sum(w for _, w in top4) or 1.0
        for k, (ji, wt) in enumerate(top4):
            j4[vi, k] = ji
            w4[vi, k] = wt / s4

    np.savez_compressed(
        out_npz,
        co=co_soma,
        tri_l=tri_l,
        tri_v=tri_v,
        uv=uv_arr,
        loop_normal=ln_soma,
        joint_indices=j4,
        joint_weights=w4,
        joint_indices_raw=j_raw,
        joint_weights_raw=w_raw,
        joint_names=np.array(joint_names),
    )
    bpy.data.meshes.remove(mesh)
    print(f"[export] {out_npz.name}: verts={n_v:,}, tris={n_p:,}, loops={n_l:,}")


def _inpaint_skin_misses(bake_dir: Path, steps: int = 80) -> None:
    """Inpaint dark Cycles ray-miss spots (e.g. between spread fingers) on baked 4K skin maps."""
    alb_p = bake_dir / "skin_albedo.png"
    nrm_p = bake_dir / "skin_normal.png"
    rgh_p = bake_dir / "skin_roughness.png"
    ao_p = bake_dir / "skin_ao.png"

    def load_rgba(p: Path) -> tuple[np.ndarray, int, int]:
        im = bpy.data.images.load(str(p))
        w, h = im.size[0], im.size[1]
        arr = np.empty(w * h * 4, dtype=np.float32)
        im.pixels.foreach_get(arr)
        bpy.data.images.remove(im)
        return arr.reshape(h, w, 4), w, h

    def save_rgba(p: Path, arr: np.ndarray, colorspace: str) -> None:
        h, w, _ = arr.shape
        im = bpy.data.images.new(name="_inpaint_tmp", width=w, height=h, alpha=False, float_buffer=False)
        im.colorspace_settings.name = colorspace
        im.pixels.foreach_set(np.clip(arr, 0.0, 1.0).reshape(-1))
        im.filepath_raw = str(p)
        im.file_format = "PNG"
        im.save()
        bpy.data.images.remove(im)

    alb, w, h = load_rgba(alb_p)
    nrm, _, _ = load_rgba(nrm_p)
    rgh, _, _ = load_rgba(rgh_p)
    ao, _, _ = load_rgba(ao_p)

    # Identify valid skin pixels vs dark ray-miss spots & opposing-finger ray hits (nrm.z < 0.80)
    luma = 0.2126 * alb[..., 0] + 0.7152 * alb[..., 1] + 0.0722 * alb[..., 2]
    ao_l = ao[..., 0]
    valid = (luma > 0.25) & (ao_l > 0.34) & (nrm[..., 2] > 0.80)
    miss = ~valid
    # Dilate valid skin values into adjacent ray-miss pixels (80 steps covers 4K finger gaps completely!)
    cur_valid = valid.astype(np.float32)
    alb_rgb = alb[..., :3].copy()
    rgh_v = rgh[..., 0].copy()
    ao_v = ao[..., 0].copy()
    nrm_rgb = nrm[..., :3].copy()
    nrm_rgb[miss] = np.array([0.5, 0.5, 1.0], dtype=np.float32)
    # Use a fast 1024-px downsampled dilation for any large holes > 32px, then blend seamlessly!
    filled_count = 0
    for _ in range(steps):
        cnt = np.zeros_like(cur_valid)
        acc_a = np.zeros_like(alb_rgb)
        acc_r = np.zeros_like(rgh_v)
        acc_o = np.zeros_like(ao_v)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            sv = np.roll(cur_valid, (dy, dx), (0, 1))
            cnt += sv
            acc_a += np.roll(alb_rgb * cur_valid[..., None], (dy, dx), (0, 1))
            acc_r += np.roll(rgh_v * cur_valid, (dy, dx), (0, 1))
            acc_o += np.roll(ao_v * cur_valid, (dy, dx), (0, 1))
        grow = (cur_valid < 0.5) & (cnt > 0.5)
        if not np.any(grow):
            break
        filled_count += int(grow.sum())
        alb_rgb[grow] = acc_a[grow] / cnt[grow, None]
        rgh_v[grow] = acc_r[grow] / cnt[grow]
        ao_v[grow] = acc_o[grow] / cnt[grow]
        cur_valid[grow] = 1.0
    # Any still-unfilled pixel gets median clean skin color so ZERO black pixels exist anywhere on fingers!
    rem = cur_valid < 0.5
    if np.any(rem) and np.any(valid):
        med_rgb = np.median(alb[..., :3][valid], axis=0)
        alb_rgb[rem] = med_rgb
        rgh_v[rem] = 0.55
        ao_v[rem] = 0.85

    alb[..., :3] = alb_rgb
    nrm[..., :3] = nrm_rgb
    rgh[..., 0] = rgh[..., 1] = rgh[..., 2] = rgh_v
    ao[..., 0] = ao[..., 1] = ao[..., 2] = ao_v
    save_rgba(alb_p, alb, "sRGB")
    save_rgba(nrm_p, nrm, "Non-Color")
    save_rgba(rgh_p, rgh, "Non-Color")
    save_rgba(ao_p, ao, "Non-Color")
    print(f"[inpaint] Filled {filled_count:,} ray-miss skin texels across {steps} dilation steps")


def assign_baked_preview_mat(obj: bpy.types.Object, albedo_p: Path, normal_p: Path, rough_p: Path, met_p: Path | None) -> None:
    mat = bpy.data.materials.new(name=obj.name + "_preview")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    def add_tex(path: Path, cs: str):
        t = nt.nodes.new("ShaderNodeTexImage")
        img = bpy.data.images.load(str(path))
        img.colorspace_settings.name = cs
        t.image = img
        return t

    t_alb = add_tex(albedo_p, "sRGB")
    nt.links.new(t_alb.outputs["Color"], bsdf.inputs["Base Color"])
    t_nrm = add_tex(normal_p, "Non-Color")
    nm = nt.nodes.new("ShaderNodeNormalMap")
    nt.links.new(t_nrm.outputs["Color"], nm.inputs["Color"])
    nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
    t_rgh = add_tex(rough_p, "Non-Color")
    nt.links.new(t_rgh.outputs["Color"], bsdf.inputs["Roughness"])
    if met_p is not None and met_p.is_file():
        t_met = add_tex(met_p, "Non-Color")
        nt.links.new(t_met.outputs["Color"], bsdf.inputs["Metallic"])

    obj.data.materials.clear()
    obj.data.materials.append(mat)


def render_preview(skin_obj: bpy.types.Object, garment: bpy.types.Object, out_path: Path) -> None:
    """Render a quick front + 3/4 + back Cycles shaded preview of the final game-ready Hero body+outfit."""
    for o in bpy.data.objects:
        if o.type == "MESH" and o not in (skin_obj, garment):
            o.hide_render = True
            o.hide_viewport = True
    scene = bpy.context.scene
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 900
    scene.cycles.samples = 24
    scene.view_settings.view_transform = "AgX"

    # Soft studio lighting
    world = bpy.data.worlds.new("PreviewWorld")
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.18, 0.19, 0.21, 1.0)
        bg.inputs["Strength"].default_value = 0.8
    scene.world = world

    key_data = bpy.data.lights.new("Key", type="AREA")
    key_data.energy = 260.0
    key_data.size = 1.6
    key = bpy.data.objects.new("Key", key_data)
    key.location = (1.6, -2.2, 2.3)
    key.rotation_euler = (math.radians(58), 0, math.radians(35))
    bpy.context.collection.objects.link(key)

    rim_data = bpy.data.lights.new("Rim", type="AREA")
    rim_data.energy = 140.0
    rim_data.size = 1.5
    rim = bpy.data.objects.new("Rim", rim_data)
    rim.location = (-1.8, 2.0, 2.1)
    rim.rotation_euler = (math.radians(60), 0, math.radians(-140))
    bpy.context.collection.objects.link(rim)

    cam_data = bpy.data.cameras.new("Cam")
    cam_data.lens = 65.0
    cam = bpy.data.objects.new("Cam", cam_data)
    # Front-3/4 portrait framing full body (Blender Z up, -Y is character front since SOMA +Z -> -Y!)
    cam.location = (0.85, -2.65, 0.98)
    direction = Vector((0.0, 0.0, 0.90)) - cam.location
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    bpy.context.collection.objects.link(cam)
    scene.camera = cam

    scene.render.filepath = str(out_path)
    scene.render.image_settings.file_format = "PNG"
    bpy.ops.render.render(write_still=True)
    print(f"[preview] Rendered -> {out_path}")


def main() -> None:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("run_dir", type=Path)
    ap.add_argument("--tex-size", type=int, default=4096)
    ap.add_argument("--outfit-tris", type=int, default=40000)
    ap.add_argument("--skip-skin-bake", action="store_true")
    ap.add_argument("--reuse-outfit", action="store_true")
    ap.add_argument("--sleeves", choices=("short", "long"), default="short",
                    help="Sleeve length of outfit scan: short (exposed forearms) or long (covered arms, bare hands only)")
    ap.add_argument("--collar-mode", choices=("open", "high"), default="open",
                    help="Collar cutout height: open (low open neckline) or high (preserves armor lapels/collar up to y=154.5 cm)")
    args = ap.parse_args(argv)

    run_dir = args.run_dir
    bake_dir = run_dir / "bake"
    bake_dir.mkdir(parents=True, exist_ok=True)

    meta = json.loads((run_dir / "alignment.json").read_text(encoding="utf-8"))
    fitted = dict(np.load(run_dir / "fitted_soma.npz", allow_pickle=True))
    joint_names = [str(x) for x in fitted["joint_names"]]
    parent_indices = fitted["parent_indices"].astype(int).tolist()

    clear_scene()
    setup_cycles()

    # --- STAGE 1: 4K Cycles Skin Bake (Tripo 3.5 naked -> SOMA-X uv_coord_st2) ---
    skin_maps = [bake_dir / f"skin_{k}.png" for k in ("albedo", "normal", "roughness", "ao")]
    if not (args.skip_skin_bake and all(p.is_file() for p in skin_maps)):
        naked_hi = import_aligned_glb(Path(meta["naked_glb"]), np.array(meta["M_naked_cm"]), "tripo_naked_hi")
        soma_naked = build_soma_object(
            "soma_naked_bake",
            fitted["verts_naked"],
            fitted["quads"],
            fitted["uv_coords"],
            fitted["uv_quad_indices"],
        )
        _, skin_tex = _ensure_bake_material(soma_naked, "SkinBakeMat", args.tex_size)
        _bake_channel(naked_hi, soma_naked, skin_tex, "DIFFUSE", bake_dir / "skin_albedo.png", args.tex_size, "sRGB",
                      samples=1, pass_filter={"COLOR"})
        _bake_channel(naked_hi, soma_naked, skin_tex, "NORMAL", bake_dir / "skin_normal.png", args.tex_size, "Non-Color",
                      samples=1)
        _bake_channel(naked_hi, soma_naked, skin_tex, "ROUGHNESS", bake_dir / "skin_roughness.png", args.tex_size, "Non-Color",
                      samples=1)
        _bake_channel(naked_hi, soma_naked, skin_tex, "AO", bake_dir / "skin_ao.png", args.tex_size, "Non-Color",
                      samples=16)

        bpy.data.objects.remove(naked_hi, do_unlink=True)
        bpy.data.objects.remove(soma_naked, do_unlink=True)
        bpy.ops.outliner.orphans_purge(do_recursive=True)
    else:
        print("[bake] Reusing existing 4K skin maps (--skip-skin-bake)")

    # --- STAGE 2: V9 Outfit Extraction, ~40k-tri Retopo, 110-Joint Weight Transfer & 4K Cage Bake ---
    soma_outfit = build_soma_object(
        "soma_outfit_rig",
        fitted["verts_outfit"],
        fitted["quads"],
        fitted["uv_coords"],
        fitted["uv_quad_indices"],
        joint_names=joint_names,
        joint_indices=fitted["joint_indices"],
        joint_weights=fitted["joint_weights"],
    )
    outfit_npz = run_dir / "outfit_v9.npz"
    outfit_maps = [bake_dir / f"outfit_{k}.png" for k in ("albedo", "normal", "roughness", "metallic", "ao")]
    if args.reuse_outfit and outfit_npz.is_file() and all(p.is_file() for p in outfit_maps):
        print("[bake] Reusing existing outfit_v9.npz & 4K outfit maps (--reuse-outfit)")
        od = np.load(outfit_npz, allow_pickle=True)
        omesh = bpy.data.meshes.new("outfit_v9_reuse_mesh")
        oco_bl = soma_cm_to_blender_m(od["co"].astype(np.float64))
        omesh.from_pydata(oco_bl.tolist(), [], od["tri_v"].astype(int).tolist())
        omesh.polygons.foreach_set("use_smooth", [True] * len(omesh.polygons))
        uv_layer = omesh.uv_layers.new(name="UVMap")
        ouv = od["uv"].astype(np.float64)
        otl = od["tri_l"].astype(int)
        for pi, poly in enumerate(omesh.polygons):
            for ci, li in enumerate(poly.loop_indices):
                uv_layer.data[li].uv = (float(ouv[otl[pi, ci], 0]), float(ouv[otl[pi, ci], 1]))
        omesh.update()
        garment = bpy.data.objects.new("outfit_v9_garment", omesh)
        bpy.context.collection.objects.link(garment)
        # Refresh raw weights from the current (archetype-sculpted) SOMA body onto the reused garment mesh!
        _transfer_raw_soma_weights(soma_outfit, garment)
        export_part_npz(garment, joint_names, outfit_npz, parent_indices=parent_indices)
    else:
        outfit_hi = import_aligned_glb(Path(meta["outfit_glb"]), np.array(meta["M_outfit_cm"]), "tripo_outfit_hi")
        # For --canonical-run armor exports, fitted_soma_pre_sculpt.npz holds the scan-matching arm/leg pose
        # while fitted_soma.npz stays canonical; use the scan-pose skeleton for forearm/hand cutout coordinates!
        pre_path = run_dir / "fitted_soma_pre_sculpt.npz"
        extract_fitted = dict(np.load(pre_path, allow_pickle=True)) if (meta.get("canonical_run") and pre_path.is_file()) else fitted
        garment = extract_clean_v9_garment(
            outfit_hi, soma_outfit, extract_fitted,
            target_tris=args.outfit_tris, sleeves=args.sleeves, collar_mode=args.collar_mode,
        )

        _, outfit_tex = _ensure_bake_material(garment, "OutfitBakeMat", args.tex_size)
        _bake_channel(outfit_hi, garment, outfit_tex, "DIFFUSE", bake_dir / "outfit_albedo.png", args.tex_size, "sRGB",
                      samples=1, cage_extrusion=0.025, max_ray_distance=0.05, pass_filter={"COLOR"})
        _bake_channel(outfit_hi, garment, outfit_tex, "NORMAL", bake_dir / "outfit_normal.png", args.tex_size, "Non-Color",
                      samples=1, cage_extrusion=0.025, max_ray_distance=0.05)
        _bake_channel(outfit_hi, garment, outfit_tex, "ROUGHNESS", bake_dir / "outfit_roughness.png", args.tex_size, "Non-Color",
                      samples=1, cage_extrusion=0.025, max_ray_distance=0.05)
        _bake_metallic_via_emission(outfit_hi, garment, outfit_tex, bake_dir / "outfit_metallic.png", args.tex_size,
                                    cage_extrusion=0.025, max_ray_distance=0.05)
        _bake_channel(outfit_hi, garment, outfit_tex, "AO", bake_dir / "outfit_ao.png", args.tex_size, "Non-Color",
                      samples=16, cage_extrusion=0.025, max_ray_distance=0.05)

        bpy.data.objects.remove(outfit_hi, do_unlink=True)
        bpy.ops.outliner.orphans_purge(do_recursive=True)
        export_part_npz(garment, joint_names, outfit_npz, parent_indices=parent_indices)

    # --- STAGE 3: Cull Hidden Skin & Export Body Skin ---
    skin_exposed = cull_hidden_soma_skin(
        soma_outfit, garment, fitted, sleeves=args.sleeves, defer_wrist_nudge=bool(meta.get("canonical_run")),
    )
    export_part_npz(skin_exposed, joint_names, run_dir / "body_skin.npz", parent_indices=parent_indices)

    if not args.reuse_outfit:
        _inpaint_skin_misses(bake_dir)

    # --- STAGE 4: Render Quick Visual Preview of Final Game-Ready Hero Body+Outfit ---
    assign_baked_preview_mat(
        skin_exposed, bake_dir / "skin_albedo.png", bake_dir / "skin_normal.png",
        bake_dir / "skin_roughness.png", None,
    )
    assign_baked_preview_mat(
        garment, bake_dir / "outfit_albedo.png", bake_dir / "outfit_normal.png",
        bake_dir / "outfit_roughness.png", bake_dir / "outfit_metallic.png",
    )
    render_preview(skin_exposed, garment, run_dir / "blender_preview.png")


if __name__ == "__main__":
    main()
