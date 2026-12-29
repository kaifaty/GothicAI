"""Parity, validation, and serialization/allocation counter tests for #2719."""
from __future__ import annotations

from copy import deepcopy
from pathlib import Path
import struct
import sys

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
sys.path.insert(0, str(ROOT / "scripts"))

import body_trajectory_dataset as dataset  # noqa: E402
import gothic_body.runtime as runtime_mod  # noqa: E402
from gothic_body.runtime import (  # noqa: E402
    MAX_REQUEST_BYTES,
    PolicyRuntime,
    digest,
    shared_feature_packer,
)
from gothic_body.serving_net import PolicySession  # noqa: E402


class CounterBackend:
    metadata = {"sampling_version": "periodic-v1"}

    def __init__(self) -> None:
        self.calls: list[tuple[list[float], list[bool], int | None]] = []

    def step(self, features: list[float], mask: list[bool], state: int | None):
        self.calls.append((list(features), list(mask), state))
        return [float(index) for index in range(12)], (state or 0) + 1


def make_normalizer(version: str = dataset.PERIODIC_FEATURE_VERSION) -> dict:
    names = dataset.canonical_feature_names(version)
    return {
        "feature_version": version,
        "feature_names": names,
        "mean": {name: (index % 7) * 0.1 - 0.2 for index, name in enumerate(names)},
        "std": {name: 1.0 + (index % 5) * 0.37 for index, name in enumerate(names)},
    }


def make_observation(
    sequence: int = 1,
    *,
    game_ms: int | None = None,
    entity: int = 1,
    generation: int = 1,
    world: int = 7,
    eligible: bool = True,
) -> dict:
    t_ms = 100 + sequence * 50 if game_ms is None else game_ms
    return {
        "schema_version": 1,
        "session_epoch": 4,
        "world_epoch": world,
        "entity_id": entity,
        "control_generation": generation,
        "observation_seq": sequence * 2 + entity,
        "t_game_ms": t_ms,
        "dt_game_ms": 50,
        "sim_step": sequence * 10,
        "periodic": True,
        "sample_period_ms": 50,
        "phase": "post_simulation_post_animation",
        "can_decide": eligible,
        "native_decision_eligible": eligible,
        "action_mask_valid": True,
        "availability_mask": [True] + ([True] * 11 if eligible else [False] * 11),
        "action_mask": [True] + ([True] * 11 if eligible else [False] * 11),
        "mask_kind": "shared_melee_resolver",
        "self": {
            "hp_fraction": 0.7666666666666667,
            "weapon_state": 3,
            "weapon_length_cm": 90,
            "skill": 1,
            "skill_talent": 2,
            "skill_valid": True,
            "dead": False,
            "down": False,
            "attack_anim": True,
            "prehit": False,
            "interruptible": True,
            "velocity_valid": True,
            "linear_velocity_cm_s": [12.5, -0.0, 301.25],
            "gates": {"fai_wait_remaining_ms": 0, "ani_wait_remaining_ms": 233},
        },
        "target": {
            "present": True,
            "visible": True,
            "current_valid": True,
            "yaw_error_rad": -0.1234567890123,
            "fight_distance_cm": 187.33,
            "relative_position_cm": [150.0, 1.5, -2.25],
            "relative_velocity_cm_s": None,
            "hp_fraction": 0.3,
            "last_known_age_ms": 0,
            "last_seen_game_ms": t_ms - 10,
        },
        "goal": {"kind": "combat", "move_hint": 2},
        "local_obstacles": {
            "rays": [{"distance_cm": 50.0 * index, "hit": index % 3 == 0} for index in range(16)]
        },
        "events": [{"source_game_ms": t_ms - 5, "source_sim_step": sequence * 10 - 1}],
        "last_result": {"valid": True, "source_game_ms": t_ms - 5, "source_sim_step": sequence * 10 - 1},
    }


def _reference_pack(observation: dict, normalizer: dict, *, sequence_dt_game_ms: int) -> list[float]:
    version = normalizer["feature_version"]
    names = dataset.canonical_feature_names(version)
    if version == dataset.PERIODIC_FEATURE_VERSION:
        raw = dataset.periodic_actor_features(observation, sequence_dt_game_ms=sequence_dt_game_ms)
    else:
        raw = dataset.actor_features(observation, sequence_dt_game_ms=sequence_dt_game_ms)
    return [(raw[name] - normalizer["mean"][name]) / normalizer["std"][name] for name in names]


