# Stage 6 /B8 - The water coast: soft edge, surf foam, caustics at the bottom and wet edge of the shore

Date: 2026-12-02.<br>
Related plans [modern-level graphics](../../../docs/graphics-plan.md) (Stage 6 "Effects and atmosphere", paragraph B8 "waterside").

## Goal

Remove the last notable 2002 artifact of the year near the water bodies of Khorinis (harbour, beaches, rivers, lakes, ponds) - a rigid polygonal junction of water with stone and sand - and assemble a physically consistent water shore system without binary assets in the water git:

1. **Soft optical transition of the water edge** (`0..14 см`) without a rigid refractive seam and without a sharp break of mirror reflection at the border.
2. **Live surf foam and wave-wind**:
   - lace contact foam (`0..28 см`) wrapping around stones, embankments, piles, boats and entering the water NPC;
   - rhythmic rolling of waves (`0..140 см`) on gentle banks and shallow water, fading on calm ponds and indoors;
   - lamb-skins on the steep waves of open water;
   - physical lighting of foam (sun + shadow VSM + sky /ambient - without "cartoon" glow in the shadow and at night) and suppression of mirror reflection under thick foam.
3. **Animated solar caustics on the underwater bottom**:
   - projection in the direction of the sun `scene.sunDir` from the reconstructed bottom point `bedPos`;
   - double-layer procedural interference-mesh pattern with fine chromatic dispersion (R/G/B) and antialiasing on pixel footprint;
   - it runs strictly in the sun ( `sunShadow` is extinguished at night at `sunDir.y <= 0,03`), dies out in the water column through Beer–Lambert and is completely turned off in boilers / soup (`turbidity > 0`).
4. **Wet edge of the shore on dry stones, sand, stilts and embankments above the water edge**:
   -  `0..70 см` band above local water level `waterY(x, z)` with organic wavy border (`±16 см` noise + slow surf speed `±5 см`) and horizontal attenuation to `~2,1 м` from the water edge;
   - passes through the existing `WetSurfaces` **before lighting `SurfaceRefl`** deferred passageway: wet waterfront stones, sand and rocks get porous darkening (Lekner–Dorf ~40–50 %), drop in roughness to `0,14..0,28`, real GGX glares of the sun with VSM shadows and traced RT reflections of `SurfaceRefl` even on a sunny day;
   - it operates at any height of the world (the sea in the port of `y ≈ −200 см`, mountain lakes `y > +1000 см`, inclined rivers) and stands **0,000 ms GPU** away from water bodies (when there are no triangles of water in the radius of 80 m).

---

## 1. Standard with numbers and other people's decisions

| The effect | (UE5 Water / Ghost of Tsushima / Witcher 3 / RDR2) | Choices for Jivat |
|---|---|---|
| Soft edge of water | `smoothstep(0, 10..18 см, contactDist)` for alpha water, refractive distortion and mask reflections | `contactDist = min(rayDepth, vertDepth)`, `softEdge = smoothstep(0, 14 см, contactDist)`, `reflMask = softEdge * (1 - 0,92 * foam)` via `gbufDiffuse.r` |
| Contact foam | Width `18..35 см`, fine-mesh lace (`30..80 см` scale), suppression of Fresnel under foam | `contactBand = 1 - smoothstep(0, 28 см, contactDist)`, pyrofoam antialiasing `minLength` |
| The sloping coast |  `0,6..1,8 м` strip, `2,8..3,8 с` period, gain on gentle beaches, decline on vertical walls and quiet ponds | `swash` in the `vertDepth ∈ [4, 140 см]` zone at the shallow bottom (`vertDepth < rayDepth * 0,92` or `contactDist < 120 см`), period `~3,0 с`, scale `waveAmp` |
| Caustics at the bottom | Peak at depth `0,25..2,0 м`, `exp(-depth / 3,2 м)` attenuation, `~1..3 см` chromatic shift, only in direct sunlight | `smoothstep(2, 28 см, vertDepth) * exp(-vertDepth / 320 см) * shadow * smoothstep(0,03, 0,18, sunDir.y)`, pre-introduce `waterScatter` |
| Wet edge of the shore | `45..80 см` over the water cut, darkening of porous rocks by 40–50 %, roughness of `0,14..0,28`, horizontal limit of `1,5..2,5 м` from the edge | 128×128 `RG16F` (64 KiB) `WaterShore` (`R = waterY`, `G = distXZ`), grid step 1 m with reference to the world;  `0..70 см` + noise band `±16 см`, `distXZ < 210 см` |
| Budget GPU  RTX 3080 (1440p) | `< 0,25 мс` in coastal scenes, `0,00 мс` away from the water | `< 0,20 мс` port-by-shore; `0,000 мс`  `waterShore=0` and `0,000 мс` for wet edges away from water |

### The Traps of Others’ Realizations and How We Avoid Them

