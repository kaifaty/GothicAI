"""Mod discovery, topological load-order resolution, and `.gmod`/`.zip` package management.

Mirrors the engine's `ContentRegistry::resolveLoadOrder` and `modkit::discoverMods` rules
(dependencies, optional load_after, conflicts, deterministic lexicographic Kahn ordering) and
`scripts/gothic_mod.py`'s `FORBIDDEN_PACK_EXTS` guard against original Gothic or source assets.
"""

from __future__ import annotations

import heapq
import json
import re
from collections.abc import Iterable
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .mod_archives import (
    DETERMINISTIC_ZIP_TIME as DETERMINISTIC_ZIP_TIME,
)
from .mod_archives import (
    FORBIDDEN_PACK_EXTS as FORBIDDEN_PACK_EXTS,
)
from .mod_archives import (
    MAX_ARCHIVE_DOWNLOAD_BYTES as MAX_ARCHIVE_DOWNLOAD_BYTES,
)
from .mod_archives import (
    MAX_ARCHIVE_UNCOMPRESSED_BYTES as MAX_ARCHIVE_UNCOMPRESSED_BYTES,
)
from .mod_archives import (
    SHA256_RE as SHA256_RE,
)
from .mod_archives import (
    ArchiveMeta as ArchiveMeta,
)
from .mod_archives import (
    ExportResult as ExportResult,
)
from .mod_archives import (
    export_mod as export_mod,
)
from .mod_archives import (
    install_archive as install_archive,
)
from .mod_archives import (
    install_from_url as install_from_url,
)
from .mod_archives import (
    normalize_sha256 as normalize_sha256,
)
from .mod_archives import (
    remove_mod as remove_mod,
)
from .mod_archives import (
    sha256_file as sha256_file,
)
from .mod_archives import (
    urllib as urllib,
)
from .mod_archives import (
    verify_archive as verify_archive,
)
from .mod_patches import (
    MAX_INFER_JSON_BYTES as MAX_INFER_JSON_BYTES,
)
from .mod_patches import (
    MAX_PATCH_FIELD_DEPTH as MAX_PATCH_FIELD_DEPTH,
)
from .mod_patches import (
    MAX_PATCH_FIELD_LEN as MAX_PATCH_FIELD_LEN,
)
from .mod_patches import (
    MAX_PATCH_FILE_BYTES as MAX_PATCH_FILE_BYTES,
)
from .mod_patches import (
    MAX_PATCH_PROVENANCE_EDITS as MAX_PATCH_PROVENANCE_EDITS,
)
from .mod_patches import (
    PatchConflictEntry as PatchConflictEntry,
)
from .mod_patches import (
    PatchDiagnostics as PatchDiagnostics,
)
from .mod_patches import (
    PatchProvenanceEntry as PatchProvenanceEntry,
)
from .mod_patches import (
    _expand_patch_fields as _expand_patch_fields,
)
from .mod_patches import (
    canonical_alias_id as canonical_alias_id,
)
from .mod_patches import (
    fields_conflict as fields_conflict,
)
from .mod_patches import (
    is_field_prefix_conflict as is_field_prefix_conflict,
)
from .mod_patches import (
    scan_patch_provenance as scan_patch_provenance,
)
from .prepared import PROFILE
from .versions import is_version_range, version_satisfies

if TYPE_CHECKING:
    from .settings import Config

__all__ = [
    "ArchiveMeta",
    "DETERMINISTIC_ZIP_TIME",
    "ExportResult",
    "FORBIDDEN_PACK_EXTS",
    "MAX_ARCHIVE_DOWNLOAD_BYTES",
    "MAX_ARCHIVE_UNCOMPRESSED_BYTES",
    "MAX_INFER_JSON_BYTES",
    "MAX_PATCH_FIELD_DEPTH",
    "MAX_PATCH_FIELD_LEN",
    "MAX_PATCH_FILE_BYTES",
    "MAX_PATCH_PROVENANCE_EDITS",
    "MODS_DIR",
    "MOD_ID_RE",
    "ModError",
    "ModInfo",
    "ModInventory",
    "PatchConflictEntry",
    "PatchDiagnostics",
    "PatchProvenanceEntry",
    "SDK_API_RE",
    "SHA256_RE",
    "canonical_alias_id",
    "effective_mods_dir",
    "ensure_mods_dir",
    "export_mod",
    "fields_conflict",
    "has_installed_mods",
    "inspect_mods",
    "install_archive",
    "install_from_url",
    "installed_games",
    "is_field_prefix_conflict",
    "normalize_sha256",
    "remove_mod",
    "resolve_game_profile",
    "scan_patch_provenance",
    "sha256_file",
    "toggle_mod",
    "verify_archive",
]

