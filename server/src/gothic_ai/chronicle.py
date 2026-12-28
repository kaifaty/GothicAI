"""What really happened (docs/story-graph.md, stage 4): code owns the truth, npc's own their beliefs.

Facts are JSON events in the memory log of the save branch (`kind='fact'`), so a load brings back
exactly what had happened before that save. Each has a `fact` kind:

- `died`: an npc died (`npc`, `tag` for the director's creatures, `killer`: PLAYER or an npc);
- `spawned`: the director put `count` creatures of `instance` into the world under `tag`;
- the quests (quests.py) add `quest`, `paid`, `belief`, `lie`, `found_out`, `rumor`.

The game also reports, once a second, how many of each tag still live, how far the nearest one is from
the npc's being watched and how far the nearest one it sees (`story_world`, the engine's own sight since
v12): the rules that find lies out look at that.
"""

from __future__ import annotations

import asyncio
import json
import logging
from bisect import bisect_right
from collections import Counter
from collections.abc import Callable, Coroutine
from dataclasses import dataclass, field
from typing import Any

from .chronicle_types import (
    BaseFact,
    BrokenFact,
    CaughtFact,
    ClaimFact,
    CrimeFact,
    DeathSummary,
    DefeatedFact,
    DiedFact,
    Fact,
    FateEndFact,
    FeatEpilogueFact,
    FeatEpilogueShownFact,
    FeatFact,
    KnownFact,
    PaidFact,
    QuestFact,
    RumorFact,
    SpawnedFact,
    died_fact,
)
from .game import GameError, GameLink
from .memory import MemoryStore
from .protocol import GameMessage, HeroKill, MemoryCmd, NpcDied, Session, StoryWorld

log = logging.getLogger(__name__)


@dataclass
class Tag:
    """The director's creatures under one tag, as the game last reported them."""

    alive: int = 0
    dead: int = 0
    near: dict[str, float] = field(default_factory=dict)  # watched npc -> cm to the nearest living one
    seen: dict[str, float] = field(default_factory=dict)  # watched npc -> cm to the nearest one it sees


