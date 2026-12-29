# Study: `npc_simplified_tick` (`tryFarIdle`, `MoveAlgo::implTick`, preamble `Npc::tick`)

Date: 2026-12-01<br>
Branch: `perf/simplified-tick-hotspots`<br>
Comparison base: `main` (`5ba5554e2`, after PR #1936)

## 1. Measurements and profile `npc_simplified_tick`

Dividing `JIVAT_FAR_CLASS_PROFILE=1` by steady window (150 frames) by `city`, `tower`, `city_scale`:

| Scenario | `far_combat` | `far_graph` | `far_fallback` | `far_mobsi` | `far_idle_sleeping` |
|---|---:|---:|---:|---:|---:|
| `city` (1 053 NPC) | **45.5%** (305/frame, 3.04 µs) | **20.6%** (176/frame, 2.39 µs) | 0% | 1.5% | 359 (285 monster) |
| `tower` (1 053 NPC) | **35.6%** (194/frame, 3.53 µs) | **21.8%** (175/frame, 2.40 µs) | 0% | 1.2% | 683 (491 monster) |
| `city_scale` (2 553 NPC) | 8.0% (306/frame, 3.65 µs) | 16.8% (665/frame, 3.54 µs) | **49.6%** (567/frame, 12.23 µs) | 0.1% | 360 (283 monster) |

Microsecond profile of 50 000 steady-tics `Simplified`-NPC (`city` / `tower` / `city_scale`):

1. **`tryFarIdle()` — 25.8%  `npc_simplified_tick` in `city` (`24.8 мс` vs `71.4 мс` in `stepNpc`, `hits = 66 / 50 000 = 0.13%`), 16.2% in `tower` (`25.1 мс`), `13.7 мс` in `city_scale`**:
   -  `city` 30 000 calls `tryFarMonsterSleep()` **15 355 (51%)** passes all checks and the `owner.rules().monsterRoutineWindowEnd()` call and each frame is discarded at the very end of the `societyVisibilityBlocker` (`camera_visible` / `hero_near`).  **12 912 (43%)** is a monster in `ZS_MM_RTN_REST` with `aivar[19] == 1` (no free FP `ROAM` is available next to it).
   -  `city_scale` 35 000/50 000 ticks - going NPC (`!go2.empty()`), for which `tryFarIdle()` still causes a chain of methods.
2. **`MoveAlgo::implTick()` for standing `Simplified` monsters 26% `Npc::tick` in `city` (`18.6 мс` / 50k), `22.1 мс` in `tower` (`21.9 млн` tick-tick 24h `npc-day-parity`)**:
   - Monsters keep them all the time `weaponState() == WeaponState::Fist`therefore `usesSimplifiedMovement()` return `false` and every shot they go into `MoveAlgo::implTick()` with `dp == {0,0,0}`, `flags == Run`, `pos == cache`, `pos.y == cache.v.y`.
   - Inside `implTick()` certainly `tryMove({0,0,0})` → `tryTranslate()` → `setViewPosition(pos)` (which **frame** pulls `visual.setTextureOwner()` and puts `durtyTranform |= TR_Pos` on a stationary NPC)!, and then `dropRay`/`normalRay`/`waterRay` just for the sake of the `if(dp == Vec3() && pos.y == ground) return false;`.
3. **Idle intermodular calls in preamble and `tickAnimationTags()` in `Npc::tick()` (`pre 13.6 + face 12.2 = 25.8 мс` / 50k in `city`, `42.2 мс` in `tower`, `35.2 мс` in `city_scale`)**:
   - On each tick of each quiet far NPC is called without prior verification: `updateQuiver()` (for all monsters and unarmed without a bow), `tickBodyImpact()` (with `!ragdoll && speed==0 && !spellFlight`), `tickFoodPool()` (at `foodPool.remaining==0`), `tickMeleeParry()` (without mill/pairing and `NoWeapon`), `tickMeleeCharge()` (with `ChargePhase::None`), `tickMeleeAiSpecial()` ( `Special::None`), `tickMeleePosture()` ( `!meleeKnockdown && value==0 && lastHitMs==0`),  `tickAnimationTags()` — `syncMeleeShadowSwing()` for all monsters and unarmed people.

## 2. How to make (100% byte parity, `rpg` layer, without heading edits)

1. **Cache visibility and fast cutoffs in `WorldObjects::tryFarIdle()` (`worldobjects_faridle.cpp`)**:
   -  `FarIdleState` added a `viewGeneration` counter (increment in `updateFarIdleInterest()` for any camera/hero shift) and a flat `visCache` cache over the `npc.societyDispatchIndex` (`{viewGen, seq, pos, rot, midY, radius, visible}`).
   - Right from the start `tryFarIdle()`:
     -  `npc.currentTarget != nullptr || !npc.go2.empty()` output (all three `tryFarIdle` branches require both conditions);
     -  `hero_near` for O(1) before cache (`(hero->position() - pos).quadLength() < FarDistance * FarDistance`);
     - geometrical visibility `farIdle->view->visible(npc)` by `{viewGen, seq, pos, rot, midY, radius}` (both outcomes are cached `visible=true/false`without premature call `mustUpdateAnimation` invisible NPC);  `visible == true` is instant `return false;` to heavy branches and `monsterRoutineWindowEnd()`.
2. **The quick way of standing still in `MoveAlgo::implTick()` (`movealgo.cpp`)**:
   - At `state == Run && dp == Tempest::Vec3() && movementTrace == nullptr && !npc.isPlayer() && !npc.bodySuspended() && !npc.societyWalkOwned() && npc.physic.position() == pos0` and the `cache` and `cacheW` caches match with `pos0` at `pos0.y == cache.v.y` — immediate `return false;` without excess `tryMove({0,0,0})`, `setViewPosition(pos)` (`durtyTranform |= TR_Pos`) and repeat beams.
3. **Quick guards in `Npc::tick()`, `Npc::tickAnimationTags()`, `Npc::updateQuiver()` (`npc.cpp`, `npc_visual.cpp`)**:
   - Online checks before calls `tickBodyImpact`, `tickFoodPool`, `tickMeleeParry`, `tickMeleeCharge`, `tickMeleeAiSpecial`, `tickMeleePosture`, `syncMeleeShadowSwing` and early `updateQuiver()` output in the absence of bow and quiver.

## 3. Acceptance procedure

- The `platform` layer is not affected (`scripts/engine_layers.py` = 2, `scripts/debt.py` = is clean).
- Mac `day30`: 100% byte-in-byte (`cmp`) vs `main`.
- `dev-ubuntu` 24 `npc-day-parity`: 100% byte-byte (`304 317` rows, `12 264` events, 0 differences).
- Ryzen `society-walk-handoff` and `far-fight`: `Worst events: none`.
- Coupled A/B `FrameProfile` (`city`, `tower`, `city_scale`) and 24cost `npc-day-cost.csv` (`dev-ubuntu`): decrease in `npc_simplified_tick`, `npc_full_tick` and `world_logic`.

## 4. Measurement results

### 4.1. Parity and regression

- **Mac `day30`**: `cmp` — **0 difference**  `npc-day.csv` and `npc-day-events.csv` vs `main`.
- **`dev-ubuntu` 24h `npc-day-parity`** (`.bench/npc-day-parity-20261201-103502`  `main` `5ba5554e2` `.bench/npc-day-parity-20261201-075452`, `178 760` steps of the world `14 646 881` full-tics, `47 214 890` simplified-tics):
  - `npc-day.csv`: **100% byte-byte** (`304 317` data strings, 0 differences);
  - `npc-day-events.csv`: **100% byte-byte** (`12 264` events, 0 differences).
- **Ryzen `society-walk-handoff`** (11 s): `Worst events: none`.
- **Ryzen `far-fight`** (10 s): `Worst events: none`.
- **Guards**: `scripts/engine_layers.py` — `2` irregularities (without growth, the `platform` layer is not affected); `scripts/debt.py check --base origin/main` — purely;  `gothic-body-runner`, `engine-platform-link`, `engine-rpg-link` — 0 errors.

### 4.2. 24 `dev-ubuntu` (`npc-day-cost.csv`, 178 760 steps of the world)

| Metric | `main` (`5ba5554e2`) | Branch | Δ |
|---|---:|---:|---:|
| Full time 24h (`wall_s`) | `557.53 с` | `398.21 с` | **−28.6%** |
| Amount of `simplified_tick_ms` (47.21 million tics) | `107.52 с` (`2.277 мкс/тик`) | `75.54 с` (`1.600 мкс/тик`) | **−29.8%** |
| Median 5-min bucket `simplified_tick_ms` | `322.04 мс` | `216.63 мс` | **−32.7%** |
| Amount of `full_tick_ms` (14.65 million tics) | `88.57 с` (`6.047 мкс/тик`) | `66.52 с` (`4.542 мкс/тик`) | **−24.9%** |
|  `simp / full` (normalization by host background) | `1.214` (range `main`: `1.214–1.252`) | `1.136` | **−6.4%** |

_(Optimization `MoveAlgo::implTick`, preamble `Npc::tick` and `updateQuiver` speed up `Full`and `Simplified`; `tryFarIdle` it also reduces `Simplified` by reducing the ratio `simp / full`.)_

### 4.3. Mac couple-to-couple A/B `FrameProfile` (2 × 181 steady frame = 362 frame `main` `5ba5554e2` vs. wicket)

| Scenario | `npc_simplified_tick` med / p25 | `npc_full_tick` med / p25 | `world_logic` med / p25 |
|---|---:|---:|---:|
| `city` (1 053 NPC) | `1059.4 → 860.1 мкс` (**−18.8%**) / `945.0 → 677.0` (**−28.4%**) | `890.2 → 678.5 мкс` (**−23.8%**) / `719.8 → 530.4` (**−26.3%**) | `2375.8 → 1808.8 мкс` (**−23.9%**) / `1928.0 → 1387.8` (**−28.0%**) |
| `tower` (1 053 NPC) | `831.4 → 666.7 мкс` (**−19.8%**) / `624.9 → 550.6` (**−11.9%**) | `453.3 → 369.8 мкс` (**−18.4%**) / `358.4 → 319.2` (**−10.9%**) | `1576.5 → 1214.2 мкс` (**−23.0%**) / `1171.0 → 1038.7` (**−11.3%**) |
| `city_scale` (2 553 NPC) | `5347.0 → 5343.9 мкс` (−0.1%) / `5022.0 → 4996.5` (−0.5%) | `1414.9 → 1410.3 мкс` (−0.3%) / `1283.5 → 1269.3` (−1.1%) | `7562.7 → 7592.1 мкс` (+0.4%) / `6965.2 → 6935.4` (−0.4%) |

- In `city` and `tower`, both passes on Mac were carried at high background load (`load average 26–45`), so the control area `destruction_ns` bullet-hole `city` converged `102.4 → 101.4 мкс` (−1.0%), confirming the actual winnings ~19–28% in `npc_simplified_tick` / `world_logic`.
- V `city_scale` (`2 553` NPC) `npc_simplified_tick` it's almost unchanged because the 66.4% of his time is in the motion (`far_fallback` 49.6% + `far_graph` 16.8% inside `implGoTo()`), not in the test environmenting monsters and `tryFarIdle` is a separate next optimization point.
