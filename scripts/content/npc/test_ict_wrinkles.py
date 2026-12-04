"""Unit tests for character_tool.head.ict.ict_wrinkles."""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "character-tool" / "src"))

from character_tool.head.ict import ict_wrinkles  # noqa: E402


def test_default_wrinkle_zones_contract() -> None:
    zones = ict_wrinkles.default_wrinkle_zones()
    assert len(zones) == 4
    names = [z["name"] for z in zones]
    assert len(set(names)) == 4
    for z in zones:
        assert isinstance(z["drivers"], dict) and z["drivers"]
        for drv, weight in z["drivers"].items():
            assert isinstance(drv, str) and drv
            assert weight > 0.0


def test_generate_ict_wrinkles_maps(tmp_path: Path) -> None:
    out = ict_wrinkles.generate_ict_wrinkles(str(tmp_path), face_size=256, age=1.0, seed=7)
    mask = np.asarray(Image.open(out["mask"]).convert("RGBA"), dtype=np.float32) / 255.0
    nrm = np.asarray(Image.open(out["normal"]).convert("RGBA"), dtype=np.uint8)

    assert mask.shape == (256, 512, 4)
    assert nrm.shape == (256, 512, 4)

    # Right half (M_BackHead) must be strictly zero mask and neutral tangent normal
    assert float(mask[:, 256:].max()) == 0.0
    assert (nrm[:, 256:] == 128).all()

    # Left half (M_Face): each of the 4 channels must have a strong non-empty zone and sum <= 1
    face_mask = mask[:, :256]
    for ch in range(4):
        assert float(face_mask[..., ch].max()) > 0.85, f"channel {ch} missing active zone"
    assert float(face_mask.sum(axis=-1).max()) <= 1.02

    # DXT5nm normal constraints: A channel (X) strictly <= 254 so texpack encodes DXT5, and creases have real slope
    assert int(nrm[..., 3].max()) <= 254
    nx = nrm[:, :256, 3].astype(np.float32) / 255.0 * 2.0 - 1.0
    ny = nrm[:, :256, 1].astype(np.float32) / 255.0 * 2.0 - 1.0
    slope = np.sqrt(nx * nx + ny * ny)
    assert 0.25 < float(slope.max()) < 0.80
