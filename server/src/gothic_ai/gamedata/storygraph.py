"""The story layer of the game as a graph: dialogs, choices, quests and the variables between them.

`storygraph` (Jivat/ai_bridge/storygraph) lifts the imported program record into JSON, see
docs/story-graph.md. Nodes are dialogs (C_INFO) and the choices they offer; a dialog has a condition
(when it is offered) and both have effects (lines, variables, items, journal, choices...), each effect
with the guard it runs under.

Expressions are nested lists, the first element names the form:
`["int", 1, "LOG_RUNNING"]`, `["str", "text", "TOPIC_X"]`, `["var", "MIS_X"]`, `["var", "ARR", 3]`,
`["field", inst, "AIVAR", 12, "AIV_X"]`, `["inst", "OTHER"]`, `["sym", "DIA_X"]`, `["param", 0]`,
`["call", "NPC_KNOWSINFO", ...args]` (engine), `["fn", "C_BEKLAUEN", ...args]` (script function, its body
is in `functions`), `["cases", guard, value, ...]` (the first true guard picks the value, else 0),
`["unknown", why]`, and operators: `["==", a, b]`, `["&&", ...]`, `["!", a]`, `["neg", a]`, ...
"""

from __future__ import annotations

import copy
import hashlib
import json
import logging
import os
import subprocess
from collections.abc import Iterable, Iterator
from dataclasses import dataclass, field
from pathlib import Path
from tempfile import NamedTemporaryFile
from typing import Any

from gothic_ai.gamedata import base, script_symbol

log = logging.getLogger(__name__)

VERSION = 1
ALGORITHM_VERSION = 1
# the converter, built in the repository (docs/story-graph.md, stage 1)
REPO = Path(__file__).resolve().parents[4]
TOOL = REPO / "Jivat" / "ai_bridge" / "storygraph" / "build" / "storygraph"
PREPARED_GRAPH = "storygraph/story.json"

Expr = list

QUEST_STATES = {1: "running", 2: "success", 3: "failed", 4: "obsolete"}  # LOG_RUNNING... in the scripts

_BINARY = {"==", "!=", "<", ">", "<=", ">=", "+", "-", "*", "/", "%", "&", "|", "<<", ">>", "&&", "||"}


@dataclass
class Node:
    id: str
    kind: str  # "dialog" or "choice"
    npc: str
    description: str
    effects: list[dict]
    writes: set[str]
    condition: Expr | None = None  # dialogs only
    lifted: bool = True
    not_lifted: str = ""
    nr: int = 0
    important: bool = False
    permanent: bool = False
    trade: bool = False
    reads: set[str] = field(default_factory=set)
    knows: set[str] = field(default_factory=set)
    condition_effects: list[dict] = field(default_factory=list)
    parents: list[str] = field(default_factory=list)  # choices only

    @property
    def is_choice(self) -> bool:
        return self.kind == "choice"

    def lines(self) -> list[tuple[str, str, str]]:
        """Spoken lines in code order: (speaker, line id, subtitle); the speaker is "self" or "other"."""
        out = []
        for e in self.effects:
            if e["do"] == "line":
                out.append((render(e["speaker"]), e["id"], e.get("text", "")))
        return out

    def choices(self) -> list[str]:
        return [e["node"] for e in self.effects if e["do"] == "choice"]


@dataclass
class Quest:
    var: str
    topics: dict[str, str]  # TOPIC_* -> journal title
    running: set[str]
    success: set[str]
    failed: set[str]
    obsolete: set[str]
    other: set[str]

    @property
    def title(self) -> str:
        return next(iter(self.topics.values()), "")

    def movers(self) -> set[str]:
        """Nodes that set the quest variable."""
        return self.running | self.success | self.failed | self.obsolete | self.other


@dataclass
class Var:
    readers: set[str]  # nodes whose conditions read it
    writers: set[str]  # nodes that may write it
    others: set[str]  # other script functions that write it (ZS_DEAD, B_KAPITELWECHSEL...)


