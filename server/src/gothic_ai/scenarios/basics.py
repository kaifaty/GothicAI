from __future__ import annotations

import asyncio
import logging
import math
import os
import time
from collections.abc import AsyncIterator, Sequence
from contextlib import asynccontextmanager
from pathlib import Path
from typing import Any

from .. import triggers
from ..bodies import Bodies
from ..brain import NpcPlanner
from ..brain.reflex import Reflexes
from ..budget import Budget
from ..dialogue import DialogueManager
from ..game import GameError, GameLink
from ..incidents import IncidentDesk
from ..knowledge import Knowledge, Topic
from ..llm import ToolCall
from ..llm.openai_responses import OpenAIResponsesBackend
from ..npc_tools import GESTURES as NPC_GESTURES
from ..perception import BEASTS
from ..persona import PersonaProvider, habits_of
from ..protocol import (
    ActionResult,
    Detached,
    FollowEnded,
    GameMessage,
    LineStarted,
    NpcActResult,
    NpcActType,
    NpcDied,
    NpcEvent,
    NpcIdle,
    NpcRoster,
    Perception,
    PerceptionHeld,
    Saved,
    SayCmd,
    Session,
    Snapshot,
    SvmLine,
    ThreatControlCmd,
)
from ..talk import TalkDesk
from ..trace import read as read_trace
from ..voice import VoiceInput
from .common import (
    HILDA,
    LOBART,
    FixedDecider,
    Step,
    _logged,
    _m5b_player_weapon,
    _until,
    _until_async,
    attach_when_free,
    model_off,
    prepare_npc_pose,
    wait_message,
)
from .responses_server import ResponsesServer, reply

SCENARIOS = {
    "m0": ("OFF", {"save": False, "timeout": 240}),
    "m1": ("GIVEN", {"save": False, "timeout": 240}),
    "m2": ("GIVEN", {"save": False, "timeout": 240}),
    "m3": ("GIVEN", {"save": False, "timeout": 240}),
    "m4": ("OFF", {"save": False, "timeout": 240}),
    "m5": ("GIVEN", {"save": False, "timeout": 240}),
    "m5b": ("OFF", {"save": False, "timeout": 240}),
    "m5c": ("GIVEN", {"save": False, "timeout": 240}),
    "m5e": ("GIVEN", {"save": False, "timeout": 240}),
    "m6": ("OFF", {"save": False, "timeout": 240}),
    "svm_lines": ("OFF", {"save": False, "timeout": 240}),
    "tts": ("GIVEN", {"save": False, "timeout": 240}),
    "websocket": ("OFF", {"save": True, "timeout": 240}),
}

log = logging.getLogger("gothic_ai.scenarios")

MOOD_REPLY = (
    "[friendly] Ты вернулся. Хорошо. "
    "[angry] Времени у нас мало, так что слушай внимательно. Драконы уже здесь."
)

GESTURES = ("T_COMEOVERHERE", "T_GREETNOV", "T_YES")


async def m0_smoke(link: GameLink, npc: str = "NONE_100_XARDAS") -> list[Step]:
    """M0 check: take the npc over, walk him around, gesture, bring him home and back to his routine."""
    world = await link.wait_world()
    log.info("world loaded: %s", world)
    await attach_when_free(link, npc)

    snap = await link.snapshot(npc)
    home = snap.npc.waypoint or snap.npc.nearest_waypoint
    away = max(snap.nearby_waypoints, key=lambda w: w.distance, default=None)
    log.info("%s (%s) home=%s away=%s", snap.npc.id, snap.npc.name, home, away and away.name)

    steps: list[Step] = []

    async def step(name: str, coro) -> ActionResult:
        res = await coro
        steps.append(Step(name, res))
        extra = ", ".join(
            x for x in (res.detail, f"{res.distance:.0f}cm" if res.distance is not None else None) if x
        )
        log.info("%-24s %s%s", name, res.status, f" ({extra})" if extra else "")
        return res

    if away is not None:
        await step(f"go_to_waypoint {away.name}", link.act(npc, "go_to_waypoint", waypoint=away.name))
    await step("turn_to PLAYER", link.act(npc, "turn_to", npc="PLAYER"))
    for gesture in GESTURES:
        res = await step(f"play_ani {gesture}", link.act(npc, "play_ani", name=gesture))
        if res.status != "rejected":
            break
    await step("wait 1500", link.act(npc, "wait", ms=1500))
    await step("go_to_npc PLAYER", link.act(npc, "go_to_npc", npc="PLAYER"))
    if home is not None:
        await step(f"go_to_waypoint {home}", link.act(npc, "go_to_waypoint", waypoint=home))
    await step("return_to_routine", link.act(npc, "return_to_routine"))
    return steps


async def m1_chat(
    link: GameLink, dialogue: DialogueManager, npc: str = "NONE_100_XARDAS", text: str = "Кто ты такой?"
) -> list[str]:
    """M1 check without the keyboard: player text injected on the server, the npc must speak every line."""
    off = model_off(dialogue)
    dialogue.quick = None
    off.given(
        "дано: реплика Ксардаса с настроениями для очереди строк", who=npc, when=text,
        line=MOOD_REPLY,
    )
    await link.wait_world()
    await attach_when_free(link, npc)
    snap = await link.snapshot(npc)
    conv = dialogue.open(npc, snap.npc.name)

    started: list[str] = []
    link.listeners.append(lambda msg: started.append(msg.line) if isinstance(msg, LineStarted) else None)

    await dialogue.say_as_player(npc, text)
    lines = list(conv.last_lines)
    log.info("%s said %d line(s), waiting for the npc to speak them", npc, len(lines))
    for _ in range(20 * max(1, len(lines))):  # ~10 s per line
        if all(line in started for line in lines):
            break
        await asyncio.sleep(0.5)
    await link.act(npc, "return_to_routine")
    observed = [line for line in started if line in lines]
    if not lines or observed != lines:
        raise RuntimeError(f"npc did not speak lines in order: expected {lines}, observed {observed}")
    return lines


