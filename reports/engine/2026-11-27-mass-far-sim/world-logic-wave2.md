# `world_logic` wave 2: кэш `landRay`, стационарный fast-path `CharacterVirtual`, O(1) `enableCharacterItems` и `tickNear`

**Цель:** снизить CPU-время зоны `world_logic` в обычной игре (`market`, `market-walk`, `forest`, `combat` при 200 FPS / шаге 5 мс) без каких-либо заметных игроку упрощений — без огрубления поз, без ухудшения физики персонажей и предметов и без расхождений 24-часового паритета NPC.

---

## 1. Базовая линия (после PR #2021, коммит `ed3ffebaa`)

Замер на Ryzen 3950X (`quiet`, Vulkan `1728×1117`, `.bench/perf-20261203T161151Z-67895/report.json`):

| Сцена | `active_cpu` | `world_logic` | `npc_full_tick` | `npc_simplified_tick` | `npc_anim_catchup` | `triggers_tick` | `interactive_tick` | `npc_tick_near` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | 3.581 мс | **0.918 мс** | 0.464 мс | 0.286 мс | 0.045 мс | 0.030 мс | 0.021 мс | 0.010 мс |
| `market-walk` | 3.213 мс | **0.852 мс** | 0.410 мс | 0.307 мс | 0.041 мс | 0.027 мс | 0.019 мс | 0.011 мс |
| `forest` | 4.013 мс | **0.797 мс** | 0.315 мс | 0.327 мс | 0.053 мс | 0.030 мс | 0.022 мс | 0.005 мс |
| `combat` | 2.685 мс | **0.760 мс** | 0.329 мс | 0.304 мс | 0.040 мс | 0.027 мс | 0.020 мс | 0.006 мс |

---

## 2. Профиль CPU (macOS `sample`, 6 с симуляции на `market`, шаг 5 мс)

Из **472** инклюзивных сэмплов внутри `WorldObjects::tick` после PR #2019 и PR #2021:

1. **`MoveAlgo::tickCharacterVirtual` / `CollisionWorld::VirtualCharacter::move` (`90 / 472 = 19.1%`)**
   - `JPH::CharacterVirtual::ExtendedUpdate()` вызывается на каждом тике даже для полностью стоящего NPC (`displacement == {0,0,0}`) на неподвижном статическом поле.
   - Кроме того, в `DynamicWorld::NpcItem::implMoveVirtual` (`dynamicworld_npc.cpp:498-500`) при `accepted == initial` всё равно вызываются `implSetPosition`, `npcList->onMove`, `bulletList->onMoveNpc`, а в `MoveAlgo::tickCharacterVirtual:792` — `npc.setViewPosition`, который каждый тик выставляет `durtyTranform |= TR_Pos` стоящим NPC.
2. **`MoveAlgo::rayMain` → `DynamicWorld::landRay` (`49 / 472 = 10.4%`)**
   - В `movealgo.cpp:1722` кэш сверяется с `physic()->geometryEpoch()`.
   - **Причина 0% hit-rate:** `CollisionWorld::step()` (`collisionworld.cpp:1918`) инкрементирует `geometryEpoch` безусловно на каждом физическом тике, а `CollisionBody::setObjMatrix()` (`collisionworld.cpp:271`) — на каждом вызове (включая дальние мельницы/лодки `MoveTrigger` и запись неизменной матрицы). В итоге кэш промахивается на 100% тиков даже у неподвижных NPC.
3. **`WorldObjects::enableCharacterItems` (`46 / 472 = 9.7%`)**
   - Вызывается из `MoveAlgo::tickCharacterVirtual` при любом изменении `origin`.
   - При `skipPlaced == true` (обычная игра) `items.findStatic(...)` каждый раз обходит всё KD-дерево из ~2331 размещённого предмета, чтобы пропустить их все (`!(skipPlaced && item.isPlacedItem())`).
4. **`WorldObjects::tickNear` (`29 / 472 = 6.1%`)**
   - Полный двойной цикл `|npcNear| × |collisionZn|` (~150 NPC × ~150 зон) на каждом тике с пересчётом `npc.bBox()` и `npc.centerPosition()` внутри внутреннего цикла по зонам.
