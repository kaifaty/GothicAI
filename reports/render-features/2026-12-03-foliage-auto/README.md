# Living Forests and Vegetation Around the World (`FoliageAuto`)

Date: 2026-12-03<br>
Related documents: [`docs/graphics-plan.md`](../../../docs/graphics-plan.md#procedure-for-impact) (5 ", Land and Forest")and [`docs/landscape-plan.md`](../../../docs/landscape-plan.md) (Step B5), [`reports/engine/2026-11-14-living-foliage/README.md`](../../engine/2026-11-14-living-foliage/README.md), [`reports/render-features/2026-12-02-worldwide-grass/README.md`](../2026-12-02-worldwide-grass/README.md), [`reports/render-features/2026-12-02-landscape-blend/README.md`](../2026-12-02-landscape-blend/README.md).

## 1. Purpose and problem

Across the world, Khorinis (5 774 of the tree/bushy/fern object and 38 % of the world’s mesh triangles are forest crowns) modern subsystems are already working automatically without manually remarking each texture: `GrassAuto` (grass 5 biomes) `LandscapeBlend` (earth and rock seams), `SkinSss` (skin NPC) and `RainWetness` (wet surfaces).<br>
The wind and the light of the leaves (`BK_FOLIAGE`: `WorldWind + FoliageFront`,  `prevDelta` vectors and the subsurface lumen of the sun `GBufFoliageBit` / `foliageThrough`) in `drawbuckets.cpp:517` and `direct_light.frag:288` were closed by `i.mat.foliage.on && i.mat.hasMaterialMaps()` and `orm.a > 0.5`. As a result, **100 % original and HD trees, pines, bushes, ferns, ivy and forest crowns** stood without a modern GPU wind on the front of the gust and without a golden green lumen of foliage in the counter sun.

## 2. The standard and the traps of others

- **What it looks like in life:** crown and branches sway with delay along the front of the gust of wind (`WorldWind + FoliageFront`), the ends of branches and bushes fluctuate more strongly (`6–14 см`), and the leaves on the free edge shiver at frequencies `1,3–2,6 Гц` (`2–3,5 см`). On the counter sun, a warm yellowish-green lumen passes through the leaf (`FoliageThroughTint = (0.75, 1.15, 0.32)`, `translucency = 0.42–0.64`).
- ** 1 Trap – false name matches in Gothic II database (revealed by audit of all 2 769 textures of the database):**
  - `OBJ_CITY_STREETLAMP_01/02` substring `TREE` (`S-TREE-TLAMP`);
  - `NW_NATURE_DARKWOOD_TREE_QUAD_01` — forest land ( `world_classes.py:104`), not the crown;
  - `FIRE*` contain `FIR`eh `PFLASTERSTEIN`/`MONASTERY`/`BEAST` contain `AST`;
  - `LEAF_A0..A13` — sprites leaf-fall; `NW_MISC_DUCKWEED_01` — duckweed; `NW_NATURE_GRASS_01` / `SWEETGRASS` / `OWODFLGRASS*` — land `GrassAuto`.
  - *Solution:* strict white + black `FoliageAuto::classify` classifier for 4 botanical classes (`TreeLeaf`, `Conifer`, `Bush`, `Ivy`) with full coverage of unit tests on real-world database names.
- **The trap 2 - the separation of branches from a fixed trunk and the separation of ivy from the walls:**
  - The original `.3DS` trees have trunks (`TREEBARK`) and foliage (`BRANCH`/`LEAVE`/`NEEDLE`) – separate submesh without a top `COLOR_0`. Shifting the whole brood of leaves would tear the branches off the trunk, and a strong wind on the ivy would tear it away from the stone walls.
  - *Solution:* for `FoliageAnchorAuto`, the wind amplitude is multiplied by the radial weight of the `rTip = smoothstep(10 см, 0.38*reach, length(p.xz))` barrel axis and the altitude weight of `uH` (the `r ≈ 0` and the base of the bush is stiff,)and the `Ivy` class receives a minimum roll (`wind = 0.30`) and only a slight shaking of the leaf.
- ** 3 Trap - staying under TAA/TAAU on a landscape mix (`T_LANDSCAPE`):**
  - In `vertex_process.glsl:391`, the `shOut.prevDelta` vector exists only for `LVL_OBJECT` (`T_OBJ`), and `T_LANDSCAPE` does not display it.
  - *Solution:* everything 5 774 `T_OBJ`- tree/bustle/fern get full GPUwind **precise `prevDelta`** (zero guest rooms under TAAU and Motion Blur) + moving sun shadows + lumen `GBufFoliageBit`; forest crowns in `T_LANDSCAPE` remain static in geometry and gain lumen of `GBufFoliageBit` foliage without blurring TAAU.
- ** 4 Trap – Failure of Lambert Lighting for Vanilla Textures:**
  -  `outOrm.a = 1.0` would switch the vanilla texture to PBR GGX.
  - *Solution:*  `main.frag` only writes `outOrm.b = through` and `GBufFoliageBit` flag in `outDiffuse.a` without touching it `outOrm.a`;  `direct_light.frag` allows `foliageThrough` when `(orm.a > 0.5 || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) && isGBufFoliage(diff.a)`.

## 3. Architecture and switches

- New `platform`: [`Jivat/common/graphics/foliageauto.h`](../../../Jivat/common/graphics/foliageauto.h) (`Class::{None, TreeLeaf, Conifer, Bush, Ivy}`, `classify`, `autoParams`, switch).
- `FoliageWind::AnchorAuto = 3`, `SceneDesc::viewFlags2`  `VF2_FOLIAGE_AUTO = 0x40` (bit live switching without reassembling the world!).
- `shader/materials/foliage_tree.glsl`: `foliageAutoBend` with smooth `75–120 м` attenuation, general gust front `foliageFrontAt` and exact `prevDelta` in `vertex_process.glsl`.
- `shader/materials/main.frag`  `shader/lighting/direct_light.frag`: `GBufFoliageBit` leaf lumen for vanilla, HD and PBR materials.
- Switches: `[INTERNAL] foliageAuto=1` (default `1`), `JIVAT_FOLIAGE_AUTO=0|1`, test bench command `foliage auto on|off|default`.

## 4. Acceptance procedure

1. **Contracts (`gothic-taa-test`):**  `FoliageAuto::classify` and `autoParams` testing on all real names of foliage, needles, bushes, ferns ivy and all traps (`OBJ_CITY_STREETLAMP_01`, `NW_NATURE_DARKWOOD_TREE_QUAD_01`, `NW_NATURE_TREEBARK_01`, `NW_NATURE_WALDBODEN_03`, `FIRE_COMPLETE_A0`, `NW_CITY_PFLASTERSTEIN_01`, `NW_MISC_DUCKWEED_01`), `FoliageTree::travel` check and switch priority.
2. **Live A/B-frames and clip in `NEWWORLD.ZEN` (Mac Metal):**
   - Forest/meadow in the counter sun (`foliage auto off` vs `on`): visible golden-green lumen of crowns and bushes, live movement of foliage between frames `t0` and `t0 + 600 мс` without detachment from the trunks and without a guesthouse TAAU.
   - Khorinis (architectural control): walls, houses, `STREETLAMP` lights and `PFLASTERSTEIN` pavers will not be affected.
3. **Integration:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh`  Ryzen, `SCENARIO=load_rewind` on Mac, green CI `tests`.

## Results of the audit (2026-12-03)

- **Unit tests and assembly (Mac Metal):** `gothic-taa-test` (`foliageAutoMath` +  TAA/Movement) Tests – **13 222/13 222** checks green; `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects) without layer disturbances.
- **Live wind crowns and trunk binding (`NEWWORLD.ZEN`, `16:30`, `foliage wait-gust 400`, pair of `t0` frames and `t0 + 700 мс`):**
  - The outer branches of oak and coniferous spruce sway in synchrony with the meadow grass on a common `WorldWind + FoliageFront` (`50,22 %` altered pixels at the edge of the oak crown and `39,70 %` at the tips of the spruce per 700 ms gust;  2–6 px "amplitude without" rubber rocking).
  - Tree trunks (radial anchor), tavern, road, rocks and stones - **0 px** parasitic displacement.
- **Radiation of crowns in the counter-sun and sky (`8:30`, A/B `foliage auto off` vs `on`):**
  - The illuminated leaves and forest comb behind the tavern are illuminated through `foliageThrough` (`direct_light.frag`) and `crownSkyThrough` (`ambient_light.frag`) with warm yellow-green `FoliageThroughTint`, no silhouettes and no legacy Lambert breakage.
- **City Control (Khorinis Market `NW_CITY_MERCHANT_TRADE_04`, `15:00`):**
  - Both city lanterns (`OBJ_CITY_STREETLAMP_*`), stone gates, towers, half-timbered, retail counters and paving stones - **0 false-positive** (lower 70 % of the frame is unchanged - `1,60 %` accounts only for the hero's breath and shadow shift for 500 ms).

![Crohns and meadows in the morning sun FoliageAuto](forest-backlit-on.jpg)

![Frame difference per 700 ms wind gust: crown branches and grass in motion, trunks and tavern are stationary](forest-wind-motion-diff.jpg)

![Khorinis Market Control: Lamps, Walls and Counters Without False Positives](city-control-on.jpg)
