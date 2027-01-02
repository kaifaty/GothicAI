"""Audit one Genome installation into a private SDK evidence directory."""

from collections import Counter, defaultdict
from contextlib import closing, ExitStack
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import sqlite3

from actor import parse_actor
from pak import Member, index
from quest import catalog_story, voice_links
from routines import POINT, named_targets, selection
from visuals import motion_index, visual_refs
from world import catalog_entities


# Units here are active files. Semantic records, including individual entities
# and translations, are counted separately from their backing files.
TYPES = {
    "world": "wrl wrldat wrldatasc prj prjdat", "sector": "sec secdat",
    "terrain": "lrgeo lrgeodat", "region": "lrent lrentdat node", "navigation": "xnav",
    "template_file": "tple lrtpl lrtpldat lrtpldatasc", "collision": "xnvmsh",
    "mesh": "xcmsh xlmsh spt", "material": "xshmat", "texture": "ximg tga dds xlmp",
    "actor": "xact", "motion": "xmot", "lip": "xlip", "effect": "efm fx bfx",
    "animation_set": "ams", "story_file": "info quest", "video": "bik",
    "interface": "res thm", "font": "ttf otf", "support": "ini txt dat db dbdat wks wksdat g3ws smp mul igl",
    "sound": "wav ogg",
}
SUFFIXES = {"." + suffix: kind for kind, group in TYPES.items() for suffix in group.split()}


def category(path, archive):
    family = archive.stem.lower()
    if path.endswith((".ttf", ".otf")):
        return "font"
    if family == "gui":
        return "interface"
    if family == "music":
        return "music"
    if family.startswith("speech_") and path.endswith(".ogg"):
        return "voice"
    return SUFFIXES.get(PurePosixPath(path).suffix, "unknown")


def discover(data, balance, loss):
    files = {}
    conflicts = set()

    def put(path, member):
        if path in files or path in conflicts:
            if path in files:
                first = files.pop(path)
                loss(first.archive.name, f"Conflicting member {path}", category(path, first.archive))
            conflicts.add(path)
            loss(member.archive.name, f"Conflicting member {path}", category(path, member.archive))
        else:
            files[path] = member

    families = set()
    for path in sorted(data.rglob("*")):
        name = path.relative_to(data).as_posix()
        if path.is_symlink():
            loss(name, "Symlink outside the regular file profile", "unknown")
        elif path.is_file():
            if path.parent == data and re.fullmatch(r"\.(pak|cpt|mod|nod|[pcmn][0-9]{2})", path.suffix.lower()):
                families.add(path.stem.lower())
            else:
                size = path.stat().st_size
                put(name.lower(), Member(path, name, 0, size, size, 0, False))
    for family in sorted(families):
        try:
            active = index(data, family, balance=balance)
        except (ValueError, OSError) as exc:
            loss(family, f"Unreadable archive family: {exc}")
            continue
        if not active:
            loss(family, "No active base archive or members for this family")
        for path, member in active.items():
            put(path, member)
    return files


def encode(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)


def routine_counts(fields):
    for category in ("routine_target", "routine_work_fallback"):
        rows = fields.get(category + "s")
        if rows:
            yield category, sum(len(roles) for roles in rows.values())


def components(kind, fields):
    """Count nested records separately from their file or entity."""
    if kind in ("template", "placement"):
        for component in set(fields["classes"]):
            yield kind + "." + component, 1
        yield "routine", len(fields.get("routines", ()))
        yield from routine_counts(fields)
        yield "shape", len(fields.get("shapes", ()))
        inventory = fields.get("inventory", {})
        for group in ("stacks", "slots"):
            yield group, len(inventory.get(group, ()))
    elif kind == "region" and "layer" in fields:
        yield "region." + fields["layer"], 1
    elif kind == "motion":
        yield "event", len(fields.get("events", ()))
        yield "channel", fields.get("channels", 0)
    elif kind == "actor":
        yield "skeleton", int(bool(fields.get("bones")))
    elif kind == "info":
        yield "script_row", len(fields.get("script", ()))
    elif kind == "quest":
        yield "journal_topic", int(bool(fields["fields"].get("logtopic")))