5. **`WorldObjects::tryFarIdle` + `GameScript::monsterRoutineWindowEnd` (`22 / 472 = 4.7%`)**
   - `monsterRoutineWindowEnd` на каждом вызове линейно ищет строковым сравнением в `monsterRoutineWindows`, хотя фаза уже найдена в `nativeRoutinePhases`.
   - `Npc::hasRestingBodyActivity()` зовёт `isRestingSleepState(aiState.hint)` (`strlen`/`memcmp`) до более дешёвых проверок.
6. **`Npc::tickAnimationTags` → `syncMeleeShadowSwing` (`21 / 472 = 4.4%`)**
   - Для каждого вооружённого человека (стражники, паладины, бандиты) каждый тик вызывает `syncMeleeShadowSwing()`, который аллоцирует `std::vector<Pose::CombatLayer>` в `pose.combatLayers()`, даже когда у NPC нет активного окна удара, `meleeDownStrike == false` и `!visual.pose().isAttackAnim()`.

---

## 3. Архитектура и инварианты корректности

### 3.1. `landscapeStaticEpoch` + трекер смещённых тел `landscapeMask` для `MoveAlgo::rayMain`
- `landscapeMask = C_Landscape | C_Object | C_MovableQuery` содержит **только** статические и кинематические тела (`addCollisionBody`); динамические тела Jolt (`C_Item`, `C_Ragdoll`, `C_MovableVob`, фрагменты) в `landscapeMask` не входят.
- В `CollisionWorld` вводится:
  - `landscapeStaticEpoch` — растёт при `addBody`/`removeBody`/изменении `scale` любого тела из `landscapeMask`, либо при переполнении буфера `movedLandscapeBoxes` (> 64 записей).
  - `movedLandscapeBoxes` — для каждого тела из `landscapeMask`, чья позиция/поворот реально изменились в `setObjMatrix`, хранится единый объединённый AABB (`oldBounds ∪ newBounds`, +2 см) за всю текущую эпоху. Поскольку объединённый AABB не очищается между тиками (только при росте `landscapeStaticEpoch`), он остаётся строго корректным для NPC с любыми паузами (упрощённый каденс, idle parking): луч, который мог задеть тело **до** или **после** его сдвига, гарантированно пересечёт этот AABB и пойдёт в настоящий `landRay`.
  - В `CollisionBody::setObjMatrix` для нединамических тел с неизменными `scale`, `position` и `rotation` пропускается лишний вызов `SetPositionAndRotationWhenChanged`.
- В `MoveAlgo::rayMain` кэш попадает при `cache.epoch == landEpoch && cache.dy == dy && |cache - pos| <= eps && !overlapsMovedLandscape(...)`.

### 3.2. Стационарный fast-path `VirtualCharacter::move` + пропуск no-op в `implMoveVirtual` / `tickCharacterVirtual`
- В `CollisionWorld` аналогично вводится `characterStaticEpoch` и `movedCharacterBoxes` для слоя `characterMask` (`C_Landscape | C_Object | C_Item | C_MovableVob | C_Ragdoll | C_Fragment`):
  - `characterStaticEpoch` растёт при `addBody`/`removeBody`/изменении `scale` любого тела в `characterMask`, а также при `registerRagdoll`/`unregisterRagdoll` или переполнении `movedCharacterBoxes` (> 64 записей).
  - `movedCharacterBoxes` накапливает объединённые AABB тел `characterMask`, сдвинутых через `setObjMatrix`, **а также** в `CollisionWorld::step()` (только если `GetNumActiveBodies(RigidBody) > 0` — в обычной игре обычно 0!) записывает AABB активных динамических тел `characterMask` до и после `system.Update()` (если активных > 16 — просто инкрементирует `characterStaticEpoch`). Это закрывает ловушку «динамическое тело упало рядом со стоящим NPC и заснуло до его следующего тика».
- `VirtualCharacter::move` помечает `staticRestValid = true` только если полный `ExtendedUpdate` завершился в чистом статическом равновесии: `seconds > 0`, `displacement == {0,0,0}`, `!attemptedStairs`, `!needsInitialUpdate`, пустые `passed`/`leaning`/`limitedSteepFaces`, `OnGround`, `!dynamicSupport`, `character.GetPosition() == oldPosition`, `solvedVelocity` около нуля, и **все** активные контакты в `GetActiveContacts()` — со статическими телами (`IsStatic()`).
- При следующем вызове с нулевым `displacement`, без диагностики, при том же `maxSlope` и `characterStaticEpoch`, если расширенный AABB капсулы не пересекает ни `movedCharacterBoxes`, ни текущие активные динамические тела Jolt (`GetNumActiveBodies`), `ExtendedUpdate` пропускается с возвратом точного сохранённого результата равновесия.
- В `implMoveVirtual`: при `accepted == initial` (и без `resumeBody`) пропускаются избыточные `implSetPosition` и `npcList->onMove`; `bulletList->onMoveNpc` вызывается только при непустом `bulletList->body`.
- В `MoveAlgo::tickCharacterVirtual`: `npc.setViewPosition(moved.position)` вызывается только при `moved.position != npc.position()`.