_MISSING = object()
_TRACKED_FIELDS = ("nodes", "quests", "vars", "instances")


class _TrackedDict(dict):
    """dict subclass that bumps a generation counter on every in-place mutation."""

    __slots__ = ("_version",)

    def __init__(self, *args: Any, **kwargs: Any) -> None:
        super().__init__(*args, **kwargs)
        self._version: int = 0

    def __setitem__(self, key: Any, value: Any) -> None:
        super().__setitem__(key, value)
        self._version += 1

    def __delitem__(self, key: Any) -> None:
        super().__delitem__(key)
        self._version += 1

    def pop(self, key: Any, default: Any = _MISSING) -> Any:
        if default is _MISSING:
            value = super().pop(key)
            self._version += 1
            return value
        value = super().pop(key, _MISSING)
        if value is _MISSING:
            return default
        self._version += 1
        return value

    def popitem(self) -> tuple[Any, Any]:
        item = super().popitem()
        self._version += 1
        return item

    def clear(self) -> None:
        if self:
            super().clear()
            self._version += 1

    def update(self, *args: Any, **kwargs: Any) -> None:
        try:
            super().update(*args, **kwargs)
        finally:
            self._version += 1

    def setdefault(self, key: Any, default: Any = None) -> Any:
        existed = key in self
        value = super().setdefault(key, default)
        if not existed:
            self._version += 1
        return value

    def __ior__(self, other: Any) -> _TrackedDict:
        try:
            super().__ior__(other)
        finally:
            self._version += 1
        return self

    def __reduce__(self) -> tuple[type[_TrackedDict], tuple[dict[Any, Any]]]:
        return (_TrackedDict, (dict(self),))


