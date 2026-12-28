# Profile and Optimization of the CPU Step of the World Outside `Npc::tick`

## Source profile (`JIVAT_ENABLE_FRAME_PROFILE=ON`, Mac, lockstep 33 ms)

After enabling `JIVAT_FAR_IDLE` and `JIVAT_FAR_MONSTER`, the full profile is removed by default CPU zone on `NEWWORLD.ZEN` (151 fixed frame after 90 frames warm-up):

| Zone CPU | `city` (1 053 NPC) | `tower` (1 053 NPC) | `city_scale` (2 553 NPC) | Reason |
|---|---:|---:|---:|---|
| **All shots (mean / p50)** | **5,445 / 5,351 ms** | **3,682 / 3,495 ms** | **16,760 / 16,203 ms** | — |
| `world_logic` (`Npc::tick` + rest) | 2,200 ms | 1,586 ms | 8,646 ms | `Full` 0,813 + `Simplified` 0,905 + `interactive_tick` 0,271 |
| `parallel_animation` | 1,407 ms | 0,894 ms | 3,313 ms | `animation_npc_pass` 0,981 + `interactive_anim` 0,195 + `melee_shadow` 0,193 |
| `physics` | 1,083 ms | 0,522 ms | 2,378 ms | **`prepare` 0,484** + `cloth` 0,341 + `destruction` 0,105 + `water` 0,063 |

### Top-3 specific bottlenecks outside `Npc::tick`

1. **`physics -> prepare` (`WorldObjects::prepareRagdolls`): `0,484 мс` (`city`), `0,431 мс` (`tower`), `1,911 мс` (`city_scale`)** — 45–80% physics!
   - The cycle beats everyone NPC including 500–600 sleeping (`societySleeping`) and all `Simplified`-NPC non-graphic motion (`usesSimplifiedMovement() == false`, such as monsters and mobsy clones).
   - `Npc::updateRagdollQuestAnchor()` every 250 ms lets **two-ray Jolt (`landRay` + `waterRay`)** even under stationary standing NPC.
   - `Npc::prepareRagdoll()` causes `physic.setEnable(true)` (within `resumeBody()`) on every frame in every living NPC, even when the body is already on.

2. **`melee_shadow` (`Npc::wantsMeleeShadowBody`): `0,193 мс` (`city`, `536,6` NPC/frame), `0,597 мс` (`city_scale`, `1 337,6` NPC/frame) + workflows `prepareMeleeShadowBody`**
   - With `meleePhysicsHits` on, each peaceful unarmed NPC in `AiFar2` (> 60 m) with no combatants in sight at each posture update, a 6-capsule shadow body is collected and published in the posture Jolt.
   - `WorldObjects::pinAnimationLodTargets()` already finds all fighters with weapons and flags their targets and neighbors in `BladeReach` (4 m) with a flag `animLodTargeted`. In addition, we will include in `fighters` a player with a naked gun and all NPC with an open gun `hasMeleeWindow()`.

3. **`interactive_tick` (`0,271 мс`) + `interactive_animation` (`0,195 мс`) = `0,466 мс/кадр` (8,6% frame `city`)**
   - `Interactive::tick` parked only objects in `state == -1` (`632,5` from ~1 100), leaving ~470 quiet objects without the user (`state >= 0`: open doors, chests, fires, braziers without `rewind`/`Quit`) to twist the check every frame.
   - `Interactive::updateAnimation` summoned ~1 100 all parked objects including static (`type != M_Mdl` or 1-framework idle-no effects/sounds posture).

## Acceptance criteria

1. **100,00% bit-parity:** `npc-day-parity` (Mac 30 mine `dev-ubuntu` 24 h. comparison `main`), `society-walk-handoff`, `far-fight` (`melee` - The shadow bodies and contacts of the fighters are unchanged), `gothic-physics-contract`.
2. **Measured decrease in CPU by `FrameProfile`:** fall of `prepare`, `melee_shadow`, `interactive_tick`, `interactive_animation` and total frame time in `city`, `tower` and `city_scale`.
3. **Window Vulkan benches on Ryzen (Linux GCC):** `society-walk-handoff`, `far-fight` and `melee-far` without regression (`Worst events: none`).

