"""Community news and guard encounters for NPC cases, isolated from the hero's law.

Reports and completed interventions are projections of Chronicle's current save branch. Near the
hero the existing nonlethal body action owns the result; distant meetings use NpcWill's shared rule.
"""

from __future__ import annotations

import asyncio
import logging
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .crime_law import game_minutes
from .game import GameError, GameLink
from .npc_crimes import NpcCrimes
from .protocol import GameMessage, Loading, NpcIdle, NpcRoster, NpcViews, Session
from .worldpack import LawRules, default_law_rules

if TYPE_CHECKING:
    from .npc_will import NpcWill

log = logging.getLogger(__name__)


def _is_hashable(value: Any) -> bool:
    if isinstance(value, (str, int, float, bool)) or value is None:
        return True
    try:
        hash(value)
    except TypeError:
        return False
    return True


def _safe_game_minutes(fact: Fact) -> int | None:
    try:
        return game_minutes(fact)
    except (TypeError, ValueError):
        return None


@dataclass
class _NpcLawIndex:
    branch: str | None = None
    seq: int = 0
    crimes_latest: dict[Any, Fact] = field(default_factory=dict)
    crimes_by_comm_id: dict[tuple[Any, Any], list[tuple[int, Fact]]] = field(default_factory=dict)
    known_ids_by_comm: dict[Any, set[Any]] = field(default_factory=dict)
    known_comms_by_crime: dict[Any, set[Any]] = field(default_factory=dict)
    known_pairs: set[tuple[Any, Any]] = field(default_factory=set)
    settled_crimes: set[Any] = field(default_factory=set)
    unsettled_known_by_comm: dict[Any, set[Any]] = field(default_factory=dict)
    seen_witnesses: set[str] = field(default_factory=set)
    seen_entries_by_crime: dict[Any, list[tuple[int, Fact]]] = field(default_factory=dict)
    pending_seen_crimes: dict[Any, None] = field(default_factory=dict)
    earliest_death_by_npc: dict[str, int] = field(default_factory=dict)
    guard_fight_by_crime: dict[Any, Fact] = field(default_factory=dict)
    guard_fight_by_crime_act: dict[tuple[Any, Any], Fact] = field(default_factory=dict)
    defense_by_key: dict[tuple[Any, Any, Any], Fact] = field(default_factory=dict)
    restituted_crimes: set[Any] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.crimes_latest.clear()
        self.crimes_by_comm_id.clear()
        self.known_ids_by_comm.clear()
        self.known_comms_by_crime.clear()
        self.known_pairs.clear()
        self.settled_crimes.clear()
        self.unsettled_known_by_comm.clear()
        self.seen_witnesses.clear()
        self.seen_entries_by_crime.clear()
        self.pending_seen_crimes.clear()
        self.earliest_death_by_npc.clear()
        self.guard_fight_by_crime.clear()
        self.guard_fight_by_crime_act.clear()
        self.defense_by_key.clear()
        self.restituted_crimes.clear()

    def ingest(self, seq: int, fact: Fact) -> None:
        kind = fact.get("fact")
        if kind == "npc_crime":
            cid = fact.get("id")
            comm = fact.get("community")
            if cid is None or not (_is_hashable(cid) and _is_hashable(comm)):
                return
            self.crimes_latest[cid] = fact
            self.crimes_by_comm_id.setdefault((comm, cid), []).append((seq, fact))
            if cid in self.seen_entries_by_crime:
                if (comm, cid) in self.known_pairs:
                    self.pending_seen_crimes.pop(cid, None)
                else:
                    self.pending_seen_crimes[cid] = None
        elif kind == "npc_crime_known":
            comm, cid = fact.get("community"), fact.get("crime")
            if not (_is_hashable(comm) and _is_hashable(cid)):
                return
            pair = (comm, cid)
            if pair not in self.known_pairs:
                self.known_pairs.add(pair)
                self.known_ids_by_comm.setdefault(comm, set()).add(cid)
                self.known_comms_by_crime.setdefault(cid, set()).add(comm)
                if cid not in self.settled_crimes:
                    self.unsettled_known_by_comm.setdefault(comm, set()).add(cid)
            latest = self.crimes_latest.get(cid)
            if latest is not None and latest.get("community") == comm and pair in self.crimes_by_comm_id:
                self.pending_seen_crimes.pop(cid, None)
        elif kind == "npc_crime_settled":
            cid = fact.get("crime")
            if not _is_hashable(cid):
                return
            self.settled_crimes.add(cid)
            for comm in self.known_comms_by_crime.get(cid, ()):
                if (unsettled := self.unsettled_known_by_comm.get(comm)) is not None:
                    unsettled.discard(cid)
        elif kind == "npc_crime_seen":
            raw_npc = fact.get("npc")
            if isinstance(raw_npc, str):
                npc_upper = raw_npc.upper()
            elif raw_npc:
                npc_upper = str(raw_npc).upper()
            else:
                npc_upper = ""
            if npc_upper:
                self.seen_witnesses.add(npc_upper)
            cid = fact.get("crime")
            if not _is_hashable(cid):
                return
            self.seen_entries_by_crime.setdefault(cid, []).append((seq, fact))
            latest = self.crimes_latest.get(cid)
            if latest is None:
                self.pending_seen_crimes[cid] = None
            else:
                pair = (latest.get("community"), cid)
                if pair not in self.known_pairs or pair not in self.crimes_by_comm_id:
                    self.pending_seen_crimes[cid] = None
        elif kind == "died":
            raw_npc = fact.get("npc")
            if not isinstance(raw_npc, str):
                return
            dead_at = _safe_game_minutes(fact)
            if dead_at is None:
                return
            npc_upper = raw_npc.upper()
            prev = self.earliest_death_by_npc.get(npc_upper)
            if prev is None or dead_at < prev:
                self.earliest_death_by_npc[npc_upper] = dead_at
        elif kind == "npc_crime_reaction":
            if fact.get("reaction") == "fight" and fact.get("role") in ("guard", "law"):
                cid = fact.get("crime")
                if _is_hashable(cid):
                    self.guard_fight_by_crime[cid] = fact
                    act = fact.get("act")
                    if _is_hashable(act):
                        self.guard_fight_by_crime_act[(cid, act)] = fact
        elif kind == "npc_crime_defense":
            cid, act, fighter = fact.get("crime"), fact.get("act"), fact.get("fighter")
            if _is_hashable(cid) and _is_hashable(act) and _is_hashable(fighter):
                self.defense_by_key[(cid, act, fighter)] = fact
        elif kind == "npc_crime_restitution":
            cid = fact.get("crime")
            if _is_hashable(cid):
                self.restituted_crimes.add(cid)


