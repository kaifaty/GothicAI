from __future__ import annotations

import asyncio
import copy
import json
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai import challenges as challenges_module
from gothic_ai.challenges import CLOSED, Challenges
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.feats import Feats, _FeatsIndex, _Occasion, notable
from gothic_ai.llm.off import OffBackend
from gothic_ai.memory import MemoryStore
from gothic_ai.protocol import NpcRoster, Session
from gothic_ai.social import Social, Tie


class _Link:
    def __init__(self, branch: str = "A") -> None:
        self.listeners: list[Any] = []
        self.session = Session(type="session", branch=branch)
        self.sent: list[Any] = []
        self.state: dict[str, Any] = {"day": 10, "hour": 12, "minute": 0, "vars": {"KAPITEL": 1}}

    async def send(self, message: Any) -> None:
        self.sent.append(message)

    def receive(self, message: Any) -> None:
        if isinstance(message, Session):
            self.session = message
        for listener in list(self.listeners):
            listener(message)

    async def story_state(self, **_kwargs: Any) -> dict[str, Any]:
        return dict(self.state)


class _StubChronicle:
    """Non-Chronicle oracle forcing unindexed `facts()` / `entries()` paths."""

    def __init__(self, link: _Link, branch: str = "A") -> None:
        self.link = link
        self.branch: str | None = branch
        self.on_fact: list[Any] = []
        self.on_entry: list[Any] = []
        self._entries: list[tuple[int, Fact]] = []

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        if kind is None:
            return list(self._entries)
        return [(seq, f) for seq, f in self._entries if f.get("fact") == kind]

    def facts(self, kind: str | None = None) -> list[Fact]:
        return [f for _, f in self.entries(kind)]

    def record(self, fact: Fact) -> int:
        seq = len(self._entries) + 1
        payload = copy.deepcopy(fact)
        self._entries.append((seq, payload))
        for listener in list(self.on_fact):
            listener(payload)
        for listener in list(self.on_entry):
            listener(seq, payload)
        return seq


def _seed(store: MemoryStore, branch: str, stub: _StubChronicle, facts: list[Fact]) -> None:
    for fact in facts:
        seq = store.add_fact(branch, json.dumps(fact, ensure_ascii=False))
        stub._entries.append((seq, copy.deepcopy(fact)))


def _build_feats_dataset() -> list[Fact]:
    facts: list[Fact] = []
    # 2,000+ filler facts (monster kills, non-player deaths, npc intents, unrelated rumors).
    for i in range(1800):
        facts.append({"fact": "npc_intent", "npc": f"NPC_{i % 40}", "plan": str(i)})
    for i in range(150):
        facts.append(
            {"fact": "died", "npc": f"WOLF_{i}", "name": "Волк", "killer": "PLAYER", "monster": True}
        )
    for i in range(100):
        facts.append(
            {
                "fact": "rumor",
                "kind": "found_out",
                "to": f"GOSSIP_{i % 20}",
                "quest": f"OLD_Q_{i}",
            }
        )

    # Hero-visible history exercising every notable() and epilogue branch.
    facts.extend(
        [
            {
                "fact": "crime",
                "id": "C_THEFT_1",
                "kind": "theft",
                "victim": "LOBART",
                "victim_name": "Лобарт",
            },
            {
                "fact": "crime",
                "id": "C_THEFT_2",
                "kind": "theft",
                "victim": "LOBART",
                "victim_name": "Лобарт",
            },
            {
                "fact": "crime",
                "id": "C_LAWFUL",
                "kind": "attack",
                "victim": "BANDIT",
                "lawful_fight": True,
            },
            {"fact": "broken", "promise": "P1", "npc": "HILDA"},
            {"fact": "broken", "debt": "D1", "npc": "HILDA"},
            {"fact": "lie", "quest": "Q_LIE_1", "npc": "LOTAR", "name": "Лотар"},
            {"fact": "claim", "quest": "Q_CLAIM_FALSE", "npc": "LOTAR", "name": "Лотар", "truth": False},
            {"fact": "claim", "quest": "Q_CLAIM_TRUE", "npc": "LOTAR", "name": "Лотар", "truth": True},
            {"fact": "hero_yield", "id": "Y1", "npc": "MALETH"},
            {"fact": "hero_yield", "npc": "MALETH"},  # id is None
            {"fact": "truce", "id": "T1", "npc": "ANDRE"},
            {"fact": "truce", "npc": "ANDRE"},  # id is None
            {"fact": "story_quest_obsolete", "id": "SQ_OBS"},
            {"fact": "story_quest_closed", "id": "SQ_CLS"},
            {"fact": "found_out", "quest": "Q_LIE_1", "npc": "LOTAR", "name": "Лотар", "day": 2},
            {"fact": "caught", "quest": "Q_LIE_1", "npc": "LOTAR", "name": "Лотар", "day": 3},
            {"fact": "caught", "npc": "NONE_NPC", "name": "Никто", "day": 3},  # quest is None
            {"fact": "rumor", "kind": "found_out", "to": "HEARER", "quest": "Q_LIE_1"},
            {"fact": "rumor", "kind": "caught", "to": "NONE_HEARER"},  # quest is None
        ]
    )
    return facts


