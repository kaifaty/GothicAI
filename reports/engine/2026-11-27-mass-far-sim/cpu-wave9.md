# CPU Wave 9: `InstanceStorage` (4 КБ блоки + диапазон dirty-слов), lock-free кэш bindless-наборов в `VCommandBuffer`/`VPoolCache` и вынос инвариантных биндингов `DrawCommands`

- Дата: 2026-12-04
- Ветка: `perf/cpu-wave9` (от `origin/main` `5f9e2e1ce`, после PR #2041 / CPU Wave 8)
- База замеров (Ryzen RTX 3080, 4 сцены): `.bench/perf-20261204T171344Z-99819/report.json`
- Эталон 24-часового паритета (`dev-ubuntu`, headless): `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`

## Цель

Ускорить оставшиеся крупнейшие невидимые CPU-зоны кадра (`encode_record` 0.50–0.66 мс, `encode` 0.84–1.09 мс, `storage_*` 0.17–0.21 мс + GPU-патч 3 189–4 224 блоков/кадр) на пути к 8,33 мс (120 FPS при 1M NPC) при **нулевых видимых упрощениях** и **100 % побайтовом совпадении 24-часового `npc-day-parity`**.

## Базовые числа (Wave 8, PR #2041)

| Метрика (mean) | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| **Active CPU** (мс) | 2.555 | 2.415 | 2.240 | 2.198 |
| **GPU mean / p50** (мс) | 4.426 / 3.952 | 4.226 / 4.225 | 4.598 / 4.404 | 4.099 / 4.152 |
| `encode` (мс) | 1.0871 | 0.9110 | 0.9343 | 0.8374 |
| `encode_record` (мс) | 0.6616 | 0.5207 | 0.5611 | 0.4998 |
| `gbuffer_record` (мс) | 0.0965 | 0.0935 | 0.0874 | 0.0841 |
| `encode_shadows` (мс) | 0.0626 | 0.0534 | 0.0577 | 0.0532 |
| `storage_commit` (мс) | 0.0425 | 0.0430 | 0.0388 | 0.0360 |
| `storage_pack` (мс) | 0.0328 | 0.0364 | 0.0334 | 0.0302 |
| `storage_plan_scan` / `history` (мс) | 0.0194 / 0.0124 | 0.0215 / 0.0139 | 0.0200 / 0.0124 | 0.0177 / 0.0114 |
| `storage_plan_copy` (мс) | 0.0688 | 0.0868 | 0.0681 | 0.0643 |
| `storage_upload_execution_elapsed` (мс) | 0.1368 | 0.1736 | 0.1395 | 0.1271 |
| `patch_blocks` (шт/кадр) | 3435.9 | 4223.8 | 3599.9 | 3188.7 |
| `patch_bytes` (Б/кадр) | 784 866 | 974 725 | 827 799 | 727 179 |

## Анализ узких мест и решения

1. **`InstanceStorage` (`instancestorage.h/.cpp`):**
   - `planCommit` режет каждый грязный прогон на блоки по `chunkSz = 256` байт (`64` слова `uint32`), из-за чего 301–373 палитр костей (2–4 КБ каждая) превращаются в **3 189–4 224** заголовков `Path` (40–51 КБ лишнего заголовка каждый кадр) и ~4 000 рабочих групп `patch.comp`. Увеличиваем `chunkSz` до `4096` байт (`1024` слова — как в `DrawClusters::uploadRange`, `patch.comp` и `patch_copy.comp` поддерживают произвольный размер).
   - `InstanceStorage::Id::set(const void*, size_t, size_t)` копирует по 64 байта в цикле с атомарным `bitSet` на каждые 64 байта — заменяем на один `std::memcpy` + один `bitSetRange`.
   - Вводим атомарные границы `dirtyMinWord` / `dirtyMaxWord` и `prevMinWord` / `prevMaxWord` (по схеме `DrawClusters`), чтобы `scanRuns`, `durty | durtyPrev`, `memcpy(durtyPrev, durty)` и `memset(durty, 0)` не сканировали десятки килобайт нулевых слов.
   - **Ловушка:** при сбросе `durtyPrev` нужно покрыть объединение `[min(curMin, prevMin), max(curMax, prevMax)]`, чтобы старые биты `durtyPrev` за пределами текущего диапазона `durty` гарантированно занулились; при `grow` или смене `history` границы сбрасываются.

2. **Lock-free `VPoolCache::BindlessLayoutCache` и переиспользование bindless `VkDescriptorSet` в `VCommandBuffer` (`vpoolcache.*`, `vcommandbuffer.*`):**
   - Сейчас `VCommandBuffer::setPipeline` / `setComputePipeline` на каждой смене PSO затирает `bindings.dirtyGraphics |= px.layout.active` (т.к. для bindless `usesPushDescriptors == false`), заставляя `implSetUniforms` на каждом из ~100 draw-вызовов брать `SpinLock` на `BindlessLayoutCache`, `std::mutex` в `VPoolCache`, хешировать 15 слотов, сравнивать ключи и вызывать `vkCmdBindDescriptorSets` — даже когда `dLay`, `pLay` и сам `VkDescriptorSet` не изменились.
   - **Решение:**
     - В `VPoolCache::BindlessLayoutCache` добавляем lock-free кэш `fast[4]` с acquire/release (как `VPipeline::fastDr[4]` и `VCompPipeline::fastInst[4]`) и разделяем `resolveBindlessLayout(...)` и `allocBindlessWithLayout(...)`.
     - В `VCommandBuffer` отслеживаем `boundDrawSet` / `boundDrawSetLayout` / `boundCompSet` / `boundCompSetLayout` (сброс в `reset()`, `newChunk()`, `beginRendering()` и при привязке не-bindless наборов). Убираем смазывание `bindings.dirtyGraphics` / `dirtyCompute` из `setPipeline()` / `setComputePipeline()` (`boundDrawPipeline = VK_NULL_HANDLE` сам гарантирует вход в `implSetUniforms`, а `usePush` уже проверяет `boundDrawLayout == pLay`).
     - При совпадении `(dLay, pLay)` и `(dirty & lay->active) == 0` полностью пропускаем `VPoolCache::sync`, хеширование и `vkCmdBindDescriptorSets`; при промахе по `dirty` пропускаем `vkCmdBindDescriptorSets`, если вернулся тот же `VkDescriptorSet` и `pLay`.
     - В `VCommandBuffer::setPushData` не выставляем `pushData.durty`, если размер и байты совпадают.

3. **Вынос инвариантных `cmd.setBinding(...)` в `DrawCommands::drawCommon`, `drawVsm`, `drawHiZ` (`drawcommands.cpp`):**
   - Сейчас каждый draw в цикле вызывает `setBindings(cmd, cx, viewId)` (12–20 виртуальных вызовов `cmd.setBinding` на draw, ~1 500/кадр), хотя `L_Scene`, `L_Payload`, `L_Instance`, `L_Bucket`, `L_InstancePrev` и для всех bindless-вызовов `L_Ibo`/`L_Vbo`/`L_Diffuse`/`L_Sampler`/`L_Normal`/`L_Orm`/`L_Shadow*`/`L_Fog*`/`L_SceneClr`/`L_GDepth` инвариантны в пределах одного прохода.
   - Запоминаем локальные флаги `commonBound` / `bindlessBound` на цикл (со сбросом `bindlessBound`, если не-bindless draw перезаписал общие слоты), оставляя 100 % эквивалентное состояние биндингов.

## Критерии приёмки

1. Сборка macOS + все 7 C++-контрактов (включая `gothic-instance-storage-contract`, `gothic-render-rig-test`, `gothic-physics-contract`, `gothic-cloth-contract`) — зелёные.
2. `engine_layers.py`, `debt.py`, `commit_identity.py`, `check.py run --all` — зелёные.
3. 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` — **100 % побайтовое совпадение (`cmp` exit 0)**.
4. 4-сценовый A/B-замер на Ryzen (`market`, `market-walk`, `forest`, `combat`) против Wave 8 (`.bench/perf-20261204T171344Z-99819/report.json`): снижение `patch_blocks`, `storage_*`, `encode_record` / `gbuffer_record` / `encode` и `Active CPU` без регрессий.
5. Зелёный CI на GitHub (`tests` + `pr-checks`).

## Итоги замеров (Ryzen RTX 3080, `.bench/perf-20261204T180122Z-79069` vs Wave 8 `.bench/perf-20261204T171344Z-99819`)

### Активный CPU (`cpu_ms - fence_poll - present`, мс) и GPU (`mean` / `p50`, мс)

| Сцена | Orig | Wave 8 | Wave 9 | Δ к Wave 8 | Δ к Orig | GPU mean (Δ к W8) | GPU p50 (Δ к W8) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.802 | 2.555 | **2.512** | **−1.7%** | **−33.9%** | 4.441 (+0.3%) | 3.957 (+0.1%) |
| `market-walk` | 3.713 | 2.415 | **2.428** | +0.6% | **−34.6%** | 4.209 (**−0.4%**) | 4.205 (**−0.5%**) |
| `forest`* | 3.498 | 2.240 | **2.385** | +6.5%* | **−31.8%** | 4.742 (+3.1%) | 4.482 (+1.8%) |
| `combat` | 3.512 | 2.198 | **2.140** | **−2.6%** | **−39.1%** | 4.067 (**−0.8%**) | 4.112 (**−1.0%**) |

\* В `forest` в прогоне Wave 8 наблюдался более высокий boost P-state CPU (нетронутая зона `encode_post` была 0.1074 мс против 0.1398 мс в Wave 7 и 0.1362 мс в Wave 9). При сопоставимой частоте CPU (против Wave 7: Active CPU 2.424 → **2.385 мс, −1.6%**; `encode` 1.0630 → **1.0475 мс, −1.5%**).

### Целевые зоны и счётчики (mean, Wave 8 → Wave 9)

| Метрика | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| `patch_blocks` (шт/кадр) | 3436 → **926 (−73.1%)** | 4224 → **1110 (−73.7%)** | 3600 → **917 (−74.5%)** | 3189 → **860 (−73.0%)** |
| `patch_bytes` (Б/кадр) | 784 866 → **749 729 (−4.5%)** | 974 725 → **959 954 (−1.5%)** | 827 799 → **770 011 (−7.0%)** | 727 179 → **691 533 (−4.9%)** |
| `storage_plan_scan` (мс) | 0.0194 → **0.0153 (−21.1%)** | 0.0215 → **0.0163 (−24.3%)** | 0.0200 → **0.0147 (−26.6%)** | 0.0177 → **0.0148 (−16.8%)** |
| `storage_pack` (мс) | 0.0328 → **0.0291 (−11.2%)** | 0.0364 → **0.0315 (−13.5%)** | 0.0334 → **0.0287 (−14.0%)** | 0.0302 → **0.0280 (−7.3%)** |
| `storage_commit` (мс) | 0.0425 → **0.0382 (−10.2%)** | 0.0430 → **0.0381 (−11.4%)** | 0.0388 → 0.0391 (+0.7%) | 0.0360 → **0.0336 (−6.6%)** |
| `storage_upload_execution` (мс) | 0.1368 → **0.1304 (−4.6%)** | 0.1736 → **0.1684 (−3.0%)** | 0.1395 → **0.1358 (−2.6%)** | 0.1271 → **0.1165 (−8.3%)** |
| `finish_step` (мс) | 0.4077 → **0.4043 (−0.8%)** | 0.4805 → **0.4704 (−2.1%)** | 0.4543 → **0.4478 (−1.4%)** | 0.4094 → **0.3883 (−5.2%)** |
| `encode` (мс) | 1.0871 → **1.0604 (−2.5%)** | 0.9110 → 0.9152 (+0.5%) | 0.9343 → 1.0475* | 0.8374 → **0.8173 (−2.4%)** |
| `gbuffer_record` (мс) | 0.0965 → **0.0943 (−2.3%)** | 0.0935 → 0.0965 (+3.2%) | 0.0874 → 0.0968* | 0.0841 → **0.0795 (−5.5%)** |

### Проверки и паритет

- 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261204-210109`, `198 s`): **100 % побайтовое совпадение (`cmp` exit 0)** по `npc-day.csv` и `npc-day-events.csv` с эталоном `.bench/npc-day-parity-20261204-101958/`.
- Все 7 C++-контрактов (включая `gothic-instance-storage-contract`, `gothic-render-rig-test` — 38 233 проверки), `engine-platform-link`, `engine-rpg-link`, `engine_layers.py`, `debt.py` и `check.py run --all` (21 тест) — зелёные.

