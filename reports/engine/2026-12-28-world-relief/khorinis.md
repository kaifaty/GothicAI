# Khorinis relief overlay (#2946)

## How it works now

Build this standalone content root for NEWWORLD only. The material index
is global. Some keys also occur in other worlds. Keep this candidate
separate from installed content until the regional comparison in #2947.

The [assembler](../../../scripts/content/world/khorinis_relief.py)
intersects visible L0 keys and static boulder materials with the
[approved sets](../../../scripts/content/world/relief_sets.py).
It scans object references against **all** approved keys, including
`OMWAGREEN03` and `OMWAGREEN04`, which only occur on objects here.
A known movement risk on a selected key stops assembly. In the engine,
`VisualObjects` uses `Material::forMovable` for moving copies, keeping
mesh UVs and dropping world projection, displacement and fringe.
The placement inventory cannot predict changes from scripts or mods.

Start with a clean output path, the same base as the [inventory](README.md),
the original pilot materials directory and the [regional bake](staging.md).
Use Python 3.11+ with NumPy and the matching content converter.

```sh
set -eu
python3 scripts/content/world/khorinis_relief.py "$BASE" "$PILOT/materials" "$REGIONAL" "$OUT"
B="$BASE/worlds/NEWWORLD"
S="$OUT/worlds/NEWWORLD"
"$CONVERTER" cook-world "$B" --content "$S" --out "$S"
"$CONVERTER" verify-cooked-world "$B" --content "$S" --out "$S"
"$CONVERTER" build-collision "$B" --content "$S" --out "$S" --same
```

Here `BASE` is the converted content directory. Use `JIVAT_CONTENT=$OUT`
only after all commands succeed. `JIVAT_DISPLACEMENT=0` disables the
geometric detail while keeping the projected material and repaired arch.
To roll back both, switch back to the untouched pilot root. Reconstructing
the old index with `rollback.json` (delete null entries, restore the others)
reproduced all nine pilot records. The candidate has 25 records and 59 DDS
files. The six non-rock pilot entries retain the ground, grass and road
layers and rut coordinates. Masonry and paving keep authored UV seams.
Small trim retains its existing POM rules. No new settings are required.

## Coverage against #2940

The three pilot keys remain unchanged. Sixteen more keys bring the total
to 19, including 17 terrain keys. The five rows below use the original L0
mesh and eight fixed visibility samples. Props are counted separately.

| Metric | Pilot | Candidate | Total |
|---|---:|---:|---:|
| Rock area (m²) | 549,681 | 1,573,454 | 1,621,711 |
| Cave area (m²) | 576 | 41,967 | 50,836 |
| Rock and cave triangles | 48,243 | 88,401 | 100,165 |
| Rock and cave pixels | 905,756 | 1,193,230 | 1,193,311 |
| Contour pixels | 4,660 | 8,039 | 8,054 |

Coverage is 96.58% of the combined inventory area. The 32.51 m² of
fixtures classified as boulders count only in the denominator. All missed sample pixels are at the arch.
These samples include the original obstructed valley camera. The game
route uses a different view there. Pixel totals describe material coverage,
not the fraction of visible pixels actually tessellated by the renderer.

Texture stems with the `.TGA` suffix. Slashes separate numbered variants.

| Palette | Keys |
|---|---|
| Warm | `NW_NATURE_STEIN_01/02/03/04/07/08`, `NW_NATURE_STONE_01` |
| Dark | `NW_NATURE_DARKWOOD_FELS_01`, `NW_NATURE_DARKWOOD_FELS_VAR_01`, `NW_NATURE_DARKWOOD_STEIN_04`, `OW_SURFACE_MOUNTAINDARK_02` |
| Cave | `NW_MISC_CAVEWALL_02/03` |
| Green | `OMWAGREEN03/04/05` |
| Brown | `OMWABROWN10` |
| Grey | `OW_SURFACE_MOUNTAIN_03` |
| Volcanic | `OW_FIREDRAGON_VOLCANO_01` |

Keep `NW_NATURE_STEIN_06` on fireplaces, `NW_MISC_CAVEWALL_01` on
altars and graves, and `OW_SURFACE_WASTELAND_04` on mixed ground.
The four `OBJ_CITY_BOULDER*` fixture keys, vegetation, water and mixed
transitions stay unchanged.

## Geometry and support

The [arch correction](profile.md) is the only profile edit. The resulting
cell matched the verified #2941 GLB byte for byte. Its walk check covers
16 waypoints and 1,178 samples. All 451 identified static boulders use
selected materials, plus 23 stalagmite placements sharing `STEIN_03`.
Unresolved references include 931 placements without a GLB and two with
no texture. The counts apply to resolved visuals.

A finite edge intersection check on original transformed meshes found
terrain contact for 449 boulders and all 23 stalagmites. Stones 4160 and
4162 sit above the terrain. Both intersect stone 4147 and other members
of the same pile. This checks the source geometry only. It cannot certify
every displaced pixel or replace collision checks.

## Functional check and limitations

The first bake omitted 12 DDS files in the `ground.carpet.slices` array.
Logs show fallback without that layer in both modes and in the earlier
[#2945 comparison](projection.md). The separate grass fringe remained
available. After fixing [map traversal](../../../scripts/content/world/relief_sets.py),
the 12 files match the pilot byte for byte. All 59 maps have full mip
chains (464.67 MiB excluding headers). The material index, arch GLB,
cooked world index and collision file match the in-game pair. The restored
ground carpet still needs an in-game check in #2947. No timing data came
from this functional check.

Run [khorinis-relief](../../../scripts/bench/khorinis-relief.bench) in
NEWWORLD with the same isolated overlay, TAA, landscape blending, POM,
grass level 2 and `JIVAT_DISPLACEMENT=0` then `1`. Both 640×480 offscreen
runs finished with 25 named shots, 25 material entries and the 403-cell
index. The collision bundle has 472,224 triangles after cloth extraction.
This pair checks the fallback and geometry. Both sides use the new maps.

- Road, shoulder and arch supports show no new visible gap. At the ledge
  repeated rectangular plates remain visible at distance. Near shadows
  deepen with displacement. No abrupt change is apparent in the fade shots.
- At the farm cave the wall and ceiling are visible separately. A thin
  bright floor line on the right is present in both modes. The second cave
  shows the wooden frame and the rough vault behind the webs. The hanging
  rock group retains its ceiling contact.
- Both pile shots are too dark to verify the two stacked stones visually.
  In the first view some bright fragments appear near the top in the on
  image. The source intersection test cannot explain them.
- Foliage partly obscures the valley. The waterfall retains the angular
  rock silhouette. The market walk shows no obvious change to paving,
  stalls or foot contact. At the outer ridge the base contour moves
  slightly without a visible opening. These samples cannot exclude fine
  seams or flicker between shots.

## Plan and log

2026-12-29. Staged version `new46` under
`~/.local/share/gothic-ai/relief2938/2946/`. Material index SHA-256
`7d5adc046b2febf60076e391a99d8c40842fa105cec1053b2a99f0b8e656cf87`.
See `verified46.log`, `pair46-{1..5}.jpg` and the full `pair46-off` and
`pair46-on` captures in the same directory. No installation or feed change.
