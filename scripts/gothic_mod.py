#!/usr/bin/env python3
"""GothicAI Modkit CLI (`gothic-mod`).

Commands:
  new <mod_id> [--dir <parent_dir>]     Scaffold a new mod skeleton.
  validate <mods_dir>                   Validate manifests, data/patches, and Luau scripts.
  check <mods_dir>                      Full check: manifests, content/ JSON, C++ runner & optional luau-analyze.
  test <mods_dir>                       Run headless vertical-slice test via gothic-mod-runner.
  inspect-save <save_path> [--json]     Inspect modkit sections inside a .sav archive.
  make-save <mods_dir> <out_save>       Start the mods in an empty world and save their state.
  check-upgrade <save> <mods_dir>       Check updated mods against a save of the previous versions.
  sdk-export <out_dir>                  Export SDK v4 Luau types & Markdown reference.
  build-world <scene.glb> --out <dir>   Build a standalone world package from a Blender/glTF .glb scene.
  build-meshes <meshes> --out <dir>     Compile static GLBs into a reusable mesh archive.
  pack <mod_dir> <out_zip>              Package a validated mod directory into a deterministic .gmod/.zip archive.
  verify <archive> [--sha256 <hex>]     Validate a .gmod/.zip archive offline and verify optional SHA-256.
  install <archive> <mods_dir>          Verify and install a .gmod package with the launcher.
  pack-catalog <mods_dir> <out_dir>     Package all mods in a directory and write a catalog.json release index.
  validate-catalog <catalog_json>       Validate a catalog.json or community-catalog.json file.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path, PurePosixPath

MOD_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}$")
SDK_API_RE = re.compile(r"^\^?4\.0(?:\.0)?$")
CANONICAL_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}:[a-z0-9_./-]{1,128}$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
MAX_ARCHIVE_UNCOMPRESSED_BYTES = 512 * 1024 * 1024
FORBIDDEN_PACK_EXTS = frozenset({
    ".vdf", ".zen", ".dat", ".bik", ".sav", ".blend",
    ".mrm", ".mdm", ".man", ".mdh", ".mms", ".tex", ".sgt", ".dls",
})
DETERMINISTIC_ZIP_TIME = (2026, 1, 1, 0, 0, 0)
SAVE_TAG = b"OpenGothic/Save\0"

REPO_ROOT = Path(__file__).resolve().parent.parent
_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)

sys.path.insert(0, str(REPO_ROOT / "launcher/core/src"))

import gothic_mod_schemas  # noqa: E402
from gothic_launcher import mods, prepared  # noqa: E402


CANONICAL_DATA_SECTIONS = (
    "items", "recipes", "quests", "dialogs", "chapters", "triggers",
    "factions", "worlds", "npcs", "mobs", "spells", "statuses",
    "trades", "trophies", "placements", "routines", "activities",
    "strings", "ou", "svm",
)


def find_runner() -> Path | None:
    env_bin = os.environ.get("GOTHIC_MOD_RUNNER")
    if env_bin:
        p = Path(env_bin)
        if p.is_file():
            return p
    candidates = [
        REPO_ROOT / "Jivat" / "build" / "jivat" / "gothic-mod-runner",
        REPO_ROOT / "Jivat" / "build-linux" / "jivat" / "gothic-mod-runner",
        REPO_ROOT / "Jivat" / "build" / "gothic-mod-runner",
    ]
    for cand in candidates:
        if cand.is_file():
            return cand
    return None


def _is_safe_rel_path(rel: str) -> bool:
    if not isinstance(rel, str) or not rel or rel.startswith("/") or "\\" in rel or ":" in rel:
        return False
    parts = PurePosixPath(rel).parts
    return bool(parts) and all(p not in ("", ".", "..") for p in parts)


def _is_safe_script_rel(rel: str) -> bool:
    return _is_safe_rel_path(rel) and rel.endswith(".luau")


def validate_mod_dir_python(mod_dir: Path, *, schemas_dir: Path | None = None) -> list[str]:
    errors: list[str] = []
    manifest_path = mod_dir / "mod.json"
    if not manifest_path.is_file():
        return [f"{mod_dir}: missing mod.json"]
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception as exc:
        return [f"{manifest_path}: invalid JSON ({exc})"]

    if not isinstance(manifest, dict):
        return [f"{manifest_path}: root must be an object"]

    mod_id = manifest.get("id")
    if not isinstance(mod_id, str) or not MOD_ID_RE.fullmatch(mod_id):
        errors.append(f"{manifest_path}: invalid 'id' ({mod_id!r})")
    version = manifest.get("version")
    if not isinstance(version, str) or not version.strip():
        errors.append(f"{manifest_path}: missing string 'version'")
    sdk_api = manifest.get("sdk_api")
    if not isinstance(sdk_api, str) or not SDK_API_RE.fullmatch(sdk_api):
        errors.append(f"{manifest_path}: invalid 'sdk_api' ({sdk_api!r}; expected SDK 4.0)")
    kind = manifest.get("kind")
    if kind is not None and kind not in ("mod", "game"):
        errors.append(f"{manifest_path}: invalid 'kind' ({kind!r}; expected 'mod' or 'game')")

    mod_root_resolved = mod_dir.resolve()
    allowed_namespaces = {mod_id} if isinstance(mod_id, str) else set()
    if mod_id == "base_gothic":
        allowed_namespaces.add("gothic")

    for field in ("data", "patches", "ui"):
        files = manifest.get(field, [])
        if not isinstance(files, list):
            errors.append(f"{manifest_path}: '{field}' must be a list")
            continue
        for rel in files:
            if not _is_safe_rel_path(rel):
                errors.append(f"{manifest_path}: unsafe {field} path {rel!r}")
                continue
            target = mod_dir / rel
            try:
                target.resolve().relative_to(mod_root_resolved)
            except Exception:
                errors.append(f"{manifest_path}: {field} path escapes mod root: {rel!r}")
                continue
            if not target.is_file():
                errors.append(f"{manifest_path}: missing {field} file '{rel}'")
                continue
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception as exc:
                errors.append(f"{target}: invalid JSON ({exc})")
                continue
            if field == "data" and isinstance(payload, dict) and isinstance(mod_id, str):
                for section in CANONICAL_DATA_SECTIONS:
                    entries = payload.get(section)
                    if not isinstance(entries, list):
                        continue
                    for entry in entries:
                        eid = entry.get("id") if isinstance(entry, dict) else None
                        if not isinstance(eid, str) or not CANONICAL_ID_RE.match(eid):
                            errors.append(f"{target}: invalid {section} id {eid!r}")
                        elif eid.split(":", 1)[0] not in allowed_namespaces:
                            errors.append(
                                f"{target}: {section} id '{eid}' must belong to namespace '{mod_id}:'"
                            )
                if "rules" in payload and not isinstance(payload["rules"], dict):
                    errors.append(f"{target}: 'rules' must be an object")

    try:
        schema_errors = gothic_mod_schemas.validate_mod_schemas(mod_dir, manifest, schemas_dir=schemas_dir)
        errors.extend(schema_errors)
    except Exception as exc:
        errors.append(f"{manifest_path}: schema validation error ({exc})")

    scripts_field = manifest.get("scripts")
    if scripts_field is not None:
        if not isinstance(scripts_field, list):
            errors.append(f"{manifest_path}: 'scripts' must be a list")
        else:
            for rel in scripts_field:
                if not _is_safe_script_rel(rel):
                    errors.append(f"{manifest_path}: unsafe script path {rel!r}")
                    continue
                target = mod_dir / rel
                try:
                    resolved = target.resolve()
                    resolved.relative_to(mod_root_resolved)
                except Exception:
                    errors.append(f"{manifest_path}: script path escapes mod root: {rel!r}")
                    continue
                if not target.is_file():
                    errors.append(f"{manifest_path}: missing script file '{rel}'")
                else:
                    try:
                        target.read_text(encoding="utf-8")
                    except Exception as exc:
                        errors.append(f"{target}: invalid UTF-8 script ({exc})")
    else:
        for default_rel in ("scripts/items.luau", "scripts/spells.luau", "scripts/main.luau"):
            target = mod_dir / default_rel
            if target.exists():
                if not target.is_file():
                    errors.append(f"{manifest_path}: expected script file '{default_rel}'")
                    continue
                try:
                    resolved = target.resolve()
                    resolved.relative_to(mod_root_resolved)
                    target.read_text(encoding="utf-8")
                except Exception as exc:
                    errors.append(f"{target}: invalid script '{default_rel}' ({exc})")

    schema_index = gothic_mod_schemas.load_schema_index(schemas_dir)
    is_base_cache = gothic_mod_schemas.is_base_cache_dir(mod_dir, schema_index)
    content_dir = mod_dir / "content"
    if content_dir.is_dir():
        for dirpath, dirnames, filenames in os.walk(content_dir):
            dirnames.sort()
            rel_dir = Path(dirpath).relative_to(mod_dir).as_posix()
            if is_base_cache:
                dirnames[:] = [
                    d for d in dirnames
                    if not gothic_mod_schemas.is_ignored_base_artifact(f"{rel_dir}/{d}", schema_index)
                ]
            for fname in sorted(filenames):
                path = Path(dirpath) / fname
                ext = path.suffix.lower()
                if ext in FORBIDDEN_PACK_EXTS:
                    errors.append(f"{path}: forbidden original/source asset format '{ext}' in mod content/")
                elif ext == ".json":
                    try:
                        json.loads(path.read_text(encoding="utf-8"))
                    except Exception as exc:
                        errors.append(f"{path}: invalid JSON ({exc})")
    return errors


def cmd_new(args: argparse.Namespace) -> int:
    mod_id: str = args.mod_id
    if not MOD_ID_RE.fullmatch(mod_id):
        print(f"Error: invalid mod id '{mod_id}' (expected [a-z][a-z0-9_]*)", file=sys.stderr)
        return 1

    root = Path(args.dir).resolve() / mod_id
    if root.exists():
        print(f"Error: destination already exists: {root}", file=sys.stderr)
        return 1

    (root / "data").mkdir(parents=True, exist_ok=True)
    (root / "patches").mkdir(parents=True, exist_ok=True)
    (root / "scripts").mkdir(parents=True, exist_ok=True)

    manifest = {
        "id": mod_id,
        "version": "0.1.0",
        "sdk_api": "^4.0",
        "state_schema": 1,
        "data": ["data/items.json"],
        "patches": [],
    }
    (root / "mod.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    items = {
        "items": [
            {
                "id": f"{mod_id}:example_token",
                "name": f"{mod_id} Token",
                "description": "Example item created by gothic-mod new.",
                "visual": "ItMi_Gold.3DS",
                "category": "misc",
                "base_value": 10,
                "stackable": True,
            }
        ]
    }
    (root / "data" / "items.json").write_text(json.dumps(items, indent=2) + "\n", encoding="utf-8")

    script = (
        f"-- Entry script for mod '{mod_id}' (GothicAI Modkit SDK v4)\n"
        f'log.info("{mod_id} initialized")\n'
    )
    (root / "scripts" / "main.luau").write_text(script, encoding="utf-8")

    print(f"Created mod scaffold at {root}")
    return 0


def cmd_validate(args: argparse.Namespace) -> int:
    target = Path(args.mods_dir).resolve()
    if not target.is_dir():
        print(f"Error: directory not found: {target}", file=sys.stderr)
        return 1

    try:
        target = mods._package_dir(target)
        # A generation's siblings are inactive revisions. Validate the installed
        # overlay with its game and the active packages in the installation.
        if (target.parent / "current").is_file() and (target / "mod.json").is_file():
            if mods._package_dir(target.parent) != target:
                raise mods.ModError(f"{target}: inactive package generation")
            target = target.parent.parent
        if (target / "mod.json").is_file():
            mod_dirs = [target]
        else:
            active = (mods._package_dir(p) for p in target.iterdir() if p.is_dir())
            mod_dirs = sorted(p for p in active if (p / "mod.json").is_file())
    except mods.ModError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    args.active_dirs = mod_dirs
    if not mod_dirs:
        print(f"Error: no mod.json found in {target}", file=sys.stderr)
        return 1

    schemas_dir = Path(args.schemas_dir).resolve() if getattr(args, "schemas_dir", None) else None
    all_errors: list[str] = []
    for d in mod_dirs:
        all_errors.extend(validate_mod_dir_python(d, schemas_dir=schemas_dir))
        if not all_errors:
            manifest = json.loads((d / "mod.json").read_text(encoding="utf-8"))
            if "prepared" in manifest:
                try:
                    prepared.validate_prepared(manifest, {
                        p.relative_to(d).as_posix(): p.read_bytes() for p in d.rglob("*") if p.is_file()
                    })
                except (ValueError, OSError) as exc:
                    all_errors.append(str(exc))
    if all_errors:
        for err in all_errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1

    runner = find_runner()
    if runner is not None and not args.python_only:
        is_single_mod = (target / "mod.json").is_file()
        if is_single_mod:
            manifest = json.loads((target / "mod.json").read_text(encoding="utf-8"))
            if manifest.get("kind") == "game":
                proc = subprocess.run([str(runner), "--validate-package", str(target)], check=False)
                return proc.returncode
            proc = subprocess.run([str(runner), "--validate", str(target.parent)], check=False)
            return proc.returncode
        game_dirs: list[Path] = []
        non_game = False
        for d in mod_dirs:
            manifest = json.loads((d / "mod.json").read_text(encoding="utf-8"))
            if manifest.get("kind") == "game":
                game_dirs.append(d)
            else:
                non_game = True
        if len(game_dirs) == 1 and "prepared" in json.loads((game_dirs[0] / "mod.json").read_bytes()):
            return subprocess.run([str(runner), "--validate-package", str(game_dirs[0]), str(target)]).returncode
        if non_game:
            proc = subprocess.run([str(runner), "--validate", str(target)], check=False)
            if proc.returncode != 0:
                return proc.returncode
        for gd in game_dirs:
            proc = subprocess.run([str(runner), "--validate-package", str(gd)], check=False)
            if proc.returncode != 0:
                return proc.returncode
        return 0

    print(f"Validated {len(mod_dirs)} mod(s) (static manifest/data check)")
    return 0


def cmd_test(args: argparse.Namespace) -> int:
    runner = find_runner()
    if runner is None:
        print("Error: gothic-mod-runner binary not found; build target gothic-mod-runner first.", file=sys.stderr)
        return 1
    proc = subprocess.run([str(runner), "--run-vertical-slice", str(Path(args.mods_dir).resolve())], check=False)
    return proc.returncode


def cmd_sdk_export(args: argparse.Namespace) -> int:
    runner = find_runner()
    if runner is None:
        print("Error: gothic-mod-runner binary not found; build target gothic-mod-runner first.", file=sys.stderr)
        return 1
    proc = subprocess.run([str(runner), "--export-sdk", str(Path(args.out_dir).resolve())], check=False)
    return proc.returncode


def cmd_check(args: argparse.Namespace) -> int:
    rc = cmd_validate(args)
    if rc != 0:
        return rc
    luau_analyze = shutil.which("luau-analyze")
    sdk_defs = REPO_ROOT / "sdk" / "v4" / "gothic_sdk.d.luau"
    if not sdk_defs.is_file():
        sdk_defs = REPO_ROOT / "sdk" / "v1" / "gothic_sdk.d.luau"
    luau_files = sorted(p for d in args.active_dirs for p in d.rglob("*.luau") if p.is_file())
    if luau_files and luau_analyze and sdk_defs.is_file():
        proc = subprocess.run(
            [luau_analyze, f"--defs={sdk_defs}", *[str(p) for p in luau_files]],
            check=False,
        )
        if proc.returncode != 0:
            return proc.returncode
    elif getattr(args, "strict_luau", False) and luau_files and not luau_analyze:
        print("Error: --strict-luau requested but 'luau-analyze' is not on PATH", file=sys.stderr)
        return 1
    return 0


def inspect_save_archive(save_path: Path) -> dict[str, object]:
    with zipfile.ZipFile(save_path, "r") as zf:
        names = sorted(zf.namelist())
        version: int | None = None
        if "header" in names:
            raw = zf.read("header")
            if len(raw) >= len(SAVE_TAG) + 2 and raw.startswith(SAVE_TAG):
                version = int.from_bytes(raw[len(SAVE_TAG) : len(SAVE_TAG) + 2], "little")
        mod_entries: dict[str, object] = {}
        for name in names:
            if not name.startswith("mods/"):
                continue
            raw_bytes = zf.read(name)
            try:
                mod_entries[name] = json.loads(raw_bytes.decode("utf-8"))
            except Exception:
                mod_entries[name] = f"<binary {len(raw_bytes)} bytes>"
        return {
            "save": str(save_path),
            "version": version,
            "mod_files": sorted(mod_entries.keys()),
            "mods": mod_entries,
        }


def cmd_inspect_save(args: argparse.Namespace) -> int:
    save_path = Path(args.save_path).resolve()
    if not save_path.is_file():
        print(f"Error: save file not found: {save_path}", file=sys.stderr)
        return 1
    try:
        info = inspect_save_archive(save_path)
    except Exception as exc:
        print(f"Error: failed to read save archive '{save_path}': {exc}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(info, indent=2, ensure_ascii=False))
        return 0
    print(f"Save: {info['save']} (version={info['version']})")
    mod_files: list[str] = info["mod_files"]  # type: ignore[assignment]
    if not mod_files:
        print("  No mods/* sections in save.")
        return 0
    mods_map: dict[str, object] = info["mods"]  # type: ignore[assignment]
    manifest = mods_map.get("mods/manifest.json")
    if isinstance(manifest, dict):
        active = manifest.get("mods", [])
        if isinstance(active, list):
            print(f"  Active mods ({len(active)}):")
            for m in active:
                if isinstance(m, dict):
                    print(f"    - {m.get('id')}@{m.get('version')} (schema={m.get('state_schema')})")
    print(f"  Sections ({len(mod_files)}): {', '.join(mod_files)}")
    return 0


def _run_runner(*args: str) -> int:
    runner = find_runner()
    if runner is None:
        print("Error: gothic-mod-runner binary not found; build target gothic-mod-runner first.", file=sys.stderr)
        return 1
    return subprocess.run([str(runner), *args], check=False).returncode


def cmd_make_save(args: argparse.Namespace) -> int:
    return _run_runner("--make-save", str(Path(args.mods_dir).resolve()), str(Path(args.out_save).resolve()))


def cmd_check_upgrade(args: argparse.Namespace) -> int:
    options = [
        value for name in ("game", "out") if getattr(args, name)
        for value in (f"--{name}", str(Path(getattr(args, name)).resolve()))
    ]
    return _run_runner(
        "--check-upgrade", str(Path(args.save_path).resolve()), str(Path(args.mods_dir).resolve()), *options
    )


def _pack_mod_dir(mod_dir: Path, out_zip: Path, converter: str = "content-convert") -> tuple[dict[str, object], str, int]:
    errors = validate_mod_dir_python(mod_dir)
    for path in sorted(mod_dir.rglob("*")):
        if path.is_symlink():
            errors.append(f"{path}: symlinks are forbidden in .gmod packages")
        elif path.is_file() and path.suffix.lower() in FORBIDDEN_PACK_EXTS:
            errors.append(f"{path}: forbidden original/source asset format '{path.suffix.lower()}'")
    if errors:
        raise ValueError("\n".join(errors))

    manifest = json.loads((mod_dir / "mod.json").read_text(encoding="utf-8"))
    mod_id = str(manifest["id"])
    out_zip = out_zip.resolve()
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    if "distribution" in manifest and out_zip.is_relative_to(mod_dir.resolve()):
        raise ValueError("place the output archive outside the project")
    contents = None
    if "distribution" in manifest:
        if gothic_mod_schemas.is_base_cache_dir(mod_dir, gothic_mod_schemas.load_schema_index()):
            raise ValueError(f"{mod_id}: cannot distribute a local base cache")
        import gothic_mod_prepared

        try:
            contents = gothic_mod_prepared.build(mod_dir, manifest, converter)
        except (KeyError, ValueError, OSError, TypeError, AttributeError) as exc:
            raise ValueError(f"{mod_id}: {exc}") from exc
    elif "prepared" in manifest:
        raise ValueError(f"{mod_id}: use launcher export for an installed generation")
    paths = sorted(contents) if contents is not None else sorted(
        p.relative_to(mod_dir).as_posix() for p in mod_dir.rglob("*") if p.is_file() and p.resolve() != out_zip
    )
    with tempfile.TemporaryDirectory(dir=out_zip.parent) as tmp:
        staged = Path(tmp) / "package.gmod"
        with zipfile.ZipFile(staged, "w") as zf:
            for path in paths:
                zi = zipfile.ZipInfo(f"{mod_id}/{path}", date_time=DETERMINISTIC_ZIP_TIME)
                zi.compress_type = zipfile.ZIP_DEFLATED
                if contents is not None and path.endswith((".jsk", ".dds")):
                    zi.compress_type = zipfile.ZIP_STORED
                zi.external_attr = 0o644 << 16
                zf.writestr(zi, contents[path] if contents is not None else (mod_dir / path).read_bytes())
        if contents is not None:
            verify_gmod_archive(staged)
        os.replace(staged, out_zip)
    raw = out_zip.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    return manifest, digest, len(raw)


def verify_gmod_archive(archive_path: Path, expected_sha256: str | None = None) -> dict[str, object]:
    if not archive_path.is_file():
        raise ValueError(f"archive not found: {archive_path}")
    raw = archive_path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if expected_sha256:
        exp = expected_sha256.strip().lower()
        if exp.startswith("sha256:"):
            exp = exp[len("sha256:") :].strip()
        if not SHA256_RE.fullmatch(exp):
            raise ValueError("invalid --sha256 (expected 64 hex chars)")
        if digest != exp:
            raise ValueError(f"SHA-256 mismatch: expected {exp}, got {digest}")

    with zipfile.ZipFile(archive_path, "r") as zf:
        files: list[tuple[zipfile.ZipInfo, PurePosixPath]] = []
        total_size = 0
        for info in zf.infolist():
            name = info.filename
            if not name or "\0" in name or "\\" in name:
                raise ValueError(f"unsafe archive path: {name!r}")
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                raise ValueError(f"symlinks are forbidden in archive: {name!r}")
            rel = PurePosixPath(name)
            if rel.is_absolute() or any(part in ("..", "") or ":" in part for part in rel.parts):
                raise ValueError(f"unsafe archive path: {name!r}")
            if info.is_dir():
                continue
            total_size += info.file_size
            if total_size > MAX_ARCHIVE_UNCOMPRESSED_BYTES:
                raise ValueError("archive exceeds 512 MiB uncompressed limit")
            if rel.suffix.lower() in FORBIDDEN_PACK_EXTS:
                raise ValueError(f"forbidden format '{rel.suffix.lower()}' in archive: {rel.as_posix()}")
            files.append((info, rel))

        if len({rel.as_posix().casefold() for _, rel in files}) != len(files):
            raise ValueError("duplicate archive member")
        if not files:
            raise ValueError("archive is empty")

        root_manifest = next((rel for _, rel in files if rel.parts == ("mod.json",)), None)
        nested_manifests = [rel for _, rel in files if len(rel.parts) == 2 and rel.parts[1] == "mod.json"]
        if root_manifest is not None and not nested_manifests:
            manifest_rel = root_manifest
        elif len(nested_manifests) == 1:
            prefix = nested_manifests[0].parts[0]
            if any(rel.parts[0] != prefix for _, rel in files):
                raise ValueError("all archive entries must live under a single mod folder")
            manifest_rel = nested_manifests[0]
        elif len(nested_manifests) > 1:
            raise ValueError("archive contains multiple mod.json manifests")
        else:
            raise ValueError("mod.json not found in archive")

        # Run the same schema and path checks on the logical package root.
        with tempfile.TemporaryDirectory(prefix="gmod-check-") as tmp:
            root = Path(tmp)
            for info, rel in files:
                dest = root.joinpath(*rel.relative_to(manifest_rel.parent).parts)
                dest.parent.mkdir(parents=True, exist_ok=True)
                with zf.open(info) as src, dest.open("xb") as dst:
                    shutil.copyfileobj(src, dst)
            errors = validate_mod_dir_python(root)
            if errors:
                raise ValueError("\n".join(errors).replace(str(root), str(archive_path)))

            manifest = json.loads((root / "mod.json").read_text(encoding="utf-8"))
            if "prepared" in manifest or "distribution" in manifest:
                prepared.validate_prepared(manifest, {
                    rel.relative_to(manifest_rel.parent).as_posix(): zf.read(info) for info, rel in files
                })
            mod_id = manifest["id"]
            version = manifest["version"]

        for info, rel in files:
            if rel.suffix.lower() == ".json":
                json.loads(zf.read(info).decode("utf-8"))

    return {
        "archive": str(archive_path),
        "id": mod_id,
        "version": version.strip(),
        "sdk_api": manifest["sdk_api"],
        "title": manifest.get("title") or manifest.get("name") or mod_id,
        "sha256": digest,
        "size_bytes": len(raw),
        "file_count": len(files),
    }


def cmd_pack(args: argparse.Namespace) -> int:
    mod_dir = Path(args.mod_dir).resolve()
    start = time.monotonic()
    try:
        manifest, digest, size = _pack_mod_dir(mod_dir, Path(args.out_zip), args.converter)
    except (ValueError, OSError) as exc:
        for line in str(exc).splitlines():
            print(f"ERROR: {line}", file=sys.stderr)
        return 1
    out_zip = Path(args.out_zip).resolve()
    print(f"Packed {manifest['id']}@{manifest['version']} -> {out_zip} (sha256={digest})")
    if "prepared" in manifest:
        index = manifest["prepared"]
        files = index["files"]
        excluded = sorted(p.relative_to(mod_dir).as_posix() for p in mod_dir.rglob("*")
                          if p.is_file() and p.name != "mod.json" and p.relative_to(mod_dir).as_posix() not in files)
        print(json.dumps({
            "profile": index["profile"], "dependencies": manifest.get("dependencies", {}),
            "models": index["models"], "files": {p: v["size"] for p, v in files.items()},
            "excluded": excluded, "archive_bytes": size, "build_ms": round((time.monotonic() - start) * 1000),
        }, sort_keys=True))
    return 0


def cmd_install(args: argparse.Namespace) -> int:
    try:
        package = mods.install_archive(Path(args.archive), Path(args.mods_dir).resolve(), expected_sha256=args.sha256)
    except (mods.ModError, OSError, ValueError, zipfile.BadZipFile) as exc:
        print(f"ERROR: {args.archive}: {exc}", file=sys.stderr)
        return 1
    print(f"Installed {package.id}@{package.version} -> {package.path}")
    return 0


def cmd_verify(args: argparse.Namespace) -> int:
    archive_path = Path(args.archive).resolve()
    try:
        info = verify_gmod_archive(archive_path, expected_sha256=args.sha256)
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(info, indent=2, ensure_ascii=False))
    else:
        print(
            f"Verified {info['id']}@{info['version']} ({info['file_count']} files, "
            f"{info['size_bytes']} bytes, sha256={info['sha256']})"
        )
    return 0


def validate_catalog_data(
    data: object,
    *,
    label: str = "catalog.json",
    require_url: bool = True,
    schemas_dir: Path | None = None,
) -> list[str]:
    errors: list[str] = []
    if not isinstance(data, dict):
        return [f"{label}: root must be a JSON object"]
    try:
        errors.extend(gothic_mod_schemas.validate_catalog_schema(data, label=label, schemas_dir=schemas_dir))
    except Exception as exc:
        errors.append(f"{label}: schema validation error ({exc})")
    if data.get("schema_version") != 1:
        errors.append(f"{label}: schema_version must be 1")
    mods = data.get("mods")
    if not isinstance(mods, list):
        return [*errors, f"{label}: 'mods' must be a list"]

    seen: set[str] = set()
    for idx, entry in enumerate(mods):
        prefix = f"{label}: mods[{idx}]"
        if not isinstance(entry, dict):
            errors.append(f"{prefix}: entry must be an object")
            continue
        mod_id = entry.get("id")
        if not isinstance(mod_id, str) or not MOD_ID_RE.fullmatch(mod_id):
            errors.append(f"{prefix}: invalid id {mod_id!r}")
        elif mod_id in seen:
            errors.append(f"{prefix}: duplicate mod id '{mod_id}'")
        else:
            seen.add(mod_id)
        version = entry.get("version")
        if not isinstance(version, str) or not version.strip():
            errors.append(f"{prefix}: missing string 'version'")
        url = entry.get("url")
        if require_url or url is not None:
            if not isinstance(url, str) or not url.startswith("https://") or len(url) <= len("https://"):
                errors.append(f"{prefix}: 'url' must be a valid https:// URL ({url!r})")
        sha = entry.get("sha256")
        if not isinstance(sha, str) or not SHA256_RE.fullmatch(sha.strip().lower()):
            errors.append(f"{prefix}: 'sha256' must be 64 lowercase hex chars")
        for list_field in ("dependencies", "load_after", "conflicts", "tags"):
            val = entry.get(list_field)
            if val is not None and (not isinstance(val, list) or not all(isinstance(x, str) and x for x in val)):
                errors.append(f"{prefix}: '{list_field}' must be a list of non-empty strings")
        kind = entry.get("kind")
        if kind is not None and kind not in ("mod", "game"):
            errors.append(f"{prefix}: 'kind' must be 'mod' or 'game' ({kind!r})")
    return errors


def cmd_validate_catalog(args: argparse.Namespace) -> int:
    path = Path(args.catalog_json).resolve()
    if not path.is_file():
        print(f"Error: catalog file not found: {path}", file=sys.stderr)
        return 1
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except Exception as exc:
        print(f"ERROR: {path}: invalid JSON ({exc})", file=sys.stderr)
        return 1
    schemas_dir = Path(args.schemas_dir).resolve() if getattr(args, "schemas_dir", None) else None
    errors = validate_catalog_data(
        data, label=path.name, require_url=not args.allow_missing_url, schemas_dir=schemas_dir
    )
    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1
    mods = data.get("mods", [])
    print(f"Validated catalog {path.name} ({len(mods)} mod(s))")
    return 0


def cmd_pack_catalog(args: argparse.Namespace) -> int:
    mods_dir = Path(args.mods_dir).resolve()
    if not mods_dir.is_dir():
        print(f"Error: directory not found: {mods_dir}", file=sys.stderr)
        return 1
    excluded = {m.strip() for m in (args.exclude or []) if m and m.strip()}
    mod_dirs = sorted(
        p for p in mods_dir.iterdir()
        if p.is_dir() and (p / "mod.json").is_file() and p.name not in excluded
    )
    if not mod_dirs:
        print(f"Error: no mod.json found in {mods_dir}", file=sys.stderr)
        return 1

    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    base_url = (args.base_url or "").rstrip("/")
    entries: list[dict[str, object]] = []
    seen_ids: set[str] = set()
    for mod_dir in mod_dirs:
        try:
            raw_manifest = json.loads((mod_dir / "mod.json").read_text(encoding="utf-8"))
            mod_id = str(raw_manifest.get("id", mod_dir.name))
            if mod_id in excluded:
                continue
            version = str(raw_manifest.get("version", "0.0.0")).strip()
            filename = f"{mod_id}-{version}.gmod"
            manifest, digest, size_bytes = _pack_mod_dir(mod_dir, out_dir / filename, args.converter)
        except Exception as exc:
            print(f"ERROR: {mod_dir.name}: {exc}", file=sys.stderr)
            return 1
        deps_raw = manifest.get("dependencies", [])
        deps = list(deps_raw.keys()) if isinstance(deps_raw, dict) else list(deps_raw or [])
        entry: dict[str, object] = {
            "id": str(manifest["id"]),
            "version": str(manifest["version"]).strip(),
            "kind": str(manifest.get("kind") or "mod"),
            "sdk_api": str(manifest["sdk_api"]),
            "title": str(manifest.get("title") or manifest.get("name") or manifest["id"]),
            "description": str(manifest.get("description") or ""),
            "dependencies": deps,
            "load_after": list(manifest.get("load_after") or []),
            "conflicts": list(manifest.get("conflicts") or []),
            "file": filename,
            "sha256": digest,
            "size_bytes": size_bytes,
            "author": str(manifest.get("author") or "GothicAI"),
        }
        if isinstance(manifest.get("game"), dict):
            entry["game"] = manifest["game"]
        if base_url:
            entry["url"] = f"{base_url}/{filename}"
        entries.append(entry)
        seen_ids.add(str(manifest["id"]))

    for extra_path_str in (args.merge_catalog or []):
        extra_path = Path(extra_path_str).resolve()
        if not extra_path.is_file():
            print(f"ERROR: merge catalog not found: {extra_path}", file=sys.stderr)
            return 1
        try:
            extra_data = json.loads(extra_path.read_text(encoding="utf-8"))
        except Exception as exc:
            print(f"ERROR: {extra_path}: invalid JSON ({exc})", file=sys.stderr)
            return 1
        extra_errors = validate_catalog_data(extra_data, label=extra_path.name, require_url=True)
        if extra_errors:
            for err in extra_errors:
                print(f"ERROR: {err}", file=sys.stderr)
            return 1
        for item in extra_data.get("mods", []):
            cid = str(item["id"])
            if cid in seen_ids:
                print(f"ERROR: duplicate mod id '{cid}' while merging {extra_path.name}", file=sys.stderr)
                return 1
            seen_ids.add(cid)
            entries.append(item)

    entries.sort(key=lambda item: str(item["id"]))
    catalog = {
        "schema_version": 1,
        "mods": entries,
    }
    catalog_path = out_dir / "catalog.json"
    catalog_path.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Packed {len(entries)} mod(s) + catalog -> {catalog_path}")
    return 0


def cmd_build_meshes(args: argparse.Namespace) -> int:
    converter = shutil.which(args.converter)
    if not converter:
        print("Error: provide the engine build of content-convert with --converter", file=sys.stderr)
        return 1
    return subprocess.run([converter, "build-meshes", args.meshes, args.out], check=False).returncode


def cmd_build_world(args: argparse.Namespace) -> int:
    glb_path = Path(args.scene_glb).resolve()
    if not glb_path.is_file():
        print(f"Error: GLB file not found: {glb_path}", file=sys.stderr)
        return 1
    out_dir = Path(args.out).resolve()
    worlds_json = Path(args.worlds_json).resolve() if args.worlds_json else None

    runner = find_runner()
    if runner is not None and not args.python_only:
        cmd = [str(runner), "--build-world", str(glb_path), "--out", str(out_dir)]
        if args.world_name:
            cmd.extend(["--world-name", args.world_name])
        if args.chunk_size != 6400:
            cmd.extend(["--chunk-size", str(args.chunk_size)])
        if args.no_navmesh:
            cmd.append("--no-navmesh")
        if worlds_json is not None:
            cmd.extend(["--worlds-json", str(worlds_json)])
        if args.mod_id:
            cmd.extend(["--mod-id", args.mod_id])
        if args.world_id:
            cmd.extend(["--world-id", args.world_id])
        proc = subprocess.run(cmd, check=False)
        return proc.returncode

    scripts_dir = str(Path(__file__).resolve().parent)
    if scripts_dir not in sys.path:
        sys.path.insert(0, scripts_dir)
    import gothic_world_builder

    try:
        summary = gothic_world_builder.build_world_python(
            glb_path,
            out_dir,
            world_name=args.world_name,
            chunk_size=args.chunk_size,
            worlds_json_path=worlds_json,
            mod_id=args.mod_id or "my_game",
            world_id=args.world_id,
        )
    except Exception as exc:
        print(f"ERROR: build-world failed: {exc}", file=sys.stderr)
        return 1

    print(
        f"Built world {summary['world_name']} -> {out_dir} "
        f"(tris={summary['triangles']}, chunks={summary['chunks']}, "
        f"materials={summary['materials']}, waypoints={summary['waypoints']}, "
        f"zones={summary['zones']}, spawns={summary['spawns']}, "
        f"mobs={summary['mobs']}, lights={summary['lights']}, mode=python)"
    )
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="gothic-mod", description="GothicAI Modkit CLI")
    sub = parser.add_subparsers(dest="command", required=True)

    p_new = sub.add_parser("new", help="Create a new mod scaffold")
    p_new.add_argument("mod_id", help="Mod namespace id ([a-z][a-z0-9_]*)")
    p_new.add_argument("--dir", default=".", help="Parent directory (default: current dir)")
    p_new.set_defaults(func=cmd_new)

    p_val = sub.add_parser("validate", help="Validate mod manifests, data, and Luau scripts")
    p_val.add_argument("mods_dir", help="Mod directory or directory containing mods")
    p_val.add_argument("--python-only", action="store_true", help="Skip gothic-mod-runner C++ validation")
    p_val.add_argument("--schemas-dir", default=None, help="Override JSON Schema directory (default: sdk/v4/schemas)")
    p_val.set_defaults(func=cmd_validate)

    p_chk = sub.add_parser("check", help="Validate manifests, content/ JSON, runner, and optional luau-analyze")
    p_chk.add_argument("mods_dir", help="Mod directory or directory containing mods")
    p_chk.add_argument("--python-only", action="store_true", help="Skip gothic-mod-runner C++ validation")
    p_chk.add_argument("--schemas-dir", default=None, help="Override JSON Schema directory (default: sdk/v4/schemas)")
    p_chk.add_argument("--strict-luau", action="store_true", help="Fail if luau-analyze is not installed")
    p_chk.set_defaults(func=cmd_check)

    p_test = sub.add_parser("test", help="Run headless vertical-slice tests via gothic-mod-runner")
    p_test.add_argument("mods_dir", help="Directory containing mods to test")
    p_test.set_defaults(func=cmd_test)

    p_save = sub.add_parser("inspect-save", help="Inspect modkit sections inside a .sav archive")
    p_save.add_argument("save_path", help="Path to save_slot_N.sav")
    p_save.add_argument("--json", action="store_true", help="Emit full structured JSON")
    p_save.set_defaults(func=cmd_inspect_save)

    p_make = sub.add_parser("make-save", help="Start the mods in an empty world and save their state")
    p_make.add_argument("mods_dir", help="Directory with the mods of the previous version")
    p_make.add_argument("out_save", help="New .sav file")
    p_make.set_defaults(func=cmd_make_save)

    p_upg = sub.add_parser("check-upgrade", help="Check updated mods against a save of the previous versions")
    p_upg.add_argument("save_path", help="Save written with the previous versions; it is only read")
    p_upg.add_argument("mods_dir", help="Directory with the updated mods")
    p_upg.add_argument("--game", help="Directory of the standalone game or prepared base the save was made in")
    p_upg.add_argument("--out", help="New file for the converted mods/* sections")
    p_upg.set_defaults(func=cmd_check_upgrade)

    p_sdk = sub.add_parser("sdk-export", help="Export SDK v4 Luau types and docs")
    p_sdk.add_argument("out_dir", help="Destination directory (e.g. sdk/v4)")
    p_sdk.set_defaults(func=cmd_sdk_export)

    p_mesh = sub.add_parser("build-meshes", help="Compile a directory of static GLB models")
    p_mesh.add_argument("meshes", help="Directory containing static GLBs")
    p_mesh.add_argument("--out", required=True, help="Build directory outside the source meshes")
    p_mesh.add_argument("--converter", default="content-convert", help="Engine content-convert executable")
    p_mesh.set_defaults(func=cmd_build_meshes)

    p_bw = sub.add_parser("build-world", help="Build a standalone world package from a Blender/glTF .glb scene")
    p_bw.add_argument("scene_glb", help="Path to input .glb scene")
    p_bw.add_argument("--out", required=True, help="Output world directory (e.g. content/worlds/VALLEY)")
    p_bw.add_argument("--world-name", default=None, help="Override world name (default: <STEM>.ZEN)")
    p_bw.add_argument("--chunk-size", type=int, default=6400, help="Chunk size in cm (default: 6400)")
    p_bw.add_argument("--no-navmesh", action="store_true", help="Skip Recast/Detour navmesh.bin bake")
    p_bw.add_argument("--worlds-json", default=None, help="Optional output path for generated data/worlds.json")
    p_bw.add_argument("--mod-id", default="my_game", help="Mod namespace for generated worlds.json")
    p_bw.add_argument("--world-id", default=None, help="Canonical world id for generated worlds.json")
    p_bw.add_argument("--python-only", action="store_true", help="Use pure-Python builder instead of gothic-mod-runner")
    p_bw.set_defaults(func=cmd_build_world)

    p_pack = sub.add_parser("pack", help="Package a mod directory into a deterministic .gmod/.zip archive")
    p_pack.add_argument("mod_dir", help="Single mod directory containing mod.json")
    p_pack.add_argument("out_zip", help="Output .gmod/.zip path")
    p_pack.add_argument("--converter", default="content-convert", help="Engine content-convert executable")
    p_pack.set_defaults(func=cmd_pack)

    p_install = sub.add_parser("install", help="Validate and install a package with the launcher")
    p_install.add_argument("archive")
    p_install.add_argument("mods_dir")
    p_install.add_argument("--sha256", help="Expected archive digest")
    p_install.set_defaults(func=cmd_install)

    p_ver = sub.add_parser("verify", help="Validate a .gmod/.zip archive offline and verify optional SHA-256")
    p_ver.add_argument("archive", help="Path to .gmod or .zip file")
    p_ver.add_argument("--sha256", default=None, help="Optional expected SHA-256 hex digest")
    p_ver.add_argument("--json", action="store_true", help="Emit JSON summary")
    p_ver.set_defaults(func=cmd_verify)

    p_cat = sub.add_parser("pack-catalog", help="Package all mods in a directory and write catalog.json")
    p_cat.add_argument("mods_dir", help="Directory containing mod folders")
    p_cat.add_argument("out_dir", help="Output directory for .gmod packages and catalog.json")
    p_cat.add_argument("--base-url", default="", help="Optional HTTPS base URL prefix for catalog entries")
    p_cat.add_argument("--exclude", action="append", default=[], help="Mod ID/folder to exclude (repeatable)")
    p_cat.add_argument(
        "--merge-catalog",
        action="append",
        default=[],
        help="Additional community catalog.json to validate and merge (repeatable)",
    )
    p_cat.add_argument("--converter", default="content-convert", help="Engine content-convert executable")
    p_cat.set_defaults(func=cmd_pack_catalog)

    p_vcat = sub.add_parser("validate-catalog", help="Validate a catalog.json / community-catalog.json file")
    p_vcat.add_argument("catalog_json", help="Path to catalog JSON file")
    p_vcat.add_argument("--schemas-dir", default=None, help="Override JSON Schema directory (default: sdk/v4/schemas)")
    p_vcat.add_argument(
        "--allow-missing-url",
        action="store_true",
        help="Allow entries without https:// url (e.g. offline catalog)",
    )
    p_vcat.set_defaults(func=cmd_validate_catalog)

    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    raise SystemExit(main())