@dataclass
class StoryGraph:
    """Story graph with lazy indexed lookups for dialogs, quests, and items.

    ``nodes``, ``quests``, ``vars``, and ``instances`` are wrapped in ``_TrackedDict`` so any dict
    mutation or attribute reassignment automatically invalidates affected query caches. Mutating an
    already-indexed ``Node``, ``Quest``, or ``Var`` object in place without re-inserting it or
    reassigning the container dict is unsupported after querying.
    """

    nodes: dict[str, Node]
    functions: dict[str, dict]
    instances: dict[str, str]  # global instance variable -> npc instance (HILDA -> BAU_951_HILDA)
    vars: dict[str, Var]
    quests: dict[str, Quest]

    def __post_init__(self) -> None:
        for attr in _TRACKED_FIELDS:
            val = getattr(self, attr)
            if type(val) is not _TrackedDict:
                object.__setattr__(self, attr, _TrackedDict(val))
        self._init_caches(reset_rebinds=False)

    def _init_caches(self, *, reset_rebinds: bool) -> None:
        for attr in _TRACKED_FIELDS:
            rebind_attr = f"_{attr}_rebind"
            if reset_rebinds or rebind_attr not in self.__dict__:
                object.__setattr__(self, rebind_attr, 0)
        object.__setattr__(self, "_dialogs_sig", None)
        object.__setattr__(self, "_dialogs_by_npc", {})
        object.__setattr__(self, "_nodes_by_npc_sig", None)
        object.__setattr__(self, "_nodes_by_npc", {})
        object.__setattr__(self, "_quests_sig", None)
        object.__setattr__(self, "_quests_by_npc", {})
        object.__setattr__(self, "_quests_has_missing_mover", False)
        object.__setattr__(self, "_node_things_sig", None)
        object.__setattr__(self, "_node_things_cache", {})
        object.__setattr__(self, "_things_sig", None)
        object.__setattr__(self, "_things_cache", None)
        object.__setattr__(self, "_things_of_sig", None)
        object.__setattr__(self, "_things_of_cache", {})

    def __setattr__(self, name: str, value: Any) -> None:
        if name in _TRACKED_FIELDS:
            if type(value) is not _TrackedDict:
                value = _TrackedDict(value)
            object.__setattr__(self, name, value)
            rebind_attr = f"_{name}_rebind"
            object.__setattr__(self, rebind_attr, self.__dict__.get(rebind_attr, 0) + 1)
            return
        object.__setattr__(self, name, value)

    def __copy__(self) -> StoryGraph:
        cls = type(self)
        copied = cls.__new__(cls)
        object.__setattr__(copied, "nodes", self.nodes)
        object.__setattr__(copied, "functions", self.functions)
        object.__setattr__(copied, "instances", self.instances)
        object.__setattr__(copied, "vars", self.vars)
        object.__setattr__(copied, "quests", self.quests)
        copied._init_caches(reset_rebinds=True)
        return copied

    def __deepcopy__(self, memo: dict[int, Any]) -> StoryGraph:
        cls = type(self)
        copied = cls.__new__(cls)
        memo[id(self)] = copied
        for attr in ("nodes", "functions", "instances", "vars", "quests"):
            val = copy.deepcopy(getattr(self, attr), memo)
            if attr in _TRACKED_FIELDS and type(val) is not _TrackedDict:
                val = _TrackedDict(val)
            object.__setattr__(copied, attr, val)
        copied._init_caches(reset_rebinds=True)
        return copied

    def __getstate__(self) -> dict[str, Any]:
        return {
            "nodes": self.nodes,
            "functions": self.functions,
            "instances": self.instances,
            "vars": self.vars,
            "quests": self.quests,
        }

    def __setstate__(self, state: dict[str, Any]) -> None:
        for attr in ("nodes", "functions", "instances", "vars", "quests"):
            val = state[attr]
            if attr in _TRACKED_FIELDS and type(val) is not _TrackedDict:
                val = _TrackedDict(val)
            object.__setattr__(self, attr, val)
        self._init_caches(reset_rebinds=True)

    def _nodes_sig_now(self) -> tuple[int, int]:
        return (self._nodes_rebind, self.nodes._version)

    def _instances_sig_now(self) -> tuple[int, int]:
        return (self._instances_rebind, self.instances._version)

    def _quests_sig_now(self) -> tuple[int, int, int, int]:
        return (self._nodes_rebind, self.nodes._version, self._quests_rebind, self.quests._version)

    def _things_of_sig_now(self) -> tuple[int, int, int, int, int, int]:
        return (
            self._nodes_rebind,
            self.nodes._version,
            self._quests_rebind,
            self.quests._version,
            self._vars_rebind,
            self.vars._version,
        )

    def _all_nodes_by_npc(self) -> dict[str, tuple[Node, ...]]:
        sig = self._nodes_sig_now()
        if sig != self._nodes_by_npc_sig:
            buckets: dict[str, list[Node]] = {}
            for n in self.nodes.values():
                buckets.setdefault(n.npc, []).append(n)
            self._nodes_by_npc = {k: tuple(v) for k, v in buckets.items()}
            self._nodes_by_npc_sig = sig
        return self._nodes_by_npc

    def _node_things(self, node: Node) -> frozenset[str]:
        sig = self._nodes_sig_now()
        if sig != self._node_things_sig:
            self._node_things_cache.clear()
            self._node_things_sig = sig
        key = id(node)
        cached = self._node_things_cache.get(key)
        if cached is None:
            cached = frozenset(_things((node,)))
            self._node_things_cache[key] = cached
        return cached

    def node(self, id: str) -> Node:
        return self.nodes[script_symbol(id)]

    def quest(self, var: str) -> Quest:
        return self.quests[var.upper()]

    def dialogs_of(self, npc: str) -> list[Node]:
        """The npc's dialogs (not choices) in menu order."""
        npc = npc.upper()
        sig = self._nodes_sig_now()
        if sig != self._dialogs_sig:
            buckets: dict[str, list[Node]] = {}
            for n in self.nodes.values():
                if not n.is_choice:
                    buckets.setdefault(n.npc, []).append(n)
            self._dialogs_by_npc = {
                k: tuple(sorted(v, key=lambda n: (n.nr, n.id))) for k, v in buckets.items()
            }
            self._dialogs_sig = sig
        return list(self._dialogs_by_npc.get(npc, ()))

    def quests_of(self, npc: str) -> list[Quest]:
        """Quests the npc's dialogs and their choices move."""
        npc = npc.upper()
        sig = self._quests_sig_now()
        if sig != self._quests_sig:
            by_npc: dict[str, list[Quest]] = {}
            missing_mover = False
            nodes = self.nodes
            for q in self.quests.values():
                seen_npcs: set[str] = set()
                for m in q.movers():
                    node = nodes.get(m)
                    if node is None:
                        missing_mover = True
                    elif node.npc not in seen_npcs:
                        seen_npcs.add(node.npc)
                        by_npc.setdefault(node.npc, []).append(q)
            self._quests_by_npc = {k: tuple(v) for k, v in by_npc.items()}
            self._quests_has_missing_mover = missing_mover
            self._quests_sig = sig
        if self._quests_has_missing_mover:
            return [q for q in self.quests.values() if any(self.nodes[m].npc == npc for m in q.movers())]
        return list(self._quests_by_npc.get(npc, ()))

    def things_of(self, npc: str) -> set[str]:
        """Symbols of the npc's story that look like items (IT…): in its dialogs and their choices, and in
        the dialogs of anyone that move or read the quests its own move or read: Cavalorn's stolen letter
        is named only in Vatras's «У меня для тебя письмо.». Which of them are items, the game knows."""
        npc = npc.upper()
        sig = self._things_of_sig_now()
        if sig != self._things_of_sig:
            self._things_of_cache.clear()
            self._things_of_sig = sig
        cached = self._things_of_cache.get(npc)
        if cached is not None:
            return set(cached)
        own = self._all_nodes_by_npc().get(npc, ())
        quests = {v for n in own for v in n.writes | n.reads if v in self.quests}
        ids = {m for v in quests if (var := self.vars.get(v)) for m in var.readers | var.writers}
        found: set[str] = set()
        for n in own:
            found.update(self._node_things(n))
        for i in ids:
            if (rel := self.nodes.get(i)) is not None and rel.npc != npc:
                found.update(self._node_things(rel))
        frozen = frozenset(found)
        self._things_of_cache[npc] = frozen
        return set(frozen)

    def things(self) -> set[str]:
        """Item-like symbols (IT…) named by any script dialog or choice, including its conditions."""
        sig = self._nodes_sig_now()
        if sig != self._things_sig or self._things_cache is None:
            found: set[str] = set()
            for n in self.nodes.values():
                found.update(self._node_things(n))
            self._things_cache = frozenset(found)
            self._things_sig = sig
        return set(self._things_cache)

    def npc(self, instance: str) -> str:
        """Npc instance behind a global instance variable (HILDA -> BAU_951_HILDA); other names unchanged."""
        return self.instances.get(instance.upper(), instance.upper())


