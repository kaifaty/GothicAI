"""Scale parity and O(delta_F) complexity contract tests for #2718 incremental chronicle projections."""

from __future__ import annotations

import json
from collections import defaultdict
from types import SimpleNamespace
from typing import Any

from gothic_ai import social
from gothic_ai.chronicle import Chronicle
from gothic_ai.concerns import Concerns
from gothic_ai.crime_react import CrimeReact
from gothic_ai.crimes import Crimes
from gothic_ai.identity import Identities
from gothic_ai.memory import MemoryStore
from gothic_ai.npc_cheat import keeps
from gothic_ai.people_knowledge import PeopleKnowledge, context_index, source_events
from gothic_ai.promise_breach import broken_promises, crime_silenced_npcs
from gothic_ai.protocol import Session
from gothic_ai.social import DAY, Rumors, Social

LOBART = "BAU_950_LOBART"
HILDA = "BAU_951_HILDA"
VINO = "BAU_952_VINO"
VATRAS = "VLK_439_VATRAS"
ANDRE = "MIL_311_ANDRE"
BANDIT = "BDT_1013_BANDIT_L"
DIEGO_OLD = "PC_THIEF"
DIEGO_NW = "PC_THIEF_NW"
NPCS = (LOBART, HILDA, VINO, VATRAS, ANDRE, DIEGO_OLD, DIEGO_NW)

FARM = [13608, 1753, -15600]
FIELD = [14678, 1642, -10000]
CITY = [10480, 320, 4920]


def _person(npc: str, name: str, *routine: tuple[int, int, list[int]], guild: int = 8) -> dict[str, Any]:
    return {
        "npc": npc,
        "name": name,
        "guild": guild,
        "routine": [
            {"start": s, "end": e, "state": "ZS_STAND", "waypoint": "WP", "pos": pos}
            for s, e, pos in routine
        ],
    }


PEOPLE = [
    _person(LOBART, "Лобарт", (7 * 60, 23 * 60, FARM), (23 * 60, 7 * 60, FIELD)),
    _person(HILDA, "Хильда", (8 * 60, 22 * 60, FARM), (22 * 60, 8 * 60, FIELD)),
    _person(VINO, "Вино", (8 * 60, 20 * 60, [9703, 1343, -9000]), (20 * 60, 23 * 60, FIELD)),
    _person(VATRAS, "Ватрас", (6 * 60, 22 * 60, CITY), guild=14),
    _person(ANDRE, "Андре", (6 * 60, 22 * 60, CITY), guild=2),
]


class _FakeLink:
    def __init__(self, branch: str = "A") -> None:
        self.listeners: list[Any] = []
        self.session: Session | None = Session(type="session", branch=branch)
        self.sent: list[Any] = []

    async def send(self, msg: Any) -> None:
        self.sent.append(msg)

    def emit(self, msg: Any) -> None:
        if isinstance(msg, Session):
            self.session = msg
        for listener in list(self.listeners):
            listener(msg)


class _StubChronicle:
    """Non-Chronicle baseline wrapper triggering the unindexed reference paths."""

    def __init__(self, facts: list[dict[str, Any]], memory: MemoryStore, *, cheat: bool = True) -> None:
        self._facts = facts
        self.memory = memory
        self.on_fact: list[Any] = []
        self.branch: str | None = "REF"
        self.npc_cheat_enabled = cheat

    def facts(self, kind: str | None = None) -> list[dict[str, Any]]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]

    def record(self, fact: dict[str, Any]) -> None:
        self._facts.append(fact)


class _StubDialogue:
    def __init__(self) -> None:
        self.remembered: list[tuple[str, str, str]] = []

    def remember(self, npc: str, name: str, text: str) -> None:
        self.remembered.append((npc, name, text))


def _stub_deals(crimes: Crimes) -> SimpleNamespace:
    return SimpleNamespace(
        crimes=crimes,
        debts={},
        day=1,
        on_day=[],
        on_reload=[],
        lies_of=lambda npc: ({}, set(), set()),
    )


