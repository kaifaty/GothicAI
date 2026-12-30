"""Audit a full Society Lab village sweep. See docs/society-nutrition.md."""

import argparse
import csv
from pathlib import Path

from society_viability_sweep import YEAR, write_csv
from society_village import VILLAGE_SEEDS


def exposure(rows):
    """Daily hunger is a duration. Unmet expenditure is cumulative. Depletion is a close."""
    hunger_sec = deficit = longest = run = empty = clear = days = 0
    onset = recovered = None
    for day, (before, row) in enumerate(zip(rows, rows[1:]), 1):
        hunger_sec += row["critical_person_sec"]
        if row["unmet"] < before["unmet"]:
            raise ValueError("unmet expenditure went backwards")
        empty = empty + 1 if row["unmet"] > before["unmet"] else 0
        deficit = max(deficit, empty)
        if row["depletion"]:
            onset = onset or day
            days += 1
            run += 1
            longest = max(longest, run)
            clear = 0
        else:
            run = 0
            clear += 1
            if onset and clear == 7 and recovered is None:
                recovered = day - onset
    return dict(hunger_sec=hunger_sec, severe=int(hunger_sec >= 365*3600), chronic=int(deficit >= 7),
                deficit_run=deficit, depleted_days=days, depleted_run=longest,
                prolonged=int(longest >= 7), onset=onset, recovery_days=recovered,
                depleted_end=int(rows[-1]["depletion"] > 0))


def residents(folder):
    people = [[] for _ in range(30)]
    with (folder / "society-residents.csv").open(newline="") as ledger, \
         (folder / "society-energy.csv").open(newline="") as energy:
        for r, e in zip(csv.DictReader(ledger), csv.DictReader(energy), strict=True):
            i = int(r["npc"])
            if not 0 <= i < len(people) or r["npc"] != e["npc"] or r["day"] != e["day"] or int(r["day"]) != len(people[i]):
                raise ValueError(f"{folder}: unmatched resident or day")
            if int(e["reserve"]) + int(e["spent"]) + int(e["overflow"]) != 16800*2880 + int(e["intake"]) + int(e["unmet"]):
                raise ValueError(f"{folder}: energy mismatch for {i} on day {r['day']}")
            people[i].append({k: int(v) for k, v in (r | e).items()})
    for i, rows in enumerate(people):
        if len(rows) != YEAR + 1:
            raise ValueError(f"{folder}: expected a full year for {i}")

        def delta(*keys):
            return sum(rows[-1][k] - rows[0][k] for k in keys)

        yield dict(npc=i, **exposure(rows), gap_sec=rows[-1]["maxGap"],
                   poor_days=sum(r["poor_7d"] for r in rows[1:]),
                   work_sec=sum(r["work_sec"] for r in rows[1:]),
                   wages=delta("work_pay", "shift_pay", "job_coin_in"),
                   sales=delta("shop_revenue", "goods_revenue", "peer_revenue"),
                   jobs=delta("job_done"), meals=delta("meals_bought"),
                   intake_kcal=delta("intake") / 2880, unmet_kcal=delta("unmet") / 2880,
                   reserve_kcal=rows[-1]["reserve"] / 2880)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sweep", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    write_csv(args.output, [dict(seed=seed, layout=layout, **row)
                            for seed in VILLAGE_SEEDS for layout in ("assigned", "free")
                            for row in residents(args.sweep / str(seed) / "full" / layout)])
