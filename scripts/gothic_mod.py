#!/usr/bin/env python3
"""GothicAI Modkit CLI (`gothic-mod`).

Commands:
  new <mod_id> [--dir <parent_dir>]     Scaffold a new mod skeleton.
  validate <mods_dir>                   Validate manifests, data/patches, and Luau scripts.
  check <mods_dir>                      Full check: manifests, content/ JSON, C++ runner & optional luau-analyze.
  test <mods_dir>                       Run headless vertical-slice test via gothic-mod-runner.
  inspect-save <save_path> [--json]     Inspect modkit sections inside a v58 .sav archive.
  sdk-export <out_dir>                  Export SDK v1 Luau types & Markdown reference.
  pack <mod_dir> <out_zip>              Package a validated mod directory into a deterministic .gmod/.zip archive.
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
import zipfile
from pathlib import Path

MOD_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}$")
CANONICAL_ID_RE = re.compile(r"^[a-z][a-z0-9_]{0,63}:[a-z0-9_./-]{1,128}$")
FORBIDDEN_PACK_EXTS = frozenset({
    ".vdf", ".zen", ".dat", ".bik", ".sav", ".blend",
    ".mrm", ".mdm", ".man", ".mdh", ".mms", ".tex", ".sgt", ".dls",
})
DETERMINISTIC_ZIP_TIME = (2026, 1, 1, 0, 0, 0)
SAVE_TAG = b"OpenGothic/Save\0"

REPO_ROOT = Path(__file__).resolve().parent.parent


def find_runner() -> Path | None:
    env_bin = os.environ.get("GOTHIC_MOD_RUNNER")
    if env_bin:
        p = Path(env_bin)
        if p.is_file():
            return p
    candidates = [
        REPO_ROOT / "OpenGothic" / "build" / "opengothic" / "gothic-mod-runner",
        REPO_ROOT / "OpenGothic" / "build-linux" / "opengothic" / "gothic-mod-runner",
        REPO_ROOT / "OpenGothic" / "build" / "gothic-mod-runner",
    ]
    for cand in candidates:
        if cand.is_file():
            return cand
    return None


def validate_mod_dir_python(mod_dir: Path) -> list[str]:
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
    if not isinstance(mod_id, str) or not MOD_ID_RE.match(mod_id):
        errors.append(f"{manifest_path}: invalid 'id' ({mod_id!r})")
    version = manifest.get("version")
    if not isinstance(version, str) or not version:
        errors.append(f"{manifest_path}: missing string 'version'")

    for field in ("data", "patches"):
        files = manifest.get(field, [])
        if not isinstance(files, list):
            errors.append(f"{manifest_path}: '{field}' must be a list")
            continue
        for rel in files:
            target = mod_dir / rel
            if not target.is_file():
                errors.append(f"{manifest_path}: missing {field} file '{rel}'")
                continue
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception as exc:
                errors.append(f"{target}: invalid JSON ({exc})")
                continue
            if field == "data" and isinstance(payload, dict) and isinstance(mod_id, str):
                for section in ("items", "recipes", "quests", "dialogs", "factions"):
                    for entry in payload.get(section, []):
                        eid = entry.get("id") if isinstance(entry, dict) else None
                        if not isinstance(eid, str) or not CANONICAL_ID_RE.match(eid):
                            errors.append(f"{target}: invalid {section} id {eid!r}")
                        elif not eid.startswith(f"{mod_id}:"):
                            errors.append(
                                f"{target}: {section} id '{eid}' must belong to namespace '{mod_id}:'"
                            )

    content_dir = mod_dir / "content"
    if content_dir.is_dir():
        for path in sorted(content_dir.rglob("*")):
            if not path.is_file():
                continue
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
    if not MOD_ID_RE.match(mod_id):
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
        "sdk_api": "1.0.0",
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
        f"-- Entry script for mod '{mod_id}' (GothicAI Modkit SDK v1)\n"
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

    mod_dirs = [target] if (target / "mod.json").is_file() else sorted(
        p for p in target.iterdir() if p.is_dir() and (p / "mod.json").is_file()
    )
    if not mod_dirs:
        print(f"Error: no mod.json found in {target}", file=sys.stderr)
        return 1

    all_errors: list[str] = []
    for d in mod_dirs:
        all_errors.extend(validate_mod_dir_python(d))
    if all_errors:
        for err in all_errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1

    runner = find_runner()
    if runner is not None and not args.python_only:
        parent = target.parent if (target / "mod.json").is_file() else target
        proc = subprocess.run([str(runner), "--validate", str(parent)], check=False)
        return proc.returncode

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
    target = Path(args.mods_dir).resolve()
    luau_analyze = shutil.which("luau-analyze")
    sdk_defs = REPO_ROOT / "sdk" / "v1" / "gothic_sdk.d.luau"
    luau_files = sorted(p for p in target.rglob("*.luau") if p.is_file())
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


def cmd_pack(args: argparse.Namespace) -> int:
    mod_dir = Path(args.mod_dir).resolve()
    errors = validate_mod_dir_python(mod_dir)
    for path in sorted(mod_dir.rglob("*")):
        if path.is_file() and path.suffix.lower() in FORBIDDEN_PACK_EXTS:
            errors.append(f"{path}: forbidden original/source asset format '{path.suffix.lower()}'")
    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1

    out_zip = Path(args.out_zip).resolve()
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for path in sorted(mod_dir.rglob("*")):
            if path.is_file():
                rel = path.relative_to(mod_dir.parent).as_posix()
                zi = zipfile.ZipInfo(rel, date_time=DETERMINISTIC_ZIP_TIME)
                zi.compress_type = zipfile.ZIP_DEFLATED
                zi.external_attr = 0o644 << 16
                zf.writestr(zi, path.read_bytes())
    digest = hashlib.sha256(out_zip.read_bytes()).hexdigest()
    print(f"Packed {mod_dir.name} -> {out_zip} (sha256={digest})")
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
    p_val.set_defaults(func=cmd_validate)

    p_chk = sub.add_parser("check", help="Validate manifests, content/ JSON, runner, and optional luau-analyze")
    p_chk.add_argument("mods_dir", help="Mod directory or directory containing mods")
    p_chk.add_argument("--python-only", action="store_true", help="Skip gothic-mod-runner C++ validation")
    p_chk.add_argument("--strict-luau", action="store_true", help="Fail if luau-analyze is not installed")
    p_chk.set_defaults(func=cmd_check)

    p_test = sub.add_parser("test", help="Run headless vertical-slice tests via gothic-mod-runner")
    p_test.add_argument("mods_dir", help="Directory containing mods to test")
    p_test.set_defaults(func=cmd_test)

    p_save = sub.add_parser("inspect-save", help="Inspect modkit sections inside a v58 .sav archive")
    p_save.add_argument("save_path", help="Path to save_slot_N.sav")
    p_save.add_argument("--json", action="store_true", help="Emit full structured JSON")
    p_save.set_defaults(func=cmd_inspect_save)

    p_sdk = sub.add_parser("sdk-export", help="Export SDK v1 Luau types and docs")
    p_sdk.add_argument("out_dir", help="Destination directory (e.g. sdk/v1)")
    p_sdk.set_defaults(func=cmd_sdk_export)

    p_pack = sub.add_parser("pack", help="Package a mod directory into a deterministic .gmod/.zip archive")
    p_pack.add_argument("mod_dir", help="Single mod directory containing mod.json")
    p_pack.add_argument("out_zip", help="Output .gmod/.zip path")
    p_pack.set_defaults(func=cmd_pack)

    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    raise SystemExit(main())
