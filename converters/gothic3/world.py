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
        value = self.number(fmt)
        if value != expected:
            raise ValueError(f"Unexpected Genome field {value!r}, expected {expected!r} at {self.pos}")

    def text(self):
        index = self.number("H")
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
    payload = reader.take(end - reader.pos)
    reader.expect("I", 0xDEADBEEF)
    reader.expect("B", 1)
    table = [bytes(reader.take(reader.number("H"))).decode("latin1") for _ in range(reader.number())]
    reader.finish()
    return Reader(payload, table)


def _subclass(reader):
    reader.expect("6s", b"\x01\0\x01\x01\0\x01")
    name = reader.text()
    reader.expect("5s", b"\x01\0\0\x53\0")
    reader.expect("H", 83)
    body = Reader(reader.take(reader.number()), reader.table)
    props = {}
    for _ in range(body.number("2xI")):
        key = body.text()
        body.text()  # Property type.
        value = Reader(body.take(body.number("2xI")), reader.table)
        if name != "eCCollisionShape":
            continue
        if key in ("ShapeType", "Group", "Material"):
            props[key] = value.number("2xi")
        elif key == "DisableCollision":
            props[key] = value.number("?")
        else:
            continue
        value.finish()
    body.take(2)  # Class-specific version.
    return name, props, body


def _shape(reader):
    name, properties, body = _subclass(reader)
    if name != "eCCollisionShape" or "ShapeType" not in properties:
        raise ValueError("Missing collision shape type")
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


def _components(reader, record, template=False):
    record.update(classes=[], slots=[], shapes=[])
    for _ in range(reader.number()):
        reader.take(2)
        if template:
            reader.take(4)  # The inner class size bounds the property set.
            declared = reader.text()
        name, _, body = _subclass(reader)
        if template and declared != name:
            raise ValueError(f"Template class {name} differs from {declared}")
        record["classes"].append(name)
        if name == "eCVisualAnimation_PS":
            record["slots"].extend(_animation(body))
        if name == "eCCollisionShape_PS":
            record["shapes"].extend(_shape(body) for _ in range(body.number()))
        reader.expect("I", 0xDEADC0DE)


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


def parse_world(data: bytes):
    reader = genome(data)
    dynamic = reader.data[:8] == b"GENOMEDL"
    if dynamic:
        reader.take(8)
    reader.expect("H", 83)
    if dynamic:
        # The dynamic context encloses the entire instance and link table.
        _, _, context = _subclass(reader)
        reader.finish()
        reader = context
        reader.take(33)
    entities = []
    for _ in range(reader.number()):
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
        _components(reader, entity)
        if not dynamic and has_creator and not disabled:
            reader.take(20)
        entities.append(entity)
    _parents(reader, entities)
    return entities


def parse_template(data: bytes):
    reader = genome(data)
    reader.expect("8s", b"GENOMETP")
    reader.expect("H", 62)
    reader.expect("H", 1)
    if reader.number("?"):
        reader.table = [reader.text() for _ in range(reader.number())]
    reader.take(4)  # Code section size.
    headers = []
    for _ in range(reader.number()):
        reader.expect("H", 62)
        reader.text()  # Template filename.
        guid = reader.take(20).hex()
        collision, helper, linked = reader.read("5x?x??")
        creator = reader.take(20).hex() if linked else ""
        reader.take(7)
        header = dict(guid=guid, creator=creator, collision_enabled=collision, helper=helper,
                      name=reader.text(), world=reader.floats(16), local=reader.floats(16), parent=None)
        header["deleted"] = reader.number("77x?15x")
        if not linked:
            _components(reader, header, template=True)
        headers.append(header)
    _parents(reader, headers)
    # The placement's creator points to the reference header, not the helper.
    reference = next((h for h in headers if not h["helper"]), None)
    if not reference or reference["creator"] or reference["deleted"]:
        raise ValueError("Missing or unsupported template reference header")
    return reference