async def websocket(link: GameLink, dialogue: DialogueManager) -> dict[str, str]:
    """Responses transports without a live model: farm conversations reach the game's line_started.

    Lobart speaks twice with Hilda's turn between his; his second turn reads the offered recall tool.
    Fresh backends then exercise a refused handshake (including the HTTP cooldown) and HTTP only.
    """
    await link.wait_world()
    original = dialogue.llm
    started: set[tuple[str, str]] = set()
    results: dict[str, str] = {}

    def on_message(msg: GameMessage) -> None:
        if isinstance(msg, LineStarted):
            started.add((msg.npc, msg.line))

    def check(name: str, ok: bool, detail: str) -> None:
        results[name] = f"{'done' if ok else 'failed'} ({detail})"

    async def token() -> str:
        return "e2e-placeholder"

    async def say(npc: str, text: str) -> list[str]:
        await link.debug("player_goto", to=npc, distance=250)
        snap = await link.snapshot(npc, fresh=True)
        conv = dialogue.open(npc, snap.npc.name)
        await dialogue.say_as_player(npc, text)
        lines = list(conv.last_lines)
        if lines:
            await _until(lambda: all((npc, line) in started for line in lines), 20)
            await _until(lambda: not dialogue.speaking(npc), 15)
        return lines

    def heard(npc: str, lines: list[str]) -> int:
        return sum((npc, line) in started for line in lines)

    link.listeners.append(on_message)
    try:
        for npc in (LOBART, HILDA):
            await link.debug("skip_important", near=npc)
            await attach_when_free(link, npc)

        turns = {LOBART: 0, HILDA: 0}
        call_id = "e2e_recall"
        call_request: dict[str, Any] = {}
        call_response = ""

        def answer(request: dict[str, Any], n: int) -> list[dict[str, Any]]:
            nonlocal call_response
            key = request.get("prompt_cache_key")
            if any(i.get("call_id") == call_id for i in request["input"]):
                return reply(f"ws_{n}", "Вспомнил, работа найдётся.")
            if key in turns:
                turns[key] += 1
            if key == LOBART and turns[LOBART] == 2:
                call_request.update(request)
                call_response = f"ws_{n}"
                return reply(
                    call_response,
                    "",
                    call={
                        "type": "function_call",
                        "id": "fc_e2e",
                        "call_id": call_id,
                        "name": "recall",
                        "arguments": '{"query":"ферма"}',
                    },
                )
            return reply(f"ws_{n}", "На ферме всё спокойно." if key == HILDA else "Здравствуй, путник.")

        async with ResponsesServer(answer) as server:
            backend = OpenAIResponsesBackend("e2e", token, base_url=server.base_url, websocket=True)
            dialogue.llm = backend
            try:
                first = await say(LOBART, "Здравствуй, Лобарт.")
                hilda = await say(HILDA, "Здравствуй, Хильда.")
                second = await say(LOBART, "Вспомни, какая работа есть на ферме?")
                lobart = [r for c in server.connections for r in c if r.get("prompt_cache_key") == LOBART]
                lines = [*first, *second]
                spoken = heard(LOBART, lines)
                check(
                    "ws_said",
                    bool(first and second) and spoken == len(lines) and len(lobart) == 3
                    and all(r.get("type") == "response.create" for r in lobart)
                    and not server.http_requests,
                    f"Lobart line_started={spoken}/{len(lines)}, response.create={len(lobart)}/3, "
                    f"cache_keys={sum(r.get('prompt_cache_key') == LOBART for r in lobart)}, "
                    f"HTTP={len(server.http_requests)}",
                )
                own = {
                    npc: {i for i, c in enumerate(server.connections)
                          if any(r.get("prompt_cache_key") == npc for r in c)}
                    for npc in (LOBART, HILDA)
                }
                check(
                    "ws_own",
                    len(server.connections) == 2 and len(own[LOBART]) == len(own[HILDA]) == 1
                    and own[LOBART].isdisjoint(own[HILDA]) and turns == {LOBART: 2, HILDA: 1}
                    and bool(hilda) and heard(HILDA, hilda) == len(hilda),
                    f"connections={len(server.connections)}/2, Lobart={len(own[LOBART])} "
                    f"for {turns[LOBART]} turns, Hilda={len(own[HILDA])} for {turns[HILDA]} turn, "
                    f"Hilda line_started={heard(HILDA, hilda)}/{len(hilda)}",
                )
                continued = [r for r in lobart if r.get("previous_response_id") == call_response]
                added = continued[0]["input"] if len(continued) == 1 else []
                choice = call_request.get("tool_choice")
                offered = any(t.get("name") == "recall" for t in call_request.get("tools", []))
                if isinstance(choice, dict):
                    offered = offered and any(t.get("name") == "recall" for t in choice.get("tools", []))
                else:
                    offered = offered and choice != "none"
                same = any(
                    any(r is continued[0] for r in c)
                    and any(r.get("input") == call_request.get("input") for r in c)
                    for c in server.connections
                ) if continued else False
                check(
                    "ws_continued",
                    bool(call_response) and offered and same and len(continued) == len(added) == 1
                    and added[0].get("type") == "function_call_output"
                    and added[0].get("call_id") == call_id and bool(added[0].get("output"))
                    and not added[0]["output"].startswith("Отклонено"),
                    f"offered_recall={int(offered)}, matching_previous_response_id={len(continued)}/1, "
                    f"same_connection={int(same)}, added_items={len(added)}/1 "
                    f"vs first_input={len(call_request.get('input', []))}",
                )
            finally:
                dialogue.llm = original
                await backend.aclose()

        class Warnings(logging.Handler):
            def __init__(self) -> None:
                super().__init__(logging.WARNING)
                self.count = 0

            def emit(self, record: logging.LogRecord) -> None:
                if "no websocket" in record.getMessage() and "over HTTP" in record.getMessage():
                    self.count += 1

        warnings = Warnings()
        transport_log = logging.getLogger("gothic_ai.llm.openai_responses")
        fallback = ResponsesServer(lambda r, n: reply(f"fallback_{n}", "И по старой дороге дойдём."))
        async with fallback as server:
            server.refuse_websocket = True
            backend = OpenAIResponsesBackend("e2e", token, base_url=server.base_url, websocket=True)
            dialogue.llm = backend
            transport_log.addHandler(warnings)
            try:
                first = await say(LOBART, "Лобарт, ты меня слышишь?")
                handshakes = server.handshakes
                second = await say(LOBART, "И ещё раз здравствуй.")
                lines = [*first, *second]
                spoken = heard(LOBART, lines)
                check(
                    "ws_refused",
                    bool(first and second) and spoken == len(lines) and server.refused >= 1
                    and not server.connections and len(server.http_requests) == 2 and warnings.count == 1
                    and server.handshakes == handshakes
                    and all(r.get("prompt_cache_key") == LOBART for r in server.http_requests),
                    f"refused={server.refused}, HTTP={len(server.http_requests)}/2, "
                    f"line_started={spoken}/{len(lines)}, warnings={warnings.count}/1, "
                    f"cooldown_handshakes={server.handshakes - handshakes}/0",
                )
            finally:
                transport_log.removeHandler(warnings)
                dialogue.llm = original
                await backend.aclose()

        async with ResponsesServer(lambda r, n: reply(f"http_{n}", "Да, слышу тебя.")) as server:
            backend = OpenAIResponsesBackend("e2e", token, base_url=server.base_url, websocket=False)
            dialogue.llm = backend
            try:
                lines = await say(LOBART, "Лобарт, ответь без сокета.")
                spoken = heard(LOBART, lines)
                check(
                    "http_only",
                    bool(lines) and spoken == len(lines) and server.handshakes == 0
                    and len(server.http_requests) == 1
                    and server.http_requests[0].get("prompt_cache_key") == LOBART,
                    f"handshakes={server.handshakes}/0, HTTP={len(server.http_requests)}/1, "
                    f"line_started={spoken}/{len(lines)}",
                )
            finally:
                dialogue.llm = original
                await backend.aclose()
    finally:
        dialogue.llm = original
        link.listeners.remove(on_message)
        for npc in (LOBART, HILDA):
            await link.act(npc, "return_to_routine")
    return _logged(results)


async def m2_actions(
    link: GameLink, dialogue: DialogueManager, npc: str = "NONE_100_XARDAS"
) -> dict[str, str]:
    """M2 check of the game-side actions: snapshot contents, give_item, follow/stop, gestures."""
    await link.wait_world()
    await attach_when_free(link, npc)
    snap = await link.snapshot(npc)
    log.info("inventory of %s: %s", npc, [(i.item, i.name, i.count, i.equipped) for i in snap.npc.inventory])
    if snap.player is not None:
        p = snap.player
        log.info(
            "player: guild=%s armor=%s melee=%s ranged=%s hp=%s/%s",
            p.guild,
            p.armor,
            p.melee,
            p.ranged,
            p.hp,
            p.hp_max,
        )
    log.info("nearby npcs: %s", [(o.id, o.name, round(o.distance)) for o in snap.nearby_npcs])

    results: dict[str, str] = {}
    potion = "ITPO_HEALTH_01"
    results["debug_add_item"] = (await link.act(npc, "debug_add_item", item=potion, count=2)).status

    def count_of(s: Snapshot) -> int:
        return next((i.count for i in s.npc.inventory if i.item == potion), 0)

    # The given decision goes through turn checks, the game transfer and its memory note.
    off = model_off(dialogue)
    dialogue.quick = None
    off.given(
        "дано: Ксардас даёт зелье", who=npc, when="Дай зелье",
        calls=[ToolCall("give_item", {"item": potion, "count": 1})],
    )
    off.silent("дано: Ксардас молчит (зелье передано)", who=npc, when="Дай зелье")
    conv = dialogue.open(npc, snap.npc.name)
    before = count_of(await link.snapshot(npc, fresh=True))
    await dialogue.say_as_player(npc, "Дай зелье")
    for _ in range(60):
        if any(m.role == "developer" for m in conv.history):
            break
        await asyncio.sleep(0.5)
    after = count_of(await link.snapshot(npc, fresh=True))
    note = next((m.content for m in conv.history if m.role == "developer"), "no note")
    results["give_item"] = (
        f"{'done' if after == before - 1 else 'failed'} ({potion}: {before} -> {after}, {note})"
    )

    res = await link.act(npc, "give_item", item="ITMI_NOT_A_REAL_ITEM", count=1)
    results["give_item_missing"] = (
        f"{'done' if res.status == 'rejected' else 'failed'} ({res.status}: {res.detail})"
    )

    ended: list[str] = []
    link.listeners.append(lambda m: ended.append(m.reason) if isinstance(m, FollowEnded) else None)
    res = await link.act(npc, "follow", npc="PLAYER")
    following = (await link.snapshot(npc, fresh=True)).npc.following
    results["follow"] = f"{res.status}, following={following}"
    await asyncio.sleep(2)
    res = await link.act(npc, "stop")
    await asyncio.sleep(0.5)
    results["stop"] = f"{res.status}, follow_ended={ended}"

    for gesture, anim in NPC_GESTURES.items():
        res = await link.act(npc, "play_ani", name=anim)
        unavailable = res.status == "rejected" and res.detail == f"unknown animation: {anim}"
        ok = res.status == "done" or unavailable
        results[f"gesture {gesture}"] = (
            f"{'done' if ok else 'failed'} ({res.status}{': ' + res.detail if res.detail else ''})"
        )

    await link.act(npc, "return_to_routine")
    for name, outcome in results.items():
        log.info("%-24s %s", name, outcome)
    return results


async def tts_lines(
    link: GameLink, dialogue: DialogueManager, npc: str = "NONE_100_XARDAS"
) -> dict[str, str]:
    """TTS check: every line of a reply reaches the game with its audio and is spoken aloud."""
    off = model_off(dialogue)
    dialogue.quick = None
    off.given(
        "дано: реплика Ксардаса для пути озвучки", who=npc,
        when="Расскажи о драконах.", line=MOOD_REPLY,
    )
    if os.environ.get("GOTHIC_TTS_RECORD") == "1":
        off.silent(
            "дано: Ксардас молчит (крыса напала на героя на стенде записи голоса)", who=npc,
            when="гигантская крыса нападает на героя",
        )
    await link.wait_world()
    await attach_when_free(link, npc)
    snap = await link.snapshot(npc)
    conv = dialogue.open(npc, snap.npc.name)
    voiced: dict[str, bool] = {}
    link.listeners.append(
        lambda m: voiced.__setitem__(m.line, m.voiced) if isinstance(m, LineStarted) else None
    )
    started = asyncio.get_running_loop().time()
    await dialogue.say_as_player(npc, "Расскажи о драконах.")
    lines = list(conv.last_lines)
    for _ in range(240):  # each line is voiced, then spoken for as long as its audio lasts
        if lines and all(line in voiced for line in lines):
            break
        await asyncio.sleep(0.25)
    first = asyncio.get_running_loop().time() - started
    await asyncio.sleep(3)  # let the last line play
    await link.act(npc, "return_to_routine")
    ok = bool(lines) and all(voiced.get(line) for line in lines)
    aloud = sum(voiced.get(line, False) for line in lines)
    results = {"voice": f"{'done' if ok else 'failed'} ({aloud}/{len(lines)} voiced)"}
    results["timing"] = f"done (all lines started within {first:.1f}s)"
    for name, outcome in results.items():
        log.info("%-10s %s", name, outcome)
    return results


