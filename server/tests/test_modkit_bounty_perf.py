from __future__ import annotations

import asyncio
import copy
import json
from types import SimpleNamespace
from typing import Any

import pytest

from gothic_ai.bounty import BRAGO, LURE, Bounty, _BountyIndex
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.deals import Deals
from gothic_ai.face_cues import _stakes as face_stakes
from gothic_ai.llm import ToolCall
from gothic_ai.memory import MemoryStore
from gothic_ai.modkit import ModDesk
from gothic_ai.protocol import (
    ModCatalog,
    ModFactEntry,
    ModFactionSnap,
    ModQuestSnap,
    NpcRoster,
    NpcState,
    PlayerState,
    RosterEntry,
    Saved,
    Session,
    Snapshot,
    WorldInfo,
)


class _Link:
    def __init__(self, branch: str = "A", world: str = "NEWWORLD.ZEN") -> None:
        self.listeners: list[Any] = []
        self.snapshots: dict[str, Snapshot] = {}
        self.session = Session(type="session", branch=branch)
        self.world = world
        self.sent: list[Any] = []
        self.vars: dict[str, Any] = {}
        self.effects: list[tuple[str, list[dict[str, Any]]]] = []

    async def send(self, message: Any) -> None:
        self.sent.append(message)

    def receive(self, message: Any) -> None:
        if isinstance(message, Session):
            self.session = message
        for listener in list(self.listeners):
            listener(message)

    async def story_state(self, **_kwargs: Any) -> dict[str, Any]:
        return {"vars": dict(self.vars)}

    async def story_effect(self, npc: str, effects: list[dict[str, Any]], **_kwargs: Any) -> None:
        self.effects.append((npc, effects))
        for op in effects:
            if op.get("do") == "set":
                self.vars[op["var"]] = op["value"]


class _StubChronicle:
    """Non-Chronicle oracle forcing unindexed `facts()` scans."""

    def __init__(self, link: _Link, branch: str = "A") -> None:
        self.link = link
        self.branch: str | None = branch
        self.npc_cheat_enabled = True
        self.on_fact: list[Any] = []
        self.on_entry: list[Any] = []
        self._facts: list[Fact] = []

    def facts(self, kind: str | None = None) -> list[Fact]:
        if kind is None:
            return list(self._facts)
        return [f for f in self._facts if f.get("fact") == kind]

    def record(self, fact: Fact) -> int:
        payload = copy.deepcopy(fact)
        self._facts.append(payload)
        seq = len(self._facts)
        for listener in list(self.on_fact):
            listener(payload)
        for listener in list(self.on_entry):
            listener(seq, payload)
        return seq


def _seed(store: MemoryStore, branch: str, stub: _StubChronicle | None, facts: list[Fact]) -> None:
    for fact in facts:
        store.add_fact(branch, json.dumps(fact, ensure_ascii=False))
        if stub is not None:
            stub._facts.append(copy.deepcopy(fact))


def _snap(npc: str, *, hp: int = 100, hp_max: int = 100) -> Snapshot:
    return Snapshot(
        type="snapshot",
        t=1000,
        world=WorldInfo(name="NEWWORLD.ZEN", day=2, hour=10, minute=0),
        npc=NpcState(
            id=npc,
            name=npc,
            pos=(0.0, 0.0, 0.0),
            rot=0.0,
            hp=hp,
            hp_max=hp_max,
            busy=False,
        ),
        player=PlayerState(name="Hero", pos=(100.0, 0.0, 0.0), distance=100.0),
    )


