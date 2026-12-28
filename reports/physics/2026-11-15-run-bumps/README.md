# Cracking on the run: a step study 2

2026-11-15.  2 [plan "Physical character"](../../../docs/physical-character-plan.md) step note: A body that runs into a wall, furniture or other person responds to a bump. Here is a standard with numbers, other people's decisions, what the engine can do, how to do and how to accept. The engine code hasn't changed.

## Summary

- **Goal:** the running man who was stopped by an obstacle responds with his body on the same frame. The power of the answer increases with speed, the step of the answer does not give. Management doesn't change.
- **Like now** (filmed and measured:)the root stops in one or two frames, and the running cycle plays on while the key is pressed - the hero runs in place facing the wall. The body's only response is to tilt back to 2,5–4° through 130–270 ms: the overall tilt from braking takes the wall for a normal stop.
- ** 1: Hero doesn't have a body on motors.** The living frame is built only by people next to the hero. The reaction of the `queueHit` chain, which the plan called, is not available to the hero. The hero’s answer is a procedural tilt of the body and head, as in the case of `Flinch`; and people next to him are adding a chain on the motors, like a blade.
- ** 2 Finding: Contact Listener Is The Wrong Place.** He sees only moving objects. He misses the walls of the world, and the clash of people is considered an old ellipsoid, not an old one Jolt. The signal must be taken from the result of the controller's move.
- ** 3: We should judge by the lost speed.** Ready-made `steepContact` wall sign doesn't see moving furniture. The point of contact does not tell you at what height the impact is: at the vertical wall it lies in 8 cm from the stops. Reliable signal - the move has lost forward speed and there is a contact that explains it.
- **False positives:** on 15 frames of climbing stairs, in the door and in the tavern, the signal did not work once. The sample is small, the step test bench will check it separately.
- **Acceptance:** videos of "Was | Became" by the User’s Eye; number of the test bench - limiters.

## How this works in practice

I have not found experiments where volunteers from a run into a wall: such are not put. The standard is collected from the physics of stopping, neighboring experiments and our measurement of speeds.

**Hero speeds** (requested speed, 2 011 of running frames and 267 of step frames):

| Hod | median | 5–95 % | Maximum |
|---|---|---|---|
| run (`S_RUNL`) | 332 sm | 263–435 | 440 |
| step (`S_WALKL`) | 140 sm | 111–188 | 196 |

Running speed swings inside a step cycle almost twice. Therefore, the instantaneous value for the assessment of the impact is not suitable, you need an average for the last 0,3 s

**Physics of stopping.**  75 kg body stops the soft tissues of the shoulder and chest, 5–10 cm:

| Speed | Time to stop | Slowdown | Like falling flat from a height |
|---|---|---|---|
| step, 1,4 m/s | 70–140 ms | 1–2 g | 10 cm |
| run, 3,3 m/s | 30–60 ms | 6–11 g | 56 cm |
| run, 4,4 m/s | 23–45 ms | 10–20 g | 99 cm |

The conclusion from the table: step into the wall is a slight push, the body almost does not respond to it. Running into the wall - a force blow with a fall from half a meter-meter. A man does not do this: he sees the wall and puts his hands out. Hands are a step of the 3 plan.  2 steps show what is left without arms: body and head.

**What does the body do.** Feet and pelvis stopped, the top of the body still moving:

- **Wall or man, chest level blow.** The chest and driving shoulder take the kick and bounce back. The head nods forward by inertia, then comes back.
- **Belt obstruction (table, fence).** The pelvis is stopped, the body folds forward over the obstacle. No bounce back.
- **Another man.** They both say, The one who is standing is pushing the one who runs.

