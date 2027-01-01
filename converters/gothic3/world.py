"""Read Genome world entities and the corresponding template reference headers."""

import math
import struct


class Reader:
    def __init__(self, data, table=()):
        self.data = memoryview(data)
        self.table = table
        self.pos = 0

    def take(self, size):
        start = self.pos
        if size < 0 or start + size > len(self.data):
            raise ValueError(f"Truncated Genome record at {start}, need {size} bytes")
        self.pos += size
        return self.data[start:self.pos]

    def read(self, fmt):
        return struct.unpack("<" + fmt, self.take(struct.calcsize("<" + fmt)))

    def number(self, fmt="I"):
        return self.read(fmt)[0]

    def expect(self, fmt, expected):
        value = self.read(fmt) if isinstance(expected, tuple) else self.number(fmt)
        if value != expected:
            raise ValueError(f"Unexpected Genome field {value!r}, expected {expected!r} at {self.pos}")

    def text(self):
        index = self.number("H")
        if self.table is None:  # Older records store strings inline.
            return bytes(self.take(index)).decode("latin1")
        if index >= len(self.table):
            raise ValueError(f"Invalid Genome string reference {index}")
        return self.table[index]

    def floats(self, count):
        values = self.read(f"{count}f")
        if not all(map(math.isfinite, values)):
            raise ValueError("Non-finite Genome transform or shape")
        return values

    def finish(self):
        if self.pos != len(self.data):
            raise ValueError(f"Unexpected trailing bytes in Genome record at {self.pos}")


def genome(data):
    reader = Reader(data)
    reader.expect("8s", b"GENOMFLE")
    reader.expect("H", 1)
    end = reader.number()
    if end < reader.pos:
        raise ValueError(f"Invalid Genome string table offset {end}")
    payload = reader.take(end - reader.pos)
    reader.expect("I", 0xDEADBEEF)
    reader.expect("B", 1)
    table = [bytes(reader.take(reader.number("H"))).decode("latin1") for _ in range(reader.number())]
    reader.finish()
    return Reader(payload, table)


def _proxy(reader):
    reader.expect("H", 1)
    present = reader.number("B")
    if present == 0:
        return None
    guid = reader.take(20)
    if present != 1 or not any(guid):
        raise ValueError("Invalid Genome proxy reference")
    return guid.hex()


def _catalog_property(record, name, key, kind, value):
    # Keep only searchable attributes here. The entity's byte span retains
    # the complete class bodies, including properties with unknown codecs.
    if name in ("eCVisualMeshStatic_PS", "eCVisualMeshDynamic_PS", "eCSpeedTree_PS"):
        if key in ("ResourceFileName", "ResourceFilePath"):
            mesh = value.text()
            value.finish()
            if mesh and (key == "ResourceFileName" or not record.get("mesh")):
                record["mesh"] = mesh
            return
        if key == "MaterialSwitch":
            record["switch"] = value.number("i")
            value.finish()
            return

    if name == "gCNPC_PS" and key == "Species" and kind == "bTPropertyContainer<enum gESpecies>":
        value.expect("H", 1)
        species = value.number("I")
        value.finish()
        record.setdefault("properties", {})[key] = species
        return
    if name == "gCNavigation_PS" and kind == "bTObjArray<class bCString>" and key == "RoutineNames":
        record["routines"] = [value.text() for _ in range(value.number("xI"))]
        value.finish()
        return
    if kind == "bCString" and ((name == "gCNavigation_PS" and key == "Routine") or key.startswith("TreasureSet")):
        text = value.text()
        value.finish()
        if text:
            record.setdefault("properties", {})[key] = text
        return

    if kind in ("bTObjArray<class eCEntityProxy>", "bTObjArray<class eCTemplateEntityProxy>",
                "bTValArray<class bCPropertyID>"):
        count = value.number("xI")
        kind = kind.partition(" ")[-1][:-1]
    else:
        count = 1
    if kind not in ("eCEntityProxy", "eCTemplateEntityProxy", "bCPropertyID", "eCPropertySetProxy"):
        return
    # An inventory owner can be a child header of a multipart template.
    # Navigation points refer to placed world entities even in templates.
    category = "template" if kind == "eCTemplateEntityProxy" or (
        "helper" in record and kind == "eCEntityProxy") else "placement"
    if kind == "eCPropertySetProxy":
        value.expect("H", 1)
        if value.number("?"):
            value.text()
    for i in range(count):
        if kind == "bCPropertyID":
            identifier = value.take(20)
            # A property ID is not necessarily an entity reference. Only
            # the navigation component's named routine points are known.
            if not any(identifier) or name != "gCNavigation_PS" or key not in (
                    "WorkingPoint", "RelaxingPoint", "SleepingPoint",
                    "WorkingPoints", "RelaxingPoints", "SleepingPoints"):
                continue
            guid = identifier.hex()
        else:
            guid = _proxy(value)
        if guid:
            relation = f"{name}.{key}" if count == 1 else f"{name}.{key}[{i}]"
            record.setdefault("references", []).append((relation, category, guid))
    value.finish()


