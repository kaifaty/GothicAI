# Specification: Revising the Active Ragdoll architecture and physical character (v2)

Date: 2026-12-02<br>
Status: ** 0 – Specification and Research** (before code editing begins)<br>
Related documents: [`docs/physical-character-plan.md`](../../../docs/physical-character-plan.md), [`docs/physics-ragdoll.md`](../../../docs/physics-ragdoll.md), [`reports/physics/2026-11-14-fall-bracing/README.md`](../2026-11-14-fall-bracing/README.md), [`reports/physics/2026-11-15-reach-wall/README.md`](../2026-11-15-reach-wall/README.md), [`reports/physics/2026-11-15-run-bumps/README.md`](../2026-11-15-run-bumps/README.md), [`reports/engine/2026-11-modern-skeleton/README.md`](../../engine/2026-11-modern-skeleton/README.md).

---

## 1. Purpose and framework

**Goal:** replace a disparate set of current subsystems (`Ragdoll` v1, `RagdollBrace` on two stop frames, `Flinch`, `Reach` + `Pose::setHalt`,  `recoverRagdoll`) teleportation system is a unified, physically and anatomically consistent **Active Ragdoll v2** architecture to:
- the reaction of the living body to blows, arrows and collisions looked coherent (and weighty twisting of the torso, head inertia, hand swings, physical return "without rubber seepage");
- stopping in the wall and touching obstacles with your hands looked human (asymmetry, collarbone, torso, distribution of twisting of the forearm, natural chest level and braking weight - without "zombie hands" and frozen `Idle`);
- falls, knockdowns and death reacted to **real geometry and rate of fall** (procedural Euphoria-style brace with shock and head protection instead of two baked stop frames "and falling by felled tree");
- the rise from the ground occurred in the real orientation of the lying body without twisting in place;
- the entire system worked on top of `SkeletonProfile` / `BoneRole` —the same on the Gothic (`BIP01`) skeleton and on arbitrary glTF/MPFB/Mixamo/UE skeletons.

**Outside the box:** we do not transfer walking/standing to fully physical legs (as in the case of the *Half Sword* / *Exanima*). The root of the standing and running character still leads `CharacterVirtual`; active physics works on top of it on the upper part of the (body live reactions and collisions) and takes the whole body when you lose support (knockdown, fall, death).

---

## 2. Current Code Audit: 9 Specific Causes of Unnatural Look

Analysis of current sources shows that visual artifacts ("woodiness", "rubberiness", "zombie hands", torsion) are caused by architecture, not the selection of constants.

