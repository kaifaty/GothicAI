# Декомпозиция `main.frag`, точные зависимости SPIR-V и ускорение сборки шейдеров

- **Дата:** 2026-12-04
- **Ветка:** `refactor/split-main-frag-shaders`
- **Цель:** разбить монолитный фрагментный убершейдер `OpenGothic/shader/materials/main.frag` (1 560 строк, 196 вариантов SPIR-V) на независимые модульные точки входа по типам проходов, убрать пересборку всех 729 шейдеров при правке любого `.glsl`-заголовка и устранить раздувание `sprv/shader.cpp` до 570 МБ.

## 1. Аудит и замеры до правок (эталон)

Измерения на чистом `origin/main` (Mac M1 Pro, `RelWithDebInfo`, Ninja, `glslangValidator 16.3.0`):

- **Монолит `materials/main.frag`:** `1 560` строк, `196` вариантов `main_*.frag.sprv` (из `729` всех `.sprv` в проекте).
- **Безусловные `#include` в шапке `main.frag`:** `specular_aa.glsl`, `foliage_wind.glsl`, `window_glow.glsl`, `hearth_fire.glsl`, `water/gerstner_wave.glsl`, `lighting/shadow_sampling.glsl`, `lighting/tonemapping.glsl`, `lighting/material_brdf.glsl`, `lighting/crown_light.glsl`. В результате даже пустой проход глубины `main_lnd_d_bindless.frag` (без записи цвета) тянет 14 заголовков, из которых 10 не используются.
- **Сплошная зависимость в `OpenGothic/shader/CMakeLists.txt:78`:**
  `DEPENDS ${SOURCE_FILE} ${GLSL_SOURCES}` заставляет каждый из `729` шейдеров (включая `bink.frag`, `bloom_*.frag`, `cloth_gpu_sim.comp`, `vsm_*.comp`) пересобираться при правке любого `.glsl`-файла в дереве `shader/`.
- **Ошибочный `-g` в Release/RelWithDebInfo (`CMakeLists.txt:60-64`):**
  обе ветки `if(Debug)` и `else()` добавляют `-g`, вшивая полный исходный текст `OpSource`/`OpLine` в каждый из `729` `.sprv`:
  - пустой `main_lnd_d_bindless.frag.sprv`: **188 КБ** с `-g` против **10 КБ** без `-g` (`18,8×` раздувание; при этом без `-g` `glslangValidator` сохраняет `OpName` и `OpSourceExtension`, необходимые `Tempest` в `shaderanalyzer.cpp` и `meshconverter.cpp`);
  - `OpenGothic/build/shader/sprv`: **686 МБ** на диске;
  - `OpenGothic/build/shader/sprv/shader.cpp`: **570 МБ** сгенерированного C++ (114 млн байтовых литералов `0xNN,`);
  - `OpenGothic/build/shader/libGothicShaders.a`: **114 МБ** (вшиваются в бинарник `Gothic2Notr`).
- **Безусловная перезапись `sprv/shader.h` в `link_shaders.cmake`:**
  каждая правка тела существующего шейдера обновляет mtime `shader.h` и вызывает пересборку 7 C++-файлов движка (`shaders.cpp`, `gpuparticles.cpp`, `grasscull.cpp`, `clothgpu.cpp`, `hairrenderer.cpp`, `treeboughrender.cpp`) + перелинковку `libengine-platform.a`, `engine-platform-link`, `engine-rpg-link`.

## 2. Архитектура решения и ловушки

