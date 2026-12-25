"""Dispatch e2e scenarios using the running server's services."""

from __future__ import annotations

import argparse
import asyncio
import logging
import os
from collections.abc import Awaitable, Callable
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .. import places, scenarios
from ..bodypilot import BodyPilot
from ..game import GameLink
from ..journal import Journal
from ..llm import LLMBackend
from ..llm.off import OffBackend
from ..trace import TraceWriter
from . import occasions as scenario_occasions
from . import questlog as scenario_questlog
from . import showrunner as scenario_showrunner
from . import vanilla_line as scenario_vanilla_line
from .crime_director import crime_director as crime_director_scenario
from .crime_law import crime_law as crime_law_scenario
from .crime_talk import crime_talk as crime_talk_scenario
from .crimes import crimes as crimes_scenario

if TYPE_CHECKING:
    from ..session import ServerState

log = logging.getLogger("gothic_ai")


@dataclass
class ScenarioContext:
    args: argparse.Namespace
    state: ServerState
    place_book: places.PlaceBook | None
    journal: Journal
    trace: TraceWriter | None
    llm: LLMBackend
    done: asyncio.Event
    native_combat_available: Callable[[GameLink, BodyPilot | None, str], Awaitable[bool]]


ScenarioHandler = Callable[[ScenarioContext, GameLink, BodyPilot | None], Awaitable[int | None]]


def _evaluate_checks(
    name: str,
    results: dict[str, str],
    *,
    expected_prefixes: dict[str, str] | None = None,
) -> int:
    prefixes = expected_prefixes or {}
    bad = {k: v for k, v in results.items() if not v.startswith(prefixes.get(k, "done"))}
    log.info("scenario %s: %d checks, %d failed", name, len(results), len(bad))
    return 1 if bad else 0


def _trace_parent(ctx: ScenarioContext) -> str:
    assert ctx.args.trace_dir is not None
    return str(Path(ctx.args.trace_dir).parent)


def _optional_trace_parent(ctx: ScenarioContext) -> str | None:
    return str(Path(ctx.args.trace_dir).parent) if ctx.args.trace_dir else None


def _memory_parent(ctx: ScenarioContext) -> Path:
    return Path(ctx.args.memory_db).parent


# --- Core smoke, milestones, voice, and neural-body scenarios ---


