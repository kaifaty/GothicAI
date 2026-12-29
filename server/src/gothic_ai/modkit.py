"""Modkit Phase 3 + M8e ModDesk v2 projection on the AI server.

Listens to `mod_catalog`, `mod_fact`, `session` and `saved` from the game bridge (protocol v66)
and exposes an active `TurnExtension`:
- projects modded items, quests, reputations and facts into NPC context;
- loads mod-declared conversational tools from `WorldPack.mod_tools` (`<game|mod>/ai/tools.json`),
  offers them to matching NPCs via `tools(npc)` and executes declarative effects (facts, quests,
  reputation deltas, intent updates, memory notes, item transfers) or custom callbacks via `handle(...)`
  with full save-branch checkpoint/rewind support.
"""

from __future__ import annotations

import copy
import inspect
import logging
from collections.abc import Awaitable, Callable, Mapping, Sequence
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any

from .chronicle import Chronicle
from .game import GameError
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
    from .journal import Journal
    from .worldpack import WorldPack

log = logging.getLogger("gothic_ai.modkit")

_MAX_FACTS = 256
_DEFAULT_CHRONICLE_FACTS = Chronicle.facts
_DEFAULT_CHRONICLE_ENTRIES_SINCE = Chronicle.entries_since


def _can_index(chronicle: Any) -> bool:
    return (
        isinstance(chronicle, Chronicle)
        and getattr(type(chronicle), "facts", None) is _DEFAULT_CHRONICLE_FACTS
        and getattr(type(chronicle), "entries_since", None) is _DEFAULT_CHRONICLE_ENTRIES_SINCE
    )


class _SafeFormatDict(dict[str, Any]):
    def __missing__(self, key: str) -> str:
        return "{" + key + "}"


def _render_template(template: str, ctx: Mapping[str, Any]) -> str:
    if not template or "{" not in template:
        return template
    return template.format_map(_SafeFormatDict(ctx))


@dataclass(frozen=True)
class ModToolSpec:
    name: str
    description: str
    parameters: dict[str, Any]
    npcs: tuple[str, ...] = ()
    tags: tuple[str, ...] = ()
    effects: tuple[dict[str, Any], ...] = ()
    response: str = "Done."
    once: bool = False
    mod: str = ""

    def to_tool(self) -> Tool:
        return Tool(self.name, self.description, copy.deepcopy(self.parameters))


def parse_mod_tools(raw_tools: Sequence[Mapping[str, Any]] | None) -> dict[str, ModToolSpec]:
    if not raw_tools:
        return {}
    out: dict[str, ModToolSpec] = {}
    for raw in raw_tools:
        if not isinstance(raw, Mapping):
            continue
        name = str(raw.get("name", "")).strip()
        if not name:
            continue
        desc = str(raw.get("description", "")).strip() or f"Mod action {name}"
        params_raw = raw.get("parameters")
        if isinstance(params_raw, Mapping):
            params = copy.deepcopy(dict(params_raw))
        else:
            params = {"type": "object", "properties": {}, "additionalProperties": False}
        npcs = tuple(str(n).upper() for n in (raw.get("npcs") or ()) if str(n).strip())
        tags = tuple(str(t) for t in (raw.get("tags") or ()) if str(t).strip())
        effects_raw = raw.get("effects") or ()
        effects = tuple(copy.deepcopy(dict(e)) for e in effects_raw if isinstance(e, Mapping))
        out[name] = ModToolSpec(
            name=name,
            description=desc,
            parameters=params,
            npcs=npcs,
            tags=tags,
            effects=effects,
            response=str(raw.get("response") or "Done."),
            once=bool(raw.get("once", False)),
            mod=str(raw.get("mod", "")),
        )
    return out


@dataclass
class _BranchSnapshot:
    quests: dict[str, ModQuestSnap] = field(default_factory=dict)
    factions: dict[str, ModFactionSnap] = field(default_factory=dict)
    facts: list[ModFactEntry] = field(default_factory=list)
    used_once: set[tuple[str, str]] = field(default_factory=set)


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


ToolCallCallback = Callable[
    [ModToolSpec, "DialogueManager", "Conversation", ToolCall, Snapshot | None],
    ToolOutcome | None | Awaitable[ToolOutcome | None],
]