def from_dict(data: dict, source: str = "<dict>") -> StoryGraph:
    if data.get("version") != VERSION:
        raise ValueError(f"{source}: story graph version {data.get('version')}, expected {VERSION}")
    nodes = {}
    for n in data["nodes"]:
        nodes[n["id"]] = Node(
            id=n["id"],
            kind=n["kind"],
            npc=n["npc"],
            description=n["description"],
            effects=n["effects"],
            writes=set(n["writes"]),
            condition=n.get("condition"),
            lifted=n.get("lifted", True),
            not_lifted=n.get("not_lifted", ""),
            nr=n.get("nr", 0),
            important=n.get("important", False),
            permanent=n.get("permanent", False),
            trade=n.get("trade", False),
            reads=set(n.get("reads", [])),
            knows=set(n.get("knows", [])),
            condition_effects=n.get("condition_effects", []),
            parents=n.get("parents", []),
        )
    quests = {}
    for q in data["quests"]:
        quests[q["var"]] = Quest(
            var=q["var"],
            topics={t["topic"]: t["title"] for t in q["topics"]},
            running=set(q["running"]),
            success=set(q["success"]),
            failed=set(q["failed"]),
            obsolete=set(q["obsolete"]),
            other=set(q["other"]),
        )
    vars = {
        name: Var(readers=set(v["readers"]), writers=set(v["writers"]), others=set(v["others"]))
        for name, v in data["vars"].items()
    }
    return StoryGraph(
        nodes=nodes, functions=data["functions"], instances=data["instances"], vars=vars, quests=quests
    )


