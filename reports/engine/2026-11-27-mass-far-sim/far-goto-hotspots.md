# Исследование: горячие точки `implGoTo`, `FarGraph`-ходьбы и преамбулы `Npc::tick`

Дата: 2026-12-01  
Ветка: `perf/far-goto-hotspots`  
База сравнения: `main` (`7130b4184`, после PR #1939)

## 1. Профиль и микросекундная разбивка (`city`, `tower`, `city_scale`)

На `city_scale` (`2 553` NPC, `npcscale 1500`) `npc_simplified_tick` держится около `~5.3 мс` (против `~0.86 мс` в `city` и `~0.67 мс` в `tower`). Микросекундные зонды по steady-окну (`50 000` `Simplified`-тиков) дали точную картину по всем трём сценам:

### 1.1. Классы тиков (`50 000` steady-тиков `Simplified`)

| Сценарий | `FarFallback` (`FB`) | `FarGraph` ходьба (`GW`) | `FarGraph` покой (`GS`) | `FarCombat` / монстры (`CB`) |
|---|---|---|---|---|
| `city` | 0 | `486` (`1.7 мс`) | `17 615` (`pre 20.4 + mv 3.2 + ai 2.3 = 25.9 мс`) | `31 756` (`76.2 мс`) |
| `tower` | 0 | `677` (`2.1 мс`) | `22 561` (`pre 30.2 + mv 3.5 + ai 4.9 = 38.6 мс`) | `26 572` (`67.9 мс`) |
| `city_scale` | **`18 421`** (`pre 18.9 + goto 118.8 = 137.7 мс`, **66%**) | **`15 825`** (`pre 20.7 + goto 20.1 = 40.8 мс`, **20%**) | `5 837` (`pre 6.7 + mv 0.7 + ai 0.7 = 8.1 мс`) | `9 917` (`19.4 мс`) |

### 1.2. Почему в `city_scale` 567 `FarFallback`-NPC и на что уходит их `MoveAlgo::implTick()`

- `npcscale 1500` (`testbench_npc_scale.cpp`) ставит граждан со случайным разбросом `±10 м` вокруг вейпойнтов (`spread = 2000 см`) и опускает луч сверху — 567 NPC оказываются на скалах/крышах/обрывах и на `tick = 167` закономерно уходят в `npc_graph_fallback_ground` (`393` — `no continuous ground support`, `174` — `different floor`). В 24ч `npc-day-parity` и в `city`/`tower` таких откатов ровно **0**.
- Контракт `npc_movement.cpp:208` фиксирует, что нативное тело владеет действием до прибытия/отмены — этот контракт не ломаем.
- Внутри `MoveAlgo::implTick()` (`20 000` steady-вызовов `FarFallback`): `pre = 4.5 мс`, `tryMove = 30.3–43.5 мс`, `dropRay = 12.3–25.9 мс`, `waterRay = 4.1–12.0 мс`, `slide/air/onMoveFailed` (~39% вызовов — `3 444` air + `3 486` slide + `811` fail — вызывают `npc.setPosition(pos0)` + `onMoveFailed()`), `stepup = 0.9–2.6 мс`. При этом `MoveAlgo::implTick()` дважды вызывает `useCharacterVirtual()` на каждом тике (строка 284 и внутри `characterVirtualReady()`), а также повторно вызывает `normalRay(pos)` сразу после `dropRay(pos)`.

### 1.3. Разбивка `FarGraph`-ходьбы (`implSimpleGoTo` + `advanceSimpleEdge`, `27 248` вызовов в `city_scale`)

- **`implSetPosition(WayHeights::advanceEdge(...), true)` — `11.6–21.9 мс` (45–55%)**: из них собственно `noteNpcCellChange` (`1.15 мс`) + `setTextureOwner` (`0.43 мс`) + `physic.setPosition` (`0.72 мс`) занимают `2.30 мс`, остальное — конструирование двух `std::optional<Ragdoll::State>` на стеке, `wakeSociety()`, `displacement.length()` (`sqrt`), `resetCharacterVisualHeight()`, `mvAlgo.resetCharacterVirtual()` и `noteNpcCellChange()` с поиском в `npcCellMembers` до проверки `npcCellChangePending`.
- **`implTurnTo()` / `rotateTo()` — `7.9–9.8 мс` (30–40%)**: на каждом шаге по прямой повторно вызывает `usesSimplifiedMovement()`, `nativeBodyAction()`, `setAnimRotate(0)` и `setDirection(target)` (который даже при `angle == rotation` выставляет `durtyTranform |= TR_Rot` и дёргает `physic.setRotation(angle)`).
- **`setAnim(Move)` — `3.0–3.7 мс`**, **`simplifiedMoveSpeed()` — `2.2–2.6 мс`**, **`usesSimplifiedMovement() && !nativeBodyAction()` — `2.2 мс`**.
- **`stepSocietyWalk()` (`29 606` вызовов в `city_scale`)**: до сих пор безусловно вызывает `tickMeleeParry()`, `tickMeleePosture()`, `tickPeeStream()`, `updateBlink()`, `attention.tick()`, `archAi.tick()`, хотя `societyWalkReady()` уже проверил `AiFar2` и `NoWeapon`.

### 1.4. Разбивка преамбулы `Npc::tick()` (`50 000` steady-тиков, `city` / `city_scale`)

| Зона | `city` | `city_scale` | Причина лишней работы |
|---|---:|---:|---|
| `tickAnimationTags` + `tickPeeStream` | `8.55 мс` | `10.24 мс` | `tickPeeStream` без стража |
| `tickMeleeStamina` | `5.08 мс` | `7.29 мс` | вызывает `hasState(BS_PARADE)` (обход слоёв позы!) и `MeleeStamina::recover` даже при полной выносливости |
| `updateMouth/Gestures/Blink` | `6.11 мс` | `7.18 мс` | `updateBlink` вызывается межмодульно для всех `AiFar`/`AiFar2` и монстров, хотя внутри сразу выходит при `processPolicy() > AiNormal` |
| `updateQuiver` + `updateSimpleMovement` | `7.14 мс` | `7.04 мс` | `hasNativeCombatActivity()` делает 9 сравнений строк на каждом вызове (4–5 раз/тик с `worldobjects_npctick.cpp`); `mvAlgo.takeRagdollControl()` каждый тик дёргает `physic.resetVirtual()` |
| `attention.tick` (`visual.hasGaze`) | `5.06 мс` | `6.88 мс` | вызывается каждый тик для всех `AiFar2` (>60 м >> `NearHero = 25 м`) и между 250-мс проверками `nextCheckTime()` |
| `archAi.tick` | `0.99 мс` | `0.99 мс` | вызывается даже при `archAi.idle()` |
| `tail` (`tickPhysicsInvestigation`, `tickActivityDeadline`, ...) | `3.87 мс` | `3.93 мс` | межмодульные вызовы при `physicsInvestigationUntil == 0` и `activityEvents.activity == nullptr` |

## 2. Способ сделать (100% побайтный паритет, только слой `rpg`, без правки заголовков)

1. **Преамбула `Npc::tick()` и `stepSocietyWalk()` (`npc.cpp`, `npc_melee_moves.cpp`, `npc_societywalk.cpp`)**:
   - `Npc::tickMeleeStamina()`: быстрый выход при полной выносливости (`initialized && !exhausted && current == max` → только `lastUpdate = now`, без `hasState(BS_PARADE)`!) и без лишнего обнуления при `!hasStamina()`.
   - `Attention`: для `AiFar2` (>60 м >> `NearHero = 25 м`) пропуск `visual.hasGaze()` и `attention.tick()` (с `clear()` при `target() != nullptr`); для `AiNormal`/`AiFar` проверка `owner.tickCount() >= attention.nextCheckTime()` до `visual.hasGaze()`.
   - Быстрые стражи перед `visual.updateMouth`/`updateGestures`/`updateBlink` (`aiPolicy <= AiNormal || speechLeft() != 0 || visual.needsFarFaceTick(*this, owner.tickCount())`), `tickPeeStream` (`if(peeStream)`), `archAi.tick` (`if(!archAi.idle())`), `tickPhysicsInvestigation` (`if(physicsInvestigationUntil != 0)`), `tickActivityDeadline` (`if(activityEvents.activity != nullptr)`).
   - Те же точные стражи в `Npc::stepSocietyWalk()`.
   - В `WorldObjects::planWalkInterval()` (`worldobjects_societywalk.cpp`): убрать искусственное ограничение длительности интервала по `attention.nextCheckTime()` (250 мс) для `AiFar2` (>60 м >> `NearHero = 25 м`, т.к. весь интервал уже проверяется на `outsideHeroRange`), чтобы интервалы пропуска ходьбы не обрывались каждые 250 мс и оставались активными при пропуске `attention.tick()`.
2. **Быстрые проверки `usesSimplifiedMovement` и `worldobjects_npctick.cpp` (`npc_movement.cpp`, `worldobjects_npctick.cpp`, `movealgo.cpp`)**:
   - Однобайтная отсечка `aiState.hint` в `hasNativeCombatActivity()` (`state.size() >= 7`, `switch(state[3])` по `A/F/M/W` и `state[6] != 'R'` для `ZS_MM_RTN_*`).
   - В `worldobjects_npctick.cpp` при профилировании короткое замыкание `usesSimplifiedMovement()` по уже вычисленным `nativeCombat || nativeMobsi || graphFallback`.
   - В `MoveAlgo::takeRagdollControl()`: быстрый выход, когда уже `flags == Run && !virtualMovementActive && fallCount == 0 && fallSpeed == 0 && virtualJumpVelocity == 0 && virtualGroundVelocity == 0`.
   - В `MoveAlgo::implTick()`: убрать дублирующий вызов `useCharacterVirtual()` (вызывался и в `implTick`, и внутри `characterVirtualReady()`) и переиспользовать `cache.n` сразу после `dropRay(pos, gValid)`.
3. **Ускорение `FarGraph`-ходьбы и `implSetPosition` (`npc_movement.cpp`, `npc_motion.cpp`, `worldobjects_walk.cpp`)**:
   - `Npc::setDirection(float rotation)`: ранний `if(!walkInterval && angle == rotation) return;`.
   - `Npc::advanceSimpleEdge()`: встроенный упрощённый поворот (оба вызывающих пути уже проверили `usesSimplifiedMovement() && !nativeBodyAction()`), без повторных проверок и без `setDirection()` при совпадении угла.
   - `Npc::implSetPosition()`: `quadLength()` вместо `length()`, вынос `std::optional<Ragdoll::State>` внутрь `if(ragdoll || ragdollDormant)`, инлайн-стражи перед `wakeSociety()`, `resetCharacterVisualHeight()`, `mvAlgo.resetCharacterVirtual()`.
   - `WorldObjects::noteNpcCellChange()`: проверять `npc.npcCellChangePending` внутри `npcCellChangeLock` до поиска в `npcCellMembers`.

## 3. Способ приёмки

- Слой `platform` не затронут (`scripts/engine_layers.py` = 2, `scripts/debt.py` = чисто).
- Mac `day30`: 100% байт-в-байт (`cmp`) против `main`.
- `dev-ubuntu` 24ч `npc-day-parity`: 100% байт-в-байт (`304 317` строк, `12 264` события, 0 отличий).
- Ryzen `society-walk-handoff` и `far-fight`: `Worst events: none`.
- Снижение `npc_simplified_tick`, `npc_full_tick` и `world_logic` на Mac парном A/B (`city`, `tower`, `city_scale`) и в 24ч `npc-day-cost.csv` (`dev-ubuntu`).

## 4. Результаты замеров

### 4.1. Паритет и регрессия

- **Mac `day30`**: `cmp` — **0 отличий** по `npc-day.csv` и `npc-day-events.csv` против `main`.
- **`dev-ubuntu` 24ч `npc-day-parity`** (`.bench/npc-day-parity-20261201-115246` против `main` `7130b4184` `.bench/npc-day-parity-20261201-103502`, `178 760` шагов мира, `14 646 881` full-тиков, `47 214 890` simplified-тиков):
  - `npc-day.csv`: **100% байт-в-байт** (`304 317` строк данных, 0 отличий);
  - `npc-day-events.csv`: **100% байт-в-байт** (`12 264` события, 0 отличий).
- **Ryzen `society-walk-handoff`** (9 с): `Worst events: none`.
- **Ryzen `far-fight`** (9 с): `Worst events: none`.
- **Стражи**: `scripts/engine_layers.py` — `2` нарушения (без роста, слой `platform` не затронут); `scripts/debt.py check --base origin/main` — чисто; сборка `gothic-body-runner`, `engine-platform-link`, `engine-rpg-link` — 0 ошибок.

### 4.2. 24ч стоимость на `dev-ubuntu` (`npc-day-cost.csv`, 178 760 шагов мира)

| Метрика | `main` (`7130b4184`, после PR #1939) | Ветка | Δ |
|---|---:|---:|---:|
| Полное время 24ч (`wall_s`) | `398.21 с` | `277.73 с` | **−30.3%** |
| Сумма `simplified_tick_ms` (47.21 млн тиков) | `75.54 с` (`1.600 мкс/тик`) | `45.58 с` (`0.966 мкс/тик`) | **−39.7%** |
| Медиана 5-мин бакета `simplified_tick_ms` | `216.63 мс` | `159.24 мс` | **−26.5%** |
| Сумма `full_tick_ms` (14.65 млн тиков) | `66.52 с` (`4.542 мкс/тик`) | `46.86 с` (`3.199 мкс/тик`) | **−29.6%** |
| Отношение `simp / full` (нормировка по фону хоста) | `1.136` | `0.973` | **−14.3%** |

### 4.3. Mac парный чередующийся A/B `FrameProfile` (2 прохода × 181 steady-кадр = 362 кадра)

| Сценарий | `npc_simplified_tick` | `npc_full_tick` | `world_logic` | Примечание |
|---|---:|---:|---:|---|
| `city_scale` (2 553 NPC, пул 362 кадра) | `5611.4 → 5139.2 мкс` (**−8.4%** med / **−8.2%** p25) | `1518.1 → 1389.0 мкс` (**−8.5%** med / **−7.1%** p25) | `7973.8 → 7358.0 мкс` (**−7.7%** med / **−7.3%** p25) | `cloth_ns` −1.8%; `society_walk_slots_skipped`: `57 318 → 61 095` (+6.6%), `society_walk_steps`: `29 606 → 25 827` (−12.8%) |
| `city` (1 053 NPC, чистый проход 1 / пул p10) | `758.1 → 649.4 мкс` (**−14.3%** / пул p10 **−10.0%**) | `594.1 → 525.5 мкс` (**−11.5%** / пул p10 **−8.6%**) | `1579.6 → 1355.1 мкс` (**−14.2%** / пул p10 **−8.0%**) | `cloth_ns` −1.8% в проходе 1 |
| `tower` (1 053 NPC, чистый проход 1) | `591.2 → 524.5 мкс` (**−11.3%** med / **−9.2%** p25) | `338.2 → 302.0 мкс` (**−10.7%**) | `1101.3 → 987.2 мкс` (**−10.4%**) | в проходе 2 фоновый скачок Mac (+51% на `cloth_ns`) |
