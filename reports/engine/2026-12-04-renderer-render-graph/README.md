#  `Renderer` offload, time-investment pool (`TransientPool`) and lightweight `FrameGraph`

- **Date:** 2026-12-04
- **Branch:** `refactor/renderer-render-graph`
- **Goal:** close the hot file of the `Jivat/common/graphics/renderer.cpp` (2 512 strings at the threshold of 2 500), remove duplication of ~18 single-frame time `Tempest::Attachment` through reuse over non-intersecting life intervals (`TransientPool`) and enter declarative frame passages (`FrameGraph`) without changes in `lib/Tempest` and without loss of performance.

## 1. Current audit `Renderer`

Measurements by `origin/main` (2026-12-04):

- **Size of key files:**
  - `Jivat/common/graphics/renderer.cpp`: **2 512 line** (exceeds the `hotspot` `2 500` line opening threshold in `scripts/debt.toml`, blocking edits).
  - `Jivat/common/graphics/renderer_post.cpp`: **1 087 line**.
  - `Jivat/common/graphics/renderer.h`: **721 line**,  **100** handheld GPU resources (`Attachment`, `StorageImage`, `StorageBuffer`, `ZBuffer`).
- **Non-intersecting single-frame `Tempest::Attachment` (candidates for aliasing):**
  1. **Full-screen `R11G11B10UF` (`14,75 МБ` in 1440p each):**
     - `sss.temp` — only live inside `drawSkinSss` (up to `stashSceneAux`);
     - `sceneHaze` — alive `drawHaze` (after `drawReflections`);
     - `dof.output` (at `fullSz == internalSz`) - live from `drawDof` to `drawMotionBlur`/`drawBloom`/`drawTonemapping`.
     *No pool:* 3 single-handed (`44,2 МБ`). *Pooled:* 1 total investment (`14,75 МБ`, savings `29,5 МБ`).
  2. **Full-screen `RGBA16F` (`29,5 МБ` in 1440p each):**
     - `waterRefl.raw` — live in `drawSurfaceReflections` and then separately in `drawReflections`;
     - `hairOit.accum` — only live within `drawHairOit` (after `drawReflections` `drawLightFog`);
     - `motionBlur.output` (at `fullSz == internalSz`) - live from `drawMotionBlur` to `drawTonemapping`.
     *No pool:* 3 single-handed (`88,5 МБ`). *Pooled:* 1 total investment (`29,5 МБ`, savings `59,0 МБ`).
  3. **Full-screen `RG16F` (`14,75 МБ` in 1440p each):**
     - `hairOit.tau` — alive `drawHairOit`;
     - `motionBlur.velocity` — alive `drawMotionBlur`.
     *No pool:* 2 single-handed (`29,5 МБ`). *Pooled:* 1 total investment (`14,75 МБ`, savings `14,75 МБ`).
  4. **Half-hearted `RGBA16F` (`7,37 МБ` in 1440p each):**
     - `sky.cloudRaw` — alive `prepareClouds`;
     -  `drawDof`: `halfColor` (dies after `Bokeh`), `farRaw`/`nearRaw` (dies after `Fill`), `farFill`/`nearFill` (live before `Composite`).
     *No pool:* 6 investment (`44,2 МБ`). *Pooled:* 4 investments (`cloudRaw` → `halfColor` → `farFill` `14,75 МБ`).
  5. **Half `RG16F` inside `drawDof` (`halfCoc`, `dilA`, `dilB`)** and **tiles `motionBlur` (`tileMaxH`, `tileMax`, `neighborMax`)**, and **quarterly `sky.volLight` (`RGBA16F`)**:
     - All are allocated lazily (0 B VRAM when the feature is turned off) and automatically unloaded back to the driver via the `IdleEvictFrames = 120` of inactive frames for (example, after leaving the dialog with the driver DoF).
  6. **Exceptions (consciously remain constant fields `Renderer`):**
     - `sceneOpaque` / `sceneDepth` (`WorldView::setSceneImages` cache links in `SceneGlobals` to the entire frame);
     - `taa.history[2]`, `waterRefl.history[2]`, `surfaceRefl.history[2]`, `sky.cloudHistory[2]`, `ssao.history[2]` (interframe);
     - `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion`, `sceneLinear`, `zbuffer` (baseline).

## 2. Architecture and traps

1. **Compatible with Tempest (Vulkan, Metal, DX12) without editing `lib/Tempest`:**
   - Inside one command buffer `Tempest::Encoder<CommandBuffer>` track layout each `Tempest::Attachment` and he puts in the barriers `ShaderRead → ColorAttachmentWrite` when using the same thing again `Attachment&` with `Tempest::Discard`.
   - `TransientPool` stores slots in `std::deque<Slot>` (stability of links and pointers with pool growth)  RAII handhelds `ScopedAttachment` (no slot leakage at early `return`) and `endFrame()` checks `inUse == 0` and Aliasing statistics.
   - Unloading of unused slots (`IdleEvictFrames = 120`) occurs safely through `Resources::recycle(...)`, knowingly later than `Resources::MaxFramesInFlight` (≤ 3 frame).
