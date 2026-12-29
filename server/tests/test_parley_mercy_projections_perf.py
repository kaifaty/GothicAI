"""Parity, rollback, defeated-ordering, patches-cache and scale contract tests for #3107."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.gamedata.storygraph import Node, StoryGraph
from gothic_ai.memory import MemoryStore
from gothic_ai.mercy import (
    DEFEAT_BARK,
    Mercy,
    _finite_num,
    _mercy_index,
    fresh_surrender,
    fresh_yield,
)
from gothic_ai.parley import Parley, _parley_index
from gothic_ai.protocol import (
    CombatHit,
    Loading,
    NpcRoster,
    NpcView,
    NpcViews,
    RosterEntry,
    Session,
    WorldLoaded,
)
from gothic_ai.story import StoryPatches

BRAGO = "BDT_1014_BANDIT_L"
MATE = "BDT_1015_BANDIT_L"
OTHER_WIT = "BDT_1016_BANDIT_L"
CIVILIAN = "VLK_414_RUPERT"
WITNESS_1 = "BAU_950_LOBART"
WITNESS_2 = "BAU_951_HILDA"
VICTIM_A = "VLK_400_ALRIK"
VICTIM_B = "VLK_401_BRAM"
NOW = 2 * 1440 + 10 * 60


class _StubChronicle:
    """Non-Chronicle wrapper forcing Parley and Mercy onto their unindexed `.facts()` fallback."""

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

    def facts(self, kind: str | None = None) -> list[Fact]:
        return self._inner.facts(kind)

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        return self._inner.entries(kind)

    def record(self, fact: Fact) -> int | None:
        return self._inner.record(fact)


class _Link:
    def __init__(self) -> None:
        self.listeners: list[Any] = []
        self.session: Session | None = Session(type="session", branch="A")
        self.closed = asyncio.Event()
        self.world_generation = 1
        self.snapshots: dict[str, Any] = {}
        self.party: dict[str, tuple[int, int]] = {}
        self.player: Any = None
        self.sent: list[Any] = []
        self.patched: list[list[dict[str, Any]]] = []

    async def send(self, msg: Any) -> None:
        self.sent.append(msg)

    async def patch_graph(self, ops: list[dict[str, Any]], *, replace: bool = False) -> None:
        self.patched.append(list(ops))

    def receive(self, msg: Any) -> None:
        if isinstance(msg, Session):
            self.session = msg
        for listener in list(self.listeners):
            listener(msg)


class _Dialogue:
    def __init__(self, link: _Link, guilds: dict[str, int]) -> None:
        self.link = link
        self._guilds = guilds
        self.conversations: dict[str, Any] = {}
        self.on_player_said: list[Any] = []
        self.extensions: list[Any] = []
        self.fight_reason: Any = None
        self.balance: Any = None
        self.surrender_hold: Any = None
        self.hero_fight_held: Any = None
        self.surrender_context: Any = None
        self._lines: dict[str, Any] = {}
        self._background: set[asyncio.Task[Any]] = set()
        self.quick: Any = None
        self.trace: Any = None
        self.floor: Any = None
        self.remembered: list[tuple[str, str, str]] = []
        self.event_turns: list[tuple[str, str, str]] = []

    def guild_of(self, npc: str) -> int | None:
        return self._guilds.get(npc.upper())

    def in_fight(self, npc: str) -> bool:
        return False

    def fights_hero(self, npc: str) -> bool:
        return False

    def open(self, npc: str, name: str, *, warm: bool = False) -> Any:
        conv = self.conversations.get(npc)
        if conv is None:
            conv = SimpleNamespace(
                npc=npc, persona=SimpleNamespace(name=name), reply=None, trigger=None
            )
            self.conversations[npc] = conv
        return conv

    def interrupt(self, npc: str) -> None:
        return None

    def _cancel(self, conv: Any) -> None:
        return None

    def remember(self, npc: str, name: str, text: str) -> None:
        self.remembered.append((npc, name, text))

    def event_turn(self, npc: str, cue: str, *, kind: str = "", **kwargs: Any) -> Any:
        self.event_turns.append((npc, cue, kind))
        return SimpleNamespace(add_done_callback=lambda cb: None)

    def _spawn(self, coro: Any) -> None:
        coro.close()


class _Orders:
    def __init__(self, people: dict[str, Any]) -> None:
        self.talk = SimpleNamespace(people=people, lead=lambda npc: 0)

    def companion(self, npc: str) -> bool:
        return False

    def truce(self, npc: str) -> None:
        return None


def _build_stack(
    *,
    indexed: bool,
    guilds: dict[str, int] | None = None,
    graph: StoryGraph | None = None,
    with_patches: bool = False,
) -> SimpleNamespace:
    link = _Link()
    memory = MemoryStore(":memory:")
    real_chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    chronicle: Any = real_chronicle if indexed else _StubChronicle(real_chronicle)
    guild_map = dict(guilds) if guilds is not None else {
        BRAGO: 9, MATE: 9, OTHER_WIT: 9, CIVILIAN: 3, WITNESS_1: 8, WITNESS_2: 8,
        VICTIM_A: 3, VICTIM_B: 3,
    }
    dialogue = _Dialogue(link, guild_map)
    people = {
        npc: SimpleNamespace(id=npc, name=npc, guild=guild)
        for npc, guild in guild_map.items()
    }
    orders = _Orders(people)
    patches = StoryPatches(link, memory) if with_patches else None  # type: ignore[arg-type]
    parley = Parley(
        link, dialogue, chronicle,  # type: ignore[arg-type]
        graph=graph, patches=patches, hail=False,
        lead=lambda npc: 10 if npc == BRAGO else 2,
    )
    mercy = Mercy(dialogue, chronicle, orders, parley)  # type: ignore[arg-type]
    parley._minute = NOW
    mercy._minute = NOW
    parley._ticks = 50000
    mercy._ticks = 50000
    return SimpleNamespace(
        link=link,
        memory=memory,
        real_chronicle=real_chronicle,
        chronicle=chronicle,
        dialogue=dialogue,
        orders=orders,
        patches=patches,
        parley=parley,
        mercy=mercy,
    )


async def _close_stack(stack: SimpleNamespace) -> None:
    await stack.parley.close()
    if stack.real_chronicle._background:
        await asyncio.gather(*stack.real_chronicle._background)
    if stack.patches is not None and stack.patches._background:
        await asyncio.gather(*stack.patches._background)
    stack.memory.close()


def _record_both(idx_sys: SimpleNamespace, ref_sys: SimpleNamespace, fact: Fact) -> None:
    idx_sys.chronicle.record(dict(fact))
    ref_sys.chronicle.record(dict(fact))


async def test_parley_causes_identity_pretruce_crime_and_other_witness_parity():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # Pre-truce crime (recorded BEFORE truce T1) + defeated snapshot that will be superseded.
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": VICTIM_A, "name": "Алрик", "day": 1,
                "time": 1500, "until": 4320, "count": 1, "witnesses": [WITNESS_1],
                "members": [BRAGO, MATE],
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "c_pre", "kind": "attack", "victim": MATE, "witnesses": []},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "truce", "id": "t1", "npc": BRAGO,
                "members": [BRAGO, MATE], "until": NOW + 120, "hours": 2, "armed": False,
            },
        )
        # Post-truce crime_seen for pre-truce crime by BRAGO AND by OTHER_WIT (both must match!).
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c_pre", "npc": BRAGO})
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c_pre", "npc": OTHER_WIT})
        # Post-truce crime matched by BOTH witnesses AND crime_seen (must be deduped, exact order).
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "c_both", "kind": "murder", "victim": MATE, "witnesses": [BRAGO]},
        )
        _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": "c_both", "npc": BRAGO})
        # Post-truce theft (counts when after is truthy) + parley_cause (weapon).
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "c_theft", "kind": "theft", "victim": CIVILIAN, "witnesses": [BRAGO]},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "parley_cause", "npc": BRAGO, "kind": "weapon", "culprit": "PLAYER", "victim": ""},
        )
        # Supersede the earlier defeated snapshot.
        old_defeated_idx = idx_sys.real_chronicle.facts("defeated")[0]
        old_defeated_ref = ref_sys.real_chronicle.facts("defeated")[0]
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": VICTIM_A, "name": "Алрик", "day": 1,
                "time": 1600, "until": 4320, "count": 2, "witnesses": [WITNESS_1],
            },
        )

        idx_t1 = idx_sys.real_chronicle.facts("truce")[0]
        ref_t1 = ref_sys.real_chronicle.facts("truce")[0]

        # Exact object identity `after=t1`: includes OTHER_WIT's crime_seen for c_pre, dedupes c_both.
        idx_after = idx_sys.parley._causes(BRAGO, idx_t1)
        ref_after = ref_sys.parley._causes(BRAGO, ref_t1)
        assert idx_after == ref_after
        assert any(f.get("fact") == "crime_seen" and f.get("npc") == OTHER_WIT for f in idx_after)
        assert sum(1 for f in idx_after if f.get("fact") == "crime" and f.get("id") == "c_both") == 1

        # Copied dict `{**t1}` fails `f is after` -> falls back to start=0 identically.
        assert idx_sys.parley._causes(BRAGO, dict(idx_t1)) == ref_sys.parley._causes(BRAGO, dict(ref_t1))
        # Superseded defeated object is no longer in chronicle.facts() -> falls back to start=0.
        assert idx_sys.parley._causes(BRAGO, old_defeated_idx) == ref_sys.parley._causes(
            BRAGO, old_defeated_ref
        )
        # Without after:
        assert idx_sys.parley._causes(BRAGO) == ref_sys.parley._causes(BRAGO)

        # Calling truce() records exact truce_broken with reason from fresh[-1] ("weapon").
        assert idx_sys.parley.truce(BRAGO) is None
        assert ref_sys.parley.truce(BRAGO) is None
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        assert idx_sys.real_chronicle.facts("truce_broken")[-1]["reason"] == "weapon"
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_parley_truce_provoked_fight_reason_order_portal_and_patches_cache(monkeypatch):
    imp_node = Node("DIA_BRAGO_AMBUSH", "dialog", BRAGO, "", [], set(), important=True)
    graph = StoryGraph(nodes={imp_node.id: imp_node}, functions={}, instances={}, vars={}, quests={})
    idx_sys = _build_stack(indexed=True, guilds={}, graph=graph, with_patches=True)
    ref_sys = _build_stack(indexed=False, guilds={}, graph=graph, with_patches=True)
    try:
        # Bandit fallback via chronicle facts (no guild in dialogue or roster yet).
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "truce", "id": "t_old", "npc": BRAGO,
                "members": [BRAGO, MATE], "until": NOW + 60, "hours": 1, "armed": False,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "truce_broken", "truce": "t_old", "npc": BRAGO,
                "members": [BRAGO, MATE], "reason": "attack",
            },
        )
        # Newer truce that has already expired: fight_reason checks latest_truce only,
        # while _provoked checks ANY broken truce before `until` (and when now is None!).
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "truce", "id": "t_expired", "npc": BRAGO,
                "members": [BRAGO, MATE], "until": NOW - 10, "hours": 1, "armed": False,
            },
        )
        assert idx_sys.parley.bandit(BRAGO) is ref_sys.parley.bandit(BRAGO) is True
        assert idx_sys.parley.bandit(CIVILIAN) is ref_sys.parley.bandit(CIVILIAN) is False

        # Verify StoryPatches disabled cache in negotiable() via class-level spy on StoryPatches.ops.
        orig_ops = StoryPatches.ops
        ops_calls = 0

        def spy_ops(self: StoryPatches) -> list[dict[str, Any]]:
            nonlocal ops_calls
            if self is idx_sys.patches:
                ops_calls += 1
            return orig_ops(self)

        monkeypatch.setattr(StoryPatches, "ops", spy_ops)
        assert "ops" not in idx_sys.patches.__dict__
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is False
        assert ops_calls == 1
        # Steady-state calls hit the cache with zero StoryPatches.ops() SQLite reads.
        for _ in range(5):
            assert idx_sys.parley.negotiable(BRAGO) is False
        assert ops_calls == 1

        # apply(disable) increments patches.version -> invalidates cache cleanly.
        await idx_sys.patches.apply({"op": "disable", "node": imp_node.id})
        await ref_sys.patches.apply({"op": "disable", "node": imp_node.id})
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is True
        assert ops_calls == 2
        assert idx_sys.parley.negotiable(BRAGO) is True
        assert ops_calls == 2

        # apply(enable) re-blocks, then static.append, in-place static mutation (same id & len),
        # direct MemoryStore.add_patch (same patches.version), and Session switch all invalidate cache.
        await idx_sys.patches.apply({"op": "enable", "node": imp_node.id})
        await ref_sys.patches.apply({"op": "enable", "node": imp_node.id})
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is False
        assert ops_calls == 3
        idx_sys.patches.static.append({"op": "disable", "node": imp_node.id})
        ref_sys.patches.static.append({"op": "disable", "node": imp_node.id})
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is False
        assert ops_calls == 4
        # In-place mutation of static (same list id and length) invalidates cache.
        idx_sys.patches.static[0] = {"op": "enable", "node": imp_node.id}
        ref_sys.patches.static[0] = {"op": "enable", "node": imp_node.id}
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is False
        assert ops_calls == 5
        # Direct MemoryStore.add_patch bypassing StoryPatches._record() (same patches.version).
        direct_disable = json.dumps({"op": "disable", "node": imp_node.id})
        idx_sys.memory.add_patch("A", direct_disable)
        ref_sys.memory.add_patch("A", direct_disable)
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is True
        assert ops_calls == 6
        # Session branch switch invalidates cache too (StoryPatches._on_session calls ops() once,
        # then negotiable() misses the cache and calls ops() once -> baseline + 2).
        baseline_ops = ops_calls
        saved_idx = idx_sys.memory.head("A")
        saved_ref = ref_sys.memory.head("A")
        idx_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_idx))
        ref_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_ref))
        assert ops_calls == baseline_ops + 1
        assert idx_sys.parley.negotiable(BRAGO) is ref_sys.parley.negotiable(BRAGO) is True
        assert ops_calls == baseline_ops + 2
        assert idx_sys.parley.negotiable(BRAGO) is True
        assert ops_calls == baseline_ops + 2
        monkeypatch.undo()
        idx_sys.parley._ticks = ref_sys.parley._ticks = 50000

        # Check _provoked vs fight_reason parity both with NOW and with now is None.
        for minute in (NOW, None):
            idx_sys.parley._minute = ref_sys.parley._minute = minute
            assert idx_sys.parley._provoked([BRAGO, MATE]) == ref_sys.parley._provoked([BRAGO, MATE])
            assert idx_sys.parley.fight_reason(BRAGO) == ref_sys.parley.fight_reason(BRAGO)
            assert idx_sys.parley.quiet(BRAGO) == ref_sys.parley.quiet(BRAGO)
        idx_sys.parley._minute = ref_sys.parley._minute = NOW

        # Encounter & ultimatum re-activation preserve first-seen dict ordering.
        for fact in (
            {"fact": "parley_encounter", "id": "e1", "members": [BRAGO], "status": "active", "hailed": False},
            {"fact": "parley_encounter", "id": "e2", "members": [MATE], "status": "active", "hailed": False},
            {"fact": "parley_encounter", "id": "e1", "members": [BRAGO], "status": "closed", "why": "left"},
            {"fact": "parley_encounter", "id": "e1", "members": [BRAGO], "status": "active", "hailed": False},
            {
                "fact": "parley_ultimatum", "id": "u1", "npc": BRAGO, "name": "Браго",
                "demand": "золото", "seconds": 10, "deadline": 60000, "status": "active", "answered": False,
            },
            {
                "fact": "parley_ultimatum", "id": "u2", "npc": MATE, "name": "Бандит",
                "demand": "уйди", "seconds": 10, "deadline": 60000, "status": "active", "answered": False,
            },
            {
                "fact": "parley_ultimatum", "id": "u1", "npc": BRAGO, "name": "Браго",
                "demand": "золото", "seconds": 10, "deadline": 60000, "status": "cleared", "why": "left",
            },
            {
                "fact": "parley_ultimatum", "id": "u3", "npc": BRAGO, "name": "Браго",
                "demand": "ещё", "seconds": 10, "deadline": 40000, "status": "active", "answered": False,
            },
            # Previously-cleared ultimatum for OTHER_WIT (remains in ultimatum_order).
            {
                "fact": "parley_ultimatum", "id": "u_old", "npc": OTHER_WIT, "name": "Бандит 2",
                "demand": "стой", "seconds": 10, "deadline": 60000, "status": "cleared", "why": "deal",
            },
        ):
            _record_both(idx_sys, ref_sys, fact)
        assert [e["id"] for e in idx_sys.parley._encounters()] == ["e1", "e2"]
        assert idx_sys.parley._encounters() == ref_sys.parley._encounters()
        assert idx_sys.parley.ultimatum(BRAGO) == ref_sys.parley.ultimatum(BRAGO)

        # tick() expires u3 (deadline 40000 <= 50000) identically on both.
        idx_sys.parley.tick()
        ref_sys.parley.tick()
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()

        # WorldLoaded portal clears ultimatums deterministically across all ultimatum NPC keys,
        # respecting on_fact callbacks that clear MATE or add a new ultimatum for previously-cleared
        # OTHER_WIT mid-loop.
        def make_cascade_clear(sys_obj: SimpleNamespace) -> Any:
            fired = False

            def listener(fact: Fact) -> None:
                nonlocal fired
                if (
                    not fired
                    and fact.get("fact") == "parley_ultimatum"
                    and fact.get("npc") == BRAGO
                    and fact.get("status") == "cleared"
                    and fact.get("why") == "left"
                ):
                    fired = True
                    if mate_threat := sys_obj.parley.ultimatum(MATE):
                        sys_obj.chronicle.record({**mate_threat, "status": "cleared", "why": "cascade"})
                    sys_obj.chronicle.record({
                        "fact": "parley_ultimatum", "id": "u_late", "npc": OTHER_WIT,
                        "name": "Бандит 2", "demand": "стой", "seconds": 10,
                        "deadline": 90000, "status": "active", "answered": False,
                    })

            return listener

        idx_cb = make_cascade_clear(idx_sys)
        ref_cb = make_cascade_clear(ref_sys)
        idx_sys.real_chronicle.on_fact.append(idx_cb)
        ref_sys.real_chronicle.on_fact.append(ref_cb)
        try:
            idx_sys.link.receive(Loading(type="loading"))
            ref_sys.link.receive(Loading(type="loading"))
            idx_sys.link.receive(WorldLoaded(type="world_loaded", world="OLDWORLD"))
            ref_sys.link.receive(WorldLoaded(type="world_loaded", world="OLDWORLD"))
        finally:
            idx_sys.real_chronicle.on_fact.remove(idx_cb)
            ref_sys.real_chronicle.on_fact.remove(ref_cb)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        mate_clears = [
            f
            for f in idx_sys.real_chronicle.facts("parley_ultimatum")
            if f.get("npc") == MATE and f.get("status") == "cleared"
        ]
        assert len(mate_clears) == 1 and mate_clears[0]["why"] == "cascade"
        assert idx_sys.parley._encounters() == []
        assert idx_sys.parley.ultimatum(BRAGO) is None
        assert idx_sys.parley.ultimatum(MATE) is None
        assert idx_sys.parley.ultimatum(OTHER_WIT) is None

        # Parley.__new__ with SimpleNamespace stub chronicle works without AttributeError.
        bare = Parley.__new__(Parley)
        bare.chronicle = SimpleNamespace(branch="A", facts=lambda kind=None: [])
        bare.dialogue = SimpleNamespace(guild_of=lambda npc: None)
        bare._guilds = {}
        assert _parley_index(bare.chronicle) is None
        assert bare.bandit(BRAGO) is False
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_mercy_defeated_superseding_rollback_and_surrender_yield_humiliated_parity():
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # 1. Defeated superseding order: (A, day=2) -> (B, day=2) -> (A, day=2, count=2, drops WITNESS_2).
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": VICTIM_A, "name": "Алрик", "day": 2,
                "time": 2 * 1440 + 60, "until": 4 * 1440, "count": 1,
                "witnesses": [WITNESS_1, WITNESS_2],
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": VICTIM_B, "name": "Брам", "day": 2,
                "time": 2 * 1440 + 120, "until": 4 * 1440, "count": 1,
                "witnesses": [WITNESS_1],
            },
        )
        saved_idx = idx_sys.memory.head("A")
        saved_ref = ref_sys.memory.head("A")

        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": VICTIM_A, "name": "Алрик", "day": 2,
                "time": 2 * 1440 + 800, "until": 4 * 1440, "count": 2,
                "witnesses": [WITNESS_1],
            },
        )
        # At NOW = 2*1440 + 600: superseded (A, day=2) starts at +800, so A is NOT in window!
        for npc in (VICTIM_A, VICTIM_B, WITNESS_1, WITNESS_2):
            assert idx_sys.mercy.situation(npc) == ref_sys.mercy.situation(npc)
            assert idx_sys.mercy.defeat_bark(npc) == ref_sys.mercy.defeat_bark(npc)
        assert idx_sys.mercy.defeat_bark(VICTIM_A) == DEFEAT_BARK.format(times="дважды")
        assert idx_sys.mercy.situation(WITNESS_2) is None

        # At NOW = 2*1440 + 900: both A (count=2, newer seq) and B are in window -> A listed before B.
        idx_sys.mercy._minute = ref_sys.mercy._minute = 2 * 1440 + 900
        for npc in (VICTIM_A, VICTIM_B, WITNESS_1, WITNESS_2):
            assert idx_sys.mercy.situation(npc) == ref_sys.mercy.situation(npc)
        w1_sit = idx_sys.mercy.situation(WITNESS_1)
        assert w1_sit is not None and w1_sit.index("Алрик") < w1_sit.index("Брам")

        # 2. Surrender with non-monotonic `until` + pending -> spared -> pending order + unarmed view spare.
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "surrender", "npc": VICTIM_A, "name": "Алрик",
                "until": 2 * 1440 + 2000, "deadline": 40000, "status": "spared", "armed": False,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "surrender", "npc": VICTIM_A, "name": "Алрик",
                "until": 2 * 1440 + 100, "deadline": 45000, "status": "pending", "armed": True,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "surrender", "npc": VICTIM_B, "name": "Брам",
                "until": 2 * 1440 + 2000, "deadline": 60000, "status": "pending", "armed": True,
            },
        )
        # fresh_surrender must fall through the later expired surrender to the earlier valid one.
        assert fresh_surrender(idx_sys.chronicle, VICTIM_A, 2 * 1440 + 900) == fresh_surrender(
            ref_sys.chronicle, VICTIM_A, 2 * 1440 + 900
        )
        assert fresh_surrender(idx_sys.chronicle, VICTIM_A, 2 * 1440 + 900)["status"] == "spared"

        # NpcViews with weapon="none" auto-spares VICTIM_B; t=50000 >= deadline=45000 spares VICTIM_A.
        views_msg = NpcViews(
            type="npc_views",
            t=50000,
            views=[
                NpcView(
                    npc=VICTIM_B,
                    name="Брам",
                    hp=50,
                    hp_max=100,
                    time=2 * 1440 + 900,
                    hero={"id": "PLAYER", "name": "Герой", "distance": 200, "weapon": "none", "seen": True},
                )
            ],
        )
        idx_sys.link.receive(views_msg)
        ref_sys.link.receive(views_msg)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()

        # 3. Humiliated (perpetrator also listed in witnesses + chronological order) & hero_yield / _betray.
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "humiliated", "npc": BRAGO, "name": "Браго", "hero": "PLAYER",
                "place": "CAMP", "place_name": "лагерь", "time": NOW, "t": 1000,
                "witnesses": [BRAGO, MATE],
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "humiliated", "npc": MATE, "name": "Бандит", "hero": "PLAYER",
                "place": "CAMP", "place_name": "лагерь", "time": NOW + 1, "t": 2000,
                "witnesses": [BRAGO],
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "hero_yield", "id": "hy1", "npc": BRAGO, "name": "Браго",
                "t": 40000, "deadline": 90000, "until": 2 * 1440 + 2000, "take": [],
            },
        )
        # Duplicate truce id + second truce for _betray() deduplication parity.
        for tid in ("tr1", "tr1", "tr2"):
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "truce", "id": tid, "npc": BRAGO,
                    "members": [BRAGO, MATE], "until": 2 * 1440 + 2000, "hours": 1,
                },
            )
        # Non-monotonic mercy_offer.t across world ticks.
        _record_both(idx_sys, ref_sys, {"fact": "mercy_offer", "npc": CIVILIAN, "t": 45000})
        _record_both(idx_sys, ref_sys, {"fact": "mercy_offer", "npc": CIVILIAN, "t": 10000})

        for npc in (BRAGO, MATE, VICTIM_A, VICTIM_B, WITNESS_1, CIVILIAN):
            assert idx_sys.mercy.situation(npc) == ref_sys.mercy.situation(npc)
            assert fresh_yield(idx_sys.chronicle, npc, 50000) == fresh_yield(ref_sys.chronicle, npc, 50000)

        # _betray() breaks hy1 and respects an on_fact callback that breaks tr2 when tr1 breaks
        # (so tr2 is not broken twice) while deduplicating duplicate tr1 entries identically.
        def make_betray_cascade(sys_obj: SimpleNamespace) -> Any:
            fired = False

            def listener(fact: Fact) -> None:
                nonlocal fired
                if not fired and fact.get("fact") == "truce_broken" and fact.get("truce") == "tr1":
                    fired = True
                    sys_obj.chronicle.record({
                        "fact": "truce_broken", "truce": "tr2", "npc": BRAGO,
                        "members": [BRAGO, MATE], "reason": "cascade",
                    })

            return listener

        idx_b_cb = make_betray_cascade(idx_sys)
        ref_b_cb = make_betray_cascade(ref_sys)
        idx_sys.real_chronicle.on_fact.append(idx_b_cb)
        ref_sys.real_chronicle.on_fact.append(ref_b_cb)
        try:
            assert idx_sys.mercy._betray(BRAGO) is ref_sys.mercy._betray(BRAGO) is True
            assert idx_sys.mercy._betray(BRAGO) is ref_sys.mercy._betray(BRAGO) is False
        finally:
            idx_sys.real_chronicle.on_fact.remove(idx_b_cb)
            ref_sys.real_chronicle.on_fact.remove(ref_b_cb)
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        tr2_breaks = [
            f for f in idx_sys.real_chronicle.facts("truce_broken") if f.get("truce") == "tr2"
        ]
        assert len(tr2_breaks) == 1 and tr2_breaks[0]["reason"] == "cascade"

        # CombatHit on CIVILIAN at t=50000 sees max_t=45000 (50000 - 45000 < 20000) -> battle.offered=True.
        hit = CombatHit(
            type="combat_hit", npc=CIVILIAN, by="PLAYER", damage=10,
            hp=80, hp_max=100, down=False, dead=False, kind="melee",
        )
        idx_sys.link.receive(hit)
        ref_sys.link.receive(hit)
        assert idx_sys.mercy.battles[CIVILIAN].offered is ref_sys.mercy.battles[CIVILIAN].offered is True

        # Direct MemoryStore.add_fact write bypassing chronicle.record() is reflected immediately.
        direct_hum = json.dumps({
            "fact": "humiliated", "npc": CIVILIAN, "name": "Руперт", "hero": "PLAYER",
            "place": "CITY", "place_name": "город", "time": NOW + 5, "t": 50001,
            "witnesses": [WITNESS_2],
        })
        idx_sys.memory.add_fact("A", direct_hum)
        ref_sys.memory.add_fact("A", direct_hum)
        assert idx_sys.mercy.situation(WITNESS_2) == ref_sys.mercy.situation(WITNESS_2)
        assert "Руперт" in (idx_sys.mercy.situation(WITNESS_2) or "")

        # 4. Save-branch rollback restores pre-supersede defeated order, count=1, and WITNESS_2.
        idx_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_idx))
        ref_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=saved_ref))
        idx_sys.mercy._minute = ref_sys.mercy._minute = 2 * 1440 + 600
        assert idx_sys.mercy.defeat_bark(VICTIM_A) == DEFEAT_BARK.format(times="один раз")
        for npc in (VICTIM_A, VICTIM_B, WITNESS_1, WITNESS_2):
            assert idx_sys.mercy.situation(npc) == ref_sys.mercy.situation(npc)
        w1_rolled = idx_sys.mercy.situation(WITNESS_1)
        assert w1_rolled is not None and w1_rolled.index("Брам") < w1_rolled.index("Алрик")
        assert idx_sys.mercy.situation(WITNESS_2) is not None

        # Branch None returns empty/None cleanly.
        idx_sys.chronicle.branch = ref_sys.chronicle.branch = None
        assert idx_sys.mercy.situation(WITNESS_1) is ref_sys.mercy.situation(WITNESS_1) is None
        assert idx_sys.mercy.defeat_bark(VICTIM_A) is ref_sys.mercy.defeat_bark(VICTIM_A) is None
        assert fresh_surrender(idx_sys.chronicle, VICTIM_A, NOW) is None
        assert fresh_yield(idx_sys.chronicle, BRAGO, 50000) is None
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_scale_parity_and_zero_full_scans_in_steady_state(monkeypatch):
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # Build >= 2,200 mixed facts across Parley, Mercy, Crime, and filler kinds.
        for i in range(60):
            member = f"BDT_{2000 + i}_GANG"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "truce", "id": f"t-{i}", "npc": member,
                    "members": [member, BRAGO] if i % 5 == 0 else [member],
                    "until": NOW + 600 if i >= 40 else NOW - 60, "hours": 2, "armed": False,
                },
            )
            if i < 20:
                _record_both(
                    idx_sys,
                    ref_sys,
                    {
                        "fact": "truce_broken", "truce": f"t-{i}", "npc": member,
                        "members": [member], "reason": "attack",
                    },
                )
        for i in range(40):
            member = f"BDT_{2000 + i}_GANG"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "parley_encounter", "id": f"enc-{i}", "members": [member],
                    "status": "closed" if i < 36 else "active", "hailed": False,
                },
            )
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "parley_ultimatum", "id": f"ult-{i}", "npc": member, "name": member,
                    "demand": "золото", "seconds": 30, "deadline": 90000,
                    "status": "cleared" if i < 36 else "active", "answered": False,
                },
            )
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "parley_cause", "npc": member, "kind": "weapon",
                    "culprit": "PLAYER", "victim": "",
                },
            )
        for i in range(80):
            cid = f"cr-{i}"
            witness = f"BDT_{2000 + (i % 60)}_GANG"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "crime", "id": cid, "kind": "theft" if i % 2 else "attack",
                    "victim": CIVILIAN, "witnesses": [witness],
                },
            )
            _record_both(idx_sys, ref_sys, {"fact": "crime_seen", "crime": cid, "npc": witness})
        for i in range(40):
            npc = f"VLK_{3000 + i}_CIT"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "surrender", "npc": npc, "name": npc,
                    "until": NOW + 1000, "deadline": 90000, "status": "spared", "armed": False,
                },
            )
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "hero_yield", "id": f"hy-{i}", "npc": npc, "name": npc,
                    "t": 40000, "deadline": 90000, "until": NOW + 1000, "take": [],
                },
            )
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "defeated", "npc": npc, "name": npc, "day": 2,
                    "time": NOW - 60, "until": NOW + 1000, "count": 1,
                    "witnesses": [WITNESS_1],
                },
            )
            if i < 30:
                _record_both(idx_sys, ref_sys, {"fact": "mercy_offer", "npc": npc, "t": 45000})
                _record_both(
                    idx_sys,
                    ref_sys,
                    {
                        "fact": "humiliated", "npc": npc, "name": npc, "hero": "PLAYER",
                        "place": "CITY", "place_name": "город", "time": NOW, "t": 45000,
                        "witnesses": [WITNESS_2],
                    },
                )
        for i in range(10):
            _record_both(idx_sys, ref_sys, {"fact": "caught", "npc": f"BDT_{2000 + i}_GANG"})

        for j in range(1700):
            payload = json.dumps(
                {"fact": "spawned", "tag": f"wolf_{j % 20}", "instance": "WOLF", "count": 1}
            )
            idx_sys.memory.add_fact("A", payload)
            ref_sys.memory.add_fact("A", payload)

        assert len(idx_sys.real_chronicle.facts()) >= 2000

        sample_bandits = [BRAGO, MATE, "BDT_2000_GANG", "BDT_2037_GANG", "BDT_2055_GANG"]
        sample_mercy = [WITNESS_1, WITNESS_2, "VLK_3000_CIT", "VLK_3039_CIT"]

        # Warm up both indexes and verify 100% parity vs unindexed oracle.
        idx_sys.parley.tick()
        ref_sys.parley.tick()
        assert idx_sys.parley._encounters() == ref_sys.parley._encounters()
        for npc in sample_bandits:
            assert idx_sys.parley.ultimatum(npc) == ref_sys.parley.ultimatum(npc)
            assert idx_sys.parley.truce(npc) == ref_sys.parley.truce(npc)
            assert idx_sys.parley._causes(npc) == ref_sys.parley._causes(npc)
            assert idx_sys.parley.fight_reason(npc) == ref_sys.parley.fight_reason(npc)
            assert idx_sys.parley.quiet(npc) == ref_sys.parley.quiet(npc)
            assert idx_sys.parley.situation(npc) == ref_sys.parley.situation(npc)
            assert idx_sys.parley.bandit(npc) == ref_sys.parley.bandit(npc)
        for npc in sample_mercy:
            assert fresh_surrender(idx_sys.chronicle, npc, NOW) == fresh_surrender(
                ref_sys.chronicle, npc, NOW
            )
            assert fresh_yield(idx_sys.chronicle, npc, 50000) == fresh_yield(
                ref_sys.chronicle, npc, 50000
            )
            assert idx_sys.mercy.silent(npc) == ref_sys.mercy.silent(npc)
            assert idx_sys.mercy.defeat_bark(npc) == ref_sys.mercy.defeat_bark(npc)
            assert idx_sys.mercy.situation(npc) == ref_sys.mercy.situation(npc)

        # Class-level spies on Chronicle.facts and Chronicle.entries_since (never touch __dict__!).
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
        assert _parley_index(idx_sys.real_chronicle) is not None
        assert _mercy_index(idx_sys.real_chronicle) is not None
        entries_since_calls = 0
        entries_returned = 0

        # Steady state: fast path runs entries_since with 0 chronicle.facts() calls and 0 new entries.
        idx_sys.parley.tick()
        for npc in sample_bandits:
            idx_sys.parley.fight_reason(npc)
            idx_sys.parley.quiet(npc)
            idx_sys.parley.truce(npc)
            idx_sys.parley.ultimatum(npc)
            idx_sys.parley.bandit(npc)
            idx_sys.parley._causes(npc)
            idx_sys.parley.situation(npc)
        idx_sys.link.receive(
            NpcViews(
                type="npc_views",
                t=50500,
                views=[
                    NpcView(
                        npc="VLK_3000_CIT",
                        name="VLK_3000_CIT",
                        hp=100,
                        hp_max=100,
                        time=NOW,
                        hero={"id": "PLAYER", "name": "Герой", "distance": 300, "weapon": "none"},
                    )
                ],
            )
        )
        idx_sys.link.receive(
            NpcRoster(
                type="npc_roster",
                t=50600,
                npcs=[RosterEntry(id="VLK_3000_CIT", name="VLK_3000_CIT", guild=3, distance=300)],
                full=False,
            )
        )
        for npc in sample_mercy:
            fresh_surrender(idx_sys.chronicle, npc, NOW)
            fresh_yield(idx_sys.chronicle, npc, 50600)
            idx_sys.mercy.silent(npc)
            idx_sys.mercy.defeat_bark(npc)
            idx_sys.mercy.situation(npc)
        assert facts_calls == 0
        assert entries_since_calls > 0
        assert entries_returned == 0

        # Incremental update (delta = 4 facts): still 0 chronicle.facts() scans, O(delta_F) work.
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "parley_ultimatum", "id": "ult-new", "npc": MATE, "name": "Бандит",
                "demand": "стой", "seconds": 20, "deadline": 99000, "status": "active", "answered": False,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "defeated", "npc": "VLK_3000_CIT", "name": "VLK_3000_CIT", "day": 2,
                "time": NOW - 30, "until": NOW + 1000, "count": 2, "witnesses": [WITNESS_1],
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "surrender", "npc": "VLK_3001_CIT", "name": "VLK_3001_CIT",
                "until": NOW + 1200, "deadline": 99000, "status": "spared", "armed": False,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "humiliated", "npc": "VLK_3002_CIT", "name": "VLK_3002_CIT", "hero": "PLAYER",
                "place": "CITY", "place_name": "город", "time": NOW + 1, "t": 50700,
                "witnesses": [WITNESS_1],
            },
        )
        idx_sys.parley.tick()
        idx_sys.parley.fight_reason(MATE)
        idx_sys.mercy.situation(WITNESS_1)
        idx_sys.mercy.defeat_bark("VLK_3000_CIT")
        assert facts_calls == 0
        # Two indexes (_ParleyIndex + _MercyIndex) ingest 4 entries each = 8 entries total.
        assert 0 < entries_returned <= 16

        # Instance-patching chronicle.facts triggers fallback cleanly.
        monkeypatch.undo()
        orig_inst_facts = idx_sys.chronicle.facts
        idx_sys.chronicle.facts = lambda kind=None: orig_inst_facts(kind)
        try:
            assert _parley_index(idx_sys.chronicle) is None
            assert _mercy_index(idx_sys.chronicle) is None
            assert idx_sys.parley.ultimatum(MATE) == ref_sys.parley.ultimatum(MATE)
            assert idx_sys.mercy.situation(WITNESS_1) == ref_sys.mercy.situation(WITNESS_1)
        finally:
            del idx_sys.chronicle.__dict__["facts"]

        # Verify final parity after incremental updates.
        ref_sys.parley.tick()
        assert idx_sys.parley.fight_reason(MATE) == ref_sys.parley.fight_reason(MATE)
        assert idx_sys.mercy.defeat_bark("VLK_3000_CIT") == ref_sys.mercy.defeat_bark("VLK_3000_CIT")
        assert idx_sys.mercy.situation(WITNESS_1) == ref_sys.mercy.situation(WITNESS_1)
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_malformed_persisted_facts_do_not_crash_unrelated_queries():
    assert _finite_num(10**400) == 10**400
    assert _finite_num(49000) == 49000
    assert _finite_num(True) is None
    assert _finite_num(False) is None
    assert _finite_num(float("nan")) is None
    assert _finite_num(float("inf")) is None
    assert _finite_num("bad") is None

    stack = _build_stack(indexed=True)
    try:
        # Inject malformed legacy/corrupted facts on unrelated records directly into SQLite.
        malformed = [
            {"fact": "parley_encounter", "status": "active"},  # missing id
            {"fact": "parley_encounter", "id": ["bad"], "status": "active"},  # unhashable id
            {"fact": "truce", "id": "t_null", "members": None, "until": NOW + 60},  # null members
            {"fact": "truce", "id": "t_bad", "members": [{"x": 1}, OTHER_WIT], "until": NOW + 60},
            {"fact": "truce", "id": "t_ok", "members": [MATE], "until": NOW + 60},
            {"fact": "crime", "id": ["bad"], "witnesses": None},  # null witnesses + unhashable id
            {"fact": "defeated", "npc": VICTIM_B, "day": 2, "witnesses": 123},
            {"fact": "humiliated", "npc": CIVILIAN, "witnesses": [{"bad": 1}, WITNESS_1]},
            {"fact": "hero_yield", "id": "hy_nan", "npc": CIVILIAN, "until": float("nan"), "t": 1},
            {"fact": "hero_yield", "id": "hy_str", "npc": CIVILIAN, "until": "bad", "t": 1},
            {"fact": "hero_yield", "id": "hy_ok", "npc": CIVILIAN, "until": NOW + 500, "t": 40000,
             "deadline": 90000},
            {"fact": "mercy_offer", "npc": CIVILIAN, "t": float("nan")},
            {"fact": "mercy_offer", "npc": CIVILIAN, "t": "bad"},
            {"fact": "mercy_offer", "npc": CIVILIAN, "t": 49000},
            {"fact": "parley_ultimatum", "npc": BRAGO, "id": "u_ok", "name": "Браго",
             "demand": "стой", "seconds": 10, "deadline": 90000, "status": "active"},
        ]
        for payload in malformed:
            stack.memory.add_fact("A", json.dumps(payload))

        # Unrelated valid Parley and Mercy queries succeed cleanly despite malformed entries.
        assert stack.parley.ultimatum(BRAGO)["id"] == "u_ok"
        assert stack.parley.bandit(BRAGO) is True
        assert stack.parley.truce(MATE)["id"] == "t_ok"
        assert fresh_yield(stack.chronicle, CIVILIAN, 50000)["id"] == "hy_ok"
        assert stack.mercy.defeat_bark(VICTIM_A) is None
        assert "сдался" in (stack.mercy.situation(CIVILIAN) or "")
        # NaN/str mercy_offer entries did not latch or crash max tracking (49000 is preserved).
        mercy_idx = _mercy_index(stack.chronicle)
        assert mercy_idx is not None
        assert mercy_idx.mercy_offer_max_t_by_npc[CIVILIAN] == 49000
    finally:
        await _close_stack(stack)
