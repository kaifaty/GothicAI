"""Run the village profiles in docs/society-village.md with gothic-society-day."""

import argparse
import csv
import hashlib
import subprocess
from pathlib import Path

from society_weekly_cash import PORT, external_cash
from society_worldgen import encode, generate

SEEDS = (1, 41, 73)
VILLAGE_SEEDS = (*SEEDS, 101, 102, 103)
MODES = ("full", "no_exchange", "no_hiring", "no_memory")


def village(seed, free, mode):
    files = generate("village", seed, free=free)
    world, config = files["world.json"], files["config.json"]
    social = config["social"]
    social.update(private_hiring=True, households=True, supply_orders=True, food_reserve=True,
                  market_exchange=mode != "no_exchange", harvest_contracts=mode != "no_hiring",
                  economic_memory=mode != "no_memory")
    for key, skill in (("farming_skill", "farming"), ("trade_skill", "trade"),
                       ("local_knowledge", "local_knowledge")):
        social[key] = {npc: values[skill] for npc, values in files["skills.json"].items()}

    config["needs"].append(dict(id="water", name="water", empty_hours=24, low=0.35,
                                critical=0.1, start=1.0, awake_only=False))
    config["decisions"]["teacher"]["weights"]["water"] = 1
    drink = next(s for s in config["states"] if s["state"] == "ZS_STAND_DRINKING")
    drink["fill_hours"] = {"water": 0.5}
    config["object_kinds"].append(dict(kind="well", schemes=["WELL"], freepoints=[],
                                       state=drink["state"], fill_hours=drink["fill_hours"],
                                       capacity=2, minutes=30))
    for i, hub in enumerate(world["waypoints"][:4]):
        world["objects"].append(dict(id=len(world["objects"]), vob=f"WELL_{i}", scheme="WELL",
                                     focus="", pos=hub["pos"], waypoint=i, owner_npc=None,
                                     owner_guild=None, container=False, room=None))
    del world["data_fingerprint"]
    world["data_fingerprint"] = hashlib.sha256(encode(world).encode()).hexdigest()
    return files


def comparable(files):
    world = files["world.json"]
    social = files["config.json"]["social"]
    return {**files, "world.json": {**world, "data_fingerprint": None,
                                    "npcs": [dict(n, routine=None) for n in world["npcs"]]},
            "config.json": {**files["config.json"], "social": dict(social, guild_roles=[], merchant_ids=[])}}