def make_engine_tool_dispatcher(link: GameLink) -> ToolCallCallback:
    """Create a `ModDesk` callback that dispatches `ai.tool_call` to the engine via `story_effect`."""

    async def _dispatch(
        spec: ModToolSpec,
        dialogue: DialogueManager,
        conv: Conversation,
        call: ToolCall,
        snap: Snapshot | None,
    ) -> ToolOutcome | None:
        del dialogue, snap
        fn = getattr(link, "mod_tool_call", None)
        if not callable(fn):
            return None
        try:
            res = fn(conv.npc, spec.name, call.arguments or {})
            if inspect.isawaitable(res):
                res = await res
        except (GameError, TimeoutError, OSError) as err:
            log.warning("modkit: ai.tool_call %s for %s failed: %s", spec.name, conv.npc, err)
            return ToolOutcome(f"Mod tool {spec.name} failed: {err}", "rejected")
        if not isinstance(res, Mapping) or not res.get("handled"):
            return None
        ok = bool(res.get("ok", True))
        msg = str(res.get("response") or "").strip()
        if not msg:
            ctx: dict[str, Any] = {
                "npc": conv.npc,
                "name": conv.persona.name,
                **{str(k): v for k, v in (call.arguments or {}).items()},
            }
            msg = _render_template(spec.response, ctx) if ok else "Action declined."
        return ToolOutcome(msg, "accepted" if ok else "rejected")

    return _dispatch


