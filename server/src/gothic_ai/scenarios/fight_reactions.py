"""Live-body regressions for Cavalorn's fights reported on 2026-10-18.

The default decisions are explicit givens. DECIDER_URL can replace the
decision fixture. All perceptions, native cries, weapon animations, strikes and damage come
from the game; an accepted fight command alone never passes a combat check.
"""

from __future__ import annotations

import asyncio
import logging
import math
import time
from collections.abc import Awaitable, Callable
from typing import Any

from ..brain import GameApplier, NpcPlanner
from ..brain.planner import PlannerConfig
from ..dialogue import DialogueManager
from ..game import GameError, GameLink
from ..incidents import IncidentDesk
from ..protocol import DebugCmd, ThreatControlCmd
from ..talk import TalkDesk
from .common import FixedDecider, SharedBodyWatch, _until, model_off
from .fight_reactions_arena import ARENA as ARENA
from .fight_reactions_arena import BANDITS as BANDITS
from .fight_reactions_arena import CAVALORN as CAVALORN
from .fight_reactions_arena import IDLE as IDLE
from .fight_reactions_arena import PARKING as PARKING
from .fight_reactions_arena import ReactionSession as ReactionSession
from .fight_reactions_bandits import run_bandit_case
from .fight_reactions_trace import CombatTrace as CombatTrace
from .fight_reactions_trace import combat_shouts as combat_shouts
from .fight_reactions_trace import obstacles_clear as obstacles_clear
from .fight_reactions_trace import stopped_companion_hit as stopped_companion_hit
from .fight_reactions_trace import suppress_companion_defense as suppress_companion_defense
from .fight_reactions_trace import wait_hit_geometry as wait_hit_geometry

SCENARIOS = {
    "fight_reactions_wolf": ("GIVEN", {"save": False, "timeout": 180, "exclusive": True}),
    "fight_reactions_sight": ("OFF", {"save": False, "timeout": 180, "exclusive": True}),
    "fight_reactions_bandits": ("GIVEN", {"save": False, "timeout": 300, "exclusive": True}),
    "fight_reactions_flee": ("GIVEN", {"save": False, "timeout": 180, "exclusive": True}),
}

log = logging.getLogger(__name__)


def _install_silent_combat(dialogue: DialogueManager) -> Any:
    event_turn = dialogue.event_turn

    def silent_combat(npc: str, cue: str, *args: Any, **kwargs: Any) -> asyncio.Task[None] | None:
        turn = event_turn(npc, cue, *args, **kwargs)
        if turn is not None and npc in {CAVALORN, *BANDITS}:
            reason = next((text for text in (
                "нападает на тебя", "нападает на героя", "нападает на:", "убил:",
                "напал на тебя", "враждебен и бежит на тебя с обнажённым оружием",
                "рядом драка:", "идёт на тебя", "расправился с монстром",
            ) if text in cue), None)
            if reason is not None:
                model_off(dialogue).silent(
                    f"дано: {npc} молчит ({cue})", who=npc, when=reason,
                )
        return turn

    dialogue.event_turn = silent_combat  # type: ignore[method-assign]
    return event_turn


def _init_planner(
    link: GameLink,
    incidents: IncidentDesk,
    planner: NpcPlanner | None,
    case: str,
    native_body: Callable[[str], Awaitable[bool]] | None,
) -> tuple[NpcPlanner, asyncio.Task[None] | None]:
    runner: asyncio.Task[None] | None = None
    if planner is None:
        for bandit in BANDITS:
            log.info(
                "дано: %s %s; escalation=3.6", bandit,
                "flees Cavalorn" if case == "flee" else "fights Cavalorn",
            )
        planner = NpcPlanner(
            FixedDecider(
                {"react": ("flee", "continue") if case == "flee" else ("fight", "continue")},
                {"escalate": 3.6},
                npcs=BANDITS,
            ),
            GameApplier(link, native_body=native_body),
            config=PlannerConfig(ask_attitude=False),
        )
        link.listeners.append(planner.on_message)
        incidents.follow(planner)
        runner = asyncio.create_task(planner.run())
    return planner, runner


