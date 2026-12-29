"""Dialogue, talk, combat barks, parley, bounty, mercy, deals, wrath, and social desks facade."""

from __future__ import annotations

import argparse
import asyncio
import base64
import logging
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any

from websockets.exceptions import ConnectionClosed

from ..beasts import BeastDesk
from ..bounty import Bounty
from ..combat_barks import CombatBarks
from ..concerns import Concerns
from ..contracts import symbol_by_name
from ..deals import Deals
from ..dialogue import DialogueManager
from ..dialogue_text import MoodTags, to_game_text, tool_leak
from ..game import GameError, GameLink
from ..gossip import GossipDesk
from ..group import GroupTalk
from ..initiative import InitiativeDesk
from ..interject import Interjections
from ..journal import Journal
from ..llm import Done, Message
from ..mercy import Mercy
from ..orders import Orders
from ..parley import Parley
from ..people_knowledge import PeopleKnowledge
from ..protocol import PROTOCOL_VERSION, GameMessage, ModCatalog, ModFactEntry, NpcReplyCmd, NpcTurn
from ..talk import TalkDesk, fights
from ..wrath import Wrath

if TYPE_CHECKING:
    from ..bodies import Bodies
    from ..brain.reflex import Reflexes
    from ..budget import Budget
    from ..chronicle import Chronicle
    from ..crimes import Crimes
    from ..face_track import FaceVoice
    from ..gamedata import storygraph
    from ..gates import Gates
    from ..llm import LLMBackend
    from ..memory import MemoryStore
    from ..perception import PerceptionDesk
    from ..persona import PersonaProvider
    from ..places import PlaceBook
    from ..social import Rumors
    from ..story import StoryPatches
    from ..storyguard import StoryGuard
    from ..trace import TraceWriter
    from ..tts import TtsClient
    from ..voice import AsrClient
    from ..worldpack import WorldPack


async def run_npc_turns(
    link: GameLink,
    *,
    llm: LLMBackend,
    asr: AsrClient | None,
    tts: TtsClient | None,
    personas: PersonaProvider,
    budget: Budget | None = None,
) -> None:
    """Serve a dedicated game host. Only its connection knows the audience and the turn counter."""
    last_turn = 0
    catalog_generation = link.world_generation
    facts: tuple[ModFactEntry, ...] = ()
    pending: set[asyncio.Task[None]] = set()

    async def answer(turn: NpcTurn, snapshot: tuple[ModFactEntry, ...]) -> NpcReplyCmd:
        text = turn.text
        if turn.pcm is not None:
            if asr is None:
                return NpcReplyCmd(turn=turn.turn, text="", error="asr_unavailable")
            pcm = base64.b64decode(turn.pcm, validate=True)
            if not pcm or len(pcm) % 2 or len(pcm) > 512000:
                return NpcReplyCmd(turn=turn.turn, text="", error="invalid_pcm")
            text = (await asr.recognize(pcm, 16000)).text
        if not text or not text.strip() or len(text.encode()) > 2048:
            return NpcReplyCmd(turn=turn.turn, text="", error="invalid_text")
        persona = personas.get(turn.npc, turn.name)
        if budget:
            budget.note(turn.npc)
        context = (
            f"Participant {turn.participant} (actor {turn.speaker}) addresses you (actor {turn.addressee}). "
            f"Witness participants: {turn.witnesses}. Reply to this speaker in character. "
            "Return only spoken dialogue. Do not mention internal IDs. "
            "React to this speaker using only the facts below. Distinguish reports from direct experience.\n"
            f"{PeopleKnowledge.participant_context(turn.addressee, turn.participant, snapshot)}"
        )
        events = llm.stream(
            instructions=persona.instructions,
            messages=[Message("developer", context), Message("user", text)],
        )
        reply = ""
        async for event in events:
            if isinstance(event, Done):
                reply = to_game_text("".join(p for p in MoodTags().feed(event.text) if isinstance(p, str)))
        if not reply or len(reply.encode()) > 2048 or tool_leak(reply, ()):
            return NpcReplyCmd(turn=turn.turn, text="", error="invalid_reply")
        wav = None
        if tts is not None:
            speech = await tts.speak(reply, persona.voice_id, persona.voice)
            if not speech.wav or len(speech.wav) > 768000:
                return NpcReplyCmd(turn=turn.turn, text="", error="invalid_audio")
            wav = base64.b64encode(speech.wav).decode("ascii")
        return NpcReplyCmd(turn=turn.turn, text=reply, wav=wav)

    async def respond(turn: NpcTurn, generation: int, snapshot: tuple[ModFactEntry, ...]) -> None:
        try:
            async with asyncio.timeout(29):  # Leave a second before the host's deadline.
                reply = await answer(turn, snapshot)
        except Exception as exc:
            logging.getLogger(__name__).warning("NPC turn %d failed (%s)", turn.turn, type(exc).__name__)
            reply = NpcReplyCmd(turn=turn.turn, text="", error="unavailable")
        if generation == link.world_generation and not link.closed.is_set():
            try:
                await link.send(reply)
            except (GameError, ConnectionClosed):
                pass  # The host may have left while a service was answering.

    def receive(msg: GameMessage) -> None:
        nonlocal last_turn, catalog_generation, facts
        if isinstance(msg, ModCatalog):
            catalog_generation = link.world_generation
            facts = tuple(msg.facts)
            return
        if not isinstance(msg, NpcTurn) or msg.turn <= last_turn:
            return
        if not link.hello or link.hello.protocol != PROTOCOL_VERSION or link.hello.client != "coop":
            return
        last_turn = msg.turn
        if len(pending) >= 64:
            return
        # Capture before scheduling. Another snapshot may arrive while voice recognition is pending.
        snapshot = facts if catalog_generation == link.world_generation else ()
        task = asyncio.create_task(respond(msg, link.world_generation, snapshot))
        pending.add(task)
        task.add_done_callback(pending.discard)

    link.listeners.append(receive)
    try:
        # Register before reading the frame immediately following hello, even when both were buffered.
        await link.run()
    finally:
        link.listeners.remove(receive)
        for task in pending:
            task.cancel()
        await asyncio.gather(*pending, return_exceptions=True)


