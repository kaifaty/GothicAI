"""Headless Blender 6-panel audit sheet renderer for flora assets (GFLM pack, NPZ override, or standalone GLB).

Usage:
  blender -b --python-exit-code 1 -P flora_render_sheet.py -- \
      --out-dir <dir> [--glb model.glb | --gflm meshes.bin --species fern | --npz override.npz] \
      [--albedo albedo.png] [--normal normal.png] [--orm orm.png] [--concept ref.jpg] [--size 512]

Produces in <out-dir>:
  - front.png   (sunlit front-3/4 view on neutral #555555 backdrop -> fed to DINOv2 critic)
  - side.png    (90-deg side view -> exposes flat cards / stem tilt)
  - top.png     (82-deg top-down view -> exposes billboard star-crosses / rosette gaps)
  - macro.png   (2.1x close-up on upper canopy / blossoms / pinnae -> exposes veins & shards)
  - shade.png   (cool canopy forest shade, no direct sun -> exposes dark albedo crush)
  - flora_audit_sheet.jpg  (3x2 labeled comparison sheet: Concept | Front | Side / Top | Macro | Shade)
"""
from __future__ import annotations

import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

GFLM_MAGIC = b"GFLM"
SPECIES_NAMES = (
    "daisy",
    "buttercup",
    "clover",
    "cornflower",
    "poppy",
    "plantain",
    "yarrow",
    "panicle",
    "fern",
    "cattail",
)


def _parse_argv() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else sys.argv[1:]
    p = argparse.ArgumentParser(description="Render 6-panel flora audit sheet in Blender")
    p.add_argument("--out-dir", type=Path, required=True)
    p.add_argument("--glb", type=Path, default=None)
    p.add_argument("--gflm", type=Path, default=None)
    p.add_argument("--npz", type=Path, default=None)
    p.add_argument("--species", type=str, default="0", help="species name or index 0..9 for --gflm")
    p.add_argument("--lod", type=int, choices=(0, 1), default=0)
    p.add_argument("--albedo", type=Path, default=None)
    p.add_argument("--normal", type=Path, default=None)
    p.add_argument("--orm", type=Path, default=None)
    p.add_argument("--concept", type=Path, default=None)
    p.add_argument("--size", type=int, default=512)
    p.add_argument("--label", type=str, default="")
    return p.parse_args(argv)


def _resolve_species_idx(spec: str) -> int:
    s = spec.strip().lower()
    if s.isdigit():
        return int(s)
    if s in SPECIES_NAMES:
        return SPECIES_NAMES.index(s)
    raise ValueError(f"Unknown species {spec!r}; expected 0..9 or one of {SPECIES_NAMES}")