def _bits(values: list[float]) -> bytes:
    return struct.pack(f"{len(values)}d", *values)


@pytest.mark.parametrize("version", [dataset.PERIODIC_FEATURE_VERSION, dataset.FEATURE_VERSION])
@pytest.mark.parametrize(
    "variant", ["full", "hidden_target", "no_rays", "idle_goal", "native_combat", "locked"]
)
def test_feature_packer_bit_for_bit_parity_and_zero_dict_builds(monkeypatch, version, variant):
    obs = make_observation()
    if variant == "hidden_target":
        obs["target"] = {"present": True, "visible": False, "current_valid": False, "last_known_age_ms": 400}
    elif variant == "no_rays":
        obs["local_obstacles"] = {"rays": []}
    elif variant == "idle_goal":
        obs["goal"] = {"kind": "idle"}
    elif variant == "native_combat":
        obs["goal"] = {"kind": "native_combat", "move_hint": 1}
    elif variant == "locked":
        obs.update(
            can_decide=False,
            action_mask_valid=False,
            action_mask=None,
            availability_mask=[False] * 12,
        )
    norm = make_normalizer(version)
    packer = dataset.FeaturePacker(norm)
    expected_by_dt = {dt: _reference_pack(obs, norm, sequence_dt_game_ms=dt) for dt in (0, 33, 50, 67)}

    dict_calls = 0

    def fail_if_called(*args, **kwargs):
        nonlocal dict_calls
        dict_calls += 1
        raise AssertionError("hot path must not build 184-key feature dicts")

    monkeypatch.setattr(dataset, "actor_features", fail_if_called)
    monkeypatch.setattr(dataset, "periodic_actor_features", fail_if_called)
    monkeypatch.setattr(dataset, "canonical_feature_names", fail_if_called)

    for dt, expected in expected_by_dt.items():
        dataset.validate_observation(obs)
        compiled = packer.pack(obs, sequence_dt_game_ms=dt)
        standalone = dataset.pack_features(obs, norm, sequence_dt_game_ms=dt)
        assert _bits(compiled) == _bits(expected)
        assert _bits(standalone) == _bits(expected)
    assert dict_calls == 0


def test_validation_and_exception_type_parity():
    norm = make_normalizer()
    packer = dataset.FeaturePacker(norm)

    # Preserve exact AttributeError contract for target=None (required by PolicySession error handling).
    null_target = {**make_observation(), "target": None}
    with pytest.raises(AttributeError):
        packer.pack(null_target, sequence_dt_game_ms=50)
    with pytest.raises(AttributeError):
        dataset.pack_features(null_target, norm, sequence_dt_game_ms=50)

    # Reject non-dict goal cleanly as DatasetValidationError (not TypeError or silent list coercion).
    for bad_goal in (None, [("kind", "combat")], "combat"):
        bad_obs = {**make_observation(), "goal": bad_goal}
        with pytest.raises(dataset.DatasetValidationError, match="goal must be object"):
            packer.pack(bad_obs, sequence_dt_game_ms=50)
        with pytest.raises(dataset.DatasetValidationError, match="goal must be object"):
            dataset.pack_features(bad_obs, norm, sequence_dt_game_ms=50)

    # Standalone pack_features must catch in-place normalizer mutations on every call.
    mutable_norm = deepcopy(norm)
    assert len(dataset.pack_features(make_observation(), mutable_norm, sequence_dt_game_ms=50)) == 184
    mutable_norm["std"]["dt_game_ms"] = 0.0
    with pytest.raises(dataset.DatasetValidationError, match="positive"):
        dataset.pack_features(make_observation(), mutable_norm, sequence_dt_game_ms=50)


