"""Shared tools for changing a quest giver's terms."""

from .llm import Tool

AMEND = "amend_quest"
DROP = "drop_quest"

_QUEST_ARG = {
    "type": "object",
    "properties": {
        "quest": {"type": "string", "description": "Quest ID from the situation, e.g. MIS_LOBART_RUEBEN"}
    },
    "required": ["quest"],
    "additionalProperties": False,
}
AMEND_TOOL = Tool(
    AMEND,
    "Waive a listed quest requirement as soon as you decide it no longer matters. You may have spared a "
    "target, reached an agreement, or received enough goods. Waiving a requirement leaves the world as it "
    "is: a spared target stays alive.",
    {
        **_QUEST_ARG,
        "properties": {
            **_QUEST_ARG["properties"],
            "drop": {"type": "array", "items": {"type": "string"}, "minItems": 1},
            "why": {"type": "string", "description": "Why you are waiving these requirements"},
        },
        "required": ["quest", "drop", "why"],
    },
)
DROP_TOOL = Tool(
    DROP,
    "Cancel your quest when you have changed your mind or the need has passed. The quest closes without a "
    "reward. Express anger through your attitude rather than cancelling a quest as punishment.",
    {
        **_QUEST_ARG,
        "properties": {
            **_QUEST_ARG["properties"],
            "why": {"type": "string", "description": "Why the quest is no longer needed"},
        },
        "required": ["quest", "why"],
    },
)
