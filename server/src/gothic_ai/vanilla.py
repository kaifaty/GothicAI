"""The scripts' quests in the giver's conversation, and the hero's lies about them (story-graph.md, stage 5).

A quest of the scripts (Lobart's turnips) ends in a dialog whose effects are lifted into the graph and checked
against the VM (`storygraph --effects`). In a conversation the npc that ends it sees what it expects from the
hero (what it asked for, the reward) and may take his word that it is done (`accept_quest`). The code plays
the ending as the scripts would in a world where his claim is true — he has the turnips: the quest variable,
the experience, the reward (the first choice that pays), the journal. The giver may waive items, deaths or
conversations (`amend_quest`, saved as `quest_terms`), withhold its payment (`pay: none`), or cancel its own
non-plot quest (`drop_quest`). Experience and continuation still play on completion. Only items the hero
really has are taken. Waived or witnessed terms are never his lie; the actual truth is still recorded.

Whether the npc believes him is up to its model, in character, but on what the code shows it, so the player
can read and play it:
- what it sees for itself: the items he has on him (he hands them over, the rest is his word), the people
  that must be dead — before its eyes (the engine's own sight: not behind a wall), remembered from their
  death or body (`seen_dead` in the save branch), a short walk away (60 m), or too far to check;
- what it knows of his word (trust.py): lies of his it knows of, rumors, claims of his that were true.
What it sees it does not take on his word: with someone alive before its eyes, or once he lied to it and
it has not seen the claim true, `accept_quest` is refused. Its own mistaken sight is no lie of the hero's.
It may go and see for itself (`check_claim`):
it walks there, and what it sees decides — he lied (caught) or it pays. It may call him a liar to his face
when it sees the claim false (`expose_lie`). A lie seen through before it pays costs him its trust and a
rumor (quests.caught); a lie believed is found out later by a rule:
- fetch (bring items): the next morning the npc misses what he did not bring, unless a later step of the
  quest got it;
- kill (someone must be dead): the npc sees them alive within 20 m (and not behind a wall);
- other claims (talked to someone, a variable) are not found out by a rule yet.
Then the same happens as with the director's quests (quests.unmask): memory, hostility, the scripts, rumors.
"""

from __future__ import annotations

import asyncio
import inspect
import logging
from collections import Counter
from collections.abc import Callable, Coroutine, Mapping
from dataclasses import dataclass, field, replace
from typing import TYPE_CHECKING, Any

from .chronicle import Chronicle, Fact
from .contracts import GOLD, gold_text
from .director import topic_titles
from .game import GameDisconnected, GameError, GameLink
from .gamedata.storygraph import Expr, Node, StoryGraph, walk
from .journal import Journal
from .knowledge import Partial, StoryState
from .llm import Tool, ToolCall
from .protocol import GameMessage, Hello, Loading, Session, Snapshot, WorldLoaded
from .quest_tools import _QUEST_ARG, AMEND, AMEND_TOOL, DROP, DROP_TOOL
from .quests import SEE_CM, Lie, caught, unmask
from .trust import WORD_BROKEN, Trust
from .turn import ToolOutcome
from .validator import Rules

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager

log = logging.getLogger(__name__)

ACCEPT = "accept_quest"
ACCEPT_NOW = (
    f"You can accept completion now. Call {ACCEPT} to pay the reward."
)
CHECK = "check_claim"
EXPOSE = "expose_lie"
GIVE = "give_quest"
CHECK_CM = 6000  # how far an npc goes to see for itself
LOOK_CM = 1800  # how close it comes to what it goes to see
WALK_TIMEOUT_MS = 120_000
BACK_CM = 300  # how close it comes back to the hero to tell him
LOG_RUNNING, LOG_SUCCESS, LOG_OBSOLETE = 1, 2, 4
STATUS = {1: "LOG_RUNNING", 2: "LOG_SUCCESS", 3: "LOG_FAILED", 4: "LOG_OBSOLETE"}
CHECK_EVERY_S = 1.0
MORNING_EVERY_S = 5.0
HERO = (["inst", "OTHER"], ["inst", "HERO"])
# engine calls in an ending that only show something: they don't keep the ending from being played
COSMETIC_CALLS = ("AI_", "PRINT", "SND_", "WLD_PLAYEFFECT", "MDL_", "B_SAY", "B_ENDPRODUCTIONDIALOG")
# the npc in the hero's party, as a companion's dialog marks it (story_effect `party`, v30)
PARTY = ["int", 15, "AIV_PARTYMEMBER"]
MAX_SAID = 600  # characters of the scripts' lines of a dialog shown to the npc's model
Token = tuple[int, int, str | None, int]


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
class _VanillaIndex:
    branch: str | None = None
    seq: int = 0
    quest_outcomes: set[Any] = field(default_factory=set)
    unpaid_outcomes: set[Any] = field(default_factory=set)
    vanilla_rewards: set[Any] = field(default_factory=set)
    found_out_quest_npc: set[tuple[Any, Any]] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.quest_outcomes.clear()
        self.unpaid_outcomes.clear()
        self.vanilla_rewards.clear()
        self.found_out_quest_npc.clear()

    def ingest(self, fact: Fact) -> None:
        kind = fact.get("fact")
        if not isinstance(kind, str):
            return
        if kind == "quest_outcome":
            q = fact.get("quest")
            if _hashable(q):
                self.quest_outcomes.add(q)
                if fact.get("pay") == "none":
                    self.unpaid_outcomes.add(q)
        elif kind == "vanilla_reward":
            q = fact.get("quest")
            if _hashable(q):
                self.vanilla_rewards.add(q)
        elif kind == "found_out":
            q, npc = fact.get("quest"), fact.get("npc")
            if _hashable(q) and _hashable(npc):
                self.found_out_quest_npc.add((q, npc))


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

ACCEPT_TOOL = Tool(
    ACCEPT,
    "Accept completion of a listed quest and choose the payment only if you believe the hero did the "
    "work. You will receive the requested goods the hero carries. Decide whether you believe any claim "
    "about the rest. The exchange follows your spoken line.",
    {
        **_QUEST_ARG,
        "properties": {
            **_QUEST_ARG["properties"],
            "pay": {
                "type": ["string", "null"],
                "enum": ["full", "none", None],
                "description": (
                    "full: pay the promised reward. none: give no goods, for example if someone else did "
                    "the work. The hero still gets experience. null means full."
                ),
            },
        },
        "required": ["quest", "pay"],
    },
)
CHECK_TOOL = Tool(
    CHECK,
    "Go and verify a claim in person when the situation permits. You will leave after speaking and "
    "receive a report. Confront the hero if the claim was false or pay the reward if true.",
    _QUEST_ARG,
)
GIVE_TOOL = Tool(
    GIVE,
    "Give a listed quest once you have agreed on it in conversation. After you speak, the game starts the "
    "quest and adds the journal entry.",
    _QUEST_ARG,
)
EXPOSE_TOOL = Tool(
    EXPOSE,
    "Confront the hero only if he claimed to have completed the work and you can see that he lied. You "
    "will remember this and bystanders will hear.",
    _QUEST_ARG,
)


@dataclass
class Claim:
    """What the hero must have done for the ending, as its condition says: items he has, people dead,
    dialogs he heard, variables."""

    items: dict[str, int] = field(default_factory=dict)
    dead: list[str] = field(default_factory=list)  # npc symbols
    knows: list[str] = field(default_factory=list)
    vars: dict[str, int] = field(default_factory=dict)
    # the npc's own dialogs: what they say it may have told him in a conversation as well
    own: list[str] = field(default_factory=list)
    fns: list[str] = field(
        default_factory=list
    )  # helper predicates of the scripts that hold (C_BragoBanditsDead)

    @property
    def removable(self) -> list[str]:
        return list(dict.fromkeys([*self.dead, *self.items, *self.knows]))

    def select(self, ids: set[str]) -> Claim:
        """Only the removable terms with these ids, without script state or helper assumptions."""
        return Claim(
            items={i: n for i, n in self.items.items() if i in ids},
            dead=[d for d in self.dead if d in ids],
            knows=[k for k in self.knows if k in ids],
        )

    @property
    def kind(self) -> str:
        return "fetch" if self.items else "kill" if self.dead else "talk" if self.knows else "other"

    def assume(self, e: Any, graph: StoryGraph) -> Any:
        """The expression in the world where the claim is true."""
        if not isinstance(e, list) or not e:
            return e
        if e[0] == "call" and len(e) >= 3:
            if e[1] == "NPC_HASITEMS" and len(e) == 4 and e[2] in HERO and _sym(e[3]) in self.items:
                return ["int", self.items[_sym(e[3])]]
            if e[1] == "NPC_ISDEAD" and _npc(e[2], graph) in self.dead:
                return ["int", 1]
            if (
                e[1] == "NPC_KNOWSINFO"
                and len(e) == 4
                and e[2] in HERO
                and _sym(e[3]) in [*self.knows, *self.own]
            ):
                return ["int", 1]
            if e[1] == "NPC_GETDISTTOWP" and e[2] == ["inst", "SELF"]:
                return ["int", 0]  # where the npc stands is the place of its dialog: it talks with him there
        if e[0] == "fn" and len(e) == 2:
            if e[1] in self.fns:
                return ["int", 1]
            helper = graph.functions.get(e[1])
            if (
                (self.dead or self.items or self.knows)
                and helper
                and helper.get("lifted")
                and not helper.get("params")
            ):
                return self.assume(helper["body"], graph)
        if e[0] == "var" and len(e) == 2 and e[1] in self.vars:
            return ["int", self.vars[e[1]]]
        if e[0] in ("int", "str", "var", "inst", "sym", "param", "unknown"):
            return e
        if e[0] == "field":
            return [e[0], self.assume(e[1], graph), *e[2:]]
        if e[0] in ("call", "fn"):
            return [e[0], e[1], *(self.assume(a, graph) for a in e[2:])]
        return [e[0], *(self.assume(a, graph) for a in e[1:])]


