"""Replay confirmed walks from the 10k probe: python3 replay_walk.py RUN.

Use this checkout (engine 2a2a8d686) and the two binary traces in RUN. The
stand reuses its native segment and support math; no scene, assets or game
process are loaded. The extractor deliberately targets this revision.
"""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

if len(sys.argv) != 2:
    sys.exit("Usage: python3 replay_walk.py RUN")
source = Path(__file__).resolve().parent
root = source.parents[2]
world = root / "OpenGothic/common/world"
move = (world / "objects/npc_movement.cpp").read_text().split("bool Npc::advanceSimpleEdge(", 1)[1]
heights = (world / "wayheights.cpp").read_text()
heights = heights[heights.index("float WayHeights::Profile::terminalHeightAt"):
                  heights.index("const WayHeights::Profile& WayHeights::profile")]
step = move[move.index("  const auto edge = "):move.index("    if(simpleMovement.ground!=nullptr)")]
step = (step.replace("position()", "pos").replace("simpleMovement.edgeFrom", "from")
        .replace("next.x = x+", "next.x = pos.x+").replace("next.z = z+", "next.z = pos.z+"))
with TemporaryDirectory() as build:
    folder = Path(build)
    (folder / "walk-interval-native.inc").write_text(heights +
        "Vec3 groundStep(Vec3 pos, Vec3 from,const Profile& profile,float travel) {\n"
        "  const auto target=profile.to;\n" + step +
        "    next.y=profile.heightAt(next); return next;\n    }\n  return pos;\n}\n")
    binary = folder / "replay"
    subprocess.run(["c++", "-std=c++20", "-O2", "-ffp-contract=off", f"-I{folder}", f"-I{world.parent}",
                    f"-I{root}/OpenGothic/lib/Tempest/Engine/include", str(source / "walk-interval-replay.cpp"),
                    "-o", str(binary)], check=True)
    sys.exit(subprocess.run([binary, sys.argv[1]]).returncode)
