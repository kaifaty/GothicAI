# Stage 1 (rivers and waterfalls) – Modern realistic waterfalls: physical flow, bowl of impact, volume mist and wet zone of water dust

Date of study: 2026-12-02<br>
Branch: `feat/waterfalls`<br>
Related plans: [modern-level graphics](../../../docs/graphics-plan.md), [waterside](../2026-12-02-water-shoreline/README.md), [wet-surfaces](../2026-12-01-wet-pom/README.md)

---

## 1. How it looks and works standard (with numbers)

1. **Falling jet (Waterfall Curtain):**
   - Rate of water fall: **`4–9 м/с`** (visually accelerating from crest to foot; at the crest itself, the water is denser and smoother, below it breaks down into vertically stretched foam threads and "veils" with lumens of translucent water).
   - **Crest (Lip / Crest):** where the bed breaks over the edge of the rock (`|N.y| ≈ 0,45..0,95`), a turbulent white cap of aerated water is formed, hiding a hard junction with the river / rock on top.
   - **The edge of the jet:** on the lateral boundaries, the thickness of the water curtain tends to zero - refracted rock after stream is visible, there is "no sharp cut cardboard".
   - **Light:**
     - mirror-like GGX-glare of the sun on wet jets (`F0 = 0,02`, `roughness ≈ 0,12..0,28`);
     - **subsurface (SSS / wrap-scattering)** through thin aerated (water soft cool aquamarine-milk glow in the counter sun);
     - soft, not "concrete" shading from VSM (water scatters light from the inside, so the sharp black shadow of the tree on the stream looks artificially - the shadow is softened by volumetric scattering).
2. **Bowl of impact (Plunge Pool):**
   - At the point where water falls into the lake (`0..2,5 м` in height, `2–6 м` in radius), the impact energy raises boiling white foam, splashes and water-spraying impact rings.
   - No hard polygonal "pat" at the junction with the surface of the lake: the foam dissolves in depth (`soft depth fade`) and on a lace mask.
3. **Water fog and splashes (Mist & Spray):**
   - Clouds of fine water dust (`3–9 м` wide and `2–6 м` high above the bowl) slowly club and rise up and down (`0,4–1,2 м/с`), plus faster translucent splashes of splashes (`1,5–3 м/с`).
   - The fog gently flows around the rocks, the surface of the lake and hero (`depth fade 80..180 см`), is illuminated by the sun with the Henyi-Greenstein direct scattering phase (`g ≈ 0,62`), the shadow of VSM and the sky - at night it is dark, with barely noticeable lunar glow, without glow.
4. **Wet zone of water dust on rocks:**
   - Rocks, boulders and moss within the **`6–10 м`** radius from the jet and bowl are constantly wet even on a clear sunny day: porous darkening (~40–50 %), low roughness (`0,16..0,28`), sun glare and RT reflections in the sky `WetSurfaces`.

---

## 2. How the industry decides and what are the traps

| The Trap (RDR2 / God of War / UE5 / GDC *RiME*) | How do we get around Jivat |
|---|---|
| Waterfalls in Gothic 2 are painted as `Solid` ( `material.cpp:50` directly forced `Solid` for `OWODWFALL_WATERFALL_01`), hence the hard cardboard edges and "concrete" shadow | Classify all waterfall materials by texture (`Waterfalls::classify`: `Body`, `HitSurface`, `StoneSplash`) and translate `Body` (except for `*_COLLISION`) in `Material::Transparent` (`FORWARD` pass `drawTranslucent`), at `VF2_WATERFALLS = 0`, we keep the exact legacy rollback (`alpha = 1`). |
| When `Body` is transferred from `Solid` to `Transparent`, the RT reflection of the waterfall disappears in the lake at its foot (`RtScene::isSupported` discards `Transparent`) | We clearly leave `mat.isWaterfallBody()` in `RtScene::isSupported` with `CM_Transparent` and `RtInstanceFlags::Opaque`: RT water reflection (`water_reflection.frag`,  `CM_Opaque \| CM_Transparent`) masks continue to reflect the waterfall in the lake, while `WetSurfaces` (`CM_Opaque`) does not see a solid roof in the stream. |
| One scrolling layer of texture looks like "a lead pipeline" | Double-layer vertical flow + stretched procedural noise (fast core + slower vortexes with turbulent curvature in time and world coordinates) + refraction of the real background (`sceneColor` + `gbufferDepth`). |
| " `OWODWFALL_HITSURFACE_A0` flat cushion and `OWODWFALL_STONE_A0` square decals at the bottom and sides | Replace their render in the same `FORWARD` passageway (`BK_WATERFALL_FOAM`) with boiling animated foam with lace erosion, radial lateral and deep `soft fade` - the seam with the lake and rocks dissolves completely. |
| Manually positioning fog emitters across all maps is not scalable | `WaterfallSystem` (the pure layer of `platform`, modeled after `WaterShore`), automatically collects `Body`/`HitSurface` triangles when loading chunks/meshes and clusters them into a single box  `(basePos, topPos, width, outDir)` waterfalls – works automatically on all 5 waterfalls `NEWWORLD`, all `OLDWORLD` and `ADDONWORLD` waterfalls with `0` bytes of binary assets in git. |
| Train and soap on fast jets under TAA | Write `outReactive` proportionally to the speed/density of flow and foam (`0,65..0,85` on the jet, `0,25` on soft fog) so that TAA retains the clarity of the threads and smoothness of the fog. |
| Excess price away from waterfalls | If there is no waterfall within the `140 м` (98 % card), `drawWaterfallMist` does not start (`0,000 мс` GPU),  `WetPush::sprayBottom.w = 0` completely misses the calculation of the water dust zone in the `wet_surface.frag`. |

