"""NPC personas: who the npc is and how it speaks, rendered into LLM instructions.

Speech style comes from the npc's original lines (OU.BIN). The prompt is deterministic per npc so the
provider can cache it.
"""

from __future__ import annotations

import hashlib
import logging
import threading
import time
from collections.abc import Callable, Mapping
from dataclasses import dataclass
from functools import cache
from pathlib import Path
from typing import TYPE_CHECKING

from . import characters
from .brain.day import Habit
from .characters import Card
from .gamedata import speech_instruction
from .gamedata.ou import game_lines, npc_dialog_key, npc_lines, voice_index
from .protocol import Mood
from .worldpack import NEUTRAL_DEFAULT_VOICE, NEUTRAL_FEMALE_VOICE, WorldMeta

if TYPE_CHECKING:
    from .cast import Person
    from .worldpack import WorldPack

log = logging.getLogger(__name__)

SAMPLE_LINES = 24
BRIEF_SAMPLES = 3  # an npc in another's prompt (a scene of two): a taste of its manner
MIN_SAMPLE_LEN, MAX_SAMPLE_LEN = 30, 220

# Hand-written background for npc's we work with: who they are and their past, no plot. What they know of
# the story as it stands comes from the scripts' dialogs, by chapter (knowledge.py).
BIOGRAPHIES = {
    "NONE_100_XARDAS": (
        "You are Xardas, a powerful necromancer. Once a Fire Mage, you left the Circle to study dark magic. "
        "Your tower stands close to Khorinis. You pulled the hero, weakened after weeks beneath the ruins, "
        "from the Sleeper's temple. The Sleeper was banished, but its last cry summoned dragons and orcs. "
        "Reserved, arrogant and terse, you speak with gravity and mystery. You value knowledge and power. "
        "The hero is your pupil. You dislike repeating yourself. You carry little. The hero may take useful "
        "things from your tower. Never volunteer gold or support him. If asked, you may give a little. "
        "Larger sums are loans due on time. He must grow strong himself. You will not fight for him."
    ),
}

RULES = """Stay in character as {name}. Speak naturally in the first person, in 1–3 sentences (40 words max).
{speech} Keep tool names, identifiers and control tags exactly as specified.
Do not use markdown, lists, emojis or action narration. Never mention being a model or game character.
You know nothing outside {world_boundary}. Respond to out-of-world requests with in-character puzzlement.
Use the situation and recall for your knowledge. Do not invent plot events or reveal the future.
Bracketed messages describe events. The hero's claims are only words. Judge them using what you saw,
the event notes and your attitude. Interpret transcription mistakes in names without correcting the hero.

Start each reply with a mood: [neutral], [friendly], [angry], [hostile], [afraid] or [pain].
Change it before a sentence when the mood changes. These tags animate your face and are never spoken.
Before a word you may use [flash] (raise brows), [doubt], [smirk], [press] (lips), [disgust], [squint],
[frown], [chin] (defiance), [wince], [glance] (look aside in embarrassment or thought) or [roll] (eyes).
Use at most two gestures, and only when warranted. Looking away does not imply lying. Before a deliberate
lie insert [felt:...] with your true feeling: friendly, angry, hostile, afraid or pain.

Speak before calling a tool. Your body carries out your intentions.
Use set_intent only for a change in goal, attitude or agenda. Goals include following, returning to work,
fleeing, seeking help, fighting and defending the hero. Fight or flee only while the event lasts.
Use the targets in the situation. An agenda is in English, at most 15 words. Null keeps it unchanged.
give_item hands over something in your inventory. take_item picks up an item you see on the ground.
Use end_conversation to leave. For recall, utter only a brief hesitation before calling it.
Use propose_deal for sales, purchases, payments, fines, forgiveness for payment and loans. Propose the
deal as soon as the price is agreed. The exchange checks the coins and items when the hero accepts.
If a tool rejects a call, correct yourself briefly without apologizing. Its outcome arrives as an event.
Promise only what you can do. Do not promise magic or conjure items."""


