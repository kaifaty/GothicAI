"""Parity, isolation, invalidation and scale fast-path tests for validator & StoryGuard (#3324)."""

from __future__ import annotations

import copy
from types import SimpleNamespace
from typing import Any

from gothic_ai import errands, programs, validator
from gothic_ai.gamedata.storygraph import Node, Quest, StoryGraph, Var
from gothic_ai.storyguard import StoryGuard
from gothic_ai.validator import (
    ENDINGS,
    LOG_FAILED,
    LOG_OBSOLETE,
    LOG_RUNNING,
    LOG_SUCCESS,
    Patches,
    Rules,
    Story,
    WorldState,
    _constant,
    validate,
)

HILDA = "BAU_951_HILDA"
LOBART = "BAU_950_LOBART"
VINO = "BAU_952_VINO"
MALETH = "BAU_954_MALETH"


def _set_step(var: str, value: Any) -> dict[str, Any]:
    return {"do": "set", "target": ["var", var], "value": value}


def _legacy_sets(effect: dict[str, Any], var: str) -> int | None:
    if effect.get("do") != "set" or str(effect.get("var", "")).upper() != var:
        return None
    return _constant(effect.get("value"))


def _legacy_endings(story: Story, quest: str) -> list[str]:
    quest = quest.upper()
    out: set[str] = set()
    if (q := story.graph.quests.get(quest)) is not None:
        out = (q.success | q.failed | q.obsolete) - set(story.patches.programs)
    for id in [*story.patches.nodes, *(k for k in story.patches.programs if ":" not in k)]:
        if any(_legacy_sets(e, quest) in ENDINGS for e in story.effects_of(id)):
            out.add(id)
    return sorted(out)


def _legacy_written(story: Story, var: str, now: int) -> frozenset[int] | None:
    info = story.graph.vars.get(var)
    out = {now}
    writers: list[tuple[str | None, list[dict[str, Any]]]] = []
    if info is not None:
        if info.others:
            return None
        for w in info.writers:
            node = story.graph.nodes.get(w)
            if node is not None and w not in story.patches.programs:
                writers.append((node.npc, node.effects))
    for id in [*story.patches.nodes, *(k for k in story.patches.programs if ":" not in k)]:
        if (npc := story.owner(id)) is not None:
            writers.append((npc, story.effects_of(id)))
    for t in story.patches.triggers.values():
        writers.append((None, programs.effects(t.get("steps"))))
    for npc, effects in writers:
        if npc is not None and story.state.dead(npc):
            continue
        for e in effects:
            if e.get("do") != "set" or str(e.get("var", "")).upper() != var:
                continue
            v = _constant(e.get("value"))
            if v is None:
                return None
            out.add(v)
    return frozenset(out)


def _build_parity_graph() -> StoryGraph:
    nodes = {
        "DIA_LOBART_END": Node(
            id="DIA_LOBART_END",
            kind="dialog",
            npc=LOBART,
            description="End Q1",
            effects=[{"do": "set", "var": "MIS_Q1", "value": ["int", LOG_SUCCESS]}],
            writes={"MIS_Q1"},
            condition=["==", ["var", "VAR_CONST"], ["int", 5]],
        ),
        "DIA_HILDA_END": Node(
            id="DIA_HILDA_END",
            kind="dialog",
            npc=HILDA,
            description="End Q2",
            effects=[{"do": "set", "var": "MIS_Q2", "value": ["int", LOG_SUCCESS]}],
            writes={"MIS_Q2"},
            condition=["==", ["var", "VAR_CONST"], ["int", 3]],
        ),
        "DIA_VINO_OVERRIDE": Node(
            id="DIA_VINO_OVERRIDE",
            kind="dialog",
            npc=VINO,
            description="Old Q3 end",
            effects=[{"do": "set", "var": "MIS_Q3", "value": ["int", LOG_SUCCESS]}],
            writes={"MIS_Q3"},
            condition=None,
        ),
        "DIA_MALETH_VAR": Node(
            id="DIA_MALETH_VAR",
            kind="dialog",
            npc=MALETH,
            description="Set var",
            effects=[{"do": "set", "var": "VAR_CONST", "value": ["int", 3]}],
            writes={"VAR_CONST"},
            condition=None,
        ),
    }
    quests = {
        "MIS_Q1": Quest("MIS_Q1", {"TOPIC_Q1": "Q1"}, set(), {"DIA_LOBART_END"}, set(), set(), set()),
        "MIS_Q2": Quest("MIS_Q2", {"TOPIC_Q2": "Q2"}, set(), {"DIA_HILDA_END"}, set(), set(), set()),
        "MIS_Q3": Quest("MIS_Q3", {"TOPIC_Q3": "Q3"}, set(), {"DIA_VINO_OVERRIDE"}, set(), set(), set()),
        "MIS_Q4": Quest("MIS_Q4", {"TOPIC_Q4": "Q4"}, set(), set(), set(), set(), set()),
        "MIS_OWNERLESS": Quest("MIS_OWNERLESS", {"TOPIC_O": "O"}, set(), set(), set(), set(), set()),
    }
    variables = {
        "VAR_CONST": Var(
            readers={"DIA_LOBART_END", "DIA_HILDA_END"},
            writers={"DIA_MALETH_VAR"},
            others=set(),
        ),
        "VAR_DEAD_NONCONST": Var(readers=set(), writers=set(), others=set()),
        "VAR_ALIVE_NONCONST": Var(readers=set(), writers=set(), others=set()),
        "VAR_TRIGGER_NONCONST": Var(readers=set(), writers=set(), others=set()),
        "VAR_OTHERS": Var(readers=set(), writers=set(), others={"ZS_DEAD"}),
        "VAR_BOOL_SET": Var(readers=set(), writers=set(), others=set()),
    }
    return StoryGraph(nodes=nodes, functions={}, instances={}, vars=variables, quests=quests)


