#!/usr/bin/env python3
"""Blender 5.2.5 LTS + ST-FLIP + Cycles OptiX photorealistic waterfall asset pipeline.

Generates all 4 real path-traced waterfall textures from ST-FLIP and Cycles OptiX:
  1. wfall_albedo.dds     (1024x1024, DXT5 RGBA, vertically/horizontally seamless)
  2. wfall_normal.dds     (1024x1024, DXT5nm A=nx, G=ny, R=255, B=0, seamless)
  3. wfall_mist_fb.dds    (1024x1024, 8x8 @ 128x128, DXT5 RGBA, Principled Volume)
  4. wfall_splash_fb.dds  (1024x1024, 8x8 @ 128x128, DXT5 RGBA, ST-FLIP splash burst)

NEVER writes staging JSONs (materials.json, particles.d/*, vobs.d/*) or touches
~/.local/share/gothic-ai/content.

Usage on dev-ubuntu (Blender 5.2.5 LTS):
  ~/gothic-ai/st-flip/blender/blender -b --python scripts/content/water/stflip_cycles_render.py -- sim-sheet --out ~/gothic-ai/st-flip/sheet_sim
  ~/gothic-ai/st-flip/blender/blender -b --python scripts/content/water/stflip_cycles_render.py -- render-sheet --cache ~/gothic-ai/st-flip/sheet_sim/cache --out ~/gothic-ai/st-flip/cycles_out
  ~/gothic-ai/st-flip/blender/blender -b --python scripts/content/water/stflip_cycles_render.py -- render-mist --ww-cache ~/gothic-ai/st-flip/xardas_twin_v2/cache --out ~/gothic-ai/st-flip/cycles_out
  ~/gothic-ai/st-flip/blender/blender -b --python scripts/content/water/stflip_cycles_render.py -- sim-splash --out ~/gothic-ai/st-flip/splash_sim_v10
  ~/gothic-ai/st-flip/blender/blender -b --python scripts/content/water/stflip_cycles_render.py -- render-splash --cache ~/gothic-ai/st-flip/splash_sim_v10/cache --out ~/gothic-ai/st-flip/cycles_out

Usage locally on Mac (or dev-ubuntu with numpy + Pillow):
  uv run --no-project --with numpy --with Pillow python scripts/content/water/stflip_cycles_render.py pack-dds \
      --in ~/gothic-ai/st-flip/cycles_out --out ~/.local/share/gothic-ai/content-staging/xardas-waterfall
"""
from __future__ import annotations

import argparse
import contextlib
import json
import math
import re
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

import numpy as np


def _cap_cupy_vram(limit_gib: float = 3.5) -> None:
    """Cap CuPy GPU memory pool so ST-FLIP CUDA never exceeds the VRAM budget."""
    import os
    limit_bytes = int(limit_gib * (1024 ** 3))
    os.environ["CUPY_GPU_MEMORY_LIMIT"] = str(limit_bytes)
    try:
        import cupy
        cupy.get_default_memory_pool().set_limit(size=limit_bytes)
    except Exception:
        pass


@contextlib.contextmanager
def monitor_vram(label: str, max_delta_gib: float = 5.5):
    """Sample nvidia-smi memory.used in a clean daemon thread; assert delta <= max_delta_gib."""
    def _read_mib() -> int | None:
        try:
            out = subprocess.check_output(
                ["nvidia-smi", "--query-gpu=memory.used", "--format=csv,noheader,nounits"],
                text=True, stderr=subprocess.DEVNULL, timeout=2.0,
            ).strip().splitlines()[0]
            return int(out.strip())
        except Exception:
            return None

    baseline = _read_mib()
    samples: list[int] = [baseline] if baseline is not None else []
    stop = threading.Event()

    def _poll() -> None:
        while not stop.wait(0.4):
            val = _read_mib()
            if val is not None:
                samples.append(val)

    th = threading.Thread(target=_poll, daemon=True)
    th.start()
    try:
        yield
    finally:
        stop.set()
        th.join(timeout=1.5)
        if samples and baseline is not None:
            peak = max(samples)
            delta = max(0, peak - baseline)
            delta_gib = delta / 1024.0
            print(f"[vram:{label}] baseline={baseline} MiB, peak={peak} MiB, delta={delta} MiB ({delta_gib:.2f} GiB)")
            if delta_gib > max_delta_gib:
                raise RuntimeError(f"VRAM delta {delta_gib:.2f} GiB exceeded {max_delta_gib:.2f} GiB cap!")


# ---------------------------------------------------------------------------
# Safety & DDS Encoding Helpers
# ---------------------------------------------------------------------------

def check_staging_root(path: Path) -> Path:
    out = path.expanduser().resolve()
    live = (Path.home() / ".local/share/gothic-ai/content").resolve()
    if out.is_relative_to(live) or live.is_relative_to(out):
        raise ValueError(f"Refusing to write into live content root: {out}")
    return out


def _load_dds_tools():
    repo = Path(__file__).resolve().parents[3]
    sys.path.insert(0, str(repo / "character-tool" / "src"))
    from character_tool.body.dds import bc3, blocks, downsample, quantize
    return bc3, blocks, downsample, quantize


def write_dds_dxt5_rgba(path: Path, rgba: np.ndarray) -> None:
    """Write a smooth 4-channel RGBA DXT5 mip chain without cutout hardening."""
    bc3, blocks, downsample, quantize = _load_dds_tools()
    size = rgba.shape[0]
    if rgba.shape != (size, size, 4) or (size & (size - 1)) != 0:
        raise ValueError(f"Expected square power-of-two RGBA image, got {rgba.shape}")
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels]
    header += [0] * 11
    header += [32, 4, int.from_bytes(b"DXT5", "little"), 0, 0, 0, 0, 0]
    header += [0x401008, 0, 0, 0, 0]
    mip = np.clip(rgba, 0.0, 1.0).astype(np.float32)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(b"DDS " + struct.pack("<31I", *header))
        for level in range(levels):
            f.write(bc3(blocks(quantize(mip))).tobytes())
            if level + 1 < levels:
                mip = downsample(mip)


def encode_dxt5nm_rgba(normal_xyz: np.ndarray) -> np.ndarray:
    """Encode unit tangent-space normals (H, W, 3) into DXT5nm RGBA:
    A = nx * 0.5 + 0.5, G = ny * 0.5 + 0.5, R = 1.0 (255), B = 0.0 (0).
    Matches Jivat main.frag:478,1209 `vec2 xy = tex.ag * 2.0 - 1.0`.
    """
    n = normal_xyz.astype(np.float32, copy=False)
    norms = np.linalg.norm(n, axis=2, keepdims=True)
    n = n / np.maximum(norms, 1e-8)
    rgba = np.zeros((*n.shape[:2], 4), dtype=np.float32)
    rgba[:, :, 0] = 1.0  # R = 255
    rgba[:, :, 1] = np.clip(n[:, :, 1] * 0.5 + 0.5, 0.0, 1.0)  # G = ny
    rgba[:, :, 2] = 0.0  # B = 0
    rgba[:, :, 3] = np.clip(n[:, :, 0] * 0.5 + 0.5, 0.0, 1.0)  # A = nx
    return rgba


def write_dds_dxt5nm(path: Path, normal_xyz: np.ndarray) -> None:
    """Write a full DXT5nm mip chain (A=nx, G=ny, R=255, B=0) re-normalizing each mip."""
    bc3, blocks, downsample, quantize = _load_dds_tools()
    size = normal_xyz.shape[0]
    if normal_xyz.shape != (size, size, 3) or (size & (size - 1)) != 0:
        raise ValueError(f"Expected square power-of-two XYZ normal map, got {normal_xyz.shape}")
    levels = int(math.log2(size)) + 1
    header = [124, 0xA1007, size, size, (size // 4) ** 2 * 16, 0, levels]
    header += [0] * 11
    header += [32, 4, int.from_bytes(b"DXT5", "little"), 0, 0, 0, 0, 0]
    header += [0x401008, 0, 0, 0, 0]
    mip_n = normal_xyz.astype(np.float32, copy=True)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(b"DDS " + struct.pack("<31I", *header))
        for level in range(levels):
            encoded = encode_dxt5nm_rgba(mip_n)
            f.write(bc3(blocks(quantize(encoded))).tobytes())
            if level + 1 < levels:
                mip_n = downsample(mip_n)


def enforce_flipbook_cell_border_alpha_zero(atlas: np.ndarray, grid: int = 8,
                                            border_px: int = 2, feather_px: int = 5) -> np.ndarray:
    """Ensure every cell in an 8x8 flipbook has alpha == 0 on outer border_px pixels
    and a smooth inward feather so mipmaps/bilinear filtering never bleed across cells."""
    h, w, _ = atlas.shape
    cell_h = h // grid
    cell_w = w // grid
    yy, xx = np.mgrid[:cell_h, :cell_w].astype(np.float32)
    dx_edge = np.minimum(xx, (cell_w - 1) - xx)
    dy_edge = np.minimum(yy, (cell_h - 1) - yy)
    d_edge = np.minimum(dx_edge, dy_edge)
    t = np.clip((d_edge - float(border_px - 0.5)) / max(float(feather_px), 1.0), 0.0, 1.0)
    mask = (t * t * (3.0 - 2.0 * t)).astype(np.float32)
    mask[d_edge < float(border_px)] = 0.0

    out = atlas.copy()
    for r in range(grid):
        for c in range(grid):
            y0, y1 = r * cell_h, (r + 1) * cell_h
            x0, x1 = c * cell_w, (c + 1) * cell_w
            out[y0:y1, x0:x1, 3] *= mask
    return np.clip(out, 0.0, 1.0).astype(np.float32)


def make_seamless_tile_from_overscan(img: np.ndarray, out_h: int, out_w: int,
                                     overlap_y: int, overlap_x: int,
                                     is_normal: bool = False) -> np.ndarray:
    """Cosine-blend overscan margins so top/bottom and left/right edges tile C1-continuously."""
    h, w = img.shape[:2]
    # Crop central region of size (h - overlap_y, w - overlap_x) after wrapping margins
    core_h = h - overlap_y
    core_w = w - overlap_x
    if core_h <= 0 or core_w <= 0:
        raise ValueError("Overscan overlap must be smaller than image dimensions")

    work = img.astype(np.float32, copy=True)
    # 1. Vertical wrap blend: blend bottom overlap_y onto top overlap_y
    if overlap_y > 0:
        wy = (0.5 - 0.5 * np.cos(math.pi * np.linspace(0.0, 1.0, overlap_y, dtype=np.float32)))[:, None, None]
        top_part = work[:overlap_y, :, :]
        bot_part = work[core_h:core_h + overlap_y, :, :]
        blended_y = bot_part * (1.0 - wy) + top_part * wy
        work[:overlap_y, :, :] = blended_y
        work = work[:core_h, :, :]

    # 2. Horizontal wrap blend: blend right overlap_x onto left overlap_x
    if overlap_x > 0:
        wx = (0.5 - 0.5 * np.cos(math.pi * np.linspace(0.0, 1.0, overlap_x, dtype=np.float32)))[None, :, None]
        left_part = work[:, :overlap_x, :]
        right_part = work[:, core_w:core_w + overlap_x, :]
        blended_x = right_part * (1.0 - wx) + left_part * wx
        work[:, :overlap_x, :] = blended_x
        work = work[:, :core_w, :]

    if is_normal:
        n = work[:, :, :3]
        n = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-8)
        work[:, :, :3] = n

    # Resize to exact target dimensions using periodic bilinear interpolation
    if work.shape[0] != out_h or work.shape[1] != out_w:
        y = np.linspace(0.0, work.shape[0] - 1.0, out_h, endpoint=False, dtype=np.float32)
        x = np.linspace(0.0, work.shape[1] - 1.0, out_w, endpoint=False, dtype=np.float32)
        y0 = np.floor(y).astype(np.int32) % work.shape[0]
        x0 = np.floor(x).astype(np.int32) % work.shape[1]
        y1 = (y0 + 1) % work.shape[0]
        x1 = (x0 + 1) % work.shape[1]
        fy = (y - np.floor(y))[:, None, None]
        fx = (x - np.floor(x))[None, :, None]
        work = ((1.0 - fy) * ((1.0 - fx) * work[y0[:, None], x0[None, :]]
                              + fx * work[y0[:, None], x1[None, :]])
                + fy * ((1.0 - fx) * work[y1[:, None], x0[None, :]]
                        + fx * work[y1[:, None], x1[None, :]])).astype(np.float32)
        if is_normal:
            n = work[:, :, :3]
            n = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-8)
            work[:, :, :3] = n
    return work


# ---------------------------------------------------------------------------
# Blender Scene & Cycles OptiX Helpers (imported lazily inside Blender)
# ---------------------------------------------------------------------------

def _clear_blender_scene() -> None:
    import bpy
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for mesh in list(bpy.data.meshes):
        bpy.data.meshes.remove(mesh, do_unlink=True)
    for cam in list(bpy.data.cameras):
        bpy.data.cameras.remove(cam, do_unlink=True)
    for light in list(bpy.data.lights):
        bpy.data.lights.remove(light, do_unlink=True)
    for mat in list(bpy.data.materials):
        bpy.data.materials.remove(mat, do_unlink=True)
    for ng in list(bpy.data.node_groups):
        bpy.data.node_groups.remove(ng, do_unlink=True)


def _configure_cycles_optix(samples: int = 32, width: int = 1024, height: int = 1024,
                            denoise: bool = True, volume_bounces: int = 0) -> None:
    import bpy
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "OPTIX"
    prefs.get_devices()
    optix_found = False
    for dev in prefs.devices:
        use = (dev.type == "OPTIX")
        dev.use = use
        if use:
            optix_found = True
    if not optix_found:
        for dev in prefs.devices:
            dev.use = (dev.type == "CUDA")
    scene.cycles.device = "GPU"
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.02
    scene.cycles.use_denoising = denoise
    if denoise:
        scene.cycles.denoiser = "OPTIX"
    scene.cycles.max_bounces = 8
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 4
    scene.cycles.transmission_bounces = 6
    scene.cycles.transparent_max_bounces = 8
    scene.cycles.volume_bounces = volume_bounces
    scene.cycles.volume_step_rate = 0.25
    scene.cycles.volume_max_steps = 512
    # Cap tile size for low VRAM footprint (<= 5.5 GiB)
    if hasattr(scene.cycles, "use_auto_tile"):
        scene.cycles.use_auto_tile = True
        scene.cycles.tile_size = 512

    scene.render.resolution_x = width
    scene.render.resolution_y = height
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"


def _setup_bright_sky_and_sun(sky_color=(0.82, 0.91, 0.98), sky_strength: float = 1.65,
                              sun_energy: float = 3.2, sun_rot=(0.65, 0.15, -0.45),
                              fill_energy: float = 280.0) -> None:
    import bpy
    scene = bpy.context.scene
    world = bpy.data.worlds.new("WaterfallWorld")
    scene.world = world
    nt = world.node_tree
    bg = nt.nodes.get("Background")
    if bg is None:
        bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (*sky_color, 1.0)
    bg.inputs["Strength"].default_value = sky_strength

    sun_data = bpy.data.lights.new("SunKey", type="SUN")
    sun_data.energy = sun_energy
    sun_data.angle = math.radians(18.0)
    sun_data.color = (1.0, 0.99, 0.96)
    sun_obj = bpy.data.objects.new("SunKey", sun_data)
    sun_obj.rotation_euler = sun_rot
    scene.collection.objects.link(sun_obj)

    fill_data = bpy.data.lights.new("SkyFill", type="AREA")
    fill_data.energy = fill_energy
    fill_data.size = 6.0
    fill_data.color = (0.86, 0.94, 1.0)
    fill_obj = bpy.data.objects.new("SkyFill", fill_data)
    fill_obj.location = (0.0, -5.0, 3.5)
    fill_obj.rotation_euler = (math.radians(65.0), 0.0, 0.0)
    scene.collection.objects.link(fill_obj)


