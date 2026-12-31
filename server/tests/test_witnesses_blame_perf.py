from __future__ import annotations

import asyncio
import copy
import json
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.blame import Blame
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crimes import Crimes
from gothic_ai.face_cues import _stakes as face_stakes
from gothic_ai.identity import Identities
from gothic_ai.llm import Message, ToolCall
from gothic_ai.memory import MemoryStore
from gothic_ai.npc_crimes import NpcCrimes
from gothic_ai.perception import PerceptionDesk
from gothic_ai.protocol import Session
from gothic_ai.sightings import Sighting, Sightings
from gothic_ai.storyguard import StoryGuard
from gothic_ai.witnesses import CONCERN_MIN, DAY, HERO, KEPT_MIN, Witnesses
from gothic_ai.witnesses import Testimony as WitnessTestimony
from tests.test_crimes import HILDA, LOBART
from tests.test_npc_crimes import NAMES, THIEF, VICTIM, NpcLink
from tests.test_sightings import BOOK
from tests.test_witnesses import ANDRE, Social

BYSTANDER = "VLK_900_BYSTANDER"
AT_DAY2 = 2 * DAY + 10 * 60


class _StubChronicle:
    """Non-Chronicle oracle that forces legacy `facts()` scans in Witnesses and Blame."""

    def __init__(self, branch: str = "A") -> None:
        self.branch: str | None = branch
        self.npc_cheat_enabled = True
        self.memory = SimpleNamespace(identities=Identities())
        self.on_fact: list[Any] = []
        self._facts: list[Fact] = []

    def facts(self, kind: str | None = None) -> list[Fact]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]

    def record(self, fact: Fact) -> int:
        payload = copy.deepcopy(fact)
        self._facts.append(payload)
        for listener in list(self.on_fact):
            listener(payload)
        return len(self._facts)


class _StubDialogue:
    def __init__(self, trigger_text: str = "") -> None:
        self.conversations: dict[str, Any] = {}
        self.notes: list[tuple[str, str]] = []
        self.extensions: list[Any] = []
        self.debug_leak = None
        self.personas = SimpleNamespace(cards={})
        self._trigger_text = trigger_text

    def open(self, npc: str, name: str) -> Any:
        return self.conversations.setdefault(
            npc,
            SimpleNamespace(
                npc=npc,
                persona=SimpleNamespace(name=name),
                intent=SimpleNamespace(attitude="neutral", goal=""),
                memory=SimpleNamespace(entries=[]),
                trigger=Message("user", self._trigger_text) if self._trigger_text else None,
            ),
        )

    def remember(self, npc: str, name: str, text: str) -> None:
        self.notes.append((npc, text))

    def change_intent(self, npc: str, name: str, **fields: Any) -> None:
        conv = self.open(npc, name)
        for key, value in fields.items():
            setattr(conv.intent, key, value)

    def guild_of(self, npc: str) -> int:
        return 8


def _sight(who: str, name: str, start: int, end: int, place_id: str = "FARM1_PASTURE") -> dict[str, Any]:
    return Sighting(
        who,
        name,
        start,
        end,
        places=["на пастбище"],
        place_ids=[place_id],
    ).record()


def _seed(store: MemoryStore, branch: str, stub: _StubChronicle | None, facts: list[Fact]) -> None:
    for fact in facts:
        store.add_fact(branch, json.dumps(fact, ensure_ascii=False))
        if stub is not None:
            stub._facts.append(copy.deepcopy(fact))


def _make_witness_stack(
    chronicle: Any,
    link: NpcLink,
    store: MemoryStore,
    *,
    cover: bool = True,
    npc_crimes: bool = True,
) -> tuple[Witnesses, Crimes, _StubDialogue]:
    dialogue = _StubDialogue("Спроси Хильду, где я был.")
    social = Social()
    desk = PerceptionDesk(link, social=lambda: social, places=BOOK)  # type: ignore[arg-type,return-value]
    crimes = Crimes(
        link,
        chronicle,
        places=BOOK,
        names=lambda npc: NAMES.get(npc, npc),
        cover=cover,
    )
    sightings = Sightings(link, store, desk, chronicle, crimes=crimes)
    wit = Witnesses(
        link,
        dialogue,  # type: ignore[arg-type]
        sightings,
        desk,
        chronicle,
        StoryGuard(None),
        social=lambda: social,  # type: ignore[arg-type,return-value]
        crimes=crimes,
        cover=cover,
        npc_crimes=npc_crimes,
    )
    wit.now = AT_DAY2
    dialogue.extensions.append(wit)
    return wit, crimes, dialogue


