"""NPC promises: a private, deterministic intention fixed when the hero accepts a deal."""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .fear import afraid

if TYPE_CHECKING:
    from .characters import Card
    from .crimes import Crimes
    from .dialogue import DialogueManager
    from .protocol import RosterEntry

HEARD_CM = 1500
INTENT_LABELS = {
    "silence": "silence",
    "cover": "cover",
    "contract": "the quest reward",
    "npc_later": "delivery of the promised goods",
    "meet": "the meeting",
}


def decide(
    chronicle: Chronicle,
    npc: str,
    deal: str,
    how: Sequence[str],
    *,
    cards: Mapping[str, Card],
    crimes: Crimes | None = None,
    enabled: bool = True,
) -> Fact | None:
    """Keep an existing decision, or record it once. Disabled and immediate deals have no intent."""
    existing = next((f for f in chronicle.facts("npc_intent") if f.get("deal") == deal), None)
    if existing is not None:
        return existing
    if not enabled or not how:
        return None
    npc = npc.upper()
    card = cards.get(npc)
    holds, why = True, "no_card"
    if card is not None:
        holds = card.honesty >= 3 or (card.honesty == 2 and card.greed < 4)
        why = "honesty" if holds else "dishonesty"
        if not holds and crimes is not None and afraid(npc, cards, crimes, courage=3):
            holds, why = True, "fear"
    fact = {
        "fact": "npc_intent",
        "deal": deal,
        "npc": npc,
        "keeps": holds,
        "how": list(dict.fromkeys(how)),
        "why": why,
    }
    chronicle.record(fact)
    return fact


@dataclass
class _IntentIndex:
    branch: str | None = None
    seq: int = 0
    broken: set[tuple[Any, Any]] = field(default_factory=set)
    dishonest_by_npc: dict[str, list[Fact]] = field(default_factory=dict)
    betrayed_seq: int = 0
    betrayed_deals: set[Any] = field(default_factory=set)
    broken_seq: int = 0
    broken_deals: set[tuple[Any, Any]] = field(default_factory=set)

    def reset(self, branch: str | None) -> None:
        self.branch = branch
        self.seq = 0
        self.broken.clear()
        self.dishonest_by_npc.clear()
        self.betrayed_seq = 0
        self.betrayed_deals.clear()
        self.broken_seq = 0
        self.broken_deals.clear()


_INTENT_INDEX: WeakKeyDictionary[Chronicle, _IntentIndex] = WeakKeyDictionary()


def _get_intent_index(chronicle: Chronicle) -> _IntentIndex:
    idx = _INTENT_INDEX.get(chronicle)
    if idx is None:
        idx = _IntentIndex()
        _INTENT_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch:
        idx.reset(chronicle.branch)
    return idx


def _sync_intent_index(chronicle: Chronicle) -> _IntentIndex:
    idx = _get_intent_index(chronicle)
    branch, head, entries = chronicle.entries_since(idx.seq, "npc_intent")
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0, "npc_intent")
        idx.branch = branch
    for _, f in entries:
        if not f.get("keeps", True):
            npc = f.get("npc")
            if isinstance(npc, str):
                idx.dishonest_by_npc.setdefault(npc, []).append(f)
            deal = f.get("deal")
            if isinstance(deal, (str, int)):
                how = f.get("how")
                if isinstance(how, (list, tuple, set)):
                    for h in how:
                        if isinstance(h, str):
                            idx.broken.add((deal, h))
    idx.seq = head
    return idx


def _sync_broken_index(chronicle: Chronicle) -> _IntentIndex:
    idx = _get_intent_index(chronicle)
    branch, head, entries = chronicle.entries_since(idx.broken_seq, "npc_broken")
    if branch != idx.branch or head < idx.broken_seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0, "npc_broken")
        idx.branch = branch
    for _, f in entries:
        deal, how = f.get("deal"), f.get("how")
        if isinstance(deal, (str, int)) and isinstance(how, str):
            idx.broken_deals.add((deal, how))
    idx.broken_seq = head
    return idx