@dataclass
class DialogueSubsystem:
    """Owns conversational state, talk routing, deals, parley, mercy, gossip, and initiative."""

    dialogue: DialogueManager | None = None
    talk: TalkDesk | None = None
    combat_barks: CombatBarks | None = None
    mercy: Mercy | None = None
    interject: Interjections | None = None
    beasts: BeastDesk | None = None
    wrath: Wrath | None = None
    parley: Parley | None = None
    bounty: Bounty | None = None
    deals: Deals | None = None
    concerns: Concerns | None = None
    gossip: GossipDesk | None = None
    initiative: InitiativeDesk | None = None
    group: GroupTalk | None = None

    def init_dialogue_and_talk(
        self,
        args: argparse.Namespace,
        link: GameLink,
        pack: WorldPack,
        place_book: PlaceBook | None,
        personas: PersonaProvider,
        *,
        llm: LLMBackend,
        memory: MemoryStore,
        tts: TtsClient | None,
        journal: Journal,
        trace: TraceWriter | None,
        budget: Budget,
        quick: LLMBackend | None,
        tone_quick: LLMBackend | None,
        face_voice: FaceVoice | None,
        reflexes: Reflexes | None,
    ) -> GroupTalk:
        self.dialogue = DialogueManager(
            link,
            llm,
            personas,
            memory=memory,
            tts=tts,
            journal=journal,
            trace=trace,
            budget=budget,
            quick=quick,
            svm_lines=not args.no_svm_lines,
            face=face_voice,
            world_pack=pack,
        )
        self.dialogue.debug_leak = getattr(args, "debug_leak", None)
        if not args.no_combat_barks or not args.no_mercy:
            self.combat_barks = CombatBarks(self.dialogue, hits=not args.no_combat_barks)
        # the hero talks to the world: whom he speaks to, the conversation, the body meanwhile (M5e)
        self.talk = TalkDesk(
            link,
            self.dialogue,
            reflexes,
            journal=journal,
            trace=trace,
            known_names={npc: card.name for npc, card in personas.cards.items()},
            name_fix=not args.no_name_fix,
        )
        # orders to the hero's companions ("Стой!", "За мной!"): carried out at once, no model call
        self.talk.orders = Orders(link, self.talk, self.dialogue, journal=journal, places=place_book)
        self.dialogue.extensions.append(self.talk.orders)  # places around a companion, go_to
        # talk with several npc's: who takes part, and whose words the others heard (group.py)
        group = self.group = GroupTalk(link, self.dialogue, self.talk)
        self.dialogue.extensions.append(group)
        self.talk.lead = lambda npc: card.lead if (card := personas.cards.get(npc)) is not None else 0
        if reflexes is not None and args.interject:
            # who speaks up after the one the hero spoke to, by character (step B3, on by default)
            interject = Interjections(
                self.dialogue, self.talk, group, reflexes, budget, trace=trace, journal=journal
            )
            interject.view_of = lambda npc: self.talk.view_of(npc) if self.talk is not None else None
            self.interject = interject
        if self.combat_barks is not None:
            self.combat_barks.companion = self.talk.orders.companion
        if args.beasts or args.scenario in {"wolf", "wolf_load"}:
            # wolves hear the tone of his words: they let him pass, run or bite (docs/beasts.md)
            self.beasts = BeastDesk(link, quick=tone_quick, journal=journal, trace=trace)
            self.talk.beasts = self.beasts
        talk_desk = self.talk  # its roster is a new dict each time

        def guild_of(npc: str) -> int | None:
            e = talk_desk.people.get(npc.upper())
            return e.guild if e is not None else None

        self.dialogue.guild_of = guild_of
        orders = self.talk.orders
        # one in a fight near the hero that is not his companion fights him: talked to, it may call it off
        self.dialogue.fights_hero = lambda npc: (
            fights(talk_desk.people.get(npc.upper())) and not orders.companion(npc)
        )
        self.dialogue.on_calm.append(orders.truce)
        return group

    def init_social_extensions(
        self,
        args: argparse.Namespace,
        link: GameLink,
        pack: WorldPack,
        graph: storygraph.StoryGraph | None,
        place_book: PlaceBook | None,
        personas: PersonaProvider,
        *,
        chronicle: Chronicle,
        story: StoryPatches | None,
        perception: PerceptionDesk,
        bodies: Bodies,
        crimes: Crimes | None,
        crime_law_obj: Any | None,
        gates: Gates | None,
        item_labels: Any | None,
        journal: Journal,
        parley_cls: type[Parley] = Parley,
    ) -> list[asyncio.Task[None]]:
        assert self.dialogue is not None and self.talk is not None and self.talk.orders is not None
        talk = self.talk
        orders = talk.orders

        if not args.no_parley:
            self.parley = parley_cls(
                link,
                self.dialogue,
                chronicle,
                perception=perception,
                companion=orders.companion,
                places=place_book,
                lead=talk.lead,
                bodies=bodies,
                talk=talk,
                graph=graph,
                patches=story,
                hail=args.llm != "off"
                or args.scenario is None
                or args.scenario in {"bandit_parley", "bandit_bounty", "road_bandits", "companion"},
                killer_guilds=pack.meta.killer_guilds,
            )
            orders.parley_quiet = self.parley.quiet
            self.dialogue.extensions.append(self.parley)
        if not args.no_bounty and pack.bounty:
            self.bounty = Bounty(
                link, self.dialogue, chronicle, perception=perception, data=pack.bounty,
            )
            self.dialogue.extensions.append(self.bounty)
        if not args.no_mercy:
            self.mercy = Mercy(
                self.dialogue,
                chronicle,
                orders,
                self.parley,
                law=crime_law_obj,
                barks=self.combat_barks,
                places=place_book,
            )
            self.dialogue.extensions.append(self.mercy)
            if self.combat_barks is not None:
                self.combat_barks.silenced = self.mercy.silent
        self.deals = Deals(
            link,
            self.dialogue,
            chronicle,
            journal=journal,
            names=lambda name: symbol_by_name(personas.cards, name),
            item_labels=item_labels,
            things=graph.things_of if graph is not None else None,
            crimes=crimes,
            cover=not args.no_cover and not args.no_crimes,
            cheat=not args.no_npc_cheat and not args.no_crimes,
            cards=personas.cards,
            gates=gates,
            world_pack=pack,
        )
        self.deals.roster = lambda: talk.people
        self.deals.parley = self.parley
        if self.parley is not None:
            deals = self.deals
            self.parley.offer_pending = lambda npc: npc in deals.open
        self.deals.bounty = self.bounty
        self.deals.contracts.roster = lambda: talk.people
        self.dialogue.extensions.append(self.deals)
        # its tasks and their rewards, and what npc's keep in their stash (docs/contracts.md)
        self.dialogue.extensions.append(self.deals.contracts)
        talk.on_talk_end.append(self.deals.end)
        if pack.wraths and (args.wrath or args.scenario == "wrath"):
            # Patron wrath from WorldPack (`ai/wraths.json`), on by default, --no-wrath turns it off
            self.wrath = Wrath(link, self.dialogue, journal=journal, world_pack=pack)
            self.dialogue.extensions.append(self.wrath)
        debts = asyncio.create_task(self.deals.run())  # a debt not paid back by its day is a broken word
        parley_clock = asyncio.create_task(self.parley.run()) if self.parley is not None else None
        # what each npc has on its mind about the hero, and what may come of it (wave 2 step 1)
        self.concerns = Concerns(link, chronicle, self.deals)
        if crimes is not None:
            self.concerns.extra.append(crimes.concerns)
        return [t for t in (debts, parley_clock) if t is not None]

    def init_gossip(
        self,
        link: GameLink,
        pack: WorldPack,
        *,
        rumors: Rumors,
        perception: PerceptionDesk,
        budget: Budget,
        chronicle: Chronicle,
        trust: Any,
        guard: StoryGuard,
        bodies: Bodies,
        trace: TraceWriter | None,
        journal: Journal,
    ) -> GossipDesk:
        assert self.dialogue is not None and self.talk is not None
        # near the hero a retelling is said aloud, in the two's own voices, or seen (wave 2 step 2)
        self.gossip = GossipDesk(
            link,
            self.dialogue,
            self.talk,
            rumors,
            perception,
            budget,
            chronicle,
            trust,
            guard,
            bodies,
            trace=trace,
            journal=journal,
            world_pack=pack,
        )
        return self.gossip

    async def close(self) -> None:
        if self.parley is not None:
            await self.parley.close()
        if self.deals is not None:
            end = getattr(self.deals, "end", None)
            if (
                self.talk is not None
                and end is not None
                and isinstance(getattr(self.talk, "on_talk_end", None), list)
                and end in self.talk.on_talk_end
            ):
                self.talk.on_talk_end.remove(end)
            await self.deals.close()
