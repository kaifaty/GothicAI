"""LLM tool schemas and pure argument parsers for negotiated deals."""

from __future__ import annotations

from copy import deepcopy
from typing import Any

from .contracts import GOLD, MAX_COUNT, MAX_TASK_DAYS, MAX_TERMS, TEACH_KINDS
from .deal_items import ITEM_LIST, parse_items
from .deal_models import MAX_DAYS, PROPOSE_DEAL, WITHDRAW_DEAL
from .llm import Tool

_IDS = {"type": "array", "items": {"type": "string"}}
_TEACH = {
    "type": "array",
    "items": {
        "type": "object",
        "properties": {
            "what": {"type": "string", "enum": list(TEACH_KINDS)},
            "arg": {"type": "string", "description": "Script constant, empty for circle"},
            "count": {"type": "integer", "description": "Points, percent or circle number, otherwise 1"},
        },
        "required": ["what", "arg", "count"],
        "additionalProperties": False,
    },
}
_KILLS = {
    "type": "array",
    "items": {
        "type": "object",
        "properties": {
            "target": {
                "type": "string",
                "description": "Script symbol or name for an individual, GIL_… guild for a group",
            },
            "count": {"type": "integer", "description": "Number to kill, 1 for an individual"},
        },
        "required": ["target", "count"],
        "additionalProperties": False,
    },
}

_COVER_DESCRIPTION = (
    "To cover for the hero if questioned (cover), specify a crime you witnessed (crime), traces from "
    "today or yesterday (day from 'Time: day N'), or what you will say instead (vouch, up to 200 "
    "characters in the game's language). An empty vouch means you saw nothing. Supply at least one "
    "field. A vouch alone covers today. "
)
_TRUCE_DESCRIPTION = (
    "Bandits can offer a truce with their gang for 1–24 game hours. Ask for gold or items in "
    "hero_gives in exchange for truce. The truce starts when the hero accepts. "
)
_GATE_DESCRIPTION = (
    "At your gate post, you can grant passage (let_pass: true) in exchange for gold paid now. "
    "This must be the only exchange. Acceptance collects the gold and grants passage together. "
)
_SECRET_DESCRIPTION = (
    "Sell a secret you know about the hunt for the hero (secret): client_name for the client's name, "
    "client_place for the hideout. Ask for gold now in hero_gives, at or above the price in your "
    "bounty information. Once the hero accepts, reveal the purchased secret with tell_secret. "
)
_SECRETS = ("client_name", "client_place")