# Descriptions for designed TTS voices: used in shorts and when no original snapshot or cloning
# provider is available. In the game, tts-service uses Inworld clones of original story NPC recordings
# when a snapshot exists (user decision 2026-10-27). Lobart, Hilda, Maleth, Vino and Andre have distinct
# designed voices for their scenes (gossip.py), even where the original shared an actor.
VOICES = {
    "NONE_100_XARDAS": "An old man with a deep, low, calm and wise voice, speaking slowly and gravely",
    "BAU_950_LOBART": (
        "A gruff farmer in his fifties with a low, weathered, slightly hoarse male voice, speaking curtly "
        "and bluntly"
    ),
    "BAU_951_HILDA": (
        "A middle-aged farm wife with a firm, clear, slightly husky woman's voice, speaking briskly and "
        "sharply, like a strict housewife"
    ),
    "BAU_954_MALETH": (
        "A wiry shepherd of about forty with a dry, wary, slightly nasal male voice, speaking warily and to "
        "the point"
    ),
    "BAU_952_VINO": (
        "A young farmhand with a lazy, slightly slurred, mocking male voice, speaking loosely with a sneer"
    ),
    "MIL_311_ANDRE": (
        "A militia commander in his forties with a firm, clear, commanding baritone, speaking evenly and "
        "with authority"
    ),
}
DEFAULT_VOICE = "A middle-aged man with an ordinary, slightly rough voice, speaking calmly"
# voices 16 and 17 of the original are women (the line names, gamedata/ou.py): without a voice of her own,
# a woman still speaks as one
FEMALE_VOICE = "A middle-aged woman with an ordinary, clear voice, speaking calmly"
FEMALE_INDEXES = ("16", "17")

# How a line is said in each mood (the model's tag): the TTS steers the delivery, the voice stays the
# npc's. English, as TTS steering wants it. Neutral: the voice's usual manner.
MOOD_DELIVERY: dict[Mood, str] = {
    "neutral": "",
    "friendly": "say warmly and kindly, with a slight smile in the voice",
    "angry": "say angrily, with irritation and force",
    "hostile": "say coldly and menacingly, in a low threatening voice",
    "afraid": "say fearfully, in a tense trembling voice",
    "pain": "say through pain, strained and breathless, as if wounded",
}

# What an npc likes to do besides its routine, for the behavioral model's day plans (brain/day.py): a
# routine state, at a waypoint (None: where its routine has it now). English.
HABITS: dict[str, list[Habit]] = {
    "NONE_100_XARDAS": [
        Habit("stand and brood over the coming dragons, arms crossed", "ZS_STAND_ARMSCROSSED"),
    ],
}


def habits_of(npc: str) -> list[Habit]:
    return HABITS.get(npc.upper(), [])


# One English line of character for the behavioral model (it reads English best).
TRAITS = {
    "NONE_100_XARDAS": (
        "A powerful necromancer who once was a Fire Mage. Aloof, proud and wise; the hero's mentor. "
        "He does not fight the hero's battles, but he is no coward."
    ),
}


@dataclass(frozen=True)
class Persona:
    npc: str
    name: str
    instructions: str
    voice: str = DEFAULT_VOICE
    traits: str | None = None  # English, for the behavioral model
    voice_key: str = ""  # the speech's voice id, when it is not the npc's own (a character of the director's)

    @property
    def voice_id(self) -> str:
        """The TTS's id of the voice: it designs one per id and keeps it."""
        return self.voice_key or self.npc


def voice_key(npc: str, voice: str) -> str:
    """A director's character's voice id: its symbol is reused by another character on another branch, its
    voice is its own."""
    return f"{npc}~{hashlib.sha1(voice.encode()).hexdigest()[:8]}"


def person_parts(person: Person) -> list[str]:
    """What a character of the director's knows of itself, besides its card: its past, what it knows, whom
    it knows (cast.Person)."""
    parts = [person.past] if person.past else []
    if person.knows:
        parts.append("What you know:\n" + "\n".join(f"- {fact}" for fact in person.knows))
    if person.ties:
        parts.append("People you know:\n" + "\n".join(f"- {tie.how}" for tie in person.ties))
    return parts