def test_story_patch_index_exact_parity_and_isolation() -> None:
    graph = _build_parity_graph()
    state = WorldState(
        vars={
            "MIS_Q1": LOG_RUNNING,
            "MIS_Q2": LOG_RUNNING,
            "MIS_Q3": LOG_RUNNING,
            "MIS_Q4": LOG_RUNNING,
            "MIS_OWNERLESS": LOG_RUNNING,
            "VAR_CONST": 0,
            "VAR_DEAD_NONCONST": 0,
            "VAR_ALIVE_NONCONST": 0,
            "VAR_TRIGGER_NONCONST": 0,
            "VAR_OTHERS": 0,
            "VAR_BOOL_SET": 0,
            "KAPITEL": 2,
        },
        npcs={HILDA: "alive", LOBART: "dead", VINO: "alive", MALETH: "alive"},
        names={HILDA: "Hilda", LOBART: "Lobart", VINO: "Vino", MALETH: "Maleth"},
        symbols={
            HILDA: "npc",
            LOBART: "npc",
            VINO: "npc",
            MALETH: "npc",
            "MIS_Q1": "var",
            "MIS_Q2": "var",
            "MIS_Q3": "var",
            "MIS_Q4": "var",
            "VAR_CONST": "var",
            "VAR_ALIVE_NONCONST": "var",
        },
    )
    ops: list[dict[str, Any]] = [
        {"op": "vars", "vars": {"DIR_STAGE": 0}},
        {
            "op": "add_node",
            "node": {
                "id": "DIR_Q1_REPAIR",
                "npc": HILDA,
                "description": "Repair Q1",
                "lines": [{"speaker": "self", "text": "Done."}],
                "effects": [
                    {"do": "set", "var": "MIS_Q1", "value": LOG_OBSOLETE},
                    {"do": "set", "var": "VAR_BOOL_SET", "value": True},
                ],
                "program": [_set_step("VAR_CONST", ["int", 5])],
            },
        },
        {
            "op": "add_node",
            "node": {
                "id": "DIR_DEAD_NODE",
                "npc": LOBART,
                "description": "Dead writer",
                "lines": [{"speaker": "self", "text": "Dead."}],
                "program": [_set_step("VAR_DEAD_NONCONST", ["var", "UNKNOWN_X"])],
            },
        },
        {
            "op": "add_node",
            "node": {
                "id": "DIR_ALIVE_NONCONST",
                "npc": VINO,
                "description": "Living nonconst",
                "lines": [{"speaker": "self", "text": "Dynamic."}],
                "program": [_set_step("VAR_ALIVE_NONCONST", ["+", ["var", "VAR_CONST"], ["int", 1]])],
            },
        },
        # Replaces DIA_VINO_OVERRIDE: stops ending MIS_Q3, now fails MIS_Q4 instead.
        {"op": "program", "node": "DIA_VINO_OVERRIDE", "steps": [_set_step("MIS_Q4", ["int", LOG_FAILED])]},
        # Condition program (contains ":") must never appear in endings or writers.
        {
            "op": "program",
            "node": "DIA_HILDA_END",
            "part": "condition",
            "steps": [{"do": "return", "value": ["int", 1]}],
        },
        # Program key absent from graph.nodes and patches.nodes: included in endings, skipped in _written.
        {
            "op": "program",
            "node": "DIA_OWNERLESS_PROG",
            "steps": [
                _set_step("MIS_OWNERLESS", ["int", LOG_SUCCESS]),
                _set_step("VAR_CONST", ["int", 99]),
            ],
        },
        # Overlapping key in both patches.nodes and patches.programs -> patches.nodes wins, no double work.
        {
            "op": "program",
            "node": "DIR_Q1_REPAIR",
            "steps": [_set_step("VAR_CONST", ["int", 77])],
        },
        {
            "op": "trigger",
            "id": "DIR_TRIG_CONST",
            "on": "state",
            "repeat": False,
            "steps": [_set_step("VAR_CONST", ["int", 9])],
        },
        {
            "op": "trigger",
            "id": "DIR_TRIG_DYN",
            "on": "state",
            "repeat": True,
            "steps": [_set_step("VAR_TRIGGER_NONCONST", ["var", "SOME_DYN"])],
        },
    ]
    base_patches = Patches.of(ops[:3])
    full_patches = base_patches.then(ops[3:])
    story = Story(graph, state, full_patches)

    # Exact parity on endings() for every quest (plus unknown quest).
    for quest in (*graph.quests, "MIS_UNKNOWN"):
        assert story.endings(quest) == _legacy_endings(story, quest), quest
    assert story.endings("MIS_Q3") == []
    assert story.endings("MIS_Q4") == ["DIA_VINO_OVERRIDE"]
    assert story.endings("MIS_OWNERLESS") == ["DIA_OWNERLESS_PROG"]

    # Exact parity on _written() and var_values() for all variable classes.
    for var in (
        "VAR_CONST",
        "VAR_DEAD_NONCONST",
        "VAR_ALIVE_NONCONST",
        "VAR_TRIGGER_NONCONST",
        "VAR_OTHERS",
        "VAR_BOOL_SET",
    ):
        assert story._written(var, 0) == _legacy_written(story, var, 0), var
    assert story.var_values("VAR_CONST") == frozenset({0, 3, 5, 9})
    assert story.var_values("VAR_DEAD_NONCONST") == frozenset({0})
    assert story.var_values("VAR_ALIVE_NONCONST") is None
    assert story.var_values("VAR_TRIGGER_NONCONST") is None
    assert story.var_values("VAR_OTHERS") is None
    assert story.var_values("VAR_BOOL_SET") == frozenset({0, 1})
    assert story.var_values("DIR_TRIG_CONST") == frozenset({0, 1})
    assert story.var_values("DIR_TRIG_DYN") is None
    assert story.dead_ends() == ["MIS_OWNERLESS", "MIS_Q3"]

    # Late mutation of story.state.npcs (director.py pattern) is respected after dead_ends().
    story.state.npcs[MALETH] = "dead"
    story._values.clear()
    assert story._written("VAR_CONST", 0) == _legacy_written(story, "VAR_CONST", 0) == frozenset({0, 5, 9})

    # Same-size replacements and nested AST edits on mutable patches.nodes / programs / triggers,
    # plus replacing story.graph, must preserve exact parity on public endings() / _written() / dead_ends().
    story.patches.nodes["DIR_Q1_REPAIR"]["effects"][0]["value"] = LOG_RUNNING
    story.patches.nodes["DIR_Q1_REPAIR"]["program"][0]["value"] = ["int", 11]
    assert story.endings("MIS_Q1") == _legacy_endings(story, "MIS_Q1") == ["DIA_LOBART_END"]
    assert story._written("VAR_CONST", 0) == _legacy_written(story, "VAR_CONST", 0) == frozenset({0, 9, 11})

    story.patches.programs["DIA_VINO_OVERRIDE"] = [_set_step("MIS_Q3", ["int", LOG_SUCCESS])]
    assert story.endings("MIS_Q3") == _legacy_endings(story, "MIS_Q3") == ["DIA_VINO_OVERRIDE"]
    assert story.endings("MIS_Q4") == _legacy_endings(story, "MIS_Q4") == []

    story.patches.triggers["DIR_TRIG_CONST"]["steps"][0]["value"] = ["int", 17]
    assert story._written("VAR_CONST", 0) == _legacy_written(story, "VAR_CONST", 0) == frozenset({0, 11, 17})

    story._open.clear()
    story._values.clear()
    story.graph = StoryGraph(nodes={}, functions={}, instances={}, vars={}, quests={})
    assert story.endings("MIS_Q1") == _legacy_endings(story, "MIS_Q1") == []
    assert story.endings("MIS_Q3") == _legacy_endings(story, "MIS_Q3") == ["DIA_VINO_OVERRIDE"]
    assert story._written("VAR_CONST", 0) == _legacy_written(story, "VAR_CONST", 0) == frozenset({0, 11, 17})
    story.graph = graph

    # Malformed unrelated AST in a subsequent invalid op must not crash validate() via eager indexing,
    # even when op1 calls after.can_offer() -> after._written() -> _scoped_patch_index().
    malformed_ops = [
        {
            "op": "add_node",
            "node": {
                "id": "DIR_VALID_FIRST",
                "npc": HILDA,
                "description": "Valid first",
                "condition": ["==", ["var", "VAR_ALIVE_NONCONST"], ["int", 1]],
                "lines": [{"speaker": "self", "text": "Hi."}],
            },
        },
        {
            "op": "add_node",
            "node": {
                "id": "DIR_MALFORMED_VAL",
                "npc": HILDA,
                "description": "Bad set value",
                "lines": [{"speaker": "self", "text": "Oops."}],
                "effects": [{"do": "set", "var": "VAR_CONST", "value": ["int"]}],
                "program": [_set_step("VAR_CONST", ["int", "bad"])],
            },
        },
    ]
    errs = validate(malformed_ops, Story(graph, state, full_patches), Rules.of(graph))
    assert errs == ["VAR_CONST: значение — целое число"]

    # Verify both branches of Story.running() (sparse state.vars < graph.quests as well as full state).
    assert Story(graph, WorldState(vars={"MIS_Q2": LOG_RUNNING})).running() == ["MIS_Q2"]

    # Mutation isolation of Patches.then(), WorldState.merge(), and Story.symbols.
    snap_base = copy.deepcopy(base_patches)
    full_patches.nodes["DIR_Q1_REPAIR"]["effects"].append({"do": "xp", "amount": 10})
    full_patches.vars["DIR_STAGE"] = 999
    assert base_patches == snap_base

    other_state = WorldState(vars={"VAR_CONST": 42}, npcs={HILDA: "dead"}, symbols={"NEW_SYM": "var"})
    merged = state.merge(other_state)
    merged.vars["VAR_CONST"] = -1
    merged.symbols["MUTATED"] = "var"
    assert state.vars["VAR_CONST"] == 0
    assert "MUTATED" not in state.symbols and "MUTATED" not in other_state.symbols

    syms = story.symbols
    syms["LEAKED"] = "var"
    assert "LEAKED" not in story.symbols


