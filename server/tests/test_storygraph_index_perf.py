import copy
import dataclasses
import pickle
from collections.abc import Iterator
from typing import Any

import pytest

from gothic_ai.gamedata import storygraph
from gothic_ai.gamedata.storygraph import Node, Quest, StoryGraph, Var, from_dict, to_dict


def _ref_walk(expr: list | None) -> Iterator[list]:
    if not isinstance(expr, list) or not expr:
        return
    yield expr
    tag = expr[0]
    if tag == "field":
        yield from _ref_walk(expr[1])
    elif tag in ("call", "fn"):
        for arg in expr[2:]:
            yield from _ref_walk(arg)
    elif tag not in ("int", "str", "var", "inst", "sym", "param", "unknown"):
        for arg in expr[1:]:
            yield from _ref_walk(arg)


def _ref_exprs(data: object) -> Iterator[list]:
    if isinstance(data, dict):
        for val in data.values():
            yield from _ref_exprs(val)
    elif isinstance(data, list) and data and isinstance(data[0], str):
        yield from _ref_walk(data)
    elif isinstance(data, list):
        for val in data:
            yield from _ref_exprs(val)


def _ref_things(nodes: Any) -> set[str]:
    return {
        str(e[1])
        for n in nodes
        for e in _ref_exprs([n.condition, n.condition_effects, n.effects])
        if e[0] == "sym" and len(e) > 1 and str(e[1]).startswith("IT")
    }


def _ref_dialogs_of(graph: StoryGraph, npc: str) -> list[Node]:
    target = npc.upper()
    return sorted(
        (n for n in graph.nodes.values() if n.kind != "choice" and n.npc == target),
        key=lambda n: (n.nr, n.id),
    )


def _ref_quests_of(graph: StoryGraph, npc: str) -> list[Quest]:
    target = npc.upper()
    return [
        q
        for q in graph.quests.values()
        if any(
            graph.nodes[m].npc == target
            for m in (q.running | q.success | q.failed | q.obsolete | q.other)
        )
    ]


def _ref_things_of(graph: StoryGraph, npc: str) -> set[str]:
    target = npc.upper()
    own = [n for n in graph.nodes.values() if n.npc == target]
    quests = {v for n in own for v in n.writes | n.reads if v in graph.quests}
    ids = {m for v in quests if (var := graph.vars.get(v)) for m in var.readers | var.writers}
    related = [graph.nodes[i] for i in ids if i in graph.nodes and graph.nodes[i].npc != target]
    return _ref_things([*own, *related])


def _assert_parity(graph: StoryGraph, npcs: list[str]) -> None:
    assert graph.things() == _ref_things(graph.nodes.values())
    for npc in npcs:
        for variant in (npc, npc.lower(), npc.title()):
            assert graph.dialogs_of(variant) == _ref_dialogs_of(graph, variant)
            try:
                ref_quests = _ref_quests_of(graph, variant)
            except KeyError as ref_err:
                with pytest.raises(KeyError) as got_err:
                    graph.quests_of(variant)
                assert got_err.value.args == ref_err.args
            else:
                assert graph.quests_of(variant) == ref_quests
            assert graph.things_of(variant) == _ref_things_of(graph, variant)


def _make_node(
    node_id: str,
    npc: str,
    *,
    kind: str = "dialog",
    nr: int = 0,
    condition: list | None = None,
    condition_effects: list[dict] | None = None,
    effects: list[dict] | None = None,
    reads: set[str] | None = None,
    writes: set[str] | None = None,
    parents: list[str] | None = None,
) -> Node:
    return Node(
        id=node_id,
        kind=kind,
        npc=npc,
        description=node_id,
        effects=effects or [],
        writes=writes or set(),
        condition=condition,
        nr=nr,
        reads=reads or set(),
        condition_effects=condition_effects or [],
        parents=parents or [],
    )


