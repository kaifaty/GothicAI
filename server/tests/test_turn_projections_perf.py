"""EXPLAIN, parity, rollback, and O(delta_F) contract tests for #3098 turn projections."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.chronicle import Chronicle
from gothic_ai.contracts import GOLD, Contracts, Give, Stash
from gothic_ai.deal_models import Deal, Debt, Later
from gothic_ai.deals import Deals
from gothic_ai.journal import Journal
from gothic_ai.memory import PATCHES, MemoryStore
from gothic_ai.npc_cheat import breach, dishonest_intents, has_breach
from gothic_ai.protocol import Session
from gothic_ai.purse import Purse
from gothic_ai.trust import Trust

LOBART = "BAU_950_LOBART"
HILDA = "BAU_951_HILDA"
VINO = "BAU_952_VINO"
VATRAS = "VLK_439_VATRAS"
ANDRE = "MIL_311_ANDRE"
NPCS = (LOBART, HILDA, VINO, VATRAS, ANDRE)


class _FakeLink:
    def __init__(self, branch: str = "A") -> None:
        self.listeners: list[Any] = []
        self.session: Session | None = Session(type="session", branch=branch)
        self.sent: list[Any] = []
        self.world_generation = 0

    async def send(self, msg: Any) -> None:
        self.sent.append(msg)

    def emit(self, msg: Any) -> None:
        if isinstance(msg, Session):
            self.session = msg
        for listener in list(self.listeners):
            listener(msg)


class _StubDialogue:
    def __init__(self) -> None:
        self.journal = Journal()
        self.personas = SimpleNamespace(cards={})
        self.remembered: list[tuple[str, str, str]] = []

    def remember(self, npc: str, name: str, text: str) -> None:
        self.remembered.append((npc, name, text))


class _StubChronicle:
    """Non-Chronicle baseline wrapper exercising unindexed fallback paths."""

    def __init__(self, facts: list[dict[str, Any]], *, cheat: bool = True) -> None:
        self._facts = [dict(f) for f in facts]
        self.on_fact: list[Any] = []
        self.branch: str | None = "REF"
        self.npc_cheat_enabled = cheat

    def facts(self, kind: str | None = None) -> list[dict[str, Any]]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]

    def record(self, fact: dict[str, Any]) -> None:
        self._facts.append(dict(fact))


def _seed_facts(store: MemoryStore, branch: str, facts: list[dict[str, Any]]) -> None:
    for fact in facts:
        store.add_fact(branch, json.dumps(fact, ensure_ascii=False))


def _stash_purse_data() -> dict[str, Any]:
    return {
        "stash": {
            LOBART: [{"item": GOLD, "count": 500}, {"item": "ITFO_BREAD", "count": 20}],
            HILDA: [{"item": GOLD, "count": 300}, {"item": "ITFO_MILK", "count": 10}],
            VINO: [{"item": "ITFO_WINE", "count": 15}],
        },
        "purse": {
            LOBART: {"asked": True, "gift": 120, "loan": 200},
            HILDA: {"asked": False, "gift": 80, "loan": 100},
        },
    }


def _build_turn_dataset(filler_count: int = 1850) -> list[dict[str, Any]]:
    """Build mixed chronicle facts exercising Trust, Deals, Stash, Purse, and npc_cheat."""
    facts: list[dict[str, Any]] = []

    for i in range(30):
        npc = NPCS[i % len(NPCS)]
        other = NPCS[(i + 1) % len(NPCS)]
        quest = f"MIS_TURN_{i}"

        # Put title AFTER found_out on even i to exercise retroactive _titles lookup.
        if i % 2 == 1:
            facts.append({"fact": "quest", "id": quest, "title": f"Quest {i}"})

        if i % 3 == 0:
            facts.append({
                "fact": "found_out",
                "npc": npc,
                "name": npc,
                "quest": quest,
                "how": "checked",
                **({"title": f"Lie {i}"} if i % 6 == 0 else {}),
                "day": 1,
            })
        elif i % 3 == 1:
            facts.append({
                "fact": "caught",
                "npc": npc,
                "name": npc,
                "quest": quest,
                "title": f"Caught {i}",
                "said": i % 2 == 0,
                "day": 1,
            })
        else:
            facts.append({"fact": "claim", "npc": npc, "quest": quest, "title": f"Truth {i}", "truth": True})
            facts.append({"fact": "claim", "npc": npc, "quest": quest, "title": f"False {i}", "truth": False})

        if i % 2 == 0:
            facts.append({"fact": "quest", "id": quest, "title": f"Late Title {i}"})

        # Non-PLAYER rumor (must be ignored by Trust and Deals.lies_of) + PLAYER rumor.
        facts.append({
            "fact": "rumor",
            "subject": VINO,
            "kind": "found_out",
            "quest": quest,
            "about": other,
            "about_name": other,
            "from": other,
            "from_name": other,
            "to": npc,
            "hops": 1,
            "title": f"Ignored {i}",
            "day": 2,
        })
        facts.append({
            "fact": "rumor",
            "subject": "PLAYER",
            "kind": "broken" if i % 4 == 0 else ("caught" if i % 4 == 1 else "found_out"),
            "quest": f"meet-{i}" if i % 8 == 0 else quest,
            "about": other,
            "about_name": other,
            "from": other,
            "from_name": other,
            "to": npc,
            "hops": 2 if i % 2 == 0 else 1,
            "title": f"Rumor {i}",
            "day": 2,
        })

        # Amends (both npc == to and npc != to; crime amends ignored by Trust).
        if i % 5 == 0:
            facts.append({
                "fact": "amends",
                "npc": npc,
                "to": npc if i % 10 == 0 else other,
                "quest": quest,
                "about": npc,
                "lie": f"found_out:{npc}:{quest}",
                "gold": 25 if i % 10 == 0 else 0,
            })
            facts.append({
                "fact": "amends",
                "npc": npc,
                "to": other,
                "crime": f"cr_{i}",
                "gold": 50,
            })

        # Deals with forgive (lie + crime:), silence, stash consumption, gifts, and npc_later.
        deal_id = f"deal_t_{i}"
        facts.append({
            "fact": "deal",
            "deal": deal_id,
            "npc": npc,
            "name": npc,
            "gold": 15 if i % 4 == 0 else 0,
            "forgive": [f"caught:{npc}:{quest}", f"crime:cr_{i}"] if i % 3 == 1 else [],
            "silence": [f"found_out:{other}:{quest}"] if i % 4 == 0 else [],
            "npc_gives": [
                {"item": GOLD, "count": 10, "stash": 5 if npc in (LOBART, HILDA) else 0},
                {"item": "ITFO_BREAD", "count": 1, "stash": 1 if npc == LOBART else 0},
            ],
            "hero_gives": [{"item": GOLD, "count": 4}] if i % 2 == 0 else [],
            "later": [],
            **({
                "npc_later": {
                    "items": [{"item": GOLD, "count": 8, "name": "gold"}],
                    "day": 3,
                }
            } if i % 6 == 0 else {}),
        })

        if i % 6 == 0:
            facts.append({
                "fact": "npc_intent",
                "deal": deal_id,
                "npc": npc,
                "keeps": i % 12 != 0,
                "how": ["silence", "npc_later"],
                "why": "dishonesty" if i % 12 == 0 else "honesty",
            })
            if i % 12 == 0:
                facts.append({
                    "fact": "npc_broken",
                    "deal": deal_id,
                    "npc": npc,
                    "how": "unpaid",
                })

        if i % 7 == 0:
            facts.append({
                "fact": "contract_paid",
                "npc": LOBART,
                "gives": [{"item": "ITFO_BREAD", "count": 2, "stash": 2}],
            })
            facts.append({
                "fact": "npc_later_paid",
                "npc": HILDA,
                "deal": f"later_paid_{i}",
                "gives": [{"item": "ITFO_MILK", "count": 1, "stash": 1}],
            })

        if i % 5 == 2:
            facts.append({
                "fact": "broken",
                "npc": npc,
                "promise": "meet" if i % 10 == 2 else "debt",
                "what": f"item_{i}",
            })

        if i % 6 == 3:
            cid = f"vouch_cr_{i}"
            facts.append({"fact": "gate_vouch_broken", "npc": npc, "crime": cid})
            # Crime appears AFTER gate_vouch_broken to test retroactive crime_kind resolution.
            facts.append({"fact": "crime", "id": cid, "kind": "theft", "victim": other, "day": 2})

    for i in range(filler_count):
        facts.append({"fact": "belief", "npc": LOBART, "key": f"turn_fill_{i}", "value": i})

    return facts


def test_memory_facts_since_uses_events_by_npc_index_and_fastpath():
    store = MemoryStore(":memory:")
    store.ensure_branch("A")
    store.add_fact("A", json.dumps({"fact": "quest", "id": "Q1"}))
    store.add_patch("A", json.dumps({"op": "noop"}))

    # 1. Verify SQLite EXPLAIN QUERY PLAN uses events_by_npc for facts_since, facts, and patches.
    plan_since = " ".join(
        str(row[3])
        for row in store._db.execute(
            "EXPLAIN QUERY PLAN SELECT seq, content FROM events "
            "WHERE branch=? AND npc=? AND kind='fact' AND seq>? AND seq<=? ORDER BY seq",
            ("A", PATCHES, 0, 100),
        ).fetchall()
    )
    assert "events_by_npc" in plan_since

    plan_slice = " ".join(
        str(row[3])
        for row in store._db.execute(
            "EXPLAIN QUERY PLAN SELECT content FROM events "
            "WHERE branch=? AND npc IN (?) AND kind=? AND seq>? AND seq<=? ORDER BY seq",
            ("A", PATCHES, "fact", 0, 100),
        ).fetchall()
    )
    assert "events_by_npc" in plan_slice

    # 2. Seed 10,000 interleaved non-fact NPC events after the last fact on branch A.
    first_facts = store.facts_since("A", 0)
    assert len(first_facts) == 1
    head_fact_seq = first_facts[-1][0]
    assert store._no_facts_after["A"] == head_fact_seq

    with store._tx():
        base_seq = store.head("A")
        before_changes = store._db.total_changes
        rows = [
            ("A", base_seq + i, LOBART, "seen", None, f'{{"i":{i}}}', None, None, 0.0)
            for i in range(1, 10_001)
        ]
        store._db.executemany(
            "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            rows,
        )
        # Keep tracked_changes aligned only via public append below; raw bulk write invalidates cache once.
        assert store._db.total_changes > before_changes

    # After bulk raw SQL insert, first facts_since() refreshes via events_by_npc and re-arms fast-path.
    assert store.facts_since("A", head_fact_seq) == []
    assert store._no_facts_after["A"] == head_fact_seq

    # Subsequent public non-fact writes keep the fast-path armed with zero SQL scans on facts_since().
    store.append("A", LOBART, "user", "hello")
    store.add_seen("A", HILDA, '{"who":"HERO"}')
    store.set_intent("A", LOBART, '{"attitude":"neutral"}')
    store.add_chest("A", LOBART, '{"chest":"C1"}')
    assert store._db.total_changes == store._tracked_changes
    assert store._no_facts_after["A"] == head_fact_seq
    assert store.facts_since("A", head_fact_seq) == []

    # 3. Recording a new fact invalidates branch A and is seen immediately.
    new_seq = store.add_fact("A", json.dumps({"fact": "quest", "id": "Q2"}))
    assert "A" not in store._no_facts_after
    added = store.facts_since("A", head_fact_seq)
    assert [s for s, _ in added] == [new_seq]
    assert len(store.facts("A")) == 2
    assert len(store.patches("A")) == 1

    # 4. CoW branch rollback isolates parent/child watermarks cleanly.
    store.ensure_branch("B", "A", head_fact_seq)
    b_facts = store.facts_since("B", 0)
    assert len(b_facts) == 1 and json.loads(b_facts[0][1])["id"] == "Q1"
    store.add_fact("A", json.dumps({"fact": "quest", "id": "Q3_PARENT_ONLY"}))
    assert store.facts_since("B", b_facts[-1][0]) == []
    b_new = store.add_fact("B", json.dumps({"fact": "quest", "id": "Q4_CHILD_ONLY"}))
    assert [s for s, _ in store.facts_since("B", b_facts[-1][0])] == [b_new]
    assert all("Q4_CHILD_ONLY" not in c for c in store.facts("A"))

    # 5. Direct raw SQL fact write breaks total_changes and is immediately visible.
    raw_seq = store.head("B") + 1
    store._db.execute(
        "INSERT INTO events (branch, seq, npc, kind, role, content, covers, game_time, created) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        ("B", raw_seq, PATCHES, "fact", None, json.dumps({"fact": "quest", "id": "Q5_RAW"}), None, None, 0.0),
    )
    assert [s for s, _ in store.facts_since("B", b_new)] == [raw_seq]
    store.close()


def test_memory_facts_since_file_db_sees_second_writer_immediately(tmp_path):
    db_path = tmp_path / "shared_memory.db"
    reader = MemoryStore(db_path)
    writer = MemoryStore(db_path)
    try:
        reader.ensure_branch("A")
        s1 = reader.add_fact("A", json.dumps({"fact": "quest", "id": "Q1"}))
        assert [s for s, _ in reader.facts_since("A", 0)] == [s1]
        assert reader.facts_since("A", s1) == []

        # Independent SQLite connection writes non-fact noise + a new fact.
        writer.add_seen("A", LOBART, '{"who":"HERO"}')
        s2 = writer.add_fact("A", json.dumps({"fact": "quest", "id": "Q2_OTHER_CONN"}))
        assert [s for s, _ in reader.facts_since("A", s1)] == [s2]
    finally:
        writer.close()
        reader.close()


def _assert_all_turn_parity(
    chronicle: Chronicle,
    deals: Deals,
    stash: Stash,
    purse: Purse,
    *,
    stash_data: dict[str, Any],
) -> None:
    raw = chronicle.facts()
    cheat = getattr(chronicle, "npc_cheat_enabled", True)
    ref_chronicle = _StubChronicle(raw, cheat=cheat)
    ref_link = _FakeLink("REF")
    ref_deals = Deals(ref_link, _StubDialogue(), ref_chronicle, cheat=deals.cheat)  # type: ignore[arg-type]
    ref_chronicle.npc_cheat_enabled = cheat
    ref_deals.stash = Stash(ref_chronicle, path=None, data=stash_data)  # type: ignore[arg-type]
    ref_deals.purse = Purse(ref_chronicle, path=None, data=stash_data)  # type: ignore[arg-type]
    ref_deals.contracts = Contracts(
        ref_link, _StubDialogue(), ref_chronicle, ref_deals.stash  # type: ignore[arg-type]
    )

    trust = Trust(chronicle)
    ref_trust = Trust(ref_chronicle)  # type: ignore[arg-type]

    for npc in NPCS:
        # Both reused and ephemeral Trust(chronicle) must match unindexed oracle bit-for-bit.
        assert trust.of(npc) == ref_trust.of(npc)
        assert Trust(chronicle).of(npc) == ref_trust.of(npc)
        assert trust.situation(npc) == ref_trust.situation(npc)
        assert trust.broken(npc) == ref_trust.broken(npc)

        # Deals.lies_of() must match and return fresh mutable containers.
        known, forgiven, silent = deals.lies_of(npc)
        r_known, r_forgiven, r_silent = ref_deals.lies_of(npc)
        assert known == r_known
        assert list(known.keys()) == list(r_known.keys())
        assert forgiven == r_forgiven
        assert silent == r_silent
        forgiven.add("MUTATED_SENTINEL")
        silent.add("MUTATED_SENTINEL")
        _, forgiven_after, silent_after = deals.lies_of(npc)
        assert "MUTATED_SENTINEL" not in forgiven_after
        assert "MUTATED_SENTINEL" not in silent_after

        # Deals.situation(), Stash.left(), Stash.text(), Contracts.situation().
        assert deals.situation(npc) == ref_deals.situation(npc)
        assert stash.left(npc) == ref_deals.stash.left(npc)
        assert stash.text(npc) == ref_deals.stash.text(npc)
        assert deals.contracts.situation(npc) == ref_deals.contracts.situation(npc)

        # npc_cheat helpers.
        assert dishonest_intents(chronicle, npc) == dishonest_intents(
            ref_chronicle, npc  # type: ignore[arg-type]
        )

    for i in range(0, 30, 6):
        did = f"deal_t_{i}"
        assert has_breach(chronicle, did, "unpaid") == has_breach(
            ref_chronicle, did, "unpaid"  # type: ignore[arg-type]
        )

    # Purse.error() across asked -> gift -> loan checks.
    for npc, words in ((LOBART, ("дай золота",)), (LOBART, ("привет",)), (HILDA, ())):
        for gift_amt, loan_amt in ((10, 0), (150, 0), (0, 250)):
            deal = Deal(
                id="probe",
                npc=npc,
                name=npc,
                version=1,
                npc_gives=(Give(GOLD, gift_amt + loan_amt, "Gold"),) if (gift_amt + loan_amt) else (),
                hero_gives=(),
                later=(Later(Give(GOLD, loan_amt, "Gold"), due=3),) if loan_amt else (),
            )
            debts = [Debt("old_d", npc, npc, Give(GOLD, 20, "Gold"), due=3)]
            assert purse.error(deal, debts, words) == ref_deals.purse.error(deal, debts, words)


async def test_scale_2000_facts_turn_projections_parity_and_o_delta_f():
    store = MemoryStore(":memory:")
    link = _FakeLink("A")
    chronicle = Chronicle(link, store)  # type: ignore[arg-type]
    facts = _build_turn_dataset(1850)
    assert len(facts) >= 2000
    _seed_facts(store, "A", facts)

    stash_data = _stash_purse_data()
    deals = Deals(link, _StubDialogue(), chronicle, cheat=True)  # type: ignore[arg-type]
    deals.stash = Stash(chronicle, path=None, data=stash_data)
    deals.purse = Purse(chronicle, path=None, data=stash_data)
    deals.contracts = Contracts(link, _StubDialogue(), chronicle, deals.stash)  # type: ignore[arg-type]

    # 1. Exact parity across both dynamic npc_cheat_enabled states on F >= 2,000 facts.
    for cheat in (True, False):
        chronicle.npc_cheat_enabled = cheat  # type: ignore[attr-defined]
        _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)

    chronicle.npc_cheat_enabled = True  # type: ignore[attr-defined]

    # Confirm Contracts.situation() calls stash.left() only once (not twice).
    left_calls = 0
    orig_left = deals.stash.left

    def spy_left(npc: str) -> dict[str, int]:
        nonlocal left_calls
        left_calls += 1
        return orig_left(npc)

    deals.stash.left = spy_left  # type: ignore[method-assign]
    assert deals.contracts.situation(LOBART) is not None
    assert left_calls == 1
    deals.stash.left = orig_left  # type: ignore[method-assign]

    # 2. Warm all projections & spy on chronicle.facts() and chronicle.entries_since().
    trust = Trust(chronicle)
    probe_deal = Deal("probe", LOBART, LOBART, 1, (Give(GOLD, 10, "Gold"),), ())
    for npc in NPCS:
        trust.of(npc)
        deals.lies_of(npc)
        deals.situation(npc)
        deals.stash.left(npc)
        deals.contracts.situation(npc)
    deals.purse.error(probe_deal, (), ("дай золота",))
    has_breach(chronicle, "deal_t_0", "unpaid")

    facts_calls = 0
    since_entries = 0
    orig_facts = chronicle.facts
    orig_entries_since = chronicle.entries_since

    def spy_facts(kind: str | None = None) -> list[dict[str, Any]]:
        nonlocal facts_calls
        facts_calls += 1
        return orig_facts(kind)

    def spy_entries_since(seq: int = 0, kind: str | None = None):
        nonlocal since_entries
        branch, head, entries = orig_entries_since(seq, kind)
        since_entries += len(entries)
        return branch, head, entries

    chronicle.facts = spy_facts  # type: ignore[method-assign]
    chronicle.entries_since = spy_entries_since  # type: ignore[method-assign]

    # Steady-state: 10 full-turn cycles across all NPCs -> 0 chronicle.facts() calls, 0 new entries.
    for _ in range(10):
        for npc in NPCS:
            Trust(chronicle).situation(npc)
            deals.lies_of(npc)
            deals.situation(npc)
            deals.stash.left(npc)
            deals.contracts.situation(npc)
            dishonest_intents(chronicle, npc)
        deals.purse.error(probe_deal, (), ("дай золота",))
        has_breach(chronicle, "deal_t_0", "unpaid")

    assert facts_calls == 0
    assert since_entries == 0

    # 3. Incremental delta_F = 5 new facts -> O(delta_F) entries read, 0 full facts() scans.
    delta = [
        {
            "fact": "found_out",
            "npc": LOBART,
            "name": LOBART,
            "quest": "MIS_DELTA",
            "title": "Delta",
            "day": 4,
        },
        {
            "fact": "deal",
            "deal": "deal_delta",
            "npc": LOBART,
            "name": LOBART,
            "npc_gives": [{"item": GOLD, "count": 20, "stash": 10}],
            "hero_gives": [],
            "later": [],
            "silence": ["found_out:BAU_950_LOBART:MIS_DELTA"],
        },
        {
            "fact": "npc_intent",
            "deal": "deal_delta",
            "npc": LOBART,
            "keeps": False,
            "how": ["silence"],
            "why": "dishonesty",
        },
        {"fact": "npc_broken", "deal": "deal_delta", "npc": LOBART, "how": "unpaid"},
        {"fact": "belief", "npc": LOBART, "key": "delta_only", "value": 1},
    ]
    since_entries = 0
    for fact in delta:
        chronicle.record(fact)

    Trust(chronicle).of(LOBART)
    deals.lies_of(LOBART)
    deals.situation(LOBART)
    deals.stash.left(LOBART)
    deals.purse.error(probe_deal, (), ("дай золота",))
    assert breach(chronicle, LOBART, "deal_delta", "unpaid") is None

    assert facts_calls == 0
    assert since_entries <= 30

    chronicle.facts = orig_facts  # type: ignore[method-assign]
    chronicle.entries_since = orig_entries_since  # type: ignore[method-assign]
    _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)

    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    store.close()


async def test_branch_save_load_rollback_and_bare_deals_stub_parity():
    store = MemoryStore(":memory:")
    link = _FakeLink("A")
    chronicle = Chronicle(link, store)  # type: ignore[arg-type]

    stash_data = _stash_purse_data()
    deals = Deals(link, _StubDialogue(), chronicle, cheat=True)  # type: ignore[arg-type]
    deals.stash = Stash(chronicle, path=None, data=stash_data)
    deals.purse = Purse(chronicle, path=None, data=stash_data)
    deals.contracts = Contracts(link, _StubDialogue(), chronicle, deals.stash)  # type: ignore[arg-type]

    base_facts = _build_turn_dataset(0)
    _seed_facts(store, "A", base_facts)
    deals._load()
    split_seq = chronicle.entries()[-1][0]

    # Advance branch A past save point.
    _seed_facts(
        store,
        "A",
        [
            {"fact": "found_out", "npc": HILDA, "name": HILDA, "quest": "MIS_POST_A", "title": "Post A"},
            {
                "fact": "deal",
                "deal": "deal_post_a",
                "npc": LOBART,
                "npc_gives": [{"item": GOLD, "count": 50, "stash": 50}],
                "hero_gives": [],
                "later": [],
                "forgive": ["found_out:BAU_950_LOBART:MIS_TURN_0"],
            },
            {"fact": "npc_broken", "deal": "deal_t_6", "npc": HILDA, "how": "unpaid"},
        ],
    )
    deals._load()
    _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)

    # Load rolled-back branch B forked at split_seq: post-save A facts must vanish.
    link.emit(Session(type="session", branch="B", parent="A", parent_seq=split_seq))
    _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)
    assert not has_breach(chronicle, "deal_t_6", "unpaid")

    # Diverge branch B, toggle cheat, switch back to A, disconnect (branch=None).
    _seed_facts(
        store,
        "B",
        [
            {"fact": "found_out", "npc": VINO, "name": VINO, "quest": "MIS_B_ONLY", "title": "B Only"},
            {
                "fact": "deal",
                "deal": "deal_b_only",
                "npc": HILDA,
                "npc_gives": [{"item": GOLD, "count": 40, "stash": 40}],
                "hero_gives": [],
                "later": [],
            },
        ],
    )
    deals._load()
    for cheat in (False, True):
        chronicle.npc_cheat_enabled = cheat  # type: ignore[attr-defined]
        _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)

    link.emit(Session(type="session", branch="A"))
    _assert_all_turn_parity(chronicle, deals, deals.stash, deals.purse, stash_data=stash_data)
    assert has_breach(chronicle, "deal_t_6", "unpaid")

    chronicle.branch = None
    assert Trust(chronicle).of(LOBART).lied == []
    assert deals.lies_of(LOBART) == ({}, set(), set())
    assert deals.stash.left(LOBART) == {GOLD: 500, "ITFO_BREAD": 20}

    # Bare Deals.__new__(Deals) with stub chronicle still works cleanly without __init__.
    bare = Deals.__new__(Deals)
    bare.chronicle = _StubChronicle([
        {"fact": "found_out", "npc": LOBART, "name": LOBART, "quest": "Q_BARE", "title": "Bare"}
    ])  # type: ignore[assignment]
    bare.link = SimpleNamespace(closed=None, world_generation=0)  # type: ignore[assignment]
    known, forgiven, silent = bare.lies_of(LOBART)
    assert list(known.keys()) == [f"found_out:{LOBART}:Q_BARE"]
    assert forgiven == set() and silent == set()

    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    store.close()