@dataclass
class Target:
    """Someone the claim says is dead, where the npc could see it."""

    npc: str
    name: str
    alive: bool
    distance: float | None  # cm from the npc; None: not in this world
    visible: bool | None = None  # the npc sees it now (the engine's sight); None: unknown, by distance
    remembered: str | None = None  # how the npc saw it dead on this save branch

    @property
    def seen(self) -> bool:
        if self.visible is not None:
            return self.visible
        return self.distance is not None and self.distance <= SEE_CM

    @property
    def seen_dead(self) -> bool:
        """Its remembered sight, unless it sees this person alive now."""
        return not self.alive if self.seen else self.remembered is not None

    @property
    def walk(self) -> bool:
        """Not seen from here, but a short walk away."""
        return (
            not self.seen and not self.seen_dead and self.distance is not None and self.distance <= CHECK_CM
        )

    @property
    def state(self) -> str:
        if self.seen:
            return f"{('alive' if self.alive else 'dead')}, in plain sight"
        if self.remembered:
            how = {
                "killed": "you killed them yourself",
                "saw_die": "you saw them die",
                "saw_body": "you saw the body",
            }[self.remembered]
            return f"dead: {how}"
        if self.walk:
            return f"{_m(self.distance or 0)} m away, out of sight"
        return "you have not seen them"


@dataclass
class Offer:
    """A quest in progress that the npc can accept as done, what accepting it does, and what of the hero's
    claim the npc can see for itself."""

    quest: str
    title: str
    npc: str
    ending: str
    claim: Claim
    truth: Expr  # the ending's condition as it is: true if the hero really did it
    effects: list[dict[str, Any]]  # what the ending does in the claimed world; takes marked "take"
    reward: str
    needs: str
    names: dict[str, str]  # item instance -> name in the game
    have: dict[str, int] = field(default_factory=dict)  # fetch: what of it the hero has on him
    targets: list[Target] = field(default_factory=list)  # kill: where they are
    said: str = ""  # what the npc says in the ending in the scripts
    asked: bool = True  # the quest is in progress: the npc asked him; else he did it unasked
    original: Claim = field(default_factory=Claim)
    terms: list[Fact] = field(default_factory=list)
    dropped: list[str] = field(default_factory=list)
    term_names: dict[str, str] = field(default_factory=dict)
    unseen_helpers: bool = False

    @property
    def waived(self) -> Claim:
        return self.original.select(set(self.dropped))

    @property
    def all_removed(self) -> bool:
        return bool(self.dropped) and not (self.claim.removable or self.claim.vars or self.unseen_helpers)

    def items(self, counts: dict[str, int] | None = None) -> str:
        """The items of the claim in the game's words (with other counts: what is missing...)."""
        counts = self.claim.items if counts is None else counts
        return ", ".join(f"{self.names.get(i, i)} ×{n}" for i, n in counts.items() if n > 0)

    def missing(self) -> dict[str, int]:
        return {i: n - min(n, self.have.get(i, 0)) for i, n in self.claim.items.items()}

    def on_him(self) -> str:
        """What of the items he has on him: «Репа ×5 из 20»."""
        return ", ".join(
            f"{self.names.get(i, i)} ×{self.have.get(i, 0)} of {n}" for i, n in self.claim.items.items()
        )

    def alive_in_view(self) -> Target | None:
        alive = [t for t in self.targets if t.alive and t.seen]
        return min(alive, key=lambda t: t.distance or 0) if alive else None

    def seen_false(self) -> str | None:
        """What the npc sees for itself that says the claim is false; None if it sees nothing of the kind."""
        if any(self.missing().values()):
            return f"the hero carries only {self.on_him()}"
        if (t := self.alive_in_view()) is not None:
            return f"you can see {t.name} alive, {_m(t.distance or 0)} m away"
        return None

    def seen_true(self) -> bool:
        """The npc has seen all the claim says: the items on him, the people dead."""
        visible = bool(self.claim.items or self.claim.dead) or self.all_removed
        return (
            visible
            and not self.claim.knows
            and not self.claim.vars
            and not self.unseen_helpers
            and not any(self.missing().values())
            and all(t.seen_dead for t in self.targets)
        )

    def reachable(self) -> Target | None:
        """The nearest of the claim's people the npc does not see from here but could go and see."""
        if self.seen_false() is not None:
            return None
        near = [t for t in self.targets if t.walk]
        return min(near, key=lambda t: t.distance or 0) if near else None

    def evidence(self) -> str | None:
        """What the npc sees for itself, in words for its model."""
        parts = []
        if self.claim.items:
            if not any(self.missing().values()):
                parts.append(
                    f"the hero carries all of it: {self.items()}. Once handed over, the task is complete"
                )
            else:
                parts.append(
                    f"the hero carries {self.on_him()} and can hand it over now. Only the hero's word "
                    "accounts for the rest"
                )
        seen = [t for t in self.targets if t.seen]
        if seen:
            alive = [t for t in seen if t.alive]
            dead = [t for t in seen if not t.alive]
            what = "; ".join(
                f"{_names(group)} — {state}"
                for group, state in (
                    (alive, "alive"),
                    (dead, "dead"),
                )
                if group
            )
            parts.append(f"in plain sight: {what}")
        for t in self.targets:
            if t.remembered and t.seen_dead and not t.seen:
                parts.append(f"{t.name} — {t.state}")
        near = [t for t in self.targets if t.walk]
        if near:
            ds = sorted(_m(t.distance or 0) for t in near)
            span = f"{ds[0]}–{ds[-1]}" if ds[0] != ds[-1] else f"{ds[0]}"
            parts.append(
                f"{_names(near)}, {span} m away and out of sight: you can go and see for yourself ({CHECK})"
            )
        far = [t for t in self.targets if not t.seen and not t.walk and not t.seen_dead]
        if far:
            parts.append(f"{_names(far)} is too far away to check yourself")
        return "; ".join(parts) or None


@dataclass
class Start:
    """A quest the npc gives in a dialog of its own, as that dialog would give it now: for a conversation
    in which the two agree on it."""

    quest: str
    title: str
    npc: str
    dialog: str
    description: str  # what the hero says in the menu for it
    effects: list[dict[str, Any]]  # what the dialog does, in the bridge's words
    said: str  # what the npc says in it
    reward: str  # the ending's reward, already known before the quest is given


@dataclass
class Told:
    """A quest the hero claimed to have done and was believed."""

    quest: str
    npc: str
    npc_name: str
    title: str
    reward: str
    lie: bool
    kind: str = ""
    day: int = 0
    tag: str = ""  # kill: the people that must be dead, watched under this tag
    targets: list[str] = field(default_factory=list)
    items: str = ""  # fetch: what he claimed to have brought and did not, as words
    follow: list[str] = field(default_factory=list)  # fetch: later steps that would have got the items
    found_out: bool = False


