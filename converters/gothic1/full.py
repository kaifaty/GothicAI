"""Audit a private Gothic I conversion. Only import and sources need an installation."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check import check as check_sample


PARTICLE_TEXTURE_FIELDS = ("C_PARTICLEFX.VISNAME_S", "C_PARTICLEFX.TRLTEXTURE_S", "C_PARTICLEFX.MRKTEXTURE_S")
DEFAULT_TEXTURE_KEYS = ("texture:DEFAULT-C.TEX", "texture:DEFAULT.TGA")


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def inventory(root):
    files = {}
    for path in root.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"unexpected symlink {path}")
        if path.is_file():
            files[path.relative_to(root).as_posix()] = digest(path)
    return files


def source_names(install, rows):
    """Read Classic file tables independently of the importer's merged VFS."""
    names = set()
    archives = {row["source"].upper(): row["data"]["sha256"] for row in rows.values()
                if row["kind"] == "archive"}
    for path in (install / "Data").iterdir():
        if path.suffix.upper() != ".VDF":
            continue
        if archives.pop(path.name.upper(), None) != digest(path):
            raise ValueError(f"unexpected or changed archive {path.name}")
        size = path.stat().st_size
        with path.open("rb") as stream:
            stream.seek(272)
            count, files, _, _, offset, _ = struct.unpack("<6I", stream.read(24))
            if offset < 296 or offset + 80 * count > size:
                raise ValueError(f"invalid directory in {path.name}")
            stream.seek(offset)
            for _ in range(count):
                raw, start, length, flags, _ = struct.unpack("<64s4I", stream.read(80))
                if flags & 0x80000000:
                    continue
                if start + length > size:
                    raise ValueError(f"invalid member in {path.name}")
                names.add(raw.rstrip(b" \0").decode("cp1251").upper())
                files -= 1
            if files:
                raise ValueError(f"file count differs in {path.name}")
    if archives:
        raise ValueError(f"missing archives {sorted(archives)}")
    locations = set()
    for path in (install / "_work").rglob("*"):
        if not path.is_file():
            continue
        name = path.name.upper()
        names.add(name)
        if name == "OUINFO.INF":
            with path.open("rb") as stream:
                while True:
                    offset = stream.tell()
                    line = stream.readline()
                    if not line:
                        break
                    if not line.strip():
                        continue
                    if not line.startswith(b"FILE   {") or not all(
                            stream.readline().startswith(tag) for tag in (b"SYMBOL {", b"LINE   {", b"FILEPOS{")):
                        raise ValueError(f"invalid output location at {offset}")
                    locations.add(f"location:{offset}")
    if locations != {key for key, row in rows.items() if row["kind"] == "outputLocation"}:
        raise ValueError("output location offsets differ")
    return names


def check_sources(base, names, rows, losses):
    """Compare selected runtime basenames by family, including unreferenced assets."""
    kinds = {".MAN": "animation", ".MDM": "skin", ".MDL": "model", ".MDH": "skeleton",
             ".MDS": "animationScript", ".MSB": "animationScript", ".MMB": "morph",
             ".MRM": "mesh", ".MSH": "staticMesh", ".FNT": "font", ".BIK": "video",
             ".WAV": "audio", ".OGG": "audio", ".SGT": "music", ".DAT": "program",
             ".ZEN": "scene", ".TEX": "texture", ".TGA": "texture", ".BMP": "splash",
             ".BIN": "library", ".PATCH": "ancillary", ".SCC": "ancillary"}
    expected = Counter()
    for name in sorted(names):
        # DirectMusic inputs feed the rendered segments. The compiled library
        # and compiled textures take precedence over their source forms.
        if name.endswith((".STY", ".DLS", ".BND")) or (name == "OU.CSL" and "OU.BIN" in names):
            continue
        if name.endswith(".TGA") and name[:-4] + "-C.TEX" in names:
            continue
        if name == "OUINFO.INF":
            continue
        kind = "ancillary" if name == "EMPTY" else kinds.get(Path(name).suffix)
        if not kind:
            raise ValueError(f"unclassified source {name}")
        expected[kind, name] += 1
    actual = Counter()
    families = {"world": "scene", "zen": "scene", "speech": "audio", "sound": "audio"}
    for row in rows.values():
        kind = families.get(row["kind"], row["kind"])
        if kind in kinds.values():
            actual[kind, re.split(r"[/\\]", row["source"])[-1].upper()] += 1
    if actual != expected:
        raise ValueError(f"source mismatch: missing {(expected-actual).most_common(5)}, "
                         f"extra {(actual-expected).most_common(5)}")

    scenes, point_names = check_indexes(base, rows)
    absent = check_requests(names, rows, losses, scenes, point_names)
    return dict(selected=Counter(kind for kind, name in expected), absent=absent)


def check_indexes(base, rows):
    """Match script and scene indexes to their SDK payloads before checking requests."""
    points, scenes, symbols, blocks = set(), {}, {}, {}
    routes = {}
    for row in rows.values():
        path = row["path"]
        if row["kind"] == "program":
            metadata = json.loads((base / path).read_bytes())
            symbols[path] = set(range(metadata["data"]["symbols"]["count"]))
        elif row["kind"] == "library":
            index = base / path
            record, = json.loads(index.read_bytes())["records"].values()
            library = index.with_name(record + ".json")
            blocks = dict(enumerate(json.loads(library.read_bytes())["blocks"]))
        elif row["kind"] == "world" or (row["kind"] == "zen" and path.endswith("/scene.json")):
            folder = (base / path).parent
            scene = folder / "scene.json"
            placements = json.loads(scene.read_bytes())["placements"]
            scenes[scene.relative_to(base).as_posix()] = {p.get("name", "").upper() for p in placements}
            for placement in placements:
                owner = "placement:" + placement["key"].upper()
                if owner not in rows or rows[owner]["kind"] != "placement":
                    raise ValueError(f"missing placement {owner}")
            network = json.loads((folder / "waynet.json").read_bytes())["waynet"]
            if network is None:
                continue
            world = row["source"]
            seen, keys = Counter(), []
            for point in network["points"]:
                name = point["name"].upper()
                label = f"{seen[name]}/{name}" if seen[name] else name
                seen[name] += 1
                keys.append(f"waypoint:{world}/{label}")
            points.update(keys)
            for i, (start, end) in enumerate(network["edges"]):
                routes[f"route:{world}/{i}"] = [keys[start], keys[end]]
    for key, row in rows.items():
        data = row["data"]
        if key.startswith("script:"):
            symbols[row["path"]].remove(data["index"])
        if row["kind"] == "route" and routes.pop(key) != row["links"]:
            raise ValueError(f"route endpoints differ at {key}")
        if row["kind"] == "ou":
            block = blocks.pop(data["block"])
            message = block["block"]["message"]
            if (data["name"], data["audio"], data["text"]) != (block["name"], message["name"], message["text"]):
                raise ValueError(f"output block differs at {key}")
            voice = data["audio"].upper()
            if voice and not voice.endswith((".WAV", ".OGG")):
                voice += ".WAV"
            audio = "sound:" + voice
            if row["links"] != ([audio] if audio in rows else []) or (
                    voice and (audio in rows) == bool(data.get("missingAudio"))):
                raise ValueError(f"voice binding differs at {key}")
    indexed = {k for k, r in rows.items() if r["kind"] == "waypoint"}
    if any(symbols.values()) or routes or blocks or points != indexed:
        raise ValueError("incomplete script, dialogue or navigation index")
    # Named start points and free spots can also satisfy script calls.
    return scenes, {key.rsplit("/", 1)[-1] for key in points}.union(*scenes.values())


