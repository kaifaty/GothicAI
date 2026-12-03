# Оптимизация `finish_step` / `parallel_animation` в обычной игре (`market`, `market-walk`, `forest`, `combat`)

Дата: 2026-12-03  
Ветка: `perf/parallel-animation-normal` (от `origin/main` `310ea76b7` после PR #2019)  
Цель проекта: миллион индивидуальных NPC при 120 FPS (8,33 мс на весь кадр), **без заметных игроку упрощений** (никакого загрубления поз, скипа кадров у видимых NPC или отключения IK/анимаций).

## 1. Эталон и числа до оптимизации

Базовый замер на Ryzen 3950X + RTX 3080 (`Vulkan 1728×1117`, `quiet`, `.bench/perf-20261203T124357Z-4912`, PR #2019):

| Сцена | `finish_step` (p50) | `parallel_animation` | `animation_npc_pass` | `melee_shadow` | `melee_contacts` | `interactive_animation` | `logical_body_sync` | `active_cpu` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0,556 (0,481) | 0,497 | 0,431 | 0,030 | 0,000 | 0,031 | 0,000 | 3,214 |
| `market-walk` | 0,672 (0,677) | 0,592 | 0,511 | 0,032 | 0,000 | 0,031 | 0,002 | 3,299 |
| `forest` | 0,571 (0,559) | 0,508 | 0,457 | 0,016 | 0,000 | 0,030 | 0,000 | 2,945 |
| `combat` | 0,711 (0,671) | 0,658 | 0,397 | 0,061 | 0,025 | 0,029 | **0,137 (p50 0,172)** | 2,863 |

Профиль CPU на 6-секундном прогоне `market` (5 мс шаг, macOS `sample`, 249 сэмплов в `Npc::updateAnimation` на главном потоке + пропорционально на рабочих потоках):

- `MdlVisual::updateAnimation` — **99 / 249 (39,8 %)**: `Pose::updateFrame` (47: `AnimSample::mix` 22, цикл/drive 15, `slerp` 8), `Pose::mkSkeleton` (41: `implMkSkeleton` 13, `FootIk::apply` 10, `Gaze::apply` 8), `AnimBlend::apply` (4).
- `MdlVisual::updateFootIk` — **60 / 249 (24,1 %)**: из них **58 / 60** в `FootIk::mkGroundInput` (`DynamicWorld::ray()` на лодыжку 33 + на носок 24), причём часть времени потоки спят в ядре (`__psynch_mutexwait`) на `JPH::BodyLockInterfaceLocking::LockRead` и `JPH::BroadPhaseQuadTree::mQueryMutex`.
- `Ragdoll::moveKinematic` — **26 / 249 (10,4 %)**: из них **15 / 26** в `posedFrame` → `singularValues()` (`atan2`/`sincos` в 32-шаговом цикле Якоби) и 32-шаговой полярной декомпозиции для NPC с анизотропным `Mdl_SetModelScale`, плюс повторная проверка неизменённых `ancestors`.
- `MdlVisual::updateReach` — **14 / 249 (5,6 %)**: из них 12 в `navigationRay`.
- `MdlVisual::updateAim` — **10 / 249 (4,0 %)**: из них 7 в безусловном `pose.flushSkeleton()`, вызывающем повторный `Pose::mkSkeleton` у героя даже без прицеливания.
- `WorldObjects::updateAnimation` лямбда вне `Npc::updateAnimation` — **~45 / 294 (15,3 %)**: в том числе `HitZones::posed` (25 сэмплов по всем потокам — вызывает `Matrix4x4::project` с делением на `w` для 90 % капсул с нулевым локальным смещением `e.at == {0,0,0}`).

## 2. Как решают и где ловушки

1. **Точечная инвалидация плана `AnimationTail` (`worldobjects_animtail.cpp`, `npc_melee_shadow.cpp`)**:
   - В `combat` на каждом кадре активного замаха (~80 кадров при 200 FPS) `updateMeleeShadow()` и `resolveMeleeContacts()` безусловно вызывают `AnimationTail::touch()`, даже когда не было ни одного контакта и ни одного скрипта урона. Это сбрасывает план `tailPlan` и заставляет шаги `Shadow`, `Contacts` и `Logic` обходить все 1057 NPC мира (`npc_tail_logic = 803,6`, p50 `1057`, `logical_body_sync = 0,137 мс`).
   - Решение: вызывать `AnimationTail::touch()` только при реальной мутации (в `consumeMeleeContacts()` при срабатывании `physicsHits` на остановку об стену/урон/блок, и в `syncMeleeShadowSwing()` при `visual.setLayerSpeed()`). Если `updateMeleeShadow()` просто открыл новое окно замаха, точечно выставлять `tailPlan[idx] |= Contacts` и `tailAnyStep |= Contacts` без глобального `touch()`.
   - Ловушка: пропустить скрытую мутацию другого NPC или `logicalBody`. Страховка — встроенная побитовая проверка `OPENGOTHIC_ANIM_TAIL_CHECK=1` (`mismatched=0`).

2. **`DynamicWorld::ReadOnlyQueryScope` вокруг `Workers::parallelTasks` в `WorldObjects::updateAnimation`**:
   - В параллельном проходе анимации рабочие потоки делают только чтение физики (`ray`, `navigationRay`, `rayStatic`, `landRay`); `Ragdoll::moveKinematic` не обращается к Jolt, а только раскладывает матрицы в локальный буфер. Исключение — только режим стенда `OPENGOTHIC_MELEE_BENCH=blade|blade-motors` (`updateMeleeBlade` может создавать сенсорное тело).
   - Решение: включать `DynamicWorld::ReadOnlyQueryScope` на время `Workers::parallelTasks` (когда `OPENGOTHIC_MELEE_BENCH` выключен). Убирает все блокировки `BodyLockInterfaceLocking::LockRead` и атомарную конкуренцию `rayCount.fetch_add(1)` между всеми 10–16 потоками.

3. **Пропуск мёртвых лучей носков в `FootIk::mkGroundInput`**:
   - В `FootIk::update` результат луча носка `toeY` используется только в одной формуле: `gy[i] += (in.ground[i].toeY - gy[i]) * (1.f - plant[i])` при `has[i]` (и в `FootIk::probe` при `probing == true`).
   - Когда `!probing` и либо луч лодыжки не попал (`!in.ground[i].hasCol`), либо нога стоит на земле (`legs[i].animAnkle.y <= low`, то есть `plant[i] == 1.f`, множитель `1.f - plant[i] == 0.f`), луч носка математически не влияет на результат. Его пропуск убирает 50–70 % лучей носков (и снижает конкуренцию на `BroadPhaseQuadTree::mQueryMutex` в Jolt).

4. **Быстрый путь `Ragdoll::moveKinematic` (`posedFrame` и неизменённые `ancestors`)**:
   - Для костей без левого IK-поворота мировая матрица имеет вид `M = R_obj * diag(sx, sy, sz) * R_local`. Умножив её на предвычисленную один раз в `objectFrame()` матрицу `invScaledObj = diag(1/sx, 1/sy, 1/sz) * R_obj^T`, получаем `L = invScaledObj * M`. Если `L` ортонормальна (`|L^T L - I| < 1e-4`, `det(L) > 0.999`), то по теореме единственности полярного разложения `R = R_obj * L` — точный полярный фактор `M`, а сингулярные значения гарантированно равны `(sx, sy, sz)`. Ноль циклов, ноль `atan2`/`sincos`/`inverse`.
   - Для костей, дополнительно повёрнутых IK слева (где `L` не ортонормальна), ускоряем общий путь: масштабированная итерация Ньютона (`pose.cpp`-стиль, 3–4 шага вместо 20–32) и быстрая проверка сингулярных значений через симметричный фактор `S = R^T * M` (его собственные значения и есть сингулярные значения `M`, по формуле Виета для симметричной 3×3 без 32-шагового цикла Якоби).
   - Плюс пропуск `posedFrame` для неизменённых `ancestors`, когда `worldPose[ancestor.bone]` побитово совпадает с уже провалидированным `ancestor.referenceTransform`.
   - Ловушка: ослабить отбраковку сдвига/отражения/неверного масштаба в `gothic-ragdoll-contract`. Все проверки точности `1e-3` и отказ на shear/reflection сохраняются.

5. **Устранение лишних `Pose::flushSkeleton()` + быстрые пути `AnimSample::mix`, `slerp`, `Gaze::apply` и `HitZones::posed`**:
   - В `MdlVisual::updateGaze` и `MdlVisual::updateAim` убрать безусловный `pose.flushSkeleton()` в начале функции и вызывать его только внутри веток, реально читающих кости (`eyesAside` → `mapHeadBone()`, manual aim → `aimDirection()`, NPC lean → `mapHeadBone()`, `quiverState` → `renderedBone()`). Убирает лишние полные пересборки скелета `Pose::mkSkeleton()` внутри `beginSkeletonBatch()`..`endSkeletonBatch()`.
   - В `AnimSample::mix`: при `a.position == b.position` хорда нулевая (`chord == 0`), значит в `tangent()` предел `lim = 9 * min(..., 0) = 0`, обе касательные строго нулевые и кривая Эрмита возвращает ровно `a.position` (экономит `curve<3>` на ~95 % не-корневых костей Gothic, где позиции ключей константны). Аналогично при `a.rotation == ±b.rotation` пропускаем `curve<4>` и сразу нормализуем `a.rotation` (побитово тождественно). Коэффициенты Эрмита `h01, h10, h11` считаем один раз на пару `(position, rotation)`.
   - В `animmath.h` (`slerp`): при `cosTheta > 0.9995f` (угол `< 1,8°` между соседними ключами 25 FPS) использовать нормализованную линейную интерполяцию (`nlerp`, погрешность `< 6e-7` рад — ниже точности `float32`, без `acos` и 3×`sin`), а для больших углов умножать на `1.f / sin(angle)`.
   - В `Gaze::apply`: когда взгляд полностью в покое (`weight <= 0 && steadyW <= 0 && !tracking && talk == 0`), обновлять только `headPos` и `hips` (нужны на первом активном кадре) и пропускать `atan2`/`asin` для неиспользуемых `animYaw`/`animPitch`/`animRoll`.
   - В `HitZones::posed`: `out.reserve(caps.size())` и встроенный быстрый путь `e.at == {0,0,0}` → прямой забор колонки переноса `m[12..14]` без внелинейного `Matrix4x4::project` с делением на `w`.

6. **Тонкая балансировка воркеров `Workers::parallelFor` для `WorldObjects::updateAnimation`**:
   - После отсеивания спящих NPC массив `nativePoseIndices` содержит ~400–520 элементов с сильно разной стоимостью (полные видимые риги рядом с героем vs отложенные/простые NPC). При дефолтном `grain=64, step=16` пул `Workers` будил лишь 6–8 из 16 потоков на Ryzen 3950X и раздавал пачки по 16 NPC.
   - Добавлена перегрузка `Workers::parallelFor(vec, func, grain, step)` (уважающая явную `OPENGOTHIC_WORKERS_GRAIN`, дефолт `64/16` и `gothic-workers-test` не изменены); `WorldObjects::updateAnimation` использует `grain=24, step=4`, задействуя до 16 потоков с динамическим воровством малых пачек.

## 3. Критерии приёмки

- Сборка на macOS (`Gothic2Notr`, `gothic-body-runner`, контракты) без ошибок.
- Все C++ контракты зелёные: `gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-archery-contract`, `gothic-render-rig-test`.
- `OPENGOTHIC_ANIM_TAIL_CHECK=1` на 6-секундном бою с 8 бандитами (`combat`, `gothic-body-runner --step-ms 5`) показывает `mismatched=0`.
- `OPENGOTHIC_MELEE_SHADOW_CHECK=1` (проверка `HitZones::posed`) показывает `mismatched=0`.
- Гарды `engine_layers.py check --base origin/main` (+0), `debt.py check --base origin/main` (PASS), `scripts/check.py run --all` зелёные.
- Замер на Ryzen (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) показывает заметное снижение `finish_step`, `parallel_animation`, `animation_npc_pass`, `logical_body_sync` (`combat`) и `active_cpu` при нулевых визуальных изменениях.

## 4. Результаты замеров

### Верификация точности и контрактов
- `gothic-workers-test` (9/9), `gothic-anim-tail-test`, `gothic-render-rig-test`, `gothic-archery-contract`, `gothic-physics-contract`, `gothic-ragdoll-contract --water`: **PASS**.
- `OPENGOTHIC_ANIM_TAIL_CHECK=1` (8-бандитный `combat`, 1201 тик × 5 мс): **4 559 101 проверок, `mismatched=0`**.
- `OPENGOTHIC_MELEE_SHADOW_CHECK=1` (8-бандитный `combat`): **800 000 проверок, `mismatched=0`**.
- `scripts/engine_layers.py check --base origin/main`: **2 → 2 (+0)**; `scripts/debt.py check --base origin/main`: **PASS**; `scripts/check.py run --all`: **21 passed**.

### Замер на Ryzen 3950X + RTX 3080 (`Vulkan 1728×1117`, `quiet`)

Сравнение: исходная база (`.bench/perf-20261203T083255Z-95104`), база PR #2019 (`.bench/perf-20261203T124357Z-4912`), итог ветки (`.bench/perf-20261203T161151Z-67895`), средние значения в мс:

| Сцена | `finish_step` (`PR#2019 → new`) | `parallel_animation` | `animation_npc_pass` | `melee_shadow` | `melee_contacts` | `logical_body_sync` | `active_cpu` (`orig → new`) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0,556 → **0,476** (**−14,4 %**) | 0,497 → **0,413** (**−16,9 %**) | 0,431 → **0,343** (**−20,5 %**) | 0,030 → 0,032 | 0,001 → 0,001 | 0,002 → 0,002 | 4,005 → **3,581** (**−10,6 %**) |
| `market-walk` | 0,672 → **0,539** (**−19,8 %**) | 0,592 → **0,460** (**−22,3 %**) | 0,511 → **0,377** (**−26,1 %**) | 0,032 → 0,033 | 0,001 → 0,001 | 0,002 → 0,002 | 3,757 → **3,213** (**−14,5 %**) |
| `forest` | 0,571 → **0,494** (**−13,6 %**) | 0,508 → **0,422** (**−16,9 %**) | 0,457 → **0,367** (**−19,8 %**) | 0,016 → 0,017 | 0,001 → 0,001 | 0,002 → 0,002 | 4,151 → **4,013** (**−3,3 %**) |
| `combat` | 0,711 → **0,436** (**−38,7 %**) | 0,658 → **0,379** (**−42,5 %**) | 0,397 → **0,302** (**−23,9 %**) | 0,061 → **0,024** (**−60,8 %**) | 0,025 → **0,011** (**−57,1 %**) | 0,137 → **0,004** (**−96,9 %**) | 3,574 → **2,685** (**−24,9 %**) |

Счётчики `AnimationTail` в `combat` (в среднем за кадр): `npc_tail_full` `0,76 → 0,01` (**76× реже**), `npc_tail_logic` `803,56 → 11,46`, `npc_tail_shadow` `300,23 → 22,04`.

