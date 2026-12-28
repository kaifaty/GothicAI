# Permanent possession of calm standing and sitting NPC without unloading the world (`JIVAT_FAR_IDLE`)

## Goal

Remove dependence of skipping tics and poses for calm standing / sitting NPC per 60 m (`persistentSociety`) from the external file of the world `JIVAT_SOCIETY_WORLD`.
Now the accelerators ranged combat (`JIVAT_FAR_FIGHT`), long-distance walking (`JIVAT_SOCIETY_WALK=3`) and near-range physics (`JIVAT_NPC_PAIR_BOUNDS_FIRST=1`, `JIVAT_NPC_SIDE_PROBE_BLOCKS=2`) are working out of the box by default, and the constant sleep standing/seated NPC requires external unloading of the world and pilot flags (`PILOT_GROUP`, `PILOT_WIDE=1`, `PILOT_EARLY=1`).

## What the engine can do now

All sleep/wake-up gear for standing and sitting NPC is already built into the engine:
- all points of change of state, combat, perceptions, interactive and reading postures cause `Npc::wakeSociety()` → `World::wakeSocietyNpc()`;
- `WorldObjects::nativeNpcMask`  `WorldObjects::nativePoseIndices` skip NPC with `societySleeping` / `societyPoseSuspended` for $O(\text{awake})$;
- `WorldObjects::societyDueStep(npc, entered)` net-like `NpcSimTick`;
- `Npc::societyRoutineBlocker(state, true, true)`  `Npc::trySocietyEarlyTick()` checks all native invariants ( `Hold`/`Wait`,  `supportsSocietyActivity` activity types, `societyFurnitureHold` + `settledFurniturePose`, lack of pending/queues/dialogues/fight/regeneration/stamines/sounds distance $\ge 60$ m. Outside camera and shadow).

The only reason `persistentSociety` required `SocietyProjection` was a sleeping table, a spatial wake-up grid by camera/hero, and two queues of deadlines (`deadlines` for perception/gestures and `routineDeadlines` for changing the routine line).

## Architecture

New module [`Jivat/common/world/worldobjects_faridle.cpp`](../../../../Jivat/common/world/worldobjects_faridle.cpp) embeds a lightweight native tracker `WorldObjects::FarIdleState` (through `std::unique_ptr<FarIdleState> farIdle`):
- **Flag:** `JIVAT_FAR_IDLE` — by default, when activated `NpcSimTiers::mode() != Full && Npc::simplifiedMovementEnabled()`; `JIVAT_FAR_IDLE=0` shuts down, `=1` turns on forcefully. With active `SocietyProjection::persistentEnabled()` (explicit `JIVAT_SOCIETY_WORLD`), the autonomous tracker gives way to projection and wakes its sleepers.
- **Separation of predicates:** `World::persistentSocietyEnabled()` stays strictly behind `SocietyProjection` (including `society start` in the test bench); general Manager of Tics/Poses and Furniture Admissions `World::persistentIdleEnabled() = persistentSocietyEnabled() || wobj.farIdleEnabled()`.
- **Independent admission:** `Npc::trySocietyEarlyTick(bool standalone)` at `standalone=true` additionally checks the match of the current order line (`!routines.empty()`, `aiState.funcLoop.isValid()`, `r.callback == aiState.funcIni`, `r.point != nullptr`, `r.wayPointName() == hnpc->wp`), no active waiting timers (`nonlethalTarget`, `aniWaitTime`, `outWaitTime`, `hasAnim`), `mobGestureDue()` and gates `societyRoutineBlocker` + `societyVisibilityBlocker`.
- **determinism:** all indexes and queues (`deadlines`, `routineDeadlines`, `interestWakes`, `wakeAllFarIdle`) are ordered by `uint32_t creationSeq`, regardless of the pointer addresses.
- **Life cycle safety:** `WorldObjects::removeNpc()` wakes the sleeper up until taken away; `World::~World()`, `load()`, `save()`, `setDayTime()`, `startSocietyProjection()`, `restoreSocietyProjection()` and `BodyArena::frozenWorld()` causes `wakeAllFarIdle()`. The format of the saves remains unchanged.
- **Telemetry:** `NpcSimTiers::Stats`  `probeFields()` is removed `far_idle_sleeping`, `far_idle_sleeps`, `far_idle_wakes`, `far_idle_skipped`.

## Acceptance criteria

1. **Bitwise parity on Mac (1 500 clones / 2 553 NPC):** `world.json` when `JIVAT_FAR_IDLE` is enabled by default, it is bitwise the same as `JIVAT_FAR_IDLE=0`; `far_idle_sleeping > 0` and `far_idle_skipped > 0`; step-measurement.
2. **Keeping and Loading in the Middle of Sleep:** preservation wakes sleepers and gives beat parity after loading.
3. **Compatibility with `JIVAT_SOCIETY_WORLD`:** the pilot launch with `PILOT_GROUP=32 PILOT_WIDE=1 PILOT_EARLY=1` passes without conflict (`farIdle` gives way to projection).
4. **Daily parity of `npc-day-parity` (24 hours of play per day `dev-ubuntu`):** bitwise matching `npc-day.csv` and `npc-day-events.csv` (100.00%) with `JIVAT_FAR_IDLE=0` + pass `npc_day_parity.py`.
5. **Window Vulkan benches on Ryzen (Linux GCC):** `society-walk-handoff`  `far-fight` on `NEWWORLD.ZEN` without regression.