class VanillaQuests:
    """The scripts' quests for the conversational model (a TurnExtension) and the rules that find lies out."""

    _world: int = 0
    _loading: bool = False
    _closed: bool = False
    _seen_world_gen: int = 0

    def __init__(
        self,
        link: GameLink,
        dialogue: DialogueManager,
        chronicle: Chronicle,
        graph: StoryGraph,
        *,
        hero_distance: Callable[[str], float | None] | None = None,
        journal: Journal | None = None,
        trust: Trust | None = None,
        quest_rewards: Mapping[str, Mapping[str, int]] | None = None,
    ) -> None:
        self.link = link
        self.dialogue = dialogue
        self.chronicle = chronicle
        self.graph = graph
        self.hero_distance = hero_distance or (lambda _npc: None)
        self.journal = journal or dialogue.journal
        self.trust = trust or Trust(chronicle)
        if quest_rewards is None:
            from .worldpack import WorldPack

            rewards = WorldPack.default().quest_rewards
        else:
            rewards = quest_rewards
        self.quest_rewards: dict[str, dict[str, int]] = {k: dict(v) for k, v in rewards.items()}
        self.plot_vars = Rules.of(graph, plot_npcs=()).plot_vars
        self.titles = topic_titles(graph)
        self._topic_uses = Counter(t for q in graph.quests.values() for t in q.topics)
        self.offers: dict[str, dict[str, Offer]] = {}  # npc -> quest -> offer, as of its last turn
        self.checking: dict[str, Offer] = {}  # npc -> the quest it has gone to check
        self.told: dict[str, Told] = {}
        self.seen_dead: dict[tuple[str, str], str] = {}  # (giver, target) -> how it saw the target dead
        self.terms: dict[tuple[str, str], list[Fact]] = {}  # (giver, quest) -> amendments in this branch
        self.unpaid: set[str] = set()  # no bonus, including a later native success notification
        self._endings: dict[str, list[Node]] = {}  # npc -> dialogs of its that end a quest with success
        self._starts: dict[str, list[tuple[str, Node]]] = {}  # npc -> the quests its dialogs give, and those
        for q in graph.quests.values():
            for id in sorted(q.success):
                node = graph.nodes[id]
                self._endings.setdefault(node.npc, []).append(node)
            for id in sorted(q.running):
                node = graph.nodes[id]
                if not _ends(node):
                    self._starts.setdefault(node.npc, []).append((q.var, node))
        self.starts: dict[str, dict[str, Start]] = {}  # npc -> quest -> start, as of its last turn
        self._background: set[asyncio.Task[Any]] = set()
        self._reward_lock = asyncio.Lock()
        self._world = 0
        self._loading = False
        self._closed = False
        self._seen_world_gen = _world_generation(link)
        self._stop_event = asyncio.Event()
        dialogue.extensions.append(self)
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

    def _cancel_background(self) -> None:
        for task in tuple(getattr(self, "_background", ())):
            if not task.done() and not task.cancelling():
                task.cancel()

    def _spawn(self, coro: Coroutine[Any, Any, Any], *, fact: Fact | None = None) -> None:
        if self._closed:
            coro.close()
            return
        task = asyncio.create_task(coro)
        self._background.add(task)

        def finished(done: asyncio.Task[Any]) -> None:
            self._background.discard(done)
            if not done.cancelled() and (err := done.exception()) is not None:
                if fact is not None:
                    log.warning("vanilla: fact %s: %s", fact, err, exc_info=err)
                else:
                    log.warning("vanilla: background task failed: %s", err, exc_info=err)

        task.add_done_callback(finished)

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._world += 1
        self._seen_world_gen = _world_generation(getattr(self, "link", None))
        self.offers.clear()
        self.starts.clear()
        self.checking.clear()
        self._cancel_background()

    def _schedule_watch(self) -> None:
        token = self._token()
        if self._valid(token):
            self._spawn(self._watch(token=token))

    async def close(self) -> None:
        was_closed = self._closed
        self._closed = True
        if not was_closed:
            self._world += 1
            stop_event = getattr(self, "_stop_event", None)
            if stop_event is not None:
                stop_event.set()
            for attr in ("offers", "starts", "checking"):
                mapping = getattr(self, attr, None)
                if isinstance(mapping, dict):
                    mapping.clear()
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
        background = getattr(self, "_background", None)
        tasks = tuple(background) if background is not None else ()
        self._cancel_background()
        if tasks:
            await asyncio.gather(*tasks, return_exceptions=True)

    # --- the conversation (TurnExtension) ------------------------------------------------------

    async def prepare(self, npc: str) -> None:
        """The quests in progress this npc can accept, and what accepting each does, from the game; and the
        quests it can give him."""
        token = self._token()
        npc = npc.upper()
        if not self._valid(token):
            self.offers.pop(npc, None)
            self.starts.pop(npc, None)
            return
        endings = self._endings.get(npc, [])
        begins = self._starts.get(npc, [])
        if not endings and not begins:
            return
        quests = sorted({q for n in endings for q in _ends(n)} | {q for q, _ in begins})
        items = {i for n in [*endings, *(n for _, n in begins)] for i in _items(n)}
        items.update(i for q in quests for i in self.quest_rewards.get(q, {}))
        try:
            state = await self.link.story_state(
                vars=quests, items=sorted(items | {GOLD}), knows=sorted({n.id for _, n in begins})
            )
        except (GameError, TimeoutError):
            if not self._valid(token):
                return
            raise
        if not self._valid(token):
            return
        names = state.get("items", {})
        offers: dict[str, Offer] = {}
        for node in endings:
            for quest in _ends(node):
                # a quest in progress; or one whose ending says itself what it wants of it: Cavalorn's «С
                # бандитами покончено» wants it not begun (the hero killed them without being asked)
                running = state.get("vars", {}).get(quest) == LOG_RUNNING
                if (
                    state.get("vars", {}).get(quest) in (2, 3, 4)
                    or not (running or _reads(self._condition(node), quest))
                    or quest in offers
                    or quest in self.told
                    or (npc in self.checking and self.checking[npc].quest == quest)
                ):
                    continue
                if any(o.ending == node.id for o in offers.values()):
                    continue  # one ending of two quests (Andre's and Lobart's bugs): offered once
                offer = await self._offer(node, quest, npc, names, running, token=token)
                if not self._valid(token):
                    return
                if offer is not None:
                    offers[quest] = offer
        await self._evidence(npc, list(offers.values()), token=token)
        if not self._valid(token):
            return
        if (checking := self.checking.get(npc)) is not None:
            offers.pop(checking.quest, None)
        self.offers[npc] = offers
        starts: dict[str, Start] = {}
        for quest, node in begins:
            given = state.get("vars", {}).get(quest) != 0 or (state.get("knows") or {}).get(node.id)
            if given or quest in starts or quest in self.told:
                continue
            start = await self._start(node, quest, npc, names, token=token)
            if not self._valid(token):
                return
            if start is not None:
                starts[quest] = start
        if not self._valid(token):
            return
        self.starts[npc] = starts

    async def _evidence(self, npc: str, offers: list[Offer], *, token: Token | None = None) -> None:
        """What of each claim the npc can see for itself: the items the hero has on him, where the people
        that must be dead are."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        items = sorted({i for o in offers for i in o.claim.items})
        dead = sorted({d for o in offers for d in o.original.dead})
        if items:
            try:
                have = await self.link.story_eval(
                    npc, [["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", i]] for i in items]
                )
            except (GameError, TimeoutError):
                if not self._valid(token):
                    return
                raise
            if not self._valid(token):
                return
        else:
            have = []
        counts = {i: int(v or 0) for i, v in zip(items, have, strict=False)}
        if dead:
            try:
                people = (await self.link.story_state(npcs=dead, near=npc)).get("npcs", {})
            except (GameError, TimeoutError):
                if not self._valid(token):
                    return
                raise
            if not self._valid(token):
                return
        else:
            people = {}
        for o in offers:
            o.term_names = {
                **{i: o.names.get(i, i) for i in o.original.items},
                **{d: (people.get(d) or {}).get("name") or d for d in o.original.dead},
                **{
                    k: self.graph.nodes[k].description if k in self.graph.nodes else k
                    for k in o.original.knows
                },
            }
            o.have = {i: counts.get(i, 0) for i in o.claim.items}
            o.targets = [_target(d, people.get(d) or {}) for d in o.claim.dead]
            for target in o.targets:
                if target.seen and not target.alive:
                    self._remember_dead(npc, target.npc, "saw_body")
                target.remembered = self.seen_dead.get((npc, target.npc))
            self._needs(o)

    def _needs(self, offer: Offer) -> None:
        offer.needs = (
            f"you waived all requirements and can accept completion ({ACCEPT})"
            if offer.all_removed
            else _needs(
                offer.claim, offer.names | offer.term_names, self.graph, self.graph.nodes[offer.ending]
            )
        )

    def _apply_terms(self, offer: Offer) -> None:
        offer.terms = list(self.terms.get((offer.npc, offer.quest), []))
        offer.dropped = list(dict.fromkeys(d for f in offer.terms for d in f["drop"]))
        remaining = offer.original.select(set(offer.original.removable) - set(offer.dropped))
        offer.claim = replace(
            offer.original, items=remaining.items, dead=remaining.dead, knows=remaining.knows
        )
        offer.targets = [t for t in offer.targets if t.npc in offer.claim.dead]
        offer.have = {i: n for i, n in offer.have.items() if i in offer.claim.items}
        self._needs(offer)

    def situation(self, npc: str) -> str | None:
        if not self._active_sync():
            return None
        npc = npc.upper()
        lines = []
        for o in self.offers.get(npc, {}).values():
            seen = o.evidence()
            if seen and npc in self.checking:
                seen = seen.replace(f": you can go and see for yourself ({CHECK})", "")
            refusal = self._refusal(npc, o)
            targets = {t.npc: t for t in o.targets}
            terms = []
            for i in o.claim.removable:
                term = f"{i} — {o.term_names.get(i, i)}"
                if i in targets:
                    term += f" ({targets[i].state})"
                elif i in o.claim.items:
                    term += f" (the hero carries {o.have.get(i, 0)} of {o.claim.items[i]})"
                terms.append(term)
            lines.append(
                (
                    f"You asked the hero to complete “{o.title}” (ID {o.quest}). "
                    if o.asked
                    else (
                        f"The hero may claim to have completed “{o.title}” (ID {o.quest}) without being "
                        "asked. "
                    )
                )
                + (
                    f"You waived all requirements and can accept completion ({ACCEPT}). "
                    if o.all_removed
                    else f"Accept completion when {o.needs}. "
                )
                + (
                    f"Promised reward (pay: full): {o.reward}. With pay: none you give no goods. The hero "
                    "still receives experience. "
                )
                + "".join(
                    f"You waived: {', '.join(o.term_names.get(d, d) for d in f['drop'])} — “{f['why']}”. "
                    for f in o.terms
                )
                + (
                    f"Requirements you can waive ({AMEND}): " + "; ".join(terms) + ". "
                    if o.asked and o.quest not in self.plot_vars and o.claim.removable
                    else ""
                )
                + (
                    f"Your original line on completion (paraphrase it in the game's language): {o.said} "
                    if o.said and refusal is None
                    else ""
                )
                + (
                    f"What you see yourself: {seen}."
                    if seen
                    else "You have not seen for yourself whether the hero did it."
                )
            )
            if refusal is not None:
                t = o.alive_in_view()
                reason = (
                    f"{t.name} is alive in front of you, {_m(t.distance or 0)} m away"
                    if t is not None
                    else "you distrust the hero's word and lack firsthand proof"
                )
                hint = (
                    f" You can go and check ({CHECK})."
                    if npc not in self.checking and o.reachable()
                    else f" You can confront the hero about the lie ({EXPOSE})." if o.seen_false() else ""
                )
                lines.append(
                    f"Cannot accept completion yet: {reason}. Wait until the quest is accepted before "
                    f"saying you have paid.{hint}"
                )
            elif o.seen_true():
                lines.append(ACCEPT_NOW)
        if checking := self.checking.get(npc):
            lines.append(
                f"You went to check whether the hero completed “{checking.title}”. Decide based on what "
                "you see. Wait until you return before accepting completion or saying you will pay."
            )
        for st in self.starts.get(npc, {}).values():
            lines.append(
                f"You can give the hero “{st.title}” (ID {st.quest}). In the original conversation, the "
                f"hero says “{st.description}”"
                + (f" and you say: {st.said}" if st.said else "")
                + f". Reward: {st.reward}. Once you agree on the quest, give it with {GIVE}."
            )
        for t in self.told.values():
            if t.npc != npc:
                continue
            if t.found_out:
                lines.append(f"You know the hero lied about “{t.title}” and took the reward.")
            elif t.quest in self.unpaid:
                lines.append(f"You accepted “{t.title}” without paying from your own goods. {t.reward}.")
            else:
                lines.append(f"You accepted “{t.title}” and gave the reward: {t.reward}.")
        return "\n".join(lines) or None

    all_tools: tuple[Tool, ...] = (ACCEPT_TOOL, CHECK_TOOL, EXPOSE_TOOL, GIVE_TOOL, AMEND_TOOL, DROP_TOOL)

    def _sync_index(self) -> _VanillaIndex | None:
        if not _can_index(self.chronicle):
            return None
        idx = getattr(self, "_index", None)
        if idx is None:
            idx = self._index = _VanillaIndex()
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

    def _has_outcome(self, quest: Any, idx: _VanillaIndex | None = None) -> bool:
        if idx is None:
            idx = self._sync_index()
        if idx is not None and _hashable(quest):
            return quest in idx.quest_outcomes
        return any(f.get("quest") == quest for f in self.chronicle.facts("quest_outcome"))

    def _has_unpaid_outcome(self, quest: Any) -> bool:
        if _hashable(quest) and (idx := self._sync_index()) is not None:
            return quest in idx.unpaid_outcomes
        return any(
            f.get("quest") == quest and f.get("pay") == "none"
            for f in self.chronicle.facts("quest_outcome")
        )

    def _has_vanilla_reward(self, quest: Any) -> bool:
        if _hashable(quest) and (idx := self._sync_index()) is not None:
            return quest in idx.vanilla_rewards
        return any(f.get("quest") == quest for f in self.chronicle.facts("vanilla_reward"))

    def _has_found_out(self, quest: Any, npc: Any) -> bool:
        if _hashable(quest) and _hashable(npc) and (idx := self._sync_index()) is not None:
            return (quest, npc) in idx.found_out_quest_npc
        return any(
            f.get("quest") == quest and f.get("npc") == npc
            for f in self.chronicle.facts("found_out")
        )

    def tools(self, npc: str) -> list[Tool]:
        if not self._active_sync():
            return []
        npc = npc.upper()
        offers = list(self.offers.get(npc, {}).values())
        tools = [ACCEPT_TOOL] if any(self._refusal(npc, o) is None for o in offers) else []
        if npc not in self.checking and any(o.reachable() for o in offers):
            tools.append(CHECK_TOOL)
        if any(o.seen_false() for o in offers):
            tools.append(EXPOSE_TOOL)
        if self.starts.get(npc):
            tools.append(GIVE_TOOL)
        checking = [self.checking[npc]] if npc in self.checking else []
        idx = self._sync_index()
        mutable = [
            o for o in [*offers, *checking]
            if o.asked and o.quest not in self.plot_vars
            and not self._has_outcome(o.quest, idx)
        ]
        if any(o.claim.removable for o in mutable):
            tools.append(AMEND_TOOL)
        if mutable:
            tools.append(DROP_TOOL)
        return tools

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        if call.name not in (ACCEPT, CHECK, EXPOSE, GIVE, AMEND, DROP):
            return None
        quest = str(call.arguments.get("quest", "")).upper()
        if call.name != GIVE and quest not in self.graph.quests:
            return None
        token = self._token()
        if not self._valid(token):
            return ToolOutcome("Rejected: the world is reloading.", "rejected")
        if call.name == GIVE:
            start = self.starts.get(conv.npc, {}).pop(quest, None)
            if start is None:
                return ToolOutcome("Rejected: you have no such quest to give the hero.", "rejected")

            async def give() -> tuple[str, bool]:
                return await self._give(start, conv, token=token)

            dialogue.after_speech(conv, give)
            return ToolOutcome("Accepted: the hero will receive the quest after you speak.", "accepted")
        checking = self.checking.get(conv.npc)
        if checking is not None and call.name == ACCEPT and checking.quest == quest:
            return ToolOutcome(
                "Rejected: you are already on your way to check. Decide based on what you find.", "rejected"
            )
        offers = self.offers.get(conv.npc, {})
        offer = checking if call.name == CHECK and checking is not None else offers.get(quest)
        if offer is None and call.name in (AMEND, DROP) and checking is not None:
            if checking.quest == quest and not self._has_outcome(quest):
                offer = checking
        if offer is None:
            return ToolOutcome("Rejected: you are not expecting the hero to complete that task.", "rejected")
        if call.name in (AMEND, DROP):
            if not offer.asked:
                return ToolOutcome("Rejected: you did not give the hero that quest.", "rejected")
            if quest in self.plot_vars:
                return ToolOutcome("Rejected: main story quests cannot be changed or cancelled.", "rejected")
            why = str(call.arguments.get("why", ""))
            if call.name == AMEND:
                return self._amend(offer, conv, call.arguments.get("drop", []), why)
            offers.pop(quest, None)

            async def drop() -> tuple[str, bool]:
                return await self._drop(offer, conv, why, token=token)

            dialogue.after_speech(conv, drop)
            return ToolOutcome("Accepted: the quest will close without a reward after you speak.", "accepted")
        if call.name == CHECK:
            return self._go_check(conv, offer, token=token)
        if call.name == EXPOSE:
            return self._expose(conv, offer, token=token)
        pay = call.arguments.get("pay", "full")
        if pay is None:
            pay = "full"
        if pay not in ("full", "none"):
            return ToolOutcome("Rejected: pay must be full or none.", "rejected")
        if refusal := self._refusal(conv.npc, offer):
            return ToolOutcome(refusal, "rejected")
        offers.pop(quest)

        async def job() -> tuple[str, bool]:
            return await self._accept(offer, conv, pay=pay, token=token)

        dialogue.after_speech(conv, job)
        payment = "you will pay the promised reward" if pay == "full" else "you will give no goods"
        return ToolOutcome(
            (
                f"Accepted: after you speak you will accept completion and {payment}. The hero still gets "
                "the experience."
            ),
            "accepted",
        )

    def _refusal(self, npc: str, offer: Offer) -> str | None:
        """What it sees for itself, it does not take on the hero's word."""
        if (t := offer.alive_in_view()) is not None:
            return (
                f"Rejected: you can see {t.name} alive, {_m(t.distance or 0)} m away. Trust your own eyes."
            )
        if self.trust.broken(npc) and not offer.seen_true():
            hint = f" You can go and check for yourself ({CHECK})." if offer.reachable() else ""
            return f"Rejected: {self.trust.of(npc).broken_reason()}. {WORD_BROKEN}{hint}"
        return None

    def _amend(self, offer: Offer, conv: Conversation, drop: Any, why: str) -> ToolOutcome:
        if not isinstance(drop, list) or not drop or not all(isinstance(d, str) for d in drop):
            return ToolOutcome("Rejected: supply IDs of requirements listed in the situation.", "rejected")
        ids = list(dict.fromkeys(d.upper() for d in drop))
        for id in ids:
            if id not in offer.claim.removable:
                script = id in offer.claim.vars or id in offer.claim.fns or _reads(offer.truth, id)
                why_not = (
                    "this requirement cannot be waived"
                    if script
                    else ("this requirement is not part of the agreement")
                )
                return ToolOutcome(f"Rejected: {id} — {why_not}.", "rejected")
        fact = {
            "fact": "quest_terms",
            "quest": offer.quest,
            "npc": offer.npc,
            "name": conv.persona.name,
            "drop": ids,
            "why": why,
        }
        self.chronicle.record(fact)
        self.journal.add("quest_amended", **{k: v for k, v in fact.items() if k != "fact"})
        self._apply_terms(offer)
        next_step = (
            "You are on your way to check. Decide based on what you find"
            if offer.all_removed and self.checking.get(conv.npc) is offer
            else offer.needs if not offer.all_removed else "You can accept completion (accept_quest)"
        )
        return ToolOutcome(
            "Accepted. You waived: "
            + ", ".join(offer.term_names.get(d, d) for d in ids)
            + f". {next_step}.",
            "accepted",
        )

    def _outcome(self, offer: Offer, how: str, pay: str, why: str | None = None) -> None:
        self.chronicle.record(
            {
                "fact": "quest_outcome",
                "quest": offer.quest,
                "npc": offer.npc,
                "how": how,
                "drop": offer.dropped,
                "why": [f["why"] for f in offer.terms] + ([why] if why is not None else []),
                "pay": pay,
            }
        )

    async def _drop(
        self, offer: Offer, conv: Conversation, why: str, *, token: Token | None = None
    ) -> tuple[str, bool]:
        token = self._token() if token is None else token
        if not self._valid(token):
            return "", False
        effects = [{"do": "set", "var": offer.quest, "value": LOG_OBSOLETE}]
        effects += [
            {"do": "journal", "topic": title, "text": "", "status": "LOG_OBSOLETE"}
            for topic, title in self.graph.quests[offer.quest].topics.items()
            if title and self._topic_uses.get(topic, 0) == 1  # a shared topic (the militia's) stays open
        ]
        try:
            await self.link.story_effect(offer.npc, effects)
        except (GameError, TimeoutError) as err:
            if isinstance(err, GameDisconnected) or not self._valid(token):
                return "", False
            return f"You could not cancel “{offer.title}”: {err}", False
        if not self._valid(token):
            return "", False
        self._outcome(offer, "dropped", "none", why)
        self.journal.add(
            "quest_dropped",
            npc=offer.npc,
            name=conv.persona.name,
            quest=offer.quest,
            title=offer.title,
            why=why,
        )
        return f"You cancelled “{offer.title}”. It closed without a reward.", True

    def _go_check(
        self, conv: Conversation, offer: Offer, *, token: Token | None = None
    ) -> ToolOutcome:
        token = self._token() if token is None else token
        if conv.npc in self.checking:
            return ToolOutcome(
                "Rejected: you are already on your way to check. Decide based on what you find.", "rejected"
            )
        target = offer.reachable()
        if target is None:
            why = (
                ("you can already see that the hero is lying")
                if offer.seen_false()
                else "you cannot reach the place to check"
            )
            return ToolOutcome(f"Rejected: {why}.", "rejected")
        self.offers.get(conv.npc, {}).pop(offer.quest, None)
        self.checking[conv.npc] = offer

        async def job() -> tuple[str, bool]:
            return await self._check(offer, target, conv, token=token)

        self.dialogue.after_speech(conv, job)
        return ToolOutcome(f"Accepted: you will go and check after speaking ({target.name}).", "accepted")

    def _expose(
        self, conv: Conversation, offer: Offer, *, token: Token | None = None
    ) -> ToolOutcome:
        token = self._token() if token is None else token
        seen = offer.seen_false()
        if seen is None:
            return ToolOutcome(
                "Rejected: you have no firsthand evidence of a lie. You may still distrust the hero.",
                "rejected",
            )
        self.offers.get(conv.npc, {}).pop(offer.quest, None)
        lie = Lie(offer.quest, offer.npc, conv.persona.name, offer.title, offer.reward)

        async def job() -> tuple[str, bool]:
            if not self._valid(token):
                return "", False
            ok = await caught(
                self.link,
                self.dialogue,
                self.chronicle,
                self.journal,
                lie,
                f"you saw for yourself: {seen}",
                guard=lambda: self._valid(token),
            )
            if not ok or not self._valid(token):
                return "", False
            return f"You caught the hero lying about “{offer.title}”", True

        self.dialogue.after_speech(conv, job)
        return ToolOutcome(
            ("Accepted: you confronted the hero. You will remember this and bystanders will hear."),
            "accepted",
        )

    # --- the ending -------------------------------------------------------------------------

    async def _offer(
        self,
        node: Node,
        quest: str,
        npc: str,
        names: dict[str, str],
        running: bool = True,
        *,
        after: list[dict[str, Any]] | None = None,
        token: Token | None = None,
    ) -> Offer | None:
        """The ending as it would play if the hero's claim were true; None if it can't be played that way."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return None
        guard = next((e.get("when") for e in node.effects if _ends_effect(e, quest)), None)
        condition = self._condition(node)
        items = sorted(
            {
                _sym(e[3])
                for e in walk(_all(condition, guard))
                if e[:2] == ["call", "NPC_HASITEMS"] and len(e) == 4 and e[2] in HERO
            }
        )
        if items:
            try:
                have = await self.link.story_eval(
                    npc, [["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", i]] for i in items]
                )
            except (GameError, TimeoutError):
                if not self._valid(token):
                    return None
                raise
            if not self._valid(token):
                return None
        else:
            have = []
        claim = _claim(guard, condition, self.graph, npc, have=dict(zip(items, have, strict=True)))
        future = Claim(
            vars={e["var"]: e["value"] for e in after or [] if e["do"] == "set"},
            own=[e["info"] for e in after or [] if e["do"] == "knows"],
        )

        def assume(e: Any) -> Any:
            return future.assume(claim.assume(e, self.graph), self.graph)

        # what fires in the claimed world: the ending's effects and its choices'
        choices = [
            self.graph.nodes[e["node"]]
            for e in node.effects
            if e["do"] == "choice" and e.get("node") in self.graph.nodes
        ]
        effects = [e for n in [node, *choices] for e in n.effects]
        exprs = [
            assume(_all(condition, guard) or ["int", 1]),
            *(assume(e.get("when") or ["int", 1]) for e in effects),
        ]
        try:
            values = await self.link.story_eval(npc, exprs)
        except (GameError, TimeoutError) as err:
            if not self._valid(token):
                return None
            log.info("vanilla: %s of %s: %s", quest, npc, err)
            return None
        if not self._valid(token):
            return None
        if len(values) != len(exprs) or not values[0]:
            return None  # even with the claim true it would not be offered now (another chapter...)
        fired = {id(e) for e, v in zip(effects, values[1:], strict=True) if v}
        played: list[dict[str, Any]] = []
        if not self._play(node, quest, fired, played):
            return None
        # the first choice that pays, as the hero would take it
        picked: list[dict[str, Any]] = []
        for c in choices:
            if not any(id(e) in fired for e in node.effects if e.get("node") == c.id):
                continue
            mine: list[dict[str, Any]] = []
            if self._play(c, quest, fired, mine) and (not picked or _pays(mine) and not _pays(picked)):
                picked = mine
        played += picked
        if not any(e["do"] == "set" and e["var"] == quest for e in played):
            return None
        if not node.is_choice:
            played.append({"do": "knows", "info": node.id})  # the dialog counts as played: as heard
        reward = _reward(played + self._bonus(quest), names)
        offer = Offer(
            quest,
            self._title(quest, node.id),
            npc,
            node.id,
            claim,
            # what he did, as it is; what the npc may have told him in a conversation is no lie of his
            Claim(own=claim.own).assume(_all(condition, guard) or ["int", 1], self.graph),
            played,
            reward,
            _needs(claim, names, self.graph, node),
            names,
            said=_said(effects, fired),
            asked=running,
            original=claim,
            # A satisfied branch does not require the script state of its other alternatives.
            unseen_helpers=any(
                Partial(self.graph, StoryState()).truth(
                    claim.select(set(claim.removable)).assume(
                        self.graph.functions[fn]["body"], self.graph
                    )
                ) is not True
                for fn in claim.fns
            ),
        )
        self._apply_terms(offer)
        return offer

    async def _start(
        self,
        node: Node,
        quest: str,
        npc: str,
        names: dict[str, str],
        *,
        token: Token | None = None,
    ) -> Start | None:
        """The quest as the npc's dialog would give it now; None if it would not, or can't be played so.
        What the dialog wants of the talk before it (dialogs of the npc's own the hero heard) the npc may
        have told him in the conversation."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return None
        condition = self._condition(node)
        world = Claim(own=_claim(None, condition, self.graph, npc).own)
        exprs = [
            world.assume(condition or ["int", 1], self.graph),
            *(world.assume(e.get("when") or ["int", 1], self.graph) for e in node.effects),
        ]
        try:
            values = await self.link.story_eval(npc, exprs)
        except (GameError, TimeoutError) as err:
            if not self._valid(token):
                return None
            log.info("vanilla: start of %s by %s: %s", quest, npc, err)
            return None
        if not self._valid(token):
            return None
        if len(values) != len(exprs) or not values[0]:
            return None
        fired = {id(e) for e, v in zip(node.effects, values[1:], strict=True) if v}
        played: list[dict[str, Any]] = []
        if not self._play(node, quest, fired, played):
            return None
        if not any(e["do"] == "set" and e["var"] == quest and e["value"] == LOG_RUNNING for e in played):
            return None
        if not node.is_choice:
            played.append({"do": "knows", "info": node.id})
        said = _said(node.effects, fired)
        reward = "only your thanks"
        for ending in self._endings.get(npc, []):
            if quest in _ends(ending):
                offer = await self._offer(ending, quest, npc, names, after=played, token=token)
                if not self._valid(token):
                    return None
                if offer is not None:
                    reward = offer.reward
                    break
        if not self._valid(token):
            return None
        return Start(quest, self._title(quest, node.id), npc, node.id, node.description, played, said, reward)

    async def _give(
        self, start: Start, conv: Conversation, *, token: Token | None = None
    ) -> tuple[str, bool]:
        """The npc gives the quest: its dialog's effects, the dialog as heard."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return "", False
        try:
            await self.link.story_effect(start.npc, start.effects)
        except (GameError, TimeoutError) as err:
            if isinstance(err, GameDisconnected) or not self._valid(token):
                return "", False
            log.warning("vanilla: %s not given: %s", start.quest, err)
            return f"You could not give the hero “{start.title}”: {err}", False
        if not self._valid(token):
            return "", False
        name = conv.persona.name
        self.chronicle.record(
            {
                "fact": "quest_given",
                "quest": start.quest,
                "npc": start.npc,
                "name": name,
                "dialog": start.dialog,
            }
        )
        self.journal.add("quest_given", npc=start.npc, name=name, quest=start.quest, title=start.title)
        return f"You gave the hero “{start.title}”. It is in the hero's journal.", True

    def _condition(self, node: Node) -> Expr | None:
        """When the dialog is offered, including the parent's guard that offers a choice."""
        if node.is_choice and node.parents and node.parents[0] in self.graph.nodes:
            parent = self.graph.nodes[node.parents[0]]
            guard = next(
                (e.get("when") for e in parent.effects if e.get("node") == node.id and e["do"] == "choice"),
                None,
            )
            return _all(parent.condition, guard)
        return node.condition

    def _play(self, node: Node, quest: str, fired: set[int], out: list[dict[str, Any]]) -> bool:
        """The node's effects that fire, in the bridge's words; False if one of them can't be played."""
        for e in node.effects:
            if id(e) not in fired or e["do"] in (
                "line",
                "svm",
                "choice",
                "clear_choices",
                "end",
                "journal_topic",
            ):
                continue
            made = _bridge(e, self.titles, self.graph)
            if made is None:
                if e["do"] == "call" and str(e.get("fn", "")).startswith(COSMETIC_CALLS):
                    continue
                if e["do"] in ("create_items", "remove_items") and e.get("npc") == ["inst", "SELF"]:
                    continue  # the npc's own stock: B_GiveInvItems makes what it gives
                log.info("vanilla: %s can't be played: %s %s", quest, node.id, e["do"])
                return False
            out.append(made)
        return True

    async def _accept(
        self,
        offer: Offer,
        conv: Conversation,
        checked: bool = False,
        *,
        pay: str = "full",
        token: Token | None = None,
    ) -> tuple[str, bool]:
        """Play the ending, keep the actual truth, and count only the hero's unsupported claims as lies."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return "", False
        try:
            witnessed = replace(
                offer.waived,
                dead=[*offer.waived.dead, *(t.npc for t in offer.targets if t.seen_dead)],
                items=offer.waived.items
                | {i: n for i, n in offer.claim.items.items() if offer.have.get(i, 0) >= n},
            )
            truth, believed_truth = await self.link.story_eval(
                offer.npc, [offer.truth, witnessed.assume(offer.truth, self.graph)]
            )
            if not self._valid(token):
                return "", False
            have = await self.link.story_eval(
                offer.npc,
                [["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", i]] for i in offer.original.items],
            )
            if not self._valid(token):
                return "", False
            counts = {i: int(v or 0) for i, v in zip(offer.original.items, have, strict=False)}
            state = await self.link.story_state()
            if not self._valid(token):
                return "", False
        except (GameError, TimeoutError) as err:
            if isinstance(err, GameDisconnected) or not self._valid(token):
                return "", False
            log.warning("vanilla: %s not accepted: %s", offer.quest, err)
            return f"You could not accept completion of “{offer.title}”: {err}", False
        effects = [
            e for e in offer.effects if pay == "full" or e["do"] != "give" or e.get("to") == "self"
        ]
        outcome_recorded = False
        try:
            if pay == "none":
                self.unpaid.add(offer.quest)
            try:
                await self.link.story_effect(offer.npc, _takes(effects, counts, bool(truth)))
            except (GameError, TimeoutError) as err:
                if isinstance(err, GameDisconnected) or not self._valid(token):
                    return "", False
                log.warning("vanilla: %s not accepted: %s", offer.quest, err)
                return f"You could not accept completion of “{offer.title}”: {err}", False
            if not self._valid(token):
                return "", False
            name = conv.persona.name
            reward = offer.reward if pay == "full" else _reward(effects, offer.names)
            lie = not believed_truth
            told = Told(
                offer.quest,
                offer.npc,
                name,
                offer.title,
                reward,
                lie,
                offer.claim.kind,
                int(state.get("day", 0)),
            )
            claim = {
                "fact": "claim",
                "quest": offer.quest,
                "npc": offer.npc,
                "name": name,
                "title": offer.title,
                "reward": reward,
            }
            self.chronicle.record({**claim, "believed": True, "truth": bool(truth), "checked": checked})
            self.chronicle.record(
                {
                    "fact": "belief",
                    "npc": offer.npc,
                    "quest": offer.quest,
                    "claim": "done",
                    "believed": True,
                    "source": "hero",
                }
            )
            if lie:
                offer.have = counts
                told.items = offer.items(offer.missing())
                told.targets = [t.npc for t in offer.targets if not t.seen_dead]
                told.tag = f"{offer.quest}_ALIVE" if told.targets else ""
                told.follow = sorted(
                    q.var
                    for q in self.graph.quests.values()
                    if offer.ending in q.running and q.var != offer.quest
                )
                had = ", ".join(f"{i} {counts.get(i, 0)} of {n}" for i, n in offer.claim.items.items())
                truth_text = had or (
                    "alive: " + ", ".join(told.targets) if told.targets else "the claim is false"
                )
                self.chronicle.record(
                    {
                        "fact": "lie",
                        "quest": offer.quest,
                        "npc": offer.npc,
                        "name": name,
                        "title": offer.title,
                        "reward": reward,
                        "kind": told.kind,
                        "truth": truth_text,
                        "day": told.day,
                        "tag": told.tag,
                        "targets": told.targets,
                        "items": told.items,
                        "follow": told.follow,
                    }
                )
                self.journal.add("lie", npc=offer.npc, name=name, quest=offer.quest, truth=truth_text)
            self.told[offer.quest] = told
            self._outcome(offer, "amended" if offer.terms else "done", pay)
            outcome_recorded = True
        finally:
            if pay == "none" and not outcome_recorded:
                persisted = self.chronicle.branch is not None and self._has_unpaid_outcome(offer.quest)
                if not persisted:
                    self.unpaid.discard(offer.quest)
        if pay == "full":
            await self._pay_bonus(offer.quest, offer.npc, token=token)
        if self._valid(token):
            await self._watch(token=token)
        payment = f"paid the reward: {reward}" if pay == "full" else f"gave no goods. {reward}"
        return f"You accepted “{offer.title}” and {payment}. The hero still gets experience.", True

    def _bonus(self, quest: str) -> list[dict[str, Any]]:
        return [
            {"do": "give", "item": item, "count": count}
            for item, count in self.quest_rewards.get(quest, {}).items()
        ]

    async def _pay_bonus(
        self,
        quest: str,
        npc: str,
        *,
        branch: str | None = None,
        token: Token | None = None,
    ) -> None:
        """The extra reward, once on this save branch, from either kind of quest completion."""
        token = self._token() if token is None else token
        branch = branch if branch is not None else token[2]
        if not self._valid(token) or branch is None or branch != self.chronicle.branch:
            return
        bonus = self._bonus(quest)
        if not bonus:
            return
        async with self._reward_lock:
            if (
                not self._valid(token)
                or branch is None
                or branch != self.chronicle.branch
                or quest in self.unpaid
                or self._has_vanilla_reward(quest)
            ):
                return
            effects = [
                effect
                for give in bonus
                for effect in (
                    {"do": "create", "item": give["item"], "count": give["count"]},
                    {**give, "to": "hero"},
                )
            ]
            try:
                await self.link.story_effect(npc, effects, check=True)
            except (GameError, TimeoutError) as err:
                if isinstance(err, GameDisconnected) or not self._valid(token):
                    return
                raise
            if self._valid(token) and branch == self.chronicle.branch:
                self.chronicle.record({"fact": "vanilla_reward", "quest": quest, "npc": npc})

    def _on_fact(self, fact: Fact) -> None:
        if self._closed or getattr(self.chronicle, "branch", None) is None:
            return
        if fact.get("fact") == "quest_outcome":
            if fact["pay"] == "none":
                self.unpaid.add(fact["quest"])
            return
        if fact.get("fact") == "quest_terms":
            self.terms.setdefault((fact["npc"], fact["quest"]), []).append(fact)
            return
        if fact.get("fact") == "seen_dead":
            self.seen_dead.setdefault((fact["npc"], fact["dead"]), fact["how"])
            return
        token = self._token()
        if not self._valid(token):
            return
        if fact.get("fact") == "died":
            self._spawn(self._see_death(fact, token=token), fact=fact)
        elif fact.get("fact") == "vanilla_quest" and fact.get("to") == "success":
            quest = fact["quest"]
            if quest not in self.quest_rewards or quest not in self.graph.quests:
                return
            givers = {self.graph.nodes[n].npc for n in self.graph.quests[quest].running}
            if len(givers) != 1:
                raise ValueError(f"extra reward of {quest} needs exactly one giver, got {givers}")
            self._spawn(self._pay_bonus(quest, givers.pop(), token=token), fact=fact)

    def _remember_dead(self, npc: str, dead: str, how: str) -> None:
        """One observation of this pair, kept in the save branch."""
        if not self._active_sync():
            return
        if (npc, dead) not in self.seen_dead:
            self.chronicle.record({"fact": "seen_dead", "npc": npc, "dead": dead, "how": how})

    async def _see_death(
        self, fact: Fact, branch: str | None = None, *, token: Token | None = None
    ) -> None:
        """The giver's own kills and deaths before its eyes, even before its first conversation turn."""
        token = self._token() if token is None else token
        if not self._valid(token) or (branch is not None and branch != token[2]):
            return
        dead = fact["npc"]
        for npc, endings in self._endings.items():
            if not self._valid(token):
                return
            if (npc, dead) in self.seen_dead:
                continue
            quests = {
                quest
                for node in endings
                for quest in _ends(node)
                if dead in _claim(
                    next((e.get("when") for e in node.effects if _ends_effect(e, quest)), None),
                    self._condition(node), self.graph, npc,
                ).dead
            }
            if not quests:
                continue
            killed = fact.get("killer") == npc
            try:
                state = await self.link.story_state(
                    vars=sorted(quests), npcs=[] if killed else [dead], near=npc,
                )
            except (GameError, TimeoutError) as err:
                if isinstance(err, GameDisconnected) or not self._valid(token):
                    return
                continue
            if not self._valid(token):
                return
            if not any(state.get("vars", {}).get(q, 0) not in (2, 3, 4) for q in quests):
                continue
            if killed or _target(dead, state.get("npcs", {}).get(dead) or {}).seen:
                self._remember_dead(npc, dead, "killed" if killed else "saw_die")

    async def _check(
        self,
        offer: Offer,
        target: Target,
        conv: Conversation,
        *,
        token: Token | None = None,
    ) -> tuple[str, bool]:
        """The npc goes to see for itself, then comes back to the hero to say what it saw: he lied to it, or
        it pays."""
        token = self._token() if token is None else token
        if not self._valid(token):
            if self.checking.get(conv.npc) is offer:
                self.checking.pop(conv.npc, None)
            return "", False
        self.checking[conv.npc] = offer
        held = False
        try:
            held = await self.dialogue.borrow_body(conv, "check")
            if not self._valid(token):
                return "", False
            walked = await self._go(conv, target.npc, LOOK_CM) if held else "you were busy"
            if not self._valid(token):
                return "", False
            if walked == "cancelled":
                return "You stopped checking because the hero called you back.", False
            if held and not walked:
                await self._face(conv, target.npc)  # to see it, it looks that way
                if not self._valid(token):
                    return "", False
            if self._has_outcome(offer.quest):
                return f"“{offer.title}” is already closed.", True
            self._apply_terms(offer)  # the giver may have changed the agreement while walking
            try:
                await self._evidence(offer.npc, [offer])
            except (GameError, TimeoutError) as err:
                if not self._valid(token):
                    return "", False
                return f"You could not check: {err}", False
            if not self._valid(token):
                return "", False
            seen = [t for t in offer.targets if t.seen_dead]
            alive = sorted((t for t in offer.targets if t.seen and t.alive), key=lambda t: t.distance or 0)
            if alive:
                t = alive[0]
                how = f"went to check and saw {t.name} alive, {_m(t.distance or 0)} m away"
                lie = Lie(offer.quest, offer.npc, conv.persona.name, offer.title, offer.reward)
                ok = await caught(
                    self.link,
                    self.dialogue,
                    self.chronicle,
                    self.journal,
                    lie,
                    how,
                    guard=lambda: self._valid(token),
                )
                if not ok or not self._valid(token):
                    return "", False
                note = f"You {how}"
                cue = (
                    f"You checked the hero's claim about “{offer.title}” and found {t.name} alive. The "
                    "hero lied."
                )
            elif not seen and not offer.all_removed:
                return f"You could not reach the place to check{(f' ({walked})' if walked else '')}", False
            else:
                paid, ok = await self._accept(offer, conv, checked=True, token=token)
                if not self._valid(token):
                    return "", False
                dead = (
                    f"{_names(seen)} — dead"
                    if seen
                    else "you waived all requirements"
                )
                note = f"You went to check: {dead}. {paid}"
                cue = f"You checked the hero's claim about “{offer.title}”: {dead}. The hero told the truth"
                cue += f". {paid}"
                if ok and offer.said:
                    cue += (
                        f" Your original line (paraphrase it in the game's language): {offer.said}"
                    )
            if held:
                await self._go(conv, "PLAYER", BACK_CM)  # to say it to his face
                if not self._valid(token):
                    return "", False
        finally:
            if held:
                self.dialogue.return_body(conv, "check")
            if self.checking.get(conv.npc) is offer:
                self.checking.pop(conv.npc, None)
        if not self._valid(token):
            return "", False
        self._react(conv, cue)
        return note, ok

    async def _go(self, conv: Conversation, npc: str, radius: int) -> str:
        """The npc's body walks until it is `radius` cm from someone; what went wrong, or ''."""
        log.info("vanilla: %s go_to_npc start target=%s radius=%s", conv.npc, npc, radius)
        try:
            res = await self.link.act(
                conv.npc,
                "go_to_npc",
                npc=npc,
                radius=radius,
                timeout_ms=WALK_TIMEOUT_MS,
                timeout=WALK_TIMEOUT_MS / 1000 + 10,
            )
            log.info(
                "vanilla: %s go_to_npc end target=%s radius=%s status=%s detail=%s distance=%s",
                conv.npc,
                npc,
                radius,
                res.status,
                res.detail,
                res.distance,
            )
            if res.status == "cancelled":
                return res.status
            return "" if res.status == "done" else res.detail or res.status
        except (GameError, TimeoutError) as err:
            log.info(
                "vanilla: %s go_to_npc end target=%s radius=%s status=error detail=%s distance=None",
                conv.npc,
                npc,
                radius,
                err,
            )
            return str(err) or type(err).__name__

    async def _face(self, conv: Conversation, npc: str) -> None:
        try:
            await self.link.act(conv.npc, "turn_to", timeout=10.0, npc=npc)
        except (GameError, TimeoutError) as err:
            log.info("vanilla: %s does not turn to %s: %s", conv.npc, npc, err)

    def _react(self, conv: Conversation, cue: str) -> None:
        """The npc may say what it thinks of what it saw (the consequences are done already)."""
        self.dialogue.event_turn(conv.npc, f"[{cue}]", tools=("set_intent",))

    # --- finding out --------------------------------------------------------------------------

    async def run(self) -> None:
        """The rules that find lies out: people alive near the npc, once a second; missing goods, mornings."""
        last = 0.0
        while not self._closed and not _link_closed(self.link):
            if await _wait_stop_or_disconnect(self.link, getattr(self, "_stop_event", None), CHECK_EVERY_S):
                break
            if self._closed or _link_closed(self.link):
                break
            token = self._token()
            if not self._valid(token):
                continue
            for t in list(self.told.values()):
                if not self._valid(token):
                    break
                if t.lie and not t.found_out and t.tag:
                    d = self.chronicle.seen(t.tag, t.npc)
                    if d is not None and d <= SEE_CM:
                        await self.found_out(
                            t,
                            f"saw the purported victim alive, {_m(d)} m away",
                            token=token,
                        )
            if not self._valid(token):
                continue
            now = asyncio.get_running_loop().time()
            if now - last >= MORNING_EVERY_S:
                last = now
                await self._mornings(token=token)

    async def _mornings(self, *, token: Token | None = None) -> None:
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        pending = [t for t in self.told.values() if t.lie and not t.found_out and t.kind == "fetch"]
        if not pending:
            return
        follow = sorted({q for t in pending for q in t.follow})
        try:
            state = await self.link.story_state(vars=follow, npcs=[t.npc for t in pending])
        except (GameError, TimeoutError):
            return
        if not self._valid(token):
            return
        day = int(state.get("day", 0))
        for t in pending:
            if not self._valid(token):
                return
            if self.told.get(t.quest) is not t or t.found_out:
                continue
            if day <= t.day or (state.get("npcs", {}).get(t.npc) or {}).get("state") != "alive":
                continue
            if any(state.get("vars", {}).get(q) == LOG_SUCCESS for q in t.follow):
                # a later step got the goods after all
                t.found_out = True
                self.chronicle.record({"fact": "lie_mended", "quest": t.quest, "npc": t.npc})
                continue
            await self.found_out(
                t,
                (
                    f"discovered the next morning that the goods the hero claimed to bring ({t.items}) "
                    "were missing"
                ),
                token=token,
            )

    async def found_out(self, t: Told, how: str, *, token: Token | None = None) -> None:
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        t.found_out = True
        lie = Lie(t.quest, t.npc, t.npc_name, t.title, t.reward)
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
                    and self._has_found_out(t.quest, t.npc)
                )
            ):
                t.found_out = False
                rolled_back = True
            if rolled_back and self.told.get(t.quest) is t:
                current = self._token()
                if current != token and self._valid(current):
                    self._schedule_watch()
        if self._valid(token):
            await self._watch(token=token)

    async def _watch(self, *, token: Token | None = None) -> None:
        """The people that must be dead, watched near the npc's that were lied to."""
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        open_ = [t for t in self.told.values() if t.lie and not t.found_out and t.tag]
        try:
            for t in open_:
                if not self._valid(token):
                    return
                await self.link.story_tag(t.tag, t.targets)
            if not self._valid(token):
                return
            await self.link.story_watch(sorted({t.npc for t in open_}), owner="vanilla")
        except (GameError, TimeoutError) as err:
            if not isinstance(err, GameDisconnected) and self._valid(token):
                log.info("vanilla: no watch: %s", err)

    # --- the save branch --------------------------------------------------------------------

    def _load(self) -> None:
        """The claims of the branch, from its facts (after a load: as they were at that save)."""
        self.told.clear()
        self.offers.clear()
        self.starts.clear()
        self.checking.clear()
        self.seen_dead.clear()
        self.terms.clear()
        self.unpaid.clear()
        for f in self.chronicle.facts():
            if f.get("fact") == "seen_dead":
                self.seen_dead.setdefault((f["npc"], f["dead"]), f["how"])
                continue
            quest = f.get("quest", "")
            if quest not in self.graph.quests:
                continue
            match f.get("fact"):
                case "quest_terms":
                    self.terms.setdefault((f["npc"], quest), []).append(f)
                case "quest_outcome" if f["pay"] == "none":
                    self.unpaid.add(quest)
                case "claim":
                    name, reward = f.get("name", f["npc"]), f.get("reward", "")
                    self.told[quest] = Told(
                        quest, f["npc"], name, self._title(quest), reward, lie=False
                    )
                case "lie" if quest in self.told:
                    t = self.told[quest]
                    t.lie = True
                    t.npc_name, t.title, t.reward = (
                        f.get("name", t.npc),
                        f.get("title", t.title),
                        f.get("reward", ""),
                    )
                    t.kind, t.day, t.tag = f.get("kind", ""), int(f.get("day", 0)), f.get("tag", "")
                    t.targets, t.items, t.follow = (
                        list(f.get("targets", [])),
                        f.get("items", ""),
                        list(f.get("follow", [])),
                    )
                case "found_out" | "lie_mended" if quest in self.told:
                    self.told[quest].found_out = True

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
                if self._loading or self._seen_world_gen != _world_generation(getattr(self, "link", None)):
                    self._reset_world(loading=False)
                    self._schedule_watch()

    def _title(self, quest: str, ending: str | None = None) -> str:
        """The quest's name in the hero's journal: its least shared topic. A topic many quests write to (the
        militia's) gives way to that of another quest the same ending closes (Lobart's field raiders)."""
        quests = [quest]
        if ending in self.graph.nodes:
            quests += [q for q in _ends(self.graph.nodes[ending]) if q != quest]
        titles = [
            (self._topic_uses.get(topic, 0), i, title)
            for i, q in enumerate(quests)
            if q in self.graph.quests
            for topic, title in self.graph.quests[q].topics.items()
            if title
        ]
        return min(titles)[2] if titles else quest


