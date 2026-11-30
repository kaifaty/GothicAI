# Расширение `OPENGOTHIC_FAR_IDLE` на стационарные рутины людей

## Анализ 24-часового профиля `AiFar2` (`NEWWORLD.ZEN`, 288 срезов по 5 мин)

После PR #1915 (`OPENGOTHIC_FAR_IDLE`), PR #1917 (`OPENGOTHIC_FAR_MONSTER`) и PR #1925 (`world-step-profile`) на `AiFar2` (> 60 м от героя) **~60% всех человеческих срезов (200+ NPC за срез)** всё ещё не усыпляются и крутят `Npc::tick`:

| Рутина | Ср. NPC/срез (24 ч) | Доля `AiFar2` людей | Почему не спит сейчас |
|---|---:|---:|---|
| `ZS_SMALLTALK` | 49,3 (654 в `city_scale`) | 14,0% | Не в `ActivityEvents`; нативный `runSocialRoutine` действует только при `stateTime >= 8 с` |
| `ZS_SLEEP` / `ZS_SLEEP_DEEP` | 34,9 (до ~120 ночью) | 9,9% | Не в `ActivityEvents`; при `BS_LIE` `ZS_SLEEP_LOOP` не делает ничего до `eTime` |
| `ZS_BANDIT` | 22,1 | 6,3% | Не в `ActivityEvents`; сидя (`BS_SIT`) — ничего до `eTime`, стоя — только при `stateTime >= 6 с` |
| `ZS_SIT_CAMPFIRE` (`Hold`) | 16,2 | 4,6% | Уже в `ActivityEvents`, но `societyRoutineBlocker` блокирует `!point->timed()` и `body != BS_STAND` |
| `ZS_GUARD_PASSAGE` | 11,0 | 3,1% | Не в `ActivityEvents`; тикает на **100 мс (10 Гц)**, но действует только при `stateTime >= 3 с` |
| 16 верифицированных мобси-рутин `ActivityEvents` (`ZS_READ_BOOKSTAND`, `ZS_COOK_STOVE` [306 в `city_scale`], `ZS_SAW`, `ZS_REPAIR_HUT`, `ZS_POTION_ALCHEMY`, `ZS_STOMP_HERB`, `ZS_SMITH_*`, `ZS_COOK_CAULDRON`, `ZS_PRAY_INNOS` и др.) | ~29,0 | ~8,3% | Уже в `ActivityEvents`, но `societyFurnitureHold()` требует `mobInitChecksBody` (только `BENCH`/`CHAIR`/`THRONE`), а `supportsSocietyActivity` отсекает `ZS_SAW`/`ZS_REPAIR_HUT`/`ZS_PRAY_INNOS` |
| `ZS_GOLEMDOWN` | 4,0 | 1,1% | Спящий голем (`aivar[19] == 0`), просыпается только от героя ближе 20 м |

Итого — **~166 NPC/срез (~47% всех `AiFar2` людей)** покрываются без изменения игровой логики.

## План реализации

1. **Разблокировать уже верифицированные `ActivityEvents` (`npc_routine.cpp`):**
   - `ZS_SIT_CAMPFIRE` в `Stage::Hold` (`body == BS_SIT`, `animProgress("S_SIT") >= 0`, `isOnFreePoint("CAMPFIRE")`, `currentFpLock`).
   - Все 16 мобси-рутин `ActivityEvents` (13 без таймера + 3 с `mob->timer` `ZS_SAW`/`ZS_REPAIR_HUT`/`ZS_PRAY_INNOS`) в `Stage::Hold` при `currentInteract->hasSettledUser(*this)` и совпадении `scheme`/`useState`; проверку SFX в `trySocietyEarlyTick` применять только при `owner.isInSfxRange(position())`.