def _subclass(reader, record=None, report=None):
    reader.expect("6s", b"\x01\0\x01\x01\0\x01")
    name = reader.text()
    reader.expect("3s", b"\x01\0\0")
    version = reader.number("H")
    if version != 83 and (not report or version not in (1, 81, 82)):
        raise ValueError(f"Unsupported property object version {version}")
    reader.expect("H", version)
    body = Reader(reader.take(reader.number()), reader.table)
    if version == 1:
        body.text()
    if version <= 81:
        body.take(20)
    props = {}
    for _ in range(body.number("2xI")):
        key = body.text()
        kind = body.text()
        value = Reader(body.take(body.number("2xI")), reader.table)
        if record is not None:
            try:
                _catalog_property(record, name, key, kind, value)
            except ValueError as exc:
                report(f"{record['guid']} {name}.{key}: {exc}")
            continue
        if name in ("gCInventoryStack", "gCInventorySlot"):
            if key in props:
                raise ValueError(f"Duplicate {name} field {key}")
            if key in ("Template", "Item"):
                props[key] = _proxy(value)
            elif key == "Amount":
                props[key] = value.number("i")
            elif key == "Slot":
                value.expect("H", 1)
                props[key] = value.number("i")
            else:
                continue
        elif name == "eCCollisionShape" and key in ("ShapeType", "Group", "Material"):
            props[key] = value.number("2xi")
        elif name == "eCCollisionShape" and key == "DisableCollision":
            props[key] = value.number("?")
        else:
            continue
        value.finish()
    if name not in ("gCInventory_PS", "eCCollisionShape"):
        body.take(2)  # Inventories and shapes read their own class version.
    return name, props, body


def _inventory(body, report=None):
    def entry(expected):
        name, props, _ = _subclass(body, report=report)
        if name != expected or not props.get("Template"):
            raise ValueError(f"Missing inventory template in {expected}")
        return props

    stacks, slots = [], []
    body.expect("H", 9)
    body.expect("H", 1)
    for _ in range(body.number()):
        props = entry("gCInventoryStack")
        if props.get("Amount", 0) <= 0:
            raise ValueError("Invalid inventory stack amount")
        stacks.append(dict(template=props["Template"], item=props.get("Item"), amount=props["Amount"]))
    body.expect("H", 1)
    for index in range(body.number()):
        if body.data[body.pos:body.pos + 3] == b"\x01\0\0":
            body.take(3)
            continue
        props = entry("gCInventorySlot")
        if "Slot" not in props or (not report and (props["Slot"] != index or not props.get("Item"))):
            raise ValueError(f"Invalid equipment slot {index}")
        slots.append(dict(index=index, slot=props["Slot"], template=props["Template"], item=props.get("Item")))
    generators = [_proxy(body) for _ in range(5)]
    body.finish()
    if not report and any(generators):
        raise ValueError("Unsupported inventory generator reference")
    result = dict(stacks=stacks, slots=slots)
    if any(generators):
        result["generators"] = generators
    return result


def _shape(reader, report=None):
    name, properties, body = _subclass(reader, report=report)
    if name != "eCCollisionShape" or "ShapeType" not in properties:
        raise ValueError("Missing collision shape type")
    version = body.number("H")
    kind = properties.pop("ShapeType")
    shape = dict(type=kind, **properties)
    if kind in (1, 6):
        shape.update(file=body.text(), index=body.number("H"))
    elif kind == 3:
        shape.update(center=body.floats(3), extent=body.floats(3), orientation=body.floats(9))
    elif kind == 4:
        shape["height"], shape["radius"] = body.floats(2)
        shape.update(orientation=body.floats(9), center=body.floats(3))
    elif kind == 5:
        shape.update(radius=body.floats(1)[0], center=body.floats(3))
    elif kind == 7:
        shape.update(center=body.floats(3))
    else:
        raise ValueError(f"Unsupported collision shape type {kind}")
    if version == 39 and kind == 1:
        body.expect("H", 1)
        body.floats(6)  # Cached bounds only, without the previous position.
    else:
        body.take(38)  # Base version, cached local bounds and previous position.
    body.finish()
    return shape


