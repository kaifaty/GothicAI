"""GitHub-backed Mod Store client: fetches `catalog.json`, checks installed versions,
resolves missing dependencies in topological order, and installs `.gmod` packages with
mandatory SHA-256 verification.

Default source: `https://github.com/kaifaty/GothicAI/releases/download/mods-catalog/catalog.json`
Also accepts GitHub shorthand `github:<owner>/<repo>` (optionally `@<tag>`) or any `https://` URL.
"""

from __future__ import annotations

import json
import re
import urllib.error
import urllib.request
from collections.abc import Callable, Iterable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Literal
from urllib.parse import urlsplit

from .mods import (
    MOD_ID_RE,
    SDK_API_RE,
    ModError,
    ModInfo,
    inspect_mods,
    install_from_url,
    normalize_sha256,
)

DEFAULT_CATALOG_REPO = "kaifaty/GothicAI"
DEFAULT_CATALOG_TAG = "mods-catalog"
DEFAULT_CATALOG_URL = (
    f"https://github.com/{DEFAULT_CATALOG_REPO}/releases/download/{DEFAULT_CATALOG_TAG}/catalog.json"
)
MAX_CATALOG_BYTES = 2 * 1024 * 1024  # 2 MiB hard cap for catalog.json
_GITHUB_SHORTHAND_RE = re.compile(
    r"^github:(?P<owner>[A-Za-z0-9_.-]+)/(?P<repo>[A-Za-z0-9_.-]+)(?:@(?P<tag>[A-Za-z0-9_.-]+))?$"
)

CatalogStatus = Literal["not_installed", "installed", "update_available"]


@dataclass(frozen=True)
class CatalogEntry:
    id: str
    version: str
    sdk_api: str
    title: str
    description: str
    dependencies: list[str]
    load_after: list[str]
    conflicts: list[str]
    url: str
    sha256: str
    size_bytes: int
    kind: Literal["mod", "game"] = "mod"
    author: str = ""
    tags: list[str] = field(default_factory=list)
    homepage: str = ""
    installed_version: str | None = None
    status: CatalogStatus = "not_installed"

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
            "url": self.url,
            "sha256": self.sha256,
            "size_bytes": self.size_bytes,
            "author": self.author,
            "tags": list(self.tags),
            "homepage": self.homepage,
            "installed_version": self.installed_version,
            "status": self.status,
        }


@dataclass(frozen=True)
class CatalogView:
    source: str
    url: str
    mods: list[CatalogEntry]

    def plain(self) -> dict[str, Any]:
        return {
            "source": self.source,
            "url": self.url,
            "mods": [m.plain() for m in self.mods],
        }


def resolve_catalog_url(raw: str | None) -> str:
    if raw is None or not raw.strip():
        return DEFAULT_CATALOG_URL
    text = raw.strip()
    if text.lower().startswith("github:"):
        m = _GITHUB_SHORTHAND_RE.fullmatch(text)
        if not m:
            raise ModError(
                f"Некорректный адрес GitHub-каталога: {text!r} "
                "(ожидается github:owner/repo или github:owner/repo@tag)"
            )
        owner = m.group("owner")
        repo = m.group("repo")
        tag = m.group("tag") or DEFAULT_CATALOG_TAG
        return f"https://github.com/{owner}/{repo}/releases/download/{tag}/catalog.json"

    parts = urlsplit(text)
    if parts.scheme.lower() != "https" or not parts.netloc:
        raise ModError(
            "Адрес каталога должен начинаться с https:// или github:owner/repo"
        )
    return text


def _str_list(raw: Any, field_name: str, label: str) -> list[str]:
    if raw is None:
        return []
    if not isinstance(raw, list) or not all(isinstance(x, str) and x.strip() for x in raw):
        raise ModError(f"{label}: поле '{field_name}' должно быть списком строк")
    return [x.strip() for x in raw]