def check_requests(names, rows, losses, scenes, point_names):
    alternatives = {".WAV": [".OGG"], ".MRM": [".MSH", ".3DS"], ".MDS": [".MSB"],
                    ".TGA": ["-C.TEX"]}
    absent = Counter()
    for loss in losses:
        source, kind = loss["source"], loss["kind"]
        reason, _, name = loss["reason"].partition(": ")
        if kind == "materialTexture" and reason == "missing texture":
            name = re.split(r"[/\\]", rows["material:" + source]["data"]["texture"])[-1].upper()
        elif kind == "voice" and reason == "no matching sound in source installation":
            name = rows[source]["data"]["audio"].upper()
            if not name.endswith((".WAV", ".OGG")):
                name += ".WAV"
        elif kind == "script_binding" and reason == "unresolved waypoint" and source in rows:
            if name in point_names:
                raise ValueError(f"available waypoint {name} at {source}")
            absent[reason] += 1
            continue
        elif kind == "script_binding" and reason == "missing particle effect" and source in rows:
            if "script:PARTICLEFX.DAT/" + name in rows:
                raise ValueError(f"available particle {name} at {source}")
            absent[reason] += 1
            continue
        elif kind == "worldTarget" and reason == "missing target":
            path = rows[source]["path"]
            if name in scenes[path]:
                raise ValueError(f"available target {name} at {source}")
            absent[kind] += 1
            continue
        elif not (source in rows and ((kind == "script_binding" and reason == "missing resource")
                                     or (kind == "worldDestination" and reason == "missing level"))):
            raise ValueError(f"unverified loss {loss}")
        stem, suffix = name[:-4], name[-4:]
        if not name or name in names or any(stem + ext in names for ext in alternatives.get(suffix, ())):
            raise ValueError(f"check binding {source}: {name}")
        absent[kind] += 1
    return absent


def audit(base, files):
    rows, losses = {}, []
    found, written, read = Counter(), Counter(), Counter()
    with (base / "catalog.jsonl").open(encoding="utf-8") as stream:
        for line in stream:
            row = json.loads(line)
            kind = row["kind"]
            if not row["source"] or not kind:
                raise ValueError("empty source or category")
            if kind == "category":
                losses.append(row)
                found[row["source"]] += 0
                continue
            found[kind] += 1
            if "reason" in row:
                losses.append(row)
                continue
            key = row["key"]
            if not key or key in rows:
                raise ValueError(f"invalid or duplicate key {key}")
            rows[key] = row
            written[kind] += 1
            for path in (row["path"], row["data"].get("binary")):
                if path and path not in files:
                    losses.append(dict(kind=kind, source=key, reason="missing payload " + path))
                    break
            else:
                read[kind] += 1
    missing = {(loss["source"], loss["reason"]) for loss in losses if loss["kind"] == "script_binding"}
    graph = hashlib.sha256()
    for key, row in sorted(rows.items()):
        graph.update(json.dumps([key, row["kind"], row["links"]]).encode() + b"\n")
        for target in row["links"]:
            if target not in rows:
                losses.append(dict(kind="link", source=key, reason="missing " + target))
        data = row["data"]
        for event in data.get("events", []):
            if "fallbackTextureCandidate" in event or "fallbackSegmentCandidate" in event:
                if "fallbackSegmentCandidate" in event:
                    candidate = event["fallbackSegmentCandidate"]
                    valid = (event.get("target") == "C_MUSICTHEME.FILE" and candidate == "music:DEFAULT.SGT"
                             and "fallbackTextureCandidate" not in event)
                    kind, suffix, label = "music", '.SGT"', "music segment"
                else:
                    candidate = event["fallbackTextureCandidate"]
                    valid = event.get("target") in PARTICLE_TEXTURE_FIELDS and candidate in DEFAULT_TEXTURE_KEYS
                    kind, suffix, label = "texture", '.TGA"', "particle texture"
                value = event.get("value", "").upper()
                name = re.split(r"[/\\]", value[1:-1])[-1]
                if (not valid or not value.startswith('"') or not value.endswith(suffix)
                        or (key, "missing resource: " + name) not in missing
                        or candidate not in row["links"] or candidate not in rows or rows[candidate]["kind"] != kind
                        or not rows[candidate]["path"] or rows[candidate]["path"] not in files):
                    raise ValueError(f"invalid {label} candidate {key}")
            if "routinePoint" not in event:
                continue
            point = event["routinePoint"]
            prefix = "script:STARTUP_"
            if (event.get("call") != "WLD_INSERTNPC" or not key.startswith(prefix)
                    or point not in row["links"] or point not in rows or rows[point]["kind"] != "waypoint"
                    or not point.startswith("waypoint:" + key[len(prefix):] + ".ZEN/")):
                raise ValueError(f"invalid routine destination {key}")
        if "lensFlareIndex" in data:
            index = data["lensFlareIndex"]
            presets = rows["zen:LENSFLARE.ZEN"]["data"]["presets"]
            if ("zen:LENSFLARE.ZEN" not in row["links"] or type(index) is not int
                    or not 0 <= index < len(presets)
                    or presets[index]["name"].upper() != data["lensFlare"].upper()):
                raise ValueError(f"invalid flare binding {key}")
        if "fallbackTexture" in data:
            fallback = data["fallbackTexture"]
            if fallback not in row["links"] or rows[fallback]["kind"] != "texture":
                raise ValueError(f"invalid texture fallback {key}")
        if row["kind"] == "outputLocation":
            if (len(row["links"]) != 1 or not row["links"][0].startswith("ou:")
                    or not data["script"] or data["line"] < 1 or data["offset"] < 0):
                raise ValueError(f"invalid output location {key}")
        if row["data"].get("missingAudio") and row["data"]["audio"]:
            losses.append(dict(kind="voice", source=key, reason=row["data"]["missingAudio"]))
    counts = {k: dict(found=found[k], written=written[k], reread=read[k]) for k in sorted(found)}
    return rows, dict(counts=counts, graph=graph.hexdigest(), losses=losses)


# SHA-256 of [script key, original event] in the pinned Classic profile.
# Match the entire call, including its address, guard, hours and literal.
ORIGINAL_ROUTINE_EDITS = {
    # Afternoon seating, morning standing and evening campfire.
    "a0aba0ea4ca255ec7d3969cce0cbad46a3cb32b3bcd46c757c5933e9ce177e32": ("_2", "2"),
    "85ac5856b77830aec0d26958e9439dc0e4ba9c4ca663c0f518836cdc98d19102": ("OUSIDE", "OUTSIDE"),
    "633ec8536e5a4a88ba5806164fd731ffa224f90f42fbb9667ede1b2162389e4a": ("OUSIDE", "OUTSIDE"),
}


