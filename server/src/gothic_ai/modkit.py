"""Modkit Phase 3 projection on the AI server: catalog, facts, quests and save-branched context.

Listens to `mod_catalog`, `mod_fact`, `session` and `saved` from the game bridge (protocol v66)
and exposes a `TurnExtension` so AI-NPCs know about modded items, quests, reputations and facts.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass, field
from typing import TYPE_CHECKING

from .llm import Tool, ToolCall
from .protocol import (
    GameMessage,
    InventoryItem,
    ModCatalog,
    ModFact,
    ModFactEntry,
    ModFactionSnap,
    ModInfoSnap,
    ModItemDefSnap,
    ModQuestSnap,
    ModRecipeDefSnap,
    Saved,
    Session,
    Snapshot,
)
from .turn import ToolOutcome

if TYPE_CHECKING:
    from .dialogue import Conversation, DialogueManager
    from .game import GameLink

log = logging.getLogger("gothic_ai.modkit")

_MAX_FACTS = 256


@dataclass
class _BranchSnapshot:
    quests: dict[str, ModQuestSnap] = field(default_factory=dict)
    factions: dict[str, ModFactionSnap] = field(default_factory=dict)
    facts: list[ModFactEntry] = field(default_factory=list)


def _format_item_props(item: InventoryItem) -> str:
    parts: list[str] = []
    if item.props is not None:
        if item.props.quality is not None:
            parts.append(f"качество {round(item.props.quality * 100)}%")
        if item.props.temperature is not None:
            parts.append(f"температура {round(item.props.temperature)}°")
        if item.props.durability is not None and item.props.max_durability:
            parts.append(f"прочность {round(item.props.durability)}/{round(item.props.max_durability)}")
    if item.equipped:
        parts.append("экипировано")
    return ", ".join(parts)


class ModDesk:
    """TurnExtension projecting active Modkit catalog, quests, reputation and facts into NPC context."""

    all_tools: tuple[Tool, ...] = ()

    def __init__(self, link: GameLink) -> None:
        self.link = link
        self.mods: dict[str, ModInfoSnap] = {}
        self.items: dict[str, ModItemDefSnap] = {}
        self.recipes: dict[str, ModRecipeDefSnap] = {}
        self.quests: dict[str, ModQuestSnap] = {}
        self.factions: dict[str, ModFactionSnap] = {}
        self.facts: list[ModFactEntry] = []
        self._checkpoints: dict[tuple[str, int], _BranchSnapshot] = {}
        link.listeners.append(self.on_message)

    def on_message(self, msg: GameMessage) -> None:
        match msg:
            case ModCatalog():
                self._apply_catalog(msg)
            case ModFact():
                self._record_fact(
                    ModFactEntry(
                        fact_id=msg.fact_id,
                        mod=msg.mod,
                        scope=msg.scope,
                        subject=msg.subject,
                        text=msg.text,
                        tags=list(msg.tags),
                        t=msg.t,
                    )
                )
            case Saved():
                self._checkpoints[(msg.branch, msg.seq)] = _BranchSnapshot(
                    quests=dict(self.quests),
                    factions=dict(self.factions),
                    facts=list(self.facts),
                )
            case Session():
                if msg.parent is not None:
                    snap = self._checkpoints.get((msg.parent, msg.parent_seq))
                    if snap is not None:
                        self.quests = dict(snap.quests)
                        self.factions = dict(snap.factions)
                        self.facts = list(snap.facts)
                    else:
                        self.quests.clear()
                        self.factions.clear()
                        self.facts.clear()
                elif msg.reason != "connect":
                    self.quests.clear()
                    self.factions.clear()
                    self.facts.clear()

    def _apply_catalog(self, cat: ModCatalog) -> None:
        self.mods = {m.id: m for m in cat.mods}
        self.items = {it.id: it for it in cat.items}
        self.recipes = {r.id: r for r in cat.recipes}
        self.quests = {q.id: q for q in cat.quests}
        self.factions = {f.id: f for f in cat.factions}
        self.facts = list(cat.facts[-_MAX_FACTS:])
        log.info(
            "mod_catalog: %d mod(s), %d item(s), %d recipe(s), %d quest(s), %d fact(s)",
            len(self.mods),
            len(self.items),
            len(self.recipes),
            len(self.quests),
            len(self.facts),
        )

    def _record_fact(self, entry: ModFactEntry) -> None:
        for i, existing in enumerate(self.facts):
            if entry.fact_id and existing.fact_id == entry.fact_id:
                self.facts[i] = entry
                return
        self.facts.append(entry)
        if len(self.facts) > _MAX_FACTS:
            del self.facts[: len(self.facts) - _MAX_FACTS]

    def has_data(self) -> bool:
        return bool(self.mods or self.quests or self.facts or self.factions)

    def facts_for_npc(self, npc: str) -> list[ModFactEntry]:
        npc_upper = npc.upper()
        out: list[ModFactEntry] = []
        for fact in self.facts:
            scope = fact.scope.lower()
            if scope == "global" or scope == "faction":
                out.append(fact)
            elif scope == "npc" and (not fact.subject or fact.subject.upper() == npc_upper):
                out.append(fact)
        return out

    async def prepare(self, npc: str) -> None:
        return None

    def tools(self, npc: str) -> list[Tool]:
        return []

    async def handle(
        self,
        dialogue: DialogueManager,
        conv: Conversation,
        call: ToolCall,
        snap: Snapshot | None,
    ) -> ToolOutcome | None:
        return None

    def situation(self, npc: str) -> str | None:
        lines: list[str] = []

        # 1. Hero's modded / custom-property gear visible in the latest snapshot
        snap = self.link.snapshots.get(npc)
        if snap is not None and snap.player is not None and snap.player.mod_items:
            gear_parts: list[str] = []
            for item in snap.player.mod_items[:8]:
                meta = _format_item_props(item)
                cid = item.canonical_id or item.item
                arch = self.items.get(cid)
                label = item.name or (arch.name if arch else cid)
                if item.count > 1:
                    label = f"{label} ×{item.count}"
                if meta:
                    label = f"{label} ({meta})"
                if arch is not None and arch.description:
                    label = f"{label} — {arch.description}"
                gear_parts.append(label)
            if gear_parts:
                lines.append("Особые предметы героя: " + "; ".join(gear_parts))

        # 2. Active/completed mod quests
        active_quests = [q for q in self.quests.values() if q.status != "none"]
        if active_quests:
            q_parts: list[str] = []
            for q in active_quests[:6]:
                tail = f" — {q.entries[-1]}" if q.entries else (f" — {q.summary}" if q.summary else "")
                q_parts.append(f"«{q.title or q.id}» [{q.status}]{tail}")
            lines.append("Задания модов: " + "; ".join(q_parts))

        # 3. Non-zero faction reputations
        reps = [f for f in self.factions.values() if f.reputation != 0]
        if reps:
            r_parts = [f"{f.name or f.id}: {f.reputation:+d}" for f in reps[:6]]
            lines.append("Репутация героя: " + ", ".join(r_parts))

        # 4. Structured mod facts relevant to this NPC
        npc_facts = self.facts_for_npc(npc)
        if npc_facts:
            lines.append("Известные события: " + " ".join(f.text for f in npc_facts[-8:]))

        return "\n".join(lines) if lines else None

    def recall(self, npc: str, query: str) -> str | None:
        q = query.strip().lower()
        if not q:
            return None
        hits: list[str] = []
        for item in self.items.values():
            hay = " ".join((item.id, item.name, item.description, *item.ai_tags)).lower()
            if q in hay:
                hits.append(f"Предмет {item.name} ({item.id}): {item.description} (цена {item.value})")
        for quest in self.quests.values():
            hay = " ".join((quest.id, quest.title, quest.summary, *quest.entries)).lower()
            if q in hay:
                detail = quest.entries[-1] if quest.entries else quest.summary
                hits.append(f"Задание «{quest.title}» ({quest.status}): {detail}")
        for fact in self.facts_for_npc(npc):
            hay = " ".join((fact.fact_id, fact.text, *fact.tags)).lower()
            if q in hay:
                hits.append(f"Факт: {fact.text}")
        return "\n".join(hits[:6]) if hits else None