def _build_witness_dataset() -> list[Fact]:
    facts: list[Fact] = []
    # 2,000+ filler facts across unrelated NPCs so O(F) regressions stand out clearly.
    for i in range(1950):
        facts.append({"fact": "paid", "quest": f"Q_{i}", "npc": f"NPC_{i % 40}", "gold": 10})
    for i in range(120):
        facts.append(
            {
                "fact": "testimony",
                "id": f"OTHER_T_{i}",
                "npc": f"NPC_{i % 30}",
                "name": "Другой",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": f"фраза {i}",
                "tier": "near",
                "at": AT_DAY2 - 120,
                "minute": AT_DAY2 - 60,
                "saw": [],
                "told": [],
            }
        )

    # Open, closed, duplicated, lapsed, and out-of-order inquiries.
    facts.extend(
        [
            {
                "fact": "testimony",
                "id": "Q_PRECLOSED",
                "npc": ANDRE,
                "name": "Андре",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "раньше ответа",
                "tier": "near",
                "at": AT_DAY2 - 200,
                "minute": AT_DAY2 - 180,
                "saw": [],
                "told": [],
            },
            {
                "fact": "inquiry",
                "id": "Q_PRECLOSED",
                "npc": ANDRE,
                "name": "Андре",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "повтор после ответа",
                "minute": AT_DAY2 - 170,
                "meets": AT_DAY2 + 60,
            },
            {
                "fact": "inquiry",
                "id": "Q_OPEN_1",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": "первая версия",
                "minute": AT_DAY2 - 90,
                "meets": AT_DAY2 + 120,
            },
            {
                "fact": "inquiry",
                "id": "Q_OPEN_1",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": "вторая версия",
                "minute": AT_DAY2 - 80,
                "meets": AT_DAY2 + 140,
            },
            {
                "fact": "inquiry",
                "id": "Q_NPC_OPEN",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "Вино не брал кубок",
                "minute": AT_DAY2 - 50,
                "meets": AT_DAY2 + 90,
                "about": THIEF,
                "about_name": "Вино",
            },
            {
                "fact": "inquiry",
                "id": "Q_LAPSED",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": VICTIM,
                "witness_name": "Малет",
                "said": "устарело",
                "minute": AT_DAY2 - 300,
                "meets": AT_DAY2 - 10,
            },
            {"fact": "inquiry_lapsed", "id": "Q_LAPSED", "why": "dead"},
            {"fact": "died", "npc": "bau_dead_1"},
        ]
    )

    # Crimes, NPC crimes, covers, and ordinary silences (before & after testimonies).
    facts.extend(
        [
            {
                "fact": "crime",
                "id": "C_HERO_1",
                "kind": "theft",
                "owner": LOBART,
                "item": "ITMI_GOLDCHALICE",
                "item_name": "Кубок",
                "day": 2,
                "hour": 8,
                "minute": 0,
            },
            {
                "fact": "crime",
                "id": "C_HERO_2",
                "kind": "theft",
                "owner": LOBART,
                "item": "ITFO_BREAD",
                "item_name": "Хлеб",
                "day": 2,
                "hour": 8,
                "minute": 10,
            },
            {"fact": "crime_seen", "npc": HILDA, "crime": "C_HERO_1"},
            {"fact": "crime_seen", "npc": HILDA, "crime": "C_HERO_2"},
            {
                "fact": "npc_crime",
                "id": "NC_1",
                "kind": "theft",
                "culprit": THIEF,
                "owner": LOBART,
                "item": "ITMI_GOLDCHALICE",
                "item_name": "Кубок",
                "day": 2,
                "hour": 8,
                "minute": 20,
            },
            {
                "fact": "npc_crime",
                "id": "NC_2",
                "kind": "attack",
                "culprit": THIEF,
                "victim": LOBART,
                "day": 2,
                "hour": 8,
                "minute": 30,
            },
            {"fact": "npc_crime_seen", "npc": HILDA, "crime": "NC_1"},
            {"fact": "npc_crime_suspected", "npc": LOBART, "crime": "NC_1", "suspect": THIEF},
            {"fact": "rumor", "to": LOBART, "from": HILDA, "crime": "NC_2"},
            # Ordinary silence BEFORE testimony T_COVER (kept) + deal silence BEFORE T_COVER (dishonest).
            {"fact": "silenced", "npc": HILDA, "crime": "C_HERO_1", "deal": "D_SIL_BEFORE"},
            {"fact": "deal", "deal": "D_SIL_CHEAT", "npc": HILDA, "silence": ["crime:C_HERO_2"]},
            {
                "fact": "npc_intent",
                "deal": "D_SIL_CHEAT",
                "npc": HILDA,
                "keeps": False,
                "how": ["silence"],
            },
            # Covers: applied covered deal + unapplied raw deal + overridden npc + dishonest deal.
            {
                "fact": "deal",
                "deal": "D_COV_APPLIED",
                "npc": HILDA,
                "cover": {"day": 2, "crime": "C_HERO_1", "vouch": "Он был со мной."},
            },
            {
                "fact": "covered",
                "deal": "D_COV_APPLIED",
                "npc": HILDA,
                "day": 2,
                "crime": "C_HERO_1",
                "vouch": "Он был со мной.",
            },
            {
                "fact": "deal",
                "deal": "D_COV_RAW",
                "npc": ANDRE,
                "cover": {"npc": HILDA, "day": 2, "vouch": "Видел на дороге."},
            },
            {
                "fact": "deal",
                "deal": "D_COV_CHEAT",
                "npc": HILDA,
                "cover": {"day": 2, "crime": "C_HERO_2", "vouch": "Никого не было."},
            },
            {
                "fact": "npc_intent",
                "deal": "D_COV_CHEAT",
                "npc": HILDA,
                "keeps": False,
                "how": ["cover"],
            },
        ]
    )

    hero_sight = _sight(HERO, "Я", AT_DAY2 - 120, AT_DAY2 - 100)
    npc_sight = _sight(THIEF, "Вино", AT_DAY2 - 110, AT_DAY2 - 95)

    # Testimonies for LOBART: equal-minute tie, legacy numeric `about`, covered, far concerns & expired.
    facts.extend(
        [
            {
                "fact": "testimony",
                "id": "T_COVER",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "я всё утро был в городе у гавани",
                "tier": "near",
                "at": AT_DAY2 - 90,
                "minute": AT_DAY2 - 30,
                "saw": [hero_sight],
                "told": [],
                "crime_saw": ["C_HERO_1", "C_HERO_2"],
                "crime_told": [],
                "cover": "D_COV_APPLIED",
                "vouch": "Он был со мной.",
            },
            # Silence recorded AFTER T_COVER must not retroactively hide C_HERO_2 under --no-cover.
            {"fact": "silenced", "npc": HILDA, "crime": "C_HERO_2", "deal": "D_SIL_AFTER"},
            {
                "fact": "testimony",
                "id": "T_TIE_1",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": "я не брал меч",
                "tier": "far",
                "about": AT_DAY2 - 100,  # legacy numeric timestamp in `about`
                "minute": AT_DAY2 - 30,  # ties with T_COVER!
                "saw": [hero_sight],
                "told": [hero_sight],
            },
            {
                "fact": "testimony",
                "id": "T_FAR_ACTIVE",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": VICTIM,
                "witness_name": "Малет",
                "said": "я пас овец на южном холме",
                "tier": "far",
                "at": AT_DAY2 - 80,
                "minute": AT_DAY2 - 40,
                "saw": [hero_sight],
                "told": [hero_sight],
            },
            {
                "fact": "testimony",
                "id": "T_FAR_SPOKEN",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": VICTIM,
                "witness_name": "Малет",
                "said": "я чинил телегу",
                "tier": "far",
                "at": AT_DAY2 - 75,
                "minute": AT_DAY2 - 45,
                "saw": [hero_sight],
                "told": [hero_sight],
            },
            {"fact": "initiative", "npc": LOBART, "occasion": "witness:T_FAR_SPOKEN"},
            {
                "fact": "testimony",
                "id": "T_FAR_CAUGHT_BY_WORDS",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": "я пил пиво в таверне",
                "tier": "far",
                "at": AT_DAY2 - 70,
                "minute": AT_DAY2 - 50,
                "saw": [hero_sight],
                "told": [hero_sight],
            },
            {
                "fact": "caught",
                "npc": LOBART,
                "said": True,
                "title": "я пил пиво в таверне",
                "quest": "LIE_TAVERN",
            },
            {
                "fact": "testimony",
                "id": "T_NPC_ABOUT",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "Вино не заходил в сарай",
                "tier": "near",
                "at": AT_DAY2 - 60,
                "minute": AT_DAY2 - 20,
                "about": THIEF,
                "about_name": "Вино",
                "saw": [npc_sight],
                "told": [npc_sight],
                "crime_saw": ["NC_1"],
                "crime_told": ["NC_1"],
            },
            {
                "fact": "testimony",
                "id": "T_FAR_EXPIRED",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": ANDRE,
                "witness_name": "Андре",
                "said": "вчера был у ворот",
                "tier": "far",
                "at": AT_DAY2 - CONCERN_MIN - 90,
                "minute": AT_DAY2 - CONCERN_MIN - 30,
                "saw": [hero_sight],
                "told": [hero_sight],
            },
        ]
    )
    return facts


