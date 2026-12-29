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

### Arch, shoulder and waterfall (#3139)

Compare original NEWWORLD cells with a private copy of
[regional-52](regions.md). Keep the existing arch correction. Adding
more splits at these sites would touch a protected seam, a navigable
opening or the authored waterfall. The [Akil study](rocks.md) found
no general profile treatment that justifies those changes.

#### Face map

| Camera | Cell and original faces | Constraint |
|---|---|---|
| arch | `4_-1`, STEIN_03 195293 / 195294 | Keep the [4 cm bow](profile.md), apex and both feet. No second split on the opening. |
| shoulder | `5_0`, STEIN_02 / PATH_06 pairs 226282 / 228489 and 226417 / 228499 | Keep the road support. The first rock carries flags 148. |
| shoulder-end | `5_0`, STEIN_02 / WALDBODEN_03 pairs 226287 / 226504, 226411 / 226651 and 226416 / 226666 | The first two rock faces are occluders. Keep the soil edge and grass. |
| waterfall | `4_-4`, CAVEWALL_02 182632, staged local triangle 4686. Water also occupies `5_-4`. | Preserve both chunk overrides, water fields, contacts and the pool. Do not edit the shared cave material to change one outline. |

Use [the site sequence](../../../scripts/bench/khorinis-sites.bench)
on both copies. For the offline comparison, read original L0 triangles
in inventory order. Replace whole cells present in the overlay. Count
local IDs from zero in GLB primitive order before visibility filtering.
Use [depth contours](../../../scripts/content/world/relief_visibility.py)
at 640×360 with a 60° vertical field of view, no texture or alpha test.
For the far views move each eye and target 5 m back along the view axis.
Compare pixels in the symmetric difference to the opposite contour.

| View | Changed pixels, main / far | Interpretation |
|---|---|---|
| Arch | 43 / 6 | At most 1 px shift. The 12 m view changes 50 pixels within 1 px too. |
| Shoulder | 0 / 0 | Also zero after the lateral move. The straight grass boundary is internal to the slope. |
| Waterfall | 1409 / 1177 | 742 / 532 changes have no match within 32 px. The staged stream geometry occupies a different area. The sampled rock retains the same vertices and 121 / 46 px chords. |

The large waterfall difference includes water and opaque tree cards.
It cannot measure rock improvement in isolation. The angular side masses
already flank the original falls. The arch and road compare the entire
pack, including the previous contact repair. The [physical shadow](shadow.md)
is unchanged by this decision.

#### Game comparison

One offscreen pair at 640×480 on the same #2946 Linux build, noon
and 17:30, seed 73013. Both sets verified all 403 cooked cells including
contact data. Both loaded the catalogue and collision bundle. Original
and staged collision have 472,222 and 566,935 triangles respectively.
The difference includes the town and waterfall edits. The staged
material count is 206. This is a package comparison on a fixed build,
without the subsequent river, water colour and rain changes.

- The 183-frame approach retains the arch opening through the LOD
  transition. Compare `arch`, `arch-l0`, `arch12` and `arch8`. There is
  still a sharp skyline and a stretched strip of grass at the left foot.
  The original and staged ground stay in contact. The #2941 walk check
  found no unsupported sample on the 10.99 m link between farm waypoints
  07 and 08. Both versions have a maximum step of 5 cm there.
- The 96-frame shoulder move keeps the road attached. The top reads as
  a straight slope behind branches. The main visible difference is the
  direction and contrast of the fractures while the silhouette stays unchanged.
- Both streams reach the pool in the 105-frame retreat. The staged
  streams are much brighter and show less spray. The pale right wedge
  is more conspicuous. This is a limitation of the current view.
  Keep the bank to protect the existing water effect.

Private evidence under `~/.local/share/gothic-ai/relief3137/3139/`
includes paired PNGs, motion sheets and clips in `out-original` and
`out-regional`, depth masks and face IDs under `analysis`, and the
mapping in `map.log`. To undo the comparison discard the staging copies.
No installation, water or global material edits were made.

The first passage clip is invalid. The input log shows an immediate
release. The checked-in passage block starts at NW_FARM2_TO_TAVERN_07,
faces 08 and waits 3 s between press and release. It ran in the Akil
layout pair on the same staged arch, without another site run. Both
105-frame clips show about 10.4 m of travel, from z ≈ −13.9 to −24.3 m.
The control is regional-52. The other side changes materials in cell
`5_0` only. See `~/.local/share/gothic-ai/relief3137/3138/akil-regional/`
for the corrected control clip and input log. The original-game side
has camera footage and the ground check only.
