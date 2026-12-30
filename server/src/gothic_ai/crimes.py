"""The hero's deeds and their actual witnesses, independent of the on-scene reaction.

The bridge supplies ownership and pre-reaction combat state. Truth and each npc's knowledge are read
from the Chronicle's save branch; crime_react.py settles held deeds. Community law lives in
crime_law.py and supplies the scripts' PETZ counters through the existing story commands.
Rules were checked against GOTHIC.DAT: C_IsTakenItemMyPossession, B_AssessTheft,
B_AssessDamage/B_Attack, B_AssessMurder, and the lifted C_NpcBelongsTo* helpers.
"""

from __future__ import annotations

from collections import Counter
from collections.abc import Callable, Iterable, Mapping
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any, Literal

from .chronicle import Chronicle, Fact
from .crime_sides import CrimeSides
from .deal_text import term
from .game import GameError, GameLink
from .gamedata.storygraph import StoryGraph
from .mercy import fresh_surrender, fresh_yield
from .npc_cheat import keeps
from .people_knowledge import rumor_subject
from .promise_breach import silence_facts
from .protocol import DeedItem, DeedSnapshot, GameMessage, HeroDeed, NpcRoster, NpcViews, Session, Snapshot
from .worldpack import GOTHIC_GAME_IDS, LawRules, default_law_rules, default_story_policy
from .worldpack import Community as Community

if TYPE_CHECKING:
    from .blame import Blame
    from .concerns import Concern
    from .crime_react import CrimeReact
    from .dialogue import DialogueManager
    from .places import PlaceBook
    from .sightings import Sightings

SUSPECT_MIN = 30  # a remembered presence within half an hour of the theft, at the same place


@dataclass(frozen=True)
class CrimeKnowledge:
    crime: Fact
    degree: Literal["seen", "heard", "suspects"]
    source: str = ""
    hops: int = 0
    suspect: str = "PLAYER"
    forgiven: bool = False
    silenced: bool = False
    excuse: str = ""
    excuse_by: str = ""
    excuse_by_name: str = ""


_POLICY = default_story_policy()
HERO = {"PLAYER", "HERO", "PC_HERO"}
PUBLIC_GUILDS: set[int] = {int(g) for g in (_POLICY.get("public_guilds") or (-1, 0, 15))}
TOUGH_GUILDS: set[int] = {int(g) for g in (_POLICY.get("tough_guilds") or (6, 7, 9, 13))}


COMMUNITIES = default_law_rules().communities


def _inventory(items: Iterable[DeedItem | Mapping[str, Any]]) -> Counter[str]:
    result: Counter[str] = Counter()
    for entry in items:
        item, count = (
            (entry.item, entry.count)
            if isinstance(entry, DeedItem)
            else (str(entry["item"]), int(entry["count"]))
        )
        result[item.upper()] += count
    return result


def pickpocket_outcome(
    before: Iterable[DeedItem | Mapping[str, Any]],
    after: Iterable[DeedItem | Mapping[str, Any]],
    picked_before: int = 0,
    picked_after: int = 0,
    caught: bool = False,
) -> Literal["success", "failure"] | None:
    """Resolve an executed pickpocket choice from its original script's before/after state.

    B_Beklauen marks AIV_PlayerHasPickedMyPocket only on success. The 28 bespoke choices give
    actual items and use AR_THEFT when caught. A real gain proves success even if AR_THEFT remains
    from an earlier attempt. A marked pocket without a gain or a caught attempt proves no new deed.
    """
    if _inventory(after) - _inventory(before):
        return "success"
    if caught:
        return "failure"
    if not picked_before and not picked_after:
        return "failure"
    return None


_DEFAULT_CHRONICLE_FACTS = Chronicle.facts
_DEFAULT_CHRONICLE_ENTRIES_SINCE = Chronicle.entries_since


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is _DEFAULT_CHRONICLE_FACTS
        and getattr(type(chronicle), "entries_since", None) is _DEFAULT_CHRONICLE_ENTRIES_SINCE
    )


def _hashable(value: Any) -> bool:
    try:
        hash(value)
        return True
    except TypeError:
        return False


@dataclass
class _CrimeIndex:
    branch: str | None = None
    seq: int = 0
    graph_ref: Any = None
    crimes_first: dict[Any, Fact] = field(default_factory=dict)
    crimes_latest: dict[Any, Fact] = field(default_factory=dict)
    crime_entries_by_id: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    sides_by_npc_crime: dict[tuple[Any, Any], Fact] = field(default_factory=dict)
    forgiven_by_npc_crime: set[tuple[Any, Any]] = field(default_factory=set)
    ordinary_silences: dict[tuple[Any, Any], list[tuple[int, Any]]] = field(default_factory=dict)
    cover_silences: dict[tuple[Any, Any], list[tuple[int, Any]]] = field(default_factory=dict)
    testimonies_by_tid: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    evidence_by_npc: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    seen_ids_by_npc: dict[Any, set[Any]] = field(default_factory=dict)
    attitude_applied_by_npc: dict[Any, set[tuple[Any, Any]]] = field(default_factory=dict)
    chest_thefts_by_owner_chest: dict[tuple[str, str], list[Fact]] = field(default_factory=dict)
    suspected_by_crime: set[tuple[str, Any, str]] = field(default_factory=set)
    suspected_body: set[tuple[str, str, str]] = field(default_factory=set)
    suspected_blood: set[tuple[str, str, str]] = field(default_factory=set)
    initiatives_by_npc: dict[str, set[str]] = field(default_factory=dict)
    died_npcs: set[str] = field(default_factory=set)
    died_monster_npcs: set[str] = field(default_factory=set)
    violence_kinds_by_victim: dict[str, set[str]] = field(default_factory=dict)
    restituted_crimes: set[Any] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.graph_ref = None
        self.crimes_first.clear()
        self.crimes_latest.clear()
        self.crime_entries_by_id.clear()
        self.sides_by_npc_crime.clear()
        self.forgiven_by_npc_crime.clear()
        self.ordinary_silences.clear()
        self.cover_silences.clear()
        self.testimonies_by_tid.clear()
        self.evidence_by_npc.clear()
        self.seen_ids_by_npc.clear()
        self.attitude_applied_by_npc.clear()
        self.chest_thefts_by_owner_chest.clear()
        self.suspected_by_crime.clear()
        self.suspected_body.clear()
        self.suspected_blood.clear()
        self.initiatives_by_npc.clear()
        self.died_npcs.clear()
        self.died_monster_npcs.clear()
        self.violence_kinds_by_victim.clear()
        self.restituted_crimes.clear()


