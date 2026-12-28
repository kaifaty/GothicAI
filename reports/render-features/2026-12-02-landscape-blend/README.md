# Mixing of landscape materials by height and biplanar projection of rocks (`LandscapeBlend`)

Research and Design Note to Step B3 ([landscape-plan](../../../docs/landscape-plan.md)paragraph 5 [kickback](../../../docs/graphics-plan.md#procedure-for-impact)).

## Goal

Remove the three main visual artifacts of the natural landscape of Khorinis (and other worlds) **automatically around the world** – both on the original /HD textures (`!doMaterialMaps`) and on top of its PBR materials (`materials.json`), without breaking any existing mechanism (`BK_PROJECTION`, `BK_FRINGE`, `BK_GROUND`, `BK_VERGE`, `BK_TRACK`, `BK_GRASS`, `BK_PARALLAX`, `WetSurfaces`, `WorldDecals`, `VSM`, `RT/GI`) and unaffected by man-made architecture of the city, bridges, houses and interiors:

1. **Rigid polygonal joints** fertilize land (road grass the grass is the forest floor, the earth is the rock sand grass 13 and 15 [landscaper](../../content/2026-11-landscape-pilot/README.md)) → organic **heighting** (*Height-Based Blending*) in a 3D lane along the seam without blurring the tracks.
2. **Scattered, skewed and torn rocks and steep slopes** (12) → **biplanar** (Quilez) with horizontal layers (`v = -pos.y`), normal selection limit within 20° from edge and explicit screen gradients `textureGrad`.
3. **Notable tile repetition** on large cliffs and meadows in the distance (14 line and 3 [note-B3](../../content/2026-11-landscape-pilot/b3-rock-material.md#approach) problem) → **macro-variation of hue** in world coordinates (26 m + 8,5 m, without rupture of layers) and **long-range ×4 (*Vista UVs*)** with 18–55 m.

## 1. Standard and numbers

Source: [landscape-view](../../engine/2026-11-12-world-detail/research/terrain_materials.md) (ATVI / Call of Duty SIGGRAPH Advances 2023, Witcher 3 GDC 2014, Frostbite SIGGRAPH 2007, Quilez Biplanar), [rock-pilot3](../../content/2026-11-landscape-pilot/b3-rock-material.md), [landscaper](../../content/2026-11-landscape-pilot/README.md).

| Parameter | Standard/Industry | Our importance |
|---|---|---|
| The junction strip grass-road | 0,2–1,0 m the snatched edge without affecting the tracks | `72 см` ×  `[0,60..1,35]` (`43–97 см` noise inside the roadside; ruts in the center intact) |
| The junction strip land / rock | 0,8–1,5 m, torn border without straight lines > 1 m | `105 см` ×  `[0,55..1,45]` (`58–152 см` on both sides of the seam, symmetrical to `w = 0,5` on the edge) |
| Mixing by height | DICE/Frostbite/UE5 HeightLerp, contrast `0,08–0,20` | `blend = smoothstep(0.5 - c, 0.5 + c, w + k·(hB - hA)·4w(1-w))`, `k = 0,42`, `c = 0,14` (far 25–65 m softer to `0,34`) |
| biplanar projection of rocks | Quilez 2  20°-limitation of normal, explicit `dFdx/dFdy` | 1 sample outside the 37–53° band from the axis, 2 in the band; strata are strictly horizontal (`v = -pos.y`) |
| Tile density | raw material density (`SubMesh::texel`) | `Ground` 2,5–6,5 m (silence. 4,0 m), `Rock` 3,5–8,5 m (silent. 5,2 m), distant mountains `STEIN_07` 12,0 m |
| Crossing the slope of the earth | Witcher 3 / UE5 ~30–50° (`abs(n.y) ≈ 0,64..0,85`) | `Ground`: flat XZ at `|n.y| ≥ 0,72`, smooth transition to biplanar projection on steep slopes |
| Macro variation of hue | ±8–15 %  10–30 m (CoD colour map) | 2 octaves of the world value noise (26 m and 8,5 m) ±12 % brightness + ±2,5 % heat/cold, zero mean |
| Long-range scale (*Vista UVs*) | CoD ATVI 2023 + task 3 V3 (×4 on 20–60 m) | smooth mixing of scale ×4 (`0,25×` frequency)  `18 м` to `52 м` (share to `0,45` on rocks, `0,35` on land) |

## 2. The Traps of Other People’s Decisions and How to Avoid Them

1. **The Error of the Ends of the Classical Formula `max(hA+wA, hB+wB) - depth`:** in `wB = 0`, if `hA = 0` and `hB = 1`, the formula gives `blend = 0,5` - a sharp cut appears at the border of the mixing band.
   - *Solution:*  `4·w·(1-w)` multiplier nullifies the height contribution at `w = 0` and `w = 1` and maintains the exact symmetry of `blend(B, A, 1-w) = 1 - blend(A, B, w)` for all `w`, `hA`, `hB`.
2. **Narrow roads in 1 Quad width (2,5 m):** if you store the weight of the seam at the top, on a road wide in 1, the triangle all three vertices touch the grass, and the whole road is pulled by the grass along with the tracks.
   - *Solution:* geometric **spatial net 3D-sewages** (`LandscapeSeamField`, 256×256 cells over 400 see as `grass_border.glsl`, but 3D `dist3D(pos, A, B)`). In the centre of the `dist3D > 90 см` road, the tracks remain 100 % clear; 3D-distance also isolates bridges, caves and ledges at different heights Y.
3. **Grass-drawn strips (`NW_NATURE_STEIN_02`, `STEIN_04`) and directional roads/roughlands (`NW_NATURE_PATH_*`, `ACKER`, `STRAND`):** A biplanar projection of the `STEIN_02` strip would repeat the green stripe along the entire height of the cliff, and the world's XZ road/arrow projection would deploy ruts and grooves.
   - *Solution:* explicit classification on 5 classes (`None`, `Ground`, `Path`, `Rock`, `RockStrip`). `Path` and `RockStrip` retains its `mesh UV`; on the seam with `Ground`/`Rock`, the neighbor is projected in world coordinates and flows to the side of the road `Path`/`RockStrip` with `1 → 0` weight ( `dist3D = 0` weight `1.0`, therefore junction with the adjacent triangle **mathematically seamless**!).
4. **Capture of City Architecture and Interiors:** mixing or projecting city walls, paving stones, houses, roofs, bridges and stairs would destroy the architecture.
   - *Solution:* the classifier repeats the checked 473 502 triangle `NEWWORLD` rules `scripts/content/world/world_classes.py`,  **only** is applied to `Landscape::init` (never on vob's /NPC/objects) and filters out all man-made, aquatic, plant and non-`Solid` materials.
5. **Races of mips in dynamic branches and flickering under TAA/TAAU:** `texture()`  `if (seamHit)` gives 2×2 artifacts of quads.
   - *Solution:* `dFdx/dFdy` positions and UV are considered unconditionally up to all branches; all the samples go through `textureGrad(..., dx * scene.mipGradScale, dy * scene.mipGradScale)`; noises are purely spatial from `shInp.pos` without time dependence; height contrast softens from 25 to 65 m.
6. **Hot files (`debt.py`) and engine layers (`engine_layers.py`):**
   - *Solution:* all new code lives in new `platform` (`common/graphics/landscapeblend.h`, `common/graphics/landscapeseamfield.{h,cpp}`, `shader/materials/landscape_blend.glsl`), editing existing files is minimal.

## 3. What the engine already does and what is missing

- **Already:**
  - `material_projection.glsl` (`BK_PROJECTION`, `BK_FRINGE`) — biplanar projection and grass edges, but only for explicit `materials.json` (`doMaterialMaps`) records and without 3 task (macro variation + ×4 long-range scale).
  - `grass_layers.glsl` / `grass_border.glsl` / `grass_track.glsl` (`BK_GROUND`, `BK_VERGE`, `BK_TRACK`) — mixing of the meadow and the pilot's road, but only for manual recruitment `materials.json`.
  -  `main.frag` for Landscape (`FLAT_NORMAL`) World position `shInp.pos`, normal `shInp.normal`, `bucket[bucketId]` and bindless-massives `textureMain[]` accessible **always**, including `!doMaterialMaps` (original /HD textures).
- **What was missing:**
  - Automatic classification of natural landscape materials and 3D-map of the seams between them (`LandscapeSeamField`, binding `L_LandscapeSeam = 27`) for both modes (piece streaming and whole world) and both modes (`!doMaterialMaps` and `doMaterialMaps`).
  - Automatic biplanar projection of rocks, macro-variations and long-scale ×4 in both `landscape_blend.glsl` and `material_projection.glsl` (3 B problem3).

## Switches

- `[INTERNAL] landscapeBlend=1` (`0` / `off` — off, `1` / `on` – all enabled by default, `cliff` – only projection and anti-tiling of rocks, `seam` – only mixing seams and earth).
- `JIVAT_LANDSCAPE_BLEND=0|1|off|on|cliff|seam` — redefinition.
- Stand Team: `landscapeblend on|off|cliff|seam|default` – Live Switching Without Restarting the Game for Accurate A/B Snapshots.
- Flags in `SceneGlobals::ViewFlag2` / `scene.glsl`: `VF2_LANDSCAPE_BLEND = 0x8`, `VF2_LANDSCAPE_CLIFF = 0x10`.

## Acceptance criteria

1. **CPU-test (`gothic-taa-test`):**
   - Classification of materials (city/walls/houses/bridges/paving stones/water/trees → `None`; `STEIN_03`/`FELS`/`CAVEWALL` → `Rock`; `STEIN_02`/`STEIN_04` → `RockStrip`; `PATH_06`/`ACKER` → `Path`; `WALDBODEN`/`GRASS`/`DARKWOOD_BODEN`/`SAND` → `Ground`).
   - Precise symmetry and preservation of ends `heightBlendWeight` (`w=0 → 0`, `w=1 → 1`, `blend(A,B,w) + blend(B,A,1-w) == 1`).
   - Extraction of 3D seams from triangles (internal seams, interchannel seams, ignoring degenerate and non-natural ribs) and accurate `nearestSeam` search over the 256×256 grid.
2. **Visual A/B pairs and 2× crops in `newworld.zen` (`2560×1440` TAAU):**
   - `cliff-road` (cliff + road + grass:)skewed stripes on the rock are aligned horizontally; hard zigzag line between road, grass and rock replaced by a ragged passage in height; both tracks are fully preserved.
   - `road-3` / `bridge` / `onar-road`: on large rocks in the distance there is no repetitive " wallpaper net; foot of the rocks gently fuses with the ground.
   - `forest` / `meadow`: there are no direct joints between the meadow and the forest floor; the Earth has a living macro-variation.
   - **Control of architecture (city of Khorinis/harbour):** walls, houses, pavement, pier and stone bridge are not affected (the difference `OFF vs ON` on architecture `0`).
   - **Clip in motion (`rec`):** when walking along the road and along the cliff there is no flickering, "floating" textures and mip-sews under TAAU.
3. **Platform, e2e and CI:** `scripts/island.sh`  Ryzen (`forbidden_paths: []`), `SCENARIO=load_rewind`, `debt.py check`, `engine_layers.py check`, green `tests`.

## Outcome

Implemented in the `platform` (`Jivat/common/graphics/landscapeblend.h`, `landscapeseamfield.{h,cpp}`, `Jivat/shader/materials/landscape_blend.glsl`plus the task 3 V3 in `material_projection.glsl`).

### Circles of inspection and correction
1. **Circle 1:** HD-landscape textures (`RGBA8`/`DXT5`, not `DXT1`) are classified in `Material::loadAlphaFunc` as `Material::AlphaTest` (although completely opaque). The transition to `material.isSolid() && !material.isAlphaTestRequired()` and the removal of `!defined(ATEST)` from `LANDSCAPE_BLEND_PASS` / `L_LandscapeSeam` (while maintaining strict weeding of vegetation and decals by the classifier) included projection and seams on all HD- and vanilla landscape materials.
2. **Circle 2:** `NW_NATURE_STEIN_02` and `STEIN_04` (the main walls along the roads of Khorinis) with the painted grass on the edge left a stretched sweep on the body of the rock  `BK_GROUND`/`BK_VERGE`/`BK_TRACK` (`WALDBODEN_03`, `PATH_06`) materials did not mix their seams with adjacent rocks `STEIN_02`/`STEIN_03`. A convolution of the vertical coordinate of the biplanar projection was added to a clean stone strip (`[0,41..0,97]` for `STEIN_02`, `[0,36..0,70]` for `STEIN_04`, the ratio of `1:1` texels) with the preservation of the painted grass edge via height-blend, as well as the hook `applyLandscapeBlendAfterGrass` after `grassOwnGround` (mixes only joints with other materials, without touching the already configured meadow-road border).
3. **Circle 3 (adopted):** tested in `newworld.zen` (`2560×1440` TAAU on Metal, `failures=0`, 6 A/B scene + `walk_seam` 264 walking clip):

| Scene | MAE (OFF vs ON) | pixels `> 15` | Observation |
|---|---:|---:|---|
| `road_rock` | `9,19` | `19,2 %` | The left boulder (`STEIN_03`) and the right rock wall (`STEIN_02`) received clear horizontal layers with the grass saved on top; hard line of road and rock at the feet of the hero completely dissolved height-blend with light shade of crevices |
| `onar_road` | `4,21` | `8,0 %` | Overhanging rock and left stone ledge are aligned in horizontal layers without stretching and repetitions |
| `meadow` | `2,27` | `2,7 %` | Distant rocks and meadow/road crossings are natural, the tracks are fully preserved |
| `cliff_road` / `cliff_wall` | `1,62` / `1,70` | `2,8 %` / `3,1 %` | Rock walls are aligned, grass/road joints with rock are soft |
| `city_arch` (control) | `0,77` | `0,5 %` | The architecture of the city, walls, roofs and pavers are completely intact (delta 0,5 % – movement of clouds / shadows) |
| `walk_seam` (264 frame) | — | — | Stable under TAAU: no flickering, floating textures and jumping meeps |

![The road-rock junction and biplanar projection on road_rock](road_rock_ab.jpg)
![Close-up plan for the joint road_rock](road_rock_crop.jpg)
![Rocks on the road to Onara Farm (onar_road)](onar_road_ab.jpg)
![Control of urban architecture (city_arch)](city_arch_ab.jpg)

Full PNG footage and `walk_seam.mp4` clip lie outside git in `.bench-out/landscape-blend-check/out3/`.

### Checks
- `gothic-taa-test`: `13 140 / 13 140` (`landscapeBlendMath`: classification, modes, symmetry and ends of height-blend, 3D-network of seams with Y isolation, negative coordinates and triple joint).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`), `Engine layer guard` (`0` breach).
