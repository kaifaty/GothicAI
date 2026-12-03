#!/usr/bin/env python3
"""Simulate real 3D waterfall fluid dynamics in Blender Mantaflow FLIP and render
2-pass RGB 6-Way Lighting + view-space Normal frames for optical-flow flipbook atlases.

Usage:
    blender -b --factory-startup -P scripts/content/water/waterfall_flip_sim.py -- \
        OUT_DIR --preset surge|boil [--res 84] [--frames 124] [--start 41] [--size 256] [--samples 20] [--cpu]

6-Way RGB multiplexing (2 Cycles passes instead of 6 -> 3x faster):
  pos/pos_XXXX.exr : R = +X (right), G = +Y (top),    B = +Z (front), A = physical alpha
  neg/neg_XXXX.exr : R = -X (left),  G = -Y (bottom), B = -Z (back SSS), A = surface wetness/spec mask
  nrm/nrm_XXXX.exr : R = view normal X [0..1], G = view normal Y [0..1], B = view normal Z, A = alpha

See reports/render-features/2026-12-02-waterfalls/flip-6way-research.md.
"""
from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import bpy


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(description="Bake Blender Mantaflow FLIP 6-way waterfall frames")
    parser.add_argument("out", type=Path)
    parser.add_argument("--preset", choices=("surge", "boil"), required=True)
    parser.add_argument("--res", type=int, default=84, help="Mantaflow domain max resolution (mesh uses 2x upres)")
    parser.add_argument("--frames", type=int, default=124, help="Total sim frames @ 48 fps")
    parser.add_argument("--start", type=int, default=41, help="First frame to render (after steady-state warmup)")
    parser.add_argument("--size", type=int, default=256, help="Output square frame size in px")
    parser.add_argument("--samples", type=int, default=20, help="Cycles samples for 6-way lighting passes")
    parser.add_argument("--cpu", action="store_true", help="Force CPU Cycles instead of Metal/CUDA/OptiX")
    parser.add_argument("--skip-bake", action="store_true", help="Reuse existing Mantaflow cache in OUT/cache")
    return parser.parse_args(argv)


def configure_cycles(scene: bpy.types.Scene, size: int, samples: int, force_cpu: bool) -> None:
    r = scene.render
    r.engine = 'CYCLES'
    r.resolution_x = size
    r.resolution_y = size
    r.resolution_percentage = 100
    r.film_transparent = True
    r.image_settings.file_format = 'OPEN_EXR'
    r.image_settings.color_depth = '16'
    r.image_settings.color_mode = 'RGBA'
    r.image_settings.exr_codec = 'ZIP'
    scene.view_settings.view_transform = 'Raw'
    scene.view_settings.look = 'None'

    c = scene.cycles
    c.samples = samples
    c.use_adaptive_sampling = True
    c.adaptive_threshold = 0.03
    c.use_denoising = False
    c.max_bounces = 6
    c.diffuse_bounces = 3
    c.glossy_bounces = 2
    c.transmission_bounces = 4
    c.transparent_max_bounces = 6
    c.volume_bounces = 2

    if not force_cpu:
        prefs = bpy.context.preferences.addons['cycles'].preferences
        for dev_type in ('METAL', 'OPTIX', 'CUDA'):
            try:
                prefs.compute_device_type = dev_type
                prefs.get_devices()
                gpu_devs = [d for d in prefs.devices if d.type != 'CPU']
                if gpu_devs:
                    for d in prefs.devices:
                        d.use = (d.type != 'CPU')
                    c.device = 'GPU'
                    print(f"[flip_sim] Cycles GPU enabled: {dev_type} ({[d.name for d in gpu_devs]})", flush=True)
                    break
            except Exception:
                continue


