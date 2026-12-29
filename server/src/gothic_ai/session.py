"""Build and close a game session and its bounded-context subsystem facades."""

from __future__ import annotations

import argparse
import asyncio
import logging
from collections.abc import Callable
from dataclasses import dataclass
from tempfile import TemporaryDirectory
from typing import TYPE_CHECKING, Any

from . import places
from .bodypilot import BodyPilot
from .brain import DeciderClient, NpcPlanner
from .brain.reflex import Reflexes
from .brain.situation import SituationBuilder
from .budget import Budget
from .characters import Traits
from .crime_meet import CrimeMeet
from .face_track import FaceSource
from .game import GameLink
from .gamedata import storygraph
from .gamedata.item_labels import english_item_labels
from .identity import Identities
from .initiative import ImportantApproach, InitiativeDesk
from .journal import Journal
from .llm import LLMBackend
from .memory import MemoryStore
from .parley import Parley
from .persona import PersonaProvider
from .protocol import (
    Attached,
    Detached,
    GameMessage,
    Perception,
    PlayerText,
    Saved,
    Session,
)
from .scenarios.dispatch import ScenarioContext, run_scenario
from .subsystems import (
    CrimeSubsystem,
    DialogueSubsystem,
    StorySubsystem,
    VoiceSubsystem,
    WorldSubsystem,
    native_combat_available,
    perception_control,
    start_bodypilot,
    start_showrunner,
)
from .subsystems.dialogue import run_npc_turns
from .talk import TalkDesk
from .trace import TraceWriter
from .tts import TtsClient
from .voice import AsrClient, AudioSource
from .worldpack import WorldPack, build_session_resources, set_active_story_policy

if TYPE_CHECKING:
    from .group import GroupTalk

log = logging.getLogger("gothic_ai")


class _FacadeField:
    """Descriptor forwarding a legacy `ServerState` attribute to its owning subsystem facade."""

    def __init__(self, facade: str, field_name: str) -> None:
        self.facade = facade
        self.field_name = field_name

    def __get__(self, obj: ServerState | None, objtype: type[ServerState] | None = None) -> Any:
        if obj is None:
            return self
        return getattr(getattr(obj, self.facade), self.field_name)

    def __set__(self, obj: ServerState, value: Any) -> None:
        setattr(getattr(obj, self.facade), self.field_name, value)


