# Параллелизация CPU-тика NPC, пула `Workers` и подготовки команд кадра

- **Дата:** 2026-12-04
- **Ветка:** `feat/parallel-npc-cpu-prep` (от `origin/main` = `80a9956f6`, после PR #2028 и #2029)
- **Цель производительности:** движение к целевому ориентиру **1 000 000 индивидуальных NPC при 120 FPS (8,33 мс/кадр)** без каких-либо заметных игроку упрощений и со строгим побитовым 24-часовым паритетом симуляции (`npc-day-parity`).
- **Стенд проверок:** исключительно удалённые машины **Ryzen 3950X** (сборка Linux Vulkan, C++-контракты, `scripts/perf.sh`, `scripts/island.sh`, e2e) и **`dev-ubuntu`** (безэкранный 24-часовой `npc-day-parity`), без прогонов и сборок на MacBook.

---

## 1. Корневые узкие места по коду

1. **Накладные расходы пула `Workers` (`OpenGothic/common/utils/workers.{h,cpp}`):**
   - Каждый вызов `parallelFor` / `parallelTasks` аллоцировал `std::function<void(void*,size_t)>` для крупных замыканий (например `updateNpc` в `WorldObjects::updateAnimation`).
   - Каждый из 16 воркеров захватывал `std::mutex sync` на завершении (`complete()`), даже когда завершался не последним; при `parallelTasks(N)` вызывающий поток уходил в `std::this_thread::yield()` вместо участия в работе, а при `N > MAX_THREADS` требовал `N` пробуждений.
   - Конструктор всегда создавал 16 потоков независимо от `maxThreads()`.
   - Отсутствовала защита от вложенного вызова `parallelFor`/`parallelTasks` из воркера.
2. **Параллельный prefetch движения NPC (`worldobjects_npctick.cpp`):**
   - Дефолтный порог `OPENGOTHIC_PARALLEL_MOVE` стоял в `256` движущихся NPC; на средних скоплениях (64–255 одновременно идущих NPC) read-only запросы Jolt оставались последовательными.
   - Понижение дефолтного порога до `64` (с быстрым пропуском скана 7/8 тиков при `lastMovingNativeCount < 32` и выключателем `OPENGOTHIC_PARALLEL_MOVE=0`) сохраняет `0` накладных расходов в спокойном Хоринисе и включает параллельный prefetch на скоплениях в 4× раньше при **100 % побитовом 24-часовом паритете**.
3. **Холостой скан `npcBodyCandidatesOrder` в `WorldObjects::catchUpAnimation` (`worldobjects.cpp`):**
   - Условие `!animLodPinned.empty()` почти всегда истинно в Хоринисе из-за дальних стычек монстров, даже когда ни один закреплённый боец не имеет `bodySuspended()`. Замена на точную проверку `pinnedBodySuspended` убирает лишнюю причину запуска скана.
4. **Последовательная CPU-подготовка кадра (`WorldView::preFrameUpdate`, `PfxObjects`, `LightGroup`, `VisualObjects`):**
   - `pfxGroup.tickEmitters` и `gLights.tick` + `gLights.ensureSpatialGrid()` полностью независимы до фазы `PfxBucket::buildSsbo()`.
   - `PfxBucket::buildSsbo()` брал мьютекс `LightGroup::sync` и мутировал `spatialStamp` при чтении ближайших источников света, что не позволяло вызывать его параллельно.
   - `VisualObjects::preFrameUpdateTrees()` обходил `treeIds` строго в один поток даже на сценах с тысячами деревьев (при lock-free `DrawClusters::markClusters`).

---

## 2. Реализация (финальный Раунд 3)

1. **`Workers` (`common/utils/workers.{h,cpp}`, `tests/workers_test.cpp`):**
   - Заменили `std::function` на zero-alloc трамплин `(WorkFn, const void* workCtx)`.
   - Сохранили быстрое одиночное пробуждение через `sync` (`notify_all()` при `active >= numWorkers`, `notify_one()` × `active` при `active < numWorkers` — без 16 отдельных мьютексов/futex-вызовов на главном потоке).
   - Только последний завершившийся воркер берёт `sync` для `workDone.notify_one()` (минус 15/16 захватов мьютекса на каждом проходе анимации); вызывающий поток проверяет `completedWorkers.load(acquire) == active` без захвата `sync` на быстром пути.
   - Вызывающий поток участвует в `parallelTasks(N, fn)` через work-stealing `indexedLoop()` (при `N <= 1` — без пробуждения пула; при `N > 1` будятся `min(N - 1, numWorkers)` воркеров).
   - Добавлен `thread_local bool inWorkerThread` (безопасный рекурсивный fallback), создание ровно `maxThreads()` потоков, и стресс-тест 64 подряд `parallelTasks` с крупным замыканием в `workers_test.cpp`.
2. **Движение NPC и `catchUpAnimation` (`worldobjects_npctick.cpp`, `worldobjects.cpp`):**
   - Дефолтный порог `OPENGOTHIC_PARALLEL_MOVE` = `64` (`=0` выключает, `numWorkers = min(maxW, (n + 15) / 16)`, чанк `4`).
   - Точный фильтр `pinnedBodySuspended` в `WorldObjects::catchUpAnimation`.
3. **Параллельная подготовка кадра (`lightgroup.{h,cpp}`, `pfxobjects.{h,cpp}`, `pfxbucket.{h,cpp}`, `worldview.cpp`, `visualobjects.cpp`):**
   - `LightGroup::ensureSpatialGrid()` + lock-free read-only `LightGroup::nearLightsReadOnly(...)` (стековая дедупликация 64 записей + overflow-вектор, без захвата `sync` и без мутации `spatialStamp`).
   - `PfxObjects::tick` разделён на `tickEmitters(ticks)` + `buildAllSsbo(bool parallel)` (параллельно при `≥ 16` непустых бакетах с `nearLightsReadOnly`) и `worthParallelTick()` (порог по активным динамическим частицам `≥ 200`).
   - `WorldView::preFrameUpdate` (выключатель `OPENGOTHIC_PARALLEL_PREP=0`): перекрывает `pfxGroup.tickEmitters` с `gLights.tick` + `gLights.ensureSpatialGrid()` через `Workers::parallelTasks(2, ...)`, затем вызывает `pfxGroup.buildAllSsbo(true)`.
   - `VisualObjects::preFrameUpdateTrees()` распараллеливает проход по `treeIds` чанками по 64 при `treeIds.size() >= 256` (при `OPENGOTHIC_PARALLEL_PREP != 0` и `!verify`).

---

## 3. Итерации и замеры на Ryzen 3950X + `dev-ubuntu`

### 3.1. Диагностика Раундов 1–2 и эффект исправлений Раунда 3

- **Раунд 1** (`.bench/perf-20261204T124012Z-20904`): `workWait.notify_all()` + `workerSpinIters=128` будил все 16 потоков даже на `parallelTasks(2)`, расходуя cgroup `CPUQuota=400%` (`market active_cpu = 2.691 мс`).
- **Раунд 2** (`.bench/perf-20261204T130203Z-55685`): 16 отдельных `WorkerSlot` (`16× mutex + cv.notify_one()`) убрали спин, но замедлили 16-поточные раздачи `animation_npc_pass` на `+0.012…+0.024 мс` (`market active_cpu = 2.757 мс`).
- **Симметричный A/B/C/C/B/A на одном бинарнике (`market`, `.bench/perf-20261204T131852Z-80365`, 2 раунда на вариант):** подтвердил, что смещение против отчёта Wave 3 было связано с другой сборкой/базой, а внутри одного бинарника `on` стабильно быстрее `off`: `world_pre_frame 0.227 → 0.206 мс` (**`−9.3%`**), `encode_main 0.491 → 0.465 мс` (**`−5.3%`**), `active_cpu 2.652 → 2.597 мс` (**`−0.055 мс` / `−2.1%`**).
- **Раунд 3 (итоговый)** (`.bench/perf-20261204T140308Z-55108`): возврат одиночного `sync`-wake + 1 lock на завершении ускорил `active_cpu` против Раунда 2 на **`−0.145 мс`** в `market`, **`−0.043 мс`** в `market-walk` и **`−0.083 мс`** в `combat`.

### 3.2. Итоговые замеры на Ryzen 3950X + RTX 3080 (1080p)

#### 4-сценовый прогон Раунда 3 (`.bench/perf-20261204T140308Z-55108`)

| Сцена | `tick` (мс) | `world_logic` (мс) | `finish_step` / `anp` (мс) | `world_pre_frame` (мс) | `encode_main` (мс) | `encode_record` (мс) | `active_cpu` (мс) | vs Раунд 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | `0.979` | `0.764` | `0.452 / 0.305` | **`0.208`** | **`0.468`** | `0.644` | **`2.612`** | **`−0.145 мс` (−5.3%)** |
| `market-walk` | **`0.908`** | **`0.697`** | `0.530 / 0.356` | **`0.252`** | **`0.497`** | `0.524` | **`2.520`** | **`−0.043 мс` (−1.7%)** |
| `forest` | `0.866` | `0.699` | `0.509 / 0.351` | `0.136` | `0.417` | `0.629` | `2.484` | `+0.002 мс` |
| `combat` | `0.889` | `0.688` | `0.418 / 0.291` | `0.161` | `0.389` | `0.511` | **`2.255`** | **`−0.083 мс` (−3.6%)** |

#### Однобинарные симметричные A/B (`off` vs `on`, 2 раунда, прогретый GPU)

| Сцена | Прогон | `tick` (`off → on`) | `finish_step` (`off → on`) | `world_pre_frame` (`off → on`) | `active_cpu` (`off → on`) | Δ `active_cpu` | `frame_mean` (`off → on`) |
|---|---|---:|---:|---:|---:|---:|---:|
| `market` | `perf-20261204T131852Z-80365` | `1.001 → 0.988` | `0.444 → 0.436` | `0.227 → 0.206` (**−9.3%**) | `2.652 → 2.597` | **`−0.055 мс` (−2.1%)** | `5.197 → 5.190` |
| `forest` | `perf-20261204T141758Z-81127` | `0.836 → 0.811` | `0.494 → 0.477` | `0.123 → 0.132` | `2.410 → 2.356` | **`−0.054 мс` (−2.2%)** | `5.197 → 5.152` |

### 3.3. 24-часовой паритет симуляции (`dev-ubuntu`, headless lockstep)

- Прогон Раунда 3 (`.bench-out/npc-day-parity-r3`, 201 с, exit 0) vs последовательный контроль `OPENGOTHIC_PARALLEL_MOVE=0` (`.bench-out/npc-day-parity-serial-move`, 194 с, exit 0):
  - `npc-day.csv`: **304 318 строк — 100 % побитовое совпадение** (`cmp` exit 0).
  - `npc-day-events.csv`: **12 265 строк — 100 % побитовое совпадение** (`cmp` exit 0).

### 3.4. Контракты, приёмка и стражи

- **C++ контракты на Ryzen (`~/gothic-ai/e2e/3l7ailbg/build`):** `gothic-workers-test` (9/9, включая стресс-тест 64 раунда `parallelTasks`), `gothic-taa-test` (13 481), `gothic-anim-tail-test`, `gothic-instance-storage-contract`, `gothic-physics-contract`, `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link` — все зелёные.
- **Стражи:** `engine_layers.py check --base origin/main` (`2 → 2`, `+0` нарушений), `debt.py check --base origin/main` (PASS), `check.py plan` (0 затронутых Python-тестов).
- **`scripts/island.sh` на Ryzen:** **PASS** (`passed: true`, `835/835` проверок, `900` кадров, `1 495` прослеженных путей, `forbidden_paths: []`, `failures: []`).
