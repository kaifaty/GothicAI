"""Exercise the standalone content validator outside the source tree."""
import json
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


CONTENT = Path(__file__).resolve().parents[2] / "sdk" / "content"


@pytest.fixture
def package(tmp_path):
    shutil.copy(CONTENT / "validate.py", tmp_path)
    return shutil.copytree(CONTENT / "example", tmp_path / "package")


def validate(package):
    return subprocess.run(
        [sys.executable, "-I", "validate.py", package.name],
        cwd=package.parent, capture_output=True, text=True,
    )


def test_author_package(package):
    result = validate(package)
    assert result.returncode == 0, result.stderr


def test_corrupt_resource(package):
    manifest = json.loads((package / "manifest.json").read_text(encoding="utf-8"))
    resource = manifest["resources"][0]
    (package / resource["path"]).write_bytes(b"changed")
    result = validate(package)
    assert result.returncode != 0
    assert resource["id"] in result.stderr


@pytest.mark.parametrize("change", ["duplicate", "dangling", "cycle", "required", "optional"])
def test_manifest_compatibility(package, change):
    path = package / "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if change == "duplicate":
        record = manifest["templates"][0]
        manifest["templates"].append(record)
    elif change == "dangling":
        record = manifest["instances"][0]
        record["template"] = "sample:missing"
    elif change == "cycle":
        record = manifest["instances"][0]
        record["parent"] = record["id"]
    else:
        record = {"id": "sample:extra", "version": 1, "required": change == "required", "resources": []}
        manifest["extensions"].append(record)
        manifest["instances"][0]["futureField"] = 42
    path.write_text(json.dumps(manifest), encoding="utf-8")
    result = validate(package)
    if change == "optional":
        assert result.returncode == 0, result.stderr
    else:
        assert result.returncode != 0
        assert record["id"] in result.stderr


