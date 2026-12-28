# Step 2: `ClothGpu` — GPU XPBD compute fabric soluble for NPC crowd and environment

Date: 2026-12-02
Architectural framework: [docs/physics-fx-architecture.md](../../../docs/physics-fx-architecture.md#1-massive-tissue-everywhere-clothgpu--narrow-jolt-layer)

## 1. Goal

Add to the `platform` layer a single GPU XPBD compute solver and tissue renderer (`ClothGpu`)capable of simultaneously simulating the surrounding tissue (flags, etc. banners, sheds, curtains) and cloaks/floors of the NPC crowd without readback and without loading CPU/Jolt:
- **0  VRAM byte and 0 ms GPU at rest** (lazy allocation of SSBO, 0 commands in the absence of active canvases);
- **1 workgroup = 1 canvas** (to the `16 × 16 = 256` vertices in `shared memory`), single `cmd.dispatch(activeCloths, 1, 1)` decide 512 canvases (~65k per) frame in the `≤ 0,50 мс` GPU budget and `< 0,15 мс` CPU;
- **XPBD (4 step)**  structural, shear and bending limitations (red-black coloring, no racing), normal aerodynamics (`WorldWind + FoliageFront` + vortex flutter) and analytical collisions (up to 8 capsules of the skeleton NPC / pole supports + floor `floorY`);
- **full integration with render:** G-buffer with 4 variants (`MATERIAL_MAPS` × `HISTORY_OWNER`), precise vectors of motion (`prevFramePos` → `gbufMotion`) for TAA/TAAU and Motion Blur, dynamic cascading shadows (`drawShadow`), bilateral PBR shading with micro-weave fabric and workpiece for elements (`frostStiffness`, `burnMask`) for the Stage 3;
- **seamless** (55–75 m) from XPBD to light analytical wave with no visible click LOD;
- **identical execution on Vulkan (RTX) and Apple Metal (M1 Pro)** without bindless extensions and without VBO/IBO (vertex-pulling in the sample `HairRenderer`).

## 2. Number standards and traps

### Industry benchmarks (Unreal Chaos Cloth GPU, Havok Cloth, Frostbite XPBD Cloth, Macklin et al. 2016)
- **The netting of the canvas:** 80–256 vertices per element (coat NPC `9 × 12 = 108` vertices / 176 triangles; flag `10 × 14 = 140` top; tent/overhang `12 × 10 = 120` vertices). It is placed entirely in 9 KB threadgroup/shared memory (`256 × (vec4 pos + vec4 prev + float invMass)`), this allows you to maintain a high occupancy  Apple M1 Pro (32  TG mem CB) and RTX 3080/3090.
- **Stability XPBD:** at 4 stepping (`subDt ≤ 8,33 мс`) and red-black Gauss-Seidel (structural `compliance ≈ 1e-6`, shear `2e-5`, bending `0,002–0,04` depending on the type of fabric - cloth / wool / silk / icing tissue) stretch under the gravity of `-980 см/с²` remains `< 1,5%`, and a sharp reversal of NPC does not explode the grid.
- **Tissue aerodynamics:** unlike point particles, the canvas receives the main impulse on the **surface-normal**: `F_aero = ρ · dot(v_air - v, n) · n + c_drag · (v_air - v)`. With wind 2,2–5,65 m/s (`WorldWind + FoliageFront`) plus a weak transverse flutter (`8–14 Гц`) live running folds arise from the pole/shoulder to the free edge.
- **Character capsules:** 6–8 analytical capsules on `BoneRole` (`Chest`, `Pelvis`, `LeftThigh`, `RightThigh`, `LeftCalf`, `RightCalf`, `LeftUpperArm`, `RightUpperArm`) with a `1,5–2,5 см` ensures no piercing of the back and legs when running and cornering without expensive triangle-mesh collisions.

### Famous Traps and Our Solutions
1. **Fabric explosion during teleport, spawning or frame loading:** instantly transfer NPC to 5+ m, the old `prevPos` gives a huge speed.
   *Solution:* CPU-side tracks the shift of the anchor between frames; when `|Δpos| > 150 см` or the first frame, the shader sets up `FlagReset`, and initializes all the tops into the exact world resting position (`curr = prev = prevFrame = restWorld`).
2. **Gosting and lubrication of the edges of the cloaks / flags under TAAU and Motion Blur:**  `gbufMotion` TAA perceives the oscillating edge as static.
   *Solution:* `cloth_gpu_sim.comp` retain `prevFramePos` before the steps `cloth_gpu.vert` / `cloth_gpu.frag` spell `outMotion` same formula `reprojectClip + viewProjectPrev`which `hair_strand.vert` / `grass.vert`.
3. **Different sets of G buffer (`doMaterialMaps` and Q `HISTORY_OWNER`):** on the island (`scripts/island.sh`) and without PBR cards, `gbufOrm` is absent, and with `hizHistory` is added `outHistoryOwner`.
   *Solution:* 4  `cloth_gpu.frag` (`MATERIAL_MAPS` × `HISTORY_OWNER`), as in `main.frag`, plus an empty `cloth_gpu_shadow.frag` for shadows.
4. **The problem of "stick board" in bilateral triangles:** on the back of the canvas, normal should turn over, otherwise one side of the fabric is black.
   *Solution:* `RenderState::CullMode::NoCull`, smooth normals from the cross of the grid neighbors in `cloth_gpu.vert`, and a reversal normal to the camera (`dot(n, vDir) < 0.0 -> n = -n`) in `cloth_gpu.frag` (invariant to Vulkan/Metal Y-flip and mirror anchors).
5. **Recording races under restrictions in `shared memory`:** parallel solution of neighboring edges spoils the position.
   *Solution:* strict two-color (red-black) coloring by parity of the row/column index with `barrier()` between colors (8 barriers × 4 stepping in shared memory - fractions of a microsecond!).

## 3. Method of implementation in the engine

- **New layer files `platform`:**
  - `Jivat/common/graphics/clothgpu.h` — type (`Preset`: `HeroCape`, `Banner`, `Flag`, `Awning`, `Curtain`; `Desc`, `Capsule`, `Stats`),  `[INTERNAL] clothGpu=1` / `JIVAT_CLOTH_GPU=0|1` switch/ `clothgpu` test bench, clean CPU grid/attenuation/integration mirrors and capsules (for contract).
  - `Jivat/common/graphics/clothgpu.cpp` — pool-man (`MaxCloths = 512`, `MaxVerts = 65536`), `Shaders::compileClothGpuShaders(historySupported)`, `simulate(cmd, fId)`, `drawGBuffer(cmd, fId, historyOwner)`, `drawShadow(cmd, fId, layer)`.
  - Shaders in `Jivat/shader/cloth/`:
    - `cloth_gpu_common.glsl` (structures, stiffness presets, projection of capsules);
    - `cloth_gpu_sim.comp` (1 workgroup = 1 canvas, `local_size_x = 128`, `shared memory` 256 vertices 4 substep XPBD red-black, aerodynamics `WorldWind + FoliageFront`, 8 capsules + `floorY`, smooth distance fade 55–75 m);
    - `cloth_gpu.vert` (vertex-pulling from SSBO, smooth normals from grid neighbors, `outPrevStatic`/`outPrevDelta`);
    - `cloth_gpu.frag` (4 variant: `MATERIAL_MAPS` × `HISTORY_OWNER`, bilateral normal, micro-weave fabric, decorative border, sheen, `outMotion`);
    - `cloth_gpu_shadow.vert`, `cloth_gpu_shadow.frag` (dynamic shadows of fabric in the sun cascades).
- **Minimum connection points:**
  - `Shaders` (`shaders.h`, `shaders.cpp`): pipe-line `clothGpuSim`, `clothGpuDraw[4]`, `clothGpuShadow`.
  - `WorldView` (`worldview.h`, `worldview.cpp`): possession of `std::unique_ptr<ClothGpu>`, throw `simulateClothGpu`, `drawGBuffer`, `drawShadow`.
  - `Renderer` (`renderer.cpp`, `settings.cpp`):  `[INTERNAL] clothGpu=1` default, `wview.simulateClothGpu(cmd, fId)` call next to `simulateHair(cmd, fId)` (up to `GBuffer` and shadows).
  - Stand `clothgpu` in `Jivat/common/testbench_clothgpu.cpp`:
    - `clothgpu on|off|default|clear|stats`
    - `clothgpu hero [cape|silk|heavy]` — live physical cloak on the hero's back with a shoulder binding and 8 skeleton capsules (`BoneRole`), updated each tick!
    - `clothgpu banner <banner|flag|awning|curtain> [fwdCm upCm rightCm]` — flag/flag/canopy/environmental curtain;
    - `clothgpu crowd <count>` — live cloaks on the nearest NPC + finishing with canvases in the field of view (for the 150–200 stress test, the canvases in the frame are in the frame!).

## 4. Acceptance criteria

1. **Assembly and layers:** 0 errors `Gothic2Notr`, `gothic-clothgpu-test`, `engine-platform-link`, `engine-rpg-link`, 0 of new `scripts/engine_layers.py` violations, passed `scripts/debt.py check`.
2. **Unit-contract (`gothic-clothgpu-test`):**  GPU size/alignment (`static_assert`), grid and pin generation for all 5 presets, `fadeWeight(distM)` (0.55.75 m) seamless attenuation, teleport protection, capsule projection, classifier and switch priority.
3. **Visual acceptance in `newworld.zen` (2560×1440 TAAU, Mac Metal):**
   - A/B-(`clothGpu=0` vs `1`): Hero Cloak, Banner/Flag/Coverage in Khorinis with live shadows on the pavement;
   - **clip of hero running in cape** (pack of frames under TAAU): the cloak flutters behind the back, gently wraps around the shoulders / hips without piercing the body, without guesting and with a live shadow on the ground;
   - **crowd stress test (150+ canvases in frame, ~18 000 vertices / 30 000 triangles):**  FPS, `sim_us` CPU `< 0,15 мс`, 0 artifacts.
4. **Mandatory inspections PR:** `scripts/island.sh` on Ryzen (`passed: true`, `forbidden_paths: []`), e2e `SCENARIO=load_rewind`, `pytest` on the `check.py` plan and green CI `tests`.

---

## 5. Results of the audit (Mac Metal, `NEWWORLD.ZEN`, market area `NW_CITY_MERCHANT_TRADE_04`)

Full frames and run logs lie outside git in `.bench-out/cloth-gpu-check/run2`.

### Metrics (`clothgpu_stats` + contracts)

| Scenario | `enabled` | `initialized` | Canvases | Tops | Triangles | CPU `sim_us` | VRAM |
|---|---|---|---|---|---|---|---|
| Off/simple (`clothgpu off`) | `false` | `false` | `0` | `0` | `0` | `0 мкс` | `0 Б` |
| Hero + Banner + Flag + Canopy | `true` | `true` | `4` | `504` | `832` | `4–7 мкс` | `3,0 МиБ` |
| **Crowd stress (`clothgpu crowd 160`)** | `true` | `true` | **`160`** | **`21 024`** | **`34 816`** | **`10 мкс`** | **`3,0 МиБ`** |
| After cleaning (`clothgpu clear`) | `true` | `true` | `0` | `0` | `0` | `0 мкс` | `3,0 МиБ` |

- `gothic-clothgpu-test`: **105 passed, 0 failed** (GPU structure sizes 32 / 432 B, grid generation, all 3 pin mode, 55–75 attenuation curve m protection from teleport 150 cm, analytical projection on the capsule, presets and priority switches).
- `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects): pure, 0 breaches of layers (`scripts/engine_layers.py check`), 0 growth of telecommunications debt (`scripts/debt.py check`), 40/40 selected `pytest` contracts.

### Visual A/B check, cloak running, icing and 160 canvases

| Base (`clothgpu off`, 0 VRAM) | On (`hero cape` + `banner` + `flag` + `awning`) |
|---|---|
| ![OFF base](cloth_off.jpg) | ![The ON scene](cloth_on_scene.jpg) |

- **Video of the hero's running (16 frames, `hero_cape_run`)** — the cloak flutters smoothly behind the running hero, the 8 analytical bone capsules keep the canvas from penetrating the torso/legs, the animated shadow of the cloak and flag falls on the pavement, under the TAAU there is no guesting and doubling:

![Clip of the hero's run with a cloak](hero_cape_run_sheet.jpg)

| Preparedness for Stage 3: Ice (`clothgpu frost 0.85`) | Crowd stress test: 160 GPU XPBD canvases (`sim_us = 10 мкс`) |
|---|---|
| ![Ice-cloak](cloth_frosted.jpg) | ![160 square](cloth_crowd_160.jpg) |
