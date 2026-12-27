# Kick on the hip: why the swing looks bad - analysis and options

Date: 2026-11-04. Branch `claude/quiver-mount`. Third circle in one place, so it's parsing, without edits mounting and swinging. The user saw four problems:
1. walking quiver;
2. the quiver twitches and twitches unnaturally;
3. quiver hull-to-body;
4. arch-heads cut through the walls.

**How do we get numbers.** Scripts are in [`research/`](research/) and considered offline based on the game:
- skeleton `HUMANS.MDH`;
- videos of `S_WALKL`, `S_RUNL`, `S_SNEAKL`, running, walking and sneaking with a bow, walking overlays;
- interfering with the naked body and armor, sword, arrow, model quiver.

The quiver is put in the same way as in the engine (`Quiver::fit`). Pendulum is the same step as `Quiver::step`: 1/120 steps with, 1/60 frame with, 1,8 Hz, 0,3 attenuation, limit 35°.

Scripts and results:
- [`analysis.py`](research/analysis.py) → [`numbers.json`](research/numbers.json);
- charting [`hand-path.png`](research/hand-path.png), [`walk-swing.png`](research/walk-swing.png), [`walk-twist.png`](research/walk-twist.png);
- squash [`sweep.py`](research/sweep.py) → [`sweep.json`](research/sweep.json);
- staff [`render_places.py`](research/render_places.py).

The axes "of the"body: beginning in the pelvis, x to the right, y up, z forward, as in the binding position. The quiver stands on a light leather armor, the mouth in (27,2; 4,5; −4,0), pipe outside 11,5 cm at the mouth and 9,5 cm at the bottom.

## Outcome

- **(1) Hand.** The quiver is standing right on the right hand path. The brush walks in 15,6–26,8 cm on the side of the pelvis, and the tube takes 21,5–33 cm. The 22,5° tilt backward puts the bottom of the tube on the path of the brush backwards. The sword on the left thigh hangs closer to the body (10,7–19,5 cm) and is thin, so the brush passes outside, in 7,1 cm.
- **(2) Snapshots.** The main reason is the same brush: it pushes the quiver twice in a double step. Push unfurl axis one frame to 19,6°, bottom jumps on ~23 cm. The second reason is the G2 pelvis itself: it pumps the quiver on 11° without any obstacles, which is twice the target.  25 k / s keys and frame rate have nothing to do with it.
- **(3) Slope.** The quiver is hard on the pelvis, and the pelvis G2 in walking spins against the shoulders on the shoulders ±15°. The bottom relative to the back of the body walks on 44° in a double step. On top, the 22,5° tilt itself is added back.
- **(4) Arrows.** They are walking with the body of a quiver, that is true. But the tip of `ITRW_ARROW` is a flat wide blade of 7,4 cm, and inside the pipe at the bottom of ~8,6 cm. The layout puts the arrows on a circle to 4,3 cm from the axis and still shifts each to 1,15 cm. The blade extends beyond the wall to ~4,8 cm.
- **Recommendation.**
  - Place: behind the back on about 60° from the right side, not on the 30°. This is the only place of the tested, where the brush passes by in all walks, and the bow and two-handed on the back do not interfere.
  - Movement: rigid, axis - between the pelvis and the body, with a small elastic response (about 3,5 Hz, up to 3°) and a soft concession to the hip to 2 cm. No push from the brush.
  - Arrows: in the quiver, draw a severed arrow without a tip and put it on the shaft.

## 1. The hand touches the quiver

**Right hand path** ([`hand-path.png`](research/hand-path.png), top and side, the hand bone in the axes of the pelvis):

| clip | side-brush x, cm | back and forth z, cm | height from the pelvis y, cm |
|---|---|---|---|
| `S_WALKL` (hero, walking) | 15,6…26,8 | −24,8…+28,8 | −6,1…+0,4 |
| `HUMANS_MILITIA-S_WALKL` | 11,8…31,1 | −46,1…+49,2 | −5,1…+12,2 |
| `HUMANS_RELAXED-S_WALKL` | 11,6…46,9 | −31,5…+50,4 | −4,0…+18,0 |
| `S_RUNL` | 9,6…28,9 | −3,4…+16,4 | +17,8…+33,1 |
| `S_SNEAKL` | 23,8…60,3 | +9,6…+76,5 | −11,7…+6,5 |

