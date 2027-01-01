"""Index Genome submesh materials, shader images and skeletal dependencies."""

from pathlib import PurePosixPath
from struct import pack

from motion import parse_motion
from world import Reader, genome


def _resource(raw, expected):
    reader = genome(raw) if raw.startswith(b"GENOMFLE") else Reader(raw, None)
    reader.expect("6s", b"\x01\0\x01\x01\0\x01")
    if reader.text() != expected:
        raise ValueError(f"Expected {expected}")
    reader.expect("3s", b"\x01\0\0")
    version = reader.number("H")
    if version not in (1, 81, 82, 83):
        raise ValueError(f"Unsupported resource version {version}")
    reader.expect("H", version)
    data = Reader(reader.take(reader.number()), reader.table)
    reader.finish()
    if not data.data:
        raise ValueError(f"Empty resource {expected}")
    if version == 1:
        data.text()
    if version <= 81:
        data.take(20)  # Legacy resource ID.
    return data


def _mesh(raw, lod):
    data = _resource(raw, "eCResourceMeshLoD_PS" if lod else "eCResourceMeshComplex_PS")
    for _ in range(data.number("2xI")):
        data.text()
        data.text()
        data.take(data.number("2xI"))
    version = data.number("2xH")
    if version >= 23:
        data.take(4)
    if version < 30 and data.number("H") > 1:
        data.take(1)
    if lod:
        for _ in range(data.number()):
            yield "mesh", data.text()
    else:
        data.take(4)
        for _ in range(data.number()):
            yield "material", _part(data)


def _stride(kind):
    # eEVertexStreamArrayType encodes the number of 32-bit components.
    if kind <= 12:
        return (1, 3, 4, 3, 1, 1, 1, 1, 1, 1, 1, 1, 2)[kind] * 4
    if kind <= 59:
        return (12, 16, 8)[(kind - 13) % 3]
    if kind <= 71:
        return (16, 12, 8)[(kind - 60) // 4]
    if kind <= 73:
        return (12, 8)[kind - 72]
    raise ValueError(f"Unknown mesh stream {kind}")


def _part(data):
    version = data.number("H")
    data.take(32)  # Vertex format, local box and flags.
    material = data.text()
    # Older mesh parts use the source extension for the compiled shader.
    if material.lower().endswith(".xmat"):
        material = material[:-5] + ".xshmat"
    if not material.lower().endswith(".xshmat"):
        raise ValueError("Missing or unsupported submesh material")
    for _ in range(data.number()):
        kind, count = data.read("I3xI")
        data.take(count * _stride(kind))
    if version >= 3:
        data.take(data.number("xI") * 4)
        data.take(data.number("xI") * 4)
    if version >= 2:
        for _ in range(data.number("xI")):
            data.take(data.number("xI") * 4)
            data.take(data.number("xI") * 4)
            data.take(84)
    if version >= 4:
        data.take(data.number() * 24)
        data.take(data.number("xI") * 4)
    return material


def material_payload(raw):
    return _resource(raw, "eCResourceShaderMaterial_PS")


def _textures(raw):
    # Nested properties use either inline strings or indices into the wrapper.
    # Match the name and type together to exclude unrelated string literals.
    data = material_payload(raw)
    if data.table is None:
        marker = b"\x0d\0ImageFilePath\x15\0bCImageResourceString"
    else:
        if "ImageFilePath" not in data.table:
            return
        marker = pack("<HH", data.table.index("ImageFilePath", 0, 65536),
                      data.table.index("bCImageResourceString", 0, 65536))
    payload = bytes(data.data)
    offset = data.pos
    while True:
        pos = payload.find(marker, offset)
        if pos < 0:
            return
        field = Reader(data.data[pos + len(marker):], data.table)
        field.expect("H", 30)
        value = Reader(field.take(field.number()), data.table)
        path = value.text().replace("\\", "/")
        value.finish()
        offset = pos + len(marker) + field.pos
        if path:
            image = PurePosixPath(path)
            if image.suffix.lower() not in (".tga", ".dds", ".bmp", ".ximg"):
                raise ValueError("Unsupported texture reference")
            yield "texture", image.with_suffix(".ximg").name


def visual_refs(path, raw):
    """Yield the ordered dependencies of one compiled model or shader."""
    suffix = PurePosixPath(path).suffix.lower()
    if suffix in (".xcmsh", ".xlmsh"):
        yield from _mesh(raw, suffix == ".xlmsh")
    elif suffix == ".xshmat":
        yield from _textures(raw)


def motion_index(raw):
    """Only keyed channels constrain the choice of a candidate skeleton."""
    clip = parse_motion(raw)
    return dict(bones=sorted({track["bone"] for track in clip["tracks"]}),
                channels=len(clip["tracks"]), events=clip.get("events", []), duration=clip["duration"])
