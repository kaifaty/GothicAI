# Профилирование и оптимизация `MoveAlgo::implTick`, `Npc::tick` и хвостов `world_logic`

Дата: 2026-12-02  
Базовый коммит: `191fd1b4a` (после PR #1978, `parallel_animation_ns`).

## 1. Базовая картина (эталон с числами)

После оптимизации `parallel_animation_ns` главным последовательным узким местом главного потока стал `world_logic` (`45.5%` в `day30`, `58.6%` в `city`, `54.9%` в `city_scale`):

| Сценарий (Mac, `191fd1b4a`) | `world_logic` (mean / med) | `npc_simplified_tick` | `npc_full_tick` | `npc_perception` | `parallel_animation` |
|---|---:|---:|---:|---:|---:|
| `day30` (`n=3726`) | `1005.7 / 714.4 µs` | `466.7 / 335.2 µs` | `366.3 / 270.9 µs` | `58.4 / 0.2 µs` | `468.5 / 367.8 µs` |
| `city` (`n=241`) | `6964.9 / 3604.5 µs` | `2957.7 / 1229.2 µs` | `2796.6 / 1125.6 µs` | `775.9 / 1.0 µs` | `2884.6 / 1567.8 µs` |
| `city_scale` (`n=241`) | `14947.3 / 8955.5 µs` | `9384.2 / 6270.7 µs` | `3306.8 / 1878.2 µs` | `785.3 / 1.2 µs` | `5941.5 / 3261.3 µs` |

На 24-часовом безэкранном прогоне `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261202-103356`):
- `wall_s = 201.42 s` (`1.127 ms/frame`), `full = 38.57 s`, `simp = 31.41 s`, `other = 131.44 s`;
- эталонные хеши: `npc-day.csv` = `b33fe7f9dc15f308`, `npc-day-events.csv` = `be8cefbe4093e9b7`.

### Данные `sample` на `city` и `city_scale`
- **`city`** (`252` семпла в `World::tick`, `230` в `WorldObjects::tickNpcs`):
  - `Npc::tick`: `171` (`MoveAlgo::implTick`: `90`, `tickAnimationTags`: `11` — из них `7/11` ушли в `World::tickCount()` через виртуальный `GameHost::sessionTickCount`!).
  - `WorldObjects::tryFarIdle`: `44` (`19%` всего `tickNpcs`!) — видимые камерой `AiFar2` NPC в городе каждый тик заново прогоняют `trySocietyEarlyTick` / `currentRoutine` / `societyRoutineBlocker` / `monsterRoutineWindowEnd` и только в конце отсеиваются на `societyVisibilityBlocker` (`camera_visible`).
- **`city_scale`** (`976` семплов в `World::tick`, `933` в `WorldObjects::tickNpcs`):
  - `Npc::tick`: `741` (`MoveAlgo::implTick`: `508`, из них `implTryMove`: `275`, `testSideMove`: `70`, `implMoveVirtual`: `49`).
  - Горячие out-of-line геттеры `Npc` (`~150` self-семплов): `GameScript::isDead` (`40`), `Npc::isMeleeStunned` (`33`), `Npc::usesSimplifiedMovement` (`32`), `Npc::position` (`27`), `MdlVisual::hasGaze` (`25`), `Npc::tickMeleeStamina` (`15`).
  - `WorldObjects::tryFarIdle`: `47`; `WorldObjects::prepareSocietyWalk`: `39` (двойной расчёт `bodyBounds` + `position()` на каждого шагающего NPC при смене камеры).

## 2. Как это решается и ловушки

1. **Виртуальный вызов `World::tickCount()`** вызывается `10–15` раз на NPC за тик (в `tick`, `tickAnimationTags`, `tickMeleeStamina`, `tickRoutine`, `isMeleeStunned`, `MoveAlgo`). `GameSession::ticks` — обычное поле `uint64_t`, стабильное всю жизнь `GameSession`.
   - *Ловушка:* нельзя нарушать слои (`scripts/engine_layers.py`) и инклюдить `gamesession.h` из `world.h`. Через `GameHost::sessionTickCountPtr(GameSession&)` `World` получает `const uint64_t*` один раз в конструкторе, а `World::tickCount()` остаётся `override` и сводится к одному разыменованию указателя (с fallback на `sessionTickCount` при `nullptr`).
