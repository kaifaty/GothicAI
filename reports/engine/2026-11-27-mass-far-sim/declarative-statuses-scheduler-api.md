# Архитектурный шаг 5: декларативные статусы (`data/statuses.json`), зоны/заклинания, транзакции `tx:*_status` и таймеры `ModHost` на `IndexedDeadlineHeap`

Дата: 2026-12-03  
Базовый коммит: `f473fe561` (после PR #2006).

## 1. Задача и контекст

В шагах 3A–4B движок получил `IndexedDeadlineHeap`, `WorldScheduler`, `SimEventBus`, разрежённую `StatusEffectSystem` (с сейвом/лоадом и переносом через `ResidentDistrict`) и базовый Luau API `status.*`. Чтобы создавать игровые механики (яды, ауры зон, эффекты заклинаний, зелья, периодические события) **полностью декларативно** без правок C++ и без лишнего покадрового сканирования в `ModHost`:

1. **Декларативный `data/statuses.json` в `ContentRegistry` (Data Stage Pass 1 + freeze-валидация):**
   - `StatusEffectDef` (на общем `StatusSpec`) загружается из поля `"statuses"` любого `data/*.json` и автоматически синхронизируется в `World::statuses()` в `ModHost::syncStatusDefs` *до* Luau-регистраций.
   - `WorldZoneDef` получает опциональные поля `apply_status` и `remove_status_on_exit` (по умолчанию `true`) — вход/выход героя из зоны (например, ядовитое болото, аура святилища) автоматически применяет/снимает статус без единой строчки Luau.
   - `SpellDef` получает опциональное поле `apply_status` — успешный каст заклинания (`dispatchSpellCast`) автоматически накладывает статус на цель (или на кастера при `target_mode == "self"`).
   - `ContentRegistry::freeze()` проверяет все ссылки `WorldZoneDef::applyStatus` и `SpellDef::applyStatus` на существование в `statusesById` (ловит опечатки на этапе загрузки мода).
2. **Атомарные статусы в `world.transaction`:**
   - `tx:apply_status(entity, statusId, opts?)`, `tx:remove_status(entity, statusId)`, `tx:dispel_status(entity, tags)` — например, употребление противоядия атомарно списывает предмет + снимает `poison` + вешает бафф иммунитета; при провале валидации (нет предмета / нет цели) откатывается целиком.
3. **Таймеры `ModHost` на `IndexedDeadlineHeap` + `timers.every` / `timers.cancel`:**
   - Вместо покадрового `O(T)` сканирования `std::vector<TimerEntry>` с двумя аллокациями векторов каждый кадр — 4-арная куча `IndexedDeadlineHeap<uint64_t, uint64_t, uint64_t>` на мод (`O(1)` проверка `topTime() > simTimeMs` без аллокаций, `O(log₄ T)` на планирование и отмену).
   - Новые Luau-методы `timers.every(interval_ms, fn) -> id` (периодический таймер, `interval_ms >= 1`) и `timers.cancel(id) -> boolean` (безопасна при вызове изнутри собственного колбэка), плюс корректный `lua_unref` активных таймеров в `closeModLua`.

## 2. Ловушки и решения

- **Ловушка 1 — реэнтерабельный `SimEventBus` внутри `TxPlan::commit`:** вызов `world.applyStatus` из `TxPlan::commit` синхронно вызывает `ModHost::dispatchStatusChanged`, если какой-то мод слушает `"status.changed"`. Перед `plan.commit(...)` в `world.transaction` сторож `watchdog` должен быть снят и возвращён после (как уже сделано для `queuedEvents`), а `currentWorld`/`currentMod` сохранены и восстановлены.
- **Ловушка 2 — отмена таймера изнутри собственного колбэка:** при срабатывании `timers.every` запись помечается `inCallback = true`; если колбэк вызвал `timers.cancel(id)`, колбэк-обёртка видит флаг отмены и не перепланирует таймер, а освобождает `fnRef` сразу по возвращении.
- **Ловушка 3 — храповик техдолга (`debt.py`):** `modhost.cpp` — крупный файл; новые tx-биндинги статусов, парсинг тегов и `syncStatusDefs` живут в `modhost_status.cpp`, парсинг JSON-статусов — в `modv2data.cpp`.

## 3. Критерии приёмки

- Расширенный `gothic-modkit-status-contract`:
  - декларативные `data/statuses.json` + `data/worlds.json` (зона с `apply_status`) + `data/spells.json` (заклинание с `apply_status`), включая негативный тест freeze-валидации неизвестного `apply_status`;
  - атомарная `world.transaction` (`tx:consume_item` + `tx:dispel_status` + `tx:apply_status`) с проверкой полного отката при нехватке предмета;
  - `timers.after`, `timers.every` (несколько тиков + самоотмена через `timers.cancel(id)` изнутри колбэка), `timers.cancel` на отложенном таймере и hot-reload без утечки ссылок.
- `gothic-modkit-v2-contract`, `gothic-modkit-phase4-contract`, `gothic-mechanics-contract`, `gothic-scheduler-contract`, `gothic-placeindex-contract`, `engine-platform-link`, `engine-rpg-link`.
- **100% побайтный паритет:** Mac `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) и 24 ч `dev-ubuntu` `npc-day-parity` (`5dcf93ad69210be0` / `7c700f8a7530de76`).
- `engine_layers.py` (`+0`), `debt.py`, `commit_identity.py`, `scripts/check.py run --all`.

## 4. Результаты замеров

### Контракты и сборки
- `gothic-modkit-status-contract`: **PASS** (Luau `status.*` + `SimEventBus` + read-only guard + декларативные `data/statuses.json`/`worlds.json`/`spells.json` с негативной freeze-валидацией + атомарные `tx:apply_status`/`tx:remove_status`/`tx:dispel_status` с откатом и реэнтерабельными `status.changed` + `IndexedDeadlineHeap`-таймеры `timers.after`/`timers.every`/`timers.cancel`, самоотмена внутри колбэка и `reloadScripts`).
- `gothic-modkit-v2-contract`: **PASS** (`buildWorldFromGlb` + standalone `GameSession` + protected hooks).
- `gothic-modkit-phase4-contract`: **PASS** (sync hook mean `1096.1 ns/call`, budget `250000 ns`; 250 us watchdog cutoff `354 us`).
- `gothic-mechanics-contract`: **PASS** (`100k` NPC world / `1k` active DOT: `1.60 us/frame`).
- `gothic-scheduler-contract`: **PASS** (`1M` timers: `18.32×` быстрее и `2.29×` меньше RAM против `std::set`).
- `gothic-placeindex-contract`: **PASS** (копирование `129.54×`, запросы `1.96×`).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`): **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений слоёв** (`2 → 2`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS** (`modhost.cpp` сокращён на ~36 строк).
- `scripts/check.py run --all`: **21 passed** (`0.27s`).

### Паритет симуляции (100% побайтно)
- **Mac `day30`** (`NEWWORLD.ZEN`, headless lockstep):
  - `npc-day.csv`: `2ffbfc2987d0ec493e6a6d59a27dc2d46f9af08729440245a5f73a2f918553a1` (100% совпадение).
  - `npc-day-events.csv`: `05b2ec40e6a58e1d5b6c2f51eacf96c1e9c2f7d261978afeab89ab4757b4dd8b` (100% совпадение).
- **24 ч `dev-ubuntu` `npc-day-parity`** (`NEWWORLD.ZEN`, Linux GCC, headless lockstep, `202 s` wall time):
  - `npc-day.csv`: `5dcf93ad69210be012774146663b8a1aa95623f1c065268e108018d669984d7d` (100% совпадение).
  - `npc-day-events.csv`: `7c700f8a7530de76c83d19bea43d147da1abbb9d41141009677bb08cb86b53fb` (100% совпадение).
