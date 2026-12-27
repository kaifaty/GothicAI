#!/usr/bin/env python3
"""Generate asset-free society-world v3 inputs. See docs/society-sim.md."""

import argparse
import hashlib
import json
import random
from pathlib import Path

TEMPLATE = Path(__file__).resolve().parents[1] / "data/society/social_config.json"
# Population, producers, merchants, guards, field slots, street spacing (cm), shift hours.
PRESETS = {
    "village": (30, 6, 2, 3, 6, 1500, 8),
    "port": (120, 12, 16, 9, 14, 1100, 8),
    "fortress": (96, 10, 4, 36, 10, 1000, 6),
    "monastery": (48, 12, 2, 4, 12, 1300, 12),
    "border": (24, 3, 1, 12, 3, 2400, 6),
    "region": (1024, 192, 64, 96, 192, 1800, 8),
    "scarcity": (30, 0, 0, 0, 0, 1500, 8),
}


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False) + "\n"


def generate(preset, seed, *, free=False, traits="mixed", gold=30, food=None, beds=None, **changes):
    defaults = dict(zip(("population", "producers", "merchants", "guards", "fields", "spacing_cm", "shift_hours"),
                        PRESETS[preset]))
    n = changes.get("population", defaults["population"])
    if not 1 <= n <= 10000 or not 0 <= seed < 2**64:
        raise ValueError("population must be 1..10000 and seed an unsigned 64-bit integer")
    if preset == "region" and n < 1000:
        raise ValueError("region needs at least 1000 residents")
    for key in ("producers", "merchants", "guards", "fields"):
        defaults[key] = defaults[key] * n // defaults["population"]
    if changes.keys() - defaults.keys():
        raise ValueError("unknown world parameter")
    p = defaults | changes
    producers, merchants, guards = (p[k] for k in ("producers", "merchants", "guards"))
    fields, spacing, shift = p["fields"], p["spacing_cm"], p["shift_hours"]
    scarce = preset == "scarcity"
    if beds is None:
        beds = n
    if food is None:
        food = 0 if scarce else 4
    if min(producers, merchants, guards) < 0 or producers + merchants + guards > n:
        raise ValueError("role counts must fit the population")
    if not 0 <= beds <= n or not 0 <= fields <= n or (producers and not fields):
        raise ValueError("beds and fields must fit the population and producers need a field")
    if not 600 <= spacing <= 20000 or shift <= 0 or 24 % shift:
        raise ValueError("spacing must be 600..20000 cm and shift hours must divide 24")
    if not 0 <= food <= 16 or not 0 <= gold <= 100000 or traits not in ("mixed", "uniform"):
        raise ValueError("invalid initial stock or trait mode")
    if scarce and (fields or food or producers or merchants or guards):
        raise ValueError("scarcity requires no food, fields or assignments")

    config = json.loads(TEMPLATE.read_text(encoding="utf-8"))
    config["decisions"].pop("places", None)
    config["decisions"]["protected"] = None
    config["traits"]["cards"] = "cards.json"
    if traits == "uniform":
        config["traits"]["noise"] = 0
    social = config["social"]
    social.update(strict_economy=True, uniform_start=True, start_gold=gold, start_food=food,
                  guild_roles=[], merchant_ids=[], innkeeper_ids=[], shift_hours=shift)
    if guards and not free:
        # Only the assigned post routine places a resident in a duty group.
        social["guild_roles"] = [dict(guilds=[0], role="citizen", duty="guard")]
    if scarce:
        social.update(forage_capacity=1, forage_regen_hours=8760)

    rng = random.Random(seed)
    points, rooms, objects, edges, npcs = [], [], [], [], []
    cards, skills = {}, {}

    def point(name, x, z, *, room=None, near=None):
        idx = len(points)
        points.append(dict(id=idx, name=name, pos=[x, 0, z], room=room,
                           freepoint=near is not None, near_waypoint=near))
        return idx

    def link(a, b):
        x, _, z = points[a]["pos"]
        u, _, v = points[b]["pos"]
        length = abs(x - u) + abs(z - v)
        edges.extend(([a, b, length], [b, a, length]))

    # Each outdoor square is also one shared gathering site. Homes are private.
    blocks = 1 if scarce else (n + 7) // 8
    width = 16 if preset == "region" else blocks
    for i in range(blocks):
        point(f"ZONE_{i:04}_SQUARE", i % width * spacing, i // width * spacing)
        if i % width:
            link(i - 1, i)
        if i >= width:
            link(i - width, i)

    homes = list(range(n))
    rng.shuffle(homes)
    plots = []
    for i in range(fields):
        hub = homes[i] % blocks
        x, _, z = points[hub]["pos"]
        plots.append(point(f"FP_PICK_{i:05}", x + 120 + 20 * (homes[i] // blocks), z, near=hub))

    def entry(start, end, state, target):
        return dict(start=start, end=end, state=state, waypoint=target, waypoint_name=points[target]["name"])

    if preset == "monastery":
        for hub in range(blocks):
            objects.append(dict(id=hub, vob=f"SHRINE_{hub}", scheme="INNOS", focus="",
                                pos=points[hub]["pos"], waypoint=hub, owner_npc=None, owner_guild=None,
                                container=False, room=None))

    for i, lot in enumerate(homes):
        key = f"R_{i:05}"
        hub = lot % blocks
        x, _, z = points[hub]["pos"]
        room = f"HOME_{lot:05}"
        rooms.append(dict(name=room, owner_npc=key, owner_guild=None))
        slot = lot // blocks
        home = point(room, x + 20 * slot, z + (600 + 120 * (slot // 2)) * (-1 if slot % 2 else 1), room=room)
        link(hub, home)
        if lot < beds:
            objects.append(dict(id=len(objects), vob=f"BED_{lot:05}", scheme="BEDHIGH", focus="",
                                pos=points[home]["pos"], waypoint=home, owner_npc=key, owner_guild=None,
                                container=False, room=room))

        routine = [entry(0, 0, "ZS_STAND_WP", home)]
        if not free:
            if i < producers:
                routine = [entry(480, 960, "ZS_PICK_FP", plots[i % fields]),
                           entry(960, 480, "ZS_STAND_WP", home)]
            elif i < producers + merchants:
                social["merchant_ids"].append(key)
                routine = [entry(480, 1080, "ZS_STAND_WP", hub), entry(1080, 480, "ZS_STAND_WP", home)]
            elif i < producers + merchants + guards:
                post = ((i - producers - merchants) // (24 // shift)) % blocks
                routine = [entry(0, 0, "ZS_STAND_GUARDING", post)]
        npcs.append(dict(id=key, key=key + "#0", name=key, guild=0, person=True, start_waypoint=home,
                         start_aistate=None, walk_cm_per_s=115, mm_schedule=None, routine=routine))
        cards[key] = {scale: rng.randint(1, 5) for scale in config["traits"]["scales"]}
        if traits == "uniform":
            cards[key] = dict.fromkeys(cards[key], 3)
        skills[key] = {skill: rng.randint(1, 5) for skill in ("farming", "trade", "craft", "local_knowledge")}

    world = dict(format="society-world", version=3, world=preset.upper(), engine_commit="synthetic",
                 start=dict(day=0, minute=480), clock=dict(game_seconds_per_real_second=14.5),
                 movement=dict(walk_cm_per_s=115, run_cm_per_s=345, source="synthetic"),
                 waypoints=points, rooms=sorted(rooms, key=lambda r: r["name"]),
                 edges=sorted(edges), objects=objects, npcs=npcs)
    world["data_fingerprint"] = hashlib.sha256(encode(world).encode()).hexdigest()
    return {"world.json": world, "config.json": config, "cards.json": {"version": 1, "cards": cards},
            "skills.json": skills}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--preset", choices=PRESETS, default="village")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--pair", action="store_true", help="assigned and free villages of exactly 30 residents")
    parser.add_argument("--shocks", type=Path, help="external event list to keep separate from the initial state")
    parser.add_argument("--shift-hours", type=int, default=argparse.SUPPRESS,
                        help="requested minimum shift dividing 24, subject to relief coverage")
    parser.add_argument("--traits", choices=("mixed", "uniform"), default="mixed")
    for name in ("population", "producers", "merchants", "guards", "beds", "fields", "spacing-cm",
                 "gold", "food"):
        parser.add_argument("--" + name, type=int, default=argparse.SUPPRESS)
    args = vars(parser.parse_args())
    out, pair, source = (args.pop(k) for k in ("out", "pair", "shocks"))
    if pair and (args["preset"] != "village" or args.get("population", 30) != 30):
        parser.error("--pair requires village and population 30")
    try:
        shocks = json.loads(source.read_text(encoding="utf-8")) if source else []
        if not isinstance(shocks, list) or not all(isinstance(s, dict) and type(s.get("day")) is int
                                                   and s["day"] >= 0 and isinstance(s.get("kind"), str)
                                                   and s["kind"].strip() for s in shocks):
            raise ValueError("each external event needs a nonnegative day and kind")
        if pair and all(args.get(k) == 0 for k in ("producers", "merchants", "guards")):
            raise ValueError("the assigned village needs at least one role")
        # Reject non-finite numbers before writing any file from an external event list.
        files = {"shocks.json": shocks, "scenario.json": {**args, "pair": pair}}
        for mode in (["assigned", "free"] if pair else [""]):
            batch = generate(**args, free=mode == "free")
            files.update({str(Path(mode) / key): value for key, value in batch.items()})
        for name, value in files.items():
            path = out / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(encode(value).encode("utf-8"))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
