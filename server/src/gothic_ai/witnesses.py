"""Asking a witness (docs/npc-tools.md, wave 2 step 3): an npc checks the hero's words by asking someone it
knows what it saw of him.

The hero tells Lobart he was in the city all morning. Lobart did not see him, but Hilda may have. Lobart's
conversational model calls `ask_witness{who, said}`, and code does the rest.

Whom it may ask: the people it knows (whom it meets or has dealings with, its order's people), alive. How
depends on where they are:
- near, within NEAR_CM: it calls them over («иди сюда»), they come, they talk;
- a walk away, within WALK_CM: it goes to them and comes back, as check_claim does;
- far, if they meet by their daily routines: it asks at their next meeting (Tie.occasions). The answer
  comes then as a fact and a remark, with no model call (principle 5: far away, the outcome as a fact).
Plot npc's and those at their posts are neither called over nor walk (storyguard.py), nor is anyone under
our control already (following the hero, held for a job); a far question moves nobody.

What the witness says is code's. Its evidence is what it saw itself (sightings.py) of the day before the
hero's words. Accepted cover deals hide their evidence and supply an alibi; a timid witness who knows
the hero's violence denies seeing anything. Near the hero, the witness answers aloud in its own voice
(one call, within the budget), and the asker reacts (one more).

The answer is a fact, `testimony`: the asker, the witness, the hero's words it asked about and when he said
them, what the witness saw and what it told. Cover changes only `told` and `crime_told`, retaining the
truth and the cover's source in the fact. The asker reads it as a line С1… in «Что тебе рассказали о герое
другие». catch_lie
(sightings.py) takes a С line as it takes a В line: the hero did say those words, and the witness did see
him. Then it is a lie caught «со слов: Хильда», as heavy as one the npc saw with its own eyes (the
author's call, 2026-10-13).

A far answer that saw the hero is also a concern (concerns.py) for CONCERN_MIN: the npc may come up to him
about it (initiative.py), once.
"""

from __future__ import annotations

import asyncio
import inspect
import logging
import re
import time
from collections.abc import Callable, Coroutine, Mapping
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .budget import Budget
from .characters import Card
from .chronicle import Chronicle, Fact
from .concerns import RANK, Concern
from .fear import afraid
from .game import GameDisconnected, GameError, GameLink
from .group import TESTIMONY
from .journal import Journal
from .knowledge import roots
from .llm import Tool, ToolCall
from .npc_cheat import betrayed, keeps
from .people_knowledge import PeopleKnowledge
from .promise_breach import broken_promises, silence_facts
from .protocol import GameMessage, Hello, Loading, Session, Snapshot, WorldLoaded
from .sightings import Sighting, Sightings, Told, heard
from .storyguard import StoryGuard
from .turn import ToolOutcome

if TYPE_CHECKING:
    from .crimes import Crimes
    from .dialogue import Conversation, DialogueManager
    from .perception import PerceptionDesk
    from .social import Social

log = logging.getLogger(__name__)

HERO = "PLAYER"
DAY = 24 * 60
NEAR_CM = 1500  # called over: within earshot of the asker (perception.HEARD_CM)
WALK_CM = 6000  # a walk away: it goes and comes back (vanilla.CHECK_CM)
TALK_CM = 500  # this close they talk where they stand: nobody has to move
COME_CM = 200  # a witness called over comes this close
GO_CM = 400  # the asker goes up to a witness this close (indoors, by a stove, a path may not get closer)
BACK_CM = 300  # the asker comes back to the hero this close
HEARS_CM = 1000  # the hero hears the witness's answer this close (talk.OVERHEAR_CM)
MEET_WITHIN = 2 * DAY  # a far witness must meet the asker within this
TRAIL_MIN = DAY  # what a witness tells of: the day before the hero's words
JUST_MIN = 10  # sightings that began this shortly before his words are the scene at hand, not news
TOLD = 3  # sightings a witness tells of
SHOWN = 3  # testimonies in the situation
KEPT_MIN = 2 * DAY  # older testimonies are not in the situation
CANDIDATES = 4  # near and a walk away, the nearest
FAR = 2  # and far, by their meetings: the farm's people would crowd out the city's
ASKED = 16  # acquaintances asked about in one story_state
ASK_AGAIN_MIN = 60  # the same question to the same witness within this: the old answer
CONCERN_MIN = 12 * 60  # a far answer is on the asker's mind this long
WAIT_S = 20.0  # for the witness's words
STATE_S = 2.5  # story_state in prepare: within the turn's PREPARE_S
TICK_S = 5.0
Token = tuple[int, int, str | None, int]

_DEFAULT_CHRONICLE_FACTS = Chronicle.facts
_DEFAULT_CHRONICLE_ENTRIES_SINCE = Chronicle.entries_since


def _is_default_method(obj: Any, cls: type, name: str, default: Any) -> bool:
    if not isinstance(obj, cls):
        return False
    if getattr(type(obj), name, None) is not default:
        return False
    if name not in obj.__dict__:
        return True
    bound = obj.__dict__[name]
    return getattr(bound, "__self__", None) is obj and getattr(bound, "__func__", None) is default


def _hashable(value: Any) -> bool:
    try:
        hash(value)
    except TypeError:
        return False
    return True


@dataclass
class _WitnessIndex:
    branch: str | None = None
    seq: int = 0
    inquiries_dirty: bool = False
    concerns_dirty: bool = False
    exposed_dirty: bool = False
    npc_crime_dirty: bool = False
    case_dirty: bool = False
    covers_dirty: bool = False
    closed_inquiries: set[Any] = field(default_factory=set)
    open_inquiries: dict[Any, Fact] = field(default_factory=dict)
    dead_npcs: set[str] = field(default_factory=set)
    testimonies_by_npc: dict[str, list[tuple[int, int | None, bool, Fact]]] = field(default_factory=dict)
    last_testimony_seq_by_id: dict[str, int] = field(default_factory=dict)
    far_telling_testimonies: list[tuple[Any, str, int | None, Fact]] = field(default_factory=list)
    covered_testimonies_by_npc: dict[str, list[tuple[Fact, frozenset[str]]]] = field(default_factory=dict)
    covered_testimonies_by_witness: dict[str, list[tuple[int | None, bool, Fact]]] = field(
        default_factory=dict
    )
    initiative_occasions_by_npc: dict[str, set[Any]] = field(default_factory=dict)
    caught_testimonies_by_npc: dict[str, set[Any]] = field(default_factory=dict)
    caught_said_roots_by_npc: dict[str, set[frozenset[str]]] = field(default_factory=dict)
    exposed_pairs: set[tuple[str, Any]] = field(default_factory=set)
    npc_crime_seen_ids_by_witness: dict[str, set[Any]] = field(default_factory=dict)
    npc_crimes_by_id: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    case_known_by_npc: dict[str, set[Any]] = field(default_factory=dict)
    cases_by_target: dict[str, list[Fact]] = field(default_factory=dict)
    applied_cover_deals: set[Any] = field(default_factory=set)
    cover_candidates: list[tuple[bool, Fact]] = field(default_factory=list)
    cover_candidates_by_npc: dict[str, list[tuple[bool, Fact]]] = field(default_factory=dict)
    cover_deals_by_npc: dict[str, list[Fact]] = field(default_factory=dict)
    ordinary_silences_by_pair: dict[tuple[str, str], list[tuple[int, Any]]] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.inquiries_dirty = False
        self.concerns_dirty = False
        self.exposed_dirty = False
        self.npc_crime_dirty = False
        self.case_dirty = False
        self.covers_dirty = False
        self.closed_inquiries.clear()
        self.open_inquiries.clear()
        self.dead_npcs.clear()
        self.testimonies_by_npc.clear()
        self.last_testimony_seq_by_id.clear()
        self.far_telling_testimonies.clear()
        self.covered_testimonies_by_npc.clear()
        self.covered_testimonies_by_witness.clear()
        self.initiative_occasions_by_npc.clear()
        self.caught_testimonies_by_npc.clear()
        self.caught_said_roots_by_npc.clear()
        self.exposed_pairs.clear()
        self.npc_crime_seen_ids_by_witness.clear()
        self.npc_crimes_by_id.clear()
        self.case_known_by_npc.clear()
        self.cases_by_target.clear()
        self.applied_cover_deals.clear()
        self.cover_candidates.clear()
        self.cover_candidates_by_npc.clear()
        self.cover_deals_by_npc.clear()
        self.ordinary_silences_by_pair.clear()

    def ingest(self, seq: int, f: Fact) -> None:
        kind = f.get("fact")
        if not isinstance(kind, str):
            return
        if kind == "inquiry":
            qid = f.get("id")
            if _hashable(qid):
                if qid not in self.closed_inquiries:
                    self.open_inquiries[qid] = f
            else:
                self.inquiries_dirty = True
        elif kind == "inquiry_lapsed":
            qid = f.get("id")
            if _hashable(qid):
                self.closed_inquiries.add(qid)
                self.open_inquiries.pop(qid, None)
            else:
                self.inquiries_dirty = True
        elif kind == "died":
            self.dead_npcs.add(str(f.get("npc", "")).upper())
        elif kind == "testimony":
            qid = f.get("id")
            if _hashable(qid):
                self.closed_inquiries.add(qid)
                self.open_inquiries.pop(qid, None)
            else:
                self.inquiries_dirty = True
            npc_upper = str(f.get("npc", "")).upper()
            try:
                minute: int | None = int(f.get("minute", 0))
            except (TypeError, ValueError):
                minute = None
            about = f.get("about")
            is_hero_about = (str(about or HERO).upper() == HERO) if isinstance(about, str) else True
            self.testimonies_by_npc.setdefault(npc_upper, []).append((seq, minute, is_hero_about, f))
            self.last_testimony_seq_by_id[str(f.get("id", ""))] = seq
            if f.get("tier") == "far" and (f.get("told") or f.get("crime_told")):
                self.far_telling_testimonies.append((qid, npc_upper, minute, f))
            if f.get("cover"):
                npc_raw = f.get("npc")
                if isinstance(npc_raw, str):
                    self.covered_testimonies_by_npc.setdefault(npc_raw, []).append(
                        (f, frozenset(roots(str(f.get("said", "")))))
                    )
                witness_raw = f.get("witness")
                if isinstance(witness_raw, str):
                    self.covered_testimonies_by_witness.setdefault(witness_raw, []).append(
                        (minute, bool(f.get("crime_saw")), f)
                    )
            crime_told = f.get("crime_told", ())
            if isinstance(crime_told, (list, tuple, set)):
                if crime_told:
                    bucket = self.case_known_by_npc.setdefault(npc_upper, set())
                    for cid in crime_told:
                        if _hashable(cid):
                            bucket.add(cid)
                        else:
                            self.case_dirty = True
            elif crime_told:
                self.case_dirty = True
        elif kind == "initiative":
            npc_raw = f.get("npc")
            if isinstance(npc_raw, str):
                occ = f.get("occasion")
                if _hashable(occ):
                    self.initiative_occasions_by_npc.setdefault(npc_raw, set()).add(occ)
                else:
                    self.concerns_dirty = True
        elif kind == "caught":
            npc_raw = f.get("npc")
            if isinstance(npc_raw, str) and f.get("said"):
                tid = f.get("testimony")
                if _hashable(tid):
                    self.caught_testimonies_by_npc.setdefault(npc_raw, set()).add(tid)
                else:
                    self.concerns_dirty = True
                self.caught_said_roots_by_npc.setdefault(npc_raw, set()).add(
                    frozenset(roots(str(f.get("title", ""))))
                )
        elif kind == "exposed":
            npc_raw = f.get("npc")
            if isinstance(npc_raw, str):
                tid = f.get("testimony")
                if _hashable(tid):
                    self.exposed_pairs.add((npc_raw, tid))
                else:
                    self.exposed_dirty = True
        elif kind == "npc_crime_seen":
            w = str(f.get("npc", "")).upper()
            cid = f.get("crime")
            if _hashable(cid):
                self.npc_crime_seen_ids_by_witness.setdefault(w, set()).add(cid)
                self.case_known_by_npc.setdefault(w, set()).add(cid)
            else:
                self.npc_crime_dirty = True
                self.case_dirty = True
        elif kind == "npc_crime_suspected":
            w = str(f.get("npc", "")).upper()
            cid = f.get("crime")
            if _hashable(cid):
                self.case_known_by_npc.setdefault(w, set()).add(cid)
            else:
                self.case_dirty = True
        elif kind == "rumor":
            to = str(f.get("to", "")).upper()
            cid = f.get("crime")
            if _hashable(cid):
                self.case_known_by_npc.setdefault(to, set()).add(cid)
            else:
                self.case_dirty = True
        elif kind in {"crime", "npc_crime"}:
            if kind == "npc_crime":
                cid = f.get("id")
                if _hashable(cid):
                    self.npc_crimes_by_id.setdefault(cid, []).append((seq, f))
                else:
                    self.npc_crime_dirty = True
            victim = f.get("victim")
            owner = f.get("owner")
            if isinstance(victim, str):
                self.cases_by_target.setdefault(victim, []).append(f)
            elif victim is not None and not _hashable(victim):
                self.case_dirty = True
            if isinstance(owner, str) and owner != victim:
                self.cases_by_target.setdefault(owner, []).append(f)
            elif owner is not None and not _hashable(owner):
                self.case_dirty = True
        elif kind == "covered":
            deal = f.get("deal")
            if _hashable(deal):
                self.applied_cover_deals.add(deal)
            else:
                self.covers_dirty = True
            entry = (True, f)
            self.cover_candidates.append(entry)
            self.cover_candidates_by_npc.setdefault(str(f.get("npc", "")).upper(), []).append(entry)
        elif kind == "silenced":
            if not f.get("cover"):
                pair = (str(f.get("npc", "")).upper(), str(f.get("crime")))
                self.ordinary_silences_by_pair.setdefault(pair, []).append((seq, f.get("deal", "")))
        elif kind == "deal":
            npc_upper = str(f.get("npc", "")).upper()
            promise = f.get("cover")
            if isinstance(promise, dict):
                if not _hashable(f.get("deal")):
                    self.covers_dirty = True
                self.cover_deals_by_npc.setdefault(npc_upper, []).append(f)
                entry = (False, f)
                self.cover_candidates.append(entry)
                raw_cover_npc = promise["npc"] if "npc" in promise else f.get("npc")
                self.cover_candidates_by_npc.setdefault(str(raw_cover_npc).upper(), []).append(entry)
            silence_keys = f.get("silence", ())
            if isinstance(silence_keys, (list, tuple, set)):
                deal_str = str(f.get("deal", ""))
                for key in silence_keys:
                    if isinstance(key, str) and key.startswith("crime:"):
                        pair = (npc_upper, key.removeprefix("crime:"))
                        self.ordinary_silences_by_pair.setdefault(pair, []).append((seq, deal_str))