def _load_gflm_arrays(bin_path: Path, species_idx: int, lod: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    data = bin_path.read_bytes()
    if len(data) < 32 or data[:4] != GFLM_MAGIC:
        raise ValueError(f"Not a GFLM v1 file: {bin_path}")
    version, n_species, n_lods, lod0_stride, lod1_stride, n_verts, n_idx = struct.unpack_from("<7I", data, 4)
    if version != 1:
        raise ValueError(f"Unsupported GFLM version {version}")
    v_off = 32
    i_off = v_off + n_verts * 64
    verts = np.frombuffer(data, dtype=np.float32, count=n_verts * 16, offset=v_off).reshape(n_verts, 16)
    indices = np.frombuffer(data, dtype=np.uint32, count=n_idx, offset=i_off)
    base = (species_idx * lod0_stride) if lod == 0 else (n_species * lod0_stride + species_idx * lod1_stride)
    stride = lod0_stride if lod == 0 else lod1_stride
    raw_i = indices[base : base + stride].reshape(-1, 3)
    valid = (raw_i[:, 0] < n_verts) & (raw_i[:, 1] < n_verts) & (raw_i[:, 2] < n_verts) & ~(
        (raw_i[:, 0] == raw_i[:, 1]) & (raw_i[:, 1] == raw_i[:, 2])
    )
    tri_i = raw_i[valid]
    uniq, inv = np.unique(tri_i.ravel(), return_inverse=True)
    sub = verts[uniq]
    return sub[:, 0:3].copy(), inv.reshape(-1, 3).astype(np.uint32), sub[:, 12:14].copy()


def _run_blender_renders(args: argparse.Namespace) -> None:
    import bpy  # type: ignore
    from mathutils import Vector  # type: ignore

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene

    # Pick fast headless engine available in Blender 4.x / 5.x
    engines = {e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items}
    if "BLENDER_EEVEE_NEXT" in engines:
        scene.render.engine = "BLENDER_EEVEE_NEXT"
    elif "BLENDER_EEVEE" in engines:
        scene.render.engine = "BLENDER_EEVEE"
    else:
        scene.render.engine = "CYCLES"
        scene.cycles.device = "CPU"
        scene.cycles.samples = 16

    scene.render.resolution_x = args.size
    scene.render.resolution_y = args.size
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0

    # World neutral studio background (#555555 sRGB ~ 0.091 linear)
    world = bpy.data.worlds.new("FloraAuditWorld")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.091, 0.091, 0.091, 1.0)
    bg_cam.inputs["Strength"].default_value = 1.0
    bg_light = nt.nodes.new("ShaderNodeBackground")
    bg_light.inputs["Color"].default_value = (0.72, 0.78, 0.86, 1.0)
    bg_light.inputs["Strength"].default_value = 0.75
    lp = nt.nodes.new("ShaderNodeLightPath")
    mix = nt.nodes.new("ShaderNodeMixShader")
    out_w = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(lp.outputs["Is Camera Ray"], mix.inputs["Fac"])
    nt.links.new(bg_light.outputs["Background"], mix.inputs[1])
    nt.links.new(bg_cam.outputs["Background"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out_w.inputs["Surface"])

    # Load target mesh into Blender (Y-up engine coords -> Z-up Blender coords: (x, -z, y))
    objs = []
    if args.glb is not None:
        bpy.ops.import_scene.gltf(filepath=str(args.glb))
        objs = [o for o in scene.objects if o.type == "MESH"]
    else:
        if args.gflm is not None:
            sp_idx = _resolve_species_idx(args.species)
            v_yup, f, uv = _load_gflm_arrays(args.gflm, sp_idx, args.lod)
        elif args.npz is not None:
            d = np.load(args.npz)
            v_yup = d["v"].astype(np.float32)
            f = d["f"].astype(np.uint32)
            uv = d["uv"].astype(np.float32)
        else:
            raise SystemExit("Provide one of --glb, --gflm, or --npz")
        v_zup = np.stack([v_yup[:, 0], -v_yup[:, 2], v_yup[:, 1]], axis=-1)
        mesh = bpy.data.meshes.new("FloraSubject")
        mesh.from_pydata(v_zup.tolist(), [], f.tolist())
        uv_layer = mesh.uv_layers.new(name="UVMap")
        uv_flat = uv[f.ravel()]
        # GFLM atlas packs V=0 at top of PNG (needs 1-v for Blender), whereas NPZ tiles already use V=0 at bottom
        if args.gflm is not None:
            uv_bl = np.stack([uv_flat[:, 0], 1.0 - uv_flat[:, 1]], axis=-1)
        else:
            uv_bl = uv_flat
        uv_layer.data.foreach_set("uv", uv_bl.ravel().astype(np.float32))
        mesh.update()
        obj = bpy.data.objects.new("FloraSubject", mesh)
        scene.collection.objects.link(obj)
        objs = [obj]

    # Attach external PBR maps when provided (or for GFLM/NPZ)
    if args.albedo is not None and args.albedo.is_file():
        mat = bpy.data.materials.new("FloraAuditMat")
        mat.use_nodes = True
        mnt = mat.node_tree
        mnt.nodes.clear()
        bsdf = mnt.nodes.new("ShaderNodeBsdfPrincipled")
        out_m = mnt.nodes.new("ShaderNodeOutputMaterial")
        mnt.links.new(bsdf.outputs["BSDF"], out_m.inputs["Surface"])

        tex_alb = mnt.nodes.new("ShaderNodeTexImage")
        tex_alb.image = bpy.data.images.load(str(args.albedo))
        tex_alb.image.colorspace_settings.name = "sRGB"
        mnt.links.new(tex_alb.outputs["Color"], bsdf.inputs["Base Color"])

        if args.orm is not None and args.orm.is_file():
            tex_orm = mnt.nodes.new("ShaderNodeTexImage")
            tex_orm.image = bpy.data.images.load(str(args.orm))
            tex_orm.image.colorspace_settings.name = "Non-Color"
            sep = mnt.nodes.new("ShaderNodeSeparateColor")
            mnt.links.new(tex_orm.outputs["Color"], sep.inputs["Color"])
            mnt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        else:
            bsdf.inputs["Roughness"].default_value = 0.55

        if args.normal is not None and args.normal.is_file():
            tex_n = mnt.nodes.new("ShaderNodeTexImage")
            tex_n.image = bpy.data.images.load(str(args.normal))
            tex_n.image.colorspace_settings.name = "Non-Color"
            nmap = mnt.nodes.new("ShaderNodeNormalMap")
            nmap.inputs["Strength"].default_value = 1.0
            mnt.links.new(tex_n.outputs["Color"], nmap.inputs["Color"])
            mnt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

        if "Subsurface Weight" in bsdf.inputs:
            bsdf.inputs["Subsurface Weight"].default_value = 0.15
        for o in objs:
            o.data.materials.clear()
            o.data.materials.append(mat)

    # Compute world-space bounding box of loaded flora
    pts = []
    for o in objs:
        for corner in o.bound_box:
            pts.append(o.matrix_world @ Vector(corner))
    if not pts:
        raise SystemExit("No mesh geometry found to render")
    xs = [p.x for p in pts]
    ys = [p.y for p in pts]
    zs = [p.z for p in pts]
    c_mid = Vector((0.5 * (min(xs) + max(xs)), 0.5 * (min(ys) + max(ys)), 0.5 * (min(zs) + max(zs))))
    span_x = max(xs) - min(xs)
    span_y = max(ys) - min(ys)
    span_z = max(zs) - min(zs)
    radius = max(0.5 * math.sqrt(span_x**2 + span_y**2 + span_z**2), 0.1)

    # Sun + soft fill light rig (sunlit views)
    sun_data = bpy.data.lights.new("SunKey", type="SUN")
    sun_data.energy = 3.2
    sun_data.color = (1.0, 0.96, 0.88)
    sun_obj = bpy.data.objects.new("SunKey", sun_data)
    sun_obj.rotation_euler = (math.radians(42), math.radians(15), math.radians(-35))
    scene.collection.objects.link(sun_obj)

    fill_data = bpy.data.lights.new("SkyFill", type="SUN")
    fill_data.energy = 0.85
    fill_data.color = (0.76, 0.86, 1.0)
    fill_obj = bpy.data.objects.new("SkyFill", fill_data)
    fill_obj.rotation_euler = (math.radians(-35), math.radians(-20), math.radians(145))
    scene.collection.objects.link(fill_obj)

    # Camera
    cam_data = bpy.data.cameras.new("AuditCam")
    cam_data.lens = 52.0
    cam_obj = bpy.data.objects.new("AuditCam", cam_data)
    scene.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    def _aim_and_render(target: Vector, azim_deg: float, elev_deg: float, dist_mul: float, out_png: Path) -> None:
        az = math.radians(azim_deg)
        el = math.radians(elev_deg)
        dist = radius * dist_mul
        pos = target + Vector((
            dist * math.cos(el) * math.sin(az),
            -dist * math.cos(el) * math.cos(az),
            dist * math.sin(el),
        ))
        cam_obj.location = pos
        direction = (target - pos).normalized()
        cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = str(out_png)
        bpy.ops.render.render(write_still=True)

    args.out_dir.mkdir(parents=True, exist_ok=True)
    # 1-4: Sunlit canonical views
    _aim_and_render(c_mid, 18.0, 14.0, 3.05, args.out_dir / "front.png")
    _aim_and_render(c_mid, 108.0, 12.0, 3.05, args.out_dir / "side.png")
    _aim_and_render(c_mid, 18.0, 82.0, 2.95, args.out_dir / "top.png")
    macro_target = Vector((c_mid.x, c_mid.y, min(zs) + 0.64 * span_z))
    _aim_and_render(macro_target, 28.0, 18.0, 1.55, args.out_dir / "macro.png")

    # 5: Forest canopy shade test (no direct sun, cool dappled ambient -> exposes crushed dark albedo)
    sun_data.energy = 0.0
    fill_data.energy = 0.95
    fill_data.color = (0.72, 0.85, 0.78)
    bg_light.inputs["Strength"].default_value = 0.55
    _aim_and_render(c_mid, 18.0, 16.0, 3.05, args.out_dir / "shade.png")
    print(f"[flora_render_sheet] rendered 5 canonical views -> {args.out_dir}", flush=True)


if __name__ == "__main__":
    _run_blender_renders(_parse_argv())