def _rumor_snapshot(rumors: Rumors) -> dict[str, Any]:
    return {
        "rumors": {
            key: (
                r.quest,
                r.kind,
                r.about,
                r.about_name,
                r.title,
                dict(r.known),
                dict(r.since),
                set(r.silent),
                r.said,
                r.crime,
                r.subject,
                r.subject_name,
                r.text,
            )
            for key, r in rumors.rumors.items()
        },
        "dead": set(rumors.dead),
        "tells": dict(rumors.tells),
    }


def _seed_facts(store: MemoryStore, branch: str, facts: list[dict[str, Any]]) -> None:
    for fact in facts:
        store.add_fact(branch, json.dumps(fact, ensure_ascii=False))


def _build_scale_dataset(filler_count: int = 1650) -> list[dict[str, Any]]:
    """Build a mixed dataset exercising crimes, silences, covers, intents, testimonies, and rumors."""
    facts: list[dict[str, Any]] = []

    # 1. Crimes, witnesses, sides, deals, intents, silences, covers, testimonies, forgiveness.
    for i in range(40):
        cid = f"c{i}"
        kind = ("theft", "attack", "murder")[i % 3]
        victim = (LOBART, BANDIT, VATRAS)[i % 3]
        facts.append({
            "fact": "crime",
            "id": cid,
            "kind": kind,
            "victim": victim,
            "owner": victim,
            "item": "ITMI_GOLD",
            "count": 10 + i,
            "community": "city" if victim == VATRAS else "farm",
            "day": 1 + (i % 4),
            "hour": 9,
            "minute": i % 60,
        })
        witness = (HILDA, VINO, LOBART)[i % 3]
        facts.append({"fact": "crime_seen", "npc": witness, "crime": cid, "day": 1})
        if i % 4 == 0:
            facts.append({"fact": "crime_seen", "npc": VINO, "crime": cid, "day": 1})
        if i % 5 == 0:
            facts.append({"fact": "crime_side", "npc": witness, "crime": cid, "why": "fought"})
            # Duplicate side to verify first-wins parity.
            facts.append({"fact": "crime_side", "npc": witness, "crime": cid, "why": "hostile"})
        if i % 6 == 0:
            facts.append({"fact": "forgiven", "npc": witness, "crime": cid})
        if i % 7 == 0:
            deal_id = f"deal_c{i}"
            facts.append({
                "fact": "deal",
                "deal": deal_id,
                "npc": witness,
                "silence": [f"crime:{cid}"],
                "cover": {"crime": cid},
                "at": 100 + i,
            })
            facts.append({
                "fact": "npc_intent",
                "deal": deal_id,
                "npc": witness,
                "keeps": (i % 14 != 0),
                "how": ["silence", "cover"],
                "why": "dishonesty" if i % 14 == 0 else "honesty",
            })
            facts.append({"fact": "silenced", "npc": witness, "crime": cid, "deal": deal_id})
            facts.append({
                "fact": "silenced",
                "npc": witness,
                "crime": cid,
                "deal": deal_id,
                "cover": deal_id,
            })
        if i % 4 == 1:
            facts.append({
                "fact": "testimony",
                "id": f"t{i}",
                "npc": victim,
                "witness": witness,
                "witness_name": witness,
                "crime_told": [] if i % 8 == 1 else [cid],
                "crime_saw": [cid],
                "cover": f"deal_c{i}" if i % 8 == 1 else "",
                "day": 2,
            })
        if i % 9 == 0:
            facts.append({"fact": "crime_known", "crime": cid, "community": "farm"})
        if i % 3 == 2:
            # Plain murder rumor followed by justified murder rumor upgrade.
            facts.append({
                "fact": "rumor",
                "quest": f"crime:{cid}",
                "kind": kind,
                "about": witness,
                "subject": "PLAYER",
                "from": witness,
                "to": VATRAS,
                "hops": 1,
                "crime": cid,
                "day": 2,
            })
            facts.append({
                "fact": "rumor",
                "quest": f"crime:{cid}",
                "kind": kind,
                "about": witness,
                "subject": "PLAYER",
                "from": HILDA,
                "to": VATRAS,
                "hops": 2,
                "crime": cid,
                "excuse": "fought",
                "excuse_by": HILDA,
                "excuse_by_name": "Хильда",
                "day": 2,
            })
        if i % 8 == 3:
            facts.append({"fact": "crime_suspected", "npc": LOBART, "crime": cid, "suspect": "PLAYER"})

    # 2. PeopleKnowledge context-joined sources, blames, refutations, fame, and rumors.
    for i in range(40):
        tid = f"exp_t{i}"
        facts.append({
            "fact": "testimony",
            "id": tid,
            "npc": LOBART,
            "witness": VINO,
            "witness_name": "Вино",
            "name": "Лобарт",
            "crime_told": [],
            "crime_saw": [],
            "day": 2,
        })
        facts.append({
            "fact": "exposed",
            "testimony": tid,
            "npc": LOBART,
            "liar": VINO,
            "day": 2,
        })
        did = f"nb_d{i}"
        facts.append({
            "fact": "deal",
            "id": did,
            "deal": did,
            "npc": HILDA,
            "npc_name": "Хильда",
            "day": 2,
        })
        facts.append({
            "fact": "npc_broken",
            "deal": did,
            "npc": HILDA,
            "how": "unpaid",
            "witnesses": [LOBART, DIEGO_OLD],
            "witness_names": {LOBART: "Лобарт", DIEGO_OLD: "Диего"},
            "day": 2,
        })
        ncid = f"nc{i}"
        facts.append({
            "fact": "npc_crime",
            "id": ncid,
            "kind": "theft" if i % 2 == 0 else "attack",
            "culprit": VINO,
            "culprit_name": "Вино",
            "victim": LOBART,
            "victim_name": "Лобарт",
            "day": 2,
        })
        facts.append({
            "fact": "npc_crime_seen",
            "crime": ncid,
            "npc": DIEGO_NW if i % 2 == 0 else HILDA,
            "name": "Диего" if i % 2 == 0 else "Хильда",
            "day": 2,
        })
        if i % 5 == 0:
            facts.append({
                "fact": "blamed",
                "id": f"bl_{i}_a",
                "npc": LOBART,
                "name": "Лобарт",
                "crime": f"c{i}",
                "culprit": VINO,
                "culprit_name": "Вино",
                "title": f"blame a {i}",
                "day": 2,
            })
            facts.append({
                "fact": "blamed",
                "id": f"bl_{i}_b",
                "npc": LOBART,
                "name": "Лобарт",
                "crime": f"c{i}",
                "culprit": HILDA,
                "culprit_name": "Хильда",
                "title": f"blame b {i}",
                "day": 2,
            })
            if i % 10 == 0:
                facts.append({"fact": "blame_refuted", "blamed": f"bl_{i}_b"})
        if i % 4 == 0:
            facts.append({
                "fact": "rumor",
                "quest": f"exposed:{tid}",
                "kind": "cover",
                "about": LOBART,
                "about_name": "Лобарт",
                "subject": VINO,
                "subject_name": "Вино",
                "from": LOBART,
                "from_name": "Лобарт",
                "to": VATRAS,
                "hops": 1,
                "day": 3,
            })
        if i % 6 == 0:
            facts.append({
                "fact": "found_out",
                "quest": f"MIS_LIE_{i}",
                "npc": HILDA,
                "name": "Хильда",
                "title": f"Ложь {i}",
                "crime": f"c{i}",
                "day": 2,
            })

    facts.append({
        "fact": "feat_fame",
        "feat": "DRAGON_SLAYER",
        "title": "Убийца драконов",
        "text": "победил дракона",
        "witnesses": [DIEGO_OLD, HILDA],
        "day": 3,
    })
    facts.append({
        "fact": "rumor",
        "quest": "DRAGON_SLAYER",
        "feat": "DRAGON_SLAYER",
        "kind": "fame",
        "about": "PLAYER",
        "subject": "PLAYER",
        "title": "Убийца драконов",
        "text": "победил дракона",
        "from": HILDA,
        "from_name": "Хильда",
        "to": VATRAS,
        "hops": 1,
        "day": 3,
    })
    facts.append({"fact": "died", "npc": BANDIT, "name": "Бандит", "tag": "BDT", "killer": "PLAYER"})

    # 3. Filler facts to reach the requested size.
    for i in range(filler_count):
        facts.append({"fact": "belief", "npc": LOBART, "key": f"b{i}", "value": i})

    return facts


