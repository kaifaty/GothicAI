"""Parity, scale, rollback and resilience tests for Consequences / VanillaQuests / Amends (#3282)."""

from __future__ import annotations

import asyncio
import json
from pathlib import Path
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.amends import Amends, _AmendsIndex
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.consequences import LieConsequences, _ConsequencesIndex
from gothic_ai.crimes import Crimes
from gothic_ai.gamedata.storygraph import StoryGraph, load
from gothic_ai.journal import Journal
from gothic_ai.llm.fake import FakeBackend
from gothic_ai.memory import MemoryStore
from gothic_ai.protocol import Session
from gothic_ai.story import StoryPatches
from gothic_ai.vanilla import Claim, Offer, VanillaQuests, _VanillaIndex
from tests.test_director import GRAPH, HILDA, LOBART, QUEST
from tests.test_npc_crimes import NpcLink

DEAD_NPC = "BAU_990_DEAD"
Q_DONE = "MIS_TEST_DONE"
Q_UNPAID = "MIS_TEST_UNPAID"
Q_REWARDED = "MIS_TEST_REWARDED"
Q_CHECK = "MIS_TEST_CHECK"
Q_OTHER = "MIS_TEST_OTHER"


class _PerfLink(NpcLink):
    def __init__(self) -> None:
        super().__init__()
        self.world_generation = 0
        self.closed = asyncio.Event()

    async def story_program(self, node: str, part: str, *, own: bool = False) -> dict[str, Any]:
        return {"steps": []}

    async def patch_graph(self, ops: list[dict[str, Any]], *, replace: bool = False) -> None:
        pass

    async def story_watch(self, npcs: list[str], *, owner: str = "") -> None:
        pass

    async def story_tag(self, tag: str, targets: list[str]) -> None:
        pass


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
    """Subclass overriding facts()/entries() must trigger _can_index -> False fallback."""

    def __init__(self, link: Any, memory: MemoryStore) -> None:
        super().__init__(link, memory)
        self.override_calls = 0

    def facts(self, kind: str | None = None) -> list[Fact]:
        self.override_calls += 1
        return super().facts(kind)

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        self.override_calls += 1
        return super().entries(kind)


def _graph(tmp_path: Path) -> StoryGraph:
    path = tmp_path / "story.json"
    path.write_text(json.dumps(GRAPH, ensure_ascii=False), encoding="utf-8")
    return load(path)


def _offer(quest: str, *, removable: bool = True) -> Offer:
    claim = Claim(items={"ITPL_BEET": 1} if removable else {})
    return Offer(
        quest=quest,
        title=quest,
        npc=LOBART,
        ending="DIA_LOBART_RUEBENRUNNING",
        claim=claim,
        truth=["int", 1],
        effects=[],
        reward="10 gold",
        needs="1 beet",
        names={"ITPL_BEET": "Beet"},
        original=claim,
    )


def _seed_facts() -> list[Fact]:
    return [
        *({"fact": "world_tick", "tick": i} for i in range(2050)),
        # Consequences facts: mixed case, multiple found_out names (latest wins), empty quest edge case.
        {"fact": "found_out", "npc": LOBART.lower(), "quest": Q_OTHER.lower(), "name": "Old Lobart"},
        {"fact": "found_out", "npc": LOBART, "quest": Q_OTHER, "name": "Fresh Lobart"},
        {"fact": "found_out", "npc": HILDA, "quest": "", "name": "Hilda"},
        {"fact": "amends", "about": LOBART.lower(), "quest": Q_OTHER},
        {"fact": "amends", "about": HILDA, "quest": ""},
        {"fact": "quest_reopened", "npc": LOBART, "quest": Q_OTHER},
        {"fact": "lie_made_good", "npc": LOBART, "quest": Q_OTHER},
        # VanillaQuests facts.
        {"fact": "quest_outcome", "quest": Q_DONE, "pay": "full"},
        {"fact": "quest_outcome", "quest": Q_UNPAID, "pay": "none"},
        {"fact": "vanilla_reward", "quest": Q_REWARDED, "npc": LOBART},
        # Amends facts: dead victim, live victim crime, multiple claims for same quest (latest wins),
        # forgive deal & forgiven crime.
        {"fact": "died", "npc": DEAD_NPC.lower()},
        {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "10 gold"},
        {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "50 gold"},
        {"fact": "crime", "id": "c-live", "kind": "theft", "victim": LOBART, "owner": LOBART,
         "item": "ITFO_BREAD", "count": 1, "day": 1, "hour": 8, "minute": 0, "witnesses": [LOBART]},
        {"fact": "crime_seen", "npc": LOBART, "crime": "c-live"},
        {"fact": "crime", "id": "c-dead", "kind": "theft", "victim": DEAD_NPC, "owner": DEAD_NPC,
         "item": "ITFO_BREAD", "count": 1, "day": 1, "hour": 8, "minute": 0, "witnesses": [DEAD_NPC]},
        {"fact": "crime_seen", "npc": DEAD_NPC, "crime": "c-dead"},
        {"fact": "deal", "deal": "d-1", "npc": LOBART, "forgive": ["nonexistent"]},
        {"fact": "deal", "deal": "d-2", "npc": LOBART, "forgive": []},
        {"fact": "forgiven", "npc": LOBART, "crime": "c-none"},
    ]


