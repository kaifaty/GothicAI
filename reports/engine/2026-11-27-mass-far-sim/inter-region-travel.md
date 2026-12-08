# Межрегиональные путешествия жителей в `ResidentDistrict`

30 ноября 2026. После [достижения 1 000 500 жителей в 1440p](million-at-120.md#лестница-10k--100k--1m-и-оконные-120-fps-на-ryzen) каждый регион в `ResidentDistrict` считается как независимый `Society::Sim` (единица параллелизма для `PrepPool` и `bgWave`). Это не должно запрещать жителям свободно перемещаться между регионами: торговец, паломник, курьер или беженец с постоянным ID обязан проходить из города в другой регион, по пути пользоваться реальными тавернами/кроватями транзитных регионов и при желании возвращаться домой.

## 1. Эталон и числа

| Параметр | Ориентир |
|---|---|
| Поток миграции | 0,1–1 % населения в игровой час (~1 000–10 000 пересечений границ в час на 1M = 0,3–3 миграции в игровую секунду). |
| Память на стабильный ID | **0 Б** для не переезжавших жителей (базовый диапазон региона) + разреженная таблица `moved` (~24 Б только на сменивших регион). |
| Память на активного гостя | **~225 Б** (профиль `Guest` ~72 Б + SoA-слот `State` ~153 Б); **0 Б**, если гостей в регионе нет. Слоты освободившихся гостей переиспользуются (`freeGuests`). |
| Цена барьера `flushBorders()` | **≤ 0,10 мс** на главном потоке: проверяются только активные путешественники (`activeJourneys`) и очередь в пути (`inTransit`), без обхода миллиона жителей. |
| Детерминизм и брони | Переходы применяются в строгом порядке `(t_cross, residentId)`: два прогона и загрузка сейва посреди пути дают один и тот же результат. При уходе из региона A брони освобождаются немедленно; в регионе B гость честно участвует в `PlaceIndex` региона B. |
| Бесшовность рядом с героем | Если житель уже материализован в нативное тело (≤ 60 м), граница его не телепортирует — он продолжает идти живым телом; при уходе героя (> 75 м) `dematerializeResident` возвращает его в актуальный регион. |

## 2. Как это решают другие и главные ловушки

В многорегиональных DES-симуляциях (Dwarf Fortress, Mount & Blade, распределённые клеточные движки) независимые регионы обмениваются агентами через **outbox/inbox на редком барьере** с детерминированной сортировкой:

1. **Ловушка позиционного ID.** Если ID = `regionOffset + localSlot`, переезд меняет ID жителя, ломая `bodies`, `overrides`, квесты, диалоги и сейвы. *Решение:* `ResidentId` неизменен на всё время жизни; текущее положение `(regionIdx, localSlot)` для переехавших хранится в разреженной таблице `residentLoc` (а для не переезжавших совпадает с домашним `homeLocate(id)`).
2. **Ловушка неизменяемого `const World`.** Шаблон `WorldTemplate` (`const Society::World`) разделяется между десятками/сотнями регионов — мутировать `w.npcs` при приходе гостя нельзя. *Решение:* статические свойства нативных жителей (`slot < w.npcs.size()`) читаются из `w`, а приезжих (`slot >= w.npcs.size()`) — из `State::guests[slot - w.npcs.size()]` в самом `Sim`, через единые короткие хелперы (`npcWalk`, `npcGuild`, `npcPerson`, `npcHasNeeds`, `npcIsDecider`, `npcNeedActive`, `npcBaseDecay`).
3. **Ловушка утечки слотов и «двойников».** При возврате жителя домой (`A → B → A`) нельзя заводить ему второй гостевой слот в родном регионе A. *Решение:* при уходе из домашнего региона родной слот переводится в `NeedInactive` (выбывший), а при возврате домой `Society::returnHome()` пробуждает его исходный родной слот с обновлёнными нуждами и возвращает к родному распорядку. Гостевые слоты при уходе из чужого региона складываются в `freeGuests` и переиспользуются.
4. **Ловушка `PrepareLead`.** Если регион B уже начал готовить массовую смену в `PrepPool`, а в него прибыл путешественник, фоновый снимок B не знает о госте. *Решение:* `importTraveler` / `exportTraveler` сбрасывают `prepared`/`readyNext` только у затронутого региона (как уже делает `dematerializeResident`).

## 3. Что умеют наши ядро и движок — и пробелы

| Компонент | Что уже есть | Пробел, который закрываем |
|---|---|---|
| `society-core` (`State`, `Sim`) | Плоские SoA-массивы `153 Б/жит.`, `syncActor`, `SharedCaches` + L1, чекпоинт v2. | Индексация `w.npcs.*` жёстко предполагает `slot < w.npcs.size()`. Нет `guests`/`freeGuests`, `exportTraveler`, `importTraveler`, `returnHome`, `setTravelGoal`. |
| `ResidentDistrict` | Многорегиональность (`society-regions` v1), `PrepPool`, `bgWave`, двусторонние тела, сейв v5. | `locate(id)` жёстко считает `idOffset + localId`. Манифест v1 не описывает `name` и стыки `links`. Нет макро-графа, `activeJourneys`, `inTransit`, `flushBorders`. |
| Стенд (`testbench_society_export.cpp`) | `society status`, `society resident`, `society nearby`, `society bodies`. | Нет команды запуска межрегионального перехода (`society travel <id> <region> [point]`) и поля `region` в `society resident`. |

## 4. План реализации и приёмка

1. **Ядро `society-core`** ([`society.h`](../../../OpenGothic/common/society/society.h), [`core.h`](../../../OpenGothic/common/society/core.h), [`sim.cpp`](../../../OpenGothic/common/society/sim.cpp), [`decide.cpp`](../../../OpenGothic/common/society/decide.cpp), [`snapshot.cpp`](../../../OpenGothic/common/society/snapshot.cpp)):
   - `State::guests` + `State::freeGuests` (0 Б, когда гостей нет), единые хелперы доступа к профилю слота (нативный vs гость).
   - `Society::setTravelGoal(Sim&, uint32_t slot, uint32_t point)` — направить жителя к пограничной точке или цели в текущем регионе (с освобождением старой брони и ходьбой по графу).
   - `Society::exportTraveler(Sim&, uint32_t slot) -> Traveler` — снять нужды на `now`, освободить брони, деактивировать слот (гостевой слот вернуть в `freeGuests`).
   - `Society::importTraveler(Sim&, const Traveler&) -> uint32_t slot` — выделить/переиспользовать гостевой слот в целевом регионе, перенести нужды и запустить движение к `goalPoint` с полным участием в решениях/бронях целевого региона.
   - `Society::returnHome(Sim&, uint32_t nativeSlot, uint32_t entryPoint, const Traveler&)` — вернуть родного жителя в его исходный слот без дублей.
   - Чекпоинт `Society::serialize` v3 (читает v1–v2 без изменений; при `guests.empty()` — без лишних байт).
2. **Район `ResidentDistrict`** ([`residentdistrict.h`](../../../OpenGothic/common/world/residentdistrict.h), [`residentdistrict.cpp`](../../../OpenGothic/common/world/residentdistrict.cpp)):
   - Манифест `society-regions` v2 (`name` у регионов + `links: [{from, from_point, to, to_point, transit_sec, bidirectional}]`; v1 работает как раньше).
   - Стабильный `ResidentId` с разреженной таблицей переехавших `migrated` (`residentId -> {regionIdx, localSlot}`) и обратной картой гостевых слотов `guestResidentId` в регионе; `locate(id)` и `homeLocate(id)`.
   - Макро-маршрутизатор (`shortestPathRegions`), `travel(id, targetRegion, targetPoint)`, `activeJourneys`, `inTransit`, детерминированный `flushBorders(now)`.
   - Сейв `ResidentDistrict` v6 (читает v1–v5), сохраняющий `regionNames`, `links`, `migrated`, `activeJourneys`, `inTransit`.
   - Бесшовная работа с телами: материализованное тело не телепортируется при достижении границы и корректно синхронизируется при дематериализации.
3. **Приёмка:**
   - В `gothic-society-core-contract`: экспорт жителя с нуждой из `Sim A` → импорт в `Sim B` (проверка сохранности уровней нужд, движения, участия в `PlaceIndex` и решениях учителя в `B`) → возврат `returnHome` в `Sim A` (проверка переиспользования `freeGuests`, отсутствия дублей) + сериализация/десериализация чекпоинта v3 с активными гостями.
   - В `gothic-body-runner` (2–3 региона с `links`, `society-regions` v2): житель `id` идёт `A → B → C → A`, сохранение посреди транзита (`IN_TRANSIT`) и после прибытия в `B`, загрузка v6 с совпадением `region`, `key`, координат и маршрута, а также материализация/дематериализация гостя в регионе `B` с `society bodies 8`.

## 5. Результаты реализации и проверки (2026-11-30)

1. **`gothic-society-core-contract`** (с новым модулем [`society_travel_contract.cpp`](../../../OpenGothic/tests/society_travel_contract.cpp)): **пройден на 100%** (включая все прежние контракты Хориниса):
   - `A → B`: житель `T1` по `setTravelGoal` дошёл до `BORDER_A`, экспортировался (`exportTraveler`, родной слот перешёл в `NeedInactive`), импортировался гостем в `Sim B` (`importTraveler`), где учитель выбрал реальную кровать `BED_B` через `PlaceIndex` и восстановил сон (`0.197 → 0.733`).
   - Чекпоинт `Society::serialize` **v3** (с активным гостем в `B` и `travelGoals` + выбывшим родным слотом в `A`): 2 часа симуляции после восстановления совпали байт-в-байт по `place`, `mode`, `state` и `needLevel`.
   - `B → A`: экспорт гостя снял бронь `BED_B` (`objectUse[0] == 0`) и положил слот в `freeGuests`; следующий гость переиспользовал тот же слот (`guests.size() == 1`); `returnHome` разбудил родной слот в `A` без дубликата (`guests.empty()`) с перенесённым сном, и житель вернулся по родному распорядку в `HOME_A`.
2. **Игровой прогон `gothic-body-runner` (lockstep, `NEWWORLD.ZEN`, 3 региона `farm_a ↔ farm_b ↔ farm_c`, 6 003 жителя, учитель + 7 нужд):**
   - `society travel 0 farm_c NW_CITY_WAY_TO_SHIP_FISCHER_02` запустил 2-хоповый маршрут `farm_a → farm_b` (`transit_sec: 120`) → `farm_c` (`transit_sec: 180`).
   - Посреди первого перехода (`now=29017`, `depart=28933`, `arrive=29053`): `society resident 0` выдал `region: "farm_b"`, `in_transit: true`, `state: "IN_TRANSIT"`, `in_transit: 1` в `society status`.
   - **Сохранение и загрузка v6 посреди транзита** (`session-travel-mid.sav`, загрузка без `OPENGOTHIC_SOCIETY_DISTRICT`): после продолжения на 65 реальных секунд житель `0` (`a:BAU_904_BAUER#0`) прибыл в `farm_c` в ту же секунду (`began: 29481`) и те же координаты (`[-8559.900391, -275.172302, -5758.299805]`), что и в непрерывном прогоне без сейва (`migrations: 2`, `in_transit: 0`).
   - **Материализация и дематериализация гостя в `farm_c`:** при приближении героя к `NW_CITY_WAY_TO_SHIP_FISCHER_02` с `society bodies 8` `society nearby` нашёл гостя (`nearest: 0`), пул поднял тела (`active_bodies: 8`, `native_npcs: 1053 → 1061`), а после ухода к башне Ксардаса вернул все тела назад (`active_bodies: 0`, `materialized: 8`, `dematerialized: 8`, `native_npcs: 1053`).
   - **Возврат домой (`society travel 0 farm_a`):** прошёл обратно `farm_c → farm_b → farm_a` (`migrations: 4`, `in_transit: 0`), вернулся в родной слот `farm_a` и сам пошёл по родному распорядку к `NW_BIGFARM_KITCHEN_09`.
3. **Ограды репозитория:** `scripts/debt.py check --base origin/main` — чисто; `scripts/engine_layers.py check --base origin/main` — 0 новых нарушений; `scripts/check.py run` — 51 тест пройден.