def _assert_full_parity(
    chronicle: Chronicle,
    crimes: Crimes,
    concerns: Concerns,
    pk: PeopleKnowledge,
    rumors: Rumors,
    testimonies: list[dict[str, Any]],
    *,
    people_meta: dict[str, dict[str, Any]],
) -> None:
    """Compare every indexed projection against a fresh unindexed reference over the same facts."""
    raw_facts = chronicle.facts()
    ref_chronicle = _StubChronicle(
        raw_facts,
        chronicle.memory,
        cheat=getattr(chronicle, "npc_cheat_enabled", True),
    )
    ref_link = _FakeLink("REF")
    ref_crimes = Crimes(ref_link, ref_chronicle, cover=crimes.cover)  # type: ignore[arg-type]
    ref_crimes.people = dict(people_meta)
    CrimeReact(ref_link, ref_crimes)  # type: ignore[arg-type]
    ref_concerns = Concerns(ref_link, ref_chronicle, _stub_deals(ref_crimes))  # type: ignore[arg-type]
    ref_pk = PeopleKnowledge(ref_chronicle)  # type: ignore[arg-type]
    ref_rumors = Rumors.__new__(Rumors)
    ref_rumors.link = ref_link  # type: ignore[assignment]
    ref_rumors.dialogue = _StubDialogue()  # type: ignore[assignment]
    ref_rumors.chronicle = ref_chronicle  # type: ignore[assignment]
    ref_rumors.crimes = ref_crimes
    ref_rumors.social = rumors.social
    ref_rumors.rumors = {}
    ref_rumors.dead = set()
    ref_rumors.tells = defaultdict(int)
    ref_rumors.waiting = None
    for fact in raw_facts:
        ref_rumors._on_fact(fact, loading=True)

    for npc in NPCS:
        assert crimes.known(npc) == ref_crimes.known(npc)
        assert crimes.seen(npc) == ref_crimes.seen(npc)
        assert concerns.of(npc) == ref_concerns.of(npc)
        assert pk.of(npc) == ref_pk.of(npc)
        assert pk.context(npc) == ref_pk.context(npc)
        for cid in ("c0", "c1", "c2", "c5", "c7", "c14", "c20"):
            assert crimes.excuse(npc, cid) == ref_crimes.excuse(npc, cid)
            assert crimes.side(npc, cid) == ref_crimes.side(npc, cid)
            assert crimes.crime(cid) == ref_crimes.crime(cid)
            assert crime_silenced_npcs(chronicle, cid, cover=crimes.cover) == crime_silenced_npcs(
                ref_chronicle, cid, cover=crimes.cover
            )
            assert broken_promises(
                chronicle, npc, crime=cid, cover=crimes.cover
            ) == broken_promises(ref_chronicle, npc, crime=cid, cover=crimes.cover)

    for t in testimonies:
        assert crimes.testimony_crimes(t) == ref_crimes.testimony_crimes(t)
        assert crimes.testimony_crimes(dict(t)) == ref_crimes.testimony_crimes(dict(t))

    for i in range(0, 35, 7):
        for how in ("silence", "cover"):
            assert keeps(chronicle, f"deal_c{i}", how) == keeps(ref_chronicle, f"deal_c{i}", how)

    assert _rumor_snapshot(rumors) == _rumor_snapshot(ref_rumors)


