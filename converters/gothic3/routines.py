"""Replay the CP 1.75.14 routine point helper against archived NPC slots."""

from collections import Counter, defaultdict
import re


POINT = re.compile(r"gCNavigation_PS\.(Working|Relaxing|Sleeping)Point(s)?(?:\[(\d+)\])?")
ROLES = ("Working", "Relaxing", "Sleeping")


def named_targets(owner, by_core):
    """Keep SetRoutine bindings separate from the destination helper's work fallback."""
    if _point_status(owner["guid"], by_core) != "exact":
        return {}, {}
    names = owner["routines"]
    occurrences = Counter(names)
    slots = defaultdict(list)
    for relation, kind, guid in owner.get("references", ()):
        match = POINT.fullmatch(relation)
        if kind == "placement" and match and match[2]:
            slots[int(match[3] or 0), match[1]].append(guid)

    targets, fallbacks = {}, {}
    for index, name in enumerate(names):
        if not name or occurrences[name] != 1:
            continue
        points = {}
        for role in ROLES:
            ids = slots[index, role]
            status = _slot_status(ids, by_core)
            if status in ("exact", "counter_only"):
                targets.setdefault(name, {})[role] = by_core[ids[0][:32]]
                # SetRoutine has already supplied the placement's full ID.
                status = "exact"
            points[role] = status
        for role in ("Relaxing", "Sleeping"):
            if _choice(points, role) == "work_fallback":
                fallbacks.setdefault(name, []).append(role)
    return targets, fallbacks


def named_destination(owner, name, role, available):
    """Choose a full placement ID using the set of currently resolvable IDs."""
    if role not in ROLES:
        raise ValueError(f"Unknown routine role {role}")
    points = owner.get("routine_targets", {}).get(name, {})
    primary = points.get(role)
    if primary is not None and primary in available:
        return primary
    # An absent binding may also indicate an ambiguous or repeated slot.
    if primary is None and role not in owner.get("routine_work_fallbacks", {}).get(name, ()):
        return None
    work = points.get("Working")
    return work if work is not None and work in available else None


def role_at(species, hour):
    """GetRoutineTime for one in-game hour in [0, 24)."""
    if species in (0, 5):
        return "Sleeping" if hour < 6 else "Working" if hour < 20 else "Relaxing"
    if species in (9, 11, 14, 15, 33, 34):
        return "Sleeping" if hour < 5 or hour >= 23 else "Working"
    if species in (10, 12, 16):
        return "Sleeping" if 4 <= hour < 6 else "Working"
    if species == 13:
        return "Sleeping" if 6 <= hour < 20 else "Working"
    return "Working"


def _point_status(guid, by_core):
    if not guid:
        return "unset"
    core = guid[:32]
    if core == "0" * 32:
        return "invalid"
    if core not in by_core:
        return "missing"
    target = by_core[core]
    if target is None:
        return "ambiguous"
    return "exact" if guid == target else "counter_only"


def _slot_status(ids, by_core):
    return "repeated_slot" if len(ids) > 1 else _point_status(ids[0] if ids else None, by_core)


def _choice(points, role):
    # The helper tries work when the requested entity is None. A collision
    # or a different counter leaves the live lookup undecided.
    status = points[role]
    if status in ("exact", "counter_only", "ambiguous", "repeated_slot"):
        return status
    work = points["Working"]
    if work in ("ambiguous", "counter_only", "repeated_slot"):
        return work
    return "work_fallback" if work == "exact" else "none"


def selection(owners, placements, by_core):
    """Count potential destinations, without rewriting the evidence graph."""
    summary = Counter()
    start, named = Counter(), Counter()
    people = {role: Counter() for role in ROLES}
    hours = [Counter() for _ in range(24)]
    for key, owner in owners.items():
        if "gCNPC_PS" not in owner["classes"]:
            continue
        props = owner.get("properties", {})
        if "Species" not in props:
            summary["unknown_species"] += 1
            continue
        if _point_status(key, by_core) != "exact":
            summary["ambiguous_owner"] += 1
            continue
        slots = defaultdict(list)
        for role, index, guid, _ in placements.get(key, ()):
            slots[role, index].append(guid)

        def lookup(role, index):
            return _slot_status(slots[role, index], by_core)

        current = {role: lookup(role, None) for role in ROLES}
        summary["owners"] += 1
        if sum(status not in ("unset", "invalid", "repeated_slot") for status in current.values()) >= 2:
            summary["two_valid_ids"] += 1
        if sum(status == "exact" for status in current.values()) >= 2:
            summary["two_exact_targets"] += 1
        start.update(current.values())
        species = props["Species"]
        if species in (0, 5):
            for role in ROLES:
                people[role][_choice(current, role)] += 1
        for hour, counts in enumerate(hours):
            counts[_choice(current, role_at(species, hour))] += 1
        names = owner.get("routines", [])
        name = props.get("Routine")
        if name and names.count(name) == 1:
            summary["unique_start_name"] += 1
            index = names.index(name)
            for role in ROLES:
                if current[role] == "exact" and lookup(role, index) == "counter_only":
                    if slots[role, None][0][:32] == slots[role, index][0][:32]:
                        summary["start_counter_mismatch"] += 1
        for index in range(len(names)):
            named.update(lookup(role, index) for role in ROLES)
    return dict(summary=summary, start=start, named=named, human_orc=people, hourly=hours)