async def m3_memory_voice(
    link: GameLink,
    dialogue: DialogueManager,
    voice: VoiceInput | None,
    npc: str = "NONE_100_XARDAS",
    slot: int = 9,
) -> dict[str, str]:
    """M3 check: memories survive save/load and follow the save, push-to-talk becomes a player line.

    Talk, save into `slot`, talk more, load the slot: the npc must remember the first talk only.
    Then one push-to-talk utterance (the server's audio source, e.g. a wav file) goes through ASR.
    """
    off = model_off(dialogue)
    dialogue.quick = None
    off.given(
        "дано: реплика Ксардаса до сохранения", who=npc, when="Запомни: меня зовут Тестер.",
        line="Я тебя услышал.",
    )
    off.given(
        "дано: реплика Ксардаса после сохранения", who=npc,
        when="А это я сказал уже после сохранения.", line="Продолжай.",
    )
    results: dict[str, str] = {}
    await link.wait_world()
    if link.session is None:
        await wait_message(link, Session, timeout=10)
    assert link.session is not None
    first = link.session.branch
    results["session"] = f"done ({first}, {link.session.reason})"

    await attach_when_free(link, npc)
    snap = await link.snapshot(npc)
    dialogue.open(npc, snap.npc.name)
    await dialogue.say_as_player(npc, "Запомни: меня зовут Тестер.")
    head = dialogue.memory.head(first)
    await asyncio.sleep(0.5)  # the game has the head by now

    for attempt in range(30):  # the game refuses to save during the opening dialog
        try:
            saving = asyncio.ensure_future(wait_message(link, Saved, timeout=60))
            await link.debug("save", slot)
            break
        except GameError as err:
            saving.cancel()
            if attempt == 29:
                raise
            log.info("save refused (%s), retrying", err)
            await asyncio.sleep(2)
    saved = await saving
    results["save"] = f"{'done' if (saved.branch, saved.seq) == (first, head) else 'failed'} ({saved.seq})"

    await dialogue.say_as_player(npc, "А это я сказал уже после сохранения.")
    loaded = asyncio.ensure_future(wait_message(link, Session, lambda m: m.reason == "load"))
    await link.debug("load", slot)
    session = await loaded
    ok = (session.parent, session.parent_seq) == (first, head) and session.branch != first
    results["load"] = (
        f"{'done' if ok else 'failed'} ({session.branch} from {session.parent}@{session.parent_seq})"
    )

    await link.wait_world()
    await attach_when_free(link, npc)
    snap = await link.snapshot(npc, fresh=True)
    conv = dialogue.open(npc, snap.npc.name)
    said = [m.content for m in conv.history if m.role == "user"]
    ok = said == ["Запомни: меня зовут Тестер."]
    results["memory"] = f"{'done' if ok else 'failed'} (remembers {said})"

    if voice is not None:
        off.given("дано: реплика Ксардаса на распознанный голос", who=npc, line="Я слышу тебя.")
        started: list[str] = []
        link.listeners.append(lambda m: started.append(m.line) if isinstance(m, LineStarted) else None)
        before = len(conv.memory.entries)
        voice.start(focus=npc)  # the hero looks at him: talk.py gives him the phrase
        await asyncio.sleep(getattr(voice.source, "duration", 0.3) + 0.2)  # a wav is "spoken" in real time
        voice.stop(recognize=True)
        for _ in range(120):
            if len(conv.memory.entries) >= before + 2 and conv.last_lines and conv.last_lines[0] in started:
                break
            await asyncio.sleep(0.25)
        heard = next((e.content for e in conv.memory.entries[before:] if e.role == "user"), None)
        results["voice"] = f"{'done' if heard else 'failed'} (heard {heard!r})"

    await link.act(npc, "return_to_routine")
    for name, outcome in results.items():
        log.info("%-10s %s", name, outcome)
    return results


async def m4_planner_bridge(
    link: GameLink, npc: str = "NONE_100_XARDAS", planner: NpcPlanner | None = None
) -> dict[str, str]:
    """M4 check of what the npc planner needs from the bridge (protocol v5): the roster, soft actions
    queued like script actions and their end (npc_idle), and that a taken-over npc is left alone."""
    events: list[NpcEvent] = []
    link.listeners.append(lambda m: events.append(m) if isinstance(m, NpcEvent) else None)
    await link.wait_world()
    results: dict[str, str] = {}
    roster = await wait_message(link, NpcRoster, lambda m: bool(m.npcs), timeout=120)
    if not any(e.id == npc for e in roster.npcs):  # e.g. a save elsewhere: the nearest npc on its routine
        free = sorted((e for e in roster.npcs if e.activity == "routine"), key=lambda e: e.distance)
        npc = (free or roster.npcs)[0].id
    me = next(e for e in roster.npcs if e.id == npc)
    log.info("roster: %s", [(e.id, e.name, round(e.distance), e.activity, e.in_view) for e in roster.npcs])
    results["roster"] = (
        f"done ({len(roster.npcs)} npc, {npc}: {me.distance:.0f} cm, {me.activity}, in_view={me.in_view}, "
        f"time {roster.hour}:{roster.minute:02d})"
    )

    async def soft(action: NpcActType, target: str = npc, wait_busy: bool = True, **args: object) -> str:
        for _ in range(60 if wait_busy else 1):  # the npc may be in a scripted dialog at a new game
            # the bridge works in the world tick: while the game pauses (menu, video) it answers later
            res = asyncio.ensure_future(
                wait_message(link, NpcActResult, lambda m: m.npc == target, timeout=15)
            )
            idle = asyncio.ensure_future(wait_message(link, NpcIdle, lambda m: m.npc == target, timeout=40))
            await asyncio.sleep(0)  # both listen before the command goes out
            await link.npc_act(target, action, **args)
            r = await res
            if r.status == "queued":
                i = await idle
                return f"{'done' if i.reason == 'done' else 'failed'} ({i.reason})"
            idle.cancel()
            if not wait_busy or "busy" not in (r.detail or ""):
                return f"rejected ({r.detail})"
            await asyncio.sleep(1)
        return "rejected (busy for a minute)"

    results["turn_to"] = await soft("turn_to")
    results["say_svm"] = await soft("say_svm", svm="NOTNOW")
    results["play_ani"] = await soft("play_ani", name="T_GREETNOV")
    results["look_at"] = await soft("look_at", ms=1000)
    results["unknown_npc"] = await soft("turn_to", target="NOT_AN_NPC")

    await attach_when_free(link, npc)
    busy = await wait_message(
        link, NpcRoster, lambda m: any(e.id == npc and e.activity == "attached" for e in m.npcs), timeout=5
    )
    results["attached_in_roster"] = "done" if busy else "failed"
    results["attached_soft_act"] = await soft("turn_to", wait_busy=False)
    await link.act(npc, "return_to_routine")

    near = [e for e in events if e.npc == npc and e.kind == "player_near"]
    if me.distance <= 500:  # the bridge reports the player coming within 5 m
        results["player_near"] = f"done ({near[0].distance:.0f} cm)" if near else "failed (no event)"
    if planner is not None:
        await asyncio.sleep(1)
        snap = planner.snapshot()
        asked = sum(snap["sent"].values())
        ok = snap["npcs"] and (asked > 0 or not near)  # an event near the player makes it ask the model
        results["planner"] = f"{'done' if ok else 'failed'} ({snap})"
    for name, outcome in results.items():
        log.info("%-20s %s", name, outcome)
    return results