2. **Lightweight `FrameGraph` (`common/graphics/rendergraph.{h,cpp}`, clean layer `platform`):**
   - Registers the executed frame passes (`beginFrame` / `recordPass` / `endFrame`), tracks the reading / writing of symbolic resources and the `JIVAT_RG_DUMP=1` flag prints a one-time summary of the graph of passes and exact VRAM aliasing numbers into the log (`requestedBytes`, `poolBytes`, `savedBytes`, `reuses`).
   - Includes a pure CPU model for unit tests without `RenderGraph::PoolModel`  GPU (`gothic-taa-test::renderGraphMath`).
3. **Decomposition of `renderer.cpp` (`2 512 → ~1 400` rows below the closing threshold `debt.py` `< 2 000`):**
   - `common/graphics/renderer_settings.cpp` — `setupSettings`, `toggleVsm`, `togglePathtrace`, permission/upscale parameters and `bench*` variables (~520 lines).
   - `common/graphics/renderer_reflections.cpp` — `drawGWater`, `drawSurfaceReflections`, `drawReflections`, `drawUnderwater`, `stashSceneAux`, `drawHaze` (~310 line).
   - `common/graphics/renderer_lighting.cpp` — `drawShadowMap`, `drawShadowResolve`, `drawLights`, `prepareSSAO`, `prepareIrradiance`, `readGiStats` (~260 line).

## 3. Acceptance criteria

1.  `renderGraphMath()` unit tests in `gothic-taa-test`: aliasing of non-overlapping slots, isolation of overlapping slots and different formats/sizes, RAII release, uploading after `IdleEvictFrames`, calculating byte savings and dependency checks `FrameGraph`.
2. `renderer.cpp` falls below the `2 000` strings (`debt.py check` and `engine_layers.py check` green, `engine-platform-link` and `engine-rpg-link` clean).
3. Live run on Mac Metal with `JIVAT_RG_DUMP=1` (full remastered content  DoF + MotionBlur + SSS + reflections cloud + Light in Fog + `haze`) confirms real VRAM aliasing and zero visual regression.
4. `scripts/island.sh`  Ryzen (`passed: true`, 835/835, 900 frames) `SCENARIO=load_rewind` on Mac and green CI.

## 4. Results and measurements

- ** `Renderer` decomposition (pure `platform` layer, verified `engine_layers.py`, `engine-platform-link`, `engine-rpg-link`):**
  - `Jivat/common/graphics/renderer.cpp`: **2 512 → 1 460 line** (−1 052  −41,9 %, significantly below the threshold of closing of the debt `2 000`).
  - `Jivat/common/graphics/renderer_settings.cpp`: **565 line** (`setupSettings`, `toggleVsm`, `togglePathtrace`, permissions/upscale parameters and `bench*`).
  - `Jivat/common/graphics/renderer_reflections.cpp`: **329 line** (`drawHaze`, `stashSceneAux`, `drawGWater`, `drawSurfaceReflections`, `drawReflections`, `drawUnderwater`).
  - `Jivat/common/graphics/renderer_lighting.cpp`: **256 line** (`drawShadowMap`, `drawShadowResolve`, `drawLights`, `prepareSSAO`, `prepareIrradiance`, `readGiStats`).
  - `Jivat/common/graphics/rendergraph.{h,cpp}`: **224 + 214 line** (`PoolModel`, `TransientPool`, RAII `ScopedAttachment`, `FrameGraph`).
- ** 21 Permanent Single-frame `Tempest::Attachment` Field Removed `Renderer`:** `sceneHaze`, `waterRefl.{raw,mip[0..1]}`, `sky.{volLight,cloudRaw}`, `sss.temp`, `hairOit.{accum,tau}`, `dof.{halfColor,halfCoc,nearDilateA,nearDilateB,farRaw,nearRaw,farFill,nearFill,output}`, `motionBlur.{velocity,tileMaxH,tileMax,neighborMax,output}`.
- **Unit tests:** `gothic-taa-test` (`13 481` verification, including `renderGraphMath`: aliasing, isolation of overlapping slots and formats/sizes `IdleEvictFrames = 120`, `reset`, Pass Graph and `missingDependencyCount`) and `gothic-gpuparticles-test` (`167` checks) are green.
- **Lively frozen on Mac Metal (`Apple M1 Pro`, `JIVAT_RG_DUMP=1`, `1280×720` Retina → `2560×1440` internal):**
  - Normal frame (`18` passes, `missingDeps=0`): `12` temporal queries are arranged in `8` GPU slots (`sameFrameAlias=4`),  **`65,6 MiB`** pool instead of **`116,6 MiB`** - saving **`51,0 MiB` (−43,7 %)**.
  - Full frame with DoF + MotionBlur (`19` passes, `missingDeps=0`): `21` query is packed into `14` GPU slots (`sameFrameAlias=7`),  **`97,2 MiB`** pool instead of **`176,3 MiB`** - saving **`79,1 MiB` (−44,9 %)**.
  - Visual scanning of images (DoF room and open view of Khorinis): no artifacts barriers, blinking and regression.
