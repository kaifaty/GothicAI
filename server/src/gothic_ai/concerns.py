"""What an npc has on its mind about the hero (docs/npc-tools.md, wave 2): concerns, not needs.

A concern comes only from the facts of the save branch, so an npc wants something of the hero only for
what really happened between them:

- debt_broken: he did not pay back his debt to it by its day (deals.py);
- lied: it found a lie of his out or caught him lying (quests.py), and did not forgive it in a deal or take
  amends for it;
- debt_due: today is the last day of his debt to it;
- witness: someone it asked far away (witnesses.py) saw the hero, and it has not spoken to him of it yet;
- meet_missed: he did not come to a meeting he promised it (meetings.py), and it has not told him so yet.
- crime_witness: it saw his crime and may report it, stay quiet or ask payment for silence.

The most pressing one is the npc's agenda for the behavioral model (English, in the planner's wording) and
the occasion it may come up to the hero with (Russian, for the conversational model). Rumors of his lies to
others are not concerns.
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

from .chronicle import Chronicle, Fact
from .crime_law import CrimeLaw
from .crimes import HERO, Crimes
from .deals import GOLD, Deals, Debt
from .game import GameLink
from .people_knowledge import rumor_subject
from .protocol import GameMessage, Loading, Session

RANK = {"debt_broken": 0, "lied": 1, "witness": 1, "crime_witness": 1, "debt_due": 2, "errand": 2}
CRIME_WITNESS_EN = "decide whether to report the hero's crime, stay quiet, or demand payment for silence"
# the facts that change what an npc has on its mind; deals.py updates its debts before it records them
FACTS = frozenset(
    {
        "debt",
        "debt_paid",
        "broken",
        "deal",
        "found_out",
        "caught",
        "amends",
        "testimony",
        "initiative",
        "meet_raised",
        "crime_suspected",
        "crime_seen",
        "crime_side",
        "rumor",
        "forgiven",
        "silenced",
        "crime_known",
    }
)
# the agendas quests.py sets when the lie comes out
LIED_EN = {
    "found_out": "make the hero answer for lying to you and taking your reward",
    "caught": "make the hero prove what he claims; never take his word again",
}


@dataclass(frozen=True)
class Concern:
    key: str  # debt_broken:<debt id> | lied:<lie key> | debt_due:<debt id>
    npc: str
    rank: int  # 0 is the most pressing
    en: str  # the agenda for the behavioral model: English, at most 15 words
    ru: str  # the occasion, for the conversational model's cue


@dataclass
class _DeliveryIndex:
    branch: str | None = None
    seq: int = 0
    crime_known: set[Any] = field(default_factory=set)
    rumor_delivered: set[tuple[Any, Any]] = field(default_factory=set)
    uncovered_testimony_delivered: set[tuple[Any, Any]] = field(default_factory=set)
    covered_testimonies: dict[tuple[Any, Any], list[Fact]] = field(default_factory=dict)
    seen_latest: dict[tuple[Any, Any], Fact] = field(default_factory=dict)
    witnesses_by_crime: dict[Any, list[Any]] = field(default_factory=dict)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.crime_known.clear()
        self.rumor_delivered.clear()
        self.uncovered_testimony_delivered.clear()
        self.covered_testimonies.clear()
        self.seen_latest.clear()
        self.witnesses_by_crime.clear()


class Concerns:
    """Each npc's concerns about the hero, kept until a fact or a new game day changes them."""

    def __init__(self, link: GameLink, chronicle: Chronicle, deals: Deals) -> None:
        self.chronicle = chronicle
        self.deals = deals
        # Query the existing law rules for guards only; this desk never advances or changes the law.
        self._crime_law = CrimeLaw(deals.crimes) if deals.crimes is not None else None
        self.on_change: list[Callable[[str], None]] = []  # an npc whose concerns may have changed
        self.extra: list[Callable[[str], list[Concern]]] = []  # more kinds, from other desks (witnesses.py)
        self._cache: dict[str, list[Concern]] = {}
        self._delivery = _DeliveryIndex()
        chronicle.on_fact.append(self._on_fact)
        deals.on_day.append(self._on_day)
        deals.on_reload.append(self._on_reload)
        link.listeners.append(self._on_message)

    def of(self, npc: str) -> list[Concern]:
        """The most pressing first."""
        npc = npc.upper()
        if (out := self._cache.get(npc)) is None:
            out = self._cache[npc] = self._compute(npc)
        return out

    def top(self, npc: str) -> Concern | None:
        return next(iter(self.of(npc)), None)

    def agenda(self, npc: str) -> str | None:
        return c.en if (c := self.top(npc)) is not None else None

    def current(self, npc: str, agenda: str | None) -> str | None:
        """The agenda the conversation keeps for the npc, unless it is the one quests.py set for a lie that is
        settled now (forgiven in a deal, amends made): that one ends with its concern."""
        if agenda in LIED_EN.values() and not any(c.key.startswith("lied:") for c in self.of(npc)):
            return None
        if agenda == CRIME_WITNESS_EN and not any(c.key.startswith("crime_witness:") for c in self.of(npc)):
            return None
        return agenda

    def _compute(self, npc: str) -> list[Concern]:
        out = []
        for d in self.deals.debts.values():
            if d.npc != npc or d.paid:
                continue
            if d.broken:
                ru = f"the hero missed the debt deadline: {d.what()}"
                out.append(Concern(f"debt_broken:{d.id}", npc, RANK["debt_broken"], _debt_en(d), ru))
            elif self.deals.day == d.due:
                ru = f"today is the last day for the hero to return {d.give.text()}"
                out.append(Concern(f"debt_due:{d.id}", npc, RANK["debt_due"], _debt_en(d), ru))
        known, forgiven, _ = self.deals.lies_of(npc)
        for key, lie in known.items():
            if lie.about != npc or key in forgiven:
                continue  # a rumor of a lie to someone else is not its own grievance
            en = LIED_EN["found_out" if key.startswith("found_out:") else "caught"]
            out.append(Concern(f"lied:{key}", npc, RANK["lied"], en, f"the hero {lie.words(npc)}"))
        out += self._crime_witnesses(npc)
        for more in self.extra:
            out += more(npc)
        return sorted(out, key=lambda c: c.rank)

    def _sync_delivery(self) -> _DeliveryIndex | None:
        if not isinstance(self.chronicle, Chronicle):
            return None
        idx = getattr(self, "_delivery", None)
        if idx is None:
            idx = self._delivery = _DeliveryIndex()
        if idx.branch != self.chronicle.branch:
            idx.reset(self.chronicle.branch)
        branch, head, entries = self.chronicle.entries_since(idx.seq)
        if branch != idx.branch or head < idx.seq:
            idx.reset(branch)
            branch, head, entries = self.chronicle.entries_since(0)
            idx.branch = branch
        for _, f in entries:
            kind = f.get("fact")
            if kind == "crime_known":
                idx.crime_known.add(f.get("crime"))
            elif kind == "crime_seen":
                npc_raw = f.get("npc")
                cid = f.get("crime")
                idx.seen_latest[(npc_raw, cid)] = f
                witnesses = idx.witnesses_by_crime.setdefault(cid, [])
                if npc_raw not in witnesses:
                    witnesses.append(npc_raw)
            elif kind == "rumor":
                if rumor_subject(f) == "PLAYER" and f.get("crime"):
                    idx.rumor_delivered.add((f.get("crime"), f.get("to")))
            elif kind == "testimony":
                about = f.get("about")
                if isinstance(about, str) and about.upper() not in HERO:
                    continue
                npc_raw = f.get("npc")
                if f.get("cover"):
                    seen_cids: set[Any] = set()
                    for cid in f.get("crime_told", ()):
                        if cid not in seen_cids:
                            seen_cids.add(cid)
                            idx.covered_testimonies.setdefault((cid, npc_raw), []).append(f)
                    for cid in f.get("crime_saw", ()):
                        if cid not in seen_cids:
                            seen_cids.add(cid)
                            idx.covered_testimonies.setdefault((cid, npc_raw), []).append(f)
                else:
                    for cid in f.get("crime_told", ()):
                        idx.uncovered_testimony_delivered.add((cid, npc_raw))
        idx.seq = head
        return idx

    def _crime_witnesses(self, npc: str) -> list[Concern]:
        crimes, law = self.deals.crimes, self._crime_law
        if crimes is None or law is None:
            return []
        idx = self._sync_delivery()
        if idx is not None:
            out = []
            for knowledge in crimes.known(npc):
                crime = knowledge.crime
                cid = crime["id"]
                victim = crime.get("victim") or crime.get("owner")
                metadata = idx.seen_latest.get((npc, cid), {})
                community = law.community_of(npc, metadata)
                if (
                    knowledge.degree != "seen"
                    or knowledge.suspect != "PLAYER"
                    or knowledge.silenced
                    or knowledge.forgiven
                    or crimes.side(npc, cid) is not None
                    or victim == npc
                    or law.is_guard(npc, community, metadata)
                    or cid in idx.crime_known
                    or _is_delivered_to_victim(idx, cid, victim, crimes)
                ):
                    continue
                ru = (
                    f"you witnessed this: {crimes.describe(crime)}. You may tell others, keep quiet, "
                    "or ask for payment for silence. Decide in character. To demand payment, propose a "
                    f"deal with silence ID crime:{cid} and the price in hero_gives"
                )
                out.append(
                    Concern(f"crime_witness:{cid}", npc, RANK["crime_witness"], CRIME_WITNESS_EN, ru)
                )
            return out
        facts = self.chronicle.facts()
        delivered = {f.get("crime") for f in facts if f.get("fact") == "crime_known"}
        seen = {
            f.get("crime"): f
            for f in facts
            if f.get("fact") == "crime_seen" and f.get("npc") == npc
        }
        out = []
        for knowledge in crimes.known(npc):
            crime = knowledge.crime
            victim = crime.get("victim") or crime.get("owner")
            metadata = seen.get(crime["id"], {})
            community = law.community_of(npc, metadata)
            if (
                knowledge.degree != "seen"
                or knowledge.suspect != "PLAYER"
                or knowledge.silenced
                or knowledge.forgiven
                or crimes.side(npc, crime["id"]) is not None
                or victim == npc
                or law.is_guard(npc, community, metadata)
                or crime["id"] in delivered
                or any(_delivers_crime(f, crime["id"], victim, crimes) for f in facts)
            ):
                continue
            ru = (
                f"you witnessed this: {crimes.describe(crime)}. You may tell others, keep quiet, or ask for "
                "payment for silence. Decide in character. To demand payment, propose a deal with "
                f"silence ID crime:{crime['id']} and the price in hero_gives"
            )
            out.append(
                Concern(f"crime_witness:{crime['id']}", npc, RANK["crime_witness"], CRIME_WITNESS_EN, ru)
            )
        return out

    def _on_fact(self, f: Fact) -> None:
        if f.get("fact") == "rumor" and rumor_subject(f) != "PLAYER":
            return
        if f.get("fact") not in FACTS:
            return
        affected = [f.get("npc"), f.get("to")]
        # Reports are about a case, not the witness. Its cached agenda must end at delivery too.
        if self.deals.crimes is not None and f.get("fact") in {"crime_known", "rumor", "testimony"}:
            ids = set(self.deals.crimes.testimony_crimes(f)) if f.get("fact") == "testimony" else set()
            if f.get("crime"):
                ids.add(f["crime"])
            delivery_idx: _DeliveryIndex | None = None
            synced = False
            for crime_id in ids:
                crime = self.deals.crimes.crime(crime_id)
                if crime is None:
                    continue
                victim = crime.get("victim") or crime.get("owner")
                if f.get("fact") == "crime_known" or _delivers_crime(f, crime_id, victim, self.deals.crimes):
                    if not synced:
                        delivery_idx = self._sync_delivery()
                        synced = True
                    if delivery_idx is not None:
                        affected += delivery_idx.witnesses_by_crime.get(crime_id, ())
                    else:
                        affected += [
                            seen.get("npc")
                            for seen in self.chronicle.facts("crime_seen")
                            if seen.get("crime") == crime_id
                        ]
        for npc in dict.fromkeys(str(n).upper() for n in affected if n):
            self._changed(npc)

    def _on_day(self, day: int) -> None:
        """A debt may be due today: its lender's concerns change."""
        for npc in dict.fromkeys(d.npc for d in self.deals.debts.values() if not d.paid and not d.broken):
            self._changed(npc)

    def _on_reload(self) -> None:
        """The debts were read again: every lender's concerns may have changed."""
        self._cache.clear()
        for npc in dict.fromkeys(d.npc.upper() for d in self.deals.debts.values()):
            self._changed(npc)

    def changed(self, npc: str) -> None:
        """The npc's concerns may be other now (time passed: witnesses.py)."""
        self._changed(npc.upper())

    def _changed(self, npc: str) -> None:
        self._cache.pop(npc, None)
        for listener in self.on_change:
            listener(npc)

    def _on_message(self, msg: GameMessage) -> None:
        match msg:
            case Session() | Loading():
                self._cache.clear()  # another branch, other facts