1. **Разделение `main.frag` на 4 точки входа + 2 общих модуля** (все имена `.sprv` и `GothicShader::get(...)` остаются 100% прежними — `shaders.cpp` не меняется):
   - `materials/main_frag_common.glsl`: общие входы (`bucketId`, `shInp`, `DRAW_MATERIAL_REF`, `GBUF_HAS_NORMAL`, `boughFadeIn`, `vsmMipId`, `wrinkleIn`, `debugId`), `resolveMaterialBucket()`, `alphaThreshold()`, `encodeHintBits()`.
   - `materials/main_frag_sampling.glsl`: `AntitileCell`, `MaterialSampling`, `antitileDiffuse()`, `strandTexel()`, `diffuseTex()` (включая ветку `FlipbookFlame` без лишнего дублирующего `texture()` перед `if`).
   - `materials/main_gbuffer.frag`: проходы `GBUFFER` и `HISTORY_DEPTH` (`main_*_g*`, `main_bough_g*`, `main_joint_g*`, `main_pfx_g*`). Подключает только G-buffer заголовки (`specular_aa`, `foliage_wind`, `window_glow`, `hearth_fire` только при `MATERIAL_MAPS`, `crown_light`, `grass_ground`/`grass_track`, `river_flow` только при `MATERIAL_MAPS`, `landscape_blend`, `parallax`, `skin_wrinkle`, `tree_bough_dissolve`).
   - `materials/main_water.frag`: проходы `WATER` (`main_lnd_w`, `main_obj_w`). Подключает только модули воды и прямого света (`gerstner_wave`, `water_shore`, `river_flow`, `env_field`, `shadow_sampling`, `tonemapping`, `material_brdf`, `vsm_sun_shadow`).
   - `materials/main_translucent.frag`: проходы `FORWARD`, `EMISSIVE`, `MULTIPLY`, `GHOST` (`main_*_f*`, `main_*_e*`, `main_*_m*`, `main_*_x*`). Подключает `waterfall.glsl` только для `FORWARD && MESH_TYPE!=T_PFX`, `hearth_fire.glsl` только для `EMISSIVE && MESH_TYPE==T_PFX && !MULTIPLY`, `shadow_sampling`/`vsm_sun_shadow` только для `FORWARD`.
   - `materials/main_depth.frag`: проходы `DEPTH_ONLY` / `VIRTUAL_SHADOW` (`main_*_d*`, `main_*_v*`). Подключает только `materials_common.glsl`, `vsm_common.glsl` (при `VIRTUAL_SHADOW`), `tree_bough_dissolve.glsl` (при `TREE_BOUGH_JOINT`) и `main_frag_sampling.glsl` (только при `ATEST`).
2. **Точные зависимости per-shader через `glslangValidator --depfile` + CMake `DEPFILE`:**
   - На этапе configure проверяем поддержку `--depfile` и генератора (`Ninja` / `Ninja Multi-Config` / `Unix Makefiles` при CMake ≥ 3.20). При поддержке убираем `${GLSL_SOURCES}` из `DEPENDS` и передаём `DEPFILE "${OUTPUT_FILE}.d"` — Ninja пересобирает строго затронутые шейдеры. При отсутствии поддержки сохраняется прежний безопасный fallback на `${GLSL_SOURCES}`.
3. **Управляемый `-g` (`GOTHIC_SHADER_DEBUG`):**
   - `-g` включается только в `Debug`-сборках или при явном `-DGOTHIC_SHADER_DEBUG=ON`; в `Release` / `RelWithDebInfo` `glslangValidator` по умолчанию сохраняет `OpName` и `OpSourceExtension`, но не раздувает `.sprv` полным текстом `OpSource`.
4. **Быстрый `link_shaders.cmake`:**
   - `shader.h` обновляется через `copy_if_different` — правка тела шейдера не трогает mtime `shader.h` и не пересобирает C++-файлы движка.
   - Упаковка `.sprv` словами `uint32_t` (в 4× меньше токенов C++ и почти в 2× меньше размер `shader.cpp` при сохранении 4-байтового выравнивания и полной переносимости на little-endian x64/arm64 с `static_assert`).

## 3. Критерии приёмки

1. **Инкрементальные пересборки (Ninja на Mac):**
   - Правка `hearth_fire.glsl` пересобирает только затрагивающие его шейдеры (десятки вместо `729`), `shader.h` не переписывается, C++-файлы движка не пересобираются.
   - Правка `water/waterfall.glsl` пересобирает только 4 forward-шейдера (`main_lnd_f*`, `main_obj_f*`) вместо `729`.
   - Правка `main_water.frag` пересобирает только 4 water-шейдера (`main_lnd_w*`, `main_obj_w*`).
