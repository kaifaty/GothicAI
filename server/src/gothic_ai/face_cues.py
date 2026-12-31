"""Decide whether a code-backed lie briefly reveals the speaker's real feeling."""

from __future__ import annotations

import logging
import random
import zlib
from typing import TYPE_CHECKING

from .protocol import Mood, SayLeak

if TYPE_CHECKING:
    from .dialogue import DialogueManager

log = logging.getLogger(__name__)


def _stakes(dialogue: DialogueManager, npc: str) -> float:
    # Imported here because the extensions themselves use DialogueManager.
    from .bounty import Bounty
    from .deals import Deals
    from .npc_cheat import dishonest_intents
    from .witnesses import Witnesses

    stakes = 0.0
    for extension in dialogue.extensions:
        if isinstance(extension, Witnesses) and extension.cover_enabled:
            stakes = max(stakes, extension.cover_stakes(npc))
        elif isinstance(extension, Bounty):
            tier = extension.tier(npc)
            if tier and any(not extension.revealed(npc, secret) for secret in tier["secrets"]):
                stakes = 1.5
        elif isinstance(extension, Deals) and extension.cheat:
            if any(
                fact.get("npc") == npc and fact.get("keeps") is False
                for fact in dishonest_intents(extension.chronicle, npc)
            ):
                stakes = max(stakes, 1.0)
    return stakes


def choose_leak(
    dialogue: DialogueManager, npc: str, line: str, felt: Mood, word: int,
) -> SayLeak | None:
    """One reproducible trial per line, only for deception the server knows about. `--debug-leak` (a debug
    flag for filming the leak) skips the trial: every felt tag leaks, on its half or the drawn one."""
    npc = npc.upper()
    if dialogue.debug_leak is not None:
        rng = random.Random(zlib.crc32(f"{npc}:{line}".encode()))
        half = rng.choice(("upper", "lower")) if dialogue.debug_leak == "any" else dialogue.debug_leak
        log.info("%s %s: debug leak %s:%s at word %d", npc, line, felt, half, word)
        return SayLeak(felt=felt, half=half, word=word)
    stakes = _stakes(dialogue, npc)
    if not stakes:
        log.debug("%s %s: discarded felt tag without known deception", npc, line)
        return None
    card = dialogue.personas.cards.get(npc)
    skill = card.lie_skill if card is not None else None
    if skill is None:
        skill = 0.5 if dialogue.guild_of(npc) == 9 else 0.3
    probability = min(0.6, 0.4 * (1 - skill) * stakes)
    rng = random.Random(zlib.crc32(f"{npc}:{line}".encode()))
    if rng.random() >= probability:
        return None
    return SayLeak(felt=felt, half=rng.choice(("upper", "lower")), word=word)
