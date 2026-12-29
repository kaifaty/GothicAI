"""Measure an interior profile change on the Akil ledge, in memory only.

The rock is an occluder. Never export these trial triangles as a world edit.
Pass the original converted content directory and a fresh output directory.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image

import relief_contours as contours
import relief_inventory
import relief_visibility as vis

AKIL = 226352
RIDGE = 300618
VIEWS = ("akil-ledge-near", "akil-ledge-slide-end")


def source(base):
    triangles, _, materials, flags, records = relief_inventory.load(base / "worlds/NEWWORLD")
    for face, digest in (
        (AKIL, "208d186ca7b9364ef4146be7b6d56fb12403ec92d88a2211d1614e7718614c3b"),
        (RIDGE, "17e7c086cfa024aa57bfa1fae2e942f7995f6bfd010c10acf7992adfe98bf8a4"),
    ):
        if hashlib.sha256(triangles[face].astype("<f4").tobytes()).hexdigest() != digest:
            raise ValueError(f"Unexpected L0 face {face}")
    if flags[AKIL] != 148 or records[materials[AKIL]]["texture"].upper() != "NW_NATURE_STEIN_02.TGA":
        raise ValueError("Unexpected Akil material or polygon flags")
    _, p, q = triangles[AKIL]
    owners = np.all(triangles == p, axis=2).any(axis=1) & np.all(triangles == q, axis=2).any(axis=1)
    if (not np.array_equal(np.flatnonzero(owners), [AKIL, 226612])
            or records[materials[226612]]["texture"].upper() != "NW_NATURE_WALDBODEN_03.TGA"):
        raise ValueError("Unexpected ledge boundary")
    keep = (flags & 3) == 0
    keep[AKIL] = False
    return triangles[keep].astype(float), triangles[AKIL].astype(float)


def profile(face, cm):
    if cm == 0:
        return face[None]
    # One free point inset by 10% of the altitude from the protected soil edge.
    a, p, q = face
    normal = np.cross(p - a, q - a)
    normal /= np.linalg.norm(normal)
    # Positions are in game coordinates. Face winding is reflected on import.
    centre = .1 * a + .45 * (p + q) - cm * normal
    return np.array([[a, p, centre], [p, q, centre], [q, a, centre]])


def scene(common, patch):
    triangles = np.concatenate((common, patch))
    mesh = vis.Trimesh(triangles.reshape(-1, 3), np.arange(triangles.size // 3).reshape(-1, 3),
                       process=False)
    shade = 55 + 163 * np.abs(mesh.face_normals @ np.array([.36, .8, -.48]))
    return vis.RayMeshIntersector(mesh), triangles, len(common), shade.astype(np.uint8)


def compare(base, out):
    common, face = source(base)
    views = json.loads((Path(__file__).parents[1] / "relief_views.json").read_text())
    cameras = {v["name"]: v for v in views if v["world"] == "NEWWORLD"}
    out.mkdir(parents=True, exist_ok=False)
    vis.WIDTH, vis.HEIGHT = 2560, 1440
    vis.FOCAL = vis.HEIGHT / (2 * np.tan(np.radians(30)))
    with (out / "profiles.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["view", "offset_cm", "face_pixels", "edge_z_m", "edge_pixels",
                         "longest_px", "bends", "xor_pixels", "p95_px", "max_px", "unmatched"])
        for name in VIEWS:
            for cm in (0, 4, 8):
                image, mask, stats = contours.render(scene(common, profile(face, cm)), cameras[name])
                if cm == 0:
                    original = mask
                writer.writerow([name, cm, *stats, int((original ^ mask).sum()),
                                 *contours.distances(original, mask)])
                Image.fromarray(image).save(out / f"{name}-{cm}.png", compress_level=1)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("base", type=Path)
    cli.add_argument("out", type=Path)
    compare(**vars(cli.parse_args()))
