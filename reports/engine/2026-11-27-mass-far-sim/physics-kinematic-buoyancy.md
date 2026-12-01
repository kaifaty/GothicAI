# Исследование: лишняя активность кинематических `C_LivingBody` и лучи воды в `CollisionWorld::tick`

Дата: 2026-12-01  
Ветка: `perf/physics-pre-destr`  
База сравнения: `main` (`dabb58968`, после PR #1932)

## 1. Профиль `CollisionWorld::tick` (эталон с числами)

Микросекундный замер этапов `CollisionWorld::tick()` на Mac (`city`, `tower`, `city_scale`, steady-окно 100 кадров, `dt = 33 мс`, 2 подшага/кадр):

| Сценарий | `rigid` | `ragdolls` | `activeJolt` (`kin` / `dyn`) | `subJolt` | `subBuoy` | `subWake` | `subRag` | `clothF` | `itemSync` |
|---|---:|---:|---|---:|---:|---:|---:|---:|---:|
| `city` | 390 | 13 | `288` (`288` / `0`) | 404.4 мкс | 63.2 мкс | 26.1 мкс | 30.3 мкс | 332.1 мкс | 11.2 мкс |
| `tower` | 388 | 4 | `168` (`168` / `0`) | 303.6 мкс | 53.6 мкс | 13.0 мкс | 21.4 мкс | 1.0 мкс | 9.1 мкс |
| `city_scale` | 390 | 15 | `336` (`288` / `48`) | 2183.6 мкс | 165.5 мкс | 80.5 мкс | 65.2 мкс | 373.5 мкс | 24.0 мкс |

Замер сразу опроверг гипотезу про `keepSleepingItem` (`items=3`, `keep=1.0–3.3 мкс`), но вскрыл три настоящие причины холостой работы физики:

1. **Кинематические кости `C_LivingBody` не деактивируются после остановки (`Ragdoll::finishKinematicStep`, `ragdoll.cpp:1595`)**
   - При создании (`ragdoll.cpp:1176`) кинематический риг добавляется с `DontActivate`.
   - На подшаге 1 (`i=0`) `prepareKinematicStep()` вызывает `MoveKinematic()` для изменившихся костей (Jolt активирует их, если скорость ненулевая).
   - После `system.Update()` `finishKinematicStep()` обнуляет скорости (`SetLinearAndAngularVelocity(id, 0, 0)`), но **не вызывает `DeactivateBodies()`**.
   - В Jolt кинематические тела с нулевой скоростью остаются активными все `mTimeBeforeSleep = 2.0 с` (120 подшагов). Поэтому даже при **нуле динамических тел** (`dyn = 0` в `city` и `tower`):
     - на подшаге 2 (`i=1`, когда `dirty` уже пустой и все скорости = 0) и на кадрах без смены позы в Jolt висят 168–288 «активных» кинематических тел;
     - Jolt не попадает в свой встроенный быстрый путь при нуле активных тел (`PhysicsSystem.cpp:191`: `num_active_rigid_bodies == 0`) и каждый подшаг запускает полный цикл пула потоков, broadphase-поиска и солвера.

2. **`prepareBuoyancy()` делает полные лучи воды и блокировки Jolt для всех 168–288 кинематических костей (`collisionworld_water.cpp:154-176`)**
   - У кинематических костей `target.initialized` навсегда остаётся `false` (так как строка 176 возвращает при `!body.IsDynamic()` до `target.initialized = true` на строке 185).
   - На каждом подшаге (×2 за кадр) для каждой из 168–288 костей выполняются: `BodyLockRead` → `GetWorldSpaceBounds` → **луч `waterSurface(center, bottom, surface)`** → `BodyLockWrite` → и только на строке 176 `if(!body.IsDynamic()) return;` всё выбрасывает.

3. **Холостые проходы в `wakeItems()` и порядок проверок в `itemSync` (`collisionworld.cpp:1210, 1765`)**
   - `wakeItems()` при `active` из 168–288 кинематических тел (0 динамических) аллоцирует `JPH::BodyIDVector`, лочит все тела и пропускает их по `!IsDynamic()`. С деактивацией остановленных кинематических костей и ранним выходом при `GetNumActiveBodies == 0` весь проход схлопывается в O(1) (тем более что `wakeItems()` запускается **до** `prepareKinematicStep()`).
   - В `collisionworld.cpp:1765` `body->keepSleepingItem()` (линейный скан `virtualCharacters`) вызывается до дешёвой проверки `!(Settings::physicsFlags().placedItems && host->isPlacedItem(*item))` — меняем порядок.

## 2. Ловушки и инварианты

- **Активные динамические тела vs деактивированные кинематические кости**: в Jolt деактивированное кинематическое тело остаётся в broadphase (`IsInBroadPhase() == true`), участвует во всех лучах/кастах и сталкивается с любым активным динамическим телом точно так же, как активное кинематическое с нулевой скоростью.
- **Пробуждение спящей мебели/предметов ударом/шагом NPC**: происходит на подшаге 1 во время `system.Update()`, когда `MoveKinematic` уже активировал движущуюся кость с реальной скоростью; на подшаге 2 разбуженный предмет уже активен (динамический), а остановившаяся кость деактивирована с нулевой скоростью.
- **`meleeSubsteps > 0` (`targetFraction < 1.f`)**: деактивируем кость в `finishKinematicStep()` только при `!impl->activeParts[i] && !impl->dirty[i]`, чтобы во время многоподшаговой интерполяции клинка кость не переактивировалась лишний раз.
- **Реакции на удары (`reactionBones`) и `meleeSubsteps`**: `Ragdoll::isKinematic()` возвращает `impl->kinematic && impl->reactionBones.empty()`. В `prepareBuoyancy()` пропускаем `target.rig->isKinematic()` (при `meleeSubsteps == 0`) и дополнительно проверяем `if(!body.IsDynamic()) return;` сразу внутри первого `BodyLockRead`, до `GetWorldSpaceBounds` и `waterSurface`.

## 3. Способ приёмки

1. **Все контракты физики и слоёв**:
   - `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-placed-items-contract`, `gothic-furniture-parts-contract` (или доступные в сборке) — 100% прохождение.
   - `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py`, `scripts/debt.py`.
   - **`scripts/island.sh` на Ryzen** (обязательно для слоя `platform`).
2. **Побайтный паритет**:
   - Mac `day30` — 0 отличий от `main`.
   - `dev-ubuntu` 24ч `npc-day-parity` — 0 отличий (`cmp`) от эталона `main`.
   - Ryzen `society-walk-handoff`, `far-fight` — `Worst events: none`.
3. **Замер производительности (`FrameProfile` A/B на Mac в тихом режиме)**:
   - Снижение `physics` (`water` + `subJolt` + `subWake`) в `city`, `tower`, `city_scale`.

## 4. Результаты замеров

### Контракты, слои и остров
- `gothic-physics-contract`: **passed**.
- `gothic-ragdoll-contract --water`: **passed** (`Water living exclusion active_frames=120 maximum_pose_delta_cm=0 splashes=0`).
- `engine-platform-link`, `engine-rpg-link`: **passed** (25 / 26 смешанных объектов проверены).
- `scripts/engine_layers.py`: **2 нарушения** (0 новых).
- `scripts/debt.py check --base origin/main`: **чисто**.
- `scripts/island.sh` на Ryzen (обязательная проверка слоя `platform`): **passed** (`835` проверок, `0` запрещённых путей из `1 488`, `0` ошибок).

### Побайтный паритет и бенчи
- Mac `day30`: **100% байт-в-байт** (`cmp` 0 отличий от `main`).
- `dev-ubuntu` 24ч `npc-day-parity` (`.bench/npc-day-parity-20261201-075452` vs эталон `main`): **100% байт-в-байт** (`304 317` строк, `12 264` события, 0 отличий).
- Ryzen `society-walk-handoff` (10 с) и `far-fight` (10 с): `Worst events: none`.

### Mac `FrameProfile` (парный A/B `before` = PR #1932 vs `after`, медиана по steady-окну `frames 100..end`, мс/кадр)

| Сценарий | Метрика | `before` (мс) | `after` (мс) | Дельта |
|---|---|---:|---:|---:|
| `city` (идентичная нагрузка: `cloth 0.344 vs 0.341`, `destr 0.069 vs 0.069`) | `water` (`prepareBuoyancy`/`finishBuoyancy`) | 0.0616 | **0.0119** | **−80.7%** (p25 **−79.7%**) |
| `city` | `jolt + other` (`physics - cloth - water - destr`) | 0.522 | **0.412** | **−21.1%** |
| `city` | `physics` всего | 1.008 | **0.835** | **−17.1%** (p25 **−21.5%**) |
| `tower` | `water` | 0.0373 | **0.0103** | **−72.3%** (p25 **−72.7%**) |
| `tower` | `jolt + other` | 0.335 | **0.311** | **−7.2%** |
| `tower` | `physics` всего | 0.416 | **0.390** | **−6.4%** (p25 **−6.8%**) |
| `city_scale` (`after` попал на всплеск нагрузки хоста `+42.9%` по `world_logic`) | `physics / world_logic` | 0.299 | **0.256** | **−14.4%** (норм.) |

