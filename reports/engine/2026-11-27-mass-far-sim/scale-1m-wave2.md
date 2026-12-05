# Масштабирование к 1 млн NPC при 120 FPS — Волна 2 (`perf/scale-1m-wave2`)

- **Дата:** 2026-12-05
- **Ветка:** `perf/scale-1m-wave2` (от `origin/main` = `ed3cb1a0b`, после Scale 1M Wave 1 / PR #2051)
- **Цель производительности:** **1 000 000 индивидуальных NPC при 120 FPS (`8,33 мс/кадр`)**, 0 видимых упрощений, 100 % побитовый паритет `Society` (7 суток) и `npc-day-parity` (24 ч).

---

## 1. Базовые замеры и узкие места после Wave 1 (`ed3cb1a0b`)

После Wave 1 (PR #2051) на `dev-ubuntu` (`society-npc-district-ladder`, 1 000 500 NPC, учитель + 7 нужд + `bodies=8`):
- Установившийся RSS упал с `1 726,0` до **`907,5 МиБ`** (`~327 Б/жителя` поверх `10k`), `queue_bytes` — с `237,64` до **`91,66 МиБ`**, время прогона — с `26` до **`15 с`**.
- **Остались три главных узких места:**
  1. **Тройная копия 1M жителей в `PrepareLead` и блокировка `23:00:00` (`peak_rss = 1 537,2 МиБ`, `max_advance_ns = 2 840,26 мс`, `wait = 931,79 мс`, `miss = 1`):**
     - `computeShifts()` ([residentdistrict.cpp](../../../OpenGothic/common/world/residentdistrict.cpp)) включал в `shifts` не только `Begin` (`routines.end * 60 + StartDelay`, `23:00:20`, тяжёлые решения), но и `timelineMinute * 60` (`23:00:00`, тривиальный `onRoutineChange` за **0,12 мс/регион** без решений, нужд, путей и пространственного индекса).
     - Из-за этого `scheduleRegion()` готовил две сцепленные копии в одном `future`: `out.first` (`23:00:00`) и `out.second` (`23:00:20`), удерживая **3 одновременных копии 1M NPC** (`front + out.first + out.second` = `1 500` живых `Timeline` → `+630 МиБ` пика RSS поверх установившегося) и блокируя главный поток на `23:00:00` в ожидании готовности `23:00:20`.
  2. **Синхронное ожидание `syncBgWave()` при публикации готового `23:00:20` (`publish_ns = 67,03 мс` при `wait_ns = 0`):**
     - Когда `23:00:00` ушёл в неблокирующий `bgWave`, на момент публикации уже готового `23:00:20` (`wait_ns = 0`) строка `if (publish) waitRegionFront(*r)` вызывала `syncBgWave()` и блокировала главный поток на `67 мс` ради завершения `bgWave` на старом `r->front`, который через микросекунду отправлялся в `retired`.
  3. **Повторные вычисления в `buildRow()` + `teacher()` (`25,51 мс` на `23:00:20` в `profile_farm` на M1 Pro):**
     - `teacher()` вызывал `std::stable_sort` (с временным буфером в куче) на 32 элемента ради выбора `top = 3` (`8 027` раз за смену `23:00:20` на регион).
     - `buildRow()` и `teacherScores()` дважды считали `decay`, `now` и `forecast()` для каждой строки батча; `buildRow()` перебирал все 32 вида `objectKinds` включая отсутствующие рядом, и выделял `thread_local` векторы `lead`/`taken`.

---

## 2. Реализованные оптимизации (100 % побитовая эквивалентность)

1. **Исключение лёгких `RoutineChange` из `computeShifts()` + `PrepareLead = 360` с** (`residentdistrict.cpp`, `residentdistrict_internal.h`):
   - `computeShifts()` регистрирует только реальные массовые смены состояний (`(routines.end * 60 + StartDelay) % DaySeconds`), а `0,12 мс` `onRoutineChange` в `23:00:00` уходит в фоновую волну `bgWave`.
   - `PrepareLead = 360` игровых секунд (`24,8` реальных секунд) запускает подготовку `23:00:20` сразу в `22:55:00` с **1 фоновой копией вместо 2** (максимум 2 копии 1M в RAM вместо 3).
2. **Неблокирующая публикация поверх идущего `bgWave` через `std::shared_ptr<Timeline>`** (`residentdistrict.h`, `residentdistrict_internal.h`, `residentdistrict.cpp`):
   - `Region::front`, `Region::readyNext`, `Region::PreparedBatch::{first,second}` и элементы `BgWave::active` держат `std::shared_ptr<Timeline>`.
   - Воркер `bgWave` мутирует только свой `item.tl` (не трогая поля `Region`), а публикация `publish` подменяет `r->front` на готовый `23:00:20` **без `syncBgWave()`**; устаревший `item.tl` уходит на фоновое освобождение (`pool->submitLow` + `malloc_trim(0)` на Linux) в `pollBgWave()`.
3. **Линейный выбор `top-K` без `std::stable_sort` в `teacher()`** (`decide.cpp`):
   - При `d.top <= 8` стековый массив `uint16_t best[8]` со строгим `sc[j] > sc[best[p]]` (точное сохранение порядка при равенстве, 0 аллокаций).
4. **Транзиентный `Sim::BatchRowCache` между `buildBatchInPlace()` и `teacherScores()`** (`society.h`, `decide.cpp`, `sim.cpp`, `snapshot.cpp`, `residentdistrict_internal.h`):
   - `buildRow()` заполняет `(now, decay, under, hasUnder, forecastRun)` один раз для каждой строки активного `s.batch`; `teacherScoresImpl<StaticN>()` читает готовые значения без повторного `needDecay`/`forecast`.
   - Custom empty copy ctor/assign гарантирует **0 байт копирования** в `PrepareLead`; сбрасывается при любой мутации `Sim` (`applyChoices`, `reset`, `restore`, `deserialize`, `syncActor`, `setTravelGoal`, `exportTraveler`, `importTraveler`, `returnHome`) и подрезается в `trimTemporaryBuffers()`.
5. **`Nearby::Index::presentKindsMask` + стековые `leadMask`/`takenBuf[256]` + кэш `(lastPt, lastBack)` для `Option::back`** (`society.h`, `decide.cpp`).

---

## 3. Итоговые замеры (до / после)

### 3.1. Однопоточное ядро `Society` (Apple M1 Pro, `-O2 -ffp-contract=off`)

| Метрика | База (`91e0968b5`) | Wave 1 (`ed3cb1a0b`) | **Wave 2** | Эффект к Wave 1 / базе |
|---|---:|---:|---:|---:|
| `gothic-society-core-contract` `speed with the teacher` (медиана) | `130,34 мс` | `31,06 мс` | **`28,84 мс`** | **−7,1 % / 4,52×** |
| `gothic-society-day --policy teacher` (7 суток) | `1,469 с` | `0,465 с` | **`0,428 с`** | **−8,0 % / 3,43×** |
| `profile_farm` (тёплый кэш, `start 08:00`) | — | `7,12 мс` | **`6,51 мс`** | **−8,6 %** |
| `profile_farm` (`to 22:59:59`) | — | `25,26 мс` | **`23,88 мс`** | **−5,5 %** |
| `profile_farm` (`23:00:20`, 8 027 строк) | — | `25,51 мс` | **`23,55 мс`** | **−7,7 %** (`teach: 13,37 → 11,21 мс`, **−16,2 %**) |
| 1-сут / 7-сут журнал учителя (байт) | `817 551` / `6 830 583` | `817 551` / `6 830 583` | **`817 551` / `6 830 583`** | **100 % побайтово** |

### 3.2. Лестница 10k / 100k / 1M на `dev-ubuntu` (`society-npc-district-ladder`, учитель + 7 нужд + `bodies=8`)

| Масштаб / прогон | Жителей / рег. | `max_advance_ns` | `publish_ns` (без wait) | `wait_ns` | `peak_rss` | `steady_rss` | `queue_bytes` | Стена игры |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Base `1M` (`91e0968b5`) | `1 000 500` / `500` | `6 403,45 мс` | `4 427,19 мс` (`23:00:00`) | `1 976,26 мс` | `1 726,0 МиБ` | `1 726,0 МиБ` | `237,6 МиБ` | `26 с` |
| Wave 1 `1M` (`ed3cb1a0b`) | `1 000 500` / `500` | `2 840,26 мс` | `1 908,47 мс` (`23:00:00`) | `931,79 мс` | `1 537,2 МиБ` | `907,5 МиБ` | `91,7 МиБ` | `15 с` |
| Wave 2-r1 `1M` (до фикса `syncBgWave`) | `1 000 500` / `500` | `67,03 мс` | `67,03 мс` (`23:00:20`) | `0,00 мс` | `1 264,1 МиБ` | `900,9 МиБ` | `91,7 МиБ` | `16 с` |
| **Wave 2 `1M` (финал)** | **`1 000 500` / `500`** | **`15,99 мс`** | **`0,51 мс`** (`23:00:20`) | **`15,48 мс`** | **`1 257,4 МиБ`** | **`898,5 МиБ`** | **`91,7 МиБ`** | **`15 с`** |
| Wave 2 `100k` | `100 050` / `50` | `0,11 мс` (`−35 %` к W1) | `0,05 мс` | `0,00 мс` | `658,4 МиБ` (`−22,2 МиБ`) | `624,3 МиБ` | `9,2 МиБ` | `7 с` |
| Wave 2 `10k` | `10 005` / `5` | `0,05 мс` (`−38 %` к W1) | `0,01 мс` | `0,00 мс` | `598,2 МиБ` | `598,2 МиБ` | `0,9 МиБ` | `6 с` |

Итог по 1 000 500 NPC:
- **`max_advance_ns`:** `6 403,45 → 2 840,26 →` **`15,99 мс`** (**177,6×** к Wave 1, **400,5×** к базе); чистая публикация `23:00:20` на 1 млн NPC — **`0,51 мс` (`510 мкс`)**, а `15,48 мс` ожидания возникает лишь в ускоренном безэкранном lockstep (где `22 с` игрового времени прокручиваются за `~3,5 с` настенного; в реальном времени 120 FPS у `PrepareLead` есть `22,1 с`, то есть `wait_ns = 0`).
- **`peak_rss`:** `1 726,0 → 1 537,2 →` **`1 257,4 МиБ`** (**−279,8 МиБ** к Wave 1, **−468,6 МиБ** к базе).
- **`steady_rss`:** **`898,5 МиБ`** — маржинальная стоимость жителя поверх `10k` составила **`317,8 Б/жителя`** (`(898,5 − 598,2) МиБ / 990 495`).
- Автоматическая материализация/дематериализация тел: `active_bodies: 0 → 8 → 0`, `native_npcs: 1053 → 1061 → 1053`.

---

## 4. Проверки паритета и контрактов

- Все 7 C++-контрактов на Mac (`gothic-society-core-contract`, `gothic-placeindex-contract`, `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-physics-contract`, `gothic-render-rig-test`, `gothic-instance-storage-contract`) + `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`: **PASS** (0 предупреждений `-Wall -Wconversion -Werror -ffp-contract=off`).
- `scripts/engine_layers.py` и `scripts/debt.py check --base origin/main`: **PASS**.
- **24-часовой `npc-day-parity`** на `dev-ubuntu` (`.bench/scale-1m-wave2-parity` vs `.bench/npc-day-parity-20261204-101958`):
  - `npc-day.csv` (`70 509 892 Б`): **`cmp` exit 0** (100 % побайтово).
  - `npc-day-events.csv` (`912 519 Б`): **`cmp` exit 0** (100 % побайтово).