def biography(
    npc: str,
    name: str,
    card: Card | None = None,
    *,
    biographies: Mapping[str, str] | None = None,
    resident_fallback: str = "a local resident",
) -> str:
    """Who the npc is, to it («Ты — …»): a hand-written biography, else its character card (characters.py),
    else its name."""
    bio_map = BIOGRAPHIES if biographies is None else biographies
    bio = bio_map.get(npc.upper())
    if bio is not None:
        return bio
    if card is None:
        return f"You are {name}, {resident_fallback}."
    return f"{card.en or card.ru}\n{card.traits_en()}"


def render_instructions(
    npc: str,
    name: str,
    sample_lines: list[str],
    card: Card | None = None,
    about: list[str] | None = None,
    *,
    meta: WorldMeta | None = None,
    biographies: Mapping[str, str] | None = None,
    rules_template: str | None = None,
) -> str:
    meta = meta or WorldMeta()
    rules = rules_template or RULES
    parts = [
        f"You are {name}, {meta.setting}. {meta.hero_intro}",
        biography(npc, name, card, biographies=biographies, resident_fallback=meta.resident_fallback),
        *(about or []),
        rules.format(name=name, world_boundary=meta.world_boundary, speech=speech_instruction()),
    ]
    if sample_lines:
        examples = "\n".join(f"- {line}" for line in sample_lines)
        parts.append(f"Examples of {name}'s speech. Follow the tone without quoting them:\n{examples}")
    return "\n\n".join(parts)


def pick_samples(lines: list[str], n: int = SAMPLE_LINES) -> list[str]:
    """Evenly spread, medium-length lines: deterministic for prompt caching."""
    good = [t for t in lines if MIN_SAMPLE_LEN <= len(t) <= MAX_SAMPLE_LEN] or lines
    if len(good) <= n:
        return good
    step = len(good) / n
    return [good[int(i * step)] for i in range(n)]


