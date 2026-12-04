# `tick` и `world_logic` wave 3: Jolt `kinematicLayer`, отмена лишних `Update(0)`, асинхронный `Cloth`, lock-free `tickNpcs` и `prepareRagdolls`

**Цель:** снизить CPU-время вне `world_logic` внутри `tick` (`physics` `0.195–0.245 мс`, `cloth` `0.057–0.082 мс`, `prepare` `0.047–0.062 мс`, `triggers_tick` `0.025–0.028 мс`) и убрать избыточную синхронизацию Jolt в `world_logic` (`0.712–0.782 мс`) при 200 FPS без каких-либо заметных игроку упрощений.

---

## 1. Базовая линия (после PR #2023, коммит `3c7ca6653`)

Замер на Ryzen 3950X (`quiet`, Vulkan `1728×1117`, `.bench/perf-20261203T212513Z-26502/report.json`):

| Сцена | `active_cpu` | `tick` | `world_logic` | `physics` | `cloth` | `prepare` | `triggers_tick` | `finish_step` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | 3.286 мс | **1.134 мс** | 0.782 мс | **0.235 мс** | **0.057 мс** | **0.057 мс** | 0.027 мс | 0.407 мс |
| `market-walk` | 3.007 мс | **1.119 мс** | 0.751 мс | **0.245 мс** | **0.082 мс** | **0.062 мс** | 0.025 мс | 0.501 мс |
| `forest` | 3.966 мс | **1.046 мс** | 0.719 мс | **0.229 мс** | **0.078 мс** | **0.053 мс** | 0.028 мс | 0.449 мс |
| `combat` | 2.581 мс | **0.995 мс** | 0.712 мс | **0.195 мс** | 0.005 мс | **0.047 мс** | 0.026 мс | 0.419 мс |

---

## 2. Найденные узкие места (по коду и CPU-профилю `sample`)

1. **`CollisionWorld::tick` → `JPH::BroadPhaseQuadTree::UpdatePrepare` / `QuadTree::BuildTree` (`48` сэмплов, львиная доля `physics` `0.195–0.245 мс`)**
   - В `CollisionWorldInternal::LayerInterface` все тела `C_Object` (включая ~5–30 кинематических `MoveTrigger` — мельницы, лодки, ворота, лифты) лежат в том же слое широкой фазы `staticLayer(0)`, что и ~15 000 статических тел ландшафта и vob'ов.
   - На каждом кадре (200 Гц) `MoveTrigger::tick` зовёт `setObjMatrix`, Jolt помечает `staticLayer` флагом `mIsDirty = true`, а `CollisionWorld::tick` вызывает `system.Update(...)` на **каждом** кадре (включая 2 из 3 кадров при `!advanced` с `dt = 0`!). В итоге Jolt **перестраивает всё 15-тысячное статическое QuadTree с нуля 200 раз в секунду**.
   - Кроме того, в конце `CollisionWorld::tick` цикл по `rigidItems` каждый кадр копирует все спящие размещённые предметы в `itemSyncIds` и берёт на каждый `JPH::BodyLockRead`, даже когда `GetNumActiveBodies(RigidBody) == 0` и ни один предмет не требует синхронизации.
2. **`Cloth::finishFrame` (`180` сэмплов на macOS, `0.057–0.082 мс` на Ryzen)**
   - `SoftBodyMotionProperties::CustomUpdate` + `finishBody` (`158 / 180` сэмплов) выполняется синхронно на главном потоке внутри `CollisionWorld::tick` (при `pending.size() == 1` — даже без пула потоков!). При этом `C_Cloth` не добавляется в широкую фазу Jolt и не сталкивается ни с одним слоем (`ShouldCollide == false`), а его вершины нужны только для рендера (`encode_main`) уже после `finish_step` (`0.40–0.50 мс`).
   - В `Cloth::prepareFrame` фрустум-проверка `impl->visibility` вызывается до проверки радиуса `distance <= instRadius`.
   - В `ClothVisual::State::update` на каждом из 200 кадров/с пересчитывается постоянный rest-pose `crossProduct` + `dotProduct` для знака нормали каждого треугольника, при `weight >= 1.f` делается лишняя проекция `referenceTransform` и двойная нормализация, а `Settings::getF/getI` дергаются в `reference()` каждый кадр.