WAYPOINT_EDITS = {
    **ORIGINAL_ROUTINE_EDITS,
    # The unnumbered guard post opposite the occupied second post.
    "fa3756882b1c82f833b58851c63d1584be813bf375a01750b0b2d29695f446ad": ("GUARD1", "GUARD"),
    "2523988c51dc8db4c4224dcbc4957f66f05cb0479ac1b3b573d75e12dff28ba9": ("GUARD1", "GUARD"),
    # Two startup insertions at the second point of a connected pair.
    "90cd9b002c693f5fed133eca5e13925b48f459099fb5d635bd0bccaea2682f50": ("E02", "E_02"),
    "fecfbd42590fff79283ba507208cc2ea3bad11d6dd610ef7bc2a23764268c63b": ("E02", "E_02"),
}


def correct_waypoints(rows, losses, files):
    """Project reviewed destinations without changing the source program or its diagnostics."""
    missing = {(loss["source"], loss["reason"]) for loss in losses if loss["kind"] == "script_binding"}
    names = Counter(key.split("/")[-1] for key, row in rows.items() if row["kind"] == "waypoint")
    connected = {end for row in rows.values() if row["kind"] == "route" and row["path"] in files
                 and len(row["links"]) == 2 and row["links"][0] != row["links"][1]
                 and all(link in rows and link.startswith("waypoint:WORLD.ZEN/") for link in row["links"])
                 for end in row["links"]}
    corrections = []
    unresolved = {source for source, reason in missing if reason.startswith("unresolved waypoint: ")}
    for key, row in rows.items():
        if key not in unresolved or row["kind"] not in ("routine", "rule") or row["path"] not in files:
            continue
        for event in row["data"].get("events", []):
            if row["kind"] == "rule" and (event.get("call") != "WLD_INSERTNPC" or "routinePoint" in event):
                continue
            fingerprint = hashlib.sha256(json.dumps([key, event], sort_keys=True).encode()).hexdigest()
            edit = WAYPOINT_EDITS.get(fingerprint)
            if not edit:
                continue
            request = event["args"][-1][1:-1].upper()
            if names[request] or (key, "unresolved waypoint: " + request) not in missing:
                continue
            name = request.replace(*edit)
            target = "waypoint:WORLD.ZEN/" + name
            point = rows.get(target)
            if (names[name] != 1 or target not in connected or not point or point["kind"] != "waypoint"
                    or point["path"] not in files):
                continue
            event["requestedWaypoint"] = request
            event["args"][-1] = '"' + name + '"'
            if target not in row["links"]:
                row["links"].append(target)
            corrections.append(dict(script=key, pc=event["pc"], requested=request, destination=target,
                                    siteHash=fingerprint))
    return corrections


def select(rows, key):
    """Project typed dependencies without recursively importing an NPC's other quests."""
    root = rows[key]
    result = {key: root}

    def follow(row, kinds):
        for target in row["links"]:
            child = rows[target]
            if child["kind"] in kinds and target not in result:
                result[target] = child
                yield child

    corrected_spawn = root["kind"] == "rule" and any(
        e.get("call") == "WLD_INSERTNPC" and "requestedWaypoint" in e for e in root["data"].get("events", []))
    if root["kind"] == "routine" or corrected_spawn:
        list(follow(root, {"waypoint"}))
    elif root["kind"] == "rule" and any("requestedActor" in e for e in root["data"].get("events", [])):
        list(follow(root, {"npc", "routine"}))
    elif root["kind"] == "item":
        # Follow each visual slot to the nearest assignment. Explicit clears and
        # unresolved overrides must not resurrect a prototype's old visual.
        current, slots = root, {}
        while True:
            for event in reversed(current["data"].get("events", [])):
                if "visualField" in event:
                    slots.setdefault(event["visualField"], event["resource"])
            parent = current["data"].get("prototype")
            if not parent or len(slots) == 2:
                break
            if parent in result:
                raise ValueError("cyclic prototype chain")
            current = result[parent] = rows[parent]
        models = [rows[k] for k in slots.values() if k]
        result.update((r["key"], r) for r in models)
        if not models:
            raise ValueError("item has no resolved model")
        for model in models:
            for material in follow(model, {"material", "texture"}):
                if material["kind"] == "material":
                    list(follow(material, {"texture"}))
    elif root["kind"] == "animation":
        rigs = list(follow(root, {"skeleton", "model"}))
        if len(rigs) != 1:
            raise ValueError("expected one compatible hierarchy")
        list(follow(root, {"animationEvent"}))
    elif root["kind"] == "quest":
        # Owners are the dialogue entries that can change this state. A dialogue
        # mentioned in a guard is a prerequisite, not another entry to expand.
        handlers = list(follow(root, {"dialogue", "rule"}))
        for row in handlers:
            if row["kind"] == "dialogue":
                handlers.extend(follow(row, {"rule", "npc"}))
            elif row["kind"] == "rule":
                choices = {e["choice"] for e in row["data"].get("events", []) if "choice" in e}
                for child in follow(row, {"dialogue", "rule", "npc", "item", "ou", "variable", "constant", "quest"}):
                    if child["kind"] == "ou":
                        list(follow(child, {"speech", "sound"}))
                    elif child["kind"] == "rule" and child["key"] in choices:
                        handlers.append(child)
    else:
        raise ValueError("select expects an item, animation, routine, corrected rule or quest")
    return [result[k] for k in sorted(result)]


def check_quest_outputs(records, story, blocks):
    quest = story["quest"]
    state = records["script:" + quest["state"]]
    # The standalone sample pins this Classic program and library. Its 16
    # lines exclude the repayment handler, another writer of the same state.
    writers = [records[k] for k in state["links"] if k in records and records[k]["kind"] == "rule"
               and records[k]["data"].get("index") == 11579]
    if len(writers) != 1:
        raise ValueError("unexpected repayment handler")
    writer = writers[0]
    events = writer["data"]["events"]
    enough = "NPC_HASITEMS(other, ITMINUGGET) >= 100"
    if [(e["when"], e["value"]) for e in events if e.get("target") == quest["state"]] != [(enough, "LOG_OBSOLETE")]:
        raise ValueError("unexpected repayment state change")
    expected = {}
    for part in (quest["opening"], *quest["choices"], quest["success"], quest["failure"]):
        for line in part["lines"]:
            expected["ou:" + line["name"].upper()] = line
    calls, outputs = [], set()
    for index, guard, speaker, listener in ((1833, "1", "other", "self"), (1831, enough, "self", "other"),
                                            (1832, "NPC_HASITEMS(other, ITMINUGGET) < 100", "self", "other")):
        block = blocks[index]
        message = block["block"]["message"]
        key = "ou:" + block["name"].upper()
        outputs.add(key)
        expected[key] = dict(block=index, text=message["text"], audio=message["name"])
        calls.append((guard, [speaker, listener, '"' + block["name"] + '"']))
    if ([(e["when"], e["args"]) for e in events if e.get("call") == "AI_OUTPUT"] != calls
            or {k for k in writer["links"] if k.startswith("ou:")} != outputs):
        raise ValueError("unexpected repayment outputs")
    if len(expected) != 19 or {k for k, v in records.items() if v["kind"] == "ou"} != expected.keys():
        raise ValueError("unexpected quest output set")
    for key, line in expected.items():
        row = records[key]
        data = row["data"]
        voice = "sound:" + line["audio"].upper()
        if not voice.endswith((".WAV", ".OGG")):
            voice += ".WAV"
        if (data["library"] != story["librarySha256"] or "ou:" + data["name"].upper() != key
                or any(line[k] != data[k] for k in ("block", "text", "audio"))
                or list(row["links"]) != [voice] or records[voice]["kind"] != "speech"):
            raise ValueError("quest output differs from sample or library")


