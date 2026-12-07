"""The community law's locks and projections around otherwise native dialog programs.

The bridge's existing graph operations are enough: law-only dialogs keep an additive condition;
mixed gate dialogs project our law before their original programs and guard native admission.
Fresh vanilla perceptions cannot pollute these reads while a report is still travelling. These ops
stay outside the branch patch log: the crime service supplies static patches, --no-crimes supplies none.
"""

from __future__ import annotations

import copy
from collections import Counter
from collections.abc import Iterable, Mapping
from typing import TYPE_CHECKING, Any

from .crimes import COMMUNITIES
from .gamedata.storygraph import StoryGraph, walk
from .programs import Step
from .validator import Rules, Story, validate

if TYPE_CHECKING:
    from .worldpack import LawRules

LAWFUL = tuple(key for key, community in COMMUNITIES.items() if community.lawkeepers)
SUFFIXES = {"sheep": "SHEEPKILLER", "attack": "ATTACK", "theft": "THEFT", "murder": "MURDER"}
CRIME_LEVELS = {"sheep": 1, "attack": 2, "theft": 3, "murder": 4}
LOCATIONS = {1: "oldcamp", 2: "city", 3: "monastery", 4: "farm"}
AMBIENT = "DIA_AMBIENT_NEWS"
NEWS_CRIME = "DIR_NEWS_CRIME"
CITY_GATE_NPCS = {"MIL_310_STADTWACHE", "MIL_333_STADTWACHE"}
UPPER_GATE_NPCS = {"MIL_305_TORWACHE", "PAL_205_TORWACHE"}
CITY_ENTRY_SUFFIXES = {
    "FIRSTWARN", "BRIBE", "PASSIERSCHEIN", "ZUMSCHMIED", "CONSTANTINO", "PERM",
    "PASSASCITIZEN", "PASSASMIL", "PASSASMAGE", "PASSASSLD",
}


def law_var(community: str) -> str:
    return f"DIR_CRIME_LAW_{community.upper()}"


def projection_var(counter: str) -> str:
    return counter.replace("PETZCOUNTER_", "DIR_CRIME_PETZ_", 1)


def _lawful(law_rules: LawRules | None = None) -> tuple[str, ...]:
    return law_rules.law_communities if law_rules is not None else LAWFUL


def _communities(law_rules: LawRules | None = None) -> Mapping[str, Any]:
    return law_rules.communities if law_rules is not None else COMMUNITIES


def _locations(law_rules: LawRules | None = None) -> Mapping[int, str]:
    if law_rules is not None and law_rules.locations:
        return law_rules.locations
    return LOCATIONS


def _city_gate_npcs(gates_config: Mapping[str, Any] | None = None) -> set[str]:
    if gates_config is not None:
        return {str(n).upper() for n in gates_config.get("city_gate_npcs", ())}
    return set(CITY_GATE_NPCS)


def _upper_gate_npcs(gates_config: Mapping[str, Any] | None = None) -> set[str]:
    if gates_config is not None:
        return {str(n).upper() for n in gates_config.get("upper_gate_npcs", ())}
    return set(UPPER_GATE_NPCS)


def _city_entry_suffixes(gates_config: Mapping[str, Any] | None = None) -> set[str]:
    if gates_config is not None and "city_entry_suffixes" in gates_config:
        return {str(s).upper() for s in gates_config.get("city_entry_suffixes", ())}
    return set(CITY_ENTRY_SUFFIXES)


def _gate_guards(gates_config: Mapping[str, Any] | None = None) -> dict[str, str]:
    if gates_config is not None:
        return {str(k).upper(): str(v) for k, v in gates_config.get("guards", {}).items()}
    return {
        "MIL_305_TORWACHE": "city",
        "PAL_205_TORWACHE": "city",
        "MIL_310_STADTWACHE": "city",
        "MIL_333_STADTWACHE": "city",
    }


