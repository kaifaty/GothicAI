"""PyTorch SocActor vs pure-NumPy .socnet v2 parity, masking invariance, and train/export/check tests."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

import numpy as np
import pytest
import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import society_policy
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


def _write_synthetic_dataset(
    out_dir: Path,
    meta: dict,
    *,
    world_hash: int,
    seeds: tuple[int, ...],
    npcs_per_ep: int = 3,
    steps_per_npc: int = 8,
) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    menu_size = meta["menu_size"]
    episodes = []

    for ep_idx, seed in enumerate(seeds):
        rng = np.random.default_rng(seed)
        rows = npcs_per_ep * steps_per_npc
        npc = np.repeat(np.arange(npcs_per_ep, dtype=np.int64), steps_per_npc)
        time = np.tile(np.arange(steps_per_npc, dtype=np.int64) * 300, npcs_per_ep)
        own = rng.normal(0.0, 1.0, size=(rows, f_own)).astype(np.float32)
        options = rng.normal(0.0, 1.0, size=(rows, menu_size, f_opt)).astype(np.float32)
        mask = np.zeros((rows, menu_size), dtype=np.uint8)
        choice = np.zeros((rows,), dtype=np.int64)

        k_opts = (1, 2, 16, 32)
        for r in range(rows):
            k_valid = k_opts[(seed + r) % len(k_opts)]
            slots = rng.choice(menu_size, size=k_valid, replace=False) if k_valid < menu_size else np.arange(menu_size)
            mask[r, slots] = 1
            choice[r] = int(slots[0])

        np.savez_compressed(
            out_dir / f"episode-{ep_idx:06d}.npz",
            npc=npc,
            time=time,
            own=own,
            options=options,
            mask=mask,
            choice=choice,
        )
        episodes.append(dict(world_hash=world_hash, config_hash=2651, seed=seed, rows=rows))

    manifest = dict(format=society_policy.TEACHER_FORMAT, version=1, layout=meta, episodes=episodes)
    (out_dir / "manifest.json").write_text(json.dumps(manifest) + "\n", encoding="utf-8")


@pytest.mark.parametrize("rnn_dim", society_policy.VALID_RNN_DIMS)
@pytest.mark.parametrize("persona_dim", [0, 6])
def test_torch_vs_numpy_socnet_v2_parity(tmp_path: Path, rnn_dim: int, persona_dim: int) -> None:
    torch.set_num_threads(1)
    torch.manual_seed(2651 + rnn_dim + persona_dim)
    meta = _make_meta(persona_dim=persona_dim)
    model = society_policy.SocActor(meta, model_dim=society_policy.MODEL_DIM, rnn_dim=rnn_dim).eval()

    # Encourage unbounded |hidden| > 1.0 so minGRU linear candidate is exercised thoroughly.
    with torch.no_grad():
        model.mingru_h.weight.mul_(2.0)
        model.mingru_h.bias.uniform_(-1.2, 1.2)

    arrays = {name: np.asarray(val.detach().cpu().numpy(), dtype="<f4") for name, val in model.state_dict().items()}
    socnet_path = tmp_path / f"parity_{rnn_dim}_{persona_dim}.socnet"
    ckpt_sha = hashlib.sha256(f"parity-{rnn_dim}-{persona_dim}".encode()).hexdigest()
    header = soc_np.write_socnet_v2(
        socnet_path,
        meta,
        arrays,
        model_dim=society_policy.MODEL_DIM,
        rnn_dim=rnn_dim,
        checkpoint_sha256=ckpt_sha,
    )
    loaded_header, loaded_arrays = soc_np.read_socnet_v2(socnet_path)
    assert loaded_header == header

    rng = np.random.default_rng(1337 + rnn_dim + persona_dim)
    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    menu_size = meta["menu_size"]

    k_schedule = (1, 2, 16, 32, 5, 11, 16, 32)
    max_logit_diff = 0.0
    max_hidden_diff = 0.0
    max_abs_hidden = 0.0
    total = 0
    matches = 0

    with torch.inference_mode():
        for actor in range(4):
            h_np = np.zeros(rnn_dim, dtype=np.float32)
            h_torch = None
            for step_idx in range(24):
                k_valid = k_schedule[(actor * 5 + step_idx) % len(k_schedule)]
                mask = np.zeros(menu_size, dtype=bool)
                slots = rng.choice(menu_size, size=k_valid, replace=False) if k_valid < menu_size else np.arange(menu_size)
                mask[slots] = True

                own = rng.normal(0.0, 1.1, size=(f_own,)).astype(np.float32)
                options = rng.normal(0.0, 0.9, size=(menu_size, f_opt)).astype(np.float32)
                options[~mask] = np.float32(77.7)

                t_logits, h_torch = model.step(
                    torch.as_tensor(own, dtype=torch.float32),
                    torch.as_tensor(options, dtype=torch.float32),
                    torch.as_tensor(mask, dtype=torch.bool),
                    h_torch,
                )
                np_choice, np_logits, h_np = soc_np.numpy_forward(
                    loaded_arrays, loaded_header, own, options, mask, h_np
                )

                t_logits_np = t_logits.cpu().numpy()
                t_hidden_np = h_torch.cpu().numpy()
                max_logit_diff = max(max_logit_diff, float(np.abs(np_logits[mask] - t_logits_np[mask]).max()))
                max_hidden_diff = max(max_hidden_diff, float(np.abs(h_np - t_hidden_np).max()))
                max_abs_hidden = max(max_abs_hidden, float(np.max(np.abs(h_np))))

                t_choice = int(np.argmax(np.where(mask, t_logits_np, -np.inf)))
                if np_choice == t_choice:
                    matches += 1
                total += 1

    argmax_match = matches / total
    assert max_logit_diff < 1e-5
    assert max_hidden_diff < 1e-5
    assert argmax_match >= 0.9999
    assert max_abs_hidden > 1.0


@pytest.mark.parametrize("rnn_dim", society_policy.VALID_RNN_DIMS)
def test_torch_nan_inf_masked_out_invariance_and_sequence_equivalence(rnn_dim: int) -> None:
    torch.set_num_threads(1)
    torch.manual_seed(700 + rnn_dim)
    meta = _make_meta(persona_dim=6)
    model = society_policy.SocActor(meta, model_dim=society_policy.MODEL_DIM, rnn_dim=rnn_dim)

    f_own = meta["self_dim"] + meta["ctx_dim"] + meta["persona_dim"]
    f_opt = len(meta["option_feature_names"])
    menu_size = meta["menu_size"]

    # 1. Step invariance + backward gradient finiteness under NaN/Inf in masked-out slots
    own = torch.randn(3, f_own, dtype=torch.float32)
    mask = torch.zeros(3, menu_size, dtype=torch.bool)
    mask[0, [0, 5, 19]] = True
    mask[1, [2]] = True
    mask[2, :16] = True

    options_clean = torch.randn(3, menu_size, f_opt, dtype=torch.float32)
    options_clean[~mask] = 0.0

    options_poison = options_clean.clone()
    options_poison[0, 1, :] = float("nan")
    options_poison[0, 2, :] = float("inf")
    options_poison[1, 0, :] = float("-inf")
    options_poison[2, 16:, :] = float("nan")

    model.eval()
    with torch.inference_mode():
        logits_clean, h_clean = model.step(own, options_clean, mask)
        logits_poison, h_poison = model.step(own, options_poison, mask)

    assert torch.all(logits_clean[~mask] == float("-inf"))
    assert torch.all(logits_poison[~mask] == float("-inf"))
    torch.testing.assert_close(logits_poison[mask], logits_clean[mask], atol=0.0, rtol=0.0)
    torch.testing.assert_close(h_poison, h_clean, atol=0.0, rtol=0.0)

    # Verify gradient computation stays completely finite even with NaN/Inf in invalid option slots.
    model.train()
    logits_grad, _ = model.step(own, options_poison, mask)
    targets = torch.tensor([5, 2, 0], dtype=torch.long)
    loss = torch.nn.functional.cross_entropy(logits_grad, targets)
    loss.backward()
    for name, param in model.named_parameters():
        assert param.grad is not None, f"missing grad for {name}"
        assert torch.isfinite(param.grad).all(), f"nonfinite grad for {name}"

    # 2. 3D sequence forward vs step-by-step equivalence with variable sequence lengths (`valid`)
    model.eval()
    lengths = [5, 2]
    seq_own = torch.randn(2, 5, f_own, dtype=torch.float32)
    valid = torch.tensor(
        [[True, True, True, True, True], [True, True, False, False, False]],
        dtype=torch.bool,
    )
    seq_opts = torch.randn(2, 5, menu_size, f_opt, dtype=torch.float32)
    seq_mask = torch.zeros(2, 5, menu_size, dtype=torch.bool)
    seq_mask[:, :, [0, 3, 7, 15]] = True
    seq_opts[~seq_mask] = float("nan")

    packed_opts = torch.cat([seq_opts[0, : lengths[0]], seq_opts[1, : lengths[1]]], dim=0)
    packed_mask = torch.cat([seq_mask[0, : lengths[0]], seq_mask[1, : lengths[1]]], dim=0)

    with torch.inference_mode():
        seq_logits, seq_last_h = model(seq_own, packed_opts, packed_mask, valid=valid, return_hidden=True)

        step_logits = []
        step_last_h = []
        for b_idx, seq_len in enumerate(lengths):
            h = None
            for t in range(seq_len):
                lg, h = model.step(seq_own[b_idx, t], seq_opts[b_idx, t], seq_mask[b_idx, t], h)
                step_logits.append(lg)
            step_last_h.append(h)

        expected_logits = torch.stack(step_logits, dim=0)
        expected_last_h = torch.stack(step_last_h, dim=0)

        torch.testing.assert_close(seq_logits[packed_mask], expected_logits[packed_mask], atol=1e-6, rtol=0.0)
        torch.testing.assert_close(seq_last_h, expected_last_h, atol=1e-6, rtol=0.0)

        # Also test 4D options with all-False mask row in sequence mode (must not produce NaN in c_set).
        all_masked = seq_mask.clone()
        all_masked[1, 2:, :] = False
        logits_4d = model(seq_own, seq_opts, all_masked, valid=valid)
        assert torch.isfinite(logits_4d[all_masked]).all()
        assert torch.all(logits_4d[~all_masked] == float("-inf"))


@pytest.mark.parametrize("rnn_dim", society_policy.VALID_RNN_DIMS)
def test_train_export_check_synthetic_roundtrip(tmp_path: Path, rnn_dim: int) -> None:
    meta = _make_meta(persona_dim=6)
    train_dir = tmp_path / "train"
    val_dir = tmp_path / "val"
    _write_synthetic_dataset(train_dir, meta, world_hash=111, seeds=(1, 2))
    _write_synthetic_dataset(val_dir, meta, world_hash=222, seeds=(3,))

    ckpt_path = tmp_path / f"actor_{rnn_dim}.pt"
    socnet_path = tmp_path / f"actor_{rnn_dim}.socnet"

    metrics = society_policy.train(
        [train_dir],
        [val_dir],
        ckpt_path,
        epochs=2,
        seed=17,
        actors_per_batch=2,
        device="cpu",
        rnn_dim=rnn_dim,
    )
    assert metrics["train"]["decisions"] == 48
    assert metrics["validation"]["decisions"] == 24

    header = society_policy.export(ckpt_path, socnet_path)
    assert header["rnn_dim"] == rnn_dim
    assert header["model_dim"] == society_policy.MODEL_DIM

    report = society_policy.check(ckpt_path, socnet_path, [val_dir])
    assert report["decisions"] == 24
    assert report["max_logits_error"] < 1e-5
    assert report["max_hidden_error"] < 1e-5
    assert report["argmax_match"] >= 0.9999
    assert report["differing_choices"] == report["near_tie_choices"]

    # Corrupting a weight in .socnet must fail parity/exact-value validation cleanly.
    hdr_bad, arr_bad = soc_np.read_socnet_v2(socnet_path)
    arr_bad["opt_key.bias"][0] += np.float32(0.5)
    bad_socnet = tmp_path / f"bad_{rnn_dim}.socnet"
    soc_np.write_socnet_v2(
        bad_socnet,
        meta,
        arr_bad,
        model_dim=society_policy.MODEL_DIM,
        rnn_dim=rnn_dim,
        checkpoint_sha256=hdr_bad["checkpoint_sha256"],
    )
    with pytest.raises(ValueError, match="do not match checkpoint"):
        society_policy.check(ckpt_path, bad_socnet, [val_dir])
