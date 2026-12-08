# Архитектура движения и физики персонажа (Вариант I)

Целевая 6-слойная архитектура движения человека на каноническом скелете **X-SOMA** (`HUM_RIG_SOMA.MDH`), границы «анимация vs физика» и статус устаревшего скелета `BIP01` (`HUMANS.MDH`).

## Как работает сейчас

На Шаге 0 зафиксирован **Вариант I** как единая схема движения и физики персонажа. В спокойном движении, бою, диалогах и паркуре телом управляет кинематика (Слои 1–3) вместе с частичной активной физикой поверх ходьбы (Слой 4 `Living + LivePD`), а полная физика Jolt (Слой 5) включается только для падений (`RagdollFall`), нокдауна/смерти, срыва посреди паркура и удержания равновесия при толчках `90..450 N·s` (`Push-Recovery`).

Перехват `Jump` и `Dodge` в RL-рэгдолл убран: `Action::Jump` уходит в движковый `Traversal` (`common/game/traversalsignal.h`, `movealgo_traversal.cpp`) и ванильный фоллбек, `Action::Dodge` в бою уходит в `MeleeDodge`, а вне боя зарезервирован под кувырок `T_ROLL_FORWARD` (Слой 2C, Шаг 2).

### Шесть слоёв (Вариант I)

| Слой | Назначение | Реализация и модули | Статус |
|---|---|---|---|
| **Слой 1** | Корень и предиктор траектории | `Jolt CharacterVirtual + MoveAlgo` (`common/game/movealgo.*`, `common/physics/dynamicworld_npc.cpp`) | работает |
| **Слой 2A** | Свободная локомоция: стойка, старт, шаг, бег, развороты 90/180°, остановка с любой ноги, стрейф; инерциализация `AnimBlend`, `< 0,1 мс` CPU | Кинематический **Motion Matching** на полном 65-костном скелете **X-SOMA** (`common/graphics/mesh/{motionmatch.*,xsoma_pose.*}`, `common/world/objects/npc_motion_match.cpp`, `scripts/locomatch_db.py`) | работает за `[GAME] motion_matching=0` (Шаг 1) |
| **Слой 2B** | Бой (`1H`/`2H`/лук/магия), диалоги, MobSI-интерактивы, сюжетные сцены, плавание/ныряние, монстры | `AnimationSolver + AnimRetarget` (`common/graphics/mesh/animationsolver.*`, `animretarget.*`) | работает |
| **Слой 2C** | Паркур и акробатика: перемах, подъём на уступ и кувырок (`T_VAULT_L/R`, `T_MANTLE_LOW`, `T_MANTLE_MID`, `T_ROLL_FORWARD`), без перехвата `Jump`/`Dodge` в RL-рэгдолл | Движковый `Traversal + C¹ Motion Warping + Reach v2` (`common/game/traversalsignal.*`, `movealgo_traversal.cpp`, `common/world/objects/npc_traversal_interrupt.cpp`) на нативных клипах **X-SOMA** (`traversal_xsoma.parkourclips`, без `BIP01`); удар/стрела/заклинание срывают в Слой 5 (`RagdollFall`) | работает (Шаг 2) |
| **Слой 3** | Процедурная доводка и IK | `FootIK`, `Lean/LeanAccel`, `Reach v2`, `Flinch`, `Gaze/Eyes/FaceRig/TalkGestures/BowDraw` (`common/graphics/mesh/`) | работает |
| **Слой 4** | Частичная активная физика поверх ходьбы | `Living + LivePD` (Active Ragdoll v2 — включён по умолчанию; `Npc::prepareLivingBodyImpl`, `ragdoll_live_pd.*`) | работает по умолчанию |
| **Слой 5** | Полная физика Jolt и восстановление баланса | `RagdollFall` (`> 5 м` / нокдаун / смерть / срыв в паркуре) + RL `loco` **Push-Recovery** (`90..450 N·s`, `npc_parkour.cpp`) + `Pre-Getup` `0,18 с` с бесшовным возвратом в Слой 2A | `RagdollFall` + `Pre-Getup` по умолчанию; `Push-Recovery` за `[GAME] parkour_skillpacks=0`; связка со Слоем 2A — Шаг 3 |
| **Слой 6** | Скиннинг X-SOMA → рендер | `RenderRig / gltfskin` (`common/graphics/mesh/renderrig.*`, `gltfskin.*`, `MdlVisual::pushBodyPose`) | работает |

### Границы «анимация vs физика»

