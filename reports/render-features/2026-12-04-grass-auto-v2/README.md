# GrassAuto v2 & Modern aquatic vegetation (`GrassBendField` + `GrassFlora` + `AquaticFlora`)

Date: 2026-12-04
Branch: `feat/grass-auto`
Linkage to plans: [schedule](../../../docs/graphics-plan.md), [landscape-plan](../../../docs/landscape-plan.md), [basic GrassAuto v1](../2026-12-02-worldwide-grass/README.md), [ 2 stage: rivers and waterfalls](../2026-12-03-river-flow/README.md).

## 1. Goal

Close two visual gaps left over from `GrassAuto v1` and the remaster of waterfalls/rivers, **in the pure `platform` layer with `0` B binary assets in git**:

1. **grass v2 (`GrassAuto v2`):**
   - **Multi-actor elastic retrieval with a trace (`GrassBendField`):**  `scene.grassBender` is now bending the grass around only one character instantly (NPC, the guard and the beasts are passing through the tall grass like ghosts, and the blades of grass instantly bounce upwards). Transferring the reference to the world integer GPU buffer `256×256 RGBA16F` (`32×32 м`, `12,5 см/тексель`, `grass_bend.comp`) for **hero + up to 15 of the nearest NPC and monsters** with exponential elastic reduction beyond `1,8–2,2 с`, high-altitude bridge filtration (`|root.y - footY| <= 130 см`) and precise ping pong vectors of motion for TAA/TAAU/Motion Blur.
   - **botanical grass (`GrassFlora`):** now all 5 auto biomes generate only the same type of green grass grass (`kind == 0`). Add to the same 16-byte format `Grass::Blade` three procedural botanical classes with natural clustering on `4–9 м` (spots "without confetti" and without divergence of warps on ordinary blades of grass):
     - `KindFlower = 3` — wildflowers in a muted Gothic Central European palette (romomache/nivel, buttercup, field clover/vasilek, rare poppy in meadows; lamb-window; squash; prairie-thunder-rock);
     - `KindFern = 4` — wide arc-shaped wai of forest fern with cirrus leaves and counter SSS in dark forest and swamps;
     - `KindCattail = 5` — high marsh and coastal horn/reed with velvet dark brown cob head.

2. **Modern aquatic and coastal vegetation (`AquaticFlora`):**
   - In the waterfall footage (`4_-4` Xardas `6_-5` second waterfall) against the background of modern 2.5D-water and 6-way FLIP- waterfalls sharply caught the eye of old flat vegetation 2002 year blurred acid-yellow duckweed (`NW_MISC_DUCKWEED_01`, `7 691 м²` in `NEWWORLD` + `NW_NATURE_DUCKWEED_72P/144P`), murky flat leaves of water lilies with black 1-bit border (`NW_MISC_SEEROSE_01`, `NW_NATURE_WATERLILI_*`), flat hard lotuses (`NW_MISC_SEEROSE_BLUETE_{WEISS,ROT}_01/02`) and coarse angular reed (`NW_MISC_GRASS_SPITZEN_01`, `OW_LOB_BUSH_REED_V1_*`, `OW_LOB_BUSH_WATER_V1_*`, `NW_NATURE_WATERGRASS_*`).
   - Update everything 4 aquatic flora automatically by texture/material name A (`aquaticflora.h`bits `BK2_AQUATIC_*` in `Bucket::extraFlags` growthless 160 B, `VF2_AQUATIC_FLORA = 0x400`):
     - **Floating animation and interaction (`vertex_process.glsl`, with accurate `prevPos`  TAA):** vertical pitching and inclination of duckweed / water lilies on the waves + radial turbulence from the waterfall bowls (`scene.waterfallPlunge`) + divergence of reed and duckweed when the hero enters the water (`scene.grassBender`).
     - **Procedural high-frequency PBR and silhouette cleaning (`shader/materials/aquatic_flora.glsl`):**
       - `Duckweed`: procedural multilayer micro-leafs of duckweed `5–9 мм` (Voronoi / cell ovals in world coordinates), pen dissolution of hard 1-bit edges `alphaTest`, natural swamp-emerald tone, wet gloss (`roughness 0,24..0,38`) and lumen SSS;
       - `LilyPad`: cleaning dark 1-bit edge, radial network of leaf veins, slightly raised hydrophobic edge and micro-drops of water, wax gloss (`roughness 0,16..0,28`, catches RT `SurfaceRefl` and sun) and green counter SSS;
       - `LilyFlower`: a thin vein of silk petals, a warm golden heart of stamens, wax gloss (`0,28..0,42`) and a strong sunshine (`through = 0,68`);
       - `WaterReed`: longitudinal ribbed fibers, gradient from dark wet base near water (`roughness 0,26..0,42`) to olive-golden tip (`0,58`) and lumen SSS (`0,58`).

