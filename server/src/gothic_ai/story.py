"""Changes to the story graph in the game (docs/story-graph.md, stage 3).

Dialogs can be switched off, get a condition on top of their script one, or be added: the director will
do it (stage 5), for now the console does. Each change is one operation (see protocol.GraphPatchCmd). It
goes to the game and into the memory log of the save branch, so a load brings back exactly the changes
made before that save, like the rest of the world; the game gets them again whenever a session starts.

Some dialogs are off for good, on every branch (`static`): the scripted ambushes of the bandits below Xardas's
tower and Alvares and Engardo at Akil's farm (`FREED`). Their important dialogs ended in an attack the scripts
decided; without them the bandits stand at their posts and the behavioral and conversational models decide
what they do — whether they talk, threaten or attack (dialogue.py: an npc that means to fight the hero
attacks him through the scripts).
They still fight back when struck, and the gang joins a fight it hears, as in the game.
"""

from __future__ import annotations

import asyncio
import json
import logging
from collections.abc import Callable, Coroutine, Iterable
from typing import Any

from .game import GameError, GameLink
from .gamedata import script_symbol
from .memory import MemoryStore
from .protocol import DialogChosen, GameMessage, Loading, MemoryCmd, NpcSpec, Session, WorldLoaded
from .validator import Patches
from .worldpack import default_world_meta

log = logging.getLogger(__name__)

Op = dict[str, Any]

# a character of the director's in the branch's log, {"op": "npc", "spec": NpcSpec} (docs/director.md,
# stage 2): not a change of the graph, the game makes it once (story_npc)
NPC = "npc"
# a quest of the director's, {"op": "quest", "quest": questbook.Quest} (docs/director.md, stage 3): its
# description, next to the changes of the graph built of it; the game gets the changes only
QUEST = "quest"
RECORDS = (NPC, QUEST)  # in the log, not changes of the graph

# Dialogs disabled statically for the default pack (loaded from gamedata/world.json).
FREED: tuple[str, ...] = default_world_meta().freed_dialogs


def freed(
    known: Callable[[str], bool] = lambda node: True,
    *,
    dialogs: Iterable[str] | None = None,
) -> list[Op]:
    """The ops that switch the freed npc's scripted dialogs off; only dialogs the game has (`known`)."""
    source = FREED if dialogs is None else dialogs
    return [{"op": "disable", "node": node} for node in source if known(node)]


def _op_node_symbol(op: Op) -> str:
    raw_node = op.get("node", "")
    return script_symbol(str(raw_node)) if not isinstance(raw_node, dict) else ""


def _clone_json(value: Any) -> Any:
    if isinstance(value, dict):
        return {k: _clone_json(v) for k, v in value.items()}
    if isinstance(value, list):
        return [_clone_json(v) for v in value]
    return value


def _is_hashable(value: Any) -> bool:
    try:
        hash(value)
    except TypeError:
        return False
    return True


def is_default_method(obj: Any, cls: type[Any], name: str) -> bool:
    cls_fn = getattr(cls, name)
    if getattr(type(obj), name) is not cls_fn:
        return False
    if name not in obj.__dict__:
        return True
    bound = obj.__dict__[name]
    return getattr(bound, "__self__", None) is obj and getattr(bound, "__func__", None) is cls_fn


def uses_default_ops(patches: Any) -> bool:
    return isinstance(patches, StoryPatches) and is_default_method(patches, StoryPatches, "ops")


def uses_default_records(patches: Any) -> bool:
    return isinstance(patches, StoryPatches) and is_default_method(patches, StoryPatches, "records")


def uses_default_cast(patches: Any) -> bool:
    return (
        isinstance(patches, StoryPatches)
        and is_default_method(patches, StoryPatches, "cast")
        and is_default_method(patches, StoryPatches, "records")
    )


def uses_default_characters(patches: Any) -> bool:
    return uses_default_cast(patches) and is_default_method(patches, StoryPatches, "characters")


