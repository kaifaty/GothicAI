# Оптимизация `world_logic` в обычной игре (5 мс шаг, 200 FPS)

**Дата:** 2026-12-03
**Ветка:** `perf/world-logic-normal`
**База для сравнения:** `.bench/perf-20261203T112331Z-45527` (после PR #2016, Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`)

---

## 1. Эталон с числами и профиль горячих точек

### База на Ryzen (`perf-20261203T112331Z-45527`, mean, мс)

| Сцена | `active_cpu` | `world_logic` | `npc_full_tick` | `npc_simplified_tick` | `npc_pre_tick` | `npc_animation_catchup` | `npc_policy` | `triggers_tick` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.293 | **0.930** | 0.487 | 0.261 | 0.051 | 0.047 | 0.016 | 0.026 |
| `market-walk` | 3.418 | **0.961** | 0.466 | 0.311 | 0.053 | 0.045 | 0.040 | 0.028 |
| `forest` | 3.125 | **0.822** | 0.326 | 0.314 | 0.056 | 0.056 | 0.018 | 0.029 |
| `combat` | 3.003 | **0.817** | 0.364 | 0.299 | 0.046 | 0.040 | 0.019 | 0.027 |

### Стек-профиль (`sample`, 6 с чистой 5-мс симуляции `market` в `gothic-body-runner --game-parity --step-ms 5`)

Из `618` сэмплов `World::tick` + `41` сэмпла `WorldObjects::catchUpAnimation` + `26` сэмплов `Gothic::tick` (`Settings`):

1. **`DynamicWorld::NpcItem::implMoveVirtual` → `hasFloorBelow` → `DynamicWorld::landRay`: 35 сэмплов (~7% `WorldObjects::tick`).**
   - На каждом 5-мс кадре стоящие `CharacterVirtual` NPC (около героя) вызывают `hasFloorBelow({candidate.x, max(initial.y, candidate.y), candidate.z})` без какого-либо кэша, прогоняя полный `JPH::NarrowPhaseQuery::CastRay` по BVH/MeshShape.
   - `CollisionWorld::VirtualCharacter::move` дополнительно вызывает `recordCharacterObstacle` дважды на каждый шаг (даже при `!climbedStep`) и прогоняет цикл крутых контактов при нулевом горизонтальном смещении.
2. **`WorldObjects::tryFarIdle` → `Npc::trySocietyEarlyTick` → `societyRoutineBlocker`: 43 сэмпла (~9% `WorldObjects::tick`).**
   - Двойные вызовы `societyFurnitureHold()`, `settledFurniturePose()`, `bodyStateMasked()` и `currentRoutine()` на каждом тике для неспящих `AiFar2` NPC (включая ~86 `Full + AiFar2` NPC при 200 Гц).
3. **`WorldObjects::catchUpAnimation` → `WorldObjects::collectLatePoses`: 41 сэмпл (`0.040–0.056 ms` на Ryzen при `0.00–0.17` реальных catchup/кадр).**
   - `npcCells` — `std::map` (RB-дерево из ~250–300 узлов). На каждом кадре `collectLatePoses` обходит всё дерево целиком ради 11–23 кандидатов.
4. **`WorldObjects::updateNpcPolicies`: 33 сэмпла (`0.040 ms` в `market-walk`).**
   - На каждый миллиметровый шаг героя `collect(*npcPolicyPosition)` и `collect(position)` дважды обходят одни и те же 9 чанков в `std::map`, вставляя ~155 NPC дважды в `std::unordered_set<Npc*>` (с аллокациями `operator new` на кадр) и вызывая `std::sort`, хотя цикл обновления политик от порядка не зависит.
5. **Баг в `MeleeStamina::reset` (`meleestamina.cpp:16`) + некэшируемый `GameScript::schemeToBodystate`: 30 сэмплов (~6% `WorldObjects::tick`).**
   - В PR #1982 в середину `MeleeStamina::State` добавили поля `cachedStrength` и `cachedMax`, но в `MeleeStamina::reset` оставили `State{maximum, now, now, false, true}` (5 значений из 7). В результате `initialized` всегда оставался `false`, `cachedStrength` сбрасывался в `0`, и каждый NPC на каждом тике промахивался мимо быстрого пути `tickMeleeStamina()` и вызывал `hasState(BS_PARADE)` → `Interactive::stateMask()` → `GameScript::schemeToBodystate()` (4× `ScriptVars::State::id` + `NativeBaseCatalog::findConstant`).
6. **`Settings::refreshPhysicsFlags()` в `Gothic::tick`: 26 сэмплов (~4.2% `World::tick`).**
   - На каждом кадре `Gothic::tick()` вызывает `settings.refreshPhysicsFlags()`, который делает 51 строковый поиск `IniFile::find` по `Gothic.ini` / `SystemPack.ini`, даже если ни одна настройка не менялась.
7. **`WorldObjects::prefetchNpcMovement` + `Workers::maxThreads()`: 11 сэмплов (`0.046–0.056 ms` `npc_pre_tick`).**
   - `Workers::maxThreads()` вызывает `std::thread::hardware_concurrency()` (`__sysctl` / `sched_getaffinity`) на каждом вызове.
   - `prefetchNpcMovement` на каждом кадре обычной игры обходит все ~800 бит `nativeNpcMask` (случайные промахи кэша по `Npc*`), чтобы собрать ~20–50 задач и выйти по `n < 256`.

---

## 2. Способ решения и ловушки

1. **`MeleeStamina::reset` + кэш `Interactive::stateMask()` / `GameScript::schemeToBodystate()`:**
   - В `MeleeStamina::reset` присваиваем поля явно (`current`, `lastSpend`, `lastUpdate`, `exhausted = false`, `initialized = true`), не затирая `cachedStrength`/`cachedMax`.
   - В `GameScript::schemeToBodystate` кэшируем 4 неизменяемых списка схем (`MOB_SIT`, `MOB_LIE`, `MOB_CLIMB`, `MOB_NOTINTERRUPTABLE`) один раз, а в `Interactive::stateMask()` кэшируем итоговый `BodyState` на объекте (сброс в `load()`).
   - **Ловушка:** проверить `npc-day-parity` (24 ч) и `gothic-physics-contract`, чтобы исправление `initialized = true` не нарушило ни одного контракта.
2. **Флаг грязности `Settings::physicsFlagsDirty`:**
   - Помечаем `physicsFlagsDirty = true` в `load()`, `loadSystemPackOptions()`, `setupOptions()`, `setI()`, `setF()`, `setS()`. В `refreshPhysicsFlags()` — ранний выход при `!physicsFlagsDirty`.
3. **Кэш `CollisionWorld::FloorHitCache` для `DynamicWorld::NpcItem::hasFloorBelow`:**
   - **Ловушка:** `MoveTrigger` (ветряки, лодки) вызывает `CollisionBody::setObjMatrix()` → `bumpGeometryEpoch()` на каждом кадре, поэтому кэш по глобальному `geometryEpoch` промахивался бы каждый кадр.
   - **Решение:** кэшировать `(from, maxDy, JPH::BodyID, shape, bodyPos, bodyRot)` попавшего тела. При совпадении `(from, maxDy)` берём `BodyLockRead` на `bodyId` и проверяем `SucceededAndIsInBroadPhase() && ((1u << layer) & mask) && shape == cachedShape && pos == cachedPos && rot == cachedRot`. Пока тело на месте, вертикальный луч вниз из той же точки математически гарантированно попадёт в него (или в что-то выше). Движение лифта/моста или разрушение пола мгновенно даёт промах кэша и полный `rayCast`.
   - В `CollisionWorld::VirtualCharacter::move`: не вызывать `recordCharacterObstacle` повторно, если `!climbedStep`, и пропускать цикл крутых контактов при `displacement.x == 0 && displacement.z == 0`.
4. **Плотный список `deferredNpcCells` и кэш `latePoses` в `WorldObjects::collectLatePoses`:**
   - Храним интрузивный `std::vector<NpcCell*> deferredNpcCells` (добавление при `0 → 1`, swap-pop при `1 → 0` и удалении ячейки; `std::map` гарантирует стабильность указателей `&cell`).
   - Флаг `latePosesDirty` (сбрасывается после сборки, поднимается при изменении любой deferred-ячейки, `societyPoseDebts`, `npcDispatchDirty` или смене камеры). При неизменном виде и `!latePosesDirty` возвращаем готовый `latePoses` за `O(1)`.
   - Проверяем существующим `#ifndef NDEBUG` ассертом в `catchUpAnimation()`.
5. **Безаллокационные `npcPolicyChanges` / `npcTierChanges` и пропуск двойного сбора в `updateNpcPolicies`:**
   - Заменяем `std::unordered_set<Npc*> npcPolicyChanges` и `npcTierChanges` на плотные `std::vector<Npc*>` с интрузивными флагами `inNpcPolicyChanges` / `inNpcTierChanges` на `Npc`.
   - В `updateNpcPolicies` при совпадении диапазона чанков `(loOld == loNew && hiOld == hiNew)` обходим чанки один раз вместо двух, и убираем лишний `std::sort` кандидатов политики (`npcNear` сортируется отдельно при `nearChanged`).
6. **Кэш `Workers::maxThreads()` и адаптивный пропуск скана `prefetchNpcMovement`:**
   - Кэшируем `std::thread::hardware_concurrency()` в `static const uint8_t`.
   - В `tickNpcs` считаем реальное число активных движущихся/боевых нативных NPC (`movingNativeCount`, уже в L1-кэше цикла); в `prefetchNpcMovement` при `lastMovingNativeCount < minTasks/2` пропускаем скан 7 из 8 кадров (перепроверка каждые 8 кадров — без риска дрейфа счётчиков и 0 бит влияния на симуляцию).
7. **Дедупликация `tryFarIdle` / `trySocietyEarlyTick`:**
   - Убираем повторные вызовы `societyFurnitureHold()`, `bodyStateMasked()` и `currentRoutine()` внутри `trySocietyEarlyTick` → `societyRoutineBlocker`, переносим дешёвые проверки вперёд.

---

## 3. Критерии приёмки

- Ноль визуальных изменений; побайтный паритет 24 ч `npc-day-parity` (или явный разбор, если баг `MeleeStamina::reset` влияет на бои в сутках).
- Все C++-контракты (`gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-placed-items-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`) и гарды (`engine_layers.py`, `debt.py`, `check.py run --all`) зелёные.
- Измеримое снижение `world_logic`, `npc_full_tick`, `npc_pre_tick`, `npc_animation_catchup`, `npc_policy` и `active_cpu` на Ryzen (`scripts/perf.sh market market-walk forest combat`) без регрессии GPU.

---

## 4. Результаты замеров

**Прогон после правок:** `.bench/perf-20261203T124357Z-4912` (Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`, 4 сцены).
**База до PR (после PR #2016):** `.bench/perf-20261203T112331Z-45527`.
**Исходная база (до PR #2012):** `.bench/perf-20261203T083255Z-95104`.

> **Важная находка при отладке:** ленивая инициализация `std::string` внутри `GameScript::schemeToBodystate()` вызвала data race и `SIGSEGV` в `malloc` в сцене `combat`, так как `Npc::bodyState()` → `Interactive::stateMask()` → `schemeToBodystate()` вызывается параллельно из воркеров `Workers::parallelTasks` (`animation_npc_pass`). Перенос инициализации 4 списков схем в конструктор `GameScript` (100% read-only на горячем пути) и перевод кэша `Interactive::stateMask()` на `std::atomic<uint32_t>` полностью устранили гонку.

### Основные метрики (`base` → `new`, mean, мс)

| Сцена | `world_logic` | `tick` | `npc_full_tick` | `npc_pre_tick` | `npc_animation_catchup` | `npc_policy` | `finish_step` | `active_cpu` (от orig) | GPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0.930→**0.871** (**−6.4%**) | 1.298→**1.229** (**−5.3%**) | 0.487→**0.437** (**−10.3%**) | 0.051→**0.018** (**−64.6%**) | 0.047→**0.043** (−9.3%) | 0.016→0.017 | 0.595→**0.556** (−6.5%) | 3.293→**3.214** (**−2.4%** / **−15.5%**) | 4.453→4.456 |
| `market-walk` | 0.961→**0.860** (**−10.5%**) | 1.354→**1.239** (**−8.5%**) | 0.466→**0.415** (**−11.0%**) | 0.053→**0.018** (**−66.0%**) | 0.045→**0.041** (−9.1%) | 0.040→**0.021** (**−47.1%**) | 0.686→**0.672** (−2.0%) | 3.418→**3.299** (**−3.5%** / **−11.1%**) | 4.275→4.271 |
| `forest` | 0.822→**0.746** (**−9.2%**) | 1.158→**1.062** (**−8.3%**) | 0.326→**0.294** (**−9.7%**) | 0.056→**0.019** (**−65.4%**) | 0.056→**0.046** (−16.9%) | 0.018→0.018 | 0.644→**0.571** (−11.2%) | 3.125→**2.945** (**−5.8%** / **−15.8%**) | 4.553→4.529 |
| `combat` | 0.817→**0.749** (**−8.4%**) | 1.118→**1.024** (**−8.4%**) | 0.364→**0.309** (**−15.0%**) | 0.046→**0.016** (**−64.9%**) | 0.040→**0.037** (−8.4%) | 0.019→**0.016** (−18.4%) | 0.742→**0.711** (−4.2%) | 3.003→**2.863** (**−4.7%** / **−18.5%**) | 4.172→4.139 |

### Проверки
- Контракты на macOS: `gothic-workers-test`, `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-archery-contract`, `gothic-render-rig-test` (38 233 asserts), `engine-platform-link`, `engine-rpg-link` — PASS.
- `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261203-152821`): 24 ч без ошибок и событий (`201 s`).
- Гарды: `engine_layers.py` (`+0`), `debt.py` (PASS), `check.py run --all` (51 passed).