def test_gothic3_package(tmp_path):
    """Convert a placed resident and audit mixed Genome versions without engine sources."""
    from contextlib import closing
    import hashlib
    import sqlite3
    from struct import pack
    import zlib

    shutil.copytree(CONTENT.parents[1] / "converters/gothic3", tmp_path / "converters/gothic3")
    sdk = tmp_path / "sdk/content"
    sdk.mkdir(parents=True)
    shutil.copy(CONTENT / "validate.py", sdk)
    data = tmp_path / "Data"
    data.mkdir()

    def archive(file, members):
        payload = bytearray()
        directory = bytearray(pack("<32xI8xI", 16, len(members)))
        for path, body in members.items():
            compressed = zlib.compress(body) if body else b""
            offset = 48 + len(payload) if body else 0
            directory += pack("<36xQQQII", offset, len(compressed), len(body), 0, 2 if body else 0)
            directory += pack("<I", len(path)) + path.encode() + bytes(5)
            payload += compressed
        start = 48 + len(payload)
        header = pack("<I4sIIIIQQQ", 0, b"G3V0", 0, 0, 1, 0, start, start, start + len(directory))
        (data / file).write_bytes(header + payload + directory + bytes(4))

    strings = [b"resident", b"eCVisualAnimation_PS", b"rig.fxa", b"Slot_Body", b"body.fxa",
               b"eCCollisionShape_PS", b"eCCollisionShape", b"ShapeType", b"gCNPC_PS", b"cloth.xshmat",
               b"gCInventory_PS", b"gCInventoryStack", b"Template", b"Amount", b"blade", b"gCItem_PS",
               b"eCVisualMeshDynamic_PS", b"ResourceFileName", b"blade.xcmsh", b"bCString",
               b"gCNavigation_PS", b"WorkingPoint", b"eCEntityProxy", b"visitor",
               b"bCPropertyID", b"bTValArray<class bCPropertyID>", b"WorkingPoints", b"Routine",
               b"RoutineNames", b"bTObjArray<class bCString>", b"day", b"night", b"SleepingPoint", b"RelaxingPoints"]

    def genome(body, names=strings):
        table = pack("<IBI", 0xDEADBEEF, 1, len(names))
        table += b"".join(pack("<H", len(s)) + s for s in names)
        return pack("<8sHI", b"GENOMFLE", 1, 14 + len(body)) + body + table

    marker = b"\x01\0\x01\x01\0\x01"

    def subclass(name, fields=b"", *props, version=0):
        body = pack("<HI", 30, len(props)) + b"".join(props) + pack("<H", 9 if name == 10 else version) + fields
        return marker + pack("<HBHHHI", name, 1, 0, 83, 83, len(body)) + body

    def field(key, kind, value):
        return pack("<HHHI", key, kind, 30, len(value)) + value

    creator, placed, item = bytes(range(20)), bytes(range(1, 21)), bytes(range(2, 22))
    day, night = (placed[:16] + pack("<I", counter) for counter in (7, 8))
    pair = pack("<BI", 1, 2)
    routine = field(27, 19, pack("<H", 31))
    sleep = field(32, 24, bytes(range(4, 24)))

    def components(template, alternate=False):
        main = pack("<4xHiBI", 2, 0, 0, int(not template))
        visual = main
        if not template:
            visual += pack("<H2xHiB", 3, 4, 2, alternate)
            if alternate:
                visual += pack("<2xHi", 2, 2)  # Rig-only file instead of an alternate mesh.
            visual += bytes(1)
        capsule = pack("<14f38x", 80, 20, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 60, 0)
        shape = subclass(6, capsule, pack("<HHHIHi", 7, 0, 30, 6, 1, 4))
        records = [(1, visual), (5, pack("<I", 1) + shape), (8, b"")]
        if not template:
            stack = subclass(11, b"", pack("<HHHIHB20s", 12, 0, 30, 23, 1, 1, item),
                             pack("<HHHIi", 13, 0, 30, 4, 2))
            records.append((10, pack("<HI", 1, 1) + stack + pack("<HI", 1, 0) + pack("<HB", 1, 0) * 5))
        else:
            records.append((20, b""))
        result = pack("<I", len(records))
        for name, fields in records:
            if name == 20:
                # Only night matches by name in the reversed list. The local
                # proxy and the day entry cannot supply a world start point.
                block = subclass(name, fields, sleep, field(21, 22, pack("<HB20s", 1, 1, item)), routine,
                                 field(28, 29, pair + pack("<HH", 31, 30)), field(26, 25, pair + night + placed))
            else:
                block = subclass(name, fields)
            result += pack("<HIH", 1, len(block), name) if template else bytes(2)
            result += block + pack("<I", 0xDEADC0DE)
        return result

    identity = pack("<16f", 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
    pose = pack("<16f", 0, 0, 2, 0, 0, 2, 0, 0, -2, 0, 0, 0, 5, 6, 7, 1)
    end = pack("<ii", -1, -1)
    ref = pack("<HH20s5xB12x", 62, 0, creator, 1) + identity * 2 + bytes(93) + components(True)
    template = genome(pack("<8sHHBII", b"GENOMETP", 62, 1, 0, 4 + len(ref) + len(end), 1) + ref + end)
    model = subclass(16, b"", pack("<HHHIH", 17, 19, 30, 2, 18))
    blade = pack("<HH20s5xB10xH", 62, 0, item, 1, 14) + identity * 2 + bytes(93)
    blade += pack("<I", 2)
    for kind, block in ((15, subclass(15)), (16, model)):
        blade += pack("<HIH", 1, len(block), kind) + block + pack("<I", 0xDEADC0DE)
    weapon = genome(pack("<8sHHBII", b"GENOMETP", 62, 1, 0, 4 + len(blade) + len(end), 1) + blade + end)
    archive("Templates.pak", {"NPC/resident.tple": template, "Items/weapon.tple": weapon})
    node = pack("<HI??HB20s84xH2x20s6xB12x", 83, 1, True, True, 35, 1, creator, 83, placed, 1)
    header = node + pose * 2 + pack("<24x6f75x", 0, 0, 0, 40, 120, 0)
    node = header + components(False) + end
    archive("Projects_compiled.pak", {"Valley.node": b"superseded"})
    archive("Projects_compiled.p00", {"valley.node": genome(node)})
    archive("Projects_compiled.p02", {"valley.node": b"after a generation gap"})

    def actor(mesh):
        bone = pack("<68xI4sI", 4, b"root", 0)
        chunks = b"FXA \x01\x01" + pack("<III", 0, len(bone), 3) + bone
        if mesh:
            triangle = pack("<6IB3xB3xII", 0, 3, 3, 3, 1, 0, 0, 0, 3, 3)
            for i, (x, y) in enumerate(((0, 0), (40, 0), (0, 120))):
                triangle += pack("<I6f", i, x, y, 0, 0, 0, 1)
            triangle += pack("<3I", 0, 1, 2)
            skin = bytes(4) + pack("<BH2xf", 1, 0, 1) * 3
            chunks += pack("<III", 3, len(triangle), 3) + triangle + pack("<III", 4, len(skin), 1) + skin
        bindings = pack("<I4xH", 1, 9) if mesh else bytes(4)
        return genome(pack("<H52x4sHI", 54, b"gena", 4, len(chunks)) + chunks + bindings + bytes(5))

    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True)})
    shader = b"eCResourceShaderMaterial_PS"
    material = marker + pack("<H", len(shader)) + shader + pack("<B2xHHI32x", 1, 81, 81, 32)
    archive("_compiledMaterial.pak", {"cloth.xshmat": material})

    def convert(name, error=False, extra=(), version="synthetic"):
        edition = ["--version", version] if version else []
        result = subprocess.run([sys.executable, "-I", "converters/gothic3", "Data", name, "--region", "Valley",
                                 "--template", "NPC/resident.tple", *edition, *extra], cwd=tmp_path,
                                capture_output=True, text=True)
        manifest = tmp_path / name / "manifest.json"
        if error:
            assert result.returncode and "Traceback" not in result.stderr and not manifest.exists()
            return result.stderr
        assert result.returncode == 0, result.stderr
        subprocess.run([sys.executable, "-I", sdk / "validate.py", manifest.parent], check=True)
        return json.loads(manifest.read_bytes())

    assert "Community Patch 1.75.14" in convert("wrong-edition", error=True, version=None)
    # Exercise the reference path without shipping game data or weakening the CLI.
    subprocess.run([sys.executable, "-I", "-c", """
import sys
from pathlib import Path
sys.path.insert(0, "converters/gothic3")
import catalog
from routines import named_destination, role_at

for species, hours, expected in ((0, (5.99, 6, 19.99, 20), "SWWR"),
                                 (5, (0, 6, 20), "SWR"), (9, (4, 5, 23), "SWS"),
                                 (10, (3, 4, 6), "WSW"), (13, (5, 6, 20), "WSW"),
                                 (99, (0, 12, 21), "WWW")):
    assert "".join(role_at(species, h)[0] for h in hours) == expected

owner = {"routine_targets": {"day": {"Working": "desk", "Sleeping": "bed"}, "night": {"Working": "gate"}},
         "routine_work_fallbacks": {"day": ["Relaxing"]}}
# A static point can resolve, disappear and resolve again on the same row.
available = {"desk"}
for _ in range(2):
    assert named_destination(owner, "day", "Sleeping", available) == "desk"
    available.add("bed")
    assert named_destination(owner, "day", "Sleeping", available) == "bed"
    available.remove("bed")
available.clear()
assert named_destination(owner, "day", "Working", available) is None
assert named_destination(owner, "day", "Sleeping", available) is None
assert named_destination(owner, "day", "Relaxing", {"desk"}) == "desk"
assert named_destination(owner, "day", "Relaxing", {"gate"}) is None
assert named_destination(owner, "night", "Relaxing", {"gate"}) is None

root = Path("reference")
root.mkdir()
archive = root / "Templates.pak"
archive.write_bytes(b"fixture")
catalog.REFERENCE_ARCHIVES = {"templates.pak": catalog.digest(archive)}
assert catalog.check_source(root, "1.75.14", False)
assert not catalog.check_source(root, "1.75.14", True)
for path in (root / "Extra.pak", root / "extra.tple", archive):
    path.write_bytes(b"fixturE")
    try:
        catalog.check_source(root, "1.75.14", False)
    except ValueError:
        path.unlink()
    else:
        raise AssertionError(path)
"""], cwd=tmp_path, check=True)
    first = convert("first")
    assert first["extensions"][0]["sourceVersion"] == "synthetic"
    assert first["extensions"][0]["reference"] is False
    assert first == convert("again")
    instance, = first["instances"]
    assert instance["id"] == "gothic3:" + placed.hex()
    assert instance["template"] == "gothic3_template:" + creator.hex()
    assert instance["transform"] == [0, 0, -2, 0, 0, 2, 0, 0, 2, 0, 0, 0, 5, 6, -7, 1]
    binding = json.loads((tmp_path / "first/resident.json").read_bytes())
    assert binding["instance"] == instance["id"] and binding["creator"] == creator.hex()
    assert binding["capsules"][0]["radius"] == 20
    body = binding["parts"][1]
    assert body["switch"] == 2 and body["weighted"] == ["root"] and body["influences"] == 3
    resources = {r["id"]: r for r in first["resources"]}
    assert resources[body["materials"][0]]["member"] == "cloth.xshmat"

    # CP also wraps shader resources in GENOMFLE with an indexed class name.
    wrapped = genome(marker + pack("<HB2xHHI32x", 0, 1, 83, 83, 32), [shader])
    archive("_compiledMaterial.pak", {"cloth.xshmat": wrapped})
    part = pack("<80xI4s", 4, b"root")
    keys = pack("<Icc2x8f", 2, b"L", b"P", 0, 0, 0, 0, 1, 0, 0, 1)
    motion = b"LMA \x01\x01\0" + pack("<III", 1, len(part), 3) + part + pack("<III", 2, len(keys), 1) + keys
    clip = genome(pack("<H30xI", 5, len(motion)) + motion)
    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True), "step.xmot": clip})
    archive("Quests.pak", {"job.quest": b"Name=job\nDeliveryEntities=blade\nDeliveryAmounts=1\n"
                                        b"DestinationEntity=resident\nType=0\nExperiencePoints=10\nLogTopic=task\nLogText=\n"})
    archive("Infos.pak", {"other.info": b"Quest=other\nPermanent=1\nPermanent=0\n",
                          "offer.info": b"Name=offer\nOwner=resident\nQuest=job\nConditionType=1\nInfoType=1\n"
                                       b"InfoScript_Commands=Say;Give\nInfoScript_Entities1=resident;resident\n"
                                       b"InfoScript_Entities2=player;player\nInfoScript_IDs1=;gold\n"
                                       b"InfoScript_IDs2=;1\nInfoScript_Texts=answer;\n"})
    archive("Strings.pak", {"StringTable.ini": "[LocAdmin_Languages]\nLanguages=English;Italian\n"
                                              "[LocAdmin_Strings]\nanswer=Hello;note;Ciao;\ntask=Delivery;;;\n".encode("utf-16")})
    args = ["--quest", "job", "--motion", "step.xmot"]
    linked = convert("linked", extra=args)
    story_path = tmp_path / "linked/story.json"
    story = json.loads(story_path.read_bytes())
    assert story["inventory"]["stacks"] == [dict(template=item.hex(), amount=2, item=None)]
    assert story["delivery"] == "gothic3_template:" + item.hex()
    assert story["motion"]["tracks"][0]["bone"] == "root"
    assert story["quest"]["infos"][0]["script"][1] == ["Give", "resident", "player", "gold", "1", ""]
    assert story["quest"]["texts"]["answer"] == ["Hello", "Ciao"]
    assert story["quest"]["text_extras"]["answer"] == ["note", ""]
    assert story["quest"]["texts"]["task"] == ["Delivery", ""]

    def entry(text):
        return pack("<H", len(text)) + text

    def resource(kind, version, body):
        return marker + entry(kind) + pack("<B2xHHI", 1, version, version, len(body)) + body

    mesh = pack("<HIHHIfI", 30, 0, 1, 30, 0, 1., 1) + pack("<H32x", 1) + entry(b"steel.xshmat") + bytes(4)
    event_clip = genome(pack("<H28xHHHI", 5, 1, 4, 3, len(motion)) + motion)
    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True), "step.xmot": event_clip})
    archive("_compiledMesh.pak", {"blade.xcmsh": resource(b"eCResourceMeshComplex_PS", 83, mesh)})
    texture = entry(b"steel.tga")
    image = entry(b"ImageFilePath") + entry(b"bCImageResourceString") + pack("<HI", 30, len(texture)) + texture
    archive("_compiledMaterial.pak", {"cloth.xshmat": material, "steel.xshmat": resource(shader, 81, bytes(20) + image)})
    archive("_compiledImage.pak", {"steel.ximg": b"synthetic", "empty.ini": b""})
    # The second routine is active. Both list IDs differ from its exact start
    # point only in the counter. Neither can replace the original ID.
    relax_points = pair + bytes(20) + pack("<16xI", 1)
    navigation = subclass(20, b"", field(21, 22, pack("<HB20s", 1, 1, placed)), routine,
                          field(28, 29, pair + pack("<HH", 30, 31)), field(26, 25, pair + day + night),
                          field(33, 25, relax_points), sleep)
    visitor_id = bytes(range(3, 23))
    visitor = pack("<HI??HB20s84xH2x20s6xB10xH", 83, 1, True, True, 35, 1, creator, 83, visitor_id, 1, 23)
    visitor += identity * 2 + bytes(123) + pack("<I", 2)
    visitor_names = strings + [b"Species", b"bTPropertyContainer<enum gESpecies>"]
    npc = subclass(8, b"", field(34, 35, pack("<HI", 1, 0)))
    for block in (npc, navigation):
        visitor += bytes(2) + block + pack("<I", 0xDEADC0DE)
    visitor += end
    visitor = genome(visitor, visitor_names)

    def legacy_table(body):
        table = pack("<HBI", 1, 1, len(strings)) + b"".join(map(entry, strings))
        return pack("<H", 56) + table + pack("<I", len(body)) + body

    def old_node(version, guid, name):
        prefix = pack("<??H?HH20s", False, False, 34, False, version, 1, guid)
        return (prefix + bytes(19 if version == 59 else 18) + name + identity * 2
                + bytes(113 if version == 42 else 117) + pack("<I", 0))

    parent, child, indexed, moving, loose, broken = (bytes([i]) * 20 for i in range(10, 16))
    root = old_node(42, parent, entry(b"tree"))
    leaf = old_node(56, child, entry(b"leaf"))
    inline = pack("<HI", 30, 2) + root + leaf + pack("<ii", 0, 1) + end
    static = old_node(59, indexed, pack("<H", 23))
    truncated = pack("<HI", 30, 1) + old_node(42, broken, entry(b"broken")) + end[:-1]
    strings.extend([b"eCEntityDynamicContext", b"Target"])
    target = subclass(8, b"", field(35, 22, pack("<HB20s", 1, 1, child)))
    shape = subclass(6, pack("<HHH24x", 18, 2, 1), field(7, 0, pack("<Hi", 1, 1)), version=39)
    collision = subclass(5, pack("<I", 1) + shape)
    dynamic = pack("<HH??HH20s18xH", 64, 1, False, False, 63, 1, moving, 23)
    dynamic += identity * 2 + pack("<123xI", 2)
    for kind, block in ((8, target), (5, collision)):
        dynamic += pack("<HIH", 1, len(block), kind) + block + pack("<I", 0xDEADC0DE)
    context = subclass(34, pack("<33xI", 1) + dynamic + end)
    unwrapped = pack("<HH??HH20s18x", 36, 1, False, False, 56, 1, loose) + entry(b"bird")
    unwrapped += identity * 2 + pack("<117xI", 0)
    layer = resource(b"eCEntityDynamicContext", 83, pack("<HIH33xI", 30, 0, 0, 1) + unwrapped + end)
    unfinished = pack("<8sHI8sH", b"GENOMFLE", 1, 0, b"GENOMEDL", 83)
    unfinished += marker + pack("<HB2xHHIHI", 0, 1, 83, 83, 0, 30, 2)
    unfinished += field(1, 2, bytes(24)) + field(3, 4, bytes(20)) + pack("<HBff", 83, 1, 1., 1.)
    worlds = {"valley.node": genome(node), "ridge.node": visitor,
              "inline.node": inline, "indexed.node": legacy_table(pack("<I", 1) + static + end),
              "moving.lrentdat": b"GENOMEDL" + legacy_table(context), "loose.lrentdat": layer,
              "empty.lrentdat": pack("<8sH", b"GENOMEDL", 56), "unfinished.lrentdat": unfinished,
              "broken.node": truncated}
    archive("Projects_compiled.p00", worlds)

    def catalog(*args, code=0):
        result = subprocess.run([sys.executable, "-I", "converters/gothic3", *args],
                                cwd=tmp_path, capture_output=True, text=True)
        assert result.returncode == code and "Traceback" not in result.stderr, result.stderr
        return result.stdout

    options = ["--version", "synthetic", "--language", "English"]
    catalog("audit", "Data", "wrong-audit", "--language", "English", code=1)
    assert not (tmp_path / "wrong-audit").exists()
    output = tmp_path / "audit"
    other_game = tmp_path / "gothic2"
    other_game.mkdir()
    (other_game / "steel.ximg").write_bytes(b"foreign")
    for name in ("audit", "repeat"):
        catalog("audit", "Data", name, *options, code=2)
    report = json.loads((output / "coverage.json").read_bytes())
    assert report["version"] == "synthetic" and report["reference"] is False
    assert report["status"] == "incomplete" and not (output / "manifest.json").exists()
    assert report["cross_world_links"] == 2
    fallback = dict(work_fallback=1)
    selection = dict(summary=dict(owners=1, two_valid_ids=1, unique_start_name=1, start_counter_mismatch=1),
                     start=dict(exact=1, unset=1, missing=1), named=dict(unset=3, counter_only=2, invalid=1),
                     human_orc=dict(Working=dict(exact=1), Relaxing=fallback, Sleeping=fallback),
                     hourly=[fallback] * 6 + [dict(exact=1)] * 14 + [fallback] * 4)
    assert report["routine_points"] == dict(
        selection=selection,
        placement=dict(exact=1, start_counter_mismatch=1, counter_mismatch=1, also_in_template=1, absent=1),
        template=dict(exact=1, counter_mismatch=1, absent=1), distinct_missing_ids=4, top_three_occurrences=5,
        npc_templates=dict(owners=dict(direct=1), resolved=dict(missing_point=1),
                           unresolved=dict(same=2, counter_mismatch=1, missing_point=1),
                           top_three=dict(same=2, missing_point=1)))
    assert report["unresolved_by_relation"]["gCNavigation_PS.WorkingPoints[1]"] == 1
    assert report["fingerprint"] == json.loads((tmp_path / "repeat/coverage.json").read_bytes())["fingerprint"]
    # Missing Info identity and a truncated parent list must survive as losses.
    counts = report["categories"]
    assert counts["support"] == dict(found=2, written=2, reread=2)
    assert counts["info"] == dict(found=2, written=1, reread=1)
    assert counts["placement"] == dict(found=8, written=7, reread=7)
    assert counts["routine_target"] == dict(found=2, written=2, reread=2)
    assert counts["routine_work_fallback"] == dict(found=4, written=4, reread=4)
    for category, count in (("region.header_only", 1), ("region.unfinished", 1), ("template", 2),
                            ("motion", 1), ("event", 1), ("quest", 1), ("text", 2)):
        assert counts[category] == dict(found=count, written=count, reread=count)
    catalog("audit", "Data", "audit", *options, code=1)
    catalog("audit", "Data", "gothic2", *options, code=1)
    assert (other_game / "steel.ximg").read_bytes() == b"foreign"

    # A duplicate target of the template-local proxy cannot create a world point.
    archive("Templates.p00", {"Items/duplicate.tple": weapon})
    catalog("audit", "Data", "local-proxy", *options, code=2)
    proxy = json.loads((tmp_path / "local-proxy/coverage.json").read_bytes())
    assert proxy["routine_points"] == report["routine_points"]
    archive("Templates.p00", {"NPC/duplicate.tple": template})
    catalog("audit", "Data", "ambiguous", *options, code=2)
    duplicate = json.loads((tmp_path / "ambiguous/coverage.json").read_bytes())["routine_points"]["npc_templates"]
    assert duplicate["owners"] == dict(duplicate=1)
    assert duplicate["unresolved"] == dict(unavailable=4)
    archive("Templates.p00", {})

    # Day has work but an ambiguous rest point. Night cannot borrow daytime work.
    collision = pack("<HI", 30, 1) + old_node(42, placed[:16] + bytes(4), entry(b"other")) + end
    alternate = visitor.replace(day, child).replace(relax_points, pair + day + parent)
    archive("Projects_compiled.p00", {**worlds, "ridge.node": alternate, "z-later.node": collision})
    conflicted = json.loads(catalog("audit", "Data", "shared-core", *options, code=2))
    assert conflicted["categories"]["routine_target"]["reread"] == 2
    assert conflicted["categories"]["routine_work_fallback"]["reread"] == 1
    with closing(sqlite3.connect(tmp_path / "shared-core/evidence/catalog.sqlite")) as db:
        fields, = db.execute("SELECT fields FROM records WHERE category='placement' AND key=?",
                             (visitor_id.hex(),)).fetchone()
        fields = json.loads(fields)
        assert fields["routine_targets"] == {"day": {"Working": child.hex()}, "night": {"Relaxing": parent.hex()}}
        assert fields["routine_work_fallbacks"] == {"day": ["Sleeping"]}
    archive("Projects_compiled.p00", worlds)

    archive("_compiledImage.pak", {"other.ximg": b"unrelated"})
    catalog("audit", "Data", "missing-image", *options, code=2)
    hidden = data.rename(tmp_path / "hidden")
    assert json.loads(catalog("verify", "audit")) == report
    with closing(sqlite3.connect(output / "evidence/catalog.sqlite")) as db:
        rows = {key: (source, json.loads(fields)) for key, source, fields in db.execute(
            "SELECT key,source,fields FROM records WHERE category='placement'")}
        assert broken.hex() not in rows
        visitor_fields = rows[visitor_id.hex()][1]
        assert visitor_fields["routine_targets"] == {
            "day": {"Working": placed.hex()}, "night": {"Working": placed.hex()}}
        assert visitor_fields["routine_work_fallbacks"] == {
            "day": ["Relaxing", "Sleeping"], "night": ["Relaxing", "Sleeping"]}
        assert ["gCNavigation_PS.WorkingPoints[0]", "placement", day.hex()] in visitor_fields["references"]
        assert ["gCNavigation_PS.WorkingPoints[1]", "placement", night.hex()] in visitor_fields["references"]
        losses = dict(db.execute("SELECT source,missing FROM losses"))
        assert losses["broken.node"] == 1 and losses["unfinished.lrentdat"] == 0
        assert "empty.lrentdat" not in losses
        assert rows[child.hex()][1]["parent"] == parent.hex()
        assert rows[moving.hex()][1]["shapes"] == [dict(type=1, file="blade.xcmsh", index=2)]
        for guid, expected in ((parent, root), (child, leaf), (indexed, static), (moving, dynamic), (loose, unwrapped)):
            source, fields = rows[guid.hex()]
            start, stop = fields["span"]
            assert worlds[source][start:stop] == expected
    catalog("select", "missing-image", "item", "blade", code=1)
    for kind, name, expected in (("item", "blade", {"template", "mesh", "material", "texture"}),
                                 ("animation", "step.xmot", {"motion", "actor"}),
                                 ("quest", "job", {"quest", "info", "text", "placement"})):
        selection = json.loads(catalog("select", "audit", kind, name))
        assert selection == json.loads(catalog("select", "repeat", kind, name))
        assert expected <= {r["category"] for r in selection["records"]}
        assert set(selection["payloads"]) == {r["source"] for r in selection["records"]}
        if kind == "quest":
            assert ["info", "offer", "quest", "quest", "job"] in selection["links"]
        if kind == "item":
            assert {r["source"] for r in selection["records"]} == {
                "items/weapon.tple", "blade.xcmsh", "steel.xshmat", "steel.ximg"}
    evidence = output / "evidence"
    files = json.loads((evidence / "manifest.json").read_bytes())["resources"]
    (evidence / files[0]["path"]).write_bytes(b"damaged")
    catalog("verify", "audit", code=1)
    hidden.rename(data)

    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True),
                                       "step.xmot": clip.replace(b"root", b"lost")})
    assert "motion bone" in convert("broken-motion", error=True, extra=args)

    # A consistent digest does not guarantee that the dependency still exists.
    def reject(path, changed, expected):
        original = path.read_bytes()
        path.write_text(json.dumps(changed), encoding="utf-8")
        resource = next(r for r in linked["resources"] if r["path"] == path.name)
        resource["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
        (path.parent / "manifest.json").write_text(json.dumps(linked), encoding="utf-8")
        check = subprocess.run([sys.executable, "-I", "converters/gothic3", "check-story", "linked"],
                               cwd=tmp_path, capture_output=True, text=True)
        assert check.returncode and expected in check.stderr and "Traceback" not in check.stderr
        path.write_bytes(original)
        resource["sha256"] = hashlib.sha256(original).hexdigest()

    resident_path = story_path.with_name("resident.json")
    altered = json.loads(resident_path.read_bytes())
    altered["parts"].pop()
    reject(resident_path, altered, "Resident binding")
    story["quest"]["fields"]["destinationentity"] = "stranger"
    reject(story_path, story, "expected delivery")
    story["quest"]["fields"]["destinationentity"] = "resident"
    del story["quest"]["texts"]["answer"]
    reject(story_path, story, "answer")

    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True).replace(b"root", b"lost")})
    assert "bone" in convert("broken-rig", error=True)
    archive("_compiledAnimation.pak", {"rig.xact": actor(False), "body.xact": actor(True)})

    archive("_compiledMaterial.pak", {"other.xshmat": material})
    assert "cloth.xshmat" in convert("missing", error=True)
    archive("_compiledMaterial.pak", {"cloth.xshmat": material})
    archive("Projects_compiled.p00", {"valley.node": genome(header + components(False, alternate=True) + end)})
    assert "skinned mesh" in convert("empty-alternate", error=True)
    archive("Projects_compiled.p00", {"valley.node": genome(pack("<H", 999) + node[2:])})
    assert "999" in convert("unknown", error=True)
    archive("Projects_compiled.p00", {"valley.node": genome(node)[:-1]})
    assert "truncated" in convert("short", error=True).lower()