async def _svm_kill_event(
    link: GameLink, dialogue: DialogueManager, *, log_dir: Path
) -> dict[str, str]:
    """A free companion kills a tagged beast through the game's own combat state."""
    npc, beast, tag = "BAU_4300_ADDON_CAVALORN", "SCAVENGER", "svm_native_kill"
    arena = "NW_FARM1_FIELD_06"
    messages: list[GameMessage] = []
    starts: dict[str, bool] = {}
    arrivals: dict[str, float] = {}
    voice_starts: dict[str, float] = {}

    def record(message: GameMessage) -> None:
        messages.append(message)
        if isinstance(message, SvmLine) and message.npc == npc:
            arrivals[message.id] = time.monotonic()
        elif isinstance(message, LineStarted) and message.npc == npc:
            starts[message.line] = message.voiced
            voice_starts[message.line] = time.monotonic()

    def trace(event_id: str) -> dict[str, Any] | None:
        if dialogue.trace is None or not dialogue.trace.path().exists():
            return None
        return next((row for row in read_trace(dialogue.trace.path())
                     if row.get("type") == "svm_line" and row.get("id") == event_id), None)

    def kill_svm() -> SvmLine | None:
        killed = False
        for message in messages:
            if isinstance(message, NpcDied) and message.tag == tag and message.killer == npc:
                killed = True
            elif killed and isinstance(message, SvmLine) and message.npc == npc:
                return message
        return None

    async def health(value: int, trigger_id: str) -> bool:
        field = ["field", ["inst", beast], "ATTRIBUTE", 0]
        steps = [
            {"do": "set", "target": ["field", ["inst", beast], "ATTRIBUTE", 1],
             "value": ["int", value]},
            {"do": "set", "target": field, "value": ["int", value]},
        ]
        await link.patch_graph([triggers.trigger(trigger_id, triggers.STATE, steps)])
        try:
            return await _until_async(lambda: link.story_eval(npc, [field]),
                                      lambda values: values == [value] or
                                      (value == 5 and values == [0]), 5)
        finally:
            await link.patch_graph([triggers.removal(trigger_id)])

    await link.debug("skip_important", near=npc)
    await link.debug("player_goto", waypoint=arena)
    ready, detail = await prepare_npc_pose(
        link, npc, arena, require_perception_ready=False,
    )
    if not ready:
        return {"native_event_ready": f"failed ({detail})"}
    await link.debug("teleport", near=npc, distance=900)
    await link.story_effect(npc, [{"do": "party", "value": 1}])
    lines_before = set(dialogue._lines)
    game_log = log_dir / "game.log"
    native_before = game_log.read_text(encoding="utf-8", errors="replace").count(
        f"[ai] native svm {npc} "
    )
    link.listeners.insert(0, record)
    try:
        spawned = await link.story_spawn(beast, tag=tag, near=npc, distance=350)
        # Keep this one beast alive through the native opening shout and its speech cooldown.
        if spawned != 1 or not await health(100000, "DIR_SVM_BEAST_HEALTH"):
            return {"native_event_ready": "failed (beast health preparation failed)"}
        prepared = await link.snapshot(npc, fresh=True)
        log.info("svm native kill preparation: npc=%s target=%s spawned=%d party=%s "
                 "npc_hp=%s state=%s hero_cm=%s target_view=%s", npc, beast, spawned,
                 link.party.get(npc), prepared.npc.hp,
                 detail.get("view", {}).get("state"),
                 prepared.player.distance if prepared.player else None,
                 [other.model_dump() for other in prepared.nearby_npcs if other.id == beast])
        if prepared.player is None or prepared.player.distance > 3000:
            return {"native_event_ready": "failed (beast or nearby hero unavailable)"}
        # No attach, scripted output or debug kill: ZS_ATTACK chooses and lands the lethal hit.
        # This is the native reason for defending a human from a beast. The guild-enemy
        # reason randomly suppresses a party member's victory line in B_Say_AttackEnd.
        await link.npc_act(npc, "fight", npc=beast, reason="AR_MONSTERVSHUMAN")
        await asyncio.sleep(8)

        def quiet() -> bool:
            conv = dialogue.conversations.get(npc)
            return not dialogue._svm_busy(npc) and (conv is None or not conv.svm_pending)

        if not await _until(quiet, 8) or not await health(5, "DIR_SVM_BEAST_FINISH"):
            return {"native_event_ready": "failed (opening shout has not settled or beast unavailable)"}
        log.info("svm native kill ready: npc=%s target=%s hp=5 reason=AR_MONSTERVSHUMAN "
                 "party=%s native_combat=true", npc, beast, link.party.get(npc))
        killed = await _until(lambda: any(isinstance(msg, NpcDied) and msg.tag == tag
                                        and msg.killer == npc for msg in messages), 35)
        results = {"native_event_kill": f"{'done' if killed else 'failed'} "
                   f"(tag={tag}, killer={npc}, events="
                   f"{[msg.model_dump() for msg in messages if isinstance(msg, NpcDied)]})"}
        if not killed:
            return results
        intercepted = await _until(lambda: kill_svm() is not None, 8)
        if not intercepted:
            results["native_event_svm"] = "failed (native kill produced no svm_line within 8s)"
            return results
        event = kill_svm()
        assert event is not None
        if not await _until(lambda: trace(event.id) is not None, 8):
            results["native_event_svm"] = f"failed ({event.svm}, no trace within 8s)"
            return results
        row = trace(event.id)
        assert row is not None
        answer = row.get("answer", "")
        line = next((line for line in dialogue._lines.keys() - lines_before
                     if dialogue._lines[line][0] == answer), None)
        voiced = line is not None and await _until(lambda: line in starts, 8) and starts[line]
        logged = game_log.read_text(encoding="utf-8", errors="replace")
        native = logged.count(f"[ai] native svm {npc} ") - native_before
        ok = row["outcome"] == "said" and voiced and f"[ai] voice {line} starts" in logged and native == 0
        game_voice_ms = (voice_starts[line] - arrivals[event.id]) * 1000 if voiced else None
        results["native_event_svm"] = (
            f"{'done' if ok else 'failed'} ({event.svm}: {event.text!r} -> {answer!r}; "
            f"outcome={row['outcome']}, first_phrase_ms={row.get('first_phrase_ms')}, "
            f"voice_ms={row.get('voice_ms')}, game_voice_ms={game_voice_ms}, "
            f"line={line}, voiced={bool(voiced)}, native={native})"
        )
        return results
    finally:
        link.listeners.remove(record)


async def svm_lines(
    link: GameLink, dialogue: DialogueManager, *, log_dir: Path
) -> dict[str, str]:
    """Hear ten live quick-model SVM lines, or the native line after the model goes away."""
    npc = "NONE_100_XARDAS"
    await link.wait_world()
    await link.debug("skip_important", near=npc)
    await attach_when_free(link, npc)
    await link.debug("player_goto", to=npc, distance=250)
    events: list[SvmLine] = []
    starts: dict[str, bool] = {}

    def record(message: GameMessage) -> None:
        if isinstance(message, SvmLine) and message.npc == npc:
            events.append(message)
        elif isinstance(message, LineStarted) and message.npc == npc:
            starts[message.line] = message.voiced

    results: dict[str, str] = {}

    def game_log() -> str:
        return (log_dir / "game.log").read_text(encoding="utf-8", errors="replace")

    def trace(event_id: str) -> dict[str, Any] | None:
        if dialogue.trace is None or not dialogue.trace.path().exists():
            return None
        return next(
            (row for row in read_trace(dialogue.trace.path())
             if row.get("type") == "svm_line" and row.get("id") == event_id),
            None,
        )

    async def native_line() -> None:
        before = len(events)
        native_before = game_log().count(f"[ai] native svm {npc} $NOTNOW ")
        action = await link.act(npc, "say_svm", svm="$NOTNOW", overlay=False, npc="PLAYER")
        following = await link.act(npc, "wait", ms=1)
        native_after = game_log().count(f"[ai] native svm {npc} $NOTNOW ")
        replace = dialogue.svm_lines and dialogue.quick is not None and dialogue._svm_available
        ok = (not replace and action.status == following.status == "done" and len(events) == before
              and native_after == native_before + 1)
        results["native_fallback"] = (
            f"{'done' if ok else 'failed'} (replace={str(replace).lower()}, "
            f"native={native_after - native_before}, "
            f"svm_line={len(events) - before}, action={action.status}, next={following.status})"
        )

    link.listeners.insert(0, record)
    try:
        await link.act(npc, "turn_to", npc="PLAYER")
        await asyncio.sleep(3.1)
        if not dialogue.svm_lines or dialogue.quick is None or not dialogue._svm_available:
            await native_line()
            return _logged(results)

        svms = (
            "NOTNOW", "GETOUTOFHERE", "WEAPONDOWN", "DIRTYTHIEF", "STOPMAGIC", "NOTBAD",
            "NEVERHITMEAGAIN", "HELP", "OHMYGODITSAFIGHT", "GOODMONSTERKILL", "WHATWASTHAT",
        )
        said = errors = late = 0
        for index in range(2 * len(svms)):
            svm = f"${svms[index % len(svms)]}"
            overlay = index % 2 == 0
            before, lines_before = len(events), set(dialogue._lines)
            native_before = game_log().count(f"[ai] native svm {npc} ")
            action = await link.act(npc, "say_svm", svm=svm, overlay=overlay, npc="PLAYER")
            if not await _until(lambda before=before: len(events) > before, 3):
                results["intercept"] = f"failed ({svm}, action={action.status}, no svm_line)"
                break
            event = events[before]
            valid = (event.svm == svm and bool(event.text) and event.target == "PC_HERO"
                     and event.overlay == overlay)
            if not valid or not await _until(lambda event=event: trace(event.id) is not None, 8):
                results["trace"] = f"failed ({event.id}, valid={valid}, no result within 8s)"
                break
            row = trace(event.id)
            assert row is not None
            outcome, answer = row["outcome"], row.get("answer", "")
            errors = errors + 1 if outcome == "error" else 0
            late = late + 1 if outcome == "late" else 0
            log.info("svm sample %s: %r -> %r (%s, %.1f ms)",
                     event.id, event.text, answer, outcome, row["elapsed_ms"])
            if late == 2:
                results["deadline"] = "failed (two consecutive late SVM requests; stop)"
                break
            if not dialogue._svm_available:
                results["model_errors"] = f"done ({errors} scenario errors, replacement disabled)"
                await asyncio.sleep(0.2)
                await native_line()
                break
            if outcome == "said":
                line = next((line for line in dialogue._lines.keys() - lines_before
                             if dialogue._lines[line][0] == answer), None)
                voiced = line is not None and await _until(lambda line=line: line in starts, 8)
                if voiced:
                    voiced = starts[line]
                played = voiced and f"[ai] voice {line} starts" in game_log()
                native_after = game_log().count(f"[ai] native svm {npc} ")
                ok = bool(played and native_after == native_before)
                said += 1
                results[f"gemma_{said:02}"] = (
                    f"{'done' if ok else 'failed'} ({event.text!r} -> {answer!r}; "
                    f"first_phrase_ms={row['first_phrase_ms']:.1f}, voice_ms={row['voice_ms']:.1f}, "
                    f"line={line}, voiced={bool(voiced)}, native={native_after - native_before})"
                )
                if not ok or said == 10:
                    break
            # Do not make the next SVM compete with this NPC's last words or overlay voice.
            await asyncio.sleep(4)
        if "native_fallback" not in results:
            results["samples"] = f"{'done' if said == 10 else 'failed'} ({said}/10 live Gemma lines)"
            if said == 10:
                results.update(await _svm_kill_event(link, dialogue, log_dir=log_dir))
        return _logged(results)
    finally:
        link.listeners.remove(record)
        await link.act(npc, "return_to_routine")