PROPOSE_TOOL = Tool(
    PROPOSE_DEAL,
    "Offer the hero a deal. The hero sees the terms and chooses whether to accept. Acceptance "
    "exchanges the items. Call again with revised terms to replace the previous offer. "
    "Before bargaining, check unit prices. Use appraise_deal to price the hero's goods and total "
    "both sides. Account for quantities and give an in-character reason for a discount or gift. "
    "Offer items from your inventory or stash (see the situation) in npc_gives. Ask for the hero's "
    f"items by script ID, using {GOLD} for gold. If unsure of an ID, guess the same kind "
    "(letter/document IDs for letters and books, misc IDs for miscellaneous items). "
    "The game can substitute a "
    "matching item from your quests that the hero carries. You do not know how much the hero has. "
    "Acceptance checks the goods, so you need not inspect them first. "
    "You can forgive a known lie or a deed against you (forgive), or promise silence about a lie "
    "or a deed you witnessed (silence). "
    + _COVER_DESCRIPTION
    + "Lend goods to be repaid by a deadline (hero_later), or accept repayment of an existing debt "
    "(repay). Lie and debt IDs are in the situation. To promise your own goods later, set npc_later "
    f"with items and the first day you will pay (from 'Time: day N', up to {MAX_DAYS} days ahead). "
    "For stolen goods, use the crime:… ID in repay and put all stolen goods or the agreed gold "
    "price in hero_gives to forgive the theft on payment. "
    "Give experience with npc_xp or teach with npc_teach at the cost of the hero's learning points. "
    "For attribute, use ATR_STRENGTH, ATR_DEXTERITY or ATR_MANA_MAX and count in points. For fight, "
    "use NPC_TALENT_1H, NPC_TALENT_2H, NPC_TALENT_BOW or NPC_TALENT_CROSSBOW and count in percent. "
    "For thief, use NPC_TALENT_PICKLOCK, NPC_TALENT_SNEAK, NPC_TALENT_PICKPOCKET or NPC_TALENT_ACROBAT. "
    "For circle, count is the magic circle (1–6). Use SPL_… for rune, POTION_… for alchemy, "
    "WEAPON_… for smith and TROPHY_… for trophy. The deal requires sufficient learning points. "
    "For a task, specify whom to kill by script symbol or name, or a species or group by guild "
    "Use a guild ID from the active world's guild list (for monsters or hostile factions). "
    "Specify any items to bring and a deadline "
    "in days (0 for none). Promise only a reward you can give: the game grants it when the hero "
    "next speaks to you after completing the task. "
    "You can guide the hero (lead), even for free. Once the hero accepts, you lead and the hero "
    "follows. Use a place ID from where or a place name. Guide the hero to public places or your "
    "own places, and only to the entrance of someone else's home. For a meeting (meet), set the "
    "place, game day (from 'Time: day N'), time and how many hours you will wait. The hero promises "
    "to attend, and you go there at the agreed time. "
    + _TRUCE_DESCRIPTION
    + _GATE_DESCRIPTION
    + _SECRET_DESCRIPTION
    + "Agree on the terms in conversation first, then make the offer and tell the hero what you "
    "are offering in the game's language. Use empty lists, zero numbers and empty strings for "
    "unused terms as specified below.",
    {
        "type": "object",
        "properties": {
            "npc_gives": {**ITEM_LIST, "description": "Items you give"},
            "hero_gives": {**ITEM_LIST, "description": "Items the hero gives now"},
            "let_pass": {"type": "boolean", "description": "Grant passage through the gate, otherwise false"},
            "forgive": {
                **_IDS,
                "description": "IDs of known lies or deeds against you that you forgive",
            },
            "silence": {**_IDS, "description": "IDs of lies or witnessed deeds you promise to keep secret"},
            "cover": {
                "type": ["object", "null"],
                "properties": {
                    "crime": {"type": ["string", "null"], "description": "ID of a deed you witnessed"},
                    "day": {
                        "type": ["integer", "null"],
                        "description": "Today or yesterday, using the day in 'Time: day N'",
                    },
                    "vouch": {
                        "type": ["string", "null"],
                        "description": (
                            "What you will say in the game's language, up to 200 characters. "
                            "Empty means you saw nothing"
                        ),
                    },
                },
                "required": ["crime", "day", "vouch"],
                "additionalProperties": False,
                "description": "Cover for the hero. Use null for unused fields, or null for no cover",
            },
            "hero_later": {
                "type": "array",
                "items": {
                    "type": "object",
                    "properties": {
                        "item": {
                            "type": "string",
                            "description": f"Item script ID, {GOLD} for gold",
                        },
                        "count": {"type": "integer", "description": "Quantity, at least 1"},
                        "days": {"type": "integer", "description": f"Days until due, 1–{MAX_DAYS}"},
                    },
                    "required": ["item", "count", "days"],
                    "additionalProperties": False,
                },
                "description": "Goods the hero owes you by the deadline",
            },
            "npc_later": {
                "type": ["object", "null"],
                "properties": {
                    "items": {**ITEM_LIST, "description": "Items you will give the hero later"},
                    "day": {"type": "integer", "description": "First game day you will pay, counting from 1"},
                },
                "required": ["items", "day"],
                "additionalProperties": False,
                "description": f"Your deferred payment, at most {MAX_DAYS} days ahead. Use null for none",
            },
            "repay": {
                **_IDS,
                "description": "Debt IDs the hero repays now. Amounts owed are included automatically. "
                "Do not repeat them in hero_gives. For theft, use the crime:… ID and put the stolen "
                "items or agreed gold price in hero_gives to forgive the theft",
            },
            "npc_xp": {"type": "integer", "description": "Experience you grant now, 0 for none"},
            "npc_teach": {**_TEACH, "description": "Skills you teach now using the hero's learning points"},
            "task": {
                "type": "object",
                "properties": {
                    "kill": {**_KILLS, "description": "Targets the hero must kill"},
                    "bring": {**ITEM_LIST, "description": "Items the hero must bring you"},
                    "days": {"type": "integer", "description": "Deadline in days, 0 for none"},
                },
                "required": ["kill", "bring", "days"],
                "additionalProperties": False,
                "description": "Task for the hero. Use empty lists for no task",
            },
            "reward": {
                "type": "object",
                "properties": {
                    "npc_gives": {**ITEM_LIST, "description": "Items you will give"},
                    "xp": {"type": "integer", "description": "Experience, 0 for none"},
                    "teach": {**_TEACH, "description": "Skills you will teach"},
                },
                "required": ["npc_gives", "xp", "teach"],
                "additionalProperties": False,
                "description": "Reward for completing the task. Leave empty if there is no task",
            },
            "lead": {
                "type": "string",
                "description": "Place ID or name where you will guide the hero, empty for none",
            },
            "meet": {
                "type": "object",
                "properties": {
                    "where": {
                        "type": "string",
                        "description": "Place ID or name, empty for no meeting",
                    },
                    "day": {"type": "integer", "description": "Game day from 'Time: day N'"},
                    "hour": {"type": "integer", "description": "Hour, 0–23"},
                    "minute": {"type": "integer", "description": "Minute, 0–59"},
                    "hours": {"type": "integer", "description": "Hours to wait there, 1–4"},
                },
                "required": ["where", "day", "hour", "minute", "hours"],
                "additionalProperties": False,
                "description": "Meeting with the hero. For no meeting, leave where empty and use zeros",
            },
            "truce": {
                "type": ["object", "null"],
                "properties": {"hours": {"type": "integer", "minimum": 1, "maximum": 24}},
                "required": ["hours"],
                "additionalProperties": False,
                "description": "Bandits only: truce with your gang for 1–24 game hours. Otherwise null",
            },
            "secret": {
                "type": "string",
                "enum": ["", *_SECRETS],
                "description": "Secret to sell, empty for none",
            },
        },
        "required": [
            "npc_gives",
            "hero_gives",
            "let_pass",
            "forgive",
            "silence",
            "cover",
            "hero_later",
            "npc_later",
            "repay",
            "npc_xp",
            "npc_teach",
            "task",
            "reward",
            "lead",
            "meet",
            "truce",
            "secret",
        ],
        "additionalProperties": False,
    },
)