def test_gothic2_package(tmp_path):
    import hashlib
    import runpy

    module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic2/package.py"))
    root = tmp_path / "output"
    base = root / "base"
    files = []

    def store(name, data):
        path = base / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data), encoding="utf-8")
        files.append(dict(path=name, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))

    store("programs/programs.json", dict(programs={}, sources=[]))
    store("outputunits/outputunits.json", dict(records={}, sources=[]))
    store("content/audio/audio.json", dict(sounds={}))
    store("content/textures/test file.json", {})
    store("data/quests.json", dict(quests=[]))
    store("storygraph/story.json", dict(nodes=[]))
    rotation = [[0, 0, 1], [0, 1, 0], [-1, 0, 0]]
    store("content/worlds/DEMO/scene.json", dict(source=dict(world="DEMO.ZEN"), placements=[
        dict(key="DEMO.ZEN/test/17", parent=0xffffffff, position=[2, 0, 7], rotation=rotation),
        dict(key="DEMO.ZEN/test/41", parent=0, position=[2, 0, 5], rotation=rotation),
    ]))
    (base / "base.json").write_text("{}")
    (base / "base-files.json").write_text(json.dumps(dict(files=files)))
    (root / "videos").mkdir()
    (root / "videos/videos.json").write_text('{"videos":[]}')
    report = module["write_package"](root, "gothic2-notr-pl", 0)
    runpy.run_path(str(CONTENT / "validate.py"))["validate"](root)
    manifest = json.loads((root / "manifest.json").read_bytes())
    assert report["resources"] == len(manifest["resources"])
    parent, child = manifest["instances"]
    assert child["parent"] == parent["id"] == "gothic2:demo.zen/test/17"
    assert parent["transform"][12:15] == [-2, 0, 7]
    assert child["transform"][12:15] == [-2, 0, 0]