async def m5_turn_loop(
    link: GameLink, shared: DialogueManager, npc: str = "NONE_100_XARDAS"
) -> dict[str, str]:
    """Given decisions exercise turn checks, item transfer, intents and incident speech after a reflex."""
    off = model_off(shared)
    shared.quick = None
    await link.wait_world()
    await attach_when_free(link, npc)
    snap = await link.snapshot(npc, fresh=True)
    results: dict[str, str] = {}
    potion = "ITPO_HEALTH_01"
    results["debug_add_item"] = (await link.act(npc, "debug_add_item", item=potion, count=2)).status

    def count_of(s: Snapshot) -> int:
        return next((i.count for i in s.npc.inventory if i.item == potion and not i.equipped), 0)

    intent = {"target": None, "attitude": "friendly", "agenda": "wants the hero to visit Lord Hagen"}
    off.given(
        "дано: Ксардас пытается выдать несуществующий свиток", who=npc,
        when="Дай мне свиток огненного шара",
        calls=[ToolCall("give_item", {"item": "ITSC_NOT_THERE", "count": 1})],
    )
    off.silent(
        "дано: Ксардас молчит (код отклонил выдачу свитка)", who=npc,
        when="Дай мне свиток огненного шара",
    )
    off.given(
        "дано: Ксардас даёт зелье", who=npc, when="Тогда дай зелье",
        calls=[ToolCall("give_item", {"item": potion, "count": 1})],
    )
    off.silent("дано: Ксардас молчит (зелье передано)", who=npc, when="Тогда дай зелье")
    off.given(
        "дано: Ксардас следует за героем", who=npc, when="Пойдём со мной",
        calls=[ToolCall("set_intent", {"goal": "follow_hero", **intent})],
    )
    off.silent("дано: Ксардас молчит (следует за героем)", who=npc, when="Пойдём со мной")
    off.given(
        "дано: Ксардас возвращается к своим делам", who=npc, when="Можешь остаться",
        calls=[ToolCall("set_intent", {"goal": "keep_routine", **intent})],
    )
    off.silent("дано: Ксардас молчит (вернулся к своим делам)", who=npc, when="Можешь остаться")
    off.given(
        "дано: реплика Ксардаса при нападении волка", who=npc, when="WOLF нападает на тебя",
        line="Проклятая тварь! Ко мне, герой!",
    )
    budget = Budget()
    dialogue = DialogueManager(link, off, PersonaProvider(None), trace=shared.trace, budget=budget)
    log.info("given: дано: %s бежит к герою при нападении и кивает на обращение", npc)
    reflexes = Reflexes(FixedDecider({"react": "run_to_hero", "gesture": "nod"}))
    desk = IncidentDesk(link, dialogue, reflexes, budget, shared.trace)
    desk.attached.add(npc)  # it was attached before the desk was listening
    conv = dialogue.open(npc, snap.npc.name)

    async def following(expected: bool) -> bool:
        for _ in range(20):
            if (await link.snapshot(npc, fresh=True)).npc.following == expected:
                return True
            await asyncio.sleep(0.5)
        return False

    try:
        # 1. The code rejects the missing item and still completes the turn.
        before = count_of(await link.snapshot(npc, fresh=True))
        await dialogue.say_as_player(npc, "Дай мне свиток огненного шара")
        unchanged = count_of(await link.snapshot(npc, fresh=True)) == before
        turn = next((
            row for row in reversed(list(read_trace(shared.trace.path())))
            if row.get("type") == "turn" and row.get("npc") == npc
            and row.get("trigger", {}).get("text") == "Дай мне свиток огненного шара"
        ), {}) if shared.trace is not None else {}
        steps = turn.get("steps", [])
        rejected = any(
            call.get("name") == "give_item" and call.get("outcome") == "rejected"
            for step in steps for call in step.get("calls", [])
        )
        ok = rejected and unchanged and turn.get("status") == "completed" and len(steps) >= 2
        results["rejected_give"] = (
            f"{'done' if ok else 'failed'} "
            f"(rejected={rejected}, unchanged={unchanged}, status={turn.get('status')}, steps={len(steps)})"
        )

        # 2. The accepted commitment transfers an actual item.
        await dialogue.say_as_player(npc, "Тогда дай зелье")
        for _ in range(60):
            if any(m.role == "developer" and "отдал" in m.content for m in conv.history):
                break
            await asyncio.sleep(0.5)
        after = count_of(await link.snapshot(npc, fresh=True))
        results["give"] = f"{'done' if after == before - 1 else 'failed'} ({potion}: {before} -> {after})"

        # 3. Intents move the body: follow, then back to its own business.
        await dialogue.say_as_player(npc, "Пойдём со мной")
        results["intent_follow"] = "done" if await following(True) else "failed (not following)"
        await dialogue.say_as_player(npc, "Можешь остаться")
        results["intent_routine"] = "done" if await following(False) else "failed (still following)"

        # 4. An incident: the body reacts first, then the given line is spoken.
        calls = len(off.used)
        reacted_at: float | None = None
        started = time.monotonic()
        link._dispatch(
            Perception(type="perception", npc=npc, perc="ASSESSDAMAGE", other="WOLF", distance=300.0)
        )
        for _ in range(100):
            if reacted_at is None and any(r.question == "react" for r in desk.reactions):
                reacted_at = time.monotonic() - started
            if len(off.used) > calls and conv.reply is not None and conv.reply.done():
                break
            await asyncio.sleep(0.1)
        words_at = time.monotonic() - started
        reaction = next((r for r in reversed(desk.reactions) if r.question == "react"), None)
        spoke = conv.history[-1].content if conv.history and conv.history[-1].role == "assistant" else ""
        results["incident_reflex"] = (
            f"{'done' if reaction and reaction.applied else 'failed'} "
            f"({reaction.choice if reaction else '-'}, applied={reaction.applied if reaction else '-'}, "
            f"{(reacted_at or 0) * 1000:.0f} ms)"
        )
        results["incident_words"] = (
            f"{'done' if spoke and (reacted_at or 99) < words_at else 'failed'} ({spoke})"
        )
    finally:
        await link.act(npc, "return_to_routine")
    return _logged(results)


@asynccontextmanager
async def _m5b_protect_hero(link: GameLink) -> AsyncIterator[None]:
    # Rats can hit the observer behind the cave wall. Leave both fighters vulnerable.
    flags = ["field", triggers.HERO, "FLAGS"]
    mask = ["var", "NPC_FLAG_IMMORTAL"]
    bit = ["&", flags, mask]
    original, = await link.story_eval("PC_HERO", [bit])
    guard = "DIR_M5B_PROTECT_HERO"
    await link.patch_graph([{"op": "vars", "vars": {guard: 0}}])

    async def set_immune(enabled: bool) -> None:
        # Removing a one-shot trigger leaves its counter in the world.
        await link.story_effect("PC_HERO", [{"do": "set", "var": guard, "value": 0}])
        value = ["|", flags, mask] if enabled else ["&", flags, ["~", mask]]
        try:
            await link.patch_graph([triggers.trigger(guard, triggers.STATE, [
                {"do": "set", "target": flags, "value": value},
            ])])
            if not await _until_async(lambda: link.story_eval("PC_HERO", [bit]),
                                      lambda values: (values[0] > 0) == enabled, 5):
                raise GameError(f"m5b: could not set hero immunity to {enabled}")
        finally:
            await link.patch_graph([triggers.removal(guard)])

    try:
        if not original:
            await set_immune(True)
        yield
    finally:
        await set_immune(bool(original))


def _m5b_check_hero(snap: Snapshot, stage: str, full_hp: int) -> None:
    player = snap.player
    if player is None or player.hp != full_hp or player.hp_max != full_hp:
        raise GameError(f"m5b {stage}: expected hero at {full_hp} HP, got {player}")
    log.info("m5b hero %s hp=%d/%d", stage, player.hp, player.hp_max)


async def m5b_bridge(link: GameLink, npc: str = "NONE_100_XARDAS") -> dict[str, str]:
    """M5b on the game: threats from others reach the server, the player's drawn weapon is perceived,
    and the new body actions work for free and attached npc's. A wolf is spawned next to the npc."""
    npc = npc.upper()
    await link.wait_world()
    await _m5b_player_weapon(link, "none")
    results: dict[str, str] = {}

    # 0. a free npc speaks a line, queued like its own (it waits for what the npc is busy with, e.g.
    # walking back to its routine spot: the engine does not take speech from the queue while walking)
    started_lines: list[LineStarted] = []
    link.listeners.append(lambda m: started_lines.append(m) if isinstance(m, LineStarted) else None)
    t0 = time.monotonic()
    await link.send(SayCmd(npc=npc, line="AIB_900001", text="Опять ты здесь.", overlay=None))
    for _ in range(150):
        if any(m.line == "AIB_900001" for m in started_lines):
            break
        await asyncio.sleep(0.1)
    queued = any(m.line == "AIB_900001" for m in started_lines)
    results["free_say"] = (
        f"{'done' if queued else 'failed'} (line started after {time.monotonic() - t0:.1f} s)"
    )

    async with _m5b_protect_hero(link):
        await _m5b_encounters(link, npc, started_lines, results)
    for name, outcome in results.items():
        log.info("%-24s %s", name, outcome)
    return results


