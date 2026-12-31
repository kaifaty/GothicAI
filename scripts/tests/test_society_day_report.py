from __future__ import annotations

import csv
import hashlib
import json
import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parents[1]))
import society_day_report as rpt
import society_nutrition as nutrition
import society_poverty as poverty
import society_retention as retention
import society_storage as storage
import society_worldgen as worldgen
import society_viability_sweep as sweep
import society_village as village
import society_weekly_cash as weekly


def _write_v7_journal(path: Path, records: list[tuple[int, int, int, int, int, int, int, int]]) -> None:
    states = ["ZS_STAND_WP", "ZS_SMALLTALK"]
    needs = ["food", "social"]
    policy = "teacher"
    buf = bytearray()
    buf += rpt.JOURNAL_HEADER.pack(
        b"GSOCJRNL", 7, rpt.JOURNAL_RECORD.size, 0x1234, 42, 8 * 3600, 4, 4, len(states)
    )
    for s in states:
        b = s.encode()
        buf += struct.pack("<H", len(b)) + b
    buf += struct.pack("<QI", 0x5678, len(needs))
    for n in needs:
        b = n.encode()
        buf += struct.pack("<H", len(b)) + b
    pb = policy.encode()
    buf += struct.pack("<H", len(pb)) + pb
    buf += struct.pack("<I", 32)
    for rec in records:
        buf += rpt.JOURNAL_RECORD.pack(*rec)
    path.write_bytes(bytes(buf))


def test_read_journal_v7_and_social_metrics(tmp_path: Path) -> None:
    t0 = 8 * 3600
    records = [
        (t0 + 60, 0, rpt.SOCIAL_PROPOSED, 0, 0, 1, 1, 0),
        (t0 + 60, 1, rpt.SOCIAL_RESPONDED, 1, 0, 1, 0, 0),
        (t0 + 60, 0, rpt.SOCIAL_PAIRED, 0, 0, 1, 1, 0),
        (t0 + 65, 0, rpt.SOCIAL_PAIRED, 0, 0, 7, 1, 0),  # HelpShareFood start — must not inflate paired_started chats
        (t0 + 120, 2, rpt.SOCIAL_PAIRED, 2, 0, 2, 0, 0),
        (t0 + 1260, 0, rpt.SOCIAL_PAIRED, 1, 0, 1, 1, 0),
        (t0 + 1260, 1, rpt.SOCIAL_PAIRED, 3, 0, 1, 0, 0),
        (t0 + 1260, 2, rpt.SOCIAL_PAIRED, 3, 0, 1, 0, 0),
        (t0 + 1260, 0, rpt.GOSSIP_PASSED, 2, 0, 1, 3, 200),
        (t0 + 1300, 1, rpt.TRADE_DONE, rpt.ACT_TRADE_MEAL, 0, 3, 6, 1),
        (t0 + 1320, 1, rpt.TRADE_DONE, rpt.ACT_TRADE_FOOD, 0, 3, 8, 2),
        (t0 + 1340, 2, rpt.TRADE_DONE, rpt.ACT_TRADE_GOODS, 0, 3, 16, 1),
        (t0 + 1360, 0, rpt.HELP_GIVEN, 9, 0, 2, 1, 0),
        (t0 + 1380, 0, rpt.TASK_CHANGED, rpt.TASK_STATUS_ACTIVE, 0, 1, 1, 1),
        (t0 + 1400, 0, rpt.TASK_CHANGED, rpt.TASK_STATUS_DONE, 0, 1, 1, 1),
        (t0 + 1410, 1, rpt.TASK_CHANGED, rpt.TASK_STATUS_FAILED, 0, 2, 1, 0),
        (t0 + 1420, 2, rpt.CONFLICT_HAPPENED, 11, 0, 1, 0, 0),
        (t0 + 1440, 2, rpt.CONFLICT_HAPPENED, rpt.ACT_CONFLICT_AMENDS, 0, 1, 5, 0),
        (t0 + 1460, 3, rpt.SHIFT_HANDOFF, 2, 0, 0, 0, 25),
        (t0 + 1480, 2, rpt.STEAL_HAPPENED, 0, 0, 1, 4, 0),
        (t0 + 1500, 2, rpt.STEAL_HAPPENED, 1, 0, 1, 0, 1),
        (t0 + 1520, 0, rpt.SOCIAL_RESPONDED, 0, 0, 1, 2, 0),
    ]
    jpath = tmp_path / "v7.journal"
    _write_v7_journal(jpath, records)

    j = rpt.read_journal(jpath)
    assert j["version"] == 7
    assert j["policy"] == "teacher"
    assert len(j["records"]) == len(records)
    assert list(j["records"]) == list(j["records"]) == records  # every measure passes over them anew
    assert j["records"][2:5] == records[2:5] and j["records"][len(records) :] == []
    cut = tmp_path / "cut.journal"
    cut.write_bytes(jpath.read_bytes()[:-1])
    with pytest.raises(struct.error):
        rpt.read_journal(cut)

    sm = rpt.social_metrics(j, days=2)
    assert sm["proposed"] == 1
    assert sm["accepted"] == 1
    assert sm["declined"] == 1
    assert sm["accept_rate"] == 0.5
    assert sm["paired_started"] == 1
    assert sm["group_joins"] == 1
    assert sm["paired_finished"] == 1
    assert sm["gossips"] == 1
    assert sm["trades_meal"] == 1
    assert sm["trades_food"] == 1
    assert sm["trades_goods"] == 1
    assert sm["helps"] == 1
    assert sm["tasks_created"] == 1
    assert sm["tasks_done"] == 1
    assert sm["tasks_failed"] == 1
    assert sm["conflicts"] == 1
    assert sm["amends"] == 1
    assert sm["shift_handoffs"] == 1
    assert sm["steals_unseen"] == 1
    assert sm["steals_caught"] == 1
    assert sm["unique_social_npcs"] == 4