def _make_rich_graph() -> StoryGraph:
    nodes = {
        "DIA_LOBART_B": _make_node(
            "DIA_LOBART_B",
            "BAU_950_LOBART",
            nr=0,
            condition=["&&", ["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", "ITPL_BEET"]], ["sym"]],
            writes={"MIS_PATROL", "MIS_NOT_A_QUEST", "MIS_NO_VAR"},
            reads={"MIS_RUEBEN"},
            effects=[
                {"do": "xp", "amount": ["int", 10], "when": ["==", ["sym", "DIA_LOBART_A"], ["int", 1]]},
                {"do": "log", "text": ["str", "ITFO_IGNORED_STRING"]},
            ],
        ),
        "DIA_LOBART_A": _make_node(
            "DIA_LOBART_A",
            "BAU_950_LOBART",
            nr=0,
            condition_effects=[
                {"do": "call", "call": ["fn", "CHECK_ITEM", ["sym", "ITMI_RAKE"], ["sym", "TOPIC_RUEBEN"]]},
            ],
            writes={"MIS_RUEBEN"},
            effects=[
                {"do": "set", "var": "MIS_RUEBEN", "value": ["int", 2]},
                {"do": "nop", "arg": ["var", "IT_VAR_EXCLUDED"]},
            ],
        ),
        "DIA_LOBART_HIGH": _make_node(
            "DIA_LOBART_HIGH",
            "BAU_950_LOBART",
            nr=5,
            condition=["==", ["field", ["inst", "SELF"], "AIVAR", 1], ["sym", "itpl_lowercase"]],
        ),
        "DIA_LOBART_NEG": _make_node(
            "DIA_LOBART_NEG",
            "BAU_950_LOBART",
            nr=-1,
            effects=[
                {
                    "do": "cases",
                    "val": ["cases", ["==", ["sym", "ITMI_GOLD"], ["int", 1]], ["int", 1]],
                }
            ],
        ),
        "DIA_LOBART_CHOICE": _make_node(
            "DIA_LOBART_CHOICE",
            "BAU_950_LOBART",
            kind="choice",
            nr=0,
            parents=["DIA_LOBART_B"],
            writes={"MIS_RUEBEN"},
            condition_effects=[{"do": "check", "item": ["sym", "ITMI_SCYTHE"]}],
        ),
        "DIA_LOBART_LOWER_NPC": _make_node(
            "DIA_LOBART_LOWER_NPC",
            "bau_950_lobart",
            nr=1,
            effects=[{"do": "give", "item": ["sym", "ITMI_LOWER_ONLY"]}],
        ),
        "DIA_HILDA_STEW": _make_node(
            "DIA_HILDA_STEW",
            "BAU_951_HILDA",
            nr=1,
            reads={"MIS_RUEBEN"},
            effects=[{"do": "give", "item": ["sym", "ITFO_STEW"]}],
        ),
        "DIA_LOTHAR_GUARD": _make_node(
            "DIA_LOTHAR_GUARD",
            "VLK_400_LOTHAR",
            nr=2,
            reads={"MIS_PATROL", "MIS_NOT_A_QUEST"},
            effects=[{"do": "give", "item": ["sym", "ITMI_LOTHAR_RING"]}],
        ),
        "DIA_XARDAS_OTHER": _make_node(
            "DIA_XARDAS_OTHER",
            "NONE_100_XARDAS",
            nr=1,
            effects=[{"do": "give", "item": ["sym", "ITRU_TELEPORT"]}],
        ),
    }
    quests = {
        "MIS_PATROL": Quest(
            var="MIS_PATROL",
            topics={"TOPIC_PATROL": "Patrol"},
            running=set(),
            success=set(),
            failed=set(),
            obsolete={"DIA_LOBART_B"},
            other={"DIA_LOTHAR_GUARD"},
        ),
        "MIS_RUEBEN": Quest(
            var="MIS_RUEBEN",
            topics={"TOPIC_RUEBEN": "Turnips"},
            running={"DIA_LOBART_CHOICE"},
            success={"DIA_LOBART_A"},
            failed={"DIA_LOBART_B"},
            obsolete=set(),
            other=set(),
        ),
        "MIS_NO_VAR": Quest(
            var="MIS_NO_VAR",
            topics={"TOPIC_NO_VAR": "No Var"},
            running=set(),
            success=set(),
            failed=set(),
            obsolete=set(),
            other={"DIA_LOBART_B"},
        ),
    }
    vars_map = {
        "MIS_RUEBEN": Var(
            readers={"DIA_HILDA_STEW", "MISSING_READER_NODE"},
            writers={"DIA_LOBART_CHOICE", "DIA_LOBART_A", "MISSING_WRITER_NODE"},
            others={"ZS_DEAD"},
        ),
        "MIS_PATROL": Var(
            readers={"DIA_LOTHAR_GUARD"},
            writers={"DIA_LOBART_B"},
            others=set(),
        ),
        "MIS_NOT_A_QUEST": Var(
            readers={"DIA_LOTHAR_GUARD"},
            writers={"DIA_LOBART_B"},
            others=set(),
        ),
    }
    return StoryGraph(
        nodes=nodes,
        functions={"FN": {"name": "FN"}},
        instances={"HILDA": "BAU_951_HILDA"},
        vars=vars_map,
        quests=quests,
    )


def _warm_all(graph: StoryGraph, npcs: list[str]) -> None:
    for npc in npcs:
        graph.dialogs_of(npc)
        graph.quests_of(npc)
        graph.things_of(npc)
    graph.things()


RICH_NPCS = ["BAU_950_LOBART", "BAU_951_HILDA", "VLK_400_LOTHAR", "NONE_100_XARDAS", "NONE_999_NOBODY"]


