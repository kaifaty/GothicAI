# Physics of their own GLB play

2026-10-20. The second step of the 2 stage is tested on Ryzen: the hero, the arrow hit surface and the moving body use a new geometry. Primary K=1,5 relatively K=1 hero stops at **19,583 cm** further from the axis the arrow hits **19,550 cm** further, the shell volume grows in **2,250001 once**. The path of physics was not needed to correct. Seven changes in Census mobility attributed to new profile, rule and CSV retained.

## Conditions and reproduction

Ryzen 3950X / RTX 3080, Vulkan, staff-window 800×600. Six physical launches were made in one of their games `BENCH_HOST=ryzen scripts/bench.sh`; launcher it uses its own `~/gothic-ai/e2e/claude-own-meshes-physics` and queue window `gq`. Separate test assembly — `~/gothic-ai/own-meshes/check-codex-own-meshes-physics/`. Content, Census and Output Paths Absolutely. The working directory of content has not changed.

```sh
python3 scripts/meshes/make_test_barrel.py "$PWD/.bench/own-mesh-physics/content-k1"
python3 scripts/meshes/make_test_barrel.py "$PWD/.bench/own-mesh-physics/content-k15" --radius-scale 1.5

BENCH_HOST=ryzen RYZEN_CLEAN_IDLE_HOURS=0 WORLD=NEWWORLD.ZEN \
  MOVABLE_VOBS=0 CHARACTER_VIRTUAL=1 GOTHIC_AI=0 \
  JIVAT_CONTENT="$PWD/.bench/own-mesh-physics/content-k1" \
  JIVAT_TEXTURES= JIVAT_FRACTURE= \
  JIVAT_CENSUS="$PWD/.bench/own-mesh-physics/example-k1-0/census.json" \
  scripts/bench.sh own-mesh-physics "$PWD/.bench/own-mesh-physics/example-k1-0"
```

The generator requires an empty catalogue. Repeat for `MOVABLE_VOBS=1` and three content options: `JIVAT_CONTENT=` without index, `content-k1`, `content-k15`; each launch is a new absolute output. K it only scales X/Z relative to the axis, maintaining height and origin. K=1 maintains the previous result of the generator. Mobility is set before the world loads; default settings have not changed. The destruction of the substituted visuals in these runs was turned off by the defense #309; the pieces were added later to the #315.

[`own-mesh-physics.bench`](../../../scripts/bench/own-mesh-physics.bench) uses a standard `NW_HARBOUR_BARREL_01`, **ZEN id 24244**, origin **(10248,6309; 326,437866; 2359,78076) cm** barrel, without transferring or creating vob. Axis half-high — **(10248,5830; 325,939880; 2359,67969) cm**. Hero and arrow start in 270 cm from the east (+X), the hero walks and pushes west (−X). This direction removes the barrel from the wall: its scalar product with the direction from the wall `(−0,25879; 0; 0,96593)` is equal to **+0,25879**.

Before measuring, `own-mesh clearance` checks positive gap and `enabled/ok` in ON. The rays go to **200 cm** outside bbox: approach and push at four altitudes **310,548 / 325,940 / 380,548 / 440,548 cm**, arrow at half height. Each beam is checked separately by physical and visible geometry. In each of the six runs **9/9 lineage** is free, **54/54** is total, the first obstacle is not found on all 200 cm.

| Content | Closest gap in ON, see | Approach: Free | Arrow: free | Push: free | Mobility |
|---|---:|---:|---:|---:|---|
| Original | 70,970772 | 4 × 200 cm | 200 cm | 4 × 200 cm | enabled / ok |
| K=1 | 70,965347 | 4 × 200 cm | 200 cm | 4 × 200 cm | enabled / ok |
| K=1,5 | **51,080559** | 4 × 200 cm | 200 cm | 4 × 200 cm | enabled / ok |

In the extended version, the `OC_SAECKE_01` bags are in **86,036278 cm**, outside the verified lines. The floor support is separated from the rest of the contacts; its depth −0,4431 cm. No circular insulation per metre is required.

Open-side camera: **(10137,3037; 485,939880; 2775,02954) cm**. In all six runs, eight corners are visible bbox, `framed=true`, `visible=true`; maximum module X/Y in NDC **0,306249 < 0,95**. All three images below are viewed: the barrel is completely in the frame.

## Stop, arrow and push

Hero goes 2500 ms with held `forward`. The test bench turns it with normal `setDirection` back to the original line at lateral deviation (`gain=0,1/см`), the same in the OFF/ON. Without this, the sloping edge of the original leads the hero along the tangent. The position and speed on the move are not corrected: they are set by the staff CharacterVirtual. Checkpoint removed **leave forward**; residual speed averaged over the last **534 ms**. Distances to the axis are horizontal, body shift is the length of change in its position after the shot and before / after the push.

