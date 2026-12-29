"""Build the accepted NEWWORLD profile in a fresh staging directory.

The two face IDs refer to the unmodified L0 inventory. Check the original
geometry, material and flags before making a local correction. No base edit.
"""
import argparse
import hashlib
from pathlib import Path

import numpy as np

import relief_inventory
from relief_profile import split_edges

# Source positions of both faces in inventory order, little-endian float32.
ARCH_SHA256 = "7c2c927245d01bf1d90e22eeb904343f4383c5d0dd3d05558e881067d390d1ff"


def build(base, out):
    world = Path("worlds/NEWWORLD")
    target = out / world
    if target.exists():
        raise FileExistsError(target)
    t, _, materials, flags, records = relief_inventory.load(base / world)
    ids = [195293, 195294]
    if (hashlib.sha256(t[ids].astype('<f4').tobytes()).hexdigest() != ARCH_SHA256
            or not np.all(materials[ids] == 1) or not np.all(flags[ids] == 144)
            or records[1]["name"] != "NW_NATURE_STEIN_03"):
        raise ValueError("Unexpected bandit arch source")
    a, p, q = t[ids[0]].astype(float)
    b = t[ids[1], 2].astype(float)
    # Check incidence over the whole world, including other chunks.
    at_p = np.all(t == p, axis=2).any(axis=1)
    at_q = np.all(t == q, axis=2).any(axis=1)
    if not np.array_equal(np.flatnonzero(at_p & at_q), ids):
        raise ValueError("Unexpected arch edge incidence")

    # Bow towards the adjacent face interiors. Remove the component along
    # the edge and give both faces equal weight regardless of their area.
    mid = (p + q) / 2
    length = np.linalg.norm(q - p)
    axis = (q - p) / length
    side = np.array([a, b]) - mid
    side -= (side @ axis)[:, None] * axis
    bisector = (side / np.linalg.norm(side, axis=1)[:, None]).mean(axis=0)
    point = mid + bisector * min(4 / np.linalg.norm(bisector), .06 * length)
    edge = tuple(sorted((tuple(p), tuple(q))))
    cell = Path("chunks/4_-1.glb")
    added = split_edges(base / world / cell, target / cell, {edge: point})
    print(cell, "added triangles", added, "midpoint cm", point)
    return {records[i]["texture"].upper() for i in np.unique(materials[(flags & 3) == 0])}


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("base", type=Path)
    cli.add_argument("out", type=Path)
    args = cli.parse_args()
    build(args.base, args.out)