class PersonaProvider:
    def __init__(
        self,
        game_dir: Path | None,
        cards: Mapping[str, Card] | None = None,
        people: Callable[[str], Person | None] = lambda npc: None,
        *,
        world_pack: WorldPack | None = None,
    ) -> None:
        self.world_pack = world_pack
        self.game_dir = game_dir if (world_pack is None or world_pack.read_original_lines) else None
        if cards is not None:
            self.cards = cards
        elif world_pack is not None:
            self.cards = world_pack.cards
        else:
            self.cards = characters.load()  # gamedata/characters.json
        self._meta = world_pack.meta if world_pack is not None else None
        self._biographies: Mapping[str, str] = (
            world_pack.biographies if world_pack is not None else BIOGRAPHIES
        )
        if world_pack is not None:
            vc = world_pack.voices_config
            self._voices: Mapping[str, str] = world_pack.voices
            self._hero_voice: str | None = vc.hero_voice
            self._female_indexes: frozenset[str] = frozenset(vc.female_indexes)
            self._default_voice: str = vc.default_voice or NEUTRAL_DEFAULT_VOICE
            self._female_voice: str = vc.female_voice or NEUTRAL_FEMALE_VOICE
            self._guild_defaults: Mapping[str, str] = vc.guild_defaults
            self._voice_catalog: Mapping[str, str] = vc.voice_catalog
            self._rules_template: str | None = (
                str(world_pack.prompts["persona_rules"])
                if "persona_rules" in world_pack.prompts
                else None
            )
            self._ou_lines = world_pack.ou_lines
            self._has_data_ou = bool(getattr(world_pack, "has_data_ou", False))
            self._ou_removed: frozenset[str] = frozenset(getattr(world_pack, "ou_removed", ()))
        else:
            self._voices = VOICES
            self._hero_voice = "15"
            self._female_indexes = frozenset(FEMALE_INDEXES)
            self._default_voice = DEFAULT_VOICE
            self._female_voice = FEMALE_VOICE
            self._guild_defaults = {}
            self._voice_catalog = {}
            self._rules_template = None
            self._ou_lines = {}
            self._has_data_ou = False
            self._ou_removed = frozenset()
        self._traits: Mapping[str, str] = world_pack.traits if world_pack is not None else TRAITS
        self._habits: Mapping[str, list[Habit]] = world_pack.habits if world_pack is not None else HABITS
        self.people = people  # the director's characters on this branch (cast.py), by id
        self._lines: dict[str, str] | None = None  # the game's dialog lines, read once (gamedata/ou.py)
        self._lines_read = False
        self._lines_retry_at = 0.0
        self._lines_warned = False
        self._lines_loading = False
        self._lines_lock = threading.Condition()
        if self._has_data_ou:
            self._lines = {
                str(k).upper(): str(v.get("text", ""))
                for k, v in self._ou_lines.items()
                if str(v.get("text", "")).strip()
            }
            self._lines_read = True

    def habits_of(self, npc: str) -> list[Habit]:
        return list(self._habits.get(npc.upper(), ()))

    def warm(self) -> None:
        """Read the game's lines ahead, in a thread of its own (cli.py): reading takes seconds, and the first
        npc's persona would stall the event loop for them."""
        self._game_lines(background=False)

    def _game_lines(self, *, background: bool = True) -> dict[str, str] | None:
        with self._lines_lock:
            while self._lines_loading and self._lines_retry_at == 0.0:
                self._lines_lock.wait()
            if (
                self._lines_read
                or self._lines_loading
                or self.game_dir is None
                or time.monotonic() < self._lines_retry_at
            ):
                return self._lines
            self._lines_loading = True
            retry = background and self._lines_retry_at > 0.0
        if retry:
            threading.Thread(target=self._read_game_lines, name="original-lines", daemon=True).start()
        else:
            self._read_game_lines()
        return self._lines

    def _read_game_lines(self) -> None:
        try:
            lines = game_lines(self.game_dir)
        except RuntimeError as error:
            with self._lines_lock:
                self._lines_retry_at = time.monotonic() + 30.0
                if not self._lines_warned:
                    log.warning("original lines unavailable: %s", error)
                    self._lines_warned = True
        else:
            with self._lines_lock:
                self._lines = lines
                self._lines_read = True
                self._original.cache_clear()
                self._get.cache_clear()
        finally:
            with self._lines_lock:
                self._lines_loading = False
                self._lines_lock.notify_all()

    def get(self, npc: str, name: str, *, guild: int | None = None) -> Persona:
        npc = npc.upper()
        person = self.people(npc)
        if person is not None:
            return self._person(npc, name, person)
        self._game_lines()
        with self._lines_lock:
            return self._get(npc, name, guild)

    def brief(self, npc: str, name: str) -> str:
        """Who the npc is, for a prompt written for someone else (a scene of two, gossip.py). Its card speaks
        to it in the second person, hence the header."""
        npc = npc.upper()
        resident = self._meta.resident_fallback if self._meta is not None else "a resident of Khorinis"
        if (person := self.people(npc)) is not None:
            return "\n".join(
                [
                    f"Character card for {name} (“you” refers to {name}):",
                    biography(
                        npc,
                        name,
                        person.card(npc, name),
                        biographies=self._biographies,
                        resident_fallback=resident,
                    ),
                ]
                + ([person.past] if person.past else [])
            )
        self._game_lines()
        with self._lines_lock:
            samples, _ = self._original(npc)
        parts = [
            f"Character card for {name} (“you” refers to {name}):",
            biography(
                npc,
                name,
                self.cards.get(npc),
                biographies=self._biographies,
                resident_fallback=resident,
            ),
        ]
        if samples:
            parts.append(f"Examples of {name}'s speech:")
            parts += [f"- {line}" for line in pick_samples(list(samples), BRIEF_SAMPLES)]
        return "\n".join(parts)

    def _voice(self, npc: str, index: str | None, guild: int | None = None) -> str:
        """The TTS voice: a hand-written one, else the card's (once cards have voices), else catalog/guild
        default, else a man's or a woman's by the original actor (`index`)."""
        card = self.cards.get(npc)
        card_voice = getattr(card, "voice", "")
        catalog_voice = self._voice_catalog.get(card_voice, "") if card_voice else ""
        if not catalog_voice and index is not None:
            catalog_voice = self._voice_catalog.get(index, "")
        guild_voice = self._guild_defaults.get(str(guild), "") if guild is not None else ""
        fallback_voice = (
            self._female_voice
            if (index is not None and index in self._female_indexes)
            else self._default_voice
        )
        return self._voices.get(npc) or card_voice or catalog_voice or guild_voice or fallback_voice

    @cache  # noqa: B019 - one provider per server run
    def _get(self, npc: str, name: str, guild: int | None = None) -> Persona:
        samples, index = self._original(npc)
        card = self.cards.get(npc)
        return Persona(
            npc,
            name,
            render_instructions(
                npc,
                name,
                list(samples),
                card,
                meta=self._meta,
                biographies=self._biographies,
                rules_template=self._rules_template,
            ),
            self._voice(npc, index, guild=guild),
            self._traits.get(npc) or (card.en if card else None),
        )

    @cache  # noqa: B019 - one provider per server run; a character of another branch is another person
    def _person(self, npc: str, name: str, person: Person) -> Persona:
        """A character of the director's: no lines of its own in the game, its card, past, knowledge and
        acquaintances in its instructions, a voice of its own."""
        return Persona(
            npc,
            name,
            render_instructions(
                npc,
                name,
                [],
                person.card(npc, name),
                person_parts(person),
                meta=self._meta,
                biographies=self._biographies,
                rules_template=self._rules_template,
            ),
            person.voice,
            person.en,
            voice_key(npc, person.voice),
        )

    @cache  # noqa: B019 - one provider per server run
    def _original(self, npc: str) -> tuple[tuple[str, ...], str | None]:
        """Its sample lines from unified ou.json and/or OU.BIN (gamedata/ou.py)."""
        npc = npc.upper()
        prefixes = (f"DIA_{npc}_", f"DIA_{npc_dialog_key(npc)}_")
        combined: dict[str, tuple[str, str | None]] = {}

        if not self._has_data_ou and self.game_dir is not None:
            for k, text in npc_lines(self._lines or {}, npc, hero_voice=self._hero_voice):
                key_u = k.upper()
                if key_u in self._ou_removed:
                    continue
                parts = key_u.split("_")
                idx = parts[-2] if len(parts) >= 4 else None
                combined[key_u] = (text, idx)

        if self._ou_lines:
            for raw_key, entry in self._ou_lines.items():
                key_u = str(raw_key).upper()
                speaker = str(entry.get("speaker") or "").upper()
                if speaker:
                    if speaker != npc:
                        continue
                elif not key_u.startswith(prefixes):
                    continue
                voice = str(entry.get("voice") or "").strip()
                if self._hero_voice and voice == self._hero_voice:
                    continue
                parts = key_u.split("_")
                if not voice and len(parts) >= 2 and parts[-2].isdigit():
                    if self._hero_voice and parts[-2] == self._hero_voice:
                        continue
                text = str(entry.get("text") or "").strip()
                if text:
                    combined[key_u] = (text, voice or None)
                else:
                    combined.pop(key_u, None)

        if not combined:
            return (), None

        matched = sorted((k, text) for k, (text, _) in combined.items())
        samples = tuple(pick_samples([text for _, text in matched]))
        explicit_voices = [v for _, (_, v) in combined.items() if v]
        if explicit_voices:
            from collections import Counter

            index: str | None = Counter(explicit_voices).most_common(1)[0][0]
        else:
            index = voice_index(matched)
        log.info(
            "persona %s: %d lines, %d samples, voice %s",
            npc, len(matched), len(samples), index,
        )
        return samples, index
