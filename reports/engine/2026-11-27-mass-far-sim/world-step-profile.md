# Профиль и оптимизация CPU-шага мира вне `Npc::tick`

## Исходный профиль (`OPENGOTHIC_ENABLE_FRAME_PROFILE=ON`, Mac, lockstep 33 мс)

После включения `OPENGOTHIC_FAR_IDLE` и `OPENGOTHIC_FAR_MONSTER` по умолчанию снят полный профиль CPU-зон на `NEWWORLD.ZEN` (151 установившийся кадр после 90 кадров прогрева):

| Зона CPU | `city` (1 053 NPC) | `tower` (1 053 NPC) | `city_scale` (2 553 NPC) | Причина |
|---|---:|---:|---:|---|
| **Весь кадр (mean / p50)** | **5,445 / 5,351 мс** | **3,682 / 3,495 мс** | **16,760 / 16,203 мс** | — |
| `world_logic` (`Npc::tick` + остальное) | 2,200 мс | 1,586 мс | 8,646 мс | `Full` 0,813 + `Simplified` 0,905 + `interactive_tick` 0,271 |
| `parallel_animation` | 1,407 мс | 0,894 мс | 3,313 мс | `animation_npc_pass` 0,981 + `interactive_anim` 0,195 + `melee_shadow` 0,193 |
| `physics` | 1,083 мс | 0,522 мс | 2,378 мс | **`prepare` 0,484** + `cloth` 0,341 + `destruction` 0,105 + `water` 0,063 |

### Топ-3 конкретных узких места вне `Npc::tick`

1. **`physics -> prepare` (`WorldObjects::prepareRagdolls`): `0,484 мс` (`city`), `0,431 мс` (`tower`), `1,911 мс` (`city_scale`)** — 45–80% всей физики!
   - Цикл обходит всех NPC включая 500–600 спящих (`societySleeping`) и всех `Simplified`-NPC с не-графовым движением (`usesSimplifiedMovement() == false`, например монстры и мобси-клоны).
   - `Npc::updateRagdollQuestAnchor()` каждые 250 мс пускает **два луча Jolt (`landRay` + `waterRay`)** даже под неподвижными стоящими NPC.
   - `Npc::prepareRagdoll()` вызывает `physic.setEnable(true)` (внутри `resumeBody()`) на каждом кадре у каждого живого NPC, даже когда тело уже включено.

2. **`melee_shadow` (`Npc::wantsMeleeShadowBody`): `0,193 мс` (`city`, `536,6` NPC/кадр), `0,597 мс` (`city_scale`, `1 337,6` NPC/кадр) + рабочие потоки `prepareMeleeShadowBody`**
   - При включённом `meleePhysicsHits` каждый мирный безоружный NPC в `AiFar2` (> 60 м), рядом с которым нет ни одного бойца, на каждом обновлении позы собирает 6-капсульное теневое тело и публикует его в Jolt.
   - `WorldObjects::pinAnimationLodTargets()` уже находит всех бойцов с оружием и помечает их цели и соседей в `BladeReach` (4 м) флагом `animLodTargeted`. Дополнительно включим в `fighters` игрока с обнажённым оружием и всех NPC с открытым `hasMeleeWindow()`.

3. **`interactive_tick` (`0,271 мс`) + `interactive_animation` (`0,195 мс`) = `0,466 мс/кадр` (8,6% кадра `city`)**
   - `Interactive::tick` парковал только объекты в `state == -1` (`632,5` из ~1 100), оставляя ~470 спокойных объектов без пользователя (`state >= 0`: открытые двери, сундуки, костры, жаровни без `rewind`/`Quit`) крутить проверку каждый кадр.
   - `Interactive::updateAnimation` вызывался на всех ~1 100 объектах включая все запаркованные статичные (`type != M_Mdl` или 1-кадровая idle-поза без эффектов/звуков).

## Критерии приёмки

1. **100,00% побитовый паритет:** `npc-day-parity` (Mac 30 мин и `dev-ubuntu` 24 ч, сравнение с `main`), `society-walk-handoff`, `far-fight` (`melee` контакты и теневые тела бойцов не меняются), `gothic-physics-contract`.
2. **Измеренное снижение CPU по `FrameProfile`:** падение `prepare`, `melee_shadow`, `interactive_tick`, `interactive_animation` и суммарного времени кадра в `city`, `tower` и `city_scale`.
3. **Оконные Vulkan-бенчи на Ryzen (Linux GCC):** `society-walk-handoff`, `far-fight` и `melee-far` без регрессий (`Worst events: none`).