def _open_session(
    link: GameLink,
    dialogue: DialogueManager,
    talk: TalkDesk,
    incidents: IncidentDesk,
    planner: NpcPlanner | None,
    case: str,
    log_dir: str,
    native_body: Callable[[str], Awaitable[bool]] | None,
) -> ReactionSession:
    event_turn = _install_silent_combat(dialogue) if case != "sight" else dialogue.event_turn
    planner, runner = _init_planner(link, incidents, planner, case, native_body)
    old_traits = planner.builder.traits
    traits = dict(old_traits)
    for bandit in BANDITS:
        traits[bandit] = (
            "A terrified, cowardly bandit, outmatched by Cavalorn. Runs from armed attackers."
            if case == "flee"
            else "A bold, hardened bandit. Defends himself against armed attackers."
        )
    planner.builder.traits = traits
    old_allow = planner.allow
    trace = CombatTrace({})
    link.listeners.append(trace.message)
    link.raw_body_listeners.append(trace.body)
    session = ReactionSession(
        link=link,
        dialogue=dialogue,
        talk=talk,
        incidents=incidents,
        planner=planner,
        case=case,
        log_dir=log_dir,
        trace=trace,
        body_watch=SharedBodyWatch(link, "fight_reactions setup"),
        old_traits=old_traits,
        old_allow=old_allow,
        runner=runner,
        event_turn=event_turn,
        orig_send=link.send,
    )
    # A live model may greet the teleported hero and replace start_activity while we arrange
    # the actors. Restore its ordinary authority before any measured threat is introduced.
    planner.allow = session.setup_allow
    link.send = session.record_command  # type: ignore[method-assign]
    return session


async def _cleanup_session(session: ReactionSession) -> None:
    link = session.link
    session.dialogue.event_turn = session.event_turn  # type: ignore[method-assign]
    try:
        for npc in session.parked:
            await link.detach(npc)
        link.send = session.orig_send  # type: ignore[method-assign]
        link.listeners.remove(session.trace.message)
        link.raw_body_listeners.remove(session.trace.body)
        await session.body_watch.watch([])
    finally:
        session.body_watch.close()
    session.planner.builder.traits = session.old_traits
    session.planner.allow = session.old_allow
    if session.runner is not None:
        await link.send(ThreatControlCmd(hold=False))
        session.runner.cancel()
        await asyncio.gather(session.runner, return_exceptions=True)
        link.listeners.remove(session.planner.on_message)


async def _find_wolf_point(link: GameLink, anchor: tuple[float, float, float]) -> dict[str, Any]:
    points = [
        p for p in await link.waypoints()
        if p["name"].startswith("NW_FARM1_") and not p["fp"]
        and abs(p["y"] - anchor[1]) < 500
    ]

    def position(p: dict[str, Any]) -> tuple[float, float, float]:
        return p["x"], p["y"], p["z"]

    candidates = [p for p in points if 1700 <= math.dist(anchor, position(p)) <= 2400]
    if not candidates:
        raise GameError(
            f"fight_reactions setup: no authored wolf point 17–24 m away; points={points}"
        )
    return min(candidates, key=lambda p: abs(math.dist(anchor, position(p)) - 1800))


async def _find_sight_lane(link: GameLink, monster: str) -> tuple[float, float, float]:
    creature_pos = (await link.snapshot(monster, fresh=True)).npc.pos
    lane = None
    # Choose an open 30 m line using an independent, unrestricted collision ray.
    # Move only the viewer around the creature: nobody approaches within aggro range.
    for step in range(8):
        angle = math.pi + step * math.pi / 4
        dx, dz = math.cos(angle), math.sin(angle)
        at = [creature_pos[0] + 3000 * dx, creature_pos[1], creature_pos[2] + 3000 * dz]
        await link.debug("player_goto", pos=at)
        await link.debug("npc_goto", npc=CAVALORN, to="PC_HERO", distance=0, face=monster)
        await link.debug("player_goto", pos=[at[0] + 900 * dx, at[1], at[2] + 900 * dz])
        response = await link._request(
            DebugCmd(req=link._next_id("r"), cmd="npc_los", npc=CAVALORN, to=monster),
            5,
        )
        ray = response.value or {}
        log.info("fight_reactions sight lane=%d origin=%s native_ray=%s", step, at, ray)
        if 2850 <= ray.get("distance_cm", 0) <= 3250 and (
            ray.get("center_clear") or ray.get("head_clear")
        ):
            lane = (await link.snapshot(CAVALORN, fresh=True)).npc.pos
            break
    if lane is None:
        raise GameError("fight_reactions setup: no independently verified clear 30 m sight line")
    return lane