---

## 3. Checking the code and real assets of Gothic II

All worlds of the base cache are checked (`NEWWORLD`, `OLDWORLD`, `ADDONWORLD`, `DRAGONISLAND`):
- All worlds use exactly 3 texture family:
  1. `OWODWFALL_A0.TGA` (`OWODWFALL_WATERFALL_01`, `NW_NATURE_LAKE01_WATERFALL_01`, `OWODWFALL_A0`, plus `OWODWFALL2SEA_A0`) - the waterfall itself (`5` waterfalls in `NEWWORLD`:  `4_-4`, `6_-5`, `6_3`, `7_-3`, `8_6`, 108–591 triangle, height 10–41 m).
  2. `OWODWFALL_HITSURFACE_A0.TGA` — bowl impact zone (32–120 triangles, height 1,5–5 m at the level of the lake edge).
  3. `OWODWFALL_STONE_A0.TGA` — squashing on the rocks (including the. 11 `zCDecal` squatfall).
- Geometric invariants of all 5 waterfalls `NEWWORLD`:
  - `U ∈ [0,00; 1,00]` it runs strictly across the width of the stream → gives an accurate soft lateral attenuation `edgeFade` without artifacts.
  - `V` downhill (`texAniMapDir.y < 0`).
  - `|N.y| ∈ [0,00; 1,00]` smoothly transitions from horizontal ridge (`|N.y| > 0,5`) to vertical veil (`|N.y| < 0,3`).
- Free Pipeline Slots (without `BucketGpu` 144 B growth and without new descriptor sets):
  - `BucketFlg`: `BK_WATERFALL = 0x40000000`, `BK_WATERFALL_FOAM = 0x80000000`.
  - `SceneDesc::viewFlags2`: `VF2_WATERFALLS = 0x20`.
  - `Material::isSceneInfoRequired`: expand to `Material::Transparent` (`FORWARD` gets `L_SceneClr` = `sceneOpaque` and `L_GDepth` = `sceneDepth`, which are already recorded before `drawGWater` and `drawTranslucent`).
  - `Wetness::Push`: expand from `32` to `64` bytes (limit push constant 128 B): add a water dust capsule of the nearest waterfall (`sprayBottom.xyz + radiusCm`, `sprayTop.xyz + strength`).

### Control and rollback
- `[INTERNAL] waterfalls=1` (default `1`), environment variable `JIVAT_WATERFALLS=0|1`, test bench command `waterfall on|off|default`.
- When switched off: `VF2_WATERFALLS = 0`, `drawWaterfallMist` does not start, `sprayBottom.w = 0`, `mainForward` waterfalls are drawn by the previous legacy-path.

### Acceptance procedure
1. **Unit tests** (`gothic-taa-test`, `waterfallsMath`): classification of textures/materials (including `*_COLLISION` exclusion), flag parser, `sizeof(Wetness::Push) == 64`, clustering of waterfall triangles into pools (`WaterfallSystem::buildEmitters`), calculation of 3D water dust capsules.
2. **1080p A/B on RTX 3080 (`waterfall off` vs `waterfall on`) + 2× cropes + dynamics a (pair of frames time-shifted to check flow and fog):**
   - Waterfall by Xardas Tower: wide-plan, close-up of the jet/foot, view at dusk/night (checking that fog and foam do not glow neon), view of the RT reflection of the waterfall in the lake, wet rocks around the waterfall on a sunny day.
   - Second waterfall in `NEWWORLD` (e.g. `6_-5` / `7_-3`) to check that automatic detection works on different waterfalls of the world.
   - Control frame away from waterfalls (port/market): `waterfall off` and `waterfall on` are bitwise/visually identical (`0,000 мс`).
3. **Measurement of GPU on RTX 3080 in 1440p (`quiet`)** near the waterfall and away from it.
4. **Platform and CI:** `scripts/island.sh` (layer `platform`), `debt.py`, `engine_layers.py`, `commit_identity.py`, `large_files.py`.

---

## 4. Implementation, analysis of visual circles and acceptance (2026-12-02)