# --- the lifted ending, in words the bridge plays ------------------------------------------------


def _ends(node: Node) -> list[str]:
    """Quests the node sets to success."""
    return [
        e["var"]
        for e in node.effects
        if e["do"] == "set" and _int(e.get("value")) == LOG_SUCCESS and e.get("var", "").startswith("MIS_")
    ]


def _ends_effect(e: dict[str, Any], quest: str) -> bool:
    return e["do"] == "set" and e.get("var") == quest and _int(e.get("value")) == LOG_SUCCESS


def _items(node: Node) -> set[str]:
    out = set()
    for e in node.effects:
        for x in walk(e.get("when")):
            if x[0] == "call" and x[1] == "NPC_HASITEMS" and len(x) == 4:
                out.add(_sym(x[3]))
        if e["do"] in ("give", "create_items", "remove_items"):
            out.add(_sym(e.get("item")))
    for x in walk(node.condition):
        if x[0] == "call" and x[1] == "NPC_HASITEMS" and len(x) == 4:
            out.add(_sym(x[3]))
    out.discard("")
    return out


def _claim(
    guard: Expr | None,
    condition: Expr | None,
    graph: StoryGraph,
    npc: str = "",
    *,
    have: dict[str, int] | None = None,
) -> Claim:
    """What the hero claims by saying the quest is done: the ending's guard, and in its condition what
    is about him (items, dialogs heard) or about someone being dead. A dialog of the npc's own he must have
    heard is what it may have told him in a conversation; a helper predicate of the scripts that must hold
    (C_BragoBanditsDead) is taken apart: who must be dead."""
    c = Claim()

    def item_need(e: Expr) -> tuple[str, int] | None:
        call, count = e, 1
        if e[0] in (">=", ">", "==") and len(e) == 3 and _int(e[2]) is not None:
            call, count = e[1], (_int(e[2]) or 0) + (e[0] == ">")
        if call[:2] == ["call", "NPC_HASITEMS"] and len(call) == 4 and call[2] in HERO:
            return _sym(call[3]), count
        return None

    def terms(e: Expr | None) -> list[Expr]:
        if e is None:
            return []
        if e[0] == "&&":
            return [t for a in e[1:] for t in terms(a)]
        if e[0] == "||":
            alternatives = [terms(a) for a in e[1:]]
            # Prefer a way the hero can actually supply (e.g. light OR medium farmer's clothes).
            # A branch without items may depend on an unfulfilled talk/variable: it is no substitute.
            if have is not None:
                for ts in alternatives:
                    needs = [need for t in ts if (need := item_need(t)) is not None]
                    if needs and all(have.get(i, 0) >= n for i, n in needs):
                        return ts
            return alternatives[0]  # if he has none of the alternatives, retain the first claim
        return [e]

    def helper(e: Expr) -> str | None:
        """The helper predicate the term says holds: `C_X()` or `C_X() == TRUE`, with a lifted body."""
        if e[:1] == ["=="] and len(e) == 3 and _int(e[2]) == 1:
            e = e[1]
        if e[:1] == ["fn"] and len(e) == 2 and (f := graph.functions.get(str(e[1]))) and f.get("lifted"):
            return str(e[1]) if not f.get("params") else None
        return None

    found = [(True, t) for t in terms(guard)] + [(False, t) for t in terms(condition)]
    for _, e in list(found):
        if (name := helper(e)) is not None:
            c.fns.append(name)
            found += [(False, t) for t in terms(graph.functions[name]["body"])]
    for from_guard, e in found:
        if (need := item_need(e)) is not None:
            item, n = need
            c.items[item] = max(c.items.get(item, 0), n)
        elif e[0] in (">=", ">", "==") and len(e) == 3 and _int(e[2]) is not None:
            call, n = e[1], _int(e[2]) or 0
            if from_guard and e[0] == "==" and call[:1] == ["var"] and len(call) == 2:
                c.vars[call[1]] = n
        elif e[:2] == ["call", "NPC_ISDEAD"] and len(e) == 3 and (npc := _npc(e[2], graph)):
            c.dead.append(npc)
        elif e[:2] == ["call", "NPC_KNOWSINFO"] and len(e) == 4 and e[2] in HERO:
            told = _sym(e[3])
            heard = graph.nodes.get(told)
            (c.own if npc and heard is not None and heard.npc == npc else c.knows).append(told)
    return c


