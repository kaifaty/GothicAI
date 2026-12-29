"""Parity, rollback, ordering, re-entrancy, malformed-fact and scale contract tests for #3240."""

from __future__ import annotations

import asyncio
import json
from types import SimpleNamespace
from typing import Any

import pytest

import gothic_ai.gates as gate_code
from gothic_ai.chronicle import Chronicle, Fact
from gothic_ai.crime_law import DAY_MINUTES
from gothic_ai.gates import (
    Gates,
    _finite_num,
    _gates_index,
    _is_hashable,
    _safe_claim_id,
    _safe_game_minutes,
)
from gothic_ai.memory import MemoryStore
from gothic_ai.protocol import Session, TriggerFired
from tests.test_gates import CITY, PAIR, gate_graph

LOTHAR = "PAL_203_LOTHAR"
HARAD = "VLK_412_HARAD"
BOSPER = "VLK_413_BOSPER"
NOW = 10 * DAY_MINUTES + 8 * 60


class _StubChronicle:
    """Non-Chronicle wrapper forcing Gates onto its unindexed `.facts()` fallback."""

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


class _StubLink:
    def __init__(self) -> None:
        self.listeners: list[Any] = []
        self.session: Session | None = Session(type="session", branch="A")
        self.closed = asyncio.Event()
        self.world_generation = 1
        self.snapshots: dict[str, Any] = {}
        self.player: Any = None
        self.sent: list[Any] = []
        self.day = NOW // DAY_MINUTES
        self.hour = (NOW % DAY_MINUTES) // 60
        self.minute = NOW % 60
        self.vars: dict[str, Any] = {}
        self.npcs: dict[str, dict[str, Any]] = {}
        self.people: list[dict[str, Any]] = []
        self.nearby: dict[str, list[dict[str, Any]]] = {}
        self.story_people_calls = 0

    async def send(self, msg: Any) -> None:
        self.sent.append(msg)

    def receive(self, msg: Any) -> None:
        if isinstance(msg, Session):
            self.session = msg
        for listener in list(self.listeners):
            listener(msg)

    async def story_state(
        self,
        *,
        npcs: Any = None,
        near: str | None = None,
        vars: Any = None,
        symbols: Any = None,
    ) -> dict[str, Any]:
        return {
            "day": self.day,
            "hour": self.hour,
            "minute": self.minute,
            "npcs": {npc: dict(self.npcs.get(npc, {})) for npc in (npcs or ())},
            "vars": {name: self.vars.get(name, 0) for name in (vars or ())},
            "symbols": {sym: "npc" for sym in (symbols or ())},
        }

    async def story_eval(self, npc: str, exprs: list[Any]) -> list[Any]:
        if (
            len(exprs) == 2
            and all(isinstance(e, list) and len(e) == 2 and e[0] == "var" for e in exprs)
        ):
            return [self.vars.get(expr[1], 0) for expr in exprs]
        return [1, 0]

    async def story_effect(self, npc: str, effects: list[dict[str, Any]]) -> None:
        for effect in effects:
            if effect.get("do") == "set" and "var" in effect:
                self.vars[effect["var"]] = effect["value"]

    async def patch_graph(self, ops: list[dict[str, Any]], *, replace: bool = False) -> None:
        for op in ops:
            if op.get("op") == "trigger" and op.get("steps") is not None:
                trigger = op["id"]
                self.vars[trigger] = 1
                self.vars[trigger + "_RESULT"] = 1
                self.receive(
                    TriggerFired(
                        type="trigger_fired",
                        id=trigger,
                        count=1,
                        npc=op.get("npc", "PC_HERO"),
                        other="PC_HERO",
                    )
                )

    async def story_people(self) -> list[dict[str, Any]]:
        self.story_people_calls += 1
        return [dict(person) for person in self.people]

    async def story_nearby(self, npc: str, radius: float) -> list[dict[str, Any]]:
        return [dict(person) for person in self.nearby.get(npc, ())]


class _StubJournal:
    def __init__(self) -> None:
        self.entries: list[tuple[str, dict[str, Any]]] = []

    def add(self, kind: str, **kwargs: Any) -> None:
        self.entries.append((kind, kwargs))


class _StubDialogue:
    def __init__(self) -> None:
        self.extensions: list[Any] = []
        self.journal = _StubJournal()
        self.conversations: dict[str, Any] = {}
        self.remembered: list[tuple[str, str, str]] = []
        self.intent_changes: list[tuple[str, str, str | None, str | None]] = []

    def open(self, npc: str, name: str, *, warm: bool = False) -> Any:
        conv = self.conversations.get(npc)
        if conv is None:
            conv = SimpleNamespace(
                npc=npc,
                persona=SimpleNamespace(name=name),
                intent=SimpleNamespace(attitude="neutral"),
            )
            self.conversations[npc] = conv
        return conv

    def remember(self, npc: str, name: str, text: str) -> None:
        self.remembered.append((npc, name, text))

    def change_intent(
        self,
        npc: str,
        name: str,
        *,
        body: bool = True,
        attitude: str | None = None,
        agenda: str | None = None,
    ) -> None:
        self.intent_changes.append((npc, name, attitude, agenda))


def _citizen(npc: str, *, reachable: bool = True) -> dict[str, Any]:
    return {
        "npc": npc,
        "name": npc,
        "guild": 3,
        "npctype": 0,
        "routine": (
            [{"start": 0, "end": DAY_MINUTES, "waypoint": "NW_CITY", "pos": [0, 0, 0]}]
            if reachable
            else []
        ),
    }


def _restore_gate_world_state(gates: Gates, *, now: int = NOW) -> None:
    gates._posts.update({CITY, PAIR})
    gates.grounds[CITY] = {}
    gates.grounds[PAIR] = {}
    gates._now = now