async def test_witnesses_parity_at_scale_and_fast_path(monkeypatch: pytest.MonkeyPatch) -> None:
    dataset = _build_witness_dataset()
    assert len(dataset) >= 2000

    store_opt, store_ref = MemoryStore(":memory:"), MemoryStore(":memory:")
    link_opt, link_ref = NpcLink(), NpcLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle("A")
    _seed(store_opt, "A", chron_ref, dataset)

    wit_opt, crimes_opt, dlg_opt = _make_witness_stack(chron_opt, link_opt, store_opt)
    wit_ref, crimes_ref, dlg_ref = _make_witness_stack(chron_ref, link_ref, store_ref)
    try:
        # 1. _load() parity on open / duplicate / lapsed / out-of-order inquiries.
        assert wit_opt.inquiries == wit_ref.inquiries
        assert set(wit_opt.inquiries) == {"Q_OPEN_1", "Q_NPC_OPEN"}
        assert wit_opt.inquiries["Q_OPEN_1"].said == "вторая версия"

        # Warm index once so steady-state spies verify 0 full Chronicle.entries scans.
        wit_opt.testimonies(LOBART)

        entries_calls = 0
        orig_entries = Chronicle.entries

        def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(self, kind)

        testimony_of_calls = 0
        orig_testimony_of = WitnessTestimony.of.__func__

        @classmethod  # type: ignore[misc]
        def spy_testimony_of(cls: type[WitnessTestimony], f: Fact) -> WitnessTestimony:
            nonlocal testimony_of_calls
            testimony_of_calls += 1
            return orig_testimony_of(cls, f)

        monkeypatch.setattr(Chronicle, "entries", spy_entries)
        monkeypatch.setattr(WitnessTestimony, "of", spy_testimony_of)

        # 2. testimonies() parity across cover_enabled, npc_crimes_enabled, and npc_cheat_enabled.
        for cover_on in (True, False):
            for npc_on in (True, False):
                for cheat_on in (True, False):
                    wit_opt.cover_enabled = wit_ref.cover_enabled = cover_on
                    wit_opt.npc_crimes_enabled = wit_ref.npc_crimes_enabled = npc_on
                    chron_opt.npc_cheat_enabled = chron_ref.npc_cheat_enabled = cheat_on
                    testimony_of_calls = 0
                    got_opt = wit_opt.testimonies(LOBART, KEPT_MIN, 3)
                    opt_constructs = testimony_of_calls
                    got_ref = wit_ref.testimonies(LOBART, KEPT_MIN, 3)
                    assert got_opt == got_ref
                    assert opt_constructs <= 3

        wit_opt.cover_enabled = wit_ref.cover_enabled = True
        wit_opt.npc_crimes_enabled = wit_ref.npc_crimes_enabled = True
        chron_opt.npc_cheat_enabled = chron_ref.npc_cheat_enabled = True

        # Verify mutation isolation on returned Testimony objects.
        snap_before = wit_opt.testimonies(LOBART, KEPT_MIN, 5)
        snap_before[0].told.clear()
        snap_before[0].crime_told.append("MUTATED")
        assert wit_opt.testimonies(LOBART, KEPT_MIN, 5) == wit_ref.testimonies(LOBART, KEPT_MIN, 5)

        # 3. situation() calls testimonies() only ONCE and matches oracle bit-for-bit.
        testimonies_calls = 0
        orig_testimonies = wit_opt.testimonies

        def spy_wit_testimonies(*args: Any, **kwargs: Any) -> list[WitnessTestimony]:
            nonlocal testimonies_calls
            testimonies_calls += 1
            return orig_testimonies(*args, **kwargs)

        monkeypatch.setattr(wit_opt, "testimonies", spy_wit_testimonies)
        sit_opt = wit_opt.situation(LOBART)
        assert testimonies_calls == 1
        monkeypatch.setattr(wit_opt, "testimonies", orig_testimonies)
        assert sit_opt == wit_ref.situation(LOBART)
        assert wit_opt.any(LOBART) == wit_ref.any(LOBART)
        assert wit_opt.recall(LOBART, "Хильд") == wit_ref.recall(LOBART, "Хильд")

        # 4. concerns(), _npc_seen(), _case(), _covers(), cover_stakes(), face_cues._stakes().
        assert wit_opt.concerns(LOBART) == wit_ref.concerns(LOBART)
        assert wit_opt._npc_seen(HILDA) == wit_ref._npc_seen(HILDA)
        probe_case = WitnessTestimony(
            "P1", LOBART, "Лобарт", HILDA, "Хильда", "пропал Кубок", "near", AT_DAY2, AT_DAY2
        )
        probe_empty = WitnessTestimony(
            "P2", BYSTANDER, "Прохожий", HILDA, "Хильда", "пропал Кубок", "near", AT_DAY2, AT_DAY2
        )
        assert wit_opt._case(probe_case) == wit_ref._case(probe_case)
        assert wit_opt._case(probe_empty) is None and wit_ref._case(probe_empty) is None

        for cheat_on in (True, False):
            chron_opt.npc_cheat_enabled = chron_ref.npc_cheat_enabled = cheat_on
            assert wit_opt._covers() == wit_ref._covers()
            assert wit_opt._covers(HILDA) == [
                c for c in wit_ref._covers() if str(c.get("npc", "")).upper() == HILDA
            ]
            assert wit_opt.cover_stakes(HILDA) == face_stakes(dlg_ref, HILDA)
            assert face_stakes(dlg_opt, HILDA) == face_stakes(dlg_ref, HILDA)
            assert face_stakes(dlg_opt, BYSTANDER) == 0.0
        chron_opt.npc_cheat_enabled = chron_ref.npc_cheat_enabled = True

        # 5. _windows() and _expire() parity (including direct _expired mutation).
        assert wit_opt._windows() == wit_ref._windows() is True
        assert wit_opt._expire() == wit_ref._expire() == [LOBART]
        assert wit_opt._expired == wit_ref._expired
        wit_opt._expired.add("T_TIE_1")
        wit_ref._expired.add("T_TIE_1")
        assert wit_opt._windows() == wit_ref._windows()

        # 6. _on_fact(caught) exposes the covering witness once and skips duplicate exposures.
        caught_fact = {
            "fact": "caught",
            "npc": LOBART,
            "said": True,
            "title": "всё утро был в городе",
            "quest": "LIE_CITY",
        }
        wit_opt._on_fact(caught_fact)
        wit_ref._on_fact(caught_fact)
        wit_opt._on_fact(caught_fact)
        wit_ref._on_fact(caught_fact)
        assert dlg_opt.notes == dlg_ref.notes
        assert len(dlg_opt.notes) == 1

        # Steady-state fast path must have made ZERO calls to Chronicle.entries()!
        assert entries_calls == 0

        # Confirm the exposed fact itself matches oracle.
        monkeypatch.setattr(Chronicle, "entries", orig_entries)
        assert chron_opt.facts("exposed") == chron_ref.facts("exposed")
        assert len(chron_opt.facts("exposed")) == 1
    finally:
        await wit_opt.close()
        await wit_ref.close()
        await crimes_opt.close()
        await crimes_ref.close()
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        store_opt.close()
        store_ref.close()


