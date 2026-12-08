# Архитектурное исследование и проект модкита GothicAI

> **Срез кодовой базы:** `main` (`518fef195`, 2026-11-28, после PR #1786 `native-v3-cutover`, PR #1789 `native-v3-contracts`, PR #1853–#1866).  
> **Решения пользователя (2026-11-28):**
> - Оформить исследование и план в репозитории перед реализацией.
> - Начать с **Phase 0**: подключить Luau в CMake и измерить стоимость границы, `interrupt` и память на `lua_State` через `gothic-mod-bench` на Mac и Ryzen.
> - Для UI крафта в v0.1 сразу делать **отдельный минимальный нативный `CraftingMenu`** со списком рецептов и ингредиентов (не перегружая `DialogMenu::isMobsiDialog()`).

---

## 0. Главный вывод

Для GothicAI оптимальна **двухфазная архитектура модов в духе Factorio / Alan Wake 2 (Northlight)**:

1. **Data Stage (декларативный слой):** текстовые JSON-манифесты и определения контента (`items`, `recipes`, `stations`, `loot`, `trades`, `dialogs`, `quests`, визуалы поверх `OPENGOTHIC_CONTENT`) с пространствами имён `mod_id:name`, графом зависимостей и явными патчами.
2. **Runtime Stage (императивное поведение):** **upstream Luau** (встроенный C++17, режим интерпретатора на старте) с **изолированным `lua_State` на каждый мод** (модель Factorio, а не общий VM как в Roblox), жёсткими бюджетами CPU (`lua_Callbacks::interrupt`) и памяти (`lua_Alloc`), **транзакционным Command API** (`world.transaction` + ключи идемпотентности) и **явным версионированным состоянием без сериализации корутин**.
3. **Граница с ИИ-сервером:** вся детерминированная игровая логика модов исполняется **внутри C++ движка (`ModHost` в слое `rpg`)** и на 100% работает при `GOTHIC_AI=0`; в Python-сервер `gothic-ai` проецируются только декларативные метаданные (описания предметов/квестов для LLM) и структурированные факты (`mod_catalog` / `mod_fact`).

### 4 критических факта из `main`, определяющих архитектуру

| Факт в коде (`518fef195`) | Следствие для модкита |
|---|---|
| **1. Daedalus VM уже вырезан из игры** (PR #1786, PR #1789; [`OpenGothic/CMakeLists.txt`](../../../OpenGothic/CMakeLists.txt)) | `GOTHIC_NATIVE_V3=1` включён в `Gothic2Notr` и `gothic-body-runner`, `common/daedalus` — `EXCLUDE_FROM_ALL`, `BaseStore` отклоняет старые `.DAT`-моды. Модкит строится чисто поверх v3-каталога и `GameRules`. |
| **2. Строгое разделение слоёв `platform` → `rpg` → `gothic` → `bridge`** ([`scripts/engine_layers.py`](../../../scripts/engine_layers.py), [`OpenGothic/common/game/gamerules.h`](../../../OpenGothic/common/game/gamerules.h)) | `ModHost` должен жить в слое `rpg` (или подслое, зависящем только от `platform` + `rpg`), чтобы работать для Хориниса, самостоятельного «Острова» (`island/`) и безоконного `gothic-mod-runner`. |
| **3. Два контура состояния: C++ движок и Python `gothic-ai`** ([`OpenGothic/ai_bridge/aibridge.cpp`](../../../OpenGothic/ai_bridge/aibridge.cpp), [`server/src/gothic_ai/story.py`](../../../server/src/gothic_ai/story.py)) | ИИ-сервер ведёт ветвящуюся SQLite-память (`memory.sqlite3`: хроника, убеждения, преступления, режиссёр), связанную с сейвом через ZIP-секцию `ai/memory`. Нужна жёсткая матрица единственного владельца каждого домена. |
| **4. 10k-симуляция `society-core` изолирована в чистом C++** ([`OpenGothic/common/society/README.md`](../../../OpenGothic/common/society/README.md)) | Нельзя вызывать Luau на каждый тик 10 000 дальних NPC. Моды влияют на дальнюю симуляцию через декларативные правила и редкие доменные события. |

---

## 1. Карта актуальных подсистем (существующие возможности и пробелы)

> В этом разделе описано только **текущее состояние кода** на срезе `518fef195`.

| Подсистема | Файлы в коде | Что уже расширяемо данными | Пробелы для модкита |
|---|---|---|---|
| **Визуальные ассеты** | `OPENGOTHIC_CONTENT`, [`docs/own-content.md`](../../../docs/own-content.md), [`docs/content-delivery.md`](../../../docs/content-delivery.md) | Подмена текстур, GLB-мешей, голов, VOB-слоёв поверх базы (`materials.json`, `meshes.json`, `characters.json`, `vobs.d/*.json`) | Плоский каталог; нет стека модов, приоритетов, namespace и регистрации новых архетипов |
| **Определения предметов и базовые эффекты** | [`itemdefinitions.h`](../../../OpenGothic/common/itemdefinitions.h), [`itemdefinitionruntime.h`](../../../OpenGothic/common/game/itemdefinitionruntime.h), [`gamescript_items.cpp`](../../../OpenGothic/common/game/gamescript_items.cpp), [`gamescript_itemroutines.cpp`](../../../OpenGothic/common/game/gamescript_itemroutines.cpp) | `items.json` + таблицы `restoreEffects`, `fullRestoreEffects`, `permanentAttributeEffects`, `armorSetEffects`, `fightSkillEffects`, `equipmentStatEffects`, `documents` | Привязаны к единой v3-базе и SHA `stockProgram`; особые предметы зашиты в `applyQuestEquipmentEffect`; неизвестный `callback` бросает `std::runtime_error` ([`gamescript.cpp`](../../../OpenGothic/common/game/gamescript.cpp)) |
| **Экземпляр предмета и инвентарь** | [`itemrecord.h`](../../../OpenGothic/common/world/records/itemrecord.h), [`item.h`](../../../OpenGothic/common/world/objects/item.h), [`item.cpp`](../../../OpenGothic/common/world/objects/item.cpp), [`inventory.cpp`](../../../OpenGothic/common/game/inventory.cpp) | — | **Нет свойств экземпляра** (качество, износ, температура). `Inventory::addItem` всегда сливает стопки по `findByClass(cls)`. Все операции (`delItem`, `transfer`, `use`, `equip`, `buyItem`, `sellItem`) и `InventoryMenu` адресуют предметы по `size_t cls`, а не по экземпляру |
| **Крафт и MOBSI** | [`interactive.h`](../../../OpenGothic/common/world/objects/interactive.h), [`interactive.cpp`](../../../OpenGothic/common/world/objects/interactive.cpp), [`dialogmenu.cpp`](../../../OpenGothic/common/ui/dialogmenu.cpp) | `Interactive::invokeStateFunc` → `useInteractive` → `StoryGraph` + `DialogMenu::isMobsiDialog()` | Нет реестра рецептов, транзакций крафта и специализированного UI станций (`CraftingMenu`) |
| **Торговля и трофеи** | [`npc_inventory.cpp`](../../../OpenGothic/common/world/objects/npc_inventory.cpp), [`inventorymenu.cpp`](../../../OpenGothic/common/ui/inventorymenu.cpp), [`tradeinventorydata.h`](../../../OpenGothic/common/game/definitions/tradeinventorydata.h) | Таблицы стока (`tradeinventorydata`, `deathtrophydefinitions`) | `buyItem`/`sellItem` используют фиксированный `tradeValMult` без хуков цены/запрета и без атомарного отката |
| **Сюжет и диалоги** | [`nativeexec.h`](../../../OpenGothic/ai_bridge/storygraph/nativeexec.h), [`gamescript_storyhost.cpp`](../../../OpenGothic/common/game/gamescript_storyhost.cpp), [`storyruntime.cpp`](../../../OpenGothic/ai_bridge/storyruntime.cpp), [`storyeffects.cpp`](../../../OpenGothic/ai_bridge/storyeffects.cpp) | `NativeInterpreter` исполняет 11 047 стоковых программ и патчи AI-режиссёра | Закрытый словарь `StoryEffect` (17 видов), лимит `directorCapacity = 1024`, плоский `NativeValue` без структур/таблиц/модулей |
| **Сохранения (v57)** | [`savearchive.h`](../../../OpenGothic/common/savearchive.h), [`gamesession.cpp`](../../../OpenGothic/common/game/gamesession.cpp), [`scriptvars.h`](../../../OpenGothic/common/game/definitions/scriptvars.h) | ZIP (miniz) с именованными секциями + `saveExtFn` | `WorldObjects::npcId/itmId/mobsiId` ([`worldobjects.cpp`](../../../OpenGothic/common/world/worldobjects.cpp)) — линейный поиск по индексу вектора; нет секций `mods/` и `registry_map` |
| **Реакции NPC, преступления, бой** | [`gamescript_rules.cpp`](../../../OpenGothic/common/game/gamescript_rules.cpp) (172 КБ), [`damagecalculator.cpp`](../../../OpenGothic/common/game/damagecalculator.cpp), серверные `crimes*.py` | — | Зашито в C++ и Python-сервере |

---

## 2. Выбор среды исполнения

| Критерий | **Upstream Luau** *(выбран)* | **Rust → Wasm → Wasmtime** | **AssemblyScript → Wasmtime** | **SLua (Second Life)** |
|---|---|---|---|---|
| **Сборка CMake (macOS/Linux/Win)** | Чистый C++17 (`Luau.VM`, `Luau.Compiler`, `Luau.Ast`), ~1–2.5 МБ release, 0 новых тулчейнов | Тянет Rust/Cargo в CMake, `libwasmtime.a` ~15–30 МБ release (100–250 МБ debug), OS-специфичные системные либы | Как Wasmtime + Node/npm у моддера | Сторонний форк с собственным diff (`Ares`/Eris) |
| **Цикл человека и кодинг-агента** | Текстовые `.luau` в Git, без шага сборки, `--!strict` + `luau-analyze` + `luau-lsp` по `.d.luau`, reload <50 мс | `cargo build` на правку, бинарные `.wasm`, borrow checker | «Ложный TS»: нет полноценных замыканий/динамики/npm, постоянные ошибки агентов | Как Luau, но привязка к форку |
| **Граница API** | Прямой C-стек, нативные `vector` и `buffer`, нет линейно-памятного маршалинга строк | ~30–50 нс базовый переход + маршалинг строк/структур через линейную память (C++ WIT всё ещё сырой) | Ручной ABI + свой GC внутри линейной памяти Wasm | Как Luau |
| **Изоляция и бюджеты** | `luaL_sandbox`, запрет сырого байткода, `lua_Callbacks::interrupt` на back-edges, лимит RAM через `lua_Alloc` | Линейная память + детерминированный `Fuel` | Как Wasmtime, но паузы внутреннего GC | Как Luau + обход кучи |
| **Сохранения и обновления** | Явное версионированное состояние + миграции (модель Factorio) | То же | То же | Сериализация корутин хрупка при обновлении кода мода |
| **Горячие вычисления** | Интерпретатор (~5–15× медленнее C++); есть опциональный Luau CodeGen (x64/ARM64) | Близко к C++ (Cranelift JIT) | Быстро на скалярах, медленнее на аллокациях | Как Luau + JIT |

### Зафиксированные решения по рантайму
- **Один рантайм для v1:** upstream **Luau** (режим интерпретатора в v0.1; без генерации исполняемого кода `W^X`, с опциональным бенчмарком `Luau.CodeGen` в Phase 0 как справочной точкой для Phase 4).
- **Изоляция: 1 `lua_State` = 1 мод** (модель Factorio): отдельный `lua_Alloc` (жёсткий потолок RAM на мод), отдельный GC, чистая выгрузка/перезагрузка одного мода, межмодовое общение только через типизированные события и интерфейсы `ModHost`.
- **Без сериализации корутин (SLua не берём):** моды хранят только явные сериализуемые данные (`state`) и декларативные C++-таймеры; обновления версий проходят через явные функции `migrations`.

---

## 3. Архитектура ModHost и Mod SDK (предложение)

### 3.1. Слои и владение состоянием

- **Слой размещения:** `ModHost`, `ContentRegistry`, `EntityId/ItemUid`, `Transactional Command Bus` и `Gameplay Event Bus` размещаются в слое **`rpg`** (не зависят от `gothic` и `bridge`).
- **Единственные владельцы состояния:**
  - `ContentRegistry` (C++ Data Stage) — архетипы предметов, рецептов, станций, лута, торговцев (read-only в Runtime Stage).
  - Движок + `ModHost` — мир, `EntityId`, `ItemUid`, `ItemInstanceProps`, `ModState`, таймеры, ключи идемпотентности (сохраняются в ZIP сейва v58).
  - `GameScript` / `StoryRuntime` — сток-состояние Gothic II (`C_INFO`, `ScriptVars`, `QuestLog`) до постепенного переноса в `base_gothic`.
  - Python `gothic-ai` (`memory.sqlite3`) — LLM-диалоги, убеждения, слухи, доверие, хроника, AI-режиссёр; получает от модов `mod_catalog` и `mod_fact` через `AiBridge`.
  - `common/society/` — дальняя 10k-симуляция (только декларативные данные в Data Stage и редкие события).

### 3.2. Жизненный цикл, порядок загрузки и перезагрузка

1. **Discovery & Topo-Sort:** `base_gothic` → `dependencies` → `load_after` → лексикографический порядок по `mod_id`. Проверка `sdk_api` и `conflicts` до загрузки мира.
2. **Data Stage (2 прохода):**
   - Проход 1 (`definitions`): каждый мод добавляет объекты только в свой namespace (`<mod_id>:<name>`).
   - Проход 2 (`patches`): декларативные JSON-патчи чужих/базовых объектов (`merge`, `replace`, `add_ingredient`, `remove_loot`). Конфликты одного поля логируются явно; побеждает последний по порядку загрузки.
   - Заморозка `ContentRegistry` и назначение компактных сессионных `uint32_t` ID.
   - Визуальные замены (`materials.json`, `meshes.json`, `vobs.d/*.json`) монтируются стеком поверх `OPENGOTHIC_CONTENT` с соблюдением правил [поставки контента](../../../docs/content-delivery.md) (никаких файлов оригинала).
3. **Runtime Stage:** per-mod `lua_State`, компиляция только из `.luau` исходников, вызов `on_init` / `migrate` + `on_load` / `on_mod_config_changed` / `on_ready`.
4. **Безопасная перезагрузка:**
   - `mod reload` (Runtime-only, цель `<50 мс`): пауза вне активной транзакции → закрытие модальных UI перезагружаемого мода (`CraftingMenu`/`DialogMenu`) без поломки C++ анимаций и `AiQueue` → снятие подписок → сохранение `state` в C++ → пересоздание `lua_State` → `on_load(state)` → восстановление persistent-таймеров (хранятся в C++ по имени обработчика + JSON payload). При ошибке компиляции — откат к предыдущему `lua_State` или изоляция мода в `faulted`.
   - `mod reload --full` (Data + Runtime): быстрый snapshot сейва в память → пересборка `ContentRegistry` → восстановление сессии.

### 3.3. Контракты данных, атомарность и UI

- **Экземпляры предметов (`ItemInstanceProps`):** опциональный `std::unique_ptr<ItemInstanceProps>` на `Item` (`quality`, `durability`, `max_durability`, `temperature` + namespaced `custom`). У ванильных предметов `nullptr` (0 оверхеда). `Inventory` объединяет стопки только при совпадении `(archetype_id, unique == false, stack_key)`. Все операции инвентаря и `InventoryMenu` переводятся на `ItemUid`.
- **Атомарность и идемпотентность:**
  - Декларативные рецепты исполняются в C++ неделимо: проверка станции, инструмента, ингредиентов и read-only `can_craft` → атомарное списание/создание с `compute_props` → только после коммита событие `crafting.completed`.
  - Императивные мутации идут через `world.transaction(fn)`: сбор типизированного `TxPlan` → атомарный коммит в C++ только после успешного завершения `fn` без ошибок и превышения CPU-бюджета.
  - Защита от повторной выдачи: `tx:once(key)` проверяет и записывает ключ атомарно в рамках той же транзакции; ключи сохраняются в `mods/idempotency.json`.
  - Торговля: read-only цепочка `trade.quote` (бюджет `≤0.25 мс`, без мутаций) → атомарный обмен `ItemUid` и золота в C++ → событие `trade.completed`.
- **Изоляция сбоев:** каждый вызов в `lua_pcall`; при ошибке или превышении бюджета CPU/RAM отбрасывается незакоммиченный `TxPlan`, пишется структурированная ошибка (`mod_id`, `event`, `file:line`, `stack`, `budget_us`), остальные моды продолжают работу; circuit breaker ставит на паузу систематически падающий обработчик.
- **Нативный UI в v0.1:**
  - **Отдельный минимальный нативный `CraftingMenu`** (решение пользователя 2026-11-28): открывается на станциях крафта (например `BSANVIL`, `BSFIRE`, алхимический стол), показывает список доступных рецептов из `ContentRegistry`, требуемые/имеющиеся ингредиенты, превью результата и статус `can_craft`, вызывает атомарную транзакцию крафта.
  - Динамические строки тултипа в `InventoryMenu::drawInfo` из `ItemInstanceProps` + read-only `on_item_tooltip`.
  - Нативные тосты/уведомления (`ui.notify`, `ui.toast`), записи дневника (`journal.*`), варианты диалогов (`DialogGraph`).

### 3.4. Сохранения v58

В ZIP-архиве (`SaveArchive::Current = 58`) добавляются:
- `mods/manifest.json` — активные моды (`id`, `version`, `state_schema`) + `registry_map` (`string_id ↔ save_numeric_id`, защита сейвов от смены порядка загрузки).
- `mods/<mod_id>/state.json` — явное сериализуемое состояние мода (без функций/корутин/userdata).
- `mods/timers.json` и `mods/idempotency.json`.
- **Обновление мода:** цепочка миграторов `migrations[v -> v+1]` до `on_load`; при падении мигратора сейв не перезаписывается.
- **Удаление мода:** предупреждение и подтверждение → перенос старого `state` в `mods/_orphaned/`, сброс таймеров, мягкая очистка пропавших архетипов без падения загрузки.

---

## 4. Инструментарий для человека и кодинг-агента

- **Единая схема SDK (`sdk/schema/v1/`):** генератор `scripts/modsdk/gen_sdk.py` строит из одной схемы C++ привязки, `.d.luau` типы для `luau-analyze` / `luau-lsp`, JSON Schemas данных и Markdown-справочник API.
- **CLI `gothic-mod`:**
  - `init` — шаблон мода (`--!strict`, `.luaurc`, `mod.json`, тест-сценарий).
  - `check` — валидация схем, ссылок, namespace, прав и `luau-analyze --defs gothic_sdk.d.luau` (<0.5 с).
  - `test` — безоконный `gothic-mod-runner` на синтетическом мини-мире (без GPU и без установки Gothic II) либо на v3-базе Хориниса; пишет `mod_trace.jsonl` (события, транзакции, ошибки, время в мкс, пик RAM).
  - `inspect-save` — дамп `mods/` из `.sav`.
  - `pack` — детерминированный `.gmod` (ZIP + SHA-256) с отклонением файлов оригинальной базы.

---

## 5. Поэтапный план внедрения и критерии приёмки прототипа

| Фаза | Содержание | Критерий завершения |
|---|---|---|
| **Phase 0: Спайк и замеры** | Вендоринг upstream Luau (`OpenGothic/lib/luau/`) + CMake + `gothic-mod-bench` на Mac и Ryzen (стоимость вызовов, `interrupt`, память на `lua_State`, hot reload, интерпретатор vs CodeGen) | Подтверждённые числа и бюджеты в разделе 6 ниже; чистый прогон `engine_layers.py` |
| **Phase 1: Фундамент ядра** | `EntityId` + `O(1)` lookup; `ItemUid` + `ItemInstanceProps` + `stack_key` в `Inventory`/`InventoryMenu`; `ContentRegistry` (Data Stage + патчи + `registry_map`); сейв v58 | C++ контракты: два клинка с разными свойствами не сливаются, переживают v58 save/load и смену порядка модов |
| **Phase 2: ModHost + SDK v1 + `CraftingMenu` + сквозной прототип** | `ModHost` (per-mod `lua_State`, sandbox, бюджеты, `world.transaction`, `tx:once`, таймеры, hot reload), генератор SDK, `gothic-mod` CLI, `gothic-mod-runner`, нативный `CraftingMenu`, хуки `use`/`trade.quote`/`loot` | **Сквозной прототип** (`ember_smithing` + `guild_renown` + `faulty_listener`) реализован и проверен агентом при **0 правках C++** |
| **Phase 3: Сюжет, квесты, репутация, ИИ-мост** | Квестовый/диалоговый SDK поверх `DialogGraph`/`QuestLog`, репутация/распорядки, проекция `mod_catalog`/`mod_fact` в Python `gothic-ai`, старт переноса стока в `base_gothic` | Агент собирает квест-кампанию; AI-NPC знает о выкованном предмете и квесте мода; работает и при `GOTHIC_AI=0` |
| **Phase 4: Бой, урон, заклинания, расширенный UI** | Контракты синхронных хуков (`damage.calculate`, `spell.cast`) с бюджетом `≤0.25 мс`, оценка включения `Luau.CodeGen` по замерам, декларативные панели UI | Нет регрессии P95 времени кадра на боевом стенде |

### Критерии приёмки сквозного прототипа (Phase 2)
1. Кодинг-агент по публичному SDK (`api-v1.md`, `gothic_sdk.d.luau`, `gothic-mod`) создаёт и проверяет мод `ember_smithing` без изменений C++.
2. Полный цикл в `gothic-mod-runner` и `Gothic2Notr`: новый предмет (`ember_blade` с `quality/temperature`) → рецепт на кузнице (`BSANVIL` через `CraftingMenu`) → атомарное списание ингредиентов и `tx:once` XP → применение / продажа с `trade.quote` → сохранение v58 и загрузка → обновление `state_schema` v1→v2 через `migrations.luau`.
3. Взаимодействие двух модов: `guild_renown` слушает `ember_smithing:blade_forged` и добавляет скидку в `trade.quote`.
4. Отказоустойчивость: третий мод падает исключением и зацикливается в том же событии — `ModHost` обрывает его по CPU-бюджету, откатывает его транзакцию и не мешает работе первых двух модов и крафта.
5. `mod reload` обновляет формулу в `scripts/main.luau` без перезапуска мира и потери `ModState`.

### Ограничения первого выпуска (v0.1)
- Нет конструктора произвольных GUI-окон (только `CraftingMenu`, тултип, тосты, дневник, диалоги).
- Нет синхронных хуков боя/урона/заклинаний и по-кадровых колбэков 10k NPC.
- Горячая перезагрузка новых архетипов/мешей требует `mod reload --full`.
- Нет файлового/сетевого I/O, FFI, мультиплеера и сериализации корутин.

---

## 6. Замеры Phase 0 (подтверждение бюджетов на Mac и Ryzen)

Стенд: [`OpenGothic/tests/mod_bench.cpp`](../../../OpenGothic/tests/mod_bench.cpp) (цель CMake `gothic-mod-bench`, сборка `RelWithDebInfo`, вендоринг upstream **Luau 0.748** `3d91c9d5c280c95bfc4be63aac46012cf861d394` в [`OpenGothic/lib/luau/`](../../../OpenGothic/lib/luau/) — только `Common`, `Ast`, `Bytecode`, `Compiler`, `VM`, всего `2,6 МБ` исходников).

- **Mac:** Apple M1 Pro, macOS, AppleClang 21.0 (`QOS_CLASS_USER_INTERACTIVE`), бинарник `1,3 МБ` (`918 КБ` stripped).
- **Ryzen:** AMD Ryzen 9 3950X, Ubuntu Linux 7.0, GCC 15.2 (через `scripts/gq run --class quiet`), бинарник `12 МБ` (`1,1 МБ` stripped).

| Метрика | Цель (гипотеза) | Apple M1 Pro (Mac) | Ryzen 9 3950X (Linux) | Вывод |
|---|---:|---:|---:|---|
| **Размер бинарника (stripped, VM+Compiler+Ast)** | <3 МБ | **918 КБ** | **1,1 МБ** | В 15–25× легче Wasmtime; 0 новых тулчейнов |
| **Память 1 изолированного `lua_State` (`lua_Alloc`)** | <500 КиБ | **443,0 КиБ** live / **458,9 КиБ** peak | **443,0 КиБ** live / **458,9 КиБ** peak | Побайтно совпадает; модель **1 `lua_State` = 1 мод** подтверждена |
| **RSS-дельта 50 / 100 изолированных модов** | <25 МБ на 50 модов | **22,42 МБ** / **44,36 МБ** | **9,81 МБ** / **19,89 МБ** | Запас кратный на обеих ОС |
| **Жёсткий лимит RAM (`512 КиБ` vs `memory_bomb`)** | `LUA_ERRMEM`, сосед жив | **caught=yes, sibling=yes** | **caught=yes, sibling=yes** | Утечка/OOM одного мода изолирована полностью |
| **Граница C++↔Luau: простой query (`ping + host_get_attr`)** | <100 нс | **45,9–49,7 нс** | **60,9–64,6 нс** | В 1,5–2× быстрее целевого порога |
| **Граница C++↔Luau: `trade.quote` (таблица in/out)** | <500 нс | **299,6–323,1 нс** | **344,8–352,3 нс** | Укладывается с запасом |
| **Граница C++↔Luau: крафт `TxPlan` (4 host-ops + commit)** | <1000 нс | **192,2–205,9 нс** | **257,4–258,2 нс** | ~0,25 мкс на полную 4-шаговую транзакцию |
| **Оверхед `interrupt` на плотном цикле (5M итераций):** | <5% | | | |
| — *inline polling (`cb.interrupt` всегда задан, stride=64)* | — | **+36,9…+48,0%** | **+28,5…+29,2%** | **Ловушка:** держит `LUAU_UNLIKELY` slow-path на каждом back-edge |
| — *внешний watchdog (`cb.interrupt == nullptr` на горячем пути)* | <5% | **+0,22%** *(повтор без прогрева +9,2%)* | **+0,19…+0,53%** | **Рабочий паттерн:** практически нулевой оверхед |
| **Отсечение `while true do end` (250 мкс / 2000 мкс):** | +100 мкс | | | |
| — *inline polling (stride=64)* | — | med **278 мкс** / **2037 мкс** | med **253 мкс** / **2003 мкс** | Точность <35 мкс на обеих ОС |
| — *watchdog (`cv.wait_until`)* | — | med **1170–1200 мкс** / **7,1–9,0 мс** | med **308–320 мкс** / **2061–2075 мкс** | На Linux точность `+60…+75 мкс`; на macOS фоновый поток попал под timer coalescing (нужен `QOS_CLASS_USER_INTERACTIVE` / `dispatch_source` в `ModHost`) |
| **Hot reload (1 мод / 10 модов × ~500 LOC Luau)** | <50 мс на 10 модов | **0,97–1,01 мс** / **9,83–9,94 мс** | **0,95–0,97 мс** / **9,22–9,23 мс** (P95 9,7–9,9 мс) | В 5× быстрее целевых 50 мс |
| **Боевая формула `swordDamage + meleeMultiplier` (интерпретатор)** | <50 мкс/удар | **437 нс** (**0,437 мкс/удар**) | **428–439 нс** (**0,43 мкс/удар**) | **В 100× быстрее порога**, идентичный checksum `10140000`; **`Luau.CodeGen` (JIT) не нужен даже для Phase 4** |

### Архитектурные выводы Phase 0 (подтверждены замерами)

1. **Изоляция `1 lua_State = 1 мод` принята окончательно:** `443 КиБ` на мод и чистый перехват OOM без влияния на соседние моды.
2. **Контроль CPU — внешний watchdog, а не постоянный `cb.interrupt`:** постоянная установка `cb.interrupt` даёт `+26…48%` замедления циклов (бьёт в `LUAU_UNLIKELY(!!interrupt)` в `VM_INTERRUPT()`). Внешний watchdog держит `cb.interrupt == nullptr` в штатной работе (`~0,2–0,5%` оверхеда) и выставляет `watchdogAbortHandler` только по истечении дедлайна. В `ModHost` на macOS поток watchdog должен получать `QOS_CLASS_USER_INTERACTIVE` (или `mach_wait_until` / `DISPATCH_TIMER_STRICT`), чтобы избежать timer coalescing ядра macOS.
3. **Интерпретатор Luau достаточен на весь дорожный план (включая Phase 4):** полная формула ближнего боя с множителями скорости/угла и свойствами предмета считается за `0,44 мкс` (`50` ударов в кадр = `0,022 мс`). `Luau.CodeGen` не вендорится — экономим `1,7 МБ` исходников и избегаем `W^X`/JIT-осложнений.
4. **Слои движка не нарушены:** `scripts/engine_layers.py check --base origin/main` — `0` новых нарушений включений и `0` новых чужих определений.

---

## 7. Итоги Phase 1 (фундамент ядра и формат сохранений v58)

Реализованы все пять опорных блоков ядра в слое `rpg` (`common/modkit/*` в [`scripts/engine_layers.py`](../../../scripts/engine_layers.py)):

1. **Стабильные 64-битные идентификаторы и O(1)-индексы:**
   - [`OpenGothic/common/modkit/entityid.h`](../../../OpenGothic/common/modkit/entityid.h) / [`entityid.cpp`](../../../OpenGothic/common/modkit/entityid.cpp): `EntityId`, `ItemUid`, `IdGenerator` (монотонный генератор сессии, `SaveMagic="MID1"`, сохраняется в `game/modkit-ids`).
   - `Npc`, `Interactive` и `Item` несут `EntityId`; `WorldObjects` и `World` поддерживают `O(1)`-поиск `findNpcByEntityId` / `findInteractiveByEntityId` / `findItemByEntityId` по всем путям добавления, изъятия, переноса и загрузки, с персистенцией в `worlds/<w>/entity-ids` (`"EID1"`).
   - Доступ из `World` (слой `rpg`) к `GameSession` (слой `gothic`) проведён через `GameHost` (`sessionModIds`, `sessionContentRegistry`) без нарушения границ слоёв.
2. **Свойства экземпляров предметов и разделение стеков:**
   - [`OpenGothic/common/modkit/itemprops.h`](../../../OpenGothic/common/modkit/itemprops.h) / [`itemprops.cpp`](../../../OpenGothic/common/modkit/itemprops.cpp): опциональный `ItemInstanceProps` (`quality`, `durability`, `maxDurability`, `temperature`, `unique`, отсортированный `custom`-словарь скаляров), канонический FNV-1a `stackKey` с нормализацией `-0.0`, `canStack`, `tooltipRows()` и бинарная сериализация в `SaveArchive`. У ванильных предметов `unique_ptr<ItemInstanceProps>` остаётся `nullptr` (нулевой оверхед в RAM).
   - `Inventory`, `Npc` и `InventoryMenu` переведены на `*ByUid`-операции (`findByUid`, `transferByUid`, `useByUid`, `unequipByUid`, `delItemByUid`, `dropItemByUid`, `sellItemByUid`, `buyItemByUid`, `moveItemByUid`, `addItemByUid`) с сохранением и клонированием свойств при полном/частичном переносе и выбросе в мир; исправлены возврат живого указателя в `Inventory::addItem`, удаление по указателю в `Inventory::delItem` и суммирование `Inventory::itemCount` по всем стекам архетипа; `InventoryMenu::drawInfo` показывает строки `tooltipRows()`.
3. **Двухпроходный `ContentRegistry`:**
   - [`OpenGothic/common/modkit/contentregistry.h`](../../../OpenGothic/common/modkit/contentregistry.h) / [`contentregistry.cpp`](../../../OpenGothic/common/modkit/contentregistry.cpp): валидация namespace, детерминированная топологическая сортировка `resolveLoadOrder` (`base_gothic` → `dependencies` → `loadAfter` → лексикографический tie-break, проверка конфликтов и циклов), Pass 1 (`data/*.json` с `ModItemIdBase = 0x10000000`), Pass 2 (`patches/*.json` с provenance-предупреждениями о конфликтах), `freeze()` с кросс-проверкой рецептов, `recipesForStation` (case-insensitive), `mods/manifest.json` и `buildSaveRemap` для устойчивости сейвов к смене порядка модов и удалению модов.
4. **Сейв v58 с обратной совместимостью чтения v57:**
   - `SaveArchive::Current = 58`, `SaveArchive::MinVersion = 57`; `SaveGameHeader::isCompatible()` и лаунчер (`launcher/core/src/gothic_launcher/commands.py`) принимают `57..58` и отклоняют `≤56` / `≥59`.
   - `GameSession::save` пишет `game/modkit-ids` и `mods/manifest.json`; `Item` пишет `itemUid` и опциональный `ItemInstanceProps`; на сейвах v57 новые записи пропускаются, а `EntityId`/`ItemUid` выдаются монотонно.
5. **Проверки и контракты:**
   - `gothic-modkit-phase1-contract` (Mac AppleClang 21 + Ryzen Linux GCC 15.2): все 5 автономных групп (`IdGenerator`, `ItemInstanceProps`, `ContentRegistry load order & validation`, `Data Stage & Save Remap`, `SaveGameHeader v57/v58`) — **PASS**.
   - `gothic-modkit-phase1-contract --world` на Ryzen (`NEWWORLD.ZEN`, база v3 `fab0e9d2b263`): два клинка с разными свойствами не сливаются, идентичные сливаются, частичный `transferByUid` клонирует свойства с новым `ItemUid`, `O(1)`-индексы `EntityId` и все `ItemUid`/`ItemInstanceProps` переживают полный v58 save/reload — **PASS**.
   - `gothic-native-story-contract` (ветка Беннета + отказ v56 + v58 reload) и `--npc-inventory` на Ryzen — **PASS**.
   - `engine_layers.py check --base origin/main` (0 новых нарушений), `engine_link_census.py --check-native-v3` (чисто), `launcher/core` pytest (131 passed, 7 Windows-only skipped).

### Журнал Phase 1

- #1871: при зажигании факела после эффекта проверяем исходного владельца в мире и ищем факел в его инвентаре по UID. Обычное использование по-прежнему расходует один экземпляр. Сейвы и остальные способы использования предметов не меняются.

---

## 8. Итоги Phase 2 (рантайм Luau `ModHost`, `CraftingMenu`, SDK v1 и вертикальный срез 3 модов)

Реализованы все пять критериев приёмки v0.1 без единой правки C++ со стороны авторов модов:

1. **Изолированный рантайм Luau (`common/modkit/` в слое `rpg`, линковка `Luau.VM` + `Luau.Compiler` только в `OpenGothic`, не в `engine-platform`):**
   - [`modhost.h`](../../../OpenGothic/common/modkit/modhost.h) / [`modhost.cpp`](../../../OpenGothic/common/modkit/modhost.cpp): по одному изолированному `lua_State` на мод (`luaL_sandbox` + `luaL_sandboxthread`, удалены `require`/`loadstring`/I/O/OS), `boundedAlloc` (лимит 8 МиБ на мод), внешний поток `Watchdog` (`QOS_CLASS_USER_INTERACTIVE` на macOS, `cb.interrupt == nullptr` на горячем пути, отсечение бесконечных циклов по CPU-бюджету 2 мс), таймеры `timers.after`, шина событий с ограничением глубины и изоляцией сбоев, хуки `trade.quote`, `item.use`, `recipe.can_craft`, `recipe.compute_props`, горячая перезагрузка `reloadScripts()` с сохранением `ModState` и `once`-ключей.
   - [`modtransaction.h`](../../../OpenGothic/common/modkit/modtransaction.h) / [`modtransaction.cpp`](../../../OpenGothic/common/modkit/modtransaction.cpp): двухфазный атомарный `TxPlan` (`world.transaction(fn)`): `consume_item`, `give_item`, `set_item_props`, `modify_gold`, `add_xp`, `modify_attr`, `set_state`, `once`, `emit_event`, `toast`. При ошибке или таймауте план полностью отбрасывается.
   - [`modstate.h`](../../../OpenGothic/common/modkit/modstate.h) / [`modstate.cpp`](../../../OpenGothic/common/modkit/modstate.cpp): персистентное состояние модов `mods/state/<mod>.json` + `mods/once.json` в сейвах v58 и автоматический запуск `scripts/migrations.luau` (`migrate(from, to, state)`) при повышении `state_schema`.
   - [`worldadapter.h`](../../../OpenGothic/common/modkit/worldadapter.h) / [`worldadapter.cpp`](../../../OpenGothic/common/modkit/worldadapter.cpp): `RealWorldAdapter` для живого `World` и `HeadlessWorldAdapter` для автономных прогонов и тестов.
2. **Интеграция в движок, нативный `CraftingMenu` и консоль Marvin:**
   - Загрузка модов через `--mods <dir>` / `OPENGOTHIC_MODS` в `GameSession::initMods()` (регистрация базовых предметов `gothic:<symbol>` в `ContentRegistry`, загрузка и `load()` с `savedItemRemap` до загрузки мира).
   - Поддержка предметов модов (`runtimeId >= 0x10000000`) в `GameScript` (`createItem`, `loadItem`, `findSymbolIndex`, `storyItemName`, `createItemForQuery`), хуки `trade.quote` (`Npc::sellItemByUid`/`buyItemByUid` и тултип цены в `InventoryMenu::drawInfo`), `item.use` (`Inventory::useItem`) и открытие крафта на MOBSI-станциях (`Interactive::invokeStateFunc` → `GameHost::openCraftingMenu`).
   - Отдельный нативный виджет [`OpenGothic/common/ui/craftingmenu.*`](../../../OpenGothic/common/ui/craftingmenu.h) в `MainWindow` (выбор пользователя): список рецептов станции, ингредиенты `have/need` с порогами качества/температуры, статус `canCraftRecipe` и обратная связь.
   - Команды Marvin: `mod list`, `mod reload`, `mod disable <id>`, `mod enable <id>`, `mod craft <recipe_id>`.
3. **Публичный SDK v1 и инструменты:**
   - Единый источник правды [`sdkschema.h`](../../../OpenGothic/common/modkit/sdkschema.h) → экспорт через `gothic-mod-runner --export-sdk sdk/v1` в [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) и [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md) (паритет проверяется в контракте).
   - Headless-утилита [`OpenGothic/tools/mod_runner.cpp`](../../../OpenGothic/tools/mod_runner.cpp) (`--export-sdk`, `--validate`, `--run-vertical-slice`) и CLI [`scripts/gothic_mod.py`](../../../scripts/gothic_mod.py) (`new`, `validate`, `test`, `sdk-export`, `pack`) с тестами [`scripts/tests/test_gothic_mod.py`](../../../scripts/tests/test_gothic_mod.py).
4. **Вертикальный срез 3 модов ([`mods/examples/`](../../../mods/examples/)):**
   - `ember_smithing` (`state_schema: 2`, предметы + рецепт на `BSANVIL` + Pass 2 патч цены `420→500`, `recipe.compute_props`, `tx:once` +250 XP, событие `ember_smithing:blade_forged`, `item.use` охлаждение, миграция `v1→v2`).
   - `guild_renown` (слушает `ember_smithing:blade_forged`, копит репутацию в `ModState`, применяет скидку в `trade.quote`).
   - `faulty_listener` (в том же событии меняет золото в транзакции и уходит в `while true do end` → watchdog отсекает его по CPU-бюджету, откатывает транзакцию, изолирует сбой).
5. **Проверки на Mac (AppleClang 21) и Ryzen (Linux GCC 15.2 + LTO):**
   - `gothic-mod-runner --validate mods/examples` (3 мода, `379–524 КиБ` RAM на изолированный `lua_State`) и `--run-vertical-slice mods/examples` — **PASS** на Mac и Ryzen.
   - `gothic-modkit-phase2-contract` (паритет SDK v1, вертикальный срез 3 модов, миграция `v1→v2`, hot reload с заменой формулы при сохранении `ModState`/`once`, изоляция OOM + таймеры) — **PASS** на Mac и Ryzen.
   - `gothic-modkit-phase2-contract --world` в живом `NEWWORLD.ZEN` (база v3 `fab0e9d2b263` на Ryzen): 3 мода из `--mods`, крафт на реальной наковальне `BSANVIL`, свойства `quality=0.75`/`temperature=720`, `item.use` `720→670`, скидка `guild_renown` в `Npc::buyItemByUid` (`500→400` золота), откат `faulty_listener`, полный v58 save/reload — **PASS** (`gothic-modkit-phase1-contract --world` также **PASS**).
   - `engine_layers.py` (0 новых нарушений), `engine_link_census.py --check-native-v3` (чисто на Mac и Linux), `scripts/debt.py check --base origin/main` (чисто), `python3 scripts/check.py run` (40 passed).

---

## 9. Итоги Phase 3 (квесты, нативные мод-диалоги при `GOTHIC_AI=0`, репутация, распорядки и проекция v66 в ИИ-сервер)

Реализован сюжетный слой модкита и двусторонняя проекция на ИИ-сервер (протокол **v66**):

1. **Декларативные квесты, диалоги, фракции `base_gothic` и персистенция в v58 (`common/modkit/` в слое `rpg`):**
   - [`modnarrative.h`](../../../OpenGothic/common/modkit/modnarrative.h) — типы `QuestDef`, `QuestRuntimeState`, `DialogDef`, `DialogLineDef`, `FactionDef`, `ModFact`, `ModDialogChoice`.
   - [`contentregistry.h`](../../../OpenGothic/common/modkit/contentregistry.h) / [`contentregistry.cpp`](../../../OpenGothic/common/modkit/contentregistry.cpp): старт переноса стока в `base_gothic` (`registerStockBase()` — 8 базовых фракций `gothic:*`), разбор `quests`, `dialogs`, `factions` в Data Stage Pass 1 и валидация `requires_quest` в `freeze()`.
   - [`modstate.h`](../../../OpenGothic/common/modkit/modstate.h) / [`modstate.cpp`](../../../OpenGothic/common/modkit/modstate.cpp): персистентное хранение `mods/quests.json`, `mods/reputation.json`, `mods/facts.json` в сейвах v58 (обратная совместимость при отсутствии записей сохранена).
   - [`modtransaction.h`](../../../OpenGothic/common/modkit/modtransaction.h) / [`modtransaction.cpp`](../../../OpenGothic/common/modkit/modtransaction.cpp), [`modhost.h`](../../../OpenGothic/common/modkit/modhost.h) / [`modhost.cpp`](../../../OpenGothic/common/modkit/modhost.cpp), [`sdkschema.h`](../../../OpenGothic/common/modkit/sdkschema.h): транзакционные `tx:quest_start`, `tx:quest_entry`, `tx:quest_status`, `tx:modify_reputation`, `tx:set_routine`, `tx:emit_fact`; запросы `query.quest_status`, `query.reputation`, `query.has_fact`, `query.npc_by_symbol`, `query.npc_symbol`; хук `dialog.can_show` и событие `modkit:dialog_chosen`. SDK v1 переэкспортирован в [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) и [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md).
2. **Нативная работа без ИИ-сервера (`GOTHIC_AI=0`):**
   - [`gamescript.cpp`](../../../OpenGothic/common/game/gamescript.cpp): `GameScript::dialogChoices` и `GameScript::exec` подключают мод-диалоги (`external="modkit:<id>"`) напрямую через `ModHost`; `GameScript::syncModQuest` синхронизирует квесты модов с нативным `QuestLog` (`MENU_LOG`). `GameHost`/`GothicHost` пробрасывают `syncModQuest`, `setModNpcRoutine`, `emitModFact`, `emitModCatalogChanged` без нарушения границ слоёв.
3. **Проекция в ИИ-мост и Python-сервер (протокол v66):**
   - [`OpenGothic/ai_bridge/modbridge.*`](../../../OpenGothic/ai_bridge/modbridge.h) и [`aibridge.cpp`](../../../OpenGothic/ai_bridge/aibridge.cpp): сообщения `mod_catalog` (при `world_loaded`, подключении, `mod reload`, смене квеста/репутации) и `mod_fact` (при `tx:emit_fact`); [`npccontroller.cpp`](../../../OpenGothic/ai_bridge/npccontroller.cpp) добавляет `player.mod_items` и поля `canonical_id`/`uid`/`props`/`ai_tags` в `snapshot`.
   - [`server/src/gothic_ai/modkit.py`](../../../server/src/gothic_ai/modkit.py): `ModDesk` (`TurnExtension`, выключатель `--no-mods` в `cli.py`, подключение в `session.py`) с ветвлением фактов/квестов/репутации по сейвам (`Session`/`Saved`), фильтрацией фактов по `scope` (`global`/`faction`/`npc`), блоком `situation(npc)` и ответами `recall(npc, query)`.
4. **Квест-кампания `forge_trial` (0 правок C++):**
   - [`mods/examples/forge_trial/`](../../../mods/examples/forge_trial/mod.json): квест `forge_trial:trial_of_embers` у Гарада (`VLK_412_HARAD`), два нативных диалога с хуком `dialog.can_show`, реакция на `ember_smithing:blade_forged`, награды XP/золота/репутации `gothic:blacksmiths` + `gothic:citizens` и структурированные факты для ИИ-NPC.
5. **Проверки:**
   - Mac (`AppleClang 21`, `-Wall -Wconversion -Werror`) и Ryzen (`Linux GCC 15.2 + LTO`, `Ryzen: protocol 66 (engine = server)`): сборка `Gothic2Notr`, `AiBridge`, `gothic-mod-runner`, `gothic-modkit-phase1/2/3-contract`, `engine-layer-guard`, `engine-platform-link`, `engine_layers.py` (0 новых нарушений), `engine_link_census.py` (чисто), `debt.py check` (чисто).
   - `gothic-mod-runner --validate mods/examples` (4 мода, `379–588 КиБ` RAM/мод) и `--run-vertical-slice` — **PASS**.
   - Живой `NEWWORLD.ZEN` (`gothic-modkit-phase2-contract --world` и `GOTHIC_AI=0 gothic-modkit-phase3-contract --world`): нативные мод-диалоги на Гараде, синхронизация с `QuestLog`, крафт `BSANVIL`, валидный `ModBridge` v66 JSON, полный v58 save/reload — **PASS**.
   - Python-сервер: `ruff check` (All checks passed), `test_modkit.py` + `test_protocol.py` (106 passed на Mac и Ryzen), `test_cli.py` + `test_dialogue.py` (404 passed, 1 skipped), `scripts/tests` (40 passed).
   - E2E (`SCENARIO=m0 OPENGOTHIC_MODS=mods/examples scripts/e2e.sh` на Mac): `7 steps, 0 failed`, живой `AiBridge` v66 доставил `mod_catalog: 4 mod(s), 2 item(s), 1 recipe(s), 1 quest(s), 0 fact(s)` в `ModDesk`.

---

## 10. Итоги Phase 4 (синхронные хуки боя/заклинаний `≤0,25 мс`, лут, тултипы, декларативные UI-панели и боевой стенд)

Реализован боевой, магический, лутовый и расширенный UI-слой модкита без регрессии кадра на боевом стенде:

1. **Синхронные read-only хуки (`≤0,25 мс`) и быстрый путь нулевого оверхеда (`common/modkit/` в слое `rpg`):**
   - [`modcombat.h`](../../../OpenGothic/common/modkit/modcombat.h), [`modhost_internal.h`](../../../OpenGothic/common/modkit/modhost_internal.h), [`modhost_phase4.cpp`](../../../OpenGothic/common/modkit/modhost_phase4.cpp): кэшированные битовые флаги `fastFlags` (`hasDamageHook`, `hasSpellCastHook`, `hasLootRollHook`, `hasTooltipHook`, `hasCombatHitListener`, `hasSpellCastListener`) обеспечивают стоимость 1 битовой проверки при отсутствии подписчиков.
   - Жёсткий `ReadOnlyGuard` запрещает `world.transaction` и `state.set` внутри синхронных хуков (`damage.calculate`, `spell.cast`, `loot.roll`, `item.tooltip`), а `WatchdogGuard` использует строгий бюджет `syncHookBudgetUs = 250` (`0,25 мс`).
   - В [`npc_damage.cpp`](../../../OpenGothic/common/world/objects/npc_damage.cpp) подключены `damage.calculate` и пост-событие `modkit:combat_hit`; в [`npc_ranged.cpp`](../../../OpenGothic/common/world/objects/npc_ranged.cpp) — `spell.cast` (масштабирование урона и отмена каста) и `modkit:spell_cast`; в [`npc.cpp`](../../../OpenGothic/common/world/objects/npc.cpp) (`Npc::onNoHealth`) — `loot.roll` со спавном предметов с `ItemInstanceProps`; в [`inventorymenu.cpp`](../../../OpenGothic/common/ui/inventorymenu.cpp) — динамические строки `item.tooltip`.
   - Добавлены `query.item_id(entity, uid)`, `query.active_weapon(entity)`, `tx:show_panel(spec)` и `tx:close_panel()`; переэкспортирован SDK v1 ([`gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau), [`api-v1.md`](../../../sdk/v1/api-v1.md)).
2. **Декларативные нативные UI-панели (`OpenGothic/common/ui/modpanelmenu.*` в слое `gothic`):**
   - [`modpanelmenu.h`](../../../OpenGothic/common/ui/modpanelmenu.h) / [`modpanelmenu.cpp`](../../../OpenGothic/common/ui/modpanelmenu.cpp), подключены в `MainWindow` и `GameHost`/`Gothic` (`onShowModPanel`/`onCloseModPanel`, `DLG_CHOICE.TGA`, строки с тонами `normal`/`accent`/`muted`/`good`/`warn`, интерактивные кнопки `modkit:panel_action`, закрытие при `mod reload`, консольная команда Marvin `mod panel <id>`).
3. **Пятый пример-мод `ember_combat` (0 правок C++):**
   - [`mods/examples/ember_combat/`](../../../mods/examples/ember_combat/mod.json): `damage.calculate` добавляет огненный урон раскалённому `Ember Blade`, `modkit:combat_hit` остужает клинок (`-20°`) и изнашивает прочность (`-1`), `spell.cast` усиливает заклинания при репутации кузнецов / с `Ember Blade` (и отменяет тестовый `spell_id=999`), `loot.roll` добавляет трофейную сталь (`quality=0.85`), `item.tooltip` показывает живой бонус урона, а панель `ember_combat:smith_codex` выводит телеметрию и позволяет раскалить клинок кнопкой.
4. **Проверки и замеры на боевом стенде (Mac и Ryzen):**
   - `gothic-mod-runner --validate mods/examples` (5 модов, `381–588 КиБ` RAM/мод) и `--run-vertical-slice` — **PASS**.
   - `gothic-modkit-phase4-contract` (Mac, автономно и `--world` в живом `NEWWORLD.ZEN` при `GOTHIC_AI=0`): `damage.calculate`, `modkit:combat_hit`, `spell.cast` (скейл + отмена), `loot.roll`, `item.tooltip`, `ModPanelMenu`-сигналы, запрет мутаций в read-only хуке, отсечение бесконечного цикла за `330–358 мкс` и **среднее время синхронного хука `0,93–1,03 мкс/вызов`** (в **~250× быстрее бюджета `250 мкс`**, что окончательно подтверждает отказ от `Luau.CodeGen`) — **PASS**. Регрессия `phase1`, `phase2 --world`, `phase3 --world` — **ALL PASS**.
   - **Боевой стенд Ryzen (`melee-physics.bench`, `OPENGOTHIC_MELEE_BENCH=fixture`, `WORLD=NEWWORLD.ZEN`, 10 пар бойцов, offscreen RTX 3080, `appcadence.csv`):**

| Вариант | Кадров (`complete`) | FPS | P50, мс | P95, мс | P99, мс | Mean, мс |
|---|---:|---:|---:|---:|---:|---:|
| Контроль (0 модов) | 4908 (`true`) | 163,60 | 5,677 | **10,985** | 12,905 | 6,112 |
| 5 активных модов (`mods/examples` + `ember_combat`) | 4876 (`true`) | 162,56 | 5,771 | **10,520** | 12,241 | 6,152 |

   Регрессии P95 нет (`-0,465 мс`, mean `+0,040 мс` в пределах шума прогона).
   - `engine_layers.py` (0 новых нарушений), `engine_link_census.py --check-native-v3` (чисто), `scripts/debt.py check --base origin/main` (чисто), `python3 scripts/check.py run` (34 passed).
5. **Исправления по итогам живой визуальной обкатки (Mac):**
   - Исправлен несуществующий меш `ember_smithing:ember_blade` (`ItMw_030_1h_Sword_01.3DS` → `ItMw_045_1h_Sword_Smith_02.3DS`, из-за которого клинок был невидим в инвентаре и руке); добавлены штатные значения по умолчанию для мод-оружия/брони в `ContentRegistry` (`range=90/110`, `material=MAT_METAL`) и строки `Damage`/`Value` в `freeze()` (после Pass 2 патчей `base_value`).
   - `ember_smithing` `item.use`: клик по горячему `Ember Blade` в `InventoryMenu` теперь даёт вспышку (`720→670°`) и возвращает `false`, чтобы меч сразу надевался; `ember_coal` возвращает `true`, расходуя уголь на разогрев активного клинка до `720°`.
   - `GameScript::findItemInstance` теперь ищет и мод-предметы (`mod:item`), включая Marvin `insert`/`give` и стенды.
   - `ModPanelMenu`: автовыбор первой доступной кнопки при открытии/обновлении, поддержка наведения и клика мышью (`mouseMoveEvent`/`mouseDownEvent`), затемнённая подложка под `DLG_CHOICE.TGA`.

---

## 11. Итоги Phase 5A (стек визуальных ассетов `mods/<id>/content/`, `OPENGOTHIC_MODS_DISABLED` и CLI `gothic-mod`)

1. **Стек визуальных ассетов поверх `OPENGOTHIC_CONTENT` (слой `platform` без зависимости от `rpg`):**
   - [`OpenGothic/common/modkit/modcontent.*`](../../../OpenGothic/common/modkit/modcontent.h): разбор `OPENGOTHIC_MODS_DISABLED`, единый `activeModsRoot`, `discoverMods` и `resolveModContentDirs` (топологический порядок `<mod>/content/`, поздние моды перекрывают ранние и `OPENGOTHIC_CONTENT`).
   - [`OpenGothic/common/resources.h`](../../../OpenGothic/common/resources.h), [`resources_base.cpp`](../../../OpenGothic/common/resources_base.cpp), [`resources_textures.cpp`](../../../OpenGothic/common/resources_textures.cpp): `Resources::setExtraContentDirs` / `contentDirs` / `worldOverrideDirs` монтируются из `Gothic` до `Resources::loadBase` и объединяют `meshes/meshes.json`, `materials/materials.json`, `textures/`, `characters/characters.json`, `models/models.json`, `models/render-rigs.json` и хэш `wayHeightInputs`.
   - [`OpenGothic/common/game/definitions/particlecontent.*`](../../../OpenGothic/common/game/definitions/particlecontent.h) и [`worldbase.cpp`](../../../OpenGothic/common/worldbase.cpp): многоуровневая загрузка `particles.d/*.json` с кросс-модовым наследованием и перекрытием, последовательное наложение `worlds/<WORLD>/vobs.d/*.json` и обратный поиск `vobtrees.d/*.json`.
2. **CLI-инструментарий (`scripts/gothic_mod.py`):**
   - `inspect-save <save.sav> [--json]` — разбор версии заголовка и всех секций `mods/*` сейва v58;
   - `check <mods_dir> [--strict-luau]` — проверка манифестов, пространств имён `items`/`recipes`/`quests`/`dialogs`/`factions`, валидация JSON и запрещённых форматов в `content/`, `gothic-mod-runner --validate` и опциональный `luau-analyze`;
   - детерминированная сборка `.gmod`/`.zip` в `pack` с SHA-256 и отклонением оригинальных ассетов Gothic и `.blend`.
3. **Проверки:** `gothic-modkit-phase5-contract`, `gothic-vob-layer-test`, `gothic-mod-runner`, `scripts/tests/test_gothic_mod.py`, `engine_layers.py`, `engine_link_census.py`, `debt.py` и `scripts/island.sh` на Ryzen (обязательно для правок слоя `platform`).

---

## 12. Итоги Phase 5B (менеджер модов в лаунчере)

1. **Ядро лаунчера (`launcher/core`):**
   - [`launcher/core/src/gothic_launcher/mods.py`](../../../launcher/core/src/gothic_launcher/mods.py): сканирование `*/mod.json` в каталоге модов (по умолчанию `~/.local/share/gothic-ai/mods`), топологическая сортировка по `dependencies`/`load_after` с проверкой конфликтов, циклов и отключённых зависимостей (зеркало C++ `ContentRegistry::resolveLoadOrder`), атомарная установка `.gmod`/`.zip` с проверкой path traversal, симлинков, JSON и запрещённых форматов (`FORBIDDEN_PACK_EXTS`), безопасное удаление модов.
   - [`settings.py`](../../../launcher/core/src/gothic_launcher/settings.py), [`commands.py`](../../../launcher/core/src/gothic_launcher/commands.py), [`control.py`](../../../launcher/core/src/gothic_launcher/control.py), [`cli.py`](../../../launcher/core/src/gothic_launcher/cli.py): секция `[mods]` (`enabled`, `dir`, `disabled`), проброс `OPENGOTHIC_MODS` / `OPENGOTHIC_MODS_DISABLED` игре и `--no-mods` серверу, JSON-RPC методы `mods.list` / `mods.toggle` / `mods.install` / `mods.remove`, CLI-подкоманда `gothic-launcher mods list|enable|disable|install|remove`.
2. **Окно лаунчера (`launcher/app`, Tauri / Svelte 5):**
   - [`launcher/app/src/components/ModsPanel.svelte`](../../../launcher/app/src/components/ModsPanel.svelte), [`Settings.svelte`](../../../launcher/app/src/screens/Settings.svelte), [`core.ts`](../../../launcher/app/src/lib/core.ts), [`launcher.svelte.ts`](../../../launcher/app/src/lib/launcher.svelte.ts), [`mock.ts`](../../../launcher/app/src/lib/mock.ts), [`schema.mock.json`](../../../launcher/app/src/lib/schema.mock.json): вкладка «Моды» в настройках с общим выключателем, выбором папки модов, установкой `.gmod`/`.zip` через системный диалог, списком модов в порядке загрузки с бейджами `#N` / `content` / ошибками зависимостей и подтверждением удаления.
3. **Проверки:** `launcher/core/tests/test_mods.py` + весь пакет `launcher/core/tests` (`173 passed`), `svelte-check` (0 errors, 0 warnings), `vite build`, `ruff`, `scripts/check.py run`, `scripts/debt.py check`.
4. **Исправления по итогам сквозной живой обкатки Phase 5A + 5B (Mac, `.gmod` → `gothic-launcher` → живой `Gothic2Notr` + `gothic-ai`):**
   - `ModHostConfig::initBudgetUs = 50 ms` в [`modhost.h`](../../../OpenGothic/common/modkit/modhost.h) / [`modhost.cpp`](../../../OpenGothic/common/modkit/modhost.cpp): одноразовая инициализация `scripts/main.luau`, `reloadScripts` и миграции `scripts/migrations.luau` больше не срываются ложным `CPU budget exceeded` при кратковременном вытеснении потока на старте игры (покадровые хуки остаются на `2,0 мс` / `≤0,25 мс`).
   - [`particlecontent.cpp`](../../../OpenGothic/common/game/definitions/particlecontent.cpp): при переопределении PFX из более позднего корня (`OPENGOTHIC_CONTENT` → мод) очищаются устаревшие метаданные `flipbooks`/`motions`/`with`/`land`/`nodes` предыдущего слоя.
   - [`mods.py`](../../../launcher/core/src/gothic_launcher/mods.py): приведены к полному паритету с C++ `ContentRegistry` разбор `sdk_api` (`^1.0` / `1.0.0`), `dependencies` в виде словаря и приоритет `base_gothic`.
   - [`mods/examples/ember_smithing/content/particles.d/01-ember-smithing.json`](../../../mods/examples/ember_smithing/content/particles.d/01-ember-smithing.json) и `mods/examples/*/mod.json`: добавлен живой визуальный слой искр наковальни (`ANVIL_SPARKS` + `EMBER_ANVIL_CINDERS`) поверх `~/.local/share/gothic-ai/content/particles.d/zz-smithy.json` и метаданные `title`/`description` для окна лаунчера. Живой прогон: 5 `.gmod` установлены через RPC лаунчера, `faulty_listener` отключён, `Gothic2Notr` смонтировал `1 mod content layer`, загрузил `4 mod(s)` с 0 ошибками `particles: skipped`, а `gothic-ai` получил `mod_catalog: 4 mod(s), 2 item(s), 1 recipe(s), 1 quest(s), 0 fact(s)`.