def test_policy_session_receipt_parity_and_digest_reduction(monkeypatch):
    norm = make_normalizer()

    def make_rt(*, lean: bool = False, custom_packer: bool = False) -> PolicyRuntime:
        packer = (
            (lambda row, n, sequence_dt_game_ms: dataset.pack_features(
                row, n, sequence_dt_game_ms=sequence_dt_game_ms
            ))
            if custom_packer
            else shared_feature_packer()
        )
        rt = PolicyRuntime(
            backend=CounterBackend(),
            checkpoint_sha256="frozen",
            normalizer=norm,
            feature_packer=packer,
            lean=lean,
        )
        rt.begin_episode(4, 7, initial_game_ms=100)
        return rt

    session_rt = make_rt(lean=False, custom_packer=False)
    session = PolicySession(session_rt)
    direct_rt = make_rt(lean=False, custom_packer=True)
    lean_rt = make_rt(lean=True, custom_packer=False)
    lean_session = PolicySession(lean_rt)

    # Warm compiled packer & confirm exact parity across 4 steps (decision, locked, decision, decision).
    rows = [
        make_observation(1, eligible=True),
        make_observation(2, eligible=False),
        make_observation(3, eligible=True),
        make_observation(4, eligible=True),
    ]
    for seq, row in enumerate(rows, 1):
        step_req = {"cmd": "step", "id": seq, "observation": deepcopy(row), "now_game_ms": row["t_game_ms"]}
        sess_res = session.step(step_req)
        lean_res = lean_session.step(step_req)

        eligible = row["can_decide"] and row["action_mask_valid"]
        proc = direct_rt.process({
            "stream_seq": seq,
            "observation": deepcopy(row),
            "source": "periodic_observer",
            "now_game_ms": row["t_game_ms"],
            "checkpoint_sha256": direct_rt.checkpoint_sha256,
            "command_enabled": eligible,
            "memory_only": not eligible,
        })
        proc.pop("inference_ms", None)
        proc.pop("backend_timing", None)
        arb = direct_rt.arbitrate(deepcopy(row), stream_seq=seq) if eligible else None

        assert sess_res["process"] == proc
        assert sess_res["arbitration"] == arb
        assert sess_res["action_id"] == lean_res["action_id"]
        assert sess_res["status"] == lean_res["status"]
        assert sess_res["reason"] == lean_res["reason"]
        assert sess_res["process"]["observation_sha256"] == digest(row)
        assert sess_res["process"]["features_sha256"] == digest(session_rt.last_features)
        assert _bits(session_rt.last_features) == _bits(direct_rt.last_features)
        assert _bits(session_rt.last_features) == _bits(lean_rt.last_features)

    # Now instrument digest / json.dumps / dict-builders for one eligible step (seq=5).
    digest_calls = 0
    dumps_calls = 0
    dict_calls = 0
    orig_digest = runtime_mod.digest
    orig_dumps = runtime_mod.json.dumps

    def spy_digest(value):
        nonlocal digest_calls
        digest_calls += 1
        return orig_digest(value)

    def spy_dumps(*args, **kwargs):
        nonlocal dumps_calls
        dumps_calls += 1
        return orig_dumps(*args, **kwargs)

    def fail_dict(*args, **kwargs):
        nonlocal dict_calls
        dict_calls += 1
        raise AssertionError("unexpected 184-key dict build")

    monkeypatch.setattr(runtime_mod, "digest", spy_digest)
    monkeypatch.setattr(runtime_mod.json, "dumps", spy_dumps)
    monkeypatch.setattr(dataset, "actor_features", fail_dict)
    monkeypatch.setattr(dataset, "periodic_actor_features", fail_dict)
    monkeypatch.setattr(dataset, "canonical_feature_names", fail_dict)

    row5 = make_observation(5, eligible=True)
    req5 = {"cmd": "step", "id": 5, "observation": deepcopy(row5), "now_game_ms": row5["t_game_ms"]}

    # 1. PolicySession.step (lean=False): 2 digests (row + features, down from 5), 3 dumps (down from 6).
    res5 = session.step(req5)
    assert res5["status"] == "decision" and res5["arbitration"] is not None
    assert digest_calls == 2
    assert dumps_calls == 3
    assert dict_calls == 0
    assert res5["process"]["observation_sha256"] == orig_digest(row5)
    assert res5["process"]["features_sha256"] == orig_digest(session_rt.last_features)

    # 2. PolicySession.step (lean=True): 0 digests, 0 dumps, 0 184-key dicts.
    digest_calls = dumps_calls = 0
    lean_res5 = lean_session.step(req5)
    assert lean_res5["status"] == "decision" and lean_res5["action_id"] == res5["action_id"]
    assert digest_calls == 0
    assert dumps_calls == 0
    assert dict_calls == 0

    # 3. Direct PolicyRuntime.process + arbitrate (lean=False):
    #    process: 2 digests (row + features, down from 3) + 3 dumps (down from 4)
    #    arbitrate: 1 digest (row) + 1 dump (down from 2 each), AND detects in-place mutation!
    digest_calls = dumps_calls = 0
    row5_direct = deepcopy(row5)
    direct_proc = direct_rt.process({
        "stream_seq": 5,
        "observation": row5_direct,
        "source": "periodic_observer",
        "now_game_ms": row5_direct["t_game_ms"],
        "checkpoint_sha256": direct_rt.checkpoint_sha256,
        "command_enabled": True,
        "memory_only": False,
    })
    assert direct_proc["observation_sha256"] == res5["process"]["observation_sha256"]
    assert digest_calls == 2
    assert dumps_calls == 3

    digest_calls = dumps_calls = 0
    direct_arb = direct_rt.arbitrate(row5_direct, stream_seq=5)
    assert direct_arb == res5["arbitration"]
    assert digest_calls == 1
    assert dumps_calls == 1

    # Direct arbitrate after in-place mutation of the same dict must reject (never shortcut by `is`).
    row5_direct["can_decide"] = False
    mismatch = direct_rt.arbitrate(row5_direct, stream_seq=5)
    assert mismatch["reason"] == "periodic_anchor_mismatch"