## Что реализовано

1. **`prepareRagdolls` + кэш якоря (`worldobjects.cpp`, `npc.h`, `npc_ragdoll.cpp`)**
   - `WorldObjects::prepareRagdolls()` пропускает спящих `npc->societySleeping` (вместе с `farOpponent`).
   - `Npc::prepareRagdoll()` и `Npc::prepareLivingBody()` сразу выходят для `NpcSimTier::Simplified` без активного рэгдолла/падения/возврата/летящих стрел/живого тела; `physic.setEnable(true)` вызывается только когда `!physic.isEnabled()`.
   - `Npc::updateRagdollQuestAnchor()` кэширует последнюю проверенную точку (`ragdollQuestSamplePos`) и пропускает оба луча Jolt (`landRay` + `waterRay`), если NPC не сдвинулся на ≥ 1 см (включая ранее отклонённые поверхности, с троттлингом 250 мс).

2. **`melee_shadow` для мирных `AiFar2` (`npc_melee_shadow.cpp`, `worldobjects.cpp`)**
   - `Npc::wantsMeleeShadowBody()` возвращает `false` для `AiFar2` NPC без `currentTarget`, без пометки `animLodTargeted`, без оружия (или мирного монстра вне анимации атаки), когда выключены трассировка и `NpcMeleeShadow::checking()`.
   - `WorldObjects::updateAnimation()` всегда вызывает `pinAnimationLodTargets()` при включённых `meleeBladeShadow` / `meleePhysicsHits`, а `pinAnimationLodTargets()` включает в `fighters` и бойцов с активным `hasMeleeWindow()`.

3. **`Interactive` парковка + `Pose` 1-кадровых idle + `FirePlace::setState` (`interactive.*`, `objvisual.*`, `mdlvisual.*`, `pose.*`, `animationsolver.h`, `worldobjects_animtail.cpp`)**
   - `ObjVisual::isAnimIdle()` проверяет отсутствие переходов (`!pose.hasLayerTransitions()`) вместо человеческого флага `AnimationFlags::IDLE`, которого нет у большинства `S_S0`/`S_S1` циклов сундуков/дверей/факелов/костров.
   - `Interactive::tick()` паркует любой объект без пользователя (`p == nullptr`) при `!pendingRewind && !loopState && tickCount >= waitAnim && visual.isAnimIdle()` (включая `state >= 0`).
   - `Interactive::setState()` выходит сразу при `st == state`, устраняя пересоздание `FirePlace::fireVobtree` (`VobBundle`) каждый кадр у занятых костров/плит.
   - `Pose::update()` сбрасывает `needToUpdate` после первого кадра 1-кадровой анимации (`numFrames == 1`), чтобы пропуск `if (numFrames == 1 && !needToUpdate) continue;` реально работал.
   - Запаркованные объекты с осевшим статичным визуалом (`ObjVisual::isStaticIdle()`) выставляют `animStatic` и пропускают `updateAnimation(dt)`, а `WorldObjects::updateAnimationTail()` обходит оставшиеся ~75 активных интерактивов без накладных расходов `parallelFor`.

## Результаты замеров

### 1. `FrameProfile` на Mac (`NEWWORLD.ZEN`, lockstep 33 мс, 151 установившийся кадр после 90 кадров прогрева)

Спокойный прогон (`after_final` против `baseline` на `8ed1fb7e4`):