def _debt_en(d: Debt) -> str:
    """The lender's agenda: by tonight, or his day has passed."""
    gold = d.give.item == GOLD
    if d.broken:
        owed = f"the {d.give.count} gold he owes you" if gold else "what he borrowed from you"
        return f"make the hero pay back {owed}; his day has passed"
    owed = f"{d.give.count} gold to you" if gold else "what he borrowed from you"
    return f"remind the hero to pay back {owed} by tonight"


def _is_delivered_to_victim(
    idx: _DeliveryIndex, crime: str, victim: str | None, crimes: Crimes
) -> bool:
    if not victim:
        return False
    key = (crime, victim)
    if key in idx.rumor_delivered or key in idx.uncovered_testimony_delivered:
        return True
    return any(
        crime in crimes.testimony_crimes(t)
        for t in idx.covered_testimonies.get(key, ())
    )


def _delivers_crime(f: Fact, crime: str, victim: str | None, crimes: Crimes) -> bool:
    """Personal delivery to the victim also ends the witness's chance to keep this secret."""
    return bool(victim) and (
        (f.get("fact") == "rumor" and rumor_subject(f) == "PLAYER"
         and f.get("crime") == crime and f.get("to") == victim)
        or (f.get("fact") == "testimony" and f.get("npc") == victim and crime in crimes.testimony_crimes(f))
    )
