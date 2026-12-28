# Recharging from the quiver - pilot

2026-11-05. Branch `claude/quiver-reload`. Design, key K poses0-K7 and acceptance — [recharging](../2026-11-04-reload-from-quiver/README.md). Place of quiver - [suspension](../2026-11-04-quiver-mount/README.md) and [evasion](../2026-11-05-quiver-rolls/README.md).

**Status (2026-11-12): accepted.**  3 Circle – quiver on the side, while the bow is in the hands, it is moved by the right hand; the video below (section " 3"Circle below). Video user `quiver-side-r3.mp4`, 2026-11-12: "Great, let's go free". Clips `T_BOWRELOADQ` three stages are in the working content Mac (`content/models`), quiver — in the set `working-15` (`working-14` and part of the work `quiver`);  `cmp` checked with the recordings shot in the video. Step 0 was stopped: in the sight position, the axis of the quiver, extended upwards, passes through the right half of the body; user has selected the deviation of the quiver in the sight (step 1b).

##  3 – fracture of the arm (2026-11-12, not finished)

**User's note to the circle 2:** "the hand bends not in the shoulder and elbow, as it would be natural, but in the forearm, as it feels, breaking all the bones".

**The reason is the clip.** Wrist fold – angle between forearm (elbow → wrist) and hand (wrist → fingers): in clips of the 2 circle to 161–162° on all steps. For comparison: recharging G2 - to 72°, sight - 64°, in humans the wrist bends to about 80°. The fractures were in two places: on the approach to the quiver (17–22 % recharge, about 100°) and on the reversal of the arrow drawn to the bow (47–62 %, to the upper bow 160°). The generator put the brush only on the arrow, the grip of the bowstring - the arrow along the fingers. He put his elbow in the direction of the key. All the discord was on the wrist, and neither the selection nor the railing measured it.

**What's fixed in the generator** (`reload_quiver.py`):
- In each frame, the rotation of the hand around the arrow is selected and, between the keys of the sight, the rotation of the arrow in the brush. The axis is the normal palm (on the grid the hand is thinnest along Z), up to ±135°: on the quiver of the arrow lies across the fist, at the bowstring - along the fingers. The choice is for all the personnel at once. Price - folding of the wrist more 45° (at the sight - more than its own fold), twisting more 45°, elbow folded more 135°, hand or elbow in the head or body, turning the hand from frame to frame. Then, at the same prices, the elbow is turned around the "shoulder-wrist line".
- In the tests of the generator appeared `wrist`, `wrist_step` and `elbow`.

The result of the clips: wrist - up to 67–75° (in the last frame this is the position of the sight), the turn - within G2 (±40° vs ±43°), the elbow is folded to 145–150° (y G2 — 138°).

**remnant of geometry.** The axis of the quiver in the sight, extended upwards, passes in 13 cm from the shoulder joint: the mouth stands directly under the shoulder the (same thing that found the step 0). So when you take out, the hand folds in the elbow, like when you climb a bicep. Draw the line with the shoulder on 25+ cm can only be turned by turning the quiver on 50° and more.

**In game** ( `rq_wrist`, `rq_elbow`, new speakers) wrist – up to 153° at 0 and up to 164° at 2, in the middle of removal (0,41–0,48). A live quiver in sight looks forward, and the clip is designed for an axis along the spine. The engine leads the brush behind the live quiver, and the take-out goes on 40–47 cm forward from the path of the clip. At this point, `twoBone` transfers the elbow inside, to the chest (`rq_f` with a scalp (33; −45; −10) on (16; −12; 27) single-frame).

**User proposal (2026-11-12):** the fire is moving closer to the right hand. While the left hand reaches the bow, the right moves the quiver so as not to reach for the back. When walking from behind. This removes both reasons: the axis of withdrawal goes away from the shoulder, and the clip is built under the quiver in the position in which it really hangs in the sight. Exploring Place and Gesture — [quiver shooter](../2026-11-12-quiver-to-hand/README.md).

**User decision (2026-11-12):** place of quiver with bow in hands - 0°, right on the side.

**Work completed:**
- **quiver.** Second place (`Quiver::BowAround`) and moving up the belt.
- **Gesture.** The right hand moves the quiver when snatching and removing the bow (`QuiverHand`).
- **Side-side quiver clips.** Turning to the draw line — 0. New keys to K2 (above mouth), K4b (arrow reversal in front of face), K4c (to the shelf). The direction of the arrow between the keys is along the shortest arc: the previous interpolation of coordinate systems turned the arrow pointing backward through the body.