async def _m5b_encounters(
    link: GameLink, npc: str, started_lines: list[LineStarted], results: dict[str, str],
) -> None:
    events: list[NpcEvent] = []
    link.listeners.append(lambda m: events.append(m) if isinstance(m, NpcEvent) else None)

    async def event(kinds: set[str], other: str, timeout: float) -> NpcEvent | None:
        for _ in range(int(timeout / 0.2)):
            hit = next((e for e in events if e.npc == npc and e.other == other and e.kind in kinds), None)
            if hit is not None:
                return hit
            await asyncio.sleep(0.2)
        return None

    initial = (await link.snapshot(npc, fresh=True)).player
    if initial is None or initial.hp_max is None or initial.hp_max <= 0 or initial.hp != initial.hp_max:
        raise GameError(f"m5b: expected a healthy hero at setup, got {initial}")

    # _091 puts Xardas beside a rock that blocks spells from his hand even when
    # the wolf is visible. Use _09's flat ground and its open southeast corridor.
    arena = "NW_XARDAS_TOWER_VALLEY_09"
    # Clear visible beasts at both staging points: relocation can retain the stock
    # encounter's enemy, and other wildlife can still approach during a fight.
    # debug kill drops victims by the hero; leave that food away from the wolves.
    async def clear_animals() -> None:
        around = (await link.snapshot(npc, fresh=True)).nearby_npcs
        for other in around:
            if not other.dead and other.guild >= BEASTS:
                await link.debug("kill", instance=other.id, near=npc)
        # Perception reaches beyond snapshot's 15 m, but only within its field of view.
        for view in await link.npc_view([npc]):
            for seen in view.sees:
                if seen.guild >= BEASTS and seen.body != "dead":
                    await link.debug("kill", instance=seen.id, near=npc)

    await link.debug("player_goto", waypoint="NW_XARDAS_TOWER_VALLEY_01")
    for clearing in ("NW_XARDAS_TOWER_VALLEY_091", arena):
        await link.debug("npc_goto", npc=npc, waypoint=clearing)
        await clear_animals()
    # npc_goto resolves script instances, so face needs PC_HERO, not the PLAYER alias.
    await link.debug("player_goto", pos=[23472, 1032, -10816])
    await link.debug("npc_goto", npc=npc, waypoint=arena, face="PC_HERO")
    await link.debug("teleport", near=npc, distance=300)

    # 1. the player draws a weapon next to the npc: the npc perceives it (it is free, scripts run)
    await attach_when_free(link, npc)
    await link.act(npc, "go_to_npc", npc="PLAYER", radius=300)
    # The approach changes the standing pose and can expose animals hidden from
    # the relocated book-reading pose. Clear that view before native perceptions resume.
    await link.debug("player_goto", waypoint="NW_XARDAS_TOWER_VALLEY_01")
    await clear_animals()
    await link.debug("teleport", near=npc, distance=300)
    await link.act(npc, "return_to_routine")
    # Returning control starts the old tower routine, and the approach above moved
    # Xardas off the arena waypoint. Place this preparation pose directly: this check
    # needs initialized native perceptions, not an incidental walk back to the arena.
    bodies = Bodies(link)
    ready = await bodies.act(
        npc, "start_activity", state="ZS_STAND_ARMSCROSSED", waypoint=arena,
        minutes=60, place=True, arrive=True, radius=100, timeout=15,
    )
    if ready.status != "arrived":
        current = (await link.routine(npc)).current
        snap = await link.snapshot(npc, fresh=True)
        views = await link.npc_view([npc])
        raise GameError(
            f"m5b arena preparation: {ready.status} {ready.detail}; state={current}; "
            f"pos={snap.npc.pos}; rot={snap.npc.rot}; nearby={snap.nearby_npcs}; "
            f"sees={[v.sees for v in views]}"
        )
    # Scan the final standing position too: the earlier relocated book-reading pose
    # can hide wildlife that only becomes visible after initialization.
    await clear_animals()
    events.clear()
    await _m5b_player_weapon(link, "melee")
    e = await event({"weapon_drawn"}, "PLAYER", 5)
    results["weapon_drawn"] = f"done ({e.npc}, {e.distance:.0f} cm)" if e else "failed (no weapon_drawn)"
    await _m5b_player_weapon(link, "none")

    # Two clear rays keep the first carcass out of the second spell lane. Both anchors
    # have level ground and leave at least 4 m between the hero and the spawn point.
    free_anchor = [23458, 963, -11533]
    attached_anchor = [23911, 960, -12066]

    async def place_fighters(anchor: list[int]) -> None:
        await link.debug("player_goto", pos=anchor)
        await link.debug("npc_goto", npc=npc, waypoint=arena, face="PC_HERO")

    async def spawn_wolf(distance: int, encounter: str) -> Snapshot:
        _m5b_check_hero(await link.snapshot(npc, fresh=True), f"before_{encounter}", initial.hp_max)
        await link.debug("spawn", instance="WOLF", near=npc, distance=distance)
        # The cave wall screens the hero while keeping both actors inside the 30 m AI radius.
        await link.debug("player_goto", waypoint="NW_XARDAS_TOWER_SECRET_CAVE_02")
        snap = await link.snapshot(npc, fresh=True)
        living = [o.distance for o in snap.nearby_npcs if o.id == "WOLF" and not o.dead]
        if len(living) != 1 or snap.player is None or not snap.player.hp:
            raise GameError(f"m5b spawn {distance}: wolves={living}, player={snap.player}")
        log.info("m5b spawn %d cm: mage=%s hero=%s hp=%s wolf=%.0f cm",
                 distance, snap.npc.pos, snap.player.pos, snap.player.hp, living[0])
        return snap

    # 2. a wolf next to the npc: the npc senses it or sees it attack
    await place_fighters(free_anchor)
    events.clear()
    await spawn_wolf(400, "free_fight")
    e = await event({"monster_near", "monster_attack", "hero_attacked"}, "WOLF", 20)
    results["monster_event"] = (
        f"done ({e.npc}: {e.kind} {e.other} '{e.other_name}' {e.distance or 0:.0f} cm {e.detail or ''})"
        if e
        else "failed (no threat event)"
    )

    # 3. a free npc fights it with the game's own combat; npc_idle once it is over
    idles: list[NpcIdle] = []
    link.listeners.append(lambda m: idles.append(m) if isinstance(m, NpcIdle) else None)
    started = time.monotonic()
    act = await link.npc_act(npc, "fight", npc="WOLF")
    for _ in range(300):
        if any(i.act == act for i in idles):
            break
        await asyncio.sleep(0.2)
    idle = next((i for i in idles if i.act == act), None)
    took = time.monotonic() - started
    ok = idle is not None and idle.reason == "done"
    results["free_fight"] = (
        f"{'done' if ok else 'failed'} ({idle.reason if idle else 'no npc_idle'}, {took:.1f} s)"
    )

    # 4. an attached npc: weapons, its own voiced line, and fight/flee handed to the scripts and back
    detached: list[str] = []
    link.listeners.append(
        lambda m: detached.append(m.reason) if isinstance(m, Detached) and m.npc == npc else None
    )

    def wolves(sn: Snapshot) -> str:
        return ", ".join(
            f"{o.name} {o.distance / 100:.0f} m{' dead' if o.dead else ''}" for o in sn.nearby_npcs
        )

    snap = await link.snapshot(npc, fresh=True)
    _m5b_check_hero(snap, "after_free_fight", initial.hp_max)
    killed = any(o.id == "WOLF" and o.dead for o in snap.nearby_npcs)
    results["after_free_fight"] = f"{'done' if killed else 'failed'} (around: {wolves(snap) or 'nobody'})"
    await place_fighters(attached_anchor)
    await link.attach(npc)
    for name, action, args in (
        ("attached_draw", "draw_weapon", {}),
        ("attached_remove", "remove_weapon", {}),
        ("attached_svm", "say_svm", {"svm": "NOTNOW"}),
    ):
        res = await link.act(npc, action, **args)  # type: ignore[arg-type]
        results[name] = f"{res.status} {res.detail or ''}".strip()
    await spawn_wolf(500, "attached_fight")
    started = time.monotonic()
    res = await link.act(npc, "fight", npc="WOLF", timeout=90)
    took = time.monotonic() - started
    snap = await link.snapshot(npc, fresh=True)
    _m5b_check_hero(snap, "after_attached_fight", initial.hp_max)
    results["attached_fight"] = (
        f"{'done' if res.status == 'done' and res.detail == 'target is down' and not detached else 'failed'} "
        f"({res.status} {res.detail or ''} in {took:.1f} s, still attached: {not detached}, "
        f"hp {snap.npc.hp}/{snap.npc.hp_max}, around: {wolves(snap)})"
    )
    # npc_goto only places free actors. Start a fresh attachment for the independent flight.
    await link.detach(npc)
    await place_fighters(attached_anchor)
    detached.clear()
    await link.attach(npc)
    before = await spawn_wolf(800, "attached_flee")
    res = await link.act(npc, "flee", npc="WOLF", timeout_ms=4000)
    after = await link.snapshot(npc, fresh=True)
    _m5b_check_hero(after, "after_attached_flee", initial.hp_max)
    moved = math.dist(before.npc.pos[::2], after.npc.pos[::2])
    results["attached_flee"] = (
        f"{'done' if res.status in ('done', 'timeout') and not detached and moved > 50 else 'failed'} "
        f"({res.status} {res.detail or ''}, moved {moved:.0f} cm, still attached: {not detached})"
    )
    # The flee wolf may stay with the hero outside the fleeing NPC's snapshot.
    # Remove that encounter before restoring the routine, even if it is out of view.
    try:
        await link.debug("kill", instance="WOLF", near="PC_HERO")
    except GameError as err:
        if str(err) != "no such creature alive":
            raise
    around = (await link.snapshot(npc, fresh=True)).nearby_npcs
    for other in around:
        if not other.dead and other.guild >= BEASTS:
            await link.debug("kill", instance=other.id, near=npc)
    await link.act(npc, "return_to_routine")

    # 5. a free npc speaks: queued like its own lines, or on the move (overlay) without stopping
    # right after return_to_routine the npc walks back to its spot: queued speech would wait for that,
    # a line on the move starts at once
    long_line = "Слушай внимательно, у нас мало времени, и я не стану повторять дважды: драконы уже здесь."
    t0 = time.monotonic()
    await link.send(SayCmd(npc=npc, line="AIB_900002", text=long_line, overlay=True))
    for _ in range(50):
        if any(m.line == "AIB_900002" for m in started_lines):
            break
        await asyncio.sleep(0.05)
    took = time.monotonic() - t0
    said = any(m.line == "AIB_900002" for m in started_lines)
    results["free_say_on_the_move"] = (
        f"{'done' if said and took < 1.0 else 'failed'} (started after {took:.2f} s while the npc walks back)"
    )

    # 6. the routine: read it, put the npc to an activity for a while, then back to a routine variant
    info = await link.routine(npc)
    entries = "; ".join(f"{e.start}-{e.end} {e.state} {e.waypoint}" for e in info.entries)
    results["routine"] = (
        f"{'done' if info.entries else 'failed'} (now {info.current}, variants {info.routines}, {entries})"
    )
    if info.entries:
        spot = info.entries[0].waypoint
        act = await link.npc_act(npc, "start_activity", state="ZS_SIT_CAMPFIRE", waypoint=spot, minutes=30)
        await asyncio.sleep(1.0)
        now = (await link.routine(npc)).current
        results["start_activity"] = (
            f"{'done' if now == 'ZS_SIT_CAMPFIRE' else 'failed'} (now {now} at {spot})"
        )
        variant = "START" if "START" in info.routines or not info.routines else info.routines[0]
        await link.npc_act(npc, "set_routine", name=variant)
        await asyncio.sleep(1.0)
        now = (await link.routine(npc)).current
        back = now == info.entries[0].state or now != "ZS_SIT_CAMPFIRE"
        results["set_routine"] = f"{'done' if back else 'failed'} ({variant}: now {now})"
    _m5b_check_hero(await link.snapshot(npc, fresh=True), "final", initial.hp_max)


