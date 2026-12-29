"""Read the Gothic I Old Camp sample with just the SDK and the package."""
import argparse
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "sdk/content"))
from validate import require, validate


def check(root):
    manifest = validate(root)
    resources = {r["id"]: r for r in manifest["resources"]}
    instances = {i["id"]: i for i in manifest["instances"]}
    templates = {t["id"]: t for t in manifest["templates"]}

    def read(instance, expected):
        refs = templates[instance["template"]]["resources"]
        require(refs == expected, instance["id"], "unexpected sample bindings")
        return [json.loads((root / resources[key]["path"]).read_bytes()) for key in refs]

    scene, = read(instances["gothic1:old_camp"], ["gothic1:scene"])
    resident = instances["gothic1:old_camp/resident"]
    rig, story = read(resident, ["gothic1:animation", "gothic1:story_ru"])
    npc, item, quest = story["npc"], story["item"], story["quest"]
    points = scene["waypoints"]
    route = [call["waypoint"] for call in npc["routine"]]
    require(len(route) == 4 and all(call["activity"] and len(call["hours"]) == 4 for call in npc["routine"])
            and npc["schedule"], "routine", "missing schedule calls")
    require(npc["spawn"] == scene["spawn"]["name"] and resident["transform"][12:15] == scene["spawn"]["position"]
            and list(dict.fromkeys(route)) == [p["name"] for p in points] and
            scene["edge"] == [0, 1] and len(points) == 2 and
            math.isclose(math.dist(*(p["position"] for p in points)), 518.235, abs_tol=0.01),
            "scene", "wrong spawn or routine connection")
    require(item["visual"] == scene["item"]["source"] and item["symbol"] == quest["success"]["item"],
            "item", "broken inventory or mesh reference")
    for key, count in (("world", 56), ("item", 48)):
        mesh = scene[key]
        require(len(mesh["triangles"]) == count, key, "unexpected triangle count")
        for face in mesh["triangles"]:
            require(0 <= face["material"] < len(mesh["materials"]) and len(face["corners"]) == 3 and
                    all(0 <= c["vertex"] < len(mesh["positions"]) for c in face["corners"]),
                    key, "invalid triangle")

    nodes = rig["nodes"]
    require(npc["visual"] == rig["visual"] and len(nodes) == 34 and
            sorted(rig["tracks"]) == list(range(len(nodes))) and rig["frames"] == 50 and
            len(rig["samples"]) == rig["frames"] * len(rig["tracks"]),
            "animation", "broken clip binding")
    for index in range(len(nodes)):
        visited = set()
        while index != -1:
            require(0 <= index < len(nodes) and index not in visited, "skeleton", "bad parent")
            visited.add(index)
            index = nodes[index]["parent"]

    choices = quest["choices"]
    require(quest["opening"]["requires"] == "DIA_WHISTLER_IAMNEW" and
            [(v["status"], v["ore"]) for v in choices] == [(quest["running"], 100), (None, 0), (None, 0)]
            and choices[0]["function"] == "DIA_WHISTLER_FAVOUR_OK" and all(c["text"] for c in choices),
            "dialogue", "opening or choice effects differ")
    success, failure = quest["success"], quest["failure"]
    lines = [line for part in (quest["opening"], *choices, success, failure) for line in part["lines"]]
    require(story["librarySha256"] and len(lines) == 16 and all(line["block"] >= 0 and line["text"] and line["audio"] for line in lines)
            and [line["onlyUnguilded"] for line in success["lines"]] == [False, False, True],
            "dialogue", "missing or incorrectly gated output")
    # Independent expectations from the stock script, including the deadline boundary.
    expected = {(active, day, sword): (active and day < 2 and sword, active and day >= 2)
                for active in (False, True) for day in range(3) for sword in (False, True)}
    actual = {(c["running"], c["dayOffset"], c["hasItem"]): (c["success"], c["failure"])
              for c in quest["conditions"]}
    require(len(quest["conditions"]) == len(expected) and actual == expected and
            (success["transfer"], success["xp"], success["status"], failure["status"]) == (1, 200, 2, 3),
            "quest", "unexpected conditions or consequences")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    try:
        check(parser.parse_args().directory)
    except (OSError, KeyError, TypeError, IndexError, ValueError) as error:
        parser.exit(1, f"Old Camp: {error}\n")
    print("Old Camp sample verified")