### Implemented features
1. **Classification, clustering and lazy SSBO (`common/graphics/waterfalls.{h,cpp}`, layer `platform`):**
   - `Waterfalls::classify` recognizes all Gothic waterfall materials II (`Body`, `HitSurface`, `StoneSplash`, excluding the `*_COLLISION`).
   - `Material` (`common/graphics/material.{h,cpp}`) transfers `Body` to `Material::Transparent` (`FORWARD`) while maintaining legacy retracement `VF2_WATERFALLS = 0`; `RtScene::isSupported` (`common/graphics/rtscene.cpp`) leaves `mat.isWaterfallBody()` with a `CM_Transparent` and `RtInstanceFlags::Opaque` mask so that the RT reflection of the waterfall in the lake does not disappear.
   - `WaterfallSystem` when loading chunks and static mixes, it automatically collects `Body`/`HitSurface` triangles, corrects the direction of the normal for hourly rounding of Gothic (`CW → -normal`, with priority of the physical slope of `baseXZ - topXZ`) and clusters they are in the basins of waterfalls (the fusion threshold `3,8 м`, so the paired jets receive their own centered emitters of fog and rings, and `nearestSprayCapsule` combines neighboring jets in the `18 м` radius into a single zone of wet rocks).
   - The `Renderer::drawWaterfallMist` (`shader/water/waterfall_mist.{vert,frag}`) single instantaneous pass is only launched in `Translucent` when the camera is closer `140 м` to the pool (`0,000 мс` GPU and `0 Б` VRAM away from the falls) volumetric fog clubs (`mode 0`, henyi–Greenstein phase `g = 0,58`, shadow VSM, soft attenuation down and over the water cut,)ascending splashes (`mode 2`) and divergent lace rings of foam in the impact bowl (`mode 1`).
2. **Physical 3D world-space Waterfall and Bowl shader (`shader/water/waterfall.glsl`, `main.frag`):**
   - `evalWaterfallCurtain` (`BK_WATERFALL`): 3-octave 3D world-space fBm (`wfFbm3` in meters of the world, no UV- seams and without distortion on curved polygons), a clear contrast of aerated white languages and semitransparent aquamarine channels with refraction rocks/caves over water (`sceneColor` + `gbufferDepth`), softened shadows of VSM (internal scattering), counter SSS, GGX-glare (water glass `roughness = 0,14` → matte on `0,54` foam), volumetric fog `fogOwnDepth()` and reactivity mask TAA.
   - `evalWaterfallFoam` (`BK_WATERFALL_FOAM`): 3D-curling-foam of the impact bowl (`OWODWFALL_HITSURFACE_A0`) and spray on stones (`OWODWFALL_STONE_A0`, including `zCDecal`) with soft depth and edge dissolution.
3. **Wet zone of water dust on rocks (`common/graphics/wetness.h`, `shader/lighting/wet_surface.frag`):**
   - `Wetness::Push` extended from `32` to `64` bytes (within the 128 B limit) transmits the 3D capsule of the nearest waterfall (`sprayBottom`, `sprayTop`), moisturizing the surrounding rocks boulder `7–14 м` around the waterfall even on a sunny day and automatically activate RT-reflections `SurfaceRefl` wet-stone.
4. **Control and rollback:** `[INTERNAL] waterfalls=1`, `JIVAT_WATERFALLS=0|1`, stand-up `waterfall on|off|default`.

### Visual analysis (1080p RTX 3080, 3 circle)
- **Circle 1 Circle 2:** removed artifacts of "Swiss cheese" (Voronoi holes) on `HITSURFACE`, `STONE_A0` and bowl rings; corrected the `outDir` inversion due to the hourly circumvention of the Gothic triangles (the fog went sideways on one jet) and the clustering threshold (`3,8 м`) for paired jets.
- ** 2 Circle – (Finale exact mathematical reasons):**
  1. Corruptation of the "combing stripes" and fractures on the edges of triangles is eliminated: the `dot(worldPos, T)` projection at `|worldPos| ≈ 350 м` multiplied the small rotation of the normal  `~40×` – transition to pure 3D world-space `wfFbm3(worldPos * 0.01)` completely removed stripes, polygonal fractures and the original UV seam on the second waterfall.
  2. Restored the transparent contrast between bright foam tongues and rock-refracting aquamarine channels (`smoothstep(0.41, 0.78)`, `curtainDensity 0.24..0.90`).
  3.  1-bit black dots of the original `OWODWFALL_HITSURFACE_A0.TGA` alpha and rigid polygonal edges are eliminated: analytical attenuation with zero distortion at geometric boundaries (`V ≤ 0.58` and  `V ≥ 0.94`).
  4. Balanced night light (`nightAmb = scene.ambient * 0.85 + NightAmbient * 0.075`): at night the waterfall is read by muted moon silver tone rocks and its RT reflection, without neon glow and without dipping into black.
- Dynamics `t1` vs `t2` (600 shift ms at Xardas Falls): average difference in the **`12,95 / 255`** (Falls area live jet drop and fog clubs).

