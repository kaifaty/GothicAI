# Стыковка `ResidentDistrict` с игровой симуляцией: инвентарь, брони мест и дальние бои

30 ноября 2026. Продолжение [автономной межрегиональной миграции](auto-migration.md). Сейчас двусторонний пул тел `ResidentDistrict` (`OPENGOTHIC_SOCIETY_DISTRICT_BODIES`) переносит между логическим жителем и нативным `Npc` только позицию, `HP` и смерть. Три пробела мешают использовать жителей района как полноценных персонажей мира:
1. Изменения инвентаря (торговля, лут, переданные предметы, расход стрел) теряются при дематериализации.
2. При материализации жителя на занятии (`ZS_SIT_*`, `ZS_SLEEP`, `ZS_COOK_*`, `ZS_STAND_GUARDING`) не связываются нативные `Interactive` и `FpLock`.
3. Готовый в `common/society/` событийный движок дальнего боя `Society::Combat::Encounters` не подключён к `ResidentDistrict`: дальние жители не могут сражаться без спавна тел, а живой бой двух жителей района обрывается при уходе героя дальше 75 м.

## 1. Эталон и ограничения

| Ось | Ориентир / критерий приёмки |
|---|---|
| Инвентарь | **0 Б** для нетронутых жителей; разреженная дельта `(symbolName, signedDelta)` в `ResidentOverride`. Передача/снятие предмета у материализованного жителя переживает дематериализацию (`> 75 м`), сейв/загрузку `v8` и повторную материализацию (`< 60 м`) 1-в-1. |
| Брони мест / мебели | При материализации неидущего жителя с `actObject`/`routineTarget` (mobsi) или `actPoint`/freepoint: свободный `Interactive` связывается через `World::availableMob` + `Npc::setInteraction(mob, true)`, свободный `FP_*` — через `World::findFreePoint` + `Npc::attachToPoint`; при занятости нативным NPC двойной посадки нет. При дематериализации `Interactive` освобождается явно до удаления тела. |
| Дальние бои района | `Society::Combat::Encounters` подключён в отдельном модуле `residentdistrict_combat.cpp` (калибровка `hits_v3`, без спавна тел). 0 нс при отсутствии боёв; 100 одновременных боёв за < 5 мс суммарно; живой бой двух материализованных жителей при уходе героя > 75 м передаётся в `Encounters`, а при возвращении героя < 60 м посреди схватки разворачивается обратно в нативный `ZS_Attack`. |
| Детерминизм и сейв `v8` | Чекпоинт `ResidentDistrict` **v8** (читает v1–v7) сохраняет `inventoryDelta`, базовый инвентарь активных тел и снимки активных боёв через встроенный `Society::Combat::save/restore`. |

## 2. Что уже есть в движке и как стыкуем

- **Инвентарь:** `Npc::inventory().iterator(Inventory::T_Inventory)` + `Npc::addItem(cls, count)` / `Npc::delItem(cls, count)` ([`inventory.h`](../../../OpenGothic/common/game/inventory.h)). На `ActiveBody` фиксируется снимок `baseItems` сразу после `owner.addNpc`, затем накладывается `overrides[id].inventoryDelta`; на `dematerializeResident` вычисляется дельта относительно `baseItems`.
- **Мебель и точки:** `Society::State` хранит `actObject`/`actPoint` (в `Mode::Chosen`) и `routineTarget` (с маской `Society::TargetPoint`), а `Society::World::objects.scheme` даёт имя схемы (`BEDHIGH`, `CHAIR`, `BENCH`, `STOVE` и т.д.). В живом мире `World::availableMob(*npc, scheme)` уже проверяет `reservations.isFree(i, *npc)`, а `World::findFreePoint(*npc, fpName)` — `FpLock`.
- **Дальние бои:** [`common/society/combat.h`](../../../OpenGothic/common/society/combat.h) и [`common/society/encounters.h`](../../../OpenGothic/common/society/encounters.h) уже реализуют событийную очередь `Encounters`, расчёт урона, `sealAttacks`, `withdraw`, `save`/`restore` и проходят контракт `1 000 боёв за 4,12 мс`. Выносим адаптер в новый файл `OpenGothic/common/world/residentdistrict_combat.cpp` (не раздувая горячий `residentdistrict.cpp`).

## 3. Способ приёмки