_NO_COVER_PARAMETERS = deepcopy(PROPOSE_TOOL.parameters)
del _NO_COVER_PARAMETERS["properties"]["cover"]
_NO_COVER_PARAMETERS["required"].remove("cover")
NO_COVER_TOOL = Tool(
    PROPOSE_DEAL, PROPOSE_TOOL.description.replace(_COVER_DESCRIPTION, ""), _NO_COVER_PARAMETERS
)

_NO_GATES_PARAMETERS = deepcopy(PROPOSE_TOOL.parameters)
del _NO_GATES_PARAMETERS["properties"]["let_pass"]
_NO_GATES_PARAMETERS["required"].remove("let_pass")
NO_GATES_TOOL = Tool(
    PROPOSE_DEAL, PROPOSE_TOOL.description.replace(_GATE_DESCRIPTION, ""), _NO_GATES_PARAMETERS
)
_NO_COVER_NO_GATES_PARAMETERS = deepcopy(_NO_GATES_PARAMETERS)
del _NO_COVER_NO_GATES_PARAMETERS["properties"]["cover"]
_NO_COVER_NO_GATES_PARAMETERS["required"].remove("cover")
NO_COVER_NO_GATES_TOOL = Tool(
    PROPOSE_DEAL, NO_GATES_TOOL.description.replace(_COVER_DESCRIPTION, ""), _NO_COVER_NO_GATES_PARAMETERS
)