def check_examples(rows, sample, files):
    story = json.loads((sample / "story_ru.json").read_bytes())
    item, quest = story["item"], story["quest"]
    item_key = "script:" + item["symbol"]
    visual = "mesh:" + Path(item["visual"]).stem.upper() + ".MRM"
    resources = select(rows, item_key)
    if {r["key"] for r in resources if r["kind"] == "mesh"} != {visual} or (
            Counter(r["kind"] for r in resources) != dict(item=1, mesh=1, material=2, texture=2)):
        raise ValueError("unexpected item bindings")
    clip = json.loads((sample / "animation.json").read_bytes())["clip"]
    animation = select(rows, f"model:HUMANS-{clip}.MAN")
    if {r["key"] for r in animation if r["kind"] == "skeleton"} != {"model:HUMANS.MDH"}:
        raise ValueError("unexpected animation binding")
    related = select(rows, "script:" + quest["state"])
    records = {r["key"]: r for r in related}
    required = [story["npc"]["symbol"], quest["opening"]["requires"]]
    required.extend(choice["function"] for choice in quest["choices"])
    if item_key not in records or any("script:" + name not in records for name in required):
        raise ValueError("missing quest dependency")
    path = records["ou:" + quest["opening"]["lines"][0]["name"].upper()]["path"]
    if path not in files or not path.startswith("outputunits/"):
        raise ValueError("missing quest output library")
    blocks = json.loads((sample.parent / "base" / path).read_bytes())["blocks"]
    if len(blocks) <= 1833:
        raise ValueError("incomplete quest output library")
    check_quest_outputs(records, story, blocks)
    return {name: Counter(r["kind"] for r in result) for name, result in
            (("item", resources), ("animation", animation), ("quest", related))}


def inspect(root):
    check_sample(root / "sample")
    base = root / "base"
    files = inventory(base)
    rows, report = audit(base, files)
    try:
        report["examples"] = check_examples(rows, root / "sample", files)
    except (KeyError, ValueError) as error:
        report["losses"].append(dict(kind="sample", source="Old Camp", reason=str(error)))
    edits = correct_waypoints(rows, report["losses"], files)
    report["routineCorrections"] = [e for e in edits if rows[e["script"]]["kind"] == "routine"]
    report["spawnCorrections"] = [e for e in edits if rows[e["script"]]["kind"] == "rule"]
    report["exchangeCorrections"] = correct_exchanges(rows, files)
    # This profile has no complete representation of runtime script behavior.
    # Never install a diagnostic tree in the coordinator's ready cache.
    report.update(game="gothic1", edition="steam-classic", language="ru",
                  ready=False, files=files)
    return rows, report


def daily_routines(rows, npc):
    indices = {e.get("value") for e in npc["data"].get("events", [])
               if e.get("target") == "C_NPC.DAILY_ROUTINE" and e.get("when") == "1"}
    for target in npc["links"]:
        routine = rows.get(target)
        if (routine and routine["kind"] == "routine" and routine["source"] == npc["source"]
                and str(routine["data"].get("index")) in indices):
            yield target


def called_scripts(rows, roots, *, choices=False):
    pending = list(roots)
    seen = set()
    while pending:
        key = pending.pop()
        if key in seen or key not in rows:
            continue
        seen.add(key)
        row = rows[key]
        for event in row["data"].get("events", []):
            call = event.get("call", "").upper()
            target = "script:" + call
            if choices and call == "INFO_ADDCHOICE" and "choice" in event:
                target = event["choice"]
            elif not call or target not in row["links"]:
                continue
            if target in rows and rows[target]["source"] == row["source"]:
                pending.append(target)
    return seen


def dialogue_callbacks(rows):
    """Keep ambiguous callbacks in the call graph without inferring their SELF."""
    handlers, owners, speakers = set(), {}, {}
    for key, info in rows.items():
        if info["kind"] != "dialogue":
            continue
        events = info["data"].get("events", [])
        actors = [e for e in events if e.get("target") == "C_INFO.NPC"]
        responses = [e for e in events if e.get("target") == "C_INFO.INFORMATION"]
        indices = {e["value"] for e in responses if "value" in e}
        links = [rows[k] for k in info["links"] if k in rows and rows[k]["source"] == info["source"]]
        actor = None
        if len(actors) == 1 and actors[0].get("when") == "1":
            matches = [r["key"] for r in links if r["kind"] == "npc"
                       and str(r["data"].get("index")) == actors[0].get("value")]
            if len(matches) == 1:
                actor = matches[0]
        speakers[key] = actor
        for row in links:
            if row["kind"] == "rule" and str(row["data"].get("index")) in indices:
                handlers.add(row["key"])
                owner = actor if len(responses) == 1 and responses[0].get("when") == "1" else None
                owners.setdefault(row["key"], set()).add(owner)

    # A choice is registered on its first argument, which may be a different dialogue.
    for row in rows.values():
        if row["kind"] != "rule":
            continue
        for event in row["data"].get("events", []):
            handler = event.get("choice")
            if event.get("call") != "INFO_ADDCHOICE" or not handler:
                continue
            args = event.get("args", [])
            info = "script:" + args[0].upper() if len(args) == 3 else None
            actor = speakers.get(info) if (info in speakers and info in row["links"]
                                               and rows[info]["source"] == row["source"]) else None
            if handler in rows and rows[handler]["source"] == row["source"]:
                owners.setdefault(handler, set()).add(actor)
    # An ambiguous callback cannot be treated as an ordinary helper.
    return handlers, {key: next(iter(actors)) if len(actors) == 1 else None for key, actors in owners.items()}


def stage_condition(guard):
    # The lifter retains preceding else-if exclusions on the same variable.
    match = re.fullmatch(r"(\w+) == ([0-9]+)", guard) or re.fullmatch(
        r"\((\w+) != [0-9]+\)(?: && \(\1 != [0-9]+\))* && \(\1 == ([0-9]+)\)", guard)
    if match and f"({match[1]} != {match[2]})" not in guard:
        return match.groups()
    return None