async def _run_memprobe(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    where = Path(os.environ.get("LOG_DIR") or Path(ctx.args.trace_dir).parent)
    assert ctx.state.bodies is not None
    results = await scenarios.memprobe_scenario(
        link,
        bodies=ctx.state.bodies,
        log_dir=where,
        body_enabled=bodypilot is not None or bool(ctx.args.body_url),
    )
    return _evaluate_checks("memprobe", results)


async def _run_load_rewind(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    return _evaluate_checks("load_rewind", await scenarios.load_rewind(link))


async def _run_neural_soak(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    results = await scenarios.neural_soak_scenario(
        link, ctx.state.dialogue, bodypilot, log_dir=_memory_parent(ctx)
    )
    return _evaluate_checks("neural-soak", results)


async def _run_neural_still(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    results = await scenarios.neural_still_scenario(link, bodypilot, _memory_parent(ctx))
    return _evaluate_checks("neural-still", results)


async def _run_neural_talk(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    results = await scenarios.neural_talk_scenario(link, ctx.state.dialogue, bodypilot)
    return _evaluate_checks("neural-talk", results)


async def _run_neural_body(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    runners = {
        "neural": scenarios.neural_scenario,
        "neural-companion": scenarios.neural_companion_scenario,
        "neural-group": scenarios.neural_group_scenario,
        "neural-load": scenarios.neural_load_scenario,
    }
    results = await runners[ctx.args.scenario](link, bodypilot)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_m0(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    steps = await scenarios.m0_smoke(link, ctx.args.npc)
    failed = [s for s in steps if s.result.status in ("failed", "timeout")]
    log.info("scenario m0: %d steps, %d failed", len(steps), len(failed))
    return 1 if failed else 0


async def _run_m1(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> None:
    lines = await scenarios.m1_chat(link, ctx.state.dialogue, ctx.args.npc)
    log.info("scenario m1: line_delivery: done (%d lines)", len(lines))


async def _run_m2(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    results = await scenarios.m2_actions(link, ctx.state.dialogue, ctx.args.npc)
    return _evaluate_checks("m2", results)


async def _run_websocket(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue
    results = await scenarios.websocket(link, ctx.state.dialogue)
    return _evaluate_checks("websocket", results)


async def _run_m3(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    results = await scenarios.m3_memory_voice(link, ctx.state.dialogue, ctx.state.voice, ctx.args.npc)
    return _evaluate_checks("m3", results)


async def _run_m4(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    results = await scenarios.m4_planner_bridge(link, ctx.args.npc, ctx.state.brain)
    return _evaluate_checks(
        "m4",
        results,
        expected_prefixes={"unknown_npc": "rejected", "attached_soft_act": "rejected"},
    )


async def _run_m5(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    results = await scenarios.m5_turn_loop(link, ctx.state.dialogue, ctx.args.npc)
    return _evaluate_checks("m5", results)


async def _run_m5b(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    results = await scenarios.m5b_bridge(link, ctx.args.npc)
    return _evaluate_checks("m5b", results)


async def _run_m5c(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    results = await scenarios.m5c_free_npc(link, ctx.state.dialogue, ctx.args.npc)
    return _evaluate_checks("m5c", results)


async def _run_m5e(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    results = await scenarios.m5e_talk(link, state.dialogue, state.talk, state.voice, ctx.args.npc)
    return _evaluate_checks("m5e", results)


async def _run_svm_lines(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    results = await scenarios.svm_lines(link, ctx.state.dialogue, log_dir=_memory_parent(ctx))
    return _evaluate_checks("svm_lines", results)


async def _run_tts(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    results = await scenarios.tts_lines(link, ctx.state.dialogue, ctx.args.npc)
    return _evaluate_checks("tts", results)


# --- Combat, parley, mercy, beasts, and fight reactions ---


async def _run_bandit_hold(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    return _evaluate_checks("bandit_hold", await scenarios.bandit_hold(link, ctx.state.dialogue))


async def _run_bandit_parley(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.parley is not None and state.deals is not None and state.talk is not None
    runners = {
        "road_bandits": scenarios.road_bandits,
        "bandit_parley": scenarios.bandit_parley,
    }
    results = await runners[ctx.args.scenario](
        link, state.dialogue, state.talk, state.deals, state.parley
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_bandit_bounty(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.bounty is not None and state.deals is not None and state.talk is not None
    assert state.guide is not None
    results = await scenarios.bandit_bounty(
        link, state.dialogue, state.talk, state.deals, state.bounty, state.guide
    )
    return _evaluate_checks("bandit_bounty", results)


async def _run_rescue(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    killer = "hero" if ctx.args.scenario == "rescue" else "npc"
    results = await scenarios.rescue(
        link, planner=ctx.state.brain, killer=killer, dialogue=ctx.state.dialogue
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_combat_barks(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.combat_barks is not None
    results = await scenarios.combat_barks(link, state.dialogue, state.combat_barks)
    return _evaluate_checks("combat_barks", results)


async def _run_mercy(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.mercy is not None and state.talk is not None
    scenario = getattr(scenarios, ctx.args.scenario)
    results = await scenario(link, state.dialogue, state.talk, state.mercy)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_orders(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    results = await scenarios.orders_scenario(link, state.dialogue, state.talk, ctx.args.npc)
    return _evaluate_checks("orders", results)


async def _run_fight_reactions(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.incidents is not None
    results = await scenarios.fight_reactions(
        link,
        state.dialogue,
        state.talk,
        state.incidents,
        state.brain,
        ctx.args.scenario.removeprefix("fight_reactions_"),
        str(_memory_parent(ctx)),
        native_body=lambda npc: ctx.native_combat_available(link, bodypilot, npc),
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_wolf(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.talk is not None and state.beasts is not None
    scenario = scenarios.wolf_scenario if ctx.args.scenario == "wolf" else scenarios.wolf_load_scenario
    results = await scenario(link, state.talk, state.beasts)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_companion(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.parley is not None
    results = await scenarios.companion_scenario(
        link, state.dialogue, state.talk, parley=state.parley, perception=state.perception
    )
    return _evaluate_checks("companion", results)


async def _run_calm(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.parley is not None
    results = await scenarios.calm_scenario(link, state.dialogue, state.talk, parley=state.parley)
    return _evaluate_checks("calm", results)


# --- Perception, sightings, movement, and conversation ---


async def _run_walk(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    scenario = scenarios.check_walk if ctx.args.scenario == "check_walk" else scenarios.follow_back
    results = await scenario(link, ctx.state.dialogue)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_ground(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.perception is not None
    results = await scenarios.ground_scenario(link, state.dialogue, state.talk, state.perception)
    return _evaluate_checks("ground", results)


async def _run_knows(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.whereabouts is not None
    assert state.knowledge is not None and state.lore is not None
    results = await scenarios.knows_scenario(
        link, state.dialogue, state.talk, state.knowledge, state.lore, state.whereabouts
    )
    return _evaluate_checks("knows", results)


async def _run_cave(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.whereabouts is not None
    results = await scenarios.cave_scenario(link, state.dialogue, state.talk, state.whereabouts)
    return _evaluate_checks("cave", results)


async def _run_hearing(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.talk is not None
    return _evaluate_checks("hearing", await scenarios.hearing_scenario(link, ctx.state.talk))


async def _run_group(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    return _evaluate_checks("group", await scenarios.group_scenario(link, state.dialogue, state.talk))


async def _run_interject(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    results = await scenarios.interject_scenario(link, state.dialogue, state.talk, state.interject)
    return _evaluate_checks("interject", results)


async def _run_remembers(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    assert state.sightings is not None and state.perception is not None
    results = await scenarios.remembers_scenario(
        link, state.dialogue, state.talk, state.sightings, state.perception
    )
    return _evaluate_checks("remembers", results)


async def _run_m6(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, knowledge = state.dialogue, state.talk, state.knowledge
    assert dialogue is not None and talk is not None and knowledge is not None
    results = await scenarios.m6_knows(link, dialogue, talk, knowledge, ctx.args.npc)
    return _evaluate_checks("m6", results)


async def _run_see(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, perception, rumors = (
        state.dialogue, state.talk, state.perception, state.rumors,
    )
    assert dialogue is not None and talk is not None and perception is not None and rumors is not None
    results = await scenarios.see_perception(link, dialogue, talk, perception, rumors, ctx.args.npc)
    return _evaluate_checks("see", results)


async def _run_seen(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, sightings = state.dialogue, state.talk, state.sightings
    assert dialogue is not None and talk is not None and sightings is not None
    results = await scenarios.seen_memory(link, dialogue, talk, sightings)
    return _evaluate_checks("seen", results)


async def _run_trace_or_broken(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, sightings = state.dialogue, state.talk, state.sightings
    assert dialogue is not None and talk is not None and sightings is not None
    where = _trace_parent(ctx)
    from ..scenarios.broken import broken_memory

    runner = broken_memory if ctx.args.scenario == "broken" else scenarios.trace_memory
    results = await runner(link, dialogue, talk, sightings, where)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_witness(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, sightings = state.dialogue, state.talk, state.sightings
    assert dialogue is not None and talk is not None and sightings is not None
    assert state.witnesses is not None
    results = await scenarios.witness_check(link, dialogue, talk, sightings, state.witnesses)
    return _evaluate_checks("witness", results)


async def _run_places(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    # not a check: the world's points and people for the book of places (places.py)
    await link.wait_world()
    where = Path(ctx.args.trace_dir).parent if ctx.args.trace_dir else Path(".")
    data = await places.dump(link, where / "world_points.json")
    log.info("places: %d points, %d people -> %s", len(data["points"]), len(data["people"]), where)
    return 0


async def _run_wrath(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, wrath = state.dialogue, state.talk, state.wrath
    assert dialogue is not None and talk is not None and wrath is not None
    results = await scenarios.xardas_wrath(link, dialogue, talk, wrath, ctx.args.npc)
    return _evaluate_checks("wrath", results)


async def _run_lie(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, quests = state.dialogue, state.talk, state.quests
    assert dialogue is not None and talk is not None and quests is not None
    results = await scenarios.lie_found_out(
        link, dialogue, talk, quests, ctx.args.npc, chronicler=state.feats,
    )
    return _evaluate_checks("lie", results)


# --- Crimes, law, traces, and witness cover ---


async def _run_crimes(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.crimes is not None
    return _evaluate_checks("crimes", await crimes_scenario(link, ctx.state.crimes))


async def _run_crime_ally(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.crimes is not None
    results = await scenarios.crime_ally(
        link, state.dialogue, state.talk, state.crimes, perception=state.perception
    )
    return _evaluate_checks("crime_ally", results)


async def _run_crime_react(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.crime_react is not None
    results = await scenarios.crime_react(
        link,
        state.crimes,
        state.crime_react,
        hold_threats=state.brain is not None and not ctx.args.no_hold_threats,
    )
    return _evaluate_checks("crime_react", results)


async def _run_crime_meet(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.crime_react is not None
    assert state.crime_meet is not None and state.amends is not None
    results = await scenarios.crime_meet(
        link, state.crimes, state.crime_react, state.crime_meet, state.amends
    )
    return _evaluate_checks("crime_meet", results)


async def _run_crime_talk(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.dialogue is not None and state.talk is not None
    assert state.rumors is not None and state.witnesses is not None and state.sightings is not None
    assert state.deals is not None and state.chests is not None and state.concerns is not None
    results = await crime_talk_scenario(
        link,
        state.crimes,
        state.dialogue,
        state.talk,
        state.rumors,
        state.witnesses,
        state.sightings,
        state.deals,
        state.chests,
        state.concerns,
    )
    return _evaluate_checks("crime_talk", results)


async def _run_npc_deeds(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.npc_crimes is not None and state.people_knowledge is not None
    assert state.rumors is not None and state.dialogue is not None
    results = await scenarios.npc_deeds(
        link, state.npc_crimes, state.people_knowledge, state.rumors, state.dialogue, _trace_parent(ctx),
    )
    return _evaluate_checks("npc_deeds", results)


async def _run_npc_director(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.npc_will is not None and state.showrunner is not None
    assert state.chests is not None and state.dialogue is not None and state.talk is not None
    assert state.witnesses is not None
    results = await scenarios.npc_director(
        link,
        state.npc_will,
        state.showrunner,
        state.chests,
        state.dialogue,
        state.talk,
        state.witnesses,
        _trace_parent(ctx),
    )
    return _evaluate_checks("npc_director", results)


async def _run_npc_will_or_far(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.npc_will is not None and state.chests is not None and state.dialogue is not None
    where = _trace_parent(ctx)
    scenario = scenarios.npc_will if ctx.args.scenario == "npc_will" else scenarios.npc_far
    results = await scenario(link, state.npc_will, state.chests, state.dialogue, where)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_found_trace(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.sightings is not None and state.found_traces is not None and state.crimes is not None
    scenario = scenarios.body_found if ctx.args.scenario == "body_found" else scenarios.blood_found
    results = await scenario(link, state.sightings, state.found_traces, state.crimes)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_frame(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.npc_will is not None and state.chests is not None
    assert state.dialogue is not None and state.talk is not None
    assert state.witnesses is not None and state.trust is not None
    results = await scenarios.frame(
        link,
        state.npc_will,
        state.chests,
        state.dialogue,
        state.talk,
        state.witnesses,
        state.trust,
        _trace_parent(ctx),
    )
    return _evaluate_checks("frame", results)


async def _run_cheat(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.dialogue is not None and state.talk is not None
    assert state.deals is not None and state.rumors is not None and state.people_knowledge is not None
    results = await scenarios.cheat_scenario(
        link,
        state.crimes,
        state.dialogue,
        state.talk,
        state.deals,
        state.rumors,
        state.people_knowledge,
        _trace_parent(ctx),
    )
    return _evaluate_checks("cheat", results)


async def _run_cover(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.dialogue is not None and state.talk is not None
    assert state.rumors is not None and state.witnesses is not None and state.sightings is not None
    assert state.deals is not None and state.trust is not None
    where = _trace_parent(ctx)
    run_cover = scenarios.cover_scenario
    cover_options: dict[str, Any] = {}
    if ctx.args.scenario == "cover_subject":
        assert state.people_knowledge is not None
        run_cover = scenarios.cover_subject_scenario
        cover_options["people"] = state.people_knowledge
    results = await run_cover(
        link,
        state.crimes,
        state.dialogue,
        state.talk,
        state.deals,
        state.rumors,
        state.witnesses,
        state.sightings,
        state.trust,
        where,
        **cover_options,
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_trace_crime(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.dialogue is not None and state.talk is not None
    assert state.rumors is not None and state.witnesses is not None and state.sightings is not None
    assert state.trust is not None
    results = await scenarios.trace_crime(
        link,
        state.crimes,
        state.dialogue,
        state.talk,
        state.rumors,
        state.witnesses,
        state.sightings,
        state.trust,
        _trace_parent(ctx),
    )
    return _evaluate_checks("trace_crime", results)


async def _run_crime_director(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.showrunner is not None
    assert state.dialogue is not None and state.talk is not None and state.rumors is not None
    assert state.sightings is not None and state.deals is not None and state.chests is not None
    assert state.concerns is not None and state.amends is not None and state.bodies is not None
    assert state.guard is not None and state.perception is not None
    results = await crime_director_scenario(
        link,
        state.crimes,
        state.showrunner,
        state.dialogue,
        state.talk,
        state.rumors,
        state.sightings,
        state.deals,
        state.chests,
        state.concerns,
        state.amends,
        guard=state.guard,
        bodies=state.bodies,
        perception=state.perception,
        initiative=state.initiative,
    )
    return _evaluate_checks("crime_director", results)


async def _run_crime_law(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.crime_law is not None
    assert state.dialogue is not None and state.talk is not None
    assert state.rumors is not None and state.deals is not None
    results = await crime_law_scenario(
        link, state.crimes, state.crime_law, state.dialogue, state.talk, state.rumors, state.deals
    )
    return _evaluate_checks("crime_law", results)


async def _run_quest_law(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.crimes is not None and state.crime_law is not None and state.book is not None
    assert state.dialogue is not None and state.rumors is not None
    results = await scenarios.quest_law(
        link, state.crimes, state.crime_law, state.book, state.dialogue, state.rumors
    )
    return _evaluate_checks("quest_law", results)


# --- Live suites ---


async def _run_live_npc(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    return _evaluate_checks("live_npc", await scenarios.live_npc(link, ctx.state))


async def _run_live_director(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.place_book is not None
    results = await scenarios.live_director(
        link, ctx.state, ctx.place_book, ctx.journal, _trace_parent(ctx)
    )
    return _evaluate_checks("live_director", results)


async def _run_live_deals(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.deals is not None
    assert state.parley is not None and state.bounty is not None and state.guide is not None
    assert state.meetings is not None and state.crimes is not None
    assert state.crime_react is not None and state.crime_meet is not None
    assert state.amends is not None and state.rumors is not None and state.people_knowledge is not None
    results = await scenarios.live_deals(
        link,
        state.dialogue,
        state.talk,
        state.deals,
        state.parley,
        state.bounty,
        state.guide,
        state.meetings,
        state.crimes,
        state.crime_react,
        state.crime_meet,
        state.amends,
        state.rumors,
        state.people_knowledge,
        _trace_parent(ctx),
    )
    return _evaluate_checks("live_deals", results)


async def _run_live_lies(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    assert state.sightings is not None and state.witnesses is not None
    assert state.vanilla is not None and state.crimes is not None
    assert state.deals is not None and state.rumors is not None
    assert state.chests is not None and state.concerns is not None
    assert state.npc_will is not None and state.trust is not None
    results = await scenarios.live_lies(
        link,
        state.dialogue,
        state.talk,
        state.sightings,
        state.witnesses,
        state.vanilla,
        state.crimes,
        state.deals,
        state.rumors,
        state.chests,
        state.concerns,
        state.npc_will,
        state.trust,
        _trace_parent(ctx),
    )
    return _evaluate_checks("live_lies", results)


# --- Deals, chests, errands, leads, meetings, and daylife ---


async def _run_chests(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None
    more = (
        {
            "npc": "BAU_950_LOBART",
            "name": "Лобарт",
            "item": "ITAR_BAU_L",
            "ask": "Лобарт, продай мне крестьянскую одежду.",
        }
        if ctx.args.scenario == "chests_lobart"
        else {}
    )
    results = await scenarios.chests_scenario(link, state.dialogue, state.talk, state.chests, **more)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_lead(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.deals is not None
    assert state.guide is not None
    results = await scenarios.lead_scenario(link, state.dialogue, state.talk, state.deals, state.guide)
    return _evaluate_checks("lead", results)


async def _run_meet(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.deals is not None
    assert state.meetings is not None
    results = await scenarios.meet_scenario(
        link,
        state.dialogue,
        state.talk,
        state.deals,
        state.meetings,
        missed=ctx.args.scenario == "meet_missed",
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_errand(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.errands is not None
    assert state.rumors is not None
    variant = {"errand": "near", "errand_fork": "fork", "errand_far": "far"}[ctx.args.scenario]
    results = await scenarios.errand_scenario(
        link, state.dialogue, state.talk, state.errands, state.rumors, state.gossip, variant=variant
    )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_errand_give(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.errands is not None
    results = await scenarios.errand_give_scenario(link, state.dialogue, state.talk, state.errands)
    return _evaluate_checks("errand_give", results)


async def _run_deal_family(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, deals = state.dialogue, state.talk, state.deals
    assert dialogue is not None and talk is not None and deals is not None
    runners = {
        "deal": scenarios.deal_window,
        "contract": scenarios.contract,
        "haggle": scenarios.haggle,
        "debt": scenarios.deal_debt,
        "xardas_money": scenarios.xardas_money,
    }
    results = await runners[ctx.args.scenario](link, dialogue, talk, deals)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_initiative(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, deals, concerns = state.dialogue, state.talk, state.deals, state.concerns
    guard, bodies, perception = state.guard, state.bodies, state.perception
    assert dialogue is not None and talk is not None and deals is not None
    assert concerns is not None and guard is not None and bodies is not None and perception is not None
    # with DECIDER_URL the server's planner and its desk; else the scenario's fixed stand-in
    results = await scenarios.initiative_scenario(
        link, dialogue, talk, deals, concerns, guard, bodies, perception, desk=state.initiative
    )
    return _evaluate_checks("initiative", results)


async def _run_deal_demo(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.deals is not None
    return _evaluate_checks("deal_demo", await scenarios.deal_demo(link, ctx.state.deals, ctx.args.npc))


async def _run_face_demo(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.dialogue is not None
    demos = {
        "face_cues_demo": scenarios.face_cues_demo,
        "face_eyes_demo": scenarios.face_eyes_demo,
        "face_brows_demo": scenarios.face_brows_demo,
        "face_listen_demo": scenarios.face_listen_demo,
    }
    results = await demos[ctx.args.scenario](link, ctx.state.dialogue)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_gossip(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, rumors = state.dialogue, state.talk, state.rumors
    gossip, bodies, perception = getattr(state, "gossip", None), state.bodies, state.perception
    assert dialogue is not None and talk is not None and rumors is not None
    assert gossip is not None and bodies is not None and perception is not None
    if ctx.args.scenario == "gossip":
        results = await scenarios.gossip_scenario(
            link, dialogue, talk, rumors, gossip, bodies, perception, log_dir=_optional_trace_parent(ctx)
        )
    else:
        results = await scenarios.gossip_demo(link, dialogue, talk, rumors, gossip, bodies)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_day(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, rumors, gossip = state.dialogue, state.talk, state.rumors, state.gossip
    bodies, perception, day = state.bodies, state.perception, state.day
    assert dialogue is not None and talk is not None and rumors is not None
    assert gossip is not None and bodies is not None and perception is not None and day is not None
    # with DECIDER_URL the server's planner (day settings for the run); else the scenario's own
    results = await scenarios.day_scenario(
        link,
        dialogue,
        talk,
        rumors,
        gossip,
        bodies,
        perception,
        day,
        state.brain,
        log_dir=_optional_trace_parent(ctx),
    )
    return _evaluate_checks("day", results)


async def _run_noise(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.sightings is not None
    results = await scenarios.noise_scenario(link, ctx.state.sightings, ctx.state.brain)
    return _evaluate_checks("noise", results)


async def _run_rumor(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, rumors = state.dialogue, state.talk, state.rumors
    assert dialogue is not None and talk is not None and rumors is not None
    results = await scenarios.rumor_spread(
        link, dialogue, talk, rumors, log_dir=_optional_trace_parent(ctx)
    )
    return _evaluate_checks("rumor", results)


# --- Director, showrunner, feats, quests, and vanilla scripts ---


async def _run_death_load(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.director is not None
    return _evaluate_checks("death_load", await scenarios.death_load(link, ctx.state.director))


async def _run_feats(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.feats is not None
    results = await scenarios.feats(link, state.feats, ctx.journal, state.dialogue)
    return _evaluate_checks("feats", results)


async def _run_feat_fame(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue is not None and state.talk is not None and state.rumors is not None
    results = await scenarios.feat_fame(link, state.dialogue, state.talk, state.rumors)
    return _evaluate_checks("feat_fame", results)


async def _run_repair(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.director is not None and state.story is not None
    return _evaluate_checks("repair", await scenarios.repair_after_death(link, state.director, state.story))


async def _run_authored(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.author is not None and state.story is not None
    return _evaluate_checks("authored", await scenarios.authored_quest(link, state.author, state.story))


async def _run_occasions(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.occasions is not None
    return _evaluate_checks("occasions", await scenario_occasions.occasions(link, ctx.state.occasions))


async def _run_questlog(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.questlog is not None and state.occasions is not None and state.story is not None
    results = await scenario_questlog.questlog(link, state.story, state.questlog, state.occasions)
    return _evaluate_checks("questlog", results)


async def _run_showrunner(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.showrunner is not None
    results = await scenario_showrunner.showrunner(link, state.showrunner, state.dialogue)
    return _evaluate_checks("showrunner", results)


async def _run_showrunner_live(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.showrunner is not None
    results = await scenario_showrunner.showrunner_live(link, ctx.state.showrunner, ctx.trace)
    return _evaluate_checks("showrunner_live", results)


async def _run_vanilla_line(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.showrunner is not None and state.questlog is not None
    if ctx.args.scenario == "vanilla_line_live":
        results = await scenario_vanilla_line.vanilla_line_live(
            link, state.showrunner, state.questlog, ctx.journal, ctx.trace
        )
    else:
        results = await scenario_vanilla_line.vanilla_line(
            link, state.showrunner, state.questlog, state.dialogue
        )
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_character(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    casting, author, story = state.casting, state.author, state.story
    assert casting is not None and author is not None and story is not None and ctx.place_book
    results = await scenarios.director_casts(link, casting, author, story, ctx.place_book)
    return _evaluate_checks("character", results)


async def _run_person(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.cast is not None and state.dialogue is not None and state.rumors is not None
    results = await scenarios.cast_person(link, state.cast, state.dialogue, state.rumors)
    return _evaluate_checks("person", results)


async def _run_cast(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.cast is not None
    return _evaluate_checks("cast", await scenarios.cast_character(link, ctx.state.cast))


async def _run_chain(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.chains is not None and ctx.place_book is not None
    return _evaluate_checks("chain", await scenarios.author_chain(link, state.chains, ctx.place_book))


async def _run_stages(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.book is not None and ctx.place_book is not None
    return _evaluate_checks("stages", await scenarios.book_stages(link, state.book, ctx.place_book))


async def _run_own_amend(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.book is not None and ctx.place_book is not None and state.dialogue and state.talk
    results = await scenarios.own_amend(link, state.book, ctx.place_book, state.dialogue, state.talk)
    return _evaluate_checks("own_amend", results)


async def _run_requires(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.book is not None
    return _evaluate_checks("requires", await scenarios.book_requires(link, ctx.state.book))


async def _run_own_repair(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.book is not None and state.director is not None and ctx.place_book is not None
    results = await scenarios.own_repair(link, state.book, state.director, ctx.place_book)
    return _evaluate_checks("own_repair", results)


async def _run_trigger(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.story is not None
    return _evaluate_checks("trigger", await scenarios.story_triggers(link, ctx.state.story))


async def _run_own(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    return _evaluate_checks("own", await scenarios.own_symbols(link))


async def _run_gate(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue and state.talk and state.deals and state.gates
    results = await scenarios.gate_scenario(link, state.dialogue, state.talk, state.deals, state.gates)
    return _evaluate_checks("gate", results)


async def _run_gate_vouch(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    assert state.dialogue and state.talk and state.gates
    results = await scenarios.gate_vouch_scenario(link, state.dialogue, state.talk, state.gates)
    return _evaluate_checks("gate_vouch", results)


async def _run_vanilla_family(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, vanilla = state.dialogue, state.talk, state.vanilla
    assert dialogue is not None and talk is not None and vanilla is not None
    runners = {
        "vgive": scenarios.vanilla_given,
        "vspare": scenarios.vanilla_spare,
        "greg": scenarios.greg,
        "vcheck": scenarios.vanilla_check,
        "vlie": scenarios.vanilla_lie,
    }
    results = await runners[ctx.args.scenario](link, dialogue, talk, vanilla)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_amends(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    state = ctx.state
    dialogue, talk, amends = state.dialogue, state.talk, state.amends
    assert dialogue is not None and talk is not None and amends is not None
    deals = state.deals if ctx.args.scenario == "amends_deal" else None
    results = await scenarios.amends_storylet(link, dialogue, talk, amends, deals=deals)
    return _evaluate_checks(ctx.args.scenario, results)


async def _run_graph(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.story is not None
    return _evaluate_checks("graph", await scenarios.graph_dialogs(link, ctx.state.story, ctx.args.npc))


async def _run_programs(ctx: ScenarioContext, link: GameLink, _bodypilot: BodyPilot | None) -> int:
    assert ctx.state.story is not None
    results = await scenarios.graph_programs(link, ctx.state.story, ctx.args.npc, dialogue=ctx.state.dialogue)
    return _evaluate_checks("programs", results)


_SCENARIO_HANDLERS: dict[str, ScenarioHandler] = {
    # Core smoke, milestones, voice, and neural-body
    "memprobe": _run_memprobe,
    "load_rewind": _run_load_rewind,
    "neural-soak": _run_neural_soak,
    "neural-still": _run_neural_still,
    "neural-talk": _run_neural_talk,
    "neural": _run_neural_body,
    "neural-companion": _run_neural_body,
    "neural-group": _run_neural_body,
    "neural-load": _run_neural_body,
    "m0": _run_m0,
    "m1": _run_m1,
    "m2": _run_m2,
    "websocket": _run_websocket,
    "m3": _run_m3,
    "m4": _run_m4,
    "m5": _run_m5,
    "m5b": _run_m5b,
    "m5c": _run_m5c,
    "m5e": _run_m5e,
    "svm_lines": _run_svm_lines,
    "tts": _run_tts,
    # Combat, parley, mercy, and beasts
    "bandit_hold": _run_bandit_hold,
    "bandit_parley": _run_bandit_parley,
    "road_bandits": _run_bandit_parley,
    "bandit_bounty": _run_bandit_bounty,
    "rescue": _run_rescue,
    "rescue_self": _run_rescue,
    "combat_barks": _run_combat_barks,
    "mercy": _run_mercy,
    "hero_yield": _run_mercy,
    "humiliate": _run_mercy,
    "surrender_live": _run_mercy,
    "orders": _run_orders,
    "wolf": _run_wolf,
    "wolf_load": _run_wolf,
    "companion": _run_companion,
    "calm": _run_calm,
    # Perception, sightings, movement, and conversation
    "check_walk": _run_walk,
    "follow_back": _run_walk,
    "ground": _run_ground,
    "knows": _run_knows,
    "cave": _run_cave,
    "hearing": _run_hearing,
    "group": _run_group,
    "interject": _run_interject,
    "remembers": _run_remembers,
    "m6": _run_m6,
    "see": _run_see,
    "seen": _run_seen,
    "trace": _run_trace_or_broken,
    "broken": _run_trace_or_broken,
    "witness": _run_witness,
    "places": _run_places,
    "wrath": _run_wrath,
    "lie": _run_lie,
    # Crimes, law, traces, and witness cover
    "crimes": _run_crimes,
    "crime_ally": _run_crime_ally,
    "crime_react": _run_crime_react,
    "crime_meet": _run_crime_meet,
    "crime_talk": _run_crime_talk,
    "npc_deeds": _run_npc_deeds,
    "npc_director": _run_npc_director,
    "npc_will": _run_npc_will_or_far,
    "npc_far": _run_npc_will_or_far,
    "body_found": _run_found_trace,
    "blood_found": _run_found_trace,
    "frame": _run_frame,
    "cheat": _run_cheat,
    "cover": _run_cover,
    "cover_subject": _run_cover,
    "trace_crime": _run_trace_crime,
    "crime_director": _run_crime_director,
    "crime_law": _run_crime_law,
    "quest_law": _run_quest_law,
    # Live suites
    "live_npc": _run_live_npc,
    "live_director": _run_live_director,
    "live_deals": _run_live_deals,
    "live_lies": _run_live_lies,
    # Deals, chests, errands, leads, meetings, and daylife
    "chests": _run_chests,
    "chests_lobart": _run_chests,
    "lead": _run_lead,
    "meet": _run_meet,
    "meet_missed": _run_meet,
    "errand": _run_errand,
    "errand_fork": _run_errand,
    "errand_far": _run_errand,
    "errand_give": _run_errand_give,
    "deal": _run_deal_family,
    "contract": _run_deal_family,
    "haggle": _run_deal_family,
    "debt": _run_deal_family,
    "xardas_money": _run_deal_family,
    "initiative": _run_initiative,
    "deal_demo": _run_deal_demo,
    "face_cues_demo": _run_face_demo,
    "face_eyes_demo": _run_face_demo,
    "face_brows_demo": _run_face_demo,
    "face_listen_demo": _run_face_demo,
    "gossip": _run_gossip,
    "gossip_demo": _run_gossip,
    "day": _run_day,
    "noise": _run_noise,
    "rumor": _run_rumor,
    # Director, showrunner, feats, quests, and vanilla scripts
    "death_load": _run_death_load,
    "feats": _run_feats,
    "feat_fame": _run_feat_fame,
    "repair": _run_repair,
    "authored": _run_authored,
    "occasions": _run_occasions,
    "questlog": _run_questlog,
    "showrunner": _run_showrunner,
    "showrunner_live": _run_showrunner_live,
    "vanilla_line": _run_vanilla_line,
    "vanilla_line_live": _run_vanilla_line,
    "character": _run_character,
    "person": _run_person,
    "cast": _run_cast,
    "chain": _run_chain,
    "stages": _run_stages,
    "own_amend": _run_own_amend,
    "requires": _run_requires,
    "own_repair": _run_own_repair,
    "trigger": _run_trigger,
    "own": _run_own,
    "gate": _run_gate,
    "gate_vouch": _run_gate_vouch,
    "vgive": _run_vanilla_family,
    "vspare": _run_vanilla_family,
    "greg": _run_vanilla_family,
    "vcheck": _run_vanilla_family,
    "vlie": _run_vanilla_family,
    "amends": _run_amends,
    "amends_deal": _run_amends,
    "graph": _run_graph,
    "programs": _run_programs,
}


async def run_scenario(ctx: ScenarioContext, link: GameLink, bodypilot: BodyPilot | None) -> int | None:
    args = ctx.args
    llm = ctx.llm
    done = ctx.done
    exit_code: int | None = None
    if args.scenario is None:
        return None
    try:
        await link.wait_world()
        log.info("scenario %s: checks started", args.scenario)
        if args.scenario.startswith("fight_reactions_"):
            exit_code = await _run_fight_reactions(ctx, link, bodypilot)
        elif (handler := _SCENARIO_HANDLERS.get(args.scenario)) is not None:
            exit_code = await handler(ctx, link, bodypilot)
    except Exception:
        log.exception("scenario %s failed", args.scenario)
        exit_code = 1
    finally:
        if isinstance(llm, OffBackend):
            for reason in llm.used:
                log.info("scenario %s: given: %s", args.scenario, reason)
            unused = llm.unused()
            checks = {
                "model_off": "failed " + repr(llm.attempts[:5]) if llm.attempts else "done",
                "givens_used": "failed " + repr(unused) if unused else "done",
            }
            for name, result in checks.items():
                log.info("scenario %s: %s: %s", args.scenario, name, result)
            if llm.attempts or unused:
                exit_code = 1
    if args.exit_after:
        done.set()
    return exit_code
