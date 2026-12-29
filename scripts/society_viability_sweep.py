"""Reproduce the staged #2643 viability sweep. See docs/society-sim.md."""

import argparse
import csv
import hashlib
import subprocess
import time
from collections import Counter
from itertools import groupby
from pathlib import Path
from statistics import mean

from society_village import SEEDS, village
from society_worldgen import encode

YEAR = 365
SHOCKS = ("empty-treasury", "concentration")
# All interventions start from the assigned seed 1 pair unless explicitly free.
CHANGES = {
    "empty-treasury": {}, "concentration": {}, "empty-wallets": {"start_gold": 0},
    "no-merchants": {"merchant_ids": []}, "no-exchange": {"market_exchange": False},
    "no-memory": {"economic_memory": False}, "no-households": {"households": False},
    "no-contracts": {"harvest_contracts": False},
    "fixed-careers": {"private_hiring": False, "supply_orders": False, "food_reserve": False,
                      "harvest_contracts": False},
    "more-forage": {"forage_regen_hours": 3},
    "scarce": {"start_food": 0, "forage_capacity": 1, "forage_regen_hours": 8760},
}
SHIFTS = ("required_sec", "covered_sec", "vacant_sec")


def inputs(case, seed):
    files = village(seed, case == "free", "full")
    files["config.json"]["social"].update(CHANGES.get(case, {}))
    if case == "scarce":
        world = files["world.json"]
        world["objects"] = [o for o in world["objects"] if o["scheme"] != "BEDHIGH" or o["id"] < 15]
        for i, obj in enumerate(world["objects"]):
            obj["id"] = i
        del world["data_fingerprint"]
        world["data_fingerprint"] = hashlib.sha256(encode(world).encode()).hexdigest()
    return files


def district_rows(world, rows):
    points = world["waypoints"]
    hubs = {a: points[b]["name"].removesuffix("_SQUARE") for a, b, _ in world["edges"]
            if points[a]["name"].startswith("HOME_") and points[b]["name"].startswith("ZONE_")}
    beds = Counter(hubs[o["waypoint"]] for o in world["objects"] if o["scheme"] == "BEDHIGH")
    for day, group in groupby(rows, key=lambda r: r["day"]):
        daily, *districts = group
        if not districts:
            continue
        if {r["name"] for r in districts} != set(hubs.values()) or any(
                sum(r[k] for r in districts) != daily[k] for k in (*SHIFTS, "people")):
            raise ValueError(f"district mismatch on day {day}")
        for r in districts:
            name = r["name"]
            yield dict(day=r["day"], district=name, beds=beds[name], missing_beds=max(0, r["people"]-beds[name]),
                       **{k: r[k] for k in ("people", "critical_person_sec", "poor_7d", "harvested",
                                           "cargo_sold", "delivery_rejected", "route_missing", "route_far",
                                           "order_no_route", "mask_poor", "mask_stock", *SHIFTS)})


def score(daily, start, end):
    """Cumulative flow counters use endpoint differences. Durations cover one day."""
    window = daily[start+1:end+1]

    def delta(key):
        return daily[end][key] - daily[start][key]

    gather = delta("forage_eaten") + delta("forage_partial_sec") / 1800
    direct = delta("food_made") + gather
    made = direct + 2 * delta("harvested")
    ready = direct + 2 * sum(delta(k) for k in ("cargo_sold", "peer_sold", "consigned_sales"))
    if "own_lots" in daily[end]:
        ready += 2 * delta("own_lots")
    if "field_lots" in daily[end]:
        ready += 2 * delta("field_lots")  # paid output went straight to the employer
    if "cooked" in daily[end]:
        ready += 2 * delta("cooked")  # already counted as harvested in gross
    eaten = delta("food_eaten") + delta("meals_bought") + gather
    hunger = [r["critical_person_sec"] for r in window]
    span = 30 if len(window) == YEAR else 7
    poor = sum(r["poor_7d"] for r in window) / (30 * len(window))
    gini = mean(r["gini"] for r in window)
    treasury = min(r["treasury"] for r in window)
    missed = delta("work_miss") + delta("shift_miss")
    failed = []
    if not eaten or made * 20 < 23 * eaten:
        failed.append("production")
    if treasury <= 0 or missed:
        failed.append("funding")
    if poor > 0.05:
        failed.append("poverty")
    if gini > 0.75:
        failed.append("inequality")
    if sum(hunger) > 0.05 * 86400 * 30 * len(window) or sum(hunger[-span:]) > sum(hunger[:span]):
        failed.append("hunger")
    return dict(failed=" ".join(failed), gross=made, ready=ready, consumed=eaten, treasury_min=treasury,
                missed=missed, poor=poor, gini=gini, hunger_hours=sum(hunger)/3600,
                opening_hunger_hours=sum(hunger[:span])/3600, closing_hunger_hours=sum(hunger[-span:])/3600,
                **{k: delta(k) for k in ("learned", "opened_shop", "left_service", "help_food_in",
                                         "home_food_in", "cargo_spoiled", "peer_sold")})