def test_rules_equal_simulation_and_social_choice_mask(tmp_path: Path) -> None:
    world = {
        "waypoints": [
            {"id": 0, "name": "WP_0", "pos": [0.0, 0.0, 0.0], "freepoint": False, "near_waypoint": None, "room": None}
        ],
        "edges": [],
        "clock": {"game_seconds_per_real_second": 14.5},
        "movement": {"walk_cm_per_s": 115.0},
        "rooms": [],
        "objects": [],
        "npcs": [
            {"id": "PAL_200_HAGEN", "key": "PAL_200_HAGEN#0", "guild": 1, "person": True, "routine": []},
            {"id": "ORC_01", "key": "ORC_01#0", "guild": 59, "person": True, "routine": []},
        ],
    }
    config = {
        "needs": [{"id": "food", "low": 0.4, "critical": 0.15}],
        "states": [{"state": "ZS_STAND_WP", "kind": "free", "fill_hours": {}}],
        "object_kinds": [],
        "decisions": {
            "travel_limit_min": 60,
            "post_states": ["ZS_STAND_GUARDING"],
            "posts_release_for_needs": True,
            "no_needs_guilds": [59],
            "guild_names": {"GIL_PAL": 1},
        },
        "social": {"enabled": True, "equal_simulation": True},
    }
    rules = rpt.Rules(world, config, tmp_path / "social_config.json")
    assert rules.social_enabled
    assert rules.equal_simulation
    assert rules.decider == {0}
    assert rules.protected == set()

    journal = {
        "version": 7,
        "states": ["ZS_STAND_WP"],
        "needs": ["food"],
        "records": [
            (8 * 3600, 0, rpt.ACTION_CHOSEN, 1, 0, rpt.SOCIAL_KIND, 0, 1),
            (8 * 3600, 0, rpt.ACTION_CHOSEN, 1, 0, rpt.NO_KIND, 0, rpt.NO_OBJECT),
            (8 * 3600, 0, rpt.ACTION_CHOSEN, 0, 0, rpt.NO_KIND, rpt.NO_OBJECT, rpt.NO_OBJECT),
        ],
    }
    ch = rpt.check_choices(journal, rules)
    assert ch["out_of_mask"] == 0
    assert ch["over_capacity"] == 0
    assert ch["choices"]["social"] == 1
    assert ch["choices"]["routine"] == 2

    assert ch["unchecked_social_choices"] == 1
    journal["version"] = 8
    journal["records"].insert(0, (8 * 3600, 0, rpt.DECISION_REQUESTED, 1, 0, 2, 2, (1 << 30) | (1 << 1)))
    assert rpt.check_choices(journal, rules)["out_of_mask"] == 0
    journal["records"][1] = (8 * 3600, 0, rpt.ACTION_CHOSEN, 1, 0, rpt.SOCIAL_KIND, 0, 18)
    assert rpt.check_choices(journal, rules)["out_of_mask"] == 1


