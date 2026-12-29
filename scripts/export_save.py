#!/usr/bin/env python3
"""Export an installed game slot and its regional blocks as one portable .sav."""

import argparse
import hashlib
import io
import os
from pathlib import Path
import re
import shutil
import struct
import tempfile
import warnings
import zipfile
import zlib


def visited_worlds(header: bytes) -> set[str]:
    # SaveGameHeader followed by GameSession's list of parked worlds.
    tag = b"OpenGothic/Save\0"
    if not header.startswith(tag + struct.pack("<H", 65)):
        raise ValueError("expected an OpenGothic v65 save")
    offset = len(tag) + 2

    def string() -> bytes:
        nonlocal offset
        length, = struct.unpack_from("<I", header, offset)
        offset += 4 + length
        if offset > len(header):
            raise ValueError("truncated save header")
        return header[offset - length:offset]

    string()  # save name
    string()  # active world
    offset += struct.calcsize("<9iqQB")  # tm36, world clock, play time, edition
    count, = struct.unpack_from("<H", header, offset)
    offset += 2
    worlds = {f"worlds/{string().decode('utf-8')}.zip" for _ in range(count)}
    if len(worlds) != count or offset != len(header):
        raise ValueError("invalid visited-world list")
    return worlds


def regional_payload(directory: Path, digest: bytes, name: str) -> bytes:
    if not re.fullmatch(rb"[0-9a-f]{64}", digest):
        raise ValueError(f"invalid block reference for {name}")
    path = directory / digest.decode("ascii")
    if directory.is_symlink() or path.is_symlink() or not path.is_file():
        raise ValueError(f"missing or invalid block for {name}")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != path.name:
        raise ValueError(f"block checksum mismatch for {name}")
    with zipfile.ZipFile(io.BytesIO(data)) as block:
        if [item.filename for item in block.infolist() if not item.is_dir()] != [name]:
            raise ValueError(f"wrong regional block for {name}")
        payload = block.read(name)
    if len(payload) < 4 or struct.unpack_from("<I", payload)[0] != len(payload) - 4:
        raise ValueError(f"invalid snapshot length for {name}")
    with zipfile.ZipFile(io.BytesIO(payload[4:])) as snapshot:
        if not snapshot.getinfo(name[:-4] + "/world").file_size or snapshot.testzip() is not None:
            raise ValueError(f"invalid world snapshot for {name}")
    return payload


def assemble(source: Path, target: zipfile.ZipFile) -> None:
    directory = source.with_name(source.name + ".regions")
    with zipfile.ZipFile(source) as slot:
        remaining = visited_worlds(slot.read("header"))
        for item in slot.infolist():
            name = item.filename
            if re.fullmatch(r"worlds/[^/\\]+\.zip(?:\.ref)?", name):
                member = name.removesuffix(".ref")
                if member not in remaining:
                    raise ValueError(f"duplicate or unexpected world: {member}")
                remaining.remove(member)
                if name != member:
                    if item.file_size != 64:
                        raise ValueError(f"invalid reference size for {member}")
                    target.writestr(member, regional_payload(directory, slot.read(item), member))
                    continue
            elif name.startswith("worlds/") and name.endswith(".zip.ref"):
                raise ValueError(f"invalid world reference: {name}")
            # Use separate entries because zipfile updates the output metadata.
            copy = zipfile.ZipInfo(name, item.date_time)
            copy.compress_type = item.compress_type
            copy.external_attr = item.external_attr
            copy.file_size = item.file_size
            with slot.open(item) as src, target.open(copy, "w") as dst:
                shutil.copyfileobj(src, dst)
        if remaining:
            raise ValueError(f"missing visited world: {min(remaining)}")


def export_save(source: Path, output: Path) -> None:
    if output.exists() or output.is_symlink():
        raise FileExistsError(f"output already exists: {output}")
    # Publish only a closed archive. A hard link also refuses a destination
    # created by another writer between the initial check and publication.
    with tempfile.TemporaryDirectory(dir=output.parent) as stage:
        temp = Path(stage) / "export.sav"
        with zipfile.ZipFile(temp, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as archive:
            with warnings.catch_warnings():
                warnings.filterwarnings("ignore", message=r"Duplicate name: '.*/'$", category=UserWarning)
                assemble(source, archive)
        os.link(temp, output)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, metavar="SOURCE.sav")
    parser.add_argument("output", type=Path, metavar="OUTPUT.sav")
    args = parser.parse_args()
    try:
        export_save(args.source, args.output)
    except (OSError, ValueError, KeyError, RuntimeError, struct.error, zipfile.BadZipFile, zlib.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
