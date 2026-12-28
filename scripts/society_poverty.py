"""Compare matching Society Lab runs (at least seven days, --summary-only --flows --access).

Closing balances describe potential access at the base price, not a reachable
meal. Hunger and work use five-minute samples. Flows are cumulative in the CSV
and reported here as interval changes, with zero changes omitted.
"""

import argparse
import csv
import json
from collections import Counter, defaultdict, deque
from itertools import groupby
from math import ceil
from operator import gt, lt
from pathlib import Path
from statistics import median


def distribution(seconds):
    ordered = sorted(seconds)
    return dict(median_h=median(ordered)/3600, p95_h=ordered[ceil(.95*len(ordered))-1]/3600,
                max_h=ordered[-1]/3600)


def access(row):
    if row["food"]:
        return "personal_ration"
    if row["home_food"]:
        return "shared_ration"
    if row["meal_funds"] >= row["base_meal_price"]:
        return "funds_at_base_price"
    return "neither"


def changes(start, end, fields):
    return {k: end[k]-start[k] for k in fields if end[k] != start[k]}


def summarize(folder):
    # The runner checks each stock against its ledger before writing the day.
    # Check that per-person exports reproduce the world totals, including day 0.
    with (folder/"society-flows.csv").open(newline="") as stream:
        world = [r for r in csv.DictReader(stream) if r["scope"] == "world"]
    if len(world) < 8:
        raise ValueError(f"{folder}: need at least one full week")

    stats = defaultdict(Counter)
    weeks = defaultdict(lambda: deque(maxlen=8))
    extremes = defaultdict(dict)
    poor_flows = defaultdict(Counter)
    all_flows = defaultdict(Counter)
    hunger = []
    with (folder/"society-residents.csv").open(newline="") as stream:
        rows = csv.DictReader(stream)
        counters = rows.fieldnames[rows.fieldnames.index("job_offers"):]
        daily = groupby(rows, key=lambda row: int(row["day"]))
        for day, (total, (index, group)) in enumerate(zip(world, daily, strict=True)):
            people = [{k: int(v) for k, v in row.items()} for row in group]
            ids = {r["npc"] for r in people}
            if (index != day or int(total["day"]) != day or not ids or len(ids) != len(people)
                    or len(ids) != int(total["people"]) or (day and ids != stats.keys())):
                raise ValueError(f"{folder}: inconsistent residents on day {day}")
            for key in ("gold", "food", "poor_7d", "critical_person_sec", "work_sec", "forage_sec", *counters):
                if sum(r[key] for r in people) != int(total[key]):
                    raise ValueError(f"{folder}: {key} mismatch on day {day}")
            for row in people:
                npc = row["npc"]
                s, week = stats[npc], weeks[npc]
                week.append(row)
                if not day:
                    continue
                seconds = row["critical_person_sec"]
                hunger.append(seconds)
                s["critical_person_sec"] += seconds
                s["work_sec"] += row["work_sec"]
                s["forage_sec"] += row["forage_sec"]
                delta = changes(week[-2], row, counters)
                all_flows[npc].update(delta)
                s["below_base_snapshots"] += row["gold"] < row["base_meal_price"]
                if row["poor_7d"]:
                    s["poor_7d_windows"] += 1
                    s["poor_7d_streaks"] += not week[-2]["poor_7d"]
                    s[access(row)] += 1
                    s["critical_sec_on_window_ends"] += seconds
                    poor_flows[npc].update(delta)
                if day < 7:
                    continue
                # Rolling weeks overlap. Select the earliest tie, never sum them.
                elapsed = list(week)[1:]
                critical = sum(d["critical_person_sec"] for d in elapsed)
                for key, better in (("least_hunger", lt), ("most_hunger", gt)):
                    previous = extremes[npc].get(key)
                    if previous is None or better(critical, previous["critical_person_sec"]):
                        extremes[npc][key] = dict(
                            first_day=day-6, last_day=day, critical_person_sec=critical,
                            work_sec=sum(d["work_sec"] for d in elapsed),
                            forage_sec=sum(d["forage_sec"] for d in elapsed),
                            closing={k: row[k] for k in ("gold", "food", "home_gold", "home_food")},
                            flows=changes(week[0], row, counters))
    totals = Counter()
    for s in stats.values():
        totals.update(s)
    unique = sum(s["poor_7d_windows"] > 0 for s in stats.values())
    return dict(days=len(world)-1, snapshots=len(hunger), unique_poor=unique,
                totals=totals, person_day=distribution(hunger),
                per_resident=distribution(s["critical_person_sec"] for s in stats.values()),
                residents={npc: dict(**s, flows=all_flows[npc], flows_on_window_ends=poor_flows[npc],
                                     **extremes[npc])
                           for npc, s in stats.items()})


def market_access(folder, residents):
    """Count examined menus, not elapsed time. Only classify critical decisions without a ration."""
    for person in residents.values():
        person["meal_access"] = Counter()
    with (folder/"society-market.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            person = residents[int(row["npc"])]
            kind = row["kind"]
            if kind == "cargo_loss":
                continue
            if kind != "menu":
                person.setdefault("last_trade_events", {})[kind] = {
                    k: int(row[k]) for k in ("elapsed", "target", "amount", "gold", "cargo")
                } | {"reason": row["reason"]}
                continue
            if row["critical"] != "1" or int(row["food"])+int(row["home_food"]):
                continue
            shops = int(row["shops"])
            unavailable = int(row["closed"])+int(row["hostile"])
            if int(row["meal_offers"]):
                cause = "offered"
            elif int(row["price"]) > int(row["gold"])+int(row["home_gold"]):
                cause = "unaffordable"
            elif int(row["price"]):
                cause = "affordable_without_offer"
            elif not shops:
                cause = "no_shop_examined"
            elif int(row["hostile"]) == shops:
                cause = "all_hostile"
            elif unavailable == shops:
                cause = "closed_or_hostile"
            elif unavailable+int(row["remote"])+int(row["no_route"])+int(row["too_far"]) == shops:
                cause = "location_or_travel"
            else:
                cause = "no_stock"
            person["meal_access"][cause] += 1


def compare(control, variant):
    before, after = summarize(control), summarize(variant)
    a, b = before["residents"], after["residents"]
    if before["days"] != after["days"] or a.keys() != b.keys():
        raise ValueError("Runs must cover the same residents and days")
    market_access(control, a)
    market_access(variant, b)
    delta = {i: b[i]["critical_person_sec"]-a[i]["critical_person_sec"] for i in a}
    return dict(control=before, variant=after,
                increased_hunger_sec={i: d for i, d in delta.items() if d > 0})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("control", type=Path)
    parser.add_argument("variant", type=Path)
    args = parser.parse_args()
    print(json.dumps(compare(args.control, args.variant), indent=2))