class Catalog:
    def __init__(self, db):
        self.db = db
        self.found = Counter()
        self.written = Counter()
        self.names = defaultdict(list)
        self.basenames = defaultdict(list)
        self.types = {}
        self.rigs = {}
        self.vertices = {}
        self.navigators = []
        self.routine_cores = set()
        self.clips = {}
        db.executescript("""
            CREATE TABLE records(category TEXT, key TEXT, source TEXT, fields TEXT, PRIMARY KEY(category,key));
            CREATE TABLE links(category TEXT, key TEXT, relation TEXT, target TEXT, destination TEXT);
            CREATE TABLE duplicates(category TEXT, key TEXT, PRIMARY KEY(category,key));
            CREATE TABLE losses(source TEXT, reason TEXT, category TEXT, missing INTEGER);
            CREATE TABLE payloads(path TEXT PRIMARY KEY, offset INTEGER, stored INTEGER,
                                  size INTEGER, compression INTEGER, digest TEXT);
            CREATE TABLE profile(version TEXT, language TEXT, balance INTEGER, reference INTEGER);
        """)

    def loss(self, source, reason, category=None, count=1):
        if category:
            self.found[category] += count
        self.db.execute("INSERT INTO losses VALUES(?,?,?,?)", (source, reason, category, count if category else 0))

    def link(self, category, key, target, destination, relation):
        self.db.execute("INSERT INTO links VALUES(?,?,?,?,?)", (category, key, relation, target, destination))

    def add(self, category, key, path, fields):
        for label, amount in components(category, fields):
            self.found[label] += amount
        try:
            self.db.execute("INSERT INTO records VALUES(?,?,?,?)", (category, key, path, encode(fields)))
        except sqlite3.IntegrityError:
            self.db.execute("INSERT OR IGNORE INTO duplicates VALUES(?,?)", (category, key))
            self.loss(path, f"Duplicate {category} identity {key}", category)
            return False
        self.found[category] += 1
        self.written[category] += 1
        for label, amount in components(category, fields):
            self.written[label] += amount
        return True

    def resource(self, kind, key, relation, reference):
        path = reference.replace("\\", "/").lower()
        if "/" not in path or path not in self.types:
            candidates = self.basenames[path] if "/" not in path else []
            if len(candidates) == 1:
                path = candidates[0]
            else:
                self.link(kind, key, "ambiguous" if candidates else "missing", path, relation)
                return
        self.link(kind, key, self.types[path], path, relation)

    def entity(self, kind, key, path, fields):
        if not self.add(kind, key, path, fields):
            return
        if kind == "placement" and "gCNPC_PS" in fields["classes"] and fields.get("routines"):
            self.navigators.append(key)
            self.routine_cores.add(key[:32])
            self.routine_cores.update(guid[:32] for _, target, guid in fields.get("references", ())
                                      if target == "placement")
        if fields.get("parent"):
            self.link(kind, key, kind, fields["parent"], "parent")
        if fields.get("creator"):
            self.link(kind, key, "template", fields["creator"], "creator")
        for relation, target, guid in fields.get("references", ()):
            self.link(kind, key, target, guid, relation)
        if fields.get("name"):
            if kind == "placement" and "gCNPC_PS" in fields["classes"]:
                self.names["npc", fields["name"]].append(key)
            if (kind == "template" and "gCItem_PS" in fields["classes"]
                    and not (fields["helper"] or fields["deleted"] or fields["creator"])):
                self.names["item", fields["name"]].append(key)
        if fields.get("mesh"):
            self.resource(kind, key, "mesh", fields["mesh"])
        for slot, filename, _, _ in fields.get("slots", ()):
            if filename:
                self.resource(kind, key, "actor." + slot, re.sub(r"(?i)\.fxa$", ".xact", filename))
        for shape in fields.get("shapes", ()):
            if shape.get("file"):
                self.resource(kind, key, "collision", shape["file"])

    def inspect(self, path, raw, fields):
        kind = self.types[path]
        if path.endswith((".node", ".lrentdat", ".tple")):
            for category, key, entity in catalog_entities(path, raw, self.loss, fields):
                self.entity(category, key, path, entity)
        elif kind == "actor":
            actor = parse_actor(raw)
            fields["bones"] = actor["bones"]
            self.vertices[path] = fields["vertices"] = actor["vertices"]
            self.rigs[path] = {node["name"] for node in actor["bones"]}
            for material in actor["materials"]:
                self.resource(kind, path, "material", material)
        elif kind == "motion":
            fields.update(motion_index(raw))
            self.clips[path] = frozenset(fields["bones"])
        elif kind in ("mesh", "material"):
            for relation, target in visual_refs(path, raw):
                self.resource(kind, path, relation, target)
        elif kind == "unknown":
            self.loss(path, "Unclassified file type")

    def pack(self, files, stream):
        for path, member in files.items():
            self.types[path] = category(path, member.archive)
            self.basenames[path.rsplit("/", 1)[-1]].append(path)
        with ExitStack() as stack:
            archives = {}
            for path, member in sorted(files.items()):
                kind = self.types[path]
                try:
                    if member.stored == 0:
                        stored = b""
                    elif member.offset == 0:
                        stored = member.archive.read_bytes()
                    else:
                        if member.archive not in archives:
                            archives[member.archive] = stack.enter_context(member.archive.open("rb"))
                        source = archives[member.archive]
                        source.seek(member.offset)
                        stored = source.read(member.stored)
                    raw = member.decode(stored)
                except (ValueError, OSError) as exc:
                    self.loss(path, str(exc), kind)
                    continue
                self.db.execute("INSERT INTO payloads VALUES(?,?,?,?,?,?)",
                                (path, stream.tell(), len(stored), len(raw), member.compression,
                                 hashlib.sha256(raw).hexdigest()))
                stream.write(stored)
                fields = dict(archive=member.archive.name, member=member.name)
                if kind in ("voice", "lip"):
                    fields["language"] = member.archive.stem.partition("_")[2]
                try:
                    self.inspect(path, raw, fields)
                except ValueError as exc:
                    self.loss(path, str(exc))
                    fields["unparsed"] = True
                self.add(kind, path, path, fields)
                del stored, raw

    def bind_routines(self):
        # Wait for the last region before deciding whether a core is unique.
        if not self.navigators:
            return
        by_core = placement_cores(self.db, self.routine_cores)
        for key, in self.db.execute("SELECT key FROM duplicates WHERE category='placement'"):
            by_core[key[:32]] = None
        for key in self.navigators:
            row = self.db.execute("SELECT fields FROM records WHERE category='placement' AND key=?", (key,))
            fields = json.loads(row.fetchone()[0])
            targets, fallbacks = named_targets(fields, by_core)
            if targets:
                fields["routine_targets"] = targets
                if fallbacks:
                    fields["routine_work_fallbacks"] = fallbacks
                self.db.execute("UPDATE records SET fields=? WHERE category='placement' AND key=?",
                                (encode(fields), key))
                for category, count in routine_counts(fields):
                    self.found[category] += count
                    self.written[category] += count

    def bind(self, files):
        self.bind_routines()
        # Prefer a skeleton-only actor, then the smallest compatible hierarchy.
        rigs = sorted(self.rigs, key=lambda path: (self.vertices[path] != 0, len(self.rigs[path]), path))
        for path, bones in self.clips.items():
            if not bones:
                continue
            rig = next((name for name in rigs if bones <= self.rigs[name]), None)
            if rig:
                self.link("motion", path, "actor", rig, "compatible")
            else:
                self.loss(path, "No compatible actor for all keyed channels")
        catalog_story(files, self.add, self.link, self.loss)
        texts = (r[0] for r in self.db.execute("SELECT key FROM records WHERE category='text'"))
        voices = (p for p, k in self.types.items() if k in ("voice", "lip"))
        for key, path in voice_links(voices, texts):
            self.link("text", key, self.types[path], path, "voice-candidate")
        for kind, key, encoded in self.db.execute("SELECT category,key,fields FROM records WHERE category IN ('quest','info')"):
            fields = json.loads(encoded)["fields"]
            delivery = "item" if fields.get("type") == "0" else "npc"
            for field, role in (("owner", "npc"), ("destinationentity", "npc"), ("deliveryentities", delivery)):
                for name in fields.get(field, "").split(";"):
                    if not name:
                        continue
                    matches = self.names[role, name]
                    if len(matches) == 1:
                        self.link(kind, key, "placement" if role == "npc" else "template", matches[0], field)
                    else:
                        self.link(kind, key, "ambiguous" if matches else "missing", name, field)
        self.db.executescript("""
            CREATE INDEX outgoing ON links(category,key);
            CREATE INDEX incoming ON links(target,destination);
            UPDATE links SET target='ambiguous' WHERE (target,destination) IN (SELECT category,key FROM duplicates);
            INSERT INTO losses
                SELECT r.source, r.category || ' ' || r.key || ' ' || l.relation || ' -> ' ||
                       l.target || ' ' || l.destination, NULL, 0
                FROM links l JOIN records r USING(category,key)
                LEFT JOIN records t ON t.category=l.target AND t.key=l.destination
                WHERE t.key IS NULL;
        """)


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(chunk)
    return result.hexdigest()