## 2. Research: standards, traps and engine capabilities

### (AAA open-world: Ghost of Numbers Tsushima, RDR2, KCD2, Witcher 3)
- **Grass field:** world sliding card `256×256` (`32×32 м`, `12,5 см/тексель`, `RG16F/RGBA16F`) with integer shift (as in RDR2 / Horizon / Ghost of Tsushima). The radius of the human fingerprint is `65–80 см`, the elastic ascent speed is `τ ≈ 1,8–2,2 с` (the trail behind the running hero / wolf on `4–7 м` is visible, then the meadow smoothly closes).  `256×256` compute pass price on RTX 3080 — `0,008–0,012 мс` (Approved by our `RiverSim` of the same size: `0,009–0,011 мс`).
- **Proportion of grasses in grasslands and forests:** in KCD2 / Witcher 3, the wildflowers make up `3–6 %` of the number of grass grasses but assembled into `3–8 м` specie spots - the eye immediately reads a live meadow, not "colored noise", and the `discard` pixels in the frame are less `1 %`. In the forest of vayi fern - `4–7 %` knots length `30–52 см` with gentle arc slope `35–55°`.
- **Aquatic vegetation:** natural duckweed (*Lemna minor*) – a carpet of millions of `4–8 мм` oval plates with wet glare (`roughness ~0,25–0,35`) and dark water in micro-crevices; lily leaf (*Nymphaea*) - glossy wax cuticle (`roughness ~0,18–0,26`) with radial veining and soft swaying `±2 см` on the wave.

### Traps and our solutions
1. ** TAAU/Motion Blur Gosting from Elastic Restraint:** if `grass.vert` uses only the current map, the blades of grass give a zero vector of motion and smear the history.
   - *Solution:*  `bendImg[2]` (ping-pong): `grass.vert` reads `grassBendCur` (`binding = 7`) for current position and `grassBendPrev` (`binding = 8`) for `prev`, with prior `grassBendGridPrev`! When teleporting or resetting history, both slots match.
2. **Taking grass under a bridge/ledge:** 2D-A XZ map without height will force NPC on a wooden bridge to bend the grass below.
   - *Solution:*  `.a` (`RGBA16F`) channel records the world height of the last actor's legs `footY`; `grass.vert` apply bending only at `|root.y - footY| <= 130 см` (with smooth attenuation from `90` to `130 см`).
3. ** `grass_cull.comp` gap for wide flowers and ferns:** `grass_cull.comp` counts the AABB grass grass on `grassBladeWidth` (1,3 cm), and a wide vaya fern (`12–18 см`) or flower (`6–9 см`) at the edge of the screen or behind the hill may be mistakenly cut off.
   - *Solution:* we add the `KindFlower`, `KindFern`, `KindCattail` in `grass_cull.comp` precise `width` and `heightStep` (uniform function in `grass_flora.glsl` / `grass_blade.glsl`).
4. **Black 1-bit border on the water lilies (`SEEROSE_01`) and `HISTORY_DEPTH` dissynchron:**  `main.frag` `alphaTest < alphaThreshold()` is validated for `GBUFFER` and `HISTORY_DEPTH`.
   - *Solution:*  `alphaTest` procedural clarification for `Duckweed` and `LilyPad` is performed through a common function in `aquatic_flora.glsl` strictly up to `if(alphaTest < alphaThreshold()) discard;`, for `T_LANDSCAPE` / `T_OBJ` in `vertex_process.glsl` shift `aquaticDisplace` counts `pos`and `prevPos`!
5. **Preservation of `KindEar` (rye fields) purity and `debt.py` / `engine_layers.py`:**
   - `KindEar`  `grassplace.cpp` not to be touched (`!ear`); all new modules (`grassbend.*`, `grassflora.h`, `aquaticflora.h`) live in a clean layer `platform`; `World::updateLandscape` reuses the existing 16 actor fee for `RiverFlow` without a second round NPC.

## 3. Switches

