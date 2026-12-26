"""Stage the same standalone GI room with the lamp on either side, outside Git."""
import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
from build_ashvale_world import _MeshBuilder, _pack_glb, _write_png_rgba
from gothic_world_builder import build_world_python


def stage(destination: Path, side: str) -> None:
    game = destination / "empty_game"
    shutil.copytree(ROOT / "mods/examples/empty_game", game)
    content = game / "content"
    room = _MeshBuilder("Room", 0)
    red = _MeshBuilder("RedWall", 1)
    # Right-handed glTF metres. The builder mirrors X into Gothic centimetres.
    room.add_box(0, -0.1, 0, 6, 0.2, 6)
    room.add_box(0, 3.1, 0, 6, 0.2, 6)
    for z in (-2.9, 2.9):
        room.add_box(0, 1.5, z, 6, 3, 0.2)
    room.add_box(-2.9, 1.5, 0, 0.2, 3, 6)
    red.add_box(2.9, 1.5, 0, 0.2, 3, 6)
    # Alternating gaps below and above the 25 cm probe spacing.
    for y in (0.65, 1.05, 1.25, 1.65, 1.85):
        room.add_box(1.45, y, 2.5, 2.7, 0.04, 0.6)
    materials, images, textures = [], [], []
    for i, (name, rgb) in enumerate((("GI_WHITE", (200, 200, 200)), ("GI_RED", (212, 43, 34)))):
        _write_png_rgba(content / "textures" / (name + ".PNG"), 16, 16, [bytes((*rgb, 255)) * 16] * 16)
        images.append({"uri": name + ".TGA"})
        textures.append({"source": i})
        materials.append({"name": name, "pbrMetallicRoughness": {"baseColorTexture": {"index": i},
                                                                "baseColorFactor": [1, 1, 1, 1]}})
    world = content / "worlds/meadow"
    with tempfile.TemporaryDirectory(dir=destination) as tmp:
        glb = _pack_glb(Path(tmp) / "meadow.glb", materials, [room, red],
                        [{"name": "START", "translation": [0, 0.1, -2]}], textures, images)
        build_world_python(glb, world, mod_id="empty_game")
    manifest = world / "world.json"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    x = -205 if side == "red" else 115
    data["lights"] = [{"key": "probe_lamp", "name": "probe_lamp", "pos": [x, 150, 135],
                       "range": 550, "color": [16, 16, 16]}]
    manifest.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("side", choices=["red", "white"])
    args = parser.parse_args()
    stage(args.destination, args.side)
