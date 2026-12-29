import heapq
import json
from collections import defaultdict
from pathlib import Path
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai import daylife, social
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.daylife import (
    DRINK_STATE,
    PRAY_STATES,
    DayDesk,
    DayWorld,
    _done,
    _nearest,
    _spots,
    _tavern_trip,
    trip_options,
)
from gothic_ai.identity import Identities
from gothic_ai.memory import MemoryStore
from gothic_ai.places import PlaceBook
from gothic_ai.protocol import NpcView
from gothic_ai.social import DAY, DEAL_FROM, DEAL_TO, Rumor, Rumors, Social, Spot, _span
from tests.fake_game import FakeGame, connected
from tests.test_daylife import PEOPLE_DAY, T1, T2, TAVERN, TEMPLE, _person
from tests.test_dialogue import _until
from tests.test_director import HILDA, LOBART, QUEST, VINO
from tests.test_gossip import AT, KEY, _gossip, _look, _view
from tests.test_social import _h


class _FakeChronicle:
    """In-memory Chronicle stub matching `tests/test_social.py::_rumors` for sync spread tests."""

    def __init__(self) -> None:
        self._facts: list[Fact] = []
        self.on_fact: list[Any] = []
        self.memory = SimpleNamespace(identities=Identities())

    def record(self, fact: Fact) -> None:
        self._facts.append(fact)
        for listener in list(self.on_fact):
            listener(fact)

    def facts(self, kind: str | None = None) -> list[Fact]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]


def _make_rumors(
    soc: Social,
    rumor_list: list[Rumor],
    *,
    dead: set[str] | None = None,
    clock: int = DAY + _h(8),
) -> tuple[Rumors, _FakeChronicle]:
    chronicle = _FakeChronicle()
    rumors = Rumors.__new__(Rumors)
    rumors.chronicle = chronicle  # type: ignore[assignment]
    rumors.social = soc
    rumors.dead = set(dead or ())
    rumors.tells = defaultdict(int)
    rumors.waiting = None
    rumors.gate = None
    rumors.stage = None
    rumors.on_staged = None
    rumors.on_heard = []
    rumors.crimes = None
    rumors.dialogue = SimpleNamespace(remember=lambda *_a: None)  # type: ignore[assignment]
    rumors.clock = clock
    rumors._world = 1
    rumors._people_gen = 1
    rumors.rumors = {r.key: r for r in rumor_list}
    return rumors, chronicle


def _oracle_entry(day: list[Spot], minute: int) -> Spot | None:
    m = minute % DAY
    return next((spot for spot in day if any(s <= m < e for s, e in _span(spot.start, spot.end))), None)


