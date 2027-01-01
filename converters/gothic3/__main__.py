"""Publish a Genome region's placement graph and one animated resident as SDK v1."""

import argparse
from contextlib import closing
import hashlib
import json
from pathlib import Path, PurePosixPath
import runpy
import sqlite3
import sys
import tempfile

from actor import parse_actor, validate_skin
import catalog
from pak import index
from story import build_story, check_story
from world import Reader, parse_template, parse_world


def resolve(files, reference):
    path = reference.replace("\\", "/").lower()
    if "/" in path:
        if path not in files:
            raise ValueError(f"Missing resource {reference}")
        return files[path]
    matches = [member for key, member in files.items() if key.rsplit("/", 1)[-1] == path]
    if len(matches) != 1:
        raise ValueError(f"Expected one resource {reference}, found {len(matches)}")
    return matches[0]


def pose(matrix):
    # Genome row vectors become SDK columns. Reflect Z on both sides to
    # preserve the local axes under composition, including nonuniform scales.
    if any(abs(a - b) > 1e-5 for a, b in zip(matrix[3::4], (0, 0, 0, 1))):
        raise ValueError(f"Non-affine placement {matrix[3::4]}")
    values = [-x if (i // 4 == 2) != (i % 4 == 2) else x for i, x in enumerate(matrix)]
    values[3::4] = [0, 0, 0, 1]
    return values


def placements(entities):
    for entity in entities:
        local = pose(entity["local"])
        parent = entity["parent"]
        row = dict(id="gothic3:" + entity["guid"], transform=local)
        if parent is None:
            combined = local
        else:
            ancestor = entities[parent]
            row["parent"] = "gothic3:" + ancestor["guid"]
            basis = pose(ancestor["world"])
            combined = [sum(basis[k * 4 + r] * local[c * 4 + k] for k in range(4))
                        for c in range(4) for r in range(4)]
        for i, (actual, expected) in enumerate(zip(combined, pose(entity["world"]))):
            if abs(actual - expected) > (0.01 if i >= 12 else 1e-5):
                raise ValueError(f"Inconsistent placement {row['id']} at component {i}")
        yield row


def capsules(entity):
    if not entity["collision_enabled"] or not entity["shapes"]:
        raise ValueError("Missing resident collision")
    result = []
    for shape in entity["shapes"]:
        if shape["type"] != 4 or shape["radius"] <= 0 or shape["height"] <= 0:
            raise ValueError("Expected resident capsules with positive dimensions")
        x, y, z = shape["center"]
        axes = [-v if (i // 3 == 2) != (i % 3 == 2) else v for i, v in enumerate(shape["orientation"])]
        result.append(dict(shape, center=[x, y, -z], orientation=axes))
    return result


def check_material(data):
    reader = Reader(data)
    reader.expect("6s", b"\x01\0\x01\x01\0\x01")
    name = reader.take(reader.number("H"))
    if name != b"eCResourceShaderMaterial_PS":
        raise ValueError("Expected an XSHMAT material")
    reader.expect("3s", b"\x01\0\0")
    version = reader.number("H")
    if version not in (1, 81):
        raise ValueError(f"Unsupported material version {version}")
    reader.expect("H", version)
    payload = reader.take(reader.number())
    if not payload:
        raise ValueError("Empty XSHMAT material")
    reader.finish()


def encoded(value):
    return json.dumps(value, separators=(",", ":"), allow_nan=False).encode("utf-8") + b"\n"


def resident(entity, template, load):
    slots = entity["slots"]
    if ("gCNPC_PS" not in entity["classes"] or not template["slots"] or len(slots) < 2
            or slots[0] != template["slots"][0] or slots[0][0] != "main"):
        raise ValueError("Resident has no compatible template rig and skinned parts")
    parts = []
    bounds = []
    for slot, filename, switch, alternate in slots:
        path = PurePosixPath(filename.replace("\\", "/"))
        if path.suffix.lower() != ".fxa":
            raise ValueError(f"Unsupported actor reference {filename}")
        model, raw = load(str(path.with_suffix(".xact")))
        actor = parse_actor(raw)
        if not parts:
            rig = actor
        else:
            if not actor["bounds"] or not actor["influences"]:
                raise ValueError(f"Missing skinned mesh in {filename}")
            # The animated face has its own additional bones and replaces the
            # primary head. Only simultaneous parts define the placement box.
            if not alternate:
                validate_skin(rig, actor)
                bounds.append(actor["bounds"])
        if actor["bounds"]:
            lo, hi = actor["bounds"]
            actor["bounds"] = [[lo[0], lo[1], -hi[2]], [hi[0], hi[1], -lo[2]]]
        links = []
        for name in actor.pop("materials"):
            if not name.lower().endswith(".xshmat"):
                raise ValueError(f"Unsupported material reference {name}")
            shader, data = load(name)
            check_material(data)
            links.append(shader)
        parts.append(dict(slot=slot, switch=switch, alternate=alternate, model=model,
                          materials=links, **actor))
    # Compare asymmetric extents before changing basis. A swapped axis or a
    # metres/centimetres mix-up must not silently produce a plausible pose.
    if not bounds:
        raise ValueError("Missing primary actor parts")
    actual = [op(b[i][axis] for b in bounds) for i, op in enumerate((min, max)) for axis in range(3)]
    if any(abs(a - b) > 0.01 for a, b in zip(actual, entity["local_bounds"])):
        raise ValueError("Resident parts differ from the placement bounds")
    return dict(instance="gothic3:" + entity["guid"], creator=entity["creator"],
                capsules=capsules(entity), parts=parts)


def sdk_validate(output):
    reader = runpy.run_path(str(Path(__file__).resolve().parents[2] / "sdk/content/validate.py"))
    return reader["validate"](output)


def validate(output, story):
    manifest = sdk_validate(output)
    if not story:
        return

    def rebuild(entity, template, assets):
        def load(reference):
            resource = resolve(assets, reference)
            if resource["codec"] != "genome" + PurePosixPath(reference).suffix.lower():
                raise ValueError(f"Incorrect resident resource type for {reference}")
            return resource["id"], (output / resource["path"]).read_bytes()

        return json.loads(encoded(resident(entity, template, load)))

    check_story(output, manifest, rebuild)


def convert(data, output, region, template_path, balance, quest, motion):
    def family(name):
        return index(data, name, balance=balance)

    resources = {}

    def store(member, raw):
        path = member.name.lower()
        key = hashlib.sha256(path.encode("utf-8")).hexdigest()
        resource = "gothic3_asset:" + key
        if resource not in resources:
            suffix = PurePosixPath(path).suffix
            filename = key + suffix
            (output / filename).write_bytes(raw)
            resources[resource] = dict(id=resource, codec="genome" + suffix, path=filename,
                                       sha256=hashlib.sha256(raw).hexdigest(),
                                       archive=member.archive.name, member=member.name)
        return resource

    templates = family("Templates")
    reference = resolve(templates, template_path)
    if not reference.name.lower().endswith(".tple"):
        raise ValueError("Expected a .tple template")
    raw = reference.read()
    template = parse_template(raw)
    template_id = "gothic3_template:" + template["guid"]
    store(reference, raw)
    instances = []
    sources = []
    selected = []
    for key, member in sorted(family("Projects_compiled").items()):
        if not region or region.lower() not in key or not key.endswith((".lrentdat", ".node")):
            continue
        raw = member.read()
        entities = parse_world(raw, resident_guid=template["guid"] if quest else None)
        source = store(member, raw)
        sources.append(source)
        for row, entity in zip(placements(entities), entities):
            row.update(template="gothic3_template:placement", source=source)
            if entity["creator"] == template["guid"]:
                selected.append(entity)
                row["template"] = template_id
            instances.append(row)
    if len(selected) != 1:
        raise ValueError(f"Expected one placement for {template_path}, found {len(selected)}")

    def publish(name, record):
        payload = encoded(record)
        path = name + ".json"
        (output / path).write_bytes(payload)
        key = "gothic3:" + name
        resources[key] = dict(id=key, path=path, codec=f"genome.{name}.v1",
                              sha256=hashlib.sha256(payload).hexdigest())

    animations = family("_compiledAnimation")
    materials = family("_compiledMaterial")

    def load(reference):
        member = resolve(animations if reference.lower().endswith(".xact") else materials, reference)
        raw = member.read()
        return store(member, raw), raw

    binding = resident(selected[0], template, load)
    publish("resident", binding)
    manifest = dict(schema=1, coordinates="right-handed-y-up-cm", locales=[],
                    templates=[dict(id="gothic3_template:placement", resources=sources),
                               dict(id=template_id, resources=[k for k in resources if k not in sources])],
                    instances=instances, extensions=[dict(id="gothic3:genome", version=1, required=False,
                                                          resources=list(resources))])
    if quest:
        story = build_story(selected[0], binding, templates, family, quest, resolve(animations, motion), manifest, store)
        publish("story", story)
        manifest["extensions"].append(dict(id="gothic3:quest_links", version=1, required=False, resources=list(resources)))
    manifest["resources"] = list(resources.values())
    (output / "manifest.json").write_bytes(encoded(manifest))
    validate(output, bool(quest))
    print(f"{len(sources)} world files, {len(instances)} placements, {len(selected)} resolved resident, "
          f"{len(binding['parts'])} model bindings, {len(binding['capsules'])} capsules")


def audit_command(command):
    parser = argparse.ArgumentParser(prog=f"gothic3 {command}")
    if command == "audit":
        parser.add_argument("data", type=Path)
        parser.add_argument("--version", required=True, help="Source edition and patch level")
        parser.add_argument("--language", required=True, help="Source language")
        parser.add_argument("--balance", action="store_true")
    parser.add_argument("output", type=Path)
    if command == "select":
        parser.add_argument("kind", choices=("item", "animation", "quest"))
        parser.add_argument("name")
    args = parser.parse_args(sys.argv[2:])
    try:
        if command == "audit":
            if args.output.exists() or args.output.is_symlink() or args.data.resolve() in args.output.resolve().parents:
                raise ValueError("Use a new output directory outside Data")
            with tempfile.TemporaryDirectory(dir=args.output.parent) as temp:
                stage = Path(temp) / "audit"
                stage.mkdir()
                report = catalog.audit(args.data, stage, args.version, args.language, args.balance, sdk_validate)
                stage.rename(args.output)
        elif command == "verify":
            report = catalog.reread(args.output, sdk_validate)
            if report != json.loads((args.output / "coverage.json").read_bytes()):
                raise ValueError("Coverage report differs from the catalogue")
        else:
            with closing(catalog.open_catalog(args.output, sdk_validate)) as db:
                print(json.dumps(catalog.select(db, args.kind, args.name)))
            return
        print(json.dumps(report, sort_keys=True))
        if command == "audit" and report["status"] == "incomplete":
            parser.exit(2)
    except (OSError, ValueError, sqlite3.Error, TypeError, KeyError) as exc:
        parser.exit(1, f"Genome {command} failed: {exc}\n")


def main():
    if len(sys.argv) > 1 and sys.argv[1] in ("audit", "verify", "select"):
        return audit_command(sys.argv[1])
    parser = argparse.ArgumentParser(description=__doc__)
    if sys.argv[1:2] == ["check-story"]:
        parser.add_argument("package", type=Path)
        try:
            validate(parser.parse_args(sys.argv[2:]).package, True)
        except (ValueError, OSError) as exc:
            parser.exit(1, f"Genome story check failed: {exc}\n")
        return
    parser.add_argument("data", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--region", required=True, help="Substring of the virtual world path")
    parser.add_argument("--template", required=True, help="Resident .tple path in Templates")
    parser.add_argument("--balance", action="store_true", help="Include Alternative Balancing layers")
    parser.add_argument("--quest", help="Delivery quest name in Quests")
    parser.add_argument("--motion", help="Compatible .xmot member in _compiledAnimation")
    args = parser.parse_args()
    if (args.quest is not None or args.motion is not None) and not (args.quest and args.motion):
        parser.error("--quest and --motion must be supplied together")
    try:
        if args.output.exists():
            raise ValueError(f"Output already exists: {args.output}")
        with tempfile.TemporaryDirectory(dir=args.output.parent) as temp:
            stage = Path(temp) / "package"
            stage.mkdir()
            convert(args.data, stage, args.region, args.template, args.balance, args.quest, args.motion)
            stage.rename(args.output)
    except (ValueError, OSError) as exc:
        parser.exit(1, f"Genome import failed: {exc}\n")


if __name__ == "__main__":
    main()
