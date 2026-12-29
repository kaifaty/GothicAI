"""Community law, projected only from the current save branch's Chronicle.

The runtime supplies the game's clock and writes the resulting vanilla counters. This module owns no
world state: save/load replaces its evidence, including report deadlines, payments and event clocks.
"""

from __future__ import annotations

from collections import Counter
from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field
from typing import Any, Literal
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .crimes import Crimes
from .npc_cheat import betrayed, keeps
from .people_knowledge import rumor_subject
from .promise_breach import broken_promises, silence_facts
from .worldpack import DAY_MINUTES, LawRules, default_law_rules

_DEFAULT_RULES = default_law_rules()
REPORT_DELAYS = dict(_DEFAULT_RULES.report_delays)
LAW_COMMUNITIES = _DEFAULT_RULES.law_communities
COUNTER_KINDS = {"theft": "THEFT", "attack": "ATTACK", "murder": "MURDER", "sheep": "SHEEPKILLER"}
_GUARD_GUILDS = {
    community: set(spec.guard_guilds)
    for community, spec in _DEFAULT_RULES.communities.items()
    if spec.lawkeepers
}
_TIMED_FACTS = {"died", "forgiven", "silenced", "deal", "rumor", "testimony"}


def game_minutes(fact: Mapping[str, Any]) -> int | None:
    """A full clock only: a day alone cannot order a pardon against a two-hour deadline."""
    if isinstance(fact.get("at"), int):
        return int(fact["at"])
    if all(key in fact for key in ("day", "hour", "minute")):
        return int(fact["day"]) * DAY_MINUTES + int(fact["hour"]) * 60 + int(fact["minute"])
    return None


@dataclass(frozen=True)
class LawDelivery:
    community: str
    crime: Fact
    via: str
    due: int
    how: Literal["guard", "witness", "rumor"]
    status: Literal["pending", "known", "stopped", "absolved"]
    reason: str = ""