def _animation(body):
    def slot(name):
        body.take(2)
        yield name, body.text(), body.number("i"), False
        if body.number("?"):
            body.take(2)
            yield name, body.text(), body.number("i"), True

    body.take(2)
    yield from slot("main")
    for _ in range(body.number()):
        yield from slot(body.text())
        body.take(1)


def _components(reader, record, template=False, inventory=False, report=None, bare=False, legacy_world=False):
    record.update(classes=[], slots=[], shapes=[])
    named = legacy_world or (template and not bare)
    for _ in range(reader.number()):
        if not bare:
            reader.take(2)
        if named:
            size = reader.number()
            declared = reader.text()
            start = reader.pos
        name, _, body = _subclass(reader, record if report else None, report)
        if legacy_world and reader.pos - start != size:
            raise ValueError(f"Invalid legacy property set size for {name}")
        if named and declared != name:
            raise ValueError(f"Property set {name} differs from {declared}")
        record["classes"].append(name)
        if not bare:
            reader.expect("I", 0xDEADC0DE)
        try:
            if (inventory or report) and name == "gCInventory_PS":
                if "inventory" in record:
                    raise ValueError("Duplicate resident inventory")
                record["inventory"] = _inventory(body, report)
            if name == "eCVisualAnimation_PS":
                record["slots"].extend(_animation(body))
            if name == "eCCollisionShape_PS":
                record["shapes"].extend(_shape(body, report) for _ in range(body.number()))
        except ValueError as exc:
            if not report:
                raise
            # The outer class was checked and bounded. Other classes and
            # placements can still be indexed if this payload is invalid.
            report(f"{record['guid']} {name}: {exc}")


def _parents(reader, records):
    while True:
        parent, child = reader.read("ii")
        if (parent, child) == (-1, -1):
            break
        if not (0 <= parent < len(records) and 0 <= child < len(records)) or records[child]["parent"] is not None:
            raise ValueError(f"Invalid Genome parent {parent} for {child}")
        records[child]["parent"] = parent
    reader.finish()
    checked = set()
    for index in range(len(records)):
        path = set()
        while index is not None and index not in checked:
            if index in path:
                raise ValueError(f"Genome parent cycle at {index}")
            path.add(index)
            index = records[index]["parent"]
        checked.update(path)


def _world_reader(data):
    reader = genome(data)
    offset = 14  # GENOMFLE header.
    dynamic = reader.data[:8] == b"GENOMEDL"
    if dynamic:
        reader.take(8)
    reader.expect("H", 83)
    if dynamic:
        # The dynamic context encloses the entire instance and link table.
        _, _, context = _subclass(reader)
        reader.finish()
        offset += reader.pos - len(context.data)
        reader = context
        reader.take(33)
    return reader, dynamic, offset


def _entities(reader, dynamic, offset, count, resident_guid=None, report=None):
    entities = []
    for _ in range(count):
        start = offset + reader.pos
        if dynamic:
            reader.expect("H", 64)
            reader.expect("H", 83)
        else:
            has_creator, disabled = reader.read("??")
            reader.expect("H", 35)
        creator = reader.take(20).hex() if reader.number("?") else ""
        if not dynamic:
            reader.take(84)  # Spatial bounds.
        reader.expect("H", 83)
        reader.take(2)
        guid = reader.take(20).hex()
        collision = reader.number("6x?10x")
        entity = dict(guid=guid, creator=creator, collision_enabled=collision, name=reader.text(),
                      world=reader.floats(16), local=reader.floats(16), parent=None)
        reader.take(24)  # Subtree bounds.
        entity["local_bounds"] = reader.floats(6)
        reader.take(75)  # World bounds, spheres, culling flags and timestamp.
        _components(reader, entity, inventory=creator == resident_guid, report=report)
        if creator == resident_guid and "inventory" not in entity:
            raise ValueError(f"Missing inventory for resident {guid}")
        if not dynamic and has_creator and not disabled:
            reader.take(20)
        if report:
            entity["span"] = (start, offset + reader.pos)
            for key in ("world", "local", "local_bounds"):
                del entity[key]
        entities.append(entity)
    _parents(reader, entities)
    return entities