class ServerState:
    """Session state grouped into five bounded-context facades with legacy attribute shims."""

    # Dialogue facade attributes
    dialogue = _FacadeField("dialogue_ctx", "dialogue")
    talk = _FacadeField("dialogue_ctx", "talk")
    combat_barks = _FacadeField("dialogue_ctx", "combat_barks")
    mercy = _FacadeField("dialogue_ctx", "mercy")
    interject = _FacadeField("dialogue_ctx", "interject")
    beasts = _FacadeField("dialogue_ctx", "beasts")
    wrath = _FacadeField("dialogue_ctx", "wrath")
    parley = _FacadeField("dialogue_ctx", "parley")
    bounty = _FacadeField("dialogue_ctx", "bounty")
    deals = _FacadeField("dialogue_ctx", "deals")
    concerns = _FacadeField("dialogue_ctx", "concerns")
    gossip = _FacadeField("dialogue_ctx", "gossip")
    initiative = _FacadeField("dialogue_ctx", "initiative")

    # Voice facade attributes
    voice = _FacadeField("voice_ctx", "voice")

    # Crime facade attributes
    crimes = _FacadeField("crime_ctx", "crimes")
    npc_crimes = _FacadeField("crime_ctx", "npc_crimes")
    blame = _FacadeField("crime_ctx", "blame")
    npc_will = _FacadeField("crime_ctx", "npc_will")
    npc_crime_law = _FacadeField("crime_ctx", "npc_crime_law")
    crime_law = _FacadeField("crime_ctx", "crime_law")
    crime_memory = _FacadeField("crime_ctx", "crime_memory")
    crime_react = _FacadeField("crime_ctx", "crime_react")
    crime_meet = _FacadeField("crime_ctx", "crime_meet")
    witnesses = _FacadeField("crime_ctx", "witnesses")
    found_traces = _FacadeField("crime_ctx", "found_traces")

    # Story facade attributes
    story = _FacadeField("story_ctx", "story")
    chronicle = _FacadeField("story_ctx", "chronicle")
    quests = _FacadeField("story_ctx", "quests")
    director = _FacadeField("story_ctx", "director")
    occasions = _FacadeField("story_ctx", "occasions")
    questlog = _FacadeField("story_ctx", "questlog")
    showrunner = _FacadeField("story_ctx", "showrunner")
    feats = _FacadeField("story_ctx", "feats")
    fates = _FacadeField("story_ctx", "fates")
    fate_cards = _FacadeField("story_ctx", "fate_cards")
    feat_challenges = _FacadeField("story_ctx", "feat_challenges")
    vanilla = _FacadeField("story_ctx", "vanilla")
    gates = _FacadeField("story_ctx", "gates")
    amends = _FacadeField("story_ctx", "amends")
    author = _FacadeField("story_ctx", "author")
    chains = _FacadeField("story_ctx", "chains")
    cast = _FacadeField("story_ctx", "cast")
    casting = _FacadeField("story_ctx", "casting")
    triggers = _FacadeField("story_ctx", "triggers")
    book = _FacadeField("story_ctx", "book")
    consequences = _FacadeField("story_ctx", "consequences")
    knowledge = _FacadeField("story_ctx", "knowledge")
    guard = _FacadeField("story_ctx", "guard")
    rumors = _FacadeField("story_ctx", "rumors")
    people_knowledge = _FacadeField("story_ctx", "people_knowledge")
    trust = _FacadeField("story_ctx", "trust")
    mod_desk = _FacadeField("story_ctx", "mod_desk")

    # World facade attributes
    world_pack = _FacadeField("world_ctx", "world_pack")
    brain = _FacadeField("world_ctx", "brain")
    incidents = _FacadeField("world_ctx", "incidents")
    day = _FacadeField("world_ctx", "day")
    perception = _FacadeField("world_ctx", "perception")
    sightings = _FacadeField("world_ctx", "sightings")
    chests = _FacadeField("world_ctx", "chests")
    bodies = _FacadeField("world_ctx", "bodies")
    whereabouts = _FacadeField("world_ctx", "whereabouts")
    lore = _FacadeField("world_ctx", "lore")
    guide = _FacadeField("world_ctx", "guide")
    meetings = _FacadeField("world_ctx", "meetings")
    errands = _FacadeField("world_ctx", "errands")

    def __init__(self) -> None:
        self.dialogue_ctx = DialogueSubsystem()
        self.voice_ctx = VoiceSubsystem()
        self.crime_ctx = CrimeSubsystem()
        self.story_ctx = StorySubsystem()
        self.world_ctx = WorldSubsystem()


@dataclass
class SessionEnv:
    args: argparse.Namespace
    state: ServerState
    llm: LLMBackend
    memory: MemoryStore
    asr: AsrClient | None
    tts: TtsClient | None
    face: FaceSource | None
    decider: DeciderClient | None
    quick: LLMBackend | None
    graph: storygraph.StoryGraph | None
    place_book: places.PlaceBook | None
    journal: Journal
    trace: TraceWriter | None
    done: asyncio.Event
    personas: PersonaProvider
    budget: Budget
    tone_quick: LLMBackend | None
    source: AudioSource | None
    set_exit_code: Callable[[int], None]
    world_pack: WorldPack | None = None