def test_validator_scale_fast_path_avoids_quadratic_ast_walks_and_deepcopy(monkeypatch: Any) -> None:
    n_quests = 50
    n_patch_nodes = 80
    n_triggers = 40
    nodes: dict[str, Node] = {}
    quests: dict[str, Quest] = {}
    variables: dict[str, Var] = {}
    state_vars: dict[str, int] = {"KAPITEL": 1}
    state_symbols: dict[str, str] = {HILDA: "npc", VINO: "npc"}

    for i in range(n_quests):
        q = f"MIS_Q{i:03d}"
        v = f"VAR_V{i:03d}"
        nid = f"DIA_END_{i:03d}"
        nodes[nid] = Node(
            id=nid,
            kind="dialog",
            npc=HILDA,
            description=f"End {i}",
            effects=[{"do": "set", "var": q, "value": ["int", LOG_SUCCESS]}],
            writes={q},
            condition=["==", ["var", v], ["int", 1]],
        )
        quests[q] = Quest(q, {f"TOPIC_{i}": q}, set(), {nid}, set(), set(), set())
        variables[v] = Var(readers={nid}, writers=set(), others=set())
        state_vars[q] = LOG_RUNNING
        state_vars[v] = 0
        state_symbols[q] = "var"
        state_symbols[v] = "var"
    for i in range(400):
        state_symbols[f"SYM_EXTRA_{i:03d}"] = "item"

    graph = StoryGraph(nodes=nodes, functions={}, instances={}, vars=variables, quests=quests)
    state = WorldState(
        vars=state_vars,
        npcs={HILDA: "alive", VINO: "alive"},
        names={HILDA: "Hilda", VINO: "Vino"},
        symbols=state_symbols,
    )

    patch_ops: list[dict[str, Any]] = []
    for i in range(n_patch_nodes):
        target_var = f"VAR_V{i % n_quests:03d}"
        patch_ops.append(
            {
                "op": "add_node",
                "node": {
                    "id": f"DIR_NODE_{i:03d}",
                    "npc": VINO,
                    "description": f"Node {i}",
                    "lines": [{"speaker": "self", "text": "Hi."}],
                    "program": [_set_step(target_var, ["int", 1])],
                },
            }
        )
    for i in range(n_triggers):
        patch_ops.append(
            {
                "op": "trigger",
                "id": f"DIR_TRIG_{i:03d}",
                "on": "state",
                "steps": [_set_step(f"VAR_V{i % n_quests:03d}", ["int", 1])],
            }
        )

    story = Story(graph, state, Patches.of(patch_ops))
    rules = Rules.of(graph)

    effect_calls = 0
    orig_effects = programs.effects

    def spy_effects(steps: Any) -> list[dict[str, Any]]:
        nonlocal effect_calls
        effect_calls += 1
        return orig_effects(steps)

    deepcopy_calls = 0
    orig_deepcopy = copy.deepcopy

    def spy_deepcopy(obj: Any, *args: Any, **kwargs: Any) -> Any:
        nonlocal deepcopy_calls
        deepcopy_calls += 1
        return orig_deepcopy(obj, *args, **kwargs)

    symbol_builds = 0
    orig_symbols = validator.Story.symbols.fget

    def spy_symbols(self: Story) -> dict[str, str]:
        nonlocal symbol_builds
        symbol_builds += 1
        assert orig_symbols is not None
        return orig_symbols(self)

    monkeypatch.setattr(programs, "effects", spy_effects)
    monkeypatch.setattr(copy, "deepcopy", spy_deepcopy)
    monkeypatch.setattr(validator.Story, "symbols", property(spy_symbols))

    # dead_ends() builds one scoped patch index across all 50 quests & 50 vars (120 calls, not >12,000),
    # then clears the scoped index on exit so subsequent mutable-patch edits are never stale.
    assert story.dead_ends() == []
    assert effect_calls == n_patch_nodes + n_triggers
    assert not story._patch_index_active and story._patch_index is None

    # validate() with 20 ops (including conditioned add_node checking vars via after.can_offer):
    # 0 deepcopy calls, 1 symbols build, and 1 scoped index pass each for after and story (2 * 120 calls).
    effect_calls = 0
    candidate_ops = [
        {"op": "vars", "vars": {f"DIR_NEW_V{i}": 0}} for i in range(10)
    ] + [
        {
            "op": "add_node",
            "node": {
                "id": f"DIR_CAND_{i}",
                "npc": HILDA,
                "description": f"Cand {i}",
                "condition": ["==", ["var", f"VAR_V{i:03d}"], ["int", 1]],
                "lines": [{"speaker": "self", "text": "Ok."}],
                "effects": [{"do": "set", "var": f"DIR_NEW_V{i}", "value": 1}],
            },
        }
        for i in range(10)
    ]
    errors = validate(candidate_ops, story, rules)
    assert errors == []
    assert deepcopy_calls == 0
    assert symbol_builds == 1
    assert effect_calls == 2 * (n_patch_nodes + n_triggers)
    assert not story._patch_index_active and story._patch_index is None