def make_sixway_material(name: str, translucent_mix: float = 0.30, sss_scale: float = 0.14) -> bpy.types.Material:
    """Pure white achromatic scattering material so R/G/B directional lights stay 100% independent."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    nodes.clear()

    out = nodes.new('ShaderNodeOutputMaterial')
    mix = nodes.new('ShaderNodeMixShader')
    mix.inputs['Fac'].default_value = translucent_mix

    bsdf = nodes.new('ShaderNodeBsdfPrincipled')
    bsdf.inputs['Base Color'].default_value = (1.0, 1.0, 1.0, 1.0)
    bsdf.inputs['Roughness'].default_value = 0.55
    if 'Specular IOR Level' in bsdf.inputs:
        bsdf.inputs['Specular IOR Level'].default_value = 0.15
    if 'Subsurface Weight' in bsdf.inputs:
        bsdf.inputs['Subsurface Weight'].default_value = 0.85
    if 'Subsurface Scale' in bsdf.inputs:
        bsdf.inputs['Subsurface Scale'].default_value = sss_scale
    if 'Subsurface Radius' in bsdf.inputs:
        bsdf.inputs['Subsurface Radius'].default_value = (1.0, 1.0, 1.0)

    transl = nodes.new('ShaderNodeBsdfTranslucent')
    transl.inputs['Color'].default_value = (1.0, 1.0, 1.0, 1.0)

    links.new(bsdf.outputs['BSDF'], mix.inputs[1])
    links.new(transl.outputs['BSDF'], mix.inputs[2])
    links.new(mix.outputs['Shader'], out.inputs['Surface'])
    return mat


def make_view_normal_material(name: str) -> bpy.types.Material:
    """Encodes camera-facing tangent-space normal into RGB [0..1] (camera looks along +Y from -Y).
    Right = +X, Up = +Z, Front (towards camera) = -Y.
    """
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    nodes.clear()

    out = nodes.new('ShaderNodeOutputMaterial')
    em = nodes.new('ShaderNodeEmission')
    geom = nodes.new('ShaderNodeNewGeometry')
    sep = nodes.new('ShaderNodeSeparateXYZ')
    comb = nodes.new('ShaderNodeCombineXYZ')

    # Map world normal (Nx, Ny, Nz) -> camera-space (Right=Nx, Up=Nz, Front=-Ny), remapped to [0..1]
    def remap(src_socket, scale: float):
        mul = nodes.new('ShaderNodeMath')
        mul.operation = 'MULTIPLY_ADD'
        mul.inputs[1].default_value = scale
        mul.inputs[2].default_value = 0.5
        links.new(src_socket, mul.inputs[0])
        return mul.outputs['Value']

    links.new(geom.outputs['Normal'], sep.inputs['Vector'])
    links.new(remap(sep.outputs['X'],  0.5), comb.inputs['X'])  # +X = camera right
    links.new(remap(sep.outputs['Z'],  0.5), comb.inputs['Y'])  # +Z = camera up
    links.new(remap(sep.outputs['Y'], -0.5), comb.inputs['Z'])  # -Y = towards camera
    links.new(comb.outputs['Vector'], em.inputs['Color'])
    em.inputs['Strength'].default_value = 1.0
    links.new(em.outputs['Emission'], out.inputs['Surface'])
    return mat


def add_sun(name: str, direction_from: tuple[float, float, float], color: tuple[float, float, float],
            energy: float = 2.8, angle_deg: float = 32.0) -> bpy.types.Object:
    """Create a soft broad directional sun coming FROM direction_from toward origin."""
    ldata = bpy.data.lights.new(name, type='SUN')
    ldata.color = color
    ldata.energy = energy
    ldata.angle = math.radians(angle_deg)
    obj = bpy.data.objects.new(name, ldata)
    bpy.context.scene.collection.objects.link(obj)
    # Sun shines along local -Z, so point local +Z along direction_from.
    from mathutils import Vector
    vec = Vector(direction_from).normalized()
    obj.rotation_euler = vec.to_track_quat('Z', 'Y').to_euler()
    return obj


def build_surge_scene(out: Path, res: int, frames: int) -> tuple[bpy.types.Object, bpy.types.Object, list[bpy.types.Object]]:
    """Heavy falling waterfall surge breaking over hidden rock ledges into torn billows & spray."""
    # Domain: 1.8 x 1.8 x 2.8 m, open bottom so water streams freely without pooling.
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 1.4))
    domain = bpy.context.object
    domain.name = "Domain"
    domain.scale = (1.8, 1.8, 2.8)
    bpy.ops.object.transform_apply(scale=True)

    fluid = domain.modifiers.new("Fluid", 'FLUID')
    fluid.fluid_type = 'DOMAIN'
    ds = fluid.domain_settings
    ds.domain_type = 'LIQUID'
    ds.resolution_max = res
    ds.cache_type = 'ALL'
    ds.cache_directory = str(out / "cache")
    ds.cache_frame_start, ds.cache_frame_end = 1, frames
    ds.use_collision_border_bottom = False
    ds.use_collision_border_top = False
    ds.use_collision_border_front = False
    ds.use_collision_border_back = False
    ds.use_collision_border_left = False
    ds.use_collision_border_right = False
    ds.flip_ratio = 0.94
    ds.particle_max = 16
    ds.particle_min = 4
    ds.particle_band_width = 3.0
    ds.use_mesh = True
    ds.mesh_scale = 2
    ds.mesh_particle_radius = 1.65
    ds.mesh_smoothen_pos = 1
    ds.mesh_smoothen_neg = 1
    ds.use_spray_particles = True
    ds.use_foam_particles = True
    ds.sndparticle_sampling_wavecrest = 240
    ds.sndparticle_sampling_trappedair = 180
    ds.sndparticle_potential_min_wavecrest = 0.8
    ds.sndparticle_potential_max_wavecrest = 5.0
    ds.sndparticle_life_min = 0.35
    ds.sndparticle_life_max = 1.35

    # Pulsating multi-lobe crest inflow near top of domain (z = 2.48)
    inflow_specs = [
        ("InflowC", ( 0.00,  0.00, 2.48), (0.30, 0.22, 0.16), ( 0.0, -0.35, -2.6), 0.0),
        ("InflowL", (-0.28,  0.05, 2.44), (0.20, 0.18, 0.14), ( 0.25, -0.25, -2.2), 1.9),
        ("InflowR", ( 0.28, -0.04, 2.46), (0.20, 0.18, 0.14), (-0.20, -0.40, -2.4), 3.7),
    ]
    for name, loc, scl, vel, phase in inflow_specs:
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
        obj = bpy.context.object
        obj.name = name
        obj.scale = scl
        bpy.ops.object.transform_apply(scale=True)
        mod = obj.modifiers.new("Fluid", 'FLUID')
        mod.fluid_type = 'FLOW'
        fs = mod.flow_settings
        fs.flow_type = 'LIQUID'
        fs.flow_behavior = 'INFLOW'
        fs.use_initial_velocity = True
        fs.velocity_normal = 0.4
        # Keyframe pulsating discharge velocity so distinct heavy surges break off every ~0.35s!
        for f in range(1, frames + 1, 4):
            pulse = 0.70 + 0.55 * math.sin(f * 0.34 + phase) + 0.25 * math.cos(f * 0.71 - phase)
            fs.velocity_coord = (vel[0] * pulse, vel[1] * pulse, vel[2] * pulse)
            fs.keyframe_insert("velocity_coord", frame=f)
        obj.hide_render = True

    # Two hidden staggered rock-ledge effectors tear the falling sheet into organic 3D billows & spray!
    for idx, (loc, scl, rot) in enumerate((
        ((-0.14,  0.10, 2.02), (0.24, 0.22, 0.10), (0.22,  0.18, 0.3)),
        (( 0.18, -0.04, 1.62), (0.22, 0.20, 0.09), (0.18, -0.24, -0.4)),
    )):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
        rock = bpy.context.object
        rock.name = f"Ledge{idx}"
        rock.scale = scl
        rock.rotation_euler = rot
        bpy.ops.object.transform_apply(scale=True, rotation=True)
        eff = rock.modifiers.new("Fluid", 'FLUID')
        eff.fluid_type = 'EFFECTOR'
        eff.effector_settings.effector_type = 'COLLISION'
        eff.effector_settings.surface_distance = 0.02
        rock.hide_render = True

    # Subtle turbulence force field for natural aerodynamic tearing of droplets
    bpy.ops.object.effector_add(type='TURBULENCE', location=(0.0, 0.0, 1.2))
    turb = bpy.context.object
    turb.field.strength = 3.5
    turb.field.size = 0.38
    turb.field.flow = 0.4

    # Orthographic camera looking from -Y toward +Y centered on the billowing mid-fall zone
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = 1.68
    cam = bpy.data.objects.new("Cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = (0.0, -4.5, 1.12)
    cam.rotation_euler = (math.radians(90.0), 0.0, 0.0)
    bpy.context.scene.camera = cam

    # Instance objects for secondary spray & foam particles
    droplet_objs = attach_secondary_droplets(domain, spray_size=0.020, foam_size=0.026)
    return domain, cam, droplet_objs


def build_boil_scene(out: Path, res: int, frames: int) -> tuple[bpy.types.Object, bpy.types.Object, list[bpy.types.Object]]:
    """Violent plunge-pool boiling crown: high-energy jet impacting an uneven rock basin, erupting into
    sculpted whitewater billows & spray crown."""
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 0.95))
    domain = bpy.context.object
    domain.name = "Domain"
    domain.scale = (2.2, 2.2, 1.9)
    bpy.ops.object.transform_apply(scale=True)

    fluid = domain.modifiers.new("Fluid", 'FLUID')
    fluid.fluid_type = 'DOMAIN'
    ds = fluid.domain_settings
    ds.domain_type = 'LIQUID'
    ds.resolution_max = res
    ds.cache_type = 'ALL'
    ds.cache_directory = str(out / "cache")
    ds.cache_frame_start, ds.cache_frame_end = 1, frames
    ds.use_collision_border_bottom = True
    ds.use_collision_border_top = False
    ds.use_collision_border_front = False
    ds.use_collision_border_back = False
    ds.use_collision_border_left = False
    ds.use_collision_border_right = False
    ds.flip_ratio = 0.92
    ds.particle_max = 16
    ds.particle_min = 4
    ds.particle_band_width = 3.0
    ds.use_mesh = True
    ds.mesh_scale = 2
    ds.mesh_particle_radius = 1.70
    ds.mesh_smoothen_pos = 1
    ds.mesh_smoothen_neg = 1
    ds.use_spray_particles = True
    ds.use_foam_particles = True
    ds.sndparticle_sampling_wavecrest = 300
    ds.sndparticle_sampling_trappedair = 240
    ds.sndparticle_potential_min_wavecrest = 0.6
    ds.sndparticle_potential_max_wavecrest = 4.5
    ds.sndparticle_life_min = 0.30
    ds.sndparticle_life_max = 1.10

    # Hidden curved bowl deflector at the bottom so plunging water explodes upward & outward as a churning boil crown!
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=12, radius=0.45, location=(0.0, 0.0, 0.08))
    bump = bpy.context.object
    bump.name = "BowlDeflector"
    bump.scale = (1.35, 1.25, 0.48)
    bpy.ops.object.transform_apply(scale=True)
    eff = bump.modifiers.new("Fluid", 'FLUID')
    eff.fluid_type = 'EFFECTOR'
    eff.effector_settings.effector_type = 'COLLISION'
    eff.effector_settings.surface_distance = 0.02
    bump.hide_render = True

    # Two upward-and-outward pulsating boil jets erupting from the impact core (no awkward top pipe in frame!)
    jet_specs = [
        ("BoilCore",  ( 0.00,  0.00, 0.34), (0.34, 0.26, 0.14), ( 0.0, -0.25, 3.6), 0.0),
        ("BoilLeft",  (-0.30,  0.04, 0.30), (0.24, 0.22, 0.13), (-1.4, -0.35, 2.9), 2.1),
        ("BoilRight", ( 0.30, -0.03, 0.30), (0.24, 0.22, 0.13), ( 1.4, -0.25, 3.0), 4.0),
    ]
    for name, loc, scl, vel, phase in jet_specs:
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
        obj = bpy.context.object
        obj.name = name
        obj.scale = scl
        bpy.ops.object.transform_apply(scale=True)
        mod = obj.modifiers.new("Fluid", 'FLUID')
        mod.fluid_type = 'FLOW'
        fs = mod.flow_settings
        fs.flow_type = 'LIQUID'
        fs.flow_behavior = 'INFLOW'
        fs.use_initial_velocity = True
        fs.velocity_normal = 0.7
        for f in range(1, frames + 1, 4):
            pulse = 0.72 + 0.52 * math.sin(f * 0.38 + phase) + 0.22 * math.cos(f * 0.79 - phase)
            fs.velocity_coord = (vel[0] * pulse, vel[1] * pulse, vel[2] * pulse)
            fs.keyframe_insert("velocity_coord", frame=f)
        obj.hide_render = True

    bpy.ops.object.effector_add(type='TURBULENCE', location=(0.0, 0.0, 0.65))
    turb = bpy.context.object
    turb.field.strength = 4.5
    turb.field.size = 0.34
    turb.field.flow = 0.5

    cam_data = bpy.data.cameras.new("Cam")
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = 2.08
    cam = bpy.data.objects.new("Cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = (0.0, -4.8, 0.90)
    cam.rotation_euler = (math.radians(90.0), 0.0, 0.0)
    bpy.context.scene.camera = cam

    droplet_objs = attach_secondary_droplets(domain, spray_size=0.022, foam_size=0.028)
    return domain, cam, droplet_objs


def attach_secondary_droplets(domain: bpy.types.Object, spray_size: float, foam_size: float) -> list[bpy.types.Object]:
    """Attach instanced droplet/froth spheres to Mantaflow Spray & Foam particle systems."""
    droplet_objs: list[bpy.types.Object] = []
    for label, rad in (("SprayDrop", spray_size), ("FoamDrop", foam_size)):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=rad, location=(10.0, 10.0, -10.0))
        obj = bpy.context.object
        obj.name = label
        bpy.ops.object.shade_smooth()
        droplet_objs.append(obj)

    for ps in domain.particle_systems:
        st = ps.settings
        nm = ps.name.lower()
        if "spray" in nm:
            st.render_type = 'OBJECT'
            st.instance_object = droplet_objs[0]
            st.particle_size = 1.0
            st.size_random = 0.65
        elif "foam" in nm or "bubble" in nm:
            st.render_type = 'OBJECT'
            st.instance_object = droplet_objs[1]
            st.particle_size = 1.0
            st.size_random = 0.55
        else:
            # Hide main FLIP guide particles (the FLIP mesh represents the liquid body!)
            st.render_type = 'NONE'
    return droplet_objs


def set_material_all(objs: list[bpy.types.Object], mat: bpy.types.Material) -> None:
    for obj in objs:
        obj.data.materials.clear()
        obj.data.materials.append(mat)


def main() -> None:
    args = parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    for sub in ("pos", "neg", "nrm"):
        (out / sub).mkdir(parents=True, exist_ok=True)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = 48
    scene.frame_start = 1
    scene.frame_end = args.frames

    # Pure black world so only our directional 6-way RGB lights contribute
    world = bpy.data.worlds.new("Black")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.0, 0.0, 0.0, 1.0)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.0
    scene.world = world

    if args.preset == "surge":
        domain, cam, droplets = build_surge_scene(out, args.res, args.frames)
    else:
        domain, cam, droplets = build_boil_scene(out, args.res, args.frames)

    if not args.skip_bake:
        print(f"[flip_sim] Baking Mantaflow FLIP '{args.preset}' (res={args.res}, 2x mesh, {args.frames} frames)...", flush=True)
        bpy.context.view_layer.objects.active = domain
        domain.select_set(True)
        bpy.ops.fluid.bake_all()
        print("[flip_sim] Bake complete!", flush=True)

    # Re-bind secondary particle render objects after bake (Blender creates/updates Spray/Foam systems on bake!)
    for ps in domain.particle_systems:
        st = ps.settings
        nm = ps.name.lower()
        if "spray" in nm:
            st.render_type = 'OBJECT'
            st.instance_object = droplets[0]
            st.particle_size = 1.0
            st.size_random = 0.65
        elif "foam" in nm or "bubble" in nm:
            st.render_type = 'OBJECT'
            st.instance_object = droplets[1]
            st.particle_size = 1.0
            st.size_random = 0.55
        else:
            st.render_type = 'NONE'

    configure_cycles(scene, args.size, args.samples, args.cpu)

    mat_body = make_sixway_material("WaterSixWayBody", translucent_mix=0.28, sss_scale=0.14)
    mat_drop = make_sixway_material("WaterSixWayDrop", translucent_mix=0.45, sss_scale=0.06)
    mat_nrm  = make_view_normal_material("WaterViewNormal")

    # Build 6 directional RGB lights in camera frame (Cam looks from -Y toward +Y: Right=+X, Up=+Z, Front=-Y)
    pos_lights = [
        add_sun("Light_PosX", ( 1.0,  0.0,  0.0), (1.0, 0.0, 0.0), energy=3.0),  # R = Right (+X)
        add_sun("Light_PosY", ( 0.0,  0.0,  1.0), (0.0, 1.0, 0.0), energy=3.0),  # G = Top   (+Z world = +Y cam)
        add_sun("Light_PosZ", ( 0.0, -1.0,  0.0), (0.0, 0.0, 1.0), energy=3.0),  # B = Front (-Y world = +Z cam)
    ]
    neg_lights = [
        add_sun("Light_NegX", (-1.0,  0.0,  0.0), (1.0, 0.0, 0.0), energy=3.0),  # R = Left   (-X)
        add_sun("Light_NegY", ( 0.0,  0.0, -1.0), (0.0, 1.0, 0.0), energy=3.0),  # G = Bottom (-Z world = -Y cam)
        add_sun("Light_NegZ", ( 0.0,  1.0,  0.0), (0.0, 0.0, 1.0), energy=3.4),  # B = Back SSS (+Y world = -Z cam)
    ]

    def set_lights(pos_on: bool, neg_on: bool) -> None:
        for l in pos_lights:
            l.hide_render = not pos_on
        for l in neg_lights:
            l.hide_render = not neg_on

    render_frames = list(range(args.start, args.frames + 1))
    print(f"[flip_sim] Rendering {len(render_frames)} frames x 3 passes (pos, neg, nrm) at {args.size}x{args.size}...", flush=True)

    # Pass 1: +X, +Y, +Z + Alpha
    set_material_all([domain], mat_body)
    set_material_all(droplets, mat_drop)
    set_lights(True, False)
    scene.cycles.samples = args.samples
    for f in render_frames:
        scene.frame_set(f)
        scene.render.filepath = str(out / "pos" / f"frame_{f:04d}.exr")
        bpy.ops.render.render(write_still=True)

    # Pass 2: -X, -Y, -Z (back SSS)
    set_lights(False, True)
    for f in render_frames:
        scene.frame_set(f)
        scene.render.filepath = str(out / "neg" / f"frame_{f:04d}.exr")
        bpy.ops.render.render(write_still=True)

    # Pass 3: Fast camera-space Normal AOV (4 samples, pure emission)
    set_material_all([domain] + droplets, mat_nrm)
    set_lights(False, False)
    scene.cycles.samples = 4
    for f in render_frames:
        scene.frame_set(f)
        scene.render.filepath = str(out / "nrm" / f"frame_{f:04d}.exr")
        bpy.ops.render.render(write_still=True)

    print(f"[flip_sim] Done! Output in {out}", flush=True)


if __name__ == "__main__":
    main()