async def test_feats_parity_at_scale_and_fast_path() -> None:
    dataset = _build_feats_dataset()
    assert len(dataset) >= 2000

    store = MemoryStore(":memory:")
    link_opt, link_ref = _Link("A"), _Link("A")
    chron_opt = Chronicle(link_opt, store)  # type: ignore[arg-type]
    chron_ref = _StubChronicle(link_ref, "A")
    _seed(store, "A", chron_ref, dataset)

    # Build feats & epilogues using exact seeded seqs (3 feats in ch 1, 1 feat in ch 2).
    theft_seq = next(seq for seq, f in chron_ref._entries if f.get("id") == "C_THEFT_1")
    broken_seq = next(seq for seq, f in chron_ref._entries if f.get("promise") == "P1")
    lie_seq = next(seq for seq, f in chron_ref._entries if f.get("fact") == "lie")
    claim_seq = next(seq for seq, f in chron_ref._entries if f.get("quest") == "Q_CLAIM_FALSE")
    disc_seq = next(seq for seq, f in chron_ref._entries if f.get("fact") == "found_out")
    obs_seq = next(seq for seq, f in chron_ref._entries if f.get("fact") == "story_quest_obsolete")
    cls_seq = next(seq for seq, f in chron_ref._entries if f.get("fact") == "story_quest_closed")
    extra_feats = [
        {
            "fact": "feat",
            "id": "F_CH1_1",
            "title": "Первая кража",
            "text": "Украл вещь у Лобарта.",
            "category": "theft",
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
            "trigger": theft_seq,
            "evidence": [theft_seq],
        },
        {
            "fact": "feat",
            "id": "F_CH1_2",
            "title": "Нарушенное слово",
            "text": "Не сдержал обещание Хильде.",
            "category": "word",
            "chapter": 1,
            "day": 2,
            "hour": 8,
            "minute": 0,
            "trigger": broken_seq,
            "evidence": [broken_seq],
        },
        {
            "fact": "feat",
            "id": "F_UNWRITTEN",
            "title": "Ложь Лотару",
            "text": "Соврал о волках.",
            "category": "deceit",
            "chapter": 1,
            "day": 3,
            "hour": 8,
            "minute": 0,
            "trigger": lie_seq,
            "evidence": [lie_seq],
        },
        {
            "fact": "feat",
            "id": "F_WAITING",
            "title": "Второе дело",
            "text": "Ещё один обман.",
            "category": "deceit",
            "chapter": 2,
            "day": 4,
            "hour": 8,
            "minute": 0,
            "trigger": claim_seq,
            "evidence": [claim_seq],
        },
        {
            "fact": "feat_epilogue",
            "feat": "F_WAITING",
            "text": "Позже обман раскрылся.",
            "trigger": disc_seq,
            "npc": "LOTAR",
            "name": "Лотар",
            "quest": "Q_LIE_1",
            "day": 4,
        },
    ]
    _seed(store, "A", chron_ref, extra_feats)

    feats_opt = Feats(link_opt, chron_opt, OffBackend(), gather_s=60)  # type: ignore[arg-type]
    feats_ref = Feats(link_ref, chron_ref, OffBackend(), gather_s=60)  # type: ignore[arg-type]
    try:
        async def cancel_bg() -> None:
            # Cancel ALL tasks across both instances synchronously BEFORE yielding to the event loop,
            # otherwise feats_ref._epilogue_work would execute during the await on feats_opt.
            tasks: list[asyncio.Task[Any]] = []
            for f_obj in (feats_opt, feats_ref):
                if f_obj._epilogue_work is not None:
                    f_obj._epilogue_work.cancel()
                    tasks.append(f_obj._epilogue_work)
                    f_obj._epilogue_work = None
                for task in list(f_obj._toasts):
                    task.cancel()
                    tasks.append(task)
            if tasks:
                await asyncio.gather(*tasks, return_exceptions=True)

        # Cancel background epilogue tasks from __init__ before deterministic sync comparisons.
        await cancel_bg()

        # 1. Exact parity on feats list, epilogue state, and mutation isolation.
        assert feats_opt.feats == feats_ref.feats
        snap = feats_opt.feats
        snap.append({"fact": "feat", "id": "MUTATED"})
        assert feats_opt.feats == feats_ref.feats
        assert feats_opt._epilogue_possible == feats_ref._epilogue_possible is True
        assert feats_opt._epilogue_waiting == feats_ref._epilogue_waiting
        assert feats_opt._epilogue_revealed == feats_ref._epilogue_revealed

        # Attach instance-level spies (mirrors test_feats.py:882 wraps= style!).
        facts_calls = 0
        entries_calls = 0
        since_entries = 0
        orig_facts = chron_opt.facts
        orig_entries = chron_opt.entries
        orig_since = chron_opt.entries_since

        def spy_facts(kind: str | None = None) -> list[Fact]:
            nonlocal facts_calls
            facts_calls += 1
            return orig_facts(kind)

        def spy_entries(kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(kind)

        def spy_since(
            seq: int = 0, kind: str | None = None
        ) -> tuple[str | None, int, list[tuple[int, Fact]]]:
            nonlocal since_entries
            branch, head, new_entries = orig_since(seq, kind)
            since_entries += len(new_entries)
            return branch, head, new_entries

        chron_opt.facts = spy_facts  # type: ignore[method-assign]
        chron_opt.entries = spy_entries  # type: ignore[method-assign]
        chron_opt.entries_since = spy_since  # type: ignore[method-assign]

        # 2. Parity across every notable() branch (including 1st/2nd/3rd/4th repeat & None refs).
        probes: list[Fact] = [
            # 3rd theft on LOBART -> True, 4th -> False!
            {"fact": "crime", "id": "C_THEFT_3", "kind": "theft", "victim": "LOBART"},
            {"fact": "crime", "id": "C_THEFT_4", "kind": "theft", "victim": "LOBART"},
            # Unlawful attack (first pattern distinct from lawful_fight=True) -> True, 2nd -> False!
            {"fact": "crime", "id": "C_UNLAW_1", "kind": "attack", "victim": "BANDIT"},
            {"fact": "crime", "id": "C_UNLAW_2", "kind": "attack", "victim": "BANDIT"},
            # Monster kill -> False; non-player kill -> False; first human kill -> True, 2nd -> False!
            {"fact": "died", "npc": "SNAPPER_1", "killer": "PLAYER", "monster": True},
            {"fact": "died", "npc": "HUMAN_0", "killer": "OTHER", "monster": False},
            {"fact": "died", "npc": "HUMAN_1", "killer": "PLAYER", "monster": False},
            {"fact": "died", "npc": "HUMAN_2", "killer": "PLAYER", "monster": False},
            # quest_outcome: routine vs amended vs pay=none
            {"fact": "quest_outcome", "npc": "LOBART", "how": "done", "pay": "full"},
            {"fact": "quest_outcome", "npc": "LOBART", "how": "amended", "pay": "full"},
            {"fact": "quest_outcome", "npc": "LOBART", "how": "done", "pay": "none"},
            # broken contract (first) vs broken promise (repeat)
            {"fact": "broken", "contract": "K1", "npc": "ANDRE"},
            {"fact": "broken", "promise": "P2", "npc": "ANDRE"},
            # turns: amends/lie_made_good (crime, lie, false claim, miss)
            {"fact": "amends", "npc": "LOBART", "crime": "C_THEFT_1"},
            {"fact": "amends", "npc": "LOBART", "crime": "NO_SUCH_CRIME"},
            {"fact": "lie_made_good", "npc": "LOTAR", "quest": "Q_LIE_1"},
            {"fact": "lie_made_good", "npc": "LOTAR", "quest": "Q_CLAIM_FALSE"},
            {"fact": "lie_made_good", "npc": "LOTAR", "quest": "Q_CLAIM_TRUE"},
            # forgiven (prior crime vs miss)
            {"fact": "forgiven", "npc": "LOBART", "crime": "C_THEFT_1"},
            {"fact": "forgiven", "npc": "LOBART", "crime": "UNKNOWN"},
            # yield_broken & truce_broken (explicit id, None id, unknown id)
            {"fact": "yield_broken", "npc": "MALETH", "yield": "Y1"},
            {"fact": "yield_broken", "npc": "MALETH"},
            {"fact": "yield_broken", "npc": "MALETH", "yield": "Y_MISSING"},
            {"fact": "truce_broken", "npc": "ANDRE", "truce": "T1"},
            {"fact": "truce_broken", "npc": "ANDRE"},
            {"fact": "truce_broken", "npc": "ANDRE", "truce": "T_MISSING"},
            # challenge_met is always notable
            {
                "fact": "challenge_met",
                "challenge": 1,
                "kind": "no_blood",
                "line": 1,
                "people": ["LOBART"],
                "evidence": [obs_seq, cls_seq, lie_seq],
            },
        ]

        # Test every probe after recording (confirming exact n < seq semantics).
        for probe in probes:
            seq_opt = store.add_fact("A", json.dumps(probe, ensure_ascii=False))
            seq_ref = len(chron_ref._entries) + 1
            chron_ref._entries.append((seq_ref, copy.deepcopy(probe)))
            assert seq_opt == seq_ref
            got_opt = feats_opt._is_notable(seq_opt, probe)
            got_ref = notable(seq_ref, probe, chron_ref.entries())
            assert got_opt == got_ref, f"notable mismatch on {probe}"

        # 3. Record 120 monster kills via _on_entry: 0 full scans and O(delta_F) reads!
        since_before_kills = since_entries
        for i in range(120):
            kill = {"fact": "died", "npc": f"M_{i}", "killer": "PLAYER", "monster": True}
            s_opt = store.add_fact("A", json.dumps(kill, ensure_ascii=False))
            chron_ref._entries.append((s_opt, copy.deepcopy(kill)))
            feats_opt._on_entry(s_opt, kill)
        # Monster kills short-circuit before touching the index!
        assert since_entries == since_before_kills

        # 4. hero_talk() parity both with active epilogues and without pending epilogues.
        feats_opt.hero_talk("hearer")
        feats_ref.hero_talk("hearer")
        assert feats_opt._known_disclosures == feats_ref._known_disclosures
        assert disc_seq in feats_opt._known_disclosures
        # Cancel background epilogue/toast tasks spawned by hero_talk so later awaits stay deterministic.
        await cancel_bg()

        # Also test common-case hero_talk when no epilogues are pending (including None-quest rumor).
        feats_opt._epilogue_possible = feats_ref._epilogue_possible = False
        feats_opt._epilogue_waiting = feats_ref._epilogue_waiting = []
        feats_opt._epilogue_revealed = feats_ref._epilogue_revealed = []
        feats_opt._known_disclosures.clear()
        feats_ref._known_disclosures.clear()
        for speaker in ("hearer", "none_hearer", "none_npc", "stranger"):
            for _ in range(10):
                feats_opt.hero_talk(speaker)
                feats_ref.hero_talk(speaker)
        assert feats_opt._known_disclosures == feats_ref._known_disclosures

        # 5. NpcRoster ticks without pending epilogues do 0 chronicle reads.
        since_before_roster = since_entries
        for tick in range(25):
            link_opt.receive(NpcRoster(type="npc_roster", t=tick, npcs=[]))
        assert since_entries == since_before_roster

        # 6. _budget() parity across chapter limit, cooldown, challenge_met bypass, used evidence.
        challenge_seq = next(seq for seq, f in chron_ref._entries if f.get("fact") == "challenge_met")
        for state in (
            {"day": 4, "hour": 9, "minute": 0, "vars": {"KAPITEL": 1}},  # 3 feats in ch 1 -> limit
            {"day": 4, "hour": 9, "minute": 0, "vars": {"KAPITEL": 2}},  # < 1440 min since last feat
            {"day": 6, "hour": 9, "minute": 0, "vars": {"KAPITEL": 2}},  # passes for new seq
        ):
            for probe_seq in (999999, challenge_seq, lie_seq):
                assert feats_opt._budget(probe_seq, state) == feats_ref._budget(probe_seq, state)

        # 7. _consider() window parity for challenge_met (includes story_quest_obsolete/closed!).
        captured: list[str] = []

        async def capture_propose(brief: str, **_kwargs: Any) -> None:
            captured.append(brief)
            return None

        feats_opt.model.propose = capture_propose  # type: ignore[method-assign]
        feats_ref.model.propose = capture_propose  # type: ignore[method-assign]
        link_opt.state = {"day": 10, "hour": 12, "minute": 0, "vars": {"KAPITEL": 2}}
        link_ref.state = dict(link_opt.state)
        ch_fact = next(f for _, f in chron_ref._entries if f.get("fact") == "challenge_met")
        await feats_opt._consider(_Occasion(challenge_seq, ch_fact, 0.0), feats_opt._generation)
        await feats_ref._consider(_Occasion(challenge_seq, ch_fact, 0.0), feats_ref._generation)
        assert len(captured) == 2
        assert captured[0] == captured[1]
        assert f"#{obs_seq} story_quest_obsolete" in captured[0]
        assert f"#{cls_seq} story_quest_closed" in captured[0]

        # ZERO full Chronicle.facts() or Chronicle.entries() scans across the entire steady-state run!
        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 200
    finally:
        await feats_opt.close()
        await feats_ref.close()
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        store.close()


async def test_feats_branch_rollback_direct_store_and_malformed() -> None:
    store = MemoryStore(":memory:")
    link = _Link("A")
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    feats = Feats(link, chron, OffBackend(), gather_s=60)  # type: ignore[arg-type]
    try:
        c1_seq = chron.record({"fact": "crime", "id": "C1", "kind": "theft", "victim": "LOBART"})
        chron.record(
            {
                "fact": "feat",
                "id": "F1",
                "title": "Первая",
                "text": "Первая запись.",
                "category": "theft",
                "chapter": 1,
                "day": 1,
                "hour": 8,
                "minute": 0,
                "trigger": c1_seq,
                "evidence": [c1_seq],
            }
        )
        saved_seq = store.head("A")
        assert [f["id"] for f in feats.feats] == ["F1"]

        # Direct MemoryStore.add_fact is picked up immediately.
        store.add_fact(
            "A",
            json.dumps(
                {
                    "fact": "feat",
                    "id": "F2",
                    "title": "Вторая",
                    "text": "Вторая запись.",
                    "category": "blood",
                    "chapter": 1,
                    "day": 3,
                    "hour": 8,
                    "minute": 0,
                    "trigger": 999,
                    "evidence": [999],
                }
            ),
        )
        assert [f["id"] for f in feats.feats] == ["F1", "F2"]

        # CoW branch rollback drops F2 cleanly.
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert [f["id"] for f in feats.feats] == ["F1"]

        # branch=None resets without crashing.
        chron.branch = None
        assert feats.feats == []
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert [f["id"] for f in feats.feats] == ["F1"]

        # Unit-check _FeatsIndex non-str fact guard directly (Chronicle._ingest requires hashable fact kind).
        probe_idx = _FeatsIndex()
        probe_idx.ingest(1, {"fact": ["bad"]})
        assert not probe_idx.feats and not probe_idx.notable_dirty

        # Malformed surrender status: safely non-hero-visible without crashing Feats or unrelated queries.
        bad_surrender_seq = store.add_fact("B", json.dumps({"fact": "surrender", "status": ["bad"]}))
        assert [f["id"] for f in feats.feats] == ["F1"]
        assert feats._budget(500, {"day": 5, "hour": 8, "minute": 0, "vars": {"KAPITEL": 1}}) is None
        assert feats._is_notable(bad_surrender_seq, {"fact": "surrender", "status": ["bad"]}) is False

        # Malformed broken (missing promise/debt/contract): sets notable_dirty while unrelated
        # queries stay healthy, and _is_notable falls back to notable() raising StopIteration.
        bad_broken_seq = store.add_fact("B", json.dumps({"fact": "broken", "npc": "LOBART"}))
        assert [f["id"] for f in feats.feats] == ["F1"]
        assert feats._budget(500, {"day": 5, "hour": 8, "minute": 0, "vars": {"KAPITEL": 1}}) is None
        with pytest.raises(StopIteration):
            feats._is_notable(bad_broken_seq, {"fact": "broken", "npc": "LOBART"})
    finally:
        await feats.close()
        if chron._background:
            await asyncio.gather(*chron._background)
        store.close()


def _make_book(chronicle: Any) -> Any:
    def progress(quest: str) -> Any:
        state = "open"
        for fact in chronicle.facts():
            for ending in CLOSED:
                if fact.get("id") == quest and fact.get("fact") == f"story_quest_{ending}":
                    state = ending
        return SimpleNamespace(state=state)

    return SimpleNamespace(chronicle=chronicle, progress=progress)


def _make_closed_book(closed_quests: set[str]) -> Any:
    return SimpleNamespace(
        progress=lambda q: SimpleNamespace(state="done" if q in closed_quests else "open")
    )


async def test_challenges_parity_at_scale_and_fast_path(monkeypatch: pytest.MonkeyPatch) -> None:
    store = MemoryStore(":memory:")
    link_opt, link_ref = _Link("A"), _Link("A")
    chron_opt = Chronicle(link_opt, store)  # type: ignore[arg-type]
    chron_ref = _StubChronicle(link_ref, "A")

    # Seed 2,100 filler facts first so O(F) scans would be immediately visible.
    filler: list[Fact] = [
        {"fact": "paid", "quest": f"FILL_{i}", "npc": f"NPC_{i % 50}", "gold": 5} for i in range(1900)
    ]
    filler.extend(
        {"fact": "died", "npc": f"WOLF_{i}", "killer": "PLAYER", "monster": True} for i in range(200)
    )
    _seed(store, "A", chron_ref, filler)

    # First verify _check() with 0 open challenges does 0 full scans!
    book_zero = _make_closed_book(set())
    obs_zero = Challenges(chron_opt, book_zero)  # type: ignore[arg-type]
    try:
        if obs_zero._pending is not None:
            obs_zero._pending.cancel()
            obs_zero._pending = None
        obs_zero._check()  # warm index once
        entries_calls = 0
        facts_calls = 0
        orig_entries = chron_opt.entries
        orig_facts = chron_opt.facts

        def spy_entries(kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(kind)

        def spy_facts(kind: str | None = None) -> list[Fact]:
            nonlocal facts_calls
            facts_calls += 1
            return orig_facts(kind)

        chron_opt.entries = spy_entries  # type: ignore[method-assign]
        chron_opt.facts = spy_facts  # type: ignore[method-assign]
        for i in range(50):
            s = store.add_fact("A", json.dumps({"fact": "died", "npc": f"M_{i}", "killer": "PLAYER"}))
            chron_ref._entries.append((s, {"fact": "died", "npc": f"M_{i}", "killer": "PLAYER"}))
            obs_zero._check()
        assert entries_calls == 0 and facts_calls == 0
        chron_opt.entries = orig_entries  # type: ignore[method-assign]
        chron_opt.facts = orig_facts  # type: ignore[method-assign]
    finally:
        obs_zero.close()

    # Now build rich multi-challenge dataset covering all 4 kinds + closing/post-close edge cases.
    line_seq = store.add_fact("A", json.dumps({"fact": "line", "giver": "GIVER", "quests": ["Q1", "Q2"]}))
    chron_ref._entries.append((line_seq, {"fact": "line", "giver": "GIVER", "quests": ["Q1", "Q2"]}))

    def add_both(fact: Fact) -> int:
        s = store.add_fact("A", json.dumps(fact, ensure_ascii=False))
        chron_ref._entries.append((s, copy.deepcopy(fact)))
        return s

    ch_nb_met = add_both(
        {
            "fact": "challenge",
            "kind": "no_blood",
            "line": line_seq,
            "quests": ["Q1", "Q2"],
            "people": ["GIVER", "FRIEND"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_nr_met = add_both(
        {
            "fact": "challenge",
            "kind": "no_reward",
            "line": line_seq,
            "quests": ["Q1", "Q2"],
            "people": ["GIVER", "FRIEND"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_sk_met = add_both(
        {
            "fact": "challenge",
            "kind": "secret_kept",
            "line": line_seq,
            "quests": ["Q1", "Q2"],
            "people": ["GIVER", "FRIEND"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_mc_met = add_both(
        {
            "fact": "challenge",
            "kind": "mercy",
            "line": line_seq,
            "quests": ["Q1", "Q2"],
            "people": ["GIVER", "FRIEND"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_nb_fail = add_both(
        {
            "fact": "challenge",
            "kind": "no_blood",
            "line": line_seq,
            "quests": ["Q3"],
            "people": ["VICTIM_X"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_sk_fail = add_both(
        {
            "fact": "challenge",
            "kind": "secret_kept",
            "line": line_seq,
            "quests": ["Q4"],
            "people": ["GIVER"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_nr_fail = add_both(
        {
            "fact": "challenge",
            "kind": "no_reward",
            "line": line_seq,
            "quests": ["Q5"],
            "people": ["GIVER"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_mc_fail = add_both(
        {
            "fact": "challenge",
            "kind": "mercy",
            "line": line_seq,
            "quests": ["Q6"],
            "people": ["NO_MERCY_NPC"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )
    ch_empty = add_both(
        {
            "fact": "challenge",
            "kind": "no_blood",
            "line": line_seq,
            "quests": [],
            "people": ["GIVER"],
            "chapter": 1,
            "day": 1,
            "hour": 8,
            "minute": 0,
        }
    )

    # Events: multiple terminal facts for Q1 before Q2 closes (closing["Q1"] must be 2nd terminal!).
    add_both({"fact": "lie", "quest": "Q1", "npc": "GIVER"})
    add_both({"fact": "surrender", "npc": "FRIEND", "status": "spared"})
    add_both({"fact": "story_quest_done", "id": "Q1"})
    q1_second_terminal = add_both({"fact": "story_quest_closed", "id": "Q1"})
    add_both({"fact": "quest_outcome", "quest": "Q1", "how": "done", "pay": "none"})
    add_both({"fact": "story_quest_done", "id": "Q2"})
    # Post-close outcome on Q2 MUST still be collected in outcomes/evidence!
    q2_post_outcome = add_both({"fact": "quest_outcome", "quest": "Q2", "how": "dropped", "pay": "none"})
    # Post-close kill of FRIEND MUST NOT violate ch_nb_met!
    add_both({"fact": "died", "npc": "FRIEND", "killer": "PLAYER"})
    # Violations & failed-at-close lines:
    add_both({"fact": "died", "npc": "VICTIM_X", "killer": "PLAYER"})
    add_both({"fact": "caught", "quest": "Q4", "npc": "GIVER"})
    add_both({"fact": "quest_outcome", "quest": "Q5", "how": "done", "pay": "full"})
    add_both({"fact": "story_quest_done", "id": "Q6"})

    closed_set = {"Q1", "Q2", "Q6"}
    book_opt = _make_closed_book(closed_set)
    book_ref = _make_closed_book(closed_set)
    social_gate = asyncio.Event()
    social_started = asyncio.Event()

    async def slow_social() -> Social:
        social_started.set()
        await social_gate.wait()
        s = Social([])
        s.ties["GIVER"] = {"FRIEND": Tie([(8 * 60, 10 * 60)])}
        s.names = {"GIVER": "Заказчик", "FRIEND": "Друг"}
        return s

    obs_opt = Challenges(chron_opt, book_opt, social=slow_social)  # type: ignore[arg-type]
    obs_ref = Challenges(chron_ref, book_ref, social=slow_social)  # type: ignore[arg-type]
    try:
        # Cancel initial scheduled _check so we run it explicitly under spies.
        if obs_opt._pending is not None:
            obs_opt._pending.cancel()
            obs_opt._pending = None
        if obs_ref._pending is not None:
            obs_ref._pending.cancel()
            obs_ref._pending = None

        entries_calls = 0
        facts_calls = 0
        orig_entries = chron_opt.entries
        orig_facts = chron_opt.facts

        def spy_entries(kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(kind)

        def spy_facts(kind: str | None = None) -> list[Fact]:
            nonlocal facts_calls
            facts_calls += 1
            return orig_facts(kind)

        chron_opt.entries = spy_entries  # type: ignore[method-assign]
        chron_opt.facts = spy_facts  # type: ignore[method-assign]

        obs_opt._check()
        obs_ref._check()
        # Running a second _check() is idempotent and does 0 full scans.
        obs_opt._check()
        obs_ref._check()

        # Verify _hint() pre-await & post-await re-sync dedup with 0 full scans!
        monkeypatch.setattr(challenges_module, "_chance", lambda *_: 0.0)
        ch_fact = next(f for seq, f in chron_ref._entries if seq == ch_nb_met)
        hint_task = asyncio.create_task(obs_opt._hint(ch_nb_met, ch_fact))
        await social_started.wait()
        # Another task records a hint while slow_social() is awaited -> post-await re-sync skips duplicate!
        chron_opt.record({"fact": "challenge_hint", "challenge": ch_nb_met, "kind": "no_blood"})
        social_gate.set()
        await hint_task

        # ZERO full Chronicle.entries() / Chronicle.facts() calls across _check() and _hint()!
        assert entries_calls == 0
        assert facts_calls == 0

        chron_opt.entries = orig_entries  # type: ignore[method-assign]
        chron_opt.facts = orig_facts  # type: ignore[method-assign]

        assert chron_opt.facts("challenge_met") == chron_ref.facts("challenge_met")
        assert chron_opt.facts("challenge_failed") == chron_ref.facts("challenge_failed")
        assert len(chron_opt.facts("challenge_hint")) == 1

        met_by_ch = {f["challenge"]: f for f in chron_opt.facts("challenge_met")}
        fail_by_ch = {f["challenge"]: f for f in chron_opt.facts("challenge_failed")}
        assert set(met_by_ch) == {ch_nb_met, ch_nr_met, ch_sk_met, ch_mc_met}
        assert set(fail_by_ch) == {ch_nb_fail, ch_sk_fail, ch_nr_fail, ch_mc_fail}
        assert ch_empty not in met_by_ch and ch_empty not in fail_by_ch
        # Confirm closing["Q1"] used 2nd terminal seq AND post-close outcome is included!
        assert q1_second_terminal in met_by_ch[ch_nb_met]["evidence"]
        assert q2_post_outcome in met_by_ch[ch_nb_met]["evidence"]
        assert fail_by_ch[ch_nb_fail]["why"] == "died"
        assert fail_by_ch[ch_sk_fail]["why"] == "caught"
        assert fail_by_ch[ch_nr_fail]["why"] == "quest_outcome"
        assert fail_by_ch[ch_mc_fail]["why"] == "no_mercy"
    finally:
        obs_opt.close()
        obs_ref.close()
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        store.close()


async def test_challenges_branch_rollback_direct_store_and_malformed() -> None:
    store = MemoryStore(":memory:")
    link = _Link("A")
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    book = _make_book(chron)
    obs = Challenges(chron, book)  # type: ignore[arg-type]
    try:
        def run_check() -> None:
            if obs._pending is not None:
                obs._pending.cancel()
                obs._pending = None
            obs._check()

        line_seq = chron.record({"fact": "line", "giver": "GIVER", "quests": ["Q1"]})
        ch_seq = chron.record(
            {
                "fact": "challenge",
                "kind": "no_blood",
                "line": line_seq,
                "quests": ["Q1"],
                "people": ["GIVER", "FRIEND"],
                "chapter": 1,
                "day": 1,
                "hour": 8,
                "minute": 0,
            }
        )
        saved_seq = store.head("A")

        # Direct MemoryStore.add_fact closes Q1 -> _check() immediately records challenge_met.
        store.add_fact("A", json.dumps({"fact": "story_quest_done", "id": "Q1"}))
        run_check()
        assert len(chron.facts("challenge_met")) == 1
        assert chron.facts("challenge_met")[0]["challenge"] == ch_seq

        # CoW branch rollback to saved_seq re-opens the challenge on branch B!
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        run_check()
        assert chron.facts("challenge_met") == []
        assert chron.facts("challenge_failed") == []

        # On branch B, killing FRIEND fails the re-opened challenge cleanly.
        store.add_fact("B", json.dumps({"fact": "died", "npc": "FRIEND", "killer": "PLAYER"}))
        run_check()
        assert len(chron.facts("challenge_failed")) == 1
        assert chron.facts("challenge_failed")[0]["why"] == "died"

        # Malformed unhashable challenge_hint marks index dirty and falls back cleanly without crashing.
        store.add_fact("B", json.dumps({"fact": "challenge_hint", "challenge": ["bad"]}))
        run_check()
        assert len(chron.facts("challenge_failed")) == 1
    finally:
        obs.close()
        if chron._background:
            await asyncio.gather(*chron._background)
        store.close()
