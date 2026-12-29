"""Parity, rollback, ordinal-stability and scale contract tests for #3103."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crime_law import REPORT_DELAYS, CrimeLaw, crime_law_index
from gothic_ai.crime_law_runtime import CrimeLawRuntime
from gothic_ai.crime_meet import CrimeMeet
from gothic_ai.crime_memory import CrimeMemoryRuntime, _memory_cases, memory_value
from gothic_ai.crime_react import CrimeReact
from gothic_ai.crimes import Crimes
from gothic_ai.game import GameError
from gothic_ai.gamedata.storygraph import Node, StoryGraph
from gothic_ai.memory import MemoryStore
from gothic_ai.protocol import Session
from gothic_ai.worldpack import LawRules, default_law_rules
from tests.test_crime_meet import MeetLink
from tests.test_crime_react import GUARD, OTHER_GUARD
from tests.test_crimes import HILDA, LOBART

AT = 3 * 1440 + 9 * 60 + 15
ANDRE = "MIL_311_ANDRE"
MATTEO = "VLK_406_MATTEO"
CITIZEN = "VLK_400_CITIZEN"
WITNESS_B = "VLK_401_WITNESS_B"
FARMER = "BAU_950_FARMER"
FARM_GUARD = "SLD_800_LEE"


class _StubChronicle:
    """Non-Chronicle wrapper that forces every module onto its unindexed `.facts()` fallback."""

    def __init__(self, inner: Chronicle) -> None:
        self._inner = inner
        self.on_fact: list[Any] = []
        self.on_entry: list[Any] = []

    @property
    def branch(self) -> str | None:
        return self._inner.branch

    @branch.setter
    def branch(self, value: str | None) -> None:
        self._inner.branch = value

    @property
    def npc_cheat_enabled(self) -> bool:
        return getattr(self._inner, "npc_cheat_enabled", True)

    @npc_cheat_enabled.setter
    def npc_cheat_enabled(self, value: bool) -> None:
        self._inner.npc_cheat_enabled = value

    def facts(self, kind: str | None = None) -> list[Fact]:
        return self._inner.facts(kind)

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        return self._inner.entries(kind)

    def record(self, fact: Fact) -> int | None:
        return self._inner.record(fact)


class _CombinedLink(MeetLink):
    """Link supporting CrimeLawRuntime, CrimeMemoryRuntime and CrimeMeet together."""

    def __init__(self) -> None:
        super().__init__()
        self.clock = AT
        self.variables: dict[str, int] = {"ANDRE_SCHULDEN": 0}
        self.eval_calls: list[str] = []
        self.eval_results: dict[str, list[int] | Exception] = {}
        self.eval_sequences: dict[str, list[list[int] | Exception]] = {}

    async def story_state(self, **kwargs: Any) -> dict[str, Any]:
        return {
            "day": self.clock // 1440,
            "hour": self.clock % 1440 // 60,
            "minute": self.clock % 60,
            "vars": dict(self.variables),
        }

    async def story_eval(self, npc: str, exprs: list[Any]) -> list[int]:
        if len(exprs) == 2 and exprs[0][0] == "field":
            self.eval_calls.append(npc)
            seq = self.eval_sequences.get(npc)
            if seq:
                outcome = seq.pop(0)
                if isinstance(outcome, Exception):
                    raise outcome
                return list(outcome)
            override = self.eval_results.get(npc)
            if isinstance(override, Exception):
                raise override
            if isinstance(override, list):
                return list(override)
            return [3, 0]
        return await super().story_eval(npc, exprs)

    async def patch_graph(self, ops: list[dict[str, Any]]) -> None:
        return None


def _make_graph() -> StoryGraph:
    node = Node(
        "DIA_ANDRE_PETZMASTER",
        "dialog",
        ANDRE,
        "",
        [],
        set(),
        condition=[">", ["fn", "B_GETGREATESTPETZCRIME", ["inst", "SELF"]], ["int", 0]],
    )
    return StoryGraph(nodes={node.id: node}, functions={}, instances={}, vars={}, quests={})


def _build_stack(*, indexed: bool) -> SimpleNamespace:
    link = _CombinedLink()
    memory = MemoryStore(":memory:")
    real_chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    chronicle: Any = real_chronicle if indexed else _StubChronicle(real_chronicle)
    crimes = Crimes(link, chronicle)  # type: ignore[arg-type]
    law = CrimeLaw(crimes)
    runtime = CrimeLawRuntime(link, crimes, _make_graph(), SimpleNamespace())  # type: ignore[arg-type]
    mem_runtime = CrimeMemoryRuntime(link, crimes)  # type: ignore[arg-type]
    reactions = CrimeReact(link, crimes)  # type: ignore[arg-type]
    meet = CrimeMeet(link, crimes, reactions, mem_runtime)  # type: ignore[arg-type]
    return SimpleNamespace(
        link=link,
        memory=memory,
        real_chronicle=real_chronicle,
        chronicle=chronicle,
        crimes=crimes,
        law=law,
        runtime=runtime,
        mem_runtime=mem_runtime,
        reactions=reactions,
        meet=meet,
    )


async def _close_stack(stack: SimpleNamespace) -> None:
    await stack.meet.close()
    await stack.reactions.close()
    await stack.mem_runtime.close()
    await stack.runtime.close()
    await stack.crimes.close()
    if stack.real_chronicle._background:
        await asyncio.gather(*stack.real_chronicle._background)
    stack.memory.close()


def _record_both(idx_sys: SimpleNamespace, ref_sys: SimpleNamespace, fact: Fact) -> None:
    idx_sys.chronicle.record(dict(fact))
    ref_sys.chronicle.record(dict(fact))


def _crime_fact(
    cid: str,
    *,
    kind: str = "theft",
    community: str = "city",
    victim: str = MATTEO,
    at: int = AT,
    surrendered: bool = False,
) -> Fact:
    fact: Fact = {
        "fact": "crime",
        "id": cid,
        "kind": kind,
        "community": community,
        "victim": victim,
        "day": at // 1440,
        "hour": at % 1440 // 60,
        "minute": at % 60,
        "item": "ITFO_BREAD",
        "count": 1,
    }
    if surrendered:
        fact["surrendered"] = True
    return fact


def _assert_full_parity(
    idx_sys: SimpleNamespace,
    ref_sys: SimpleNamespace,
    *,
    npcs: list[str],
    crime_ids: list[str],
) -> None:
    assert idx_sys.law.deliveries() == ref_sys.law.deliveries()
    for community in idx_sys.law.rules.law_communities:
        assert idx_sys.law.known(community) == ref_sys.law.known(community)
        assert idx_sys.law.unpaid(community) == ref_sys.law.unpaid(community)
        assert idx_sys.law.counters(community) == ref_sys.law.counters(community)
        assert idx_sys.law.debt(community) == ref_sys.law.debt(community)
    assert idx_sys.runtime._news_levels() == ref_sys.runtime._news_levels()
    for npc in npcs:
        assert memory_value(idx_sys.crimes, npc) == memory_value(ref_sys.crimes, npc)
        assert _memory_cases(idx_sys.crimes, npc, law=idx_sys.law) == _memory_cases(
            ref_sys.crimes, npc, law=ref_sys.law
        )
        assert idx_sys.meet._cases(npc) == ref_sys.meet._cases(npc)
        assert idx_sys.meet.refusal(npc) == ref_sys.meet.refusal(npc)
        assert idx_sys.meet.refuses(npc) == ref_sys.meet.refuses(npc)
        for cid in crime_ids:
            assert idx_sys.meet._settled(npc, cid) == ref_sys.meet._settled(npc, cid)


async def test_defeated_superseding_snapshot_preserves_crime_law_time_ordinals_and_rollback():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # Index 0 is a defeated snapshot that will later be superseded, shifting all subsequent
        # 0-based ordinals in chronicle.facts() down by 1.
        _record_both(idx_sys, ref_sys, {"fact": "defeated", "npc": CITIZEN, "day": 3, "count": 1})
        _record_both(idx_sys, ref_sys, _crime_fact("c1"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c1", "npc": CITIZEN, "guild": 3, "npctype": 0},
        )
        # Unstamped blocker at projected ordinal 3.
        _record_both(idx_sys, ref_sys, {"fact": "died", "npc": CITIZEN})

        assert idx_sys.law.tick(AT + 10) == ref_sys.law.tick(AT + 10)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        assert idx_sys.law.deliveries() == ref_sys.law.deliveries()
        assert idx_sys.law.deliveries()[0].status == "stopped"
        assert idx_sys.law.deliveries()[0].reason == "died"

        saved_idx = idx_sys.memory.head("A")
        saved_ref = ref_sys.memory.head("A")

        # Supersede defeated(CITIZEN, day=3): drops ordinal 0 and shifts died(CITIZEN) from 3 -> 2.
        _record_both(idx_sys, ref_sys, {"fact": "defeated", "npc": CITIZEN, "day": 3, "count": 2})
        _record_both(idx_sys, ref_sys, _crime_fact("c2", kind="attack"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c2", "npc": WITNESS_B, "guild": 3, "npctype": 0},
        )
        # Unstamped silenced blocker whose ordinal must match the shifted projected view.
        _record_both(idx_sys, ref_sys, {"fact": "silenced", "npc": WITNESS_B, "crime": "c2"})

        assert idx_sys.law.deliveries() == ref_sys.law.deliveries()
        assert idx_sys.law.tick(AT + 20) == ref_sys.law.tick(AT + 20)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        _assert_full_parity(idx_sys, ref_sys, npcs=[CITIZEN, WITNESS_B, GUARD], crime_ids=["c1", "c2"])

        # Roll back before the superseding defeated snapshot on a new save branch.
        idx_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_idx))
        ref_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_ref))
        assert idx_sys.law.deliveries() == ref_sys.law.deliveries()
        assert idx_sys.law.tick(AT + 2000) == ref_sys.law.tick(AT + 2000)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        _assert_full_parity(idx_sys, ref_sys, npcs=[CITIZEN, WITNESS_B, GUARD], crime_ids=["c1", "c2"])

        # Clearing branch to None returns empty projections cleanly.
        idx_sys.chronicle.branch = None
        ref_sys.chronicle.branch = None
        assert idx_sys.law.tick(AT + 2500) == ref_sys.law.tick(AT + 2500) == []
        _assert_full_parity(idx_sys, ref_sys, npcs=[CITIZEN, WITNESS_B, GUARD], crime_ids=["c1", "c2"])
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_blocker_tie_breaking_boundaries_and_dynamic_flags_parity():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        for sys in (idx_sys, ref_sys):
            sys.crimes.people.update({
                CITIZEN: {"guild": 3, "npctype": 0},
                WITNESS_B: {"guild": 3, "npctype": 0},
                GUARD: {"guild": 2, "npctype": 0},
                FARM_GUARD: {"guild": 8, "npctype": 0},
            })

        due_theft = AT + REPORT_DELAYS["theft"]
        # c_tie: equal `at` across silenced(cover), forgiven(paid=True), and died -> lowest ordinal wins.
        _record_both(idx_sys, ref_sys, _crime_fact("c_tie"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c_tie", "npc": CITIZEN, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "silenced", "npc": CITIZEN, "crime": "c_tie", "cover": "D_COV", "at": AT + 50},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "forgiven", "npc": MATTEO, "crime": "c_tie", "paid": True, "at": AT + 50},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "died", "npc": CITIZEN, "at": AT + 50},
        )
        # Boundary: blocker at exact `due` does NOT block; blocker at `due - 1` DOES block.
        _record_both(idx_sys, ref_sys, _crime_fact("c_edge_at_due"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c_edge_at_due", "npc": WITNESS_B, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "forgiven", "npc": MATTEO, "crime": "c_edge_at_due", "at": due_theft},
        )
        _record_both(idx_sys, ref_sys, _crime_fact("c_edge_before_due"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c_edge_before_due", "npc": WITNESS_B, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "forgiven", "npc": MATTEO, "crime": "c_edge_before_due", "at": due_theft - 1},
        )
        # c_cheat: broken deal promise (depends on dynamic npc_cheat_enabled + crimes.cover).
        _record_both(idx_sys, ref_sys, _crime_fact("c_cheat", kind="murder"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c_cheat", "npc": WITNESS_B, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "npc_intent", "npc": WITNESS_B, "deal": "D_BRK", "keeps": False, "how": ["cover"]},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "deal", "npc": WITNESS_B, "deal": "D_BRK",
                "at": AT + 15, "cover": {"crime": "c_cheat"},
            },
        )
        # Unstamped non-crime player lie rumor (must get crime_law_time stamp, NOT a delivery route)
        # and non-player rumor (ignored everywhere).
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "to": "vlk_400_citizen", "from": MATTEO, "quest": "q1", "text": "lie"},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "to": GUARD, "from": MATTEO, "subject": "NPC_OTHER", "crime": "c_tie"},
        )
        # Explicit crime_law_time over a fact that ALSO has own `at` (own `at` must win) + last stamp wins.
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_law_time", "event": 2, "at": AT + 1},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_law_time", "event": 2, "at": AT + 2},
        )

        # Stamp unstamped non-crime player rumor before advancing past deadlines.
        assert idx_sys.law.tick(AT + 5) == ref_sys.law.tick(AT + 5)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()

        # Cycle all 4 combinations of dynamic flags without adding facts.
        npcs = [CITIZEN, WITNESS_B, GUARD, FARM_GUARD]
        crime_ids = ["c_tie", "c_edge_at_due", "c_edge_before_due", "c_cheat"]
        for cover in (True, False, True):
            for cheat in (True, False, True):
                idx_sys.crimes.cover = ref_sys.crimes.cover = cover
                idx_sys.chronicle.npc_cheat_enabled = ref_sys.chronicle.npc_cheat_enabled = cheat
                _assert_full_parity(idx_sys, ref_sys, npcs=npcs, crime_ids=crime_ids)
                by_crime = {d.crime["id"]: d for d in idx_sys.law.deliveries()}
                assert by_crime["c_edge_at_due"].status == "pending"
                assert by_crime["c_edge_before_due"].status == "stopped"
                assert by_crime["c_tie"].reason == ("silenced" if cover else "repaid")

        # Dynamic mutation of crimes.people without new chronicle facts.
        idx_sys.crimes.people[WITNESS_B] = {"guild": 2, "npctype": 0}
        ref_sys.crimes.people[WITNESS_B] = {"guild": 2, "npctype": 0}
        _assert_full_parity(idx_sys, ref_sys, npcs=npcs, crime_ids=crime_ids)

        # Multiple CrimeLaw instances with distinct LawRules sharing one Chronicle.
        custom_rules = LawRules(
            communities=default_law_rules().communities,
            report_delays={**REPORT_DELAYS, "theft": 60},
            fines=default_law_rules().fines,
        )
        idx_custom = CrimeLaw(idx_sys.crimes, rules=custom_rules)
        ref_custom = CrimeLaw(ref_sys.crimes, rules=custom_rules)
        assert idx_custom.deliveries() == ref_custom.deliveries()
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_crime_meet_memory_asymmetry_ordering_direct_store_and_patch_fallback():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        for sys in (idx_sys, ref_sys):
            sys.crimes.people.update({
                GUARD: {"guild": 2, "npctype": 0},
                OTHER_GUARD: {"guild": 2, "npctype": 0},
                CITIZEN: {"guild": 3, "npctype": 0},
                FARM_GUARD: {"guild": 8, "npctype": 0},
                HILDA: {"guild": 12, "npctype": 0},
            })

        # crime_known recorded BEFORE murder m_early, and AFTER murder m_late, plus duplicate crime_known.
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "crime_known", "community": "city", "crime": "m_early",
                "how": "guard", "via": GUARD, "at": AT,
            },
        )
        _record_both(idx_sys, ref_sys, _crime_fact("m_early", kind="murder", community="city"))
        _record_both(idx_sys, ref_sys, _crime_fact("m_late", kind="murder", community="city"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "m_late", "npc": GUARD, "guild": 2, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "crime_known", "community": "city", "crime": "m_late",
                "how": "guard", "via": GUARD, "at": AT + 1,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "crime_known", "community": "city", "crime": "m_late",
                "how": "guard", "via": GUARD, "at": AT + 2,
            },
        )

        # Raw deal with silence vs explicit silenced(cover=...) in CrimeMeet._settled().
        _record_both(idx_sys, ref_sys, _crime_fact("t_deal", kind="theft", community="city"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "t_deal", "npc": CITIZEN, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "deal", "npc": CITIZEN, "deal": "D_SIL", "at": AT + 5, "silence": ["crime:t_deal"]},
        )
        _record_both(idx_sys, ref_sys, _crime_fact("t_cov", kind="theft", community="city"))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "t_cov", "npc": CITIZEN, "guild": 3, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "silenced", "npc": CITIZEN, "crime": "t_cov", "cover": "D_C2", "at": AT + 6},
        )

        # Absolution asymmetry: absolving m_late in "city" suppresses memory_value (law=None) for
        # civilians & guards, suppresses _memory_cases(law=...) for city guards, NOT civilians/farm guards.
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "crime": "m_late", "from": GUARD, "to": HILDA, "at": AT + 3},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "crime": "m_late", "from": GUARD, "to": FARM_GUARD, "at": AT + 3},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "absolved", "community": "city", "crimes": ["m_late"], "how": "paid", "at": AT + 10},
        )

        npcs = [GUARD, OTHER_GUARD, CITIZEN, FARM_GUARD, HILDA]
        crime_ids = ["m_early", "m_late", "t_deal", "t_cov"]
        for cover in (True, False):
            idx_sys.crimes.cover = ref_sys.crimes.cover = cover
            _assert_full_parity(idx_sys, ref_sys, npcs=npcs, crime_ids=crime_ids)
        assert not idx_sys.meet._settled(CITIZEN, "t_deal")
        assert memory_value(idx_sys.crimes, HILDA) == (0, 0)
        assert [c["id"] for c in _memory_cases(idx_sys.crimes, HILDA, law=idx_sys.law)] == ["m_late"]
        assert [c["id"] for c in _memory_cases(idx_sys.crimes, FARM_GUARD, law=idx_sys.law)] == ["m_late"]
        assert _memory_cases(idx_sys.crimes, GUARD, law=idx_sys.law) == []

        # Direct MemoryStore.add_fact write bypassing chronicle.record() must be reflected immediately.
        direct_fact = _crime_fact("m_direct", kind="murder", community="city", at=AT + 20)
        direct_known = {
            "fact": "crime_known", "community": "city", "crime": "m_direct",
            "how": "guard", "via": GUARD, "at": AT + 20,
        }
        for sys in (idx_sys, ref_sys):
            sys.memory.add_fact("A", json.dumps(direct_fact))
            sys.memory.add_fact("A", json.dumps(direct_known))
        _assert_full_parity(idx_sys, ref_sys, npcs=npcs, crime_ids=[*crime_ids, "m_direct"])

        # Instance-patching chronicle.facts disables the index and falls back cleanly.
        orig_facts = idx_sys.chronicle.facts
        idx_sys.chronicle.facts = lambda kind=None: orig_facts(kind)
        try:
            assert crime_law_index(idx_sys.chronicle) is None
            _assert_full_parity(idx_sys, ref_sys, npcs=npcs, crime_ids=[*crime_ids, "m_direct"])
        finally:
            del idx_sys.chronicle.__dict__["facts"]
            assert crime_law_index(idx_sys.chronicle) is not None
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_crime_law_runtime_people_precedence_and_retry():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        _record_both(idx_sys, ref_sys, _crime_fact("c1"))
        _record_both(idx_sys, ref_sys, _crime_fact("c2"))
        # Testimony recorded before crime_seen still wins (crime_seen < rumor < testimony).
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "testimony", "npc": CITIZEN, "witness": WITNESS_B, "crime_told": ["c1"],
             "guild": 2, "npctype": 1, "at": AT + 1},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c1", "npc": CITIZEN, "guild": 3, "npctype": 0},
        )
        # Single legacy witness lacking inline guild/npctype: fails on tick 1, succeeds on tick 2.
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c1", "npc": FARMER})
        # Multiple legacy crime_seen facts for one NPC with transient story_eval failure on call 1.
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c1", "npc": WITNESS_B})
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c2", "npc": WITNESS_B})
        # Cross-kind legacy facts (crime_seen + rumor) for one NPC with transient failure on call 1.
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c1", "npc": LOBART})
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "crime": "c2", "from": CITIZEN, "to": LOBART, "at": AT + 2},
        )
        for sys in (idx_sys, ref_sys):
            sys.crimes.people[CITIZEN] = {"home_room": "CITY"}
            sys.link.eval_results[FARMER] = GameError("other world")
            sys.link.eval_sequences[WITNESS_B] = [GameError("transient"), [3, 0]]
            sys.link.eval_sequences[LOBART] = [GameError("transient"), [12, 0]]

        await idx_sys.runtime._people()
        await ref_sys.runtime._people()
        assert idx_sys.crimes.people == ref_sys.crimes.people
        assert idx_sys.crimes.people[CITIZEN] == {"home_room": "CITY", "guild": 2, "npctype": 1}
        assert idx_sys.crimes.people[WITNESS_B] == {"guild": 3, "npctype": 0}
        assert idx_sys.crimes.people[LOBART] == {"guild": 12, "npctype": 0}
        assert FARMER not in idx_sys.crimes.people
        assert idx_sys.link.eval_calls == ref_sys.link.eval_calls

        for sys in (idx_sys, ref_sys):
            sys.link.eval_results[FARMER] = [8, 0]
        await idx_sys.runtime._people()
        await ref_sys.runtime._people()
        assert idx_sys.crimes.people == ref_sys.crimes.people
        assert idx_sys.crimes.people[FARMER] == {"guild": 8, "npctype": 0}
        assert idx_sys.link.eval_calls == ref_sys.link.eval_calls
        # Once populated, repeated ticks perform zero additional story_eval calls.
        before = len(idx_sys.link.eval_calls)
        await idx_sys.runtime._people()
        await ref_sys.runtime._people()
        assert len(idx_sys.link.eval_calls) == len(ref_sys.link.eval_calls) == before
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_scale_parity_and_zero_full_scans_in_steady_state(monkeypatch):
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        kinds = ("theft", "attack", "murder", "sheep")
        # 200 crimes + 200 crime_seen + 40 rumors + 20 testimonies + blockers/known/absolved
        # + 1,700 filler facts -> >= 2,200 facts and >= 250 routes.
        for i in range(200):
            cid = f"c-{i:03d}"
            comm = "city" if i % 2 == 0 else "farm"
            kind = kinds[i % len(kinds)]
            witness = f"VLK_{1000 + i}_WIT" if comm == "city" else f"BAU_{1000 + i}_WIT"
            guild = 3 if comm == "city" else 8
            _record_both(
                idx_sys,
                ref_sys,
                _crime_fact(
                    cid, kind=kind, community=comm, victim=MATTEO, at=AT + i,
                    surrendered=(i % 11 == 0),
                ),
            )
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "crime_seen", "crime": cid, "npc": witness, "guild": guild, "npctype": 0},
            )
            if i < 40:
                to_npc = GUARD if comm == "city" else FARM_GUARD
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "rumor", "crime": cid, "from": witness, "to": to_npc, "at": AT + 30 + i,
                     "guild": 2 if comm == "city" else 8, "npctype": 0},
                )
            if i < 20:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "testimony", "npc": OTHER_GUARD, "witness": witness,
                     "crime_told": [cid], "crime_saw": [cid], "at": AT + 40 + i, "guild": 2, "npctype": 0},
                )
            if i % 15 == 0:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {
                        "fact": "forgiven", "npc": MATTEO, "crime": cid,
                        "paid": bool(i % 2), "at": AT + 50 + i,
                    },
                )
            elif i % 15 == 3:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "silenced", "npc": witness, "crime": cid, "at": AT + 50 + i,
                     **({"cover": f"D-{i}"} if i % 2 else {})},
                )
            elif i % 15 == 6:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "deal", "npc": witness, "deal": f"DL-{i}", "at": AT + 50 + i,
                     "silence": [f"crime:{cid}"]},
                )
            elif i % 15 == 9:
                _record_both(idx_sys, ref_sys, {"fact": "died", "npc": witness, "at": AT + 50 + i})
            if i % 12 == 0:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "crime_known", "community": comm, "crime": cid, "how": "guard",
                     "via": GUARD, "at": AT + 60 + i},
                )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "absolved", "community": "city", "crimes": ["c-000", "c-024"],
                "how": "paid", "at": AT + 90,
            },
        )
        for j in range(1700):
            payload = json.dumps(
                {"fact": "spawned", "tag": f"wolf_{j % 20}", "instance": "WOLF", "count": 1}
            )
            idx_sys.memory.add_fact("A", payload)
            ref_sys.memory.add_fact("A", payload)

        assert len(idx_sys.real_chronicle.facts()) >= 2000
        assert len(idx_sys.law.deliveries()) >= 200

        sample_npcs = [GUARD, OTHER_GUARD, FARM_GUARD, "VLK_1000_WIT", "VLK_1006_WIT", "BAU_1001_WIT"]
        sample_crimes = ["c-000", "c-001", "c-002", "c-006", "c-012", "c-024", "c-042"]

        # Warm up all incremental indexes & verify exact parity vs unindexed oracle.
        await idx_sys.runtime._people()
        await ref_sys.runtime._people()
        assert idx_sys.crimes.people == ref_sys.crimes.people
        assert idx_sys.law.tick(AT + 100) == ref_sys.law.tick(AT + 100)
        await idx_sys.mem_runtime.tick()
        await ref_sys.mem_runtime.tick()
        assert idx_sys.link.projection == ref_sys.link.projection
        _assert_full_parity(idx_sys, ref_sys, npcs=sample_npcs, crime_ids=sample_crimes)
        called_idx = idx_sys.law.called("c-042", "VLK_1042_WIT", [GUARD], at=AT + 105)
        called_ref = ref_sys.law.called("c-042", "VLK_1042_WIT", [GUARD], at=AT + 105)
        assert len(called_idx) == 2
        assert called_idx == called_ref
        absolved_idx = idx_sys.law.absolve("city", crimes=["c-042"])
        absolved_ref = ref_sys.law.absolve("city", crimes=["c-042"])
        assert len(absolved_idx) == 1
        assert absolved_idx == absolved_ref
        _assert_full_parity(idx_sys, ref_sys, npcs=sample_npcs, crime_ids=sample_crimes)

        # Re-warm after called/absolve mutations before attaching steady-state spies.
        await idx_sys.runtime._people()
        idx_sys.law.deliveries()
        idx_sys.runtime._news_levels()
        await idx_sys.mem_runtime.tick()
        for npc in sample_npcs:
            idx_sys.meet._cases(npc)

        # Spy on Chronicle.facts and Chronicle.entries_since at class level so `"facts" not in __dict__`.
        orig_facts = Chronicle.facts
        orig_entries_since = Chronicle.entries_since
        facts_calls = 0
        entries_since_calls = 0
        entries_returned = 0

        def spy_facts(self: Chronicle, kind: str | None = None) -> list[Fact]:
            nonlocal facts_calls
            if self is idx_sys.real_chronicle:
                facts_calls += 1
            return orig_facts(self, kind)

        def spy_entries_since(
            self: Chronicle, seq: int = 0, kind: str | None = None
        ) -> tuple[str | None, int, list[tuple[int, Fact]]]:
            nonlocal entries_since_calls, entries_returned
            result = orig_entries_since(self, seq, kind)
            if self is idx_sys.real_chronicle:
                entries_since_calls += 1
                entries_returned += len(result[2])
            return result

        monkeypatch.setattr(Chronicle, "facts", spy_facts)
        monkeypatch.setattr(Chronicle, "entries_since", spy_entries_since)
        assert "facts" not in idx_sys.real_chronicle.__dict__
        assert crime_law_index(idx_sys.real_chronicle) is not None
        entries_since_calls = 0
        entries_returned = 0

        # Steady state: fast path runs entries_since with 0 chronicle.facts() calls and 0 new entries.
        assert idx_sys.law.tick(AT + 105) == []
        idx_sys.law.deliveries()
        idx_sys.law.known("city")
        idx_sys.law.unpaid("city")
        idx_sys.law.debt("city")
        await idx_sys.runtime._people()
        idx_sys.runtime._news_levels()
        await idx_sys.mem_runtime.tick()
        for npc in sample_npcs:
            memory_value(idx_sys.crimes, npc)
            idx_sys.meet._cases(npc)
            idx_sys.meet.refusal(npc)
            idx_sys.meet.refuses(npc)
        assert facts_calls == 0
        assert entries_since_calls > 0
        assert entries_returned == 0

        # Incremental update (delta = 3 facts): still 0 full chronicle.facts() scans, O(delta_F) work.
        _record_both(idx_sys, ref_sys, _crime_fact("c-new", kind="murder", community="city", at=AT + 200))
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_seen", "crime": "c-new", "npc": GUARD, "guild": 2, "npctype": 0},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "rumor", "crime": "c-new", "from": GUARD, "to": LOBART, "at": AT + 201},
        )
        idx_sys.law.deliveries()
        idx_sys.runtime._news_levels()
        await idx_sys.mem_runtime.tick()
        idx_sys.meet._cases(GUARD)
        idx_sys.meet.refuses(LOBART)
        assert facts_calls == 0
        # At most 3 incremental facts ingested per active index (law, crimes, silence, cheat, etc.).
        assert 0 < entries_returned <= 24

        # Verify final parity after incremental updates.
        monkeypatch.undo()
        await ref_sys.mem_runtime.tick()
        assert idx_sys.link.projection == ref_sys.link.projection
        _assert_full_parity(
            idx_sys, ref_sys, npcs=[*sample_npcs, LOBART], crime_ids=[*sample_crimes, "c-new"]
        )
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)
