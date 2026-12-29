# The Long Sleep of Monsters for 60 m (`JIVAT_FAR_MONSTER`)

## Purpose and reference measurement

After enabling `JIVAT_FAR_IDLE` by default on `NEWWORLD.ZEN` (1 053 NPC, step 33 ms, Mac):
- the total `Npc::tick` is `1,77–2,00 мс/шаг` (`Full` `0,59–0,85 мс`, `Simplified` `1,01–1,18 мс`), full step simulation — `6,54–7,68 мс`;
- inside `Simplified` **62% time** (`0,64–0,73 мс/шаг`) is accounted for by a `far_combat` - about **540–650 far-flung** in the standard orders `ZS_MM_RTN_ROAM` (~390), `ZS_MM_RTN_WUSEL` (~103), `ZS_MM_RTN_REST` (~151), `ZS_MM_RTN_EATGROUND` (~41), `ZS_MM_RTN_SLEEP` (9–110) and `ZS_MM_RTN_ORCSIT` (3–18).

 `AiFar2` (> 60 m from hero) perception of `perceptionProcess` on these monsters are not launched ( `npcNear` = 30 m ring)  `ZS_MM_RTN_*` orders change state only when the game time exits the time window `AIV_MM_*START..END` (`GameScript::endMonsterRoutine`). The rest of the time, the monsters either stand still or chase `Npc::tick`Physics and poses for the invisible patrol between the neighbors `FP_ROAM` in 3–10 and each other.

## Architecture

Expand the existing [`worldobjects_faridle.cpp`](../../../../Jivat/common/world/worldobjects_faridle.cpp) (`WorldObjects::FarIdleState`) tracker to the 6 regular monster routines without new dispatcher structures and without changing the save format:

1. **Interlayer contract (`GameRules`):**  `GameRules::monsterRoutineWindowEnd(const Npc&, ScriptFn loop)` virtual method (implementation in `GameScript`), which checks for `loop` in `nativeRoutinePhases` (safe for mods that have substituted scripts) excludes `GIL_Stoneguardian` ( `deathProgress.ravenDead` dependency) and `GIL_DRAGON`,  `monsterRoutineWindowActive` is verified and returns the exact `gtime` of the window ending (`gtime::endOfTime()` when `start == -1` `ONLYROUTINE`).
2. **Admission (`Npc::tryFarMonsterSleep`):**
   - `isMonster()`, `AiFar2`, `!isDead()`, `!isDown()`, `!isInAir()`, `!externalCtrl`, `routines.empty()`, `activityEvents.activity == nullptr`, `aiState.started`, `currentTarget == nullptr`, `currentInteract == nullptr`, `go2.empty()`, `aiQueue.empty()`, `aiQueueOverlay.empty()`, `!hasNativeCombatActivity()`, `outputPipe->isFinished()`;
   - stable posture (`S_SLEEP` + `BS_LIE` for `SLEEP`, `aivar[19]==0 && BS_SIT` for `ORCSIT`, `isStanding() || S_EAT` for `EATGROUND`, `aivar[19]==0 && isStanding()` for `REST`, `isStanding()` for `ROAM`/`WUSEL`);
   - the same net-ticking gate (`waitTime`, `aniWaitTime`, `outWaitTime`, `BodyController`, `NpcKeys`, `MoveAlgo::Run`, regeneration/stamina/blows/noise) and `societyVisibilityBlocker` (≥ 60 m, outside the camera and shadows, `!mustUpdateAnimation`).
3. **Sleep and wake:**
   - the monster goes to `FarIdleState` with `record.monster = true`, `record.stepAt = 0` (**without** entries in turn `deadlines` – only `routineDeadlines` at the exact end of the window and space cell 64 m);
   - `npc.societySleeping = true` ( `nativeNpcMask`), `npc.societyPoseSuspended = npc.canPauseDistantPose(0)` (skipping posture and tail in `nativePoseIndices`, saving VFX in golems/lights);
   - awakening when approaching the < 60 m hero, hitting the frame / shadow, ending the schedule window, receiving damage / target / perception (`wakeSociety()` added also before `invokeState` in `perceptionProcess`), saving / loading / changing time / deleting NPC.
4. **Flag:** `JIVAT_FAR_MONSTER` — by default, activated with active `farIdleEnabled()`, `=0` turns off, `=1` turns on forcibly (when active `farIdleEnabled()`).
5. **Telemetry:** `far_monster_sleeping` in `NpcSimTiers::Stats` / `probeFields()`.

## Acceptance criteria

1. **Acceleration by Mac (`NEWWORLD.ZEN`, 1 053 NPC):** significant drops in `far_combat_ms`, `Simplified Npc::tick` and full-step simulations in the city and at Xardas Tower; `far_monster_sleeping` order 450–600; in `JIVAT_FAR_MONSTER=0`, a bit match with `main`.
2. **Parity of people and orders of monsters:** at `npc-day-parity` (24 h `dev-ubuntu`, `ON` vs `JIVAT_FAR_MONSTER=0`):
   - **100,00%** matching for all people (`ZS`, `TA`, `HP`, inventory, positions `0,00 м`);
   - **100,00%** matching `ZS`, `HP`, inventory and `deaths = 0` for monsters;
   - beat save/download in the middle of monsters’ sleep and wake up when the hero approaches.