### Productivity (2560×1440, RTX 3080, `JIVAT_GPU_PASSES=1`)

| Scene (2560×1440, RT+GI+VSM+Clouds+Shore) | `waterfall off` (p50) | `waterfall on` (p50) | Delta |
|---|---|---|---|
| **Xardas Falls large (double cascade in the frame)** | **6,496 ms GPU** (~152 FPS) | **7,759 ms GPU** (~128 FPS) | **+1,263 ms** |
| ↳ `Translucent` (3D-jet + refraction + bowl) | `0,216 мс` | `0,414 мс` | `+0,198 мс` |
| ↳ `WaterfallMist` (volume fog + splashes + rings) | `0,000 мс` | `0,421 мс` | `+0,421 мс` |
| ↳ `WetSurfaces` (water-dust) | `0,113 мс` | `0,133 мс` | `+0,021 мс` |
| ↳ `SurfaceRefl` (RT-cliff-reflection) | `0,524 мс` | `1,103 мс` | `+0,579 мс` |
| **Harbour (>140 m from the waterfalls, control)** | `WaterfallMist 0,000 мс` | `WaterfallMist 0,000 мс` | **0,000 ms** |

### Checks
- `gothic-taa-test` (`waterfallsMath` + `sizeof(Wetness::Push) == 64`): **12 917 check-up**, passed on **macOS (Metal)** and **Linux (Vulkan RTX 3080)**.
- `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects): passed.
- `scripts/island.sh`: **passed** (`island_program` **835 check-up**, `1 489`  `strace`, `0` Prohibited Ways, `0` Failures).
- `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/check.py run` (16 pytest): passed without comment.

---

## 5.  v2 - volumetric 4-scale flow, lake reaction and 5-layer 3D-spray boiler (2026-12-02)

After the v1 review, the user noted that the waterfalls still do not look alive and natural enough. According to the rules of the project, the analysis is carried out from the root causes and standards of AAA (RDR2 / God of War / UE5), without blind selection of coefficients.

### Five Root Causes of v1 and Their Elimination v2
1. **Radial "spokes of the wheel" in `mode == 1` (`waterfall_mist.frag`):** the `outDir * (t * 1.15)` vector multiplied the singular polar vector by an unlimited time `t`, stretching the noise into sharp radial rays around the foot of the vector.  v2 replaced by **biphase limited advection** (`ph0 = fract(t * 0.48)`, `ph1 = fract(t * 0.48 + 0.5)`) with a triangular blend `w0 = 1 - abs(2*ph0 - 1)` - the artifact of spokes disappeared completely.
2. **Dead mirror lake in 20 cm from 22-meter waterfall (`mainWater`):** the water surface of the lake did not know about the points of falling waterfalls.  `UboGlobal` / `SceneDesc` adds `vec4 waterfallPlunge[4]` and `vec4 waterfallPlungeDir[4]` (`WaterfallSystem::nearestPlunges`,  4 of the nearest waterfalls, `0,000 мс` at `waterfallPlunge[0].w <= 0`), and `shader/water/water_shore.glsl` implemented:
   - `evalWaterfallPlungeWaves` — concentric turbulent shock waves that dynamically disturb `wx.normal` and break the mirror RT reflection at the foot;
   - `applyWaterfallPlungeFoam` — milky-turquoise aerated water beneath the surface, boiling impact core and biphasic lake-flushing lace plumes of foam with physical mirror suppression in `water_reflection_apply.frag` through `gbufDiffuse.r`.
3. **Blurred 3-octave "'smoke'" and translucent flat triangles of 2002 rock year (`shader/water/waterfall.glsl`):** `evalWaterfallCurtain` written **4- 3D world-space scale stream**:
   - macro-shafts (`wfFbm3`, 4 octaves) + sculpted swirling coma foam (`wfClump3`) + sharp vertical water filaments (`wfRidged3`) + two-phase advected thin streams (`detailAa`);
   - two-scale normals for finite differences (large 3D-relief of shafts with sunlit ridges and cool glacial-turquoise shadows + small liquid ripples with sparks GGX `roughness 0,09..0,46`);
   - the dense aerated core (`curtainDensity 0,68..0,99`) at the torn eroded side edges hides the flat triangles of the 2002 rock of the year, preserving the refraction of stone along the thin edges of the jet;
   - smoothed facelight (`smoothN`) eliminates sharp jumps in brightness on broken geometry `T_LANDSCAPE`.
4. **Flat still silhouette of the jet (`shader/materials/vertex_process.glsl`):** for `(MESH_TYPE==T_LANDSCAPE) && defined(FORWARD)` at `VF2_WATERFALLS` and `BK_WATERFALL`, a soft topshift (WPO, `±14 см` along the normal running down shafts, smoothly zeroed on the horizontal ridges and lateral boundaries is added).
5. **Weak fog without a volumetric impact boiler and torn veils (`common/graphics/waterfalls.{h,cpp}`, `shader/water/waterfall_mist.{vert,frag}`, `MaxQuads = 384u`):**
   - `mode 0` — volumetric sunlit fog clouds (Henyi-Greenstein phase `g = 0,60`, shadow VSM, soft `depth fade`);
   - `mode 1` — biphasic foam rings without spokes;
   - `mode 2` — ballistic striped spray on multi-octave `wmFbm` (after the first run, v2 was replaced with a round cellular texture of `wmClump`, which was read by dots near the surface of the lens);
   - `mode 3` — **boiling- 3D-cauldron of white foam** in the arc of impact, completely dissolving the rigid joint of the jet with the edge of the lake;
   - `mode 4` — **ridge-shafts** (`aspectY 1,45..2,05`, gravity-accelerating; side range is strictly clamped on `streamHalfW = max(halfWidthCm - 120, 70)` so that the veils never hang over dry boulders on the sides).

### Visual check and live clips (1080p RTX 3080)
- Cut 1080p comparisons (`OFF | v2 ON`, `v1 | v2`, close-up, bowl of impact, night `23:00`, second `NEWWORLD` waterfall, harbour control) and **two-way 1080p MP4- clip** (`xardas_live.mp4`, `second_live.mp4`, 72 frame).
- The difference in `t1` vs `t2` movement in the waterfall area has increased to **`13,75 / 255`**; on both waterfalls there are no spokes, no splash points near, no veil hovering on dry stones, the night frame retains a calm lunar tone without neon.

### Productivity v2 (2560×1440, RTX 3080, `JIVAT_GPU_PASSES=1`)

| Scene (2560×1440, RT+GI+VSM+Clouds+Shore+MotionBlur) | `waterfall off` (p50) | `waterfall on` v2 (p50) | Delta |
|---|---|---|---|
| **Xardas Falls (double 22 m cascade on half screen)** | **6,482 ms GPU** (~154 FPS) | **8,796 ms GPU** (~114 FPS) | **+2,314 ms** |
| ↳ `GWater` (shock waves + aeration + plumes of foam in the lake) | `0,212 мс` | `0,331 мс` | `+0,119 мс` |
| ↳ `Translucent` (4-scale flow + WPO + bowl) | `0,232 мс` | `0,896 мс` | `+0,664 мс` |
| ↳ `WaterfallMist` (5-layered 3D-boiler, veils, spray, fog) | `0,000 мс` | `0,754 мс` | `+0,754 мс` |
| ↳ `WetSurfaces` (rock-pod) | `0,112 мс` | `0,133 мс` | `+0,022 мс` |
| ↳ `SurfaceRefl` (RT-cliff-reflection) | `0,476 мс` | `1,069 мс` | `+0,593 мс` |
| **Harbour (>140 m from the waterfalls, control)** | `WaterfallMist 0,000 мс` | `WaterfallMist 0,000 мс` | **0,000 ms** |

### Checks v2
- `gothic-taa-test` (`waterfallsMath`  5 `0..4` and `WaterfallSystem::nearestPlunges`): **12 937 check-up**, passed on **macOS (Metal)** and **Linux (Vulkan RTX 3080)**.
- `engine-platform-link` (25) `engine-rpg-link` (26 objects), `EngineLayerGuard` and `ZenKitGuard`: passed.
- `scripts/island.sh`: **passed**.
- `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/check.py run`: passed without comment.

---

## 6.  v3 - physical-oriented rendering: GPU simulation of 6 144 particles with `rayQuery` collisions 1024² map fluids/lace foam and honest water optics (2026-12-02)

After the v2 review, the user gave an accurate assessment: *"it's better, but still bad - the water feels drawn"*. According to the rules of the project, the selection of coefficients was stopped; critical analysis of own personnel v2 and AAA (UE5 Niagara/FluidFlux, RDR2, God of War, Uncharted, Houdini→Realtime).

### The root causes of "drawing" in v2
1. **Procedural 3D noise without thin liquid threads and lace foam:** 4  value-noise octaves give "wat" and "cow spots" on the lake instead of real twisted liquid harnesses (*ligaments*) and spider-like cellular foam (*lacy spider-web foam*).
2. **Painted turquoise blue albedo (`albedo`):** the real falling water is colorless - it refracts a dark wet rock with a slight absorption of Baer-Lambert, gives a sharp glare of Fresnel /GGX and neutral-white scattering of Mi on aerated foam. Artificial turquoise on the stream and lake made the "water cartoon".
3. ** 2D-tape 2002 year without bulk thickness and real particles:** the falling jets remained a flat grid with rare billboards; water did not physically fall on the parabola, did not bounce off the ledges of the rocks and did not fly apart with splashes when hitting the water.
4. **Mathematical errors identified and solved in 4 visual circles v3:**
   - **Phase explosion from `t * velMps(y)`:** multiplying the altitude-dependent speed by an unlimited amount of time, `t` creates horizontal "blinds" ($\frac{\partial}{\partial y}(t \cdot v(y)) = t \cdot v'(y)$). Replaced with the exact integrated free time fall $\tau(h) = (\sqrt{v_0^2 + 2gh} - v_0)/g$ with the Advection coordinate `flowV = tau(h) - t * shear` — physical acceleration and stretching of fibers without phase drift.
   - **Aliasing 1-mip `StorageImage` (`1024²`):** frequencies above the `36` period at a distance of 20–30 m gave a grainy "sand". Spectrum restriction in `waterfall_tex_gen.comp` (`<= 28..36`) gave razor clarity near and zero flickering in the distance.
   - **Merging of close sleeves and lubrication on a curved cylinder:** extracting `Waterfalls::Chute` sleeves with 2D PCA on the tops of AABB and the `ChuteMergeSq = 195² см²` threshold retains a clean stone pillar between the sleeves of Xardas and the full width of both streams of the second waterfall, and the transverse coordinate `rawUv.x * 4.5` is not lubricated on the semi-cylindrical curves.

### Architecture v3 (5 supports, `0` bytes of binary assets in the git)
1. **Single GPU generation of `1024×1024` tiles (`shader/water/waterfall_tex_gen.comp`):**
   - `wfRes.fluidTex` (`L_WaterfallFluid = 28`): curl-advected vertical liquid harnesses, high contrast white water feathers and tangential normals.
   - `wfRes.foamTex` (`L_WaterfallFoam = 29`): multiscale cellular spider foam Voronoi (`F2 - F1`) with 3D-relief of normals.
2. **GPU-simulation of 6 144 particle physics in real time (`shader/water/waterfall_sim.comp` / `waterfall_sim_rt.comp`):**
   - Lazy SSBO `384 КиБ` (only stands out closer to `140 м` waterfall; `0,000 мс` and `0 Б` in the rest of the world).
   - Integrates gravity (`981 см/с²`), quadratic aerodynamic resistance, 3D curl turbulence, ** `rayQuery` hardware collisions with `CM_Opaque` rock yields** (rebound and splash from stones) rebounds from the impact bowl mirror (`y <= waterY`) and instantaneous analytical parabolic warm-up on the 1 frame.
   - Balanced budget 4 roles: `62 %` falling water feathers and filaments (`Kind 0`), `24 %` sparkling ballistic drops and splashes (`Kind 1`), `9 %` low boiling spikes at the edge (`Kind 2`), `5 %` delicate sunlit haze (`Kind 3`, `alpha <= 0,085` - without "white ball of smoke").
3. **Speed rendering of particles (`shader/water/waterfall_particles.{vert,frag}`):**
   - Pulling along the screen speed vector ( `velPlane * 0.036` shutter exposure), sampling `1024²` fluid and foam maps, neutral-white lighting with VSM shadows, GGX sun sparks, Henyi-Greenstein phase (`g = 0,62`) and soft lights `depth fade`.
4. **Volume parallax veil and honest optics (`shader/water/waterfall.glsl`, `shaders.cpp`):**
   - 4-step 3D-parallax in depth flow (`1,45 м`) with direct accumulation of Baer-Lambert transmission and volumetric self-shading.
   - Colorless refraction of dark wet rock + mirrored Fresnel /GGX (`roughness 0,045..0,40`) + neutral-white foam; depth recording (`zWrite = true` with `discard` outside the ragged boundaries in `Shaders::materialPipeline`) removes overlapping 2002 triangles and improves reproduction TAA.
5. **Dark turbulent impact bowl lake (`shader/water/water_shore.glsl`):**
   - Instead of concentric target circles and pastel-turquoise pouring, 3 non-concentric interfering wave packets + two-phase `1024²` liquid ripples of normals and biphase-driven lace veins of spider foam with 3D-relief of normals over dark reflective water.

### Productivity v3 (2560×1440, RTX 3080, `quiet` exclusive, `JIVAT_GPU_PASSES=1`)

| Scene (2560×1440, RT+GI+VSM+Clouds+Shore+MotionBlur) | `waterfall off` (p50) | `waterfall on` v3 (p50) | Delta |
|---|---|---|---|
| **Xardas Falls (double 22 m cascade on half screen)** | **6,414 ms GPU** (~156 FPS) | **10,024 ms GPU** (~100 FPS) | **+3,610 ms** |
| ↳ `WaterfallSim` (6 144 GPU-particles + `rayQuery` collisions of rocks) | `0,000 мс` | `0,011 мс` | `+0,011 мс` |
| ↳ `Translucent` (4- 3D parallelax + `1024²` cards - faster in 2,9× v2!) | `0,180 мс` | `0,313 мс` | `+0,133 мс` |
| ↳ `GWater` (turbulent ripples + `1024²` lace foam in the lake) | `0,209 мс` | `0,297 мс` | `+0,088 мс` |
| ↳ `WaterfallMist` (6 144 rendering of velocity particles with VSM/GGX/HG) | `0,000 мс` | `2,451 мс` | `+2,451 мс` |
| ↳ `WetSurfaces` (rock-pod) | `0,112 мс` | `0,134 мс` | `+0,022 мс` |
| ↳ `SurfaceRefl` (RT-cliff-reflection) | `0,479 мс` | `1,075 мс` | `+0,596 мс` |
| **Harbour (>140 m from the waterfalls, control)** | `6,123 мс` (`Sim/Mist 0,000`) | `5,978 мс` (`Sim/Mist 0,000`) | **0,000 ms** |

###  v3.1 - physical mass of the flow and reinforced concrete collisions with rocks (2026-12-02)
After viewing v3 (*"it feels realistic, but there is not enough mass, and the water passes through the rock"*) both causes are eliminated:
1. **Elimination of water passage through rocks:**
   - `Waterfalls::Chute`  `common/graphics/waterfalls.{h,cpp}` now measures the width of **comb** (`topHalfWidthCm`, `74 %` of the upper half of the sleeve) and transmits it to `EmitterSpan.topCenterWidth.w`, base width in `outDirWeight.y` (without growth of 64 byte structure): particles are no longer born inside narrow side boulders.
   -  `waterfall_sim.comp` added: clean `rayQuery` spawn from the centre of the ridge and front; chord-check `prewarm`; continuous `rayQuery` collisions with `age > 0,03 с` to 3 rebounds and for `Kind 1` (splashes bounce off boulders); instant respawn in the clean channel when hitting the back face of `CM_Opaque` (`!FrontFace`) - the flight of jets from inside the right and left boulders of Xardas is completely eliminated.
   -  `vertex_process.glsl` WPO is translated strictly outward (`0..+16 см`, without negative displacement deep into the rock).
2. **Heavy physical mass without "milk" tarnishing:**
   - In `waterfall.glsl` added a large-scale layer of pulsating shafts (`sSurge`, `~4,8 м`), deep internal scattering of the dark water column in the trenches (`bulkScatter * coreMass`), 3D light-colored `flowN` (bright solar ridges of the shafts + dark folds between them) and softened shadow VSM inside the dense foam (`softShadow >= 0,42`).
   -  `waterfall_sim.comp` and `waterfall_particles.frag` have increased the proportion and 3D light of heavy falling comas (`50 %` Kom `24..48 см` + `50 %` tight harnesses, `alpha <= 0,82`), the overflow is raised closer to the ridge (`-28..-72 см`), and a dense low relief boiling storm (`15 %`, `alpha <= 0,50` by `wfFoamTex` with deep shadow from below is added at the edge).

### Checks v3 / v3.1
- `gothic-taa-test` (`waterfallsMath`, `Waterfalls::Chute` PCA +  `topHalfWidthCm`/`baseHalfWidthCm` and 4 are the separate roles of)particles: **13 168 check-up**, passed on **macOS (Metal)** and **Linux (Vulkan RTX 3080)**.
- `engine-platform-link` (25) `engine-rpg-link` (26 objects), `EngineLayerGuard` and `ZenKitGuard`: passed.
- Visual reception (1080p RTX 3080): comparisons `v2 | v3`, `v3 | v3.1`, `OFF | v3.1`, close-up, impact bowl night `23:00`second waterfall `NEWWORLD`, control of the harbor and two living 1080p MP4- clip (`xardas_live.mp4`, `second_live.mp4`).
- `scripts/island.sh`: **passed** (`island_program` 835 check-up + `strace`).
- `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/check.py run --all`: passed without comment.

---

## 7.  v4 — Blender Mantaflow FLIP 6-Way flipbook Optical Flow (2026-12-02)

Research and calculation in [`flip-6way-research.md`](flip-6way-research.md).

### Implemented features
1. **Offline pipeline of simulation and packaging (outside git only 6 ready-made is stored `.dds`):**
   - [`scripts/content/water/waterfall_flip_sim.py`](../../../scripts/content/water/waterfall_flip_sim.py): two physical simulations of **Blender 5.2 Mantaflow FLIP** ( `res=80`, `2×` mesh + secondary Spray/Foam particles) with 2 pass render Cycles Metal on 6 orthogonal directions of light (`pos`: `+X/+Y/+Z + alpha`, `neg`: `-X/-Y/-Z + specular mask`, `nrm`: view-space normal):
     - `surge` — pulsating falling shafts and splashes with flowing stone ledges;
     - `boil` — churning depression where the jet hits the lake surface.
   - [`scripts/content/water/waterfall_flip_atlas.py`](../../../scripts/content/water/waterfall_flip_atlas.py): search for the optimal window of the seamless loop, crossfade, a single exposure on all 6 axes of light organic dissolution of edges (`--top-crop 0.06 --top-fade 0.26 --sides 0.14` for `surge`), calculation of cyclic `cv2.DISOpticalFlow` and packaging in 6 linear DXT5atlases `2048×2048` (`8×8 = 64` frame `256×256`): `wf_surge_{pos,neg,mv}.dds` and `wf_boil_{pos,neg,mv}.dds`.
   - [`scripts/content/water/waterfall_flip_content.py`](../../../scripts/content/water/waterfall_flip_content.py): installation of 6 atlases in `<CONTENT_DIR>/materials/own-waterfall/`, staging set (`--set`) or installed content (`--install`).
2. **Engine integration ( `platform` layer, with quiet bit-back on v3.1 in the absence of atlases):**
   - `Resources::loadOptionalLinearTexture` (`common/resources.h`, `common/resources_textures.cpp`): quietly loads optional linear DXT5 (`TextureKind::Orm`,  sRGB and DXT5nm-swizzle free) from `materials/own-waterfall/`, returning `nullptr` error-free on clean builds / CI / `island.sh`.
   - `Waterfalls::FlipbookPush` (16 B, `std430`), `evalSixWay`, `flipbookCellUv`, `flipbookEnvOverride`, `resolveFlipbookEnabled` (`common/graphics/waterfalls.{h,cpp}`):  `WaterfallSystem::FlipbookParticles = 4096` budget (33 % less particles compared to `6144` in v3.1), automatic reset of the simulation when switching mode to `Renderer::prepareWaterfalls`, binding 6 textures to `binding = 11..16`  `Renderer::drawWaterfallMist` (`renderer_post.cpp`).
   - `shader/water/waterfall_particles.{vert,frag}`: bidirectional Optical Flow warp with clamping strictly inside the `[0,5/256 .. 255,5/256]` cell (zero seepage of neighbors) precise 6-sided volumetric lighting by the sun (with VSM shadow and `-Z` back-SSS), directional sky/rebound from the lake (`+Y / -Y`), mirrored GGX glares on baked Cycles `mv.ba` normals and soft organic elliptical envelope for `Kind 0` (`wfSurge`), `Kind 2` (`wfBoil`, zoom on the boiling comb `v = 0.30..0.86`) and `Kind 3` (fog);  `Kind 1` ballistic drops left on thin speed path drops.
   - **Management:** `[INTERNAL] waterfallFlipbook=1|0` (default `1`), `JIVAT_WATERFALL_FLIPBOOK=0|1`, test bench command `waterfall flipbook on|off|default`.

### Visual analysis (1080p RTX 3080, 2 circle)
- **Circle 1 Circle 2:** in the 1 circle, there were "brushes" in the impact bowl (because the `Kind 1` drops used a wide multi-jet `wfSurge`) and readable edges of individual cards in the close-up `Kind 0`. In the 2 circle, `Kind 1` returned to thin sparkling droplets, `Kind 0`/`Kind 2` received a soft organic elliptical mask and `wfBoil` zoom on an active boiling comb - the rectangular edges disappeared completely xardas Falls and the second `NEWWORLD` Falls received a natural grainy mass, deep volume self-shading and live 6-sided play of light. At night (`23:00`) light remains natural to the moon without neon glow.

### Productivity v4 (2560×1440, RTX 3080, `quiet` exclusive, `JIVAT_GPU_PASSES=1`)

| Scene (2560×1440, RT+GI+VSM+Clouds+Shore+MotionBlur) | Footage `n` | GPU p50 | GPU p95 | Delta to `wf-off` |
|---|---:|---:|---:|---:|
| **Xardas Falls — `waterfall off`** | `400` | **6,192 ms** (~162 FPS) | `6,619 мс` | `—` |
| ** v3.1 procedural (`flipbook off`, 6 144 h.)** | `266` | **9,687 ms** (~103 FPS) | `10,272 мс` | `+3,495 мс` |
| **Xardas Falls - v4 Blender FLIP 6-Way (`flipbook on`, 4 096 h.)** | `267` | **9,569 ms** (~105 FPS) | `10,400 мс` | **`+3,377 мс` (`−0,118 мс` faster v3.1!)** |
| **Harbour (>140 m from the waterfalls, control)** | `341` | **6,384 ms** (~157 FPS) | `6,738 мс` | **0,000 ms** |

### Checks v4
- `gothic-taa-test` (`waterfallsMath` + `FlipbookPush` 16 B + `evalSixWay` + `flipbookCellUv`): **13 180 check-up**, passed on **macOS (Metal)** and **Linux (Vulkan RTX 3080)**.
- `scripts/island.sh`: **passed** (`island_program` **835 check-up**, `1 495`  `strace`, `0` of forbidden paths, net rollback without atlases).
- 1080p A/B (`v3.1 | v4`) on Xardas (overall plan, close-up, bowl of impact, night `23:00`), second-water `NEWWORLD` two living 1080p MP4-Clip (`xardas_live.mp4`, `second_live.mp4`, by 135 personnel).
- `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/check.py run --all` (16 pytest): passed without comment.
