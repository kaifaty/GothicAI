"""Unit tests for universal ICT NPC head & groom helpers (Tripo GLB ingest, silver ramp, lazy PIL)."""
from __future__ import annotations

import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[3]
ICT_DIR = ROOT / 'character-tool' / 'src' / 'character_tool' / 'head' / 'ict'
if str(ICT_DIR) not in sys.path:
    sys.path.insert(0, str(ICT_DIR))

import ict_io  # noqa: E402
import ict_wrinkles  # noqa: E402


def _make_minimal_tripo_glb(path: Path, rgb: tuple[int, int, int]) -> None:
    """Write a valid single-triangle GLB with an embedded 4x4 PNG baseColorTexture."""
    from PIL import Image

    verts = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.5]], dtype=np.float32)
    uvs = np.array([[0.25, 0.25], [0.75, 0.25], [0.25, 0.75]], dtype=np.float32)
    idx = np.array([0, 1, 2], dtype=np.uint16)

    buf_img = io.BytesIO()
    Image.new('RGB', (4, 4), rgb).save(buf_img, format='PNG')
    png_bytes = buf_img.getvalue()

    chunks = [verts.tobytes(), uvs.tobytes(), idx.tobytes(), png_bytes]
    offsets = []
    bin_buf = bytearray()
    for ch in chunks:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        offsets.append((len(bin_buf), len(ch)))
        bin_buf.extend(ch)
    while len(bin_buf) % 4 != 0:
        bin_buf.append(0)

    gltf = {
        'asset': {'version': '2.0'},
        'nodes': [{'mesh': 0}],
        'meshes': [{
            'primitives': [{
                'attributes': {'POSITION': 0, 'TEXCOORD_0': 1},
                'indices': 2,
                'material': 0,
            }],
        }],
        'materials': [{'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}}}],
        'textures': [{'source': 0}],
        'images': [{'bufferView': 3, 'mimeType': 'image/png'}],
        'bufferViews': [
            {'buffer': 0, 'byteOffset': offsets[0][0], 'byteLength': offsets[0][1]},
            {'buffer': 0, 'byteOffset': offsets[1][0], 'byteLength': offsets[1][1]},
            {'buffer': 0, 'byteOffset': offsets[2][0], 'byteLength': offsets[2][1]},
            {'buffer': 0, 'byteOffset': offsets[3][0], 'byteLength': offsets[3][1]},
        ],
        'accessors': [
            {'bufferView': 0, 'componentType': 5126, 'count': 3, 'type': 'VEC3'},
            {'bufferView': 1, 'componentType': 5126, 'count': 3, 'type': 'VEC2'},
            {'bufferView': 2, 'componentType': 5123, 'count': 3, 'type': 'SCALAR'},
        ],
        'buffers': [{'byteLength': len(bin_buf)}],
    }
    json_bytes = json.dumps(gltf).encode('utf-8')
    while len(json_bytes) % 4 != 0:
        json_bytes += b' '

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_buf)
    header = struct.pack('<III', 0x46546C67, 2, total_len)
    j_hdr = struct.pack('<II', len(json_bytes), 0x4E4F534A)
    b_hdr = struct.pack('<II', len(bin_buf), 0x004E4942)
    path.write_bytes(header + j_hdr + json_bytes + b_hdr + bytes(bin_buf))


def test_tripo_glb_to_raw_roundtrip(tmp_path: Path) -> None:
    pytest.importorskip('PIL')
    glb = tmp_path / 'model.glb'
    raw = tmp_path / 'raw.npz'
    _make_minimal_tripo_glb(glb, (204, 204, 204))

    out = ict_io.tripo_glb_to_raw(str(glb), str(raw))
    assert Path(out).is_file()
    data = np.load(out)
    assert data['vertices'].shape == (3, 3)
    assert data['faces'].shape == (1, 3)
    assert data['color'].shape == (3, 3)
    # Normalization places span at 0.96 and rotates +X -> +Z
    span = float((data['vertices'].max(0) - data['vertices'].min(0)).max())
    assert abs(span - 0.96) < 1e-4
    # sRGB 204/255 = 0.8 -> linear ~0.6038
    assert np.allclose(data['color'], 0.6038, atol=0.02)


def test_ict_wrinkles_zones_do_not_require_pil() -> None:
    zones = ict_wrinkles.default_wrinkle_zones()
    assert len(zones) == 4
    assert [z['name'] for z in zones] == ['forehead', 'glabella', 'crows_feet', 'nasolabial']


def test_silver_vs_brown_hair_ramp_autodetect(tmp_path: Path) -> None:
    pytest.importorskip('scipy')
    pytest.importorskip('PIL')
    import groom_shell

    rng = np.random.default_rng(1)
    # Silver-grey linear colors (~0.12..0.28 linear, near-zero chroma spread)
    silver_cols = np.clip(
        rng.normal(0.18, 0.04, size=(400, 1)) * np.array([[0.99, 1.00, 1.01]]),
        0.04, 0.85,
    ).astype(np.float32)
    c0_s, c1_s, c2_s, is_silv = groom_shell._write_concept_hair_ramp(silver_cols, str(tmp_path / 'silver.png'))
    assert is_silv is True
    assert float(c1_s.mean()) > 0.55

    # Dark ash-brown linear colors (~0.02..0.07 linear, warm R > B spread)
    brown_cols = np.clip(
        rng.normal(0.045, 0.012, size=(400, 1)) * np.array([[1.25, 0.98, 0.72]]),
        0.01, 0.25,
    ).astype(np.float32)
    c0_b, c1_b, c2_b, is_silv_b = groom_shell._write_concept_hair_ramp(brown_cols, str(tmp_path / 'brown.png'))
    assert is_silv_b is False
    assert 0.08 < float(c1_b.mean()) < 0.20

    # Jet-black / raven-black linear colors (~0.005..0.020 linear, e.g. Diego)
    black_cols = np.clip(
        rng.normal(0.012, 0.004, size=(400, 1)) * np.array([[1.02, 1.00, 0.98]]),
        0.002, 0.06,
    ).astype(np.float32)
    c0_k, c1_k, c2_k, is_silv_k = groom_shell._write_concept_hair_ramp(black_cols, str(tmp_path / 'black.png'))
    assert is_silv_k is False
    assert float(c1_k.mean()) < 0.05
    assert float(c2_k.mean()) < 0.14
