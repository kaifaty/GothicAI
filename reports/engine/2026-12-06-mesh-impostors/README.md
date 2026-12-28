# D6task 6Imposters of static buildings and objects (standalone GLB and `.clod`)

Date: 2026-12-06. Closes the last task of step D6 ([cluster-hierarchy](../2026-11-18-cluster-lod/README.md#4-challenges), [landscape-plan](../../../docs/landscape-plan.md)).

## 1. Goal

Distribute the already adopted pipeline of octahedral imposters ([`tree-impostor.md`](../2026-11-16-modern-trees/tree-impostor.md): `shader/materials/impostor.*`, `VisualObjects::prepareImpostors/drawImpostors`, `scripts/content/impostor_bake.py`) from trees on discrete `levels` to **any rigid static disturbances of their own** - buildings furniture, barrels, crates, rocks, as with a single GLB, and with the cluster graph `.clod` (D6task 5).

### Why the old way didn't work for buildings and objects

1. `meshes.json`  `"impostor"` was only used as a tail element of the array `"levels"`;  `"levels"` 's presence is off `.clod` (`resources.cpp:920`).
2. `Resources::implLoadMeshMain` (`resources.cpp:975`) imposter loaded only when `!mesh.levels.empty()`.
3. `StaticMesh::pickLevel` (`staticmesh.cpp:379`) demanded `glbs > 0`.
4. `VisualObjects::get` (`visualobjects.cpp:610`) I registered in `objectsLevels` and created `impostorShadowCmd` only when I was in the `!obj.clusterLod && !mesh.levels.empty()`.
5. `scripts/convert/clusterlodcensus.cpp:536` missed any interference with the `"impostor"` field during assembly `.clod`.
6. `scripts/content/impostor_bake.py`  `record['levels']` required, and `scripts/content/building_set.py compose` did not tolerate DDS imposter atlases when composing sets.

## 2. Method and solution

1. ** `meshes.json` (format reversely compatible).**
   - For `"levels"` interferences, the format is the same: the imposter is the last element of `"levels"` with `px < levels[-1].px`.
   - For single GLB and `.clod` mesh without `"levels"`, an upper-level field is added:
     ```json
     "OWN_PROP": {
       "glb": "own-prop/model.glb",
       "impostor": {
         "albedo": "own-prop/model.impostor-albedo-<hash16>.dds",
         "surface": "own-prop/model.impostor-surface-<hash16>.dds",
         "orm": "own-prop/model.impostor-orm-<hash16>.dds",
         "px": 48
       }
     }
     ```
   - The simultaneous presence of `"levels"` and upper-level `"impostor"` rejects a single-line top-level imposter in the log (discrete levels continue to work).
   - `implLoadMeshImpostor` checks the same material limitations as the baker (additionally rejects `window` to ensure that nighttime glowing windows do not lose their glow).
2. **Level selection and switching of `.clod`   imposter.**
   - `StaticMesh::pickLevel`  `levels.empty()` and `impostor.px > 0` use the `px[0] = impostor.px` threshold hysteresis ×1,1 (`{0, 0}` — 3D / `.clod`, `{1, 0}` – imposter).
   - `VisualObjects::get` registers static objects with `mesh.levels.empty() && mesh.impostor.px > 0` (as normal objects so `obj.clusterLod`) in `objectsLevels` and reserve `impostorShadowCmd` (`shadowOnly=true`by the number of clusters `obj.clusterCount` for `.clod`).
   - V `preFrameUpdateLevels()` when entering the imposter `.clod` switch `commandId` all `obj.clusterCount` clusters on `obj.impostorShadowCmd` (`pMain=nullptr`, `pHiZ=nullptr`, `pShadow`/`pVsm` active); the main G buffer receives one instantaneous card (2 triangle) on the all multi-material object (`obj.levelSub == 0`) and shadows and `RtScene` (BLAS) retain 3D geometry.
   - When `setAsGhost` is changed, `obj.level` is reset so that when the ghost returns, the clusters synchronize purely.
   - The old switches: `JIVAT_IMPOSTORS=0`, `[INTERNAL] impostors=0`, test bench commands `impostor force|off|auto`.
3. **Content Tools and Converter.**
   - `scripts/convert/clusterlodcensus.cpp` (`cook-mesh-lod`, `cluster-lod-census`) builds `.clod` for top-level `"impostor"` interstitials, skipping only discrete interstitials `"levels"`.
   - `scripts/content/impostor_bake.py` supports `"levels"` -free mixes (writes top-level `"impostor"`, takes optional `--source <glb>`, multiple visuals in one run, and checks for no simlinks on indexes, lock file, and atlases before reading/write on the `SECURITY.md`).
   - `scripts/content/building_set.py compose` carryover DDS-atlases of imposters (and from the top level `"impostor"`and `"levels"`) together with GLB and `.clod`.

## 3. Acceptance criteria

- ** C++ (CPU + GPU contracts without Gothic base):** `gothic-mesh-impostor-test` (`check-mesh-impostor`) checks the loading of the upper-level `"impostor"` for single GLB and `.clod`,  `pickLevel` hysteresis without `levels`, `rtSlice` 0 level retention, `JIVAT_IMPOSTORS=0`, independence from `JIVAT_MESH_LEVELS=0` and `JIVAT_CLUSTER_LOD=0`, deviation of conflict with `"levels"`, transparent/window material and broken fields/atlases without breaking the interference itself; regime `--gpu` confirms the switch 3D / `.clod` imposter card in `Off`, `Force` and `Auto` (far → imposter, back close → 3D) on the real world `WorldView` + `Renderer` (Apple Metal / Vulkan).
- **Build `.clod` + imposter:** `content-convert cook-mesh-lod`  `cluster-lod-census --meshes` builds and accounts for `.clod` for top-level interference `"impostor"`.
- **Tests Python:** `scripts/content/test_fir_set.py` and `scripts/content/test_building_set.py` check baking without `levels` (idempotence, stripping of old atlases, refusal on simlinks, multi-material object) and transfer of atlases to the `compose`.
- **Live check on Mac Metal:** baking real-life props `working-43` (single GLB `NW_HARBOUR_CRATEPILE_01` and  `.clod` `NW_HARBOUR_CANON_01`)multi-material, collect `.clod` via `content-convert cook-mesh-lod`, render the paired frames of "3D / `.clod` | Imposter" on Metal near and at the threshold distance (~48 px).

## 4. Results of the audits

1. **Auto contract C++ (`gothic-mesh-impostor-test`, Apple M1 Pro / Metal):**
   - `check-mesh-impostor` (without GPU and Gothic)base: `46` base contract checks + `19` `--check-switch impostors-off` (`JIVAT_IMPOSTORS=0` disables imposter  `.clod`) + `19` `--check-switch levels-off` (`JIVAT_MESH_LEVELS=0` does not interfere with the upper level imposter and `.clod`) — **84/84 PASS**.
   - `gothic-mesh-impostor-test --gpu` (Apple Metal, `WorldView` + `Renderer`): **57/57 PASS**.
     -  `OWN_WIN_PROP` window/emission material rejects imposter with preservation `.clod` (`28 clusters`).
     - `.clod`- `OWN_PROP`: the center of the frame `3d=(64,44,30)` (`green=0`), `force=(81,176,87)` (`green=9216/9216`), `far_auto=(81,175,89)` (`green=1024/1024` on `z=1600`), return `back=(64,43,30)` (`green=10`).
     - Single GLB `OWN_STANDALONE`: `3d=0`, `force=9216`, `far_auto=1024`, `back=0`.
2. **Converter and Python tests:**
   - `scripts/content/test_fir_set.py` + `scripts/content/test_building_set.py`: **38 passed, 1 skipped** (including `test_baking_standalone_prop_writes_top_level_impostor_and_refuses_symlinks` and `test_compose_carries_top_level_impostor_atlases`).
   - `content-convert --self-test`: **passed**.
3. **Real remastered props from `working-43` (Mac Metal):**
   - Single-team baking (`scripts/content/impostor_bake.py <staging> NW_HARBOUR_CRATEPILE_01 NW_HARBOUR_CANON_01 --px 48`): `71,5 с` for both subjects (`~35,7 с/проп`, 144 foreshortening, `1536×1536` DXT5, 5 mips, `"mode": "top-level"`).
   - `content-convert cook-mesh-lod` + `cluster-lod-census --meshes` top-level `meshes.json`  `"impostor"`: `2 mesh LOD graphs cooked, 0 ineligible, 0 invalid`.
     - `NW_HARBOUR_CRATEPILE_01`: `3 216`  1 impart, `levels=1` (single GLB → 1 imposter card below `48 px`).
     - `NW_HARBOUR_CANON_01`: `1 672` triug. (`L1 = 1 018`), 2 submixture (iron + wood), `71` cluster `.clod` → both submixtures are replaced by 1 imposter card below `48 px`.
   - Live rendering Metal (`gothic-mesh-impostor-test --render-pair`near and on the threshold `~48 px`full material in `.bench-out/d6-mesh-impostors/`):

![Comparison of 3D / .clod and octahedral imposter on Apple Metal](comparison.jpg)

   - **Monitoring of the choice of threshold `px`:** in close-up footage (`~200 px`, column 2) there is a slight rupture at rigid boxed corners 3-framework depth-parallax blenda (octahedron `12×12`), whereas at the target distance `≤ 48 px` (3–4 columns, even with ×2,7 magnification) the silhouette, lighting, tone and both materials of the gun coincide with the silhouette of the silhouette, the lighting, the tone and the silhouette of the gun 3D. Recommended threshold for mass baking: `24–36 px` for small angular props and `48–64 px` for medium and large buildings.
