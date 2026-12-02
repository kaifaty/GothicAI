# Архитектурный шаг 4A: перенос статусов через материализацию `ResidentDistrict` и замена RB-деревьев миграций на `IndexedDeadlineHeap`

Дата: 2026-12-03  
Базовый коммит: `4aa0cf653` (после PR #2004).

## 1. Задача и контекст

В [`million-at-120.md`](million-at-120.md#как-должен-жить-один-npc) зафиксировано требование непрерывности жителя при переходе между нативным телом и фоновой симуляцией `ResidentDistrict`:
> «При материализации передаются ID, участок/этаж, состояние действия и его часы, цель, бронь и **эффекты**; при уходе — изменения обратно.»

Сейчас в `ResidentDistrict`:
1. При дематериализации (`dematerializeResident` → `owner.removeNpc`) активные статусы жителя в `StatusEffectSystem` теряются (`forget`), а `ResidentOverride` сохраняет только `hp`, `dead` и `inventoryDelta`.
2. Четыре очереди сроков межрегиональных переходов и миграций (`borderDue`, `transitDue`, `returnDue`, `migrationDue`) реализованы на `std::set<std::pair<Society::Time,uint32_t>>` — красно-чёрных деревьях с отдельной heap-аллокацией (~48 Б) на каждого путешествующего жителя.

## 2. Решение и ловушки

1. **Точная прокрутка статусов за время отсутствия (`StatusEffectSystem::snapshotFor` + `fastForwardAndRestore`):**
   - `snapshotFor(const Npc*, nowSimMs)` снимает активные статусы одного NPC за `O(k)` без обхода остальных актёров; на `dematerializeResident` сохраняется в `ResidentOverride::statuses` + `statusSavedAtMs` (**0 байт** для нетронутых жителей).
   - На `materializeResident` вычисляется `elapsedMs = nowSimMs - statusSavedAtMs`, и `fastForwardAndRestore(...)` точно (в согласии с правилом `StatusEffectSystem` «тик срабатывает строго при `t < expiresAtMs`»):
     - рассчитывает число периодических DOT/HoT-тиков за время отсутствия (`ticksFired`) и применяет суммарную дельту через `tickSink` (с безопасным клампингом при длинных перемотках часов);
     - отбрасывает истёкшие статусы;
     - восстанавливает оставшиеся статусы с точными `remainingMs - elapsedMs` и фазой следующего тика `firstDelay + ticksFired * interval - elapsedMs`.
   - Сейв района обновляется до `CheckpointV9` (полная обратная совместимость при чтении `v1–v8`; для жителей без статусов пишется только счётчик `0`).
2. **Миграция 4 RB-деревьев `ResidentDistrict` на `IndexedDeadlineHeap<Society::Time, uint32_t, uint32_t>`:**
   - В `IndexedDeadlineHeap` добавляется zero-allocation метод `forEachDue(now, limit, fn)` (обход 4-арной кучи с отсечением поддеревьев `due > now` на стековом буфере `128` элементов — `O(1)` при отсутствии просроченных, `O(limit)` при наличии).
   - `borderDue`, `transitDue`, `returnDue`, `migrationDue` переводятся на `IndexedDeadlineHeap` с интрузивными 4-байтными handle в `JourneyPlan`, `TransitEntry`, `ReturnEntry`, `MigrationStream` и прежним детерминированным tie-breaking `(due, id)`.

## 3. Критерии приёмки

- `gothic-scheduler-contract`: проверка `IndexedDeadlineHeap::forEachDue` (пустая, без due, с лимитом, против эталона на 24k fuzz).
- `gothic-mechanics-contract`: проверка `snapshotFor` и `fastForwardAndRestore` (частичный прогон mid-phase, истечение DOT в отсутствии, граничный случай `t == expiresAtMs`, перманентный бафф, неизвестный `statusId`).
- `gothic-modkit-status-contract`, `gothic-modkit-phase4-contract`, `gothic-modkit-v2-contract`, `gothic-society-core-contract`, `engine-platform-link`, `engine-rpg-link`.
- **100% побайтный паритет:** Mac `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) и 24 ч `dev-ubuntu` `npc-day-parity` (`5dcf93ad69210be0` / `7c700f8a7530de76`).
- `engine_layers.py` (`+0`), `debt.py`, `commit_identity.py`, `scripts/check.py run --all`.

## 4. Результаты замеров

### Контракты и проверки (Mac arm64 + Linux GCC на `dev-ubuntu`)
- `gothic-scheduler-contract`: **PASS** — включая `testForEachDue()` (пустая куча, ранний выход, полное совпадение множества с `std::set` на 5 000 случайных записей, точное соблюдение лимита 16) и масштаб 1M таймеров (`15.27×` быстрее, `2.29×` меньше RAM против `std::set`).
- `gothic-mechanics-contract`: **PASS** — включая `testOffScreenFastForward()`:
  - частичная прокрутка mid-phase (`elapsed = 2000 ms`, 2 тика = `-16 HP`, точное продолжение тика ровно в `5200 ms` и истечение в `6200 ms`);
  - полное истечение в отсутствии (`elapsed = 10000 ms`, строго 3 тика до `expiresAtMs` = `-24 HP`, точное соответствие порядку `WorldScheduler`);
  - сохранение перманентного статуса (`armorFlat == 12`) и мягкий пропуск неизвестного `statusId`;
  - масштаб 100k NPC (1k активных DOT × 620 кадров @ 120 FPS, 9 000 тиков): `apply 0.22 ms`, `1.63 us/frame`.
- `gothic-modkit-status-contract`, `gothic-modkit-v2-contract`, `engine-platform-link`, `engine-rpg-link`: **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений слоёв** (`2 → 2`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS** (горячие файлы не выросли).
- `scripts/check.py run --all`: **21 passed**.

### Паритет симуляции (100% побайтно)
- **Mac `day30`** (`NEWWORLD.ZEN`, lockstep):
  - `npc-day.csv`: `2ffbfc2987d0ec493e6a6d59a27dc2d46f9af08729440245a5f73a2f918553a1` (100% совпадение).
  - `npc-day-events.csv`: `05b2ec40e6a58e1d5b6c2f51eacf96c1e9c2f7d261978afeab89ab4757b4dd8b` (100% совпадение).
- **24 ч `dev-ubuntu` `npc-day-parity`** (`NEWWORLD.ZEN`, Linux GCC, headless lockstep, `198 s`):
  - `npc-day.csv`: `5dcf93ad69210be012774146663b8a1aa95623f1c065268e108018d669984d7d` (100% совпадение).
  - `npc-day-events.csv`: `7c700f8a7530de76c83d19bea43d147da1abbb9d41141009677bb08cb86b53fb` (100% совпадение).