def _make_camera_normal_override_material():
    """Camera-space surface normal shader matching Jivat DXT5nm (+X right, +Y down, +Z toward cam)."""
    import bpy
    mat = bpy.data.materials.new("CameraSpaceNormalOverride")
    nt = mat.node_tree
    nt.nodes.clear()
    geom = nt.nodes.new("ShaderNodeNewGeometry")
    vt = nt.nodes.new("ShaderNodeVectorTransform")
    vt.vector_type = "NORMAL"
    vt.convert_from = "WORLD"
    vt.convert_to = "CAMERA"
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    inv_y = nt.nodes.new("ShaderNodeMath")
    inv_y.operation = "MULTIPLY"
    inv_y.inputs[1].default_value = -1.0
    inv_z = nt.nodes.new("ShaderNodeMath")
    inv_z.operation = "MULTIPLY"
    inv_z.inputs[1].default_value = -1.0
    comb = nt.nodes.new("ShaderNodeCombineXYZ")
    scale = nt.nodes.new("ShaderNodeVectorMath")
    scale.operation = "SCALE"
    scale.inputs["Scale"].default_value = 0.5
    add = nt.nodes.new("ShaderNodeVectorMath")
    add.operation = "ADD"
    add.inputs[1].default_value = (0.5, 0.5, 0.5)
    em = nt.nodes.new("ShaderNodeEmission")
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    ln = nt.links.new
    ln(geom.outputs["Normal"], vt.inputs["Vector"])
    ln(vt.outputs["Vector"], sep.inputs["Vector"])
    ln(sep.outputs["X"], comb.inputs["X"])
    ln(sep.outputs["Y"], inv_y.inputs[0])
    ln(inv_y.outputs["Value"], comb.inputs["Y"])
    ln(sep.outputs["Z"], inv_z.inputs[0])
    ln(inv_z.outputs["Value"], comb.inputs["Z"])
    ln(comb.outputs["Vector"], scale.inputs[0])
    ln(scale.outputs["Vector"], add.inputs[0])
    ln(add.outputs["Vector"], em.inputs["Color"])
    ln(em.outputs["Emission"], out.inputs["Surface"])
    return mat


def _make_aerated_waterfall_material():
    """Luminous aerated waterfall surface shader driven by vertex `foam` attribute:
    blends translucent cool ice-cyan refractive water with dense whitewater foam."""
    import bpy
    mat = bpy.data.materials.new("AeratedWaterfallWater")
    nt = mat.node_tree
    nt.nodes.clear()

    attr = nt.nodes.new("ShaderNodeAttribute")
    attr.attribute_name = "foam"

    # Neutral aerated whitewater ramp (soft cool-slate water troughs -> pure bright white foam billows)
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.12
    ramp.color_ramp.elements[0].color = (0.52, 0.56, 0.60, 1.0)
    ramp.color_ramp.elements[1].position = 0.68
    ramp.color_ramp.elements[1].color = (0.98, 0.99, 1.00, 1.0)

    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["IOR"].default_value = 1.333
    bsdf.inputs["Roughness"].default_value = 0.24
    bsdf.inputs["Subsurface Weight"].default_value = 0.65
    bsdf.inputs["Subsurface Scale"].default_value = 0.12
    bsdf.inputs["Subsurface Radius"].default_value = (0.86, 0.92, 0.98)
    trans_map = nt.nodes.new("ShaderNodeMapRange")
    trans_map.inputs["From Min"].default_value = 0.0
    trans_map.inputs["From Max"].default_value = 1.0
    trans_map.inputs["To Min"].default_value = 0.36
    trans_map.inputs["To Max"].default_value = 0.02

    rough_map = nt.nodes.new("ShaderNodeMapRange")
    rough_map.inputs["From Min"].default_value = 0.0
    rough_map.inputs["From Max"].default_value = 1.0
    rough_map.inputs["To Min"].default_value = 0.05
    rough_map.inputs["To Max"].default_value = 0.28

    bsdf.inputs["Alpha"].default_value = 1.0

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    ln = nt.links.new
    ln(attr.outputs["Fac"], ramp.inputs["Fac"])
    ln(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    ln(attr.outputs["Fac"], trans_map.inputs["Value"])
    ln(trans_map.outputs["Result"], bsdf.inputs["Transmission Weight"])
    ln(attr.outputs["Fac"], rough_map.inputs["Value"])
    ln(rough_map.outputs["Result"], bsdf.inputs["Roughness"])
    ln(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return mat


def _make_refractive_splash_material(transmission_weight: float = 0.28):
    """Bright aqua-white liquid BSDF with capped transmission (<= 0.35) + SSS so
    transparent-background renders stay crisp and glossy with zero black refraction."""
    import bpy
    mat = bpy.data.materials.new("SplashLiquid")
    nt = mat.node_tree
    nt.nodes.clear()
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = (0.90, 0.96, 1.0, 1.0)
    bsdf.inputs["IOR"].default_value = 1.333
    bsdf.inputs["Roughness"].default_value = 0.06
    bsdf.inputs["Transmission Weight"].default_value = min(0.35, float(transmission_weight))
    bsdf.inputs["Subsurface Weight"].default_value = 0.62
    bsdf.inputs["Subsurface Scale"].default_value = 0.09
    bsdf.inputs["Subsurface Radius"].default_value = (0.48, 0.86, 0.98)
    bsdf.inputs["Specular IOR Level"].default_value = 0.72
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return mat


def _make_whitewater_foam_material(alpha: float = 0.92):
    """Bright aerated whitewater foam & spray BSDF (multiple-scattering look)."""
    import bpy
    mat = bpy.data.materials.new("WhitewaterFoam")
    nt = mat.node_tree
    nt.nodes.clear()
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = (0.94, 0.97, 0.99, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.36
    bsdf.inputs["Subsurface Weight"].default_value = 0.55
    bsdf.inputs["Subsurface Scale"].default_value = 0.10
    bsdf.inputs["Subsurface Radius"].default_value = (0.65, 0.85, 0.95)
    bsdf.inputs["Alpha"].default_value = alpha
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return mat


def _sample_trilinear_3d(vol: np.ndarray, pts: np.ndarray,
                         bmin: tuple[float, float, float],
                         bmax: tuple[float, float, float]) -> np.ndarray:
    nx, ny, nz = vol.shape
    gx = np.clip((pts[:, 0] - bmin[0]) / max(bmax[0] - bmin[0], 1e-6) * nx - 0.5, 0.0, nx - 1.001)
    gy = np.clip((pts[:, 1] - bmin[1]) / max(bmax[1] - bmin[1], 1e-6) * ny - 0.5, 0.0, ny - 1.001)
    gz = np.clip((pts[:, 2] - bmin[2]) / max(bmax[2] - bmin[2], 1e-6) * nz - 0.5, 0.0, nz - 1.001)
    x0 = np.floor(gx).astype(np.int32); fx = gx - x0; x1 = np.minimum(x0 + 1, nx - 1)
    y0 = np.floor(gy).astype(np.int32); fy = gy - y0; y1 = np.minimum(y0 + 1, ny - 1)
    z0 = np.floor(gz).astype(np.int32); fz = gz - z0; z1 = np.minimum(z0 + 1, nz - 1)
    c00 = vol[x0, y0, z0] * (1 - fx) + vol[x1, y0, z0] * fx
    c10 = vol[x0, y1, z0] * (1 - fx) + vol[x1, y1, z0] * fx
    c01 = vol[x0, y0, z1] * (1 - fx) + vol[x1, y0, z1] * fx
    c11 = vol[x0, y1, z1] * (1 - fx) + vol[x1, y1, z1] * fx
    c0 = c00 * (1 - fy) + c10 * fy
    c1 = c01 * (1 - fy) + c11 * fy
    return (c0 * (1 - fz) + c1 * fz).astype(np.float32)


def _splat_trilinear_3d(vol: np.ndarray, pts: np.ndarray, wt: float,
                        bmin: tuple[float, float, float],
                        bmax: tuple[float, float, float]) -> None:
    nx, ny, nz = vol.shape
    gx = (pts[:, 0] - bmin[0]) / max(bmax[0] - bmin[0], 1e-6) * nx - 0.5
    gy = (pts[:, 1] - bmin[1]) / max(bmax[1] - bmin[1], 1e-6) * ny - 0.5
    gz = (pts[:, 2] - bmin[2]) / max(bmax[2] - bmin[2], 1e-6) * nz - 0.5
    x0 = np.floor(gx).astype(np.int32); fx = (gx - x0).astype(np.float32)
    y0 = np.floor(gy).astype(np.int32); fy = (gy - y0).astype(np.float32)
    z0 = np.floor(gz).astype(np.int32); fz = (gz - z0).astype(np.float32)
    ok = (x0 >= 0) & (x0 < nx - 1) & (y0 >= 0) & (y0 < ny - 1) & (z0 >= 0) & (z0 < nz - 1)
    if not np.any(ok):
        return
    x0, y0, z0 = x0[ok], y0[ok], z0[ok]
    fx, fy, fz = fx[ok], fy[ok], fz[ok]
    for dx_i, wx in ((0, 1.0 - fx), (1, fx)):
        for dy_i, wy in ((0, 1.0 - fy), (1, fy)):
            for dz_i, wz in ((0, 1.0 - fz), (1, fz)):
                np.add.at(vol, (x0 + dx_i, y0 + dy_i, z0 + dz_i), wt * wx * wy * wz)


def _gaussian_blur_3d(vol: np.ndarray, sigmas: tuple[float, float, float]) -> np.ndarray:
    out = vol.astype(np.float32, copy=True)
    for axis, sig in enumerate(sigmas):
        if sig <= 0.0:
            continue
        r = max(1, int(math.ceil(sig * 2.5)))
        x = np.arange(-r, r + 1, dtype=np.float32)
        k = np.exp(-0.5 * (x / sig) ** 2)
        k /= k.sum()
        acc = np.zeros_like(out)
        for i, w in enumerate(k):
            acc += float(w) * np.roll(out, i - r, axis=axis)
        out = acc
    return out


def _free_cupy_memory() -> None:
    try:
        import cupy
        cupy.get_default_memory_pool().free_all_blocks()
        cupy.get_default_pinned_memory_pool().free_all_blocks()
    except Exception:
        pass


def _build_liquid_mesh_from_particles(name: str, pos: np.ndarray, dx: float,
                                      iterations: int = 16, max_voxels: int = 12_000_000,
                                      material=None, foam_vol: tuple[np.ndarray, tuple[float, float, float], tuple[float, float, float]] | None = None,
                                      vel: np.ndarray | None = None,
                                      cached_surface: tuple[np.ndarray, np.ndarray, np.ndarray] | None = None,
                                      cupy_limit_gib: float = 3.5):
    """Load cached ST-FLIP PAPER_MCF surface mesh or reconstruct via Appendix-B + OpenVDB."""
    import bpy
    from bl_ext.user_default.st_flip.stflip.surface import reconstruct_surface
    from bl_ext.user_default.st_flip.addon.mesher import density_field_to_polygons

    if cached_surface is not None:
        verts, tris, quads = cached_surface
    else:
        if len(pos) == 0:
            return None
        _cap_cupy_vram(cupy_limit_gib)
        try:
            rec = reconstruct_surface(pos.astype(np.float32), dx=dx, iterations=iterations, max_voxels=max_voxels)
            verts, tris, quads = density_field_to_polygons(rec.density, rec.origin, rec.voxel_size)
        finally:
            _free_cupy_memory()
    if len(verts) == 0:
        return None

    faces = [tuple(int(i) for i in f) for f in tris]
    faces.extend(tuple(int(i) for i in f) for f in quads)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts.tolist(), [], faces)
    for p in mesh.polygons:
        p.use_smooth = True

    if material is not None:
        mesh.materials.append(material)

    if foam_vol is not None or vel is not None:
        n_v = len(mesh.vertices)
        v_co = np.asarray(verts, dtype=np.float32)
        foam_vals = np.full(n_v, 0.30, dtype=np.float32)
        if foam_vol is not None:
            vol_arr, bmin, bmax = foam_vol
            foam_vals = np.clip(0.08 + 0.92 * _sample_trilinear_3d(vol_arr, v_co, bmin, bmax), 0.05, 1.0)
        if len(v_co) > 0:
            y_norm = np.clip((-v_co[:, 1] - float(np.percentile(-v_co[:, 1], 25))) / max(float(np.ptp(v_co[:, 1])), 0.15), 0.0, 1.0)
            foam_vals = np.clip(0.62 * foam_vals + 0.38 * y_norm, 0.05, 1.0)

        attr = mesh.color_attributes.new(name="foam", type="FLOAT_COLOR", domain="POINT")
        rgba = np.ones((n_v, 4), dtype=np.float32)
        rgba[:, 0] = foam_vals
        rgba[:, 1] = foam_vals
        rgba[:, 2] = foam_vals
        attr.data.foreach_set("color", rgba.ravel())

    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def _build_whitewater_streak_mesh(name: str, wp: np.ndarray, wv: np.ndarray, wk: np.ndarray,
                                  dx: float, material=None, max_particles: int = 24000,
                                  stretch_scale: float = 1.0):
    """Convert ST-FLIP whitewater particles into velocity-aligned 3D frothy capsule/diamond streaks
    so Cycles OptiX renders continuous aerated filaments & spray droplets instead of round dots."""
    import bpy
    if len(wp) == 0:
        return None
    if len(wp) > max_particles:
        step = max(1, len(wp) // max_particles)
        wp, wv, wk = wp[::step], wv[::step], wk[::step]

    n = len(wp)
    # Build elongated octahedron (6 verts, 8 tris) per particle aligned with velocity
    spd = np.linalg.norm(wv, axis=1)
    v_dir = np.where(spd[:, None] > 0.25, wv / np.maximum(spd[:, None], 1e-6), np.array([[0.0, 0.0, -1.0]], dtype=np.float32))
    ref = np.where(np.abs(v_dir[:, 2:3]) < 0.9, np.array([[0.0, 0.0, 1.0]], dtype=np.float32), np.array([[1.0, 0.0, 0.0]], dtype=np.float32))
    t1 = np.cross(v_dir, ref)
    t1 /= np.maximum(np.linalg.norm(t1, axis=1, keepdims=True), 1e-6)
    t2 = np.cross(v_dir, t1)

    # Foam (0) & bubbles (1) are soft frothy wisps; spray (2) are crisp fine droplets
    is_spray = (wk == 2)
    rad_base = np.where(is_spray, dx * 0.20, dx * 0.44).astype(np.float32)
    len_base = np.where(is_spray, dx * (0.45 + 0.12 * spd), dx * (0.75 + 0.24 * spd) * stretch_scale).astype(np.float32)
    len_base = np.clip(len_base, dx * 0.28, dx * 3.2)

    # 6 local vertices per octahedron: +v*len, -v*len, +t1*r, -t1*r, +t2*r, -t2*r
    v0 = wp + v_dir * len_base[:, None]
    v1 = wp - v_dir * len_base[:, None]
    v2 = wp + t1 * rad_base[:, None]
    v3 = wp - t1 * rad_base[:, None]
    v4 = wp + t2 * rad_base[:, None]
    v5 = wp - t2 * rad_base[:, None]
    all_v = np.stack([v0, v1, v2, v3, v4, v5], axis=1).reshape(-1, 3)

    base_idx = (np.arange(n, dtype=np.int32) * 6)[:, None]
    oct_faces = np.array([
        [0, 2, 4], [0, 4, 3], [0, 3, 5], [0, 5, 2],
        [1, 4, 2], [1, 3, 4], [1, 5, 3], [1, 2, 5],
    ], dtype=np.int32)
    all_f = (base_idx[:, None, :] + oct_faces[None, :, :]).reshape(-1, 3)

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(all_v.tolist(), [], all_f.tolist())
    for p in mesh.polygons:
        p.use_smooth = True
    if material is not None:
        mesh.materials.append(material)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def _load_rendered_image_rgba(filepath: Path, expected_w: int, expected_h: int) -> np.ndarray:
    import bpy
    img = bpy.data.images.load(str(filepath), check_existing=False)
    try:
        arr = np.array(img.pixels[:], dtype=np.float32).reshape(expected_h, expected_w, 4)
        # Blender image buffer origin is bottom-left; flip vertically to top-left origin
        return arr[::-1].copy()
    finally:
        bpy.data.images.remove(img)


def _save_float_rgba_png(filepath: Path, rgba: np.ndarray) -> None:
    import bpy
    h, w, _ = rgba.shape
    img = bpy.data.images.new("TmpSave", width=w, height=h, alpha=True, float_buffer=False)
    try:
        img.pixels.foreach_set(np.clip(rgba[::-1], 0.0, 1.0).astype(np.float32).ravel())
        img.filepath_raw = str(filepath)
        img.file_format = "PNG"
        img.save()
    finally:
        bpy.data.images.remove(img)


# ---------------------------------------------------------------------------
# Subcommand 1: SIM-SHEET (Dedicated High-Res ST-FLIP Waterfall Chute, create_surface=True)
# ---------------------------------------------------------------------------

def cmd_sim_sheet(args: argparse.Namespace) -> int:
    import bpy

    out_dir = Path(args.out).expanduser().resolve()
    cache_dir = out_dir / "cache"
    out_dir.mkdir(parents=True, exist_ok=True)
    cache_dir.mkdir(parents=True, exist_ok=True)

    _clear_blender_scene()
    scene = bpy.context.scene
    scene.render.fps = args.fps
    scene.frame_start = 1
    scene.frame_end = args.frames
    scene.frame_current = 1

    # Domain: 3.4 m wide (X) x 2.6 m deep (Y) x 6.4 m tall (Z)
    # At res=160 -> dx = 4.0 cm!
    def add_box(name: str, bmin: tuple[float, float, float], bmax: tuple[float, float, float]):
        cx, cy, cz = (0.5 * (bmin[i] + bmax[i]) for i in range(3))
        sx, sy, sz = (bmax[i] - bmin[i] for i in range(3))
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(cx, cy, cz))
        o = bpy.context.active_object
        o.name = name
        o.scale = (sx, sy, sz)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        return o

    domain = add_box("Sheet_Domain", (-1.7, -1.3, 0.0), (1.7, 1.3, 6.4))

    # Stepped, toothed rock chute behind the falling sheet (Y > +0.10)
    # Discrete shelves + asymmetric jagged ridges shear the flow so Rayleigh-Taylor
    # instability tears it into falling "comet" parcels instead of vertical barcode stripes!
    nx_r, nz_r = 44, 68
    xs = np.linspace(-1.7, 1.7, nx_r)
    zs = np.linspace(0.0, 6.4, nz_r)
    verts = []
    for z in zs:
        # Stepped ledges varying obliquely along X (broken shelves, NOT uniform horizontal bars)
        slope = 0.24 * ((z - 3.2) / 3.2)
        for x in xs:
            z_s1 = 5.45 + 0.24 * math.sin(x * 2.1 + 0.4)
            z_s2 = 4.55 + 0.28 * math.cos(x * 1.9 - 0.7)
            z_s3 = 3.60 + 0.26 * math.sin(x * 2.4 + 1.5)
            z_s4 = 2.65 + 0.22 * math.cos(x * 2.8 + 0.2)
            step_bump = (
                0.30 * math.exp(-((z - z_s1) / 0.24) ** 2)
                + 0.26 * math.exp(-((z - z_s2) / 0.26) ** 2)
                + 0.22 * math.exp(-((z - z_s3) / 0.28) ** 2)
                + 0.18 * math.exp(-((z - z_s4) / 0.28) ** 2)
            )
            # Oblique bumpy lobes instead of continuous vertical rails
            lobes = (
                0.15 * math.sin(x * 3.1 + z * 2.6)
                + 0.10 * math.cos(x * 5.7 - z * 3.4)
                + 0.06 * math.sin(x * 9.3 + z * 5.1)
            )
            y_front = 0.30 + slope - step_bump + lobes
            verts.append((float(x), float(y_front), float(z)))
    # Extrude back face at y = +1.25 to make watertight obstacle slab
    n_front = len(verts)
    for z in zs:
        for x in xs:
            verts.append((float(x), 1.25, float(z)))
    faces = []
    for j in range(nz_r - 1):
        for i in range(nx_r - 1):
            a = j * nx_r + i
            b = a + 1
            c = a + nx_r + 1
            d = a + nx_r
            faces.append((a, b, c, d))
            ba, bb, bc, bd = n_front + a, n_front + b, n_front + c, n_front + d
            faces.append((ba, bd, bc, bb))
    # Cap sides
    for i in range(nx_r - 1):
        faces.append((i, n_front + i, n_front + i + 1, i + 1))
        top = (nz_r - 1) * nx_r + i
        faces.append((top, top + 1, n_front + top + 1, n_front + top))
    for j in range(nz_r - 1):
        l0 = j * nx_r
        l1 = (j + 1) * nx_r
        faces.append((l0, l1, n_front + l1, n_front + l0))
        r0 = l0 + nx_r - 1
        r1 = l1 + nx_r - 1
        faces.append((r0, n_front + r0, n_front + r1, r1))

    chute_mesh = bpy.data.meshes.new("Rock_Chute")
    chute_mesh.from_pydata(verts, [], faces)
    chute_mesh.update()
    chute = bpy.data.objects.new("Rock_Chute", chute_mesh)
    scene.collection.objects.link(chute)
    chute.stflip.role = "OBSTACLE"

    # Protruding jagged rock teeth pinch & deflect the upper sheet into discrete comet parcels
    teeth = [
        ("Chute_Tooth_1", (-1.18, -0.14, 5.18), (-0.72, 0.42, 5.56)),
        ("Chute_Tooth_2", (-0.34, -0.18, 4.72), ( 0.14, 0.42, 5.12)),
        ("Chute_Tooth_3", ( 0.56, -0.15, 5.02), ( 1.08, 0.42, 5.42)),
        ("Chute_Tooth_4", (-0.82, -0.16, 4.10), (-0.36, 0.40, 4.46)),
        ("Chute_Tooth_5", ( 0.18, -0.16, 3.85), ( 0.68, 0.40, 4.22)),
    ]
    for tname, bmin, bmax in teeth:
        tobj = add_box(tname, bmin, bmax)
        tobj.stflip.role = "OBSTACLE"

    # Modulated multi-slot staggered inflows (varied heights, depths, widths & speeds)
    inflow_defs = [
        ("Sheet_Inflow_1", (-1.52, -0.28, 5.65), (-0.78, 0.24, 6.18), (-0.28, -1.65, -3.4)),
        ("Sheet_Inflow_2", (-0.74, -0.40, 5.82), ( 0.02, 0.18, 6.32), ( 0.22, -2.15, -2.7)),
        ("Sheet_Inflow_3", ( 0.06, -0.24, 5.58), ( 0.84, 0.26, 6.10), (-0.18, -1.50, -3.8)),
        ("Sheet_Inflow_4", ( 0.88, -0.38, 5.76), ( 1.54, 0.20, 6.26), ( 0.30, -2.05, -3.0)),
    ]
    for iname, bmin, bmax, vel in inflow_defs:
        inflow = add_box(iname, bmin, bmax)
        inflow.stflip.role = "INFLOW"
        inflow.stflip.inflow_velocity_mode = "UNIFORM"
        inflow.stflip.inflow_velocity = vel

    # Staggered falling liquid slugs seed Rayleigh-Taylor parcel clusters along the drop
    parcel_defs = [
        ("Sheet_Parcel_1", (-1.05, -0.18, 5.20), (0.24, 0.18, 0.30), (-0.15, -1.8, -3.6)),
        ("Sheet_Parcel_2", (-0.32, -0.22, 4.90), (0.26, 0.20, 0.32), ( 0.20, -2.1, -3.9)),
        ("Sheet_Parcel_3", ( 0.48, -0.16, 5.15), (0.22, 0.18, 0.28), (-0.20, -1.9, -3.5)),
        ("Sheet_Parcel_4", ( 1.12, -0.20, 4.75), (0.24, 0.18, 0.30), ( 0.12, -2.0, -4.1)),
        ("Sheet_Parcel_5", (-0.68, -0.24, 4.35), (0.25, 0.19, 0.31), ( 0.15, -1.7, -4.3)),
        ("Sheet_Parcel_6", ( 0.15, -0.20, 4.10), (0.27, 0.21, 0.33), (-0.18, -2.2, -4.4)),
    ]
    for pname, loc, rad, pvel in parcel_defs:
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
        pobj = bpy.context.active_object
        pobj.name = pname
        pobj.scale = rad
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        pobj.stflip.role = "LIQUID"
        pobj.stflip.initial_velocity_mode = "UNIFORM"
        pobj.stflip.initial_velocity = pvel

    # Bottom drain so sheet flows continuously without pooling
    outflow = add_box("Sheet_Outflow", (-1.65, -1.25, 0.02), (1.65, 1.20, 0.45))
    outflow.stflip.role = "OUTFLOW"
    outflow.stflip.outflow_mode = "VOLUME"

    st = scene.stflip
    st.domain = domain
    st.resolution = args.resolution
    st.cfl_target = 2.8
    st.particles_per_cell = 8
    st.st_enabled = True
    st.transfer = "apic"
    st.pressure_solver = "multigrid"
    st.sparse = True
    st.whitewater = True
    st.whitewater_rate = 2.6
    st.whitewater_max = 180000
    st.backend = args.backend
    st.create_surface = True
    st.surface_method = args.surface_method
    st.paper_mcf_iterations = args.mcf_iterations
    st.paper_max_reconstruction_voxels = 1_500_000
    st.fluid_material = "WATER"
    st.cache_dir = str(cache_dir)

    blend_path = out_dir / "sheet_sim.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    _cap_cupy_vram(3.5)
    t0 = time.monotonic()
    res = bpy.ops.stflip.bake()
    elapsed = time.monotonic() - t0
    print(f"[sim-sheet] bake()={res} in {elapsed:.1f}s; state={st.bake_state} err={st.bake_error}")
    (out_dir / "sim_meta.json").write_text(json.dumps({
        "resolution": args.resolution,
        "dx_m": round(6.4 / args.resolution, 5),
        "frames": args.frames,
        "fps": args.fps,
        "create_surface": True,
        "surface_method": args.surface_method,
        "elapsed_s": round(elapsed, 2),
        "bake_error": str(st.bake_error),
    }, indent=2) + "\n")
    return 0 if str(st.bake_error) == "" else 1


# ---------------------------------------------------------------------------
# Subcommand 2: SIM-CASCADE (Falling 3D Ledge-Breakup Clusters, create_surface=True)
# ---------------------------------------------------------------------------

def cmd_sim_cascade(args: argparse.Namespace) -> int:
    import bpy

    out_dir = Path(args.out).expanduser().resolve()
    cache_dir = out_dir / "cache"
    out_dir.mkdir(parents=True, exist_ok=True)
    cache_dir.mkdir(parents=True, exist_ok=True)

    _clear_blender_scene()
    scene = bpy.context.scene
    scene.render.fps = args.fps
    scene.frame_start = 1
    scene.frame_end = args.frames
    scene.frame_current = 1

    def add_box(name: str, bmin: tuple[float, float, float], bmax: tuple[float, float, float]):
        cx, cy, cz = (0.5 * (bmin[i] + bmax[i]) for i in range(3))
        sx, sy, sz = (bmax[i] - bmin[i] for i in range(3))
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(cx, cy, cz))
        o = bpy.context.active_object
        o.name = name
        o.scale = (sx, sy, sz)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        return o

    # Domain: 3.6 x 3.6 x 6.4 m (at res=112 -> dx = 5.7 cm)
    domain = add_box("Cascade_Domain", (-1.8, -1.8, 0.0), (1.8, 1.8, 6.4))

    # Compact jagged rock splitter lip at Z=4.65 m so water tears into isolated 3D tongues in free fall
    ledge_main = add_box("Cascade_Splitter", (-0.65, 0.05, 4.45), (0.65, 0.75, 4.88))
    ledge_main.stflip.role = "OBSTACLE"
    for idx, (x0, x1, y0, z0, z1) in enumerate([
        (-0.48, -0.22, -0.22, 4.35, 4.82),
        ( 0.16,  0.46, -0.18, 4.40, 4.85),
    ], 1):
        tooth = add_box(f"Ledge_Tooth_{idx}", (x0, y0, z0), (x1, 0.12, z1))
        tooth.stflip.role = "OBSTACLE"

    # Finite staggered falling water slugs (NOT an infinite wall!) so cluster is 100% isolated in alpha
    slugs = [
        ("Cascade_Slug_A", (-0.20,  0.10, 5.28), (0.34, 0.28, 0.42), (-0.35, -1.85, -3.2)),
        ("Cascade_Slug_B", ( 0.22,  0.04, 5.45), (0.30, 0.26, 0.46), ( 0.30, -2.10, -3.5)),
        ("Cascade_Slug_C", (-0.02, -0.05, 5.75), (0.28, 0.24, 0.38), ( 0.05, -1.60, -4.1)),
    ]
    for name, loc, rad, vel in slugs:
        bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=12, radius=1.0, location=loc)
        s = bpy.context.active_object
        s.name = name
        s.scale = rad
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        s.stflip.role = "LIQUID"
        s.stflip.initial_velocity_mode = "UNIFORM"
        s.stflip.initial_velocity = vel

    outflow = add_box("Cascade_Outflow", (-1.75, -1.75, 0.02), (1.75, 1.75, 0.35))
    outflow.stflip.role = "OUTFLOW"
    outflow.stflip.outflow_mode = "VOLUME"

    st = scene.stflip
    st.domain = domain
    st.resolution = args.resolution
    st.cfl_target = 2.6
    st.particles_per_cell = 8
    st.st_enabled = True
    st.transfer = "apic"
    st.pressure_solver = "multigrid"
    st.sparse = True
    st.whitewater = True
    st.whitewater_rate = 3.2
    st.whitewater_max = 120000
    st.backend = args.backend
    st.create_surface = True
    st.surface_method = args.surface_method
    st.paper_mcf_iterations = args.mcf_iterations
    st.paper_max_reconstruction_voxels = 1_500_000
    st.fluid_material = "WATER"
    st.cache_dir = str(cache_dir)

    blend_path = out_dir / "cascade_sim.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    _cap_cupy_vram(3.5)
    t0 = time.monotonic()
    res = bpy.ops.stflip.bake()
    elapsed = time.monotonic() - t0
    print(f"[sim-cascade] bake()={res} in {elapsed:.1f}s; state={st.bake_state} err={st.bake_error}")
    (out_dir / "sim_meta.json").write_text(json.dumps({
        "resolution": args.resolution,
        "dx_m": round(6.4 / args.resolution, 5),
        "frames": args.frames,
        "fps": args.fps,
        "create_surface": True,
        "surface_method": args.surface_method,
        "elapsed_s": round(elapsed, 2),
        "bake_error": str(st.bake_error),
    }, indent=2) + "\n")
    return 0 if str(st.bake_error) == "" else 1


