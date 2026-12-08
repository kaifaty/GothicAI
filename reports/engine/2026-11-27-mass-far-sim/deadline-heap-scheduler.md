# Архитектурный шаг 3A: единый `IndexedDeadlineHeap` и событийный `WorldScheduler`

Дата: 2026-12-02  
Базовый коммит: `32d1edb25` (после PR #1985, #1988, #1993, #1997).

## 1. Аудит текущих очередей таймеров и поллинга в движке

По коду `OpenGothic/common/world/` выявлены 7 независимых красно-чёрных деревьев (`std::set` / `std::multimap`) и покадровый поллинг расписания мобов:

| Подсистема | Текущий контейнер | Проблема при росте к 100k–1M NPC |
|---|---|---|
| `WorldObjects::FarIdleState::deadlines` | `std::set<std::pair<uint64_t, uint32_t>>` | ~48–64 B heap-узел на запись, `malloc`/`free` на каждый шаг и перепланировку |
| `WorldObjects::FarIdleState::routineDeadlines` | `std::set<std::pair<int64_t, uint32_t>>` | Отдельное RB-дерево, дублирует логику дедлайнов |
| `WorldObjects::walkEnds` | `std::set<std::pair<uint64_t, Npc*>>` | ~48–64 B heap-узел, O(log N) поиск по значению при отмене |
| `WorldObjects::walkWorldEnds` | `std::set<std::pair<gtime, Npc*>>` | Отдельное RB-дерево на игровом времени |
| `WorldObjects::farStrikes` | `std::multimap<uint64_t, Npc*>` | Хранит 8-байтный `iterator` в `Npc::farStrikeSlot`, `extract`/`insert` по указателям в куче |
| `SocietyProjection::deadlines` / `routineDeadlines` | 2 × `std::set<std::pair<..., uint32_t>>` | Те же 48–64 B heap-узлы на спящих актёрах |
| `WorldObjects::routines` (`MobStates`) | Покадровый цикл `for (auto& i : routines)` | Проверяет `stateByTime(owner.time())` на всех 178 759 тиках суток, хотя смена происходит несколько раз в игровой день |

Кроме того, в движке нет единого примитива событийного планировщика (`WorldScheduler`), на который могут опираться будущие игровые механики (статусы/эффекты/DOT, кулдауны, таймеры модов, AI-пробуждения) без новых RB-деревьев или покадровых циклов `O(N)`.

## 2. Как это решается и ловушки

### Часть A: `IndexedDeadlineHeap<Time, Payload, TieKey>` (`common/utils/deadlineheap.h`, слой `platform`)
- Непрерывная **4-арная min-heap** (`std::vector<Node>`) + плотная таблица позиций по handle (`std::vector<uint32_t> posByHandle` + free-list освобождённых handle).
- **Ноль heap-аллокаций на запись** после прогрева, плотное размещение в памяти (`~24–32 B` на активный таймер вместо `~64–80 B` у `std::set`/`std::multimap`, минимум промахов кэша при `push`/`update`/`pop`).
- **O(1)** `peek()` / `peekTime()` / `empty()` / `size()`, **O(log₄ N)** `push` / `pop` / `erase(handle)` / `update(handle, newTime, newTieKey)` на месте.
- **Ловушка 1 — строгий детерминизм при равных метках времени (tie-breaking):**
  - `std::set<std::pair<Time, uint32_t>>` (`farIdle`, `SocietyProjection`) упорядочивает равные дедлайны по `seq` (`TieKey = uint32_t`).
  - `std::set<std::pair<Time, Npc*>>` (`walkEnds`, `walkWorldEnds`) — по `uintptr_t(npc)`.
  - `std::multimap<uint64_t, Npc*>` (`farStrikes`) — в порядке вставки (включая `extract` + `insert` в конец группы с тем же `due`); реализуется монотонно растущим `uint64_t nextSeq++` в `TieKey`.
  - Сохранение `saveFarFights` сортирует копию записей по `(due, tieKey)` перед записью — формат сейва 100% байт-в-байт.
- **Ловушка 2 — мутация кучи во время обхода (например, `prepareSocietyWalk` при смене камеры):**
  - `forEach` при массовой отмене сначала собирает нужные указатели во временный вектор или идёт по снимку/хвосту, не ломая инварианты кучи.
- **Ловушка 3 — события `WorldObjects::routines` (`MobStates`):**
  - При `addMobRoutine` / `load` / переходе времени (`setTime` или скачке `owner.time() < lastMobRoutineTime`) сбрасывается `nextMobRoutineAt`, а при обычном тике проверяется одно сравнение `owner.time() < nextMobRoutineAt`. При срабатывании обновляются только изменившиеся состояния и вычисляется ближайший следующий момент перехода по всем `MobStates`.

### Часть B: Единый `WorldScheduler` (`common/world/simscheduler.{h,cpp}`, слой `rpg`)
- Две независимые временные шкалы поверх `IndexedDeadlineHeap`:
  - монотонная симуляционная (`uint64_t simMs`, шаг тика мира);
  - игровое время (`int64_t gameTime`, `gtime::toInt()`).
- Поддерживает одноразовые и периодические таймеры (`scheduleAt`, `scheduleAfter`, `scheduleRepeating`, `scheduleAtGameTime`, `reschedule`, `cancel`), безопасную реентерабельность (коллбек может планировать и отменять другие таймеры прямо во время `advance`) и `O(1)` выход при пустой очереди (~0.5 нс на кадр).
- Подключён в `WorldObjects::tick()` как основа для шага 3B (разрежённые статус-эффекты, модификаторы, таймеры механик и модов).

## 3. План реализации

1. `OpenGothic/common/utils/deadlineheap.h` — шаблон `IndexedDeadlineHeap<Time, Payload, TieKey>` без зависимостей движка.
2. `OpenGothic/common/world/simscheduler.{h,cpp}` — `WorldScheduler` с двумя шкалами времени и реентерабельным `advance()`.
3. Миграция всех 7 RB-деревьев: `FarIdleState`, `WorldObjects::{walkEnds,walkWorldEnds,farStrikes}` (`Npc::farStrikeHandle` вместо 8-байтного `iterator`), `SocietyProjection`; событийный `nextMobRoutineAt` для `WorldObjects::routines`; подключение `WorldScheduler` в `WorldObjects::tick()`.
4. Контракт `gothic-scheduler-contract` (`OpenGothic/tests/scheduler_contract.cpp`): рандомизированная сверка порядка против `std::set` и `std::multimap`, тесты `WorldScheduler` и бенчмарк масштабирования на **100k и 1M таймеров** (`IndexedDeadlineHeap` против `std::set`).

## 4. Критерии приёмки

- **100% побайтный паритет:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` нетайминговых расхождений `FrameProfile`, байт-в-байт `day30` (`npc-day.csv` / `npc-day-events.csv`).
  - 24ч `npc-day-parity` (`dev-ubuntu`): байт-в-байт `npc-day.csv` (`5dcf93ad69210be0`) и `npc-day-events.csv` (`7c700f8a7530de76`), без регрессии `wall_s`.
- **Масштабирование и контракты:**
  - `gothic-scheduler-contract` (включая замер 100k / 1M таймеров против `std::set`), `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-wayheights-contract`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`.
  - `debt.py`, `engine_layers.py` (`+0`), `commit_identity.py`, `scripts/check.py run`.

## 5. Результаты замеров

### Масштабирование `IndexedDeadlineHeap` против `std::set` (`gothic-scheduler-contract`)

| Объём таймеров | `IndexedDeadlineHeap` (4-ary, handle) | `std::set<std::pair<uint64_t, uint32_t>>` | Ускорение / RAM |
|---|---|---|---|
| **100k** (`100k` push + `100k` update + `100k` pop) | **`14.1 мс`** (`push 1.3`, `upd 2.4`, `pop 10.4`), **`2.7 МиБ`** | `58.6 мс` (`push 16.1`, `upd 39.9`, `pop 2.6`), `~6.1 МиБ` | **`4.15×` быстрее**, **`2.29×` меньше RAM** |
| **1M** (`1M` push + `100k` update + `100k` pop) | **`42.1 мс`** (`push 12.5`, `upd 6.9`, `pop 22.8`), **`26.7 МиБ`** | `648.6 мс` (`push 497.0`, `upd 146.3`, `pop 5.4`), `~61.0 МиБ` | **`15.40×` быстрее** (`push 39.8×`, `upd 21.2×`), **`2.29×` меньше RAM (`-34.3 МиБ`)** |

- Контрольная сумма на 100k и 1M таймеров полностью совпадает с `std::set`; рандомизированный fuzz (24 000 шагов против `std::set` и `std::multimap` с частыми дубликатами меток времени) и реентерабельные тесты `WorldScheduler` (`SimMs` + `GameTime`, отмена/перепланировка из коллбека, generation-проверка переиспользованных слотов) — все пройдены.

### Mac A/B против `32d1edb25` (2 перемежающихся прохода, `lockstep`, `--game-parity`)

| Сценарий | `world_logic_ns` медиана (до → после) | `npc_pre_tick_ns` | `parallel_animation_ns` | Нетайминговые diffs |
|---|---|---|---|---|
| **`day30`** (3726 кадров) | `371.8 → 374.7 мкс` (`+0.78%`) | `11.2 → 10.7 мкс` (`-4.64%`) | `225.2 → 221.4 мкс` (`-1.72%`) | **`0`** (CSV байт-в-байт: `2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) |
| **`city`** (241 кадр) | **`1066.6 → 951.0 мкс` (`-10.83%`, `sum -6.98%`)** | `29.0 → 26.2 мкс` (`-9.50%`) | `596.5 → 528.0 мкс` (`-11.48%`) | **`0`** |
| **`tower`** (241 кадр) | `714.0 → 728.1 мкс` (`sum +0.41%`) | `21.2 → 21.5 мкс` | `362.1 → 366.0 мкс` | **`0`** |
| **`city_scale`** (1500+ NPC, 241 кадр) | `6664.0 → 6641.1 мкс` (`-0.34%`, `sum -2.37%`) | `1350.3 → 1303.1 мкс` (`-3.50%`, `sum -5.02%`) | `2659.8 → 2596.5 мкс` (`-2.38%`) | **`0`** |

### 24 ч `npc-day-parity` на `dev-ubuntu` (6 vCPU, headless lockstep)

- `wall_s`: `189.88 s` (`main` `32d1edb25`) → `191.36 s` (`212634`, в пределах шума `0.8%`).
- **100% байт-в-байт паритет:** `npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76`.

### Контракты и стражи

- `gothic-scheduler-contract`, `gothic-workers-test` (`9`), `gothic-archery-contract`, `gothic-render-rig-test` (`38 233`), `gothic-physics-contract`, `engine-platform-link`, `engine-rpg-link` — все зелёные.
- `debt.py`, `engine_layers.py` (`2 → 2 (+0)`, `0` файлов платформы у VM), `commit_identity.py`, `scripts/check.py run --all` (`57 passed`).