### 3.3. O(1) `WorldObjects::enableCharacterItems`
- В `WorldObjects` поддерживается компактный список `unenabledNonPlacedItems` (предметы в мире с `!isPlacedItem() && !isDynamic()`, в обычной игре 0–5 штук).
- Обновляется при `addItem`, `addItem(VItem)` (исключение после выставления `placedZenId`), `takeItem`, загрузке мира и отключении физики неразмещённого предмета (`onItemPhysicsDisabled`), с ленивой очисткой в `enableCharacterItems`.
- При `skipPlaced == true`: пустой список завершает `enableCharacterItems` за O(1) без обхода KD-дерева; непустой проверяет только эти единицы предметов.

### 3.4. `WorldObjects::tickNear` — префильтрация зон по union-AABB `npcNear`
- За один проход по `npcNear` вычисляются `(center + off, halfSize)` каждого NPC и общий AABB `[nearMin, nearMax]`.
- `collisionZn` фильтруется один раз по пересечению с `[nearMin, nearMax]` (`T_Capsule` пропускается всегда).
- Внутренний цикл проходит только по попавшим зонам (обычно 0–5 вместо ~150), корректно обрабатывая возможное добавление/удаление зон из колбэков.

### 3.5. `Npc::tickAnimationTags` / `Npc::meleeShadowSettled` + `monsterRoutineWindowEnd` / `hasRestingBodyActivity`
- `Npc::tickAnimationTags` зовёт `syncMeleeShadowSwing()` только при `(meleeShadow && meleeShadow->window) || meleeDownStrike || (... && visual.pose().isAttackAnim() && ...)`.
- `Npc::meleeShadowSettled()` считает вооружённого человека устоявшимся при `!meleeDownStrike && !visual.pose().isAttackAnim()`.
- `GameScript::NativeRoutinePhase` хранит прямой указатель `const MonsterRoutineWindow* monsterWindow`, заполняемый один раз в `loadNativeRoutines()`.
- `Npc::hasRestingBodyActivity()` сначала проверяет дешёвые числовые/векторные условия, а перед сравнением строк `aiState.hint` проверяет префикс `'Z'`.

---

## 4. Способ приёмки