3. **Запросы Jolt в `WorldObjects::tickNpcs` берут `std::shared_mutex` и `BodyLockRead` на одном потоке**
   - Во время `WorldObjects::tickNpcs` фоновый шаг Jolt не выполняется — все запросы и редкие мутации идут строго последовательно на главном потоке (а внутри `prefetchNpcMovement` уже стоит `ReadOnlyQueryScope`).
   - Сделав `CollisionWorld::setReadOnlyQueries(bool)` счётчиком вложенности (`readOnlyQueryDepth`) и обернув `WorldObjects::tickNpcs` в `ReadOnlyQueryScope` (с сохранением `rayCount`), мы убираем `mQueryLocks` и блокировки тел на каждом `landRay` / `hasCollision` / `hasFloorBelowCached` / `CharacterVirtual` внутри `world_logic`.
4. **`WorldObjects::prepareRagdolls` (`0.047–0.062 мс`, `37` сэмплов)**
   - ~400 `Simplified`-NPC в `nativeNpcMask` каждый кадр заходят в `prepareRagdollAndLiving()`, дважды вызывая `usesSimplifiedMovement()`, чтобы немедленно выйти по проверкам в `prepareRagdollImpl()` и `prepareLivingBodyImpl()`.
   - В `updateRagdollQuestAnchor` проверка 250-мс интервала (`now - ragdollQuestSampleTick < 250`) стоит после 10 проверок флагов и `Settings::physicsFlags()` (которые в `prepareRagdollImpl` читаются 6 раз на NPC).
   - В `prepareLivingBodyImpl` при `currentInteract == nullptr && !livingWasInteracting` сканируются слои позы тремя проходами (`isStanding`, `BS_MOBINTERACT`, `BS_CLIMB`), хотя достаточно проверить `BS_MOBINTERACT`.
5. **`MoveTrigger::calcTransform` (`13/15` сэмплов `triggers_tick`)**
   - Вычисляет `slerp` даже при `autoRotate == true`, когда `fr.rotation` не используется.

---

## 3. Архитектура и инварианты корректности

1. **Пятый слой широкой фазы Jolt `kinematicLayer(4)` (`kKinematicObjectLayer = 15`)**
   - В `CollisionWorld::addBody`: если `body.categoryId == DynamicWorld::C_Object && type == JPH::EMotionType::Kinematic`, телу назначается внутренний Jolt-слой `kKinematicObjectLayer = 15` → `kinematicLayer(4)`. `CollisionBody::category()` остаётся `DynamicWorld::C_Object`.
   - Хелпер `logicalCategory(JPH::ObjectLayer)` возвращает `C_Object` для `kKinematicObjectLayer`, сохраняя побитово идентичную фильтрацию во всех фильтрах (`LayerPairFilter`, `BroadPhaseFilter`, `QueryLayerFilter`, `QueryBroadPhaseFilter`), контактах, запросах и `bodyDigest`.
2. **Умный `broadphaseNeedsMaintenance` для `!advanced` кадров в `CollisionWorld::tick`**
   - Флаг `broadphaseNeedsMaintenance` взводится при структурных изменениях широкой фазы (`addBody`, `removeBody`, `SetShape`, `registerRagdoll`, `unregisterRagdoll`) и сбрасывается после `system.Update(...)`.
   - На 2 из 3 кадров при 200 FPS (`!advanced`) `system.Update(0.f, 1, ...)` вызывается только при `broadphaseNeedsMaintenance == true`. На каждом 60-Гц кадре (`advanced == true`) `system.Update(1/60, ...)` продолжает регулярно балансировать динамический и кинематический слои.
3. **Пропуск скана спящих `rigidItems` в `CollisionWorld::tick`**
   - Флаг `rigidItemsSyncDirty` сбрасывается после прохода, в котором все `rigidItems` оказались спящими, синхронизированными (`itemSyncedSleeping`), размещёнными (`placedItems && isPlacedItem`) и без `itemRecovered`; взводится при добавлении/удалении/мутации `C_Item` или при `GetNumActiveBodies(RigidBody) > 0` или при выключении `placedItems`.
