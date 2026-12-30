"""Parity, scale, rollback and resilience tests for Showrunner/Chains/QuestLog/QuestBoard (#3286)."""

from __future__ import annotations

import asyncio
import json
from pathlib import Path
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.chains import ChainAuthor, _ChainsIndex
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crimes import Crimes
from gothic_ai.gamedata.storygraph import StoryGraph, load
from gothic_ai.identity import Identities
from gothic_ai.journal import Journal
from gothic_ai.llm.fake import FakeBackend
from gothic_ai.memory import MemoryStore
from gothic_ai.occasions import Occasions
from gothic_ai.protocol import Session
from gothic_ai.questlog import QuestLog, _QuestLogIndex
from gothic_ai.quests import QuestBoard, _QuestsIndex
from gothic_ai.showrunner import Showrunner, _ShowrunnerIndex
from tests.fakes import Clock
from tests.test_director import GRAPH, HILDA, LOBART
from tests.test_npc_crimes import GUARD, THIEF, NpcLink
from tests.test_sightings import BOOK

VICTIM_M = "BAU_980_MURDERED"
VICTIM_T = "BAU_981_ROBBED"
WITNESS_2 = "BAU_982_VINO"
TESTIFIER = "BAU_983_TESTIFIER"
RUMOR_HEARER = "BAU_984_HEARER"
HILDA_ALT = "BAU_951_HILDA_ALT"


class _PerfLink(NpcLink):
    def __init__(self) -> None:
        super().__init__()
        self.world_generation = 0
        self.closed = asyncio.Event()


class _StubChronicle:
    """Non-Chronicle oracle exercising the exact legacy linear scan fallback paths."""

    def __init__(self, memory: MemoryStore, branch: str | None = "A") -> None:
        self.memory = memory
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


def _graph(tmp_path: Path) -> StoryGraph:
    path = tmp_path / "story.json"
    path.write_text(json.dumps(GRAPH, ensure_ascii=False), encoding="utf-8")
    return load(path)


USED_OCCASION: Fact = {"fact": "occasion", "kind": "arrived", "place": "FARM1_OUT", "day": 1}

HERO_DEED: Fact = {
    "fact": "crime",
    "id": "hc-1",
    "kind": "theft",
    "victim": VICTIM_T,
    "owner": VICTIM_T,
    "item": "ITFO_BREAD",
    "count": 1,
    "day": 1,
    "hour": 8,
    "minute": 10,
    "waypoint": "NW_FARM1_OUT_01",
    "witnesses": [HILDA],
}

NPC_DEED: Fact = {
    "fact": "npc_crime",
    "id": "nc-1",
    "kind": "theft",
    "culprit": THIEF,
    "victim": LOBART,
    "owner": LOBART,
    "item": "ITFO_CHEESE",
    "count": 1,
    "day": 1,
    "hour": 9,
    "minute": 15,
    "waypoint": "NW_FARM1_OUT_01",
    "witnesses": [HILDA],
}