def applied_patches(patches: Any) -> Patches:
    """Return an isolated replayed Patches snapshot for `patches.ops()`."""
    if uses_default_ops(patches):
        return patches.applied()
    return Patches.of(patches.ops())


def told_dialogs(patches: Any) -> frozenset[str]:
    """Return the set of told director dialog symbols for `patches.ops()`."""
    if uses_default_ops(patches):
        return patches.told_dialogs()
    return frozenset(Patches.of(patches.ops()).told)


def patch_var_names(patches: Any) -> frozenset[str]:
    """Return the set of story variable names declared in `patches.ops()`."""
    if uses_default_ops(patches):
        return patches.patch_var_names()
    return frozenset(Patches.of(patches.ops()).vars)


def patch_vars(patches: Any) -> dict[str, Any]:
    """Return an isolated dict of story variables declared in `patches.ops()`."""
    if uses_default_ops(patches):
        return patches.patch_vars()
    return _clone_json(Patches.of(patches.ops()).vars)


class StoryPatches:
    def __init__(self, link: GameLink, memory: MemoryStore, *, static: list[Op] | None = None) -> None:
        self.link = link
        self.memory = memory
        self.static = static or []  # changes on every branch, never recorded
        self.branch: str | None = None
        self._version = 0  # grows with every change of the log or of the branch: for readers that cache it
        self._cast_version = 0
        self._quest_version = 0
        self._cache_token = 0
        self._cache_ready = False
        self._cached_branch: str | None = None
        self._cached_memory: Any = memory
        self._seen_rev: int | None = memory.patch_revision() if self._can_cache_memory() else None
        self._log_cache: list[Op] = []
        self._ops_cache: list[Op] = []
        self._records_by_kind: dict[str, list[Op]] = {}
        self._characters_cache: list[NpcSpec] | None = None
        self._ops_disabled: set[str] = set()
        self._ops_enabled: set[str] = set()
        self._ops_told: set[str] = set()
        self._ops_told_frozen: frozenset[str] | None = None
        self._ops_vars: dict[str, Any] = {}
        self._ops_var_names_frozen: frozenset[str] | None = None
        self._active_nodes: set[str] = set()
        self._active_nodes_frozen: frozenset[str] | None = None
        self._programs: dict[tuple[str, str], Any] = {}
        self._applied: Patches | None = None
        self._static_disabled_cache: tuple[tuple[tuple[str, str], ...], frozenset[str]] | None = None
        self._disabled_dialogs_cache: tuple[int, tuple[tuple[str, str], ...], frozenset[str]] | None = None
        self._world = 0
        self._loading = False
        self._background: set[asyncio.Task[Any]] = set()
        link.listeners.append(self._on_message)
        if link.session is not None:
            self._on_session(link.session)

    @property
    def version(self) -> int:
        self._sync_version()
        return self._version

    @version.setter
    def version(self, value: int) -> None:
        self._version = value
        self._quest_version += 1

    @property
    def cast_version(self) -> int:
        self._sync_version()
        return self._cast_version

    @property
    def quest_version(self) -> int:
        self._sync_version()
        return self._quest_version

    def _can_cache_memory(self) -> bool:
        memory = self.memory
        return isinstance(memory, MemoryStore) and is_default_method(memory, MemoryStore, "patches")

    def _reset_cache_data(self) -> None:
        self._cache_ready = False
        self._log_cache.clear()
        self._ops_cache.clear()
        self._records_by_kind.clear()
        self._characters_cache = None
        self._ops_disabled.clear()
        self._ops_enabled.clear()
        self._ops_told.clear()
        self._ops_told_frozen = None
        self._ops_vars.clear()
        self._ops_var_names_frozen = None
        self._active_nodes.clear()
        self._active_nodes_frozen = None
        self._programs.clear()
        self._applied = None
        self._disabled_dialogs_cache = None

    def _sync_version(self) -> int | None:
        branch = self.branch
        memory = self.memory
        branch_changed = branch != self._cached_branch
        memory_changed = memory is not self._cached_memory
        if branch is None:
            if branch_changed or memory_changed:
                self._reset_cache_data()
                self._cached_branch = None
                self._cached_memory = memory
                self._seen_rev = memory.patch_revision() if self._can_cache_memory() else None
                if branch_changed:
                    self._version += 1
                    self._cast_version += 1
                    self._quest_version += 1
            return None
        if not self._can_cache_memory():
            if branch_changed or memory_changed or self._cache_ready or self._seen_rev is not None:
                self._reset_cache_data()
                self._cached_branch = branch
                self._cached_memory = memory
                self._seen_rev = None
                self._version += 1
                self._cast_version += 1
                self._quest_version += 1
            return None
        rev = memory.patch_revision()
        if branch_changed or memory_changed:
            self._reset_cache_data()
            self._cached_branch = branch
            self._cached_memory = memory
            self._seen_rev = rev
            self._version += 1
            self._cast_version += 1
            self._quest_version += 1
            return rev
        if rev is None:
            self._reset_cache_data()
            self._seen_rev = None
            self._version += 1
            self._cast_version += 1
            self._quest_version += 1
            return None
        if rev != self._seen_rev:
            self._reset_cache_data()
            self._seen_rev = rev
            self._version += 1
            self._cast_version += 1
            self._quest_version += 1
        return rev

    def _index_graph_op(self, op: Op) -> None:
        kind = op.get("op")
        if kind == "disable":
            node = _op_node_symbol(op)
            self._ops_disabled.add(node)
            self._ops_enabled.discard(node)
        elif kind == "enable":
            node = _op_node_symbol(op)
            self._ops_enabled.add(node)
            self._ops_disabled.discard(node)
        elif kind == "add_node":
            node = op.get("node")
            node_id = node.get("id") if isinstance(node, dict) else None
            if node_id:
                self._active_nodes.add(script_symbol(str(node_id)))
                self._active_nodes_frozen = None
        elif kind == "remove_node":
            node_id = op.get("node")
            if node_id:
                self._active_nodes.discard(script_symbol(str(node_id)))
                self._active_nodes_frozen = None
            told_sym = _op_node_symbol(op)
            if told_sym in self._ops_told:
                self._ops_told.discard(told_sym)
                self._ops_told_frozen = None
        elif kind == "told":
            told_sym = _op_node_symbol(op)
            if told_sym not in self._ops_told:
                self._ops_told.add(told_sym)
                self._ops_told_frozen = None
        elif kind == "vars":
            raw_vars = op.get("vars")
            if isinstance(raw_vars, dict):
                for name, value in raw_vars.items():
                    key = str(name).upper()
                    if key not in self._ops_vars:
                        self._ops_vars[key] = _clone_json(value)
                        self._ops_var_names_frozen = None
        elif kind == "program":
            node = script_symbol(str(op.get("node", "")))
            part = op.get("part") or "information"
            if _is_hashable(part):
                self._programs[(node, part)] = op.get("steps")

    def _append_cached_op(self, op: Op) -> None:
        self._log_cache.append(op)
        kind = op.get("op")
        if isinstance(kind, str):
            self._records_by_kind.setdefault(kind, []).append(op)
        if kind in RECORDS:
            if kind == NPC:
                self._characters_cache = None
        else:
            self._ops_cache.append(op)
            self._index_graph_op(op)
            self._applied = None

    def _ensure_cache(self) -> bool:
        if self.branch is None:
            self._sync_version()
            return False
        rev_before = self._sync_version()
        if rev_before is None:
            return False
        if self._cache_ready:
            return True
        raw_ops = self.memory.patches(self.branch)
        rev_after = self.memory.patch_revision()
        if rev_after is None or rev_after != rev_before:
            self._reset_cache_data()
            self._seen_rev = rev_after
            self._version += 1
            self._cast_version += 1
            self._quest_version += 1
            return False
        entries = [json.loads(op) for op in raw_ops]
        self._reset_cache_data()
        for entry in entries:
            self._append_cached_op(entry)
        self._cache_ready = True
        self._seen_rev = rev_after
        self._cache_token += 1
        return True

    def _static_disabled(self) -> tuple[tuple[tuple[str, str], ...], frozenset[str]]:
        sig = tuple(
            (kind, _op_node_symbol(op))
            for op in self.static
            if (kind := op.get("op")) in ("disable", "enable")
        )
        cached = self._static_disabled_cache
        if cached is not None and cached[0] == sig:
            return cached
        disabled: set[str] = set()
        for kind, node in sig:
            if kind == "disable":
                disabled.add(node)
            else:
                disabled.discard(node)
        result = (sig, frozenset(disabled))
        self._static_disabled_cache = result
        return result

    def ops(self) -> list[Op]:
        """The changes of the graph on the current branch, oldest first."""
        if self._ensure_cache():
            return [_clone_json(op) for op in self._ops_cache]
        return [op for op in self._log() if op.get("op") not in RECORDS]

    def records(self, kind: str) -> list[Op]:
        """The records of one kind on the current branch (NPC, QUEST), oldest first."""
        if self._ensure_cache():
            if isinstance(kind, str):
                return [_clone_json(op) for op in self._records_by_kind.get(kind, ())]
            return [_clone_json(op) for op in self._log_cache if op.get("op") == kind]
        return [op for op in self._log() if op.get("op") == kind]

    def characters(self) -> list[NpcSpec]:
        """The director's characters on the current branch, in the order they came."""
        if uses_default_cast(self) and self._ensure_cache():
            if self._characters_cache is None:
                self._characters_cache = [
                    NpcSpec.model_validate(op["spec"]) for op in self._records_by_kind.get(NPC, ())
                ]
            return [spec.model_copy(deep=True) for spec in self._characters_cache]
        return [NpcSpec.model_validate(op["spec"]) for op in self.cast()]

    def cast(self) -> list[Op]:
        """The records of the director's characters on the current branch: {"op", "spec", "person"?}."""
        return self.records(NPC)

    def applied(self) -> Patches:
        """Isolated replayed Patches snapshot for the current branch's ops()."""
        if not uses_default_ops(self):
            return Patches.of(self.ops())
        if self.branch is None:
            self._sync_version()
            return Patches()
        if not self._ensure_cache():
            return Patches.of(self.ops())
        if self._applied is None:
            self._applied = Patches.of(self._ops_cache)
        return self._applied.clone()

    def disabled_dialogs(self) -> frozenset[str]:
        """Dialogs currently disabled by `[*self.static, *self.ops()]` (matching `Patches.disabled`)."""
        sig, static_disabled = self._static_disabled()
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return static_disabled
            if self._ensure_cache():
                cached = self._disabled_dialogs_cache
                if cached is not None and cached[0] == self._cache_token and cached[1] == sig:
                    return cached[2]
                result = (static_disabled - self._ops_enabled) | self._ops_disabled
                self._disabled_dialogs_cache = (self._cache_token, sig, result)
                return result
        ops_disabled: set[str] = set()
        ops_enabled: set[str] = set()
        for op in self.ops():
            kind = op.get("op")
            if kind == "disable":
                node = _op_node_symbol(op)
                ops_disabled.add(node)
                ops_enabled.discard(node)
            elif kind == "enable":
                node = _op_node_symbol(op)
                ops_enabled.add(node)
                ops_disabled.discard(node)
        return (static_disabled - ops_enabled) | ops_disabled

    def active_nodes(self) -> frozenset[str]:
        """Script symbols of director-added dialogs currently active on the branch."""
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return frozenset()
            if self._ensure_cache():
                if self._active_nodes_frozen is None:
                    self._active_nodes_frozen = frozenset(self._active_nodes)
                return self._active_nodes_frozen
        nodes: set[str] = set()
        for op in self.ops():
            kind = op.get("op")
            if kind == "add_node":
                node = op.get("node")
                node_id = node.get("id") if isinstance(node, dict) else None
                if node_id:
                    nodes.add(script_symbol(str(node_id)))
            elif kind == "remove_node":
                node_id = op.get("node")
                if node_id:
                    nodes.discard(script_symbol(str(node_id)))
        return frozenset(nodes)

    def told_dialogs(self) -> frozenset[str]:
        """Script symbols of director dialogs marked `told` (and not removed) on the branch."""
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return frozenset()
            if self._ensure_cache():
                if self._ops_told_frozen is None:
                    self._ops_told_frozen = frozenset(self._ops_told)
                return self._ops_told_frozen
        return frozenset(Patches.of(self.ops()).told)

    def patch_var_names(self) -> frozenset[str]:
        """Story variable names declared on the branch."""
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return frozenset()
            if self._ensure_cache():
                if self._ops_var_names_frozen is None:
                    self._ops_var_names_frozen = frozenset(self._ops_vars)
                return self._ops_var_names_frozen
        return frozenset(Patches.of(self.ops()).vars)

    def patch_vars(self) -> dict[str, Any]:
        """Isolated dict of story variables declared on the branch (first value wins)."""
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return {}
            if self._ensure_cache():
                return {k: _clone_json(v) for k, v in self._ops_vars.items()}
        return _clone_json(Patches.of(self.ops()).vars)

    def program_overrides(self) -> dict[tuple[str, str], Any]:
        """Latest program steps per `(node, part)` on the current branch."""
        if uses_default_ops(self):
            if self.branch is None:
                self._sync_version()
                return {}
            if self._ensure_cache():
                return {k: _clone_json(v) for k, v in self._programs.items()}
        out: dict[tuple[str, str], Any] = {}
        for op in self.ops():
            if op.get("op") == "program":
                node = script_symbol(str(op.get("node", "")))
                part = op.get("part") or "information"
                if _is_hashable(part):
                    out[(node, part)] = op.get("steps")
        return out

    async def introduce(self, spec: NpcSpec, person: dict[str, Any] | None = None) -> dict[str, Any]:
        """A character of the director's: the game makes it (or GameError says why not), then the branch
        remembers it, with who it is as a person (cast.Person) if given. The game's answer: {npc, state,
        index}."""
        if self.branch is None:
            raise GameError("the game has not reported a session yet")
        if self._loading:
            raise GameError("world is loading")
        world, branch = self._world, self.branch
        made = await self.link.story_npc(spec)
        if self._loading or self._world != world or self.branch != branch:
            raise GameError("session or world changed during patch")
        record: Op = {"op": NPC, "spec": spec.model_dump(exclude_none=True)}
        if person is not None:
            record["person"] = person
        self._record(record)
        return made

    def _log(self) -> list[Op]:
        return [json.loads(op) for op in self.memory.patches(self.branch)] if self.branch else []

    async def apply(self, op: Op) -> None:
        """One change: the game takes it (or GameError says why not), then the branch remembers it."""
        if self.branch is None:
            raise GameError("the game has not reported a session yet")
        if self._loading:
            raise GameError("world is loading")
        world, branch = self._world, self.branch
        await self.link.patch_graph([op])
        if self._loading or self._world != world or self.branch != branch:
            raise GameError("session or world changed during patch")
        self._record(op)

    async def make(self, record: Op | list[Op], ops: list[Op]) -> None:
        """Something of the director's built of changes (one quest or a chain): the game takes all of them,
        then the branch remembers the records and the changes. If the game refuses one (GameError), the
        others are taken back: it gets the branch's changes anew, as they were."""
        if self.branch is None:
            raise GameError("the game has not reported a session yet")
        if self._loading:
            raise GameError("world is loading")
        world, branch = self._world, self.branch
        try:
            await self.link.patch_graph(ops)
        except GameError:
            if not self._loading and self._world == world and self.branch == branch:
                await self._replay(self.characters(), self.ops(), world=world)
            raise
        if self._loading or self._world != world or self.branch != branch:
            raise GameError("session or world changed during patch")
        for entry in [record] if isinstance(record, dict) else record:
            self._record(entry)
        for op in ops:
            self._record(op)

    def _on_message(self, msg: GameMessage) -> None:
        match msg:
            case Loading():
                self._world += 1
                self._loading = True
            case Session():
                self._world += 1
                self._loading = False
                self._on_session(msg)
            case WorldLoaded():
                if self._loading:
                    self._world += 1
                    self._loading = False
            case DialogChosen(made=True):
                if self._loading:
                    return
                # the hero chose an added dialog: it is not offered again, also after a load
                self._record({"op": "told", "node": msg.node})
            case DialogChosen():
                log.info("dialog chosen: %s %s", msg.npc, msg.node)

    def _on_session(self, session: Session) -> None:
        self.branch = session.branch
        self.memory.ensure_branch(session.branch, session.parent, session.parent_seq)
        self._reset_cache_data()
        self._cached_branch = self.branch
        self._cached_memory = self.memory
        self._seen_rev = self.memory.patch_revision() if self._can_cache_memory() else None
        self._version += 1
        self._cast_version += 1
        self._quest_version += 1
        ops, cast = self.ops(), self.characters()
        if ops or cast:
            log.info(
                "story graph: %d change(s), %d character(s) on branch %s", len(ops), len(cast), session.branch
            )
        self._spawn(self._replay(cast, ops, world=self._world))

    async def _replay(self, cast: list[NpcSpec], ops: list[Op], *, world: int | None = None) -> None:
        target = self._world if world is None else world
        # the characters first, the graph's dialogs name them; one the save has stays as it is
        for spec in cast:
            if self._loading or self._world != target:
                return
            try:
                await self.link.story_npc(spec)
            except (GameError, TimeoutError) as err:
                log.warning("story: %s: %s", spec.npc, err)
        if self._loading or self._world != target:
            return
        # also when there are none: whatever the game had belongs to another line of play
        await self.link.patch_graph([*self.static, *ops], replace=True)

    def _record(self, op: Op) -> None:
        if self.branch is None:
            return
        raw = json.dumps(op, ensure_ascii=False)
        can_cache = self._can_cache_memory()
        rev_before = self._sync_version() if can_cache else None
        was_ready = self._cache_ready and rev_before is not None
        seq = self.memory.add_patch(self.branch, raw)
        self._version += 1
        kind = op.get("op")
        if kind == NPC:
            self._cast_version += 1
        elif kind == QUEST:
            self._quest_version += 1
        if can_cache:
            rev_after = self.memory.patch_revision()
            if was_ready and rev_after is not None and rev_after == rev_before + 1:
                stored = json.loads(raw)
                self._append_cached_op(stored)
                self._seen_rev = rev_after
                self._cache_token += 1
            else:
                self._reset_cache_data()
                self._seen_rev = rev_after
                if kind != NPC:
                    self._cast_version += 1
                if kind != QUEST:
                    self._quest_version += 1
        else:
            self._reset_cache_data()
            self._seen_rev = None
            if kind != NPC:
                self._cast_version += 1
            if kind != QUEST:
                self._quest_version += 1
        # the head goes into the next save: a load must bring this change back
        self._spawn(self.link.send(MemoryCmd(branch=self.branch, seq=seq)))

    def _spawn(self, coro: Coroutine[Any, Any, Any]) -> None:
        async def run() -> None:
            try:
                await coro
            except (GameError, TimeoutError) as err:
                log.warning("story graph: %s", err)

        task = asyncio.create_task(run())
        self._background.add(task)
        task.add_done_callback(self._background.discard)
