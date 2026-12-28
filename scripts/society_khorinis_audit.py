"""Run the Khorinis transfer audit. See docs/society-sim.md."""

import argparse
import csv
import json
import subprocess
from collections import Counter
from itertools import groupby
from pathlib import Path

import society_day_report as report

CUTS = (7, 30, 365)


def table(path):
    with path.open() as stream:
        return list(csv.DictReader(stream))


def write(path, rows):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def total(r, *keys):
    return sum(int(r[k]) for k in keys)


def duty_series(folder, world):
    """Reconcile the original 24-hour series before changing the demand window."""
    causes = ("sleep", "hunger", "no_route", "travel", "other")
    seconds = Counter(post_demand=0, post_attended=0, day_work_demand=0, day_work_attended=0)
    cuts = {}
    groups = set()
    days = groupby(table(folder / "society-duty.csv"), key=lambda r: int(r["day"]))
    for row, (day, rows) in zip(world, days, strict=True):
        daily = list(rows)
        ids = {int(r["group"]) for r in daily}
        if day == 0:
            groups = ids
        if day != int(row["day"]) or ids != groups or len(ids) != len(daily):
            raise ValueError(f"{folder}: inconsistent duty groups on day {day}")
        for key in ("required_sec", "vacant_sec", "covered_sec"):
            if sum(int(r[key]) for r in daily) != int(row[key]):
                raise ValueError(f"{folder}: duty mismatch for {key} on day {day}")
        for r in daily:
            missed = {cause: int(r[cause+"_sec"]) for cause in causes}
            demand, attended = int(r["demand_sec"]), int(r["attended_sec"])
            required = int(r["required_sec"])
            if (total(r, "vacant_sec", "covered_sec")+sum(missed.values()) != required
                    or not 0 <= attended <= demand <= required or attended > int(r["covered_sec"])
                    or (int(r["explicit_members"]) and demand != required)):
                raise ValueError(f"{folder}: invalid duty balance on day {day}, group {r['group']}")
            kind = "post" if int(r["explicit_members"]) else "day_work"
            seconds["required"] += required
            seconds[kind+"_demand"] += demand
            seconds[kind+"_attended"] += attended
            seconds.update({"miss_"+cause: value for cause, value in missed.items()})
        if day in CUTS:
            demand = seconds["post_demand"]+seconds["day_work_demand"]
            attended = seconds["post_attended"]+seconds["day_work_attended"]
            cuts[day] = {key+"_h": value/3600 for key, value in seconds.items() if key != "required"}
            cuts[day].update(demand_h=demand/3600, attended_h=attended/3600,
                             attendance_required=attended/seconds["required"] if seconds["required"] else None,
                             attendance_demand=attended/demand if demand else None)
    return cuts


def ledger(folder, seed):
    rows = table(folder / "society-flows.csv")
    world = [r for r in rows if r["scope"] == "world"]
    if [int(r["day"]) for r in world] != list(range(366)):
        raise ValueError(f"{folder}: expected daily closing balances")
    duty = duty_series(folder, world)
    snapshots = []
    for r in world:
        if int(r["people"]) != 347 or total(r, "treasury", "gold", "home_gold", "order_escrow") != 22030:
            raise ValueError(f"{folder}: population or money mismatch on day {r['day']}")
        if total(r, "shop_revenue", "peer_revenue") != total(r, "food_cost", "peer_cost"):
            raise ValueError(f"{folder}: retail mismatch on day {r['day']}")
        day = int(r["day"])
        if day not in CUTS:
            continue
        districts = [d for d in rows if d["scope"] == "district" and d["day"] == r["day"]]
        for k in ("people", "gold", "food", "merchant_food", "critical_person_sec", "required_sec",
                  "vacant_sec", "covered_sec"):
            if sum(int(d[k]) for d in districts) != int(r[k]):
                raise ValueError(f"{folder}: district mismatch for {k} on day {day}")
        period = world[1:day+1]
        required, vacant, covered, hunger = (sum(int(d[k]) for d in period) for k in
                                            ("required_sec", "vacant_sec", "covered_sec", "critical_person_sec"))
        misses = [int(d["shift_miss_count"])+int(d["work_miss_count"]) for d in world[:day+1]]
        missed_days = [i for i in range(1, day+1) if misses[i] > misses[i-1]]
        snapshots.append(dict(seed=seed, day=day, required_h=required/3600, vacant_h=vacant/3600,
                              covered_h=covered/3600, coverage=covered/required, **duty[day], hunger_h=hunger/3600,
                              daily_hunger_h=int(r["critical_person_sec"])/3600,
                              worst_today_h=int(r["critical_max_sec"])/3600,
                              min_treasury=min(int(d["treasury"]) for d in period),
                              days_poor_over_5pct=sum(20*int(d["poor_7d"]) > int(d["people"]) for d in period),
                              missed_days=len(missed_days), last_miss=max(missed_days, default=None),
                              turnover=total(r, "shop_revenue", "peer_revenue"),
                              portions=total(r, "food", "home_food", "merchant_food", "reserve_food"),
                              **{k: int(r[k]) for k in (
                                  "treasury", "poor_7d", "no_gold", "shift_paid_count", "shift_miss_count",
                                  "work_miss_count", "reward_deferred", "order_unfunded", "late_loan_days",
                                  "hungry_now", "hungry_without_ration", "merchant_food", "goods_received",
                                  "cargo_sold", "peer_sold", "barter_out", "consigned_sales", "wider_offers",
                                  "job_done", "learned", "opened_shop", "left_service", "home_food_in",
                                  "order_filled", "reserve_in", "reserve_out", "forage_eaten")}))
    return snapshots, rows


