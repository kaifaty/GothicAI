#!/usr/bin/env python3
"""Safe idempotent installer for staged flora assets into an OPENGOTHIC_CONTENT root.

Mirrors `character_tool/head/head_install.py`:
  - Merges `meshes/meshes.json` and `materials/materials.json` without clobbering unrelated entries
  - Copies `meshes/<slug>/*.glb`, `materials/<slug>/*.dds`, and/or `materials/grass_flora_mesh/{meshes.bin,*.dds}`
  - Supports `--dry` to preview changes without touching the target directory.
"""
from __future__ import annotations

import argparse
import json
import shutil
from pathlib import Path
from typing import Any


def _merge_json_index(src_json: Path, dst_json: Path, *, dry: bool) -> list[str]:
    if not src_json.is_file():
        return []
    incoming = json.loads(src_json.read_text(encoding="utf-8"))
    existing = json.loads(dst_json.read_text(encoding="utf-8")) if dst_json.is_file() else {}
    changes: list[str] = []
    for k, v in incoming.items():
        if existing.get(k) != v:
            changes.append(f"merge {dst_json.name}[{k!r}]")
        existing[k] = v
    if not dry and changes:
        dst_json.parent.mkdir(parents=True, exist_ok=True)
        dst_json.write_text(json.dumps(existing, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return changes


def install_flora(staged_root: Path, content_root: Path, *, dry: bool = False) -> dict[str, Any]:
    staged = staged_root.expanduser().resolve()
    target = content_root.expanduser().resolve()
    actions: list[str] = []

    # 1. Copy standalone vob meshes (meshes/<slug>/*.glb) + merge meshes/meshes.json
    src_meshes = staged / "meshes"
    if src_meshes.is_dir():
        for p in sorted(src_meshes.rglob("*.glb")):
            rel = p.relative_to(staged)
            dst = target / rel
            actions.append(f"copy {rel}")
            if not dry:
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(p, dst)
        actions.extend(_merge_json_index(src_meshes / "meshes.json", target / "meshes" / "meshes.json", dry=dry))

    # 2. Copy material DDS files & GFLM pack (materials/<slug>/*.dds, materials/grass_flora_mesh/{meshes.bin,*.dds})
    src_mats = staged / "materials"
    if src_mats.is_dir():
        for ext in ("*.dds", "meshes.bin"):
            for p in sorted(src_mats.rglob(ext)):
                rel = p.relative_to(staged)
                dst = target / rel
                actions.append(f"copy {rel}")
                if not dry:
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(p, dst)
        actions.extend(_merge_json_index(src_mats / "materials.json", target / "materials" / "materials.json", dry=dry))

    return {"staged": str(staged), "target": str(target), "dry": dry, "actions": actions}


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Install staged flora assets into an OPENGOTHIC_CONTENT root")
    p.add_argument("staged", type=Path)
    p.add_argument("content", type=Path)
    p.add_argument("--dry", action="store_true", help="Print planned changes without writing")
    args = p.parse_args(argv)
    res = install_flora(args.staged, args.content, dry=args.dry)
    tag = "DRY-RUN" if args.dry else "INSTALLED"
    print(f"[flora_install] {tag} {len(res['actions'])} actions -> {res['target']}")
    for act in res["actions"]:
        print(f"  - {act}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