## Measurement results

### 1. Local Mac (`gothic-body-runner`, lockstep 33 ms)

| Verification | Parameters | Parity (`ON` vs `JIVAT_FAR_IDLE=0`) | Coverage and time |
|---|---|---|---|
| `society-walk-handoff` + `JIVAT_SOCIETY_POSE_TRACE=1` | 1 253 NPC, keeping in the middle of sleep (`walk-mid`), turning the camera to the city (`walk-turned`) | `world.json`, `npc-day.csv`, `npc-day-events.csv` — **100% bitwise** (`4f042840…`, `e79dae3a…`, `e3ab0554…`) | `far_idle_sleeping=79` before turning (`far_idle_skipped=4 378`), `far_idle_wakes=81` after saving/rotating (`far_idle_skipped=4 700`) |
| `scale1500` | 2 553 NPC, `wait 1500` + `wait 4000` | `world.json` — **100% bitwise** (`635ce204…`) | `far_idle_sleeping=45`, `far_idle_skipped=3 679` |
| `settled_far` | 2 053 NPC, hero at the Xardas Tower, 15 with warming up + 15 with freezing | `world.json` — **100% bitwise** (`5b833a81…`) | `sleeps=455`, `wakes=402`, `steady_skipped=38 900` |
| `npcday 30 5` (quiet Mac) | 1 053 NPC, 30 play-minute | `npc-day.csv` and `npc-day-events.csv` — **100% bitwise** | wall `13 227 → 12 681 мс` (**−4,1%**); `Npc::tick` `5 674,0 → 5 217,9 мс` (**−8,0%**: `full` `1 938,7 → 1 765,7 мс` **−8,9%**, `simplified` `3 735,3 → 3 452,2 мс` **−7,6%**); `far_idle_sleeping=109`, `sleeps=2 372`, `wakes=2 263`, `far_idle_skipped=396 560` |
| Compatibility with `JIVAT_SOCIETY_WORLD` | `PILOT_GROUP=32 PILOT_WIDE=1 PILOT_EARLY=1` fresh-load | `SocietyProjection` keep out (`ALWIN`, `GORAX`, `JORA`, `HALVOR`, `RITTER`, `MOE`, `PABLO`) | `far_idle_sleeping=0`, `far_idle_sleeps=0`, `far_idle_wakes=0`, `far_idle_skipped=0` — autonomous tracker completely yields to projections |

### 2. Daily parity of `npc-day-parity` (24 hours of play per day `dev-ubuntu`)

- Comparison: `JIVAT_FAR_IDLE` by default (`ON`) vs. `JIVAT_FAR_IDLE=0` (`OFF`), `NEWWORLD.ZEN`, 1 052 NPC, 1 440 game minutes 304 028 marks, 12 262 events.
- **Bypassive coincidence:**
  - `npc-day.csv`: `5bde7fe40994a0e5a9246598c07bdd9bf67e0011b23197fbca36853c92464396` (0 the difference is consistent with the standard `main`);
  - `npc-day-events.csv`: `94489e619314a90204cf4a0e7e062e68d1d142314a2db0751d3e5aeef778ad1f` (0 the difference is consistent with the standard `main`).
- `scripts/npc_day_parity.py --tolerances scripts/bench/npc-day-parity.tolerances.json`: **100,00%** metrically (`same ZS=100,00%`, `same TA=100,00%`, `same HP=100,00%`, `same inventory=100,00%`, `position p50/p95/max = 0,00/0,00/0,0 м`, `ZS starts=100,00% из 10 470`, `deaths=0`).
- **Ticks for the tics 24 h:** `full_npc_ticks` `48 791 755 → 42 263 765` (**−6 527 990 / −13,4%**), `simplified_npc_ticks` `139 194 166 → 128 832 351` (**−10 361 815 / −7,4%**), total **−16 889 805** missed NPC-tics (plus synchronous skip animation passes).

### 3. Window Vulkan benches on Ryzen (Linux GCC, `WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff`: **15 with**, `Worst events: none`, `far_idle_sleeping=79 → 8`, `far_idle_sleeps=89`, `far_idle_wakes=81`, `far_idle_skipped=4 647`, `society_walk_slots_skipped=1 588`.
- `far-fight`: **16 with**, `Worst events: none`, working with `JIVAT_FAR_FIGHT`, `JIVAT_SOCIETY_WALK=3`, `JIVAT_NPC_PAIR_BOUNDS_FIRST=1`, `JIVAT_NPC_SIDE_PROBE_BLOCKS=2` without regression.