def stage_speaker(rows, speakers, helper, exchange):
    """Infer SELF at the first event of a stage, one direct call from dialogue."""
    condition = stage_condition(exchange.get("when", ""))
    if not condition:
        return None
    field, required = condition
    symbol = "script:" + field
    if (symbol not in helper["links"] or symbol not in rows or rows[symbol]["kind"] != "variable"
            or rows[symbol]["source"] != helper["source"]):
        return None
    for event in helper["data"]["events"]:
        if event is exchange:
            break
        prior = stage_condition(event.get("when", ""))
        if not prior or prior[0] != field or prior[1] == required or event.get("target") == field:
            return None

    actors = set()
    for key, row in rows.items():
        if helper["key"] not in row["links"] or row["source"] != helper["source"]:
            continue
        events = row["data"].get("events", [])
        calls = [i for i, e in enumerate(events) if "script:" + e.get("call", "").upper() == helper["key"]]
        if not calls:
            continue
        if len(calls) != 1 or events[calls[0]].get("args") != [] or symbol not in row["links"]:
            return None
        prefix = [e for e in events[:calls[0]] if e.get("call") not in
                  ("AI_OUTPUT", "AI_GOTONPC", "AI_STOPPROCESSINFOS")]
        if (len(prefix) != 1 or prefix[0].get("target") != field or prefix[0].get("when") != "1"
                or not prefix[0].get("value", "").isdigit()):
            return None
        if prefix[0]["value"] == required:
            actors.add(speakers.get(key))
    return next(iter(actors)) if len(actors) == 1 else None


def routine_exchanges(rows, speakers):
    """Match literal exchanges via the Classic RTN_<name>_<id> convention."""
    helper = rows.get("script:B_EXCHANGEROUTINE")
    forwards = helper and any(
        e.get("call") == "NPC_EXCHANGEROUTINE" and e.get("args") == ["HLP_GETNPC($0)", "$1"]
        for e in helper["data"].get("events", []))
    for key, row in rows.items():
        if row["kind"] != "rule":
            continue
        speaker = speakers.get(key)
        can_inherit = key not in speakers
        for event in row["data"].get("events", []):
            if event.get("target", "").upper() == "SELF":
                speaker = None
                can_inherit = False
            call = event.get("call")
            args = event.get("args", [])
            if call not in ("NPC_EXCHANGEROUTINE", "B_EXCHANGEROUTINE") or len(args) != 2:
                continue
            actor, name = (arg.upper() for arg in args)
            current = actor == "SELF" and call == "NPC_EXCHANGEROUTINE"
            owner = stage_speaker(rows, speakers, row, event) if current and can_inherit else speaker
            if actor == "SELF" and not (current and owner):
                continue
            if call == "B_EXCHANGEROUTINE":
                if not forwards or helper["source"] != row["source"] or helper["key"] not in row["links"]:
                    continue
            elif match := re.fullmatch(r"HLP_GETNPC\((\w+)\)", actor):
                actor = match[1]
            npc = rows.get(owner if current else "script:" + actor)
            if (not npc or npc["kind"] != "npc" or (not current and npc["key"] not in row["links"])
                    or npc["source"] != row["source"] or not re.fullmatch(r'"\w+"', name)):
                continue
            ids = [e for e in npc["data"].get("events", []) if e.get("target") == "C_NPC.ID"]
            if len(ids) != 1 or ids[0].get("when") != "1" or not ids[0].get("value", "").isdigit():
                continue
            target = "script:RTN_" + name[1:-1] + "_" + ids[0]["value"]
            if target in rows and rows[target]["kind"] == "routine" and rows[target]["source"] == row["source"]:
                yield key, target, npc["key"], current, event


# SHA-256 of [script key, complete events, resolved assignments] -> repeated exchange PC.
EXCHANGE_EDITS = {
    "9d47d6013ade6b7cf3326897ca133df90a1fe76fbcab74682c23c69f87ca3bdc": 39603,
}


def correct_exchanges(rows, files):
    """Return the ritual leader to the normal routine at the second speaker's duplicate reset."""
    _, speakers = dialogue_callbacks(rows)
    assignments, inherited = {}, {}
    for key, routine, actor, current, event in routine_exchanges(rows, speakers):
        if key in speakers:
            continue
        assignments.setdefault(key, []).append([event.get("pc"), actor, routine])
        if current:
            inherited.setdefault(key, []).append((actor, routine))

    for key, stages in inherited.items():
        helper = rows[key]
        events = helper["data"]["events"]
        calls = assignments[key]
        fingerprint = hashlib.sha256(json.dumps([key, events, calls], sort_keys=True).encode()).hexdigest()
        pc = EXCHANGE_EDITS.get(fingerprint)
        if pc is None:
            continue

        # The first speaker starts the ritual. The second restores their own
        # routine through SELF, then looks themselves up again by instance.
        (leader, ritual), (speaker, normal) = stages
        target = normal.rsplit("_", 1)[0] + "_" + ritual.rsplit("_", 1)[1]
        if (target not in rows or rows[target]["kind"] != "routine" or helper["path"] not in files
                or rows[target]["source"] != helper["source"] or rows[target]["path"] != helper["path"]
                or any(rows[k]["path"] != helper["path"] for _, npc, routine in calls for k in (npc, routine))):
            continue

        # The lifter exposes one lookup as a call, a local store and an
        # inlined exchange operand. Keep the three representations together.
        index = next(i for i, e in enumerate(events) if e["pc"] == pc)
        lookup, store, change = events[index - 2:index + 1]
        name = leader.removeprefix("script:")
        lookup["args"][0] = name
        store["value"] = change["args"][0] = f"HLP_GETNPC({name})"
        change["requestedActor"] = speaker
        for link in (leader, target):
            if link not in helper["links"]:
                helper["links"].append(link)
        return [dict(script=key, pc=pc, requested=speaker, destination=leader, routine=target, siteHash=fingerprint)]
    return []


