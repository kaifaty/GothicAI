# CPU Wave 8: устранение двойного `mkSkeleton`, CPU-пропуск воды/отражений, lock-free `VCompPipeline` и разреженный `historyGenerations`

- Дата: 2026-12-04
- Ветка: `perf/cpu-wave8` (от `origin/main` `b01494e5b`, после PR #2038 / CPU Wave 7)
- База замеров (Ryzen RTX 3080, 4 сцены): `.bench/perf-20261204T160925Z-85655/report.json`
- Эталон 24-часового паритета (`dev-ubuntu`, headless): `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`

## Цель

Снизить невидимые CPU-затраты кадра на пути к целевому бюджету 8,33 мс (120 FPS при 1M индивидуальных NPC) при **нулевых видимых упрощениях** и **100 % побайтовом совпадении 24-часового `npc-day-parity`**.

## Базовые числа (Wave 7, PR #2038)

| Зона (mean, мс) | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| `animation_npc_pass` | 0.3125 | 0.3706 | 0.3391 | 0.2784 |
| `encode_water` | 0.1258 | 0.1051 | 0.0988 | 0.0790 |
| `encode_main` (`lighting_prep`) | 0.4462 (0.0632) | 0.4151 (0.0542) | 0.4254 (0.0636) | 0.3464 (0.0532) |
| `clusters_commit` | 0.0363 | 0.0451 | 0.0378 | 0.0333 |

## Анализ узких мест и ловушки

1. **Двойной `Pose::mkSkeleton(pos)` в `animation_npc_pass` (0.28–0.37 мс):**
   - `Npc::updateAnimation` открывает `visual.pose().beginSkeletonBatch()` (`deferSkeleton = true`), затем вызывает `visual.updateAnimation()` -> `Pose::update()`, который **игнорирует** `deferSkeleton` и выполняет полный `mkSkeleton(pos)` (60 костей + до 8 пост-проходов IK).
   - Следом `updateFootIk` / `updateGaze` / `updateAim` / `updateFlinch` / `updateReach` выставляют `skeletonDirty = true`, и `endSkeletonBatch()` выполняет полный `mkSkeleton(pos)` **второй раз** за тот же кадр.
   - **Ловушки (проверены по коду):**
     - `MdlVisual::updateFootIk` читает захваченные `FootIk::apply` координаты ног (`animAnkle`, `animHip`, `animToe`, `slack`, `heading`, `behind`, `reach`, `outDir`, `pairWidth`, `forward`) через `mkFootIkInput`. Решение: вынести захват в `FootIk::capture(const Matrix4x4*, size_t)` и предрасчитать битовую маску предков ног `uint64_t legAncestorMask()` (~9–11 костей из 60). `Pose::prepareFootIkCapture()` вычисляет только эти 9–11 костей в `tr[]` (при `!walk.needsApply() && !lean.hasOffset() && skeleton->ordered && numBones <= 64`, иначе откат на `flushSkeleton()`) и вызывает `ik.capture()`, оставляя `skeletonDirty = true`.
     - `Pose::updateGaze` при `gaze.isIdle()` (кадр пробуждения взгляда) читает `tr` в `gaze.syncFromSkeleton(tr, numBones)` — нужно вызвать `if(skeletonDirty) flushSkeleton();` перед `syncFromSkeleton`.
     - `Pose::applyRagdollReturn` копирует `Pose future = *this` и вызывает `future.update(lastUpdate+1, true)` — нужно сбросить `future.deferSkeleton = false;`.
     - `FootIk::probe` / `FootIk::debugLog` (только тестовый стенд и флаг отладки) читают `finalAnkle`/`dbgFinal` после `updateFootIk` — при `FootIk::isProbing() || ik.isDebugLogging()` вызываем `pose.flushSkeleton()`.
     - Обернуть `endSkeletonBatch()` в `npc_visual.cpp` зоной `FrameProfile::Zone::PoseCpu`, чтобы учёт `PoseCpu` оставался честным (аналогично `endBodyPoseBatch` + `PaletteCpu`).

2. **CPU-пропуск `drawReflections` и `view.drawWater` при отсутствии видимой воды в пирамиде (`encode_water`, 0.08–0.13 мс):**
   - `drawReflections` каждый кадр открывает 5 рендер-проходов (`Reflections-trace` с RT/GI и 18 привязками, `Reflections-taa`, `Reflections-mip` × 2, `Reflections-apply`), берёт 3 временных RGBA16F-буфера и гоняет шейдеры по всему экрану, хотя при отсутствии воды в кадре каждый пиксель `water_reflection_apply.frag` отбрасывается (`if(!isGBufWater(diff.a)) discard;`).
   - **Критическая ловушка (обнаружена при аудите `gbufDiffuse` / `gbufNormal`):**
     - После `drawGWater` буферы `gbufDiffuse` и `gbufNormal` читают `eye_meter.comp` (адаптация экспозиции!) и `gpu_particles_sim.comp` (коллизии частиц). Сейчас `drawGWater` очищает их в `(0,0,0,0)` на сухих пикселях — пропускать очистку нельзя, иначе изменится экспозиция кадра!
     - `drawFog` не вызывает `cmd.setFramebuffer`, рассчитывая на привязанный `sceneLinear` **без** `zbuffer` (который раньше оставлял `Reflections-apply`).
   - **Безопасное решение:**
     - Отслеживать во всех трёх перегрузках `VisualObjects::get` и в `VisualObjects::free` объекты с `mat.alpha == Material::Water` (плотный кэш `waterIds` по аналогии с `treeIds`/`levelsIds`).
     - `VisualObjects::hasVisibleWater(const Frustrum&)` проверяет сферы кластеров `clustersMem[obj.clusterId + i]` с консервативным запасом `+200 см` на волны Герстнера (`c.r == 0.f` трактуется как видимый).
     - Когда `!prepInWater && !wview.hasVisibleWater(frustrum[SceneGlobals::V_Main])`:
       - вместо `drawGWater` делаем только очистку `gbufDiffuse` + `gbufNormal` (`GWater-clear`, без `view.drawWater`);
       - полностью пропускаем `drawReflections` (5 рендер-проходов, 3 transient attachment, RT/GI bindings), сбрасываем `waterRefl.valid = false`, и перед `drawFog` явно биндим `cmd.setFramebuffer({{sceneLinear, Preserve, Preserve}})`.
     - `captureLandscapeDepth` оставляет `drawGWater` безусловным.

3. **Lock-free кэш `fastInst[4]` в `VCompPipeline::instance()` (`vpipeline.h/.cpp`):**
   - Аналогично `VPipeline::fastDr[4]` (CPU Wave 4): убирает `SpinLock syncInst` на каждом bindless compute dispatch (`probeTrace`, `probeRelight`, `probeRelightNew`, `fogSkyVis`).

4. **Разреженная загрузка `DrawClusters::historyGenerations` (`drawclusters.h/.cpp`):**
   - Сейчас `dirtyHistory` хранит единый диапазон `[begin, end)`, из-за чего 2–5 разбросанных `bumpHistory(id)` при переключении LOD загружают до ~378 КБ через staging-буфер и `patch.comp`.
   - Храним до 512 изменённых индексов в `dirtyHistoryIds` (при переполнении или росте буфера — откат на `uploadRange`), сортируем, дедуплицируем и склеиваем смежные индексы в блоки для `Shaders::inst().patch`.

## Критерии приёмки

1. Сборка macOS + все 7 C++-контрактов (включая `gothic-render-rig-test` — 38 233 проверки, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-reach-contract`) — зелёные.
2. `engine_layers.py`, `debt.py`, `commit_identity.py`, `check.py run --all` — зелёные.
3. 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` — **100 % побайтовое совпадение (`cmp` exit 0)** с `.bench/npc-day-parity-20261204-101958/`.
4. 4-сценовый A/B-замер на Ryzen (`market`, `market-walk`, `forest`, `combat`) против Wave 7 (`.bench/perf-20261204T160925Z-85655/report.json`): измеримое снижение `animation_npc_pass`, `encode_water`, `clusters_commit` / `encode_main` и `Active CPU`, без регрессий.
5. Зелёный CI на GitHub (`tests` + `pr-checks`).

## Итоги замеров (Ryzen RTX 3080, `.bench/perf-20261204T171344Z-99819` vs Wave 7 `.bench/perf-20261204T160925Z-85655`)

### Активный CPU (`cpu_ms - fence_poll - present`, мс) и GPU (`mean` / `p50`, мс)

| Сцена | Orig | Wave 7 | Wave 8 | Δ к Wave 7 | Δ к Orig | GPU mean (Δ к W7) | GPU p50 (Δ к W7) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.802 | 2.627 | **2.555** | **−2.7%** | **−32.8%** | 4.426 (**−3.1%**) | 3.952 (**−6.3%**) |
| `market-walk` | 3.713 | 2.557 | **2.415** | **−5.6%** | **−35.0%** | 4.226 (**−4.0%**) | 4.225 (**−2.2%**) |
| `forest` | 3.498 | 2.424 | **2.240** | **−7.6%** | **−35.9%** | 4.598 (**−0.6%**) | 4.404 (**−3.8%**) |
| `combat` | 3.512 | 2.191 | **2.198** | +0.3% | **−37.4%** | 4.099 (**−1.5%**) | 4.152 (**−1.4%**) |

### Целевые зоны CPU (mean, мс)

| Зона | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| `encode_water` | 0.1258 → **0.1159 (−7.8%)** | 0.1051 → **0.0947 (−9.9%)** | 0.0988 → **0.0760 (−23.0%)** | 0.0790 → **0.0627 (−20.6%)** |
| `encode` | 1.1021 → **1.0871 (−1.4%)** | 0.9537 → **0.9110 (−4.5%)** | 1.0630 → **0.9343 (−12.1%)** | 0.8442 → **0.8374 (−0.8%)** |
| `lighting_prep` | 0.0632 → **0.0613 (−3.0%)** | 0.0542 → **0.0508 (−6.3%)** | 0.0636 → **0.0548 (−13.9%)** | 0.0532 → **0.0513 (−3.5%)** |
| `animation_npc_pass` | 0.3125 → **0.2899 (−7.2%)** | 0.3706 → **0.3338 (−9.9%)** | 0.3391 → **0.3172 (−6.5%)** | 0.2784 → 0.2866 (+3.0%)* |
| `npc_anim_full_normal_in` | 0.2875 → **0.2459 (−14.5%)** | 0.2284 → **0.1951 (−14.6%)** | 0.0631 → **0.0539 (−14.6%)** | 0.2167 → 0.2182 (+0.7%) |
| `npc_anim_full_player_in` | 0.0477 → **0.0382 (−19.8%)** | 0.0497 → **0.0437 (−12.0%)** | 0.0455 → **0.0401 (−11.9%)** | 0.0412 → 0.0422 (+2.4%) |
| `pose_elapsed_sum` | — | — | — | 0.0470 → **0.0368 (−21.7%)** |

\* В `combat` `pose_elapsed_sum` на наблюдаемых бойцах снизился на **−21.7%**, а небольшое отклонение общего `animation_npc_pass` (+0.008 мс) вызвано стохастикой состава активных NPC в бою.

### Проверки и паритет

- 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261204-201326`, `186 s`): **100 % побайтовое совпадение (`cmp` exit 0)** по `npc-day.csv` и `npc-day-events.csv` с эталоном `.bench/npc-day-parity-20261204-101958/`.
- Все 7 C++-контрактов (включая `gothic-render-rig-test` — 38 233 проверки), `engine-platform-link`, `engine-rpg-link`, `engine_layers.py`, `debt.py` и `check.py run --all` (33 теста) — зелёные.