2. **`DynamicWorld::NpcItem::implTryMove` и `clipNpc`** вызывают `implSetPosition(pos)` (а значит `cells->move(activeSlot, x, z)`) на каждом пробном подшаге — даже в `testMove`, `testSideMove` (14 углов × подшаги, затем откат на `start`) и в цикле `clipNpc`.
   - *Проверка по коду:* `NpcBodyList::hasCollision` читает `n.pos` напрямую и пропускает `&a == &b`, собственный слот `obj` в `cells` для коллизий не используется. Значит внутри `implTryMove`, `testMove`, `testSideMove` и `clipNpc` достаточно обновлять `obj->setPosition(pos)`, а `cells->move` звать один раз на выходе из `tryMove` при `MC_OK` (`MC_Partial` уже вызывает `setPosition(out.partial)`).
   - *`testSideMove` (`stopOnFirstHit`):* `testSideMove` выбрасывает `CollisionTest trial` и проверяет только `code == MC_OK`. После первого шага (`secondPass || i > 1`) и в проверке `i == 2 && blockedStep`: если `npcList->hasCollision` уже дал `npcCol > skipNpc`, можно мгновенно вернуть `MC_Fail` без Jolt `world->hasCollision` по ландшафту; а при `skipLnd == true` — не вызывать `world->hasCollision` вообще (`worldEmpty = true`), так как `(!out.landCol || skipLnd)` его игнорирует.
   - *`clipNpc`:* при `target == initial` (стоящие CV NPC и случаи, когда Jolt вернул `initial`) `delta == 0`, `count == 1`, `depth == obstacle.depth`, `depth > obstacle.depth + 0.01f` всегда ложно — мгновенный ранний выход `if(target == initial) return initial;` и переиспользуемый буфер `clipObstacles` на `NpcBodyList`.
   - *`MoveAlgo::onMoveFailed`:* таблица `14` предвычисленных пар `(sin, cos)` для углов `±5°..±35°` (инициализированных теми же `std::sin`/`std::cos`).
3. **Кэш параметров гильдии в `MoveAlgo`:** `slideAngle()`, `slideAngle2()`, `maxSlope = acos(clamp(slideAngle(),0,1))`, `stepHeight()`, `waterDepthKnee()`, `waterDepthChest()`, `falldownHeight()`, `canFlyOverWater()` сейчас пересчитывают `sin`/`acos` и ходят по виртуальному `rules().guildVal()` каждый тик. Кэшируем по `cachedGuild` (`GuildRecord` только для чтения).
4. **Инлайн горячих геттеров `Npc` и быстрые пути в `Npc::tick`:**
   - *Ловушка с `isDead`/`isUnconscious`/`isAttack`/`isTalk`:* в `GameScript` они зависят только от `aiState.funcIni`, а в `ModGameRules` — `isDead` проверяет `ATR_HITPOINTS <= 0`! Поэтому вводим `virtual bool GameRules::usesAiStateStatus() const { return false; }` (`true` в `GameScript`), сохраняем `useAiStateStatusCache` на `Npc` и обновляем 4 бита (`stateDead`, `stateUnconscious`, `stateTalk`, `stateAttack`) в `refreshAiStateFlags()` при каждом изменении `aiState.funcIni` (`startState`, `finishState`, `loadAiState`). Для `ModGameRules` остаётся точный вызов `owner.rules()`.
   - `isMeleeStunned()`: inline проверка `if(meleeStunUntil == 0) return false;` в `npc.h`.
   - `usesSimplifiedMovement()`: inline быстрый отказ `if(simTierValue != NpcSimTier::Simplified || simpleMovement.nativeFallback || aiPolicy == NpcProcessPolicy::Player) return false;`.
   - `position()`: inline `return walkInterval ? walkInterval->read().position : Vec3(x,y,z);`.
   - `Gaze::isEnabled()`, `Pose::headRotation()`, `MdlVisual::hasGaze()`/`headRotation()`: inline + вызов `implHeadBack(dt)` только при `visual.headRotation() != Vec2()`.
   - `tickMeleeStamina()`: кэш `(cachedStrength, cachedMax)` в `MeleeStamina::State` для быстрого выхода при полной выносливости.
