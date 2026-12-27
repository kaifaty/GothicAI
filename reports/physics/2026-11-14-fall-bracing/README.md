# Falling with protection: a step study 1

2026-11-14.  1 [plan "Physical character"](../../../docs/physical-character-plan.md) step note: knocked down falls like a man who defends himself. Here is a standard with numbers, other people's solutions, engine spaces, how to do and how to accept. The code hasn't changed.

## Summary

- **Goal:** when knocking down, the hands come to the ground before the torso, the elbows are bent, the head does not beat the ground first.
- **Approach:** protective posture – recording in one frame on the skeleton of Gothic, it builds an existing one `own_poses.py`. Ragdoll gets a pose as the goal of the motors instead of the corners of the last frame.
- **The main find:** the current motors are too weak. With the moment limit of the "part mass × 8", the hand passes 90° approximately for 0,4 s, and the whole fall lasts about 0,7 s Hands need their own profile: the moment is two to three times higher and the exit position for 0,25–0,3 s the help of the scoring.
- **Amendment to the plan:** "hands go out for a pose for 100–150 ms" was a mistake. Humans and motors need 0,25–0,3 with this; the other rule is that the hands are in place no later than 0,1 with the touch.
- **Acceptance:** videos "Was | Became" Four Directions with the User’s Eye; number of the test bench - limiters.

## How this works in practice

