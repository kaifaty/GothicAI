# Grass blade shape and passage optimization `Grass`

Date: 2026-12-05
Branch: `feat/grass-shape-opt`

## 1. Standard and diagnosis of current form

Macro-frames of the current game (`east_forest_macro.png`, `lobart_forest.png`) and code parsing (`Jivat/shader/grass/grass.vert`, `grass.frag`, `grass_common.glsl`, `Jivat/common/graphics/grass/grassplace.cpp`): Three visual defects in the vicinity:

1. **Linear wedge instead of botanical silhouette.** The width at the root `1.3–2.95 см` is linearly narrowed by `1 - 0.7*t` to `30%` at the penultimate link (`k = n-1`), after which it collapses sharply to the top of the tip (`k = n`). In the near-term, it reads like flat triangular "pegs" and "tooth saws.".
2. **A hard straight tilt (hoghoghog").**  `a + b*t` linear tangent with `rest = tan(lean0)` yields almost straight stems with the angle of the `~20°–35°` tip from the vertical. In real cereals and in landmarks (Ghost of Tsushima, Witcher 3, KCD II) the blade of grass emerges from the soil almost vertically, and in the upper third it smoothly bends arc under its own weight (square / cubic curve along the length), with high stems bend more strongly, and short sods hold more vigorously.
3. **Flat matte shading without vein.** `GrassRoughness = 0.92` extinguishes the natural wax glare of the cuticle of grass; transverse coordinate `side ∈ [-0.5, +0.5]` is not transmitted to `grass.frag`, and the normal on 75% is fixed to the normal earth `gn` along the entire length of the blade of grass, because of which the blades of grass merge into a flat mass without a central vein and volume.

## 2. Performance audit and past measurements

 [grassland](../../engine/2026-11-17-grass-cost/README.md) and [grass-plane](../../../docs/grass-plan.md) measurements Ryzen (RTX 3080, 2560×1440):

-  `Grass` passes with `0.38–0.56 мс` (`1.0–1.35 млн` triangles);
- **70–85%** value - the supply of vertices and triangles (while `25–43%` of the filed blades of grass are still discarded in the top shader as gone into the ground or lying outside the review);
- **15–30%** — rasterization and pixel shader;
- ALU topshader `< 0.01 мс`;
- `JIVAT_GRASS_GPU_CULL=1` and squares 1 m have not previously paid off - do not try again.

### Unused reserves

1. **Recovery of Early-Z hardware on 98% grass.** In general, `grass.frag` has `discard` calls for ears (`isEar`) and procedural flora (`isFlora`), which causes the driver to disable Early-Z for all conventional opaque grass blades (`kind 0, 1`). Dividing the pipiline into opaque `grass` (`-DGRASS_PLAIN`, `layout(early_fragment_tests) in;`, without `discard`, without variation of `vec4 inEar` and floral branches) and `grassFlora` ( `kind >= KindEar`, draws second batch after opaque grass) restores hardware Early-Z and reduces the number of interpolants.
2. **LOD links in squares 2 m.** In `GrassField::prepare`, the distance `dist` is already counted for each square of 2 m, but the number of units (`links`) is still taken by the number of units the entire cell 8 m (`c.dist`), which causes the distant squares of the near cells to supply extra links (`+7–10%` triangles).
3. ** AABB and 3D distances of 2 m squares.** In `grassplace.cpp`, the roots are already spaced in squares of 2 m ( `CellMargin = 64 см` reserve is possible only on the outer faces of the cell) but `grassdraw.cpp` inflates every square of `2×2 м` on `CellMargin + reach` from all over the world up (to `5.8×5.8 м`) and subtracts `RootsBeyond = 100 см` from 2D distance. Using the exact boundaries of the square roots (3D distance `[rx0..rx1]×[ry0..ry1]×[rz0..rz1]` without extra `100 см`) and the actual maximum height of the grass of the square `maxHeightCm` reduces the idle supply of the tops without losing any visible blade of grass.

## 3. Implementation method and acceptance criteria

- **Form and material:**
  - Nonlinear `grassBladeProfile(t)` width profile (constriction at the vagina `0.88`, smooth middle, thin needle tip) + proportional to height width near; for the long-range 1 triangular LOD, the full base width is maintained.
  - Quadratic gravitational arc `tilt.c * t^2` with dependence on height and spread of stiffness inside the curtain (short `fine` sod bends moderately; the ears and procedural flora do not change).
  - Progressive normalization from `gn` at the root (`22%` normal sheet) to the volumetric V normal at the top (`60%`), transverse vein/light on `inSide` in `grass.frag` with medium brightness (`~1.00`) and waxing `0.58–0.78`.
- **Optimization:**
  - Specialized shaders `GRASS_PLAIN` (`early_fragment_tests`, without `discard` and `inEar`) + `grassFlora` for `kind >= KindEar`, rendering of opaque grass first front-back.
  - Per-square (2 m) selection of the number of `links` links + optional threshold check `JIVAT_GRASS_LINKS`.
  - Precise 3D root box and `maxHeightCm` squares 2 m in `SquareBounds`.
- **Acceptance:**
  - 1080p A/B-collages (macro in the forest, Lobart meadow, road from Xardas, medium and far views) + live clip of wind (MP4, 60 fps).
  - Measurement of GPU passes (`Grass`, `GBuffer`, triangles, etc. `waste`, `drawUs`) in Ryzen (RTX 3080, 2560×1440, `quiet`) in `perf-meadow` and `perf-grass`: `Grass` pass faster than baseline with markedly better blade blade shape.
  - Passage of `gothic-grass-test`, `gothic-taa-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/check.py`, `scripts/island.sh` and green CI.

## 4. Results of measurements and inspections (2026-12-05)

Stand: Ryzen (RTX 3080, Vulkan, 2560×1440, `quiet` `--display-exclusive`,  `working-42`), `origin/main` (`69a7fd150`) vs. `feat/grass-shape-opt`, the counter-heated run (`new` → `base`) full `perf-grass.bench` + 1080p A/B-filming `JIVAT_GRASS_WASTE=1`.

### Geometry and idling (`grass stats`)

| Type | Grass before (→ after) | Triangles before (the end) | Painting | `waste.gone` (grounded) | `waste.out` (beyond) |
|---|---:|---:|---:|---:|---:|
| `view-1` (thick-meadow) | 357 423 → 330 546 (−7,5%) | 1 085 533 → 831 366 (**−23,4%**) | 156 → 175 | 38 652 → 28 135 (−27%) | 48 682 → 32 324 (−34%) |
| `view-2` (`stone`) | 394 528 → 348 832 (−11,6%) | 1 114 038 → 831 882 (**−25,3%**) | 194 → 209 | 51 525 → 29 542 (−43%) | 61 075 → 37 364 (−39%) |
| `view-3` (`far`) | 462 977 → 334 700 (−27,7%) | 1 366 029 → 537 010 (**−60,7%**) | 196 → 182 | 132 463 → 26 547 (−80%) | 56 572 → 34 500 (−39%) |
| `view-4` (ruttingly) | 361 277 → 325 820 (−9,8%) | 1 032 093 → 776 332 (**−24,8%**) | 160 → 169 | — | — |
| `east_forest_macro` | 245 425 → 213 038 (−13,2%) | 619 599 → 438 936 (**−29,2%**) | 167 → 185 | 44 848 → 22 495 (−50%) | 29 045 → 19 072 (−34%) |

###  `Grass` pass on a video card (RTX 3080, 2560×1440, `quiet`, MS)

| Type | `Grass` p10 (before) | `Grass` mean (before) | `AmbientLight` med (frequency control GPU) |
|---|---:|---:|---:|
| `view-1` (thick-meadow) | 0,667 → 0,537 (**−0,130 ms, −19,5%**) | 0,797 → 0,561 (**−0,236 ms, −29,6%**) | 0,458 → 0,488 |
| `view-2` (`stone`) | 0,643 → 0,503 (**−0,140 ms, −21,8%**) | 0,816 → 0,651 (**−0,165 ms, −20,2%**) | 0,548 → 0,574 |
| `view-3` (`far`) | 0,427 → 0,250 (**−0,177 ms, −41,5%**) | 0,543 → 0,277 (**−0,266 ms, −48,9%**) | 0,580 → 0,598 |
| `view-4` (ruttingly) | 0,567 → 0,453 (**−0,115 ms, −20,2%**) | 0,712 → 0,567 (**−0,145 ms, −20,3%**) | 0,565 → 0,599 |

### Checks

- `gothic-grass-test`: `passed: true`, `23 042 032` checks (including `SquareBounds::maxHeightCm` and new switches `JIVAT_GRASS_PLAIN`, `JIVAT_GRASS_SQUARE_LINKS`, `JIVAT_GRASS_TIGHT`, run on the macOS AppleClang + `-Wall -Wconversion -Werror`);
- `gothic-taa-test`: `passed: true`, `16 315` check-up;
- `scripts/island.sh`: `passed: true` (`835` checks, `900` of personnel);
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py check`, `scripts/debt.py check`, `scripts/check.py run --all`: green-eyed;
- A/B-collage 1080p (Macro forest, thick meadow, stones, counter sunset, long-range, Lobart Road) and 135-frame clip of the wind checked: the silhouette of grass became smooth and natural without loss of density and without plumes TAA.

## 5. Separate measurement of measures, number of blades of grass visible and check in motion (2026-12-06)

As a result of the review, separate switches for each new measure (`Jivat/common/graphics/grass/grassdiag.h`, `grassdraw.cpp`, checks in the system were added `Jivat/tests/grass_test.cpp`):
- `JIVAT_GRASS_PLAIN=0` — common blades of grass go through a common shader of ears and flora (with `discard` and `inEar`), both before the separation;
- `JIVAT_GRASS_SQUARE_LINKS=0` — the number of units is taken at the distance of the cell 8 m, not the square 2 m;
- `JIVAT_GRASS_TIGHT=0` — old bloated box square (`CellMargin + reach`) and 2D distance minus `100 см`.

In `grassdraw.cpp`, the `sqReach` stock is extended to `min(c.reach, maxHeightCm + 10.f + 0.002f * dist)` to guarantee half-width of fern leaves (`15.5 см`) and far-widening of grass blades (`grassBladeWiden`).

### Number of visible grass blades on the screen (`JIVAT_GRASS_WASTE=1`, `waste.bands[].shown`)

The check showed that the snag 3D-box cuts off only invisible and gone to the ground blades of grass — the density of visible grass on the screen is preserved:

| Type | Visible grass `base → new` | Difference |
|---|---:|---:|
| `east_forest_macro` | `171 532 → 171 532` | **0,00%** (matching `0/10/24/48 м`) |
| `meadow_dense` | `270 089 → 270 087` | **−0,00%** |
| `meadow_stone` | `281 928 → 281 926` | **−0,00%** |
| `meadow_far` | `273 708 → 273 653` | **−0,02%** |

### Contributions of each measure to RTX 3080 (Windows 11, Vulkan 1.4.357, `1920×1009`, `working-42`)

10 counter runs (2 rounds in direct and reverse order: `base`, `new`, `noplain`, `nolinks`, `notight`; ~720 look-alike). Positive value in the columns of measures - saving MS, which gives the included measure (average of two rounds); `шум` — `max |r2 − r1|` optionally.

| Type | Triangles (`base → new`) | `Grass` mean (`base → new`, ms) | `PLAIN` (Early-Z) | `SQ_LINKS` (2 m LOD) | `TIGHT_BOX` (3D bounds) | Noise | `p90 − p10` |
|---|---:|---:|---:|---:|---:|---:|---:|
| `view-1` (thick-meadow) | `888k → 704k` | `0,407 → 0,351` (**−14,0%**) | **+0,016 ms** | **+0,020 ms** | **+0,010 ms** | `0,009` | `0,016–0,026` |
| `view-2` (`stone`) | `972k → 714k` | `0,423 → 0,353` (**−16,5%**) | **+0,015 ms** | **+0,018 ms** | **+0,028 ms** | `0,005` | `0,016–0,024` |
| `view-3` (`far`) | `1234k → 476k` | `0,420 → 0,273` (**−35,0%**) | `0,000 мс` | **+0,054 ms** | **+0,096 ms** | `0,007` | `0,012–0,022` |
| `view-4` (track) | `877k → 640k` | `0,342 → 0,289` (**−15,5%**) | `0,002 мс` | **+0,022 ms** | **+0,019 ms** | `0,002` | `0,014–0,028` |

- All three measures are confirmed above noise on target species: `PLAIN` saves `0,015–0,018 мс` on dense near grass (`view-1`, `view-2`) and `0 мс` on far/rare (`view-3`, `view-4`), `SQ_LINKS` — `0,018–0,054 мс` in all 4 species `TIGHT_BOX` — `0,010–0,096 мс` on all 4 species.
- The reason for the `0,58 / 0,81 / 0,95 мс` frame-by-frame jumps in the early Linux run is analyzed on Windows RTX 3080 spread `p90 − p10` flat (`0,012–0,028 мс`) and the same in `base` and `new`, a jumps in the Linux profile corresponded to overlapping asynchronous timestamp driver requests (`Grass +0,37 мс` on the same frames mirrored the fall of `Irradiance −0,39 мс` and `HiZ-history-owners −0,23 мс`).

### Close-up of the eastern forest and movement in squares 2 m

- Repeated A/B-shoot accurate cameras `east_forest_macro` (`622k → 463k` triug **−25,6%**) and `east_forest_low` (`680k → 477k` triug., **−29,9%**): near instead of flat triangular wedges, thin arc-shaped blades with a vein and soft edges are visible; the ferns in the foreground are not cut off.
- Clip of running in the meadow (`meadow_run`, 90 frames 6 with 15 fps) and the passage along the side of the road (`meadow_verge_walk`, 75 frames) transitions of the number of links in squares 2 m smooth, without noticeable steps and popping boundaries.

## 6. Refining the realism of the form and texture of grass blades by visual validation (2026-12-06)

By analyzing macro-crops of the first round, the causes of the "toy / stylized" type of grass (`Jivat/shader/grass/grass_common.glsl`, `grass.vert`, `grass.frag`) were eliminated, without increasing the number of triangles and without regression of performance:

1. **Natural proportions near without loss of density in the distance:** in the near zone (`nearMask`, `< 11,5 м`) the width is reduced to the real proportions of cereals (`0,56–0,74×`, at the base of the vagina `0,68`, smooth concave concave `grassBladeProfile`),  `thin` is applied after `grassBladeProfile` on non-end nodes (`k < n`) so that the thin tips do not decay into subpixel dotted;  `11,5 м` width smoothly returns to `1,0×` for full density of distant meadows.
2. **A real drooping bend `cos/sin`:** `bladeDir` for ordinary blades of grass is transferred from the compressed `vec3(v.x, 1.0, v.y)` to the polar angle `ang = min(atan(r) + droop * t * (0.45 + 0.55 * t), 1.78)` - the curvature is evenly distributed over all 4 links without sharp polygonal fractures some of the tall stems naturally drop to `~90–102°`, and the short forest grass has minimal flexibility (`hFlex >= 0,28`) to avoid sticking upright needles.
3. **Light 3D twisting (`twist`) near:** rotation of `sideV` around tangent `dir` (`±12–36°`, peak in the middle third of the sheet, without turning the tip with a rib) and weakening of `edgeMin` to `0,22` remove the effect of flat tape sticker.
4. **Botanical texture and palette without new textures and variations:**
   - germ mixing inside each curtain (~15% dry straw stems, ~18% dark young shoots, tone/brightness spread with average `~1,00`);
   - olive-natural tip tone (`GrassTipGreen = (1.06, 1.24, 0.80)` without acid-salad tide) and deeper grounding near the soil (`GrassRootShade = 0.30`, `GrassRootAo = 0.24`);
   -  `grass.frag` (`GRASS_PLAIN`) - central keel, 6 longitudinal parallel veins, light spotting of chlorophyll and dried tips with automatic antialiasing by `fwidth(inSide)` (attenuate to zero when wide `< 3 px`).
5. **Natural 3-tiered grass height (`grass_blade.glsl`, `grassdraw.cpp`):**  `grassBladeHeight` (same for `grass.vert` and `grass_cull.comp`, without breaking the `placementKept` bit hash) added height distribution  3 tiers (undercoat `0,42–0,76×`, base `0,76–1,18×`, tall wild stems `1,18–1,52×`, middle multiplier saved;  `sqReach` stock in `grassdraw.cpp` extended to `1,52 * maxHeightCm + 10 + 0,002 * dist`).
6. **Correction of "flying" procedural flowers (`grass_flora.glsl`):** removed the `grassFlowerCard()` bug that cut off `abs(u) > 0,13` on the already thin `0,48 см` stem ( `0,6 мм` remained, less than a pixel). A single scale `v ∈ [-2..-1]` (constant stem width on `n = 4`) and `v ∈ [-1..0]` (linear transition was introduced `stemW → headW` for all LOD `n = 4, 3, 2`) plus a smooth connection of the stem to the bottom cup of the flower. A full transition to 3D clusters of wildflowers with PBR atlas from Blender is planned next separate PR.

Tested for Mac Metal (4K Retina + TAA, `working-42`): comparisons between `BASE | v1 | v2` and `r2 | r3` (`meadow_dense`, `meadow_macro_close`, `east_forest_low`, `meadow_eve_backlit`, `meadow_far`, `lobart_road`) and `gothic-grass-test` (`23 042 032` checks, `passed: true`).