def print_event(msg: GameMessage) -> None:
    match msg:
        case Attached():
            log.info("attached %s (%s)", msg.npc, msg.name)
        case Detached():
            log.info("detached %s: %s", msg.npc, msg.reason)
        case Perception():
            log.debug("perception %s: %s from %s at %.0fcm", msg.npc, msg.perc, msg.other, msg.distance)
        case PlayerText():
            log.info("player typed (focus %s): %s", msg.focus or "-", msg.text)
        case Saved():
            log.info("game saved at memory %s@%d", msg.branch, msg.seq)
        case Session():
            pass  # logged by the dialogue manager


_start_showrunner = start_showrunner
_perception_control = perception_control
_native_combat_available = native_combat_available


def _start_bodypilot(args: argparse.Namespace, link: GameLink, talk: TalkDesk) -> BodyPilot | None:
    return start_bodypilot(args, link, talk, bodypilot_cls=BodyPilot)


def _start_crime_meet(state: ServerState, link: GameLink, cards: Any) -> asyncio.Task[None] | None:
    return state.crime_ctx.start_crime_meet(
        link,
        cards,
        amends=state.story_ctx.amends,
        bodies=state.world_ctx.bodies,
        talk=state.dialogue_ctx.talk,
        guard=state.story_ctx.guard,
        chronicle=state.story_ctx.chronicle,
        crime_meet_cls=CrimeMeet,
        approach_cls=ImportantApproach,
    )


def _knows_hero(dialogue: Any, knowledge: Any, npc: str) -> bool:
    """It has met the hero: it remembers talks with him, or he has heard its dialogs (knowledge)."""
    conv = dialogue.conversations.get(npc)
    if conv is not None and (conv.memory.entries or conv.memory.summary):
        return True
    if dialogue.branch is not None:
        has_history = getattr(dialogue.memory, "has_history", None)
        if callable(has_history):
            if has_history(dialogue.branch, npc):
                return True
        else:
            mem = dialogue.memory.load(dialogue.branch, npc)
            if mem.entries or mem.summary:
                return True
    told = knowledge.views.get(npc) if knowledge is not None else None
    return told is not None and bool(told.told)


def _init_conversation_and_perception(
    env: SessionEnv,
    link: GameLink,
    pack: WorldPack,
    graph: storygraph.StoryGraph | None,
    place_book: places.PlaceBook | None,
    personas: PersonaProvider,
) -> tuple[GroupTalk, Callable[[str], bool]]:
    args = env.args
    state = env.state
    reflexes = Reflexes(env.decider, apply_threats=args.apply_threats) if env.decider is not None else None
    face_voice = state.voice_ctx.build_face_voice(env.face, args.a2f_emotion)
    group = state.dialogue_ctx.init_dialogue_and_talk(
        args,
        link,
        pack,
        place_book,
        personas,
        llm=env.llm,
        memory=env.memory,
        tts=env.tts,
        journal=env.journal,
        trace=env.trace,
        budget=env.budget,
        quick=env.quick,
        tone_quick=env.tone_quick,
        face_voice=face_voice,
        reflexes=reflexes,
    )
    assert state.dialogue is not None and state.talk is not None
    state.story_ctx.init_story_and_knowledge(
        args, link, pack, graph, memory=env.memory, dialogue=state.dialogue,
    )
    state.voice_ctx.init_voice(
        args,
        link,
        asr=env.asr,
        source=env.source,
        journal=env.journal,
        on_hear=state.talk.hear,
        asr_hints=state.talk.asr_hints,
    )

    dialogue = state.dialogue

    def knows_hero(npc: str) -> bool:
        """It has met the hero: it remembers talks with him, or he has heard its dialogs (knowledge)."""
        return _knows_hero(dialogue, state.story_ctx.knowledge, npc)

    state.world_ctx.init_incidents_and_perception(
        link,
        place_book,
        dialogue=dialogue,
        talk=state.talk,
        interject=state.dialogue_ctx.interject,
        reflexes=reflexes,
        budget=env.budget,
        trace=env.trace,
        get_social=lambda: state.story_ctx.rumors.social if state.story_ctx.rumors is not None else None,
        knows_hero=knows_hero,
    )
    return group, knows_hero


