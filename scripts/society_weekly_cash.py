"""Reconcile weekly money flows of 30-person strict villages run with --flows --access.

Balances and affordability are closing observations. Flows and sampled seconds cover
start_day through day inclusive. The final interval covers day 365 alone.
"""

import argparse
import csv
from collections import Counter
from itertools import groupby
from pathlib import Path

SALES = ("shop_revenue", "goods_revenue", "peer_revenue")
BUDGET = ("shift_pay", "work_pay", "public_reward", "clearing")
FLOWS = SALES + BUDGET + ("tax", "sales_tax", "shift_miss", "work_miss", "meals_bought", "cargo_sold",
                          "harvested", "cargo_spoiled")
BALANCES = ("gold", "home_gold", "order_escrow", "treasury")
PORT = ("port_advanced", "port_returned", "port_offset", "port_loss")
SECONDS = ("critical_person_sec", "work_sec", "forage_sec", "covered_sec")
# Wallet entries in SocialFlows::goldDelta. A zero net movement alone does not imply idle cash.
IN = SALES + ("shift_pay", "work_pay", "public_reward", "reward_in", "job_coin_in", "home_gold_in",
              "help_gold_in", "theft_gold_in", "debt_in", "subsidy", "order_refund", "order_paid")
OUT = ("tax", "goods_cost", "food_cost", "peer_cost", "reward_out", "job_coin_out", "home_gold_out",
       "help_gold_out", "theft_gold_out", "debt_out", "order_locked")


def external_cash(row):
    # Export revenue is gross. A written-off advance is already in the village.
    return (int(row.get("export_revenue", 0)) + int(row.get("port_advanced", 0))
            - int(row.get("port_returned", 0)) - int(row.get("port_offset", 0)))


def net(row):
    # Earned cash less taxes, input purchases, hired labor and food. Exclude transfers and theft.
    return (sum(row[k] for k in SALES + ("shift_pay", "work_pay", "job_coin_in", "public_reward", "reward_in"))
            - sum(row[k] for k in ("tax", "goods_cost", "job_coin_out", "food_cost", "peer_cost", "reward_out")))


def report(folder):
    with (folder / "society-flows.csv").open(newline="") as stream:
        world = [{k: int(r[k]) for k in BALANCES + FLOWS + SECONDS +
                  ("day", "people", "food", "merchant_food", "home_food", "reserve_food", "poor_7d",
                   "order_locked", "order_paid", "order_refund")} | {
                      "gini": float(r["gini"]), "export_revenue": int(r.get("export_revenue", 0)),
                      **{k: int(r[k]) for k in PORT if k in r}}
                 for r in csv.DictReader(stream) if r["scope"] == "world"]

    with (folder / "society-residents.csv").open(newline="") as stream:
        groups = groupby(csv.DictReader(stream), lambda r: int(r["day"]))
        for day, row, (index, group) in zip(range(366), world, groups, strict=True):
            people = [{k: int(v) for k, v in r.items()} for r in group]
            if (index != day or row["day"] != day or row["people"] != 30 or
                    [r["npc"] for r in people] != list(range(30)) or
                    sum(row[k] for k in BALANCES) != 10900 + external_cash(row) or
                    row["export_revenue"] != sum(r.get("export_revenue", 0) for r in people)):
                raise ValueError(f"{folder}: inconsistent days, population or money on day {day}")
            for key in ("gold", "poor_7d", "critical_person_sec", "work_sec", "forage_sec", *FLOWS):
                if row[key] != sum(r[key] for r in people):
                    raise ValueError(f"{folder}: {key} mismatch on day {day}")
            for key in PORT:
                if row.get(key, 0) != sum(r.get(key, 0) for r in people):
                    raise ValueError(f"{folder}: {key} mismatch on day {day}")
            # Never sum resident home_gold. Partners see the same balance.
            if not day:
                previous = people
                continue
            if (day - 1) % 7 == 0:
                start, opening = day, previous
                totals = Counter()

            delta = {k: row[k] - world[day-1][k] for k in FLOWS + BALANCES +
                     ("order_locked", "order_paid", "order_refund")}
            if (delta["treasury"] != delta["tax"] - sum(delta[k] for k in BUDGET) or
                    not 0 <= delta["sales_tax"] <= delta["tax"] or
                    delta["order_escrow"] != delta["order_locked"] - delta["order_paid"] - delta["order_refund"] or
                    delta["home_gold"] != sum(r["home_gold_out"] - r["home_gold_in"] - p["home_gold_out"]
                                              + p["home_gold_in"] for r, p in zip(people, previous))):
                raise ValueError(f"{folder}: public, escrow or household ledger mismatch on day {day}")
            for r, p in zip(people, previous):
                receipts = sum(r[k] - p[k] for k in IN)
                expenses = sum(r[k] - p[k] for k in OUT)
                if "port_advanced" in r:
                    receipts += r["port_advanced"] - p["port_advanced"] - (r["port_offset"] - p["port_offset"])
                    expenses += r["port_returned"] - p["port_returned"]
                if r["gold"] - p["gold"] != receipts - expenses:
                    raise ValueError(f"{folder}: wallet mismatch on day {day} for NPC {r['npc']}")
                # Funded wages offset job_coin_out with order_paid without touching the wallet.
                escrow_pay = r["order_paid"] - p["order_paid"]
                if receipts == expenses == escrow_pay:
                    totals["idle_coin_days"] += r["gold"]
            previous = people
            turnover = sum(delta[k] for k in SALES)
            totals["idle_days"] += turnover == 0
            totals["turnover"] += turnover
            totals.update({k: delta[k] for k in FLOWS})
            totals.update({k: row[k] for k in SECONDS})
            if day % 7 and day != 365:
                continue

            # Retain all ties in the opening bottom decile, including all 30 on day one.
            cutoff = sorted(p["meal_funds"] for p in opening)[2]
            low = [p["npc"] for p in opening if p["meal_funds"] <= cutoff]
            earnings = [net(r) - net(p) for r, p in zip(people, opening)]
            affordable = [r["meal_funds"] >= r["base_meal_price"] for r in people]
            yield dict(folder=str(folder), start_day=start, day=day,
                       **{k: row[k] for k in BALANCES + ("merchant_food", "gini", "poor_7d")},
                       liquid=row["gold"] + row["home_gold"],
                       stock=sum(row[k] for k in ("food", "home_food", "merchant_food", "reserve_food")),
                       unaffordable=affordable.count(False), funds_p10=sorted(r["meal_funds"] for r in people)[2],
                       net_p10=sorted(earnings)[2], low_count=len(low),
                       low_net_mean=sum(earnings[i] for i in low) / len(low),
                       low_affordable=sum(affordable[i] for i in low),
                       other_tax=totals["tax"] - totals["sales_tax"],
                       idle_coin_days=totals["idle_coin_days"],
                       **{k: totals[k] for k in SECONDS + FLOWS + ("turnover", "idle_days")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("folders", type=Path, nargs="+")
    args = parser.parse_args()
    with args.out.open("w", newline="") as stream:
        writer = None
        for folder in args.folders:
            for row in report(folder):
                if writer is None:
                    writer = csv.DictWriter(stream, fieldnames=row, lineterminator="\n")
                    writer.writeheader()
                writer.writerow(row)


if __name__ == "__main__":
    main()