Experiences with the unexpected fall of young people from heights of growth ([Hsiao and Robinovitch, 1998](https://doi.org/10.1016/s0021-9290(97)00114-0), [abstract](https://scilit.com/publications/1422f5a5a063022c36b60e8b287ae335)):

- **Falling is not a random set of movements**, a a repeatable sequence that prepares a safe landing.
- **The palms touch the ground in all falls:** forward, backward and sideways.
- **Back up:** the pelvis touches the ground always, the wrist almost simultaneously with it, on average through 38 ms.
- **sideways:** the body is turned around so as not to fall on the thigh. A side fall turns into a fall forward or backwards.
- **Time:** from loss of balance to touch passes about 0,7 s; the papers that refer to the article are called 0,7–1,2 s ([survey](https://www.frontiersin.org/article/10.3389/fneur.2018.00986/full)).

Other numbers:

| What | Number | Source |
|---|---|---|
| Triceps are activated before touching |  119 ms | [drop-forward](https://www.aminer.org/pub/640474f690e50fcafdc09c70/the-timing-and-amplitude-of-the-muscular-activity-of-the-arms-preceding) |
| The biceps are activated before touching |  98 ms | there |
| Elbow at the time of touch | about 129° extension, that is, bent on ~50° | there |
| Wrist speed when touching, falling forward | 1,33 m/s | [J. Biomech., 2006](https://bvbvf1.bib-bvb.de/vufind/PrimoRecord/cdi_proquest_miscellaneous_68611224) |
| Same thing back, knees bent | 2,01 m/s | there |
| Same back, knees straight | 2,27 m/s | there |

Falling backwards is shorter than falling forwards. It softens the squat: legs extinguish energy, a person "sets down" ([Robinovitch etc., 2004](https://www.scilit.net/publications/0b2fd55c4a9a3c2e853571067ac20a67)).

Not confirmed by source: chin pressed to the chest when falling back. It's a fight insurance policy; in the note, he remains the design of the pose, not the standard.

**Conclusion for postures.** You need three poses and a mirror of one:

- **forward** — both hands forward and down, elbows bent on ~50°, palms to the ground, head raised;
- **backwards** — the hips and knees are bent ("sit"), hands back and down behind the pelvis, head to chest;
- **sideways** — the body is turned to the ground, the near hand is exposed; left-and-right mirror.

## How other projects solve this

- **Euphoria** (GTA IV, GTA V)  `catchFall` puts out its hands and sets their strength and work with the ground contact; `highFall` and `smartFall` lead the body in flight and take their hands from the `catchFall`; `rollDownStairs` it is activated when the body speed is above the threshold; `bodyBalance` hands off guard ([description API](https://docs.ragecoop.com/SHVDN/GTA.NaturalMotion.html), [`catchFall`](https://nitanmarcel.github.io/scripthookvdotnet/scripting_v2/GTA.NaturalMotion.CatchFallHelper.html)). It is a documentation tool for mods, not Rockstar; the internal structure does not reveal.
- **Overgrowth** builds movement on several key poses and springs between them ([discussion GDC](https://discussions.unity.com/t/an-indie-approach-to-procedural-animation-gdc-video-talk/538228)). We are guided by the same idea: posture is the goal, spring is the path.
- **Transfer of the body to physics** breaks, if you do not ask the bodies the speed of a living posture: ragdoll twitches ([analysis](https://docs.vulkan.org/tutorial/latest/Advanced_glTF/Physics_Integration/01_introduction.html)). We have already done this: the speed of birth compares the test bench `ragdoll-birth-velocity`.

Pitfalls:

- **"Zombies":** strong motors hold the pose like a board. We need a limit of time and inferior elbows.
- **"Push-ups":** hands with a big moment hold the body above the ground. After touching, the moment should fall.
- **Target outside the joint:** the motor argues with the restriction and trembles. Poses are checked against the table of limits.
- **Symmetry:** two identical hands look mechanical. You need a difference between your hands in position.
- **Reaction dispute:** reaction to Strike and Ragdoll Deaths Interfere with Each Other ([forum Unreal](https://forums.unrealengine.com/t/hit-reaction-ragdoll-conflict/394832)). The person who died in a fall should immediately lose protection.

## Engine capabilities

**How the body falls now.**

- `Npc::knockDownMelee` ([npc_damage.cpp:199](../../../Jivat/common/world/objects/npc_damage.cpp)) he creates a ragdoll and calls `Ragdoll::knockOff` ([ragdoll.cpp:1703](../../../Jivat/common/physics/ragdoll.cpp)).
- `knockOff` throws the top of the body along the impact at a speed of 1,4–2,6 m / s; the pelvis gets 40 %, the legs - nothing.
- At birth, `startFade` remembers the rotations of parts, and `stepFade` ([ragdoll.cpp:894](../../../Jivat/common/physics/ragdoll.cpp)) keeps them motorized  6 Hz spring, 1 attenuation, limit of moment "part mass × 8 × weight × force".

| Group | Here, with | Gazes out for, with | Force |
|---|---|---|---|
| leg | 0,12 | 0,5 | 4 |
| spine | 0,25 | 0,8 | 2 |
| neck and head | 0,15 | 0,7 | 1 |
| hands and things | 0,05 | 0,45 | 1 |

- The body is not less than 1,2 s. Ascent begins when all parts of 0,3 are slower than 20 cm/s and 0,5 rad/s, or forced through 3 s ([npc_damage.cpp:331](../../../Jivat/common/world/objects/npc_damage.cpp)).
- Ascent: `S_WOUNDED` or `S_WOUNDEDB` in `Ragdoll::onBack`.
- The impact of the torso, pelvis and head on the ground causes damage: the speed of contact collects `recordImpactSpeed` ([collisionworld.cpp:1593](../../../Jivat/common/physics/collisionworld.cpp)).

**What's already for the step.**

- **The purpose of animation motors have** — in live chain reaction: `driveMotors` ([ragdoll.cpp:825](../../../Jivat/common/physics/ragdoll.cpp)) puts the motor to rotate the part relative to the parent from the animation pose. Translating the poses into the parts goals makes `posedFrame` in `Ragdoll::moveKinematic`.
- **You can take the position of the clip without losing it:** separate `Pose` with `startAnim` and `animRelative`, as in the impact sample ([npc_melee_shadow.cpp:177](../../../Jivat/common/world/objects/npc_melee_shadow.cpp)).
- **Position tool is here:** [`own_poses.py`](../../../scripts/content/anim/own_poses.py) builds a key pose on `BIP01` from numbers (pelvic angles, chest and head, arms and legs through IK) and writes a single frame entry.
- **Hands - individual parts of the body:** zones of contact allocate hand and fingers ([hitzones.cpp](../../../Jivat/common/graphics/mesh/hitzones.cpp)).
- **There's a knockdown test bench:** [`knockdown-launch.bench`](../../../scripts/bench/knockdown-launch.bench) he puts a couple of fighters in, stuns and hits;  `knockdown` and `getup_start` events with waiting time are already written in the journal.

**Gaps.**

1. The lying ragdoll has no input of the target posture: goals are only turns of the moment of birth.
2. The swelling profile is one-on-a-part: "holds, then goes out.". No phases "to go into position → hold until touch → give way".
3. There is no sign of "hand or forearm touched the ground": contacts are counted only for the torso, pelvis and head.
4. No choice of posture in the direction of falling.
5. No protective postures.

**Evaluation of hand motors.** Assumptions: 3,5 kg arm, length 0,6 m, part of the "shoulder" about 2 kg; exact mass of parts will show the test bench.

- The moment of inertia of the arm at the shoulder is about 0,42 kg·m².
- The current limit is 2 kg × 8 = 16 N·m. The rotation on 90° takes about 0,41 s. When falling in 0,7, the hand does not have time.
- To pass 90° for 0,3 s, you need about 30 N·m, for 0,25 s - about 42 N·m. It is "mass × 15…21" and within the limits of human power.
- The 6 Hz spring reaches 90 % of the target for 0,1 s with critical attenuation, so the frequency does not need to be changed: the moment limits.

## Approach

**Postures.**

- Four single-frame recordings: `S_BRACE_F`, `S_BRACE_B`, `S_BRACE_L`, `S_BRACE_R`. Builds `own_poses.py` from numbers; side-mirror.
- From the 2 circle, poses two in direction: `S_BRACE_*` "reaching for the ground" before touching and `S_BRACELAND_*` "takes a hit" after it ([second-hand](#second-pose-takes-a-hit-2026-11-14)).
- The motor is important only the angles of the joints, so the pose is set standing: the tilt of the body in the world does not play a role.
- The angles of each pose are checked from the outside of the ragdoll joints. Hands are not symmetrical: one on 10–15° ahead of the other.
- Animals and skeletons without these records pose is not put, the body falls as it is now.

**Engine.**

- New entry `Ragdoll`: model posture and profile. The position is translated into the goals of the parts by the same `posedFrame`.
- `stepFade` phase-in. Initial numbers, then - selection by clips:

| Group | Exiting pose | Holds it | Relents | Moment |
|---|---|---|---|---|
| hands | 0,25–0,3 s | before touching the hand or forearm, no longer than 0,7 s | up to 35 % for 0,1 s, down to zero for 0,4 s | mass × 15…21 |
| neck and head | 0,25 s | until the torso is down, no longer than 1,0 s | 0,4 s | mass × 12 |
| spine | like | like | like | like now, the goal is a pose |
| legs, forward and sideways | — | like | like | like |
| leggings | 0,12 s | squat | 0,5 s | like |

- Sign of touch: first contact of the hand or forearm with the ground, furniture or moving object.
- Pose selection – in the direction of the throw in the body system: sector ±60° forward, ±60° back, the rest sideways.
- Only the living in the mind is protected: knockdown `melee_posture`. Death and stunning without consciousness go the same way. If the body dies in a fall, the protection is removed immediately.
- Recovered from the save body does not receive protection, as now muscles.
- Switch: `[GAME] ragdoll_brace=1`, Marvin `toggle ragdoll_brace`, `RAGDOLL_BRACE=0` in test benchs.

**Side effects that need to be measured.**

- Damage from impact to the ground is considered to be the speed of the torso. Hands will lower it, and damage will fall.
- Time to rise may shift: the body lies differently.
- The tactics of the reclining and the balance of the arena depend on this time.

## Acceptance

**Test setup `ragdoll-brace`.** Couples of fighters, like in `knockdown-launch`; the attacker test benchs in front, behind and on the sides of the victim. Places: flat field, slope, wall, stairs. Each cell is removed twice with one grain: `RAGDOLL_BRACE=0` and `=1`.

**Limiting numbers** (write engine to magazine test bench for every fall):

| Mera | Threshold |
|---|---|
| the hand touches the ground before the torso or no later than through 50 ms | at least 80 % of forward and backward falls |
| head-to-ground speed, median | less than the previous 30 % |
| brush | not more than 3 cm |
| elbow-in touch-point | flex 30–70° |
| expectation of `wait_ms` rise, median | within ±150 ms of the previous |
| force-lift | no higher than before |
| p95 physics step with two falling bodies | plan-budget |

Damage from falls before and after is recorded in the report. If the median changes by more than a quarter, the decision is up to the user.

**Eye of the user.** Casts "was | became": four directions on a flat and on a slope, wall, stairs. Failures that the eye looks for: "board", "zombies", hands through the ground, the same falls.

## Challenges

| № | What | Whoa |
|---|---|---|
| 1 | Positions: four entries via `own_poses.py`, posture sheet, check-out from the outside of joints | Claude |
| 2 |  `ragdoll-brace` test bench script and videos "was" on the current game | Claude |
| 3 | Engine: entry posture, `stepFade` phase, sign of touch, choice of posture, flag, measures in journal, cases in `gothic-ragdoll-contract` | route performer, review - second party |
| 4 | Selection of profile numbers by clips, videos "was \| became", report | Claude |
| 5 | "How it works now" in [bodies](../../../docs/physics-ragdoll.md), feature registry string, plan log | task-wise 4 |
| 6 | Second Pose: Four `S_BRACELAND_*` Records, Checking Outside of the Joints | Claude |
| 7 | Engine: moment of landing, transition of target to second position, moment of legs after touch | runner-up after the task 3 |

 1 and 2 are next to the task 3. The posture sheet goes to the user along with the rollers "was"; his work doesn't wait for his answer.

## Open questions

- Exact Part Masses and Fall Time in the Game: Shows the Task Stand 2.
- Whether the head needs a separate goal "from the ground" or enough pose: decide the first round of clips.
- Falling the hero from a height - out of step (solution of the 2 plan).

## Status of work

### Positions, circle 1 (2026-11-14)

Four records collected: numbers - [`poses-brace.json`](../../../scripts/content/anim/poses-brace.json), assembly — `own_poses.py`. Records, a list of poses and a copy of the content with poses lie on the vault in the `anim/2026-11-14-fall-bracing/`; the body on the sheet is original content, but it is not in git.

| Position | Elbows, fold | Shoulder: forward/side | Knees | Neck and head | Most loaded joint |
|---|---|---|---|---|---|
| `S_BRACE_F` forward | 56° and 65° | 53° / 25° and 33° / 12° | 41° | 22° backwards | brush, 0,85 limit |
| `S_BRACE_B` backwards | 53° and 22° | 34° and 22° back / 38° and 26° | 99° and 94° | 22° chest | shoulder, 0,87 limit |
| `S_BRACE_L` left-side | 31° and 32° | 73° / 49° and 60° / 32° in the middle | 52° | 6° back, tilt off the ground | foot, 0,87 limit |

`S_BRACE_R` — mirror `S_BRACE_L`.

**External reconciliation.** It is done by the new [`ragdoll_limits.py`](../../../scripts/content/anim/ragdoll_limits.py): it repeats the table of the joints `ragdoll.cpp` and measures the posture in terms of the joints themselves. All the joints of the four postures within the limits;  `test_brace_poses_stay_inside_the_ragdoll_joints` test holds it. The judge is the engine: his contract will test the same poses on the real restrictions.

**What the reconciliation showed.**

- **The palm to the support requires full pronation.** The direction from the shoulder to the hand always lies in the plane of the hand, so the palm, turned there, is separated from the neutral exactly on 90°, no matter how you put your elbow. Ragdoll's wrist is spinning on ±80°. In poses, the brush is turned on 36–54° from "palm exactly to support" and holds the torsion 62–65°. The palm will fall on the ground from contact.
- **The wrist bends back on 45°**, not 70–90°, like a man in the middle of a bluff.  35–38° poses: Forearm approaches the ground at an angle, not vertically.
- **Ragdoll's elbow - hinge.** The turn of the hand can not be shared with the forearm, as do poses for animation: in protective poses it is all in the wrist (`forearm_twist: 0`).
- **The collarbone is hanging around the neck.** The tilt of the neck more than 9° removes the collarbone behind it ±10°. Hence the head in poses: 22° from the chest, not 30–40°.
- **Shoulder back, no further 40°**, and then, when taken aside. In the "back" position, the hands stand at the hips and slightly behind, rather than far behind the back.

Posture sheet - the user's eye along with the rollers "was". Selection of numbers by clips - a task 4.

### Shooting "was" (2026-11-14)

The [`ragdoll-brace-look.bench`](../../../scripts/bench/ragdoll-brace-look.bench) script writes [`look_bench.py`](look_bench.py): knockdown on resistance in four directions on the open field, three takes - side of the fall, three quarters and side with a slowdown in three ways. The victim always faces the hero, the attacker - in front of her, behind her or from the side: the push comes from the attacker.

The first run was in place of `knockdown-launch` and was not suitable: there is a corner of the wall in the shade of a tree, the pair was behind the bush. Shooting moved to the field, where the received animations were shot.

What is visible on the current game (`main` before the step engine):

- the body falls straight, "board", in all four directions;
- the hands are along the body to the ground;
- the body comes forward with its face, back with its back and back.

The doubles and the composite roller are in storage in `anim/2026-11-14-fall-bracing/was-main/`. The pair "was | became" will be removed again on one build, with `RAGDOLL_BRACE=0` and the second one `=1`.

###  1 "circle was | became" (2026-11-14)

The 3 ([PR #1375](https://github.com/kaifaty/GothicAI/pull/1375)) task engine is shot with the same scenario on the same build: `RAGDOLL_BRACE=0` and `=1`, 12 drops, profile numbers initial. Doubles and a composite video - to the vault, `r1-off/`, `r1-on/`, `brace-was-now-r1.mp4`.

**What do you see.**

- **Back up.** The body squats, hands go back, the person "sits down" and rolls on his back, the head is raised.
- **Let's go.** Hands go forward, the body comes on the hands and forearms. It used to fall face to face with its hands along its body.
- **Side on.** The near hand reaches for the ground, the body unfolds. Legs remain straight: lower body still "'board'".

**Figures.**

| Mera | No defense | Protected |
|---|---|---|
| head-kick, median | 3,41 m/s | 1,11 m/s |
| head impact: back/forward/right/left | 3,66 / 5,14 / 2,55 / 3,40 m/s | 1,23 / 3,76 / 0,66 / 0,62 m/s |
| elbows at touch: back, forward | — | 56–59° and 19–20°; 66° and 69° |
| pole-hand | — | up to 2,0 cm |
| expectation of `wait_ms` rise, median | 1850 ms | 2050 ms |
| forced-lift | 0 from 12 | 1 from 12 |

" `JIVAT_BRACE_MEASURE=1` gives the line without protection: the measuring tooling writes the same measures, the body does not touch.

**Against the limiters.**

- Head impact: median lower by 67 % at threshold 30 %. Falling forward by 27 %, just below the threshold.
- Rise later at 200 ms at ±150 ms, one forced rise in lateral fall.
- The hand and torso touch at the same time; hand before torso at 70–80 ms.

**Conclusion.** One posture describes only "stretching.". After touching, the hand just weakens; the person at this moment bends his elbows and extinguishes the blow, squeezes his legs, turns around. Selection of profile numbers will not add this: you need a second goal. The user agreed (2026-11-14).

### Second pose "takes a hit" (2026-11-14)

**Design intent.** Falling is two keys, not one: stretching " and "taking a hit.". The transition between them triggers the first touch of the ground, not a timer: the time of falling on a flat place, on a slope and at the wall is different, and the clip by the clock would begin to extinguish the impact before touching or after it.

**Reference.** The second pose is taken from insurance in judo (ukemi): the blow is distributed over a large area, the head of the ground does not touch the ground ([ukemi biomechanics](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC8998643/)). Forms - according to coaching practice, numbers for them in the studies I did not find:

- **forward** — forearms and palms lie on the ground in front of the face, elbows are bent near a right angle, head is turned to the side and raised, legs are almost straight;
- **backwards** — chin to chest, back round, knees bent and feet near the ground, hands down under 40° from body;
- **sideways** — body lies on its side and chest, near forearm at its face, the far hand rests with its palm in front of its chest, legs are pressed, the upper one is stronger, the head is removed from the ground.

**Postures.** Numbers in the same [`poses-brace.json`](../../../scripts/content/anim/poses-brace.json), records and content with eight poses - on the storage (`poses-r2/`, `content-r2/`, sheet `brace-land-r2.png`).

| Position | Elbows, fold | Knees | Hips, fold | Neck and head |
|---|---|---|---|---|
| `S_BRACELAND_F` forward | 101° and 94° | 25° and 20° | 14° and 18° | back 15°, turn to the side 27° |
| `S_BRACELAND_B` backwards | 35° and 23° | 86° and 97° | 43° and 54° | 22° chest |
| `S_BRACELAND_L` left-side | 107° and 91° | 64° and 79° | 42° and 61° | back 20°, tilt from the ground |

`S_BRACELAND_R` — mirror `S_BRACELAND_L`. All joints within limits; the same test holds both groups of poses.

**What the reconciliation showed.**

- **Head turn pulls clavicles.** The collarbone hangs around the neck, so turning the neck on 13° took the collarbone outside the limit. In the "forward" position, the head is turned on 28°, and the shoulder girdle follows it on the 4°.
- **Lie on the side of the palm to the ground does not lie down.** When the shoulder and forearm lie in the plane of the ground, the elbow axis looks at the ground, and the palm "down" requires 180° torsion. Therefore, the lateral posture is on the side and chest: the forearm at the face, as in the forward "position".
- **Feet torn off the floor need a record of their own.** `own_poses.py` I only put my foot on the floor; now, the foot with three numbers is the ankle in space.

**Engine** (7 problem after infusion of the task 3):

- landing moment – the first touch of the arm or torso; without touching, by the time of holding hands;
- from it, the goal of each slave part goes to the second position for 0,18 s; the legs in the second phase are carried in any direction;
- hand after falling to 35 % holds this level of 0,2 with and only then goes to zero: the motor agrees with the elbow fold, not fights it;
- legs after landing receive a moment of mass × 14 on 0,25 s and release for 0,45 s: the usual extinction by this time is almost over;
- legs in the first phase lead to the posture when falling back and sideways (in the lateral position, the knees are bent on 52°), forward - no; three-switch;
- without `S_BRACELAND_*`, everything works as if it were a single posture.

Numbers initial, selection - by clips, as in the task 4. The same limiters; I also monitor the lift time: the second phase keeps the engines longer.

###  2 Circle: Two Poses and Number Selection (2026-11-15)

Second-position engine drains ([PR #1388](https://github.com/kaifaty/GothicAI/pull/1388)). Same script, content with eight poses; selection - a separate scenario of slowed-down takes on the side under different numbers (`brace-profile`), four sets of four options. Doubles and rollers – to the storage: `r2-on/` (seed numbers), `r3-on/` (selected), `brace-was-now-r2.mp4` and `brace-was-now-r2-slow.mp4`.

**What gave the second pose on the initial numbers.**

- Back and on the side of the legs are pressed, there are no "boards" below the belt; c near side brush again touches the ground before the torso.
- Back legs were upright: in the posture the hips were bent on 77–83°. Pose corrected - thighs 43° and 54°, feet near the ground.
- Forward, the difference is almost no: the body goes "bar", rests with hands and lies flat, head hit 3,7–3,9 m / s.

**Why didn't you hold your hand.** Extinction motor – 6 Hz spring with limit of moment. Between the touch of the hands and the impact of the body passes 80 ms; during this time, the strength of the soft spring does not have time to increase, and the limit is not reached. The hands are three times stronger (moment mass × 60) head impact did not change: 3,8 m / s, touch times and elbow angles coincided to a degree.

**Toughness.** In profile added the number `armsStiff` - frequency of the spring of the motors of the hand.

| Rule | Head hit, go ahead | Side falls |
|---|---|---|
| 6 Hz, as it was | 3,3 m/s | near-hand |
| 12–25 Hz always | 1,9–3,4 m/s | the hand freezes in the air, the hand touches through 1,7–2,7 s |
| 25 Hz after touching the hand itself | 1,8–2,6 m/s | as in 6 Hz |

The third is taken: the hand stretches gently and tenses, taking weight. It's closer to the body, too -- muscles are on the punch.

**Selected numbers** (brackets: Stiffness)of the hand after touching 25 Hz (6); moment hands × 90 (18); drop after touch to 70 % (35 %) per 0,25 s (0,1), retention of 0,25 s (0,2); the legs are led to the first posture and when falling forward; legs after landing - mass × 10 (14) on 0,12 s (0,25), second to 0,3 s (0,45).

**Number of full run** (12 fall, three in the direction; "It was" – freezing without protection):

| Mera | No defense | One pose | Two poses, matched numbers |
|---|---|---|---|
| head-kick, median | 3,41 m/s | 1,11 m/s | 1,50 m/s |
| backwards | 3,66 | 1,23 | 1,10 |
| forward | 5,14 | 3,76 | 2,18 |
| left-right | 2,55 / 3,40 | 0,66 / 0,62 | 1,05 / 1,51 |
| expectation of `wait_ms` rise, median | 1850 ms | 2050 ms | 1989 ms |
| forced-lift | 0 from 12 | 1 from 12 | 1 from 12 |
| pole-hand | — | up to 2,0 cm | up to 2,3 cm |

**Against the limiters.**

- Head impact below the previous one at 56 % on the median, forward - at 58 % (threshold 30 %); one-posture forward 27 %.
- Expectation of +139 ms rise at ±150 ms.
- Forced lifting is one of 12, in a fall to the left side; the threshold "not higher than the previous share" is not met by one drop. Side falls calm down longer: 2,1–3,0 vs 1,8–2,5 vs without protection. The body lies curled up and in the frames motionless with 2 s; the reason — what exactly keeps the readiness to rise — I didn't understand.
- Head impact in the side is higher than with one posture (1,0–1,5 vs. 0,6–0,7 m/s), and three times lower than without protection.

**Remaining work.** Slope, wall and staircase not removed. Readiness to climb lying on your side - a separate analysis. The type of falling forward has changed less than the number: to the end of the arms the body goes straight.

### Acceptance of the 2 circle and what after it (2026-11-15)

The user received the videos "was | pose | two" Positions of Four Directions on a Level ("I Accept"). Eight postures are put into the game's working content Mac (`content_pack.py`,sets `pack-HUMANS.json` and `pack-HUMANS-r3.json`); records and index coincide byte with the content on which the videos were shot. There is no working content on Ryzen: test benchs take poses from `JIVAT_CONTENT`.

**The damage from the impact on the ground has not changed: it is neither before nor after.** Damages counts `DamageCalculator::damageFall` velocity of contact of the pelvis, spine and head: speed is translated into height v²/2g, and the damage starts higher `falldown_height` guild. In a knockdown on an even contact, the fastest is 5,15 m / s without protection (height 1,35 m) and 3,76 m / s with two poses (0,72 m). In all runs (12 drops without protection, 12 with one pose, 12 and 24 with two) `body_impact` lines cause damage 0. Protection will reduce damage only where the downed also falls from a height; no such fall was removed.

### Lifting from the side: why the body waits longer (2026-11-15)

**Rule of readiness.** Ascent begins when all body parts 300 ms in a row are slower than 20 cm/s and 0,5 rad/s, not earlier than 1,2 from a drop; in 3,0 with Forced Uplift ([npc_damage.cpp](../../../Jivat/common/world/objects/npc_damage.cpp), `tickMeleePosture`).

**Reason.** As long as the motors of protection hold the body, it does not rest, and after their departure it still rolls.

- The hand watch comes from touching it, but not later than `armsHold` = 0,7 s In lateral fall, the far brush touches in 0,85–0,88 s, therefore its engines are running to 0,7 + 0,25 + 0,25 + 0,4 = 1,6. The neck and arm are moved to 1,4.
- Side posture - on the side and chest with a focus on the far hand. It is unstable: when the hand lets go, the body lies still 0,4–1,1 s the.
- Bottom line: 1,6 with + dock + 0,3 with = 2,3–3,0 with rest. Without protection, the motors go to 1,05 c, and the same body rises through 1,8–2,5 s.

**Verification.** Side drops scenario with different release times (`brace-profile`), four falls per variant:

| Variant | `wait_ms`, median | Forced |
|---|---|---|
| like `main` | 3000 | 3 from 4 |
| the neck holds 0,4 with instead of 1 with | 2584 | 0 |
| hands: holding 0,1 s, ledge 0,2 s | 2317 | 0 |
| legs: holding 0,05 s, ledge 0,15 s | 2750 | 1 |
| neck and arms | 2334 | 0 |
| all together, the neck is inferior to 0,2 s | 2150 | 0; head-on 2,1–2,5 m/s |

The hands are the hardest. The neck over the arms adds nothing, and early release of the neck raises the head kick.

**Full run** — 12 falls on the option, four directions of three takes:

| Mera | No defense | `main`: 0,25 / 0,4 s | 0,15 / 0,3 s | 0,1 / 0,2 s |
|---|---|---|---|---|
| `wait_ms`, median | 1850 | 2012 | 1900 | 1884 |
| forced-lift | 0 from 12 | 1 from 12 | 1 from 12 | 0 from 12 |
| `wait_ms` sideways | 1800–2489 | 2123–3000 | 2133–3000 | 2034–2666 |
| `wait_ms` forward | 1200 | 1800–1900 | 1633–1667 | 1456–1500 |
| head-kick, median | 3,41 m/s | 1,50 | 1,43 | 1,54 |
| head-on | 5,14 | 2,11–2,20 | 1,69–1,79 | 1,82–1,83 |

All side-downs with numbers `main` forced-lift 5 from 16And with a quick release 0 from 10.

**Conclusion.** With `armsRest` 0,1 c and `armsYield` 0,2 with both stoppers that have not been executed are executed expectation of +34 ms rise to fall without protection (threshold ±150 ms), no forced rises. The head hit is the same, forward - slightly lower. The first half of the fall does not change: the numbers act after touching. In the frames, the poses coincide, the body relaxes earlier and rises earlier. The video "taken | hands let go earlier" – `brace-arms-release.mp4` on storage, takes – `r4-release/` and `r4-side/`. The user accepted the change of numbers on this video 2026-11-15 ("Yes, change"): `armsRest` 0,1 with and `armsYield` 0,2 with default values.

Side drop still rises later than the rest - 2,0–2,7 s This is a property of the body on the side: without protection, it rises through 1,8–2,5 s a s.

### Slope and wall (2026-11-15)

The [`ragdoll-brace-places.bench`](../../../scripts/bench/ragdoll-brace-places.bench) script writes [`places_bench.py`](places_bench.py). Same pair of fighters, each fall - two takes from the side, the second slowed three times.

- **Slope** — open grass, 16,5°, over Lobart Farm (`NW_FARM1_OUT_07`): falling downhill backwards, forwards and side, uphills - forwards.
- **The wall** — board hut in the port, next to the doorway: back into the wall from a meter and forward to the wall from one and a half meters.
- **Staircase not removed.**  `stairs` search puts the hero by the bed next to the stairs inside the house, and `goto pos` in its point – on the roof. City steps from `character route stairs_down` - four steps on 6,5 cm on a grassy slope, in appearance this slope. Stone staircase, which shows each step of the fall, you need to search by coordinates manually.

Three runs: unprotected, `main` protected and early hand-leaving (`armsRest` 0,1, `armsYield` 0,2). Two drops per cell.

| Fall | Head impact: was → steel, m/s | `wait_ms`: was | became | let-off |
|---|---|---|---|---|
| downhill | 3,95; 3,23 → 1,26; 2,24 | 2400; 2378 | 3000 (cock-up.); 2878 | 3000 (cock-up.); 2878 |
| downhill, forward | 5,39; 5,39 → 0,93; 1,95 | 2433; 2400 | 2767; 2800 | 2567; 2577 |
| upside down, forward | 4,23; 4,23 → 2,02; 1,88 | 1600; 1567 | 2700; 2200 | 2800; 2367 |
| sideways | 2,85; 2,36 → 1,03; 1,04 | 3000; 3000 (cock-and-duck.) | 3000; 3000 (cock-and-duck.) | 3000; 3000 (cock-and-duck.) |
| wall, back | 1,98; 2,17 → 1,13; 0,21 | 3000 (cock-up.); 2800 | 2467; 2166 | 1800; 1733 |
| wall, forward | 2,37; 2,38 → 2,35; 2,39 | 1433; 1334 | 2567; 2056 | 1800; 1734 |

**What do you see.**

- On the slope, the defense works as if on a level one: knees are pressed, emphasis on the hands, head is raised. The head blow falls in one and a half to five times. The brush goes into the ground no deeper than 2,5 cm at the threshold of 3 cm.
- **Going to the wall, the defense doesn't give anything.** The right hand touches the wall in 0,42 s, earlier than on the flat (0,57 s). With a touch, the transition to the second position "lies on the forearms" begins: the hands bend to the face while the body is still at an angle to the wall, and it slides down it. Landing position made under the ground, not under a vertical support. Head impact the same - 2,4 m/s.
- **On the slope, the body with protection waits longer to rise**, and early let go of hands doesn't cure it: up the slope of 1,6 with no protection and 2,2–2,8 with it. Forced climbs equal - 3 from 12 in all three runs. I didn't understand the reason.
- Back to the wall with protection, climb sooner than without it.
- Damage from impact on the ground and the wall is zero in all three runs; fastest contact 5,39 m/s without protection and 3,91 m/s.

Videos "Was | Became" - `brace-places.mp4` and `brace-places-slow.mp4` on storage, takes — `places-off/`, `places-on/`, `places-fast/`.

**Remaining work.** The stairs. Second position for vertical support - or refusal to transition, when the first touch did not come from below. Long climb on the slope. Death in Fall is a Duty [#1382](https://github.com/kaifaty/GothicAI/issues/1382).

### Accepting the slope and the wall, the step of physics (2026-11-15)

User accepted rollers of the slope and wall ("Accepted"). They are removed on numbers before early release of hands; there is almost no difference with him on the slope, the body rises earlier at the wall.

**Step of Physics with Two Falling Bodies.** Two hit by one hit in one frame, six times in a row; `ph_ms` from `JIVAT_RAGDOLL_TRACE=1`, 882 frame to run.

| Mera | No defense | Protected |
|---|---|---|
| p95 physique-step | 1,73 ms | 1,62 ms |
| median | 0,83 ms | 0,73 ms |
| p95, while the body's in ragdoll | 2,54 ms | 1,75 ms |
| longest step | 10,2 ms | 3,1 ms |

Protection step does not weigh down: the body and motors are the same, changing goals and rigidity. The threshold of the plan - p95 no more than 2 ms - doubles completed. Measuring was a `quick` application on a busy machine, not on a quiet one: the difference between the speakers is considered noise, not winning.

**The 1 step limiters are ultimately.** Head hit, brush depth, expectation of lift and the proportion of forced rises on a level, the step of physics - performed. Open: Staircase not removed; the defense doesn't give anything to the wall; on the slopes later than without protection; death in fall is a duty [#1382](https://github.com/kaifaty/GothicAI/issues/1382).
