"""Put a staged character head (written by ict_export.py / build_ict_head.py) into a content root.

    python3 -m character_tool.head.head_install <staged root> <content root> [--dry] [--characters-only]

A staged head root contains `characters/characters.json`, `characters/<slug>/*`, and
`materials/materials.json` + `materials/<folder>/*`. A working content root has other
characters and materials, so both indexes are merged (the staged entry winning) and the
referenced folders/files are copied:

- characters/: every entry of staged `characters/characters.json` into target's, plus its
  subdirectory under `characters/` (head.glb, head.face.json, head.frame.json, head.groom, ...);
- materials/: every folder referenced by staged `materials/materials.json` (albedo, normal, orm,
  wrinkle) and its entries into target's.

Nothing else in the target is touched. `--dry` prints what would change and writes nothing.

The working content (`~/.local/share/gothic-ai/content`) takes `--characters-only`:
`building_set.py enable` replaces `materials/` with the active set's, so the head's
materials go in as a part of that set (`content-staging/<part>`, compose, enable), and
only `characters/` is installed here. Before writing anything, `--characters-only` verifies
that every material required by the staged head already exists in target's `materials.json`.
"""
from __future__ import annotations

import json
import shutil
import sys
from pathlib import Path


def load(path: Path, empty: dict) -> dict:
    return json.loads(path.read_text()) if path.exists() else empty


def _material_folders(mats: dict) -> set[str]:
    folders: set[str] = set()
    for spec in mats.values():
        if not isinstance(spec, dict):
            continue
        for key in ("albedo", "normal", "orm"):
            val = spec.get(key)
            if isinstance(val, str) and val:
                parent = str(Path(val).parent)
                if parent and parent != ".":
                    folders.add(parent)
        wrinkle = spec.get("wrinkle")
        if isinstance(wrinkle, dict):
            for key in ("mask", "normal", "orm"):
                val = wrinkle.get(key)
                if isinstance(val, str) and val:
                    parent = str(Path(val).parent)
                    if parent and parent != ".":
                        folders.add(parent)
    return folders


def _character_targets(entry: dict) -> tuple[set[str], set[str]]:
    """Return (subdirectories, root_files) referenced by a characters.json entry."""
    dirs: set[str] = set()
    files: set[str] = set()
    for key in ("head", "face", "groom", "cap"):
        val = entry.get(key)
        if not isinstance(val, str) or not val:
            continue
        rel = Path(val)
        if len(rel.parts) > 1:
            dirs.add(rel.parts[0])
        else:
            files.add(val)
    return dirs, files


def install(staged: Path, target: Path, *, dry: bool = False, characters_only: bool = False) -> None:
    s_chars_path = staged / "characters" / "characters.json"
    if not s_chars_path.exists():
        sys.exit(f"missing staged characters index: {s_chars_path}")

    s_mats_all = load(staged / "materials" / "materials.json", {})
    if characters_only:
        have = load(target / "materials" / "materials.json", {})
        missing = sorted(set(s_mats_all) - set(have))
        if missing:
            preview = ", ".join(missing[:4]) + ("..." if len(missing) > 4 else "")
            sys.exit(
                f"the target lacks the head's materials ({preview}): "
                "compose and enable a set with them first"
            )

    def copy(src: Path, dst: Path) -> None:
        if not dry:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)

    def write(path: Path, data: dict, indent: int) -> None:
        if not dry:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(json.dumps(data, indent=indent, ensure_ascii=False) + "\n")

    # characters
    s_chars = json.loads(s_chars_path.read_text())
    t_chars = load(target / "characters" / "characters.json", {})
    char_dirs: set[str] = set()
    char_files: set[str] = set()
    for npc_id, entry in s_chars.items():
        print(("new  " if npc_id not in t_chars else "over ") + "character " + npc_id)
        t_chars[npc_id] = entry
        if isinstance(entry, dict):
            d, f = _character_targets(entry)
            char_dirs |= d
            char_files |= f

    for sub in sorted(char_dirs):
        src_dir = staged / "characters" / sub
        if not src_dir.is_dir():
            sys.exit(f"missing staged character folder: {src_dir}")
        if not dry:
            shutil.copytree(src_dir, target / "characters" / sub, dirs_exist_ok=True)
    for fname in sorted(char_files):
        src_file = staged / "characters" / fname
        if not src_file.is_file():
            sys.exit(f"missing staged character file: {src_file}")
        copy(src_file, target / "characters" / fname)
    write(target / "characters" / "characters.json", t_chars, 2)

    # materials
    s_mats = {} if characters_only else s_mats_all
    t_mats = load(target / "materials" / "materials.json", {})
    for tex, spec in s_mats.items():
        print(("new  " if tex not in t_mats else "over ") + "material " + tex)
        t_mats[tex] = spec
    for folder in sorted(_material_folders(s_mats)):
        src_dir = staged / "materials" / folder
        if not src_dir.is_dir():
            sys.exit(f"missing staged material folder: {src_dir}")
        if not dry:
            shutil.copytree(src_dir, target / "materials" / folder, dirs_exist_ok=True)
    if s_mats:
        write(target / "materials" / "materials.json", t_mats, 2)

    print("dry run: nothing written" if dry else f"installed into {target}")


def main() -> None:
    flags = {a for a in sys.argv[1:] if a.startswith("--")}
    known = {"--dry", "--characters-only"}
    unknown = sorted(flags - known)
    if unknown:
        sys.exit(f"unknown option(s): {', '.join(unknown)}")
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) != 2:
        sys.exit("usage: head_install.py <staged root> <content root> [--dry] [--characters-only]")
    install(
        Path(args[0]).expanduser(),
        Path(args[1]).expanduser(),
        dry="--dry" in flags,
        characters_only="--characters-only" in flags,
    )


if __name__ == "__main__":
    main()