def _init_chronicle_and_feats(
    env: SessionEnv,
    link: GameLink,
    pack: WorldPack,
    place_book: places.PlaceBook | None,
) -> TemporaryDirectory[str] | None:
    state = env.state
    assert state.dialogue is not None and state.talk is not None
    return state.story_ctx.init_chronicle_and_feats(
        env.args,
        link,
        pack,
        place_book,
        memory=env.memory,
        llm=env.llm,
        journal=env.journal,
        dialogue=state.dialogue,
        talk=state.talk,
    )


def _init_crimes_and_sightings(
    env: SessionEnv,
    link: GameLink,
    pack: WorldPack,
    graph: storygraph.StoryGraph | None,
    place_book: places.PlaceBook | None,
    personas: PersonaProvider,
    knows_hero: Callable[[str], bool],
) -> None:
    state = env.state
    assert state.dialogue is not None and state.chronicle is not None and state.story is not None
    assert state.perception is not None and state.talk is not None and state.talk.orders is not None
    state.crime_ctx.init_crimes(
        env.args,
        link,
        pack,
        graph,
        place_book,
        personas,
        dialogue=state.dialogue,
        chronicle=state.chronicle,
        story=state.story,
    )
    state.world_ctx.init_sightings_and_lore(
        link,
        pack,
        place_book,
        memory=env.memory,
        chronicle=state.chronicle,
        knowledge=state.story_ctx.knowledge,
        dialogue=state.dialogue,
        talk=state.talk,
        crimes=state.crime_ctx.crimes,
        knows_hero=knows_hero,
        journal=env.journal,
    )
    state.story_ctx.init_triggers_and_trust(
        link, dialogue=state.dialogue, crimes=state.crime_ctx.crimes,
    )


def _init_social_and_deals(
    env: SessionEnv,
    link: GameLink,
    pack: WorldPack,
    graph: storygraph.StoryGraph | None,
    place_book: places.PlaceBook | None,
    personas: PersonaProvider,
    group: GroupTalk,
) -> list[asyncio.Task[None]]:
    args = env.args
    state = env.state
    assert state.dialogue is not None and state.chronicle is not None and state.talk is not None
    assert state.talk.orders is not None and state.perception is not None and state.bodies is not None
    assert state.sightings is not None and state.whereabouts is not None and state.trust is not None

    gates = state.story_ctx.init_gates(
        args, link, pack, graph, dialogue=state.dialogue, crimes=state.crime_ctx.crimes,
    )
    item_labels = english_item_labels() if pack.is_gothic_default else None
    social_tasks = state.dialogue_ctx.init_social_extensions(
        args,
        link,
        pack,
        graph,
        place_book,
        personas,
        chronicle=state.chronicle,
        story=state.story_ctx.story,
        perception=state.perception,
        bodies=state.bodies,
        crimes=state.crime_ctx.crimes,
        crime_law_obj=state.crime_ctx.crime_law.law if state.crime_ctx.crime_law else None,
        gates=gates,
        item_labels=item_labels,
        journal=env.journal,
        parley_cls=Parley,
    )
    assert state.deals is not None and state.concerns is not None
    chests = state.world_ctx.init_chests(
        args,
        link,
        place_book,
        memory=env.memory,
        dialogue=state.dialogue,
        deals=state.deals,
        crimes=state.crime_ctx.crimes,
        item_labels=item_labels,
        journal=env.journal,
    )
    guard = state.story_ctx.init_guard(pack, graph)
    state.crime_ctx.init_npc_crimes_and_traces(
        args,
        link,
        personas,
        chronicle=state.chronicle,
        dialogue=state.dialogue,
        guard=guard,
        sightings=state.sightings,
        journal=env.journal,
        chests=chests,
    )
    move_tasks = state.world_ctx.init_movement(
        args,
        link,
        pack,
        graph,
        place_book,
        dialogue=state.dialogue,
        talk=state.talk,
        chronicle=state.chronicle,
        guard=guard,
        deals=state.deals,
        concerns=state.concerns,
        gates=gates,
        budget=env.budget,
        journal=env.journal,
        get_rumors=lambda: state.story_ctx.rumors,
    )
    asks = state.crime_ctx.init_witnesses(
        args,
        link,
        personas,
        dialogue=state.dialogue,
        talk=state.talk,
        sightings=state.sightings,
        perception=state.perception,
        chronicle=state.chronicle,
        guard=guard,
        budget=env.budget,
        journal=env.journal,
        people_knowledge=state.story_ctx.people_knowledge,
        gates=gates,
        group=group,
        concerns=state.concerns,
        get_social=lambda: state.story_ctx.rumors.social if state.story_ctx.rumors is not None else None,
    )
    lies = state.story_ctx.init_quests(
        link, dialogue=state.dialogue, talk=state.talk, journal=env.journal,
    )
    return [lies, *social_tasks, asks, *move_tasks]