def _gate_community(gates_config: Mapping[str, Any] | None = None) -> str:
    if gates_config is not None and gates_config.get("community"):
        return str(gates_config["community"])
    return "city"


def counter_values(
    community: str,
    crimes: Iterable[Mapping[str, Any]],
    *,
    law_rules: LawRules | None = None,
) -> dict[str, int]:
    """One counter increment per known, unpaid deed, irrespective of item stack size."""
    if community not in _lawful(law_rules):
        return {}
    counts = Counter(crime.get("kind") for crime in crimes if crime.get("community", community) == community)
    return {f"PETZCOUNTER_{community.upper()}_{suffix}": counts[kind] for kind, suffix in SUFFIXES.items()}


def projection_values(
    community: str,
    crimes: Iterable[Mapping[str, Any]],
    *,
    law_rules: LawRules | None = None,
) -> dict[str, int]:
    return {
        projection_var(counter): count
        for counter, count in counter_values(community, crimes, law_rules=law_rules).items()
    }


def gate_nodes(
    graph: StoryGraph,
    *,
    law_rules: LawRules | None = None,
    gates_config: Mapping[str, Any] | None = None,
) -> dict[str, str]:
    """Every actual condition that reads the greatest PETZ crime, including guards' passage dialogs."""
    keepers = {npc: key for key, group in _communities(law_rules).items() for npc in group.lawkeepers}
    guards = _gate_guards(gates_config)
    result = {}
    for node in sorted(graph.nodes.values(), key=lambda n: n.id):
        if not any(e[:2] == ["fn", "B_GETGREATESTPETZCRIME"] for e in walk(node.condition)):
            continue
        community = keepers.get(node.npc) or guards.get(node.npc)
        if community is None:
            raise ValueError(f"unmapped community law dialog: {node.id} ({node.npc})")
        result[node.id] = community
    return result


def city_entry_nodes(
    graph: StoryGraph,
    *,
    gates_config: Mapping[str, Any] | None = None,
) -> set[str]:
    """The city gates' mixed greeting and every native way to grant passage."""
    gate_npcs = _city_gate_npcs(gates_config) | _upper_gate_npcs(gates_config)
    suffixes = _city_entry_suffixes(gates_config)
    return {
        node.id for node in graph.nodes.values()
        if node.npc in gate_npcs
        and node.id.rsplit("_", 1)[-1] in suffixes
    }


def city_entry_blocked(
    *,
    community: str = "city",
    gates_config: Mapping[str, Any] | None = None,
) -> list[Any]:
    # Sheep alone has never barred passage. These derived counters are cleared immediately at
    # the native GrantAbsolution call, so payment removes this block before the next server poll.
    comm = (_gate_community(gates_config) if gates_config is not None else community).upper()
    return [
        "&&", ["var", law_var(comm)],
        ["||", *(
            [">", ["var", projection_var(f"PETZCOUNTER_{comm}_{kind}")], ["int", 0]]
            for kind in ("ATTACK", "THEFT", "MURDER")
        )],
    ]


def init_ops(
    graph: StoryGraph,
    *,
    law_rules: LawRules | None = None,
    gates_config: Mapping[str, Any] | None = None,
) -> list[dict[str, Any]]:
    lawful = _lawful(law_rules)
    variables = {law_var(community): 0 for community in lawful}
    variables[NEWS_CRIME] = 0
    for community in lawful:
        variables.update(projection_values(community, [], law_rules=law_rules))
    entries = city_entry_nodes(graph, gates_config=gates_config)
    return [
        {"op": "vars", "vars": variables},
        *(
            {"op": "condition", "node": node, "expr": ["var", law_var(community)]}
            for node, community in gate_nodes(graph, law_rules=law_rules, gates_config=gates_config).items()
            if node not in entries
        ),
    ]


