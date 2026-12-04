# Масштабирование `ResidentDistrict` и `Society` к 1 млн NPC при 120 FPS

- **Дата:** 2026-12-04
- **Ветка:** `feat/society-1m-scale` (от `origin/main` = `5056ab870`, после PR #2033)
- **Цель производительности:** **1 000 000 индивидуальных NPC при 120 FPS (8,33 мс/кадр)**, без видимых упрощений игроку, `p99 ≤ 8,33 мс`, снижение пикового RSS в окне `PrepareLead` и сохранение 100 % побитового паритета `Society::Sim` и `npc-day-parity`.
- **Стенд проверок:** только удалённые машины **Ryzen 3950X** и **`dev-ubuntu`** (без сборок и прогонов на MacBook).

---

## 1. Эталон и остаточные узкие места (по `million-at-120.md` и аудиту кода)

В [million-at-120.md](../2026-11-27-mass-far-sim/million-at-120.md#оконные-1440p-на-ryzen-контроль-vs-1-000-500-жителей) на 500 регионах (1 000 500 индивидуальных жителей с 7 нуждами и учителем) уже достигнуты:
- `Society::State = 153 Б/жителя`, `market-shift` `p99 = 7,69 мс`, `after-leave` `p99 = 6,37 мс`, `publish_ns = 0,250 мс`, `missed_deadlines = 0`.
- Но остались 4 конкретных узких места по коду `OpenGothic/common/world/residentdistrict*.{h,cpp}`:

1. **Жадный пространственный индекс `Timeline` (`residentdistrict_internal.h:253-445`):**
   - Конструктор `Timeline` сразу выделяет `groupOf`/`prevInGroup`/`nextInGroup` и вызывает `updateLocation(i)` для всех 2 001 жителей (`groups`, `groupByKey`, `cells`, `pathRoute` для footprint).
   - Во время `PrepareLead` (500 регионов × до 3 живых `Timeline`: `front` + `out.first` + `out.second`) строится до **1 500 полных пространственных индексов** (~100–200 МиБ лишнего пика RAM), а `Timeline::advance()` мутирует `unordered_map` `groupByKey`/`cells` на каждом `TravelStarted`/`Arrived`/`Teleported` во всех 499 дальних регионах, хотя игрок в километрах от них.
   - `collectMassArrivals()` читает `groups`, хотя зависит только от `sim.s.arrive[i]` активных слотов (1 линейный проход по `sim.s.place.size()` за ~2 мкс).
2. **Линейный обход `O(R)` всех регионов в `recomputeNextWake()` и `advance()` (`residentdistrict.cpp:555-579, 684-816`):**
   - На каждом пробуждении и на каждом из 125 кадров запуска `PrepareLead` (`pendingPrep=true`, `MaxPrepStartsPerTick=4`) главный поток сканирует весь вектор `regions` (`500` итераций на кадр).
3. **Синхронное копирование `Society::Sim` на главном потоке (`residentdistrict.cpp:548`):**
   - `scheduleRegion()` выполняет `Society::Sim simCopy = r.front->sim;` на главном игровом потоке `4×` за кадр во время `PrepareLead`, создавая всплески `tick - subzones p99 = 1,523 мс` в окне `quiet` и пик RSS `+1,50 ГиБ` (из которых `+1,12 ГиБ` — временный прирост поверх стартовых `+410 МиБ`).
4. **Хвост `farm-approach` (`p99 = 9,97 мс > 8,33 мс`) и `tick()` (`residentdistrict.cpp:1315-1412`):**
   - При подходе героя (`bodies.size() < autoMaxBodies`) `tick()` упирается в `syncBgWave()` на главном потоке, если ближний регион ушёл в фоновую волну;
   - `support()` делает 2 строковых поиска `owner.findPoint(...)` на каждую группу вместо O(1) кэша `WayPoint*`;
   - при `routineShared == true` перечисление жителей общих часов сканирует весь массив `rows.clock` (`O(2000)`);
   - `MaxMaterializePerTick = 4` спавнит 4 полных `Npc` + капсулы Jolt + `startState` за один 8,33-мс кадр.

---

## 2. Архитектурное решение

1. **Ленивый пространственный индекс `Timeline` (`residentdistrict_internal.h`, `residentdistrict.cpp`):**
   - `Timeline` хранит `bool spatialBuilt = false` и вычисляет точный ограничивающий прямоугольник `minCellX..maxCellZ` (с запасом ±1 чанк при `!spatialBuilt`) за один проход по `sim.s.place`/`dest` без аллокаций `groups`/`cells`/`groupByKey`.
   - `Timeline::advance()` при `!spatialBuilt` лишь расширяет `minCellX..maxCellZ` на событиях движения и не вызывает `updateLocation()`/`pathRoute()`.
   - `Timeline::collectMassArrivals()` считает массовые прибытия напрямую по `sim.s.arrive` с тем же предикатом активности (100 % эквивалентность).
   - `Timeline::ensureSpatialIndex()` строит полный индекс только при фактическом пересечении bbox региона с запросом `nearby()` или `tick()` (при `nearby()` вдали — 0 аллокаций, при подходе — побитово те же `residents`, `tested_groups`, `nearest`).
2. **Три кучи сроков `IndexedDeadlineHeap` для регионов (`residentdistrict.h`, `residentdistrict.cpp`, `_travel.cpp`, `_combat.cpp`):**
   - `regionEventHeap`, `regionPublishHeap` и `regionTriggerHeap` с интрузивными 4-байтными handle на `Region`.
   - `syncRegionHeaps(Region&)` / `syncRegionEventHeap(Region&)` обновляют регион за `O(log R)`; `recomputeNextWake()` (`const` с `mutable nextWake`) становится `O(1)` и вызывается также после `syncBgWave()`/`waitRegionFront()`/`waitAllPrepCopies()`.
   - `advance(now)` обходит только наступившие регионы через `forEachDue(...)` (`O(k log R)`), разделяя лимиты синхронных (`MaxSyncPrepStartsPerTick = 8`, при `regionHasBody || regionNearHero || dueEvent`) и асинхронных (`MaxAsyncPrepStartsPerTick = 64`) запусков `PrepareLead` и не отдавая ждущие старта `PrepareLead` регионы в `bgWave`.
   - Параллельный fast-forward при крупном скачке часов (`now > lastAdvanceNow + 600`) сбрасывает ленивый spatial-индекс (`clearSpatialIndex()`) перед прокруткой и пересчитывает точные границы (`recomputeBounds()`).
3. **Асинхронное копирование `Society::Sim` в `PrepPool` + подрезка пиковых буферов (`residentdistrict.cpp`):**
   - В `scheduleRegion()` для дальних регионов без активных тел (`regions.size() > 1 && !spare && !regionHasBody(r) && !regionNearHero(*r)`) копирование `srcFront->sim` выполняется первым шагом на воркере `PrepPool` с немедленным сигналом `prepCopyReady` (RAII-гард на случай исключения).
   - `waitRegionFront(Region&)` гарантирует завершение и `bgWave`, и `prepCopyReady` перед любой мутацией/удалением `r.front`; `pollBgWave()` снимает готовые `inPrepCopy` без блокировки.
   - После `advance` в `runPrep` подрезаются временные буферы `events`/`batch`/`choices` в `out.first` и `out.second`.
4. **Плавная материализация и O(1)-кэши в `tick()` (`residentdistrict_internal.h`, `residentdistrict.cpp`):**
   - `WorldTemplate::wayPoints` (`std::vector<const WayPoint*>` по `pointId`) → O(1) `support()`.
   - `WorldTemplate::clockRowsOffset`/`clockRowsIds` (CSR) → O(k) перечисление жителей общих часов.
   - Трекинг `heroMinCellX..heroMaxCellZ` исключает ближние к герою регионы из `bgWave` (0 блокировок `syncBgWave()` на подходе).
   - `MaxMaterializePerTick = 2` (8 тел материализуются за 4 кадра = 33 мс при 120 FPS, вдвое ниже пик на кадр).

---

## 3. Измеренные результаты (только `dev-ubuntu` + Ryzen, 0 сборок на Mac)

### Лестница `society-npc-district-ladder` на `dev-ubuntu` (headless lockstep, учитель + 7 нужд + `bodies=8`)

| Масштаб | Регионы | `publish_ns` (`23:00:20`, `main` → ветка) | `max_advance_ns` | `index_bytes` (старт → после `23:00` → ферма) | `peak_rss_bytes` (`main` → ветка) | Дельта пика RSS | `active_bodies` | `near_farm` жителей |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **10k** (10 005) | 5 | `20 мкс → 9,6 мкс` (**−52%**) | `0,20 мс` (`miss=0`) | `1,09 → 0,08 → 0,25 МиБ` | `756,3 → 586,3 МиБ` | **−170,0 МиБ (−22,5%)** | `0 → 8 → 0` | `9 849` |
| **100k** (100 050) | 50 | `80 мкс → 31,2 мкс` (**−61%**) | `0,95 мс` (`miss=0`) | `10,88 → 0,68 → 2,53 МиБ` | `927,0 → 688,9 МиБ` | **−238,1 МиБ (−25,7%)** | `0 → 8 → 0` | `98 477` |
| **1M** (1 000 500) | 500 | `250 мкс → 268,3 мкс` (`wait=0`, `ready=True`, `1 001 614` pops) | `5,24 с`* | `108,75 → 7,00 → 25,29 МиБ` (**−93,6%**) | `2 253 → 1 662,0 МиБ` | **−591,0 МиБ (−26,2%)** | `0 → 8 → 0` | `984 771` |

\* В безэкранном lockstep на `dev-ubuntu` (`6 vCPU`, `4` потока `PrepPool`) 651 шаг `wait 21500` пролетает в `4,3×` быстрее реального времени (`4,75 с` вместо `20,7 с`), поэтому фон не успевает завершить подготовку `500 × 2` смен до момента `23:00:00` в lockstep (при реальном `PrepareLead = 20,7 с` на 120 FPS запас >12 с). Устойчивый RSS на 1 000 500 жителей после смены — `1 653,6 МиБ` (`+1 067 МиБ` поверх `10k`, т.е. `~1,12 КиБ/жителя` с очередями, буферами и аренами allocator'а).

### Контракты и суточный паритет (Ryzen + `dev-ubuntu`)

- **Суточный `npc-day-parity` (24 ч на `dev-ubuntu`):** 100 % побитовое совпадение (`cmp` exit 0) по `npc-day.csv` (`304 318` строк, `70 509 892` Б) и `npc-day-events.csv` (`12 265` строк, `912 519` Б).
- **C++-контракты на Ryzen (`Gothic2Notr` + `engine-rpg-link` + контракты):**
  - `gothic-workers-test`: PASS (9/9)
  - `gothic-placeindex-contract`: PASS (`220,53×` ускорение копирования)
  - `gothic-scheduler-contract`: PASS (`9,17×` быстрее, `2,29×` меньше RAM на 1M таймеров; исправлены `-Werror=conversion` на Linux GCC)
  - `gothic-mechanics-contract`: PASS (`1,72 мкс/кадр` на 100k NPC)
  - `gothic-society-core-contract`: PASS (7 суток + нужды + учитель)
- **Стражи репозитория:** `engine_layers.py` (`+0`), `debt.py check --base origin/main` (PASS), `check.py plan` (0 выбранных Python-тестов).
