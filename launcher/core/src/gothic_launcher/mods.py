"""Mod discovery, topological load-order resolution, and `.gmod`/`.zip` package management.

Mirrors the engine's `ContentRegistry::resolveLoadOrder` and `modkit::discoverMods` rules
(dependencies, optional load_after, conflicts, deterministic lexicographic Kahn ordering) and
`scripts/gothic_mod.py`'s `FORBIDDEN_PACK_EXTS` guard against original Gothic or source assets.
"""

from __future__ import annotations

import hashlib
import heapq
import json
import os
import re
import shutil
import urllib.error
import urllib.request
import zipfile
from collections.abc import Callable, Iterable
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath
from typing import Any
from urllib.parse import urlsplit

from .settings import Config

MODS_DIR = Path.home() / ".local" / "share" / "gothic-ai" / "mods"
MOD_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}$")
SDK_API_RE = re.compile(r"^\^?[12](?:\.\d+){1,2}$")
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


class ModError(Exception):
    """User-facing mod installation, removal, or manifest error."""


@dataclass(frozen=True)
class ModInfo:
    id: str
    version: str
    sdk_api: str
    title: str
    description: str
    dependencies: list[str]
    load_after: list[str]
    conflicts: list[str]
    enabled: bool
    load_order: int | None
    has_content: bool
    path: str
    errors: list[str] = field(default_factory=list)
    kind: str = "mod"

    def plain(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "version": self.version,
            "sdk_api": self.sdk_api,
            "kind": self.kind,
            "title": self.title,
            "description": self.description,
            "dependencies": list(self.dependencies),
            "load_after": list(self.load_after),
            "conflicts": list(self.conflicts),
            "enabled": self.enabled,
            "load_order": self.load_order,
            "has_content": self.has_content,
            "path": self.path,
            "errors": list(self.errors),
        }


@dataclass(frozen=True)
class ModInventory:
    dir: Path
    enabled: bool
    mods: list[ModInfo]
    load_order: list[str]
    errors: list[str]

    def plain(self) -> dict[str, Any]:
        return {
            "dir": str(self.dir),
            "enabled": self.enabled,
            "mods": [m.plain() for m in self.mods],
            "load_order": list(self.load_order),
            "errors": list(self.errors),
        }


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


@dataclass(frozen=True)
class _ParsedManifest:
    id: str
    version: str
    sdk_api: str
    title: str
    description: str
    dependencies: list[str]
    load_after: list[str]
    conflicts: list[str]
    path: Path
    has_content: bool
    kind: str = "mod"


def ensure_mods_dir(mods_dir: Path) -> Path:
    if mods_dir.exists() and not mods_dir.is_dir():
        raise ModError(
            f"Папка модов указывает на файл вместо каталога: {mods_dir}. "
            "Сбросьте «Папку модов» по умолчанию или выберите каталог."
        )
    try:
        mods_dir.mkdir(parents=True, exist_ok=True)
    except OSError as err:
        raise ModError(f"Не удалось создать папку модов '{mods_dir}': {err}") from None
    return mods_dir


def effective_mods_dir(configured: Path | None) -> Path:
    return configured.expanduser() if configured is not None else MODS_DIR


def has_installed_mods(mods_dir: Path | None) -> bool:
    if mods_dir is None or not mods_dir.is_dir():
        return False
    try:
        return any(child.is_dir() and (child / "mod.json").is_file() for child in mods_dir.iterdir())
    except OSError:
        return False


def installed_games(mods_dir: Path) -> list[ModInfo]:
    """Return every installed standalone RPG package (`kind == 'game'`) in `mods_dir`."""
    inv = inspect_mods(mods_dir, include_games=True)
    games = [m for m in inv.mods if m.kind == "game"]
    games.sort(key=lambda m: (m.title.lower(), m.id))
    return games


