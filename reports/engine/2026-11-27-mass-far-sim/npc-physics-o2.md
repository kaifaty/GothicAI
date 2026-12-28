# Study: Quadratic passages of physics NPC (`DynamicWorld::tick`, `clipNpc`, `tickAabbs`)

Date: 2026-11-30
Branch: `perf/far-full-and-sleep-body`
Comparison base: `main` (`b3dede371`, after PR #1928)

## 1. How it works now and what numbers

Audit `Full`-NPC in `NEWWORLD.ZEN` (photo `t=60m` `npc-day.csv`) showed:
- In the dash `NpcSimTier::Full` are 252–342 `AiFar2`-NPC (range 59–267 m median 147 m) because `NpcSimTiers::desired()` (`Jivat/common/world/npcsimtier.cpp:76-77`) tied to `ChunkResidency::State::Near` (ring of entry 128 uh, exit 192 m). This binding is secured by the `Jivat/tests/worldbase_contract.cpp:723-728` contract, so you can not change the radius of `Full`.
-  `FrameProfile` after PR #1925 and PR #1928 showed what physics (`DynamicWorld::tick`) and `moveVirtual` grow squarely out of number NPC (`city` 1 053 NPC vs `city_scale` 2 553 NPC):
  - `physics` (minus cloth/water/destruction): `city` 0.51 ms, `tower` 0.35 ms `city_scale` **1.75 ms** (growth ×3.4 with population growth ×2.4).
  - `npc_full_tick`  `npc_simplified_tick` causes `DynamicWorld::NpcItem::moveVirtual()` to move NPC.

 `Jivat/common/physics/` code analysis reveals three specific square/extra pass:

1. **`DynamicWorld::tick()` → `finishNpcSupport` → `carryVirtual` → superfluous `clipNpc` (O(N²) on shot-by-frame)**
   - `Jivat/common/physics/dynamicworld.cpp:737-744` in each frame, he collects all of them NPC  `npcList->body` and `npcList->frozen` with `virtualCharacter != nullptr && !npcUsesSimplifiedMovement` (~700 NPC in `city`, ~1 600 in `city_scale`) and causes `host->finishNpcSupport(*npc, dt)` → `MoveAlgo::carryCharacterVirtual(dt)` → `NpcItem::carryVirtual(dt)` → `implMoveVirtual({}, dt, ..., carry=true)`.
   -  `Jivat/common/physics/dynamicworld_npc.cpp:373-379` **up to** calls `obj->virtualCharacter->carry(dt)` are called `clipNpc(initial + displacement, ...)`.
   - Primary `carry == true`:
     - `displacement == {0,0,0}`,  `clipNpc(initial, ...)` cannot mathematically cut off any neighbor (`depth > depth + 0.01f` is always false);
     -  `requested` results are not transmitted to `carry(dt)`;
     - in 99.999% frames, all characters stand on a static landscape (`carry(dt)` returns `supportMoved = false` on the first lines).
   - Bottom line: ~737 thousand iterations/frames in `city` and **~4.1 million iterations/frames** in `city_scale` are thrown away on every frame within the zone `physics`.

2. **`clipNpc()` in `implMoveVirtual()` (O(N²) each `moveVirtual`)**
   - `Jivat/common/physics/dynamicworld_npc.cpp:307-325` for each `moveVirtual()` (and twice per step: `request` and `resolved`) makes a complete linear scan of both `npcList->body` and `npcList->frozen` lists, although:
     - `npcList->body` already indexed by the `NpcContactGrid` (`cells`, 512 cm cell, returns the sorted slot list in exact original order);
     - `npcList->frozen` sorted by `x` (except for a rare frame of teleport frozen NPC to the nearest `tickAabbs()`).
   - In addition, with `obstacles.empty()` (~95% calls), `clipNpc()` still turns the cycle of stepping with `implSetPosition()` and `cells->move()` calls for the sake of return `initial + delta`.

3. ** `frozen` Unconditional Sorting in `NpcBodyList::tickAabbs()` (`O(N log N)` on each frame)**
   - `Jivat/common/physics/dynamicworld_internal.h:608-644` each frame passes all `frozen` and causes `adjustSort()` (`std::sort`  1 000–2 500 records + `frozen`), even if no NPC has entered or left `frozen`.

## 2. How to decide and what traps

- **Tracking of dynamic support in `CollisionWorld::VirtualCharacter`:**
  - `state.ground` changes exactly in 4 places `collisionworld_character.cpp`: `move()` (strings 826–833), `carry()` (920–927), `setPosition()` (515 string) and `~VirtualCharacter()` (row string destructor 488).
  -  Jolt `EMotionType::Static` never switches to dynamic (`SetMotionType` in `ragdoll.cpp` switches only `Kinematic <-> Dynamic` in both cases `IsStatic() == false`).
  - Store `bool groundDynamic = false` on `VirtualCharacter::Impl` and `size_t dynamicSupportCount = 0` counter on `CollisionWorld::Impl`.
  - If `world->hasDynamicCharacterSupport() == false`, `DynamicWorld::tick()` skips the `riders` cycle by O(1). If there is a dynamic support, only characters with `hasDynamicSupport() == true` are checked, and in `implMoveVirtual()`, a useless pre-call is missed in `carry == true`  `clipNpc`.
- **Trap in `NpcBodyList::onMove()` (checked by the `Jivat/tests/physics_contract_npc.cpp:215-231`):**
  -  `onMove()` `(frozen[i-1].x < x) && (x < frozen[i+1].x)` Testing Uses Old `x = fr.x` Before Recording `fr.x = fr.body->pos.x`. Contract test `physics_contract_npc.cpp:227-231` **plainly** this is the first step (in the same behavior `x` neighbor's body remains in `frozen`and only at the next step will it be transferred to `body`).
  - Therefore, the condition of awakening in `onMove()` **unchangeable**. Instead, we track the `frozenSorted` flag: if the `fr.x = fr.body->pos.x` record breaks the monotony with neighbors, we will put it on the map `frozenSorted = false; frozenDirty = true;`.  `frozenSorted == true` `clipNpc` makes `std::lower_bound`/`std::upper_bound` by `frozen` (exact initial order) in a rare post-transport frame (`!frozenSorted`) safely rolls back to the `frozen` line scan to the nearest `tickAabbs()`.
  - Also, when returning early to the `NpcItem::setPosition()` (`walk && walkPhysicsFrame == walk->visibleFrame()`) synchronize `frozen[i].x` with  `lastMove`/`frozen` must be maintained without changing the `frozen[i].x == frozen[i].body->pos.x`.
- **Order of obstacles in `clipNpc`:**
  - `NpcContactGrid::candidatesBox()` sorts slots by ascending (like `candidates()`), so the order of brute `body` and `frozen` is completely the same as the line scan - when you simultaneously collide with two NPC, the same neighbor is selected.
  - Reuse `mutable std::vector<size_t> querySlots` to `NpcBodyList` to remove allocations on every call `clipNpc` / `hasCollision`.

## 3. Acceptance procedure

1. **Physics and layers contracts:**
   - `gothic-physics-contract` (including tests of movable supports and `physics_contract_npc.cpp`) — 100% pass.
   - `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py`, `scripts/debt.py` — 0 newer.
   - **`scripts/island.sh` on Ryzen** (we must, because we are correcting the files of the layer `platform`: `Jivat/common/physics/*`).
2. **Byte-byte parity of simulation:**
   - Mac `day30` — 0 differentiation `main` (`b3dede371`).
   - 24- `npc-day-parity` on `dev-ubuntu` — 0 differences (`cmp` by `npc-day.csv` / `npc-day-summary.json`) from the reference `.bench/npc-day-parity-20261130-230323`.
   - Benchie on Ryzen: `society-walk-handoff`, `far-fight` — `Worst events: none`.
3. **Performance measurement (`FrameProfile`):**
   -  `physics` (`DynamicWorld::tick`) and `npc_full_tick` decrease in `city`, `tower`, `city_scale` (A/B in one machine, without background)noise, plus run time 24h `npc-day-parity` on `dev-ubuntu`.

## 4. Measurement results

### Contracts, layers and island
- `gothic-physics-contract`: **passed** (all `VirtualCharacter` contracts, movable supports, wreckage and `physics_contract_npc.cpp`).
- `engine-platform-link`, `engine-rpg-link`: **passed** (25 / 26 mixed objects checked).
- `scripts/engine_layers.py`: **2 breach** (0 new).
- `scripts/debt.py check --base origin/main`: **purely**.
- `scripts/island.sh`  Ryzen (mandatory `platform`): **passed** (`835` checks `0` Prohibited Ways from `1 488`, `0` Errors).

### Bypass parity and benchy
- Mac `day30`: **100% byte-byte** (`cmp` 0 differences in `npc-day.csv` and `npc-day-events.csv`) relative to `main` (`b3dede371`).
- `dev-ubuntu` 24 `npc-day-parity` (`.bench/npc-day-parity-20261130-235705` vs standard `main` `.bench/npc-day-parity-20261130-230323`):
  - **100% byte-byte**: `304 317`  `12 264` events, 0 differences (`cmp`).
  - `world_ticks=178 759`, `npc_full_ticks=14 646 881`, `npc_simplified_ticks=47 214 890` — match-up.
  -  `dev-ubuntu` (`545.4 с` vs `438.8 с`) wall time was noisy by background load host (proportionally increased and `npc_simplified_tick_ms`, where `moveVirtual` is called only in 0.003% ticks).
- Ryzen `society-walk-handoff`: exit 0, `Worst events: none` (11 s).
- Ryzen `far-fight`: exit 0, `Worst events: none` (10 s).

### Mac `FrameProfile` (quiet run, average steady-window `frames 100..end`, ms/frame)

Comparison with quiet measurement `pr1925` (`world-prof/after_final`):

| Scenario | Metric | `pr1925` (ms) | After () | Delta |
|---|---|---:|---:|---:|
| `city` (1 053 NPC) | `finishNpcSupport` (`post_destr`) | 0.0395 | **0.0002** | **−99.6%** |
| `city` | `physics` | 0.951 | **0.941** | **−1.1%** |
| `city` | `npc_full_tick` | 0.636 | **0.603** | **−5.3%** |
| `tower` (1 053 NPC) | `finishNpcSupport` (`post_destr`) | 0.0126 | **0.0001** | **−99.5%** |
| `tower` | `physics` | 0.447 | **0.413** | **−7.7%** |
| `tower` | `npc_full_tick` | 0.387 | **0.344** | **−10.9%** |
| `city_scale` (2 553 NPC) | `finishNpcSupport` (`post_destr`) | 0.1072 | **0.0002** | **−99.8%** |
| `city_scale` | `physics` | 2.298 | **2.171** | **−5.5%** |
| `city_scale` | `npc_full_tick` | 1.702 | **1.541** | **−9.4%** |
| `city_scale` | `npc_simplified_tick` | 5.590 | **5.501** | **−1.6%** |

### Finding a way to take the next step
In `city_scale`, the main remaining portion of `physics` is up to `destruction` (`pre_destr = 2.106 мс`,  `0.876 мс` in `city`) includes passing through sleeping objects in `CollisionWorld::tick()` (`collisionworld.cpp:1765`), where `body->keepSleepingItem()` (linear scan of everyone `virtualCharacters`) is called **up to** cheap-check `isPlacedItem(*item)` This is a clear candidate for the next separate PR.