1. Сборка на macOS всех целей (`Gothic2Notr`, `gothic-body-runner`, `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `gothic-anim-tail-test`, `engine-platform-link`, `engine-rpg-link`).
2. Все C++-контракты зелёные (включая `gothic-physics-contract` — тесты динамических опор, толкания предметов, падения и лестниц, а также `gothic-anim-tail-test`, `gothic-archery-contract`, `gothic-ragdoll-contract --water`).
3. Проверки с `OPENGOTHIC_ANIM_TAIL_CHECK=1` и `OPENGOTHIC_MELEE_SHADOW_CHECK=1` на 6-секундном `combat` (0 расхождений).
4. `scripts/bench.sh npc-day-parity` на `dev-ubuntu` — 0 регрессий суточного паритета NPC.
5. `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` — устойчивое снижение `world_logic` и `active_cpu` на всех 4 сценах относительно PR #2021 (`.bench/perf-20261203T161151Z-67895`).
6. Гарды: `engine_layers.py`, `debt.py`, `check.py`, `commit_identity.py`.

---

## 5. Результаты замеров

### 5.1. Ryzen 3950X (`quiet`, Vulkan `1728×1117`, `perf-20261203T212513Z-26502` против PR #2021 `perf-20261203T161151Z-67895` и исходной базы `perf-20261203T083255Z-95104`)

| Сцена | `world_logic` (#2021 → wave 2) | `npc_full_tick` | `npc_tick_near` | `finish_step` (#2021 → wave 2) | `active_cpu` (#2021 → wave 2) | `active_cpu` к исх. базе |
| --- | --- | --- | --- | --- | --- | --- |
| `market` | 0.918 → **0.782 мс (-14.8%)** | 0.464 → **0.378 мс (-18.5%)** | 0.010 → **0.001 мс (-87.0%)** | 0.476 → **0.407 мс (-14.5%)** | 3.565 → **3.286 мс (-7.8%)** | 3.990 → **3.286 мс (-17.7%)** |
| `market-walk` | 0.852 → **0.751 мс (-11.9%)** | 0.410 → **0.346 мс (-15.6%)** | 0.011 → **0.001 мс (-87.4%)** | 0.539 → **0.501 мс (-7.1%)** | 3.196 → **3.007 мс (-5.9%)** | 3.743 → **3.007 мс (-19.7%)** |
| `forest` | 0.797 → **0.719 мс (-9.7%)** | 0.315 → **0.277 мс (-11.9%)** | 0.005 → **0.001 мс (-78.4%)** | 0.494 → **0.449 мс (-9.1%)** | 3.998 → **3.966 мс (-0.8%)** | 4.137 → **3.966 мс (-4.1%)** |
| `combat` | 0.760 → **0.712 мс (-6.3%)** | 0.329 → **0.296 мс (-10.1%)** | 0.006 → **0.001 мс (-82.0%)** | 0.436 → **0.419 мс (-3.8%)** | 2.668 → **2.581 мс (-3.2%)** | 3.559 → **2.581 мс (-27.5%)** |

- Бонус на `finish_step` (`-3.8% … -14.5%`) получен за счёт отсечки `meleeShadowSettled()` для небоевых вооружённых людей и пропуска лишнего `npc.setViewPosition()` (снимает ежекадровый `durtyTranform |= TR_Pos` у стоящих NPC).

### 5.2. Контракты, паритет и гарды

- **C++-контракты (macOS):** `gothic-workers-test` (9/9), `gothic-anim-tail-test`, `gothic-render-rig-test` (38 233 проверок), `gothic-archery-contract`, `gothic-ragdoll-contract --water`, `gothic-physics-contract` (включая все тесты `CharacterVirtual` на динамических/качающихся опорах, обломках, ступенях и толкании предметов), `engine-platform-link`, `engine-rpg-link` — **все PASS**.
- **Проверки хвоста анимации и теневых клинков (`combat` 6 с, 8 бандитов):**
  - `OPENGOTHIC_ANIM_TAIL_CHECK=1`: `checked=696214 mismatched=0`;
  - `OPENGOTHIC_MELEE_SHADOW_CHECK=1`: `checked=100000 mismatched=0`.
- **24-часовой паритет `npc-day-parity` (`dev-ubuntu`, `.bench/npc-day-parity-20261204-002400` vs `.bench/npc-day-parity-20261203-152821`):**
  - `same ZS state`: **100.00%** (`first ZS difference: —`, 0 расхождений из 304 028 сэмплов), `same TA`: **100.00%**, `same HP`: **100.00%**, `same inventory`: **100.00%**, `same MOB`: **100.00%** (28 999 / 28 999, `0` расхождений, задержка прибытия `0 / 0 / 0`, застрявших `0`).
  - Позиции: `p50 / p95 = 0.00 / 0.00 м` по всем 1 052 NPC (`max = 0.0 м` первые 7 игровых часов; `simplified` за сутки `0.00 / 0.00 / 0.1 м`).
  - Важный пойманный в ходе приёмки нюанс: при первом прогоне `npc-day-parity` выяснилось, что межскадровый хит `MoveAlgo::rayMain` с порогом `eps = 2 см` заставлял медленно ползающих монстров (`MEATBUG`, `YGIANT_RAT`, `WARAN`) переиспользовать старый `landRay` при шаге `< 2 см`, а перезапись `cache.n = moved.groundNormal` в `tickCharacterVirtual` затирала нормаль луча. Исправление на строгое побитовое равенство `cache.{x,y,z} == pos.{x,y,z}` для межскадрового кэша с восстановлением `cache.n = cache.rayN` (при сохранении `<= eps` внутри одного `geometryEpoch`) полностью устранило расхождение.
- **Гарды:** `engine_layers.py` (`+0`), `debt.py` (**PASS**), `check.py run --all` (`51 passed`), `commit_identity.py` (**PASS**).