async def test_witnesses_branch_rollback_direct_store_monkeypatch_and_malformed(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    store = MemoryStore(":memory:")
    link = NpcLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    wit, crimes, _ = _make_witness_stack(chron, link, store)
    try:
        hero_sight = _sight(HERO, "Я", AT_DAY2 - 90, AT_DAY2 - 80)
        chron.record(
            {
                "fact": "testimony",
                "id": "T_BASE",
                "npc": LOBART,
                "name": "Лобарт",
                "witness": HILDA,
                "witness_name": "Хильда",
                "said": "базовая фраза",
                "tier": "far",
                "at": AT_DAY2 - 60,
                "minute": AT_DAY2 - 50,
                "saw": [hero_sight],
                "told": [hero_sight],
            }
        )
        saved_seq = store.head("A")
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_BASE"]

        # Direct MemoryStore.add_fact bypassing chronicle.record() is visible immediately.
        store.add_fact(
            "A",
            json.dumps(
                {
                    "fact": "testimony",
                    "id": "T_DIRECT",
                    "npc": LOBART,
                    "name": "Лобарт",
                    "witness": ANDRE,
                    "witness_name": "Андре",
                    "said": "прямая запись",
                    "tier": "far",
                    "at": AT_DAY2 - 40,
                    "minute": AT_DAY2 - 10,
                    "saw": [hero_sight],
                    "told": [hero_sight],
                    "cover": "D_DIRECT",
                }
            ),
        )
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_DIRECT", "T_BASE"]
        assert wit.cover_stakes(ANDRE) == 1.0

        # Branch rollback to saved_seq drops post-save facts from every projection.
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        wit.now = AT_DAY2
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_BASE"]
        assert wit.cover_stakes(ANDRE) == 0.0

        # Instance-level monkeypatch on chronicle.facts bypasses index, and undo() restores fast path.
        custom_calls = 0

        def fake_facts(kind: str | None = None) -> list[Fact]:
            nonlocal custom_calls
            custom_calls += 1
            return []

        monkeypatch.setattr(chron, "facts", fake_facts)
        assert wit.testimonies(LOBART) == []
        assert custom_calls == 1
        monkeypatch.undo()

        entries_calls = 0
        orig_entries = Chronicle.entries

        def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(self, kind)

        monkeypatch.setattr(Chronicle, "entries", spy_entries)
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_BASE"]
        assert entries_calls == 0
        monkeypatch.undo()

        # Witnesses.__new__ with SimpleNamespace chronicle works safely on fallback path.
        stub_wit = Witnesses.__new__(Witnesses)
        stub_wit.chronicle = SimpleNamespace(  # type: ignore[assignment]
            branch="X", facts=lambda kind=None: []
        )
        stub_wit.sightings = SimpleNamespace(now=AT_DAY2)  # type: ignore[assignment]
        stub_wit.now = AT_DAY2
        stub_wit.cover_enabled = True
        stub_wit.npc_crimes_enabled = True
        stub_wit._expired = set()
        assert stub_wit.testimonies(LOBART) == []
        assert stub_wit._windows() is False

        # Malformed persisted rows for another NPC must not break healthy queries for LOBART.
        store.add_fact(
            "B",
            json.dumps(
                {
                    "fact": "testimony",
                    "id": "T_BAD_MIN",
                    "npc": BYSTANDER,
                    "witness": HILDA,
                    "minute": "not-an-int",
                    "saw": [],
                    "told": [],
                }
            ),
        )
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_BASE"]
        with pytest.raises(ValueError):
            wit.testimonies(BYSTANDER)

        # Unhashable keys mark only the affected bucket dirty without breaking unrelated queries.
        store.add_fact("B", json.dumps({"fact": "covered", "npc": HILDA, "deal": ["bad"]}))
        assert [t.id for t in wit.testimonies(LOBART)] == ["T_BASE"]
        with pytest.raises(TypeError):
            wit._covers()
    finally:
        await wit.close()
        await crimes.close()
        if chron._background:
            await asyncio.gather(*chron._background)
        store.close()


def _make_blame_stack(
    chronicle: Any,
    link: NpcLink,
) -> tuple[Blame, Crimes, NpcCrimes, _StubDialogue]:
    dialogue = _StubDialogue("Это Вино взял кубок.")
    crimes = Crimes(link, chronicle, names=lambda npc: NAMES.get(npc, npc))
    cards = {npc: SimpleNamespace(name=name) for npc, name in NAMES.items()}
    deeds = NpcCrimes(link, chronicle, crimes=crimes, cards=cards)  # type: ignore[arg-type]
    blame = Blame(link, chronicle, crimes, deeds, dialogue)  # type: ignore[arg-type]
    return blame, crimes, deeds, dialogue


def _build_blame_dataset() -> list[Fact]:
    facts: list[Fact] = []
    for i in range(1950):
        facts.append({"fact": "paid", "quest": f"Q_{i}", "npc": f"NPC_{i % 50}", "gold": 5})
    for i in range(80):
        facts.append(
            {
                "fact": "npc_crime",
                "id": f"NC_OTHER_{i}",
                "kind": "theft",
                "culprit": THIEF,
                "owner": f"OTHER_{i % 20}",
                "item": "ITFO_BREAD",
                "item_name": "Хлеб",
                "day": 1,
                "hour": 9,
                "minute": i % 60,
            }
        )

    facts.extend(
        [
            {
                "fact": "crime",
                "id": "H_C1",
                "kind": "theft",
                "owner": LOBART,
                "item": "ITMI_GOLDCHALICE",
                "item_name": "Кубок",
                "day": 1,
                "hour": 8,
                "minute": 0,
            },
            {"fact": "crime_suspected", "npc": LOBART, "crime": "H_C1"},
            {
                "fact": "npc_crime",
                "id": "N_C1",
                "kind": "theft",
                "culprit": THIEF,
                "owner": LOBART,
                "item": "ITMI_SILVERCUP",
                "item_name": "Чаша",
                "day": 1,
                "hour": 9,
                "minute": 0,
            },
            {"fact": "npc_crime_suspected", "npc": LOBART, "crime": "N_C1", "suspect": HILDA},
            {
                "fact": "npc_crime",
                "id": "N_C2",
                "kind": "attack",
                "culprit": HILDA,
                "victim": LOBART,
                "day": 1,
                "hour": 10,
                "minute": 0,
            },
            {
                "fact": "testimony",
                "id": "T_BLAME_1",
                "npc": LOBART,
                "witness": ANDRE,
                "about": HILDA,
                "crime_told": ["N_C2"],
                "told": [],
                "minute": AT_DAY2 - 10,
            },
            {"fact": "died", "npc": VICTIM},
            # Legacy defense BEFORE belief B_LATE must NOT disprove B_LATE!
            {
                "fact": "npc_crime_defense",
                "crime": "H_C1",
                "culprit": THIEF,
                "fighter": LOBART,
                "outcome": "no_goods",
            },
            # Belief B_REBLAME gets overwritten with a different culprit, keeping dict insertion order.
            {
                "fact": "blamed",
                "id": "BLAME_1",
                "npc": LOBART,
                "name": "Лобарт",
                "culprit": HILDA,
                "culprit_name": "Хильда",
                "crime": "N_C1",
                "because": "hunch",
                "truth": False,
                "title": "Лобарт считает, что Хильда украл(а) Чаша",
                "day": 1,
            },
            {
                "fact": "blamed",
                "id": "BLAME_2",
                "npc": LOBART,
                "name": "Лобарт",
                "culprit": THIEF,
                "culprit_name": "Вино",
                "crime": "H_C1",
                "because": "hero_words",
                "said": "Это Вино взял кубок.",
                "truth": False,
                "title": "Лобарт считает, что Вино украл(а) Кубок",
                "day": 1,
            },
            {
                "fact": "blamed",
                "id": "BLAME_3",
                "npc": LOBART,
                "name": "Лобарт",
                "culprit": THIEF,
                "culprit_name": "Вино",
                "crime": "N_C1",
                "because": "hero_words",
                "said": "Это Вино взял чашу.",
                "truth": True,
                "title": "Лобарт считает, что Вино украл(а) Чаша",
                "day": 1,
            },
            # Belief B_FALSE_REFUTE gets refuted during _recover() via marked defense.
            {
                "fact": "blamed",
                "id": "BLAME_4",
                "npc": LOBART,
                "name": "Лобарт",
                "culprit": THIEF,
                "culprit_name": "Вино",
                "crime": "N_C2",
                "because": "hero_words",
                "said": "Это Вино напал.",
                "truth": False,
                "title": "Лобарт считает, что Вино напал(а) на Лобарт",
                "day": 1,
            },
            {
                "fact": "npc_crime_defense",
                "crime": "N_C2",
                "culprit": THIEF,
                "blamed": "BLAME_4",
                "fighter": LOBART,
                "outcome": "no_goods",
            },
            {
                "fact": "npc_crime_restitution",
                "crime": "N_C1",
                "culprit": THIEF,
                "blamed": "BLAME_3",
            },
        ]
    )
    return facts


async def test_blame_parity_at_scale_and_fast_path(monkeypatch: pytest.MonkeyPatch) -> None:
    dataset = _build_blame_dataset()
    assert len(dataset) >= 2000

    store_opt = MemoryStore(":memory:")
    link_opt, link_ref = NpcLink(), NpcLink()
    chron_opt = Chronicle(link_opt, store_opt)  # type: ignore[arg-type]
    chron_ref = _StubChronicle("A")
    _seed(store_opt, "A", chron_ref, dataset)

    blame_opt, crimes_opt, deeds_opt, dlg_opt = _make_blame_stack(chron_opt, link_opt)
    blame_ref, crimes_ref, deeds_ref, dlg_ref = _make_blame_stack(chron_ref, link_ref)
    try:
        # Warm index once.
        blame_opt.beliefs()

        entries_calls = 0
        orig_entries = Chronicle.entries

        def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(self, kind)

        monkeypatch.setattr(Chronicle, "entries", spy_entries)

        # 1. beliefs(), active(), _eligible(), situation(), tools() exact parity.
        assert blame_opt.beliefs() == blame_ref.beliefs()
        assert blame_opt.beliefs(LOBART) == blame_ref.beliefs(LOBART)
        assert blame_opt.active(LOBART, "N_C1") == blame_ref.active(LOBART, "N_C1")
        assert blame_opt.active(LOBART, "H_C1") == blame_ref.active(LOBART, "H_C1")
        assert blame_opt._eligible(LOBART) == blame_ref._eligible(LOBART)
        assert blame_opt.situation(LOBART) == blame_ref.situation(LOBART)
        assert blame_opt.tools(LOBART) == blame_ref.tools(LOBART)

        # Non-victim NPC takes O(1) early exit in _eligible() without calling crimes.known/people.of!
        known_calls = 0
        orig_known = crimes_opt.known

        def spy_known(npc: str) -> Any:
            nonlocal known_calls
            known_calls += 1
            return orig_known(npc)

        monkeypatch.setattr(crimes_opt, "known", spy_known)
        assert blame_opt._eligible(BYSTANDER) == blame_ref._eligible(BYSTANDER) == []
        assert blame_opt.tools(BYSTANDER) == []
        assert known_calls == 0
        monkeypatch.setattr(crimes_opt, "known", orig_known)

        # 2. handle(): dead culprit rejection + testimony `because` + BLAME_N numbering.
        conv_opt = dlg_opt.open(LOBART, "Лобарт")
        conv_ref = dlg_ref.open(LOBART, "Лобарт")
        dead_call = ToolCall("blame", {"who": "Малет", "crime": "N_C2"}, "b_dead")
        dead_opt = await blame_opt.handle(dlg_opt, conv_opt, dead_call, None)
        dead_ref = await blame_ref.handle(dlg_ref, conv_ref, dead_call, None)
        assert dead_opt == dead_ref
        assert dead_opt is not None and dead_opt.status == "rejected" and "мёртв" in dead_opt.output

        # 3. _recover(): legacy pre-belief defense MUST NOT refute BLAME_2, marked defense refutes BLAME_4
        #    and catches hero lie, restitution confirms BLAME_3!
        await blame_opt._recover()
        await blame_ref._recover()
        assert blame_opt.beliefs() == blame_ref.beliefs()
        assert blame_opt.active(LOBART, "H_C1") is not None  # BLAME_2 survived earlier legacy defense!
        assert blame_opt.active(LOBART, "N_C2") is None  # BLAME_4 was refuted!
        assert dlg_opt.notes == dlg_ref.notes

        # Accuse HILDA on N_C2 now (uses testimony T_BLAME_1 and BLAME_5 numbering).
        accuse_call = ToolCall("blame", {"who": "Хильда", "crime": "N_C2"}, "b_hilda")
        res_opt = await blame_opt.handle(dlg_opt, conv_opt, accuse_call, None)
        res_ref = await blame_ref.handle(dlg_ref, conv_ref, accuse_call, None)
        assert res_opt == res_ref
        assert blame_opt.active(LOBART, "N_C2") == blame_ref.active(LOBART, "N_C2")
        assert blame_opt.active(LOBART, "N_C2")["id"] == "BLAME_5"
        assert blame_opt.active(LOBART, "N_C2")["because"] == "testimony:T_BLAME_1"

        # ZERO full Chronicle.entries() scans across the entire steady-state sequence!
        assert entries_calls == 0

        monkeypatch.setattr(Chronicle, "entries", orig_entries)
        assert chron_opt.facts("blame_refuted") == chron_ref.facts("blame_refuted")
        assert chron_opt.facts("caught") == chron_ref.facts("caught")
        assert chron_opt.facts("claim") == chron_ref.facts("claim")
        assert chron_opt.facts("blamed") == chron_ref.facts("blamed")
    finally:
        await blame_opt.close()
        await blame_ref.close()
        await deeds_opt.close()
        await deeds_ref.close()
        await crimes_opt.close()
        await crimes_ref.close()
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        store_opt.close()


async def test_blame_branch_rollback_direct_store_monkeypatch_and_malformed(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    store = MemoryStore(":memory:")
    link = NpcLink()
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    blame, crimes, deeds, _ = _make_blame_stack(chron, link)
    try:
        chron.record(
            {
                "fact": "npc_crime",
                "id": "NC_BASE",
                "kind": "theft",
                "culprit": THIEF,
                "owner": LOBART,
                "item": "ITFO_BREAD",
                "item_name": "Хлеб",
                "day": 1,
                "hour": 8,
                "minute": 0,
            }
        )
        chron.record({"fact": "npc_crime_suspected", "npc": LOBART, "crime": "NC_BASE", "suspect": THIEF})
        saved_seq = store.head("A")
        assert [c["id"] for c in blame._eligible(LOBART)] == ["NC_BASE"]

        # Direct MemoryStore.add_fact is picked up immediately.
        store.add_fact(
            "A",
            json.dumps(
                {
                    "fact": "blamed",
                    "id": "BLAME_DIRECT",
                    "npc": LOBART,
                    "name": "Лобарт",
                    "culprit": THIEF,
                    "culprit_name": "Вино",
                    "crime": "NC_BASE",
                    "because": "hunch",
                    "truth": True,
                }
            ),
        )
        assert blame.active(LOBART, "NC_BASE") is not None
        assert blame.active(LOBART, "NC_BASE")["id"] == "BLAME_DIRECT"

        # Branch rollback drops post-save belief.
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        while blame._tasks:
            await asyncio.gather(*tuple(blame._tasks))
        assert blame.active(LOBART, "NC_BASE") is None
        assert [c["id"] for c in blame._eligible(LOBART)] == ["NC_BASE"]

        # Instance-level monkeypatch on crimes.facts bypasses _eligible fast path, undo() restores it.
        custom_crimes_calls = 0

        def fake_crimes_facts() -> list[Fact]:
            nonlocal custom_crimes_calls
            custom_crimes_calls += 1
            return []

        monkeypatch.setattr(crimes, "facts", fake_crimes_facts)
        assert [c["id"] for c in blame._eligible(LOBART)] == ["NC_BASE"]
        assert custom_crimes_calls == 1
        monkeypatch.undo()

        entries_calls = 0
        orig_entries = Chronicle.entries

        def spy_entries(self: Chronicle, kind: str | None = None) -> list[tuple[int, Fact]]:
            nonlocal entries_calls
            entries_calls += 1
            return orig_entries(self, kind)

        monkeypatch.setattr(Chronicle, "entries", spy_entries)
        assert [c["id"] for c in blame._eligible(LOBART)] == ["NC_BASE"]
        assert entries_calls == 0
        monkeypatch.undo()

        # Instance-level spies on chronicle.facts / entries_since (as in test_npc_will_perf) keep fast path.
        facts_spy_calls = 0
        orig_facts = chron.facts
        orig_since = chron.entries_since

        def spy_inst_facts(kind: str | None = None) -> list[Fact]:
            nonlocal facts_spy_calls
            facts_spy_calls += 1
            return orig_facts(kind)

        monkeypatch.setattr(chron, "facts", spy_inst_facts)
        monkeypatch.setattr(chron, "entries_since", lambda seq=0, kind=None: orig_since(seq, kind))
        assert blame.beliefs() == []
        assert [c["id"] for c in blame._eligible(LOBART)] == ["NC_BASE"]
        assert facts_spy_calls == 0
        monkeypatch.undo()

        # Malformed unhashable kind/crime marks only eligible dirty; unrelated queries stay healthy.
        store.add_fact("B", json.dumps({"fact": "crime", "id": "C_BAD_KIND", "kind": ["bad"]}))
        assert blame.beliefs() == []
        store.add_fact(
            "B",
            json.dumps({"fact": "npc_crime_suspected", "npc": LOBART, "crime": ["bad"]}),
        )
        assert blame.beliefs() == []
        with pytest.raises(TypeError):
            blame._eligible(LOBART)
    finally:
        await blame.close()
        await deeds.close()
        await crimes.close()
        if chron._background:
            await asyncio.gather(*chron._background)
        store.close()
