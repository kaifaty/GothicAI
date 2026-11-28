"""Replay confirmed walks from the 10k probe: python3 replay_walk.py RUN.

Use the two binary traces from engine 2a2a8d686. The stand reuses the current
native segment and support math; no scene, assets or game process are loaded.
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
heights = (world / "wayheights.cpp").read_text()
heights = heights[heights.index("float WayHeights::Profile::terminalHeightAt"):
                  heights.index("const WayHeights::Profile& WayHeights::profile")]
with TemporaryDirectory() as build:
    folder = Path(build)
    (folder / "walk-interval-native.inc").write_text(heights +
        "Vec3 groundStep(Vec3 pos, Vec3 from,const Profile& profile,float travel) {\n"
        "  return WayHeights::advanceEdge(pos,from,profile.to,travel,&profile,false);\n}\n")
    binary = folder / "replay"
    subprocess.run(["c++", "-std=c++20", "-O2", "-ffp-contract=off", f"-I{folder}", f"-I{world.parent}",
                    f"-I{root}/OpenGothic/lib/Tempest/Engine/include", str(source / "walk-interval-replay.cpp"),
                    "-o", str(binary)], check=True)
    sys.exit(subprocess.run([binary, sys.argv[1]]).returncode)