def _bridge(e: dict[str, Any], titles: dict[str, str], graph: StoryGraph) -> dict[str, Any] | None:
    """One lifted effect as the bridge plays it; None if it can't."""
    match e["do"]:
        case "routine" if e.get("routine") and e.get("npc") == ["inst", "SELF"]:
            return {"do": "routine", "routine": str(e["routine"]).upper()}
        case "routine" if e.get("routine") and (who := _npc(e.get("npc"), graph)):
            return {"do": "routine", "npc": who, "routine": str(e["routine"]).upper()}
        case "set" if _int(e.get("value")) is not None:
            return {"do": "set", "var": e["var"], "value": _int(e["value"])}
        case "set_field" if (
            e.get("of") == ["inst", "SELF"] and e.get("index") == PARTY and _int(e.get("value")) is not None
        ):
            return {"do": "party", "value": 1 if _int(e["value"]) else 0}
        case "set_field" if (
            e.get("field") == "AIVAR" and _int(e.get("index")) == 14
            and _int(e.get("value")) in (0, 1)
        ):
            who = "SELF" if e.get("of") == ["inst", "SELF"] else _npc(e.get("of"), graph)
            if who:
                return {"do": "gate_pass", "npc": who, "value": _int(e["value"])}
        case "call" if e.get("fn") == "B_CHECKLOG" and not e.get("args"):
            return {"do": "gate_checklog"}
        case "xp" if _int(e.get("amount")) is not None:
            return {"do": "xp", "amount": _int(e["amount"])}
        case "give" if _sym(e.get("item")) and _int(e.get("amount")) is not None:
            item, n = _sym(e["item"]), _int(e["amount"])
            if e.get("from") == ["inst", "SELF"] and e.get("to") in HERO:
                return {"do": "give", "item": item, "count": n}
            if e.get("from") in HERO and e.get("to") == ["inst", "SELF"]:
                return {"do": "give", "item": item, "count": n, "to": "self", "take": True}
        case "create_items" if (
            e.get("npc") in HERO and _sym(e.get("item")) and _int(e.get("amount")) is not None
        ):
            return {"do": "give", "item": _sym(e["item"]), "count": _int(e["amount"])}
        case "remove_items" if (
            e.get("npc") in HERO and _sym(e.get("item")) and _int(e.get("amount")) is not None
        ):
            return {
                "do": "give",
                "item": _sym(e["item"]),
                "count": _int(e["amount"]),
                "to": "self",
                "take": True,
            }
        case "journal_entry" if e.get("topic") in titles:
            return {"do": "journal", "topic": titles[e["topic"]], "text": e.get("text", "")}
        case "journal_status" if e.get("topic") in titles and _int(e.get("status")) in STATUS:
            return {
                "do": "journal",
                "topic": titles[e["topic"]],
                "text": "",
                "status": STATUS[_int(e["status"]) or 1],
            }
    return None


