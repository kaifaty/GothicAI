"""Read G3V0 directories and resolve Community Patch archive generations."""

from dataclasses import dataclass
from pathlib import Path
import struct
import zlib


@dataclass(frozen=True)
class Member:
    archive: Path
    name: str
    offset: int
    stored: int
    size: int
    compression: int
    deleted: bool

    def read(self) -> bytes:
        with self.archive.open('rb') as stream:
            stream.seek(self.offset)
            data = stream.read(self.stored)
        return self.decode(data)

    def decode(self, data: bytes) -> bytes:
        if len(data) != self.stored:
            raise ValueError(f'{self.archive}: truncated member {self.name}')
        if not self.compression or not self.stored:
            return data
        decoder = zlib.decompressobj()
        try:
            data = decoder.decompress(data, self.size + 1)
        except (zlib.error, OverflowError) as exc:
            raise ValueError(f'{self.archive}: invalid zlib member {self.name}') from exc
        if len(data) != self.size or not decoder.eof or decoder.unused_data:
            raise ValueError(f'{self.archive}: inconsistent zlib member {self.name}')
        return data


def entries(path: Path) -> dict[str, Member]:
    """Keep offsets only. A member can be read after closing the directory."""
    header = struct.Struct('<I4sIIIIQQQ')
    result = {}
    seen = set()
    with path.open('rb') as stream:
        size = stream.seek(0, 2)
        if size < header.size:
            raise ValueError(f'{path}: truncated archive header')
        stream.seek(0)
        version, magic, revision, encryption, compression, _, start, directory, end = header.unpack(
            stream.read(header.size))
        # Patch containers can declare mode 2. Each member still declares
        # its own encoding and must pass the same size and stream checks.
        if (version, magic, revision, encryption) != (0, b'G3V0', 0, 0) or compression not in (1, 2):
            raise ValueError(f'{path}: unsupported archive version or encoding')
        if start != directory or not header.size <= directory < end or end + 4 != size:
            raise ValueError(f'{path}: invalid archive directory bounds')
        stream.seek(directory)

        def take(length):
            pos = stream.tell()
            if length > end - pos:
                raise ValueError(f'{path}: truncated archive directory at {pos}')
            return stream.read(length)

        def count():
            return int.from_bytes(take(4), 'little')

        def text():
            length = count()
            if not length:
                return ''
            data = take(length + 1)
            if data[-1] or b'\x00' in data[:-1]:
                raise ValueError(f'{path}: malformed archive path')
            return data[:-1].decode('latin1').replace('\\', '/')

        def folder(depth):
            if depth > 64:
                raise ValueError(f'{path}: directory nesting exceeds 64')
            take(32)  # timestamps and reserved field
            if not count() & 0x10:
                raise ValueError(f'{path}: missing directory flag')
            text()  # Each member already carries its full virtual path.
            for _ in range(count()):
                folder(depth + 1)
            for _ in range(count()):
                flags, offset, stored, length, encrypted, compression = struct.unpack('<32xIQQQII', take(68))
                name = text().lstrip('/')
                text()  # Ignore the packer's source path.
                if not name or any(part in ('', '.', '..') for part in name.split('/')):
                    raise ValueError(f'{path}: invalid member name {name!r}')
                if name.lower() in seen:
                    raise ValueError(f'{path}: ambiguous archive member {name}')
                if encrypted or compression not in (0, 2):
                    raise ValueError(f'{path}: unsupported encoding for {name}')
                if (stored and offset < header.size) or offset + stored > directory:
                    raise ValueError(f'{path}: inconsistent member range for {name}')
                if (not compression and stored != length) or (not stored and length):
                    raise ValueError(f'{path}: inconsistent member size for {name}')
                seen.add(name.lower())
                deleted = length == 0 and bool(flags & 0x8000)
                result[name] = Member(path, name, offset, stored, length, compression, deleted)

        folder(0)
        if stream.tell() != end:
            raise ValueError(f'{path}: trailing archive directory data')
        if stream.read(4) != bytes(4):
            raise ValueError(f'{path}: unsupported archive footer')
    return result


def index(root: Path, family: str, *, balance=False) -> dict[str, Member]:
    """Resolve each full member path, stopping each layer at its first gap."""
    files = {}
    for path in root.iterdir():
        if path.stem.lower() != family.lower() or path.is_symlink() or not path.is_file():
            continue
        suffix = path.suffix.lower()
        if suffix in files:
            raise ValueError(f'{root}: ambiguous archive {path.name}')
        files[suffix] = path
    result = {}
    for base in ('.pak', '.cpt', '.mod', '.nod'):
        if base in ('.cpt', '.nod') and not balance:
            continue
        for suffix in [base] + [f'{base[:2]}{i:02d}' for i in range(100)]:
            if suffix not in files:
                break
            for name, member in entries(files[suffix]).items():
                if member.deleted:
                    result.pop(name.lower(), None)
                else:
                    result[name.lower()] = member
    return result