REFERENCE_VERSION = "1.75.14"
# Active, language-independent archives of the full international Community Patch.
REFERENCE_ARCHIVES = {
    "_compiledanimation.pak": "3f08357946fdd9932b5bf99aa8ef7ade9a4f24e030356f1415a4a297a1019281",
    "_compiledimage.pak": "73ec30209f6dda901986257f0bcb8bec61259cb0e4c05b2a0460bcc9d2db4d8a",
    "_compiledmaterial.pak": "fed8e05a07ef06b9d3dd9e061b168fa363ac4b90f7643e29c8042fd76f2ec615",
    "_compiledmesh.p00": "6e9ca3de41a1c866194d7bfbed6dd17b4ecaaea0a1404d924e8c31115d8ca9f2",
    "_compiledmesh.pak": "057f969522acc0863052eb0f0c832e53e626329af10339352026f0b02bb106fa",
    "_compiledphysic.pak": "1a33e89fdb5bc9f80df5f14448b72699c4d49df1a2f5253abccbdc28746de6c8",
    "_intern.pak": "6acd54ca7af6040aa282b542c6390ab42efbb5829335817efc3aa9aeef8a44bd",
    "gui.pak": "183d27234f9910a96f0078f9fcffbd453c8d05e2c91ed405bfcf590d0167005e",
    "infos.pak": "50dafdaca9a6bd78c5fffcb193577c2275ceb99e22d1023a2efabb7a485a0dde",
    "library.pak": "2a56f90a9c4c0d86aacd520dc6a4241301f94a4ca08e6916851d5cf57dfa46c7",
    "lightmaps.pak": "76f8bcbe530ee87979bb40c96be34f457f54749c30e643e24da726d62e742305",
    "materials.pak": "196ccc8e27b541791802a9a6df11e1ca23d3c8096b1113af0eb6a07d5894c988",
    "music.p00": "4ebb91d2e2e64c0e0b9202d851ae8fb04f9b173d24d6573335054cdc402c0391",
    "music.pak": "10135b1e639f7c1f34d763f08355050833a72cb724656a0318a9a432ac31fca4",
    "projects_compiled.p00": "232fdc71107dbc9c52c0cfe9001e0ec2ad3e08d5998a94c203593d42c2bed751",
    "projects_compiled.pak": "8fe5e3f5810f3648e527fe275a5ff45089b8fa91e1a90ed4b019fa97fffd2307",
    "quests.pak": "118e0fee68afff604263e16fed5d944d59a83afeb74cbac32e35ef4975799f0e",
    "sound.pak": "c4f8528b8c5e585a5a341c813e42a82dd95d55fffb46745eca2948a0b8e38ebe",
    "speedtrees.pak": "2e5d44b317a8828d671487c1e82781808fc1e75abffde6373ddf4b6fffa229f5",
    "strings.pak": "e4047ea8cc865701c78001411a8af2f16b7af05131763e577312a6b3b45f65dd",
    "templates.pak": "06d6cbce8ca5b363e12ed597dd4dd93131712f02ce6e46cbaf9f13dc46406034",
    "workspace.pak": "c06798a532ed0742c19f6ba7a2bf361e84ac86f2473c4f16d227d40a0ec999dd",
}


