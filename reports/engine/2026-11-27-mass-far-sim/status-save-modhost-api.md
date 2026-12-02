# Архитектурный шаг 3C: сохранение/загрузка активных статусов и Luau `ModHost` API (`status.*` + подписки `SimEventBus`)

Дата: 2026-12-02  
Базовый коммит: `40437f2e0` (после PR #2000, #2001).

## 1. Задача и границы

В шагах 3A–3B добавлены `IndexedDeadlineHeap`, `WorldScheduler`, `SimEventBus` и разрежённая `StatusEffectSystem`. Чтобы игровые механики и Luau-моды могли полноценно использовать их в живой игре и сохранениях без правок C++:

1. **Персистентность активных статусов (`save` / `load`):**
   - Сохранение/восстановление активных экземпляров `StatusEffectSystem` с точностью до миллисекунды остатка длительности (`remainingMs`) и фазы периодического тика (`nextTickInMs`), без изменения формата ванильных сейвов при `activeInstanceCount() == 0`.
2. **Luau `ModHost` API (`status.*`):**
   - `status.register(spec)` — декларативная регистрация `StatusDef` из Luau (при загрузке мода или в рантайме, с автоматической синхронизацией в `World::statuses()` при старте и загрузке мира).
   - `status.apply(entity, id, opts?)`, `status.remove(entity, id)`, `status.dispel(entity, tags)` — мутации (запрещены в read-only синхронных хуках, как `world.transaction`).
   - `status.has(entity, id)`, `status.has_tag(entity, tags)`, `status.stacks(entity, id)`, `status.modifiers(entity)` — O(1) read-only запросы, доступные везде.
3. **Мост `SimEventBus` → `ModHost` (`events.on(...)`):**
   - Подписки Luau на `"status.changed"`, `"sim.damage"`, `"sim.npc_lifecycle"` за быстрыми флагами `ModHost::FastFlag` — **0 подписок и 0 нс на кадр**, если ни один мод не слушает соответствующий канал.

## 2. Реализация и ловушки

- **Ловушка 1 — порядок загрузки модов и сейва мира:** определения статусов из Luau-модов должны попасть в `World::statuses()` *до* `WorldObjects::loadStatusEffects(fin)` (или после `GameSession::load` — поэтому `syncStatusDefs` вызывается сразу при старте/создании `World` до `load()`, а неизвестные `statusId` при удалённом моде мягко пропускаются без исключения).
- **Ловушка 2 — сохранность фазы DOT при save/load:** `ActiveInstance` хранит `nextTickAtMs` (обновляется на каждом тике), поэтому `snapshot(now)` записывает `nextTickInMs = nextTickAtMs > now ? nextTickAtMs - now : 1`, а `restore(rec, now)` планирует первый тик через `nextTickInMs` с периодом `def.tickIntervalMs`.
- **Ловушка 3 — `HeadlessWorldAdapter` без моков:** `HeadlessWorldAdapter` содержит реальные `WorldScheduler` + `SimEventBus` + `StatusEffectSystem` (продвигаются из `ModHost::tick`), поэтому `gothic-modkit-status-contract` и `gothic-mod-runner` тестируют реальную механику статусов, DOT-тиков, стихий и шины событий прямо из Luau.
- **Ловушка 4 — границы слоёв (`engine_layers.py`):** `common/modkit/*` и `common/world/{statuseffects,simeventbus,simscheduler}.*` находятся в одном слое `rpg`; новых нарушений слоёв `+0`.

## 3. Критерии приёмки

- `gothic-mechanics-contract` (включая round-trip `snapshot`/`restore` с остатком длительности и фазой DOT).
- `gothic-modkit-status-contract` (живой Luau-мод в `ModHost` + `HeadlessWorldAdapter`: `status.register/apply/remove/dispel/has/has_tag/stacks/modifiers`, взаимодействия стихий, DOT-тики, `events.on("status.changed" | "sim.damage" | "sim.npc_lifecycle")`, запрет мутаций в read-only хуке) + существующие `gothic-modkit-phase4-contract` и `gothic-modkit-v2-contract`.
- **100% побайтный паритет:** Mac `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`, `0` нетайминговых diffs) и 24 ч `dev-ubuntu` `npc-day-parity` (`5dcf93ad69210be0` / `7c700f8a7530de76`).
- `debt.py`, `engine_layers.py` (`+0`), `commit_identity.py`, `scripts/check.py run --all`.

## 4. Результаты замеров

### Контракты и проверки (Mac arm64 + Linux GCC на `dev-ubuntu`)
- `gothic-mechanics-contract`: **PASS** — включая round-trip `snapshot`/`restore` (`remainingMs=3700`, фаза периодического DOT `nextTickInMs=700`, стаки, магнитуда, перенос на другую временную базу, перманентный статус, мягкий пропуск неизвестного `statusId`); 100k-мир (1k активных DOT × 620 кадров @ 120 FPS, 9 000 тиков): `apply 0.53 ms`, `3.83 us/frame`.
- `gothic-modkit-status-contract`: **PASS** — живой Luau-мод на `ModHost` + `HeadlessWorldAdapter`:
  - `status.register` / `status.apply` / `status.stacks` / `status.has` / `status.has_tag` / `status.modifiers` / `status.dispel` / `status.remove`;
  - взаимодействия стихий (`burn` снимает `frost`; `wet` блокирует `burn` → `false, "blocked"`);
  - периодический DOT через `ModHost::tick` (`HP 100 → 90 → 80 → 70`, автоистечение на 3.5 с, перманентный бафф сохраняется);
  - доставка событий `SimEventBus` → Luau `events.on("status.changed" | "sim.damage" | "sim.npc_lifecycle")`, включая реэнтерабельный `status.apply` из обработчика `status.changed`;
  - нулевой оверхед при отсутствии подписчиков (`hasStatusListeners() == false`, `hasDamageListeners() == false`, `hasLifecycleListeners() == false`);
  - read-only защита синхронных хуков (`status.has` / `status.modifiers` разрешены в `damage.calculate`, `status.apply` отклонён как fault мода).
- `gothic-modkit-phase4-contract`: **PASS** (`sync hook mean 1520.2 ns/call`, budget `250000 ns`).
- `gothic-modkit-v2-contract`: **PASS** (включая живой standalone `GameSession`).
- `gothic-scheduler-contract`, `engine-platform-link`, `engine-rpg-link`: **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений слоёв** (`2 → 2`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS** (горячие файлы не выросли; новые реализации вынесены в `modhost_status.cpp`, `worldadapter_status.cpp`, `worldobjects_status.cpp`).
- `scripts/check.py run --all`: **57 passed**.

### Паритет симуляции (100% побайтно)
- **Mac `day30`** (`NEWWORLD.ZEN`, lockstep):
  - `npc-day.csv`: `2ffbfc2987d0ec493e6a6d59a27dc2d46f9af08729440245a5f73a2f918553a1` (100% совпадение).
  - `npc-day-events.csv`: `05b2ec40e6a58e1d5b6c2f51eacf96c1e9c2f7d261978afeab89ab4757b4dd8b` (100% совпадение).
- **24 ч `dev-ubuntu` `npc-day-parity`** (`NEWWORLD.ZEN`, Linux GCC, headless lockstep, `200 s`):
  - `npc-day.csv`: `5dcf93ad69210be012774146663b8a1aa95623f1c065268e108018d669984d7d` (100% совпадение).
  - `npc-day-events.csv`: `7c700f8a7530de76c83d19bea43d147da1abbb9d41141009677bb08cb86b53fb` (100% совпадение).
