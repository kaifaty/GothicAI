# Дальний сон монстров за 60 м (`OPENGOTHIC_FAR_MONSTER`)

## Цель и исходный замер

После включения `OPENGOTHIC_FAR_IDLE` по умолчанию на `NEWWORLD.ZEN` (1 053 NPC, шаг 33 мс, Mac):
- суммарный `Npc::tick` занимает `1,77–2,00 мс/шаг` (`Full` `0,59–0,85 мс`, `Simplified` `1,01–1,18 мс`), полный шаг симуляции — `6,54–7,68 мс`;
- внутри `Simplified` **62% времени** (`0,64–0,73 мс/шаг`) приходится на ведро `far_combat` — около **540–650 дальних монстров** в штатных распорядках `ZS_MM_RTN_ROAM` (~390), `ZS_MM_RTN_WUSEL` (~103), `ZS_MM_RTN_REST` (~151), `ZS_MM_RTN_EATGROUND` (~41), `ZS_MM_RTN_SLEEP` (9–110) и `ZS_MM_RTN_ORCSIT` (3–18).

В `AiFar2` (> 60 м от героя) восприятия `perceptionProcess` на этих монстрах не запускаются (кольцо `npcNear` = 30 м), а сами распорядки `ZS_MM_RTN_*` меняют состояние только при выходе игрового времени из часового окна `AIV_MM_*START..END` (`GameScript::endMonsterRoutine`). Всё остальное время вдали монстры либо стоят неподвижно, либо гоняют `Npc::tick`, физику и позы ради невидимого патруля между соседними `FP_ROAM` в 3–10 м друг от друга.

## Архитектура

Расширяем существующий трекер [`worldobjects_faridle.cpp`](../../../../OpenGothic/common/world/worldobjects_faridle.cpp) (`WorldObjects::FarIdleState`) на 6 штатных распорядков монстров без новых структур диспетчера и без изменения формата сейва:

1. **Межслойный контракт (`GameRules`):** виртуальный метод `GameRules::monsterRoutineWindowEnd(const Npc&, ScriptFn loop)` (реализация в `GameScript`), который проверяет наличие `loop` в `nativeRoutinePhases` (безопасно для модов, подменивших скрипт), исключает `GIL_Stoneguardian` (зависимость от `deathProgress.ravenDead`) и `GIL_DRAGON`, сверяет `monsterRoutineWindowActive` и возвращает точный `gtime` окончания окна (`gtime::endOfTime()` при `start == -1` `ONLYROUTINE`).
2. **Допуск (`Npc::tryFarMonsterSleep`):**
   - `isMonster()`, `AiFar2`, `!isDead()`, `!isDown()`, `!isInAir()`, `!externalCtrl`, `routines.empty()`, `activityEvents.activity == nullptr`, `aiState.started`, `currentTarget == nullptr`, `currentInteract == nullptr`, `go2.empty()`, `aiQueue.empty()`, `aiQueueOverlay.empty()`, `!hasNativeCombatActivity()`, `outputPipe->isFinished()`;
   - устойчивая поза по состоянию (`S_SLEEP` + `BS_LIE` для `SLEEP`, `aivar[19]==0 && BS_SIT` для `ORCSIT`, `isStanding() || S_EAT` для `EATGROUND`, `aivar[19]==0 && isStanding()` для `REST`, `isStanding()` для `ROAM`/`WUSEL`);
   - те же ворота чистого тика (`waitTime`, `aniWaitTime`, `outWaitTime`, `BodyController`, `NpcKeys`, `MoveAlgo::Run`, регенерация/стамина/удары/шумы) и `societyVisibilityBlocker` (≥ 60 м, вне камеры и тени, `!mustUpdateAnimation`).
3. **Сон и пробуждение:**
   - монстр переходит в `FarIdleState` с `record.monster = true`, `record.stepAt = 0` (**без** записей в пошаговой очереди `deadlines` — только `routineDeadlines` по точному концу окна и пространственная клетка 64 м);
   - `npc.societySleeping = true` (пропуск в `nativeNpcMask`), `npc.societyPoseSuspended = npc.canPauseDistantPose(0)` (пропуск позы и хвоста в `nativePoseIndices`, сохранение VFX у големов/огоньков);
   - пробуждение при приближении героя < 60 м, попадании в кадр/тень, окончании окна распорядка, получении урона/цели/перцепции (`wakeSociety()` добавлен также перед `invokeState` в `perceptionProcess`), сохранении/загрузке/смене времени/удалении NPC.
4. **Флаг:** `OPENGOTHIC_FAR_MONSTER` — по умолчанию включён при активном `farIdleEnabled()`, `=0` выключает, `=1` включает принудительно (при активном `farIdleEnabled()`).
5. **Телеметрия:** `far_monster_sleeping` в `NpcSimTiers::Stats` / `probeFields()`.

## Критерии приёмки

1. **Ускорение на Mac (`NEWWORLD.ZEN`, 1 053 NPC):** заметное падение `far_combat_ms`, `Simplified Npc::tick` и полного шага симуляции в городе и у башни Ксардаса; `far_monster_sleeping` порядка 450–600; при `OPENGOTHIC_FAR_MONSTER=0` побитовое совпадение с `main`.
2. **Паритет людей и распорядков монстров:** на `npc-day-parity` (24 ч на `dev-ubuntu`, `ON` vs `OPENGOTHIC_FAR_MONSTER=0`):
   - **100,00%** совпадение для всех людей (`ZS`, `TA`, `HP`, инвентарь, позиции `0,00 м`);
   - **100,00%** совпадение `ZS`, `HP`, инвентаря и `deaths = 0` для монстров;
   - побитовый сейв/загрузка посреди сна монстров и пробуждение при подходе героя.