def cmd_sim_splash(args: argparse.Namespace) -> int:
    import bpy

    out_dir = Path(args.out).expanduser().resolve()
    cache_dir = out_dir / "cache"
    out_dir.mkdir(parents=True, exist_ok=True)
    cache_dir.mkdir(parents=True, exist_ok=True)

    _clear_blender_scene()
    scene = bpy.context.scene
    scene.render.fps = args.fps
    scene.frame_start = 1
    scene.frame_end = args.frames
    scene.frame_current = 1

    def add_box(name: str, bmin: tuple[float, float, float], bmax: tuple[float, float, float]):
        cx, cy, cz = (0.5 * (bmin[i] + bmax[i]) for i in range(3))
        sx, sy, sz = (bmax[i] - bmin[i] for i in range(3))
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(cx, cy, cz))
        o = bpy.context.active_object
        o.name = name
        o.scale = (sx, sy, sz)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        return o

    # Compact 3.6 x 3.6 x 4.2 m domain -> generous headroom so splash apex NEVER touches ceiling!
    domain = add_box("Splash_Domain", (-1.8, -1.8, -0.35), (1.8, 1.8, 3.85))

    # Subtle uneven base shelf (NO central vertical splitter tooth that splits the splash into two cloned legs!)
    rock_defs = [
        ("Splash_Base_A", (-0.65, -0.45, -0.30), ( 0.65,  0.45, 0.04)),
        ("Splash_Bump_L", (-0.42, -0.20,  0.00), (-0.18,  0.14, 0.14)),
        ("Splash_Bump_R", ( 0.16, -0.16,  0.00), ( 0.44,  0.22, 0.12)),
    ]
    for rname, bmin, bmax in rock_defs:
        r_obj = add_box(rname, bmin, bmax)
        r_obj.stflip.role = "OBSTACLE"

    outflow = add_box("Splash_Outflow", (-1.75, -1.75, -0.34), (1.75, 1.75, -0.06))
    outflow.stflip.role = "OUTFLOW"
    outflow.stflip.outflow_mode = "VOLUME"

    # Dense, chaotic multi-jet plunge-pool eruption (filled irregular central plume + asymmetric fanning
    # spray bursts so repeated flipbook sprites blend into natural boiling whitewater with ZERO iconic silhouette!)
    petals = [
        ("Burst_CenterA", ( 0.00,  0.02, 0.24), (0.17, 0.16, 0.18), ( 0.08, -0.10, 5.4)),
        ("Burst_CenterB", (-0.06, -0.08, 0.34), (0.14, 0.13, 0.16), (-0.18,  0.22, 6.2)),
        ("Burst_CenterC", ( 0.08,  0.09, 0.28), (0.13, 0.14, 0.15), ( 0.25, -0.28, 4.6)),
        ("Burst_MidL",    (-0.22,  0.04, 0.22), (0.13, 0.12, 0.14), (-0.75,  0.14, 4.9)),
        ("Burst_MidR",    ( 0.20, -0.06, 0.24), (0.12, 0.13, 0.14), ( 0.68, -0.20, 4.5)),
        ("Burst_FanL",    (-0.34, -0.10, 0.18), (0.11, 0.10, 0.13), (-1.35, -0.35, 3.6)),
        ("Burst_FanR",    ( 0.32,  0.12, 0.20), (0.11, 0.11, 0.12), ( 1.25,  0.32, 3.8)),
        ("Burst_Front",   (-0.04, -0.24, 0.18), (0.14, 0.12, 0.13), (-0.15, -1.05, 3.5)),
        ("Burst_Back",    ( 0.10,  0.24, 0.20), (0.13, 0.12, 0.13), ( 0.32,  0.95, 3.9)),
        ("Burst_LowL",    (-0.18, -0.18, 0.16), (0.12, 0.11, 0.11), (-0.85, -0.62, 2.9)),
        ("Burst_LowR",    ( 0.22, -0.16, 0.16), (0.12, 0.10, 0.11), ( 0.90, -0.58, 3.1)),
        ("Burst_TopJet",  ( 0.03, -0.02, 0.42), (0.10, 0.10, 0.14), (-0.08,  0.12, 5.9)),
    ]
    for name, loc, rad, vel in petals:
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
        s = bpy.context.active_object
        s.name = name
        s.scale = rad
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        s.stflip.role = "LIQUID"
        s.stflip.initial_velocity_mode = "UNIFORM"
        s.stflip.initial_velocity = vel

    st = scene.stflip
    st.domain = domain
    st.resolution = args.resolution
    st.cfl_target = 2.4
    st.particles_per_cell = 8
    st.st_enabled = True
    st.transfer = "apic"
    st.pressure_solver = "multigrid"
    st.sparse = True
    st.whitewater = True
    st.whitewater_rate = 5.2
    st.whitewater_max = 220000
    st.backend = args.backend
    st.create_surface = False
    st.surface_method = args.surface_method
    st.paper_mcf_iterations = args.mcf_iterations
    st.paper_max_reconstruction_voxels = 1_500_000
    st.fluid_material = "WATER"
    st.cache_dir = str(cache_dir)

    blend_path = out_dir / "splash_sim.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    _cap_cupy_vram(3.5)
    t0 = time.monotonic()
    res = bpy.ops.stflip.bake()
    elapsed = time.monotonic() - t0
    print(f"[sim-splash] bake()={res} in {elapsed:.1f}s; state={st.bake_state} err={st.bake_error}")
    (out_dir / "sim_meta.json").write_text(json.dumps({
        "resolution": args.resolution,
        "dx_m": round(3.6 / args.resolution, 5),
        "frames": args.frames,
        "fps": args.fps,
        "create_surface": False,
        "surface_method": args.surface_method,
        "elapsed_s": round(elapsed, 2),
        "bake_error": str(st.bake_error),
    }, indent=2) + "\n")
    return 0 if str(st.bake_error) == "" else 1


