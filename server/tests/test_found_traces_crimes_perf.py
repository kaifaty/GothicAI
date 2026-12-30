"""Parity, scale, rollback and resilience tests for FoundTraces / Crimes / NpcCrimes projections (#3278)."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crime_react import CrimeReact
from gothic_ai.crimes import Crimes
from gothic_ai.found_traces import FoundTraces, _FoundTracesIndex
from gothic_ai.memory import MemoryStore
from gothic_ai.npc_crimes import NpcCrimes
from gothic_ai.npc_far import FarWorld
from gothic_ai.perception import PerceptionDesk
from gothic_ai.protocol import Session
from gothic_ai.sightings import Sighting, Sightings
from tests.fakes import Clock
from tests.test_crimes import deed
from tests.test_found_traces import BODY_ID, YARD, body, found_view, seen_view
from tests.test_npc_crimes import GUARD, THIEF, VICTIM, NpcLink
from tests.test_perception import HILDA, LOBART, Social, physical_trace
from tests.test_sightings import AT_8, BOOK, push

BLOOD_ID = "NEWWORLD.ZEN:blood:9"
PRE_BODY, PRE_BLOOD = "NEWWORLD.ZEN:body:99", "NEWWORLD.ZEN:blood:99"
OWN_MONSTER, OWN_NONBOOL = "BAU_960_MONSTER", "BAU_961_NONBOOL"
OWN_DEAD, OWN_LAWFUL = "BAU_962_DEAD", "BAU_963_LAWFUL"
OWN_ATTACKED, OWN_FOUGHT = "BAU_964_ATTACKED", "BAU_965_FOUGHT"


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
    act = f"far:nc-chest-1:{LOBART}:owner:{THIEF}:"
    return [
        *({"fact": "world_tick", "tick": i} for i in range(2100)),
        {"fact": "trace_judged", "npc": LOBART, "trace": PRE_BODY, "kind": "body"},
        {"fact": "trace_judged", "npc": HILDA, "trace": PRE_BLOOD, "kind": "blood"},
        # Interleaved: npc_crime_suspected before crime_suspected; suspicions() must keep SUSPICIONS order.
        {"fact": "npc_crime_suspected", "npc": LOBART, "crime": "murder", "suspect": HILDA,
         "body": "BAU_999_OLD_DEAD", "trace": PRE_BODY, "place": "FARM1_OUT"},
        {"fact": "crime_suspected", "npc": LOBART, "crime": "murder", "suspect": "PLAYER",
         "body": "BAU_999_OLD_DEAD", "trace": PRE_BODY, "place": "FARM1_OUT"},
        {"fact": "npc_crime_suspected", "npc": LOBART, "crime": "attack", "suspect": THIEF,
         "trace": PRE_BLOOD, "place": "FARM1_OUT"},
        {"fact": "crime_suspected", "npc": LOBART, "crime": "attack", "suspect": "PLAYER",
         "trace": PRE_BLOOD, "place": "FARM1_OUT"},
        # Hero chest thefts + initiative.
        {"fact": "crime", "id": "hc-chest-1", "kind": "theft", "victim": LOBART, "owner": LOBART,
         "chest": "CHEST_L", "item": "ITFO_CHEESE", "count": 1, "day": 1, "hour": 8, "minute": 10,
         "waypoint": YARD, "witnesses": []},
        {"fact": "crime", "id": "hc-chest-2", "kind": "theft", "victim": LOBART, "owner": LOBART,
         "chest": "CHEST_L", "item": "ITFO_APPLE", "count": 1, "day": 1, "hour": 8, "minute": 10,
         "waypoint": YARD, "witnesses": []},
        {"fact": "crime", "id": "hc-other", "kind": "theft", "victim": LOBART, "owner": LOBART,
         "chest": "CHEST_OTHER", "item": "ITFO_CHEESE", "count": 1, "day": 1, "hour": 8, "minute": 10,
         "waypoint": YARD, "witnesses": []},
        {"fact": "crime_suspected", "npc": LOBART, "crime": "hc-chest-2", "suspect": "PLAYER",
         "chest": "CHEST_L"},
        {"fact": "initiative", "npc": LOBART, "occasion": "crime_suspected:hc-chest-2"},
        {"fact": "initiative", "npc": LOBART, "occasion": "unrelated:1"},
        # NPC chest thefts.
        {"fact": "npc_crime", "id": "nc-chest-1", "kind": "theft", "culprit": THIEF, "owner": LOBART,
         "victim": LOBART, "chest": "CHEST_L", "item": "ITFO_BREAD", "count": 1, "day": 1, "hour": 8,
         "minute": 10, "waypoint": YARD, "witnesses": [HILDA]},
        {"fact": "npc_crime", "id": "nc-other", "kind": "theft", "culprit": THIEF, "owner": HILDA,
         "victim": HILDA, "chest": "CHEST_L", "item": "ITFO_BREAD", "count": 1, "day": 1, "hour": 8,
         "minute": 10, "waypoint": YARD, "witnesses": []},
        # Death & violence facts for Crimes.record(take_item).
        {"fact": "died", "npc": OWN_MONSTER.lower(), "monster": True},
        {"fact": "died", "npc": OWN_NONBOOL, "monster": 1},
        {"fact": "crime", "id": "hc-m-nb", "kind": "murder", "victim": OWN_NONBOOL},
        {"fact": "died", "npc": OWN_DEAD, "monster": False},
        {"fact": "died", "npc": OWN_LAWFUL, "monster": False},
        {"fact": "crime", "id": "hc-m-law", "kind": "murder", "victim": OWN_LAWFUL, "lawful_fight": True},
        {"fact": "crime", "id": "hc-atk", "kind": "attack", "victim": OWN_ATTACKED},
        # Rumor, defense (2 entries for same key -> defense_by_act returns first), restitution.
        {"fact": "rumor", "quest": "npc_crime_seen:nc-chest-1", "to": GUARD, "subject": THIEF, "from": HILDA},
        {"fact": "npc_crime_defense", "crime": "nc-chest-1", "culprit": THIEF, "fighter": LOBART,
         "act": act, "outcome": "defeated", "reason": "AR_NONE", "item": "ITFO_BREAD", "count": 1,
         "returned": 1},
        {"fact": "npc_crime_defense", "crime": "nc-chest-1", "culprit": THIEF, "fighter": LOBART,
         "act": act, "outcome": "timeout", "reason": "dup", "item": "ITFO_BREAD", "count": 1, "returned": 0},
        {"fact": "crime_restitution", "crime": "hc-restituted"},
        {"fact": "npc_crime_restitution", "crime": "nc-restituted"},
    ]


def _make_harness(chronicle: Any, store: MemoryStore, *, link: NpcLink | None = None) -> SimpleNamespace:
    link = link or NpcLink()
    clock = Clock()
    desk = PerceptionDesk(link, social=Social, places=BOOK, clock=clock)  # type: ignore[arg-type]
    seen = Sightings(link, store, desk, chronicle)  # type: ignore[arg-type]
    crimes = Crimes(link, chronicle, places=BOOK)  # type: ignore[arg-type]
    crimes.sightings = seen
    seen.crimes = crimes
    npc_crimes = NpcCrimes(link, chronicle, crimes=crimes)  # type: ignore[arg-type]
    found = FoundTraces(seen, crimes=crimes, npc_crimes=npc_crimes, clock=clock)
    react = CrimeReact(link, crimes, clock=clock)  # type: ignore[arg-type]
    far = FarWorld(
        SimpleNamespace(chronicle=chronicle, npc_crimes=npc_crimes, link=link, _generation=0),
        far_fight_data={},
    )
    return SimpleNamespace(
        link=link, seen=seen, crimes=crimes, npc_crimes=npc_crimes, found=found, react=react, far=far,
    )


async def _close_harness(h: SimpleNamespace, chron: Any, store: MemoryStore) -> None:
    await h.react.close()
    await h.npc_crimes.close()
    await h.crimes.close()
    if getattr(chron, "_background", None):
        await asyncio.gather(*chron._background)
    store.close()


async def test_found_traces_and_crimes_parity_at_scale_and_fast_path() -> None:
    store_opt, store_ref = MemoryStore(":memory:"), MemoryStore(":memory:")
    store_opt.ensure_branch("A")
    store_ref.ensure_branch("A")
    link_opt = NpcLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle("A")

    seed = _seed_facts()
    assert len(seed) >= 2100
    for fact in seed:
        store_opt.add_fact("A", json.dumps(fact))
        chron_ref.record(fact)

    opt = _make_harness(chron_opt, store_opt, link=link_opt)
    ref = _make_harness(chron_ref, store_ref)

    try:
        # Warm up indexes once before counting steady-state delta scans.
        assert opt.found._decided(LOBART, PRE_BODY) is ref.found._decided(LOBART, PRE_BODY)
        assert opt.crimes.restituted("hc-restituted") is ref.crimes.restituted("hc-restituted")
        assert opt.npc_crimes.restituted("nc-restituted") is ref.npc_crimes.restituted("nc-restituted")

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

        # 1. FoundTraces._decided and suspicions() ordering + mutation isolation.
        assert opt.found._decided(LOBART, PRE_BODY) is True
        assert opt.found._decided(LOBART, "UNKNOWN") == ref.found._decided(LOBART, "UNKNOWN")
        sus_opt, sus_ref = opt.found.suspicions(LOBART, PRE_BODY), ref.found.suspicions(LOBART, PRE_BODY)
        assert sus_opt == sus_ref
        assert [f["fact"] for f in sus_opt] == ["crime_suspected", "npc_crime_suspected"]
        sus_opt.clear()
        assert opt.found.suspicions(LOBART, PRE_BODY) == sus_ref

        # 2. FoundTraces.viewed() -> judge() -> suspect_body / suspect_blood + note() 6x/turn.
        blood = physical_trace(BLOOD_ID, "blood", "кровь", age=40, waypoint="NW_FARM1_OUT_02")
        v_seen = seen_view(AT_8 - 60, hero_at=YARD, hilda_at=YARD)
        v_find = found_view(AT_8, body(age=50), blood)
        for h in (opt, ref):
            push(h.seen, v_seen)
            push(h.seen, v_find)
            push(h.seen, v_find.model_copy(update={"time": AT_8 + 1}))
            push(h.seen, v_find.model_copy(update={"time": AT_8 + 2}))

        assert opt.found.suspicions(LOBART, BODY_ID) == ref.found.suspicions(LOBART, BODY_ID)
        assert len(opt.found.suspicions(LOBART, BODY_ID)) == 2
        assert opt.found.suspicions(LOBART, BLOOD_ID) == ref.found.suspicions(LOBART, BLOOD_ID)
        assert len(opt.found.suspicions(LOBART, BLOOD_ID)) == 3
        for _ in range(6):
            opt_notes = [opt.found.note(LOBART, s) for s in opt.seen.mind(LOBART).traces.values()]
            ref_notes = [ref.found.note(LOBART, s) for s in ref.seen.mind(LOBART).traces.values()]
            assert opt_notes == ref_notes and all(opt_notes)

        # 3. Duplicate sightings in same call for Crimes & NpcCrimes suspect_{chest,body,blood}.
        dups = [
            Sighting("PLAYER", "Я", AT_8 - 5, AT_8 + 5, place_ids=["FARM1_OUT"]),
            Sighting("PLAYER", "Я", AT_8 - 3, AT_8 + 3, place_ids=["FARM1_OUT"]),
            Sighting(THIEF, "Вино", AT_8 - 4, AT_8 + 4, place_ids=["FARM1_OUT"]),
            Sighting(THIEF, "Вино", AT_8 - 2, AT_8 + 2, place_ids=["FARM1_OUT"]),
        ]
        for h in (opt, ref):
            h.seen.mind(LOBART).sightings.extend(dups)

        for call in (
            lambda h: h.crimes.suspect_chest(LOBART, "CHEST_L", {"ITFO_CHEESE": 1}),
            lambda h: h.npc_crimes.suspect_chest(LOBART, "CHEST_L", {"ITFO_BREAD": 1}),
            lambda h: h.crimes.suspect_body(LOBART, VICTIM, "TRACE:D:BODY", died=AT_8, place="FARM1_OUT"),
            lambda h: h.npc_crimes.suspect_body(LOBART, VICTIM, "TRACE:D:BODY", died=AT_8, place="FARM1_OUT"),
            lambda h: h.crimes.suspect_blood(LOBART, "TRACE:D:BLOOD", at=AT_8, place="FARM1_OUT"),
            lambda h: h.npc_crimes.suspect_blood(LOBART, "TRACE:D:BLOOD", at=AT_8, place="FARM1_OUT"),
        ):
            r_opt, r_ref = call(opt), call(ref)
            assert r_opt == r_ref and len(r_opt) >= 1
        assert opt.crimes.suspect_chest(LOBART, "CHEST_L", {"ITFO_CHEESE": 1}) == []
        assert opt.npc_crimes.suspect_chest(LOBART, "CHEST_L", {"ITFO_BREAD": 1}) == []

        # 4. Crimes.concerns() excludes raised initiative and matches oracle.
        assert opt.crimes.concerns(LOBART) == ref.crimes.concerns(LOBART)
        assert [c.key for c in opt.crimes.concerns(LOBART)] == ["crime_suspected:hc-chest-1"]

        # 5. Crimes.record(take_item) owner death/violence exemption parity.
        for h in (opt, ref):
            h.crimes.sides.note_fight(OWN_FOUGHT, "PLAYER")
            h.crimes.sides.note_fight(OWN_ATTACKED, "PLAYER")
        cases = [
            (OWN_MONSTER, False),
            (OWN_NONBOOL, True),
            (OWN_DEAD, False),
            (OWN_LAWFUL, False),
            (OWN_ATTACKED, True),
            (OWN_FOUGHT, False),
        ]
        for i, (owner, should_record) in enumerate(cases):
            d = deed(id=f"take-{i}", owner=owner, owner_npc_guild=8, waypoint=YARD, witnesses=[HILDA])
            r_opt, r_ref = opt.crimes.record(d), ref.crimes.record(d)
            assert r_opt == r_ref and (r_opt is not None) is should_record

        # 6. NpcCrimes._heard(), _defense_finished(), defense_by_act(), restituted(),
        #    CrimeReact._track_reclaim(), and FarWorld._fight() fast path.
        nc = {
            "id": "nc-chest-1", "kind": "theft", "culprit": THIEF, "victim": LOBART, "owner": LOBART,
            "item": "ITFO_BREAD", "count": 1, "day": 1, "witnesses": [HILDA],
        }
        for h in (opt, ref):
            h.npc_crimes._heard(nc, HILDA, GUARD)
            h.npc_crimes._heard(nc, HILDA, "MIL_309_FRESH")
            h.npc_crimes._heard(nc, HILDA, "MIL_309_FRESH")
        opt_r = [f for _, f in orig_entries("rumor") if f.get("quest") == "npc_crime_seen:nc-chest-1"]
        ref_r = [f for f in chron_ref.facts("rumor") if f.get("quest") == "npc_crime_seen:nc-chest-1"]
        assert opt_r == ref_r and len(opt_r) == 2

        act = f"far:nc-chest-1:{LOBART}:owner:{THIEF}:"
        assert opt.npc_crimes.defense_by_act("nc-chest-1", act) == ref.npc_crimes.defense_by_act(
            "nc-chest-1", act
        )
        assert opt.npc_crimes.defense_by_act("nc-chest-1", act)["outcome"] == "defeated"
        for h in (opt, ref):
            h.npc_crimes._defense_finished(nc, LOBART, act, "timeout", "dup", 0)
            h.npc_crimes._defense_finished(nc, LOBART, "act-new", "defeated", "AR_NONE", 1)
            h.npc_crimes._defense_finished(nc, LOBART, "act-new", "timeout", "dup", 0)
        opt_def = [f for _, f in orig_entries("npc_crime_defense")]
        assert opt_def == chron_ref.facts("npc_crime_defense")
        assert len(opt_def) == 3

        assert opt.crimes.restituted("hc-restituted") is True and opt.crimes.restituted("hc-x") is False
        assert opt.npc_crimes.restituted("nc-restituted") is True
        assert opt.npc_crimes.restituted("nc-x") is False

        hc = {"id": "hc-restituted", "kind": "theft", "owner": LOBART, "item": "ITFO_CHEESE", "count": 1}
        opt.react._track_reclaim(hc, LOBART, 0)
        ref.react._track_reclaim(hc, LOBART, 0)
        assert opt.react._reclaiming == ref.react._reclaiming == set()

        far_opt = await opt.far._fight(nc, LOBART, 0, role="owner")
        far_ref = await ref.far._fight(nc, LOBART, 0, role="owner")
        assert far_opt == far_ref and far_opt is not None and far_opt["outcome"] == "defeated"

        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 100
    finally:
        await _close_harness(opt, chron_opt, store_opt)
        await _close_harness(ref, chron_ref, store_ref)


async def test_found_traces_crimes_rollback_direct_store_subclass_and_malformed() -> None:
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = NpcLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    h = _make_harness(chron, store, link=link)

    try:
        # 1. Direct MemoryStore writes become immediately visible.
        for f in (
            {"fact": "trace_judged", "npc": LOBART, "trace": "T-PRE"},
            {"fact": "crime_suspected", "npc": LOBART, "crime": "murder",
             "suspect": "PLAYER", "trace": "T-PRE"},
            {"fact": "crime_restitution", "crime": "c-pre"},
            {"fact": "npc_crime_restitution", "crime": "nc-pre"},
            {"fact": "npc_crime_defense", "crime": "nc-pre", "fighter": LOBART, "act": "a-pre"},
            {"fact": "died", "npc": "BAU_ALIAS", "monster": False},
        ):
            store.add_fact("A", json.dumps(f))

        assert h.found._decided(LOBART, "T-PRE") is True
        assert len(h.found.suspicions(LOBART, "T-PRE")) == 1
        assert h.crimes.restituted("c-pre") is True and h.npc_crimes.restituted("nc-pre") is True
        assert h.npc_crimes.defense_by_act("nc-pre", "a-pre") is not None

        saved_seq = store.head("A")

        # 2. Post-save writes on A, then CoW rollback to B at saved_seq.
        for f in (
            {"fact": "trace_judged", "npc": LOBART, "trace": "T-POST"},
            {"fact": "npc_crime_suspected", "npc": LOBART, "crime": "attack", "suspect": THIEF,
             "trace": "T-POST"},
            {"fact": "crime_restitution", "crime": "c-post"},
            {"fact": "npc_crime_restitution", "crime": "nc-post"},
            {"fact": "npc_crime_defense", "crime": "nc-post", "fighter": LOBART, "act": "a-post"},
        ):
            store.add_fact("A", json.dumps(f))
        assert h.found._decided(LOBART, "T-POST") is True and h.crimes.restituted("c-post") is True

        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert h.found._decided(LOBART, "T-PRE") is True and h.found._decided(LOBART, "T-POST") is False
        assert len(h.found.suspicions(LOBART, "T-PRE")) == 1 and h.found.suspicions(LOBART, "T-POST") == []
        assert h.crimes.restituted("c-pre") is True and h.crimes.restituted("c-post") is False
        assert h.npc_crimes.restituted("nc-pre") is True and h.npc_crimes.restituted("nc-post") is False
        assert h.npc_crimes.defense_by_act("nc-pre", "a-pre") is not None
        assert h.npc_crimes.defense_by_act("nc-post", "a-post") is None

        # 3. Detach (branch=None) clears views; re-attach restores branch B.
        chron.branch = None
        assert h.found._decided(LOBART, "T-PRE") is False and h.found.suspicions(LOBART, "T-PRE") == []
        assert h.crimes.restituted("c-pre") is False and h.npc_crimes.restituted("nc-pre") is False
        assert h.npc_crimes.defense_by_act("nc-pre", "a-pre") is None
        link.receive(Session(type="session", branch="B"))
        assert h.found._decided(LOBART, "T-PRE") is True and h.crimes.restituted("c-pre") is True

        # 4. Swapping Crimes.graph invalidates _CrimeIndex and re-normalizes died_npcs.
        h.crimes.graph = SimpleNamespace(
            npc=lambda sym: "BAU_CANON" if sym == "BAU_ALIAS" else sym, functions={}, nodes={},
        )
        assert h.crimes.record(deed(id="take-canon", owner="BAU_CANON", owner_npc_guild=8)) is None

        # 5. Malformed rows: direct non-str fact kind on index + unhashable fields in store.
        raw_idx = _FoundTracesIndex()
        raw_idx.ingest({"fact": ["not-a-str"], "npc": LOBART, "trace": "T-BAD"})
        assert raw_idx.judged == set()
        for row in (
            {"fact": "trace_judged", "npc": ["bad"], "trace": {"k": 1}},
            {"fact": "crime_suspected", "npc": ["bad"], "crime": ["murder"], "suspect": ["s"], "trace": 1},
            {"fact": "npc_crime_suspected", "npc": 1, "crime": ["attack"], "suspect": None, "trace": ["t"]},
            {"fact": "crime", "id": ["bad"], "kind": "theft", "victim": ["v"], "chest": 1},
            {"fact": "crime", "id": "bad-v", "kind": "murder", "victim": None},
            {"fact": "deal", "npc": LOBART, "silence": None, "cover": "not-a-dict"},
            {"fact": "initiative", "npc": ["bad"], "occasion": ["o"]},
            {"fact": "died", "npc": ["bad"], "monster": 1},
            {"fact": "crime_restitution", "crime": ["bad"]},
            {"fact": "npc_crime", "id": ["bad"], "kind": "theft", "owner": 1, "chest": ["c"]},
            {"fact": "npc_crime_restitution", "crime": ["bad"]},
            {"fact": "npc_crime_defense", "crime": ["bad"], "fighter": ["f"], "act": ["a"]},
            {"fact": "rumor", "quest": ["bad"], "to": 1, "subject": ["s"]},
        ):
            store.add_fact("B", json.dumps(row))

        assert h.found._decided(LOBART, "T-PRE") is True and len(h.found.suspicions(LOBART, "T-PRE")) == 1
        assert h.crimes.restituted("c-pre") is True and h.crimes.concerns(LOBART) == []
        assert h.npc_crimes.restituted("nc-pre") is True
        assert h.npc_crimes.defense_by_act("nc-pre", "a-pre") is not None

        # 6. Chronicle subclass overriding facts() falls back to subclass.facts().
        sub_store = MemoryStore(":memory:")
        sub_store.ensure_branch("A")
        sub_link = NpcLink()
        sub_chron = _ChronicleSubclass(sub_link, sub_store)
        sub_h = _make_harness(sub_chron, sub_store, link=sub_link)
        try:
            for f in (
                {"fact": "trace_judged", "npc": LOBART, "trace": "T-SUB"},
                {"fact": "crime_restitution", "crime": "c-sub"},
                {"fact": "npc_crime_restitution", "crime": "nc-sub"},
            ):
                sub_store.add_fact("A", json.dumps(f))
            before = sub_chron.override_calls
            assert sub_h.found._decided(LOBART, "T-SUB") is True
            assert sub_h.crimes.restituted("c-sub") is True
            assert sub_h.npc_crimes.restituted("nc-sub") is True
            assert sub_chron.override_calls >= before + 3
        finally:
            await _close_harness(sub_h, sub_chron, sub_store)
    finally:
        await _close_harness(h, chron, store)