2. **Нативные стационарные рутины вне `ActivityEvents` (`npc_routine.cpp`, `worldobjects_faridle.cpp`):**
   - Новый метод `Npc::tryFarNativeIdle(uint64_t& nextActionMs)` (под тем же флагом `OPENGOTHIC_FAR_IDLE`, `=0` выключает всё):
     - `ZS_SLEEP` / `ZS_SLEEP_DEEP` (`BS_LIE` + `settledFurniturePose()`) → сон до `aiState.eTime`;
     - `ZS_BANDIT` (`aivar[19] == 0`): сидя (`BS_SIT`) → до `eTime`; стоя → побудка ровно на такте `loopNextTime >= sTime + 6000`;
     - `ZS_GUARD_PASSAGE`: побудка ровно на такте `loopNextTime >= sTime + 3000`;
     - `ZS_SMALLTALK` (`isOnFreePoint("SMALLTALK")`): побудка ровно на такте `loopNextTime >= sTime + 8000` (`Npc::setStateTime` уже вызывает `wakeSociety()`, поэтому сброс таймера партнёром `npc_setstatetime(other, 4)` немедленно будит второго участника).
   - `ZS_GOLEMDOWN` (`aivar[19] == 0`) — добавить в `Npc::tryFarMonsterSleep`.
   - В `WorldObjects::FarIdleState::SleepingActor` хранить `nativeThresholdMs`: дедлайны `farIdle->deadlines` продолжают шаг `aiState.loopNextTime` точно по родной сетке `perceptionTimeClampt()` без вызова `Npc::tick`, а при достижении `nativeThresholdMs` будят NPC ровно на родном шаге (с `npc.simTick().pending = elapsed - dt`).

## Критерии приёмки

1. **100,00% побитовый паритет:** 24 ч `npc-day-parity` на `dev-ubuntu` — `npc-day.csv` и `npc-day-events.csv` побитово совпадают с `main` (`0` расхождений по людям, монстрам, `zs_ms`, `aivar_19` и событиям).
2. **Рост `far_idle_sleeping` / `far_idle_skipped` и падение `Npc::tick`:** заметный прирост спящих людей и снижение `npc_simplified_tick` / `npc_full_tick` на Mac (`city`, `tower`, `city_scale`) и 24 ч `npc-day-parity`.
3. **Linux GCC бенчи на Ryzen (`WORLD=NEWWORLD.ZEN`):** `society-walk-handoff`, `far-fight` (`Worst events: none`).

## Результаты замеров

### 1. 24-часовой `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261130-230323` vs база PR #1925 `.bench/npc-day-parity-20261130-210905`)

- **`npc-day.csv`: 100,00% побитовое совпадение** (`0` расхождений из 304 317 строк за 24 игровых часа — все люди, монстры, `zs_ms`, `aivar_19`).
- **`npc-day-events.csv`: 100,00% побитовое совпадение**.
- **`Worst events`**: `none`.

| Метрика (24 игровых часа) | До (PR #1925) | После | Дельта | % |
|---|---:|---:|---:|---:|
| **`full_npc_ticks`** | 20 723 877 | **14 646 881** | −6 076 996 | **−29,3%** |
| **`simplified_npc_ticks`** | 61 635 366 | **47 214 890** | −14 420 476 | **−23,4%** |
| **Всего вызовов `Npc::tick`** | 82 359 243 | **61 861 771** | −20 497 472 | **−24,9%** |
| `full_tick_ms` (сумма) | 86,6 с | **71,0 с** | −15,6 с | **−18,0%** |
| `simplified_tick_ms` (сумма) | 108,5 с | **76,5 с** | −32,0 с | **−29,5%** |
| Суммарный `Npc::tick` | 195,1 с | **147,5 с** | −47,6 с | **−24,4%** |
| `wall_s` (`dev-ubuntu`) | 546,7 с | **438,8 с** | −107,9 с | **−19,7%** |

### 2. Счётчики спящих людей и паритет на Mac (`NEWWORLD.ZEN`, `--game-parity`)

- **`day30` (30 игровых минут):** `npc-day.csv` и `npc-day-events.csv` **100,00% побитово идентичны** базе PR #1925.
- **`far_human_sleeping`** (`far_idle_sleeping - far_monster_sleeping`):
  - `city`: `41 → 74` (**+80%**), `far_idle_skipped`: `62 579 → 68 270`;
  - `tower`: `99 → 192` (**+94%**), `far_idle_skipped`: `98 873 → 111 447`;
  - `day30`: `109 → 201` (**+84%**), `far_idle_skipped`: `2 237 516 → 2 573 590` (**+336 074** пропущенных тика за 30 мин).

### 3. Linux GCC бенчи на Ryzen (`WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff` — `exit 0`, `Worst events: none` (11 с).
- `far-fight` — `exit 0`, `Worst events: none` (16 с).