**What the viewer notices** ([Hoyet, McDonnell, O'Sullivan, 2012](https://history.siggraph.org/?p=110569), push-test motion-record):

| Mistake | What did they find |
|---|---|
| Reaction sooner or later push more than 150 ms | take less than half of the time; early and late are equally visible |
| The power of reaction is wrong | notice; too strong a reaction is better than too weak |
| The direction of the reaction is wrong | worse; it is better to take the movement from the pusher |
| Levels of strength | the audience can distinguish five levels, even when one person is seen |

Hence, three requirements: the answer begins in the frame of the contact, comes from the obstacle and is stronger than weaker.

**Neighborhood experiences.** The muscles of the hands are turned on for 98–119 ms before touching when falling forward ([source](https://www.aminer.org/pub/640474f690e50fcafdc09c70/the-timing-and-amplitude-of-the-muscular-activity-of-the-arms-preceding)). It's a number from a step 1; it confirms that hand protection takes time and is a step 3. In the work on the unexpected push of the runner, it is said that a blow without muscle preparation is more dangerous than a strike with preparation; I couldn’t open the article, it’s based on the search summary ([PubMed 37163968](https://pubmed.ncbi.nlm.nih.gov/37163968/)).

## How other projects solve this

Ready recipe for "cutting" search did not give. There were traps and individual solutions.

- **The speed at the moment of the event is already zero** ([forum Unreal](https://forums.unrealengine.com/t/avoid-instant-animation-stop-when-character-is-stopped-by-a-wall/351596)). The engine zeroes the speed on impact, and the reaction is counted from zero. The solution is to remember the speed before contact.
- **Contact event will be poured out every frame** ([forum Unreal](https://forums.unrealengine.com/t/npc-bump-reaction-without-physics-push-off-or-event-spam/2682419)). While the bodies touch, the reaction restarts and twitches. Decision is a sign of "reaction is coming", new events are not taken until its end.
- **Allowing crossings pushes bodies** (there). Capsules that have entered each other, the engine pushes in an unpredictable direction, sometimes upwards. The reaction must not move the root.
- **GTA IV, Euphoria.** The pedestrian, who was hit, turns to the head and top of the body and tries to resist ([wiki](https://grandtheftwiki.com/Euphoria)).
- **Assassin's Creed.** Loss of balance from thrust is fully animated, ragdoll is turned on at the last minute ([slides](https://www.slideshare.net/slideshow/assassins-creed-i/253244281)). So in a crowd game, the push is animation, not physics.
- **Uncharted 4.**  Naughty Dog report on physical animation ([GDC 2017](https://gdcvault.com/play/1024087/Physics-Animation-in-Uncharted-4)) states the goal "of physics is animation-driven, distortion is minimal, artist controls almost everything". The content of the report is not available to me, I take only the purpose.

Games where the cut takes control (the hero flies away from the wall and falls), I remember, but I did not find the primary sources and do not rely on them. This plan has already ruled out this option.

## Engine capabilities

Coded in `main` from 2026-11-15.

**Where to get the signal.**

- The movement of the hero and people close to him considers `DynamicWorld::NpcItem::moveVirtual` ([dynamicworld_npc.cpp:193](../../../Jivat/common/physics/dynamicworld_npc.cpp)), causes him to `MoveAlgo::tickCharacterVirtual` ([movealgo.cpp:739](../../../Jivat/common/game/movealgo.cpp)). The result of the move already carries the requested and accepted shift, the sign of "resisting", the normal of a steep contact and the person in whom they relied.
- For the hero, the sign of "resisting" is not used at all: all branches are under the `!npc.isPlayer()`.
-  `onContact` ([collisionworld_character.cpp:333](../../../Jivat/common/physics/collisionworld_character.cpp)) contact listener works only with mobile bodies and considers them to be pushed. He doesn't report the wall of world.
- People are not bodies to each other Jolt. Their collision considers an old ellipsoid in `clipNpc` ([dynamicworld_npc.cpp:220](../../../Jivat/common/physics/dynamicworld_npc.cpp)): stroke is cut, no pulses.
- `steepContact` it is placed only for fixed bodies and only in the frame without climbing a step ([collisionworld_character.cpp:853](../../../Jivat/common/physics/collisionworld_character.cpp)).  52 kg table stopped the hero, and `steepContact` remained false.
- Contact points do not fall into the result of the move, they are only in the diagnosis of the test bench.

**How to answer.**

- **The hero doesn't have a living frame.** `Npc::prepareLivingBody` builds a kinematic body from 24 capsules only when `!isPlayer()` ([npc_ragdoll.cpp:442](../../../Jivat/common/world/objects/npc_ragdoll.cpp)). `Ragdoll::queueHit` hero-inaccessible.
- **`Flinch`** ([flinch.cpp](../../../Jivat/common/graphics/mesh/flinch.cpp)) — springs of the waist, chest and head on top of any animation, works for the hero and all people, is visible on the new body of the hero. The blade strikes through `Npc::hitReaction` ([npc_damage.cpp:659](../../../Jivat/common/world/objects/npc_damage.cpp)): `Flinch` gets everyone, and who has a live frame - also a chain on the engines (`queueMeleeReaction`).
- Core spring `Flinch` — 11 rad / s with 0,85 attenuation: peak around 140 ms, return around 0,5 s (calculation by spring numbers). The rule of plan for the hero is no longer than 300 ms. Hardness one for all blows, his own individual blow does not have.
- **`LeanAccel`** ([leanaccel.cpp](../../../Jivat/common/graphics/mesh/leanaccel.cpp)) tilts the body to accelerate the body: to 5° back when braking, with delay 70 and 90 ms. He takes stopping against the wall for braking.

**What to take and measure.** The test bench teams are already in place: `hold forward`, `walkmode`, `arc`, `character prop table`, `cam follow`. `npccharacter trace player` writes every move of the hero controller in `events.jsonl`: request, accepted shift, contacts with points and normals, rise to a step.

## Freeze "as now"

Screenplay - [`was_bench.py`](was_bench.py), parsing — [`bump_signal.py`](bump_signal.py). Ryzen, 800×600, run-off. Wall - a long wall of the house with windows in the port yard, the angle of 13–14° from normal. Casts: `bump-was.mp4` (wall, man, table) and `bump-was-slow.mp4` (wall and man, three times slower) on the storage, `/Volumes/shared/gothic-ai/anim/2026-11-15-run-bumps/`.

| Double | Speed before impact | Stopping the root | What's playing after | Bending back (`LeanAccel`) |
|---|---|---|---|---|
| wall-run | 304 sm | 1 frame, 409 → 24 cm/s | running cycle in place while the key is pressed | −2,5° via 133 ms |
| same, second take | 305 sm | 2 frame | same | −3,4° via 166 ms |
| step-in | 125 sm | 1 frame | step-cycle | −3,0° via 167 ms |
| run human | 390 sm | 1 shot to zero | field-cycle | −4,0° via 267 ms |
| step | 160 sm | 1–2 frame | step-cycle | −3,6° via 200 ms |
| table-run | 230 sm | 2 frame | running cycle in place, 1,8 s | −3,1° via 300 ms |

What do you see:

- **Run in place.** This is the main untruth of the picture: the legs run, the body stands against the wall.
- **A standing man doesn't answer in any way.** The hero rests on him and runs on the spot, he stands.
- **There's a tilt back, but it's not about the punch.** It is the same for step and run, comes through 130–300 ms and is directed along the hero's gaze, not from an obstacle.
- **`Flinch` it never works** (`f_bend` = 0 double-deep).

**Signal.** Three measurements: 12 doubles at the corner of the hut and on the tracks of the test bench, 16 jogging blindly on 3,5 from two points of the city and approaching the hut, 10 takes "as now".

| Candidate | Outcome |
|---|---|
| The speed of the request to normal of any contact with non-gender | triggered on the first frame of touch, but flashes: the contact disappears on the frame and appears again, two starts for 66 ms |
| `steepContact` | the table is always a lie, the table is always a lie |
| Height of contact point | not suitable: the vertical wall of the house gives a point in 8 cm from the feet, a window in the same wall - 57 cm, a table - 73–96 cm |
| **Lost speed forwards per turn + contact that explains it** | wall-run 385 from 409 cm/s in person 346 from 346table 218 from 372; stepping into the 134 wall from 142 |

Blind jogging and approaching the hut gave 18 started losing speeds greater than 120 cm/s.  16 has an explanatory contact (wall, furniture, flashlight, bush with collision). Two contacts do not have - it is the inflections of the earth, they are cut off by the requirement of contact. On 15 frames of climbing a step and on the routes, the test bench "stairway up", "staircase down", "door", "tavern" began to no.

Side observation: in one take, the hero, pressed against the wall, moved to `S_SLIDEB` for several frames - the controller found the support steep. This is not part of the 2 step.

## Approach

**Signal.** It is considered in `MoveAlgo::tickCharacterVirtual` immediately after the move, a clean function in the new file.

1. The move lost speed forward: the accepted shift along the request is less than the requested one.
2. There's an explanation: a `clipNpc` person or non-gender contact whose normal looks against the request. For this purpose, the result of the course receives the normal of such contact for mobile bodies.
3.  `u` = strike rate average accepted forward speed over the last 0,3 s × cosine angle between stroke and normal. The average is needed due to the swing of speed in the running cycle, the cosine replaces a separate threshold at the corner.
4. Response strength is continuous: 0 at `u` ≤ 200 cm/s 1 at `u` ≥ 400 cm/s, between them linearly. Step (up to 196 cm / s) does not give an answer, running to the forehead gives 0,3–1, running under 45° - about 0,2, running along the wall - zero.
5. One Response to Starting Contact; the next one is not before 500 ms.
6. There is no signal in the air, in slip, in water, in rolling and evasion, in attack and block, in knockdown, in the occupied object.

**Height of obstacle.** The point of contact does not give it, so at the time of response, the engine once lets the rays forward at the height of the thigh, chest and head. Breast free - obstacle to the waist; otherwise. Below 60 cm, the controller steps over itself, such obstacles do not stop the hero.

**Answer.**

| Obstacle | Hero and all people (procedural layer) | People with living frames |
|---|---|---|
| wall | body bounces off the wall, head nods forward; lead-leverage | shoulder chain on motors, like a blow |
| waist-deep | body folds forward over the obstacle | — |
| man | the one running, as from the wall, is weaker; standing up | chain-point |

- The procedural response is a separate short pass next to `Flinch`, with its own rigidity: peak to 80–100 ms, return to 300 ms.  `Flinch` numbers for blade strikes are accepted by the user and not touched.
- The passage changes only the bones of the waist, chest and head. Root, capsule and input are not affected, so the time from pressing to movement is the same in construction.
- A collision with a person is not an attack: without perceptions, without the culprit, without damage.
- Sound is one thump, volume on strength.
- How the slope of `LeanAccel` is folded with the answer, is solved by clips: at the wall it continues to bounce, above the table it interferes with folding.

**Disable switch.** `[GAME] bump_reactions=0`, Marvin `toggle bump_reactions`, variable-board `BUMP_REACTIONS`.

**Budget.** The hero has no new bodies. Chains in people near - the same as from the blow of the blade; ten chains give p95 step 0,706 ms at 2 ms.

## Acceptance

Clips "was | became" the eye of the user, the usual speed and three times slower: running into the wall in the forehead, running into the wall under 45°, running into a person, running to the table. Step into the wall goes into the video as an unanswered case.

Numbers of the test bench - limiters, not the goal:

| What | Threshold |
|---|---|
| Starting a response from the contact frame | no more than 1 frame (33 ms); limit of visibility 150 ms |
| The hero's corps is back in the air 2° | by 300 ms |
| Answers on the Step into the Wall and into the Man | 0 |
| Answers when running along the wall at an angle to 30° to it | 0 |
| Answers on the stairs up and down running, in the door, in the tavern | 0 |
| The Root Path of a Hero with and Without a Flag, Same Script | match |
| `npc-day-parity` | fit |
| p95 step | no-growth |

## Amendments to the plan

1. **Signal source** — the result of the controller’s move in `MoveAlgo`, not the contact listener.
2. **The hero's response** — procedural passage, not `queueHit`: the hero has no living frame. People have a chain on the motors nearby.
3. **Power of response** continuously. There are no three stages of "no, easy, strong": the speed of running swings inside the cycle, and the steps would flash.
4. **The corner threshold** subsubstituted by cosine at impact velocity.
5. **Height of obstacle** it's taken by rays, not by contact.

## Challenges

| № | Task | Whoa |
|---|---|---|
| 1 | Engine: normal contact as a result of the move, signal function with the contract, flag, `bump` event in the journal, call `Npc::bumpReaction`, test bench `bump` with the numbers of the acceptance table. Before the 2 challenge, the call strikes `Flinch` to make the path visible | performer, route `feature` |
| 2 | View: response passage (forms for the wall, obstacles to the belt and the person), the chain in people nearby, sound, selection by clips — [done](#type-of-response) | Claude |
| 3 | Clips "Was \| Became" and Acceptance | Claude, user |

## Type of response

 2 task made by 2026-11-15, the view awaits the user's acceptance by clips.

**Work completed.** In the passage `Flinch` appeared separate springs of cutting (`Flinch::bump`): body and head, its stiffness, the sum with the springs of the blade impact is applied for one turn of the bones.  `Flinch` numbers for punches untouched. `Npc::bumpReaction` it gives you the class of obstacles, the normal and the strength; in people with a living frame, the thrust additionally goes to the motors (`queueBumpChain`), the sound is `M_FALL_SMALL` with volume in strength.

**Full force shapes** (`Flinch::BumpForm`; change the `bump-form` command without reassembly):

| Obstacle | Corps | Turning to side obstruction | Head against body | Frequency, fading |
|---|---|---|---|---|
| wall | 20° wall-side | 8° | 22° | 14 rad/s, 0,75 |
| waist-deep | 20° forward | — | 6° hull-to-body | 14 rad/s, 1,0 (no rebound) |
| man | 16° from | 8° | 18° | 14 rad/s, 0,75 |
| hitter | 18° running | — | 16° | 11 rad/s, 0,8 |

The weakest response gets 35 % of form, full strength - 100 %: the impact on 200 cm / s already carries 60 % of the impact pulse on 332 cm / s, and the response should not begin from zero. The first version of the forms was one and a half times weaker; on the frames of a person 7,7° corpus barely read, 12,5° read - left strong.

**Measurement** ( [`bump_bench.py`](bump_bench.py) script, numbers print [`bump_look.py`](bump_look.py); Ryzen, `BUMP_REACTIONS=1`):

| Double | Force | Body, peak | Head, peak | The remainder of the hull via 300 ms |
|---|---|---|---|---|
| head-on | 0,48–0,49 | 11,8–12,1° wall-side | 13,2–13,4° | 0,1–0,4° |
| wall-run 45° | 0,43 | 9,8° from the wall and 6,1° sideways | 10,9° | 0,1° |
| run human | 0,83–0,85 | 12,5–12,7° from | 14,2–14,4° | 0,1–0,4° |
| hitter | 0,62–0,68 | 12,7° running | 11,2° | 2,0° |
| table-run | 0,48–0,54 | 10,6–11,6° forward | 3,3–3,6° | 1,4–1,8° |
| step into a wall, step into a man | 0 | no answer | — | — |

- **Beginning of response.** No later than the frame after the last frame of the run: 0–34 ms at the threshold of 33 ms. On slowed-down doubles of the peak of the body falls on 55–67 ms.
- **Returns.** The hero has the remainder through 300 ms – 0,1–1,8° at the threshold 2°.
- **The Root Path of the Hero.** With and without the flag coincided to 0,00 cm in all frames of nine takes of the script: wall in the forehead, at an angle and step, a man, a movable stand in the yard. Doubles of the table at the end of the same scenario diverge (the first difference 0,01 cm in the frame of the contact, further to 91 cm: in one run the hero circles the table, in another rests), although the table is put anew before each take. The same doubles of the table in the fresh game coincided to 0,00 cm: a pair of normal and slow-motion doubles with and without a flag, and before that four variants of one take - twice without a flag, with a flag in zero shapes and with a flag in response 11,7°. So the answer doesn't change the way; the discrepancy gives the state remaining from the previous doubles with answers. What exactly is not clear.
- **False answers.** Running along the routes of the `stairs_up`, `stairs_down`, `doorway`, `tavern` booth with the flag: no `bump` events, even with zero force. Routes are short: 14 frames run on the stairs in each direction (1,7 m, 40–46 cm height), 23–27 frames in the door and tavern. There is no long staircase in the test environment.
- **No flag**  `bump` events and no answers.

**Shooting.** Wall - in 9:00 due to left shoulder of the hero (`cam follow 300 120 240`): at noon the wall is in the shade, and the camera on the right goes inside the roof. The man on the side. The table test bench is in the tavern, the tracking camera there rests on the pole; table is taken with a fixed camera on the side (`cam at`). A pair of tables for the roller shot in a fresh game, the other pairs – one scenario. The videos "Was | Became" at normal speed and three times slower lie outside git, on the storage: `anim/2026-11-15-run-bumps/`.

**Not done.** Audience sound unchecked. Running in place against the wall remains. The hero's hands do not swing: he has no living frame.

## Open questions

- **Running in place in the wall stays.** The answer works once at the beginning of the contact, then the hero runs on the spot, as now. To remove this means to change the cycle of running in the stubborn hero, that is, the sense of control. This is not part of the 2 step; the decision is for the user after the first clips.
- **Hands of a hero.** Without a live frame, the hands do not swing when struck. Whether to give the hero a frame is a separate solution with a price: 24 bodies that push objects. The 2 step is not included.
- **The staircase sample is small** — 15 lift-up.  1 task test bench drives a long ladder running.
