"""Reproduce the daily reserve sensitivity in #3291 from full v10 village journals."""

import csv
import json
import sys
from pathlib import Path

FIELDS = ("food_eaten", "meals_bought", "forage_eaten", "forage_partial_sec")
SEEDS = (1, 41, 73, 101, 102, 103)
BLOCK = 1800  # seconds per forage portion


def counts(row):
    return tuple(int(row[key]) for key in FIELDS)


def intake(folder):
    config = json.loads((folder / "config.json").read_text())
    forage = [item["minutes"] for item in config["object_kinds"] if item["kind"] == "forage"]
    if not config["social"]["strict_economy"] or not forage or min(forage) < 30:
        raise ValueError(f"{folder}: expected strict v10 gathering")
    with (folder / "society-flows.csv").open(newline="") as stream:
        world = [row for row in csv.DictReader(stream) if row["scope"] == "world"]
    if [int(row["day"]) for row in world] != list(range(366)):
        raise ValueError(f"{folder}: incomplete world timeline")

    days = [[None] * 30 for _ in world]
    with (folder / "society-residents.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            d, i = int(row["day"]), int(row["npc"])
            if not (0 <= d <= 365 and 0 <= i < 30) or days[d][i] is not None:
                raise ValueError(f"{folder}: invalid or duplicate resident {d}/{i}")
            days[d][i] = counts(row)
    for d, group in enumerate(days):
        if None in group or tuple(map(sum, zip(*group))) != counts(world[d]):
            raise ValueError(f"{folder}: missing resident or inconsistent totals on day {d}")
    for i, series in enumerate(zip(*days)):
        values = []
        for d, (before, after) in enumerate(zip(series, series[1:]), 1):
            delta = [y - x for x, y in zip(before, after)]
            if min(delta) < 0:
                raise ValueError(f"{folder}: counter decreased on day {d} for {i}")
            values.append(sum(delta[:3]) * BLOCK + delta[3])
        yield values


def first_empty(values, cost, kcal, initial, capacity):
    # Use integer energy units times BLOCK, including fractional forage.
    reserve = initial * BLOCK
    for day, food in enumerate(values, 1):
        reserve = min(capacity * BLOCK, reserve + food * kcal - cost * BLOCK)
        if reserve <= 0:
            return day
    return None


def replay(root):
    # Three historical rates, then vary one input at a time around the fixed buffer.
    cases = [(rate, 2, 7 * rate, 14 * rate) for rate in (3, 4, 5)]
    cases += [(2400, kcal, 16800, 33600) for kcal in (800, 1000, 1200)]
    cases += [(2400, 1000, start, 2 * start) for start in (8400, 25200)]
    for layout in ("assigned", "free"):
        people = {(seed, i): values for seed in SEEDS
                  for i, values in enumerate(intake(root / str(seed) / "full" / layout))}
        print(layout, "zero-intake days", sum(v.count(0) for v in people.values()))
        for cost, kcal, start, cap in cases:
            hits = [(day, seed, i) for (seed, i), v in people.items()
                    if (day := first_empty(v, cost, kcal, start, cap)) is not None]
            print(cost, kcal, start, cap, "by day 7/30/365",
                  [sum(day <= end for day, _, _ in hits) for end in (7, 30, 365)],
                  "by seed", [sum(s == seed for _, s, _ in hits) for seed in SEEDS],
                  "first", min(hits, default=None))


if __name__ == "__main__":
    replay(Path(sys.argv[1]))