def _seed_facts() -> list[Fact]:
    return [
        *({"fact": "world_tick", "tick": i} for i in range(2050)),
        {"fact": "world_tick", "tick": 2051, "npc": HILDA_ALT},
        # Showrunner lines, failed attempts, and outcomes.
        {
            "fact": "line",
            "kind": "quest",
            "giver": LOBART,
            "chapter": 1,
            "quests": ["Q_OPEN"],
            "characters": ["CAST_1"],
            "day": 1,
            "hour": 8,
            "minute": 0,
            "wall_time": 100.0,
            "occasion": USED_OCCASION,
        },
        {
            "fact": "line_failed",
            "chapter": 1,
            "quests": [],
            "characters": ["CAST_2"],
            "occasion": {"fact": "occasion", "kind": "quiet", "place": "P_FAIL"},
        },
        # Hero crime + testimony (with cover & crime_saw) + rumor with crime_told.
        HERO_DEED,
        {"fact": "crime_seen", "npc": HILDA, "crime": "hc-1"},
        {
            "fact": "crime",
            "id": "hc-murder",
            "kind": "murder",
            "victim": VICTIM_M,
            "day": 1,
            "hour": 8,
            "minute": 15,
            "witnesses": [],
        },
        {
            "fact": "testimony",
            "id": "t-1",
            "npc": TESTIFIER,
            "witness": HILDA,
            "cover": True,
            "crime_told": [],
            "crime_saw": ["hc-1"],
        },
        {
            "fact": "rumor",
            "to": RUMOR_HEARER,
            "subject": "PLAYER",
            "crime": "hc-1",
            "from": HILDA,
            "hops": 1,
        },
        # NPC crime + seen + rumor + suspected + active blamed + refuted blamed.
        NPC_DEED,
        {
            "fact": "npc_crime_seen",
            "npc": HILDA,
            "crime": "nc-1",
            "kind": "theft",
            "culprit": THIEF,
            "culprit_name": "Вино",
            "victim": LOBART,
            "victim_name": "Лобарт",
            "name": "Хильда",
            "day": 1,
        },
        {
            "fact": "rumor",
            "quest": "npc_crime_seen:nc-1",
            "kind": "npc_theft",
            "subject": THIEF,
            "subject_name": "Вино",
            "about": LOBART,
            "about_name": "Лобарт",
            "from": HILDA,
            "from_name": "Хильда",
            "to": GUARD,
            "hops": 1,
            "day": 1,
        },
        {
            "fact": "npc_crime_suspected",
            "npc": WITNESS_2,
            "crime": "nc-1",
            "suspect": THIEF,
        },
        {
            "fact": "blamed",
            "id": "b-old",
            "crime": "nc-1",
            "npc": LOBART,
            "culprit": GUARD,
            "culprit_name": "Стражник",
            "because": "hero_words",
        },
        {
            "fact": "blamed",
            "id": "b-active",
            "crime": "nc-1",
            "npc": LOBART,
            "culprit": THIEF,
            "culprit_name": "Вино",
            "because": "hero_words",
        },
        {
            "fact": "blamed",
            "id": "b-refuted",
            "crime": "nc-1",
            "npc": WITNESS_2,
            "culprit": GUARD,
            "culprit_name": "Стражник",
            "because": "hero_words",
        },
        {"fact": "blame_refuted", "blamed": "b-refuted"},
        # QuestLog: 15 vanilla_quest facts (recent must return last 10).
        *({"fact": "vanilla_quest", "quest": f"MIS_V{i}", "to": "success"} for i in range(15)),
        # QuestBoard: found_out fact.
        {"fact": "found_out", "quest": "Q_FOUND", "npc": LOBART},
    ]


def _make_harness(
    graph: StoryGraph, chronicle: Any, *, link: _PerfLink | None = None
) -> SimpleNamespace:
    link = link or _PerfLink()
    llm = FakeBackend(delay=0)
    crimes = Crimes(link, chronicle, places=BOOK)  # type: ignore[arg-type]
    book = SimpleNamespace(
        progress=lambda q: SimpleNamespace(state="open" if q == "Q_OPEN" else "done"),
    )
    author = SimpleNamespace(
        book=book,
        rules=SimpleNamespace(plot_npc=lambda _n: False),
        chronicle=chronicle,
        link=link,
        model=SimpleNamespace(llm=llm),
        places=BOOK,
        graph=graph,
    )
    casting = SimpleNamespace()
    chains = ChainAuthor(author, casting, crimes=crimes, npc_crimes=True)  # type: ignore[arg-type]
    occasions = Occasions(link, chronicle, BOOK, clock=Clock())  # type: ignore[arg-type]
    showrunner = Showrunner(
        occasions, author, chains, casting, llm,  # type: ignore[arg-type]
        clock=lambda: 10_000.0, crimes=crimes,
    )
    questlog = QuestLog(link, graph, chronicle)  # type: ignore[arg-type]
    dialogue = SimpleNamespace(journal=Journal(), extensions=[])
    trust = SimpleNamespace(broken=lambda _npc: False)
    quests = QuestBoard(
        link, dialogue, chronicle, trust=trust,  # type: ignore[arg-type]
    )
    return SimpleNamespace(
        link=link, crimes=crimes, chains=chains, occasions=occasions,
        showrunner=showrunner, questlog=questlog, quests=quests,
    )


