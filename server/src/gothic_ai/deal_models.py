"""Data models, constants, and leaf helpers for negotiated deals."""

from __future__ import annotations

import asyncio
import inspect
from collections.abc import Mapping
from dataclasses import dataclass, field, replace
from typing import TYPE_CHECKING, Any, Literal

from .chronicle import Fact
from .contracts import Give, Reward, Task, Teach
from .deal_text import term
from .gamedata import session_language
from .protocol import DealShowCmd, DealTerm
from .worldpack import active_currency_item

if TYPE_CHECKING:
    from .guide import Way
    from .meetings import MeetTerm

PROPOSE_DEAL = "propose_deal"
WITHDRAW_DEAL = "withdraw_deal"
MAX_VOUCH = 200
MAX_DAYS = 10  # the furthest a debt may be due
STORY_ITEMS = 8  # the things of its story an npc is told of, when it asked for one that is not
LIE_KINDS = ("found_out", "caught")
Token = tuple[int, int, str | None, int]

# how the conversation ended, for the npc's memory of an offer not taken
ENDED: dict[str, str] = {
    "npc": "You ended the conversation before the hero accepted",
    "switched": "The hero turned to someone else without accepting",
    "gone": "The conversation ended before the hero accepted",
    "walked_away": "The hero walked away without accepting",
}

DealState = Literal["open", "accepting", "unknown", "done", "withdrawn", "declined", "expired"]


class _StaleToken(Exception):
    """Raised when a deal token is invalidated during an async step."""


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


def _kind(item: str) -> str:
    """The kind of an item by its id's prefix: ITWR_ writings, ITMI_ things, ITAR_ armour..."""
    return item.split("_", 1)[0]


def _has(item: str) -> list[Any]:
    """How many the hero has (story_eval, self = the npc)."""
    return ["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", item]]


def _swapped(wanted: dict[str, int], swaps: dict[str, str]) -> dict[str, int]:
    out: dict[str, int] = {}
    for item, count in wanted.items():
        item = swaps.get(item, item)
        out[item] = out.get(item, 0) + count
    return out


def _list(gives: tuple[Give, ...], lang: str = "en", labels: Mapping[str, str] | None = None) -> str:
    return ", ".join(g.text(lang, labels) for g in gives) or term("nothing", lang)


def _title(f: Fact) -> str:
    return str(f.get("title") or f.get("quest") or "")


@dataclass(frozen=True)
class LieRef:
    """A lie of the hero's an npc knows of: lied to it, or heard of (the key of amends.Lie, social.Rumor)."""

    key: str  # kind:about:quest
    title: str
    about: str  # the one lied to
    about_name: str
    said: bool = False  # caught: the title is his own words, seen to be false (sightings.py), not a quest

    def words(self, npc: str) -> str:
        """What the hero did, to the npc's face."""
        whom = "you" if self.about == npc else self.about_name
        if self.key.startswith("found_out:"):
            return f"deceived {whom} by taking the reward for “{self.title}” without doing the work"
        if self.said:
            return f"lied to {whom} by saying “{self.title}”"
        return f"lied to {whom} about completing “{self.title}”"


@dataclass(frozen=True)
class CrimeRef:
    """A chronicle deed the npc really knows, referenced like a lie in the same deal window."""

    key: str  # crime:<id>, never a model-created deed
    title: str
    victim: str
    kind: str
    degree: str
    items: tuple[tuple[str, int], ...] = ()

    window_title: str = ""

    def display_title(self, lang: str) -> str:
        return self.title if lang == "en" else self.window_title or self.title

    @property
    def crime(self) -> str:
        return self.key.removeprefix("crime:")


def _amends(ref: LieRef | CrimeRef, lang: str, *, silence: bool = False) -> str:
    action = "silence" if silence else "forgive"
    kind = "crime" if isinstance(ref, CrimeRef) else "lie"
    title = ref.display_title(lang) if isinstance(ref, CrimeRef) else ref.title
    return term(f"{action}_{kind}", lang, title)


@dataclass(frozen=True)
class Cover:
    crime: CrimeRef | None = None
    day: int | None = None  # internal game day, 0-based
    vouch: str | None = None

    def text(self, lang: str = "en") -> str:
        parts = []
        if self.crime is not None:
            parts.append(term("deed", lang, self.crime.display_title(lang)))
        if self.day is not None:
            parts.append(term("day", lang, self.day + 1))
        parts.append(term("vouch", lang, self.vouch) if self.vouch else term("saw_nothing", lang))
        return "; ".join(parts)

    def fact(self) -> dict[str, Any]:
        return {
            **({"crime": self.crime.crime} if self.crime is not None else {}),
            **({"day": self.day} if self.day is not None else {}),
            **({"vouch": self.vouch} if self.vouch is not None else {}),
        }


@dataclass(frozen=True)
class Later:
    """What the hero gives later: a debt, due by the end of a game day (0-based, as the game counts)."""

    give: Give
    due: int

    def text(self, lang: str = "en", labels: Mapping[str, str] | None = None) -> str:
        return f"{self.give.text(lang, labels)} — {term('due', lang, self.due + 1)}"