1. **Double foam illumination and sharp seam of reflection on the shore.** In Jivat, water reflections are added by a separate additive passage `water_reflection_apply.frag` over the top `sceneLinear`. If you do not weaken the reflection on the edge and under the foam, the foam glows with a mirrored sky, and the shore remains sharp.
   - *Circumvention:*  `drawGWater` passes `mainWater` already write `gbufDiffuse` (cleared in `0`),  `water_reflection*.frag` reads only `diff.a` (`isGBufWater`) and `diff.rgb` is not used anywhere else. Write `outDiffuse.r = reflMask` (`softEdge * (1 - 0,92 * foamCover)`) and read it in `water_reflection_apply.frag` with **zero additional memory traffic**.
2. **Confusion between `rayDepth` beam length and vertical depth `vertDepth`.** On a gentle beach with a sliding look, `rayDepth` is great even at a depth of 2 cm, and at the vertical stone embankment, `vertDepth` is great even in 1 cm from the wall.
   - *Circumvention:* `underWaterColorDepth` it is already reconstructing the 3D position of the bottom `bedPos`. Return both numbers: `rayDepth = length(bedPos - shInp.pos)` and `vertDepth = max(shInp.pos.y - bedPos.y, 0)`. For soft edge and contact foam, we use `contactDist = min(rayDepth, vertDepth)`, for caustics and coasting attenuation — `vertDepth`.
3. **Sea foam and caustics in pots with soup.** Boiler materials have `Material::Water` with `bucket[bucketId].turbidity > 0`.
   - *Circumvention:* at `turbidity > 0` completely skip the coastal foam, coasting and caustics.
4. **Unlit "cartoon" white foam at night and in the shade.**
   - *Circumvention:* foam albedo (`vec3(0,82, 0,86, 0,88)`) illuminated by `scene.sunColor * max(dot(N, sunDir), 0) * shadow * Fd_Lambert + scene.ambient * 1,35` and scaled `scene.exposure`.
5. **False sputum in the depth of the land or the wrong height of the mountain lakes.** Simple global sea level `y = -200` breaks rivers, ponds and mountain lakes, and rough AABB water chalk urinates dry paving stones in 15 m from the waterfront.
   - *Circumvention:*  `WaterShore` (Clean Layer `platform`) module collects real `MaterialGroup::WATER` triangles from loaded landscape bunks (`WorldView` streaming + non-streaming `PackedMesh`). When the camera shifts > 12 m to CPU for `< 0,15 мс`, the attached camera is updated  1 world grid m 128×128 `RG16F` (`R = waterY`, `G = точное 2D-расстояние до ближайшего треугольника воды в см`) loaded into GPU texture (64 KIB) and bound to free `binding = 5` in `wet_surface.frag` ( `shoreOriginX/Z`, `shoreInvExtent` is placed in existing `pad0..pad2` structures of `Wetness::Push` without changing its size 32 B).
6. **Flickering caustics and fine foam under TAA in the distance.**
   - *Circumvention:* damping contrast on the footprint of the `minLength` pixel (similar to `octaveFade` in `gerstner_wave.glsl`) and smooth remote decline (`35..75 м`).

---

## 2. Engine audit and architecture plan

- ** `platform` layer (without dependencies on the `rpg`/`gothic`):**
  - `Jivat/common/graphics/watershore.h` / `watershore.cpp` —  `[INTERNAL] waterShore=1`, `JIVAT_WATER_SHORE=0|1` switch, flow-safe storage of water triangles by buckets (`addChunk` / `dropChunk` / `addPackedMesh`), CPU rasterization of 128×128 `RG16F` (`waterY`, `distXZ`) with precise geometric distance to the edges of the triangles, lazy loading of texture on GPU (`0 Б` VRAM away from water or when switched off).
  - `Jivat/shader/water/water_shore.glsl` — pure procedural mathematics: soft edge, two-layer chromatic caustics, lace contact foam, wave roll, crest lambs, physical foam illumination and calming waves off the coast.
  - `Jivat/shader/materials/main.frag` (`mainWater`) —  `water_shore.glsl` call at `(scene.viewFlags2 & VF2_WATER_SHORE) != 0u && turbidity <= 0.0`, recording `outDiffuse.r = reflMask`.
  - `Jivat/shader/water/water_reflection_apply.frag` — multiplication of the contribution of reflection by `diff.r` with active `VF2_WATER_SHORE`.
  - `Jivat/common/graphics/wetness.h` & `Jivat/shader/lighting/wet_surface.frag` — adding `WetFlagHasShore` and `WaterShore` parameters to `pad0..pad2`, binding `waterShoreMap` to free `binding = 5`, combining rain and coastal sputum `effWet = max(rainWet, shoreWet)` without extra RT rays in dry weather.
  - `Jivat/common/graphics/sceneglobals.{h,cpp}` & `Jivat/shader/scene.glsl` — flag `VF2_WATER_SHORE = 0x4` in `viewFlags2`.
  - `Jivat/common/graphics/worldview.{h,cpp}`, `renderer.{h,cpp}`, `renderer_post.cpp`, `testbench_camera.cpp` — chanc hooks, update of the shore map, activation of `wet.activeThisFrame` in the presence of water nearby, test bench command `shore off|on|default`.