def _parse_catalog_payload(
    raw_bytes: bytes,
    source_label: str,
    url: str,
    installed_versions: dict[str, str],
) -> CatalogView:
    try:
        data = json.loads(raw_bytes.decode("utf-8"))
    except Exception as err:
        raise ModError(f"Некорректный JSON каталога: {err}") from None
    if not isinstance(data, dict) or data.get("schema_version") != 1:
        raise ModError("Неподдерживаемый формат каталога (ожидается schema_version = 1)")
    raw_mods = data.get("mods")
    if not isinstance(raw_mods, list):
        raise ModError("В каталоге отсутствует список 'mods'")

    entries: list[CatalogEntry] = []
    seen: set[str] = set()
    for idx, item in enumerate(raw_mods):
        label = f"catalog[{idx}]"
        if not isinstance(item, dict):
            raise ModError(f"{label}: запись мода должна быть объектом")
        mod_id = item.get("id")
        if not isinstance(mod_id, str) or not MOD_ID_RE.fullmatch(mod_id):
            raise ModError(f"{label}: некорректный id мода {mod_id!r}")
        if mod_id in seen:
            raise ModError(f"Дублирующийся id мода '{mod_id}' в каталоге")
        seen.add(mod_id)

        version = item.get("version")
        if not isinstance(version, str) or not version.strip():
            raise ModError(f"{mod_id}: отсутствует строка 'version'")
        version = version.strip()

        sdk_api = str(item.get("sdk_api") or "1.0.0").strip()
        if not SDK_API_RE.fullmatch(sdk_api):
            raise ModError(f"{mod_id}: неподдерживаемый sdk_api {sdk_api!r}")

        kind_raw = item.get("kind", "mod")
        if kind_raw not in ("mod", "game"):
            raise ModError(f"{mod_id}: поле 'kind' должно быть 'mod' или 'game'")
        kind: Literal["mod", "game"] = "game" if kind_raw == "game" else "mod"

        pkg_url = item.get("url")
        if not isinstance(pkg_url, str) or not pkg_url.strip():
            raise ModError(f"{mod_id}: отсутствует https:// ссылка 'url'")
        pkg_url = pkg_url.strip()
        pkg_parts = urlsplit(pkg_url)
        if pkg_parts.scheme.lower() != "https" or not pkg_parts.netloc:
            raise ModError(f"{mod_id}: ссылка в каталоге должна быть https:// ({pkg_url!r})")

        sha = normalize_sha256(item.get("sha256") if isinstance(item.get("sha256"), str) else None)
        if sha is None:
            raise ModError(f"{mod_id}: отсутствует обязательный 'sha256'")

        size_raw = item.get("size_bytes", 0)
        size_bytes = int(size_raw) if isinstance(size_raw, int) and size_raw >= 0 else 0

        title_raw = item.get("title") or item.get("name") or mod_id
        title = title_raw.strip() if isinstance(title_raw, str) and title_raw.strip() else mod_id
        desc = item.get("description") if isinstance(item.get("description"), str) else ""
        author = item.get("author") if isinstance(item.get("author"), str) else ""
        homepage = item.get("homepage") if isinstance(item.get("homepage"), str) else ""

        inst_ver = installed_versions.get(mod_id)
        if inst_ver is None:
            status: CatalogStatus = "not_installed"
        elif inst_ver == version:
            status = "installed"
        else:
            status = "update_available"

        entries.append(
            CatalogEntry(
                id=mod_id,
                version=version,
                sdk_api=sdk_api,
                kind=kind,
                title=title,
                description=desc.strip(),
                dependencies=_str_list(item.get("dependencies"), "dependencies", mod_id),
                load_after=_str_list(item.get("load_after"), "load_after", mod_id),
                conflicts=_str_list(item.get("conflicts"), "conflicts", mod_id),
                url=pkg_url,
                sha256=sha,
                size_bytes=size_bytes,
                author=author.strip(),
                tags=_str_list(item.get("tags"), "tags", mod_id),
                homepage=homepage.strip(),
                installed_version=inst_ver,
                status=status,
            )
        )

    entries.sort(key=lambda e: (e.title.lower(), e.id))
    return CatalogView(source=source_label, url=url, mods=entries)


