# Grass and underbrush on GPU around the world and being a hero (`GrassAuto` + `GrassBend`)

Research and Design Note to Step B5 ([landscape-plan](../../../docs/landscape-plan.md), [grass-plane](../../../docs/grass-plan.md)paragraph 5 [kickback](../../../docs/graphics-plan.md#procedure-for-impact)).

## Goal

Expand the finished and accepted system of geometric GPU grass (`GrassField`, 16 bytes / grass, squares 2 m, packs ×4,  4→3→2→1, gust front, contact ray, motion vectors) with a single prescribed texture of `NW_NATURE_WALDBODEN_03.TGA`  **all natural meadows, forest litter, transition strips, swamps and dry valleys** Khorinis (`NEWWORLD`), Mine Valley (`OLDWORLD`) and Yarkendar (`ADDONWORLD`) – automatically, with profiles under each biome without clogging roads, arable land, beaches, rocks, caves and urban architecture – and add **interactive divergence of grass under the feet of the hero** with precise vectors of movement for the TAA/TAAU/Motion Blur.

## 1. Standard and numbers

Sources: [world-census NEWWORLD/OLDWORLD/ADDONWORLD](../../engine/2026-11-12-world-detail/research/world_census.md), [grass-plant](../../engine/2026-11-14-grass-system/README.md), [squatting on the big fields of live play](../../engine/2026-11-18-grass-volume/README.md),  AAA open-world (Witcher 3, Kingdom Come: Deliverance, Ghost of Tsushima, RDR2).

### What is now without grass on the census of worlds
- Now in `materials.json`, the `"grass"` field is only `NW_NATURE_WALDBODEN_03.TGA` (`196 077 м²` in `NEWWORLD`) and the rye patch is available `OWN_CROP_STAND.TGA`.
- Outside `WALDBODEN_03`, vast natural areas remain flat:
  - **Khorinis (`NEWWORLD`):** `NW_NATURE_DARKWOOD_BODEN_01` (`111 110 м²` — the entire Dark and Eastern Forest,) `NW_NATURE_WBODEN_VAR_02/03/04` (`12 332+ м²`), `NW_NATURE_WALDBODEN_TRANS_01` (`12 280 м²`), `NW_NATURE_SWEETGRASS_01` (`10 030 м²` – juicy meadows near Lobart farm, monastery and suburbs), as well as transition strips (`TRANS_KIES_WALDBODEN`, `SEESTRAND_TRANS_BODEN`, `WALDBODEN_TRANS_ACKER`, `PATH_5_TO_GROUND_TRANS`, `PATH_TO_DARKW_TRANS`).
  - **Rudnikov Valley (`OLDWORLD`):** `OW_SURFACE_GRASSSTONES_02/06` (`218 827 м²`), `OW_SURFACE_DRYGROUND_01/01A` (`25 981 м²`), `OW_FOREST_FORESTGROUND_00` (`9 841 м²`), `OW_FOREST_TRANS_*`, `OWODFLGRASS*`, `OW_SURFACE_PATHGREENSTONES_01` (`5 935 м²`), `PCODFLSWAMP01`.
  - **jorkendar (`ADDONWORLD`):** `NW_SEQ_GROUND_01/02/04_XL` (`87 580+ м²`), `NW_SEQ_NATURE_SWAMPGROUND_01_XL` (`76 525 м²`), `NW_SEQ_NATURE_GROUNDTRANS_*`.

### Biome profiles (`Grass::Biome`)

| biom | Examples of textures | `density` | `height` | `clumps` | `slope` | `edge` | `wind` | `translucency` | Characteristics |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| `Meadow` | `SWEETGRASS`, `WALDBODEN_03` (spare), `OWODFLGRASS*`, `NW_SEQ_GROUND_01/02` | `1,00` | `22 см` | `1,00` | `35°` | `150 см` | `1,05` | `0,62` | Lush meadow with stones |
| `Forest` | `DARKWOOD_BODEN*`, `DARKWOOD_TREE_QUAD`, `WBODEN_VAR*`, `OW_FOREST_FORESTGROUND*` | `0,72` | `17 см` | `0,90` | `32°` | `130 см` | `0,75` | `0,50` | Forest undergrowth: through the grass, roots, needles and ferns are read; wind quieter under the crowns |
| `Transition` | `WALDBODEN_TRANS_*`, `TRANS_KIES_WALDBODEN*`, `SEESTRAND_TRANS_BODEN*`, `PATH_*_TRANS*`, `OW_FOREST_TRANS*`, `NW_SEQ_NATURE_GROUNDTRANS*` | `0,55` | `14 см` | `0,72` | `30°` | `110 см` | `0,90` | `0,55` | Soft transitional edges to roads, pebbles, arable land and shore |
| `Swamp` | `SWAMPGROUND*`, `PCODFLSWAMP*`, `WATERFALL_MOSS*` | `0,92` | `28 см` | `1,00` | `30°` | `120 см` | `1,15` | `0,58` | Tall marsh sedge and raw moss |
| `Dry` | `OW_SURFACE_GRASSSTONES*`, `OW_SURFACE_DRYGROUND*`, `OW_SURFACE_PATHGREENSTONES*`, `NW_SEQ_GROUND_04*`, `OWODWAGRASSMISLOP` | `0,45` | `14 см` | `0,95` | `28°` | `120 см` | `0,95` | `0,48` | Rare hard rocks on dry rocky slopes of the Valley of Rudnikov and the canyon |
| `None` | Roads (`PATH_*`, `DARKWOOD_PATH_*`, `GRASSPATH`, `GRAVELPATH`), arable land (`ACKER_*`), sand/pebble/bottom (`SAND`, `WHITESAND`, `KIES_01`, `SEEBODEN`, `SEESTRAND_01`, `STREAM_GROUND`), hazard/snow/volcano/wasteland (`BURNED`, `SNOW`, `ICE`, `VOLCANO`, `WASTELAND`), rocks (`STEIN`, `FELS`, `MOUNTAIN`, `CANYONWALL`), water forest shells (`TREE`, `BRANCH`, `BUSH`, `BARK`, `LEAVE`, `GRASS_DECAL`, `GRASS_SPITZEN`)architecture (`CITY`, `HARBOUR`, `MONASTERY`, `MAYA`, `HOUSE`, `WALL`, `ROOF`), **cavern** (`S:*CAVE*`, `S:*HAUS*`, `S:*KRYPTA*`, `S:*MINE*`, `S:*DUNGEON*`, `S:*TOWER*`, `S:*CELLAR*`, `S:*TAVERNE*`, `S:*TEMPLE*`) | — | — | — | — | — | — | — | Strictly without grass |

### Interactive heroic induction (`GrassBend`)
- Radius: `75 см` over XZ (`falloff = 1 - smoothstep(14, 75, dist)`), vertical tolerance `|dy| <= 130 см` (so that the hero on the bridge or ledge does not bend the grass at the bottom).
- Radial tilt from the hero's position `dir * (falloff * 1.95)` is added to `tilt.b` in `grass.vert` (total QQ  `tilt` length is limited to `2,4` in `bladeDir`, so the blade of grass keeps its length and doesn't stretch).
-  `SceneDesc` transmits `grassBender` and `grassBenderPrev` (with zero jump on the `> 4 м`): `grass.vert` counts past position with `grassBenderPrev`, so TAA/TAAU and Motion Blur get exact vectors of motion without plumes.
- Price of GPU: ~5 ALU instructions in `grass.vert`, `0` Additional rendering calls and `0` textures.

### Budget GPU
-  [field](../../engine/2026-11-18-grass-volume/README.md#time) is even uniform `density = 1,0` on all 17 textures sushi (`349 тыс. м²`) is in `+0,83…1,45 мс`  RTX 3080 1440p (fence `#1480` — `1,5 мс`).
- With biome densities (`Forest = 0,72`, `Transition = 0,55`, `Dry = 0,45`) and without arable land (`ACKER`), the load in forests and at transitions is lower, with a more expressive picture.

## 2. Traps and how to get around them

1. **Grass in caves and houses reusing the textures of the earth (`S:TROLLCAVE04_NW_NATURE_WALDBODEN_03`):**
   - *Solution:* `Grass::isExcludedRoom(material.name)` tested **up to** cache-on texture-name `GrassField::slotOf` (So that the cave material does not poison `slotByTexture` and did not get the grass himself,) and `Landscape::init`.
2. **The discrepancy between grasses and substrate `BK_GRASS` (`grass_ground.glsl`) - a sharp ring at 48–64 m:**
   - *Solution:* one common `Grass::autoParams(const asset::Material&)` classifier is also called in `GrassField::slotOf` (grass)  `Landscape::init` ( `material.grass` → `BK_GRASS` for `grass_ground.glsl`, strictly on the landscape, never on vob/NPC).
3. **Failure of explicit `materials.json` records and tests (`gothic-material-texture-test` `grassRecords`):**
   - *Solution:* `Resources::grassParams(name)` it does not change – it still returns only an explicit record `materials.json`. `Grass::autoParams` it only works when there is no explicit record (`!params.on`). `NW_NATURE_WALDBODEN_03.TGA`  `OWN_CROP_STAND.TGA` saves its received settings from `materials.json` to 100 %.
4. **Direct joints between different grass biomes (`WALDBODEN_03` ↔ `DARKWOOD_BODEN_01` ↔ `WALDBODEN_TRANS_01`):**
   - *Code-checked (`grassborder.cpp:69-155`):* `openEdges`  `onGrass(px, pz)` tests all herbal triangles regardless of `slot`, so the grass flows from the meadow to the forest continuously without a gap at the junctions of roads (`PATH_*`, `DARKWOOD_PATH_*`) and rocks forms a soft edge (`edge` + `PastEdge = 35 см`) over the seam `LandscapeBlend`.
5. **Clean Layer (`engine_layers.py`) and Hot Files (`debt.py`):**
   - *Solution:* classifier and switches live in the new header `Jivat/common/graphics/grass/grassauto.h` (layer `platform`); the position of the hero in `WorldView::setGrassBender` transmits `World::updateLandscape` (layer `rpg` → `platform`).

## 3. Switches

- `[INTERNAL] grass=0|1|2`, `JIVAT_GRASS=0|1|2|ground` — common switch of grass (as before).
- `[INTERNAL] grassAuto=1`, `JIVAT_GRASS_AUTO=0|1` — automatic biome grass worldwide (by default `1`).
- `[INTERNAL] grassBend=1`, `JIVAT_GRASS_BEND=0|1`,  `grass bend on|off|default` booth command - interactive grass divergence around the (hero by default `1`).

## 4. Acceptance criteria

1. **CPU-test (`gothic-grass-test`):** classification of all key materials `NEWWORLD`, `OLDWORLD`, `ADDONWORLD` by 5 biomasses; strict weeding of roads, arable land `ACKER`, sand, gravel, burns, snow, rocks, water, vegetation, city, monastery and rooms `S:*CAVE*` / `S:*HAUS*`;  `JIVAT_GRASS_AUTO` operation and `JIVAT_GRASS_BEND`.
2. **Visual A/B pairs (`JIVAT_GRASS_AUTO=0` vs `1`, and `grass bend off` vs `on`) + walking clip in `newworld.zen` (`2560×1440` TAAU):**
   - **Dark Forest (`DARKWOOD_BODEN_01` + Forest Trail):** forest litter has come to life with natural undergrowth, roots and trail are read, there is no grass on the road and rocks.
   - **Meadow `SWEETGRASS_01` /crossing `WALDBODEN_TRANS_01` / `WBODEN_VAR_03`:** the flat land was previously covered with juicy grass in the tone of its texture without seam with `WALDBODEN_03`.
   - **Controlling:** onara arable land (`ACKER`), Khorinis city (`NW_CITY_*`) and cave (`S:*CAVE*`) — 0 of excess grass grass.
   - **Recognition of a hero (`grass bend` + walking clip):** high-step grass-weed loosen around the hero's legs without clipping and without tails TAAU.
3. **Platform, e2e and CI:** `gothic-grass-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh`  Ryzen, `SCENARIO=load_rewind`, `debt.py check`, `engine_layers.py check`, green CI.

## Outcome

Implemented in the `platform` (`Jivat/common/graphics/grass/grassauto.h`, connection to `grassfield.cpp`, `mesh/landscape.cpp`, `sceneglobals.*`, `shader/grass/grass.vert`, and the position of the hero from the `world.cpp`).

### Circles of inspection and correction
1. **Circle 1:**  `.zen`-data Gothic land materials (`WALDBODEN_03`, `DARKWOOD_BODEN_01`, `SWEETGRASS_01`, `WBODEN_VAR_03`) in the `wave_max_amplitude` field lie the debris of the Spacer (`1589`, `30`) when `wave_mode == NONE`. The `Grass::autoParams` test switch to `m.wave_mode != asset::WaveMode::NONE` immediately included autograss on all natural biomes fixed (in a separate test in the scalp `gothic-grass-test`).
2. **Circle 2 (adopted):** tested in `newworld.zen` (`2560×1440` TAAU on Metal, `failures=0`, 6 A/B scene + `grass bend off/on` paired shot + `walk_sweetgrass` 96 walking clip frames):

| Scene (dot) | biom | Grass `AUTO=0` → `AUTO=1` | Triangles `AUTO=1` | Observation |
|---|---|---:|---:|---|
| `darkwood` (`NW_CRYPT_01`) | `Forest` (`DARKWOOD_BODEN_01`) | `0` → `267 461` | `823 397` | The gloomy undergrowth around the crypt, tombstones and roots; stone steps, crypt and skeleton clean |
| `sweetgrass` (`NW_TROLLAREA_PATH_48`) | `Meadow` (`SWEETGRASS_01`) | `123 632` → `290 789` | `849 571` | The flat slope is covered with a juicy meadow in the tone of texture, the road and its tracks are clean, the grass-the subject is readable |
| `monastery_wood` (`NW_PATH_TO_MONASTERY_06`) | `Forest` (`WBODEN_VAR_03`) | `32 851` → `197 406` | `678 208` | Air forest undergrowth near the road to the monastery, stones and dirt road untouched |
| `bigfarm_trans` (`NW_BIGFARM_ALLEE_04`) | `Transition` (`WALDBODEN_TRANS_01`) | `287 516` → `354 322` | `779 074` | Both slopes along the road gently overgrown with transitional grass, smoothly docking with the meadow `WALDBODEN_03` |
| `ctrl_plowed` (`NW_FARM1_FIELD_01`) | Controlling (`ACKER_02`) | `407 076` → `428 340` | `1 085 314` | The land on the right is completely clean |
| `ctrl_city` (`NW_CITY_MERCHANT_PATH_09`) | Controlling (`NW_CITY_*`) | `100 189` → `100 189` | `100 209` | Exactly `0` new blades of grass on the pavement, walls and lanes of Khorinis |
| `hero_bend` + `walk_sweetgrass` (96 staff) | `GrassBend` | — | — | High bundles of the hero's boots noticeably part outwards; in the movement of the meadow under TAAU there is no flicker and plumes |

![ SWEETGRASS_01 meadow in Trolley Valley (sweetgrass)](sweetgrass_ab.jpg)
![Dark Forest at the Eastern Crypt (darkwood)](darkwood_ab.jpg)
![Forest undergrowth on the road to the monastery (monastery_wood)](monastery_wood_ab.jpg)
![The transitional edge of the road at Onara Farm (bigfarm_trans)](bigfarm_trans_ab.jpg)
![Close-up plan for weeding under hero's boots (hero_bend_crop)](hero_bend_crop.jpg)

Full PNG footage and `walk_sweetgrass.mp4` clip lie outside git in `.bench-out/worldwide-grass-check/`.

### Checks
- `gothic-grass-test`: `23 019 416` (`autoBiomes`: 5 biomes, 39 strict exemptions  `S:*CAVE*`/`S:*HAUS*` rooms, `wave_max_amplitude=1589` garbage, `wave_mode=NONE` switches and `benchBend`).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`), `Engine layer guard` (`0` breach).
