# `world_logic` wave 2:  `landRay` cache, stationary fast-path `CharacterVirtual`, O(1) `enableCharacterItems` and `tickNear`

**Goal:** reduce CPU-time of the `world_logic` zone in a normal game (`market`, `market-walk`, `forest`, `combat` at 200 FPS / 5 ms step) without any noticeable player simplifications – without coarsening of postures, without deterioration of the physics of characters and objects and without discrepancies of 24-hour parity NPC.

---

## 1. Baseline (after PR #2021,committee `ed3ffebaa`)

Freeze on Ryzen 3950X (`quiet`, Vulkan `1728×1117`, `.bench/perf-20261203T161151Z-67895/report.json`):

| Scene | `active_cpu` | `world_logic` | `npc_full_tick` | `npc_simplified_tick` | `npc_anim_catchup` | `triggers_tick` | `interactive_tick` | `npc_tick_near` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `market` | 3.581 ms | **0.918 ms** | 0.464 ms | 0.286 ms | 0.045 ms | 0.030 ms | 0.021 ms | 0.010 ms |
| `market-walk` | 3.213 ms | **0.852 ms** | 0.410 ms | 0.307 ms | 0.041 ms | 0.027 ms | 0.019 ms | 0.011 ms |
| `forest` | 4.013 ms | **0.797 ms** | 0.315 ms | 0.327 ms | 0.053 ms | 0.030 ms | 0.022 ms | 0.005 ms |
| `combat` | 2.685 ms | **0.760 ms** | 0.329 ms | 0.304 ms | 0.040 ms | 0.027 ms | 0.020 ms | 0.006 ms |

---

## 2. Profile CPU (macOS `sample`, 6 with simulation on `market`, step 5 ms)

Isa **472** inclusive sample `WorldObjects::tick` after PR #2019 and PR #2021:

1. **`MoveAlgo::tickCharacterVirtual` / `CollisionWorld::VirtualCharacter::move` (`90 / 472 = 19.1%`)**
   - `JPH::CharacterVirtual::ExtendedUpdate()` it is called on every tick even for a fully standing NPC (`displacement == {0,0,0}`) on a stationary static field.
   - In addition, `DynamicWorld::NpcItem::implMoveVirtual` (`dynamicworld_npc.cpp:498-500`) in `accepted == initial` still causes `implSetPosition`, `npcList->onMove`, `bulletList->onMoveNpc`, and in `MoveAlgo::tickCharacterVirtual:792` — `npc.setViewPosition`, which each tick exposes `durtyTranform |= TR_Pos` to standing NPC.
2. **`MoveAlgo::rayMain` → `DynamicWorld::landRay` (`49 / 472 = 10.4%`)**
   -  `movealgo.cpp:1722` cache checks with `physic()->geometryEpoch()`.
   - **Reason 0% hit-rate:** `CollisionWorld::step()` (`collisionworld.cpp:1918`)  `geometryEpoch` increments unconditionally on every physical tick, and `CollisionBody::setObjMatrix()` (`collisionworld.cpp:271`) on every call (including the far-mills/boats `MoveTrigger` and the record of the unchanging matrix). As a result, the cache misses 100% ticks even in stationary NPC.
3. **`WorldObjects::enableCharacterItems` (`46 / 472 = 9.7%`)**
   - Called from `MoveAlgo::tickCharacterVirtual` in any change `origin`.
   - In `skipPlaced == true` (a normal game), `items.findStatic(...)` will bypass the entire KD tree from the ~2331 of the hosted item every time to skip them all (`!(skipPlaced && item.isPlacedItem())`).
4. **`WorldObjects::tickNear` (`29 / 472 = 6.1%`)**
   - Complete double cycle `|npcNear| × |collisionZn|` (~150 NPC × ~150 zones) on each tick  `npc.bBox()` and `npc.centerPosition()` in the inner cycle by zone.