def first_failure(daily):
    # First observed low stock, not an inference about the cause of later poverty.
    for r in daily:
        stock = sum(r[k] for k in ("food", "merchant_food", "home_food", "reserve_food"))
        if stock < 30:
            d = r["day"]
            if not d:
                return dict(day=0, stock=stock, signal="opening shortage")
            flow = score(daily, d-1, d)
            if flow["gross"] < flow["consumed"]:
                reason = "harvest below use"
            elif flow["ready"] < flow["consumed"]:
                reason = "raw output not converted in time"
            else:
                reason = "ready stock lost despite adequate inflow"
            evidence = {k: r[k]-daily[d-1][k] for k in ("cargo_spoiled", "delivery_rejected", "mask_poor",
                                                       "food_spoiled", "shop_spoiled", "reserve_lost")}
            return dict(day=d, stock=stock, signal=reason, gross=flow["gross"], ready=flow["ready"],
                        consumed=flow["consumed"], **evidence)
    return None


def recovery(daily, control):
    streak = 0
    for end in range(30, len(daily)):
        streak = 0 if score(daily, end-30, end)["failed"] else streak + 1
        if streak == 14:
            break
    a, b = score(daily, 0, end), score(control, 0, end)
    return dict(confirmed=end if streak == 14 else None, cost_day=end,
                extra_hunger_hours=a["hunger_hours"]-b["hunger_hours"],
                extra_missed=a["missed"]-b["missed"])


def write_csv(path, rows):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def run(runner, out, case, seed, years):
    folder = out / f"{case}-{seed}-{years}y"
    folder.mkdir()
    files = inputs(case, seed)
    for name, value in files.items():
        (folder / name).write_text(encode(value), encoding="utf-8")
    days = YEAR * years
    args = ["--world", "world.json", "--config", "config.json", "--policy", "teacher",
            "--seed", str(seed), "--summary-only", "--flows", "--out", "."]
    if case in SHOCKS:
        args += ["--opening-shock", case]
    start = time.monotonic()
    with (folder / "runner.log").open("w") as log:
        subprocess.run([runner, *args, "--days", str(days)], cwd=folder, stdout=log, stderr=log, check=True)
    elapsed = time.monotonic() - start
    with (folder / "society-flows.csv").open(newline="") as stream:
        rows = [{k: (float(v) if k == "gini" else int(v)) if v and k not in ("name", "scope") else v
                 for k, v in row.items()} for row in csv.DictReader(stream) if row["scope"] in ("world", "district")]
    daily = [r for r in rows if r["scope"] == "world"]
    if len(daily) != days + 1 or any(r["day"] != i or r["people"] != 30 for i, r in enumerate(daily)):
        raise ValueError(f"invalid daily series for {folder}")
    world = files["world.json"]
    write_csv(folder / "districts.csv", list(district_rows(world, rows)))
    first = first_failure(daily)
    if case == "empty-treasury" and daily[0]["treasury"] != 0:
        raise ValueError("treasury shock missing")
    if case == "concentration" and (daily[0]["gold"], daily[0]["p50"], daily[0]["p90"]) != (900, 9, 72):
        raise ValueError("wallet shock missing")
    report = dict(case=case, seed=seed, policy="teacher", years=years, seconds=elapsed,
                  world_version=world["version"], fingerprint=world["data_fingerprint"], first_low=first,
                  replay=[*args, "--days", str(max(1, first["day"]) if first else days)])
    # Replay into a new directory so a short prefix cannot overwrite the original ledger.
    report["replay"][args.index("--out")+1] = "replay"
    (folder / "run.json").write_text(encode(report))
    return daily, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    results, controls, trajectories = [], {}, []
    cases = [(case, seed) for seed in SEEDS for case in ("assigned", "free")]
    for years in (1, 5, 10):
        if years == 1:
            batch = cases + [(case, 1) for case in CHANGES]
        elif years == 5:
            batch = cases
        else:
            batch = [("assigned", 41), ("free", 41)]
        for case, seed in batch:
            daily, report = run(args.runner.resolve(), args.out, case, seed, years)
            if years == 1:
                controls[case, seed] = daily
            elif daily[:len(controls[case, seed])] != controls[case, seed]:
                raise ValueError("shorter run prefix changed")
            if years == 5:
                controls[case, seed] = daily
            for year in range(1, years+1):
                low = report["first_low"]
                status = "expected scarcity" if case == "scarce" else "stress" if case in CHANGES else "reference"
                results.append(dict(case=case, seed=seed, kind=status, years=years, year=year,
                                    run_seconds=report["seconds"], first_low=low["day"] if low else None,
                                    **score(daily, (year-1)*YEAR, year*YEAR)))
            if years == 1:
                control = controls["assigned", seed]
                results[-1].update(recovery(daily, control))
                for day in (7, 30, 90, 180, YEAR):
                    a, b = score(daily, 0, day), score(control, 0, day)
                    trajectories.append(dict(case=case, seed=seed, day=day, treasury=daily[day]["treasury"],
                                             **{f"delta_{k}": a[k]-b[k] for k in
                                                ("poor", "gini", "hunger_hours", "missed", "gross", "ready")}))
                write_csv(args.out / "paired.csv", trajectories)
            print(case, seed, years, [r["failed"] or "pass" for r in results[-years:]], flush=True)
            write_csv(args.out / "years.csv", results)


if __name__ == "__main__":
    main()
