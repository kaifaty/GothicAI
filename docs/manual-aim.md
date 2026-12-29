# Manual aiming with bows and crossbows

Status: Handsight - the only mode of bow and crossbow hero;  NPC archers are enabled by default; bow, crossbow, hit zones and step with a sight work. [Plan and log](#plan-and-log).

## How it works now

- Handsight - the only mode of bow and crossbow hero with 2026-11-08. The hero aims from behind the shoulder: the paint pulls the bow, the release shoots; PKM and jump lower weapons, Shift holds its breath. The crossbow has no tension.
- Skill reduces swing and spread. The force sets the speed, the tension limit and the retention of the bow, and the crossbow has a platoon. Sleight of bow is responsible for recharging rate, soothing and damage; tension-free.
- The arrow flies along a line in the hand and falls under the influence of gravity. The speed of the arrow is proportional to the tension `f`. Getting hit solve body zones without rolling a cube; tension changes damage to armor, zone - after it.
- The sight and an arrow take the body zone they meet first. Every person near the segment up to the wall is asked for the distance to their zones (`NpcBodyList::rayTestAll`, `BulletCallback::meetsPrecise`), then the nearest zone wins: an arm stretched out in front of a neighbour is in the way. The shooter is passed over; an arrow that a dodger evades goes to the next zone. Check: `gothic-physics-contract`, in the game `aim-order.bench`.
- With your weapon up, you can sit down, look sideways and slowly walk forward or backward. Recharging (`T_BOWRELOAD`, `T_CBOWRELOAD`) keeps the pelvic swing locally in the pose and does not shift the physical root of the standing (shooter including on the slope); the (`AimWalk`) step continues to work on top of it. Wheel tips bow for quick, less accurate shot; the hero leans in and comes closer.
-  NPC archers in Gothic 2 by default use the same mechanics: aim at the chest with correction for falling and moving the target, turn the previous chance of getting into a scatter. Pulled to a flat limit; the snatch is used only when the level tension is not enough for the minimum shot `f = 0,3`, and the jerk is enough.

The graduation is seen as an archer's. The pulling brush breaks off the string at 3 cm for 60 ms, moving away from the cheek at `1,5 + 1·k` cm, and to 0,3 with goes back along the neck to the ear still at `3 + 6·k` cm. In the head deeper than the posture, and deeper 1,5 cm it does not go. No one will return to his face, but he will be able to re-load it. Displacement of wiring for the view only: the sight takes the arrow where the brush would be without it (`BowDraw::seenOnly`). The ray brush for 30 ms is thrown to the archer at `0,5 + 1·k` cm and returned to the line. The bow in the fist turns its upper shoulder to the target at `2 + 6·k`° around the grip, to 0,23 with the grip again vertical, and trembles 16 Hz with the `1,5·k`° amplitude, attenuation `τ = 0,1 с·clamp(1/√r, 0,7, 1,3)`.  `S_LOOSE` 's let-down string plays with power `0,4 + 0,6·k`.  `k = clamp(f²·D/70, 0,15, 1)` power is taken at release (`Archery::releaseKick`): light bow on the half is 0,15, heavy on the full — 1. NPC they get it the same way. Line, moment of release, damage, speed of the boom and pace it does not touch. Turn off: `JIVAT_BOWRELEASE=0` (on test bench `bowrelease off`) - brush on 4 cm back and back to face, bowstring with full force. Design and sources — [research](../reports/archery/2026-11-03-release-follow-through/README.md).

Toughness for onions `D = max(10 + 0,5·(урон − 30), требование силы предмета, 10)`, `r = сила / D`. Smooth limit `f_s = min(1, r)`, break limit `f_b = min(1, 1,4·r)`. Hero pulls to `f_b`; above `f_s`, the jitter builds. It is visible: both hands with a bow are shifted across the arrow to ~2 cm (bands 3–5 and 8–11 Hz, as the archer's hands tremble at full tension), the pulling hand crawls forward along the arrow to 2,5 cm and returns. This shift does not change the arrow line: sighting error still gives trembling in the direction. And then the hands are left behind and the hands are not rested. Each tension tick goes down Hill: `df/dt = v₀·max((1 − φ)/(1 + 4φ), 0,05)`, `φ = f/(1,4·r)`, with a stop at the selected limit. `v₀` normalized to full tension for `T1 = 1,25 с`  `r = 1`; the bow inclination accelerates it as before. `Held` this means that the selected limit, including the incomplete. When `f ≥ 0,3` releases, it gives a shot, less – the bowstring is released.

Retention on current tension: `min(8 с, 3 с·R(φ)/R(1/1,4))`. At `φ ≥ 0,4`, the Rohmert curve `R(φ) = −1,5 + 2,1/φ − 0,6/φ² + 0,1/φ³`; below — `R(φ) = 1,5625·exp(6,8·(0,4 − φ))`. The branches match when `φ = 0,4`. After the limit of retention, shivering grows, even through 4 with the hero lowers the bow and gets tired. Crossbow uses the previous parameters.

The quiver hangs behind the right side while the hero or NPC wears a bow, in his hands or behind his back. With a crossbow and without a bow, there is no quiver, without arrows it is empty.
- **Place.** The quiver is suspended on a ring at the mouth, the ring is rigidly held on `BIP01 PELVIS`. The mouth on 105 cm above the soles, in 50° from right side to back, no closer to 20,5 cm from the axis of the body. The bottom is pulled back to 20° and out to 8°.
- **With a bow in your hands, sideways.** While the bow is in the hands, the quiver hangs directly at the right side (0°, `Quiver::BowAround`), with the same inclinations. The ring is pressed by armor at this place separately. The transfer goes along the belt: the ring in the arc around the axis of the body, the turn of the pipe is smooth (`Quiver::localNow`). When snatching a bow (`T_MOVE_2_BOWMOVE`, `T_BOW_2_BOWRUN`), the right hand standing at the thigh, on the 0–0,15 share of the clip takes the pipe from the front under the mouth. On 0,15–0,45, she leads the quiver to her side and to 0,6 releases it to the bow (`QuiverHand`: two-bone IK on a live quiver, the brush is turned like in the clip). When removing (`T_BOWMOVE_2_MOVE`, `T_BOWRUN_2_BOW`) the same is reversed 0,45–1. Without these clips, the quiver reaches himself for 0,35 s On the side, because from there the arrow line runs in 21 cm from the shoulder, not through the side ([research](../reports/archery/2026-11-12-quiver-to-hand/README.md)). On the test bench are speakers `qv_slide`, `qv_hand`, `qv_handmiss`.
- **Shift under armor.** Outside the ring shifts the mesh of the worn armor standing: tops and hard parts in the position of the anchor, without arms and head, with a gap 2 cm.
- **Movement.** Quiver hard, no springs: acceleration of the pelvis from the keys G2 - noise. Around the vertical, he turns halfway around the pelvis against the pelvis `BIP01 SPINE1`. Slow turn of the onion rack is not transmitted.
- **Assignment.** The quiver rotates around the ring on two axes, to 12°. The rotation is chosen by one solution for all touches, so that the sum of squares of penetrations is the smallest. Sources:
  - right thigh, shin, foot, forearm and hand;
  - quiver-points of armor - floors and leg;
  - bow and two-handed.

  Touching at the ring itself, closer to 7 cm on the axis, are not considered: turning them does not remove them. The concession goes through a critically fading filter without flight: 90 % per 0,15 s, no more than 1° per 1/60 s Wide sleeves of mantles - fabric, they do not push the quiver.
- **Earth.** The quiver that the earth presses down, lies on it and then returns.
  - The Earth is searched for by the rays of the collision of the world only when the bottom of the pipe is closer to 10 cm to the ground, and to 16 cm back. Standing, walking, running and sighting no rays.
  - Rays: three around the pelvis and two under the tube. The plane is raised to the highest level. New rays – when the pelvis or bottom of the tube has moved to 10 cm.
  - Earth is another source in the same solution. If 12° is left in the tube, the turn goes to 90°. Body and armor are then considered to weigh 0,1 vs. 4 at the ground. Added weight of the quiver: a fine for the height of the middle of the pipe above the ground, so that the quiver lies down, and not rises.
  - The target is taken and the position of the pelvis through 50 ms. Earth pushes straight to target, no faster than 20° per 1/60. The push is held until the pipe moves away from the ground at 2 cm.
  - Returns - critically fading filter: 90 % per 0,25 s, no faster than 20° per 1/60 s;  12° and closer – the usual concession.
  - The one lying still doesn't count. The quiver's step is also at the body in ragdoll.
  - Numbers and clips — [evasion](../reports/archery/2026-11-05-quiver-rolls/README.md).
- **Cost.** The quiver is considered in the layer of the species, without Jolt.
  - Scenes without ground (walking, running, walking, sighting): no more expensive than base plus 2 μs for 95 % of frames for each scene.
  - Ground mode (sneaking, evading, sitting, lying down): no more than 70 μs at 95 % of frames, processor time of quiver in the frame is no more than 200 µs.
  - Further 25 m from the camera and with an undrawn body, the quiver hangs at rest without calculation.
- **Land restrictions.**
  - Lying on his back, the ring itself goes into the ground at 6,7 cm, so the quiver cannot lie down: the bottom of the pipe on 21–28 cm above the ground.
  - The mouth (ring) goes into the ground to 8 cm: the ring is hard.
  - In knocked down and dead NPC scripts remove bow (`AI_UnEquipWeapons`), they have no quiver.
- **Arrows.** In the quiver, a cross of the arrow is drawn, which the character wears. Arrow is placed on the pole, the points converge to the axis at the bottom. Above the mouth can be seen 28–30 cm. You can see 0, 1, 3, 6, 9 or 12 arrows on the steps 0, 1, 2–4, 5–9, 10–19, 20+.
- **Deviation in sight.** While the bow is raised and the character test benchs (not `aimWalk`), the quiver reclines on the ring so that the plumage does not go to the right side: the smallest turn to 45°, in which the plumage is no deeper than 0,75 cm in the armor. No faster than 6° for 1/60 s; bow lowered - return for 0,25 with no flight. On the test bench — `quiver lift on|off`.
- **Recharging from the quiver.** If the content has its own `T_BOWRELOADQ` clips (overlays `HUMANS`, `HUMANS_BOWT1`, `HUMANS_BOWT2`), they play instead of `T_BOWRELOAD` with the same duration and pace in agility. The spine and ray arm hold the sight; right hand and head walk through the clip. Clips pull a quiver arrow from the side along its axis. From 0,10 to 0,28 lobe, the brush is led to the quiver as it hangs, and holds it until the spear comes out of the pipe. The generator holds the wrist to 60–68°, the elbow to 145° (test bench `rq_wrist`, `rq_elbow`). With 0,84, the brush is brought to the string. While the arrow is in the hand, the quiver is one less (`Npc::setQuiverTaken`). Clips build `scripts/content/anim/reload_quiver.py` on keys `reload-quiver.json`. Without clips in content - recharging G2. Turn it off: `JIVAT_QUIVERRELOAD=0`. [Report](../reports/archery/2026-11-05-quiver-reload/README.md), test bench [`bow-reload`](../scripts/bench/bow-reload.bench).
- **Body.** Model `ITRW_QUIVER` ([design and model](../reports/content/2026-11-quiver/README.md)) from `content/meshes/meshes.json`. Without the file, only arrows are visible.
- **Turn it off:** `JIVAT_QUIVER=0`.

Stands: [quiver-mount](../scripts/bench/quiver-mount.bench), [quiver-quick](../scripts/bench/quiver-quick.bench), [quiver-clips](../scripts/bench/quiver-clips.bench) clips, quivers near the ground [quiver-rolls](../scripts/bench/quiver-rolls.bench): evasions, sneaking, sitting, knockdown of the hero ([sample](../reports/archery/2026-11-05-quiver-rolls/README.md); columns `qv_gnd`, `qv_gndm`, `qv_gndt`, `qv_botup`, `qv_gmode`, `qv_trunk`, `qv_cpu` and others). [Report](../reports/archery/2026-11-04-quiver-mount/README.md), [place-and-motion](../reports/archery/2026-11-04-quiver-mount/research.md).

Modules: [quiver](../Jivat/common/graphics/mesh/quiver.cpp), [shot-point](../Jivat/common/game/archery.cpp), [heroism](../Jivat/common/game/playercontrol.cpp), [camera](../Jivat/common/game/aimcamera.h), [archer NPC](../Jivat/common/game/archerai.cpp); pose — [aim](../Jivat/common/graphics/mesh/aim.cpp), [bowdraw](../Jivat/common/graphics/mesh/bowdraw.cpp), [aimwalk](../Jivat/common/graphics/mesh/aimwalk.cpp); [zone](../Jivat/common/graphics/mesh/hitzones.cpp).

Turn off the NPC: `JIVAT_NPCAIM=0` or `[GAME] npcManualAim=0` in Gothic.ini. For them, the cube shooting is back. Previous bow model returns `[GAME] bowDrawByStrength=0` (by default `1`); `JIVAT_BOWSTRENGTH=0|1` priority ini. During the game - `toggle bowstrength` in Marvin, in the test environment — `bowstrength on|off`. Separate passages of poses: `JIVAT_AIM=0`, `JIVAT_BOWDRAW=0`, `JIVAT_BOWRELEASE=0`, `JIVAT_AIMWALK=0`.

Tests: Contract of tension, retention, release force and compatibility of the previous model `gothic-archery-contract` ([code](../Jivat/tests/archery_contract.cpp)); benches [bow-release](../scripts/bench/bow-release.bench), [manual-aim](../scripts/bench/manual-aim.bench), [crossbow](../scripts/bench/crossbow.bench), [npc-mech](../scripts/bench/npc-mech.bench), [npc-lead](../scripts/bench/npc-lead.bench);  `gothic-aim-contract` ([code](../Jivat/tests/aim_contract.cpp)) contracts and `gothic-aimwalk-contract` ([code](../Jivat/tests/aimwalk_contract.cpp)).

Stand: `hero-balance` holds the hero's root through `pin player 0 0 0` while retaining control and sight; before inserting the target `clear 20000` removes outsiders NPC within a radius of 200 m. `aimat` takes the fall correction to tension the release, not the current - otherwise the sight turns while the bow is pulled. `hero-balance` it is on the field of Onara, the target is set `put` and does not respond to arrows (`arrow feature off`).  `archers` team rewrites the world's NPC with long-range weapons: stiffness, `r`, `f_s/f_b` and what it will shoot.

Limitations: NPC with skeleton without sight support shoots cube; if the NPC bow has not stabilized beyond 3 c or its break point is below `MinDraw = 0,3`, the cube is returned for this weapon, too. In the air, in the water, lying down and when interacting with the subject, the hero from a bow and crossbow does not shoot.

## Plan and log

2026-11-08: removed classic auto-guide hero, shot on the key forward and mode switches; hand sight became the only one for the bow and crossbow of the hero. Auto-guide and NPC cube saved.

Status: 1 and 2 steps are made by 2026-10-12 (results - [stage 1](#stage-1-outcome), [stage 2](#stage-2-outcome)),  3 — 2026-10-13 (zones, crossbow, squat and look out, bow inclination, etc. step with stretched)bow, step 4 — 2026-10-13 ([final](#stage-4-outcome): cube as in Gothic2.exe, hero balance on the steps G2, NPC archers aim with their hands, by default turned on; zone multiplier moved after armour). Manual mode of the hero is enabled by default. Auto-targeting – dd25e239…cbb6d884 commits on a branch `claude/gothic-ik-animations-16d438`. And we're leaning on it.

### 2026-12-29 — two people on the line, in the game (#2399)

[`aim-order.bench`](../scripts/bench/aim-order.bench) on the Windows Ryzen: a bandit draws a bow at the hero, his arm stretched ahead of his body, a farmer stands beside him with the middle of his body a little nearer. Bow and crossbow, each from the game's camera standing, crouched and leaning out, and aimed from the head without the camera: 16 shots, then one at the farmer alone.

- **The sight.** In all 17 the game took the person the line met first, and the focus was the same. In 10 of them (4 with the bow, 6 with the crossbow, every stance) the old order by the middles would have taken the farmer behind the arm. For example (`bow-lean-1`): the bandit's arm at 226.7 cm with his middle at 298.6 cm, the farmer's body at 277.6 cm with his middle at 298.5 cm.
- **The arrow.** All 17 hit the nearest zone on their way. Three arrows of the bow met both people within one step, where the old order would have hit the wrong one:

| Shot | Bandit's arm, cm | Farmer, cm | Hit |
|---|---|---|---|
| `bow-camera-1` | 177.6 | 215.0 | arm |
| `bow-lean-1` | 185.9 | 242.7 | arm |
| `bow-head-1` | 170.3 | 246.0 | arm |

- **Once each.** Every arrow of the hero gave one `damage`, one push and one stuck arrow, all to the person it hit.

Limits: no bolt of the crossbow met both within one step, so for it the difference from the old order is shown on the lines of the sight and of the shot, not on a hit. The focus is looked for once a step, before the bodies move: with 5 cm between the two it was one step (33 ms) behind the poses once. Physics streaming was off (`JIVAT_PHYSICS_STREAMING=0`).

### 2026-12-26 — the zone met first (#2399)

People on the way were asked in the order of the middles of their bodies, and the first with any zone on the ray was taken. With two people side by side the arrow could go through the arm of the farther one into the body of the nearer one. Now the distances to the zones are compared before anything is applied. `gothic-physics-contract` holds the example of the issue (72 cm to the arm, 90 cm to the body) for both orders of the people and for every mix of resting and moving ones, with a wall, a gap between arm and body, the shooter and a dodger.

### 2026-11-30 — removal of demolition when recharging onions and crossbows (#1205)

The clips `T_BOWRELOAD` (all three steps, including `T_BOWRELOADQ`) and `T_CBOWRELOAD` have a `MOVE` flag, although both feet in the clip are stationary and only the pelvic pitch moves `BIP01`;  `Pose::animMoveSpeed` used to turn it into a capsule pitch (+ extrapolation to `TransEnd`), and `MoveAlgo::implTick` did not include slope rest mode in `BS_AIMNEAR`, which gave the ~1,9 cm demolition for recharging. Now the displacement of `BIP01` in recharging remains a local shift of posture (dimming by weight `AimWalk`), `Pose::animMoveSpeed` gives a pure `walk.move(dt)`, and `MoveAlgo::implTick` considers worth aiming and recharging without `AimWalk` rest on the support. On the test bench of [report](../reports/archery/2026-11-03-strength-balance/README.md#2026-11-11-repetition-phase-retention-and-interference-npc) without `pin player` total demolition for 5 recharge - 0,00 cm (bow and crossbow); contract - `testReloadRootStaysLocal` in `gothic-aimwalk-contract`.

### 2026-11-11 — quiver-load, circle 2

Clips of three stages - 50 k / s instead of 25, the shelf for all 0,76 shares. Fixed the start of the clip (remembered once per game), the jerk of the quiver on the withdrawal line and the re-energization of the leash after the exit of the tip. Head, body and axle of removal in railings; the fast archer had jumps of the 10–15 brush cm per frame. Waiting for roller-rolling receptions. [Report](../reports/archery/2026-11-05-quiver-reload/README.md#circle-2---step-clips-2026-11-11).

### 2026-11-05 — quiver reload, step 0

The pilot of his reload stopped at the measurement before the clip ([`bow-reload`](../scripts/bench/bow-reload.bench), columns `rq_*`). In the sight position, the axis of the quiver extending upwards passes through the right side and armpit: along the armour mesh - from 16 to 50 cm above the mouth, to 10 cm deep into the mouth. Next it goes to the jaw: head capsule −3,3…−3,8 cm. So on all three steps; the arrow would be pulled out through the body. The line is removed from the body by a turn from 20°, and the concession of the quiver - to 12°. The engine is ready for its clips (`JIVAT_QUIVERRELOAD`, `T_BOWRELOADQ`); without them in the content behavior of the former. Waiting for the user's decision: the quiver deviates when removed, another place or tilt, or another path of the arrow. [Report](../reports/archery/2026-11-05-quiver-reload/README.md).

### 2026-11-05 — quiver

The quiver went to the ground in rolls: to 47 cm in a slow roll back, to 21 cm in a sneak ([`quiver-rolls`](../scripts/bench/quiver-rolls.bench)). The land became a source of concession. While she pushes, the turn goes to 90°, the body weighs little, the quiver pulls down his weight; push to 20° for 1/60 s, target - with pre-emption 50 ms.

The result: in rolls, the pipe in the ground is no deeper than 1,3 cm, in sneaking on the field — 0; quivering. Not decided: lying on his back ring in the ground, the quiver does not lie down. User decisions: slow rolling in lats accepted, heavy rolling will be remade; lying on your back - compromise (option "g"); the price budget is divided into scenes without land and land regime. The user took a quiver near the ground on clips 2026-11-05; if the view of lying down does not suit, the next step is the ring slides along the belt. [Report](../reports/archery/2026-11-05-quiver-rolls/README.md).

### 2026-11-04 — right-side

 `ITRW_QUIVER` quiver hanged from hero and NPC archers while wearing bow. Detailedly, in [report](../reports/archery/2026-11-04-quiver-mount/README.md). How did you get there:
- **Hard on the hip.** Hand and foot passed through the quivers.
- **Pendulum 1,8 Hz.** Punch: The brush pushed the quiver to 19,6° per frame. Discussion — [research.md](../reports/archery/2026-11-04-quiver-mount/research.md).
- **Selection of seats by armor bags.** Selected seat 50° / 20,5 / 20 / 8.
- **Hard quiver with concession.** The limits of "A" (foot 5 cm / 6°) and "B" (10 cm / 12°) in numbers almost did not differ. The reason: touching one by one and arguing with each other.
- **Outcome.** One solution for the sum of squares of penetration, up to 12°.

User took a look at the clips. Touching at the ring to 3,4 cm and at the bottom in the run to 5 cm accepted.

### 2026-11-04 — discharge

Pilot on [study](../reports/archery/2026-11-03-release-follow-through/README.md).  `k = clamp(f²·D/70, 0,15, 1)` strength is taken from `f` and tightness at release. Pulling brush goes back along the neck to the ear, to the face does not return. The ray brush is thrown to the archer at 30 ms. The bow turns in its fist and trembles. `S_LOOSE` fire-gun. Previous 4 cm "there and back" remained under the `JIVAT_BOWRELEASE=0`. There is no hand to the target: sources say that the hand holds the line. Morph overlap `S_OVER` strings did not: at 60 k / s is one frame per 1–2 cm, and the second morph on the layer of the string argues with `S_LOOSE` for the slot. At the test bench, `volley` with a share of tension now releases as soon as the share is reached (previously the button was held and the bow stretched further: 0,5 gave a 0,93). The first version led the brush in the cheek on 3,3 cm: the jerk back went along it, and the G2 accent is already in the cheek. Now the brush goes out with a jerk and does not go deeper than 1,5 cm. The sight monitors the arrow in the hand and when reloading, so the displacement of the wiring from its input is subtracted. `manual-aim` on the same assembly with and without wiring 42 from 44 match up to 2·10⁻⁵, two-way before 5,6·10⁻⁴. Two identical runs without wiring diverge to 0,032: the test bench is indeterministic between launches. Numbers and paths to clips - section "After editing" of the report.

### 2026-11-03 — bow-stretching

Implemented variant A from [#814](https://github.com/kaifaty/GothicAI/issues/814): new scale of stiffness, speed on Hill and even limit from strength, jerk to ×1,4 with trembling. The lower limit of `ε = 0,05` speed allows you to reach the limit in finite time; `T1` selected according to the pace, see below. Retention is calculated from the current load and continuous Rohmert curve, boom speed — `speed·f`. NPC usually pull without a jerk, the exception is achievement `MinDraw`; inaccessible Threshold Returns Weapons to the Cube.  `bowDrawByStrength` flag is on by default, switching off returns the old onion mechanics. Pure mathematics and previous parameters check `gothic-archery-contract`; `stats` the test bench further removes the tightness, `r`, `f_s`, `f_b`. Damage, skill and crossbow retained; balance and acceptance of posture - separate steps.

**T1 = 1,25 s.** The four stages of G2 r ≥ 1  f = 1 in both models the accuracy and speed of the arrow are the same, the damage per second changes only the pace. The pace was shot at intervals of `hero-balance` (174 per stage, the position of the target does not depend on the position of the target). In T1 = 1, the student shot 21% more often than the previous one at 1,25 with all the steps within ±15%: beginner −4%, learner +15%, middle +10%, master −7%. Assemblies outside G2 are changed in design: strong +14%, trickster with light bow −14%, trickster with heavy −34% on pace and ×0,8 on damage.

 ON/OFF comparison repeated 2026-11-11 s `pin` and NPC isolation: demolition of 0,00 hero see the first point of sight between modes diverges maximum by 1,10 cm;  G2 23/24 cells within 95% noise (with the exception of `nov10_head`: 13 → 21), in `dexh`, the expected difference in hits is not confirmed in any of the six cells ([#827](https://github.com/kaifaty/GothicAI/issues/827), table in the report).  `archers` census in Khorinis (1): 34 NPC with long-range weapons all r ≥ 2,9 – no one pulls or goes to the cube. The posture holds incomplete tension without edits: bowstring at the tail ≤ 1,1 cm, bow in the hand 0,2 cm; shaking - to 0,9° sight per frame against 0,03° strong. [Report](../reports/archery/2026-11-03-strength-balance/README.md).

## Rationale

Now hitting from the arch is decided by the cube: the chance of skill falls with distance, the arrow flies into the center of the target. We want the player to aim and the physicist to decide the hit.

Characteristics are not depreciated. They determine how well the hero executes the shot:
- **skill** — precision;
- **strength** — tight bow, tension retention, crossbow platoon;
- **dexterity** — pace and damage.

## Decisions

| Question | Solution |
|---|---|
| Management | **LCD:** you pull it, you pull it, you let it go, you shoot it. **PCM** — bow down. **Shift** () hold hold your breath. Mouse moves sight. With the bow raised, **"sniffle"** - sit/stand up (step 3), **sideways** (hold) - look out from around the corner to the left or right (step 3), **mouse-wheel** then, turn the bow down and shoot it upwards (3), **forward** Walk with a strained bow, slowly, sneak (stage 3); jumper. |
| Camera | Over the shoulder. Approach proportional to the actual tension of `f`, including the incomplete limit `Held`. |
| Sight | **Check "v" with brackets "( )"** where you are going center (of the screen). The point of the tick is the point of sight, the tick itself is small and does not change. Brackets stand at such a distance as an arrow can go: swaying, trembling, the body has not yet turned behind the mouse, the bow rises or recharges. When stabilized, they converge to the tick "(v)", dispersing, pale. The size changes the spring without jerks: opens beyond ~0,2 s, converges beyond ~0,4 s The arrow flies in the real line in the hand. Previously, there were two options, both after runs rejected: the "honest" cross along the arrow line flashed while the arrow was applied, and lagged behind the mouse; one tick "^", opened entirely, with a large spread lost its shape and changed in a jerk. |
| Arrow fall | Honest: at long distances to take higher. |
| Cube | For the hero's arrows, retracted. Injury is defined by areas on bones. In NPC without sight support or with `npcManualAim` off, the cube is thrown as in Gothic2.exe (step 4). |
| NPC-archer | They aim for the same mechanics (`ArcherAi`stage 4), key `npcManualAim` in `[GAME]`a is on by default (`toggle npcmanualaim` in Marvin). Turned off, fired with a cube. |
| Strength tension | `[GAME] bowDrawByStrength=1`, `JIVAT_BOWSTRENGTH=0\|1`  ini, `toggle bowstrength` in Marvin, `bowstrength on\|off` in the test bench. Off - the old model of onions. |
| Enabling | Handsight - the only mode of bow and crossbow hero with 2026-11-08; shut off. |

## What's already in the code

- **Aiming** (`common/graphics/mesh/aim.cpp`). Turns and tilts the body to any direction, can tilt over the edge. The direction is taken from `Aim::Input::dir`, it is filled [`MdlVisual::updateAim`](../Jivat/common/graphics/mdlvisual_pose.cpp).
- **Arrow** — physical. Speed is set to shot: `WorldObjects::shootBullet(itm,pos,dir,tgRange,speed)`, `worldobjects.cpp:636`.
- **Camera** (`camera.cpp`):
  -  `Ranged` mode with wall collision (`calcCameraColision`);
  - up-and-down mouse-like — `spin.x`;
  - camera turn tied to hero turn (`mainwindow.cpp:972`).
- **Beam from the center of the screen**: inverse matrix `viewProj`, as in `Camera::listenerPosition` (`camera.cpp:518`).
- **Ray to NPC**: `DynamicWorld::rayNpc(from,to,except)`.
- **On-screen drawing**:  HUD block in `MainWindow::paintEvent` (`mainwindow.cpp:207-242`), projection of the point as in `paintFocus`.
- **Mathematics for IK** — `IkMath` (`ikmath.h`): `rotateAbout`, `axisAngle`, `rotationBetween`. Two-link IK is written inside `FootIk::solve` (`footik.cpp:708`) and should be carried out.
- **Chains of bones.** `FootIk` he's already got his right hand: `BIP01 R UPPERARM/FOREARM/HAND` (`footik.cpp:196`).
- **Test test bench**: `pin`, `freeze`, `hp`, `equip`, `give`, `press`/`release`/`tap`,  Aim columns in CSV, `bench_report.py`.

## What's missing or what's stopping

1. **Entering.**
   - While the LCM is clamped, the mouse does not turn the hero (`allowRot = !ctrl[ActionGeneric]`, `playercontrol.cpp:631`).
   - In the G2 scheme, the LCM + "forward" is a shot. While the LCD is clamped, `shootBow` is called every frame (`playercontrol.cpp:800-823`).
   - Shift (`Walk`) he doesn't hold on, he switches (`:197`).
   - In window mode, the LCM with the mouse stretching rotates the camera (`mainwindow.cpp:956`).
2. **Arrow.**
   - Flying from the point of ammunition to the center of the target (`World::shootBullet`, `world.cpp:685`). Without a target, it flies horizontally.
   - Fixed speed 30 m/s: at 20 m, a drop of about 2 m.
   - The position is considered to be `g·dt²` instead of `½·g·dt²` (`dynamicworld_bullets.cpp`, `moveBullet`), so the fall depends on the frame rate.
3. **Hitting.**
   - Arrow is tested on the ellipsoid frame NPC, magnified twice (`dynamicworld_internal.h`, `NpcBodyList::rayTest`).
   - Only the nearest body is taken.
   - NPC only check for tics when the arrow has not hit the ground. So the arrow in NPC at the wall goes into the wall.
   - `Bullet::onCollide` always stops the arrow.
4. **Damage.** `DamageCalculator::rangeDamage` the dice drops and the chance to get in falls already beyond 15 m (`damagecalculator.cpp:60-102`).
5. **Speed of animations.**
   - Neither the layer nor the sequence has a velocity multiplier (`Pose::Layer`, `pose.h:115`).
   -  `T_BOWRELOAD` recharges are always the same duration.
6. **Tetiva** — morph of bow that is triggered by an event from animation. You can't set a morph frame, there's only a launch (`visualobjects.cpp:373`). Do the bows have G2 tension morph, you still need to check according to the game data.
7. **Focus** searched for the hero (`WorldObjects::testObj`) direction, not the camera beam.

## Design

**Modules:**
- **`common/game/archery.{h,cpp}`**, new, clean functions. `Archery::stats(npc, weapon)` for skill, strength, agility and bow gives parameters of execution:
  - swaying;
  - tension-time;
  - breath-taking;
  - arch-speed;
  - let-off;
  - recharge.

  All coefficients in one table to balance in the test environment.
- **`common/world/objects/archer.{h,cpp}`**, new, shooter state in `Npc`:
  - stages: lowered → raises → imposed → pulls → holds → shot → reload;
  -  `f` tension from 0 to 1, retention time, fatigue, breathing;
  - sway generator: deterministic noise to make the test bench repeat.

  Entrances from `PlayerControl`, later from AI.
- **`common/world/objects/hitzones.{h,cpp}`**, new. Bone hit zones are built from `Skeleton` once, checked by beam on current posture:
  - head and neck, body, arms, legs;
  - capsules from bone to daughter bone, radii by size of skeleton;
  - for skeletons without `BIP01 HEAD` (blood fly, meat beetle) - the whole body, ellipsoid as now.
- **`common/graphics/mesh/bowdraw.{h,cpp}`**, new stage 2. Postures after `aim.apply`:
  - IK the right hand leads the hand along the arrow on `(1-f)·drawLen` to the bow;
  - trembling, breathing, wiring.

**Manual character frame:**
1. Mouse: Horizontal turns hero, vertical tilts camera. The camera's behind your shoulder.
2. The beam from the center of the screen hits the world or NPC at a point P; if there is nothing, take P in 100 m.
3. Desired direction: from the arrow in the hand to P, that is, with correction for parallax between the camera and the hand.
4.  `Aim::Input` is in the direction it is intended to go and **wobbling**. The swaying is a separate input, it is not smoothed out, otherwise the `TrackRate` filter will eat the shiver.
5. In the final position (`ZS_RIGHTHAND`, axis −X) we get the real line of the arrow. Her projection is the crossroads.
6. LCM release: the arrow flies out of this pose along this line with the release cone. Its speed depends on the bow, strength and tension. Arrow marked as accurate (`Bullet::Precise`).
7. Physics tests the exact arrow by zones: first NPC on the segment to the ground, then the ground. The hit zone and tension are transmitted to damage.
8. Damage: (gun + agility) × tension, then armor as now, residue × zone multiplier, no cube. AssessDamage and the other reactions don't change.

**Starting numbers** (pick up):

| Parameter | Rookie | Master | What depends |
|---|---|---|---|
| Full tension swaying, RMS on each axis | 0.9° (≈31 sm 20 m) | 0.25° (≈9 sm 20 m) | skill; fatigue; the multiplier bow has no lack of strength |
| Calming down after a turn or step | 0.6 s | 0.2 s | skill |
| Breathholding | 2 c, wobbling ×0.4 | 5 with | skill; then she went 3 with a sway ×1.5 |
| Full tension under `r = 1`, `T1` | 1,25 s | 1,25 s | strength/tightness; sleight-of-hand |
| Smooth limit/break limit | `min(1, r)` / `min(1, m·r)` | | `m = 1,4`;  30/65/150 Damage Strength – 10/27,5/70 Strength |
| Tension velocity | `v₀·max((1−φ)/(1+4φ), ε)` | | `φ = f/(m·r)`, `ε = 0,05`, `v₀ = (m/T1)·(−4/m − 5·ln(1−1/m))`; slope: `v₀/CantDraw`, `CantDraw = 0,6` |
| Holding to shivering | 3 full-on `r = 1` | ceiling 8 with | `min(8, 3·R(φ)/R(1/m))`; then the tremor grows, through +4, the bow drops itself |
| Twitch, `TremorBurst` | 1,5 × pitching | | multiplier `clamp((f/r−1)/(m−1), 0, 1)`; replaces `TremorWeak` in onions |
| Arrow speed | 50 m/s (light) | 75 m/s (tight) | bow; × f |
| Dispersion in leave | 0.6° | 0.1° | skill |
| Recharging `T_BOWRELOAD` | ×0.85 | ×1.6 | dexterity 0…150 |
| Reloading the crossbow `T_CBOWRELOAD` | ×0.75 | ×1.4 | power reserve over the desired crossbow (stage 3) |
| Zones | head ×2, body ×1, limbs ×0.6 | | multiplier after deduction of armor (up to 2026-10-13 was before the) |
| Partial tension | damage × f; less than 0.3 - no shot fired | | |

**Tightness of onions**: `max(10 + 0,5·(damage_total − 30), требование силы предмета, 10)`.  G2 bows usually have a dexterity requirement, so strength needs a scale. The crossbow remains the same tightness `max(0,6·damage_total, требование силы, 10)`. The `Stats::drawTime` field means time to a flat limit without a jerk - it is used by calculating the pace `ArcherAi`.

**Balance-point:** master confidently hits the head with 20 m, new to the case with 10 m. We compare the G2 cube at the same distances.

## Target: Archer posture

This is what we strive for at all stages of the shot: how a bow is held by a real archer. Sources: [archery360 — tension-point](https://archery360.com/2025/11/20/how-to-tie-nocking-points-for-recurves-and-longbows/), [tradbow — sculpting](https://tradbow.com/how-to-set-up-a-traditional-bow/), [Bowhunter — form](https://www.bowhunter.com/editorial/fundamentals-good-shooting-form/480687), [Archery Country — shoot up](https://archerycountry.com/blogs/archery/how-to-shoot-your-bow-uphill-or-downhill).

**Grab and arrow:**
- hand holds the bow by the handle below the middle of the bow;
- the arrow lies on the hand (in a traditional bow directly on the fist) and passes at the middle of the bow;
- arrow tail on the bowstring at its middle, tension point on 0,5–1 cm above the perpendicular from the shelf: the arrow is almost perpendicular to the bowstring;
- bow stands straight or slightly tilted to the side, the shoulders of the bow are perpendicular to the arrow, the arrow goes sideways from the handle.

**By stages:**

| Stage | How right |
|---|---|
| Overlay | tail in the middle of the bowstring, arrow on the fist |
| Tension | the hand leads the tail directly back in the arrow line; the arrow does not slide on the bow either up or down; the string is "V"with a top in the fingers |
| Full tension | tail on the face, the point of emphasis is always one; radius straight; elbow of the pulling arm on the arrow line |
| Shot | the bowstring goes forward along the same line, the pulling hand goes back along the face |
| Recharging | bows don't fall; the hand goes after the arrow and back, rounding the head |
| Up and down | tilt in the belt: hands and shoulders retain the letter "T", only the inclination of the body changes |

**What's wrong with G2 .** The bow stands straight and perpendicular to the arrow, that's right. But the hand holds the bow exactly in the middle, and the arrow passes on 14–15 cm above the middle, above the fist. The `S_READY` tension morph pulls the middle of the string back and at 15 cm upwards, towards this arrow. Therefore, under manual tension, the arrow slid along the bow: at the middle at the beginning, at the vanilla point at the top at the end.

**Implementation** (`BowDraw::alignBow`, `straightenString` in `resources.cpp`):
- each bow appears when loaded copies of string morphs: `S_DRAWN` from `S_READY` and `S_LOOSE` from `S_RELAX`. In them, the middle of the bowstring goes directly back, perpendicular to the shoulders, sideways only on 6 cm, to the arrow: the arrow passes from the side of the handle. Shoulders bend like a bell G2.  G2 morphs untouched: NPC and autosight use them;
- in manual mode, while the bow is held in sight and when reloading, the bow rises in the hand at 10 cm, and the left hand on IK raises it so that the straight-strung bowstring ends where the animation holds the tail of the arrow. Entering the pose for 0,3 s;
- the hand leads the tail along the arrow, the `S_DRAWN` string goes with it. The shot line is the same as the animation;
- when the bowstring is shot, it immediately goes to `S_LOOSE` with a shot force (the release animation event comes to the 2–3 frame later and is skipped), and the arrow is removed from the hand (`MdlVisual::dropAmmo`; Jivat I left it in my hand until the next one).

**Stand criteria** (`bow-draw.bench`, column `bd_*`):

| Mera | Column | Goal | G2 | Current |
|---|---|---|---|---|
| Arrow above the grip point (top fist G2 - in 7,5 cm) | `bd_overgrip` | 7–9 see | 14,3 | 8,3 |
| Arrow relative to the middle of the bow | `bd_atmiddle` | 0 ± 2 cm | +14,8 | −1,1 |
| Tail is the middle of the string | `bd_nockgap` | 0 at full tension, sideways ≤ 2 cm at the beginning | — | 0 / 1,8 |
| Arrow past the handle, sideways | `bowgeom` | ≥ 0,5 spot | through | 1,3 cm |
| Arrow to the shoulders of a bow | `bd_square` | 90 ± 3° | 88,4° | 88,4° |
| Side-tilt bow | `bd_cant` | ≤ 10°; quick-shot 30 ± 3° | 1,8° | 1,8°; inclined 28,2° |
| Left hand is not reaching | `bd_bowmiss` | ≤ 1 cm | — | 0,2 |
| Brush, forearm, arrow in the head | `hd_hand`, `hd_fore`, `hd_arrow` | not deeper than 3 cm | 9 | 2,4 (cheek-shot) |
| Shot line | `aim.bench`, `manual-aim.bench` | how | | same shotgun |

Tested by `bow-draw.bench` scripts (all segments: beginner, master, pace 0,7 and 1,5, trembling, etc. recharge from three cameras) and sight up and down (35°, 60° up, 30°, 55° down): grip, middle and bow in target at all corners. Deviations from the objective:
- **Down the steeper ~45°**  G2 animation rolls the bow to the side (`bd_cant` 70°), up on 60° - on the side 16°. The archer would hold the bow straight, leaning in his belt. Correct - by turning your hands around the arrow, a separate task.
- **A sharp turn of sight** (on 60° per frame, only test bench) - one frame animation is not in the sight position, bow on this frame in the pose G2.
- **The string at the beginning of tension** — to 1,8 cm side of the tail: the arrow goes side of the handle, and the bowstring at rest in the plane of the bow. The full tension converges.

## Stages

Each step is a separate committ on the session thread. In main, only on command.

### Stage 1. Core: Playable

1. **Option.**
   - `GAME/manualAim` silently 0 (`gothic.cpp:84`).
   - `toggle manualaim` in Marvin (`marvin.{h,cpp}`).
   - `ManualAim::isEnabled()` patterned `Aim::isEnabled`.
2. **`archery.{h,cpp}`** — parameter.
3. **`archer.{h,cpp}`** — stages, tension, holding, breathing, swaying.  `Npc::archer` member, tick in `Npc::tick`.
4. **Entering** (`playercontrol.cpp`), separate branch when manual mode is on and the bow in the hands:
   - LCD pressed → `aimBow()`, then tension; let go shot;
   - PCM lowers onions (Idle);
   - Shift, when the bow is raised, breathing, not a step switch;
   - "no more" shooting forward;
   - the mouse turns the hero and with the clamped LCM;
   - in window mode with a raised bow, the mouse does not rotate the camera (`mainwindow.cpp:956`).

   While shooting only standing: walking lowers the bow.
5. **Camera** (`camera.{h,cpp}`, `mainwindow.cpp` tickCamera):
   - with a raised bow, the target shift over the right shoulder, a short distance, collision as is;
   -  `Camera::setFovScale(k)` reassembles `proj` (`camera.cpp:129`) to approximate under full tension.
6. **Direction and swaying.**
   - `Npc::setManualAim(point)` from `PlayerControl` on the center of the screen.
   - `MdlVisual::updateAim` takes a hand-point instead of a target.
   - `Aim::Input::sway` added to `Aim::apply` without smoothing.
7. **Arrow line.**
   - `MdlVisual`/`Npc::arrowRay(pos,dir)` posture (`ZS_RIGHTHAND`, −X).
   - `Npc::releaseArrow()`: S_BOWSHOOT, `WorldObjects::shootBullet` with this posture, cone and speed. Ammunition is written off as in `shootBow`.
   -  `Bullet`: `Precise`, tension, zone.
8. **Physics of precision arrow** (`dynamicworld_bullets.cpp` moveBullet):
   - first NPC at the point of entry into the ground;
   - ellipsoid candidates sorted by distance;
   - spot-checking; miss - the arrow flies further.
   - Same for NPC, which itself enters the arrow (`onMoveNpc`): the bones are asked over the way the NPC made in that move.
   -  `½·g·dt²` drop for all projectiles. NPC-the archers will become a little more precise, this coincides with their own ballistics in the `bulletVelocity`.
9. **`hitzones.{h,cpp}`** for the people and automatically for the rest of the; `Npc::rayHitZone(from,to,t)`.
10. **Damage** (`damagecalculator.cpp`): for an accurate arrow there is no cube and decline in distance; damage × tension, after armor × zone multiplier.
11. **Crossroads** in `MainWindow::paintEvent`. The arrow line intersects with the world and NPC, the dot is projected onto the screen, a small cross is drawn with lines `Painter`.
12. **Focus on the beam of sight**: NPC under the crosshairs through `rayNpc` and `testFocusNpc`, without "a sticky" focus.  `setTarget` is the name over the target and the response to the threat.
13. **Test setup**, see "Verification".

**Ready when:**
- you can shoot anywhere with a mouse;
- the cross-hairs swing and arrows fall on it with an honest fall;
- head-to-head ×2;
-  `manualAim=0` auto-aiming is unchanged: `aim.bench` gives the same number.

#### Stage 1: outcome

**Code:**
- `game/archery` — parameter;
- `world/objects/archer` — stages of tension, retention, breathing, swaying;
- `graphics/mesh/hitzones` — bone-capsule;
- hand-branch `PlayerControl`, the camera from behind the shoulder in `Camera`, crosshairs in `MainWindow`;
- precise arrows in `DynamicWorld` and `Bullet`, damage without a cube in the `DamageCalculator`;
- booth: `manual`, `stats`, `aimat`, `volley`, `immortal`, `zones`, `open` (was `clear`,  main is the name occupied by cleaning NPC), the table "Manual aim" in the report, script `manual-aim.bench`.

**What's turned out along the way:**
- **Head and rough check.** Rough NPC for arrows is a sphere around the legs with a radius of a box of collisions, and the person's head does not fall into it. For accurate arrows, its own test: the segment passes within two radii of the box from the middle of it. Next, the bones decide.
- **Arrows and stone.** From stone and metal, arrows bounce back to 3 times, this is old behavior Jivat. In the log, misses are recorded on the first touch of the ground.
- **Arrow fall.** The step was counted with `g·dt²`, now with `½·g·dt²` for all rounds.  NPC auto-targeting hasn't changed from this.
- **Bot test bench takes higher**, as an archer (`aimat ... raw` - directly in the center of the zone). So the test bench measures swaying, not ballistics.
- **Point in the clearing.**  `NW_XARDAS_TOWER_VALLEY_091` ahead of the cliff at 11 m. The script shoots at `NW_XARDAS_TOWER_VALLEY_01` (`turn 225`): there 50 m is open, but the ground goes down, the farmer hangs at the height of the hero.

**Stand numbers** (the bot aims perfectly, without human corrections; 5 line-shot; A shortcut that has fallen far, the report writes in the next line):

| Whoa | Goal | Hitting |
|---|---|---|
| Master (120 agility, bow 100%) | head, 10 m | 5 from 5 |
| Master | head, 20 m | 5 from 5 |
| Master | body, 20 m/ 30 m | 4 from 5 / 4 from 5 |
| Beginner (15 agility, bow 10%) | body, 10 m | 4 from 5 (head, body ×2, limb) |
| Rookie | body, 20 m | 3 from 5 |
| Rookie | head, 10 m | 0 from 5 to head (1 to body) |

- **wobbling** under full tension: new 1,8° RMS on two axes, master 0,35°.
- **Tension:** 0,93 from the beginner, 0,53 from the master.
- **Breathholding:** ×0,4, the stock is spent for 2,5 s
- **Retention beyond the limit:** trembling, then hands lower bowstring, no shot, fatigue 1.
- **Damage** with agility 15 and bow on 15: −15 body, head −45. This (15+15)×2 minus protection 15.
- **Full-tension:** damage ×0,59.

**Checked in the test environment, but not with hands:**
- playcam over the shoulder with a tension approach;
- focus sight-beam;
- shooting without a handsight has not changed (`aim.bench` - same numbers and same dead sheep).

**Post-run sight** reworked: tick "v" at the point of sight (in the game - exactly the center of the screen in this frame), brackets around it show the spread of the arrow. During recharging, the brackets are wide, the sight does not move.
  - At full tension, the spread of 0,8° in the master (brackets converged to the tick) and 3,2° in the beginner.
  - Smoothness (`crosshair speed max / its step` in the report): before the disclosure immediately went at a speed of 130° / s, now accelerates with a spring, maximum 38° / s, increase per frame (30 k / s) no more than 23° / s. Getting the same shot in the shot.
  - Draws `ui/crosshair.{h,cpp}`: game and overlay test bench - the same lines.
  - The body in manual mode catches up with the mouse three times faster (`Aim::Input::manual`).
  - The window in the background and the test bench mouse no longer capture.

**Only with hands** (mouse test bench doesn't move):
- mouse-feeling;
- mouse-snap;
- sight in the interface the (test bench draws the same lines on the overlay, the game does not write its own interface in the frame).

### Stage 2. Body and rhythm

1. **Two-tiered IK** take from `FootIk::solve` to `IkMath` (common to the legs and hands) and the legs do not change.
2. **`bowdraw.{h,cpp}`**:
   - right hand stretches from bowstring to the point of stop;
   - the first one is the master of the breast, the master of the cheek;
   - the arrow in the hand moves along its axis;
   - when lifting and recharging, the weight of the passage smoothly increases until the animation reaches the sight.
3. **Partial tension** it is visible to the eyes: damage and speed on `f` are already working from the stage 1.
4. **Trembling** from fatigue and lack of strength on the hands and shoulders (the same noise as in the sight), breathing with the chest, wiring after the shot.
5. **Speed of the animation layer** (`pose.{h,cpp}`):
   -  `Layer` has a constant speed, set at start;
   -  = (now − sAnim)·speed – through one assistant in all places where now `tickCount - sAnim`: frames, `isFinished`, `canInterrupt`, events, sounds, particles, step speed;
   - when switching to `next`, the speed is reset in 1.
   - Right away: `T_BOWRELOAD` in agility.
6. **Tetiva.** Check in the test environment if the bows have G2 tension morph. If there is - `VisualObjects` gets "put a frame of the morph", the string goes along `f`. If not, we'll pass.
7. **Sound:** creak strings when holding, from existing game sounds.
8. **`manualAim` default 1** — made before the stage, upon request 2026-10-12; `aim.bench` turns off manual mode to check for previous auto aiming.

**Ready when:** in the video, the hand pulls, holds, trembling and conducts; sleight-of-hand changes pace; reloading events (arrow in hand) do not get knocked down at any speed.

#### Stage 2: outcome

Made by 2026-10-12, `scripts/bench/bow-draw.bench` (script camera close to the side and front).

- **IK.** Two-tiered solver is made in `IkMath::twoBone`, feet on it. `aim.bench` before and after the same numbers.
- **Tension** (`graphics/mesh/bowdraw`, pass-through `Aim`):
  -  G2 animations keep bow pulled to face all the time. The right hand goes forward along the arrow as long as the bow is not stretched, the arrow in it. The brush retains the rotation, so the arrow line does not change.
  -  G2 bow - morph mesh: `S_NORMAL` rest, `S_SHOOT` tension `S_READY` retention (string pulled at 44 cm), `S_RELAX` release with vibration. While pulling by hand, `S_READY` is set with tension (`VisualObjects::setMMShape`), and animation events for the bow are skipped. The string is always on the fingers.
  - The G2 hand does not reach the bowstring at rest (not enough to 20 cm). The stroke is limited to the reach of the hand (92 % of its length), and the tension is stretched on this move: at the beginning the bow is slightly pretense, the hand moves from the first frame.
  - Reloaded after viewing, see below.
  - Release, not reaching the threshold of 0,3: bowstring returns for 1/3 s, no shot.
- **Emphasis on skill** (novice to the chest, master to the cheek) did not do. The lowered stop changes the arrow line, and `Aim` measures it to this pass, so that the arrow in the beginner would go upwards. The only benefit is visible, postponed.
- **Trembling.** Slow rolling (drift, breathing) turns the chest as before. Trembling (tiredness, weakness for bow) turns both hands around the chest: the arrow deflects the same way, the head stands. After the retention limit, the change in pitch per frame increases from 0,06° to 0,4°.
- **Wiring.** After the shot, the brush goes 4 cm back behind the face and returns (0,3 s, no jerks), the bowstring vibrates with a release morph.
- **Layer speed** (`Pose::setAnimSpeed`): the layer has its time from the start, through one function - frames, end, events, sounds, particles, step. Next animation starts at speed 1. `T_BOWRELOAD` it goes 0,85–1,6 times faster in dexterity.

  | Speed | Recharging |
  |---|---|
  | 0,7 | 1,67 s |
  | 0,93 (newcomer) | 1,27 s |
  | 1,45 (master) | 0,83 s |
  | 1,5 | 0,80 s |

  At each speed, the events are the same and at once: `S_RELAX` → an arrow in the hand → `BOWRELOAD` → `S_READY`.
- **Tension sound** I didn't find it. `READYBOW`  `Flap1.wav` is not present in the game; `BOWRELOAD` and `DRAWSOUND_BOW` is a whistle `Woosh_After_01.wav`. Tension without sound; need wav.
- **Test setup:** `bowdraw on|off`, `animspeed`, `sfx`; in the log written events of the animations of the hero and his sounds; column `bd_*`.
- **Regression:**
  - `aim.bench` (autosight, manual mode turned off:)table, events and damage on sheep the same;
  - `manual-aim.bench`: the newcomer gets shot as before. The master shot time shifted (reload faster), hence another random sample: at 20 m in the head 2/5 instead of 4/5 with the same spread of the arrow. The transfer of tremors to the hands of hits did not change;
  - `lean`, `gaze-ambient`: as before, within the limits of changes from the transitions of animations from main.

####  2 Stage: edits after viewing

Video: Arrow is applied significantly above the center of the bow; crooked arrow and hits the head.

- **Arrow above the center of the bow - so in the data themselves G2.** Measurement in the coordinate system of the arrow (`ZS_RIGHTHAND`): handle bow on 14 cm below the arrow line; mid-string at rest - at the height of the handle;  `S_READY` morph pulls her back and on 15 cm upwards, to the arrow line at her face. The arrow in G2 and at full tension goes in 14 cm above the handle, in the face it is imperceptible, and when applied it is visible.
  - Correction: The tail of the arrow follows the path of the middle of the bowstring (the morph top, `Morph::peakAt`/`peakMove`, is taken from the file when it is loaded), rather than along the arrow. The arrow is parallel to itself, the direction of the shot is the same. When applying the arrow lies to the center of the bow, to full tension rises into a vanilla pose at the face; the bowstring and tail of the arrow are always at the same point.
- **Recharging.** Vanilla `T_BOWRELOAD` has three troubles:
  - hand and new arrow pass through the head (metric: up to −9 cm inside the head capsule);
  - the bow goes down to the thigh, the arrow is applied there, the bow goes up again - in sight mode it looks broken;
  - hand is broken from face to quiver almost instantly (jump 17–33 cm per frame, speed up to 8–9 m / s).

  Now:
  - The upper body holds the sight position all over the reload (`BowDraw::hold`, up to `Aim`; pose is removed until the bow is motionlessly stretched, held relative to the direction of the body at the pelvis: animation turns the hips).
  - The hand goes from the cheek around the head from the right shoulder to the quiver - where the animation takes the arrow (its frame is on 12 % recharge, `Pose::animRelative`), and from there again around the head to the bowstring. The path is in cylindrical coordinates around the axis of the head, no closer to 15 cm to it; turning the hand along spherical interpolation, elbow on IK. No faster than 0,25, even at the dexterous.
  - `Aim` does not measure the arrow while the animation of reloading is going on (the hand of the quiver freezes, and the sight took it for a strained arrow, turning the chest on 80° downwards); `Archer` finishes recharging only after animation previously (at a slow pace, the "ready came" in the middle of it).

  | Recharging | It was | Stallo |
  |---|---|---|
  | A snatch of the brush off-screen | 25–33 cm | up to 5 cm |
  | Hand speed | up to 8,7 m/s | up to 3,3 m/s |
  | In the head, deepest | 9 cm | 2,4 cm (cheek emphasis at the time of shot) |
  | Onions | hip and back | raised up |

   `bow-draw.bench` scenario: recharge from still cameras on the side and back and from the game camera;  `hd_hand hd_fore hd_arrow` (distance to head capsule), `rh_*` (hand in body system), `bd_hold bd_nock`.
- **Master accuracy (2/5 instead of 4/5 in the head at 20 m) is not regression.** Running is a deterministic function of time, and hitting the head at 20 m (±0,3°) depends on the pitching phase in which the shot was shot. Any edit that changes time (recharge rate, its end) changes the sample. Check by 40 shots, master, 20 m, head, with only one shift of the recording start:

  | Shift | No tension | With tension (tempo 1) |
  |---|---|---|
  | 0 | 31 | 22 |
  | 137 ms | 23 | 27 |
  | 311 ms | 18 | 29 |
  | mean | 24 | 26 |

  Deflection of the arrow at retention (p50) everywhere 0,31–0,38°. For comparison, watch `off p50 / p90`, not hits; infections - only on large samples (stage 4).

### Stage 3. Expansion

1. **Monster zones:** check the radii of the heads by `quad-list`; wolf, darkwood, orc, troll, scavenger, field predator and more 20.

#### Step 3: grid-based hit zones

Done 2026-10-12. Testing on the 31 of the creature (`scripts/bench/zones.bench`: hero turns into each, zones are drawn on top, `overlay zones`) showed that guessing the thickness of the name of the bone and the size of the skeleton is not suitable. The wolf’s head is closed on 10%, the boar and scavenger on 0–1%, the troll’s body on 3%: the arrow in the head of the beast almost always counted past or into another zone.

**How about now:** capsule thickness is taken from the body mesh (`HitZones::fit`).
- When loading the model, each bone has points collected, up to 400 per bone. The top is the bone with the highest weight, the coordinates in the system of this bone. Hard parts (golem stones, shells) also gather, on the bones of their name. The head of a person is a separate grid on `BIP01 HEAD`.
- Each dot is the nearest capsule of its bone.
- The radius of the capsule is taken so that the 80% of its points falls inside, at the head of 90%: muzzle, back of the head, horns - also the head. Bones with less than three dots remain with the predicted radius.
- The far end of the head capsule is now tied to the head itself, not to the helmet slot: the slot in the animation shifts relative to the head, and the capsule slid from the face.

**Metrics test bench** (`zones <npc>`, "Hit zones"in the report:)the proportion of points of each body part within its zone in the current position. In brackets, the proportion of points that fell only in another (zone more 5%). `zones fit off` returns guessing for comparison.

| Body (network) | Head | Corps | Extremities | Fit the capsules |
|---|---|---|---|---|
| man (`hum_body_Naked0.MDM`) | 84% → 90% | 70% → 90% | 34% → 81% | 20 from 28 |
| wolf (`Wol_Body.MDM`) | 10% → 91% | 35% → 72% (10%) | 18% → 86% (7%) | 32 from 40 |
| warg (`Warg_Body2.MDM`) | 2% → 91% | 35% → 95% (5%) | 12% → 82% (6%) | 33 from 40 |
| monacoris (`Sha_Body.MDM`) | 19% → 95% | 13% → 89% | 9% → 83% (7%) | 30 from 38 |
| cock-boat (`Keiler_Body.MDM`) | 0% → 89% | 24% → 91% (9%) | 15% → 85% (12%) | 30 from 40 |
| sheep (`Sheep_Body.MDM`) | 68% → 91% | 15% → 93% | 36% → 85% | 32 from 37 |
| rat (`Mol_Body.MDM`) | 1% → 92% | 2% → 87% (5%) | 4% → 84% (7%) | 32 from 38 |
| giant-rat (`Giant_Rat_Body.MDM`) | 53% → 95% | 72% → 90% (6%) | 90% → 93% | 26 from 47 |
| dragon (`War_Body.MDM`) | 100% → 90% (10%) | 63% → 94% | 52% → 88% | 33 from 45 |
| fire-boar (`War_Fire_Body.MDM`) | 100% → 100% | 66% → 85% | 52% → 91% | 31 from 45 |
| squirm (`Lur_Body.MDM`) | 72% → 87% (11%) | 27% → 85% (9%) | 15% → 82% | 40 from 71 |
| snapper (`Sna_Body.MDM`) | 23% → 95% | 41% → 86% | 52% → 85% (5%) | 26 from 30 |
| scavenger (`Sca_Body.MDM`) | 1% → 94% | 28% → 91% (6%) | 10% → 85% (8%) | 31 from 35 |
| bloodhound (`Bhd_Body.MDM`) | 35% → 93% | 68% → 88% (6%) | 38% → 84% (5%) | 25 from 38 |
| swamp rat (`Swamprat_Body.MDM`) | 4% → 90% | 15% → 86% | 15% → 82% (13%) | 29 from 38 |
| troll (`Tro_Body.MDM`) | 6% → 95% | 3% → 88% | 5% → 91% | 45 from 52 |
| field-predator (`Giant_Bug_Body.MDM`) | 10% → 95% (5%) | 29% → 70% (15%) | 35% → 83% | 25 from 40 |
| slider (`Crw_Body.MDM`) | 12% → 96% | 51% → 82% (17%) | 72% → 90% | 25 from 43 |
| horn-knit (`Sc2_Body.MDM`) | 0% → 92% (7%) | 19% → 96% | 6% → 90% | 31 from 35 |
| alligator (`KRO_BODY.MDM`) | 4% → 90% (8%) | 63% → 87% | 17% → 84% (13%) | 31 from 45 |
| goblin (`Gob_Body.MDM`) | 0% → 93% | 19% → 91% | 1% → 86% | 20 from 28 |
| blood-fly (`Blo_Body.MDM`) | - | 67% → 100% | 32% → 93% | 32 from 45 |
| razor-plate (`Raz_Body.MDM`) | 23% → 95% | 41% → 86% | 52% → 86% (5%) | 26 from 30 |
| dragon-snapper (`Razor_Demon_Body.MDM`) | 10% → 91% (7%) | 36% → 84% | 30% → 88% | 27 from 30 |
| meat-beetle (`Mbg_Body.MDM`) | - | 12% → 100% | 30% → 87% (12%) | 19 from 32 |
| zombie (`Zom_Body.MDM`) | 85% → 89% | 73% → 93% | 30% → 82% | 19 from 28 |
| skeleton (`Ske_Body2.MDM`) | 88% → 92% | 74% → 95% | 76% → 86% | 21 from 28 |
| stone-golem (`Gol_Body.MDM`) | 8% → 90% (8%) | 21% → 95% | 7% → 87% (6%) | 27 from 35 |
| harpy (`Har_Body.MDM`) | 58% → 89% (11%) | 93% → 92% (8%) | 51% → 94% | 56 from 59 |
| demon (`Dem_Body.MDM`) | 79% → 95% (5%) | 35% → 95% (5%) | 34% → 96% | 54 from 78 |
| orc-warrior (`Orc_BodyWarrior.MDM`) | 8% → 90% | 25% → 92% | 4% → 79% | 27 from 33 |

The neck and body of some animals partially overlap the head (in the awry and harpy 11%): a shot in this part of the head will count in the body. In the hand sight on people hit within the sample spread (`manual-aim.bench`: deviations of the arrow are the same, the master on 20 m - 3 head from 5, as it was).
2. **Crossbow.**
   - State "charged".
   - No tension: LCM - lift and aim, release - shot.
   - `T_CBOWRELOAD` strength (layer speed).
   - The swaying depends on the weight of the crossbow.

#### Stage 3: crossbow

Made by 2026-10-12, script `scripts/bench/crossbow.bench`.
- **Bolt flew past the sight.** The sight aligned the line of the slot of the right hand, and the crossbow bolt lies in the left: on 31 cm in front, on 8 cm above and with a slope of 0,75° downwards. At 15 m, the shot went about 12 cm below, a strong 3 arrow from 3 bolts hit the legs. Now `Aim` aligns the bone in which the projectile (`Aim::Input::slot`) lies only in manual mode. Same shooter puts 3 from 3 in the body.
- **No tension:** The LCM picks up and holds, lets go - shot (it was like before, `drawTime` 0).
- **Reloading power:** `T_CBOWRELOAD`  0,75–1,4 times faster in the reserve of force over what the crossbow needs (weak arrow ×1,18, strong ×1,4 for light crossbow).
- **wobbling:** the crossbow rests on the shoulder, so it swings on 20% less than onion, but the heavy is stronger than the light (×0,9–1,3 in the desired strength 20–100).
- **Bolt speed** on 30% above the arrow of the same damage bow (light crossbow 65 m / s).
- **Charged:** shot removes the bolt, reload puts a new. If you lift the weapon empty, reload (`AnimationSolver::ReloadBow`) is played first, the archer is not ready until it is finished (`Archer::Input::loaded`). In fact, G2 is playing reloading with the weapon down, so it's insurance. Same for onions.

3. **Squat:** aiming for stealing lowers the pelvis, puts the legs `FootIk`. Steadier, but slower turn.
4. **Looking around the corner:** side-inclination.

#### Stage 3: Sitting and looking out

Made 2026-10-12, `scripts/bench/aim-stance.bench` scripts (outdoor) and `aim-corner.bench` (at the corner of a house in port).

- **Squat.** The key "steal" with a raised bow squats and stands up, the skill of stealth is not needed. If the hero was stealing, the bow rises already in the squat.
  - Pellow down on 28 cm (`FootIk::Input::crouch`, `AimCrouch`): knees bend, feet stand on the ground (contact error 0,1 cm). The same passage that puts your feet on the slope, so the squat works on uneven ground.
  - More stable: pitching ×0,7 (deflection of the arrow when holding 0,77° vs. 1,00° standing). But the body is folding behind the mouse on 40% slower.
  - The camera goes down with the hero. Recharging, raised body, tension work the same: everything is held from the lowered pelvis.
- **Looking out.** Steps sideways with the bow raised while holding, tilt the body this way from the waist to 22° (head goes to ~30 cm).
  - The slope is only where there is a place: the beam from the head sideways, to the wall is not closer to 15 cm.
  - The sight takes into account the tilt, like a tilt over the edge, and the arrow flies into the crosshairs.
  - The bow leans with the body.
  - Pumping ×1,25.
  - The camera goes after the head, and when tilted to the left goes to the left shoulder, otherwise, because of the left corner, nothing is visible.
  - Step back and forth, as before, lowers the bow.
- **Test setup:**
  - `corner <left|right> [n]` looks for corners at the nearest waypoints: the wall is right in front of the head, and if you lean out sideways, at 6 m free. `corner <left|right> go <i>` puts a hero in there;
  - `aimat ahead [dist] [height]` — point-on;
  - columns `a_side` (tilt, °), `ik_crouch` (squat `FootIk`, cm), `m_crouch`, `m_peek` (stand with keys).

  At the corner in the port, the arrow flies past the wall at 12 m when tilted to the right, although the wall stands in 2,5 m in front of the head.
5. **Side-tilt bow** near-fire.

#### Step 3: bow tilt

Made by 2026-10-13, script `scripts/bench/aim-cant.bench`.

**Like archers.** Traditional and hunting archers tilt the bow sideways on 15–30°: the upper shoulder goes to the pulling hand, right-handed to the right. Rationale:
- bow doesn't close;
- the arrow falls under the eye and serves as a pointer horizontally;
- it is more natural and quick to shoot straight without long aiming.

Price – accuracy at long distances: deviation from the slope increases with distance, and you should always keep the slope the same. Sources: [Bass Pro — why tilt](https://1source.basspro.com/news-tips/bowhunting/6921/importance-canting), [tradbow — instinctive](https://tradbow.com/?p=2870), [sponet — influence](https://www.sponet.de/sponet/Record/4084098?lng=en).

**In game:**
- The mouse wheel with the bow raised: down - tilt, up - straighten. The regime is maintained until it is replaced, and raising and lowering the bow does not throw it off. The crossbow has no slope, the wheel does nothing. Outside the sight, the wheel, as before, brings the camera closer.
- The bow rotates around the arrow on 30° (`BowDraw::CantAngle`), the upper shoulder to the pulling arm. The axis of rotation is the arrow line, so the arrow remains on the fist at the middle of the bow, the tail is in the middle of the bow, and the line of shot does not change. The left hand on IK leads the bow, the hand of the pulling hand turns around the arrow along with the bowstring. The slope is beyond ~0,3 s
- **Hurry up:** tension ×0,6 (archer with medium strength and dexterity - 0,47 with instead of 0,77 s), calming after turning ×0,6, the body catches up with the mouse in 1,5 times faster.
- **Improper:** pitch ×1,3, scatter when releasing +0,3° (no stop on the face, eyes not above the arrow). Crossroads revealed on 2,5° vs 1,8°.
- The arrow is moved down and sideways from the inclination, like a real bow, no. The archer's eye is above the arrow, and we have a camera sight and an arrow line aligns `Aim`. Tilt fee is just a scatter.

**Test setup** (`aim-cant.bench`, column `m_cant`, `bd_cant`):

| Mera | Right | Slanted |
|---|---|---|
| `bd_cant` (vertical; the animation tilts it to 1,8° the other way) | 1,8° | 28,2°; up on 28° — 28,6°, down on 38° — 27,7° |
| The tail is in the middle of the bowstring, the left hand does not reach | 0 / 0,2 cm | 0 / 0 cm |
| Arrow over the grip, at the middle of the bow | 8,3 / −1,1 cm | 8,3 / −1,2 cm |
| Tension | 0,77 s | 0,47 s |
| Deflection of p50 / p90 arrow at 8 m | 0,64 / 1,03° | 0,86 / 1,62° |
| Same for 25 m | 0,67 / 1,15° | 1,15 / 1,71° |
| Hit, 6 shots to the head at 8 m | 6 head-on | 4 head, 1 in body, 1 past |
| Entering the body at 25 m | 3 c body, 3 in limb | 1  2 in the extremity, 2 past (from the 5) |

The samples are small, compared by deviation. Older scenarios (`bow-draw`, `manual-aim`, `aim`) without tilt give the same tables as before it.

**The angle is from the vertical, not from animation** (shorts, 2026-10-13). The animations of the trained archer in G2 (2 talent) themselves keep the bow tilted about 60°, and the wheel tilt over them laid the bow at the master flat. Now the bow is placed on an absolute angle: straight - vertically, with a tilt - 30° to the pulling hand, whatever the tilt in the animation is. Measured (`bd_cant`): Newcomer straight 0° (was 1,8°), middle peasant and master straight 0° (was about 60°), with a tilt of 30° at all (was 28,2° at the beginner).  `bow-draw` and `aim-cant` measures are unchanged. Cube and auto-sight (no manual mode) hold the bow like animation.
6. **Step with a strained bow** — risk point: the animations of the sight in G2 are designed for the whole body.

#### Step 3: step with stretched bow

Made by 2026-10-13, script `scripts/bench/aim-walk.bench`.

**What was in the way and what was found.** In G2 with raised bows can not walk: the step plays an animation of walking on the whole body, and the bow falls. But the position of the sight `S_BOWAIM` (and `S_CBOWAIM`) moves only the upper body, from the `BIP01 SPINE1`. The legs in it test bench as they left the rise of the bow, the hips are turned on 57° to the goal sideways. This is seen by the `animinfo` booth team: it shows which bones the animation moves, how long it passes and where the hips look.

**Implementation** (`graphics/mesh/aimwalk`, passing poses immediately after animation, to tilt, IK legs, sight and tension):
- **Feet.** Root, pelvis and legs go on the animation G2 "onion in hands, sneak" (`S_BOWSNEAKL`; the `S_CBOWSNEAKL` crossbow, if not, is walking). This is a cautious step on bent knees, pelvis on ~9,5 cm below. The cycle goes at a speed of 1 m / s forward and 0,7 m / s back, back - the same animation backwards.
- **Relocation.** The hero moves the animation of the legs, its root (`Pose::animMoveSpeed`), so the feet do not slide: on an even place the hero goes exactly 100 and 70 cm / s, as the legs walk.
- **Upper body.** He stays in the sight position and only goes behind the pelvis up and down. The hips look where they go, the chest - at the target: the rotation of 35–57° is laid down on the spine, each of the three vertebrae about a third of the body. The chest does not move by a degree (`aw_chest` 0), the sight and tension work as a standing position.
- The steps go beyond 0,25 c and go beyond 0,3 s.
- Back and forth, now the bow is not lowered, it is lowered by the PCM and the jump. The steps sideways remained a look-out.
- **Pumping ×1,6 on the move.** Arrow deflection when 1,3° is held against 0,95° standing, crosshairs revealed on 2,5° vs 1,8°.
- In a squat, steps are no deeper than a standing squat: on the move, the `FootIk` squat decreases by how lower the legs go.
- `aimwalk off` switch off.

**Test setup** (`aim-walk.bench`, on flat grass at `NW_TROLLAREA_PATH_23`, columns `m_walk`, `aw_*`):

| Mera | Value |
|---|---|
| Hero's forward/backward speed | 100 / 70 sm/s, how is the root of the legs (`aw_speed`) |
| Turning the thighs from the chest, spreading out over the spine | 34–57° (`aw_twist`) |
| Chest's gone from sight | 0° (`aw_chest`) |
| The pelvis is lower than standing | 9,5 cm (`aw_drop`) |
| Stop-to-ground contact, p90 | 0,0 cm |
| Tail on the bowel, left hand not reaching | ≤ 1,8 / 0,2 cm |
| Arrow deflection p50 / p90 | standing 0,95 / 1,26°, on the move 1,30 / 2,30° |
| Entering the body at 10 m | standing 4 from 4, on the move 1 from 4 |

The hit samples are small. On uneven ground (at the edge of the `NW_XARDAS_TOWER_VALLEY_01` cliff) at the beginning and end of the steps, a jerk of the foot to 16 occurs see: `FootIk` turns off the support of the foot hanging above the ledge. It's his usual behavior at the edge, not his bow-footing.

#### Step 3: camera tilts over the edge

Made by 2026-10-15, script `scripts/bench/aim-over-edge.bench`: Wolf below Lobart's barn (hero on the roof) and under the gallery in Xardas' Tower.

**Previous state.** The body leaned over the edge, the arrow could fly down, but the camera from behind the shoulder remained at the shoulder of the standing hero, behind the edge. The player saw a roof or a wall and his own back, and from the goal - only the name under the crosshairs.

**Camera's behind your head** (`Camera::setAimLean`, `PlayerControl::implManualAim`).
- The point above the shoulder through which the camera looks goes forward and down with the head: on `Aim::LeanReach`·k and `Aim::LeanDrop`·k, where k is the proportion of the tilt (`Aim::playerProbe.lean` / `LeanMax`). The camera was also looking out.
- The slope is smoothed in the `Aim` itself, so the camera enters it and comes out smoothly, without jerks: from the tilt it moves beyond the frame no more than on 12 cm while the bow rises, and on 4 cm when the sight goes into the level.
- When the bow is lowered, the camera holds the tilt of the last frame until it returns from the sight, and only drops it when it returns.
- Not in the roof or in the wall: from the point above the shoulder standing to the inclined beam is launched. If something is closer, the point rises in 20 cm in front of the obstacle immediately, and moves back smoothly (4 / s).

**Slope and look** (`Npc::setAimLook`, `MdlVisual::updateAim`).
- The slope was counted only by where the beam from the center of the screen hits. While there is no inclination, this beam rests on the cornice in front of the legs, the angle down comes out less, the inclination is incomplete, and the camera does not look over the edge. It turned out a vicious circle: on the roof after sighting level and back down, the slope stuck on 42–48° instead of 55°, the crosshair remained on the eaves.
- Now in the hand sight, the slope takes the larger of two angles: to the point under the crosshairs and the angle under which the hero looks beam from (the center of the screen).
- NPC  `aimat` test bench without `mouse` tilt as before.

**Test setup.**
- `aimat ... mouse`: the camera of the game turns on the target like a mouse, the hero with it, the shot comes from the center of the screen.
- `goto pos x y z` he puts the hero where there is no way.

| Place | It was | Stallo |
|---|---|---|
| Roof of the barn, wolf in 160 see forward and in 7,3 m below | tilt 48°, under the crosshairs of the hero's back and cornice, the beam rests on the cornice in 26 cm below the legs | tilt 55°, wolf under the crosshairs, beam hits wolf; after the sight level and back |
| Gallery in Xardas Tower, wolf in 5,6 m below (78°) | camera above the railing, the back and the name Wolf are "visible" | wolf under the cross, arrow in the body (5,6 m) |
| Aiming at level, looking out (`aim-stance`, `aim-corner`) | — | as it was: tilt over the edge of 0, camera the same |

**Onions lowered - camera without jerk** (`Camera::setAim`, `Camera::tickAim`, 2026-10-15).
- It was: `Camera::setAim(false)` immediately returned the camera to the previous slope, and the camera from behind the shoulder still 0,25 with mixed with the usual. It turned around the shoulder at once with 85° down on 35°, and the game's camera jumped at 1,2 m per frame. It was in every sight.
- Now the tilt returns with the mixing. Track residue – smoothstep of sight share: slow at the beginning and end. The mouse moves the camera as usual, its movement remains.
- The tilt returns from where the restriction leaves it (not cooler than 85° down), and while the camera goes backwards, it can look upwards as if in a sight 80°. Otherwise, the pruning would eat up part of the way, and the camera would stand on 1–2° past the previous tilt.

| Place (`aim-over-edge`, 30 k/s) | It was | Stallo |
|---|---|---|
| Shed roof | shot where the bow is lowered: the camera moves to 121 cm | 9 cm; the camera goes smoothly, to 33 cm per frame, 85° → 35° per 8 frames |
| Gallery in Xardas Tower | 121 cm | 9 um, then the same |
| `aim-stance`, `aim-corner` | — | as it was: the bow is not lowered, the events and the table of the sight are the same |

**The camera moves away from the wall from the back smoothly** (`Camera::tickThirdPerson`, `aimRangeRoom`, 2026-10-15).
- Was: the camera range from behind the shoulder each frame was cut by collision rays, without smoothing. As soon as the rays from the back stopped touching the wall, the camera at once retreated to the entire range, by a meter and more per frame.
- Now, just like the tilt point (`aimLeanRoom`): the camera comes to the wall immediately so as not to look through it, but goes away smoothly, 4 / s.
- Jumping 1,1–1,2 m in `aim-stance` (`crouch_game`, `peek_game`) was a test bench error, not a camera. `view clean` gives the camera test bench a near-cut plane in the distance to the hero: after `cam follow 230` it is 130 cm. `cam game` it was not dropped, and the game camera was shot with a cut-off in 130 cm. The hero in the frame was not, and the lower beam of the camera collision, which goes to the edge of the near plane, went almost vertically into the ground under his feet. The length of the beam varies with tension, so the camera then rested on the ground (20 cm from the shoulder), then there is no.  `cam game` now returns 10 cm. The bushes in the valley near the tower of Xardas camera rays do not touch.

| Place (30 k/s) | It was | Stallo |
|---|---|---|
| `aim-stance`, `crouch_game` and `peek_game` (game camera) | 96–118 cm off-screen, shoulder and back; no hero in the shot | no more than 7 and 16 cm per frame, hero in the (frame edit test bench) |
| `aim-over-edge`, gallery: bow rises, camera rests against wall and moves away | 121 spot-on | to 15 cm per frame, from the shoulder 53 → 129 cm per 12 frames |
| `aim-corner`, `aim-over-edge` | — | the table and the table of sights are the same; the snatch on the 1,5 m on the roof remained: this `aimat ... mouse` test bench at once shifts the look from the wolf below to the sight in the level and back |

**Remaining work.**
- On the roof, the arrow still hits the cornice (flying 1 m). It comes off the string at ~50 cm in front of the feet and below the eyes, so the edge, past which the camera looks, it interferes with the camera. It's in the gallery.

### Stage 4. Balance and NPC

1. **Balance** in the test environment: hits on zones and distances for the beginner, the middle peasant and the master against the cube G2.
2. **NPC-archers on the same mechanics.**
   - AI takes higher with skill-dependent error, plus swaying and tension time on their characteristics; sharp-arrow.
   - Cubes out.
   - We compare the time of the fight with archer bandits and crossbowmen with the former (orcs with bows and crossbows in G2 are not: bandits, paladins, dragon hunters shoot).

#### Stage 4: outcome

Done 2026-10-13. Scripts `archery-smoke`, `npc-today`, `npc-mech`, `npc-fight`, `npc-lead`, `hero-balance`.

**Cube G2 - like in Gothic2.exe.** The formula is taken from exe (`oCAIArrow::ReportCollisionToAI`): to `RANGED_CHANCE_MINDIST` (15 m), the chance increases from talent to 100% close  `H − H·d/45 м`, that is, immediately after 15 m falls to two-thirds of talent and to 45 m to zero. Distance: Direct between shooter and target. Jivat counted the length of the flight of the arrow (it is 1–2 m shorter) and after 15 m along the line, more generous by one and a half times. On the test bench (`npc-today`, a bandit with talent 40%):

| Where is it | It was (Jivat) | Stall (as in G2) |
|---|---|---|
| 13,6 m | 50% | 45% |
| 14,9 m | 46% | 37% |
| 16,1 m | 41% | 25% |

Archers in combat themselves stand at 13–16 m, so the fight with them in G2 was much longer than in the previous year Jivat. At the same time: the path of the arrow after the ricochet was considered in cm / ms instead of cm, `Npc::hitChance` read talent behind the edge of the array.

**Stand as a balance tool.**
- In the log, each arrow has a shooter (`by`), the dice has a throw - distance, path, talent, chance and throw, each blow - damage before and after armor. It's all in `events.jsonl` over time.
- Commands: `seed`, `stats npc ... talent`, `npcequip`, `arc` (archers in a semicircle) `fight` (for real, `ZS_ATTACK`), `waitdown`, `still` (target doesn't recoil), `npcaim`, `archer` (archers shoot from position without combat AI), `volley` with accidental delay.
- Report: miss of each shot in degrees (arrow flies again to the nearest point to the target), σ and displacement with confidence intervals; hits predicted by σ through the target zone; cube recalculated from both formulas; damage per minute and time to death against armor sets; `aggregate` run-through.
- Without video, the test environment goes in 4,7 times faster than real time, the log is the same.

**Accurate fall correction.** `Archery::launch` solves the flooring arc from the point of the tail of the arrow. The sight of the test bench used to take the correction "from the legs" on a flat formula, the master on 10–30 m shot at 0,06–0,09° above, now there is no displacement.

**Hero balance.** Four stages, as in G2 (`hero-balance`, 30 shots per cage, the sight of the test bench is perfect): damage per second in manual mode against the G2 cube at the same stage, aiming better from the head and body.

| Step (talent, bow, strength and agility) | 10 m | 20 m | 30 m |
|---|---|---|---|
| newcomer (10%, Bow_L_01, 10/10) | 0,86 | 4,0 | 4,1 |
| student (30%, Bow_L_03, 30/30) | 0,79 | 1,65 | 1,57 |
| middle-class (60%, Bow_M_01, 60/60) | 0,79 | 1,16 | 1,25 |
| master (100%, Bow_H_03, 150/150) | 1,10 | 1,39 | 1,76 |

- Nearby manual mode is slightly slower than the cube: longer to pull.
- Further 15 m hands more profitable: the G2 cube cuts the chance with a stepping stone, the beginner to 3–5%, and physics is not able to do so.
- The goals from the plan are fulfilled: the master on 20 m gets into the head in 57% (17 from 30), new to 10 m in the 73% case and somewhere in everything 100%. A live player aims worse than the sight of the test bench, this is the margin between 1 and the 1,5. The table "Starting numbers" has not changed.

**NPC-archer** (`game/archerai`, `Npc::tickManualAim` — same shot of bow as hero).
- Combat AI decides to shoot (one `MV_ATTACK` attack is one arrow), `ArcherAi` picks up the bow, pulls, holds until the sight calms down (at least 0,2 s, no longer 1 s), and releases. Recharging comes with the same animation and speed in agility or strength as the hero.
- Aims at the chest: 15 cm above the middle of the body, there hits to the head and limbs balance each other. Correction for the fall is accurate, preemption - by the speed of the target during the flight.
- **Error: A G2 cube turned into a corner.** Before each arrow: the chance of a cube at this distance → the spread around the chest, in which a person is affected as (often table silhouette) → angle at this distance → minus the proper spread of the bow (measured in the test environment) → Gaussian deviation on this arrow.
- Two modes: "by seconds" (by default) - the same number of hits per minute as the cube; the archer shoots with his hands less often, so each arrow is more accurate. He measures his own pace of fire. "At the arrow" - each arrow is like a cube, the fight is longer.
- Without arrows, the attack immediately returns to the combat AI: the quiver is replenished in its cycle (`B_CreateAmmo`). Onions that never calm down for 3 s, go to the cube; the attack that did not shoot for 5 s is returned.
- While NPC is aiming with its hands, the eye only turns its head, otherwise the arrow would have gone off the line.

**Verification NPC.**

| Mera | Value |
|---|---|
| Own onion scatter in place, without AI error (`npc-mech`) | bandit 0,75°/0,78°, paladin 0,48°/0,55° (horizontal/vertical) |
| Error hits from the cube, in place (`archer`, 13 m): counted/predicted by σ/goal |  89% / 90% / 89%,  89% / 86% / 84% ("paladin second by"second in place, the archer shoots twice and 1,2 times less than the cube, each arrow is more accurate; the bandit on 13 m his pitch already gives the right, the AI error 0) |
| Damage per minute from four archers against the cube, "in seconds" (`npc-fight`) |  +11% bow bandit, −7% crossbow bandit, paladin −6% |
| Archers delivered at 25 m | they run to their distance and shoot (42 arrows for 30 with four) |
| Same thing, "by the arrow." | −33…−40% |
| Side-Running Hero, 3,7 m/s at 12 m (`npc-lead`) | pre-emptively, 4 bandit from 14, paladin 12 from 21; preemptively 0;  Jivat 0 (cube arrow flies into the center without preemption, you can run away from it completely) |
| One-archer tempo |  2,2 bandit with an arrow (1,15 cube with) |

- If the hero is thrown away by hits, the archers run after him. This is the usual behavior of combat AI, to measure the target hold `still`.
- Independent diff check (4 reviewer, each find was double-checked by a skeptic) found 11 errors, all corrected. Main: the archer, who was attacked on the run, stood, crossing his legs, to 5 s; now the run stops like a cube. The attack that combat AI stopped asking for, previously could shoot arrows on its own.
- Not done NPC they do not aim at the head, do not bypass their own (shooting through an ally, as in the case of a gun G2), miss near does not scare the target.

**Decisions after the outcome** (2026-10-13).
- NPC-archers aim with their hands by default (`npcManualAim 1`). Cube scripts (`npc-today`, `archery-smoke` fight) turn it off themselves (`npcaim off`).
-  NPC accuracy remains "second by second": arrows per minute are fewer than the cube, hits the same number. "About the arrow" is only in the test environment (`npcaim on arrow`).
- **Zone multiplier - after armor.** Tension weakens the arrow to armor, armor removes its, the remainder multiplied by the zone. The head is now twice as strong as the body with any armor. Earlier, the head was stronger in the plates at times: the middle peasant (loss 125) on the armor 100 head gave 150, the body 25;  50 and 25 are now 15 instead of the minimum 5.
  - Stand (Paladin with 100 armor, master with damage 300,  12 shots:)head 400 instead of 500, body 200, as it was.
  - Time to death in 520/100 (`hero-balance`, report recalculates both rules): middle-class aiming at the head with 10 m, - 34 c instead of 15 c, in the body - 52 c, as it was; the master puts two shots in the head, as before.
  - Table "Hero Balance" above read without armor, transfer it does not change.
- We'll think about NPC shots in the head later.

## Verification

**New test bench teams** (`testbench.cpp`, `scripts/bench/README.md`):

| Team team | What it does |
|---|---|
| `manual on\|off` | manual |
| `bowstrength on\|off` | bow tension from strength / previous model |
| `archers` | census of the world's main long-range NPC weapons and tension limits |
| `stats str <n> dex <n> bow <n> cbow <n>` | characterize |
| `aimat <npc\|x y z> [head\|body\|legs]` | point at a point instead of a mouse |
| `draw` / `release` / `lower` / `breath on\|off` | LCM, let go, PKM, Shift |
| `volley <n> <hold_ms> <npc> <zone>` | A series of shots, each log is written |
| `dummy <npc>` | fix NPC and make it immortal to count hits without death |

**Data:**
- **Columns CSV:** `m_state`, `m_draw`, `m_hold`, `m_fatigue`, `m_breath`, `m_sway_yaw`, `m_sway_pitch`, `m_cross_x`, `m_cross_y`.
- **Log lines:**
  - `[bench] shot: f= speed= from= dir=`;
  - `[bench] hit: npc zone dmg dist` or `[bench] miss: closest=<см>`.
- **`bench_report.py`:**
  - RMS wobbling;
  - time-to-shot;
  - zone-rate;
  - point-of-sight;
  - fall of the arrow at distance against calculation.

**Scripts:**
- **`scripts/bench/manual-aim.bench`:**
  - dummy on 5/10/20/30 m;
  - beginner/middle-aged/master;
  - full-tension;
  - fatigue;
  - breath;
  - shot down from the (wall slope over the edge should work in manual mode).
- **Regression:** `scripts/bench.sh aim` (auto-aiming doesn't change), `lean`, `gaze-ambient`.

**Visually:** video segments - hand, string, trembling, cross-hairs. Manual game with the mouse behind you: in the window and on the whole screen.

## Risks

1. **Camera and mouse sensation** — window mode on macOS, cursor centering. Checked only with hands.
2. **Layer speed** can knock down animation events (arrow in hand, sound). We run all segments of the onion at 0.7 speeds and 1.5.
3. **IK hands over animation** — elbow-jumping. Watch the video.
4. **Monster zones** and different skeletons.
5. **Balance:** manual mode should not become either simpler or much more complicated cube.
6. **Morph strings** it may not be in the game data.