async def test_moddesk_incremental_sync_parity_and_fast_path(monkeypatch: pytest.MonkeyPatch) -> None:
    store = MemoryStore(":memory:")
    link_opt, link_ref = _Link("A"), _Link("A")
    chron_opt = Chronicle(link_opt, store)  # type: ignore[arg-type]
    chron_ref = _StubChronicle(link_ref, "A")

    filler: list[Fact] = [
        {"fact": "paid", "quest": f"Q_{i}", "npc": f"NPC_{i % 40}", "gold": 5} for i in range(2100)
    ]
    filler.extend(
        [
            {"fact": "mod_tool_once", "npc": "ASH_SMITH", "tool": "prior_once"},
            {
                "fact": "mod_desk_effect",
                "op": "reputation",
                "faction": "ashvale:forge",
                "name": "Ash Forge",
                "delta": 10,
            },
            {
                "fact": "mod_desk_effect",
                "op": "fact",
                "fact_id": "ash:init",
                "scope": "global",
                "text": "The forge fire burns.",
            },
            {
                "fact": "mod_desk_effect",
                "op": "quest",
                "id": "ash:q1",
                "title": "Forge Trial",
                "status": "running",
                "entry": "Started.",
            },
        ]
    )
    _seed(store, "A", chron_ref, filler)

    tools_cfg = [
        {
            "name": "prior_once",
            "description": "Already used once.",
            "npcs": ["ASH_SMITH"],
            "once": True,
            "parameters": {"type": "object", "properties": {}, "additionalProperties": False},
        },
        {
            "name": "bless_blade",
            "description": "Bless blade once.",
            "npcs": ["ASH_SMITH"],
            "once": True,
            "mod": "ashvale",
            "parameters": {"type": "object", "properties": {}, "additionalProperties": False},
            "effects": [
                {"do": "fact", "fact_id": "ash:blessed", "scope": "global", "text": "Blade blessed."},
                {
                    "do": "quest",
                    "id": "ash:q1",
                    "title": "Forge Trial",
                    "status": "success",
                    "entry": "Completed.",
                },
                {"do": "reputation", "faction": "ashvale:forge", "name": "Ash Forge", "delta": 7},
            ],
            "response": "Blessed.",
        },
    ]

    catalog = ModCatalog(
        type="mod_catalog",
        quests=[
            ModQuestSnap(id="ash:q_base", title="Base Quest", status="running", summary="Base", entries=[])
        ],
        factions=[ModFactionSnap(id="ashvale:forge", name="Ash Forge", reputation=5)],
        facts=[
            ModFactEntry(
                fact_id="ash:base_fact",
                mod="ashvale",
                scope="global",
                subject="",
                text="Base fact.",
                tags=[],
                t=1,
            )
        ],
    )

    desk_opt = ModDesk(link_opt, tools=tools_cfg, chronicle=chron_opt)  # type: ignore[arg-type]
    desk_ref = ModDesk(link_ref, tools=tools_cfg, chronicle=chron_ref)  # type: ignore[arg-type]

    # Separate clean 0-mod vanilla fixture (no mod_desk_effect / mod_tool_once facts in branch).
    vanilla_store = MemoryStore(":memory:")
    vanilla_link = _Link("A")
    vanilla_chron = Chronicle(vanilla_link, vanilla_store)  # type: ignore[arg-type]
    _seed(
        vanilla_store,
        "A",
        None,
        [{"fact": "paid", "quest": f"V_{i}", "npc": f"NPC_{i % 30}", "gold": 5} for i in range(2000)],
    )
    vanilla_desk = ModDesk(vanilla_link, chronicle=vanilla_chron)  # type: ignore[arg-type]
    try:
        desk_opt.on_message(catalog)
        desk_ref.on_message(catalog)
        assert desk_opt.situation("ASH_SMITH") == desk_ref.situation("ASH_SMITH")
        assert [t.name for t in desk_opt.tools("ASH_SMITH")] == ["bless_blade"]
        assert [t.name for t in desk_ref.tools("ASH_SMITH")] == ["bless_blade"]
        assert desk_opt.factions["ashvale:forge"].reputation == 15
        assert desk_ref.factions["ashvale:forge"].reputation == 15

        # Warm vanilla_desk once.
        assert vanilla_desk.situation("ASH_SMITH") is None

        facts_calls = 0
        entries_calls = 0
        since_entries = 0
        vanilla_facts_calls = 0
        vanilla_since_entries = 0
        deepcopy_calls = 0
        orig_facts = chron_opt.facts
        orig_entries = chron_opt.entries
        orig_since = chron_opt.entries_since
        orig_v_facts = vanilla_chron.facts
        orig_v_since = vanilla_chron.entries_since
        orig_deepcopy = copy.deepcopy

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

        def spy_v_facts(kind: str | None = None) -> list[Fact]:
            nonlocal vanilla_facts_calls
            vanilla_facts_calls += 1
            return orig_v_facts(kind)

        def spy_v_since(
            seq: int = 0, kind: str | None = None
        ) -> tuple[str | None, int, list[tuple[int, Fact]]]:
            nonlocal vanilla_since_entries
            branch, head, new_entries = orig_v_since(seq, kind)
            vanilla_since_entries += len(new_entries)
            return branch, head, new_entries

        def spy_deepcopy(x: Any, memo: Any = None) -> Any:
            nonlocal deepcopy_calls
            deepcopy_calls += 1
            return orig_deepcopy(x, memo)

        chron_opt.facts = spy_facts  # type: ignore[method-assign]
        chron_opt.entries = spy_entries  # type: ignore[method-assign]
        chron_opt.entries_since = spy_since  # type: ignore[method-assign]
        vanilla_chron.facts = spy_v_facts  # type: ignore[method-assign]
        vanilla_chron.entries_since = spy_v_since  # type: ignore[method-assign]

        conv: Any = SimpleNamespace(npc="ASH_SMITH", persona=SimpleNamespace(name="Bram"))
        dlg: Any = SimpleNamespace(change_intent=lambda *a, **k: None, remember=lambda *a, **k: None)

        # 1. Unrelated tool calls + repeated situation()/tools() do 0 full scans and 0 base deepcopies!
        expected_sit = desk_ref.situation("ASH_SMITH")
        monkeypatch.setattr(copy, "deepcopy", spy_deepcopy)
        deepcopy_before_unrelated = deepcopy_calls
        for _ in range(30):
            assert await desk_opt.handle(dlg, conv, ToolCall("catch_lie", {}, "u1"), None) is None
            assert await vanilla_desk.handle(dlg, conv, ToolCall("catch_lie", {}, "u2"), None) is None
            assert vanilla_desk.tools("ASH_SMITH") == []
            assert vanilla_desk.situation("ASH_SMITH") is None
            assert desk_opt.situation("ASH_SMITH") == expected_sit
        assert deepcopy_calls == deepcopy_before_unrelated
        assert since_entries == 0
        assert vanilla_facts_calls == 0 and vanilla_since_entries == 0

        # 2. Appending 80 unrelated facts does NOT trigger base deepcopy or full replay on desk_opt!
        for i in range(80):
            fact = {"fact": "died", "npc": f"WOLF_{i}", "killer": "PLAYER"}
            store.add_fact("A", json.dumps(fact))
            chron_ref._facts.append(fact)
        sit_opt_after_80 = desk_opt.situation("ASH_SMITH")
        assert deepcopy_calls == deepcopy_before_unrelated
        assert since_entries == 80
        monkeypatch.setattr(copy, "deepcopy", orig_deepcopy)
        assert sit_opt_after_80 == desk_ref.situation("ASH_SMITH")

        # 3. Executing a mod tool applies reputation delta EXACTLY ONCE (15 + 7 = 22) and matches oracle!
        saved_seq = store.head("A")
        desk_opt.on_message(Saved(type="saved", branch="A", seq=saved_seq))
        out_opt = await desk_opt.handle(dlg, conv, ToolCall("bless_blade", {}, "c1"), None)
        out_ref = await desk_ref.handle(dlg, conv, ToolCall("bless_blade", {}, "c1"), None)
        assert out_opt == out_ref and out_opt is not None and out_opt.status == "accepted"
        assert desk_opt.factions["ashvale:forge"].reputation == 22
        assert desk_ref.factions["ashvale:forge"].reputation == 22
        assert desk_opt.quests == desk_ref.quests
        assert desk_opt.facts == desk_ref.facts
        assert desk_opt.tools("ASH_SMITH") == desk_ref.tools("ASH_SMITH") == []
        assert desk_opt.situation("ASH_SMITH") == desk_ref.situation("ASH_SMITH")

        # 4. Direct MemoryStore.add_fact() is applied incrementally on next situation() without double-apply!
        direct_rep = {
            "fact": "mod_desk_effect",
            "op": "reputation",
            "faction": "ashvale:forge",
            "name": "Ash Forge",
            "delta": 3,
        }
        store.add_fact("A", json.dumps(direct_rep))
        chron_ref._facts.append(direct_rep)
        assert desk_opt.situation("ASH_SMITH") == desk_ref.situation("ASH_SMITH")
        assert desk_opt.factions["ashvale:forge"].reputation == 25
        assert desk_ref.factions["ashvale:forge"].reputation == 25

        # ZERO full Chronicle.facts() or Chronicle.entries() scans across all steady-state operations!
        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 150

        # 5. CoW branch rollback rewinds to saved_seq cleanly (reputation 15, bless_blade offered again).
        link_opt.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert desk_opt.factions["ashvale:forge"].reputation == 15
        assert [t.name for t in desk_opt.tools("ASH_SMITH")] == ["bless_blade"]
        assert not any(f.fact_id == "ash:blessed" for f in desk_opt.facts)
    finally:
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        if vanilla_chron._background:
            await asyncio.gather(*vanilla_chron._background)
        store.close()
        vanilla_store.close()


