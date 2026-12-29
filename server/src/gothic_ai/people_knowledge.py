"""What each NPC knows against other people, projected from the save branch's facts.

Sources describe both the original discovery and the rumor it starts. Adding a source needs one
entry in SOURCES; the rumor desk, the situation and witness warnings use that same description.
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field, replace
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .llm import Tool, ToolCall
from .protocol import ModFactEntry, Snapshot
from .turn import ToolOutcome
from .worldpack import default_bounty

_DEFAULT_BOUNTY_CLIENT = default_bounty().get("client") or {}
_BOUNTY_CLIENT_NPC: str = str(_DEFAULT_BOUNTY_CLIENT.get("npc", ""))
_BOUNTY_CLIENT_NAME: str = str(_DEFAULT_BOUNTY_CLIENT.get("name", ""))

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager

PLAYER = "PLAYER"
DAY = 24 * 60
SHOWN = 3


def rumor_subject(fact: Fact) -> str:
    """Old rumor facts concern the hero, including an omitted or empty subject."""
    return str(fact.get("subject") or PLAYER).upper()


@dataclass(frozen=True)
class Source:
    kind: str
    subject: str
    observer: str
    key: str
    context: str
    subject_name: str
    observer_name: str
    text: str
    warning_direct: str
    warning_heard: str
    hops: int = 2
    requires: tuple[tuple[str, str], ...] = ()
    about: str = ""
    about_name: str = ""
    direct_context: str = "ты раскрыл это сам"
    about_field: str = ""
    about_name_field: str = ""
    alternatives: tuple[Source, ...] = ()


def _participant_subject(participant: int) -> str:
    if type(participant) is not int or not 1 <= participant <= 0xFFFFFFFF:
        raise ValueError("Expected a nonzero uint32 participant")
    return f"PARTICIPANT:{participant}"


def participant_deed(
    event_id: str, participant: int, actor_name: str, action: str, *,
    target: str, target_name: str, witnesses: Mapping[str, str], day: int,
) -> Fact:
    """Build a Chronicle fact from host identity and package-supplied action and NPC witnesses."""
    if not all(value.strip() for value in (event_id, actor_name, action, target, target_name)):
        raise ValueError("Incomplete participant deed")
    names = {npc.upper(): name for npc, name in witnesses.items()}
    return {
        "fact": "participant_deed", "id": event_id, "actor": _participant_subject(participant),
        "actor_name": actor_name, "title": action, "target": target.upper(), "target_name": target_name,
        "witnesses": list(names), "witness_names": names, "day": day,
    }


SOURCES = {
    "participant_deed": Source(
        kind="participant_deed", subject="actor", observer="witnesses", key="id", context="",
        subject_name="actor_name", observer_name="witness_names",
        about_field="target", about_name_field="target_name",
        text="{subject_name} — {title}",
        warning_direct="{subject_name} — {title}",
        warning_heard="{subject_name} — {title} (со слов: {source_name})",
        direct_context="ты видел это сам",
    ),
    "challenge_hint": Source(
        kind="challenge_hint_no_blood", subject="npc", observer="witnesses", key="id", context="",
        subject_name="name", observer_name="witness_names",
        text="{subject_name} не терпит, когда при нём льётся кровь",
        warning_direct="{subject_name} не терпит, когда при нём льётся кровь",
        warning_heard=(
            "ты слышал, что {subject_name} не терпит, когда при нём льётся кровь; со слов: {source_name}"
        ),
        requires=(("kind", "no_blood"),), direct_context="ты слышал это сам",
        alternatives=(
            Source(
                kind="challenge_hint_no_reward", subject="npc", observer="witnesses", key="id", context="",
                subject_name="name", observer_name="witness_names",
                text="{subject_name} больше ценит тех, кто помогает не ради платы",
                warning_direct="{subject_name} больше ценит тех, кто помогает не ради платы",
                warning_heard=(
                    "ты слышал, что {subject_name} больше ценит тех, кто помогает не ради платы; "
                    "со слов: {source_name}"
                ),
                requires=(("kind", "no_reward"),), direct_context="ты слышал это сам",
            ),
            Source(
                kind="challenge_hint_secret_kept", subject="npc", observer="witnesses", key="id", context="",
                subject_name="name", observer_name="witness_names",
                text="{subject_name} ценит тех, кто умеет держать язык за зубами",
                warning_direct="{subject_name} ценит тех, кто умеет держать язык за зубами",
                warning_heard=(
                    "ты слышал, что {subject_name} ценит тех, кто умеет держать язык за зубами; "
                    "со слов: {source_name}"
                ),
                requires=(("kind", "secret_kept"),), direct_context="ты слышал это сам",
            ),
            Source(
                kind="challenge_hint_mercy", subject="npc", observer="witnesses", key="id", context="",
                subject_name="name", observer_name="witness_names",
                text="{subject_name} говорит, что пощадить труднее, чем убить",
                warning_direct="{subject_name} говорит, что пощадить труднее, чем убить",
                warning_heard=(
                    "ты слышал, что {subject_name} говорит, что пощадить труднее, чем убить; "
                    "со слов: {source_name}"
                ),
                requires=(("kind", "mercy"),), direct_context="ты слышал это сам",
            ),
        ),
    ),
    "gate_vouch_broken": Source(
        kind="gate_vouch_broken", subject="npc", observer="witnesses", key="id", context="",
        subject_name="name", observer_name="witness_names",
        text="{subject_name} поручился за преступника",
        warning_direct="{subject_name} поручился за преступника",
        warning_heard="ты слышал, что {subject_name} поручился за преступника; со слов: {source_name}",
        about=PLAYER, about_name="герой", direct_context="ты узнал об этом",
    ),
    "bounty_betrayal": Source(
        kind="bounty_betrayal", subject="npc", observer="witnesses", key="id", context="",
        subject_name="name", observer_name="witness_names",
        text="{subject_name} сдал Декстера герою",
        warning_direct="{subject_name} при тебе сдал Декстера герою",
        warning_heard="ты слышал, что {subject_name} сдал Декстера герою; со слов: {source_name}",
        about=_BOUNTY_CLIENT_NPC, about_name=_BOUNTY_CLIENT_NAME, direct_context="ты слышал это сам",
    ),
    "blamed": Source(
        kind="blamed", subject="culprit", observer="npc", key="id", context="",
        subject_name="culprit_name", observer_name="name",
        text="{title}",
        warning_direct="ты считаешь {subject_name} виновным; это убеждение, а не увиденное дело",
        warning_heard="{about_name} считает {subject_name} виновным; со слов: {source_name}",
        about_field="npc", about_name_field="name",
        direct_context="ты считаешь его виновным",
    ),
    "npc_accused": Source(
        kind="npc_suspected", subject="target", observer="witnesses", key="id", context="",
        subject_name="target_name", observer_name="witness_names",
        text="{about_name} думает, что {subject_name} украл(а) его вещь",
        warning_direct="{about_name} подозревает {subject_name} в краже; доказательств нет",
        warning_heard=(
            "ты слышал, что {about_name} подозревает {subject_name} в краже; со слов: {source_name}"
        ),
        requires=(("kind", "suspect"),), about_field="npc", about_name_field="name",
        direct_context="ты слышал обвинение; это подозрение, не доказательство",
        alternatives=(Source(
            kind="npc_accusation", subject="target", observer="witnesses", key="id", context="",
            subject_name="target_name", observer_name="witness_names",
            text="{about_name} обвиняет {subject_name} в краже своей вещи",
            warning_direct="{about_name} обвиняет {subject_name} в краже своей вещи",
            warning_heard="ты слышал обвинение {subject_name} в краже; со слов: {source_name}",
            requires=(("kind", "reclaim"),), about_field="npc", about_name_field="name",
            direct_context="ты слышал обвинение",
        ),),
    ),
    "exposed": Source(
        kind="cover",
        subject="liar",
        observer="npc",
        key="testimony",
        context="testimony",
        subject_name="witness_name",
        observer_name="name",
        text="{subject_name} покрывал(а) героя и лгал(а) человеку по имени {about_name}",
        warning_direct="{subject_name} уже лгал(а) тебе, покрывая героя",
        warning_heard="ты слышал, что {subject_name} лгал(а), покрывая героя; со слов: {source_name}",
    ),
    "npc_broken": Source(
        kind="npc_broken",
        subject="npc",
        observer="witnesses",
        key="deal",
        context="deal",
        subject_name="npc_name",
        observer_name="witness_names",
        text="{subject_name} не отдал(а) герою обещанное по сделке",
        warning_direct="{subject_name} при тебе не отдал(а) герою обещанное по сделке",
        warning_heard=(
            "ты слышал, что {subject_name} не отдал(а) герою обещанное по сделке; со слов: {source_name}"
        ),
        requires=(("how", "unpaid"),),
        about=PLAYER,
        about_name="герой",
        direct_context="ты слышал это сам",
    ),
    "npc_crime_seen": Source(
        kind="npc_theft",
        subject="culprit",
        observer="npc",
        key="crime",
        context="npc_crime",
        subject_name="culprit_name",
        observer_name="name",
        text="{subject_name} украл(а) чужую вещь у человека по имени {about_name}",
        warning_direct="{subject_name} при тебе украл(а) чужую вещь",
        warning_heard="ты слышал, что {subject_name} крал(а) чужое; со слов: {source_name}",
        requires=(("kind", "theft"),),
        about_field="victim",
        about_name_field="victim_name",
        direct_context="ты видел это сам",
        alternatives=(Source(
            kind="npc_attack",
            subject="culprit",
            observer="npc",
            key="crime",
            context="npc_crime",
            subject_name="culprit_name",
            observer_name="name",
            text="{subject_name} напал(а) на человека по имени {about_name}",
            warning_direct="{subject_name} при тебе напал(а) на другого человека",
            warning_heard="ты слышал, что {subject_name} нападал(а) на другого; со слов: {source_name}",
            requires=(("kind", "attack"),),
            about_field="victim",
            about_name_field="victim_name",
            direct_context="ты видел это сам",
            hops=3,
        ),),
    ),
}


def source_kind(kind: str) -> Source | None:
    return next(
        (s for root in SOURCES.values() for s in (root, *root.alternatives) if s.kind == kind), None,
    )


@dataclass(frozen=True)
class PersonKnowledge:
    key: str
    kind: str
    subject: str
    subject_name: str
    about: str
    about_name: str
    title: str
    source: str  # the discoverer, or the person who retold it
    source_name: str
    direct: bool
    day: int = 0

    def description(self) -> str:
        source = source_kind(self.kind)
        return source.text.format(**vars(self)) if source is not None else self.title


def _context_kinds() -> frozenset[str]:
    return frozenset(s.context for s in SOURCES.values() if s.context)


def _build_contexts(facts: Iterable[Fact]) -> dict[tuple[str, Any], Fact]:
    kinds = _context_kinds()
    contexts: dict[tuple[str, Any], Fact] = {}
    if not kinds:
        return contexts
    for f in facts:
        kind = f.get("fact")
        if kind in kinds:
            contexts.setdefault((kind, f.get("id")), f)
    return contexts


@dataclass
class _ContextIndex:
    branch: str | None = None
    seq: int = 0
    kinds: frozenset[str] = frozenset()
    contexts: dict[tuple[str, Any], Fact] = field(default_factory=dict)

    def reset(self, branch: str | None, kinds: frozenset[str]) -> None:
        self.branch = branch
        self.seq = 0
        self.kinds = kinds
        self.contexts.clear()


_CONTEXT_INDEX: WeakKeyDictionary[Chronicle, _ContextIndex] = WeakKeyDictionary()


def context_index(chronicle: Chronicle) -> Mapping[tuple[str, Any], Fact] | None:
    """Return an incrementally synced ``(context_kind, id) -> first Fact`` map for a real Chronicle."""
    if not isinstance(chronicle, Chronicle):
        return None
    kinds = _context_kinds()
    idx = _CONTEXT_INDEX.get(chronicle)
    if idx is None:
        idx = _ContextIndex()
        _CONTEXT_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch or idx.kinds != kinds:
        idx.reset(chronicle.branch, kinds)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch, kinds)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    if kinds:
        for _, f in entries:
            kind = f.get("fact")
            if kind in kinds:
                idx.contexts.setdefault((kind, f.get("id")), f)
    idx.seq = head
    return idx.contexts


def source_events(
    fact: Fact,
    facts: Iterable[Fact] = (),
    *,
    contexts: Mapping[tuple[str, Any], Fact] | None = None,
) -> list[PersonKnowledge]:
    """A source can name one observer or several; all start the same piece of news."""
    source = SOURCES.get(fact.get("fact", ""))
    if source is None:
        return []
    if not source.context:
        context: Fact = {}
    elif contexts is not None:
        context = contexts.get((source.context, fact.get(source.key)), {})
    else:
        context = next(
            (f for f in facts if f.get("fact") == source.context and f.get("id") == fact.get(source.key)),
            {},
        )
    values = {**context, **fact}
    source = next(
        (s for s in (source, *source.alternatives)
         if all(values.get(key) == value for key, value in s.requires)), None,
    )
    if source is None:
        return []
    subject = str(values.get(source.subject, "")).upper()
    if not subject or subject == PLAYER:
        return []
    observers = fact.get(source.observer, [])
    if isinstance(observers, str):
        observers = [observers]
    if not isinstance(observers, list):
        return []
    event_id = str(fact.get(source.key) or fact.get("by") or subject)
    subject_name = str(
        fact.get("subject_name") or fact.get(source.subject_name)
        or context.get(source.subject_name) or subject
    )
    names = fact.get(source.observer_name) or context.get(source.observer_name)
    entries = []
    for observer in dict.fromkeys(str(npc).upper() for npc in observers if npc):
        if observer in (PLAYER, subject):
            continue
        observer_name = str((names.get(observer) if isinstance(names, dict) else names) or observer)
        entries.append(PersonKnowledge(
            key=f"{fact['fact']}:{event_id}",
            kind=source.kind,
            subject=subject,
            subject_name=subject_name,
            about=source.about or str(values.get(source.about_field) or observer),
            about_name=(source.about_name or str(values.get(source.about_name_field)
                        or values.get(source.about_field) or observer_name)),
            title=str(fact.get("title") or ""),
            source=observer,
            source_name=observer_name,
            direct=True,
            day=int(values.get("day", int(values.get("minute", 0)) // DAY)),
        ))
    return entries


def source_event(
    fact: Fact,
    facts: Iterable[Fact] = (),
    *,
    contexts: Mapping[tuple[str, Any], Fact] | None = None,
) -> PersonKnowledge | None:
    """The first discovery, for callers that need only one source observer."""
    return next(iter(source_events(fact, facts, contexts=contexts)), None)


@dataclass
class _PeopleIndex:
    branch: str | None = None
    seq: int = 0
    sources_sig: tuple[tuple[str, Source], ...] = ()
    context_kinds: frozenset[str] = frozenset()
    dead: set[Any] = field(default_factory=set)
    refuted: set[Any] = field(default_factory=set)
    latest_belief: dict[tuple[Any, Any], Any] = field(default_factory=dict)
    contexts: dict[tuple[str, Any], Fact] = field(default_factory=dict)
    facts_by_npc: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    fame_by_npc: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)

    def reset(self, branch: str | None, sources_sig: tuple[tuple[str, Source], ...]) -> None:
        self.branch = branch
        self.seq = 0
        self.sources_sig = sources_sig
        self.context_kinds = frozenset(s.context for _, s in sources_sig if s.context)
        self.dead.clear()
        self.refuted.clear()
        self.latest_belief.clear()
        self.contexts.clear()
        self.facts_by_npc.clear()
        self.fame_by_npc.clear()


def _merge_by_seq(
    mapping: Mapping[Any, list[tuple[int, Fact]]], names: tuple[str, ...]
) -> list[Fact]:
    if len(names) == 1:
        return [f for _, f in mapping.get(names[0], ())]
    combined: list[tuple[int, Fact]] = []
    for name in names:
        combined.extend(mapping.get(name, ()))
    if not combined:
        return []
    combined.sort(key=lambda pair: pair[0])
    out: list[Fact] = []
    last_seq = -1
    for seq, fact in combined:
        if seq != last_seq:
            out.append(fact)
            last_seq = seq
    return out


class PeopleKnowledge:
    """A read-only projection: a load rolls it back, with no cached state or new facts."""

    def __init__(self, chronicle: Chronicle) -> None:
        self.chronicle = chronicle
        self._index = _PeopleIndex()

    def _names(self, npc: str) -> tuple[str, ...]:
        """What the person learned under any of his script names is his knowledge (identity.py)."""
        return self.chronicle.memory.identities.names(npc)

    def _sync_index(self) -> _PeopleIndex | None:
        if not isinstance(self.chronicle, Chronicle):
            return None
        idx = getattr(self, "_index", None)
        if idx is None:
            idx = self._index = _PeopleIndex()
        sources_sig = tuple(SOURCES.items())
        if idx.branch != self.chronicle.branch or idx.sources_sig != sources_sig:
            idx.reset(self.chronicle.branch, sources_sig)
        branch, head, entries = self.chronicle.entries_since(idx.seq)
        if branch != idx.branch or head < idx.seq:
            idx.reset(branch, sources_sig)
            branch, head, entries = self.chronicle.entries_since(0)
            idx.branch = branch
        context_kinds = idx.context_kinds
        for seq, f in entries:
            kind = f.get("fact")
            if kind == "died":
                idx.dead.add(f.get("npc"))
            elif kind == "blame_refuted":
                idx.refuted.add(f.get("blamed"))
            elif kind == "blamed":
                idx.latest_belief[(f.get("npc"), f.get("crime"))] = f.get("id")
            if kind in context_kinds:
                idx.contexts.setdefault((kind, f.get("id")), f)
            added_npcs: set[Any] | None = None
            src = SOURCES.get(kind, None) if isinstance(kind, str) else None
            if src is not None:
                obs_fields = {s.observer for s in (src, *src.alternatives)}
                added_npcs = set()
                for field_name in obs_fields:
                    observers = f.get(field_name, [])
                    if isinstance(observers, str):
                        observers = [observers]
                    if not isinstance(observers, list):
                        continue
                    for obs_raw in observers:
                        if not obs_raw:
                            continue
                        obs = str(obs_raw).upper()
                        if obs != PLAYER and obs not in added_npcs:
                            added_npcs.add(obs)
                            idx.facts_by_npc.setdefault(obs, []).append((seq, f))
            if kind == "rumor":
                to = f.get("to")
                if to:
                    subj = rumor_subject(f)
                    if subj != PLAYER:
                        if added_npcs is None or to not in added_npcs:
                            idx.facts_by_npc.setdefault(to, []).append((seq, f))
                    elif f.get("kind") == "fame":
                        idx.fame_by_npc.setdefault(to, []).append((seq, f))
            elif kind == "feat_fame":
                for witness in dict.fromkeys(f.get("witnesses", ())):
                    idx.fame_by_npc.setdefault(witness, []).append((seq, f))
        idx.seq = head
        return idx

    def of(self, npc: str) -> list[PersonKnowledge]:
        names = self._names(npc)
        if (idx := self._sync_index()) is not None:
            dead = idx.dead
            refuted = idx.refuted
            latest_belief = idx.latest_belief
            contexts: Mapping[tuple[str, Any], Fact] = idx.contexts
            candidate_facts = _merge_by_seq(idx.facts_by_npc, names)
        else:
            facts = self.chronicle.facts()
            dead = {f.get("npc") for f in facts if f.get("fact") == "died"}
            refuted = {f.get("blamed") for f in facts if f.get("fact") == "blame_refuted"}
            latest_belief = {
                (f.get("npc"), f.get("crime")): f.get("id")
                for f in facts if f.get("fact") == "blamed"
            }
            contexts = _build_contexts(facts)
            candidate_facts = facts
        known: dict[tuple[str, str, str], PersonKnowledge] = {}
        for f in candidate_facts:
            if f.get("fact") == "blamed" and (
                f.get("id") in refuted
                or latest_belief.get((f.get("npc"), f.get("crime"))) != f.get("id")
            ):
                continue
            entry = next((e for e in source_events(f, (), contexts=contexts) if e.source in names), None)
            if entry is None and (
                f.get("fact") == "rumor" and f.get("to") in names
                and rumor_subject(f) != PLAYER and source_kind(f.get("kind", "")) is not None
            ):
                entry = PersonKnowledge(
                    key=str(f.get("quest", "")),
                    kind=str(f["kind"]),
                    subject=rumor_subject(f),
                    subject_name=str(f.get("subject_name") or rumor_subject(f)),
                    about=str(f.get("about", "")),
                    about_name=str(f.get("about_name") or f.get("about", "")),
                    title=str(f.get("title", "")),
                    source=str(f.get("from", "")),
                    source_name=str(f.get("from_name") or f.get("from", "")),
                    direct=False,
                    day=int(f.get("day", 0)),
                )
            elif entry is None:
                continue
            if entry.subject in names or entry.subject in dead:
                continue
            key = (entry.kind, entry.subject, entry.key)
            # Replayed facts never multiply the knowledge, and hearsay cannot replace a discovery.
            old = known.get(key)
            if old is not None and (old.direct or not entry.direct):
                continue
            known.pop(key, None)
            known[key] = entry
        return list(reversed(known.values()))

    @staticmethod
    def _lines(entries: list[PersonKnowledge], names: tuple[str, ...]) -> list[str]:
        lines = []
        for entry in entries[:SHOWN]:
            source = source_kind(entry.kind)
            how = (
                source.direct_context if entry.direct and source is not None
                else f"со слов: {entry.source_name}"
            )
            description = entry.description()
            if entry.kind == "blamed" and entry.direct and entry.about in names:
                prefix = f"{entry.about_name} считает, что "
                if description.startswith(prefix):
                    description = "ты считаешь, что " + description.removeprefix(prefix)
            lines.append(f"- {description} ({how})")
        return lines

    @staticmethod
    def participant_context(addressee: str, participant: int, facts: tuple[ModFactEntry, ...]) -> str:
        """Project one host snapshot without writing anything to the single-player journal."""
        subject = _participant_subject(participant)
        shared: list[str] = []
        personal: list[PersonKnowledge] = []
        disposition = "neutral"
        for fact in facts:
            if fact.scope == "global":
                shared.append(fact.text)
                continue
            if fact.scope != "npc" or fact.subject != subject:
                continue
            tags: dict[str, str] = {}
            witnesses: dict[str, str] = {}
            reports: list[tuple[str, str]] = []
            for tag in fact.tags:
                key, _, value = tag.partition(":")
                if key == "witness" and value:
                    entity, _, name = value.partition(":")
                    if not entity.isdecimal() or not 0 < int(entity) < 2**64:
                        raise ValueError("Invalid witness entity")
                    witnesses[entity] = name or entity
                elif key == "report":
                    sender, _, receiver = value.partition(":")
                    reports.append((sender, receiver))
                elif key in ("actor", "target", "attitude"):
                    if key in tags:
                        raise ValueError("Duplicate participant deed tag")
                    tags[key] = value
            target = tags.get("target", "")
            deed = participant_deed(
                fact.fact_id, participant, tags.get("actor", ""), fact.text,
                target=target, target_name=target, witnesses=witnesses, day=fact.t // 86_400_000,
            )
            observed = {event.source: event for event in source_events(deed)}
            entry = observed.get(addressee)
            if entry is None:
                # A report has to name an actual witness of this very deed.
                entry = next((replace(observed[src], direct=False) for src, dst in reports
                              if src in observed and dst == addressee), None)
            if entry is None:
                continue
            personal.append(entry)
            disposition = tags.get("attitude", "neutral")
            if disposition not in ("positive", "negative", "neutral"):
                raise ValueError("Invalid participant disposition")
        personal.reverse()
        lines = [f"Disposition: {disposition}"]
        lines.extend(f"Shared fact: {text}" for text in shared[-SHOWN:])
        lines.extend(PeopleKnowledge._lines(personal, (addressee,)))
        return "\n".join(lines)

    def context(self, npc: str, *, participant: int | None = None) -> str | None:
        entries = self.of(npc)
        if participant is not None:
            subject = _participant_subject(participant)
            entries = [entry for entry in entries if entry.subject == subject]
        lines = self._lines(entries, self._names(npc))
        blocks = ["Что ты знаешь о людях вокруг:\n" + "\n".join(lines)] if lines else []
        if participant is None and (fame := self._fame_context(npc)):
            blocks.append(fame)
        return "\n".join(blocks) if blocks else None

    def _fame_context(self, npc: str) -> str | None:
        names = self._names(npc)
        if (idx := self._sync_index()) is not None:
            fame_facts: Iterable[Fact] = _merge_by_seq(idx.fame_by_npc, names)
        else:
            fame_facts = self.chronicle.facts()
        known: dict[str, tuple[str, bool]] = {}
        for fact in fame_facts:
            direct = fact.get("fact") == "feat_fame" and any(n in fact["witnesses"] for n in names)
            heard = (
                fact.get("fact") == "rumor" and fact.get("kind") == "fame"
                and fact.get("to") in names and rumor_subject(fact) == PLAYER
            )
            if not direct and not heard:
                continue
            key = fact["feat"]
            old = known.get(key)
            if old is not None and (old[1] or not direct):
                continue
            how = "ты видел это сам" if direct else f"со слов: {fact['from_name']}"
            known[key] = (f"- «{fact['title']}» — {fact['text']} ({how})", direct)
        if not known:
            return None
        lines = [line for line, _ in reversed(list(known.values()))][:SHOWN]
        return (
            "Что о герое говорят люди:\n" + "\n".join(lines)
            + "\nМожешь узнать героя по этой славе и назвать его так своими словами."
        )

    def warning(self, npc: str, subject: str) -> str | None:
        entry = next((e for e in self.of(npc) if e.subject in self._names(subject)), None)
        if entry is None or (source := source_kind(entry.kind)) is None:
            return None
        text = source.warning_direct if entry.direct else source.warning_heard
        return f"({text.format(**vars(entry))})"

    async def prepare(self, npc: str) -> None:
        pass

    def situation(self, npc: str) -> str | None:
        return self.context(npc)

    all_tools: tuple[Tool, ...] = ()

    def tools(self, npc: str) -> list[Tool]:
        return []

    async def handle(
        self, dialogue: DialogueManager, conv: Conversation, call: ToolCall, snap: Snapshot | None
    ) -> ToolOutcome | None:
        return None