- `[INTERNAL] grassBend=1`, `JIVAT_GRASS_BEND=0|1`,  `grass bend on|off|default` test bench - multi-actor elastic remining (extension of the existing key).
- `[INTERNAL] grassFlora=1`, `JIVAT_GRASS_FLORA=0|1`,  `grass flora on|off|default` test bench - wildflowers, forest ferns and swamp horn.
- `[INTERNAL] aquaticFlora=1`, `JIVAT_AQUATIC_FLORA=0|1`,  `aquatic on|off|default` test bench - modern aquatic and coastal vegetation (`VF2_AQUATIC_FLORA = 0x400`).

## 4. Acceptance criteria

1. **Unit tests:**
   - `gothic-grass-test`:  `GrassBend` (structure, grid shift, attenuation, bridge high-altitude cutoff), `GrassFlora` (determinism of flower clustering/fern/rogos, absence in `KindEar`, validity of `heightStep` and `Batch::kind`), switches.
   - `gothic-taa-test`:  `AquaticFlora` (`Duckweed`, `LilyPad`, `LilyFlower`, `WaterReed`, strict exclusions of dry walls/houses/trees/water) and `VF2_AQUATIC_FLORA = 0x400`.
2. **Visual acceptance on Ryzen RTX 3080 (1080p A/B + lively MP4- clips):**
   - **Waterfalls and Lakes (`4_-4` Xardas and `6_-5` Second Falls, `aquatic off | on` + Live clips):** the duckweed turned into a living wet carpet of small leaves with soft edges; lilies and lotuses - clear wax with veins, shine and swaying on the waves without a black 1-bit border; the reed is ribbed, with a gradient and parting when the hero passes through shallow water.
   - **Meadows and Dark Forests (`SWEETGRASS_01` / `WALDBODEN_03` / `DARKWOOD_BODEN_01`, `grass flora off | on`):** natural spots of wild flowers in meadows (without motley noise), arc-like ferns in the Dark Forest, a horn in the swamp.
   - **Multi-actor elastic recoiling (live video of walking / running hero + NPC next to you):** smooth divergence of grass under the hero and NPC with visible elastic restoration of the trail behind the `~2 с`, `0` plumes TAAU.
3. **Productivity (2560×1440 `quiet` RTX 3080, `JIVAT_GPU_PASSES=1`):**
   - `GrassBend` compute `<= 0,02 мс`  `0,000 мс` in the city (`> 0` only if grass is available);
   - the total delta `GrassFlora` + `AquaticFlora` is placed in `<= 0,35 мс`  1440p (~`100+ FPS`).
4. **Mandatory inspections PR:** `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` ( `platform`), `python3 scripts/check.py run --all`, `debt.py`, `engine_layers.py`, 4/4 green CI.

## Outcome

Implemented in the pure layer of `platform` (`0` B binary assets in git, `0` strings added to hot `world.cpp` and `renderer.cpp`, `sizeof(BucketGpu) == 160` B and `sizeof(Grass::Blade) == 16` B files unchanged):

1. **Multi-actor elastic GPU-grass retracting (`GrassBendField`):** `common/graphics/grass/grassbend.{h,cpp}` + `shader/grass/grass_bend.comp` (`256×256 RGBA16F` ping-pong, `32×32 м`, `12,5 см/тексель`, hero + up to 15 of the nearest NPC/monsters via existing `WorldView::setRiverActors`, integer net shift without swimming elastic reduction of `τ = 1,9 с` / `2,3 с`, insulation of `|root.y - footY| <= 130 см`, O(1) - `grassBendTex`/`grassBendPrevTex` sample in `grass.vert` with precise motion vectors for TAAU/Motion Blur).
2. **Botanical diversity (`GrassFlora`):** `common/graphics/grass/grassflora.h` + `shader/grass/grass_flora.glsl` ( `KindFlower = 3`, `KindFern = 4`, `KindCattail = 5`, `0,25 / 0,50 см` steps, individual batches without warp divergence on the usual grass  A/B-switch `grass flora on|off|default`, strict protection of rye fields `KindEar`).
3. **Modern water and coastal flora of water bodies (`AquaticFlora`):** `common/graphics/aquaticflora.h` + `shader/materials/aquatic_flora.glsl` (4 class `Duckweed`/`LilyPad`/`LilyFlower`/`WaterReed` packaging in  `1..3` `Bucket::extraFlags` bits without `BucketGpu` growth, flag `VF2_AQUATIC_FLORA = 0x400`, operation in PBR `MATERIAL_MAPS` and in pure vanilla mode: wave buoyancy, reaction to `waterfallPlunge`, divergence when the hero enters the water, procedural micro-leaves of duckweed *Lemna* + macro-islands of drift, radial veins and water drops on wax lilies, anti-oreol neckline alpha and wet fibrous reeds `MOWOREED`/`GRASS_SPITZEN`/`BUSH_REED`/`BUSH_WATER`).

