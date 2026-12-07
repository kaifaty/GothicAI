"""Unit tests for scripts/parkour_net.py fixture export and pure-NumPy forward pass."""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import parkour_net


def test_fixture_generation_and_header_contract(tmp_path: Path) -> None:
    parkour_net.generate_fixture(tmp_path)

    for domain in ("loco", "acrobatics", "climb"):
        p = tmp_path / f"{domain}.parkournet"
        assert p.exists()
        with open(p, "rb") as f:
            header_line = f.readline()
            payload = f.read()
        hdr = json.loads(header_line.decode("utf-8"))
        assert hdr["format"] == "parkournet.v1"
        assert hdr["domain"] == domain
        assert hdr["byte_order"] == "little"
        assert hdr["offset_origin"] == "first byte after JSON header newline"
        assert hdr["data_nbytes"] == len(payload)
        names = {t["name"] for t in hdr["tensors"]}
        assert names == set(parkour_net.REQUIRED_TENSOR_SHAPES.keys())

    for bank in ("loco.parkourclips", "parkour.parkourclips"):
        p = tmp_path / bank
        assert p.exists()
        with open(p, "rb") as f:
            hdr = json.loads(f.readline().decode("utf-8"))
            payload = f.read()
        assert hdr["format"] == "parkourclips.v1"
        assert hdr["data_nbytes"] == len(payload)

    golden = json.loads((tmp_path / "golden.json").read_text())
    assert set(golden["packs"].keys()) == {"loco", "acrobatics", "climb"}
    for domain, entry in golden["packs"].items():
        assert len(entry["cases"]) == 3
        for case in entry["cases"]:
            act = np.asarray(case["expected_action"], dtype=np.float32)
            assert act.shape == (parkour_net.ACT_DIM,)
            assert np.all(np.isfinite(act))
            assert np.all(np.abs(act) <= 1.0)