**Gesture in the test environment** (`slide.bench`): hand at the grip with a miss 0–0,05 cm, while the weight of the gesture 1. The hand goes into the tube at 3,5–5 cm - this is the grip itself. Same thing on the snatch run.

**Recharging in play** (same-bedroom 2; stage 0 / 1 / 2):

| |  2 (circle behind the back) | circle 3 (side) |
|---|---|---|
| wrist, the largest | 153 / 148 / 164° | 60 / 61 / 68° |
| elbow, largest | 155 / 147 / 146° | 141 / 140 / 145° |
| brush jerk, greatest | 6–18 cm | 7–10 cm |
| grip-truck (K2-K3) | 3–15 cm | 2–8 cm |
| forearm | −5 cm | −3 / 7 / 5 cm |
| head-to-head | — | 11–13 cm |

Not implemented:
- **Draw to K0** the fast archer - 9 cm at the threshold of 5 (the path of 575 ms is the same).
- **`bd_nockgap`** former: This is the end of the reload in sight.
- **Elbow**  145° in the middle of the extraction – 7° is higher than the G2.
- **Elbow hint in recharging** (`BowDraw::ownReload`) it's still on the humerus, not the middle of the arm, like in a gesture (`QuiverHand`). The quiver on the side is not very much maintained, and the elbow transfer test bench did not show (wrist to the side 68°).

## Circle 2 - Step clips (2026-11-11)

Branch merged with `main` (spaced `mdlvisual_*`, `testbench_*`, `npc_*`), the draft of the keys from the evening 2026-11-05 entered it. Stand - `lift.bench` and its shortened copy (0–2 steps two recharges, slowmo 4), Mac, light skin, content root - the working content of the game plus a quiver model and clips. Railbars - `rails.py` on 60 k / s game time. Records, video and tables - in storage `anim/2026-11-11-quiver-reload-r2/`.

**What was found and what was corrected:**
- **The clips were 25 k/s.** In a fast archer (2 step, agility 150, 575 ms) is a 23 frame; the engine interpolates between them broken, and at the brush stops the speed jumps to 30–50 cm per frame. Clips now 50 f/s, durations G2 are the same (58 / 54 / 46 frames).
- **Phase.** The 2 step was spent on the path from quiver to the 0,13 bow with (brush to 12,8 m / s), and then a third of the recharge was at the bowstring. Regiment (K5) all steps are now on `p = 0,76`, string with 0,84 (`BowDraw::OwnShelf`, `StringFrom`). On the superimposition of the fastest archer remains 104 ms, as required by the design (not less than the 100). The early keys of the 1–2 steps are taken from the 0 step: from the ear in front of the chin, to the right side, to the quiver.
- **The start of the video was remembered once per game** (`ownStarted` never reset between reloads). The fast archer started from the first recharge point of the 0 stage: the jump of 17 cm in the first frame. Now the start is taken again in each recharge.
- **The quiver on the line of removal turned jerky.** When he was grasping, he went from the angle of sight (up to 35°) to the arrow line (20°) for the first 9 cm of movement, and the brush on a leash jumped along with him. Now the turn is stretched on 40 cm of move (`Quiver::LiftRamp`).
- **The lead was released twice.** The arrow, turned to the bow, again lowered the point below the plane of the mouth (near the pipe), the engine took this for an "arrow in the quiver" and again led the brush behind the quiver: 19–30 cm per frame. Now the leash, frozen at the exit of the tip, is held until the end of recharging.  `off_axis` railings are considered before the first exit of the tip.
- **Approach to the quiver** (K2) a slowed down (`tension 0,35`), elbow on grip and pull above and outward: forearm out of side.
- **Turning the hand around the arrow** it is selected throughout the key chain (wrist twist plus turn between neighbors), rather than greedily key after key: the largest turn 87° → 54°, no jumps 90–180° between keys.

**A railing, full test bench** (worst in double, see; `head_*`, `trunk_*` < 0 — inside; jumping - `|Δx(i) − Δx(i−1)|` brushes for 1/60 s):