5. **`WorldObjects::tryFarIdle` и `AiState::HintKind`:**
   - `tryFarIdle` вызывается из `tickNpcs`, где `farIdleActive` уже проверен; добавляем дешёвые ранние ворота (не начат state / непустые очереди / `externalCtrl` / `isDead` / таймеры ожидания).
   - Кэш видимости камерой: при отказе `societyVisibilityBlocker == "camera_visible"` запоминаем `(farIdleVisibleGen, farIdleVisiblePos, farIdleVisibleBounds)` на `Npc` (`boundsVersion` инкрементируется в `MdlVisual::refreshBounds()`). Пока не сменились `farIdle->viewGeneration`, позиция NPC и `boundsVersion`, `tryFarIdle` выходит за 3 сравнения, не вызывая `trySocietyEarlyTick` / `currentRoutine` / `monsterRoutineWindowEnd` / `visible()`.
   - В `AiState::setHint` один раз вычисляем `HintKind` (7 монстр-состояний + 4 нативных idle-состояния), убирая повторные сравнения строк в `tryFarMonsterSleep` и `tryFarNativeIdle`.
6. **`WorldObjects::prepareSocietyWalk`:** при `changed` считаем `bodyBounds(npc, lo, hi)` и `npc.position()` один раз вместо двух (раньше `societyWalkOutsideInterest` пересчитывал их повторно).

## 3. План реализации

1. `World::tickCount()` inline указатель (`gamehost.h`, `gothic.h`, `gothichost.cpp`, `gamesession.h`, `world.h`, `world.cpp`).
2. `DynamicWorld::NpcItem` (`dynamicworld.h`, `dynamicworld_internal.h`, `dynamicworld_npc.cpp`, `dynamicworld.cpp`) + таблица углов в `MoveAlgo::onMoveFailed` (`movealgo.cpp`).
3. Кэш гильдии в `MoveAlgo` (`movealgo.h`, `movealgo.cpp`).
4. Инлайн горячих геттеров `Npc` / `MdlVisual` / `Pose` / `Gaze` и быстрый путь `tickMeleeStamina` (`gamerules.h`, `gamescript.h`, `npc.h`, `npc.cpp`, `npc_routine.cpp`, `npc_save.cpp`, `npc_melee_moves.cpp`, `npc_movement.cpp`, `meleestamina.h`, `gaze.h`, `gaze.cpp`, `pose.h`, `pose.cpp`, `mdlvisual.h`, `mdlvisual.cpp`).
5. `WorldObjects::tryFarIdle` + `AiState::HintKind` + кэш `camera_visible` (`worldobjects.h`, `worldobjects_faridle.cpp`, `worldobjects_npctick.cpp`, `world.h`, `npc.h`, `npc.cpp`, `npc_routine.cpp`).
6. `WorldObjects::prepareSocietyWalk` без двойного `bodyBounds` (`worldobjects_societywalk.cpp`).

## 4. Критерии приёмки

- **100% побайтовое совпадение симуляции:**
  - `day30` (Mac A/B): побайтово идентичные `npc-day.csv` и `npc-day-events.csv`; `0` не-тайминговых расхождений в `FrameProfile` во всех 4 сценариях (`day30`, `city`, `tower`, `city_scale`).
  - `npc-day-parity` (24ч, `dev-ubuntu`): побайтово идентичные `npc-day.csv` (`b33fe7f9dc15f308`) и `npc-day-events.csv` (`be8cefbe4093e9b7`), `0` не-тайминговых расхождений в `npc-day.json`.
- **Контракты и границы слоёв:**
  - `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`;
  - `scripts/engine_layers.py check --base origin/main` (`+0`), `scripts/debt.py check --base origin/main`, `scripts/check.py run`;
  - `scripts/island.sh` на Ryzen (обязательно, т.к. затронут слой `platform`: `dynamicworld*`, `gamehost.h`).
- **Измеримый выигрыш по CPU:**
  - Чередующийся 2-проходный Mac A/B (`day30`, `city`, `tower`, `city_scale`): снижение `world_logic_ns` / `npc_simplified_tick_ns` / `npc_full_tick_ns`.
  - 24ч `dev-ubuntu` `npc-day-parity`: снижение `wall_s` и `full`/`simp`/`other`.

