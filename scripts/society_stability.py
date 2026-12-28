"""Audit 365-day Teacher village runs with --summary-only --flows --access.

All cuts are cumulative. Public storage is a replay against observed losses,
so none of the viability or income figures includes its hypothetical effects.
"""

import argparse
import csv
import sys
from collections import Counter
from itertools import pairwise
from pathlib import Path
from statistics import median, pstdev

from society_poverty import access, distribution
from society_storage import experiment
from society_viability_sweep import SHIFTS, YEAR, score

CUTS = (7, 30, YEAR)
SALES = ("goods_revenue", "peer_revenue", "shop_revenue")
PAY = ("work_pay", "shift_pay", "job_coin_in")
LOSSES = ("food_spoiled", "shop_spoiled", "reserve_lost", "cargo_spoiled", "lot_spoiled")


def residents(folder):
    # The storage audit reconciles resident IDs and counters with every world row.
    work, hunger, streak, poor = Counter(), Counter(), Counter(), Counter()
    latest = {}
    with (folder / "society-residents.csv").open(newline="") as stream:
        for record in csv.DictReader(stream):
            r = {k: int(v) for k, v in record.items()}
            if not r["day"]:
                continue
            npc = r["npc"]
            work[npc] += r["work_sec"]
            hunger[npc] += r["critical_person_sec"]
            streak[npc] = streak[npc]+1 if r["meal_funds"] < r["base_meal_price"] else 0
            poor["pooled_poor_7d"] += streak[npc] >= 7
            if r["poor_7d"]:
                poor[access(r)] += 1
            if r["day"] not in CUTS:
                continue
            latest[npc] = r
            if len(latest) != 30:
                continue
            net, hours = [], []
            for i, row in latest.items():
                # Count the shop's wage bill once, regardless of escrow funding.
                income = sum(row[k] for k in PAY + SALES) - row["goods_cost"] - row["job_coin_out"] - row["tax"]
                net.append(income - row["food_cost"] - row["peer_cost"])
                if income > 0 and work[i]:
                    hours.append(row["base_meal_price"] * work[i] / 3600 / income)
            net.sort()
            yield dict(**{k: poor[k] for k in ("pooled_poor_7d", "personal_ration", "shared_ration",
                                                "funds_at_base_price", "neither")},
                       **{"hunger_"+k: v for k, v in distribution(hunger.values()).items()},
                       worst_npc=max(hunger, key=hunger.get), net_p10=net[2], net_median=median(net),
                       net_p90=net[26], negative_net=sum(v < 0 for v in net),
                       base_meal_hours=median(hours) if hours else None, excluded=30-len(hours))
            latest.clear()


def report(folder):
    with (folder / "society-flows.csv").open(newline="") as stream:
        daily = [{k: float(v) if k == "gini" else int(v) for k, v in r.items() if v and k not in ("scope", "name")}
                 for r in csv.DictReader(stream) if r["scope"] == "world"]
    if len(daily) != YEAR+1 or any(r["day"] != i or r["people"] != 30 or
                                   sum(r[k] for k in ("gold", "treasury", "home_gold", "order_escrow")) != 10900
                                   for i, r in enumerate(daily)):
        raise ValueError(f"{folder}: expected one year with 30 people and 10,900 coins")
    for day, people in zip(CUTS, residents(folder), strict=True):
        window = daily[1:day+1]
        end = daily[day]
        totals = {k: sum(r[k] for r in window) for k in (*SHIFTS, "work_sec", "forage_sec", "poor_7d")}
        flows = {k: end[k]-daily[0][k] for k in (*SALES, *PAY, *LOSSES, "harvested", "order_posted",
                                                 "job_offers", "job_started", "job_done", "job_lapsed")}
        storage = experiment(folder, days=day)["runs"]["public"]["counts"]
        harvest = [b["harvested"]-a["harvested"] for a, b in pairwise(daily[:day+1])]
        yield dict(folder=str(folder), day=day, **score(daily, 0, day), **people, **totals,
                   **{k: v for k, v in flows.items() if k != "cargo_spoiled"},
                   coverage=totals["covered_sec"]/totals["required_sec"] if totals["required_sec"] else None,
                   lost_portions=sum(flows[k] for k in LOSSES)+flows["cargo_spoiled"]+flows["lot_spoiled"],
                   harvest_daily_sd=pstdev(harvest), stable_producers=end["stable_producers"] if day >= 14 else None,
                   repeat_traders=end["repeat_traders"],
                   **{"storage_"+k: storage[k] for k in ("stored", "consumed", "expired", "remaining",
                                                         "poor_recipients", "poor_meals", "fees")})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    writer = None
    for folder in parser.parse_args().folders:
        for row in report(folder):
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=row, lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