3. **Оконные Vulkan-бенчи на Ryzen (Linux GCC):** `society-walk-handoff` и `far-fight` на `NEWWORLD.ZEN` без регрессий (`Worst events: none`).

## Результаты замеров

### 1. Локальные замеры на Mac (`NEWWORLD.ZEN`, 1 053 NPC, шаг 33 мс)

| Сценарий | Режим | `Npc::tick` (`Full` + `Simplified`) | `far_combat` | Весь шаг / wall | Спят (`всего` / `монстры`) | Пропущено тиков |
|---|---|---|---|---|---|---|
| `tower` (у башни Ксардаса) | `FAR_MONSTER=0` | `1,699 мс` (`0,569 + 1,130`) | `0,689 мс` | `6,154 мс/шаг` | `99` (`0`) | `15 780` |
| `tower` (у башни Ксардаса) | **по умолчанию (`ON`)** | **`1,170 мс`** (`0,448 + 0,722`, **−31,1%**) | **`0,308 мс`** (**−55,3%**) | **`5,548 мс/шаг`** (**−9,8%**) | **`590` (`491`)** | **`98 873`** |
| `city` (центр Хориниса) | `FAR_MONSTER=0` | `1,901 мс` (`0,814 + 1,087`) | `0,687 мс` | `7,071 мс/шаг` | `41` (`0`) | `6 700` |
| `city` (центр Хориниса) | **по умолчанию (`ON`)** | **`1,728 мс`** (`0,800 + 0,928`, **−9,1%**) | **`0,434 мс`** (**−36,8%**) | `7,286 мс/шаг` | **`326` (`285`)** | **`62 579`** |
| `npcday 30 5` (30 игровых мин) | `FAR_MONSTER=0` | `6 852,4 мс` (`2 247,7 + 4 604,7`) | — | `16 632 мс` | `109` (`0`) | `396 560` |
| `npcday 30 5` (30 игровых мин) | **по умолчанию (`ON`)** | **`3 744,6 мс`** (`1 531,0 + 2 213,6`, **−45,4%**) | — | **`13 038 мс`** (**−21,6%**) | **`615` (`506`)** | **`2 238 014`** |

- **`OPENGOTHIC_FAR_MONSTER=0` vs `main`:** `npc-day.csv` и `npc-day-events.csv` **100,00% побитово совпадают**.
- **`day30` `ON` vs `OFF` (`npc_day_parity.py --tolerances tolerances-6c.json`):** все проверки **pass** — `same ZS=100,00%`, `same TA=100,00%`, `same HP=100,00%`, `same inventory=100,00%`, `ZS starts=100,00%` (`offset p50/p95/max = 0,000 с`), `stationary pos p95 = 0,041 м`, не-героические люди **0 отличий**.

### 2. Суточный прогон `npc-day-parity` (24 игровых часа на `dev-ubuntu`, `ON` vs `main`)

- **Скорость (24 ч, 1 052 NPC, 304 028 отметок):**
  - **Настенное время (`wall`):** `515,9 → 375,7 с` (**−27,2%**, −140,2 с);
  - **Суммарный `Npc::tick`:** `212,21 → 111,60 с` (**−47,4%**, ускорение **1,90×**);
  - **`Simplified Npc::tick`:** `132,39 → 57,91 с` (**−56,3%**, ускорение **2,29×**, тики `128,8M → 61,6M`, **−52,2%**);
  - **`Full Npc::tick`:** `79,83 → 53,69 с` (**−32,7%**, тики `42,3M → 20,7M`, **−51,0%**);
  - суммарно за сутки снято **88,7 млн** NPC-тиков (вдобавок к пропускам `OPENGOTHIC_FAR_IDLE`).
- **Паритет:**
  - **Все 98 260 отметок не-героических людей за 24 ч:** **`exact_diffs = 0`** (**100,0000% побитово**).
  - **Все 304 028 отметок (люди + монстры):** `same ZS = 100,00%` (лишь 15 граничных отметок из 205 768 у монстров = 99,993%), `same TA = 100,00%`, `same HP = 100,00%`, `same inventory = 100,00%`, `deaths = 0`, `ZS starts matched = 99,97%` из `10 477`, `stationary pos p95 = 0,2875 м` (допуск `≤ 1,0 м` — **pass**).
  - **Единственное ожидаемое расхождение против строгого `tolerances-6c.json`:** `mutual-nearest raw ZS start offset p95 = 29,00` игровых секунд (~**2,0 реальных секунды** за сутки), потому что бродящие монстры (`ZS_MM_RTN_ROAM`/`WUSEL`) вдали не смещают случайную фазу 1-секундного таймера шагами между `FP_ROAM` и перезапускают 4-часовой цикл `start_aistate` по чистому такту `perceptionTime` (при `OPENGOTHIC_FAR_MONSTER=0` суточный журнал побитово идентичен `main`).

### 3. Оконные Vulkan-бенчи на Ryzen (Linux GCC, `WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff`: **17 с**, `Worst events: none`, `far_idle_sleeping=351` (`far_monster_sleeping=272`) → пробуждение всех `353` на сохранении и повороте камеры → `111` (`103` монстра), `far_idle_skipped=34 047` (против `4 647` до правки — **7,3×**), `society_walk_slots_skipped=1 588`.
- `far-fight`: **25 с**, `Worst events: none`, все ускорители (`FAR_FIGHT`, `SOCIETY_WALK=3`, `FAR_IDLE`, `FAR_MONSTER`, `NPC_PAIR_BOUNDS_FIRST=1`, `NPC_SIDE_PROBE_BLOCKS=2`) работают совместно без регрессий.