_NPC_LAW_INDEX: WeakKeyDictionary[Chronicle, _NpcLawIndex] = WeakKeyDictionary()


def _npc_law_index(chronicle: Any) -> _NpcLawIndex | None:
    if not isinstance(chronicle, Chronicle) or "facts" in chronicle.__dict__:
        return None
    idx = _NPC_LAW_INDEX.get(chronicle)
    if idx is None:
        idx = _NpcLawIndex()
        _NPC_LAW_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    branch, head, entries = chronicle.entries_since(idx.seq)
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0)
        idx.branch = branch
    try:
        for seq, fact in entries:
            idx.ingest(seq, fact)
        idx.seq = head
    except Exception:
        idx.reset(None)
        raise
    return idx


class NpcCrimeLaw:
    def __init__(
        self, link: GameLink, chronicle: Chronicle, npc_crimes: NpcCrimes, *, will: NpcWill,
    ) -> None:
        self.link, self.chronicle, self.npc_crimes, self.will = link, chronicle, npc_crimes, will
        self._generation = 0
        self._pending: dict[str, tuple[str, str]] = {}
        self._tasks: set[asyncio.Task[Any]] = set()
        self._scheduled: asyncio.Task[Any] | None = None
        link.listeners.append(self._on_message)
        chronicle.on_fact.append(self._on_fact)

    @property
    def _rules(self) -> LawRules:
        if self.npc_crimes.law is not None:
            return self.npc_crimes.law.rules
        if self.npc_crimes.crimes is not None:
            return self.npc_crimes.crimes.law_rules
        return default_law_rules()

    @property
    def enabled(self) -> bool:
        return self.npc_crimes.enabled

    async def close(self) -> None:
        if self._on_message in self.link.listeners:
            self.link.listeners.remove(self._on_message)
        if self._on_fact in self.chronicle.on_fact:
            self.chronicle.on_fact.remove(self._on_fact)
        for task in tuple(self._tasks):
            task.cancel()
        if self._tasks:
            await asyncio.gather(*tuple(self._tasks), return_exceptions=True)

    def known(self, community: str) -> list[Fact]:
        if (
            (idx := _npc_law_index(self.chronicle)) is not None
            and "facts" not in self.npc_crimes.__dict__
        ):
            ids = idx.known_ids_by_comm.get(community)
            if not ids:
                return []
            matched = [
                entry for cid in ids for entry in idx.crimes_by_comm_id.get((community, cid), ())
            ]
            matched.sort(key=lambda item: item[0])
            return [fact for _, fact in matched]
        ids = {
            fact.get("crime") for fact in self.chronicle.facts("npc_crime_known")
            if fact.get("community") == community
        }
        return [crime for crime in self.npc_crimes.facts()
                if crime.get("community") == community and crime.get("id") in ids]

    def inform(self, crime: Fact, *, via: str, at: int) -> Fact | None:
        community = crime.get("community")
        if not self.enabled or community not in self._rules.law_communities:
            return None
        if (
            (idx := _npc_law_index(self.chronicle)) is not None
            and "facts" not in self.npc_crimes.__dict__
            and "known" not in self.__dict__
        ):
            pair = (community, crime["id"])
            if pair in idx.known_pairs and pair in idx.crimes_by_comm_id:
                return None
        elif any(f.get("id") == crime["id"] for f in self.known(community)):
            return None
        fact: Fact = {
            "fact": "npc_crime_known", "crime": crime["id"], "community": community,
            "via": via.upper(), "at": at,
        }
        self.chronicle.record(fact)
        return fact

    def deliver(self, now: int) -> list[Fact]:
        """A guard reports immediately; an ordinary witness needs the hero law's same delay.

        Only direct witnesses from the victim's community can report. Neither hero crime facts nor
        rumors addressed to the hero can turn into an NPC case (or the other way round).
        """
        law = self.npc_crimes.law
        if not self.enabled or law is None:
            return []
        rules = self._rules
        law_communities = rules.law_communities
        delays = rules.report_delays
        if (
            (idx := _npc_law_index(self.chronicle)) is not None
            and "facts" not in self.npc_crimes.__dict__
            and "known" not in self.__dict__
        ):
            if not idx.pending_seen_crimes:
                return []
            crimes = idx.crimes_latest
            earliest_death = idx.earliest_death_by_npc
            routes: list[tuple[int, str, int, Fact]] = []
            for cid in tuple(idx.pending_seen_crimes):
                crime = crimes.get(cid)
                if crime is None or (community := crime.get("community")) not in law_communities:
                    continue
                at = _safe_game_minutes(crime)
                kind = crime.get("kind")
                if at is None or not isinstance(kind, str) or kind not in delays:
                    continue
                delay = delays[kind]
                for seq, seen in idx.seen_entries_by_crime.get(cid, ()):
                    npc = str(seen.get("npc") or "").upper()
                    if not npc:
                        continue
                    guard = law.is_guard(npc, community)
                    if not guard and law.community_of(npc) != community:
                        continue
                    due = at if guard else at + delay
                    if due > now:
                        continue
                    if not guard:
                        dead = earliest_death.get(npc)
                        if dead is not None and dead < due:
                            continue
                    routes.append((due, npc, seq, crime))
            out: list[Fact] = []
            for due, npc, _, crime in sorted(routes, key=lambda route: (route[0], route[1], route[2])):
                if fact := self.inform(crime, via=npc, at=due):
                    out.append(fact)
            return out
        crimes = {crime["id"]: crime for crime in self.npc_crimes.facts()}
        fallback_routes = []
        for seen in self.chronicle.facts("npc_crime_seen"):
            crime = crimes.get(seen.get("crime"))
            if crime is None or crime.get("community") not in law_communities:
                continue
            npc, community = str(seen.get("npc") or "").upper(), crime["community"]
            at = game_minutes(crime)
            if not npc or at is None or crime.get("kind") not in delays:
                continue
            guard = law.is_guard(npc, community)
            if not guard and law.community_of(npc) != community:
                continue
            due = at if guard else at + delays[crime["kind"]]
            if due > now:
                continue
            if not guard and any(
                f.get("npc", "").upper() == npc and (dead := game_minutes(f)) is not None
                and dead < due for f in self.chronicle.facts("died")
            ):
                continue
            fallback_routes.append((due, npc, crime))
        out = []
        for due, npc, crime in sorted(fallback_routes, key=lambda route: (route[0], route[1])):
            if fact := self.inform(crime, via=npc, at=due):
                out.append(fact)
        return out

    def _on_message(self, message: GameMessage) -> None:
        if isinstance(message, (Loading, Session)):
            self._generation += 1
            self._pending.clear()
            for task in tuple(self._tasks):
                task.cancel()
            self._scheduled = None
        elif isinstance(message, (NpcViews, NpcRoster)):
            self._kick()
        elif isinstance(message, NpcIdle) and message.act:
            self._finished(message)

    def _on_fact(self, fact: Fact) -> None:
        kind = fact.get("fact")
        if kind == "npc_crime_seen":
            # A direct guard's knowledge is true at the original observation, even before a clock
            # packet arrives. Reports by other witnesses still wait for the actual game clock.
            crime = self.npc_crimes.crime(str(fact.get("crime") or ""))
            law = self.npc_crimes.law
            npc = str(fact.get("npc") or "").upper()
            if crime is not None and law is not None and law.is_guard(npc, crime.get("community")):
                if (at := game_minutes(crime)) is not None:
                    self.inform(crime, via=npc, at=at)
        elif kind == "npc_crime_reaction" and fact.get("reaction") == "fight":
            if fact.get("role") in {"guard", "law"} and fact.get("act"):
                self._pending[str(fact["crime"])] = (str(fact["npc"]), str(fact["act"]))
        elif kind == "npc_crime_defense":
            crime = self.npc_crimes.crime(str(fact.get("crime") or ""))
            if crime is not None and self._guard_action(crime, str(fact.get("act") or "")):
                self._settle(
                    crime, str(fact.get("fighter") or ""), str(fact.get("outcome") or "fight"),
                    far=bool(fact.get("far")),
                )

    def _kick(self) -> None:
        if not self.enabled or (self._scheduled is not None and not self._scheduled.done()):
            return

        async def run() -> None:
            try:
                await self.tick()
            except (GameError, TimeoutError, ConnectionError) as error:
                log.debug("NPC law waits: %s", error)
            except Exception:
                log.exception("NPC law failed")

        self._scheduled = asyncio.create_task(run())
        self._tasks.add(self._scheduled)
        self._scheduled.add_done_callback(self._tasks.discard)

    async def _metadata(self, npc: str, generation: int) -> None:
        crimes = self.npc_crimes.crimes
        if crimes is None:
            return
        person = crimes.people.get(npc, {})
        if "guild" in person and "npctype" in person:
            return
        values = await self.link.story_eval(npc, [
            ["field", ["inst", "SELF"], "GUILD"],
            ["field", ["inst", "SELF"], "NPCTYPE"],
        ])
        if generation == self._generation and len(values) == 2 and all(type(v) is int for v in values):
            crimes.people[npc] = {**person, "guild": values[0], "npctype": values[1]}

    def _guard_action(self, crime: Fact, action: str = "") -> Fact | None:
        cid = crime["id"]
        if (idx := _npc_law_index(self.chronicle)) is not None:
            if action:
                return idx.guard_fight_by_crime_act.get((cid, action))
            return idx.guard_fight_by_crime.get(cid)
        return next((reaction for reaction in reversed(self.chronicle.facts("npc_crime_reaction"))
                     if reaction.get("crime") == cid and reaction.get("reaction") == "fight"
                     and reaction.get("role") in {"guard", "law"}
                     and (not action or reaction.get("act") == action)), None)

    def _settle(self, crime: Fact, guard: str, how: str, *, far: bool = False) -> Fact | None:
        if not self.enabled or self.npc_crimes.settled(crime["id"]):
            return None
        fact: Fact = {
            "fact": "npc_crime_settled", "crime": crime["id"], "by": guard, "how": how,
            **({"far": True} if far else {}),
        }
        self.chronicle.record(fact)
        self._pending.pop(crime["id"], None)
        return fact

    def _finished(self, message: NpcIdle) -> None:
        for cid, (guard, action) in tuple(self._pending.items()):
            if action != message.act or guard != message.npc.upper():
                continue
            crime = self.npc_crimes.crime(cid)
            if crime is not None and crime.get("kind") == "attack":
                self._settle(crime, guard, message.detail or message.reason or "fight")

    async def tick(self, now: int | None = None) -> None:
        if not self.enabled or self.chronicle.branch is None:
            return
        # Motives and law own the same bodies and transfers. One lock makes a completed settlement
        # visible before the owner's next motive or another guard's meeting is evaluated.
        async with self.will._lock:
            generation = self._generation
            if now is None:
                self.will._refresh_clock()
                now = self.will._now
            else:
                self.will._now = now
                self.will._await_clock = False
            if now is None:
                return
            await self.will.far_world.refresh(self.will._generation)
            if generation != self._generation:
                return
            idx = _npc_law_index(self.chronicle)
            if idx is not None and "_metadata" not in self.__dict__:
                crimes_svc = self.npc_crimes.crimes
                if crimes_svc is not None:
                    missing = [
                        npc for npc in idx.seen_witnesses
                        if not ("guild" in (p := crimes_svc.people.get(npc, {})) and "npctype" in p)
                    ]
                    for npc in sorted(missing):
                        try:
                            await self._metadata(npc, generation)
                        except (GameError, TimeoutError, ConnectionError):
                            continue
                        if generation != self._generation:
                            return
            else:
                witnesses = {str(f.get("npc") or "").upper()
                             for f in self.chronicle.facts("npc_crime_seen")}
                for npc in sorted(witnesses - {""}):
                    try:
                        await self._metadata(npc, generation)
                    except (GameError, TimeoutError, ConnectionError):
                        continue
                    if generation != self._generation:
                        return
            self.deliver(now)
            can_use_unsettled = (
                "facts" not in self.npc_crimes.__dict__
                and "settled" not in self.npc_crimes.__dict__
                and "known" not in self.__dict__
            )
            for community in self._rules.law_communities:
                idx = _npc_law_index(self.chronicle)
                if idx is not None and can_use_unsettled:
                    unsettled_ids = idx.unsettled_known_by_comm.get(community)
                    if not unsettled_ids:
                        continue
                    matched = [
                        entry
                        for cid in unsettled_ids
                        for entry in idx.crimes_by_comm_id.get((community, cid), ())
                    ]
                    matched.sort(key=lambda item: item[0])
                    community_crimes = [fact for _, fact in matched]
                else:
                    community_crimes = self.known(community)
                candidates_sorted: list[str] | None = None
                for crime in community_crimes:
                    if generation != self._generation:
                        return
                    if self.npc_crimes.settled(crime["id"]):
                        continue
                    existing = self._guard_action(crime)
                    if existing is not None:
                        # Layer four keeps priority on its original scene. Project any saved final
                        # result too: an old branch may have the defense but no law settlement yet.
                        cur_idx = _npc_law_index(self.chronicle)
                        if cur_idx is not None:
                            act, fighter = existing.get("act"), existing.get("npc")
                            defense = (
                                cur_idx.defense_by_key.get((crime["id"], act, fighter))
                                if _is_hashable(act) and _is_hashable(fighter)
                                else None
                            )
                        else:
                            defense = next((fact for fact in reversed(
                                self.chronicle.facts("npc_crime_defense")
                            ) if fact.get("crime") == crime["id"] and fact.get("act") == existing.get("act")
                                and fact.get("fighter") == existing.get("npc")), None)
                        if defense is not None:
                            self._settle(
                                crime, existing["npc"], str(defense.get("outcome") or "fight"),
                                far=bool(defense.get("far")),
                            )
                            continue
                        pending = crime["id"] in self._pending
                        completed = (self.npc_crimes._completed.get(str(existing.get("act") or ""))
                                     if pending else None)
                        if completed is not None:
                            self._finished(completed)
                        elif not pending:
                            # Loading cancels the old body watcher. A later honest meeting closes
                            # that one interrupted intervention; it must never order a second fight.
                            mode = await self.will.meeting(
                                existing["npc"], crime["culprit"], self.will._generation,
                            )
                            if mode is not None and generation == self._generation:
                                self._settle(crime, existing["npc"], "interrupted", far=mode == "far")
                        continue
                    if not crime.get("far") and now <= (game_minutes(crime) or 0):
                        continue  # the original on-scene reaction has first use of these bodies
                    if candidates_sorted is None:
                        candidates_sorted = sorted(self._guards(community))
                    for guard in candidates_sorted:
                        law = self.npc_crimes.law
                        if guard == crime["culprit"] or law is None:
                            continue
                        try:
                            await self._metadata(guard, generation)
                            if not law.is_guard(guard, community):
                                continue
                            await self._encounter(crime, guard, generation)
                        except (GameError, TimeoutError, ConnectionError) as error:
                            log.debug("NPC law %s, %s waits: %s", crime["id"], guard, error)
                        if generation != self._generation:
                            return
                        if self.npc_crimes.settled(crime["id"]) or self._guard_action(crime):
                            break

    def _guards(self, community: str) -> set[str]:
        # The world can contain thousands of ordinary people. Query missing NPCTYPE only for a
        # possible guard; membership still goes through CrimeLaw's exact community rule afterward.
        rules = self._rules
        guilds = rules.guard_guilds(community)
        spec = rules.communities.get(community)
        candidates = set(spec.lawkeepers) if spec is not None else set()
        crimes = self.npc_crimes.crimes
        if crimes is not None:
            candidates.update(npc for npc, data in crimes.people.items() if data.get("guild") in guilds)
        candidates.update(npc for npc, entry in self.npc_crimes.roster.items() if entry.guild in guilds)
        world = self.will.far_world
        if world.social is not None:
            candidates.update(npc for npc in world.all_names() if world.social.guilds.get(npc) in guilds)
        return candidates

    def _restitution_claimed(self, crime: Fact, guard: str, *, far: bool) -> bool:
        cid = crime["id"]
        idx = _npc_law_index(self.chronicle)
        has_restitution = (
            cid in idx.restituted_crimes
            if idx is not None
            else any(f.get("crime") == cid for f in self.chronicle.facts("npc_crime_restitution"))
        )
        if has_restitution:
            self._settle(crime, guard, "already_returned", far=far)
            return True
        return (self.npc_crimes._generation, cid) in self.npc_crimes._restitution_started

    async def _encounter(self, crime: Fact, guard: str, generation: int) -> None:
        culprit, cid = crime["culprit"], crime["id"]
        mode = await self.will.meeting(guard, culprit, self.will._generation)
        if mode is None or generation != self._generation:
            return
        actor, target = self.npc_crimes.roster.get(guard), self.npc_crimes.roster.get(culprit)
        protection = self.npc_crimes.guard
        if protection.harm(
            guard, target=culprit, state=actor.state if actor else "",
            target_state=target.state if target else "", item=crime.get("item", ""),
        ):
            return
        if crime.get("kind") == "theft":
            owner, item = str(crime.get("owner") or ""), str(crime.get("item") or "")
            owner_entry = self.npc_crimes.roster.get(owner)
            if not owner or not item or protection.harm(
                culprit, target=owner, state=target.state if target else "",
                target_state=owner_entry.state if owner_entry else "",
                item=item, mission=bool(crime.get("mission")),
            ):
                return
            if self._restitution_claimed(crime, guard, far=mode == "far"):
                return
            values = await self.link.story_eval(culprit, [
                ["call", "NPC_HASITEMS", ["inst", "SELF"], ["sym", item]],
            ])
            if generation != self._generation or len(values) != 1:
                return
            count = values[0]
            if type(count) is not int or count <= 0:
                return
            if self._restitution_claimed(crime, guard, far=mode == "far"):
                return
            card = self.will.cards.get(culprit)
            if card is None or card.courage <= 3:
                # Body defense and distant fights use this same claim before any transfer. Spare
                # ordinary items of the stolen type must never pay for the same theft twice.
                reservation = (self.npc_crimes._generation, cid)
                self.npc_crimes._restitution_started.add(reservation)
                transfer_started = False
                amount = min(int(crime["count"]), count)
                try:
                    if mode == "near":
                        await self.npc_crimes._act(guard, "say_svm", svm="DIRTYTHIEF", overlay=True)
                    if generation != self._generation:
                        return
                    transfer_started = True
                    await self.link.story_effect(culprit, [{
                        "do": "give", "item": item, "count": amount, "to": "npc", "npc": owner,
                    }], check=True)
                except GameError:
                    self.npc_crimes._restitution_started.discard(reservation)
                    raise
                finally:
                    if not transfer_started:
                        self.npc_crimes._restitution_started.discard(reservation)
                if generation == self._generation:
                    self.chronicle.record({
                        "fact": "npc_crime_restitution", "crime": cid, "npc": owner,
                        "culprit": culprit, "fighter": guard, "item": item, "count": amount,
                        "how": "surrendered", **({"far": True} if mode == "far" else {}),
                    })
                    self._settle(crime, guard, "surrendered", far=mode == "far")
                return
        if mode == "far":
            result = await self.will.fight_far(crime, guard, self.will._generation, role="law")
            if result is not None and generation == self._generation:
                self._settle(crime, guard, str(result.get("outcome") or "fight"), far=True)
        else:
            action = await self.npc_crimes._fight(
                crime, guard, self.npc_crimes._generation, role="law",
                svm="DIRTYTHIEF" if crime.get("kind") == "theft" else "HELP",
            )
            if generation == self._generation:
                self._pending[cid] = (guard, action)
                if completed := self.npc_crimes._completed.get(action):
                    self._finished(completed)