def _takes(effects: list[dict[str, Any]], have: dict[str, int], truth: bool) -> list[dict[str, Any]]:
    """The ending's effects as they play: of the items it takes, what the hero has (all, if he did it)."""
    left = dict(have)
    out = []
    for e in effects:
        e = {k: v for k, v in e.items() if k != "take"}
        if e["do"] == "give" and e.get("to") == "self" and not truth:
            n = min(int(e["count"]), left.get(e["item"], 0))
            if n <= 0:
                continue
            left[e["item"]] -= n
            e["count"] = n
        out.append(e)
    return out


def _target(npc: str, state: dict[str, Any]) -> Target:
    d, seen = state.get("distance"), state.get("seen")
    return Target(
        npc,
        state.get("name") or npc,
        state.get("state") == "alive",
        None if d is None else float(d),
        None if seen is None else bool(seen),
    )


def _names(targets: list[Target]) -> str:
    """Their names, grouped: «Полевой хищник ×3, Бандит»."""
    counts: dict[str, int] = {}
    for t in targets:
        counts[t.name] = counts.get(t.name, 0) + 1
    return ", ".join(f"{n} ×{c}" if c > 1 else n for n, c in counts.items())


def _pays(effects: list[dict[str, Any]]) -> bool:
    return any(e["do"] == "give" and not e.get("take") for e in effects)