def _build_stack(*, indexed: bool) -> SimpleNamespace:
    link = _StubLink()
    memory = MemoryStore(":memory:")
    real_chronicle = Chronicle(link, memory)  # type: ignore[arg-type]
    chronicle: Any = real_chronicle if indexed else _StubChronicle(real_chronicle)
    dialogue = _StubDialogue()
    gates = Gates(link, dialogue, chronicle, gate_graph())  # type: ignore[arg-type]
    _restore_gate_world_state(gates)
    link.people = [_citizen(HARAD), _citizen(BOSPER), {"npc": PAIR, "guild": 2, "npctype": 0, "routine": []}]
    link.npcs = {
        HARAD: {"state": "alive", "name": "Гарад", "distance": 500},
        BOSPER: {"state": "alive", "name": "Боспер", "distance": 500},
        LOTHAR: {"state": "alive", "name": "Лотар", "distance": 500},
    }
    return SimpleNamespace(
        link=link,
        memory=memory,
        real_chronicle=real_chronicle,
        chronicle=chronicle,
        dialogue=dialogue,
        gates=gates,
    )


async def _close_stack(stack: SimpleNamespace) -> None:
    await stack.gates.close()
    if stack.real_chronicle._background:
        await asyncio.gather(*stack.real_chronicle._background, return_exceptions=True)
    stack.memory.close()


def _record_both(idx_sys: SimpleNamespace, ref_sys: SimpleNamespace, fact: Fact) -> None:
    idx_sys.chronicle.record(dict(fact))
    ref_sys.chronicle.record(dict(fact))


def _set_clock(idx_sys: SimpleNamespace, ref_sys: SimpleNamespace, minutes: int) -> None:
    day = minutes // DAY_MINUTES
    hour = (minutes % DAY_MINUTES) // 60
    minute = minutes % 60
    for sys_obj in (idx_sys, ref_sys):
        sys_obj.link.day = day
        sys_obj.link.hour = hour
        sys_obj.link.minute = minute
        sys_obj.gates._now = minutes


def _norm_facts(facts: list[Fact]) -> list[Fact]:
    out: list[Fact] = []
    for fact in facts:
        if fact.get("fact") == "gate_vouch_broken":
            out.append({k: v for k, v in fact.items() if k != "id"})
        else:
            out.append(fact)
    return out


async def _run_once(gates: Gates, link: _StubLink) -> None:
    task = asyncio.create_task(gates.run())
    await asyncio.sleep(0.05)
    link.closed.set()
    await asyncio.wait_for(task, timeout=1.0)
    link.closed.clear()