async def test_bounty_and_face_cues_parity_at_scale_and_fast_path() -> None:
    store = MemoryStore(":memory:")
    link_opt, link_ref = _Link("A"), _Link("A")
    chron_opt = Chronicle(link_opt, store)  # type: ignore[arg-type]
    chron_ref = _StubChronicle(link_ref, "A")

    # Seed 2,100+ facts covering filler, bounty_fight history, deal, bounty_secret, npc_intent.
    dataset: list[Fact] = [
        {"fact": "paid", "quest": f"Q_{i}", "npc": f"NPC_{i % 50}", "gold": 10} for i in range(1900)
    ]
    dataset.extend(
        {"fact": "deal", "deal": f"D_OTHER_{i}", "npc": f"NPC_{i % 30}"} for i in range(150)
    )
    dataset.extend(
        {"fact": "npc_intent", "deal": f"INT_{i}", "npc": f"NPC_{i % 30}", "keeps": True, "how": ["silence"]}
        for i in range(100)
    )
    dataset.extend(
        [
            {"fact": "bounty_fight", "npc": BRAGO, "state": "hit"},
            {"fact": "bounty_fight", "npc": BRAGO, "state": "lost"},
            {"fact": "bounty_fight", "npc": BRAGO, "state": "calm"},
            {"fact": "bounty_fight", "npc": LURE, "state": "hit"},
            {"fact": "deal", "id": "d_lure", "npc": LURE, "secret": "client_name"},
            # Dishonest intent (keeps=False), falsy non-bool keeps=0, and malformed how=None.
            {"fact": "npc_intent", "deal": "D_CHEAT", "npc": "CHEATER", "keeps": False, "how": ["silence"]},
            {"fact": "npc_intent", "deal": "D_ZERO", "npc": "ZERO_NPC", "keeps": 0, "how": ["silence"]},
            {"fact": "npc_intent", "deal": "D_NULL_HOW", "npc": "NULL_HOW_NPC", "keeps": False, "how": None},
        ]
    )
    _seed(store, "A", chron_ref, dataset)

    for npc in (BRAGO, LURE, "CITIZEN"):
        link_opt.snapshots[npc] = _snap(npc)
        link_ref.snapshots[npc] = _snap(npc)

    dlg_opt: Any = SimpleNamespace(
        on_calm=[],
        extensions=[],
        guild_of=lambda npc: 9 if npc in (BRAGO, LURE) else 3,
    )
    dlg_ref: Any = SimpleNamespace(
        on_calm=[],
        extensions=[],
        guild_of=lambda npc: 9 if npc in (BRAGO, LURE) else 3,
    )

    bounty_opt = Bounty(link_opt, dlg_opt, chron_opt)  # type: ignore[arg-type]
    bounty_ref = Bounty(link_ref, dlg_ref, chron_ref)  # type: ignore[arg-type]

    # Attach lightweight Deals instances to test face_cues._stakes() indexed npc_intent path too.
    deals_opt = Deals.__new__(Deals)
    deals_opt.chronicle = chron_opt
    deals_opt.cheat = True
    deals_ref = Deals.__new__(Deals)
    deals_ref.chronicle = chron_ref
    deals_ref.cheat = True

    dlg_opt.extensions.extend([bounty_opt, deals_opt])
    dlg_ref.extensions.extend([bounty_ref, deals_ref])

    try:
        # Warm indexes once.
        bounty_opt.situation(BRAGO)
        face_stakes(dlg_opt, "CHEATER")  # type: ignore[arg-type]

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

        # 1. Exact parity on situation(), revealed(), _fight(), tools(), and face_cues._stakes().
        for npc in (BRAGO, LURE, "CITIZEN"):
            assert bounty_opt.situation(npc) == bounty_ref.situation(npc)
            assert bounty_opt.tools(npc) == bounty_ref.tools(npc)
            assert bounty_opt._fight(npc) == bounty_ref._fight(npc)
            for secret in ("client_name", "client_place"):
                assert bounty_opt.revealed(npc, secret) == bounty_ref.revealed(npc, secret)

        for npc in (BRAGO, LURE, "CHEATER", "ZERO_NPC", "NULL_HOW_NPC", "CITIZEN", "cheater"):
            assert face_stakes(dlg_opt, npc) == face_stakes(dlg_ref, npc)
        assert face_stakes(dlg_opt, "CHEATER") == 1.0
        assert face_stakes(dlg_opt, "ZERO_NPC") == 0.0
        assert face_stakes(dlg_opt, "NULL_HOW_NPC") == 1.0
        assert face_stakes(dlg_opt, BRAGO) == 1.5

        # 2. High-frequency Snapshot + NpcRoster messages: 0 full scans!
        for _ in range(50):
            s = _snap("CITIZEN", hp=100, hp_max=100)
            bounty_opt._on_message(s)
            bounty_ref._on_message(s)
        # Injured snapshot transitions LURE from hit -> lost; full-hp snapshot transitions lost -> ended!
        injured = _snap(LURE, hp=40, hp_max=100)
        link_opt.snapshots[LURE] = injured
        link_ref.snapshots[LURE] = injured
        bounty_opt._on_message(injured)
        bounty_ref._on_message(injured)
        assert bounty_opt._fight(LURE) == bounty_ref._fight(LURE)
        assert bounty_opt._fight(LURE)["state"] == "lost"

        healed = _snap(LURE, hp=100, hp_max=100)
        link_opt.snapshots[LURE] = healed
        link_ref.snapshots[LURE] = healed
        bounty_opt._on_message(healed)
        bounty_ref._on_message(healed)
        assert bounty_opt._fight(LURE) == bounty_ref._fight(LURE)
        assert bounty_opt._fight(LURE)["state"] == "ended"

        roster = NpcRoster(
            type="npc_roster",
            t=2000,
            npcs=[RosterEntry(id="CITIZEN", name="Citizen", activity="down", distance=500)],
        )
        bounty_opt._on_message(roster)
        bounty_ref._on_message(roster)

        # 3. handle() parity: paid secret on LURE, beaten secret on BRAGO, idempotent repeat!
        conv_lure: Any = SimpleNamespace(npc=LURE, persona=SimpleNamespace(name="Зазывала"))
        conv_brago: Any = SimpleNamespace(npc=BRAGO, persona=SimpleNamespace(name="Браго"))
        call_name = ToolCall("tell_secret", {"secret": "client_name"}, "t1")
        call_place = ToolCall("tell_secret", {"secret": "client_place"}, "t2")

        res_l_opt = await bounty_opt.handle(dlg_opt, conv_lure, call_name, link_opt.snapshots[LURE])
        res_l_ref = await bounty_ref.handle(dlg_ref, conv_lure, call_name, link_ref.snapshots[LURE])
        assert res_l_opt == res_l_ref and res_l_opt is not None and res_l_opt.status == "accepted"

        # Repeat is idempotent (no duplicate secret or betrayal).
        res_l2_opt = await bounty_opt.handle(dlg_opt, conv_lure, call_name, link_opt.snapshots[LURE])
        res_l2_ref = await bounty_ref.handle(dlg_ref, conv_lure, call_name, link_ref.snapshots[LURE])
        assert res_l2_opt == res_l2_ref

        res_b_opt = await bounty_opt.handle(dlg_opt, conv_brago, call_place, link_opt.snapshots[BRAGO])
        res_b_ref = await bounty_ref.handle(dlg_ref, conv_brago, call_place, link_ref.snapshots[BRAGO])
        assert res_b_opt == res_b_ref and res_b_opt is not None and res_b_opt.status == "accepted"

        assert bounty_opt.situation(LURE) == bounty_ref.situation(LURE)
        assert bounty_opt.situation(BRAGO) == bounty_ref.situation(BRAGO)

        # ZERO full Chronicle.facts() or Chronicle.entries() scans across the entire steady-state run!
        assert facts_calls == 0
        assert entries_calls == 0
        assert since_entries < 50

        chron_opt.facts = orig_facts  # type: ignore[method-assign]
        assert chron_opt.facts("bounty_fight") == chron_ref.facts("bounty_fight")
        assert chron_opt.facts("bounty_secret") == chron_ref.facts("bounty_secret")
        assert chron_opt.facts("bounty_betrayal") == chron_ref.facts("bounty_betrayal")
        assert link_opt.effects == link_ref.effects
    finally:
        if chron_opt._background:
            await asyncio.gather(*chron_opt._background)
        store.close()


