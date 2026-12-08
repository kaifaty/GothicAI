# Масштабирование к 1 млн NPC при 120 FPS — Волна 4 (`perf/scale-1m-wave4`)

- **Дата:** 2026-12-06
- **Ветка:** `perf/scale-1m-wave4` (поверх `origin/main` = `88180d5ea`, после Scale 1M Wave 3 / PR #2066)
- **Цель производительности:** **1 000 000 индивидуальных NPC при 120 FPS (`8,33 мс/кадр`)**, 0 видимых упрощений, 100 % побитовый паритет `Society` (7 суток) и `npc-day-parity` (24 ч), а также закрытие техдолга #2065 (парная 1440p +1M проверка на `ryzen-win`).

---

## 1. Эмпирический разбор узких мест после Wave 3

Профилирование одного региона (`farm-4a9c6e45.json`, `2 001` житель) и разбор `frameprofile.csv` из Wave 3 выявили пять точных источников лишней памяти и задержек:

1. **Очередь событий `Society::Pending` (`16 Б/запись`, `91,66 МиБ` steady / `183,3 МиБ` peak на 1 млн):**
   - Структура `Pending` содержала `SimTime time (4 Б) + Seq seq (4 Б) + uint32_t npc (4 Б) + Kind kind (1 Б) + 3 Б padding = 16 Б`.
   - На массовой смене `23:00:20` живая очередь достигает `10 005` записей (`5,00 × N`), поэтому порог компактификации `6 × N` уменьшать нельзя, но упаковка `npc` (`29` бит, до `536 млн` NPC на регион) и `kind` (`3` бита, `0..6`) в один `uint32_t npcKind` сжимает `Pending` с `16 Б` до **`12 Б`** (`−25 %`).
2. **Восемь плотных массивов выбранных занятий в `Society::State` (`24 Б/жителя`, `−17,2 МиБ` steady / `−34,5 МиБ` peak):**
   - В `Mode::Chosen` одновременно находятся лишь `3,8–10,8 %` жителей (`77/2001` в `22:55`, `126/2001` в `23:00:20`, `216/2001` в 08:00 следующего дня); для остальных `~90 %` все 8 массивов `actType`, `actKind`, `actPoint`, `actObject`, `actBegin`, `actMin`, `actEnd`, `actFinish` хранят пустые значения по умолчанию.
3. **Удержание мёртвой ёмкости буферов ожидания в `PlaceIndex` (`46–63 КиБ`/регион):**
   - В `PlaceIndex::removeWaiter()` при опустошении `waiterBySlot` вызывался `.clear()` без освобождения `capacity` на `waitingHead`, `waitLinks`, `freeWaitLinks` и `waiterPool`, удерживая `~38,7 КиБ` мёртвых буферов в каждом регионе после рассадки (`23:00:20`).
4. **Повторная оценка тех же NPC при конфликтах `ActionFailed::Taken` в одну секунду (`23:00:20`):**
   - В `23:00:20` строится и оценивается `8 194` строки за `17` батчей всего для `1 918` уникальных NPC (`76,6 %` строк — повторные попытки `ActionFailed::Taken` в ту же секунду без изменения `needLevel`, `needState`, `entry` или `hold`).
   - Кроме того, внутри одного меню несколько объектов одного вида на одинаковых `(travel, back)` вычисляли побитово идентичный `baseScore`.
5. **Холодный спайк `4,10 мс` при первом приходе на ферму (`row=1037` в Wave 3):**
   - `ResidentDistrict::tick()` в шаге 3 вызывал `support()` → `owner.groundProfile()` (серия Jolt-лучей) для всех `~150` групп региона в радиусе `MaterializeRadius` до отбора ближайших `autoMaxBodies` тел, хотя `d² = horiz + dy² ≥ horiz`.

---

## 2. Реализованные оптимизации (0 видимых упрощений, 100 % побитовый паритет)

1. **Компактный `Society::Pending` (`16 Б → 12 Б`, `static_assert(sizeof(Pending) == 12)`):**
   - `OpenGothic/common/society/{society.h,sim.cpp,snapshot.cpp}`, `OpenGothic/tests/society_core_contract.cpp`: `npc` (`29` бит) + `kind` (`3` бита) в `uint32_t npcKind` с методами `Pending::make()`, `npc()`, `kind()`. Бинарный формат чекпоинтов V1/V2/V3 в `snapshot.cpp` сохранён без изменений.
2. **Разреженный пул `ChosenActivity` (`24 Б`, `static_assert(sizeof(ChosenActivity) == 24)`):**
   - `OpenGothic/common/society/{society.h,decide.cpp,sim.cpp,placeindex.cpp,snapshot.cpp,journal.cpp,encode.cpp}`, `OpenGothic/common/world/{residentdistrict.cpp,residentdistrict_combat.cpp}`, `OpenGothic/tests/society_core_contract.cpp`: 8 плотных массивов `act*` заменены на `std::vector<uint32_t> actSlot` (`NoActSlot`) + разреженный пул `chosenActs` / `freeActSlots` с обратной совместимостью сериализации V1/V2/V3 и обновлением `stateArrayBytes()`. Убрано `7` аллокаций `std::vector` на регион (`−3 500` аллокаций на копию `PrepareLead`).
3. **Освобождение неиспользуемых буферов `PlaceIndex::trim()`:**
   - `OpenGothic/common/society/{society.h,placeindex.cpp}`, `OpenGothic/common/world/residentdistrict_internal.h`: при пустом `waiterBySlot` освобождает `capacity` через `swap` с пустым контейнером (обходя `initializer_list`-поведение `= {}` в `libc++`), при непустом — поджимает `waitingHead`/`freeWaitLinks`. На `23:00:20` размер `PlaceIndex` падает с `46,2–63,4 КиБ` до **`7,68 КиБ`** (`−83..88 %`). Вызывается из `Timeline::trimTemporaryBuffers()`.
4. **Транзиентный `SameSecondCache` + стековая дедупликация оценок учителя + ранний пропуск занятых мест:**
   - `OpenGothic/common/society/{society.h,decide.cpp,sim.cpp,snapshot.cpp}`, `OpenGothic/common/world/residentdistrict_internal.h`:
     - Заменил `BatchRowCache` на `SameSecondCache` с `O(touched)` очисткой, проверкой инвариантов (`needSince`, `needState`, `entry`, `flags`, `held`, `r0State`, `r0Travel`), чанками по `8` `ScoreItem` (`kind, state, travel, back → double baseScore`), пустым конструктором копирования (`0 Б` при копировании в `PrepareLead`) и полным освобождением в `trimTemporaryBuffers()` (`0 Б` в steady state).
     - Переиспользует `now`/`decay`/`under`/`forecastRun` в `buildRow()` и `routineRate`/`afterWalk`/`base`/`baseScore` в `teacher()` между повторными батчами `ActionFailed::Taken` одной секунды; сохраняет const-безопасность `teacherScores(const Sim&, ...)`.
     - В `scanKind` (`KindAt::Listed`) перенёс проверку `use >= cap && closed >= ClosedPerKind` до чтения `targetAccessFast`.
     - В замере одного региона на Mac (`farm-4a9c6e45.json`, тёплые кэши) `23:00:20` ускорился с `23,74 мс` до **`16,70–18,23 мс`** (`teach`: `11,46 → 6,87–7,07 мс`), копирование `Sim` на `22:55` — с `0,068 мс` до **`0,039 мс`** (`−43 %`).
5. **Упорядоченный по `horiz` ранний выход перед `support()` в `ResidentDistrict::tick()`:**
   - `OpenGothic/common/world/residentdistrict.cpp`: группы внутри `MaterializeRadius` сортируются по горизонтальному расстоянию `horiz` (без вызова `support()`), поддерживается порог `worstCandDist2` для `targetCands = max(autoMaxBodies * 2, 16)` ближайших кандидатов и делается `break` при строгом `hg.horiz > worstCandDist2`. Математически гарантирует побитово идентичный top-`targetCands` (включая tie-break по `globalId`), избегая `~130+` холодных `groundProfile()` рейкастов при первом прилёте.

---

## 3. Итоговые замеры (до / после)

### 3.1. Лестница 10k / 100k / 1M на `dev-ubuntu` (`society-npc-district-ladder`, учитель + 7 нужд + `bodies=8`, база `4a9c6e45`)

| Масштаб / прогон | `state_bytes` | `queue_bytes` | `peak_rss` | `steady_rss` (`after_leave`) | Наклон `steady_rss` | `23:00:20` `max_advance_ns` (`wait_ns`) | `row=1037` `pre_wl` (прилёт на ферму) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Base `1M` (`91e0968b5`) | — | — | `1 726,0 МиБ` | `1 726,0 МиБ` | — | `4 427,19 мс` | — |
| Wave 2 `1M` (`e3f00a119`) | `155,7 МиБ` | `91,7 МиБ` | `1 257,4 МиБ` | `898,5 МиБ` | `317,8 Б/жит.` | `15,99 мс` (`15,48`) | — |
| Wave 3 `1M` (`ecfdc0d4f`) | `155,7 МиБ` | `91,7 МиБ` | `1 173,9 МиБ` | `894,5 МиБ` | `315,9 Б/жит.` | `18,42 мс` (`17,96`) | `4,10 мс` (кадр `9,15 мс`) |
| **Wave 4 `1M`** | **`138,5 МиБ`** (`−17,2`) | **`68,8 МиБ`** (`−22,9`) | **`1 108,4 МиБ`** (`−65,5`) | **`886,0 МиБ`** (`−8,5`) | **`278,8 Б/жит.`** (`−37,1`) | **`12,33 мс`** (`11,76`, `−33 %`) | **`1,14 мс`** (**3,6×**, кадр **`7,23 мс`**) |
| Wave 4 `100k` | `13,8 МиБ` | `6,9 МиБ` | `672,5 МиБ` | `650,2 МиБ` | — | `0,05 мс` (`0,00`) | — |
| Wave 4 `10k` | `1,4 МиБ` | `0,7 МиБ` | `622,6 МиБ` | `622,6 МиБ` | — | `0,01 мс` (`0,00`) | — |

- Чистый наклон структур `state + queue` (`10k → 1M`): **`217,2 Б/жителя`** (`−42,1 Б/жителя` к Wave 3).
- Функциональный паритет `near_farm`: `residents=984 771`, `tested_groups=77 057`, `nearest=94980`, `active_bodies: 0 → 8 → 0`, `native_npcs: 1053 → 1061 → 1053` — **100 % совпадение с Wave 3**.

### 3.2. Парный оконный 1440p +1M на `ryzen-win` (`society-npc-1m-windowed`, Windows 11, RTX 3080, `2560×1440`, `bodies=8`, база `4a9c6e45`, закрывает #2065)

Условия парного прогона: идентичный билд `Gothic2Notr.exe` (`MSVC 19.50 + Ninja`, `RelWithDebInfo`, `OPENGOTHIC_ENABLE_FRAME_PROFILE=ON`, `OPENGOTHIC_ENABLE_APP_CADENCE=ON`), стоковый контент (`OPENGOTHIC_CONTENT=`), `2560×1440`, полные эффекты (`RT + GI + VSM + TAA + волосы`), 120 Гц VSync, последовательно `control` (0 логических жителей) и `+1M` (`1 000 500` логических жителей на `500` регионах, `OPENGOTHIC_SOCIETY_DISTRICT_BODIES=8`).

| Окно (`society-npc-1m-windowed`) | Режим | Кадры | FPS | Активный CPU `mean / p99 / max` | `tick` `mean / p99` | `world_logic` `p99` | GPU `mean / p99` |
|---|---|---:|---:|---:|---:|---:|---:|
| `society-1m/quiet` | `control` | `720` | `120,0` | `4,98 / 5,67 / 6,27 мс` | `1,50 / 1,95 мс` | `1,52 мс` | `2,80 / 3,17 мс` |
| `society-1m/quiet` | **`+1M`** | `720` | **`120,0`** | **`5,07 / 5,81 / 6,36 мс`** (`+0,14` p99) | `1,57 / 2,09 мс` | `1,55 мс` | `2,81 / 3,18 мс` |
| `society-1m/market-shift` (`23:00:20`) | `control` | `1 200` | `120,0` | `4,86 / 6,25 / 15,96 мс` | `1,61 / 2,56 мс` | `1,95 мс` | `2,82 / 3,16 мс` |
| `society-1m/market-shift` (`23:00:20`) | **`+1M`** | `1 200` | **`120,0`** | **`4,93 / 6,17 / 13,24 мс`** (`−0,08` p99) | `1,66 / 2,68 мс` | `2,01 мс` | `2,79 / 3,12 мс` |
| `society-1m/farm-approach` (`bodies 0→8`, 180°) | `control` | `965` | `120,0` | `5,54 / 7,29 / 14,97 мс` | `1,83 / 2,66 мс` | `1,92 мс` | `3,26 / 3,70 мс` |
| `society-1m/farm-approach` (`bodies 0→8`, 180°) | **`+1M`** | `965` | **`120,0`** | **`5,79 / 7,59 / 16,63 мс`** (`+0,30` p99) | `2,00 / 2,95 мс` | `2,01 мс` | `3,30 / 3,72 мс` |
| `society-1m/after-leave` (`bodies 8→0`) | `control` | `721` | `120,0` | `4,93 / 5,51 / 7,34 мс` | `1,47 / 1,82 мс` | `1,40 мс` | `2,90 / 3,30 мс` |
| `society-1m/after-leave` (`bodies 8→0`) | **`+1M`** | `721` | **`120,0`** | **`4,99 / 5,88 / 7,69 мс`** (`+0,37` p99) | `1,52 / 2,00 мс` | `1,46 мс` | `2,87 / 3,17 мс` |

Итоги `+1M` на `ryzen-win` (`1440p`, RTX 3080):
- **Все 4 окна: ровно `120,0 FPS`, активный CPU `p99 = 5,81–7,59 мс ≤ 8,33 мс`**, GPU `p99 = 3,12–3,72 мс` (нулевая деградация GPU).
- **Массовый переход `23:00:20` (`last_due = 82820`):** `prepared = true`, `ready_at_due = true`, **`wait_ns = 0` (`total_wait_ns = 0`)**, **`missed_deadlines = 0`**, чистая публикация **`0,47 мс`**, `max_advance_ns = 1,85 мс`, `worker_ns = 105,9 мс`.
- **Материализация и память:** `active_bodies: 0 → 8 → 0`, `materialized = 8`, `dematerialized = 8`, `native_npcs: 1053 → 1061 → 1053`, `state_bytes = 138,6 МиБ`, `queue_bytes = 68,8 МиБ`, `index_bytes = 0,75 МиБ` (построен только для региона фермы); Windows `PeakWorkingSet64`: `1 861,3 МиБ` (`control`) → `2 391,4 МиБ` (`+1M`, дельта `+530,1 МиБ` с учётом двойного буфера `PrepareLead`).
- Замечание по Windows-сборке стенда: на Windows для включения `OPENGOTHIC_ENABLE_FRAME_PROFILE=ON` локально на стенде использовались патч совместимости MSVC из открытого PR #2063, статическая линковка `Tempest` и вызов `FrameProfile::flush()` до `setGame(nullptr)` (в ветку Wave 4 эти временные стендовые правки не входят).

---

## 4. Проверки паритета и контрактов

- Все 7 C++-контрактов на Mac (`gothic-society-core-contract`, `gothic-placeindex-contract`, `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-physics-contract`, `gothic-render-rig-test`, `gothic-instance-storage-contract`) + `gothic-society-day`, `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`: **PASS** (`0` предупреждений компилятора).
  - Журналы учителя в `gothic-society-core-contract`: 1 сут `817 551 Б` (`34 024` события), 7 сут `6 830 583 Б` (`284 567` событий) — **100 % побайтово**.
- `python3 scripts/check.py run`: **PASS** (`21 passed`).
- `python3 scripts/engine_layers.py` и `python3 scripts/debt.py check --base origin/main`: **PASS**.
- **24-часовой `npc-day-parity`** на `dev-ubuntu` (`.bench/scale-1m-wave4-parity` vs `.bench/npc-day-parity-20261204-101958`):
  - `npc-day.csv` (`70 509 892 Б`): **`cmp` exit 0** (100 % побайтово).
  - `npc-day-events.csv` (`912 519 Б`): **`cmp` exit 0** (100 % побайтово).
- Локальные артефакты замеров: `.bench/scale-1m-wave4-ladder-{10k,100k,1m}/`, `.bench/scale-1m-wave4-parity/`, `.bench/scale-1m-wave4-ryzen-win-{control,1m}/`.