def parse_world(data: bytes, *, resident_guid=None):
    reader, dynamic, offset = _world_reader(data)
    entities = _entities(reader, dynamic, offset, reader.number(), resident_guid)
    for index, owner in enumerate(entities):
        if "inventory" not in owner:
            continue
        # Equipped pieces are placed child entities. A stack can exist
        # solely as a template and quantity, without a placed item.
        children = {e["guid"]: e for e in entities if e["parent"] == index}
        for slot in owner["inventory"]["slots"] + owner["inventory"]["stacks"]:
            if not slot["item"]:
                continue
            child = children.pop(slot["item"], None)
            if not child or child["creator"] != slot["template"] or "gCItem_PS" not in child["classes"]:
                raise ValueError(f"Missing or mismatched inventory item {slot['item']}")
    return entities


def _template_reader(data):
    reader = genome(data)
    reader.expect("8s", b"GENOMETP")
    reader.expect("H", 62)
    reader.expect("H", 1)
    if reader.number("?"):
        reader.table = [reader.text() for _ in range(reader.number())]
    reader.take(4)  # Code section size.
    return reader


def _headers(reader, count, report=None, *, legacy=False):
    headers = []
    for _ in range(count):
        start = reader.pos if legacy else 14 + reader.pos
        version = reader.number("H")
        if version != 62 and (not legacy or version not in (38, 40, 42, 56, 58, 59)):
            raise ValueError(f"Unsupported template header version {version}")
        if version >= 58:
            reader.text()  # Template filename.
        guid = reader.take(20).hex()
        collision, helper, linked = reader.read("5x?x??")
        creator = reader.take(20).hex() if linked else ""
        reader.take(7)
        header = dict(guid=guid, creator=creator, collision_enabled=collision, helper=helper,
                      name=reader.text(), world=reader.floats(16), local=reader.floats(16), parent=None)
        header["deleted"] = reader.number("77x?")
        if version >= 40:
            reader.take(4)
        if version >= 56:
            reader.take(4)
        if version >= 58:
            reader.take(1)
        if version >= 62:
            reader.take(6)
        if not linked:
            _components(reader, header, template=True, report=report, bare=version in (38, 40))
        else:
            header.update(classes=[], slots=[], shapes=[])
        if report:
            header["span"] = (start, reader.pos if legacy else 14 + reader.pos)
        headers.append(header)
    _parents(reader, headers)
    return headers


def parse_template(data: bytes):
    reader = _template_reader(data)
    headers = _headers(reader, reader.number())
    # The placement's creator points to the reference header, not the helper.
    reference = next((h for h in headers if not h["helper"]), None)
    if not reference or reference["creator"] or reference["deleted"]:
        raise ValueError("Missing or unsupported template reference header")
    return reference


def _legacy_table(reader, *, world=False):
    reader.expect("H", 1)
    reader.expect("B", 1)
    reader.table = [reader.text() for _ in range(reader.number())]
    size = reader.number()
    if world and size != len(reader.data) - reader.pos:
        raise ValueError("Invalid legacy world payload size")


def _legacy_nodes(reader, count, version, report, *, offset=0):
    # Static documents carry the node version. Dynamic contexts prefix each
    # record with the derived entity version instead.
    dynamic = version in (36, 64)
    allowed = {30: (42, 56), 56: (59,), 72: (63,), 36: (56,), 64: (63,)}[version]
    records = []
    for _ in range(count):
        start = offset + reader.pos
        if dynamic:
            reader.expect("H", version)
            reader.expect("H", 1)
            reader.take(1)
            trailing_creator = False
        else:
            has_creator, disabled = reader.read("??")
            trailing_creator = has_creator and not disabled
            reader.expect("H", 35 if version == 72 else 34)
        creator = reader.take(20).hex() if reader.number("?") else ""
        if version == 72:
            reader.take(84)
        entity_version = reader.number("H")
        if entity_version not in allowed:
            raise ValueError(f"Unsupported legacy entity version {entity_version}")
        reader.expect("H", 1)
        guid = reader.take(20).hex()
        reader.take(19 if entity_version == 59 else 18)
        record = dict(guid=guid, creator=creator, name=reader.text(), parent=None)
        reader.floats(32)
        reader.take({42: 113, 56: 117, 59: 117, 63: 123}[entity_version])
        _components(reader, record, legacy_world=True, report=report)
        if trailing_creator:
            reader.take(20)
        record["span"] = (start, offset + reader.pos)
        records.append(record)
    _parents(reader, records)
    return records