| # | Node and place in the code | What's happening now | Visible defect |
|---|---|---|---|
| 1 | Isolated chains of live impact (`Jivat/common/physics/ragdoll.cpp:780–825`, `startReaction`) | When hitting the torso, **only `SPINE`** (`torso && !named(..., "SPINE")`) goes into the dynamics, and the head and hands remain kinematic (their joints are turned off by `SetEnabled(activeParts[i])`) and are rigidly glued to the render (`followPhysicalParent`, `mdlvisual.cpp:242`). When struck in the arm/head, the spine remains a concrete pillar. | No head whip (whiplash) and shoulder/arm swing when hit in the chest; from a blow with a sword in the shoulder dangles only the hand without twisting the body. |
| 2 | Fake render return instead of physical (`ragdoll.cpp:827–851, 1598–1606`; `mdlvisual.cpp:92–120`) | `driveMotors`  parent-space springs (`4–6 Гц`) **without velocity feedforward** (the engine does not know the angular speed of the clip and is constantly lagging behind).  `120 мс` `finishKinematicStep` launches smoothstep-Fade `reactionWeight → 0` behind `1,1 с` on top of still-swinging physics. | "Rubber seeping" bones through physics back into the clip, arm/weapon divergence with physical pose. |
| 3 | No world-space stabilization, gravity compensation and subtree accounting (`ragdoll.cpp:838–845, 923–925`) |  parent-space motors with `100%` gravity (`9.81 м/с²`). The limit of moment is calculated from the mass of the **single-handed** bone (`partMass * 8.f`), not the mass of the entire subtree with the lever. | The shoulder and back are underloaded in 3–5× (the chain sags down under gravity), and the small distal bones are twisted relative to their mass. |
| 4 | 24-private ryth bulky `HitZones` (`ragdoll.cpp:544–552`) | Separate dynamic bodies on the fingers (`FINGER`) and socks (`TOE`) with masses from the capsule volume create a `> 30:1` mass ratio in the chain. We had to overstate `mInertiaMultiplier = 2.f` and `12/10` iterations of the solver. | Trembling and "jelly" wrists/stop, extra costs CPU solver. |
| 5 | Fall with protection on 2 static stop frames (`ragdoll_brace.cpp:267–300`, `npc_brace.cpp:44–59`) | The target of the motors is one baked frame of `S_BRACE_F/B/L/R` (and `S_BRACELAND_*`) selected from the 4 gross sectors of 90° in the local skeleton system. System system **he doesn't know where the earth is and how the body twisted in flight**. On touch, the frequency jumps from `6 Гц` immediately to `25 Гц` with moment `mass * 90`. | When turning in flight or on the slope of the hand stretched into the air or in the body; when touching the ground - a hard wooden rebound / shivering, and through `0,35 с` - a sharp limp to zero. |
| 6 | "Falling by a felled tree" at knockdown (`ragdoll.cpp:890–894, 1712–1736`) | `knockOff` applies a pulse to the torso (`1.0`) and pelvis (`0.4`), leaving the legs with `0.0`, and `fadeStrength` simultaneously holds the leg motors in **`4×` stronger** in the frozen angle of the moment of birth (`fadeTargets`). | The character falls back/sideways with straight wooden legs instead of squeezing his knees or trying to step. |
| 7 | "Zombie hands" on the wall (`reach.cpp:35–38, 175–252`, `mdlvisual_pose.cpp:378–395`) | The warning beam is launched at `260 см`, `guard = 0.90` pulls **both hands symmetrically almost in string** at **`+4 см` shoulder** height and **`+12 см` squirm**. The clavicle (`CLAVICLE`) and spine are immobile; the entire palm rotation falls on one hand joint (`wrist = 75°`) without distributing twist over the forearm; fingers are straightened upwards with "a shovel". | On the run to the wall, the character synchronously throws two straight arms above the "shoulders like a zombie/hands to the wall while"searching, the wrist twists with "a candy cane." (candy-wrapper). |
| 8 | Stopping in the wall freezes `Idle` (`movealgo_bump.cpp:180–235`, `mdlvisual.cpp:1026`, `Pose::setHalt`) | When pressed into the wall, `Pose::setHalt` mixes static `S_RUN` (Idle) with `150 мс` while pressed `W`; `Flinch::bump` it gives an almost imperceptible 1-bone rotation. | The body instantly "rocks" in a flat `Idle` rack without weight transfer and braking step, and two outstretched arms stick out of it. |
| 9 | Torsion of bodies when standing up (`npc_ragdoll.cpp:191–212`, `ragdoll.cpp:1654–1664`) | `ragdoll->rootTransform()` copy **old `initialObject` matrix before falling** (adding only pelvic shift) and does not recalculate the `yaw` of the reclining body. `recoverRagdoll` takes this old `angle` and runs `S_WOUNDED`/`S_WOUNDEDB` with crossfade. | If NPC is dropped on 90–180°, when standing up, the body unnaturally scrolls through itself on the ground into the old orientation. |

Additional system gap: **~70 bone-checking `BIP01`** in `ragdoll.cpp`, `ragdoll_brace.cpp` and `reach.cpp` – on any new glTF/MPFB/Mixamo/UE skeletons, the anatomical limits, `Reach` and `RagdollBrace` are silently shut down.

---

## 3. Standards with numbers and other people's solutions

### 3.1. Mass anthropometry and number of bodies (Winter / de Leva 1996 + AAA practice)

In AAA games (RDR2, *The Witcher 3*, *Kingdom Come: Deliverance II*, standard UE5 Physics Asset) humanoid physical rig contains **13–15 dynamical** – without separate dynamic capsules for fingers, socks and collarbone. Small bones either fuse into a compound parent shape (`StaticCompoundShape`) or follow the parent kinematically.

Reference fractions of adult weight (de Leva 1996 / D.A. Winter, sum = 100%, for a base weight 75 kg):

| Segment (`BoneRole`) | Share of mass (% BW) | Mass at 75 kg (kg) | Attitude to the easiest | Note |
|---|---:|---:|---:|---|
| `Pelvis` (pelvis) | 14,0 % | 10,50 | 9,7: 1 | root |
| `Spine` (lower back/belly) | 13,5 % | 10,13 | 9,4: 1 | lower-torse |
| `Chest` (breasts + collarbone) | 20,5 % | 15,38 | 14,2: 1 | shoulder-belt |
| `Head` (head + neck) | 8,2 % | 6,15 | 5,7: 1 | neck combined or as a 1 short link (2% + 6,2%) |
| `UpperArm` × 2 | 3,1 % × 2 | 2,33 × 2 | 2,2 : 1 | |
| `Forearm` + `Hand` × 2 | 2,4 % × 2 | 1,80 × 2 | 1,7: 1 | hand in the composite form of the forearm (or a separate hand only for collision without `FINGER`) |
| `Thigh` × 2 | 10,5 % × 2 | 7,88 × 2 | 7,3 : 1 | |
| `Calf` × 2 | 4,8 % × 2 | 3,60 × 2 | 3,3 : 1 | |
| `Foot` (+ `Toe`) × 2 | 1,45 % × 2 | 1,08 × 2 | 1,0: 1 | foot-shaped |

