# Physical character – completion of the plan: step tails 3, drop from height in `RagdollFall` and parkour (step 4)

2026-12-02. Research and Specification (0 step) of [physicality](../../../docs/physical-character-plan.md) continuation over completed and enabled by default [Active Ragdoll v2](../2026-12-02-active-ragdoll-v2/README.md) (PR #1966–#1991).

User decisions (2026-12-02):
1. The rest of the direction goes within the framework of one plan stages: ** 3 step tails → drop from height in `RagdollFall` → parkour (engine + full set of new clips)**.
2. For parkour, **full set of new Kimodo clips** (`T_VAULT_*`, `T_MANTLE_LOW`, `T_MANTLE_MID`) along the `own-animations` pipeline along with the `Motion Warping` engine and `Reach v2`.
3. Falling from a height in `RagdollFall` is included **for all** (hero and NPC) while maintaining `npc-day-parity` and vanilla formula `damageFall`.
4. Swing over obstacle (`Vault`) and climbing from run-off are activated by **jump-key** on the run (with `150 мс` input buffer), without a separate button.

---

## 1. Engine Audit: Facts and Exact Numbers

### 1.1 Dimensions, capsule and guild `GIL_HUMAN`
- **Skeleton `HUMANS.MDH`:** `collision_bbox = [-17.20, -71.21, -8.46] .. [17.19, 53.97, 7.89]` see `root_translation.y = 99.95` cm.
- **`CharacterVirtual` (`common/physics/collisionworld_character.cpp`):** capsule radius `r = 8.17 см`, full height `h = 125.18 см`, padding `1 см`. Only active in `{Run, Slide, InWater}`;  `Jump`, `JumpUp`, `ClimbUp`, `InAir`, `Falling` are disabled.
- **Guild `GIL_HUMAN` (`gameplay.json` → `GameScript`):**
  | Parameter | Value | Purpose |
  |---|---|---|
  | `step_height` | `60 см` | Step up a step without jumping |
  | `jumplow_height` | `105 см` | `S_JUMPUPLOW` (`160/240/360 мс`), jumping off |
  | `jumpmid_height` | `205 см` | `S_JUMPUPMID` (`360/160/840 мс`), palm-hold |
  | `jumpup_height` | `200 см` | `S_JUMPUP` (`400/40 мс`) + `T_HANG_2_STAND` (`1040 мс`), ceiling `jumpUp + jumpLow = 305 см` |
  | `falldown_height` | `500 см` | Deep Fall Threshold (`v_y ≈ -9.9 м/с`) and Damage |
  | `falldown_damage` | `20 HP/м` | Damage for every meter over and above `falldown_height` |
  | `slide_angle` | `50°` | Limit of the passable slope of the surface |
  | `climb_heading/horiz/ground_angle` | `50°` | Stored in `GuildRecord`, `MoveAlgo`/`tryJump` is not yet used |

- **Subtlety in `Npc::tryJump()` (`Jivat/common/world/objects/npc_motion.cpp:483`):**  `if(dY >= jumpUp || dY >= jumpMid)` branch is checked first;  `jumpUp = 200 < jumpMid = 205`, the real range of `JumpUpMid` in vanilla is `105..200 см`, and `200..305 см` is going to be in the vanilla `JumpUp → JumpHang`.

### 1.2 Current code gaps
1. **Only get in from the place (`playercontrol.cpp:1117`, `npckeys.cpp:111`):** `pl.tryJump()` called only when `pl.isStanding()`. On the run of the key, the jump always gives a normal jump `T_RUNL_2_JUMP` / `T_RUNR_2_JUMP`.
2. **One `55 см` beam with no depth and no ground behind the obstacle (`npc_motion.cpp:430-526`):** `tryJump()` only one `pos0 + forward * 55 см` point is checked without measuring the thickness of the obstacle (`ObstacleDepth`) or the passability of the ground behind it (`BackFloor`).
3. **No Motion Warping and collisions in `MoveAlgo::tickClimb()` (`movealgo.cpp:201-233`):** the root moves raw `npc.setPosition(pos)` without collision checks, and when leaving `BS_CLIMB`, a hard teleport to `climbPos0 + forward * 55 см` is performed on the surface `climbHeight`. Since `Camera` is monitoring `visual.pose().rootBone()`, this teleporter gives a noticeable boost to the camera.
4. **No `RagdollFall` on falling from a height (`movealgo.cpp:563-586`, `npc_damage.cpp:823-856`):** above `500 см` body plays `S_FALL` → `S_FALLEN` (`4.2 с` stationary lying). In addition, `MainWindow::solveCameraMode()` switches `isFallingDeep()` to `Camera::Fall`, which in `Camera::setMode()` causes `markCut()` and dramatically resets the camera's distance and angle.
5. **Step tails 3 (`movealgo_bump.cpp`, `mdlvisual_pose.cpp`):**
   - **Tables/belt obstacles (`75–85 см`):** shoulders are on `y + 149 см`, arm length `63.7 см` ( `73.3 см`), rays `tickReachSignal` go only `90/130 см` throw away `|n.y| > 0.5`eh `wallStop` checks out `130 см`. To the table lid, the hands lack ~15 cm without tilting the body forward.
   - **Standing up against the wall (`1H`, `2H`, `Bow`/`CBow`):** `wallStop`  `Pose::setHalt` and work in all battle racks, but in `1H`, the tilt of `S_1HRUN` drives the head into the wall, and the long weapon / bow pierces the geometry of the wall.
6. **External targets for `Reach v2` and separate hand weight `RenderRig`:** `Reach::applyArm` it already supports upper horizontal edges (`n.y > 0`, fingers along `toward`), but `MdlVisual::updateReach` only provides wall rays, and `RenderRig::Hands::world` - a common scalar on both hands (for one-armed swing and `1H`-stand need separate weights `world[2]`).

---

## 2. External standards and biomechanics

- **UE5 Game Animation Sample (GASP) + Motion Warping:** 3-point probe (`FrontLedge`, `BackLedge`, `BackFloor`), `(ObstacleHeight, ObstacleDepth, ApproachSpeed, HasBackFloor)` stroke selection table, phase stretch/shift root-motion in warp- windows to the coordinates found, palm fine-tuning 2-bone IK surface-normal.
  - *Typical traps:* swinging into the void/wall without checking `BackFloor` and capsule clearance; shifting of the fulcrum point after retargeting of the skeleton (treated by a combination of Motion Warping root + `Reach v2` IK on the world scale `FrontLedge`); starting warp at zero root-motion or too close to low obstacle (ejection up).
- **Biomechanics of flicking and climbing (Adams 2020; Maldonado et al. 2018; Puddle & Maulder 2013):**
  - Speed / Safety Vault (`60–120 см`,  `≤ 65 см`)thin fence: duration of **`0.55–0.75 с`**, contact of the support palm **`140–220 мс`** (short "push" contact without loss of horizontal impulse), exit to one leg immediately in the running cycle.
  - Running Mantle Low (`60–105 см`): **`0.50–0.65 с`**, up-and-forth transfer of mass without a complete stop.
  - Running Mantle Mid (`105–200 см`): **`0.75–0.95 с`**, jump phase + both palms on `FrontLedge` + exit to the top.
  - Jump Input Buffer: **`150 мс`** before approaching the obstacle.
- **Fall from height to RDR2 / GTA V (Euphoria):** controlled animation below the threshold (`≤ 5 м` in Gothic II), transition to active physical `RagdollFall` only in the event of a deep fall (`> 5 м`, `v_y < -9.9 м/с`), active arm extension and head protection in front of the ground, smooth climb through `Pre-Getup` without a sharp camera reset.

---

## 3. Stage-by-stage architecture

### Stage 1. Tails of the 3 step: belt obstacles (tables) and a combat stand against the wall
- **Tables/obstacles to the belt (`60–105 см`):**
  - In `MoveAlgo::tickReachSignal` add the lower beam `70 см` and the definition of the lap obstacle (locked `70 см`, free of `130 см`, on top is the horizontal surface of `n.y > 0.7` within `60..105 см` of the stops).
  - In `Reach v2`, at the lap goal, add a soft tilt of the body forward (`torsoPitch` `12–16°` in the already existing `applyTorsoV2`) and omit the rays of the search for the table lid; the palms are placed on top with their fingers forward (`n.y > 0.7`).
- **Standing up against the wall (`1H`, `2H`, `Bow`/`CBow`):**
  - In `wall.press > 0.25` or close wall (`< weaponClearance`) and no active attack/block/evasion, apply a light procedural withdrawal of the weapon hand to the chest (`15–25°`, weapon pull-back) and alignment of the front tilt of the body in `1H` so that the head and blade/bow do not go into the wall.
  - At the start of `isAttackAnim()` / `BS_PARADE` / `isMeleeDodging()`, the withdrawal is removed instantly (`0 мс` delays in combat).
  - Divide `RenderRig::Hands::world` into `std::array<float, 2>` for left and right hand IK.
- **Disable switch:**  `[GAME] wall_reach` (`WALL_REACH=0` returns the previous behavior).
- **Checks:** new cases in `gothic-reach-contract` and `gothic-render-rig-test`,  `reach_bench` (table + `1H`/`2H`/`Bow` on the wall) and `npc-day-parity`.

### Stage 2. Fall from a height → `RagdollFall` (for all people)
- **Condition of entry:** human (`isHuman()`), a live, non- `IMMORTAL` script flight without collision, has gone into a deep `isFallingDeep()` (`height > falldown_height = 500 см`, `v_y < -9.9 м/с`) – with `[GAME] high_fall_ragdoll=1` enabled ( `1`, Marvin `toggle high_fall_ragdoll`, test bench by default `HIGH_FALL_RAGDOLL=0|1`).
- **Physics and damage:**
  - A physical ragdoll is created with the exact initial body speed `fallSpeed` and procedural `RagdollFall` (`braceProcedural` in the direction of flight: arm placing is immediately started + `Chin Tuck`).
  - **Fair vanilla damage:** fix the height/rate of fall before landing and, when hitting the ground, apply the exact vanilla formula `DamageCalculator::damageFall` (without understatement from air damping `0.12` and without double-reaction with the `body_impact_damage`).
  - If a person survived - after landing and calming down ragdoll, a regular **`Pre-Getup` + `recoverRagdoll`** (instead of a wooden one works `4.2 с` `S_FALLEN`).
  - If the damage is fatal, the `onNoHealth` and step-by-step operation will work death fade `RagdollFall`.
  - Entering the water in a fall correctly transfers the body to water / swimming without hanging in a ragdoll.
- **Camera without jerking:** in `MainWindow::solveCameraMode` hero-in `high_fall_ragdoll` leave `Camera::Normal` (how for `isMeleeKnockedDown()`), where `Camera::setMode` didn't `markCut()`.
- **Invariant NPC:** `npc-day-parity` converge (in the normal routine NPC with >5 I don't jump; in case of accidental breakdown from the cliff, it works `ragdoll_quest_guard`).
- **Checks:** contract of fall with 3 m (not ragdoll) 6 m (survived + `RagdollFall` + `Pre-Getup` + exact `damageFall`) and 15 m (death + death fade) in `gothic-ragdoll-v2-contract`;  `high-fall` ON/OFF pair test bench (hero and NPC, stone ledge and water); `npc-day-parity`.

### Stage 3. Parkour/ Traversal – engine foundation
- **Clean module `common/game/traversalsignal.{h,cpp}`** ( `platform` layer, without script dependencies):
  - **Input:** position, `yaw`, running speed `avgSpeed`, jump key buffer (`150 мс`), guild rapids (`step_height`, `jumplow_height`, `jumpmid_height`, `jumpup_height`, `falldown_height`, `climb_heading_angle = 50°`),  3-point probe results (`FrontLedge`, `BackLedge`, `BackFloor`, capsule clearance, `slide`).
  - **Selection table (`TraversalKind`):**
    - `Vault` (`60 ≤ dY ≤ 120 см`, `depth ≤ 65 см`, valid `BackFloor` with a difference not deeper than `falldown_height`, `avgSpeed ≥ 170 см/с`, angle of approach `≤ 50°`).
    - `MantleLow` (`60 < dY ≤ 105 см`, `depth > 65 см` or no `BackFloor`, passable top `!slide`).
    - `MantleMid` (`105 < dY ≤ 200 см`, `depth > 65 см` or no `BackFloor`, passable top `!slide`).
    - `ClimbHigh` (`200 < dY ≤ 305 см`, from the run-off and from the place - the same ceiling `jumpUp + jumpLow` as in vanilla).
    - `None` → jump-in `Anim::Jump` / `tryJump()`.
  - **A rigid attainability invariant:** `TraversalSignal` cannot accept a surface above `jumpUp + jumpLow`, with a `> slide_angle (50°)` slope or without capsule clearance `h = 125.18 см`. The `jumpMid`/`jumpUp` checks are also being adjusted within the vanilla reach.
- **Motion Warping root (`MoveAlgo::tickTraversal` + `Pose`):**
  - Mixes/scales the root-motion clip in the specified phase windows (`[0..tHand]` → `FrontLedge`, `[tHand..tEnd]` → `FrontLedge + standOffset` for mantle or `BackFloor` for vault), moves the root smoothly each tick (without the final teleport `climbPos0 + 55 см`!) and checks for collision at the end point before the turn starts.
  - The camera continues to track `pose.rootBone()` smoothly without a single jump.
- **The outer support of the hands `Reach v2`:**
  - During the contact window, `[tHandIn..tHandOut]` `MoveAlgo` transmits the world points `FrontLedge` (1 hand for `Vault`, 2 hands for `MantleMid`/`ClimbHigh`) and upper normal in `Reach v2`, which ties the palms exactly to the edge of the obstacle and opens the hand in the upper arm `RenderRig` (per-arm `world[2]`).
- **Disable switch:** `[GAME] traversal=1` (Marvin `toggle traversal`,  `TRAVERSAL=0|1` booth, hero only).
- **Contract:** `gothic-traversal-contract` (`tests/traversal_contract.cpp`) — boundaries of all heights/depths/angles, buffer `150 мс`, failure at cliff/wall/ceiling/slope, mathematics Motion Warping, invariant of unattainable benches.

### Stage 4. Complete set of Kimodo clips of parkour (`own-animations`)
- **Sets of clips** (we generate Kimodo on `dev-ubuntu` → retargeting  `BIP01` via `retarget_soma.py` + `finish.py` + `fix_layer.py`, we are saving SOMA for the future `AnimRetarget`):
  1. `T_VAULT_L` / `T_VAULT_R` — one-armed speed/safety vault (`0.60–0.70 с`, hand-holding on `t = 0.20..0.40 с`, exit immediately to the run `S_RUNL`).
  2. `T_MANTLE_LOW` — jump from run to `60–105 см` (`0.55–0.65 с`, exit to run).
  3. `T_MANTLE_MID` — climbing from run to `105–200 см` (`0.80–0.90 с`, with both hands on the edge).
- **Fallback:** if the clip is missing (for example, in a third-party build without its content), the engine safely falls on vanilla `S_JUMPUPLOW` / `S_JUMPUPMID` / `T_HANG_2_STAND` with the same content Motion Warping.
- **Acceptance of clips:**  `own-animations` rules – frame sheet Blender with numbers → confirmation of the edit list → `fix_layer.py` → rollers "was | became" in normal and 3× slowed down speed.

### Stage 5. Integration, Achievability Verification and Plan Closing
-  `traversal` booth: `0.8 м` and `1.1 м`, three-height boxes/barriers (`0.9 м`, `1.6 м`, `2.5 м`), unattainable wall `3.4 м`, narrow ceiling, cliff behind the fence, steep slope `> 50°`.
- Achievability reconciliation: Khorinis checkpoint list (where vanilla climbs vs does not climb) - 100% match attainability.
- Total A/B run `npc-day-parity` and `scripts/island.sh` on Ryzen.

---

## 4. Acceptance criteria for the entire program

| The Domain | Quantitative and visual criteria |
|---|---|
| **Step tails 3** | On the tables (`75–85 см`) palms lie on the lid (gap `≤ 1 см`, torso tilt `12–16°`);  `1H`/`2H`/`Bow`, the blades and head do not pierce the wall; start of impact - `0 мс` delay; `npc-day-parity` 100%. |
| **Falling from a height** | `≤ 5 м` — jump-off; `> 5 м` — `RagdollFall` + `Chin Tuck` (`headImpact < 2.5 м/с` on survivable falls,)damage equals vanilla `damageFall` (`±1 HP`), lift through `Pre-Getup`, camera without `markCut()`, `npc-day-parity` 100%. |
| **parkour (Traversal)** |  `60–120 см` (`depth ≤ 65 см`) swing from run over `0.55–0.75 с` with running saved; climbing from the `60–105 / 105–200 / 200–305 см` run without stopping and without the final root teleport; palm-sided `FrontLedge` (`зазор ≤ 1 см`); `0` new achievable places beyond vanilla; floppy-box; reception " | becomes" the User’s Eye. |
| **Budget** | No more than `8` additional rays only when running jump/ `150 мс` buffer press; `0` new permanent physical bodies; physics `p95 ≤ 2 мс`. |

---

## 5. Status of implementation

| Stage | Contents | PR | Status |
|---|---|---|---|
| 0 | Research, engine audit and specification (3 step tails, drop from height, parkour) | [#1994](https://github.com/kaifaty/GothicAI/pull/1994) | Ready |
| 1 | Tails of step 3: `Reach v2` for belt obstacles (tables `60–105 см`, slope `14°`, gap `0.6–1.0 см`) and the battle rack at walls (`1H`/`2H`/`Bow`/`CBow` withdrawal of `20°`,  `1H -9°` straightening, reset `0 мс`, per-arm `RenderRig::Hands::world[2]`) | [#1995](https://github.com/kaifaty/GothicAI/pull/1995) | Ready |
| 2 | Fall from a height (`> 5 м`) in `RagdollFall` for all people (`[GAME] high_fall_ragdoll`, `BodyImpact::highFallVanillaSpeed` → `damageFall`, 6 m `headImpact 1.69/1.76 м/с` + `Pre-Getup`, 7.7 m water → `Swim` with `0` damage 15 m lethal death fade, camera without `markCut`, `scripts/island.sh` 835 asserts) | [#1998](https://github.com/kaifaty/GothicAI/pull/1998) | Ready |
| 3 | Parkour - engine foundation (`TraversalSignal` 3-point probe of `≤ 8` rays with ceiling cap and vob-normals `150 мс` `JumpBuffer`, `C¹` `Motion Warping` without teleport external targets `Reach v2` `FrontLedge`, `[GAME] traversal=1`, `gothic-traversal-contract`, `traversal-smoke.bench` ON/OFF: `table` `mantle_low` `79.5/77.4 см`, `fence` `vault` `102.4 см` depth `30 см` with running output `harbour` `climb_high` `303.2 см ≤ 305 см`, unattainable wall and open field - failure; `scripts/island.sh` 835 assert) | — | Ready |
| 4 | Parkour – a complete set of Kimodo-clips (`T_VAULT_L/R`, `T_MANTLE_LOW`, `T_MANTLE_MID`) on `own-animations` + frame sheets and videos "was | became" | — | Scheduled |
| 5 | Final integration, `traversal` test bench, Khorinis reachability verification, `npc-day-parity` and plan closure | — | Scheduled |
