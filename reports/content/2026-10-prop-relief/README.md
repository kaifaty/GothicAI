# Relief of tiles in atlases of objects

21 october 2026, stage 2 [content-plan](../../../docs/own-content.md#how-it-works-now).

## What was wrong

The user looked at our items in the game - chest, barrel, set of the market. The tree is not "a tree at all: it is"too embossed, and the relief does not look like a fiber, as if it were an imitation. And the canopy of the market was read by a hard surface, although the original shows that it is a stretched and sagging fabric.

The reason was in numbers. The 1 stage tiles receive a normal map from the brightness of their picture: this is `bakeoff.filtered_maps`, the brightness bandwidth. The filter normalizes it so that the relief of any tile stretches to the full range. As a result, each dark streak becomes a groove, and the light one becomes a crest. `bake_atlas.py` I baked this map into an atlas with force 1.

Average slope of normal tiles that use atlases of objects:

| tile | mid-tilt | 90-percentile |
|---|---:|---:|
| tree (board, frame, rivet; pilot-copy) | 37,7° | 62,2° |
| canvas `own_prop_canvas` | 63,6° | 76,6° |
| fabric `own_prop_cloth` | 53,8° | 70,5° |
| iron, brass, steel | 54,4° | 71,5° |
| skin | 54,8° | 72,5° |
| bark | 46,7° | 66,7° |
| shop-stone | 45,5° | 66,6° |
| fur | 42,7° | 64,7° |
| rope | 39,3° | 60,6° |
| carpet | 29,0° | 67,1° |
| their procedural: glass, wax, bone | 2–4° | 5–15° |

In the fiber of wood and weaving fabric, the inclination should be within a few degrees. This surface in the game sparkles like sandpaper.

## Choice of power

On Ryzen, the same close-ups of the trolley, pointer and canopy are filmed at three relief forces ×1, ×0,25 and ×0,1 for wood, for fabrics ×0,12 and ×0,06, respectively. At ×1, the tree is granular and shiny with dots. At ×0,25, fiber and boards are read. At ×0,1, the surface is smooth. The fabric at ×0,12 looks like fabric. The user selected: wood ×0,25, fabric ×0,12, without light edges at the fabric.

![Three relief forces: a cart and a canopy; original canopy, former and new](strengths.jpg)

The canopy is separately redesigned in shape, PR #338. The canvas lies on three consoles and sags between them to 24 cm, like the original, without rigid poles. The gaze hangs from the sagging edge.

## What's changed

`scripts/content/mesh3d/blender/bake_atlas.py` bakes a map of normal tiles with force on the material of the zone:
- fabric, canvas, bag and carpet — ×0,12;
- their procedural glass tiles, wax and bones - ×1: their relief is already weak and real, glass is lead bindings;
- everything else - wood, bark, iron, stone, leather, fur, rope — ×0,25.

`tile_normal` in the atlas settings, the force for the zone is set. Light erased edges do not have fabric, rope and fur (`edge_wear`, default 0,7 edge masks). Both are written by zone in `metrics.json`. No atlas settings had to be changed.

Users named wood and fabric. Iron, stone, leather, fur and rope received ×0,25 for the same reason: their tiles came out of the same filter with the same stretched relief.

## Coking up

All right 24 satin overbaked Ryzen single-application `gq batch` (24 stream on 4 Blender in parallel 15 minutes:) 21 market item along with barrel and pilot's drawer, table, bench and chest. The inputs are copied to a separate folder Ryzen. `pack_prop.py` packed;  `market-set/content`, `mesh3d-props-atlas`, `mesh3d-chest-atlas` and `market-set/packs/pilot-barrel-crate` roots reassembled `market_pack.py`. Five items of the market with new geometry the leading session bakes the same code itself.

Median slope normal in canopy atlas — 40,7° → 3,9°. The cart has about 9°: the rounded edges of Bevel are left, they are conceived.

## In-game verification

Ryzen was busy playing the user, so the "was/became" comparison was shot in Mac, the script [`own-mesh-relief.bench`](../../../scripts/bench/own-mesh-relief.bench). 16 close-ups: barrel, box, table, bench, chest, trolley, sign, canopy, window from the inside, closet. Two Roots of Content: The Old Baking and the New. Engine – build 21 October 00:15 from neighboring worktree: it has a GLB bootloader and census. The engine on Mac does not have its assembly line.

![It was and was: chest, barrel, shop, shed](before-after.jpg)

Results:
- Census: All 10 items are taken from our GLB at both roots. The open file sets of the two runs coincided completely: 4064 file and 366 sub-substitute. The store and the chest engine still reads the original `.MDL`, `.MDH`, `.MSB` and animation: so arranged the substitution of MOB – our mesh, the hierarchy and animation remain the engine.
-  `own-mesh-market` market footage (without FPS measurement: no cadence in this build) with new root: 24 from 24 mesh replaced, no discovery of the original mesh.
- The tree became smoother, it shows the fiber, and the spot highlights disappeared. Barrel hoops and chest strips are cleaner, stones of the bench "without scale". The canopy fabric and curtains are soft.

Restriction: on this assembly, individual vob from run to run sometimes do not fall into the frame: the cabinet, ropes at the trolley, lamppost. This is seen with the old root and with the new one, the censuses coincide. It's not about overbaking.  Hi-Z cutoff on Metal, repaired by 21 October ([report](../../engine/2026-10-21-hiz-culling/README.md)). After repairing the `own-mesh-relief` with the new root gave all 16 frames with all items.

## Repeat

```sh
# bake one item (Mac or Ryzen), then packet
$B -b --factory-startup -P scripts/content/mesh3d/blender/bake_atlas.py -- \
  scripts/content/mesh3d/blender/<item>-atlas.json <content-staging>/market-set/build/<item>/atlas
uv run --no-project --with numpy --with pillow python scripts/content/mesh3d/pack_prop.py \
  --bake <bake dir> --visual <VISUAL> --name market-<item> --output <content-staging>/market-set/packs/<item>
# play-off
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN GOTHIC_AI=0 MOVABLE_VOBS=0 TIMEOUT=900 \
  JIVAT_CONTENT=<root> JIVAT_CENSUS=<absolute out>/census.json scripts/bench.sh own-mesh-relief <absolute out>
```