async def m5c_free_npc(
    link: GameLink, shared: DialogueManager, npc: str = "NONE_100_XARDAS"
) -> dict[str, str]:
    """A free npc meets a wolf: given fight, day plan and speech exercise threat hold and overlay words."""
    from ..brain import GameApplier
    from ..brain.day import Habit
    from ..brain.planner import PlannerConfig

    await link.wait_world()
    info = await link.routine(npc)
    current = info.current
    # The native starting pose already is Xardas's only usual habit. The day menu correctly excludes
    # it, so give this fixed-decider fixture one distinct, executable option for its h1 choice.
    habit = Habit(
        "stand quietly and think", "ZS_STAND_WP" if current != "ZS_STAND_WP" else "ZS_STAND_ARMSCROSSED"
    )
    scripted = Habit("react to the player", "ZS_OBSERVEPLAYER")
    results: dict[str, str] = {}
    catalog = set(info.event_activities or [])
    missing = {
        habit.state, "ZS_SIT_BENCH", "ZS_SIT_CHAIR", "ZS_SIT_THRONE", "ZS_SAW", "ZS_COOK_STOVE",
    } - catalog
    results["event_catalog"] = (
        f"{'done' if not missing and scripted.state not in catalog else 'failed'} "
        f"({len(catalog)} event states, planned {habit.state}, missing {sorted(missing)})"
    )
    started_lines: list[LineStarted] = []
    link.listeners.append(lambda m: started_lines.append(m) if isinstance(m, LineStarted) else None)
    held: list[PerceptionHeld] = []
    link.listeners.append(lambda m: held.append(m) if isinstance(m, PerceptionHeld) else None)

    off = model_off(shared)
    shared.quick = None
    off.given(
        "дано: реплика Ксардаса при встрече с волком", who=npc, when="Событие:",
        line="Ещё одна тварь из тьмы. Прочь, или сгоришь!",
    )
    log.info("given: дано: %s дерётся, выбирает занятие h1 и зовёт на разговор (3.6)", npc)
    applier = GameApplier(link)
    planner = NpcPlanner(
        FixedDecider({"react": "fight", "plan": "h1"}, {"escalate": 3.6}, npcs={npc}),
        applier,
        config=PlannerConfig(ask_attitude=False, plan_period_s=3.0),
        routine_of=link.routine,
        habits_of=lambda who: [scripted, habit] if who == npc else habits_of(who),
    )
    link.listeners.append(planner.on_message)
    runner = asyncio.create_task(planner.run())
    dialogue = DialogueManager(link, off, PersonaProvider(None))
    budget = Budget()
    IncidentDesk(link, dialogue, None, budget, None, planner=planner)
    await link.send(ThreatControlCmd(hold=True))
    try:
        for _ in range(50):  # the roster brings the npc to the planner
            if npc in planner.npcs:
                break
            await asyncio.sleep(0.2)

        # 1. a quiet moment: the npc thinks of its next hour, from its own day and habits
        plan = None
        for _ in range(300):
            plan = next((d for d in applier.recent if d.npc == npc and d.question == "plan"), None)
            if plan is not None:
                break
            await asyncio.sleep(0.1)
        await asyncio.sleep(1.0)
        now = (await link.routine(npc)).current
        chosen = plan is not None and plan.args is not None and plan.args.get("catalog_only") is True
        results["day_plan"] = (
            f"{'done' if chosen and now == habit.state else 'failed'} "
            f"({plan.choice + ' ' + str(plan.args) if plan else 'no plan'}; now {now})"
        )
        receipt = asyncio.create_task(wait_message(
            link, NpcActResult, lambda m: m.npc == npc and m.action == "start_activity", timeout=5
        ))
        await asyncio.sleep(0)  # arm the result listener before sending the command
        requested = await link.npc_act(
            npc, "start_activity", state=scripted.state, waypoint=info.entries[0].waypoint, catalog_only=True
        )
        rejected = await receipt
        after = (await link.routine(npc)).current
        blocked = rejected.id == requested and rejected.status == "rejected" and rejected.detail == (
            f"activity is not in the event catalog: {scripted.state}"
        )
        results["scripted_activity_rejected"] = (
            f"{'done' if blocked and after == habit.state else 'failed'} ({rejected.detail}; now {after})"
        )
        await link.npc_act(npc, "set_routine", name="START")

        # 2. a wolf
        t0 = time.monotonic()
        await link.debug("spawn", instance="WOLF", near=npc, distance=400)
        decision = None
        for _ in range(150):
            decision = next((d for d in applier.recent if d.npc == npc and d.target), None)
            if decision is not None:
                break
            await asyncio.sleep(0.1)
        verdicts = list(applier.verdicts)
        results["threat_held"] = (
            f"done ({len(held)} held: {', '.join(f'{h.kind}/{h.other}' for h in held)}; verdicts {verdicts})"
            if held and any(to == "server" for _, to in verdicts)
            else f"failed (held {len(held)}, verdicts {verdicts})"
        )
        words = None
        for _ in range(150):
            words = next((m for m in started_lines if m.npc == npc), None)
            if words is not None:
                break
            await asyncio.sleep(0.1)
        results["words_on_the_move"] = (
            f"done ({time.monotonic() - t0:.1f} s after the spawn: {words.line})"
            if words
            else "failed (no words)"
        )
    finally:
        await link.send(ThreatControlCmd(hold=False))
        runner.cancel()
    for name, outcome in results.items():
        log.info("%-24s %s", name, outcome)
    return results