**The gap from the surface of the hand and forearm to the tube.** Minus is the brush inside. Current location, light skin, tough, worst shot of the clip:

| clip | brush | forearm | ventilator |
|---|---|---|---|
| `S_WALKL` | **−5,0** | **−4,9** | 8,3 |
| militia-walk | **−4,8** | **−4,4** | 8,8 |
| gait | **−4,0** | −2,7 | 16,3 |
| " snooze | −1,2 | 1,0 | 10,0 |
| relaxed walk | 3,9 | 3,9 | 10,7 |
| `S_RUNL` | 6,5 | 10,7 | **−5,1**: jog-brush plumage |
| `S_SNEAKL` | 26,7 | 10,9 | 27,2 |
| bowed (`S_BOWWALKL`, `S_BOWRUNL`, `S_BOWSNEAKL`) | ≥ 13,9 | ≥ 10,8 | ≥ 7,2 |

This converges with the game: in the hard run, the test bench to the swing `qv_arm` reached 4,6 cm in the 35 walking segments.

**The reference case is the `ZS_SWORD` sword on the left thigh.**
- The left hand passes from the sword no closer than 7,1 cm in walking, 4,8 cm in running and 12,4 cm in tired walking.
- The sword (`ITMW_025_1H_MIL_SWORD_BROAD_01`) in the axes of the body takes x −19,5…−10,7, y −66,6…+34,8, z −51,3…+10,1.
- So the blade is hanging at the very body, inside the brush track, and goes down and back to 51 cm behind the back. It is 3–4 cm wide and about a centimeter thick. The brush comes from outside him.
- The quiver is the opposite: thickness 11,5 cm and stands at 27 cm from the axis, exactly where the brush goes.
- The 22,5° tilt backward puts the bottom of the tube on the path of the brush backwards. Direct pipe in the same place (5° and 3° slopes) does not help: −4,4 cm in walking.

## 2. Kick-up twitches

**Acceleration of the key pelvis G2.**
- Clips go to 25 f/s, walking `S_WALKL` — 24 frame on double step, 0,96 s Root for cycle goes forward on 131,5 cm, step uneven: 4,8–7,8 cm per frame.
- The engine interpolates the keys linearly, so the speed changes in a jump on each key.
- Acceleration of the quivering resting point (30 cm) axis 60 k/s 7,75 m/s² medium-square 36,6 m/s². The spectrum shows peaks at 24,9 Hz (key frequency) and harmonics 1,05 and 2,1 Hz.
- Pendulum on 1,8 Hz these 25 Hz almost does not miss. With smooth cubic interpolation of keys, the swing is the same 11,1° against 10,9°, snatch at 95 percentage 3185 °/s² against 3577.

**Pendulum without obstacles and with right hand** ([`walk-swing.png`](research/walk-swing.png), walking `S_WALKL`, 4 cycle, 60 c/s):

| | quiescent | sweep | leap-over 60 s/ | angular jerk, 95 % / max, ° / s² |
|---|---|---|---|---|
| no-no-objection | 10,9° | 10,8° | 1,9° | 3577 / 5206 |
| brush | **58,2°** | 56,0° | **19,6°** (bottom ~23 cm) | **56 076** / 105 888 |

- **The main reason is the brush.** The brush goes into the tube twice in a double step: on the way back and back. The collision is removed by shifting the position without inertia: the axis is pushed out in one frame, then the spring returns it. The jump from this is 16 times more than without a brush. In the peak angle spectrum on 1,04, 2,08 and 3,12 Hz.
- **The second reason is the pelvis itself G2.** His pitching and turn in walking rock the spring on 11°, twice the target in 2–5° from a study of past move. The intrinsic frequency of 1,8 Hz is between the frequencies of double step (1,04 Hz) and step (2,08 Hz), so the response is close to resonance.
- **Not a reason:**
  - integration step: 1/120 steps with the same response;
  - frame rate: frame 60 k / s, keys 25 k / s extinguishes the spring;
  - fading: 0,3 extinguishes the oscillation per ~1 s, sways the external force.
- **In game** graph of the angle is not removed: the research test bench did not wait for the window on Ryzen (section "Staff"). The first run of the test bench with swinging was with an axis error, its numbers are not suitable.