| Состояние тела | Кто владеет корнем (капсула) | Кто задаёт позу скелета | Взаимодействие с физикой | Переход / выход |
|---|---|---|---|---|
| Спокойная локомоция (ходьба, бег, повороты, остановка, стрейф) | Слой 1 (`CharacterVirtual + MoveAlgo`) | Слой 2A (`Motion Matching` X-SOMA) → Слой 3 (`FootIK`, `Lean`, `Reach v2`, `Flinch`, `Gaze`) | Слой 4 (`Living + LivePD`): кинематические капсулы следуют за позой и отрабатывают живой отклик на удары/стрелы | Вход в бой/диалог/MobSI → Слой 2B; `Jump`/`Dodge` → Слой 2C; толчок `90..450 N·s` (при `parkour_skillpacks=1`) → Слой 5 (`Push-Recovery`) |
| Бой, диалоги, MobSI, сцены, вода | Слой 1 (`MoveAlgo` / `CharacterVirtual`) | Слой 2B (`AnimationSolver + AnimRetarget`) → Слой 3 | Слой 4 (`Living + LivePD`) | Оглушение/смерть → Слой 5 (`RagdollFall`); возврат к свободному движению → Слой 2A |
| Паркур и кувырок (`Vault`, `Mantle*`, `ClimbHigh`, `RollForward`) | Слой 2C (`MoveAlgo::tickTraversal` + `C¹ Motion Warping` / swept `tryMove` для кувырка) | Слой 2C (клипы X-SOMA / фоллбек `JumpUp*`) → Слой 3 (`Reach v2` для `FrontLedge`, `FootIK` выкл. в `BS_CLIMB`/кувырке) | Слой 4 (`Living` без срыва траектории) | Завершение манёвра → Слой 1 + Слой 2A; попадание ударом/стрелой/заклинанием → немедленный срыв в Слой 5 (`RagdollFall`) |
| Толчок стоя/на ходу (`90..450 N·s`) при `parkour_skillpacks=1` | Капсула временно уступает динамическому рэгдоллу | Слой 5 (`RagdollController` / RL `loco` `Push-Recovery` на 15 `BoneRole`, 30 Гц нейросеть в 120 Гц Jolt) | Полная динамика Jolt (`living` снят на время восстановления); запрещён вход в воздухе, воде, `BS_CLIMB` и при активном `Traversal` | Стабилизация вертикально → `exitParkourToLocomotion` (Шаг 3: прямая передача стоп/таза в Слой 2A); падение и таймаут → страховка `recoverRagdoll` (`Pre-Getup`) |
| Падение `> 5 м`, нокдаун, смерть, срыв паркура | Капсула отключена, тело несёт динамический `Ragdoll` | Слой 5 (`RagdollFall` + моторы суставов / `Pre-Getup` `0,18 с`) | Полная динамика Jolt; контакты тела могут наносить урон (`body_impact_damage`) | Смерть → статичный покой рэгдолла; выживший → `Pre-Getup` `0,18 с` → `recoverRagdoll` → Слой 2A (с Шага 3 без двухстадийного выравнивания) |

### Статус скелетов: X-SOMA и `BIP01`

- **Канонический скелет — X-SOMA (`HUM_RIG_SOMA.MDH`)**: `110` узлов (`1 Root` + `77` костей `somaskel77` с полным набором суставов тела/пальцев + `32` узла скручивания `*Twist*`). Вся новая работа по локомоции (Слой 2A Motion Matching), паркуру и кувырку (Слой 2C) и привязкам `SkeletonProfile` строится исключительно на **X-SOMA**.
- **`BIP01` (`HUMANS.MDH`, `56` узлов) — deprecated** для новых систем движения и паркура. Он сохраняется только ради совместимости Слоя 2B (унаследованные анимации боя, диалогов, MobSI и сюжетных сцен Gothic II) через ретаргетинг `RenderRig`.

### Выключатели и проверки (Шаги 0–1)