| Content | OFF: stop from the axis, see | OFF: residual speed, cm/s | ON: arrow from axle, see | Half-height error, see | ON: body shift, see |  NPC contact with the body |
|---|---:|---:|---:|---:|---:|---|
| Original | **46,756580** | 0,855022 | **37,778320** | +0,351898 | **92,059746** | yes |
| K=1 | **48,335125** | 0,795725 | **39,142578** | +0,368835 | **111,221909** | yes |
| K=1,5 | **67,918045** | 0,885353 | **58,692383** | +0,611450 | **126,404274** | yes |

Maximum deviation of the hero from the direct OFF/ON: the original **2,533 / 1,011 cm**, K=1 **0,550 / 0,438 cm**, K=1,5 **0,572 / 0,438 cm**. In OFF, all three barrels are shifted to **0 cm**.  `(X,Z)` — **(−90,865; +14,775)**, **(−111,202; +2,048)**, **(−126,376; +2,631) cm** shifts: bodies move away from the wall, within the 2 m tested. The body moves freely, its trajectory is not adjusted.

Arrow is a true `ITRW_ARROW` via `World::shootArrow` with gravity; `Bullet::onWorldHit` records the actual point and ZEN id, rather than the result of a separate measuring beam. In all **6/6** launches, exactly one hit in the **24244**; radii and altitude errors in OFF and ON are the same. The arrow checks the query surface of the selected mix, the push and volume - its movable convex shell.

K=1 close to the original: stop differs in **1,579 cm**, arrow on **1,364 cm**. Increase K=1 → 1,5 add **19,583 / 19,550 cm** approximately half of the initial radius **39,143 cm**.  stop − hit difference remains near the radius of the hero capsule: **8,978 / 9,193 / 9,226 cm**. Bigger shift K=1,5 this is due to earlier contact with the same retention time; the jolt here confirms the body's work, rather than measuring mass by acceleration.

| Content | Run id, MOVABLE_VOBS=0 | Run id, MOVABLE_VOBS=1 |
|---|---|---|
| Original | `20261020T133212Z-64452` | `20261020T133505Z-72872` |
| K=1 | `20261020T133524Z-73886` | `20261020T133541Z-74401` |
| K=1,5 | `20261020T133558Z-74977` | `20261020T133615Z-75474` |

All **0** outputs, one engine cache **c65b82d0c6ac**. Local Initial Results – `.bench/own-mesh-physics/straight-{original,k1,k15}-{0,1}/`: `events.jsonl`, `census.json`, launcher Journals and Images. The pictures below are taken in ON before the shot and body movement, with one camera.

Original:

![The original barrel, id 24244](original.jpg)

Our barrel, K=1:

![Your barrel, radius 1](radius-1.jpg)

Our barrel, K=1,5:

![Your barrel, radius 1,5](radius-1.5.jpg)

## Geometry, volume and material

Static path: `Resources::loadVisualMesh` → `PackedMesh` → `ProtoMesh::Attach::shape` → `PhysicMeshShape` / `PhysicVbo`, directly from the selected geometry. Moving track: `DynamicWorld::prepareMovableVobShape` collects tops of `part.source->mesh`, builds Jolt `ConvexHullShape`; mass - volume × `materialDensity` × class multiplier. Old MRM does not load separately for physics.

All fields below are measured by **directly** from `MovableVobSnapshot`: `hull_volume_m3` — `GetVolume()` Jolt with transform determinant `material_group` is the material of the selected mix, `density_kg_m3` is the `materialDensity` call with this group. Numbers match in OFF/ON; the original volume is not recovered from the mass.

| Content | Shell volume, m³ | Group of material | Density, kg/m³ | Multiplier CSV | Mass, kg |
|---|---:|---|---:|---:|---:|
| Original | **0,451518685** | **UNDEF (0)** | **2000** | 0,03 | **27,0911198** |
| K=1 | **0,484015375** | **WOOD (3)** | **700** | 0,03 | **10,1643229** |
| K=1,5 | **1,08903515** | **WOOD (3)** | **700** | 0,03 | **22,8697395** |

Equally bbox shell K=1 on **7,197%** more because of the different profile. But its **700/2000=0,35** density is the original, so `0,484015375 × 700 × 0,03 = 10,1643229 кг` is against it `0,451518685 × 2000 × 0,03 = 27,0911198 кг`. Mass follows material of the mix; test barrel stays WOOD. K=1,5 / K=1  **2,250001**, expected by `1,5²=2,25` at constant height.  `movable-vobs.csv` and `destructible-vobs.csv` Tables save key by visual name.

## Census rule

