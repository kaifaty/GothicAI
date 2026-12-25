"""Deals with the hero (docs/npc-tools.md, wave 1): the npc offers terms, the player accepts them with a key.

The conversational model proposes (`propose_deal`) what each side gives, once the two have talked it
over. The game shows it in a window that does not take the controls: the hero keeps walking, talking and
fighting. Proposing again in the same conversation changes the terms in that window (a new version): the
two haggle in words. The hero declines with N (the npc hears of it and may offer again); the offer also
goes when the npc withdraws it (`withdraw_deal`) or the conversation is over.

The hero accepts the version he sees (Y). The game sends it only once he has all he gives and the terms
have not changed for a moment; here an older version is not carried out. Then everything changes hands
at once, through the scripts' own giving, all or nothing (`story_effect` with `check`), and it is a fact
of the chronicle.

The terms are what the code can carry out and check (step 2: deals in the story):
- gold and items, either way. The npc gives only what it has. What the hero has, the npc does not see (his
  purse is his): the window marks what he lacks. It asks for his things by the scripts' ids, and it can
  only guess them: a guessed id that is no item is matched against items of the same kind from the NPC's
  story graph that the hero carries (when unique). Else it is told the things of its story;
- the npc forgives a lie of the hero's it knows of (`forgive`): trust.py no longer counts it against his
  word with it, and a storylet of amends for it at it (amends.py) is settled;
- the npc keeps silent about it (`silence`): it no longer passes the rumor on (social.py); whom it told
  already, knows;
- the hero gives later, by a day (`hero_later`): a debt. Paid back in a later deal (`repay`); a debt not paid
  by its day is a broken word (trust.py) and a rumor (social.py);
- past the inventory (contracts.py, docs/contracts.md): experience (`npc_xp`), teaching for the hero's
  learning points (`npc_teach`), the things the npc keeps elsewhere (its stash, in `npc_gives` like the rest);
- a task (`task`: whom to kill, what to bring, by a day or with none) and its reward (`reward`): the code
  pays it when the task is done, the next time the hero talks to the npc;
- the npc leads the hero to a place (`lead`, guide.py): once he says yes, it sets off and he goes after it;
- a meeting (`meet`, meetings.py): where, on which game day and hour, how long the npc waits; the hero gives
  his word to come, and not coming breaks it.
- a bandit's truce (`truce`, parley.py): its gang leaves the hero alone for the agreed game hours,
  unless he gives a new cause for violence.
- a bandit's secret (`secret`, bounty.py): the hero pays for a name or a hideout; the npc may then
  reveal it with `tell_secret`.
"""

from __future__ import annotations

import asyncio
import inspect
import itertools
import logging
import math
from collections.abc import Callable, Collection, Coroutine, Mapping
from typing import TYPE_CHECKING, Any