5. **`WorldObjects::tryFarIdle` + `GameScript::monsterRoutineWindowEnd` (`22 / 472 = 4.7%`)**
   - `monsterRoutineWindowEnd` on each call, linearly searches by string comparison in `monsterRoutineWindows`, although the phase has already been found in `nativeRoutinePhases`.
   - `Npc::hasRestingBodyActivity()` calls `isRestingSleepState(aiState.hint)` (`strlen`/`memcmp`) before cheaper checks.
6. **`Npc::tickAnimationTags` → `syncMeleeShadowSwing` (`21 / 472 = 4.4%`)**
   - For every armed man (guardians, paladins, bandits) every tick evokes a tic `syncMeleeShadowSwing()`, which allocates `std::vector<Pose::CombatLayer>` in `pose.combatLayers()`.. even when NPC there's no active impact window `meleeDownStrike == false` and `!visual.pose().isAttackAnim()`.

---

## 3. Architecture and Correctness Invariants

### 3.1. `landscapeStaticEpoch` + shifter `landscapeMask` for `MoveAlgo::rayMain`
- `landscapeMask = C_Landscape | C_Object | C_MovableQuery`  **only** contains static and kinematic bodies (`addCollisionBody`);  Jolt (`C_Item`, `C_Ragdoll`, `C_MovableVob`, fragments) are not included in `landscapeMask`.
-  `CollisionWorld` is introduced:
  - `landscapeStaticEpoch` — grows with `addBody`/`removeBody`/ `scale` change of any body from `landscapeMask`, or when the buffer `movedLandscapeBoxes` (> 64 records is overflowed).
  - `movedLandscapeBoxes` — for each `landscapeMask` body whose position/rotation has changed in `setObjMatrix`, a single unified AABB (`oldBounds ∪ newBounds`, +2 cm) is stored for the entire current era. Since the combined AABB is not cleared between ticks (only when `landscapeStaticEpoch` rises), it remains strictly correct for NPC with any pauses simplified (cadence, scaling, and scaling idle parking): A beam that could have hit the **up to** or **after** body of its shift is guaranteed to cross that AABB and go into the present `landRay`.
  -  `CollisionBody::setObjMatrix` for non-dynamic bodies with unchanged `scale`, `position` and `rotation` skips an extra challenge `SetPositionAndRotationWhenChanged`.
-  `MoveAlgo::rayMain` cache gets caught when `cache.epoch == landEpoch && cache.dy == dy && |cache - pos| <= eps && !overlapsMovedLandscape(...)`.

### 3.2. Stationary fast-path `VirtualCharacter::move` + no-op pass to `implMoveVirtual` / `tickCharacterVirtual`
-  `CollisionWorld` is similarly introduced into `characterStaticEpoch` and `movedCharacterBoxes` for the layer `characterMask` (`C_Landscape | C_Object | C_Item | C_MovableVob | C_Ragdoll | C_Fragment`):
  - `characterStaticEpoch` grows with `addBody`/`removeBody`/change in `scale` of any body in `characterMask`,  `registerRagdoll`/`unregisterRagdoll` or `movedCharacterBoxes` (> 64 records).
  - `movedCharacterBoxes` accumulates AABB -combined `characterMask` bodies shifted through `setObjMatrix`, **also** in `CollisionWorld::step()` (only if `GetNumActiveBodies(RigidBody) > 0` is a regular game 0!) records AABB of active dynamic `characterMask` bodies before and  `system.Update()` (if active > 16 is simply incremental `characterStaticEpoch`). This closes the trap of "a dynamic body falling next to a standing NPC and falling asleep before its next tick".
- `VirtualCharacter::move`  `staticRestValid = true` only marks when the full `ExtendedUpdate` has been completed pure static equilibrium: `seconds > 0`, `displacement == {0,0,0}`, `!attemptedStairs`, `!needsInitialUpdate`,  `passed`/`leaning`/`limitedSteepFaces`, `OnGround`, `!dynamicSupport`, `character.GetPosition() == oldPosition`, `solvedVelocity` are near zero  **everything** active contacts in `GetActiveContacts()` with static bodies (`IsStatic()`).
- On the next call with zero `displacement`, without diagnosis, with the same `maxSlope` and `characterStaticEpoch`, if the extended AABB capsule does not cross `movedCharacterBoxes`, the current active dynamic bodies Jolt (`GetNumActiveBodies`), `ExtendedUpdate` are passed with the return of the exact stored equilibrium result.
-  `implMoveVirtual`: `accepted == initial` (and without `resumeBody`) skips excess `implSetPosition` and `npcList->onMove`; `bulletList->onMoveNpc` is called only when empty `bulletList->body`.
-  `MoveAlgo::tickCharacterVirtual`: `npc.setViewPosition(moved.position)` is only called when `moved.position != npc.position()`.