def check_source(data, version, balance):
    """Use the verified edition by default. Keep named comparison inputs distinct."""
    if not version.strip() or version != version.strip():
        raise ValueError("Expected a source edition")
    if version != REFERENCE_VERSION:
        return False
    files = {}
    for path in data.rglob("*"):
        if path.is_dir() and not path.is_symlink():
            continue
        name = path.name.lower()
        suffix = path.suffix.lower()
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"Expected regular Community Patch files: {name}")
        if suffix == ".bik":
            continue
        if path.parent != data:
            raise ValueError(f"Unexpected loose file for Community Patch {REFERENCE_VERSION}: {name}")
        if suffix == ".cpt" or re.fullmatch(r"speech_[a-z_]+\.(pak|p00)", name):
            continue
        if name not in REFERENCE_ARCHIVES:
            raise ValueError(f"Unexpected file for Community Patch {REFERENCE_VERSION}: {name}")
        if name in files:
            raise ValueError(f"Ambiguous source archive {name}")
        files[name] = path
    for name, checksum in REFERENCE_ARCHIVES.items():
        path = files.get(name)
        if not path or digest(path) != checksum:
            raise ValueError(f"Expected Community Patch {REFERENCE_VERSION} archive {name}")
    return not balance


ASSETS = {"catalog.sqlite": "genome.catalog.v2", "payloads.bin": "genome.members.v1"}