Key property: the maximum mass ratio of adjacent linked links falls from **> 30:1** (finger/hand to torso) to **≤ 6:1** (`Chest → UpperArm = 6.6:1`, `Pelvis → Thigh = 1.3:1`, `Calf → Foot = 3.3:1`). This critically improves the stability of the PGS Jolt Solution and allows you to reduce iteration overrides from `12/10` to `8/6` with simultaneous improvement in quality.

### 3.2. Two-circuit PD control (UE5 Physics Control + PuppetMaster + Jolt)

- **UE5 Physics Control Component** it divides two circuits on each active bone:
  1. **Parent-Space control** (internal muscles of the joint - retain the relative shape of the animation pose).
  2. **World-Space control** (external stabilization - keeps the orientation of the chest and head in the world space, preventing the chain from folding into a "whiplash" under gravity).
- **Compensation for gravity (`GravityCompensation`):** with `tone ∈ [0, 1]` muscle tone, the effective gravity of the active part of the living body decreases as `g_eff = (1 - 0.85 * tone) * g` (in the Jolt — `BodyInterface::SetGravityFactor`). As a result, in `tone = 1`, limbs do not sag, on impact (`tone` drops to `0.15–0.35`), the body really feels the heaviness, and at death (`tone = 0`) full `100%` gravity acts.
- **Angular Velocity Feedforward:** Jolt `SwingTwistConstraint` supports target angular velocity (`SetTargetAngularVelocityCS`) or target angle offset with `ω_anim` between frames. Without feedforward, the motor always pulls to the *yesterday* frame and visually "pulls" behind a quick swing / evasion.
- **Subtree limit of moment (Subtree Torque Scaling):**
  $$\tau_{\max}(i) = k_{\text{role}} \cdot \left(m_{\text{sub}}(i) \cdot g \cdot L_{\text{sub}}(i) + c_{\text{dyn}} \cdot I_{\text{sub}}(i)\right)$$
  where $m_{\text{sub}}(i)$ — mass subtree $i$,? $L_{\text{sub}}(i)$ distance joint $i$ to the centre of mass of its subtree (in metres). This automatically gives the shoulder a full-arm moment, and the lower back a full-body moment, without hand crutches `mass * 90`.
- **The trap of overdumping/underdamping:** in Jolt `SpringSettings(FrequencyAndDamping, f, ζ)`:
  - hard "living" muscle: `f = 8–12 Гц`, `ζ = 0.85–1.0` (critical attenuation, without oscillations);
  - soft-pitch: `f = 2.5–4.5 Гц`, `ζ = 0.7–0.85`;
  - hand cushioning on landing: `f = 4.5–6.5 Гц`, `ζ = 1.15–1.4` (reimpacted shock absorber - **quenches energy without rebounding**, unlike current ones `25 Гц`).

### 3.3. Procedural Fall & Brace (NaturalMotion Euphoria / RDR2)

In Euphoria, the drop never relies on 2 static clips in the local skeleton space:
1. **Ballistic surface predictor:** chest and pelvis at current speed $\vec{v}$ and gravity builds short 2-segment parabolic test on `0.15–0.45 с` forward point of contact $\vec{p}_{\text{hit}}$ normal $\vec{n}_{\text{hit}}$ (floor wall, staircase, furniture).
2. **Procedural hand-out (Reach-for-Ground):** side-facing $\vec{p}_{\text{hit}}$ (or on the side) for each free hand, the target point of the palm is calculated near $\vec{p}_{\text{hit}}$ scoot shifting on the shoulder (shoulder width, slightly ahead of the center of mass in speed), is solved 2-bone IK with **pre-flexion `25–40°`** (the straight hand gives a singularity and a kick to the joint), and the angles of the joints are transmitted as the targets of the motors.
3. **Depreciation on contact:** when touching the palm/forearm, the hand does not "fabricate" on `25 Гц`, but keeps a moderate frequency (`5–6 Гц`) with **high-dumping (`ζ = 1.2–1.4`)** and smooth elbow yield (the target angle of the elbow gently bends to `85–110°` under load). It reads visually as taken weight "on your hands and rolled over your side/shoulder.".
4. **Head protection (Chin Tuck & Look-Away):** the target angle of the neck in the world space turns away head $-\vec{n}_{\text{hit}}$ and presses the chin to the chest (when falling on the back - bending forward `25–35°` so that the back of the head does not beat into a stone; when you fall forward, the slap on the face `35–45°`).
5. **Pressing your legs and knees:** when knocked down, the legs are not blocked in `4×` straight log; instead, the knees bend slightly (`25–45°`) and the hip joints extinguish the angular velocity, giving a natural break-down and roll-over.