_WITNESS_INDEX: WeakKeyDictionary[Chronicle, _WitnessIndex] = WeakKeyDictionary()


def _sync_witness_index(chronicle: Any) -> _WitnessIndex | None:
    if not (
        _is_default_method(chronicle, Chronicle, "facts", _DEFAULT_CHRONICLE_FACTS)
        and _is_default_method(chronicle, Chronicle, "entries_since", _DEFAULT_CHRONICLE_ENTRIES_SINCE)
    ):
        return None
    idx = _WITNESS_INDEX.get(chronicle)
    if idx is None:
        idx = _WitnessIndex()
        _WITNESS_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    if not entries:
        idx.seq = head
        return idx
    try:
        for seq, fact in entries:
            idx.ingest(seq, fact)
    except BaseException:
        idx.reset(None)
        raise
    idx.seq = head
    return idx


def _link_closed(link: Any) -> bool:
    closed = getattr(link, "closed", None)
    return bool(closed is not None and closed.is_set())


def _world_generation(link: Any) -> int:
    return int(getattr(link, "world_generation", 0) or 0)


async def _wait_stop_or_disconnect(
    link: Any, stop_event: asyncio.Event | None, timeout: float | None
) -> bool:
    """Wait up to `timeout` seconds for stop_event or link.closed; returns True if either fired."""
    waiters: list[asyncio.Future[Any]] = []
    if stop_event is not None:
        waiters.append(asyncio.create_task(stop_event.wait()))
    closed = getattr(link, "closed", None)
    if closed is not None and callable(getattr(closed, "wait", None)):
        wait_call = closed.wait()
        if inspect.isawaitable(wait_call):
            waiters.append(asyncio.ensure_future(wait_call))
    if not waiters:
        if timeout is not None:
            await asyncio.sleep(timeout)
        return False
    try:
        done, pending = await asyncio.wait(waiters, timeout=timeout, return_when=asyncio.FIRST_COMPLETED)
        for task in pending:
            task.cancel()
        if pending:
            await asyncio.gather(*pending, return_exceptions=True)
        return bool(done)
    except asyncio.CancelledError:
        for task in waiters:
            if not task.done():
                task.cancel()
        await asyncio.gather(*waiters, return_exceptions=True)
        raise

ASK = "ask_witness"
HERO_ASK_TOOL = Tool(
    ASK,
    "Check the hero's own words with an acquaintance listed in your situation. Call a nearby witness over, "
    "walk to someone farther away, or ask at your next meeting. Say whom you intend to ask and why, then "
    "call this tool. The answer becomes a testimony row (С1, etc.) usable by catch_lie.",
    {
        "type": "object",
        "properties": {
            "who": {"type": "string", "description": "Name of the witness as listed in your situation"},
            "said": {
                "type": "string",
                "description": "A short verbatim quote of the claim to check",
            },
        },
        "required": ["who", "said"],
        "additionalProperties": False,
    },
)

ASK_TOOL = Tool(
    ASK,
    HERO_ASK_TOOL.description + " Use about to ask what the witness saw of another person.",
    {
        **HERO_ASK_TOOL.parameters,
        "properties": {
            **HERO_ASK_TOOL.parameters["properties"],
            "about": {
                "type": ["string", "null"],
                "description": "Subject name from the situation, or null for the hero",
            },
        },
        "required": ["who", "said", "about"],
    },
)


@dataclass(frozen=True)
class Candidate:
    """Someone the asker may ask, as it is now."""

    npc: str
    name: str
    tier: str  # near | walk | far
    cm: float | None  # how far from the asker
    moves: bool  # may be called over (not a plot npc, not at its post, not under our control)
    meets: int | None = None  # far: the game minute of their next meeting


@dataclass
class Testimony:
    """What a witness told the asker of the hero (the fact `testimony`)."""

    id: str
    npc: str
    name: str
    witness: str
    witness_name: str
    said: str  # the hero's words it asked about
    tier: str
    minute: int  # when it was told
    at: int  # when the hero said those words
    saw: list[Sighting] = field(default_factory=list)
    told: list[Sighting] = field(default_factory=list)
    crime_saw: list[str] = field(default_factory=list)  # actual crime_seen, never rumors or suspicions
    crime_told: list[str] = field(default_factory=list)
    cover: str = ""  # deal id, or fear; saw and crime_saw retain the truth
    vouch: str = ""
    about: str = HERO  # the person asked about; old facts used about as a timestamp
    about_name: str = ""
    gate_claim: str = ""  # code's answer when this witness was named at the gates

    @classmethod
    def of(cls, f: Fact) -> Testimony:
        minute = int(f.get("minute", 0))
        return cls(
            str(f.get("id", "")),
            str(f.get("npc", "")).upper(),
            str(f.get("name", "")),
            str(f.get("witness", "")).upper(),
            str(f.get("witness_name", "")),
            str(f.get("said", "")),
            str(f.get("tier", "")),
            minute,
            int(f.get("at", f.get("about", minute) if not isinstance(f.get("about"), str) else minute)),
            [Sighting.of(r) for r in f.get("saw", [])],
            [Sighting.of(r) for r in f.get("told", [])],
            [str(crime) for crime in f.get("crime_saw", [])],
            [str(crime) for crime in f.get("crime_told", [])],
            str(f.get("cover", "")),
            str(f.get("vouch", "")),
            str(f.get("about") or HERO).upper() if isinstance(f.get("about"), str) else HERO,
            str(f.get("about_name", "")),
            str(f.get("gate_claim", "")),
        )


@dataclass
class Inquiry:
    """A question to a far witness, asked at their next meeting."""

    id: str
    npc: str
    name: str
    witness: str
    witness_name: str
    said: str
    minute: int  # when the hero said it and the asker meant to ask
    meets: int  # their meeting, when it is asked
    about: str = HERO
    about_name: str = ""
    attempts: int = 0