### 3.3. O(1) `WorldObjects::enableCharacterItems`
-  `WorldObjects` supports a compact list of `unenabledNonPlacedItems` (items in the world with `!isPlacedItem() && !isDynamic()`, in a normal 0–5 game pieces).
- Updates at `addItem`, `addItem(VItem)` (exclusion after `placedZenId`), `takeItem`, world loading and unplaced object physics (`onItemPhysicsDisabled`) shutdown, with lazy cleaning in `enableCharacterItems`.
-  `skipPlaced == true`: An empty list completes `enableCharacterItems` beyond O(1) without bypassing the KD tree; the unempty check only these units of objects.

### 3.4. `WorldObjects::tickNear` — prefiltration union-AABB `npcNear`
- In one pass on `npcNear`, the `(center + off, halfSize)` of each NPC and the total are calculated AABB `[nearMin, nearMax]`.
- `collisionZn` filtered once at the intersection of `[nearMin, nearMax]` (`T_Capsule` is always missed).
- The internal cycle is only carried out on the areas that have fallen into it (usually 0–5 instead of ~150), correctly handling the possible addition/removal of zones from the kolbacks.

### 3.5. `Npc::tickAnimationTags` / `Npc::meleeShadowSettled` + `monsterRoutineWindowEnd` / `hasRestingBodyActivity`
- `Npc::tickAnimationTags` it only calls `syncMeleeShadowSwing()` when `(meleeShadow && meleeShadow->window) || meleeDownStrike || (... && visual.pose().isAttackAnim() && ...)`.
- `Npc::meleeShadowSettled()` he considers an armed man to be a strong `!meleeDownStrike && !visual.pose().isAttackAnim()`.
- `GameScript::NativeRoutinePhase` it stores a direct `const MonsterRoutineWindow* monsterWindow` pointer, which is filled in once in a `loadNativeRoutines()`.
- `Npc::hasRestingBodyActivity()` first checks cheap numerical/vector conditions and before comparing strings, `aiState.hint` checks the prefix `'Z'`.

---

## 4. Acceptance procedure