## 3. Inclination relative to the body

[`walk-twist.png`](research/walk-twist.png). In `S_WALKL`, the chest (`BIP01 SPINE2`) is rotated against the pelvis from −15,0° to +15,1°. The quiver is hard on the pelvis, so the direction of its bottom relative to the back of the body walks from −55,6° to −11,9° (0° - directly back). This is 44° for a double step: the eye sees the quiver "walking" around the hip against the body.

To this is added a static slope: the bottom back to 22,5° and out to the bottom of the 7,5°. You can see him on the side of the frame `now`.

What to do with it:
- turn of the quiver around the vertical was taken in the middle between the pelvis and `BIP01 SPINE` or `SPINE1`, and leave the suspension point on the pelvis;
- lean back.

The first takes half of the turn against the body, that is, around 22° instead of the hull 44°. Price: the quiver turns more against the legs, and the gap to the hip should be measured again.

## 4. Arrows through walls

- **Are they with the body.** Yes. `Quiver::sync` puts the body and arrows in one matrix "Pass × place × swing", each arrow is still multiplied by its layout. So it's not the swing.
- **The tip.**  `ITRW_ARROW` Mesh with a length of 94 cm. Tips: flat blade length 16 cm, ±3,7 cm (width 7,4 cm). plumage to 4,6 cm from the axis, the pole about 0,65 cm.
- **The model tube inside.** About 5,1 cm from the axis at the mouth, 4,7 cm at the depth of 42–54 cm, 4,3 cm at the bottom.
- **Layout.**
  - The circle of radius `MouthRadius − Wall − Shaft` = 4,35 cm, the same throughout the depth.  12 arrows have the outermost arrows at 4,26 cm.
  - The arrow is centered in size, and they are shifted due to asymmetric plumage: the pole is shifted to 1,15 cm.
  - The tip stands on 66 cm under the mouth, at the bottom.