class Witnesses:
    """ask_witness for the conversational model (a TurnExtension); the far questions on the game's clock."""

    _world: int = 0
    _loading: bool = False
    _closed: bool = False
    _seen_world_gen: int = 0
    _stop_event: asyncio.Event | None = None
    _world_invalidated: asyncio.Event | None = None

    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        sightings: Sightings,
        desk: PerceptionDesk,
        chronicle: Chronicle,
        guard: StoryGuard,
        *,
        social: Callable[[], Social | None] = lambda: None,
        budget: Budget | None = None,
        hero_cm: Callable[[str], float | None] = lambda npc: None,
        state_of: Callable[[str], str] = lambda npc: "",
        controlled: Callable[[str], bool] = lambda npc: False,
        partner: Callable[[], str | None] = lambda: None,
        talking: Callable[[str, bool], None] | None = None,
        journal: Journal | None = None,
        crimes: Crimes | None = None,
        cover: bool = True,
        cards: Mapping[str, Card] | None = None,
        people_knowledge: PeopleKnowledge | None = None,
        npc_crimes: bool = True,
        gate_claim: Callable[[str, str, str], Coroutine[Any, Any, str | None]] | None = None,
    ) -> None:
        self.link = link
        self.dialogue = dialogue
        self.sightings = sightings
        self.desk = desk
        self.chronicle = chronicle
        self.guard = guard
        self.social = social
        self.budget = budget
        self.hero_cm = hero_cm  # how far the hero is from an npc (the roster), None: not around
        self.state_of = state_of  # an npc's script state (the roster)
        self.controlled = controlled  # an npc under our control already (attached: following, held)
        self.partner = partner  # whom the hero talks to now (talk.py)
        self.talking = talking  # the planner leaves an npc alone while it talks (planner.talking)
        self.journal = journal or Journal()
        self.crimes = crimes if crimes is not None else sightings.crimes
        self.cover_enabled = cover
        self.npc_crimes_enabled = npc_crimes
        self.gate_claim = gate_claim
        self.all_tools = (ASK_TOOL if npc_crimes else HERO_ASK_TOOL,)
        self.cards = cards if cards is not None else {}
        self.people_knowledge = people_knowledge or PeopleKnowledge(chronicle)
        self.on_change: list[Callable[[str], None]] = []  # an asker whose concerns changed with time
        self.now = 0  # the game's clock as the latest story_state had it (minutes); 0: not known
        self.inquiries: dict[str, Inquiry] = {}  # far questions not asked yet
        self._near: dict[str, list[Candidate]] = {}  # asker -> whom it may ask, from the last prepare
        self._shown: dict[str, dict[str, Told]] = {}  # asker -> exact testimony evidence row, last turn
        self._npc_rows: set[tuple[str, str]] = set()  # NPC testimony cannot catch a hero lie by itself
        self._asking: set[str] = set()  # askers with a question under way
        self._called: set[str] = set()  # ...and the witnesses they asked: each speaks from its testimony only
        self._expired: set[str] = set()  # far answers whose concern is over, notified
        self._world = 0
        self._loading = False
        self._closed = False
        self._seen_world_gen = _world_generation(link)
        self._stop_event = asyncio.Event()
        self._world_invalidated = asyncio.Event()
        sightings.hearsay = self
        link.listeners.append(self._on_message)
        chronicle.on_fact.append(self._on_fact)
        self._load()

    def _token(self) -> Token:
        link = getattr(self, "link", None)
        chronicle = getattr(self, "chronicle", None)
        branch = getattr(chronicle, "branch", None) if chronicle is not None else None
        session_id = id(getattr(link, "session", None)) if link is not None else 0
        return (self._world, _world_generation(link), branch, session_id)

    def _valid(self, token: Token) -> bool:
        return (
            not self._closed
            and not self._loading
            and not _link_closed(getattr(self, "link", None))
            and token[2] is not None
            and self._token() == token
        )

    def _active_sync(self) -> bool:
        if self._closed or self._loading:
            return False
        link = getattr(self, "link", None)
        if link is not None and _link_closed(link):
            return False
        chronicle = getattr(self, "chronicle", None)
        if chronicle is None or (hasattr(chronicle, "branch") and chronicle.branch is None):
            return False
        return True

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._world += 1
        self._seen_world_gen = _world_generation(getattr(self, "link", None))
        prev = getattr(self, "_world_invalidated", None)
        if prev is not None:
            prev.set()
        self._world_invalidated = asyncio.Event()
        self.now = 0
        for attr in ("_near", "_shown", "_npc_rows", "_asking", "_called"):
            coll = getattr(self, attr, None)
            if isinstance(coll, (dict, set)):
                coll.clear()

    def _on_message(self, msg: GameMessage) -> None:
        if self._closed:
            return
        match msg:
            case Hello():
                self._reset_world(loading=False)
            case Loading():
                self._reset_world(loading=True)
            case Session():
                self._reset_world(loading=False)
                self._load()
            case WorldLoaded():
                if self._loading or self._seen_world_gen != _world_generation(getattr(self, "link", None)):
                    self._reset_world(loading=False)

    async def close(self) -> None:
        was_closed = self._closed
        self._closed = True
        if was_closed:
            return
        self._world += 1
        stop_event = getattr(self, "_stop_event", None)
        if stop_event is not None:
            stop_event.set()
        invalidated = getattr(self, "_world_invalidated", None)
        if invalidated is not None:
            invalidated.set()
        self.now = 0
        for attr in ("inquiries", "_near", "_shown", "_npc_rows", "_asking", "_called", "_expired"):
            coll = getattr(self, attr, None)
            if isinstance(coll, (dict, set)):
                coll.clear()
        on_change = getattr(self, "on_change", None)
        if isinstance(on_change, list):
            on_change.clear()
        sightings = getattr(self, "sightings", None)
        if getattr(sightings, "hearsay", None) is self:
            sightings.hearsay = None
        chronicle = getattr(self, "chronicle", None)
        on_fact = getattr(chronicle, "on_fact", None)
        if isinstance(on_fact, list) and self._on_fact in on_fact:
            on_fact.remove(self._on_fact)
        link = getattr(self, "link", None)
        listeners = getattr(link, "listeners", None)
        if isinstance(listeners, list) and self._on_message in listeners:
            listeners.remove(self._on_message)
        dialogue = getattr(self, "dialogue", None)
        extensions = getattr(dialogue, "extensions", None)
        if isinstance(extensions, list) and self in extensions:
            extensions.remove(self)

    async def _await_while_valid(
        self,
        awaitable: Any,
        token: Token,
        timeout: float | None,
        *,
        cancel_target: bool = False,
    ) -> bool:
        if not self._valid(token):
            if inspect.iscoroutine(awaitable):
                awaitable.close()
            return False
        target = asyncio.ensure_future(awaitable)
        waiters: list[asyncio.Future[Any]] = []
        invalidated = getattr(self, "_world_invalidated", None)
        if invalidated is not None:
            waiters.append(asyncio.create_task(invalidated.wait()))
        closed = getattr(getattr(self, "link", None), "closed", None)
        if closed is not None and callable(getattr(closed, "wait", None)):
            wait_call = closed.wait()
            if inspect.isawaitable(wait_call):
                waiters.append(asyncio.ensure_future(wait_call))
        completed: set[asyncio.Future[Any]] = set()
        try:
            completed, _ = await asyncio.wait(
                [target, *waiters],
                timeout=timeout,
                return_when=asyncio.FIRST_COMPLETED,
            )
        finally:
            for task in waiters:
                if not task.done():
                    task.cancel()
            if waiters:
                await asyncio.gather(*waiters, return_exceptions=True)
            if cancel_target and not target.done():
                target.cancel()
                await asyncio.gather(target, return_exceptions=True)
        if target not in completed or not self._valid(token):
            if cancel_target and target in completed and not target.cancelled():
                target.exception()
            return False
        if cancel_target:
            target.result()
        return True

    def _load(self) -> None:
        """The far questions of the branch not asked yet, from its facts."""
        self.inquiries.clear()
        self._near.clear()
        self._shown.clear()
        self._npc_rows.clear()
        self._expired.clear()
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.inquiries_dirty:
            for f in idx.open_inquiries.values():
                q = _inquiry(f)
                if q.about == HERO or self.npc_crimes_enabled:
                    self.inquiries[q.id] = q
            return
        done = {
            f.get("id") for f in self.chronicle.facts() if f.get("fact") in ("testimony", "inquiry_lapsed")
        }
        for f in self.chronicle.facts("inquiry"):
            if f.get("id") not in done:
                q = _inquiry(f)
                if q.about == HERO or self.npc_crimes_enabled:
                    self.inquiries[q.id] = q

    # --- whom it may ask ---------------------------------------------------------------------------

    async def prepare(self, npc: str) -> None:
        token = self._token()
        npc = npc.upper()
        if not self._valid(token):
            return
        self._near[npc] = []  # a prepare cut short offers nobody, not the last turn's list
        try:
            candidates = await self.candidates(npc)
        except (GameError, TimeoutError) as err:
            if not self._valid(token):
                return
            log.info("witnesses of %s: %s", npc, err)
            return
        if not self._valid(token):
            return
        self._near[npc] = candidates

    async def candidates(self, npc: str) -> list[Candidate]:
        """The people it knows that it may ask now, the nearest first, the far ones by their meeting."""
        token = self._token()
        npc = npc.upper()
        if not self._valid(token):
            return []
        social = self.social()
        ties = social.ties.get(npc, {}) if social is not None else {}  # read only: Social.tie() makes ties
        names = dict(social.names) if social is not None else {}
        view = self.desk.view(npc)
        seen = []
        for o in view.sees if view is not None else []:
            if o.kind == "human" and self.desk.knows(npc, o):
                seen.append(o.id.upper())
                names.setdefault(o.id.upper(), o.name)
        idx = _sync_witness_index(self.chronicle)
        dead = (
            idx.dead_npcs
            if idx is not None
            else {str(f.get("npc", "")).upper() for f in self.chronicle.facts("died")}
        )
        known = [n for n in dict.fromkeys([*seen, *sorted(ties)]) if n not in (npc, HERO) and n not in dead]
        if not known:
            return []
        try:
            state = await self.link.story_state(npcs=known[:ASKED], near=npc, timeout=STATE_S)
        except (GameError, TimeoutError):
            if not self._valid(token):
                return []
            raise
        if not self._valid(token):
            return []
        self._clock(state)
        conv = self.dialogue.conversations.get(npc)
        following = conv is not None and conv.intent.goal == "follow_hero"
        walks = self.guard.body(npc, self.state_of(npc)) is None and not following
        out = []
        for other in known[:ASKED]:
            st = (state.get("npcs") or {}).get(other) or {}
            if st.get("state") != "alive":
                continue
            name = st.get("name") or names.get(other) or other
            cm = float(st["distance"]) if st.get("distance") is not None else None
            moves = self.guard.body(other, self.state_of(other)) is None and not self.controlled(other)
            if cm is not None and cm <= NEAR_CM and (moves or cm <= TALK_CM or walks):
                out.append(Candidate(other, name, "near" if moves or cm <= TALK_CM else "walk", cm, moves))
            elif cm is not None and cm <= WALK_CM and walks:
                out.append(Candidate(other, name, "walk", cm, moves))
            elif (tie := ties.get(other)) is not None and self.now:
                # their next meeting: one going on now is no meeting to ask at, they are far apart
                later = tie.occasions(npc, other, self.now + 1, self.now + MEET_WITHIN)
                meets = next((m for m in later if m > self.now + 1), None)
                if meets is not None:
                    out.append(Candidate(other, name, "far", cm, moves, meets))
        close = sorted((c for c in out if c.tier != "far"), key=lambda c: (c.tier != "near", c.cm or 0))
        far = sorted((c for c in out if c.tier == "far"), key=lambda c: c.meets or 0)
        return close[:CANDIDATES] + far[:FAR]

    # --- the conversation (TurnExtension) ----------------------------------------------------------

    def situation(self, npc: str) -> str | None:
        if not self._active_sync():
            return None
        npc = npc.upper()
        parts = []
        near = self._near.get(npc, [])
        if near:
            lines = [
                f"- {c.name} — {self._where(c)}{self._warning(npc, c.npc)}" for c in near
            ]
            parts.append("Acquaintances you can ask about the hero (ask_witness):\n" + "\n".join(lines))
        waiting = [q for q in self.inquiries.values() if q.npc == npc]
        trigger = conv.trigger if (conv := self.dialogue.conversations.get(npc)) is not None else None
        phrase = trigger.content if trigger is not None and trigger.role == "user" else ""
        recent = self.testimonies(npc)
        asked = {q.witness for q in waiting} | {t.witness for t in recent}
        if offered := [c.name for c in _named(near, phrase) if c.npc not in asked]:
            # 2026-10-29 live: on «спроси Ватраса» Lobart said «Встречу Ватраса — спрошу» and called nothing
            parts.append(
                f"The hero suggests asking: {', '.join(offered)}. If you decide to ask, call "
                "ask_witness to carry it out."
            )
        if waiting:
            lines = [
                f"- {q.witness_name} — "
                + (f"about {q.about_name}, " if q.about != HERO else "")
                + f"about the claim «{q.said}» (you meet {self._at(q.meets)})"
                for q in waiting
            ]
            parts.append("Pending questions for your next meeting:\n" + "\n".join(lines))
        shown: dict[str, Told] = {}
        self._npc_rows = {row for row in self._npc_rows if row[0] != npc}
        for t in recent:
            first = len(shown)
            if t.cover:
                shown[f"С{len(shown) + 1}"] = Told(
                    t.witness, t.witness_name, [], self._cover_words(t), t.said, t.id
                )
            # A testimony may include several deeds. Each gets its own evidence row so catch_lie
            # refers to the exact crime, rather than guessing which one the hero denied.
            deeds = self._deeds(t)
            for crime in [str(f["id"]) for f in deeds]:
                shown[f"С{len(shown) + 1}"] = Told(
                    t.witness, t.witness_name, [], self._told(t, crime, deeds=deeds), t.said, t.id, crime
                )
            if t.told or (not deeds and not t.cover):
                shown[f"С{len(shown) + 1}"] = Told(
                    t.witness, t.witness_name, t.told, self._told(t, "", deeds=deeds), t.said, t.id
                )
            if t.about != HERO:
                self._npc_rows.update((npc, sid) for sid in list(shown)[first:])
        self._shown[npc] = shown
        if shown:
            lines = [
                f"- {sid}: {t.words}.{self._warning(npc, t.witness)}" for sid, t in shown.items()
            ]
            subject = "" if any(row[0] == npc for row in self._npc_rows) else " about the hero"
            parts.append(
                f"What others told you{subject} (secondhand):\n"
                + "\n".join(lines)
            )
        return "\n".join(parts) or None

    def _warning(self, npc: str, witness: str) -> str:
        warning = self.people_knowledge.warning(npc, witness)
        return f" {warning}" if warning else ""

    all_tools: tuple[Tool, ...] = (ASK_TOOL,)

    def tools(self, npc: str) -> list[Tool]:
        if not self._active_sync():
            return []
        return list(self.all_tools) if self._near.get(npc.upper()) else []

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name != ASK:
            return None
        token = self._token()
        if not self._valid(token):
            return ToolOutcome("Отклонено: мир сейчас загружается.", "rejected")
        npc = conv.npc
        who = str(call.arguments.get("who", "")).strip()
        said = str(call.arguments.get("said", "")).strip().strip("«»\"' .")
        about, about_name = HERO, ""
        if "about" in call.arguments:
            if not self.npc_crimes_enabled:
                return ToolOutcome("Отклонено: расспросы о других людях выключены.", "rejected")
            if call.arguments["about"] is not None:
                subject = self._subject(npc, str(call.arguments["about"]).strip())
                if subject is None:
                    return ToolOutcome(
                        "Отклонено: about — имя человека из обстановки, кроме героя.", "rejected"
                    )
                about, about_name = subject
        near = self._near.get(npc, [])
        c = _find(near, who)
        if c is None:
            names = ", ".join(c.name for c in near) or "никого"
            return ToolOutcome(
                f"Отклонено: спросить можно только знакомых из обстановки: {names}.", "rejected"
            )
        if not said:
            return ToolOutcome("Отклонено: скажи, какие его слова проверяешь.", "rejected")
        if not heard(conv, said):
            return ToolOutcome(
                "Отклонено: он этого не говорил — проверить можно только его собственные слова.", "rejected"
            )
        if npc in self._asking:
            return ToolOutcome("Отклонено: ты уже ждёшь ответа на свой вопрос.", "rejected")
        if any(q.npc == npc and q.witness == c.npc and q.about == about for q in self.inquiries.values()):
            return ToolOutcome(f"Отклонено: ты уже собирался спросить при встрече: {c.name}.", "rejected")
        if (old := self._asked(npc, c.npc, said, about)) is not None:
            return ToolOutcome(f"Ты уже спрашивал: {self._told(old)}.", "read")
        now = self._now()
        if c.tier == "far":
            q = Inquiry(
                f"{npc}:{c.npc}:{about}:{now}", npc, conv.persona.name, c.npc, c.name, said, now,
                c.meets or 0,
                about, about_name,
            )
            self._inquire(q)
            return ToolOutcome(
                f"Принято: спросишь при встрече ({self._at(q.meets)}): {c.name}; ответ узнаешь потом.",
                "accepted",
            )
        if self.dialogue.speaking(c.npc):
            return ToolOutcome(f"Отклонено: {c.name} сейчас говорит.", "rejected")
        try:
            view = await self.desk.fresh(c.npc)
        except (GameError, TimeoutError):
            view = None
        if not self._valid(token):
            return ToolOutcome("Отклонено: мир изменился, вопрос отменён.", "rejected")
        if view is not None and (why := _busy(view.state, view.body)) is not None:
            return ToolOutcome(f"Отклонено: {c.name} {why}.", "rejected")
        self._asking.add(npc)
        self._called.add(c.npc)
        self.journal.add(
            "ask_witness", npc=npc, name=conv.persona.name, witness=c.npc, tier=c.tier, said=said
        )

        async def job() -> tuple[str, bool]:
            try:
                if not self._valid(token):
                    return "", False
                return await self._ask(conv, c, said, now, about, about_name, token=token)
            finally:
                if self._world == token[0]:
                    self._asking.discard(npc)
                    self._called.discard(c.npc)

        dialogue.after_speech(conv, job)
        how = "окликнешь — подойдёт" if c.tier == "near" else "дойдёшь, спросишь и вернёшься"
        return ToolOutcome(f"Принято: после реплики {how}; ответ придёт ремаркой.", "accepted")

    def recall(self, npc: str, query: str) -> str | None:
        """What it was told of the hero, by whom the query names, or all of it."""
        if not self._active_sync():
            return None
        q = query.lower()
        recent = self.testimonies(npc, KEPT_MIN * 3, 10)
        told = [t for t in recent if t.witness_name.lower()[:4] in q
                or (t.about_name and t.about_name.lower()[:4] in q)]
        hero = any(w in q for w in ("геро", "hero", "bohater"))
        told = told or ([t for t in recent if t.about == HERO] if hero else [])
        if not told:
            return None
        subject = "" if any(t.about != HERO for t in told) else " about the hero"
        return f"What others told you{subject}:\n" + "\n".join(f"- {self._told(t)}" for t in told)

    # --- for sightings.catch_lie (sightings.Hearsay) -----------------------------------------------

    def told(self, npc: str, sid: str) -> Told | None:
        """The testimony behind a С line of the npc's latest situation."""
        if not self._active_sync():
            return None
        npc = npc.upper()
        if (npc, sid) in self._npc_rows:
            return None
        return self._shown.get(npc, {}).get(sid)

    def asking(self, npc: str) -> bool:
        """It waits for the answer to its question (group.py gives it no answer turn meanwhile)."""
        if not self._active_sync():
            return False
        return npc.upper() in self._asking

    def called(self, npc: str) -> bool:
        """It is asked as a witness: it speaks from its testimony cue, not on an answer turn to the asker's
        question said aloud (group.py, interject.py)."""
        if not self._active_sync():
            return False
        return npc.upper() in self._called

    def any(self, npc: str) -> bool:
        """Whether a witness told it of seeing the hero (catch_lie is offered then)."""
        if not self._active_sync():
            return False
        return any(t.about == HERO and (t.told or t.cover or self._deeds(t)) for t in self.testimonies(npc))

    # --- concerns.py -----------------------------------------------------------------------------

    def concerns(self, npc: str) -> list[Concern]:
        """A far answer that saw the hero, not spoken of to him yet: the npc may come up to him about it."""
        if not self._active_sync():
            return []
        npc = npc.upper()
        if not self._now():
            return []  # the clock is not known yet (a load): nothing is fresh or stale
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.concerns_dirty:
            spoken: set[Any] | tuple[Any, ...] = idx.initiative_occasions_by_npc.get(npc, ())
            settled: set[Any] | tuple[Any, ...] = idx.caught_testimonies_by_npc.get(npc, ())
            words: set[frozenset[str]] | tuple[frozenset[str], ...] = idx.caught_said_roots_by_npc.get(
                npc, ()
            )
        else:
            spoken = {f.get("occasion") for f in self.chronicle.facts("initiative") if f.get("npc") == npc}
            caught = [f for f in self.chronicle.facts("caught") if f.get("npc") == npc and f.get("said")]
            settled = {f.get("testimony") for f in caught}
            words = {frozenset(roots(str(f.get("title", "")))) for f in caught}
        out = []
        for t in self.testimonies(npc, CONCERN_MIN):
            key = f"witness:{t.id}"
            if (t.about != HERO or t.tier != "far" or not (t.told or self._deeds(t))
                    or key in spoken or t.id in settled):
                continue
            if frozenset(roots(t.said)) in words:
                continue  # caught for those words by what it saw itself
            ru = f"{self._told(t)} — а он говорил тебе «{t.said}»"
            en = "tell the hero what a witness saw of him; he may have lied to you"
            out.append(Concern(key, npc, RANK["witness"], en, ru))
        return out

    # --- asking -----------------------------------------------------------------------------------

    async def _ask(
        self,
        conv: Conversation,
        c: Candidate,
        said: str,
        at: int,
        about: str = HERO,
        about_name: str = "",
        *,
        token: Token | None = None,
    ) -> tuple[str, bool]:
        """Near: it calls the witness over; a walk: it goes to the witness and back. Then the witness tells
        what it saw (aloud, if the hero hears) and the asker reacts."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return "", False
        npc, name = conv.npc, conv.persona.name
        held = await self.dialogue.borrow_body(conv, "witness")
        if not self._valid(token):
            if held:
                self.dialogue.return_body(conv, "witness")
            return "", False
        wconv = self.dialogue.open(c.npc, c.name)
        wheld = False
        t: Testimony | None = None
        if self.talking is not None:
            self.talking(c.npc, True)
        try:
            if c.tier == "walk":
                if not held:
                    return "Ты не смог отойти: ты занят", False
                failed = await self._act(npc, "go_to_npc", npc=c.npc, radius=GO_CM)
                if not self._valid(token):
                    return "", False
                if failed:
                    cm = await self._cm(npc, c.npc)
                    if not self._valid(token):
                        return "", False
                    if cm is None or cm > NEAR_CM:
                        await self._act(npc, "go_to_npc", npc=HERO, radius=BACK_CM)
                        if not self._valid(token):
                            return "", False
                        return f"Ты не дошёл ({failed}): {c.name}", False  # out of call: nobody to ask
            elif held:
                await self._act(npc, "turn_to", npc=c.npc)
                if not self._valid(token):
                    return "", False
                await self._act(npc, "play_ani", name="T_COMEOVERHERE")
                if not self._valid(token):
                    return "", False
            if c.tier == "near" and c.moves and (c.cm or 0) > TALK_CM:
                wheld = await self.dialogue.borrow_body(wconv, "witness")
                if not self._valid(token):
                    return "", False
                if wheld:
                    await self._act(c.npc, "go_to_npc", npc=npc, radius=COME_CM)
                    if not self._valid(token):
                        return "", False
            if wheld:
                await self._act(c.npc, "turn_to", npc=npc)
            else:
                await self._soft(c.npc, "turn_to", npc=npc)
            if not self._valid(token):
                return "", False
            try:
                t = await self._testify(
                    None, npc, name, c.npc, c.name, said, c.tier, at, about, about_name, token=token
                )
            except (GameError, TimeoutError) as err:
                if isinstance(err, GameDisconnected) or not self._valid(token):
                    return "", False
                log.info("witness %s: no answer: %s", c.npc, err)
                if c.tier == "walk":
                    await self._act(npc, "go_to_npc", npc=HERO, radius=BACK_CM)
                    if not self._valid(token):
                        return "", False
                return f"Ты не смог получить ответ: {c.name}. Слова героя пока не проверены.", False
            if t is None or not self._valid(token):
                return "", False
            await self._speak(wconv, t, token=token)
            if not self._valid(token):
                return "", False
            if c.tier == "walk":
                await self._act(npc, "go_to_npc", npc=HERO, radius=BACK_CM)
                if not self._valid(token):
                    return "", False
        finally:
            valid = self._valid(token)
            # the hero turned to the witness: talk.py has it now
            spoken_to = valid and self.partner() == c.npc
            try:
                try:
                    if wheld:
                        try:
                            if spoken_to:
                                # held on, for the conversation
                                await self.dialogue.borrow_body(wconv, "listen")
                        finally:
                            self.dialogue.return_body(wconv, "witness")
                finally:
                    if self.talking is not None and not spoken_to:
                        self.talking(c.npc, False)
            finally:
                if held:
                    try:
                        if self._valid(token) and c.tier == "near":
                            await self._act(npc, "turn_to", npc=HERO)
                    finally:
                        self.dialogue.return_body(conv, "witness")
        if t is None or not self._valid(token):
            return "", False
        # the reaction is a turn of its own, not pending: a cue left for another turn loses catch_lie
        deadline = time.monotonic() + WAIT_S
        while (reply := conv.reply) is not None and not reply.done() and reply is not asyncio.current_task():
            if not self._valid(token):
                return "", False
            if (left := deadline - time.monotonic()) <= 0:
                break
            await self._await_while_valid(reply, token, left, cancel_target=False)
        if not self._valid(token):
            return "", False
        self._react(npc, t)
        return "", True

    async def _speak(self, wconv: Conversation, t: Testimony, *, token: Token | None = None) -> None:
        """The witness says what it saw, if the hero is there to hear it, it is not in a turn of its own and
        the budget allows. Cut off by the hero, it is over: the asker still hears the answer."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        if (cm := self.hero_cm(t.witness)) is None or cm > HEARS_CM:
            return
        if self.dialogue.speaking(wconv.npc):
            return  # its own turn: event_turn would leave the cue to its next one
        if self.budget is not None and not self.budget.allow(t.witness):
            return
        # no «без доспеха» here: the witness would say it aloud, and a bare hero is nothing to tell
        saw = "; ".join(self.sightings.words(s, t.minute, bare=False) for s in t.told)
        if self.crimes is not None or t.about != HERO:
            deeds = "; ".join(self._describe(t, f) for f in self._deeds(t))
            saw = "; ".join(part for part in (saw, deeds) if part)
        subject = t.about_name if t.about != HERO else "the hero"
        missing = ("you did not see this person then" if t.about != HERO
                   else "you did not see him in the preceding day")
        cue = (
            f"[{t.name} asks you about {subject}. The hero said «{t.said}». What you saw: {saw or missing}. "
            "Reply briefly in character to the asker, based only on what you personally saw.]"
        )
        if t.cover:
            decision = (
                "You fear the hero. Say you saw nothing."
                if t.cover == "fear"
                else f"You promised to cover for him. Vouch for him in these terms: «{t.vouch}»."
                if t.vouch
                else "You promised to cover for him. Say you saw nothing."
            )
            cue = (
                f"[{t.name} asks you about the hero's words «{t.said}». {decision} "
                + (f"Other observations you may share: {saw}. " if saw else "")
                + "Reply briefly in character to the asker.]"
            )
        if t.gate_claim:
            cue = (
                f"[{t.name} asks you about the hero's claim at the gate: «{t.said}». "
                f"Established fact: {t.gate_claim}. Confirm only what is established and deny false claims. "
                "Reply briefly in character.]"
            )
        # a free witness answers on the move; one held for this stands and talks
        task = self.dialogue.event_turn(
            wconv.npc, cue, overlay=not self.controlled(wconv.npc), tools=(), kind=TESTIMONY, to=t.npc
        )
        if task is None:
            return
        done = await self._await_while_valid(task, token, WAIT_S, cancel_target=False)
        if not self._valid(token):
            return
        if not done:
            log.info("witness %s: its words took too long", wconv.npc)
            return
        if not task.cancelled() and (err := task.exception()) is not None:
            log.info("witness %s: %s", wconv.npc, err)  # retrieved: a failed turn is no reason to stop
        try:
            if wconv.voice is not None:
                joined = await self._await_while_valid(wconv.voice.join(), token, WAIT_S, cancel_target=True)
                if not self._valid(token):
                    return
                if not joined:
                    log.info("witness %s: its words took too long", wconv.npc)
                    return
            await _until(
                lambda: not self.dialogue.speaking(wconv.npc) or not self._valid(token),
                WAIT_S,
                invalidated=getattr(self, "_world_invalidated", None),
                link=getattr(self, "link", None),
            )
        except TimeoutError:
            if self._valid(token):
                log.info("witness %s: its words took too long", wconv.npc)

    def _react(self, npc: str, t: Testimony) -> None:
        """The asker hears the answer: whether it contradicts the hero is its own judgment."""
        if not self._active_sync():
            return
        cue = (
            f"[Witness report: {self._told(t)}. Compare the testimony rows (С1, etc.) with the hero's "
            f"words «{t.said}». Decide what to tell him. If you judge it a lie, use catch_lie with the "
            "corresponding row ID. If you believe him, use set_intent. Words alone do not record a lie.]"
        )
        if t.about != HERO:
            cue = (
                f"[Report about {t.about_name}: {self._told(t)}. Refer to the testimony rows (С1, etc.). "
                "Decide whom to hold responsible and what to tell the hero.]"
            )
        if t.gate_claim:
            cue = (
                f"[Witness report: {self._told(t)}. The claim at the gate has been verified and its "
                "consequences applied. Decide what to tell the hero.]"
            )
        if self.budget is None or self.budget.allow(npc):
            tools = ("set_intent",) if t.gate_claim else (
                "catch_lie" if t.about == HERO else "blame", "set_intent"
            )
            # it must decide by a call: in 2026-10-29 live runs Lobart said «врёшь» and called nothing
            self.dialogue.event_turn(npc, cue, tools=tools, kind="witness", act=True)
        else:
            self.dialogue.note(npc, cue.strip("[]"))

    async def _testify(
        self, id: str | None, npc: str, name: str, witness: str, wname: str, said: str, tier: str, at: int,
        about: str = HERO, about_name: str = "", *, token: Token | None = None,
    ) -> Testimony | None:
        """What the witness tells: its own evidence before the hero's words (`at`). The fact,
        and both remember. `id`: the far question's, else a new one. None on load or disabled NPC testimony.
        """
        token = self._token() if token is None else token
        if not self._valid(token):
            return None
        if about != HERO and not self.npc_crimes_enabled:
            return None
        state = await self._state()
        if not self._valid(token):
            return None  # another world: this answer belongs to none of its facts
        now = self._now()
        at = at or now
        about = about.upper()
        saw = _trail(self.sightings.hero_trail(witness), at) if about == HERO else []
        t = Testimony(
            id or f"{npc}:{witness}:{about}:{now}", npc, name, witness, wname, said, tier, now, at, saw,
            about=about, about_name=about_name,
        )
        if about == HERO and self.gate_claim is not None:
            t.gate_claim = await self.gate_claim(witness, npc, said) or ""
            if not self._valid(token):
                return None
        t.told = list(saw)
        if self.crimes is not None and about == HERO:
            deeds = [
                f
                for f in reversed(self.crimes.seen(witness))
                if at - TRAIL_MIN <= _crime_minute(f) <= at
            ][:TOLD]
            t.crime_saw = [str(f["id"]) for f in deeds]
            silent = {str(k.crime["id"]) for k in self.crimes.known(witness) if k.silenced}
            t.crime_told = [crime for crime in t.crime_saw if crime not in silent]
        if about != HERO:
            self._npc_evidence(t)
        elif self.cover_enabled and not t.gate_claim:
            self._cover(t)
        crime_excuses = {}
        if self.crimes is not None and about == HERO:
            for crime_id in t.crime_told:
                if crime := self.crimes.crime(crime_id):
                    # Recording knowledge synchronously changes attitudes and informs the law.
                    self.crimes.learn_side(npc, crime)
                if self.crimes.side(witness, crime_id) is not None:
                    crime_excuses[crime_id] = {
                        **self.crimes.excuse(witness, crime_id), "excuse_by_name": wname,
                    }
        self.chronicle.record(
            {
                "fact": "testimony",
                "id": t.id,
                "npc": npc,
                "name": name,
                "witness": witness,
                "witness_name": wname,
                "said": said,
                "tier": tier,
                "at": at,
                **({"about": about, "about_name": about_name} if about != HERO else {}),
                "saw": [s.record() for s in t.saw],
                "told": [s.record() for s in t.told],
                **({"crime_saw": t.crime_saw, "crime_told": t.crime_told} if t.crime_saw else {}),
                **({"crime_excuses": crime_excuses} if crime_excuses else {}),
                **({"cover": t.cover, "vouch": t.vouch} if t.cover else {}),
                **({"gate_claim": t.gate_claim} if t.gate_claim else {}),
                "minute": now,
                **({"day": int(state["day"])} if "day" in state else {}),
            }
        )
        if about == HERO:
            self._betrayal(t)
        self.journal.add("testimony", npc=npc, name=name, witness=witness, saw=len(t.saw), tier=tier)
        self.dialogue.remember(
            witness, wname,
            f"{name} asked you about {about_name or 'the hero'}. The hero said «{said}»",
        )
        if tier == "far":
            self.dialogue.remember(npc, name, f"You asked at your meeting: {self._told(t)}")
        return t

    def _subject(self, npc: str, who: str) -> tuple[str, str] | None:
        """Resolve a named human, including one absent from the current view; never the hero."""
        if not who or who.upper() in {HERO, "HERO", "PC_HERO"} or who.lower() in {"герой", "героя", "я"}:
            return None
        social = self.social()
        names = dict(social.names) if social is not None else {}
        names.update({key: card.name for key, card in self.cards.items()})
        if view := self.desk.view(npc):
            names.update({o.id.upper(): o.name for o in view.sees if o.kind == "human"})
        people = [Candidate(key.upper(), name, "", None, False)
                  for key, name in names.items() if key.upper() not in {HERO, "HERO", "PC_HERO"}]
        person = _find(people, who)
        return (person.npc, person.name) if person else None

    def _npc_seen(self, witness: str) -> list[Fact]:
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.npc_crime_dirty:
            seen = idx.npc_crime_seen_ids_by_witness.get(witness)
            if not seen:
                return []
            matched = [entry for cid in seen for entry in idx.npc_crimes_by_id.get(cid, ())]
            matched.sort(key=lambda pair: pair[0])
            return [f for _, f in matched]
        seen_ids = {
            f.get("crime")
            for f in self.chronicle.facts("npc_crime_seen")
            if str(f.get("npc", "")).upper() == witness
        }
        return [f for f in self.chronicle.facts("npc_crime") if f.get("id") in seen_ids]

    def _case(self, t: Testimony) -> Fact | None:
        """The asker's known case the words concern. Hidden crimes do not narrow a witness's answer."""
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.case_dirty:
            candidates = idx.cases_by_target.get(t.npc)
            if not candidates:
                return None
            known: set[Any] = set(idx.case_known_by_npc.get(t.npc, ()))
            known.update(
                k.key.removeprefix("npc_crime_seen:")
                for k in self.people_knowledge.of(t.npc)
                if k.key.startswith("npc_crime_seen:")
            )
            if self.crimes is not None:
                known.update(k.crime["id"] for k in self.crimes.known(t.npc))
            cases = [f for f in candidates if f.get("id") in known and _crime_minute(f) <= t.at]
        else:
            facts = self.chronicle.facts()
            known = {
                f.get("crime")
                for f in facts
                if str(f.get("npc", "")).upper() == t.npc
                and f.get("fact") in {"npc_crime_seen", "npc_crime_suspected"}
            }
            known.update(
                f.get("crime")
                for f in facts
                if f.get("fact") == "rumor" and str(f.get("to", "")).upper() == t.npc
            )
            known.update(
                crime
                for f in facts
                if f.get("fact") == "testimony" and str(f.get("npc", "")).upper() == t.npc
                for crime in f.get("crime_told", [])
            )
            known.update(
                k.key.removeprefix("npc_crime_seen:")
                for k in self.people_knowledge.of(t.npc)
                if k.key.startswith("npc_crime_seen:")
            )
            if self.crimes is not None:
                known.update(k.crime["id"] for k in self.crimes.known(t.npc))
            cases = [
                f
                for f in facts
                if f.get("fact") in {"crime", "npc_crime"}
                and f.get("id") in known
                and t.npc in {f.get("victim"), f.get("owner")}
                and _crime_minute(f) <= t.at
            ]
        words = roots(t.said)
        return max(cases, key=lambda f: (
            str(f.get("id", "")).lower() in t.said.lower(),
            len(words & roots(str(f.get("item_name") or f.get("item") or ""))),
            _crime_minute(f),
        ), default=None)

    def _npc_evidence(self, t: Testimony) -> None:
        case = self._case(t)
        lo, hi = (_crime_minute(case) - 60, _crime_minute(case) + 60) if case else (t.at - TRAIL_MIN, t.at)
        hi = min(hi, t.at)  # nothing observed after the words being checked
        t.saw = [s for s in reversed(self.sightings.mind(t.witness).sightings)
                 if s.who == t.about and not s.trace_kind and s.end >= lo and s.start <= hi][:TOLD]
        t.told = list(t.saw)
        t.crime_saw = [str(f["id"]) for f in reversed(self._npc_seen(t.witness))
                       if f.get("culprit") == t.about and lo <= _crime_minute(f) <= hi][:TOLD]
        t.crime_told = list(t.crime_saw)

    def _describe(self, t: Testimony, crime: Fact) -> str:
        if t.about == HERO and self.crimes is not None:
            return self.crimes.describe(crime)
        if self.crimes is not None:
            description = self.crimes.describe(crime)
            return f"{t.about_name} {description.removeprefix('the hero ')} (deed {crime['id']})"
        victim = "на тебя" if crime.get("victim") == t.npc else "на другого человека"
        item = str(crime.get("item_name") or crime.get("item") or "чужую вещь")
        where = " из твоего сундука" if crime.get("chest") and crime.get("owner") == t.npc else ""
        action = f"взял {item}{where}" if crime.get("kind") == "theft" else f"напал {victim}"
        return f"{t.about_name} {action} ({self._day(_crime_minute(crime), t.minute)}; дело {crime['id']})"

    def _npc_told(
        self, t: Testimony, crime: str | None, now: int, *, deeds: list[Fact] | None = None
    ) -> str:
        parts = []
        if crime != "":
            src = self._deeds(t) if deeds is None else deeds
            matched = [f for f in src if not crime or f["id"] == crime]
            if matched:
                parts.append("witnessed firsthand: " + "; ".join(self._describe(t, f) for f in matched))
        if not crime:
            parts.extend(f"saw {t.about_name} — {self.sightings.words(s, now)}" for s in t.told)
        what = "; ".join(parts) or f"did not see {t.about_name} then"
        return f"{t.witness_name}, {self._day(t.minute, now)}, about {t.about_name}: {what}"

    def _cover(self, t: Testimony) -> None:
        """Accepted promises, then fear. Neither changes the witness's actual evidence."""
        covers = []
        for f in self._covers(t.witness):
            if str(f.get("npc", "")).upper() != t.witness:
                continue
            day = f.get("day")
            crime = self.crimes.crime(str(f.get("crime", ""))) if self.crimes is not None else None
            day_matches = day is not None and (
                int(day) * DAY <= t.at and (int(day) + 1) * DAY > t.at - TRAIL_MIN
            )
            crime_matches = crime is not None and (
                _crime_minute(crime) - 60 <= t.at
                and _crime_minute(crime) + 60 >= t.at - TRAIL_MIN
            )
            if day_matches or crime_matches:
                covers.append(f)
        if covers:
            # Several promises may hide different evidence. The latest supplies the spoken alibi.
            t.cover = str(covers[-1]["deal"])
            t.vouch = str(covers[-1].get("vouch", ""))
            for f in covers:
                crime_id = str(f.get("crime", ""))
                t.crime_told = [c for c in t.crime_told if c != crime_id]
                crime = self.crimes.crime(crime_id) if self.crimes is not None else None
                places = (self.crimes.places if self.crimes is not None else None) or self.desk.places
                place = places.of(crime.get("waypoint")) if places is not None and crime else None
                at = _crime_minute(crime) if crime else 0

                t.told = [s for s in t.told if not _covered(s, f.get("day"), place.id if place else "", at)]
        elif self._afraid(t.witness):
            t.cover = "fear"
            t.told = []
            t.crime_told = []

    def _afraid(self, npc: str) -> bool:
        return afraid(npc, self.cards, self.crimes, courage=2)

    def _covers(self, npc: str | None = None) -> list[Fact]:
        """Read kept promises from both their applied facts and the original accepted deal."""
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.covers_dirty:
            candidates = (
                idx.cover_candidates
                if npc is None
                else idx.cover_candidates_by_npc.get(npc.upper(), ())
            )
            covers: list[Fact] = []
            for is_covered, f in candidates:
                if not is_covered and f.get("deal") in idx.applied_cover_deals:
                    continue
                if not keeps(self.chronicle, str(f.get("deal", "")), "cover"):
                    continue
                if is_covered:
                    covers.append(f)
                else:
                    covers.append({"npc": f.get("npc"), "deal": f.get("deal"), **f["cover"]})
            return covers
        facts = self.chronicle.facts()
        applied = {f.get("deal") for f in facts if f.get("fact") == "covered"}
        npc_upper = npc.upper() if npc is not None else None
        covers = []
        for f in facts:
            if not keeps(self.chronicle, str(f.get("deal", "")), "cover"):
                continue
            if f.get("fact") == "covered":
                if npc_upper is None or str(f.get("npc", "")).upper() == npc_upper:
                    covers.append(f)
            elif (
                f.get("fact") == "deal"
                and isinstance(f.get("cover"), dict)
                and f.get("deal") not in applied
            ):
                merged = {"npc": f.get("npc"), "deal": f.get("deal"), **f["cover"]}
                if npc_upper is None or str(merged.get("npc", "")).upper() == npc_upper:
                    covers.append(merged)
        return covers

    def cover_stakes(self, npc: str) -> float:
        """Deception stakes for `npc` from active cover promises or recent covered testimonies."""
        if not self.cover_enabled:
            return 0.0
        stakes = 0.0
        now = self._now()
        idx = _sync_witness_index(self.chronicle)
        if idx is not None:
            for minute, has_crime_saw, fact in idx.covered_testimonies_by_witness.get(npc, ()):
                if not now or now - (
                    minute if minute is not None else int(fact.get("minute", 0))
                ) <= KEPT_MIN:
                    stakes = max(stakes, 1.5 if has_crime_saw else 1.0)
        else:
            for fact in self.chronicle.facts("testimony"):
                if (
                    fact.get("witness") == npc
                    and fact.get("cover")
                    and (not now or now - int(fact.get("minute", 0)) <= KEPT_MIN)
                ):
                    stakes = max(stakes, 1.5 if fact.get("crime_saw") else 1.0)
        for cover in self._covers(npc):
            if cover.get("npc") == npc:
                stakes = max(stakes, 1.5 if cover.get("crime") else 1.0)
        return stakes

    def _betrayal(self, t: Testimony) -> None:
        """Only evidence actually disclosed reveals a broken silence or cover in the Chronicle."""
        deals = {
            str(f.get("deal", ""))
            for crime in t.crime_told
            for f in broken_promises(
                self.chronicle, t.witness, crime=crime, cover=self.cover_enabled, at=t.minute,
            )
        }
        if self.cover_enabled:
            idx = _sync_witness_index(self.chronicle)
            cover_deals = (
                idx.cover_deals_by_npc.get(t.witness, ())
                if idx is not None
                else self.chronicle.facts("deal")
            )
            for f in cover_deals:
                promise = f.get("cover")
                deal = str(f.get("deal", ""))
                if (
                    str(f.get("npc", "")).upper() != t.witness
                    or not isinstance(promise, dict) or keeps(self.chronicle, deal, "cover")
                ):
                    continue
                crime = self.crimes.crime(str(promise.get("crime", ""))) if self.crimes else None
                places = (self.crimes.places if self.crimes else None) or self.desk.places
                place = places.of(crime.get("waypoint")) if places is not None and crime else None
                at = _crime_minute(crime) if crime else 0
                if any(
                    _covered(s, promise.get("day"), place.id if place else "", at)
                    for s in t.told
                ):
                    deals.add(deal)
        for deal in deals:
            betrayed(self.chronicle, t.witness, deal, "testified", t.npc)

    def _on_fact(self, f: Fact) -> None:
        """Catching the same words by another route also reveals the covering witness."""
        if not self._active_sync():
            return
        if not self.cover_enabled or f.get("fact") != "caught" or not f.get("said"):
            return
        npc = str(f.get("npc", "")).upper()
        words = roots(str(f.get("title", "")))
        if not words:
            return
        by = f.get("quest", "")
        idx = _sync_witness_index(self.chronicle)
        if idx is not None and not idx.exposed_dirty:
            candidates = list(idx.covered_testimonies_by_npc.get(npc, ()))
            for fact, said_roots in candidates:
                if not words <= said_roots:
                    continue
                t = Testimony.of(fact)
                lied = (
                    bool(t.vouch)
                    or any(s.record() not in [r.record() for r in t.told] for s in t.saw)
                    or bool(set(t.crime_saw) - set(t.crime_told))
                )
                if not lied or f.get("testimony") == t.id:
                    continue
                idx = _sync_witness_index(self.chronicle)
                if idx is not None and not idx.exposed_dirty:
                    if (npc, t.id) in idx.exposed_pairs:
                        continue
                elif any(
                    e.get("npc") == npc and e.get("testimony") == t.id
                    for e in self.chronicle.facts("exposed")
                ):
                    continue
                now = self._now()
                self.chronicle.record({
                    "fact": "exposed", "npc": npc, "liar": t.witness, "testimony": t.id,
                    "by": by, "cover": t.cover, "name": t.name, "subject_name": t.witness_name,
                    "day": now // DAY, "at": now,
                })
                what = (
                    f"{t.witness_name} побоялся(ась) сказать правду"
                    if t.cover == "fear"
                    else f"{t.witness_name} тебя обманул(а), покрывая героя"
                )
                self.dialogue.remember(npc, t.name, what)
            return
        for fact in self.chronicle.facts("testimony"):
            if (
                fact.get("npc") != npc or not fact.get("cover")
                or not words <= roots(str(fact.get("said", "")))
            ):
                continue
            t = Testimony.of(fact)
            lied = (
                bool(t.vouch)
                or any(s.record() not in [r.record() for r in t.told] for s in t.saw)
                or bool(set(t.crime_saw) - set(t.crime_told))
            )
            if not lied or f.get("testimony") == t.id:
                continue
            if any(
                e.get("npc") == npc and e.get("testimony") == t.id
                for e in self.chronicle.facts("exposed")
            ):
                continue
            now = self._now()
            self.chronicle.record({
                "fact": "exposed", "npc": npc, "liar": t.witness, "testimony": t.id,
                "by": by, "cover": t.cover, "name": t.name, "subject_name": t.witness_name,
                "day": now // DAY, "at": now,
            })
            what = (
                f"{t.witness_name} побоялся(ась) сказать правду"
                if t.cover == "fear"
                else f"{t.witness_name} тебя обманул(а), покрывая героя"
            )
            self.dialogue.remember(npc, t.name, what)

    def _inquire(self, q: Inquiry) -> None:
        self.inquiries[q.id] = q
        self.chronicle.record(
            {
                "fact": "inquiry",
                "id": q.id,
                "npc": q.npc,
                "name": q.name,
                "witness": q.witness,
                "witness_name": q.witness_name,
                "said": q.said,
                "minute": q.minute,
                "meets": q.meets,
                **({"about": q.about, "about_name": q.about_name} if q.about != HERO else {}),
            }
        )
        self.journal.add("ask_witness", npc=q.npc, name=q.name, witness=q.witness, tier="far", said=q.said)

    # --- the far questions, on the game's clock ---------------------------------------------------

    async def run(self) -> None:
        while not self._closed and not _link_closed(getattr(self, "link", None)):
            if await _wait_stop_or_disconnect(
                getattr(self, "link", None), getattr(self, "_stop_event", None), TICK_S
            ):
                break
            if self._closed or _link_closed(getattr(self, "link", None)):
                break
            if not self._active_sync():
                continue
            if not self.inquiries and not self._windows():
                continue
            try:
                await self.tick()
            except (GameError, TimeoutError) as err:
                if self._active_sync():
                    log.info("witnesses: %s", err)

    async def tick(self) -> None:
        """The questions whose meeting has come, asked in their order (a clock jump asks them all); the far
        answers whose time on the asker's mind is over."""
        token = self._token()
        if not self._valid(token):
            return
        await self._state()
        if not self._valid(token):
            return
        idx = _sync_witness_index(self.chronicle)
        dead = (
            set(idx.dead_npcs)
            if idx is not None
            else {str(f.get("npc", "")).upper() for f in self.chronicle.facts("died")}
        )
        for q in sorted(self.inquiries.values(), key=lambda q: q.meets):
            if not self._valid(token):
                return  # a load: the new branch's questions are taken at the next tick
            if q.npc in dead or q.witness in dead:
                self._lapse(q, "dead")
            elif self.now >= q.meets and q.id in self.inquiries:
                try:
                    await self._testify(
                        q.id, q.npc, q.name, q.witness, q.witness_name, q.said, "far", q.minute,
                        q.about, q.about_name, token=token,
                    )
                except (GameError, TimeoutError) as err:
                    if not self._valid(token):
                        return
                    q.attempts += 1
                    log.info("witnesses: inquiry %s attempt %d/3 failed: %s", q.id, q.attempts, err)
                    if q.attempts >= 3:
                        self._lapse(q, "error")
                    continue
                if not self._valid(token):
                    return
                self.inquiries.pop(q.id, None)
        if not self._valid(token):
            return
        for npc in self._expire():
            for listener in list(self.on_change):
                if not self._valid(token):
                    return
                listener(npc)

    def _windows(self) -> bool:
        """Far answers still on someone's mind (their concern ends with time, which nobody else notices)."""
        idx = _sync_witness_index(self.chronicle)
        if idx is not None:
            return any(raw_id not in self._expired for raw_id, _, _, _ in idx.far_telling_testimonies)
        return any(
            f.get("tier") == "far"
            and (f.get("told") or f.get("crime_told"))
            and f.get("id") not in self._expired
            for f in self.chronicle.facts("testimony")
        )

    def _expire(self) -> list[str]:
        """The askers whose far answer has been on their mind long enough."""
        out = []
        idx = _sync_witness_index(self.chronicle)
        if idx is not None:
            for raw_id, npc_upper, minute, f in idx.far_telling_testimonies:
                if raw_id in self._expired:
                    continue
                if self.now and self.now - (
                    minute if minute is not None else int(f.get("minute", 0))
                ) > CONCERN_MIN:
                    self._expired.add(str(raw_id))
                    out.append(npc_upper)
            return list(dict.fromkeys(out))
        for f in self.chronicle.facts("testimony"):
            if (
                f.get("tier") != "far"
                or not (f.get("told") or f.get("crime_told"))
                or f.get("id") in self._expired
            ):
                continue
            if self.now and self.now - int(f.get("minute", 0)) > CONCERN_MIN:
                self._expired.add(str(f.get("id")))
                out.append(str(f.get("npc", "")).upper())
        return list(dict.fromkeys(out))

    def _lapse(self, q: Inquiry, why: str) -> None:
        self.inquiries.pop(q.id, None)
        self.chronicle.record({"fact": "inquiry_lapsed", "id": q.id, "why": why})
        self.dialogue.remember(
            q.npc,
            q.name,
            f"Ты так и не расспросил о словах героя «{q.said}» того, кого хотел: {q.witness_name}",
        )

    # --- helpers --------------------------------------------------------------------------------

    def testimonies(self, npc: str, within: int = KEPT_MIN, n: int = SHOWN) -> list[Testimony]:
        """What witnesses told it of the hero, the latest first."""
        if not self._active_sync():
            return []
        npc = npc.upper()
        now = self._now()
        idx = _sync_witness_index(self.chronicle)
        if idx is not None:
            matched: list[tuple[int, Fact]] = []
            for _, minute, is_hero_about, f in idx.testimonies_by_npc.get(npc, ()):
                if minute is None:
                    Testimony.of(f)  # preserve exact TypeError/ValueError on malformed minute
                    continue
                if (not now or now - minute <= within) and (self.npc_crimes_enabled or is_hero_about):
                    matched.append((minute, f))
            matched.sort(key=lambda item: item[0], reverse=True)
            out = [Testimony.of(f) for _, f in matched[:n]]
            if not self.cover_enabled:
                for t in out:
                    if t.cover:
                        cutoff = idx.last_testimony_seq_by_id.get(t.id)
                        t.told = list(t.saw)
                        t.crime_told = [
                            c
                            for c in t.crime_saw
                            if not (
                                cutoff is not None
                                and any(
                                    s_seq < cutoff and keeps(self.chronicle, deal, "silence")
                                    for s_seq, deal in idx.ordinary_silences_by_pair.get((t.witness, c), ())
                                )
                            )
                        ]
                        t.cover = t.vouch = ""
            return out
        out = [
            Testimony.of(f) for f in self.chronicle.facts("testimony") if str(f.get("npc", "")).upper() == npc
        ]
        out = [t for t in out if (not now or now - t.minute <= within)
               and (self.npc_crimes_enabled or t.about == HERO)]
        if not self.cover_enabled:
            silent: set[tuple[str, str]] = set()
            before: dict[str, set[tuple[str, str]]] = {}
            for f in self.chronicle.facts():
                silent.update(
                    (str(p.get("npc", "")).upper(), str(p.get("crime")))
                    for p in silence_facts(self.chronicle, f, cover=False)
                )
                if f.get("fact") == "testimony":
                    before[str(f.get("id", ""))] = silent.copy()
            for t in out:
                if t.cover:
                    t.told = list(t.saw)
                    t.crime_told = [c for c in t.crime_saw if (t.witness, c) not in before.get(t.id, set())]
                    t.cover = t.vouch = ""
        return sorted(out, key=lambda t: t.minute, reverse=True)[:n]

    def _asked(self, npc: str, witness: str, said: str, about: str = HERO) -> Testimony | None:
        """The same question to the same witness within the hour: its answer."""
        words = roots(said)
        now = self._now()
        for t in self.testimonies(npc, ASK_AGAIN_MIN, 10):
            if (t.witness == witness and t.about == about and now - t.minute <= ASK_AGAIN_MIN
                    and roots(t.said) == words):
                return t
        return None

    def _deeds(self, t: Testimony) -> list[Fact]:
        """The testimony's deeds still backed by the witness's own evidence in this branch."""
        if t.about != HERO:
            witnessed = {
                str(f["id"]): f for f in self._npc_seen(t.witness) if f.get("culprit") == t.about
            }
            return [witnessed[crime] for crime in t.crime_told if crime in witnessed]
        if self.crimes is None:
            return []
        witnessed = {str(f["id"]): f for f in self.crimes.seen(t.witness)}
        return [witnessed[crime] for crime in t.crime_told if crime in witnessed]

    def _told(self, t: Testimony, crime: str | None = None, *, deeds: list[Fact] | None = None) -> str:
        """«Хильда, сегодня в 09:35, о его словах «…»: героя видели сегодня 08:10–08:30 — у сарая; без
        доспеха»; when the hero said them, if it was not then."""
        now = max(self._now(), t.minute)
        if t.about != HERO:
            return self._npc_told(t, crime, now, deeds=deeds)
        if t.gate_claim:
            return (
                f"{t.witness_name}, {self._day(t.minute, now)}, "
                f"on the claim «{t.said}»: {t.gate_claim}"
            )
        spoke = f" (he said this {self._day(t.at, now)})" if t.minute - t.at > 30 else ""
        seen = "; ".join(self.sightings.words(s, now) for s in t.told)
        parts = [f"saw the hero {seen}"] if seen and not crime else []
        if crime != "" and self.crimes is not None and (src := self._deeds(t) if deeds is None else deeds):
            matched = [f for f in src if not crime or f["id"] == crime]
            parts.append("witnessed firsthand: " + "; ".join(self.crimes.describe(f) for f in matched))
        if t.cover and crime is None:
            parts.insert(0, self._cover_words(t))
        what = "; ".join(parts) or "did not see the hero in the preceding day"
        return f"{t.witness_name}, {self._day(t.minute, now)}, on the claim «{t.said}»{spoke}: {what}"

    @staticmethod
    def _cover_words(t: Testimony) -> str:
        return (
            f"{t.witness_name} says: «{t.vouch}»"
            if t.vouch else f"{t.witness_name} says they saw nothing"
        )

    def _where(self, c: Candidate) -> str:
        if c.tier == "near":
            return f"nearby, {_m(c.cm or 0)} m away: call them over" + (
                "" if c.moves else ", they will stay where they are"
            )
        if c.tier == "walk":
            return f"{_m(c.cm or 0)} m away: walk over to ask"
        return f"far away: ask at your next meeting ({self._at(c.meets or 0)})"

    def _at(self, minute: int) -> str:
        now = self._now()
        days = minute // DAY - now // DAY
        day = "today" if days <= 0 else "tomorrow" if days == 1 else "the day after tomorrow"
        return f"{day} around {minute % DAY // 60:02d}:{minute % 60:02d}"

    @staticmethod
    def _day(minute: int, now: int) -> str:
        """«сегодня в 09:35», «вчера в 20:10»."""
        days = now // DAY - minute // DAY
        label = (
            "today"
            if days <= 0
            else "yesterday"
            if days == 1
            else "two days ago"
            if days == 2
            else f"{days} days ago"
        )
        return f"{label} at {minute % DAY // 60:02d}:{minute % 60:02d}"

    def _now(self) -> int:
        return self.now or self.sightings.now

    async def _state(self) -> dict[str, Any]:
        token = self._token()
        if not self._valid(token):
            return {}
        try:
            state = await self.link.story_state()
        except (GameError, TimeoutError) as err:
            if self._valid(token):
                log.info("witnesses: no clock: %s", err)
            return {}
        if not self._valid(token):
            return {}
        self._clock(state)
        return state

    def _clock(self, state: dict[str, Any]) -> None:
        if all(k in state for k in ("day", "hour", "minute")):
            self.now = int(state["day"]) * DAY + int(state["hour"]) * 60 + int(state["minute"])

    async def _act(self, npc: str, action: str, /, **args: Any) -> str:
        """An act of a held npc's body; what went wrong, or ''. The game keeps its own deadlines (a walk:
        60 s), the wait is longer."""
        try:
            res = await self.link.act(npc, action, timeout=90.0, **args)  # type: ignore[arg-type]
            return "" if res.status == "done" else res.detail or res.status
        except (GameError, TimeoutError) as err:
            return str(err) or type(err).__name__

    async def _cm(self, npc: str, other: str) -> float | None:
        """How far `other` is from the npc now."""
        try:
            st = (await self.link.story_state(npcs=[other], near=npc)).get("npcs", {}).get(
                other.upper()
            ) or {}
        except (GameError, TimeoutError):
            return None
        return float(st["distance"]) if st.get("distance") is not None else None

    async def _soft(self, npc: str, action: str, /, **args: Any) -> None:
        try:
            await self.link.npc_act(npc, action, **args)  # type: ignore[arg-type]
        except (GameError, TimeoutError) as err:
            log.info("witnesses: %s %s: %s", npc, action, err)


