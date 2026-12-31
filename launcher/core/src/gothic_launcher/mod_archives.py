"""`.gmod`/`.zip` package validation, SHA-256 verification, HTTPS download, export, and removal.

Enforces `FORBIDDEN_PACK_EXTS` and archive safety guards matching `scripts/gothic_mod.py`.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import urllib.error
import urllib.request
import zipfile
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import TYPE_CHECKING, Any
from urllib.parse import urlsplit

from .prepared import validate_prepared
from .state import _try_lock, _unlock

if TYPE_CHECKING:
    from .mods import ModInfo, _ParsedManifest

SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
# Kept in sync with scripts/gothic_mod.py (checked by launcher/core/tests/test_mods.py).
FORBIDDEN_PACK_EXTS = frozenset({
    ".vdf", ".zen", ".dat", ".bik", ".sav", ".blend",
    ".mrm", ".mdm", ".man", ".mdh", ".mms", ".tex", ".sgt", ".dls",
})
DETERMINISTIC_ZIP_TIME = (2026, 1, 1, 0, 0, 0)
MAX_ARCHIVE_UNCOMPRESSED_BYTES = 512 * 1024 * 1024
MAX_ARCHIVE_DOWNLOAD_BYTES = 256 * 1024 * 1024
_DOWNLOAD_CHUNK_BYTES = 64 * 1024


@dataclass(frozen=True)
class ArchiveMeta:
    id: str
    version: str
    sdk_api: str
    title: str
    description: str
    sha256: str
    size_bytes: int
    file_count: int

    def plain(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "version": self.version,
            "sdk_api": self.sdk_api,
            "title": self.title,
            "description": self.description,
            "sha256": self.sha256,
            "size_bytes": self.size_bytes,
            "file_count": self.file_count,
        }


@dataclass(frozen=True)
class ExportResult:
    id: str
    version: str
    path: str
    sha256: str
    size_bytes: int

    def plain(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "version": self.version,
            "path": self.path,
            "sha256": self.sha256,
            "size_bytes": self.size_bytes,
        }


def normalize_sha256(value: str | None) -> str | None:
    if value is None:
        return None
    cleaned = value.strip().lower()
    if not cleaned:
        return None
    if cleaned.startswith("sha256:"):
        cleaned = cleaned[len("sha256:") :].strip()
    if not SHA256_RE.fullmatch(cleaned):
        from . import mods

        raise mods.ModError("Некорректный SHA-256: ожидается 64 шестнадцатеричных символа")
    return cleaned


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(_DOWNLOAD_CHUNK_BYTES):
            h.update(chunk)
    return h.hexdigest()


def _validate_zip_member(info: zipfile.ZipInfo) -> PurePosixPath:
    from . import mods

    name = info.filename
    if not name or "\0" in name or "\\" in name:
        raise mods.ModError(f"Небезопасный путь в архиве: {name!r}")
    if (info.external_attr >> 16) & 0o170000 == 0o120000:
        raise mods.ModError(f"Символические ссылки в архивах модов запрещены: {name!r}")
    rel = PurePosixPath(name)
    if rel.is_absolute() or any(part in ("..", "") or ":" in part for part in rel.parts):
        raise mods.ModError(f"Небезопасный путь в архиве: {name!r}")
    return rel


def _read_and_validate_archive(
    archive_path: Path,
    *,
    expected_sha256: str | None = None,
) -> tuple[_ParsedManifest, list[tuple[PurePosixPath, bytes]], str, int]:
    from . import mods

    archive_path = archive_path.expanduser()
    if not archive_path.is_file():
        raise mods.ModError(f"Файл архива не найден: {archive_path}")

    expected = normalize_sha256(expected_sha256)
    digest = sha256_file(archive_path)
    if expected is not None and digest != expected:
        raise mods.ModError(
            f"Несовпадение SHA-256 для '{archive_path.name}': "
            f"ожидалось {expected[:16]}…, получено {digest[:16]}…"
        )
    size_bytes = archive_path.stat().st_size

    try:
        zf_ctx = zipfile.ZipFile(archive_path, "r")
    except (OSError, zipfile.BadZipFile) as err:
        raise mods.ModError(f"Не удалось открыть архив мода '{archive_path.name}': {err}") from None

    with zf_ctx as zf:
        files: list[tuple[zipfile.ZipInfo, PurePosixPath]] = []
        total_size = 0
        for info in zf.infolist():
            if info.is_dir():
                _validate_zip_member(info)
                continue
            rel = _validate_zip_member(info)
            total_size += info.file_size
            if total_size > MAX_ARCHIVE_UNCOMPRESSED_BYTES:
                raise mods.ModError("Архив мода превышает допустимый размер (512 МБ)")
            ext = rel.suffix.lower()
            if ext in FORBIDDEN_PACK_EXTS:
                raise mods.ModError(f"Архив содержит запрещённый формат файла ({ext}): {rel.as_posix()}")
            files.append((info, rel))

        if len({rel.as_posix().casefold() for _, rel in files}) != len(files):
            raise mods.ModError("Duplicate archive member")
        if not files:
            raise mods.ModError("Архив мода пуст")

        root_manifest = next((rel for _, rel in files if rel.parts == ("mod.json",)), None)
        nested_manifests = [rel for _, rel in files if len(rel.parts) == 2 and rel.parts[1] == "mod.json"]
        if root_manifest is not None and not nested_manifests:
            strip_prefix: str | None = None
            manifest_rel = root_manifest
        elif len(nested_manifests) == 1:
            strip_prefix = nested_manifests[0].parts[0]
            manifest_rel = nested_manifests[0]
            if any(rel.parts[0] != strip_prefix for _, rel in files):
                raise mods.ModError("Все файлы архива должны лежать внутри одной папки мода")
        elif len(nested_manifests) > 1:
            raise mods.ModError("Архив содержит несколько mod.json; устанавливайте по одному моду за раз")
        else:
            raise mods.ModError("В архиве не найден mod.json")

        try:
            manifest_data = json.loads(zf.read(manifest_rel.as_posix()).decode("utf-8"))
        except Exception as err:
            raise mods.ModError(f"Некорректный mod.json: {err}") from None
        parsed = mods._parse_manifest_dict(
            manifest_data, archive_path.name, archive_path.parent / "placeholder"
        )

        # Validate all JSON files in the archive before writing to disk.
        extracted: list[tuple[PurePosixPath, bytes]] = []
        for info, rel in files:
            dest_rel = PurePosixPath(*rel.parts[1:]) if strip_prefix is not None else rel
            if not dest_rel.parts:
                continue
            try:
                payload = zf.read(info)
            except (OSError, zipfile.BadZipFile) as err:
                raise mods.ModError(f"{parsed.id}/{dest_rel}: {err}") from None
            if dest_rel.suffix.lower() == ".json":
                try:
                    json.loads(payload.decode("utf-8"))
                except Exception as err:
                    raise mods.ModError(f"Некорректный JSON '{dest_rel.as_posix()}': {err}") from None
            extracted.append((dest_rel, payload))

    contents = {path.as_posix(): payload for path, payload in extracted}
    mods._validate_components(manifest_data, contents.__getitem__)
    try:
        validate_prepared(manifest_data, contents)
    except ValueError as err:
        raise mods.ModError(str(err)) from None
    return parsed, extracted, digest, size_bytes


def verify_archive(archive_path: Path, *, expected_sha256: str | None = None) -> ArchiveMeta:
    parsed, extracted, digest, size_bytes = _read_and_validate_archive(
        archive_path, expected_sha256=expected_sha256
    )
    return ArchiveMeta(
        id=parsed.id,
        version=parsed.version,
        sdk_api=parsed.sdk_api,
        title=parsed.title,
        description=parsed.description,
        sha256=digest,
        size_bytes=size_bytes,
        file_count=len(extracted),
    )


def _install_prepared(
    parsed: _ParsedManifest, extracted: list[tuple[PurePosixPath, bytes]], target: Path,
) -> ModInfo:
    """Keep immutable generations for pinned readers. Only the current file activates a package."""
    from . import mods

    token = os.urandom(16).hex()
    generation = target / token
    pointer = target / f".current-{token}"
    resource = "mod.json"
    try:
        target.mkdir(exist_ok=True)
        if target.is_symlink() or target.resolve().parent != target.parent.resolve():
            raise mods.ModError(f"{parsed.id}: unsafe package directory")
        if (target / "mod.json").exists():
            raise mods.ModError(f"{parsed.id}: cannot replace a loose package with a prepared one")
        published = False
        generation.mkdir()
        try:
            for dest_rel, payload in extracted:
                resource = dest_rel.as_posix()
                path = generation.joinpath(*dest_rel.parts)
                path.parent.mkdir(parents=True, exist_ok=True)
                with path.open("xb") as stream:
                    stream.write(payload)
                    stream.flush()
                    os.fsync(stream.fileno())
                if path.read_bytes() != payload:
                    raise OSError("installed bytes differ from archive")

            # Serialize the prospective dependency check and the switch across game and mod updates.
            resource = "current"
            with (target.parent / ".prepared.lock").open("a+b") as lock:
                if not _try_lock(lock.fileno()):
                    raise mods.ModError(f"{parsed.id}: another installation is in progress")
                try:
                    inventory = mods.inspect_mods(target.parent, include_games=True, _candidate=generation)
                    if inventory.errors:
                        raise mods.ModError(f"{parsed.id}: " + "\n".join(inventory.errors))
                    installed = next((m for m in inventory.mods if m.id == parsed.id), None)
                    if installed is None or Path(installed.path) != generation:
                        raise mods.ModError(f"{parsed.id}: invalid staged mod.json")
                    with pointer.open("xb") as stream:
                        stream.write(token.encode("ascii"))
                        stream.flush()
                        os.fsync(stream.fileno())
                    os.replace(pointer, target / "current")
                    published = True
                finally:
                    _unlock(lock.fileno())
            return installed
        except Exception:
            if not published:
                shutil.rmtree(generation, ignore_errors=True)
                pointer.unlink(missing_ok=True)
            raise
    except OSError as err:
        raise mods.ModError(f"{parsed.id}/{resource}: {err}") from None


def install_archive(
    archive_path: Path,
    mods_dir: Path,
    *,
    expected_sha256: str | None = None,
) -> ModInfo:
    from . import mods

    parsed, extracted, _digest, _size = _read_and_validate_archive(
        archive_path, expected_sha256=expected_sha256
    )

    mods.ensure_mods_dir(mods_dir)
    target = mods_dir / parsed.id
    if parsed.prepared_profile:
        return _install_prepared(parsed, extracted, target)
    if (target / "current").exists() and not (target / "mod.json").is_file():
        raise mods.ModError(f"{parsed.id}: cannot replace a prepared package with a loose one")
    staging = mods_dir / f".install-{parsed.id}-{os.getpid()}"
    backup = mods_dir / f".backup-{parsed.id}-{os.getpid()}"
    if staging.exists():
        shutil.rmtree(staging)
    if backup.exists():
        shutil.rmtree(backup)

    try:
        staging.mkdir(parents=True, exist_ok=True)
        for dest_rel, payload in extracted:
            out_file = staging / Path(*dest_rel.parts)
            out_file.parent.mkdir(parents=True, exist_ok=True)
            out_file.write_bytes(payload)
        if target.exists():
            os.replace(target, backup)
        os.replace(staging, target)
    except Exception as err:
        if staging.exists():
            shutil.rmtree(staging, ignore_errors=True)
        if backup.exists() and not target.exists():
            os.replace(backup, target)
        raise mods.ModError(f"Не удалось установить мод '{parsed.id}': {err}") from None
    else:
        if backup.exists():
            shutil.rmtree(backup, ignore_errors=True)

    inventory = mods.inspect_mods(mods_dir, include_games=(parsed.kind == "game"))
    installed = next((m for m in inventory.mods if m.id == parsed.id), None)
    if installed is None:
        raise mods.ModError(f"Мод '{parsed.id}' установлен, но не прошёл повторную проверку")
    return installed


def install_from_url(
    url: str,
    mods_dir: Path,
    *,
    expected_sha256: str | None = None,
    timeout_s: float = 30.0,
    max_bytes: int = MAX_ARCHIVE_DOWNLOAD_BYTES,
    _opener: Callable[..., Any] | None = None,
) -> tuple[ModInfo, str]:
    from . import mods

    cleaned_url = url.strip()
    parts = urlsplit(cleaned_url)
    if parts.scheme.lower() != "https" or not parts.netloc:
        raise mods.ModError("Поддерживаются только защищённые ссылки https:// на архив .gmod или .zip")
    expected = normalize_sha256(expected_sha256)

    mods.ensure_mods_dir(mods_dir)
    tmp_path = mods_dir / f".download-{os.getpid()}-{os.urandom(4).hex()}.gmod"
    opener = _opener or urllib.request.urlopen
    req = urllib.request.Request(
        cleaned_url,
        headers={"User-Agent": "GothicAI-Launcher/1.3"},
    )
    h = hashlib.sha256()
    written = 0
    try:
        try:
            resp_ctx = opener(req, timeout=timeout_s)
        except urllib.error.HTTPError as err:
            raise mods.ModError(f"Сервер вернул ошибку HTTP {err.code} при скачивании мода") from None
        except urllib.error.URLError as err:
            raise mods.ModError(f"Не удалось скачать архив мода: {err.reason}") from None
        except OSError as err:
            raise mods.ModError(f"Не удалось скачать архив мода: {err}") from None

        with resp_ctx as resp:
            headers = getattr(resp, "headers", None)
            if headers is not None:
                cl_raw = headers.get("Content-Length")
                if cl_raw is not None:
                    try:
                        if int(cl_raw) > max_bytes:
                            raise mods.ModError(
                                f"Размер архива превышает лимит скачивания ({max_bytes // (1024 * 1024)} МБ)"
                            )
                    except ValueError:
                        pass
            with tmp_path.open("wb") as out:
                while True:
                    chunk = resp.read(_DOWNLOAD_CHUNK_BYTES)
                    if not chunk:
                        break
                    written += len(chunk)
                    if written > max_bytes:
                        raise mods.ModError(
                            f"Размер скачиваемого архива превышает лимит ({max_bytes // (1024 * 1024)} МБ)"
                        )
                    h.update(chunk)
                    out.write(chunk)

        digest = h.hexdigest()
        if expected is not None and digest != expected:
            raise mods.ModError(f"Несовпадение SHA-256: ожидалось {expected[:16]}…, получено {digest[:16]}…")
        installed = install_archive(tmp_path, mods_dir, expected_sha256=digest)
        return installed, digest
    finally:
        if tmp_path.exists():
            try:
                tmp_path.unlink()
            except OSError:
                pass


def _locate_mod_dir(mod_id: str, mods_dir: Path) -> Path:
    from . import mods

    if not mods.MOD_ID_RE.fullmatch(mod_id):
        raise mods.ModError(f"Некорректный id мода: {mod_id!r}")
    if not mods_dir.is_dir():
        raise mods.ModError(f"Мод '{mod_id}' не найден")

    root_resolved = mods_dir.resolve()
    target: Path | None = None
    direct = mods_dir / mod_id
    if direct.is_dir() and (mods._package_dir(direct) / "mod.json").is_file():
        target = direct
    else:
        for subdir in sorted(p for p in mods_dir.iterdir() if p.is_dir()):
            manifest_path = subdir / "mod.json"
            if not manifest_path.is_file():
                continue
            try:
                raw = json.loads(manifest_path.read_text(encoding="utf-8"))
            except Exception:
                continue
            if isinstance(raw, dict) and raw.get("id") == mod_id:
                target = subdir
                break

    if target is None:
        raise mods.ModError(f"Мод '{mod_id}' не найден в {mods_dir}")
    resolved = target.resolve()
    if resolved.parent != root_resolved:
        raise mods.ModError(f"Отказ доступа к пути вне папки модов: {target}")
    return resolved


def export_mod(mod_id: str, mods_dir: Path, out_path: Path) -> ExportResult:
    from . import mods

    mod_dir = mods._package_dir(_locate_mod_dir(mod_id, mods_dir))
    manifest_path = mod_dir / "mod.json"
    try:
        manifest_raw = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception as err:
        raise mods.ModError(f"Некорректный mod.json у '{mod_id}': {err}") from None
    parsed = mods._parse_manifest_dict(manifest_raw, mod_dir.name, mod_dir)

    files: list[Path] = []
    for path in sorted(mod_dir.rglob("*")):
        if path.is_symlink():
            raise mods.ModError(f"Символические ссылки в моде запрещены: {path.relative_to(mod_dir)}")
        if not path.is_file():
            continue
        ext = path.suffix.lower()
        if ext in FORBIDDEN_PACK_EXTS:
            raise mods.ModError(f"Мод содержит запрещённый формат файла ({ext}): {path.relative_to(mod_dir)}")
        if ext == ".json":
            try:
                json.loads(path.read_text(encoding="utf-8"))
            except Exception as err:
                raise mods.ModError(f"Некорректный JSON '{path.relative_to(mod_dir)}': {err}") from None
        files.append(path)

    out_path = out_path.expanduser().resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_zip = out_path.parent / f".export-{parsed.id}-{os.getpid()}.tmp"
    try:
        with zipfile.ZipFile(tmp_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for path in files:
                rel = f"{parsed.id}/{path.relative_to(mod_dir).as_posix()}"
                zi = zipfile.ZipInfo(rel, date_time=DETERMINISTIC_ZIP_TIME)
                zi.compress_type = zipfile.ZIP_DEFLATED
                if parsed.prepared_profile and path.suffix in (".jsk", ".dds"):
                    zi.compress_type = zipfile.ZIP_STORED
                zi.external_attr = 0o644 << 16
                zf.writestr(zi, path.read_bytes())
        if parsed.prepared_profile:
            verify_archive(tmp_zip)
        os.replace(tmp_zip, out_path)
    except Exception as err:
        if tmp_zip.exists():
            tmp_zip.unlink(missing_ok=True)
        raise mods.ModError(f"Не удалось экспортировать мод '{parsed.id}': {err}") from None

    digest = sha256_file(out_path)
    return ExportResult(
        id=parsed.id,
        version=parsed.version,
        path=str(out_path),
        sha256=digest,
        size_bytes=out_path.stat().st_size,
    )


def remove_mod(mod_id: str, mods_dir: Path) -> None:
    resolved = _locate_mod_dir(mod_id, mods_dir)
    shutil.rmtree(resolved)