| double | head_hand | trunk_hand | trunk_fore | trunk_arrow | off_axis | jump_K0 | jump_K2K3 | jump_aim | bd_nockgap |
|---|---|---|---|---|---|---|---|---|---|
| slow_A / slow_B (step 0) | 2,2 / 2,2 | 6,5 / 6,3 | −5,4 / −3,6 | 0,9 / −3,1 | 2,6 | 6,0 / 5,6 | 3,4 / 3,3 | 1,5 | 1,9 |
| fast_A / fast_B (step 2) | 7,4 / 7,4 | 4,4 / 5,5 | −5,5 / −5,8 | −1,6 / −3,0 | 2,7 | 10,3 / 10,2 | 15,3 / 15,1 | 7,3 | 6,7 |
| user_t0_game / side | 2,5 / 2,2 | −0,1 | −5,0 / −5,9 | −2,6 / −3,7 | 2,6 | 2,0 / 1,9 | 2,9 / 2,5 | 0,5 | 1,9 |
| to the lap, first run: slow_A / fast_A | −0,9 / −8,4 | −1,6 / −3,8 | −5,7 / −4,8 | −3,1 / −1,9 | 9,3 / 5,9 | 6,5 / 18,1 | 4,8 / 11,2 | 1,2 / 7,3 | 1,8 / 6,7 |
|  G2 recharge on the same test bench: slow_A / fast_A | 0,7 / 5,0 | 6,0 / 9,1 | 4,7 / 7,1 | — | — | 1,3 / 0,6 | 0,3 / 1,4 | 15,2 / 8,5 | 1,8 / 6,7 |

Grab, arrow in hand and quiver on the arrow less - in one frame. Kick in removal: foot 0, floors up to 0,95 cm, arrow line in the 0,5–3,5 cm. Price of quiver in sight and reload - as before the circle: p95 44–60 μs, highest 111–118 μs, one frame 332 μs in `up_t0`.

**Not implemented (railing):**
- **Jumping at a fast archer.** Na Na Na K0 10 see, in grip 15 threshold 5. This is the acceleration path in 575 ms: the brush passes around 2,8 m. At the stage 0 — 3–6 cm.
- **Forearm at the hip in a grip** — up to 5,9 cm in measurement by armor points; I can't see it in the eye.
- **`bd_nockgap` 1,9 / 6,7 cm** threshold 1. With G2 recharging on the same test bench, it's the end of the reload in the sight, not the clip.
- **`manual-aim` before and after** the video does not touch the line of shot, `BowDraw` leads the brush to the bowstring according to the same rules.

## Step 0 - freeze before the clip

Stand on Mac ([`bow-reload.bench`](../../../scripts/bench/bow-reload.bench), now just frozen), hero in `ITAR_Leather_L`,  `ItRw_Bow_L_01` bow, target - NPC in 12 m, horizontal view. All in the chest axes `BIP01 SPINE2`: x up the spine, y to the left, z to the front, see.  `rq_*` 's new columns write `BowDraw` (below, "What's already done").

| | step 0 | step 1 | step 2 |
|---|---|---|---|
| quiver `rq_m` | −15,7…−17,5; −21,4…−23,2; −9,7…−10,8 | −19,0…−19,7; −19,9…−20,8; −10,5…−11,1 | −18,9…−19,5; −20,1…−20,5; −10,5…−11,7 |
| bottom-axis `rq_a` | −0,83…−0,86; −0,38…−0,46; −0,33…−0,34 | −0,89…−0,90; −0,28…−0,32; −0,32…−0,33 | −0,89…−0,90; −0,30…−0,31; −0,32…−0,34 |
| head `BIP01 HEAD` → `ZS_HELMET` | 36,1; 0,5; 2,9 → 48,9; −0,3; 5,7 | equally | equally |
| right-hander `BIP01 R UPPERARM` | 24,5; −20,7; 2,1 | equally | equally |
| grip of the (bow middle fist) | 20,7; 81,7; 20,7 | 18,1; 78,0; 30,8 | 17,8; 77,8; 31,1 |
| middle-string | 34,3; 58,6; 17,5 | 29,0; 53,7; 26,6 | 28,7; 53,5; 26,8 |
| tension-arrow | 35,0; 47,5; 11,5 | 28,4; 42,8; 20,4 | 28,0; 42,7; 20,5 |