async def test_scale_2000_facts_exact_parity_and_o_delta_f(monkeypatch):
    monkeypatch.setattr(social, "P_MEET", 1.0)
    monkeypatch.setattr(social, "P_DEAL", 0.0)

    store = MemoryStore(":memory:")
    store.identities = Identities({"diego": [DIEGO_OLD, DIEGO_NW]})
    link = _FakeLink("A")
    chronicle = Chronicle(link, store)  # type: ignore[arg-type]
    facts = _build_scale_dataset(1650)
    assert len(facts) >= 2000
    _seed_facts(store, "A", facts)

    people_meta = {p["npc"]: {"guild": p["guild"], "npctype": 0} for p in PEOPLE}
    crimes = Crimes(link, chronicle)  # type: ignore[arg-type]
    crimes.people = dict(people_meta)
    CrimeReact(link, crimes)  # type: ignore[arg-type]
    concerns = Concerns(link, chronicle, _stub_deals(crimes))  # type: ignore[arg-type]
    pk = PeopleKnowledge(chronicle)
    rumors = Rumors(link, _StubDialogue(), chronicle, crimes=crimes)  # type: ignore[arg-type]
    rumors.social = Social(PEOPLE, None)

    testimonies = [f for f in chronicle.facts("testimony") if f.get("cover")]
    assert testimonies

    # 1. Parity across all combinations of dynamic cover & npc_cheat_enabled switches.
    for cover in (True, False):
        crimes.cover = cover
        for cheat in (True, False):
            chronicle.npc_cheat_enabled = cheat  # type: ignore[attr-defined]
            concerns._cache.clear()
            rumors._load()
            _assert_full_parity(
                chronicle, crimes, concerns, pk, rumors, testimonies, people_meta=people_meta
            )

    # Restore defaults & warm indices on F >= 2,000 facts.
    crimes.cover = True
    chronicle.npc_cheat_enabled = True  # type: ignore[attr-defined]
    concerns._cache.clear()
    rumors._load()
    for npc in NPCS:
        crimes.known(npc)
        concerns.of(npc)
        pk.of(npc)
        pk.context(npc)
    keeps(chronicle, "deal_c0", "silence")
    crime_silenced_npcs(chronicle, "c0", cover=True)
    assert context_index(chronicle) is not None

    # 2. Spy on chronicle.facts and chronicle.entries_since to assert O(1) steady-state & O(delta_F) updates.
    facts_calls = 0
    since_calls = 0
    since_entries = 0
    orig_facts = chronicle.facts
    orig_entries_since = chronicle.entries_since

    def spy_facts(kind: str | None = None) -> list[dict[str, Any]]:
        nonlocal facts_calls
        facts_calls += 1
        return orig_facts(kind)

    def spy_entries_since(seq: int = 0, kind: str | None = None):
        nonlocal since_calls, since_entries
        since_calls += 1
        branch, head, entries = orig_entries_since(seq, kind)
        since_entries += len(entries)
        return branch, head, entries

    chronicle.facts = spy_facts  # type: ignore[method-assign]
    chronicle.entries_since = spy_entries_since  # type: ignore[method-assign]

    # Steady-state: 50 repeated queries across all 4 projections -> 0 chronicle.facts() calls, 0 new entries.
    sample_rumor = next(r for r in rumors.rumors.values() if r.crime == "c2" and r.kind == "murder")
    for _ in range(10):
        for npc in (LOBART, HILDA, VINO, VATRAS, DIEGO_NW):
            crimes.known(npc)
            crimes.excuse(npc, "c2")
            concerns._crime_witnesses(npc)
            pk.of(npc)
            pk.context(npc)
            keeps(chronicle, "deal_c14", "silence")
            crime_silenced_npcs(chronicle, "c7", cover=True)
        crimes.testimony_crimes(testimonies[0])
        rumors._new_to(sample_rumor, HILDA, VATRAS)

    assert facts_calls == 0
    assert since_calls > 0
    assert since_entries == 0

    # Incremental update: record delta_F = 5 new facts and query every projection once.
    # Reset since_entries BEFORE recording delta so the O(delta_F) bound covers both
    # on_fact hooks (including context_index) and subsequent queries.
    delta = [
        {
            "fact": "crime",
            "id": "c_new",
            "kind": "theft",
            "victim": LOBART,
            "day": 4,
            "hour": 10,
            "minute": 0,
        },
        {"fact": "crime_seen", "npc": HILDA, "crime": "c_new", "day": 4},
        {"fact": "npc_crime", "id": "nc_new", "kind": "theft", "culprit": VINO, "victim": LOBART, "day": 4},
        {"fact": "npc_crime_seen", "crime": "nc_new", "npc": DIEGO_NW, "name": "Диего", "day": 4},
        {"fact": "forgiven", "npc": HILDA, "crime": "c_new"},
    ]
    facts_calls_before_query = facts_calls
    since_entries = 0
    for f in delta:
        chronicle.record(f)

    crimes.known(HILDA)
    concerns._crime_witnesses(HILDA)
    pk.of(DIEGO_OLD)
    pk.context(DIEGO_OLD)
    keeps(chronicle, "deal_c0", "silence")
    crime_silenced_npcs(chronicle, "c_new", cover=True)

    assert facts_calls == facts_calls_before_query == 0
    # Each projection reads at most len(delta) entries instead of rescanning F >= 2,000 facts.
    assert since_entries <= len(delta) * 6
    assert since_entries < 100

    # Rumors.spread() on the 2,000-fact chronicle uses indexed crimes/betrayed with 0 facts() scans.
    facts_calls = 0
    since_entries = 0
    told = rumors.spread(3 * DAY + 8 * 60, 3 * DAY + 9 * 60)
    assert told > 0
    assert facts_calls == 0

    # Restore original methods and verify exact parity after incremental facts + spread.
    chronicle.facts = orig_facts  # type: ignore[method-assign]
    chronicle.entries_since = orig_entries_since  # type: ignore[method-assign]
    concerns._cache.clear()
    _assert_full_parity(
        chronicle, crimes, concerns, pk, rumors, testimonies, people_meta=people_meta
    )