class Crimes:
    def __init__(
        self,
        link: GameLink,
        chronicle: Chronicle,
        *,
        graph: StoryGraph | None = None,
        dialogue: DialogueManager | None = None,
        places: PlaceBook | None = None,
        names: Callable[[str], str] | None = None,
        cover: bool = True,
        mercy: bool = True,
        law_rules: LawRules | None = None,
    ) -> None:
        self.link = link
        self.chronicle = chronicle
        self.law_rules = law_rules or default_law_rules()
        self.graph = graph
        self.dialogue = dialogue
        self.places = places
        self.names = names or (lambda npc: npc)
        self.cover = cover
        self.mercy = mercy
        self._ticks = 0
        self.sightings: Sightings | None = None
        self.blame: Blame | None = None
        self.react: CrimeReact | None = None
        self.people: dict[str, dict[str, Any]] = {}  # static world metadata, never beliefs
        self.sides = CrimeSides(self)
        self._index = _CrimeIndex()
        self._noncrimes: set[str] = set()  # completed negative classifications, only in this world
        self.on_noncrime: list[Callable[[str], None]] = []
        chronicle.on_fact.append(self._on_fact)
        link.listeners.append(self._on_message)

    def facts(self) -> list[Fact]:
        """The current save branch's deeds, including those inherited at its saved head."""
        return self.chronicle.facts("crime")

    async def close(self) -> None:
        if self._on_message in self.link.listeners:
            self.link.listeners.remove(self._on_message)
        if self._on_fact in self.chronicle.on_fact:
            self.chronicle.on_fact.remove(self._on_fact)

    def _sync_index(self) -> _CrimeIndex | None:
        if not _can_index(self.chronicle):
            return None
        idx = getattr(self, "_index", None)
        if idx is None:
            idx = self._index = _CrimeIndex()
        if idx.branch != self.chronicle.branch or idx.graph_ref is not self.graph:
            idx.reset(self.chronicle.branch)
            idx.graph_ref = self.graph
        branch, head, entries = self.chronicle.entries_since(idx.seq)
        if branch != idx.branch or head < idx.seq:
            idx.reset(branch)
            idx.graph_ref = self.graph
            branch, head, entries = self.chronicle.entries_since(0)
            idx.branch = branch
        if entries:
            try:
                for seq, f in entries:
                    kind = f.get("fact")
                    if not isinstance(kind, str):
                        continue
                    if kind == "crime":
                        cid = f.get("id")
                        if _hashable(cid):
                            idx.crimes_first.setdefault(cid, f)
                            idx.crimes_latest[cid] = f
                            idx.crime_entries_by_id.setdefault(cid, []).append((seq, f))
                        ckind = f.get("kind")
                        if ckind == "theft":
                            victim, chest = f.get("victim"), f.get("chest")
                            if isinstance(victim, str) and isinstance(chest, str):
                                idx.chest_thefts_by_owner_chest.setdefault((victim, chest), []).append(f)
                        elif ckind in ("attack", "murder") and not (
                            ckind == "murder" and f.get("lawful_fight")
                        ):
                            v_raw = f.get("victim")
                            if isinstance(v_raw, str) and v_raw:
                                idx.violence_kinds_by_victim.setdefault(self._npc(v_raw), set()).add(ckind)
                    elif kind == "crime_side":
                        npc_raw, cid = f.get("npc"), f.get("crime")
                        if _hashable(npc_raw) and _hashable(cid):
                            idx.sides_by_npc_crime.setdefault((npc_raw, cid), f)
                    elif kind == "forgiven":
                        npc_raw, cid = f.get("npc"), f.get("crime")
                        if _hashable(npc_raw) and _hashable(cid):
                            idx.forgiven_by_npc_crime.add((npc_raw, cid))
                    elif kind == "silenced":
                        npc_raw, cid = f.get("npc"), f.get("crime")
                        if _hashable(npc_raw) and _hashable(cid):
                            key = (npc_raw, cid)
                            deal = f.get("deal", "")
                            if f.get("cover"):
                                idx.cover_silences.setdefault(key, []).append((seq, deal))
                            else:
                                idx.ordinary_silences.setdefault(key, []).append((seq, deal))
                    elif kind == "deal":
                        npc_raw = f.get("npc")
                        if _hashable(npc_raw):
                            deal = str(f.get("deal", ""))
                            silence = f.get("silence")
                            if isinstance(silence, (list, tuple, set)):
                                for s_key in silence:
                                    if isinstance(s_key, str) and s_key.startswith("crime:"):
                                        idx.ordinary_silences.setdefault(
                                            (npc_raw, s_key.removeprefix("crime:")), []
                                        ).append((seq, deal))
                            promise = f.get("cover")
                            if (
                                isinstance(promise, dict)
                                and promise.get("crime")
                                and _hashable(promise["crime"])
                            ):
                                idx.cover_silences.setdefault((npc_raw, promise["crime"]), []).append(
                                    (seq, deal)
                                )
                    elif kind == "crime_seen":
                        npc_raw, cid = f.get("npc"), f.get("crime")
                        if _hashable(npc_raw):
                            idx.evidence_by_npc.setdefault(npc_raw, []).append((seq, f))
                            if _hashable(cid):
                                idx.seen_ids_by_npc.setdefault(npc_raw, set()).add(cid)
                    elif kind == "rumor":
                        to_raw = f.get("to")
                        if rumor_subject(f) == "PLAYER" and f.get("crime") and _hashable(to_raw):
                            idx.evidence_by_npc.setdefault(to_raw, []).append((seq, f))
                    elif kind == "testimony":
                        tid, npc_raw = f.get("id"), f.get("npc")
                        if _hashable(tid):
                            idx.testimonies_by_tid.setdefault(tid, []).append((seq, f))
                        if _hashable(npc_raw):
                            idx.evidence_by_npc.setdefault(npc_raw, []).append((seq, f))
                    elif kind == "crime_suspected":
                        npc_raw, cid, suspect = f.get("npc"), f.get("crime"), f.get("suspect")
                        if _hashable(npc_raw):
                            idx.evidence_by_npc.setdefault(npc_raw, []).append((seq, f))
                        if isinstance(npc_raw, str) and isinstance(suspect, str):
                            if _hashable(cid):
                                idx.suspected_by_crime.add((npc_raw, cid, suspect))
                            if cid == "murder" and isinstance(f.get("body"), str):
                                idx.suspected_body.add((npc_raw, f["body"], suspect))
                            elif cid == "attack" and isinstance(f.get("trace"), str):
                                idx.suspected_blood.add((npc_raw, f["trace"], suspect))
                    elif kind == "crime_attitude":
                        npc_raw, cid, att = f.get("npc"), f.get("crime"), f.get("attitude")
                        if _hashable(npc_raw) and _hashable(cid) and _hashable(att):
                            idx.attitude_applied_by_npc.setdefault(npc_raw, set()).add((cid, att))
                    elif kind == "initiative":
                        npc_raw, occ = f.get("npc"), f.get("occasion")
                        if isinstance(npc_raw, str) and isinstance(occ, str):
                            idx.initiatives_by_npc.setdefault(npc_raw, set()).add(occ)
                    elif kind == "died":
                        raw_npc = f.get("npc")
                        if isinstance(raw_npc, str) and raw_npc:
                            norm = self._npc(raw_npc)
                            idx.died_npcs.add(norm)
                            if f.get("monster") is True:
                                idx.died_monster_npcs.add(norm)
                    elif kind == "crime_restitution":
                        cid = f.get("crime")
                        if _hashable(cid):
                            idx.restituted_crimes.add(cid)
            except BaseException:
                idx.reset(None)
                raise
        idx.seq = head
        return idx

    def restituted(self, crime: str) -> bool:
        if _hashable(crime) and (idx := self._sync_index()) is not None:
            return crime in idx.restituted_crimes
        return any(f.get("crime") == crime for f in self.chronicle.facts("crime_restitution"))

    def _is_silenced(self, idx: _CrimeIndex, npc: str, crime: str) -> bool:
        key = (npc, crime)
        for _, deal in idx.ordinary_silences.get(key, ()):
            if keeps(self.chronicle, deal, "silence"):
                return True
        if self.cover:
            for _, deal in idx.cover_silences.get(key, ()):
                if keeps(self.chronicle, deal, "cover"):
                    return True
        return False

    def crime(self, crime: str) -> Fact | None:
        if (idx := self._sync_index()) is not None:
            return idx.crimes_first.get(crime)
        return next((f for f in self.facts() if f.get("id") == crime), None)

    def side(self, npc: str, crime: str) -> Fact | None:
        """A witness's recorded side, inherited with the save branch like the deed itself."""
        if (idx := self._sync_index()) is not None:
            return idx.sides_by_npc_crime.get((npc.upper(), crime))
        return next((
            fact for fact in self.chronicle.facts("crime_side")
            if fact.get("npc") == npc.upper() and fact.get("crime") == crime
        ), None)

    def learn_side(self, npc: str, crime: Fact) -> Fact | None:
        """Record a listener's own side before its knowledge can trigger consequences."""
        npc = npc.upper()
        side = self.side(npc, crime["id"])
        if side is not None or crime.get("kind") != "murder":
            return side
        why = self.sides.heard_reason(npc, crime)
        if why is None:
            return None
        side = {"fact": "crime_side", "npc": npc, "crime": crime["id"], "why": why}
        self.chronicle.record(side)
        return side

    def _side_excuse(self, npc: str, crime: str) -> dict[str, str]:
        side = self.side(npc, crime)
        if side is None:
            return {}
        return {
            "excuse": side["why"],
            "excuse_by": side["npc"],
            "excuse_by_name": self.names(side["npc"]),
        }

    def _testimony_excuse(self, testimony: Fact, crime: str) -> dict[str, str]:
        return testimony.get("crime_excuses", {}).get(crime) or self._side_excuse(
            testimony.get("witness", ""), crime
        )

    def excuse(self, npc: str, crime: str) -> dict[str, str]:
        """The teller's own side wins; otherwise preserve its first justified source."""
        npc = npc.upper()
        if side := self._side_excuse(npc, crime):
            return side
        if (idx := self._sync_index()) is not None:
            facts_iter: Iterable[Fact] = (f for _, f in idx.evidence_by_npc.get(npc, ()))
        else:
            facts_iter = self.chronicle.facts()
        for fact in facts_iter:
            if (
                fact.get("fact") == "rumor" and fact.get("to") == npc
                and fact.get("crime") == crime and rumor_subject(fact) == "PLAYER"
                and fact.get("excuse")
            ):
                return {key: fact.get(key, "") for key in ("excuse", "excuse_by", "excuse_by_name")}
            if (
                fact.get("fact") == "testimony" and fact.get("npc") == npc
                and crime in self.testimony_crimes(fact)
            ):
                if excuse := self._testimony_excuse(fact, crime):
                    return excuse
        return {}

    def excuse_text(self, crime: Fact, excuse: Mapping[str, str]) -> str:
        by = excuse.get("excuse_by_name") or self.names(excuse.get("excuse_by", ""))
        victim = self.names(crime.get("victim", ""))
        reasons = {
            "fought": f"{victim} fought him",
            "companion": f"{victim} attacked the hero and his companions",
            "hostile": f"{victim} was his enemy",
            "quest": f"wanted {victim} dead",
        }
        reason = reasons.get(excuse.get("excuse", ""))
        return f"{by} says: {reason}" if reason else ""

    def does_not_blame(self, npc: str, crime: Fact) -> bool:
        """A personal side, or an unrelated listener accepting a justified account."""
        if self.side(npc, crime["id"]) is not None:
            return True
        if (
            crime.get("kind") != "murder" or self.react is None
            or self.react.base_role(npc, crime) != "stranger"
        ):
            return False
        return any(
            k.crime["id"] == crime["id"] and k.suspect == "PLAYER"
            and k.degree == "heard" and k.excuse
            for k in self.known(npc)
        )

    def blamed(self, npc: str, crime: str) -> bool:
        """An active belief in another culprit suspends this victim's demand against the hero."""
        return self.blame is not None and self.blame.active(npc, crime) is not None

    def classified_noncrime(self, deed: str) -> bool:
        """An explicit classification result; an unrecorded or duplicate deed is not one."""
        return deed in self._noncrimes

    def _noncrime(self, deed: str) -> None:
        if deed not in self._noncrimes:
            self._noncrimes.add(deed)
            for listener in self.on_noncrime:
                listener(deed)

    def seen(self, npc: str) -> list[Fact]:
        if (idx := self._sync_index()) is not None:
            ids = idx.seen_ids_by_npc.get(npc.upper())
            if not ids:
                return []
            matched = [
                entry
                for cid in ids
                for entry in idx.crime_entries_by_id.get(cid, ())
            ]
            matched.sort(key=lambda pair: pair[0])
            return [f for _, f in matched]
        ids = {f.get("crime") for f in self.chronicle.facts("crime_seen") if f.get("npc") == npc.upper()}
        return [f for f in self.facts() if f.get("id") in ids]

    def testimony_crimes(self, testimony: Fact) -> list[str]:
        """With cover disabled old testimony yields its truth, while ordinary silence still applies."""
        about = testimony.get("about")
        if isinstance(about, str) and about.upper() not in HERO:
            return []  # testimony about another NPC never proves anything about the hero
        if self.cover or not testimony.get("cover"):
            return list(testimony.get("crime_told", []))
        if (idx := self._sync_index()) is not None:
            t_seq = next(
                (s for s, f in idx.testimonies_by_tid.get(testimony.get("id"), ()) if f == testimony),
                None,
            )
            witness = testimony.get("witness")
            out: list[str] = []
            for c in testimony.get("crime_saw", ()):
                silences = idx.ordinary_silences.get((witness, c))
                if silences and any(
                    (t_seq is None or s_seq < t_seq) and keeps(self.chronicle, deal, "silence")
                    for s_seq, deal in silences
                ):
                    continue
                out.append(c)
            return out
        silent = set()
        for fact in self.chronicle.facts():
            if fact == testimony:
                break
            silent.update(
                promise.get("crime")
                for promise in silence_facts(self.chronicle, fact, cover=False)
                if promise.get("npc") == testimony.get("witness")
            )
        return [c for c in testimony.get("crime_saw", []) if c not in silent]

    def known(self, npc: str) -> list[CrimeKnowledge]:
        """The single view of an npc's knowledge. Ownership alone never teaches it anything."""
        npc = npc.upper()
        rank = {"suspects": 0, "heard": 1, "seen": 2}
        if (idx := self._sync_index()) is not None:
            out: dict[tuple[str, str], CrimeKnowledge] = {}
            for _, f in idx.evidence_by_npc.get(npc, ()):
                entries: list[tuple[str, str, str, int, str]] = []
                kind = f.get("fact")
                if kind == "crime_seen":
                    entries.append((f["crime"], "seen", npc, 0, "PLAYER"))
                elif kind == "rumor":
                    entries.append((f["crime"], "heard", f.get("from", ""), int(f.get("hops", 1)), "PLAYER"))
                elif kind == "testimony":
                    told = self.testimony_crimes(f)
                    entries += [(c, "heard", f.get("witness", ""), 1, "PLAYER") for c in told]
                elif kind == "crime_suspected":
                    entries.append((f["crime"], "suspects", npc, 0, f.get("suspect", "PLAYER")))
                for crime, degree, source, hops, suspect in entries:
                    crime_fact = idx.crimes_latest.get(crime)
                    if crime_fact is None:
                        continue
                    key = (crime, suspect)
                    previous = out.get(key)
                    excuse: dict[str, str] = {}
                    if degree == "heard":
                        excuse = (
                            self._testimony_excuse(f, crime) if kind == "testimony"
                            else {k: f.get(k, "") for k in ("excuse", "excuse_by", "excuse_by_name")}
                        )
                    if (
                        previous is None
                        or rank[degree] > rank[previous.degree]
                        or (
                            degree == previous.degree == "heard"
                            and excuse.get("excuse")
                            and not previous.excuse
                        )
                    ):
                        forgiven = (npc, crime) in idx.forgiven_by_npc_crime
                        silenced = self._is_silenced(idx, npc, crime)
                        out[key] = CrimeKnowledge(
                            crime_fact, degree, source, hops, suspect, forgiven, silenced,
                            excuse.get("excuse", ""), excuse.get("excuse_by", ""),
                            excuse.get("excuse_by_name", ""),
                        )
            return list(out.values())
        facts = self.chronicle.facts()
        crimes = {f["id"]: f for f in facts if f.get("fact") == "crime"}
        silences = {
            (promise.get("npc"), promise.get("crime"))
            for f in facts for promise in silence_facts(self.chronicle, f, cover=self.cover)
        }
        forgiven_set = {
            (s.get("npc"), s.get("crime"))
            for s in facts if s.get("fact") == "forgiven"
        }
        out = {}
        for f in facts:
            if f.get("fact") == "rumor" and rumor_subject(f) != "PLAYER":
                continue
            entries = []
            if f.get("fact") == "crime_seen" and f.get("npc") == npc:
                entries.append((f["crime"], "seen", npc, 0, "PLAYER"))
            elif f.get("fact") == "rumor" and f.get("to") == npc and f.get("crime"):
                entries.append((f["crime"], "heard", f.get("from", ""), int(f.get("hops", 1)), "PLAYER"))
            elif f.get("fact") == "testimony" and f.get("npc") == npc:
                told = self.testimony_crimes(f)
                entries += [(c, "heard", f.get("witness", ""), 1, "PLAYER") for c in told]
            elif f.get("fact") == "crime_suspected" and f.get("npc") == npc:
                entries.append((f["crime"], "suspects", npc, 0, f.get("suspect", "PLAYER")))
            for crime, degree, source, hops, suspect in entries:
                if crime not in crimes:
                    continue
                key = (crime, suspect)
                previous = out.get(key)
                excuse = {}
                if degree == "heard":
                    excuse = (
                        self._testimony_excuse(f, crime) if f.get("fact") == "testimony"
                        else {k: f.get(k, "") for k in ("excuse", "excuse_by", "excuse_by_name")}
                    )
                if (
                    previous is None or rank[degree] > rank[previous.degree]
                    or (degree == previous.degree == "heard" and excuse.get("excuse") and not previous.excuse)
                ):
                    forgiven = (npc, crime) in forgiven_set
                    silenced = (npc, crime) in silences
                    out[key] = CrimeKnowledge(
                        crimes[crime], degree, source, hops, suspect, forgiven, silenced,
                        excuse.get("excuse", ""), excuse.get("excuse_by", ""),
                        excuse.get("excuse_by_name", ""),
                    )
        return list(out.values())

    def describe(self, crime: Fact, lang: str = "en") -> str:
        """Describe a real deed; callers decide whether it is known or merely suspected."""
        victim = self.names(crime.get("victim") or crime.get("owner") or "")
        match crime.get("kind"):
            case "theft":
                item = crime.get("item_name") or crime.get("item") or term("property", lang)
                count = int(crime.get("count", 0))
                goods = f"{item} ×{count}" if count > 1 else item
                if crime.get("outcome") == "failure":
                    action = term("pickpocket_attempt", lang)
                elif crime.get("method") == "pickpocket":
                    action = term("stole_pocket", lang, goods)
                elif crime.get("chest"):
                    action = term("stole_chest", lang, goods)
                else:
                    action = term("stole", lang, goods)
                if victim:
                    action += " " + term("crime_victim", lang, victim)
            case "attack":
                action = term("betrayed" if crime.get("yield_broken") else "attacked", lang, victim)
            case "murder":
                action = term("killed_surrendered" if crime.get("surrendered") else "killed", lang, victim)
            case _:
                action = term("killed_sheep", lang)
        place = self.places.of(crime.get("waypoint")) if self.places is not None else None
        where = ""
        if place is not None:
            if lang == "ru":
                where = f" {place.where_ru}"
            elif lang == "pl":
                where = f" ({place.en or place.ru})"
            else:
                where = f" {place.where_en or place.en or place.ru}"
        day = term("day", lang, crime.get("day", 0))
        time = f"{int(crime.get('hour', 0)):02}:{int(crime.get('minute', 0)):02}"
        return f"{term('hero_deed', lang, action)}{where} ({day}, {time})"

    def situation(self, npc: str) -> str | None:
        lines = []
        for k in self.known(npc):
            if k.suspect != "PLAYER":
                continue
            what = self.describe(k.crime)
            if k.degree == "seen":
                if k.crime.get("surrendered"):
                    what = "he " + what.removeprefix("the hero ")
                line = f"You saw this yourself: {what}."
            elif k.degree == "heard":
                line = f"You heard from {self.names(k.source)}: {what} (retellings: {k.hops})."
                if k.excuse:
                    line += " " + self.excuse_text(k.crime, {
                        "excuse": k.excuse, "excuse_by": k.excuse_by, "excuse_by_name": k.excuse_by_name,
                    }) + "."
            else:
                line = f"You suspect this: {what}. You saw the hero nearby but did not witness the deed."
            if self.side(npc, k.crime["id"]) is not None:
                line += " The victim was your enemy. You do not blame the hero."
            elif self.does_not_blame(npc, k.crime):
                line += " You do not blame the hero."
            if k.forgiven:
                line += " You forgave this deed."
            if k.silenced:
                line += " You promised to keep this deed secret."
            lines.append(line)
        return "What you know about the hero's deeds:\n" + "\n".join(lines) if lines else None

    def distrust(self, npc: str) -> list[str]:
        """Only direct proof, or a victim's learned grievance, breaks its reliance on his word."""
        community = self._person_community(npc)
        return [
            self.describe(k.crime)
            for k in self.known(npc)
            if k.suspect == "PLAYER"
            and k.degree != "suspects"
            and not k.forgiven
            and not self.does_not_blame(npc, k.crime)
            and (
                k.degree == "seen"
                or k.crime.get("victim") == npc.upper()
                or (k.crime.get("kind") == "murder" and community and k.crime.get("community") == community)
            )
        ]

    def attitude(self, npc: str) -> str | None:
        """The initial reaction to this knowledge, not the npc's current intent."""
        attitudes = {self._attitude_of(npc, k) for k in self.known(npc)}
        return "hostile" if "hostile" in attitudes else "wary" if "wary" in attitudes else None

    def _attitude_of(self, npc: str, knowledge: CrimeKnowledge) -> str | None:
        if knowledge.suspect != "PLAYER" or knowledge.degree == "suspects" or knowledge.forgiven:
            return None
        if self.does_not_blame(npc, knowledge.crime):
            return None
        community = self._person_community(npc)
        crime = knowledge.crime
        if crime.get("kind") == "murder" and community and crime.get("community") == community:
            return "hostile"
        return "wary" if knowledge.degree == "seen" or crime.get("victim") == npc.upper() else None

    def _person_community(self, npc: str) -> str | None:
        person = self.people.get(npc.upper(), {})
        guild = int(person.get("guild", -1))
        if guild in self.law_rules.ambiguous_guilds() and "npctype" not in person:
            return None  # do not mistake an OldCamp member for a townsman before reading its type
        return self.community(guild, int(person.get("npctype", 0)), npc=npc)

    async def prepare(self, npc: str) -> None:
        npc = npc.upper()
        # story_people has guilds, but OldCamp/BL membership also depends on NPCTYPE. Read both
        # fields through the existing evaluator rather than guessing a community from a name.
        if self.known(npc) and "npctype" not in self.people.get(npc, {}):
            branch = self.chronicle.branch
            try:
                values = await self.link.story_eval(
                    npc,
                    [["field", ["inst", "SELF"], "GUILD"], ["field", ["inst", "SELF"], "NPCTYPE"]],
                )
            except (GameError, TimeoutError):
                values = []
            if (
                self.chronicle.branch == branch
                and len(values) == 2
                and all(isinstance(v, int) for v in values)
            ):
                self.people[npc] = {**self.people.get(npc, {}), "guild": values[0], "npctype": values[1]}
        # Only a deferred murder reaction may begin here. Ordinary turns never reassert wariness.
        self._apply_attitude(npc, hostile_only=True)

    def _apply_attitude(
        self,
        npc: str,
        *,
        crimes: set[str] | None = None,
        hostile_only: bool = False,
    ) -> None:
        if self.dialogue is None:
            return
        npc = npc.upper()
        if (idx := self._sync_index()) is not None:
            applied: set[tuple[Any, Any]] = idx.attitude_applied_by_npc.get(npc, set())
        else:
            applied = {
                (f.get("crime"), f.get("attitude"))
                for f in self.chronicle.facts("crime_attitude")
                if f.get("npc") == npc
            }
        pending = []
        for knowledge in self.known(npc):
            crime = knowledge.crime["id"]
            if crimes is not None and crime not in crimes:
                continue
            attitude = self._attitude_of(npc, knowledge)
            if (
                attitude is None
                or (hostile_only and attitude != "hostile")
                or (crime, attitude) in applied
                or (crime, "hostile") in applied
            ):
                continue
            pending.append((crime, attitude))
        if not pending:
            return
        attitude = "hostile" if any(a == "hostile" for _, a in pending) else "wary"
        name = self.names(npc)
        current = self.dialogue.open(npc, name).intent.attitude
        if current != "hostile" and current != attitude:
            # This is a belief change only; vanilla still owns every physical reaction in this layer.
            self.dialogue.change_intent(npc, name, body=False, attitude=attitude)
        # Consume the reaction even when an existing wary/hostile intent already covers it. The
        # conversational model may soften later, and a load must not revive the old reaction.
        for crime, reaction in pending:
            self.chronicle.record(
                {"fact": "crime_attitude", "npc": npc, "crime": crime, "attitude": reaction}
            )

    def _on_fact(self, fact: Fact) -> None:
        if fact.get("fact") == "rumor" and rumor_subject(fact) != "PLAYER":
            return
        if fact.get("fact") in {"crime_seen", "rumor", "testimony"}:
            npc = fact.get("npc") or fact.get("to")
            crimes = set(fact.get("crime_told", []))
            if fact.get("crime"):
                crimes.add(fact["crime"])
            if npc and crimes:
                self._apply_attitude(npc, crimes=crimes)

    def suspect_chest(
        self,
        npc: str,
        chest: str,
        missing: Mapping[str, int],
        *,
        waypoint: str = "",
    ) -> list[Fact]:
        """A missing item plus a remembered presence is suspicion, never proof of the thief."""
        if self.sightings is None:
            return []
        npc = npc.upper()
        idx = self._sync_index() if isinstance(chest, str) else None
        crimes_iter = (
            tuple(idx.chest_thefts_by_owner_chest.get((npc, chest), ()))
            if idx is not None
            else self.facts()
        )
        out = []
        for crime in crimes_iter:
            if (
                crime.get("kind") != "theft"
                or crime.get("chest") != chest
                or crime.get("victim") != npc
                or crime.get("item") not in missing
            ):
                continue
            at = (
                int(crime.get("day", 0)) * 1440 + int(crime.get("hour", 0)) * 60 + int(crime.get("minute", 0))
            )
            place = self.places.of(crime.get("waypoint") or waypoint) if self.places is not None else None
            if place is None:
                continue  # no spatial evidence is better than accusing everyone seen that day
            for s in self.sightings.mind(npc).sightings:
                if (
                    s.trace_kind
                    or s.end < at - SUSPECT_MIN
                    or s.start > at + SUSPECT_MIN
                    or place.id not in s.place_ids
                ):
                    continue
                if idx is not None and _hashable(crime["id"]) and isinstance(s.who, str):
                    already = (npc, crime["id"], s.who) in idx.suspected_by_crime
                else:
                    already = any(
                        f.get("npc") == npc and f.get("crime") == crime["id"] and f.get("suspect") == s.who
                        for f in self.chronicle.facts("crime_suspected")
                    )
                if already:
                    continue
                fact = {
                    "fact": "crime_suspected",
                    "npc": npc,
                    "crime": crime["id"],
                    "suspect": s.who,
                    "chest": chest,
                    "sighting": s.record(),
                }
                self.chronicle.record(fact)
                if idx is not None:
                    idx = self._sync_index()
                out.append(fact)
        return out

    def suspect_body(self, npc: str, body: str, trace: str, *, died: int, place: str) -> list[Fact]:
        """A body found plus the hero remembered at its place within half an hour of the death is
        suspicion of murder, by the chest's rule; never proof, and never who really killed him."""
        if self.sightings is None:
            return []
        npc, body = npc.upper(), body.upper()
        idx = self._sync_index()
        out = []
        for s in self.sightings.present(npc, place, died, SUSPECT_MIN, skip={body}):
            if s.who not in HERO:
                continue  # people and creatures are NpcCrimes.suspect_body's, in their own namespace
            if idx is not None and isinstance(s.who, str):
                already = (npc, body, s.who) in idx.suspected_body
            else:
                already = any(
                    f.get("npc") == npc and f.get("crime") == "murder" and f.get("body") == body
                    and f.get("suspect") == s.who
                    for f in self.chronicle.facts("crime_suspected")
                )
            if already:
                continue
            fact = {
                "fact": "crime_suspected",
                "npc": npc,
                "crime": "murder",  # no deed id: the server does not know whose deed it was
                "suspect": s.who,
                "body": body,
                "trace": trace,
                "died": died,
                "place": place,
                "sighting": s.record(),
            }
            self.chronicle.record(fact)
            if idx is not None:
                idx = self._sync_index()
            out.append(fact)
        return out

    def suspect_blood(self, npc: str, trace: str, *, at: int, place: str) -> list[Fact]:
        """Blood found (v60) plus the hero remembered at its place within half an hour of the freshest
        stain is suspicion of an attack, by the chest's rule: «someone was hurt here», never whom or by
        whom. People are NpcCrimes.suspect_blood's."""
        if self.sightings is None:
            return []
        npc = npc.upper()
        idx = self._sync_index() if isinstance(trace, str) else None
        out = []
        for s in self.sightings.present(npc, place, at, SUSPECT_MIN):
            if s.who not in HERO:
                continue
            if idx is not None and isinstance(s.who, str):
                already = (npc, trace, s.who) in idx.suspected_blood
            else:
                already = any(
                    f.get("npc") == npc and f.get("crime") == "attack" and f.get("trace") == trace
                    and f.get("suspect") == s.who
                    for f in self.chronicle.facts("crime_suspected")
                )
            if already:
                continue
            fact = {
                "fact": "crime_suspected",
                "npc": npc,
                "crime": "attack",  # no deed id: the server does not know whose blood or whose deed
                "suspect": s.who,
                "trace": trace,
                "bled": at,
                "place": place,
                "sighting": s.record(),
            }
            self.chronicle.record(fact)
            if idx is not None:
                idx = self._sync_index()
            out.append(fact)
        return out

    def concerns(self, npc: str) -> list[Concern]:
        from .concerns import Concern

        npc_upper = npc.upper()
        idx = self._sync_index()
        raised: set[Any] | tuple[Any, ...] = (
            idx.initiatives_by_npc.get(npc_upper, ())
            if idx is not None
            else {f.get("occasion") for f in self.chronicle.facts("initiative") if f.get("npc") == npc_upper}
        )
        return [
            Concern(
                f"crime_suspected:{k.crime['id']}",
                npc_upper,
                1,
                "ask the hero about missing property; you suspect him, without proof",
                f"something went missing from your chest and you suspect the hero: {self.describe(k.crime)}",
            )
            for k in self.known(npc)
            if k.degree == "suspects"
            and k.suspect == "PLAYER"
            and not k.forgiven
            and f"crime_suspected:{k.crime['id']}" not in raised
        ]

    all_tools = ()

    def tools(self, npc: str) -> list:
        return []

    async def handle(self, dialogue: Any, conv: Any, call: Any, snap: Any) -> None:
        return None

    def lawkeepers(self, community: str | None) -> tuple[str, ...]:
        definition = self.law_rules.communities.get(community or "")
        if definition is None:
            return ()
        if self.graph is None:
            return definition.lawkeepers
        # Use the actual graph's PETZMASTER nodes, not a name inferred from an npc's guild.
        found = {node.npc for node in self.graph.nodes.values() if node.id.endswith("_PETZMASTER")}
        return tuple(npc for npc in definition.lawkeepers if npc in found)

    def community(self, guild: int, npctype: int = 0, *, npc: str = "") -> str | None:
        """The community of a victim; a guild-only owner has ordinary NPCTYPE 0."""
        communities = self.law_rules.communities
        if self.graph is not None:
            for key, definition in communities.items():
                if not definition.helper:
                    continue
                function = self.graph.functions.get(definition.helper)
                if function and function.get("lifted"):
                    if self._community_expr(function["body"], guild, npctype):
                        return key
            # Missing helpers in a partial graph do not make ordinary people stateless.
        fallback = self.law_rules.match_community(guild, npctype, npc=npc)
        if fallback is not None and self.graph is not None:
            helper = communities[fallback].helper
            function = self.graph.functions.get(helper) if helper else None
            if function and function.get("lifted"):
                return None  # the actual DAT's helper rejected this vanilla fallback
        return fallback

    def _community_expr(self, expr: list, guild: int, npctype: int) -> int | bool:
        match expr:
            case ["int", value, *_]:
                return int(value)
            case ["field", _, "GUILD"]:
                return guild
            case ["field", _, "NPCTYPE"]:
                return npctype
            case ["fn", name, *_] if self.graph is not None:
                return self._community_expr(self.graph.functions[name]["body"], guild, npctype)
            case ["!", operand]:
                return not self._community_expr(operand, guild, npctype)
            case ["==", left, right]:
                return self._community_expr(left, guild, npctype) == self._community_expr(
                    right, guild, npctype
                )
            case ["&&", *operands]:
                return all(self._community_expr(x, guild, npctype) for x in operands)
            case ["||", *operands]:
                return any(self._community_expr(x, guild, npctype) for x in operands)
            case _:
                raise ValueError(f"unsupported vanilla community expression: {expr!r}")

    def _npc(self, symbol: str) -> str:
        symbol = symbol.upper()
        return self.graph.npc(symbol) if self.graph is not None else symbol

    def _ownership(self, deed: DeedSnapshot, *, culprit: str = "") -> tuple[str, int, int] | None:
        """Whose property was taken, strongest explicit ownership first; None means lawful.

        An explicitly owned item stays its owner's even in a public room. Conversely a dropped
        unowned item is no one's property, as C_IsTakenItemMyPossession's ITEM_DROPPED check says.
        """
        sources = [
            (deed.owner, deed.owner_npc_guild, deed.owner_npctype, deed.owner_guild),
        ]
        if deed.item_dropped and not deed.owner:
            return None
        if deed.chest:
            sources.append(
                (deed.chest_owner, deed.chest_owner_guild, deed.chest_owner_npctype, deed.chest_guild)
            )
        sources.append((deed.room_owner, deed.room_owner_guild, deed.room_owner_npctype, deed.room_guild))
        for owner, npc_guild, npctype, guild in sources:
            if owner:
                owner = self._npc(owner)
                own = owner == culprit if culprit else owner in HERO
                return None if own else (owner, npc_guild, npctype)
            if guild not in PUBLIC_GUILDS:
                actor_guild = (
                    getattr(deed, "culprit_guild", deed.hero_guild) if culprit else deed.hero_guild
                )
                return None if guild == actor_guild else ("", guild, 0)
        return None

    def _on_message(self, msg: GameMessage) -> None:
        self.sides.on_message(msg)
        if isinstance(msg, HeroDeed):
            self.record(msg)
        elif isinstance(msg, Session):
            self.people.clear()
            self._noncrimes.clear()
            self._ticks = 0
        elif isinstance(msg, (Snapshot, NpcRoster, NpcViews)):
            self._ticks = msg.t

    def record(self, deed: HeroDeed) -> Fact | None:
        """Classify a raw bridge deed and keep one truth plus one fact per real witness."""
        if self.chronicle.branch is None:
            return None
        # Reconnect delivery or duplicate perceptions cannot turn one deed into two crimes. The
        # branch query also survives a save/load, unlike a process-wide set of event ids.
        if self.crime(deed.id) is not None:
            return None

        victim, owner = self._npc(deed.victim), ""
        community = None
        witnesses = list(dict.fromkeys(self._npc(npc) for npc in deed.witnesses if npc))
        item, count = deed.item.upper(), deed.count
        extra: dict[str, Any] = {}
        match deed.kind:
            case "take_item":
                if not item or count <= 0:
                    return None
                ownership = self._ownership(deed)
                if ownership is None:
                    return self._noncrime(deed.id)
                owner, guild, npctype = ownership
                if deed.owner:
                    idx = self._sync_index()
                    if idx is not None:
                        has_deaths = owner in idx.died_npcs
                        monster_death = owner in idx.died_monster_npcs
                        violence: set[str] | tuple[str, ...] = idx.violence_kinds_by_victim.get(owner, ())
                        exempt = (
                            deed.owner_npc_guild > 16
                            or monster_death
                            or (has_deaths and "murder" not in violence)
                            or (not violence and self.sides.fought_hero_group(owner, deed))
                        )
                    else:
                        deaths = [
                            fact for fact in self.chronicle.facts("died")
                            if self._npc(fact.get("npc", "")) == owner
                        ]
                        violence_set = {
                            fact.get("kind") for fact in self.facts()
                            if self._npc(fact.get("victim", "")) == owner
                            and not (fact.get("kind") == "murder" and fact.get("lawful_fight"))
                        }
                        exempt = (
                            deed.owner_npc_guild > 16
                            or any(fact.get("monster") is True for fact in deaths)
                            or (bool(deaths) and "murder" not in violence_set)
                            or (
                                not violence_set.intersection({"attack", "murder"})
                                and self.sides.fought_hero_group(owner, deed)
                            )
                        )
                    if exempt:
                        return self._noncrime(deed.id)
                victim = owner
                community = self.community(guild, npctype, npc=owner)
                kind = "theft"
            case "attack":
                if not victim:
                    return None
                betrayal = self.mercy and fresh_yield(self.chronicle, victim, self._ticks)
                if not betrayal and (
                    deed.victim_is_monster
                    or deed.victim_guild > 16
                    or deed.victim_in_fight
                    or deed.victim_enemy
                    or deed.victim_started_fight
                    or deed.victim_npctype == 2
                    or deed.victim_tough_guy
                    or deed.victim_guild in TOUGH_GUILDS
                ):
                    return self._noncrime(deed.id)
                community = self.community(deed.victim_guild, deed.victim_npctype, npc=victim)
                kind = "attack"
                if betrayal:
                    extra["yield_broken"] = True
            case "murder":
                if not victim:
                    return None
                # Older Gothic bridges omit the sheep flag or send both flags false for orcs.
                hello = getattr(self.link, "hello", None)
                game = getattr(hello, "game_id", "").strip().lower()
                gothic = not game or game in GOTHIC_GAME_IDS
                legacy_sheep = (
                    gothic and "victim_is_sheep" not in deed.model_fields_set and deed.victim_guild == 18
                )
                if deed.victim_is_sheep or legacy_sheep:
                    if deed.victim_tough_guy:  # bought/following sheep, including Betsy
                        return self._noncrime(deed.id)
                    kind = "sheep"
                    # Vanilla has no sheep -> npc owner. Its crime belongs to a witness's
                    # community. Keep an unwitnessed sheep's community unknown, without guessing
                    # a farmer from proximity or the sheep's waypoint.
                    community = next(
                        (
                            candidate
                            for npc in deed.witnesses_metadata
                            if self._npc(npc.npc) in witnesses
                            if (candidate := self.community(npc.guild, npc.npctype, npc=npc.npc)) is not None
                        ),
                        None,
                    )
                elif deed.victim_is_monster or (gothic and deed.victim_guild > 16):
                    return self._noncrime(deed.id)
                else:
                    kind = "murder"
                    community = self.community(deed.victim_guild, deed.victim_npctype, npc=victim)
                    if self.mercy and fresh_surrender(
                        self.chronicle, victim, deed.day * 1440 + deed.hour * 60 + deed.minute,
                    ):
                        extra["surrendered"] = True
                    elif (
                        deed.victim_enemy
                        or deed.victim_started_fight
                        or deed.victim_tough_guy
                        or deed.victim_guild in TOUGH_GUILDS
                    ):
                        extra["lawful_fight"] = True
                    if deed.victim_guild >= 0:
                        extra["victim_guild"] = deed.victim_guild
            case "pickpocket":
                outcome = pickpocket_outcome(
                    deed.inventory_before,
                    deed.inventory_after,
                    deed.picked_pocket_before,
                    deed.picked_pocket_after,
                    deed.caught,
                )
                if outcome is None or not victim:
                    return None
                kind, owner = "theft", victim
                community = self.community(deed.victim_guild, deed.victim_npctype, npc=victim)
                extra = {"method": "pickpocket", "outcome": outcome}
                gains = _inventory(deed.inventory_after) - _inventory(deed.inventory_before)
                if outcome == "success":
                    witnesses = []
                    item, count = next(iter(gains.items()))
                    if len(gains) > 1:
                        extra["items"] = [
                            {"item": symbol, "count": amount} for symbol, amount in gains.items()
                        ]
                else:
                    witnesses = list(dict.fromkeys([victim, *witnesses]))
                    item, count = "", 0
            case _:
                return None

        fact = {
            "fact": "crime",
            "id": deed.id,
            "kind": kind,
            "victim": victim,
            "owner": owner,
            "community": community,
            "item": item,
            "count": count,
            "place": deed.position.model_dump(),
            "waypoint": deed.waypoint,
            "day": deed.day,
            "hour": deed.hour,
            "minute": deed.minute,
            "witnesses": witnesses,
            **extra,
            **({"chest": deed.chest} if deed.chest else {}),
        }
        self._noncrimes.discard(deed.id)
        self.chronicle.record(fact)
        metadata = {self._npc(p.npc): p for p in deed.witnesses_metadata}
        if kind == "murder":
            # These facts must precede every crime_seen: listeners immediately change attitudes
            # and deliver news to the law when knowledge is recorded.
            for npc in witnesses:
                if why := self.sides.reason(npc, deed, surrendered=bool(extra.get("surrendered"))):
                    self.chronicle.record(
                        {"fact": "crime_side", "npc": npc, "crime": deed.id, "why": why}
                    )
        for npc in witnesses:
            person = metadata.get(npc)
            self.chronicle.record(
                {
                    "fact": "crime_seen", "npc": npc, "crime": deed.id,
                    **({"guild": person.guild, "npctype": person.npctype} if person else {}),
                }
            )
        return fact