def check_providers(binary, root):
    """Run directly with a built content-convert. Only the importers are synthetic."""
    from concurrent.futures import ThreadPoolExecutor
    import os

    tools = root / "Утилиты SDK"
    tools.mkdir()
    converter = shutil.copy(binary, tools / "content-convert")
    shutil.copy(binary.with_name("content-validate.py"), tools)
    cache = root / "Кэш"
    env = {k: v for k, v in os.environ.items() if not k.startswith("JIVAT_")}
    env["JIVAT_BASE_CACHE"] = str(cache)

    def resolve(source, *options, command="resolve", error=None):
        result = subprocess.run(
            [converter, command, source, *options], cwd=root, env=env,
            capture_output=True, encoding="utf-8", timeout=30,
        )
        if error is not None:
            assert result.returncode == 1 and not result.stdout, result
            assert error in result.stderr, result.stderr
            return
        assert result.returncode == 0, result.stderr
        path = Path(result.stdout.rstrip("\n"))
        assert path.is_absolute() and result.stdout == f"{path}\n", result.stdout
        return path

    first = root / "Старый лагерь & башня"
    (first / "System").mkdir(parents=True)
    (first / "System/Gothic.exe").touch()
    third = root / "Trelis"
    third.mkdir()
    (third / "Gothic3.exe").touch()
    author = shutil.copytree(CONTENT / "example", root / "Author")
    (author / "card.txt").rename(author / "report.json")
    manifest = author / "manifest.json"
    manifest.write_text(manifest.read_text().replace("card.txt", "report.json"))
    assert resolve(author) == author
    resolve(first, error="gothic1-import")

    for game in ("gothic1", "gothic3"):
        importer = tools / (game + "-import")
        importer.write_text("""#!/usr/bin/env python3
import hashlib, json, os, signal, sys
from pathlib import Path

program, kind, source, stage = sys.argv
assert kind == "package" and Path(source).is_dir()
out = Path(stage)
assert out.is_dir() and not any(out.iterdir())
mode = os.environ.get("TEST_RESULT", "complete")
game = Path(program).name.split("-")[0]
report = json.dumps(dict(schema=1, game=game, kind=kind, status="complete")).encode()
(out / "report.json").write_bytes(report)
print("preparing", file=sys.stderr)
if mode == "interrupt":
    os.kill(os.getpid(), signal.SIGTERM)
if mode == "fail":
    sys.exit(9)
digest = hashlib.sha256(report).hexdigest() if mode != "corrupt" else "0" * 64
resource = dict(id="sample:report", path="report.json", codec="application/json", sha256=digest)
manifest = dict(schema=1, coordinates="right-handed-y-up-cm", locales=[], resources=[resource],
                templates=[], instances=[], extensions=[])
(out / "manifest.json").write_text(json.dumps(manifest))
print(json.dumps(dict(schema=1, game=game, kind=kind, status="diagnostic")) if mode == "diagnostic"
      else report.decode())
""", encoding="utf-8")
        importer.chmod(0o755)

    with ThreadPoolExecutor(max_workers=2) as workers:
        package, other = workers.map(resolve, [first, first])
    assert package == other == resolve(first, command="resolve-base")
    assert package.parent == cache / "packages/gothic1"
    assert resolve(third).parent == cache / "packages/gothic3"
    (first / "Gothic3.exe").touch()
    resolve(first, error="ambiguous")
    assert resolve(first, "--game", "gothic1") == package
    resolve(first, "--game", "gothic1", command="resolve-videos", error="Gothic II")

    for mode, error in (("interrupt", "interrupted"), ("fail", "code 9"),
                        ("diagnostic", "diagnostic"), ("corrupt", "manifest.json")):
        env["TEST_RESULT"] = mode
        resolve(first, "--game", "gothic1", error=error)
        assert list(package.parent.iterdir()) == [package]
        assert resolve(package) == package  # validates without running a provider
    resolve(package, "--game", "gothic3", error="incompatible")


if __name__ == "__main__":
    from tempfile import TemporaryDirectory

    with TemporaryDirectory() as directory:
        check_providers(Path(sys.argv[1]).resolve(), Path(directory).resolve())


