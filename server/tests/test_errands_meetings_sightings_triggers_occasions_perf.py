"""Parity, scale, rollback and resilience tests for Errands/Meetings/Sightings/Triggers/Occasions (#3284)."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.errands import Errands, Goal, _ErrandsIndex
from gothic_ai.journal import Journal
from gothic_ai.meetings import DAY, Meetings, _MeetingsIndex
from gothic_ai.memory import MemoryStore
from gothic_ai.occasions import Occasions, _OccasionsIndex
from gothic_ai.perception import PerceptionDesk
from gothic_ai.protocol import Session
from gothic_ai.sightings import Sightings, _SightingsIndex
from gothic_ai.triggers import Triggers, _TriggersIndex
from tests.fakes import Clock
from tests.test_npc_crimes import NpcLink
from tests.test_perception import HILDA, LOBART, Social
from tests.test_sightings import BOOK

VICTIM_MURDERED = "BAU_970_MURDERED"
VICTIM_THEFT_ONLY = "BAU_971_THEFT"


class _OccLink(NpcLink):
    def __init__(self) -> None:
        super().__init__()
        self.world = "NEWWORLD.ZEN"

    async def story_people(self) -> list[dict[str, Any]]:
        return [{"npc": LOBART, "routine": [{"waypoint": "NW_FARM1_OUT_01"}]}]

    async def story_eval(self, npc: str, exprs: list[Any]) -> list[Any]:
        return ["NW_FARM1_OUT_01", 0, *([100] * max(0, len(exprs) - 2))]

    async def story_state(self, **args: Any) -> dict[str, Any]:
        return {
            "day": 1,
            "hour": 8,
            "minute": 10,
            "vars": {"KAPITEL": 1},
            "items": {"ITPL_BEET": "Репа"},
            "npcs": {},
        }


class _StubChronicle:
    """Non-Chronicle oracle exercising the exact legacy linear scan fallback paths."""

    def __init__(self, branch: str | None = "A") -> None:
        self.branch = branch
        self.on_fact: list[Any] = []
        self._entries: list[tuple[int, Fact]] = []

    def facts(self, kind: str | None = None) -> list[Fact]:
        if self.branch is None:
            return []
        return [f for _, f in self._entries if kind is None or f.get("fact") == kind]

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        if self.branch is None:
            return []
        return [(s, f) for s, f in self._entries if kind is None or f.get("fact") == kind]

    def record(self, fact: Fact) -> None:
        if self.branch is None:
            return
        self._entries.append((len(self._entries) + 1, dict(fact)))
        for listener in list(self.on_fact):
            listener(fact)


class _ChronicleSubclass(Chronicle):
    """Subclass overriding facts() must trigger _can_index -> False fallback."""

    def __init__(self, link: Any, memory: MemoryStore) -> None:
        super().__init__(link, memory)
        self.override_calls = 0

    def facts(self, kind: str | None = None) -> list[Fact]:
        self.override_calls += 1
        return super().facts(kind)


def _seed_facts() -> list[Fact]:
    facts: list[Fact] = [*({"fact": "world_tick", "tick": i} for i in range(2050))]
    facts.extend(
        [
            # Errands: today's failed give goal, yesterday's failed give goal, today's failed tell goal.
            {"fact": "goal_failed", "goal": "g-today", "npc": LOBART, "day": 2, "why": "not found"},
            {"fact": "goal_failed", "goal": "g-old", "npc": LOBART, "day": 1, "why": "expired"},
            {"fact": "goal_failed", "goal": "g-tell", "npc": LOBART, "day": 2, "why": "tell ignored"},
            # Meetings: initiative already raised for m-spoken, not for m-open.
            {"fact": "meet", "id": "m-spoken", "npc": LOBART, "name": "Лобарт", "place": "FARM1_OUT",
             "points": ["NW_FARM1_OUT_01"], "pos": [0, 0, 0], "start": 2 * DAY + 480, "end": 2 * DAY + 540},
            {"fact": "broken", "promise": "meet", "meet": "m-spoken"},
            {"fact": "meet", "id": "m-open", "npc": LOBART, "name": "Лобарт", "place": "FARM1_OUT",
             "points": ["NW_FARM1_OUT_01"], "pos": [0, 0, 0], "start": 2 * DAY + 600, "end": 2 * DAY + 660},
            {"fact": "broken", "promise": "meet", "meet": "m-open"},
            {"fact": "initiative", "npc": LOBART, "occasion": "meet_missed:m-spoken"},
            # Sightings: caught with said=True vs said=False.
            {"fact": "caught", "npc": LOBART, "said": True, "title": "убил волков на пастбище"},
            {"fact": "caught", "npc": LOBART, "said": False, "title": "принес репу"},
            # Triggers: out-of-order counts + negative-only counts.
            {"fact": "triggered", "id": "DIR_A", "count": 2},
            {"fact": "triggered", "id": "DIR_A", "count": 7},
            {"fact": "triggered", "id": "DIR_A", "count": 4},
            {"fact": "triggered", "id": "DIR_NEG", "count": -5},
            {"fact": "triggered", "id": "DIR_NEG", "count": -1},
            # Occasions: 15 occasions (recent must return last 10), 2 quest_outcomes for same quest,
            # murder vs theft crimes.
            *({"fact": "occasion", "kind": "arrived", "place": f"P{i}", "day": 1, "hour": 8, "minute": i}
              for i in range(15)),
            {"fact": "quest_outcome", "quest": "MIS_Q1", "how": "amended", "drop": ["ITPL_BEET"],
             "why": "old", "pay": "full"},
            {"fact": "quest_outcome", "quest": "MIS_Q1", "how": "amended", "drop": ["ITPL_BEET"],
             "why": "latest", "pay": "none"},
            {"fact": "crime", "id": "c-m", "kind": "murder", "victim": VICTIM_MURDERED},
            {"fact": "crime", "id": "c-t", "kind": "theft", "victim": VICTIM_THEFT_ONLY},
        ]
    )
    return facts


def _make_harness(chronicle: Any, store: MemoryStore, *, link: _OccLink | None = None) -> SimpleNamespace:
    link = link or _OccLink()
    clock = Clock()
    dialogue = SimpleNamespace(journal=Journal())
    guide = SimpleNamespace(book=BOOK, meet_too=False)
    errands = Errands(
        link, dialogue, SimpleNamespace(), guide, chronicle, SimpleNamespace(),  # type: ignore[arg-type]
        rumors=lambda: None,
    )
    errands.now = 2 * DAY + 600
    errands.goals = {
        "g-today": Goal("g-today", LOBART, "Лобарт", "give", HILDA, "Хильда", 2 * DAY + 480,
                        item="ITFO_BREAD", item_name="хлеб", count=1),
        "g-old": Goal("g-old", LOBART, "Лобарт", "give", HILDA, "Хильда", DAY + 480,
                      item="ITFO_BREAD", item_name="хлеб", count=1),
        "g-tell": Goal("g-tell", LOBART, "Лобарт", "tell", HILDA, "Хильда", 2 * DAY + 480, title="новость"),
    }
    meetings = Meetings(
        link, dialogue, SimpleNamespace(), guide, chronicle, SimpleNamespace(),  # type: ignore[arg-type]
    )
    desk = PerceptionDesk(link, social=Social, places=BOOK, clock=clock)  # type: ignore[arg-type]
    sightings = Sightings(link, store, desk, chronicle)  # type: ignore[arg-type]
    triggers = Triggers(link, chronicle)  # type: ignore[arg-type]
    occasions = Occasions(link, chronicle, BOOK, clock=clock)  # type: ignore[arg-type]
    return SimpleNamespace(
        link=link, errands=errands, meetings=meetings, sightings=sightings,
        triggers=triggers, occasions=occasions,
    )


async def _close_harness(h: SimpleNamespace, chron: Any, store: MemoryStore) -> None:
    for bg in (getattr(h.sightings, "_background", None), getattr(chron, "_background", None)):
        if bg:
            await asyncio.gather(*tuple(bg), return_exceptions=True)
    store.close()


async def test_five_modules_parity_at_scale_and_fast_path() -> None:
    store_opt, store_ref = MemoryStore(":memory:"), MemoryStore(":memory:")
    store_opt.ensure_branch("A")
    store_ref.ensure_branch("A")
    link_opt = _OccLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle("A")

    seed = _seed_facts()
    assert len(seed) >= 2070
    for fact in seed:
        store_opt.add_fact("A", json.dumps(fact))
        chron_ref.record(fact)

    opt = _make_harness(chron_opt, store_opt, link=link_opt)
    ref = _make_harness(chron_ref, store_ref)

    try:
        # Warm up all 5 indexes before counting steady-state delta scans.
        assert opt.errands.concerns(LOBART) == ref.errands.concerns(LOBART)
        assert opt.meetings.concerns(LOBART) == ref.meetings.concerns(LOBART)
        assert opt.sightings._caught_before(LOBART, "убил волков на пастбище") is True
        assert opt.triggers.fired("dir_a") == ref.triggers.fired("dir_a") == 7
        assert opt.occasions.recent == ref.occasions.recent

        facts_calls = entries_calls = since_entries = 0
        orig_facts, orig_entries, orig_since = chron_opt.facts, chron_opt.entries, chron_opt.entries_since

        def spy_facts(kind: str | None = None) -> list[Fact]:
            nonlocal facts_calls
            facts_calls += 1
            return orig_facts(kind)

        def spy_entries(kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(kind)

        def spy_since(after_seq: int = 0) -> tuple[str | None, int, list[tuple[int, Fact]]]:
            nonlocal since_entries
            branch, head, delta = orig_since(after_seq)
            since_entries += len(delta)
            return branch, head, delta

        chron_opt.facts = spy_facts  # type: ignore[method-assign]
        chron_opt.entries = spy_entries  # type: ignore[method-assign]
        chron_opt.entries_since = spy_since  # type: ignore[method-assign]

        # 1. Errands.concerns(LOBART): only today's failed give goal.
        ec_opt, ec_ref = opt.errands.concerns(LOBART), ref.errands.concerns(LOBART)
        assert ec_opt == ec_ref and [c.key for c in ec_opt] == ["errand_failed:g-today"]

        # 2. Meetings.concerns(LOBART): only unspoken missed meeting.
        mc_opt, mc_ref = opt.meetings.concerns(LOBART), ref.meetings.concerns(LOBART)
        assert mc_opt == mc_ref and [c.key for c in mc_opt] == ["meet_missed:m-open"]

        # 3. Sightings._caught_before(): root matching + said=False ignored.
        for phrase, expected in (
            ("я убил волков на пастбище!", True),
            ("принес репу", False),
            ("ничего не говорил", False),
        ):
            assert opt.sightings._caught_before(LOBART, phrase) is expected
            assert ref.sightings._caught_before(LOBART, phrase) is expected

        # 4. Triggers.fired(): max count including negative-only and missing.
        for tid, expected in (("dir_a", 7), ("DIR_NEG", -1), ("DIR_NONE", 0)):
            assert opt.triggers.fired(tid) == ref.triggers.fired(tid) == expected

        # 5. Occasions: recent (last 10 + isolation), _is_deed(), poll() with/without vanilla_quest.
        rec_opt, rec_ref = opt.occasions.recent, ref.occasions.recent
        assert rec_opt == rec_ref and len(rec_opt) == 10 and rec_opt[0]["minute"] == 5
        rec_opt.clear()
        assert len(opt.occasions.recent) == 10

        murder_death = {"fact": "died", "npc": VICTIM_MURDERED, "killer": "PLAYER", "monster": False}
        other_death = {"fact": "died", "npc": VICTIM_THEFT_ONLY, "killer": "PLAYER", "monster": False}
        assert opt.occasions._is_deed(murder_death) is ref.occasions._is_deed(murder_death) is False
        assert opt.occasions._is_deed(other_death) is ref.occasions._is_deed(other_death) is True

        await opt.occasions.poll()
        await ref.occasions.poll()
        vq = {"fact": "vanilla_quest", "quest": "MIS_Q1", "to": "success"}
        for h in (opt, ref):
            h.occasions._on_fact(vq)
            await h.occasions.poll()
        opt_van = [p for p in opt.occasions.pending if p["kind"] == "vanilla"]
        ref_van = [p for p in ref.occasions.pending if p["kind"] == "vanilla"]
        assert opt_van == ref_van and len(opt_van) == 1
        assert opt_van[0]["vanilla"]["outcome"] == {
            "how": "amended", "drop": ["Репа"], "why": "latest", "pay": "none",
        }

        # 6. Incremental writes reflected across all 5 modules with O(delta_F) reads.
        for fact in (
            {"fact": "initiative", "npc": LOBART, "occasion": "meet_missed:m-open"},
            {"fact": "caught", "npc": LOBART, "said": True, "title": "видел орков у ворот"},
            {"fact": "triggered", "id": "DIR_A", "count": 11},
            {"fact": "crime", "id": "c-m2", "kind": "murder", "victim": VICTIM_THEFT_ONLY},
        ):
            store_opt.add_fact("A", json.dumps(fact))
            chron_ref.record(fact)

        assert opt.meetings.concerns(LOBART) == ref.meetings.concerns(LOBART) == []
        assert opt.sightings._caught_before(LOBART, "видел орков у ворот") is True
        assert opt.triggers.fired("DIR_A") == ref.triggers.fired("DIR_A") == 11
        assert opt.occasions._is_deed(other_death) is ref.occasions._is_deed(other_death) is False

        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 60
    finally:
        await _close_harness(opt, chron_opt, store_opt)
        await _close_harness(ref, chron_ref, store_ref)


async def test_five_modules_rollback_monkeypatch_subclass_and_malformed(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = _OccLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    h = _make_harness(chron, store, link=link)

    try:
        # 1. Direct MemoryStore writes become immediately visible.
        for f in (
            {"fact": "goal_failed", "goal": "g-today", "npc": LOBART, "day": 2, "why": "pre"},
            {"fact": "initiative", "npc": LOBART, "occasion": "meet_missed:m-pre"},
            {"fact": "caught", "npc": LOBART, "said": True, "title": "убил дракона"},
            {"fact": "triggered", "id": "DIR_T", "count": 3},
            {"fact": "occasion", "kind": "arrived", "place": "PRE"},
            {"fact": "crime", "id": "c-pre", "kind": "murder", "victim": VICTIM_MURDERED},
        ):
            store.add_fact("A", json.dumps(f))

        assert [c.key for c in h.errands.concerns(LOBART)] == ["errand_failed:g-today"]
        assert "meet_missed:m-pre" in h.meetings._sync_index().initiatives_by_npc[LOBART]
        assert h.sightings._caught_before(LOBART, "убил дракона") is True
        assert h.triggers.fired("DIR_T") == 3
        assert [o["place"] for o in h.occasions.recent] == ["PRE"]
        murder_death = {"fact": "died", "npc": VICTIM_MURDERED, "killer": "PLAYER", "monster": False}
        assert h.occasions._is_deed(murder_death) is False

        saved_seq = store.head("A")

        # 2. Post-save writes on A, then CoW rollback to B at saved_seq.
        for f in (
            {"fact": "goal_failed", "goal": "g-today", "npc": LOBART, "day": 2, "why": "post"},
            {"fact": "initiative", "npc": LOBART, "occasion": "meet_missed:m-post"},
            {"fact": "caught", "npc": LOBART, "said": True, "title": "нашёл золото"},
            {"fact": "triggered", "id": "DIR_T", "count": 9},
            {"fact": "occasion", "kind": "arrived", "place": "POST"},
            {"fact": "crime", "id": "c-post", "kind": "murder", "victim": VICTIM_THEFT_ONLY},
        ):
            store.add_fact("A", json.dumps(f))
        assert h.triggers.fired("DIR_T") == 9 and h.sightings._caught_before(LOBART, "нашёл золото") is True

        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        h.errands.now = 2 * DAY + 600
        h.errands.goals = {
            "g-today": Goal("g-today", LOBART, "Лобарт", "give", HILDA, "Хильда", 2 * DAY + 480,
                            item="ITFO_BREAD", item_name="хлеб", count=1),
        }
        assert len(h.errands.concerns(LOBART)) == 1
        assert "meet_missed:m-post" not in h.meetings._sync_index().initiatives_by_npc.get(LOBART, ())
        assert h.sightings._caught_before(LOBART, "убил дракона") is True
        assert h.sightings._caught_before(LOBART, "нашёл золото") is False
        assert h.triggers.fired("DIR_T") == 3
        assert [o["place"] for o in h.occasions.recent] == ["PRE"]
        other_death = {"fact": "died", "npc": VICTIM_THEFT_ONLY, "killer": "PLAYER", "monster": False}
        assert h.occasions._is_deed(other_death) is True

        # 3. Detach (branch=None) clears views; re-attach restores branch B.
        chron.branch = None
        assert h.errands.concerns(LOBART) == []
        assert h.sightings._caught_before(LOBART, "убил дракона") is False
        assert h.triggers.fired("DIR_T") == 0
        assert h.occasions.recent == []
        link.receive(Session(type="session", branch="B"))
        h.errands.now = 2 * DAY + 600
        h.errands.goals = {
            "g-today": Goal("g-today", LOBART, "Лобарт", "give", HILDA, "Хильда", 2 * DAY + 480,
                            item="ITFO_BREAD", item_name="хлеб", count=1),
        }
        assert len(h.errands.concerns(LOBART)) == 1 and h.triggers.fired("DIR_T") == 3

        # 4. Class-level monkeypatch on Chronicle.facts keeps _can_index active (0 facts calls).
        cls_facts_calls = 0
        orig_cls_facts = Chronicle.facts

        def cls_spy(self: Chronicle, kind: str | None = None) -> list[Fact]:
            nonlocal cls_facts_calls
            if self is chron:
                cls_facts_calls += 1
            return orig_cls_facts(self, kind)

        monkeypatch.setattr(Chronicle, "facts", cls_spy)
        assert len(h.errands.concerns(LOBART)) == 1
        assert h.meetings.concerns(LOBART) == []
        assert h.sightings._caught_before(LOBART, "убил дракона") is True
        assert h.triggers.fired("DIR_T") == 3
        assert [o["place"] for o in h.occasions.recent] == ["PRE"]
        assert cls_facts_calls == 0
        monkeypatch.undo()

        # 5. Malformed rows: direct non-str fact kind on indexes + unhashable/bad fields in store.
        for idx_cls in (_ErrandsIndex, _MeetingsIndex, _SightingsIndex, _TriggersIndex, _OccasionsIndex):
            idx = idx_cls()
            idx.ingest({"fact": ["bad"], "id": "X", "npc": LOBART})

        for row in (
            {"fact": "goal_failed", "goal": ["bad"], "day": ["bad"]},
            {"fact": "goal_failed", "goal": ["bad"], "day": 2},
            {"fact": "initiative", "npc": LOBART, "occasion": ["bad"]},
            {"fact": "caught", "npc": 123, "said": True, "title": "bad"},
            {"fact": "triggered", "id": "DIR_T", "count": "not-an-int"},
            {"fact": "triggered", "id": "DIR_T", "count": float("inf")},
            {"fact": "triggered", "id": ["bad"], "count": 5},
            {"fact": "quest_outcome", "quest": ["bad"], "pay": "none"},
            {"fact": "crime", "kind": "murder", "victim": ["bad"]},
        ):
            store.add_fact("B", json.dumps(row))

        assert len(h.errands.concerns(LOBART)) == 1
        assert h.meetings.concerns(LOBART) == []
        assert h.sightings._caught_before(LOBART, "убил дракона") is True
        assert h.triggers.fired("DIR_T") == 3
        assert h.occasions._is_deed(murder_death) is False

        # 6. Chronicle subclass overriding facts() falls back cleanly across all 5 modules.
        sub_store = MemoryStore(":memory:")
        sub_store.ensure_branch("A")
        sub_link = _OccLink()
        sub_chron = _ChronicleSubclass(sub_link, sub_store)
        sub_h = _make_harness(sub_chron, sub_store, link=sub_link)
        try:
            for f in (
                {"fact": "goal_failed", "goal": "g-today", "npc": LOBART, "day": 2, "why": "sub"},
                {"fact": "triggered", "id": "DIR_SUB", "count": 4},
                {"fact": "caught", "npc": LOBART, "said": True, "title": "проверка подкласса"},
                {"fact": "occasion", "kind": "arrived", "place": "SUB"},
            ):
                sub_store.add_fact("A", json.dumps(f))
            before = sub_chron.override_calls
            assert len(sub_h.errands.concerns(LOBART)) == 1
            assert sub_h.meetings.concerns(LOBART) == []
            assert sub_h.sightings._caught_before(LOBART, "проверка подкласса") is True
            assert sub_h.triggers.fired("DIR_SUB") == 4
            assert [o["place"] for o in sub_h.occasions.recent] == ["SUB"]
            assert sub_chron.override_calls >= before + 5
        finally:
            await _close_harness(sub_h, sub_chron, sub_store)
    finally:
        await _close_harness(h, chron, store)
