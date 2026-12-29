"""World state, perception, sightings, lore, chests, movement, daylife, planner, and bodypilot facade."""

from __future__ import annotations

import argparse
import asyncio
import logging
from collections.abc import Callable
from dataclasses import dataclass
from functools import lru_cache
from typing import TYPE_CHECKING, Any

from .. import lore
from ..bodies import Bodies
from ..bodypilot import BodyPilot
from ..brain import DeciderClient, GameApplier, NpcPlanner, PlannerConfig
from ..brain.reflex import Reflexes
from ..brain.situation import SituationBuilder
from ..characters import Traits
from ..chests import ChestDesk
from ..daylife import DayDesk
from ..errands import Errands
from ..executor import Intent
from ..game import GameLink
from ..guide import Guide
from ..incidents import IncidentDesk
from ..initiative import InitiativeDesk
from ..journal import Journal
from ..meetings import Meetings
from ..memory import MemoryStore
from ..perception import PerceptionDesk
from ..sightings import Sightings
from ..whereabouts import Whereabouts

if TYPE_CHECKING:
    from ..budget import Budget
    from ..chronicle import Chronicle
    from ..concerns import Concerns
    from ..crimes import Crimes
    from ..deals import Deals
    from ..dialogue import DialogueManager
    from ..found_traces import FoundTraces
    from ..gamedata import storygraph
    from ..gates import Gates
    from ..gossip import GossipDesk
    from ..interject import Interjections
    from ..knowledge import Knowledge
    from ..persona import PersonaProvider
    from ..places import PlaceBook
    from ..social import Rumors
    from ..storyguard import StoryGuard
    from ..talk import TalkDesk
    from ..trace import TraceWriter
    from ..worldpack import WorldPack

log = logging.getLogger("gothic_ai")


@lru_cache(maxsize=1024)
def _intent_agenda(saved: str) -> str | None:
    return Intent.from_json(saved).agenda


async def native_combat_available(link: GameLink, pilot: BodyPilot | None, npc: str) -> bool:
    """Let acquisition finish before sending native combat that could interrupt it. A refused acquisition
    leaves the native fallback available; an accepted fight stays with its combat provider."""
    npc = npc.upper()
    world_generation = getattr(link, "world_generation", 0)
    closed = getattr(link, "closed", None)
    while True:
        if getattr(link, "world_generation", 0) != world_generation:
            return False
        if closed is not None and closed.is_set():
            return False
        if link.body_owned(npc):
            return False
        if pilot is None:
            return True
        entry = pilot.people.get(npc)
        if (entry is not None and entry.activity == "body") or npc in pilot._claimed_fights:
            return False
        if not pilot.handles(npc):
            return True
        # The dispatcher registers a fight before any acquire request or claim. Checking only the
        # lease or claimed set would let a native command reset that fight during its initial window.
        await asyncio.sleep(0.05)


def start_bodypilot(
    args: argparse.Namespace,
    link: GameLink,
    talk: TalkDesk,
    *,
    bodypilot_cls: type[BodyPilot] = BodyPilot,
) -> BodyPilot | None:
    policy = getattr(args, "body_policy", "engine")
    if not args.neural_body or (policy == "service" and not args.body_url):
        return None
    return bodypilot_cls(
        link,
        args.body_url,
        body_policy=policy,
        max_fights=args.neural_body_max,
        companion=talk.orders.companion,
        unavailable=lambda npc: npc.upper() in talk.attached,
        talking=lambda npc: talk.partner is not None and talk.partner.npc == npc.upper(),
    )