_NO_TRUCE_TOOLS = {}
for _tool in (PROPOSE_TOOL, NO_COVER_TOOL, NO_GATES_TOOL, NO_COVER_NO_GATES_TOOL):
    _parameters = deepcopy(_tool.parameters)
    del _parameters["properties"]["truce"]
    _parameters["required"].remove("truce")
    _NO_TRUCE_TOOLS[_tool.description] = Tool(
        PROPOSE_DEAL, _tool.description.replace(_TRUCE_DESCRIPTION, ""), _parameters
    )

_NO_SECRET_TOOLS = {}
for _tool in (
    PROPOSE_TOOL,
    NO_COVER_TOOL,
    NO_GATES_TOOL,
    NO_COVER_NO_GATES_TOOL,
    *_NO_TRUCE_TOOLS.values(),
):
    _parameters = deepcopy(_tool.parameters)
    del _parameters["properties"]["secret"]
    _parameters["required"].remove("secret")
    _NO_SECRET_TOOLS[_tool.description] = Tool(
        PROPOSE_DEAL, _tool.description.replace(_SECRET_DESCRIPTION, ""), _parameters
    )

WITHDRAW_TOOL = Tool(
    WITHDRAW_DEAL,
    "Withdraw your offer if you change your mind or the conversation moves on.",
    {"type": "object", "properties": {}, "required": [], "additionalProperties": False},
)


def _tool_for_currency(tool: Tool, currency: str) -> Tool:
    if currency == GOLD:
        return tool
    params = deepcopy(tool.parameters)
    try:
        item_prop = params["properties"]["hero_later"]["items"]["properties"]["item"]
        item_prop["description"] = f"Item script ID, {currency} for gold"
    except (KeyError, TypeError):
        pass
    return Tool(
        tool.name,
        tool.description.replace(f"using {GOLD} for gold", f"using {currency} for gold"),
        params,
    )


def _parse_xp(raw: Any) -> tuple[int | None, str]:
    try:
        xp = int(raw or 0)
    except (TypeError, ValueError):
        return None, f"experience must be a number: {raw}."
    if not 0 <= xp <= MAX_COUNT:
        return None, f"experience must be from 0 to {MAX_COUNT}."
    return xp, ""


def _parse_days(raw: Any) -> tuple[int | None, str]:
    try:
        days = int(raw or 0)
    except (TypeError, ValueError):
        return None, f"deadline must be a number of days: {raw}."
    if not 0 <= days <= MAX_TASK_DAYS:
        return None, f"task deadline must be from 1 to {MAX_TASK_DAYS} days, or 0 for none."
    return days, ""


def _parse_later(raw: Any) -> tuple[list[tuple[str, int, int]] | None, str]:
    """[{item, count, days}] -> [(ITEM, count, days)]; or why not."""
    out = []
    for x in raw or []:
        if not isinstance(x, dict):
            return None, "each debt must contain {item, count, days}."
        got, why = parse_items([{"item": x.get("item"), "count": x.get("count")}])
        if got is None:
            return None, why
        try:
            days = int(x.get("days") or 0)
        except (TypeError, ValueError):
            days = 0
        if not 1 <= days <= MAX_DAYS:
            return None, f"debt is due in 1 to {MAX_DAYS} days."
        ((item, count),) = got.items()
        out.append((item, count, days))
    if len(out) > MAX_TERMS:
        return None, f"at most {MAX_TERMS} debts are allowed."
    return out, ""


def _parse_npc_later(raw: Any) -> tuple[tuple[dict[str, int], int] | None, str]:
    if raw is None:
        return None, ""
    if not isinstance(raw, dict) or set(raw) - {"items", "day"}:
        return None, "npc_later must contain {items, day}."
    items, why = parse_items(raw.get("items"))
    if items is None:
        return None, f"npc_later — {why}"
    if not items:
        return None, "npc_later requires at least one item."
    try:
        day = int(raw.get("day") or 0)
    except (TypeError, ValueError):
        day = 0
    if day < 1:
        return None, "npc_later.day must be at least 1."
    return (items, day - 1), ""