def fetch_catalog(
    source: str | None,
    mods_dir: Path,
    disabled: Iterable[str] = (),
    *,
    timeout_s: float = 15.0,
    max_bytes: int = MAX_CATALOG_BYTES,
    _opener: Callable[..., Any] | None = None,
) -> CatalogView:
    url = resolve_catalog_url(source)
    source_label = (source or "").strip() or f"github:{DEFAULT_CATALOG_REPO}"
    opener = _opener or urllib.request.urlopen
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "GothicAI-Launcher/1.4",
            "Accept": "application/json",
        },
    )

    try:
        resp_ctx = opener(req, timeout=timeout_s)
    except urllib.error.HTTPError as err:
        if err.code == 404:
            raise ModError(
                f"Каталог не найден по адресу {url} (HTTP 404). "
                "Проверьте, опубликован ли релиз mods-catalog на GitHub."
            ) from None
        raise ModError(f"Сервер каталога вернул HTTP {err.code}") from None
    except urllib.error.URLError as err:
        raise ModError(f"Не удалось загрузить каталог модов: {err.reason}") from None
    except OSError as err:
        raise ModError(f"Не удалось загрузить каталог модов: {err}") from None

    chunks: list[bytes] = []
    total = 0
    with resp_ctx as resp:
        while True:
            chunk = resp.read(64 * 1024)
            if not chunk:
                break
            total += len(chunk)
            if total > max_bytes:
                raise ModError(f"Файл каталога превышает лимит ({max_bytes // (1024 * 1024)} МБ)")
            chunks.append(chunk)

    inv = inspect_mods(mods_dir, disabled, include_games=True)
    installed_versions = {m.id: m.version for m in inv.mods}
    return _parse_catalog_payload(b"".join(chunks), source_label, url, installed_versions)


def resolve_catalog_install_plan(
    catalog: CatalogView,
    mod_id: str,
    installed_ids: set[str],
) -> list[CatalogEntry]:
    by_id = {m.id: m for m in catalog.mods}
    if mod_id not in by_id:
        raise ModError(f"Мод '{mod_id}' не найден в каталоге")

    plan: list[CatalogEntry] = []
    visiting: set[str] = set()
    visited: set[str] = set()

    def visit(cur_id: str, is_root: bool) -> None:
        if cur_id in visited:
            return
        if cur_id in visiting:
            raise ModError(f"Циклическая зависимость в каталоге: '{cur_id}'")
        if not is_root and cur_id in installed_ids:
            return
        entry = by_id.get(cur_id)
        if entry is None:
            raise ModError(
                f"Мод '{mod_id}' требует отсутствующую зависимость '{cur_id}', "
                "которой нет ни локально, ни в каталоге"
            )
        visiting.add(cur_id)
        for dep in entry.dependencies:
            visit(dep, False)
        visiting.remove(cur_id)
        visited.add(cur_id)
        plan.append(entry)

    visit(mod_id, True)
    return plan


def install_from_catalog(
    source: str | None,
    mod_id: str,
    mods_dir: Path,
    disabled: Iterable[str] = (),
    *,
    timeout_s: float = 30.0,
    _opener: Callable[..., Any] | None = None,
) -> tuple[list[ModInfo], CatalogView]:
    catalog = fetch_catalog(source, mods_dir, disabled, timeout_s=min(timeout_s, 15.0), _opener=_opener)
    inv = inspect_mods(mods_dir, disabled, include_games=True)
    installed_ids = {m.id for m in inv.mods}
    plan = resolve_catalog_install_plan(catalog, mod_id, installed_ids)

    installed_list: list[ModInfo] = []
    for entry in plan:
        info, _digest = install_from_url(
            entry.url,
            mods_dir,
            expected_sha256=entry.sha256,
            timeout_s=timeout_s,
            _opener=_opener,
        )
        installed_list.append(info)

    refreshed_inv = inspect_mods(mods_dir, disabled, include_games=True)
    installed_versions = {m.id: m.version for m in refreshed_inv.mods}
    refreshed_entries = []
    for entry in catalog.mods:
        inst_ver = installed_versions.get(entry.id)
        st: CatalogStatus = (
            "not_installed"
            if inst_ver is None
            else ("installed" if inst_ver == entry.version else "update_available")
        )
        refreshed_entries.append(
            CatalogEntry(
                id=entry.id,
                version=entry.version,
                sdk_api=entry.sdk_api,
                kind=entry.kind,
                title=entry.title,
                description=entry.description,
                dependencies=entry.dependencies,
                load_after=entry.load_after,
                conflicts=entry.conflicts,
                url=entry.url,
                sha256=entry.sha256,
                size_bytes=entry.size_bytes,
                author=entry.author,
                tags=entry.tags,
                homepage=entry.homepage,
                installed_version=inst_ver,
                status=st,
            )
        )
    return installed_list, CatalogView(source=catalog.source, url=catalog.url, mods=refreshed_entries)