def manifest(root):
    resources = [dict(id="gothic3:" + name, path=name, codec=codec, sha256=digest(root / name))
                 for name, codec in ASSETS.items()]
    extension = dict(id="gothic3:audit", version=1, required=False, resources=[r["id"] for r in resources])
    return dict(schema=1, coordinates="right-handed-y-up-cm", locales=[], resources=resources,
                templates=[], instances=[], extensions=[extension])


def open_catalog(output, validate):
    root = output / "evidence"
    if root.is_symlink():
        raise ValueError("Invalid catalogue directory")
    data = validate(root)
    expected = [("gothic3:" + name, name, codec) for name, codec in ASSETS.items()]
    if ([(r["id"], r["path"], r["codec"]) for r in data["resources"]] != expected
            or data["extensions"] != [dict(id="gothic3:audit", version=1, required=False,
                                           resources=[r[0] for r in expected])]):
        raise ValueError("Expected a Gothic III audit package")
    return sqlite3.connect((root / "catalog.sqlite").resolve().as_uri() + "?mode=ro&immutable=1", uri=True)


def _creator(key, headers, duplicates):
    """Follow explicit template references without substituting a helper or a name match."""
    if not key:
        return "no_creator", None
    seen = set()
    while key:
        if key in seen:
            return "cycle", None
        seen.add(key)
        if ("template", key) in duplicates:
            return "duplicate", None
        header = headers.get(key)
        if not header:
            return "missing", None
        if header["deleted"]:
            return "deleted", None
        if header["helper"]:
            return "helper", None
        key = header["creator"]
    if "gCNPC_PS" not in header["classes"] or "gCNavigation_PS" not in header["classes"]:
        return "no_npc_navigation", None
    return ("direct" if len(seen) == 1 else "linked"), header


def _compare_point(owner, template, slots, role, index, guid):
    if template is None:
        return "unavailable"
    if index is None:
        # A start point is separate from the corresponding named list entry.
        name = owner.get("properties", {}).get("Routine")
        if not name or name != template.get("properties", {}).get("Routine"):
            return "unmatched_routine"
    else:
        names = owner.get("routines", [])
        other = template.get("routines", [])
        if index >= len(names) or not names[index] or names[index] not in other:
            return "unmatched_routine"
        name = names[index]
        if names.count(name) != 1 or other.count(name) != 1:
            return "ambiguous_routine"
        index = other.index(name)
    values = slots.get((template["guid"], role, index), ())
    if not values:
        return "missing_point"
    if len(values) != 1:
        return "ambiguous_point"
    if values[0] == guid:
        return "same"
    return "counter_mismatch" if values[0][:32] == guid[:32] else "different"