async def test_all_projection_methods_parity_with_stub_chronicle() -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # 1) Active vouches, _known_vouches, news(vouch), told(vouch)
        v1: Fact = {
            "fact": "gate_vouch",
            "id": "v1",
            "npc": LOTHAR,
            "name": "Лотар",
            "role": "паладин",
            "at": NOW - 60,
            "expires": NOW + 2 * DAY_MINUTES,
            "day": NOW // DAY_MINUTES,
            "hour": 7,
            "minute": 0,
        }
        v_exp: Fact = {
            "fact": "gate_vouch",
            "id": "v_exp",
            "npc": BOSPER,
            "name": "Боспер",
            "role": "мастер-охотник",
            "at": 0,
            "expires": NOW,  # half-open: at <= now < expires
            "day": 0,
            "hour": 0,
            "minute": 0,
        }
        _record_both(idx_sys, ref_sys, v_exp)
        _record_both(idx_sys, ref_sys, v1)
        assert idx_sys.gates._active(NOW) == ref_sys.gates._active(NOW)
        assert [v["id"] for v in idx_sys.gates._active(NOW)] == ["v1"]
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ("gate:vouch:v1", "Лотар поручился за героя")

        # told(vouch) records gate_vouch_heard; news then returns None.
        await idx_sys.gates.told("gate:vouch:v1", LOTHAR, CITY)
        await ref_sys.gates.told("gate:vouch:v1", LOTHAR, CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY) is None

        # _known_vouches for PAIR sees LOTHAR within 1000 cm and records gate_vouch_heard for PAIR.
        assert await idx_sys.gates._known_vouches(PAIR) == await ref_sys.gates._known_vouches(PAIR)
        assert [t.name for t in idx_sys.gates.tools(CITY)] == [t.name for t in ref_sys.gates.tools(CITY)]
        assert [t.name for t in idx_sys.gates.tools(LOTHAR)] == [
            t.name for t in ref_sys.gates.tools(LOTHAR)
        ]

        # 2) claim_truth across all relationship fact kinds (npc and quest.giver)
        for kind, target in (
            ("contract", "VLK_901_CONTRACT"),
            ("quest_given", "VLK_902_QGIVEN"),
            ("deal", "VLK_903_DEAL"),
            ("meet", "VLK_904_MEET"),
            ("quest", "VLK_905_QUEST"),
        ):
            rel: Fact = {"fact": kind, "id": f"rel-{kind}"}
            rel["giver" if kind == "quest" else "npc"] = target
            _record_both(idx_sys, ref_sys, rel)
            assert await idx_sys.gates.claim_truth(target) is True
            assert await ref_sys.gates.claim_truth(target) is True
        assert await idx_sys.gates.claim_truth(LOTHAR) is True
        assert await ref_sys.gates.claim_truth(LOTHAR) is True
        assert await idx_sys.gates.claim_truth(HARAD) is False
        assert await ref_sys.gates.claim_truth(HARAD) is False

        # 3) Claims with id & Step-1 claim without id: situation, news, claim_heard, _caught, bribe_error
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim",
                "id": "c-true",
                "npc": CITY,
                "about": "VLK_903_DEAL",
                "claim": "У меня сделка.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 0,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim",
                "npc": CITY,
                "about": HARAD,
                "claim": "Меня ждёт Гарад.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 5,
            },
        )
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        assert idx_sys.gates.situation(LOTHAR) == ref_sys.gates.situation(LOTHAR)
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert await idx_sys.gates.bribe_error(CITY, 60) == await ref_sys.gates.bribe_error(CITY, 60) == ""

        # Quoted/punctuated said on claim_heard exposes false Step-1 claim and doubles CITY's bribe.
        ans_idx = await idx_sys.gates.claim_heard(HARAD, CITY, "«Меня ждёт Гарад.»")
        ans_ref = await ref_sys.gates.claim_heard(HARAD, CITY, "«Меня ждёт Гарад.»")
        assert ans_idx == ans_ref and ans_idx is not None and ans_idx.startswith("Отрицаю")
        assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY) is True
        assert idx_sys.gates._caught(PAIR) is ref_sys.gates._caught(PAIR) is False
        assert await idx_sys.gates.bribe_error(CITY, 119) == await ref_sys.gates.bribe_error(CITY, 119)
        assert "120" in await idx_sys.gates.bribe_error(CITY, 119)
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)

        # True claim via told(claim)
        news_true = idx_sys.gates.news(CITY, "VLK_903_DEAL")
        assert news_true == ref_sys.gates.news(CITY, "VLK_903_DEAL") and news_true is not None
        await idx_sys.gates.told(news_true[0], CITY, "VLK_903_DEAL")
        await ref_sys.gates.told(news_true[0], CITY, "VLK_903_DEAL")
        assert idx_sys.gates.news(CITY, "VLK_903_DEAL") is None
        assert ref_sys.gates.news(CITY, "VLK_903_DEAL") is None

        # 4) Morning check_claims() + run() on a fresh false claim (HARAD has no relationship fact)
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim",
                "id": "c-morning",
                "npc": PAIR,
                "about": HARAD,
                "claim": "Гарад ждёт меня.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 9,
                "minute": 0,
            },
        )
        _set_clock(idx_sys, ref_sys, (NOW // DAY_MINUTES + 1) * DAY_MINUTES + 6 * 60)
        await _run_once(idx_sys.gates, idx_sys.link)
        await _run_once(ref_sys.gates, ref_sys.link)
        assert idx_sys.gates._caught(PAIR) is ref_sys.gates._caught(PAIR) is True

        # 5) _on_fact for crime_known: matching community breaks vouch, farm ignored, out-of-window ignored
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "cr-city", "kind": "theft", "community": "city"},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "cr-farm", "kind": "theft", "community": "farm"},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_known", "community": "farm", "crime": "cr-farm", "at": NOW},
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_known", "community": "city", "crime": "cr-city", "at": NOW + 10},
        )
        # Outside responsibility window for v_exp (expires + 3 * DAY_MINUTES) and v1 (at + 5 * DAY).
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "crime_known",
                "community": "city",
                "crime": "cr-city",
                "at": NOW + 5 * DAY_MINUTES,
            },
        )

        assert _norm_facts(idx_sys.real_chronicle.facts()) == _norm_facts(
            ref_sys.real_chronicle.facts()
        )
        assert idx_sys.dialogue.remembered == ref_sys.dialogue.remembered
        assert idx_sys.dialogue.journal.entries == ref_sys.dialogue.journal.entries
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_truth_none_checked_claims_distinction() -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        claim_day = NOW // DAY_MINUTES
        claim: Fact = {
            "fact": "gate_claim",
            "id": "c-skip",
            "npc": CITY,
            "about": HARAD,
            "claim": "Меня ждёт Гарад.",
            "believed": True,
            "day": claim_day,
            "hour": 10,
            "minute": 0,
        }
        _record_both(idx_sys, ref_sys, claim)
        _set_clock(idx_sys, ref_sys, (claim_day + 1) * DAY_MINUTES + 6 * 60)

        # Make HARAD dead so check_claims() records gate_claim_checked with truth=None.
        for sys_obj in (idx_sys, ref_sys):
            sys_obj.link.npcs[HARAD]["state"] = "dead"
        await idx_sys.gates.check_claims()
        await ref_sys.gates.check_claims()
        assert idx_sys.link.story_people_calls == ref_sys.link.story_people_calls == 1
        assert idx_sys.real_chronicle.facts("gate_claim_checked")[-1]["truth"] is None

        # Subsequent check_claims() and run() MUST skip truth=None without calling story_people() again.
        await idx_sys.gates.check_claims()
        await ref_sys.gates.check_claims()
        await _run_once(idx_sys.gates, idx_sys.link)
        await _run_once(ref_sys.gates, ref_sys.link)
        assert idx_sys.link.story_people_calls == ref_sys.link.story_people_calls == 1

        # situation(), news(), and claim_heard() MUST still see the claim while truth is None!
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        assert "Меня ждёт Гарад." in (idx_sys.gates.situation(CITY) or "")
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert idx_sys.gates.news(CITY, HARAD) == ("gate:claim:c-skip", "Меня ждёт Гарад.")

        # _check_claim directly and claim_heard still treat truth=None as unchecked and record truth=False.
        for sys_obj in (idx_sys, ref_sys):
            sys_obj.link.npcs[HARAD]["state"] = "alive"
        ans_idx = await idx_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.")
        ans_ref = await ref_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.")
        assert ans_idx == ans_ref and ans_idx is not None and ans_idx.startswith("Отрицаю")

        # Once a non-None truth is recorded, situation, news, claim_heard, check_claims, run all exclude it.
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        assert "Меня ждёт Гарад." not in (idx_sys.gates.situation(CITY) or "")
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD) is None
        assert await idx_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.") is None
        assert await ref_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.") is None
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()

        # Calling _check_claim again returns cached answer without recording another fact.
        count_before = len(idx_sys.real_chronicle.facts())
        cached_idx = await idx_sys.gates._check_claim(claim, HARAD, CITY)
        cached_ref = await ref_sys.gates._check_claim(claim, HARAD, CITY)
        assert cached_idx == cached_ref == ans_idx
        assert len(idx_sys.real_chronicle.facts()) == count_before
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_news_reversed_order_and_interleaved_duplicate_claim_ids() -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # 1) Multiple active vouches: news() returns newest (reversed); after hearing newest, returns earlier.
        for vid, role_suffix in (("v-old", "первый"), ("v-new", "второй")):
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "gate_vouch",
                    "id": vid,
                    "npc": LOTHAR,
                    "name": f"Лотар-{role_suffix}",
                    "role": "паладин",
                    "at": NOW - 30,
                    "expires": NOW + DAY_MINUTES,
                    "day": NOW // DAY_MINUTES,
                    "hour": 7,
                    "minute": 30,
                },
            )
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ("gate:vouch:v-new", "Лотар-второй поручился за героя")
        _record_both(idx_sys, ref_sys, {"fact": "gate_vouch_heard", "vouch": "v-new", "to": CITY})
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ("gate:vouch:v-old", "Лотар-первый поручился за героя")
        _record_both(idx_sys, ref_sys, {"fact": "gate_vouch_heard", "vouch": "v-old", "to": CITY})
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY) is None

        # 2) Interleaved duplicate _claim_id (Step-1 claims without explicit id in same minute)
        day = NOW // DAY_MINUTES
        dup_a1: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": HARAD,
            "claim": "Заявление A1.",
            "believed": True,
            "day": day,
            "hour": 9,
            "minute": 15,
        }
        other_b: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": HARAD,
            "claim": "Заявление B.",
            "believed": True,
            "day": day,
            "hour": 9,
            "minute": 16,
        }
        dup_a2: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": HARAD,
            "claim": "Заявление A2.",
            "believed": True,
            "day": day,
            "hour": 9,
            "minute": 15,
        }
        for claim in (dup_a1, other_b, dup_a2):
            _record_both(idx_sys, ref_sys, claim)

        # situation() preserves exact chronicle insertion order (A1, B, A2).
        sit_idx = idx_sys.gates.situation(CITY) or ""
        sit_ref = ref_sys.gates.situation(CITY) or ""
        assert sit_idx == sit_ref
        assert sit_idx.index("Заявление A1.") < sit_idx.index("Заявление B.") < sit_idx.index("Заявление A2.")

        # news() uses reversed order -> returns A2 (newest).
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert idx_sys.gates.news(CITY, HARAD) == (f"gate:claim:{CITY}_{day}_9_15", "Заявление A2.")

        # Checking duplicate cid removes BOTH A1 and A2 while keeping B intact.
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "gate_claim_checked", "claim": f"{CITY}_{day}_9_15", "npc": HARAD, "truth": True},
        )
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        sit_after = idx_sys.gates.situation(CITY) or ""
        assert "Заявление B." in sit_after
        assert "Заявление A1." not in sit_after and "Заявление A2." not in sit_after
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert idx_sys.gates.news(CITY, HARAD) == (f"gate:claim:{CITY}_{day}_9_16", "Заявление B.")

        # Add fresh interleaved duplicates to test check_claims() and claim_heard() insertion order.
        c_x1: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": BOSPER,
            "claim": "Одинаковый текст",
            "believed": True,
            "day": day,
            "hour": 10,
            "minute": 0,
        }
        c_mid: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": BOSPER,
            "claim": "Средний текст",
            "believed": True,
            "day": day,
            "hour": 10,
            "minute": 1,
        }
        c_x2: Fact = {
            "fact": "gate_claim",
            "npc": CITY,
            "about": BOSPER,
            "claim": "Одинаковый текст",
            "believed": True,
            "day": day,
            "hour": 10,
            "minute": 0,
        }
        for claim in (c_x1, c_mid, c_x2):
            _record_both(idx_sys, ref_sys, claim)

        # Make truth=True for BOSPER so claim_heard tests second duplicate cleanly too.
        _record_both(idx_sys, ref_sys, {"fact": "deal", "id": "d-bosper", "npc": BOSPER})
        assert await idx_sys.gates.claim_heard(BOSPER, CITY, "Одинаковый текст") == await (
            ref_sys.gates.claim_heard(BOSPER, CITY, "Одинаковый текст")
        )
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)

        # Check remaining pending claims (B for HARAD, Средний текст for BOSPER) in insertion order.
        _set_clock(idx_sys, ref_sys, (day + 1) * DAY_MINUTES + 6 * 60)
        await idx_sys.gates.check_claims()
        await ref_sys.gates.check_claims()
        assert idx_sys.real_chronicle.facts() == ref_sys.real_chronicle.facts()
        assert idx_sys.dialogue.remembered == ref_sys.dialogue.remembered
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_on_fact_reentrancy_and_mutations_during_iteration() -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        for vid, npc, name in (("v1", LOTHAR, "Лотар"), ("v2", HARAD, "Гарад")):
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "gate_vouch",
                    "id": vid,
                    "npc": npc,
                    "name": name,
                    "role": "поручитель",
                    "at": NOW - 60,
                    "expires": NOW + 2 * DAY_MINUTES,
                    "day": NOW // DAY_MINUTES,
                    "hour": 7,
                    "minute": 0,
                },
            )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime", "id": "cr-reent", "kind": "theft", "community": "city"},
        )

        def make_listener(sys_obj: SimpleNamespace) -> Any:
            fired = False

            def listener(fact: Fact) -> None:
                nonlocal fired
                if not fired and fact.get("fact") == "gate_vouch_broken" and fact.get("vouch") == "v1":
                    fired = True
                    # Mutate chronicle mid-iteration: break v2 and add a new v3.
                    sys_obj.chronicle.record(
                        {
                            "fact": "gate_vouch_broken",
                            "id": "manual-v2",
                            "vouch": "v2",
                            "npc": HARAD,
                            "crime": "cr-reent",
                            "at": NOW,
                        }
                    )
                    sys_obj.chronicle.record(
                        {
                            "fact": "gate_vouch",
                            "id": "v3",
                            "npc": BOSPER,
                            "name": "Боспер",
                            "role": "мастер-охотник",
                            "at": NOW - 30,
                            "expires": NOW + 2 * DAY_MINUTES,
                            "day": NOW // DAY_MINUTES,
                            "hour": 7,
                            "minute": 30,
                        }
                    )

            return listener

        idx_cb = make_listener(idx_sys)
        ref_cb = make_listener(ref_sys)
        idx_sys.real_chronicle.on_fact.append(idx_cb)
        ref_sys.real_chronicle.on_fact.append(ref_cb)
        try:
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "crime_known", "community": "city", "crime": "cr-reent", "at": NOW},
            )
        finally:
            idx_sys.real_chronicle.on_fact.remove(idx_cb)
            ref_sys.real_chronicle.on_fact.remove(ref_cb)

        assert _norm_facts(idx_sys.real_chronicle.facts()) == _norm_facts(
            ref_sys.real_chronicle.facts()
        )
        broken_vouches = [f["vouch"] for f in idx_sys.real_chronicle.facts("gate_vouch_broken")]
        # v1 auto-broken, v2 broken by listener (not duplicated by loop), v3 not visited in same pass.
        assert broken_vouches == ["v1", "v2"]
        assert idx_sys.dialogue.remembered == ref_sys.dialogue.remembered
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_branch_switch_rollback_and_fallbacks() -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_vouch",
                "id": "v-base",
                "npc": LOTHAR,
                "name": "Лотар",
                "role": "паладин",
                "at": NOW - 60,
                "expires": NOW + 2 * DAY_MINUTES,
                "day": NOW // DAY_MINUTES,
                "hour": 7,
                "minute": 0,
            },
        )
        _record_both(idx_sys, ref_sys, {"fact": "contract", "id": "c-base", "npc": HARAD})

        head_idx = idx_sys.memory.head("A")
        head_ref = ref_sys.memory.head("A")

        # Extra post-save facts on branch A
        for fact in (
            {
                "fact": "gate_vouch",
                "id": "v-later",
                "npc": BOSPER,
                "name": "Боспер",
                "role": "мастер",
                "at": NOW - 10,
                "expires": NOW + DAY_MINUTES,
                "day": NOW // DAY_MINUTES,
                "hour": 7,
                "minute": 50,
            },
            {"fact": "gate_vouch_heard", "vouch": "v-base", "to": CITY},
            {"fact": "gate_vouch_broken", "vouch": "v-base", "crime": "c-late"},
            {
                "fact": "gate_claim",
                "id": "claim-later",
                "npc": CITY,
                "about": BOSPER,
                "claim": "Позднее заявление.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 0,
            },
            {"fact": "caught", "npc": CITY, "gate_claim": "claim-later"},
            {"fact": "contract", "id": "c-later", "npc": BOSPER},
        ):
            _record_both(idx_sys, ref_sys, fact)

        assert await idx_sys.gates.claim_truth(BOSPER) is True
        assert idx_sys.gates._caught(CITY) is True
        assert idx_sys.gates.news(LOTHAR, CITY) is None

        # Rollback via Session(branch="B", parent="A", parent_seq=head)
        idx_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=head_idx))
        ref_sys.link.receive(Session(type="session", branch="B", parent="A", parent_seq=head_ref))
        _restore_gate_world_state(idx_sys.gates)
        _restore_gate_world_state(ref_sys.gates)
        assert await idx_sys.gates.claim_truth(BOSPER) is False
        assert await ref_sys.gates.claim_truth(BOSPER) is False
        assert await idx_sys.gates.claim_truth(HARAD) is True
        assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY) is False
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ("gate:vouch:v-base", "Лотар поручился за героя")
        sit_b = idx_sys.gates.situation(CITY)
        assert sit_b is not None and sit_b == ref_sys.gates.situation(CITY)
        assert idx_sys.gates._active(NOW) == ref_sys.gates._active(NOW)

        # branch=None handles cleanly and matches stub.
        idx_sys.chronicle.branch = None
        ref_sys.chronicle.branch = None
        assert idx_sys.gates.situation(CITY) is ref_sys.gates.situation(CITY) is None
        assert idx_sys.gates.news(LOTHAR, CITY) is ref_sys.gates.news(LOTHAR, CITY) is None
        assert idx_sys.gates.tools(CITY) == ref_sys.gates.tools(CITY) == []
        assert idx_sys.gates._active(NOW) == ref_sys.gates._active(NOW) == []
        assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY) is False
        assert await idx_sys.gates.claim_truth(HARAD) is False
        assert await ref_sys.gates.claim_truth(HARAD) is False
        await idx_sys.gates.check_claims()
        idx_sys.gates._on_fact({"fact": "crime_known", "community": "city", "crime": "x", "at": NOW})

        # Switch back to branch "A"
        idx_sys.link.receive(Session(type="session", branch="A"))
        ref_sys.link.receive(Session(type="session", branch="A"))
        _restore_gate_world_state(idx_sys.gates)
        _restore_gate_world_state(ref_sys.gates)
        assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY) is True
        assert await idx_sys.gates.claim_truth(BOSPER) is True

        # Instance-patched chronicle.facts forces fallback -> _gates_index is None; deleting restores it.
        orig_facts = idx_sys.chronicle.facts
        idx_sys.chronicle.facts = lambda kind=None: orig_facts(kind)
        try:
            assert _gates_index(idx_sys.chronicle) is None
            sit_a = idx_sys.gates.situation(CITY)
            assert sit_a is not None and "Позднее заявление." in sit_a
            assert sit_a == ref_sys.gates.situation(CITY)
            assert idx_sys.gates.news(CITY, BOSPER) == ref_sys.gates.news(CITY, BOSPER)
            assert idx_sys.gates.news(CITY, BOSPER) == ("gate:claim:claim-later", "Позднее заявление.")
            assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY)
            assert await idx_sys.gates.claim_truth(BOSPER) is True
        finally:
            del idx_sys.chronicle.__dict__["facts"]
            assert _gates_index(idx_sys.chronicle) is not None

        # Gates.__new__(Gates) with SimpleNamespace chronicle falls back cleanly.
        minimal = Gates.__new__(Gates)
        minimal.chronicle = SimpleNamespace(facts=lambda _kind=None: [])
        minimal._now = 0
        assert minimal.news(CITY, PAIR) is None
        assert minimal._active(0) == []
        assert minimal._caught(CITY) is False
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_malformed_persisted_records_and_defensive_helpers(monkeypatch) -> None:
    # Direct unit tests for defensive helpers
    huge_int = 10**400
    assert _finite_num(huge_int) == huge_int and isinstance(_finite_num(huge_int), int)
    assert _finite_num(49000) == 49000
    assert _finite_num(1.5) == 1.5
    assert _finite_num(True) is None
    assert _finite_num(False) is None
    assert _finite_num(float("nan")) is None
    assert _finite_num(float("inf")) is None
    assert _finite_num(float("-inf")) is None
    assert _finite_num("bad") is None
    assert _finite_num(None) is None

    assert _is_hashable("abc") is True
    assert _is_hashable(42) is True
    assert _is_hashable((1, "a")) is True
    assert _is_hashable(None) is True
    assert _is_hashable(["x"]) is False
    assert _is_hashable({"a": 1}) is False
    assert _is_hashable((1, ["x"])) is False

    assert _safe_game_minutes({"at": 1500}) == 1500
    assert _safe_game_minutes({"at": 1500.0}) == 1500
    assert _safe_game_minutes({"at": True}) is None
    assert _safe_game_minutes({"at": float("nan")}) is None
    assert _safe_game_minutes({"day": 1, "hour": 2, "minute": 3}) == DAY_MINUTES + 123
    assert _safe_game_minutes({"day": "bad", "hour": 2, "minute": 3}) is None
    assert _safe_game_minutes({"day": 1, "hour": 2}) is None

    assert _safe_claim_id({"id": "c1"}) == "c1"
    assert _safe_claim_id({"id": ["bad"]}) is None
    assert _safe_claim_id({"npc": CITY, "day": 1, "hour": 2, "minute": 3}) == f"{CITY}_1_2_3"
    assert _safe_claim_id({"npc": CITY, "day": 1, "hour": 2}) is None
    assert _safe_claim_id({"npc": CITY, "day": True, "hour": 2, "minute": 3}) is None
    assert _safe_claim_id({"npc": "", "day": 1, "hour": 2, "minute": 3}) is None

    # Direct unit test for unhashable `fact` kind in _GatesIndex.ingest() (Chronicle._ingest
    # assumes hashable `fact` kind when loading from SQLite).
    scratch_idx = gate_code._GatesIndex()
    scratch_idx.ingest(1, {"fact": ["bad"], "npc": ["bad"], "giver": {"x": 1}})
    assert scratch_idx.relationship_npcs == set()

    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        idx_sys.gates._on_fact({"fact": ["bad"]})
        ref_sys.gates._on_fact({"fact": ["bad"]})

        day = NOW // DAY_MINUTES
        malformed_and_valid: list[Fact] = [
            {"fact": "unknown_kind", "npc": ["bad"]},
            {"fact": None},
            {"fact": 123},
            {"fact": "gate_vouch", "id": ["bad"], "npc": LOTHAR, "at": 0, "expires": NOW + 5000},
            {"fact": "gate_vouch", "id": "v-bad-npc", "npc": ["bad"], "at": 0, "expires": NOW + 5000},
            {"fact": "gate_vouch", "id": "v-bad-at", "npc": LOTHAR, "at": True, "expires": NOW + 5000},
            {"fact": "gate_vouch", "id": "v-bad-exp", "npc": LOTHAR, "at": 0, "expires": "bad"},
            {"fact": "gate_vouch", "id": "", "npc": LOTHAR, "at": 0, "expires": NOW + 5000},
            {"fact": "gate_vouch_heard", "vouch": ["bad"], "to": CITY},
            {"fact": "gate_vouch_heard", "vouch": "v-ok", "to": ["bad"]},
            {"fact": "gate_vouch_broken", "vouch": ["bad"], "crime": "cr-ok"},
            {"fact": "gate_vouch_broken", "vouch": "v-ok", "crime": ["bad"]},
            {"fact": "crime", "id": ["bad"], "community": "city"},
            {"fact": "caught", "gate_claim": ["bad"], "npc": PAIR},
            {"fact": "caught", "gate_claim": "", "npc": CITY},
            {"fact": "caught", "gate_claim": "c-bad", "npc": ["bad"]},
            {"fact": "contract", "npc": ["bad"]},
            {"fact": "quest", "giver": {"bad": 1}},
            {"fact": "gate_claim", "id": ["bad"], "npc": CITY, "about": HARAD, "claim": "Bad", "day": day},
            {"fact": "gate_claim", "npc": CITY, "about": HARAD, "claim": "No hour", "day": day},
            {
                "fact": "gate_claim",
                "id": "c-bool-day",
                "npc": CITY,
                "about": HARAD,
                "claim": "Bool",
                "day": True,
            },
            {"fact": "gate_claim", "id": "c-int-text", "npc": CITY, "about": HARAD, "claim": 123, "day": day},
            {"fact": "gate_claim_checked", "claim": ["bad"], "truth": False},
            # Valid records alongside corrupted ones
            {
                "fact": "gate_vouch",
                "id": "v-ok",
                "npc": LOTHAR,
                "name": "Лотар",
                "role": "паладин",
                "at": NOW - 60,
                "expires": NOW + DAY_MINUTES,
                "day": day,
                "hour": 7,
                "minute": 0,
            },
            {"fact": "crime", "id": "cr-ok", "kind": "theft", "community": "city"},
            {"fact": "contract", "id": "con-bosper", "npc": BOSPER},
            {
                "fact": "gate_claim",
                "id": "c-ok",
                "npc": CITY,
                "about": HARAD,
                "claim": "Меня ждёт Гарад.",
                "believed": True,
                "day": day,
                "hour": 8,
                "minute": 0,
            },
        ]
        for payload in malformed_and_valid:
            raw = json.dumps(payload)
            idx_sys.memory.add_fact("A", raw)
            ref_sys.memory.add_fact("A", raw)

        # Malformed pending claims must NOT cause run() to spin when valid claims are already checked.
        # Check c-ok via claim_heard first, then verify run() does NOT call check_claims().
        sit = idx_sys.gates.situation(CITY)
        assert sit is not None and "Меня ждёт Гарад." in sit and sit == ref_sys.gates.situation(CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert await idx_sys.gates.claim_truth(BOSPER) is True
        assert await idx_sys.gates.claim_truth(HARAD) is False
        assert idx_sys.gates._active(NOW) == ref_sys.gates._active(NOW)
        assert await idx_sys.gates._known_vouches(CITY) == await ref_sys.gates._known_vouches(CITY)
        assert idx_sys.gates._caught(CITY) is ref_sys.gates._caught(CITY) is False
        assert idx_sys.gates._caught(PAIR) is ref_sys.gates._caught(PAIR) is True

        # Malformed crime_known does not crash _on_fact; valid crime_known breaks v-ok cleanly.
        idx_sys.gates._on_fact({"fact": "crime_known", "community": "city", "crime": ["bad"], "at": NOW})
        ref_sys.gates._on_fact({"fact": "crime_known", "community": "city", "crime": ["bad"], "at": NOW})
        idx_sys.gates._on_fact({"fact": "crime_known", "community": "city", "crime": "cr-ok", "at": True})
        ref_sys.gates._on_fact({"fact": "crime_known", "community": "city", "crime": "cr-ok", "at": True})
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_known", "community": "city", "crime": "cr-ok", "at": NOW},
        )

        # Resolve c-ok, then verify run() does NOT call check_claims() on malformed pending claims.
        ans_idx = await idx_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.")
        ans_ref = await ref_sys.gates.claim_heard(HARAD, CITY, "Меня ждёт Гарад.")
        assert ans_idx == ans_ref and ans_idx is not None and ans_idx.startswith("Отрицаю")

        check_calls = 0
        orig_check = idx_sys.gates.check_claims

        async def spy_check(*args: Any, **kwargs: Any) -> None:
            nonlocal check_calls
            check_calls += 1
            await orig_check(*args, **kwargs)

        monkeypatch.setattr(idx_sys.gates, "check_claims", spy_check)
        await _run_once(idx_sys.gates, idx_sys.link)
        assert check_calls == 0
        assert _norm_facts(idx_sys.real_chronicle.facts()) == _norm_facts(
            ref_sys.real_chronicle.facts()
        )

        # Atomic batch ingest: exception mid-batch resets index without committing partial seq.
        idx_obj = _gates_index(idx_sys.real_chronicle)
        assert idx_obj is not None
        idx_sys.memory.add_fact("A", json.dumps({"fact": "contract", "id": "boom", "npc": "VLK_999"}))
        orig_ingest = idx_obj.ingest

        def fail_ingest(seq: int, fact: Fact) -> None:
            if fact.get("id") == "boom":
                raise RuntimeError("boom")
            orig_ingest(seq, fact)

        monkeypatch.setattr(idx_obj, "ingest", fail_ingest)
        try:
            with pytest.raises(RuntimeError, match="boom"):
                _gates_index(idx_sys.real_chronicle)
            assert idx_obj.seq == 0 and idx_obj.branch is None
        finally:
            monkeypatch.undo()
        assert await idx_sys.gates.claim_truth("VLK_999") is True
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)