@dataclass
class _CrimeLawIndex:
    branch: str | None = None
    seq: int = 0
    projected_len: int = 0
    defeated_seen: set[tuple[Any, Any]] = field(default_factory=set)
    stamps: dict[int, int] = field(default_factory=dict)
    unstamped_timed: set[int] = field(default_factory=set)
    crimes_latest: dict[Any, Fact] = field(default_factory=dict)
    crimes_by_comm_id: dict[tuple[Any, Any], list[tuple[int, Fact]]] = field(default_factory=dict)
    crimes_by_comm: dict[Any, list[Fact]] = field(default_factory=dict)
    murders_by_comm_id: dict[tuple[Any, Any], list[tuple[int, Fact]]] = field(default_factory=dict)
    known_ids_by_comm: dict[Any, set[Any]] = field(default_factory=dict)
    known_pairs: set[tuple[Any, Any]] = field(default_factory=set)
    known_murders: list[tuple[int, Fact]] = field(default_factory=list)
    known_murders_dirty: bool = False
    absolved_by_comm: dict[Any, set[Any]] = field(default_factory=dict)
    absolved_all: set[Any] = field(default_factory=set)
    absolved_pairs: set[tuple[Any, Any]] = field(default_factory=set)
    route_facts: list[tuple[int, str, Fact, int | None]] = field(default_factory=list)
    first_seen_npc_by_crime: dict[Any, Any] = field(default_factory=dict)
    dead_npcs: set[str] = field(default_factory=set)
    died_by_npc: dict[str, list[tuple[int, int | None]]] = field(default_factory=dict)
    forgiven_by_crime_npc: dict[tuple[Any, str], list[tuple[int, int | None, str]]] = field(
        default_factory=dict
    )
    silences_by_npc_crime: dict[tuple[str, Any], list[tuple[int, int | None, Any, str]]] = field(
        default_factory=dict
    )
    settled_plain: set[tuple[str, Any]] = field(default_factory=set)
    settled_cover: set[tuple[str, Any]] = field(default_factory=set)
    evidence_meta_seen: dict[str, tuple[Any, Any]] = field(default_factory=dict)
    evidence_meta_rumor: dict[str, tuple[Any, Any]] = field(default_factory=dict)
    evidence_meta_testimony: dict[str, tuple[Any, Any]] = field(default_factory=dict)
    evidence_meta: dict[str, tuple[Any, Any]] = field(default_factory=dict)
    need_eval_seen: dict[str, int] = field(default_factory=dict)
    need_eval_rumor: dict[str, int] = field(default_factory=dict)
    need_eval_testimony: dict[str, int] = field(default_factory=dict)
    news_recipients: set[str] = field(default_factory=set)
    memory_recipients: set[str] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.projected_len = 0
        self.defeated_seen.clear()
        self.stamps.clear()
        self.unstamped_timed.clear()
        self.crimes_latest.clear()
        self.crimes_by_comm_id.clear()
        self.crimes_by_comm.clear()
        self.murders_by_comm_id.clear()
        self.known_ids_by_comm.clear()
        self.known_pairs.clear()
        self.known_murders.clear()
        self.known_murders_dirty = False
        self.absolved_by_comm.clear()
        self.absolved_all.clear()
        self.absolved_pairs.clear()
        self.route_facts.clear()
        self.first_seen_npc_by_crime.clear()
        self.dead_npcs.clear()
        self.died_by_npc.clear()
        self.forgiven_by_crime_npc.clear()
        self.silences_by_npc_crime.clear()
        self.settled_plain.clear()
        self.settled_cover.clear()
        self.evidence_meta_seen.clear()
        self.evidence_meta_rumor.clear()
        self.evidence_meta_testimony.clear()
        self.evidence_meta.clear()
        self.need_eval_seen.clear()
        self.need_eval_rumor.clear()
        self.need_eval_testimony.clear()
        self.news_recipients.clear()
        self.memory_recipients.clear()

    def law_known_murders(self) -> list[tuple[int, Fact]]:
        if self.known_murders_dirty:
            self.known_murders.sort(key=lambda item: item[0])
            self.known_murders_dirty = False
        return self.known_murders

    def _record_evidence_people(self, kind: str, fact: Fact) -> None:
        npc = str(fact.get("to") or fact.get("npc") or "").upper()
        if not npc:
            return
        if "guild" in fact and "npctype" in fact:
            meta = (fact["guild"], fact["npctype"])
            if kind == "crime_seen":
                self.evidence_meta_seen[npc] = meta
                if npc not in self.evidence_meta_rumor and npc not in self.evidence_meta_testimony:
                    self.evidence_meta[npc] = meta
            elif kind == "rumor":
                self.evidence_meta_rumor[npc] = meta
                if npc not in self.evidence_meta_testimony:
                    self.evidence_meta[npc] = meta
            else:
                self.evidence_meta_testimony[npc] = meta
                self.evidence_meta[npc] = meta
            return
        if kind == "crime_seen":
            self.need_eval_seen[npc] = self.need_eval_seen.get(npc, 0) + 1
        elif kind == "rumor":
            self.need_eval_rumor[npc] = self.need_eval_rumor.get(npc, 0) + 1
        else:
            self.need_eval_testimony[npc] = self.need_eval_testimony.get(npc, 0) + 1

    def ingest(self, fact: Fact) -> bool:
        """Ingest one fact at the next projected 0-based ordinal; return False on superseded defeated."""
        kind = fact.get("fact")
        if kind == "defeated":
            key = (fact.get("npc"), fact.get("day"))
            if key in self.defeated_seen:
                return False
            self.defeated_seen.add(key)
        index = self.projected_len
        self.projected_len = index + 1
        if kind == "crime_law_time":
            if "event" in fact and "at" in fact:
                event = int(fact["event"])
                self.stamps[event] = int(fact["at"])
                self.unstamped_timed.discard(event)
            return True
        own_at = game_minutes(fact)
        is_player_rumor = kind == "rumor" and rumor_subject(fact) == "PLAYER"
        if kind in _TIMED_FACTS and (kind != "rumor" or is_player_rumor):
            if own_at is None and index not in self.stamps:
                self.unstamped_timed.add(index)
        if kind == "crime":
            cid = fact["id"]
            comm = fact.get("community")
            self.crimes_latest[cid] = fact
            self.crimes_by_comm_id.setdefault((comm, cid), []).append((index, fact))
            self.crimes_by_comm.setdefault(comm, []).append(fact)
            if fact.get("kind") == "murder":
                self.murders_by_comm_id.setdefault((comm, cid), []).append((index, fact))
                if (comm, cid) in self.known_pairs:
                    self.known_murders.append((index, fact))
        elif kind == "crime_known":
            comm = fact.get("community")
            cid = fact.get("crime")
            pair = (comm, cid)
            if pair not in self.known_pairs:
                self.known_pairs.add(pair)
                self.known_ids_by_comm.setdefault(comm, set()).add(cid)
                if murders := self.murders_by_comm_id.get(pair):
                    self.known_murders.extend(murders)
                    self.known_murders_dirty = True
        elif kind == "absolved":
            comm = fact.get("community")
            comm_set = self.absolved_by_comm.setdefault(comm, set())
            for cid in fact.get("crimes", ()):
                comm_set.add(cid)
                self.absolved_all.add(cid)
                self.absolved_pairs.add((comm, cid))
        elif kind == "crime_seen":
            self.route_facts.append((index, "crime_seen", fact, own_at))
            cid = fact.get("crime")
            seen_npc = fact.get("npc")
            if cid is not None and seen_npc and cid not in self.first_seen_npc_by_crime:
                self.first_seen_npc_by_crime[cid] = seen_npc
            self._record_evidence_people("crime_seen", fact)
            if news_raw := (fact.get("to") or fact.get("npc")):
                self.news_recipients.add(str(news_raw))
            if mem_raw := (fact.get("npc") or fact.get("to")):
                self.memory_recipients.add(str(mem_raw).upper())
        elif is_player_rumor:
            if news_raw := (fact.get("to") or fact.get("npc")):
                self.news_recipients.add(str(news_raw))
            if fact.get("crime"):
                self.route_facts.append((index, "rumor", fact, own_at))
                self._record_evidence_people("rumor", fact)
                if mem_raw := (fact.get("npc") or fact.get("to")):
                    self.memory_recipients.add(str(mem_raw).upper())
        elif kind == "testimony":
            self.route_facts.append((index, "testimony", fact, own_at))
            self._record_evidence_people("testimony", fact)
            if news_raw := (fact.get("to") or fact.get("npc")):
                self.news_recipients.add(str(news_raw))
            if mem_raw := (fact.get("npc") or fact.get("to")):
                self.memory_recipients.add(str(mem_raw).upper())
        elif kind == "died":
            npc_upper = str(fact.get("npc", "")).upper()
            self.dead_npcs.add(npc_upper)
            self.died_by_npc.setdefault(npc_upper, []).append((index, own_at))
        elif kind == "forgiven":
            npc_upper = str(fact.get("npc", "")).upper()
            cid = fact.get("crime")
            if cid is not None:
                reason = "repaid" if fact.get("paid") else "forgiven"
                self.forgiven_by_crime_npc.setdefault((cid, npc_upper), []).append(
                    (index, own_at, reason)
                )
                if fact.get("cover"):
                    self.settled_cover.add((npc_upper, cid))
                else:
                    self.settled_plain.add((npc_upper, cid))
        elif kind == "silenced":
            npc_upper = str(fact.get("npc", "")).upper()
            cid = fact.get("crime")
            if cid is not None:
                deal = fact.get("deal", "")
                is_cover = bool(fact.get("cover"))
                how = "cover" if is_cover else "silence"
                self.silences_by_npc_crime.setdefault((npc_upper, cid), []).append(
                    (index, own_at, deal, how)
                )
                if is_cover:
                    self.settled_cover.add((npc_upper, cid))
                else:
                    self.settled_plain.add((npc_upper, cid))
        elif kind == "deal":
            npc_upper = str(fact.get("npc", "")).upper()
            deal = str(fact.get("deal", ""))
            for s_key in fact.get("silence", ()):
                if isinstance(s_key, str) and s_key.startswith("crime:"):
                    self.silences_by_npc_crime.setdefault(
                        (npc_upper, s_key.removeprefix("crime:")), []
                    ).append((index, own_at, deal, "silence"))
            promise = fact.get("cover")
            if isinstance(promise, dict) and promise.get("crime"):
                self.silences_by_npc_crime.setdefault(
                    (npc_upper, promise["crime"]), []
                ).append((index, own_at, deal, "cover"))
        return True