---

## 3. Acceptance criteria

1. **Unit tests CPU (`gothic-taa-test` / `gothic-water-shore-test`):**
   - the exact distance to the water triangle (inside = `0`, on the = `0` boundary, outside = Euclidean distance in cm);
   - correct height of `waterY` at several water bodies at different altitudes;
   - binding of the window to the world grid 1 m (without shift of texels during small movement of the camera);
   - `sizeof(Wetness::Push) == 32`, `VF2_WATER_SHORE == 0x4`,  `WaterShore::parseSwitch` parser, zero activity without water triangles.
2. **Visually A/B- reception on real Khorinis (1080p + 2× croup `shore off` | `shore on`, RTX 3080 Vulkan with RT reflections + VSM + GI):**
   - **Port of Khorinis (stone embankment and boats, day):** soft edge, lace foam at the walls of the embankment, dark shiny wet strip `0..65 см` on the stones of the embankment with glare / reflections, dry paving stones in 3 + m from the water, caustics on the pitfalls of shallow water.
   - **Slow coast / beach (day):** rhythmic rolling of foam waves, soft dissolution of the water edge in wet sand, solar caustics on the sandy bottom.
   - **Night in port:** foam does not glow neon, naturally illuminated by the moon / torches, the wet edge of the embankment catches the warm glare of port lights.
   - **Deep in the city (market, away from the water):** `shore off`  `shore on` is pixel-based, `WaterShore` is not active (`0,000 мс`).
3. **Measurement of price GPU (`scripts/perf.sh harbour` per RTX 3080, 1440p):**  `< 0,25 мс` in port and `0,000 мс` in port budget `JIVAT_WATER_SHORE=0`.
4. **Platform and regression:** `scripts/island.sh`  Ryzen, `SCENARIO=load_rewind`, `engine-platform-link`/`engine-rpg-link`, CI-guards (`debt`, `engine_layers`, `large_files`, `commit_identity`).

---

## 4. Visual development circles and inspection results (2026-12-02)

### Reconciliation of the type (3 circle 1080p A/B horinis)
1. **Circle 1 → Circle 2 (caustics and shade of shallow water):**  `bedColor += web * sunColor * exposure * 1.65` additive caustics and dense `shallowTint` illuminated the shallow ledge in the harbor as a bright turquoise pool. Transfer of caustics to energy-saving multiplier mode (`applyWaterCaustics`, modulation of real bottom color with thin focused `pow 4.6`) and attenuation of `shallowTint` in 10× completely removed the "pool" effect – the bottom stones retained a natural color with a lively play of solar glare.
2. **Circle 2 → Circle 3 (lace foam and wet edge):** in the 2 circle, the `collar * 1.12 - 0.26` formula saturated to `1,0` along the contact line and drew a flat gray ribbon along the straight polygons of the 2002 coast of the year. The transition to threshold erosion over two layers of cellular noise (`shoreFoamLace`) with wave-like curvature of contact distance (`±15 см`) turned the foam into a ragged lace with water lumens, wrapping around the promenade and the beach. The threshold and width of the wet edge of the shore (`56..94 см` vertically, `125..340 см` horizontally are specified).

### Results of the audits

| Verification | Test setup | Outcome |
|---|---|---|
| `gothic-taa-test` (`waterShoreMath`) | macOS Apple M1 Pro | **PASS** (12 849 checks: parser, 32 B `Wetness::Push`, 2D distance and inclined river, grid binding 1 m, sea rasterization + mountain lake + sentinels) |
| 1080p A/B (`shore off` \| `shore on`) | Apple M1 Pro (Metal, 3 circle, 5 scenes by Khorinis) | **PASS**: port promenade (lace foam + wet stone + caustic), boatside beach (soft edge + ragged foam with lumens + wet sand), shallow water, mountain lake at the waterfall of Xardas (`y > +1000 см`), night port 22:30 (foam without glow). Comparison sheet: `.bench-out/water-shore-review/mac_r3_compare/water_shore_overview.jpg` |
| `scripts/island.sh` | Ryzen Linux GCC 15 + Vulkan + `strace` | **PASS** (`island_program` 835/835, 0 forbidden-way) |
| `SCENARIO=load_rewind` | macOS (Gothic II e2e) | **PASS** |
| `engine-platform-link` / `engine-rpg-link` | macOS Clang + Linux GCC 15 | **PASS** (clean layer of `platform`, 0 leaks) |