@dataclass
class NpcLater:
    gives: tuple[Give, ...]
    day: int
    deal: str = ""
    npc: str = ""
    name: str = ""
    paid: bool = False
    missing: str = ""
    # the game did not answer the handover: it may still run it, so it is not sent again
    unsure: bool = False

    def text(self, lang: str = "en", labels: Mapping[str, str] | None = None) -> str:
        return f"{_list(self.gives, lang, labels)}, {term('from_day', lang, self.day + 1)}"

    def fact(self) -> dict[str, Any]:
        return {"items": [g.fact() for g in self.gives], "day": self.day}


@dataclass
class Debt:
    id: str
    npc: str
    name: str
    give: Give
    due: int
    paid: bool = False
    broken: bool = False

    def what(self) -> str:
        return f"{self.give.text()} by the end of day {self.due + 1}"


@dataclass
class Deal:
    id: str
    npc: str
    name: str
    version: int
    npc_gives: tuple[Give, ...]
    hero_gives: tuple[Give, ...]
    forgive: tuple[LieRef | CrimeRef, ...] = ()
    silence: tuple[LieRef | CrimeRef, ...] = ()
    later: tuple[Later, ...] = ()
    repay: tuple[Debt, ...] = ()
    xp: int = 0  # the npc gives experience now
    teach: tuple[Teach, ...] = ()  # the npc teaches now, for the hero's learning points
    task: Task | None = None  # the hero takes on a task...
    reward: Reward = field(default_factory=Reward)  # ...the npc pays this when it is done (contracts.py)
    lead: Way | None = None  # it leads him there (guide.py)
    meet: MeetTerm | None = None  # they meet there and then; his word to come (meetings.py)
    crime_repay: tuple[CrimeRef, ...] = ()  # paid amends through hero_gives, no second transfer
    cover: Cover | None = None
    state: DealState = "open"
    npc_later: NpcLater | None = None
    truce: int | None = None  # agreed game hours, only bandits (parley.py)
    let_pass: bool = False
    secret: str = ""
    appraisal: str = ""  # base prices of the items changing hands now, for the NPC

    item_labels: Mapping[str, str] = field(default_factory=dict, repr=False)

    def same(self, other: Deal) -> bool:
        return replace(self, id=other.id, version=other.version, appraisal=other.appraisal) == other

    def gold(self) -> int:
        """What the hero pays in gold now."""
        currency = active_currency_item()
        return sum(g.count for g in (*self.hero_gives, *(d.give for d in self.repay)) if g.item == currency)

    def terms(self) -> str:
        """In the npc's words: what it gives and what the hero gives."""
        offer = self.show("en")
        mine = ", ".join(row.text for row in offer.npc_gives) or "nothing"
        his = ", ".join(row.text for row in offer.hero_gives) or "nothing"
        return f"From you: {mine}. From the hero: {his}"

    def show(self, lang: str | None = None) -> DealShowCmd:
        lang = lang or session_language()
        mine = [g.term(g.text(lang, self.item_labels)) for g in self.npc_gives]
        his = [g.term(g.text(lang, self.item_labels)) for g in self.hero_gives]

        def row(key: str, value: object = "") -> DealTerm:
            return DealTerm(item="", count=0, text=term(key, lang, value))

        for refs, silence in ((self.forgive, False), (self.silence, True)):
            mine.extend(DealTerm(item="", count=0, text=_amends(ref, lang, silence=silence)) for ref in refs)
        if self.cover:
            mine.append(row("cover", self.cover.text(lang)))
        if self.npc_later:
            mine.append(row("later", self.npc_later.text(lang, self.item_labels)))
        if self.let_pass:
            mine.append(row("passage"))
        mine.extend(row("amends", ref.display_title(lang)) for ref in self.crime_repay)
        if self.xp:
            mine.append(row("xp", self.xp))
        mine.extend(row("teach", t.text(lang)) for t in self.teach)
        if self.task:
            mine.extend(row("reward", part) for part in self.reward.parts(lang, self.item_labels))
        if self.lead:
            mine.append(row("lead", self.lead.title(lang)))
        if self.truce is not None:
            mine.append(row("truce", self.truce))
        if self.secret:
            mine.append(row("secret", term(self.secret, lang)))
        his.extend(d.give.term(term("debt", lang, d.give.text(lang, self.item_labels))) for d in self.repay)
        his.extend(row("deferred", x.text(lang, self.item_labels)) for x in self.later)
        if self.task:
            his.extend(row("task", part) for part in self.task.parts(lang, self.item_labels))
            his.append(row("deadline", self.task.when(lang)))
        if self.meet:
            his.append(row("meet", self.meet.text(lang)))
        return DealShowCmd(deal=self.id, version=self.version, npc=self.npc, npc_gives=mine, hero_gives=his)

    def effects(self) -> list[dict[str, Any]]:
        """Teaching first (the check has counted his learning points), the hero's things, the npc's (out of
        its stash first), experience last."""
        out = [t.effect() for t in self.teach]
        out += [g.effect("self") for g in self.hero_gives] + [d.give.effect("self") for d in self.repay]
        for g in self.npc_gives:
            out += g.effects("hero")
        if self.xp:
            out.append({"do": "xp", "amount": self.xp})
        return out