async def test_scale_zero_full_scans_and_incremental_delta_parity(monkeypatch) -> None:
    idx_sys = _build_stack(indexed=True)
    ref_sys = _build_stack(indexed=False)
    try:
        # Populate >= 2,200 facts: resolved claims, expired/heard vouches, caught, crimes, fillers.
        for i in range(300):
            cid = f"scale-claim-{i:03d}"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "gate_claim",
                    "id": cid,
                    "npc": CITY,
                    "about": HARAD,
                    "claim": f"Старое заявление {i}.",
                    "believed": True,
                    "day": 1,
                    "hour": 8,
                    "minute": i % 60,
                },
            )
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "gate_claim_checked", "claim": cid, "npc": HARAD, "truth": i % 2 == 0},
            )
        for i in range(100):
            vid = f"scale-vouch-{i:03d}"
            _record_both(
                idx_sys,
                ref_sys,
                {
                    "fact": "gate_vouch",
                    "id": vid,
                    "npc": LOTHAR,
                    "name": "Лотар",
                    "role": "паладин",
                    "at": 0,
                    "expires": 10,  # expired well past expires + 3 * DAY_MINUTES before NOW
                    "day": 0,
                    "hour": 0,
                    "minute": 0,
                },
            )
            _record_both(idx_sys, ref_sys, {"fact": "gate_vouch_heard", "vouch": vid, "to": CITY})
        for i in range(50):
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "crime", "id": f"scale-crime-{i:02d}", "kind": "theft", "community": "city"},
            )
            _record_both(
                idx_sys,
                ref_sys,
                {"fact": "caught", "npc": PAIR, "gate_claim": f"scale-claim-{i:03d}"},
            )
        for j in range(1400):
            raw = json.dumps({"fact": "spawned", "tag": f"wolf_{j % 20}", "instance": "WOLF", "count": 1})
            idx_sys.memory.add_fact("A", raw)
            ref_sys.memory.add_fact("A", raw)

        # Steady-state working set: 1 active unheard vouch (distant so _known_vouches won't record),
        # 1 claim with truth=None (pending empty so check_claims/run stay idle), 1 contract, 1 caught.
        for sys_obj in (idx_sys, ref_sys):
            sys_obj.link.npcs[LOTHAR]["distance"] = 2500
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_vouch",
                "id": "steady-vouch",
                "npc": LOTHAR,
                "name": "Лотар",
                "role": "паладин",
                "at": NOW - 60,
                "expires": NOW + DAY_MINUTES,
                "day": NOW // DAY_MINUTES,
                "hour": 7,
                "minute": 0,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim",
                "id": "steady-claim",
                "npc": CITY,
                "about": HARAD,
                "claim": "Активное заявление.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 0,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim_checked",
                "claim": "steady-claim",
                "npc": HARAD,
                "truth": None,
                "skipped": "dead",
            },
        )
        _record_both(idx_sys, ref_sys, {"fact": "contract", "id": "steady-bosper", "npc": BOSPER})

        assert len(idx_sys.real_chronicle.facts()) >= 2000

        # Warm up index and verify parity before attaching class-level spies.
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert await idx_sys.gates.claim_truth(BOSPER) is await ref_sys.gates.claim_truth(BOSPER) is True

        # Attach class-level spies on Chronicle.facts and Chronicle.entries_since.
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
        assert _gates_index(idx_sys.real_chronicle) is not None
        entries_since_calls = 0
        entries_returned = 0

        # Steady state: 0 facts() calls, entries_since() active with 0 entries returned.
        idx_sys.gates.situation(CITY)
        idx_sys.gates.news(LOTHAR, CITY)
        idx_sys.gates.news(CITY, HARAD)
        idx_sys.gates.tools(CITY)
        await idx_sys.gates.claim_truth(BOSPER)
        idx_sys.gates._caught(PAIR)
        idx_sys.gates._active(NOW)
        await idx_sys.gates._known_vouches(CITY)
        await idx_sys.gates.check_claims()
        await _run_once(idx_sys.gates, idx_sys.link)
        assert facts_calls == 0
        assert entries_since_calls > 0
        assert entries_returned == 0

        # Incremental delta: write 4 new facts (+1 gate_vouch_broken via _on_fact = 5 total).
        _record_both(idx_sys, ref_sys, {"fact": "contract", "id": "inc-harad", "npc": HARAD})
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_vouch",
                "id": "inc-vouch",
                "npc": LOTHAR,
                "name": "Лотар",
                "role": "паладин",
                "at": NOW,
                "expires": NOW + DAY_MINUTES,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 0,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {
                "fact": "gate_claim",
                "id": "inc-claim",
                "npc": CITY,
                "about": HARAD,
                "claim": "Свежее заявление.",
                "believed": True,
                "day": NOW // DAY_MINUTES,
                "hour": 8,
                "minute": 5,
            },
        )
        _record_both(
            idx_sys,
            ref_sys,
            {"fact": "crime_known", "community": "city", "crime": "scale-crime-00", "at": NOW},
        )

        idx_sys.gates.situation(CITY)
        idx_sys.gates.news(LOTHAR, CITY)
        idx_sys.gates.news(CITY, HARAD)
        await idx_sys.gates.claim_truth(HARAD)
        idx_sys.gates._active(NOW)
        await idx_sys.gates.check_claims()
        assert facts_calls == 0
        assert 0 < entries_returned <= 8

        monkeypatch.undo()
        assert idx_sys.gates.situation(CITY) == ref_sys.gates.situation(CITY)
        assert idx_sys.gates.news(LOTHAR, CITY) == ref_sys.gates.news(LOTHAR, CITY)
        assert idx_sys.gates.news(CITY, HARAD) == ref_sys.gates.news(CITY, HARAD)
        assert await idx_sys.gates.claim_truth(HARAD) is await ref_sys.gates.claim_truth(HARAD) is True
        assert idx_sys.gates._active(NOW) == ref_sys.gates._active(NOW)
        assert _norm_facts(idx_sys.real_chronicle.facts()) == _norm_facts(
            ref_sys.real_chronicle.facts()
        )
    finally:
        await _close_stack(idx_sys)
        await _close_stack(ref_sys)