The quiver is measured in the same place as the code `Quiver::fit`: offline calculation on the skeleton and `ARMOR_LEATHER_L.MDM` gives the mouth −19,7; −20,2; −10,5 andaxis −0,90; −0,29; −0,33. At the 0 stage, the mouth walks on 2 cm, the axis walks on the frames 3,5°.

**Arrow.** Mesh `ITRW_ARROW` — 94 cm: tail in 23 cm behind the `ZS_RIGHTHAND` slot, the point in 71 cm in front of it. In the quiver above the mouth of 28 cm (finning 3,5–23 cm from the tail), the point on 66 cm below the mouth. So the move to the exit point is **66 cm**, as the brief estimated.

### The pull line

The arrow goes along the axis of the quiver while the point inside: the course 66 cm. The axis extended upwards is tilted towards the body: the bottom of the quiver is set back to 20° and outward to 8°, which means the top looks forward and inward. The chest in the sight is turned sideways to the target, and the right side is directly above the mouth.

- **Corps.** Mesh `ARMOR_LEATHER_L` put in the position of `S_BOWSHOOT` step 0. The axis points are checked by beams in six directions: inside the armor in all six - from **u = 16 to u = 50 cm** above the mouth. It's the right side above the pelvis, the armpit, the shoulder at the neck. Depth – up to **9,7 cm** to the nearest peak. The 2 step is the same.
- **Head** ( `hd_*` capsule: from `BIP01 HEAD` to `ZS_HELMET`, r 10)cm the axis enters it on **3,3–3,8 cm** at the jaw, about u = 60 cm. This is a 6–7 cm in front of the head joint. So in all stages, in sight and in recharging G2 (23–90 frames on stage).
- **When.** The plumage of the resting arrows sticks out over the mouth at 28 cm, that is, the upper 12 cm is already in the zone u > 16. When removing the pole, the entire stroke takes up the segment from u = grip - 66 to u = grip + 23. So from the beginning to the exit of the tip, part of the arrow inside the body.
- **Onions** far away: 47–54 cm from line.
- **Brush and forearm.**  G2 slot: the arrow in the hand lies along the fingers with the point from the wrist. With the point down, the wrist is above the grip, so the hand goes in the same line - over the shoulder.

Drawings:
- bodyless scheme (git): ![draw-line](step0-line.png);
- axis on the silhouette of armor, side and front (Gothic mesh, outside git): `~/.codex/worktrees/claude-quiver-reload/clips/step0/axis-through-body.png`;
- shots of the sight pose from the game, front-right and rear, steps 0–2: there, `t*_hold_*.png`.

**Side surveillance, requires verification.** Once the axis comes sideways with u = 16, plumage of arrows in the quiver (up to u = 28) in sight position, according to the calculation, goes to the right side on the 10–12 cm. In the frames behind it is not visible: side in the shadow. In the reception of the suspension, this case was not measured: `qv_armor` counts only the pipe.

### Options

Without a change of place and concession of the quiver line from the body can not be removed.
- The arrow in the tube can deviate from the axis no more than at 3° (the mouth of 11,5 cm on 66 cm of movement).
- The slope of 1–3° along the line of its arrow in the fan removes only the jaw: −1,0 cm at 1,2°. Side remains: there you need 8–10 cm.
- Turning the line around the ring: body and head are clean (body ≥ 1 cm, head ≥ −1,5 cm) only when rotating **from 20°**. The top goes back and to the right: in the axes of the chest 0,26; −0,43; −0,86.
- Turning the chest around the spine does not help: the line goes through the side above the pelvis, and the pelvis holds the quiver.

What you can choose is all user decisions:

| Variant | What changes | Cost |
|---|---|---|
| **1. The quiver is deflected while it is pulled out of it.** Na Na Na K2-K4 the quiver turns around the ring astride back and forth on ~20–22°Then he comes back as a concession. So in fact, the quiver swings on the belt when an arrow is pulled from it | quiver concession: now to 12°, only on touch | quiver bottom goes forward and inward to the leg. This is checked by the same foot touches as in `quiver-mount` |
| **2. Another place or tilt of the quiver forever.** For example, the bottom without tilting back or out | quiver-place 2026-11-04 | the bends stood for the leg in running and walking: touching the thigh will return |
| **3. Not "strictly axis-wise.".** The arrow comes out like G2, without the 66 stroke see: the hand takes it at the mouth and immediately takes it aside | pilot-plan | the arrow passes through the quiver wall and side while the point is inside |
| **4. The body releases its sight during the course.** Bending and turning the chest to the quiver | "the top of the body holds the sight"position, the bow leaves the line to 0,3–0,5 s | the calculation of the chest rotation did not find the angle to 40°, at which the side is free; I need to bend to the side, I didn't count it |