def test_parity_against_unindexed_reference_and_edge_cases():
    graph = _make_rich_graph()
    _assert_parity(graph, RICH_NPCS)

    # (nr, id) tie-breaking and choice exclusion
    assert [n.id for n in graph.dialogs_of("bau_950_lobart")] == [
        "DIA_LOBART_NEG",
        "DIA_LOBART_A",
        "DIA_LOBART_B",
        "DIA_LOBART_HIGH",
    ]
    # Non-uppercase Node.npc is excluded from *_of queries but included in graph.things()
    assert "ITMI_LOWER_ONLY" not in graph.things_of("bau_950_lobart")
    assert "ITMI_LOWER_ONLY" in graph.things()
    # Choice IT* symbols and cross-NPC quest references appear; non-IT* / non-quest vars do not
    assert graph.things_of("bau_950_lobart") == {
        "ITPL_BEET",
        "ITMI_RAKE",
        "ITMI_GOLD",
        "ITMI_SCYTHE",
        "ITFO_STEW",
        "ITMI_LOTHAR_RING",
    }
    # Insertion order of self.quests preserved; multiple movers on the same quest yield quest once
    assert [q.var for q in graph.quests_of("bau_950_lobart")] == ["MIS_PATROL", "MIS_RUEBEN", "MIS_NO_VAR"]

    # from_dict / to_dict round-trip (cold vs warmed)
    cold = _make_rich_graph()
    assert to_dict(graph) == to_dict(cold)
    round_tripped = from_dict(to_dict(graph))
    assert round_tripped == graph
    _assert_parity(round_tripped, RICH_NPCS)


