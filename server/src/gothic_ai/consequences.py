"""What a lie found out changes in the scripts' dialogs of the one lied to (docs/story-graph.md, «Последствия
лжи в ванильных диалогах»).

The hero told the giver of a quest of the scripts that it was done and took the reward (vanilla.py), then
the giver found out (quests.unmask). The scripts still have the quest done, and the giver's other dialogs
count it: Lobart takes 10 gold off his work clothes for the turnips and has no more work for the hero. From
then on, in the giver's dialogs other than the quest's own, the quest reads as still running: what the giver
gave for the work is gone (the discount and the line about it), and it asks for the work first. Until the
hero makes amends (amends.py), the gold it pays for other jobs is halved.

Amends give him a second chance: the quest is his again, running, in the scripts and in his journal. Its
ending pays nothing a second time (he took the reward with the lie): no experience, no gold or things from
the giver, no choice that pays. Once he plays the ending for real, the lie is made good and the giver's
dialogs are the scripts' own again: the discount is back, honestly.

The changes are the director's programs in place of the scripts' (graph_patch `program`, programs.py). They
are built from the scripts' own programs, which the game gives (`story_program` with `own`), checked by the
validator, and kept in the save branch like every change of the graph.
"""

from __future__ import annotations

import asyncio
import copy
import logging
from collections.abc import Coroutine, Iterable
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any, Literal

from .chronicle import Chronicle, Fact
from .contracts import GOLD as CURRENCY_ITEM
from .game import GameDisconnected, GameError, GameLink
from .gamedata import script_symbol
from .gamedata.storygraph import Expr, Node, StoryGraph
from .journal import Journal
from .programs import Step
from .protocol import DialogChosen, GameMessage, Hello, Loading, Session, WorldLoaded
from .story import StoryPatches, applied_patches, uses_default_ops
from .validator import Rules, Story, names_in, validate

if TYPE_CHECKING:
    from .dialogue import DialogueManager
    from .director import Director

log = logging.getLogger(__name__)

RUNNING = ["int", 1, "LOG_RUNNING"]  # what the quest reads as in the giver's dialogs
GOLD = ["sym", CURRENCY_ITEM]
SKIP = ("PICKPOCKET", "EXIT", "PETZ", "PMSCHULDEN")  # the scripts' own crime and pickpocket dialogs
ATTEMPTS = 3  # a change the game was too busy to take is tried again
RETRY_S = 10.0
Part = Literal["condition", "information"]
Key = tuple[str, str]  # node, part
Token = tuple[int, int, str | None, str | None]


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is Chronicle.facts
        and getattr(type(chronicle), "entries_since", None) is Chronicle.entries_since
    )


@dataclass
class _ConsequencesIndex:
    branch: str | None = None
    seq: int = 0
    found_by_npc: dict[str, set[str]] = field(default_factory=dict)
    amended_by_about: dict[str, set[str]] = field(default_factory=dict)
    reopened_by_npc: dict[str, set[str]] = field(default_factory=dict)
    made_good_by_npc: dict[str, set[str]] = field(default_factory=dict)
    amends_facts: list[Fact] = field(default_factory=list)
    found_out_npcs: set[str] = field(default_factory=set)
    latest_name_by_npc: dict[str, str] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.found_by_npc.clear()
        self.amended_by_about.clear()
        self.reopened_by_npc.clear()
        self.made_good_by_npc.clear()
        self.amends_facts.clear()
        self.found_out_npcs.clear()
        self.latest_name_by_npc.clear()

    def ingest(self, fact: Fact) -> None:
        kind = fact.get("fact")
        if not isinstance(kind, str):
            return
        if kind == "found_out":
            raw_npc = fact.get("npc")
            npc = script_symbol(str(raw_npc or ""))
            q = script_symbol(str(fact.get("quest") or ""))
            if q:
                self.found_by_npc.setdefault(npc, set()).add(q)
            if raw_npc and npc:
                self.found_out_npcs.add(npc)
            self.latest_name_by_npc[npc] = str(fact.get("name") or npc)
        elif kind == "amends":
            self.amends_facts.append(fact)
            about = script_symbol(str(fact.get("about") or ""))
            q = script_symbol(str(fact.get("quest") or ""))
            self.amended_by_about.setdefault(about, set()).add(q)
        elif kind == "quest_reopened":
            npc = script_symbol(str(fact.get("npc") or ""))
            q = script_symbol(str(fact.get("quest") or ""))
            self.reopened_by_npc.setdefault(npc, set()).add(q)
        elif kind == "lie_made_good":
            npc = script_symbol(str(fact.get("npc") or ""))
            q = script_symbol(str(fact.get("quest") or ""))
            self.made_good_by_npc.setdefault(npc, set()).add(q)