def test_gothic1_package(tmp_path, monkeypatch):
    import hashlib
    import runpy

    module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic1/package.py"))
    publish, read, encode = module["publish"], module["read"], module["encode"]
    point = dict(name="gate", position=[2, 3, 4], direction=[-1, 0, 0], free_point=False)
    network = dict(points=[point, dict(point, name="camp")], edges=[[0, 1]])
    (tmp_path / "waynet.json").write_bytes(encode(dict(waynet=network)))
    payload = module["project"](tmp_path, {
        "world:MEADOW.ZEN": dict(source="MEADOW.ZEN", kind="world", path="world.json")})
    world, = json.loads(payload)["worlds"]
    assert world["id"] == "gothic1:meadow"
    assert world["waypoints"][0] == dict(name="GATE", pos=[-2, 3, 4], dir=[1, 0, 0],
                                         free_point=False, links=["CAMP"])
    monkeypatch.setitem(publish.__globals__, "WORLD_HASH", hashlib.sha256(payload).hexdigest())
    dest = tmp_path / "game"

    def fail_replace(self, target):
        raise OSError("interrupted publication")

    with monkeypatch.context() as patch:
        patch.setattr(Path, "replace", fail_replace)
        with pytest.raises(OSError, match="interrupted"):
            publish(dest, payload)
    root = publish(dest, payload)
    current = dest / "current"
    assert len(root.name) == 32 and current.read_bytes() == root.name.encode("ascii")
    read(root)

    with pytest.raises(ValueError):
        publish(dest, b"ZenGin Archive")
    assert current.read_bytes() == root.name.encode("ascii")
    read(root)

    for name, field, value in (("mod.json", "id", "foreign"), ("manifest.json", "schema", 999)):
        path = root / name
        original = path.read_bytes()
        path.write_bytes(encode({**json.loads(original), field: value}))
        with pytest.raises(ValueError):
            read(root)
        path.write_bytes(original)

    worlds = root / "worlds.json"
    worlds.write_bytes(b"ZenGin Archive")
    with pytest.raises(ValueError):
        read(root)
    worlds.write_bytes(payload)
    read(root)
    (root / "extra.dat").write_bytes(b"extra")
    with pytest.raises(ValueError):
        read(root)