def _npc_templates(sources, duplicates, placements, slots, frequent):
    owners, resolved, unresolved = Counter(), Counter(), Counter()
    top_three = Counter()
    for key, points in placements.items():
        owner = sources["placement"][key]
        if "gCNPC_PS" not in owner["classes"]:
            continue
        if ("placement", key) in duplicates:
            status, template = "duplicate", None
        else:
            status, template = _creator(owner["creator"], sources["template"], duplicates)
        owners[status] += 1
        for role, index, guid, found in points:
            result = _compare_point(owner, template, slots, role, index, guid)
            if found:
                resolved[result] += 1
            else:
                unresolved[result] += 1
                if guid in frequent:
                    top_three[result] += 1
    return dict(owners=owners, resolved=resolved, unresolved=unresolved, top_three=top_three)


def placement_cores(db, cores):
    candidates = {}
    if not cores:
        return candidates
    for key, in db.execute("SELECT key FROM records WHERE category='placement'"):
        core = key[:32]
        if core in cores:
            candidates[core] = None if core in candidates else key
    return candidates


def routine_points(db, sources):
    """Explain navigation misses without changing the source links."""
    rows = db.execute("""
        SELECT l.category,l.key,l.relation,l.destination,l.target,t.key
        FROM links l LEFT JOIN records t ON t.category=l.target AND t.key=l.destination
        WHERE l.target IN ('placement','ambiguous') AND l.relation GLOB 'gCNavigation_PS.*Point*'
    """)
    counts = dict(placement=Counter(), template=Counter())
    starts = {}
    defaults = set()
    missing = []
    placements = defaultdict(list)
    slots = defaultdict(list)
    for kind, owner, relation, guid, target, resolved in rows:
        match = POINT.fullmatch(relation)
        if not match:
            continue
        # bind() labels both template and placement collisions as ambiguous.
        # A local template proxy must never supply a world routine point.
        if target == "ambiguous" and [relation, "placement", guid] not in sources[kind][owner]["references"]:
            continue
        role, plural, index = match.groups()
        index = int(index or 0) if plural else None
        if kind == "template":
            defaults.add((role, guid))
            slots[owner, role, index].append(guid)
        else:
            placements[owner].append((role, index, guid, bool(resolved)))
        if resolved:
            counts[kind]["exact"] += 1
            if not plural:
                starts[kind, owner, role] = guid
        elif target == "ambiguous":
            counts[kind]["ambiguous"] += 1
        else:
            missing.append((kind, owner, role, index, guid))

    # Keep full archive IDs for the loss report. Index the 16-byte cores
    # separately for the CP lookup, retaining collisions as ambiguous.
    cores = {guid[:32] for *_, guid in missing}
    owners = sources["placement"]
    replay = any("Species" in owner.get("properties", {}) for owner in owners.values())
    if replay:
        cores.update(key[:32] for key in owners)
        cores.update(guid[:32] for points in placements.values() for _, _, guid, _ in points)
    candidates = placement_cores(db, cores)
    frequencies = Counter()
    for kind, owner, role, index, guid in missing:
        frequencies[guid] += 1
        if guid[:32] not in candidates:
            repeated = kind == "placement" and (role, guid) in defaults
            counts[kind]["also_in_template" if repeated else "absent"] += 1
            continue
        if candidates[guid[:32]] is None:
            counts[kind]["multiple_counters"] += 1
            continue
        start = starts.get((kind, owner, role))
        if index is not None and start and start[:32] == guid[:32]:
            # Only compare the array entry for the uniquely named start routine.
            fields = sources[kind][owner]
            names = fields.get("routines", [])
            name = fields.get("properties", {}).get("Routine")
            if name and names.count(name) == 1 and names.index(name) == index:
                counts[kind]["start_counter_mismatch"] += 1
                continue
        counts[kind]["counter_mismatch"] += 1
    frequent = sorted(frequencies, key=lambda key: (-frequencies[key], key))[:3]
    duplicates = set(db.execute("SELECT category,key FROM duplicates"))
    if replay:
        for kind, key in duplicates:
            if kind == "placement":
                candidates[key[:32]] = None
        counts["selection"] = selection(owners, placements, candidates)
    return dict(**counts, npc_templates=_npc_templates(sources, duplicates, placements, slots, frequent),
                distinct_missing_ids=len(frequencies),
                top_three_occurrences=sum(frequencies[key] for key in frequent))