async def test_branch_save_load_rollback_and_dynamic_flags_parity():
    store = MemoryStore(":memory:")
    store.identities = Identities({"diego": [DIEGO_OLD, DIEGO_NW]})
    link = _FakeLink("A")
    chronicle = Chronicle(link, store)  # type: ignore[arg-type]

    people_meta = {p["npc"]: {"guild": p["guild"], "npctype": 0} for p in PEOPLE}
    crimes = Crimes(link, chronicle)  # type: ignore[arg-type]
    crimes.people = dict(people_meta)
    CrimeReact(link, crimes)  # type: ignore[arg-type]
    concerns = Concerns(link, chronicle, _stub_deals(crimes))  # type: ignore[arg-type]
    pk = PeopleKnowledge(chronicle)
    rumors = Rumors(link, _StubDialogue(), chronicle, crimes=crimes)  # type: ignore[arg-type]

    base_facts = _build_scale_dataset(0)
    _seed_facts(store, "A", base_facts)
    split_seq = chronicle.entries()[-1][0]

    # Advance branch A past the save point with mutations that alter every projection.
    post_save_a = [
        {"fact": "forgiven", "npc": HILDA, "crime": "c0"},
        {"fact": "silenced", "npc": VINO, "crime": "c1", "deal": "deal_post_a"},
        {"fact": "npc_intent", "deal": "deal_c7", "npc": HILDA, "keeps": False, "how": ["silence", "cover"]},
        {"fact": "crime_known", "crime": "c2", "community": "farm"},
        {"fact": "died", "npc": VINO, "name": "Вино", "tag": "FARM", "killer": "PLAYER"},
        {"fact": "blame_refuted", "blamed": "bl_5_b"},
    ]
    _seed_facts(store, "A", post_save_a)
    rumors._load()
    concerns._cache.clear()
    testimonies_a = [f for f in chronicle.facts("testimony") if f.get("cover")]
    _assert_full_parity(
        chronicle, crimes, concerns, pk, rumors, testimonies_a, people_meta=people_meta
    )

    # Load save on rolled-back branch B (forked from A at split_seq): post_save_a MUST vanish.
    link.emit(Session(type="session", branch="B", parent="A", parent_seq=split_seq))
    crimes.people = dict(people_meta)
    concerns._cache.clear()
    testimonies_b = [f for f in chronicle.facts("testimony") if f.get("cover")]
    _assert_full_parity(
        chronicle, crimes, concerns, pk, rumors, testimonies_b, people_meta=people_meta
    )
    assert not any(f.get("npc") == VINO for f in chronicle.facts("died"))

    # Diverge branch B with different facts, then flip cover & cheat flags without adding facts.
    _seed_facts(
        store,
        "B",
        [
            {"fact": "crime", "id": "c_b", "kind": "murder", "victim": LOBART, "day": 5},
            {"fact": "crime_seen", "npc": HILDA, "crime": "c_b", "day": 5},
            {
                "fact": "deal",
                "deal": "d_b",
                "npc": HILDA,
                "silence": ["crime:c_b"],
                "cover": {"crime": "c_b"},
            },
            {"fact": "npc_intent", "deal": "d_b", "npc": HILDA, "keeps": False, "how": ["silence"]},
        ],
    )
    rumors._load()
    for cover in (False, True):
        crimes.cover = cover
        for cheat in (False, True):
            chronicle.npc_cheat_enabled = cheat  # type: ignore[attr-defined]
            concerns._cache.clear()
            rumors._load()
            _assert_full_parity(
                chronicle, crimes, concerns, pk, rumors, testimonies_b, people_meta=people_meta
            )

    # Switch back to branch A, then to branch None.
    link.emit(Session(type="session", branch="A"))
    crimes.people = dict(people_meta)
    concerns._cache.clear()
    _assert_full_parity(
        chronicle, crimes, concerns, pk, rumors, testimonies_a, people_meta=people_meta
    )

    chronicle.branch = None
    assert crimes.known(HILDA) == []
    assert concerns._crime_witnesses(HILDA) == []
    assert pk.of(LOBART) == []
    assert keeps(chronicle, "deal_c7", "silence") is True