## Implemented features

1. **`prepareRagdolls` + anchorage (`worldobjects.cpp`, `npc.h`, `npc_ragdoll.cpp`)**
   - `WorldObjects::prepareRagdolls()` omits the sleeping `npc->societySleeping` (together with the `farOpponent`).
   - `Npc::prepareRagdoll()`  `Npc::prepareLivingBody()` is immediately available for `NpcSimTier::Simplified` without active ragdoll/fall/return/flying arrows/living body; `physic.setEnable(true)` it is only called when `!physic.isEnabled()`.
   - `Npc::updateRagdollQuestAnchor()` caches the last verified point (`ragdollQuestSamplePos`) and passes both Jolt (`landRay` + `waterRay`), if NPC has not moved by ≥ 1 cm (including previously deflected surfaces, with 250 ms).

2. **`melee_shadow` peacefully `AiFar2` (`npc_melee_shadow.cpp`, `worldobjects.cpp`)**
   - `Npc::wantsMeleeShadowBody()` returns `false` to `AiFar2` NPC without `currentTarget`, without `animLodTargeted`, without weapons (or peaceful monster outside of the attack animation) when the tracing and the tracing are turned off `NpcMeleeShadow::checking()`.
   - `WorldObjects::updateAnimation()`  `pinAnimationLodTargets()` is always invoked when `meleeBladeShadow` / `meleePhysicsHits` is turned on, and `pinAnimationLodTargets()` includes `fighters` and active fighters `hasMeleeWindow()`.

3. **`Interactive` parking + `Pose` 1-frame idle + `FirePlace::setState` (`interactive.*`, `objvisual.*`, `mdlvisual.*`, `pose.*`, `animationsolver.h`, `worldobjects_animtail.cpp`)**
   - `ObjVisual::isAnimIdle()` checks for the absence of transitions (`!pose.hasLayerTransitions()`) instead of the human flag `AnimationFlags::IDLE`, which most `S_S0`/`S_S1` cycles do not have chests/doors/torches/bonfires.
   - `Interactive::tick()` parks any object without a user (`p == nullptr`) in `!pendingRewind && !loopState && tickCount >= waitAnim && visual.isAnimIdle()` (including `state >= 0`).
   - `Interactive::setState()` it comes out immediately at `st == state`, eliminating the re-creation of `FirePlace::fireVobtree` (`VobBundle`) every frame of occupied fires/stoves.
   - `Pose::update()` resets `needToUpdate` after the first 1 frame animation (`numFrames == 1`) to make the `if (numFrames == 1 && !needToUpdate) continue;` pass work.
   - Parked objects with settled static visual (`ObjVisual::isStaticIdle()`) expose `animStatic` and skip `updateAnimation(dt)`, and `WorldObjects::updateAnimationTail()` bypasses the remaining ~75 active interactives without overhead `parallelFor`.

## Measurement results

### 1. `FrameProfile` at Mac (`NEWWORLD.ZEN`, lockstep 33 ms 151 fixed frame after 90 frame warm-up)

Calm run (`after_final` vs. `baseline` on `8ed1fb7e4`):