def dishonest_intents(chronicle: Chronicle, npc: str) -> list[Fact]:
    """Chronological dishonest `npc_intent` facts recorded for `npc`."""
    npc = npc.upper()
    if isinstance(chronicle, Chronicle):
        return list(_sync_intent_index(chronicle).dishonest_by_npc.get(npc, ()))
    return [
        f
        for f in chronicle.facts("npc_intent")
        if f.get("npc") == npc and not f.get("keeps", True)
    ]


def has_breach(chronicle: Chronicle, deal: str, how: str) -> bool:
    """Whether an `npc_broken` fact for `(deal, how)` has already been recorded."""
    if isinstance(chronicle, Chronicle):
        return (deal, how) in _sync_broken_index(chronicle).broken_deals
    return any(f.get("deal") == deal and f.get("how") == how for f in chronicle.facts("npc_broken"))


def _sync_betrayed_index(chronicle: Chronicle) -> _IntentIndex:
    idx = _get_intent_index(chronicle)
    branch, head, entries = chronicle.entries_since(idx.betrayed_seq, "betrayed")
    if branch != idx.branch or head < idx.betrayed_seq:
        idx.reset(branch)
        branch, head, entries = chronicle.entries_since(0, "betrayed")
        idx.branch = branch
    for _, f in entries:
        deal = f.get("deal")
        if isinstance(deal, (str, int)):
            idx.betrayed_deals.add(deal)
    idx.betrayed_seq = head
    return idx


def keeps(chronicle: Chronicle, deal_id: str, how: str) -> bool:
    """Old deals and obligations outside the recorded intent keep their previous honest behavior."""
    if not getattr(chronicle, "npc_cheat_enabled", True):
        return True
    if isinstance(chronicle, Chronicle):
        idx = _sync_intent_index(chronicle)
        return (deal_id, how) not in idx.broken
    return not any(
        f.get("deal") == deal_id and not f.get("keeps", True) and how in f.get("how", ())
        for f in chronicle.facts("npc_intent")
    )


def breach(chronicle: Chronicle, npc: str, deal: str, how: str, **fields: Any) -> Fact | None:
    if has_breach(chronicle, deal, how):
        return None
    fact = {**fields, "fact": "npc_broken", "npc": npc.upper(), "deal": deal, "how": how}
    chronicle.record(fact)
    return fact


def betrayed(chronicle: Chronicle, npc: str, deal: str, how: str, to: str) -> Fact | None:
    if isinstance(chronicle, Chronicle):
        if deal in _sync_betrayed_index(chronicle).betrayed_deals:
            return None
    elif any(f.get("deal") == deal for f in chronicle.facts("betrayed")):
        return None
    fact = {"fact": "betrayed", "npc": npc.upper(), "deal": deal, "how": how, "to": to}
    chronicle.record(fact)
    return fact


def hearers(
    dialogue: DialogueManager, npc: str, roster: Mapping[str, RosterEntry] | None = None
) -> list[str]:
    """People hearing a refusal now, from the live roster (or fresh perception without a roster)."""
    if not roster:
        talk = getattr(getattr(dialogue, "floor", None), "talk", None)
        roster = getattr(talk, "people", None)
    if roster:
        return sorted(
            {
                entry.id.upper()
                for entry in roster.values()
                if entry.id.upper() not in {npc.upper(), "PLAYER"}
                and entry.activity != "down"
                and entry.earshot <= HEARD_CM
            }
        )
    perception = getattr(getattr(dialogue, "sight", None), "__self__", None)
    views = perception.views() if hasattr(perception, "views") else []
    return sorted(
        {
            view.npc.upper()
            for view in views
            if view.npc.upper() not in {npc.upper(), "PLAYER"}
            and view.hp > 0
            and view.hero is not None
            and view.hero.distance <= HEARD_CM
        }
    )