def project_program(
    community: str,
    own: list[Step],
    *,
    law_rules: LawRules | None = None,
) -> list[Step]:
    """Refresh native PETZ immediately before executing the untouched native program.

    Apply to each gated condition and to PETZMASTER's information. A server tick alone would leave
    a window in which native perceptions could add an unreported crime to an already open law.
    """
    return [
        {
            "do": "if",
            "cond": ["var", law_var(community)],
            "then": [
                {"do": "set", "target": ["var", counter], "value": ["var", projection_var(counter)]}
                for counter in counter_values(community, [], law_rules=law_rules)
            ],
        },
        *copy.deepcopy(own),
    ]


def city_entry_program(
    node: str,
    part: str,
    own: list[Step],
    *,
    gates_config: Mapping[str, Any] | None = None,
    law_rules: LawRules | None = None,
) -> list[Step]:
    """Keep native entry voices and effects, using only our known, unpaid city cases.

    FIRSTWARN mixes crime refusal with ordinary admission, so a law-presence condition cannot
    gate the whole dialog. It must also revoke an old native bribe's PASSGATE exception. Other
    admitting dialogs are closed before both their condition and their information: no bribe or
    quest alternative can reopen passage while the law still has the crime.
    """
    community = _gate_community(gates_config)
    projected = project_program(community, own, law_rules=law_rules)
    prefix = projected[0]["then"]  # gates must also project zeros while the law is closed
    blocked = city_entry_blocked(community=community, gates_config=gates_config)
    if node.endswith("_FIRSTWARN"):
        if part == "condition":
            gate_npcs = _city_gate_npcs(gates_config)
            keepers = (gates_config or {}).get("keepers", {})
            matched_abs: str | None = None
            for npc_sym in sorted(gate_npcs):
                parts = npc_sym.split("_", 2)
                if len(parts) >= 2 and f"_{parts[1]}_" in node:
                    matched_abs = str(
                        keepers.get(npc_sym, {}).get("absolution_var")
                        or f"MIL_{parts[1]}_PERSONAL_ABSOLUTIONLEVEL"
                    )
                    break
            if matched_abs:
                prefix.append({
                    "do": "if", "cond": blocked,
                    "then": [
                        {
                            "do": "set", "target": ["field", ["inst", "SELF"], "AIVAR", 14],
                            "value": ["int", 0],
                        },
                        {
                            "do": "set", "target": ["var", matched_abs],
                            "value": ["fn", "B_GETCURRENTABSOLUTIONLEVEL", ["inst", "SELF"]],
                        },
                    ],
                })
    else:
        prefix.append({
            "do": "if", "cond": blocked,
            "then": [{"do": "return", **({"value": ["int", 0]} if part == "condition" else {})}],
        })
    return [*prefix, *projected[1:]]


def absolution_program(own: list[Step], *, law_rules: LawRules | None = None) -> list[Step]:
    """Close our locks immediately after each successful native GrantAbsolution call.

    Insert at the call site, before any following native return, so guards cannot restore the
    counters from an old projection between native payment and the server's dialog_chosen event.
    LOC_ALL (Parlan's welcome) closes every community; the original call and voices stay intact.
    """
    result = copy.deepcopy(own)
    found = False
    lawful = _lawful(law_rules)
    locations = _locations(law_rules)

    def visit(steps: list[Step]) -> list[Step]:
        nonlocal found
        out = []
        for step in steps:
            if step.get("do") == "if":
                for branch in ("then", "else"):
                    if branch in step:
                        step[branch] = visit(step[branch])
            out.append(step)
            call = step.get("call", [])
            if step.get("do") != "call" or call[:2] != ["fn", "B_GRANTABSOLUTION"]:
                continue
            location = call[2] if len(call) > 2 else None
            if not isinstance(location, list) or location[:1] != ["int"]:
                raise ValueError("native absolution's location must be a constant")
            communities = lawful if location[1] == 6 else (locations[location[1]],)
            found = True
            for community in communities:
                values = {
                    law_var(community): 0,
                    **projection_values(community, [], law_rules=law_rules),
                }
                out.extend(
                    {"do": "set", "target": ["var", name], "value": ["int", value]}
                    for name, value in values.items()
                )
        return out

    result = visit(result)
    if not found:
        raise ValueError("native program does not call B_GRANTABSOLUTION")
    return result