def test_generated_world_routes_and_resources():
    for preset in worldgen.PRESETS:
        files = worldgen.generate(preset, 41)
        world = files["world.json"]
        points = world["waypoints"]
        roads = {p["id"]: set() for p in points if not p["freepoint"]}
        for a, b, distance in world["edges"]:
            assert a != b and distance > 0
            roads[a].add(b)
        assert all(a in roads[b] for a in roads for b in roads[a])
        seen, pending = set(), [0]
        while pending:
            node = pending.pop()
            if node not in seen:
                seen.add(node)
                pending.extend(roads[node] - seen)
        assert seen == roads.keys()
        for p in points:
            if p["freepoint"]:
                assert p["near_waypoint"] in seen
        assert all(obj["waypoint"] in seen for obj in world["objects"])
        assert all(npc["start_waypoint"] in seen for npc in world["npcs"])
        if preset == "region":
            assert len(world["npcs"]) >= 1000
        if preset == "scarcity":
            social = files["config.json"]["social"]
            assert social["start_food"] == 0 and social["forage_capacity"] == 1
            assert len([p for p in points if not p["room"]]) == 1
            assert social["forage_regen_hours"] >= 365 * 24


def test_generated_pair_changes_only_assignments(tmp_path, monkeypatch):
    shocks = tmp_path / "events.json"
    shocks.write_text('[{"day":7,"kind":"crop_loss","fraction":0.5}]', encoding="utf-8")
    for run in ("control", "shock"):
        args = ["worldgen", "--pair", "--out", str(tmp_path / run), "--seed", "41"]
        if run == "shock":
            args += ["--shocks", str(shocks)]
        monkeypatch.setattr(sys, "argv", args)
        worldgen.main()
    root = tmp_path / "control"
    for path in root.rglob("*.json"):
        if path.name != "shocks.json":
            assert path.read_bytes() == (tmp_path / "shock" / path.relative_to(root)).read_bytes()
    assert json.loads((tmp_path / "shock/shocks.json").read_bytes()) == json.loads(shocks.read_bytes())
    assigned, free = ({p.name: json.loads(p.read_bytes()) for p in (root / mode).glob("*.json")}
                      for mode in ("assigned", "free"))
    config = free["config.json"]["social"]
    assert config["uniform_start"] and not any(config[k] for k in ("guild_roles", "merchant_ids", "innkeeper_ids"))
    other = assigned["config.json"]["social"]
    assert len(other["merchant_ids"]) == 2
    other.update(merchant_ids=[], guild_roles=[])
    for files in (assigned, free):
        world = files["world.json"]
        world.pop("data_fingerprint")
        assert len(world["npcs"]) == len(files["skills.json"]) == len(files["cards.json"]["cards"]) == 30
        for npc in world["npcs"]:
            routine = npc.pop("routine")
            if files is free:
                assert npc["guild"] == 0 and npc["mm_schedule"] is None and npc["start_aistate"] is None
                assert len(routine) == 1 and routine[0]["state"] == "ZS_STAND_WP"
                assert routine[0]["waypoint"] == npc["start_waypoint"]
    assert assigned == free