def binding_summary(rows, losses):
    """Count absent requests, keeping static startup calls separate from runtime reachability."""
    startup = called_scripts(rows, ("script:STARTUP_" + key[len("world:"):-4] for key, row in rows.items()
                                    if row["kind"] == "world" and key.startswith("world:") and key.endswith(".ZEN")))
    handlers, speakers = dialogue_callbacks(rows)
    dialogue = called_scripts(rows, handlers, choices=True)
    exchanges = {}
    speaker_changes = []
    stages = {}
    for caller, routine, actor, current, event in routine_exchanges(rows, speakers):
        if current:
            speaker_changes.append((actor, routine))
        # An inherited speaker starts the stage. Preserve subsequent literal
        # assignments in script order, including a second write to the same NPC.
        branch = (caller, event.get("when"))
        if current and caller not in speakers:
            stages[branch] = []
        if branch in stages:
            stages[branch].append(dict(pc=event["pc"], actor=actor, routine=routine))
        exchanges.setdefault(routine, set()).add(caller)

    # Only direct assignments and literal spawns are evidence here. Symbol
    # indices are local to a program. An NPC may have several routine links.
    spawned = set()
    for key in startup:
        for event in rows[key]["data"].get("events", []):
            args = event.get("args", [])
            if event.get("call") == "WLD_INSERTNPC" and len(args) == 2:
                actor = "script:" + args[0].upper()
                if actor in rows[key]["links"]:
                    spawned.add(actor)
    assigned, initial = set(), set()
    for key, npc in rows.items():
        if npc["kind"] == "npc":
            for target in daily_routines(rows, npc):
                assigned.add(target)
                if key in spawned:
                    initial.add(target)

    groups, routines, switches = {}, {}, {}
    for loss in losses:
        if loss["kind"] != "script_binding":
            continue
        reason, _, name = loss["reason"].partition(": ")
        source = loss["source"]
        if reason == "missing resource":
            group = Path(name).suffix.upper()
        elif reason == "missing particle effect":
            group = "particleEffect"
        elif reason == "unresolved waypoint":
            if source not in rows:
                group = "unknownSource"
            elif rows[source]["kind"] == "routine":
                group = "routine"
                owner = "startupNpc" if source in initial else "otherNpc" if source in assigned else "noDirectOwner"
                routines.setdefault(owner, []).append(name)
                if source in exchanges:
                    callers = exchanges[source]
                    origin = "worldStartup" if callers & startup else "dialogue" if callers & dialogue else "other"
                    switches.setdefault(origin, []).append(name)
            elif source in startup:
                group = "worldStartup"
            else:
                group = "outsideStartupGraph"
        else:
            continue
        groups.setdefault(group, []).append(name)

    def counts(values):
        return {key: dict(requests=len(names), distinct=len(set(names))) for key, names in sorted(values.items())}

    summary = counts(groups)
    if routines:
        summary["routine"]["byAssignment"] = counts(routines)
    if speaker_changes:
        summary["speakerExchanges"] = dict(calls=len(speaker_changes),
                                           actors=len({actor for actor, _ in speaker_changes}),
                                           routines=len({routine for _, routine in speaker_changes}))
    if stages:
        summary["speakerExchanges"]["stages"] = [
            dict(script=key, when=guard, assignments=entries) for (key, guard), entries in stages.items()
        ]
    if switches:
        summary["routine"]["byExchange"] = counts(switches)
    return summary


def voice_tables(rows, missing):
    """Compare SFX names with speech routing without treating a suffix as a request."""
    tables = {}
    for name, record in missing.items():
        symbol = name.removesuffix(".WAV")
        prefix, _, member = symbol.removeprefix("SVM_").partition("_")
        if not (name.startswith("SVM_") and name.endswith(".WAV") and prefix.isdecimal()
                and member and "script:SFX.DAT/" + symbol in record["sources"]):
            continue
        key = "script:SVM_" + prefix
        if key not in tables:
            data = rows[key]["data"]
            if data.get("class") != "C_SVM" or data.get("prototype"):
                raise ValueError(f"unsupported voice table {key}")
            lines = {}
            for event in data["events"]:
                target = event.get("target", "")
                value = event.get("value", "")
                if not (target.startswith("C_SVM.") and event["when"] == "1"
                        and value.startswith('"') and value.endswith('"') and target not in lines):
                    raise ValueError(f"unsupported voice assignment in {key}")
                lines[target] = value[1:-1].upper()
            linked = [line for line in lines.values()
                      if any(t.startswith("sound:") and t in rows
                             for t in rows.get("ou:" + line, {}).get("links", []))]
            tables[key] = dict(assignments=lines, linkedToSound=len(linked), npcs=[], candidates={})
        tables[key]["candidates"][name] = dict(field="script:C_SVM." + member in rows,
                                               output="ou:" + symbol in rows, literalSites=[])

    for key, row in rows.items():
        if not key.startswith("script:") or "/" in key:
            continue
        for event in row["data"].get("events", []):
            if row["kind"] == "npc" and event.get("target") == "C_NPC.VOICE":
                table = tables.get("script:SVM_" + event["value"])
                if table and key not in table["npcs"]:
                    table["npcs"].append(key)
            if event.get("call") in ("B_SAY", "B_SAYOVERLAY") and len(event["args"]) == 3:
                arg = event["args"][2]
                if arg.startswith('"') and arg.endswith('"'):
                    token = arg[1:-1]
                    for voice, table in tables.items():
                        name = voice.removeprefix("script:") + "_" + token.removeprefix("$").upper() + ".WAV"
                        if name in table["candidates"]:
                            site = dict(script=key, pc=event["pc"], token=token)
                            table["candidates"][name]["literalSites"].append(site)
    return tables


def effect_sounds(row):
    for event in row["data"].get("events", []):
        if event.get("target") in ("CFX_BASE.SFXID", "C_PARTICLEFXEMITKEY.SFXID"):
            literal = re.fullmatch(r'"([^"]+)"', event["value"])
            if literal:
                yield literal[1].upper(), event


def missing_materials(rows, losses):
    for loss in losses:
        if loss["kind"] != "materialTexture" or not loss["reason"].startswith("missing texture: "):
            continue
        key = "material:" + loss["source"]
        material = rows.get(key)
        if material and material["kind"] == "material":
            name = re.split(r"[/\\]", material["data"]["texture"])[-1].upper()
            yield name, key, material["data"].get("fallbackTexture")


def material_usage(rows, losses):
    """Trace material losses through two explicit links, including unplaced geometry."""
    files, materials, geometry = {}, {}, {}
    for name, key, fallback in missing_materials(rows, losses):
        owners = materials.setdefault(key, {})
        files.setdefault(name, {})[key] = dict(fallback=fallback, owners=owners)
    if not files:
        return files
    for key, row in rows.items():
        for target in row["links"]:
            if target in materials:
                materials[target][key] = geometry.setdefault(key, [])
    for key, row in rows.items():
        for target in row["links"]:
            if target in geometry:
                geometry[target].append(key)
    return files


def resource_usage(base, rows, losses, trace):
    """Private, per-file evidence. Absence of a hit does not establish dead content."""
    missing = {}
    owners = {}
    for loss in losses:
        if loss["kind"] == "script_binding" and loss["reason"].startswith("missing resource: "):
            name = loss["reason"].split(": ", 1)[1]
            record = missing.setdefault(name, dict(sources=[], calls=[], references=[]))
            record["sources"].append(loss["source"])
            owners.setdefault(loss["source"], set()).add(name)

    def reference(key, site):
        for name in owners.get(key, ()):
            missing[name]["references"].append(site)

    def variants(key, site):
        # Classic tries consecutive definitions even when an earlier WAV is
        # absent. A gap in the definitions still ends the candidate sequence.
        for index in range(1, 100):
            variant = f"{key}_A{index}"
            if variant in owners:
                reference(variant, dict(site, variantOf=key))
                continue
            if not any(t.startswith("sound:") and t in rows for t in rows.get(variant, {}).get("links", [])):
                break

    def sound_reference(symbol, site):
        key = "script:SFX.DAT/" + symbol
        reference(key, site)
        variants(key, site)

    for case in ("failure", "broken", "progress", "unlock", "firstRead", "repeatRead"):
        for call in trace[case]:
            key = "script:SFX.DAT/" + call["symbol"]
            name = call["file"]
            variants(key, dict(case=case))
            if name in owners.get(key, ()):
                missing[name]["calls"].append(dict(case=case, source=key))
            elif "sound:" + name not in rows:
                raise ValueError(f"unaccounted sound request {key}")

    for key, row in rows.items():
        for target in row["links"]:
            reference(target, dict(link=key))
        if key.startswith("script:VISUALFX.DAT/"):
            for symbol, event in effect_sounds(row):
                sound_reference(symbol, dict(effect=key, pc=event["pc"]))

    for path in sorted((base / "models").glob("*.MDS.json")):
        model = json.loads(path.read_bytes())
        for animation in model["data"]["animations"]:
            for sound in animation["sfx"]:
                sound_reference(sound["name"].upper(),
                                dict(model=path.name, animation=animation["name"], frame=sound["frame"]))

    for site in trace["placements"]:
        if "zone" in site:
            zone = site["zone"].split("_", 1)[-1]
            for day in ("DAY", "NGT"):
                for mode in ("STD", "THR", "FGT"):
                    reference(f"script:MUSIC.DAT/{zone}_{day}_{mode}", site)
        if "sound" in site:
            sound_reference(site["sound"], site)
        if "particle" in site:
            reference("script:PARTICLEFX.DAT/" + site["particle"].removesuffix(".PFX"), site)
        if "item" in site:
            reference("script:" + site["item"], site)

    return dict(cases={k: v for k, v in trace.items() if k != "placements"}, files=missing,
                voiceTables=voice_tables(rows, missing), audioSites=audio_sites(rows, losses),
                materialTextures=material_usage(rows, losses))