def to_dict(graph: StoryGraph) -> dict:
    return {
        "version": VERSION,
        "nodes": [
            {
                "id": n.id,
                "kind": n.kind,
                "npc": n.npc,
                "description": n.description,
                "effects": list(n.effects),
                "writes": sorted(n.writes),
                "condition": n.condition,
                "lifted": n.lifted,
                "not_lifted": n.not_lifted,
                "nr": n.nr,
                "important": n.important,
                "permanent": n.permanent,
                "trade": n.trade,
                "reads": sorted(n.reads),
                "knows": sorted(n.knows),
                "condition_effects": list(n.condition_effects),
                "parents": list(n.parents),
            }
            for n in graph.nodes.values()
        ],
        "functions": dict(graph.functions),
        "instances": dict(graph.instances),
        "vars": {
            name: {
                "readers": sorted(v.readers),
                "writers": sorted(v.writers),
                "others": sorted(v.others),
            }
            for name, v in graph.vars.items()
        },
        "quests": [
            {
                "var": q.var,
                "topics": [{"topic": t, "title": title} for t, title in q.topics.items()],
                "running": sorted(q.running),
                "success": sorted(q.success),
                "failed": sorted(q.failed),
                "obsolete": sorted(q.obsolete),
                "other": sorted(q.other),
            }
            for q in graph.quests.values()
        ],
    }


def load(path: Path) -> StoryGraph:
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    return from_dict(data, source=str(path))


def ensure(game_dir: Path, cache: Path, tool: Path | None = None) -> Path | None:
    """Cache the manifest-bound graph or build one for an older ready base."""
    with base.resolve(game_dir) as selected:
        return _ensure(selected, cache, tool)


def _ensure(selected: base.Base, cache: Path, tool: Path | None) -> Path | None:
    stamp = cache.with_suffix(".base.json")
    source = {"base_fingerprint": selected.fingerprint, "algorithm_version": ALGORITHM_VERSION}
    try:
        previous = json.loads(stamp.read_text())
    except (OSError, ValueError):
        previous = {}
    if selected.has_file(PREPARED_GRAPH):
        raw = selected.read(PREPARED_GRAPH)
        try:
            graph = json.loads(raw)
        except ValueError as error:
            raise RuntimeError(f"invalid prepared story graph: {selected.path}") from error
        if not isinstance(graph, dict) or graph.get("version") != VERSION:
            raise RuntimeError(f"invalid prepared story graph version: {selected.path}")
        source["prepared_sha256"] = hashlib.sha256(raw).hexdigest()
        if cache.is_file() and previous == source and cache.read_bytes() == raw:
            return cache
        cache.parent.mkdir(parents=True, exist_ok=True)
        for path, content in ((cache, raw), (stamp, json.dumps(source).encode())):
            temporary = None
            try:
                with NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}-", delete=False) as stream:
                    temporary = Path(stream.name)
                    stream.write(content)
                temporary.replace(path)
            finally:
                if temporary is not None:
                    temporary.unlink(missing_ok=True)
        log.info("story graph: %s from prepared base %s", cache, selected.fingerprint)
        return cache

    tool = tool or Path(os.environ.get("STORYGRAPH_TOOL", TOOL))
    if not tool.exists():
        if (
            cache.is_file()
            and isinstance(previous, dict)
            and all(previous.get(key) == value for key, value in source.items())
        ):
            log.warning("story graph: converter unavailable, converter freshness unverified: %s", tool)
            return cache
        log.warning("story graph: converter unavailable: %s", tool)
        return None
    source["converter_sha256"] = hashlib.sha256(tool.read_bytes()).hexdigest()
    if cache.is_file() and previous == source:
        return cache
    cache.parent.mkdir(parents=True, exist_ok=True)
    tmp = cache.with_suffix(".tmp")
    try:
        cmd = [str(tool), str(selected.path), "--json", str(tmp)]
        subprocess.run(
            cmd,
            env={**os.environ, "JIVAT_BASE": str(selected.path)},
            check=True,
            capture_output=True,
            timeout=1800,
        )
    except (OSError, subprocess.SubprocessError) as err:
        log.warning("story graph: %s failed: %s", tool, err)
        return None
    tmp.replace(cache)
    temporary = stamp.with_suffix(".tmp")
    temporary.write_text(json.dumps(source), encoding="utf-8")
    temporary.replace(stamp)
    log.info("story graph: %s from base %s", cache, selected.fingerprint)
    return cache