def test_direct_process_input_bounds_and_source_type_isolation():
    norm = make_normalizer()
    rt = PolicyRuntime(
        backend=CounterBackend(),
        checkpoint_sha256="frozen",
        normalizer=norm,
    )
    rt.begin_episode(4, 7, initial_game_ms=100)

    # Reject NaN in observation or top-level metadata on direct process() calls.
    nan_obs = make_observation(1)
    nan_obs["self"]["hp_fraction"] = float("nan")
    with pytest.raises(ValueError):
        rt.process({"stream_seq": 1, "observation": nan_obs, "now_game_ms": 150})

    with pytest.raises(ValueError):
        rt.process({"stream_seq": 1, "observation": make_observation(1), "now_game_ms": 150, "extra": float("nan")})

    # Reject oversized observation or oversized top-level metadata (> MAX_REQUEST_BYTES) on direct process().
    huge = make_observation(1)
    huge["padding"] = "x" * MAX_REQUEST_BYTES
    with pytest.raises(ValueError, match="bounded reader"):
        rt.process({"stream_seq": 1, "observation": huge, "now_game_ms": 150})
    with pytest.raises(ValueError, match="bounded reader"):
        rt.process({
            "stream_seq": 1,
            "observation": make_observation(1),
            "now_game_ms": 150,
            "padding": "x" * MAX_REQUEST_BYTES,
        })

    # Exact original len(json.dumps(request, allow_nan=False)) boundary: at limit passes, +1 rejects.
    base_req = {
        "stream_seq": 1,
        "observation": make_observation(1),
        "now_game_ms": 150,
        "padding": "",
    }
    base_len = len(runtime_mod.json.dumps(base_req, allow_nan=False))
    pad_len = MAX_REQUEST_BYTES - base_len
    at_limit = {**base_req, "padding": "x" * pad_len}
    over_limit = {**base_req, "padding": "x" * (pad_len + 1)}
    assert len(runtime_mod.json.dumps(at_limit, allow_nan=False)) == MAX_REQUEST_BYTES
    assert len(runtime_mod.json.dumps(over_limit, allow_nan=False)) == MAX_REQUEST_BYTES + 1
    with pytest.raises(ValueError, match="bounded reader"):
        rt.process(over_limit)
    assert rt.process(at_limit)["status"] == "processed"
    rt.begin_episode(4, 7, initial_game_ms=100)

    # Source type isolation: str "1" vs int 1 on duplicate stream_seq must not collide in fingerprint.
    row = make_observation(1)
    first = rt.process({"stream_seq": 1, "observation": row, "now_game_ms": 150, "source": "1"})
    assert first["status"] == "processed"
    dup_same = rt.process({"stream_seq": 1, "observation": row, "now_game_ms": 150, "source": "1"})
    assert dup_same["status"] == "cached"
    dup_diff_type = rt.process({"stream_seq": 1, "observation": row, "now_game_ms": 150, "source": 1})
    assert dup_diff_type["reason"] == "duplicate_payload_changed"