def test_village_reference_inputs(tmp_path, monkeypatch):
    import pytest

    # Keep the six-world #3038 comparison independent of future preset tuning.
    for free, expected in (
        (False, "69f1b2f3c50dc9739e9e0eb44b82d6cbc2cbec400e9e3ec3d29a8225e4a3e820"),
        (True, "83fac1958f0d7c79e44ae968bd3e1a17c8eb02e25a285c9db2911377066d8d62"),
    ):
        digest = hashlib.sha256()
        for seed in village.VILLAGE_SEEDS:
            files = village.village(seed, free, "full")
            for name in ("world.json", "config.json", "cards.json", "skills.json"):
                digest.update(worldgen.encode(files[name]).encode())
        assert digest.hexdigest() == expected

    calls = []
    monkeypatch.setattr(village.subprocess, "run", lambda cmd, check: calls.append(cmd))
    monkeypatch.setattr(village, "summarize", lambda path, seed, layout, mode, days: [{"layout": layout}])
    policies = ("closed", "spot", "spot-open", "advance", "advance-open", "port", "port-stock", "port-advance")
    offers = ("first", "single", "nearby", "compare", "counter")
    for name, options, expected in (
        ("default", [], "rotate"),
        ("current", ["--profile", "current"], "rotate"),
        ("v11", ["--profile", "experimental", "--portion-kcal", "1000"], "rotate"),
        ("basket", ["--profile", "experimental", "--portion-kcal", "1500", "--satiety-percent", "110", "--product-meals"], "rotate"),
        ("depleted", ["--profile", "experimental", "--depletion-work"], "rotate"),
        ("packed", ["--profile", "experimental", "--pack-meals"], "rotate"),
        ("takeaway", ["--profile", "experimental", "--single-portion"], "rotate"),
        *(("energy-" + mode, ["--profile", "experimental", "--energy-plan", mode], "rotate")
          for mode in ("off", "meal", "load", "both")),
        ("early", ["--profile", "experimental", "--meal-plan", "early"], "rotate"),
        ("v9", ["--profile", "experimental", "--meal-plan", "off"], "rotate"),
        ("v8", ["--profile", "experimental", "--export-policy", "v8"], "rotate"),
        ("inherit", ["--profile", "experimental"], "rotate"),
        ("shelf", ["--profile", "experimental", "--demand-plan", "shelf"], "rotate"),
        ("history", ["--profile", "experimental", "--demand-plan", "history"], "rotate"),
        *((term, ["--profile", "experimental", "--counter", term], term) for term in ("relay", "daily", "weekly", "rotate")),
        ("solo", ["--profile", "experimental", "--counter", "solo"], "solo"),
        ("shift", ["--profile", "experimental", "--field-shift"], "rotate"),
        ("skilled", ["--profile", "experimental", "--field-shift", "--skilled-shift"], "rotate"),
        ("mentor", ["--profile", "experimental", "--mentoring"], "rotate"),
        *((offer, ["--profile", "experimental", "--local-offers", offer], "rotate") for offer in offers),
        ("both", ["--profile", "experimental", "--field-shift", "--skilled-shift", "--mentoring"], "rotate"),
        ("v3", ["--counter", "relay", "--profile", "experimental", "--demand-plan", "shelf", "--export-policy", "closed"], "relay"),
        ("v2", ["--counter", "relay", "--profile", "experimental", "--delivery", "--demand-plan", "shelf", "--export-policy", "closed"], "relay"),
        ("v1", ["--profile", "experimental", "--delivery", "--counter", "off", "--demand-plan", "shelf", "--export-policy", "closed"], "off"),
        ("export", ["--profile", "experimental", "--counter", "relay", "--export-market"], "relay"),
        *((p, ["--profile", "experimental", "--export-policy", p], "rotate") for p in policies),
        ("reference", ["--profile", "reference"], "off"),
        ("paired", ["--profile", "paired"], "off"),
    ):
        calls.clear()
        out = tmp_path / name
        if name in ("v1", "v2", "v3", "v8", "v9"):
            options.extend(["--energy-plan", "off"])
        if name in ("v1", "v2", "v3", "v8"):
            options.extend(["--meal-plan", "off"])
        monkeypatch.setattr(sys, "argv", ["village", "--runner", "day", "--seed", "1", "--out", str(out), *options])
        village.main()
        assert len(calls) == (2 * len(village.MODES) if name == "paired" else 2)
        with (out / "comparison.csv").open() as stream:
            for cmd, row in zip(calls, csv.DictReader(stream), strict=True):
                counter = expected if cmd[-1].name == "assigned" else "off"
                assert row.get("counter", "off") == counter
                offer = None if name in ("reference", "paired") else name if name in offers else "nearby"
                assert ("--local-offers" in cmd) == bool(offer)
                assert row.get("local_offers") == offer
                if offer:
                    assert cmd[cmd.index("--local-offers") + 1] == offer
                assert ("--depletion-work" in cmd) == (name == "depleted")
                assert row.get("depletion_work") == ("True" if name == "depleted" else None)
                assert ("--pack-meals" in cmd) == (name == "packed")
                assert ("--single-portion" in cmd) == (name == "takeaway")
                assert row.get("pack_meals") == ("True" if name == "packed" else None)
                assert row.get("single_portion") == ("True" if name == "takeaway" else None)
                kcal, duration = (1800, 120) if cmd[-1].name == "assigned" else (2000, 150)
                if name in ("paired", "reference", "v11"):
                    kcal, duration = 1000, 100
                if name == "basket":
                    kcal, duration = 1500, 110
                products = kcal > 1000 and not ("--shift-pay" in options and options[options.index("--shift-pay")+1] in ("mixed", "food"))
                assert ("--product-meals" in cmd) == products
                assert ("--portion-kcal" in cmd) == (kcal != 1000)
                assert ("--satiety-percent" in cmd) == (duration != 100)
                if kcal != 1000:
                    assert cmd[cmd.index("--portion-kcal")+1] == str(kcal)
                    assert cmd[cmd.index("--satiety-percent")+1] == str(duration)
                if name not in ("paired", "reference"):
                    assert row["portion_kcal"] == str(kcal)
                    assert row["satiety_percent"] == str(duration)
                    assert row["product_meals"] == str(products)
                else:
                    assert not {"portion_kcal", "satiety_percent", "product_meals"}.intersection(row)
                energy = options[options.index("--energy-plan") + 1] if "--energy-plan" in options else None
                if energy is None and name not in ("reference", "paired"):
                    energy = "meal" if cmd[-1].name == "assigned" else "load"
                assert row.get("energy_plan") == energy
                assert ("--energy-plan" in cmd) == (energy not in (None, "off"))
                if energy not in (None, "off"):
                    assert cmd[cmd.index("--energy-plan") + 1] == energy
                inherited = name.startswith("energy-") or name in (
                    "v11", "basket", "depleted", "packed", "takeaway", "default", "current", "early", "v9", "v8", "inherit", "solo", "relay", "daily",
                    "weekly", "rotate", "shelf", "history", "v3", "mentor", *policies, *offers)
                skilled = name in ("skilled", "both") or (inherited and cmd[-1].name == "assigned")
                assert ("--mentoring" in cmd) == (name in ("mentor", "both") and skilled)
                assert row.get("mentoring") == (str(skilled) if name in ("mentor", "both") else None)
                assert ("--skilled-shift" in cmd) == skilled
                assert ("--field-shift" in cmd) == (skilled or name == "shift")
                if name != "paired":
                    assert row["skilled_shift"] == str(skilled)
                    policy = "spot-open" if cmd[-1].name == "assigned" else "port-advance"
                    if name == "v8" and cmd[-1].name == "free":
                        policy = "closed"
                    if name in policies:
                        policy = name
                    elif name in ("v1", "v2", "v3", "reference"):
                        policy = "closed"
                    elif name == "export":
                        policy = "spot"
                    assert row["export_policy"] == policy
                    assert row["export_market"] == str(policy != "closed")
                assert ("--export-market" in cmd) == (name == "export")
                targeted = name not in ("reference", "paired", "export")
                assert ("--export-policy" in cmd) == targeted
                if targeted:
                    assert cmd[cmd.index("--export-policy") + 1] == policy
                plan = "history" if cmd[-1].name == "free" else "shelf"
                if name in ("shelf", "v1", "v2", "v3", "history"):
                    plan = "history" if name == "history" else "shelf"
                if name in ("reference", "paired"):
                    plan = "off"
                assert row.get("demand_plan", "off") == plan
                assert ("--demand-plan" in cmd) == (plan != "off")
                if plan != "off":
                    assert cmd[cmd.index("--demand-plan") + 1] == plan
                old_profile = name in ("v1", "v2", "v3", "v8", "v9", "reference", "paired")
                early = name == "early" or (cmd[-1].name == "assigned" and not old_profile)
                assert cmd.count("--meal-trip") == int(early)
                if early:
                    assert cmd[cmd.index("--meal-trip") + 1] == "early"
                if name != "paired":
                    assert row["meal_plan"] == ("early" if early else "off")
                assert "--meal-aid" not in cmd
                if counter == "off":
                    assert "--counter" not in cmd and "--civic-seller" not in cmd
                else:
                    assert cmd[cmd.index("--counter") + 1] == counter
                    assert cmd[cmd.index("--civic-seller") + 1] == "R_00006#0"

    for options in (["--profile", "experimental", "--export-market", "--export-policy", "closed"],
                    ["--local-offers", "compare"], ["--meal-plan", "off"], ["--energy-plan", "both"],
                    ["--portion-kcal", "1500"], ["--product-meals"], ["--profile", "experimental", "--satiety-percent", "120"],
                    ["--profile", "experimental", "--portion-kcal", "1200", "--satiety-percent", "150"],
                    ["--pack-meals"], ["--single-portion"], ["--profile", "experimental", "--pack-meals", "--single-portion"],
                    ["--profile", "experimental", "--local-offers", "counter", "--field-shift", "--shift-pay", "mixed"],
                    ["--mentoring"], ["--profile", "experimental", "--delivery", "--mentoring"],
                    ["--profile", "experimental", "--field-shift", "--skilled-shift", "--shift-pay", "food", "--mentoring"],
                    ["--profile", "experimental", "--field-shift", "--mentoring"]):
        monkeypatch.setattr(sys, "argv", ["village", "--runner", "day", "--out", str(tmp_path / "conflict"), *options])
        with pytest.raises(SystemExit):
            village.main()