| Scenario/zone CPU | Do (`8ed1fb7e4`) | After | Delta | % |
|---|---:|---:|---:|---:|
| **`city` (1 053 NPC) — `world_step` mean / p50** | **5,241 / 5,153 ms** | **3,367 / 3,335 ms** | **−1,873 / −1,818 ms** | **−35,7% / −35,3%** |
| `city` — wall (241 step) | 1 770 ms | 1 258 ms | −512 ms | −28,9% |
| `city` — `prepare` | 0,484 ms | 0,138 ms | −0,346 ms | −71,6% |
| `city` — `melee_shadow` (`npc_tail_shadow`) | 0,193 ms (536,6) | 0,017 ms (40,2) | −0,176 ms (−496,4) | −91,4% |
| `city` — `interactive_tick` (`interactive_parked`) | 0,271 ms (632,5) | 0,026 ms (924,5) | −0,245 ms (+292,0) | −90,4% |
| `city` — `interactive_animation` | 0,195 ms | 0,040 ms | −0,155 ms | −79,5% |
| **`tower` (1 053 NPC) — `world_step` mean / p50** | **3,508 / 3,342 ms** | **2,277 / 2,174 ms** | **−1,231 / −1,167 ms** | **−35,1% / −34,9%** |
| `tower` — wall (241 step) | 1 454 ms | 943 ms | −511 ms | −35,1% |
| `tower` — `prepare` | 0,431 ms | 0,101 ms | −0,330 ms | −76,5% |
| `tower` — `melee_shadow` (`npc_tail_shadow`) | 0,082 ms (239,0) | 0,009 ms (24,9) | −0,073 ms (−214,2) | −88,6% |
| `tower` — `interactive_tick` (`interactive_parked`) | 0,244 ms (632,5) | 0,023 ms (924,5) | −0,221 ms (+292,0) | −90,8% |
| `tower` — `interactive_animation` | 0,160 ms | 0,032 ms | −0,128 ms | −80,1% |
| **`city_scale` (2 553 NPC) — `world_step` mean / p50** | **16,426 / 15,917 ms** | **13,345 / 12,749 ms** | **−3,081 / −3,168 ms** | **−18,8% / −19,9%** |
| `city_scale` — wall (241 step) | 5 499 ms | 4 205 ms | −1 294 ms | −23,5% |
| `city_scale` — `prepare` | 1,911 ms | 0,765 ms | −1,146 ms | −60,0% |
| `city_scale` — `melee_shadow` (`npc_tail_shadow`) | 0,597 ms (1 337,6) | 0,027 ms (40,2) | −0,570 ms (−1 297,4) | −95,4% |
| `city_scale` — `interactive_tick` (`interactive_parked`) | 0,270 ms (632,5) | 0,044 ms (924,5) | −0,226 ms (+292,0) | −83,7% |
| `city_scale` — `interactive_animation` | 0,192 ms | 0,063 ms | −0,129 ms | −67,2% |

*(In the intermediate run of `after3` with identical `Npc::tick` within 1%, the structural drop was `world_step` −14,3%.−16,9%, `prepare` −59%.−70%, `melee_shadow` −85%.−90%, `interactive_tick` −85%.−87%, `interactive_animation` −50% before `parallelFor` and −67%.−80% after removal.)*

### 2. Parity and remote test benchs (`dev-ubuntu` + `ryzen`)

- **24  `npc-day-parity` on `dev-ubuntu` (`.bench/npc-day-parity-20261130-210905` vs base `8ed1fb7e4` `.bench/npc-day-parity-20261130-194054`):**
  - `npc-day.csv`: **100,00% bit-matching** (`0`  24 game hours, all humans and monsters).
  - `npc-day-events.csv`: **100,00% bit-matching**.
  - `Worst events`: `none`.
  - The normalized ratio of time outside `Npc::tick` to time `Npc::tick` (`(wall - npc_tick) / npc_tick`): **`2,366 → 1,802` (−23,8%)** (share outside `Npc::tick` downgraded `70,3%` up to `64,3%`; absolute wall 546,7 with was in background CPU load on `dev-ubuntu`).
- **Mac `day30` (30 game minutes, determinism and `JIVAT_INTERACTIVE_LOD=0`):**
  - Two consecutive runs are bit-identical; `JIVAT_INTERACTIVE_LOD=0` bit-identical.
- **Linux GCC benches `ryzen` (`WORLD=NEWWORLD.ZEN`):**
  - `society-walk-handoff` — `exit 0`, `Worst events: none` (11 s).
  - `far-fight` — `exit 0`, `Worst events: none` (10 s).
  - `melee-far` — `exit 0` (177 s, all long-range 12/25/40 m battles worked normally).
- **Platform run (`scripts/island.sh` on Ryzen):** `exit 0`, `"passed": true`, 835  0 of Prohibited Ways (`strace`), 0 Failures (required due to edits in the layer `platform`: `pose.*`, `animationsolver.h`).