def walk(expr: Expr | None) -> Iterator[Expr]:
    """The expression and all its subexpressions."""
    if not isinstance(expr, list) or not expr:
        return
    yield expr
    tag = expr[0]
    if tag == "field":
        yield from walk(expr[1])
    elif tag in ("call", "fn"):
        for a in expr[2:]:
            yield from walk(a)
    elif tag not in ("int", "str", "var", "inst", "sym", "param", "unknown"):
        for a in expr[1:]:
            yield from walk(a)


def _things(nodes: Iterable[Node]) -> set[str]:
    return {
        str(e[1])
        for n in nodes
        for e in _exprs([n.condition, n.condition_effects, n.effects])
        if e[0] == "sym" and len(e) > 1 and str(e[1]).startswith("IT")
    }


def _exprs(data: object) -> Iterator[Expr]:
    """Every expression in a node's parts: conditions, and effects (dicts whose values hold them)."""
    if isinstance(data, dict):
        for v in data.values():
            yield from _exprs(v)
    elif isinstance(data, list) and data and isinstance(data[0], str):
        yield from walk(data)
    elif isinstance(data, list):
        for v in data:
            yield from _exprs(v)


def variables(expr: Expr | None) -> set[str]:
    """Global variables the expression reads (script functions it calls are not followed)."""
    return {e[1] for e in walk(expr) if e[0] == "var"}


def is_known(expr: Expr | None) -> bool:
    return not any(e[0] == "unknown" for e in walk(expr))


def render(expr: Expr | None) -> str:
    """Readable text, like the converter's --node view."""
    if expr is None:
        return "always"
    tag = expr[0]
    if tag == "int":
        return expr[2] if len(expr) > 2 else str(expr[1])
    if tag == "str":
        return f'"{expr[1]}"'
    if tag == "var":
        return expr[1] + (f"[{expr[2]}]" if len(expr) > 2 else "")
    if tag == "field":
        index = ""
        if len(expr) > 3:
            index = f"[{expr[4] if len(expr) > 4 else expr[3]}]"
        return f"{render(expr[1])}.{expr[2].lower()}{index}"
    if tag == "inst":
        return expr[1].lower() if expr[1] in ("SELF", "OTHER", "HERO") else expr[1]
    if tag == "sym":
        return expr[1]
    if tag == "param":
        return f"${expr[1]}"
    if tag in ("call", "fn"):
        return f"{expr[1]}({', '.join(render(a) for a in expr[2:])})"
    if tag == "cases":
        pairs = [f"{_wrap(expr[i])} -> {_wrap(expr[i + 1])}" for i in range(1, len(expr) - 1, 2)]
        return "case " + "; ".join(pairs) + "; else 0"
    if tag == "unknown":
        return f"?{expr[1]}"
    if tag == "!":
        return "!" + _wrap(expr[1])
    if tag == "neg":
        return "-" + _wrap(expr[1])
    if tag in _BINARY:
        return f" {tag} ".join(_wrap(a) for a in expr[1:])
    return f"{tag}({', '.join(_wrap(a) for a in expr[1:])})"


def _wrap(expr: Expr) -> str:
    text = render(expr)
    if expr[0] == "cases" or (expr[0] in _BINARY):
        return f"({text})"
    return text