- **Outcome.** The edge of the arrow leaves the axis at ~9,1 cm with the wall at ~4,3 cm and goes out to ~4,8 cm. Even one arrow shifted more than 0,6 cm, cuts through the bottom.
- **Others.** The same problem with Skyrim: in some standard quiver meds, arrows break through the bottom, and the fashions rule this ([Nexus, fixture](https://www.nexusmods.com/skyrimspecialedition/mods/21792?tab=posts)). Arrows in Skyrim quiver - separate nodes `Arrow0`, `Arrow1` ... inside the quiver mesh ([forum Nexus](https://forums.nexusmods.com/topic/1351629-edited-quiverarrow-meshes-now-invisible-arrows-ingame/)).

## How is it

- **Where you were.**
  - On the Bayeux tapestry, most archers wear a waist quiver, usually on the right thigh ([Bow International](https://bow-international.com/?p=4827); [Wikipedia, Quiver](https://en.wikipedia.org/wiki/Quiver)).
  - The quiver belt is the most frequent type. It is worn with a tilt forward or backward, on the side of a strong arm, on the other side or on the lower back ([Wikipedia](https://en.wikipedia.org/wiki/Quiver)).
  - English archers wore arrow bag with leather strut ([Wikipedia](https://en.wikipedia.org/wiki/Quiver)).
- **How you walk.**
  - The quiver on the "hip constantly rolls and hits the leg". A wide upper support reduces swinging. Arrows pointing back, dangling less than forward ([Improve Your Archery](https://improveyourarchery.com/buying-an-archery-quiver/)).
  - The usual tool - side or foot strap. Another option is to wear a quiver behind your hip ([forum-view](https://forums.profounddecisions.co.uk/t/hip-quiver-vs-back-quiver-which-do-you-find-works-better/3516); weak source, opinions).
- **Swinging numbers of quiver on the thigh** (frequency, scope:)not found.
- **Video reenactors with time stamps:** no video, I haven't seen it.
- **A quiver behind the hip and on the lower back:**
  - Wikipedia names the lower back among the places to wear the waistline quiver;
  - in the KCD dispute, it was suggested that the quiver should be hung "down on the back, where the hands hardly walk" so that the hand did not pass through it ([forum KCD](https://forum.kingdomcomerpg.com/t/the-myth-of-arrow-quivers-on-the-back/16224?page=8); fan opinion, not Warhorse).

## How other projects solve this

- **Kingdom Come: Deliverance.** No official explanation of the location of the quiver has been found. On the fan forum, they discuss the quiver on the hip against the back, the passage of the hand through the quiver and the transfer to the lower back ([forum KCD](https://forum.kingdomcomerpg.com/t/the-myth-of-arrow-quivers-on-the-back/16224?page=8)). The argument of the note of the previous move "Warhorse chose the back because the hand does not pass through the quiver" rests on the same forum.
- **Skyrim.** Arrows are knots in the quiver mesh, the apparent number is limited. The famous trouble is arrows that break through the bottom (references to p. 4).
- **Secondary movement, Unreal AnimDynamics.**
  - There's a reset for teleports `ResetDynamics` ([documentation](https://docs.unrealengine.com/4.27/en-US/API/Runtime/AnimGraphRuntime/BoneControllers/FAnimNode_AnimDynamics/ResetDynamics/index.html)).
  - There are complaints of shivering simulated bone ([forum UE](https://forums.unrealengine.com/t/anim-dynamics-jitter-problem/2003715)) and jerking bones in a moving character, corrected in the 4.18 ([UE-48150](https://issues.unrealengine.com/issue/UE-48150)).
  - Steps increase stability of the processor price ([documentation](https://dev.epicgames.com/documentation/unreal-engine/physics-sub-stepping-in-unreal-engine)).
- **Secondary movement, Unity Dynamic Bone.** Update mode each frame added against shaking. The radius of the collider is scaled by the transform ([readme](https://g.freya.cat/unityprojects/plain/VRCSDK3AvatarsLegacy/Assets/Resources/DynamicBone/ReadMe.txt)).
- **Secondary movement, SpringFX for Blender.** A low-frequency filter ("Smooth") quenches quick tremors and leaves a slow swing. Advice to keep colliders thin ([documentation](https://superhivemarket.com/products/springfx/docs)).
- **Not found:**
  - testable description of the pelvic-thigh weight anchorage;
  - swinging your hand under an object on your hip in a game.

## Options and recommendation

### Place

Hard, light skin, worst shot. Walking - five clips (`S_WALKL`, militia, relaxed, tired, "arrogant"). Leg - right thighs and shin in all clips. Onions on the back - only clips without bow in hands. Availability - from right shoulder in shot position to mouth, arm length 63,7 cm.

| Place | mouth x / y / z, cm | brush-walking, worst | running: brush/fin | sneak-up | leg, worst | bow back-on | double-handed | shoulder |
|---|---|---|---|---|---|---|---|---|
| right side, tilts of 22,5° and 7,5° | 27,2 / 4,5 / −4,0 | **−5,0** | 6,5 / **−5,1** | 26,7 | −2,1 | 27,0 | 33,4 | 43,8 |
| right side straight, 5° and 3° | 28,7 / 4,5 / 0 | **−4,8** | 3,6 / **−4,5** | 22,2 | −4,6 | — | — | 44,2 |
| behind the back on 30°, 15° and 6° | 19,3 / 4,5 / −11,2 | **−4,6** | 10,2 / 3,1 | 37,0 | **−5,0** | — | — | 44,2 |
| behind the back on 60°, 12° and 8° | 9,7 / 4,5 / −16,7 | 3,5 | 18,3 / 13,4 | 48,1 | −4,8 | 8,4 | 29,6 | 46,9 |
| **behind the back on 60°, take out 20, 20° and 10°** | ≈10 / 4,5 / ≈−17 | **2,1** | — | — | −1,2 | 0,3 | — | ≈47 |
| lumbar diagonally, bottom left to bottom 55° | 6,0 / 7,5 / −22,0 | 10,3 | 24,8 / 11,8 | 55,8 | 6,1 | **−4,4** | **−3,1** | 47,1 |

- **"A little behind your back" (30°)** hand does not remove: the hand walks back to −25…−46 cm and passes there.
- **Lumbar** purest of all on the hand and legs, but rests on the bow and two-handed on the back.
- **Back on 60°** — the only place where the hand passes by in all walks, and the bow and two-handed do not interfere. Overwhelming 135 places around it see the place ([`sweep.json`](research/sweep.json)): the best "60°takeaway 20back 20°, outward 10°" gives a +2,1 cm brush, a bow on the back +0,3 cm, and the thigh in individual clips touches up to 1,2 cm. No hard seat passes all clips without touching the hip, so a soft concession is needed.
- **Recharging.** From the shoulder to the mouth of 46,9 cm with the hand 63,7 cm, the mouth gets. But the arm goes back and down behind the thigh, not down to the side. Recharge animations need a different trajectory.
- **Model belts** they are placed on the right side and are drawn to the body sideways. Behind their backs, their direction must be checked by the task of the model.

### Movement

1. **As it is now: 1,8 Hz pendulum, shift collisions.** Not suitable: 11° without obstacles, pushes to 19,6° per frame.
2. **Tough on the pelvis.** No jerks, but the bottom walks against the body on 44°, and the hip touches.
3. **I recommend: hard, with a turn from the body and a small elastic response.**
   - The axis takes a turn around the vertical in the middle between the pelvis and `SPINE1`.
   - Spring near 3,5 Hz with 0,5 attenuation and 3° limit: response to acceleration in 4 is less than on 1,8 Hz.
   - The thigh of the quiver is inferior to the turn to 2 cm, and this turn also goes through the spring, not by shifting per frame.
   - The brush in place of 60° does not touch the quiver, so there are no tremors.
   - The price of the step remains the same: on the swing test bench 9,7 μx median and 18,6 μx at 95 % of frames per quiver.

### Arrows

| Variant | What gives | Cost | Risk |
|---|---|---|---|
| ?. Arrow for quiver without tip: segment from the tail on 30 cm above the mouth and 10–15 cm inside; script `ITRW_ARROW` | no arrowheads, any number of arrows will fit | content script and one entry in `meshes.json`; the arrow in the hand and in flight does not change | your arrows: you need a segment for each type |
| b. The layout converges to the bottom: the tips at the axis, the arrows are tilted to the bottom 4° | blade 3,7 cm is placed in 4,3 cm at the bottom | layout code only | they are placed on top of each other (not visible); plumage |
| in. Put an arrow on the shaft, not on the dimensions | removes excess 1,15 cm from all arrows | line | — |
| s. The bottom of the model is wider | — | modelling | model is not the task |

I recommend "a" along with "a". If a new mesh is not needed, then "b" together with "c".

## Selection frames

Offline render in Blender ([`render_places.py`](research/render_places.py)):
- geometry of the game: `ARMOR_LEATHER_L` mesh in the `S_WALKL` position, without (a head the game has a separate mesh);
- quiver - model `ITRW_QUIVER`, motionless at rest;
- the materials are flat: these are frames of a place, not a kind of game;
- two frames of step at 60 k / s: the middle of the step when the hand is closest to the thigh (t = 0,567 s) and the brush is farthest back (t = 0,433 s);
- from the top, side view from the right, bottom from the back from the right.

The caption over each species is the brush gap to the pipe in this frame.

- [`frames/sheet_midstep.jpg`](research/frames/sheet_midstep.jpg) — midstep. Left to right: now, right side straight, 30°, 60°, 60° with setting, lower back.
- [`frames/sheet_handback.jpg`](research/frames/sheet_handback.jpg) — backbone.

**Footage from the game not taken off.** The [`quiver-places.bench`](../../../scripts/bench/quiver-places.bench) test bench is ready. It puts the quiver in each place with a `quiver place …` probe and holds it without swinging (`quiver still on`). It also removes the swing angle in walking and running with the current code.

Why not filmed:
- The first application has reached the end of RyzenBut I erased her conclusion by mistake when I switched to Mac.
- The second queued for a quiet application from another session, starting on the assessment to 2,3 h.
- Mac played in another session. My local launch managed to lift the second game on ~20 next to its game, and I stopped it.

The tester changes place only by command of the test bench: by default, fastening and swinging the former.

## Others from past moves

- **`JIVAT_QUIVER=0`.** The `quiver-mount` test bench on the hard version gave `qv_on = 0` in all 7584 rows (124 segment), there is no quiver fit in the magazine.
- **Verification of the firing line.** `manual-aim` without a quiver, and without it, the quiver was broken before the first shot.