def reread(output, validate):
    root = output / "evidence"
    read = Counter()
    with closing(open_catalog(output, validate)) as db:
        with (root / "payloads.bin").open("rb") as stream:
            for path, offset, stored, size, compression, checksum in db.execute("SELECT * FROM payloads ORDER BY rowid"):
                if offset != stream.tell() or stored < 0 or size < 0 or compression not in (0, 2):
                    raise ValueError(f"Invalid member extent for {path}")
                member = Member(Path("payloads.bin"), path, offset, stored, size, compression, False)
                raw = member.decode(stream.read(stored))
                if len(raw) != size or hashlib.sha256(raw).hexdigest() != checksum:
                    raise ValueError(f"Damaged member {path}")
                del raw
            if stream.read(1):
                raise ValueError("Unindexed member bytes")
        sources = {"template": {}, "placement": {}}
        query = """SELECT r.category,r.source,r.fields,p.size FROM records r
                   LEFT JOIN payloads p ON p.path=r.source"""
        for kind, source, fields, size in db.execute(query):
            value = json.loads(fields)
            if size is None or not isinstance(value, dict):
                raise ValueError(f"Missing payload or fields for {source}")
            if kind in ("template", "placement"):
                start, end = value["span"]
                if not 0 <= start < end <= size:
                    raise ValueError(f"Invalid entity span in {source}")
                # Keep just the routing fields for the later link pass.
                if kind == "template" or "gCNavigation_PS" in value["classes"]:
                    sources[kind][value["guid"]] = {
                        k: value[k] for k in ("guid", "creator", "helper", "deleted", "classes",
                                              "routines", "properties", "references") if k in value}
            for label, amount in components(kind, value):
                read[label] += amount
            read[kind] += 1
        counts = {}
        for category, found, written in db.execute("SELECT * FROM counts"):
            actual = read.pop(category, 0)
            if actual != written or found < written:
                raise ValueError(f"Inconsistent catalogue counts for {category}")
            counts[category] = dict(found=found, written=written, reread=actual)
        if read:
            raise ValueError("Unaccounted catalogue records")
        cross, = db.execute("""SELECT count(*) FROM links l JOIN records a USING(category,key)
            JOIN records b ON b.category=l.target AND b.key=l.destination
            WHERE l.category='placement' AND l.target='placement' AND a.source!=b.source""").fetchone()
        missing = dict(db.execute("""SELECT l.relation,count(*) FROM links l LEFT JOIN records t
            ON t.category=l.target AND t.key=l.destination WHERE t.key IS NULL GROUP BY l.relation"""))
        total, = db.execute("SELECT count(*) FROM losses").fetchone()
        version, language, balance, reference = db.execute(
            "SELECT version,language,balance,reference FROM profile").fetchone()
        # A file inventory alone cannot certify semantic conversion. Keep the
        # evidence below the report, never at the root of a loadable base.
        return dict(status="incomplete", fingerprint=digest(root / "manifest.json"),
                    game="gothic3", version=version, language=language, balance=bool(balance),
                    reference=bool(reference),
                    categories=counts, cross_world_links=cross, routine_points=routine_points(db, sources),
                    unresolved=sum(missing.values()), unresolved_by_relation=missing, losses=total)