def test_port_cash():
    assert weekly.external_cash({"export_revenue": "12"}) == 12
    row = dict(export_revenue=12, port_advanced=10, port_returned=2, port_offset=5, port_loss=3)
    assert weekly.external_cash(row) == 15
    assert weekly.net(dict.fromkeys((*weekly.IN, *weekly.OUT), 0) | row | {"goods_revenue": 12}) == 12


def test_retention_orders():
    book = (2, 2, 2, 2)
    peer = retention.orders(book)
    keep = retention.orders(book, premium=2)
    assert peer["profit"] - keep["profit"] == 8
    assert keep["profit"] > retention.orders(book, search=1)["profit"]
    assert retention.orders(book, premium=2, wallet=8)["unfunded"] == 4
    assert retention.orders(book, premium=2, travel=2, outside=2)["refusals"] == 4
    trained = retention.orders(book, novice=True, train=True, absent=(0,))
    assert trained["training"] == 7 and trained["wages"] == 21 and trained["made"] == 3
    assert trained["cash"] == 50 + trained["profit"]
    for short in (True, False):
        low = retention.orders((1, 1, 1), short=short, premium=2)
        assert low["sold"] == 3 and low["stock"] == int(not short)
        assert low["made"] == low["sold"] + low["stock"]
        assert low["idle_seconds"] == (5400 if short else 3600)