# ---------------------------------------------------------------------------
# Subcommand 3: RENDER-SHEET (Cycles OptiX wfall_albedo + wfall_normal)
# ---------------------------------------------------------------------------

def _build_whitewater_ribbon_vdb(name: str, wp: np.ndarray, wv: np.ndarray,
                                   bmin: tuple[float, float, float],
                                   bmax: tuple[float, float, float],
                                   out_vdb: Path, voxel_size: float = 0.011):
    """Voxelize ST-FLIP whitewater particles with trilinear splatting + velocity streak
    extrusion into silky OpenVDB Principled Volume ribbons and a smooth OpenVDB normal mesh."""
    import bpy
    import openvdb
    from bl_ext.user_default.st_flip.addon.mesher import density_field_to_polygons

    nx = max(16, int(round((bmax[0] - bmin[0]) / voxel_size)))
    ny = max(16, int(round((bmax[1] - bmin[1]) / voxel_size)))
    nz = max(16, int(round((bmax[2] - bmin[2]) / voxel_size)))
    vol = np.zeros((nx, ny, nz), dtype=np.float32)
    if len(wp) > 0:
        # Short asymmetric comet-parcel extrusion (rounded leading nose + wispy upward tail; NO vertical noodles!)
        dts = np.linspace(-0.008, 0.014, 5, dtype=np.float32)
        for k_s, dt in enumerate(dts):
            wt = 1.0 - 0.45 * abs(k_s - 2) / 2.0
            _splat_trilinear_3d(vol, wp + wv * dt, wt, bmin, bmax)
        vol = np.log1p(vol * 1.8)
        p98 = float(np.percentile(vol[vol > 0], 95.5)) if np.any(vol > 0) else 1.0
        vol = np.clip(vol / max(p98, 1e-4), 0.0, 1.0)
        # Wider horizontal than vertical smoothing produces billowing cumulus-like whitewater plumes (Tegenungan/Latourell)
        vol = _gaussian_blur_3d(vol, sigmas=(1.40, 1.40, 1.05))
        vol = np.clip(vol / max(float(np.percentile(vol[vol > 0], 97.5)) if np.any(vol > 0) else 1.0, 1e-4), 0.0, 1.0)

    grid = openvdb.FloatGrid()
    grid.name = "density"
    grid.copyFromArray(vol)
    tr = openvdb.createLinearTransform(voxelSize=voxel_size)
    tr.postTranslate(bmin)
    grid.transform = tr
    openvdb.write(str(out_vdb), grids=[grid])

    bpy.ops.object.volume_import(filepath=str(out_vdb))
    vobj = bpy.context.active_object
    vobj.name = name
    mat = bpy.data.materials.new(f"{name}_Mat")
    nt = mat.node_tree
    nt.nodes.clear()
    attr = nt.nodes.new("ShaderNodeAttribute")
    attr.attribute_name = "density"
    mul = nt.nodes.new("ShaderNodeMath")
    mul.operation = "MULTIPLY"
    mul.inputs[1].default_value = 3.5
    em_mul = nt.nodes.new("ShaderNodeMath")
    em_mul.operation = "MULTIPLY"
    em_mul.inputs[1].default_value = 0.52
    pv = nt.nodes.new("ShaderNodeVolumePrincipled")
    pv.inputs["Color"].default_value = (0.985, 0.992, 1.0, 1.0)
    pv.inputs["Anisotropy"].default_value = 0.35
    pv.inputs["Emission Color"].default_value = (0.98, 0.99, 1.0, 1.0)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(attr.outputs["Fac"], mul.inputs[0])
    nt.links.new(mul.outputs["Value"], pv.inputs["Density"])
    nt.links.new(attr.outputs["Fac"], em_mul.inputs[0])
    nt.links.new(em_mul.outputs["Value"], pv.inputs["Emission Strength"])
    nt.links.new(pv.outputs["Volume"], out.inputs["Volume"])
    vobj.data.materials.append(mat)

    verts, tris, quads = density_field_to_polygons(vol, bmin, voxel_size, isovalue=0.20)
    norm_mesh_obj = None
    if len(verts) > 0:
        faces = [tuple(int(i) for i in f) for f in tris]
        faces.extend(tuple(int(i) for i in f) for f in quads)
        nm_mesh = bpy.data.meshes.new(f"{name}_NormMesh")
        nm_mesh.from_pydata(verts.tolist(), [], faces)
        for p in nm_mesh.polygons:
            p.use_smooth = True
        nm_mesh.update()
        norm_mesh_obj = bpy.data.objects.new(f"{name}_NormMesh", nm_mesh)
        bpy.context.scene.collection.objects.link(norm_mesh_obj)
        norm_mesh_obj.hide_render = True
    return vobj, norm_mesh_obj, vol


