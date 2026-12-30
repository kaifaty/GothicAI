#!/usr/bin/env python3
"""Pure-NumPy .socnet v2 serialization, reference forward pass, and fixture generator."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re

import numpy as np


FORMAT = "gothic-society-net"
MODEL_VERSION = 2
FEATURE_VERSION = 2
ARCHITECTURE = "film-setpointer-mingru"
MODEL_DIM = 64
VALID_RNN_DIMS = (64, 128)
MAX_MENU_SIZE = 32
_SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def _validate_feature_names(names: object, label: str) -> list[str]:
    if not isinstance(names, (list, tuple)) or not names:
        raise ValueError(f"invalid {label}: expected non-empty list")
    result = list(names)
    if any(type(name) is not str or not name for name in result):
        raise ValueError(f"invalid {label}: feature names must be non-empty strings")
    if len(result) != len(set(result)):
        raise ValueError(f"invalid {label}: duplicate feature names")
    return result


def layout(metadata: dict) -> dict:
    version = metadata.get("feature_version")
    menu = metadata.get("menu_size")
    self_dim = metadata.get("self_dim")
    ctx_dim = metadata.get("ctx_dim")
    persona_dim = metadata.get("persona_dim")
    own = _validate_feature_names(metadata.get("own_feature_names"), "own_feature_names")
    options = _validate_feature_names(metadata.get("option_feature_names"), "option_feature_names")
    if type(version) is not int or version <= 0:
        raise ValueError("invalid feature_version")
    if type(menu) is not int or menu < 1 or menu > MAX_MENU_SIZE:
        raise ValueError("invalid menu_size")
    if type(self_dim) is not int or self_dim <= 0:
        raise ValueError("invalid self_dim")
    if type(ctx_dim) is not int or ctx_dim < 0:
        raise ValueError("invalid ctx_dim")
    if type(persona_dim) is not int or persona_dim < 0:
        raise ValueError("invalid persona_dim")
    if self_dim + ctx_dim + persona_dim != len(own):
        raise ValueError("self_dim + ctx_dim + persona_dim must equal len(own_feature_names)")
    return dict(
        feature_version=version,
        menu_size=menu,
        self_dim=self_dim,
        ctx_dim=ctx_dim,
        persona_dim=persona_dim,
        own_feature_names=own,
        option_feature_names=options,
    )


def expected_tensor_specs(
    meta: dict,
    *,
    model_dim: int = MODEL_DIM,
    rnn_dim: int = 64,
) -> list[tuple[str, tuple[int, ...]]]:
    meta = layout(meta)
    if type(model_dim) is not int or model_dim != MODEL_DIM:
        raise ValueError(f"unsupported model_dim: {model_dim} (expected {MODEL_DIM})")
    if type(rnn_dim) is not int or rnn_dim not in VALID_RNN_DIMS:
        raise ValueError(f"unsupported rnn_dim: {rnn_dim} (expected one of {VALID_RNN_DIMS})")
    f_sc = meta["self_dim"] + meta["ctx_dim"]
    f_p = meta["persona_dim"]
    f_o = len(meta["option_feature_names"])
    d = model_dim
    dh = rnn_dim

    specs: list[tuple[str, tuple[int, ...]]] = []
    if f_p > 0:
        specs.extend([
            ("film.weight", (2 * d, f_p)),
            ("film.bias", (2 * d,)),
        ])
    specs.extend([
        ("self_in.weight", (d, f_sc)),
        ("self_in.bias", (d,)),
        ("self_hid.weight", (d, d)),
        ("self_hid.bias", (d,)),
        ("self_ln.weight", (d,)),
        ("self_ln.bias", (d,)),
        ("mingru_z.weight", (dh, d)),
        ("mingru_z.bias", (dh,)),
        ("mingru_h.weight", (dh, d)),
        ("mingru_h.bias", (dh,)),
        ("mingru_proj.weight", (d, dh)),
        ("mingru_proj.bias", (d,)),
        ("opt_enc.weight", (d, f_o)),
        ("opt_enc.bias", (d,)),
        ("pool_q.weight", (d, d)),
        ("pool_q.bias", (d,)),
        ("set_fuse.weight", (d, 2 * d)),
        ("set_fuse.bias", (d,)),
        ("opt_key.weight", (d, d)),
        ("opt_key.bias", (d,)),
    ])
    return specs


def write_socnet_v2(
    output: Path,
    meta: dict,
    arrays: dict[str, np.ndarray],
    *,
    model_dim: int = MODEL_DIM,
    rnn_dim: int = 64,
    checkpoint_sha256: str,
    overwrite: bool = False,
) -> dict:
    meta = layout(meta)
    if type(checkpoint_sha256) is not str or not _SHA256_RE.match(checkpoint_sha256):
        raise ValueError("checkpoint_sha256 must be 64 lowercase hex characters")
    specs = expected_tensor_specs(meta, model_dim=model_dim, rnn_dim=rnn_dim)
    expected_names = [name for name, _ in specs]
    if set(arrays.keys()) != set(expected_names):
        missing = sorted(set(expected_names) - set(arrays.keys()))
        extra = sorted(set(arrays.keys()) - set(expected_names))
        raise ValueError(f"tensor set mismatch (missing={missing}, extra={extra})")

    tensors: list[dict] = []
    payload: list[bytes] = []
    offset = 0
    for name, shape in specs:
        array = np.ascontiguousarray(arrays[name], dtype="<f4")
        if tuple(array.shape) != shape:
            raise ValueError(f"tensor {name} shape mismatch: expected {shape}, got {tuple(array.shape)}")
        if not np.isfinite(array).all():
            raise ValueError(f"nonfinite weights in {name}")
        data = array.tobytes(order="C")
        tensors.append(dict(name=name, shape=list(shape), dtype="float32", offset=offset, nbytes=len(data)))
        payload.append(data)
        offset += len(data)

    header = dict(
        format=FORMAT,
        version=MODEL_VERSION,
        architecture=ARCHITECTURE,
        byte_order="little",
        offset_origin="first byte after JSON header newline",
        data_nbytes=offset,
        checkpoint_sha256=checkpoint_sha256,
        feature_version=meta["feature_version"],
        menu_size=meta["menu_size"],
        self_dim=meta["self_dim"],
        ctx_dim=meta["ctx_dim"],
        persona_dim=meta["persona_dim"],
        option_dim=len(meta["option_feature_names"]),
        model_dim=model_dim,
        rnn_dim=rnn_dim,
        own_feature_names=meta["own_feature_names"],
        option_feature_names=meta["option_feature_names"],
        tensors=tensors,
    )
    mode = "wb" if overwrite else "xb"
    with output.open(mode) as stream:
        stream.write(json.dumps(header, separators=(",", ":"), allow_nan=False).encode("utf-8") + b"\n")
        stream.writelines(payload)
    return header


def read_socnet_v2(path: Path) -> tuple[dict, dict[str, np.ndarray]]:
    with path.open("rb") as stream:
        line = stream.readline(1 << 20)
        if not line.endswith(b"\n"):
            raise ValueError("socnet has no bounded JSON header")
        header = json.loads(line)
        payload = stream.read()

    if not isinstance(header, dict):
        raise ValueError("socnet header must be a JSON object")
    if (header.get("format"), header.get("version"), header.get("architecture")) != (
        FORMAT,
        MODEL_VERSION,
        ARCHITECTURE,
    ):
        raise ValueError("unsupported socnet format, version, or architecture")
    if header.get("byte_order") != "little":
        raise ValueError("unsupported socnet byte_order")
    if header.get("offset_origin") != "first byte after JSON header newline":
        raise ValueError("unsupported socnet offset_origin")
    sha = header.get("checkpoint_sha256")
    if type(sha) is not str or not _SHA256_RE.match(sha):
        raise ValueError("invalid checkpoint_sha256")

    meta = layout(header)
    if header.get("option_dim") != len(meta["option_feature_names"]):
        raise ValueError("option_dim does not match len(option_feature_names)")
    model_dim = header.get("model_dim")
    rnn_dim = header.get("rnn_dim")
    specs = expected_tensor_specs(meta, model_dim=model_dim, rnn_dim=rnn_dim)
    if header.get("data_nbytes") != len(payload):
        raise ValueError("data_nbytes differs from payload length")

    entries = header.get("tensors")
    if not isinstance(entries, list) or len(entries) != len(specs):
        raise ValueError("unexpected tensor list in header")

    arrays: dict[str, np.ndarray] = {}
    offset = 0
    for entry, (expected_name, expected_shape) in zip(entries, specs, strict=True):
        if not isinstance(entry, dict):
            raise ValueError("invalid tensor header entry")
        name = entry.get("name")
        if name != expected_name or entry.get("dtype") != "float32":
            raise ValueError(f"invalid tensor header entry {name!r} (expected {expected_name!r})")
        shape = entry.get("shape")
        if not isinstance(shape, list) or tuple(shape) != expected_shape:
            raise ValueError(f"invalid tensor shape for {name}")
        count = 1
        for dim in expected_shape:
            count *= dim
        nbytes = count * 4
        if entry.get("offset") != offset or entry.get("nbytes") != nbytes or offset + nbytes > len(payload):
            raise ValueError(f"invalid tensor offset or nbytes for {name}")
        arr = np.frombuffer(payload, dtype="<f4", count=count, offset=offset).reshape(expected_shape).astype(
            np.float32, copy=True
        )
        if not np.isfinite(arr).all():
            raise ValueError(f"nonfinite weights in {name}")
        arrays[name] = arr
        offset += nbytes
    if offset != len(payload):
        raise ValueError("incomplete socnet payload")
    return header, arrays


def _sigmoid_f32(value: np.ndarray) -> np.ndarray:
    x = np.asarray(value, dtype=np.float32)
    exp_neg_abs = np.exp(-np.abs(x), dtype=np.float32)
    one = np.float32(1.0)
    return np.where(
        x >= np.float32(0.0),
        one / (one + exp_neg_abs),
        exp_neg_abs / (one + exp_neg_abs),
    ).astype(np.float32)


def _linear_f32(x: np.ndarray, arrays: dict[str, np.ndarray], prefix: str, *, relu: bool = False) -> np.ndarray:
    weight_t = arrays[f"{prefix}.weight"].T
    bias = arrays[f"{prefix}.bias"]
    if x.ndim == 2:
        if x.shape[0] == 0:
            out = np.empty((0, bias.shape[0]), dtype=np.float32)
        else:
            # Evaluate each row via identical 1D matvec so BLAS panel blocking cannot cause row-dependent ULP drift.
            out = np.stack([np.asarray(row @ weight_t + bias, dtype=np.float32) for row in x], axis=0)
    else:
        out = np.asarray(x @ weight_t + bias, dtype=np.float32)
    if relu:
        out = np.maximum(np.float32(0.0), out)
    return out


def numpy_forward(
    arrays: dict[str, np.ndarray],
    header: dict,
    own_row: np.ndarray,
    options_row: np.ndarray,
    mask_row: np.ndarray,
    hidden_row: np.ndarray,
) -> tuple[int, np.ndarray, np.ndarray]:
    """Exact single-decision FiLM-SetPointer + minGRU forward pass matching C++ SocNet::evaluate."""
    f_self = int(header["self_dim"])
    f_ctx = int(header["ctx_dim"])
    f_persona = int(header["persona_dim"])
    f_sc = f_self + f_ctx
    f_own = f_sc + f_persona
    f_opt = int(header["option_dim"])
    menu_size = int(header["menu_size"])
    d_model = int(header["model_dim"])
    d_rnn = int(header["rnn_dim"])

    own = np.asarray(own_row, dtype=np.float32)
    options = np.asarray(options_row, dtype=np.float32)
    mask = np.asarray(mask_row, dtype=bool)
    hidden = np.asarray(hidden_row, dtype=np.float32).copy()

    if own.shape != (f_own,):
        raise ValueError(f"own_row shape mismatch: expected {(f_own,)}, got {own.shape}")
    if options.shape != (menu_size, f_opt):
        raise ValueError(f"options_row shape mismatch: expected {(menu_size, f_opt)}, got {options.shape}")
    if mask.shape != (menu_size,):
        raise ValueError(f"mask_row shape mismatch: expected {(menu_size,)}, got {mask.shape}")
    if hidden.shape != (d_rnn,):
        raise ValueError(f"hidden_row shape mismatch: expected {(d_rnn,)}, got {hidden.shape}")

    valid_idx = np.flatnonzero(mask)
    if len(valid_idx) == 0:
        raise ValueError("no allowed action in mask_row")

    inv_sqrt_d = np.float32(1.0 / math.sqrt(float(d_model)))

    # 1. Self + ctx MLP + two-pass 1/N LayerNorm + optional FiLM
    h0 = _linear_f32(own[:f_sc], arrays, "self_in", relu=True)
    h1 = _linear_f32(h0, arrays, "self_hid", relu=False)
    mean = np.sum(h1, dtype=np.float32) / np.float32(d_model)
    diff = h1 - mean
    var = np.sum(diff * diff, dtype=np.float32) / np.float32(d_model)
    inv_std = np.float32(1.0) / np.sqrt(var + np.float32(1e-5), dtype=np.float32)
    ln = diff * inv_std * arrays["self_ln.weight"] + arrays["self_ln.bias"]

    if f_persona > 0:
        film = _linear_f32(own[f_sc:], arrays, "film", relu=False)
        h_in = np.maximum(np.float32(0.0), film[:d_model] * ln + film[d_model:])
    else:
        h_in = np.maximum(np.float32(0.0), ln)

    # 2. minGRU step
    z = _sigmoid_f32(_linear_f32(h_in, arrays, "mingru_z", relu=False))
    h_tilde = _linear_f32(h_in, arrays, "mingru_h", relu=False)
    next_hidden = ((np.float32(1.0) - z) * hidden + z * h_tilde).astype(np.float32)
    h_self = _linear_f32(next_hidden, arrays, "mingru_proj", relu=False)

    # 3. SetPointer over valid options only
    e_v = _linear_f32(options[valid_idx], arrays, "opt_enc", relu=True)
    q_pool = _linear_f32(h_self, arrays, "pool_q", relu=False)
    att = (np.array([np.asarray(row @ q_pool, dtype=np.float32) for row in e_v], dtype=np.float32) * inv_sqrt_d).astype(
        np.float32
    )
    max_att = np.max(att)
    att_exp = np.exp(att - max_att, dtype=np.float32)
    inv_sum_w = np.float32(1.0) / np.sum(att_exp, dtype=np.float32)
    alpha = (att_exp * inv_sum_w).astype(np.float32)
    c_set = (alpha[:, None] * e_v).sum(axis=0, dtype=np.float32)

    q_fuse_in = np.concatenate([h_self, c_set]).astype(np.float32)
    q_final = _linear_f32(q_fuse_in, arrays, "set_fuse", relu=True)
    k_v = _linear_f32(e_v, arrays, "opt_key", relu=False)
    valid_logits = (
        np.array([np.asarray(row @ q_final, dtype=np.float32) for row in k_v], dtype=np.float32) * inv_sqrt_d
    ).astype(np.float32)

    if not np.isfinite(valid_logits).all() or not np.isfinite(next_hidden).all():
        raise ValueError("nonfinite output in numpy_forward")

    logits = np.full(menu_size, np.float32(-np.inf), dtype=np.float32)
    logits[valid_idx] = valid_logits
    choice = int(np.argmax(logits))
    return choice, logits, next_hidden


def _fixture_layout() -> dict:
    self_dim = 67
    ctx_dim = 7
    persona_dim = 6
    option_dim = 86
    menu_size = 32

    own_core = [
        "time.sin", "time.cos", "dt_log1p_min", "moving", "activity.chosen",
        "activity.elapsed_minutes", "activity.remaining_minutes", "routine.anchor",
        "routine.time_limited", "routine.remaining_minutes", "place.outdoors",
        "place.freepoint", "place.object",
    ]
    needs = ["food", "sleep", "social", "work", "leisure"]
    for need in needs:
        own_core.extend([
            f"need.{need}.level",
            f"need.{need}.active",
            f"need.{need}.decay_per_hour",
            f"need.{need}.rate_per_hour",
        ])
    object_kinds = ["bed", "chair", "bench", "stove", "smalltalk", "campfire"]
    for kind in object_kinds:
        own_core.append(f"activity.kind.{kind}")
    social_self = [
        "social.gold", "social.food_stock", "social.goods_stock", "social.food_cargo",
        "social.mood", "social.safety", "social.can_afford_meal",
        "social.home.has_partner", "social.home.food", "social.home.gold",
        "social.own_shop.is_merchant", "social.own_shop.food", "social.own_shop.reserve",
        "social.duty.has_group", "social.duty.on_shift", "social.duty.work_hours", "social.duty.handoff_due",
        "social.contract.private_job", "social.contract.supply_order",
        "social.contract.consignment_own", "social.contract.active_task",
        "social.proposal.pending", "social.proposal.action",
        "social.proposal.gold_norm", "social.proposal.food_norm",
        "social.last_action.0", "social.last_action.1", "social.last_action.2",
    ]
    own_self = own_core + social_self
    assert len(own_self) == self_dim

    own_ctx = [
        "ctx.night", "ctx.crowd_near", "ctx.acquaintances_near", "ctx.guards_near",
        "ctx.merchants_near", "ctx.witnesses_near", "ctx.local_threat",
    ]
    assert len(own_ctx) == ctx_dim

    own_persona = [
        "trait.talk", "trait.greedy", "trait.brave", "trait.honest", "trait.pious", "trait.industrious",
    ]
    assert len(own_persona) == persona_dim

    opt_names = [
        "type.routine", "type.object", "type.point", "travel_minutes", "return_minutes", "return_beyond_reach",
        "access.public", "access.own", "access.guild", "access.other", "capacity", "holders", "free_slots",
        "duration_minutes", "current",
    ]
    opt_names.extend(f"fill.{need}.per_hour" for need in needs)
    opt_names.extend(f"kind.{kind}" for kind in object_kinds)
    opt_names.append("social.is_social")
    opt_names.extend(f"social.action.{i}" for i in range(21))
    opt_names.extend([
        "social.rel.fam", "social.rel.aff", "social.rel.trust", "social.rel.debt",
        "social.rel.pinned_or_house", "social.rel.shift_partner", "social.target.public_role",
        "social.gold_delta", "social.food_delta", "social.goods_delta",
        "social.term.contract", "social.term.trade_flag", "social.term.proposal_kind",
        "social.belief.kind", "social.belief.source", "social.belief.strength",
        "social.belief.age_days", "social.belief.told_count",
        "social.task.kind", "social.task.urgency",
    ])
    while len(opt_names) < option_dim:
        opt_names.append(f"social.extra.{len(opt_names)}")
    assert len(opt_names) == option_dim

    return layout(dict(
        feature_version=FEATURE_VERSION,
        menu_size=menu_size,
        self_dim=self_dim,
        ctx_dim=ctx_dim,
        persona_dim=persona_dim,
        own_feature_names=own_self + own_ctx + own_persona,
        option_feature_names=opt_names,
    ))


def _random_weights(rng: np.random.Generator, meta: dict, rnn_dim: int) -> dict[str, np.ndarray]:
    specs = expected_tensor_specs(meta, model_dim=MODEL_DIM, rnn_dim=rnn_dim)
    arrays: dict[str, np.ndarray] = {}
    for name, shape in specs:
        if name == "self_ln.weight":
            arrays[name] = np.ones(shape, dtype=np.float32)
        elif name == "self_ln.bias":
            arrays[name] = np.zeros(shape, dtype=np.float32)
        elif name == "mingru_h.weight":
            # Realistic slightly broader scale so minGRU linear hidden state naturally explores |h| > 1.0.
            arrays[name] = rng.normal(0.0, 0.32, size=shape).astype(np.float32)
        elif name == "mingru_h.bias":
            arrays[name] = rng.normal(0.0, 0.45, size=shape).astype(np.float32)
        elif name.endswith(".bias"):
            arrays[name] = rng.normal(0.0, 0.10, size=shape).astype(np.float32)
        else:
            arrays[name] = rng.normal(0.0, 0.15, size=shape).astype(np.float32)
    return arrays


def _build_golden_steps(
    rng: np.random.Generator,
    header: dict,
    arrays: dict[str, np.ndarray],
    *,
    num_actors: int = 6,
    steps_per_actor: int = 40,
) -> list[dict]:
    menu_size = int(header["menu_size"])
    f_own = int(header["self_dim"]) + int(header["ctx_dim"]) + int(header["persona_dim"])
    f_opt = int(header["option_dim"])
    d_rnn = int(header["rnn_dim"])

    k_schedule = (1, 2, 16, 32, 3, 5, 16, 32, 2, 1, 7, 13, 16, 32)
    steps: list[dict] = []
    max_abs_hidden = 0.0

    for actor in range(num_actors):
        hidden = np.zeros(d_rnn, dtype=np.float32)
        for step_idx in range(steps_per_actor):
            reset = step_idx == 0 or (actor in (1, 4) and step_idx == 20)
            if reset:
                hidden = np.zeros(d_rnn, dtype=np.float32)

            k_valid = k_schedule[(actor * 7 + step_idx) % len(k_schedule)]
            mask = np.zeros(menu_size, dtype=np.uint8)
            if k_valid == menu_size:
                mask[:] = 1
            else:
                # Include both slot-0-anchored and scattered masks so C++ validIdx indexing is thoroughly tested.
                if step_idx % 2 == 0:
                    chosen_slots = rng.choice(menu_size, size=k_valid, replace=False)
                else:
                    chosen_slots = np.arange(k_valid)
                mask[chosen_slots] = 1

            own = rng.normal(0.25, 1.15, size=(f_own,)).astype(np.float32)
            options = rng.normal(0.0, 0.9, size=(menu_size, f_opt)).astype(np.float32)
            # Fill masked-out slots with distinct large finite values to verify masking invariance.
            invalid_slots = mask == 0
            if np.any(invalid_slots):
                options[invalid_slots] = np.float32(123.45)

            choice, logits, hidden = numpy_forward(arrays, header, own, options, mask, hidden)
            max_abs_hidden = max(max_abs_hidden, float(np.max(np.abs(hidden))))

            expected_logits = [
                float(logits[j]) if mask[j] != 0 else None
                for j in range(menu_size)
            ]
            steps.append(dict(
                actor=actor,
                reset=reset,
                own=[float(x) for x in own],
                options=[[float(x) for x in row] for row in options],
                mask=[int(x) for x in mask],
                expected_hidden=[float(x) for x in hidden],
                expected_logits=expected_logits,
                expected_choice=choice,
            ))

    if max_abs_hidden <= 1.0:
        raise RuntimeError(f"fixture failed to exercise |hidden| > 1.0 (max={max_abs_hidden})")
    return steps


def generate_fixture(out_dir: Path, *, seed: int = 2651) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    meta = _fixture_layout()
    summary: dict[str, dict] = {}

    for rnn_dim in VALID_RNN_DIMS:
        rng = np.random.default_rng(seed + rnn_dim)
        arrays = _random_weights(rng, meta, rnn_dim)
        ckpt_sha = hashlib.sha256(f"fixture-{seed}-{rnn_dim}".encode("utf-8")).hexdigest()
        model_name = f"model_{rnn_dim}.socnet"
        golden_name = f"golden_{rnn_dim}.json"
        header = write_socnet_v2(
            out_dir / model_name,
            meta,
            arrays,
            model_dim=MODEL_DIM,
            rnn_dim=rnn_dim,
            checkpoint_sha256=ckpt_sha,
            overwrite=True,
        )
        steps = _build_golden_steps(rng, header, arrays)
        golden = dict(
            format="gothic-society-policy-golden",
            version=1,
            model_file=model_name,
            feature_version=meta["feature_version"],
            menu_size=meta["menu_size"],
            self_dim=meta["self_dim"],
            ctx_dim=meta["ctx_dim"],
            persona_dim=meta["persona_dim"],
            option_dim=len(meta["option_feature_names"]),
            model_dim=MODEL_DIM,
            rnn_dim=rnn_dim,
            steps=steps,
        )
        (out_dir / golden_name).write_text(
            json.dumps(golden, separators=(",", ":"), allow_nan=False) + "\n",
            encoding="utf-8",
        )
        summary[str(rnn_dim)] = dict(
            model=model_name,
            golden=golden_name,
            steps=len(steps),
            data_nbytes=header["data_nbytes"],
        )
    return summary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    fix = sub.add_parser("fixture", help="generate deterministic .socnet v2 models and golden parity fixtures")
    fix.add_argument("out_dir", type=Path)
    fix.add_argument("--seed", type=int, default=2651)
    args = parser.parse_args()
    try:
        if args.command == "fixture":
            result = generate_fixture(args.out_dir, seed=args.seed)
        else:
            raise ValueError(f"unknown command: {args.command}")
    except (OSError, RuntimeError, ValueError) as exc:
        parser.exit(1, f"society policy numpy: {exc}\n")
    print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main()
