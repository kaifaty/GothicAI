# Tissue inspection - 18 October 2026

## Step 1

**Status: done (2026-10-18).** The user accepted the price of Mac in the −8,49% harbor (most saturated with fabric, 9 cloths). The review took the previous pairs **Mac 58,40 OFF → 58,80 ON FPS** and **Ryzen 160,73 → 143,07 FPS**, the absolute price of Ryzen around +0,7 ms at p95 physics ON **0,899 ms**;  FPS percentage limit for Ryzen removed. The calm regression is corrected by preserving the internal pitch Jolt at external 30 Hz. Assemblies Mac/Ryzen, `check-cloth` **3/3**, `check-physics`, **25→81→289** grid, calm  **5/5 + 4/4** wind, mounts and re-shooted camera returns passed. However, the new price of the corrected version on Mac: fresh **59,30 OFF → 54,27 ON FPS (−8,49%)**, p95 **0,251 / 0,898 ms**. Attempt to limit the smaller step to long canvases yielded **50,83 ON FPS (−14,28%)**, p95 **0,808 ms**, and cancelled. A fully functionally verified version of 8/16 steps is saved; this price is accepted by the user. PR [#212](https://github.com/kaifaty/GothicAI/pull/212). `main` united through `7a91fb7a`; merger Claude.

The sign replaces the regular city banner by the decision of the review. No new facilities. The cloaks and robes remain an open step 2. All videos, saves and magazines below are in `~/.local/share/gothic-ai/saves/cloth/`, but none are in git.

### Inventory

Census is based on original `Worlds.vdf`, `Worlds_Addon.vdf`, `Meshes*.vdf`, `Textures*.vdf` Gothic II: Night of the Raven. Used own extractor on the included in the repository ZenKit: [teamwork](../../../scripts/cloth/README.md). It is reading the original game resources without starting the game.  **everything 43 654 vob four worlds** tested, including MODEL, MORPH_MESH and decal; search by `flag`, `banner`, `fahne`, `sail`, `segel`, `tuch`, `wimpel`, `standart`, `tent`, `sign`, `cover`, materials and `anim_mode`. Initial geometry and textures in git not saved.

Archives are mounted with `VfsOverwriteBehavior::OLDER`, as in `Resources::loadVdfs`: new resources are given priority. The first version of the extractor mistakenly used `NEWER` and selected old resources; the following numbers and `zen_id` recalculated after correction. All **24/24 `zen_id`** OLDWORLD tissues matched the game image `~/.local/share/gothic-ai/saves/cloth/oldcamp-mac-prepare2/events.jsonl`; divergence **0**. The geometry of three tissue visuals, attachment and morph animations matched in re-extract.

Important difference from the precondition of the task: **the ship's sails and flags in the harbor, as well as the seven city banners are parts of the world mesh `MeshAndBsp`, not independent mesh-vob**. Therefore, the vob table alone does not connect the fabric of the two requested locations. Ship flags have `Material.wave_mode=3` with an amplitude of 20 cm; it's a different way than `VirtualObject.anim_mode`. Sails and city banners have `wave_mode=0`. The amplitude number in 0 does not mean animation.

| Peace | All right vob | With a blank visual | MESH/MRM | MESH/MRM with `anim_mode≠0` | Of them `anim_strength>0` |
|---|---:|---:|---:|---:|---:|
| NEWWORLD | 23 288 | 14 550 | 11 564 | 796 | 21 |
| OLDWORLD | 7 971 | 5 176 | 4 442 | 921 | 93 |
| ADDONWORLD | 10 134 | 5 918 | 4 741 | 142 | 2 |
| DRAGONISLAND | 2 261 | 869 | 506 | 83 | 0 |
| Totally | 43 654 | 26 513 | 21 253 | 1 942 | 116 |

Positive values `anim_strength` animated MESH/MRM plant-like. Therefore, selecting the fabric only by `anim_mode` would miss all suitable flags.  vob is a standalone **26 tissue objects of three visuals** (all three visuals are connected; small banner and oracle standard checked by live)test benchs: two small imperial banners, two pirate flags, 22 orc standard. The last two visuals are originally animated by `S_WINDY` morph animations, not wind vob.

In the table below, the coordinates of `(x,y,z)` are shown in centimeters; excluded visuals have one verifiable example of the world. All specimens of the selected fabric are listed below. NEW, OLD, ADDON, DRAGON they represent the four state worlds.

| Visually | Stubble | Where it stands: Peace, quantity; example `zen_id` and position | Now animated | We're taking SoftBody and why |
|---|---:|---|---|---|
| `OC_LOB_FLAG_SMALL.3DS` | 2 | OLD 2, #6367 (-11990, 1, -8966) | 0/0; motionless | Yes: independent free-hanging banner; fix top-edge. |
| `ADD_PIRATEFLAG.MMS` | 2 | ADDON 2, #2782 (-34421, -762, 21055) | 0 / 0; `S_WINDY`, 178 tops, 51 frame | Yes: flag on separate mast; fix left-hand. |
| `NW_MORPH_ORC_STANDART_01.MMS` | 22 | OLD 22, #1540 (1384, -387, -5267) | 0 / 0; `S_WINDY`, 40 tops, 51 frame | Yes, just fabric `*ORC_STANDART_FLAG*`; hard pole and skull keep collision. OFF returns the original full collision. |
| `NW_CITY_MARKETSTALL_ROOF_01.3DS` | 7 | NEW 7, #25199 (9234, 392, 4424) | 0/0 | No: a stretched canopy on a rigid frame, fixed at the edges. It's the starting point. |
| `NW_MISC_BIG_TENT_430P.3DS` | 8 | NEW 7, #6544 (80600, 5061, 26518); OLD 1, #7854 (18097, 1221, -16273) | 4×0/0, 4×1/0 | No: a tent with ropes, struts and a fixed shell; loose-cloth. |
| `OW_MISC_TENT_01.3DS` | 8 | NEW 4, #6542 (79226, 5053, 26425); OLD 4, #159 (42, -1190, -4451) | 7×0/0, 1×1/0 | No: the tent is fixed around the perimeter, the net contains racks and ropes. |
| `OW_ORCTENT_LARGE_01.3DS` | 12 | OLD 10, #157 (541, -855, 5932); ADDON 2, #6175 (-12274, -3906, 30364) | 0/0 | No: skins, struts and ropes; perimeter. |
| `OW_ORCTENT_SMALL_01.3DS` | 11 | OLD 10, #161 (5953, -616, -5461); ADDON 1, #6100 (-13840, -4012, 34592) | 0/0 | No: skins, struts and ropes; perimeter. |
| `OC_DECOROOF_V2.3DS` | 1 | NEW 1, #10994 (45014, 3113, 3087) | 0/0 | No: canopy with wooden frame and fixed roof. |
| `OC_LEATHERSTAND_V01.3DS` | 51 | NEW 19, #789 (19134, 3288, -20811); OLD 9, #638 (1797, 275, -1351); ADDON 23, #22 (-18945, -2877, -11686) | 42×0/0, 2×1/0, 7×2/0 | No: the skin is pulled over the drying frame at all edges. |
| `NW_CITY_SIGN_BOWS_01.3DS` | 1 | NEW 1, #20426 (7142, 591, -3735) | 0/0 | No: wooden shield with metal lining and bracket. |
| `NW_CITY_SIGN_HOTEL_01.3DS` | 2 | NEW 2, #21102 (7294, 591, 4022) | 0/0 | No: wooden shield with metal lining and bracket. |
| `NW_CITY_SIGN_MIXSHOP_01.3DS` | 4 | NEW 4, #20229 (11915, 1206, 2896) | 0/0 | No: wooden shield with metal lining and bracket. |
| `NW_CITY_SIGN_PUB_01.3DS` | 4 | NEW 4, #16527 (38511, 4131, -2240) | 0/0 | No: wooden shield with metal lining and bracket. |
| `NW_CITY_SIGN_SMITH_01.3DS` | 1 | NEW 1, #21107 (5521, 517, -1425) | 0/0 | No: wooden shield with metal lining and bracket. |
| `NW_MISC_SIGN_01.3DS` | 54 | NEW 54, #1348 (21918, 2901, -22752) | 0/0 | No: Wooden road sign, material `NW_CITY_WOOD_ORNAMENT_02`. |
| `ADDON_CANYONOBJECT_SIGN_01.3DS` | 1 | ADDON 1, #5713 (-2531, 47, 31530) | 0/0 | No: hard plate, thickness 2,4 cm; fabric. |
| `ADDON_MISC_FLAGMAST_01.3DS` | 1 | ADDON 1, #2780 (-34277, -867, 21035) | 0/0 | No, just a hard pole; pirate cloth - a separate MMS above. |
| `MIN_LOB_COVER_4X7M.3DS` | 1 | ADDON 1, #2266 (-32908, -1046, 12295) | 0/0 | No, boards `MOWOPLANKS01/02`; the word cover does not mean fabric. |
| `PC_SHOP_V01.3DS` | 1 | ADDON 1, #8769 (31176, -4288, 13437) | 0/0 | No: hard wooden construction of the shop, not free cloth. |

Texture of signs checked by decoding and viewing `OBJ_CITY_SIGNSALL_01.TGA`: wooden boards, metal images and rivets, without fabric fabric fabrics. **No cloth sign or independent curtain has been found in these four worlds.** According to the decision of 2026-10-18, the city banner replaces the fabric signage in the reception; no new objects added. Carpets (`NW_CITY_CARPET_01/02/03`, `DT_CARPET_ROUND_01`: 163 instance) excluded as fabric on floor. Cloaks, robes, character clothes and bed fabric are not included in the 1 step.

#### Data from self-contained anchorages vob

[Engine table](../../../Jivat/data/cloth-vobs.csv) contains a visual, a local coordinate fastening rule, 0–1 stiffness and a material mask. These are geometric rules with reference to the original mess, not the output of the attachments from the name.

Three lines of the table are active - 26 independent cloths. At the same time, only cloths within a radius of 40 m are simulated; the living test benchs reach five bodies at the Old Camp and nine on the ship.

| Visually | Geometry and anchorage | Toughness |
|---|---|---:|
| `OC_LOB_FLAG_SMALL` | Initial 8 vertices, dimensions 100×380×15 cm; top edge of `y=380`, four vertices with `x=−49,5/50,5`, `z=−13,5728/1,4272`. `y:max:1.5`. | 0,85 |
| `ADD_PIRATEFLAG` | 182 position, 91 unique, canvas 300×150 cm; left-hand `x=−150`, `y=−75…75`. `x:min:1.5`. | 0,80 |
| `NW_MORPH_ORC_STANDART_01` | The complete mix contains 338 positions and three materials. Tissue only: 50 positions / 25 unique, 64 triangle. Top edge is uneven: `y=202,039…223,720`, `x=−72,656…71,736`; `y:max:22`  10 positions / 5 unique points. They coincide with the 10 fixed positions of the original morph animation tissue; the rest of the 40 original animation moves. Tree and skull excluded by mask of material. | 0,85 |

Complete list of independent cloths:

Initial collisions: both small flags and both pirate flags have `cd_static=0`, `cd_dynamic=0`. All 22 orc standards have `cd_static=1`, `cd_dynamic=1`; all three materials, including fabric, `disable_collision=false`. The path on filters the fabric material from a copy of the original collider while preserving the rigid shaft; A simple transfer of the entire collider would have pushed the character with the fabric.

| Peace | `zen_id` | Visually | Position vob, see para |
|---|---:|---|---|
| OLDWORLD | 1540 | `NW_MORPH_ORC_STANDART_01.MMS` | (1383.80, -386.60, -5266.99) |
| OLDWORLD | 1542 | `NW_MORPH_ORC_STANDART_01.MMS` | (7072.99, -767.88, 5409.87) |
| OLDWORLD | 1544 | `NW_MORPH_ORC_STANDART_01.MMS` | (5732.96, -567.53, 1353.58) |
| OLDWORLD | 1546 | `NW_MORPH_ORC_STANDART_01.MMS` | (5575.71, -789.48, -6566.61) |
| OLDWORLD | 1548 | `NW_MORPH_ORC_STANDART_01.MMS` | (4271.29, -886.44, -7089.62) |
| OLDWORLD | 1550 | `NW_MORPH_ORC_STANDART_01.MMS` | (-2050.04, -913.16, -8713.85) |
| OLDWORLD | 1552 | `NW_MORPH_ORC_STANDART_01.MMS` | (-7136.79, -247.88, -4989.31) |
| OLDWORLD | 1554 | `NW_MORPH_ORC_STANDART_01.MMS` | (-4605.33, -575.18, 2804.18) |
| OLDWORLD | 1556 | `NW_MORPH_ORC_STANDART_01.MMS` | (-3384.84, -554.21, 4867.67) |
| OLDWORLD | 6367 | `OC_LOB_FLAG_SMALL.3DS` | (-11990.38, 0.84, -8966.09) |
| OLDWORLD | 6369 | `OC_LOB_FLAG_SMALL.3DS` | (-12334.94, -37.72, -8779.32) |
| OLDWORLD | 7603 | `NW_MORPH_ORC_STANDART_01.MMS` | (-11499.00, 148.00, -9093.00) |
| OLDWORLD | 7605 | `NW_MORPH_ORC_STANDART_01.MMS` | (-12392.11, 148.00, -8692.18) |
| OLDWORLD | 7607 | `NW_MORPH_ORC_STANDART_01.MMS` | (-12472.51, 502.52, -10452.71) |
| OLDWORLD | 7609 | `NW_MORPH_ORC_STANDART_01.MMS` | (13784.00, 825.00, -6482.00) |
| OLDWORLD | 7611 | `NW_MORPH_ORC_STANDART_01.MMS` | (14622.00, 1365.00, -13010.00) |
| OLDWORLD | 7613 | `NW_MORPH_ORC_STANDART_01.MMS` | (19210.00, 1145.00, -18632.00) |
| OLDWORLD | 7615 | `NW_MORPH_ORC_STANDART_01.MMS` | (17624.00, 1652.00, -14530.00) |
| OLDWORLD | 7617 | `NW_MORPH_ORC_STANDART_01.MMS` | (641.00, 1707.00, -12513.00) |
| OLDWORLD | 7619 | `NW_MORPH_ORC_STANDART_01.MMS` | (-23533.14, -464.70, 13888.31) |
| OLDWORLD | 7621 | `NW_MORPH_ORC_STANDART_01.MMS` | (-26408.80, -280.37, 11312.36) |
| OLDWORLD | 7623 | `NW_MORPH_ORC_STANDART_01.MMS` | (-31284.69, 640.13, 14816.28) |
| OLDWORLD | 7823 | `NW_MORPH_ORC_STANDART_01.MMS` | (21008.50, -445.18, 2238.51) |
| OLDWORLD | 7825 | `NW_MORPH_ORC_STANDART_01.MMS` | (21687.98, -430.99, 2983.54) |
| ADDONWORLD | 2782 | `ADD_PIRATEFLAG.MMS` | (-34421.27, -762.26, 21054.81) |
| ADDONWORLD | 2784 | `ADD_PIRATEFLAG.MMS` | (-37644.87, -961.40, 21677.97) |

Found a dense cluster of independent vob — OLDWORLD at the banners #6367/#6369: **five-five** silk-block 40 m from #6369 (two small banners and standards #7603/#7605/#7607). This is an assessment of initial transformations vob; the number of active bodies during live measurement depends on the position of the hero and local centers of interference.

#### Tissue in world mesh

Connected islands are obtained by triangles of material with the combination of matching positions up to 0,1 cm. The material of the city flag is also used for decorative tops, so it is impossible to consider each island a fabric.

| Peace | Materials | Stubble | Triangles | Current animation | Choice |
|---|---|---:|---:|---|---|
| NEWWORLD | `NW_CITY_FLAG_01` | 7 cloth + 7 finishing | 28 + 196 | `wave_mode=0` | Yes: Seven cloths are being removed; seven hard tops remain level. |
| NEWWORLD | `NW_SHIP_SAIL_02` | 6 sail | 996 | `wave_mode=0` | Yes: all six are curled up narrow canvases; five along the rays, sixth along the inclined stretch. The upper ridge and tied ends are fixed. |
| NEWWORLD | `NW_SHIP_FLAG_02` | 3 flag | 192 | `wave_mode=3`, 20 cm | Yes: removed in separate cloths, fastening on the edge at the mast. |
| NEWWORLD | `NW_SHIP_FLAG_01` | 1 flag | 64 | `wave_mode=3`, 20 cm | Yes: Removed into a separate cloth, fastening on the edge at the mast. |
| DRAGONISLAND | `NW_SHIP_SAIL_02` | 6 sail | 996 | `wave_mode=0` | Same ship and geometry as the harbor NEWWORLD. |
| DRAGONISLAND | `NW_SHIP_FLAG_02` | 3 flag | 192 | `wave_mode=3`, 20 cm | Same ship. |
| DRAGONISLAND | `NW_SHIP_FLAG_01` | 1 flag | 64 | `wave_mode=3`, 20 cm | Same ship. |
| OLDWORLD | `NW_ORCS_TENTWALL_03` | Tent fragment, 4 triangle | 4 | `wave_mode=0` | Fixed shell, leave the starting path. |
| ADDONWORLD | `OW_ORCS_TENTWALL_01/03` | The walls of the tents | 780 + 280 | `wave_mode=0` | Fixed shell, leave the starting path. |

Checked centers of the cloths world mesh, see; the coordinates of both ship worlds are the same:

| Place | Painting | Centre AABB, see | Unique vertices/triangles |
|---|---|---|---:|
| Town NEWWORLD | `NW_CITY_FLAG_01` №1 | (10124.7, 2245.6, 6478.1) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №2 | (10932.0, 2245.6, 5227.2) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №3 | (14350.9, 2674.2, -1067.5) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №4 | (9374.3, 2546.0, -3942.5) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №5 | (9670.6, 2546.8, -5354.9) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №6 | (8766.7, 2211.2, -6397.9) | 4 / 4 |
| Town NEWWORLD | `NW_CITY_FLAG_01` №7 | (7288.6, 2212.6, -6201.9) | 4 / 4 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №1 | (-9839.2, 1162.3, -9786.6) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №2 | (-9929.8, 4543.2, -12290.5) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №3 | (-9928.7, 2271.7, -12260.9) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №4 | (-10023.8, 2385.1, -15131.3) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №5 | (-10022.4, 4747.0, -15181.2) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_SAIL_02` №6 | (-10135.9, 2640.8, -17252.9) | 85 / 166 |
| ship NEW/DRAGON | `NW_SHIP_FLAG_02` №1 | (-9865.7, 6085.9, -11974.7) | 25 / 64 |
| ship NEW/DRAGON | `NW_SHIP_FLAG_02` №2 | (-10038.0, 4812.0, -16853.6) | 25 / 64 |
| ship NEW/DRAGON | `NW_SHIP_FLAG_02` №3 | (-10062.9, 4996.6, -16952.9) | 25 / 64 |
| ship NEW/DRAGON | `NW_SHIP_FLAG_01` №1 | (-9967.6, 6247.9, -14881.0) | 25 / 64 |

### Level geometry and subdivision

 18 solutions included in the implementation. [Table of tissue level](../../../Jivat/data/cloth-world.csv) specifies the material/texture, geometry, fastening, hardness and filter of the island. `WorldCloth::extract` separates only selected triangles to the level packaging for rendering and Jolt. The original subset retains coordinates, UV, normals, materials, `wave_mode` and polygon flags; at OFF it returns to static render and collision. When ON, the original faces are hidden and removed from a solid collision, instead of them, individual cloths are visible. The complete mess of world is not duplicated. Seven tops with the same material of the city banner are not removed.

Checking real resources with a separate CPU utility: NEWWORLD — **17 silk**,  **473 502** of the = **472 222** triangle remaining + **1 280** extracted; DRAGONISLAND — **10 silk**, **93 002 = 91 750 + 1 252**. OLDWORLD (**87 963**)  ADDONWORLD (**331 888**) does not change. Lost/Added **0** Triangles in All Four Worlds.

The city cloth has 4 starting positions, 2 upper cloth is fixed (`y:max:6`). Ship flag - 25 positions, 5 fixed on the edge at the mast (`z:min:25`). Each sail - 85 positions; fixed upper ridge in 20 cm from the support line and ends in 15 cm from the edge: **24/19/19/19/19/17** of the original mounts. Longitudinal dimensions of six folded canvases — **15,46/7,43/22,73/36,59/13,15/36,00 m**; cross-line — **1,02/1,40/2,26/2,64/1,40/1,41 m**. Previous interpretation of the sixth canvas as an unfolded triangular sail corrected by geometry.

`ClothGeometry` subdivides the original triangles with interpolation of UV, normals, color and binding to the original morph animation.  25 target edge, 100 minimum and 600 budget of unique particles; limit is chosen by the size of the canvas. New fixed peaks appear only on fixed initial ribs. Checking the rectangle 200×400 see: **289 particle**, **578 vertices** with the back, 17 mounts, maximum edge **27,9508 cm**, depth 4; UV, winding, sums and barycentric bindings passed the contract. The actual density of game cloths is recorded in the download log `cloth tessellation`. Last option: small banner **8 → 337** particles / **405** visible vertices (maximum edge **49,1172 cm**); orc **25 → 289** / **578** (**20,1261 cm**); urban **4 → 289** / **578** (**27,9508–28,2552 cm**); flags **25 → 289** / **578–600** (**43,7982–73,0069 cm**). The rolled sails retain **85 particle-like** for each, and the visible grid is subdivided to the **490–583** vertices; positions are carried by barycentric-bindings. In the version tested after the review, the ship flags additionally use the **25 → 81 particle** intermediate grid, retaining the **578–600** visible vertices and interpolated UV. The tight grid bindings refer to the intermediate physical grid. In the densest cluster, **9 body, 749 particles** instead of **1581**, was originally **2826**. Pirate flags were not checked by this latest game run.

### Realization of tissue

[Jolt SoftBody](../../../Jivat/common/physics/cloth.cpp) it is separated by `CustomUpdate` at a fixed interval **1/30 with**. Bodies are registered for possession and locking, but not added to broadphase: total Jolt does not step them repeatedly to 60 Hz. The visible meddling interpolates the previous and current physical postures each frame. Firming has `invMass=0`; free vertices receive length, bending and distance limits to the mounts. Massa- 0,35 kg/m², without double-face; particle radius - 0,5 cm, speed limit - 15 m / s. The matching positions of the seams and backs are combined with a tolerance of 0,01 cm.

Number of internal steps of fabric per 1/30 c constant: eight, for free flight of more than 6 m - sixteen. This retains the original 1/240 or 1/480 c internal step that was used in the external 60 Hz. It is independent of 1/2/4 collision steps of total Jolt: the appearance of dynamic ragdoll or debris does not change the integration of tissue. Contract of the same tissue in 1/2/4 collision steps gives a difference of posture **0 cm**. Linear attenuation - 1,5 / s, high `NW_SHIP_FLAG_01` — 0,5 / s; aerodynamic resistance - 0,8/s.

According to the user-allowed option of **fabric contact with the world is disconnected** optimization, as well as with characters and other canvases. For the Orc Standard, the measured capsule of its own pole is recorded in the fifth field `cloth-vobs.csv`; local restriction with continuous displacement check keeps free tops outside the pole. The fixed tops don't move. When ON, only the tissue material is excluded from the original standard collider; the hard pole and skull remain. When OFF returns the full original collider. The level fabric also switches exactly the original subset of render and collision facets.

[ClothVisual](../../../Jivat/common/graphics/clothvisual.cpp) transmits deformed positions and normals via `InstanceStorage` to normal raster passages, including shadows. The subdivided visible mesh retains the interpolated UV. Conservative borders and HiZ pass do not allow to cut off the curved canvas. This path is checked in a live window **Metal on Apple M1 Pro**. Experimental compute pathways RT shadow/VSM were not included; A separate MoltenVK run was not required for the selected Metal path.

The main camera transmits a copy frustum; conservative sphere of possible bending is checked with reserve **2 m**. Outside of it, native state, interpolation phase and last loaded posture are frozen, time does not accumulate. Recalculation of hidden tissue mix skipped; OFF switching and radius transition continue to be updated. The close camera can stay inside the conservative sphere even after looking away.  freeze/resume contract and final live return shot are over: the hidden main flag keeps the 930→930 counter and pose unchanged for 3 s, resumes without catching up steps.

The distance is considered in 3D from the hero to the center of the cloth. To 35 m, the weight of the simulation is equal to 1, at 35–40 m it gradually decreases; the rate of change in weight is further limited by 2/s. Away SoftBody is released. The visible pose is mixed with the exact current morph animation/shader wind, not the zero frame `S_WINDY`. At ON `wave_mode=3`, no second wind is added to the simulation; at OFF the source material and its animation is restored.

Arrows and FireBall/WindFist check the actual distance to a solid barrier or the accepted hit in NPC and transmit the tissue impulse. With accurate hit, tissue notification is performed before early exit, with the segment limited to the point of entry into the bone. The arrow does not change the trajectory, does not get stuck and does not tear the canvas. Fabric excluded from hard rays and character requests.

`[GAME] cloth=1` default; `cloth=0`  Marvin `toggle cloth` returns to the original path. The tissue state is not serialized: loading creates new bodies from rest. The format of the save has not changed. NPC, hero, water, destruction numbers, protocol and server unchanged; observer retention and camera selection only exist in the test bench.

### Wind and premises

[WorldWind](../../../Jivat/common/physics/worldwind.h) it gives one continuous function of direction, force and impulses for the world. Plants and fabrics read it with one hour; used `[ENGINE] zWindEnabled`, `zWindCycleTime`, `zWindCycleTimeVar`. The test bench change of calm and gusts is smoothed out.  `cloth=0` maintains the previous wind path of vegetation.

Shelter is defined by the volumes of real rooms from `is_sector` surfaces and BSP portals, not by a beam up. [PortalRooms](../../../Jivat/common/world/portalrooms.h) builds on the original mix before removing the tissue. The old `World::roomAt` for NPC is unchanged: its wide BSP leaves can continue the ship’s room to the sky and is not suitable as a room volume.

External sheds do not cover the fabric; there are no tissue objects under them in the census.

 `harbour-mac-v19`: **7/7** points classified correctly.  `BUG` and `KOMBUESE` cabins, town hall - inside;  XZ at height 5000 cm - outside;  `(-9929,73;4543,21;-12290,56)` top rhea is on the outside, although the old `roomAt` calls it `BUG`. **5/5 active sails and 4/4 flags get wind.** Rhea, mast and tackle are not considered ceilings.

Census checked **53 center and 2728 of the starting positions of the fabric relative to 306 room volumes**. Selected fabric inside the actual room in the four state worlds is not. No artificial flags were added to the room. Additionally, the contract checks the shutdown of the external wind indoor-callback: lateral speed in the room at calm / with an external wind **0,00597646 / 0,00314152 sm**, without accumulation of movement from the wind.

### Number of living test benchs before optimization FPS

Each journal is viewed in its entirety: the maximum `max_speed_ever_cm_s` is taken for all objects of all events, including values before the statistics reset. `recoveries=0` means that there was no emergency return from a nonnumerical state or flight. In the four final test benchs of **16/16** explicit tissue checks;  **7/7** of the premises inspections.  `*_error` errors and `pass:false` — **0**.

| Test setup | Checks | Max. mounting error, see para | Max. speed for the whole test bench, cm/s | Emergency recovery |
|---|---:|---:|---:|---:|
| harbor `harbour-mac-v19` | 6/6 | 0 | 687,916260 | 0 |
| Town `city-mac-v17` | 3/3 | 0 | 250,378922 | 0 |
| Oroch standard `orc-mac-v16` | 2/2 | 0 | 230,213852 | 0 |
| Old camp `oldcamp-mac-v18` | 5/5 | 0 | 410,419128 | 0 |

Fixtures in all cases below tolerance **0,5 cm**. Maximum speed for all four places with gusts and hits — **6,8792 m/s**; there are no simulation explosions and no elevation peaks.

#### Stilet

A single `room-wind-mac-v14` first gives 3 with gusts, then **flatly 10 flat-out**. This tests the calming of flags and sails already moving, not just a start from rest:

| Canvas | Maximum vertex speed after 10 cm/s |
|---|---:|
| `NW_SHIP_FLAG_01:1` | 1,25922704 |
| `NW_SHIP_FLAG_02:1` | 2,12349010 |
| `NW_SHIP_FLAG_02:2` | 1,93521059 |
| `NW_SHIP_FLAG_02:3` | 0,281591237 |
| `NW_SHIP_SAIL_02:2` | 0,00758551015 |
| `NW_SHIP_SAIL_02:3` | 0,0236420128 |
| `NW_SHIP_SAIL_02:4` | 0,0787958875 |
| `NW_SHIP_SAIL_02:5` | 0,0230392553 |
| `NW_SHIP_SAIL_02:6` | 2,57598233 |

In the checkpoints of the main video after 2 with preparation + 10 from calm: the city banner **0,0226296782 sm**, orc standard **0,0365050137**, the banner of the Old Camp **0,0307830144**; maximum of all five active bodies at the Old Camp **0,213626891**. The common harbour in this window is **2,50795364 sm**, a separate close-up of the main flag — **1,85919809**. The cloths hang quietly; shift to gusts seen in pair videos.

#### Hitting

The real FireBall on the main ship flag and on the banner of the Old Camp - PASS, mounting after hits 0 cm. The real arrow passes the city banner and continues to fly on **4196,06152 cm** beyond its plane; old camp — **4245,28369 cm**. `arrow_passes=1`, attachment or rupture. WindFist connected to the same processor of the passed segment with a pulse 8 m / s instead of 5 m / s y FireBall. No clash with the character is further verified by the contract.

#### Arrow and NPC – before optimization FPS

 F2 (`cceb88c6`) fix retained. `room-only-arrow-npc-ryzen` completed with exit 0: **4/4** checks - **5/5 sails and 4/4 flag** wind, two orders of boom and mount. The log contains **109** lines, `*_error` / `pass:false` **0** errors, attachment error **0 cm**, recoveries **0**.

In each case, **single** is synchronized to true `moveBullet`, the 350 segment cm per 100 ms;  `Bullet` confirmed accurate bone hit and stoppage. This is a check of one staff segment, and not consecutive hits in different frames.

| Procedure | `arrowPasses` before | Precise hit in NPC | Position of hit relative to the canvas |
|---|---|---|---|
| Fabric → NPC | 0 → 1 | PASS | 52,0834541 post-cloth |
| NPC → fabric | 1 → 1 | PASS | 87,9174805 front-facing |

F1  F3 rejected by the user's decision to change the brief; `9cbe2467` cancelled, F2 retained. `check-cloth` current version — **3/3 PASS**; new ON/OFF below are the following steps and with the F2. Fixture NPC exists only in this test bench, the code of NPC and the hero did not change.

#### Transition 40 m

`oldcamp-mac-v18`,  `cloth-oldcamp-radius.mp4` video: the hero approaches through 37,5/38,5/39,5 m, stops at the border and crosses it in both directions; camera slab-board. Event search is limited to `cloth-oldcamp-radius`, so other location prep teleportation is no substitute for the transition metric.

| Measurement | Simulation → shader | Shader → simulation |
|---|---:|---:|
| The distance of the hero when switching, cm | 4003,25513 | 3986,94507 |
| Max. offset in the switch frame, see | 0,421804637 | 0,00182841707 |
| Independent maximum on 405 vertices before/after, see | 0,421824923 | 0,0119521061 |

Activity change events exactly **2**. For independent comparison, pairs of control points were used via 100 ms; this involves natural movement between frames, not just changing the source of the pose. Footage: `oldcamp-mac-v18/cloth-radius-before-exit.png`, `cloth-radius-after-exit.png`, `cloth-radius-before-entry.png`, `cloth-radius-after-entry.png`. There's no apparent jump.

### Performance after the review: Mac and quiet Ryzen – the decision made

One observer of `densest` in NEWWORLD, 15 with warm-up and **30 regular**, without video and frame-by-frame images of the mesh in the measured window. Ryzen is launched via `scripts/bench.sh` and `gq quiet`. Mac it uses the same scenario with `BENCH_HOST=local NO_BUILD=1`; local assembly is configured with `JIVAT_ENABLE_APP_CADENCE=ON`. In both ON pairs, all **9/9** of the near cloths are visible, with a total **749** of physical particles; result not obtained by excluding cloths from the frame.

```sh
BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet WORLD=NEWWORLD.ZEN CLOTH=0 scripts/bench.sh cloth-off ~/.local/share/gothic-ai/saves/cloth/opt30-grid-off-ryzen
BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet WORLD=NEWWORLD.ZEN CLOTH=1 scripts/bench.sh cloth-on ~/.local/share/gothic-ai/saves/cloth/opt30-grid-on-ryzen
BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN CLOTH=0 scripts/bench.sh cloth-off ~/.local/share/gothic-ai/saves/cloth/opt30-grid-off-mac
BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN CLOTH=1 scripts/bench.sh cloth-on ~/.local/share/gothic-ai/saves/cloth/opt30-grid-on-mac
```

The production code between the OFF and ON of each pair did not change; Ryzen He confirmed `engine unchanged, build skipped`. All four windows — `clock=normal`, `complete=true`, `overflow=0`. p95: `ceil(0,95*N)-1`  `step_ms` from `cloth-physics.csv`, which is the same as `cloth_measure_after`. The timer covers the entire `CollisionWorld::tick`, including a new simulation and update of tissue intersections in the `finishFrame`.

| The machine | Mode | SoftBody / particle | Footage/ 30 s | Physics samples | p95 physicists, MS | FPS | Change of change FPS ON/OFF |
|---|---|---:|---:|---:|---:|---:|---:|
| Ryzen | OFF | 0 / 0 | 4822 | 4821 | 0,252395988 | 160,7333 | — |
| Ryzen | ON | 9 / 749 | 4292 | 4291 | 0,899424016 | 143,0667 | **−10,9913%: accepted** |
| Mac M1 Pro, Metal | OFF | 0 / 0 | 1752 | 3528 | 0,254624993 | 58,4000 | — |
| Mac M1 Pro, Metal | ON | 9 / 749 | 1764 | 3495 | 0,667124987 | 58,8000 | **+0,6849%: PASS** |

 FPS growth on Mac is not attributed to tissue: it is a single successive pair, the result is within the measurement variation. There's no measured fall there. On Ryzen, frame time grew with **6,2215 before 6,9897 ms**, the average of the entire step of physics is with the **0,2151 before 0,5921 ms**. This is the time of the whole frame, not a separate measurement of the cost SoftBody.

History of two audits before budget decision:

1. **30 Hz + interpolation + frustum freeze**,  1581 particle: Mac **62,60 → 59,30 FPS**, **−5,2716%**, p95 **0,236250 / 1,074500 ms**.  FPS goal not achieved.
2. **Additionally 81 particle on the ship's flag**, visible poke; removed unnecessary calculation of shader support at the weight of the simulation 1. Mac passed, Ryzen gave **−10,9913%**. This second rejection of the previous percentage criterion led to the halt of work and the preservation of the draft. The following user decision removed this blocker; final inspections were carried out after.

**Decision of the audit on the budget:** the user has received both end pairs above. Mac — the live game machine, **58,40 → 58,80 FPS**, passes through. On Ryzen at **160,73 → 143,07 FPS**, relative **−10,99%** means approximately **+0,7 smack** (according to the initial +0,768 ms);  p95 physics ON **0,899 ms** this absolute price is accepted. Previous FPS ≤5% for Ryzen Removed; stopping work on these two percent refusals is no longer required. Tissue accuracy and overall p95 limit of 2 ms physics are maintained. After the calm correction, the price of the final version is further measured lower, since the restoration of internal steps changes its work.

The previous pair `room-only-{on,off}-ryzen`: **157,9667 → 133,7000 FPS (−15,36%)**, p95 **0,417044997 / 1,51574397 ms**, 9 body / 1581 particle - initial result of the review, not current measurement.

The harbor remains the most saturated place. For 53 Census Centers, pairwise distances give maximum clicks NEW **9**, OLD **6**, ADD **2**, DRAGON **9**; any centers in the field of 40 m in pairs closer to 80 m. Harbor reaches nine, global maximum unchanged.

### Final assembly and contracts

Mac: `cmake --build Jivat/build --target Gothic2Notr --parallel 3` — **PASS**. Ryzen, in your own folder worktree through `gq quick`: `cmake --build build --target Gothic2Notr check-cloth check-physics --parallel 4` — **PASS, exit 0**. Log `final-calm-validation/final-contracts.log`; local build – `mac-build.log` in the same directory.

`check-cloth`: **3/3**, `check-physics`: **Physics contracts passed**. Ordinary fabric via 10 with calm - **0,0201723 sm**, **0 cm**, recoveries **0**, boundary **0,000172143 cm**. Pose at 1/2/4 collision steps and at different frame frequencies differs in the **0 cm**. In a second, exactly 30 of tissue steps.

New geometry contract: **25  81 physical 289 visible vertices**, fastenings **5→9→17**; UV, winding, both stages of binding and deformation transfer — PASS. It's an isolated contract; game visible grids of ship flags have 578–600 records with the reverse side, physical – 81 particle.

Four cases of the rough seven-meter flag are added: 0,5/1,5 attenuation and continuous visibility/freeze on the 2 with the s. Everyone gives **90 steps for exactly 3 with gusts**, then **300 for exactly 10 with visible calm**. Final speeds **1,87966 / 1,74921 / 1,93743 / 1,93862 sm**, fastenings 0, recoveries 0. In hidden 2 from position and all 81 native speeds are kept accurately; return dt=0 does not change the position and does not add steps. The threshold of the new synthetic test - 3 cm / s: the original version of 60 Hz / 8 stepping on this geometry gave about 2,82, the regression of 30 Hz / 8 — 4,86. The initial threshold 1 cm/s was stricter than the original material and was corrected for this comparison; old checks haven't been loosened. The existing dense long flag on 289 particles gives **5,17073 sm** at the previous tolerance of 10 cm/s.

### Cause of calm regression and final live run

Unaccepted `opt30-grid-visibility-mac` flag `NW_SHIP_FLAG_02:1` had **66,3746567 sm** after 2+10 s He saw and took steps: it is not the accumulation of hidden time.  Jolt `mNumIterations` divides external dt into internal integration steps (`SoftBodyMotionProperties.cpp`, `mSubStepDeltaTime=inDeltaTime/mNumIterations`). After changing 60→30 Hz with the previous 4/8 iterations, the internal pitch doubled;  XPBD Restrictions Response Changed on Coarse Grid. Correction - **8/16** at 30 Hz, that is, the former **1/240 / 1/480 with**. Material attenuation, 0,8 aerodynamic coefficient and speed freezing did not change; speeds are not artificially reset.

On the geometry of the present `NW_SHIP_FLAG_02:1` CPU-comparison to one scenario 3+10 distance: **60 Hz / 8: 0,384699**, **30 Hz / 8: 19,5353**, **30 Hz/ 16: 0,448697 cm/s**. This is an isolated comparative run, not a substitution of live game numbers; journal `final-calm-validation/{probe.log,baseline-material.log}`.

Finite Mac/Metal:

```sh
BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN CLOTH=1 scripts/bench.sh cloth-visibility ~/.local/share/gothic-ai/saves/cloth/final-calm-visibility-mac
```

**PASS, exit 0, 5/5 clear-cut.** All nine cloths are visible and active when checking the calm. Wind's on t=33 ms calm t=3033 ms; control t_game=13034 ms - exactly **3 gusts + 10 from calm**,  **90→390** (300 steps). Smooth scale of wind at the end **0,0000006084**.

| Canvas | Maximum vertex speed after 10 cm/s |
|---|---:|
| `NW_SHIP_FLAG_01:1` | 1,06603718 |
| `NW_SHIP_FLAG_02:1` | **0,401206821** |
| `NW_SHIP_FLAG_02:2` | 1,76644468 |
| `NW_SHIP_FLAG_02:3` | 0,233221620 |
| `NW_SHIP_SAIL_02:2` | 0,00747604715 |
| `NW_SHIP_SAIL_02:3` | 0,0343099162 |
| `NW_SHIP_SAIL_02:4` | 0,0467830189 |
| `NW_SHIP_SAIL_02:5` | 0,0185587816 |
| `NW_SHIP_SAIL_02:6` | 3,42315245 |

Maximum four flags – **1,7664 sm**, all nine cloths — **3,4232 sm**. Problem flag calmed down to **0,4012 sm**, comparable to source material; after the wind is turned off, the. After the next 10 with gusts, the wind gets **5/5 sails and 4/4 flag**. Error of fastenings for the entire run of **0 cm**, recoveries **0**, maximum speed of all vertices from the start of **651,064331 sm**, below the 1500 limit cm / s.

### Camera turn reshoot

`final-calm-visibility-mac/cloth-harbour-visibility-on.mp4`: **800×600, 30 FPS, 428 staff, 14,267 with**. The main flag is complete, without grass or walls in front of the camera. Preparation check: **288** of the initial/simulated vertices checked by hit-blocking rays **0**, `fully_framed=true`, `clear=true`. The camera distance horizontally 1600 cm. The +180° and −180° turns over 2 c retain one position, the original pitch 10,9669°, and return to the original position yaw 169,169°.

| Controlling | t_game, ms | Flag steps | Visibility |
|---|---:|---:|---|
| Before the turn | 28034 | 840 | true |
| Hidden, beginning of pause | 32167 | **930** | false |
| Hidden, via 3 s | 35167 | **930** | false |
| After the return | 37301 | 963 | true |
| Keeps moving | 42301 | 1113 | true |

Maximum displacement of 162 control entries of the main flag posture over hidden 3 s — **0 cm**. Speed is maintained **5,23972082 sm**, time is not catching up. In the first frame `visible=false→true` (36201→36234 ms) the counter is still **930→930**, interpolation offset **0,0812501 cm**;  frustum returns simulation before the canvas appears on the screen. Contact sheet, before/after footage and video are viewed: return smooth, camera returns to the same whole flag. `cloth-visibility-before.png`, `cloth-visibility-after.png`, `cloth-visibility-contact.png` lie next to the video. Old `opt30-grid-visibility-mac` video remains marked as not accepted and is not used as evidence.

### Price of the final version after correction of calm

Recovery of internal substeps increases the cost relative to the accepted pair higher, so ON is further measured on the final binary.  Ryzen is **repeat** compared to the previous OFF; the OFF path hasn't changed. For Mac, the fresh OFF is also removed: first ON, then OFF, without changing the production code between them. Windows - by 30 from normal time, the same observer `densest`, in ON nine visible active bodies/ 749 particles, without recording video and interference in the measured window.

| Machine/version | FPS OFF → ON | p95 all physics OFF/ON, MS | ON frames / physics samples | The price of the frame |
|---|---:|---:|---:|---:|
| Ryzen, finite 8/16 step | 160,7333 → **139,5000** | 0,252396 / **1,179402** | 4185 / 4184 | **+0,947 ms** |
| Mac M1 Pro, finite 8/16 step | **59,3000 → 54,2667** | **0,251417 / 0,898458** | **1628 / 3327** | **+1,564 ms** |

Ryzen: `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet WORLD=NEWWORLD.ZEN CLOTH=1 scripts/bench.sh cloth-on ~/.local/share/gothic-ai/saves/cloth/final-calm-on-ryzen` — PASS, exit 0. `complete=true`, `overflow=0`. p95 **1,179 ms ≤2 ms**. The user-accepted 160,73→143,07 / 0,899 numbers above refer to previous 4/8 substeps; the final results are not given for the same pair.

Mac: `BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN CLOTH=1 scripts/bench.sh cloth-on …/final-calm-on-mac`,  `CLOTH=0 … cloth-off …/final-calm-off-mac` – both exit 0 processes, windows `complete=true`, `overflow=0`. OFF: **1779 personnel / 3476 physics samples**.  0 code means execution of a script;  FPS limit is checked separately from the table. First new budget audit Mac — **FAIL, −8,488%**; the user took the previous pair 58,40→58,80, not these new numbers.

Second attempt: smaller step only for flybys >6 m (**16/4**, short branch left the same), `…/final-narrow-on-mac`: **1525 personnel / 30 s = 50,8333 FPS**, **2708** physics samples, p95 **0,808250 ms**, `complete=true`, `overflow=0`, exit 0. Relative to fresh OFF **−14,278%**, second **FAIL**.  p95 decline does not explain FPS decline by itself; you can't attribute the whole difference to the number of steps on these single windows. Further replays and selection are terminated according to the task rule.  16/4 is cancelled: in the 8/16 repository, for which contracts and live functional verification are fully passed above. Its re-assembly on Mac restored the executable file; mechanical checks after the stop are not started.  `gq 49ce327358d3` 's Test 16/4 Build/Contracts Application Cancelled **beforehand**, exit 143; assignments unaffected.

**It's left:** agree on new Mac price or continue optimizing after two rejections; then remove PR from the draft. The old pairs are retained, the new functionality and p95 ≤2 ms numbers are confirmed, but the FPS ≤5% loss limit for Mac is not exceeded. Old `destruction` and `m5b` never happened again: new request doesn't require it.

### Build, Regression, Saves and Switches to Optimization FPS

| Verification | Result |
|---|---|
| Extractor `scripts/cloth` | PASS: 4 world, 43 654 vob; 26 independent cloths + 27 level cloths. |
| Build `Gothic2Notr` and Contract Executable Files | PASS on Mac; final assembly of the same source code Ryzen PASS. |
| `cmake --build Jivat/build --target check-physics check-cloth --parallel 4` | PASS; physical Contracts and 3/3 Tissue Contracts. |
| `check-cloth`: integration, geometry, extraction |  0 cm; regular calm10s 0,0154071 cm/s; boundary 0,000170729 cm; 1/2/4 collision steps delta 0 cm; recoveries 0. UV/reverse facets/mountings and preservation of original triangles PASS. |
| `BENCH_HOST=ryzen scripts/bench.sh destruction …/destruction-ryzen` | PASS once: 6 full segments, 4 destruction, 4 arrows, 0 errors. |
| `scripts/ryzen.sh e2e --scenario m5b` save-in | PASS once: **14/14**, 0 failed, 35 s; `m5b-ryzen-save/launcher.log`. |
| New moving saves → a new process `cloth-reload` | PASS: `oldcamp-mac-v18/session-cloth-moving.sav`, 4 790 342 byte; **24/24** cloth from rest to the first step, speed / error of fastenings/recoveries 0; later anchors PASS. |
| Old saves → a new process `cloth-legacy-load` | PASS: `destruction-ryzen/run/save_slot_1.sav`, 9 277 540 byte; **17/17** restless. At the start `CLOTH=0` enabled=false; Marvin on=true, off=false; then ON and anchors PASS. |
| `bash -n scripts/bench.sh scripts/ryzen.sh`, `git diff --check` | PASS. |

Contracts collected explicitly before custom targets launches to avoid checking out old binary. The required `destruction` and `m5b` are executed once in this branch; then they changed their sleeves and their sleeves. Full regression and model runs were not started.

Both Cold Launches Observe the World Before the First Physical Step.  `reload-mac-final/events.jsonl` **36** strings, `legacy-mac-final/events.jsonl` **71** strings, errors 0. A new save preserve during the gusts, but loaded fabric does not receive the previous speeds or deformed postures.

### Videos, footage and saves of initial acceptance

All the way around **`~/.local/share/gothic-ai/saves/cloth/`**. Final shots viewed: the target canvas is entirely in the frame, in front of the camera there are no walls and grass. For a high ship, the observer of the test bench is held in an explicitly marked static-flight; NPC do not move. U #6367 the lower edge is already going downhill 108 the original records of the vertices are up to 43,2916 cm underground and at OFF. The camera covers the entire visible part of the earth; level geometry and the position of the banner were not corrected for the sake of shooting.

| Place/comparison | OFF | ON | Additionally |
|---|---|---|---|
| The ship | `harbour-mac-v19/cloth-harbour-off.mp4` (13,067 s) | `harbour-mac-v19/cloth-harbour-on.mp4` (13,067 s) | calm; 5/5 + 4/4 wind |
| Main ship flag | `harbour-mac-v19/cloth-harbour-flag-off.mp4` (10 s) | `harbour-mac-v19/cloth-harbour-flag-on.mp4` (15,033 s) | FireBall flag-wise |
| Upper rhea sail | `harbour-mac-v19/cloth-harbour-sail-off.mp4` (10 s) | `harbour-mac-v19/cloth-harbour-sail-on.mp4` (13,067 s) | close-up of sail No2 bottom |
| City banner | `city-mac-v17/cloth-city-off.mp4` (13,067 s) | `city-mac-v17/cloth-city-on.mp4` (19,600 s) | arch prairie |
| Oroch standard | `orc-mac-v16/cloth-orc-off.mp4` (13,067 s) | `orc-mac-v16/cloth-orc-on.mp4` (16,067 s) |  `S_WINDY` OFF vs. a tight ON simulation |
| The banner of the Old Camp | `oldcamp-mac-v18/cloth-oldcamp-off.mp4` (13,067 s) | `oldcamp-mac-v18/cloth-oldcamp-on.mp4` (21,667 s) | FireBall, arrow, radius transition |

**Orphan couple next door:** `orc-mac-v16/cloth-orc-off-left-on-right.mp4`, **13 s, 1600×600**, left OFF/right ON; first 13 both records are combined at the beginning of the segment. The canvas bends smoothly, there is no trembling and passage through the pole when viewing. Number of 289 particles vs. 25; fixation 0 cm.

Additional artifacts:

- `oldcamp-mac-v18/cloth-oldcamp-radius.mp4` (12,133) c and four `cloth-radius-{before,after}-{exit,entry}.png`.
- Four-seat catalogs — `*-off-calm.png`, `*-off-gust.png`, `*-on-calm.png`, `*-on-gust.png`; hitting — `cloth-city-after-arrow.png`, `cloth-oldcamp-after-{fireball,arrow}.png`, `cloth-harbour-flag-after-fireball.png`.
- `room-wind-mac-v14/flags-calm-10s.png`  `events.jsonl` is the exact 10 from the calm of all nine bodies.
- `oldcamp-mac-v18/session-cloth-moving.sav` — save-in-the-move; `reload-mac-final/cloth-after-cold-load.png` — cold-start.
- `destruction-ryzen/run/save_slot_1.sav` — jack-in; `legacy-mac-final/cloth-legacy-off.png`, `cloth-after-legacy-load.png` — OFF and Enable After Download.
- `destruction-ryzen/session-destruction-scattered.sav` — 10 085 516 byte; six-six `destruction-*.mp4` side-by-side.
- `room-only-{on,off}-ryzen/{appcadence.csv,appcadence.csv.json,cloth-physics.csv,events.jsonl,ryzen.log}` — pairing.
- `room-only-arrow-npc-ryzen/{events.jsonl,game.log,ryzen.log}` — fresh inspections of the wind and both orders NPC.
- `room-only-validation/{build-mac.log,check-cloth.log}` — constructing and Contracting the Current Version.
- `validation-final/{gothic-cloth-final-build.log,gothic-cloth-final-check.log,gothic-cloth-under-yard-build.log,rooms-census.csv}` — assembly, contracts, room census; each test bench has its own `events.jsonl`, `game.log`, `bench.log`.

Functional check ready for review; PR remains drafted due to new Mac FPS failures and has not merged; `scripts/ryzen.sh clean` in this worktree, you need to perform **merger Claude** so that you do not remove the assembly before the work is completed PR.

Optimization artifacts, in relation to the same `~/.local/share/gothic-ai/saves/cloth/`:

- `opt30-{off,on}-mac/{appcadence.csv,appcadence.csv.json,cloth-physics.csv,events.jsonl,game.log}` — first attempt, Mac −5,2716%.
- `opt30-off-ryzen/` — intermediate OFF before the grid decreases, not used in the final pair.
- `opt30-grid-{off,on}-{mac,ryzen}/{appcadence.csv,appcadence.csv.json,cloth-physics.csv,events.jsonl}` — four user-accepted windows before reinstating the internal steps;  Ryzen also `ryzen.log`.
- `opt30-grid-visibility-mac/{events.jsonl,cloth-harbour-visibility-on.mp4,cloth-visibility-before.png,cloth-visibility-after.png}` — first-run; videotape **not accepted**.
- `opt30-grid-validation/` — local Assembly Logs Before Last Camera Preparation Amendment.

Artifacts of the final check after correction of the calm relative to the same folder:

- `final-calm-validation/{mac-build.log,restored-build-mac.log,narrow-build-mac.log,final-contracts.log,probe.log,baseline-material.log}` — both assemblies of tested 8/16, assembly of cancelled 16/4 and comparative internal step diagnostics.
- `final-calm-visibility-mac/{events.jsonl,game.log,bench.log,cloth-harbour-visibility-on.mp4,cloth-visibility-before.png,cloth-visibility-after.png,cloth-visibility-contact.png}` — final calm, wind, mountings, freezing and camera return.
- `final-calm-on-{ryzen,mac}/{appcadence.csv,appcadence.csv.json,cloth-physics.csv,events.jsonl}` — repeating ON finite 8/16 steps;  Ryzen 's original OFF — `opt30-grid-off-ryzen`.
- `final-calm-off-mac/` — fresh OFF, `final-narrow-on-mac/` - unsuccessful trial ON 16/4; each `appcadence.csv`, `appcadence.csv.json`, `cloth-physics.csv`, `events.jsonl`, `game.log`.