def audio_sites(rows, losses):
    """Match literal calls through the requested SFX definition or output block."""
    names = {}
    for loss in losses:
        source = loss["source"]
        if (loss["kind"] == "script_binding" and source.startswith("script:SFX.DAT/")
                and loss["reason"].startswith("missing resource: ") and source in rows):
            names.setdefault(source, set()).add(loss["reason"].removeprefix("missing resource: "))
        elif loss["kind"] == "voice" and source.startswith("ou:") and source in rows:
            # Match the extension rule used by media.cpp for output messages.
            name = rows[source]["data"]["audio"].upper()
            if name:
                names[source] = {name if name.endswith((".WAV", ".OGG")) else name + ".WAV"}

    sites = {}
    for key, row in rows.items():
        if not key.startswith("script:") or "/" in key:
            continue
        for event in row["data"].get("events", []):
            call = event.get("call")
            args = event.get("args", [])
            if call == "AI_OUTPUT" and len(args) == 3:
                prefix = "ou:"
            elif (call == "SND_PLAY" and len(args) == 1) or (call == "SND_PLAY3D" and len(args) == 2):
                prefix = "script:SFX.DAT/"
            else:
                continue
            literal = re.fullmatch(r'"(\w+)"', args[-1])
            if not literal:
                continue
            source = prefix + literal[1].upper()
            if prefix == "ou:" and source not in row["links"]:
                continue
            for name in names.get(source, ()):
                sites.setdefault(name, []).append(dict(script=key, pc=event["pc"], when=event["when"],
                                                       call=call, source=source))
    return sites