4. **Асинхронный шаг `Cloth` + быстрые пути `ClothVisual`**
   - В `CollisionWorld::tick(dt, deferCloth)`: при `deferCloth == true` (выставляет `World::tick`) `Cloth::beginAsyncStep()` после `system.Update(...)` запускает 30-Гц задачи `prepareBody + finishBody` в `JPH::JobSystem` (даже для 1 ткани!) и возвращает управление, не блокируя `tick`.
   - `World::updateAnimation(dt)` вызывает `wdynamic->finishCloth()` в конце `finish_step` (после ~0.45 мс работы `Destruction`, `WorldSound`, `WorldObjects::updateAnimation`), когда воркер ткани уже завершил расчёт; `finishCloth()` ждёт барьер (~0 мс) и применяет `body.update(...)` на главном потоке.
   - Все мутаторы/снимки/деструктор `Cloth` (и `CollisionWorld::tick` с `deferCloth == false` по умолчанию для `gothic-cloth-contract`) вызывают `waitAsyncStep()`, гарантируя отсутствие гонок.
   - В `ClothVisual`: предвычисленный `geometry->triangleSign` (0 rest `crossProduct`/`dotProduct` в кадре), кэш параметров ветра, быстрый путь `weight >= 1.f` (1 нормализация вместо 2) и пропуск повторных `setVisible`/`setObjMatrix`.
5. **Вложенный `ReadOnlyQueryScope` в `WorldObjects::tickNpcs` + оптимизация `prepareRagdolls` / `MoveTrigger`**
   - Счётчик `readOnlyQueryDepth` в `CollisionWorld::setReadOnlyQueries`; сохраняем инкремент `rayCount` при `readOnlyQueryDepth == 1` (однопоточный главный поток) и пропускаем только в параллельных фазах (`parallelReadOnly`).
   - Единый быстрый выход для `Simplified` в `Npc::prepareRagdollAndLiving`, перенос проверки 250 мс в начало `updateRagdollQuestAnchor`, локальный кэш `Settings::physicsFlags()` и 1-проходный `BS_MOBINTERACT` в `prepareLivingBodyImpl`, пропуск `slerp` при `autoRotate` в `MoveTrigger::calcTransform`.

---

## 4. Способ приёмки

1. Сборка на macOS всех целей (`Gothic2Notr`, `gothic-body-runner`, `gothic-physics-contract`, `gothic-cloth-contract`, `gothic-ragdoll-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `gothic-anim-tail-test`, `engine-platform-link`, `engine-rpg-link`).
2. Все C++-контракты зелёные (обязательно включая `gothic-cloth-contract` и `gothic-physics-contract`).
3. `scripts/island.sh` (затронут слой `platform` / физика) + гарды `engine_layers.py` (`+0`), `debt.py` (PASS), `check.py run --all`.
4. `scripts/bench.sh npc-day-parity` на `dev-ubuntu` — строгий 24-часовой паритет NPC без регрессий.
5. `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` — устойчивое снижение `physics`, `cloth`, `prepare`, `world_logic`, `tick` и `active_cpu` против PR #2023 (`.bench/perf-20261203T212513Z-26502`).

---

## 5. Результаты замеров

### 5.1. Уточнение по первому прогону на Ryzen (`perf-20261204T072013Z-57397`)

Первый прогон подтвердил резкое падение `physics` (−43…−68%) и `cloth` (−27…−48%), но показал, что перенос `Cloth::finishFrame()` в `World::updateAnimation` перенёс `0.034–0.052 мс` (до `0.128 мс` в `forest/view-2`) вычисления нормалей и упаковки буфера деформации ткани в `finish_step` на каждом кадре 200 FPS (в том числе на кадрах без 30 Гц шага Jolt).

Доработка: добавлен `Cloth::Instance::setAsyncPrepareCallback` и `ClothVisual::State::prepareDeformation` (до 4 воркеров `JPH::JobSystem` внутри `Cloth::beginAsyncStep`) — для активных видимых тканей с `weight >= 1.0` интерполяция вершин, барицентрическая интерполяция `coarsePhysics`, пересчёт нормалей по предвычисленному `triangleFlip` и упаковка `Vec4 deformation` выполняются в фоне параллельно с `Destruction`/`WorldSound`/`WorldObjects::updateAnimation`, а главный поток в `finishCloth()` лишь передаёт готовый буфер в `clothView.setDeformation`. В `ClothVisual::~ClothVisual()` добавлен `clearCallbacks()` с `waitAsyncStep()`, гарантирующий, что `State` всегда разрушается на главном потоке.

### 5.2. Итоговый замер Ryzen 3950X (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`)