def test_storyguard_harm_caches_checked_items_and_invalidates(monkeypatch: Any) -> None:
    nodes: dict[str, Node] = {
        f"DIA_FILLER_{i:03d}": Node(
            id=f"DIA_FILLER_{i:03d}",
            kind="dialog",
            npc=VINO,
            description="",
            effects=[],
            writes=set(),
            condition=["==", ["var", f"V_{i}"], ["int", 1]],
        )
        for i in range(250)
    }
    nodes["DIA_LOBART_RELIC"] = Node(
        id="DIA_LOBART_RELIC",
        kind="dialog",
        npc=LOBART,
        description="",
        effects=[],
        writes=set(),
        condition=["call", "NPC_HASITEMS", ["inst", "SELF"], ["sym", "ITMI_RELIC"]],
    )
    nodes["DIA_HILDA_GOLD"] = Node(
        id="DIA_HILDA_GOLD",
        kind="dialog",
        npc=HILDA,
        description="",
        effects=[],
        writes=set(),
        condition=["call", "NPC_HASITEMS", ["inst", "SELF"], ["sym", "ITMI_GOLD"]],
    )
    nodes["DIA_INST_LETTER"] = Node(
        id="DIA_INST_LETTER",
        kind="dialog",
        npc=VINO,
        description="",
        effects=[],
        writes=set(),
        condition=["call", "NPC_HASITEMS", ["inst", "HILDA_REF"], ["sym", "ITWR_LETTER"]],
    )
    graph = StoryGraph(
        nodes=nodes,
        functions={},
        instances={"HILDA_REF": HILDA},
        vars={},
        quests={},
    )

    calls = 0
    orig_checked = errands.checked_items

    def spy_checked(g: StoryGraph | None) -> dict[str, set[str]]:
        nonlocal calls
        calls += 1
        return orig_checked(g)

    monkeypatch.setattr(errands, "checked_items", spy_checked)

    guard = StoryGuard(graph)
    assert calls == 0  # lazy until harm() checks an item

    for _ in range(100):
        assert "сюжетного владельца" in (guard.harm(VINO, target=LOBART, item="ITMI_RELIC") or "")
        assert "сюжетного владельца" in (guard.harm(HILDA, target=VINO, item="ITWR_LETTER") or "")
        assert guard.harm(VINO, target=MALETH, item="ITMI_RELIC") is None
        assert guard.harm(VINO, target=HILDA, item="ITMI_GOLD") is None
        assert guard.harm(VINO, target=LOBART) is None
    assert calls == 1

    # Mutating graph.nodes invalidates the cache automatically via _nodes_sig_now().
    graph.nodes["DIA_VINO_CROWN"] = Node(
        id="DIA_VINO_CROWN",
        kind="dialog",
        npc=VINO,
        description="",
        effects=[],
        writes=set(),
        condition=["call", "NPC_HASITEMS", ["inst", "SELF"], ["sym", "ITMI_CROWN"]],
    )
    assert "сюжетного владельца" in (guard.harm(LOBART, target=VINO, item="ITMI_CROWN") or "")
    assert calls == 2
    assert guard.harm(LOBART, target=MALETH, item="ITMI_CROWN") is None
    assert calls == 2

    # Same-size in-place mutation of graph.instances (alias holder) invalidates the cache immediately.
    graph.instances["HILDA_REF"] = MALETH
    assert "сюжетного владельца" in (guard.harm(LOBART, target=MALETH, item="ITWR_LETTER") or "")
    assert guard.harm(HILDA, target=VINO, item="ITWR_LETTER") is None
    assert calls == 3
    assert guard.harm(LOBART, target=MALETH, item="ITWR_LETTER") is not None
    assert calls == 3

    # Rebinding graph.instances (same size, different mapping) also invalidates the cache.
    graph.instances = {"HILDA_REF": HILDA}
    assert "сюжетного владельца" in (guard.harm(HILDA, target=VINO, item="ITWR_LETTER") or "")
    assert guard.harm(LOBART, target=MALETH, item="ITWR_LETTER") is None
    assert calls == 4

    # Same-size in-place replacement of an existing graph.nodes entry invalidates the cache.
    graph.nodes["DIA_VINO_CROWN"] = Node(
        id="DIA_VINO_CROWN",
        kind="dialog",
        npc=MALETH,
        description="",
        effects=[],
        writes=set(),
        condition=["call", "NPC_HASITEMS", ["inst", "SELF"], ["sym", "ITMI_CROWN"]],
    )
    assert "сюжетного владельца" in (guard.harm(LOBART, target=MALETH, item="ITMI_CROWN") or "")
    assert guard.harm(LOBART, target=VINO, item="ITMI_CROWN") is None
    assert calls == 5

    # Replacing guard.graph invalidates the cache and serves the new graph.
    empty_graph = StoryGraph(nodes={}, functions={}, instances={}, vars={}, quests={})
    guard.graph = empty_graph
    assert guard.harm(LOBART, target=MALETH, item="ITMI_CROWN") is None
    assert calls == 6

    # Non-StoryGraph stub falls back conservatively without stale caching.
    stub = SimpleNamespace(nodes=nodes, npc=lambda name: name)
    stub_guard = StoryGuard(None)
    stub_guard.graph = stub  # type: ignore[assignment]
    assert "сюжетного владельца" in (stub_guard.harm(VINO, target=LOBART, item="ITMI_RELIC") or "")
    assert "сюжетного владельца" in (stub_guard.harm(VINO, target=LOBART, item="ITMI_RELIC") or "")
    assert calls == 8
