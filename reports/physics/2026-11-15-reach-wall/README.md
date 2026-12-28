# Hands to the wall and running stop: step research 3

2026-11-15. Note to step 3 [plan "Physical character"](../../../docs/physical-character-plan.md): the runner puts his hands in front of the wall, rests on it with his hands and stands up, rather than running in place. Here is a standard with numbers, other people's decisions, what the engine can do, how to do and how to accept; at the end - [done](#work-completed) with measurements.

## Summary

- **The reason.** The user did not take the 2 step view (2026-11-15): the tilt of the body on 12° for 0,3 with almost no visible running cycle under the running cycle. He was waiting for another: hands in front of the wall, focusing on it, stopping running. User's solution: do hands and stop running with one job.
- **Goal.** The hero runs up to the wall, a quarter of a second before the impact puts his free hands, palms stand on the wall, elbows bend under the body, legs stop. While the key is pressed, it stands, rest. Management doesn't change.
- ** 1: you can stop running only by sight.** The course of the hero is controlled by the animation itself: the running cycle carries a root shift, the controller accepts or cuts it. If you change the animation to the rack, the body will stop asking for the front and will not know that the path has cleared. Therefore, the animation of running remains logic, and the stand is shown: the posture is replaced by the passage of the posture, like feet under the sight of a bow.
- ** 2: the wall is spoken about in advance by the beam on the move, not the controller.**  2 step signal comes into the frame of the impact. Hand needs 150–250 ms, it's 50–110 cm track on the run. Two beams forward in speed, at the height of the chest and thigh, give distance and normality; time to impact - distance divided by the speed of approach.
- ** 3: The solver is one for the hero and NPC.** The body of the hero is drawn on his rig, but the pose of the riga each frame is considered from the final pose of Gothic, and his hands are able to put the wrist where the wrist Gothic (so made stairs and workbench). The arm bends on the bones of Gothic in all; the hero is in this riga mode. A separate solver for the riga, which called the plan, is not needed.
- **First round frame.** The palm is not placed on a person. Touching the wall on the go (running along the wall, door joint) is no - this is the second case of the plan, after clips of the first.

## How this works in practice

**How much time do you have in your hands.** Hero speeds from [step-notes 2](../2026-11-15-run-bumps/README.md): 332 cm/s average (263–435 within step), 140 step cm/s.

