"""Daily measurements for the 30-resident village factor experiment."""

import csv
import json
from itertools import groupby
from pathlib import Path


def _days(path):
    with path.open(newline="") as stream:
        for day, rows in groupby(csv.DictReader(stream), lambda r: int(r["day"])):
            if path.name == "society-flows.csv":
                yield day, [r for r in rows if r["scope"] in ("world", "district")]
            else:
                people = list(rows)
                if [int(r["npc"]) for r in people] != list(range(30)):
                    raise ValueError(f"{path}: unexpected population on day {day}")
                yield day, people


def _share(counts):
    return max(counts) / sum(counts) if sum(counts) else 0.0


def summarize(folder: Path):
    """Difference cumulative flows but keep durations and work choices as daily observations."""
    world = json.loads((folder / "world.json").read_text())
    points = world["waypoints"]
    hubs = {a: points[b]["name"].removesuffix("_SQUARE") for a, b, _ in world["edges"]
            if points[a]["name"].startswith("HOME_") and points[b]["name"].startswith("ZONE_")}
    homes = [hubs[npc["start_waypoint"]] for npc in world["npcs"]]
    zones = {name: [i for i, home in enumerate(homes) if home == name] for name in sorted(set(homes))}
    if list(zones) != [f"ZONE_{i:04}" for i in range(4)]:
        raise ValueError(f"{folder}: expected four village districts")

    total_hunger = [0] * 30
    result = []
    streams = [_days(folder / f"society-{name}.csv") for name in ("flows", "residents", "work")]
    for day, (fd, flows), (rd, people), (wd, choices) in zip(range(366), *streams, strict=True):
        row, *districts = flows
        money = sum(int(row[k]) for k in ("gold", "home_gold", "treasury", "order_escrow"))
        if not (day == fd == rd == wd and row["scope"] == "world" and row["people"] == "30" and money == 10900):
            raise ValueError(f"{folder}: invalid day, population or balance at {day}")
        if day == 0:
            previous, residents = row, people
            continue

        def delta(key):
            return int(row[key]) - int(previous[key])

        def changes(key):
            return [int(now[key]) - int(old[key]) for now, old in zip(people, residents)]

        data = {k: delta(k) for k in (
            "harvested", "cargo_sold", "cargo_spoiled", "shop_restock", "meals_bought", "food_bought",
            "food_made", "peer_sold", "consigned_sales", "opened_shop", "left_service", "home_food_in",
            "work_pay", "shift_pay", "public_reward", "tax", "delivery_rejected", "sale_offers",
        )}
        data.update({k: int(row[k]) for k in (
            "day", "work_sec", "gold", "home_gold", "treasury", "home_food", "merchant_food", "poor_7d",
        )})
        data.update({k: sum(int(c[k]) for c in choices) for k in ("switches", "left_field", "returned_field")})
        # Same portion equivalents as society_viability_sweep.score. Gathering is consumed immediately.
        gathered = delta("forage_eaten") + delta("forage_partial_sec") / 1800
        direct = gathered + data["food_made"]
        purchases = [a + b for a, b in zip(changes("meals_bought"), changes("food_bought"))]
        crops = [a - b for a, b in zip(changes("goods_received"), changes("tools_received"))]
        data.update(
            hunger_sec=int(row["critical_person_sec"]), gini=float(row["gini"]),
            gross=direct + 2 * data["harvested"],
            ready=direct + 2 * (data["cargo_sold"] + data["peer_sold"] + data["consigned_sales"]),
            consumed=gathered + delta("food_eaten") + data["meals_bought"],
            stock=sum(int(row[k]) for k in ("food", "merchant_food", "home_food", "reserve_food")),
            cargo=int(row["harvested"]) + int(row["returned"]) - sum(
                int(row[k]) for k in ("cargo_sold", "peer_sold", "deposited", "cargo_spoiled")),
            buyers=sum(n > 0 for n in purchases), top_buyer=_share(purchases),
            top_shop=_share(changes("goods_cost")), top_crop=_share(crops),
        )
        hunger = [int(p["critical_person_sec"]) for p in people]
        total_hunger = [a + b for a, b in zip(total_hunger, hunger)]
        data.update(worst_sec=max(total_hunger), worst_npc=total_hunger.index(max(total_hunger)))
        for index, (name, ids) in enumerate(zones.items()):
            prefix = f"zone{index}_"
            data[prefix + "people"] = len(ids)
            data[prefix + "hunger_sec"] = sum(hunger[i] for i in ids)
            for key in ("harvested", "cargo_sold", "meals_bought"):
                counts = changes(key)
                data[prefix + key] = sum(counts[i] for i in ids)
            for district in districts:
                if district["name"] == name and (int(district["people"]) != len(ids) or
                        int(district["critical_person_sec"]) != data[prefix + "hunger_sec"]):
                    raise ValueError(f"{folder}: district mismatch in {name} on day {day}")
        if sum(hunger) != data["hunger_sec"] or sum(crops) != data["cargo_sold"] or data["cargo"] < 0:
            raise ValueError(f"{folder}: inconsistent hunger or crop accounting on day {day}")
        result.append(data)
        previous, residents = row, people
    return result
