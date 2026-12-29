"""Offline geometry comparison in metres. Flat normals expose facets and folds.

The camera follows relief_visibility. A camera-relative key keeps the same
lighting across variants of a view. Only the supplied mesh casts shadows.
"""
import numpy as np
from PIL import Image
from trimesh import Trimesh
from trimesh.ray.ray_pyembree import RayMeshIntersector


def _unit(v):
    length = np.linalg.norm(v)
    if length == 0:
        raise ValueError('Camera direction and horizontal axis must be nonzero')
    return v / length


def _tile(rgb, u, v):
    """Bilinear repeat with texel centres at half-integer coordinates."""
    h, w = rgb.shape[:2]
    x, y = u * w - .5, v * h - .5
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    a, b = (x - i)[:, None], (y - j)[:, None]
    left, right = i % w, (i + 1) % w
    top, bottom = j % h, (j + 1) % h
    return ((1 - b) * ((1 - a) * rgb[top, left] + a * rgb[top, right])
            + b * ((1 - a) * rgb[bottom, left] + a * rgb[bottom, right]))


def _albedo(texture, points, normals):
    # Same planes and minor-axis fade as vis_displacement.glsl.
    rgb = np.asarray(texture)
    x, y, z = (points / 11.5).T
    weights = np.square(np.square(normals))
    weights /= weights.sum(axis=1, keepdims=True)
    t = np.clip((weights - .001) / .009, 0, 1)
    weights *= t * t * (3 - 2 * t)
    weights /= weights.sum(axis=1, keepdims=True)
    color = np.zeros_like(points)
    for weight, (u, v) in zip(weights.T, ((z, -y), (x, z), (x, -y))):
        use = weight > 0
        color[use] += weight[use, None] * _tile(rgb, u[use], v[use])
    return color


def _wire(vertices, ids, rays, right, up):
    # Each edge and the camera define a plane. Its equation in screen
    # coordinates gives the pixel distance even for near-clipped triangles.
    planes = np.cross(vertices, np.roll(vertices, -1, axis=1))
    scale = np.hypot(planes @ right, planes @ up)
    planes /= np.maximum(scale[..., None], 1e-15)
    distances = np.einsum('ijk,ik->ij', planes[ids], rays)
    return np.clip(1 - np.abs(distances).min(axis=1), 0, 1)


def render(triangles, eye, target, texture=None, width=640, height=360) -> Image.Image:
    """Render outward-wound (F,3,3) triangles, Y up, 60 degree vertical FOV.

    Pass None for grey clay, 'wire' for visible edges or a tileable RGB
    Pillow image for world-space triplanar colour with an 11.5 m period.
    """
    wire = isinstance(texture, str) and texture == 'wire'
    if texture is not None and not wire and not (isinstance(texture, Image.Image) and texture.mode == 'RGB'):
        raise ValueError("Expected None, 'wire' or a Pillow RGB image")
    eye = np.asarray(eye, float)
    forward = _unit(np.subtract(target, eye))
    right = _unit(np.cross([0, 1, 0], forward))
    up = np.cross(forward, right)
    y, x = np.indices((height, width))
    rays = (forward * (height / (2 * np.tan(np.radians(30))))
            + (x[..., None] + .5 - width / 2) * right
            - (y[..., None] + .5 - height / 2) * up).reshape(-1, 3)

    vertices = np.asarray(triangles, float) - eye
    mesh = Trimesh(vertices.reshape(-1, 3), np.arange(vertices.size // 3).reshape(-1, 3), process=False)
    trace = RayMeshIntersector(mesh)
    ids = trace.intersects_first(np.zeros_like(rays), rays.copy())
    hit = ids >= 0
    pixels = np.full((len(ids), 3), 202, dtype=np.uint8)
    if hit.any():
        ids, rays = ids[hit], rays[hit]
        normals = mesh.face_normals[ids]
        distance = np.sum(normals * vertices[ids, 0], axis=1) / np.sum(normals * rays, axis=1)
        points = rays * distance[:, None]
        light = _unit(-right + .85 * up - .55 * forward)
        direct = np.maximum(0, np.einsum('ij,j->i', normals, light))
        lit = direct > 0
        if lit.any():
            origins = points[lit] + .001 * normals[lit]
            direct[lit] *= trace.intersects_first(origins, np.broadcast_to(light, origins.shape).copy()) < 0
        fill = .26 + .12 * normals[:, 1]
        albedo = 166.0 if texture is None or wire else _albedo(texture, points + eye, normals)
        color = albedo * (fill + 1.12 * direct)[:, None] ** (1 / 2.2)
        if wire:
            coverage = _wire(vertices, ids, rays, right, up)
            color = color * (1 - .82 * coverage[:, None])
        pixels[hit] = np.clip(color + .5, 0, 255).astype(np.uint8)
    return Image.fromarray(pixels.reshape(height, width, 3))