### 3.4. Stopping in the wall and touching with your hands (Naughty Dog / *The Last of Us* / *Uncharted*)

What makes a wall touch alive, not a "zombie":
- **Height and width of the palms:** at the chest/solar plexus (**`10–18 см` shoulder-deep**), shoulder width (`side = 0…+5 см`), rather than above and wider than the shoulders (`rise = +4`, `side = +12`).
- **Asymmetry:**
  - When touching/closing at an angle (`> 15°`), **hand near the wall** (is used one hand slides/rests, the second continues the natural step cycle or balances behind).
  - In frontal braking (`≤ 15°`), the hands exit **nonsynchronously**: the lead arm (opposite the front foot of the step) starts on `60–90 мс` earlier and is placed slightly higher/closer, followed slightly lower on `6–10 см` and later.
- **Zone of operation:** the warning starts at **`0.75–1.15 × armLength`** (~55–85 cm from chest, `0.15–0.20 с` to contact) and not with `260 см` with arms outstretched at full run.
- **clavicle + upper torso:** `20–30%` movement of the shoulder to the wall is transmitted to the clavicle (`CLAVICLE` - traction / lift) and `5–10°` twist / tilt - to the upper spine (`SPINE2`/`CHEST`).
- **Distribution of forearm twisting and physiological wrist:** axial rotation (pronation/supination) is distributed `50/50` between the forearm and wrist (removes "the candy" on the skin); wrist extension is limited to **`50–55°`** (not `75°`); fingers are slightly bent (`15–25°`) and turned with a natural fan, rather than a "shovel strictly upwards".
- **Body braking when `wall_stop`:** instead of instant freezing in `Idle` - phase reaction: short quenching of the momentum forward (the body shifts / leans against the wall on `6–12°`, then gently springs back into a tenacious stand with a step-resistance with one foot slightly behind).

---

## 4. Targeted architecture Active Ragdoll v2

All character physics is assembled in **single 5 modular stack** over `SkeletonProfile` / `BoneRole` (the `platform` layer, with a thin bridge to `Npc` in the layer `rpg`):

```text
  Animation Pose (anim + IK + FootIK)
        │
        ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │ 1. CharacterBodyRig (15-body anatomical rig, BoneRole-driven)       │
  │    - de Leva/Winter mass table, compound Hand/Toe/Clavicle shapes   │
  │    - Subtree mass & lever -> torque limits                          │
  │    - Anatomical SwingTwist limits via SkeletonProfile (any rig)     │
  └──────────────────────────┬──────────────────────────────────────────┘
                             │
        ┌────────────────────┼────────────────────┐
        ▼                    ▼                    ▼
  ┌──────────────┐   ┌──────────────────┐   ┌───────────────────────┐
  │ 2. LivePD    │   │ 3. WallReach v2  │   │ 4. FallController     │
  │ (standing)   │   │ (wall-stop &     │   │ (knockdown / death)   │
  │ - Upper body │   │  asymmetric IK)  │   │ - Ballistic predictor │
  │   dynamic    │   │ - Chest-level,   │   │ - 2-bone IK brace to  │
  │ - Parent +   │   │   asymmetric     │   │   real contact point  │
  │   World PD   │   │ - Clavicle+Spine │   │ - Overdamped arm      │
  │ - Grav comp  │   │ - Forearm twist  │   │   compliance (no 25Hz)│
  │ - Vel FF     │   │ - Momentum brake │   │ - Chin tuck / knees   │
  │ - Stiffness  │   │   (no frozen     │   │ - Clean death limp    │
  │   recovery   │   │    Idle)         │   └───────────┬───────────┘
  └──────────────┘   └──────────────────┘               │
                                                        ▼
                                            ┌───────────────────────┐
                                            │ 5. GetUpMatcher       │
                                            │ - Real pelvis->chest  │
                                            │   world yaw (fix bug) │
                                            │ - Pre-blend motor     │
                                            │   pull into getup     │
                                            │   start pose          │
                                            └───────────────────────┘
```

### 4.1.  1 module: Unified anatomical rig on `BoneRole` (15 tel)

- **Source of roles:** existing `SkeletonProfile` (`Jivat/common/graphics/mesh/skeletonprofile.*`).  ~70 checks `named(name, "UPPERARM")`, `" R "`, etc  `ragdoll.cpp`, `ragdoll_brace.cpp` and `reach.cpp` are replaced by a query `BoneRole`.
- **Body composition for humanoid (15 parts):**
  `Pelvis`, `Spine` (lower back), `Chest` (chest; clavicle capsules are added to compound `Chest`), `Neck` (optionally fused with `Head` in the absence of a neck bone), `Head`, `L/R UpperArm`, `L/R Forearm` (Capsules of the hand and fingers are included in compound `Forearm` or a separate `Hand` without `Finger` - choose from the collision tests of the palm support; in the basic configuration of **15 body `Forearm+Hand`** or **17 body `Hand` without `Finger`/`Toe`/`Clavicle`**; we fix **15–17 bodyless `Finger`/`Toe`/`Clavicle`**, the mass ratio ≤ 10:1).