For all **180  2 instances of = 360 strings**, the engine solutions are the same as `scripts/movable_census.py`: **0 divergence**. Support - the lower contact within 1 cm; depth >4 c leaves the thing static except for a small object on top. The large static thing on top and both ends of the deeply intersecting pair also remain static. New geometry changes real contacts, but not the rule and not the affiliation of the visual CSV.

| Peace | Samples of barrels | Mobile: original | Mobile: K=1 | Changes in mobility | Changes in cause |
|---|---:|---:|---:|---:|---:|
| NEWWORLD | 150 | 65 | 59 | 6 | 9 |
| ADDONWORLD | 27 | 4 | 3 | 1 | 1 |
| DRAGONISLAND | 3 | 2 | 2 | 0 | 0 |
| Totally | 180 | 71 | 64 | **7** | **10** |

All changes below are caused by a difference in the shell profile with the previous bbox. Depths are centimeters, a positive number means penetration. `ok` — mobility, other causes are static.

| Peace / ZEN id | Reason: Original → K=1 | Contact and depth: original → K=1 |
|---|---|---|
| NW 977 | ok → neighbour | Barrel 978: 0,492415 → 4,412445; floor 3,935418 → 4,280427 |
| NW 978 | floor → wall | Deepest contact: floor 5,455005 → wall 5,804821; floor 5,800051 |
| NW 979 | ok → floor | Paul: 3,891514 → 4,236527 |
| NW 4126 | ok → floor | Sloping floor: 1,572475 → 4,426748 |
| NW 11885 | structure → floor | `NW_HARBOUR_BARRELGROUP_01`: 19,787430 sideways 21,579884 from the bottom |
| NW 21497 | ok → neighbour | Barrel 21496: 1,906389 → 4,653804 |
| NW 22993 | floor → neighbour | Paul 8,158927 → barrel 22994 11,216105; former 6,898072 pair, new sex 8,159350 |
| NW 24210 | ok → neighbour | Tablet `DT_TABLE_V2`, id 24206: 3,508079 → 5,961391 |
| NW 25298 | ok → floor | Paul: 3,796955 → 4,028221 |
| ADDON 3114 | ok → floor | Sloping floor: 3,467505 → 4,766637 |

To correct these decisions without changing the form would be to breach the 4 cm. Errors in the implementation of the rule were not found. Previous description of the 2 stage, which promised to reassemble the visual tables when replacing, corrected: the tables remain by the name of the visual.

## Disk caches

-  `MovableVobs::shapes`, `PhysicVbo::meshShape`, `ProtoMesh`, emitters and fabric are cached only in process memory; disc cache no.
- Disk intersection is already protected by geometry: `CollisionWorld::staticTriangles()` extracts triangles of current Jolt forms. `NavMesh::geometryHash()` includes all tops, indexes, water, world, parameters and cache version 2. New form changes key, original cache doesn't fit. Existing `tests/navmesh_contract.cpp` checks for disability when vertex coordinates change; `gothic-navmesh-contract` collected and passed on Ryzen via `gq` in this run.
- No additional geometric cache that does not know about the substitution has been found, so new protection and a new case of `gothic-mesh-gltf-test` are not required. Protection of original fragments from #309 preserved; the code and cache of the fragments did not change.

## Checks

Prescribed `check.sh` from the root worktree c `MESH_CHECK_TARGETS='gothic-mesh-gltf-test gothic-navmesh-contract'`: **exit 0**, Python unittest **14/14**, `gothic-mesh-gltf-test` **2163 assertions**, `gothic-material-texture-test` **133 assertions**, `gothic-navmesh-contract` **exit 0**. All three C++ goals are assembled and run on Ryzen via `gq`. The generator covers K=1 (byte identity) K=0,5/1,5 (axis Y, origin, Normals) and Failure for 0, Negative and Infinite K prior to Creation output.

Physical test bench: **6/6** outputs 0, **54/54** free lines on both types of rays, **6/6** hits the desired ZEN id, **3/3** fixed barrels with forward held in OFF, **3/3** tremors with confirmed NPC contact in ON. Checked numbers are checked by `events.jsonl`: OFF speed <1 cm/s transverse <3 see shift ON 90–200 cm and positive reference gap.

Six `movable-census` censuses on `NEWWORLD.ZEN`, `ADDONWORLD.ZEN`, `DRAGONISLAND.ZEN` indexless and c K=1 finished **exit 0**. Reproduction: `BENCH_HOST=ryzen WORLD=<мир>.ZEN MOVABLE_VOBS=1 JIVAT_CONTENT=<абсолютный каталог или пусто> scripts/bench.sh movable-census <абсолютный output>`, then `python3 scripts/movable_census.py <output>`. Local kits — `.bench/own-mesh-physics/census-{original,k1}-{NEWWORLD,ADDONWORLD,DRAGONISLAND}/`; all **360/360** lines are consistent with Python. Changes in shape expected to change the mobility of seven barrels; correction of the rule is not required.