async def _spawn_creature_and_watch(session: ReactionSession, monster: str, kind: str) -> Any:
    link = session.link
    trace = session.trace
    # Neither the hero nor Cavalorn overlaps the creature during preparation.
    if session.case == "wolf":
        wolf_point = await _find_wolf_point(link, session.anchor)
        log.info("fight_reactions authored wolf=%s", wolf_point)
        await link.debug("player_goto", waypoint=PARKING)
    else:
        await link.debug("player_goto", pos=session.point(300))
    await link.debug("npc_goto", npc=CAVALORN, waypoint=ARENA, face="PC_HERO")
    if session.case == "wolf":
        await link.own_npc(monster, like=kind, waypoint=wolf_point["name"])
        await link.attach(monster)
        session.parked.add(monster)
    else:
        await link.own_npc(monster, like=kind, distance=5000)
        await link.debug("npc_goto", npc=monster, to=CAVALORN, distance=3000)
    if session.case == "sight":
        session.anchor = await _find_sight_lane(link, monster)
        await link.debug("player_goto", pos=session.point(-900))
    if not await session.talk.hold(CAVALORN, "follow"):
        raise GameError("fight_reactions setup: cannot hold companion")
    await link.act(CAVALORN, "stop")
    before_turn = await link.snapshot(CAVALORN, fresh=True)
    turned = await link.act(CAVALORN, "turn_to", npc=monster)
    if turned.status != "done":
        raise GameError(f"fight_reactions setup: face monster {turned.status}: {turned.detail}")
    # Marked party members get the companion sight range in the bridge.
    await link.story_effect(CAVALORN, [{"do": "party", "value": 1}])
    symbols = await link.story_eval(CAVALORN, [["sym", n] for n in (CAVALORN, monster, "PC_HERO")])
    trace.symbols = dict(zip(symbols, (CAVALORN, monster, "PLAYER"), strict=True))
    await session.body_watch.watch([CAVALORN, monster, "PLAYER"])
    if not await _until(lambda: all(n in trace.positions for n in (CAVALORN, monster, "PLAYER")), 5):
        raise GameError("fight_reactions setup: missing body observations")
    if session.case == "wolf":
        await session.grounded(monster, "wolf_spawn", trace.hp[monster], 1600, 2600)
        await session.ready_companion_sword()
    return before_turn


async def _run_sight_case(session: ReactionSession, monster: str, before_turn: Any) -> None:
    link = session.link
    await session.finish_preparation()
    companion = await link.snapshot(CAVALORN, fresh=True)
    creature = await link.snapshot(monster, fresh=True)
    party, senses, guild, hostile, to_companion, to_hero, native_los = await link.story_eval(
        CAVALORN,
        [
            ["field", ["inst", CAVALORN], "AIVAR", 15],
            ["field", ["inst", CAVALORN], "SENSES_RANGE"],
            ["field", ["inst", monster], "GUILD"],
            ["var", "ATT_HOSTILE"],
            ["call", "NPC_GETATTITUDE", ["inst", monster], ["inst", CAVALORN]],
            ["call", "NPC_GETATTITUDE", ["inst", monster], ["inst", "PC_HERO"]],
            ["call", "NPC_CANSEENPCFREELOS", ["inst", CAVALORN], ["inst", monster]],
        ],
    )
    dx = creature.npc.pos[0] - companion.npc.pos[0]
    dz = creature.npc.pos[2] - companion.npc.pos[2]
    yaw = math.radians(companion.npc.rot)
    facing = (dx * math.cos(yaw) + dz * math.sin(yaw)) / max(1, math.hypot(dx, dz))
    log.info(
        "fight_reactions sight setup companion_pos=%s rot_before_turn=%.1f rot=%.1f "
        "monster_pos=%s facing_cos=%.3f party=%s senses=%s monster_guild=%s "
        "att_to_companion=%s att_to_hero=%s hostile=%s native_los_at_range=%s",
        companion.npc.pos,
        before_turn.npc.rot,
        companion.npc.rot,
        creature.npc.pos,
        facing,
        party,
        senses,
        guild,
        to_companion,
        to_hero,
        hostile,
        native_los,
    )
    if party != 1 or guild < 16 or hostile not in (to_companion, to_hero) or facing < 0.866:
        raise GameError(
            "fight_reactions setup: sight requires party, hostile monster and facing it"
        )
    views = await link.npc_view([CAVALORN])
    log.info("fight_reactions sight view=%s", [v.model_dump() for v in views])
    seen = next((o for v in views for o in v.sees if o.id.upper() == monster), None)
    distance = session.trace.distance(CAVALORN, monster)
    session.check(
        "bloodfly_30m",
        seen is not None and distance is not None and 2850 <= distance <= 3250,
        f"visible={seen is not None}, actual_cm={distance}, "
        f"seen_cm={seen.distance if seen else None}",
    )