def _reward(effects: list[dict[str, Any]], names: dict[str, str]) -> str:
    parts = [
        gold_text(e["count"], "en")
        if e["item"] == GOLD
        else f"{names.get(e['item'], e['item'])} ×{e['count']}"
        for e in effects
        if e["do"] == "give" and not e.get("take")
    ]
    parts += [f"experience +{e['amount']}" for e in effects if e["do"] == "xp"]
    return ", ".join(parts) or "only your thanks"


def _needs(claim: Claim, names: dict[str, str], graph: StoryGraph, node: Node) -> str:
    parts = []
    if claim.items:
        parts.append(
            "the hero brings you " + ", ".join(f"{names.get(i, i)} ×{n}" for i, n in claim.items.items())
        )
    if claim.dead:
        parts.append(
            ("these targets are dead: ")
            + _names([Target(d, names.get(d, d), False, None) for d in claim.dead])
        )
    if claim.knows:
        said = [graph.nodes[k].description for k in claim.knows if k in graph.nodes]
        parts.append("the hero discusses: " + "; ".join(f"«{s}»" for s in said if s))
    return "; ".join(parts) or f"the hero says “{node.description}”"


def _said(effects: list[dict[str, Any]], fired: set[int]) -> str:
    """The npc's lines of the scripts that play, as its model reads them."""
    lines = [
        f"«{e['text']}»"
        for e in effects
        if e["do"] == "line" and e.get("speaker") == ["inst", "SELF"] and id(e) in fired and e.get("text")
    ]
    out = " ".join(lines)
    return out if len(out) <= MAX_SAID else out[: MAX_SAID - 1] + "…"


def _reads(expr: Expr | None, var: str) -> bool:
    return any(e == ["var", var] for e in walk(expr)) if expr is not None else False


def _all(*parts: Expr | None) -> Expr | None:
    found = [p for p in parts if p is not None]
    return None if not found else found[0] if len(found) == 1 else ["&&", *found]


def _npc(e: Any, graph: StoryGraph) -> str:
    if isinstance(e, list) and e[:1] == ["inst"] and e[1] not in ("SELF", "OTHER", "HERO"):
        return graph.npc(e[1])
    return ""


def _m(cm: float) -> int:
    return max(1, round(cm / 100))


def _int(e: Any) -> int | None:
    if isinstance(e, int) and not isinstance(e, bool):
        return e
    return int(e[1]) if isinstance(e, list) and e[:1] == ["int"] else None


def _sym(e: Any) -> str:
    return str(e[1]).upper() if isinstance(e, list) and e[:1] == ["sym"] else ""