_LAW_INDEX: WeakKeyDictionary[Chronicle, _CrimeLawIndex] = WeakKeyDictionary()


def crime_law_index(chronicle: Any) -> _CrimeLawIndex | None:
    """Return the synced incremental law/meet/memory projection, or None for non-Chronicle stubs."""
    if not isinstance(chronicle, Chronicle) or "facts" in chronicle.__dict__:
        return None
    idx = _LAW_INDEX.get(chronicle)
    if idx is None:
        idx = _CrimeLawIndex()
        _LAW_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    for _, fact in entries:
        if not idx.ingest(fact):
            # A later defeated snapshot dropped an earlier (npc, day) row and shifted 0-based
            # ordinals in chronicle.facts(). Rebuild once from the projected view to preserve
            # exact crime_law_time event-index parity.
            idx.reset(branch)
            for _, proj_fact in chronicle.entries():
                idx.ingest(proj_fact)
            break
    idx.seq = head
    return idx


class CrimeLaw:
    def __init__(self, crimes: Crimes, *, rules: LawRules | None = None) -> None:
        self.crimes = crimes
        self.chronicle = crimes.chronicle
        self.rules = rules or crimes.law_rules
        self._branch: str | None = None
        self._now: int | None = None

    @property
    def now(self) -> int | None:
        return self._now if self._branch == self.chronicle.branch else None

    def community_of(self, npc: str, metadata: Mapping[str, Any] | None = None) -> str | None:
        npc = npc.upper()
        for community in self.rules.law_communities:
            if npc in self.rules.communities[community].lawkeepers:
                return community
        person = {**self.crimes.people.get(npc, {}), **(metadata or {})}
        guild = int(person.get("guild", -1))
        if guild in self.rules.ambiguous_guilds() and "npctype" not in person:
            return None  # city and OldCamp cannot be distinguished from guild alone
        return self.crimes.community(guild, int(person.get("npctype", 0)), npc=npc)

    def is_guard(self, npc: str, community: str | None, metadata: Mapping[str, Any] | None = None) -> bool:
        if community not in self.rules.law_communities:
            return False
        npc = npc.upper()
        if npc in self.rules.communities[community].lawkeepers:
            return True
        person = {**self.crimes.people.get(npc, {}), **(metadata or {})}
        return (
            int(person.get("guild", -1)) in self.rules.guard_guilds(community)
            and self.community_of(npc, person) == community
        )

    def known(self, community: str) -> list[Fact]:
        if (idx := crime_law_index(self.chronicle)) is not None:
            ids = idx.known_ids_by_comm.get(community)
            if not ids:
                return []
            matched = [
                entry for cid in ids for entry in idx.crimes_by_comm_id.get((community, cid), ())
            ]
            matched.sort(key=lambda item: item[0])
            return [fact for _, fact in matched]
        ids = {f.get("crime") for f in self.chronicle.facts("crime_known") if f.get("community") == community}
        return [f for f in self.crimes.facts() if f.get("community") == community and f.get("id") in ids]

    def _absolved(self, community: str) -> set[str]:
        if (idx := crime_law_index(self.chronicle)) is not None:
            return set(idx.absolved_by_comm.get(community, ()))
        return {
            crime
            for f in self.chronicle.facts("absolved")
            if f.get("community") == community
            for crime in f.get("crimes", [])
        }

    def unpaid(self, community: str) -> list[Fact]:
        if (idx := crime_law_index(self.chronicle)) is not None:
            ids = idx.known_ids_by_comm.get(community)
            if not ids:
                return []
            paid = idx.absolved_by_comm.get(community)
            unpaid_ids = ids - paid if paid else ids
            if not unpaid_ids:
                return []
            matched = [
                entry for cid in unpaid_ids for entry in idx.crimes_by_comm_id.get((community, cid), ())
            ]
            matched.sort(key=lambda item: item[0])
            return [fact for _, fact in matched]
        paid = self._absolved(community)
        return [f for f in self.known(community) if f["id"] not in paid]

    def counters(self, community: str) -> dict[str, int]:
        counts = Counter(f.get("kind") for f in self.unpaid(community))
        return {counter: counts[kind] for kind, counter in COUNTER_KINDS.items()}

    def debt(self, community: str) -> int:
        unpaid = self.unpaid(community)
        counts = Counter(f.get("kind") for f in unpaid)
        counters = {counter: counts[kind] for kind, counter in COUNTER_KINDS.items()}
        surrendered = sum(bool(f.get("surrendered")) for f in unpaid)
        return self.rules.fines.compute(counters, surrendered=surrendered)

    def inform(self, crime: str, *, via: str, how: str, at: int) -> Fact | None:
        """The common arrival path: delayed reports and an on-scene call teach law once."""
        deed = self.crimes.crime(crime)
        if deed is None or (community := deed.get("community")) not in self.rules.law_communities:
            return None
        if self.crimes.side(via, crime) is not None:
            return None
        if (idx := crime_law_index(self.chronicle)) is not None:
            if (community, crime) in idx.known_pairs and (community, crime) in idx.crimes_by_comm_id:
                return None
        elif any(f.get("id") == crime for f in self.known(community)):
            return None
        fact: Fact = {
            "fact": "crime_known", "community": community, "crime": crime,
            "how": how, "via": via.upper(), "at": at,
        }
        self.chronicle.record(fact)
        for promise in broken_promises(
            self.chronicle, via, crime=crime, cover=self.crimes.cover, at=at,
        ):
            betrayed(self.chronicle, via, str(promise.get("deal", "")), "reported", community)
        return fact

    def called(
        self, crime: str, via: str, guards: Iterable[str], *, at: int | None = None
    ) -> list[Fact]:
        """Teach guards who heard the witness and deliver that call to their community law."""
        deed = self.crimes.crime(crime)
        if deed is None or deed.get("community") not in self.rules.law_communities:
            return []
        if self.crimes.side(via, crime) is not None:
            return []
        when = at if at is not None else self.now
        if when is None:
            when = game_minutes(deed)
        if when is None:
            return []
        via = via.upper()
        listeners = sorted({
            npc.upper() for npc in guards if self.crimes.side(npc, crime) is None
        })
        if (idx := crime_law_index(self.chronicle)) is not None:
            source = idx.first_seen_npc_by_crime.get(crime, via)
        else:
            source = next(
                (f["npc"] for f in self.chronicle.facts("crime_seen")
                 if f.get("crime") == crime and f.get("npc")),
                via,
            )
        out = []
        for npc in listeners:
            if not self.is_guard(npc, deed["community"]):
                continue
            if not any(k.crime["id"] == crime and k.degree != "suspects" for k in self.crimes.known(npc)):
                fact: Fact = {
                    "fact": "rumor", "crime": crime, "from": via, "to": npc,
                    "hops": 1, "at": when, "how": "called",
                    "quest": f"crime:{crime}", "kind": deed["kind"], "about": source,
                    "about_name": self.crimes.names(source), "title": self.crimes.describe(deed),
                    "day": when // DAY_MINUTES,
                }
                self.chronicle.record(fact)
                out.append(fact)
        if any(self.is_guard(npc, deed["community"]) for npc in listeners):
            if arrival := self.inform(crime, via=via, how="called", at=when):
                out.append(arrival)
        return out

    def _times(self, facts: list[Fact]) -> dict[int, int]:
        stamps = {
            int(f["event"]): int(f["at"])
            for f in facts
            if f.get("fact") == "crime_law_time" and "event" in f and "at" in f
        }
        return {
            index: at
            for index, fact in enumerate(facts)
            if (at := game_minutes(fact)) is not None or (at := stamps.get(index)) is not None
        }

    def tick(self, now: int) -> list[Fact]:
        """Advance reports using this branch's game minutes, preserving missing event clocks once.

        Event ordinals are stable when Chronicle copies a branch at a saved head. They identify the
        original fact without mutating shared facts or relying on process-local evidence after a load.
        """
        self._branch, self._now = self.chronicle.branch, now
        if (idx := crime_law_index(self.chronicle)) is not None:
            if idx.unstamped_timed:
                for index in sorted(idx.unstamped_timed):
                    self.chronicle.record({"fact": "crime_law_time", "event": index, "at": now})
                idx = crime_law_index(self.chronicle)
            if idx is not None:
                out = []
                known = set(idx.known_pairs)
                # The earliest surviving route wins, including when a clock jump crosses several deadlines.
                for report in sorted(self._deliveries_from_index(idx), key=lambda d: d.due):
                    key = (report.community, report.crime["id"])
                    if report.status != "pending" or report.due > now or key in known:
                        continue
                    if fact := self.inform(
                        report.crime["id"], via=report.via, how=report.how, at=report.due
                    ):
                        known.add(key)
                        out.append(fact)
                return out
        facts = self.chronicle.facts()
        times = self._times(facts)
        for index, fact in enumerate(facts):
            if fact.get("fact") == "rumor" and rumor_subject(fact) != "PLAYER":
                continue
            if fact.get("fact") in _TIMED_FACTS and index not in times:
                self.chronicle.record({"fact": "crime_law_time", "event": index, "at": now})
        out = []
        known = {(f.get("community"), f.get("crime")) for f in self.chronicle.facts("crime_known")}
        # The earliest surviving route wins, including when a clock jump crosses several deadlines.
        for report in sorted(self.deliveries(), key=lambda d: d.due):
            key = (report.community, report.crime["id"])
            if report.status != "pending" or report.due > now or key in known:
                continue
            if fact := self.inform(
                report.crime["id"], via=report.via, how=report.how, at=report.due
            ):
                known.add(key)
                out.append(fact)
        return out

    def _deliveries_from_index(self, idx: _CrimeLawIndex) -> list[LawDelivery]:
        stamps = idx.stamps
        crimes = idx.crimes_latest
        known = idx.known_pairs
        law_communities = self.rules.law_communities
        paid = idx.absolved_by_comm
        reports: list[LawDelivery] = []
        routes: set[tuple[str, str, str, int]] = set()
        for index, kind, fact, own_at in idx.route_facts:
            entries: list[tuple[str, str]] = []
            if kind == "crime_seen":
                entries.append((fact.get("crime", ""), fact.get("npc", "")))
            elif kind == "rumor":
                entries.append((fact["crime"], fact.get("to", "")))
            elif kind == "testimony":
                entries += [(crime, fact.get("npc", "")) for crime in self.crimes.testimony_crimes(fact)]
            for crime_id, npc in entries:
                crime = crimes.get(crime_id)
                if crime is None or (community := crime.get("community")) not in law_communities:
                    continue
                npc = npc.upper()
                if self.crimes.side(npc, crime_id) is not None:
                    continue
                guard = self.is_guard(npc, community, fact)
                if kind == "crime_seen":
                    if not guard and self.community_of(npc, fact) != community:
                        continue
                    at = game_minutes(crime)
                    if at is None:
                        continue
                    how: Literal["guard", "witness", "rumor"] = "guard" if guard else "witness"
                    due = at if guard else at + self.rules.report_delays[crime["kind"]]
                else:
                    at = own_at if own_at is not None else stamps.get(index)
                    if not guard or at is None:
                        continue
                    how, due = "rumor", at
                key = (community, crime_id, npc, due)
                if key in routes:
                    continue
                routes.add(key)
                status: Literal["pending", "known", "stopped", "absolved"] = "pending"
                reason = ""
                if crime_id in paid.get(community, ()):
                    status, reason = "absolved", "absolved"
                elif (community, crime_id) in known:
                    status = "known"
                elif reason := self._blocker_from_index(idx, crime, npc, due):
                    status = "stopped"
                reports.append(LawDelivery(community, crime, npc, due, how, status, reason))
        return reports

    def _blocker_from_index(self, idx: _CrimeLawIndex, crime: Fact, via: str, due: int) -> str:
        candidates: list[tuple[int, int, str]] = []
        stamps = idx.stamps
        crime_id = crime["id"]
        for index, own_at in idx.died_by_npc.get(via, ()):
            at = own_at if own_at is not None else stamps.get(index)
            if at is not None and at < due:
                candidates.append((at, index, "died"))
        cover = self.crimes.cover
        for index, own_at, deal, how in idx.silences_by_npc_crime.get((via, crime_id), ()):
            at = own_at if own_at is not None else stamps.get(index)
            if at is None or at >= due:
                continue
            if (cover or how != "cover") and keeps(self.chronicle, deal, how):
                candidates.append((at, index, "silenced"))
        victim = crime.get("victim") or crime.get("owner")
        if victim is not None:
            for index, own_at, reason in idx.forgiven_by_crime_npc.get((crime_id, victim), ()):
                at = own_at if own_at is not None else stamps.get(index)
                if at is not None and at < due:
                    candidates.append((at, index, reason))
        return min(candidates)[2] if candidates else ""

    def deliveries(self) -> list[LawDelivery]:
        if (idx := crime_law_index(self.chronicle)) is not None:
            return self._deliveries_from_index(idx)
        facts = self.chronicle.facts()
        times = self._times(facts)
        crimes = {f["id"]: f for f in facts if f.get("fact") == "crime"}
        known = {(f.get("community"), f.get("crime")) for f in facts if f.get("fact") == "crime_known"}
        law_communities = self.rules.law_communities
        paid = {community: self._absolved(community) for community in law_communities}
        reports: list[LawDelivery] = []
        routes: set[tuple[str, str, str, int]] = set()
        for index, fact in enumerate(facts):
            if fact.get("fact") == "rumor" and rumor_subject(fact) != "PLAYER":
                continue
            entries: list[tuple[str, str]] = []
            kind = fact.get("fact")
            if kind == "crime_seen":
                entries.append((fact.get("crime", ""), fact.get("npc", "")))
            elif kind == "rumor" and fact.get("crime"):
                entries.append((fact["crime"], fact.get("to", "")))
            elif kind == "testimony":
                entries += [(crime, fact.get("npc", "")) for crime in self.crimes.testimony_crimes(fact)]
            for crime_id, npc in entries:
                crime = crimes.get(crime_id)
                if crime is None or (community := crime.get("community")) not in law_communities:
                    continue
                npc = npc.upper()
                if self.crimes.side(npc, crime_id) is not None:
                    continue
                guard = self.is_guard(npc, community, fact)
                if kind == "crime_seen":
                    if not guard and self.community_of(npc, fact) != community:
                        continue
                    at = game_minutes(crime)
                    if at is None:
                        continue
                    how: Literal["guard", "witness", "rumor"] = "guard" if guard else "witness"
                    due = at if guard else at + self.rules.report_delays[crime["kind"]]
                else:
                    if not guard or index not in times:
                        continue
                    how, due = "rumor", times[index]
                key = (community, crime_id, npc, due)
                if key in routes:
                    continue
                routes.add(key)
                status: Literal["pending", "known", "stopped", "absolved"] = "pending"
                reason = ""
                if crime_id in paid[community]:
                    status, reason = "absolved", "absolved"
                elif (community, crime_id) in known:
                    status = "known"
                elif reason := self._blocker(crime, npc, due, facts, times):
                    status = "stopped"
                reports.append(LawDelivery(community, crime, npc, due, how, status, reason))
        return reports

    def _blocker(self, crime: Fact, via: str, due: int, facts: list[Fact], times: dict[int, int]) -> str:
        candidates = []
        victim = crime.get("victim") or crime.get("owner")
        for index, fact in enumerate(facts):
            at = times.get(index)
            if at is None or at >= due:
                continue
            kind, npc = fact.get("fact"), fact.get("npc", "").upper()
            if kind == "died" and npc == via:
                candidates.append((at, index, "died"))
            elif npc == via and any(
                promise.get("crime") == crime["id"]
                for promise in silence_facts(self.chronicle, fact, cover=self.crimes.cover)
            ):
                candidates.append((at, index, "silenced"))
            elif fact.get("crime") == crime["id"] and kind == "forgiven" and npc == victim:
                candidates.append((at, index, "repaid" if fact.get("paid") else "forgiven"))
        return min(candidates)[2] if candidates else ""

    def absolve(
        self,
        community: str | None,
        *,
        crimes: Iterable[str] | None = None,
        how: str = "paid",
    ) -> list[Fact]:
        """Pay known cases, or grant LOC_ALL absolution to every extant case, including pending ones."""
        selected = set(crimes) if crimes is not None else None
        out = []
        law_communities = self.rules.law_communities
        for target in law_communities if community is None else (community,):
            if target not in law_communities:
                continue
            if (idx := crime_law_index(self.chronicle)) is not None:
                candidates = (
                    idx.crimes_by_comm.get(target, ())
                    if community is None or selected is not None
                    else self.unpaid(target)
                )
                paid = idx.absolved_by_comm.get(target, ())
            else:
                candidates = (
                    self.crimes.facts() if community is None or selected is not None else self.unpaid(target)
                )
                paid = self._absolved(target)
            ids = [
                f["id"]
                for f in candidates
                if f.get("community") == target
                and f["id"] not in paid
                and (selected is None or f["id"] in selected)
            ]
            if not ids:
                continue
            fact: Fact = {"fact": "absolved", "community": target, "crimes": ids, "how": how}
            if self.now is not None:
                fact["at"] = self.now
            self.chronicle.record(fact)
            out.append(fact)
        return out

    def summary(self) -> str:
        lines = []
        reports = self.deliveries()
        reasons = {
            "died": "свидетель мёртв",
            "silenced": "свидетель обещал молчать",
            "forgiven": "пострадавший простил",
            "repaid": "пострадавшему возместили",
        }
        for community in self.rules.law_communities:
            known = self.known(community)
            routes = [r for r in reports if r.community == community and r.status in {"pending", "stopped"}]
            if not known and not routes:
                continue
            unpaid = {f["id"] for f in self.unpaid(community)}
            lines.append(
                f"Закон: {self.rules.communities[community].name}; долг {self.debt(community)} золотых."
            )
            for crime in known:
                settled = "; оплачено" if crime["id"] not in unpaid else ""
                lines.append(f"  знает {crime['id']}: {self.crimes.describe(crime)}{settled}")
            for report in routes:
                if report.status == "stopped":
                    text = "остановлено: " + reasons.get(report.reason, report.reason)
                else:
                    text = (
                        f"в пути до дня {report.due // DAY_MINUTES}, "
                        f"{report.due % DAY_MINUTES // 60:02}:{report.due % 60:02}"
                    )
                lines.append(f"  {report.crime['id']} через {self.crimes.names(report.via)}: {text}")
        return "\n".join(lines) if lines else "Закон общин: известных дел и вестей в пути нет."