3. **Window Vulkan benches on Ryzen (Linux GCC):** `society-walk-handoff`  `far-fight` on `NEWWORLD.ZEN` without regression (`Worst events: none`).

## Measurement results

### 1. Local measurements on Mac (`NEWWORLD.ZEN`, 1 053 NPC, step 33 ms)

| Scenario | Mode | `Npc::tick` (`Full` + `Simplified`) | `far_combat` | Step / wall | Sleep (`всего` / `монстры`) | Missed tics |
|---|---|---|---|---|---|---|
| `tower` (xardas Tower) | `FAR_MONSTER=0` | `1,699 мс` (`0,569 + 1,130`) | `0,689 мс` | `6,154 мс/шаг` | `99` (`0`) | `15 780` |
| `tower` (xardas Tower) | **default (`ON`)** | **`1,170 мс`** (`0,448 + 0,722`, **−31,1%**) | **`0,308 мс`** (**−55,3%**) | **`5,548 мс/шаг`** (**−9,8%**) | **`590` (`491`)** | **`98 873`** |
| `city` (horinis) | `FAR_MONSTER=0` | `1,901 мс` (`0,814 + 1,087`) | `0,687 мс` | `7,071 мс/шаг` | `41` (`0`) | `6 700` |
| `city` (horinis) | **default (`ON`)** | **`1,728 мс`** (`0,800 + 0,928`, **−9,1%**) | **`0,434 мс`** (**−36,8%**) | `7,286 мс/шаг` | **`326` (`285`)** | **`62 579`** |
| `npcday 30 5` (30 game-mine) | `FAR_MONSTER=0` | `6 852,4 мс` (`2 247,7 + 4 604,7`) | — | `16 632 мс` | `109` (`0`) | `396 560` |
| `npcday 30 5` (30 game-mine) | **default (`ON`)** | **`3 744,6 мс`** (`1 531,0 + 2 213,6`, **−45,4%**) | — | **`13 038 мс`** (**−21,6%**) | **`615` (`506`)** | **`2 238 014`** |

- **`JIVAT_FAR_MONSTER=0` vs `main`:** `npc-day.csv` and `npc-day-events.csv` **100,00% bitwise**.
- **`day30` `ON` vs `OFF` (`npc_day_parity.py --tolerances tolerances-6c.json`):** all **pass** — `same ZS=100,00%`, `same TA=100,00%`, `same HP=100,00%`, `same inventory=100,00%`, `ZS starts=100,00%` (`offset p50/p95/max = 0,000 с`), `stationary pos p95 = 0,041 м`, non-heroic people **0 difference**.

### 2. Daily run of `npc-day-parity` (24 hours of play per day `dev-ubuntu`, `ON` vs `main`)

- **Speed Speed (24 h 1 052 NPC, 304 028 marks):**
  - **Wall time (`wall`):** `515,9 → 375,7 с` (**−27,2%**, −140,2 s);
  - **Total `Npc::tick`:** `212,21 → 111,60 с` (**−47,4%**, acceleration **1,90×**);
  - **`Simplified Npc::tick`:** `132,39 → 57,91 с` (**−56,3%**, acceleration of **2,29×**, tics `128,8M → 61,6M`, **−52,2%**);
  - **`Full Npc::tick`:** `79,83 → 53,69 с` (**−32,7%**, tics `42,3M → 20,7M`, **−51,0%**);
  - total **88,7 million** NPC-tics were (removed per day in addition to the omissions `JIVAT_FAR_IDLE`).
- **Parity:**
  - **All 98 260 marks non-heroic people beyond 24 h:** **`exact_diffs = 0`** (**100,0000% bitwise**).
  - ** 304 028 marks (people + monsters):** `same ZS = 100,00%` (15 of 205 768 boundary marks for = 99,993%), `same TA = 100,00%`, `same HP = 100,00%`, `same inventory = 100,00%`, `deaths = 0`, `ZS starts matched = 99,97%` from `10 477`, `stationary pos p95 = 0,2875 м` (tolerance `≤ 1,0 м` — **pass**).
  - **The only expected difference is against the strict `tolerances-6c.json`:** `mutual-nearest raw ZS start offset p95 = 29,00` play-seconds (~**2,0 real-time** day-to-day) because the wandering monsters (`ZS_MM_RTN_ROAM`/`WUSEL`) do not shift the random phase of the 1 second in the distance timer step-by-step `FP_ROAM` and reset 4-hourly cycle `start_aistate` plainly `perceptionTime` (at `JIVAT_FAR_MONSTER=0` diurnal bitwise `main`).

### 3. Window Vulkan benches on Ryzen (Linux GCC, `WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff`: **17 with**, `Worst events: none`, `far_idle_sleeping=351` (`far_monster_sleeping=272`) → waking up all `353` on save and turn the camera → `111` (`103` monster), `far_idle_skipped=34 047` (vs `4 647` before editing — **7,3×**), `society_walk_slots_skipped=1 588`.
- `far-fight`: **25 with**, `Worst events: none`, all accelerators (`FAR_FIGHT`, `SOCIETY_WALK=3`, `FAR_IDLE`, `FAR_MONSTER`, `NPC_PAIR_BOUNDS_FIRST=1`, `NPC_SIDE_PROBE_BLOCKS=2`) work together without regression.
