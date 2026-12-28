# Architectural step 2: multithreaded read-only preprediction of `MoveAlgo` physics and non-throwing `WayHeights::tryProfile`

Date: 2026-12-02<br>
Basic committ: `1d7e2f186` (after PR #1985, #1988, #1993).

## 1. Profile `world_logic_ns` (standard with numbers)

Live `sample` (1 ms, `gothic-body-runner` on `1d7e2f186`, `NEWWORLD.ZEN`):
- **`city_scale` (`1 448` samples in `WorldObjects::tick`, `1 306` in `WorldObjects::tickNpcs`):**
  - `MoveAlgo::tick` / `MoveAlgo::implTick`: **`626 / 1 306` (`48.0%` everything `tickNpcs`)**:
    - `DynamicWorld::NpcItem::tryMove`: **`250` sample (`19.1%`)** — the main time is spent in Jolt `CollisionWorld::hasCollision` on static geometry of the world.
    - `MoveAlgo::rayMain` → `DynamicWorld::landRay`: **`156` sample (`12.0%`)** — 100% read-only Jolt `BroadPhaseQuadTree::CastRay`.
    - `MoveAlgo::tickCharacterVirtual`: `~90` samples (`6.9%`, only NPC within a radius of 20–22 m from the hero).
    - `MoveAlgo::onMoveFailed` / `testSlide`: `41` sample (`3.1%`).
  - `WayMatrix::groundProfile` → `WayHeights::profile`: **`89` samples (`6.8%` total `tickNpcs`)**:
    - on the edges with a rupture of the support or a change of floor, `WayHeights::profile` shoots to 32+ rays, formats a long line throws `std::runtime_error` (`__cxa_throw` = **`18` sample**!) and **non-cache** – the following calls to the same edge repeat the rays and the exclusion again.
  - Presentation within `Npc::tick` (`updateMouth` / `updateGestures` / `updateBlink` / `updateQuiver`): **`< 1%`** (0 branches ≥ 15 samples).
- **`day30` (`408` real-world simulation samples in `tickNpcs`, without `fflush` test bench):**
  - `MoveAlgo::tick`: **`~200 / 408` (`49%`)** — same `tryMove` + `landRay` + `CharacterVirtual`.

## 2. How it's solved and the traps

### Part A: `WayHeights::tryProfile` + negative cache
- Add `const Profile* WayHeights::tryProfile(..., std::string* error = nullptr)` with in-memory card `failedProfiles` (`ProfileKey → std::string`). The `.profiles` disk cache format does not change.
- `WayHeights::profile(...)` remains a thin wrapper overhead `tryProfile`throwing `std::runtime_error`, therefore all contracts (`gothic-wayheights-contract`) operate unchanged.
- `Npc::implSimpleGoTo`  `owner.tryGroundProfile(..., &error)` is caused instead of `try { owner.groundProfile(...) } catch(...)` — 0 `__cxa_throw` and 0 repeats  32 series of rays on known problem ribs.

### Part B: Biphase motion (`ParallelMovePrefetch` → deterministic `tickNpcs`)
- **Code flow safety check:** `CollisionWorld::updateAabbs()` — hollow `const` no-op; `CollisionWorld::rayCast`, `CollisionWorld::hasCollision`, `CollisionWorld::capsuleBlockEmpty`, `DynamicWorld::landRay`, `DynamicWorld::waterRay`, `Npc::animMoveSpeed`, `Pose::animMoveSpeed` — fully `const` and lock-free parallel reading during `WorldObjects::tickNpcs` (before `CollisionWorld::tick`).
- ** 1 Trap: Mutations of Jolt Bodies during the `tickNpcs`:** early NPC in a tick can open a door (`setObjMatrix`), create a ragdoll, or break a destructible one vob.
  - *Solution:*  `uint64_t CollisionWorld::geometryEpoch` counter incremented on each addition/deletion/shift  Jolt (`CollisionBody` mutators, `createBody`/`destroyBody`, `Ragdoll` creation/deletion/restore, `CollisionWorld::tick`). When consuming the precalculation, `prefetch.epoch == physic->geometryEpoch()` is checked: any change in geometry per 1 clock invalidates the remaining precalculations.
- ** 2 Trap – Deterministic Parity for the Predicted Step Distinguished `dp`:** if a script, turn, or collision with another NPC has changed `pos0`, `to`, `dy` or `stepHeight` even on 1 ULP, presupposition does not apply.
  - *Solution:* each `MovePrefetch` slot stores the exact `(epoch, from, to, count)` keys for `tryMove`, `(epoch, landPos, landDy)` for `landRay` and `(epoch, waterPos, waterStepHeight)` for `waterRay`. Consumption occurs only with an exact bitwise coincidence;  fallback in an instant call to a regular call Jolt.
- **The 3 Trap is the order of `normal` in `DynamicWorld::hasCollision`:** `world->hasCollision` overwrites `out.normal` (not summarizing with `npcList`), so when you hit `k` exactly, the `(hitNormal, hitVob, landCol = true)` substitution gives a bit-identical `CollisionTest`.
- **The 4 Trap: The Boundaries of Layers (`engine_layers.py`):** `DynamicWorld::MoveWorldPrefetch`  `NpcItem::prefetchMove` lives in the `platform` (layer only geometric types and existing ones forward-decl `Interactive*`);  `Npc`/`MoveAlgo` prediction and `Workers::parallelTasks` call live in layer `rpg` (`worldobjects_npctick.cpp`, `movealgo.cpp`). New stratum violations `+0`.
- **The 5 Trap is a hidden exclusive mutex Jolt `BroadPhaseQuadTree::mQueryLocks` and thundering herd `Workers::execWork` (detected alive `sample`):**
  - Even `GetNarrowPhaseQueryNoLock()` in Jolt enters `BroadPhaseQuadTree::{CastRay,CollideAABox,...}`, which takes the `shared_lock lock(mQueryLocks[mQueryLockIdx])`. On libc++/macOS `std::shared_mutex` uses an internal exclusive `pthread_mutex`, what gave **83% time (`708/855` samples)** in `__psynch_mutexwait`/`__psynch_mutexdrop` at 10–16 streams. Solution: `BroadPhase::SetReadOnlyQueries(bool)` in vendored Jolt (similar to existing `CastAABoxNoLock`/`FindCollidingPairs`),  `DynamicWorld::ReadOnlyQueryScope` only switched on for a time, with no parallel mutations guaranteed, plus the `NoLock` pathway in the `CollisionWorld::raySweep`.
  - `Workers::execWork`  `workWait.notify_all()` was called and woke up all 16 pool streams at `taskCount < 16` (on 10-core Mac this caused barrier jumps `p99 = 8–25 мс`). Replacement `notify_one()` flatly `taskCount` I took off the horse races (`max = 1.21 мс` on `city_scale`) and accelerated `parallel_animation_ns` on `5–7%`.
  - With a small number of moving NPC (`< 256`), reading the `Npc`/`MoveAlgo` structures from other cores knocks out the L1/L2 cache of the main stream; the default launch threshold is set in `256` moving NPC.
- **Switch for A/B:** `JIVAT_PARALLEL_MOVE=0` switch off pre-pass; the default threshold `256` (a positive number ≥ 16 sets a clear threshold).

## 3. Implementation plan

1. `WayHeights::tryProfile` + `failedProfiles`, `WayMatrix::tryGroundProfile`, `World::tryGroundProfile`, translation `Npc::implSimpleGoTo`.
2. `BroadPhase::SetReadOnlyQueries` / `PhysicsSystem::SetReadOnlyQueries` (vendored Jolt), `CollisionWorld::geometryEpoch()` + `setReadOnlyQueries(bool)` (`NoLock` c `rayCast`/`raySweep`/`hasCollision`/`capsuleBlockEmpty`); and `DynamicWorld::ReadOnlyQueryScope`; `DynamicWorld::NpcItem::MoveWorldPrefetch`, `prefetchMove()` consumption in `implTryMove()`.
3. `Workers::execWork`:  `notify_one()` Awakening by `taskCount` instead of `notify_all()`  `taskCount < MAX_THREADS`.
4. `MoveAlgo::MovePrefetch` (land + water + world), `prefetchMoveQueries()`, consumption `MoveAlgo::rayMain()` / `waterRay()` / `tryMove()`.
5. `WorldObjects::prefetchNpcMovement()`  work-stealing (4 packs) to `Workers::parallelTasks` ( `n >= 256`, `numWorkers <= maxThreads - 1`) at the beginning `WorldObjects::tickNpcs()`.

## 4. Acceptance criteria

- **100% parity:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` non-timed differences of `FrameProfile`, byte-byte `npc-day.csv` (`2ffbfc2987d0ec49`) and `npc-day-events.csv` (`05b2ec40e6a58e1d`).
  - 24 `npc-day-parity` (`dev-ubuntu`): byte-byte between `JIVAT_PARALLEL_MOVE=0` and `=1` (`npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76` base `1d7e2f186` after PR #1991), free from regression `wall_s`.
- **Contracts and layers:** `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-wayheights-contract`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` (necessarily - the layer is affected `platform`), `engine_layers.py` (`+0`), `debt.py`, `scripts/check.py run`.

## 5. Measurement results

### Mac A/B against base `1d7e2f186` (2 intermittent passageway, `lockstep`, `--game-parity`)

| Scenario | `world_logic_ns` median (before → after) | `npc_full_tick_ns` | `npc_simplified_tick_ns` | `parallel_animation_ns` | Naiming diffs |
|---|---|---|---|---|---|
| **`city_scale`** (1500+ NPC, 241 frame) | **`5832.1 → 4846.8 мкс` (`-16.90%`, `-985 мкс`)** | **`1197.0 → 852.6 мкс` (`-28.77%`)** | **`4146.4 → 2952.0 мкс` (`-28.80%`)** | `1467.9 → 1389.2 мкс` (`-5.36%`) | **`0`** |
| **`day30`** (3726 staff) | **`436.1 → 430.8 мкс` (`-1.21%`)** | `184.8 → 179.3 мкс` (`-3.00%`) | `184.2 → 179.1 мкс` (`-2.77%`) | `256.7 → 239.8 мкс` (`-6.60%`) | **`0`** (CSV byte-byte: `2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) |
| **`tower`** (241 frame) | `924.5 → 929.3 мкс` (`sum -5.32%`, `p2 -8.6%`) | `328.3 → 315.7 мкс` (`-3.84%`) | `505.0 → 477.5 мкс` (`-5.46%`) | `437.5 → 404.0 мкс` (`-7.64%`) | **`0`** |
| **`city`** (241 frame) | quiet `p2`: `1079.7 → 1001.5 мкс` (`-7.2%`) | `p2: 471.3 → 427.6 мкс` | `p2: 500.0 → 465.6 мкс` | `p2: 595.1 → 518.3 мкс` | **`0`** |

- On `city_scale`, parallel pre-pass (`npc_pre_tick_ns = 566 мкс`) shoots `1539 мкс` of single-threaded physics (`full + simp`), yields net **`-985 мкс/кадр` (`-16.9%` `world_logic_ns`, `-14.5%` sum)** gains and scales with increasing number of active NPC.

### 24 ch `npc-day-parity`  `dev-ubuntu` (6 vCPU, headless lockstep)

| Run | `wall_s` | `npc_full_tick_ms` | `npc_simplified_tick_ms` | `npc-day.csv` | `npc-day-events.csv` |
|---|---|---|---|---|---|
| `main` up to PR #1991 (`172022`) | `191.92 s` | `37 320.7 ms` | `29 371.9 ms` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` |
| Branch (`JIVAT_PARALLEL_MOVE=0`, `191850`) | **`184.78 s`** (`-3.7%`) | `36 746.8 ms` | `28 494.2 ms` | **`5dcf93ad69210be0`** | **`7c700f8a7530de76`** |
| Branch (default, threshold `256`, `192836`) | **`189.88 s`** (`-1.1%`) | `36 822.4 ms` | `28 819.4 ms` | **`5dcf93ad69210be0`** | **`7c700f8a7530de76`** |

-  `JIVAT_PARALLEL_MOVE=0`, `=1` (32) threshold and default (threshold 256) **100% byte-like** (`5dcf93ad69210be0` / `7c700f8a7530de76`); hash-shift `172022` induced PR #1991 (`feat/active-ragdoll-v2-stage5`), that further confirmed byte-byte `day40` vs. exact commit `1d7e2f186` (`base == off == on = 469781533db302b1` / `d31dc8fe67221fdb`).

### Contracts, `island.sh` and Guardians

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (`35 233` assertions), `gothic-wayheights-contract` (`5 249/5 249` byte-identical), `gothic-workers-test` (`9` cases), `engine-platform-link`, `engine-rpg-link` — green-eyed.
- `scripts/island.sh` (Ryzen): `passed: true`, `835` assertions, `1 489` traced paths, `forbidden_paths: []`, `failures: []`.
- `scripts/debt.py check --base origin/main` — ok; `scripts/engine_layers.py check --base origin/main` — `2 → 2 (+0)`, `0` platform-file VM; `scripts/check.py run` — `51 passed`.
