"""Parity, rollback, guard-cache, malformed-fact and scale contract tests for #3189."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crime_law import REPORT_DELAYS
from gothic_ai.crimes import Crimes
from gothic_ai.memory import MemoryStore
from gothic_ai.npc_crime_law import NpcCrimeLaw, _npc_law_index
from gothic_ai.npc_crimes import NpcCrimes
from gothic_ai.protocol import RosterEntry, Session
from tests.test_crimes import HILDA, LOBART
from tests.test_npc_crime_law import FARM_GUARD, ITEM, NOW, LawLink, Will, card
from tests.test_npc_crimes import GUARD, THIEF

WITNESS_A = "VLK_400_ANNA"
WITNESS_B = "VLK_401_BERTA"
CULPRIT_B = "BDT_1020_THIEF"


class _StubChronicle:
    """Non-Chronicle wrapper forcing NpcCrimeLaw and NpcCrimes onto `.facts()` fallbacks."""

    def __init__(self, inner: Chronicle) -> None:
        self._inner = inner

    @property
    def on_fact(self) -> list[Any]:
        return self._inner.on_fact

    @property
    def on_entry(self) -> list[Any]:
        return self._inner.on_entry

    @property
    def branch(self) -> str | None:
        return self._inner.branch

    @branch.setter
    def branch(self, value: str | None) -> None:
        self._inner.branch = value

    def facts(self, kind: str | None = None) -> list[Fact]:
        return self._inner.facts(kind)

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        return self._inner.entries(kind)

    def record(self, fact: Fact) -> int | None:
        return self._inner.record(fact)


def _build_stack(*, indexed: bool) -> SimpleNamespace:
    link = LawLink()
    memory = MemoryStore(":memory:")
    real_chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    chronicle: Any = real_chronicle if indexed else _StubChronicle(real_chronicle)
    hero = Crimes(link, chronicle)  # type: ignore[arg-type]
    hero.people = {
        LOBART: {"guild": 3, "npctype": 0},
        HILDA: {"guild": 3, "npctype": 0},
        WITNESS_A: {"guild": 3, "npctype": 0},
        WITNESS_B: {"guild": 3, "npctype": 0},
        THIEF: {"guild": 12, "npctype": 0},
        CULPRIT_B: {"guild": 12, "npctype": 0},
        GUARD: {"guild": 2, "npctype": 0},
        FARM_GUARD: {"guild": 7, "npctype": 0},
        "BAU_950_FARMER": {"guild": 8, "npctype": 0},
    }
    deeds = NpcCrimes(link, chronicle, crimes=hero)  # type: ignore[arg-type]
    will = Will(chronicle)  # type: ignore[arg-type]
    law = NpcCrimeLaw(link, chronicle, deeds, will=will)  # type: ignore[arg-type]
    for npc, guild in ((GUARD, 2), (FARM_GUARD, 7), (THIEF, 12), (CULPRIT_B, 12), (LOBART, 3)):
        deeds.roster[npc] = RosterEntry(
            id=npc, name=npc, guild=guild, distance=500, state="ZS_STAND", activity="routine",
        )
    return SimpleNamespace(
        link=link,
        memory=memory,
        real_chronicle=real_chronicle,
        chronicle=chronicle,
        hero=hero,
        deeds=deeds,
        will=will,
        law=law,
    )


async def _close_stack(stack: SimpleNamespace) -> None:
    await stack.law.close()
    await stack.deeds.close()
    await stack.hero.close()
    if stack.real_chronicle._background:
        await asyncio.gather(*stack.real_chronicle._background)
    stack.memory.close()


def _npc_crime_fact(
    cid: str,
    *,
    kind: str = "theft",
    community: str = "city",
    culprit: str = THIEF,
    owner: str = LOBART,
    at: int = NOW,
    far: bool = False,
) -> Fact:
    fact: Fact = {
        "fact": "npc_crime",
        "id": cid,
        "kind": kind,
        "culprit": culprit,
        "community": community,
        "day": at // 1440,
        "hour": at % 1440 // 60,
        "minute": at % 60,
    }
    if kind == "attack":
        fact["victim"] = owner
    else:
        fact.update({"owner": owner, "item": ITEM, "count": 1})
    if far:
        fact["far"] = True
    return fact


def _record_both(idx_sys: SimpleNamespace, ref_sys: SimpleNamespace, fact: Fact) -> None:
    idx_sys.chronicle.record(dict(fact))
    ref_sys.chronicle.record(dict(fact))


async def test_deliver_order_death_boundary_dynamic_people_and_on_fact_parity():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        due_theft = NOW + REPORT_DELAYS["theft"]
        # Two crimes tying on exact (due, npc) -> must preserve npc_crime_seen seq order.
        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_tie_1"))
        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_tie_2"))
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_tie_2", "npc": WITNESS_A})
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_tie_1", "npc": WITNESS_A})

        # Death boundary: earliest death at due - 1 blocks WITNESS_B; death at exact `due` does NOT.
        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_dead_before"))
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_dead_before", "npc": WITNESS_B})
        # Non-monotonic death timestamps: later fact has earlier `at` (< due).
        _record_both(idx_sys, ref_sys, {"fact": "died", "npc": WITNESS_B, "at": due_theft + 50})
        _record_both(idx_sys, ref_sys, {"fact": "died", "npc": WITNESS_B, "at": due_theft - 1})

        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_dead_at_due"))
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_dead_at_due", "npc": HILDA})
        _record_both(idx_sys, ref_sys, {"fact": "died", "npc": HILDA, "at": due_theft})

        # Dynamic crimes.people flip: witness starts in "farm", later reclassified as "city".
        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_reclass"))
        for sys_obj in (idx_sys, ref_sys):
            sys_obj.hero.people["VLK_499_DYNAMIC"] = {"guild": 8, "npctype": 0}
        _record_both(
            idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_reclass", "npc": "VLK_499_DYNAMIC"}
        )

        # npc_crime_known recorded BEFORE npc_crime arrives.
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "npc_crime_known", "crime": "c_preknown", "community": "city", "via": GUARD, "at": NOW},
        )
        _record_both(idx_sys, ref_sys, _npc_crime_fact("c_preknown"))
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "c_preknown", "npc": WITNESS_A})

        # on_fact callback during deliver(): informing c_tie_2 also marks c_tie_1 known via cascade.
        def make_cascade(sys_obj: SimpleNamespace) -> Any:
            fired = False

            def listener(fact: Fact) -> None:
                nonlocal fired
                if not fired and fact.get("fact") == "npc_crime_known" and fact.get("crime") == "c_tie_2":
                    fired = True
                    sys_obj.chronicle.record({
                        "fact": "npc_crime_known", "crime": "c_tie_1",
                        "community": "city", "via": "CASCADE", "at": due_theft,
                    })

            return listener

        idx_cb = make_cascade(idx_sys)
        ref_cb = make_cascade(ref_sys)
        idx_sys.real_chronicle.on_fact.append(idx_cb)
        ref_sys.real_chronicle.on_fact.append(ref_cb)
        try:
            idx_out = idx_sys.law.deliver(due_theft)
            ref_out = ref_sys.law.deliver(due_theft)
        finally:
            idx_sys.real_chronicle.on_fact.remove(idx_cb)
            ref_sys.real_chronicle.on_fact.remove(ref_cb)

        assert idx_out == ref_out
        assert [f["crime"] for f in idx_out] == ["c_dead_at_due", "c_tie_2"]
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        assert idx_sys.law.known("city") == ref_sys.law.known("city")
        # c_dead_before was blocked by WITNESS_B's death at due - 1; c_reclass blocked by "farm" guild.
        known_ids = {c["id"] for c in idx_sys.law.known("city")}
        assert "c_dead_at_due" in known_ids
        assert "c_dead_before" not in known_ids
        assert "c_reclass" not in known_ids

        # Reclassify VLK_499_DYNAMIC to "city" without adding any chronicle facts -> deliver() picks it up.
        for sys_obj in (idx_sys, ref_sys):
            sys_obj.hero.people["VLK_499_DYNAMIC"] = {"guild": 3, "npctype": 0}
        assert idx_sys.law.deliver(due_theft) == ref_sys.law.deliver(due_theft)
        assert "c_reclass" in {c["id"] for c in idx_sys.law.known("city")}
        assert idx_sys.law.known("city") == ref_sys.law.known("city")
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_guard_action_defense_restitution_rollback_direct_store_and_fallbacks():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        c1 = _npc_crime_fact("c1", kind="attack", at=NOW - 10)
        c2 = _npc_crime_fact("c2", kind="theft", at=NOW - 10, culprit=CULPRIT_B)
        _record_both(idx_sys, ref_sys, c1)
        _record_both(idx_sys, ref_sys, c2)
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "npc_crime_known", "crime": "c1", "community": "city", "via": GUARD, "at": NOW - 10},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "npc_crime_known", "crime": "c2", "community": "city", "via": GUARD, "at": NOW - 10},
        )
        # Multiple reactions: non-guard role ignored; later "law" reaction wins over earlier "guard".
        for reaction in (
            {"fact": "npc_crime_reaction", "crime": "c1", "npc": LOBART, "reaction": "fight",
             "role": "owner", "act": "own-1"},
            {"fact": "npc_crime_reaction", "crime": "c1", "npc": GUARD, "reaction": "fight",
             "role": "guard", "act": "act-1"},
            {"fact": "npc_crime_reaction", "crime": "c1", "npc": GUARD, "reaction": "fight",
             "role": "law", "act": "act-2"},
        ):
            _record_both(idx_sys, ref_sys, reaction)

        assert idx_sys.law._guard_action(c1) == ref_sys.law._guard_action(c1)
        assert idx_sys.law._guard_action(c1)["act"] == "act-2"
        assert idx_sys.law._guard_action(c1, "act-1") == ref_sys.law._guard_action(c1, "act-1")
        assert idx_sys.law._guard_action(c1, "act-1")["act"] == "act-1"
        assert idx_sys.law._guard_action(c1, "missing") is ref_sys.law._guard_action(c1, "missing") is None

        saved_idx = idx_sys.memory.head("A")
        saved_ref = ref_sys.memory.head("A")

        # Direct MemoryStore.add_fact writes for multiple defenses (latest wins) + restitution on c2.
        direct_facts = [
            {"fact": "npc_crime_defense", "crime": "c1", "fighter": GUARD, "act": "act-2",
             "outcome": "timeout", "far": False},
            {"fact": "npc_crime_defense", "crime": "c1", "fighter": GUARD, "act": "act-2",
             "outcome": "defender_down", "far": True},
            {"fact": "npc_crime_restitution", "crime": "c2", "npc": LOBART, "culprit": CULPRIT_B,
             "fighter": LOBART, "item": ITEM, "count": 1, "how": "defeated_thief"},
        ]
        for payload in direct_facts:
            raw = json.dumps(payload)
            idx_sys.memory.add_fact("A", raw)
            ref_sys.memory.add_fact("A", raw)

        # tick() projects latest defense on c1 ("defender_down", far=True) and restitution on c2.
        await idx_sys.law.tick(NOW + 20)
        await ref_sys.law.tick(NOW + 20)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        settled_by_crime = {f["crime"]: f for f in idx_sys.real_chronicle.facts("npc_crime_settled")}
        assert settled_by_crime["c1"]["how"] == "defender_down" and settled_by_crime["c1"]["far"] is True
        assert settled_by_crime["c2"]["how"] == "already_returned"

        # Rollback to saved_idx / saved_ref before defenses & restitution.
        idx_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_idx))
        ref_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_ref))
        assert idx_sys.law.known("city") == ref_sys.law.known("city")
        assert idx_sys.law._guard_action(c1) == ref_sys.law._guard_action(c1)
        assert idx_sys.law._restitution_claimed(c2, GUARD, far=True) is False
        assert ref_sys.law._restitution_claimed(c2, GUARD, far=True) is False

        # Instance-patching chronicle.facts falls back cleanly.
        orig_facts = idx_sys.chronicle.facts
        idx_sys.chronicle.facts = lambda kind=None: orig_facts(kind)
        try:
            assert _npc_law_index(idx_sys.chronicle) is None
            assert idx_sys.law.known("city") == ref_sys.law.known("city")
            assert idx_sys.law._guard_action(c1) == ref_sys.law._guard_action(c1)
        finally:
            del idx_sys.chronicle.__dict__["facts"]
            assert _npc_law_index(idx_sys.chronicle) is not None

        # Branch None returns empty cleanly.
        idx_sys.chronicle.branch = ref_sys.chronicle.branch = None
        assert idx_sys.law.known("city") == ref_sys.law.known("city") == []
        assert idx_sys.law.deliver(NOW + 5000) == ref_sys.law.deliver(NOW + 5000) == []
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_scale_parity_zero_full_scans_and_once_per_community_guards(monkeypatch):
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # Populate 100 far-world NPCs (10 guards) so repeated _guards() calls are measurable.
        for g in range(100):
            npc = f"NPC_WORLD_{g:03d}"
            guild = 2 if g < 5 else (7 if g < 10 else 3)
            for sys_obj in (idx_sys, ref_sys):
                sys_obj.will.far_world.social.guilds[npc] = guild
                sys_obj.hero.people[npc] = {"guild": guild, "npctype": 0}
        # Disable meetings so unsettled crimes stay unsettled during steady-state tick() checks.
        idx_sys.will.mode = ref_sys.will.mode = None

        # 120 settled crimes + 30 unsettled crimes + 20 pending delayed crimes + reactions/defenses/deaths
        # + 1,600 filler facts -> >= 2,200 total facts.
        for i in range(120):
            cid = f"settled-{i:03d}"
            comm = "city" if i % 2 == 0 else "farm"
            wit = WITNESS_A if comm == "city" else "BAU_950_FARMER"
            _record_both(idx_sys, ref_sys, _npc_crime_fact(cid, community=comm, at=NOW - 500 + i))
            _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": cid, "npc": wit})
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "npc_crime_known", "crime": cid, "community": comm, "via": wit, "at": NOW - 400 + i},
            )
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "npc_crime_settled", "crime": cid, "by": GUARD, "how": "surrendered"},
            )
            if i < 30:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "npc_crime_reaction", "crime": cid, "npc": GUARD, "reaction": "fight",
                     "role": "law", "act": f"act-{i}"},
                )
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "npc_crime_defense", "crime": cid, "fighter": GUARD, "act": f"act-{i}",
                     "outcome": "defender_down"},
                )
            if i < 20:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {"fact": "npc_crime_restitution", "crime": cid, "npc": LOBART, "culprit": THIEF,
                     "fighter": GUARD, "item": ITEM, "count": 1, "how": "surrendered"},
                )
                _record_both(
                    idx_sys, ref_sys, {"fact": "died", "npc": f"VLK_DEAD_{i:03d}", "at": NOW - 100 + i}
                )
        for i in range(30):
            cid = f"open-{i:03d}"
            comm = "city" if i < 22 else "farm"
            _record_both(
                idx_sys, ref_sys, _npc_crime_fact(cid, kind="attack", community=comm, at=NOW - 50 + i)
            )
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "npc_crime_known", "crime": cid, "community": comm, "via": GUARD, "at": NOW - 40},
            )
        for i in range(20):
            cid = f"future-{i:03d}"
            _record_both(idx_sys, ref_sys, _npc_crime_fact(cid, community="city", at=NOW + 100))
            _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": cid, "npc": WITNESS_A})

        for j in range(1600):
            payload = json.dumps(
                {"fact": "spawned", "tag": f"wolf_{j % 20}", "instance": "WOLF", "count": 1}
            )
            idx_sys.memory.add_fact("A", payload)
            ref_sys.memory.add_fact("A", payload)

        assert len(idx_sys.real_chronicle.facts()) >= 2000

        # Count _guards() calls per tick: indexed calls at most once per community with open crimes.
        orig_guards = NpcCrimeLaw._guards
        guards_calls: dict[str, int] = {}

        def spy_guards(self: NpcCrimeLaw, community: str) -> set[str]:
            if self is idx_sys.law:
                guards_calls[community] = guards_calls.get(community, 0) + 1
            return orig_guards(self, community)

        monkeypatch.setattr(NpcCrimeLaw, "_guards", spy_guards)

        # Warm up and verify full parity vs unindexed oracle.
        await idx_sys.law.tick(NOW)
        await ref_sys.law.tick(NOW)
        assert guards_calls == {"city": 1, "farm": 1}
        assert idx_sys.law.known("city") == ref_sys.law.known("city")
        assert idx_sys.law.known("farm") == ref_sys.law.known("farm")
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        assert idx_sys.will.meetings == ref_sys.will.meetings

        # Attach class-level spies on Chronicle.facts and Chronicle.entries_since (fast path active).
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
        assert _npc_law_index(idx_sys.real_chronicle) is not None
        entries_since_calls = 0
        entries_returned = 0
        guards_calls.clear()

        # Steady state: 0 chronicle.facts() calls, entries_since active with 0 new entries,
        # and _guards() called once per community (not 22 + 8 = 30 times!).
        await idx_sys.law.tick(NOW)
        assert idx_sys.law.deliver(NOW) == []
        idx_sys.law.known("city")
        idx_sys.law.known("farm")
        idx_sys.law._guard_action({"id": "settled-000"})
        idx_sys.law._restitution_claimed({"id": "open-000"}, GUARD, far=True)
        assert facts_calls == 0
        assert entries_since_calls > 0
        assert entries_returned == 0
        assert guards_calls == {"city": 1, "farm": 1}

        # Incremental update (delta = 3 facts): still 0 chronicle.facts() calls, O(delta_F) work.
        _record_both(idx_sys, ref_sys, _npc_crime_fact("inc-new", community="city", at=NOW - 5))
        _record_both(idx_sys, ref_sys, {"fact": "npc_crime_seen", "crime": "inc-new", "npc": GUARD})
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "npc_crime_settled", "crime": "open-000", "by": GUARD, "how": "surrendered"},
        )
        # Note: _on_fact already informed inc-new (4th fact); verify incremental scan is tiny!
        await idx_sys.law.tick(NOW)
        assert facts_calls == 0
        assert 0 < entries_returned <= 24

        monkeypatch.undo()
        await ref_sys.law.tick(NOW)
        assert idx_sys.law.known("city") == ref_sys.law.known("city")
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_malformed_persisted_facts_do_not_crash_unrelated_queries():
    stack = _build_stack(indexed=True)
    try:
        # Exercise _NpcLawIndex.ingest() directly on unhashable keys (including kinds that
        # NpcCrimes._sync_index also reads) so index hardening is verified independently.
        raw_idx = _npc_law_index(stack.chronicle)
        assert raw_idx is not None
        for seq, bad in enumerate((
            {"fact": "npc_crime", "id": ["bad"], "community": "city"},
            {"fact": "npc_crime_seen", "crime": {"bad": 1}, "npc": WITNESS_A},
            {"fact": "npc_crime_settled", "crime": ["bad"]},
            {"fact": "npc_crime_restitution", "crime": {"bad": 1}},
        ), start=1):
            raw_idx.ingest(seq, bad)
        raw_idx.reset("A")

        # Inject malformed persisted facts directly into SQLite alongside a valid crime.
        malformed = [
            {"fact": "npc_crime", "community": "city"},  # missing id
            {"fact": "npc_crime", "id": "c_bad_comm", "community": {"x": 1}},  # unhashable community
            {"fact": "npc_crime_known", "community": "city", "crime": ["bad"]},
            {"fact": "npc_crime_known", "community": {"x": 1}, "crime": "c_ok"},
            {"fact": "npc_crime_reaction", "crime": ["bad"], "reaction": "fight",
             "role": "guard", "act": "a"},
            {"fact": "npc_crime_reaction", "crime": "c_other", "reaction": "fight",
             "role": ["bad"], "act": "a"},
            {"fact": "npc_crime_reaction", "crime": "c_other", "reaction": "fight",
             "role": "law", "act": ["bad"]},
            {"fact": "npc_crime_defense", "crime": "c_other", "act": ["bad"], "fighter": GUARD},
            {"fact": "npc_crime", "id": "c_bad_kind", "kind": ["bad"], "community": "city",
             "day": "bad", "hour": 0, "minute": 0},
            {"fact": "npc_crime_seen", "crime": "c_bad_kind", "npc": WITNESS_A},
            {"fact": "died", "npc": 123, "at": NOW},
            {"fact": "died", "npc": WITNESS_B, "day": "bad", "hour": 0, "minute": 0},
            _npc_crime_fact("c_ok", kind="attack", community="city", at=NOW - 10),
            {"fact": "npc_crime_seen", "crime": "c_ok", "npc": WITNESS_A},
        ]
        for payload in malformed:
            stack.memory.add_fact("A", json.dumps(payload))

        due = NOW - 10 + REPORT_DELAYS["attack"]
        delivered = stack.law.deliver(due)
        assert [f["crime"] for f in delivered] == ["c_ok"]
        assert [c["id"] for c in stack.law.known("city")] == ["c_ok"]
        assert stack.law._guard_action({"id": "c_ok"}) is None
        assert stack.law._restitution_claimed({"id": "c_ok"}, GUARD, far=True) is False
        stack.will.cards[THIEF] = card(THIEF, 3)
        await stack.law.tick(due)
        assert stack.deeds.settled("c_ok")
    finally:
        await _close_stack(stack)