def summarize(path, seed, layout, mode, days):
    roles = {}
    daily = []
    with path.open(newline="") as stream:
        for row in csv.DictReader(stream):
            if row["scope"] == "role" and row["day"] == "0":
                roles[row["name"]] = int(row["people"])
            if row["scope"] == "world":
                daily.append(row)
    expected = ({"citizen": 30} if layout == "free" else
                {"citizen": 19, "producer": 6, "merchant": 2, "salaried": 3})
    if roles != expected or len(daily) != days + 1:
        raise ValueError(f"{path}: unexpected roles {roles} or duration {len(daily)}")

    low = recovered = first_hunger = None
    work = forage = workers = hunger = previous = 0
    for day, row in enumerate(daily):
        coins = sum(int(row[k]) for k in ("gold", "treasury", "home_gold", "order_escrow"))
        if coins != 10900 + external_cash(row) or int(row["day"]) != day or row["people"] != "30":
            raise ValueError(f"{path}: invalid balance or population at day {day}")
        if (mode == "no_exchange" and row["first_trade_sec"]) or (mode == "no_hiring" and row["first_hire_sec"]):
            raise ValueError(f"{path}: disabled activity at day {day}")
        if not day:
            if (row["gold"], row["food"], row["merchant_food"]) != ("900", "120", "0"):
                raise ValueError(f"{path}: unexpected initial endowment")
            continue
        stock = sum(int(row[k]) for k in ("food", "home_food", "merchant_food", "reserve_food"))
        if stock < 30 and low is None:
            low = day
        if low and recovered is None and day - 1 <= low + 7 and min(previous, stock) >= 60:
            recovered = day - 1 - low
        previous = stock
        work += int(row["work_sec"])
        forage += int(row["forage_sec"])
        workers += int(row["workers"])
        hunger += int(row["critical_person_sec"])
        if hunger and first_hunger is None:
            first_hunger = day
        if day in (7, 30, days):
            yield dict(seed=seed, layout=layout, mode=mode, day=day, stock_days=round(stock / 60, 3),
                       first_low_day=low, recovery_days=recovered, first_hunger_day=first_hunger,
                       critical_hours=round(hunger / 3600, 2), workers_daily=round(workers / day, 2),
                       work_hours=round(work / 3600, 2), forage_share=round(forage / (work + forage), 4)
                       if work + forage else None,
                       **{k: row[k] for k in ("export_lots", "export_revenue", *PORT) if k in row},
                       stable_producers=row["stable_producers"] if day >= 14 else None,
                       **{k: row[k] for k in ("repeat_traders", "first_trade_sec",
                                              "first_hire_sec", "first_reserve_sec", "hungry_now",
                                              "first_hunger_sec", "hunger_npc", "hunger_ration", "hunger_funds",
                                              "hunger_stock", "hunger_shelves", "hungry_without_ration", "gini", "home_work", "work_miss", "shift_miss")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seed", type=int, choices=VILLAGE_SEEDS)
    parser.add_argument("--days", type=int, default=365)
    parser.add_argument("--profile", choices=("current", "reference", "experimental", "paired"),
                        default="current", help="paired replays the original three-seed #2773 protocol")
    parser.add_argument("--hearth", choices=("control", "cook"), help="experimental override")
    parser.add_argument("--pantry", choices=("control", "solo"), help="experimental override")
    parser.add_argument("--depletion-work", action="store_true", help="scale field output by depletion")
    parser.add_argument("--pack-meals", action="store_true", help="plan a two-portion purchase before a shift")
    parser.add_argument("--portion-kcal", type=int, choices=(1000, 1200, 1500, 1800, 2000), help="energy per full portion")
    parser.add_argument("--satiety-percent", type=int, choices=(100, 110, 120, 150, 180, 200), help="appetite duration relative to v11")
    parser.add_argument("--product-meals", action="store_true", help="use measured energy for purchased products")
    parser.add_argument("--single-portion", action="store_true", help="offer one takeaway portion when a pair is unavailable")
    parser.add_argument("--energy-plan", choices=("off", "meal", "load", "both"), help="consider energy when choosing meals or workload")
    parser.add_argument("--meal-plan", choices=("off", "early"), help="remember meal trips before critical hunger")
    parser.add_argument("--counter", choices=("off", "solo", "relay", "daily", "weekly", "rotate"), help="assigned village counter override")
    parser.add_argument("--demand-plan", choices=("shelf", "history"), help="compare shelf and local demand planning")
    exports = parser.add_mutually_exclusive_group()
    exports.add_argument("--export-market", action="store_true", help="legacy spot buyer with delivery contracts")
    exports.add_argument("--export-policy", choices=("closed", "spot", "spot-open", "advance", "advance-open",
                                                     "port", "port-stock", "port-advance", "v8"),
                         help="weekly buyer or port orders with hiring, stock only or advance funding, v8 restores previous markets")
    contracts = parser.add_mutually_exclusive_group()
    contracts.add_argument("--delivery", action="store_true", help="use v2 delivery contracts in both layouts")
    contracts.add_argument("--field-shift", action="store_true", help="pay for field time instead of delivery")
    parser.add_argument("--skilled-shift", action="store_true", help="scale field output with farming practice")
    parser.add_argument("--mentoring", action="store_true", help="allow mentoring on skilled field shifts")
    parser.add_argument("--shift-pay", choices=("cash", "food", "mixed"), help="compare two-meal wages")
    parser.add_argument("--local-offers", choices=("first", "single", "nearby", "compare", "counter"),
                        help="compare nearby offers by default, first replays v7, single/compare/counter extend reach")
    args = parser.parse_args()
    if args.export_market and args.field_shift:
        parser.error("--export-market requires delivery contracts")
    if args.shift_pay and not args.field_shift:
        parser.error("--shift-pay requires --field-shift")
    if args.skilled_shift and not args.field_shift:
        parser.error("--skilled-shift requires --field-shift")
    if args.profile != "experimental" and (
            args.hearth or args.pantry or args.meal_plan or args.counter or args.delivery or args.field_shift or args.export_market or
            args.demand_plan or args.export_policy or args.mentoring or args.local_offers or args.depletion_work or
            args.energy_plan or args.pack_meals or args.single_portion or
            args.portion_kcal or args.satiety_percent or args.product_meals):
        parser.error("only --profile experimental accepts overrides")
    if args.satiety_percent and (not args.portion_kcal or args.satiety_percent*10 > args.portion_kcal):
        parser.error("--satiety-percent requires --portion-kcal and cannot exceed its relative size")
    if args.product_meals and args.shift_pay in ("mixed", "food"):
        parser.error("--product-meals does not support in-kind shift pay")
    if args.pack_meals and args.single_portion:
        parser.error("--pack-meals requires two-portion offers")
    inherit_shift = not (args.delivery or args.field_shift or args.export_market)
    if args.depletion_work and args.field_shift and not args.skilled_shift:
        parser.error("--depletion-work requires skilled shifts or delivery")
    if args.mentoring and not (inherit_shift or args.skilled_shift):
        parser.error("--mentoring requires inherited or explicit skilled field shifts")
    if args.mentoring and args.shift_pay in ("mixed", "food"):
        parser.error("--mentoring requires cash wages")
    if args.local_offers and args.shift_pay in ("mixed", "food"):
        parser.error("--local-offers requires cash wages")
    paired = args.profile == "paired"
    if paired and args.seed is not None and args.seed not in SEEDS:
        parser.error("paired requires seed 1, 41 or 73")
    seeds = SEEDS if paired else VILLAGE_SEEDS
    options = [] if paired else ["--access"]
    if args.depletion_work:
        options.append("--depletion-work")
    if args.pack_meals:
        options.append("--pack-meals")
    if args.single_portion:
        options.append("--single-portion")
    rules = {}
    offers = None
    if args.profile in ("current", "experimental"):
        rules = {"hearth": args.hearth or "cook", "pantry": args.pantry or "solo"}
        for name, value in rules.items():
            options.extend(["--" + name, value])
        if args.export_market:
            options.append("--export-market")
        if args.shift_pay not in ("mixed", "food"):
            offers = args.local_offers or "nearby"
            options.extend(["--local-offers", offers])
    if not 1 <= args.days <= 365:
        parser.error("days must be in 1..365")
    args.out.mkdir(parents=True, exist_ok=False)
    with (args.out / "comparison.csv").open("w", newline="") as stream:
        writer = None
        for seed in seeds if args.seed is None else [args.seed]:
            for mode in MODES if paired else ("full",):
                assigned = village(seed, False, mode)
                free = village(seed, True, mode)
                if comparable(assigned) != comparable(free):
                    raise ValueError(f"unpaired worlds for {seed} {mode}")
                for layout, files in (("assigned", assigned), ("free", free)):
                    folder = args.out / str(seed) / mode / layout
                    folder.mkdir(parents=True)
                    for name, value in files.items():
                        (folder / name).write_text(encode(value), encoding="utf-8")
                    counter = (args.counter or "rotate") if rules and layout == "assigned" else "off"
                    # Only the historical export trial forces delivery in both layouts.
                    inherited = bool(rules) and layout == "assigned" and inherit_shift
                    skilled = inherited or args.skilled_shift
                    shift = inherited or args.field_shift
                    labor = ["--field-shift"] if shift else []
                    plan = (args.demand_plan or ("history" if layout == "free" else "shelf")) if rules else "off"
                    if plan != "off":
                        labor.extend(["--demand-plan", plan])
                    export_policy = "spot" if args.export_market else args.export_policy
                    if export_policy in (None, "v8"):
                        if rules and layout == "assigned":
                            export_policy = "spot-open"
                        else:
                            export_policy = "port-advance" if rules and export_policy is None else "closed"
                    if rules and not args.export_market:
                        labor.extend(["--export-policy", export_policy])
                    if skilled:
                        labor.append("--skilled-shift")
                        if args.mentoring:
                            labor.append("--mentoring")
                    if args.shift_pay:
                        labor.extend(["--shift-pay", args.shift_pay])
                    seller = "R_00006#0" if counter != "off" else None
                    shop = ["--civic-seller", seller, "--counter", counter] if seller else []
                    meal_plan = args.meal_plan or ("early" if rules and layout == "assigned" else "off")
                    energy = (args.energy_plan or ("meal" if layout == "assigned" else "load")) if rules else "off"
                    # Explicit calories replay a uniform trial unless products are requested.
                    kcal, satiety = (1800, 120) if layout == "assigned" else (2000, 150)
                    if not rules or args.portion_kcal:
                        kcal, satiety = args.portion_kcal or 1000, args.satiety_percent or 100
                    products = args.product_meals or (bool(rules) and not args.portion_kcal and
                                                      args.shift_pay not in ("mixed", "food"))
                    if kcal != 1000:
                        shop.extend(["--portion-kcal", str(kcal)])
                    if satiety != 100:
                        shop.extend(["--satiety-percent", str(satiety)])
                    if products:
                        shop.append("--product-meals")
                    if energy != "off":
                        shop.extend(["--energy-plan", energy])
                    if meal_plan == "early":
                        shop.extend(["--meal-trip", "early"])
                    subprocess.run([args.runner.resolve(), "--world", folder / "world.json", "--config",
                                    folder / "config.json", "--policy", "teacher", "--seed", str(seed),
                                    "--days", str(args.days), "--summary-only", "--flows", *options, *labor, *shop, "--out", folder],
                                   check=True)
                    for result in summarize(folder / "society-flows.csv", seed, layout, mode, args.days):
                        if not paired:
                            if rules:
                                result.setdefault("export_lots", 0)
                                result.setdefault("export_revenue", 0)
                                # The default combines two different markets in one CSV.
                                if args.export_policy is None and not args.export_market:
                                    for key in PORT:
                                        result.setdefault(key, 0)
                            result.update(profile=args.profile, hearth=rules.get("hearth", "off"),
                                          pantry=rules.get("pantry", "off"), counter=counter, civic_seller=seller,
                                          meal_aid=False, meal_plan=meal_plan, export_market=export_policy != "closed",
                                          export_policy=export_policy, field_shift=shift,
                                          skilled_shift=skilled, demand_plan=plan,
                                          shift_pay=args.shift_pay or ("bid" if shift else "delivery"))
                            if args.depletion_work:
                                result["depletion_work"] = True
                            if args.pack_meals:
                                result["pack_meals"] = True
                            if args.single_portion:
                                result["single_portion"] = True
                            if rules:
                                result["energy_plan"] = energy
                                result["portion_kcal"] = kcal
                                result["satiety_percent"] = satiety
                                result["product_meals"] = products
                            if args.mentoring:
                                result["mentoring"] = skilled
                            if offers:
                                result["local_offers"] = offers
                            result.update({k: files["config.json"]["social"][k] for k in (
                                "market_exchange", "economic_memory", "households", "private_hiring",
                                "harvest_contracts", "supply_orders", "food_reserve")})
                        if writer is None:
                            writer = csv.DictWriter(stream, fieldnames=result, lineterminator="\n")
                            writer.writeheader()
                        writer.writerow(result)
                    stream.flush()


if __name__ == "__main__":
    main()