def test_missing_mover_keyerror_parity_and_recovery():
    graph = _make_rich_graph()
    graph.quests["MIS_BROKEN"] = Quest(
        var="MIS_BROKEN",
        topics={},
        running={"DIA_LOTHAR_GUARD"},
        success={"DIA_MISSING_NODE"},
        failed=set(),
        obsolete=set(),
        other=set(),
    )

    for _ in range(2):
        with pytest.raises(KeyError, match="DIA_MISSING_NODE"):
            graph.quests_of("BAU_950_LOBART")
        with pytest.raises(KeyError, match="DIA_MISSING_NODE"):
            _ref_quests_of(graph, "BAU_950_LOBART")

    # Adding the missing node recovers immediately
    graph.nodes["DIA_MISSING_NODE"] = _make_node("DIA_MISSING_NODE", "BAU_950_LOBART", nr=9)
    _assert_parity(graph, RICH_NPCS)

    # Removing the broken quest while missing also recovers cleanly
    graph.quests["MIS_BROKEN_2"] = Quest(
        var="MIS_BROKEN_2",
        topics={},
        running={"DIA_STILL_MISSING"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    with pytest.raises(KeyError, match="DIA_STILL_MISSING"):
        graph.quests_of("BAU_950_LOBART")
    del graph.quests["MIS_BROKEN_2"]
    _assert_parity(graph, RICH_NPCS)


def test_dataclass_equality_repr_fields_asdict_copy_and_pickle():
    cold = _make_rich_graph()
    warm = _make_rich_graph()
    _warm_all(warm, RICH_NPCS)

    assert warm == cold
    assert repr(warm) == repr(cold)
    assert [f.name for f in dataclasses.fields(StoryGraph)] == [
        "nodes",
        "functions",
        "instances",
        "vars",
        "quests",
    ]
    asdict_warm = dataclasses.asdict(warm)
    assert set(asdict_warm) == {"nodes", "functions", "instances", "vars", "quests"}
    assert asdict_warm == dataclasses.asdict(cold)

    for candidate in (
        cold,
        warm,
        from_dict(to_dict(warm)),
        copy.copy(warm),
        copy.deepcopy(warm),
        pickle.loads(pickle.dumps(cold)),
        pickle.loads(pickle.dumps(warm)),
    ):
        assert isinstance(candidate.nodes, dict)
        assert isinstance(candidate.quests, dict)
        assert isinstance(candidate.vars, dict)

    shallow = copy.copy(warm)
    assert shallow == warm
    _warm_all(shallow, RICH_NPCS)
    shallow.nodes = {
        "DIA_SHALLOW_ONLY": _make_node(
            "DIA_SHALLOW_ONLY",
            "BAU_950_LOBART",
            effects=[{"do": "give", "item": ["sym", "ITMI_SHALLOW"]}],
        )
    }
    assert shallow.things() == {"ITMI_SHALLOW"}
    assert "ITMI_SHALLOW" not in warm.things()
    _assert_parity(warm, RICH_NPCS)

    deep = copy.deepcopy(warm)
    assert deep == warm
    deep.nodes["DIA_DEEP_ONLY"] = _make_node(
        "DIA_DEEP_ONLY",
        "BAU_950_LOBART",
        effects=[{"do": "give", "item": ["sym", "ITMI_DEEP"]}],
    )
    deep.quests["MIS_DEEP"] = Quest(
        var="MIS_DEEP",
        topics={},
        running={"DIA_DEEP_ONLY"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    assert "ITMI_DEEP" in deep.things_of("BAU_950_LOBART")
    assert "ITMI_DEEP" not in warm.things_of("BAU_950_LOBART")
    _assert_parity(warm, RICH_NPCS)

    unpickled = pickle.loads(pickle.dumps(warm))
    assert unpickled == warm
    _assert_parity(unpickled, RICH_NPCS)
    unpickled.nodes["DIA_PICKLE_NEW"] = _make_node(
        "DIA_PICKLE_NEW",
        "BAU_950_LOBART",
        effects=[{"do": "give", "item": ["sym", "ITMI_PICKLE"]}],
    )
    unpickled.quests["MIS_PICKLE"] = Quest(
        var="MIS_PICKLE",
        topics={},
        running={"DIA_PICKLE_NEW"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    unpickled.vars["MIS_PICKLE"] = Var(readers={"DIA_PICKLE_NEW"}, writers=set(), others=set())
    _assert_parity(unpickled, RICH_NPCS)


def test_caller_mutation_isolation():
    graph = _make_rich_graph()
    expected_dialogs = _ref_dialogs_of(graph, "BAU_950_LOBART")
    expected_quests = _ref_quests_of(graph, "BAU_950_LOBART")
    expected_npc_things = _ref_things_of(graph, "BAU_950_LOBART")
    expected_all_things = _ref_things(graph.nodes.values())

    dialogs = graph.dialogs_of("BAU_950_LOBART")
    dialogs.append(_make_node("DIA_BOGUS", "BAU_950_LOBART"))
    dialogs.pop(0)
    dialogs.clear()

    quests = graph.quests_of("BAU_950_LOBART")
    quests.append(
        Quest(
            var="MIS_BOGUS",
            topics={},
            running=set(),
            success=set(),
            failed=set(),
            obsolete=set(),
            other=set(),
        )
    )
    quests.clear()

    npc_things = graph.things_of("BAU_950_LOBART")
    npc_things.add("IT_BOGUS")
    npc_things.discard("ITPL_BEET")
    npc_things.clear()

    all_things = graph.things()
    all_things.add("IT_BOGUS")
    all_things.discard("ITPL_BEET")
    all_things.clear()

    assert graph.dialogs_of("BAU_950_LOBART") == expected_dialogs
    assert graph.quests_of("BAU_950_LOBART") == expected_quests
    assert graph.things_of("BAU_950_LOBART") == expected_npc_things
    assert graph.things() == expected_all_things


DICT_MUTATION_OPS = [
    "setitem_insert",
    "setitem_overwrite",
    "delitem",
    "pop_present",
    "pop_default_present",
    "pop_default_absent",
    "pop_missing_raises",
    "popitem",
    "clear",
    "update_mapping",
    "update_kwargs",
    "setdefault_absent",
    "setdefault_present",
    "ior",
]


@pytest.mark.parametrize("op_name", DICT_MUTATION_OPS)
def test_nodes_dict_mutations_invalidate_all_caches(op_name: str):
    graph = _make_rich_graph()
    _warm_all(graph, RICH_NPCS)

    new_node = _make_node(
        "DIA_LOBART_EXTRA",
        "BAU_950_LOBART",
        nr=1,
        writes={"MIS_RUEBEN"},
        effects=[{"do": "give", "item": ["sym", "ITMI_EXTRA_NODE"]}],
    )
    overwrite_node = _make_node(
        "DIA_HILDA_STEW",
        "BAU_951_HILDA",
        nr=3,
        reads={"MIS_RUEBEN"},
        effects=[{"do": "give", "item": ["sym", "ITFO_BREAD"]}],
    )

    if op_name == "setitem_insert":
        graph.nodes[new_node.id] = new_node
    elif op_name == "setitem_overwrite":
        graph.nodes["DIA_HILDA_STEW"] = overwrite_node
    elif op_name == "delitem":
        del graph.nodes["DIA_HILDA_STEW"]
    elif op_name == "pop_present":
        assert graph.nodes.pop("DIA_HILDA_STEW").id == "DIA_HILDA_STEW"
    elif op_name == "pop_default_present":
        assert graph.nodes.pop("DIA_HILDA_STEW", None) is not None
    elif op_name == "pop_default_absent":
        sentinel = object()
        assert graph.nodes.pop("NO_SUCH_NODE", sentinel) is sentinel
    elif op_name == "pop_missing_raises":
        with pytest.raises(KeyError):
            graph.nodes.pop("NO_SUCH_NODE")
    elif op_name == "popitem":
        graph.nodes.popitem()
    elif op_name == "clear":
        graph.nodes.clear()
        graph.nodes.clear()
        _assert_parity(graph, RICH_NPCS)
        # Re-populating a node + matching quest recovers from empty/missing-mover state
        graph.quests.clear()
        graph.nodes[new_node.id] = new_node
        graph.quests["MIS_RUEBEN"] = Quest(
            var="MIS_RUEBEN",
            topics={},
            running={new_node.id},
            success=set(),
            failed=set(),
            obsolete=set(),
            other=set(),
        )
    elif op_name == "update_mapping":
        graph.nodes.update({new_node.id: new_node})
    elif op_name == "update_kwargs":
        graph.nodes.update(DIA_LOBART_EXTRA=new_node)
    elif op_name == "setdefault_absent":
        assert graph.nodes.setdefault(new_node.id, new_node) is new_node
    elif op_name == "setdefault_present":
        existing = graph.nodes["DIA_HILDA_STEW"]
        assert graph.nodes.setdefault("DIA_HILDA_STEW", overwrite_node) is existing
    elif op_name == "ior":
        graph.nodes |= {new_node.id: new_node}

    _assert_parity(graph, RICH_NPCS)


@pytest.mark.parametrize("op_name", DICT_MUTATION_OPS)
def test_quests_dict_mutations_invalidate_all_caches(op_name: str):
    graph = _make_rich_graph()
    _warm_all(graph, RICH_NPCS)

    new_quest = Quest(
        var="MIS_NEW",
        topics={},
        running={"DIA_XARDAS_OTHER"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    overwrite_quest = Quest(
        var="MIS_RUEBEN",
        topics={},
        running={"DIA_LOTHAR_GUARD"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )

    if op_name == "setitem_insert":
        graph.quests["MIS_NEW"] = new_quest
    elif op_name == "setitem_overwrite":
        graph.quests["MIS_RUEBEN"] = overwrite_quest
    elif op_name == "delitem":
        del graph.quests["MIS_RUEBEN"]
    elif op_name == "pop_present":
        assert graph.quests.pop("MIS_RUEBEN").var == "MIS_RUEBEN"
    elif op_name == "pop_default_present":
        assert graph.quests.pop("MIS_RUEBEN", None) is not None
    elif op_name == "pop_default_absent":
        sentinel = object()
        assert graph.quests.pop("NO_SUCH_QUEST", sentinel) is sentinel
    elif op_name == "pop_missing_raises":
        with pytest.raises(KeyError):
            graph.quests.pop("NO_SUCH_QUEST")
    elif op_name == "popitem":
        graph.quests.popitem()
    elif op_name == "clear":
        graph.quests.clear()
        graph.quests.clear()
    elif op_name == "update_mapping":
        graph.quests.update({"MIS_NEW": new_quest})
    elif op_name == "update_kwargs":
        graph.quests.update(MIS_NEW=new_quest)
    elif op_name == "setdefault_absent":
        assert graph.quests.setdefault("MIS_NEW", new_quest) is new_quest
    elif op_name == "setdefault_present":
        existing = graph.quests["MIS_RUEBEN"]
        assert graph.quests.setdefault("MIS_RUEBEN", overwrite_quest) is existing
    elif op_name == "ior":
        graph.quests |= {"MIS_NEW": new_quest}

    _assert_parity(graph, RICH_NPCS)


@pytest.mark.parametrize("op_name", DICT_MUTATION_OPS)
def test_vars_dict_mutations_invalidate_all_caches(op_name: str):
    graph = _make_rich_graph()
    graph.quests["MIS_EXTRA"] = Quest(
        var="MIS_EXTRA",
        topics={},
        running={"DIA_XARDAS_OTHER"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    graph.nodes["DIA_LOBART_B"].reads.add("MIS_EXTRA")
    _warm_all(graph, RICH_NPCS)

    new_var = Var(readers={"DIA_XARDAS_OTHER"}, writers={"DIA_LOBART_B"}, others=set())
    overwrite_var = Var(readers={"DIA_LOTHAR_GUARD"}, writers={"DIA_LOBART_A"}, others=set())

    if op_name == "setitem_insert":
        graph.vars["MIS_EXTRA"] = new_var
    elif op_name == "setitem_overwrite":
        graph.vars["MIS_RUEBEN"] = overwrite_var
    elif op_name == "delitem":
        del graph.vars["MIS_RUEBEN"]
    elif op_name == "pop_present":
        assert graph.vars.pop("MIS_RUEBEN") is not None
    elif op_name == "pop_default_present":
        assert graph.vars.pop("MIS_RUEBEN", None) is not None
    elif op_name == "pop_default_absent":
        sentinel = object()
        assert graph.vars.pop("NO_SUCH_VAR", sentinel) is sentinel
    elif op_name == "pop_missing_raises":
        with pytest.raises(KeyError):
            graph.vars.pop("NO_SUCH_VAR")
    elif op_name == "popitem":
        graph.vars.popitem()
    elif op_name == "clear":
        graph.vars.clear()
        graph.vars.clear()
    elif op_name == "update_mapping":
        graph.vars.update({"MIS_EXTRA": new_var})
    elif op_name == "update_kwargs":
        graph.vars.update(MIS_EXTRA=new_var)
    elif op_name == "setdefault_absent":
        assert graph.vars.setdefault("MIS_EXTRA", new_var) is new_var
    elif op_name == "setdefault_present":
        existing = graph.vars["MIS_RUEBEN"]
        assert graph.vars.setdefault("MIS_RUEBEN", overwrite_var) is existing
    elif op_name == "ior":
        graph.vars |= {"MIS_EXTRA": new_var}

    _assert_parity(graph, RICH_NPCS)


def test_attribute_reassignment_invalidates_and_rewraps():
    graph = _make_rich_graph()
    other = _make_rich_graph()
    _warm_all(graph, RICH_NPCS)

    # Reassigning plain dicts wraps them in _TrackedDict and invalidates caches
    plain_nodes = {
        "DIA_NEW": _make_node(
            "DIA_NEW",
            "BAU_950_LOBART",
            nr=1,
            writes={"MIS_RUEBEN"},
            effects=[{"do": "give", "item": ["sym", "ITMI_REASSIGN_NODE"]}],
        )
    }
    graph.nodes = plain_nodes
    assert isinstance(graph.nodes, dict)
    _assert_parity(graph, RICH_NPCS)
    # Subsequent mutation on reassigned dict also invalidates
    graph.nodes["DIA_NEW_2"] = _make_node(
        "DIA_NEW_2",
        "BAU_951_HILDA",
        nr=1,
        effects=[{"do": "give", "item": ["sym", "ITFO_REASSIGN_2"]}],
    )
    _assert_parity(graph, RICH_NPCS)
    # Matching quest movers against reassigned plain_nodes succeeds with non-empty quests
    graph.quests = {
        "MIS_PLAIN": Quest(
            var="MIS_PLAIN",
            topics={},
            running={"DIA_NEW"},
            success=set(),
            failed=set(),
            obsolete=set(),
            other=set(),
        )
    }
    assert [q.var for q in graph.quests_of("BAU_950_LOBART")] == ["MIS_PLAIN"]
    _assert_parity(graph, RICH_NPCS)

    # Reassigning another _TrackedDict invalidates caches
    graph.nodes = other.nodes
    assert isinstance(graph.nodes, dict)
    _assert_parity(graph, RICH_NPCS)

    # Reassigning the exact same _TrackedDict object still bumps rebind counter and invalidates
    dict.__setitem__(
        graph.nodes,
        "DIA_BYPASS",
        _make_node(
            "DIA_BYPASS",
            "BAU_950_LOBART",
            nr=99,
            effects=[{"do": "give", "item": ["sym", "ITMI_SAME_REBIND"]}],
        ),
    )
    graph.nodes = graph.nodes
    _assert_parity(graph, RICH_NPCS)

    # Reassigning quests (plain dict, another _TrackedDict, same object)
    graph.quests = {
        "MIS_REASSIGN": Quest(
            var="MIS_REASSIGN",
            topics={},
            running={"DIA_HILDA_STEW"},
            success=set(),
            failed=set(),
            obsolete=set(),
            other=set(),
        )
    }
    assert isinstance(graph.quests, dict)
    _assert_parity(graph, RICH_NPCS)
    graph.quests["MIS_REASSIGN_2"] = Quest(
        var="MIS_REASSIGN_2",
        topics={},
        running={"DIA_LOTHAR_GUARD"},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    _assert_parity(graph, RICH_NPCS)
    graph.quests = other.quests
    _assert_parity(graph, RICH_NPCS)
    dict.__setitem__(
        graph.quests,
        "MIS_BYPASS",
        Quest(
            var="MIS_BYPASS",
            topics={},
            running={"DIA_XARDAS_OTHER"},
            success=set(),
            failed=set(),
            obsolete=set(),
            other=set(),
        ),
    )
    graph.quests = graph.quests
    _assert_parity(graph, RICH_NPCS)

    # Reassigning vars (plain dict, another _TrackedDict, same object)
    graph.vars = {"MIS_RUEBEN": Var(readers={"DIA_XARDAS_OTHER"}, writers={"DIA_LOBART_A"}, others=set())}
    assert isinstance(graph.vars, dict)
    _assert_parity(graph, RICH_NPCS)
    graph.vars["MIS_PATROL"] = Var(readers={"DIA_XARDAS_OTHER"}, writers={"DIA_LOBART_B"}, others=set())
    _assert_parity(graph, RICH_NPCS)
    graph.vars = other.vars
    _assert_parity(graph, RICH_NPCS)
    dict.__setitem__(
        graph.vars,
        "MIS_RUEBEN",
        Var(readers={"DIA_LOTHAR_GUARD"}, writers={"DIA_LOBART_A"}, others=set()),
    )
    graph.vars = graph.vars
    _assert_parity(graph, RICH_NPCS)


def _make_scale_graph(
    num_npcs: int = 200, dialogs_per_npc: int = 7, choices_per_npc: int = 4
) -> tuple[StoryGraph, list[str]]:
    npcs = [f"NPC_{i:04d}" for i in range(num_npcs)]
    nodes: dict[str, Node] = {}
    quests: dict[str, Quest] = {}
    vars_map: dict[str, Var] = {}

    for i, npc in enumerate(npcs):
        q_idx = i // 2
        q_var = f"MIS_SCALE_{q_idx:03d}"
        for d in range(dialogs_per_npc):
            node_id = f"DIA_{npc}_{d}"
            item_sym = f"ITMI_SCALE_{i}_{d}"
            nodes[node_id] = _make_node(
                node_id,
                npc,
                kind="dialog",
                nr=(dialogs_per_npc - d) // 2,
                condition=["&&", ["call", "NPC_HASITEMS", ["inst", "OTHER"], ["sym", item_sym]], ["int", 1]],
                reads={q_var} if d == 0 else set(),
                writes={q_var} if d == 1 else set(),
                effects=[{"do": "give", "item": ["sym", f"ITFO_SCALE_{i}_{d}"]}],
            )
        for c in range(choices_per_npc):
            node_id = f"DIA_{npc}_CHOICE_{c}"
            nodes[node_id] = _make_node(
                node_id,
                npc,
                kind="choice",
                nr=c,
                parents=[f"DIA_{npc}_0"],
                condition_effects=[{"do": "check", "item": ["sym", f"ITPL_SCALE_{i}_{c}"]}],
                writes={q_var} if c == 0 else set(),
            )

    for q_idx in range(num_npcs // 2):
        npc_a = npcs[2 * q_idx]
        npc_b = npcs[2 * q_idx + 1]
        q_var = f"MIS_SCALE_{q_idx:03d}"
        quests[q_var] = Quest(
            var=q_var,
            topics={f"TOPIC_{q_idx:03d}": f"Scale Quest {q_idx}"},
            running={f"DIA_{npc_a}_CHOICE_0"},
            success={f"DIA_{npc_b}_1"},
            failed=set(),
            obsolete=set(),
            other=set(),
        )
        vars_map[q_var] = Var(
            readers={f"DIA_{npc_a}_0", f"DIA_{npc_b}_0"},
            writers={f"DIA_{npc_a}_1", f"DIA_{npc_a}_CHOICE_0", f"DIA_{npc_b}_1"},
            others=set(),
        )

    return StoryGraph(nodes=nodes, functions={}, instances={}, vars=vars_map, quests=quests), npcs


def test_scale_2000_nodes_parity_and_no_rescan_or_rewalk(monkeypatch):
    graph, npcs = _make_scale_graph()
    assert len(graph.nodes) == 2200
    assert len(graph.quests) == 100

    # Compute unindexed reference expectations before installing spies
    expected_dialogs = {npc: _ref_dialogs_of(graph, npc) for npc in npcs}
    expected_quests = {npc: _ref_quests_of(graph, npc) for npc in npcs}
    expected_things_of = {npc: _ref_things_of(graph, npc) for npc in npcs}
    expected_things = _ref_things(graph.nodes.values())

    things_calls = 0
    walk_calls = 0
    is_choice_calls = 0
    movers_calls = 0

    orig_things = storygraph._things
    orig_walk = storygraph.walk
    orig_is_choice = Node.is_choice.fget
    orig_movers = Quest.movers
    assert orig_is_choice is not None

    def spy_things(nodes_iter):
        nonlocal things_calls
        things_calls += 1
        return orig_things(nodes_iter)

    def spy_walk(expr):
        nonlocal walk_calls
        walk_calls += 1
        return orig_walk(expr)

    def spy_is_choice(self_node: Node) -> bool:
        nonlocal is_choice_calls
        is_choice_calls += 1
        return orig_is_choice(self_node)

    def spy_movers(self_quest: Quest) -> set[str]:
        nonlocal movers_calls
        movers_calls += 1
        return orig_movers(self_quest)

    monkeypatch.setattr(storygraph, "_things", spy_things)
    monkeypatch.setattr(storygraph, "walk", spy_walk)
    monkeypatch.setattr(Node, "is_choice", property(spy_is_choice))
    monkeypatch.setattr(Quest, "movers", spy_movers)

    # Cold queries across all 200 NPCs: each index builds once and ASTs are walked at most once per node
    for npc in npcs:
        assert graph.dialogs_of(npc) == expected_dialogs[npc]
    assert is_choice_calls == len(graph.nodes)
    assert things_calls == 0 and walk_calls == 0

    for npc in npcs:
        assert graph.quests_of(npc) == expected_quests[npc]
    assert movers_calls == len(graph.quests)
    assert things_calls == 0 and walk_calls == 0

    for npc in npcs:
        assert graph.things_of(npc) == expected_things_of[npc]
    assert graph.things() == expected_things
    assert things_calls <= len(graph.nodes)
    assert walk_calls > 0
    cold_walk_calls = walk_calls
    cold_things_calls = things_calls

    # Repeated warm calls across all 200 NPCs perform zero rescans and zero AST walks
    for _ in range(2):
        for npc in npcs:
            assert graph.dialogs_of(npc) == expected_dialogs[npc]
            assert graph.quests_of(npc) == expected_quests[npc]
            assert graph.things_of(npc) == expected_things_of[npc]
        assert graph.things() == expected_things

    assert is_choice_calls == len(graph.nodes)
    assert movers_calls == len(graph.quests)
    assert things_calls == cold_things_calls
    assert walk_calls == cold_walk_calls

    # Single mutation triggers one clean rebuild, then returns to zero walks/rescans
    added = _make_node(
        "DIA_NPC_0000_ADDED",
        "NPC_0000",
        kind="dialog",
        nr=0,
        writes={"MIS_SCALE_000"},
        effects=[{"do": "give", "item": ["sym", "ITMI_SCALE_ADDED"]}],
    )
    graph.nodes[added.id] = added

    for npc in npcs:
        expected_d = _ref_dialogs_of(graph, npc)
        assert graph.dialogs_of(npc) == expected_d
        expected_q = _ref_quests_of(graph, npc)
        assert graph.quests_of(npc) == expected_q
        expected_t = _ref_things_of(graph, npc)
        assert graph.things_of(npc) == expected_t
    assert graph.things() == expected_things | {"ITMI_SCALE_ADDED"}
    assert "ITMI_SCALE_ADDED" in graph.things_of("NPC_0000")

    rebuild_is_choice = is_choice_calls
    rebuild_movers = movers_calls
    rebuild_things = things_calls
    rebuild_walk = walk_calls

    assert rebuild_is_choice == 2200 + 2201
    assert rebuild_movers == 100 + 100
    assert rebuild_things - cold_things_calls <= len(graph.nodes)

    for npc in npcs:
        assert graph.dialogs_of(npc) == _ref_dialogs_of(graph, npc)
        assert graph.quests_of(npc) == _ref_quests_of(graph, npc)
        assert graph.things_of(npc) == _ref_things_of(graph, npc)
    assert graph.things() == expected_things | {"ITMI_SCALE_ADDED"}

    assert is_choice_calls == rebuild_is_choice
    assert movers_calls == rebuild_movers
    assert things_calls == rebuild_things
    assert walk_calls == rebuild_walk


def test_partial_failure_in_update_and_ior_still_invalidates():
    graph = _make_rich_graph()
    npcs = [*RICH_NPCS, "NEW_NPC"]
    _warm_all(graph, npcs)

    n1 = _make_node(
        "DIA_PARTIAL_1",
        "NEW_NPC",
        nr=1,
        reads={"MIS_PARTIAL_1"},
        effects=[{"do": "give", "item": ["sym", "ITMI_PARTIAL_1"]}],
    )
    n2 = _make_node(
        "DIA_PARTIAL_2",
        "NEW_NPC",
        nr=2,
        reads={"MIS_PARTIAL_2"},
        effects=[{"do": "give", "item": ["sym", "ITMI_PARTIAL_2"]}],
    )

    with pytest.raises(ValueError):
        graph.nodes.update([(n1.id, n1), ("invalid",)])
    assert n1.id in graph.nodes
    assert graph.dialogs_of("NEW_NPC") == [n1]
    assert graph.things_of("NEW_NPC") == {"ITMI_PARTIAL_1"}
    assert "ITMI_PARTIAL_1" in graph.things()
    _assert_parity(graph, npcs)

    with pytest.raises(ValueError):
        graph.nodes |= [(n2.id, n2), ("invalid",)]
    assert n2.id in graph.nodes
    assert graph.dialogs_of("NEW_NPC") == [n1, n2]
    assert graph.things_of("NEW_NPC") == {"ITMI_PARTIAL_1", "ITMI_PARTIAL_2"}
    assert "ITMI_PARTIAL_2" in graph.things()
    _assert_parity(graph, npcs)

    q1 = Quest(
        var="MIS_PARTIAL_1",
        topics={},
        running={n1.id},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )
    q2 = Quest(
        var="MIS_PARTIAL_2",
        topics={},
        running={n2.id},
        success=set(),
        failed=set(),
        obsolete=set(),
        other=set(),
    )

    with pytest.raises(ValueError):
        graph.quests.update([(q1.var, q1), ("invalid",)])
    assert q1.var in graph.quests
    assert graph.quests_of("NEW_NPC") == [q1]
    _assert_parity(graph, npcs)

    with pytest.raises(ValueError):
        graph.quests |= [(q2.var, q2), ("invalid",)]
    assert q2.var in graph.quests
    assert graph.quests_of("NEW_NPC") == [q1, q2]
    _assert_parity(graph, npcs)

    v1 = Var(readers={"DIA_HILDA_STEW"}, writers={n1.id}, others=set())
    v2 = Var(readers={"DIA_XARDAS_OTHER"}, writers={n2.id}, others=set())

    with pytest.raises(ValueError):
        graph.vars.update([(q1.var, v1), ("invalid",)])
    assert q1.var in graph.vars
    assert "ITFO_STEW" in graph.things_of("NEW_NPC")
    _assert_parity(graph, npcs)

    with pytest.raises(ValueError):
        graph.vars |= [(q2.var, v2), ("invalid",)]
    assert q2.var in graph.vars
    assert "ITRU_TELEPORT" in graph.things_of("NEW_NPC")
    _assert_parity(graph, npcs)