| What | Number | Source |
|---|---|---|
| The protective movement of the hand from the push begins through | 80–140 ms | [push-up](https://springerlink.bibliotecabuap.elogim.com/doi/10.1007/s00221-004-1855-8) |
| The forced swing of the hand to the support begins through | 137 ms (arbitrary - 239 ms) | [Gage etc.](https://bohrium.dp.tech/paper/arxiv/17487477) |
| The muscles of the hands are turned on before touching when falling forward | 98–119 ms | [article](https://www.aminer.org/pub/640474f690e50fcafdc09c70/the-timing-and-amplitude-of-the-muscular-activity-of-the-arms-preceding), step-number 1 |
| Elbow at the time of touch | bent, about 129° | there |

The conclusion: the person who sees the wall, raises his hands for 150–250 ms before it and meets it with a non-direct hand. With 129° elbow, the hand is carried out at 90 % of the arm length.

**What's going on in time** (332 cm/s, human capsule radius about 35 cm, arm length Gothic from shoulder to middle of palm about 60 cm; both numbers will clarify the first run of the test bench):

| Time to stop the root | What does the body do |
|---|---|
| 250 ms, 83 cm to the end | hands start to rise |
| 70–100 ms | palms touch the wall: to it from the shoulder 55–60 cm |
| 0 | root; between the shoulder and the wall remains the radius of the capsule - the elbows are bent at about a right angle |
| 0…150 ms | the chest goes to the hands by inertia and returns; leg-up |
| further | hands on the wall while the key is pressed |

**What the viewer notices.**  2 step: response that started later than 100 ms after impact no longer reads like a punch. Here, the main movement begins before the impact, so it is large and long - the hands pass through 40–60 cm in a quarter of a second. This step 2 could not give.

**Camera.** The player looks from behind and the hands in front of the chest are closed by the body. To the emphasis read from behind, the palms are placed wider than the shoulders and at shoulder level or slightly higher, and the elbows go to the sides and down.

## How other projects solve this

- **Stop by the wall.** In Unreal, animation is usually conducted by the real speed of the body: the resistance is zero - the speed is zero - the stand plays. Who moves the animation (root motion), the same problem that we have: the animation does not know about the wall, and it is stopped with a separate sign "rested" ([discussion](https://forums.unrealengine.com/t/get-my-root-motion-to-stop-animating-when-my-character-runs-into-a-wall-obstacle/550777)). Trap: the body pressed against a moving object, the speed jumps between zero and 8–30 cm / s, and the animation quivers between the stand and the step ([UE-26144](https://issues.unrealengine.com/issue/UE-26144)); treated with smoothing and threshold with stock.
- **Hands to wall.** Shoulder rays, target at point of impact, IK of two bones, weight IK on curve ([once](https://forums.unrealengine.com/t/character-limb-placed-against-environment/148815), [two-way](https://forums.unrealengine.com/t/character-arms-touch-obstacles/380863)). Pitfalls:
  - trembling at the touch point and palm that slides on the wall rather than standing;
  - straight hand: the goal beyond the length of the arm pulls it into a stick;
  - the hand sinks into the wall because the animation continues to play under IK;
  - one hand is not enough: without a response of the shoulder and body, the hand looks set.
- **Euphoria** (GTA IV and further) exposes the hands before the impact behavior "prepare for impact" on the physical body. No names and numbers of behavior in open sources; according to the descriptions of the modes of the hand and the tilt to the wall are adjusted separately ([wiki](https://gta.wiki/w/Euphoria)). We are only good at design: hands go first, body after them.

## Engine capabilities

**Ready.**

- **Impact signal** (2): `MoveAlgo::tickBumpSignal` knows the impact frame, normal, loss of `lost` stroke, approach speed and obstacle class. The same prohibitions (air, combat, rolling, lying, object) are suitable here.
- **Dot-and-normal beam.** `DynamicWorld::navigationRay` sees the world, fixed and moving objects and people, returns the point, normal and appearance of what he got into. His step 2 lets on three heights.
- **IK bone-handed Gothic.** `twoBone` in `ikmath.h`; they are bent on the quiver (`QuiverHand`) and hands when shooting (`BowDraw`). The passages of the pose work in world coordinates, so the goal on the wall is set directly.
- **Hero's hands riga.** `RenderRig::Hands::world` puts the wrists on the wrists Gothic; the weight is now only on the interactive subject (`MdlVisual`, `rigWorld`).
- **Feet from another animation.** `AimWalk` it already shows the legs from the clip that are not in the animation layers (`solver.solveFrm`), and `AnimBlend` mixes the bone poses.
- **Order of passages:** tilts, legs, sight, bow, quiver, look, `Flinch`. The new passage is the last: the palm is on the wall and then when the body swung.

**Gaps.**

- **There's no warning about the wall.** You need rays forward in speed in each stroke of the running.
- **There's no "sign of" leaning on.** `lost` it is considered, but only the beginning of contact comes out.
- **No posture swap.** Entry to `Pose` is needed: clip of racks and weight.
- **Hand axes unknown.**  Gothic has one finger bone; where she has her hand, she only gives her binding posture. Checked by the test bench frame.
- **Steps sound.** The events of the footstep sound come from the running animation and will be heard by the standing hero; they need to be stunned during the stand.
- **Hand-occupation** assembled from several places: weapon in hand, torch, conversation, object.

## Freeze "as now"

From 2 step runs with the answer turned off (10 doubles, [scripture](../2026-11-15-run-bumps/was_bench.py)): the root stops in one to two frames, the running cycle plays further than all 1,5–2 with while the key is pressed; hands waving at beat. Where the brush is relative to the wall, not measured: the first run of the test bench of this step writes the distance of the palm to the wall with the passage off and on.

## Approach

Everything. Root, capsule, input, animation layers, AI and saves don’t change; temporaryity.

**1. Signals** (`game/`, near-step 2).

- **I'm up.** From the end of the move: there is an obstacle and the requested move is lost. Weight goal: 0 for loss to 55 %, 1 for 85 %, between them smoothly; weight goes to the target for 150 ms in both directions. Sliding along the wall under 45° loses about half of its stroke and the rack does not include the sliding. Threshold with a margin and smoothing close the trap with a shivering object.
- **I'm gonna hit you.** While the average forward speed is not less than 200 cm / s (threshold of the step force 2): the rays in the direction of travel at a height of 130 and 90 cm, the length of the "radius capsule + speed × 0,25 s". Getting close to the horizontal and the approach speed from 200 cm/s gives time to impact. There are no side rays: a door joint that touches only the shoulder, does not raise the hands.
- Both signals are pure functions with a contract, as a step signal 2.

**2. Stand instead of running** (`graphics/mesh/`, entrance `Pose`).

- By weight, the "resisted" posture of all bones is mixed with a clip of the rack of the same weapon regime. Video Plays Its Time, Body Breathing.
- The animation running under it goes on and asks for a move. The path is freed - the root goes to the same frame, the rack goes beyond 150 ms.
- The sound of footsteps is muffled until the weight of the stand is above half.

**3. Hands** (new `Reach` pass, latest in `Pose`).

- **Goal.** From the shoulder beam to the obstacle: first straight, then under 30° and 55° down - so the hand finds both the wall and the table lid. The point is shifted outward from the shoulder at 8–10 cm and stands at shoulder height or slightly above.
- **Wake up.** While the wall is further than the hand, the hand goes to it, but not further than 90 % of the length of the arm: elbow 129°, as in the standard. Passage weight rises beyond 150–200 ms.
- **Touching.** When a point is in the arm, it is remembered in the world. Body fits, elbow bends, palm standing. The elbow looks out and down.
- **Brush.** The palm turns to the surface, fingers up with a slight inclination inwards; on the tabletop, go ahead. Wrist fold limited 75°. Fingers open up.
- **Release.** The key is released, the hero turned away or the point was out of reach - the hand goes into animation for 200 ms. In a moving object, the point is not remembered, but each frame is searched and smoothed out.
- **Free hand.** A weapon, torch or object takes its hand; two-handed weapons, bow, crossbow, magic, talking and working with an object - both. Without free hands remains the answer of the body step 2.
- **Hero.** The weight of the `world` Riga hands rises with the weight of the pass.

**4. Corps.** Now the body is thrown back from the wall. With hands on the wall, the opposite is true: the chest goes to the hands and returns. What option remains, decide the clips; form separate, the 2 step numbers without hands do not change.

**Disable switch.** `[GAME] wall_reach=0`, Marvin `toggle wall_reach`, test bench `WALL_REACH=0|1`; default 1. Turns off both signals, test bench and hands.

**Budget.** Two beams per move in a running person and up to six beams on the hands while the passage is active. No physical bodies added.

## Acceptance

**Clips "was | became"** at normal speed and three times slower, pairs from one scenario:

- running into the wall to the forehead - from the side and from behind, as the player sees;
- run 45°;
- step-in;
- table-to-table;
- sword-handed;
- drop off; turned and ran on.

Clips are shown to the user only when there are hands in the frame, and running stops.

**Figures** ( `metrics.csv` column, prints step script):

| What | Threshold |
|---|---|
| Palms on the wall until the root stops |  40 ms or earlier |
| The palm after touch is in the world | shift not more than 1 cm |
| The palm is not in the wall or in the air | gap from −1 to 3 cm |
| Elbow at the time of touch | 110–140° |
| Wrist fold | more 75° |
| Standing up |  1 weight no later than 200 ms after root stop |
| The Root of a Hero with and Without a Flag | match |
| False hand lifts: stairs, door, tavern, running along the wall | none |
| `npc-day-parity` | fit |

**Management.** Time from turn to movement of the root of the stubborn hero with the flag and without it is the same: the stand does not touch the logic, this confirms the coincidence of the root path in "the double turned and ran".

## Amendments to the plan

-  3 involves stopping running in place: the legs stand up while the hero is stuck in an (obstacle user decision 2026-11-15).
- Hands-on-hands-on-the-bones Gothic; the hero's wrists are following him.
- The switch is the flag of the `wall_reach` game, like the 1 and 2 steps, not the `JIVAT_REACH` variable: the signal lives in the game code, not in the passage of the pose.
-  2 step body response against wall can change sign when hands are on wall.

## Challenges

1. Signals "resisted" and "now hit" with the contract, flag, entry in the journal.
2. Standing instead of running and jamming steps.
3.  `Reach` pass, palm axes, hero's riga hands.
4. Stand: columns, script, numbers, clips.

 2–4 tasks - the view and its code, does Claude. The 1 problem is small and changes with the selection of the species, so it also remains in the hands of the individual Claude.

## Work completed

The first round was made the same day; view received by 2026-11-15 user on clips "Was | became".

**Signals** ([`reachsignal.*`](../../../Jivat/common/game/reachsignal.h), contract `gothic-reach-contract`).

- "Now hit": two beams on the way on 130 and 90 cm, while the average speed ahead of 200 cm / s. Warning begins at 0,25 with to impact and convergence rate from 200 cm/s, held to 0,35 c and 150 cm/s. After contact, it is not: the body that slides along the wall, hands behind it does not pull.
- "Resisted:"by the proportion of the requested move, which the body passed in either direction, not only forward. The first version counted only a loss forward, and the hero who hits the wall under the 13° and slides along it, appeared standing and rode sideways. The weight goes from 0 at 45 % of the traveled move to 1 at 15 %, per 150 ms.
- Hands hold still 150 ms after warning: in the frames of the impact, the move is lost only part, and without this, the hands fell for two or three frames.
- Event `reach` in `run/melee-posture.jsonl`: `warn`, `press`, `free`.

**Stand instead of running** (`Pose::setHalt`). All-bones pose mixed with clip of the same gun stand and walking mode; the shift of the root from the cycle of running goes out with it. The sound of steps does not go until the weight is "resisted" above half.

**Hands** ([`reach.*`](../../../Jivat/common/graphics/mesh/reach.h), last-pass `Pose`).

- Shoulder rays: straight, under 30° and under 55° down. Point on 12 cm wider than the shoulder and on 4 cm higher.
- The hand is first placed along the path to the wrist, then bent: the elbow goes down and out. Without it, the elbow of the hanging hand went upwards.
- The hand is solved in two passes: if the wrist does not bend so far, the fingers deviate from the wall, and the wrist moves so that the palm remains on the point. In one aisle, the palm sank in the wall on 3 cm.
- The point is kept in the world while the body is standing or still running; the sliding body's palm follows the rays.
- The hand that has already come out, folds as long as it needs; the new arm does not reach closer than a third of its length.
- **Open palm.**  Gothic 's body has a hand molded with a fist, one bone of the fingers does not reveal it. The new body of the hero fingers are compressed by aligning the rig; rig got weight `Hands::openLeft/openRight`: the phalanxes go from fist to binding posture. NPC and the hero in the old body rests on his fists.

**Corps.** When the palms are already on the wall, the 2 pitch stroke is on the new form of `braced`: the chest goes to the hands on 6° and returns, rather than flinging away from the wall.

**Measurement** ( [`reach_bench.py`](reach_bench.py) scenario, numbers — [`reach_look.py`](reach_look.py); Ryzen, new body of the hero from `JIVAT_CONTENT`, `WALL_REACH=1`, running into the wall in the forehead, five takes):

| What | It's out | Note threshold |
|---|---|---|
| Warning before root stop | 233–267 ms | 250 ms |
| Palms on the wall until the root stops | 122–167 ms | 40 ms sooner |
| Hand gap after stopping | 0,0 cm | −1…3 cm |
| Shift of the palm from the touch point | 0,0 cm (0,5 cm in reversal) | up to 1 cm |
| Elbow at the time of touch | 83–91° | 110–140° |
| Elbow in the rack | 57–64° | — |
| Wrist fold | up to 59° (68° in reverse) | up to 75° |
| Standing completely | via 100–144 ms after stopping | before 200 ms |
| Root path with and without flag, 15 takes | divergence of 0,00 cm | match |

- The elbow at the moment of touch is bent stronger than the standard: while the weight of the passage increases, the wall comes closer to 90 % of the length of the arm. In the rack, the elbow of 57–64°, because the root of the hero stops in 23,5 cm from the wall: the radius of the human capsule is 8 cm, not 35, as the note suggested. The shoulder is 28 cm from the wall.
- The hands are raised with a steady hand, without warning.
- Under 45°: the hand goes to the wall, after contact, the hero slides further, and the hands go beyond 150–220 ms.
- In the man: hands-free stand. In the table: a rack without hands - the table lid on 65 cm below the shoulders, the hand does not reach it without tilting the body.
- With a sword: only the left hand reaches; the battle stand is tilted forward, and the hero's head is close to the wall. Not brought in.

**Angle strike and stop "against the wall".** The controller does not stop the body, which rested not strictly on the forehead: with 13° from the perpendicular, the hero slides along the wall at a speed of 75 cm / s while the key is pressed. The view is not treated: the rack with such a slide is shown at 80 %, palms go on the wall. Therefore, the hero's move changes (`[GAME] wall_stop`, first sample after the flag is turned off, with 2026-11-15 turned on by the user's decision) if the hero is pushed into a flat wall and goes to it no further than 25° from the perpendicular (output - 30°), his move asks only for a path into the wall, and he stands. Smoothness – four looks at chest height: on the sides of the body and in 45 cm in both directions; all enter the world or home, normal within 20°, distances differ no more than on 10 cm and no further than the capsule plus 25 cm. The rule is pure `ReachSignal::flatWall` and `stops`, contract `gothic-reach-contract`.

| Double (`WALL_STOP=1` vs `0`) | With a foot | No foot |
|---|---|---|
| 13° board-board (`wall_run_13`) | is from the impact frame, after stopping 0 cm | sliding off on 82 cm |
| 20° (`stop_20`) | worth; stop takes through 100 ms after contact: the first glance hit the side of the pole | sliding off on 111 cm |
| 35° (`stop_35`) | sliding, the path coincided to 0,00 cm | — |
| I got to 13°, a slap on 14°, then another one 20° (`stop_turn`) |  27° stands, 47° is released and walks along the wall | — |
| 13° at the window with a pole (`stop_scan_3125`, ledge 9 cm) | standing, palms on the frame | slides off on a 103 cm to a pole |
| 13° downboard (`stop_scan_3400…3700`) | worth | sliding off on 96–119 cm |
| 13° corner-side (`stop_scan_2950`, `3050`) | one or three glances from four past the wall: the hero rounds the corner, the path coincided to 0,00 cm | — |
| Forehead (`wall_run_back`, `wall_turn`) | path differs from 0,13–0,15 cm | — |
| 45° (`wall_run_45`) | path coincided to 0,00 cm | — |
| Routes of the test bench: stairs up and down, door, tavern | stop did not work in any frame, the path coincided to 0,00 cm with the run before turning on | — |

With the foot, the rack is shown completely through 67–134 ms after stopping, palms after touching do not go (shift to 0,7 cm). The door joint is not removed from the outside: the door in the test environment is one, inside the house, and its route has not changed; corner of the house and window are filmed on the courtyard wall. NPC rule touches.

**False positives.** On the routes test bench (stairs up and down, door, tavern; 402 and running) along the wall in 70 cm from it (90 frames) there is no frame with a warning, a stop or a raised hand. There are no short routes, no long stairs in the test environment.

**Shooting.** The step point 2 was uneven: the hero hit the pole at the window and moved into the niche. The wall of the house is turned on 13° to the axes of the world; new point - flat boards, approach to the forehead `face 76`. Cameras: from behind the shoulder, stationary along the wall, stationary a meter from the palms and right from behind as the player sees. The videos for "Was | Became" lie outside git, on the vault: `anim/2026-11-15-reach-wall/`.

**Not done.** Hand on man and on table lid; touching; battle-test bench; sound untested; there is no long staircase in the test environment.