- **Non-humanoid creatures (beasts, insects, dragons):** maintain the previous universal pipeline from `HitZones` without regression.
- **Masses and moments:** for humanoids, the masses are assigned according to the §3.1 table (multiplified by `speciesMass * volumeScale`), and for each joint, `subtreeMass`, `subtreeComLever` and baseline are precalculated `nominalTorque`.
- **Without re-building the body on the first impact:** joints are created once at birth `living` when off (`SetEnabled(false)`), free from demolition and re-establishment `JPH::Ragdoll` in `ensureMotors` (`ragdoll.cpp:740`) - avoid jerks, resetting contacts and unnecessary allocations in broadphase.

### 4.2.  2 module: A dual-circuit PD controller of a living (body blows, arrows, collisions)

- **Activation graph on impact (standing hit):**
  - Instead of one isolated bone, **linkage top-group**: `Spine`, `Chest`, `Neck`, `Head`, `L/R UpperArm`, `L/R Forearm` (`Pelvis` and legs remain kinematic, driven by `CharacterVirtual` and animation).
  - **Gradient of tone by distance in the graph of bones from the point of impact `d`:**
    - `d = 0` (impact bone:)initial `tone = 1 - 0.80 * strength` (soft, takes pulse).
    - `d = 1` (immediate neighbors, such as chest when hit in the shoulder or head when hit in the chest:) `tone = 1 - 0.50 * strength` (takes up movement naturally).
    - `d ≥ 2` (opposite arm and far bones:) `tone = 1 - 0.25 * strength` (elastic counterweight, not sagging).
- **Two circuits PD + gravcompensation + velocity feedforward:**
  - **Parent-Space PD** in `SwingTwistConstraint`: `f(tone) = lerp(3.0, 10.0, tone)` Hz, `ζ = 0.9`, `torqueLimit = nominalTorque * lerp(0.15, 1.4, tone)`.
  - **World-Space stabilisation**  `Chest` and `Head`: soft `τ_world = k_w * tone * axisAngle(q_cur, q_anim_world) - d_w * ω_err` corrective moment (via `AddTorque` in physics step, limited by the proportion of `nominalTorque`), preventing the upper half of the body from "folding up" under weight.
  - **Gravity factor:** `SetGravityFactor(id, 1.0f - 0.85f * tone)`.
  - **Velocity feedforward:** the angular velocity of the target `ω_target` is estimated from the difference between two adjacent animation frames `q_prev → q_cur` and is limited (`|ω_target| ≤ 12 рад/с`), transmitted to the damping member of the controller.
- **Physical return (instead of faeda `reactionWeight`):**
  - After short retention (`hold = 0.08–0.14 с` depending on the impact force), the `tone` of each bone smoothly grows to `1.0` per bone `0.30–0.55 с`.
  - The render uses **`weight = 1.0`** for active subtree until the physical pose itself converges to animation (`maxBoneError < 1.5°` and `maxAngVel < 0.4 рад/с`, or `1.0 с` safety timeout with short `80 мс` bringing). No "trickle-down" through `1,1 с` smoothstep!
- **Combination with `Flinch`:** light touches and kicks go through a single physical impulse (with the old `Flinch` behind the rollback flag). For impacts without a `living`-body (long NPC outside the 20 ring m), lightweight is retained `Flinch`.

### 4.3.  3: Stopping in the Wall and Natural Hands (`Reach v2` + `Wall-Stop v2`)

