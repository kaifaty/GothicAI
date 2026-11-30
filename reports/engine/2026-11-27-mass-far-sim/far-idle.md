# Постоянное владение спокойными стоящими и сидящими NPC без выгрузки мира (`OPENGOTHIC_FAR_IDLE`)

## Цель

Убрать зависимость пропуска тиков и поз для спокойных стоящих/сидящих NPC за 60 м (`persistentSociety`) от внешнего файла мира `OPENGOTHIC_SOCIETY_WORLD`.
Сейчас ускорители дальнего боя (`OPENGOTHIC_FAR_FIGHT`), дальней ходьбы (`OPENGOTHIC_SOCIETY_WALK=3`) и физики ближних/дальних тел (`OPENGOTHIC_NPC_PAIR_BOUNDS_FIRST=1`, `OPENGOTHIC_NPC_SIDE_PROBE_BLOCKS=2`) работают из коробки по умолчанию, а постоянный сон стоящих/сидящих NPC требует внешней выгрузки мира и пилотных флагов (`PILOT_GROUP`, `PILOT_WIDE=1`, `PILOT_EARLY=1`).

## Что умеет движок сейчас

Вся обвязка сна/пробуждения для стоящих и сидящих NPC уже встроена в движок:
- все точки изменения состояния, боя, восприятий, интерактивов и чтения позы вызывают `Npc::wakeSociety()` → `World::wakeSocietyNpc()`;
- `WorldObjects::nativeNpcMask` и `WorldObjects::nativePoseIndices` пропускают NPC с `societySleeping` / `societyPoseSuspended` за $O(\text{бодрствующие})$;
- `WorldObjects::societyDueStep(npc, entered)` точно воспроизводит сетку `NpcSimTick`;
- `Npc::societyRoutineBlocker(state, true, true)` и `Npc::trySocietyEarlyTick()` проверяют все нативные инварианты (стадии `Hold`/`Wait`, типы активностей `supportsSocietyActivity`, мебель `societyFurnitureHold` + `settledFurniturePose`, отсутствие pending/очередей/диалогов/боя/регенерации/стамины/звуков, дистанция $\ge 60$ м, вне камеры и тени).

Единственное, зачем `persistentSociety` требовал `SocietyProjection`, — это таблица спящих, пространственная сетка пробуждения по камере/герою и две очереди дедлайнов (`deadlines` для perception/жестов и `routineDeadlines` для смены строки распорядка).

## Архитектура

Новый модуль [`OpenGothic/common/world/worldobjects_faridle.cpp`](../../../../OpenGothic/common/world/worldobjects_faridle.cpp) встраивает лёгкий нативный трекер `WorldObjects::FarIdleState` (через `std::unique_ptr<FarIdleState> farIdle`):
- **Флаг:** `OPENGOTHIC_FAR_IDLE` — по умолчанию включён при `NpcSimTiers::mode() != Full && Npc::simplifiedMovementEnabled()`; `OPENGOTHIC_FAR_IDLE=0` выключает, `=1` включает принудительно. При активном `SocietyProjection::persistentEnabled()` (явный `OPENGOTHIC_SOCIETY_WORLD`) автономный трекер уступает место проекции и будит своих спящих.
- **Разделение предикатов:** `World::persistentSocietyEnabled()` остаётся строго за `SocietyProjection` (в том числе для `society start` в стенде); общий диспетчер тиков/поз и допуск мебели используют `World::persistentIdleEnabled() = persistentSocietyEnabled() || wobj.farIdleEnabled()`.
- **Самостоятельный допуск:** `Npc::trySocietyEarlyTick(bool standalone)` при `standalone=true` дополнительно проверяет совпадение текущей строки распорядка (`!routines.empty()`, `aiState.funcLoop.isValid()`, `r.callback == aiState.funcIni`, `r.point != nullptr`, `r.wayPointName() == hnpc->wp`), отсутствие активных таймеров ожидания (`nonlethalTarget`, `aniWaitTime`, `outWaitTime`, `hasAnim`), проверку `mobGestureDue()` и ворота `societyRoutineBlocker` + `societyVisibilityBlocker`.
- **Детерминизм:** все индексы и очереди (`deadlines`, `routineDeadlines`, `interestWakes`, `wakeAllFarIdle`) упорядочены по `uint32_t creationSeq`, без зависимости от адресов указателей.
- **Безопасность жизненного цикла:** `WorldObjects::removeNpc()` будит спящего до изъятия; `World::~World()`, `load()`, `save()`, `setDayTime()`, `startSocietyProjection()`, `restoreSocietyProjection()` и `BodyArena::frozenWorld()` вызывают `wakeAllFarIdle()`. Формат сохранений не меняется.
- **Телеметрия:** `NpcSimTiers::Stats` и `probeFields()` выводят `far_idle_sleeping`, `far_idle_sleeps`, `far_idle_wakes`, `far_idle_skipped`.

## Критерии приёмки