def _init_director_and_world_state(
    env: SessionEnv,
    link: GameLink,
    pack: WorldPack,
    graph: storygraph.StoryGraph | None,
    place_book: places.PlaceBook | None,
    personas: PersonaProvider,
) -> list[asyncio.Task[None]]:
    state = env.state
    assert state.dialogue is not None and state.chronicle is not None and state.story is not None
    assert state.talk is not None and state.perception is not None and state.trust is not None
    assert state.deals is not None and state.witnesses is not None and state.guard is not None
    assert state.bodies is not None and state.npc_crimes is not None

    directing = state.crime_ctx.start_crime_tasks()
    directing.extend(
        state.story_ctx.init_director_and_rumors(
            env.args,
            link,
            pack,
            graph,
            place_book,
            personas,
            llm=env.llm,
            journal=env.journal,
            dialogue=state.dialogue,
            talk=state.talk,
            deals=state.deals,
            witnesses=state.witnesses,
            crimes=state.crime_ctx.crimes,
            crime_law_obj=state.crime_ctx.crime_law.law if state.crime_ctx.crime_law else None,
            start_showrunner_fn=_start_showrunner,
        )
    )
    assert state.rumors is not None
    state.dialogue_ctx.init_gossip(
        link,
        pack,
        rumors=state.rumors,
        perception=state.perception,
        budget=env.budget,
        chronicle=state.chronicle,
        trust=state.trust,
        guard=state.guard,
        bodies=state.bodies,
        trace=env.trace,
        journal=env.journal,
    )
    state.world_ctx.init_day(
        link,
        place_book,
        rumors=state.rumors,
        chronicle=state.chronicle,
        guard=state.guard,
        talk=state.talk,
        journal=env.journal,
    )
    state.crime_ctx.init_npc_will(
        link,
        pack,
        personas,
        chronicle=state.chronicle,
        guard=state.guard,
        people_knowledge=state.story_ctx.people_knowledge,
        rumors=state.rumors,
        memory=env.memory,
        talk=state.talk,
        dialogue=state.dialogue,
    )
    return directing


def _init_planner_and_crime_sides(
    env: SessionEnv,
    link: GameLink,
    place_book: places.PlaceBook | None,
    personas: PersonaProvider,
    directing: list[asyncio.Task[None]],
    *,
    get_bodypilot: Callable[[], BodyPilot | None],
) -> asyncio.Task[None] | None:
    state = env.state
    assert state.dialogue is not None and state.talk is not None and state.perception is not None
    assert state.concerns is not None and state.incidents is not None
    assert state.gossip is not None and state.day is not None
    assert state.guard is not None and state.chronicle is not None

    brain = state.world_ctx.init_planner(
        env.args,
        link,
        place_book,
        personas,
        decider=env.decider,
        memory=env.memory,
        trace=env.trace,
        budget=env.budget,
        journal=env.journal,
        dialogue=state.dialogue,
        talk=state.talk,
        concerns=state.concerns,
        gossip=state.gossip,
        guard=state.guard,
        chronicle=state.chronicle,
        crimes=state.crime_ctx.crimes,
        found_traces=state.crime_ctx.found_traces,
        get_bodypilot=get_bodypilot,
        set_initiative=lambda desk: setattr(state.dialogue_ctx, "initiative", desk),
        planner_cls=NpcPlanner,
        builder_cls=SituationBuilder,
        traits_cls=Traits,
        initiative_cls=InitiativeDesk,
    )
    state.crime_ctx.wire_crime_sides(
        dialogue=state.dialogue, talk=state.talk, book=state.story_ctx.book,
    )
    if (crime_meet_task := _start_crime_meet(state, link, personas.cards)) is not None:
        directing.append(crime_meet_task)
    return brain