def test_viability_recovery():
    from collections import Counter

    # Exactly 115% output, 5% persistent poverty and Gini 0.75. No conversions.
    days = [Counter(day=d, food_made=23*d, food_eaten=20*d, poor_7d=1+d%2,
                    treasury=10, gini=0.75) for d in range(45)]
    assert not sweep.score(days, 1, 31)["failed"]
    assert sweep.recovery(days, days)["confirmed"] == 43
    days[31]["treasury"] = 0
    assert sweep.recovery(days, days)["confirmed"] is None
    days[31]["treasury"] = 10
    days[31]["critical_person_sec"] = 300
    assert sweep.score(days, 1, 31)["failed"] == "hunger"
    days[31]["critical_person_sec"] = 0
    days[31]["food_made"] -= 1
    assert sweep.score(days, 1, 31)["failed"] == "production"
    days[31].update(harvested=1, cooked=1)
    result = sweep.score(days, 1, 31)
    assert result["gross"] == result["ready"] == 23*30 + 1

    # Six deficient days do not establish chronic exposure. A positive close
    # interrupts recovery even after cumulative expenditure has stopped growing.
    rows = [Counter(unmet=min(i, 6), depletion=int(1 <= i <= 7 or i == 14)) for i in range(22)]
    assert nutrition.exposure(rows[:21])["recovery_days"] is None
    result = nutrition.exposure(rows)
    assert result["prolonged"] and not result["chronic"] and result["recovery_days"] == 20
    for i in range(7, len(rows)):
        rows[i]["unmet"] += 1
    assert nutrition.exposure(rows)["chronic"]
    rows = [Counter(critical_person_sec=3600) for _ in range(366)]
    rows[1]["critical_person_sec"] -= 300
    assert not nutrition.exposure(rows)["severe"]
    rows[1]["critical_person_sec"] += 300
    assert nutrition.exposure(rows)["severe"]