def _reference_spread(rumors: Rumors, after: int, until: int, *, live: bool = False) -> int:
    """Faithful unoptimized baseline of Rumors.spread for exact parity testing."""
    social_obj = rumors.social
    if social_obj is None or not rumors.rumors:
        return 0
    heap: list[tuple[int, str, str]] = []

    def meetings(npc: str, since: int) -> None:
        for other, tie in social_obj.ties.get(npc, {}).items():
            for t in tie.occasions(npc, other, since, until):
                heapq.heappush(heap, (t, npc, other))

    knowers = {n for r in rumors.rumors.values() for n in r.known if r.tells(n, after // DAY)}
    for n in sorted(knowers):
        meetings(n, after + 1)
    told = 0
    while heap:
        t, a, b = heapq.heappop(heap)
        day, base = t // DAY, t - t % DAY
        tie = social_obj.ties[a][b]
        meeting = next(((base + s, base + e) for s, e in tie.meets if s <= t % DAY < e), None)
        for r in list(rumors.rumors.values()):
            if not rumors._passes(r, a, b, t, meeting is not None):
                continue
            staging = rumors._staging(r, a, b) if live else None
            if staging is not None and staging.tier == "wait":
                if rumors._waits(r, a, b, t, until, meeting):
                    continue
                staging = None
            rumors._pass(r, a, b, t, "met" if meeting is not None else "dealings", staging)
            told += 1
            if r.tells(b, day):
                meetings(b, t)
    return told


def test_social_compiled_schedule_and_spots_for_parity_and_immutability():
    people = [
        _person(
            "NPC_A",
            "Альрик",
            12,
            # Overlapping morning entries (first wins), gap 12:00-14:00, midnight-wrapping sleep.
            (_h(6), _h(10), "ZS_PRAY_INNOS", "WP_SHRINE_SHARED", [100, 0, 100]),
            (_h(8), _h(12), "ZS_STAND_WP", "WP_SQUARE", [200, 0, 200]),
            (_h(14), _h(22), "ZS_STAND_DRINKING", "WP_TAVERN", [300, 0, 300]),
            (_h(22), _h(6), "ZS_GOTOBED", "WP_BED", [400, 0, 400]),
        ),
        _person(
            "NPC_B",
            "Берт",
            12,
            # All-day entry (start == end) + same shrine waypoint with ZS_PRAY_INNOS_FP appearing later.
            (_h(8), _h(8), "ZS_PRAY_INNOS_FP", "WP_SHRINE_SHARED", [100, 0, 100]),
        ),
        _person(
            "NPC_C",
            "Клаус",
            12,
            (_h(0), _h(24), "ZS_STAND_WP", "WP_SQUARE", [200, 0, 200]),
        ),
    ]
    s = Social(people)

    # Full 24h parity + Spot object identity with s.days[npc].
    for npc in ("NPC_A", "npc_a", "NPC_B", "NPC_C", "UNKNOWN"):
        day = s.days.get(npc.upper(), [])
        for minute in range(0, DAY, 7):
            got = s.spot(npc, minute)
            want = _oracle_entry(day, minute)
            assert got is want
        for edge in (0, _h(6) - 1, _h(6), _h(8), _h(10), _h(12), _h(14), _h(22), DAY - 1, DAY, 2 * DAY):
            assert s.spot(npc, edge) is _oracle_entry(day, edge)

    # users() and capacity() parity.
    for wp in ("WP_SHRINE_SHARED", "WP_SQUARE", "WP_TAVERN", "WP_BED", "WP_MISSING"):
        for minute in (0, _h(7), _h(9), _h(11), _h(13), _h(15), _h(23)):
            expected = {
                npc for npc, spot in s._at.get(wp, []) if _oracle_entry(s.days[npc], minute) is spot
            }
            assert s.users(wp, minute) == expected
    assert s.capacity("WP_SQUARE") == 2

    # spots_for() preserves first-seen order in _spots (ZS_PRAY_INNOS won over later ZS_PRAY_INNOS_FP)
    # and returns a read-only mapping.
    pray_view = s.spots_for(PRAY_STATES)
    assert pray_view["WP_SHRINE_SHARED"].state == "ZS_PRAY_INNOS"
    assert s.spots_for(PRAY_STATES) is pray_view
    with pytest.raises(TypeError):
        pray_view["NEW_WP"] = pray_view["WP_SHRINE_SHARED"]  # type: ignore[index]

    # Social.__new__ without _schedule / _spots_by_states falls back cleanly.
    bare = Social.__new__(Social)
    bare.days = s.days
    bare._at = s._at
    bare._spots = s._spots
    assert bare.spot("NPC_A", _h(23)) is s.days["NPC_A"][3]
    assert bare.users("WP_SQUARE", _h(11)) == {"NPC_A", "NPC_C"}
    assert bare.spots_for(PRAY_STATES)["WP_SHRINE_SHARED"].state == "ZS_PRAY_INNOS"


def test_tie_occasions_and_rumors_spread_parity_and_dynamic_callbacks(monkeypatch):
    # Chain Z -> B -> C at the same minute (10:00) where B < Z so (t, B, C) pops BEFORE (t, Z, B)
    # and must be re-pushed after B learns from Z; plus deals, bonds, dead NPC, and multi-day sleep jump.
    people = [
        _person("NPC_A", "А", 12, (_h(8), _h(12), "ZS_STAND_WP", "WP1", [0, 0, 0])),
        _person("NPC_B", "Б", 12, (_h(8), _h(16), "ZS_STAND_WP", "WP2", [500, 0, 0])),
        _person("NPC_C", "В", 12, (_h(10), _h(14), "ZS_STAND_WP", "WP3", [1000, 0, 0])),
        _person("NPC_D", "Г", 12, (_h(12), _h(18), "ZS_STAND_WP", "WP4", [2800, 0, 0])),
        _person("NPC_E", "Д", 12, (_h(14), _h(20), "ZS_STAND_WP", "WP5", [4800, 0, 0])),
        _person("NPC_Z", "З", 12, (_h(10), _h(11), "ZS_STAND_WP", "WP2", [500, 0, 0])),
        # Disconnected pair far from A..Z: never receives Q4, so baseline never schedules meetings for U1.
        _person("NPC_U1", "У1", 12, (_h(14), _h(16), "ZS_STAND_WP", "WP_U", [90000, 0, 0])),
        _person("NPC_U2", "У2", 12, (_h(14), _h(16), "ZS_STAND_WP", "WP_U", [90000, 0, 0])),
    ]
    bonds = {
        "NPC_A": {"NPC_D": "торгуют"},
        "NPC_C": {"NPC_E": "соседи"},
    }
    soc = Social(people, bonds=bonds)

    # 1. Tie.occasions skips _chance outside [DEAL_FROM, DEAL_TO) while matching exact output.
    tie_ad = soc.ties["NPC_A"]["NPC_D"]
    orig_chance = social._chance
    chance_calls = 0

    def spy_chance(*parts: str) -> float:
        nonlocal chance_calls
        chance_calls += 1
        return orig_chance(*parts)

    monkeypatch.setattr(social, "_chance", spy_chance)
    assert list(tie_ad.occasions("NPC_A", "NPC_D", DAY + _h(21), DAY + _h(23))) == []
    assert list(tie_ad.occasions("NPC_A", "NPC_D", DAY + _h(1), DAY + _h(7))) == []
    assert chance_calls == 0
    day_occ = list(tie_ad.occasions("NPC_A", "NPC_D", DAY, DAY + DAY - 1))
    assert any(DAY + DEAL_FROM <= t < DAY + DEAL_TO for t in day_occ)
    assert chance_calls == 1
    monkeypatch.undo()

    def seed_rumors() -> list[Rumor]:
        return [
            Rumor("Q1", "found_out", "NPC_A", "А", "Дело 1", known={"NPC_A": 0}, since={"NPC_A": 1}),
            Rumor("Q2", "caught", "NPC_Z", "З", "Дело 2", known={"NPC_Z": 0}, since={"NPC_Z": 1}),
            Rumor("Q3", "murder", "NPC_B", "Б", "Убийство", known={"NPC_B": 0}, since={"NPC_B": 1}),
        ]

    # 2. Single-day tick + multi-day sleep jump exact parity against reference implementation.
    opt_rumors, opt_chr = _make_rumors(soc, seed_rumors(), dead={"NPC_D"})
    ref_rumors, ref_chr = _make_rumors(soc, seed_rumors(), dead={"NPC_D"})
    assert opt_rumors.spread(DAY + _h(8), DAY + _h(8) + 2) == _reference_spread(
        ref_rumors, DAY + _h(8), DAY + _h(8) + 2
    )
    opt_told = opt_rumors.spread(DAY + _h(8) + 2, 4 * DAY + _h(20))
    ref_told = _reference_spread(ref_rumors, DAY + _h(8) + 2, 4 * DAY + _h(20))
    assert opt_told == ref_told and opt_told > 0
    assert opt_chr.facts("rumor") == ref_chr.facts("rumor")
    for key in opt_rumors.rumors:
        assert opt_rumors.rumors[key].known == ref_rumors.rumors[key].known
        assert opt_rumors.rumors[key].since == ref_rumors.rumors[key].since
    assert dict(opt_rumors.tells) == dict(ref_rumors.tells)

    # 3. Deterministic same-minute Z -> B -> C re-push on the fast path (gate=None, not live, B < Z).
    monkeypatch.setattr(social, "_chance", lambda *_parts: 0.0)
    chain_opt, chain_opt_chr = _make_rumors(
        soc,
        [
            Rumor("Q_PRE", "caught", "NPC_B", "Б", "Пред", known={"NPC_B": 0}, since={"NPC_B": 1}),
            Rumor("Q_CHAIN", "caught", "NPC_Z", "З", "Цепь", known={"NPC_Z": 0}, since={"NPC_Z": 1}),
        ],
    )
    chain_ref, chain_ref_chr = _make_rumors(
        soc,
        [
            Rumor("Q_PRE", "caught", "NPC_B", "Б", "Пред", known={"NPC_B": 0}, since={"NPC_B": 1}),
            Rumor("Q_CHAIN", "caught", "NPC_Z", "З", "Цепь", known={"NPC_Z": 0}, since={"NPC_Z": 1}),
        ],
    )
    # Window crosses 10:00 (> LIVE_MIN): (10:00, B, C) pops first, then (10:00, Z, B) teaches B Q_CHAIN,
    # and in_heap MUST allow re-pushing (10:00, B, C) so C learns Q_CHAIN at 10:00!
    assert chain_opt.spread(DAY + _h(9) + 55, DAY + _h(10) + 1) == _reference_spread(
        chain_ref, DAY + _h(9) + 55, DAY + _h(10) + 1
    )
    assert "NPC_C" in chain_opt.rumors["caught:NPC_Z:Q_CHAIN"].known
    assert chain_opt_chr.facts("rumor") == chain_ref_chr.facts("rumor")
    monkeypatch.undo()

    # 4. Re-entrant callback adding a new rumor for both an already-active knower (NPC_B) and an
    # unscheduled knower (NPC_U1, disconnected from Q4) must match baseline parity exactly: NPC_B tells
    # NPC_C on its own scheduled meeting, while NPC_U1 does NOT receive extra meetings to NPC_U2!
    monkeypatch.setattr(social, "_chance", lambda *_parts: 0.0)
    reentrant_results: dict[str, tuple[int, list[Fact], dict[str, int], dict[str, int]]] = {}
    for label, use_ref in (("opt", False), ("ref", True)):
        rm_dyn, ch_dyn = _make_rumors(
            soc,
            [Rumor("Q4", "found_out", "NPC_A", "А", "Ещё", known={"NPC_A": 0}, since={"NPC_A": 5})],
            clock=5 * DAY + _h(8),
        )
        added_extra = False

        def on_fact(f: Fact, _rm: Rumors = rm_dyn) -> None:
            nonlocal added_extra
            if not added_extra and f.get("fact") == "rumor" and f.get("quest") == "Q4":
                added_extra = True
                r_b = Rumor(
                    "Q_NEW_B", "found_out", "NPC_B", "Б", "Новость Б", known={"NPC_B": 0}, since={"NPC_B": 5}
                )
                r_u = Rumor(
                    "Q_NEW_U",
                    "found_out",
                    "NPC_U1",
                    "У1",
                    "Новость У",
                    known={"NPC_U1": 0},
                    since={"NPC_U1": 5},
                )
                _rm.rumors[r_b.key] = r_b
                _rm.rumors[r_u.key] = r_u

        ch_dyn.on_fact.append(on_fact)
        cnt = (
            _reference_spread(rm_dyn, 5 * DAY + _h(8), 5 * DAY + _h(18))
            if use_ref
            else rm_dyn.spread(5 * DAY + _h(8), 5 * DAY + _h(18))
        )
        assert added_extra is True, label
        reentrant_results[label] = (
            cnt,
            ch_dyn.facts("rumor"),
            dict(rm_dyn.rumors["found_out:NPC_B:Q_NEW_B"].known),
            dict(rm_dyn.rumors["found_out:NPC_U1:Q_NEW_U"].known),
        )
    assert reentrant_results["opt"] == reentrant_results["ref"]
    assert "NPC_C" in reentrant_results["opt"][2]
    assert reentrant_results["opt"][3] == {"NPC_U1": 0}
    monkeypatch.undo()

    # 5. _new_to short-circuits on crime kind & teller excuse before scanning crimes.known(listener).
    known_calls = 0

    def fake_known(_npc: str) -> list[Any]:
        nonlocal known_calls
        known_calls += 1
        return []

    murder_r = Rumor(
        "M1",
        "murder",
        "NPC_A",
        "А",
        "Убийство",
        known={"NPC_A": 0, "NPC_B": 1},
        since={"NPC_A": 1, "NPC_B": 1},
        crime="c1",
    )
    opt_rumors.crimes = SimpleNamespace(
        cover=False,
        react=SimpleNamespace(base_role=lambda _n, _c: "stranger"),
        excuse=lambda _n, _cid: {},
        crime=lambda _cid: {"id": "c1", "kind": "murder"},
        known=fake_known,
        learn_side=lambda *_a: None,
        excuse_text=lambda *_a: "",
    )  # type: ignore[assignment]
    assert opt_rumors._new_to(murder_r, "NPC_A", "NPC_B") is False
    assert known_calls == 0

    # 6. Dynamic murder-excuse granted mid-spread by a callback on fast path (no gate, not live):
    # A and B already know murder rumor `QM` without excuse at 08:00; at 09:00 A passes `QT` to C,
    # whose on_fact callback grants A the murder excuse BEFORE A meets B at 10:00 -> A MUST tell B!
    excuse_people = [
        _person("NPC_A", "А", 12, (_h(8), _h(12), "ZS_STAND_WP", "WP_M1", [0, 0, 0])),
        _person("NPC_C", "В", 12, (_h(9), _h(10), "ZS_STAND_WP", "WP_M1", [0, 0, 0])),
        _person("NPC_B", "Б", 12, (_h(10), _h(11), "ZS_STAND_WP", "WP_M1", [0, 0, 0])),
    ]
    excuse_soc = Social(excuse_people)
    monkeypatch.setattr(social, "_chance", lambda *_parts: 0.0)
    excuse_facts: dict[str, list[Fact]] = {}
    for label, use_ref in (("opt", False), ("ref", True)):
        excuses: set[str] = set()
        r_trig = Rumor("QT", "found_out", "NPC_A", "А", "Триггер", known={"NPC_A": 0}, since={"NPC_A": 1})
        r_murd = Rumor(
            "QM",
            "murder",
            "NPC_A",
            "А",
            "Убийство",
            known={"NPC_A": 0, "NPC_B": 1},
            since={"NPC_A": 1, "NPC_B": 1},
            crime="cm1",
        )
        rm, ch = _make_rumors(excuse_soc, [r_trig, r_murd])

        def grant_excuse(f: Fact, _excuses: set[str] = excuses) -> None:
            if f.get("fact") == "rumor" and f.get("quest") == "QT" and f.get("to") == "NPC_C":
                _excuses.add("NPC_A")

        ch.on_fact.append(grant_excuse)
        rm.crimes = SimpleNamespace(
            cover=False,
            react=SimpleNamespace(base_role=lambda _n, _c: "stranger"),
            excuse=lambda npc, _cid, _ex=excuses: (
                {"excuse": "hostile", "excuse_by": npc, "excuse_by_name": npc} if npc in _ex else {}
            ),
            crime=lambda _cid: {"id": "cm1", "kind": "murder"},
            known=lambda npc: (
                [SimpleNamespace(crime={"id": "cm1"}, degree="heard")] if npc == "NPC_B" else []
            ),
            learn_side=lambda *_a: None,
            excuse_text=lambda *_a: "hostile",
        )  # type: ignore[assignment]
        got_cnt = (
            _reference_spread(rm, DAY + _h(8), DAY + _h(12))
            if use_ref
            else rm.spread(DAY + _h(8), DAY + _h(12))
        )
        assert got_cnt >= 2, label
        excuse_facts[label] = ch.facts("rumor")
        assert any(
            f.get("quest") == "QM" and f.get("from") == "NPC_A" and f.get("to") == "NPC_B"
            for f in excuse_facts[label]
        ), label
    assert excuse_facts["opt"] == excuse_facts["ref"]
    monkeypatch.undo()

    # 7. Conservative path preserves exact `gate` & `stage` call counts and order even on duplicate
    # heap pushes (live=True with stage returning "wait" and gate logging every invocation).
    dup_people = [
        _person("NPC_A", "А", 12, (_h(8), _h(12), "ZS_STAND_WP", "WP_D", [0, 0, 0])),
        _person("NPC_B", "Б", 12, (_h(8), _h(12), "ZS_STAND_WP", "WP_D", [0, 0, 0])),
        _person("NPC_C", "В", 12, (_h(8), _h(12), "ZS_STAND_WP", "WP_D", [0, 0, 0])),
    ]
    dup_soc = Social(dup_people)
    calls_by_mode: dict[str, tuple[list[tuple[str, str, str]], list[tuple[str, str, str]]]] = {}
    for mode in ("opt", "ref"):
        gate_log: list[tuple[str, str, str]] = []
        stage_log: list[tuple[str, str, str]] = []
        ra = Rumor("QA", "found_out", "NPC_A", "А", "Слух A", known={"NPC_A": 0}, since={"NPC_A": 1})
        rb = Rumor("QB", "caught", "NPC_A", "А", "Слух B", known={"NPC_A": 0}, since={"NPC_A": 1})
        rm, _ = _make_rumors(dup_soc, [ra, rb], clock=DAY + _h(9))

        def rec_gate(r: Rumor, a: str, b: str, _log: list[tuple[str, str, str]] = gate_log) -> bool:
            _log.append((r.key, a, b))
            return True

        def rec_stage(r: Rumor, a: str, b: str, _log: list[tuple[str, str, str]] = stage_log) -> Any:
            _log.append((r.key, a, b))
            if a == "NPC_B" and b == "NPC_C":
                return SimpleNamespace(tier="wait")
            return None

        rm.gate = rec_gate
        rm.stage = rec_stage
        if mode == "opt":
            rm.spread(DAY + _h(9), DAY + _h(9) + 1)
        else:
            _reference_spread(rm, DAY + _h(9), DAY + _h(9) + 1, live=True)
        calls_by_mode[mode] = (gate_log, stage_log)
    assert calls_by_mode["opt"] == calls_by_mode["ref"]
    assert len(calls_by_mode["opt"][0]) > 0 and len(calls_by_mode["opt"][1]) > 0


async def test_gossip_on_view_hoisting_cooldown_and_excuse_flip(tmp_path: Path, monkeypatch):
    async with _gossip(tmp_path) as g:
        g.rumors.clock = AT
        # Add 25 unrelated rumors that LOBART does NOT know.
        for i in range(25):
            r_other = Rumor(
                f"Q_OTHER_{i}",
                "caught",
                VINO,
                "Вино",
                f"Слух {i}",
                known={VINO: 0},
                since={VINO: 1},
            )
            g.rumors.rumors[r_other.key] = r_other

        spawned: list[Any] = []

        def spy_spawn(coro: Any) -> None:
            spawned.append(coro)
            coro.close()

        monkeypatch.setattr(g.desk, "_spawn", spy_spawn)

        orig_new_to = Rumors._new_to
        new_to_calls = 0

        def spy_new_to(self: Rumors, r: Rumor, teller: str, listener: str) -> bool:
            nonlocal new_to_calls
            if self is g.rumors:
                new_to_calls += 1
            return orig_new_to(self, r, teller, listener)

        monkeypatch.setattr(Rumors, "_new_to", spy_new_to)

        # 1. No eligible human acquaintance within WALK_CM -> 0 _new_to calls!
        far_view = NpcView.model_validate(
            _view(
                LOBART,
                "Лобарт",
                _look(HILDA, "Хильда", 40),  # > WALK_CM (15 m)
                _look("SHEEP_1", "Овца", 2, kind="monster"),
            )
        )
        g.desk._on_view(far_view)
        assert new_to_calls == 0
        assert spawned == []

        # 2. Eligible acquaintance HILDA -> _new_to called ONLY once (for LOBART's 1 known rumor, not 26!).
        near_view = NpcView.model_validate(_view(LOBART, "Лобарт", _look(HILDA, "Хильда", 4)))
        g.desk._on_view(near_view)
        assert new_to_calls == 1
        assert (KEY, LOBART, HILDA) in g.desk._checked
        assert len(spawned) == 1

        # 3. Repeated _on_view within PAIR_GAP_MIN hits _checked BEFORE calling _new_to.
        g.desk._on_view(near_view)
        g.desk._on_view(near_view)
        assert new_to_calls == 1
        assert len(spawned) == 1

        # 4. When _new_to returns False, _checked is NOT written — flipping to True triggers immediately.
        g.desk._checked.clear()
        spawned.clear()
        allow = False
        monkeypatch.setattr(Rumors, "_new_to", lambda _s, _r, _t, _l: allow)
        g.desk._on_view(near_view)
        assert (KEY, LOBART, HILDA) not in g.desk._checked
        assert spawned == []

        allow = True
        g.desk._on_view(near_view)
        assert (KEY, LOBART, HILDA) in g.desk._checked
        assert len(spawned) == 1


async def test_daylife_day_index_parity_rollback_mutation_and_fast_paths(monkeypatch):
    store = MemoryStore(":memory:")
    fake = FakeGame(branch="A")
    book = PlaceBook.load()
    # Add extra filler NPCs (without duplicating T1/T2 from PEOPLE_DAY) so world has 50+ spots.
    extra_people = [
        _person(
            "VLK_NEAR_1",
            "Сосед 1",
            12,
            (_h(6), _h(22), "ZS_STAND_WP", "WP_NEAR_1", [11552, 320, 4035]),
        ),
        _person(
            "VLK_NEAR_2",
            "Сосед 2",
            12,
            (_h(6), _h(22), "ZS_STAND_WP", "WP_NEAR_2", [11552, 320, 4035]),
        ),
        *[
            _person(
                f"VLK_FILL_{i}",
                f"Житель {i}",
                12,
                (_h(6), _h(22), "ZS_STAND_WP", f"WP_FILL_{i}", [50000 + i * 100, 0, 0]),
            )
            for i in range(40)
        ],
    ]
    soc = Social([*PEOPLE_DAY, *extra_people], bonds={T1: {"VLK_NEAR_1": "знаком", "VLK_NEAR_2": "знаком"}})

    try:
        async with connected(fake) as link:
            chronicle = Chronicle(link, store)
            await _until(lambda: chronicle.branch == "A")

            # Seed same-day tie: "broken" recorded BEFORE "found_out" on day 1 -> "found_out" MUST win!
            chronicle.record({"fact": "broken", "npc": T1, "debt": "D1", "day": 1})
            chronicle.record({"fact": "found_out", "npc": T1, "quest": QUEST, "day": 1})
            chronicle.record(
                {"fact": "death_seen", "npc": T1, "dead": T2, "dead_name": "Горожанка", "day": 1}
            )
            # Malformed persisted facts (non-string npc/from/to) must not crash _DayIndex.
            store.add_fact("A", json.dumps({"fact": "day", "npc": ["bad"], "concern": "x"}))
            store.add_fact("A", json.dumps({"fact": "death_seen", "npc": None, "dead": "X", "day": 1}))
            store.add_fact("A", json.dumps({"fact": "rumor", "from": ["bad"], "to": T2}))

            r1 = Rumor("Q_R1", "caught", T1, "Горожанин", "Слух 1", known={T1: 0}, since={T1: 1})
            r2 = Rumor("Q_R2", "caught", T1, "Горожанин", "Слух 2", known={T1: 0}, since={T1: 1})
            clock = DAY + _h(10)

            indexed_world = DayWorld(
                soc, [r1, r2], lambda _r, _a, _b: True, set(), chronicle.facts, clock, book
            )

            def oracle_world() -> DayWorld:
                snap = {k: chronicle.facts(k) for k in ("day", "death_seen", "found_out", "broken")}
                return DayWorld(
                    soc,
                    [r1, r2],
                    lambda _r, _a, _b: True,
                    set(),
                    lambda k: list(snap.get(k, [])),
                    clock,
                    book,
                )

            # Exact parity between indexed DayWorld and lambda-backed oracle.
            got_t1 = trip_options(T1, 12, "ZS_STAND_WP", indexed_world)
            want_t1 = trip_options(T1, 12, "ZS_STAND_WP", oracle_world())
            assert got_t1 == want_t1

            # Unconditionally verify same-day LOSSES tie-breaker ("found_out" beats earlier "broken").
            here_t1 = soc.spot(T1, _h(10))
            assert here_t1 is not None
            tavern_opt = _tavern_trip(T1, "ZS_STAND_WP", here_t1, indexed_world)
            tavern_oracle = _tavern_trip(T1, "ZS_STAND_WP", here_t1, oracle_world())
            assert tavern_opt is not None and tavern_opt == tavern_oracle
            assert tavern_opt[1].concern == f"loss:found_out:{QUEST}"

            # Warm steady-state: spy on Chronicle.entries (called by Chronicle.facts, NOT entries_since)
            # to verify 0 full-fact scans on warm reads while _uses_default_chronicle stays True!
            assert daylife._uses_default_chronicle(chronicle) is True
            orig_entries = Chronicle.entries
            entries_calls = 0

            def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
                nonlocal entries_calls
                if self is chronicle:
                    entries_calls += 1
                return orig_entries(self, kind)

            monkeypatch.setattr(Chronicle, "entries", spy_entries)
            _ = trip_options(T1, 12, "ZS_STAND_WP", indexed_world)
            assert soc._spots_by_states is not None
            cached_pray = soc._spots_by_states[PRAY_STATES]
            cached_drink = soc._spots_by_states[(DRINK_STATE,)]
            entries_calls = 0
            for _ in range(5):
                assert trip_options(T1, 12, "ZS_STAND_WP", indexed_world) == want_t1
                assert trip_options(T2, 12, "ZS_STAND_WP", indexed_world) == []
            assert entries_calls == 0
            assert soc.spots_for(PRAY_STATES) is cached_pray
            assert soc.spots_for((DRINK_STATE,)) is cached_drink
            monkeypatch.undo()

            # Class-level monkeypatch of Social.spots MUST bypass spots_for cache and recover on undo().
            custom_spot = Spot(0, 1440, "ZS_PRAY_INNOS", "WP_CLASS_MP", (1.0, 2.0, 3.0))
            monkeypatch.setattr(Social, "spots", lambda _self: iter([("X", custom_spot)]))
            assert _spots(indexed_world, PRAY_STATES) == {"WP_CLASS_MP": custom_spot}
            monkeypatch.undo()
            assert TEMPLE in _spots(indexed_world, PRAY_STATES)
            assert TAVERN in _spots(indexed_world, (DRINK_STATE,))

            # Mutation isolation: mutating _done() and _spots() results never leaks into caches.
            d = _done(indexed_world, T1)
            d.add("death:FAKE")
            assert "death:FAKE" not in _done(indexed_world, T1)
            sp = _spots(indexed_world, PRAY_STATES)
            sp["FAKE_WP"] = next(iter(sp.values()))
            assert "FAKE_WP" not in _spots(indexed_world, PRAY_STATES)

            # Direct MemoryStore.add_fact("A", ...) updates _DayIndex immediately (marks prayer done).
            saved_seq = store.head("A")
            store.add_fact("A", json.dumps({"fact": "day", "npc": T1, "concern": f"death:{T2}"}))
            assert f"death:{T2}" in _done(indexed_world, T1)
            assert not any(o.kind == "pray" for o in trip_options(T1, 12, "ZS_STAND_WP", indexed_world))

            # CoW branch rollback to saved_seq drops the direct "day" fact -> prayer returns!
            await fake.send(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load")
            await _until(lambda: chronicle.branch == "B")
            assert f"death:{T2}" not in _done(indexed_world, T1)
            assert any(o.kind == "pray" for o in trip_options(T1, 12, "ZS_STAND_WP", indexed_world))

            # _nearest skips world.free() for spots farther than current best or trip_cm.
            free_checked: list[str] = []
            near_world = DayWorld(
                soc, (), lambda _r, _a, _b: False, set(), chronicle.facts, clock, book, trip_cm=500
            )
            orig_free = near_world.free

            def spy_free(wp: str, npc: str) -> bool:
                free_checked.append(wp)
                return orig_free(wp, npc)

            monkeypatch.setattr(near_world, "free", spy_free)
            assert here_t1.pos is not None
            hx, hy, hz = here_t1.pos
            test_spots = {
                "WP_NEAR": Spot(0, 1440, "ZS_PRAY_INNOS", "WP_NEAR", (hx + 100.0, hy, hz)),
                "WP_MID": Spot(0, 1440, "ZS_PRAY_INNOS", "WP_MID", (hx + 300.0, hy, hz)),
                "WP_FAR": Spot(0, 1440, "ZS_PRAY_INNOS", "WP_FAR", (hx + 900.0, hy, hz)),
            }
            res = _nearest(T1, here_t1, test_spots, near_world)
            assert res is not None and res[1].waypoint == "WP_NEAR"
            assert free_checked == ["WP_NEAR"]

            # DayDesk._told works with since_seq fast path, instance/class monkeypatches, and undo recovery.
            desk = DayDesk.__new__(DayDesk)
            desk.chronicle = chronicle
            since_seq = daylife._sync_day_index(chronicle).seq
            assert desk._told(r1, T1, T2, 0, since_seq=since_seq) is False
            chronicle.record(
                {"fact": "rumor", "from": T1, "to": T2, "quest": r1.quest, "about": r1.about, "kind": r1.kind}
            )
            assert desk._told(r1, T1, T2, 0, since_seq=since_seq) is True

            # Class-level AND instance-level monkeypatches on Chronicle.facts bypass _DayIndex cleanly.
            monkeypatch.setattr(Chronicle, "facts", lambda _self, _k=None: [])
            assert daylife._uses_default_chronicle(chronicle) is False
            assert desk._told(r1, T1, T2, 0, since_seq=since_seq) is False
            monkeypatch.undo()
            assert daylife._uses_default_chronicle(chronicle) is True

            monkeypatch.setattr(chronicle, "facts", lambda _k=None: [])
            assert desk._told(r1, T1, T2, 0, since_seq=since_seq) is False
            monkeypatch.undo()
            assert daylife._uses_default_chronicle(chronicle) is True
            assert desk._told(r1, T1, T2, 0, since_seq=since_seq) is True
    finally:
        store.close()