from .chronicle import Chronicle
from .contracts import GOLD as GOLD
from .contracts import Contracts, Stash
from .deal_accept import DealAcceptMixin
from .deal_debts import DealDebtsMixin
from .deal_items import APPRAISE_TOOL as APPRAISE_TOOL
from .deal_items import ITEM_LIST as ITEM_LIST
from .deal_items import DealItemLookup as DealItemLookup
from .deal_items import appraise_deal as appraise_deal
from .deal_items import format_appraisal as format_appraisal
from .deal_items import parse_items as parse_items
from .deal_models import ENDED as ENDED
from .deal_models import LIE_KINDS as LIE_KINDS
from .deal_models import MAX_DAYS as MAX_DAYS
from .deal_models import MAX_VOUCH as MAX_VOUCH
from .deal_models import PROPOSE_DEAL as PROPOSE_DEAL
from .deal_models import STORY_ITEMS as STORY_ITEMS
from .deal_models import WITHDRAW_DEAL as WITHDRAW_DEAL
from .deal_models import Cover as Cover
from .deal_models import CrimeRef as CrimeRef
from .deal_models import Deal as Deal
from .deal_models import DealState as DealState
from .deal_models import Debt as Debt
from .deal_models import Later as Later
from .deal_models import LieRef as LieRef
from .deal_models import NpcLater as NpcLater
from .deal_models import Token as Token
from .deal_models import _amends as _amends
from .deal_models import _has as _has
from .deal_models import _kind as _kind
from .deal_models import _link_closed as _link_closed
from .deal_models import _list as _list
from .deal_models import _StaleToken as _StaleToken
from .deal_models import _swapped as _swapped
from .deal_models import _title as _title
from .deal_models import _wait_stop_or_disconnect as _wait_stop_or_disconnect
from .deal_models import _world_generation as _world_generation
from .deal_propose import DealProposeMixin
from .deal_text import term as term
from .deal_tools import _COVER_DESCRIPTION as _COVER_DESCRIPTION
from .deal_tools import _GATE_DESCRIPTION as _GATE_DESCRIPTION
from .deal_tools import _IDS as _IDS
from .deal_tools import _KILLS as _KILLS
from .deal_tools import _NO_COVER_NO_GATES_PARAMETERS as _NO_COVER_NO_GATES_PARAMETERS
from .deal_tools import _NO_COVER_PARAMETERS as _NO_COVER_PARAMETERS
from .deal_tools import _NO_GATES_PARAMETERS as _NO_GATES_PARAMETERS
from .deal_tools import _NO_SECRET_TOOLS as _NO_SECRET_TOOLS
from .deal_tools import _NO_TRUCE_TOOLS as _NO_TRUCE_TOOLS
from .deal_tools import _SECRET_DESCRIPTION as _SECRET_DESCRIPTION
from .deal_tools import _SECRETS as _SECRETS
from .deal_tools import _TEACH as _TEACH
from .deal_tools import _TRUCE_DESCRIPTION as _TRUCE_DESCRIPTION
from .deal_tools import NO_COVER_NO_GATES_TOOL as NO_COVER_NO_GATES_TOOL
from .deal_tools import NO_COVER_TOOL as NO_COVER_TOOL
from .deal_tools import NO_GATES_TOOL as NO_GATES_TOOL
from .deal_tools import PROPOSE_TOOL as PROPOSE_TOOL
from .deal_tools import WITHDRAW_TOOL as WITHDRAW_TOOL
from .deal_tools import _parse_days as _parse_days
from .deal_tools import _parse_later as _parse_later
from .deal_tools import _parse_npc_later as _parse_npc_later
from .deal_tools import _parse_xp as _parse_xp
from .deal_tools import _tool_for_currency as _tool_for_currency
from .game import GameDisconnected, GameError, GameLink
from .journal import Journal
from .protocol import (
    ChatStatusCmd,
    DealAccept,
    DealDecline,
    GameMessage,
    Hello,
    Loading,
    RosterEntry,
    Session,
    WorldLoaded,
)
from .purse import Purse

if TYPE_CHECKING:
    from .bounty import Bounty
    from .characters import Card
    from .crimes import Crimes
    from .dialogue import DialogueManager
    from .gates import Gates
    from .guide import Guide
    from .meetings import Meetings, MeetTerm
    from .parley import Parley

log = logging.getLogger(__name__)

DEBTS_EVERY_S = 10.0  # how often the debts' days are checked