async def _close_harness(h: SimpleNamespace, chron: Any, store: MemoryStore) -> None:
    await h.quests.close()
    await h.questlog.close()
    await h.crimes.close()
    if getattr(chron, "_background", None):
        await asyncio.gather(*tuple(chron._background), return_exceptions=True)
    store.close()


async def test_showrunner_chains_questlog_quests_parity_at_scale_and_fast_path(tmp_path: Path) -> None:
    graph = _graph(tmp_path)
    store_opt, store_ref = MemoryStore(":memory:"), MemoryStore(":memory:")
    store_opt.identities = Identities({"hilda": [HILDA, HILDA_ALT]})
    store_ref.identities = Identities({"hilda": [HILDA, HILDA_ALT]})
    store_opt.ensure_branch("A")
    store_ref.ensure_branch("A")
    link_opt = _PerfLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle(store_ref, "A")

    seed = _seed_facts()
    assert len(seed) >= 2070
    for fact in seed:
        store_opt.add_fact("A", json.dumps(fact))
        chron_ref.record(fact)

    opt = _make_harness(graph, chron_opt, link=link_opt)
    ref = _make_harness(graph, chron_ref)

    try:
        # Warm up all indexes (including Crimes & PeopleKnowledge) before installing spies.
        assert opt.showrunner.lines == ref.showrunner.lines
        assert opt.chains._crime_context(HERO_DEED, {}) == ref.chains._crime_context(HERO_DEED, {})
        assert opt.chains._npc_crime_context(NPC_DEED, {}) == ref.chains._npc_crime_context(NPC_DEED, {})
        assert opt.questlog.recent == ref.questlog.recent
        assert opt.quests._has_found_out("Q_FOUND") is ref.quests._has_found_out("Q_FOUND")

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

        # 1. Showrunner: lines (isolation), budget(), _decide() on used occasion, murder_victims.
        lines_opt, lines_ref = opt.showrunner.lines, ref.showrunner.lines
        assert lines_opt == lines_ref and len(lines_opt) == 1
        lines_opt.clear()
        assert len(opt.showrunner.lines) == 1

        at = {"day": 5, "hour": 12, "minute": 0}
        b_opt, b_ref = opt.showrunner.budget(1, at), ref.showrunner.budget(1, at)
        assert b_opt == b_ref and b_opt.busy_givers == {LOBART} and b_opt.people_left == 6

        used_opt = await opt.showrunner._decide(USED_OCCASION)
        used_ref = await ref.showrunner._decide(USED_OCCASION)
        assert used_opt == used_ref and used_opt is not None and used_opt["fact"] == "line"
        s_idx = opt.showrunner._sync_index()
        assert s_idx is not None and VICTIM_M in s_idx.murder_victims and VICTIM_T not in s_idx.murder_victims

        # 2. ChainAuthor: _crime_context (including cover=False testimony_crimes + rumor crime_told)
        #    and _npc_crime_context (seen, rumor, suspected, active vs refuted blamed).
        ctx_opt = opt.chains._crime_context(HERO_DEED, {})
        ctx_ref = ref.chains._crime_context(HERO_DEED, {})
        assert ctx_opt == ctx_ref and RUMOR_HEARER in ctx_opt and TESTIFIER not in ctx_opt

        opt.crimes.cover = False
        ref.crimes.cover = False
        ctx_nocover_opt = opt.chains._crime_context(HERO_DEED, {})
        ctx_nocover_ref = ref.chains._crime_context(HERO_DEED, {})
        assert ctx_nocover_opt == ctx_nocover_ref and TESTIFIER in ctx_nocover_opt

        nctx_opt = opt.chains._npc_crime_context(NPC_DEED, {})
        nctx_ref = ref.chains._npc_crime_context(NPC_DEED, {})
        assert nctx_opt == nctx_ref
        assert GUARD in nctx_opt and WITNESS_2 in nctx_opt and HILDA_ALT in nctx_opt
        assert f"винит: {THIEF}" in nctx_opt and f"винит: {GUARD}" not in nctx_opt
        c_idx = opt.chains._sync_index()
        assert c_idx is not None and c_idx.npc_crimes_by_id["nc-1"] == NPC_DEED

        # 3. QuestLog.recent (last 10 + fresh list isolation).
        qrec_opt, qrec_ref = opt.questlog.recent, ref.questlog.recent
        assert qrec_opt == qrec_ref and len(qrec_opt) == 10 and qrec_opt[0]["quest"] == "MIS_V5"
        qrec_opt.clear()
        assert len(opt.questlog.recent) == 10

        # 4. QuestBoard._has_found_out().
        assert opt.quests._has_found_out("Q_FOUND") is ref.quests._has_found_out("Q_FOUND") is True
        assert opt.quests._has_found_out("Q_MISSING") is ref.quests._has_found_out("Q_MISSING") is False

        # 5. Incremental writes reflected across all 4 modules with O(delta_F) reads.
        for fact in (
            {"fact": "line_failed", "chapter": 1, "quests": [], "characters": ["CAST_3"], "occasion": {}},
            {"fact": "blame_refuted", "blamed": "b-active"},
            {"fact": "vanilla_quest", "quest": "MIS_V99", "to": "success"},
            {"fact": "found_out", "quest": "Q_NEW", "npc": LOBART},
        ):
            store_opt.add_fact("A", json.dumps(fact))
            chron_ref.record(fact)

        assert opt.showrunner.budget(1, at) == ref.showrunner.budget(1, at)
        assert opt.showrunner.budget(1, at).people_left == 5
        nctx_after = opt.chains._npc_crime_context(NPC_DEED, {})
        assert nctx_after == ref.chains._npc_crime_context(NPC_DEED, {})
        assert f"винит: {THIEF}" not in nctx_after
        assert opt.questlog.recent[-1]["quest"] == "MIS_V99"
        assert opt.quests._has_found_out("Q_NEW") is ref.quests._has_found_out("Q_NEW") is True

        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 60
    finally:
        await _close_harness(opt, chron_opt, store_opt)
        await _close_harness(ref, chron_ref, store_ref)