- **Single skeletal mapping:** `Reach` hardcode `BIP01` on `BoneRole` (`Clavicle`, `UpperArm`, `Forearm`, `Hand`, `Spine`/`Chest`).
- **Redesigned geometry and hand timing:**
  - Warning Warning (`warn`): beam range `clamp(avgSpeed * 0.22 с + radius, armLen * 0.7, armLen * 1.35)` (~60–95 instead `260 см`); when approaching, the arm rises to the level of the chest with **elbow-bent (`95–120°`)**, rather than being pulled out with a straight stick (`guard = 0.90`).
  - Point of contact on the wall: height **`-14 см` shoulder-deep** (breast level, adjusted in `Form`), width **`+3…+5 см` shoulder-deep** (instead of `+12 см`), with a vertical shift of `±5 см` asymmetry between the lead and the led hand.
  - **Asymmetry in angle and phase of step:**
    - At the angle to the wall `> 15°` activates only **wall-hand** (in slip - light touch-guide, the second hand is free).
    - In frontal approach (`≤ 15°`), the leading hand enters `70 мс` before the lead hand is driven; when holding the arm, the hands do not stand mirrored on one horizontal.
  - **clavicle + upper torso:** beforehand 2-bone IK hands `Chest`/`Spine2` softly against the wall (`до 8°` yaw / `до 6°` pitch weight transfer)  `Clavicle` works out `25%` shifting the shoulder forward/up (limit `±12°`).
  - ** twist distribution of the forearm and natural hand:**
    - The axial twist (pronation/supination) between the animation pose and the target palm plane is divided by **`50%` on the forearm + `50%` on the wrist** (and if `ForearmTwist` is present in glTF/MPFB, directly into the twist bone!).
    - The wrist extension limit is reduced from `75°` to **`55°`**; fingers hold a light natural `15–20°` fold, not a "flat shovel up".
- **Body braking when `wall_stop` (`Wall-Stop v2`):**
  - When entering `wall_stop` with a run (`avgSpeed > 180 см/с`) instead of instantaneous fading into a run `Idle`:
    1. **Pulse suppression phase (`0–180 мс`):** physical impulse in `LivePD` (or procedural tilt of the torso forward `8–12°` into the wall, quenched in the palms that bend the elbows to the top of the wall `80–100°`).
    2. **Recoil phase and support posture (`180–380 мс`):** smooth springing return of the torso back to `3–5°` with transition to a thrust rack (`halt`), without freezing with "a pillar".
  - Slow step to the wall (`< 150 см/с`) – smooth stop with one hand touching at chest level, without dramatic braking.

### 4.4. Module 4: Procedural Euphoria-style Fall & Brace

- **Removing from a rigid dependence on `S_BRACE_*` / `S_BRACELAND_*`:** the procedural controller works for **humanoid** without having to draw 8 static clips on each model the (current path remains behind the rollback flag).
- **Ballistic contact predictor once (in step physics):**
  - From the center of `Chest` and `Pelvis`, two parabola points on `t = 0.15 с` and `t = 0.35 с`: $\vec{p}(t) = \vec{p}_0 + \vec{v} t + \tfrac{1}{2}\vec{g} t^2$,  2 short `rayCast` (statics and furniture, ignoring your rig).
  - We get the real surface in front of us point $\vec{p}_{\text{hit}}$, normal $\vec{n}_{\text{hit}}$ and time before touch $t_{\text{hit}}$.
- **Behavior by groups of bones (only in consciousness at knockdown):**
  - **Hands (Reach-for-Ground + Compliance):**
    - If the surface is in the front or side hemisphere of the torso ($\vec{d}_{\text{hit}} \cdot \vec{f}_{\text{chest}} > -0.25$) and $t_{\text{hit}} < 0.65\text{ with}$: each hand is placed on the palm of the hand displacement $\pm \text{shoulderWidth}/2$ preemptively circumstance speed, decided 2-bone IK restrictively maximum `0.88 × armLength` pull (elbow is always slightly bent - `25–40°`), and the resulting relative angles of the shoulder / elbow are fed into the engines (`f = 7 Гц`, `ζ = 0.9`, `torqueLimit = 1.6 * nominalTorque`).
    - When the actual touch of the surface with the hand / forearm, **shock-absorb**: `f = 5 Гц`, **`ζ = 1.3`** (re-ampfing - extinguishes the impact without rebound!) is turned on the target elbow angle is gently reduced to the fold of `+45°` beyond `0.20 с`, `torqueLimit` smoothly falls behind `0.35 с` (rather than the jump to `25 Гц × 90` and the cliff to zero!).
  - **Neck and head (Chin Tuck & Look-Away):**
    - Until `Chest`/`Pelvis` is laid down (`< 0.9 с`), the neck reaches for an orientation that turns the face/back of the head away from the head $-\vec{n}_{\text{hit}}$ (The chin to the chest when falling on the back sliding downwards when facing downwards). Criterion: the reduction of peak speed of the first head impact `headImpact` below `2.5 м/с`.
  - **Legs and torso (removing "the cut down tree"):**
    - In `knockOff`, the pulse is distributed smoothly over height (`Chest = 1.0`, `Spine = 0.85`, `Pelvis = 0.55`, `Thigh = 0.25`, `Calf/Foot = 0.0`), a leg motors instead of `4×` retention in the hardened charcoal of birth lead the knees into light pressing (`30–45°`) and gently let go of the charcoal `0.25 с`.