2. **Размер артефактов:** измерить до/после `sprv/shader.cpp`, `libGothicShaders.a` и `sprv/`.
3. **Побитовый/визуальный паритет рендера:** прогон контрольных сцен (день, ночь с `WindowGlowAuto` + `FlipbookFlame`, вода/берег, костёр/факел) на Mac Metal + `gothic-taa-test`, `gothic-gpuparticles-test`, `scripts/island.sh` на Ryzen (Vulkan, 835 проверок, 900 кадров) и `SCENARIO=load_rewind` на Mac.

## 4. Результаты замеров и проверки (Mac M1 Pro, `RelWithDebInfo`, Ninja, `glslangValidator 16.3.0`)

### Размер артефактов и SPIR-V
| Артефакт | До | После | Изменение |
|---|---:|---:|---:|
| `OpenGothic/build/shader/sprv/` | `686 МБ` | `130 МБ` | **−81 % (5,3×)** |
| `sprv/shader.cpp` | `570 МБ` | `96 МБ` | **−83 % (5,9×)** |
| `libGothicShaders.a` | `114 МБ` | `32 МБ` | **−72 % (3,6×)** |
| `main_lnd_d_bindless.frag.sprv` | `189 КБ` | `9,8 КБ` | **−95 % (19,3×)** |
| `main_pfx_e.frag.sprv` | `233 КБ` | `50 КБ` | **−79 % (4,7×)** |
| `main_lnd_g_orm_bindless.frag.sprv` | `631 КБ` | `314 КБ` | **−50 % (2,0×)** |
| Число `.sprv` в библиотеке | `729` | `729` | 100 % совпадение символов |

### Точные зависимости Ninja (`ninja -t deps`) и время инкрементальной пересборки `Gothic2Notr`
- `bink.frag.sprv`: **1 зависимость** (было ~70).
- `main_lnd_d_bindless.frag.sprv`: **5 зависимостей** (только `common.glsl`, `scene.glsl`, `materials_common.glsl`, `main_frag_common.glsl`, `main_depth.frag`).
- `main_pfx_e.frag.sprv`: **8 зависимостей**.
- `main_lnd_w_bindless.frag.sprv`: **15 зависимостей** (строго вода/берег/реки/свет, ноль G-buffer/огонь/окна/трава).

| Правка (`touch` → перелинковка `Gothic2Notr`) | До | После | Ускорение |
|---|---:|---:|---:|
| `water/waterfall.glsl` | `729` шейдеров + 7 C++, ~`180 с` | **4 шейдера + 0 C++, `12,17 с`** | **~15×** |
| `materials/main_water.frag` | `729` шейдеров + 7 C++, ~`180 с` | **4 шейдера + 0 C++, `12,57 с`** | **~14×** |
| `materials/hearth_fire.glsl` | `729` шейдеров + 7 C++, ~`180 с` | **36 шейдеров + 0 C++, `12,57 с`** | **~14×** |
| `materials/main_depth.frag` | `729` шейдеров + 7 C++, ~`180 с` | **35 шейдеров + 0 C++, `13,67 с`** | **~13×** |

### Автотесты и паритет
- `gothic-taa-test`: **13 326 / 13 326**; `gothic-gpuparticles-test`: **167 / 167**.
- `engine-platform-link` (25 объектов) и `engine-rpg-link` (26 объектов): чисты.
- Визуальный контроль Mac Metal (`NEWWORLD.ZEN`, полный ремастер-контент): дневная гавань (вода + берег + тени + G-буфер), ночной Верхний квартал (`WindowGlowAuto` + фонарь) и ночной костёр (`OWN_CAMP_FLAME` + дым + `haze` + угли) — полный паритет без регрессий.
- `scripts/island.sh` на Ryzen (Vulkan, 835/835, 900 кадров) и `SCENARIO=load_rewind` на Mac — зелёные.