async def test_showrunner_chains_questlog_quests_rollback_monkeypatch_subclass_and_malformed(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    graph = _graph(tmp_path)
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    link = _PerfLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    h = _make_harness(graph, chron, link=link)

    try:
        # 1. Direct MemoryStore writes become immediately visible.
        for f in (
            {"fact": "line", "kind": "quest", "giver": LOBART, "chapter": 1, "quests": ["Q_OPEN"],
             "characters": ["C1"], "day": 1, "hour": 8, "minute": 0, "wall_time": 10.0,
             "occasion": USED_OCCASION},
            NPC_DEED,
            {"fact": "vanilla_quest", "quest": "MIS_PRE", "to": "success"},
            {"fact": "found_out", "quest": "Q_PRE", "npc": LOBART},
        ):
            store.add_fact("A", json.dumps(f))

        assert len(h.showrunner.lines) == 1
        assert "nc-1" in h.chains._sync_index().npc_crimes_by_id
        assert [q["quest"] for q in h.questlog.recent] == ["MIS_PRE"]
        assert h.quests._has_found_out("Q_PRE") is True

        saved_seq = store.head("A")

        # 2. Post-save writes on A, then CoW rollback to B at saved_seq.
        for f in (
            {"fact": "line", "kind": "quest", "giver": HILDA, "chapter": 1, "quests": [],
             "characters": ["C2"], "day": 2, "hour": 8, "minute": 0, "wall_time": 20.0, "occasion": {}},
            {"fact": "npc_crime", "id": "nc-post", "kind": "theft", "culprit": THIEF, "victim": LOBART},
            {"fact": "vanilla_quest", "quest": "MIS_POST", "to": "success"},
            {"fact": "found_out", "quest": "Q_POST", "npc": LOBART},
        ):
            store.add_fact("A", json.dumps(f))
        assert len(h.showrunner.lines) == 2 and h.quests._has_found_out("Q_POST") is True

        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert len(h.showrunner.lines) == 1
        assert "nc-1" in h.chains._sync_index().npc_crimes_by_id
        assert "nc-post" not in h.chains._sync_index().npc_crimes_by_id
        assert [q["quest"] for q in h.questlog.recent] == ["MIS_PRE"]
        assert h.quests._has_found_out("Q_PRE") is True and h.quests._has_found_out("Q_POST") is False

        # 3. Detach (branch=None) clears views; re-attach restores branch B.
        chron.branch = None
        assert h.showrunner.lines == []
        assert h.chains._sync_index().npc_crimes_by_id == {}
        assert h.questlog.recent == []
        assert h.quests._has_found_out("Q_PRE") is False
        link.receive(Session(type="session", branch="B"))
        assert len(h.showrunner.lines) == 1 and h.quests._has_found_out("Q_PRE") is True

        # 4. Class-level monkeypatch on Chronicle.facts keeps _can_index active (0 facts calls).
        cls_facts_calls = 0
        orig_cls_facts = Chronicle.facts

        def cls_spy(self: Chronicle, kind: str | None = None) -> list[Fact]:
            nonlocal cls_facts_calls
            if self is chron:
                cls_facts_calls += 1
            return orig_cls_facts(self, kind)

        monkeypatch.setattr(Chronicle, "facts", cls_spy)
        assert len(h.showrunner.lines) == 1
        assert "nc-1" in h.chains._sync_index().npc_crimes_by_id
        assert [q["quest"] for q in h.questlog.recent] == ["MIS_PRE"]
        assert h.quests._has_found_out("Q_PRE") is True
        assert cls_facts_calls == 0
        monkeypatch.undo()

        # 5. Malformed rows: direct non-str fact kind + unhashable fields in store.
        for idx_cls in (_ShowrunnerIndex, _ChainsIndex, _QuestLogIndex, _QuestsIndex):
            idx = idx_cls()
            idx.ingest({"fact": ["bad"], "id": "X", "quest": "Q"})

        for row in (
            {"fact": "crime", "kind": "murder", "victim": ["bad"]},
            {"fact": "npc_crime", "id": ["bad"]},
            {"fact": "npc_crime_seen", "crime": ["bad"], "npc": LOBART},
            {"fact": "npc_crime_suspected", "crime": ["bad"], "npc": ["bad"]},
            {"fact": "blamed", "crime": ["bad"], "npc": ["bad"], "id": ["bad"]},
            {"fact": "blame_refuted", "blamed": ["bad"]},
            {"fact": "rumor", "quest": ["bad"], "to": ["bad"], "crime": ["bad"]},
            {"fact": "found_out", "quest": ["bad"]},
        ):
            store.add_fact("B", json.dumps(row))

        assert len(h.showrunner.lines) == 1
        assert "nc-1" in h.chains._sync_index().npc_crimes_by_id
        assert [q["quest"] for q in h.questlog.recent] == ["MIS_PRE"]
        assert h.quests._has_found_out("Q_PRE") is True

        # 6. Chronicle subclass overriding facts() falls back cleanly across all 4 modules.
        sub_store = MemoryStore(":memory:")
        sub_store.ensure_branch("A")
        sub_link = _PerfLink()
        sub_chron = _ChronicleSubclass(sub_link, sub_store)
        sub_h = _make_harness(graph, sub_chron, link=sub_link)
        try:
            for f in (
                {"fact": "line", "kind": "quest", "giver": LOBART, "chapter": 1, "quests": []},
                {"fact": "vanilla_quest", "quest": "MIS_SUB", "to": "success"},
                {"fact": "found_out", "quest": "Q_SUB", "npc": LOBART},
            ):
                sub_store.add_fact("A", json.dumps(f))
            before = sub_chron.override_calls
            assert len(sub_h.showrunner.lines) == 1
            assert sub_h.chains._sync_index() is None
            assert [q["quest"] for q in sub_h.questlog.recent] == ["MIS_SUB"]
            assert sub_h.quests._has_found_out("Q_SUB") is True
            assert sub_chron.override_calls >= before + 3
        finally:
            await _close_harness(sub_h, sub_chron, sub_store)
    finally:
        await _close_harness(h, chron, store)
