# Архитектурный шаг 2: многопоточный предрасчёт read-only физики `MoveAlgo` и non-throwing `WayHeights::tryProfile`

Дата: 2026-12-02  
Базовый коммит: `1d7e2f186` (после PR #1985, #1988, #1993).

## 1. Профиль `world_logic_ns` (эталон с числами)

Живой `sample` (1 мс, `gothic-body-runner` на `1d7e2f186`, `NEWWORLD.ZEN`):
- **`city_scale` (`1 448` сэмплов в `WorldObjects::tick`, `1 306` в `WorldObjects::tickNpcs`):**
  - `MoveAlgo::tick` / `MoveAlgo::implTick`: **`626 / 1 306` (`48.0%` всего `tickNpcs`)**:
    - `DynamicWorld::NpcItem::tryMove`: **`250` сэмплов (`19.1%`)** — основное время уходит в Jolt `CollisionWorld::hasCollision` по статической геометрии мира.
    - `MoveAlgo::rayMain` → `DynamicWorld::landRay`: **`156` сэмплов (`12.0%`)** — 100% read-only Jolt `BroadPhaseQuadTree::CastRay`.
    - `MoveAlgo::tickCharacterVirtual`: `~90` сэмплов (`6.9%`, только NPC в радиусе 20–22 м от героя).
    - `MoveAlgo::onMoveFailed` / `testSlide`: `41` сэмпл (`3.1%`).
  - `WayMatrix::groundProfile` → `WayHeights::profile`: **`89` сэмплов (`6.8%` всего `tickNpcs`)**:
    - на рёбрах с разрывом опоры или сменой этажа `WayHeights::profile` стреляет до 32+ лучей, форматирует длинную строку, бросает `std::runtime_error` (`__cxa_throw` = **`18` сэмплов**!) и **не кэширует отказ** — следующие обращения к тому же ребру повторяют лучи и исключение заново.
  - Презентация внутри `Npc::tick` (`updateMouth` / `updateGestures` / `updateBlink` / `updateQuiver`): **`< 1%`** (0 веток ≥ 15 сэмплов).
- **`day30` (`408` реальных сэмплов симуляции в `tickNpcs`, без `fflush` стенда):**
  - `MoveAlgo::tick`: **`~200 / 408` (`49%`)** — те же `tryMove` + `landRay` + `CharacterVirtual`.

## 2. Как это решается и ловушки

### Часть A: `WayHeights::tryProfile` + negative-кэш
- Добавляем `const Profile* WayHeights::tryProfile(..., std::string* error = nullptr)` с in-memory картой `failedProfiles` (`ProfileKey → std::string`). Формат дискового кэша `.profiles` не меняется.
- `WayHeights::profile(...)` остаётся тонкой обёрткой поверх `tryProfile`, бросающей `std::runtime_error`, поэтому все контракты (`gothic-wayheights-contract`) работают без изменений.
- `Npc::implSimpleGoTo` вызывает `owner.tryGroundProfile(..., &error)` вместо `try { owner.groundProfile(...) } catch(...)` — 0 `__cxa_throw` и 0 повторных серий из 32 лучей на известных проблемных рёбрах.

### Часть B: Двухфазное движение (`ParallelMovePrefetch` → детерминированный `tickNpcs`)
- **Проверка потокобезопасности по коду:** `CollisionWorld::updateAabbs()` — пустой `const` no-op; `CollisionWorld::rayCast`, `CollisionWorld::hasCollision`, `CollisionWorld::capsuleBlockEmpty`, `DynamicWorld::landRay`, `DynamicWorld::waterRay`, `Npc::animMoveSpeed`, `Pose::animMoveSpeed` — полностью `const` и lock-free для параллельного чтения во время `WorldObjects::tickNpcs` (до `CollisionWorld::tick`).
- **Ловушка 1 — мутации тел Jolt во время `tickNpcs`:** ранний NPC в тике может открыть дверь (`setObjMatrix`), создать рэгдолл или сломать разрушаемый vob.
  - *Решение:* счётчик `uint64_t CollisionWorld::geometryEpoch`, инкрементируемый на каждом добавлении/удалении/сдвиге тела в Jolt (`CollisionBody` мутаторы, `createBody`/`destroyBody`, `Ragdoll` создание/удаление/restore, `CollisionWorld::tick`). При потреблении предрасчёта проверяется `prefetch.epoch == physic->geometryEpoch()`: любое изменение геометрии за 1 такт инвалидирует оставшиеся предрасчёты.
- **Ловушка 2 — детерминированный паритет при отличии предсказанного шага `dp`:** если скрипт, поворот или столкновение с другим NPC изменили `pos0`, `to`, `dy` или `stepHeight` хоть на 1 ULP, предрасчёт НЕ применяется.
  - *Решение:* каждый слот `MovePrefetch` хранит точные ключи `(epoch, from, to, count)` для `tryMove`, `(epoch, landPos, landDy)` для `landRay` и `(epoch, waterPos, waterStepHeight)` для `waterRay`. Потребление идёт только при точном побитовом совпадении; иначе — мгновенный fallback в обычный вызов Jolt.
- **Ловушка 3 — порядок `normal` в `DynamicWorld::hasCollision`:** `world->hasCollision` перезаписывает `out.normal` (не суммирует с `npcList`), поэтому при точном попадании на шаге `k` подстановка `(hitNormal, hitVob, landCol = true)` даёт побитово идентичный `CollisionTest`.
- **Ловушка 4 — границы слоёв (`engine_layers.py`):** `DynamicWorld::MoveWorldPrefetch` и `NpcItem::prefetchMove` живут в слое `platform` (только геометрические типы и существующий forward-decl `Interactive*`); предсказание `Npc`/`MoveAlgo` и вызов `Workers::parallelTasks` живут в слое `rpg` (`worldobjects_npctick.cpp`, `movealgo.cpp`). Новых нарушений слоёв `+0`.
- **Ловушка 5 — скрытый эксклюзивный мьютекс Jolt `BroadPhaseQuadTree::mQueryLocks` и thundering herd `Workers::execWork` (выявлено живым `sample`):**
  - Даже `GetNarrowPhaseQueryNoLock()` в Jolt заходит в `BroadPhaseQuadTree::{CastRay,CollideAABox,...}`, который берёт `shared_lock lock(mQueryLocks[mQueryLockIdx])`. На libc++/macOS `std::shared_mutex` использует внутренний эксклюзивный `pthread_mutex`, что дало **83% времени (`708/855` сэмплов)** в `__psynch_mutexwait`/`__psynch_mutexdrop` при 10–16 потоках. Решение: `BroadPhase::SetReadOnlyQueries(bool)` в vendored Jolt (по аналогии с существующим `CastAABoxNoLock`/`FindCollidingPairs`), включаемый только на время `DynamicWorld::ReadOnlyQueryScope` при гарантированном отсутствии параллельных мутаций, плюс `NoLock`-путь в `CollisionWorld::raySweep`.
  - `Workers::execWork` звал `workWait.notify_all()` и будил все 16 потоков пула при `taskCount < 16` (на 10-ядерном Mac это вызывало скачки барьера `p99 = 8–25 мс`). Замена на `notify_one()` ровно по `taskCount` сняла скачки (`max = 1.21 мс` на `city_scale`) и ускорила `parallel_animation_ns` на `5–7%`.
  - При малом числе движущихся NPC (`< 256`) чтение структур `Npc`/`MoveAlgo` с других ядер выбивает L1/L2-кэш основного потока; порог запуска по умолчанию выставлен в `256` движущихся NPC.
- **Выключатель для A/B:** `OPENGOTHIC_PARALLEL_MOVE=0` отключает параллельный pre-pass; по умолчанию порог `256` (положительное число ≥ 16 задаёт явный порог).

## 3. План реализации

1. `WayHeights::tryProfile` + `failedProfiles`, `WayMatrix::tryGroundProfile`, `World::tryGroundProfile`, перевод `Npc::implSimpleGoTo`.
2. `BroadPhase::SetReadOnlyQueries` / `PhysicsSystem::SetReadOnlyQueries` (vendored Jolt), `CollisionWorld::geometryEpoch()` + `setReadOnlyQueries(bool)` (`NoLock` в `rayCast`/`raySweep`/`hasCollision`/`capsuleBlockEmpty`) и `DynamicWorld::ReadOnlyQueryScope`; `DynamicWorld::NpcItem::MoveWorldPrefetch`, `prefetchMove()` и потребление в `implTryMove()`.
3. `Workers::execWork`: точечное пробуждение `notify_one()` по `taskCount` вместо `notify_all()` при `taskCount < MAX_THREADS`.
4. `MoveAlgo::MovePrefetch` (land + water + world), `prefetchMoveQueries()`, потребление в `MoveAlgo::rayMain()` / `waterRay()` / `tryMove()`.
5. `WorldObjects::prefetchNpcMovement()` с work-stealing (пачками по 4) на `Workers::parallelTasks` (при `n >= 256`, `numWorkers <= maxThreads - 1`) в начале `WorldObjects::tickNpcs()`.

## 4. Критерии приёмки

- **100% побайтный паритет:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` нетайминговых расхождений `FrameProfile`, байт-в-байт `npc-day.csv` (`2ffbfc2987d0ec49`) и `npc-day-events.csv` (`05b2ec40e6a58e1d`).
  - 24ч `npc-day-parity` (`dev-ubuntu`): байт-в-байт между `OPENGOTHIC_PARALLEL_MOVE=0` и `=1` (`npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76` на базе `1d7e2f186` после PR #1991), без регрессии `wall_s`.
- **Контракты и слои:** `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-wayheights-contract`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` (обязательно — затронут слой `platform`), `engine_layers.py` (`+0`), `debt.py`, `scripts/check.py run`.

## 5. Результаты замеров

### Mac A/B против базового `1d7e2f186` (2 перемежающихся прохода, `lockstep`, `--game-parity`)

| Сценарий | `world_logic_ns` медиана (до → после) | `npc_full_tick_ns` | `npc_simplified_tick_ns` | `parallel_animation_ns` | Нетайминговые diffs |
|---|---|---|---|---|---|
| **`city_scale`** (1500+ NPC, 241 кадр) | **`5832.1 → 4846.8 мкс` (`-16.90%`, `-985 мкс`)** | **`1197.0 → 852.6 мкс` (`-28.77%`)** | **`4146.4 → 2952.0 мкс` (`-28.80%`)** | `1467.9 → 1389.2 мкс` (`-5.36%`) | **`0`** |
| **`day30`** (3726 кадров) | **`436.1 → 430.8 мкс` (`-1.21%`)** | `184.8 → 179.3 мкс` (`-3.00%`) | `184.2 → 179.1 мкс` (`-2.77%`) | `256.7 → 239.8 мкс` (`-6.60%`) | **`0`** (CSV байт-в-байт: `2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) |
| **`tower`** (241 кадр) | `924.5 → 929.3 мкс` (`sum -5.32%`, `p2 -8.6%`) | `328.3 → 315.7 мкс` (`-3.84%`) | `505.0 → 477.5 мкс` (`-5.46%`) | `437.5 → 404.0 мкс` (`-7.64%`) | **`0`** |
| **`city`** (241 кадр) | тихий `p2`: `1079.7 → 1001.5 мкс` (`-7.2%`) | `p2: 471.3 → 427.6 мкс` | `p2: 500.0 → 465.6 мкс` | `p2: 595.1 → 518.3 мкс` | **`0`** |

- На `city_scale` параллельный pre-pass (`npc_pre_tick_ns = 566 мкс`) снимает `1539 мкс` однопоточной физики (`full + simp`), давая чистый выигрыш **`-985 мкс/кадр` (`-16.9%` `world_logic_ns`, `-14.5%` суммы)** и масштабируется с ростом числа активных NPC.

### 24 ч `npc-day-parity` на `dev-ubuntu` (6 vCPU, headless lockstep)

| Прогон | `wall_s` | `npc_full_tick_ms` | `npc_simplified_tick_ms` | `npc-day.csv` | `npc-day-events.csv` |
|---|---|---|---|---|---|
| `main` до PR #1991 (`172022`) | `191.92 s` | `37 320.7 ms` | `29 371.9 ms` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` |
| Ветка (`OPENGOTHIC_PARALLEL_MOVE=0`, `191850`) | **`184.78 s`** (`-3.7%`) | `36 746.8 ms` | `28 494.2 ms` | **`5dcf93ad69210be0`** | **`7c700f8a7530de76`** |
| Ветка (по умолчанию, порог `256`, `192836`) | **`189.88 s`** (`-1.1%`) | `36 822.4 ms` | `28 819.4 ms` | **`5dcf93ad69210be0`** | **`7c700f8a7530de76`** |

- Прогоны `OPENGOTHIC_PARALLEL_MOVE=0`, `=1` (порог 32) и по умолчанию (порог 256) **100% побайтово идентичны** (`5dcf93ad69210be0` / `7c700f8a7530de76`); сдвиг хешей относительно `172022` вызван ранее влитым PR #1991 (`feat/active-ragdoll-v2-stage5`), что дополнительно подтверждено байт-в-байт `day40` против точного коммита `1d7e2f186` (`base == off == on = 469781533db302b1` / `d31dc8fe67221fdb`).

### Контракты, `island.sh` и стражи

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (`35 233` assertions), `gothic-wayheights-contract` (`5 249/5 249` byte-identical), `gothic-workers-test` (`9` cases), `engine-platform-link`, `engine-rpg-link` — все зелёные.
- `scripts/island.sh` (Ryzen): `passed: true`, `835` assertions, `1 489` traced paths, `forbidden_paths: []`, `failures: []`.
- `scripts/debt.py check --base origin/main` — ок; `scripts/engine_layers.py check --base origin/main` — `2 → 2 (+0)`, `0` файлов платформы у VM; `scripts/check.py run` — `51 passed`.
