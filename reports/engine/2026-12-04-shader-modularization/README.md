#  `main.frag` decomposition, exact SPIR-V dependencies and acceleration of shader assembly

- **Date:** 2026-12-04
- **Branch:** `refactor/split-main-frag-shaders`
- **Goal:** break the monolithic fragmentary Uberscheder `Jivat/shader/materials/main.frag` (1 560 strings, 196 variants SPIR-V) into independent modular entry points by type of passes remove the reassembly of all 729 shaders when editing any `.glsl` header and eliminate the inflating of `sprv/shader.cpp` to 570 MB.

## 1. Audit and measurements before editing (standard)

Measurements on clean `origin/main` (Mac M1 Pro, `RelWithDebInfo`, Ninja, `glslangValidator 16.3.0`):

- **monolith `materials/main.frag`:** `1 560` lines `196` variant `main_*.frag.sprv` (iz `729` everyone `.sprv` draft).
- **Unconditional `#include` in cap `main.frag`:** `specular_aa.glsl`, `foliage_wind.glsl`, `window_glow.glsl`, `hearth_fire.glsl`, `water/gerstner_wave.glsl`, `lighting/shadow_sampling.glsl`, `lighting/tonemapping.glsl`, `lighting/material_brdf.glsl`, `lighting/crown_light.glsl`. As a result, even an empty `main_lnd_d_bindless.frag` depth passage (without writing color) pulls 14 headers from which 10 is not used.
- **It's a total addiction in `Jivat/shader/CMakeLists.txt:78`:**
  `DEPENDS ${SOURCE_FILE} ${GLSL_SOURCES}` causes each of the `729` shaders (including `bink.frag`, `bloom_*.frag`, `cloth_gpu_sim.comp`, `vsm_*.comp`) reassemble when editing any `.glsl` file in a tree `shader/`.
- **Error `-g` in Release/RelWithDebInfo (`CMakeLists.txt:60-64`):**
  both `if(Debug)` and `else()` branches add `-g`, inserting the full `OpSource`/`OpLine` source code into each of the two branches `729` `.sprv`:
  - blank `main_lnd_d_bindless.frag.sprv`: **188 KB** with `-g` vs. **10 KB** without `-g` (`18,8×` bloat; without `-g` `glslangValidator` retain `OpName` and `OpSourceExtension`,  `Tempest` is required in `shaderanalyzer.cpp` and `meshconverter.cpp`);
  - `Jivat/build/shader/sprv`: **686 MB** disk-based;
  - `Jivat/build/shader/sprv/shader.cpp`: **570 MB** generated C++ (114 million byte-literals `0xNN,`);
  - `Jivat/build/shader/libGothicShaders.a`: **114 MB** (binary-stitch `Gothic2Notr`).
- **Unconditional rewriting of `sprv/shader.h` in `link_shaders.cmake`:**
  each edit of the body of an existing shader updates mtime `shader.h` and causes reassembly 7 C++ engine files (`shaders.cpp`, `gpuparticles.cpp`, `grasscull.cpp`, `clothgpu.cpp`, `hairrenderer.cpp`, `treeboughrender.cpp`) + linking `libengine-platform.a`, `engine-platform-link`, `engine-rpg-link`.

## 2. Solution architecture and traps

1. **Dividing `main.frag` into 4 of the entry point + 2 of the common modules** ( `.sprv` and `GothicShader::get(...)` remain 100% names, `shaders.cpp` remains unchanged):
   - `materials/main_frag_common.glsl`: common-entry (`bucketId`, `shInp`, `DRAW_MATERIAL_REF`, `GBUF_HAS_NORMAL`, `boughFadeIn`, `vsmMipId`, `wrinkleIn`, `debugId`), `resolveMaterialBucket()`, `alphaThreshold()`, `encodeHintBits()`.
   - `materials/main_frag_sampling.glsl`: `AntitileCell`, `MaterialSampling`, `antitileDiffuse()`, `strandTexel()`, `diffuseTex()` (including the `FlipbookFlame` branch without excessive duplicate `texture()` before `if`).
   - `materials/main_gbuffer.frag`:  `GBUFFER` passes and `HISTORY_DEPTH` (`main_*_g*`, `main_bough_g*`, `main_joint_g*`, `main_pfx_g*`). Only connects G-buffer headers (`specular_aa`, `foliage_wind`, `window_glow`, `hearth_fire` only at `MATERIAL_MAPS`, `crown_light`, `grass_ground`/`grass_track`, `river_flow` only when `MATERIAL_MAPS`, `landscape_blend`, `parallax`, `skin_wrinkle`, `tree_bough_dissolve`).
   - `materials/main_water.frag`: passageways `WATER` (`main_lnd_w`, `main_obj_w`). Only connects water and direct light modules (`gerstner_wave`, `water_shore`, `river_flow`, `env_field`, `shadow_sampling`, `tonemapping`, `material_brdf`, `vsm_sun_shadow`).
   - `materials/main_translucent.frag`: passageways `FORWARD`, `EMISSIVE`, `MULTIPLY`, `GHOST` (`main_*_f*`, `main_*_e*`, `main_*_m*`, `main_*_x*`).  `waterfall.glsl` only connects to `FORWARD && MESH_TYPE!=T_PFX`, `hearth_fire.glsl` only `EMISSIVE && MESH_TYPE==T_PFX && !MULTIPLY`, `shadow_sampling`/`vsm_sun_shadow` only `FORWARD`.
   - `materials/main_depth.frag`: passageways `DEPTH_ONLY` / `VIRTUAL_SHADOW` (`main_*_d*`, `main_*_v*`). Only `materials_common.glsl`, `vsm_common.glsl` (with `VIRTUAL_SHADOW`), `tree_bough_dissolve.glsl` (at `TREE_BOUGH_JOINT`) and `main_frag_sampling.glsl` (only at `ATEST`).