MODS_DIR = Path.home() / ".local" / "share" / "gothic-ai" / "mods"
MOD_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}$")
SDK_API_RE = re.compile(r"^\^?4\.0(?:\.0)?$")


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
    patch_count: int = 0
    conflict_count: int = 0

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
            "patch_count": self.patch_count,
            "conflict_count": self.conflict_count,
        }


@dataclass(frozen=True)
class ModInventory:
    dir: Path
    enabled: bool
    mods: list[ModInfo]
    load_order: list[str]
    errors: list[str]
    patches: PatchDiagnostics = field(default_factory=PatchDiagnostics)

    def plain(self) -> dict[str, Any]:
        return {
            "dir": str(self.dir),
            "enabled": self.enabled,
            "mods": [m.plain() for m in self.mods],
            "load_order": list(self.load_order),
            "errors": list(self.errors),
            "patches": self.patches.plain(),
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
    dependency_ranges: dict[str, str] = field(default_factory=dict)
    prepared_profile: str | None = None


def _package_dir(root: Path) -> Path:
    """Pin one installed generation. Loose packages continue to have a top-level mod.json."""
    pointer = root / "current"
    if (root / "mod.json").is_file() or not pointer.exists():
        return root
    try:
        if (root.is_symlink() or root.resolve().parent != root.absolute().parent.resolve()
                or pointer.is_symlink() or not pointer.is_file()):
            raise ValueError("invalid generation pointer")
        with pointer.open("rb") as stream:
            token = stream.read(33)
        if not re.fullmatch(rb"[0-9a-f]{32}", token):
            raise ValueError("invalid generation id")
        generation = root / token.decode("ascii")
        manifest = generation / "mod.json"
        if (generation.is_symlink() or generation.resolve().parent != root.resolve()
                or manifest.is_symlink() or not manifest.is_file()):
            raise ValueError("missing or unsafe generation")
        return generation
    except (OSError, ValueError, RuntimeError) as err:
        raise ModError(f"{root.name}/current: {err}") from None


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
        return any(
            child.is_dir() and ((child / "mod.json").is_file() or (child / "current").is_file())
            for child in mods_dir.iterdir()
        )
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

    direct = _package_dir(Path(raw).expanduser())
    if direct.is_dir() and (direct / "mod.json").is_file():
        try:
            data = json.loads((direct / "mod.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as err:
            raise ModError(f"Не удалось прочитать {direct / 'mod.json'}: {err}") from None
        parsed = _parse_manifest_dict(data, direct.name, direct)
        _validate_components(data, lambda name: (direct / name).read_bytes())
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


def _dependencies(raw: Any, label: str) -> tuple[list[str], dict[str, str]]:
    """Ids of the required mods and the versions required of them."""
    if not isinstance(raw, dict):
        return _str_list(raw, "dependencies", label), {}
    for dep, requirement in raw.items():
        if not isinstance(dep, str) or not dep:
            raise ModError(f"{label}: ключи 'dependencies' должны быть непустыми строками")
        if not is_version_range(requirement):
            raise ModError(
                f"{label}: некорректная версия {requirement!r} зависимости '{dep}' "
                '(ожидается "*", "1.2.3", "^1.2" или ">=1.2")'
            )
    return list(raw), dict(raw)


def _validate_components(manifest: dict, read_file) -> None:
    def valid_float(value) -> bool:
        return type(value) in (int, float) and abs(value) <= 3.4028234e38

    for name in _str_list(manifest.get("data"), "data", manifest["id"]):
        if "\\" in name or ":" in name or any(part in ("", ".", "..") for part in name.split("/")):
            raise ModError(f"{name}: invalid package data path")
        try:
            payload = json.loads(read_file(name))
        except (KeyError, OSError, ValueError) as err:
            raise ModError(f"{name}: invalid package data ({err})") from None
        if not isinstance(payload, dict):
            continue
        if "vob_physics" in payload:
            raise ModError(f"{name}: use placements or physics_rules in SDK 4")
        rows = payload.get("placements", [])
        if not isinstance(rows, list):
            raise ModError(f"{name}: invalid placements")
        for row in rows:
            if not isinstance(row, dict):
                raise ModError(f"{name}: invalid placement")
            kind = row.get("kind", "mob")
            if kind in ("npc", "item", "mob") and "components" not in row:
                continue
            key, parts = row.get("id"), row.get("components")
            if (kind != "entity" or not isinstance(key, str)
                    or row.keys() - {"id", "kind", "world_id", "pos", "yaw", "components", "disabled"}
                    or not isinstance(row.get("disabled", False), bool)
                    or not valid_float(row.get("yaw", 0))
                    or not re.fullmatch(manifest["id"] + r":[a-z0-9_.-]{1,128}", key)
                    or not isinstance(row.get("world_id"), str) or not row["world_id"]
                    or not isinstance(parts, dict) or not parts.keys() & {"model", "collision"}
                    or parts.keys() - {"model", "collision", "mass_kg"}):
                raise ModError(f"{name}: invalid entity placement {key}")
            for component in ("model", "collision"):
                if component in parts and (not isinstance(parts[component], str) or not parts[component]):
                    raise ModError(f"{name}: {key}: invalid {component}")
            if "mass_kg" in parts:
                mass = parts["mass_kg"]
                if "collision" not in parts or not valid_float(mass) or mass <= 0:
                    raise ModError(f"{name}: {key}: invalid mass_kg or missing collision")
            pos = row.get("pos")
            if isinstance(pos, dict):
                pos = [pos.get(axis) for axis in "xyz"]
            if (not isinstance(pos, list) or len(pos) != 3
                    or not all(valid_float(v) for v in pos)):
                raise ModError(f"{name}: {key}: invalid pos")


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
        raise ModError(f"{label}: неподдерживаемый sdk_api {sdk_api!r} (требуется SDK 4.0)")
    kind_raw = data.get("kind", "mod")
    if not isinstance(kind_raw, str) or kind_raw not in ("mod", "game"):
        raise ModError(f"{label}: поле 'kind' должно быть 'mod' или 'game'")
    title_raw = data.get("title") or data.get("name") or mod_id
    title = title_raw if isinstance(title_raw, str) and title_raw.strip() else mod_id
    desc_raw = data.get("description") or ""
    description = desc_raw if isinstance(desc_raw, str) else ""
    dependencies, dependency_ranges = _dependencies(data.get("dependencies"), label)
    prepared = data.get("prepared")
    if "prepared" in data and (not isinstance(prepared, dict) or prepared.get("profile") != PROFILE):
        raise ModError(f"{mod_id}: incompatible prepared profile")
    return _ParsedManifest(
        id=mod_id,
        version=version,  # as written: the engine compares it without trimming
        sdk_api=sdk_api,
        title=title.strip(),
        description=description.strip(),
        dependencies=dependencies,
        dependency_ranges=dependency_ranges,
        load_after=_str_list(data.get("load_after"), "load_after", label),
        conflicts=_str_list(data.get("conflicts"), "conflicts", label),
        path=mod_path,
        has_content=(mod_path / "content").is_dir(),
        kind=kind_raw,
        prepared_profile=prepared["profile"] if prepared else None,
    )


def inspect_mods(
    mods_dir: Path,
    disabled: Iterable[str] = (),
    *,
    master_enabled: bool = True,
    include_games: bool = False,
    active_game_dir: Path | None = None,
    _candidate: Path | None = None,
) -> ModInventory:
    disabled_set = {m.strip() for m in disabled if m and m.strip()}
    discovered: dict[str, _ParsedManifest] = {}
    games: dict[str, _ParsedManifest] = {}
    global_errors: list[str] = []

    # The engine resolves mods together with the active game, wherever that game lies.
    if active_game_dir is None and not include_games:
        gothic = {"id": "base_gothic", "version": "1.0.0", "sdk_api": "^4.0", "kind": "game"}
        games["base_gothic"] = _parse_manifest_dict(gothic, "base_gothic", mods_dir)
    elif active_game_dir is not None and not include_games:
        try:
            game_dir = _package_dir(active_game_dir)
            if (game_dir / "mod.json").is_file():
                raw = json.loads((game_dir / "mod.json").read_text(encoding="utf-8"))
                game = _parse_manifest_dict(raw, game_dir.name, game_dir)
                games[game.id] = game
        except (OSError, ValueError, ModError) as err:
            global_errors.append(f"{active_game_dir.name}/mod.json: {err}")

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
            try:
                if _candidate is not None and subdir == _candidate.parent:
                    subdir = _candidate
                else:
                    subdir = _package_dir(subdir)
                manifest_path = subdir / "mod.json"
                if not manifest_path.is_file():
                    continue
                raw = json.loads(manifest_path.read_text(encoding="utf-8"))
                if isinstance(raw, dict):
                    if raw.get("kind") == "game" and not include_games:
                        continue
                    if isinstance(raw.get("id"), str) and raw["id"] in disabled_set:
                        sdk = raw.get("sdk_api")
                        if not isinstance(sdk, str) or not SDK_API_RE.fullmatch(sdk):
                            continue
                parsed = _parse_manifest_dict(raw, subdir.name, subdir)
                if parsed.id not in disabled_set:
                    _validate_components(raw, lambda name, root=subdir: (root / name).read_bytes())
            except (OSError, ValueError, ModError) as err:
                global_errors.append(f"{subdir.name}/mod.json: {err}")
                continue
            if (parsed.kind == "game" and not include_games) or parsed.id in games:
                continue
            if parsed.id in discovered:
                global_errors.append(
                    f"Дублирующийся id мода '{parsed.id}' в папках "
                    f"'{discovered[parsed.id].path.name}' и '{subdir.name}'"
                )
                continue
            discovered[parsed.id] = parsed

    known = discovered | games
    per_mod_errors: dict[str, list[str]] = {mid: [] for mid in known}
    active_ids = {mid for mid in known if mid in games or mid not in disabled_set}

    for mid in sorted(active_ids):
        m = known[mid]
        for dep in m.dependencies:
            dependency = known.get(dep)
            if dependency is None:
                msg = f"Требует отсутствующий мод '{dep}'"
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
            elif dep not in active_ids:
                msg = f"Требует отключённый мод '{dep}'"
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
            elif m.prepared_profile and (
                dependency.kind != "game" or dependency.prepared_profile != m.prepared_profile
                or m.dependency_ranges.get(dep) != dependency.version
            ):
                msg = f"Incompatible prepared game '{dep}', requires {m.dependency_ranges.get(dep)}"
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
            elif not version_satisfies(dependency.version, m.dependency_ranges.get(dep, "*")):
                msg = (
                    f"Требует мод '{dep}' версии {m.dependency_ranges[dep]}, "
                    f"установлена {dependency.version}"
                )
                per_mod_errors[mid].append(msg)
                global_errors.append(f"{mid}: {msg}")
        for conflict in m.conflicts:
            if conflict in active_ids:
                msg = f"Конфликтует с включённым модом '{conflict}'"
                if msg not in per_mod_errors[mid]:
                    per_mod_errors[mid].append(msg)
                    global_errors.append(f"{mid}: {msg}")
                rev = f"Конфликтует с включённым модом '{mid}'"
                if rev not in per_mod_errors[conflict]:
                    per_mod_errors[conflict].append(rev)

    # Topological load order (Kahn's algorithm with lexicographic tie-breaking, matching C++ ContentRegistry).
    active_games = sorted(mid for mid in active_ids if known[mid].kind == "game")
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
        if "base_gothic" in active_ids and mid != "base_gothic" and mid not in edges["base_gothic"]:
            edges["base_gothic"].add(mid)
            indegree[mid] += 1
        m = known[mid]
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

    # The active game is listed apart from the mods.
    load_order = [mid for mid in load_order if mid not in games]
    cyclic = [mid for mid in cyclic if mid not in games]
    order_index = {mid: idx for idx, mid in enumerate(load_order)}
    ordered_ids = [*load_order, *cyclic, *sorted(mid for mid in discovered if mid in disabled_set)]
    ordered_dirs = [(mid, discovered[mid].path) for mid in load_order]
    patch_diag = scan_patch_provenance(ordered_dirs, active_game_dir=active_game_dir)
    patch_count_by_mod: dict[str, int] = {}
    conflict_count_by_mod: dict[str, int] = {}
    for p in patch_diag.provenance:
        patch_count_by_mod[p.mod_id] = patch_count_by_mod.get(p.mod_id, 0) + 1
    for c in patch_diag.conflicts:
        conflict_count_by_mod[c.mod_id] = conflict_count_by_mod.get(c.mod_id, 0) + 1
        if c.previous_mod_id and c.previous_mod_id != c.mod_id:
            conflict_count_by_mod[c.previous_mod_id] = conflict_count_by_mod.get(c.previous_mod_id, 0) + 1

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
            patch_count=patch_count_by_mod.get(m.id, 0),
            conflict_count=conflict_count_by_mod.get(m.id, 0),
        )
        for m in (discovered[mid] for mid in ordered_ids)
    ]
    return ModInventory(
        dir=mods_dir,
        enabled=master_enabled,
        mods=mods,
        load_order=load_order,
        errors=global_errors,
        patches=patch_diag,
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