- **Death and loss of consciousness:**
  - Instant transition to natural tone damping without brace  `0.12 с` legs, `0.25 с` arms, `0.35 с`, neck `0.40 с`, `torqueLimit = 0.5 * nominalTorque`, `f = 4 Гц`, `ζ = 1.0`, plus anatomical joint friction (`jointFriction`)to make sure the body settles naturally rather "than" freezes or "breaks with a cloth".

### 4.5. Module 5: Honest Get-Up Pose Matching

1. **Bug fixing `yaw` (`npc_ragdoll.cpp:191–196`):**
   - Instead of reading `initialObject` ( *up to* drop orientation), we calculate the actual horizontal vector of the reclining body `dir = normalize(flat(chestPos - pelvisPos))` (or `pelvisPos - chestPos` depending on `onBack` and the direction of the clip `S_WOUNDED`/`S_WOUNDEDB`!).
   - Check where the character is going in the first frame of the lift clip, and set `angle` NPC so that **recumbent posture of the lift clip coincided on `yaw` with the recumbent body on the ground with accuracy `< 10°`**!
2. **Physical pickup (`pre-getup`, `0.15–0.22 с`):**
   - Before the destruction of `ragdoll` (when the body is calmed down and lifting starts), switch on soft motors to the first frame of the lift clip (`f = 6 Гц`, `ζ = 1.0`, `0.18 с`), pulling the extended arms/legs closer to the starting position of the clip, and only then do a short (`0.12 с`) local crossfade in the lift animation. This removes the teleport of the limbs through the ground and scrolling the body in place.

---

## 5. Productivity budget and compatibility

- **CPU-budget:**  Ryzen (and Mac M1 Pro) 4 active humanoid in combat must be in **≤ 1,5 ms** p95 at the step of physics (60 Hz). Reducing the number of bodies from 24 to 15–17 and reducing overrides of iterations from `12/10` to `8/6` (due to the normal mass ratio ≤ 10:1) should Active Ragdoll v2 **faster** current v1.
- **Switching flag and backward compatibility:**
  - New `JIVAT_ACTIVE_RAGDOLL_V2=0|1` flag (during 1–4 stages – for paired measurements and "before/after" clips on one test bench; after acceptance, the old code is turned on by default, the old code is deleted by a separate PR or at the end of the step 5).
  - Ragdoll save format (`State v3`): Bodies loaded from an old save with 24 parts are either softly reset to `S_DEAD`/`S_WOUNDED` or remain compatible until the scheduled save version is changed.
  - All existing contracts (`gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-reach-contract`, `gothic-gltf-skin-test`) remain green at every stage.

---

## 6. Phased implementation plan and acceptance criteria

Each stage is separate PR unit/contract test, measurement CPU visually **clip-on Ryzen** (before/after `JIVAT_ACTIVE_RAGDOLL_V2=0` vs `1`).

| Stage | Contents PR | Check and clips | Budget Ryzen | Acceptance criteria |
|---|---|---|---|---|
| **0 (this PR)** | Code specification and audit (`reports/physics/2026-12-02-active-ragdoll-v2/README.md`) | `scripts/check.py`, `debt.py check`, reference | 0 min | Speck approved, all 9 problems and formulas fixed |
| **1. Rig on `BoneRole` (15–17 tel) + subtree moments** | Translation of `ragdoll.cpp` to `SkeletonProfile`/`BoneRole`; fusion of `FINGER`/`TOE`/`CLAVICLE` into compound; mass-table de Leva/Winter; calculation `nominalTorque` subtree; junctions without re-creation in `ensureMotors`; **bug `yaw` in `recoverRagdoll`**. | `gothic-ragdoll-contract`, `gothic-physics-contract`, `gothic-gltf-skin-test` + ragdoll test for non--BIP01 (Mixamo/MPFB) + `knockdown-launch` (clips before/after). | 2 run (~6 min) | The relation of neighbouring masses ≤ 10:1; 0 `BIP01`-substring; `recoverRagdoll` is similar to `yaw` within the limits of 10°; CPU grew up. |
| **2. Double-circuit PD of live reactions (`LivePD`)** | The upper body is entirely dynamic with a tone gradient; Parent-Space + World-Space chest/head stabilization; `mGravityFactor` tone-wise; angular velocity feedforward; feid-free physical return `reactionWeight`. |  `LivePD` contract (arrow, 1H/2H strike, block, batch) + pair clips on Ryzen (`melee-reactions`, arrows, fight 2v2). | 3 run (~10 min) | Visible whiplash of the head and torso twisting when hit in the shoulder/chest; no "'slack'" hands "and 'rubber seepage'" back into clip; 0 NaN/emissions; CPU ≤ 1,5 ms on 4 fighters. |
| **3. Stopping at the wall and hands (`Reach v2` + `Wall-Stop v2`)** | `Reach` on `BoneRole`; hand asymmetry (1 hand at `> 15°` angle, shift of `70 мс` phases to forehead); breast-level (`-14 см`); clavicle + upper torso; forearm twist distribution `50/50`; `wrist ≤ 55°`; pulse-quenching with a body at `wall_stop` instead of a solid `Idle`. | `gothic-reach-contract` + paired clips of running into the wall (forehead, 25°, 45°, pole, door, table) on `BIP01` and MPFB-hero. | 3 run (~10 min) | No "'hand-zombie'" on the run for 2 m; palms at chest level without twisting the wrist "with a candy"; when hitting the wall, the weight is read as quenching with the body and elbows; work MPFB. |
| **4. Procedural Euphoria-style Fall & Brace** | Ballistic contact predictor; procedural 2-bone IK hands to the actual touch point; re-impacted depreciation (`5 Гц`, `ζ = 1.3`, without jumping `25 Гц × 90`); `chin tuck` head-on; kneeling instead of `4×` logs; natural-death. | `gothic-ragdoll-contract` + paired clips of falls (even, slope, stairs, against the wall, with a turn in the air, death vs knockdown). | 4 run (~14 min) | Hands reach for the real surface (including slope/wall), gently bend without rebounding; `headImpact < 2.5 м/с` flat; no fall by "a cut down tree"; it's clipless `S_BRACE_*`. |
| **5. Physical Get-Up + Cleaning v1** |  `pre-getup` (`0.18 с` lifting motors to lift position before moving to clip); default activation of v2; removing temporary v1 flags and updating `docs/physics-ragdoll.md`, `docs/physical-character-plan.md`, `docs/features/engine-physics.md`. | Full package of clips (hit → knockdown → brace → lift + wall) + e2e `m0` + `scripts/island.sh` (layer `platform`). | 3 run (~15 min) | Seamless standing from any orientation (belly/back/side); all contracts, `island.sh` and e2e are green. |