@dataclass
class WorldSubsystem:
    """Owns world pack, perception, sightings, lore, chests, bodies, movement, daylife, planner, bodypilot."""

    world_pack: WorldPack | None = None
    brain: NpcPlanner | None = None
    incidents: IncidentDesk | None = None
    day: DayDesk | None = None
    perception: PerceptionDesk | None = None
    sightings: Sightings | None = None
    chests: ChestDesk | None = None
    bodies: Bodies | None = None
    whereabouts: Whereabouts | None = None
    lore: lore.Lore | None = None
    guide: Guide | None = None
    meetings: Meetings | None = None
    errands: Errands | None = None
    bodypilot: BodyPilot | None = None

    def init_incidents_and_perception(
        self,
        link: GameLink,
        place_book: PlaceBook | None,
        *,
        dialogue: DialogueManager,
        talk: TalkDesk,
        interject: Interjections | None,
        reflexes: Reflexes | None,
        budget: Budget,
        trace: TraceWriter | None,
        get_social: Callable[[], Any],
        knows_hero: Callable[[str], bool],
    ) -> PerceptionDesk:
        assert talk.orders is not None
        # npc's we control: the body's instant reactions (behavioral model) and words for incidents
        self.incidents = IncidentDesk(link, dialogue, reflexes, budget, trace)
        if interject is not None:
            self.incidents.speaks_up_there = interject.covers
        self.incidents.companion = talk.orders.companion
        self.incidents.fighting_ru = talk.orders.fighting_ru
        self.incidents.foe = talk.orders.foe
        # what each npc sees: names for those it knows, a look for strangers (wave 1 step 4)
        perception = self.perception = PerceptionDesk(
            link,
            social=get_social,
            knows_hero=knows_hero,
            places=place_book,
        )
        dialogue.extensions.append(perception)
        talk.orders.view_of = perception.fresh  # a companion sent somewhere looks around there
        dialogue.sight = perception.sight
        talk.view_of = self.incidents.view_of = perception.english
        return perception

    def init_sightings_and_lore(
        self,
        link: GameLink,
        pack: WorldPack,
        place_book: PlaceBook | None,
        *,
        memory: MemoryStore,
        chronicle: Chronicle,
        knowledge: Knowledge | None,
        dialogue: DialogueManager,
        talk: TalkDesk,
        crimes: Crimes | None,
        knows_hero: Callable[[str], bool],
        journal: Journal,
    ) -> None:
        assert self.perception is not None and talk.orders is not None
        perception = self.perception
        # what each npc saw itself: where and how it saw the hero and the people it knows (wave 1 step 6)
        self.sightings = Sightings(
            link,
            memory,
            perception,
            chronicle,
            knows_hero=knows_hero,
            journal=journal,
            crimes=crimes,
        )
        if crimes is not None:
            crimes.sightings = self.sightings
        dialogue.extensions.append(self.sightings)
        # whom it saw lately is its intent's target too, and a companion goes where it saw him (step M2)
        perception.remembered = self.sightings.targets
        talk.orders.last_seen = self.sightings.where_seen
        # where a place or someone is, as the npc knows it: `where` (docs/npc-tools.md М3)
        # who and what is where, as each npc knows it from its dialogs or WorldPack (docs/npc-tools.md М4)
        self.lore = (
            lore.Lore(pack.lore_data, place_book, knowledge, link=link, desk=perception)
            if pack.lore_data is not None
            else None
        )
        if self.lore is not None:
            talk.known_names = {**self.lore.names, **talk.known_names}
            dialogue.extensions.append(self.lore)
        log.info("lore: %s", f"{len(self.lore.facts)} npc's know" if self.lore else "no book of facts")
        self.whereabouts = Whereabouts(
            link, place_book, sightings=self.sightings, desk=perception, lore=self.lore
        )
        dialogue.extensions.append(self.whereabouts)
        self.bodies = Bodies(link)

    def init_chests(
        self,
        args: argparse.Namespace,
        link: GameLink,
        place_book: PlaceBook | None,
        *,
        memory: MemoryStore,
        dialogue: DialogueManager,
        deals: Deals,
        crimes: Crimes | None,
        item_labels: Any | None,
        journal: Journal,
    ) -> ChestDesk | None:
        if args.chests:
            # what lies in its chest, as it knows, and it goes to take it out (docs/npc-tools.md «Сундуки»)
            self.chests = ChestDesk(
                link,
                memory,
                places=place_book,
                journal=journal,
                crimes=crimes,
                item_labels=item_labels,
            )
            dialogue.extensions.append(self.chests)
            deals.in_chests = self.chests.in_chests
        return self.chests

    def init_movement(
        self,
        args: argparse.Namespace,
        link: GameLink,
        pack: WorldPack,
        graph: storygraph.StoryGraph | None,
        place_book: PlaceBook | None,
        *,
        dialogue: DialogueManager,
        talk: TalkDesk,
        chronicle: Chronicle,
        guard: StoryGuard,
        deals: Deals,
        concerns: Concerns,
        gates: Gates | None,
        budget: Budget,
        journal: Journal,
        get_rumors: Callable[[], Rumors | None],
    ) -> list[asyncio.Task[None]]:
        assert talk.orders is not None and self.bodies is not None and self.whereabouts is not None
        tasks: list[asyncio.Task[None]] = []
        if args.lead:
            # it leads the hero to a place, a term of a deal (docs/npc-tools.md, wave 2 step 4)
            self.guide = Guide(
                link,
                dialogue,
                talk,
                place_book,
                guard,
                chronicle,
                whereabouts=self.whereabouts,
                companion=talk.orders.companion,
                journal=journal,
                special_guides=pack.meta.special_guides,
            )
            deals.guide = self.guide
            dialogue.extensions.append(self.guide)
        if args.meet and self.guide is not None:
            # a meeting with the hero, a term of a deal: it is there by the hour (docs/npc-tools.md, step 4)
            self.meetings = Meetings(
                link,
                dialogue,
                talk,
                self.guide,
                chronicle,
                self.bodies,
                budget=budget,
                journal=journal,
            )
            deals.meetings = self.meetings
            dialogue.extensions.append(self.meetings)
            concerns.extra.append(self.meetings.concerns)  # a meeting he did not come to
            tasks.append(asyncio.create_task(self.meetings.run()))  # the game's clock, while one is pending
        if args.errands and self.guide is not None:
            # an npc's goal: go and tell someone of the hero, or take it a thing (docs/npc-tools.md, step 5)
            self.errands = Errands(
                link,
                dialogue,
                talk,
                self.guide,
                chronicle,
                self.bodies,
                rumors=get_rumors,
                graph=graph,
                journal=journal,
            )
            dialogue.extensions.append(self.errands)
            if gates is not None:
                self.errands.gate_news = gates.news
                self.errands.gate_told = gates.told
            concerns.extra.append(self.errands.concerns)  # a thing it was to take and did not
            tasks.append(asyncio.create_task(self.errands.run()))
        return tasks

    def init_day(
        self,
        link: GameLink,
        place_book: PlaceBook | None,
        *,
        rumors: Rumors,
        chronicle: Chronicle,
        guard: StoryGuard,
        talk: TalkDesk,
        journal: Journal,
    ) -> DayDesk:
        assert self.bodies is not None and self.perception is not None
        # what each npc does in its next hour: trips from its everyday concerns (wave 2 step 6); always
        # there, so the deaths the npc's see are written down without the planner too
        self.day = DayDesk(
            link,
            rumors,
            chronicle,
            self.bodies,
            guard,
            self.perception,
            talk,
            place_book,
            journal=journal,
        )
        return self.day

    def init_planner(
        self,
        args: argparse.Namespace,
        link: GameLink,
        place_book: PlaceBook | None,
        personas: PersonaProvider,
        *,
        decider: DeciderClient | None,
        memory: MemoryStore,
        trace: TraceWriter | None,
        budget: Budget,
        journal: Journal,
        dialogue: DialogueManager,
        talk: TalkDesk,
        concerns: Concerns,
        gossip: GossipDesk,
        guard: StoryGuard,
        chronicle: Chronicle,
        crimes: Crimes | None,
        found_traces: FoundTraces | None,
        get_bodypilot: Callable[[], BodyPilot | None],
        set_initiative: Callable[[InitiativeDesk], None],
        planner_cls: type[NpcPlanner] = NpcPlanner,
        builder_cls: type[SituationBuilder] = SituationBuilder,
        traits_cls: type[Traits] = Traits,
        initiative_cls: type[InitiativeDesk] = InitiativeDesk,
    ) -> asyncio.Task[None] | None:
        if decider is None:
            return None
        assert self.perception is not None and self.incidents is not None and self.day is not None

        def agenda_of(npc: str, dlg: DialogueManager = dialogue) -> str | None:
            """What it wants of the hero: the conversation's agenda, else its most pressing concern."""
            saved = memory.intent(dlg.branch, npc) if dlg.branch else None
            agenda = _intent_agenda(saved) if saved else None
            return concerns.current(npc, agenda) or concerns.agenda(npc)

        planner = self.brain = planner_cls(
            decider,
            GameApplier(link, native_body=lambda npc: native_combat_available(link, get_bodypilot(), npc)),
            agenda_of=agenda_of,
            routine_of=link.routine,
            habits_of=personas.habits_of,
            view_of=self.perception.english,
            # each npc's character, from its card (characters.py)
            builder=builder_cls(traits=traits_cls(personas.cards), places=place_book),
            # the new day menu applied, or still asked in shadow beside the old one
            config=PlannerConfig(apply_day=args.apply_day),
            trace=trace,  # its decisions: data for fine-tuning (M5d)
        )
        planner.crime_rooms = crimes is not None
        self.incidents.follow(planner)  # free npc's speak when the moment calls for it
        if found_traces is not None:
            found_traces.follow(planner)  # a free npc decides what to do about a body it found
        talk.planner = planner  # npc's in a conversation are left to it; others overhear
        link.listeners.append(planner.on_message)

        # what the npc wants from the hero, from the conversation, steers it afterwards
        def on_intent(npc: str, intent: Intent) -> None:
            if intent.goal not in {"fight", "flee", "seek_help"}:
                planner.clear_body_intent(npc)
            planner.set_agenda(npc, concerns.current(npc, intent.agenda or None) or concerns.agenda(npc))

        dialogue.on_intent = on_intent
        concerns.on_change.append(lambda npc: planner.set_agenda(npc, agenda_of(npc)))
        # an npc with something on its mind comes up to the hero and speaks first (wave 2 step 1)
        initiative = initiative_cls(
            link,
            dialogue,
            talk,
            planner,
            concerns,
            guard,
            budget,
            chronicle,
            bodies=self.bodies,
            perception=self.perception,
            journal=journal,
        )
        set_initiative(initiative)
        # two talking near the hero: their veto before the initiative's, whose first words wait for them
        gossip.follow(planner, initiative)
        # the day's menus and trips: its veto before the two talking's
        self.day.follow(planner, gossip, initiative)
        if self.meetings is not None:  # an npc on its way to a meeting or waiting there: first veto
            self.meetings.attach_planner(planner)
        if self.errands is not None:  # an npc on an errand
            self.errands.attach_planner(planner)
        return asyncio.create_task(planner.run())

    async def close(self, *, bodypilot: BodyPilot | None = None) -> None:
        pilot = bodypilot if bodypilot is not None else self.bodypilot
        if pilot is not None:
            await pilot.aclose()
            if pilot is self.bodypilot:
                self.bodypilot = None
