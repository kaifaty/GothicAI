# `world_logic` + `parallel_animation` Wave 3 — глубокая оптимизация CPU тика NPC и анимации

**Дата:** 2026-12-04  
**Ветка:** `perf/world-logic-anim-wave3` (от `origin/main` = `8df59ee37`, после слияния PR #2027)  
**Цель:** снизить CPU-время двух оставшихся главных зон активного кадра (`world_logic` и `finish_step` / `parallel_animation` / `npc_animation_catchup`) в обычной игре при **нулевых видимых упрощениях** для игрока и **бит-точной 24-часовой эквивалентности** (`npc-day-parity`).

---

## 1. Базовая линия (PR #2027 на Ryzen 3950X, 4 сцены)

Источник: `.bench/perf-20261204T090620Z-49881/report.json` (RTX 3080, 16 ядер / 32 потока, 1080p, обычная игра).

| Сцена | `tick` (ms) | `world_logic` (ms) | `npc_full_tick` (ms / N) | `npc_simplified_tick` (ms / N) | `finish_step` (ms) | `parallel_animation` (ms) | `animation_npc_pass` (ms) | `npc_animation_catchup` (ms / caught) | `encode + submit` (ms) | **Активный CPU (ms)** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 1.016 | **0.795** | 0.391 (322) | 0.261 (721) | **0.443** | 0.362 | 0.299 | **0.041** (0.0) | 0.483 | **1.942** |
| `market-walk` | 0.989 | **0.773** | 0.361 | 0.298 | **0.532** | 0.435 | 0.358 | **0.041** (0.0) | 0.615 | **2.136** |
| `forest` | 0.897 | **0.726** | — | — | **0.500** | 0.396 | — | — | 0.470 | **1.867** |
| `combat` | 0.945 | **0.739** | 0.304 (176) | 0.315 (865) | **0.417** | 0.360 | 0.284 | **0.040** (0.0) | 0.562 | **1.924** |

Внутри `animation_npc_pass` (суммарное время воркеров на кадр):
- `npc_anim_simplified_far2_in`: `1.754–2.683 ms` (`169–208` NPC, `~10–13 µs`/NPC);
- `npc_anim_full_far2_in`: `0.369–0.685 ms` (`40–68` NPC);
- `npc_anim_full_normal_in`: `0.213–0.255 ms`;
- `npc_anim_full_normal_out`: `0.229–0.300 ms`;
- `palette_bytes`: `582–638 KB/f` (`291–318` вызовов `pushBodyPose`/кадр).

---

## 2. Найденные узкие места в коде (с точными причинами)

### A. `parallel_animation` / `animation_npc_pass` (`0.360–0.435 ms` wall, `~3.0–4.3 ms` worker CPU)

1. **Пересчёт 40 костей × ~300 NPC = ~12 000 вызовов/кадр в `Pose::updateFrame` + `AnimSample::mix` (`pose.cpp:626-678`, `animsample.cpp:130-173`):**
   - `AnimSample::mix` — out-of-line вызов через границу TU на каждую кость.
   - Полиномиальные веса Эрмита (`t2, t3, h01, h10, h11`), проверка `t==0.f` и ветвления `before!=nullptr`/`after!=nullptr` считаются **40 раз на каждого NPC**, хотя одинаковы для всех костей слоя.
   - `BowDraw::isReloadAnim(s.name)` делает сравнение строк на корневой кости каждый кадр (вместо флага `Sequence::reloadAnim`, вычисляемого при загрузке как `ownReload` и `standingAnim`).
2. **Избыточные проверки и копирования матриц в `Pose::implMkSkeleton` и `Pose::mkSkeleton` (`pose.cpp:707-734, 975-1065`):**
   - `mulSample` и `mulAffine` проверяют `isAffineMat(parent)` (4 float-сравнения) на **каждой кости** (~12 000 раз/кадр), собирают результат во временный `float r[16]` и копируют 64 байта через `dst = Matrix4x4(r)`. Если `mt` и матрицы `skeleton->nodes[i].tr` аффинны, то все производные матрицы аффинны по построению, а в топологически упорядоченном скелете (`parent < i`) можно писать прямо в буфер `tr[i]`.
   - `Pose::mkSkeleton` делает 12 out-of-line вызовов процедурных пассов (`walk.apply`, `lean.apply`, `ik.apply`, `bowDraw`, `aim`, `qhand`, `gaze`, `flinch`, `reach`), большинство из которых у стоящих и дальних NPC неактивны и немедленно возвращаются.
3. **`Lean::update` + `LeanAccel::step` на каждом стоящем NPC (`lean.cpp:103-164`, `leanaccel.cpp:36-42`, `mdlvisual_pose.cpp:85-117`):**
   - Для каждого стоящего NPC (`in.grounded == true, in.active == false`) каждый кадр вызываются `std::cos(a)`, `std::sin(a)`, `2× std::sqrt` и **5× `std::exp()`** (`SpeedLag`, `LeanAccel::SpeedLag`, `LeanAccel::AccelLag`, `roll`, `pitch`), даже когда позиция не изменилась и скорость/наклон уже затухли.
   - Из-за экспоненциального затухания в float `speed` и `accel` никогда не достигают точного `0.f` (уходят в денормалы), поэтому быстрый выход не срабатывает.
   - Точный snap суб-пороговых значений (`< 1e-3` см/с, `< 1e-2` см/с² — в 20 000 раз ниже мёртвой зоны `Dead = 200 см/с²`) и `Lean::isSettledAt(pos)` в `MdlVisual::updateLean` убирают все трансцендентные вызовы для установившихся стоящих NPC.
4. **Избыточные тригонометрия, строковые поиски и обходы в `MdlVisual::updateAnimation` / `updateReach` / `updateQuiver` (`mdlvisual.cpp:1101-1165`, `mdlvisual_pose.cpp:422-481`, `mdlvisual_quiver.cpp:304-335`):**
   - `MdlVisual::updateReach` считает `std::cos(yaw)` и `std::sin(yaw)` каждый кадр до проверки, активны ли `wall.hands`, боевой клиренс у стены или сам `rc.isActive()`.
   - `MdlVisual::updateAnimation` каждый кадр конструирует `VisualAnimationPfx` и считает `world.isInPfxRange(pos3)` даже при `pose.hasAnimPfx() == false`, вызывает `world.isInSfxRange(pos3)` + `pose.processSfx()` даже при отсутствии SFX/GFX-событий в активных слоях, вызывает `solver.update(tickCount)` даже без оверлеев и `pose.setHalt(...)` даже при `halt == 0 && !pose.hasHalt()`.
   - `MdlVisual::updateQuiver` на каждом лучнике с колчаном делает до 4 строковых поисков `npc.animProgress("T_MOVE_2_BOWMOVE" / ...)` по слоям позы каждый кадр, даже когда в позе нет переходов (`!pose.hasAnimTransitions()`).

### B. `npc_animation_catchup` (`0.040–0.041 ms` каждый кадр при `0.0` догнанным позам)

5. **Повторное копирование `cachedLatePoses` и перепроверка неизменённого вида в `WorldObjects::catchUpAnimation` (`worldobjects.cpp:1471-1561`, `worldobjects_walk.cpp:227-281`):**
   - `collectLatePoses` каждый кадр копирует `latePoses = cachedLatePoses`, даже если никто из кандидатов не проходит `needsPose`.
   - Когда камера и герой не изменились с момента последнего прохода `updateAnimation`/`catchUpAnimation`, нет грязных ячеек (`npcCellChanges.empty() && !npcCellsDirty`) и никто не просыпался (`!societyPoseWakePending && !npcBodyCandidatesDirty && !npcDispatchDirty`), повторный обход всех `npcBodyCandidatesOrder` (`bodyNeedsSimulation`) и всех кандидатов `cachedLatePoses` (`needsPose`) даёт гарантированно пустой результат.

### C. `world_logic` (`npc_full_tick = 0.304–0.391 ms`, `npc_simplified_tick = 0.261–0.315 ms`)

6. **Повторяющиеся линейные обходы `Pose::lay` (15–25× на NPC за кадр) (`pose.h`, `pose.cpp`):**
   - `Pose::bodyState()`, `Pose::hasState(...)`, `Pose::isAttackAnim()`, `Pose::isStanding()`, `Pose::isIdle()`, `Pose::hasAnimSfx()` выполняют out-of-line цикл по `lay` многократно в течение одного тика (`usesSimplifiedMovement`, `MoveAlgo::implTick`, `tickBumpSignal`, `MdlVisual::updateGaze/Lean/Aim`, `Npc::tick`).
   - При этом `Pose::lay` обычно содержит 1–2 слоя и меняется редко (примерно раз в секунду). Кэширование сводки слоёв (`cachedBodyState`, `hasSfx`, битовая маска состояний и флагов `isAttackAnim`/`isStanding`/`isIdle`) при каждом изменении `lay` превращает эти запросы в O(1) inline-геттеры с 100% математической эквивалентностью.
7. **Дублирующие вызовы в `WorldObjects::tickNpcs`, `Npc::tick`, `Npc::implGoTo` и `MoveAlgo::wallStop`:**
   - `WorldObjects::tickNpcs` (`worldobjects_npctick.cpp:452-507`) повторно вызывает `nativeCombatMovement()`, `nativeMobsiApproach()`, `graphMovementFallback()` (включая отложенных NPC, у которых состояние не менялось!) и повторно зовёт `usesSimplifiedMovement()` поверх уже вычисленных флагов.
   - `Npc::implGoTo(uint64_t dt)` (`npc_movement.cpp:404-460`) для всех стоящих NPC (`go2.empty()`) зовёт `usesSimplifiedMovement()` + `nativeBodyAction()` (обходы слоёв + `isNpcInDialog` + поиск idle-клипов), чтобы на следующей строке вернуться с `false`. Быстрый выход при `go2.empty() && pendingSimpleGoTo()==nullptr` (после сохранения точной семантики `refreshSimpleGoTo`) полностью убирает эту работу у ~85% NPC.
   - `Npc::tick` (`npc.cpp:1238-1248, 1331-1338`) вызывает `nextAiAction(aiQueueOverlay, dt)` даже при пустом `aiQueueOverlay`, `tickRegen` при нулевой регенерации и `implAttack` при `currentTarget==nullptr && !meleeParadeTiming && !meleeAiDodgeTiming`.
   - `MoveAlgo::wallStop` (`movealgo_bump.cpp:295`) считает `std::hypot` для каждого Full NPC каждый кадр, хотя `wallStop` работает только для игрока (`npc.isPlayer()`).

---

## 3. План реализации (Wave 3)

1. **`Pose` кэш сводки слоёв + `Animation::Sequence::reloadAnim` + `hasSfx`** (`animation.h/.cpp`, `pose.h/.cpp`):
   - Вычислить `reloadAnim` при загрузке `Sequence`.
   - Добавить `updateLayerCache()` во всех точках мутации `Pose::lay` / `Layer::bs`: кэшировать `cachedBodyState`, `hasSfx`, `cachedStanding`, `cachedAttackAnim`, `cachedIdle`, быструю битовую маску часто проверяемых `BodyState` (`BS_MOBINTERACT`, `BS_CLIMB`, `BS_HIT`, `BS_PARADE`).
   - Сделать `bodyState()`, `isAttackAnim()`, `isStanding()`, `isIdle()`, `hasAnimSfx()`, `hasAnimPfx()`, `hasHalt()` быстрыми inline-геттерами.
2. **Векторно-дружественный пакетный `AnimSample::mixBatch` и прямой `Pose::implMkSkeleton`** (`animsample.h/.cpp`, `pose.cpp`):
   - Вынести расчёт `h01, h10, h11` и цикл по `idSize` костям в единый вызов `AnimSample::sampleFrame(...)` (без 12 000 вызовов через границу TU, без повторного расчёта полиномов и проверок `before/after`).
   - В `Pose::implMkSkeleton`: проверить аффинность `mt` (и флага `skeleton->nodesAffine`, вычисленного один раз при загрузке скелета) один раз до цикла; писать результат прямо в `tr[i]` без промежуточного `float r[16]` и копии 64 байт.
   - В `Pose::mkSkeleton`: добавить inline-проверки активности перед out-of-line вызовами неактивных процедурных IK-пассов.
3. **Быстрый выход для стоящих NPC в `Lean` / `LeanAccel` / `MdlVisual`** (`lean.h/.cpp`, `leanaccel.cpp`, `mdlvisual.cpp`, `mdlvisual_pose.cpp`, `mdlvisual_quiver.cpp`):
   - Snap суб-пороговых `speed` и `accel` в `LeanAccel::step` и `Lean::update` + `Lean::isSettledAt(pos)` в `MdlVisual::updateLean`.
   - Ранний выход в `MdlVisual::updateReach` до `cos/sin`.
   - Гарды `hasAnimPfx()`, `hasAnimSfx()`, `solver.hasAnyOverlay()`, `halt>0 || pose.hasHalt()` в `MdlVisual::updateAnimation` и `hasAnimTransitions()` в `MdlVisual::updateQuiver`.
4. **Устранение холостой работы `catchUpAnimation`** (`worldobjects.h/.cpp`, `worldobjects_walk.cpp`):
   - Убрать копирование `latePoses = cachedLatePoses` — читать `cachedLatePoses` по константной ссылке и складывать в `latePoses` только реально проходящие `needsPose`.
   - Кэшировать последний проверенный `(view, heroPos)` для `npcBodyCandidatesOrder` и для пустого результата `catchUpAnimation` (с полной инвалидацией при любом изменении ячеек, списка кандидатов, пробуждении Society или смене вида/позиции героя).
5. **Снижение накладных расходов `world_logic`** (`worldobjects_npctick.cpp`, `npc.cpp`, `npc_movement.cpp`, `movealgo_bump.cpp`):
   - Убрать дублирующие вызовы `nativeCombatMovement` / `nativeMobsiApproach` / `graphMovementFallback` / `usesSimplifiedMovement` в `WorldObjects::tickNpcs`.
   - Быстрый выход в `Npc::implGoTo(dt)` при `go2.empty() && pendingSimpleGoTo()==nullptr`.
   - Гарды `aiQueueOverlay.size()!=0`, `chg!=0` в `Npc::tick` и `!npc.isPlayer() && !wallStopping` в `MoveAlgo::wallStop`.

---

## 4. Критерии приёмки

- **Сборка и контракты macOS:** `Gothic2Notr`, `gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-cloth-contract`, `gothic-instance-storage-contract`, `engine-platform-link`, `engine-rpg-link` — все зелёные.
- **24-часовой паритет симуляции:** `npc-day-parity` (100% совпадение, 0 расхождений) на безэкранном раннере (`dev-ubuntu` / `ryzen`).
- **Стражи репозитория:** `engine_layers.py check --base origin/main` (+0), `debt.py check --base origin/main` (PASS), `check.py run --all` (PASS), `commit_identity.py check --base origin/main` (PASS).
- **Бенчмарк Ryzen 3950X (4 сцены):** `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` — ощутимое ускорение `world_logic`, `parallel_animation`, `npc_animation_catchup` и суммарного активного CPU без регрессий в остальных зонах и при нулевой деградации картинки.

---

## 5. Результаты замеров

### 5.1. Итерации и правки по данным замеров

- **Раунд 1** (`.bench/perf-20261204T095744Z-43424`): `world_logic` и `tick` сразу ускорились во всех 4 сценах (`tick −3.8%..−7.5%`, `npc_simplified_tick −8.9%..−13.1%`), но:
  1. двухпроходный `AnimSample::mixBatch` (4 шаблонных инстанциации + повторный проход по `raw[idx]`) ухудшил `npc_anim_simplified_far2_in` на `+5.6%..+8.9%`;
  2. допуск `2e-6f` в `normalizeQuat` дал сдвиг рэгдолла убитой `YGIANT_RAT#3` на `0.4 см` в 24-часовом `npc-day.csv`;
  3. проверка `!npcCellChanges.empty()` в `catchUpAnimation` срабатывала каждый кадр из-за `drainPassCellChange` самого `updateAnimation`.
- **Раунд 2 (итоговый)** (`.bench/perf-20261204T102105Z-87997`, `npc-day-parity-20261204-132035`):
  1. вернули точный `normalizeQuat` и заменили двухпроходный `mixBatch` на однопроходный inline `AnimSample::mixWeighted` с предрасчитанными весами Эрмита `AnimSample::Weights`, убрали дублирование цикла в `Pose::implMkSkeleton` и добавили inline-гарды `needsApply`/`needsHold`/`needsFinish` в `Pose::mkSkeleton` (`Aim`, `BowDraw`, `Reach`, `Lean`, `QuiverHand`, `Flinch`);
  2. перевели проверку изменений ячеек в `catchUpAnimation` на `npcCellChangeSeq != lastAnimPassCellSeq` и флаг `bodyCheckDirty` в `updateNpcCell`.

### 5.2. 24-часовой паритет симуляции (`npc-day-parity`, `dev-ubuntu`, безэкранный lockstep)

- Время прогона: `205 с → 191 с` (**`−6.8%`**).
- `npc-day.csv` (**304 318 строк**, 1053 NPC за полные 24 игровых часа): **100% побитовое совпадение** с базой `origin/main` (`cmp` exit 0).
- `npc-day-events.csv`: **100% побитовое совпадение** (`cmp` exit 0).

### 5.3. Замеры на Ryzen 3950X (4 сцены, RTX 3080, 1080p)

База PR #2027: `.bench/perf-20261204T090620Z-49881/report.json`  
Исходная база серии: `.bench/perf-20261203T083255Z-95104/report.json`  
Итоговый прогон Wave 3: `.bench/perf-20261204T102105Z-87997/report.json`

| Сцена | `tick` (ms) | `world_logic` (ms) | `npc_simplified_tick` (ms) | `finish_step` (ms) | `parallel_animation` (ms) | `animation_npc_pass` (ms) | `tick + finish_step` (ms) | **Активный CPU vs PR #2027 (ms)** | **Активный CPU vs исходной базы (ms)** |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | `1.016 → 0.966` (**`−4.9%`**) | `0.795 → 0.753` (**`−5.2%`**) | `0.261 → 0.238` (**`−8.8%`**) | `0.443 → 0.440` (`−0.6%`) | `0.362 → 0.355` (**`−2.0%`**) | `0.299 → 0.292` (**`−2.3%`**) | `1.459 → 1.406` (**`−3.6%`**) | `2.579 → 2.570` (`−0.4%`) | `3.734 → 2.570` (**`−31.2%`**) |
| `market-walk` | `0.989 → 0.948` (**`−4.2%`**) | `0.773 → 0.735` (**`−4.9%`**) | `0.298 → 0.262` (**`−12.0%`**) | `0.532 → 0.511` (**`−4.0%`**) | `0.435 → 0.415` (**`−4.6%`**) | `0.358 → 0.341` (**`−4.8%`**) | `1.521 → 1.459` (**`−4.1%`**) | `2.600 → 2.545` (**`−2.1%`**) | `3.632 → 2.545` (**`−29.9%`**) |
| `forest` | `0.897 → 0.801` (**`−10.6%`**) | `0.726 → 0.642` (**`−11.6%`**) | `0.306 → 0.261` (**`−14.7%`**) | `0.500 → 0.461` (**`−7.7%`**) | `0.396 → 0.360` (**`−8.9%`**) | `0.346 → 0.314` (**`−9.3%`**) | `1.397 → 1.262` (**`−9.7%`**) | `2.491 → 2.311` (**`−7.2%`**) | `3.433 → 2.311` (**`−32.7%`**) |
| `combat` | `0.945 → 0.852` (**`−9.9%`**) | `0.739 → 0.665` (**`−10.0%`**) | `0.315 → 0.258` (**`−18.2%`**) | `0.417 → 0.396` (**`−4.9%`**) | `0.360 → 0.345` (**`−4.2%`**) | `0.284 → 0.275` (**`−3.2%`**) | `1.362 → 1.248` (**`−8.4%`**) | `2.283 → 2.147` (**`−6.0%`**) | `3.445 → 2.147` (**`−37.7%`**) |

Суммарное воркерное время анимации (внутри `animation_npc_pass`):
- `npc_anim_simplified_far2_in`: `−1.5%` (`market`), `−3.8%` (`market-walk`), `−13.4%` (`forest`), `−5.9%` (`combat`);
- `npc_anim_full_far2_in`: `−5.0%` (`market`), `−5.5%` (`market-walk`), `−16.3%` (`forest`);
- `npc_anim_full_normal_in`: `−1.3%` (`market`), `−7.4%` (`market-walk`), `−6.9%` (`forest`);
- `npc_anim_full_far2_out`: `−9.6%` (`market`), `−8.4%` (`market-walk`), `−7.9%` (`forest`), `−16.1%` (`combat`).

Примечание по `npc_animation_catchup` (`0.037–0.045 ms`, `−7.2%..−8.2%` в `forest`/`combat`): в сценах Хориниса `animLodPinned` часто непуст из-за фоновых стычек монстров вдали, поэтому скан `npcBodyCandidatesOrder` всё равно запускается. В следующей волне можно проверять пересечение `animLodPinned` с `npcBodyCandidates` вместо `!animLodPinned.empty()`.

### 5.4. Проверки и контракты

- Сборка macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`) — зелёная.
- Контракты C++ (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-cloth-contract`, `gothic-instance-storage-contract`, `gothic-physics-contract`) — все зелёные.
- Стражи: `engine_layers.py check --base origin/main` (+0), `debt.py check --base origin/main` (PASS), `check.py run --all` (21/21 PASS), `commit_identity.py check --base origin/main` (PASS).