async def m5e_talk(
    link: GameLink,
    dialogue: DialogueManager,
    talk: TalkDesk,
    voice: VoiceInput | None,
    npc: str = "NONE_100_XARDAS",
    witness: str = "VLK_408_JORA",
) -> dict[str, str]:
    """M5e on the game: the hero talks without a window. Lines go in as the player makes them (the talk
    key and the input line, through the bridge's own paths, with the hero's own focus); the server picks
    the addressee, the npc's body follows the behavioral model (a fixed stand-in here), the hero's doings,
    an interruption and a witness go into memory, the conversation ends when the hero walks away, and a
    walking npc answers on the move. The action key can open the native menu after a voice reply.
    Replies are given for the speech queue."""
    await link.wait_world()
    results: dict[str, str] = {}
    started: list[tuple[float, LineStarted]] = []
    link.listeners.append(
        lambda m: started.append((time.monotonic(), m)) if isinstance(m, LineStarted) else None
    )
    off = model_off(dialogue)
    dialogue.quick = None
    log.info("given: дано: %s слушает героя во время разговора", npc)
    stand_in = FixedDecider({"posture": "listen"})
    talk.reflexes = Reflexes(stand_in)
    talk.end_silence_s = 3.0

    def lines_of(who: str, since: float = 0.0) -> list[LineStarted]:
        return [m for t, m in started if m.npc.upper() == who and t >= since]

    def notes(who: str) -> list[str]:
        conv = dialogue.conversations.get(who)
        return [m.content for m in conv.history if m.role == "developer"] if conv else []

    def heard() -> str:
        if talk.last is None:
            return "nothing heard"
        to, text = talk.last
        return f"{text!r} -> {to.id + ' by ' + to.why if to else 'nobody'}"

    if not await _until(lambda: npc in talk.people, 20):
        return {"roster": f"failed ({npc} is not around the hero)"}

    # 1. a typed line: the bridge adds the hero's focus, the server picks whom it is said to
    off.given(
        "дано: реплика Ксардаса на введённую строку", who=npc, when="Что мне делать дальше?",
        line="Ты снова здесь. Говори, что нужно.",
    )
    t0 = time.monotonic()
    await link.debug("type", text="Что мне делать дальше?")
    ok = await _until(lambda: talk.partner is not None and bool(lines_of(npc, t0)), 20)
    results["typed_line"] = (
        f"{'done' if ok and talk.partner and talk.partner.npc == npc else 'failed'} "
        f"({heard()}; body: {talk.partner.posture if talk.partner else '-'}, held {talk.held.get(npc)})"
    )

    # 2. the talk key held: the voice (a wav through the ASR service) names the npc
    results["native_dialog_after_voice"] = "failed (no voice reply)"
    if voice is not None:
        await _until(lambda: not dialogue.speaking(npc), 10)  # else the key would cut it off (step 4)
        off.given("дано: реплика Ксардаса на голос героя", who=npc, line="Я слышу тебя.")
        t0 = time.monotonic()
        await link.debug("ptt", state="start")
        await asyncio.sleep(getattr(voice.source, "duration", 1.0) + 0.3)  # a wav is spoken in real time
        await link.debug("ptt", state="stop")
        ok = await _until(lambda: bool(lines_of(npc, t0)) and talk.last is not None, 30)
        results["voice"] = f"{'done' if ok else 'failed'} ({heard()})"
        if ok and any(line.voiced for line in lines_of(npc, t0)):
            finished = await _until(lambda: not dialogue.speaking(npc), 10)
            if finished:
                # The game keeps the speech queue busy for a short breath after the audio.
                await asyncio.sleep(0.5)
            distance = talk.people[npc].distance if npc in talk.people else None
            listening = "listen" in talk.held.get(npc, set())
            if finished and listening and distance is not None and distance <= 500:
                await link.start_talk(npc)
                opened = await _until_async(link.dialog_menu, bool, 15)
                entries = await link.dialog_menu()
                if opened:
                    await link.story_effect(npc, [{"do": "end"}])
                    await _until_async(link.story_state, lambda state: not state["dialog"], 5)
                results["native_dialog_after_voice"] = (
                    f"{'done' if opened else 'failed'} ({distance:.0f} cm away; options: {entries})"
                )
            else:
                results["native_dialog_after_voice"] = (
                    f"failed (reply finished: {finished}; listening: {listening}; distance: {distance})"
                )

    # 3. the hero draws his weapon mid-conversation
    await link.debug("player_weapon", state="melee")
    ok = await _until(lambda: any("drew a weapon" in n for n in notes(npc)), 8)
    for _ in range(10):  # not while the drawing animation plays
        await asyncio.sleep(0.5)
        try:
            await link.debug("player_weapon", state="none")
            break
        except GameError:
            pass
    results["weapon_mid_talk"] = f"{'done' if ok else 'failed'} ({notes(npc)[-1:]})"

    # 4. the hero interrupts a long answer
    story = "Слушай внимательно. " + "Драконы пришли в долину рудников, и их ведёт сила Белиара. " * 5
    await _until(lambda: not dialogue.speaking(npc), 10)
    off.given(
        "дано: реплика Ксардаса для прерывания очереди", who=npc,
        when="Расскажи все о драконах", line=story,
    )
    t0 = time.monotonic()
    await link.debug("type", text="Расскажи всё о драконах")
    await _until(lambda: bool(lines_of(npc, t0)), 20)
    await asyncio.sleep(0.5)
    await link.debug("ptt", state="start")  # he starts to speak
    t_cut = time.monotonic()
    await asyncio.sleep(0.5)
    await link.debug("ptt", state="cancel")
    ok = await _until(lambda: any("перебил" in n for n in notes(npc)), 8)
    await asyncio.sleep(3.0)
    after = len(lines_of(npc, t_cut + 0.3))
    said = " ".join(dialogue._lines[m.line][0] for m in lines_of(npc, t0))
    results["interrupt"] = (
        f"{'done' if ok and after == 0 and len(said) < len(story) else 'failed'} "
        f"(said {len(said)} of {len(story)} chars, {after} line(s) after the cut)"
    )

    # 5. a witness hears what the hero says to the npc
    await link.debug("spawn", instance=witness, distance=300)
    near = await _until(lambda: witness in talk.people and talk.people[witness].distance <= 1000, 10)
    off.given(
        "дано: реплика Ксардаса при свидетеле", who=npc, when="Ксардас, кто этот человек?",
        line="Не знаю его.",
    )
    await link.debug("type", text="Ксардас, кто этот человек?")
    ok = await _until(lambda: any("слышал" in n for n in notes(witness)), 10)
    results["witness"] = f"{'done' if near and ok else 'failed'} ({notes(witness)[-1:] or heard()})"

    # 6. the hero walks away: after a silence the conversation is over and the npc goes back to its routine
    await _until(lambda: not dialogue.speaking(npc), 10)
    await link.debug("player_goto", near=npc, distance=1500)
    away = await _until(lambda: npc in talk.people and talk.people[npc].distance > 1000, 5)
    dist = talk.people[npc].distance / 100 if npc in talk.people else -1
    ok = await _until(lambda: talk.partner is None and npc not in talk.held, 15)
    results["walk_away"] = (
        f"{'done' if away and ok else 'failed'} ({dist:.0f} m away; held {talk.held.get(npc)}; "
        f"{notes(npc)[-1:]})"
    )

    # 7. a walking npc answers on the move, without stopping. The hero comes back in front of it first:
    # where step 6 left him a wall or a floor of the tower is between them (15 m straight, 67 m round by
    # voice), and a name called out to one who does not hear it goes to nobody (v30)
    log.info("given: дано: %s продолжает идти, отвечая герою", npc)
    stand_in.choices["posture"] = "keep_working"
    await link.debug("teleport", near=npc, distance=800)
    back = await _until(lambda: npc in talk.people and talk.people[npc].earshot <= 1000, 5)
    await link.npc_act(npc, "go_to_npc")  # walks to the hero
    moving = await _until(lambda: npc in talk.people and talk.people[npc].moving, 10)
    e = talk.people.get(npc)
    ear = f"heard {e.earshot / 100:.0f} m, {e.distance / 100:.0f} m straight" if e else "not around"
    off.given(
        "дано: реплика Ксардаса на ходу", who=npc, when="Ксардас, ты куда?", line="Иду я, иду.",
    )
    t0 = time.monotonic()
    await link.debug("type", text="Ксардас, ты куда?")
    ok = await _until(lambda: bool(lines_of(npc, t0)), 20)
    still = npc in talk.people and talk.people[npc].moving
    results["answer_on_the_move"] = (
        f"{'done' if back and moving and ok and still and npc not in talk.held else 'failed'} "
        f"({heard()}; {ear}; walking {moving}, still walking at its line {still}, body: "
        f"{talk.partner.posture if talk.partner else '-'})"
    )

    for name, outcome in results.items():
        log.info("%-24s %s", name, outcome)
    return results


async def m6_knows(
    link: GameLink,
    dialogue: DialogueManager,
    talk: TalkDesk,
    knowledge: Knowledge,
    npc: str = "NONE_100_XARDAS",
    farmer: str = LOBART,
) -> dict[str, str]:
    """M6 on the game: what an npc knows comes from the scripts' dialogs, as far as the story has got.
    Xardas in chapter 1 knows his talk of chapters 1-2 and nothing of chapter 3. A dialog of his played from
    the menu becomes one the hero has heard. At chapter 3 his talk of chapter 3 opens. Lobart, the hero put
    next to him, knows his field work and what the people around the city say. The knowledge is in the
    same situation the model would receive, and recall gives a topic in full without calling a model."""
    results: dict[str, str] = {}

    def check(name: str, ok: bool, detail: object = "") -> None:
        results[name] = f"{'done' if ok else 'failed'}{f' ({detail})' if detail != '' else ''}"

    def ids(topics: Sequence[Topic]) -> set[str]:
        return {t.node.id for t in topics}

    await link.wait_world()
    if not await _until(lambda: npc in talk.people, 20):
        return _logged({"roster": f"failed ({npc} is not around the hero)"})

    # 1. chapter 1: his talk of chapters 1-2 (the Eye, the city), none of chapter 3
    await knowledge.prepare(npc)
    view = knowledge.views[npc]
    known = ids(view.told) | ids(view.open)
    later = sorted(known & XARDAS_CH3)
    check(
        "chapter_1",
        view.state.chapter == 1 and "DIA_XARDAS_ARTEFAKT" in known and not later,
        f"chapter {view.state.chapter}; heard {sorted(ids(view.told))}; open {len(view.open)}; later {later}",
    )

    # 2. a dialog of his played from the menu: the hero has heard it
    offered = await link.offered_dialogs(npc)
    pick = next((t.node.id for t in view.open if t.sure and t.node.id in offered), None)
    if pick is None:
        check("heard_in_menu", False, f"nothing open is offered: {' '.join(offered)}")
    else:
        await link.choose_dialog(npc, pick)

        async def heard() -> set[str]:
            await knowledge.prepare(npc)
            return ids(knowledge.views[npc].told)

        ok = await _until_async(heard, lambda told: pick in told, 30)
        check("heard_in_menu", ok, pick)
        await asyncio.sleep(3)  # the dialog's lines

    # 3. the turn's situation and recall, without asking a model to respond
    text = await dialogue.situation(npc, "Ксардас")
    result = knowledge.recall(npc, "Глаз Инноса") or ""
    check(
        "in_the_turn",
        "What you know (chapter 1" in text and "You know:" in result and "Глаз Инноса" in result,
        f"{len(text)} chars known, recall {len(result)} chars: {result[:120]!r}",
    )

    # 4. chapter 3: his chapter 3 talk opens, that of chapters 1-2 closes (what the hero heard stays)
    await link.story_effect(npc, [{"do": "set", "var": "KAPITEL", "value": 3}])
    await knowledge.prepare(npc)
    ch3 = knowledge.views[npc]
    opened = sorted(ids(ch3.open) & XARDAS_CH3)
    check(
        "chapter_3",
        ch3.state.chapter == 3
        and "DIA_XARDAS_BACKFROMOW" in opened
        and "DIA_XARDAS_WEAPON" not in ids(ch3.open),
        f"open now {opened}",
    )
    await link.story_effect(npc, [{"do": "set", "var": "KAPITEL", "value": 1}])

    # 5. Lobart on his farm: his work and what farmers say
    await link.debug("teleport", near=farmer, distance=300)
    if not await _until(lambda: farmer in talk.people and talk.people[farmer].distance < 800, 20):
        check("farmer", False, f"{farmer} is not around the hero")
        return _logged(results)
    text = await dialogue.situation(farmer, "Лобарт")
    check(
        "farmer",
        "Your role: local resident." in text and "«Я ищу работу.»" in text and "Local rumors" in text,
        f"{len(text)} chars known",
    )
    log.info("what %s knows:\n%s", farmer, text)
    return _logged(results)


# chapter 3 dialogs of Xardas's (KAPITEL == 3 in their conditions, or waiting for one that has it)
XARDAS_CH3 = {
    "DIA_XARDAS_BACKFROMOW",
    "DIA_XARDAS_DMTSINDDA",
    "DIA_XARDAS_INNOSEYEBROKEN",
    "DIA_XARDAS_RITUALREQUEST",
    "DIA_XARDAS_BINGESPANNT",
    "DIA_XARDAS_WASNUN",
    "DIA_XARDAS_PYROWILLNICHT",
    "DIA_XARDAS_BEREIT",
    "DIA_XARDAS_WARUMNICHTJETZT",
}
