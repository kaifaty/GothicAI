# Rock budgets and the Akil transfer decision (#3236)

## How it works now

**Keep the original Akil ledge in [regional-52](regions.md).** The hybrid
improved two close views. The distant profile stayed straight. Visible
height differed from the original walkable surface by more than 5 cm at
15 samples. No candidate qualified for a game run. The comparison used private copies, with no change to the editor,
renderer, installed assets or physics. To revert a study, point the content
root back to the control copy. Never merge its cooked files into the game.

**For a new rock, retain the connected 7,792-triangle exterior as an
offline reference.** It fits the 8,000 cap. Keep overhangs, entrances,
structural cracks and the distant outline in geometry. Bake only the
remaining signed height and shading normals. The shared rock material
failed a contact check. Neither the minimum feasible count nor a safe
number of simultaneous instances has been established.

## Plan and log

### Screen both references

Use seed 17, the second-stage dense surfaces and three fixed cameras per
sample. The 5 m design allowance for Akil is separate from reconstruction
error. The horizontal cut at the foot of the dense reference is an input
boundary. Do not treat it as a new cliff or a ground attachment.

Start with meshoptimizer at `2a88a997613da4cd11e87edf29afb324793c86ab`.
Lock the perimeter and extrema and preserve folds. Check the bidirectional
point-to-triangle distance (worse p95 ≤6 cm, sampled maximum ≤24 cm).
For silhouettes use the worst of three untextured 960×600 views (p95 ≤4 px,
maximum ≤20 px). Reject a budget overrun, broken topology or lost opening
even if the average shape is close. The [first sweep](https://github.com/kaifaty/GothicAI/issues/3236#issuecomment-8194420818)
kept all 1,762 Akil boundary edges. All ten meshes failed the maximum
distance limit. Only the smallest Akil mesh avoided both non-manifold
edges and reported crossings. It exceeded its budget and lost the profile.

| Sample | Cap | Actual | p95 / max cm | Contour p95 / max px | Edges with >2 faces | Crossing pairs |
|---|---:|---:|---:|---:|---:|---:|
| Akil | 1,000 | 1,768 | 267.654 / 390.551 | 290.08 / 330.16 | 0 | 0 |
| Akil | 2,000 | 2,000 | 66.667 / 185.568 | 49.43 / 56.86 | 5 | 0 |
| Akil | 4,000 | 3,958 | 19.993 / 134.044 | 12.77 / 25.02 | 65 | 4 |
| Akil | 8,000 | 7,930 | 10.225 / 134.044 | 8.82 / 19.10 | 149 | 25 |
| Akil | 16,000 | 15,970 | 5.935 / 134.044 | 7 / 14.14 | 282 | 38 |
| New | 1,000 | 1,000 | 19.822 / 100.397 | 13 / 27.46 | 30 | 1 |
| New | 2,000 | 1,976 | 13.250 / 100.397 | 8.52 / 23.19 | 50 | 4 |
| New | 4,000 | 3,980 | 8.159 / 96.204 | 5 / 12.37 | 85 | 16 |
| New | 8,000 | 7,994 | 5.217 / 69.496 | 3 / 6.40 | 129 | 13 |
| New | 16,000 | 15,962 | 3.026 / 69.220 | 2 / 4.24 | 171 | 37 |

In the adaptive pass, separate disconnected vertex fans. Reject collapses
that exceed the 13 cm local witness limit or introduce intersections,
including overlap outside a shared edge or vertex. Test zero height at ×8
before blaming the bake. A missed base defect on Akil gave 126 crossings
even at zero height in the original test. Preserve accessible cavities.
Isolate closed internal shells by signed volume and compare the exterior
to the corresponding exterior of the dense reference.

| Measurement | Akil | New rock |
|---|---:|---:|
| Dense faces | 522,934 | 315,676 |
| Repaired base incl. internal shells | 16,000 | 8,000 |
| Connected exterior faces | 15,544 | 7,792 |
| Exterior area m² / triangles per m² | 1,121.14 / 13.86 | 457.55 / 17.03 |
| Exterior base p95 / max cm | 2.93 / 14.21 | 2.33 / 12.56 |
| Repaired full model ×8 contour p95 / max px | 1 / 4.47 | 1 / 3.16 |
| Connected UV islands | 2,586 | 1,212 |
| Exterior with filtered residual ×8 mip 0 p95 / max cm | 2.49 / 13.94 | 1.93 / 10.89 |

The mesh component counts in the first sweep fell from 88 to 17 at
15,970 faces and from 33 to 7 at 7,994. No degenerate faces were
reported in those two rows. A single height cannot restore a lost bridge
or two layers on one ray. The 3,980-face blank merged lower layers.
The contour test used the complete repaired models. The filtered bake used
160,000 area samples each way. Earlier tests also sampled extrema. Keep
the original ±12 cm encoding, cap the repair pass at ±9.5 cm, quantize to
16 bits and attenuate to zero at chart cuts. A separate 32×32 tile per
triangle left gaps up to 80.79 / 51.33 mm at ×8 mip 2. Connected 4096²
charts with a boundary mask gave zero height difference on shared nodes
for uniform factors 1–8 and mips 0–6. Intersection tests passed for all
factors at mip 0 and ×8 at every mip. The mask loses fine relief at coarse
mips. Mixed factors, DDS and runtime cluster transitions remain unverified.

The shared STEIN_02 triplanar height at 11.5 m period and 24 cm range
gave 17,240 / 1,663 intersecting pairs in the offline ×8 probe with an
8–16 m fade. This is a risk for that texture phase. Runtime contact masks,
adaptive subdivision and filtering can change the result. Do not stack
this full height on the baked relief. A filtered residual would require
verified sampling in the chosen projection before reuse.

### Replace only the wall

The complete Akil exterior touched 113 of 179 nearby faces in an inclusive
overlap probe. Its boundary did not match the protected world. For the
local study use the [near and slide views](akil.md) plus a far view at 2560×1440, vertical
FOV 60°. The far eye and target in cm are (35110, 3969, 429) and
(35110, 4139, 1529). Use the same two-sided CPU depth raster for all rows,
with a 2 m depth step and 2 px chord tolerance. Ray-based measurements
from #3184 have different sampling.

Replace 29 STEIN_02 faces (171.85 m²) in cell `5_0`. Keep 3,165 faces,
including 226355 against needle faces 228012 and 228013. Reserve **12,835**
triangles for the changed part under the 16,000 cell cap. Do not split
the external ring. Use identical points along internal sides, sample
intersections of bevel planes before the broad faces, then triangulate
each parent in its metric plane. Each interior sample costs two triangles.
Transfer UV, light and face flags from the parent, rotating normals with
the tangent plane. The hybrid varies dip and throw by course, spans some
joints and tapers others. Limit relief near walkable parents, corners
and fixed neighbours. No shader relief in these views.

| Variant | Wall / cell L0 | Chord near / slide / far px | Bends ≥10° on patch | Cell bytes | Root triangles | Far tile 1_0 |
|---|---:|---:|---:|---:|---:|---:|
| Source | 29 / 3,194 | 592 / 581 / 413 | 4 / 1 / 2 | 524,752 | 2,770 | 45,960 |
| Beds | 11,277 / 14,442 | 118 / 220 / 419 | 15 / 20 / 3 | 1,691,392 | 3,416 | 46,148 |
| Blocks | 4,969 / 8,134 | 228 / 183 / 413 | 19 / 25 / 2 | 1,064,512 | 2,686 | 46,082 |
| Hybrid | 5,857 / 9,022 | 163 / 170 / 419 | 3 / 2 / 2 | 1,123,504 | 2,746 | 46,016 |

The hybrid broke the regular masonry pattern. The near and slide chords on
226352 shortened by more than 25%, without new sharp bends on that face.
Maximum contour shifts were 4.12 / 5 / 2 px, all below 16 px. No unmatched
samples beyond 32 px. The wider patch gained one sharp bend in the slide.
At distance **all 413 upper-step pixels** of source face 226352 project
onto the common edge with WALDBODEN_03 face 226612 within 1 px. The far
chord still spans 419 px. A change to that edge needs a shared rock and
soil boundary, grass and support validation on both sides. Do not move
the rock edge alone.

The hybrid preserved 24 source corners, 17 perimeter edges and both
existing needle contacts. No new crossings, open edges, flipped faces
or non-manifold edges. All 403 cells verified. The private exporter
preserved the occluder bit on 5,742 children. It kept the original GLB
as a separate collision source and re-encoded the control collision only
after checking unchanged inputs. WCOL body and all 1,441 WCP block data
matched. This does not certify HiZ visibility or general collision
rebuilds. Production editor protections stay in force.

Sample the original walkable wall on a 12.5 cm XZ grid. Compare the nearest
up-facing visual hit within 61 cm vertically using the [walk check](../../../scripts/content/world/world_walk_check.py)
50° slope limit. Of 4,254 probes, the blocks missed 19, exceeded the slope
at 228 hits and differed by over 5 cm at 205. The hybrid missed none,
with 9 steep hits and 15 offsets over 5 cm. The largest vertical offset
was 10.90 cm around (345.37, 42.69, 17.56) m. These sets can overlap.
The 3,254 adjacent samples and four object ground heights stayed fixed.
No new distances below 30 cm at the 9,762 neighbouring body samples.
This is a static screen for visual mismatch. It does not certify walking.

### Budget for neighbouring cells

Choose the smallest tested base that passes shape, topology, transfer and
support checks. Reject the placement if none passes. Subtract only removed
geometry. For every affected cell and loaded window, divide remaining
headroom by positive measured incremental costs for L0, WCB, pages and
root pages. Round down and take the minimum. Check collision, far tiles,
maps and runtime limits separately. Do not add capacities of nested windows.

| Regional control | L0 / roots | Pages / root pages | WCB bytes | WCP coverage bytes | Far triangles |
|---|---:|---:|---:|---:|---:|
| Akil 5_0 | 3,194 / 2,770 | 3 / 2 | 524,752 | 105,372 | 45,960 |
| Peak L0 4_-4 | 38,973 / 37,251 | 9 / 7 | 3,662,288 | 1,100,248 | 59,318 |
| Peak WCB 0_-1 | 37,673 / 36,797 | 16 / 14 | 5,463,856 | 1,285,036 | 79,435 |
| Peak 3×3 around 1_0 | 114,073 / 104,951 | 59 / 44 | 17,177,488 | 3,628,184 | 168,374 |
| Peak 5×5 around 2_-2 | 196,251 / 181,221 | 102 / 71 | 27,589,792 | 6,052,792 | 273,652 |

WCP counts overlapping blocks. Far tiles count whole tiles once. In an
isolated additive cost study, connected charts on the full Akil exterior
added 15,544 L0, 13,148 root and 8,813 far triangles, 5 pages (3 root),
1,952,528 WCB bytes and 447,136 WCP bytes. The new rock added 7,792 L0,
6,442 root and 3,874 far triangles, 2 pages (1 root), 958,624 WCB bytes
and 217,472 WCP bytes. Using the control peaks above as planning ceilings
gives at most 2 / 5 / 8 full Akil additions around 5_0 for 1 / 3×3 / 5×5
by the four storage constraints alone. This extrapolation excludes GPU
and texture residency. The local replacement cap applies separately.

The source has 100,165 triangles on 1,672,547 m² of rock. Planning at
0.65 / 3 / 14 / 18 triangles per m² for background, roadsides, landmarks
and arches, retaining higher source counts per class and cell, gives
1,269,422 rock and 1,642,759 landscape triangles. The [older estimate](../2026-11-12-world-detail/README.md#42-density-budget)
of 2.4M and 6.5M covered a different area and more surfaces. These
densities are planning hypotheses.

At ×8 the upper bound is 64 microtriangles per base face. Budget visible
patches separately by projected edge size, culling, distance and LOD.
The [main pass](../../../Jivat/common/graphics/visbuffer.cpp) defaults to
524,288 patch records. With one record per face, 33 complete Akil exteriors
fit an otherwise empty list and 34 do not. The [split shader](../../../Jivat/shader/materials/vis_disp_split.comp)
can fall back to a whole cluster and then regular hardware rendering.
Shadow lists have separate limits. This is a source and arithmetic check.
No finalist qualified for the conditional game pair, so actual overflows,
frame time, VRAM, moving LOD and streaming costs remain unknown. Do not
roll out these meshes across the world.

### Evidence

Private archive under `~/.local/share/gothic-ai/relief3137/`. See
`3236/out/{akil,new}/recipe.json` for cameras and input hashes,
`metrics.csv` and the numbered variant folders for geometry, wire and
error views. Dense input SHA-256 in Akil and new-rock order:

```
8ba5a121dff2701d4453ecacd45faa808c7c16c3c91be878100f8eb9e6b9446e
a03bffa7a7a5f3b94cf51d2ac6480237f19cfb500929245f483f7730358824c2
```

The same archive holds `3236-repair`, `3236-scale`, `3236-join`,
`3236-strata`, `3236-blocks` and `3236-hybrid` with their job recipes,
source checksums and private outputs. No world data is redistributed.
