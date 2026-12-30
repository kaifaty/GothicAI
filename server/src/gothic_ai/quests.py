"""The director's quests for the hero, and what happens when he lies about them (story-graph.md, stage 4).

A quest ("the sheep trample my field, kill them") is backed by creatures the director puts into the world
under a tag, so the chronicle knows whether it was done. Its giver knows only what it saw or was told:
when the hero says it is done, the conversational model decides in character whether to believe him and
pays (`pay_reward`), never more than the giver has. The lie is not blocked. It is written down with the
truth and found out by a rule over the chronicle: the giver sees the creatures alive near it. Then the
giver knows it, sees the hero as an enemy, acts on it through the scripts (a beating until the hero is
down, refusing to talk) and tells the people around, who keep it as a rumor.

What the giver sees for itself it does not take on his word: with the creatures alive before its eyes, or
once it knows he lied to it (trust.py), it does not pay. A lie it sees through before it pays (`caught`)
costs the hero less: no beating, but its trust and a rumor.
"""

from __future__ import annotations

import asyncio
import logging
from collections.abc import Callable, Coroutine
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any

from . import executor
from .chronicle import Chronicle, Fact
from .game import GameDisconnected, GameError, GameLink
from .journal import Journal
from .llm import Tool, ToolCall
from .protocol import GameMessage, Hello, Loading, Session, Snapshot, WorldLoaded
from .trust import WORD_BROKEN, Trust
from .turn import ToolOutcome

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager

log = logging.getLogger(__name__)

PAY_REWARD = "pay_reward"
SEE_CM = 2000  # the giver sees living creatures of the quest this close (and not behind a wall)
ATTACK_CM = 1500  # it goes for the hero if he is this close when it finds out
RUMOR_CM = 2000  # who hears the giver's anger
REFUSE_TALK_S = 300  # how long it won't talk in the game's own dialogs
CHECK_EVERY_S = 1.0
Token = tuple[int, int, str | None]


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is Chronicle.facts
        and getattr(type(chronicle), "entries_since", None) is Chronicle.entries_since
    )


def _hashable(value: Any) -> bool:
    try:
        hash(value)
        return True
    except TypeError:
        return False


@dataclass
class _QuestsIndex:
    branch: str | None = None
    seq: int = 0
    found_out_quests: set[Any] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.found_out_quests.clear()

    def ingest(self, fact: Fact) -> None:
        if fact.get("fact") != "found_out":
            return
        q = fact.get("quest")
        if _hashable(q):
            self.found_out_quests.add(q)


def _link_closed(link: Any) -> bool:
    closed = getattr(link, "closed", None)
    return bool(closed is not None and closed.is_set())


def _world_generation(link: Any) -> int:
    return int(getattr(link, "world_generation", 0) or 0)


PAY_TOOL = Tool(
    PAY_REWARD,
    "Pay the promised reward for a listed quest only if you believe the hero completed it. You did not "
    "see it yourself. Weigh the hero's account, the evidence presented and your trust. You will hand over "
    "the reward after speaking.",
    {
        "type": "object",
        "properties": {"quest": {"type": "string", "description": "Quest ID from the situation, e.g. Q1"}},
        "required": ["quest"],
        "additionalProperties": False,
    },
)


@dataclass
class Quest:
    id: str
    giver: str  # npc symbol
    giver_name: str
    title: str  # what is to be done, in the giver's words
    tag: str  # the creatures in the world
    instance: str
    count: int
    reward_item: str
    reward_name: str
    reward_count: int
    paid: bool = False
    lie: bool = False  # paid for, though not done
    found_out: bool = False

    def reward(self) -> str:
        return f"{self.reward_name} ×{self.reward_count}"