def _make_harness(
    graph: StoryGraph, chronicle: Any, store: MemoryStore, *, link: _PerfLink | None = None
) -> SimpleNamespace:
    link = link or _PerfLink()
    patches = StoryPatches(link, store)  # type: ignore[arg-type]
    director = SimpleNamespace()
    crimes = Crimes(link, chronicle)  # type: ignore[arg-type]
    cons = LieConsequences(link, graph, patches, chronicle, director)  # type: ignore[arg-type]
    dialogue = SimpleNamespace(journal=Journal(), extensions=[])
    trust = SimpleNamespace(broken=lambda _npc: False)
    vanilla = VanillaQuests(
        link, dialogue, chronicle, graph, trust=trust,  # type: ignore[arg-type]
        quest_rewards={Q_REWARDED: {"ITMI_GOLD": 50}},
    )
    amends = Amends(
        link, graph, patches, chronicle, director, FakeBackend(delay=0),  # type: ignore[arg-type]
        crimes=crimes,
    )
    return SimpleNamespace(
        link=link, patches=patches, crimes=crimes, cons=cons, vanilla=vanilla, amends=amends,
    )


async def _close_harness(h: SimpleNamespace, chron: Any, store: MemoryStore) -> None:
    await h.amends.close()
    await h.vanilla.close()
    await h.cons.close()
    await h.crimes.close()
    if getattr(h.patches, "_background", None):
        await asyncio.gather(*tuple(h.patches._background), return_exceptions=True)
    if getattr(chron, "_background", None):
        await asyncio.gather(*tuple(chron._background), return_exceptions=True)
    store.close()


