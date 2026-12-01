# Оптимизация `physics_ns`, `prepare_ns`, `cloth_ns` и `BodyController::tick`

Заметка к ветке `perf/physics-and-prepare` (база: `origin/main` `71a39ca06`, после PR #1952).

## 1. Базовые замеры и CPU-профиль (`origin/main` `71a39ca06`)

Mac (`gothic-body-runner --game-parity --mode lockstep`, `NEWWORLD.ZEN`):

| Сценарий | `physics_ns` (med / sum) | `cloth_ns` (med / sum) | `water_ns` (med / sum) | `prepare_ns` (med / sum) | `world_logic_ns` (med / sum) |
| --- | ---: | ---: | ---: | ---: | ---: |
| `day30` (3726 кадров) | `260.2 us` / `994.95 ms` | `2.1 us` / `9.05 ms` | `10.2 us` / `40.93 ms` | `53.0 us` / — | `687.9 us` / `3200.28 ms` |
| `city` (241 кадр) | `734.1 us` / `181.03 ms` | `334.5 us` / `85.32 ms` | `12.9 us` / `3.25 ms` | `133.2 us` / `46.60 ms` | `1427.0 us` / `830.62 ms` |
| `tower` (241 кадр) | `283.0 us` / `70.19 ms` | `0.0 us` / `0.00 ms` | `—` | `90.8 us` / `35.46 ms` | `1060.8 us` / `654.61 ms` |
| `city_scale` (241 кадр, 2553 NPC) | `1596.9 us` / `364.81 ms` | `341.9 us` / `87.46 ms` | `70.1 us` / `13.81 ms` | `783.8 us` / `205.60 ms` | `7747.2 us` / `2390.42 ms` |

4-секундный `sample` (1 мс, главный поток) на `day30` (1034 сэмпла) и `city_scale` (1899 сэмплов) показал конкретные причины затрат:

1. **Перестройка широкой фазы Jolt (`QuadTree::UpdatePrepare` → `BuildTree`) и `FindCollidingPairs`:**
   - В `day30` `JPH::PhysicsSystem::Update` занимает `98/129` сэмплов `DynamicWorld::tick`, из них **`60/98`** — `QuadTree::UpdatePrepare` → `BuildTree` (включая `36` сэмплов на нулевом пути `PhysicsSystem.cpp:197`!) и `25/98` — `BroadPhaseQuadTree::FindCollidingPairs`.
   - Причина 1: `C_LivingBody` лежит в том же `dynamicLayer`, что и `~241` спящих предметов, `~387` спящих подвижных вобов и спящие трупы. Каждое движение костей живого NPC помечает весь `dynamicLayer` грязным и заставляет Jolt перестраивать дерево из ~750 тел на каждом сабстепе `1/60 с`, а `FindCollidingPairs` проверяет кости `C_LivingBody` друг с другом.
   - Причина 2: `CollisionWorld::tick` ставит `dynamicRagdolls = any_of(!body->isKinematic())` без проверки `!body->isSleeping()`. В `NEWWORLD.ZEN` со старта есть 3 мёртвых NPC; уснув через ~2 с, они навсегда держат `collisionSteps = 2` (удвоенное число сабстепов Jolt на каждом тике `1/60 с`!). Для `rigidFragments` уже используется проверка `!body->isSleeping()`.
2. **Последовательная симуляция ткани (`Cloth::finishFrame` → `prepareStep` → `CustomUpdate`):**
   - В `city` и `city_scale` `cloth_ns` составляет `335–342 us/кадр` (`46%` всей физики в `city`, `51/286` сэмплов физики в `city_scale`).
   - 7 городских флагов (`NW_CITY_FLAG_01`, по 289 частиц × 8 сабстепов) считаются последовательно на главном потоке, хотя слой `C_Cloth` не сталкивается ни с какими телами (`ShouldCollide == false`), `mUpdatePosition == false`, а `OnSoftBodyContactAdded` пишет только в `body.contacts` конкретного экземпляра.
3. **Лишние проходы по спящим предметам и `prepareBuoyancy`:**
   - В конце `CollisionWorld::tick` цикл синхронизации предметов обходит весь `rigid` (~630 тел с учётом подвижных вобов), аллоцирует `std::vector<JPH::BodyID>`, берёт `BodyLockRead` на каждое тело и вызывает `host->setPhysicsMatrix(*item, matrix)` даже для неизменных спящих предметов (`5/129` сэмплов в `day30`).
   - В `prepareBuoyancy` (`water_ns = 70.1 us` в `city_scale`) для каждого из ~630 спящих тел вызывается `BodyInterface::IsActive` с блокировкой, а по всем кинематическим `ragdolls` идёт внутренний цикл по 24 частям, который сразу выходит по `rig->isKinematic()`.
4. **`WorldObjects::prepareRagdolls()` и `Pose::isStanding()` (`124/1899` сэмплов, `783.8 us` в `city_scale`):**
   - **`84/124` сэмплов** в `prepareRagdolls()` — это `Npc::usesSimplifiedMovement()` → `nativeMobsiTransition()` → `Pose::isStanding()`, который при каждом вызове делает до 14 сравнений `std::string == const char*` (`_platform_strlen`) по имени последовательности, и вызывается до `BS_MOBINTERACT | BS_CLIMB`.
   - Дополнительно для каждого Full-NPC `usesSimplifiedMovement()` перевычисляется 4 раза подряд (`prepareRagdolls` → `prepareRagdoll` → `updateRagdollQuestAnchor` → `prepareLivingBody`).
5. **`BodyController::pumpWatchdogs()` в `Npc::tick()` (`47/1899` сэмплов, 2.5% кадра `city_scale`):**
   - `BodyController::tick()` вызывает `pumpWatchdogs()` на каждом тике каждого NPC; `pumpWatchdogs()` делает `Clock::now()` (`clock_gettime`) до проверки, что `pending` и `leases` пусты.

## 2. Способ решения

1. **Изоляция `C_LivingBody` в отдельный слой широкой фазы `livingLayer(3)`** ([collisionworld_internal.h](../../OpenGothic/common/physics/collisionworld_internal.h)):
   - `GetNumBroadPhaseLayers() = 4`. `C_LivingBody → livingLayer`.
   - `BroadPhaseFilter::ShouldCollide` в точности соответствует `LayerPairFilter`: `C_LivingBody` проверяется только против `dynamicLayer` (не против `livingLayer` и не против `staticLayer`); с `livingLayer` проверяются только `C_Item`, `C_Ragdoll`, `C_MovableVob`.
   - `QueryBroadPhaseFilter` включает `livingLayer` при `(mask & (1u << C_LivingBody)) != 0`.
2. **Не удваивать `collisionSteps` из-за спящих динамических ragdoll** ([collisionworld.cpp](../../OpenGothic/common/physics/collisionworld.cpp)):
   - `dynamicRagdolls` проверяет `!body->isKinematic() && !body->isSleeping()` (как `activeFragments`). Импульсы (`AddImpulse`) приходят раньше в `prepareKinematicStep`, поэтому разбуженный попаданием труп сразу получает `collisionSteps = 2`.
3. **Параллельный шаг независимых тканей через `JPH::JobSystem`** ([collisionworld.h](../../OpenGothic/common/physics/collisionworld.h), [collisionworld.cpp](../../OpenGothic/common/physics/collisionworld.cpp), [cloth.cpp](../../OpenGothic/common/physics/cloth.cpp)):
   - `CollisionWorld::jobSystem()` открывает существующий `impl->jobs` (уважающий `OPENGOTHIC_PHYSICS_THREADS=0`).
   - В `Cloth::finishFrame()` при `>= 2` активных `stepPending` тканях и `jobs.GetMaxConcurrency() > 1` шаги `stepBody` запускаются параллельно через `JobSystem::Barrier` (100% детерминированный и побитово идентичный результат).
4. **Быстрые пути синхронизации предметов и плавучести** ([collisionworld.h](../../OpenGothic/common/physics/collisionworld.h), [collisionworld.cpp](../../OpenGothic/common/physics/collisionworld.cpp), [collisionworld_water.cpp](../../OpenGothic/common/physics/collisionworld_water.cpp)):
   - Синхронизация предметов идёт по `rigidItems` с переиспользуемым буфером `itemSyncIds` и флагом `itemSyncedSleeping` (пропускает `Matrix4x4` + `setPhysicsMatrix` для неизменных спящих предметов, сохраняя проверку `disable`).
   - `prepareBuoyancy` использует `GetBodyInterfaceNoLock().IsActive()` на главном потоке, отсекает кинематические `ragdolls` до обхода их 24 частей и отслеживает `anyInWater` для мгновенного выхода из `waterSteps` и `finishBuoyancy`.
5. **Предвычисленный `Animation::Sequence::standingAnim` + быстрый `prepareRagdolls`** ([animation.h](../../OpenGothic/common/graphics/mesh/animation.h), [animation.cpp](../../OpenGothic/common/graphics/mesh/animation.cpp), [pose.cpp](../../OpenGothic/common/graphics/mesh/pose.cpp), [npc_movement.cpp](../../OpenGothic/common/world/objects/npc_movement.cpp), [npc_ragdoll.cpp](../../OpenGothic/common/world/objects/npc_ragdoll.cpp), [npc.h](../../OpenGothic/common/world/objects/npc.h), [worldobjects.cpp](../../OpenGothic/common/world/worldobjects.cpp)):
   - `standingAnim` вычисляется один раз в `Animation::setupIndex()`; `Pose::isStanding()` сводится к чтению одного флага.
   - `Npc::nativeMobsiTransition()` сначала проверяет биты `BS_MOBINTERACT | BS_CLIMB`, затем `!pose.isStanding()`.
   - `WorldObjects::prepareRagdolls()` вычисляет `usesSimplifiedMovement()` один раз на NPC и передаёт в внутренние проходы без повторных проверок.
6. **Ранний выход `BodyController::tick` и `pumpWatchdogs`** ([bodycontroller.cpp](../../OpenGothic/common/game/bodycontroller.cpp)):
   - Выход до `Clock::now()`, когда `pending.empty() && leases.empty()`.

## 3. Критерии приёмки

- **Контракты и слои:** `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`, `engine_layers.py` (`+0` нарушений), `debt.py`, `check.py run`, Ryzen `scripts/island.sh` (слой `platform`).
- **Паритет:** 100% побайтовое совпадение `npc-day.csv`, `npc-day-events.csv`, `activity_events` на Mac `day30` и на 24-часовом `dev-ubuntu` `npc-day-parity`; чистый проход `society-walk-handoff` и `far-fight` (`Worst events: none`).
- **Ускорение:** измеримое снижение `physics_ns`, `cloth_ns`, `water_ns`, `prepare_ns`, `world_logic_ns` на Mac A/B (`day30`, `city`, `tower`, `city_scale`) и `wall_s`/`other_wall` на `dev-ubuntu`.

## 4. Результаты замеров

### 4.1. Контракты, слои и автономный остров
- `gothic-physics-contract`: **passed** (`exit 0`).
- `gothic-ragdoll-contract --water`: **passed** (`exit 0`).
- `gothic-archery-contract`: **passed** (`exit 0`).
- `gothic-render-rig-test`: **35 233 assertions passed** (`exit 0`).
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py`: **2 нарушения (`+0`)**.
- `scripts/debt.py check --base origin/main`: чисто.
- `python3 scripts/check.py run`: **27 passed**.
- **Ryzen `scripts/island.sh` (слой `platform`):** `island_program` (`835` проверок, `passed: true`) + прогон под `strace` (`900` кадров, `crossings: 4`, `loads: 14`, `unloads: 5`, `jumps: 1`, `landings: 1`, `traced_paths: 1488`, `forbidden_paths: []`, `failures: []`, `passed: true`).

### 4.2. Mac `day30` (3726 кадров, `NEWWORLD.ZEN`, `--game-parity --mode lockstep`)
- **Паритет:** `npc-day.csv`, `npc-day-events.csv` и все игровые счётчики `npc-scale-end.json` (`zs`, `routine`, `far_idle_*`, `society_walk_*`, `npc_native_*`) — **100% побайтово/точно идентичны** базе `71a39ca06` (единственное отличие в мета-счётчике `FrameProfile`: `water_calls: 3 → 2`, т.к. `finishBuoyancy` выходит до открытия зоны при `!anyBuoyancyWet`).

| Зона `FrameProfile` | До (`71a39ca06`) sum / med | После sum / med | Δ sum / Δ med |
| --- | ---: | ---: | ---: |
| `physics_ns` | `1127.42 ms` / `299.1 us` | **`756.67 ms` / `199.7 us`** | **`-32.88%` / `-33.25%`** |
| `prepare_ns` | `278.13 ms` / `63.7 us` | **`244.32 ms` / `56.3 us`** | **`-12.16%` / `-11.64%`** |
| `world_logic_ns` | `3794.75 ms` / `856.1 us` | **`3611.65 ms` / `816.0 us`** | **`-4.83%` / `-4.69%`** |
| `npc_simplified_tick_ns` | `1808.01 ms` / `405.5 us` | **`1714.27 ms` / `384.5 us`** | **`-5.18%` / `-5.17%`** |
| `npc_full_tick_ns` | `1231.76 ms` / `283.9 us` | **`1168.93 ms` / `267.4 us`** | **`-5.10%` / `-5.79%`** |
| `sync_ns` | `23.66 ms` / `6.1 us` | **`22.19 ms` / `5.7 us`** | **`-6.17%` / `-6.16%`** |

### 4.3. Mac чередующийся A/B (`city`, `tower`, `city_scale`, 2 прохода = 482 кадра)
- **Паритет:** все не-тайминговые счётчики `FrameProfile` на всех 6 парах идентичны (кроме ожидаемого `water_calls: 3 → 2`).
- **`tower`:** `physics_ns` med **`-32.20%`** (`343.1 → 232.6 us`, p10 **`-34.77%`**, sum **`-33.21%`**); `water_ns` med **`-10.78%`** (p10 **`-16.78%`**); `prepare_ns` med **`-8.51%`** (p10 **`-11.34%`**).
- **`city` (1 поток физики, `bodyrunner` default):** `physics_ns` med **`-16.50%`** (`826.9 → 690.4 us`, p10 **`-28.34%`** `468.7 → 335.9 us`); `prepare_ns` med **`-8.00%`**.
- **`city` (`OPENGOTHIC_PHYSICS_THREADS=4`, как в живой игре `Gothic2Notr`):**
  - `cloth_ns`: med **`-35.27%`** (`348.8 → 225.8 us`), sum **`-31.39%`** (`91.28 → 62.63 ms`).
  - `physics_ns`: med **`-24.35%`** (`806.1 → 609.8 us`), sum **`-23.60%`** (`205.17 → 156.76 ms`).
- **`city_scale` (2553 NPC):**
  - `physics_ns`: med **`-15.09%`** (`1667.5 → 1415.9 us`), p10 **`-26.82%`** (`614.4 → 449.6 us`), sum **`-12.26%`**.
  - `water_ns`: med **`-40.97%`** (`76.2 → 45.0 us`), sum **`-43.73%`**.
  - `prepare_ns`: med **`-30.10%`** (`829.3 → 579.7 us`), sum **`-27.58%`**.
  - `world_logic_ns`: med **`-6.36%`** (`8163.6 → 7644.5 us`, `npc_simplified_tick_ns -6.44%`, `npc_full_tick_ns -4.92%`).

### 4.4. `dev-ubuntu` 24-часовой `npc-day-parity` (headless lockstep, `NEWWORLD.ZEN`)
- **Паритет:** `npc-day.csv` (304 317 строк) и `npc-day-events.csv` (12 264 события) в `.bench/npc-day-parity-20261202-000350` — **100% побайтово идентичны** эталонам PR #1950 (`.bench/npc-day-parity-20261201-182757`) и PR #1952 (`.bench/npc-day-parity-20261201-195622`).

| Прогон | `wall_s` | `full_tot` | `simp_tot` | `other_wall` | `other / (full + simp)` |
| --- | ---: | ---: | ---: | ---: | ---: |
| PR #1950 (`main` база) | `245.02 s` | `42.08 s` | `39.24 s` | `163.70 s` | `2.0130` |
| PR #1952 (anim pass, под нагрузкой) | `252.42 s` | `43.68 s` | `42.02 s` | `166.72 s` | `1.9454` (`-3.36%`) |
| **Эта ветка (`perf/physics-and-prepare`)** | **`232.68 s`** (`-5.04%` к #1950) | `42.10 s` | `39.86 s` | **`150.72 s`** (`-7.93%` к #1950) | **`1.8387`** (**`-5.48%`** к #1952, **`-8.66%`** к #1950) |

- Суммарное ускорение 24-часовых суток на `dev-ubuntu` от базы до PR #1939 (`557.53 s` → `232.68 s`): **×2.40**.
- *(Примечание: `society-walk-handoff` и `far-fight` в `main` после PR #1954 ожидают сейв версии 57–58 при фикстуре версии 55 и не относятся к данной ветке.)*