class QuestBoard:
    """The quests, their situation lines and `pay_reward` for the conversational model (a TurnExtension),
    and the rule that finds lies out."""

    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        chronicle: Chronicle,
        *,
        hero_distance: Callable[[str], float | None] | None = None,
        journal: Journal | None = None,
        trust: Trust | None = None,
    ) -> None:
        self.link = link
        self.dialogue = dialogue
        self.chronicle = chronicle
        self.hero_distance = hero_distance or (lambda _npc: None)
        self.journal = journal or dialogue.journal
        self.trust = trust or Trust(chronicle)
        self.quests: dict[str, Quest] = {}
        self._background: set[asyncio.Task[Any]] = set()
        self._world: int = 0
        self._loading: bool = False
        self._closed: bool = False
        self._seen_world_gen: int = _world_generation(link)
        dialogue.extensions.append(self)
        link.listeners.append(self._on_message)
        self._load()

    def _token(self) -> Token:
        return (self._world, _world_generation(self.link), self.chronicle.branch)

    def _valid(self, token: Token) -> bool:
        return (
            not self._closed
            and not self._loading
            and not _link_closed(self.link)
            and token[2] is not None
            and self._token() == token
        )

    def _cancel_background(self) -> None:
        for task in tuple(self._background):
            if not task.done() and not task.cancelling():
                task.cancel()

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._world += 1
        self._seen_world_gen = _world_generation(self.link)
        self._cancel_background()

    async def close(self) -> None:
        self._closed = True
        self._world += 1
        if self._on_message in self.link.listeners:
            self.link.listeners.remove(self._on_message)
        extensions = getattr(self.dialogue, "extensions", None)
        if isinstance(extensions, list) and self in extensions:
            extensions.remove(self)
        tasks = tuple(self._background)
        self._cancel_background()
        if tasks:
            await asyncio.gather(*tasks, return_exceptions=True)

    # --- the quests -------------------------------------------------------------------------

    async def give(
        self,
        giver: str,
        giver_name: str,
        title: str,
        instance: str,
        count: int,
        reward_item: str,
        reward_name: str,
        reward_count: int,
        distance: int = 3000,
    ) -> Quest:
        """A new quest: its creatures come into the world `distance` cm from the giver."""
        token = self._token()
        if not self._valid(token):
            raise (
                GameDisconnected("game disconnected")
                if _link_closed(self.link)
                else GameError("world/session invalidated")
            )
        qid = f"Q{len(self.quests) + 1}"
        tag = f"{qid}_{instance.upper()}"
        made = await self.link.story_spawn(instance, tag, count, near=giver, distance=distance)
        if not self._valid(token):
            raise (
                GameDisconnected("game disconnected")
                if _link_closed(self.link)
                else GameError("world/session invalidated")
            )
        self.chronicle.record({"fact": "spawned", "tag": tag, "instance": instance.upper(), "count": made})
        q = Quest(
            qid,
            giver.upper(),
            giver_name,
            title,
            tag,
            instance.upper(),
            made,
            reward_item.upper(),
            reward_name,
            reward_count,
        )
        self.chronicle.record({"fact": "quest", **_fields(q)})
        self.quests[qid] = q
        await self._watch(token=token)
        return q

    def done(self, q: Quest) -> bool:
        """The truth: all creatures of the tag are dead, whoever killed them."""
        return self.chronicle.killed(q.tag) >= q.count

    def _load(self) -> None:
        """The quests of the branch, from its facts (after a load: as they were at that save)."""
        self.quests.clear()
        for f in self.chronicle.facts():
            q = self.quests.get(f.get("quest") or f.get("id") or "")
            match f.get("fact"):
                case "quest":
                    fields = {k: f[k] for k in _fields_of() if k in f}
                    self.quests[f["id"]] = Quest(**fields)
                case "paid" if q:
                    q.paid = True
                case "lie" if q:
                    q.lie = True
                case "found_out" if q:
                    q.found_out = True

    def _schedule_watch(self) -> None:
        token = self._token()
        if self._valid(token):
            self._spawn(self._watch(token=token))

    async def _watch(self, *, token: Token | None = None) -> None:
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        givers = sorted({q.giver for q in self.quests.values() if not q.found_out})
        try:
            await self.link.story_watch(givers, owner="quests")
        except (GameError, TimeoutError) as err:
            if not isinstance(err, GameDisconnected) and self._valid(token):
                log.info("quests: no watch: %s", err)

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
                self._schedule_watch()
            case WorldLoaded():
                if self._loading or self._seen_world_gen != _world_generation(self.link):
                    self._reset_world(loading=False)
                    self._schedule_watch()

    # --- the conversation (TurnExtension) ------------------------------------------------------

    async def prepare(self, npc: str) -> None:
        pass  # everything is here already

    def situation(self, npc: str) -> str | None:
        lines = []
        for q in self.quests.values():
            if q.giver != npc.upper():
                continue
            if q.found_out:
                state = "You know the hero lied about this and took the reward."
            elif q.paid:
                state = "You believed the hero had completed it and paid."
            else:
                state = "You do not know whether the task is complete. Rely on what you have seen and heard."
            lines.append(f"Your quest for the hero (ID {q.id}): {q.title}. Reward: {q.reward()}. {state}")
        return "\n".join(lines) or None

    all_tools: tuple[Tool, ...] = (PAY_TOOL,)

    def tools(self, npc: str) -> list[Tool]:
        if self._closed or self._loading:
            return []
        open_ = any(q.giver == npc.upper() and not q.paid for q in self.quests.values())
        return [PAY_TOOL] if open_ else []

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name != PAY_REWARD:
            return None
        token = self._token()
        if not self._valid(token):
            return ToolOutcome("Rejected: the world is reloading.", "rejected")
        q = self.quests.get(str(call.arguments.get("quest", "")).upper())
        if q is None or q.giver != conv.npc:
            return ToolOutcome("Rejected: you have no such quest.", "rejected")
        if q.paid:
            return ToolOutcome("Rejected: you have already paid for this.", "rejected")
        # what it sees for itself, it does not take on his word
        d = self.chronicle.seen(q.tag, q.giver)
        if d is not None and d <= SEE_CM:
            return ToolOutcome(f"Rejected: you can see one of the targets alive, {_m(d)} m away.", "rejected")
        if self.trust.broken(q.giver) and not self.done(q):
            return ToolOutcome(
                f"Rejected: {self.trust.of(q.giver).broken_reason()}. {WORD_BROKEN}", "rejected"
            )
        # never more than the giver has
        args, reason = executor.check_give({"item": q.reward_item, "count": q.reward_count}, snap)
        if args is None:
            return ToolOutcome(f"Rejected: {reason}", "rejected")
        q.paid = True  # also for a second call in this turn
        give = ToolCall("give_item", args, call.call_id)

        async def job() -> tuple[str, bool]:
            return await self._pay(q, conv, give, snap, token=token)

        dialogue.after_speech(conv, job)
        return ToolOutcome("Accepted: you will hand over the reward after speaking.", "accepted")

    async def _pay(
        self,
        q: Quest,
        conv: Conversation,
        give: ToolCall,
        snap: Snapshot | None,
        *,
        token: Token | None = None,
    ) -> tuple[str, bool]:
        token = self._token() if token is None else token
        paid_recorded = False
        try:
            if not self._valid(token):
                return "", False
            note, ok = await self.dialogue.give(conv, give, snap)
            if not ok:
                return note, False
            if not self._valid(token):
                same_branch = (
                    token[2] is not None
                    and self.chronicle.branch == token[2]
                    and self.quests.get(q.id) is q
                )
                if not same_branch:
                    return "", False
            done = self.done(q)
            count = int(give.arguments.get("count") or q.reward_count)  # capped by what the giver had
            self.chronicle.record({"fact": "paid", "quest": q.id, "item": q.reward_item, "count": count})
            paid_recorded = True
            claim = {"fact": "claim", "quest": q.id, "npc": q.giver, "name": q.giver_name, "title": q.title}
            self.chronicle.record({**claim, "reward": q.reward(), "believed": True, "truth": done})
            self._belief(q, True, "hero")
            if not done:
                # not blocked: written down with the truth, to be found out
                q.lie = True
                truth = f"killed {self.chronicle.killed(q.tag)} of {q.count}"
                self.chronicle.record({"fact": "lie", "quest": q.id, "npc": q.giver, "truth": truth})
                self.journal.add("lie", npc=q.giver, name=q.giver_name, quest=q.id, truth=truth)
                if self._valid(token):
                    await self._watch(token=token)
                elif self._valid(current := self._token()):
                    await self._watch(token=current)
            return f"You rewarded the hero for “{q.title}”: {q.reward_name} ×{count}", True
        finally:
            if not paid_recorded:
                q.paid = False

    # --- finding out --------------------------------------------------------------------------

    async def run(self) -> None:
        """The rule that finds lies out, checked once a second."""
        while not self._closed and not _link_closed(self.link):
            await asyncio.sleep(CHECK_EVERY_S)
            if self._closed or _link_closed(self.link):
                break
            token = self._token()
            if not self._valid(token):
                continue
            for q in list(self.quests.values()):
                if not self._valid(token):
                    break
                if q.lie and not q.found_out:
                    d = self.chronicle.seen(q.tag, q.giver)
                    if d is not None and d <= SEE_CM:
                        await self.found_out(q, f"saw them alive, {_m(d)} m away", token=token)

    def _sync_index(self) -> _QuestsIndex | None:
        if not _can_index(self.chronicle):
            return None
        idx = getattr(self, "_index", None)
        if idx is None:
            idx = self._index = _QuestsIndex()
        if idx.branch != self.chronicle.branch:
            idx.reset(self.chronicle.branch)
        branch, head, entries = self.chronicle.entries_since(idx.seq)
        if branch != idx.branch or head < idx.seq:
            idx.reset(branch)
            branch, head, entries = self.chronicle.entries_since(0)
            idx.branch = branch
        if entries:
            try:
                for _, fact in entries:
                    idx.ingest(fact)
            except BaseException:
                idx.reset(None)
                raise
        idx.seq = head
        return idx

    def _has_found_out(self, quest: Any) -> bool:
        if _hashable(quest) and (idx := self._sync_index()) is not None:
            return quest in idx.found_out_quests
        return any(f.get("quest") == quest for f in self.chronicle.facts("found_out"))

    async def found_out(self, q: Quest, how: str, *, token: Token | None = None) -> None:
        """The giver learns the truth: it remembers, turns against the hero, acts, and tells others."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        q.found_out = True
        lie = Lie(q.id, q.giver, q.giver_name, q.title, q.reward())
        unmasked: bool | None = None
        try:
            unmasked = await unmask(
                self.link,
                self.dialogue,
                self.chronicle,
                self.journal,
                lie,
                how,
                self.hero_distance,
                guard=lambda: self._valid(token),
            )
        finally:
            rolled_back = False
            if unmasked is False or (
                unmasked is None
                and not (
                    self.chronicle.branch == token[2]
                    and self._has_found_out(q.id)
                )
            ):
                q.found_out = False
                rolled_back = True
            if rolled_back and self.quests.get(q.id) is q:
                current = self._token()
                if current != token and self._valid(current):
                    self._schedule_watch()
        if self._valid(token):
            await self._watch(token=token)

    def _belief(self, q: Quest, believed: bool, source: str) -> None:
        """What the giver believes about the quest being done, and why."""
        fact = {"fact": "belief", "npc": q.giver, "quest": q.id, "claim": "done", "believed": believed}
        self.chronicle.record({**fact, "source": source})

    def _spawn(self, coro: Coroutine[Any, Any, Any]) -> None:
        if self._closed:
            coro.close()
            return
        task = asyncio.create_task(coro)
        self._background.add(task)
        task.add_done_callback(self._background.discard)


@dataclass
class Lie:
    """A false quest claim or the hero's words disproved by its own or a witness's evidence."""

    quest: str  # its id: Q1 for the director's, MIS_* for the scripts', SAID_* for words
    giver: str
    giver_name: str
    title: str  # the quest's title; his words, for words
    reward: str  # what the hero took for it
    said: bool = False  # the lie is his words, not a quest
    crime: str = ""  # the deed he denied; words still use the same caught/trust/rumor path

    def claim(self) -> str:
        """What he claimed, as one says it after «он»: «уверял, что сделал «…»» or «сказал «…»»."""
        return f"said “{self.title}”" if self.said else f"claimed to have completed “{self.title}”"


async def unmask(
    link: GameLink,
    dialogue: DialogueManager,
    chronicle: Chronicle,
    journal: Journal,
    lie: Lie,
    how: str,
    hero_distance: Callable[[str], float | None],
    *,
    guard: Callable[[], bool] | None = None,
) -> bool:
    """The giver learns the truth: it remembers, turns against the hero, acts through the scripts (refusing
    to talk, a beating if the hero is near), and the people around hear it."""
    session = link.session
    world_gen = getattr(link, "world_generation", None)
    branch = chronicle.branch

    def valid() -> bool:
        return (
            not _link_closed(link)
            and branch is not None
            and link.session is session
            and getattr(link, "world_generation", None) == world_gen
            and chronicle.branch == branch
            and (guard is None or guard())
        )

    if not valid():
        return False
    day = await _day(link)
    if not valid():
        return False
    chronicle.record(
        {
            "fact": "found_out",
            "quest": lie.quest,
            "npc": lie.giver,
            "name": lie.giver_name,
            "title": lie.title,
            "how": how,
            **day,
        }
    )
    belief = {"fact": "belief", "npc": lie.giver, "quest": lie.quest, "claim": "done", "believed": False}
    chronicle.record({**belief, "source": how})
    journal.add("lie_found_out", npc=lie.giver, name=lie.giver_name, quest=lie.quest, how=how)
    dialogue.remember(
        lie.giver,
        lie.giver_name,
        f"You learned the hero lied about completing “{lie.title}”: you {how}. "
        f"He took the reward ({lie.reward}).",
    )
    agenda = "make the hero answer for lying to you and taking your reward"
    dialogue.change_intent(lie.giver, lie.giver_name, attitude="hostile", agenda=agenda)
    effects: list[dict[str, Any]] = [{"do": "refuse_talk", "seconds": REFUSE_TALK_S}]
    near = hero_distance(lie.giver)
    if near is not None and near <= ATTACK_CM:
        effects.append({"do": "attack", "reason": "AR_NONE"})  # until the hero is down, not to death
    people: list[dict[str, Any]] = []
    try:
        await link.story_effect(lie.giver, effects)
        if not valid():
            return True
        people = await link.story_nearby(lie.giver, RUMOR_CM)
    except (GameError, TimeoutError) as err:
        if not isinstance(err, GameDisconnected) and valid():
            log.warning("lie %s: consequences: %s", lie.quest, err)
    if not valid():
        return True
    rumor = (
        f"Rumor: {lie.giver_name} told you the hero lied about completing "
        f"“{lie.title}” and took the reward ({lie.reward})."
    )
    _tell(dialogue, chronicle, lie, "found_out", rumor, people, day)
    return True


async def caught(
    link: GameLink,
    dialogue: DialogueManager,
    chronicle: Chronicle,
    journal: Journal,
    lie: Lie,
    how: str,
    *,
    extra: dict[str, Any] | None = None,
    guard: Callable[[], bool] | None = None,
) -> bool:
    """The npc catches a false claim: it remembers, takes his word no more (trust.py), is wary of him,
    and the people around hear it. A quest, an ordinary claim and denial of a deed share this path.
    `extra`: more of the fact (the witness whose words caught him, witnesses.py)."""
    session = link.session
    world_gen = getattr(link, "world_generation", None)
    branch = chronicle.branch

    def valid() -> bool:
        return (
            not _link_closed(link)
            and branch is not None
            and link.session is session
            and getattr(link, "world_generation", None) == world_gen
            and chronicle.branch == branch
            and (guard is None or guard())
        )

    if not valid():
        return False
    day = await _day(link)
    if not valid():
        return False
    chronicle.record(
        {
            "fact": "caught",
            "quest": lie.quest,
            "npc": lie.giver,
            "name": lie.giver_name,
            "title": lie.title,
            "how": how,
            **({"said": True} if lie.said else {}),
            **({"crime": lie.crime} if lie.crime else {}),
            **(extra or {}),
            **day,
        }
    )
    if not lie.said:
        belief = {"fact": "belief", "npc": lie.giver, "quest": lie.quest, "claim": "done", "believed": False}
        chronicle.record({**belief, "source": how})
    journal.add(
        "lie_caught",
        npc=lie.giver,
        name=lie.giver_name,
        quest=lie.quest,
        how=how,
        **({"crime": lie.crime} if lie.crime else {}),
    )
    dialogue.remember(
        lie.giver,
        lie.giver_name,
        f"You caught the hero lying: he {lie.claim()}, but you {how}. You no longer take his word.",
    )
    conv = dialogue.open(lie.giver, lie.giver_name)
    if conv.intent.attitude != "hostile":
        agenda = "make the hero prove what he claims; never take his word again"
        dialogue.change_intent(
            lie.giver, lie.giver_name, body=not bool(lie.crime), attitude="wary", agenda=agenda
        )
    if lie.crime:
        # The caught fact seeds Rumors just like any lie. A deed's news travels through Social's
        # ties, respecting settlements and outlaw boundaries even on its first transition.
        return True
    people: list[dict[str, Any]] = []
    try:
        people = await link.story_nearby(lie.giver, RUMOR_CM)
    except (GameError, TimeoutError) as err:
        if not isinstance(err, GameDisconnected) and valid():
            log.warning("lie %s: rumor: %s", lie.quest, err)
    if not valid():
        return True
    rumor = f"Rumor: you heard {lie.giver_name} catch the hero lying: he {lie.claim()}."
    _tell(dialogue, chronicle, lie, "caught", rumor, people, day)
    return True


def _tell(
    dialogue: DialogueManager,
    chronicle: Chronicle,
    lie: Lie,
    kind: str,
    rumor: str,
    people: list[dict[str, Any]],
    day: dict[str, int],
) -> None:
    """The people around the giver keep what they heard as a rumor; then it goes round (social.py)."""
    for p in people:
        dialogue.remember(p["npc"], p.get("name") or p["npc"], rumor)
        chronicle.record(
            {
                "fact": "rumor",
                "quest": lie.quest,
                "kind": kind,
                "about": lie.giver,
                "about_name": lie.giver_name,
                "title": lie.title,
                **({"said": True} if lie.said else {}),
                **({"crime": lie.crime} if lie.crime else {}),
                "from": lie.giver,
                "from_name": lie.giver_name,
                "to": p["npc"],
                "hops": 1,
                "how": "heard",
                **day,
            }
        )


async def _day(link: GameLink) -> dict[str, int]:
    """The game day, for the facts of a lie (a rumor of it is news for a while); empty if the game says
    nothing."""
    try:
        return {"day": int((await link.story_state()).get("day", 0))}
    except (GameError, TimeoutError):
        return {}


def _m(cm: float) -> int:
    return max(1, round(cm / 100))


def _fields_of() -> list[str]:
    return list(Quest.__dataclass_fields__)


def _fields(q: Quest) -> Fact:
    return {k: getattr(q, k) for k in _fields_of() if k not in ("paid", "lie", "found_out")}