async def _run_wolf_case(session: ReactionSession, monster: str) -> None:
    link = session.link
    trace = session.trace
    start_hp = trace.hp.get("PLAYER")
    assert start_hp is not None
    origin = trace.positions[monster]
    if (distance := trace.distance(monster, "PLAYER")) is None or distance <= 1500:
        raise GameError(
            f"fight_reactions setup: wolf already within hero aggro range: {distance}"
        )
    guild, native_attack = await link.story_eval(
        monster,
        [
            ["field", ["inst", "SELF"], "GUILD"],
            ["call", "NPC_ISINSTATE", ["inst", "SELF"], ["sym", "ZS_MM_ATTACK"]],
        ],
    )
    log.info(
        "fight_reactions wolf pre-hunt guild=%s native_attack=%s beasts=%s body=%s",
        guild,
        native_attack,
        trace.wolves,
        trace.latest.get(monster),
    )
    if guild != 27:
        raise GameError(f"fight_reactions setup: wolf has unexpected guild {guild}")
    trace.targets_seen[monster] = set()
    await session.finish_preparation()
    # Only now bring the passive hero into native hunting range: observations,
    # initial HP and the companion's ready sword precede any possible attack.
    wolf_pos, companion_pos = trace.positions[monster], trace.positions[CAVALORN]
    toward = (companion_pos[0] - wolf_pos[0], companion_pos[2] - wolf_pos[2])
    length = math.hypot(*toward)
    hero_at = [
        wolf_pos[0] + 1350 * toward[0] / length,
        companion_pos[1],
        wolf_pos[2] + 1350 * toward[1] / length,
    ]
    await link.debug("player_goto", pos=hero_at)
    await session.grounded("PLAYER", "hero_hunt_position", start_hp, 200, 1400)
    hero_snapshot = await link.snapshot(monster, fresh=True)
    response = await link._request(
        DebugCmd(req=link._next_id("r"), cmd="npc_los", npc=CAVALORN, to=monster), 5,
    )
    ray = response.value or {}
    hero_cm = (
        math.dist(hero_snapshot.npc.pos, hero_snapshot.player.pos)
        if hero_snapshot.player is not None else 0
    )
    origin = hero_snapshot.npc.pos
    hero_xz_cm = (
        math.dist(origin[::2], hero_snapshot.player.pos[::2])
        if hero_snapshot.player is not None else 0
    )
    log.info(
        "fight_reactions wolf ready hero_cm=%s hero_xz_cm=%s native_ray=%s body=%s",
        hero_cm, hero_xz_cm, ray, trace.latest[monster],
    )
    if not 1200 <= hero_cm <= 1500 or not (ray.get("center_clear") or ray.get("head_clear")):
        raise GameError(
            "fight_reactions setup: wolf hunt requires clear sight and hero 12–15 m away"
        )
    await link.detach(monster)
    session.parked.remove(monster)
    # Install the game's monster attack, with OTHER and target both the hero.
    # Owned instances need not be advertised by the optional wolf voice desk.
    await session.setup_program(
        monster,
        "HUNT",
        [
            ["call", "NPC_CLEARAIQUEUE", ["inst", "SELF"]],
            ["call", "NPC_SETTARGET", ["inst", "SELF"], ["inst", "OTHER"]],
            [
                "call", "AI_STARTSTATE", ["inst", "SELF"],
                ["sym", "ZS_MM_ATTACK"], ["int", 0], ["str", ""],
            ],
        ],
    )
    hunting = False
    until = time.monotonic() + 5
    while time.monotonic() < until:
        native_attack = (await link.story_eval(
            monster,
            [["call", "NPC_ISINSTATE", ["inst", "SELF"], ["sym", "ZS_MM_ATTACK"]]],
        ))[0]
        hunting = (
            bool(native_attack)
            and trace.entities.get("PLAYER") in trace.targets_seen.get(monster, set())
            and math.dist(origin[::2], trace.positions.get(monster, origin)[::2]) >= 100
            and (current_xz := trace.horizontal_distance(monster, "PLAYER")) is not None
            and current_xz < hero_xz_cm - 75
            and (velocity := trace.latest[monster]["linear_velocity_cm_s"]) is not None
            and abs(velocity[1]) < 300
        )
        if hunting:
            break
        await asyncio.sleep(0.1)
    wolf_snapshot = await link.snapshot(monster, fresh=True)
    log.info(
        "fight_reactions wolf setup hunting=%s native_attack=%s beasts=%s "
        "target=%s hero_entity=%s "
        "wolf_pos=%s origin=%s hero_cm=%s view=%s",
        hunting,
        native_attack,
        trace.wolves,
        trace.target.get(monster),
        trace.entities.get("PLAYER"),
        trace.positions.get(monster),
        origin,
        trace.distance(monster, "PLAYER"),
        [v.model_dump() for v in await link.npc_view([CAVALORN])],
    )
    if not hunting:
        raise GameError(
            f"fight_reactions setup: wolf did not hunt hero; snapshot={wolf_snapshot}"
        )
    await _until(lambda: trace.first_received_contact(monster) is not None, 20)
    # Wait through the encounter, so an early command cannot hide a late bite.
    await _until(lambda: trace.hp.get(monster, 1) <= 0 or bool(trace.damage.get("PLAYER")), 25)
    first_companion = next(iter(trace.strikes.get(CAVALORN, [])), None)
    first_wolf = next(iter(trace.strikes.get(monster, [])), None)
    first_hero_bite = trace.strike_after(monster, "PLAYER", 0)
    first_companion_bite = trace.strike_after(monster, CAVALORN, 0)
    # The hero is passive and Cavalorn is the wolf's sole attacker. A victim's
    # native receive event survives a target clear/retarget in that same tick.
    first_companion_contact = trace.first_received_contact(monster)
    companion_applied = trace.first_contact(CAVALORN, monster)
    first_wolf_contact = trace.first_contact(monster, "PLAYER")
    first_hero_contact = trace.first_received_contact("PLAYER")
    hero_damage = trace.damage.get("PLAYER", [])
    session.check(
        "intercepts_before_bite",
        first_companion_contact is not None
        and (first_hero_contact is None or first_companion_contact < first_hero_contact)
        and bool(trace.damage.get(monster))
        and not hero_damage
        and not trace.strikes.get("PLAYER"),
        f"first_companion_contact_game_ms={first_companion_contact}, "
        f"first_hero_received_contact_game_ms={first_hero_contact}, "
        f"companion_applied_observed_target_game_ms={companion_applied}, "
        f"wolf_applied_observed_hero_game_ms={first_wolf_contact}, "
        f"first_companion_game_ms={first_companion}, first_wolf_game_ms={first_wolf}, "
        f"first_wolf_to_hero_game_ms={first_hero_bite}, "
        f"first_wolf_to_companion_game_ms={first_companion_bite}, "
        f"wolf_strike_targets={trace.strike_targets.get(monster)}, "
        f"hero_hp={start_hp}->{trace.hp.get('PLAYER')}, wolf_hp={trace.hp.get(monster)}",
    )


