"""Join the selected resident's inventory, motion and dialogue inside the Genome extension."""

import json

from motion import parse_motion
from quest import read_quest, validate_quest
from world import parse_template, parse_world


def _items(files, entries, delivery):
    # A template may mention other items. Only its reference header identifies it.
    wanted = {e["template"]: bytes.fromhex(e["template"]) for e in entries}
    name = delivery.encode("latin1")
    found = set()
    for path, member in sorted(files.items()):
        if not path.endswith(".tple"):
            continue
        raw = member.read()
        if name not in raw and not any(guid in raw for guid in wanted.values()):
            continue
        item = parse_template(raw)
        guid = item["guid"]
        if guid not in wanted and item["name"] != delivery:
            continue
        if guid in found or "gCItem_PS" not in item["classes"]:
            raise ValueError(f"Ambiguous or invalid item template {guid}")
        found.add(guid)
        yield item, member, raw
    if wanted.keys() - found:
        raise ValueError(f"Missing inventory templates {sorted(wanted.keys() - found)}")


def build_story(entity, binding, templates, family, name, motion, manifest, store):
    quest = read_quest(family, name, entity["name"])
    inventory = entity["inventory"]
    entries = inventory["slots"] + inventory["stacks"]
    deliveries = []
    for item, member, raw in _items(templates, entries, quest["item"]):
        key = "gothic3_template:" + item["guid"]
        manifest["templates"].append(dict(id=key, resources=[store(member, raw)]))
        if item["name"] == quest["item"]:
            deliveries.append(key)
    if len(deliveries) != 1:
        raise ValueError(f"Expected one delivery template for {quest['item']}")
    instances = {row["id"]: row for row in manifest["instances"]}
    for entry in entries:
        if entry["item"]:
            key = "gothic3:" + entry["item"]
            if key not in instances:
                raise ValueError(f"Missing placed inventory item {key}")
            instances[key]["template"] = "gothic3_template:" + entry["template"]
    raw = motion.read()
    clip = parse_motion(raw, binding["parts"][0]["bones"])
    return dict(instance=binding["instance"], name=entity["name"], inventory=inventory,
                motion=dict(resource=store(motion, raw), **clip), delivery=deliveries[0], quest=quest)


def check_story(root, manifest, rebuild):
    """Read the checked SDK package without opening the installation."""
    try:
        _check_story(root, manifest, rebuild)
    except (KeyError, IndexError, AttributeError, TypeError) as error:
        raise ValueError(f"Invalid Genome story link: {error}") from error


def _check_story(root, manifest, rebuild):
    resources = {r["id"]: r for r in manifest["resources"]}
    instances = {r["id"]: r for r in manifest["instances"]}
    templates = {r["id"]: r["resources"] for r in manifest["templates"]}
    extensions = {r["id"]: r for r in manifest["extensions"]}
    story = extensions["gothic3:quest_links"]
    genome = extensions["gothic3:genome"]
    if (story["version"] != 1 or genome["version"] != 1
            or not set(genome["resources"]) <= set(story["resources"])):
        raise ValueError("Invalid Genome story dependencies")

    def read(key, *codecs):
        resource = resources[key]
        if key not in story["resources"] or resource["codec"] not in codecs:
            raise ValueError(f"Missing or incompatible story resource {key}")
        return (root / resource["path"]).read_bytes()

    def item(key):
        source, = templates[key]
        header = parse_template(read(source, "genome.tple"))
        if key != "gothic3_template:" + header["guid"] or "gCItem_PS" not in header["classes"]:
            raise ValueError(f"Invalid item template {key}")
        return header

    record = json.loads(read("gothic3:story", "genome.story.v1"))
    resident = json.loads(read("gothic3:resident", "genome.resident.v1"))
    owner = instances[record["instance"]]
    creator = resident["creator"]
    refs = templates[owner["template"]]
    source, = [key for key in refs if resources[key]["codec"] == "genome.tple"]
    npc = parse_template(read(source, "genome.tple"))
    if (owner["id"] != resident["instance"] or owner["template"] != "gothic3_template:" + creator
            or npc["guid"] != creator or "gCNPC_PS" not in npc["classes"]
            or "gothic3:resident" not in refs or not set(refs) <= set(genome["resources"])
            or owner["source"] not in templates["gothic3_template:placement"]
            or owner["source"] not in genome["resources"]):
        raise ValueError("Mismatched resident template")
    world = parse_world(read(owner["source"], "genome.node", "genome.lrentdat"), resident_guid=creator)
    placed = {"gothic3:" + e["guid"]: e for e in world}
    entity = placed[owner["id"]]
    inventory = entity["inventory"]
    if (entity["creator"] != creator or entity["name"] != record["name"] or npc["name"] != record["name"]
            or inventory != record["inventory"]):
        raise ValueError("Resident or inventory differs from the world record")
    for entry in inventory["slots"] + inventory["stacks"]:
        key = "gothic3_template:" + entry["template"]
        item(key)
        if entry["item"]:
            child = instances["gothic3:" + entry["item"]]
            if child["template"] != key or child["parent"] != owner["id"] or child["source"] != owner["source"]:
                raise ValueError(f"Invalid placed item {child['id']}")

    assets = {resources[key]["member"].lower(): resources[key] for key in refs
              if resources[key]["codec"] in ("genome.xact", "genome.xshmat")}
    if resident != rebuild(entity, npc, assets):
        raise ValueError("Resident binding differs from the packaged actors and materials")
    bones = resident["parts"][0]["bones"]
    motion = record["motion"]["resource"]
    clip = parse_motion(read(motion, "genome.xmot"), bones)
    if record["motion"] != dict(resource=motion, **clip):
        raise ValueError("Animation differs from the packaged channels")

    quest = record["quest"]
    validate_quest(quest, record["name"])
    if item(record["delivery"])["name"] != quest["item"]:
        raise ValueError("Mismatched delivery template")
    print(f"{len(inventory['slots'])} occupied slots, {len(inventory['stacks'])} stacks, "
          f"{len(bones)} bones, {len(clip['tracks'])} channels, {len(clip['unbound'])} static helpers, "
          f"{len(quest['infos'])} infos, {sum(len(i['script']) for i in quest['infos'])} script rows, "
          f"{len(quest['texts'])} text keys, {len(quest['languages'])} languages")