### Visual inspection circles (1920×1080 + live MP4 clips per video RTX 3080)
- **Circle 1:** revealed that `AquaticFlora` in `main.frag` was covered only by the `MATERIAL_MAPS` branch (in pure vanilla without `materials.json` fragmentary upgrade was missed) and did not contain a texture token `MOWOREED` (`OW_LOB_BUSH_REED_V1`). Corrected to `main.frag` (both branches) and `aquaticflora.h`.
- **Circle 2:** in 1080p the ferns at the crypt and the nearby duckweed/jugs at the waterfall of Xardas looked great but `pickFlora` there were two exact errors 1) hash bit correlation (`(h >> 23) & 0x3FFu` crossed over with the survival filter `(h >> 20) & 1023u` in `grassplace.cpp`); 2) excessive shift of `>> 8` instead of `>> 16` to `floraPatchDensity`, which is why `patchA` went beyond `0..255` and turned the pockets of the meadow into a solid carpet of flowers; plus duckweed in the distance (`>8 м`) serela from the flat speculative reflection of the sky (`roughness 0,22..0,38`).
- **Circle 3 (adopted):** corrected the shift `>> 16` (fixed with the `<= 255` assert and the upper threshold `< 8 %` colors in `gothic-grass-test`), introduced an independent hash `floraCellHash`, soft organic fields of species natural diameter of the flower `4,6 см`, velvet roughness of the top of the duckweed `0,48..0,56` with macro islands of drift and the hero's race through the Lobart meadow (`meadow_bend_live.mp4`, 144 frame). All 6 scenes (`xardas_aquatic`, `xardas_lily`, `second_aquatic`, `meadow_flora`, `forest_flora`, `farm_flora`) and 3 live MP4 clips clean of artifacts and plumes TAAU.

### Productivity on the RTX 3080 (`2560×1440`, `quiet`, `JIVAT_GPU_PASSES=1`)

| Scene (`grass_v2_perf.bench`) | `GrassBend` | `Grass` | `GBuffer` | `TOTAL_GPU` p50 | GPU-FPS | Staffing |
|---|---:|---:|---:|---:|---:|---:|
| Lake Xardasa (`aquatic off`) | `0,0072 мс` | `0,0051 мс` | `0,7895 мс` | `13,857 мс` | `~72,2` | `336` |
| Lake Xardasa (`aquatic on`) | `0,0082 мс` | `0,0051 мс` | `0,9779 мс` (`+0,188`) | `13,535 мс` | `~73,9` | `370` |
| Lobart's meadow (`flora+bend off`) | `0,0000 мс` | `0,3461 мс` | `0,9032 мс` | `7,364 мс` | `~135,8` | `678` |
| Lobart's meadow (`flora+bend on`) | `0,0082 мс` | `0,3625 мс` (`+0,016`) | `0,9093 мс` | `7,368 мс` (`+0,004`) | `~135,7` | `677` |
| Controlling the Khorinis Market | `0,0113 мс` | `0,0492 мс` | `0,4198 мс` | `5,699 мс` | `~175,5` | `870` |

- `GrassBend` worth **8–11 µs** (`0,008–0,011 мс`).
- Botanical Diversity + Multi-Actor Trace in a dense meadow (`~1,45 млн` triangles) add **`+0,016 мс`** in the `Grass` and **`+0,004 мс` TOTAL GPU** (passageway within noise limits, `~136 FPS`).
- A full upgrade of duckweed, water lilies, lotuses and reeds on Lake Xardas costs **`+0,188 мс`** in `GBuffer` and `0,000 мс` outside of water bodies.

### Checks
- `gothic-grass-test`: `passed: true`, `23 020 660` checks (including `floraPatchDensity <= 255`, `<8 %` color limit, `KindEar`, `GrassBend` and switches).
- `gothic-taa-test`: `passed: true`, `13 348` checks (including `aquaticFloraMath`, `MOWOREED`, `extraFlags` packaging with `BK2_STREAM_BED` and switches).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`), `Engine layer guard` (`0` ) `debt.py check` (`0` growth), `engine_layers.py check` (`0` new violations), `scripts/check.py run --all` (`6 passed`).