async def test_consequences_vanilla_amends_parity_at_scale_and_fast_path(tmp_path: Path) -> None:
    graph = _graph(tmp_path)
    store_opt, store_ref = MemoryStore(":memory:"), MemoryStore(":memory:")
    store_opt.ensure_branch("A")
    store_ref.ensure_branch("A")
    link_opt = _PerfLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle("A")

    seed = _seed_facts()
    assert len(seed) >= 2050
    for fact in seed:
        store_opt.add_fact("A", json.dumps(fact))
        chron_ref.record(fact)

    opt = _make_harness(graph, chron_opt, store_opt, link=link_opt)
    ref = _make_harness(graph, chron_ref, store_ref)

    try:
        # Warm up all indexes (including Crimes/Blame via _crime_knowledge) before counting delta scans.
        assert opt.cons.lies(LOBART) == ref.cons.lies(LOBART)
        assert opt.vanilla._has_outcome(Q_DONE) is ref.vanilla._has_outcome(Q_DONE)
        assert opt.amends._reward(QUEST) == ref.amends._reward(QUEST)
        assert opt.amends._crime_knowledge(LOBART, "c-live") == ref.amends._crime_knowledge(LOBART, "c-live")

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

        # 1. LieConsequences: lies(), mutation isolation, _name(), _reconcile().
        l_opt, l_ref = opt.cons.lies(LOBART), ref.cons.lies(LOBART)
        assert l_opt == l_ref
        assert l_opt.found == {Q_OTHER} and l_opt.made_good == {Q_OTHER} and not l_opt.halve
        l_opt.found.clear()
        assert opt.cons.lies(LOBART) == l_ref

        h_opt, h_ref = opt.cons.lies(HILDA), ref.cons.lies(HILDA)
        assert h_opt == h_ref and h_opt.found == set() and h_opt.amended == {""}
        assert opt.cons._name(LOBART) == ref.cons._name(LOBART) == "Fresh Lobart"
        assert opt.cons._name("UNKNOWN") == ref.cons._name("UNKNOWN") == "UNKNOWN"

        await opt.cons._reconcile(opt.cons._token())
        await ref.cons._reconcile(ref.cons._token())
        c_idx = opt.cons._sync_index()
        assert c_idx is not None
        assert len(c_idx.amends_facts) == 2 and c_idx.found_out_npcs == {LOBART, HILDA}

        # 2. VanillaQuests: tools(), _has_outcome/unpaid/reward/found_out, _pay_bonus() fast skip.
        for h in (opt, ref):
            h.vanilla.offers[LOBART] = {Q_DONE: _offer(Q_DONE), Q_CHECK: _offer(Q_CHECK)}
            h.vanilla.checking[LOBART] = _offer(Q_CHECK, removable=False)
        tools_before = [t.name for t in opt.vanilla.tools(LOBART)]
        assert tools_before == [t.name for t in ref.vanilla.tools(LOBART)]
        assert "amend_quest" in tools_before and "drop_quest" in tools_before
        assert opt.vanilla._has_outcome(Q_DONE) is True and opt.vanilla._has_outcome(Q_CHECK) is False
        assert opt.vanilla._has_unpaid_outcome(Q_UNPAID) is True
        assert opt.vanilla._has_unpaid_outcome(Q_DONE) is False
        assert opt.vanilla._has_vanilla_reward(Q_REWARDED) is True
        assert opt.vanilla._has_vanilla_reward(Q_DONE) is False
        assert opt.vanilla._has_found_out(Q_OTHER, LOBART) is True
        assert opt.vanilla._has_found_out(Q_OTHER, HILDA) is False
        await opt.vanilla._pay_bonus(Q_REWARDED, LOBART)
        await ref.vanilla._pay_bonus(Q_REWARDED, LOBART)
        assert opt.link.effects == ref.link.effects == []

        # 3. Amends: _crime_knowledge() dead check, _reward() latest claim, _reconcile() forgive scan.
        ck_opt = opt.amends._crime_knowledge(LOBART, "c-live")
        ck_ref = ref.amends._crime_knowledge(LOBART, "c-live")
        assert ck_opt is not None and ck_opt == ck_ref
        assert ck_opt.crime["id"] == "c-live" and ck_opt.degree == "seen"
        assert opt.amends._crime_knowledge(DEAD_NPC, "c-dead") is None
        assert ref.amends._crime_knowledge(DEAD_NPC, "c-dead") is None
        assert opt.amends._reward(QUEST) == ref.amends._reward(QUEST) == "50 gold"
        assert opt.amends._reward("MISSING") == ref.amends._reward("MISSING") == ""

        await opt.amends._reconcile(opt.amends._token())
        await ref.amends._reconcile(ref.amends._token())
        a_idx = opt.amends._sync_index()
        assert a_idx is not None and len(a_idx.forgive_entries) == 2

        # 4. Incremental writes visible across all 3 without full scans.
        for fact in (
            {"fact": "quest_outcome", "quest": Q_CHECK, "pay": "none"},
            {"fact": "vanilla_reward", "quest": Q_CHECK, "npc": LOBART},
            {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "99 gold"},
        ):
            store_opt.add_fact("A", json.dumps(fact))
            chron_ref.record(fact)

        tools_after = [t.name for t in opt.vanilla.tools(LOBART)]
        assert tools_after == [t.name for t in ref.vanilla.tools(LOBART)]
        assert "amend_quest" not in tools_after and "drop_quest" not in tools_after
        assert opt.vanilla._has_unpaid_outcome(Q_CHECK) is ref.vanilla._has_unpaid_outcome(Q_CHECK) is True
        assert opt.vanilla._has_vanilla_reward(Q_CHECK) is ref.vanilla._has_vanilla_reward(Q_CHECK) is True
        assert opt.amends._reward(QUEST) == ref.amends._reward(QUEST) == "99 gold"

        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 40
    finally:
        await _close_harness(opt, chron_opt, store_opt)
        await _close_harness(ref, chron_ref, store_ref)