def _trail(trail: list[Sighting], about: int) -> list[Sighting]:
    """The hero's sightings of the day before `about`, the latest first; the scene at hand is not news."""
    day = [s for s in trail if s.end >= about - TRAIL_MIN and s.start <= about]
    return [s for s in day if about - s.start > JUST_MIN][:TOLD]


def _crime_minute(f: Fact) -> int:
    return int(f.get("day", 0)) * DAY + int(f.get("hour", 0)) * 60 + int(f.get("minute", 0))


def _covered(s: Sighting, day: int | None, place: str, at: int) -> bool:
    on_day = day is not None and s.start < (day + 1) * DAY and s.end >= day * DAY
    nearby = bool(place) and place in s.place_ids and s.start <= at + 60 and s.end >= at - 60
    return on_day or nearby


def _find(near: list[Candidate], who: str) -> Candidate | None:
    """The one the model named: its name, or the stem of it (Russian declension: «Хильду»)."""
    w = who.lower()
    for c in near:
        if c.name.lower() == w or c.npc.lower() == w:
            return c
    for c in near:
        if len(c.name) >= 3 and c.name.lower()[: max(3, min(4, len(c.name) - 1))] in w:
            return c
    return None


def _named(near: list[Candidate], phrase: str) -> list[Candidate]:
    """Those the hero's phrase names: a capitalized word of it begins with the root of the name («Ватраса»,
    «Малета»), so «вино» the drink is not Вино."""
    words = [w.lower() for w in re.findall(r"\w+", phrase) if w[:1].isupper()]
    return [
        c for c in near
        if (root := max(roots(c.name), key=len, default="")) and any(w.startswith(root) for w in words)
    ]