def resolve_game_profile(
    profile: str | None,
    mods_dir: Path,
    repo: Path | None = None,
) -> tuple[Path, ModInfo] | None:
    """Resolve `game.profile` to a standalone game directory `(path, ModInfo)`.

    Returns `None` when `profile` is empty or `'gothic2'` (use Gothic II).
    Accepts an installed game id in `mods_dir`, a direct filesystem path containing
    `mod.json` (`kind == 'game'`), or an example game under `<repo>/mods/examples/<id>`.
    """
    if profile is None:
        return None
    raw = profile.strip()
    if not raw or raw.lower() == "gothic2":
        return None

    direct = Path(raw).expanduser()
    if direct.is_dir() and (direct / "mod.json").is_file():
        try:
            data = json.loads((direct / "mod.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as err:
            raise ModError(f"Не удалось прочитать {direct / 'mod.json'}: {err}") from None
        parsed = _parse_manifest_dict(data, direct.name, direct)
        if parsed.kind != "game":
            raise ModError(
                f"Пакет '{parsed.id}' в {direct} является модом, а не автономной игрой (kind != 'game')"
            )
        info = ModInfo(
            id=parsed.id,
            version=parsed.version,
            sdk_api=parsed.sdk_api,
            kind=parsed.kind,
            title=parsed.title,
            description=parsed.description,
            dependencies=parsed.dependencies,
            load_after=parsed.load_after,
            conflicts=parsed.conflicts,
            enabled=True,
            load_order=0,
            has_content=parsed.has_content,
            path=str(direct.resolve()),
            errors=[],
        )
        return direct.resolve(), info

    for g in installed_games(mods_dir):
        if g.id == raw:
            return Path(g.path), g

    if repo is not None:
        example_dir = repo / "mods" / "examples" / raw
        if example_dir.is_dir() and (example_dir / "mod.json").is_file():
            return resolve_game_profile(str(example_dir), mods_dir, repo=None)

    raise ModError(
        f"Автономная игра '{raw}' не найдена в {mods_dir}. "
        "Установите её из «Каталога (GitHub)» или сбросьте game.profile для запуска Gothic II."
    )


def _str_list(raw: Any, field_name: str, label: str) -> list[str]:
    if raw is None:
        return []
    if not isinstance(raw, list) or not all(isinstance(x, str) and x for x in raw):
        raise ModError(f"{label}: поле '{field_name}' должно быть списком строк")
    return list(raw)


def _dependencies_list(raw: Any, label: str) -> list[str]:
    if raw is None:
        return []
    if isinstance(raw, dict):
        keys = list(raw.keys())
        if not all(isinstance(k, str) and k for k in keys):
            raise ModError(f"{label}: ключи 'dependencies' должны быть непустыми строками")
        return keys
    return _str_list(raw, "dependencies", label)


def _parse_manifest_dict(data: Any, label: str, mod_path: Path) -> _ParsedManifest:
    if not isinstance(data, dict):
        raise ModError(f"{label}: mod.json должен быть JSON-объектом")
    mod_id = data.get("id")
    if not isinstance(mod_id, str) or not MOD_ID_RE.fullmatch(mod_id):
        raise ModError(f"{label}: некорректный id мода {mod_id!r} (ожидается [a-z][a-z0-9_]*)")
    version = data.get("version")
    if not isinstance(version, str) or not version.strip():
        raise ModError(f"{label}: отсутствует строка 'version'")
    sdk_api = data.get("sdk_api")
    if not isinstance(sdk_api, str) or not SDK_API_RE.fullmatch(sdk_api):
        raise ModError(f"{label}: неподдерживаемый sdk_api {sdk_api!r} (требуется 1.x или ^1.x)")
    kind_raw = data.get("kind", "mod")
    if not isinstance(kind_raw, str) or kind_raw not in ("mod", "game"):
        raise ModError(f"{label}: поле 'kind' должно быть 'mod' или 'game'")
    title_raw = data.get("title") or data.get("name") or mod_id
    title = title_raw if isinstance(title_raw, str) and title_raw.strip() else mod_id
    desc_raw = data.get("description") or ""
    description = desc_raw if isinstance(desc_raw, str) else ""
    return _ParsedManifest(
        id=mod_id,
        version=version.strip(),
        sdk_api=sdk_api,
        title=title.strip(),
        description=description.strip(),
        dependencies=_dependencies_list(data.get("dependencies"), label),
        load_after=_str_list(data.get("load_after"), "load_after", label),
        conflicts=_str_list(data.get("conflicts"), "conflicts", label),
        path=mod_path,
        has_content=(mod_path / "content").is_dir(),
        kind=kind_raw,
    )


def inspect_mods(
    mods_dir: Path,
    disabled: Iterable[str] = (),
    *,
    master_enabled: bool = True,
    include_games: bool = False,
) -> ModInventory:
    disabled_set = {m.strip() for m in disabled if m and m.strip()}
    discovered: dict[str, _ParsedManifest] = {}
    global_errors: list[str] = []

    if mods_dir.exists() and not mods_dir.is_dir():
        global_errors.append(
            f"Папка модов указывает на файл вместо каталога: {mods_dir}. "
            "Сбросьте «Папку модов» по умолчанию или выберите каталог."
        )
    elif mods_dir.is_dir():
        try:
            subdirs = sorted(p for p in mods_dir.iterdir() if p.is_dir())
        except OSError as err:
            global_errors.append(f"Не удалось прочитать папку модов {mods_dir}: {err}")
            subdirs = []
        for subdir in subdirs:
            manifest_path = subdir / "mod.json"
            if not manifest_path.is_file():
                continue
            try:
                raw = json.loads(manifest_path.read_text(encoding="utf-8"))
                parsed = _parse_manifest_dict(raw, subdir.name, subdir)
            except (OSError, ValueError, ModError) as err:
                global_errors.append(f"{subdir.name}/mod.json: {err}")
                continue
            if parsed.kind == "game" and not include_games:
                continue
            if parsed.id in discovered:
                global_errors.append(
                    f"Дублирующийся id мода '{parsed.id}' в папках "
                    f"'{discovered[parsed.id].path.name}' и '{subdir.name}'"
                )
                continue
            discovered[parsed.id] = parsed

    per_mod_errors: dict[str, list[str]] = {mid: [] for mid in discovered}
    active_ids = {mid for mid in discovered if mid not in disabled_set}

    for mid in sorted(active_ids):
        m = discovered[mid]
        for dep in m.dependencies:
            if dep not in discovered:
                msg = f"Требует отсутствующий мод '{dep}'"
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
            elif dep in disabled_set:
                msg = f"Требует отключённый мод '{dep}'"
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
        for conflict in m.conflicts:
            if conflict in active_ids and conflict != mid:
                msg = f"Конфликтует с включённым модом '{conflict}'"
                if msg not in per_mod_errors[mid]:
                    per_mod_errors[mid].append(msg)
                    global_errors.append(f"{mid}: {msg}")
                rev = f"Конфликтует с включённым модом '{mid}'"
                if rev not in per_mod_errors[conflict]:
                    per_mod_errors[conflict].append(rev)

    # Topological load order (Kahn's algorithm with lexicographic tie-breaking, matching C++ ContentRegistry).
    active_games = sorted(mid for mid in active_ids if discovered[mid].kind == "game")
    if len(active_games) > 1:
        msg = f"Одновременно включено несколько игровых пакетов (kind='game'): {', '.join(active_games)}"
        global_errors.append(msg)
        for mid in active_games:
            per_mod_errors[mid].append(msg)
    primary_game = active_games[0] if len(active_games) == 1 else None

    indegree: dict[str, int] = {mid: 0 for mid in active_ids}
    edges: dict[str, set[str]] = {mid: set() for mid in active_ids}
    for mid in active_ids:
        if primary_game is not None and mid != primary_game and mid not in edges[primary_game]:
            edges[primary_game].add(mid)
            indegree[mid] += 1
        if (
            "base_gothic" in active_ids
            and mid != "base_gothic"
            and mid != primary_game
            and mid not in edges["base_gothic"]
        ):
            edges["base_gothic"].add(mid)
            indegree[mid] += 1
        m = discovered[mid]
        for target in (*m.dependencies, *m.load_after):
            if target in active_ids and target != mid and mid not in edges[target]:
                edges[target].add(mid)
                indegree[mid] += 1

    ready = [mid for mid, deg in indegree.items() if deg == 0]
    heapq.heapify(ready)
    load_order: list[str] = []
    while ready:
        current = heapq.heappop(ready)
        load_order.append(current)
        for nxt in edges[current]:
            indegree[nxt] -= 1
            if indegree[nxt] == 0:
                heapq.heappush(ready, nxt)

    cyclic = sorted(active_ids - set(load_order))
    if cyclic:
        msg = f"Циклическая зависимость модов: {', '.join(cyclic)}"
        global_errors.append(msg)
        for mid in cyclic:
            per_mod_errors[mid].append(msg)

    order_index = {mid: idx for idx, mid in enumerate(load_order)}
    ordered_ids = [*load_order, *cyclic, *sorted(mid for mid in discovered if mid in disabled_set)]
    mods = [
        ModInfo(
            id=m.id,
            version=m.version,
            sdk_api=m.sdk_api,
            title=m.title,
            description=m.description,
            dependencies=m.dependencies,
            load_after=m.load_after,
            conflicts=m.conflicts,
            enabled=m.id in active_ids,
            load_order=order_index.get(m.id),
            has_content=m.has_content,
            path=str(m.path),
            errors=per_mod_errors[m.id],
            kind=m.kind,
        )
        for m in (discovered[mid] for mid in ordered_ids)
    ]
    return ModInventory(
        dir=mods_dir,
        enabled=master_enabled,
        mods=mods,
        load_order=load_order,
        errors=global_errors,
    )


def toggle_mod(config: Config, mod_id: str, enabled: bool) -> list[str]:
    if not MOD_ID_RE.fullmatch(mod_id):
        raise ModError(f"Некорректный id мода: {mod_id!r}")
    disabled = set(config.settings.mods.disabled)
    if enabled:
        disabled.discard(mod_id)
    else:
        disabled.add(mod_id)
    updated = sorted(disabled)
    config.set("mods.disabled", updated)
    config.save()
    return updated


def normalize_sha256(value: str | None) -> str | None:
    if value is None:
        return None
    cleaned = value.strip().lower()
    if not cleaned:
        return None
    if cleaned.startswith("sha256:"):
        cleaned = cleaned[len("sha256:") :].strip()
    if not SHA256_RE.fullmatch(cleaned):
        raise ModError("Некорректный SHA-256: ожидается 64 шестнадцатеричных символа")
    return cleaned


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(_DOWNLOAD_CHUNK_BYTES):
            h.update(chunk)
    return h.hexdigest()


def _validate_zip_member(info: zipfile.ZipInfo) -> PurePosixPath:
    name = info.filename
    if not name or "\0" in name or "\\" in name:
        raise ModError(f"Небезопасный путь в архиве: {name!r}")
    if (info.external_attr >> 16) & 0o170000 == 0o120000:
        raise ModError(f"Символические ссылки в архивах модов запрещены: {name!r}")
    rel = PurePosixPath(name)
    if rel.is_absolute() or any(part in ("..", "") or ":" in part for part in rel.parts):
        raise ModError(f"Небезопасный путь в архиве: {name!r}")
    return rel


def _read_and_validate_archive(
    archive_path: Path,
    *,
    expected_sha256: str | None = None,
) -> tuple[_ParsedManifest, list[tuple[PurePosixPath, bytes]], str, int]:
    archive_path = archive_path.expanduser()
    if not archive_path.is_file():
        raise ModError(f"Файл архива не найден: {archive_path}")

    expected = normalize_sha256(expected_sha256)
    digest = sha256_file(archive_path)
    if expected is not None and digest != expected:
        raise ModError(
            f"Несовпадение SHA-256 для '{archive_path.name}': "
            f"ожидалось {expected[:16]}…, получено {digest[:16]}…"
        )
    size_bytes = archive_path.stat().st_size

    try:
        zf_ctx = zipfile.ZipFile(archive_path, "r")
    except (OSError, zipfile.BadZipFile) as err:
        raise ModError(f"Не удалось открыть архив мода '{archive_path.name}': {err}") from None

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
                raise ModError("Архив мода превышает допустимый размер (512 МБ)")
            ext = rel.suffix.lower()
            if ext in FORBIDDEN_PACK_EXTS:
                raise ModError(f"Архив содержит запрещённый формат файла ({ext}): {rel.as_posix()}")
            files.append((info, rel))

        if not files:
            raise ModError("Архив мода пуст")

        root_manifest = next((rel for _, rel in files if rel.parts == ("mod.json",)), None)
        nested_manifests = [rel for _, rel in files if len(rel.parts) == 2 and rel.parts[1] == "mod.json"]
        if root_manifest is not None:
            strip_prefix: str | None = None
            manifest_rel = root_manifest
        elif len(nested_manifests) == 1:
            strip_prefix = nested_manifests[0].parts[0]
            manifest_rel = nested_manifests[0]
            if any(rel.parts[0] != strip_prefix for _, rel in files):
                raise ModError("Все файлы архива должны лежать внутри одной папки мода")
        elif len(nested_manifests) > 1:
            raise ModError("Архив содержит несколько mod.json; устанавливайте по одному моду за раз")
        else:
            raise ModError("В архиве не найден mod.json")

        try:
            manifest_data = json.loads(zf.read(manifest_rel.as_posix()).decode("utf-8"))
        except Exception as err:
            raise ModError(f"Некорректный mod.json: {err}") from None
        parsed = _parse_manifest_dict(manifest_data, archive_path.name, archive_path.parent / "placeholder")

        # Validate all JSON files in the archive before writing to disk.
        extracted: list[tuple[PurePosixPath, bytes]] = []
        for info, rel in files:
            dest_rel = PurePosixPath(*rel.parts[1:]) if strip_prefix is not None else rel
            if not dest_rel.parts:
                continue
            payload = zf.read(info)
            if dest_rel.suffix.lower() == ".json":
                try:
                    json.loads(payload.decode("utf-8"))
                except Exception as err:
                    raise ModError(f"Некорректный JSON '{dest_rel.as_posix()}': {err}") from None
            extracted.append((dest_rel, payload))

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


def install_archive(
    archive_path: Path,
    mods_dir: Path,
    *,
    expected_sha256: str | None = None,
) -> ModInfo:
    parsed, extracted, _digest, _size = _read_and_validate_archive(
        archive_path, expected_sha256=expected_sha256
    )

    ensure_mods_dir(mods_dir)
    target = mods_dir / parsed.id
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
        raise ModError(f"Не удалось установить мод '{parsed.id}': {err}") from None
    else:
        if backup.exists():
            shutil.rmtree(backup, ignore_errors=True)

    inventory = inspect_mods(mods_dir, include_games=(parsed.kind == "game"))
    installed = next((m for m in inventory.mods if m.id == parsed.id), None)
    if installed is None:
        raise ModError(f"Мод '{parsed.id}' установлен, но не прошёл повторную проверку")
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
    cleaned_url = url.strip()
    parts = urlsplit(cleaned_url)
    if parts.scheme.lower() != "https" or not parts.netloc:
        raise ModError("Поддерживаются только защищённые ссылки https:// на архив .gmod или .zip")
    expected = normalize_sha256(expected_sha256)

    ensure_mods_dir(mods_dir)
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
            raise ModError(f"Сервер вернул ошибку HTTP {err.code} при скачивании мода") from None
        except urllib.error.URLError as err:
            raise ModError(f"Не удалось скачать архив мода: {err.reason}") from None
        except OSError as err:
            raise ModError(f"Не удалось скачать архив мода: {err}") from None

        with resp_ctx as resp:
            headers = getattr(resp, "headers", None)
            if headers is not None:
                cl_raw = headers.get("Content-Length")
                if cl_raw is not None:
                    try:
                        if int(cl_raw) > max_bytes:
                            raise ModError(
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
                        raise ModError(
                            f"Размер скачиваемого архива превышает лимит ({max_bytes // (1024 * 1024)} МБ)"
                        )
                    h.update(chunk)
                    out.write(chunk)

        digest = h.hexdigest()
        if expected is not None and digest != expected:
            raise ModError(f"Несовпадение SHA-256: ожидалось {expected[:16]}…, получено {digest[:16]}…")
        installed = install_archive(tmp_path, mods_dir, expected_sha256=digest)
        return installed, digest
    finally:
        if tmp_path.exists():
            try:
                tmp_path.unlink()
            except OSError:
                pass


def _locate_mod_dir(mod_id: str, mods_dir: Path) -> Path:
    if not MOD_ID_RE.fullmatch(mod_id):
        raise ModError(f"Некорректный id мода: {mod_id!r}")
    if not mods_dir.is_dir():
        raise ModError(f"Мод '{mod_id}' не найден")

    root_resolved = mods_dir.resolve()
    target: Path | None = None
    direct = mods_dir / mod_id
    if direct.is_dir() and (direct / "mod.json").is_file():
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
        raise ModError(f"Мод '{mod_id}' не найден в {mods_dir}")
    resolved = target.resolve()
    if resolved.parent != root_resolved:
        raise ModError(f"Отказ доступа к пути вне папки модов: {target}")
    return resolved


def export_mod(mod_id: str, mods_dir: Path, out_path: Path) -> ExportResult:
    mod_dir = _locate_mod_dir(mod_id, mods_dir)
    manifest_path = mod_dir / "mod.json"
    try:
        manifest_raw = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception as err:
        raise ModError(f"Некорректный mod.json у '{mod_id}': {err}") from None
    parsed = _parse_manifest_dict(manifest_raw, mod_dir.name, mod_dir)

    files: list[Path] = []
    for path in sorted(mod_dir.rglob("*")):
        if path.is_symlink():
            raise ModError(f"Символические ссылки в моде запрещены: {path.relative_to(mod_dir)}")
        if not path.is_file():
            continue
        ext = path.suffix.lower()
        if ext in FORBIDDEN_PACK_EXTS:
            raise ModError(f"Мод содержит запрещённый формат файла ({ext}): {path.relative_to(mod_dir)}")
        if ext == ".json":
            try:
                json.loads(path.read_text(encoding="utf-8"))
            except Exception as err:
                raise ModError(f"Некорректный JSON '{path.relative_to(mod_dir)}': {err}") from None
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
                zi.external_attr = 0o644 << 16
                zf.writestr(zi, path.read_bytes())
        os.replace(tmp_zip, out_path)
    except Exception as err:
        if tmp_zip.exists():
            tmp_zip.unlink(missing_ok=True)
        raise ModError(f"Не удалось экспортировать мод '{parsed.id}': {err}") from None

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