---

## 7. Known risks and traps

1. **Hands/weapons penetration during `LivePD`:** if the weapon in the `ZS_RIGHTHAND` slot goes into physics with a large amplitude, the blade can penetrate its own torso. Protect: Keep `DisableParentChildCollisions` + if necessary to limit the internal swing of the shoulder and keep moderate `tone ≥ 0.25` on the armed hand while swinging.
2. ** `RenderRig` (MPFB) conflict and `Reach v2`:**  `RenderRig` now transfers wrists and the opening of the brush to the MPFB hero over the top of the wrist `BIP01` (`mdlvisual.cpp`). In the 3 stage, you need to immediately test `Reach v2` for a `RenderRig` hero so that the twist forearm correctly comes to the MPFB hands.
3. **Energy at `SetGravityFactor` + `AddTorque` in Jolt:** `World-Space PD` via `AddTorque` not included in the implicit Soul of Restrictions Jolt if the ratio `k_w` it can be too large to explode `dt = 1/60 с`.  `World-Space PD` is therefore strictly limited to the soft frequency (`≤ 4 Гц`, `ζ ≥ 1.0`, clamp at `≤ 0.4 * nominalTorque`) and is further tested on `dt = 1/30` steps and `1/60 с`.
4. **Predictor instability on corners and small objects:** single beam predictor can "blink" at the junction of steps or barrel. Protection: short smoothing of the palm point (`follow ≈ 40–60 мс`) and hysteresis of target switching.

---

## Status of implementation

| Stage | Contents | PR | Status |
|---|---|---|---|
| 0 | Research and specification Active Ragdoll v2 | #1966 | Ready |
| 1 | 17-private humanoid rig on `BoneRole`, mass de Leva/Winter, subtree `nominalTorque`, Pre-created JDCs, Honest `yaw` lift | #1971 | Ready |
| 2 | `LivePD` — connected upper body, `PositionAndVelocity` + World-Space PD, gravcompensation, physical return | #1974 | Ready |
| 3 | `Reach v2` (`BoneRole` + `ForearmTwist`), `AAA Wall-Stop` (single-brake, pelvis + 2-bone IK leg, arm autoletting) and `NPC-Bump v2` (`ShoulderDip` + `LivePD`) | #1976, #1979 | Ready |
| 4 | Procedural `RagdollFall` (Euphoria drop, predictor 2-bone IK, `Chin Tuck`high-altitude `knockOff`,  death fade) step-by-step + limit audit joints (`Foot`/`Hand`/`Neck`/`Head`, 10/8 iterations, `Gaze::clear()` at `BS_LIE`) | #1983, #1989 | Ready |
| 5 | Physical `Pre-Getup` (0,18 with pull-up  0 `S_WOUNDED`/`S_WOUNDEDB` on `6 Гц, ζ=1.0`) and enable Active Ragdoll v2 by default (`JIVAT_ACTIVE_RAGDOLL_V2=0` left as rollback) | Stage 5 | Ready |