def test_gothic1_offline_audit(tmp_path, monkeypatch):
    import hashlib
    import runpy
    import struct

    monkeypatch.setattr(sys, "path", sys.path.copy())
    audit_module = runpy.run_path(str(CONTENT.parents[1] / "converters/gothic1/full.py"))
    select = audit_module["select"]

    def row(kind, key, *links, path="", **data):
        return dict(kind=kind, source="fixture", key=key, links=links, path=path, data=data)

    entries = [
        row("world", "world:CAMP.ZEN"),
        row("waypoint", "waypoint:CAMP.ZEN/GATE"),
        row("rule", "script:STARTUP_CAMP", "script:HELPER", "waypoint:CAMP.ZEN/GATE",
            events=[dict(call="HELPER"), dict(call="WLD_INSERTNPC", routinePoint="waypoint:CAMP.ZEN/GATE")]),
        row("rule", "script:HELPER", "script:STARTUP_CAMP", events=[dict(call="STARTUP_CAMP")]),
        row("rule", "script:STARTUP_TEST"), row("routine", "script:RTN_WALK"),
        row("item", "coat", "parent", "weight", prototype="parent"),
        row("script", "parent", "shape", events=[dict(visualField="VISUAL", resource="shape")]),
        row("item", "hat", "parent", "cap", prototype="parent",
            events=[dict(visualField="VISUAL", resource="cap")]),
        row("mesh", "cap"), row("mesh", "shape", "fabric"),
        row("zen", "zen:LENSFLARE.ZEN", presets=[{"name": "spark"}]),
        row("placement", "lamp", "zen:LENSFLARE.ZEN", lensFlare="Spark", lensFlareIndex=0),
        row("ou", "ou:test"), row("outputLocation", "site", "ou:test", script="test.d", line=3, offset=24),
        row("material", "fabric", "wool", fallbackTexture="wool"), row("texture", "wool", path="absent"),
        row("constant", "weight"), row("animation", "walk", "rig", "step"), row("model", "rig"),
        row("animationEvent", "step", "walk"),
        row("quest", "delivery", "offer"), row("dialogue", "offer", "giver", "effect"),
        row("npc", "giver", "unrelated"), row("rule", "effect", "line", "coat", "prior"),
        row("quest", "prior", "unrelated"),
        row("ou", "line", "voice"), row("speech", "voice"), row("quest", "unrelated"),
        row("animation", "orphan", "unknown"), row("model", "bad", binary="missing.bin"),
        dict(kind="category", source="video", reason="no input"),
    ]
    catalog = tmp_path / "catalog.jsonl"
    catalog.write_text("".join(json.dumps(r) + "\n" for r in entries))
    rows, report = audit_module["audit"](tmp_path, {})
    assert report["counts"]["video"] == dict(found=0, written=0, reread=0)
    assert report["counts"]["model"] == dict(found=2, written=2, reread=1)
    assert {e["source"] for e in report["losses"]} == {"wool", "orphan", "bad", "video"}

    # A missing catalog entry is invisible to the catalog's own counts.
    data = tmp_path / "Data"
    data.mkdir()
    archive = data / "tiny.vdf"
    archive.write_bytes(bytes(272) + struct.pack("<6I", 1, 1, 0, 0, 296, 0)
                        + struct.pack("<64s4I", b"RED-C.TEX ", 296, 0, 0, 0))
    work = tmp_path / "_work"
    work.mkdir()
    (work / "red.tga").touch()
    sources = {"archive": dict(kind="archive", source="tiny.vdf", path="",
                               data=dict(sha256=hashlib.sha256(archive.read_bytes()).hexdigest()))}
    names = audit_module["source_names"](tmp_path, sources)
    assert names == {"RED.TGA", "RED-C.TEX"}
    compare = audit_module["check_sources"]
    with pytest.raises(ValueError, match="source mismatch"):
        compare(tmp_path, names, sources, [])
    sources["red"] = dict(row("texture", "red"), source="red-c.tex")
    sources["caller"] = row("rule", "caller")
    loss = dict(kind="script_binding", source="caller", reason="missing resource: BLUE.TGA")
    assert compare(tmp_path, names, sources, [loss]) == dict(selected={"texture": 1}, absent={"script_binding": 1})
    with pytest.raises(ValueError, match="check binding"):
        compare(tmp_path, {"RED-C.TEX"}, sources, [dict(loss, reason="missing resource: RED.TGA")])
    with pytest.raises(ValueError, match="unverified loss"):
        compare(tmp_path, names, sources, [report["losses"][0]])

    location = b"FILE   { a }\nSYMBOL { b }\nLINE   { 1 }\nFILEPOS{ 2 }\n\n"
    (work / "OUINFO.INF").write_bytes(location * 2)
    with pytest.raises(ValueError, match="location offsets"):
        audit_module["source_names"](tmp_path, sources)
    for offset in (0, len(location)):
        key = f"location:{offset}"
        sources[key] = row("outputLocation", key)
    assert "OUINFO.INF" in audit_module["source_names"](tmp_path, sources)

    (tmp_path / "scene.json").write_text(json.dumps(dict(placements=[])))
    network = dict(points=[dict(name="A"), dict(name="A")], edges=[[0, 1]])
    (tmp_path / "waynet.json").write_text(json.dumps(dict(waynet=network)))
    start, end = "waypoint:TEST.ZEN/A", "waypoint:TEST.ZEN/1/A"
    route = "route:TEST.ZEN/0"
    graph = {start: row("waypoint", start), end: row("waypoint", end),
             route: dict(row("route", route), links=[start, end]),
             "level": dict(row("world", "level", path="world.json"), source="TEST.ZEN")}
    audit_module["check_indexes"](tmp_path, graph)
    graph[route]["links"].reverse()
    with pytest.raises(ValueError, match="route endpoints"):
        audit_module["check_indexes"](tmp_path, graph)

    missing = [dict(kind="script_binding", source="script:" + source, reason="unresolved waypoint: POST")
               for source in ("HELPER", "STARTUP_TEST", "RTN_WALK", "ABSENT")]
    missing.extend([dict(kind="script_binding", source="script:HELPER", reason="missing resource: BELL.WAV")] * 2)
    missing.append(dict(kind="script_binding", source="script:SPARK", reason="missing particle effect: STAR.TGA"))
    assert audit_module["binding_summary"](rows, missing) == {
        "particleEffect": dict(requests=1, distinct=1),
        ".WAV": dict(requests=2, distinct=1),
        "unknownSource": dict(requests=1, distinct=1),
        "routine": dict(requests=1, distinct=1, byAssignment={"noDirectOwner": dict(requests=1, distinct=1)}),
        "worldStartup": dict(requests=1, distinct=1),
        "outsideStartupGraph": dict(requests=1, distinct=1),
    }

    rows["script:RTN_WALK"]["data"]["index"] = 42
    rows["script:WORKER"] = row("npc", "script:WORKER", "script:RTN_WALK", events=[
        dict(target="C_NPC.DAILY_ROUTINE", when="1", value="42")])
    helper = rows["script:HELPER"]
    helper["links"] = [*helper["links"], "script:WORKER"]
    helper["data"]["events"].append(dict(call="WLD_INSERTNPC", args=["worker", '"POST"']))

    def assignments():
        return audit_module["binding_summary"](rows, missing)["routine"]["byAssignment"]

    assert assignments() == {"startupNpc": dict(requests=1, distinct=1)}
    helper["data"]["events"].pop()
    assert assignments() == {"otherNpc": dict(requests=1, distinct=1)}
    rows["script:WORKER"]["source"] = "other program"
    assert assignments() == {"noDirectOwner": dict(requests=1, distinct=1)}

    # A dialogue condition is not its response. A choice can call a shared helper.
    actor = row("npc", "script:MINER", events=[dict(target="C_NPC.ID", when="1", value="7")])
    switch = row("rule", "script:MOVE", actor["key"], "script:B_EXCHANGEROUTINE", events=[
        dict(call="B_EXCHANGEROUTINE", args=["MINER", '"off"'])])
    handler = row("rule", "script:ANSWER", index=9, events=[])
    for record in [actor, switch, handler, row("routine", "script:RTN_OFF_7"),
                   row("rule", "script:B_EXCHANGEROUTINE", events=[
                       dict(call="NPC_EXCHANGEROUTINE", args=["HLP_GETNPC($0)", "$1"])]),
                   row("dialogue", "script:ASK", switch["key"], handler["key"], events=[
                       dict(target="C_INFO.INFORMATION", value="9")])]:
        rows[record["key"]] = record
    failed = dict(kind="script_binding", source="script:RTN_OFF_7", reason="unresolved waypoint: POST")

    def exchange_counts():
        return audit_module["binding_summary"](rows, [failed, failed])["routine"].get("byExchange")

    assert exchange_counts() == {"other": dict(requests=2, distinct=1)}
    handler["data"]["events"].append(dict(call="INFO_ADDCHOICE", choice=switch["key"]))
    assert exchange_counts() == {"dialogue": dict(requests=2, distinct=1)}
    actor["data"]["events"][0]["when"] = "conditional"
    assert exchange_counts() is None

    # Callback ownership uses symbol indices. Routine suffixes use the actor ID.
    actor["data"].update(index=71, events=[dict(target="C_NPC.ID", when="1", value="7")])
    info = rows["script:ASK"]
    info["links"] = [*info["links"], actor["key"]]
    info["data"]["events"] = [dict(target="C_INFO.NPC", value="71", when="1"),
                              dict(target="C_INFO.INFORMATION", value="9", when="1")]
    handler["links"] = [*handler["links"], info["key"]]
    choice = handler["data"]["events"][0]
    choice["args"] = ["ask", '"Leave"', "MOVE"]
    change = dict(call="NPC_EXCHANGEROUTINE", args=["self", '"Off"'])
    switch["data"]["events"] = [change]
    handler["data"]["events"].append(change)
    assert exchange_counts() == {"dialogue": dict(requests=2, distinct=1)}
    assert audit_module["binding_summary"](rows, [])["speakerExchanges"] == dict(calls=2, actors=1, routines=1)
    handler["data"]["events"].insert(1, dict(target="self", value="other"))
    assert exchange_counts() == {"dialogue": dict(requests=2, distinct=1)}
    rival = row("npc", "script:RIVAL", index=72)
    rows[rival["key"]] = rival
    rows["script:SECOND"] = row("dialogue", "script:SECOND", rival["key"], events=[
        dict(target="C_INFO.NPC", value="72", when="1")])
    handler["links"].append("script:SECOND")
    handler["data"]["events"].append(dict(choice, args=["SECOND", '"Stay"', "MOVE"]))
    assert exchange_counts() is None
    handler["data"]["events"].pop()
    choice["args"][0] = "unknown"
    assert exchange_counts() is None

    # Different speakers enter different branches of the same script.
    stage = "script:PHASE"
    rows[stage] = row("variable", stage)
    shared = row("rule", "script:SHARED", stage, events=[
        dict(change, when="PHASE == 1"), dict(change, when="(PHASE != 1) && (PHASE == 2)")])
    rows[shared["key"]] = shared
    for n, callback in enumerate((handler, switch), 1):
        callback["links"] = [stage, shared["key"]]
        callback["data"]["events"] = [dict(target="PHASE", when="1", value=str(n)),
                                      dict(call="AI_STOPPROCESSINFOS"), dict(call="SHARED", args=[])]
    speakers = {handler["key"]: actor["key"], switch["key"]: rival["key"]}
    resolve = audit_module["stage_speaker"]
    first, second = shared["data"]["events"]
    assert resolve(rows, speakers, shared, first) == actor["key"]
    assert resolve(rows, speakers, shared, second) == rival["key"]
    rival["data"]["events"] = [dict(target="C_NPC.ID", when="1", value="8")]
    rows["script:RTN_OFF_8"] = row("routine", "script:RTN_OFF_8")
    handler["links"].append("script:SECOND")
    handler["data"]["events"].append(dict(choice, args=["SECOND", '"Leave"', "MOVE"]))
    shared["links"] = [stage, actor["key"]]
    first["pc"], second["pc"] = 11, 12
    repeat = dict(first, pc=13, args=["HLP_GETNPC(MINER)", '"Off"'])
    shared["data"]["events"].append(repeat)
    summary = audit_module["binding_summary"](rows, [])
    stages = summary["speakerExchanges"]["stages"]
    assert stages[0]["assignments"] == [
        dict(pc=pc, actor=actor["key"], routine="script:RTN_OFF_7") for pc in (11, 13)]
    assert stages[1]["assignments"] == [dict(pc=12, actor=rival["key"], routine="script:RTN_OFF_8")]
    # Only the second speaker's repeated lookup should restore the first actor.
    shared["links"] = [stage, rival["key"]]
    lookup = dict(pc=13, when=second["when"], call="HLP_GETNPC", args=["RIVAL"])
    store = dict(pc=14, when=second["when"], target="local SHARED.N", value="HLP_GETNPC(RIVAL)")
    reset = dict(second, pc=15, args=[store["value"], '"Off"'])
    events = shared["data"]["events"] = [first, second, lookup, store, reset]
    calls = [[11, actor["key"], "script:RTN_OFF_7"], [12, rival["key"], "script:RTN_OFF_8"],
             [15, rival["key"], "script:RTN_OFF_8"]]
    for key in (shared["key"], actor["key"], rival["key"], "script:RTN_OFF_7", "script:RTN_OFF_8"):
        rows[key]["path"] = "program"
    digest = hashlib.sha256(json.dumps([shared["key"], events, calls], sort_keys=True).encode()).hexdigest()
    monkeypatch.setitem(audit_module["EXCHANGE_EDITS"], digest, 15)
    correct = audit_module["correct_exchanges"]
    assert correct(rows, {}) == []
    lookup["when"] = "1"
    assert correct(rows, {"program"}) == []
    lookup["when"] = second["when"]
    assert correct(rows, {"program"}) == [
        dict(script=shared["key"], pc=15, requested=rival["key"], destination=actor["key"],
             routine="script:RTN_OFF_7", siteHash=digest)]
    assert lookup["args"] == ["MINER"]
    assert store["value"] == reset["args"][0] == "HLP_GETNPC(MINER)"
    assert reset["requestedActor"] == rival["key"] and second["args"][0] == "self"
    assert rows["script:RTN_OFF_7"] in select(rows, shared["key"])
    assert correct(rows, {"program"}) == []
    switch["data"]["events"][0]["value"] = "1"
    assert resolve(rows, speakers, shared, first) is None
    switch["data"]["events"][0]["when"] = "conditional"
    assert resolve(rows, speakers, shared, first) is None

    opening = dict(lines=[])
    story = dict(librarySha256="library", quest=dict(state="STATE", opening=opening, choices=[],
                                                      success=dict(lines=[]), failure=dict(lines=[])))
    events, blocks = [], {}
    records = {"script:STATE": row("quest", "script:STATE", "repay")}
    guards = ["1", "NPC_HASITEMS(other, ITMINUGGET) >= 100", "NPC_HASITEMS(other, ITMINUGGET) < 100"]
    for index in [*range(16), 1833, 1831, 1832]:
        name = f"TEST_{index}"
        line = dict(name=name, text="test", audio=name + ".WAV", block=index)
        voice = "sound:" + line["audio"]
        records[voice] = row("speech", voice)
        records["ou:" + name] = row("ou", "ou:" + name, voice, library="library", **line)
        if index < 16:
            opening["lines"].append(line)
        else:
            blocks[index] = dict(name=name, block=dict(message=dict(text="test", name=line["audio"])))
            pair = ["self", "other"] if events else ["other", "self"]
            events.append(dict(call="AI_OUTPUT", when=guards[len(events)], args=[*pair, f'"{name}"']))
    events.insert(2, dict(target="STATE", when=guards[1], value="LOG_OBSOLETE"))
    records["repay"] = row("rule", "repay", *("ou:TEST_" + str(i) for i in blocks), index=11579, events=events)
    verify = audit_module["check_quest_outputs"]
    verify(records, story, blocks)
    events[-1]["when"] = guards[1]
    with pytest.raises(ValueError, match="repayment outputs"):
        verify(records, story, blocks)
    events[-1]["when"] = guards[2]
    records["ou:TEST_1831"]["links"] = ["sound:TEST_1832.WAV"]
    with pytest.raises(ValueError, match="quest output differs"):
        verify(records, story, blocks)

    trace = dict.fromkeys(("failure", "broken", "progress", "firstRead", "repeatRead"), [])
    trace.update(unlock=[dict(symbol="BELL", file="BELL.WAV")],
                 placements=[dict(placement="yard", sound="WIND")])
    audio = [dict(kind="script_binding", source="script:SFX.DAT/" + name,
                  reason="missing resource: " + name + ".WAV") for name in ("BELL", "WIND", "RAIN", "WIND_A1", "WIND_A2", "WIND_A4")]
    voice = "script:SVM_7"
    rows[voice] = row("script", voice, **{"class": "C_SVM"}, events=[
        dict(target="C_SVM.HELLO", when="1", value='"Greeting"')])
    rows["ou:GREETING"] = row("ou", "ou:GREETING", "sound:WELCOME.WAV")
    rows["sound:WELCOME.WAV"] = row("speech", "sound:WELCOME.WAV")
    rows["script:GUARD"] = row("npc", "script:GUARD", events=[
        dict(target="C_NPC.VOICE", value="7"),
        dict(call="B_SAY", args=["self", "other", '"$Bye"'], pc=12)])
    audio.append(dict(kind="script_binding", source="script:SFX.DAT/SVM_7_BYE",
                      reason="missing resource: SVM_7_BYE.WAV"))
    result = audit_module["resource_usage"](tmp_path, rows, audio, trace)
    table = result["voiceTables"][voice]
    assert table["linkedToSound"] == 1 and table["npcs"] == ["script:GUARD"]
    assert table["candidates"]["SVM_7_BYE.WAV"] == dict(
        field=False, output=False, literalSites=[dict(script="script:GUARD", pc=12, token="$Bye")])
    usage = result["files"]
    assert not usage["SVM_7_BYE.WAV"]["calls"] and not usage["SVM_7_BYE.WAV"]["references"]
    assert usage["BELL.WAV"]["calls"] == [dict(case="unlock", source="script:SFX.DAT/BELL")]
    assert not usage["WIND.WAV"]["calls"] and usage["WIND.WAV"]["references"] == trace["placements"]
    assert usage["WIND_A1.WAV"]["references"] == [dict(trace["placements"][0], variantOf="script:SFX.DAT/WIND")]
    assert usage["WIND_A2.WAV"]["references"] == usage["WIND_A1.WAV"]["references"]
    assert not usage["WIND_A4.WAV"]["references"]
    assert not usage["RAIN.WAV"]["calls"] and not usage["RAIN.WAV"]["references"]
    with pytest.raises(ValueError, match="unaccounted sound"):
        audit_module["resource_usage"](tmp_path, rows, audio[1:], trace)

    failures = audit_module["client_failures"]
    rows["script:CAMP"] = row("rule", "script:CAMP", events=[
        dict(pc=pc, call="WLD_INSERTNPC", args=[npc, '"POST"']) for pc, npc in
        ((7, "GUARD"), (9, "GUARD"), (11, "TRADER"))])
    rows["script:SPARK"] = row("effect", "script:SPARK", events=[
        dict(pc=23, target="C_PARTICLEFX.SHPMESH_S", value='"Orb.3ds"')])
    losses = [dict(kind="script_binding", source="script:CAMP", reason="unresolved waypoint: POST")] * 2
    losses.append(dict(kind="script_binding", source="script:SPARK", reason="missing resource: ORB.MRM"))
    warning = "-3- 00:01 Warn:  0 U: SPAWN: Spawnpoint POST not found. Npc GUARD cannot be spawned. .... <oSpawn.cpp,#1>"
    mesh = "-3- 00:02 Warn:  0 D: z3d(zCMesh::Load): Could not load Mesh: orb.3DS .... <zMesh.cpp,#2>"
    client = failures(rows, losses, [warning, "info POST", warning, mesh, mesh.replace("orb", "other")])
    assert client["spawns"] == [dict(point="POST", npc="GUARD", lines=[1, 3],
                                     sites=[dict(script="script:CAMP", pc=i) for i in (7, 9)])]
    route = r"-3- 01:23 Warn: 0 U: NPC: No Route found :Worker \ WORKER (POST) .... <oNpc_Move.cpp,#1459>"
    rows["script:WORKER"]["source"] = "fixture"
    hours = [["22", "0", "7", "0"], ["7", "0", "22", "0"]]
    rows["script:RTN_WALK"]["data"]["events"] = [
        dict(pc=i, call="TA_WALK", args=[*clock, '"Post"']) for i, clock in enumerate(hours)]
    traced = failures(rows, missing, [route, route.replace("WORKER", "OTHER"), route, route.replace("oNpc_Move", "other")])
    assert traced["routes"] == [
        dict(npc="WORKER", point="POST", lines=[1, 3], sites=[
            dict(script="script:RTN_WALK", pc=i, activity="TA_WALK", hours=clock)
            for i, clock in enumerate(hours)]),
        dict(npc="OTHER", point="POST", lines=[2], sites=[])]
    assert not traced["spawns"]
    assert not failures(rows, losses, [route])["routes"][0]["sites"]
    # Only the reviewed call may change, even for two identical literals.
    key = "script:RTN_WALK"
    target = "waypoint:WORLD.ZEN/POSTS"
    walk = rows[key]
    walk.update(path="program", links=[])
    event, other = walk["data"]["events"]
    fingerprint = hashlib.sha256(json.dumps([key, event], sort_keys=True).encode()).hexdigest()
    monkeypatch.setitem(audit_module["WAYPOINT_EDITS"], fingerprint, ("POST", "POSTS"))
    rows[target] = row("waypoint", target, path="net")
    repair = audit_module["correct_waypoints"]
    files = {"program", "net"}
    assert not repair(rows, missing, files)
    start = "waypoint:WORLD.ZEN/ROAD"
    rows[start] = row("waypoint", start, path="net")
    rows["route:test"] = row("route", "route:test", start, target, path="net")
    duplicate = "waypoint:WORLD.ZEN/1/POSTS"
    rows[duplicate] = row("waypoint", duplicate, path="net")
    assert not repair(rows, missing, files)
    del rows[duplicate]
    assert not repair(rows, missing, {"program"})
    assert not repair(rows, [], files)
    assert repair(rows, missing, files) == [dict(script=key, pc=0, requested="POST", destination=target,
                                                  siteHash=fingerprint)]
    assert event["args"][-1] == '"POSTS"' and other["args"][-1] == '"Post"'
    assert walk["links"] == [target] and select(rows, key) == [walk, rows[target]]
    assert not repair(rows, missing, files)
    assert failures(rows, missing, [route])["routes"][0]["sites"] == traced["routes"][0]["sites"]

    spawn = rows["script:CAMP"]
    spawn.update(path="program", links=[])
    first, second, unrelated = spawn["data"]["events"]
    for entry in (first, second):
        site = hashlib.sha256(json.dumps([spawn["key"], entry], sort_keys=True).encode()).hexdigest()
        monkeypatch.setitem(audit_module["WAYPOINT_EDITS"], site, ("POST", "POSTS"))
    assert [edit["pc"] for edit in repair(rows, losses, files)] == [7, 9]
    assert first["args"] == second["args"] == ["GUARD", '"POSTS"']
    assert unrelated["args"][-1] == '"POST"'
    assert spawn["links"] == [target] and select(rows, spawn["key"]) == [spawn, rows[target]]
    assert failures(rows, losses, [warning])["spawns"][0]["sites"] == client["spawns"][0]["sites"]
    assert client["meshes"][0]["sites"] == [dict(script="script:SPARK", pc=23, resource="ORB.MRM")]
    assert not client["meshes"][1]["sites"]
    progressive = "-3- 00:01 Warn: 0 D: zProgMeshProto(::Load): Could not load Mesh: Cam.3DS .... <zProgMeshProto.cpp,#2>"
    wave = "-3- 00:02 Warn: 0 C: zSndMSS.h(zCWaveData::zCWaveData): Wave not found: Wind.wav .... <zSndMSS.cpp,#3>"
    model = "-2- 00:03 Fault: 0 D: zModel(zCModelProto::LoadModelScript): MDS not found: Run.mds .... <zModelProto.cpp,#4>"
    texture = "-3- 00:04 Warn: 0 D: Texture not found 'Fog.tga', using default-texture .... <zTexture.cpp,#6>"
    segment = ("-3- 00:05 Warn: 0 C: zCMusicSys_DirectMusic :: LoadThemeByScript(): "
               "could not load segment: Day.sgt, using default segment .... <zMusic_DM.cpp,#5>")
    rows["script:TOOL"] = row("item", "script:TOOL", events=[dict(pc=9, target="C_ITEM.VISUAL", value='"CAM.3DS"')])
    rows["script:SFX.DAT/WIND"] = row("script", "script:SFX.DAT/WIND")
    bindings = [audio[1], dict(kind="script_binding", source="script:TOOL", reason="missing resource: CAM.MRM"),
                dict(kind="script_binding", source="script:CAMP", reason="missing resource: RUN.MDS"),
                dict(kind="script_binding", source="script:SPARK", reason="missing resource: FOG.TGA"),
                dict(kind="script_binding", source="script:CAMP", reason="missing resource: DAY.SGT")]
    rows["texture:DEFAULT-C.TEX"] = row("texture", "texture:DEFAULT-C.TEX", path="default.dds")
    rows["music:DEFAULT.SGT"] = row("music", "music:DEFAULT.SGT", path="missing.wav")
    bindings.append(dict(kind="music", source="music:DEFAULT.SGT", reason="missing payload missing.wav"))
    rows["script:SPARK"]["data"]["events"].append(dict(pc=24, target="C_PARTICLEFX.VISNAME_S", value='"Fog.TGA"'))
    rows["script:TRAIL"] = row("effect", "script:TRAIL", "texture:DEFAULT-C.TEX", events=[
        dict(pc=25, target="C_PARTICLEFX.TRLTEXTURE_S", value='"fx/fog.tga"')])
    rows["script:CAMP"]["data"]["events"].append(dict(pc=26, target="C_MUSICTHEME.FILE", value='"day.sgt"'))
    observed = failures(rows, bindings, [wave, progressive, wave.upper(), wave.replace("Wind", "Other"), model, texture, segment])
    assert observed["waves"] == [dict(file="WIND.WAV", lines=[1, 3], sources=["script:SFX.DAT/WIND"]),
                                 dict(file="OTHER.WAV", lines=[4], sources=[])]
    assert observed["meshes"][0]["sites"] == [dict(script="script:TOOL", pc=9, resource="CAM.MRM")]
    assert observed["models"] == [dict(file="RUN.MDS", lines=[5], sources=["script:CAMP"])]
    assert observed["textures"] == [dict(file="FOG.TGA", lines=[6], sources=["script:SPARK"],
        defaultCandidate="texture:DEFAULT-C.TEX", sites=[
            dict(script="script:SPARK", pc=24, field="C_PARTICLEFX.VISNAME_S", reported=True, scriptLinksDefault=False),
            dict(script="script:TRAIL", pc=25, field="C_PARTICLEFX.TRLTEXTURE_S", reported=False, scriptLinksDefault=True)])]
    rows["script:TRAIL"]["data"]["events"].append(dict(pc=27, target="C_PARTICLEFX.MRKTEXTURE_S", value='"Fog.TGA"',
                                                      fallbackTextureCandidate="texture:DEFAULT-C.TEX"))
    bindings.append(dict(kind="script_binding", source="script:TRAIL", reason="missing resource: FOG.TGA"))
    sites = failures(rows, bindings, [texture])["textures"][0]["sites"]
    assert [(site["field"], site["reported"]) for site in sites if site["script"] == "script:TRAIL"] == [
        ("C_PARTICLEFX.TRLTEXTURE_S", True), ("C_PARTICLEFX.MRKTEXTURE_S", True)]
    assert "fallbackTextureCandidate" not in sites[-2]
    assert sites[-1]["fallbackTextureCandidate"] == "texture:DEFAULT-C.TEX"
    assert observed["music"] == [dict(file="DAY.SGT", lines=[7], sources=["script:CAMP"],
        defaultCandidate=None, sites=[
            dict(script="script:CAMP", pc=26, field="C_MUSICTHEME.FILE", reported=True, scriptLinksDefault=False)])]
    # Script symbols, output names and the requested files can all differ.
    rows["ou:GUST"] = row("ou", "ou:GUST", audio="Other")
    rows["material:BOWL/0"] = row("material", "material:BOWL/0", texture="Fog.tga")
    rows["script:USE"] = row("rule", "script:USE", "ou:GUST", events=[
        dict(pc=1, when="FIRST", call="SND_PLAY", args=['"Wind"']),
        dict(pc=2, when="1", call="SND_PLAY3D", args=["self", 'case X -> "Wind"']),
        dict(pc=3, when="1", call="AI_OUTPUT", args=["self", "other", '"Gust"'])])
    extra = [dict(kind="voice", source="ou:GUST", reason="missing"),
             dict(kind="materialTexture", source="BOWL/0", reason="missing texture: FOG.TGA")]
    effect = "script:VISUALFX.DAT/STORM"
    rows[effect] = row("effect", effect, events=[
        dict(pc=4, target="CFX_BASE.SFXID", value='"Wind"'),
        dict(pc=5, target="C_PARTICLEFXEMITKEY.SFXID", value='"Wind"'),
        dict(pc=6, target="CFX_BASE.SFXID", value='"Wind" + "Wind"')])
    skin = "model:BOWL.MDM"
    rows[skin] = row("skin", skin, "material:BOWL/0")
    rows["model:SET.MDS"] = row("animationScript", "model:SET.MDS", skin)
    rows["mesh:BOWL.MRM"] = row("mesh", "mesh:BOWL.MRM", "material:BOWL/0")
    rows["material:BOWL/0"]["data"]["fallbackTexture"] = "texture:DEFAULT-C.TEX"
    rows["material:BOWL/0"]["links"] = ["texture:DEFAULT-C.TEX"]
    resources = audit_module["resource_usage"](tmp_path, rows, audio + extra, trace)
    assert resources["materialTextures"] == {"FOG.TGA": {"material:BOWL/0": dict(
        fallback="texture:DEFAULT-C.TEX", owners={skin: ["model:SET.MDS"], "mesh:BOWL.MRM": []})}}
    matched = failures(rows, bindings + extra, [wave, wave.replace("Wind", "Other"), texture])
    sound, speech = matched["waves"]
    assert sound["sites"] == [dict(script="script:USE", pc=1, when="FIRST", call="SND_PLAY",
                                  source="script:SFX.DAT/WIND")]
    assert speech["sites"] == [dict(script="script:USE", pc=3, when="1", call="AI_OUTPUT", source="ou:GUST")]
    assert sound["effects"] == [
        dict(script=effect, pc=pc, field=field, source="script:SFX.DAT/WIND")
        for pc, field in [(4, "CFX_BASE.SFXID"), (5, "C_PARTICLEFXEMITKEY.SFXID")]]
    assert not speech["sources"]
    assert matched["textures"][0]["materials"] == ["material:BOWL/0"]
    fatal = "-1- 00:04 Fatal:-1 D: Default Texture 'Base.tga' not found! .... <zTexture.cpp,#9>"
    failed = failures(rows, bindings, [fatal.replace("zTexture", "Other"), fatal])
    assert failed["defaultTextureFailures"] == [dict(file="BASE.TGA", line=2)]
    assert not failed["textures"] and not observed["defaultTextureFailures"]
    with pytest.raises(ValueError, match="no supported"):
        failures(rows, losses, ["POST GUARD orb.3DS"])

    def keys(key):
        return {r["key"] for r in select(rows, key)}

    assert keys("coat") == {"coat", "parent", "shape", "fabric", "wool"}
    assert keys("hat") == {"hat", "parent", "cap"}
    assert keys("walk") == {"walk", "rig", "step"}
    assert keys("delivery") == {"delivery", "offer", "giver", "effect", "line", "voice", "coat", "prior"}
    with pytest.raises(KeyError):
        keys("orphan")
    with catalog.open("a") as stream:
        for record in (rows["texture:DEFAULT-C.TEX"], rows["script:TRAIL"], bindings[-1]):
            stream.write(json.dumps(record) + "\n")
    audit_module["audit"](tmp_path, {"default.dds": "verified"})
    with pytest.raises(ValueError, match="particle texture candidate"):
        audit_module["audit"](tmp_path, {})
    default = "music:DEFAULT.SGT"
    theme = row("script", "script:THEME", default, events=[
        dict(pc=27, target="C_MUSICTHEME.FILE", value='"Day.sgt"', fallbackSegmentCandidate=default)])
    with catalog.open("a") as stream:
        for record in (row("music", default, path="default.wav"), theme,
                       dict(kind="script_binding", source="script:THEME", reason="missing resource: DAY.SGT")):
            stream.write(json.dumps(record) + "\n")
    verified, report = audit_module["audit"](tmp_path, {"default.dds": "verified", "default.wav": "verified"})
    assert failures(verified, report["losses"], [segment])["music"][0]["sites"] == [
        dict(script="script:THEME", pc=27, field="C_MUSICTHEME.FILE", reported=True,
             scriptLinksDefault=True, fallbackSegmentCandidate=default)]
    with pytest.raises(ValueError, match="music segment candidate"):
        audit_module["audit"](tmp_path, {"default.dds": "verified"})
    with catalog.open("a") as stream:
        stream.write(json.dumps(entries[0]))
    with pytest.raises(ValueError, match="duplicate"):
        audit_module["audit"](tmp_path, {})
    for bad, message in (
        (row("rule", "script:STARTUP_OTHER", "waypoint:CAMP.ZEN/GATE",
             events=[dict(call="WLD_INSERTNPC", routinePoint="waypoint:CAMP.ZEN/GATE")]), "routine destination"),
        (row("placement", "lamp", "zen:LENSFLARE.ZEN", lensFlare="other", lensFlareIndex=0), "flare"),
        (row("material", "cloth", "cap", fallbackTexture="cap"), "texture fallback"),
        (row("outputLocation", "loc", "cap", script="test.d", line=3, offset=24), "output location"),
    ):
        sample = [entry for entry in entries if entry.get("key") != bad["key"]]
        catalog.write_text("".join(json.dumps(r) + "\n" for r in [*sample, bad]))
        with pytest.raises(ValueError, match=message):
            audit_module["audit"](tmp_path, {})