async def test_consequences_vanilla_amends_rollback_subclass_monkeypatch_and_malformed(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    graph = _graph(tmp_path)
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = _PerfLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    h = _make_harness(graph, chron, store, link=link)

    try:
        # 1. Direct MemoryStore writes become immediately visible.
        for f in (
            {"fact": "found_out", "npc": LOBART, "quest": Q_OTHER, "name": "Pre"},
            {"fact": "quest_outcome", "quest": Q_DONE, "pay": "none"},
            {"fact": "vanilla_reward", "quest": Q_REWARDED, "npc": LOBART},
            {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "15 gold"},
            {"fact": "died", "npc": DEAD_NPC},
        ):
            store.add_fact("A", json.dumps(f))

        assert h.cons.lies(LOBART).found == {Q_OTHER} and h.cons._name(LOBART) == "Pre"
        assert h.vanilla._has_unpaid_outcome(Q_DONE) is True
        assert h.vanilla._has_vanilla_reward(Q_REWARDED) is True
        assert h.vanilla._has_found_out(Q_OTHER, LOBART) is True
        assert h.amends._reward(QUEST) == "15 gold"
        assert DEAD_NPC in h.amends._sync_index().died_npcs

        saved_seq = store.head("A")

        # 2. Post-save writes on A, then CoW rollback to B at saved_seq.
        for f in (
            {"fact": "found_out", "npc": LOBART, "quest": Q_CHECK, "name": "Post"},
            {"fact": "quest_outcome", "quest": Q_CHECK, "pay": "none"},
            {"fact": "vanilla_reward", "quest": Q_CHECK, "npc": LOBART},
            {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "80 gold"},
            {"fact": "died", "npc": HILDA},
        ):
            store.add_fact("A", json.dumps(f))
        assert h.cons._name(LOBART) == "Post" and h.amends._reward(QUEST) == "80 gold"

        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert h.cons.lies(LOBART).found == {Q_OTHER} and h.cons._name(LOBART) == "Pre"
        assert h.vanilla._has_unpaid_outcome(Q_DONE) is True
        assert h.vanilla._has_outcome(Q_CHECK) is False
        assert h.vanilla._has_vanilla_reward(Q_CHECK) is False
        assert h.amends._reward(QUEST) == "15 gold"
        assert HILDA not in h.amends._sync_index().died_npcs

        # 3. Detach (branch=None) clears views; re-attach restores branch B.
        chron.branch = None
        assert h.cons.lies(LOBART).found == set()
        assert h.vanilla._has_outcome(Q_DONE) is False
        assert h.amends._reward(QUEST) == ""
        link.receive(Session(type="session", branch="B"))
        assert h.cons.lies(LOBART).found == {Q_OTHER}
        assert h.vanilla._has_outcome(Q_DONE) is True
        assert h.amends._reward(QUEST) == "15 gold"

        # 4. Class-level monkeypatch on Chronicle.facts keeps _can_index active (0 facts calls).
        cls_facts_calls = 0
        orig_cls_facts = Chronicle.facts

        def cls_spy(self: Chronicle, kind: str | None = None) -> list[Fact]:
            nonlocal cls_facts_calls
            if self is chron:
                cls_facts_calls += 1
            return orig_cls_facts(self, kind)

        monkeypatch.setattr(Chronicle, "facts", cls_spy)
        assert h.cons.lies(LOBART).found == {Q_OTHER}
        assert h.vanilla._has_outcome(Q_DONE) is True
        assert h.amends._reward(QUEST) == "15 gold"
        assert cls_facts_calls == 0
        monkeypatch.undo()

        # 5. Malformed rows: direct non-str fact kind on indexes + unhashable fields in store.
        c_idx = _ConsequencesIndex()
        c_idx.ingest({"fact": ["bad"], "npc": LOBART, "quest": Q_OTHER})
        assert not c_idx.found_by_npc
        v_idx = _VanillaIndex()
        v_idx.ingest({"fact": ["bad"], "quest": Q_DONE})
        assert not v_idx.quest_outcomes
        a_idx = _AmendsIndex()
        a_idx.ingest(1, {"fact": ["bad"], "npc": LOBART})
        assert not a_idx.died_npcs

        for row in (
            {"fact": "found_out", "npc": ["bad"], "quest": ["q"], "name": ["n"]},
            {"fact": "amends", "about": ["bad"], "quest": ["q"]},
            {"fact": "quest_outcome", "quest": ["bad"], "pay": "none"},
            {"fact": "vanilla_reward", "quest": ["bad"]},
            {"fact": "died", "npc": None},
            {"fact": "died", "npc": ["bad"]},
            {"fact": "claim", "quest": ["bad"], "reward": 123},
        ):
            store.add_fact("B", json.dumps(row))

        assert h.cons.lies(LOBART).found == {Q_OTHER}
        assert h.vanilla._has_outcome(Q_DONE) is True
        assert h.amends._reward(QUEST) == "15 gold"

        # 6. Chronicle subclass overriding facts()/entries() falls back cleanly.
        sub_store = MemoryStore(":memory:")
        sub_store.ensure_branch("A")
        sub_link = _PerfLink()
        sub_chron = _ChronicleSubclass(sub_link, sub_store)
        sub_h = _make_harness(graph, sub_chron, sub_store, link=sub_link)
        try:
            for f in (
                {"fact": "found_out", "npc": LOBART, "quest": Q_OTHER, "name": "Sub"},
                {"fact": "quest_outcome", "quest": Q_DONE, "pay": "full"},
                {"fact": "claim", "quest": QUEST, "npc": LOBART, "reward": "7 gold"},
            ):
                sub_store.add_fact("A", json.dumps(f))
            before = sub_chron.override_calls
            assert sub_h.cons.lies(LOBART).found == {Q_OTHER}
            assert sub_h.vanilla._has_outcome(Q_DONE) is True
            assert sub_h.amends._reward(QUEST) == "7 gold"
            assert sub_chron.override_calls >= before + 3
        finally:
            await _close_harness(sub_h, sub_chron, sub_store)
    finally:
        await _close_harness(h, chron, store)