1. **Побитовый паритет на Mac (1 500 клонов / 2 553 NPC):** `world.json` при включённом по умолчанию `OPENGOTHIC_FAR_IDLE` побитово совпадает с `OPENGOTHIC_FAR_IDLE=0`; `far_idle_sleeping > 0` и `far_idle_skipped > 0`; замер ускорения шага.
2. **Сохранение и загрузка посреди сна:** сохранение будит спящих и даёт побитовый паритет после загрузки.
3. **Совместимость с `OPENGOTHIC_SOCIETY_WORLD`:** запуск пилота с `PILOT_GROUP=32 PILOT_WIDE=1 PILOT_EARLY=1` проходит без конфликта (`farIdle` уступает проекции).
4. **Суточный паритет `npc-day-parity` (24 игровых часа на `dev-ubuntu`):** побитовое совпадение `npc-day.csv` и `npc-day-events.csv` (100.00%) с `OPENGOTHIC_FAR_IDLE=0` + прохождение `npc_day_parity.py`.
5. **Оконные Vulkan-бенчи на Ryzen (Linux GCC):** `society-walk-handoff` и `far-fight` на `NEWWORLD.ZEN` без регрессий.

## Результаты замеров

### 1. Локальные проверки на Mac (`gothic-body-runner`, lockstep 33 мс)

| Проверка | Параметры | Паритет (`ON` vs `OPENGOTHIC_FAR_IDLE=0`) | Покрытие и время |
|---|---|---|---|
| `society-walk-handoff` + `OPENGOTHIC_SOCIETY_POSE_TRACE=1` | 1 253 NPC, сохранение посреди сна (`walk-mid`), поворот камеры на город (`walk-turned`) | `world.json`, `npc-day.csv`, `npc-day-events.csv` — **100% побитово** (`4f042840…`, `e79dae3a…`, `e3ab0554…`) | `far_idle_sleeping=79` до поворота (`far_idle_skipped=4 378`), `far_idle_wakes=81` после сохранения/поворота (`far_idle_skipped=4 700`) |
| `scale1500` | 2 553 NPC, `wait 1500` + `wait 4000` | `world.json` — **100% побитово** (`635ce204…`) | `far_idle_sleeping=45`, `far_idle_skipped=3 679` |
| `settled_far` | 2 053 NPC, герой у башни Ксардаса, 15 с прогрев + 15 с замер | `world.json` — **100% побитово** (`5b833a81…`) | `sleeps=455`, `wakes=402`, `steady_skipped=38 900` |
| `npcday 30 5` (тихий Mac) | 1 053 NPC, 30 игровых минут | `npc-day.csv` и `npc-day-events.csv` — **100% побитово** | wall `13 227 → 12 681 мс` (**−4,1%**); `Npc::tick` `5 674,0 → 5 217,9 мс` (**−8,0%**: `full` `1 938,7 → 1 765,7 мс` **−8,9%**, `simplified` `3 735,3 → 3 452,2 мс` **−7,6%**); `far_idle_sleeping=109`, `sleeps=2 372`, `wakes=2 263`, `far_idle_skipped=396 560` |
| Совместимость с `OPENGOTHIC_SOCIETY_WORLD` | `PILOT_GROUP=32 PILOT_WIDE=1 PILOT_EARLY=1` на свежей выгрузке | `SocietyProjection` удерживает пилотов (`ALWIN`, `GORAX`, `JORA`, `HALVOR`, `RITTER`, `MOE`, `PABLO`) | `far_idle_sleeping=0`, `far_idle_sleeps=0`, `far_idle_wakes=0`, `far_idle_skipped=0` — автономный трекер полностью уступает проекции |

### 2. Суточный паритет `npc-day-parity` (24 игровых часа на `dev-ubuntu`)

- Сравнение: `OPENGOTHIC_FAR_IDLE` по умолчанию (`ON`) против `OPENGOTHIC_FAR_IDLE=0` (`OFF`), `NEWWORLD.ZEN`, 1 052 NPC, 1 440 игровых минут, 304 028 отметок, 12 262 события.
- **Побайтное совпадение:**
  - `npc-day.csv`: `5bde7fe40994a0e5a9246598c07bdd9bf67e0011b23197fbca36853c92464396` (0 отличий, совпадает с эталоном `main`);
  - `npc-day-events.csv`: `94489e619314a90204cf4a0e7e062e68d1d142314a2db0751d3e5aeef778ad1f` (0 отличий, совпадает с эталоном `main`).
- `scripts/npc_day_parity.py --tolerances scripts/bench/npc-day-parity.tolerances.json`: **100,00%** по всем метрикам (`same ZS=100,00%`, `same TA=100,00%`, `same HP=100,00%`, `same inventory=100,00%`, `position p50/p95/max = 0,00/0,00/0,0 м`, `ZS starts=100,00% из 10 470`, `deaths=0`).
- **Снятые тики за 24 ч:** `full_npc_ticks` `48 791 755 → 42 263 765` (**−6 527 990 / −13,4%**), `simplified_npc_ticks` `139 194 166 → 128 832 351` (**−10 361 815 / −7,4%**), суммарно **−16 889 805** пропущенных NPC-тиков (плюс синхронный пропуск анимационных проходов).

### 3. Оконные Vulkan-бенчи на Ryzen (Linux GCC, `WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff`: **15 с**, `Worst events: none`, `far_idle_sleeping=79 → 8`, `far_idle_sleeps=89`, `far_idle_wakes=81`, `far_idle_skipped=4 647`, `society_walk_slots_skipped=1 588`.
- `far-fight`: **16 с**, `Worst events: none`, совместная работа с `OPENGOTHIC_FAR_FIGHT`, `OPENGOTHIC_SOCIETY_WALK=3`, `OPENGOTHIC_NPC_PAIR_BOUNDS_FIRST=1`, `OPENGOTHIC_NPC_SIDE_PROBE_BLOCKS=2` без регрессий.