- `[GAME] parkour_skillpacks=0` по умолчанию на `main` (`OPENGOTHIC_PARKOUR_SKILLPACKS=1`, Marvin `toggle parkour_skillpacks`). Управляет входом в Слой 5 `Push-Recovery` (`90..450 N·s`, `npc_parkour.cpp`); при отсутствии файлов весов в `OPENGOTHIC_PARKOUR_DIR` (`~/.local/share/gothic-ai/parkour/`) безопасно отключается без падений.
- `[GAME] motion_matching=0` по умолчанию на `main` (`OPENGOTHIC_MOTION_MATCHING=1`, `MOTION_MATCHING=1`, Marvin `toggle motion_matching`). Включает Слой 2A (`MotionMatcher` + `XsomaPose` + 128-битный `FootIk` + `RenderRig::applyTwistsOnly` + синхронизация тени `HUMANS.MDH` для Слоя 4 `Living + LivePD`) по базе `locomatch.parkourclips` (формат `locomatch.v1`: 65 костей X-SOMA, 60 fps, 4 тега контакта стоп, 27-D признаки, 2-уровневый AABB по блокам из 16 кадров). Бой, диалоги, MobSI и вода остаются на Слое 2B (`AnimationSolver`).
- `[GAME] traversal=1`, `[GAME] high_fall_ragdoll=1`, `OPENGOTHIC_ACTIVE_RAGDOLL_V2=1` включены по умолчанию.
- Проверки: `gothic-parkour-contract` (`check-parkour`), `gothic-motionmatch-contract` (`check-motionmatch`), `gothic-render-rig-test`, `gothic-traversal-contract` (`check-traversal`), `gothic-ragdoll-v2-contract` (`check-ragdoll-v2`), стенды `scripts/bench/parkour-skillpacks.bench` (`PARKOUR_SKILLPACKS=1|0`) и `scripts/bench/xsoma-locomatch.bench` (`MOTION_MATCHING=1|0`) с `OPENGOTHIC_CONTENT="$HOME/.local/share/gothic-ai/content-tests/hero-soma-v1"`.

## План и журнал

- **2026-12-08 (Шаг 0)**: Зафиксирована 6-слойная архитектура Вариант I и статус канонического скелета X-SOMA (`BIP01` deprecated); из `playercontrol.cpp` и `npc_parkour.cpp` убран перехват `Jump`/`Dodge` в RL-рэгдолл, оставлена роль Слоя 5 `Push-Recovery` (`90..450 N·s`) с защитой от срабатывания в воздухе/воде/`BS_CLIMB`/`Traversal`, `testbench_world.cpp` (`push`) и `scripts/bench.sh` (`PARKOUR_SKILLPACKS=0|1`) адаптированы для живого стенда на X-SOMA.
- **2026-12-08 (Шаг 1)**: Зафиксирован бинарный формат `locomatch.v1` (`SNET0001` / `meta_magic=LMT1`, 65 костей X-SOMA, 27-D признаки, 4 тега контакта стоп, блоки AABB по 16 кадров) и сборщик `scripts/locomatch_db.py` (Kimodo `somaskel77` + `HUMANS` + BVH/LAFAN1 + офлайн-фикстура). Реализованы `MotionMatchBank`/`MotionMatcher` (`< 0,1 мс`: `avg 34 мкс` в живом стенде на 122 клипах / 28 644 кадрах; `median 54,5 мкс / p95 69,2 мкс` на 10 240 кадрах в `check-motionmatch`), `XsomaPose` с квинтической инерциализацией `AnimBlend`, 128-битной маской `FootIk`, `RenderRig::applyTwistsOnly` и теневой синхронизацией `HUMANS.MDH` для `Living + LivePD`. Проведён парный стенд `xsoma-locomatch` (`MOTION_MATCHING=1` vs `0`) с визуальной проверкой `.mp4`.
- **2026-12-08 (Шаг 2)**: Закрыт этап 4 паркура на каноническом **X-SOMA** без `BIP01`: добавлена команда `scripts/locomatch_db.py build-traversal` (`traversal_xsoma.parkourclips`, 5 клипов `T_VAULT_L`, `T_VAULT_R`, `T_MANTLE_LOW`, `T_MANTLE_MID`, `T_ROLL_FORWARD` на 65 костях из Kimodo/ProtoMotions SOMA `.npz`), `TraversalSignal::Kind::RollForward` (вне боевой стойки по `Action::Dodge` со swept-коллизией `tryMove` + `landRay` и жёстким отключением `FootIk`), прямое проигрывание клипов этапа 4 на `XsomaPose` + внешние опоры рук `Reach v2`, и мгновенный физический срыв `Npc::interruptTraversalToRagdoll` в Слой 5 (`RagdollFall` с `highFallRagdoll=true`) при ударе, стреле или заклинании посреди манёвра (`npc_traversal_interrupt.cpp`, `npc_damage.cpp`, `npc_ragdoll.cpp`). Проверено на живом стенде `scripts/bench/xsoma-parkour-traversal.bench` с визуальным просмотром `.mp4`.
- **Шаг 3 (план)**: Бесшовный однопроходный возврат из `Push-Recovery` и `Pre-Getup` (`0,18 с`) в Motion Matcher Слоя 2A по фактическому положению стоп и скорости таза (`PhysicsHandoffState`).
