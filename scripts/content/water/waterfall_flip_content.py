#!/usr/bin/env python3
"""Install baked Blender FLIP 6-way waterfall flipbook atlases (.dds) into a content folder
or a staging content set (docs/remaster-pipeline.md).

Usage:
    python3 scripts/content/water/waterfall_flip_content.py CONTENT_DIR --src DIR
    python3 scripts/content/water/waterfall_flip_content.py --set waterfall-flip-1 --src DIR
    python3 scripts/content/water/waterfall_flip_content.py --install --src DIR

Expects 6 linear DXT5 atlases produced by waterfall_flip_atlas.py inside --src:
    wf_surge_pos.dds, wf_surge_neg.dds, wf_surge_mv.dds
    wf_boil_pos.dds,  wf_boil_neg.dds,  wf_boil_mv.dds

They are copied into `<target>/materials/own-waterfall/` where OpenGothic loads them
via `Resources::loadOptionalLinearTexture("own-waterfall/wf_*.dds")` (with automatic
procedural v3.1 fallback when absent).
"""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

INSTALLED = Path.home() / '.local/share/gothic-ai/content'
STAGING = INSTALLED.parent / 'content-staging'
SUBDIR = Path('materials/own-waterfall')
ATLAS_FILES = (
    'wf_surge_pos.dds',
    'wf_surge_neg.dds',
    'wf_surge_mv.dds',
    'wf_boil_pos.dds',
    'wf_boil_neg.dds',
    'wf_boil_mv.dds',
)


def install_atlases(src_dir: Path, content_dir: Path) -> int:
    missing = [name for name in ATLAS_FILES if not (src_dir / name).is_file()]
    if missing:
        raise SystemExit(f'{src_dir}: missing baked atlas files: {", ".join(missing)}')
    dst_dir = content_dir / SUBDIR
    dst_dir.mkdir(parents=True, exist_ok=True)
    total_bytes = 0
    for name in ATLAS_FILES:
        src = src_dir / name
        dst = dst_dir / name
        if src.resolve() != dst.resolve():
            shutil.copyfile(src, dst)
        total_bytes += dst.stat().st_size
    return total_bytes


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('content', type=Path, nargs='?', help='Target content root (OPENGOTHIC_CONTENT)')
    parser.add_argument('--set', dest='part', help='Create a new staging set under content-staging/<NAME>')
    parser.add_argument('--install', action='store_true', help='Install directly into ~/.local/share/gothic-ai/content')
    parser.add_argument('--src', type=Path, required=True, help='Folder containing the 6 baked wf_*.dds atlases')
    args = parser.parse_args(argv)

    modes = sum([args.content is not None, args.part is not None, bool(args.install)])
    if modes != 1:
        raise SystemExit('Specify exactly one of: CONTENT_DIR, --set NAME, or --install')

    if args.part is not None:
        target = STAGING / args.part
        if target.exists():
            raise SystemExit(f'{target}: staging set already exists; choose a new name')
    elif args.install:
        target = INSTALLED
    else:
        target = args.content

    total = install_atlases(args.src, target)
    print(f'{target / SUBDIR}: installed {len(ATLAS_FILES)} 6-way FLIP atlases ({total / (1024 * 1024):.2f} MB)')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