1. **Инвентарь + сейв v8:** материализовать жителя района, добавить ему предмет (`ITFO_APPLE` / `ITMI_GOLD`), отойти > 75 м (дематериализация), сохранить сейв `v8`, загрузить без `OPENGOTHIC_SOCIETY_DISTRICT`, вернуться < 60 м (повторная материализация) — предмет и точное количество сохранены.
2. **Бронь места/мебели:** материализовать жителя района в сидячем/рабочем занятии у мебели или на `FP_*` — `reservations_bound > 0`, житель привязан к `Interactive` или `FpLock` без двойной занятости; после ухода `Interactive` свободен.
3. **Дальние бои + передача live↔far + сейв v8 + 100 боёв:**
   - запустить дальний бой двух логических жителей (`society fight <idA> <idB>`) без спавна тел → бой разрешается, `HP`/смерть фиксируются в `overrides` и `Society::syncActor`, `resolved_encounters >= 1`;
   - сейв `v8` и загрузка посреди активного боя дают идентичный исход;
   - подход героя < 60 м посреди боя переводит живых участников в нативный `ZS_Attack`; уход героя > 75 м от дерущихся материализованных жителей переводит их обратно в `Society::Combat::Encounters`;
   - 100 одновременных дальних боёв разрешаются без спавна тел за < 5 мс на главном потоке.
4. **Регрессия и гарды:** `gothic-society-core-contract`, `debt.py check`, `engine_layers.py check`, `commit_identity.py check`.

## 4. Измеренные результаты (30 ноября 2026)

Реализация: [`residentdistrict_combat.cpp`](../../../OpenGothic/common/world/residentdistrict_combat.cpp) (новый модуль), [`residentdistrict.h`](../../../OpenGothic/common/world/residentdistrict.h), [`residentdistrict_internal.h`](../../../OpenGothic/common/world/residentdistrict_internal.h), [`residentdistrict.cpp`](../../../OpenGothic/common/world/residentdistrict.cpp) (сокращён с 1757 до 1735 строк), [`world.cpp`](../../../OpenGothic/common/world/world.cpp) (порядок проверки `view.visible` раньше `mustUpdateAnimation` в `societyVisibilityBlocker` для точного отличия `camera_visible` от `native_pose_needed`) и [`testbench_society_export.cpp`](../../../OpenGothic/common/testbench_society_export.cpp) (`society fight`, `society item`, поля `reservations_bound`, `overrides`, `active_encounters`, `resolved_encounters`, `combat_events`, `live_to_far_combats`, `far_to_live_combats`, `combat_ns`, `max_combat_ns`).

| Проверка | Условия | Результат |
|---|---|---|
| **Тест A — Инвентарь + сейв `v8`** | 1053 жителя, `society bodies 16`, рынок Хориниса: `402` (`KDF_511_DARON`) получает `+7 ITMI_GOLD` (`live_count=19`) и `+3 ITFO_APPLE` (`live_count=4`) → уход к башне Ксардаса (`dematerialized=16`, `overrides=1` — остальные 15 нетронутых = 0 Б) → `character save inv_v8` → загрузка `session-inv_v8.sav` без `OPENGOTHIC_SOCIETY_DISTRICT` → возврат на рынок | `402` рематериализуется с сохранёнными дельтами (`override_delta=7 / 3`); `+1 ITMI_GOLD → live_count=20`, `+1 ITFO_APPLE → live_count=5` (**1-в-1**) |
| **Тест B — Мебель / `FP_*` брони** | `data/society/config.json` + `society bodies 32`, рынок → казармы → уход к башне Ксардаса (`dematerialized=32`) → возврат на рынок | `reservations_bound: 5 → 5 → 7` (повторный захват освобождённых мест без утечек и двойной посадки) |
| **Тест C1+C2 — Офскрин-бой + паритет `v8` посреди боя** | `society bodies 0`, `society fight 493 496 lethal`, сейв `session-combat_mid.sav` на `t=4033` (`active_encounters=1`, `combat_events=16`, `hp=263 / 275`), продолжение и загрузка без `OPENGOTHIC_SOCIETY_DISTRICT` ещё на 60 с | Обе ветки **идентичны 1-в-1**: `resolved_encounters=1`, `combat_events=58`, `493` = `ZS_STAND_GUARDING` (`hp=203`), `496` = `DEAD` (`hp=0`), `native_npcs=1053` (0 тел заспавнено) |
| **Тест C3 — Полный цикл `Far → Live → Far`** | `society fight 493 496 0` (нелетальный) → `t=4033` (`16` событий, `hp=263 / 275`, `active_bodies=0`) → приход героя на рынок → `t=5533` → уход героя к башне Ксардаса → `t=9033` → доигрыш до `t=49033` | `far_to_live_combats=1` (оба в `ZS_ATTACK`, `is_attack=true`, точный перенос `hp=263 / 275`) → `live_to_far_combats=1` (`dematerialized=16`, бой возвращён в `Encounters`, `combat_events=32`) → `resolved_encounters=1`, `combat_events=44` (`493 hp=1`, `496 hp=126`) |
| **Тест C4 — 100 одновременных офскрин-боёв** | 100 пар `society fight` (200 жителей), `society bodies 0`, 60 с (`1801` тик) | `resolved_encounters=89`, `active_encounters=11`, `combat_events=7344`, `native_npcs=1053` (0 тел), **`max_combat_ns = 0,169 мс`** (порог `< 5 мс`, запас **30×**), установившийся тик `4,1 мкс` |
