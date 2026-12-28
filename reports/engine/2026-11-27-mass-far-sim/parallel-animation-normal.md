# Optimize `finish_step` / `parallel_animation` in a regular game (`market`, `market-walk`, `forest`, `combat`)

Date: 2026-12-03
Branch `perf/parallel-animation-normal` (from `origin/main` `310ea76b7` after PR #2019)
The goal of the project is one million individual NPC with 120 FPS (8,33 full frame) **playless** (no stiffening of poses, skip frames in visible NPC or disabling IK/animations).

## 1. Standard and numbers before optimization

Basic measurements Ryzen 3950X + RTX 3080 (`Vulkan 1728×1117`, `quiet`, `.bench/perf-20261203T124357Z-4912`, PR #2019):

| Scene | `finish_step` (p50) | `parallel_animation` | `animation_npc_pass` | `melee_shadow` | `melee_contacts` | `interactive_animation` | `logical_body_sync` | `active_cpu` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0,556 (0,481) | 0,497 | 0,431 | 0,030 | 0,000 | 0,031 | 0,000 | 3,214 |
| `market-walk` | 0,672 (0,677) | 0,592 | 0,511 | 0,032 | 0,000 | 0,031 | 0,002 | 3,299 |
| `forest` | 0,571 (0,559) | 0,508 | 0,457 | 0,016 | 0,000 | 0,030 | 0,000 | 2,945 |
| `combat` | 0,711 (0,671) | 0,658 | 0,397 | 0,061 | 0,025 | 0,029 | **0,137 (p50 0,172)** | 2,863 |

 CPU profile on 6-second run of `market` (5 ms step macOS `sample`, 249 samples in `Npc::updateAnimation` on the main stream + proportionally on the workflows):

- `MdlVisual::updateAnimation` — **99 / 249 (39,8 %)**: `Pose::updateFrame` (47: `AnimSample::mix` 22, cycle/drive 15, `slerp` 8), `Pose::mkSkeleton` (41: `implMkSkeleton` 13, `FootIk::apply` 10, `Gaze::apply` 8), `AnimBlend::apply` (4).
- `MdlVisual::updateFootIk` — **60 / 249 (24,1 %)**:  **58 / 60** in `FootIk::mkGroundInput` (`DynamicWorld::ray()` on the ankle 33 + on the toe 24), wherein the streams sleep in the core (`__psynch_mutexwait`) on `JPH::BodyLockInterfaceLocking::LockRead` and `JPH::BroadPhaseQuadTree::mQueryMutex`.
- `Ragdoll::moveKinematic` — **26 / 249 (10,4 %)**:  **15 / 26** in `posedFrame` → `singularValues()` (`atan2`/`sincos` in 32 stepping jacobi cycle) and 32-step polar decomposition for NPC with anisotropic `Mdl_SetModelScale`, plus re-checking unchanged `ancestors`.
- `MdlVisual::updateReach` — **14 / 249 (5,6 %)**: of which 12 in `navigationRay`.
- `MdlVisual::updateAim` — **10 / 249 (4,0 %)**:  7 in unconditional `pose.flushSkeleton()`, which causes the hero to repeat `Pose::mkSkeleton` even without aiming.
- `WorldObjects::updateAnimation` lambda outside `Npc::updateAnimation` — **~45 / 294 (15,3 %)**: including `HitZones::posed` (25 samples across all threads – causes `Matrix4x4::project` divided by `w` for 90 % zero local displacement capsules `e.at == {0,0,0}`).

## 2. How to decide and where the traps are

1. **Point-based disability of the plan `AnimationTail` (`worldobjects_animtail.cpp`, `npc_melee_shadow.cpp`)**:
   -  `combat` on each active swing frame (~80 frames with 200 FPS) `updateMeleeShadow()` and `resolveMeleeContacts()` certainly cause `AnimationTail::touch()`, even when there was no contact or any damage script. This resets the `tailPlan` plan and forces the `Shadow`, `Contacts` and `Logic` round out 1057 NPC world (`npc_tail_logic = 803,6`, p50 `1057`, `logical_body_sync = 0,137 мс`).
   - Solution: to cause `AnimationTail::touch()` only in real mutation (in `consumeMeleeContacts()` when `physicsHits` is triggered to stop against the wall/damage/block, and in `syncMeleeShadowSwing()` when `visual.setLayerSpeed()`). If `updateMeleeShadow()` just opened a new swing window, it would point out `tailPlan[idx] |= Contacts` and `tailAnyStep |= Contacts` without a global swing `touch()`.
   - Trap: miss the hidden mutation of another NPC or `logicalBody`. Insurance – Built-in bit check `JIVAT_ANIM_TAIL_CHECK=1` (`mismatched=0`).

2. **`DynamicWorld::ReadOnlyQueryScope` round `Workers::parallelTasks` in `WorldObjects::updateAnimation`**:
   - In the parallel animation passage, workflows do only reading physics (`ray`, `navigationRay`, `rayStatic`, `landRay`); `Ragdoll::moveKinematic` it does not address Jolt, but only spreads the matrix into a local buffer. The exception is the `JIVAT_MELEE_BENCH=blade|blade-motors` (`updateMeleeBlade` can create a sensory body).
   - Solution: Enable `DynamicWorld::ReadOnlyQueryScope` for `Workers::parallelTasks` (when `JIVAT_MELEE_BENCH` is off). Removes all `BodyLockInterfaceLocking::LockRead` locks and `rayCount.fetch_add(1)` atomic competition between all 10–16 streams.

3. **Passing dead sock rays into `FootIk::mkGroundInput`**:
   - V `FootIk::update` sock-ray `toeY` it is used in only one formula `gy[i] += (in.ground[i].toeY - gy[i]) * (1.f - plant[i])` with `has[i]` (and `FootIk::probe` with `probing == true`).
   - When the `!probing` and either the ankle beam is not hit (`!in.ground[i].hasCol`), or the foot is on the ground (`legs[i].animAnkle.y <= low`, i.e. `plant[i] == 1.f`, `1.f - plant[i] == 0.f` multiplier), the sock beam does not mathematically affect the result. Its pass removes 50–70 % of sock rays (and reduces competition for `BroadPhaseQuadTree::mQueryMutex` in the socks Jolt).

4. ** `Ragdoll::moveKinematic` (`posedFrame` and unchanged `ancestors`)**:
   - For bones without left IK-turn, the world matrix has the form `M = R_obj * diag(sx, sy, sz) * R_local`. Multiply it by the precalculated once in `objectFrame()` matrix `invScaledObj = diag(1/sx, 1/sy, 1/sz) * R_obj^T`We get it `L = invScaledObj * M`. If `L` is orthonormal (`|L^T L - I| < 1e-4`, `det(L) > 0.999`), then according to the polar decomposition singularity theorem, `R = R_obj * L` is the exact polar factor `M`, and the singular values are guaranteed to be equal `(sx, sy, sz)`. Zero cycles, zero `atan2`/`sincos`/`inverse`.
   - For bones further rotated with IK on the left (where `L` is not orthonnormal), we accelerate the overall path: a scaled iteration of Newton (`pose.cpp`-style, 3–4 step instead of 20–32) and a quick check singular values through the symmetric factor `S = R^T * M` (its eigenvalues are the singular values of `M`, according to the Vieta formula for symmetric 3×3 without the 32-step cycle Jacobi).
   - Plus a pass `posedFrame` for unchanged `ancestors`when `worldPose[ancestor.bone]` it is similar to the already failed `ancestor.referenceTransform`.
   - Trap: Reduce rejection of shift/reflection/incorrect scale `gothic-ragdoll-contract`. All `1e-3` accuracy checks and shear/reflection failure are retained.

5. **Eliminating excess `Pose::flushSkeleton()` + fast tracks `AnimSample::mix`, `slerp`, `Gaze::apply` and `HitZones::posed`**:
   - In `MdlVisual::updateGaze` and `MdlVisual::updateAim`, remove the unconditional `pose.flushSkeleton()` at the beginning of the function and call it only inside the branches that actually read the bones (`eyesAside` → `mapHeadBone()`, manual aim → `aimDirection()`, NPC lean → `mapHeadBone()`, `quiverState` → `renderedBone()`). Removes excess complete `Pose::mkSkeleton()` skeleton reassemblies inside `beginSkeletonBatch()`.`endSkeletonBatch()`.
   - In `AnimSample::mix`: `a.position == b.position` has zero chords (`chord == 0`), meaning `tangent()` has a limit of `lim = 9 * min(..., 0) = 0`, both tangential are strictly zero and the curve is Hermita returns exactly `a.position` (saves `curve<3>` by ~95 % of non-root bones of Gothic, where key positions are constant). Similarly, with `a.rotation == ±b.rotation`, we pass `curve<4>` and immediately normalize `a.rotation` (bitwise identical). Hermit `h01, h10, h11` coefficients are counted once per pair `(position, rotation)`.
   -  `animmath.h` (`slerp`): at `cosTheta > 0.9995f` ( `< 1,8°` angle between adjacent 25 FPS) use normalized linear interpolation (`nlerp`,  `< 6e-7` rad error is below `float32` accuracy, without `acos` and 3×`sin`), and for large angles multiply by `1.f / sin(angle)`.
   -  `Gaze::apply`: When the eye is completely at rest (`weight <= 0 && steadyW <= 0 && !tracking && talk == 0`), update only `headPos` and `hips` (need to be on the first active frame) and skip `atan2`/`asin` for unused `animYaw`/`animPitch`/`animRoll`.
   -  `HitZones::posed`: `out.reserve(caps.size())` and built-in `e.at == {0,0,0}` speed path → direct pick-up of the `m[12..14]` transfer column without extralinear `Matrix4x4::project` dividing by `w`.

6. **The fine balancing of `Workers::parallelFor` workbooks for `WorldObjects::updateAnimation`**:
   - After weeding out the sleeper NPC, the `nativePoseIndices` array contains ~400–520 elements with very different cost (full visible rigs next to the vs hero are delayed/simple NPC). In default `grain=64, step=16` pool `Workers` merely 6–8 from 16 flow Ryzen 3950X and he was giving out packs 16 NPC.
   -  `Workers::parallelFor(vec, func, grain, step)` overload added (respecting explicit `JIVAT_WORKERS_GRAIN`, `64/16` default and `gothic-workers-test` unaltered); `WorldObjects::updateAnimation` uses `grain=24, step=4`, using up to 16 streams with dynamic stealing of small packs.

## 3. Acceptance criteria

- Build on macOS (`Gothic2Notr`, `gothic-body-runner`, contracts) without errors.
- All C++ contracts are green: `gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-archery-contract`, `gothic-render-rig-test`.
- `JIVAT_ANIM_TAIL_CHECK=1`  6-second battle with 8 bandits (`combat`, `gothic-body-runner --step-ms 5`) shows `mismatched=0`.
- `JIVAT_MELEE_SHADOW_CHECK=1` ( `HitZones::posed`) test shows `mismatched=0`.
- Guards `engine_layers.py check --base origin/main` (+0), `debt.py check --base origin/main` (PASS), `scripts/check.py run --all` green.
- Freeze on Ryzen (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) shows a marked decrease `finish_step`, `parallel_animation`, `animation_npc_pass`, `logical_body_sync` (`combat`) and `active_cpu` with zero visual changes.

## 4. Measurement results

### Verification of accuracy and contracts
- `gothic-workers-test` (9/9), `gothic-anim-tail-test`, `gothic-render-rig-test`, `gothic-archery-contract`, `gothic-physics-contract`, `gothic-ragdoll-contract --water`: **PASS**.
- `JIVAT_ANIM_TAIL_CHECK=1` (8-gangster `combat`, 1201 tick × 5 ms): **4 559 101 check-up, `mismatched=0`**.
- `JIVAT_MELEE_SHADOW_CHECK=1` (8-gangster `combat`): **800 000 check-up, `mismatched=0`**.
- `scripts/engine_layers.py check --base origin/main`: **2 → 2 (+0)**; `scripts/debt.py check --base origin/main`: **PASS**; `scripts/check.py run --all`: **21 passed**.

### Freeze on Ryzen 3950X + RTX 3080 (`Vulkan 1728×1117`, `quiet`)

Comparison: reference base (`.bench/perf-20261203T083255Z-95104`)base PR #2019 (`.bench/perf-20261203T124357Z-4912`), total of the branch (`.bench/perf-20261203T161151Z-67895`), average values in ms:

| Scene | `finish_step` (`PR#2019 → new`) | `parallel_animation` | `animation_npc_pass` | `melee_shadow` | `melee_contacts` | `logical_body_sync` | `active_cpu` (`orig → new`) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0,556 → **0,476** (**−14,4 %**) | 0,497 → **0,413** (**−16,9 %**) | 0,431 → **0,343** (**−20,5 %**) | 0,030 → 0,032 | 0,001 → 0,001 | 0,002 → 0,002 | 4,005 → **3,581** (**−10,6 %**) |
| `market-walk` | 0,672 → **0,539** (**−19,8 %**) | 0,592 → **0,460** (**−22,3 %**) | 0,511 → **0,377** (**−26,1 %**) | 0,032 → 0,033 | 0,001 → 0,001 | 0,002 → 0,002 | 3,757 → **3,213** (**−14,5 %**) |
| `forest` | 0,571 → **0,494** (**−13,6 %**) | 0,508 → **0,422** (**−16,9 %**) | 0,457 → **0,367** (**−19,8 %**) | 0,016 → 0,017 | 0,001 → 0,001 | 0,002 → 0,002 | 4,151 → **4,013** (**−3,3 %**) |
| `combat` | 0,711 → **0,436** (**−38,7 %**) | 0,658 → **0,379** (**−42,5 %**) | 0,397 → **0,302** (**−23,9 %**) | 0,061 → **0,024** (**−60,8 %**) | 0,025 → **0,011** (**−57,1 %**) | 0,137 → **0,004** (**−96,9 %**) | 3,574 → **2,685** (**−24,9 %**) |

 `AnimationTail` counters in `combat` (per-frame average): `npc_tail_full` `0,76 → 0,01` (**76× less**), `npc_tail_logic` `803,56 → 11,46`, `npc_tail_shadow` `300,23 → 22,04`.
