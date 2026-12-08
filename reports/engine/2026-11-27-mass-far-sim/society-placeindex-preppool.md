# Архитектурный шаг 4B: плоский `Society::PlaceIndex` (без RB-деревьев) и 2-уровневый affinity-aware `ResidentDistrict::PrepPool`

Дата: 2026-12-03  
Базовый коммит: `0e88ca91b` (после PR #2005).

## 1. Задача и контекст

По замерам на 1M жителей (`million-at-120.md`):
1. **`Society::PlaceIndex` на RB-деревьях:** при массовом прибытии к занятым местам (например, 1 800 ожидающих стула №323 на ферме) `std::map<Slot, std::set<uint32_t>> waiters`, `std::unordered_map<uint32_t, std::vector<Slot>> waitingAt`, `std::unordered_map<uint32_t, std::set<uint32_t>> chosen` и `std::set<Slot> available` создают тысячи узлов RB-деревьев (`~48 Б/узел`) и отдельных heap-векторов. При старте фоновой подготовки `ResidentDistrict::scheduleRegion` (`Society::Sim simCopy = r.front->sim`) вся эта россыпь узлов глубоко копируется прямо на главном потоке.
2. **Конкуренция `ResidentDistrict::PrepPool` за CPU и FIFO-блокировка `bgWave`:**
   - В `million-at-120.md` (§«Оконные 1440p на Ryzen») окно `quiet` показало `p99 9,31 мс` и единичный всплеск `78,95 мс`, потому что `PrepPool` брал `std::thread::hardware_concurrency()/2` (`8` потоков на 32-поточном хосте) даже внутри 4-поточной квоты (`gq --threads 4` / cpuset), вытесняя главный поток игры.
   - Единая FIFO-очередь `PrepPool` ставила срочные пошаговые задачи `bgWave` позади сотен фоновых задач `PrepareLead` и освобождения `retired` таймлайнов.

## 2. Решение и ловушки

1. **Плоский `Society::PlaceIndex` без `std::map` и `std::set`:**
   - **`FlatSortedIds`** — блочно-отсортированный вектор чанков по 64 `uint32_t` (`maxVal + count + data[64]`): `O(1)` вставка при монотонном приходе, гарантированное `O(log N)` на вставку/удаление/поиск `lowerBoundExcept(cursor, except)` даже при массовом уходе 2 000+ ожидающих в произвольном порядке, `~4,2 Б/ожидающий` (вместо `48 Б` RB-узла) и копирование одним `memcpy` массива чанков.
   - **`SmallUintVec<N>`** (inline-буфер на 4 элемента с автоматическим spill в `std::vector`) для `chosen[target]`, `waitingAt[npc]` и `waitersByTarget[target]` — 0 heap-аллокаций для 99,9% мест и жителей.
   - Пул слотов `waiterPool` + O(1) `available` (`std::vector<uint32_t>` с swap-remove через `availPos`) + O(1) `waitersByTarget` для `changedPlace`.
   - **Инвариант побайтного паритета:** `refill()` ищет `min(waiter >= cursor, waiter != except)` по всем доступным слотам (операция коммутативна и ассоциативна), `evict()` берёт минимальный ID в `chosen[target]` (`front()` отсортированного `SmallUintVec`). Выходы `Society::Sim` (журналы, решения, снимки) остаются на **100% побайтно идентичны**.
2. **2-уровневый affinity-aware `ResidentDistrict::PrepPool`:**
   - На Linux число доступных ядер читается через `sched_getaffinity` (`CPU_COUNT`) с учётом квот cgroup/taskset (`gq`), плюс опциональный `OPENGOTHIC_SOCIETY_THREADS`; при `availCpus <= 6` оставляется минимум 2 ядра для главного потока и рендера (`availCpus - 2`), при `> 6` сохраняется прежний потолок `min(availCpus/2, 8)`.
   - Две очереди задач (`highQueue` и `lowQueue`): `bgWave`, перемотки часов и близкие дедлайны (`due - now <= 60 с`) идут в `submitHigh` и всегда выполняются раньше далёкой подготовки `PrepareLead` и фонового удаления `retired` (`submitLow`).

## 3. Критерии приёмки

- Автономный контракт `gothic-placeindex-contract` (0 файлов игры): 20k fuzz-проверка `FlatSortedIds` + `PlaceIndex` против эталона `std::map`/`std::set` и замер времени/памяти/копирования на стресс-сценарии 2 000 ожидающих одного места (аналог стула №323 на ферме).
- Полный `gothic-society-core-contract` на данных игры (7 суток, нужды, решения учителя, брони/вытеснения/refill, снимки, межрегиональные переходы).
- `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-modkit-status-contract`, `gothic-modkit-phase4-contract`, `gothic-modkit-v2-contract`, `engine-platform-link`, `engine-rpg-link`.
- **100% побайтный паритет:** Mac `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) и 24 ч `dev-ubuntu` `npc-day-parity` (`5dcf93ad69210be0` / `7c700f8a7530de76`).
- `engine_layers.py` (`+0`), `debt.py`, `commit_identity.py`, `scripts/check.py run --all`.

## 4. Результаты замеров

### Стресс-бенчмарк стула №323 на ферме (`gothic-placeindex-contract`, Mac arm64)
`2 000` ожидающих одного места × `200` копий `PlaceIndex` (моделирование копирования `Sim` при `PrepareLead`):

| Метрика | Прежний `std::map`/`std::set` + `unordered_map<vec>` | Плоский `PlaceIndex` (`FlatSortedIds` + `waitingHead/waitLinks` + `SmallUintVec`) | Ускорение / выигрыш |
|---|---:|---:|---:|
| Вставка 2 000 ожидающих | `0.18 ms` | **`0.08 ms`** | **2.25×** |
| 2 000 запросов `refill` (`lowerBoundExcept`) | `76.1 us` | **`45.1 us`** | **1.69×** |
| **200 копий `PlaceIndex`** (главный поток `scheduleRegion`) | **`21.13 ms`** (`105.7 us/регион`) | **`0.18 ms`** (`0.9 us/регион`) | **`114.62×`** |
| Освобождение 2 000 ожидающих (по возрастанию ID) | `0.11 ms` | **`0.08 ms`** | **1.38×** |
| Память на 2 000 ожидающих | `~250 KiB` (`~128 Б/ожидающий`) | **`32.4 KiB`** (`16.6 Б/ожидающий`) | **~7.7× меньше RAM** |

### Контракты и проверки (Mac arm64 + Linux GCC на `dev-ubuntu`)
- `gothic-placeindex-contract`: **PASS** (20k fuzz `FlatSortedIds` + 5k fuzz `SmallUintVec` + 12k fuzz `PlaceIndex` против `std::map`/`std::set` + стресс-бенчмарк).
- `gothic-society-core-contract` (полный прогон на данных игры `NEWWORLD.ZEN`): **PASS** — 7 суток распорядка, 7 суток с нуждами, 7 суток с учителем (`284 567` событий, `34 249` решений, `1 328` `place_held`, `1 224` `place_released`, вытеснения, `refill`, снимки, межрегиональные переходы).
- `gothic-mechanics-contract` (`1.59 us/frame` на 100k NPC), `gothic-modkit-status-contract`, `engine-platform-link`, `engine-rpg-link`: **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений слоёв** (`2 → 2`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS**.
- `scripts/check.py run --all`: **51 passed**.

### Паритет симуляции (100% побайтно)
- **Mac `day30`** (`NEWWORLD.ZEN`, lockstep):
  - `npc-day.csv`: `2ffbfc2987d0ec493e6a6d59a27dc2d46f9af08729440245a5f73a2f918553a1` (100% совпадение).
  - `npc-day-events.csv`: `05b2ec40e6a58e1d5b6c2f51eacf96c1e9c2f7d261978afeab89ab4757b4dd8b` (100% совпадение).
- **24 ч `dev-ubuntu` `npc-day-parity`** (`NEWWORLD.ZEN`, Linux GCC, headless lockstep):
  - `npc-day.csv`: `5dcf93ad69210be012774146663b8a1aa95623f1c065268e108018d669984d7d` (100% совпадение).
  - `npc-day-events.csv`: `7c700f8a7530de76c83d19bea43d147da1abbb9d41141009677bb08cb86b53fb` (100% совпадение).