| Сценарий / зона CPU | До (`8ed1fb7e4`) | После | Дельта | % |
|---|---:|---:|---:|---:|
| **`city` (1 053 NPC) — `world_step` mean / p50** | **5,241 / 5,153 мс** | **3,367 / 3,335 мс** | **−1,873 / −1,818 мс** | **−35,7% / −35,3%** |
| `city` — wall (241 шаг) | 1 770 мс | 1 258 мс | −512 мс | −28,9% |
| `city` — `prepare` | 0,484 мс | 0,138 мс | −0,346 мс | −71,6% |
| `city` — `melee_shadow` (`npc_tail_shadow`) | 0,193 мс (536,6) | 0,017 мс (40,2) | −0,176 мс (−496,4) | −91,4% |
| `city` — `interactive_tick` (`interactive_parked`) | 0,271 мс (632,5) | 0,026 мс (924,5) | −0,245 мс (+292,0) | −90,4% |
| `city` — `interactive_animation` | 0,195 мс | 0,040 мс | −0,155 мс | −79,5% |
| **`tower` (1 053 NPC) — `world_step` mean / p50** | **3,508 / 3,342 мс** | **2,277 / 2,174 мс** | **−1,231 / −1,167 мс** | **−35,1% / −34,9%** |
| `tower` — wall (241 шаг) | 1 454 мс | 943 мс | −511 мс | −35,1% |
| `tower` — `prepare` | 0,431 мс | 0,101 мс | −0,330 мс | −76,5% |
| `tower` — `melee_shadow` (`npc_tail_shadow`) | 0,082 мс (239,0) | 0,009 мс (24,9) | −0,073 мс (−214,2) | −88,6% |
| `tower` — `interactive_tick` (`interactive_parked`) | 0,244 мс (632,5) | 0,023 мс (924,5) | −0,221 мс (+292,0) | −90,8% |
| `tower` — `interactive_animation` | 0,160 мс | 0,032 мс | −0,128 мс | −80,1% |
| **`city_scale` (2 553 NPC) — `world_step` mean / p50** | **16,426 / 15,917 мс** | **13,345 / 12,749 мс** | **−3,081 / −3,168 мс** | **−18,8% / −19,9%** |
| `city_scale` — wall (241 шаг) | 5 499 мс | 4 205 мс | −1 294 мс | −23,5% |
| `city_scale` — `prepare` | 1,911 мс | 0,765 мс | −1,146 мс | −60,0% |
| `city_scale` — `melee_shadow` (`npc_tail_shadow`) | 0,597 мс (1 337,6) | 0,027 мс (40,2) | −0,570 мс (−1 297,4) | −95,4% |
| `city_scale` — `interactive_tick` (`interactive_parked`) | 0,270 мс (632,5) | 0,044 мс (924,5) | −0,226 мс (+292,0) | −83,7% |
| `city_scale` — `interactive_animation` | 0,192 мс | 0,063 мс | −0,129 мс | −67,2% |

*(В промежуточном прогоне `after3` при идентичном `Npc::tick` в пределах 1% структурное падение составило: `world_step` −14,3%..−16,9%, `prepare` −59%..−70%, `melee_shadow` −85%..−90%, `interactive_tick` −85%..−87%, `interactive_animation` −50% до снятия `parallelFor` и −67%..−80% после.)*

### 2. Паритет и удалённые стенды (`dev-ubuntu` + `ryzen`)

- **24 ч `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261130-210905` vs база `8ed1fb7e4` `.bench/npc-day-parity-20261130-194054`):**
  - `npc-day.csv`: **100,00% побитовое совпадение** (`0` расхождений за 24 игровых часа, все люди и монстры).
  - `npc-day-events.csv`: **100,00% побитовое совпадение**.
  - `Worst events`: `none`.
  - Нормализованное отношение времени вне `Npc::tick` к времени `Npc::tick` (`(wall - npc_tick) / npc_tick`): **`2,366 → 1,802` (−23,8%)** (доля вне `Npc::tick` снизилась с `70,3%` до `64,3%`; абсолютный wall 546,7 с шёл при фоновой CPU-нагрузке на `dev-ubuntu`).
- **Mac `day30` (30 игровых минут, детерминизм и `OPENGOTHIC_INTERACTIVE_LOD=0`):**
  - Два последовательных прогона побитово идентичны; `OPENGOTHIC_INTERACTIVE_LOD=0` побитово идентичен дефолту.
- **Linux GCC бенчи на `ryzen` (`WORLD=NEWWORLD.ZEN`):**
  - `society-walk-handoff` — `exit 0`, `Worst events: none` (11 с).
  - `far-fight` — `exit 0`, `Worst events: none` (10 с).
  - `melee-far` — `exit 0` (177 с, все дальние бои 12/25/40 м отработали штатно).
- **Прогон платформы (`scripts/island.sh` на Ryzen):** `exit 0`, `"passed": true`, 835 проверок, 0 запрещённых путей (`strace`), 0 отказов (требуется из-за правок в слое `platform`: `pose.*`, `animationsolver.h`).