def test_critical_percentile_across_midnight():
    def crossing(t, reason):
        return (t, 0, rpt.NEED_THRESHOLD, reason, 0, 0, 0, 0)

    journal = dict(start=0, needs=["food"], records=[
        crossing(1, rpt.DOWN), crossing(rpt.DAY-3600, rpt.DOWN), crossing(rpt.DAY+7200, 1),
    ])
    stats = rpt.critical_hours(journal, set(range(11)), 2, unused={(10, 0)})["food"]
    assert stats["person_days"] == 20
    assert (stats["median_h"], stats["p95_h"], stats["max_h"]) == (0, 1, 2)


def test_poverty_windows_and_earnings(tmp_path):
    import pytest

    fields = ["gold", "food", "poor_7d", "critical_person_sec", "work_sec", "forage_sec",
              "job_offers", "job_coin_in"]

    def write(folder, last):
        folder.mkdir()
        with (folder/"society-flows.csv").open("w", newline="") as world, \
             (folder/"society-residents.csv").open("w", newline="") as people:
            totals, rows = csv.writer(world), csv.writer(people)
            totals.writerow(["scope", "day", "people", *fields])
            rows.writerow(["day", "npc", "home_gold", "home_food", "meal_funds", "base_meal_price", *fields])
            for day in range(10):
                # Poor on days 7-9 (three overlapping windows, one resident).
                pay = int(day >= 7)
                poor = [pay, 0, pay, last if day == 9 else 0, 0, 0, day, pay]
                other = [10-pay, 0, 0, 0, 0, 0, 0, 0]
                shared, ration = 5 * int(day == 8), int(day == 7)
                rows.writerow([day, 1, shared, ration, shared+pay, 6, *poor])
                rows.writerow([day, 2, shared, ration, shared+10-pay, 6, *other])
                totals.writerow(["world", day, 2, *(x+y for x, y in zip(poor, other))])

        (folder/"society-market.csv").write_text(
            "npc,kind,critical,food,home_food,shops,closed,hostile,meal_offers,price,gold,home_gold\n"
            "1,menu,1,0,0,2,0,2,0,0,12,0\n"
            "1,menu,1,0,0,1,0,0,0,7,3,3\n"
            "1,menu,1,0,0,1,0,0,1,7,3,4\n"
            "1,menu,1,0,1,1,0,0,1,7,3,4\n")

    old, new = tmp_path/"old", tmp_path/"new"
    write(old, 0)
    write(new, 3600)
    report = poverty.compare(old, new)
    assert report["increased_hunger_sec"] == {1: 3600}
    run = report["variant"]
    assert run["snapshots"] == 18 and run["unique_poor"] == 1
    assert run["per_resident"] == dict(median_h=.5, p95_h=1, max_h=1)
    npc = run["residents"][1]
    assert npc["meal_access"] == {"all_hostile": 1, "unaffordable": 1, "offered": 1}
    assert (npc["poor_7d_windows"], npc["poor_7d_streaks"]) == (3, 1)
    assert (npc["shared_ration"], npc["funds_at_base_price"], npc["neither"]) == (1, 1, 1)
    assert npc["flows_on_window_ends"] == {"job_offers": 3, "job_coin_in": 1}
    assert (npc["least_hunger"]["last_day"], npc["most_hunger"]["last_day"]) == (7, 9)
    with (new/"society-flows.csv").open("a") as stream:
        stream.write("world,10,2\n")
    with pytest.raises(ValueError):
        poverty.summarize(new)


