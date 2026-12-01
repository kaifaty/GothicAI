# Исследование: горячие точки `npc_simplified_tick` (`tryFarIdle`, `MoveAlgo::implTick`, преамбула `Npc::tick`)

Дата: 2026-12-01  
Ветка: `perf/simplified-tick-hotspots`  
База сравнения: `main` (`5ba5554e2`, после PR #1936)

## 1. Замеры и профиль `npc_simplified_tick`

Разбивка `OPENGOTHIC_FAR_CLASS_PROFILE=1` по steady-окну (150 кадров) на `city`, `tower`, `city_scale`:

| Сценарий | `far_combat` | `far_graph` | `far_fallback` | `far_mobsi` | `far_idle_sleeping` |
|---|---:|---:|---:|---:|---:|
| `city` (1 053 NPC) | **45.5%** (305/кадр, 3.04 мкс) | **20.6%** (176/кадр, 2.39 мкс) | 0% | 1.5% | 359 (285 монстров) |
| `tower` (1 053 NPC) | **35.6%** (194/кадр, 3.53 мкс) | **21.8%** (175/кадр, 2.40 мкс) | 0% | 1.2% | 683 (491 монстр) |
| `city_scale` (2 553 NPC) | 8.0% (306/кадр, 3.65 мкс) | 16.8% (665/кадр, 3.54 мкс) | **49.6%** (567/кадр, 12.23 мкс) | 0.1% | 360 (283 монстра) |

Микросекундный профиль 50 000 steady-тиков `Simplified`-NPC (`city` / `tower` / `city_scale`):

1. **`tryFarIdle()` — 25.8% всего `npc_simplified_tick` в `city` (`24.8 мс` против `71.4 мс` в `stepNpc`, `hits = 66 / 50 000 = 0.13%`), 16.2% в `tower` (`25.1 мс`), `13.7 мс` в `city_scale`**:
   - В `city` из 30 000 вызовов `tryFarMonsterSleep()` ровно **15 355 (51%)** проходят все проверки и вызов `owner.rules().monsterRoutineWindowEnd()` и каждый кадр отбрасываются в самом конце по `societyVisibilityBlocker` (`camera_visible` / `hero_near`). Ещё **12 912 (43%)** — это монстры в `ZS_MM_RTN_REST` с `aivar[19] == 1` (нет свободного FP `ROAM` рядом).
   - В `city_scale` 35 000/50 000 тиков — идущие NPC (`!go2.empty()`), для которых `tryFarIdle()` всё равно вызывает цепочку методов.
2. **`MoveAlgo::implTick()` для стоящих `Simplified`-монстров — 26% `Npc::tick` в `city` (`18.6 мс` / 50k), `22.1 мс` в `tower` (`21.9 млн` тиков за 24ч `npc-day-parity`)**:
   - Монстры постоянно держат `weaponState() == WeaponState::Fist`, поэтому `usesSimplifiedMovement()` возвращает `false` и каждый кадр они заходят в `MoveAlgo::implTick()` с `dp == {0,0,0}`, `flags == Run`, `pos == cache`, `pos.y == cache.v.y`.
   - Внутри `implTick()` безусловно вызывается `tryMove({0,0,0})` → `tryTranslate()` → `setViewPosition(pos)` (который **каждый кадр** дёргает `visual.setTextureOwner()` и выставляет `durtyTranform |= TR_Pos` на неподвижном NPC!), а затем `dropRay`/`normalRay`/`waterRay` только ради `if(dp == Vec3() && pos.y == ground) return false;`.
3. **Холостые межмодульные вызовы в преамбуле и `tickAnimationTags()` в `Npc::tick()` (`pre 13.6 + face 12.2 = 25.8 мс` / 50k в `city`, `42.2 мс` в `tower`, `35.2 мс` в `city_scale`)**:
   - На каждом тике каждого спокойного дальнего NPC вызываются без предварительной проверки: `updateQuiver()` (для всех монстров и безоружных без лука), `tickBodyImpact()` (при `!ragdoll && speed==0 && !spellFlight`), `tickFoodPool()` (при `foodPool.remaining==0`), `tickMeleeParry()` (при отсутствии стана/парирования и `NoWeapon`), `tickMeleeCharge()` (при `ChargePhase::None`), `tickMeleeAiSpecial()` (при `Special::None`), `tickMeleePosture()` (при `!meleeKnockdown && value==0 && lastHitMs==0`), а в `tickAnimationTags()` — `syncMeleeShadowSwing()` для всех монстров и безоружных людей.

## 2. Способ сделать (100% побайтный паритет, слой `rpg`, без правки заголовков)

1. **Кэш видимости и быстрые отсечки в `WorldObjects::tryFarIdle()` (`worldobjects_faridle.cpp`)**:
   - В `FarIdleState` добавлен счётчик `viewGeneration` (инкремент в `updateFarIdleInterest()` при любом сдвиге камеры/героя) и плоский кэш `visCache` по `npc.societyDispatchIndex` (`{viewGen, seq, pos, rot, midY, radius, visible}`).
   - В самом начале `tryFarIdle()`:
     - мгновенный выход при `npc.currentTarget != nullptr || !npc.go2.empty()` (все три ветки `tryFarIdle` требуют оба условия);
     - проверка `hero_near` за O(1) до кэша (`(hero->position() - pos).quadLength() < FarDistance * FarDistance`);
     - кэш геометрической видимости `farIdle->view->visible(npc)` по `{viewGen, seq, pos, rot, midY, radius}` (кэшируются оба исхода `visible=true/false`, без преждевременного вызова `mustUpdateAnimation` на невидимых NPC); при `visible == true` мгновенный `return false;` до тяжёлых веток и `monsterRoutineWindowEnd()`.
2. **Быстрый путь неподвижного стояния в `MoveAlgo::implTick()` (`movealgo.cpp`)**:
   - При `state == Run && dp == Tempest::Vec3() && movementTrace == nullptr && !npc.isPlayer() && !npc.bodySuspended() && !npc.societyWalkOwned() && npc.physic.position() == pos0` и совпадении кэшей `cache` и `cacheW` с `pos0` при `pos0.y == cache.v.y` — немедленный `return false;` без лишнего `tryMove({0,0,0})`, `setViewPosition(pos)` (`durtyTranform |= TR_Pos`) и повторных лучей.
3. **Быстрые стражи в `Npc::tick()`, `Npc::tickAnimationTags()`, `Npc::updateQuiver()` (`npc.cpp`, `npc_visual.cpp`)**:
   - Инлайн-проверки перед вызовами `tickBodyImpact`, `tickFoodPool`, `tickMeleeParry`, `tickMeleeCharge`, `tickMeleeAiSpecial`, `tickMeleePosture`, `syncMeleeShadowSwing` и ранний выход в `updateQuiver()` при отсутствии лука и колчана.

## 3. Способ приёмки

- Слой `platform` не затронут (`scripts/engine_layers.py` = 2, `scripts/debt.py` = чисто).
- Mac `day30`: 100% байт-в-байт (`cmp`) против `main`.
- `dev-ubuntu` 24ч `npc-day-parity`: 100% байт-в-байт (`304 317` строк, `12 264` события, 0 отличий).
- Ryzen `society-walk-handoff` и `far-fight`: `Worst events: none`.
- Парный A/B `FrameProfile` (`city`, `tower`, `city_scale`) и 24ч стоимость `npc-day-cost.csv` (`dev-ubuntu`): снижение `npc_simplified_tick`, `npc_full_tick` и `world_logic`.

## 4. Результаты замеров

### 4.1. Паритет и регрессия

- **Mac `day30`**: `cmp` — **0 отличий** по `npc-day.csv` и `npc-day-events.csv` против `main`.
- **`dev-ubuntu` 24ч `npc-day-parity`** (`.bench/npc-day-parity-20261201-103502` против `main` `5ba5554e2` `.bench/npc-day-parity-20261201-075452`, `178 760` шагов мира, `14 646 881` full-тиков, `47 214 890` simplified-тиков):
  - `npc-day.csv`: **100% байт-в-байт** (`304 317` строк данных, 0 отличий);
  - `npc-day-events.csv`: **100% байт-в-байт** (`12 264` события, 0 отличий).
- **Ryzen `society-walk-handoff`** (11 с): `Worst events: none`.
- **Ryzen `far-fight`** (10 с): `Worst events: none`.
- **Стражи**: `scripts/engine_layers.py` — `2` нарушения (без роста, слой `platform` не затронут); `scripts/debt.py check --base origin/main` — чисто; сборка `gothic-body-runner`, `engine-platform-link`, `engine-rpg-link` — 0 ошибок.

### 4.2. 24ч стоимость на `dev-ubuntu` (`npc-day-cost.csv`, 178 760 шагов мира)

| Метрика | `main` (`5ba5554e2`) | Ветка | Δ |
|---|---:|---:|---:|
| Полное время 24ч (`wall_s`) | `557.53 с` | `398.21 с` | **−28.6%** |
| Сумма `simplified_tick_ms` (47.21 млн тиков) | `107.52 с` (`2.277 мкс/тик`) | `75.54 с` (`1.600 мкс/тик`) | **−29.8%** |
| Медиана 5-мин бакета `simplified_tick_ms` | `322.04 мс` | `216.63 мс` | **−32.7%** |
| Сумма `full_tick_ms` (14.65 млн тиков) | `88.57 с` (`6.047 мкс/тик`) | `66.52 с` (`4.542 мкс/тик`) | **−24.9%** |
| Отношение `simp / full` (нормировка по фону хоста) | `1.214` (диапазон `main`: `1.214–1.252`) | `1.136` | **−6.4%** |

_(Оптимизации `MoveAlgo::implTick`, преамбулы `Npc::tick` и `updateQuiver` ускоряют и `Full`, и `Simplified`; `tryFarIdle` дополнительно снижает `Simplified`, уменьшая отношение `simp / full`.)_

### 4.3. Mac парный чередующийся A/B `FrameProfile` (2 прохода × 181 steady-кадр = 362 кадра, `main` `5ba5554e2` против ветки)

| Сценарий | `npc_simplified_tick` med / p25 | `npc_full_tick` med / p25 | `world_logic` med / p25 |
|---|---:|---:|---:|
| `city` (1 053 NPC) | `1059.4 → 860.1 мкс` (**−18.8%**) / `945.0 → 677.0` (**−28.4%**) | `890.2 → 678.5 мкс` (**−23.8%**) / `719.8 → 530.4` (**−26.3%**) | `2375.8 → 1808.8 мкс` (**−23.9%**) / `1928.0 → 1387.8` (**−28.0%**) |
| `tower` (1 053 NPC) | `831.4 → 666.7 мкс` (**−19.8%**) / `624.9 → 550.6` (**−11.9%**) | `453.3 → 369.8 мкс` (**−18.4%**) / `358.4 → 319.2` (**−10.9%**) | `1576.5 → 1214.2 мкс` (**−23.0%**) / `1171.0 → 1038.7` (**−11.3%**) |
| `city_scale` (2 553 NPC) | `5347.0 → 5343.9 мкс` (−0.1%) / `5022.0 → 4996.5` (−0.5%) | `1414.9 → 1410.3 мкс` (−0.3%) / `1283.5 → 1269.3` (−1.1%) | `7562.7 → 7592.1 мкс` (+0.4%) / `6965.2 → 6935.4` (−0.4%) |

- В `city` и `tower` оба прохода на Mac шли при высокой фоновой нагрузке (`load average 26–45`), поэтому контрольная зона `destruction_ns` в пуле `city` сошлась в `102.4 → 101.4 мкс` (−1.0%), подтверждая реальный выигрыш ~19–28% в `npc_simplified_tick` / `world_logic`.
- В `city_scale` (`2 553` NPC) `npc_simplified_tick` почти не изменился, потому что 66.4% его времени приходится на движение (`far_fallback` 49.6% + `far_graph` 16.8% внутри `implGoTo()`), а не на стоящих монстров и `tryFarIdle` — это отдельная следующая точка оптимизации.