class Deals(DealProposeMixin, DealAcceptMixin, DealDebtsMixin):
    """The deals npc's offer the hero in conversation: a TurnExtension, what the window answers, and the
    hero's debts."""

    _world_generation: int = 0
    _loading: bool = False
    _closed: bool = False
    _seen_world_gen: int = 0
    _stop_event: asyncio.Event | None = None
    _world_invalidated: asyncio.Event | None = None
    _pending_uncertain: dict[str, str] | None = None
    _load_epoch: int = 0
    _accept_tasks: set[asyncio.Task[Any]] | None = None
    _pending_accept_ids: dict[str, str | None] | None = None
    _paying_in_flight: set[str] | None = None

    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        chronicle: Chronicle,
        *,
        journal: Journal | None = None,
        names: Callable[[str], str | None] | None = None,
        item_labels: Mapping[str, str] | None = None,
        things: Callable[[str], Collection[str]] | None = None,
        crimes: Crimes | None = None,
        cover: bool = True,
        cards: Mapping[str, Card] | None = None,
        cheat: bool = True,
        parley: Parley | None = None,
        gates: Gates | None = None,
        bounty: Bounty | None = None,
        world_pack: Any = None,
    ) -> None:
        self.link = link
        self.dialogue = dialogue
        self.chronicle = chronicle
        self.journal = journal or dialogue.journal
        self.names = names  # an npc's name -> its symbol, for whom a task is to kill (the character cards)
        self.item_labels = item_labels or {}
        self.things = things  # an npc -> the item ids of its story (StoryGraph.things_of), for a guessed id
        self.crimes = crimes
        self.cover = cover
        self.cards = dialogue.personas.cards if cards is None else cards
        self.cheat = cheat
        self.parley = parley
        self.gates = gates
        self.bounty = bounty
        pack = (
            world_pack
            or getattr(getattr(dialogue, "personas", None), "world_pack", None)
            or getattr(dialogue, "world_pack", None)
        )
        self._killer_guilds = (
            frozenset(pack.meta.killer_guilds)
            if pack is not None
            else frozenset(getattr(dialogue, "killer_guilds", (9,)))
        )
        stash_data = pack.stash if pack is not None else None
        self.chronicle.npc_cheat_enabled = cheat
        self.roster: Callable[[], Mapping[str, RosterEntry]] = dict
        self.stash = Stash(chronicle, labels=self.item_labels, data=stash_data)
        self.purse = Purse(chronicle, data=stash_data)
        # what the npc knows it keeps in its chests (chests.py): a thing it offers may be there
        self.in_chests: Callable[[str], dict[str, tuple[int, str]]] = lambda npc: {}
        # the tasks of the deals and their rewards: a TurnExtension of its own (cli.py)
        self.contracts = Contracts(link, dialogue, chronicle, self.stash, journal=self.journal)
        self.guide: Guide | None = None  # where it may lead the hero, and the way (guide.py)
        self.meetings: Meetings | None = None  # where and when it may meet him, and the meetings
        self.open: dict[str, Deal] = {}  # npc -> its offer, while the conversation lasts
        self.debts: dict[str, Debt] = {}  # by id, of the save branch
        self.npc_later: dict[str, NpcLater] = {}
        self._paying: dict[str, asyncio.Task[bool]] = {}
        self._world_generation = 0
        self.day: int | None = None  # the game day, as last read
        self.on_day: list[Callable[[int], None]] = []  # a new game day (concerns.py: a debt due today)
        self.on_reload: list[Callable[[], None]] = []  # the debts were read again (concerns.py)
        self._ids = itertools.count(1)
        self._background: set[asyncio.Task[Any]] = set()
        self._loaded_branch: str | None = None
        self._pending_uncertain: dict[str, str] = {}
        self._load_epoch = 0
        self._accept_tasks: set[asyncio.Task[Any]] = set()
        self._pending_accept_ids: dict[str, str | None] = {}
        self._paying_in_flight: set[str] = set()
        self._loading = False
        self._closed = False
        self._seen_world_gen = _world_generation(link)
        self._stop_event = asyncio.Event()
        self._world_invalidated = asyncio.Event()
        link.listeners.append(self._on_message)
        self._load()

    def _debts_every_s(self) -> float:
        return DEBTS_EVERY_S

    async def _read_day(self) -> dict[str, int]:
        return await _day(self.link)

    def _token(self) -> Token:
        link = getattr(self, "link", None)
        chronicle = getattr(self, "chronicle", None)
        branch = getattr(chronicle, "branch", None) if chronicle is not None else None
        session_id = id(getattr(link, "session", None)) if link is not None else 0
        return (self._world_generation, _world_generation(link), branch, session_id)

    def _valid(self, token: Token) -> bool:
        return (
            not self._closed
            and not self._loading
            and not _link_closed(getattr(self, "link", None))
            and token[2] is not None
            and self._token() == token
        )

    def _require_valid(self, token: Token | None) -> None:
        if token is not None and not self._valid(token):
            raise _StaleToken()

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

    def _can_commit_settled(self, orig_branch: str | None, orig_load_epoch: int) -> bool:
        if self._closed or orig_branch is None or self._load_epoch != orig_load_epoch:
            return False
        chronicle = getattr(self, "chronicle", None)
        return chronicle is not None and getattr(chronicle, "branch", None) == orig_branch

    def _cancel_background(self) -> None:
        current = asyncio.current_task()
        for task in tuple(getattr(self, "_background", ())):
            if task is not current and not task.done() and not task.cancelling():
                task.cancel()

    def _stash_uncertain(self) -> None:
        pending = getattr(self, "_pending_uncertain", None)
        if not isinstance(pending, dict):
            pending = {}
            self._pending_uncertain = pending
        npc_later = getattr(self, "npc_later", None)
        if isinstance(npc_later, dict):
            for key, value in npc_later.items():
                if value.unsure:
                    pending[key] = value.missing
        paying = getattr(self, "_paying", None)
        paying_in_flight = getattr(self, "_paying_in_flight", None)
        if isinstance(paying, dict) and isinstance(npc_later, dict) and paying_in_flight:
            for deal_id in tuple(paying_in_flight):
                task = paying.get(deal_id)
                if (
                    task is not None
                    and not task.done()
                    and (value := npc_later.get(deal_id)) is not None
                    and not value.paid
                ):
                    pending[deal_id] = (
                        value.missing
                        or "the game did not confirm the handover, it may be made: do not give again"
                    )

    def _meeting_lead(self, npc: str, term: MeetTerm) -> int:
        from .meetings import LEAD_MIN, SPARE_MIN, WALK_M_PER_MIN, WAY_LONGER

        snapshots = getattr(getattr(self, "link", None), "snapshots", None) or {}
        here = snapshots.get(npc.upper())
        far_m = math.dist(here.npc.pos, term.way.pos) / 100 if here is not None else 0.0
        walk = math.ceil(far_m * WAY_LONGER / WALK_M_PER_MIN)
        return min(LEAD_MIN[1], max(LEAD_MIN[0], walk + SPARE_MIN))

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._cancel_payments()
        self._seen_world_gen = _world_generation(getattr(self, "link", None))
        prev = getattr(self, "_world_invalidated", None)
        if prev is not None:
            prev.set()
        self._world_invalidated = asyncio.Event()
        self._cancel_background()
        open_deals = getattr(self, "open", None)
        if isinstance(open_deals, dict):
            open_deals.clear()
        self.day = None

    async def _await_while_valid(
        self,
        awaitable: Any,
        token: Token,
        timeout: float | None = None,
        *,
        cancel_target: bool = False,
    ) -> bool:
        if not self._valid(token):
            if inspect.iscoroutine(awaitable):
                awaitable.close()
            elif cancel_target and isinstance(awaitable, asyncio.Future) and not awaitable.done():
                awaitable.cancel()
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

    def _on_message(self, msg: GameMessage) -> None:
        if self._closed:
            return
        match msg:
            case DealAccept():
                if self._active_sync():
                    token = self._token()
                    self._spawn(self.accept(msg.deal, msg.version, token=token), accept=True)
            case DealDecline():
                if self._active_sync():
                    token = self._token()
                    self._spawn(self.decline(msg.deal, msg.version, token=token))
            case Hello():
                self._reset_world(loading=False)
            case Loading():
                self._stash_uncertain()
                self._reset_world(loading=True)
                self.npc_later.clear()
            case Session(branch=branch, reason=reason):
                if reason != "connect" or branch != self._loaded_branch:
                    self._load_epoch += 1
                self._reset_world(loading=False)
                self._load(preserve_uncertain=reason == "connect")
            case WorldLoaded():
                portal = self._loading
                if portal or self._seen_world_gen != _world_generation(getattr(self, "link", None)):
                    self._reset_world(loading=False)
                    if portal and self._active_sync():
                        self._load(preserve_uncertain=True)

    async def _notice(self, text: str) -> None:
        await self._send(ChatStatusCmd(status="notice", detail=text))

    async def _send(self, cmd: Any) -> None:
        if not self._active_sync():
            return
        try:
            await self.link.send(cmd)
        except GameError as err:
            if self._active_sync():
                log.info("deals: %s", err)

    def _spawn(
        self, coro: Coroutine[Any, Any, Any], *, accept: bool = False
    ) -> asyncio.Task[Any] | None:
        if self._closed:
            coro.close()
            return None

        async def run() -> Any:
            try:
                return await coro
            except (GameError, TimeoutError) as error:
                if not isinstance(error, GameDisconnected) and self._active_sync():
                    log.info("deals: %s", error)

        task = asyncio.create_task(run())
        pool = getattr(self, "_accept_tasks", None) if accept else self._background
        if pool is None:
            pool = self._background
        pool.add(task)
        task.add_done_callback(pool.discard)
        return task

    async def close(self) -> None:
        was_closed = self._closed
        self._closed = True
        if not was_closed:
            self._loading = False
            self._world_generation += 1
            self._seen_world_gen = _world_generation(getattr(self, "link", None))
            stop_event = getattr(self, "_stop_event", None)
            if stop_event is not None:
                stop_event.set()
            invalidated = getattr(self, "_world_invalidated", None)
            if invalidated is not None:
                invalidated.set()
            for attr in ("open", "debts", "npc_later", "_pending_uncertain", "_pending_accept_ids"):
                coll = getattr(self, attr, None)
                if isinstance(coll, dict):
                    coll.clear()
            paying_in_flight = getattr(self, "_paying_in_flight", None)
            if isinstance(paying_in_flight, set):
                paying_in_flight.clear()
            for attr in ("on_day", "on_reload"):
                coll = getattr(self, attr, None)
                if isinstance(coll, list):
                    coll.clear()
            self.day = None
            self._loaded_branch = None
            link = getattr(self, "link", None)
            listeners = getattr(link, "listeners", None)
            if isinstance(listeners, list) and self._on_message in listeners:
                listeners.remove(self._on_message)
            dialogue = getattr(self, "dialogue", None)
            extensions = getattr(dialogue, "extensions", None)
            if isinstance(extensions, list) and self in extensions:
                extensions.remove(self)
        current = asyncio.current_task()
        tasks: list[asyncio.Task[Any]] = []
        paying = getattr(self, "_paying", None)
        if isinstance(paying, dict):
            for task in tuple(paying.values()):
                if task is not current:
                    if not task.done() and not task.cancelling():
                        task.cancel()
                    tasks.append(task)
            paying.clear()
        for pool in (getattr(self, "_accept_tasks", None), getattr(self, "_background", None)):
            if pool is not None:
                for task in tuple(pool):
                    if task is not current:
                        if not task.done() and not task.cancelling():
                            task.cancel()
                        tasks.append(task)
        if tasks:
            await asyncio.gather(*tasks, return_exceptions=True)


async def _day(link: GameLink) -> dict[str, int]:
    try:
        state = await link.story_state()
        return {key: int(state[key]) for key in ("day", "hour", "minute") if key in state}
    except (GameError, TimeoutError):
        return {}