def rewrite(steps: list[Step], quests: set[str], halve: bool) -> tuple[list[Step], list[str]] | None:
    """The giver's program as it runs after the lie: each quest of `quests` it reads is still running; with
    `halve`, the gold it gives the hero is half (at least 1). None if nothing changes; else the steps and what
    changed ("quest", "pay")."""
    changed: set[str] = set()

    def expr(e: Any) -> Any:
        if not isinstance(e, list) or not e:
            return e
        if e[0] == "var" and len(e) == 2 and script_symbol(str(e[1])) in quests:
            changed.add("quest")
            return list(RUNNING)
        e = [e[0], *(expr(a) for a in e[1:])]
        if halve and _pays(e):
            amount = e[-1]
            e[-1] = ["int", max(1, int(amount[1]) // 2)]
            changed.add("pay")
        return e

    def step(s: Step) -> Step:
        s = dict(s)
        for k in ("call", "value", "cond"):
            if k in s:
                s[k] = expr(s[k])
        if "target" in s and isinstance(s["target"], list) and s["target"][:1] == ["field"]:
            s["target"] = [s["target"][0], expr(s["target"][1]), *s["target"][2:]]  # the instance is read
        for k in ("then", "else", "steps"):
            if isinstance(s.get(k), list):
                s[k] = [step(x) for x in s[k]]
        return s

    out = [step(s) for s in copy.deepcopy(steps)]
    return (out, sorted(changed)) if changed else None


def strip_reward(steps: list[Step], paying: set[str]) -> list[Step] | None:
    """The quest's ending as it plays a second time: the reward is not paid again. No experience
    (B_GivePlayerXP), nothing from the giver (B_GiveInvItems(self, other, ...), CreateInvItems(other, ...)),
    no choice that pays (Info_AddChoice of one of `paying`); the rest as the scripts have it. None if it
    pays nothing."""
    dropped = False

    def gives(e: Any) -> bool:
        if not isinstance(e, list) or len(e) < 3:
            return False
        name = script_symbol(str(e[1]))
        return (
            (e[0] == "fn" and name == "B_GIVEPLAYERXP")
            or (e[0] == "fn" and name == "B_GIVEINVITEMS" and e[2:4] == [["inst", "SELF"], ["inst", "OTHER"]])
            or (e[0] == "call" and name == "CREATEINVITEMS" and e[2] == ["inst", "OTHER"])
            or (e[0] == "call" and name == "INFO_ADDCHOICE" and len(e) == 5 and _sym(e[4]) in paying)
        )

    def block(ss: list[Step]) -> list[Step]:
        nonlocal dropped
        out = []
        for st in ss:
            if st.get("do") == "call" and gives(st.get("call")):
                dropped = True
                continue
            st = dict(st)
            for k in ("then", "else", "steps"):
                if isinstance(st.get(k), list):
                    st[k] = block(st[k])
            out.append(st)
        return out

    out = block(copy.deepcopy(steps))
    return out if dropped else None


def _sym(e: Any) -> str:
    return script_symbol(str(e[1])) if isinstance(e, list) and e[:1] == ["sym"] else ""


def _pays(e: Expr) -> bool:
    """B_GiveInvItems(self, other, ItMi_Gold, n) or CreateInvItems(other, ItMi_Gold, n), n a number."""
    if len(e) < 2 or not isinstance(e[-1], list) or e[-1][:1] != ["int"]:
        return False
    head = [e[0], script_symbol(str(e[1])), *e[2:-1]]
    return head in (
        ["fn", "B_GIVEINVITEMS", ["inst", "SELF"], ["inst", "OTHER"], GOLD],
        ["call", "CREATEINVITEMS", ["inst", "OTHER"], GOLD],
    )


@dataclass
class Lies:
    """Where the hero's lies to one npc stand, from the chronicle."""

    found: set[str] = field(default_factory=set)  # quests it found out he lied about
    amended: set[str] = field(default_factory=set)  # ...that he made amends for
    reopened: set[str] = field(default_factory=set)  # ...that are his again, for real
    made_good: set[str] = field(default_factory=set)  # ...that he did for real after all

    @property
    def unbelieved(self) -> set[str]:
        """Quests its dialogs read as still running."""
        return self.found - self.made_good

    @property
    def halve(self) -> bool:
        """It pays him half: some of the lies are neither made up for nor made good."""
        return bool(self.found - self.amended - self.made_good)

    @property
    def second_chance(self) -> set[str]:
        """Quests whose ending pays nothing a second time."""
        return self.reopened - self.made_good


class LieConsequences:
    def __init__(
        self,
        link: GameLink,
        graph: StoryGraph,
        patches: StoryPatches,
        chronicle: Chronicle,
        director: Director,
        *,
        dialogue: DialogueManager | None = None,
        journal: Journal | None = None,
        plot_npcs: Iterable[str] | None = None,
    ) -> None:
        self.link = link
        self.graph = graph
        self.patches = patches
        self.chronicle = chronicle
        self.director = director
        self.dialogue = dialogue
        self.journal = journal or Journal()
        self.rules = Rules.of(graph, plot_npcs=plot_npcs)
        self._lock = asyncio.Lock()
        self._reopen_lock = asyncio.Lock()
        self._background: set[asyncio.Task[Any]] = set()
        self._world: int = 0
        self._loading: bool = False
        self._closed: bool = False
        self._seen_world_gen: int = link.world_generation
        chronicle.on_fact.append(self._on_fact)
        link.listeners.append(self._on_message)

    def _token(self) -> Token:
        return (self._world, self.link.world_generation, self.patches.branch, self.chronicle.branch)

    def _valid(self, token: Token) -> bool:
        return (
            not self._closed
            and not self._loading
            and not self.link.closed.is_set()
            and token[2] is not None
            and token[2] == token[3]
            and self._token() == token
        )

    def _cancel_background(self) -> None:
        for task in tuple(self._background):
            if not task.done() and not task.cancelling():
                task.cancel()

    def _reset_world(self, *, loading: bool) -> None:
        self._loading = loading
        self._world += 1
        self._seen_world_gen = self.link.world_generation
        self._cancel_background()

    def _schedule_reconcile(self) -> None:
        token = self._token()
        if self._valid(token):
            self._spawn(self._reconcile(token))

    def _sync_index(self) -> _ConsequencesIndex | None:
        if not _can_index(self.chronicle):
            return None
        idx = getattr(self, "_index", None)
        if idx is None:
            idx = self._index = _ConsequencesIndex()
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

    async def _reconcile(self, token: Token) -> None:
        if not self._valid(token):
            return
        if self.patches._background:
            await asyncio.gather(
                *(asyncio.shield(task) for task in tuple(self.patches._background)),
                return_exceptions=True,
            )
            if not self._valid(token):
                return
        updated: set[str] = set()
        reopened: set[tuple[str, str]] = set()
        amends_facts = (
            tuple(idx.amends_facts)
            if (idx := self._sync_index()) is not None
            else self.chronicle.facts("amends")
        )
        for fact in amends_facts:
            if not self._valid(token):
                return
            about = script_symbol(str(fact.get("about") or ""))
            quest = script_symbol(str(fact.get("quest") or ""))
            if not about or not quest or quest not in self.graph.quests:
                continue
            lies = self.lies(about)
            if quest in lies.found and quest not in lies.reopened | lies.made_good:
                await self._second_chance(about, quest, token=token)
                updated.add(about)
                reopened.add((about, quest))
        npcs = (
            sorted(idx.found_out_npcs)
            if (idx := self._sync_index()) is not None
            else sorted(
                {
                    script_symbol(str(f.get("npc") or ""))
                    for f in self.chronicle.facts("found_out")
                    if f.get("npc")
                }
                - {""}
            )
        )
        for npc in npcs:
            if not self._valid(token):
                return
            for quest in sorted(self.lies(npc).second_chance):
                if not self._valid(token):
                    return
                if (npc, quest) in reopened or quest not in self.graph.quests:
                    continue
                await self._done(npc, quest, token=token)
                if not self._valid(token):
                    return
                if quest not in self.lies(npc).second_chance:
                    updated.add(npc)
            if npc not in updated and self._valid(token):
                await self.update(npc, token=token)

    async def close(self) -> None:
        self._closed = True
        self._world += 1
        if self._on_fact in self.chronicle.on_fact:
            self.chronicle.on_fact.remove(self._on_fact)
        if self._on_message in self.link.listeners:
            self.link.listeners.remove(self._on_message)
        tasks = tuple(self._background)
        self._cancel_background()
        if tasks:
            await asyncio.gather(*tasks, return_exceptions=True)

    def _on_fact(self, f: Fact) -> None:
        token = self._token()
        if not self._valid(token):
            return
        match f.get("fact"):
            case "found_out":
                npc = script_symbol(str(f.get("npc") or ""))
                if npc:
                    self._spawn(self.update(npc, token=token))
            case "amends" if f.get("about"):
                npc = script_symbol(str(f["about"]))
                quest = script_symbol(str(f.get("quest") or ""))
                self._spawn(self._second_chance(npc, quest, token=token))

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
                self._schedule_reconcile()
            case WorldLoaded():
                if self._loading or self._seen_world_gen != self.link.world_generation:
                    self._reset_world(loading=False)
                    self._schedule_reconcile()
            case DialogChosen(made=False):
                # the quest's ending, played on the second chance: done for real?
                token = self._token()
                if not self._valid(token):
                    return
                npc = script_symbol(msg.npc)
                node = script_symbol(msg.node)
                for q in self.lies(npc).second_chance:
                    if q in self.graph.quests and node in self.graph.quests[q].success:
                        self._spawn(self._done(npc, q, token=token))

    def lies(self, npc: str) -> Lies:
        npc = script_symbol(npc)
        if (idx := self._sync_index()) is not None:
            return Lies(
                found=set(idx.found_by_npc.get(npc, ())),
                amended=set(idx.amended_by_about.get(npc, ())),
                reopened=set(idx.reopened_by_npc.get(npc, ())),
                made_good=set(idx.made_good_by_npc.get(npc, ())),
            )
        out = Lies()
        for f in self.chronicle.facts():
            q = script_symbol(str(f.get("quest") or ""))
            match f.get("fact"):
                case "found_out" if script_symbol(str(f.get("npc") or "")) == npc and q:
                    out.found.add(q)
                case "amends" if script_symbol(str(f.get("about") or "")) == npc:
                    out.amended.add(q)
                case "quest_reopened" if script_symbol(str(f.get("npc") or "")) == npc:
                    out.reopened.add(q)
                case "lie_made_good" if script_symbol(str(f.get("npc") or "")) == npc:
                    out.made_good.add(q)
        return out

    async def update(
        self, npc: str, attempt: int = 1, *, token: Token | None = None
    ) -> list[dict[str, Any]]:
        """The npc's dialogs as the lies make them; the changes made. The game too busy to answer (an npc
        that has just found out may be beating the hero): the rest is made a little later."""
        npc = script_symbol(npc)
        token = self._token() if token is None else token
        if not self._valid(token):
            return []
        async with self._lock:
            if not self._valid(token):
                return []
            done: list[dict[str, Any]] = []
            try:
                for _ in range(4):
                    if not self._valid(token):
                        return []
                    lies = self.lies(npc)
                    if not lies.found:
                        return []
                    ops = await self._wanted(npc, lies, token=token)
                    if not self._valid(token):
                        return []
                    if self.lies(npc) != lies:
                        continue
                    if not ops:
                        return []
                    # one look at the world for all of them: each change is checked on its own against it
                    base_story = await self.director.story()
                    if not self._valid(token):
                        return []
                    story = await self.director.with_symbols(base_story, names_in(ops))
                    if not self._valid(token):
                        return []
                    if self.lies(npc) != lies:
                        continue
                    story = Story(self.graph, story.state, applied_patches(self.patches))
                    break
                else:
                    return []
                for op in ops:
                    if not self._valid(token):
                        return []
                    if self.lies(npc) != lies:
                        break
                    if await self._make(op, story, token=token):
                        done.append(op)
                    if not self._valid(token):
                        return []
            except (GameError, TimeoutError) as err:
                if isinstance(err, GameDisconnected) or not self._valid(token):
                    return []
                log.warning("lie consequences: %s, attempt %d: %s", npc, attempt, err or "timed out")
                if attempt < ATTEMPTS and self._valid(token):
                    self._spawn(self._later(npc, attempt + 1, token))
            if not self._valid(token):
                return []
            if done:
                fact = {"fact": "lie_consequences", "npc": npc, "quests": sorted(lies.unbelieved)}
                fact |= {"halved": lies.halve, "second_chance": sorted(lies.second_chance)}
                self.chronicle.record({**fact, "nodes": sorted({op["node"] for op in done})})
                self.journal.add("lie_consequences", **{k: v for k, v in fact.items() if k != "fact"})
            return done

    async def _later(self, npc: str, attempt: int, token: Token) -> None:
        await asyncio.sleep(RETRY_S)
        if not self._valid(token):
            return
        await self.update(npc, attempt, token=token)

    async def _wanted(self, npc: str, lies: Lies, *, token: Token) -> list[dict[str, Any]]:
        """The changes that bring the npc's dialogs to what the lies make them."""
        current = self._current()
        ops = []
        for node in self._dialogs(npc):
            parts: tuple[Part, ...] = ("information",) if node.is_choice else ("condition", "information")
            for part in parts:
                if not self._valid(token):
                    return []
                try:
                    own = await self.link.story_program(node.id, part, own=True)
                except GameError as err:
                    if isinstance(err, GameDisconnected):
                        raise
                    if not self._valid(token):
                        return []
                    continue  # no such function (a dialog without a condition), or not a program
                if not self._valid(token):
                    return []
                steps = self._program(node, part, own.get("steps") or [], lies)
                if steps != current.get((node.id, part)):
                    ops.append({"op": "program", "node": node.id, "part": part, "steps": steps})
        return ops

    def _program(self, node: Node, part: str, own: list[Step], lies: Lies) -> list[Step] | None:
        """The program the lies put in place of the scripts' one; None: the scripts' own."""
        quests = [q for q in lies.found if node.id in self._movers(q)]
        if quests:
            # the quest's own dialogs: as the lie left them, but a second chance pays nothing again
            if part == "information" and any(
                q in lies.second_chance and node.id in self.graph.quests[q].success for q in quests
            ):
                return strip_reward(own, self._paying(node.id))
            return None
        made = rewrite(own, lies.unbelieved, lies.halve)
        return made[0] if made else None

    def _movers(self, quest: str) -> set[str]:
        q = self.graph.quests.get(script_symbol(quest))
        return q.movers() if q is not None else set()

    def _paying(self, ending: str) -> set[str]:
        """Choices of the ending that pay: experience, or things from the giver."""
        out = set()
        for n in self.graph.nodes.values():
            if n.is_choice and ending in n.parents:
                for e in n.effects:
                    if e["do"] == "xp" or (e["do"] == "give" and e.get("from") == ["inst", "SELF"]):
                        out.add(n.id)
        return out

    async def _second_chance(self, npc: str, quest: str, *, token: Token | None = None) -> None:
        """Amends made: it pays as before, and the quest is his again, for real."""
        npc = script_symbol(npc)
        quest = script_symbol(quest)
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        async with self._reopen_lock:
            if not self._valid(token):
                return
            lies = self.lies(npc)
            if (
                quest in lies.found
                and quest not in lies.reopened | lies.made_good
                and quest in self.graph.quests
            ):
                name = self._name(npc)
                title = self._title(quest)
                effects: list[dict[str, Any]] = [{"do": "set", "var": quest, "value": 1}]  # LOG_RUNNING
                if self.graph.quests[quest].topics:
                    text = (
                        f"{name} принял мои извинения. "
                        "Работа так и не сделана — придётся сделать её как следует."
                    )
                    effects.append({"do": "journal", "topic": title, "text": text, "status": "LOG_RUNNING"})
                try:
                    await self.link.story_effect(npc, effects)
                except (GameError, TimeoutError) as err:
                    if isinstance(err, GameDisconnected) or not self._valid(token):
                        return
                    log.warning("lie consequences: %s %s not reopened: %s", npc, quest, err)
                else:
                    if not self._valid(token):
                        return
                    lies = self.lies(npc)
                    name = self._name(npc)
                    if quest in lies.found and quest not in lies.reopened | lies.made_good:
                        self.chronicle.record(
                            {"fact": "quest_reopened", "npc": npc, "name": name, "quest": quest}
                        )
                        self.journal.add("quest_reopened", npc=npc, quest=quest)
                        self._remember(
                            npc,
                            f"Герой повинился за ложь про «{title}». Работа так и не сделана: "
                            "она снова за ним — пусть сделает по-настоящему, второй раз ты за неё не платишь",
                        )
        if not self._valid(token):
            return
        await self.update(npc, token=token)

    async def _done(self, npc: str, quest: str, *, token: Token | None = None) -> None:
        """The ending played on the second chance: the quest done for real makes the lie good."""
        npc = script_symbol(npc)
        quest = script_symbol(quest)
        token = self._token() if token is None else token
        if not self._valid(token):
            return
        if quest not in self.lies(npc).second_chance:
            return
        try:
            state = await self.link.story_state(vars=[quest])
        except (GameError, TimeoutError) as err:
            if not isinstance(err, GameDisconnected) and self._valid(token):
                log.warning("lie consequences: %s: %s", quest, err)
            return
        if not self._valid(token):
            return
        vars_map = state.get("vars") or {}
        if quest in vars_map:
            value = vars_map.get(quest)
        else:
            value = next((v for k, v in vars_map.items() if script_symbol(str(k)) == quest), None)
        if value != 2 or quest not in self.lies(npc).second_chance:  # LOG_SUCCESS
            return
        self.chronicle.record({"fact": "lie_made_good", "npc": npc, "name": self._name(npc), "quest": quest})
        self.journal.add("lie_made_good", npc=npc, quest=quest)
        self._remember(
            npc, f"Герой всё-таки сделал «{self._title(quest)}» по-настоящему. Теперь ты это засчитываешь"
        )
        await self.update(npc, token=token)

    def _dialogs(self, npc: str) -> list[Node]:
        """The npc's dialogs and choices, but its crime and pickpocket ones."""
        npc = script_symbol(npc)
        found = [n for n in self.graph.nodes.values() if n.npc == npc and not n.id.endswith(SKIP)]
        return sorted(found, key=lambda n: n.id)

    def _current(self) -> dict[Key, list[Step] | None]:
        """The programs in place now, from the branch's changes."""
        if uses_default_ops(self.patches):
            return self.patches.program_overrides()
        out: dict[Key, list[Step] | None] = {}
        for op in self.patches.ops():
            if op.get("op") == "program":
                node = script_symbol(str(op.get("node", "")))
                part = op.get("part") or "information"
                try:
                    hash(part)
                except TypeError:
                    continue
                out[(node, part)] = op.get("steps")
        return out

    async def _make(self, op: dict[str, Any], story: Story, *, token: Token) -> bool:
        if not self._valid(token):
            return False
        errors = validate([op], story, self.rules)
        if errors:
            log.info("lie consequences: %s %s not made: %s", op["node"], op["part"], "; ".join(errors))
            return False
        if not self._valid(token):
            return False
        try:
            await self.patches.apply(op)
        except GameError as err:
            if isinstance(err, GameDisconnected):
                raise
            if not self._valid(token):
                return False
            log.warning("lie consequences: %s %s: %s", op["node"], op["part"], err)
            return False
        if not self._valid(token):
            return False
        return True

    def _remember(self, npc: str, text: str) -> None:
        if self.dialogue is not None:
            npc = script_symbol(npc)
            self.dialogue.remember(npc, self._name(npc), text)

    def _name(self, npc: str) -> str:
        npc = script_symbol(npc)
        if (idx := self._sync_index()) is not None:
            return idx.latest_name_by_npc.get(npc, npc)
        found = [
            f
            for f in self.chronicle.facts("found_out")
            if script_symbol(str(f.get("npc") or "")) == npc
        ]
        return str(found[-1].get("name") or npc) if found else npc

    def _title(self, quest: str) -> str:
        quest = script_symbol(quest)
        q = self.graph.quests.get(quest)
        return q.title if q is not None and q.title else quest

    def _spawn(self, coro: Coroutine[Any, Any, Any]) -> None:
        if self._closed:
            coro.close()
            return
        task = asyncio.create_task(coro)
        self._background.add(task)
        task.add_done_callback(self._background.discard)