def _unfinished_layer(raw):
    # The observed fragments end at the scale fields. A zero table offset
    # alone is insufficient to identify this layout.
    if len(raw) != 124 or not raw.startswith(b"GENOMFLE") or raw[10:14] != bytes(4):
        return False
    reader = Reader(raw)
    reader.expect("8sHI8sH", (b"GENOMFLE", 1, 0, b"GENOMEDL", 83))
    reader.expect("6s", b"\x01\0\x01\x01\0\x01")
    reader.expect("H3sHHI", (0, b"\x01\0\0", 83, 83, 0))
    reader.expect("HI", (30, 2))
    for key, size in ((1, 24), (3, 20)):
        reader.expect("HHHI", (key, key + 1, 30, size))
        reader.take(size)
    reader.expect("HB", (83, 1))
    reader.floats(2)
    reader.finish()
    return True


def catalog_entities(path, raw, loss, member):
    """Index all headers or placements per member, including template helpers."""
    def report(reason):
        loss(path, reason)

    template = path.endswith(".tple")
    category = "template" if template else "placement"
    count = 0
    try:
        if template and not raw.startswith(b"GENOMFLE"):
            reader = Reader(raw, None)
            if raw.startswith(b"GENOMETP"):
                reader.take(8)
                version = reader.number("H")
                if version not in (58, 59, 62):
                    raise ValueError(f"Unsupported template version {version}")
                _legacy_table(reader)
            count = reader.number()
            records = _headers(reader, count, report, legacy=True)
        elif template:
            reader = _template_reader(raw)
            count = reader.number()
            records = _headers(reader, count, report)
        elif path.endswith(".node") and not raw.startswith(b"GENOMFLE"):
            reader = Reader(raw, None)
            version = reader.number("H")
            if version not in (30, 56, 72):
                raise ValueError(f"Unsupported node version {version}")
            if version != 30:
                _legacy_table(reader, world=True)
            count = reader.number()
            records = _legacy_nodes(reader, count, version, report)
        elif path.endswith(".lrentdat") and _unfinished_layer(raw):
            member["layer"] = "unfinished"
            report("Unfinished dynamic context without an entity count or string table")
            return
        elif path.endswith(".lrentdat") and not raw.startswith(b"GENOMFLE"):
            reader = Reader(raw, None)
            entity_type = 36
            if raw.startswith(b"GENOMEDL"):
                reader.take(8)
                reader.expect("H", 56)
                if reader.pos == len(raw):
                    member["layer"] = "header_only"
                    return
                entity_type = 64
                _legacy_table(reader, world=True)
            name, _, context = _subclass(reader, report=report)
            reader.finish()
            if name != "eCEntityDynamicContext":
                raise ValueError("Expected a legacy dynamic context")
            context.take(33)
            count = context.number()
            records = _legacy_nodes(context, count, entity_type, report,
                                    offset=len(raw) - len(context.data))
        else:
            reader, dynamic, offset = _world_reader(raw)
            count = reader.number()
            records = _entities(reader, dynamic, offset, count, report=report)
    except ValueError as exc:
        if count:
            loss(path, str(exc), category, count)
        else:
            report(str(exc))
        return

    for record in records:
        if record["parent"] is not None:
            record["parent"] = records[record["parent"]]["guid"]
        for key in ("slots", "shapes"):
            if not record[key]:
                del record[key]
        if "inventory" in record:
            inventory = record["inventory"]
            links = record.setdefault("references", [])
            for group in ("stacks", "slots"):
                for i, entry in enumerate(inventory[group]):
                    links.append((f"{group}[{i}].template", "template", entry["template"]))
                    if entry["item"]:
                        links.append((f"{group}[{i}].item", category, entry["item"]))
            for i, guid in enumerate(inventory.get("generators", ())):
                if guid:
                    links.append((f"generators[{i}]", "template", guid))
        yield category, record["guid"], record