def audit(data, output, version, language, balance, validate):
    if not data.is_dir() or not language.strip():
        raise ValueError("Expected a Data directory, edition and language")
    reference = check_source(data, version, balance)
    root = output / "evidence"
    root.mkdir()
    with closing(sqlite3.connect(root / "catalog.sqlite")) as db:
        catalog = Catalog(db)
        db.execute("INSERT INTO profile VALUES(?,?,?,?)", (version, language, balance, reference))
        files = discover(data, balance, catalog.loss)
        if not any(path.endswith((".tple", ".lrentdat", ".node")) for path in files):
            raise ValueError("No Genome world or template members in Data")
        with (root / "payloads.bin").open("wb") as stream:
            catalog.pack(files, stream)
        catalog.bind(files)
        db.execute("CREATE TABLE counts(category TEXT PRIMARY KEY, found INTEGER, written INTEGER)")
        for kind in sorted(set(TYPES) | set(catalog.found) | {"template", "placement", "info", "quest", "text"}):
            db.execute("INSERT INTO counts VALUES(?,?,?)", (kind, catalog.found[kind], catalog.written[kind]))
            if not catalog.found[kind]:
                catalog.loss("Data", f"No records detected for {kind}")
        db.commit()
    (root / "manifest.json").write_text(encode(manifest(root)), encoding="utf-8")
    report = reread(output, validate)
    (output / "coverage.json").write_text(encode(report), encoding="utf-8")
    return report


def select(db, kind, name):
    if kind == "item":
        roots = []
        for key, fields in db.execute("SELECT key,fields FROM records WHERE category='template'"):
            row = json.loads(fields)
            if (row["name"] == name and "gCItem_PS" in row["classes"]
                    and not (row["helper"] or row["deleted"] or row["creator"])):
                roots.append(("template", key))
    elif kind == "animation":
        roots = [("motion", key) for key, in db.execute("SELECT key FROM records WHERE category='motion'")
                 if key == name.lower() or ("/" not in name and key.endswith("/" + name.lower()))]
    else:
        roots = [("quest", name)]
    if len(roots) != 1:
        raise ValueError(f"Expected one {kind}, found {len(roots)}")
    todo = list(roots)
    if kind == "quest":
        todo.extend(db.execute("""SELECT category,key FROM links WHERE target='quest'
                                AND destination=? AND relation='quest' AND category='info'""", (name,)))
        if len(todo) == 1:
            raise ValueError("Quest has no linked Infos")
    records = {}
    relations = {"item": {"mesh", "material", "texture"}, "animation": {"compatible"},
                 "quest": {"quest", "speech", "script", "logtopic", "logtext", "owner", "destinationentity", "deliveryentities"}}
    edges = []
    payloads = {}
    while todo:
        node = todo.pop()
        if node in records:
            continue
        row = db.execute("SELECT source,fields FROM records WHERE category=? AND key=?", node).fetchone()
        if not row:
            raise ValueError(f"Missing {node[0]} dependency {node[1]}")
        if db.execute("SELECT 1 FROM duplicates WHERE category=? AND key=?", node).fetchone():
            raise ValueError(f"Ambiguous {node[0]} dependency {node[1]}")
        source, fields = row
        fields = json.loads(fields)
        if (fields.get("unparsed") or (node[0] == "info" and "script" not in fields)
                or (node[0] == "text" and not any(fields.get("texts", ())))):
            raise ValueError(f"Incomplete dependency {source}")
        records[node] = dict(category=node[0], key=node[1], source=source, fields=fields)
        if source not in payloads:
            location = db.execute("SELECT offset,stored,size,compression,digest FROM payloads WHERE path=?", (source,)).fetchone()
            if not location:
                raise ValueError(f"Missing payload {source}")
            payloads[source] = dict(zip(("offset", "stored", "size", "compression", "sha256"), location))
        for label, target, key in db.execute("""SELECT relation,target,destination FROM links
                                             WHERE category=? AND key=? ORDER BY rowid""", node):
            if label in relations[kind]:
                edges.append([*node, label, target, key])
                todo.append((target, key))
    required = {"item": {"mesh", "material"}, "animation": {"actor"}, "quest": {"info", "placement", "text"}}
    if required[kind] - {node[0] for node in records}:
        raise ValueError(f"Incomplete {kind} dependency set")
    return dict(game="gothic3", records=list(records.values()), links=edges, payloads=payloads)
