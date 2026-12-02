# Оптимизация `parallel_animation_ns` (`Pose`, `AnimBlend`, `mkSkeleton`, `updateLean`, `noteNpcCellChange`, `syncAttaches`)

Дата: 2026-12-02  
База: `origin/main` (`daa0d6fdf`, после PR #1972)  
Ветка: `perf/animation-pass-pose`

## 1. Цель и эталон (с числами)

После PR #1972 24-часовой прогон `npc-day-parity` на `dev-ubuntu` идёт **201.72 с** (`1.128 ms/frame`, `full = 37.58 с`, `simp = 31.07 с`, `other = 133.07 с`), а `parallel_animation_ns` (`animation_npc_pass_ns`) стал вторым по величине потребителем времени кадра во всех 4 сценариях (`FrameProfile`, Mac headless lockstep, steady-state):

- `day30` (3725 steady кадров): `parallel_animation_ns` = **24.6%** кадра (`295.2 us` медиана, `1264.23 ms` суммарно; `animation_npc_pass_ns` `244.7 us`).
- `city` (240 steady кадров): `parallel_animation_ns` = **21.8%** кадра (`799.2 us` медиана, `206.19 ms` суммарно).
- `tower` (240 steady кадров): `parallel_animation_ns` = **25.5%** кадра (`536.8 us` медиана, `188.36 ms` суммарно).
- `city_scale` (2553 NPC, 240 steady кадров): `parallel_animation_ns` = **18.7%** кадра (`2312.1 us` медиана, `587.96 ms` суммарно; `npc_anim_simplified_far2_in_ns` = `7.83 ms` суммарного CPU воркеров на кадр, `full_normal` = `129 us/NPC`).

## 2. Профилирование `WorldObjects::updateAnimation` (`sample` на Mac, `city_scale`)

По 4-секундному профилю `sample` на базе PR #1972 (5 292 сэмпла в `updateNpc` по всем потокам, 2 195 в `Npc::updateAnimation`) выделены 6 точных горячих точек:

1. **Повторные пересборки `Pose::mkSkeleton` и `pushBodyPose` внутри `Npc::updateAnimation`** — `Pose::updateLean` (`209` сэмплов, из них `200` в повторном `mkSkeleton`!), `MdlVisual::setObjMatrix` (`11` сэмплов в `city_scale`, `7` в `day30`).
   - `visual.setObjMatrix(pos, false)` вызывался до `visual.beginBodyPoseBatch()`, делая лишний `pushBodyPose()`.
   - `visual.updateLean` вызывался после `visual.updateAnimation` (который уже вызвал `pose.mkSkeleton(pos)`), и при изменении наклона (каждый идущий NPC!) `Pose::updateLean` вызывал `mkSkeleton(pos)` **второй раз** за кадр — хотя `Lean::update` вообще не читает `pose.tr[]`! Аналогично `updateFootIk` / `updateAim` / `updateGaze` / `updateFlinch` / `updateReach` каждый раз пересобирали скелет немедленно, вместо ленивого сброса перед следующим активным читателем `tr[]`.
2. **Отключённый аффинный путь в `Tempest::Matrix4x4::mul` (`NvMultMatf`) и внестрочный `mkMatrix()` в `Pose::implMkSkeleton`** — `515` сэмплов (`~400` в `NvMultMat4x4f`, `85` в `mkMatrix`), плюс `38` сэмплов в `Pose::mkBaseTranslation` (вызывавшей `rootNode()` → `mkMatrix()` ради чтения одной колонки позиции).
   - В `Tempest`'овской `NvMultMatf` (`matrix.cpp:243-248`) опечатка `a[2][3]==0.0f && a[2][3]==1.0f`, из-за чего условие всегда ложно и каждая кость каждого NPC выполняет внестрочное 64-умножение 4×4 через временный буфер вместо аффинного 3×4 (36 умножений).
3. **Холостая работа `AnimBlend::apply()` и `AnimBlend::drive()` в установившемся режиме** — `338` сэмплов (`15.4%` от `Npc::updateAnimation`), из них `307` (`91%`) вне `prepare`/`begin`.
   - `drv` хранит 80-байтовые `Driver`, хотя `prepare` читает только `seq`/`sAnim`/`out` (24 байта). На каждом кадре копируются ~4 КБ структур `Driver` и сканируются все `cur`/`drv`/`off`, даже когда ни одна кость не переключилась и нет активных смешиваний.
4. **Конкуренция за мьютекс `npcCellChangeLock` в `WorldObjects::noteNpcCellChange` между воркерами анимации** — `102` сэмпла (`54` в `updateAnimation` + `48` в `npc_visual.cpp:980`).
   - Все потоки `Workers::parallelTasks` бьются за один `std::mutex` при переходе NPC в/из отложенной анимации.
5. **Пустые `Effect::setObjMatrix` в `MdlVisual::syncAttaches()` и холостой `BowDraw::hold()`** — `~65` сэмплов в `Effect::syncAttachesSingle` + `Sound::setPosition` на пустых `pfx.view`/`hnpcVisual.view`, и `33` сэмпла в `BowDraw::hold()` (`compose(rotationOf(object), ...)` на каждом NPC, хотя `BowDraw` активен только у игрока с луком).
6. **Внестрочные `mix()` / `slerp()` и лишние `acos`/`sin` в `Pose::updateFrame` (`336` сэмплов: `166` в `slerp`, `65` в `AnimSample::mix`)**:
   - Для статичных костей (совпадающие ключи `a == b` или `t == 0`) вызывались внестрочный `slerp` с `std::acos` и 3× `std::sin`, а в `AnimSample::mix` при `t == 0` считались 4 касательные и полином Эрмита ради нулевого смещения.

## 3. План реализации (100% точная эквивалентность)

1. В `Npc::updateAnimation`: перенести `visual.beginBodyPoseBatch()` до `if(durtyTranform || walkInterval)`; обновлять `Lean` (без немедленного `mkSkeleton`) до `visual.updateAnimation` (при `!frozen && !ragdoll`), а для `FootIk`/`Aim`/`Gaze`/`Flinch`/`Reach` ввести пакетный сброс `Pose::beginSkeletonBatch()` / `flushSkeleton()` / `endSkeletonBatch()` (сбрасывается перед любым активным проходом, читающим `tr[]`, и один раз до `updateLyingVisualHeight`/`living->moveKinematic`/`endBodyPoseBatch`).
2. В `Pose::implMkSkeleton`: встроить аффинное умножение `mulAffine` / `mulSample` прямо в цикл по костям (с точным порядком операций под `-ffp-contract=off`); в `Pose::mkBaseTranslation()` читать позицию корня напрямую из `base[id].position` / `nodes[id].tr` без `mkMatrix`.
3. В `AnimBlend`: сузить `drv` до 24-байтового `PrevDriver`, добавить счётчики `dirtyDrivers`, `activeOffsets`, `drivenCount`; в `drive()` пропускать запись `cur[bone]` при совпадении `cur` и `drv`; в `apply()` при `!dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven && now >= outTime` делать только плотное копирование `last`/`out`.
4. В `WorldObjects::updateAnimation` / `noteNpcCellChange`: во время `inAnimPass` помечать `npc.npcPassCellChange = true` без блокировки `npcCellChangeLock`, выставлять бит `AnimationTail::CellChange` в `tailPlan` и сбрасывать в `npcCellChanges` на главном потоке сразу после завершения `Workers::parallelTasks`.
5. В `MdlVisual::syncAttaches()`: не вызывать `setObjMatrix` на пустых `pfx.view` и `hnpcVisual.view` (и добавить ранний выход в `Effect::setObjMatrix` для пустого эффекта); в `BowDraw::hold()`: ранний выход, если `!trackMetrics && !holding && !capture && !active && !(align>0.f) && !(weight>0.f) && !(relBack*relFade>0.f)`.
6. Перенести `mix` / `slerp` / `mkMatrix` инлайново в `animmath.h` с точными быстрыми путями `a == 0.f` / равные ключи; в `AnimSample::mix` добавить точный быстрый путь `t == 0.f`.

## 4. Критерии приёмки

- **Точный паритет:** 100% побайтовое совпадение `npc-day.csv` и `npc-day-events.csv` (`day30` и 24h `dev-ubuntu` `npc-day-parity`), совпадение `npc-scale-end.json`/`npc-scale-steady.json` и всех невременных счётчиков `FrameProfile`.
- **Контракты и остров:** `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py` (`+0`), `scripts/debt.py`, `python3 scripts/check.py run`, и **обязательный прогон острова на Ryzen** (`scripts/island.sh`, т.к. затронут слой `platform`: `pose.*`, `animblend.*`, `animmath.*`, `animsample.*`, `bowdraw.*`).
- **Измеримое ускорение:** снижение `parallel_animation_ns` / `animation_npc_pass_ns` на Mac (`day30`, `city`, `tower`, `city_scale`) и снижение `wall_s` / `other_wall` на 24h `dev-ubuntu` `npc-day-parity`.

## 5. Результаты замеров

### 5.1. Чередующийся A/B на Mac (2 прохода: `before→after→after→before`, `gothic-body-runner --game-parity --mode lockstep`)

| Сценарий | `parallel_animation_ns` (med / sum) | `animation_npc_pass_ns` (med / sum) | `npc_anim_simplified_far2_in_ns` (sum) | Паритет |
|---|---|---|---|---|
| `day30` (3726 к.) | `276.4 → 260.9 us` (**-5.6%**) / `1184.3 → 1043.6 ms` (**-11.9%**) | `231.4 → 217.0 us` (**-6.2%**) / `1000.2 → 867.1 ms` (**-13.3%**) | `167.1 → 123.7 ms` (**-26.0%**) | `npc-day.csv` (`2ffbfc2987d0ec49`) и `npc-day-events.csv` (`05b2ec40e6a58e1d`) побайтово; `0` невременных расхождений |
| `city` (241 к.) | `689.9 → 591.8 us` (**-14.2%**) / `191.2 → 161.3 ms` (**-15.6%**) | `614.4 → 521.8 us` (**-15.1%**) / `161.3 → 134.7 ms` (**-16.5%**) | `455.9 → 324.2 ms` (**-28.9%**) | `0` невременных расхождений |
| `tower` (241 к.) | `660.2 → 538.9 us` (**-18.4%**) / `196.8 → 161.2 ms` (**-18.1%**) | `562.8 → 464.3 us` (**-17.5%**) / `164.1 → 131.7 ms` (**-19.8%**) | `196.7 → 136.9 ms` (**-30.4%**) | `0` невременных расхождений |
| `city_scale` (2553 NPC, 241 к.) | `1806.3 → 1670.5 us` (**-7.5%**) / `473.3 → 462.6 ms` (**-2.3%**) | `1651.5 → 1516.8 us` (**-8.2%**) / `425.4 → 407.0 ms` (**-4.3%**) | `1814.8 → 1464.0 ms` (**-19.3%**, med **-23.6%**) | Все счётчики `npc-scale-steady.json` идентичны; `OPENGOTHIC_ANIM_TAIL_CHECK=1`: `checked=2340567 mismatched=0`; один full-tier NPC (`id=10363`) пересёк `x=25600.0` на кадр раньше из-за отсутствия FMA в `pose.cpp` (`-ffp-contract=off`) против `Tempest/matrix.cpp` на arm64 |

Дополнительно по бакетам анимации воркеров (`day30` p1): `npc_anim_simplified_far2_out_ns` **-25.3%**, `npc_anim_full_far2_out_ns` **-20.7%**, `npc_anim_full_normal_out_ns` **-28.2%**, `npc_anim_full_normal_in_ns` **-11.2%**.

### 5.2. 24-часовой `npc-day-parity` на `dev-ubuntu` (`178 759` кадров, `304 317` строк, `12 264` события)

- **Побайтовый паритет:** `npc-day.csv` (`b33fe7f9dc15f308`), `npc-day-events.csv` (`be8cefbe4093e9b7`), `0` невременных расхождений в `npc-day.json` против базы PR #1972 (`.bench/npc-day-parity-20261202-082120`).
- **Время (`.bench/npc-day-parity-20261202-103356`):** `wall_s` `201.72 → 201.42 с` (`1.128 → 1.127 ms/frame`), `other_wall` `133.07 → 131.44 с` (**-1.63 с**, `-1.2%`; при фоновом `+1.33 с` на `full+simp`).

### 5.3. Контракты, слои и самостоятельный остров

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (35 233 assertions) — зелёные.
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py check --base origin/main` (`2 → 2`, `+0`), `scripts/debt.py check --base origin/main`, `python3 scripts/check.py run` (27/27) — зелёные.
- `scripts/island.sh` на Ryzen: `island_program` `passed: true` (`835` проверок), `forbidden_paths: []`.
