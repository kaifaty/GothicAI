"""Scale parity and O(delta_F) complexity contract tests for #2717 NpcWill projections."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.blame import Blame
from gothic_ai.characters import Card
from gothic_ai.chronicle import Chronicle
from gothic_ai.crimes import Crimes
from gothic_ai.memory import MemoryStore
from gothic_ai.npc_crimes import NpcCrimes
from gothic_ai.npc_will import DAY, NpcWill
from gothic_ai.people_knowledge import PeopleKnowledge
from gothic_ai.protocol import Chest, NpcIdle, NpcRoster, Session, Snapshot
from gothic_ai.social import Social
from tests.test_npc_will_far import FarLink

NOW = 10 * DAY + 9 * 60


def _card(npc: str, *, honesty: int = 3, greed: int = 2, courage: int = 3) -> Card:
    return Card(npc, npc, "", "", greed, honesty, courage, 3, 3, 3)


class _StubChronicle:
    """Non-Chronicle baseline wrapper triggering unindexed fallback paths."""

    def __init__(self, facts: list[dict[str, Any]], memory: MemoryStore) -> None:
        self._facts = [dict(f) for f in facts]
        self.memory = memory
        self.on_fact: list[Any] = []
        self.branch: str | None = "REF"

    def facts(self, kind: str | None = None) -> list[dict[str, Any]]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]

    def record(self, fact: dict[str, Any]) -> None:
        self._facts.append(dict(fact))
        for listener in list(self.on_fact):
            listener(fact)


class _StubDialogue:
    def __init__(self) -> None:
        self.conversations: dict[str, Any] = {}
        self.remembered: list[tuple[str, str, str]] = []

    def remember(self, npc: str, name: str, text: str) -> None:
        self.remembered.append((npc, name, text))


class _PerfLink(FarLink):
    def __init__(self) -> None:
        super().__init__()
        self.chests_calls: list[str] = []
        self.chest_owners: dict[str, tuple[str, str]] = {}

    async def npc_chests(self, npc: str) -> list[Chest]:
        self.chests_calls.append(npc)
        return await super().npc_chests(npc)

    async def story_state(self, **args: Any) -> dict[str, Any]:
        deed_target = args.get("deed_target")
        if isinstance(deed_target, dict) and deed_target.get("chest") in self.chest_owners:
            owner, item = self.chest_owners[deed_target["chest"]]
            return {
                "deed_target": {"owner": owner, "item": item, "mission": False},
                "npcs": {},
            }
        return await super().story_state(**args)


def _seed_facts(store: MemoryStore, branch: str, facts: list[dict[str, Any]]) -> None:
    for fact in facts:
        store.add_fact(branch, json.dumps(fact, ensure_ascii=False))


def _build_will_dataset(filler_count: int = 1800) -> list[dict[str, Any]]:
    """Build a rich chronicle exercising NpcWill, NpcCrimes, and Blame projections."""
    facts: list[dict[str, Any]] = []

    # 1. Historical greed motives, starts (explicit + legacy ids), explicit & implicit commits,
    #    aborted retries, sticky committed outcomes, and blocked implicit windows.
    for i in range(40):
        npc = f"NPC_{100 + i:03d}"
        owner = f"NPC_{200 + (i % 20):03d}"
        mid = f"greed:{npc}:{i}"
        at = (1 + (i % 5)) * DAY + 8 * 60 + i
        facts.append({
            "fact": "npc_motive",
            "id": mid,
            "npc": npc,
            "kind": "greed",
            "target": f"CHEST_{i % 10}",
            "owner": owner,
            "item": "ITFO_BREAD",
            "why": "history",
            "at": at,
            "day": at // DAY,
            "hour": (at % DAY) // 60,
            "minute": at % 60,
        })
        action = f"act_g_{i}"
        start: dict[str, Any] = {
            "fact": "npc_will",
            "npc": npc,
            "kind": "greed",
            "target": f"CHEST_{i % 10}",
            "act": "steal",
            "action": action,
            "motive": mid,
            "at": at + 1,
            "day": (at + 1) // DAY,
            "hour": ((at + 1) % DAY) // 60,
            "minute": (at + 1) % 60,
        }
        if i % 3 != 0:
            start["id"] = f"{mid}:attempt:1"
        facts.append(start)

        if i % 5 == 0:
            # Explicit committed outcome followed by a duplicate aborted outcome (committed is sticky).
            facts.append({
                "fact": "npc_will_outcome",
                "npc": npc,
                "kind": "greed",
                "target": f"CHEST_{i % 10}",
                "motive": mid,
                "attempt": start.get("id", ""),
                "action": action,
                "outcome": "committed",
                "reason": "native_transfer",
                "crime": f"hist_crime_{i}",
                "finished_at": at + 10,
            })
            facts.append({
                "fact": "npc_will_outcome",
                "npc": npc,
                "kind": "greed",
                "target": f"CHEST_{i % 10}",
                "motive": mid,
                "attempt": f"{mid}:attempt:1",
                "action": action,
                "outcome": "aborted",
                "reason": "late_abort",
                "finished_at": at + 20,
                "retry_at": at + 80,
            })
        elif i % 5 == 1:
            # Implicit commit via matching npc_crime before any outcome (and an aborted outcome after).
            cid = f"impl_crime_{i}"
            facts.append({
                "fact": "npc_crime",
                "id": cid,
                "kind": "theft",
                "culprit": npc,
                "victim": owner,
                "owner": owner,
                "item": "ITFO_BREAD",
                "count": 1,
                "chest": f"CHEST_{i % 10}",
                "day": (at + 5) // DAY,
                "hour": ((at + 5) % DAY) // 60,
                "minute": (at + 5) % 60,
                "witnesses": [],
            })
            facts.append({
                "fact": "npc_will_outcome",
                "npc": npc,
                "kind": "greed",
                "target": f"CHEST_{i % 10}",
                "motive": mid,
                "attempt": f"{mid}:attempt:1",
                "action": action,
                "outcome": "aborted",
                "reason": "interrupted_after_take",
                "finished_at": at + 6,
                "retry_at": at + 66,
            })
        elif i % 5 == 2:
            # Aborted outcome (legacy without attempt id) BEFORE a later matching crime -> stays aborted.
            facts.append({
                "fact": "npc_will_outcome",
                "npc": npc,
                "kind": "greed",
                "target": f"CHEST_{i % 10}",
                "motive": mid,
                "action": action,
                "outcome": "aborted",
                "reason": "busy",
                "finished_at": at + 2,
                "retry_at": at + 62,
            })
            facts.append({
                "fact": "npc_crime",
                "id": f"after_abort_{i}",
                "kind": "theft",
                "culprit": npc,
                "victim": owner,
                "owner": owner,
                "item": "ITFO_BREAD",
                "count": 1,
                "chest": f"CHEST_{i % 10}",
                "day": (at + 15) // DAY,
                "hour": ((at + 15) % DAY) // 60,
                "minute": (at + 15) % 60,
                "witnesses": [],
            })
        elif i % 5 == 3:
            # Explicit committed outcome with recent finished_at so NPC is on cooldown at NOW.
            facts.append({
                "fact": "npc_will_outcome",
                "npc": npc,
                "kind": "greed",
                "target": f"CHEST_{i % 10}",
                "motive": mid,
                "attempt": f"{mid}:attempt:1",
                "action": action,
                "outcome": "committed",
                "reason": "far_transfer",
                "crime": f"cool_crime_{i}",
                "finished_at": NOW - 60,
            })
        # i % 5 == 4: left open with no outcome (recovered as load_interrupted on tick).

    # 2. Historical NPC crimes: resolved (settled/restituted), owner-reacted, rumor-known (reclaim),
    #    suspected (suspect discovery), and blamed/refuted beliefs.
    for i in range(30):
        cid = f"nc_{i}"
        culprit = f"NPC_{300 + i:03d}"
        owner = f"NPC_{350 + i:03d}"
        witness = f"NPC_{400 + i:03d}"
        facts.append({
            "fact": "npc_crime",
            "id": cid,
            "kind": "theft" if i % 6 != 5 else "attack",
            "culprit": culprit,
            "victim": owner,
            "owner": owner if i % 6 != 5 else "",
            "item": "ITFO_BREAD" if i % 6 != 5 else "",
            "count": 1 if i % 6 != 5 else 0,
            "day": 2,
            "hour": 10,
            "minute": i % 60,
            "witnesses": [witness],
        })
        facts.append({
            "fact": "npc_crime_seen",
            "npc": witness,
            "crime": cid,
            "culprit_name": culprit,
            "victim_name": owner,
            "name": witness,
        })
        if i % 6 == 0:
            facts.append({"fact": "npc_crime_settled", "crime": cid})
        elif i % 6 == 1:
            facts.append({
                "fact": "npc_crime_restitution",
                "crime": cid,
                "npc": owner,
                "culprit": culprit,
                "fighter": owner,
                "item": "ITFO_BREAD",
                "count": 1,
                "how": "defeated_thief",
            })
        elif i % 6 == 2:
            facts.append({
                "fact": "npc_crime_reaction",
                "crime": cid,
                "npc": owner,
                "culprit": culprit,
                "reaction": "fight",
                "role": "owner",
            })
        elif i % 6 == 3:
            # Owner hears rumor -> _discover_reclaim creates reclaim:{owner}:{cid}.
            facts.append({
                "fact": "rumor",
                "quest": f"npc_crime_seen:{cid}",
                "kind": "npc_theft",
                "subject": culprit,
                "subject_name": culprit,
                "about": owner,
                "about_name": owner,
                "from": witness,
                "from_name": witness,
                "to": owner,
                "hops": 1,
                "day": 3,
            })
        elif i % 6 == 4:
            # Owner suspects culprit -> _discover_suspect creates suspect:{owner}:{cid}:{culprit}.
            facts.append({
                "fact": "npc_crime_suspected",
                "npc": owner,
                "crime": cid,
                "suspect": culprit,
            })

        if i in (4, 10, 16):
            bid = f"BLAME_{i}"
            facts.append({
                "fact": "blamed",
                "id": bid,
                "npc": owner,
                "name": owner,
                "culprit": culprit,
                "culprit_name": culprit,
                "crime": cid,
                "because": "own",
                "truth": True,
                "title": f"{owner} blames {culprit}",
                "day": 3,
            })
            if i == 10:
                facts.append({
                    "fact": "blame_refuted",
                    "npc": owner,
                    "culprit": culprit,
                    "crime": cid,
                    "blamed": bid,
                    "how": "no_goods",
                })

    # 3. Filler facts to reach F >= 2,000.
    for i in range(filler_count):
        facts.append({"fact": "belief", "npc": "NPC_000", "key": f"fill_{i}", "value": i})

    return facts


def _build_oracle(
    facts: list[dict[str, Any]],
    memory: MemoryStore,
    *,
    cards: dict[str, Card],
    now: int,
    link: _PerfLink | None = None,
    social: Social | None = None,
    with_blame: bool = True,
) -> SimpleNamespace:
    ref_link = link if link is not None else _PerfLink()
    ref_chronicle = _StubChronicle(facts, memory)
    ref_crimes = Crimes(ref_link, ref_chronicle, names=lambda npc: npc)  # type: ignore[arg-type]
    ref_deeds = NpcCrimes(
        ref_link,  # type: ignore[arg-type]
        ref_chronicle,  # type: ignore[arg-type]
        crimes=ref_crimes,
        cards=cards,
    )
    ref_blame = (
        Blame(
            ref_link,  # type: ignore[arg-type]
            ref_chronicle,  # type: ignore[arg-type]
            ref_crimes,
            ref_deeds,
            _StubDialogue(),  # type: ignore[arg-type]
        )
        if with_blame
        else None
    )
    ref_people = PeopleKnowledge(ref_chronicle)  # type: ignore[arg-type]
    ref_rumors = SimpleNamespace(social=social, clock=now) if social is not None else None
    ref_will = NpcWill(
        ref_link,  # type: ignore[arg-type]
        ref_chronicle,  # type: ignore[arg-type]
        ref_deeds,
        cards=cards,
        people=ref_people,
        rumors=ref_rumors,  # type: ignore[arg-type]
        blame=ref_blame,
        memory=memory,
        clock=lambda: 100.0,
    )
    ref_will._now = now
    return SimpleNamespace(
        link=ref_link,
        chronicle=ref_chronicle,
        crimes=ref_crimes,
        deeds=ref_deeds,
        blame=ref_blame,
        will=ref_will,
    )


def _assert_projection_parity(
    chronicle: Chronicle,
    deeds: NpcCrimes,
    blame: Blame | None,
    will: NpcWill,
    *,
    cards: dict[str, Card],
    sample_npcs: list[str],
    sample_crimes: list[str],
) -> None:
    now = will._now if will._now is not None else NOW
    ref = _build_oracle(
        chronicle.facts(),
        chronicle.memory,
        cards=cards,
        now=now,
        with_blame=blame is not None,
    )
    assert will.attempts() == ref.will.attempts()
    assert will.pending() == ref.will.pending()
    for npc in sample_npcs:
        assert will._cool(npc, cards.get(npc)) == ref.will._cool(npc, cards.get(npc))
        assert deeds.seen(npc) == ref.deeds.seen(npc)
        if blame is not None:
            assert blame.beliefs(npc) == ref.blame.beliefs(npc)
    for cid in sample_crimes:
        assert deeds.crime(cid) == ref.deeds.crime(cid)
        assert deeds.settled(cid) == ref.deeds.settled(cid)
        assert will._resolved(cid) == ref.will._resolved(cid)
    if blame is not None:
        assert blame.beliefs() == ref.blame.beliefs()
        for npc in sample_npcs[:20]:
            for cid in sample_crimes[:10]:
                assert blame.active(npc, cid) == ref.blame.active(npc, cid)
    for motive in chronicle.facts("npc_motive")[:30]:
        assert will._retry_ready(motive) == ref.will._retry_ready(motive)
        if motive.get("crime"):
            assert will._reacted(motive) == ref.will._reacted(motive)


def _populate_500_world(
    link: _PerfLink, *, now: int
) -> tuple[dict[str, Card], Social, list[dict[str, Any]]]:
    """Create 500 NPCs: near greedy, far greedy, cooldown greedy, chest owners, and bystanders."""
    cards: dict[str, Card] = {}
    people: list[dict[str, Any]] = []
    roster_entries: list[dict[str, Any]] = []

    link.engine["PC_HERO"] = {"pos": [0.0, 0.0, 0.0], "state": "alive"}
    for idx in range(500):
        npc = f"NPC_{idx:03d}"
        if idx in range(10, 15):
            # 5 near greedy NPCs in simulation radius, near near-owner chest at [1200, 0, 0].
            cards[npc] = _card(npc, honesty=1, greed=5)
            pos = [1000.0, 0.0, float(idx * 5)]
            dist = 1000.0
        elif idx == 15:
            # Near chest owner, > 1500 cm away from its chest at [1200, 0, 0].
            cards[npc] = _card(npc, honesty=4, greed=1)
            pos = [-1000.0, 0.0, 0.0]
            dist = 1000.0
        elif idx in range(20, 25):
            # 5 far greedy NPCs near far-owner chest at [20500, 0, 0].
            cards[npc] = _card(npc, honesty=1, greed=5)
            pos = [20000.0, 0.0, float((idx - 20) * 5)]
            dist = 20000.0
        elif idx == 25:
            # Far chest owner, > 1500 cm away from its chest at [20500, 0, 0].
            cards[npc] = _card(npc, honesty=4, greed=1)
            pos = [25000.0, 0.0, 0.0]
            dist = 25000.0
        elif idx == 26:
            # Far bystander near [20000, 0, 0] so far greedy NPCs discover motives without stealing.
            cards[npc] = _card(npc, honesty=4, greed=1)
            pos = [20100.0, 0.0, 0.0]
            dist = 20100.0
        elif 100 <= idx < 140:
            # Greedy NPCs with chronicle history (some on cooldown, some off), spaced beyond MEET_CM.
            cards[npc] = _card(npc, honesty=1, greed=5)
            pos = [60000.0 + idx * 3000.0, 0.0, 0.0]
            dist = 60000.0 + idx * 3000.0
        else:
            cards[npc] = _card(npc, honesty=3, greed=2)
            pos = [60000.0 + idx * 3000.0, 0.0, 0.0]
            dist = 60000.0 + idx * 3000.0

        people.append({
            "npc": npc,
            "name": npc,
            "guild": 12,
            "routine": [{
                "start": 0,
                "end": 0,
                "state": "ZS_STAND",
                "waypoint": f"WP_{idx:03d}",
                "pos": pos,
            }],
        })
        link.engine[npc] = {"pos": pos, "state": "alive"}
        if dist < 3000.0:
            roster_entries.append({
                "id": npc,
                "name": npc,
                "guild": 12,
                "distance": dist,
                "activity": "routine",
                "state": "ZS_STAND",
            })
            link.snapshots[npc] = Snapshot.model_validate({
                "type": "snapshot",
                "t": 0,
                "world": {
                    "name": "NEWWORLD",
                    "day": now // DAY,
                    "hour": (now % DAY) // 60,
                    "minute": now % 60,
                },
                "npc": {
                    "id": npc,
                    "name": npc,
                    "pos": pos,
                    "rot": 0,
                    "hp": 100,
                    "hp_max": 100,
                    "busy": False,
                },
                "player": {"name": "Герой", "pos": [0.0, 0.0, 0.0], "distance": dist},
            })

    near_chest = Chest(
        id="CHEST_NEAR_015",
        why="owner",
        pos=(1200.0, 0.0, 0.0),
        distance=2200.0,
        waypoint="WP_NEAR",
        items=[{"item": "ITFO_BREAD", "name": "Хлеб", "count": 5}],
    )
    far_chest = Chest(
        id="CHEST_FAR_025",
        why="owner",
        pos=(20500.0, 0.0, 0.0),
        distance=4500.0,
        waypoint="WP_FAR",
        items=[{"item": "ITFO_BREAD", "name": "Хлеб", "count": 5}],
    )
    link.chests["NPC_015"] = [near_chest]
    link.chests["NPC_025"] = [far_chest]
    link.chest_owners["CHEST_NEAR_015"] = ("NPC_015", "ITFO_BREAD")
    link.chest_owners["CHEST_FAR_025"] = ("NPC_025", "ITFO_BREAD")
    return cards, Social(people), roster_entries


async def test_scale_500_npcs_2000_facts_exact_parity_and_o_delta_f():
    memory = MemoryStore(":memory:")
    link = _PerfLink()
    chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    facts = _build_will_dataset(1800)
    assert len(facts) >= 2000
    _seed_facts(store=memory, branch="A", facts=facts)

    cards, social_net, roster_entries = _populate_500_world(link, now=NOW)
    crimes = Crimes(link, chronicle, names=lambda npc: npc)  # type: ignore[arg-type]
    deeds = NpcCrimes(link, chronicle, crimes=crimes, cards=cards)  # type: ignore[arg-type]
    blame = Blame(link, chronicle, crimes, deeds, _StubDialogue())  # type: ignore[arg-type]
    people = PeopleKnowledge(chronicle)
    rumors = SimpleNamespace(social=social_net, clock=NOW)
    will = NpcWill(
        link,  # type: ignore[arg-type]
        chronicle,
        deeds,
        cards=cards,
        people=people,
        rumors=rumors,  # type: ignore[arg-type]
        blame=blame,
        memory=memory,
        clock=lambda: 100.0,
    )
    will._now = NOW
    link.receive(NpcRoster(type="npc_roster", t=0, npcs=roster_entries))

    sample_npcs = [f"NPC_{i:03d}" for i in (10, 15, 20, 25, 100, 101, 102, 103, 104, 353, 354, 400)]
    sample_crimes = [f"nc_{i}" for i in range(15)] + ["impl_crime_1", "after_abort_2"]

    # 1. Pre-tick bit-for-bit projection parity on F >= 2,000 facts.
    _assert_projection_parity(
        chronicle, deeds, blame, will, cards=cards, sample_npcs=sample_npcs, sample_crimes=sample_crimes
    )

    # 2. Full hourly discovery tick on N=500 NPCs vs unindexed oracle tick on identical state.
    ref_link = _PerfLink()
    ref_cards, ref_social, ref_roster = _populate_500_world(ref_link, now=NOW)
    ref = _build_oracle(
        chronicle.facts(), memory, cards=ref_cards, now=NOW, link=ref_link, social=ref_social
    )
    ref_link.receive(NpcRoster(type="npc_roster", t=0, npcs=ref_roster))

    await will.tick(now=NOW)
    await ref.will.tick(now=NOW)

    assert will.attempts() == ref.will.attempts()
    assert will.pending() == ref.will.pending()
    assert will._hours == ref.will._hours
    assert chronicle.facts("npc_motive") == ref.chronicle.facts("npc_motive")
    assert chronicle.facts("npc_will_outcome") == ref.chronicle.facts("npc_will_outcome")

    # Confirm near greed, far greed, reclaim (rumor + blame), and suspect motives were all discovered.
    motives = chronicle.facts("npc_motive")
    assert any(m["kind"] == "greed" and not m.get("far") and m["npc"] == "NPC_010" for m in motives)
    assert any(m["kind"] == "greed" and m.get("far") and m["npc"] == "NPC_020" for m in motives)
    assert any(m["kind"] == "reclaim" and m.get("blamed") == "BLAME_4" for m in motives)
    assert any(m["kind"] == "reclaim" and m["id"] == "reclaim:NPC_353:nc_3" for m in motives)
    assert any(m["kind"] == "suspect" and m["id"] == "suspect:NPC_354:nc_4:NPC_304" for m in motives)
    # Static chest-position pruning avoids O(N_greedy * N_owners) RPCs (~37 * 500 = ~18,500)
    # while still re-fetching live chest contents whenever an owner's chest is within ROUTINE_CM.
    assert len(link.chests_calls) == len(ref_link.chests_calls)
    assert len(link.chests_calls) <= 500 + len(roster_entries) + len(will.pending()) + 20

    await ref.will.close()
    await ref.blame.close()
    await ref.deeds.close()
    await ref.crimes.close()

    # Warm all sub-indexes to the post-discovery head before attaching steady-state spies.
    if will._tasks:
        await asyncio.gather(*tuple(will._tasks), return_exceptions=True)
    await will.tick(now=NOW)
    crimes.crime("nc_0")
    deeds.crime("nc_0")
    people.of("NPC_353")
    blame.beliefs()

    # 3. Spy counters: steady-state ticks & queries perform 0 chronicle.facts() / _attempt_history() scans.
    facts_calls = 0
    history_calls = 0
    since_entries = 0
    orig_facts = chronicle.facts
    orig_entries_since = chronicle.entries_since
    orig_history = will._attempt_history

    def spy_facts(kind: str | None = None) -> list[dict[str, Any]]:
        nonlocal facts_calls
        facts_calls += 1
        return orig_facts(kind)

    def spy_entries_since(seq: int = 0, kind: str | None = None):
        nonlocal since_entries
        branch, head, entries = orig_entries_since(seq, kind)
        since_entries += len(entries)
        return branch, head, entries

    def spy_history():
        nonlocal history_calls
        history_calls += 1
        return orig_history()

    chronicle.facts = spy_facts  # type: ignore[method-assign]
    chronicle.entries_since = spy_entries_since  # type: ignore[method-assign]
    will._attempt_history = spy_history  # type: ignore[method-assign]

    for offset in range(1, 6):
        await will.tick(now=NOW + offset)
        link.receive(NpcIdle(type="npc_idle", npc="NPC_010", act="unrelated_act", reason="done"))
    for idx in range(500):
        npc = f"NPC_{idx:03d}"
        will._cool(npc, cards.get(npc))
    will.pending()

    assert facts_calls == 0
    assert history_calls == 0
    assert since_entries == 0

    # 4. Incremental delta_F = 5 facts -> tick reads O(delta_F) entries, never rescanning F >= 2,000.
    delta = [
        {
            "fact": "npc_crime",
            "id": "nc_delta",
            "kind": "theft",
            "culprit": "NPC_390",
            "victim": "NPC_391",
            "owner": "NPC_391",
            "item": "ITFO_BREAD",
            "count": 1,
            "day": 10,
            "hour": 9,
            "minute": 10,
            "witnesses": ["NPC_392"],
        },
        {
            "fact": "rumor",
            "quest": "npc_crime_seen:nc_delta",
            "kind": "npc_theft",
            "subject": "NPC_390",
            "subject_name": "NPC_390",
            "about": "NPC_391",
            "about_name": "NPC_391",
            "from": "NPC_392",
            "from_name": "NPC_392",
            "to": "NPC_391",
            "hops": 1,
            "day": 10,
        },
        {
            "fact": "npc_crime_suspected",
            "npc": "NPC_391",
            "crime": "nc_delta",
            "suspect": "NPC_393",
        },
        {"fact": "npc_crime_settled", "crime": "nc_3"},
        {"fact": "belief", "npc": "NPC_000", "key": "delta_note", "value": 1},
    ]
    since_entries = 0
    for fact in delta:
        chronicle.record(fact)
    await will.tick(now=NOW + 10)

    assert facts_calls == 0
    assert history_calls == 0
    # 5 delta facts + 2 newly recorded motives (reclaim + suspect) across 5 projections -> O(delta_F).
    assert since_entries <= 60

    chronicle.facts = orig_facts  # type: ignore[method-assign]
    chronicle.entries_since = orig_entries_since  # type: ignore[method-assign]
    will._attempt_history = orig_history  # type: ignore[method-assign]

    _assert_projection_parity(
        chronicle,
        deeds,
        blame,
        will,
        cards=cards,
        sample_npcs=[*sample_npcs, "NPC_391"],
        sample_crimes=[*sample_crimes, "nc_delta"],
    )
    assert any(m["id"] == "reclaim:NPC_391:nc_delta" for m in chronicle.facts("npc_motive"))
    assert any(m["id"] == "suspect:NPC_391:nc_delta:NPC_393" for m in chronicle.facts("npc_motive"))

    await will.close()
    await blame.close()
    await deeds.close()
    await crimes.close()
    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    memory.close()


async def test_branch_save_load_rollback_parity():
    memory = MemoryStore(":memory:")
    link = _PerfLink()
    chronicle = Chronicle(link, memory)  # type: ignore[arg-type]

    cards = {f"NPC_{i:03d}": _card(f"NPC_{i:03d}", honesty=1, greed=5) for i in range(450)}
    crimes = Crimes(link, chronicle, names=lambda npc: npc)  # type: ignore[arg-type]
    deeds = NpcCrimes(link, chronicle, crimes=crimes, cards=cards)  # type: ignore[arg-type]
    blame = Blame(link, chronicle, crimes, deeds, _StubDialogue())  # type: ignore[arg-type]
    will = NpcWill(
        link,  # type: ignore[arg-type]
        chronicle,
        deeds,
        cards=cards,
        people=PeopleKnowledge(chronicle),
        blame=blame,
        memory=memory,
        clock=lambda: 100.0,
    )
    will._now = NOW

    base_facts = _build_will_dataset(0)
    _seed_facts(memory, "A", base_facts)
    split_seq = chronicle.entries()[-1][0]

    sample_npcs = ["NPC_100", "NPC_101", "NPC_102", "NPC_103", "NPC_104", "NPC_353", "NPC_354"]
    sample_crimes = ["nc_0", "nc_1", "nc_3", "nc_4", "impl_crime_1"]

    # Advance branch A past save point.
    _seed_facts(
        memory,
        "A",
        [
            {"fact": "npc_crime_settled", "crime": "nc_3"},
            {"fact": "npc_crime_restitution", "crime": "nc_4", "npc": "NPC_354"},
            {
                "fact": "blame_refuted",
                "npc": "NPC_354",
                "culprit": "NPC_304",
                "crime": "nc_4",
                "blamed": "BLAME_4",
                "how": "no_goods",
            },
            {
                "fact": "npc_will_outcome",
                "npc": "NPC_104",
                "kind": "greed",
                "target": "CHEST_4",
                "motive": "greed:NPC_104:4",
                "attempt": "greed:NPC_104:4:attempt:1",
                "action": "act_g_4",
                "outcome": "committed",
                "reason": "native_transfer",
                "crime": "post_a_crime",
                "finished_at": NOW - 10,
            },
        ],
    )
    _assert_projection_parity(
        chronicle, deeds, blame, will, cards=cards, sample_npcs=sample_npcs, sample_crimes=sample_crimes
    )

    # Load rolled-back branch B forked at split_seq: post-save A facts must vanish.
    link.receive(Session(type="session", branch="B", parent="A", parent_seq=split_seq))
    will._now = NOW
    _assert_projection_parity(
        chronicle, deeds, blame, will, cards=cards, sample_npcs=sample_npcs, sample_crimes=sample_crimes
    )
    assert not will._resolved("nc_3")
    assert blame.active("NPC_354", "nc_4") is not None

    # Diverge branch B, then switch back to A, then disconnect (branch=None).
    _seed_facts(
        memory,
        "B",
        [
            {
                "fact": "npc_crime",
                "id": "nc_b_only",
                "kind": "theft",
                "culprit": "NPC_104",
                "victim": "NPC_204",
                "owner": "NPC_204",
                "item": "ITFO_BREAD",
                "count": 1,
                "chest": "CHEST_4",
                "day": NOW // DAY,
                "hour": (NOW % DAY) // 60,
                "minute": NOW % 60,
                "witnesses": [],
            }
        ],
    )
    _assert_projection_parity(
        chronicle,
        deeds,
        blame,
        will,
        cards=cards,
        sample_npcs=sample_npcs,
        sample_crimes=[*sample_crimes, "nc_b_only"],
    )

    link.receive(Session(type="session", branch="A"))
    will._now = NOW
    _assert_projection_parity(
        chronicle, deeds, blame, will, cards=cards, sample_npcs=sample_npcs, sample_crimes=sample_crimes
    )
    assert will._resolved("nc_3")

    chronicle.branch = None
    assert will.attempts() == []
    assert will.pending() == []
    assert deeds.crime("nc_3") is None
    assert blame.beliefs() == []

    await will.close()
    await blame.close()
    await deeds.close()
    await crimes.close()
    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    memory.close()


async def test_implicit_greed_commit_boundaries_and_out_of_order_motive_parity():
    memory = MemoryStore(":memory:")
    link = _PerfLink()
    chronicle = Chronicle(link, memory)  # type: ignore[arg-type]

    cards = {
        "NPC_A": _card("NPC_A", honesty=1, greed=5),
        "NPC_B": _card("NPC_B", honesty=1, greed=5),
        "NPC_C": _card("NPC_C", honesty=1, greed=5),
        "NPC_D": _card("NPC_D", honesty=1, greed=5),
    }
    crimes = Crimes(link, chronicle, names=lambda npc: npc)  # type: ignore[arg-type]
    deeds = NpcCrimes(link, chronicle, crimes=crimes, cards=cards)  # type: ignore[arg-type]
    will = NpcWill(
        link,  # type: ignore[arg-type]
        chronicle,
        deeds,
        cards=cards,
        people=PeopleKnowledge(chronicle),
        memory=memory,
        clock=lambda: 100.0,
    )
    will._now = NOW

    # Case 1 (NPC_A): greed start -> next reclaim start for NPC_A -> matching theft (window closed!).
    # Case 2 (NPC_B): greed start -> matching theft -> later aborted outcome -> later explicit committed
    #                 outcome with different finished_at (updates cooldown accurately!).
    # Case 3 (NPC_C): legacy outcome without attempt id (mismatched motive ignored; matched attaches).
    # Case 4 (NPC_D): synthetic out-of-order npc_motive recorded AFTER npc_will and npc_crime.
    facts: list[dict[str, Any]] = [
        {
            "fact": "npc_motive",
            "id": "m_a",
            "npc": "NPC_A",
            "kind": "greed",
            "target": "CH_A",
            "owner": "OWN",
            "item": "ITFO_BREAD",
            "at": 100,
        },
        {
            "fact": "npc_will",
            "id": "m_a:attempt:1",
            "npc": "NPC_A",
            "kind": "greed",
            "target": "CH_A",
            "act": "steal",
            "action": "act_a1",
            "motive": "m_a",
            "at": 101,
        },
        {
            "fact": "npc_will",
            "id": "m_a_reclaim:attempt:1",
            "npc": "NPC_A",
            "kind": "reclaim",
            "target": "OWN",
            "act": "accuse",
            "action": "act_a2",
            "motive": "m_a_reclaim",
            "at": 105,
        },
        {
            "fact": "npc_crime",
            "id": "crime_a_late",
            "kind": "theft",
            "culprit": "NPC_A",
            "victim": "OWN",
            "owner": "OWN",
            "item": "ITFO_BREAD",
            "count": 1,
            "chest": "CH_A",
            "day": 0,
            "hour": 2,
            "minute": 0,
            "witnesses": [],
        },
        {
            "fact": "npc_motive",
            "id": "m_b",
            "npc": "NPC_B",
            "kind": "greed",
            "target": "CH_B",
            "owner": "OWN",
            "item": "ITFO_BREAD",
            "at": 100,
        },
        {
            "fact": "npc_will",
            "id": "m_b:attempt:1",
            "npc": "NPC_B",
            "kind": "greed",
            "target": "CH_B",
            "act": "steal",
            "action": "act_b1",
            "motive": "m_b",
            "at": 101,
        },
        {
            "fact": "npc_crime",
            "id": "crime_b_impl",
            "kind": "theft",
            "culprit": "NPC_B",
            "victim": "OWN",
            "owner": "OWN",
            "item": "ITFO_BREAD",
            "count": 1,
            "chest": "CH_B",
            "day": 0,
            "hour": 2,
            "minute": 10,
            "witnesses": [],
        },
        {
            "fact": "npc_will_outcome",
            "npc": "NPC_B",
            "kind": "greed",
            "target": "CH_B",
            "motive": "m_b",
            "attempt": "m_b:attempt:1",
            "action": "act_b1",
            "outcome": "aborted",
            "reason": "interrupted",
            "finished_at": 140,
            "retry_at": 200,
        },
        {
            "fact": "npc_will",
            "npc": "NPC_C",
            "kind": "greed",
            "target": "CH_C",
            "act": "steal",
            "action": "act_c1",
            "motive": "m_c",
            "at": 101,
        },
        {
            "fact": "npc_will_outcome",
            "npc": "NPC_C",
            "kind": "greed",
            "target": "CH_C",
            "motive": "wrong_motive",
            "action": "act_c1",
            "outcome": "aborted",
            "reason": "ignored",
            "finished_at": 110,
        },
        {
            "fact": "npc_will_outcome",
            "npc": "NPC_C",
            "kind": "greed",
            "target": "CH_C",
            "motive": "m_c",
            "action": "act_c1",
            "outcome": "aborted",
            "reason": "matched",
            "finished_at": 120,
            "retry_at": 180,
        },
        {
            "fact": "npc_will",
            "id": "m_d:attempt:1",
            "npc": "NPC_D",
            "kind": "greed",
            "target": "CH_D",
            "act": "steal",
            "action": "act_d1",
            "motive": "m_d",
            "at": 101,
        },
        {
            "fact": "npc_crime",
            "id": "crime_d_ooo",
            "kind": "theft",
            "culprit": "NPC_D",
            "victim": "OWN",
            "owner": "OWN",
            "item": "ITFO_BREAD",
            "count": 1,
            "chest": "CH_D",
            "day": 0,
            "hour": 2,
            "minute": 5,
            "witnesses": [],
        },
    ]
    _seed_facts(memory, "A", facts)
    _assert_projection_parity(
        chronicle,
        deeds,
        None,
        will,
        cards=cards,
        sample_npcs=["NPC_A", "NPC_B", "NPC_C", "NPC_D"],
        sample_crimes=["crime_a_late", "crime_b_impl", "crime_d_ooo"],
    )

    # Now record the late out-of-order npc_motive for NPC_D -> 2-pass rebuild picks up crime_d_ooo!
    chronicle.record({
        "fact": "npc_motive",
        "id": "m_d",
        "npc": "NPC_D",
        "kind": "greed",
        "target": "CH_D",
        "owner": "OWN",
        "item": "ITFO_BREAD",
        "at": 100,
    })
    _assert_projection_parity(
        chronicle,
        deeds,
        None,
        will,
        cards=cards,
        sample_npcs=["NPC_A", "NPC_B", "NPC_C", "NPC_D"],
        sample_crimes=["crime_a_late", "crime_b_impl", "crime_d_ooo"],
    )
    by_id = {a["id"]: a for a in will.attempts()}
    assert by_id["m_a:attempt:1"].get("outcome") is None
    assert by_id["m_b:attempt:1"]["outcome"] == "committed"
    assert by_id["m_b:attempt:1"]["crime"] == "crime_b_impl"
    assert by_id["m_c:attempt:1"]["reason"] == "matched"
    assert by_id["m_d:attempt:1"]["outcome"] == "committed"
    assert by_id["m_d:attempt:1"]["crime"] == "crime_d_ooo"

    # Explicit committed outcome for NPC_B with later finished_at overrides implicit finished_at in _cool().
    chronicle.record({
        "fact": "npc_will_outcome",
        "npc": "NPC_B",
        "kind": "greed",
        "target": "CH_B",
        "motive": "m_b",
        "attempt": "m_b:attempt:1",
        "action": "act_b1",
        "outcome": "committed",
        "reason": "native_transfer",
        "crime": "crime_b_impl",
        "finished_at": NOW - 30,
    })
    assert will._cool("NPC_B", cards["NPC_B"]) is False
    _assert_projection_parity(
        chronicle,
        deeds,
        None,
        will,
        cards=cards,
        sample_npcs=["NPC_A", "NPC_B", "NPC_C", "NPC_D"],
        sample_crimes=["crime_a_late", "crime_b_impl", "crime_d_ooo"],
    )

    await will.close()
    await deeds.close()
    await crimes.close()
    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    memory.close()


async def test_greed_discovery_observes_chest_item_mutation_across_awaits():
    """If chest contents change between awaits in the same tick, the next greedy NPC sees live items."""
    memory = MemoryStore(":memory:")

    class _MutatingLink(_PerfLink):
        async def story_state(self, **args: Any) -> dict[str, Any]:
            result = await super().story_state(**args)
            if isinstance(args.get("deed_target"), dict):
                # Empty the chest after the first greedy NPC checks it, before the second NPC runs.
                self.chests["OWNER"] = [
                    self.chests["OWNER"][0].model_copy(
                        update={
                            "items": [
                                item.model_copy(update={"count": 0})
                                for item in self.chests["OWNER"][0].items
                            ]
                        }
                    )
                ]
            return result

    link = _MutatingLink()
    chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    cards = {
        "THIEF_1": _card("THIEF_1", honesty=1, greed=5),
        "THIEF_2": _card("THIEF_2", honesty=1, greed=5),
        "OWNER": _card("OWNER", honesty=4, greed=1),
        "BYSTANDER": _card("BYSTANDER", honesty=4, greed=1),
    }
    people = [
        {
            "npc": npc,
            "name": npc,
            "guild": 12,
            "routine": [{
                "start": 0,
                "end": 0,
                "state": "ZS_STAND",
                "waypoint": "WP",
                "pos": pos,
            }],
        }
        for npc, pos in (
            ("THIEF_1", [20000.0, 0.0, 0.0]),
            ("THIEF_2", [20010.0, 0.0, 0.0]),
            ("OWNER", [25000.0, 0.0, 0.0]),
            ("BYSTANDER", [20050.0, 0.0, 0.0]),
        )
    ]
    link.engine = {
        "PC_HERO": {"pos": [0.0, 0.0, 0.0], "state": "alive"},
        "THIEF_1": {"pos": [20000.0, 0.0, 0.0], "state": "alive"},
        "THIEF_2": {"pos": [20010.0, 0.0, 0.0], "state": "alive"},
        "OWNER": {"pos": [25000.0, 0.0, 0.0], "state": "alive"},
        "BYSTANDER": {"pos": [20050.0, 0.0, 0.0], "state": "alive"},
    }
    link.chests["OWNER"] = [
        Chest(
            id="CHEST_LIVE",
            why="owner",
            pos=(20500.0, 0.0, 0.0),
            distance=4500.0,
            waypoint="WP",
            items=[{"item": "ITFO_BREAD", "name": "Хлеб", "count": 1}],
        )
    ]
    link.chest_owners["CHEST_LIVE"] = ("OWNER", "ITFO_BREAD")

    crimes = Crimes(link, chronicle, names=lambda npc: npc)  # type: ignore[arg-type]
    deeds = NpcCrimes(link, chronicle, crimes=crimes, cards=cards)  # type: ignore[arg-type]
    will = NpcWill(
        link,  # type: ignore[arg-type]
        chronicle,
        deeds,
        cards=cards,
        people=PeopleKnowledge(chronicle),
        rumors=SimpleNamespace(social=Social(people), clock=NOW),  # type: ignore[arg-type]
        memory=memory,
        clock=lambda: 100.0,
    )
    await will.tick(now=NOW)

    motives = chronicle.facts("npc_motive")
    assert [m["npc"] for m in motives] == ["THIEF_1"]

    await will.close()
    await deeds.close()
    await crimes.close()
    if chronicle._background:
        await asyncio.gather(*chronicle._background)
    memory.close()