I recommend **1**: it is the closest to life and does not touch the accepted place. Numbers for her - after consent: angle, time, touching the foot and floor.

## Step 1 - deviation of the quiver: stopped (2026-11-05)

Selected option 1: the quiver turns behind the arrow removed. The `57a55c5e` assembly (the body is considered to be at the points of armor with normal values) is driven by the [`lift.bench`](lift.bench) test bench: the tail in the sight on the 0–2 steps with the deviation turned off and on (`quiver lift off|on`) and three recharges on the 0 steps and 2. The root of content – with a quiver model. Footage of "was | became" lies outside git: `~/.codex/worktrees/claude-quiver-reload/clips/lift/`.

**Bottom line: Brief stop condition.** The angle rests on the 35° limit, and the quiver does not return. It's not about the line of withdrawal, it's about **penetration**.

| | step 0 | step 1 | step 2 |
|---|---|---|---|
| feathering in the body on armor, `lift off` (was), cm | 11,9 (up to 12,1) | 11,6 (up to 11,7) | 11,6 (up to 11,7) |
| quiver, `lift on`, ° | 35,0 (limit) | 35,0 | 35,0 |
| tailing in the body on 35°, cm | 0,9 (up to 1,0) | 0,6 (up to 0,7) | 0,7 |

- **What dots hold.** Right side of the armor above the pelvis, from 16 to 28 cm above the mouth: in this area there is plumage (28 cm above the mouth, the spread of tails - the radius of 5 cm). These are the same points as the step 0. To bring out the plumage, you need a turn more 35°: at the limit it is still in the case on 0,6–1,0 cm. Retention releases below 0,5 cm, so **peripheral 35°** is in the sight of the quiver, and this changes the accepted appearance of the quiver.
- **The exact line of the takeout** cleaner: while the point inside, the angle 26–35°. Arrow line in the body - 0–5,6 cm: the supply from 35° to the target of the removal goes in progress, and the target is not kept on a clean line. The largest change per 1/60 s — 6,6°. Leg and floors during turn: thigh 0 cm, floors up to 0,9 cm.
- **No return.** The pinpoint is out, and the quiver again goes to 35°, to the plumage. Through 0,25 with the same — 35°.
- **`quiver-quick` against `origin/main`** (`5a7df9ba`, the same Mac, the same content root):
  - (`*_aim`) in all five armors: 35°, was 0°;
  - **bow-running** (`*_bowrun`): 29–35°, was 0°. Deviation is included not only in the sight, but while the bow in the hands;
  - price `qv_cpu` p95 in sight **272–591 ppm 16–21** (budget - base plus 2 μs), in the run with a bow 165–253 µs;
  - in walking, walking and running without a bow separate scenes (`q_bdt_relaxed`, `q_mil_relaxed`, `q_pal_walk` and others: median angle +1…+5°, bottom to 14–20 cm). Apparently, it is a transfer of state after the scene with the bow: the return comes as if from the ground. The sniffle and the sniffle changed from run to run;
  - there are no rays around the world outside the sneaking (there was a 24 frame in `q_mil_run` on the `main`).