## 5. Результаты замеров

### Чередующийся 2-проходный Mac A/B (`191fd1b4a` → `perf/movealgo-npc-tick`)
Во всех 4 сценариях `0` не-тайминговых расхождений в `FrameProfile` и `npc-scale-*.json`; в `day30` побайтово совпали `npc-day.csv` (`2ffbfc2987d0ec49`) и `npc-day-events.csv` (`05b2ec40e6a58e1d`).

| Сценарий | `world_logic_ns` (med / sum) | `npc_simplified_tick_ns` (med / sum) | `npc_full_tick_ns` (med / sum) | `npc_perception_ns` (med / sum) | `parallel_animation_ns` (med / sum) |
|---|---:|---:|---:|---:|---:|
| `day30` (`3726` фр.) | `569.4 → 523.2 µs` (**-8.1%**) / `-7.4%` | `265.6 → 232.7 µs` (**-12.4%**) / `-11.2%` | `217.6 → 210.3 µs` (**-3.4%**) / `-2.4%` | `0.1 → 0.1 µs` (**-14.1%**) / `-4.5%` | `293.2 → 286.6 µs` (**-2.3%**) / `-2.3%` |
| `city` (`241` фр.) | `1752.5 → 1414.9 µs` (**-19.3%**) / `-17.9%` | `872.0 → 693.9 µs` (**-20.4%**) / `-18.2%` | `703.5 → 572.0 µs` (**-18.7%**) / `-17.4%` | `0.9 → 0.6 µs` (**-29.2%**) / `-20.2%` | `827.8 → 740.4 µs` (**-10.6%**) / `-8.3%` |
| `tower` (`241` фр.) | `1175.8 → 1021.6 µs` (**-13.1%**) / `-11.8%` | `672.0 → 561.5 µs` (**-16.4%**) / `-14.9%` | `382.5 → 347.4 µs` (**-9.2%**) / `-11.6%` | `0.3 → 0.2 µs` (**-21.3%**) / `-6.6%` | `525.6 → 459.5 µs` (**-12.6%**) / `-17.7%` |
| `city_scale` (`241` фр.) | `7776.4 → 6555.0 µs` (**-15.7%**) / `-14.7%` | `5332.9 → 4637.4 µs` (**-13.0%**) / `-15.3%` | `1652.6 → 1337.5 µs` (**-19.1%**) / `-19.0%` | `1.0 → 0.9 µs` (**-16.0%**) / `+1.0%` | `1972.7 → 1743.3 µs` (**-11.6%**) / `-29.1%` |

### 24ч `npc-day-parity` на `dev-ubuntu` (178 759 тиков)
Сравнение `.bench/npc-day-parity-20261202-103356` (`191fd1b4a`) и `.bench/npc-day-parity-20261202-121323`:
- **Побайтовый паритет 100%:** `npc-day.csv` `b33fe7f9dc15f308` == `b33fe7f9dc15f308`, `npc-day-events.csv` `be8cefbe4093e9b7` == `be8cefbe4093e9b7`, `0` не-тайминговых расхождений в `npc-day.json`.
- **`wall_s`:** `201.42 s → 195.32 s` (**-6.10 s / -3.0%**, `1.127 → 1.093 ms/frame`).
- **`npc_simplified_tick`:** `31.41 s → 29.19 s` (**-2.22 s / -7.1%**).
- **`npc_full_tick`:** `38.57 s → 37.43 s` (**-1.14 s / -3.0%**).
- **`other`:** `131.44 s → 128.70 s` (**-2.75 s / -2.1%**).

### Контракты, слои и платформа
- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (`35 233` assertions), `engine-platform-link`, `engine-rpg-link`: **OK**.
- `scripts/engine_layers.py check --base origin/main`: **+0** (`2 → 2` включений, `0 → 0` VM, `3 → 3` чужих определений).
- `scripts/debt.py check --base origin/main`: **OK** (без роста).
- `scripts/check.py run`: **51 passed**.
- `scripts/island.sh` (Ryzen): **`passed: true`**, `835` assertions, `1489` traced paths, `forbidden_paths: []`, `failures: []`.
