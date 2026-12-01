# Исследование: горячие точки шага мира вне `Npc::tick` (`Destruction`, `CollisionWorld::tick`, `prepareRagdolls`, `syncRagdolls`, `WorldSound::tick`)

Дата: 2026-12-01  
Ветка: `perf/world-step-other-wall`  
База сравнения: `main` (`6451541c7`, после PR #1947)

## 1. Профиль `FrameProfile` по 4 сценариям (`day30`, `city`, `tower`, `city_scale`)

После PR #1939, #1942 и #1947 в 24ч `npc-day-parity` на `dev-ubuntu` `npc_full_tick` (`42.53 с`) и `npc_simplified_tick` (`40.31 с`) вместе занимают `32.4%`, а оставшиеся **`172.87 с` (`67.6%`)** приходятся на шаг физики, подготовку/синхронизацию рэгдоллов, звук и проход анимации.

Замеры `FrameProfile` на `main` (`6451541c7`):

| Зона | `day30` (сумма, 3726 кадров) | `city` (med, 120 кадров) | `tower` (med, 120 кадров) | `city_scale` (med, 120 кадров) | Причина |
|---|---:|---:|---:|---:|---|
| `physics_ns` (всего) | **`1 416.9 мс`** | **`875.9 мкс`** | **`442.5 мкс`** | **`2 277.2 мкс`** | `CollisionWorld::tick` + `Destruction` + `Cloth` + `NpcBodyList::tickAabbs` |
| ↳ `destruction_ns` | **`301.7 мс`** | **`102.4 мкс`** | **`98.1 мкс`** | **`109.0 мкс`** | Каждый кадр цикл по всем ~3–4 тыс. `movableVobs->bodies` с `BodyLockRead` (`isSleeping()`) в `syncMovableVob` |
| ↳ `CollisionWorld::tick` (`rigid`-обходы) | часть `physics_ns` | часть `physics_ns` | часть `physics_ns` | часть `physics_ns` | `recoverItems` (×2 `BodyLockRead` + `matrix()` на каждый спящий `C_Item`), `prepareItemSweeps` (×2/кадр по всем `rigid`), `recoverTunneledItems`, цикл осколков (`×2/кадр` по всем `rigid`), `waterSteps` (`std::any_of` по всем `rigid`) |
| `prepare_ns` (`prepareRagdolls`) | **`285.4 мс`** | **`165.9 мкс`** | **`106.5 мкс`** | **`984.9 мкс`** | Неинлайновые вызовы `prepareRagdoll` + `prepareLivingBody` для всех ~1800 `usesSimplifiedMovement()` NPC |
| `sync_ns` (`syncRagdolls`) | **`103.8 мс`** | `~30 мкс` | `29.6 мкс` | **`164.1 мкс`** | Цикл по всем `npcArr` с `FrameProfile::Scope` (`steady_clock::now` × 2) даже при `ragdoll == nullptr` |
| `sound_ns` (`WorldSound::tick`) | **`174.9 мс`** | **`32.8 мкс`** | **`54.7 мкс`** | `~40 мкс` | Каждый кадр полный проход по всем `worldEff` и `Settings::getI("SOUND","worldSounds")` |

## 2. Способ сделать (100% побайтный паритет)

1. **`O(active + broken)` проход `Destruction` в `DynamicWorld::tick()` (`common/physics/{collisionworld.h,collisionworld.cpp,dynamicworld.cpp,dynamicworld_internal.h,dynamicworld_movables.cpp,dynamicworld_fragments.cpp}`, слой `platform`)**:
   - Добавить `CollisionWorld::activeRigidBodyCount()` и `CollisionWorld::visitActiveBodies(...)` через zero-alloc `JPH::PhysicsSystem::GetActiveBodiesUnsafe(RigidBody)`.
   - В `DynamicWorld::MovableVobs` вести компактный список `tracked` (тела с `pendingBreak || pose->broken || !wasSleeping || !fragments.empty()`, с `movableOrderIndex` для сохранения точного порядка `movableVobs->bodies`).
   - В `DynamicWorld::tick()`: если `activeRigidBodyCount() > 0`, добавить активные `P_MovableVob` в `tracked`; если `tracked.empty()`, мгновенный выход; иначе обработать только `tracked` в исходном порядке и убрать обратно уснувшие целые тела без осколков.
   - Кэшировать `zWindCycleTime`/`zWindCycleTimeVar`/`zWindEnabled` по `Settings::onSettingsChanged` (убирает 3 INI-поиска на каждый кадр).
2. **Типизированные подсписки `rigidItems`/`rigidFragments` и кэш спящих предметов в `CollisionWorld::tick()` (`common/physics/{collisionworld.h,collisionworld.cpp}`, слой `platform`)**:
   - Поддерживать `rigidItems` (только `C_Item`) и `rigidFragments` (только осколки) в `addDynamicBody`/`removeBody`.
   - `recoverItems()` обходит только `rigidItems`, выставляет `itemRestTransform` один раз при переходе в сон (`itemRestValid`) и пропускает цикл целиком, когда `activeRigidBodyCount() == 0` и ни один предмет не изменялся (`itemsRecoveryDirty == false`).
   - `prepareItemSweeps()` обходит только `rigidItems` и пропускает цикл, когда `itemTraceTarget == nullptr && activeRigidBodyCount() == 0 && ragdolls.empty() && !hasShadowBlades`.
   - Ограничение угловой скорости осколков (`CollisionWorld::tick`) обходит только `rigidFragments` (0 итераций без разрушений вместо ~8000/кадр).
3. **Инлайновые отсечки в `WorldObjects::syncRagdolls()` и `WorldObjects::prepareRagdolls()` (`common/world/worldobjects.cpp`, слой `rpg`)**:
   - `syncRagdolls()` пропускает всех NPC с `!npc->hasRagdoll()` до вызова `syncRagdoll()` и `FrameProfile::Scope`.
   - `prepareRagdolls()` пропускает `usesSimplifiedMovement()` NPC с `npc->livingBody() == nullptr` (точно повторяя ранние выходы `prepareRagdoll`/`prepareLivingBody`).
4. **Пространственный кэш ближних эмиттеров в `WorldSound::tick()` (`common/world/worldsound.*`, слой `rpg`)**:
   - Кэшировать `worldSounds` по `Settings::onSettingsChanged`.
   - Хранить `nearbyWorldEff` (индексы `worldEff` в радиусе `sndRadius + 2000 + 500 см` от `cachedEffPos` плюс все эмиттеры с непустым `current`, в точном исходном порядке), пересобирая только при сдвиге слушателя `> 5 м` или добавлении/перезагрузке эмиттеров.

## 3. Способ приёмки

- Т.к. затронут слой `platform` (`common/physics/*`): `gothic-physics-contract`, `gothic-ragdoll-contract --water` и **`scripts/island.sh`** на Ryzen.
- Стражи: `scripts/engine_layers.py` = 2, `scripts/debt.py check --base origin/main` — чисто.
- Mac `day30`: 100% байт-в-байт (`cmp`) против `main` + замер `FrameProfile` по зонам.
- `dev-ubuntu` 24ч `npc-day-parity`: 100% байт-в-байт (`304 317` строк, `12 264` события, 0 отличий) + снижение `wall_s` и `other_wall`.
- `dev-ubuntu` `# @headless` `society-walk-handoff` и `far-fight`: `Worst events: none`.
- Mac парный A/B `FrameProfile` (`city`, `tower`, `city_scale`): снижение `physics_ns`, `destruction_ns`, `prepare_ns`, `sync_ns`, `sound_ns` при 100% совпадении невременных счётчиков.

## 4. Результаты замеров

### 4.1. Контракты, стражи и автономный остров

- `gothic-physics-contract`: **passed** (`exit 0`, включая movable vobs, item wake/recovery, fracture bonds/remnants, rotating fragments, body impact damage).
- `gothic-ragdoll-contract --water`: **passed** (`exit 0`).
- `scripts/engine_layers.py`: **2 нарушения** (`+0`), `engine-platform-link` и `engine-rpg-link` прошли проверку смешанных объектов.
- `scripts/debt.py check --base origin/main`: чисто.
- Ryzen `scripts/island.sh`: `island_program` (`835` assertions, `passed: true`) + автономный прогон под `strace` (`passed: true`, `failures: []`, `forbidden_paths: []`, `900` кадров, `crossings: 4`, `loads: 14`, `unloads: 5`, `jumps: 1`, `landings: 1`).

### 4.2. Mac `day30` и парный чередующийся A/B `FrameProfile` (2 прохода, `231` установившихся кадров/проход)

- Mac `day30` (`3726` кадров): `npc-day.csv` и `npc-day-events.csv` **100% байт-в-байт** (`cmp` 0 отличий против `main`), все нетайминговые поля `npc-day.json` и `npc-scale-end.json` идентичны; `destruction_ns`: `301.66 -> 0.80 мс` (**`-99.73%`**).
- Парный A/B `FrameProfile` (`main` `6451541c7` vs ветка, медиана и p10, все нетайминговые счётчики 100% совпали):

| Сцена | Зона | `main` med (мкс) | ветка med (мкс) | Δ med | `main` p10 (мкс) | ветка p10 (мкс) | Δ p10 |
|---|---|---:|---:|---:|---:|---:|---:|
| `city` | `frame_total` | `4685.3` | `4088.6` | **`-12.73%`** | `3609.2` | `3080.4` | **`-14.65%`** |
| `city` | `physics` | `960.7` | `775.1` | **`-19.32%`** | `583.7` | `443.2` | **`-24.08%`** |
| `city` | ↳ `destruction` | `132.0` | `0.1` | **`-99.91%`** | `96.7` | `0.0` | **`-99.96%`** |
| `city` | `prepare` | `210.6` | `173.4` | **`-17.67%`** | `145.7` | `123.1` | **`-15.50%`** |
| `city` | `sync` | `33.5` | `6.7` | **`-80.11%`** | `24.7` | `5.0` | **`-79.93%`** |
| `city` | `sound` | `34.6` | `26.1` | **`-24.66%`** | `28.5` | `22.0` | **`-22.81%`** |
| `tower` | `frame_total` | `2714.9` | `2684.6` | `-1.12%` | `2037.5` | `1928.2` | **`-5.36%`** |
| `tower` | `physics` | `428.6` | `330.8` | **`-22.83%`** | `382.1` | `295.3` | **`-22.72%`** |
| `tower` | ↳ `destruction` | `91.2` | `0.1` | **`-99.86%`** | `71.9` | `0.0` | **`-99.94%`** |
| `tower` | `prepare` | `124.4` | `113.6` | **`-8.67%`** | `78.2` | `69.2` | **`-11.50%`** |
| `tower` | `sync` | `27.6` | `6.0` | **`-78.08%`** | `24.0` | `5.1` | **`-78.78%`** |
| `tower` | `sound` | `46.5` | `41.3` | **`-11.12%`** | `34.3` | `30.5` | **`-11.18%`** |
| `city_scale` | `frame_total` | `13993.6` | `13216.4` | **`-5.55%`** | `12520.5` | `11659.2` | **`-6.88%`** |
| `city_scale` | `physics` | `1811.1` | `1586.2` | **`-12.42%`** | `732.6` | `585.5` | **`-20.08%`** |
| `city_scale` | ↳ `destruction` | `98.3` | `0.4` | **`-99.58%`** | `88.8` | `0.1` | **`-99.86%`** |
| `city_scale` | `prepare` | `938.7` | `812.8` | **`-13.41%`** | `787.8` | `666.5` | **`-15.41%`** |
| `city_scale` | `sync` | `134.6` | `61.5` | **`-54.27%`** | `80.6` | `18.7` | **`-76.84%`** |
| `city_scale` | `sound` | `37.1` | `29.8` | **`-19.61%`** | `32.0` | `25.1` | **`-21.72%`** |

### 4.3. `dev-ubuntu` 24ч `npc-day-parity` и безэкранные стенды

- `npc-day-parity` (`NEWWORLD.ZEN`, 24 ч, headless lockstep, пустой хост `.bench/npc-day-parity-20261201-182757` против базы `main` `.bench/npc-day-parity-20261201-164107`):
  - **Побайтный паритет:** `npc-day.csv` (`304 317` строк) и `npc-day-events.csv` (`12 264` события) **100% байт-в-байт** (`cmp` 0 отличий), `world_ticks = 178 759`, `npc_full_ticks = 14 646 881`, `npc_simplified_ticks = 47 196 790`, `activity_events` идентичны.
  - **`wall_s`:** `255.71 -> 245.02 с` (**`-10.69 с`**, **`-4.18%`**; накопленное ускорение с PR #1939: `557.53 -> 245.02 с`, **×2.28**).
  - **`other_wall`:** `172.87 -> 163.70 с` (**`-9.17 с`**, **`-5.31%`**).
  - **`full_tot`:** `42.53 -> 42.08 с` (`-1.06%`), **`simp_tot`:** `40.31 -> 39.24 с` (`-2.64%`).
- `society-walk-handoff` (`dev-ubuntu`, `# @headless`): `8 с`, `Worst events: none`.
- `far-fight` (`dev-ubuntu`, `# @headless`): `7 с`, `Worst events: none`.