async def test_bounty_branch_rollback_direct_store_and_malformed() -> None:
    store = MemoryStore(":memory:")
    link = _Link("A")
    chron = Chronicle(link, store)  # type: ignore[arg-type]
    dlg = SimpleNamespace(on_calm=[], extensions=[], guild_of=lambda _npc: 9)
    bounty = Bounty(link, dlg, chron)  # type: ignore[arg-type]
    try:
        chron.record({"fact": "bounty_fight", "npc": BRAGO, "state": "hit"})
        saved_seq = store.head("A")
        assert bounty._fight(BRAGO)["state"] == "hit"

        # Direct MemoryStore.add_fact is immediately reflected in _fight and revealed.
        store.add_fact("A", json.dumps({"fact": "bounty_fight", "npc": BRAGO, "state": "calm"}))
        store.add_fact(
            "A", json.dumps({"fact": "bounty_secret", "npc": BRAGO, "secret": "client_name"})
        )
        assert bounty._fight(BRAGO)["state"] == "calm"
        assert bounty.revealed(BRAGO, "client_name") is not None

        # CoW branch rollback drops post-save facts cleanly.
        link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_seq, reason="load"))
        assert bounty._fight(BRAGO)["state"] == "hit"
        assert bounty.revealed(BRAGO, "client_name") is None

        # branch=None resets cleanly.
        chron.branch = None
        assert bounty._fight(BRAGO) is None
        link.receive(Session(type="session", branch="B"))
        assert bounty._fight(BRAGO)["state"] == "hit"

        # Direct _BountyIndex non-str fact guard + malformed persisted rows stay isolated.
        probe = _BountyIndex()
        probe.ingest({"fact": ["bad"]})
        assert not probe.latest_fight_by_npc

        store.add_fact("B", json.dumps({"fact": "bounty_fight", "npc": 123, "state": "lost"}))
        store.add_fact("B", json.dumps({"fact": "bounty_secret", "npc": ["bad"], "secret": ["bad"]}))
        store.add_fact("B", json.dumps({"fact": "deal", "npc": BRAGO, "secret": ["bad"]}))
        assert bounty._fight(BRAGO)["state"] == "hit"
        assert bounty.revealed(BRAGO, "client_name") is None
    finally:
        if chron._background:
            await asyncio.gather(*chron._background)
        store.close()