def _busy(state: str, body: str) -> str | None:
    """Why someone can't answer now, or None."""
    state = state.upper()
    if state.startswith("ZS_SLEEP"):
        return "спит"
    if body in ("down", "dead"):
        return "не в себе"
    if state.startswith(("ZS_ATTACK", "ZS_FLEE")):
        return "дерётся"
    if state.startswith("ZS_TALK"):
        return "разговаривает"
    return None


def _inquiry(f: Fact) -> Inquiry:
    return Inquiry(
        str(f["id"]),
        str(f.get("npc", "")).upper(),
        str(f.get("name", "")),
        str(f.get("witness", "")).upper(),
        str(f.get("witness_name", "")),
        str(f.get("said", "")),
        int(f.get("minute", 0)),
        int(f.get("meets", 0)),
        str(f.get("about") or HERO).upper(),
        str(f.get("about_name", "")),
    )


async def _until(
    cond: Callable[[], bool],
    timeout: float,
    *,
    invalidated: asyncio.Event | None = None,
    link: Any = None,
) -> bool:
    loop = asyncio.get_running_loop()
    end = loop.time() + timeout
    while not cond():
        remaining = end - loop.time()
        if remaining <= 0:
            return False
        waiters: list[asyncio.Future[Any]] = []
        if invalidated is not None:
            waiters.append(asyncio.create_task(invalidated.wait()))
        closed = getattr(link, "closed", None)
        if closed is not None and callable(getattr(closed, "wait", None)):
            wait_call = closed.wait()
            if inspect.isawaitable(wait_call):
                waiters.append(asyncio.ensure_future(wait_call))
        if not waiters:
            await asyncio.sleep(min(0.2, remaining))
            continue
        try:
            done, _ = await asyncio.wait(
                waiters, timeout=min(0.2, remaining), return_when=asyncio.FIRST_COMPLETED
            )
        finally:
            for task in waiters:
                if not task.done():
                    task.cancel()
            await asyncio.gather(*waiters, return_exceptions=True)
        if done:
            return cond()
    return True


def _m(cm: float) -> int:
    return max(1, round(cm / 100))