async def _cleanup_session(
    state: ServerState,
    *,
    bodypilot: BodyPilot | None,
    body_task: asyncio.Task[None] | None,
    tasks: list[asyncio.Task[None]],
    feat_image_root: TemporaryDirectory[str] | None,
    brain: asyncio.Task[None] | None,
) -> None:
    await state.world_ctx.close(bodypilot=bodypilot)
    if body_task is not None:
        await asyncio.gather(body_task, return_exceptions=True)
    for task in tasks:
        task.cancel()
    await state.story_ctx.close(feat_image_root=feat_image_root)
    await state.crime_ctx.close()
    await state.dialogue_ctx.close()
    await state.voice_ctx.close()
    if brain is not None:
        brain.cancel()


def known_people(args: argparse.Namespace, pack: WorldPack) -> Identities:
    return Identities({} if args.no_identity else pack.people)


async def run_session(env: SessionEnv, link: GameLink) -> None:
    args = env.args
    state = env.state
    pack, graph, place_book, personas = build_session_resources(
        env.world_pack,
        link.hello,
        game_dir=env.personas.game_dir,
        default_graph=env.graph,
        default_place_book=env.place_book,
        default_personas=env.personas,
    )
    if link.hello and link.hello.client == "coop":
        # The host owns the world and all listeners. Do not start the single-player microphone or desks.
        await run_npc_turns(link, llm=env.llm, asr=env.asr, tts=env.tts, personas=personas, budget=env.budget)
        return
    state.world_pack = pack
    set_active_story_policy(pack)
    env.memory.identities = known_people(args, pack)
    link.listeners.append(print_event)

    group, knows_hero = _init_conversation_and_perception(
        env, link, pack, graph, place_book, personas,
    )
    feat_image_root = _init_chronicle_and_feats(env, link, pack, place_book)
    _init_crimes_and_sightings(env, link, pack, graph, place_book, personas, knows_hero)
    social_tasks = _init_social_and_deals(env, link, pack, graph, place_book, personas, group)
    directing = _init_director_and_world_state(env, link, pack, graph, place_book, personas)

    bodypilot: BodyPilot | None = None
    brain = _init_planner_and_crime_sides(
        env, link, place_book, personas, directing, get_bodypilot=lambda: bodypilot,
    )
    await link.send(_perception_control(args, planner=env.decider is not None))
    bodypilot = _start_bodypilot(args, link, state.talk)
    state.world_ctx.bodypilot = bodypilot
    body_task = asyncio.create_task(bodypilot.run()) if bodypilot is not None else None
    try:
        ctx = ScenarioContext(
            args=args,
            state=state,
            place_book=place_book,
            journal=env.journal,
            trace=env.trace,
            llm=env.llm,
            done=env.done,
            native_combat_available=_native_combat_available,
        )
        scenario_exit_code = await run_scenario(ctx, link, bodypilot)
        if scenario_exit_code is not None:
            env.set_exit_code(scenario_exit_code)
        await link.closed.wait()  # the session lives while the game is connected
    finally:
        await _cleanup_session(
            state,
            bodypilot=bodypilot,
            body_task=body_task,
            tasks=[*social_tasks, *directing],
            feat_image_root=feat_image_root,
            brain=brain,
        )
