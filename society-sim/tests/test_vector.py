import json
from pathlib import Path
import re

import numpy as np
import pytest

from society_sim import VecSociety


@pytest.fixture
def fixture_paths(tmp_path):
    # Share the core test's small waynet and its competing chair and toilet options.
    root = Path(__file__).resolve().parents[2]
    source = (root / "Jivat/tests/society_core_contract.cpp").read_text()

    def fixture(name):
        return json.loads(re.search(rf'\b{name} = R"\((.*?)\)";', source, re.S).group(1))

    world, config = tmp_path / "world.json", tmp_path / "config.json"
    world.write_text(json.dumps(fixture("BackWorld")))
    settings = fixture("BackConfig")
    settings["decisions"]["teacher"].update(temperature=1, top=3)
    config.write_text(json.dumps(settings))
    return world, config


@pytest.fixture
def social_fixture_paths(tmp_path):
    world_data = {
        "format": "society-world",
        "version": 3,
        "world": "VEC_SOCIAL.ZEN",
        "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002651",
        "engine_commit": "test",
        "start": {"day": 0, "minute": 480},
        "clock": {"game_seconds_per_real_second": 14.5},
        "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
        "waypoints": [
            {"id": 0, "name": "WP_SQUARE", "pos": [0.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": None},
            {"id": 1, "name": "WP_TAVERN", "pos": [600.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": "TAVERN"},
            {"id": 2, "name": "WP_GATE", "pos": [-600.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": None},
            {"id": 3, "name": "WP_BARRACKS", "pos": [-900.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": "BARRACKS"},
            {"id": 4, "name": "WP_FIELD", "pos": [0.0, 0.0, 800.0], "freepoint": False, "near_waypoint": None, "room": None},
            {"id": 5, "name": "WP_SHRINE", "pos": [0.0, 0.0, -700.0], "freepoint": False, "near_waypoint": None, "room": None},
            {"id": 6, "name": "WP_CAVE", "pos": [5000.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": None},
            {"id": 7, "name": "FP_SMALLTALK_01", "pos": [100.0, 0.0, 0.0], "freepoint": True, "near_waypoint": 0, "room": None},
            {"id": 8, "name": "FP_CAMPFIRE_01", "pos": [550.0, 0.0, 50.0], "freepoint": True, "near_waypoint": 1, "room": None},
        ],
        "rooms": [
            {"name": "BARRACKS", "owner_npc": None, "owner_guild": 2},
            {"name": "TAVERN", "owner_npc": None, "owner_guild": None},
        ],
        "edges": [
            [0, 1, 600], [0, 2, 600], [0, 4, 800], [0, 5, 700],
            [1, 0, 600],
            [2, 0, 600], [2, 3, 300],
            [3, 2, 300],
            [4, 0, 800],
            [5, 0, 700],
        ],
        "objects": [
            {"id": 0, "vob": "BED_1", "scheme": "BEDHIGH", "focus": "", "pos": [-900.0, 0.0, 0.0], "waypoint": 3, "owner_npc": None, "owner_guild": None, "room": "BARRACKS", "container": False},
            {"id": 1, "vob": "BED_2", "scheme": "BEDHIGH", "focus": "", "pos": [600.0, 0.0, 0.0], "waypoint": 1, "owner_npc": None, "owner_guild": None, "room": "TAVERN", "container": False},
            {"id": 2, "vob": "BENCH_1", "scheme": "BENCH", "focus": "", "pos": [0.0, 0.0, 0.0], "waypoint": 0, "owner_npc": None, "owner_guild": None, "room": None, "container": False},
            {"id": 3, "vob": "STOVE_1", "scheme": "STOVE", "focus": "", "pos": [600.0, 0.0, 0.0], "waypoint": 1, "owner_npc": None, "owner_guild": None, "room": "TAVERN", "container": False},
        ],
        "npcs": [
            {"id": "VLK_400_CARDIF", "key": "VLK_400_CARDIF#0", "name": "Cardif", "guild": 3, "person": True, "start_waypoint": 1, "start_aistate": None, "walk_cm_per_s": 115.0, "mm_schedule": None,
             "routine": [{"start": 480, "end": 1320, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_TAVERN"},
                         {"start": 1320, "end": 480, "state": "ZS_GOTOBED", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
            {"id": "VLK_409_ZURIS", "key": "VLK_409_ZURIS#0", "name": "Zuris", "guild": 3, "person": True, "start_waypoint": 0, "start_aistate": None, "walk_cm_per_s": 115.0, "mm_schedule": None,
             "routine": [{"start": 480, "end": 1200, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
                         {"start": 1200, "end": 480, "state": "ZS_GOTOBED", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
            {"id": "BAU_900_LOBART", "key": "BAU_900_LOBART#0", "name": "Lobart", "guild": 8, "person": True, "start_waypoint": 4, "start_aistate": None, "walk_cm_per_s": 115.0, "mm_schedule": None,
             "routine": [{"start": 420, "end": 960, "state": "ZS_PICK_FP", "waypoint": 4, "waypoint_name": "WP_FIELD"},
                         {"start": 967, "end": 1380, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
                         {"start": 1380, "end": 420, "state": "ZS_GOTOBED", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
            {"id": "MIL_301_PABLO", "key": "MIL_301_PABLO#0", "name": "Pablo", "guild": 2, "person": True, "start_waypoint": 2, "start_aistate": None, "walk_cm_per_s": 115.0, "mm_schedule": None,
             "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
            {"id": "MIL_302_MIKA", "key": "MIL_302_MIKA#0", "name": "Mika", "guild": 2, "person": True, "start_waypoint": 2, "start_aistate": None, "walk_cm_per_s": 115.0, "mm_schedule": None,
             "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
            {"id": "VLK_410_DIEGO", "key": "VLK_410_DIEGO#0", "name": "Diego", "guild": 3, "person": True, "start_waypoint": 0, "start_aistate": None, "walk_cm_per_s": 125.0, "mm_schedule": None,
             "routine": [{"start": 480, "end": 1140, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
                         {"start": 1140, "end": 480, "state": "ZS_GOTOBED", "waypoint": 3, "waypoint_name": "WP_BARRACKS"}]},
            {"id": "ORC_001_SCOUT", "key": "ORC_001_SCOUT#0", "name": "Orc", "guild": 60, "person": False, "start_waypoint": 6, "start_aistate": "ZS_MM_ALLSCHEDULER", "walk_cm_per_s": 100.0,
             "mm_schedule": [["ZS_MM_RTN_SLEEP", 22, 6], ["ZS_MM_RTN_EATGROUND", 6, 22]], "routine": []},
        ],
    }
    config_data = {
        "format": "society-config",
        "version": 1,
        "needs": [
            {"id": "food", "name": "food", "empty_hours": 16, "low": 0.4, "critical": 0.15, "start": 1.0, "awake_only": False},
            {"id": "sleep", "name": "sleep", "empty_hours": 20, "low": 0.35, "critical": 0.1, "start": 1.0, "awake_only": True},
            {"id": "social", "name": "social", "empty_hours": 12, "low": 0.5, "critical": 0.15, "start": 0.4, "awake_only": True},
            {"id": "work", "name": "work", "empty_hours": 14, "low": 0.3, "critical": 0.1, "start": 1.0, "awake_only": True},
            {"id": "leisure", "name": "leisure", "empty_hours": 24, "low": 0.3, "critical": 0.1, "start": 1.0, "awake_only": True},
        ],
        "states": [
            {"state": "ZS_GOTOBED", "kind": "anchor", "asleep": False, "fill_hours": {}},
            {"state": "ZS_SLEEP", "kind": "anchor", "asleep": True, "fill_hours": {"sleep": 8}},
            {"state": "ZS_STAND_GUARDING", "kind": "anchor", "asleep": False, "fill_hours": {"work": 2}},
            {"state": "ZS_PICK_FP", "kind": "anchor", "asleep": False, "fill_hours": {"work": 2}},
            {"state": "ZS_COOK_STOVE", "kind": "anchor", "asleep": False, "fill_hours": {"work": 2, "food": 1}},
            {"state": "ZS_STAND_WP", "kind": "free", "asleep": False, "fill_hours": {}},
            {"state": "ZS_SMALLTALK", "kind": "free", "asleep": False, "fill_hours": {"social": 1}},
            {"state": "ZS_SIT_BENCH", "kind": "free", "asleep": False, "fill_hours": {"leisure": 3}},
            {"state": "ZS_SIT_CAMPFIRE", "kind": "free", "asleep": False, "fill_hours": {"social": 3, "leisure": 3}},
            {"state": "ZS_STAND_EATING", "kind": "free", "asleep": False, "fill_hours": {"food": 1}},
            {"state": "ZS_MM_ALLSCHEDULER", "kind": "free", "asleep": False, "fill_hours": {}},
            {"state": "ZS_MM_RTN_SLEEP", "kind": "anchor", "asleep": True, "fill_hours": {"sleep": 8}},
            {"state": "ZS_MM_RTN_EATGROUND", "kind": "free", "asleep": False, "fill_hours": {"food": 2}},
        ],
        "object_kinds": [
            {"kind": "bed", "schemes": ["BEDHIGH"], "freepoints": [], "state": "ZS_SLEEP", "fill_hours": {"sleep": 8}, "capacity": 1, "minutes": 480},
            {"kind": "bench", "schemes": ["BENCH"], "freepoints": [], "state": "ZS_SIT_BENCH", "fill_hours": {"leisure": 3}, "capacity": 1, "minutes": 60},
            {"kind": "stove", "schemes": ["STOVE"], "freepoints": [], "state": "ZS_COOK_STOVE", "fill_hours": {"work": 2, "food": 1}, "capacity": 2, "minutes": 60},
            {"kind": "smalltalk", "schemes": [], "freepoints": ["FP_SMALLTALK"], "state": "ZS_SMALLTALK", "fill_hours": {"social": 1}, "capacity": 2, "minutes": 30},
            {"kind": "campfire", "schemes": [], "freepoints": ["FP_CAMPFIRE"], "state": "ZS_SIT_CAMPFIRE", "fill_hours": {"social": 3, "leisure": 3}, "capacity": 4, "minutes": 60},
        ],
        "decisions": {
            "menu": 32,
            "travel_limit_min": 60,
            "min_dwell_min": 10,
            "recheck_min": 30,
            "posts_release_for_needs": True,
            "post_states": ["ZS_STAND_GUARDING"],
            "no_needs_guilds": [59],
            "protected": None,
            "guild_names": {"GIL_PAL": 1, "GIL_MIL": 2, "GIL_VLK": 3, "GIL_BAU": 8},
            "teacher": {
                "n": 4, "m": 2,
                "weights": {"food": 1, "sleep": 1, "social": 1, "work": 1, "leisure": 1},
                "horizon_min": 60, "travel_cost_per_min": 0.005, "inertia": 0.05, "temperature": 0.0, "top": 1,
            },
        },
        "traits": {
            "cards": None,
            "scales": ["talk"],
            "middle": 3,
            "noise": 0.05,
            "decay": [{"scale": "talk", "need": "social", "per_point": 0.15}],
        },
        "social": {
            "enabled": True,
            "off_duty_state": "ZS_STAND_WP",
            "talk_state": "ZS_SMALLTALK",
            "meal_state": "ZS_STAND_EATING",
            "merchant_ids": ["VLK_409_ZURIS"],
            "innkeeper_ids": ["VLK_400_CARDIF"],
            "food_states": ["PICK_FP"],
            "guild_roles": [
                {"guilds": [1, 2, 4, 5, 14], "role": "salaried", "duty": "guard"},
                {"guilds": [8], "role": "producer", "duty": "laborer"},
            ],
            "equal_simulation": True,
            "paired_social_only": True,
            "strict_economy": True,
            "private_hiring": True,
            "households": True,
            "supply_orders": True,
            "food_reserve": True,
            "food_lifetime_hours": 48,
            "start_gold": 30,
            "start_food": 2,
            "base_meal_price": 6,
            "base_food_price": 8,
            "base_goods_price": 16,
            "default_shift_pay": 25,
            "shift_hours": 8,
            "chat_range_min": 15,
            "gossip_range_min": 30,
            "task_range_min": 60,
            "pair_cooldown_min": 60,
            "steal_cooldown_hours": 12,
            "gossip_ttl_days": 3,
            "major_ttl_days": 14,
            "merchant_refuse_aff": -50,
            "merchant_target_food": 20,
        },
    }
    world, config = tmp_path / "social_world.json", tmp_path / "social_config.json"
    world.write_text(json.dumps(world_data))
    config.write_text(json.dumps(config_data))
    return world, config


def assert_batch_equal(actual, expected):
    for name in ("world", "npc", "mask", "own", "options"):
        np.testing.assert_array_equal(actual[name], expected[name])


def test_parallel_matches_independent_worlds(fixture_paths):
    seeds = [1, 13]
    batch_sim = VecSociety(*fixture_paths, seeds, threads=2, record_events=True)
    assert batch_sim.feature_version == 2
    assert batch_sim.self_dim > 0
    assert batch_sim.ctx_dim > 0
    assert batch_sim.persona_dim >= 0
    assert batch_sim.self_dim + batch_sim.ctx_dim + batch_sim.persona_dim == len(batch_sim.own_feature_names)

    serial = [VecSociety(*fixture_paths, [seed], record_events=True) for seed in seeds]
    horizon = batch_sim.start_time + 8 * 3600
    rows_seen = 0

    while True:
        batch = batch_sim.advance(horizon)
        individual = [sim.advance(horizon) for sim in serial]
        rows = len(batch["npc"])
        assert batch_sim.times == [sim.times[0] for sim in serial]
        assert batch["own"].shape == (rows, len(batch_sim.own_feature_names))
        assert batch["options"].shape == (
            rows, batch_sim.stride, len(batch_sim.option_feature_names)
        )
        np.testing.assert_array_equal(
            batch["world"], np.repeat(np.arange(len(serial)), [len(b["npc"]) for b in individual])
        )
        for i, other in enumerate(individual):
            for name in ("npc", "mask", "own", "options"):
                np.testing.assert_array_equal(batch[name][batch["world"] == i], other[name])

        if rows:
            selected = batch_sim.act_teacher()
            for i, sim in enumerate(serial):
                if len(individual[i]["npc"]):
                    np.testing.assert_array_equal(selected[batch["world"] == i], sim.act_teacher())
        assert batch_sim.events() == [sim.events()[0] for sim in serial]
        rows_seen += rows
        if not rows:
            break

    assert rows_seen > len(seeds)
    assert batch_sim.times == [horizon] * len(seeds)


def test_actions_and_pending_snapshot(fixture_paths):
    vec = VecSociety(*fixture_paths, [1, 13], threads=2, record_events=True)
    horizon = vec.start_time + 8 * 3600
    batch = vec.advance(horizon)
    saved = vec.save()
    scores = vec.teacher_scores()
    baseline = {name: data.copy() for name, data in batch.items()}
    assert all(data.flags.c_contiguous and not data.flags.writeable for data in batch.values())

    valid = np.argmax(batch["mask"], axis=1)
    invalid = valid.copy()
    invalid[-1] = np.flatnonzero(batch["mask"][-1] == 0)[0]
    with pytest.raises(ValueError, match="row's mask"):
        vec.act(invalid)
    with pytest.raises(ValueError, match="every pending row"):
        vec.act(valid[:-1])
    with pytest.raises(TypeError, match="one-dimensional integer"):
        vec.act(valid.astype(np.float32))
    with pytest.raises(RuntimeError, match="answer the pending batch"):
        vec.advance(horizon)

    selected = vec.act_teacher()
    after = vec.advance(horizon)
    journal = vec.events()

    vec.reset([101, 102])
    assert_batch_equal(vec.restore(saved), baseline)
    np.testing.assert_array_equal(vec.teacher_scores(), scores)
    np.testing.assert_array_equal(vec.act_teacher(), selected)
    assert_batch_equal(vec.advance(horizon), after)
    assert vec.events() == journal
    assert_batch_equal(batch, baseline)

    separate = VecSociety(*fixture_paths, [1, 13])
    with pytest.raises(ValueError, match="another VecSociety"):
        separate.restore(saved)
    with pytest.raises(RuntimeError, match="journaling is disabled"):
        separate.events()
    separate.advance(horizon)
    separate.act(valid)


def test_social_proposals_contracts_snapshot_and_empty_menus(social_fixture_paths):
    vec = VecSociety(*social_fixture_paths, [7, 19], threads=2, record_events=True)
    assert vec.feature_version == 2
    assert vec.self_dim > 0
    assert vec.ctx_dim > 0
    assert vec.persona_dim == 1
    assert vec.self_dim + vec.ctx_dim + vec.persona_dim == len(vec.own_feature_names)

    own_cols = {name: idx for idx, name in enumerate(vec.own_feature_names)}
    opt_cols = {name: idx for idx, name in enumerate(vec.option_feature_names)}
    assert "social.proposal.pending" in own_cols
    assert "social.contract.private_job" in own_cols
    assert "social.contract.supply_order" in own_cols
    assert "social.own_shop.is_merchant" in own_cols
    assert "social.is_social" in opt_cols
    assert "social.action.19" in opt_cols
    assert "social.action.20" in opt_cols

    horizon = vec.start_time + 2 * 86400
    seen_social = False
    seen_proposal = False
    seen_contract_or_shop = False
    snapshot_checked = False
    steps = 0

    while True:
        batch = vec.advance(horizon)
        rows = len(batch["npc"])
        if rows == 0:
            assert batch["own"].shape == (0, len(vec.own_feature_names))
            assert batch["options"].shape == (0, vec.stride, len(vec.option_feature_names))
            assert batch["mask"].shape == (0, vec.stride)
            with pytest.raises(RuntimeError, match="no pending decision batch"):
                vec.act_teacher()
            with pytest.raises(RuntimeError, match="no pending decision batch"):
                vec.act(np.zeros(0, dtype=np.int64))
            break

        steps += 1
        own = batch["own"]
        options = batch["options"]
        mask = batch["mask"].astype(bool)

        social_opt_mask = mask & (options[:, :, opt_cols["social.is_social"]] > 0.5)
        if np.any(social_opt_mask):
            seen_social = True

        prop_rows = own[:, own_cols["social.proposal.pending"]] > 0.5
        if np.any(prop_rows):
            seen_proposal = True
            # Incoming proposal rows offer the 2-option RespondAccept / RespondDecline menu.
            for r in np.flatnonzero(prop_rows):
                assert int(mask[r].sum()) == 2
                valid_opts = options[r, mask[r]]
                assert np.any(valid_opts[:, opt_cols["social.action.19"]] > 0.5)
                assert np.any(valid_opts[:, opt_cols["social.action.20"]] > 0.5)

        if (
            np.any(own[:, own_cols["social.own_shop.is_merchant"]] > 0.5)
            or np.any(own[:, own_cols["social.contract.supply_order"]] > 0.0)
            or np.any(own[:, own_cols["social.contract.private_job"]] > 0.0)
            or np.any(options[:, :, opt_cols["social.term.contract"]] > 0.0)
        ):
            seen_contract_or_shop = True

        if not snapshot_checked and (seen_proposal or steps >= 4):
            saved = vec.save()
            scores = vec.teacher_scores()
            baseline = {name: data.copy() for name, data in batch.items()}
            selected = vec.act_teacher()
            next_batch = vec.advance(horizon)
            journal = vec.events()

            vec.reset([107, 119])
            assert_batch_equal(vec.restore(saved), baseline)
            np.testing.assert_array_equal(vec.teacher_scores(), scores)
            np.testing.assert_array_equal(vec.act_teacher(), selected)
            assert_batch_equal(vec.advance(horizon), next_batch)
            assert vec.events() == journal
            snapshot_checked = True
            if len(next_batch["npc"]) == 0:
                break
            vec.act_teacher()
        else:
            vec.act_teacher()

    assert vec.times == [horizon, horizon]
    assert snapshot_checked
    assert seen_social
    assert seen_proposal
    assert seen_contract_or_shop

    # Advancing at an already-reached horizon produces an empty batch cleanly.
    empty = vec.advance(horizon)
    assert len(empty["npc"]) == 0
    assert empty["own"].shape == (0, len(vec.own_feature_names))
    assert empty["options"].shape == (0, vec.stride, len(vec.option_feature_names))
