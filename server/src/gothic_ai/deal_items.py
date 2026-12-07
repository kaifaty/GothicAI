"""Item quantities and script prices for a negotiated deal."""

from collections.abc import Mapping
from dataclasses import dataclass
from typing import Any

from .contracts import GOLD, MAX_COUNT, MAX_TERMS, gold_text
from .game import GameError, GameLink
from .gamedata import script_symbol
from .llm import Tool
from .turn import ToolOutcome

ITEM_LIST = {
    "type": "array",
    "items": {
        "type": "object",
        "properties": {
            "item": {"type": "string", "description": "Item script ID, ITMI_GOLD for gold"},
            "count": {"type": "integer", "description": "Quantity, at least 1"},
        },
        "required": ["item", "count"],
        "additionalProperties": False,
    },
}

APPRAISE_TOOL = Tool(
    "appraise_deal",
    "Check game prices before bargaining, including for items offered by the hero. List items and "
    "quantities for each side to get unit prices and totals in gold. You can appraise an item "
    "regardless of who owns it.",
    {
        "type": "object",
        "properties": {
            "npc_gives": {**ITEM_LIST, "description": "Items you offer"},
            "hero_gives": {**ITEM_LIST, "description": "Items the hero offers"},
        },
        "required": ["npc_gives", "hero_gives"],
        "additionalProperties": False,
    },
)


def parse_items(raw: Any) -> tuple[dict[str, int] | None, str]:
    """[{item, count}] -> {ITEM: count}, the same item added up; or why not."""
    if raw is None:
        return {}, ""
    if not isinstance(raw, list):
        return None, "expected an item list."
    out: dict[str, int] = {}
    for x in raw:
        if not isinstance(x, dict):
            return None, "each item must contain {item, count}."
        item = str(x.get("item") or "").strip().upper()
        try:
            count = int(x.get("count") or 0)
        except (TypeError, ValueError):
            count = 0
        if not item or count < 1:
            return None, f"invalid item: {x}."
        out[item] = out.get(item, 0) + count
    if len(out) > MAX_TERMS:
        return None, f"at most {MAX_TERMS} different items per side."
    if any(c > MAX_COUNT for c in out.values()):
        return None, f"at most {MAX_COUNT} units per item."
    return out, ""


async def appraise_deal(
    link: GameLink, args: dict[str, Any], labels: Mapping[str, str] | None = None
) -> ToolOutcome:
    npc, error = parse_items(args.get("npc_gives"))
    if npc is None:
        return ToolOutcome(error, "rejected")
    hero, error = parse_items(args.get("hero_gives"))
    if hero is None:
        return ToolOutcome(error, "rejected")
    if not (npc or hero):
        return ToolOutcome("Specify at least one item to appraise.", "rejected")

    items = sorted((npc.keys() | hero.keys()) - {GOLD})
    try:
        state = await link.story_state(items=items) if items else {}
    except (GameError, TimeoutError) as err:
        return ToolOutcome(f"Could not retrieve game prices ({err}).", "rejected")

    appraisal = format_appraisal(npc, hero, state.get("items", {}), state.get("item_values", {}), labels)
    return ToolOutcome(appraisal, "read")


@dataclass
class DealItemLookup:
    names: dict[str, str]
    values: dict[str, int]
    swaps: dict[str, str]
    day: int


def format_appraisal(
    npc: dict[str, int],
    hero: dict[str, int],
    names: dict[str, str],
    values: dict[str, int],
    labels: Mapping[str, str] | None = None,
) -> str:
    lines = []
    for side, quantities in (("From you", npc), ("From the hero", hero)):
        if not quantities:
            continue
        terms = []
        total = 0
        complete = True
        for item, count in quantities.items():
            if item == GOLD:
                terms.append(gold_text(count, "en"))
                total += count
                continue
            name = (labels or {}).get(script_symbol(item)) or names.get(item) or item
            value = values.get(item)
            if type(value) is not int:
                terms.append(f"{name} ×{count} (unknown price)")
                complete = False
                continue
            amount = value * count
            total += amount
            terms.append(f"{name} ×{count} at {value} gold = {amount} gold")
        subtotal = gold_text(total, "en") if complete else "unknown"
        lines.append(f"{side}: {', '.join(terms)}. Total: {subtotal}.")
    return "\n".join(lines)
