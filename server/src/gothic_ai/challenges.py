"""The director's hidden line conditions, decided only by the save branch's facts."""

from __future__ import annotations

import asyncio
import logging
from bisect import bisect_right
from collections.abc import Awaitable, Callable, Iterable
from dataclasses import dataclass, field
from typing import Any
from uuid import uuid4
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .game import GameError
from .protocol import GameMessage, Loading, Session
from .questbook import QuestBook
from .social import Social, _chance

log = logging.getLogger(__name__)

KINDS = ("no_blood", "no_reward", "secret_kept", "mercy")
CLOSED = {"done", "failed", "obsolete", "closed"}
TERMINAL = {f"story_quest_{state}" for state in CLOSED}
WATCHED = TERMINAL | {"challenge", "died", "quest_outcome", "lie", "found_out", "caught", "surrender"}

_DEFAULT_CHRONICLE_FACTS = Chronicle.facts
_DEFAULT_CHRONICLE_ENTRIES = Chronicle.entries
_DEFAULT_CHRONICLE_ENTRIES_SINCE = Chronicle.entries_since
_DISCLOSURE_KINDS = frozenset({"found_out", "caught"})


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is _DEFAULT_CHRONICLE_FACTS
        and getattr(type(chronicle), "entries", None) is _DEFAULT_CHRONICLE_ENTRIES
        and getattr(type(chronicle), "entries_since", None) is _DEFAULT_CHRONICLE_ENTRIES_SINCE
    )


def _hashable(value: Any) -> bool:
    if isinstance(value, (str, int, float, bool)) or value is None:
        return True
    try:
        hash(value)
    except TypeError:
        return False
    return True


@dataclass
class _ChallengesIndex:
    branch: str | None = None
    seq: int = 0
    dirty: bool = False
    open_challenges: dict[int, Fact] = field(default_factory=dict)
    finished: set[Any] = field(default_factory=set)
    hinted: set[Any] = field(default_factory=set)
    lines_by_seq: dict[int, Fact] = field(default_factory=dict)
    terminal_by_quest: dict[Any, list[int]] = field(default_factory=dict)
    outcomes_by_quest: dict[Any, tuple[list[int], list[Fact]]] = field(default_factory=dict)
    player_kills_by_npc: dict[Any, list[int]] = field(default_factory=dict)
    disclosures_by_quest: dict[Any, tuple[list[int], list[str]]] = field(default_factory=dict)
    lies_by_quest: dict[Any, list[int]] = field(default_factory=dict)
    spared_by_npc: dict[Any, list[int]] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.dirty = False
        self.open_challenges.clear()
        self.finished.clear()
        self.hinted.clear()
        self.lines_by_seq.clear()
        self.terminal_by_quest.clear()
        self.outcomes_by_quest.clear()
        self.player_kills_by_npc.clear()
        self.disclosures_by_quest.clear()
        self.lies_by_quest.clear()
        self.spared_by_npc.clear()

    def ingest(self, seq: int, fact: Fact) -> None:
        kind = fact.get("fact")
        if not isinstance(kind, str):
            return
        if kind == "challenge":
            if seq not in self.finished:
                self.open_challenges[seq] = fact
        elif kind in {"challenge_met", "challenge_failed"}:
            if "challenge" in fact and _hashable(fact["challenge"]):
                cid = fact["challenge"]
                self.finished.add(cid)
                self.open_challenges.pop(cid, None)
            else:
                self.dirty = True
        elif kind == "challenge_hint":
            cid = fact.get("challenge")
            if _hashable(cid):
                self.hinted.add(cid)
            else:
                self.dirty = True
        elif kind == "line":
            self.lines_by_seq[seq] = fact
        elif kind in TERMINAL:
            qid = fact.get("id")
            if _hashable(qid):
                self.terminal_by_quest.setdefault(qid, []).append(seq)
            else:
                self.dirty = True
        elif kind == "quest_outcome":
            qid = fact.get("quest")
            if _hashable(qid):
                seqs, facts = self.outcomes_by_quest.setdefault(qid, ([], []))
                seqs.append(seq)
                facts.append(fact)
            else:
                self.dirty = True
        elif kind == "died":
            if fact.get("killer") == "PLAYER":
                npc = fact.get("npc")
                if _hashable(npc):
                    self.player_kills_by_npc.setdefault(npc, []).append(seq)
                else:
                    self.dirty = True
        elif kind in _DISCLOSURE_KINDS:
            qid = fact.get("quest")
            if _hashable(qid):
                seqs, kinds = self.disclosures_by_quest.setdefault(qid, ([], []))
                seqs.append(seq)
                kinds.append(kind)
            else:
                self.dirty = True
        elif kind == "lie":
            qid = fact.get("quest")
            if _hashable(qid):
                self.lies_by_quest.setdefault(qid, []).append(seq)
            else:
                self.dirty = True
        elif kind == "surrender":
            if fact.get("status") == "spared":
                npc = fact.get("npc")
                if _hashable(npc):
                    self.spared_by_npc.setdefault(npc, []).append(seq)
                else:
                    self.dirty = True