def client_failures(rows, losses, lines):
    """Match Classic zSpy diagnostics to candidate script sites, never to individual executions."""
    spawns, routes, meshes = {}, {}, {}
    default_failures = []
    waves, models, textures, music = {}, {}, {}, {}
    spawn = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ U:\s+SPAWN: Spawnpoint (\w+) not found\. "
                       r"Npc (\w+) cannot be spawned\. \.{4} <oSpawn\.cpp,#\d+>$")
    route = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ U:\s+NPC: No Route found :.*?\\\s+(\w+) "
                       r"\((\w+)\) \.{4} <oNpc_Move\.cpp,#\d+>$")
    mesh = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ D:\s+z3d\(zCMesh::Load\): Could not load Mesh: "
                      r"([\w.-]+\.3ds) \.{4} <zMesh\.cpp,#\d+>$", re.IGNORECASE)
    progressive = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ D:\s+zProgMeshProto\(::Load\): Could not load Mesh: "
                             r"([\w.-]+\.3ds) \.{4} <zProgMeshProto\.cpp,#\d+>$", re.IGNORECASE)
    wave = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ C:\s+zSndMSS\.h\(zCWaveData::zCWaveData\): "
                      r"Wave not found: ([\w.-]+\.wav) \.{4} <zSndMSS\.cpp,#\d+>$", re.IGNORECASE)
    model = re.compile(r"^-\d+-\s+\d+:\d+ Fault:\s+\d+ D:\s+zModel\(zCModelProto::LoadModelScript\): "
                       r"MDS not found: ([\w.-]+\.mds) \.{4} <zModelProto\.cpp,#\d+>$", re.IGNORECASE)
    texture = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ D:\s+Texture not found '([\w.-]+\.tga)', "
                         r"using default-texture \.{4} <zTexture\.cpp,#\d+>$", re.IGNORECASE)
    default_texture = re.compile(r"^-\d+-\s+\d+:\d+ Fatal:\s*-1 D:\s+Default Texture '([\w.-]+\.tga)' "
                                 r"not found! \.{4} <zTexture\.cpp,#\d+>$", re.IGNORECASE)
    segment = re.compile(r"^-\d+-\s+\d+:\d+ Warn:\s+\d+ C:\s+zCMusicSys_DirectMusic :: LoadThemeByScript\(\): "
                         r"could not load segment: ([\w.-]+\.sgt), using default segment \.{4} <zMusic_DM\.cpp,#\d+>$",
                         re.IGNORECASE)
    loaders = ((wave, waves), (model, models), (texture, textures), (segment, music))
    for number, line in enumerate(lines, 1):
        line = line.strip()
        if hit := default_texture.fullmatch(line):
            default_failures.append(dict(file=hit[1].upper(), line=number))
        elif hit := spawn.fullmatch(line):
            point, actor = (value.upper() for value in hit.groups())
            record = spawns.setdefault((point, actor), dict(point=point, npc=actor, lines=[], sites=[]))
            record["lines"].append(number)
        elif hit := route.fullmatch(line):
            actor, point = (value.upper() for value in hit.groups())
            record = routes.setdefault((actor, point), dict(npc=actor, point=point, lines=[], sites=[]))
            record["lines"].append(number)
        elif hit := mesh.fullmatch(line) or progressive.fullmatch(line):
            name = hit[1].upper()
            record = meshes.setdefault(name, dict(mesh=name, lines=[], sites=[]))
            record["lines"].append(number)
        else:
            for pattern, group in loaders:
                if hit := pattern.fullmatch(line):
                    name = hit[1].upper()
                    record = group.setdefault(name, dict(file=name, lines=[], sources=[]))
                    record["lines"].append(number)
                    break
    if not default_failures and not spawns and not routes and not meshes and not any(group for _, group in loaders):
        raise ValueError("no supported client failures in log")

    bindings = {(loss["source"], loss["reason"]) for loss in losses if loss["kind"] == "script_binding"}
    # zSpy gives elapsed session time, not the game clock. Keep all
    # matching schedule entries, even if they share one destination.
    for (actor, point), record in routes.items():
        npc = rows.get("script:" + actor)
        if not npc or npc["kind"] != "npc":
            continue
        for source in daily_routines(rows, npc):
            if (source, "unresolved waypoint: " + point) not in bindings:
                continue
            for event in rows[source]["data"].get("events", []):
                args = event.get("args", [])
                if (event.get("call", "").startswith("TA_") and len(args) == 5
                        and (event.get("requestedWaypoint") == point if "requestedWaypoint" in event
                             else args[-1].upper() == '"' + point + '"')):
                    record["sites"].append(dict(script=source, pc=event["pc"], activity=event["call"],
                                                hours=args[:4]))
    for source, reason in sorted(bindings):
        if not reason.startswith("missing resource: "):
            continue
        name = reason.removeprefix("missing resource: ")
        for _, group in loaders:
            if name in group:
                group[name]["sources"].append(source)
    if waves:
        wave_sources = {}
        for name, wave_record in waves.items():
            for source in wave_record["sources"]:
                wave_sources.setdefault(source, []).append(name)
        for name, sites in audio_sites(rows, losses).items():
            if name in waves:
                waves[name]["sites"] = sites
        for key, row in rows.items():
            if not key.startswith("script:VISUALFX.DAT/"):
                continue
            for symbol, event in effect_sounds(row):
                source = "script:SFX.DAT/" + symbol
                for name in wave_sources.get(source, ()):
                    waves[name].setdefault("effects", []).append(
                        dict(script=key, pc=event["pc"], field=event["target"], source=source))
    for name, key, _ in missing_materials(rows, losses):
        if name in textures:
            textures[name].setdefault("materials", []).append(key)
    # Classic names the replacement role, not the file it actually loaded.
    # Scan even scripts without a loss: older imports omitted trail and mark bindings.
    if textures or music:
        missing_payloads = {loss["source"] for loss in losses if loss["reason"].startswith("missing payload ")}
        for group, kind, candidates in ((textures, "texture", DEFAULT_TEXTURE_KEYS),
                                        (music, "music", ("music:DEFAULT.SGT",))):
            candidate = next((key for key in candidates if key in rows and rows[key]["kind"] == kind
                              and rows[key]["path"] and key not in missing_payloads), None)
            for record in group.values():
                record.update(defaultCandidate=candidate, sites=[])
        for source, row in sorted(rows.items()):
            for event in row["data"].get("events", []):
                field = event.get("target")
                if field in PARTICLE_TEXTURE_FIELDS:
                    group = textures
                elif field == "C_MUSICTHEME.FILE":
                    group = music
                else:
                    continue
                value = event["value"]
                if not (value.startswith('"') and value.endswith('"')):
                    continue
                name = re.split(r"[/\\]", value[1:-1].upper())[-1]
                if name in group:
                    record = group[name]
                    site = dict(script=source, pc=event["pc"], field=field, reported=source in record["sources"],
                                scriptLinksDefault=record["defaultCandidate"] in row["links"])
                    for annotation in ("fallbackTextureCandidate", "fallbackSegmentCandidate"):
                        if annotation in event:
                            site[annotation] = event[annotation]
                    record["sites"].append(site)
    for source in sorted({key for key, _ in bindings if key in rows}):
        for event in rows[source]["data"].get("events", []):
            args = event.get("args", [])
            if event.get("call") == "WLD_INSERTNPC" and len(args) == 2 and "routinePoint" not in event:
                actor, point = args[0].upper(), args[1].upper()
                if point.startswith('"') and point.endswith('"'):
                    name = event.get("requestedWaypoint", point[1:-1])
                    match = spawns.get((name, actor))
                    if match and (source, "unresolved waypoint: " + name) in bindings:
                        match["sites"].append(dict(script=source, pc=event["pc"]))
            if event.get("target") in ("C_PARTICLEFX.SHPMESH_S", "C_ITEM.VISUAL", "C_ITEM.VISUAL_CHANGE"):
                value = event["value"].upper()
                if value.startswith('"') and value.endswith('"'):
                    name = value[1:-1]
                    resource = name.removesuffix(".3DS") + ".MRM"
                    if name in meshes and (source, "missing resource: " + resource) in bindings:
                        meshes[name]["sites"].append(dict(script=source, pc=event["pc"], resource=resource))
    return dict(spawns=list(spawns.values()), routes=list(routes.values()), meshes=list(meshes.values()),
                waves=list(waves.values()), models=list(models.values()), textures=list(textures.values()),
                music=list(music.values()), defaultTextureFailures=default_failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("import", "check", "select", "usage", "client", "sources"):
        command = commands.add_parser(name)
        if name in ("import", "usage"):
            command.add_argument("tool", type=Path)
        if name in ("import", "sources"):
            command.add_argument("install", type=Path)
        command.add_argument("directory", type=Path)
        if name == "client":
            command.add_argument("log", type=Path)
        if name == "select":
            command.add_argument("key")
    args = parser.parse_args()
    root = args.directory
    report_path = root / "audit.json"
    if args.command == "import":
        root.mkdir(mode=0o700)
        for action, folder in (("package", "sample"), ("scan", "base")):
            (root / folder).mkdir()
            subprocess.run([args.tool.resolve(), action, args.install, root / folder],
                           check=True, stdout=sys.stderr)
        rows, report = inspect(root)
        with report_path.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
    else:
        expected = json.loads(report_path.read_bytes())
        rows, report = inspect(root)
        # Compare legacy audits against the raw graph, then serve the same
        # corrected projection as a new import without rewriting their files.
        stored = report.copy()
        if "exchangeCorrections" not in expected:
            del stored["exchangeCorrections"]
        if "spawnCorrections" not in expected:
            del stored["spawnCorrections"]
            edits = stored.pop("routineCorrections")
            if "routineCorrections" in expected:
                stored["routineCorrections"] = [
                    {k: v for k, v in edit.items() if k != "siteHash"}
                    for edit in edits if edit["siteHash"] in ORIGINAL_ROUTINE_EDITS
                ]
        if stored != expected:
            raise ValueError("catalog, payloads or coverage differ from import")
        if args.command in ("check", "sources") and "examples" not in report:
            raise ValueError("sample queries failed, see audit.json")
        if args.command == "sources":
            names = source_names(args.install, rows)
            print(json.dumps(check_sources(root / "base", names, rows, report["losses"])))
            return 0
        if args.command == "client":
            with args.log.open(encoding="cp1251", errors="replace") as log:
                print(json.dumps(client_failures(rows, report["losses"], log)))
            return 0
        if args.command == "usage":
            base = root / "base"
            trace = json.loads(subprocess.check_output([args.tool.resolve(), "sound-usage", base]))
            print(json.dumps(resource_usage(base, rows, report["losses"], trace)))
            return 0
        if args.command == "select":
            print(json.dumps(select(rows, args.key)))
            return 0
    print(json.dumps(dict(ready=False, graph=report["graph"], counts=report["counts"],
                          correctedCalls=sum(len(report[k]) for k in
                                             ("routineCorrections", "spawnCorrections", "exchangeCorrections")),
                          missingBindings=binding_summary(rows, report["losses"]),
                          losses=Counter(r["kind"] for r in report["losses"]))))
    return 2 if args.command == "import" else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (struct.error, OSError, ValueError, KeyError, TypeError, IndexError, subprocess.CalledProcessError) as error:
        sys.exit(f"Gothic I audit failed: {error}")
