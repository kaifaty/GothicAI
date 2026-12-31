# Tree rendering and performance plan

Status: plan, 2026-11-18.  2026-11-18 user decided to write down six measures to reduce the cost of trees in the plan and lead them step by step; the task is set by the leading session Claude, performs Codex (`gpt-6.2-sol`, `ultra`).

See the [forest architecture and phased rollout](forest-architecture.md) for the mixed grove, renderer selection and ecosystem milestones.

Frames:
- the type of spruce A and its movement in the wind is accepted by the user (2026-11-17, 2026-11-18): the steps of the plan do not change them, except for the step 5, which is only with the consent of the user;
- the view of each step that is visible to the eye, takes the user on the clip; the video and video clips are being watched by the host;
- measurements - on budget ([`AGENTS.md`](../AGENTS.md), section "Tests"): the problem with the code price itself does not measure, the price of the batch of steps removes one common run;
- base - [methodologies](../reports/engine/2026-11-16-modern-trees/tree-optimization.md) and [price-test](../reports/engine/2026-11-16-modern-trees/tree-cost.md).

## How it works now

### Forest59 sector experiment

The native probe reads [offline wood cuts and sector meshes](../scripts/bench/forest59/README.md#crown-sectors)
next to the FGP2 crown cache. Run `Forest cook-wood` on the source
tile before rendering. Omit `FIR_SECTORS` for the individual tree path.
This conversion is specific to the fixed comparison asset and repeated
tile. It does not change installed game content.

The renderer pairs visibility queues within the existing payload limit.
Tree poses need a second slot only for motion vectors. Check five static
distances and both flight and cut tracks with wind on and off, including
overflow counters and paired frames. See the [memory layout](../scripts/bench/forest59/README.md#visibility-memory).

### Mixed grove pilot at Akil's farm

The [layout sidecar](../scripts/content/tree_grove.json) is input to the offline
[exporter](../scripts/content/tree_grove.py). Run the [reference export](#mixed-grove-reference-export)
with an additional `--layout scripts/content/tree_grove.json` argument. Use a fresh
output directory and the NEWWORLD folder containing chunks, scene.json and waynet.json.
The engine reads the standard `worlds/NEWWORLD/vobs.d/grove.json`, replacement
landscape chunks and the shared tree meshes and materials. Omit the content overlay to disable it.
Omit the layout argument to export the original four reference trees.

Version 1 uses world XZ centimetres. Bounds are min X, min Z, max X, max Z.
Circles are centre X, centre Z and radius. A pinned oak or spruce claims its
place before procedural stands. An invalid pin fails the build. Each stand
samples 192 points in a disk in file order. Its ID and the global seed determine
its random stream. The oak share is a candidate probability, not a quota.
Keys depend on stand and sample index, never on the number of accepted trees.
Keep the seed and IDs unchanged for comparisons.

The root footprint (4.5 m for oak and 2.1 m for spruce) must clear protected
circles, openings, solid placements, road, field, water and structure bounds,
and waynet edges with another 1.75 m of clearance. Spacing radii of 10.5 m
and 4.75 m permit partial canopy overlap. Oaks fit the terrain plane, spruces
use a ground probe. These conservative 2D tests can overexclude stacked terrain.
They do not certify crown clearance, navigation, or collisions. The pilot has
no collision for the new trees and no ecosystem state. Removing the overlay
restores the original world, including its tree collision.

The supplied `replace_existing` layout is restricted to the NW_FARM2 rectangle.
It removes standing Model placements by key and filters two forest meshes baked
into the landscape. Connected components cross chunk boundaries. For this
specific forest, the 53-face hardwood stems and BARK_02 pine stems own the
nearest islands of their species in XZ. Stem centres use half-open bounds.
Detached foliage ownership is an approximation near the boundary. Stumps,
logs, shrubs and ground remain. Keep the GLBs and VOB operations together.
Use a matching `content-convert` for the index, changed WCBs, cloth and far
tiles. The exporter runs the normal world cook and verification when available.
Build in an empty location, separate from other edits of these same chunks.

In replacement mode, retained crown bounds constrain new trees. Two light
windows reserve the entire crown footprint and its projected shadow at noon.
The estimate uses the direction in `Sky::updateLight` at the lowest sampled ground height in each window (1 m grid), with
18.5/5.4 m crown radii and 29.5/18.5 m height bounds for oak/spruce. Terrain,
wind, other times of day and shadows from outside the site can change the
result. No scene-wide lighting, shader or exposure adjustment is applied.
Omit `replace_existing` for additive placement with root clearance only.

The optional `understory` object gives upper limits per adult for 13 m poles,
7 m young spruces, 2.8 m saplings and the local NW_NATURE_BUSH_56P shrub.
Each stratum tries up to 18 positions per original parent in a 6–17.5 m sector.
Placement proceeds tall to short regardless of JSON key order. Stable random
streams use the parent key, stage and layout seed. Understory never seeds more
understory. The original adults win all conflicts. Omit both `understory` and
`vary_crowns` to reproduce the sparse 24-tree layout with both light windows.

The three spruce profiles change stem dimensions, branch arrangement and
seed at export. Each adds three shared GLBs, reuses the adult materials and
has its own root and crown clearance. Distant saplings retain 48% of triangles
to preserve wind-bearing limbs. The shrub reuses the base visual and its
local pivot offset. These are static placements without growth or collision.
Age variants of the oak and a simulation of competition are still pending.

The pilot enables `vary_crowns` in the layout. After all positions are final,
each spruce stage uses three shared forms with the same materials. The original
keeps its full skirt. SPIRE starts higher with shorter rising limbs. OPEN uses
more gaps, asymmetric reach and drooping lower branches. Each variant is built
from a separate fixed seed, keeping the three LODs on one scaffold. The
exporter rejects spruce geometry outside the placement radius or height.

Pinned spruces keep their original form. Within each stage, assign the rest
by stable key. The layout seed and key order the choices, excluding the forms
of the two nearest already assigned neighbours. Later assignments can still
create matching pairs. Omit only `vary_crowns` to restore one form per stage
with identical positions, rotations, age mix, oak and shrub geometry. No
runtime selector or per-instance material is required.

Compare [tree-mixed](../scripts/bench/tree-mixed.bench) with the previous
additive overlay and the replacement on the same build. Each camera samples
four seconds at normal cadence before the shot. Check all seven captures, the layer count and repeated exports. The
older tree-grove route is a separate model inspection away from NW_FARM2.

The material of the tree is declared a field `"foliage": {"anchor": "tree"}`; snag GLB with `COLOR_0`.

| What | State | Document |
|---|---|---|
| Wind: trunk, branches in length, needles; gusts on the crown | user-accepted | [`tree-wind.md`](../reports/engine/2026-11-16-modern-trees/tree-wind.md) |
| The wind is stained with distance: needles, legs, trunk | switched on, `JIVAT_TREE_WIND_FADE=0` turned off | ibid., section 4 |
| Bilateral submissions | included | [`two-sided.md`](../reports/engine/2026-11-16-modern-trees/two-sided.md) |
| The light of the crown on the openness from the top | user-accepted | [`crown-light.md`](../reports/engine/2026-11-16-modern-trees/crown-light.md) |
| Crohns excluded from state passage of barriers | switched on, `JIVAT_HIZ_SKIP_CROWNS=0` turned off | [`hiz-occluders.md`](../reports/engine/2026-11-16-modern-trees/hiz-occluders.md) |
| Precise `HiZ` Main View Reads Crossed Texels. The box of wood is taken on the material and selected GLB with a damping supply of wind |  `JIVAT_HIZ_PRECISE=0` or `[INTERNAL] hizPrecise=0` returns to the previous rule | [`tree-hidden.md`](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3a-whats-built) |
| LOD by the contribution of the crown to the main | enabled in the GPU slice and HiZ history, including parallel recording; `JIVAT_TREE_COVERAGE_LOD=0` switch off | [Mechanism and reception](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md) |
| Biphase cutting of oils. The winners of the last frame replenish the depth of the current frame, closed clusters are shot on it. The `GBuffer` color is drawn once. When reassembling the history, the engine reuses GPU buffers of commands and blocks, if the layout of the blocks remains the same. The barriers, early depth and `GBuffer` use the invariant position of the vertex, including the vertex Metal. The test standard draws `pMain` step 3and write down ID breakdown 3 | enabled on supported hardware, `JIVAT_HIZ_HISTORY=0` or `[INTERNAL] hizHistory=0` returns the 3 step | [`tree-hidden.md`](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3b-whats-built) |
| With the complete re-creation of the texture bank of the current frame slot, the HiZ history graphical commands with arrays reuse a separate set of array descriptors. Vulkan selects compatible shader options and layout of two sets. Point updates of the bank, computational commands, other passes, Vulkan with a descriptor heap and other backends use a regular binding | automatically in the history passage on Vulkan with descriptor sets | [Pixel reconciliation and measurement](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#separate-descriptors-in-the-aisle-with-history-in-the-re-creation-of-arrays-2026-11-23) |
| Levels of detail: up to four rough grids in the `levels` field, hard shift in height on the screen, the rays see the roughest level | switched on, `JIVAT_MESH_LEVELS=0` turned off | [`tree-lod.md`](../reports/engine/2026-11-16-modern-trees/tree-lod.md) |
| Local slice of needles by recording `hierarchy` in `meshes.json`. Complementary mask smoothly replaces the daughter slice by the parent, then 3D-el with wood - imposter in the 56–46 px band at the threshold 49 px. Mesh-the path provides the cut-off nodes in whole groups on 2–8. On solar m3, the total needle is replaced by L1 if the height with wind reserve and scale does not exceed the 800 of virtual level texels. The pitch retains the previous team and complementary mask. GLB wood and shadow patterns change in bands around the thresholds of levels (400–50 px) and shadow (scales full L1 → L2 → L4 on 800, 400 and 240 px). The second cluster draws the rough side, the shadow divides cells across the light. Solar m7/m8 take one L4if the diagonal of the tree with the maximum margin for wind among its materials and the scale of the specimen is placed in the threshold L4 virtual-texel | pilot is off by default. `JIVAT_TREE_BOUGH_LOD=1`  `[INTERNAL] treeBoughLod=1` includes, `[INTERNAL] treeBoughLodCpu=1` selects CPU standard. Shaders of the joint are used only for static meds with a loaded hierarchy | [junction](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#imposter-joint-dissolution), [change-of-wood](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#smooth-change-of-wood-and-shade), [off-scheme](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#the-price-of-the-circuit-off), [price-in](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#cheap-cut-out-drawing) |
| LOD by the contribution of the crown to the main | Prototype for `JIVAT_TREE_COVERAGE_LOD=1` | [Conditions and measurements](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md#prototype) |
| Imposter of its static mix: baked views in the last stage of `levels`, standard lighting through the G buffer, the latest GLB for rays and backup shadow | switched on, `JIVAT_IMPOSTORS=0` or `[INTERNAL] impostors=0` turned off | [`tree-impostor.md`](../reports/engine/2026-11-16-modern-trees/tree-impostor.md) |
| The shadows of the tree move from GLB images to their rough level below `[INTERNAL] shadowLevelNearPx` in terms of the size of the image 1080p. To return the height must reach 110 % of the threshold. It's a default 800 and 880 px. Outside the pilot hierarchy, the sun and the lamps use the same step. VSM takes the slugs whose spheres touch the page entry. In sunny pages, the mesh shader of needles cuts off the triangle if all three vertices after the wind lie behind the same edge of the record. Ere with hierarchy for which `JIVAT_TREE_BOUGH_LOD` bands are included use a fixed boundary 800 px. The trial selection misses them. | `JIVAT_SHADOW_LEVEL_NEAR_PX` set-up 400 px. `JIVAT_SHADOW_LEVELS=0`  `[INTERNAL] shadowLevels=0` returns GLB images | [Threshold and counters](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#600-px-threshold-sample-and-pair-breakdown) |
| Whole L4 Eats with Hierarchy on Sun Pages `m7–m8`. Engine checks spruce diameter with wind reserve in texel pages. If the diameter fits the L4 threshold, the bark and needles pick it together. The spheres of individual meslets are routinely selected by atlas recording | when `treeBoughLod` and `shadowLevels` are included and loaded L4.  `shadow levels full` test bench team returns full shadow | [Time-by-time reconciliation and A/B/B/A](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#l4-sun-paged-m7m8-2026-11-24) |
| Needles with a hierarchy from 225 to 914 px with 1080p solarize `m0–m6` copyright L4. In the near-band, L4 takes up the share of L1, keeping the mask full of needles. The rest of the bands within the range are drawn by the owner of the crown entirely. | when `treeBoughLod` and `shadowLevels` are included and loaded L4 | [party 1](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#5-procedure-and-budget-for-runs) |
| On `m4–m6` ’s sun pages, fog requests retain a mark on whether the atlas record covers the surface of the atlas GBuffer. Whole L4 take records without such marks in their rectangle and in stock for one page for the filter. Page size and receiver depth are maintained | the same `treeBoughLod`, `shadowLevels` and L4 | [Color reconciliation in motion and A/B/B/A](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#l4-fog-paper-m5m6) |
| The normal needle map in GBuffer is valid on L0 and L1. Compact slice uses top normals below the author's height of L2 in the pixels of the internal frame | with the included mix levels and material maps | [party 1](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#5-procedure-and-budget-for-runs) |

The collision on the material, the cut-off of the picture by size and the separate cut-off of parts of the tree remain in the plan. The shadow of the sun over a large forest still blinks in the background, repair is a separate task.

### Numbers on 2026-11-20

- Ael A - 45 167 triangles. Random levels of the test bench - 22 570, 11 262, 5 639 and 1 408 triangles below 400, 200, 100 and 50 pixels. The 4 step candidate on the same thresholds is 15 052, 5 645, 2 257 and 1 406 triangles. [Acceptance numbers](../reports/content/2026-11-trees/fir/README.md#levels-of-detail).
- In the base `NEWWORLD` mesh in this 535 026 meter of triangles.
- [Total step measurement 3](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#total-step-measurement-3-2026-11-20) repeated the set of 1 024 A firs with four rough levels, an imposter and its shadow level on RTX 3080 at 2560×1440. In the table, the option included 3and 3b. time GPU and triangles of all passages. Forest-free control - 4,8–5,2 ms on standing views and 6,93 ms in aisle.

| Type | Scene, Ms | Over-control, MS | Triangles, millions | `GBuffer`, ms | `VSM-rendering`, ms |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 16,29 | +11,39 | 27,81 | 3,78 | 4,70 |
|  30 m | 10,20 | +5,31 | 12,98 | 3,18 | 1,24 |
| With 100 m | 9,11 | +3,97 | 9,01 | 2,39 | 1,09 |
|  300 m | 7,02 | +2,22 | 7,33 | 1,91 | 1,27 |
| The hero's passage | 16,94 | +10,00 | 18,42 | 4,13 | 3,66 |

With its shadow level, demand has held within 524 288 pairs on all types. Peak - 396 622 pairs. Over-control `VSM-rendering` stands +0,64–0,89 ms on external standing views, +3,20 ms on aisle and +4,40 ms on the inside. `GBuffer` adds from +0,98 ms with 300 m to +2,97 ms on the pass.

### Goal

** 2026-11-26 final solution: result accepted, program closed without prototypes.** The objective of the 8 ms P50 full frame refers to the far and outer views of the forest where it is performed (~6,5–7 ms with 300 m). Inside a dense forest of 1 024 firs on RTX 3080 with the accepted crown species, the limit is confirmed by measurements and models ~11,9 ms P50 on 1 and ~15,0 ms batch control on crown-fix to measures; favorable full visibility buffer model with light foliage, async queues and ECS gives the floor ~10,4 / ~12,1 ms - the gate of winning ≥4,15 ms does not pass. Records: [note 8 ms](../reports/engine/2026-11-16-modern-trees/tree-8ms.md), [variant](../reports/engine/2026-11-16-modern-trees/tree-8ms-variants.md), [designs and gates](../reports/engine/2026-11-16-modern-trees/tree-8ms-designs.md), [plan VB](renderer-vb-plan.md), [current-limiter](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#current-limiter-2026-11-26).

The previous fence of the sample price remains a historical landmark up to 4 ms of video card over control, of which `GBuffer` ≤ 2,5 ms shadow ≤ 1 ms, GI and screens ≤ 0,5 ms; main passage - no more than ~10 million triangles per forest. By measuring the step 3 frame fit in +4 ms with 300 m and at the border with 100 m (+3,97 ms).

### Oriented needle samples

For the voxel-only spruce comparison, pass `--oriented-crown` to
`content-convert cook-tree-clod` with the FIRG source, rig, `--shoots`
and `--crown-motion adaptive`. Use a separate target GLB. The converter
keeps the trunk, promotes the finest voxel level to the near cut and omits
the polygon shoot sidecar. Omit the option for the usual hybrid. Existing
spherical assets still use format 2. Format 3 requires a matching engine.

In `clustervoxels.cpp` triangles at least three times as long as their
altitude contribute an area-weighted outer product of their longest
edge in rest space. Collapse the sums with the grid. In `crownbake.inl`
keep the dominant axis if it accounts for at least two thirds of the
sampled area. Each occupied cell carries the original material and
centroid/radius word and one extra word for an octahedral axis (two
signed normalized 16-bit components). Zero selects spherical coverage.

The camera and VSM share `voxelSurfaceHit` in `cluster_voxel_decode.glsl`.
Squash the ray and its offset along the axis by four before intersecting
a sphere of radius r/2. This gives semi-axes 2r, r/2, r/2 and preserves
the ray parameter inside the current cell. It preserves side-on area
before clipping, not end-on coverage. The subpixel VSM shortcut still
uses block coverage. Ray tracing proxies approximate the ellipsoid with
an oriented octahedron. Instances share pages and the tile queue layout.

Compare the same Forest59 placement hash, five distances and flight
against spherical crowns and the hybrid. Check close shape, gaps in
the silhouette, GPU cost and board peak before adopting the format.
Keep this cook opt-in while the quality or frame budget is unresolved.

## Voxel blocks close to the camera

When a voxel block crosses the eye plane its projected rectangle can fill
the viewport. A single 64-thread workgroup used to trace that whole rectangle.
With fine Hi-Z and 64-bit visibility, the brick-only camera pass in
`vis_voxel_raster.comp` now queues projections of at least 16,384 pixels.
`VisBuffer` dispatches `VisBuffer-Voxel-Large` per slice. Up to 1,024
workgroups share each projection and reuse its packed transform, occupancy,
depth bound and visibility ID. The 1,024-entry scratch queue is reused between
slices. The workgroup handles projections of 512 to 16,383 pixels and
queue overflow in 8×8 tiles. Mip 1 of the fine pyramid bounds the farthest
depth over the entire tile. Reject only when the nearest possible block
depth exceeds that bound. Clip surviving tiles to the projection and
keep the per-pixel depth test. Smaller projections use the pixel list.

`VisBuffer` clears tile counts once per camera pass. Each slice has its
own job and active tile counters. One workgroup consumes each active
tile and clears its count before the next slice reuses the list. Overflow
coordinates reuse the completed pixel list's ray storage. The camera shader
appends surviving references to shared 8×8 screen tiles and schedules
`VisBuffer-Voxel-Tiles` only for active tiles. One group ranks up to 32
references by conservative near depth. Each lane maintains the closest
packed depth and visibility ID for one pixel. Stop only beyond the depth
tolerance, so equal-depth candidates still compete by ID. The group writes
at most once per pixel. The diagnostic variant counts the skipped candidates
without launching their rays.

The scratch space holds up to 65,536 projections per slice. The first
262,144 tiles have reference lists. If any limit is reached, rasterize just
the excess coverage directly. At 2560×1440 the scratch buffers request
about 11.47 MiB. Driver allocations and board memory can grow by more.
This trades memory and some overhead on sparse views for shorter flights
through overlapping crowns. No new player setting.

On Vulkan with 64-bit atomics, set `JIVAT_VOXEL_STATS=1` for a separate
diagnostic run. The brick-only shaders keep both tile and large dispatches.
For each logged frame, sum `camera V*` levels separately from the sun.
`depthReject + rays` counts pixel candidates after whole-block culling.
Rejected partial tiles contribute only their overlap with the projection.
Divide by viewport area for candidates per screen pixel. `steps` counts cell
tests, and `hits` precedes the final depth competition. Readback is delayed,
so exclude unreported frames at shutdown. The counters perturb scheduling
and do not measure pass duration.

Shoot fields retain their own traversal. Disabling
`JIVAT_VIS_FINE_HIZ` also disables the queue. To isolate the change,
compare builds with fine Hi-Z enabled in both, four slices, near-crown
caching and `JIVAT_GPU_PASSES=1`. Include both large and tile passes exactly once
in the voxel total. Inspect the flight P95 and maximum, matched PNGs and
the distant VSM pass before accepting a speedup.

## Plan

Numbers – as the user called them; order of work - in the column "queue". Each step is one or more narrow tasks to the performer, each with its own "ready when the".

| № | Step | Action | Acceptance | queue | State |
|---|---|---|---|---|---|
| 1 | Shadows | the tree is a more silhouetteed tree (debt [#1556](https://github.com/kaifaty/GothicAI/issues/1556)); the shadow only paints the parts of the tree that are on the page | counter-couple "meshlet-page" below the limit on all types of test bench; shadowless; `VSM-rendering` forest ≤ 1 ms over control; pair of shadows | 2, post-blink | level is realized, near the shadow takes GLB pictures. On five types, the maximum 205 401 from 524 288 pairs. Four pairs are reshot for viewing, the price is in the overall run. [Note](../reports/engine/2026-11-16-modern-trees/tree-shadow-level.md) |
| 2 | Tail in the distance | 2a is the fourth gross level (about 1/32, below 50 pixels) and the engine level limit to four; 2b - imposter further and script of its baking | clip of the flight to 400 m: the change is not visible; triangles with 300 m - several times less | 2a-first; 2b – parallel to the step 3 of the landscape hierarchy | 2a - implemented, the clip is waiting to be viewed, frozen in the general run. 2b - view accepted by 2026-11-19 user on the flyby clip and the pair on the threshold; in the working content of spruce is not yet, the satin is baked along with the set when the spruce enters the world |
| 3? | Accurate check on the pyramid of barriers | the smallest mip with a coating up to 2×2, only crossed teksels. Box of material of the selected level with a damping supply of wind | no won pixels in cut-off clusters on standing and moving views | 3 | implemented, 0 violations on 7 species, including 4 flyby points. Frame is cheaper on 0,63–0,98 ms inside, with 100 m and on the aisle, with 30 and 300 m difference within noise. In order of launches, this win is rather underestimated ([amendment](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#launch-order-in-the-application)). [Results](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3a-whats-built) |
| 3b | Depth of the previous frame | early depth of the winners of the last frame, checking the rest of the fir trees on the fresh pyramid | no pixels won, the same depth and ID in paired frames | after 3 | implemented, 0 lost pixels and 0 discrepancies depth ID in 248 standard-pair `pMain` step 3. Frame is cheaper on 4,28 ms inside and on 3,84 ms on the aisle. Outside, the 0,59–1,38 ms win is the same size as the contribution of the launch order, and not confirmed ([amendment](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#launch-order-in-the-application)). [Device and inspection](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3b-whats-built) |
| 3in | Parts of the tree | cutting-off and crown tiers | result 3and 3b | after 3b | not started |
| 4 | Meaningful levels | the spruce generator builds levels itself: first the inside of the crown goes away, the cards are enlarged along the tiers; substitute casual thinning | pairs "full/level" on the thresholds; levels are easier with the same silhouette and tone | 4 | tolerances are made on 400, 100 and 50 pixels. Approximation on 200 pixels accepted by the leading.  20 Levels Sets Verified. Flight and couple of frames postponed |
| 4? | Smooth reduction | the crown retains the beginning of an ordered list of cards by screen height, the edge of the list gradually disappears | one continuous flight through all previous rapids to the imposter without any apparent shift | after 4, tie with 2b | exploration ([note](../reports/engine/2026-11-16-modern-trees/tree-smooth-lod.md)) |
| 4b | Paw simplification | trunk and branches retain shape and wind, shoots merge into paws and parts of a tier along their screen sills, then spruce dissolves into an imposter | a curve of cards from full spruce to imposter and continuous round trip without any visible shifts, including light layers near 200 px | after 4, first check the baking without playing |  1–2 tasks gave the parent's 1 673 set ×4.  3–5 tasks added compact feed, paw dissolution and a joint with an imposter under the flag. Type B accepted, its price after packing groups — [cut-out](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#cheap-cut-out-drawing). [Measurements of the set ×4](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#set-4), [turn](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#implementation-queue) |
| 5 | A full spruce | ease the near level (45 thousand after bunches of paws) | only with the consent of the user: changes the accepted form | — | wait |
| 6 | pixels | the depth of the leaf with the check "equal to"; card-line | first-shot re-drawing; do it if pixels are a significant fraction of the price | 6 | not started. Early depth of visible crowns in 3b works as a depth pre-pass for a portion of the foliage |

General price run - after steps 2and 1then 3 and 4then 2b  1 024 forest, measures switched by environment variables, one run per variant.

Cut-off by size delayed. The threshold 32 px on the views of the test bench does not remove anything, 64 px removes visible spruce, and distant spruce already covers the imposter.

### dense forest at 720p Sun shadows and hidden branches

**Plan from 22 November 2026 .** The goal of the game is 8 ms on full frame. In the initial measurement of the forest from 1 024 fir trees on RTX 3080  1280×720 → 2560×1440 was 14,04 ms on average and 14,84 ms on average P95.  GPU — 13,98 ms, including 5,04 ms on `VSM-rendering` and 3,32 ms on `GBuffer`. For the main view, 4,44 million needle triangles per frame are selected. Before 8 ms on P95 in this perspective remains 6,84 ms. At the time of drawing up the plan, measurement on the move with such a permit was not yet. Below are the results for mixed landing. Source numbers – `tree-budget-sparse-cost/budget-8ms-20261122/matrix.csv` per storage, `original-taau/view-1` string, build `916656950`.

**1. Measure what work you can miss.** In archival 569 footage from inside the forest, the two coarsest solar levels of m7–m8 are found to be in the forest 38 719 from 331 143 pairs "meshlet-record card" per frame (11,7 %), the two most detailed m0–m1 — 94 360 (28,5 %). That's the geometry feed number. There is no stable identifier of the content of each page in the journal. Now the table and the atlas are being rebuilt, the camera shifts the projection, and the sun turns with game time. [Page path through the engine](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#the-sun-is-redrawn-every-frame)

- In one diagnostic run, leave the usual drawing. First, compare the matrix of the sun in neighboring frames. A precise repetition is possible as long as the rays and depth coincide on the grid of this mipe. If the upper limit on the passage is already small, the development of the cache is stopped. For the remaining tiles, compare the world cell in the light projection, the old and new covering of the valves, the wind, the geometry stage, the depth range of the receivers and filter neighbors. Separately calculate the coincidence of the address, proved suitable depth and reasons for the reset. Weigh the result in pairs and triangles. For a combined rectangle, count the skip of the entire drawing only when the entire recording is suitable.
- For a backup version of shadows, count the pairs m0–m1, which the depth test of the receivers would allow you to skip. For the main view, count the selected knots and triangles of the crown entirely outside the view, then separately those that close the already built depth. Distinguish between a normal full mesh and a compact cut. To decide to use the result of the hero's passage with the wind and the clock on a par with the standing view.

**2. Choose a pilot for solar shadows.** The proposed threshold for a prototype cache - at least a quarter of the solar pairs supplied on the route are suitable for accurate reuse. This is the threshold for idea selection. Savings in milliseconds will determine the measurement.

- With a sufficient share, take one meep with the largest amount of work. Keep depth in a limited pool of tiles. Reuse is permitted at the same position of light rays and sufficient depth coverage. If you miss or repress the page, clean and draw in this frame. Movement, appearance and removal of the flap mark both old and new coating. Consider the live wind next to the hero, the change of shadow LOD and the weight of the transition. When changing the grid of light, the world or re-creating the atlas, drop incompatible tiles. Take changes from regular updates of facilities. Measure memory, copying, selection time and redrawing peaks. Cash of the lamps had previously added about 1,6 pr Ryzen due to the collection of changes to CPU. [Experience with lamp cache](../reports/render-features/2026-11-04-vsm-cache/why-slower.md) · [Wind and VSM caching of Y Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine#deformationandfoliage)
- If the shadow is suitable mainly with a stopped clock or only on a standing camera, proceed to cut off the depth of the receivers on the ground m0–m1. For a smack with a margin to the wind, let the pair pass only if it is entirely behind all the affected receivers. Apply the same criterion for counting and recording pairs. If the depth is not fully covered, at the filter boundary and for fog requests leave the usual feed. [Existing cluster-level test and project for memlet](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#accurate-selection-of-the-meshlet-by-depth-of-receivers)

**3. Cut off branches before recording the main view command.** The baked box of the node covers the source and simplified cards with a margin for the wind. Check it for actual wind strength of material and converting instance. Start with a review boundary test at an already selected node before writing in `boughEmit`. If the diagnosis showed a significant remnant of hidden geometry, pass by the already built pyramid of depth of the current frame (HiZ). For large groups, check the nearest depth of the box for all crossed cells. At an uncertain boundary, crossing the near plane or an unreliable depth, the group draw. When jumping the camera, use a staff history reset. Keep the weights of both sides of the LOD transition and fast path full mesh. Hidden from the camera branch can still cast visible shadow, so the new screening acts only in the main form. A separate pre-passage of needles has already added 3,40 ms from inside the forest. [Stock up for the wind](../scripts/content/mesh3d/blender/fir_hierarchy.py) · [Recording branch geometry](../Jivat/shader/materials/tree_bough_expand.comp) · [Procedure for working with HiZ](../Jivat/common/graphics/renderer_hiz_history.cpp) · [Isolated samples](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#cheap-cut-out-drawing)

**Acceptance.** Check the existing CPU-standard boundaries of nodes and level transitions, collect the usual index and mesh-feed. In test frames, play the original and new paths on the same game tick with the same camera, wind and phase TAA. For the crown, the standard builds its own complete list of selected branches before a new dropout. Verify the depth and mask of the cover broken down to TAAU. Compact cards record the owner’s zero ID, so a ID comparison alone is not enough. For the sun, compare the filtered visibility of light on the same receivers, including the near needle, page edge and fog. The criterion for precise measures is zero lost visible pixels and the coincidence of the visibility of the sun in the exact format. Check for quick turn, exit from behind the barrel, teleport and sun movement. A short clip of the wind pass is watched by Claude and user. [Slice contract](../Jivat/tests/tree_bough_cut_test.h) · [The independent depth test and ID](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#acceptance-3b)

**Budget Ryzen.** One mixed landing from the last measurement allows in one run to remove a dense forest (`view-1`), two near spruces against the background of 1 022 distant (`view-3`) and a nine-second pass hero (`view-5`). RTX 3080, Vulkan, TAAU 720p → 1440p, same output mode without VSync, start time and wind setup. For standing species – 20 with exposure and 8 with sample. Archival `mixed-taau` gives 14,04 / 15,02 ms and 8,51 / 9,19 ms full frame (average / P95) respectively. [Cameras and route](../scripts/bench/perf-trees.bench)

| Stage | Game launches | Planned window limit `gq quiet` |
|---|---:|---:|
| Diagnostics of 1 step with one warming up | 1 | 5 min |
| Total measurement assembly after implementation of two measures. One control for the new route, only shadows, only branches, both measures | 4 | 11 mines with general warming up and verification personnel outside the timing |
| Complete plan | **5** | **16 min** |

If one measure reaches implementation, the second application contains control and this measure is 2 launch, 6 minutes, with only diagnostics **3 launch, 11 minutes**. If there is no prospect of both measures, stop after the first application. In the measured segments, leave the GPU standard timers and VSM counters, turn off extended tracing and double rendering. Take the average and P95 GPU and full frame, `VSM-rendering`, `VSM-visibility`, `Bough-cut`, `GBuffer`, number of pairs and triangles served, frequency GPU. The proposed result of the game is to win at least 1 ms average GPU from the inside and 1 ms P95 full frame on the aisle, while preserving P95 sparse appearance within the scatter of the test bench. General inspection time includes the cost of selection and maintenance of the cache. If the combination does not give a win over the best single measure, leave the single measure. When the noise level difference is different, the result is uncertain.

#### Diagnosis on the moving sun

In the game on Ryzen, the clock and wind went all the way. Hero in 9 seconds passed 30,84 m. Of 2 242, the images with full reading of the counters were not kept on any solar projection. The upper limit for the exact reuse of whole pages was 0 % for each of the three types. For cutting off in depth, there are not enough values from water and transparent materials, filter neighbors and spare meeps. Therefore, in the comparative run included another accurate test for shadows. It checks whether the geometry of the wind-stocked junction can even touch the rectangle of the m0 page or m1.

| Type | Triangles needles outside the frame on average | Percentage of all served needles | More triangles behind closed groups | Geometric misses past sunny pages per frame | Proportion of all solar pairs |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 867 thousand. | 19,52 % | 93 thousand. | 12 762 | 3,85 % |
| Two firs close, 1 022 far away | 0 | 0 % | 19 thousand. | 1 758 | 1,68 % |
| The hero's passage | 772 thousand. | 21,60 % | 19 thousand. | 10 339 | 4,29 % |

In comparison of branches, only the output beyond the frame border is checked. The price of the depth test by group will be measured separately if it goes into implementation. Diagnostic Archive – `forest-dense-16/runs/20261122T143310Z/diagnosis/` on Storage.

#### Full frame time

Four modes of one `4f74fcb11fcc` build on RTX 3080. In the table the average / P95 interval between submitted frames, MS.  1280×720 resolution from TAAU to 2560×1440, Vulkan IMMEDIATE, a forest of 1 024 fir trees. In each row, the hero ran 30,81–30,84 m in nine seconds. The order of the rows corresponds to the order of the launches after the general warming up of 90 s

| Mode | Inside the forest | The hero's passage | Two near-fare |
|---|---:|---:|---:|
| Controlling | 12,83 / 13,63 | 12,42 / 13,53 | 8,42 / 9,05 |
| Weeding out branches abroad frame | 13,04 / 14,43 | 12,46 / 13,72 | 8,52 / 9,12 |
| Branches and corners of sun pages | 13,21 / 14,25 | 12,58 / 13,76 | 8,61 / 9,31 |
| Only the corners of sun pages | 13,69 / 15,57 | 12,91 / 14,03 | 8,67 / 9,16 |

When weeding out branches, the average `GBuffer` time decreased from 3,019 to 2,844 ms inside the forest and from 2,978 to 2,802 ms on the aisle.  0,033 and 0,052 ms were added to the selection of branches, respectively. Between these two launches, the average GPU frequency decreased by 58 and 57 MHz. On three test frames, two passes on one tick were compared 2 764 800 pixel-to-pixel TAAU. Of these, in the 65 894 pixels, a needle of a compact slice is visible. Lost and added needle pixels and bit depth discrepancies — 0. On all four modes of VSM overflows and pair losses — 0. For the selection of angles of the sun pages, the depth comparison on GPU was not performed. Source profiles – `forest-dense-16/runs/20261122T143310Z/matrix/` on storage.

**Checking the rules.** After 60, the branches were weeded out and the control was repeated in reverse order on the same binary. Inside the forest, the dropout was 0,04 ms faster, in the first order it was at 0,21 ms slower. With the equal weight of the two comparisons, the average full frame time increased from 13,00 to 13,08 ms, the average of the two P95 values increased from 13,88 to 14,21 ms. In rarefied form, the average increased from 8,42 to 8,55 ms.

On the pass in the reverse run, the hero with the screening ran at the angle of 94,9° instead of 110°. With the same route length, the finish was shifted to 8,47 m relative to control, so this repeat is excluded from the on-the-go comparison. In the main four runs the direction coincided, the maximum deviation of the finish from control was 2,66 cm. There, the branch screening added 0,038 ms to the average frame and 0,189 ms to the average frame P95. In total, six test frames matched the depth and mask of needles on 5 529 600 pixels.

The time of the whole frame did not confirm the gain from either weeding out branches or from testing the angles of the sun pages. Both of these are in the experimental assembly. The Ryzen window was occupied by diagnostics - 186,99 s, four main modes - 487,66 s and repeat - 259,67 s. Total `gq` — **934,31 sil 960 with** with warming up and archiving. On the storage, comparative tables are in `forest-dense-16/runs/20261122T143310Z/`, the original frames of remeasurement are in `forest-dense-16/runs/20261122T143310Z-reverse/matrix/`.

#### The price of the sun's shadows of the oils themselves

In a mixed landing of 1 024 firs, turning off their sun shadows reduced the average GPU time on **4,57 ms (35,7 %) from the inside** and the scoring of the sun **3,96 ms (32,4 %) in the passageway**. The full frame win by average / P95 was 4,16 / 4,22 ms (32,4 / 31,2 %) and 2,69 / 3,03 ms (21,8 / 22,3 %) respectively. Both launches used a single `bcc2dd8f0ced` bench build on the RTX 3080, Vulkan IMMEDIATE, TAAU 720p → 1440p. The second launch excluded the trunk, crown, shadow LOD, transition stripes and shadow of the imposter of added firs only from the solar VSM.

| Time, ms (medium / P95) | Inside, normally | Without the sunshine of the oils | Passage, normal | Without the sunshine of the oils |
|---|---:|---:|---:|---:|
| Full frame | 12,84 / 13,50 | 8,68 / 9,28 | 12,31 / 13,59 | 9,62 / 10,56 |
| GPU | 12,81 / 13,14 | 8,24 / 8,53 | 12,24 / 13,09 | 8,27 / 9,35 |
| Main stream time outside fence/present/limiter | 8,48 / 9,33 | 8,23 / 8,88 | 9,56 / 10,63 | 9,26 / 10,16 |
| Waiting fence | 4,06 / 4,64 | 0,08 / 0,37 | 2,43 / 3,48 | 0,03 / 0,03 |
| Present | 0,29 / 0,31 | 0,36 / 0,66 | 0,31 / 0,35 | 0,32 / 0,52 |
| `VSM-pages` | 0,035 / 0,036 | 0,037 / 0,037 | 0,048 / 0,069 | 0,049 / 0,070 |
| `VSM-visibility` | 0,36 / 0,37 | 0,18 / 0,18 | 0,30 / 0,33 | 0,19 / 0,22 |
| `VSM-rendering` | 4,77 / 4,95 | 0,11 / 0,14 | 3,82 / 4,46 | 0,31 / 0,64 |
| `GBuffer` | 3,03 / 3,19 | 3,14 / 3,25 | 2,96 / 3,38 | 3,02 / 3,44 |
| `Bough-cut` | 0,38 / 0,39 | 0,40 / 0,40 | 0,43 / 0,60 | 0,38 / 0,39 |

In control, spruces were given an average 326 339 solar pairs "meshlet-record maps" per frame (623 frame) and 233 863 on the pass (730 frames). In the second run, the spruce counter was zero at each level m0–m8 everywhere 1 856 personnel (921 from the inside out 935 on the aisle). Other geometry yields 4 006 → 4 008  5 901 → 5 926 solar pairs. On the passage of the lamp received 9 988 → 10 003 pair of firs themselves. Inside, a pair of lamps equal zero in both launches. Main view kept 4,440 → 4,440 and 3,574 → 3,577 million triangles of branches per frame with a normal wind.

In both launches, the game camera followed the hero, his azimuth held on to the 110°. According to the magazine, the hero passed 30,81 / 30,84 m for 9,000 / 9,005 s. The beginnings of the measured segments diverged to 3,38 cm, the ends to 0,49 cm. The average GPU frequency from the inside was 1 753 → 1 665 MHz  1 715 → 1 665 MHz video Memory – 9 501 MHz. The frequency of the core of the main stream by sample was 4 039 → 4 103 and 3 949 → 4 109 MHz. One pair at these frequencies limits the accuracy of small differences.  `gq quiet 1650ad54fd31` 's application took **249,32 sil 300 with**, including 55 warm-up from launch and archiving. Raw profiles on the vault — `fir-cpu-sun-cost-20261122T162054Z/raw/`.

####  L4 needles in the sun's shadow at medium distance

On RTX 3080 (Vulkan IMMEDIATE, TAAU 720p → 1440p) replacement of the average the needles reduced the average time of the full frame on **1,02 ms (7,6 %) from the inside** and **0,70 ms (5,6 %) in the passageway**. The winnings on P95 were 1,03 and 0,77 ms (7,3 and 5,6 %) — 24,4 and 25,3 % from the previous ceiling 4,22 and 3,03 ms with the complete removal of the solar shadows of the fir trees. After 55, four blocks were warmed up in one launch A/B/B/A. The average and P95 of the two blocks of each mode have equal weight.

| Time, ms (medium / P95) | Inside, normally (A) | Inside, L4 (B) | Passage, normal (A) | Passage, L4 (B) |
|---|---:|---:|---:|---:|
| Full frame | 13,40 / 14,07 | 12,37 / 13,04 | 12,57 / 13,77 | 11,86 / 13,00 |
| GPU | 13,37 / 13,55 | 12,34 / 12,52 | 12,51 / 13,40 | 11,80 / 12,55 |
| `VSM-rendering` | 5,01 / 5,15 | 3,95 / 4,04 | 3,90 / 4,53 | 3,18 / 3,50 |
| Main stream time outside fence/present/limiter | 8,57 / 9,24 | 8,47 / 9,21 | 9,45 / 10,45 | 9,45 / 10,58 |
| Fence and present together | 4,81 / 5,28 | 3,90 / 4,36 | 3,11 / 4,24 | 2,40 / 3,37 |

In the first pair, the full frame gain (average / P95) was 0,93 / 0,87 ms from the inside and 0,63 / 0,60 ms on the pass. In the reverse pair - 1,12 / 1,19 and 0,78 / 0,93 ms. The average frequency of GPU in order of blocks was 1710/1676/1650/1652 MHz from the inside and 1695/1657/1640/1655 MHz on the pass at 84–87 °C. Memory held 9501 MHz. The frequency of the core of the main stream A → B was 4,12 → 4,07 and 4,10 → 4,12 GHz. Inside the forest in A1, the full tick was 199 NPC, in the remaining segments — 215. On the pass, the time difference between the main stream modes changed the sign.

 `OWN_TREE_FIR_A_4` 's B replaces sun-selected variant L1/L2 (14 412/5 189 of needle triangles) `OWN_TREE_FIR_A_4_L4.glb` (1 180).  800/400/240 px thresholds with transition strips cover the height of the 225–914 px tree at 1080p. Before the launch in this range from the inside came to the calculation 195 from 1 024 oil. In the control, the middle group gave 29,1 % of the sun's needles fed inside and 27,9 % of the aisle.

| Solar geometry per frame thousands (of pairs / million triangles) | Inside, A → B | Passage, A → B |
|---|---:|---:|
| Neighboring needles L0 | 169,17 / 8,415 → 169,21 / 8,417 | 135,51 / 6,748 → 135,78 / 6,761 |
| Middle needles, including the L4 side of the stripe L2/L4 | 84,37 / 4,128 → 12,55 / 0,626 | 57,85 / 2,834 → 8,11 / 0,405 |
| A common long-needle L4 | 10,11 / 0,518 → 10,23 / 0,524 | 1,55 / 0,079 → 1,59 / 0,081 |
| Staff needles L4 on m7/m8 | 22,20 / 1,135 → 22,21 / 1,135 | 9,77 / 0,499 → 9,94 / 0,508 |
| Wood of all levels | 40,74 / 2,549 → 40,77 / 2,550 | 28,63 / 1,808 → 28,74 / 1,815 |

For each m0–m6 B is fed L4 from 23 slugs, solar pairs L1/L2 — 0. Spheres cut-off and team packing used the same range. When both sides of the band were reduced to L4, the 20 team drew one whole crown. At the junction of L0/L4, the 19 team kept a regular mask. At fir trees in 11,1 and 12,3 m from the hero, all four blocks chose the initial L0 range from the 781 meshlet, the wind went along the game tick. The solar triangles of all needles became smaller at 24,6 and 23,7 %. The main view gave 4,440 and 3,574–3,575 million triangles of branches.

For lamps, the code retained the standard range selection. All of their pairs per frame were 0, on the pass - 10 687 → 10 551 (10 718 → 10 679 when weighed by time). The amount was restored as `drawn` minus solar pairs. Breaking lamps by materials is not available due to incomplete unloading of meters.

 5 433 shows discrepancies between solar bands and teams, cut off by the budget of pairs and overflows — 0. The `world_time_ms` spread at the start was 0,145 game second from the inside and 0,319 on the pass. With azimuth 110°, the hero passed 30,81–30,85 m for 9,002–9,010 s. The beginnings diverged to a maximum of 2,86 cm, the ends – to 7,58 cm. The `gq` archive window took 252,392 with (`f0142e07c7f9`), with the technical start to the game - 254,438 with the 300. Raw materials, patch and script are in `fir-mid-sun-20261122T165000Z/abba/` on the storage, the reconciliation by blocks - in the neighboring `analysis/`.

#### Near-neighbor L1 needles on sunny m4–m6

On the pass of the P95 hero, the full frame shrank to **0,245 ms (2,02 %)**, about 8 % of the previous 3,03 ms. From the Forest, the P95 Effect Is Uncertain. Control A has already used L4 for medium needles.  B on solar m4, m5 and m6 near side received the L1 range from `OWN_TREE_FIR_A_4_L1.glb` (292 slug instead of QQ 781). The entire crown and strip retained the original command 19, instance, wind and weight of the mask. The average L4 used previous commands 19/20.

| Full frame interval, average / P95, MS | A1 | B1 | B2 | A2 | A, two windows equally | B, double-window |
|---|---:|---:|---:|---:|---:|---:|
| Inside | 11,203 / 11,692 | 11,401 / 11,916 | 11,643 / 12,313 | 12,013 / 12,476 | 11,608 / 12,084 | 11,522 / 12,114 |
| Passage | 10,963 / 11,967 | 10,859 / 11,847 | 11,028 / 11,879 | 11,314 / 12,248 | 11,139 / 12,107 | 10,943 / 11,863 |

 P95 (A minus B) in the forward and reverse pairs  −0,224 and +0,164 ms from the inside, +0,121 and +0,369 ms on the aisle. With equal weight of two windows, the average frame won 0,086 ms (0,74 %) and 0,196 ms (1,76 %), the average of two P95 — −0,030 ms (−0,25 %) and +0,245 ms. If you take P95 totality of intervals with weight ½ it'll work out 12,330 → 12,201 ms. from the inside and 12,176 → 11,867 prank-way. GPU- `VSM-rendering` pass accelerated in both pairs for both cameras. Its average/ P95 was 3,813 / 3,926 → 3,574 / 3,659 ms from inside and 3,109 / 3,423 → 2,844 / 3,176 ms on the route.

| Near needles, thousands of pairs served / million triangles per frame | Inside, L0 → L1 | Passage, L0 → L1 |
|---|---:|---:|
| m4 | 11,80 / 0,587 → 4,90 / 0,242 | 13,38 / 0,665 → 5,38 / 0,266 |
| m5 | 17,35 / 0,861 → 6,86 / 0,338 | 11,81 / 0,587 → 4,66 / 0,230 |
| m6 | 17,37 / 0,862 → 6,86 / 0,338 | 11,16 / 0,555 → 4,42 / 0,218 |

At each of the three levels, the package registered both whole L1 and L1 with an active mask. The share of pairs with a mask in B was 27,2 % from the inside and 34,3 % on the aisle. On m0–m3 near-survived L0on m7/m8 - full-time L4. The number of solar triangles of the entire needles fell to 12,7 and 14,1 %. Counters confirmed the supply of cortex, medium and far L4. The lamps received 0 pairs from the inside and 10 588 → 10 522 on the aisle  4,440 → 4,440 and 3,574 → 3,573 million triangles of branches. At all 6 026 intervals, independent level meters converged with packaging. Range or team errors, pair loss and overflows — 0.

RTX 3080, Vulkan IMMEDIATE, TAAU 720p → 1440p, same 1 024 ate. After 50 from warming up, the average GPU frequency on blocks was 1792,5 / 1710 / 1665 / 1642,5 MHz from inside and 1712 / 1673 / 1648 / 1650 MHz on the pass. In 64 from 68 samples, NVML indicated a thermal limitation at 83–87 °C, memory held 9501 MHz. In the first window, the full / simplified tick received 199 / 847 NPC, in the rest — 215 / 831. The time of day at the start was 0,058 and 0,131 game seconds. With 110°, the hero passed 30,81–30,85 m for 9,000–9,009 s, began to diverge maximum to 1,52 cm, ends - to 4,76 cm. Hot `28b8fa9b55d0` build took 6,382 s, measured with `e260f1ecf021` — 248,767 s, total **255,150 sil 300**. Raw materials, binary, patch and script - `fir-near-m456-20261122T180706Z/abba/` on the storage, frame-by-frame reconciliation - in the next `analysis/`.

#### Visibility of fir trees in GBuffer from inside the forest

On the frame 1 287 in `view-1` from 1 024 oils **990 they didn't give a single pixel**. They had to **3 671 029 from 4 435 028 selected needle triangles (82,77 %)**. Measurement made on RTX 3080 at TAAU 720p → 1440p, at 12:05:26 game time.

| The result for the tree | elley | Needle triangles selected |
|---|---:|---:|
| At least one pixel of any part is visible | 34 | 763 999 |
| Zero pixels, needles served | 364 | 3 671 029 |
| Zero pixels, zero needle feed | 626 | 0 |
| **Totally** | **1 024** | **4 435 028** |

After depth and alpha checks, the test bench read the owners of all 921 600 pixels to GBuffer  TAAU. For each spruce, it combined a trunk, full and compact needles, both sides of the LOD transition and an imposter over the ID instance. All 34 visible spruces gave pixels of needles, 17 also has a trunk. Of the 449 imposters submitted, none won a pixel.

The counter takes into account triangles when choosing the geometry of the main type, before rasterization. The amount of copies exactly matched the standard `tree_bough_triangles` on the same tick (`world_tick_ms=11644`). Previous 4,44 million – rounded average by personnel. The storage in `fir-view1-pixels-20261122T184646Z/` contains raw ID and depth (`capture/snapshot/`), patch and script (`capture/harness/`), table on all trees (`analysis/trees.csv`).

#### Weeding out the whole crown before feeding the needles into the main view

In a mixed forest of 1 024 fir, the B variant after the regular HiZ tested eight parts of the limiting box of crown with a margin to the wind. The crown was cut off if each part went off-screen or was covered by the current depth. A used staff selection. On a test shot from the inside, B dropped **18 from 398** checked crowns and filmed **599 509 from 4 435 028** needle triangles (13,52 %). This is 16,33 % of the ceiling of the previous image in 3 671 029 triangles. Midway through the pass, B dropped **29 from 281** crowns and shot **535 786 from 3 654 040** triangles (14,66 %). In all 47 cases, the crown was outside the frame. The overlapping depth further cut off 0 crowns.

Before the timing windows, A and B drew the same tick for each species. On 1 843 200 pixels to TAAU matched the initial and final depth, ID owner, color, normal and ORM. Both species contained pixels of trunks, full and compact needles. Over eight windows, B cut average needle supply on 604 694 triangle from inside (13,62 %) and on the 594 205 on the move (16,62 %).

| P95 full interframe interval, ms | A1 | B1 | B2 | A2 | A1 − B1 | A2 − B2 |
|---|---:|---:|---:|---:|---:|---:|
| Inside | 11,300 | 11,804 | 12,137 | 12,892 | −0,505 (−4,46 %) | +0,755 (+5,86 %) |
| Passage | 11,519 | 11,681 | 11,930 | 12,370 | −0,162 (−1,41 %) | +0,439 (+3,55 %) |

With equal weight of windows, the difference between the average P95 modes A and B was 0,125 ms (1,04 %) from the inside and 0,139 ms (1,16 %) on the go. In both scenes, the sign changed with the order of comparison. Between A1 and A2 midfrequency GPU fell off 1 847 up to 1 661 MHz from inside and with 1 820 to 1 647 MHz on the go. Sustainable winnings of the full frame measurement did not show.

One launch on RTX 3080, Vulkan IMMEDIATE, TAAU 720p → 1440p,the regular wind. In both modes, the average needle for the sun was L4, nearest to m0–m3 — L0,  m4–m6 — L1, m7/m8 was a regular L4.  VSM diagnostics have been turned off. All 6 104 full intervals passed with 215 NPC on full tick and 831 on simplified. On the pass, the hero overcame 30,81–30,84 m for 9 with 110°, the ends of the routes diverged to a maximum of 5,29 cm. The solar time spread at the start was 0,073 from the inside and 0,102 from the on-the-go. All Ryzen applications with archiving took 221,828 from 300. On the storage in `fir-crown-abba-20261122T192146Z/` are pictures and profiles (`abba/`), pixel reconciliation and paired intervals (`analysis/`).

#### Main flow time at 10 and 1 024 firs

Archive `ten-taau` and `mixed-taau` use the `916656950` build, the same TAAU and IMMEDIATE, identical cameras and 10 common positions of fir. In each eight-second window, intervals between adjacent submitted frames are taken. Main stream time outside fence/present/limiter is wall (elapsed) frame attempt time, which includes crowding periods and internal expectations, and there is no separate CPU fir timer in the profile.  FPS limiter and load waiting took 0 ms. The NPC number in the full and simplified tick is constant in both landings - 204 and 847 from the inside, 200 and 843 from two nearby oils.

| Type | Eally | Footage | Main stream time outside fence/present/limiter, ms (average / P95) | Tick | The world inside the tick | Recording of teams (`encode`) | Fence | Present |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside | 10 | 995 | 7,72 / 8,44 | 3,78 / 4,20 | 2,98 / 3,26 | 2,52 / 2,72 | 0,02 / 0,02 | 0,29 / 0,32 |
| Inside | 1 024 | 569 | 8,63 / 9,33 | 3,76 / 4,19 | 3,02 / 3,31 | 3,37 / 3,61 | 5,27 / 5,90 | 0,13 / 0,12 |
| Two near-fare | 10 | 978 | 7,86 / 8,77 | 3,70 / 4,20 | 2,92 / 3,28 | 2,50 / 2,73 | 0,02 / 0,02 | 0,29 / 0,33 |
| Two near-fare | 1 024 | 939 | 8,37 / 9,06 | 3,71 / 4,10 | 2,94 / 3,16 | 3,04 / 3,24 | 0,02 / 0,02 | 0,11 / 0,13 |

In landing with additional 1 014 firs, the average main flow time outside fence/present/limiter grew on 0,91 ms from the inside and on 0,51 ms in rarefied form, P95 - on 0,89 and 0,28 ms. The main difference was in the recording of commands (+0,85 and +0,53 ms on average). The nested `encode_main` timer covers including the selection of LOD firs for the main view and shadows, as well as the recalculation of cluster boundaries taking into account the wind. The average tick changed to −0,022 and +0,003 ms. Raw materials - `tree-budget-sparse-cost/budget-8ms-20261122/{ten-taau,mixed-taau}/trees/repeat-1/frameprofile.csv` on storage.

### Spatial weeding of upper crown branches

23 november 2026. In the experimental assembly, the upper branch of the compact crown underwent one check of the box in its main form. The box covered the descendants, both sides of the LOD transition and the maximum displacement from the wind. The whole branch was passed outside the frame.

In two saved 1280×720 frames, the upper branches filmed the 391 016 triangles from inside the forest and the 283 339 on the hero's pass. The division to the first level of descendants increased the number of checks by about ten times. Testing to 2×2 of the Texels on the early and final depth pyramids did not prove the overlap of these groups. For a full crown, the proximity group in space reduced the number of checks of individual meslets on the 9–14 %. In both shots, the teams got the same triangles.

On Metal in 45, frame pairs in 1280×720, including hero movement and camera turn, matched the early and final depth, owner ID, color, normal and ORM to the top TAAU. On the same ticks, the feed decreased on the median on the 374 658 triangles from the inside 489 176 at turn and 274 349 at pass. HiZ- Metal history included in the verification assembly.

**Time for time Ryzen.** RTX 3080, Vulkan, 1280×720 s TAAU up to 2560×1440. Each series of A–B–B–A was run in the same process, with windows of 8 seconds inside and 9 seconds on the pass. P95 counted on two windows of each option. For the amount used time two passes in one frame.

| Landing and view | P95 full shot, ms., A → B | P95 `Bough-cut`, ms | P95 GBuffer, ms | P95 `Bough-cut` + GBuffer, ms |
|---|---:|---:|---:|---:|
| 1 024 eating, from the inside | 13,648 → 13,768 | 0,399 → 0,433 | 2,897 → 2,777 | 3,297 → 3,208 |
| 1 024 eating, passage | 13,457 → 13,437 | 0,591 → 0,656 | 3,201 → 3,174 | 3,577 → 3,591 |
| 10 oil, from the inside | 8,583 → 8,387 | 0,329 → 0,322 | 1,200 → 1,222 | 1,528 → 1,545 |
| 10 oil, passage | 9,289 → 9,076 | 0,347 → 0,353 | 0,956 → 0,981 | 1,284 → 1,293 |

In a dense forest, the full-frame P95 changed sign in both species. On the landing of ten firs, the P95 full frame on the aisle decreased in both pairs, and the P95 of the two GPU passes together rose in both pairs. In the same windows, GPU frequency, tick time and command recordings changed. Sustained full-frame win from dropouts not confirmed. Implementation remains in the experimental branch.

In a tight landing recorded 5 470 intervals. The poster process ended with a Vulkan error when freeing up resources after the `[bench] done`. All eight windows and GPU timers were preserved and checked. After the life of the pipeline bench, the rarefied series ended with 8 352 intervals. Raw data on storage in `fir-root-abba-20261123T090744Z/timing/` and `fir-sparse-abba-20261123T091453Z/timing/`.

## Log

### 2026-12-31 · Offline Forest59 wood and small-scene memory (#3054)

The goal was to keep the appearance and frame time of `f1a507ab7` while
removing the memory increase over `ed6ba2e04` at 1,024 and 4,096 trees.
The [converter](../scripts/bench/forest59/README.md#crown-sectors) produced
one rigged CLOD and 175 sector CLODs, 2,525,052 bytes in total. The
6,422 / 2,134 / 612 / 234 triangle cuts and 128 triangles per distant
stem are unchanged. The loader rejected a substituted sector.

Changing pose growth alone saved 36 MiB in a fixed 1,024-tree replay.
The peak visibility request reached 13.1 MiB. Pairing queues and packing
Hi-Z candidates saves 24 bytes per slot, or 95.9 MiB at 4,190,208 slots.
That is a buffer size difference. The measured device peaks also reflect
allocation granularity and buffers retained across frames. Before the
last pose change a 128 MiB step still occurred in repeated runs.

RTX 3080, Vulkan 1440p, daylight, TAA off. Three interleaved runs per
build and condition in one exclusive session, 32,508 measured frames.
VRAM is the median peak increase above the pre-launch device usage.
P95 uses frame intervals pooled across the three runs.

| Trees | Wind | Flight FPS before / after | Flight P95 ms | Cut P95 ms | Peak MiB pre-wood / before / after |
|---:|:---:|---:|---:|---:|---:|
| 1,024 | Off | 87.4 / 87.0 | 23.84 / 23.90 | 15.80 / 14.55 | 1881 / 2009 / 1834 |
| 1,024 | On | 82.8 / 83.2 | 24.39 / 24.29 | 17.09 / 15.32 | 1881 / 2009 / 1769 |
| 4,096 | Off | 85.1 / 84.8 | 24.16 / 24.02 | 16.43 / 15.64 | 1962 / 2009 / 1770 |
| 4,096 | On | 81.7 / 80.8 | 25.10 / 24.37 | 17.34 / 16.60 | 1962 / 2009 / 1830 |
| 16,384 | Off | 81.2 / 80.6 | 24.83 / 25.19 | 14.67 / 19.03 | 2645 / 2011 / 1899 |
| 16,384 | On | 78.2 / 78.5 | 25.72 / 24.62 | 19.60 / 15.38 | 2637 / 2042 / 1959 |

The calm 16,384-tree cut regression appeared in all three initial pairs.
In a separate exclusive series of six counterbalanced pairs, pooled
cut P95 was 17.40 / 16.87 ms and four pairs favored the new build.
Keep the two results separate. The direction is not stable.

With a matched sector schedule, at most 0.0803% of pixels in 156 pairs
differed by more than 8/255 in any RGB channel. The largest change was
on a windy camera cut at 1,024 trees. Diagnostics reported no overflows
or dropped voxel work. A separate windy TAA run completed. The shared
queue layout also affects other VisBuffer materials. Check those paths
before rollout. The density sweep at fixed area remains separate.

### 2026-12-31 · Wood hierarchy and sector handoff in Forest59 (#3054)

The SW admission study found only terminal LOD0 wood in the opaque
software queue. Keep the stable shadow build `ed6ba2e04` as the direct
control. The independent SW shader experiment `dda10082d` had worse
cut P95 and is excluded here. The goal is lower frame time and P95 on
both tracks while retaining close detail and bounding memory growth.

[Geometry and handoff](../scripts/bench/forest59/README.md#crown-sectors)
use 6,422 / 2,134 / 612 / 234 wood triangles per individual and 128 per
tree in the far sector. BVH and reference CPU cuts agreed at 350 distances
from 1 to 350 m. At 300 m with 16,384 windy trees the active paged instance
count dropped from 19,184 to 5,600. Each of the 2,800 sectors keeps one
wood mesh and one voxel crown. Root pages rose from 260 to 440.

Compare Z2 (`9a62a31fc`), the direct control and this probe on an RTX 3080
at 1440p with 1,024 / 4,096 / 16,384 adaptive spruces at fixed density,
wind off and on, 57° sun and no TAA or GI. Three interleaved repetitions
per case gave 32,508 frames. Median flight FPS gains were 25.0% over Z2
and 25.5% over the direct control. With wind at 16,384 trees, flight
improved from 44.4 to 78.3 FPS and frame interval P95 from 29.87 to
25.72 ms. Cut P95 fell from 27.00 to 18.01 ms. At 300 m the main SW pass
fell from 4.086 to 0.176 ms and GPU time from 13.89 to 5.09 ms.
Peak board usage above idle changed by +128 / +47 / −602 MiB with wind
and +128 / +47 / −595 MiB in calm. The small scenes need an allocation
trace before attributing the increase to a specific buffer.

Across 156 paired images with matched sector schedules, at most 0.205%
of pixels changed by more than 8/255 in any RGB channel. The worst frame
was a camera cut with a delayed sector. This is a fixed-asset research
probe. Before game integration, bake the geometry offline, check cuts
under live budgets and test density independently of area.

### 2026-12-31 · Select crown geometry for distant sun shadows (#2861)

Starting at Z2 (`9a62a31fc`), reuse the existing crown hierarchy and
[choose the solar level](../scripts/bench/forest59/README.md#crown-sectors)
independently of the visible tree. The goal is less VSM work without
closing nearby gaps, increasing P95 or allocating another instance buffer.
An initial tier in the cache key made flight 15.19% slower by median FPS.
In calm at 10° with 4,096 trees, static page draws rose from 3,517 to
8,611. Choosing the tier on normal refresh and keeping both finest
mips at one texel brought the count back to 3,520.

Forest59 at 1440p on RTX 3080, three interleaved runs per build,
1,024 / 4,096 / 16,384 spruces, calm and wind, 57° and 10° sun.
Against Z2, total static voxel pairs in flight fell 6.62%. Median
per-case changes were −0.132 ms for VSM, −0.323 ms for frame P95,
+0.57% for FPS and 0 MiB for peak board memory above idle. Against
the earlier W, flight FPS rose 1.13% and cut P95 fell 1.404 ms.
These small timing differences include run-to-run variation.

Keep this as a research candidate. At 16,384 trees with daytime wind,
flight went from 44.2 to 43.6 FPS. At 4,096 with daytime wind, cut
P95 rose 1.189 ms. Of 312 matched images the largest fraction of pixels
changing by more than 8/255 in any RGB channel was 0.952% on cut 80.
Check shadow gaps under the lowest branches at 15 and 30 m before
promotion. Next isolate the third and fourth sun levels and compare
against both Z2 and this cut without invalidating pages on camera motion.

### 2026-12-30 · Limit the cost of the two protected frames (#3105)

The 256-page near budget left 111 of 367 near pages for a second
pass on a cut into 4,096 spruces. Z2 admitted all 367. The [sector
policy](../scripts/bench/forest59/README.md#crown-sectors) keeps the
two urgent frames, refills the free list faster when slots run short
and keeps a compact BVH list for up to 640 pages per instance. Raising
admission alone made static work spike under long shadows. Below
30 degrees the original admission and release rates apply.

On a 1440p RTX 3080 in Forest59, three interleaved runs per condition
gave the following P95 frame intervals in ms on the five-cut track.
The last two columns include four simultaneous crown edits at a sector
exchange, once in flight and once on the third frame of the close view.

| Spruces | Wind | Q 57° | W 57° | Z2 57° | W 10° | Z2 10° |
|---:|:---:|---:|---:|---:|---:|---:|
| 1,024 | off | 24.75 | 19.92 | 22.54 | 36.76 | 43.58 |
| 1,024 | on | 24.51 | 25.23 | 19.66 | 51.84 | 42.00 |
| 4,096 | off | 25.64 | 28.66 | 24.34 | 46.28 | 45.81 |
| 4,096 | on | 26.92 | 25.21 | 21.38 | 51.49 | 43.83 |
| 16,384 | off | 32.39 | 23.68 | 23.60 | 41.14 | 40.38 |
| 16,384 | on | 34.84 | 32.62 | 24.65 | 38.31 | 41.74 |

In daylight with wind the new policy beat W in all six paired repeats
per size across Z and Z2, which take the same path at 57 degrees.
Without wind the 4,096-spruce improvement held in four of six repeats.
At 10 degrees the 16,384-spruce wind case regressed in all three Z2
pairs. Peak board memory above idle changed by at most 8 MiB.

Across 27 matched samples per condition the largest W to Z2 difference
above 8/255 in any RGB channel covered 0.117% of pixels in daylight
and 0.0025% under the low sun. Both still differed from a full redraw
on up to 5.79% of pixels at 5 m in daylight with wind. Keep this as
a Forest59 candidate. Check repeated cuts with matched streaming
timing, the transition around 30 degrees and close wind shadows before
extending sector use to game content.

### 2026-12-30 · Protect the first two shadow frames after a cut (#3105)

Replaying Q's sector creation and release counts isolated the effect of
the handoff from the loader's time budget. On the second frame after a
cut into 16,384 spruces, U differed from a full redraw by over 8/255 in
at least one channel on 4.53% of pixels. W restores urgent crown updates
on an explicit camera cut and the next frame. That sample now has zero
pixels above the threshold at all three forest sizes. A guard based on
TAA continuity also disabled reuse in fast flight, so W uses the camera
cut counter. Callers must signal cuts.

On the matched 16,384-spruce flight, changed sun pages per frame went
from 32.88 in Q to 29.85 in W. On cuts they went from 27.07 to 22.27.
The previous U timing table below predates this correction. The two
guarded frames do not guarantee identical lighting later in the shot.
Check lower sun angles and mixed edits before enabling sector proxies
outside Forest59.

### 2026-12-30 · Reuse sun shadows during crown sector handoffs (#3105)

The CPU already marked the sector bounds for gradual refresh. A second
invalidation from the dense GPU crown list made the same pages urgent
when individual jobs appeared or left. [Crown sectors](../scripts/bench/forest59/README.md#crown-sectors)
now keep valid pages until their turn. The membership flag travels with
the history entry. No extra storage for distant trees is needed.

Forest59, RTX 3080, Vulkan 1440p, three interleaved runs per case in an
exclusive session. The table shows median flight FPS, pooled P95 frame
intervals in ms and median sampled peak MiB above the idle board.
A predates the compact BVH lists, Q retains them and U adds the guarded
handoff. All use the same 40 cm sectors and full wind detail.

| Spruces | Wind FPS A / Q / U | Calm FPS Q / U | Wind flight P95 Q / U | Wind cuts P95 Q / U | MiB Q / U |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1,024 | 53.72 / 70.54 / 71.95 | 75.80 / 79.46 | 26.59 / 28.26 | 22.50 / 20.09 | 1881 / 1881 |
| 4,096 | 48.26 / 62.32 / 63.61 | 67.05 / 69.24 | 27.55 / 27.40 | 26.98 / 23.73 | 1962 / 1962 |
| 16,384 | 33.91 / 43.15 / 44.35 | 46.52 / 47.44 | 31.48 / 29.92 | 33.86 / 30.93 | 2637 / 2637 |

Wind flight VSM time fell from 6.55 / 7.01 / 8.04 to 6.37 / 6.74 / 7.84 ms.
Flight FPS improved in all nine wind and nine calm pairs. The small
forest's wind P95 still needs investigation. The 5 m view of 16,384
spruces varied from −6.9% to +4.7% in paired FPS. Keep the gain on cuts
while checking low sun and simultaneous caster edits before release.


### 2026-12-30 · Dense sun page lists in Forest59 (#2861)

A moving camera needs new shadow pages even with wind disabled. In the
16,384-tree flight with [shadow wind LOD C](../scripts/bench/forest59/README.md#wind-lod-study)
and the larger list, 350.90 of 488.25 active sun pages per frame were
reused. Of 130.11 static draws, 97.98 had no matching current cache entry.
There were no sun epoch changes. Of the 32.13 redraws of existing entries,
13.12 carried the mandatory dirty bit. This includes caster changes and
retries. On frames that created or released sector data the mean was
17.65 mandatory redraws versus 1.06 on other frames. This association
does not isolate sector changes from camera motion.

Above 128 intersecting pages per instance, BVH traversal used to lose
the sun row mask and cluster evaluation lost the compact page slice.
Both could scan the entire list repeatedly. Raising the local limit to
384 costs 1 KiB of extra workgroup memory. The shared global allocation,
cache rules, resolution, range and overflow fallback are unchanged.
The pass timer covers the whole dirty traversal. There is no separate
counter for how often a node takes the fallback.

Forest59 package F on RTX 3080, Vulkan, 2560×1440, fixed sun, no TAA.
Three interleaved runs per mode in one exclusive session. Median flight
FPS, mean VSM times, P95 of frame intervals and median peak board memory
above the pre-run baseline. A uses the original wind, C changes shadow
cadence only, Q adds the larger list to A and T adds it to C.

| Spruces | FPS A / C / Q / T | VSM ms A → T | Frame P95 ms A → T | Extra peak MiB A / T |
|---:|---:|---:|---:|---:|
| 1024 | 53.73 / 54.09 / 71.27 / 71.38 | 11.02 → 6.49 | 47.67 → 26.92 | 1882 / 1882 |
| 4096 | 47.71 / 48.89 / 62.34 / 61.28 | 11.84 → 7.18 | 48.85 → 29.10 | 1963 / 1963 |
| 16384 | 33.83 / 33.42 / 43.72 / 44.07 | 14.77 → 8.05 | 60.09 → 30.18 | 2638 / 2638 |

At 16,384 the dirty pass fell from 8.32 to 1.61 ms. The dynamic overlay
stayed near 0.67 ms. Even with wind off at 1024, flight FPS rose from
58.58 to 76.79. At rest there was no consistent gain. At 15 m, results
changed sign between series. Keep the larger list with the existing wind
by default. C remains a bench option.

A separate trial aligned update phases and deferred recent wind-only
refreshes. At 16,384 it reduced draws from 130.11 to 126.80 per frame,
but raised frame P95 from 30.53 to 31.85 ms. Both P95 and P99 increased
at all sizes. The extra age buffer and scheduling logic were discarded.
Separate TAA captures compared a calm-to-gust-to-calm cycle and a flight.
On full frames sampled every 66 ms, less than 0.0028% of pixels exceeded
8/255 in any RGB channel at a fixed camera (A vs T). In flight at 16,384
the mean was 0.0114% and the peak was 0.210% near the forest edge.
This sampling cannot exclude single-frame artifacts.
Local measurements and capture details are in
`.bench-out/grove/spruce/vsm51/report.md`.

### 2026-12-30 · Tree and shadow wind detail (#3056, #2861)

Forest59, package F, RTX 3080 at 2560×1440, adaptive 40 cm sectors,
constant density. Median flight FPS from three runs per mode.

| Spruces | Original | Tree LOD | Sun LOD | Both | Calm |
|---:|---:|---:|---:|---:|---:|
| 1024 | 71.37 | 71.92 | 72.25 | 71.39 | 76.46 |
| 4096 | 63.87 | 64.08 | 64.56 | 63.25 | 71.19 |
| 16384 | 33.65 | 33.95 | 34.01 | 33.86 | 36.67 |

Use the replacement 16,384 block. Core clocks fell mid-comparison in
the original block. The repeated block held 1335–1365 MHz under load.
The two smaller sizes have a slower third round for all modes. Compare
within a size. Median incremental VRAM stayed within 1 MiB across modes.
The sun-only variant gained 1.0–1.2% by median FPS. Its mean VSM time at
16,384 decreased from 15.03 to 14.68 ms. These differences are small
relative to run variability. Keep the original algorithm as default.

Separate TAA captures compared a calm-to-gust cycle and the flight.
At 16,384 trees the combined option changed 9.45% of the 30 m crop
against control on average, with a threshold of 8/255 in any RGB channel.
The sun option changed 0.0045%. Temporal sampling cannot rule out
single-frame defects. One sector still shares a single tilt and the
HLOD restoration backlog survives abrupt cuts. See the [mode definitions](../scripts/bench/forest59/README.md#wind-lod-study).
Local results are in `.bench-out/grove/spruce/wind49/report.md`.

2026-12-25 — Added two alternative crown forms per spruce age, applied
after placement. See the [repeatability and game measurements](forest-architecture.md#разнообразие-еловых-крон-у-nw_farm2-25122026).

2026-12-25 — Added three spruce age profiles and local shrubs in clusters
around the existing trees. Removing `understory` reproduces the sparse layout.
All 15 GLBs passed validation. The two exports matched byte for byte.

2026-12-25 — Replaced legacy stems in the pilot overlay and reserved two
light windows. See the [paired results and limitations](forest-architecture.md#замена-исходного-леса-у-nw_farm2-25122026).

2026-12-25 — Added the optional mixed grove layout at NW_FARM2. The original
four-tree export remains the model reference. The mixed route compares the
same cameras with the overlay disabled and enabled.

26 november 2026. [ LOD Prototype on Contribution](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md#prototype) gave 2,515 ms P50 from the inside in the first pair. The winners’ count exceeded the GPU budget, the series was stopped before the clips.

- **2026-11-26.**  coverage LOD diagnostics are completed with full crown-fix: after the capture correction, one game on the ready binary (49,0 with 180, wall 45,9 with 80, code 0), 146/146 retention frames and 161/161 pass, 0 passes, all 307 triangle sums matched with the standard counter (median retention 13 117 425,5 vs. archival 13 117 098). Share of serve on crowns with zero wins **90,88 % inside / 90,48 % on the pass**; front layer 6/7 crowns (1,75/2,87 % feed) carries 99,62/99,74 % pixels. Increases are rare (max. 4 behind-the-screen on 16 px), there are no direct jumps 0→≥256 px, on the 4 pass jump 0→≥16 px; long zero series to 140/148 frames end with one pixel. Measure score: ~2,3–4,2 ms from inside and ~1,7–3,1 ms on pass, floor ~10 ms - the accepted limit is not revised. The prototype and its budget are waiting for the user’s decision. [Note and tables](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md#next-postnext-26-november-2026-continue-full-windows-crown-fix).
- **2026-11-26.**  coverage LOD Diagnostics at the accepted crown-fix booth: one game via gq, budget complied (Assembly 356,5 with ≤420, play 28,1 with ≤180, stage 384,5 with 600). The capture saved the 2 full frame and ended on its own sample test: the share of crowns with zero wins **90,96 / 91,22 %** filing (above census 82,77 %), front layer 5–6 crown carries 99,4–99,6 % of pixels, the sum of triangles coincided with the standard counter. Full window, passageway and temporary stability not removed; replay. Capture editing and replay awaiting user decision. [Note and tables](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md#diagnosis-of-crown-fix-26-november).
- **2026-11-26.** At the suggestion of the user, the measure "LOD of the main type by the contribution of the crown" was investigated: a decrease in the cut of the crown with a low contribution to the frame. Offline assessment on the census archive passes gate ≥0,5 ms (0,64–1,01 ms at one level of decrease, to 1,75 at two); 82,77 % the supply of needles is accounted for by crowns without winning pixels, 6 crowns carry 99,59 % of pixels. This is not a revision of the accepted limit: shadows and GI are not touched, the ~10 ms gender is preserved. Prototype not open; diagnostic application (1 game, ~3 min) and prototype budget await user decision. [Note](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md).
- **2026-11-26.** The end of the optimization program: the user has accepted the limit. The hybrid cluster path of trees failed the game gate Gate (+24,2 ms #1828 closed), offline editing circle 0,0–0,23 ms; recertification of options (#1831) and designs C/K/F/E (#1832) shut down all gates; long-term program of full visibility buffer (#1833) model gives floor ~10,4 / ~12,1 opportunistic 8 - Stop to prototypes. The current limiter on the accepted test bench crown-fix — GPU (`GBuffer` needles 6,175 ms at 13,1 million card triangles, VSM 2,882, GI 2,279);  1 control median CPU 11,726 ms above GPU 11,248 due to spikes in /TLAS/bindless (publication no publications 7,289). [Disassembly of the limiter](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#current-limiter-2026-11-26).
- **2026-11-25.** The project "Forest in 8 ms" is closed by the user's decision: the target 8 ms on the median is left to distant and external forms limit inside the dense forest is recorded by the measured state of the batch 1 (~11 ms P50 from the inside, ~10,3 pass, ~13,7 low sun). Included in party 1 (#1801), diagnostics B1 (#1800), CPU-Audit (#1805), granularity recertifier (#1807) and early crown depth design (#1808). Nod prototype B1 stopped at the price (+1,64 ms from)inside, draft #1803 closed;  2 dropout and early depth prototype not run - net gain below 0,5 ms. [Note 8 ms](../reports/engine/2026-11-16-modern-trees/tree-8ms.md).
- **2026-11-24.** On `m7–m8` sun pages, suitable firs with a hierarchy take the whole L4. [Shadow reconciliation and measurement](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#l4-sun-paged-m7m8-2026-11-24).
- **2026-11-25.** The records of the `m5–m6` solar atlas for fog appeared L4 firs and protection of pages marked by the GBuffer. [Colour and price checks](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#l4-fog-paper-m5m6).
- **2026-11-18.** Plan is initiated by the decision of the user. Before it, the day made: price test, crowns out of the bars, wind attenuation, levels of detail; the total measurement of steps in [`tree-optimization.md`](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#the-total-measurement-of-1-steps-and-3) and [`tree-lod.md`](../reports/engine/2026-11-16-modern-trees/tree-lod.md).
- **2026-11-18.** Step 2. The engine takes four rough levels. The collector adds a 1/32 level below the 50 pixels 5 639 → 1 408 triangles in spruce A.  Ryzen 's one shot [clip junction-board](../reports/engine/2026-11-16-modern-trees/tree-lod.md#clip-of-the-2-step).
- **2026-11-18.** Step scouting 3. With 100 and 300 m, 744 and 439 firs that have passed HiZ have no pixels GBuffer. It is proposed to first choose the mip on the boundaries of the box and read only crossed teksels. [Measurement, causes and calculation of options](../reports/engine/2026-11-16-modern-trees/tree-hidden.md).
- **2026-11-18.** Step 2b. The last step of your meds could be an imposter. For spruce A cards are baked from L4, the entrance to 49 px. Shadows and rays are used L4. With 300 m median frame – 5,52 → 4,13 million triangles across all aisles Vulkan. [Disassembly, baking and test bench](../reports/engine/2026-11-16-modern-trees/tree-impostor.md).
- **2026-11-18.** Step 4. `fir_set.py --levels` builds levels on openness and crown coverage; `--random-levels` it leaves random levels available for comparison. On 100 pixels, numerical tolerances are met with 2 257 triangles.  400, 200 and 50 pixels are exceeded, selection is completed after one round. The application for preparation of the flight is removed from the queue before the launch of the game. [Table](../reports/content/2026-11-trees/fir/README.md#levels-of-detail).
- **2026-11-18.** Correction of the CI step 4. Accelerated counting and rasterization, adjustment of size is checked by the exact lumen. For the 50 pixel threshold, selection takes into account the final pixels and the center of the group. On the original DDS, tolerances are also made on 400 and 50 pixels. On 200 pixels remained deviation 1,05 pp in lumen and −0,65 % in tone.
- **2026-11-18.** The host took the approximation on 200 pixels. The lumen deviation has decreased with 1,41 up to 1,05 j.c. when the number of triangles is reduced 11 262 up to 5 645. Tone deviation −0,65 %. Selection complete. [Numbers and solution](../reports/content/2026-11-trees/fir/README.md#levels-of-detail).
- **2026-11-18.**  `fir-probe-4` reassembly stopped at task limit after 16 recording from 20 levels. The flight hasn't started yet. [Estimated shift staff](../reports/content/2026-11-trees/fir/README.md#levels-of-detail).
- **2026-11-18.** Four levels of the fifth spruce have been completed on Ryzen. SHA-256 the other 16 levels are the same.  glTF and `tree_check.py` validated all 20 levels. Shooting delayed to task limit. [Ready recruitment and shift staff](../reports/content/2026-11-trees/fir/README.md#levels-of-detail).
- **2026-11-18.** Flight of new levels removed the host (Codex stopped twice before the game launch), gluing "random | new" sent to the user. The change in the level at the threshold of 400 pixels is noticeable in both random and new levels: the user chose a smooth reduction of spruce instead of changing the grid as a whole - the next task of the plan is to.
- **2026-11-19.** Smooth reduction exploration. After a click at 400 pixels was seen on the flyby, shortened lists of fir A cards were compared with meaningful levels and the range selection was projected to be. [ GLB calculation and project](../reports/engine/2026-11-16-modern-trees/tree-smooth-lod.md).
- **2026-11-19.** Step scouting 4b.  235 paws spruce A and budgets of three pairs of thresholds are calculated. A two-card cross passes numerical tolerance to 4 px on its paw and to 2 px when transferred to the paw of the same type. For the next test, it is proposed to simplify the clusters inside the paws, preserving the axes of the branches. [Calculation, sheets and project](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md).
- **2026-11-19.** After the clip of the near transition, the user clarified the step 4b: cards must go along the entire crown and along a smooth curve to the imposter.  200 px presenter saw darkening and loss of light layers. The project introduced a cut in the hierarchy of mergers and a separate check of tone, normality and openness. In calculation for spruce A maximum per height step in 1 % — 3,96 % of the original needles together with the joint. [Curve and limitations](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#cut-curve-from-800-to-30-px).
- **2026-11-19.** Step 2b: the user took the form of an imposter fir ("I accept both") on the clip of the flyover 30–400 m and a couple "L4 | imposter on" the doorstep 49 px. Spruce isn’t yet included in the working content, so `impostor_bake.py` is launched to type it along with the transfer to the world.
- **2026-11-19.**  1 step: Sun and lamps use a separate tree level, VSM selects the slugs of the selected GLB on the page. Demand inside the forest from 1 024 oils decreased from 673 309 to 113 108 pairs. Shooting stopped before the first frame while waiting for textures, the script is prepared for a separate launch. [Discussion and all five kinds](../reports/engine/2026-11-16-modern-trees/tree-shadow-level.md).
- **2026-11-19.** For one agreed replay, four pairs of "full GLB shadow | separate level" were shot under spruce, on the edge with 30 and 100 m and at night by the campfire. [Ways and brightness differences](../reports/engine/2026-11-16-modern-trees/tree-shadow-level.md#coupled-footage).
- **2026-11-19.** After the review, the shadow holds GLB images from 800 px at 1080p. The counter passed five types, maximum 205 401 pair. Four new pairs recorded wind and playing time. Under the spruce, the depth and ID geometry matched in all pixels. [Staffing, monitoring and differences](../reports/engine/2026-11-16-modern-trees/tree-shadow-level.md#coupled-footage).
- **2026-11-19.**  1 step independent review adds hysteresis at near border. The transition to a rough shadow occurs below 800 px, the return to GLB images - from the 880 px. Growth of the cluster total record from 32 to 48 bytes is accounted for as [debt #1598](https://github.com/kaifaty/GothicAI/issues/1598).
- **2026-11-19.** Total step measurement 1 and 2b. Both measures reduced GPU frame on 1,86–5,07 ms across five types. Its shadow level kept the pair limit and saved up to 4,50 ms in `VSM-rendering`. With 300 m, the imposter removed 0,69 million triangles, and the forest with both measures added +2,10 ms to the control. Inside, +13,62 ms. [Tables and comparisons with fencing](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#total-batch-measurement-2026-11-19).
- **2026-11-19.** Step 3. The exact HiZ sample and the box of material of the selected level left 666 / 390 firs without pixels with 100 / 300 m instead of 744 / 439 in exploration. On seven test frames, the filmed clusters won 0 pixels. [Numbers and raw data](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3a-whats-built).
- **2026-11-19.** Step 3b. Winners' history determines early set. The remaining spruce clusters are checked by fresh `R32F` pyramid with 128×64 base at 2560×1440 and sampled to 8×8, then color `GBuffer` draws past clusters in the same order. [Device and inspection](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#step-3b-whats-built).
- **2026-11-19.** Re-acceptance 3b with a reference `pMain` break-in 3.  248 pairs matched depth bits and ID owners. Metal maintains the invariant position of the vertex when compiling. [Acceptance](../reports/engine/2026-11-16-modern-trees/tree-hidden.md#acceptance-3b).
- **2026-11-19.** Step 4b. tasks 1–2.  7 175 cards built 1 673 local mergers, thresholds checked for delayed types.  400, 200 and 100 px cut price the tolerance passed was 3,00×, 8,00× and 19,81× L1–L3. On 70 and 50 px, the cut exceeded the lumen tolerance. GLB L0–L4 matched up with the former. [Tables, data and sheets](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#merger-sample).
- **2026-11-19.** Step 4b, test the threshold of the eye. Weakened incisions k=4, 8 and 16 are assembled in four GLB steps with full wood and baked needles. One continuous clip on Ryzen runs from full smack to imposter and back, next to CSV with shift footage. For 12 cuts, price and ranges in 24 types are calculated. [Clip and table](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#eye-threshold-test).
- **2026-11-19.** Step 4b. kit ×4. All 3 370 cards in one pair DDS 2 048². On 0–3 mips, alpha compensation keeps the average tiles coverage within 0,34 pp from the projections of children after the DXT5. In the set, there is a progressive spruce and control with a common L0–L4 and an imposter. [Measurements, price and paths](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#set-4).
- **2026-11-19.** Step 4b. task 3. After selecting the tolerance ×4 engine received a binary local slice, CPU-standard, compact feed and frame counters. Added scenario of departure and return over a pair of oils. Flag awaits acceptance by the user. [Data format, passageways and test bench](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#local-slice-in-the-engine).
- **2026-11-20.** Step 4b. task 4. In the local slice band, the engine feeds both versions of needles and shares the counts with a common mask. Metal  Vulkan passed the cut and coverage check. The flight on Ryzen recorded 4 824 frames and counters, the flag is waiting for the user to accept the. [Clip and mid-band](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#dissolution-in-the-lane).
- **2026-11-20.** Step 4b. task 5. In the 56–46 px band, a shared mask translates all of the 3D spruce into an imposter and back. Metal  Vulkan passed the weights and coverage check. One flyby of Ryzen recorded 4 824 frames and counters. The default flag is off. [Joining an imposter](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#imposter-joint-dissolution).
- **2026-11-20.** Total 3 step measurement on Ryzen, three launches. Together 3and 3b saves money 0,57–4,91 five-species. With both measures, the forest stands +11,39 ms from the inside, +3,97 ms from 100 m and +2,22 ms from 300 ms. [Pass times and counters](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#total-step-measurement-3-2026-11-20).
- **2026-11-20.** Shadow price exploration. According to the archive of the 3 step, the drawing from the inside and on the hero’s pass is loaded with solar vapors, primarily small meeps. Testing of the near boundary of GLB shadow with geometry meters. [Analysis and procedure](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md).
- **2026-11-20.** The user watched the `run-dissolve` span and took the form of a progressive ×4 ("scheme already very, very good, I didn't notice transitions"). The joint with the imposter was not evaluated. `JIVAT_TREE_BOUGH_LOD` remains off by default until the general price measurement. [Passage and reception](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#dissolution-in-the-lane).
- **2026-11-20.** Three intermediate runs with 3 step off found price rise in several segments. The biggest leap inside the forest was #1637, +1,862 smack GPU with +1,505 ms `GBuffer`. [The rise in price after 19 November](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#how-to-get-more-expensive-after-19-november).
- **2026-11-20.** Step 4b. The byte check confirmed that #1637 kept the staff shaders. The joint #1649 removed from the general path to options for hierarchical disturbances. In two runs Ryzen `GBuffer` from the inside fell in price on 1,422 ms. A frame with 30, 100 and 300 m added 0,749, 0,372 and 0,259 ms, so the total tolerance is not passed. [Analysis and five types](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#the-price-of-the-circuit-off).
- **2026-11-20.** Step 4b. Four Ryzen runs on one set of 1 024 oils gave an increase in GPU frame from 4,940 to 16,103 ms in five types.  `GBuffer` tag adds 3,071–15,111 ms. Overflows VSM — 0. [Five species, counters and geometry breakdown](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#price-of-the-circuit-in-the-forest).
- **2026-11-20.** Amendment to the total measurement of the 3 step and search for an increase in price. In two applications #1652 second launch slower than the first 0,26–0,83 sq.m. in five types. Therefore, the increase outside the first pair #1652 afterward. Crane slice #1637 no increase in price: the executable bytes of staff shaders are the same. The price of the standard path added #1649eh #1652 put it away. Winning 3b Confirmed from the inside and on the aisle, not from the outside. [Launch order in the application](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#launch-order-in-the-application).
- **2026-11-20.** Step 4b. Gathered tolerances ×8 and ×16 with the preservation of the coating on the mips. Inside the forest, the calculation gives 19,418 millions of triangles of needles for ×4, 12,831–13,582 million for x8 and 5,998–9,689 million ×16. One flyby of Ryzen recorded three firs and their departure to imposter and return. [Tables, clip and footage of shifts](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#tolerances-8-and-16).
- **2026-11-20.** Step 4b. Merge moments spruce A spaced in height on the screen. Parents of cards are on a hash ID logarithmically 800–50 pxThe densest octave holds 25 % tier instead 84 %. Shift share per 1 % of height fell from 1,541 % to 0,384 % in the 1,22 band and to 0,310 % in the band 1,5. The legs of the loader are merged mainly behind the imposter, so the cut is cheaper ×4 to 300 px and more expensive below 150 px. With 300 m, the forecast of needles in the forest is 1,75 times greater. One flyby of Ryzen took ×4 and both new sets. [Law, tables and clip](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#spread-mergers).
- **2026-11-20.** Step 4b. The leap of spruce with hierarchy on 400 px gave a change in the shadow model L3 → L4: with full shadows, the spike in difference goes away in five transitions out of six.  GLB changes of wood and shadow models now dissolve in bands around rapids, shadow divides cells across the light.  SPIR-V standard modules are the former. On the new span, the `fir_bough_pops.py` measure does not find jumps on any threshold at three firs, on the old one - six. The default flag is off. [Reason, method and table](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#smooth-change-of-wood-and-shade).
- **2026-11-20.** Step 4b. The user took the form of transitions spruce with hierarchy on the clip `run-smooth`: "transitions are now not visible" – the set ×4 and both spaced schedules. Flag remains off until price drops in the forest.
- **2026-11-20.** Step 4b. Spruce A is cheaper with the contents of the set, without engine code: needles merge earlier, the imposter enters earlier. B – parents of cards on 800–600 px, senior tiers without lag, imposter 80 px. B - 800–700 px, imposter 100 px. Forecast of needles in the forest against L0–L4 of the same model B – 1,03 / 1,17 / 0,99 / 0,01 (from the inside 30, 100, 300 m), B — 0,93 / 0,98 / 0,72 / 0. Against ×4 is this 0,14–0,40. Price - the slice clearance on 400 px on 4–5 p. p. more than the accepted S122, and the percentage of change for 1 % height 2,6 and 4,7 % instead of 0,38 %. Imposter on new thresholds gives 0,85 and 0,68 texel per pixel. Atlas larger downloader will not accept. One flyby of Ryzen removed S122, B and B controls, a measure of jumps at the noise level of the received clip. View is decided by the user. [Law, tables and clip](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#early-merger-and-early-imposter).
- **2026-11-20.** Step 4b. For the solution on option B removed near approach and price in the forest, the engine code and set edits do not touch. Video `fir-bough-near`:  905 → 540 → 905 px passes near S122,  `fir_bough_pops.py` measure does not find jumps. Forest from 1 024 fir, one run per state, one quiet Ryzen request: the included scheme B adds to the frame GPU 8,951 / 4,728 / 3,543 / 0,671 / 7,704 ms (inside 30, 100, 300 m, hero pass) S122 — 17,869 / 15,319 / 17,044 / 7,909 / 12,999 ms.  VSM overflows and no candidate losses. The type of approach is decided by the user. [Clip, frames of thresholds and price tables](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#acceptance-b-near-range-and-price-in-the-woods).
- **2026-11-20.** Step 1. Added a customizable near threshold and frame-by-frame breakdown of VSM by geometry. GLB the image gives about 80 % pairs inside and out.  600/660 px extends its zone, estimate of the growth of pairs +21,71 % and +44,69 %.  800/880 px silence keeps the scale. One Ryzen run over 225 with gave three pairs of frames and a clip. [Sample and counters](../reports/engine/2026-11-16-modern-trees/tree-shadow-cost.md#600-px-threshold-sample-and-pair-breakdown).
- **2026-11-21.** Step 4b. The drawing of the slice B is cheaper in the engine, the frame and set are the same. Run the cause on Ryzen: 45–53 % gain of `GBuffer` gave a separate group of mesh shader per node, and bypassing the roots was occupied by 36 streams of the group from the 64. Early crown depth increased the cost of the frame at 0,78–3,40 ms and rejected. Now the cutoff nodes go in groups on 2–8, the cut is equal segments of the array of nodes. Adding the GPU frame to the circuit turned off - 2,883 / 1,433 / 1,463 / 0,624 / 4,532 ms instead of 8,951 / 4,728 / 3,543 / 0,671 / 7,704 ms (inside, 30, 100, 300 m, hero pass), one run each. The target +4 / +1,5 / +1,2 ms and cut to +0,5 ms is made from the inside, with 30 m lying on the boundary with 100 m, on the hero's passage and on the cut from the inside and with 30 m not executed.  VSM overflows are not, standard SPIR-V modules are the former.  `run-near-draw` video matches `run-near` on all 924 footage. The default flag is off. [Reason, measures, table and balance](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#cheap-cut-out-drawing).
- **2026-11-21.** Step 4b. test for revs. `gothic-mesh-gltf-test` checks the step of complementing groups on the small team buffer, the capacity of the team and the size of the group for all permissible nodes, and the packaging on groups in the 64 top. Six intentional breakdowns, including `local_size_x = 32`, red on Metal and Vulkan. The working code is the same: two formulas are made in `treeboughgroups.h` without changes. [Measures](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#measures).

- **2026-11-21.** Step 4b. The shift to 800 px changed 22,3 % of shadow. The first stage now changes 7,6 %, the next one comes into the 400 px. On a full span of three firs, the measure tested 18 of threshold crossings in both directions. In Forest B, shadows rose in price on 1,106 ms from the inside, on 1,031 ms on the hero's aisle and on 0,015–0,116 ms on three external views. On the pass, the whole frame went up on 0,532 ms. Peak VSM — 515 218 from 524 288 pairs no overflows for 16 351 frame. [The ladder of the shadows of the near fir](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#the-ladder-of-the-shadows-of-the-near-fir).
- **2026-11-22.** Step 4b.  VSM rough pages for fog and spare surface shadow choose L4 for tree size in sun texels. Bark and needles are compared to the threshold in the total diagonal even with different windspan. [Rule, boundaries and counters](../reports/engine/2026-11-16-modern-trees/tree-bough-lod.md#a-whole-shadow-on-m7-and-m8).
- **2026-11-23.** On solar m3, a full fir needle with hierarchy uses L1 if the height with wind reserve and scale fits into 800 texels. Vulkan check the range selection, initial command and mask. Metal confirmed the reduction of the filing m3. In 333 paired footage on Metal, including day and evening flybys in the woods and the hero's passage, no new flickering or shadows breaking off on the illuminated section of the trail is visible. In the quiet A/B prototype on the Ryzen P95 pass dropped from 12,765 to 12,450 ms. The result from the inside depended on the order. The ladder remains experimental.
- **2026-11-23.** Reuse of HiZ history tables gave the −1,34 ms P95 re-entry a full frame in the forest and −1,09 ms on the aisle. At the first entrance, the pairs diverge. [Checking the contents of buffers and A/B on Ryzen](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#reuse-of-history-tables-hiz-2026-11-23).
- **2026-11-23.** Snip out needle triangles on the edges of the sun page kept depth on 19 frames. When re-entering the forest, the P95 full frame dropped from 14,33 to 13,65 ms. On the pass of the hero, the frame win depended on the order of launches. [Results of diagnosis and A/B](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#cutting-off-triangles-of-needles-on-the-boundaries-of-the-sun-page-2026-11-23).
- **2026-11-23.** Selective division of Vulkan sets has entered the aisle of history. In the accepted bench version, all seven counters of pixel reconciliation were zero on 39 frames. In the B/A/A/B series, after warming up the P95, the first entry into the forest decreased from 17,887 to 16,279 ms on the heated pass of the hero - from 13,959 to 13,881 ms. [Measurements](../reports/engine/2026-11-16-modern-trees/tree-optimization.md#selective-descriptors-after-baab-with-warming-gpu-2026-11-23).
- **2026-11-25.**  1 party added average L4 for sun, L4 for fog on m4 and the threshold of the needle normal map.  Ryzen P50 frame from the inside decreased from 12,450 to 11,901 ms. Winning below the 1 ms. In A2, the straight shadow matched, the fog mask changed to 5,548% teksel. [Measurements and archives](../reports/engine/2026-11-16-modern-trees/tree-8ms.md#party-result-1-2026-11-25).
- **2026-11-26.** LOD krona deposit is enabled by default with GPU slice and history HiZ. On RTX 3080, the P50 gain from the inside was 4,327 and 3,498 ms in two comparisons. The best window rests on GPU at 10,8 ms. The user took the view of the pair clips and allowed in two tested samples a total of up to 11 single projections of a rough cut with a depth difference up to 8 837 ULP inclusive and without loss in the empty pixel. [Measurements, coordinates and clips](../reports/engine/2026-11-16-modern-trees/tree-coverage-lod.md#visual-acceptance-of-26-november-2026).
- **2026-11-27.** CPU-instance control: interval cache of wind spheres (`JIVAT_TREE_FADE_CACHE`), pass selection LOD on the scene key and the transform stamp (`JIVAT_LEVELS_CACHE`),  instance storage (`JIVAT_INSTANCE_RESERVE`) geometric capacity reserve – all are switched on by default, `=0` returns to the old ways. Party A/B/B/A test bench 10 000 merging #1853:  −2,082 / −2,036 ms P50 in both comparisons (10,91 → 8,83 and 11,00 → 8,97),  identical (157 clusters / 285 memposters / 10 impostores) warming up storage 2 growth / 14 MB / 8 ms instead of 146 / 1,27 GB/ 369 ms; near-range GPU-bound, active CPU −1,93 ms of reserve. Goal 8 pr 10k not achieved: remainder 3,6 ms memory-bound bypass of scattered objects, the path of the next cycle (passing the cycle with a stationary camera, dense iteration). Controls: home world market/forest without regression (±0,1 ms), trees 1024 static species neutral (−0,28 ms per 300 ms) pass of the hero +0,16 ms (cache recording with a moving camera, the noise of one run).  verify — 0 discrepancies; contract tests intervals and storage passed. Budget fact 45,2 mines vs planned ~16 (OOM cycle, full builds, warm-ups perf.sh); overexpenditure. [Plan, Gates, Party, Controls and Journal](../reports/engine/2026-11-27-instance-management/README.md).
- **2026-11-27.** Next cycle against 3,6 ms residue: dense sorted iteration of `objectsLevels`/`objectsTree` (N2, without a switch – structural improvement) instead of pointer chase `unordered_set` and random access to the `objects[]`.  N2 itself gave −3,13 ms of active CPU long-range (the full route is also cheaper) measures over N2 — −1,45/−1,07 ms in both comparisons A/B/B/A. Total far view 10,91 → 6,34–6,57 ms: ** 8 ms target on 10 000 fir scale achieved**, residue of ~1,2 ms.  verify 0, serving identical. [Party N2](../reports/engine/2026-11-27-instance-management/README.md#next-cycle-dense-iteration-n2-27-november).
- **2026-11-27.** Three instance optimizations became permanent, diagnostic reconciliation left. When the camera is rotated in place, the LOD selection is retained and the impostos are checked by the current field of view. [Entry and exit checks 10k](../reports/engine/2026-11-27-instance-management/README.md#removal-of-experimental-circuit-breakers-turning-in-place).
- **2026-11-30.** Closed [debt #1598](https://github.com/kaifaty/GothicAI/issues/1598): the main `DrawClusters::Cluster` (`drawclusters.h`, `shader/scene.glsl`) returned from 48 to 32 bytes. Overdefinitions of shadows are made in the index table `shadowIndices`/`shadows` (`ShadowCluster`, 16 byte, `shader/materials/cluster_shadow.glsl`) modeled on `levelIndices`,  `historyGenerations` is a separate `uint32_t` buffer, connected by only three shaders of history HiZ (`visibility_pass_history`, `hiz_history_sample`, `hiz_history_classify`). Checked out `gothic-material-texture-test` (2 547 312 asserts on RTX 3080, including `vsmPairCapRecords`/`checkTree`/`vsmLayoutRecords`/`vsmGridAlignRecords`), `gothic-wcb-contract --gpu` (Vulkan RTX 3080 and Metal Mac, all three piplins `main`/`HiZ`/`shadow` + instantaneous tree with a separate shadow range) `scripts/island.sh` (835 asserts 900 live-frame `tree HiZ history = 1` and VSM).
- **2026-12-27.** Impostor cards are cut to the box of the mesh instead of the square round its sphere, drawn near to far, and keep the early depth test (`depth_greater`). On the test forest (1024 spruces, RTX 3080, 2560×1440) their share of the G buffer fell from 0.23–0.72 to 0.01–0.13 ms where cards are drawn. The pass timings show them as `GBuffer-impostors`.

### Mixed grove reference export

The first review compares Heartwood (old oak, clearing, seed 103) with spruce A (adult, seed 7)
on the reference hill near NW_BIGFARM_LAKE. This is a standalone visual overlay with three instances of the same oak and one spruce,
without collision. Omit the overlay to restore the baseline. No installation or simulation is required.

Use Blender 5.3 with the local Heartwood clearing scene and its sibling `extended` axis file.
FIR contains the six bark and bough DDS maps produced by [fir_set.py](../scripts/content/fir_set.py).
Keep packed Sapling input textures and all generated files local. Run from the repository root
with NumPy, Pillow and SciPy available to Python. Choose a new output directory for each build.

```sh
blender -b "$HEARTWOOD/0/tree.blend" --python-exit-code 1 \
  -P scripts/content/mesh3d/blender/heartwood_extract.py -- "$WORK/oak"
python3 scripts/content/tree_grove.py "$WORK/oak" "$FIR" "$WORLD_DIR" "$WORK/content"
WORLD=NEWWORLD.ZEN JIVAT_CONTENT="$WORK/content" JIVAT_MESH_LEVELS=1 \
  TEMPEST_WINDOW_SIZE=1600x900 scripts/bench.sh tree-grove "$WORK/after"
```

Compare with the same cameras and empty `JIVAT_CONTENT`. Check the silhouette, root contact,
hollow and forks, canopy gaps, motion at branch joints and screen transitions at 350 and 130 pixels.
The two lighter levels use thinned foliage. The last mesh handles distance. The oak module reads a
fixed scaffold, estimates branch ownership from the input axes and rebuilds fine shoots to leaf groups.
It cannot generate other ages or sites. Review both trees before extending the library.

#### Shared geometry and root fit

Keep the geometry, three LOD files and materials identical across all placements of a variant.
The grove exporter fits a plane to the ground over a 4.5 m radius with 0.5 m spacing. It
writes the placement height and world-space gradient independently of the geometry.
The oak GLB has no terrain dependency. Choose a different site at a cliff or abrupt step.

For an added static tree mesh in `worlds/<world>/vobs.d`, set `"root_slope": [0.31, 0.08]`
for a rise of 31 cm per metre along world X and 8 cm per metre along world Z. Omit the
field to disable fitting. Use `yaw_deg` and `"collision": "none"`. The gradient magnitude
must be at most one (45 degrees). The pilot supports conventional static tree materials
and discrete mesh levels. Paged geometry, bough hierarchies and impostors are unsupported.

[VobLayer](../Jivat/common/world/voblayer.cpp) reads the gradient. [VisualObjects](../Jivat/common/graphics/visualobjects.cpp)
packs two 12-bit values into the static animation word and keeps the normal-selection bit.
The [vertex shader](../Jivat/shader/materials/vertex_process.glsl) transforms the slope
into the instance axes, lowers the downhill side by at most 2.5 m and adjusts normals.
The displacement fades between 0.6 and 2 m above the base. The same rest position feeds
wind, motion history and raster shadows. No terrain sampling in the frame loop.
Collision and ray-tracing geometry keep their original shape.

Compare `roots-west`, `roots-crest` and `roots-east` from the same relative camera, verify
all three placements reference one mesh key, and check contact of all twelve root tips on
each level. Verify the original spruce has no slope field. The oak uses 7950 near cards to
stay under the combined 65535-position MRM limit after splitting MTree UV seams.

On 2026-12-25 the initial site-specific CPU displacement was replaced by the instance shader.

#### Forest59 spruce from the grove generator

For an isolated comparison of the wide adult form, use the Python dependencies
from [Forest59](../scripts/bench/forest59/README.md) with the current converter.
Supply the directory containing the six grove bark and bough DDS files and a fresh work path.

```sh
PYTHONPATH=scripts/content python3 -c '
from pathlib import Path
from tree_grove import cook_spruce
import sys
cook_spruce(*map(Path, sys.argv[1:]))
' "$FIR_TEXTURES" "$CONVERTER" .bench-out/spruce
```

Only `content/` goes to the standalone renderer. The unmodified grove GLB anchors
the cluster data. The same tree supplies the bark, attachments, wind rig and
openness to `fir_needles.export_tree`. Compact near templates and full voxel
sources must have byte-identical placement tables. The twig atlas uses a spare
strip of the original texture. Check the original GLB against the ordinary export,
the converter's voxel counts and the runtime's paged mesh and shoot receipts.
This experiment leaves the normal grove exporter and installed game unchanged.
Without the companion files the GLB alone cannot reproduce the volume rendering.

#### Heartwood canopy and compact voxel crowns

The seed-103 oak uses 7,950, 5,400 and 1,500 folded cards. Each card retains four
vertices. The exporter ranks shoots around local buds, assigns a stable atlas tile
and estimates light exposure from overhead neighbours. The 4 × 4 atlas combines
spray arrangements and age tones from a single oak cluster. The normal map
approximates relief from vein contrast and distance to the blade edge. Tile choice,
wind weights and openness are shared by all instances. Exposure is baked and
does not respond to other trees after placement.

For the optional cluster path, copy the near GLB and materials into a separate
overlay. Remove the oak's `levels` list there so the loader reads the sidecar.
Use a yaw-only placement without `root_slope` for this path.

```sh
oak="$OVERLAY/meshes/grove/OWN_TREE_HEARTWOOD_0.glb"
content-convert cook-tree-clod "$oak" "$OVERLAY/materials/materials.json" "$oak" \
  --voxel-cm 6 --transition-error-mult 1
```

The converter samples the actual crown texture, independently of vertex wind
data. It skips samples below half texture alpha on open cards. Closed needle
meshes keep their original integration. The existing shared ray proxy stays in use.
Dense stands of overlapping old oaks still lose most indirect light inside
the forest on the paged path. Keep the conventional LODs for the pilot.
Use the three conventional levels to disable the paged path altogether.

Check with `gothic-cluster-voxels-test`, GLB validation, a close-up and a
fixed multi-distance route. Compare colour breakup in the crown and indirect
light below it separately. Changing the transition multiplier to 0.1 is an
early-transition diagnostic that can expose the voxel grid at close range.

On 2026-12-25 the oak acquired a folded spray atlas and the compact card bake
began accounting for cutout coverage in the canopy and its ray proxy.

On 2026-12-25 the Forest59 test used 1,024 generated spruce instances at
2560 × 1440 on an RTX 3080. In the first paired flight the voxel-only crown
fell from 63.55 to 34.28 ms per frame. The hybrid stayed near 20 ms.
The 300 m view became slower in VSM and needs separate investigation.
Local images and per-pass measurements are in
`.bench-out/grove/spruce/gpu-results.md`.

On 2026-12-27 the baseline on e9d8e5d8d with local crown changes averaged
14.88 ms per frame in the 1,024-spruce flight (10.50 ms for camera voxels).
The 8×8 test in #2746 and matching diagnostic shaders in #2747 need a paired
GPU comparison. Keep the tile test only if it reduces flight time beyond
run-to-run variation without increasing P95 or changing visible coverage.
Check the five fixed distances, the hybrid control and the reversed run order.

On 2026-12-27 the paired #2748 experiment compared the existing 8×8
rejection with shared tile lists. In two opposite-order runs on 1,024
spruces at 1440p (RTX 3080), the voxel-only flight took 16.33 → 9.60 ms
and the hybrid took 9.38 → 9.41 ms. Camera rays per pixel fell from
9.71 to 8.86 for the voxel-only crown. Board peaks rose by 128 MiB
in both voxel-only pairs. At 300 m the voxel-only view fell from 274
to 265 FPS. The largest changed fraction among 16 PNG pairs was 0.097%.
Wind and GI were off. Full results are local in
`.bench-out/grove/spruce/tile2748/report.md`.

The follow-up to #2748 retained the 512-pixel tile threshold, one clear
per pass and shared scratch reuse. In a fresh paired run on the same
scene the voxel-only flight improved in both orders (9.105 → 8.309 ms
mean, 12.36 → 10.26 ms p95). Camera rays fell from 8.944 to 8.465 per
pixel. At 300 m the camera voxel pass fell from 0.544 to 0.426 ms.
The largest changed pixel fraction across 16 PNG pairs was 0.056%.
Hybrid gains were inconsistent. A 366 ms interval affected one hybrid
30 m run. Average GPU time at that view was 5.45 → 5.47 ms. Near-field
spherical samples remain visible. See the local paired results in
`.bench-out/grove/spruce/tileNext/report.md`.

On 2026-12-27 the opt-in oriented crown retained 1,408,031 V0 cells
and encoded 727,180 axes across 1,801,987 samples. The coarser cuts
changed slightly. Two reverse-order Forest59 runs on the RTX 3080
at 1440p gave 117.85 / 102.37 / 116.65 flight FPS for spherical,
oriented and hybrid crowns respectively. Board peaks were 3459 / 3740 /
4146 MiB including the 1616 MiB background. The oriented crown still
shows round clumps at 5 m and during the flight, so retain the hybrid
as the close-view reference. Do not select format 3 automatically.
The comparison and JPGs are in `.bench-out/grove/spruce/axis/report.md`.