def month(folder, rules, shops, plot, events):
    journal = report.read_journal(folder / "society-day.journal")
    if (journal["world_hash"], journal["policy"], journal["seed"]) != ("619272e5b09c4afd", "teacher", 1):
        raise ValueError("unexpected monthly journal")
    if len(journal["records"]) != events:
        raise ValueError("monthly event count differs from the annual run")
    needs = journal["needs"]
    unused = {(u["npc"], u["k"]) for u in report.read_unmet(folder / "society-needs-unmet.csv", rules, needs)}
    people = rules.decider
    seconds = report.critical_seconds(journal, people, 30)
    # Static reachability is an upper bound on access at the right hour and price.
    def points(i):
        n = rules.npcs[i]
        return {r["waypoint"] for r in n["routine"] if r["waypoint"] is not None} or {n["start_waypoint"]}

    targets = set().union(*(points(i) for i in shops))
    isolated = {i for i in people if not any(rules.walks.seconds(i, a, b) <= rules.limit
                                             for a in points(i) for b in targets)}
    story = {i for i in people if rules.npcs[i]["id"] in plot}
    groups = []
    for name, members in (("all", people), ("plot", story), ("isolated", isolated)):
        for need, stats in report.critical_hours(journal, members, 30, unused).items():
            groups.append(dict(group=name, people=len(members), need=need, **stats))
    food = needs.index("food")
    individuals = []
    for i in sorted(people):
        samples = [day[food] for day in seconds[i]]
        individuals.append(dict(index=i, key=rules.npcs[i]["key"], plot=i in story, isolated=i in isolated,
                                hunger_h=sum(samples)/3600, worst_day_h=max(samples)/3600))
    return groups, individuals


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--world", type=Path, required=True)
    parser.add_argument("--tool", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    preset = Path(__file__).resolve().parents[1] / "data/society/social_config.json"
    config = json.loads(preset.read_text())
    for section, key in (("traits", "cards"), ("decisions", "protected"), ("decisions", "places")):
        config[section][key] = str((preset.parent / config[section][key]).resolve())
    config["social"].update(strict_economy=True, private_hiring=True, economic_memory=True,
                            households=True, supply_orders=True, food_reserve=True)
    path = args.out / "strict.json"
    path.write_text(json.dumps(config))
    rules = report.Rules(json.loads(args.world.read_text()), config, path)
    protected = Path(config["decisions"]["protected"])
    plot = {r["id"] for r in json.loads(protected.read_text()) if "plot" in r["reasons"]}
    cmd = [args.tool.resolve(), "--world", args.world, "--config", path, "--policy", "teacher"]
    subprocess.run([*cmd, "--days", "30", "--seed", "1", "--out", args.out / "month"], check=True)
    snapshots, districts = [], []
    for seed in (1, 41, 73):
        folder = args.out / f"y{seed}"
        subprocess.run([*cmd, "--days", "365", "--seed", str(seed), "--summary-only", "--flows",
                        "--out", folder], check=True)
        cuts, rows = ledger(folder, seed)
        snapshots.extend(cuts)
        if seed == 1:
            shops = {int(r["name"]) for r in rows if r["scope"] == "shop" and r["day"] == "0"}
            events = next(int(r["events"]) for r in table(folder / "society-summary.csv") if r["day"] == "30")
            needs, people = month(args.out / "month", rules, shops, plot, events)
            write(args.out / "needs.csv", needs)
            write(args.out / "people.csv", people)
        for r in rows:
            if r["scope"] == "district" and int(r["day"]) in CUTS:
                districts.append(dict(seed=seed, **{k: r[k] for k in (
                    "day", "name", "people", "gold", "food", "merchant_food", "poor_7d",
                    "critical_person_sec", "required_sec", "covered_sec", "vacant_sec",
                    "no_shop_rows", "sale_rows", "mask_poor", "mask_stock", "cargo_sold",
                    "route_missing", "route_far", "delivery_rejected", "peer_sold", "home_food_in")}))
    write(args.out / "districts.csv", districts)
    write(args.out / "audit.csv", snapshots)


if __name__ == "__main__":
    main()