class ModDesk:
    """TurnExtension projecting active Modkit catalog, quests, reputation, facts, and mod tools."""

    def __init__(
        self,
        link: GameLink,
        *,
        world_pack: WorldPack | None = None,
        tools: Sequence[Mapping[str, Any]] | None = None,
        journal: Journal | None = None,
        chronicle: Chronicle | None = None,
        on_tool_call: ToolCallCallback | None = None,
    ) -> None:
        self.link = link
        self.journal = journal
        self.chronicle = chronicle
        self.on_tool_call = on_tool_call
        self.mods: dict[str, ModInfoSnap] = {}
        self.items: dict[str, ModItemDefSnap] = {}
        self.recipes: dict[str, ModRecipeDefSnap] = {}
        self.quests: dict[str, ModQuestSnap] = {}
        self.factions: dict[str, ModFactionSnap] = {}
        self.facts: list[ModFactEntry] = []
        self._base_quests: dict[str, ModQuestSnap] = {}
        self._base_factions: dict[str, ModFactionSnap] = {}
        self._base_facts: list[ModFactEntry] = []
        self._used_once: set[tuple[str, str]] = set()
        self._checkpoints: dict[tuple[str, int], _BranchSnapshot] = {}
        self._synced_branch: str | None = None
        self._synced_seq: int = 0
        self._synced_fact_count: int = 0

        raw_tools: Sequence[Mapping[str, Any]] = (
            tools if tools is not None else (world_pack.mod_tools if world_pack is not None else ())
        )
        self._tool_specs: dict[str, ModToolSpec] = parse_mod_tools(raw_tools)
        self.all_tools: tuple[Tool, ...] = tuple(spec.to_tool() for spec in self._tool_specs.values())
        link.listeners.append(self.on_message)

    def _apply_chronicle_fact(self, fact: Mapping[str, Any]) -> None:
        kind = fact.get("fact")
        if kind == "mod_tool_once":
            npc = str(fact.get("npc", "")).upper()
            tool = str(fact.get("tool", ""))
            if npc and tool:
                self._used_once.add((npc, tool))
        elif kind == "mod_desk_effect":
            self._replay_persisted_effect(fact)

    def _reset_synced_state(self) -> None:
        self.quests = copy.deepcopy(self._base_quests)
        self.factions = copy.deepcopy(self._base_factions)
        self.facts = list(self._base_facts)
        self._used_once.clear()

    def _sync_from_chronicle(self, *, force: bool = False) -> None:
        """Rehydrate branch-backed ModDesk v2 state from Chronicle/MemoryStore (survives restarts)."""
        if self.chronicle is None:
            return
        branch = self.chronicle.branch
        if branch is None:
            return
        if _can_index(self.chronicle):
            if force or branch != self._synced_branch:
                self._synced_branch = branch
                self._synced_seq = 0
                self._reset_synced_state()
            cur_branch, head, entries = self.chronicle.entries_since(self._synced_seq)
            if cur_branch != self._synced_branch or head < self._synced_seq:
                self._synced_branch = cur_branch
                self._synced_seq = 0
                self._reset_synced_state()
                cur_branch, head, entries = self.chronicle.entries_since(0)
                self._synced_branch = cur_branch
            if entries:
                try:
                    for _, fact in entries:
                        self._apply_chronicle_fact(fact)
                except BaseException:
                    self._synced_branch = None
                    self._synced_seq = 0
                    self._reset_synced_state()
                    raise
            self._synced_seq = head
            return
        entries_list = self.chronicle.facts()
        if not force and branch == self._synced_branch and len(entries_list) == self._synced_fact_count:
            return
        self._synced_branch = branch
        self._synced_fact_count = len(entries_list)
        self._reset_synced_state()
        for fact in entries_list:
            self._apply_chronicle_fact(fact)

    def _persist_chronicle_fact(self, rec: dict[str, Any]) -> None:
        if self.chronicle is not None and self.chronicle.branch is not None:
            if _can_index(self.chronicle):
                self._sync_from_chronicle()
                self.chronicle.record(rec)
                self._sync_from_chronicle()
                return
            self._apply_chronicle_fact(rec)
            self.chronicle.record(rec)
            self._synced_fact_count = len(self.chronicle.facts())
            return
        self._apply_chronicle_fact(rec)

    def _replay_persisted_effect(self, rec: Mapping[str, Any]) -> None:
        op = str(rec.get("op", "")).lower()
        if op == "fact":
            text = str(rec.get("text", "")).strip()
            if not text:
                return
            self._record_fact(
                ModFactEntry(
                    fact_id=str(rec.get("fact_id", "")),
                    mod=str(rec.get("mod", "modkit")),
                    scope=str(rec.get("scope", "global")),
                    subject=str(rec.get("subject", "")),
                    text=text,
                    tags=[str(t) for t in (rec.get("tags") or ())],
                    t=int(rec.get("t", 0)),
                )
            )
        elif op == "quest":
            qid = str(rec.get("id", "")).strip()
            if not qid:
                return
            existing = self.quests.get(qid)
            entries = list(existing.entries) if existing is not None else []
            entry = str(rec.get("entry", "")).strip()
            if entry:
                entries.append(entry)
            self.quests[qid] = ModQuestSnap(
                id=qid,
                title=str(rec.get("title", existing.title if existing else qid)),
                status=str(rec.get("status", existing.status if existing else "running")),
                summary=str(rec.get("summary", existing.summary if existing else "")),
                entries=entries,
            )
        elif op == "reputation":
            fid = str(rec.get("faction", "")).strip()
            if not fid:
                return
            delta = int(rec.get("delta", 0))
            existing_f = self.factions.get(fid)
            if existing_f is not None:
                self.factions[fid] = ModFactionSnap(
                    id=existing_f.id,
                    name=existing_f.name,
                    reputation=existing_f.reputation + delta,
                )
            else:
                self.factions[fid] = ModFactionSnap(
                    id=fid,
                    name=str(rec.get("name", fid)),
                    reputation=delta,
                )

    def _mark_used_once(self, npc_upper: str, tool_name: str) -> None:
        if self.chronicle is not None and self.chronicle.branch is not None:
            self._persist_chronicle_fact({"fact": "mod_tool_once", "npc": npc_upper, "tool": tool_name})
        self._used_once.add((npc_upper, tool_name))

    def on_message(self, msg: GameMessage) -> None:
        match msg:
            case ModCatalog():
                self._apply_catalog(msg)
            case ModFact():
                entry = ModFactEntry(
                    fact_id=msg.fact_id,
                    mod=msg.mod,
                    scope=msg.scope,
                    subject=msg.subject,
                    text=msg.text,
                    tags=list(msg.tags),
                    t=msg.t,
                )
                self._record_fact(entry)
                self._record_fact(entry, target=self._base_facts)
            case Saved():
                self._checkpoints[(msg.branch, msg.seq)] = _BranchSnapshot(
                    quests=copy.deepcopy(self._base_quests if self.chronicle is not None else self.quests),
                    factions=copy.deepcopy(
                        self._base_factions if self.chronicle is not None else self.factions
                    ),
                    facts=list(self._base_facts if self.chronicle is not None else self.facts),
                    used_once=set(self._used_once),
                )
            case Session():
                if msg.parent is not None:
                    snap = self._checkpoints.get((msg.parent, msg.parent_seq))
                    if snap is not None:
                        self._base_quests = copy.deepcopy(snap.quests)
                        self._base_factions = copy.deepcopy(snap.factions)
                        self._base_facts = list(snap.facts)
                        self.quests = copy.deepcopy(snap.quests)
                        self.factions = copy.deepcopy(snap.factions)
                        self.facts = list(snap.facts)
                        self._used_once = set(snap.used_once)
                    else:
                        self._base_quests.clear()
                        self._base_factions.clear()
                        self._base_facts.clear()
                        self.quests.clear()
                        self.factions.clear()
                        self.facts.clear()
                        self._used_once.clear()
                elif msg.reason != "connect":
                    self._base_quests.clear()
                    self._base_factions.clear()
                    self._base_facts.clear()
                    self.quests.clear()
                    self.factions.clear()
                    self.facts.clear()
                    self._used_once.clear()
                if self.chronicle is not None:
                    self._synced_branch = None
                    self._synced_seq = 0
                    self._synced_fact_count = 0
                    self._sync_from_chronicle(force=True)

    def _apply_catalog(self, cat: ModCatalog) -> None:
        self.mods = {m.id: m for m in cat.mods}
        self.items = {it.id: it for it in cat.items}
        self.recipes = {r.id: r for r in cat.recipes}
        self._base_quests = {q.id: q for q in cat.quests}
        self._base_factions = {f.id: f for f in cat.factions}
        self._base_facts = list(cat.facts[-_MAX_FACTS:])
        self.quests = copy.deepcopy(self._base_quests)
        self.factions = copy.deepcopy(self._base_factions)
        self.facts = list(self._base_facts)
        if self.chronicle is not None:
            self._sync_from_chronicle(force=True)
        log.info(
            "mod_catalog: %d mod(s), %d item(s), %d recipe(s), %d quest(s), %d fact(s)",
            len(self.mods),
            len(self.items),
            len(self.recipes),
            len(self.quests),
            len(self.facts),
        )

    def _record_fact(
        self,
        entry: ModFactEntry,
        *,
        target: list[ModFactEntry] | None = None,
    ) -> None:
        buf = self.facts if target is None else target
        for i, existing in enumerate(buf):
            if entry.fact_id and existing.fact_id == entry.fact_id:
                buf[i] = entry
                return
        buf.append(entry)
        if len(buf) > _MAX_FACTS:
            del buf[: len(buf) - _MAX_FACTS]

    def has_data(self) -> bool:
        return bool(self.mods or self.quests or self.facts or self.factions or self._tool_specs)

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
        if not self._tool_specs:
            return []
        self._sync_from_chronicle()
        npc_upper = npc.upper()
        offered: list[Tool] = []
        for spec in self._tool_specs.values():
            if spec.npcs and npc_upper not in spec.npcs:
                continue
            if spec.once and (npc_upper, spec.name) in self._used_once:
                continue
            offered.append(spec.to_tool())
        return offered

    async def handle(
        self,
        dialogue: DialogueManager,
        conv: Conversation,
        call: ToolCall,
        snap: Snapshot | None,
    ) -> ToolOutcome | None:
        spec = self._tool_specs.get(call.name)
        if spec is None:
            return None
        self._sync_from_chronicle()
        npc_upper = conv.npc.upper()
        if spec.npcs and npc_upper not in spec.npcs:
            return ToolOutcome("This action is not available to you.", "rejected")
        if spec.once and (npc_upper, spec.name) in self._used_once:
            return ToolOutcome("You already did that.", "ignored")

        if self.on_tool_call is not None:
            result = self.on_tool_call(spec, dialogue, conv, call, snap)
            if inspect.isawaitable(result):
                result = await result
            if result is not None:
                if spec.once and result.status == "accepted":
                    self._mark_used_once(npc_upper, spec.name)
                return result

        ctx: dict[str, Any] = {
            "npc": conv.npc,
            "name": conv.persona.name,
            **{str(k): v for k, v in (call.arguments or {}).items()},
        }
        err = await self._apply_effects(spec, dialogue, conv, ctx, snap)
        if err is not None:
            return ToolOutcome(err, "rejected")
        if spec.once:
            self._mark_used_once(npc_upper, spec.name)
        if self.journal is not None:
            self.journal.add(
                "mod_tool",
                tool=spec.name,
                npc=conv.npc,
                name=conv.persona.name,
                args=dict(call.arguments or {}),
            )
        return ToolOutcome(_render_template(spec.response, ctx), "accepted")

    async def _apply_effects(
        self,
        spec: ModToolSpec,
        dialogue: DialogueManager,
        conv: Conversation,
        ctx: Mapping[str, Any],
        snap: Snapshot | None,
    ) -> str | None:
        now_t = snap.t if snap is not None else 0
        for eff in spec.effects:
            if str(eff.get("do", "")).lower() != "give_item":
                continue
            item = _render_template(str(eff.get("item", "")), ctx).strip()
            count = min(100, max(1, int(eff.get("count", 1))))
            if not item:
                continue
            story_effect_fn = getattr(self.link, "story_effect", None)
            if not callable(story_effect_fn):
                return f"Cannot give {item}: game link does not support story_effect."
            try:
                res = story_effect_fn(
                    conv.npc,
                    [
                        {"do": "create", "item": item, "count": count},
                        {"do": "give", "item": item, "count": count, "to": "hero"},
                    ],
                )
                if inspect.isawaitable(res):
                    await res
            except (GameError, TimeoutError, OSError) as err:
                log.warning("modkit: give_item %s x%d for %s failed: %s", item, count, conv.npc, err)
                return f"Could not transfer {item}: {err}"

        for eff in spec.effects:
            op = str(eff.get("do", "")).lower()
            if op == "fact":
                text = _render_template(str(eff.get("text", "")), ctx).strip()
                if not text:
                    continue
                fact_id = _render_template(str(eff.get("fact_id", f"{spec.name}:{conv.npc}")), ctx)
                scope = str(eff.get("scope", "global")).lower()
                subject = _render_template(str(eff.get("subject", conv.npc if scope == "npc" else "")), ctx)
                tags = [_render_template(str(t), ctx) for t in (eff.get("tags") or ())]
                rec = {
                    "fact": "mod_desk_effect",
                    "op": "fact",
                    "fact_id": fact_id,
                    "mod": spec.mod or "modkit",
                    "scope": scope,
                    "subject": subject,
                    "text": text,
                    "tags": tags,
                    "t": now_t,
                }
                self._persist_chronicle_fact(rec)
            elif op == "quest":
                qid = _render_template(str(eff.get("id", "")), ctx).strip()
                if not qid:
                    continue
                existing = self.quests.get(qid)
                title = _render_template(str(eff.get("title", existing.title if existing else qid)), ctx)
                status = str(eff.get("status", existing.status if existing else "running"))
                summary = _render_template(str(eff.get("summary", existing.summary if existing else "")), ctx)
                entry = _render_template(str(eff.get("entry", "")), ctx).strip()
                rec = {
                    "fact": "mod_desk_effect",
                    "op": "quest",
                    "id": qid,
                    "title": title,
                    "status": status,
                    "summary": summary,
                    "entry": entry,
                }
                self._persist_chronicle_fact(rec)
            elif op == "reputation":
                fid = _render_template(str(eff.get("faction", "")), ctx).strip()
                if not fid:
                    continue
                delta = int(eff.get("delta", 0))
                fname = _render_template(str(eff.get("name", fid)), ctx)
                rec = {
                    "fact": "mod_desk_effect",
                    "op": "reputation",
                    "faction": fid,
                    "name": fname,
                    "delta": delta,
                }
                self._persist_chronicle_fact(rec)
            elif op == "intent":
                dialogue.change_intent(
                    conv.npc,
                    conv.persona.name,
                    attitude=eff.get("attitude"),
                    agenda=_render_template(str(eff.get("agenda", "")), ctx) if eff.get("agenda") else None,
                )
            elif op == "remember":
                note = _render_template(str(eff.get("text", "")), ctx).strip()
                if note:
                    dialogue.remember(conv.npc, conv.persona.name, note)
        return None

    def situation(self, npc: str) -> str | None:
        self._sync_from_chronicle()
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