def cmd_render_sheet(args: argparse.Namespace) -> int:
    import bpy

    cache_dir = Path(args.cache).expanduser().resolve()
    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_sheet"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    meta = json.loads((cache_dir / "stflip_meta.json").read_text())
    dx = float(meta["dx"])
    fnum = args.frame
    fpath = cache_dir / f"stflip_{fnum:06d}.npz"
    ww_path = cache_dir / f"stflip_ww_{fnum:06d}.npz"
    if not fpath.is_file():
        raise SystemExit(f"Missing {fpath}")

    d = np.load(fpath)
    pos = d["positions"].astype(np.float32)
    vel = d["velocities"].astype(np.float32)
    m_pos = (pos[:, 2] >= 2.20) & (pos[:, 2] <= 5.40) & (np.abs(pos[:, 0]) <= 1.55)
    pos = pos[m_pos]
    vel = vel[m_pos]

    wp = np.zeros((0, 3), dtype=np.float32)
    wv = np.zeros((0, 3), dtype=np.float32)
    if ww_path.is_file():
        w = np.load(ww_path)
        if len(w["pos"]) > 0:
            mw = (w["pos"][:, 2] >= 2.20) & (w["pos"][:, 2] <= 5.40) & (np.abs(w["pos"][:, 0]) <= 1.55)
            wp = w["pos"][mw].astype(np.float32)
            wv = w["vel"][mw].astype(np.float32)

    _clear_blender_scene()
    _configure_cycles_optix(samples=args.samples, width=1280, height=1536, denoise=True, volume_bounces=6)
    _setup_bright_sky_and_sun(sky_color=(0.94, 0.96, 1.0), sky_strength=1.35, sun_energy=2.2, fill_energy=120.0)

    mat_water = _make_aerated_waterfall_material()
    mat_ww_beads = _make_whitewater_foam_material(alpha=0.88)
    mat_norm = _make_camera_normal_override_material()

    bpy.ops.mesh.primitive_plane_add(size=8.0, location=(0.0, 0.65, 3.80), rotation=(math.pi * 0.5, 0.0, 0.0))
    bg_plane = bpy.context.active_object
    bg_plane.name = "Sheet_Scatter_Backdrop"
    bg_mat = bpy.data.materials.new("ScatterBackdrop")
    bnt = bg_mat.node_tree
    bnt.nodes.clear()
    b_em = bnt.nodes.new("ShaderNodeEmission")
    # Neutral cool-slate backdrop (NO cyan/turquoise emission that stains aerated whitewater!)
    b_em.inputs["Color"].default_value = (0.56, 0.60, 0.64, 1.0)
    b_em.inputs["Strength"].default_value = 0.62
    b_out = bnt.nodes.new("ShaderNodeOutputMaterial")
    bnt.links.new(b_em.outputs["Emission"], b_out.inputs["Surface"])
    bg_plane.data.materials.append(bg_mat)

    cached_surf = None
    surf_files = sorted(cache_dir.glob(f"stflip_surface_*_{fnum:06d}.npz"))
    if surf_files:
        sd = np.load(surf_files[0])
        origin_offset = np.asarray(meta.get("origin", [0.0, 0.0, 0.0]), dtype=np.float32)
        verts_world = sd["vertices"].astype(np.float32) + origin_offset[None, :]
        cached_surf = (verts_world, sd["triangles"], sd["quads"])
        print(f"[render-sheet] Loaded cached ST-FLIP PAPER_MCF surface: {surf_files[0].name} ({len(cached_surf[0]):,} verts, origin={origin_offset.tolist()})")

    ww_bmin = (-1.55, -1.28, 2.25)
    ww_bmax = (1.55, 0.35, 5.35)
    ww_vol, ww_norm_mesh, ww_vol_arr = _build_whitewater_ribbon_vdb(
        "Sheet_WW_Volume", wp, wv,
        bmin=ww_bmin, bmax=ww_bmax,
        out_vdb=tmp_dir / "sheet_ww.vdb", voxel_size=0.011,
    )
    _build_liquid_mesh_from_particles(
        "Sheet_Liquid", pos, dx=dx, iterations=8, max_voxels=10_000_000,
        material=mat_water, foam_vol=(ww_vol_arr, ww_bmin, ww_bmax), vel=vel, cached_surface=cached_surf,
    )
    # Fine crisp shattering micro-droplets & aerated froth beads for high-shutter texture realism (Tegenungan)
    if len(wp) > 0:
        rng_sh = np.random.default_rng(4242)
        wp_j = wp + 0.022 * rng_sh.normal(size=wp.shape).astype(np.float32)
        wk_sh = np.full(len(wp), 2, dtype=np.uint8)
        _build_whitewater_streak_mesh(
            "Sheet_WW_Beads", wp_j, wv, wk_sh,
            dx=dx * 0.28, material=mat_ww_beads, max_particles=14000, stretch_scale=0.40,
        )

    cam_d = bpy.data.cameras.new("SheetCam")
    cam_d.type = "ORTHO"
    cam_d.ortho_scale = 2.60
    cam_d.sensor_fit = "VERTICAL"
    cam = bpy.data.objects.new("SheetCam", cam_d)
    cam.location = (0.0, -3.5, 3.82)
    cam.rotation_euler = (math.pi * 0.5, 0.0, 0.0)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam

    scene = bpy.context.scene
    scene.view_settings.view_transform = "Standard"
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_depth = "32"
    albedo_raw_path = tmp_dir / "sheet_albedo_raw.exr"
    scene.render.filepath = str(albedo_raw_path)
    t0 = time.monotonic()
    bpy.ops.render.render(write_still=True)
    albedo_hdr = _load_rendered_image_rgba(albedo_raw_path, 1280, 1536)
    # Soft Reinhard tone curve on HDR linear -> sRGB [0..1] preserving highlights without clipping
    rgb_hdr = np.maximum(albedo_hdr[:, :, :3], 0.0)
    rgb_tm = rgb_hdr / (1.0 + 0.45 * rgb_hdr)
    rgb_srgb = np.power(np.clip(rgb_tm, 0.0, 1.0), 1.0 / 2.2)
    albedo_raw = np.dstack([rgb_srgb, np.clip(albedo_hdr[:, :, 3], 0.0, 1.0)]).astype(np.float32)
    print(f"[render-sheet] Cycles OptiX Albedo pass rendered in {time.monotonic() - t0:.1f}s (HDR max={rgb_hdr.max():.2f})")

    ww_vol.hide_render = True
    bg_plane.hide_render = True
    if ww_norm_mesh is not None:
        ww_norm_mesh.hide_render = False
    bpy.context.view_layer.material_override = mat_norm
    scene.cycles.samples = 16
    scene.cycles.use_denoising = False
    scene.view_settings.view_transform = "Raw"
    norm_raw_path = tmp_dir / "sheet_normal_raw.exr"
    scene.render.filepath = str(norm_raw_path)
    t1 = time.monotonic()
    bpy.ops.render.render(write_still=True)
    norm_raw = _load_rendered_image_rgba(norm_raw_path, 1280, 1536)
    print(f"[render-sheet] Cycles OptiX Normal pass rendered in {time.monotonic() - t1:.1f}s")

    # Pass 3: Orthographic 3D ST-FLIP clump elevation pass (forward protrusion along -Y toward camera)
    # Packed into wfall_albedo.dds Alpha (dedicated 8-bit DXT5 alpha block) for real ST-FLIP vertex
    # displacement in vertex_process.glsl and 3-layer parallax thickness in mainWaterfall!
    mat_height = bpy.data.materials.new("STFlipHeightOverride")
    mat_height.use_nodes = True
    hnt = mat_height.node_tree
    hnt.nodes.clear()
    h_geo = hnt.nodes.new("ShaderNodeNewGeometry")
    h_sep = hnt.nodes.new("ShaderNodeSeparateXYZ")
    # Sheet spans Y in [-1.30 .. +0.35]; smaller Y = protruding closer to camera (higher 3D clump).
    h_map = hnt.nodes.new("ShaderNodeMapRange")
    h_map.clamp = True
    h_map.inputs["From Min"].default_value = 0.25
    h_map.inputs["From Max"].default_value = -0.95
    h_map.inputs["To Min"].default_value = 0.0
    h_map.inputs["To Max"].default_value = 1.0
    h_em = hnt.nodes.new("ShaderNodeEmission")
    h_em.inputs["Strength"].default_value = 1.0
    h_out = hnt.nodes.new("ShaderNodeOutputMaterial")
    hnt.links.new(h_geo.outputs["Position"], h_sep.inputs["Vector"])
    hnt.links.new(h_sep.outputs["Y"], h_map.inputs["Value"])
    hnt.links.new(h_map.outputs["Result"], h_em.inputs["Color"])
    hnt.links.new(h_em.outputs["Emission"], h_out.inputs["Surface"])

    bpy.context.view_layer.material_override = mat_height
    scene.cycles.samples = 8
    height_raw_path = tmp_dir / "sheet_height_raw.exr"
    scene.render.filepath = str(height_raw_path)
    t2 = time.monotonic()
    bpy.ops.render.render(write_still=True)
    height_raw = _load_rendered_image_rgba(height_raw_path, 1280, 1536)
    print(f"[render-sheet] Cycles OptiX 3D Height pass rendered in {time.monotonic() - t2:.1f}s")
    h_val = np.where(height_raw[:, :, 3] > 0.1, height_raw[:, :, 0], 0.0).astype(np.float32)

    n_xyz = norm_raw[:, :, :3] * 2.0 - 1.0
    n_alpha = norm_raw[:, :, 3:4]
    flat = np.zeros_like(n_xyz)
    flat[:, :, 2] = 1.0
    n_xyz = np.where(n_alpha > 0.1, n_xyz, flat)
    n_xyz /= np.maximum(np.linalg.norm(n_xyz, axis=2, keepdims=True), 1e-8)

    rgb_raw = albedo_raw[:, :, :3]
    row_mean = rgb_raw.mean(axis=(1, 2), keepdims=True)
    k_sz = 193
    pad_rm = np.pad(row_mean[:, 0, 0], (k_sz // 2, k_sz // 2), mode="edge")
    smooth_rm = np.convolve(pad_rm, np.ones(k_sz, dtype=np.float32) / k_sz, mode="valid")[:, None, None]
    target_rm = float(np.mean(smooth_rm))
    gain_y = np.clip(target_rm / np.maximum(smooth_rm, 0.15), 0.72, 1.38)
    rgb_eq = np.clip(rgb_raw * gain_y, 0.0, 1.0)
    albedo_eq = np.dstack([rgb_eq, h_val])

    albedo_tile = make_seamless_tile_from_overscan(albedo_eq, 1024, 1024, overlap_y=256, overlap_x=256, is_normal=False)
    normal_tile = make_seamless_tile_from_overscan(n_xyz, 1024, 1024, overlap_y=256, overlap_x=256, is_normal=True)

    rgb = albedo_tile[:, :, :3]
    luma = 0.2126 * rgb[:, :, 0] + 0.7152 * rgb[:, :, 1] + 0.0722 * rgb[:, :, 2]
    p_lo, p_hi = float(np.percentile(luma, 3.0)), float(np.percentile(luma, 93.0))
    t_luma = np.clip((luma - p_lo) / max(p_hi - p_lo, 1e-4), 0.0, 1.0)
    # Neutral aerated whitewater contrast: clean cool-grey shadowed troughs (0.32) -> pure bright white foam (0.98)
    target_luma = 0.32 + 0.66 * np.power(t_luma, 0.95)
    # Remove any residual cyan color cast so falling whitewater reads as pure white bubbles/droplets (Latourell/Tegenungan)
    rgb_neutral = np.stack((
        target_luma * (0.975 + 0.025 * t_luma),
        target_luma * (0.988 + 0.012 * t_luma),
        target_luma,
    ), axis=2)
    rgb_final = np.clip(rgb_neutral, 0.0, 0.99).astype(np.float32)

    # Real orthographic ST-FLIP 3D clump height (75% geometric protrusion + 25% foam billow crest),
    # stored in DXT5 alpha [0.08..0.98] for vertex clump displacement & internal 3-layer parallax!
    h_tile = albedo_tile[:, :, 3]
    nz_h = h_tile[h_tile > 0.01]
    if len(nz_h) > 64:
        h_lo, h_hi = float(np.percentile(nz_h, 4.0)), float(np.percentile(nz_h, 96.0))
        h_norm = np.clip((h_tile - h_lo) / max(h_hi - h_lo, 1e-4), 0.0, 1.0)
        h_blend = np.clip(0.75 * h_norm + 0.25 * t_luma, 0.0, 1.0)
    else:
        h_blend = t_luma
    alpha_final = np.clip(0.08 + 0.90 * h_blend, 0.08, 0.98).astype(np.float32)
    albedo_final = np.dstack([rgb_final, alpha_final]).astype(np.float32)
    print(f"[render-sheet] 3D Height alpha stats: mean={alpha_final.mean():.3f}, std={alpha_final.std():.3f}, p10={np.percentile(alpha_final, 10):.3f}, p90={np.percentile(alpha_final, 90):.3f}")

    std_nx = float(np.std(normal_tile[:, :, 0]))
    std_ny = float(np.std(normal_tile[:, :, 1]))
    print(f"[render-sheet] Normal relief std(nx)={std_nx:.4f}, std(ny)={std_ny:.4f}")

    _save_float_rgba_png(out_dir / "wfall_albedo.png", albedo_final)
    np.save(out_dir / "wfall_normal.npy", normal_tile.astype(np.float32))
    # Also save visual normal preview PNG (DXT5nm preview & standard tangent normal)
    norm_vis = np.dstack([np.clip(normal_tile * 0.5 + 0.5, 0.0, 1.0), np.ones((1024, 1024, 1), dtype=np.float32)])
    _save_float_rgba_png(out_dir / "wfall_normal_vis.png", norm_vis)
    print(f"[render-sheet] Saved seamless 1024x1024 wfall_albedo.png & wfall_normal.npy -> {out_dir}")
    return 0


# ---------------------------------------------------------------------------
# Subcommand 4: RENDER-MIST (Cycles Principled Volume with volume_bounces >= 4)
# ---------------------------------------------------------------------------

def _export_stflip_plume_vdb(ww_cache: Path, out_vdb: Path, grid_res: int = 64) -> None:
    """Voxelize real ST-FLIP plunge whitewater plume into a smooth OpenVDB FloatGrid."""
    import openvdb
    frame_re = re.compile(r"stflip_ww_(\d{6})\.npz$")
    ww_files = []
    for p in sorted(ww_cache.glob("stflip_ww_*.npz")):
        m = frame_re.match(p.name)
        if m and int(m.group(1)) >= 75:
            ww_files.append(p)
    pts_list = []
    for p in ww_files[::2]:
        w = np.load(p)
        if len(w["pos"]) > 0:
            wp = w["pos"].astype(np.float32)
            # Plunge mist zone above pool
            m = (wp[:, 2] >= 0.05) & (wp[:, 2] <= 4.5)
            if np.any(m):
                pts_list.append(wp[m])
    vol = np.zeros((grid_res, grid_res, grid_res), dtype=np.float32)
    if pts_list:
        pts = np.concatenate(pts_list, axis=0)
        lo = np.percentile(pts, 4.0, axis=0)
        hi = np.percentile(pts, 96.0, axis=0)
        center = 0.5 * (lo + hi)
        half = max(float(np.max(hi - lo)) * 0.55, 1.5)
        norm = (pts - center[None, :]) / half  # [-1..1]
        idx = np.floor((norm * 0.5 + 0.5) * grid_res).astype(np.int32)
        valid = np.all((idx >= 0) & (idx < grid_res), axis=1)
        idx = idx[valid]
        np.add.at(vol, (idx[:, 0], idx[:, 1], idx[:, 2]), 1.0)
        vol = np.log1p(vol)
        vol /= max(float(np.percentile(vol, 99.0)), 1e-4)
    # Separable 3D Gaussian smooth + radial spherical taper so volume edges stay soft inside [-1, 1]^3
    for axis in range(3):
        vol = 0.25 * np.roll(vol, -1, axis=axis) + 0.5 * vol + 0.25 * np.roll(vol, 1, axis=axis)
    for axis in range(3):
        vol = 0.25 * np.roll(vol, -1, axis=axis) + 0.5 * vol + 0.25 * np.roll(vol, 1, axis=axis)
    g = np.linspace(-1.0, 1.0, grid_res, dtype=np.float32)
    zz, yy, xx = np.meshgrid(g, g, g, indexing="ij")
    # Ellipsoidal taper without a constant 0.35 spherical core floor -> wispy horizontal plume only
    r = np.sqrt(xx * xx + yy * yy + (zz / 0.85) ** 2)
    sph = np.clip((0.90 - r) / 0.45, 0.0, 1.0)
    sph = sph * sph * (3.0 - 2.0 * sph)
    vol = np.clip(vol * sph, 0.0, 1.0).astype(np.float32)

    grid = openvdb.FloatGrid()
    grid.name = "density"
    grid.copyFromArray(vol)
    voxel = 2.0 / float(grid_res)
    tr = openvdb.createLinearTransform(voxelSize=voxel)
    tr.postTranslate((-1.0, -1.0, -1.0))
    grid.transform = tr
    openvdb.write(str(out_vdb), grids=[grid])


def _box_blur_2d(a: np.ndarray, radius: int = 2) -> np.ndarray:
    """Fast separable box blur for optical-flow pre-smoothing and Horn-Schunck averaging."""
    out = a.astype(np.float32, copy=True)
    k = 2 * radius + 1
    for axis in (0, 1):
        pad = [(0, 0)] * out.ndim
        pad[axis] = (radius, radius)
        p = np.pad(out, pad, mode="edge")
        cs = np.cumsum(p, axis=axis)
        if axis == 0:
            out = (cs[k - 1:] - np.concatenate([np.zeros((1,) + out.shape[1:], dtype=np.float32), cs[:-k]], axis=0)) / float(k)
        else:
            out = (cs[:, k - 1:] - np.concatenate([np.zeros((out.shape[0], 1), dtype=np.float32), cs[:, :-k]], axis=1)) / float(k)
    return out.astype(np.float32)


def compute_flipbook_motion_vectors(
    atlas_rgba: np.ndarray,
    grid: int = 8,
    loop: bool = True,
    max_px: float = 8.0,
    iters: int = 24,
) -> tuple[np.ndarray, np.ndarray]:
    """Compute smooth 2D Horn-Schunck optical flow between consecutive flipbook frames.

    Returns (mvx_atlas, mvy_atlas) in [0..1] where 0.5 == zero displacement and
    (val * 2 - 1) * max_px == pixel displacement from frame k to frame k+1.
    """
    H, W = atlas_rgba.shape[:2]
    cell = H // grid
    n_frames = grid * grid
    mvx_atlas = np.full((H, W), 0.5, dtype=np.float32)
    mvy_atlas = np.full((H, W), 0.5, dtype=np.float32)

    fields = []
    alphas = []
    for k in range(n_frames):
        r, c = k // grid, k % grid
        sl = atlas_rgba[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell]
        luma = 0.299 * sl[:, :, 0] + 0.587 * sl[:, :, 1] + 0.114 * sl[:, :, 2]
        a = sl[:, :, 3]
        f = _box_blur_2d(a * (0.45 + 0.55 * luma), radius=2)
        fields.append(f)
        alphas.append(a)

    reg = 0.06  # Horn-Schunck smoothness weight
    for k in range(n_frames):
        if k + 1 < n_frames:
            f0, f1 = fields[k], fields[k + 1]
        elif loop:
            f0, f1 = fields[k], fields[0]
        else:
            continue
        # Central spatial gradients & temporal difference
        ix = 0.5 * (np.roll(f0, -1, axis=1) - np.roll(f0, 1, axis=1)
                    + np.roll(f1, -1, axis=1) - np.roll(f1, 1, axis=1)) * 0.5
        iy = 0.5 * (np.roll(f0, -1, axis=0) - np.roll(f0, 1, axis=0)
                    + np.roll(f1, -1, axis=0) - np.roll(f1, 1, axis=0)) * 0.5
        it = f1 - f0
        denom = reg + ix * ix + iy * iy

        u = np.zeros_like(f0)
        v = np.zeros_like(f0)
        for _ in range(iters):
            u_avg = 0.25 * (np.roll(u, 1, axis=0) + np.roll(u, -1, axis=0)
                            + np.roll(u, 1, axis=1) + np.roll(u, -1, axis=1))
            v_avg = 0.25 * (np.roll(v, 1, axis=0) + np.roll(v, -1, axis=0)
                            + np.roll(v, 1, axis=1) + np.roll(v, -1, axis=1))
            num = ix * u_avg + iy * v_avg + it
            u = u_avg - ix * (num / denom)
            v = v_avg - iy * (num / denom)

        u = _box_blur_2d(u, radius=2)
        v = _box_blur_2d(v, radius=2)
        # Fade flow smoothly to 0 in transparent border regions so cell edges never bleed
        mask = np.clip((alphas[k] - 0.02) / 0.10, 0.0, 1.0)
        mask[:4, :] = 0.0
        mask[-4:, :] = 0.0
        mask[:, :4] = 0.0
        mask[:, -4:] = 0.0
        r, c = k // grid, k % grid
        mvx_atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(0.5 + 0.5 * (u * mask) / max_px, 0.0, 1.0)
        mvy_atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(0.5 + 0.5 * (v * mask) / max_px, 0.0, 1.0)

    return mvx_atlas, mvy_atlas


def _create_six_way_light_rigs(energy: float = 3.0) -> tuple[list, list, list]:
    """Create 2 pure-RGB orthogonal 3-sun rigs for 2-pass 6-Way volumetric lightmap baking.

    Camera looks along +Y in Blender:
      Right (+pfxRight) = +X -> sun shines from +X -> rot = (0, +pi/2, 0)
      Up    (+pfxUp)    = +Z -> sun shines from +Z -> rot = (0, 0, 0)
      Front (+pfxFwd)   = -Y -> sun shines from -Y -> rot = (+pi/2, 0, 0)
      Left  (-pfxRight) = -X -> sun shines from -X -> rot = (0, -pi/2, 0)
      Down  (-pfxUp)    = -Z -> sun shines from -Z -> rot = (pi, 0, 0)
      Back  (-pfxFwd)   = +Y -> sun shines from +Y -> rot = (-pi/2, 0, 0)
    """
    import bpy

    base_lights = [obj for obj in bpy.data.objects if obj.type == "LIGHT"]

    def _add_sun(name: str, color: tuple[float, float, float], rot: tuple[float, float, float]):
        ld = bpy.data.lights.new(name, type="SUN")
        ld.color = color
        ld.energy = energy
        ld.angle = math.radians(18.0)  # Soft volumetric directional cone
        lo = bpy.data.objects.new(name, ld)
        lo.rotation_euler = rot
        lo.hide_render = True
        bpy.context.scene.collection.objects.link(lo)
        return lo

    pos_lights = [
        _add_sun("SixWay_PosX_R", (1.0, 0.0, 0.0), (0.0, 0.5 * math.pi, 0.0)),
        _add_sun("SixWay_PosY_G", (0.0, 1.0, 0.0), (0.0, 0.0, 0.0)),
        _add_sun("SixWay_PosZ_B", (0.0, 0.0, 1.0), (0.5 * math.pi, 0.0, 0.0)),
    ]
    neg_lights = [
        _add_sun("SixWay_NegX_R", (1.0, 0.0, 0.0), (0.0, -0.5 * math.pi, 0.0)),
        _add_sun("SixWay_NegY_G", (0.0, 1.0, 0.0), (math.pi, 0.0, 0.0)),
        _add_sun("SixWay_NegZ_B", (0.0, 0.0, 1.0), (-0.5 * math.pi, 0.0, 0.0)),
    ]
    return base_lights, pos_lights, neg_lights


def _set_six_way_mode(mode: str, base_lights: list, pos_lights: list, neg_lights: list, sky_strength: float) -> None:
    import bpy

    scene = bpy.context.scene
    bg_nodes = [n for n in scene.world.node_tree.nodes if n.type == "BACKGROUND"]
    for lo in base_lights:
        lo.hide_render = (mode != "albedo")
    for lo in pos_lights:
        lo.hide_render = (mode != "pos")
    for lo in neg_lights:
        lo.hide_render = (mode != "neg")
    for bn in bg_nodes:
        bn.inputs["Strength"].default_value = sky_strength if mode == "albedo" else 0.0
    scene.view_settings.view_transform = "Standard" if mode == "albedo" else "Raw"
    if mode == "albedo":
        scene.render.image_settings.file_format = "PNG"
        scene.render.image_settings.color_depth = "8"
    else:
        scene.render.image_settings.file_format = "OPEN_EXR"
        scene.render.image_settings.color_depth = "32"


def _normalize_six_way_atlas(raw_pos: np.ndarray, raw_neg: np.ndarray, atlas_alpha: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Tone-compress linear HDR 6-way irradiance into clean [0.06..0.98] while preserving strong 3D shading."""
    mask = atlas_alpha > 0.08
    all_vals = np.concatenate([raw_pos[mask].ravel(), raw_neg[mask].ravel()]) if np.any(mask) else np.array([1.0], dtype=np.float32)
    p96 = float(np.percentile(all_vals, 96.0)) if len(all_vals) > 32 else 1.0
    scale = 1.0 / max(p96, 1e-4)
    # Soft roll-off curve: preserves deep shadowed undersides (~0.10-0.25) and bright sunlit crests (~0.92-0.98)
    pos_n = np.clip((raw_pos * scale) / (0.65 + 0.42 * raw_pos * scale), 0.0, 0.98)
    neg_n = np.clip((raw_neg * scale) / (0.65 + 0.42 * raw_neg * scale), 0.0, 0.98)
    # Neutral mid-grey (0.5) where fully transparent to avoid DXT5 endpoint bleed across sprite borders
    m3 = (atlas_alpha > 0.01)[:, :, None]
    pos_n = np.where(m3, np.clip(0.06 + 0.92 * pos_n, 0.06, 0.98), 0.5).astype(np.float32)
    neg_n = np.where(m3, np.clip(0.06 + 0.92 * neg_n, 0.06, 0.98), 0.5).astype(np.float32)
    return pos_n, neg_n


def cmd_render_mist(args: argparse.Namespace) -> int:
    import bpy

    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_mist"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    cell = args.cell
    grid = 8
    n_frames = grid * grid

    vdb_path = tmp_dir / "stflip_plume.vdb"
    if args.ww_cache:
        _export_stflip_plume_vdb(Path(args.ww_cache).expanduser().resolve(), vdb_path)

    _clear_blender_scene()
    _configure_cycles_optix(samples=args.samples, width=cell, height=cell, denoise=True, volume_bounces=6)
    _setup_bright_sky_and_sun(sky_color=(0.94, 0.96, 1.0), sky_strength=2.2, sun_energy=3.0,
                              sun_rot=(0.55, 0.10, -0.35))

    # Build horizontally flattened Principled Volume domain (~0.45x Z) for wispy low vapor
    bpy.ops.mesh.primitive_cube_add(size=2.0, location=(0.0, 0.0, 0.0))
    vol_obj = bpy.context.active_object
    vol_obj.name = "Mist_Volume_Domain"
    vol_obj.scale = (1.15, 1.15, 0.45)

    mat = bpy.data.materials.new("MistPrincipledVolume")
    nt = mat.node_tree
    nt.nodes.clear()

    tex_coord = nt.nodes.new("ShaderNodeTexCoord")
    # Smooth radial falloff in local [-1, 1]^3 coords so density hits 0 well inside cube & 2px cell border
    vec_len = nt.nodes.new("ShaderNodeVectorMath")
    vec_len.operation = "LENGTH"
    rad_map = nt.nodes.new("ShaderNodeMapRange")
    rad_map.interpolation_type = "SMOOTHSTEP"
    rad_map.clamp = True
    rad_map.inputs["From Min"].default_value = 0.84
    rad_map.inputs["From Max"].default_value = 0.20
    rad_map.inputs["To Min"].default_value = 0.0
    rad_map.inputs["To Max"].default_value = 1.0

    # Dual 4D Noise nodes with stronger distortion & erosion for torn wispy vapor strands
    noise_a = nt.nodes.new("ShaderNodeTexNoise")
    noise_a.noise_dimensions = "4D"
    noise_a.inputs["Scale"].default_value = 2.8
    noise_a.inputs["Detail"].default_value = 6.0
    noise_a.inputs["Roughness"].default_value = 0.62
    noise_a.inputs["Distortion"].default_value = 0.55

    noise_b = nt.nodes.new("ShaderNodeTexNoise")
    noise_b.noise_dimensions = "4D"
    noise_b.inputs["Scale"].default_value = 6.2
    noise_b.inputs["Detail"].default_value = 5.0
    noise_b.inputs["Roughness"].default_value = 0.58

    map_a = nt.nodes.new("ShaderNodeVectorMath")
    map_a.operation = "ADD"
    map_b = nt.nodes.new("ShaderNodeVectorMath")
    map_b.operation = "ADD"

    # Mix noise A & B -> high-threshold torn density ramp (low optical density <= 0.75)
    mix_n = nt.nodes.new("ShaderNodeMix")
    mix_n.data_type = "FLOAT"
    mix_n.inputs["Factor"].default_value = 0.44

    dens_ramp = nt.nodes.new("ShaderNodeMapRange")
    dens_ramp.interpolation_type = "SMOOTHSTEP"
    dens_ramp.clamp = True
    dens_ramp.inputs["From Min"].default_value = 0.36
    dens_ramp.inputs["From Max"].default_value = 0.72
    dens_ramp.inputs["To Min"].default_value = 0.0
    dens_ramp.inputs["To Max"].default_value = 1.65

    mul_rad = nt.nodes.new("ShaderNodeMath")
    mul_rad.operation = "MULTIPLY"

    pv = nt.nodes.new("ShaderNodeVolumePrincipled")
    pv.inputs["Color"].default_value = (0.97, 0.985, 1.0, 1.0)
    pv.inputs["Anisotropy"].default_value = 0.32
    pv.inputs["Emission Strength"].default_value = 0.0

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    ln = nt.links.new
    ln(tex_coord.outputs["Object"], vec_len.inputs[0])
    ln(vec_len.outputs["Value"], rad_map.inputs["Value"])
    ln(tex_coord.outputs["Object"], map_a.inputs[0])
    ln(tex_coord.outputs["Object"], map_b.inputs[0])
    ln(map_a.outputs["Vector"], noise_a.inputs["Vector"])
    ln(map_b.outputs["Vector"], noise_b.inputs["Vector"])
    ln(noise_a.outputs["Fac"], mix_n.inputs["A"])
    ln(noise_b.outputs["Fac"], mix_n.inputs["B"])
    ln(mix_n.outputs["Result"], dens_ramp.inputs["Value"])
    ln(dens_ramp.outputs["Result"], mul_rad.inputs[0])
    ln(rad_map.outputs["Result"], mul_rad.inputs[1])
    ln(mul_rad.outputs["Value"], pv.inputs["Density"])
    ln(pv.outputs["Volume"], out.inputs["Volume"])
    vol_obj.data.materials.append(mat)

    # Attach real ST-FLIP VDB plume volume eroded by 4D noise, flattened (~0.45x Z), capped <= 0.75
    vdb_noise_a = None
    vdb_map_a = None
    if vdb_path.is_file():
        bpy.ops.object.volume_import(filepath=str(vdb_path))
        vdb_obj = bpy.context.active_object
        vdb_obj.name = "STFLIP_Plume_VDB"
        vdb_obj.scale = (1.10, 1.10, 0.45)
        vdb_mat = bpy.data.materials.new("VdbPlumeMat")
        vnt = vdb_mat.node_tree
        vnt.nodes.clear()
        v_tc = vnt.nodes.new("ShaderNodeTexCoord")
        vdb_map_a = vnt.nodes.new("ShaderNodeVectorMath")
        vdb_map_a.operation = "ADD"
        vdb_noise_a = vnt.nodes.new("ShaderNodeTexNoise")
        vdb_noise_a.noise_dimensions = "4D"
        vdb_noise_a.inputs["Scale"].default_value = 3.2
        vdb_noise_a.inputs["Detail"].default_value = 5.0
        vdb_noise_a.inputs["Roughness"].default_value = 0.60
        vdb_noise_a.inputs["Distortion"].default_value = 0.50
        v_erode = vnt.nodes.new("ShaderNodeMapRange")
        v_erode.interpolation_type = "SMOOTHSTEP"
        v_erode.clamp = True
        v_erode.inputs["From Min"].default_value = 0.44
        v_erode.inputs["From Max"].default_value = 0.78
        v_erode.inputs["To Min"].default_value = 0.0
        v_erode.inputs["To Max"].default_value = 1.0
        v_attr = vnt.nodes.new("ShaderNodeAttribute")
        v_attr.attribute_name = "density"
        v_mod = vnt.nodes.new("ShaderNodeMath")
        v_mod.operation = "MULTIPLY"
        v_mul = vnt.nodes.new("ShaderNodeMath")
        v_mul.operation = "MULTIPLY"
        v_mul.inputs[1].default_value = 1.15
        v_pv = vnt.nodes.new("ShaderNodeVolumePrincipled")
        v_pv.inputs["Color"].default_value = (0.97, 0.985, 1.0, 1.0)
        v_pv.inputs["Anisotropy"].default_value = 0.32
        v_out = vnt.nodes.new("ShaderNodeOutputMaterial")
        vnt.links.new(v_tc.outputs["Object"], vdb_map_a.inputs[0])
        vnt.links.new(vdb_map_a.outputs["Vector"], vdb_noise_a.inputs["Vector"])
        vnt.links.new(vdb_noise_a.outputs["Fac"], v_erode.inputs["Value"])
        vnt.links.new(v_attr.outputs["Fac"], v_mod.inputs[0])
        vnt.links.new(v_erode.outputs["Result"], v_mod.inputs[1])
        vnt.links.new(v_mod.outputs["Value"], v_mul.inputs[0])
        vnt.links.new(v_mul.outputs["Value"], v_pv.inputs["Density"])
        vnt.links.new(v_pv.outputs["Volume"], v_out.inputs["Volume"])
        vdb_obj.data.materials.append(vdb_mat)

    cam_d = bpy.data.cameras.new("MistCam")
    cam_d.type = "ORTHO"
    cam_d.ortho_scale = 2.05
    cam = bpy.data.objects.new("MistCam", cam_d)
    cam.location = (0.0, -3.5, 0.0)
    cam.rotation_euler = (math.pi * 0.5, 0.0, 0.0)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam

    bpy.context.scene.view_settings.view_transform = "Standard"
    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    six_way = bool(getattr(args, "six_way", False))
    atlas_pos = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    atlas_neg = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    base_lights, pos_lights, neg_lights = _create_six_way_light_rigs(energy=3.2) if six_way else ([], [], [])
    t0 = time.monotonic()

    for k in range(n_frames):
        ang = 2.0 * math.pi * (float(k) / float(n_frames))
        # Circular path in 4D noise (W, Z) -> 100% seamless loop back to frame 0!
        noise_a.inputs["W"].default_value = 0.85 * math.cos(ang)
        noise_b.inputs["W"].default_value = 1.15 * math.sin(ang)
        map_a.inputs[1].default_value = (0.34 * math.sin(ang), 0.24 * math.cos(ang), -0.22 * math.sin(ang))
        map_b.inputs[1].default_value = (-0.28 * math.cos(ang), 0.20 * math.sin(ang), -0.28 * math.cos(ang))
        if vdb_noise_a is not None and vdb_map_a is not None:
            vdb_noise_a.inputs["W"].default_value = 0.95 * math.cos(ang)
            vdb_map_a.inputs[1].default_value = (0.30 * math.sin(ang), 0.22 * math.cos(ang), -0.20 * math.sin(ang))

        if six_way:
            _set_six_way_mode("albedo", base_lights, pos_lights, neg_lights, sky_strength=2.2)
            bpy.context.scene.cycles.samples = args.samples
        cell_path = tmp_dir / f"mist_{k:02d}.png"
        bpy.context.scene.render.filepath = str(cell_path)
        bpy.ops.render.render(write_still=True)
        arr = _load_rendered_image_rgba(cell_path, cell, cell)
        # Gentle 1-pixel kernel smooth to eliminate Monte Carlo volume grain on soft edges
        arr = (
            0.50 * arr
            + 0.125 * (np.roll(arr, 1, axis=0) + np.roll(arr, -1, axis=0)
                       + np.roll(arr, 1, axis=1) + np.roll(arr, -1, axis=1))
        ).astype(np.float32)
        # Keep RGB bright neutral white/off-white (~0.90..0.99) for runtime irradiance tinting
        arr[:, :, :3] = np.clip(0.90 + 0.10 * arr[:, :, :3], 0.88, 0.99)
        # Boost wispy texture alpha into healthy [0..0.72] range for clean DXT5 precision;
        # runtime screen opacity (~0.12-0.20) is controlled by visAlphaStart in particles.d.
        a_pk = float(np.percentile(arr[:, :, 3], 99.0))
        if a_pk > 0.02:
            arr[:, :, 3] = np.clip(arr[:, :, 3] * (0.68 / max(a_pk, 0.12)), 0.0, 0.78)
        r, c = k // grid, k % grid
        atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = arr

        if six_way:
            bpy.context.scene.cycles.samples = max(16, args.samples // 2)
            for mode_name, target_atlas in (("pos", atlas_pos), ("neg", atlas_neg)):
                _set_six_way_mode(mode_name, base_lights, pos_lights, neg_lights, sky_strength=2.2)
                sw_path = tmp_dir / f"mist_{mode_name}_{k:02d}.exr"
                bpy.context.scene.render.filepath = str(sw_path)
                bpy.ops.render.render(write_still=True)
                sw = np.maximum(_load_rendered_image_rgba(sw_path, cell, cell)[:, :, :3], 0.0)
                sw = (0.50 * sw + 0.125 * (np.roll(sw, 1, axis=0) + np.roll(sw, -1, axis=0)
                                           + np.roll(sw, 1, axis=1) + np.roll(sw, -1, axis=1))).astype(np.float32)
                target_atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = sw

    atlas = enforce_flipbook_cell_border_alpha_zero(atlas, grid=grid, border_px=2, feather_px=6)
    _save_float_rgba_png(out_dir / "wfall_mist_fb.png", atlas)
    if six_way:
        pos_rgb, neg_rgb = _normalize_six_way_atlas(atlas_pos, atlas_neg, atlas[:, :, 3])
        mvx, mvy = compute_flipbook_motion_vectors(atlas, grid=grid, loop=True, max_px=8.0)
        _save_float_rgba_png(out_dir / "wfall_mist_6way_pos.png", np.dstack([pos_rgb, mvx]))
        _save_float_rgba_png(out_dir / "wfall_mist_6way_neg.png", np.dstack([neg_rgb, mvy]))
        print(f"[render-mist] Saved 6-Way Lightmaps + Optical-Flow MV (pos mean={pos_rgb.mean():.3f}, neg mean={neg_rgb.mean():.3f})")
    print(f"[render-mist] Rendered 64 Principled Volume frames (volume_bounces=6, six_way={six_way}) in {time.monotonic() - t0:.1f}s")
    return 0


# ---------------------------------------------------------------------------
# Subcommand 5: RENDER-SPLASH (Cycles OptiX 64 frames from ST-FLIP splash burst)
# ---------------------------------------------------------------------------

def cmd_render_splash(args: argparse.Namespace) -> int:
    import bpy

    cache_dir = Path(args.cache).expanduser().resolve()
    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_splash"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    meta = json.loads((cache_dir / "stflip_meta.json").read_text())
    dx = float(meta["dx"])
    frame_re = re.compile(r"stflip_(\d{6})\.npz$")
    all_frames = []
    for p in sorted(cache_dir.glob("stflip_*.npz")):
        m = frame_re.match(p.name)
        if m:
            all_frames.append((int(m.group(1)), p))
    if not all_frames:
        raise SystemExit(f"No stflip_NNNNNN.npz found in {cache_dir}")

    # Sample 64 frames spanning lush eruption through billowing shatter (avoid thin hollow tail legs)
    onset = min(args.start_frame, max(0, len(all_frames) - 16))
    end_idx = min(onset + 34, len(all_frames) - 1)
    idxs = np.rint(np.linspace(onset, end_idx, 64)).astype(int)
    selected = [all_frames[int(i)] for i in idxs]

    cell = args.cell
    grid = 8
    _clear_blender_scene()
    _configure_cycles_optix(samples=args.samples, width=cell, height=cell, denoise=True, volume_bounces=2)
    bpy.context.scene.cycles.film_transparent_glass = True
    _setup_bright_sky_and_sun(sky_color=(0.86, 0.94, 1.0), sky_strength=1.45, sun_energy=2.4, fill_energy=80.0)

    mat_ww = _make_whitewater_foam_material(alpha=0.88)
    mat_froth = _make_whitewater_foam_material(alpha=0.46)
    mat_puff = _make_whitewater_foam_material(alpha=0.22)

    cam_d = bpy.data.cameras.new("SplashCam")
    cam_d.type = "ORTHO"
    cam_d.ortho_scale = 2.45
    cam = bpy.data.objects.new("SplashCam", cam_d)
    # Framed on wide billowing splash crown; bottom edge at z=+0.10 so base feathers softly with ZERO floor cut!
    cam.location = (0.0, -4.5, 0.88)
    cam.rotation_euler = (math.pi * 0.5, 0.0, 0.0)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam
    bpy.context.scene.view_settings.view_transform = "Standard"

    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    six_way = bool(getattr(args, "six_way", False))
    atlas_pos = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    atlas_neg = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    base_lights, pos_lights, neg_lights = _create_six_way_light_rigs(energy=2.6) if six_way else ([], [], [])
    t0 = time.monotonic()

    # Smooth radial & bottom-edge feather mask so splash puffs NEVER show a hard horizontal floor cut
    yy = np.linspace(0.0, 1.0, cell, dtype=np.float32)[:, None]  # 0=top, 1=bottom
    xx = np.linspace(-1.0, 1.0, cell, dtype=np.float32)[None, :]
    bottom_fade = np.clip((0.96 - yy) / 0.22, 0.0, 1.0)
    side_fade = np.clip((0.97 - np.abs(xx)) / 0.18, 0.0, 1.0)
    top_fade = np.clip((yy - 0.03) / 0.14, 0.0, 1.0)
    cell_feather = (bottom_fade * side_fade * top_fade).astype(np.float32)

    # Wide amorphous billowing whitewater splash (3-scale spray + froth + soft core vapor; ZERO A-frame tent!)
    az = math.radians(52.0)
    ca, sa = math.cos(az), math.sin(az)

    for k, (fnum, fpath) in enumerate(selected):
        for obj in list(bpy.data.objects):
            if obj.name.startswith("Splash_Frame_"):
                bpy.data.objects.remove(obj, do_unlink=True)
        for m in list(bpy.data.meshes):
            if m.name.startswith("Splash_Frame_"):
                bpy.data.meshes.remove(m, do_unlink=True)

        d = np.load(fpath)
        pos = d["positions"].astype(np.float32)
        vel = d["velocities"].astype(np.float32)
        r_xy = np.hypot(pos[:, 0], pos[:, 1])
        spd = np.linalg.norm(vel, axis=1)

        # Wide billowing whitewater crown & airborne droplets
        m_fast = (pos[:, 2] > 0.12) & (pos[:, 2] < 3.45) & (r_xy < 1.65) & (vel[:, 2] > -1.65) & (spd > 1.05)
        fast_pos = pos[m_fast] if np.any(m_fast) else np.zeros((0, 3), dtype=np.float32)
        fast_vel = vel[m_fast] if np.any(m_fast) else np.zeros((0, 3), dtype=np.float32)

        all_p = [fast_pos] if len(fast_pos) > 0 else []
        all_v = [fast_vel] if len(fast_vel) > 0 else []
        all_k = [np.full(len(fast_pos), 2, dtype=np.uint8)] if len(fast_pos) > 0 else []

        ww_path = cache_dir / f"stflip_ww_{fnum:06d}.npz"
        if ww_path.is_file():
            w = np.load(ww_path)
            if len(w["pos"]) > 0:
                wp = w["pos"].astype(np.float32)
                wv = w["vel"].astype(np.float32)
                wk = w["kind"].astype(np.uint8)
                wr = np.hypot(wp[:, 0], wp[:, 1])
                mw = (wp[:, 2] > 0.10) & (wp[:, 2] < 3.45) & (wr < 1.65) & (wv[:, 2] > -2.6)
                if np.any(mw):
                    all_p.append(wp[mw])
                    all_v.append(wv[mw])
                    all_k.append(wk[mw])

        if all_p:
            cp = np.concatenate(all_p, axis=0)
            cv = np.concatenate(all_v, axis=0)
            ck = np.concatenate(all_k, axis=0)
            # Rotate around Z, widen horizontally & soften vertical aspect (0.68x Z) so splash bursts look
            # like broad, turbulent plunge-pool foam swells rather than tall pointy tents/arches.
            rx = (cp[:, 0] * ca - cp[:, 1] * sa) * 1.18
            ry = (cp[:, 0] * sa + cp[:, 1] * ca) * 1.18
            rz = cp[:, 2] * 0.68
            vx = cv[:, 0] * ca - cv[:, 1] * sa
            vy = cv[:, 0] * sa + cv[:, 1] * ca
            cp = np.stack((rx, ry, rz), axis=1)
            cv = np.stack((vx, vy, cv[:, 2] * 0.72), axis=1)
            phase = float(k) * 0.09
            warp_x = 0.14 * np.sin(cp[:, 2] * 3.6 + cp[:, 0] * 2.2 + phase) + 0.08 * np.cos(cp[:, 1] * 4.1 - phase)
            warp_z = 0.09 * np.cos(cp[:, 0] * 3.5 + cp[:, 2] * 2.6 - phase)
            cp[:, 0] += warp_x
            cp[:, 2] += warp_z
            rng_j = np.random.default_rng(1337 + k)
            # Layer 1: Crisp shattering spray droplets & fine tendrils
            cp_spray = cp + 0.048 * rng_j.normal(size=cp.shape).astype(np.float32)
            _build_whitewater_streak_mesh(
                f"Splash_Frame_WW_{k}", cp_spray, cv, ck,
                dx=dx * 0.34, material=mat_ww, max_particles=16000, stretch_scale=0.52,
            )
            # Layer 2: Soft translucent frothy foam shreds bridging gaps
            if len(cp) > 120:
                stride_f = max(1, len(cp) // 4200)
                cp_f = cp[::stride_f] + 0.095 * rng_j.normal(size=cp[::stride_f].shape).astype(np.float32)
                cv_f = cv[::stride_f]
                ck_f = ck[::stride_f]
                _build_whitewater_streak_mesh(
                    f"Splash_Frame_Froth_{k}", cp_f, cv_f, ck_f,
                    dx=dx * 0.74, material=mat_froth, max_particles=4200, stretch_scale=0.28,
                )
            # Layer 3: Airy inner vapor puffs filling any hollow tent core cleanly
            if len(cp) > 80:
                stride_p = max(1, len(cp) // 1200)
                cp_p = cp[::stride_p] * np.array([0.82, 0.82, 0.86], dtype=np.float32) + 0.13 * rng_j.normal(size=cp[::stride_p].shape).astype(np.float32)
                cv_p = cv[::stride_p]
                ck_p = ck[::stride_p]
                _build_whitewater_streak_mesh(
                    f"Splash_Frame_Puff_{k}", cp_p, cv_p, ck_p,
                    dx=dx * 1.12, material=mat_puff, max_particles=1200, stretch_scale=0.14,
                )

        if six_way:
            _set_six_way_mode("albedo", base_lights, pos_lights, neg_lights, sky_strength=1.45)
            bpy.context.scene.cycles.samples = args.samples
        cell_path = tmp_dir / f"splash_{k:02d}.png"
        bpy.context.scene.render.filepath = str(cell_path)
        bpy.ops.render.render(write_still=True)
        arr = _load_rendered_image_rgba(cell_path, cell, cell)
        t_in = min(1.0, (k + 1) / 5.0)
        t_out = (1.0 - max(0.0, (k - 40) / 23.0)) ** 1.35
        arr[:, :, 3] *= (t_in * t_out) * cell_feather
        r, c = k // grid, k % grid
        atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = arr

        if six_way:
            bpy.context.scene.cycles.samples = max(12, args.samples // 2)
            for mode_name, target_atlas in (("pos", atlas_pos), ("neg", atlas_neg)):
                _set_six_way_mode(mode_name, base_lights, pos_lights, neg_lights, sky_strength=1.45)
                sw_path = tmp_dir / f"splash_{mode_name}_{k:02d}.exr"
                bpy.context.scene.render.filepath = str(sw_path)
                bpy.ops.render.render(write_still=True)
                sw = np.maximum(_load_rendered_image_rgba(sw_path, cell, cell)[:, :, :3], 0.0)
                target_atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = sw

    atlas = enforce_flipbook_cell_border_alpha_zero(atlas, grid=grid, border_px=2, feather_px=6)
    _save_float_rgba_png(out_dir / "wfall_splash_fb.png", atlas)
    if six_way:
        pos_rgb, neg_rgb = _normalize_six_way_atlas(atlas_pos, atlas_neg, atlas[:, :, 3])
        mvx, mvy = compute_flipbook_motion_vectors(atlas, grid=grid, loop=False, max_px=8.0)
        _save_float_rgba_png(out_dir / "wfall_splash_6way_pos.png", np.dstack([pos_rgb, mvx]))
        _save_float_rgba_png(out_dir / "wfall_splash_6way_neg.png", np.dstack([neg_rgb, mvy]))
        print(f"[render-splash] Saved 6-Way Lightmaps + Optical-Flow MV (pos mean={pos_rgb.mean():.3f}, neg mean={neg_rgb.mean():.3f})")
    print(f"[render-splash] Rendered 64 Cycles OptiX sharp liquid ST-FLIP splash frames (six_way={six_way}) in {time.monotonic() - t0:.1f}s")
    return 0


# ---------------------------------------------------------------------------
# Subcommand 6: RENDER-CASCADE (Cycles OptiX 64 frames from ST-FLIP falling clusters)
# ---------------------------------------------------------------------------

def cmd_render_wisp(args: argparse.Namespace) -> int:
    """Render 64-frame looping 6-Way + Optical-Flow MV elongated torn spray wisps (Principled Volume).

    Designed for VELO-aligned edge-shedding spray plumes (OWN_WFALL_EDGE_WISP) tearing off the lower
    60% of the waterfall columns — feathery, vertically stretched mist ribbons with ZERO dot confetti.
    """
    import bpy

    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_wisp"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    cell = args.cell
    grid = 8
    n_frames = grid * grid

    _clear_blender_scene()
    _configure_cycles_optix(samples=args.samples, width=cell, height=cell, denoise=True, volume_bounces=4)
    _setup_bright_sky_and_sun(sky_color=(0.95, 0.97, 1.0), sky_strength=2.1, sun_energy=3.0,
                              sun_rot=(0.55, 0.10, -0.35))

    # Vertically elongated tapered plume volume (height ~2.1x width) for VELO-aligned falling spray ribbons
    bpy.ops.mesh.primitive_cube_add(size=2.0, location=(0.0, 0.0, 0.0))
    vol_obj = bpy.context.active_object
    vol_obj.name = "Wisp_Volume_Domain"
    vol_obj.scale = (0.62, 0.62, 1.15)

    mat = bpy.data.materials.new("WispPrincipledVolume")
    nt = mat.node_tree
    nt.nodes.clear()

    tex_coord = nt.nodes.new("ShaderNodeTexCoord")
    # Ellipsoidal radial fade so density reaches 0 cleanly inside domain & 2px cell border
    vec_len = nt.nodes.new("ShaderNodeVectorMath")
    vec_len.operation = "LENGTH"
    rad_map = nt.nodes.new("ShaderNodeMapRange")
    rad_map.interpolation_type = "SMOOTHSTEP"
    rad_map.clamp = True
    rad_map.inputs["From Min"].default_value = 0.86
    rad_map.inputs["From Max"].default_value = 0.16
    rad_map.inputs["To Min"].default_value = 0.0
    rad_map.inputs["To Max"].default_value = 1.0

    # Stretch noise coordinates along Z so wisps tear into vertical falling tendrils
    scale_v = nt.nodes.new("ShaderNodeVectorMath")
    scale_v.operation = "MULTIPLY"
    scale_v.inputs[1].default_value = (1.65, 1.65, 0.42)

    map_a = nt.nodes.new("ShaderNodeVectorMath")
    map_a.operation = "ADD"
    map_b = nt.nodes.new("ShaderNodeVectorMath")
    map_b.operation = "ADD"

    noise_a = nt.nodes.new("ShaderNodeTexNoise")
    noise_a.noise_dimensions = "4D"
    noise_a.inputs["Scale"].default_value = 2.6
    noise_a.inputs["Detail"].default_value = 6.0
    noise_a.inputs["Roughness"].default_value = 0.64
    noise_a.inputs["Distortion"].default_value = 0.85

    noise_b = nt.nodes.new("ShaderNodeTexNoise")
    noise_b.noise_dimensions = "4D"
    noise_b.inputs["Scale"].default_value = 5.4
    noise_b.inputs["Detail"].default_value = 5.0
    noise_b.inputs["Roughness"].default_value = 0.60

    mix_n = nt.nodes.new("ShaderNodeMix")
    mix_n.data_type = "FLOAT"
    mix_n.inputs["Factor"].default_value = 0.45

    dens_ramp = nt.nodes.new("ShaderNodeMapRange")
    dens_ramp.interpolation_type = "SMOOTHSTEP"
    dens_ramp.clamp = True
    dens_ramp.inputs["From Min"].default_value = 0.42
    dens_ramp.inputs["From Max"].default_value = 0.78
    dens_ramp.inputs["To Min"].default_value = 0.0
    dens_ramp.inputs["To Max"].default_value = 2.15

    mul_rad = nt.nodes.new("ShaderNodeMath")
    mul_rad.operation = "MULTIPLY"

    pv = nt.nodes.new("ShaderNodeVolumePrincipled")
    pv.inputs["Color"].default_value = (0.97, 0.985, 1.0, 1.0)
    pv.inputs["Anisotropy"].default_value = 0.36
    pv.inputs["Emission Strength"].default_value = 0.0

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    ln = nt.links.new
    ln(tex_coord.outputs["Object"], vec_len.inputs[0])
    ln(vec_len.outputs["Value"], rad_map.inputs["Value"])
    ln(tex_coord.outputs["Object"], scale_v.inputs[0])
    ln(scale_v.outputs["Vector"], map_a.inputs[0])
    ln(scale_v.outputs["Vector"], map_b.inputs[0])
    ln(map_a.outputs["Vector"], noise_a.inputs["Vector"])
    ln(map_b.outputs["Vector"], noise_b.inputs["Vector"])
    ln(noise_a.outputs["Fac"], mix_n.inputs["A"])
    ln(noise_b.outputs["Fac"], mix_n.inputs["B"])
    ln(mix_n.outputs["Result"], dens_ramp.inputs["Value"])
    ln(dens_ramp.outputs["Result"], mul_rad.inputs[0])
    ln(rad_map.outputs["Result"], mul_rad.inputs[1])
    ln(mul_rad.outputs["Value"], pv.inputs["Density"])
    ln(pv.outputs["Volume"], out.inputs["Volume"])
    vol_obj.data.materials.append(mat)

    cam_d = bpy.data.cameras.new("WispCam")
    cam_d.type = "ORTHO"
    cam_d.ortho_scale = 2.25
    cam = bpy.data.objects.new("WispCam", cam_d)
    cam.location = (0.0, -3.5, 0.0)
    cam.rotation_euler = (math.pi * 0.5, 0.0, 0.0)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam

    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_pos = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32)
    atlas_neg = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32)
    base_lights, pos_lights, neg_lights = _create_six_way_light_rigs(energy=3.2)
    t0 = time.monotonic()

    for k in range(n_frames):
        ang = 2.0 * math.pi * (float(k) / float(n_frames))
        # Circular 4D loop with downward-streaming phase feel
        noise_a.inputs["W"].default_value = 1.05 * math.cos(ang)
        noise_b.inputs["W"].default_value = 1.35 * math.sin(ang)
        map_a.inputs[1].default_value = (0.22 * math.sin(ang), 0.18 * math.cos(ang), 0.55 * math.sin(ang))
        map_b.inputs[1].default_value = (-0.20 * math.cos(ang), 0.16 * math.sin(ang), 0.48 * math.cos(ang))

        _set_six_way_mode("albedo", base_lights, pos_lights, neg_lights, sky_strength=2.1)
        bpy.context.scene.cycles.samples = args.samples
        cell_path = tmp_dir / f"wisp_{k:02d}.png"
        bpy.context.scene.render.filepath = str(cell_path)
        bpy.ops.render.render(write_still=True)
        arr = _load_rendered_image_rgba(cell_path, cell, cell)
        arr = (0.50 * arr + 0.125 * (np.roll(arr, 1, axis=0) + np.roll(arr, -1, axis=0)
                                     + np.roll(arr, 1, axis=1) + np.roll(arr, -1, axis=1))).astype(np.float32)
        arr[:, :, :3] = np.clip(0.92 + 0.08 * arr[:, :, :3], 0.90, 0.99)
        a_pk = float(np.percentile(arr[:, :, 3], 99.0))
        if a_pk > 0.02:
            arr[:, :, 3] = np.clip(arr[:, :, 3] * (0.74 / max(a_pk, 0.14)), 0.0, 0.82)
        r, c = k // grid, k % grid
        atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = arr

        bpy.context.scene.cycles.samples = max(14, args.samples // 2)
        for mode_name, target_atlas in (("pos", atlas_pos), ("neg", atlas_neg)):
            _set_six_way_mode(mode_name, base_lights, pos_lights, neg_lights, sky_strength=2.1)
            sw_path = tmp_dir / f"wisp_{mode_name}_{k:02d}.exr"
            bpy.context.scene.render.filepath = str(sw_path)
            bpy.ops.render.render(write_still=True)
            sw = np.maximum(_load_rendered_image_rgba(sw_path, cell, cell)[:, :, :3], 0.0)
            sw = (0.50 * sw + 0.125 * (np.roll(sw, 1, axis=0) + np.roll(sw, -1, axis=0)
                                       + np.roll(sw, 1, axis=1) + np.roll(sw, -1, axis=1))).astype(np.float32)
            target_atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = sw

    atlas = enforce_flipbook_cell_border_alpha_zero(atlas, grid=grid, border_px=2, feather_px=6)
    _save_float_rgba_png(out_dir / "wfall_wisp_fb.png", atlas)
    pos_rgb, neg_rgb = _normalize_six_way_atlas(atlas_pos, atlas_neg, atlas[:, :, 3])
    mvx, mvy = compute_flipbook_motion_vectors(atlas, grid=grid, loop=True, max_px=8.0)
    _save_float_rgba_png(out_dir / "wfall_wisp_6way_pos.png", np.dstack([pos_rgb, mvx]))
    _save_float_rgba_png(out_dir / "wfall_wisp_6way_neg.png", np.dstack([neg_rgb, mvy]))
    print(f"[render-wisp] Rendered 64 6-Way + MV spray wisp frames in {time.monotonic() - t0:.1f}s "
          f"(pos mean={pos_rgb.mean():.3f}, neg mean={neg_rgb.mean():.3f})")
    return 0


def cmd_render_cascade(args: argparse.Namespace) -> int:
    import bpy

    cache_dir = Path(args.cache).expanduser().resolve()
    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_cascade"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    meta = json.loads((cache_dir / "stflip_meta.json").read_text())
    dx = float(meta["dx"])
    frame_re = re.compile(r"stflip_(\d{6})\.npz$")
    all_frames = []
    for p in sorted(cache_dir.glob("stflip_*.npz")):
        m = frame_re.match(p.name)
        if m:
            all_frames.append((int(m.group(1)), p))
    if not all_frames:
        raise SystemExit(f"No stflip_NNNNNN.npz found in {cache_dir}")

    # Sample 64 frames from the tearing/falling cascade phase (skipping un-broken solid block 0..39)
    lo_idx = min(40, max(0, len(all_frames) - 10))
    hi_idx = len(all_frames) - 1
    idxs = np.rint(np.linspace(lo_idx, hi_idx, 64)).astype(int)
    selected = [all_frames[int(i)] for i in idxs]

    cell = args.cell
    grid = 8
    _clear_blender_scene()
    _configure_cycles_optix(samples=args.samples, width=cell, height=cell, denoise=True)
    _setup_bright_sky_and_sun(sky_color=(0.74, 0.88, 0.96), sky_strength=0.95, sun_energy=2.0, fill_energy=45.0)

    # Use refractive aerated liquid shader so falling clusters look glassy & frothy, not flat white blocks!
    mat_liq = _make_refractive_splash_material()
    mat_ww = _make_whitewater_foam_material(alpha=0.92)

    cam_d = bpy.data.cameras.new("CascadeCam")
    cam_d.type = "ORTHO"
    cam_d.ortho_scale = 3.25
    cam = bpy.data.objects.new("CascadeCam", cam_d)
    cam.location = (0.0, -4.0, 3.20)
    cam.rotation_euler = (math.pi * 0.5, 0.0, 0.0)
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam
    bpy.context.scene.view_settings.view_transform = "Standard"

    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    six_way = bool(getattr(args, "six_way", False))
    atlas_pos = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    atlas_neg = np.zeros((grid * cell, grid * cell, 3), dtype=np.float32) if six_way else None
    base_lights, pos_lights, neg_lights = _create_six_way_light_rigs(energy=2.6) if six_way else ([], [], [])
    t0 = time.monotonic()

    for k, (fnum, fpath) in enumerate(selected):
        for obj in list(bpy.data.objects):
            if obj.name.startswith("Cascade_Frame_"):
                bpy.data.objects.remove(obj, do_unlink=True)
        for m in list(bpy.data.meshes):
            if m.name.startswith("Cascade_Frame_"):
                bpy.data.meshes.remove(m, do_unlink=True)

        d = np.load(fpath)
        pos = d["positions"].astype(np.float32)
        vel = d["velocities"].astype(np.float32)
        # Keep free-falling cluster below splitter lip (Z < 4.55) and above bottom outflow (Z > 0.50)
        m_liq = (pos[:, 2] >= 0.50) & (pos[:, 2] <= 4.55) & (np.abs(pos[:, 0]) < 1.35)
        if np.any(m_liq):
            # Smoothly track cluster center-of-mass vertically as it tears & falls
            z_com = float(np.median(pos[m_liq, 2]))
            cam.location.z = max(1.65, min(3.70, z_com))

        wp = np.zeros((0, 3), dtype=np.float32)
        wv = np.zeros((0, 3), dtype=np.float32)
        wk = np.zeros((0,), dtype=np.uint8)
        ww_path = cache_dir / f"stflip_ww_{fnum:06d}.npz"
        if ww_path.is_file():
            w = np.load(ww_path)
            if len(w["pos"]) > 0:
                mw = (w["pos"][:, 2] >= 0.50) & (w["pos"][:, 2] <= 4.55) & (np.abs(w["pos"][:, 0]) < 1.35)
                wp = w["pos"][mw].astype(np.float32)
                wv = w["vel"][mw].astype(np.float32)
                wk = w["kind"][mw].astype(np.uint8)

        _build_liquid_mesh_from_particles(
            f"Cascade_Frame_Liq_{k}", pos[m_liq], dx=dx, iterations=8,
            max_voxels=6_000_000, material=mat_liq,
        )
        _build_whitewater_streak_mesh(
            f"Cascade_Frame_WW_{k}", wp, wv, wk,
            dx=dx, material=mat_ww, max_particles=12000, stretch_scale=1.25,
        )

        cell_path = tmp_dir / f"cascade_{k:02d}.png"
        bpy.context.scene.render.filepath = str(cell_path)
        bpy.ops.render.render(write_still=True)
        arr = _load_rendered_image_rgba(cell_path, cell, cell)
        t_in = min(1.0, (k + 1) / 4.0)
        t_out = 1.0 - max(0.0, (k - 52) / 11.0)
        arr[:, :, 3] *= (t_in * t_out)
        r, c = k // grid, k % grid
        atlas[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = arr

    atlas = enforce_flipbook_cell_border_alpha_zero(atlas, grid=grid, border_px=2, feather_px=5)
    _save_float_rgba_png(out_dir / "wfall_cascade_fb.png", atlas)
    print(f"[render-cascade] Rendered 64 Cycles OptiX ST-FLIP cascade frames in {time.monotonic() - t0:.1f}s")
    return 0


# ---------------------------------------------------------------------------
# Subcommand 7 & 8: MAKE-CONTACTS & PACK-DDS (Pure NumPy + Pillow, NO staging JSONs!)
# ---------------------------------------------------------------------------

def cmd_make_contacts(args: argparse.Namespace) -> int:
    from PIL import Image, ImageDraw

    in_dir = Path(args.input).expanduser().resolve()
    out_dir = Path(args.out).expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Sheet contact: 2x2 tiled wfall_albedo + alpha + wfall_normal_vis + seam zoom
    alb_p = in_dir / "wfall_albedo.png"
    nrm_p = in_dir / "wfall_normal_vis.png"
    nrm_npy_p = in_dir / "wfall_normal.npy"
    if alb_p.is_file():
        alb = Image.open(alb_p).convert("RGBA")
        w, h = alb.size
        # Composite over bright cool-aqua backdrop matching waterfall behind sheet
        bg = Image.new("RGBA", (w, h), (112, 168, 192, 255))
        comp = Image.alpha_composite(bg, alb).convert("RGB").resize((512, 512), Image.Resampling.BILINEAR)
        tile2x2 = Image.new("RGB", (512, 512))
        half = comp.resize((256, 256), Image.Resampling.BILINEAR)
        for ty in (0, 256):
            for tx in (0, 256):
                tile2x2.paste(half, (tx, ty))
        alpha_vis = alb.getchannel("A").convert("RGB").resize((512, 512), Image.Resampling.BILINEAR)
        if nrm_p.is_file():
            nrm_vis_im = Image.open(nrm_p).convert("RGB")
        elif nrm_npy_p.is_file():
            n_arr = np.load(nrm_npy_p).astype(np.float32)
            u8 = np.rint(np.clip(n_arr * 0.5 + 0.5, 0.0, 1.0) * 255.0).astype(np.uint8)
            nrm_vis_im = Image.fromarray(u8, mode="RGB")
        else:
            raise FileNotFoundError(f"Missing both {nrm_p} and {nrm_npy_p} for wfall_sheet_contact.png Panel 4")
        nrm_arr = np.asarray(nrm_vis_im, dtype=np.float32) / 255.0
        if float(np.mean(nrm_arr)) < 0.05 or float(np.std(nrm_arr[:, :, 0])) < 0.01:
            raise RuntimeError(f"wfall_normal visualization is blank/flat (mean={np.mean(nrm_arr):.4f})")
        nrm_vis = nrm_vis_im.resize((512, 512), Image.Resampling.BILINEAR)

        sheet = Image.new("RGB", (1060, 1080), (16, 20, 26))
        draw = ImageDraw.Draw(sheet)
        sheet.paste(comp, (12, 32))
        sheet.paste(tile2x2, (536, 32))
        sheet.paste(alpha_vis, (12, 560))
        sheet.paste(nrm_vis, (536, 560))
        # Mark tile seam center lines on 2x2
        draw.line([(536 + 256, 32), (536 + 256, 32 + 512)], fill=(255, 190, 60), width=1)
        draw.line([(536, 32 + 256), (536 + 512, 32 + 256)], fill=(255, 190, 60), width=1)
        draw.text((12, 10), "1. wfall_albedo (Cycles OptiX ST-FLIP)", fill=(230, 236, 244))
        draw.text((536, 10), "2. 2x2 Seamless Tile Check (seam cross marked)", fill=(230, 236, 244))
        draw.text((12, 538), "3. wfall_albedo Alpha (0.85..0.98 core)", fill=(230, 236, 244))
        draw.text((536, 538), "4. wfall_normal (Camera-Space Tangent XYZ)", fill=(230, 236, 244))
        sheet.save(out_dir / "wfall_sheet_contact.png")

    # 2. Flipbook contact sheets over dark-slate checkerboard with 8x8 cell borders
    for stem in ("wfall_mist_fb", "wfall_splash_fb"):
        fp = in_dir / f"{stem}.png"
        if not fp.is_file():
            continue
        im = Image.open(fp).convert("RGBA")
        arr = np.asarray(im, dtype=np.float32) / 255.0
        H, W, _ = arr.shape
        yy, xx = np.mgrid[:H, :W]
        chk = (((xx // 16) + (yy // 16)) % 2 == 0)
        bg_arr = np.where(chk[:, :, None], np.array([0.08, 0.12, 0.16]), np.array([0.14, 0.19, 0.24])).astype(np.float32)
        comp = arr[:, :, :3] * arr[:, :, 3:4] + bg_arr * (1.0 - arr[:, :, 3:4])
        u8 = np.rint(np.clip(comp, 0.0, 1.0) * 255.0).astype(np.uint8)
        out_im = Image.fromarray(u8, mode="RGB")
        draw = ImageDraw.Draw(out_im)
        cell = W // 8
        for g in range(1, 8):
            draw.line([(g * cell, 0), (g * cell, H)], fill=(80, 110, 130), width=1)
            draw.line([(0, g * cell), (W, g * cell)], fill=(80, 110, 130), width=1)
        out_im.save(out_dir / f"{stem}_contact.png")

    print(f"[make-contacts] Saved inspection contact sheets -> {out_dir}")
    return 0


def cmd_pack_dds(args: argparse.Namespace) -> int:
    from PIL import Image

    in_dir = Path(args.input).expanduser().resolve()
    out_root = check_staging_root(Path(args.out))
    mat_dir = out_root / "materials" / "xardas-waterfall"
    mat_dir.mkdir(parents=True, exist_ok=True)

    alb = np.asarray(Image.open(in_dir / "wfall_albedo.png").convert("RGBA"), dtype=np.float32) / 255.0
    nrm = np.load(in_dir / "wfall_normal.npy").astype(np.float32)
    mist = np.asarray(Image.open(in_dir / "wfall_mist_fb.png").convert("RGBA"), dtype=np.float32) / 255.0
    splash = np.asarray(Image.open(in_dir / "wfall_splash_fb.png").convert("RGBA"), dtype=np.float32) / 255.0

    # Strictly enforce 2px border alpha == 0 before DXT5 compression on all 8x8 flipbooks
    mist = enforce_flipbook_cell_border_alpha_zero(mist, grid=8, border_px=2, feather_px=4)
    splash = enforce_flipbook_cell_border_alpha_zero(splash, grid=8, border_px=2, feather_px=4)

    write_dds_dxt5_rgba(mat_dir / "wfall_albedo.dds", alb)
    write_dds_dxt5nm(mat_dir / "wfall_normal.dds", nrm)
    write_dds_dxt5_rgba(mat_dir / "wfall_mist_fb.dds", mist)
    write_dds_dxt5_rgba(mat_dir / "wfall_splash_fb.dds", splash)
    (mat_dir / "wfall_cascade_fb.dds").unlink(missing_ok=True)

    packed_6way = []
    for stem in ("wfall_mist_6way_pos", "wfall_mist_6way_neg", "wfall_splash_6way_pos", "wfall_splash_6way_neg",
                 "wfall_wisp_fb", "wfall_wisp_6way_pos", "wfall_wisp_6way_neg"):
        p = in_dir / f"{stem}.png"
        if p.is_file():
            arr = np.asarray(Image.open(p).convert("RGBA"), dtype=np.float32) / 255.0
            if stem.endswith("_fb"):
                arr = enforce_flipbook_cell_border_alpha_zero(arr, grid=8, border_px=2, feather_px=4)
            write_dds_dxt5_rgba(mat_dir / f"{stem}.dds", arr)
            packed_6way.append(f"{stem}.dds")

    print(f"[pack-dds] Packed Cycles OptiX 1024x1024 DDS files -> {mat_dir} (extra 6-way/wisp: {packed_6way})")
    return 0


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_ss = sub.add_parser("sim-sheet")
    p_ss.add_argument("--out", required=True)
    p_ss.add_argument("--resolution", type=int, default=160)
    p_ss.add_argument("--frames", type=int, default=54)
    p_ss.add_argument("--fps", type=int, default=30)
    p_ss.add_argument("--backend", choices=("auto", "cuda", "cpu"), default="cuda")
    p_ss.add_argument("--surface-method", choices=("FAST_PREVIEW", "PAPER_MCF"), default="PAPER_MCF")
    p_ss.add_argument("--mcf-iterations", type=int, default=6)

    p_sc = sub.add_parser("sim-cascade")
    p_sc.add_argument("--out", required=True)
    p_sc.add_argument("--resolution", type=int, default=112)
    p_sc.add_argument("--frames", type=int, default=76)
    p_sc.add_argument("--fps", type=int, default=48)
    p_sc.add_argument("--backend", choices=("auto", "cuda", "cpu"), default="cuda")
    p_sc.add_argument("--surface-method", choices=("FAST_PREVIEW", "PAPER_MCF"), default="PAPER_MCF")
    p_sc.add_argument("--mcf-iterations", type=int, default=10)

    p_ssp = sub.add_parser("sim-splash")
    p_ssp.add_argument("--out", required=True)
    p_ssp.add_argument("--resolution", type=int, default=136)
    p_ssp.add_argument("--frames", type=int, default=68)
    p_ssp.add_argument("--fps", type=int, default=48)
    p_ssp.add_argument("--backend", choices=("auto", "cuda", "cpu"), default="cuda")
    p_ssp.add_argument("--surface-method", choices=("FAST_PREVIEW", "PAPER_MCF"), default="PAPER_MCF")
    p_ssp.add_argument("--mcf-iterations", type=int, default=10)

    p_rs = sub.add_parser("render-sheet")
    p_rs.add_argument("--cache", required=True)
    p_rs.add_argument("--out", required=True)
    p_rs.add_argument("--frame", type=int, default=48)
    p_rs.add_argument("--samples", type=int, default=40)

    p_rm = sub.add_parser("render-mist")
    p_rm.add_argument("--ww-cache", default=None)
    p_rm.add_argument("--out", required=True)
    p_rm.add_argument("--cell", type=int, default=128)
    p_rm.add_argument("--samples", type=int, default=48)
    p_rm.add_argument("--six-way", action="store_true", help="Also bake 6-Way Lightmaps + optical-flow MV")

    p_rsp = sub.add_parser("render-splash")
    p_rsp.add_argument("--cache", required=True)
    p_rsp.add_argument("--out", required=True)
    p_rsp.add_argument("--cell", type=int, default=128)
    p_rsp.add_argument("--samples", type=int, default=24)
    p_rsp.add_argument("--start-frame", type=int, default=3)
    p_rsp.add_argument("--six-way", action="store_true", help="Also bake 6-Way Lightmaps + optical-flow MV")

    p_rw = sub.add_parser("render-wisp")
    p_rw.add_argument("--out", required=True)
    p_rw.add_argument("--cell", type=int, default=128)
    p_rw.add_argument("--samples", type=int, default=28)

    p_rc = sub.add_parser("render-cascade")
    p_rc.add_argument("--cache", required=True)
    p_rc.add_argument("--out", required=True)
    p_rc.add_argument("--cell", type=int, default=128)
    p_rc.add_argument("--samples", type=int, default=24)

    p_mc = sub.add_parser("make-contacts")
    p_mc.add_argument("--in", dest="input", required=True)
    p_mc.add_argument("--out", required=True)

    p_pd = sub.add_parser("pack-dds")
    p_pd.add_argument("--in", dest="input", required=True)
    p_pd.add_argument("--out", required=True)

    args = ap.parse_args(argv)
    dispatch = {
        "sim-sheet": cmd_sim_sheet,
        "sim-cascade": cmd_sim_cascade,
        "sim-splash": cmd_sim_splash,
        "render-sheet": cmd_render_sheet,
        "render-mist": cmd_render_mist,
        "render-splash": cmd_render_splash,
        "render-wisp": cmd_render_wisp,
        "render-cascade": cmd_render_cascade,
        "make-contacts": cmd_make_contacts,
        "pack-dds": cmd_pack_dds,
    }
    if args.cmd in ("sim-sheet", "sim-cascade", "sim-splash", "render-sheet", "render-mist", "render-splash", "render-wisp", "render-cascade"):
        with monitor_vram(args.cmd, max_delta_gib=5.5):
            return dispatch[args.cmd](args)
    return dispatch[args.cmd](args)


if __name__ == "__main__":
    raise SystemExit(main())