1. Build on macOS for all purposes (`Gothic2Notr`, `gothic-body-runner`, `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `gothic-anim-tail-test`, `engine-platform-link`, `engine-rpg-link`).
2. All C++ contracts are green (including `gothic-physics-contract` tests of dynamic supports, pushing objects, falling and staircases and `gothic-anim-tail-test`, `gothic-archery-contract`, `gothic-ragdoll-contract --water`).
3.  `JIVAT_ANIM_TAIL_CHECK=1` and `JIVAT_MELEE_SHADOW_CHECK=1` tests on 6-second `combat` (0 discrepancies).
4. `scripts/bench.sh npc-day-parity`  `dev-ubuntu` — 0 of daily parity regressions NPC.
5. `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` —  `world_logic` and `active_cpu` declines in all 4 scenes PR #2021 (`.bench/perf-20261203T161151Z-67895`).
6. garda: `engine_layers.py`, `debt.py`, `check.py`, `commit_identity.py`.

---

## 5. Measurement results

### 5.1. Ryzen 3950X (`quiet`, Vulkan `1728×1117`, `perf-20261203T212513Z-26502` against PR #2021 `perf-20261203T161151Z-67895` and baseline `perf-20261203T083255Z-95104`)

| Scene | `world_logic` (#2021 → wave 2) | `npc_full_tick` | `npc_tick_near` | `finish_step` (#2021 → wave 2) | `active_cpu` (#2021 → wave 2) | `active_cpu` to the extremity base |
| --- | --- | --- | --- | --- | --- | --- |
| `market` | 0.918 → **0.782 ms (-14.8%)** | 0.464 → **0.378 ms (-18.5%)** | 0.010 → **0.001 ms (-87.0%)** | 0.476 → **0.407 ms (-14.5%)** | 3.565 → **3.286 ms (-7.8%)** | 3.990 → **3.286 ms (-17.7%)** |
| `market-walk` | 0.852 → **0.751 ms (-11.9%)** | 0.410 → **0.346 ms (-15.6%)** | 0.011 → **0.001 ms (-87.4%)** | 0.539 → **0.501 ms (-7.1%)** | 3.196 → **3.007 ms (-5.9%)** | 3.743 → **3.007 ms (-19.7%)** |
| `forest` | 0.797 → **0.719 ms (-9.7%)** | 0.315 → **0.277 ms (-11.9%)** | 0.005 → **0.001 ms (-78.4%)** | 0.494 → **0.449 ms (-9.1%)** | 3.998 → **3.966 ms (-0.8%)** | 4.137 → **3.966 ms (-4.1%)** |
| `combat` | 0.760 → **0.712 ms (-6.3%)** | 0.329 → **0.296 ms (-10.1%)** | 0.006 → **0.001 ms (-82.0%)** | 0.436 → **0.419 ms (-3.8%)** | 2.668 → **2.581 ms (-3.2%)** | 3.559 → **2.581 ms (-27.5%)** |

- The bonus on `finish_step` (`-3.8% … -14.5%`) is obtained due to the cutoff of `meleeShadowSettled()` for non-combat armed people and the skip of excess `npc.setViewPosition()` (removes quarter-frame `durtyTranform |= TR_Pos` from standing ones NPC).

### 5.2. Contracts, parity and guards

- **C++-contract (macOS):** `gothic-workers-test` (9/9), `gothic-anim-tail-test`, `gothic-render-rig-test` (38 233) `gothic-archery-contract`, `gothic-ragdoll-contract --water`, `gothic-physics-contract` (including all `CharacterVirtual` tests on dynamic/swinging supports, debris, steps and pushing objects), `engine-platform-link`, `engine-rpg-link` — **everything PASS**.
- **Tail checks of animation and shadow blades (`combat` 6 s, 8 bandits):**
  - `JIVAT_ANIM_TAIL_CHECK=1`: `checked=696214 mismatched=0`;
  - `JIVAT_MELEE_SHADOW_CHECK=1`: `checked=100000 mismatched=0`.
- **24-clock-parity `npc-day-parity` (`dev-ubuntu`, `.bench/npc-day-parity-20261204-002400` vs `.bench/npc-day-parity-20261203-152821`):**
  - `same ZS state`: **100.00%** (`first ZS difference: —`, 0 differences from 304 028 samples,) `same TA`: **100.00%**, `same HP`: **100.00%**, `same inventory`: **100.00%**, `same MOB`: **100.00%** (28 999 / 28 999, `0` discrepancies delayed arrival of `0 / 0 / 0` stuck `0`).
  - Positions `p50 / p95 = 0.00 / 0.00 м` on all 1 052 NPC (`max = 0.0 м` first 7 gaming hours; `simplified` day-by-day `0.00 / 0.00 / 0.1 м`).
  - An important nuance caught during the acceptance: at the first run of `npc-day-parity`, it turned out that the `MoveAlgo::rayMain` intersquadron hit with the `eps = 2 см` threshold forced the team to perform a double-digit test slowly crawling monsters (`MEATBUG`, `YGIANT_RAT`, `WARAN`) reuse old `landRay` at `< 2 см`, A `cache.n = moved.groundNormal` overwriting in `tickCharacterVirtual` wiped out the normal beam. Correction to strict bitwise `cache.{x,y,z} == pos.{x,y,z}` equality for `cache.n = cache.rayN` recovery intersquadron cache (while keeping `<= eps` inside one `geometryEpoch`) completely eliminated the discrepancy.
- **garda:** `engine_layers.py` (`+0`), `debt.py` (**PASS**), `check.py run --all` (`51 passed`), `commit_identity.py` (**PASS**).
