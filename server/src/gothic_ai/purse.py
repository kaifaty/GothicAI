"""Data-driven limits on an npc's gifts and loans to the hero (docs/contracts.md)."""

from __future__ import annotations

import json
import re
from collections.abc import Collection, Iterable, Mapping
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Any
from weakref import WeakKeyDictionary

from .chronicle import Chronicle, Fact
from .contracts import GOLD, STASH_FILE, Give
from .memory import MEETING_NOTES

if TYPE_CHECKING:
    from .deals import Deal, Debt
    from .dialogue import Conversation

# over the hero's words with ё as е and й as и: speech recognition writes «займи» as «заимибо»
_MONEY = re.compile(
    r"\b(?:золот|монет|денег|деньг|денеж|деньж|грош|кошел|материальн|одолж|заим|заем|взаимы|ссуд)"
    r"|\b(?:долг|долга|долгу|долгом|долги|долгов|долгами|долгах)\b"
    r"|\b(?:złot|monet|pieni[ąę]|gotówk|pożycz|grosz|dług|sakiewk|kieszonkow)"
    # a sum named: «давай, 200», «дай двести»
    r"|\b(?:\d{2,}|сто|сотн\w*|полсотн\w*|двест\w*|двухсот\w*|трист\w*|трехсот\w*|четырест\w*"
    r"|пятьсот\w*|пятисот\w*|пятьдесят\w*|пятидесят\w*|тысяч\w*)\b"
)


def _asks_money(words: str) -> bool:
    return _MONEY.search(words.lower().replace("ё", "е").replace("й", "и")) is not None


def meeting_words(conv: Conversation) -> tuple[str, ...]:
    """Only the hero's words since the last meeting note, including the uncommitted turn."""
    words = []
    for entry in reversed(conv.memory.entries):
        if entry.role == "developer" and entry.content.startswith(MEETING_NOTES):
            break
        if entry.role == "user":
            words.append(entry.content)
    words.reverse()
    if conv.trigger is not None and conv.trigger.role == "user":
        words.append(conv.trigger.content)
    return tuple(words)


def _gold(gives: Iterable[Give]) -> int:
    return sum(g.count for g in gives if g.item == GOLD)


def _fact_gold(items: Iterable[dict[str, Any]]) -> int:
    return sum(int(g["count"]) for g in items if g.get("item") == GOLD)


def _gift(fact: Fact) -> int:
    given = _fact_gold(fact.get("npc_gives", ()))
    given += _fact_gold((fact.get("npc_later") or {}).get("items", ()))
    return max(0, given - _fact_gold(fact.get("later", ())) - _fact_gold(fact.get("hero_gives", ())))


@dataclass
class _PurseIndex:
    branch: str | None = None
    seq: int = 0
    currency: str = ""
    spent_by_npc: dict[str, int] = field(default_factory=dict)

    def reset(self, branch: str | None, currency: str) -> None:
        self.branch = branch
        self.seq = 0
        self.currency = currency
        self.spent_by_npc.clear()


_PURSE_INDEX: WeakKeyDictionary[Chronicle, _PurseIndex] = WeakKeyDictionary()


def _spent_gifts(chronicle: Chronicle, npc: str) -> int:
    if not isinstance(chronicle, Chronicle):
        return sum(_gift(f) for f in chronicle.facts("deal") if f.get("npc") == npc)
    idx = _PURSE_INDEX.get(chronicle)
    if idx is None:
        idx = _PurseIndex(currency=GOLD)
        _PURSE_INDEX[chronicle] = idx
    if idx.branch != chronicle.branch or idx.currency != GOLD:
        idx.reset(chronicle.branch, GOLD)
    branch, head, entries = chronicle.entries_since(idx.seq, "deal")
    if branch != idx.branch or head < idx.seq:
        idx.reset(branch, GOLD)
        branch, head, entries = chronicle.entries_since(0, "deal")
        idx.branch = branch
    for _, f in entries:
        amount = _gift(f)
        who = f.get("npc")
        if amount and isinstance(who, str):
            idx.spent_by_npc[who] = idx.spent_by_npc.get(who, 0) + amount
    idx.seq = head
    return idx.spent_by_npc.get(npc, 0)


class Purse:
    def __init__(
        self,
        chronicle: Chronicle,
        path: Path | None = STASH_FILE,
        *,
        data: Mapping[str, Any] | None = None,
    ) -> None:
        self.chronicle = chronicle
        self.rules: dict[str, dict[str, Any]] = {}
        loaded: Mapping[str, Any] | None = data
        if loaded is None and path is not None and path.is_file():
            loaded = json.loads(path.read_text(encoding="utf-8"))
        if loaded is not None:
            self.rules = {npc.upper(): limits for npc, limits in loaded.get("purse", {}).items()}

    def error(self, deal: Deal, debts: Iterable[Debt], hero_words: Collection[str]) -> str:
        limits = self.rules.get(deal.npc)
        if limits is None:
            return ""
        given = _gold(deal.npc_gives) + (_gold(deal.npc_later.gives) if deal.npc_later else 0)
        if (
            given > 0
            and limits["asked"]
            and not any(_asks_money(words) for words in hero_words)
        ):
            return "Rejected: the hero has not asked you for money and you do not offer it unprompted."
        later = _gold(x.give for x in deal.later)
        gift = max(0, given - later - _gold(deal.hero_gives))
        if gift > 0:
            spent = _spent_gifts(self.chronicle, deal.npc)
            if spent + gift > limits["gift"]:
                left = max(0, limits["gift"] - spent)
                return (
                    f"Rejected: your lifetime gift limit is {limits['gift']} gold. "
                    f"You can still give {left}. "
                    "Offer a loan for more and put the repayment in hero_later."
                )
        repaid = {d.id for d in deal.repay}
        owed = sum(
            d.give.count
            for d in debts
            if d.npc == deal.npc and not d.paid and d.give.item == GOLD and d.id not in repaid
        )
        if later > 0 and owed + later > limits["loan"]:
            return (
                f"Rejected: the loan limit is {limits['loan']} gold. The hero owes {owed} now and would "
                f"owe {owed + later} after this deal."
            )
        return ""