Сравнение: исходная база до серии оптимизаций (`.bench/perf-20261203T083255Z-95104`) → PR #2023 (`.bench/perf-20261203T212513Z-26502`) → волна 3 (`.bench/perf-20261204T074539Z-2262`), все числа в мс/кадр:

| Сцена | `physics` (#2023 → w3) | `cloth` (#2023 → w3) | `prepare` (#2023 → w3) | `tick` (#2023 → w3) | `tick+finish` (#2023 → w3) | `top4_cpu` (orig → #2023 → w3) |
|---|---:|---:|---:|---:|---:|---:|
| `market` | 0.235 → **0.104** (−55.6%) | 0.057 → **0.026** (−55.3%) | 0.057 → **0.051** (−11.2%) | 1.134 → **0.985** (−13.1%) | 1.541 → **1.417** (−8.0%) | 3.692 → 2.838 → **2.692** (−5.1% / −27.1%) |
| `market-walk` | 0.245 → **0.098** (−60.1%) | 0.082 → **0.032** (−60.7%) | 0.062 → **0.059** (−4.9%) | 1.119 → **1.010** (−9.7%) | 1.620 → **1.557** (−3.9%) | 3.601 → 2.857 → **2.827** (−1.1% / −21.5%) |
| `forest` | 0.229 → **0.077** (−66.3%) | 0.078 → **0.050** (−35.7%) | 0.053 → **0.049** (−9.1%) | 1.046 → **0.914** (−12.6%) | 1.495 → **1.414** (−5.4%) | 3.395 → 2.680 → **2.603** (−2.9% / −23.3%) |
| `combat` | 0.195 → **0.119** (−38.8%) | 0.005 → **0.004** (−30.7%) | 0.047 → **0.043** (−8.3%) | 0.995 → **0.948** (−4.7%) | 1.414 → **1.359** (−3.9%) | 3.417 → 2.453 → **2.419** (−1.4% / −29.2%) |

`top4_cpu` = `tick + finish_step + encode_main + encode_record`. Суммарно по серии PR #2012..#2023 + волна 3 чистая работа CPU в `market` и `combat` снизилась на **−1.00 мс** (−27.1% / −29.2%). В `market-walk` `p99` кадра снизился с `5.877 → 5.585 мс` (−5.0% к PR #2023, −14.0% к базе).

### 5.3. Проверки корректности

- **C++ контракты (macOS):** `gothic-workers-test` (9/9), `gothic-anim-tail-test`, `gothic-render-rig-test` (38 233 asserts), `gothic-archery-contract`, `gothic-cloth-contract` (`collision_steps_pose_delta_cm=0`, `cadence_pose_delta_cm=0`, `anchor_drift_cm=0`), `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `engine-platform-link`, `engine-rpg-link` — все зелёные.
- **24-часовой паритет `npc-day-parity` (`dev-ubuntu`, `.bench/npc-day-parity-20261204-101958` vs `.bench/npc-day-parity-20261204-002400`):** 1052 NPC, 304 028 замеров — **100.00%** `same ZS`, **100.00%** `same TA`, **100.00%** `HP`/`inventory`, ошибка позиции `0.00 / 0.00 / 0.0 м`, `0` из `1052` расхождений, wall `192 → 189 с`.
- **Гарды:** `engine_layers.py` (`+0`), `debt.py` (PASS), `check.py run --all` (45/45).