2. **The exact relationship of per-shader through `glslangValidator --depfile` + CMake `DEPFILE`:**
   - At the stage configure check in on support `--depfile` and generator (`Ninja` / `Ninja Multi-Config` / `Unix Makefiles` with CMake ≥ 3.20). Supported by removing `${GLSL_SOURCES}` from `DEPENDS` and transferring `DEPFILE "${OUTPUT_FILE}.d"` — Ninja reassembles severely affected shaders. If no support is available, the previous fallback is maintained `${GLSL_SOURCES}`.
3. **Managed `-g` (`GOTHIC_SHADER_DEBUG`):**
   - `-g` it is included only in `Debug`-assemblies or in explicit `-DGOTHIC_SHADER_DEBUG=ON`;  `Release` / `RelWithDebInfo` `glslangValidator` saves `OpName` and `OpSourceExtension`, but it doesn't inflate `.sprv` with full text `OpSource`.
4. **Fast `link_shaders.cmake`:**
   - `shader.h` updated via `copy_if_different` – Shader body editing does not touch mtime `shader.h` and does not reassemble the C++ files of the engine.
   -  `.sprv` packaging with `uint32_t` words (in 4× there are fewer C++ tokens and in almost 2× less size `shader.cpp` while maintaining 4 byte alignment and full portability to little-endian x64/arm64 s `static_assert`).

## 3. Acceptance criteria

1. **Incremental reassemblies (Ninja on the Mac):**
   -  `hearth_fire.glsl` editing reassembles only the shaders that affect it (dozens instead of `729`), `shader.h` is not rewritten, C++ files of the engine are not reassembled.
   - Change `water/waterfall.glsl` reassemble 4 forward-shadera (`main_lnd_f*`, `main_obj_f*`) instead `729`.
   -  `main_water.frag` editing reassembles only 4 water shader (`main_lnd_w*`, `main_obj_w*`).
2. **Size of artifacts:** measure before/after `sprv/shader.cpp`, `libGothicShaders.a`, and `sprv/`.
3. **Bitwise/visual parity render:** run control scenes (day, night with `WindowGlowAuto` + `FlipbookFlame`, water/shore, etc. fire/torch) on Mac Metal + `gothic-taa-test`, `gothic-gpuparticles-test`, `scripts/island.sh` on Ryzen (Vulkan, 835 checks, 900 frames) and `SCENARIO=load_rewind` on Mac.

## 4. Results of measurements and verifications (Mac M1 Pro, `RelWithDebInfo`, Ninja, `glslangValidator 16.3.0`)

### Size of artifacts and SPIR-V
| Artifact | Do | After | Change of change |
|---|---:|---:|---:|
| `Jivat/build/shader/sprv/` | `686 МБ` | `130 МБ` | **−81 % (5,3×)** |
| `sprv/shader.cpp` | `570 МБ` | `96 МБ` | **−83 % (5,9×)** |
| `libGothicShaders.a` | `114 МБ` | `32 МБ` | **−72 % (3,6×)** |
| `main_lnd_d_bindless.frag.sprv` | `189 КБ` | `9,8 КБ` | **−95 % (19,3×)** |
| `main_pfx_e.frag.sprv` | `233 КБ` | `50 КБ` | **−79 % (4,7×)** |
| `main_lnd_g_orm_bindless.frag.sprv` | `631 КБ` | `314 КБ` | **−50 % (2,0×)** |
|  `.sprv` number in the library | `729` | `729` | 100 % symbolism |

### Exact Ninja (`ninja -t deps`) dependencies and time of incremental reassembly `Gothic2Notr`
- `bink.frag.sprv`: **1 dependence** (was ~70).
- `main_lnd_d_bindless.frag.sprv`: **5 dependency** (only `common.glsl`, `scene.glsl`, `materials_common.glsl`, `main_frag_common.glsl`, `main_depth.frag`).
- `main_pfx_e.frag.sprv`: **8 dependency**.
- `main_lnd_w_bindless.frag.sprv`: **15 dependency** (strictly water/shore/river/light, zero G-buffer/fire/window/grass).

| Editing (`touch` → linking `Gothic2Notr`) | Do | After | Acceleration |
|---|---:|---:|---:|
| `water/waterfall.glsl` | `729` shader + 7 C++, ~`180 с` | **4 shader + 0 C++, `12,17 с`** | **~15×** |
| `materials/main_water.frag` | `729` shader + 7 C++, ~`180 с` | **4 shader + 0 C++, `12,57 с`** | **~14×** |
| `materials/hearth_fire.glsl` | `729` shader + 7 C++, ~`180 с` | **36 shader + 0 C++, `12,57 с`** | **~14×** |
| `materials/main_depth.frag` | `729` shader + 7 C++, ~`180 с` | **35 shader + 0 C++, `13,67 с`** | **~13×** |

### Autotests and parity
- `gothic-taa-test`: **13 326 / 13 326**; `gothic-gpuparticles-test`: **167 / 167**.
- `engine-platform-link` (25 objects) and `engine-rpg-link` (26 objects): clean.
- Visual control Mac Metal (`NEWWORLD.ZEN`, full remaster content): day harbor (water + shore + shadows + G buffer) upper night quarter (`WindowGlowAuto` + lantern) and night bonfire (`OWN_CAMP_FLAME` + smoke + `haze` + coals) – full parity without regression.
- `scripts/island.sh` on Ryzen (Vulkan, 835/835, 900 frames) and `SCENARIO=load_rewind` on Mac are green.
