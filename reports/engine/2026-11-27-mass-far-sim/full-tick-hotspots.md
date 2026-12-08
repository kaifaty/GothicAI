# Исследование: горячие точки `npc_full_tick` (`MoveAlgo`, `waterRay`, `tickAnimationTags`, `enableCharacterItems`, `updateNpcCell`)

Дата: 2026-12-01  
Ветка: `perf/full-tick-hotspots`  
База сравнения: `main` (`ce8c5f21d`, после PR #1942)

## 1. Профиль и микросекундная разбивка `npc_full_tick`

После PR #1939 и #1942 в 24ч `npc-day-parity` на `dev-ubuntu` суммарный CPU `npc_full_tick` (`46.86 с`, `3.199 мкс/тик`) стал больше `npc_simplified_tick` (`45.58 с`, `0.966 мкс/тик`), а в `city` `npc_full_tick` занимает `~599 мкс` (`37%` всего `world_logic`).

Микросекундный профиль `Full`-яруса на `day30` (`200 000` тиков, `745 мс`) и детальная разбивка `MoveAlgo::implTick` (`700 000` вызовов) + `Npc::tickAnimationTags` (`200 000` вызовов):

| Зона | Доля / время на `day30` | Причина |
|---|---:|---|
| `MoveAlgo::implTick` `smallDp` (`< 2 см`) | `546 984 / 600 000` (**91.2%**), `try 445 мс` + `post 101 мс` + `pre 236 мс` | Стоящие NPC с мелким `< 2 см` root-sway промахивались мимо быстрого пути `dp == 0` и дважды за тик гоняли `tryMove` → `MC_Skip` → `setViewPosition` (`wakeSociety` + `noteNpcCellChange` + `setTextureOwner`), плюс лишние `resetVirtual()` и `sin`/`cos` в `animMoveSpeed` при `dp == 0`. |
| `DynamicWorld::implWaterRay` (`waterRay`) | `69 044` промахов кэша, **`121 мс`** (`1.75 мкс/луч`) | На каждом шаге по сухой земле вызывается Jolt-луч по слою `C_Water`, хотя `90%+` площади мира не имеет воды по XZ/Y. |
| `Npc::tickAnimationTags` | **`131 мс`** (`sh 18 + ev 26 + lay 11 + fx 15 + tail 60`) | На каждом тике конструируется `Animation::EvCount` с двумя `std::vector`, зовутся `processLayers`/`setNpcEffect`, а `Pose::processEvents` возвращает `hasEvents > 0` вместо факта срабатывания событий, протаскивая в `implSetFightMode`/`tickTimedEvt`. |
| `MoveAlgo::tickCharacterVirtual` → `detectItem` | `74 мс` на `14 000` вызовов | `BaseSpaceIndex::find` обходит список `dynamic` и аллоцирует `std::vector<Item*>` даже при неизменном индексе предметов и позиции `origin`. |
| `WorldObjects::updateNpcCell` | `npc_policy_ns`: `50 мкс` (`city`), `383 мкс` (`city_scale`) | Вычисляет `step.length()` (`sqrt`), вызывает `societyPoseDebts.erase` и `npcCells.at` даже без смены 64-м чанка и без отложенной позы. |

> [!NOTE]
> Первоначально также проверялся быстрый путь стояния внутри `CollisionWorld::VirtualCharacter::move()`, но диагностика показала, что требование точного `result.velocity == 0` отсеивает 95% стоящих тиков (давая `<1%` попаданий), а ослабление этого требования нарушает побайтный паритет `day30` (`PC_HERO` на склоне под ударами `YGIANT_RAT` смещается на 1.9 см из-за микроскольжения). Этот путь был отклонён и полностью откачен; слой `platform` затронут только математически точной 2D-сеткой `WaterGrid` и `Pose::processEvents`.

## 2. Способ сделать (100% побайтный паритет)

1. **Расширенный быстрый путь `MC_Skip` + кэша в `MoveAlgo::implTick()` и преамбула (`common/game/movealgo.*`, `common/world/objects/npc_motion.cpp`, слой `rpg`)**:
   - В `MoveAlgo::implTick()` для `state == Run && !dead && !virtualEnabled && !liftOff` без трассировки и отложенного тела проверять `pos1 = pos0 + dp` против `physPos` по точному порогу `skipEps = 2.f` (`isNpcMoveSkipped`), попадание `pos1` в оба кэша `cache`/`cacheW` на сухой земле (`!std::isfinite(cacheW.wdepth)`), отсутствие падения/скольжения и `|ground - physPos.y| < skipEps`. При совпадении — один вызов `npc.setViewPosition(finalPos)` вместо двух `tryMove` + `dropRay` + `waterRay` + `testSlide`.
   - Флаг `MoveAlgo::virtualBodyOwned` — вызывать `npc.physic.resetVirtual()` только когда `VirtualCharacter` действительно создавался.
   - В `MoveAlgo::animMoveSpeed(dt)` ранний выход при `dp == {0,0,0}` (без `std::sin`/`std::cos` в `applyRotation`).
   - В `Npc::setViewPosition()` вызывать `wakeSociety()` только если хотя бы один флаг сна/удержания выставлен.
2. **Точная 2D XZ-сетка `WaterGrid` для `DynamicWorld::implWaterRay()` (`common/physics/dynamicworld.cpp`, слой `platform`)**:
   - В `DynamicWorld::WorldBodies` один раз при загрузке мира строится 2D-сетка ячеек `8 м × 8 м` (`maxY` по всем треугольникам `statics->water` с запасом `+5 см` по X/Z/Y).
   - В `implWaterRay()` при вертикальном луче (`from.x == to.x && from.z == to.z`) и пустой ячейке / `maxY < min(sFrom.y, to.y)` — мгновенный возврат `{-inf, false}` за ~3 нс вместо Jolt `rayCast`.
3. **Быстрые стражи `Npc::tickAnimationTags()` и точный возврат `Pose::processEvents()` (`common/graphics/mesh/animation.h`, `pose.*`, `common/graphics/mdlvisual.h`, `common/world/objects/npc.cpp`)**:
   - `Animation::EvCount::any()`, `Pose::hasAnimEvents()`, `Pose::hasAnimTransitions()`, `MdlVisual::npcEffectUnchanged()`.
   - `Pose::processEvents()` возвращает `ev.any()` вместо `hasEvents > 0`.
   - `Npc::tickAnimationTags()` не создаёт `EvCount` и не зовёт `MdlVisual::processEvents` при `hasEvents == 0`, пропускает `processLayers` при `hasTransitions == 0` и `setNpcEffect` при неизменных `effect`/`GHOST`.
4. **Кэш активации статичных предметов в `MoveAlgo::tickCharacterVirtual()` (`spaceindex.*`, `worldobjects.*`, `world.*`, `movealgo.*`, слой `rpg`)**:
   - `BaseSpaceIndex::version()` и `BaseSpaceIndex::findStatic()` (без обхода `dynamic`), кэш `{itemEnableVersion, itemEnableSkipPlaced, itemEnableOrigin}` на `MoveAlgo`, переиспользуемый буфер `WorldObjects::characterItemsScratch` без heap-аллокаций.
5. **`WorldObjects::updateNpcCell()` (`common/world/worldobjects_walk.cpp`, слой `rpg`)**:
   - `step.quadLength() < 300.f*300.f` вместо `step.length() < 300.f`; пропуск `societyPoseDebts.erase` и `npcCells.at` при сохранении 64-м чанка и отсутствии отложенной позы.

## 3. Способ приёмки

- Слой `platform` (`common/physics/dynamicworld.cpp`, `common/graphics/mesh/{animation.h,pose.*}`): `gothic-physics-contract`, `gothic-ragdoll-contract --water` и **`scripts/island.sh`** на Ryzen.
- Стражи: `scripts/engine_layers.py` = 2, `scripts/debt.py check --base origin/main` — чисто.
- Mac `day30`: 100% байт-в-байт (`cmp`) против `main`.
- `dev-ubuntu` 24ч `npc-day-parity`: 100% байт-в-байт (`304 317` строк, `12 264` события, 0 отличий) + ускорение в `npc-day-cost.csv`.
- `# @headless` `society-walk-handoff` и `far-fight` на `dev-ubuntu`: `Worst events: none`.
- Снижение на Mac парном A/B `FrameProfile` (`city`, `tower`, `city_scale`) при точном совпадении всех невременных счётчиков.

## 4. Результаты замеров

### 4.1. `dev-ubuntu` 24ч `npc-day-parity` (100% байт-в-байт: `cmp` 0 отличий, `304 317` строк, `12 264` события)

| Метрика | `main` (`ce8c5f21d`) | Ветка (`perf/full-tick-hotspots`) | Изменение |
|---|---:|---:|---:|
| **`wall_s`** | `277.73 с` | **`255.71 с`** | **`−22.02 с` (−7.93%)** |
| **`full_tick_ms` сумма** (`14 646 881` тиков) | `46.86 с` (`3.199 мкс/тик`) | **`42.53 с` (`2.904 мкс/тик`)** | **`−4.33 с` (−9.24%)** |
| **`simplified_tick_ms` сумма** (`47 196 790` тиков) | `45.58 с` (`0.966 мкс/тик`) | **`40.31 с` (`0.854 мкс/тик`)** | **`−5.27 с` (−11.58%)** |
| **Прочее настенное время (`other_wall`)** | `185.29 с` | **`172.87 с`** | **`−12.42 с` (−6.70%)** |

*(Совокупно с PR #1939 и #1942: 24ч `npc-day-parity` ускорился с `557.53 с` до `255.71 с`, **×2.18**.)*

### 4.2. Mac парный чередующийся A/B `FrameProfile` (2 прохода × 120 steady-кадров, все невременные счётчики совпали 100%)

| Сценарий | Метрика | `main` (med / p10) | Ветка (med / p10) | Дельта (med / p10) |
|---|---|---:|---:|---:|
| `city` | `npc_full_tick_ns` | `598.9 / 516.6 мкс` | **`577.1 / 485.4 мкс`** | **`−3.6% / −6.0%`** |
| `city` | `npc_simplified_tick_ns` | `782.9 / 665.4 мкс` | **`772.7 / 646.3 мкс`** | **`−1.3% / −2.9%`** |
| `city` | `world_logic_ns` | `1620.9 / 1398.9 мкс` | **`1573.8 / 1352.3 мкс`** | **`−2.9% / −3.3%`** |
| `city` | `npc_policy_ns` | `49.9 / 42.8 мкс` | **`37.8 / 30.9 мкс`** | **`−24.2% / −27.8%`** |
| `tower` | `npc_policy_ns` | `40.9 / 32.4 мкс` | **`37.2 / 28.0 мкс`** | **`−9.2% / −13.4%`** |
| `city_scale` | `npc_full_tick_ns` | `1479.7 / 1221.6 мкс` | **`1364.7 / 1191.6 мкс`** | **`−7.8% / −2.5%`** |
| `city_scale` | `npc_simplified_tick_ns` | `5630.1 / 4784.0 мкс` | **`5326.0 / 4808.1 мкс`** | **`−5.4% / +0.5%`** |
| `city_scale` | `world_logic_ns` | `7971.2 / 6595.6 мкс` | **`7464.2 / 6604.8 мкс`** | **`−6.4% / +0.1%`** |
| `city_scale` | `npc_policy_ns` | `382.5 / 316.7 мкс` | **`327.0 / 274.2 мкс`** | **`−14.5% / −13.4%`** |

### 4.3. Контракты, остров и стенды

- `gothic-physics-contract`: **passed**
- `gothic-ragdoll-contract --water`: **passed**
- Ryzen `scripts/island.sh`: **passed** (`program_exit=0`, `assertions=835`, `failures=[]`, `forbidden_paths=[]`)
- `scripts/engine_layers.py`: `2` (без новых нарушений), `scripts/debt.py check --base origin/main`: чисто
- Mac `day30`: **100% байт-в-байт** (`full_tot −3.92%`, `simp_tot −1.66%`)
- `dev-ubuntu` `society-walk-handoff` (`6 с`) и `far-fight` (`7 с`): **`Worst events: none`**
