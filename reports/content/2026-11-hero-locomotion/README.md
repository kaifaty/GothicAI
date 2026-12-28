# His walking and running hero: a study

2026-11-09. Skeleton completed ([riga](../../engine/2026-11-modern-skeleton/README.md#audit-2026-11-09)), the next step according to the user's plan is walking and running instead of clips Gothic. Order: skeleton → walking and running → 1H fight → outfit.

## Summary

- **Running Gothic "'jumps',"walking "'semenite'".**
  - Running at 3,45 m/s: 158 steps per minute and pitch 1,31 m. Runners at the same speed 171 step and step 1,23 m.
  - Knee in mach bends to 129°, in runners to 109°.
  - The pelvis is almost not rotated (1,4°), the shoulders are rotated on the 28°. Hands hang in front of the chest and do not go back.
  - Walking on 1,43 m/s: 130 steps, step 0,66 m. The pelvis does not swing to the sides (0,2 cm), in people at this speed 4–5 cm.
- **The speed of the hero is set by the animation itself.** The engine moves the character on the path of the root of the clip. So the cycle is as long as the Gothic clip per second, otherwise the balance, navigation and combat change.
- **Stopping Gothic one on both legs.** Engine searches for transition by name, `T_RUNL_2_RUN`, without looking which leg is ahead. The video of the stop walking on the right foot in the base is, but never plays. Stop on the leg should be added to the engine, this is a small edit.
- **Source — Kimodo.** He was taught on a 700 studio mocap, walking and running - the main class. Speed is given by the dense path of the root. He does not make cycles: we cut the cycle from a flat segment and close the seam ourselves.
- **[Testing](#testing-kimodo) speedily Gothic** —  8 samples.
  - Human walking: 109–119 steps, step 0,72–0,79 m, pelvis and shoulders to meet.
  - Running at half of the samples as runners: 166–174 step, step 1,2 m.
  - The foot on the support stands: 0,1–0,2 cm per frame.
  - Trap: the direction of the body on the path of the root locks the pelvis. He is walking with the pelvis on his way 1°without him, on 6–14°.
- **Pilot recruitment.** By steps, everyone is taken by a video from the game:
  1. run-off;
  2. stand-up;
  3. start and stop running on the left and right leg;
  4. walk same-size;
  5. cornering.
- **Later, after the pilot:** turn on the run on 180°, the coincidence of phases when changing the step and running, sneaking around, walking with weapons.

## How people walk and run

Standard - measurements of living people with numbers. Gothic measured from base clips in the same way: root path, feet, pelvis and shoulders by bone (`gait.py`, below).

**Run, 3,45 m/s** (12,4 km/h, easy running):

| | folks | Gothic `S_RUNL` |
|---|---|---|
| step-by-step | 171 ± 11 (28 runners, 3,5 m/s) | 158 |
| step-length | 1,23 ± 0,08 m | 1,31 m |
| knee-bending, the largest | 109 ± 11° | 129° |
| forward-back-bending | 53° / −8° | — |
| rise and fall step-by-step | ~7 the most economical 6–8 cm | pelvis 8,8 cm |
| hull-tilt | in different ways, from 5° to 18° |  1,7° forward from the rack |
| pelvis | they're turning towards each other, and as they get faster, they're more and more in the antiphase |  1,4° pelvis, shoulders 28° |
| elbow | near 90° | compressed 55–73° |
| hands | they go back and forth from the shoulder, and they turn the body |  1–19 cm in front of the shoulder, does not go back |

Runners – open set of Fukuchi and co-authors (2017, CC BY). Body lift - elite runners 7,2 cm at 3,5 m / s, and from the speed it almost does not change.

**Walking, 1,43 m/s** (5,1 km/h, normal step):

| | folks | Gothic `S_WALKL` |
|---|---|---|
| step-by-step | ~110–115: step 0,75 m in humans with a height of 180 cm | 130 |
| step-length | ~0,75 m | 0,66 m |
| pelvis | 3,5–4,8 cm (rising at speed) | 5,3 cm |
| side-pole | 4–5 cm (on fast walking 3,9, on slow walking 7,0) | 0,2 cm |
| pelvicity | 5–10° | 14° |
| breast-flush pelvis-to-pelvis | mid-chest 14,6°, shoulders almost zero | shoulders 20° |
| knee | 15–20° on the support, near 60° in mach | 8–69° |

Vertebral rotations – 201 people on the track at 5 km/h (Huthwelker et al., 2023). Pelvic displacements - 10 people at 0,7–1,6 m/s (Orendurff et al., 2004). Step and walking pace are taken from the ratio of "speed = step × pace" at the usual adult step. The source did not give exact numbers for 1,43 m / s, so we will check by [break Kimodo](#testing-kimodo): his walking grew from a mocap.

**Start and stop.** The person accelerates from place to easy running for a 2–3 step, about 0,8 with a s. Stops behind the 2 step, around 0,6–0,8 with and 1–1,5 m path. U Gothic:
-  `T_RUN_2_RUNL` — 0,44 with and 1,13 m;
-  `T_RUNL_2_RUN` — 0,24 with and 11 track. With 3,45 m/s, this braking is around 1,5 g: a person can not do this, but the control is instantaneous.

## How other projects handle this

- **A set of modern walking.** It's in there:
  - pause-stand;
  - cycles of step, easy running and running, and for combat - in 8 directions;
  - starts in 4–8 directions, stops on the left and right leg;
  - sprinting 180°;
  - corners on the spot on 90° and 180°;
  - transitions between speeds, inclinations in turns, slopes and stairs.

  For example, a commercial mocap kit for motion matching — 139 files: step, easy running, running, sneaking with starts, stops, turns and strips every time 45°.
- **Receptions.**
  - *Distance fitting* (distance matching, Lyra): the start and stop are played on the path traveled, not on time, so the foot does not go.
  - *Step fitting* (stride warping): the step is stretched at the speed of the capsule. Industry limit - 15–20% changes pace or step, then the posture spreads.
  - *Direction adjustment* (orientation warping) — leg-length forward.
  - *Motion matching* — For Honor, Unreal Game Animation Sample (500+ animations) every few frames the best piece of mocapa is searched for under the desired trajectory. Ubisoft I took out almost all the manual crossings for him, but the mockup was taken off every week to close the holes.
  - *Inertial mixing* (Gears of War) instead of smooth transition.
- **Pitfalls.**
  - *Realism vs. response.* Players called "viscosity" Geralt in Witcher 3: long acceleration from the spot and wide reversals.  1.07 patch adds choice "of 'alternative response'". Hence the rule: start and stop short, turn does not wait for animation.
  - *Stop coming*, when the speed of the character and the speed of the clip (diverge slope, acceleration, fitting above 15–20%).
  - *Wrong leg*: one stop at any phase of the cycle gives a step or a foot jump.
  - *Cycle seam*: once in a cycle, the eye sees it quickly.
  - *Change of step and running without coincidence of phases*: "slicing-legs".

## What our engine and tools can do

Coded `Jivat/common`.

- **Speed from the clip.** The path by the cycle – shifting the root from the first frame to the last (`Animation::AnimData::setupMoveTr`). Our cycle is obliged to give the same 3,45 m / s running, 1,43 m / s walking and 0,79 m / s sneaking, with a tolerance ±2%.
- **Transitions - by name.** `Pose::startAnim` it looks for `T_<было>_2_<стало>`, then `T_STAND_2_…`, and `T_…_2_STAND`.
  - The engine's cycle phase is not watching. So, always stop running `T_RUNL_2_RUN`.
  - `T_RUNR_2_RUN` in the model script - only mixing 0,2 s, without a clip.
  -  `T_WALKR_2_WALK` clip is in the database, but the engine does not choose it.

  Edit: If the cycle phase is in the second half, take the right leg option (`…R_2_…`) when it is available. For old clips, behavior doesn't change.
- **Cycle seam.** The Gothic loop repeats the first frame at the end, with a difference of 4–6 cm. The engine's in position N the path of the root is the path of the N−1 interval (`Pose::updateFrame` and `Sequence::translateXZ`). So one frame per cycle of posture is standing and the body is moving. Check the pilot's booth. If confirmed, edit in one line, common to all loops.
- **What's already there and helping:**
  - inertial mixing of `AnimBlend` at all transitions;
  - cornering downhill `Lean`;
  - foot-foot `FootIk`;
  - in the render skeleton, the knees bend like Gothic, and the standing foot holds the ball of the foot in place Gothic.
- **What's not:**
  - step-fitting;
  - phase coincidences when changing step and running;
  - jogging;
  - foot-holding.

  Turning the mouse on the run twists the body, and the legs go straight. It's an engine, not an animation: it stays on after the pilot.
- ** `HUMANS` layer common to all people.** Theirs `S_RUNL` and `S_WALKL` receive NPC body-on Gothic.  NPC (`HUMANS_RELAXED`, `MILITIA`, `ARROGANCE`, `TIRED` and others) block walking with their clips, they will not be affected by this.  1H rolls already live like this: one entry on all, through `BIP01`.
- **Back up** in Gothic running mode, jumps off (`T_JUMPB`). Walking backwards is the same walking lost backwards (`S_WALKBL`). Walking Back - Candidate After Pilot.
- **Kimodo.**
  - Scientist on 700 Studio Mocap Watch BONES. Walking, running and mannerisms ("tired," "evil," "drunk") are his classes.
  - Up to 10 s on request.
  - The keys of each species are smaller 20. The dense root path is an exception: it sets the exact speed on the frames.
  - Post-processing cleans the sliding stops.
  - No loop mode.
  - Our assembly line is ready: `kimodo_moves.py` (Dense `root2d` path, full posture), `retarget_soma.py` with IK stop on `BIP01`, `finish.py`, `fix_layer.py`, `content_pack.py`.
- **Spare sources.**
  - Mokap CMU – free for any use, but old and noisy.
  - Quaternius UAL — CC0, play-cycle.
  - Mixamo — allowed in the game, but not in the public repository.
  - Unreal Game Animation Sample — inside Unreal.
  - LAFAN1 — not for-profit, not for-profit.

## Testing Kimodo

2026-11-09,  8 samples on the move, speeds Gothic, dense root path in a straight line. Moves:
- 6 flat-run;
- 6 flat-walk;
- start with acceleration over 0,6 from the rack `S_RUN`;
- stop with braking for 0,6 from the rack to the rack.

Measurements - in SOMA by the support labels of the model itself, steps - by the period of movement of the foot, the 1–5,8 window with.

**The first run held the direction of the hull** (`global_root_heading` on each frame, as `kimodo_moves.py` does by default). The pelvis in walking almost did not turn: 1,0–1,4° in all eight samples. The direction holds the pelvis, not the path. **No direction for walking or running** (`"heading": false`), second run without him:

| | run 3,45 m/s | walk 1,43 m/s | standard |
|---|---|---|---|
| step-by-step | 148–207, in the 5 corridor from 8 (166–174) | 98–119, in the 5 corridor from 8 (109–119) |  160–175 running, walking 105–120 |
| step-length | 1,19–1,25 m | 0,72–0,79 m | 1,23 m ~0,75 m |
| knee-knee | 92–103° | 71–80° | 109 ± 11° / ~60–65° |
| pelvicity | 10–23° | 6–14° | walk 5–10° |
| squid | 31–40° | 10–15°, pelvis-to-pelvis | — |
| foot-hold | 0,12–0,20 spot-on | 0,06–0,11 spot-on | to 1 incm per frame |

- **Walking is what you need.** The pace and step of the human, the pelvis and shoulders are turning towards each other, the foot is standing. The pelvis swings to the sides on 6–9 cm vs 0,2 cm y Gothic. This is a measure on the pelvic joint, check by eye if there is a lot of.
- **Running - with selection.** Half of the samples have pace and step like runners. The rest run in a long, long, and sliding way. Running is less smooth than walking: the step from the step is repeated worse, so for the cycle we take the smoothest double step.
- **Body tilt.** Relative to the run-station Gothic forward-leaning 1,7°, Kimodo from −1,5° up to +3,9°. Living runners have their body leaning forward. We look at the roller, if necessary - editing layers.
- **Start** the following path is followed: 90% speed per 0,50–0,70 s
- **Stopping** passes through the specified 1,04 m. In the last 0,1, you step over from your foot to stand up Gothic. Therefore, it is better to stop in your rack, and do the rack until the stops.
- **On `BIP01`.** Walking after transfer holds the foot (0,1 cm per frame). At the run, the measure of transfer makes noise: on 25 frames per second, fast frames near the ground fall into the "support". Check the test bench where the rig still holds the ball of the foot.
- **Cost.** 6  8 moves – about 10 minutes on dev-ubuntu along with loading the text encoder.

Video of "Gothic | Kimodo" on our body, side view, clip on the spot:
-  Gothic running, three cycles, and three double steps of the running sample № 2;
-  Gothic walking and walking pattern № 1.

Video offline, from Blender, without fine-tuning: the seam of the cycle is not closed, the transition is not made.

On the personnel list:
- **Walking** natural: step from the heel, hands go from the shoulder, body is flat.
- **Run sample № 2** — light-bouncing jogging without tilting forward. At half frames, the head is tilted back and the chest is bulging.

  Whose model is it, or our neck-head transfer, is the pilot's first question. If we move it, we'll rule it. If the model is another sample or editing layer.

## Goal

"The acceptable modern level of" the hero's walking is:
- **Cycles like a living person** speedily Gothic. Tempo and step - in the corridor of the standard:
  -  160–175 steps run, step 1,18–1,29 m;
  - walk 105–120 stepping-step.

  The pelvis and shoulders are turning towards each other, the hands are walking from the shoulder, while walking the pelvis swings to the sides. No seam visible.
- **Stop right there.** Sliding on the support to 1 cm per frame in the test environment, as in the current run through the rig (0,6 cm).
- **Start and stop on the leg, short.** The response is not worse than Gothic in sensation:
  - kick-off 0,5 s;
  - stop to 0,4 with and up to 0,5 m.

  This is a compromise: a person stops longer, but the extra half a meter is dangerous at the cliff. Decides the eye of the user on the roller.
- **Stand in place alive:** breathing, weight transfer, 4–6 cycle with.
- **Turns on the spot in step,** not slipping.

## Approach

1. **Generation.** Kimodo, 8 sample:
   - dense root path at Gothic speed, without body direction;
   - for cycles - 6 from the steady course;
   - for start and stop - a stand in a full posture at the end, a path with acceleration or braking. Standing your (ground 4), so it is better to make it before the stops.
2. **Selection** — by measuring `gait.py` (tempo, step, pelvis, shoulders, arms, knee) and slipping feet, then on a sheet of frames to the eye.
3. **Cycle.**
   - In a flat segment, two frames of one phase are taken: the same leg at the time of production.
   - The course between them is placed in the clip so that the last frame repeats the first with a shift to the path, by agreement of the engine.
   - The seam is delivered at bone speeds on a 2–3 frame.
   - The path per cycle is adjusted to speed Gothic. Shifting a step larger than 5% is a reason to take a different pattern rather than stretching.
4. **Transitions.** The start ends in the phase from which the cycle begins. Stops on the left and right leg begin with the cycle phase where this leg is placed.
5. **Transfer and refinement** — skill [`own-animations`](../../../.agents/skills/own-animations/SKILL.md):
   -  Kimodo course frame;
   - defects - a list of confirmations;
   - layered `fix_layer.py`.
6. **Engine** — pilot-step:
   - phase-stop;
   - sleeve if the test bench confirms.
7. **Installation** content as a replacement for `HUMANS` layer entries with the same names (`content_pack.py`).

## Acceptance

- **The game is called "Gothic | "** on the naked body of the hero: side, back in three quarters, large feet. Running in a straight line, start, stop on both legs, turn, change of step and run. Takes the user's eye.
- **Number limiters** — clipboard:
  - speed ±2% to Gothic;
  - pace and step in the corridor of the standard;
  - foot-slip;
  - jumping of the posture on the seam and transitions (`anim pop` in the report of the test bench).
- **NPC body-on Gothic.** A couple of shots: a running city man before and after, so that new clips do not break someone else's bodies.

## Pilot order

| step | what | ready when |
|---|---|---|
| 1 | run-off `S_RUNL`; sleeve | roller accepted, numbers in the hallway — **accepted 2026-11-09 (S4)** |
| 2 |  `S_RUN` stand: there are stops in it | roller accepted — **adopted 2026-11-10 (A2 with low breathing)** |
| 3 | start of `T_RUN_2_RUNL`, stop `T_RUNL_2_RUN` and `T_RUNR_2_RUN`; phase-stop | video accepted - clips and engine ready 2026-11-10; **roller-sided reject all running**, cm. [running-posture](#rejection-rejection-and-rejection); ** V2 posture selected and standing in play 2026-11-10** with start (option A, without sluggish start) and stops; acceleration slope in the engine accepted |
| 4 |  `S_WALKL` Walking with its Start and Stops | video accepted - three candidates loop shot 2026-11-10, the video from the user |
| 5 | cornering in place of `T_RUNTURNL` and `T_RUNTURNR` | roller accepted |

After the pilot: turning to 180°, matching phases of step and run, fixing the feet in the turn, sneaking, walking back, walking with weapons - along with the fight 1H.

## User decisions

- 2026-11-09: "Yes, walking and running" - after the study; "Yes, the running" cycle – start the pilot with a running cycle.
- 2026-11-09: loop A rejected by the video from the "game: runs like a girl. It doesn't look very funny".
- 2026-11-09: "S4 + all edits" - the loop "soldiers" No 4 and the layer of stylization: wrists, pelvis, heel cover.
- 2026-11-09:  S4 is "already good", but the neck "like pecking" – straighten the head.
- 2026-11-09: head "slightly tilted forward ... whether stooped or hunched" - straighten the head relative to the spine.
- 2026-11-09: "I take S4" - from the video from the straight back game. Pilot's 1 step closed.
- 2026-11-10: "Yes, the stand is" the pilot's 2 step; of the four candidates, "A, pose. Gothic".
- 2026-11-10: "Yes, A2"– movement of the sample in the exact position of the rack Gothic; breathing is "weaker" (B1: shoulders 0,7 cm). Pilot's 2 step closed.
- 2026-11-10: "Yes, step 3" - start and stop running on the leg.
- 2026-11-10: on the roller of the start and stops, the run is rejected "completely: too high, and immediately bends the hands. The body position is strange". The benchmark is how Altair and the heroes of other RPG"run: tilt the body first forward, acceleration, inertia, so that it all feels like it.". And the frame: not to improve what is, but "to start doing well right away".
- 2026-11-10: "V2" — three-sample posture from a game "now | V1 | V2 | V3": pelvis below at 6 cm, tilt 12,5°.
- 2026-11-10: "Yes, do" - tilt from acceleration layer in the engine.
- 2026-11-10: "Leave" - tilt from acceleration and start without a jerk on the roller "was | became" from the game.
- 2026-11-10: "First run" - to walk to bring what is left on the run: a sluggish start, leg work, the length of the stop.
- 2026-11-10: "A" - start without a sluggish start, 11 frames (0,37 s), on the video "now | A | B".
- 2026-11-10: "Yes, walking" - step 4 pilot.
- 2026-11-10: the walking candidate: The "skeletons are a problem... the knees are now twitching when walking."; the question is whose skeleton we use.
- 2026-11-10: "Yes, Chini" – the leg solver of the skeleton of the new body before choosing to walk.
- 2026-11-12: "Posture running + shoulders" - loop on the keys `ac` and shoulders of the body from rest; "Yes, starts and"stops, then "Bet" — [start and stop under a new loop](#start-and-stop-under-the-new-loop).

## Pilot, step 1: running cycle

**The head is tilted back, not the model.** The look was measured as the rise of the axis of the face above the horizon, relative to the stand:
-  SOMA run Kimodo looks at 12° above the rack;
- on `BIP01`, too, on 12°;
- in our rig, in our rig 12,5°.

Almost all samples look upwards at 10–15°: running and walking, with and without body direction.  Gothic doesn’t see it on its body, it doesn’t have a head.

**The text of the request helped.**  8 runners on three requests:

| request | stand-up | step-by-step |
|---|---|---|
| «…looking straight ahead» | +4…+15° | 165–186 |
| «…torso leaning slightly forward» | −7…+12° | 158–180 |
| "…looking at the ground a few meters ahead" | −65…−1°, most of them are downward | 168–210 |

The best number is the third query sample No 2:
- 171 step, step 1,21 m;
- knee 112°;
- elbow around 90°, arm goes behind body;
- looking at 10° below the rack - runner looking at the road.

**loops.** `loop_cycle.py` I put three loops together:
- **And** — "roadway" № 2;
- **B** — "front-end" № 0;
- **V** — "roadway" № 7.

Seam before assembly - 11–18° at the most downed node. After assembly, there is no seam: the last frame is the first, shifted to the path. Time's moved 0–1,5%. Speed is exactly 3,45 m/s.

| loop | staff | step-by-step | step | knee | pelvis | pelvis/shoulders | shoulder-hand | elbow |
|---|---|---|---|---|---|---|---|---|
| Gothic | 19  25 k/s | 158 | 1,31 m | 129° | 7,8 cm | 1° / 14° | 1…19 cm | 107–125° |
| And | 22  29,8 k/s | 162 | 1,27 m | 104° | 8,0 cm | 8° / 27°, forward | −9…28 cm | 69–92° |
| B | 22  29,6 k/s | 161 | 1,28 m | 95° | 10,3 cm | 5° / 28° | 11…22 cm | 115–127° |
| V | 21  30,1 k/s | 172 | 1,21 m | 86° | 10,0 cm | 13° / 36° | 1…14 cm | 119–135° |

On the side and back of our body:
- **And** — running: long step, hands go from the shoulder, body slightly forward;
- **B and C** — jock chest.

Choice A. And we're shooting it.

**The loop in the engine.** The snooze position was rotated by the engine N personnel, and the way is by N−1 (`Pose::updateFrame` and `Sequence::translateXZ`).  Gothic loops end with a repeat of the first frame: the streifs are accurate, the run - with a difference of 6–13 cm. So one frame per cycle of posture stood, and the body went on.

Now `AnimData::loopFrames` giveaway N−1 for hinges with more displacement 1 per cycle. The position and events on it are twisted by `Pose::updateFrame` and `Sequence::extractFrames`. The loops on the spot don't change.

Census of loops `HUMANS`:
-  156 loop, from which the body moves 42;
- the last frame repeats the first 70 loops (stricter than half-frame), of which 18 is among the moving.

Emulation of the engine (`loopwrap.py` on storage): sliding the standing foot for 10 ms to edit → after.

| clip | median | largest |
|---|---|---|
| run Gothic | 1,03 → 0,65 cm | unchanged, 6,3 cm |
| walk Gothic | 0,22 → 0,11 cm | unchanged, 4,9 cm |
| loop A | 0,41 → 0,22 cm | 5,1 → 2,8 cm |

**In game** ( [`hero-run-loop.bench`](../../../scripts/bench/hero-run-loop.bench), Mac, one build with hinge editing, content "before" `hero-body-rig-3` and "after" `hero-run-1`):

| double | speed, cm/s: Gothic → A | jumping posture on the transitions, max: Gothic → A |
|---|---|---|
| sideways | 295 → 295 | 18,7 → 10,8 cm |
| rearward | 277 → 274 | 33,6 → 14,0 cm |
| three-quarter | 320 → 322 | 18,7 → 10,8 cm |
| legs, slow down ×3 | 296 → 301 | 6,1 → 4,1 cm |

- **The speed's still up.** The average takes include start and stop, so it is lower 345.
- **Positions jumps - on the transitions.** Start and stop from Gothic: their clips are cut from the same recording as the Gothic run and dock with our loop worse. Worst jump – transition to a stop, 34 cm in Gothic vs 14 we have. It's a step 3.
- `defects.py` loop clean: no bone rotates more than 60° per frame, nothing goes under the floor, foot travels more than 8 cm per frame.

The video of "Gothic | A" and takes are in storage, in the `anim/2026-11-09-locomotion-probe`.

### Why A Reads Like a Women's Running

User rejects A: "'runs like a girl'". The benchmark is both Gothic itself: male `HUMANS-S_RUNL` and female `HUMANS_BABE-S_RUNL`.  `BIP01` measures per cycle (`cues.py`, `gait.py` per storage):

| | Gothic, male | Gothic, female | And |
|---|---|---|---|
| pelvis up and down (hip line inclination), swing | 4,8° | 11,3° | **17,9°** |
| foot-foot | 16 cm | 4 cm | 11 cm |
| pelvicity | 1° | 29° | 11° |
| wrist-flex | up to 3° | up to 8° | **up to 70°** |
| elbow-out (+) | −10 cm | −8 cm | **0 cm** |
| pelvis | 25 cm | 23 cm | **15 cm** |
| knee-in-flop/foot lift | 129° / 62 cm | 127° / 62 cm | 104° / 31 cm |

- **Hands are important.** The hands hang low, on the elbow line, the right wrist bent on 60–70° all cycle: hands dangle to the sides.  Gothic has straight fists, in front of the body.
- **taze** it swings up and down more than in women's running Gothic. This is the main sign of female gait in studies (Mather and Murdoch 1994: hip swing versus shoulder swing; Johnson and Tassinary 2005). In runners, the thigh is brought more to 2–6° (Xie review, etc. 2022).
- **Whose is it.** The wrist and pelvis are at the very Kimodo: SOMA sample number 2 wrist 37–67°pelvis 16,4°. Of the 40 run samples, he is the worst in both.
- **A narrow step is not a flaw.** Runners put their feet almost on one line, so it is cheaper (Arellano and scoring Kram 2011). The broad step of Gothic - styling.
- **Power.** Everyone 40 specimen Kimodo low heel cover: knee 81–104°, stop on 22–31 cm. Gothic lifts the heel to the buttocks: 129°, 62 cm. So Kimodo at this speed is a jogging light, and Gothic is a power jogging.

###  2 Circle: "Soldier" and Styling

**New samples.**  56 samples on seven 8 queries "for each: strong"man,"soldier,"athlete, muscular"man, "powerful, ""warrior, knees high, heels covered". Selection by pace and step and by signs above (`pick.py`, then `gait_cues.py` by loop).
- The words "man" and "soldier" spread their feet in 20–30 cm instead of 15, "soldier" tilts the body forward on the front of the body 4–12°.
- "Knees high" raises the heel (knee to 133° in SOMA), but with it grows and pelvic span - up to 19°.
- No more hand-talking of any sample taken. No one like Gothic is able to lift a heel.

On the video next to Gothic and A, the user chose **S4** - "soldier" No 4: compact, fists in front of the chest, the body forward on the front of the camera 6°.

**Styling layer** (`fix_layer.py`, `"loop": true`, edit-file depository):

| editing | as | before | Gothic |
|---|---|---|---|
| wrist | `wrist`, `max` 10 | 34° → 10° | 3° |
| pelvis | `pelvis`, `roll` 0,5: body holds the turn, legs reach the same stops | 13,0° → 6,5° | 4,8° |
| heel-cover | `rot` leg around the knee axis on 32° on the flap window of each leg | knee 93° → 124°, foot 22 → 46 cm | 130°, 62 cm |
| the head "pits" after (the video from the game) | `steady` neck and head, `share` 0,4, collarbone — `keep` | head tilt in the world 9,8° → 3,9°, up to 4,0° → 1,6° per frame | 5,9°, 1,6° framed |
| slouching (after the second roller) | `rot` vertebrae around the transverse axis, `space: model`:  +5°, `SPINE1` +7,9°, −25,5° chest, +6° neck, head +12°; collarbone — `keep` | chest +11,6° → −1,0°, neck +25,6° → +19,0°, head −5,4° → 0°; body +5,9° → +2,9° | −8,6°, +11,4°, 0° (pillar) |

- The feet on the support are the same: the height of the ankle on the support has not changed in any frame. The hands after the head editing moved less than 0,3 mm.
- Slouching is also from Kimodo: in S4, the pelvis and lower back gave a forward tilt, but the thoracic region (+11,6°, at the Gothic −8,6° rack) and the neck, and the head leaned back to look forward. Now the back is straight, the tilt on 3° comes from the waist, the head is above the chest. Shoulders and hands moved back to 2 cm, feet in place.
- Head nod from Kimodo: once a cycle, the head goes back to 8,6° and forward to 6° relative to the chest. Gothic he keeps his head straight, although his chest is swinging stronger (12° vs 6°).
- `defects.py` clean: nothing under the floor, no foot rotates, no bone rotates more than 9° per frame.
- The width of the step (11 cm) is not touched: so run live runners.

**In game** ( `hero-run-loop.bench`, Mac, one build, content "before" `hero-body-rig-3` and "after" `hero-run-2`):

| double | speed: Gothic → S4 | jump-posture, max: Gothic → S4 |
|---|---|---|
| sideways | 295 → 295 | 18,7 → 13,7 cm |
| rearward | 277 → 275 | 33,6 → 13,3 cm |
| three-quarter | 320 → 321 | 18,7 → 13,9 cm |
| legs, slow down ×3 | 296 → 304 | 6,1 → 4,2 cm |

The scintillating look at 10–11° beyond the frame that marks the test bench is also found in Gothic on the same takes: it is given by turning the head to the goal, not the loop.

After head editing (`hero-run-2` reassembled) the speed and jumps on the transitions are the same, the error of looking at the target is 3,5–3,6° vs. 4,8° before editing (y Gothic 3,6–3,7°).

After editing the posture - the same: speed 295/275/321/304 cm / s, jumps 13–14 cm, error of view 3,4–3,5°. The video is called "Gothic | S4, back straight" — `round2/s4/run-s4-posture.mp4`.

**Copy that** user 2026-11-09. The loop is in the game content on Mac as `HUMANS-S_RUNL` (`content_pack.py`, `round2/s4/pack-run-s4f.json` package, record verified `cmp`). It's a `HUMANS` layer, so that's how everyone runs NPC. On the NPC Gothic body, the loop is checked offline, side and front: hands in front of the chest, nothing passes through the body.

Not done:
- start and stop for now from Gothic: step 3;
- the heel rises lower than that of Gothic: 46 cm vs 62;
-  NPC in the armour of the loop in the game was not removed.

The video of "Gothic | S4" and takes are in storage, in the `anim/2026-11-09-locomotion-probe/round2/s4`.

## Pilot, step 2: Stand

2026-11-10. The `S_RUN` stand is a loop in place, we have never had such a clip before. So first a short study.

### How worth a man

| what | number | source |
|---|---|---|
| breathless | 12–20 breaths per minute, inhale and exhale 3–5 s | clinical norm |
| chest-cage | the top of the ribs goes up and forward at 3–5 mm, side by side at 1–2 mm | [De Groote etc., 1997](https://core.ac.uk/display/8855411), 5 sitting-up |
| standing-up | the pressure center under the feet moves at a speed of about 9 mm/s; slow-swinging body lies in the 0–0,5 Hz | [100 youngster](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC10170532/) |
| leg-lift | general rule; with long standing, transfers become more frequent, and "stands on one leg" is considered from 7,5 s a high speed | [ NIOSH reports on long standing](https://stacks.cdc.gov/view/cdc/195095) |

The amplitude of the swinging center of mass in centimeters sources did not give. The reference point is millimeters, not centimeters.

### How other projects handle this

 [mocapa Studios for Games](https://mocaponline.com/blogs/mocap-news/idle-animation-game-dev-guide), [parsing AnimSchool](https://blog.animschool.edu/2024/06/14/breathing-life-into-idle-animations) and [forum Polycount](https://polycount.com/discussion/comment/2358827):
- **Base - breathing loop.** Simple lasts 2–4 s weight transfer – 8–12 s Animators on the forum called 90–360 frames.
- **Breathing** character: 15–20 breaths per minute. The chest and shoulders rise to 1–2 cm, no more. The head is breathing for millimeters.
- **Weight** it is carried from foot to foot once in 4–8 s
- **Interruptions** (scratch, look around, check weapons) play over the base once in 30–60 s: individual clips or an additional layer. Without them, the loop will be recognized in three or six repetitions.
- **Walking entrance** — mixing 0,2–0,4 s: Faster – click, slower – "floats".
- **Pitfalls:**
  - hinge seam: shoulder, fingers, foot;
  - the root in the rack must stand, otherwise the character crawls away;
  - symmetrical posture looks artificial;
  - breathing too hard and swinging reads like "swims".

### What's Gothic and the engine

**Stand Gothic** `S_RUN` — 50 staff, 2 s ([`stance_cues.py`](../../../.agents/skills/own-animations/scripts/stance_cues.py)):
- **Position** mirror-symmetric:
  - ankles apart on 27 cm, socks out on 10°, knees bent on 14°;
  - hands in 29 cm from the axis of the body, elbows bent to 25°: hands are removed from the body;
  - chest tilted back on 8,6°, neck forward on 11,4°, head straight.
- **Movement** — one swing for 2 s: lower back on 1,9°, head and shoulders quench it in reverse. Head goes on 1,3 cm, brushes on 0,8 cm, pelvis on 0,7 cm forward and back. Weight is not carried, shoulders are not lifted.

**Engine.**
- **Stand-knot.** `S_WALK` —  `S_RUN`: one record serves both a step and a run. From it, the 36 clips of the `HUMANS` (`T_RUN_2_*`, `T_STAND_2_*`) begin and come to it 84.  Gothic clips dock with pose Gothic. The further away our posture, the more work there is to mix at each such transition;  `S_RUN` is 0,1 with plus inertia `AnimBlend`.
- **The root stands.** The engine each frame subtracts from the position the displacement of the root on the ground (`Pose::mkBaseTranslation`). If the root goes away from the first frame more than 0,4 cm, the recording is considered moving and carries the character himself, with the camera and collisions (`AnimData::setupMoveTr`). So the swing and weight transfer live in the `BIP01 PELVIS` node, and the root is stationary. So made and the racks Gothic: `S_1HRUN` pelvis goes on 3,5 cm with a fixed root.
- **What already brings a standing hero to life:** look at the target (`Gaze`), blink, feet on uneven ground (`FootIk`), render skeleton – knees and support on the ball of the foot.
- **What's not:** breath-break. NPC interruptions are obtained from schedule scripts (`R_SCRATCHHEAD` and others), the hero - no.
- **Kimodo** the loop does not do and gives up to 10 s The loop on the spot collects a new [`loop_idle.py`](../../../scripts/content/anim/loop_idle.py): a pair of frames with the quietest seam, the remainder of the seam is spaced in the cycle, the root is stationary, standing feet nailed.

### Goal and acceptance

- **Loop 5–9 with**, I can't see the seam.
- **Breathing** 12–20 in a minute, the chest and shoulders go no more than 1–2 cm.
- **Stops standing:** no ankle, no socks.
- **Root immovable,** camera.
- **Pose - User choice** from the posture of Gothic to the free stand with weight on one leg.
- **Acceptance** — video from the game "Gothic | Ours": front, side, back in three quarters, two loops in a row. Plus the transitions "stand → run → stand" and "stand → pulled out the sword": jump pose (`anim pop`) is not worse than the current one.

### Testing Kimodo

Five 8 samples, 10 with each (`moves-stance.json` to storage). In four positions, the root is nailed to the place on the first and last frame. In the fifth, there's a pose at both ends Gothic.

| request | came out |
|---|---|
| "stand still, hands along the body" | flat rack, feet apart on 25–40 cm, elbows bent on 30° |
| "strong man, feet on the width of the shoulders, collected" | wider (30–57 cm), elbows bent to 37–52°, hands further from the body |
| "weight on one leg, carries weight" | one foot in front of the 9–30 cm, weight on the other; half the pelvis is on 5–10 cm |
| "warrior, fists clenched, hands slightly removed" | elbows to the sides at chest level or hands to the sides: not suitable |
| pose Gothic ends | between the keys, the body holds the Gothic position and sways slightly |

- **All free samples have their feet:** ankle for 10 with goes to 0,2–0,8 cm.
- **Little traffic.** In loops, the pelvis walks on 0,4–1,4 cm, the head on 1,4–2,6 cm, the hands on 3–5 cm, the shoulders rise on 0,7–1,3 cm.
- **No breathing in the samples.** In the spectrum of shoulder height and chest tilt, there is no peak at 3–5 s, only slow drift. Breathing will have to be added separately: a layer in the clip or in the engine.
- ** Kimodo Habits Are Same as Running S4,** all 40 samples:
  - lower back bent, chest and neck tilted forward, head thrown back on 4–13°;
  - clavicles twisted and pulled back to 13–30° against the rack Gothic. On the body of Gothic it is not visible, on our shoulders look upside down;
  - wrists bent on 8–21°;
  - shoulders turned inwards on 40–55° more strongly than on Gothic: fists look forward.

### Candidates

Loops are assembled `loop_idle.py`. Seam before assembly - 0,4–1,4 cm, after - zero, root is stationary, feet nailed. On top of it is the `fix_layer.py` layer with Kimodo habits, constant throughout the cycle:
- wrists, no more 10°;
- vertebrae, neck and head tilted forward as in a rack Gothic. Editing of the same kind and size as adopted in S4: +1…+6°, `SPINE1` +7…+9°, chest −15…−23°, neck +2…+6°, head to +17°;
- clavicles - as in the Gothic stance relative to the chest, the shoulders hold their turn.

Turning the shoulders inwards untouched.

| | Gothic | A: pose Gothic | B: calm | C: assembled | D: leg-weight |
|---|---|---|---|---|---|
| sample | — | `idle_gothic` 5 | `idle_relaxed` 7 | `idle_ready` 2 | `idle_weight` 0 |
| loop length, with | 2,0 | 6,3 | 5,6 | 6,2 | 8,6 |
| ankles apart, cm | 27 | 27 | 37 | 31 | 31, front-foot 25 |
| weight | equally | equally | equally | equally | on the left leg, pelvis tilted on 6,6° |
| socks out, ° | 10 | 22–24 | 13 | 14–22 | 34–44 |
| kneeling, ° | 14 | 7–11 | 9 | 9–15 | 4–10 |
| sectarian | 29 | 29–30 | 27 | 34–35 | 31–33 |
| elbow, ° | 25 | 11–12 | 31–32 | 45–49 | 45–51 |
| pelvis sideways/front-back, cm | 0 / 0,7 | 1,3 / 1,6 | 0,4 / 1,0 | 0,5 / 1,4 | 1,4 / 2,1 |
| head walks, cm | 1,3 | 2,2 | 1,4 | 2,6 | 2,6 |
| hands walk, cm | 0,8 | 5,0 | 3,6 | 3,2 | 4,8 |
| ankle walking, cm | 0,2 | 0 | 0 | 0 | 0,2 |

Video: "Gothic | A | B | C | D"on our body front, side and back - offline, from Blender, with twist bones (`TWIST=1`). He, samples, loops, edits and sheets lie in the vault, in `anim/2026-11-10-stance`.

User, 2026-11-10: "A, pose Gothic".

### Stand A: flaws and option A2

How A differs from the Gothic rack (0, `defA.py` frame on storage):

| № | flaw | measurement A | Gothic |
|---|---|---|---|
| 1 | socks are turned outward | 22–24°, socks in 5,5–6,4 cm from socks Gothic | 10° |
| 2 | elbows | 11–12° | 25° |
| 3 | arm twisted: shoulder turned inward, hand outward | shoulder on 40° and 55°, brush on 33° and 28° in reverse | — |
| 4 | knees straighter and different | 7° and 11° | 14° |
| 5 | pose-jump jogging | 13,2 cm | 5,2 cm |
| 6 | breathless | in the shoulder and chest spectrum there is no peak on 3–5 s | no |

 1–5 flaws are one reason: the average posture of the sample is not equal to the Gothic position, although Kimodo got it at both ends. The edit is one for all: `loop_idle.py --onto` leaves only movement from the sample - turning each node near its average for the cycle and swinging the pelvis - and puts it on the pose of the first frame of the rack Gothic. A layer of vertebral corrections, collarbone and wrists after this is not needed.

| | Gothic | A | A2 |
|---|---|---|---|
| disparity with the posture Gothic, the most distant joint, cm | — | 6,4 | 0,6–2,4 cycle |
| socks out, ° | 10 | 22–24 | 10 |
| elbow, ° | 25 | 11–12 | 25 |
| kneeling, ° | 14 | 7 and 11 | 13 |
| pelvis sideways/front-back, cm | 0 / 0,7 | 1,3 / 1,6 | 1,3 / 1,6 |
| head walks, cm | 1,3 | 2,2 | 2,2 |
| hands walk, cm | 0,8 | 5,0 | 4,7 |
| fastest joint, cm over frame | — | 0,30 | 0,28 |
| ankle and sock walk, cm | 0,2 | 0 | 0 |

**In game** ( [`hero-stance.bench`](../../../scripts/bench/hero-stance.bench), Mac, one build - the same one that was filmed S4; content `hero-run-2`, `hero-stance-A`, `hero-stance-A2`). Jumping of the `anim pop` posture on switching, cm:

| switching | Gothic | A | A2 |
|---|---|---|---|
| run-off | 5,2 | 13,2 | 5,4 |
| run and stop, the most per take | 14,7 | 14,7 | 14,7 |
| the sword, the greatest, was drawn | 24,7 | 27,7 | 25,3 |
| slashed | 19,6 | 12,9 | 19,2 |

- Rig loads with 65 bones, no errors in the journal.
- The greatest jumps are given by the clips themselves Gothic: start and stop running, sword clips. The stand doesn't change them; A2 meets them like a stand Gothic.
- The recording is in the `HUMANS` layer, so NPC on Gothic bodies test bench as well: in the frames of the test bench, citizens test bench cleanly.
- In the double "stand → run → stand" the hero stops at the lamppost, the pole partially closes it.

Video from the game "Gothic | A | A2" (front two loops, side, back three-quarters, large, running with a stop, sword), frame sheets and takes - to the storage, in the `anim/2026-11-10-stance/a`.

User, 2026-11-10: "Yes, A2".

### Breathing

New `breath` editing in `fix_layer.py`, layer over A2:
- **Rhythm.** Two breaths per loop, 3,17 s – 19 per minute. Inhalation takes 40% of the breathing cycle, exhale more slowly, at the end of the pause 10%. A whole number of breaths keeps the loop seam closed; the 0 frame does not change, so the transitions are the same.
- **Breasts** the sliding, the turn is divided into `SPINE1` and `SPINE2`. The lumbar (`SPINE`) leans forward just enough to keep the neck in place: the chest opens up, and the head does not swing back with each breath. The first test without this led his head back to 1–1,7 cm.
- **Shoulders** rise clavicle-turning. The head and humerus keep their turn in the world, the neck gives half. The brushes only go behind the shoulders.

| | A2 | B1: chest 1,5°, shoulders 0,7 cm | B2: chest 2,5°, shoulders 1,2 cm |
|---|---|---|---|
| shoulders and hands up on inhalation, cm | — | 0,66 | 1,14 |
| chest node forward, cm | — | 0,26 | 0,43 |
| neck and head shift, see | — | up to 0,05 | up to 0,08 |
| period in the spectrum of breast inclination, with | 6,3 (drift) | 3,2 | 3,2 |
| foot, stitch | 0 | 0 | 0 |

In humans, the top of the ribs goes to 3–5 mm, game guides advise 1–2 cm at the shoulders. B1 closer to the person, B2 - to the game feed.

A video from the game "A2 | B1 | B2" - large, front, side and rear in three quarters - and the records are stored in the storage, in the `anim/2026-11-10-stance/a/breath`. User, 2026-11-10: "Weaker" — B1.

### Outcome

**Copy that**  2026-11-10: A2 with low breathing B1. The game is in the content of the game Mac as `HUMANS-S_RUN` (`content_pack.py`package `final/pack-stance.json`, the record is verified `cmp` with that what was shot in the)video: loop 190 frames on 30 f / s 6,33 s, `blend_in` and `blend_out` 0,1 s `S_WALK` — the name `S_RUN`, so it is a stepping stone. The `HUMANS` layer is common, so it is so that all of them are NPC.

How to reproduce:
1.  Kimodo sample in place → `retarget_soma.py`;
2. `loop_idle.py <образец> <models> <петля> --name S_RUN --onto --frames 61,251` — cycle, seam, root in place, movement in the position Gothic, feet fixed;
3. `fix_layer.py` edited with `breath` (`final/` stores the record, `a/breath/fixes-B1.json` - editing);
4. `content_pack.py`,  `hero-stance.bench` on the same build for Gothic and its rack; posture — `stance_cues.py`.

Not done:
- breathing does not depend on the load: after running, the hero breathes as if at rest. It's a separate engine system, not a clip;
- there are no short "breaks" of the stand (to step over, look around once in 30–60 s);
- on NPC in armor and clothing, the rack was not filmed large: in the frames of the test bench, citizens are visible only against the background;
- arms and weapons are left behind Gothic.

Records, package and copy of the former script superstructure - on the storage, in `anim/2026-11-10-stance/final`.

## Pilot, step 3: start and stop running

2026-11-10. We haven't had any transitions between the counter and the loop yet, so first a short study.

### How a man starts and slows down

- **Start.** The first step is the strongest: the body leans forward, the push leg remains behind, the second is carried out. The greatest acceleration is the first support. Players in the game accelerate at 4,4–4,7 m / s². Up to our 3,45 m/s, it is 0,7–0,8 with and around 1,3 m.
- **Stopping.** Brake not one step: the foot is put in front of the body, the knee and hip bend and dampen the speed, then the second leg is placed next to the body. Athletes in the game slow down at 5,7–6,3 m / s². With 3,45 m/s, it is 0,55–0,6 with and about 1 m. Planned stop leads ankle, sudden - knee and hip.
- I did not find exact measurements of the stop with 3–4 m / s: the numbers above are recalculated from accelerations.

### How other projects handle this

- **Unreal, distance-fitting.** The stop clip is played down the remaining path. The step phase is not watched by the reception: on the Epic forum the same flaw is described as that of Gothic - in the loop in front of the left leg, and the stop clip begins with the right one. Treat clips on both legs and phase selection.
- **Response is more important than clip.** Stopping and its "tail" input of the player interrupts at any time. Witcher 3 in the patch 1.07 added a second mode of movement because of complaints of inertia.

### What's Gothic and the engine

| | start `T_RUN_2_RUNL` | stop `T_RUNL_2_RUN` |
|---|---|---|
| length | 12 staff, 0,48 s | 7 staff, 0,28 s |
| root-way | 113 cm | 11 cm |
| root-rate | 111 cm/s from the first frame, 290–300 via 0,2 s | 167 → 0 cm/s per 3 frame |
| leg | both on the ground 0,16 s, then step left | left is on the first frame, right is substituted |

- **Stop one.** It begins with the first frame of the loop: left foot in front on the ground. `T_RUNR_2_RUN` in the script - only a record of mixing, the engine does not load it. Walking clip on the right foot is (`T_WALKR_2_WALK`), but the engine did not choose it.
- **The transition cannot be interrupted.**  `Transition`: `Sequence::canInterrupt` doesn't let any other animations until it finishes. The stop length is the time the player loses control.  Gothic 's got a 0,28 's.
- **The stop path sets the clip.** Hero and NPC drive as long as the root of the clip.

### Goal and acceptance

- Start to 0,5 s, like Gothic: it can not be interrupted.
- Stop: the root rises no later than 0,4 c and passes no more than 0,5 m. The clip can be longer: after the root has risen, it only straightens the body and yields to any input.
- Stop from the foot that's ahead.
- Reception - a video from the game "now | is yours": on the side, behind in three quarters, legs are large, for both legs; re-start immediately after stopping. Numbers – limiters: path, time to rest of the root, jump of posture on transitions (`anim pop`), slipping of stops.

### Testing Kimodo

Nine moves on 8 samples (`step3a`): start with overclocking for 14, 20 and 26 frames stops with left and right foot with braking for 8, 12 and 18 frames.
- **Keys.** Start: Stand full pose in 0 frame, three frames of our S4 loop after overclocking. Stop: three frames of loop on approach, stand at end. The path of the root is dense, with even acceleration.
- **Start for 14 frames** — human: tilt, push, first step left; end of 300 cm/s. For 20 and 26 frames, the hero first steps.
- **Stopping for 8 personnel** fits the goal: 47 cm path.  12 and 18 frames – 70 and 105 cm and two to three steps.
- **Left and right patterns are different.** Left squat deeper (pelvis to 72–78 cm vs. 98 in the rack), right - to 80–85. So the stop is one, right foot, and the left is her mirror.
- **Habits Kimodo:** the toe of the foot goes to the floor at 8 cm, the push foot at the start goes back to 17 cm, the root blows sideways.

Measurement - `trans_cues.py` (skill `own-animations`).

### Clips

Tool - `scripts/content/anim/trans_clip.py`: frame window of the sample, the ends are planted on the poses between which the clip plays, the demolition of the root sideways is removed, standing feet are fixed. `--mirror` shifts right-handed. Socks from the floor lifts the editing `soles`.

| clip | sample | length | path | note |
|---|---|---|---|---|
| `T_RUN_2_RUNL` | kick-off 14 staff, № 2 | 14 staff, 0,47 s | 70 cm | frame-to-frame loop before the first; end of 300 cm/s |
| `T_RUNR_2_RUN` | stop with right for 8 frames, № 5 | 26 staff, 0,87 s | 47 cm | the root is slower than 35 cm/s from the frame 9 (0,30 s) |
| `T_RUNL_2_RUN` | mirror-pattern | 26 staff, 0,87 s | 47 cm | starts with the first frame of the loop |

At the stop, the right foot stands from the first frame, the left is substituted next to the 8-m frame (0,27 s the first frame); pelvis falls on 13 cm and rises to the rack.

### Engine

Module `Jivat/common/graphics/mesh/stopfoot.*`, switch `JIVAT_STOPFOOT=0`.
- **Stopping the leg.** From a loop that has run from a quarter to three-quarters of the cycle, `Pose::startAnim` takes the right foot transition: `T_<петля>R_2_<стойка>`. Otherwise, the old one, the left.
- **Just a clip of yours.** The right-hand crossing is taken if he has a flag `SETTLE` (64). In the database, one clip on the right leg, `T_WALKR_2_WALK`, and it is cut under the old walking loop: in the test environment with it a jump of the 27,9 pose cm vs. 12,9 with the left. So with base clips, behavior doesn't change.
- **Early exit.** The transition with the `SETTLE` flag is inferior to any other animation from the frame, starting from which the root to the end of the clip moves slower than the 35 cm/s. The stop clip lasts 0,87 s and the control is returned via 0,30 s.
-  `gothic-stopfoot-contract` (`check-stopfoot`) contract: phase, right-crossing name, rest frame.

### In game

 `hero-run-startstop.bench` test bench, one build, the hero's naked body. "Now" - its loop and test bench with the start and stop of Gothic, "own" - with new clips.

| | Current | his |
|---|---|---|
| the greatest jump of the posture on the transitions, stop with the left, cm | 19,1 | 12,0 |
| same, stop on the right, cm | 12,5 | 12,0 |
| the way for the double "of the key 1,89 "c, cm | 623 | 615 |
| the way for the double "of the key 1,53 "c, cm | 498 | 488 |
| the hero stands after the release of the key, with | near 0,4 | near 0,4 |
| speed through 0,2 s after pressing, cm/s | 329 | 113 |
| short press 0,2 s: path, cm | 140 | 120 |
| repeated pressing through 0,4 with after release: running begins | immediately | immediately |
| stop step: jump posture, cm | 12,9 | 12,9 |

- The right stop is chosen in all three takes, where the key is released on the right foot (magazine `JIVAT_STOPFOOT_LOG=1`).
- Start shorter at 43 cm, stop longer at 37 cm: path per take is almost the same.
- The video "now | own" and the frame sheets – on the storage, in the `anim/2026-11-10-run-startstop`.

The flaws I see myself are on the user’s decision:
1. **Start sluggish in the first 0,2 s.** The root is 30–60 cm / s, Gothic 111 cm / s from the first frame. Healed by compressing the first frames.
2. **Hands in the stop diverge to the sides**, while the body is straightened: brushes in 45 cm from the axis, in the rack 29.
3. **Stop longer at 37 cm.** NPC, the one who reached the point will go as far as; it's noticeable at the edge of the cliff.
4. **At the end of the stop, the root rolls back to 3 cm.**
5. **Start joint and loop:** 300 cm/s at the end of the start against 345 in the loop.

Not done:
- in this form, the clips in the game did not go: on the roller run rejected, in the content they are the same with the [posture V2](#rejection-rejection-and-rejection);
-  NPC and armor clips were not filmed;
- start and stop with weapons left behind Gothic;
- step-step 4.

## Rejection: Rejection and Rejection

2026-11-10. This is the second failure on the run (the first is loop A), so first analysis of the cause and the standard, then the samples.

### What's wrong, by numbers

Measurement by bones ([`posture_cues.py`](../../../.agents/skills/own-animations/scripts/posture_cues.py)): height of the pelvis, tilt of the body from the vertical (pelvis → neck), bend of the elbow (0° – straight hand), where the hands walk.

| | humans, 3–3,5 m/s | Gothic | our run S4 |
|---|---|---|---|
| pelvis-a-running, on average | below; on the support on 9–12 cm below, above the rack does not rise (estimation) | −1 see peak on 2,4 cm **higher** rack | −2 see peak on 1,7 cm **higher** rack |
| hull-tilt | 7,3 ± 3,6° forward | 3° **backwards** | 2,8° forward |
| tilt at start, peak | increases with acceleration: ~5,8° per m/s² | 16° | 6° |
| elbow-flexion | around 90°, with a swing back, the arm opens | 107–126° | 115–137° |
| pelvis | — | 17–34 cm | 21–40 see: fists at the chest |
| knee: staging/lower support | 18° / 46° | 33° / 44° | 23° / 55° |

- **"Too high," right.** The pelvis runs almost at the height of the rack and rises above it once a step. A person in running lower than standing: on the support of the knee bends to 46°, the center of mass falls to 7–9 cm.
- **"The position of the body is" strange, right.** The hull is almost vertical. The reason is mine: the S4 sample leaned on 6° due to the slouched chest, I straightened my back and along with the slouch removed the slope, and the tilt from the pelvis did not add.
- **"I just want to bend my hands" right away.** Elbows are tighter than Gothic, fists walk in front of the chest - this is the posture of the boxer during the warm-up. At the start, the hands for 0,2 c fold up from hanging to compressed.
- **No acceleration visible.** Our start is tilting on 6°ooh Gothic - on 16°. And the speed is at 0,47 grow up 3 m/s: about 6 m/s², body with such acceleration is to bend to 25–30°.
- Stop: the body during braking pecks **forward** on 7°, and the person, braking, holds it straight or slightly back (3°), the center of mass behind the supporting leg.

**Correction to tilt (2026-11-10, seen walking).** The slope here is measured along the line of the "pelvis → neck" of the skeleton, and it is also deflected back in the rack: the rack gives −4,6°. From the rack, the S4 was tilted to 7,4° - like the runners (7,3 ± 3,6°), Gothic on 1,7°, V1 on 13°, V2 – on 17°, V3 – on 21°. That is, "too direct" in number was running Gothicnot S4; S4 the tilt was human, and the user chose the tilt twice as strong - a game stylization like Altair's. The height of the pelvis and hands do not apply to this amendment: there was a comparison with the counter from the very beginning. I'm going to take the tilt from the rack.

All samples of Kimodo run straight and high: the words of the request ("soldier", "athlete") changed hands and width of the step, but not the height of the pelvis and not the tilt. The choice of the best of them was the choice of the same.

### Reference

Numbers with notes and links - in the summary of the study to the storage (`research.md` in the sample folder). Mainstream:

- **Run.** Inclination 7,3 ± 3,6° (24 runner, 3,4 m/s). The center of mass goes up and down on 8,7 ± 1,3 cm. Knee 18° in production and 46° at bottom footing; the foot is placed only 9 cm in front of the center of mass.
- **Dispersal.** The inclination of the body follows the acceleration: the support line and the inclination at the breakaway are associated with r = 0,93; in terms of atan(a/g), 5,8° on 1 m/s². First steps - a clean push without a squat on the support; the height of the center of mass increases to the 4 step.
- **Braking.** On each support, the body is 3° backward, the hip is bent at 45°, the knee at 29°, the center of mass behind the supporting foot.
- **Games.** Altair's inertia paid for by response: before Syndicate, the Assassin's Creed run was animation, the stop first finished the clip;  Origins leads input, clips are cropped. In AC3, a separate push clip played at each "start,"and the tilt in corners was procedural. For Honor: the goal is predictability, start and stop are about a meter away. Witcher 3 after the complaint, the second regime was added without delay.
- **Receptions.** Inclination from acceleration by a single layer (ALS: acceleration smoothed from constant ~0,25 s, leads author's tilt postures). Without a squat pelvis and a change of step, such a slope looks like a slanted board. Cooper's rule: instantaneous full speed is read as weightlessness - treated with a tilt in motion and a push leg, and the control is returned before the tail of the clip ends.
- **Mistakes.** "High and floats" - pelvis at the height of the rack, there is no drawdown after staging, the foot is put far ahead of the body.

### New goal

- **Posture running:** pelvis below the rack throughout the cycle, pelvic tilt 8–13° at straight back, elbows near 90°, hands go from hip to chest bottom.
- **Start:** slope rapidly increases to 20–25° and falls to the slope of the run; the hands are bent as they disperse, not immediately; pelvis after push remains low.
- **Stopping:** the body is reclined vertically in the first 0,15 s, rather than pecking forward.
- **Response** — previous: start to 0,5 s, stop yields to input once root has risen.
- Reception – the user’s eye on the video from the game. Numbers above - limiters.

### Samples

Same pattern (S4 and clips of the step 3), changes only posture – layer [`run_style.py`](../../../scripts/content/anim/run_style.py), the feet remain in their places:
- the pelvis falls, the knees bend to the same feet;
- body tilts from the pelvis (third - the pelvis itself), the head continues to look forward;
- the elbows open, the shoulders are carried forward as much as the body is tilted.

At the start, posture increases for the first 5 frames, "the" +10° bell with a peak on 0,22 s a tilt is added to the tilt; pelvis falls only after a push. At the stop, posture goes beyond 10 frames, the −14° bell is added to 0,17 s

| | Current (S4) | V1 | V2 | V3 |
|---|---|---|---|---|
| pelvis below, cm | — | 4 | 6 | 8 |
| tilt | 2,8° | 8,7° | 12,5° | 16,4° |
| elbow-flexion | 115–137° | 90–112° | 83–105° | 77–99° |
| pelvic | 21–40 | 11–31 | 8–29 | 5–26 |
| tilt at start, peak | 6° | ~21° | 25° | ~29° |

The feet after the layer are the same: the slide on the support and the height of the socks at the start and stops have not changed (`trans_cues.py`).

**In game** ( `run3.bench` test bench from sample folder, Mac, one assembly; "now" - `hero-step3-1`)content: side and back takes in three quarters, stop from left and right foot.

| | Current | V1 | V2 | V3 |
|---|---|---|---|---|
| average speed per take, cm/s (left/right) | 147 / 125 | 147 / 125 | 147 / 125 | 147 / 125 |
| jumping posture on transitions, max, cm | 12,0 | 11,9 | 14,3 | 11,9 |

The path and time are the same: the layer does not touch the root and foot. The "video now | V1 | V2 | V3" — `run-carriage.mp4`.

**Selected V2** (user, 2026-11-10). The loop, start and both stops of V2 are in the game content on Mac (`content_pack.py`, `final/pack-run-v2.json` packet in the sample folder; records are verified by `cmp`, the former index and script are `final/before`). This is the `HUMANS` layer: this is how you run, start and stop and everything NPC. On the NPC Gothic body, the loop is checked offline, front and side: the hands go along the body, through it do not pass. The test run of the test bench with working content coincided with the V2 sample: the path of 614 and 488 cm, the height of the hip in frames differs no more than 0,01 cm, the stop from the right foot is selected.

Not done:
- the layer changes only the posture. Step, pace and work of the legs - the former, from the sample S4; start and stop length, too;
- sluggish 0,2 starting with the root: the speed of the root 30–60 sm;
- tilt from acceleration outside clips - done [engine-layer](#slope-from-acceleration-and-end-of-transition-engine); the sloppy turn in the engine was already;
- stop longer than Gothic, on 37 see: NPC, which has reached the point, will go further;
-  NPC and not removed in armor.

Samples, clips, take-ups and a summary of the study lie in the storage, in `anim/2026-11-10-run-carriage`.

## Slope from acceleration and end of transition: engine

2026-11-10, after selecting the V2 posture: the user - "Yes, do" on the slope from the acceleration layer in the engine.

### What's happened

- **Turning roll and slope** the engine has: module `lean` (`JIVAT_LEAN=0`). On the run, the body leans into a turn to 14°, the body leans forward uphill and back downhill. It only works in walking and running states.
- **There was no tilt from acceleration.** Acceleration and braking are visible only where they were played by the clip.
- **The junction at the end of each transition.** Clip from N frames plays N frame intervals, and the steps of the root it has N−1. At the last interval, the root path wrapped like a loop and repeated the **first** clip step:
  - our start begins slowly - at the junction with the loop, the hero almost stood up on the frame: 303 → 26 → 364 cm / s;
  -  Gothic start – two slow frames: 297 → 144 → 44 → 364 cm / s;
  -  Gothic stop at the very end was pulled forward by 6 cm (136 and 66 cm/s after the 15).

### How other projects handle this

ALS (Unreal): acceleration divided by the limiting, smoothed from the constant about 0,25 c and leads the author's tilt postures. Physics gives atan(a/g), 5,8° at 1 m/s². Trap: the tilt without a squat of the pelvis looks like an inclined board, so the share should be small.

### Work completed

- **`TransEnd`** (`transend.h`, `Sequence::translateXZ`): behind the last frame of the clip, which is not a loop, the root retains the speed with which the clip ended. Start transmits the run loop without stopping, the stop, which ended at rest, remains at rest. The rest of the frame of the game in which the clip ended, also goes with a finite speed (no more than one frame of the clip). Flight clips (jumping) untouched. `JIVAT_TRANSEND=0` returns.
- **`LeanAccel`** (`leanaccel.*`, inside `Lean`): the body speed along the gaze is smoothed (0,07 s), its derivative - again (0,09 s). Inclination of the = atan(a/g) × 0,3, no more 7° forward and 5° backward. Acceleration less 2 m/s² not is considered to be root-speed ripple. `Lean` now he monitors the body and in the stand, so braking is visible after the running state has ended. Attack, jump, water and four legs are not working. `JIVAT_LEANACCEL=0` switch off.
- The share of 0,3 is chosen because the clips are already tilted themselves: the layer adds a little and holds the slope longer than the clip - the body returns to the posture of the run not in the last frame of the start, but in the next half-second.
-  `check-leanaccel` contract: peace and smooth running do not tilt, start - forward to 3–7°, stop - back to 2–5°, ripples of step - less than a degree, the end of the transition continues the last step.

### In game

 `run3.bench`, Mac, one assembly; "was" — `JIVAT_LEANACCEL=0 JIVAT_TRANSEND=0`. The speed of the hero on the frames of the game, cm / s:

| | was | became |
|---|---|---|
| snare | 302, 303, **26**, 364 | 302, 303, 303, 363 |
| start Gothic → loop | 292, 297, **144, 44**, 364 | 292, 297, 296, 297, 364 |
| stoppage Gothic | 20, 15, **136, 66**, 0 | 20, 16, 16, 15, 0 |
| stop | 244, 206, … 80, 33, 0 | same |
| path for take with a stop with the left, your clips / Gothic, cm | 614 / 620 | 624 / 626 |
| tilt of the body from acceleration, back ... forward | 0° | −4,6…+6,0° (clips), −4,2…+5,6° (Gothic) |
| jumping posture on transitions, max, cm | 14,3 | 14,3 |

- The path grew by 6–9 cm: this is the step that previously disappeared at the junction.
- The forward slope reaches 6° by the end of start and goes beyond the next half-second of run; back to 4,6° immediately after the stoppage.
- Video "Was | Became" – `lean/run-lean.mp4` in the sample folder, sent to the user 2026-11-10. The hero in the video in clothes: this is the work content of the game.

**Copy that**  2026-11-10"user: Leave".

Not done or tested:
-  Linux and Windows builds are not running (CI engine does not collect);
- the jump and NPC were not removed on this change;
- **fight checked**  `anim-strikes-look` and `anim-dodges-look` test benchs, before and after on the same assembly (2026-11-10): the root does not move its strokes, the path is the same;  Gothic — 10,1 → 11,4 cm; snatch – 201 → 196–200 cm (previously the end of the jerk repeated its fast first step); ±3 cm, heavy forward 221 → 217 cm. The biggest step per frame has not changed in any take;
-  NPC (`npc-day-parity`) did not race: the NPC paths at the starts became longer by several centimeters;
- tilt - only the body from the lower back: the pelvis does not squat, the step does not change.

## Running: sluggish start, legs, stop length

2026-11-10, after taking the tilt: "Running first".

### Start

The start clip is cut from the Kimodo sample as a whole, and the sample of the first six frames (0,2 s) carries weight: the root goes to 27–58 cm / s, then breaks off.  Gothic root goes to 111 cm / s from the first frame.

[`retime_clip.py`](../../../scripts/content/anim/retime_clip.py) compresses this beginning in time; the postures of the ends and the root path (70 cm) are the same, the feet are fixed again, the posture of V2 is put in the same layer with windows under the new length.

| | Current | A | B |
|---|---|---|---|
| keys (frame clip: new frame) | — | 0:0, 6:3, 9:6, 13:10 | 0:0, 6:4, 9:7, 13:11 |
| length | 14 staff, 0,47 s | 11 staff, 0,37 s | 12 staff, 0,41 s |
| root speed in the first frames of the clip, cm / s | 27, 56, 58, 51, 54, 87 | 92, 117, 126, 167, 181, 220 | 58, 91, 79, 105, 154, 186 |
| tilt, peak | 25°  0,24 s | 25,5°  0,17 s | 25°  0,20 s |
| head-over-frame, max, cm | 6,2 | 9,4 | 8,1 |

**In game** ( `run3.bench`, Mac, assembly with acceleration slope; content `hero-run2-v2`, `hero-start2-a`, `hero-start2-b`):

| | Current | A | B |
|---|---|---|---|
| the path through 0,2 with after pressing, cm | 10 | 27 | 21 |
| path through 0,5 s, cm | 91 | 123 | 112 |
| speed in the first frames of the game, cm / s | 57, 59, 51, 56, 88 | 117, 126, 168, 183, 221 | 91, 80, 105, 156, 186 |
| the way for the double "of the key 1,89 "c, cm | 624 | 656 | 645 |
| jumping posture on transitions, max, cm | 14,3 | 12,0 | 13,1 |

The hero goes on the run on 0,07–0,1 with earlier, so for the same press runs on 20–30 cm more. Video "Now | A | B" — `start2/run-start2.mp4` in the folder samples sent to the user 2026-11-10.
**Selected A** (user, 2026-11-10). Start A is in the game content on Mac (`content_pack.py`, `start2/pack-start-a.json` package in the sample folder;  `cmp`-corresponded record, former record, index and script `start2/before`). The test run of the test bench with working content coincided with the breakdown: the path of 655,5 and 529,1 cm, the height of the hip in frames diverges by 0,01 cm.

### Feet

 V2 loop against runners at the same speed:

| | humans, 3,5 m/s | V2 |
|---|---|---|
| step-by-step | 171 | 169 |
| step-length | 2,46 m | 2,45 m |
| pelvic | 8,7 ± 1,3 cm | 7,9 cm |
| knee of the support leg: setting / bottom of the support | 18° / 46° | 55° / 73° |

The pace, step and course of the pelvis - like humans. Knees on the support bent on 30° more strongly: this is the price of the pelvis lowered on 6 cm, that is, the choice of V2 - running "on half-bent". To change this means to change the chosen posture; without the user's word, do not touch.

### Stopping

The root rises through 0,33 c, the path 47 cm. The purpose of the note - up to 0,4 s and up to 0,5 m - is fulfilled;  Gothic 11 cm. I didn't change it: you can shorten the brake steps, this is another clip.

## Pilot, step 4: walking

2026-11-10. The pace, step, pelvis and knees of walking are in [standard](#how-people-walk-and-run); running lesson – first check posture and hands with people, not just with people Gothic.

### Standard of posture and hands

Summary with links - `research.md` in the folder of samples to the storage (`anim/2026-11-10-walk`).

- **Body tilt**  2,3 ± 2,4° from the vertical (11 men), at least on 3,3° more than in the rack. Target - about 3° ahead of the rack.
- **Hands.** The shoulder is mostly backwards: to 24 ± 6° back and about 8° forward (forward – number not confirmed); the hand carries the elbow forward, its sweep is about 30°. The hand passes 35–40 cm and crosses the thigh line in both directions.
- **Head** almost motionless: slope 1,5–7,5°.
- **Start:** flat-step; first step: about 80% speed. **Stopping** walking: one step if the decision is made in the first fifth cycle, otherwise two steps.
- **Games:** body should move in the first frames (Ghost Recon threw out mocap start with 10 delay frames); "walking" softly reads like weightless; stop--- each foot.
- The height of the pelvis against the rack when walking was not reliably found: the bottom is on a double support, the top is in the middle of a single pole.

### Samples

Kimodo, 1,43 m/s, the root path in a straight line without the direction of the body, by 8 samples:
- "it is a normal step," from the test 2026-11-09 (`n`);
- "strong man walks confidently, chest forward, arms in a swing" (`c`);
- "warrior marches hard" (`w`);
- "it's relaxed, hands free" (`r`).

Loops cut `loop_cycle.py` at Gothic (143 cm/s), from the left foot. Sloping - from the rack.

| | folks | Gothic | `n` common | `c` confident | `w` warrior | `r` relaxed |
|---|---|---|---|---|---|---|
| step-by-step | 105–120 | 130 | 98–123, in the 4 corridor from 8 | 105–118, everything 8 | 83–145, 2 from 8 | 93–124, 4 from 8 |
| hull-tilt pole-on | +3° | +2,0° | 0…+5° | −6,5…+1,8° | +3…+9° | −4…+0,3° |
| swaying the pelvis (one thigh above the other) | — | 4,7° | 9–17° | 5–18° | 5–10° | 12–16° |
| back-and-forth | 24° / ~8° | 36° / 6° | 13–23° / 6–24° | 23–34° / 9–49° | 15–33° / −3–21° | 22–35° / 18–45° |
| wrist-bent | — | 4° | 19–33° | 20–32° | 27–54° | 19–25° |

- The words of the request change character more noticeably than at the run: "surely, the chest forward" deflects the body back and places the legs, the "warrior" bows the head and body forward, two "warriors" hands are bent under 90–110°, as with a burden.
- All samples have a pelvis swing twice as hard as Gothic, and the wrist hangs bent - the same flaws as running; rule over layered.
-  Gothic hands walk like humans: shoulder mostly back. The "normal" samples have a sweep exactly forward and backward.

### Candidates

Three characters, one layer of edits (`fix_layer.py`, `"loop": true`): wrist to 10°, head exactly.

| | Gothic | n0 "calm" | nl "leaning" | c5 "lay-up" |
|---|---|---|---|---|
| sample | — | common № 0 | same + `run_style.py`: slope +5°, pelvis −2 cm | confident № 5 |
| steps in a minute/step | 130 / 0,66 m | 112 / 0,76 m | 112 / 0,76 m | 118 / 0,73 m |
| hull-tilt pole-on | +2,0° | +2,2° | +7,1° | −2,0° |
| pelvis against rack, medium | −2,4 cm | −2,3 cm | −4,3 cm | −2,2 cm |
| pelvic swing | 4,7° | 6,0° (layer 0,65) | 6,0° | 5,1° |
| leg-to-head | 23 cm | 14 cm | 14 cm | 31 cm |
| back-and-forth | 36° / 6° | 20° / 22° | 17° / 24° | 31° / 9° |
| elbow | 29–58° | 19–45° | 19–45° | 27–55° |
| knee: staging/support | 14° / 22° | 1° / 17° | 24° / 30° | 10° / 30° |

- **n0** — walking of a living person on all numbers; the photo reads like a passer-by.
- **nl** — the same step with posture in the spirit of the chosen V2 run: body forward, pelvis below; leg is placed on the bent knee.
- **c5** — the closest to Gothic character: legs wide, shoulders untwisted, arms from the body, shoulder walking backwards. The head, which is thrown back on 18°, is leveled.

**In game** ( `walk.bench` test bench from sample folder, Mac, one assembly; base - your running set, content `hero-start2-a` and `hero-walk-*`): walking from the 4 rack with and stopping - side, back three quarters, legs large.

| | Gothic | n0 | nl | c5 |
|---|---|---|---|---|
| average speed per take, cm/s | 101 | 101 | 101 | 101 |
| foot on support, p90 / max, cm | 0,0 / 0,1 | 0,0 / 0,1 | 0,0 / 0,1 | 0,0 / 0,1 |
| jumping posture on transitions, max, cm | 20,8 | 20,5 | 17,6 | 18,3 |

Start and stop walking in all four - from Gothic, so the entrance to your loop and exit from it do not fit in the pose; transitions - after choosing a loop. Video "Gothic | calm | with tilt | in the folder" - `walk-candidates.mp4`, sent to the user 2026-11-10. The choice is his.

### Knees twitch: two levels

User on the roller: knees when walking twitch. Skeletons two: clips and play live on the skeleton Gothic `BIP01`; the new body of the hero has its own drawing skeleton (`HUM_RIG_MPFB`, other proportions), which each frame goes for `BIP01`, and the legs decide anew - to the same feet, with the pelvis lifting under its bone lengths ([sketch-sheet](../../engine/2026-11-modern-skeleton/README.md)). The new body is only in the test content, which is filmed rollers; in the game, the hero is still on the body Gothic.

Measurement – Knee jump between frames (second difference of knee position relative to root, `kneejerk.py` and `rigjerk.py` in sample folder):

| | walk Gothic | n0 | nl (roller-side) | nl2 | nl3 | c5 | run V2 |
|---|---|---|---|---|---|---|---|
| clip on `BIP01`, see | 5,0 / 9,9 | 4,7 / 6,4 | **18,2 / 19,3** | 2,6 / 2,9 | 4,8 / 6,2 | 3,1 / 1,9 | 4,3 / 4,4 |
| drawing skeleton, see | 5,9 / 10,7 | 9,4 / 9,1 | **17,2 / 23,4** | 10,4 / 5,3 | 9,3 / 8,8 | 5,4 / 8,3 | 11,0 / 7,4 |
| knee fold on the skeleton of the drawing, the largest change per frame | 11° / 19° | 25° / 17° | 27° / 21° | 19° / 16° | 24° / 17° | 18° / 18° | 26° / 29° |
| pelvic lifting by the solver per cycle, cm | 1,1…5,8 | 1,5…8,1 | 1,9…8,8 | 1,9…8,9 | 1,5…8,1 | 1,4…6,4 | 0,8…9,2 |

- **The "Slope" (nl) video was broken by me.** The layer of posture lowered the pelvis at 2 cm, and at walking the leg is put on an almost straight knee (0,6°). The straight leg has no knee plane – it is separated from the "thigh-to-foot" line by millimeters randomly – and the solver bent it to where the noise showed: the knee jumped sideways on 18–19 cm in each production.  V2 has no straight leg, there is no straight leg. Corrected to `fix_layer.two_bone` (`guard`) and `run_style.py` (`--knee-guard`, 3 cm by default): the knee leads its own hip hinge at the straight leg. nl2 — same clip for protection; nl3 — tilt without lowering the pelvis, specimen legs intact. Lowering the pelvis while walking is generally expensive: 2 cm on the straight leg is the 24° of the knee bend.
- **The skeleton of the drawing adds its own.** The leg solver lifts the pelvis so that the knees bend like Gothic at our bone lengths, and this elevation goes inside the cycle at 5–8 cm; knee in the production comes to fully straight and changes to 17–25° per frame. This is the case with Gothic (11–19°) walking and running, but is most noticeable when walking naturally, where the foot is placed straight. Soft IK (`soft`) in the offline copy of the solver does not cure this: with 4–10 cm, the knee jumps stronger. Discussion and editing - below.

### Knee back and heel support

User: "Yes, fix it". The analysis of personnel found two reasons, one on each skeleton.

**Clips: knee arched backwards.** The nodes of the thigh, knee and foot `BIP01` do not lie on the same line when the leg of the body is straight: the node of the foot stands behind the lower leg, and in the binding position - the straight leg of the mesh - the chain is bent at the knee on the knee 13,5°. The chain is straighter than this, the knee arched backwards.  Gothic clips hold it: 13,5–14° stand, 10° run, walking to 7° per frame. Our transfer (`retarget_soma.py`) puts the node of the foot where the ankle sample has; when the sample leg is straight, the target is out of reach and IK pulls the chain into a line.

| | walk Gothic | n0 | c5 | run V2 | pillar A2 | stop |
|---|---|---|---|---|---|---|
| chain-bending | 7,1° | **0,6°** | **0,4°** (right-handed) | 42,8° | 12,4° | 8,4° |
| cycle frames with knee back on our body | 1 from 24 | **8–10 from 33** | 8 from 31 | 0 | 0 | — |

In Kimodo walking, the knee was arched back on 10° quarter cycle: at the end of the transfer and at the leg setting. On the side frame sheet, you can see it on both bodies.  V2 and the stand it did not hurt: there is no straight leg.

- **`knee_floor.py`** — passage through the finished clip: the chain fold is not less than in the binding position, with a smooth approach behind the 6°. The foot holds the turn and moves to the hip along the leg line no more than at 0,6 cm. The fold is more 19,5° is not affected.
- After passage: fold not less than 13,8°, knee jump in the clip n0 4,7 / 6,4 → 3,8 / 3,3 cm c5 3,1 / 1,9 → 2,7 / 2,8 cm.
- The reason for the transfer remained: the passage must be placed on each new loop and the transition with a straight leg. Duty — [kaifaty/GothicAI#1166](https://github.com/kaifaty/GothicAI/issues/1166).

**Skeleton of a new body: the pelvis fell at every step.** Our foot on 9 cm shorter than the foot Gothic, and stood the ball on her ball. The leg tipped over through another point, the pelvis during the reference period popped up at 8 cm and fell in three frames. Made in engine (`root.heel`): foot stands heel on heel Gothic, pelvic lift is remembered between frames, knee on the ground is not straighter than in the clip ([detail](../../engine/2026-11-modern-skeleton/README.md#heel-2026-11-10)).

|  n0 walking on a new body | was | became |
|---|---|---|
| pelvic lifting by the solver per cycle, cm | 1,5…8,1 | 3,5…5,0 |
| pelvic jerk (second height difference), see; clip 0,6 | 3,2 | 0,6 |
| knee jump, see; clip 3,8 / 3,3 | 7,9 / 9,5 | 6,2 / 3,9 |
| knee vs. clip, worst shot | +23,5° | +4,3° |

**In game** ( `gait.bench` test bench from sample folder, Mac, one build:)walking and running side, back and legs large on two sets content – "was" (n0 clip, heelless solver: `"heel": false`) and "became" (n0 after `knee_floor.py`, heel-decisor). Speed (101 and 156 cm/s) and stop contact (p90 0,0 cm) are the same. The report of the test bench on "was" finds in each double of walking the event "knee bends in the wrong direction that in animation" (83° on three frames), it is not on "became". Video "Was | Became" - `legs-before-after.mp4`, sent to the user 2026-11-10; his eye decides.

Not checked: the engine solver and offline copy are not checked number to number the game (does not measure the pose of the skeleton drawing); jump, staircase, fight and NPC with the new solver in the game are not removed – only an offline audit.

Video user (2026-11-10): "The knees seem normal now, but walking still looks a little weird". Knees accepted; what is strange about walking, not named. There was one candidate in the video — n0.

**Candidates re-shooted** on the corrected clips and the new solver (test bench `walk.bench`, Mac, one build): Gothic, n0 "calm", pelvic inclination without lowering (nl3) "tilt", c5 "razkolka".

| | Gothic | n0 | nl3 | c5 |
|---|---|---|---|---|
| average speed per take, cm/s | 101 | 101 | 101 | 101 |
| foot on support, p90 / max, cm | 0,0 / 0,1 | 0,0 / 0,1 | 0,0 / 0,1 | 0,0 / 0,1 |
| jumping posture on transitions, max, cm | 20,8 | 20,5 | 20,5 | 18,3 |

Video of `walk-candidates-2.mp4` (`anim/2026-11-10-walk/refilm`) sent to the user 2026-11-10. My observations from the frame sheets, not checked by his eye: in n0 and nl3, the back of the feet are placed almost in the same line and the hands go close to the body (legs apart 14 cm against 23 in Gothic, the shoulder goes forward and backward evenly);  c5 legs are wider (31 cm), arms from the body, shoulder goes backward - in silhouette it is closest to walking Gothic. The choice and words about what is strange are for the user.

### Walking rejected: how the heroes of other games walk

The user on the second video (2026-11-10): "None likes, offered"to see how the walking of the main characters in other games, for example in The "Witcher". This is the second rejected circle of walking: then - the study, not selection.

**Amendment to the roller `walk-candidates-2.mp4`:**  c5 candidate in it stood without a layer of edits (23° wrist, head tilted back on 18°) - when assembling the clip with the corrected knee, I took a loop to the layer. In the first video, c5 was with a layer. n0 and nl3 in both rollers with layer.

**How others did** (open-source; about the very walk of the studio almost do not write, the speed and pace of walking of any hero is not published):
- **Geralt, The "Witcher 3".** Mocap of one stuntman - Maciej Kwiatkovsky - for all three games; recording is in short pieces (step, pose), animators cut them, speed up and sew them together ([gamepressure](https://www.gamepressure.com/editorials/there-would-be-no-geralt-without-him-maciej-kwiatkowski-on-the-ar/z177c), [gamingbible](https://www.gamingbible.com/features/the-witcher-3-mocap-team-alpha-7-interview-438953-20250528)). The set of movements was replaced a few months before the release. The usual move is a jock; step is included separately.
- **altaïr, AC1.** The choreographer put the walk and wrote it down himself; the idea is an eagle: hands are pulled back, head forward, "nobody walks like that," fine-tuning with their hands ([Ubisoft](https://news.ubisoft.com/en-us/article/34p0AE9BiBlHg1w300ZfS8/bringing-emotion-into-action-a-history-of-animation-at-ubisoft)).
- **Arthur, RDR2.** Complete capture of one actor's play ("Arthur walks like me"), the movement model sacrifices responsiveness for the sake of the view ([Cartoon Brew](https://www.cartoonbrew.com/educational/an-analysis-of-animation-systems-in-red-dead-redemption-2-166968.html)).
- **Kratos (2018), Jin (Ghost of Tsushima), Souls.** Mocap stuntmen and martial arts masters, then processing under character: Kratos’s raw mocap "did not go" to the body, Jin’s movement was exaggerated under historical cinema.
- **remake Gothic.** Main reference point — RDR2; after the survey, the movement of the hero made faster and more responsive ([pcgamesn](https://www.pcgamesn.com/gothic/remake-demo-improvements)).

General: the hero's gait is played everywhere by one selected person with a character, and it is finalized with hands. We have a base, a generator that gives you an average passer-by.

**What makes a walk weighty** (animation textbooks and measurements):
- hands are removed from the body and the body is noticeable, but slightly swings sideways: in the measurement on 52 men, the shoulder withdrawal is the main sign of a "strong" gait (10,9 ± 3,7°), the body swinging sideways is 14,6 mm, from 5 to 26 ([research 2025](https://pmc.ncbi.nlm.nih.gov/articles/PMC12480651/));
- shoulder movement reads like male, hip movement reads like female movement; shoulders against hips ([Psychological Science](https://www.psychologicalscience.org/journals/psychological-science/j.1467-9280.2005.01633.x/));
- legs apart and more up and down - man, steps in one line - woman or model; weight is the rise and fall of masses. (– Williams, "Animator’s Set");
- pace: 120 steps per minute – normal step, 100 – measured, 90 – walking;  30 frames are 15, 18 and 20 frames a step further ([theodore](https://theodox.github.io/pages/pub/one_foot_in_front)).

**Our candidates for these signs** (`walk_cues.py` in the `own-animations` skill, one loop per `BIP01`):

| | Gothic | Gothic, female | n0 | nl3 | c5 |
|---|---|---|---|---|---|
| steps in a minute / frames in a step | 130 / 13,8 | 97 / 18,6 | 112 / 16,0 | 112 / 16,0 | 118 / 15,2 |
| legs apart, cm | 23,0 | 2,4 | 13,9 | 13,9 | 30,9 |
| hand body-like, ° | 10,9 | 8,7 | 19,7 | 19,7 | 26,0 |
| pelvis goes sideways per cycle, mm | 15 | 21 | **51** | **51** | **67** |
| body goes sideways, mm | 15 | 20 | **55** | **55** | **86** |
| pelvic up and down, cm | 5,3 | 2,4 | 5,9 | 5,9 | 5,0 |
| hip/shoulder turn, ° | 13,8 / 19,0 | 4,5 / 6,1 | **4,8** / 13,8 | 4,7 / 13,9 | 9,1 / 19,0 |
| shoulders against hips (−1 - fully) | −1,00 | +0,78 | −0,77 | −0,76 | −0,47 |

- Walking Gothic falls into a "strong" gait on both measured signs: the hand from the 10,9° body, the body goes sideways on 15 mm, the shoulders are strictly against the hips.
- Our candidates have a body that goes from side to side on 5–9 cm – 3,5–6 times more than Gothic and twice to three times the upper limit of measurement in humans. This is a once-in-a-cycle swing, not a curvature of the path (first harmonic 27 and 37 mm vs. 5,6 y Gothic).
- The hips of n0 almost do not turn (4,8° vs. 13,8°): one leg makes a step, the pelvis goes sideways instead of turning.
- My guesses on the frame sheets ("hands close to the body") of the number did not confirm: the candidates' hands are withdrawn more strongly than those of the candidates Gothic.

These are candidates for "strange", not an established reason: what exactly does not like, the user did not name.

**Footage from the games themselves is not taken off.** The browser panel in the application was closed (screenshot from the hidden panel is not done), and a separate Chrome without a YouTube window gives only the beginning of the video; I didn't get around it. Videos to watch: [geralt's pace](https://www.youtube.com/watch?v=B4OIbdSdaRE), [walk through Novigrad](https://www.youtube.com/watch?v=kj2cvC-1SG8), [Arthur at Saint-Denis](https://www.youtube.com/watch?v=wPjw1PMQK8c), [gait AC from the first part](https://www.youtube.com/watch?v=PNiWPfnk_tA), [Kratos: Stand and step](https://www.youtube.com/watch?v=AnN1CRECFEU), [Elden Ring weaponless](https://www.youtube.com/watch?v=PVVQSZ6Lk44). Links are selected by title, not viewed.

**Where to get a walk with character.** Free set 100STYLE: live actor recordings 100 walking and running styles, including Proud, Strutting, Heavyset, WideLegs, SwingShoulders; BVH, 60 frame-of-second;  CC BY 4.0 license – you can play with the authors ([page](https://www.ianxmason.com/100style/), [Zenodo](https://zenodo.org/records/8127870), 1,5 GB). Other style sets are closed to play (Bandai Namco is non-commercial, LAFAN1 is non-derivative, AMASS is research only);  Mixamo cannot share source files.

**Proposed objective** (before the user's eye confirms the reference):
-  100–110 pace of steps per minute at the same speed or slightly slower, the step is longer;
- legs apart 18–25 cm;
- pelvis and body go sideways no more than 20–25 mm, hips turn to 10–14°, shoulders against them;
- hands from the body on 10–15°, the shoulder goes mainly backwards, like the Gothic;
- pelvic movement up and down 5–6 cm, clearly lower point on the stage.

**Approach:** the base is a recording of a live walk from 100STYLEtransferred to `BIP01` (needs transfer BVH → `BIP01`; now there's only a Kimodo)skeleton transfer, or Kimodo samples with swing and pelvic rotation editing layer; acceptance – a video in the game next to the Gothic walk and the reference that the user will call.

### Walking from live actor recordings

User (2026-11-10): "Yes, try" - take the walking base from the set 100STYLE.

**Set.**  1,5 GB archive (checksum verified) is deposited in storage, `anim/100style`. One actor, 100 styles; everyone has walking and running forward, backward and sideways, stand, transitions. BVH, 60 frames per second, skeleton Xsens from 23 joints, resting posture - T, centimeters.  CC BY 4.0: Video that gets into the game requires a line about the authors (Ian Mason, Sebastian Starke, Taku Komura).

**What's in the notes:**
- The actor walks on the platform 3,5 × 4,5 m circles: rotation 30° per second on the median, there are almost no straight segments. Translation straightens the path (`bvh_to_soma.py --straighten 2.5`): each frame is viewed from its place and course on a path smoothed in two steps, and placed on a straight line. The most difficult segments are the (1–5° per second of most styles).
- The actor walks slowly: 0,76–1,14 m/s, 84–97 steps per minute, step 50–72 cm. At Gothic (1,43 m/s), the pace of most styles comes out 140–170 steps per minute - a hustle and bustle. Quick styles (Rushed, Angry) do not give even segments.
- On a slow step, a live person swings sideways on a 35–90 mm into the pelvis. So, the Kimodo (51–67 mm) candidate swing is not a generator error;  Gothic is intentionally small (15 mm). My guess from the last section that it is the swing that is "strange" is not supported by this.
- The hips and shoulders of the actor at this speed turn almost together, and not towards the other side, as in the case of the actor Gothic.
- The knee is arched backwards (1–5° chain fold): this property of our transfer ([kaifaty/GothicAI#1166](https://github.com/kaifaty/GothicAI/issues/1166)), `knee_floor.py` removes it.

**Candidates.** Way: `bvh_to_soma.py` → `retarget_soma.py --src-fps 60` → `loop_cycle.py` → `knee_floor.py --loop` → Layer (`wrist` to 10°; the "heavy" shoulders are brought to the body 14°). The pace is raised by no more than a quarter, so the three candidates have a slower speed than the other candidates Gothic.

| | Gothic | 1 proud (Proud) | 2 common (Neutral) | 3 heavy (Heavyset) | 4 lay-up (Strutting) |
|---|---|---|---|---|---|
| style-setting | — | straight back, arms as on a march, but weaker | walk-walk | jock, tight hands | with a sliding, body a little back, hands free |
| the speed of the actor in the game, cm / s | 143 | 114 → 143 | 89 → 110 | 95 → 115 | 76 → 95 |
| steps per minute for the actor in the game | 130 | 97 → 119 | 90 → 112 | 92 → 111 | 90 → 114 |
| step | 66 | 72 | 59 | 62 | 50 |
| legs apart, cm | 23,0 | 13,4 | 14,6 | 17,3 | 21,3 |
| hand body-like, ° | 10,9 | 12,2 | 5,3 | 24,0 (was 38,0) | 9,0 |
| pelvis goes sideways, mm | 15 | 35 | 61 | 69 | 87 |
| pelvic up and down, cm | 5,3 | 5,4 | 2,9 | 3,5 | 2,6 |
| hip/shoulder turn, ° | 13,8 / 19,0 | 9,5 / 4,6 | 8,6 / 7,5 | 6,2 / 19,3 | 8,9 / 9,9 |
| verticality, ° | −2,6 | +1,5 | +2,6 | +3,1 | −1,2 |

**In game** (`walk.bench`, Mac, same build as Gothic): stop contact p90 / max 0,0 / 0,1 cm all junction of the posture on the transitions 15–17 cm (y Gothic 20,8). Start and stop - from Gothic. "Gothic | Proud | is the usual video | heavy | crippling" – `walk-actor.mp4`, sent to the user 2026-11-10; his eye decides.

Unchecked and undetected: footage from other games still undetected; the head of the "normal" and "heavy" tilted forward on 5–7° more strongly than that of Gothic – do not rule; no fingers in the notes, the brush is like Gothic; step speed below 1,43 m / s - the decision about the game, not about the clip, it was not taken; a line about the authors of the set in the game is not closed - you will need when the clip from the set enters the working content.

### Walking in key poses Gothic

User on the video of a live actor (2026-11-10): all the gaits, except the original, look strange - the "proud" raises his fists and shakes them like a tin soldier; "ordinary" goes with his hands down, as if at attention; "heavy" - "like a shit in my pants"; "the tin" soldier is also a tin soldier.

**I've stopped by those words** (hands and knee of the support leg per cycle):

| | Gothic | proud | common | heavy | lay-up |
|---|---|---|---|---|---|
| elbow-flexion, ° | 31–58 | 1–83 | 1–15 | 46–60 | 0–20 |
| shoulder-back, ° | 1 / 38 | 4 / 13 | 16 / 2 | −3 / 25 | 22 / 10 |
| hand forward-back/up-down, cm | 43 / 8 | 35 / 25 | 23 / 6 | 18 / 5 | 35 / 16 |
| leg-knee, ° | 7 → 32 | 14 → 24 | 15 → 18 | 14 → 22 | 14 → 21 |

Walking Gothic - exaggerated game gait: the elbow is always bent, the hand walks only backwards, the hand goes far and flat, the knee takes weight. Set styles 100STYLE Exercise, each exaggerates one trait; it was in the descriptions, showing them as candidates for the hero's gait was my mistake. The general conclusion of the three circles: the source of movement changed, and I like the original pose.

**User decision (2026-11-10):** new walking to generate Kimodo on key walking positions Gothic; run again; step.

**Approach** (`loop_keys.py`):  `S_WALKL` loop is timed at 30 frames per second – a posture recording, the t frame of which is a pose at the moment t / 30 s Keys Kimodo - full body postures with a root place in the path of the loop, equally in the cycle from the setting of the left leg: 2 per cycle (both productions), 4 (both carryovers), 8. Q: "A man walks forward.," by 8 samples; length – how many cycles are placed in the 19 keys (6, 4 and 2 cycles). Next is the usual path; the loop period is known, so `loop_cycle.py --period 0.92` (Gothic walking raises the sock to 5 cm, and the period of height of the feet was not: five samples of eight loop cut incorrectly).

| | Gothic | 2 key (sample 6) | 4 key (sample 5) | 8 keys (sample 5) |
|---|---|---|---|---|
| steps per minute/step, see | 130 / 66 | 128 / 67 | 129 / 67 | 129 / 67 |
| legs apart, cm | 23,0 | 24,4 | 26,0 | 25,0 |
| hand body-like, ° | 10,9 | 13,2 | 10,7 | 10,9 |
| elbow-flexion, ° | 31–58 | 30–59 | 32–60 | 32–60 |
| shoulder-back, ° | 1 / 38 | 3 / 38 | 2 / 40 | 3 / 38 |
| hand forward-back/up-down, cm | 43 / 8 | 45 / 9 | 44 / 9 | 45 / 9 |
| pelvis goes sideways, mm | 15 | 63 | 17 | 15 |
| pelvic up and down, cm | 5,3 | 5,6 | 4,9 | 5,0 |
| hip/shoulder turn, ° | 13,8 / 19,0 | 15,3 / 20,4 | 14,5 / 18,8 | 14,1 / 19,6 |
| shoulder-thigh | −1,00 | −0,50 | −0,98 | −1,00 |
| pelvic swing (one thigh higher), ° | 4,7 | 6,5 | 8,7 | 5,5 |
| leg-knee, ° | 7 → 32 | 15 → 31 | 15 → 27 | 15 → 28 |
| joint from Gothic posture in the same phase, medium/worst, cm | 0 | 5,4 / 25 | 5,0 / 21 | 3,7 / 10 |

-  Gothic ’s posture and hands hold at any key density: this is something that neither the query in words nor the actor gave.
- With two keys, Kimodo draws the pelvis itself: the pelvis goes sideways on the 56–75 mm (all 8 samples), the shoulders go against the hips weaker. At four, it's 16–23 mm Gothic. At eight walking, the Gothic repeats with an accuracy of 3,7 cm.
- The knee of the supporting leg does not fall below 14–15°: `knee_floor.py` lifts it to the anchor posture;  Gothic, it comes to a frame 7°.
- Layer of edits not put: wrist 5–7°, head and tilt match with the Gothic.

**In game** (`walk.bench`, Mac, the same build as the Gothic)take: 101 cm/s per take and stop contact 0,0 / 0,1 cm in all; jump of posture on transitions - 25,0 cm for two keys (report noted exit from the loop to stop), 16,3 for four, 18,5 for eight, 20,8 for Gothic. Start and stop - from Gothic. Video "Gothic | two | keys four | eight" - `walk-keyed.mp4`, sent to the user 2026-11-10; his eye decides.

Unverified and not done: the request one and the sample density one – other words of the request and the rest of the 7 samples did not look with eyes; four keys the pelvis swings (one thigh above the other) on 8,7° vs 4,7° in Gothic - not rules; running in the same scheme has not started.

### Choosing a loop, sock and foot

User (2026-11-10): "2: four keys".  `k4_05` loop is put into working content (`S_WALKL`, 28 frames, 0,93 s). Two comments on it follow:
- "he pulls his socks as if he were walking in a stride";
- "the feet themselves somehow dangle ... as it falls through the surface,"and the question is: how to find such flaws automatically.

**Sock.** At the end of the transfer, Kimodo carries a straight leg farther and higher than Gothic, with the back of the foot, and holds it so 3–4 frame until staged. Layer editing: new type of `move` (stop shifts to vector, keeping the turn) and `rot` foot in the end-of-transfer window.

**Foot on the back.** After hitting the heel, the sock goes under the floor, then rises above it: the sole swings, Gothic lies. On the new body, this is not added: its skeleton holds the foot in 0,3–1,8 cm from the foot Gothic (`rig_audit.py`). Layer Editing: New kind of `tread` - while the foot is on the ground, the sock lies on the floor, in whichever direction the foot has to be (tilted the standing sole lies flat, the raised heel rolls through the sock).

| | Gothic | k4, chosen | post-edit |
|---|---|---|---|
| the sock above the floor at the end of the transfer, cm | 4,8 | 15,5 | 6,0 |
| foot up at the end of the transfer, ° | 7,3 | 27,6 | 11,1 |
| ankle ahead of pelvis, cm | 30–33 | 36–39 | 32–33 |
| foot-toe | 0,5 | 2,2 | 0,0 |
| the flooring of the floor, when the sole is laid, cm | 0,8 | 2,3 | 0,1 |
| sole sways, ° | 6,4 | 12,1 | 1,2 |

**Auto-finding faults** — `gait_defects.py` ( `own-animations`): 17 features loop or transition to `BIP01`, each with a limit and with the user words from which it is taken; the clip is printed next to the reference (loop Gothic). Checking on rejected candidates – it finds what the user called:

| | Gothic | k4 | post-edit | n0 (generator) | proud | common | heavy |
|---|---|---|---|---|---|---|---|
| the sock above the floor at the end of the transfer, see (up to 8) | 4,8 | **15,5** | 6,0 | **20,0** | **15,1** | **16,9** | **14,6** |
| sole swaying,° (to 6) | 6,4 | **12,1** | 1,2 | **26,7** | **10,5** | **8,1** | **6,7** |
| knee of the support leg will spring, ° (from 8) | 18,3 | 11,3 | 9,3 | 17,1 | **4,4** | **2,2** | **6,1** |
| lowest elbow fold, ° (from 10) | 30,9 | 31,6 | 31,6 | 19,2 | **1,3** | **1,4** | 46,3 |
| the hand goes up and down, cm (to 15) | 9,1 | 9,8 | 9,8 | 13,7 | **22,9** | 6,0 | 3,1 |
| knee back against the anchoring posture,° up (to 3) | 6,4 | 0,0 | 0,0 | **12,9** | 0,0 | 0,0 | 0,0 |

Other signs: a sock under the floor, the foot hangs above the ground, the foot rides and turns in support, the leg is taken out further than the setting and its hanging, knee jerk, joint jerk, loop seam. The habits of the benchmark itself (Gothic ’s knee per frame goes back to 6,4°) are printed marked, not hidden. This search is based on a skeleton clip Gothic; the new body outside the game is `rig_audit.py`. What is not: measuring the drawn skeleton in the game itself, on real earth - the test bench writes the contact of the feet and jumping poses on the skeleton Gothic.

### Start and stop step

Same keys: our rack at one end, frames of the new loop at the other (`wtrans1`, 9 moves over 8 samples start for 10 and 14 frames, stop from each leg for 12 and 18 frames, with and without intermediate Gothic transition posture).

- Intermediate posture Gothic :: with the start Gothic midway foot-stopping 11–14 um, without her, on 4–7. Samples taken without her.
- **Body comes to foot.** The supporting foot stands the whole clip, and its ends put it in different places from the root: the stop begins on the setting of the leg in the loop (stop in 34 cm in front of the pelvis), ends with a stand. Fixing at either end takes the foot away from the other pose at 10 cm. `trans_clip.py --plant` it moves the root path to this difference, smoothly in time, so that the speed at the joints remains the speed of the loop and the strut. From Here the Path of Clips: Geometry, Not Choice.
- Stopping from the right foot - mirror of the left, as at a run.
- Start start compression (`retime_clip.py`, like running) threw left foot at 27 cm per frame; removed. In the auto search added the sign "of joint jerk".

| | start Gothic | start | stop Gothic, left/right | left/right |
|---|---|---|---|---|
| length | 9 staff, 0,32 s | 10 staff, 0,33 s | 0,20 / 0,24 s | 0,83 / 0,83 s |
| root-path, see | 26 | 15 | 21 / 37 | 40 / 41 |
| root rises, with | — | — | 0,12 / 0,24 | 0,50 / 0,50 |
| position at the entrance against the neighbor, cm | 7,5 | 0,9 | 21,9 / 21,7 | 0,8 / 0,7 |
| position on the exit against the neighbor, cm | 15,1 | 0,8 | 6,7 / 6,7 | 0,9 / 1,0 |
| standing foot is coming, cm | 2,1 | 0,0 | 4,4 / 4,1 | 0,1 / 0,1 |

Stops packed with 65 (`SETTLE`) flag: control returns when root rises.

**In game** ( `hero-walk-startstop.bench`, Mac, one assembly, new)"body:" now - a loop after edits with Gothic transitions, "own" - with new ones.

| | Current | his |
|---|---|---|
| the greatest jump of the posture on the transitions, stop with the left, cm | 16,3 | 11,1 |
| same, stop on the right, cm | 19,4 | 14,6 |
| re-start via 0,5 s | 8,6 | 11,3 |
| stop contact p90 / max, cm | 0,0 / 0,1 | 0,0 / 0,0 |
| the "knee bends wrong" event on a short press | eat | no |

The right stop is taken by the engine (`T_WALKR_2_WALK` in the magazine). Casts: `walk-toe.mp4` (toe), `walk-sole.mp4` (stop), `walk-startstop.mp4` ("now | is") your own - sent to the user 2026-11-10; his eye decides.

The flaws I see myself are on the user’s decision:
1. **Start slower Gothic:** 15 cm for 0,33 s, root speed at the end of 125 cm/s vs. 143 in the loop.
2. **The knee will not be very strong at the start:** 3,5° against 24°  Gothic.
3. **Stop twice as long on the way:** 40 counter 21; NPC, the one that reached the point, will pass on 19 cm.
4. **The stop lasts 0,83 with**, root goes to 0,5 s;  Gothic — 0,2 s

**User decision (2026-11-10):** "Yes, leave" it, in response to the question of whether to put a loop with edits and your start of step and stop. No comments on the rollers and the four flaws above. In the working content (`~/.local/share/gothic-ai/content`) put `S_WALKL` with edits of the sock and foot `T_WALK_2_WALKL`, `T_WALKL_2_WALK`, `T_WALKR_2_WALK` (`content_pack.py`, files checked against collected bybytes; script records: start - flag 1, stops — 65). The `hero-walk-startstop.bench` run on the working content (Mac, body Gothic) gives the same numbers as the test root jumping of the position 11,1 cm at the stop from the left, 14,6 from the right, 11,3 at the restart, stop contact 0,0 / 0,0; the engine takes the right stop itself (`T_WALKR_2_WALK` in the magazine).

Not done: transition step   run; gun step, NPC and armor not removed;  Gothic key running not started.

Not done in the section as a whole: walking backwards and sideways, NPC and armor. Candidates for walking with a corrected knee (n0, c5, tilt without lowering the pelvis) lie in the `anim/2026-11-10-walk/knees/clips`.

Samples, loops, candidates and doubles are in storage, in `anim/2026-11-10-walk`.

## Running in key positions Gothic

2026-11-10. User solution ("Key Run"): running is done in the same way as walking, the key postures of the Gothic loop, the movement between them draws Kimodo.

### What's keyed

`S_RUNL` Gothic: 20 frames on 25 frames per second, cycle 0,76 s, path 262,5 cm, 345 cm/s, 158 steps per minute. In frames Kimodo cycle - 22,8 frame. " man runs forward"., 8 samples for density: `loop_keys.py --clip HUMANS-S_RUNL.MAN --id run --keys 2,4,8` and separately `--keys 6`. Loops - `loop_cycle.py --speed 345 --period 0.76`, then `knee_floor.py --loop`.

### Key density

Size on 8 samples; "now" - accepted run (S4 sample with posture V2).

| | Gothic | Current | 2 key | 4 key | 6 key | 8 key |
|---|---|---|---|---|---|---|
| pelvis goes up and down, cm | 8,9 | 7,9 | 15–17 | 15–21 | 7,6–9,2 | 7,3–8,7 |
| the bottom, the top, the top, (the top 97,7) | 91–100 | 86–93 | 84–104 | 86–106 | 90–101 | 90–99 |
| hip-thigh, ° | 4,8 | 6,8 | 12–19 | 6,7–9,1 | 5,5–7,0 | 5,1–5,9 |
| pelvic | 17–34 | 8–29 | 13–50 | 17–39 | 17–35 | 17–35 |
| from Gothic postures in the same phase, on average, cm | 0 | 18,4 | 9,0–11,9 | 4,4–5,0 | 2,0–2,7 | 1,9–2,6 |

- **4 keys jump twice as hard Gothic.** Keys are placed through 0,19 s; the bottom of the pelvis after staging and the top in flight remain to the generator, and it flies over both.
- **It's about the length of the gap, not what poses are keyed.** Check: the same 4 keys shifted to the tenth cycle – directly to the bottom and top of the Gothic pelvis – gave the same sweep, 15–18 cm. Shifting the keys to the tool didn't go.
- **6 keys - the smallest density that keeps the pelvic stroke Gothic.** Walking was 4: its cycle is longer (0,92 s), and the pelvis goes on 2–3 cm.

The numbers are 6 keys, sample `s6_04`.

### Sniffles

`gait_defects.py` run Gothic:

| | Gothic | Current | 6 key | post-edit |
|---|---|---|---|---|
| underfloor sock, cm | 0,0 | 0,0 | 3,1 | 0,5 |
| the foot is hanging above the ground in support, see | 1,0 | 4,4 | 0,8 | 0,8 |
| foot up before staging, ° | 2,6 | 32,0 | 6,3 | 6,3 |
| hand goes up and down, cm | 16,4 | 20,9 | 16,0 | 16,0 |

- All eight samples with 6 keys have their right foot socks pushed under the floor at 3,0–3,9 cm. Editing layer: `tread` right foot on five frames.
- **Auto search limits taken from walking.** On the run, "sock up before staging", "take out the leg", "hard knee" and "sew" also work on the Gothic run: heels cover, flight, foot strike at the loop seam. You can only read them against the standard; there is no set of limits to running.

### posture

The Gothic poses carry the posture of Gothic: the pelvis at the height of the rack, the body on the 0,8° forward from the rack, the elbows are bent on the top of the elbow 108–125°. Posture of running adopted by 2026-11-10 (V2), other. Therefore, there are two candidates: 6 keys as is and the same 6 keys with a posture layer `run_style.py --loop --drop 6 --lean 16 --elbow 23 --arm 8` (the layer numbers are selected as a result of the accepted run).

| | pillar | Gothic | Current | 6 key | 6 keys + running posture |
|---|---|---|---|---|---|
| pelvis, medium-sized cm | 97,7 | 96,5 | 89,6 | 95,5 | 89,5 |
| hull inclination, (° stand −3,5) | −3,5 | −2,9 | 12,5 | −2,7 | 12,8 |
| elbow-flexion, ° | 25 | 107–126 | 83–105 | 108–125 | 85–102 |
| pelvic | −7 | 17–34 | 8–29 | 17–34 | 6–23 |
| knee-staging/middle-support, ° | — | 33 / 44 | 48 / 71 | 29 / 45 | 52 / 62 |

### What Kimodo itself gives and what changes the transfer

(2026-11-11): How does the Kimodo itself move without the engine, and does it have any portability flaws.  `kimodo-raw-run` video: `s6_04` sample on Kimodo (`blender/soma_view.py`: sample joints and skinning of Kimodo, our pipeline is not) | the same frames after `retarget_soma.py` on the Gothic | body finished loop, unfolded in a stroke of the sample. Three types, normal speed and four times slower.

Numbers (`transfer_cues.py`, 69 frames; difference - with the permanent shift of two skeletons removed):

| | Kimodo | on `BIP01` | difference, average/highest |
|---|---|---|---|
| knee-bending, ° | 1–132 | 1–132 | 0,1–0,3 / 2,2 |
| elbow-flexion, ° | 108–126 | 108–126 | 0,0 / 0,0 |
| ankle height, cm | 9–75 | 12–79 | 0,1 / 0,2 |
| foot ahead of the pelvis, cm | −51…+23 | −55…+19 | 0,1 / 0,3 |
| pelvis | 11–28 | 17–34 | 0,6 / 1,3 |
| hull-tilt, ° | −8,7…+1,4 | −8,4…+2,2 | 0,6 / 0,8 |
| **height of sock, cm** | **1,8–70** | **−2,5…70** | **2,3 / 4,4** |

- **Transfer repeats motion Kimodo:** the angles and places of the joints coincide within a degree and a centimeter.
- **The sock under the floor on repulsion is our transfer, not our transfer Kimodo.**  Kimodo socks below 1,8 cm do not fall;  `BIP01` sock node goes on 2,5 cm under the floor: the Gothic foot is longer and bent differently in the sock. This is the fault that `gait_defects.py` found and that rules `tread`.
- **Straight leg Kimodo - knee back on `BIP01`** (chain-flexion 0,6° with 13,5° in the binding)position: known transfer debt (#1166), it's closed `knee_floor.py`; loop-off 13,9°.
- **Finished loop - one cycle of the sample.** The sample on three cycles goes pelvis on 12 cm, the cycle taken - on 8; the differences between the loop and the sample in other cycles (knee to 14°) are the differences between the cycles, not the changes.

What the video does not show: the step "skeleton Gothic → painted body" in the game itself (skeleton of a new body and a stop engine solver) – it is visible only in the video clips from the game.

###  Kimodo test to get new skeleton

(2026-11-11): Why are the new animations going with a chain of "Kimodo → Gothic skeleton → skeleton of a new"body, rather than a new skeleton, since the engine holds both of them. The engine draws a new body on its skeleton, but takes the pose only from the pose Gothic; he can't lose the clip on the new skeleton (step 5 [skeleton-plane](../../engine/2026-11-modern-skeleton/README.md#plan-for-optional-1--2)). Before touching the engine, a test is out of the game: the same `s6_04` pattern on the new body in two ways (`scripts/content/hero_body/rig_direct.py`).

- **Through Gothic:**  `retarget_soma.py` + `knee_floor.py` recording on `BIP01`, then engine calculation (`rig_solve.py`, v5 legs, twisted bones).
- **Directly:** the rotations of the Kimodo joints are placed on the bones of the new skeleton by the same rule as `retarget_soma.py` puts them on `BIP01` (turning from the T-pose SOMA, the bone is twisted by the shortest arc to the direction of the bone SOMA). The length of their bones; the pelvis stands on the hip joints SOMA and is raised by the difference in leg length (7,1 cm); leg-deciding SOMA; the scale of the path is the same as the path through Gothic. Fist and twisted bones - as in the way through Gothic.

Against the joints of the Kimodo (69 frames; difference - average/major, permanent skeleton shift removed):

| | Kimodo | via Gothic | directly | via Gothic: Difference | directly |
|---|---|---|---|---|---|
| knee-bending, ° | 1–132 | 8–122 | 13–131 | 10 / 11 | 2–3 / 13 |
| ankle height, cm | 9–75 | 8–73 | 7–73 | 1,5 / 3,4 | 0,1 / 0,2 |
| height of sock, cm | 2–70 | −0,5…69 | −0,5…68 | 1,5 / 3,3 | 0,2 / 0,5 |
| foot ahead of the pelvis, cm | −51…+23 | −59…+26 | −56…+18 | 3,3 / 8,2 | 0,1 / 0,2 |
| the hand above the pelvis and ahead of it, see | | | | 1,0 / 3,8 | 0,5 / 1,4 |
| elbow fold, tilt of body | | | | 0,0–0,1 | 0,0–0,1 |

- **Knee through Gothic bent to 10° less than Kimodo, throughout the cycle.** The reason is the same as the knee back: the `BIP01` chain is bent to 13,5° when the body leg is straight. The transfer copies the angle of Kimodo to the corner of the chain, and the body foot gets it minus this fold; `knee_floor.py` only the right end rules. This is common to all Kimodo clips, not just running.
- **The straight knee is different only where the Kimodo leg is straight and tilted** (to 13°): the leg of the new skeleton is longer, and at the same place of the foot it lacks 0,6 cm to a straight line.
- **The feet are directly located where they are Kimodo** (0,1–0,5 cm); through Gothic - in 1,5–3 cm, sock to 8 cm further from the pelvis.
- **The top of the body is the same:** spine and head coincide up to a millimeter, hands diverge on 1 cm (up to 4): through Gothic the clavicle leads the rule of the engine, directly - the collarbone Kimodo.
- Two paths between each other: the foot relative to the pelvis differs by 6–8 cm (up to 11), the pelvis through Gothic to 2–4 cm above.
- ** Kimodo fingers don't move:** in the sample, the brush is relaxed and the same in all frames. "The Gothic skeleton argument doesn't let fingers" pass for Kimodo doesn't work.

 `kimodo-direct-probe`: "Kimodo, his | body new body through the Gothic | skeleton new body directly", side, front side and leg large, normal speed and four times slower; sent to the user 2026-11-11. On the general views, the difference is difficult to see, on the legs it is large; decides.

What the trial doesn't show: the game. There is no straight-line setting of feet on the slope, no look, no tilt - in the game they rule the pose Gothic. And the video on `BIP01` is still needed: for logic and for bodies and armor Gothic.

### In game

 `hero-run-loop.bench`, Mac, one build, new body, six content roots Gothic, now, 2, 4, 6 keys, 6 keys with running posture. Stop contact p90 / max — 0,0 / 0,1 cm in all. Pose jumps (13–15 cm) give a start and stop: they are cut under the current loop. Doubles with 2 and 4 keys removed as generated, without layer of edits.

The videos are sent to the 2026-11-11: `run-carriage` ("Gothic | now | 6 keys  Gothic | 6 key posture running posture") and `run-keys` ("Gothic | 2 | 4 | 6 keys"); his eye decides. Materials - in storage, `anim/2026-11-10-run-keyed`.

Not done: the game's previous run; start and stop under a new loop; step-step; running with weapons, NPC and armor.

### Blockage, rocking and slouching

2026-11-11, user about running on keys (clip `kimodo-direct-probe`, can be seen on the body of Kimodo): "on the left foot step it falls heavily", strongly swings, "deviation backwards, and leaning forward", "strongly the shoulders are concave inside the chest, as if very strongly slouching". I asked if Kimodo is our request and if it could be corrected. Answer "Rule the Running" (2026-11-12) - on the three edits proposed by measurements below.

Measurements - line "pelvis → neck", hips, collarbone; shoulder angle - shoulder joint in front of the clavicle root in front of the body:

| | run Gothic | pillar Gothic | 6 keys, 8 samples | free Kimodo, 3 query run |
|---|---|---|---|---|
| back-and-forth, ° | 10,3 | 1,8 | 10,3 ± 0,2 | 23–27 |
| hips: left/right step slope, ° | −2,2 / +1,3 | — | −2,2 / +2,1 | −1,2…−2,1 / +1,5…+2,5 |
| pelvis below the middle on the left / right step, cm | 5,3 / 3,0 | — | 7,2 / 5,2 | 6,7–7,5 / 5,0–6,1 |
| shoulder forward, left/right, ° | 20,6 / −4,6 | 9,8 / 9,8 | 20,1 / −4,3 (body-on Kimodo) | −11…−16 / −16…−21 |

- **It's not Kimodo, it's not a query, it's a run Gothic.** The Gothic body reclines to −8,3° and tilts to +2,1° once per cycle. So, one step he goes backwards, the other forwards. The pelvis on the left step sits on 2,3 cm deeper, the chest is unfolded: the left shoulder in front of 20,6°, the right behind on the left shoulder 4,6°. Six keys per cycle copy this unchanged.
- **Slouching on the body Kimodo - transfer.** The transfer copies the direction of the bones, and the shoulders of the skeletons and at rest stand differently. The Gothic strut has the shoulder joint on 9,3° ahead of the collarbone root.  Kimodo has 32 free racks it is on 14,6° behind (left 16,6°, right 12,5°; corns SOMA).  MPFB in the anchor position - on 2° behind.  Gothic poses put Kimodo shoulders on 24° ahead of his rest, and he drew a man with his shoulders reduced. The back path took the shoulders of his free running back: the accepted run of −13° and −16° vs. 9,8° strut.

#### Shoulders from rest to rest

- **Transfer Kimodo ↔ `BIP01`** (`retarget_soma.py`, default 2026-11-12). The clavicle turns in the chest frame for the difference of chambers, there and back. The shoulder bone keeps its direction in the world, so only the shoulder joint moves.  Gothic rest is taken from `S_RUN`, Kimodo from 32 racks (`CLAVICLE_AT_EASE`). Test: the Gothic rack in SOMA puts the collarbone to rest Kimodo, and the round trip returns the rack with an accuracy of up to a centimeter. `--clavicles copy` returns. The move made earlier, when reworked, will give other shoulders.
- **Render-skeleton** (`mpfb_write.py`, `CLAVICLES=at-ease`). `align` single: in the binding position Gothic clavicle MPFB lies as modeled, and the turn from it is taken from the Gothic. In the rig table, only two clavicles change 16,6°. This edit applies to all movements of the new body, not only running, so it shows a separate video "was | became" in the test environment, walking, running, "joy" and impact.

#### Steps reflected in each other

`loop_keys.py --symmetric`: the key loop is averaged with its mirror shifted by half a cycle. The right step becomes the mirror of the left. The swing back and forth was once a cycle, so the average extinguishes it almost entirely. A separate weakening of the swing offered to the user by the third edit, after that, nothing is given (0,9° → 0,3°), and it did not go into the tool.

In key positions up (to Kimodo):

| | run Gothic | keys as | `--symmetric` |
|---|---|---|---|
| back-and-forth, ° | 10,3 | 10,3 | 0,9 |
| shoulder forward, left/right, ° | 20,6 / −4,6 | 20,4 / −4,5 | 7,8 / 8,1 |
| left-handed, ° | −2,2 / +1,3 | −2,3 / +1,3 | −1,8 / +1,9 |
| pelvis goes up and down, cm | 8,8 | 8,1 | 7,8 |

#### Samples

Kimodo, 6 keys to the cycle, 8 samples, request the previous.  `runa` set – mirror and shoulders from rest to rest, control `runc` – only shoulders. Loops - `loop_cycle.py --speed 345 --period 0.76`, then `knee_floor.py --loop`.

| | run Gothic | former `s6` | `runc`, 8 | `runa`, 8 |
|---|---|---|---|---|
| back-and-forth, ° | 10,3 | 10,5 | 10,7–10,8 | 0,9–1,3 |
| shoulder forward, left/right, ° | 20,6 / −4,6 | 20,7 / −4,9 | 20,2…20,9 / −4,4…−4,9 | 7,4…7,9 / 7,8…8,5 |
| pelvis up and down, cm | 8,8 | 8,0 | 8,1–8,6 | 7,4–8,3 |
| price of the `loop_cycle.py` seam, cm | — | — | 3,0–3,9 | 3,6–4,9 |

- **On `BIP01`, shoulders from rest to rest do not change anything** (`runc` ≈ `s6`). The keys and the sample are transferred back and forth by the same rule. The edit changes what Kimodo sees and draws, and the Kimodo body on rollers. In the game, the shoulders are set by the render skeleton.
- Take a sample of `runa_k6_00`: seam on `gait_defects.py` 1,2 cm, the foot does not slide or swing. Like the previous samples, the sock on the repulsion goes under the floor - here on 2,1 cm on the left leg.  `tread` editing of both legs: 1–7 frames and 12–18. She does not move her ankles and pelvis (0,0 cm), her socks - up to 3,4 cm. The counter "take-out leg" after it grew from 18 to 38 cm: the boundary of the support, which he is looking for on the sock, shifted, the movement of the ankle is the same.
- Candidates: `a` – this loop with posture Gothic, `ac` – it is the same with a layer of running posture (`run_style.py --loop --drop 6 --lean 16 --elbow 23 --arm 8`, as in the former `s6c`).

#### In game

Mac,  worktree build, content roots – copies of working content 2026-11-12 (`content-tests/hero-run3-*`):
- `now` — how;
- `ease` — resting body shoulders (`body_install.py --models-only` records with `CLAVICLES=at-ease`);
- `a`, `ac` — `ease` looped.

Stands: `hero-run-loop.bench` on `now`, `a`, `ac`, `hero-body-naked.bench` on `now` and `ease`. Render skeleton loads in all takes. Stop contact p90 / max — 0,0 / 0,1 cm. Running position jump – 12,6–13,2 cm at new loops against 13,5–13,9 at current; it is given by the start and stops cut under the current loop. On the stop frames of "shoulders now | from rest" the shoulders are opened and pulled back, behind a wider back; no skin ruptures visible.

Videos sent to the user 2026-11-12:
- `run-fix` — " | is new, Gothic | posture is new, running"posture is new: side, back, front, legs slow;
- `shoulders` — "shoulders now | from rest:"walking, running back, joy, kick, plus a sheet of stop frames.

** 2026-11-12 user "choice: Running posture + shoulders".** Workable content on Mac is delivered:
-  `ac` loop as `S_RUNL` (`final-pack-ac.json`, `content_pack.py`);
- rig table with resting shoulders (`body_install.py --models-only` records `staged-ease`; byte-byte model of the body).

The former `models.json`, `render-rigs.json`, `HUMANS.MSB` and `S_RUNL` are all in the `before-install/`. Recoil - copy them back to the `models/`. The start and stops of the run then remained the same, cut under the previous loop; new — [below](#start-and-stop-under-the-new-loop).

Materials - on storage, `anim/2026-11-12-run-fix`: keys `a/`, `c/`, `gen/` samples, `knee/` loops, `fix/`,  `cand/` candidates, body recording with new `staged-ease/` shoulders, `film/` doubles and rollers, measurement scripts `tools/`.

Not done at the time: start and stop under a new loop (made below), transition step   run. Step, stand and fight were not remade – they get new shoulders of the body only through the render skeleton.

### Start and stop under the new loop

2026-11-12, "Yeah, kick-offs and stops". Same recipe as [step 3](#pilot-step-3-start-and-stop-running): Kimodo keys - its rack at one end, frames of a new loop (`a`, Gothic posture) at the other, tight root path with acceleration or braking. 8  8 course of samples:
- start for 10 and 12 frames from the field and for 12 and 14 frames with a starting speed of 35 % run ("v");
- stops from left and right foot, braking for 8 and 12 frames.

Clips – `trans_clip.py --plant`, then `knee_floor.py` (knee back 13° → 0) and `run_style.py` with loop numbers `ac` (6/16/23/8;  `--w 0:0,4:1,11:1 --wdrop 0:0,3:0,10:1,11:1 --bump 5,5,2` start, stops `--w 0:1,10:0,25:0 --bump 5,5,-14`).

- **Start `start_12v` № 0**: 12 personnel, 0,37 s, 85 cm. Touches immediately on 120–160 cm/s, as Gothic (111) and accepted start A. Kimodo it tilts the body to 8°, so the tilt bell in the layer is reduced from 10° to 2°: peak 25°, like start A (with 10° was 33°).
- **Stop on the right — `stop_r_8` № 2**: 26 frames, 45 cm, root slower than 35 cm/s with 0,30 s. Sock over floor, support foot rides on 1,4 cm.
- **Stopping with the left is her mirror.** The loop is symmetrical (`--symmetric`), so the stop mirror starts from the middle of the cycle with the frame 0.

| | now (under the old loop) | new |
|---|---|---|
| position at the junction with the loop `ac`, without playing, see | 28 | 0 |
| the way for the double "of the key 1,89 "c, cm | 655 | 657 |
| speed on the 6-m start frame, cm / s | 276 | 323 |
| the root rose after the release, with | 0,30 | 0,30 |
| jumping posture on transitions, (test bench, cm left/right/run again) | 12,8 / 17,0 / 14,9 | 18,6 / 16,9 / 24,0 |

**The surge of posture hasn't diminished** — this is the second difference of the joint, not the rupture of the posture: the posture at the junction coincides. In the middle of the loop, the sock of the fly leg still goes up (heel to the buttock), and the stop immediately puts the leg down; turning the sock gives you 16–19 cm. The loop itself on its turns - to 12 cm. Soft entrance (the first stop frames continue the loop and move into the clip, `tools/carry.py` to the storage) jump is not removed and not applied. 24 cm - take, where the key is released in phase 0,74, on the edge of the right stop selection. Such values are within the accepted clips and the Gothic (19 cm).

**Supplied** (user, 2026-11-12: "Bet:")start and both stops in working content on Mac (`content_pack.py`, package `pack-runss.json`; check-in `cmp`; start - flag 1, stops — 65). Previous records, index and script - in `before-install/`.  `hero-run-startstop.bench` run on working content coincided with breakdown.

Materials to storage, `anim/2026-11-12-run-startstop`: `tools/spec_run.py`,  `gen/`, `src/`, and `clip/`, `knee/`, `fin/`, `bench/` doubles, video `run-startstop2-s.mp4`.

Not done: transition step   run; NPC and the armor on the new clips is not removed; start and stop with weapons - from Gothic.

## Measurements Gothic

`gait.py` — base-slip:
- speed, pace, pace, step;
- pelvis sideways;
- turning the hip and shoulder lines;
- hand movement relative to the shoulder, elbow, knee;
- hull-tilt.

In the pilot, he will move to `scripts/content/anim/` as a common acceptance tool.

| clip | length | speed | path | note-book |
|---|---|---|---|---|
| `S_RUNL` | 0,76 s | 3,45 m/s | 2,62 m | steps on the 12 and 21 loop frames |
| `S_WALKL` | 0,92 s | 1,43 m/s | 1,32 m | |
| `S_SNEAKL` | 1,60 s | 0,79 m/s | 1,23 m | hull-tilt 35° |
| `T_RUN_2_RUNL` | 0,44 s | — | 1,13 m | start |
| `T_RUNL_2_RUN` | 0,24 s | — | 0,11 m | stop |
| `T_WALK_2_WALKL` | 0,32 s | — | 0,26 m | walk-off |
| `T_WALKL_2_WALK` | 0,20 s | — | 0,21 m | stop-walk |

## Sources

- Fukuchi, Fukuchi, Duarte. A public dataset of running biomechanics and the effects of running speed on lower extremity kinematics and kinetics. PeerJ 5:e3298, 2017 — [PMC5426356](https://pmc.ncbi.nlm.nih.gov/articles/PMC5426356/), table 4.
- Huthwelker and co-author. Reference values and functional descriptions of transverse plane spinal dynamics during gait. Human Movement Science 88, 2023 — [PDF](https://www.unimedizin-mainz.de/fileadmin/kliniken/physik_therapie/Dokumente/Praevention/IPTPR/Huthwelker_Reference_values_gait_HMS_2023.pdf), table 3.
- Orendurff and co-author. The effect of walking speed on center of mass displacement. J Rehabil Res Dev 41:829–834, 2004.
- Vertical vibrations of the body on the run: [ISBS, runners-up 3,5–4,9 m/s](https://ojs.ub.uni-konstanz.de/cpa/article/view/1308); economy at 6–8 cm — [master's-work, Humboldt](https://digitalcommons.humboldt.edu/etd/248).
- Body slope at 3,5 m/s: [LSBU, uneven running](https://researchportal.lsbu.ac.uk/en/publications/the-influence-of-sagittal-trunk-lean-on-uneven-running-mechanics/).
- Pelvis and chest: Bruijn and co-author. Coordination of leg swing, thorax rotations, and pelvis rotations during gait. Gait & Posture 27(3), 2008 — [PubMed 17669652](https://pubmed.ncbi.nlm.nih.gov/17669652).
- Lyra: [Epic, animation Lyra](https://www.unrealengine.com/ja/tech-blog/adapting-lyra-animation-to-your-ue5-game) — distance, distance, step adjustment, limit 15–20%.
- [Unreal Game Animation Sample](https://www.unrealengine.com/en-US/blog/game-animation-sample); [mocapet QS Motion Matching](https://quantumstage.gumroad.com/l/QS_Mocap_MotionMatching).
- Motion matching for Honor: [review GDC 2016](https://www.gamedeveloper.com/programming/most-inspiring-game-animation-tech-talks-of-2016), [CGWorld](https://cgworld.jp/feature/1604-gdc2016-03-2.html).
- Witcher 3, patch 1.07: [PC Gamer](https://www.pcgamer.com/the-witcher-3-patch-107-geralts-new-movement-mode-analyzed).
- Kimodo: [limitations and advice](https://research.nvidia.com/labs/sil/projects/kimodo/docs/key_concepts/limitations.html), [article](https://arxiv.org/abs/2603.15546).
- Signs of sex in motion: Mather, Murdoch. Gender discrimination in biological motion displays based on dynamic cues. Proc R Soc B 258, 1994 (Troje and others., J Vision 6(8):7, 2006, [PDF](https://www.ocf.berkeley.edu/~knakayama/wp-content/uploads/2019/03/139JournalofvisionTroje06.pdf)); Johnson, Tassinary. Perceiving sex directly and indirectly: meaning in motion and morphology. [Psychological Science 16(11), 2005](https://www.psychologicalscience.org/journals/psychological-science/j.1467-9280.2005.01633.x/).
- Running men and women: Xie and others. Sex-specific differences in biomechanics among runners: a systematic review with meta-analysis. [Front Physiol 13:994076, 2022](https://pmc.ncbi.nlm.nih.gov/articles/PMC9539551/), table 3.
- Step width on the run: Arellano, Kram. The effects of step width and arm swing on energetic cost and lateral balance during running. [J Biomech 44, 2011](https://grants.hhp.uh.edu/arellano/docs/J%20Biomech%202011%20Arellano.pdf).
