"""Pure-NumPy unit tests for scripts/society_policy_numpy.py (.socnet v2 & FiLM-SetPointer + minGRU)."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import society_policy_numpy as soc_np


def _make_meta(*, persona_dim: int = 6, menu_size: int = 32) -> dict:
    if persona_dim == 6 and menu_size == 32:
        return soc_np._fixture_layout()
    own_names = [f"self.{i}" for i in range(12)] + ["ctx.night"] + [f"trait.{i}" for i in range(persona_dim)]
    opt_names = [f"opt.{i}" for i in range(20)]
    return soc_np.layout(dict(
        feature_version=soc_np.FEATURE_VERSION,
        menu_size=menu_size,
        self_dim=12,
        ctx_dim=1,
        persona_dim=persona_dim,
        own_feature_names=own_names,
        option_feature_names=opt_names,
    ))


def _make_weights(meta: dict, rnn_dim: int, seed: int = 7) -> dict[str, np.ndarray]:
    rng = np.random.default_rng(seed)
    return soc_np._random_weights(rng, meta, rnn_dim)


@pytest.mark.parametrize("rnn_dim", soc_np.VALID_RNN_DIMS)
@pytest.mark.parametrize("persona_dim", [0, 6])
def test_socnet_v2_write_read_roundtrip(tmp_path: Path, rnn_dim: int, persona_dim: int) -> None:
    meta = _make_meta(persona_dim=persona_dim)
    arrays = _make_weights(meta, rnn_dim, seed=100 + rnn_dim + persona_dim)
    sha = hashlib.sha256(f"ckpt-{rnn_dim}-{persona_dim}".encode()).hexdigest()
    path = tmp_path / f"net_{rnn_dim}_{persona_dim}.socnet"

    written_hdr = soc_np.write_socnet_v2(
        path,
        meta,
        arrays,
        model_dim=soc_np.MODEL_DIM,
        rnn_dim=rnn_dim,
        checkpoint_sha256=sha,
    )
    read_hdr, read_arrays = soc_np.read_socnet_v2(path)

    assert read_hdr == written_hdr
    assert read_hdr["format"] == "gothic-society-net"
    assert read_hdr["version"] == 2
    assert read_hdr["architecture"] == "film-setpointer-mingru"
    assert read_hdr["byte_order"] == "little"
    assert read_hdr["offset_origin"] == "first byte after JSON header newline"
    assert read_hdr["rnn_dim"] == rnn_dim
    assert read_hdr["persona_dim"] == persona_dim
    if persona_dim == 0:
        assert "film.weight" not in read_arrays and "film.bias" not in read_arrays
    else:
        assert "film.weight" in read_arrays and "film.bias" in read_arrays

    assert set(read_arrays.keys()) == set(arrays.keys())
    for name, expected in arrays.items():
        np.testing.assert_array_equal(read_arrays[name], expected)
        assert read_arrays[name].dtype == np.float32


def test_layout_and_spec_validation() -> None:
    base = _make_meta(persona_dim=6)

    with pytest.raises(ValueError, match="feature_version"):
        soc_np.layout({**base, "feature_version": 0})
    with pytest.raises(ValueError, match="menu_size"):
        soc_np.layout({**base, "menu_size": 0})
    with pytest.raises(ValueError, match="menu_size"):
        soc_np.layout({**base, "menu_size": 33})
    with pytest.raises(ValueError, match="self_dim"):
        soc_np.layout({**base, "self_dim": 0})
    with pytest.raises(ValueError, match="ctx_dim"):
        soc_np.layout({**base, "ctx_dim": -1})
    with pytest.raises(ValueError, match="persona_dim"):
        soc_np.layout({**base, "persona_dim": -1})
    with pytest.raises(ValueError, match="must equal"):
        soc_np.layout({**base, "persona_dim": 5})
    with pytest.raises(ValueError, match="duplicate"):
        dup_own = list(base["own_feature_names"])
        dup_own[1] = dup_own[0]
        soc_np.layout({**base, "own_feature_names": dup_own})
    with pytest.raises(ValueError, match="non-empty"):
        bad_opt = list(base["option_feature_names"])
        bad_opt[0] = ""
        soc_np.layout({**base, "option_feature_names": bad_opt})

    with pytest.raises(ValueError, match="model_dim"):
        soc_np.expected_tensor_specs(base, model_dim=32, rnn_dim=64)
    with pytest.raises(ValueError, match="rnn_dim"):
        soc_np.expected_tensor_specs(base, model_dim=64, rnn_dim=256)


def test_write_and_read_socnet_validation(tmp_path: Path) -> None:
    meta = _make_meta(persona_dim=6)
    arrays = _make_weights(meta, rnn_dim=64, seed=11)
    sha = "a" * 64
    path = tmp_path / "valid.socnet"

    with pytest.raises(ValueError, match="checkpoint_sha256"):
        soc_np.write_socnet_v2(path, meta, arrays, checkpoint_sha256="not-hex")

    missing = {k: v for k, v in arrays.items() if k != "opt_key.bias"}
    with pytest.raises(ValueError, match="tensor set mismatch"):
        soc_np.write_socnet_v2(path, meta, missing, checkpoint_sha256=sha)

    wrong_shape = dict(arrays)
    wrong_shape["opt_key.bias"] = np.zeros((32,), dtype=np.float32)
    with pytest.raises(ValueError, match="shape mismatch"):
        soc_np.write_socnet_v2(path, meta, wrong_shape, checkpoint_sha256=sha)

    nonfinite = dict(arrays)
    bad_w = arrays["opt_key.bias"].copy()
    bad_w[0] = np.nan
    nonfinite["opt_key.bias"] = bad_w
    with pytest.raises(ValueError, match="nonfinite"):
        soc_np.write_socnet_v2(path, meta, nonfinite, checkpoint_sha256=sha)

    soc_np.write_socnet_v2(path, meta, arrays, checkpoint_sha256=sha)
    with pytest.raises(FileExistsError):
        soc_np.write_socnet_v2(path, meta, arrays, checkpoint_sha256=sha, overwrite=False)

    raw = path.read_bytes()
    nl = raw.index(b"\n")
    hdr = json.loads(raw[:nl])
    payload = raw[nl + 1 :]

    def write_corrupt(name: str, mod_hdr: dict, mod_payload: bytes) -> Path:
        p = tmp_path / name
        p.write_bytes(json.dumps(mod_hdr, separators=(",", ":")).encode("utf-8") + b"\n" + mod_payload)
        return p

    for field, bad_val in [("format", "other"), ("version", 1), ("architecture", "gru"), ("byte_order", "big")]:
        bad = dict(hdr, **{field: bad_val})
        with pytest.raises(ValueError):
            soc_np.read_socnet_v2(write_corrupt(f"bad_{field}.socnet", bad, payload))

    with pytest.raises(ValueError, match="data_nbytes"):
        soc_np.read_socnet_v2(write_corrupt("trunc.socnet", hdr, payload[:-4]))

    bad_no_nl = tmp_path / "no_nl.socnet"
    bad_no_nl.write_bytes(b"{}")
    with pytest.raises(ValueError, match="bounded JSON header"):
        soc_np.read_socnet_v2(bad_no_nl)

    bad_payload = bytearray(payload)
    bad_payload[0:4] = np.array([np.inf], dtype="<f4").tobytes()
    with pytest.raises(ValueError, match="nonfinite"):
        soc_np.read_socnet_v2(write_corrupt("nan_payload.socnet", hdr, bytes(bad_payload)))


@pytest.mark.parametrize("rnn_dim", soc_np.VALID_RNN_DIMS)
@pytest.mark.parametrize("k_valid", [1, 2, 16, 32])
@pytest.mark.parametrize("persona_dim", [0, 6])
def test_numpy_forward_masked_invariance_and_tiebreak(
    tmp_path: Path, rnn_dim: int, k_valid: int, persona_dim: int
) -> None:
    meta = _make_meta(persona_dim=persona_dim)
    arrays = _make_weights(meta, rnn_dim, seed=55 + rnn_dim + k_valid + persona_dim)
    sha = hashlib.sha256(b"inv").hexdigest()
    path = tmp_path / "model.socnet"
    header = soc_np.write_socnet_v2(path, meta, arrays, rnn_dim=rnn_dim, checkpoint_sha256=sha)

    rng = np.random.default_rng(900 + k_valid + rnn_dim)
    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    menu_size = meta["menu_size"]

    own = rng.normal(0.0, 1.0, size=(f_own,)).astype(np.float32)
    options_clean = rng.normal(0.0, 1.0, size=(menu_size, f_opt)).astype(np.float32)
    mask = np.zeros(menu_size, dtype=bool)
    chosen_slots = rng.choice(menu_size, size=k_valid, replace=False)
    mask[chosen_slots] = True
    options_clean[~mask] = 0.0
    hidden0 = rng.normal(0.0, 0.5, size=(rnn_dim,)).astype(np.float32)

    choice_clean, logits_clean, hidden_clean = soc_np.numpy_forward(
        arrays, header, own, options_clean, mask, hidden0
    )

    assert mask[choice_clean]
    assert np.all(np.isfinite(logits_clean[mask]))
    if np.any(~mask):
        assert np.all(logits_clean[~mask] == np.float32(-np.inf))

    if np.any(~mask):
        options_poison = options_clean.copy()
        invalid_idx = np.flatnonzero(~mask)
        options_poison[invalid_idx[0], :] = np.nan
        if len(invalid_idx) > 1:
            options_poison[invalid_idx[1], 0::2] = np.inf
            options_poison[invalid_idx[1], 1::2] = -np.inf
        if len(invalid_idx) > 2:
            options_poison[invalid_idx[2:], :] = np.float32(1e30)

        choice_p, logits_p, hidden_p = soc_np.numpy_forward(
            arrays, header, own, options_poison, mask, hidden0
        )
        assert choice_p == choice_clean
        np.testing.assert_array_equal(logits_p, logits_clean)
        np.testing.assert_array_equal(hidden_p, hidden_clean)

    # Zero-masked input must fail cleanly.
    with pytest.raises(ValueError, match="no allowed action"):
        soc_np.numpy_forward(arrays, header, own, options_clean, np.zeros(menu_size, dtype=bool), hidden0)

    # Exact-tie lowest-index check: identical option rows must select the smallest valid slot.
    if k_valid >= 2:
        options_tie = options_clean.copy()
        first_valid = int(np.min(chosen_slots))
        options_tie[chosen_slots] = options_clean[first_valid]
        tie_choice, tie_logits, _ = soc_np.numpy_forward(arrays, header, own, options_tie, mask, hidden0)
        assert tie_choice == first_valid
        assert np.all(tie_logits[chosen_slots] == tie_logits[first_valid])


def test_numpy_forward_unbounded_mingru_hidden(tmp_path: Path) -> None:
    meta = _make_meta(persona_dim=6)
    arrays = _make_weights(meta, rnn_dim=64, seed=77)
    arrays["mingru_z.bias"] = np.full((64,), 10.0, dtype=np.float32)
    arrays["mingru_h.bias"] = np.full((64,), 4.5, dtype=np.float32)
    path = tmp_path / "unbounded.socnet"
    header = soc_np.write_socnet_v2(path, meta, arrays, rnn_dim=64, checkpoint_sha256="b" * 64)

    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    own = np.zeros(f_own, dtype=np.float32)
    options = np.zeros((32, f_opt), dtype=np.float32)
    mask = np.zeros(32, dtype=bool)
    mask[0] = True
    _, _, next_h = soc_np.numpy_forward(arrays, header, own, options, mask, np.zeros(64, dtype=np.float32))
    assert float(np.max(np.abs(next_h))) > 1.0


@pytest.mark.parametrize("persona_dim", [0, 6])
def test_numpy_forward_constant_self_hid_zero_variance_layernorm(tmp_path: Path, persona_dim: int) -> None:
    meta = _make_meta(persona_dim=persona_dim)
    arrays = _make_weights(meta, rnn_dim=64, seed=201 + persona_dim)
    arrays["self_hid.weight"].fill(0.0)
    arrays["self_hid.bias"].fill(4.25)
    arrays["self_ln.weight"].fill(1.5)
    arrays["self_ln.bias"] = np.linspace(-0.5, 0.5, soc_np.MODEL_DIM, dtype=np.float32)

    path = tmp_path / f"zero_var_{persona_dim}.socnet"
    header = soc_np.write_socnet_v2(path, meta, arrays, rnn_dim=64, checkpoint_sha256="c" * 64)

    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    rng = np.random.default_rng(303 + persona_dim)
    own = rng.normal(0.0, 1.0, size=(f_own,)).astype(np.float32)
    options = rng.normal(0.0, 1.0, size=(32, f_opt)).astype(np.float32)
    mask = np.zeros(32, dtype=bool)
    mask[[0, 7, 31]] = True

    choice, logits, next_h = soc_np.numpy_forward(
        arrays, header, own, options, mask, np.zeros(64, dtype=np.float32)
    )
    assert mask[choice]
    assert np.all(np.isfinite(logits[mask]))
    assert np.all(logits[~mask] == np.float32(-np.inf))
    assert np.all(np.isfinite(next_h))


def test_numpy_forward_last_slot_and_non_32_menu_sizes(tmp_path: Path) -> None:
    # 1. Single valid last slot (slot 31) with NaN/Inf in slots 0..30
    meta32 = _make_meta(persona_dim=6, menu_size=32)
    arrays32 = _make_weights(meta32, rnn_dim=64, seed=401)
    hdr32 = soc_np.write_socnet_v2(
        tmp_path / "last_slot.socnet", meta32, arrays32, rnn_dim=64, checkpoint_sha256="d" * 64
    )
    f_own32 = meta32["self_dim"] + meta32["ctx_dim"] + meta32["persona_dim"]
    f_opt32 = len(meta32["option_feature_names"])
    rng = np.random.default_rng(402)
    own32 = rng.normal(0.0, 1.0, size=(f_own32,)).astype(np.float32)
    opt_clean = np.zeros((32, f_opt32), dtype=np.float32)
    opt_clean[31] = rng.normal(0.0, 1.0, size=(f_opt32,)).astype(np.float32)
    opt_poison = opt_clean.copy()
    opt_poison[:15] = np.nan
    opt_poison[15:31] = np.inf
    mask31 = np.zeros(32, dtype=bool)
    mask31[31] = True
    h0 = np.zeros(64, dtype=np.float32)

    c0, lg0, h_clean = soc_np.numpy_forward(arrays32, hdr32, own32, opt_clean, mask31, h0)
    c1, lg1, h_poison = soc_np.numpy_forward(arrays32, hdr32, own32, opt_poison, mask31, h0)
    assert c0 == 31 and c1 == 31
    assert np.isfinite(lg0[31]) and np.all(lg0[:31] == np.float32(-np.inf))
    np.testing.assert_array_equal(lg0, lg1)
    np.testing.assert_array_equal(h_clean, h_poison)

    # 2. Non-32 menu_size round-trip and forward pass (menu_size = 1 and 5)
    for menu_size in (1, 5):
        meta = _make_meta(persona_dim=6, menu_size=menu_size)
        arrays = _make_weights(meta, rnn_dim=64, seed=500 + menu_size)
        path = tmp_path / f"menu_{menu_size}.socnet"
        hdr = soc_np.write_socnet_v2(path, meta, arrays, rnn_dim=64, checkpoint_sha256="e" * 64)
        read_hdr, read_arrays = soc_np.read_socnet_v2(path)
        assert read_hdr == hdr
        assert read_hdr["menu_size"] == menu_size

        f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
        f_opt = len(meta["option_feature_names"])
        own = rng.normal(0.0, 1.0, size=(f_own,)).astype(np.float32)
        options = rng.normal(0.0, 1.0, size=(menu_size, f_opt)).astype(np.float32)
        mask = np.zeros(menu_size, dtype=bool)
        mask[-1] = True
        if menu_size == 5:
            mask[1] = True
            options[~mask] = np.nan

        choice, logits, next_h = soc_np.numpy_forward(
            read_arrays, read_hdr, own, options, mask, np.zeros(64, dtype=np.float32)
        )
        assert mask[choice]
        assert np.all(np.isfinite(logits[mask]))
        if np.any(~mask):
            assert np.all(logits[~mask] == np.float32(-np.inf))
        assert np.all(np.isfinite(next_h))


def test_fixture_generation_and_cli(tmp_path: Path, monkeypatch: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]) -> None:
    monkeypatch.setattr(sys, "argv", ["society_policy_numpy.py", "fixture", str(tmp_path)])
    soc_np.main()
    summary = json.loads(capsys.readouterr().out)
    assert set(summary.keys()) == {"64", "128"}

    for rnn_dim in soc_np.VALID_RNN_DIMS:
        model_path = tmp_path / f"model_{rnn_dim}.socnet"
        golden_path = tmp_path / f"golden_{rnn_dim}.json"
        assert model_path.is_file() and golden_path.is_file()

        header, arrays = soc_np.read_socnet_v2(model_path)
        golden = json.loads(golden_path.read_text(encoding="utf-8"))
        assert golden["format"] == "gothic-society-policy-golden"
        assert golden["rnn_dim"] == rnn_dim
        assert golden["model_dim"] == soc_np.MODEL_DIM
        assert len(golden["steps"]) >= 240

        seen_k16 = False
        max_abs_hidden = 0.0
        hidden = np.zeros(rnn_dim, dtype=np.float32)
        for step in golden["steps"]:
            if step["reset"]:
                hidden = np.zeros(rnn_dim, dtype=np.float32)
            mask = np.asarray(step["mask"], dtype=bool)
            if int(mask.sum()) == 16:
                seen_k16 = True
            choice, logits, hidden = soc_np.numpy_forward(
                arrays,
                header,
                np.asarray(step["own"], dtype=np.float32),
                np.asarray(step["options"], dtype=np.float32),
                mask,
                hidden,
            )
            max_abs_hidden = max(max_abs_hidden, float(np.max(np.abs(hidden))))
            assert choice == step["expected_choice"]
            np.testing.assert_allclose(hidden, np.asarray(step["expected_hidden"], dtype=np.float32), atol=0.0, rtol=0.0)
            for j in range(header["menu_size"]):
                if mask[j]:
                    assert np.isfinite(logits[j])
                    assert float(logits[j]) == step["expected_logits"][j]
                else:
                    assert step["expected_logits"][j] is None
                    assert logits[j] == np.float32(-np.inf)

        assert seen_k16
        assert max_abs_hidden > 1.0