What I didn’t do: keys, clips, documents. The railings are below.

 `rails.py` railing on this run as it is (clips - draft of 0 pitch, didn't fix anything). Worst take, see; "grip/arrow/quiver −1" - frame numbers 60 k/s from the start of recharging. The end of tension (`bd_*`) script in this run was not found.

| double (recharge) | head_hand | head_fore | head_arrow | trunk_hand | trunk_fore | trunk_arrow | off_axis | jump_K0 | jump_K2K3 | jump_K7 | jump_aim | quiver_step_max | quiver_flaps_max | quiver_leg_max | grip/arrow/quiver −1, frame |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| slow_A (3) | -6,6 | -6,6 | 9,1 | -3,1 | -6,8 | -8,9 | 5,6 | 6,6 | 5,8 | 0,2 | 1,4 | 5,2 | 0,9 | 0,0 | 27/30/30 |
| slow_B (3) | -6,6 | -6,6 | 9,2 | -3,1 | -7,7 | -8,7 | 3,6 | 6,5 | 6,5 | 0,1 | 1,3 | 6,6 | 0,9 | 0,0 | 27/30/30 |
| fast_A (3) | 5,4 | 5,4 | 23,8 | 0,8 | -3,5 | -8,2 | 3,3 | 21,4 | 10,1 | 0,4 | 7,4 | 3,1 | 0,9 | 0,0 | 12/14/14; 13/14/14 |
| fast_B (3) | 5,3 | 5,3 | 23,4 | 0,9 | -4,1 | -7,6 | 3,3 | 21,5 | 10,1 | 0,3 | 7,3 | 4,9 | 0,9 | 0,0 | 12/14/14; 13/14/14 |

Options (user decides):
1. **Reject only for the time of removal, leave the plumage in the sight in the side.** The quiver is at rest as accepted, and the 12 cm plumage is hidden in the side, in the shadow.  26–31° deviation only during the arrow, then return. You need to remove the start on the plumage and limit the deviation by recharging.
2. **Take a constant turn in the sight and raise the limit** above 35° to make the plumage complete. The view of the quiver in the sight changes: the bottom goes forward and inward, on the frames behind it is visible immediately.
3. **Arrows lower in quiver** (less than 28 cm above the mouth) is arrow layout, that is, a quiver model. I don't touch her in brief.

In any case: counting deviation in sight (combating the angle with a full score on ~360 points of armor each frame) should be made cheap, and in running with a bow - turn off.

### Step 1b - deviation while the bow is in (sight user decision 2026-11-05)

The plan: the archer raises the bow and unfolds the chest, the right side goes back and squeezes out the plumage, the quiver reclines on the ring. Onion down - quiver returns. The removal begins with a cast-off quiver.

**How it works** (`Quiver::step`, `MdlVisual::updateQuiver`):
- **When.** In sight only: bow raised (`S_BOWAIM`, `S_BOWSHOOT`, `T_BOWRELOAD`,  `T_BOWWALK_2_BOWAIM`, `T_BOWRUN_2_BOWAIM`, `T_BOWAIM_2_BOWSHOOT`) transitions and the hero does not walk with a bow (`Npc::aimWalk`). The gaps between animations up to 0,15 with hold the past goal. Stand switch — `quiver lift off`.
- **How many.** The smallest turn, in which the plumage (27 cm above the mouth, the spread of tails - the radius of 5 cm) is not deeper than 0,75 cm in the body at the points of armor. Seek to divide in half within 45° in the direction:
  - at the entrance to the sight - a ring of eight directions;
  - next – the past direction and one neighbor in turn ±11°; the neighbor is only taken if the lower 2°.
- **When the count is.** Not every frame. Each frame is one score on the current target and one on 3° below:
  - target deeper than 1,25 cm - count in the window ± 4° from the previous;
  -  3° below pure 0,4 in a row - count down.

  The calculation takes only the points of armor at the plane in which all the axes of this direction lie.
- **It's going.** The target is a critically attenuated filter, 90 % per 0,1 c, no faster than 6° per 1/60 c. Onions lowered - same filter as from the ground: 90 % per 0,25 c, no flight. Through 0,5 with or closer to 1° to the goal of ceding quivers again in the usual concession, with no speed or residue.
- **Extraction.** At the start of the removal, the arrow line is searched: 95 cm, clean of the body and head on 1 cm. Search comes from the sight and two neighbors. If the clip takes your head or shoulder away and the line gets deeper, it is searched again. The quiver enters the line for the first 9 cm of movement, holds it while the point is inside, then the 0,1 filter returns to the angle of the sight.
- **Body measure.** `trunkGap` takes the three nearest points of armor and counts the outermost of their depths. Outside the plane of the point, the gap is not less than the distance to it minus 2,5 cm. The previous measurement on one point gave false jumps 0 → 7 cm when the axis shifts to 0,2°: the plane of the far point at a sliding angle.

**Test setup** [`lift.bench`](lift.bench)  Mac, light skin, root of content with quiver model;  60 analysis to/from game time.

| | step 0 | step 1 | step 2 |
|---|---|---|---|
| feather in the body, bow raised and held, `lift off` (was), cm | 12,0 | 11,4 | 11,6 |
| same by deviation (steel), see | 0,0 (up to 5,0 in one frame) | 0,3 (up to 0,4) | 0,4 (up to 0,6) |
| sighting, ° | 30 (recharged 35) | 24–27 | 24–25 (recharged 35) |
| feather in sight, all sight with reloads, p95, cm | 1,0–1,2 (`slow_*`) | 1,2 (`up_t1`) | 1,0–1,2 (`fast_*`) |
| the largest change in 1/60 s, ° | 4,7 | 4,7 | 4,7 |
| return after lowering the bow: part of the path through 0,25 s, flight | 89–92 %, 0 | 92 %, 0 | 92 %, 0 |
| take-out, ° | 19,7–32,3 | 33,8–35,5 (`up_t1`, slow-down) | 23,2–32,5 |
| removal: arrow line in the body and head, see | 0,7–4,1 | up to 7,7 (`up_t1`) | 0–3,0 |
| removal: thigh/floor, see | 0 / 0–0,9 | 0 / 0,9 | 0 / 0,9 |
| after the point is exited through 0,25 s,° (angle of sight) | 35,1 (35,2) | 27,4 (27,4) | 35,1 (35,2) |
| `qv_cpu` in sight and reload, p95 / maximum, μx | 40–46 / 119 | 39–50 / 135 | 36–44 / 118 |

Footage of "was | became," steps 0 and 2, back and front-right, and (clip bow raised, shot, reload, bow lowered; side-camera; in real time and twice as slow, 1280×720, 60 k /) s lie in the `~/.codex/worktrees/claude-quiver-reload/clips/lift/v2/`.

**`quiver-quick` against `origin/main`** (`5a7df9ba`, build in `/tmp/qr/mainwt`, same Mac and root content):

| | sight | bow-step | walking, walking, running | sneak-up |
|---|---|---|---|---|
| corner, median, ° | 0 → 30 / 45 / 27 / 27 / 40 (skin / `BDT_H` / `MIL_M` / `PAL_H` / `KDF_H`) | 0 → 0 | like `main` | like `main` |
| bottom, the biggest difference, cm | — | 0,9–1,3: first shots, back from sight |  `quiver lift off` vs `lift on` ≤ 0,14 (one scene 0,49) | it changes from run to run and without editing |
| world-wide | 0 | 0 | 0 | like `main` |
| `qv_cpu` p95 / largest, mx | 47–84 / 108–171 (`main` 16–21) | 16–22 (`main` 15–21) | within ±3 of `main` | spread-wise |

Against the `main` itself, walking and gait diverge in separate scenes (`q_bdt_relaxed`, `q_mil_relaxed`, `q_pal_walk`, bottom to 14–20 cm). This is not a state transfer: with `quiver lift off` they are the same to the hundredths. Branch base (`349fde92`) is diverging from new `main`, and this is not a deviation.

**The restrictions are not met:**
- **`ITAR_BDT_H`: 45° lack.** plumage in the body without deviation 10,9 cm;  3,2 cm median (remains at the limit), p95 7,2. This is a stop-of-briff condition – numbers for the user. The rest of the armor is coming out 27–40°.
- **Price in sight `BDT_H`** p95 84 MT on budget 70. At the limit, every frame is counted, and he finds nothing. The remaining armor is p95 47–67, the largest 108–171 (≤ 200).
- **Short bursts of plumage** — 100–200 ms:
  - sight input: up to 10,9 cm in the first frame, ≤ 1,5 cm via 100–250 ms (350–450 ms in the clip);
  - reloader goes to the quiver (p 0,28–0,39);
  - posture-swing.

  All this time, the quiver catches up with the chest at the 6° limit for 1/60 s
- **Extracting off-deceleration** (`up_t*`, 30 k/s window:)arrow line in the body and head up to 7,7 cm. Removal lasts 2–6 frames, the quiver does not have time to the line per 6° per frame.  60 k/s (`slow_*`, `fast_*`) — 0–4,1 cm.
- `Quiver::liftRef` headline no longer supports. `liftRef[0].x`  `liftRef[1].x` keeps the timers of omission and return: the title in this process did not touch, rename at the next edit.

 `rails.py` railing on this run as it is (clips - draft, their editing - the next move):

| double (recharge) | head_hand | head_fore | head_arrow | trunk_hand | trunk_fore | trunk_arrow | off_axis | jump_K0 | jump_K2K3 | jump_K7 | jump_aim | quiver_step_max | quiver_flaps_max | quiver_leg_max |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| slow_A (3) | -6,6 | -6,6 | 9,2 | -3,1 | -7,6 | -8,7 | 3,8 | 7,1 | 4,6 | 0,1 | 1,3 | 6,1 | 0,0 | 0,0 |
| slow_B (3) | -6,6 | -6,6 | 9,2 | -3,1 | -7,8 | -8,9 | 3,8 | 7,1 | 4,5 | 0,1 | 1,3 | 6,1 | 0,0 | 0,0 |
| fast_A (3) | 5,2 | 5,2 | 17,8 | 6,5 | -4,5 | -7,6 | 3,3 | 21,5 | 10,4 | 0,4 | 7,4 | 6,1 | 0,0 | 0,0 |
| fast_B (3) | 5,2 | 5,2 | 19,5 | 6,0 | -4,0 | -7,7 | 3,3 | 21,6 | 10,5 | 0,3 | 7,5 | 6,1 | 0,0 | 0,0 |
| user_t0_game (1) | -6,4 | -6,4 | 9,2 | -3,9 | -5,8 | -7,5 | 2,6 | 5,4 | 2,8 | 0,1 | 0,3 | 5,7 | 0,9 | 0,0 |
| user_t0_side (1) | -6,4 | -6,4 | 3,3 | -3,1 | -3,1 | -8,2 | 2,6 | 5,4 | 2,1 | 0,2 | 0,3 | 2,0 | 1,0 | 2,1 |

## What has already been (done code, no clips)

Without its clips in the content, the game behaves as before: no substitution, recharging — G2.

- **Switch and switch.** Their records are called `T_BOWRELOADQ` in overlays `HUMANS`, `HUMANS_BOWT1`, `HUMANS_BOWT2`. If `JIVAT_QUIVERRELOAD` is not `0` and there is such a record, `Animation::setupIndex` puts it in the place of `T_BOWRELOAD` and tags it `ownReload`. Speed by agility (`setAnimSpeed`), solver, `animProgress` checks and events work without edits. With `=0` playing recharging G2.
- **`BowDraw` clip-on.**
  - `hold` holds the spine and ray hand.
  - The right hand from the collarbone and head go on the clip relative to the neck. The hand turns from `Aim` and loses to grip and takes again to the bow.
  - The start of the clip is brought to where the brush was after release; bait grip.
  - SK1 by K4 the hand leads to the quiver as it hangs: a live frame `Quiver::frameNow` quiver `Quiver::reloadFrame` (ring on 21 see, light skin). So take into account the concession, rotation and removal under armor.
  - With `StringFrom`, the brush is brought to the string, as it is now.
  - `grabHand`, `GrabAt` and `MinReach` for your video doesn't work.
- **One less quiver.** On the `MUNITION_PLACE` of his clip — `setQuiverTaken(1)`. When the arrow is decommissioned and when the arrow is removed from the hand — `0`.
- **Stand columns `rq_*`.** The mouth and axis of the quiver, head, shoulder, grip of the bow, bowstring, slot, tail and arrow point, forearm - in the axes of the chest. Gaps of the hand, forearm and arrow to the body (elliptic cylinder from the pelvis to the chest +15 cm, 15 × 11 cm) and to the quiver pipe. Depth of the point under the mouth and departure of the arrow from the axis.
- **Generator** [`reload_quiver.py`](../../../scripts/content/anim/reload_quiver.py)  [`reload-quiver.json`](../../../scripts/content/anim/reload-quiver.json) -set - draft. The keys of the hand in the chest axes, the path - segments of Hermit, the stroke of the removal - straight on the axis, IK for each frame, the slot of the arrow slides in the hand. The keys have not yet been recalculated for measurement: they are waiting for the choice of the line option.

## Not done (by 2026-11-05;  2 circle - higher)

After the decision on the line:
- key-table K0-K7 three-stage;
- the video and the test bench "was | became";
- staffing-rail 60 s/;
- reconciliation `manual-aim`;
- section "How it works now" in `docs/manual-aim.md`.

Spotted: the first `aimat ahead` run hovered through 25 s, after being shot to the ground (`arrow stuck world`), and the video ended. With the goal of -NPC, the run passed. On a pure `main`, no checks were made.
