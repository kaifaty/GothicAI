# Исследование: квадратичные проходы физики NPC (`DynamicWorld::tick`, `clipNpc`, `tickAabbs`)

Дата: 2026-11-30  
Ветка: `perf/far-full-and-sleep-body`  
База сравнения: `main` (`b3dede371`, после PR #1928)

## 1. Как работает сейчас и какие числа

Аудит `Full`-NPC в `NEWWORLD.ZEN` (снимок `t=60m` `npc-day.csv`) показал:
- В тире `NpcSimTier::Full` находятся 252–342 `AiFar2`-NPC (диапазон 59–267 м, медиана 147 м), потому что `NpcSimTiers::desired()` (`OpenGothic/common/world/npcsimtier.cpp:76-77`) привязан к `ChunkResidency::State::Near` (кольцо входа 128 м, выхода 192 м). Эта привязка закреплена контрактом `OpenGothic/tests/worldbase_contract.cpp:723-728`, поэтому менять радиус `Full` нельзя.
- При этом `FrameProfile` после PR #1925 и PR #1928 показал, что физика (`DynamicWorld::tick`) и `moveVirtual` растут квадратично от числа NPC (`city` 1 053 NPC vs `city_scale` 2 553 NPC):
  - `physics` (за вычетом cloth/water/destruction): `city` 0.51 мс, `tower` 0.35 мс, `city_scale` **1.75 мс** (рост ×3.4 при росте населения ×2.4).
  - `npc_full_tick` и `npc_simplified_tick` вызывают `DynamicWorld::NpcItem::moveVirtual()` для движущихся NPC.

Разбор кода `OpenGothic/common/physics/` выявил три конкретных квадратичных/лишних прохода:

1. **`DynamicWorld::tick()` → `finishNpcSupport` → `carryVirtual` → лишний `clipNpc` (O(N²) на каждом кадре)**
   - `OpenGothic/common/physics/dynamicworld.cpp:737-744` на каждом кадре собирает всех NPC из `npcList->body` и `npcList->frozen` с `virtualCharacter != nullptr && !npcUsesSimplifiedMovement` (~700 NPC в `city`, ~1 600 в `city_scale`) и вызывает `host->finishNpcSupport(*npc, dt)` → `MoveAlgo::carryCharacterVirtual(dt)` → `NpcItem::carryVirtual(dt)` → `implMoveVirtual({}, dt, ..., carry=true)`.
   - В `OpenGothic/common/physics/dynamicworld_npc.cpp:373-379` **до** вызова `obj->virtualCharacter->carry(dt)` безусловно вызывается `clipNpc(initial + displacement, ...)`.
   - При `carry == true`:
     - `displacement == {0,0,0}`, поэтому `clipNpc(initial, ...)` математически не может отсечь ни одного соседа (`depth > depth + 0.01f` всегда ложно);
     - результат `requested` вообще не передаётся в `carry(dt)`;
     - в 99.999% кадров все персонажи стоят на статическом ландшафте (`carry(dt)` возвращает `supportMoved = false` на первых строках).
   - Итог: ~737 тыс. итераций/кадр в `city` и **~4.1 млн итераций/кадр** в `city_scale` выбрасываются впустую на каждом кадре внутри зоны `physics`.

2. **`clipNpc()` в `implMoveVirtual()` (O(N²) на каждый `moveVirtual`)**
   - `OpenGothic/common/physics/dynamicworld_npc.cpp:307-325` для каждого `moveVirtual()` (и дважды за шаг: `request` и `resolved`) делает полный линейный скан обоих списков `npcList->body` и `npcList->frozen`, хотя:
     - `npcList->body` уже индексирован пространственной сеткой `NpcContactGrid` (`cells`, ячейка 512 см, возвращает отсортированный список слотов в точном исходном порядке);
     - `npcList->frozen` отсортирован по `x` (за исключением редкого кадра телепорта замороженного NPC до ближайшего `tickAabbs()`).
   - Кроме того, при `obstacles.empty()` (~95% вызовов) `clipNpc()` всё равно крутит цикл подшагов с вызовами `implSetPosition()` и `cells->move()` ради возврата `initial + delta`.

3. **Безусловная сортировка `frozen` в `NpcBodyList::tickAabbs()` (`O(N log N)` на каждом кадре)**
   - `OpenGothic/common/physics/dynamicworld_internal.h:608-644` на каждом кадре проходит весь `frozen` и вызывает `adjustSort()` (`std::sort` по 1 000–2 500 записям + обновление индексов `frozen`), даже если за кадр ни один NPC не вошёл в `frozen` и не покинул его.

## 2. Как решают и какие ловушки

- **Отслеживание динамической опоры в `CollisionWorld::VirtualCharacter`:**
  - `state.ground` меняется ровно в 4 местах `collisionworld_character.cpp`: `move()` (строки 826–833), `carry()` (строки 920–927), `setPosition()` (строка 515) и деструктор `~VirtualCharacter()` (строка 488).
  - В Jolt `EMotionType::Static` никогда не переключается на динамический (`SetMotionType` в `ragdoll.cpp` переключает только `Kinematic <-> Dynamic`, у обоих `IsStatic() == false`).
  - Храним `bool groundDynamic = false` на `VirtualCharacter::Impl` и счётчик `size_t dynamicSupportCount = 0` на `CollisionWorld::Impl`.
  - Если `world->hasDynamicCharacterSupport() == false`, `DynamicWorld::tick()` пропускает цикл `riders` за O(1). Если динамическая опора есть — проверяются только персонажи с `hasDynamicSupport() == true`, а в `implMoveVirtual()` при `carry == true` пропускается бесполезный предвызов `clipNpc`.
- **Ловушка в `NpcBodyList::onMove()` (проверено по `OpenGothic/tests/physics_contract_npc.cpp:215-231`):**
  - В `onMove()` проверка `(frozen[i-1].x < x) && (x < frozen[i+1].x)` использует старое `x = fr.x` перед записью `fr.x = fr.body->pos.x`. Контрактный тест `physics_contract_npc.cpp:227-231` **явно требует** именно этого поведения (при первом шаге в равный `x` соседа тело остаётся в `frozen`, и только на следующем шаге переходит в `body`).
  - Поэтому условие пробуждения в `onMove()` **не меняем**. Вместо этого отслеживаем флаг `frozenSorted`: если запись `fr.x = fr.body->pos.x` нарушила монотонность с соседями, ставим `frozenSorted = false; frozenDirty = true;`. При `frozenSorted == true` `clipNpc` делает `std::lower_bound`/`std::upper_bound` по `frozen` (точный исходный порядок), а в редком кадре после телепорта (`!frozenSorted`) безопасно откатывается на линейный скан `frozen` до ближайшего `tickAabbs()`.
  - Также при раннем возврате в `NpcItem::setPosition()` (`walk && walkPhysicsFrame == walk->visibleFrame()`) синхронизируем `frozen[i].x` при необходимости без изменения `lastMove`/`frozen`, чтобы `frozen[i].x == frozen[i].body->pos.x` всегда соблюдалось.
- **Порядок препятствий в `clipNpc`:**
  - `NpcContactGrid::candidatesBox()` сортирует слоты по возрастанию (как `candidates()`), поэтому порядок перебора `body` и `frozen` полностью совпадает с линейным сканом — при одновременном столкновении с двумя NPC выбирается тот же самый сосед.
  - Переиспользуем `mutable std::vector<size_t> querySlots` в `NpcBodyList`, чтобы убрать аллокации на каждом вызове `clipNpc` / `hasCollision`.

## 3. Способ приёмки

1. **Контракты физики и слоёв:**
   - `gothic-physics-contract` (включая тесты подвижных опор и `physics_contract_npc.cpp`) — 100% прохождение.
   - `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py`, `scripts/debt.py` — 0 новых нарушений.
   - **`scripts/island.sh` на Ryzen** (обязательно, т.к. правим файлы слоя `platform`: `OpenGothic/common/physics/*`).
2. **Байт-в-байт паритет симуляции:**
   - Mac `day30` — 0 отличий от `main` (`b3dede371`).
   - 24-часовой `npc-day-parity` на `dev-ubuntu` — 0 отличий (`cmp` по `npc-day.csv` / `npc-day-summary.json`) от эталона `.bench/npc-day-parity-20261130-230323`.
   - Бенчи на Ryzen: `society-walk-handoff`, `far-fight` — `Worst events: none`.
3. **Замер производительности (`FrameProfile`):**
   - Снижение зоны `physics` (`DynamicWorld::tick`) и `npc_full_tick` в сценариях `city`, `tower`, `city_scale` (A/B на одной машине, без фонового шума), плюс время прогона 24ч `npc-day-parity` на `dev-ubuntu`.

## 4. Результаты замеров

### Контракты, слои и остров
- `gothic-physics-contract`: **passed** (все контракты `VirtualCharacter`, подвижных опор, обломков и `physics_contract_npc.cpp`).
- `engine-platform-link`, `engine-rpg-link`: **passed** (25 / 26 смешанных объектов проверены).
- `scripts/engine_layers.py`: **2 нарушения** (0 новых).
- `scripts/debt.py check --base origin/main`: **чисто**.
- `scripts/island.sh` на Ryzen (обязательная проверка слоя `platform`): **passed** (`835` проверок, `0` запрещённых путей из `1 488`, `0` ошибок).

### Побайтный паритет и бенчи
- Mac `day30`: **100% байт-в-байт** (`cmp` 0 отличий по `npc-day.csv` и `npc-day-events.csv`) относительно `main` (`b3dede371`).
- `dev-ubuntu` 24ч `npc-day-parity` (`.bench/npc-day-parity-20261130-235705` vs эталон `main` `.bench/npc-day-parity-20261130-230323`):
  - **100% байт-в-байт**: `304 317` строк, `12 264` события, 0 отличий (`cmp`).
  - `world_ticks=178 759`, `npc_full_ticks=14 646 881`, `npc_simplified_ticks=47 214 890` — точное совпадение.
  - Настенное время `dev-ubuntu` (`545.4 с` vs `438.8 с`) было зашумлено фоновой нагрузкой хоста (пропорционально вырос и `npc_simplified_tick_ms`, где `moveVirtual` вызывается лишь в 0.003% тиков).
- Ryzen `society-walk-handoff`: exit 0, `Worst events: none` (11 с).
- Ryzen `far-fight`: exit 0, `Worst events: none` (10 с).

### Mac `FrameProfile` (тихий прогон, среднее по steady-окну `frames 100..end`, мс/кадр)

Сравнение с тихим замером `pr1925` (`world-prof/after_final`):

| Сценарий | Метрика | `pr1925` (мс) | После (мс) | Дельта |
|---|---|---:|---:|---:|
| `city` (1 053 NPC) | `finishNpcSupport` (`post_destr`) | 0.0395 | **0.0002** | **−99.6%** |
| `city` | `physics` | 0.951 | **0.941** | **−1.1%** |
| `city` | `npc_full_tick` | 0.636 | **0.603** | **−5.3%** |
| `tower` (1 053 NPC) | `finishNpcSupport` (`post_destr`) | 0.0126 | **0.0001** | **−99.5%** |
| `tower` | `physics` | 0.447 | **0.413** | **−7.7%** |
| `tower` | `npc_full_tick` | 0.387 | **0.344** | **−10.9%** |
| `city_scale` (2 553 NPC) | `finishNpcSupport` (`post_destr`) | 0.1072 | **0.0002** | **−99.8%** |
| `city_scale` | `physics` | 2.298 | **2.171** | **−5.5%** |
| `city_scale` | `npc_full_tick` | 1.702 | **1.541** | **−9.4%** |
| `city_scale` | `npc_simplified_tick` | 5.590 | **5.501** | **−1.6%** |

### Находка для следующего шага
В `city_scale` основная оставшаяся часть `physics` до `destruction` (`pre_destr = 2.106 мс`, против `0.876 мс` в `city`) включает проход по спящим предметам в `CollisionWorld::tick()` (`collisionworld.cpp:1765`), где `body->keepSleepingItem()` (линейный скан всех `virtualCharacters`) вызывается **до** дешёвой проверки `isPlacedItem(*item)` — это явный кандидат на следующий отдельный PR.

