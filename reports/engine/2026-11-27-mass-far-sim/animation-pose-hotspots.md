# Optimization `parallel_animation_ns` (`Pose`, `AnimBlend`, `mkSkeleton`, `updateLean`, `noteNpcCellChange`, `syncAttaches`)

Date: 2026-12-02<br>
Base: `origin/main` (`daa0d6fdf`, after PR #1972)<br>
Branch: `perf/animation-pass-pose`

## 1. Purpose and benchmark (with numbers)

After PR #1972 24-hourly  `npc-day-parity` runs on `dev-ubuntu` goes **201.72 with** (`1.128 ms/frame`, `full = 37.58 с`, `simp = 31.07 с`, `other = 133.07 с`),  `parallel_animation_ns` (`animation_npc_pass_ns`) is the second-largest frame time consumer in all 4 scenarios (`FrameProfile`, Mac headless lockstep, steady-state):

- `day30` (3725 steady) `parallel_animation_ns` = **24.6%** frame (`295.2 us` median, `1264.23 ms` total; `animation_npc_pass_ns` `244.7 us`).
- `city` (240 steady) `parallel_animation_ns` = **21.8%** frame (`799.2 us` median, `206.19 ms` total).
- `tower` (240 steady) `parallel_animation_ns` = **25.5%** frame (`536.8 us` median, `188.36 ms` total).
- `city_scale` (2553 NPC, 240 steady) `parallel_animation_ns` = **18.7%** frame (`2312.1 us` median, `587.96 ms` total; `npc_anim_simplified_far2_in_ns` = `7.83 ms` total CPU workmen per frame, `full_normal` = `129 us/NPC`).

## 2. Profiling of `WorldObjects::updateAnimation` (`sample` on Mac, `city_scale`)

 4-second profile `sample` based on PR #1972 (5 292 sample `updateNpc` all the streams 2 195 in `Npc::updateAnimation`) highlighted by 6 precision hotspots:

1. **Re-assembly of `Pose::mkSkeleton` and `pushBodyPose` inside `Npc::updateAnimation`** — `Pose::updateLean` (`209` samples, including `200` in the `mkSkeleton`!), `MdlVisual::setObjMatrix` (`11` samples in `city_scale`, `7` in Q `day30`).
   - `visual.setObjMatrix(pos, false)` it was called up to `visual.beginBodyPoseBatch()`, making it superfluous `pushBodyPose()`.
   - `visual.updateLean` it was called after `visual.updateAnimation` (which has already caused `pose.mkSkeleton(pos)`), and when the tilt changes (every NPC!) `Pose::updateLean` calls `mkSkeleton(pos)` **second-hand** per frame — although `Lean::update` does not read at all `pose.tr[]`! Similarly, `updateFootIk` / `updateAim` / `updateGaze` / `updateFlinch` / `updateReach` were reassembled immediately each time, instead of being lazyly reset before the next active reader `tr[]`.
2. **Disabled affinity path in `Tempest::Matrix4x4::mul` (`NvMultMatf`) and offline `mkMatrix()` in `Pose::implMkSkeleton`** — `515` samples (`~400` in `NvMultMat4x4f`, `85` in `mkMatrix`), plus `38` samples in `Pose::mkBaseTranslation` (causing `rootNode()` → `mkMatrix()` to read a single column position).
   -  `Tempest`'s `NvMultMatf` (`matrix.cpp:243-248`) has a `a[2][3]==0.0f && a[2][3]==1.0f` typo, which is why the condition is always false and every bone in every NPC performs extra-line 64 multiplication 4×4 via a temporary buffer instead of affinity 3×4 (36 multiplications).
3. **Idle operation of `AnimBlend::apply()` and `AnimBlend::drive()` in the established mode** — `338` sample (`15.4%` from `Npc::updateAnimation`)of them `307` (`91%`) outside `prepare`/`begin`.
   - `drv` it stores 80-byte `Driver`,  `prepare` can only read `seq`/`sAnim`/`out` (24 byte). Each frame is a copy of ~4 KB of `Driver` structures and scans all `cur`/`drv`/`off`, even when no bone has switched and no active mixing is present.
4. **Competition for `npcCellChangeLock` mutex in `WorldObjects::noteNpcCellChange` between animation workers** — `102` sample (`54` in `updateAnimation` + `48` in `npc_visual.cpp:980`).
   - All `Workers::parallelTasks` streams fight for one `std::mutex` when NPC transitions to/from delayed animation.
5. **Empty `Effect::setObjMatrix` in `MdlVisual::syncAttaches()` and idle `BowDraw::hold()`** — `~65` samples in `Effect::syncAttachesSingle` + `Sound::setPosition` on empty `pfx.view`/`hnpcVisual.view`,  `33` sample in `BowDraw::hold()` (`compose(rotationOf(object), ...)` on each NPC,  `BowDraw` is only active in the onion player).
6. **Extra `mix()` / `slerp()` and Extra `acos`/`sin` in `Pose::updateFrame` (`336` samples `166` in `slerp`, `65` in `AnimSample::mix`)**:
   - For static bones (matching keys `a == b` or `t == 0`) was called offline `slerp` with `std::acos` and 3× `std::sin`,  `AnimSample::mix` at `t == 0` was considered 4 tangents and Hermitian polynomial for zero displacement.

## 3. Implementation plan (100% exact equivalence)

1. In `Npc::updateAnimation`: Move `visual.beginBodyPoseBatch()` to `if(durtyTranform || walkInterval)`; update `Lean` (without immediate `mkSkeleton`) to `visual.updateAnimation` (with `!frozen && !ragdoll`), a for `FootIk`/`Aim`/`Gaze`/`Flinch`/`Reach` enter packet  `Pose::beginSkeletonBatch()` / `flushSkeleton()` / `endSkeletonBatch()` reset (reset before any active pass reading `tr[]`, and once before `updateLyingVisualHeight`/`living->moveKinematic`/`endBodyPoseBatch`).
2. In `Pose::implMkSkeleton`: Incorporate `mulAffine` / `mulSample` affinity multiplication directly into the (bone cycle with precise order of operations under the scalp `-ffp-contract=off`); in `Pose::mkBaseTranslation()` read root position directly from `base[id].position` / `nodes[id].tr` without `mkMatrix`.
3. In `AnimBlend`: narrow `drv` to 24 byte `PrevDriver`, add counters `dirtyDrivers`, `activeOffsets`, `drivenCount`; in `drive()` pass record `cur[bone]` coincidentally `cur` and `drv`;  `apply()` at `!dirtyDrivers && activeOffsets == 0 && external.empty() && !externalDriven && now >= outTime` only make tight copying `last`/`out`.
4.  `WorldObjects::updateAnimation` / `noteNpcCellChange`: during `inAnimPass`, mark `npc.npcPassCellChange = true` without `npcCellChangeLock`, expose the `AnimationTail::CellChange` bit in `tailPlan` and reset it to `npcCellChanges` on the main stream immediately after completion `Workers::parallelTasks`.
5.  `MdlVisual::syncAttaches()`: Do not call `setObjMatrix` on empty `pfx.view` and `hnpcVisual.view` (and add early output to `Effect::setObjMatrix` for empty effect);  `BowDraw::hold()`: Early output if `!trackMetrics && !holding && !capture && !active && !(align>0.f) && !(weight>0.f) && !(relBack*relFade>0.f)`.
6. Transfer `mix` / `slerp` / `mkMatrix` online to `animmath.h` with accurate `a == 0.f` fast paths/equal keys; in `AnimSample::mix` add a precise fast path `t == 0.f`.

## 4. Acceptance criteria

- **Precise parity:** 100% byte matching `npc-day.csv` and `npc-day-events.csv` (`day30` and Q 24h `dev-ubuntu` `npc-day-parity`), matching `npc-scale-end.json`/`npc-scale-steady.json` and all non-temporal counters `FrameProfile`.
- **Contracts and the island:** `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py` (`+0`), `scripts/debt.py`, `python3 scripts/check.py run`,  **run-through island Ryzen** (`scripts/island.sh`, because the layer is affected `platform`: `pose.*`, `animblend.*`, `animmath.*`, `animsample.*`, `bowdraw.*`).
- **Measurable acceleration:**  `parallel_animation_ns` / `animation_npc_pass_ns` decrease by Mac (`day30`, `city`, `tower`, `city_scale`) and `wall_s` / `other_wall` decrease by 24h `dev-ubuntu` `npc-day-parity`.

## 5. Measurement results

### 5.1. Alternating A/B on Mac (2 pass: `before→after→after→before`, `gothic-body-runner --game-parity --mode lockstep`)

| Scenario | `parallel_animation_ns` (med / sum) | `animation_npc_pass_ns` (med / sum) | `npc_anim_simplified_far2_in_ns` (sum) | Parity |
|---|---|---|---|---|
| `day30` (3726 to.) | `276.4 → 260.9 us` (**-5.6%**) / `1184.3 → 1043.6 ms` (**-11.9%**) | `231.4 → 217.0 us` (**-6.2%**) / `1000.2 → 867.1 ms` (**-13.3%**) | `167.1 → 123.7 ms` (**-26.0%**) | `npc-day.csv` (`2ffbfc2987d0ec49`) and `npc-day-events.csv` (`05b2ec40e6a58e1d`) by byte; `0` timeless divergences |
| `city` (241 to.) | `689.9 → 591.8 us` (**-14.2%**) / `191.2 → 161.3 ms` (**-15.6%**) | `614.4 → 521.8 us` (**-15.1%**) / `161.3 → 134.7 ms` (**-16.5%**) | `455.9 → 324.2 ms` (**-28.9%**) | `0` timeless divergences |
| `tower` (241 to.) | `660.2 → 538.9 us` (**-18.4%**) / `196.8 → 161.2 ms` (**-18.1%**) | `562.8 → 464.3 us` (**-17.5%**) / `164.1 → 131.7 ms` (**-19.8%**) | `196.7 → 136.9 ms` (**-30.4%**) | `0` timeless divergences |
| `city_scale` (2553 NPC, 241 to.) | `1806.3 → 1670.5 us` (**-7.5%**) / `473.3 → 462.6 ms` (**-2.3%**) | `1651.5 → 1516.8 us` (**-8.2%**) / `425.4 → 407.0 ms` (**-4.3%**) | `1814.8 → 1464.0 ms` (**-19.3%**, med **-23.6%**) | All `npc-scale-steady.json` counters are identical; `JIVAT_ANIM_TAIL_CHECK=1`: `checked=2340567 mismatched=0`;  full-tier NPC (`id=10363`) crossed `x=25600.0` a frame earlier lack of FMA in `pose.cpp` (`-ffp-contract=off`) vs. `Tempest/matrix.cpp`  arm64 |

In addition to the buckets of animations of the workmen (`day30` p1): `npc_anim_simplified_far2_out_ns` **-25.3%**, `npc_anim_full_far2_out_ns` **-20.7%**, `npc_anim_full_normal_out_ns` **-28.2%**, `npc_anim_full_normal_in_ns` **-11.2%**.

### 5.2. 24- `npc-day-parity` on `dev-ubuntu` (`178 759` frames, `304 317` strings, `12 264` events)

- **Byte parity:** `npc-day.csv` (`b33fe7f9dc15f308`), `npc-day-events.csv` (`be8cefbe4093e9b7`), `0` non-Timely Differences in `npc-day.json` vs. Base PR #1972 (`.bench/npc-day-parity-20261202-082120`).
- **Time (`.bench/npc-day-parity-20261202-103356`):** `wall_s` `201.72 → 201.42 с` (`1.128 → 1.127 ms/frame`), `other_wall` `133.07 → 131.44 с` (**-1.63 with**, `-1.2%`; background `+1.33 с` on `full+simp`).

### 5.3. Contracts, layers and independent island

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (35 233 assertions) — green.
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py check --base origin/main` (`2 → 2`, `+0`), `scripts/debt.py check --base origin/main`, `python3 scripts/check.py run` (27/27) — green.
- `scripts/island.sh`  Ryzen: `island_program` `passed: true` (`835` ), `forbidden_paths: []`.