def test_storage_receipts():
    # Time, actor, deposit, partner, trip, block, poverty, next observed action.
    end = 2*storage.DAY
    events = [
        (0, 1, True, 2, 0, "contract", False, end),
        (1, 1, True, 2, -1, "", False, end),
        (2, 1, True, 2, 0, "", False, end),
        (3, 3, True, 4, 0, "", False, end),
        (700, 3, False, 1, 0, "", False, end),  # stranger, owner absent
        (800, 2, False, 1, 0, "", True, 900),   # interrupted, no charge
        (900, 2, False, 1, 0, "", True, end),
        (900, 2, False, 1, 0, "", True, end),   # duplicate
        (901, 1, False, 2, 0, "", False, end),  # unused half still in transit
        (1200, 1, False, 2, 0, "", False, end),
    ]
    def counts(access, budget=3):
        return storage.replay(events, end, budget, access, 1, 1, 1)["counts"]

    shared = counts("family")
    assert shared["deposit_contract"] == shared["deposit_unreachable"] == shared["deposit_full"] == 1
    assert shared["issue_restricted"] == shared["issue_no_time"] == shared["issue_not_ready_or_expiring"] == 1
    assert shared["used_lots"] == shared["stored"] == shared["poor_meals"] == 1
    assert shared["poor_recipients"] == 1 and shared["recipients"] == 2
    assert shared["consumed"] == 2 and shared["fees"] == 3 and not shared["remaining"]
    assert counts("private")["nonowner"] == 0
    assert counts("public")["nonowner"] == 1
    assert counts("family", 1)["expired"] == 2
    assert counts("family", 0)["stored"] == 0