def ambient_program(own: list[Step], levels: Mapping[str, int]) -> list[Step]:
    """Compute this speaker's knowledge with ordinary steps, then keep the native body.

    Both the condition and information reset the scratch variable before choosing the actual
    speaker's level, so one NPC can never inherit another's knowledge. Programs cannot contain
    the lifted graph's `cases` expressions; these stores and flat `if` steps are native forms.
    """
    prefix: list[Step] = [{"do": "set", "target": ["var", NEWS_CRIME], "value": ["int", 0]}]
    prefix.extend(
        {
            "do": "if",
            "cond": ["==", ["call", "HLP_GETINSTANCEID", ["inst", "SELF"]], ["sym", npc.upper()]],
            "then": [{"do": "set", "target": ["var", NEWS_CRIME], "value": ["int", level]}],
        }
        for npc, level in sorted(levels.items())
        if level in CRIME_LEVELS.values()
    )

    def rewrite(value: Any) -> Any:
        if isinstance(value, list):
            if value == ["fn", "B_GETPLAYERCRIME", ["inst", "SELF"]]:
                return ["var", NEWS_CRIME]
            return [rewrite(part) for part in value]
        if isinstance(value, dict):
            return {key: rewrite(part) for key, part in value.items()}
        return value

    return [*prefix, *rewrite(own)]


def ambient_ops(
    graph: StoryGraph, own_information: list[Step], levels: Mapping[str, int]
) -> list[dict[str, Any]]:
    if AMBIENT not in graph.nodes:
        return []
    condition = [{"do": "return", "value": graph.nodes[AMBIENT].condition}]
    return [
        {"op": "program", "node": AMBIENT, "part": part, "steps": ambient_program(own, levels)}
        for part, own in (("condition", condition), ("information", own_information))
    ]


def validate_ops(
    ops: list[dict[str, Any]],
    story: Story,
    *,
    law_rules: LawRules | None = None,
    gates_config: Mapping[str, Any] | None = None,
    plot_npcs: Iterable[str] | None = None,
) -> list[str]:
    """Run the ordinary validator with a narrow exception for the lawkeepers' law dialogs.

    Their quest dialogs remain protected, as do plot variables and chapter changes. The director's
    general validator rules are never changed: only these server-authored law operations are admitted.
    """
    nodes = gate_nodes(story.graph, law_rules=law_rules, gates_config=gates_config)
    entries = city_entry_nodes(story.graph, gates_config=gates_config)
    allowed_programs = {
        *(str(node) for node in nodes),
        *entries,
        *(str(node) + "_PAYNOW" for node in nodes if node.endswith("_PETZMASTER")),
        "DIA_PARLAN_WELCOME",
        AMBIENT,
    }
    for op in ops:
        if op.get("op") == "vars":
            allowed_vars = init_ops(story.graph, law_rules=law_rules, gates_config=gates_config)[0]["vars"]
            if op.get("vars") != allowed_vars:
                return ["unexpected community law variables"]
        elif op.get("op") == "condition":
            node = op.get("node")
            if (node not in nodes or node in entries
                    or op.get("expr") != ["var", law_var(nodes[node])]):
                return [f"unexpected community law condition: {node}"]
        elif op.get("op") == "program":
            if op.get("node") not in allowed_programs:
                return [f"unexpected community law program: {op.get('node')}"]
        else:
            return [f"unexpected community law operation: {op.get('op')}"]

    class LawRules(Rules):
        def plot_npc(self, npc: str) -> bool:
            return False  # exact law node allowlist above; plot_nodes/plot_vars still apply

    rules = Rules.of(story.graph, plot_npcs=plot_npcs)
    scoped = LawRules(rules.plot_npcs, rules.plot_vars, rules.plot_nodes, rules.plot_prefixes)
    return validate(ops, story, scoped)