_CHALLENGES_INDEX: WeakKeyDictionary[Chronicle, _ChallengesIndex] = WeakKeyDictionary()


def _challenges_index(chronicle: Any) -> _ChallengesIndex | None:
    if not _can_index(chronicle):
        return None
    idx = _CHALLENGES_INDEX.get(chronicle)
    if idx is None:
        idx = _ChallengesIndex()
        _CHALLENGES_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    if entries:
        try:
            for seq, fact in entries:
                idx.ingest(seq, fact)
        except BaseException:
            idx.reset(None)
            raise
    idx.seq = head
    return idx


def line_people(book: QuestBook, quests: Iterable[str], giver: str, characters: Iterable[str]) -> list[str]:
    """Freeze the line's people, including roles that have no quest goal of their own."""
    ids = set(quests)
    people = {giver, *characters}
    for id in ids:
        quest = book.all()[id]
        people.add(quest.giver)
        for stage in quest.stages:
            for goal in stage.goals:
                people.update((goal.npc, *goal.npcs))
    for chain in book.chronicle.facts("chain"):
        if ids.intersection(chain.get("quests", [])):
            for members in chain.get("roles", {}).values():
                people.update(members)
    return sorted({npc.upper() for npc in people if npc})


class Challenges:
    def __init__(
        self, chronicle: Chronicle, book: QuestBook, *, social: Callable[[], Awaitable[Social]] | None = None,
    ) -> None:
        self.chronicle, self.book = chronicle, book
        self.social = social
        self._pending: asyncio.Handle | None = None
        self._hints: set[asyncio.Task[None]] = set()
        self._loading = False
        chronicle.on_entry.append(self._on_entry)
        chronicle.link.listeners.append(self._on_message)
        self._schedule()

    def close(self) -> None:
        for task in self._hints:
            task.cancel()
        if self._pending is not None:
            self._pending.cancel()
            self._pending = None
        self.chronicle.on_entry.remove(self._on_entry)
        self.chronicle.link.listeners.remove(self._on_message)

    def _on_entry(self, seq: int, fact: Fact) -> None:
        if not self._loading and fact.get("fact") == "challenge":
            task = asyncio.create_task(self._hint(seq, fact))
            self._hints.add(task)
            task.add_done_callback(self._hints.discard)
        if not self._loading and fact.get("fact") in WATCHED:
            self._schedule()

    async def _hint(self, seq: int, challenge: Fact) -> None:
        if self.social is None or _chance("challenge_hint", str(seq)) >= 0.5:
            return
        idx = _challenges_index(self.chronicle)
        if idx is not None and not idx.dirty:
            if seq in idx.hinted:
                return
            line_id = challenge["line"]
            line = idx.lines_by_seq.get(line_id) if _hashable(line_id) else None
        else:
            if any(f.get("challenge") == seq for f in self.chronicle.facts("challenge_hint")):
                return
            line = next((f for n, f in self.chronicle.entries("line") if n == challenge["line"]), None)
        if line is None or not (giver := line.get("giver")):
            return
        candidates = sorted(set(challenge["people"]) - {giver, "PLAYER"})
        if not candidates:
            return
        branch = self.chronicle.branch
        try:
            social = await self.social()
        except (GameError, TimeoutError) as err:
            log.info("challenge hint: social unavailable: %s", err or type(err).__name__)
            social = None
        if self._loading or self.chronicle.branch != branch:
            return
        idx = _challenges_index(self.chronicle)
        if idx is not None and not idx.dirty:
            if seq in idx.hinted:
                return
        elif any(f.get("challenge") == seq for f in self.chronicle.facts("challenge_hint")):
            return
        known = social.ties.get(giver, {}) if social is not None else {}
        source = next((npc for npc in candidates if (tie := known.get(npc)) is not None
                       and (tie.meets or tie.deals or tie.bonds)), candidates[0])
        names = social.names if social is not None else {}
        self.chronicle.record({
            "fact": "challenge_hint", "id": uuid4().hex, "challenge": seq, "kind": challenge["kind"],
            "npc": giver, "name": names.get(giver, giver),
            "witnesses": [source], "witness_names": {source: names.get(source, source)},
            **{key: challenge[key] for key in ("chapter", "day", "hour", "minute")},
        })

    def _on_message(self, message: GameMessage) -> None:
        if isinstance(message, (Loading, Session)):
            self._loading = isinstance(message, Loading)
            for task in self._hints:
                task.cancel()
            if self._pending is not None:
                self._pending.cancel()
                self._pending = None
            if isinstance(message, Session):
                self._schedule()

    def _schedule(self) -> None:
        # QuestBook writes the closing state and its payment outcome in the same handler.
        if self._pending is None:
            self._pending = asyncio.get_running_loop().call_soon(self._check)

    def _check(self) -> None:
        self._pending = None
        idx = _challenges_index(self.chronicle)
        if idx is not None and not idx.dirty:
            if not idx.open_challenges:
                return
            for seq, challenge in list(idx.open_challenges.items()):
                result = self._result_indexed(seq, challenge, idx)
                if result is not None:
                    self.chronicle.record(result)
            return
        entries = self.chronicle.entries()
        finished = {
            fact["challenge"] for _, fact in entries
            if fact.get("fact") in {"challenge_met", "challenge_failed"}
        }
        for seq, challenge in entries:
            if challenge.get("fact") == "challenge" and seq not in finished:
                result = self._result(seq, challenge, entries)
                if result is not None:
                    self.chronicle.record(result)

    def _result_indexed(self, seq: int, challenge: Fact, idx: _ChallengesIndex) -> Fact | None:
        kind, quests = challenge["kind"], set(challenge["quests"])
        people = set(challenge["people"])
        closing: dict[str, int] = {}
        closed_at: int | None = None
        if quests:
            first_by_q: dict[str, int] = {}
            for q in quests:
                seqs = idx.terminal_by_quest.get(q)
                if not seqs:
                    break
                pos = bisect_right(seqs, seq)
                if pos >= len(seqs):
                    break
                first_by_q[q] = seqs[pos]
            if len(first_by_q) == len(quests):
                closed_at = max(first_by_q.values())
                for q in quests:
                    seqs = idx.terminal_by_quest[q]
                    closing[q] = seqs[bisect_right(seqs, closed_at) - 1]
        outcomes: list[tuple[int, Fact]] = []
        for q in quests:
            pair = idx.outcomes_by_quest.get(q)
            if pair is not None:
                o_seqs, o_facts = pair
                start = bisect_right(o_seqs, seq)
                for i in range(start, len(o_seqs)):
                    outcomes.append((o_seqs[i], o_facts[i]))
        outcomes.sort(key=lambda item: item[0])
        violation: tuple[int, str] | None = None
        if kind == "no_blood":
            for person in people:
                k_seqs = idx.player_kills_by_npc.get(person)
                if not k_seqs:
                    continue
                pos = bisect_right(k_seqs, seq)
                if pos < len(k_seqs):
                    n = k_seqs[pos]
                    if (closed_at is None or n <= closed_at) and (violation is None or n < violation[0]):
                        violation = (n, "died")
        elif kind == "secret_kept":
            for q in quests:
                d_pair = idx.disclosures_by_quest.get(q)
                if d_pair is None:
                    continue
                d_seqs, d_kinds = d_pair
                pos = bisect_right(d_seqs, seq)
                if pos < len(d_seqs):
                    n = d_seqs[pos]
                    if (closed_at is None or n <= closed_at) and (violation is None or n < violation[0]):
                        violation = (n, d_kinds[pos])
        elif kind == "no_reward":
            for n, f in outcomes:
                if f.get("pay") == "full":
                    violation = (n, "quest_outcome")
                    break
        base = {"challenge": seq, "kind": kind}
        if violation is not None:
            n, v_why = violation
            return {"fact": "challenge_failed", **base, "why": v_why, "evidence": [n]}
        if closed_at is None or any(self.book.progress(q).state not in CLOSED for q in quests):
            return None
        evidence = [*closing.values(), *(n for n, _ in outcomes)]
        why = None
        if kind == "no_reward":
            executed = [f for _, f in outcomes if f.get("how") != "dropped"]
            if not executed:
                why = "no_outcome"
            elif any(f.get("pay") != "none" for f in executed):
                why = "no_reward_refusal"
        elif kind == "secret_kept":
            lies: list[int] = []
            for q in quests:
                l_seqs = idx.lies_by_quest.get(q)
                if l_seqs:
                    lies.extend(l_seqs[bisect_right(l_seqs, seq):bisect_right(l_seqs, closed_at)])
            evidence.extend(lies)
            if not lies:
                why = "no_lie"
        elif kind == "mercy":
            spared: list[int] = []
            for person in people:
                s_seqs = idx.spared_by_npc.get(person)
                if s_seqs:
                    spared.extend(s_seqs[bisect_right(s_seqs, seq):bisect_right(s_seqs, closed_at)])
            evidence.extend(spared)
            if not spared:
                why = "no_mercy"
        evidence = sorted(set(evidence))
        if why is not None:
            return {"fact": "challenge_failed", **base, "why": why, "evidence": evidence}
        return {"fact": "challenge_met", **base, "line": challenge["line"],
                "people": challenge["people"], "evidence": evidence}

    def _result(self, seq: int, challenge: Fact, entries: list[tuple[int, Fact]]) -> Fact | None:
        kind, quests = challenge["kind"], set(challenge["quests"])
        people = set(challenge["people"])
        history = [(n, f) for n, f in entries if n > seq]
        closing: dict[str, int] = {}
        closed_at = None
        for n, fact in history:
            if fact.get("id") in quests and fact.get("fact") in TERMINAL:
                closing[fact["id"]] = n
                if closing.keys() == quests:
                    closed_at = n
                    break
        before_close = [(n, f) for n, f in history if closed_at is None or n <= closed_at]
        outcomes = [(n, f) for n, f in history
                    if f.get("fact") == "quest_outcome" and f.get("quest") in quests]
        violation = next((
            (n, f) for n, f in before_close
            if (kind == "no_blood" and f.get("fact") == "died"
                and f.get("killer") == "PLAYER" and f.get("npc") in people)
            or (kind == "secret_kept" and f.get("fact") in {"found_out", "caught"}
                and f.get("quest") in quests)
        ), None)
        if kind == "no_reward":
            violation = next(((n, f) for n, f in outcomes if f.get("pay") == "full"), None)
        base = {"challenge": seq, "kind": kind}
        if violation is not None:
            n, fact = violation
            return {"fact": "challenge_failed", **base, "why": fact["fact"], "evidence": [n]}
        if closed_at is None or any(self.book.progress(q).state not in CLOSED for q in quests):
            return None
        evidence = [*closing.values(), *(n for n, _ in outcomes)]
        why = None
        if kind == "no_reward":
            executed = [f for _, f in outcomes if f.get("how") != "dropped"]
            if not executed:
                why = "no_outcome"
            elif any(f.get("pay") != "none" for f in executed):
                why = "no_reward_refusal"
        elif kind == "secret_kept":
            lies = [n for n, f in before_close if f.get("fact") == "lie" and f.get("quest") in quests]
            evidence.extend(lies)
            if not lies:
                why = "no_lie"
        elif kind == "mercy":
            spared = [n for n, f in before_close if f.get("fact") == "surrender"
                      and f.get("status") == "spared" and f.get("npc") in people]
            evidence.extend(spared)
            if not spared:
                why = "no_mercy"
        evidence = sorted(set(evidence))
        if why is not None:
            return {"fact": "challenge_failed", **base, "why": why, "evidence": evidence}
        return {"fact": "challenge_met", **base, "line": challenge["line"],
                "people": challenge["people"], "evidence": evidence}