class Chronicle:
    def __init__(self, link: GameLink, memory: MemoryStore) -> None:
        self.link = link
        self.memory = memory
        self.branch: str | None = None
        self.tags: dict[str, Tag] = {}
        self.on_fact: list[Callable[[Fact], None]] = []  # every new fact, after it is written
        self.on_entry: list[Callable[[int, Fact], None]] = []
        self._hero_kills: dict[str, HeroKill] = {}  # hero_kill precedes npc_died
        self._background: set[asyncio.Task[Any]] = set()
        # The branch's facts and incremental projections as read so far: each read fetches only newer
        # rows (by seq), since trust, deals and rumors query the chronicle on every turn.
        self._cached: str | None = None
        self._seq = 0
        self._all: list[tuple[int, Fact]] = []
        self._all_seqs: list[int] = []
        self._by_kind: dict[str | None, list[tuple[int, Fact]]] = {}
        self._kind_seqs: dict[str | None, list[int]] = {}
        self._killed_total: Counter[str] = Counter()
        self._killed_by: Counter[tuple[str, str]] = Counter()
        self._defeated_latest: dict[tuple[Any, Any], int] = {}
        self._defeated_projected: list[tuple[int, Fact]] = []
        self._all_projected: list[tuple[int, Fact]] = []
        self._defeated_dirty = False
        link.listeners.append(self._on_message)
        if link.session is not None:
            self._on_session(link.session)

    def _reset_cache(self, branch: str) -> None:
        self._cached = branch
        self._seq = 0
        self._all = []
        self._all_seqs = []
        self._by_kind = {}
        self._kind_seqs = {}
        self._killed_total = Counter()
        self._killed_by = Counter()
        self._defeated_latest = {}
        self._defeated_projected = []
        self._all_projected = []
        self._defeated_dirty = False

    def _ingest(self, seq: int, fact: Fact) -> None:
        entry = (seq, fact)
        kind = fact.get("fact")
        self._all.append(entry)
        self._all_seqs.append(seq)
        self._by_kind.setdefault(kind, []).append(entry)
        self._kind_seqs.setdefault(kind, []).append(seq)
        if kind == "died":
            tag = fact.get("tag")
            if isinstance(tag, str):
                self._killed_total[tag] += 1
                killer = fact.get("killer")
                if isinstance(killer, str):
                    self._killed_by[(tag, killer)] += 1
        if kind == "defeated":
            key = (fact["npc"], fact["day"])
            prev = self._defeated_latest.get(key)
            self._defeated_latest[key] = seq
            if prev is None and not self._defeated_dirty:
                self._defeated_projected.append(entry)
                self._all_projected.append(entry)
            else:
                self._defeated_dirty = True
        elif not self._defeated_dirty:
            self._all_projected.append(entry)
        self._seq = seq

    def _sync(self) -> bool:
        if self.branch is None:
            return False
        if self._cached != self.branch:
            self._reset_cache(self.branch)
        # Facts written straight into the store (tests, another chronicle) are seen too.
        for seq, content in self.memory.facts_since(self.branch, self._seq):
            self._ingest(seq, json.loads(content))
        return True

    def _refresh_defeated(self) -> None:
        if not self._defeated_dirty:
            return
        latest = self._defeated_latest
        self._defeated_projected = [
            (seq, f)
            for seq, f in self._by_kind.get("defeated", ())
            if latest[(f["npc"], f["day"])] == seq
        ]
        self._all_projected = [
            (seq, f)
            for seq, f in self._all
            if f.get("fact") != "defeated" or latest[(f["npc"], f["day"])] == seq
        ]
        self._defeated_dirty = False

    def record(self, fact: KnownFact) -> int | None:
        if self.branch is None:
            log.warning("no session: fact not kept %s", fact)
            return None
        payload: Fact = fact if isinstance(fact, dict) else dict(fact)
        seq = self.memory.add_fact(self.branch, json.dumps(payload, ensure_ascii=False))
        log.info("fact: %s", payload)
        # the head goes into the next save, so a load brings this fact back
        self._spawn(self.link.send(MemoryCmd(branch=self.branch, seq=seq)))
        for listener in self.on_fact:
            listener(payload)
        for listener in self.on_entry:
            listener(seq, payload)
        return seq

    def facts(self, kind: str | None = None) -> list[Fact]:
        """The branch's facts (of one `kind`), oldest first. The list is the caller's own, but the dicts
        in it are shared by every reader: read them, never change them."""
        return [fact for _, fact in self.entries(kind)]

    def entries_since(
        self, seq: int = 0, kind: str | None = None
    ) -> tuple[str | None, int, list[tuple[int, Fact]]]:
        """Return ``(branch, head_seq, new_entries)`` for facts with sequence number ``> seq``.

        Returns raw append-only entries in ascending ``seq`` order (including all ``defeated``
        snapshots) so incremental projections can advance in ``O(delta_F)`` without copying the
        whole chronicle. Callers compare ``branch`` with their cached branch to reset on save load
        or rollback.
        """
        if not self._sync():
            return None, 0, []
        head = self._seq
        if seq >= head:
            return self.branch, head, []
        if kind is None:
            entries: list[tuple[int, Fact]] = self._all
            seqs: list[int] = self._all_seqs
        else:
            entries = self._by_kind.get(kind, [])
            seqs = self._kind_seqs.get(kind, [])
        if not entries:
            return self.branch, head, []
        if seq <= 0:
            return self.branch, head, list(entries)
        idx = bisect_right(seqs, seq)
        if idx >= len(entries):
            return self.branch, head, []
        return self.branch, head, entries[idx:]

    def entries(self, kind: str | None = None) -> list[tuple[int, Fact]]:
        """The branch's facts with their save sequence numbers, oldest first, optionally by kind.

        Defeat counts are daily snapshots: keep their history in the log for save rollback, but expose
        only the latest count for each victim and day.
        """
        if not self._sync():
            return []
        if kind is None:
            self._refresh_defeated()
            return list(self._all_projected)
        if kind == "defeated":
            self._refresh_defeated()
            return list(self._defeated_projected)
        return list(self._by_kind.get(kind, ()))

    def killed(self, tag: str, by: str | None = None) -> int:
        """How many of the tag died (by `by`, e.g. PLAYER), as written down."""
        if not self._sync():
            return 0
        if by is None:
            return self._killed_total[tag]
        return self._killed_by[(tag, by)]

    def death_summary(self, tag: str) -> DeathSummary:
        """Aggregate recorded deaths for `tag` broken down by killer."""
        if not self._sync():
            return DeathSummary(tag=tag, total=0, by_killer={})
        by_killer = {
            killer: count
            for (t, killer), count in self._killed_by.items()
            if t == tag and count
        }
        return DeathSummary(tag=tag, total=self._killed_total[tag], by_killer=by_killer)

    def near(self, tag: str, npc: str) -> float | None:
        """cm from the npc to the nearest living creature of the tag; None: none lives, or not watched."""
        state = self.tags.get(tag)
        return state.near.get(npc.upper()) if state else None

    def seen(self, tag: str, npc: str) -> float | None:
        """cm from the npc to the nearest living creature of the tag it sees now (not behind a wall); None:
        it sees none."""
        state = self.tags.get(tag)
        return state.seen.get(npc.upper()) if state else None

    def _on_message(self, msg: GameMessage) -> None:
        match msg:
            case Session():
                self._on_session(msg)
            case HeroKill():
                # Only humans and tagged monsters also produce npc_died. Do not retain every wild kill.
                self._hero_kills.clear()
                self._hero_kills[msg.npc] = msg
            case NpcDied():
                kill = self._hero_kills.pop(msg.npc, None)
                self.record(
                    died_fact(
                        msg.npc,
                        name=msg.name,
                        tag=msg.tag,
                        killer=msg.killer,
                        monster=kill.monster if kill is not None else None,
                        guild=kill.guild if kill is not None else None,
                    )
                )
            case StoryWorld():
                self.tags = {
                    t.tag: Tag(
                        t.alive,
                        t.dead,
                        {n.npc.upper(): n.distance for n in t.near},
                        {n.npc.upper(): n.seen for n in t.near if n.seen is not None},
                    )
                    for t in msg.tags
                }

    def _on_session(self, session: Session) -> None:
        self.branch = session.branch
        self.memory.ensure_branch(session.branch, session.parent, session.parent_seq)
        self.tags.clear()  # the game reports them again for this world
        self._hero_kills.clear()

    def _spawn(self, coro: Coroutine[Any, Any, Any]) -> None:
        async def run() -> None:
            try:
                await coro
            except GameError:
                pass  # the game is gone; it learns the head again on reconnect

        task = asyncio.create_task(run())
        self._background.add(task)
        task.add_done_callback(self._background.discard)


__all__ = [
    "BaseFact",
    "BrokenFact",
    "CaughtFact",
    "Chronicle",
    "ClaimFact",
    "CrimeFact",
    "DeathSummary",
    "DefeatedFact",
    "DiedFact",
    "Fact",
    "FateEndFact",
    "FeatEpilogueFact",
    "FeatEpilogueShownFact",
    "FeatFact",
    "KnownFact",
    "PaidFact",
    "QuestFact",
    "RumorFact",
    "SpawnedFact",
    "Tag",
    "died_fact",
]