async def _run_creature_case(session: ReactionSession) -> None:
    monster = f"DIR_NPC_FIGHT_{session.case.upper()}"
    kind = "WOLF" if session.case == "wolf" else "BLOODFLY"
    before_turn = await _spawn_creature_and_watch(session, monster, kind)
    if session.case == "sight":
        await _run_sight_case(session, monster, before_turn)
    else:
        await _run_wolf_case(session, monster)


async def fight_reactions(
    link: GameLink,
    dialogue: DialogueManager,
    talk: TalkDesk,
    incidents: IncidentDesk,
    planner: NpcPlanner | None,
    case: str,
    log_dir: str,
    *,
    native_body: Callable[[str], Awaitable[bool]] | None = None,
) -> dict[str, str]:
    """wolf: intercept before its bite; sight: bloodfly at 30 m; bandits: two armed responses;
    flee: a coward runs from Cavalorn, while the unarmed hero stands still.
    """
    await link.wait_world()
    session = _open_session(link, dialogue, talk, incidents, planner, case, log_dir, native_body)
    try:
        await link.send(ThreatControlCmd(hold=True))
        await session.prepare_arena_base()
        if case in {"wolf", "sight"}:
            await _run_creature_case(session)
        else:
            await run_bandit_case(session)
    finally:
        await _cleanup_session(session)
    return session.results