async def test_out_of_order_context_testimony_silence_boundary_and_concerns_cache_identity():
    store = MemoryStore(":memory:")
    store.identities = Identities({"diego": [DIEGO_OLD, DIEGO_NW]})
    link = _FakeLink("A")
    chronicle = Chronicle(link, store)  # type: ignore[arg-type]

    crimes = Crimes(link, chronicle, cover=False)  # type: ignore[arg-type]
    concerns = Concerns(link, chronicle, _stub_deals(crimes))  # type: ignore[arg-type]
    pk = PeopleKnowledge(chronicle)

    # 1. Out-of-order context: source fact recorded BEFORE its context fact.
    chronicle.record({"fact": "npc_crime_seen", "crime": "nc_late", "npc": DIEGO_OLD, "name": "Диего"})
    assert pk.of(DIEGO_NW) == []
    chronicle.record({
        "fact": "npc_crime",
        "id": "nc_late",
        "kind": "theft",
        "culprit": VINO,
        "culprit_name": "Вино",
        "victim": LOBART,
        "victim_name": "Лобарт",
        "day": 1,
    })
    entries = pk.of(DIEGO_NW)
    assert len(entries) == 1 and entries[0].subject == VINO and entries[0].kind == "npc_theft"
    # Backwards-compatible 2-arg source_events still works identically.
    raw = chronicle.facts()
    assert source_events(raw[0], raw) == entries

    # 2. Testimony silence ordering boundary with cover=False:
    #    c_before is silenced BEFORE testimony -> hidden; c_after is silenced AFTER testimony -> still told.
    chronicle.record({"fact": "crime", "id": "c_before", "kind": "theft", "victim": LOBART, "day": 1})
    chronicle.record({"fact": "crime", "id": "c_after", "kind": "theft", "victim": LOBART, "day": 1})
    chronicle.record({"fact": "silenced", "npc": HILDA, "crime": "c_before", "deal": "d_before"})
    testimony = {
        "fact": "testimony",
        "id": "t_boundary",
        "npc": LOBART,
        "witness": HILDA,
        "crime_told": [],
        "crime_saw": ["c_before", "c_after"],
        "cover": "d_cover",
    }
    chronicle.record(testimony)
    chronicle.record({"fact": "silenced", "npc": HILDA, "crime": "c_after", "deal": "d_after"})

    assert crimes.testimony_crimes(testimony) == ["c_after"]
    assert crimes.testimony_crimes(dict(testimony)) == ["c_after"]

    # 3. Concerns._cache preserves exact list object identity across unrelated facts.
    cached = concerns.of(LOBART)
    chronicle.record({"fact": "belief", "npc": LOBART, "key": "k", "value": 1})
    chronicle.record({"fact": "died", "npc": BANDIT, "name": "Бандит", "tag": "BDT", "killer": "PLAYER"})
    assert concerns.of(LOBART) is cached
