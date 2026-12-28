# Character physics for falls, collisions, hands and parkour

Status: Plan accepted by the user 2026-11-14; step 1 in work, its view on the level, on the slope and at the wall accepted 2026-11-15;  2 step has a signal and a body response, but the user did not take the view (2026-11-15): the answer is almost invisible; at the step 3 made the first circle - hands to the wall, the stand of the resistant and feet against the wall, the view is accepted by the user 2026-11-15. Reason - a user's question about Active Ragdoll.

Plan on how the hero’s body and NPC respond to the world: falls, defending with his hands, responds to a collision on the run, puts his palm on the obstacle, passes a fence and ledge without stopping. Bodies and motors are described in [physical](physics-ragdoll.md), blows in [close-fight](physics-melee.md)movement, in [CharacterVirtual](physics-character.md). Why the body does not stand on its physical legs — [battle-report](<../reports/Физическая боёвка и персонаж.md>). Complete architectural revision of Active Ragdoll, `Reach`, `Wall-Stop`, `Brace` and lift — [smack Active Ragdoll v2](../reports/physics/2026-12-02-active-ragdoll-v2/README.md).

## Three layers

The player sees one "living body, and"in the engine there are three layers. Each step of the plan tells you which layer is responsible for what.

1. **Animation** sets the intention and timing: running, jumping, hitting, swinging. Clips recorded in advance.
2. **Procedural layer** adjusts the pose to the geometry: IK of the legs and hands, tilt, look, fitting the clip to the ledge.
3. **Motors** they respond to the forces and take the whole body when it has lost support.

The root of the standing body always leads `CharacterVirtual`. Motors only touch chains above the pelvis while the body is on its feet.

## How it works now

The 1 step is made in the engine, and the view on the flat is taken by the 2026-11-15 user: the knocked-down man falls with protection. The slope and wall were taken the same day, the stairs were not removed. Step 2 made in the engine: signal from the result of the move and the response of the body; view not accepted - the inclination of the body under the running cycle is almost not visible. The first round of the 3 step is made in the engine: hands to the wall, a stand instead of running in place and stops at the wall; user-accepted 2026-11-15. Step 4 not started.

**Motors.**

- Living people in 20 m from the hero (exit beyond 22 m) have a kinematic framework of 24 capsules that follows the final pose.
- The hit of an arrow, blade or fist makes the affected chain dynamic, and the motors pull it back to the animation: `Ragdoll::queueHit` ([ragdoll.h](../Jivat/common/physics/ragdoll.h)). Physical posture is drawn separately from the posture in which hits are considered.
- Knockdown – `Npc::knockDownMelee` ([npc_damage.cpp:199](../Jivat/common/world/objects/npc_damage.cpp)) and `Ragdoll::knockOff`. He's acting on a hero.
- At Ragdoll birth, motors hold the corners of the joints of the last live frame (`fadeTargets`, [ragdoll.cpp:896](../Jivat/common/physics/ragdoll.cpp)) and go out in parts (`fadeTiming`).
- A conscious person knocked down leads the body to `S_BRACE_*`, after touching the arm or torso, to `S_BRACELAND_*` in the same direction if the record is recorded. The springs of the hand are harder after touching it (25 Hz instead of 6), the limit of the moment is inferior; neck yields after touching the torso. Without the second entry with the previous profile and `armsStiff=6`, the fall is beaten the previous one (`[GAME] ragdoll_brace`, [body](physics-ragdoll.md), [`ragdoll_brace.h`](../Jivat/common/physics/ragdoll_brace.h)).
- Lift – `Npc::recoverRagdoll` ([npc_ragdoll.cpp:159](../Jivat/common/world/objects/npc_ragdoll.cpp)): `S_WOUNDED` or `S_WOUNDEDB` by whether the body is on its back.
- Full body on motors is only as a test bench experience: `Ragdoll::configureBench`, `Full` and `Chain` modes, pelvis kinematic or dynamic.

**Contacts on the run.**

`MoveAlgo::tickCharacterVirtual` transfers the result of the move to pure `game/bumpsignal.*`: the obstacle and loss of at least 25 % of the move give rise to contact.  `u` impact rate - average accepted forward speed over previous 300 ms × cosine angle to minus normal; force `clamp((u−200)/200,0,1)`, speeds cm/s. Reaction only at the beginning of contact, with pause 500 ms, in a person on the ground outside attack, block, evasion, roll, `meleeStep`, lying down, ragdoll and interactive subject.  90/130/165 cm rays distinguish between `wall` and `waist`, `clipNpc` gives `person`; another person gets `pushed` ×0,8. `Npc::bumpReaction` gives a push to the springs of the cut of the passage `Flinch` (`Flinch::bump`, its rigidities): the wall and the person body throws, over the obstacle to the waist it folds forward, the head lags behind; people with a living frame push also goes to the motors; sound — `M_FALL_SMALL`. Forms - `Flinch::BumpForm`, in the test environment `bump-form`. `[GAME] bump_reactions=0` (Marvin `toggle bump_reactions`,  `BUMP_REACTIONS=0` booth) switches off signal and log `bump`; state temporary, root, AI and saves former. Contract – `gothic-bump-contract`, motion comparison – step scenario and `npc-day-parity`. The hero still doesn't have a living frame.

**Hands to the wall and the test bench of the resistant** (step 3). Next to the incision signal is considered pure `game/reachsignal.*`. "Now hit": while the average forward speed from 200 cm / s, two beams on the way on 130 and 90 cm give time to impact; at 0,25 s and the speed of approach from 200 cm/s, free hands go to the obstacle. "Stick": the body asks for a move, and less than 15–45 % of it goes either way; weight goes beyond 150 ms. The `Reach` posture (the last in `Pose`) is a posture that seeks the surface with the rays from the shoulders, puts the palm on a point and holds it in world while the body test benchs or runs up; the elbow folds down and out, the fold of the wrist is no more 75°. The hand is occupied by a weapon, torch, object and conversation. By weight, the "resist" pose is mixed with the clip of the rack (`Pose::setHalt`): the animation of the run under it goes further and asks for the move, root, input and AI the same steps do not sound. With palms on the wall, the 2 pitch kick comes in the shape of a `braced` - chest to hand, not from the wall. The new body of the hero opens his palm (`RenderRig::Hands::openLeft/openRight`);  Gothic body rests on fists. No man and no man can test bench on the table, but only the table. `[GAME] wall_reach=0` (Marvin `toggle wall_reach`,  `WALL_REACH=0` booth) shuts everything down; contract — `gothic-reach-contract`. **Stop by the wall** (`[GAME] wall_stop`, default 1, only hero: the)controller leads the body, resting not strictly on the forehead, along the wall - 75 cm / s with 13°. If the wall is flat on 45 cm in both directions from the body, and the hero goes to it no further than 25° from the perpendicular (releases on 30°), his move asks only for a path into the wall, and he test benchs. Further 25°, at the door, corner of the house, pole and niche, it slides as before. It is the only part of the step that changes the movement of the hero, not just the look; switch - `wall_stop=0`, Marvin `toggle wall_stop`, test bench `WALL_STOP=0`.

**Procedural layer** ([`graphics/mesh/`](../Jivat/common/graphics/mesh)).

- `FootIk` puts the feet of men and four-leggeds on uneven ground.
- `Lean` and `LeanAccel` tilt the body in a turn, on a slope, during acceleration and braking.
- `Flinch` throws the top of the body from the impact, `Gaze` turns its head to the interlocutor.
- IK the hands are in two places: `QuiverHand` (hand to quiver over animation) and the hero's render-rig hands. The solver - `twoBone` in [ikmath.h](../Jivat/common/graphics/mesh/ikmath.h).
- `Reach` puts your palms on an obstacle, `Pose::setHalt` shows a stand instead of running in place (step 3).

**Climbing and falling.**

- `Npc::tryJump` ([npc_motion.cpp:405](../Jivat/common/world/objects/npc_motion.cpp)) looks at 55 cm forward, the beam finds the height of the ledge and checks the path. Heights are taken from the guild tables `jumplow_height`, `jumpmid_height`, `jumpup_height`.
- Modes – clips Gothic: low and medium ledge, jump with hanging and pull-up. They all start from a place on the jump key. There is no jumping over the obstacle and climbing from the run.
- Living body in deep fall plays clips `S_FALLDN`, `S_FALL`, `S_FALLEN` and gets damaged `takeFallDamage`. Ragdoll's not in this way.

**Budget** ([stage-measurement 0](../reports/melee-physics/2026-10-23-stage0/validation-notes.md)).

| What's on the engines | p95 step | Loss of loss FPS | Conclusion |
|---|---|---|---|
| 10 chain, 60 Hz | 0,706 ms | 0,63 % | fit |
| 2 full body, pelvis kinematic, 2 step | 0,722 ms | 2,60 % | fit |
| 10 full-body, 60 Hz | 1,313 ms | 5,84 % | fitless |

Thresholds: p95 step no greater than 2 ms, loss of FPS no greater 5 %.

**Skeleton.**

- The new skeleton MPFB is only rendered: it draws the body of the hero, and his posture each frame is counted from the final pose Gothic ([skeleton](../reports/engine/2026-11-modern-skeleton/README.md), steps 1–3 made for the hero).
- Animation, IK, hit zones and ragdoll with motors live on the skeleton of Gothic - the hero and everyone else NPC.
- The physical pose is mixed into the final Gothic (`renderedPose`, [mdlvisual.cpp:220](../Jivat/common/graphics/mdlvisual.cpp)) position, and the hero's rig takes it from there. Therefore, the motor reactions are visible on the new body without separate work.
- There is no query for bone for a role in the engine: Ragdoll looks for bones by substringing the name Gothic, such checks in `ragdoll.cpp` are about 70. Their transfer is a step 4 of the skeleton plan, it is necessary in any case.

**Beasts** live on the common joint table, only people have a reaction to the blade. This is 5 [physics](physics.md) and is not included in this plan.

## How other projects do it

Brief overview; each step will have its own note with numbers.

- **Euphoria** (GTA IV, RDR2) — behavior layer over a conventional physical engine. Rockstar it's only part of an animation system that enhances physical reactions ([interview](https://wccftech.com/rockstar-euphoria-evolved-rdr2/)). According to the secondary source, in GTA the number of bodies under Euphoria was limited to three ([gta.wiki](https://gta.wiki/w/Euphoria)). This fits with our measurement: two complete bodies fit, ten no.
- **Physical animation in Unreal**, forum-trap:
  - motors don't fit in the pelvis ([discussion](https://forums.unrealengine.com/t/how-to-play-physical-hit-reactions-on-whole-mesh-including-the-pelvis-legs-arms/1941139));
  - reaction to a blow argues with ragdoll death ([discussion](https://forums.unrealengine.com/t/hit-reaction-ragdoll-conflict/394832));
  - brute force ([discussion](https://forums.unrealengine.com/t/physical-animation-component-hit-reaction-troubleshooting/115634)).
- **Hands to wall** make rays and IK of two bones. Traps: Trembling at the touch point and palm that slides on the wall rather than standing on it ([once](https://forums.unrealengine.com/t/character-limb-placed-against-environment/148815), [two-way](https://forums.unrealengine.com/t/character-arms-touch-obstacles/380863)).
- **parkour**  Game Animation Sample from Epic and in plugins: obstacle measured with rays, clip selected by height and speed, the movement of the root is adjusted to the ledge points ([Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/game-animation-sample-project-in-unreal-engine), [FAQ plug-in](https://coda.io/@aurora-devs/documentation-replicated-traversal-system/faq-14)). Trap: After transferring the clip to another skeleton, the ledge point moves away and the body passes through the edge ([discussion](https://forums.unrealengine.com/t/game-animation-sample-traversal-animation-retargeting-problem/2495687)).
- **How a man falls.** In experiments with a forward drop, the triceps are turned on approximately 119 ms before touching, the biceps - for 98 ms, the elbow at the time of touch is bent (about 129° extension) ([article](https://www.aminer.org/pub/640474f690e50fcafdc09c70/the-timing-and-amplitude-of-the-muscular-activity-of-the-arms-preceding)). According to the search summary, the palms touch the ground in all falls forward and almost simultaneously with the pelvis; the source of this number will compare the step note 1.

## Frames

Not included in the plan:

- **physical-foot** trained Walking Policy: This is a different game and does not fit into the budget;
- **climbing**;
- **frame-making**: all clips are recorded in advance, on top of them works IK (user decision 2026-11-09);
- **rigging-network**: they are not physical bodies.

## Rules for all steps

- **Included by default**, switch at each step is different: `[GAME] <флаг>=0`, Marvin `toggle`, variable test bench.
- **The hero doesn't lose control.** While he is on his feet, the reaction takes only the upper body and lasts no longer than 300 ms. The time from press to move does not change; it's measured.
- ** NPC movement does not change.** Standing body reactions are just a species: root, navigation, and policy observations remain the same. The `npc-day-parity` test bench must converge.
- **Budget:** thresholds from the table above, the number of simultaneous reactions is limited, close to the camera - the first.
- **Bone by role.** The new code asks for bone by role (pelvis, chest, shoulder, elbow, hand) rather than name Gothic. This is how he survives the transition of people to a new skeleton. Old checks by name this plan doesn't rewrite.
- **First, study.** Each step begins with a note in `reports/physics/`: a reference with numbers, other people's solutions, engine spaces, method of acceptance.
- **Acceptance – "Was | Became" by the user’s eye**, off-frame.
- **Who's doing it.** Poses, clips, IK passes, shooting and their revue makes Claude. Engine bundles, flags, contracts and test benchs without an assessment of the type go to performers on the usual routes.

## Decisions

User, 2026-11-14 ("Accept"): All six Claude offers accepted.

1. **The frame.** Three layers; balance on physical legs and physical climbing is not.
2. **Fall of a hero from a height.**  1 only makes a knockdown. Leave clips Gothic or transfer to ragdoll with protection above the threshold - decided after clips of the step 1.
3. **Hitting.** Only the species: no damage, no balance scale and no loss of control; first is the hero, then the people next to him. The collision with NPC is not considered an attack: the push shoulder from the fight has already been removed as someone else's Gothic.
4. **Parkour moves.** Climbing from the run to the same heights that Gothic allows from the spot, and jumping through the low fence. There are no new heights, running on walls and new achievable places: what is closed in the original, remains closed. Only a hero.
5. **Procedure.** 1 → 2 → 3 → 4, price-up.
6. **Skeleton.** We do not expect to transfer all NPC to a new skeleton, both cases are going side by side.
   - The 1 and 2 steps are taken on the skeleton of Gothic and work immediately in the hero and in all people.
   - In step 3 search for the target for the palm is common, and the hand is bent by two solvers: the rigg hands of the hero and the Gothic bone at the hand NPC.
   - Step 4 is only a hero. The initial movements of Kimodo are stored, the transfer to the skeleton is automatic, so when changing the skeleton, the clips are reassembled.
   - When people move to a new skeleton, protective postures (three to four, data) and chain selection are transferred from this plan;  Gothic bone solver is leaving.

## Plan and log

| Step | What | Layer | Size | State |
|---|---|---|---|---|
| 1 | Fall with protection | motors | small | [note-book](../reports/physics/2026-11-14-fall-bracing/README.md) ready 2026-11-14; poses (1 task) and engine (3 task) are done 2026-11-14; numbers selected by clips; rollers on a flat, on a slope and at the wall accepted 2026-11-15; ladder not removed |
| 2 | Running-mashing | process layer and motors | small | [note-book](../reports/physics/2026-11-15-run-bumps/README.md) ready 2026-11-15; the signal and response of the body are made and remain the basis;  2026-11-15: the answer is almost not visible, hands and running stops are gone 3 |
| 3 | Hands to obstruction and stop running | IK posture | middle-class | [note-book](../reports/physics/2026-11-15-reach-wall/README.md) ready 2026-11-15; the first circle is made by 2026-11-15: hands to the wall, a stand instead of running, an open palm at the new body of the hero, a stop against the wall; view 2026-11-15; there was a table, a man, a battle stand against the wall |
| 4 | parkour | animation | big-time | [study note and specification](../reports/physics/2026-12-02-traversal-and-falls/README.md) ready 2026-12-02 (together with the tails of the 3 step and the drop from a height in the `RagdollFall`) |

15  2026, 1 step: `armsStiff` and command added `brace-profile arms stiff <число>`. The hand reaches at 6 Hz, after its touch tenses at 25 Hz. By selection by clips, the limit of the moment was almost not used: for 80 ms from the brushes to the body of the spring 6 Hz did not have time to gain strength. With stiffness, the head strike forward decreased from 3,3–3,9 to 1,8–2,6 m / s (without protection 5,1 m / s). Default values: `armsDrop=0.25`, `armsLevel=0.70`, `armsRest=0.25`, `armsTorque=90`, `armsStiff=25`, `legsFront=1`, `landHold=0.12`, `landYield=0.30`, `landTorque=10`; former. The contract checks both engine springs and saves the old hashes of one pose on a clearly defined previous profile with the engine `armsStiff=6`.

### Step 1. Fall with protection

**Goal.** The knocked down falls like a man who defends himself: hands go to the ground, elbows bent, head pressed. After touching, the body relaxes.

**How.**

- When knocking down, the motors lead the body not to the corners of the last frame, but to the protective posture. Pose chooses the direction of falling: forward, backward, sideways.
- Poses – three or four author’s, made in Blender on the skeleton of Gothic and lie in a data file.
- The hands come out in the pose for 0,25–0,3 s and stand still no later than 0,1 s before touching. After touching the palms or torso, the motors go out.
- Hands need their own motor profile: the current torque limit gives a turn to 90° only for 0,4 s a new engine ([step-note](../reports/physics/2026-11-14-fall-bracing/README.md#engine-capabilities)).
- The dead and the stunned unconscious do not defend themselves; their path remains the same.

**Engine gaps.** Entrance of target posture `Ragdoll`; hand-bench; palm-touch.

**Disable switch.** `[GAME] ragdoll_brace`.

**Checks.** New cases in `gothic-ragdoll-contract` (goals are finite, motors are removed after fading, save without muscles). Stand `ragdoll-brace`: falling forward, backward and sideways on a flat, on a slope, against a wall and on stairs.

**Ready when.** Clips of four directions accepted; your hands don't pass through the ground; body doesn't fall "board"; the budget is held with two falling bodies.

**Risks.** Hard motors give you "zombies"; misdirection; ragdoll birth defense.

### Step 2. Running-mashing

**Goal.** The body that runs into a wall, furniture, or other body responds with its shoulder and chest. The strength of the response depends on the speed.

**How** ([step-note](../reports/physics/2026-11-15-run-bumps/README.md)).

- The signal is counted from the total of the controller's move in `MoveAlgo`: the move lost forward speed, and there is contact with the non-gender or the person who explains it.
- Impact speed - the average forward speed for 0,3 s multiplied by the cosine of the angle between stroke and normal. Response strength is continuous: zero to 200 cm/s, one from 400 cm/s. Step (up to 196 cm/s) does not give an answer.
- The height of the obstacle is given by the rays at the level of the thigh, chest and head: a wall or an obstacle in the waist.
- The hero and all people respond with a procedural passage along the waist, chest and head: from the wall the body bounces, above the table folds forward. In people with a living frame, a chain on motors (`queueHit`) is added to this, as from a blade strike.
- One response to the start of contact, the next one is no sooner than via 500 ms. Sound is a thump.

**View not accepted** (user, 2026-11-15): the difference in the "clips was | became" is almost invisible. He waited for his hands in front of the wall, and he stood in front of it and he stopped running; step 3. The signal and response of the body remain its basis.

**Done.** Normal obstacle, signal function, log `bump`; response of the body - the springs of cutting in the passage `Flinch` with their rigidities, the push on the motors in people with a living frame, the sound. **It's left.** Audience sound unchecked; there is no long staircase in the test environment: there are no false answers on short routes (by 14 frames running on the stairs).

**Disable switch.** `[GAME] bump_reactions=0`, Marvin `toggle bump_reactions`, test bench `BUMP_REACTIONS=0|1`; default 1.

**Checks.** Signal Contract: Speed, angle, and body state give response strength or zero. Stand `bump`: hero in the wall under 90° and 45°, step, along the wall, in the table, in the person, on the stairs running, in the door. `npc-day-parity` fit.

**Ready when.** Clips accepted; the path of the hero’s root with and without the flag coincides; there are no false answers on the stairs, in the doors and narrow passages.

**Risks.** Answers at every step and door; quivering run wall. The cycle of running in place at the stubborn hero step 2 does not remove.

### Step 3. Hands to obstruction and stop running

**Goal.** The runner puts his free hands in front of the wall, his palms stand on it, his elbows bend under his body, his legs stop. While the key is pressed, it stands, resting, and does not run in place.

**How** ([step-note](../reports/physics/2026-11-15-reach-wall/README.md)).

- Two signals next to the 2 step signal. "Now it hits": beams along the way at the height of the chest and thigh give time to hit; hands begin to rise beyond 250 ms. "Resisted": the requested move is lost by 85 % or more.
- Stopping a run is just a sight. The animation of the run remains logic and asks for a move, and the clip of the stand is shown: the pose is mixed by weight "resisted" for 150 ms. The sound of steps is being silenced at this time.
- The new `Reach` posture passes looking for the surface with the rays from the shoulder: straight, then down under 30° and 55°.
- Before touching, the hand is removed no further than 90 % of the length of the (arm elbow 129°). After touching the point is held in the world: palm standing, elbow bent.  150–200 ms input, 200 ms.
- The hand turns palm to the surface, the fold of the wrist is no more 75°.
- Only the free hand works: the weapon, the torch, the object and the conversation occupy it.
- Decisor one, on the bones Gothic. The hero's wrists render rig go behind his wrists Gothic (`RenderRig::Hands::world`).
- Not in the first circle: palm per person; touching the wall on the go - after the clips of the first circle, with frequent operation, it looks mechanical.

**Done** (first-round, 2026-11-15). Both signals with a contract, test bench instead of running and step jamming, `Reach` pass, palm open in hero's rig, `braced` body shape, script and numbers. Stop at the wall is enabled by the user's decision 2026-11-15. View of the first circle accepted by user 2026-11-15 ("Accept") on the clips "was | became". **It's left.** Hand on the table lid needs (the tilt of the body); battle-test bench; touching; longstair.

**Disable switch.** `[GAME] wall_reach=0`, Marvin `toggle wall_reach`, test bench `WALL_REACH=0|1`; default 1. Stop against the wall: `[GAME] wall_stop=0`, Marvin `toggle wall_stop`, test bench `WALL_STOP=0|1`; default 1.

**Checks.** Signal contract; side-by-side and back-by-side scenario; number from the (note paper gap, shift after touch, elbow, wrist, root path); `npc-day-parity`.

**Ready when.** Clips accepted; palm doesn't quiver or slip; jolly-handed; root path with and without flag; on stairs, in the doors and along the wall, hands do not rise.

**Risks.** Collision is coarser than the visible mesh, and the palm hangs in the air or sinks; quiver fine-piece; hands closed from the player's camera; quiver movable.

### Step 4. parkour

**Goal.** The obstacles that Gothic allows to pass through the stop and jump, pass from the run. No more achievable places added.

**How.**

- Measuring the obstacle extends `tryJump`: height, thickness, height of the ground behind it.
- The course selects the table by height, thickness and speed. No place or landing - the previous jump remains.
- Clips - their own, from Kimodo, according to skill `own-animations`.
- The clip is adjusted to the obstacle: the root path is stretched so that the palms come to the edge, and the hands bring IK out of step 3.
- Motion list - decision 4.

**Engine gaps.** Measurement of thickness and ground behind the obstacle; root-fitting;  `MoveAlgo` state for new moves.

**Disable switch.** `[GAME] traversal`.

**Checks.** Measurement and move selection contract.  `traversal` test bench: fences 0,8 and 1,1 m, ledges of three heights. Achievability reconciliation: on the checkpoint list, the new path passes where it was and nowhere else.

**Ready when.** Clips of each move accepted; matching; camera.

**Risks.** Leg point leaves after transferring clip to skeleton; circuit breaks down; clips under the current skeleton are temporary, so the step note decides what skeleton to make them.

### Log

- **2026-11-14.** Plan proposed: three layers, four steps, six solutions waiting for the user. Sixth, about the skeleton, added on the same day.
- **2026-11-14.** The user accepted the plan and all six proposals. Next – a step study note 1.
- **2026-11-14.** [Step note 1](../reports/physics/2026-11-14-fall-bracing/README.md): standard of falling with numbers, other people's decisions, five engine spaces, method and acceptance. Correction to step 1: hand out in pose - 0,25–0,3 s, not 100–150 ms; the motors of the hands need their own limit of moment.
- **2026-11-14.** The 1 (step engine task 3). Done:
  - entry of the `Ragdoll::brace` pose and choice of the throwing position;
  - arm and neck with a touch ledge;
  - one table of `RagdollBrace::Profile` numbers and a test bench command `brace-profile`;
  -  `[GAME] ragdoll_brace` flag, `brace` field in `knockdown` and `brace` event with drop measures.

  Figures:
  - Synthetic human contract: without gravity, shoulders and elbows enter 15° from pose to 0,283 s, to 0,3 with error 7–8°. Throwing forward on flat ground: with a pose, the brush touches for 683 ms, the torso for 733 ms; without torso posture for 733 ms, brushes for 783 ms. Four real postures are pressed to the limits of the joints no more than on the 0,004°.
  -  `knockdown-launch` booth at `RAGDOLL_BRACE=1`: all 60 knockdowns – `S_BRACE_B` (front impact). Medians: brushes 367 and 483 ms, torso 417 ms, head impact 1,88 m / s  49° and 21° elbows, brush under the support of 0,42 cm. Shoulder, forearm and hand weights – 1,64, 1,08 and 0,37 kg. There are no ups in this scenario: the scene is cleared through 900 ms, so `wait_ms` is not measured here.  `=0` — 60 knockdowns with `brace=none`, no `brace` events.
  - Lift - one knockdown `melee-posture-npc`: at `=1`, the posture of `S_BRACE_B`, `wait_ms` 2133, with `=0` — 2533, both are not forced.
  - `npc-day-parity` merging-base; A drop without a posture in the contract is equal to a `main` print on Mac and Linux.
- **2026-11-14.** Step engine review 1. Pre-emptive contact Jolt (the surfaces are still separated) is no longer considered a touch if the gap does not close for a step: the hand in a centimeter from the table would not give way in vain. The `knockdown-launch` median didn't move from that. The contract now sees both joint motors, targets at each step of entering pose and touching the torso; the angle is measured through `atan2`, not `acos`, so the position is pressed by 0,004°, not noise 0,04–0,06°.
- **2026-11-14.** Base without protection: the `JIVAT_BRACE_MEASURE=1` bench variable at `ragdoll_brace=0` writes the same measures with `"pose":"none"`. Stand `ragdoll-brace-look`, `WORLD=NEWWORLD.ZEN`, 12 doubles: 4 side × 3 view.
  - `=1`: 12  `brace`, `S_BRACE_B`, `F`, `R`, `L`, three. Medians: head hit 1,11 m/s, torso 600 ms, brushes L/P 858/550 ms, `wait_ms` 2067; forced lifting - 1 from 12.
  - `=0` with variable: 12 of events with `none`. Median: head 3,41 m/s, torso 617 ms, brush 583/567 ms, `wait_ms` 1850; no forced upswings.
  - Head impact without protection with protection, on the sides back 3,66 → 1,23 m/s, forward 5,14 → 3,76, right 2,55 → 0,66, left 3,40 → 0,62.
  - Brush before torso: without protection - 12 from 12, with protection - 6 from 12. Hands and torso touch together (417 ms). Go hand before torso on 70–80 ms. When falling to the left, both hands come after the torso: 1,15–1,63 vs. 0,6 c. The far hand comes to the right via 1,5–2,8 s. No profile numbers were selected under the form.
- **2026-11-14.** Second phase of protection: the first frame of `S_BRACELAND_*` of the same direction is taken along with the first pose. Touching the forearm, hand, fingers of any hand or torso triggers the transition of current goals for 0,18 with the help of the scalp; without touch - in 0,7 from birth. Hands hold 35 % still 0,2 with the ledge; legs in the second phase are conducted in any direction with a limit not lower than "mass × 14" on 0,25 with and a ledge behind 0,45 s. Before the foot is touched, select `legs front|back|side` (0/1/1). New numbers do not work without a second record; death removes both phases, save format and `brace` field from `knockdown`.  `brace` event gets `land_ms` and `land_pose`; details - [body](physics-ragdoll.md), Profile Keys — [test bench](../scripts/bench/README.md). Selection of numbers and acceptance of the type remain with the user.
- **2026-11-15.** The user took the 1 step rollers on a flat ("was | one | pose two"poses, four directions). Positions put in the working content of the game Mac. After the reception ([note](../reports/physics/2026-11-14-fall-bracing/README.md#acceptance-of-the-2-circle-and-what-after-it-2026-11-15)):
  - Damage from impact to the ground in a knockdown on an even level is zero and with protection, and without: the fastest contact 5,15 m / s is the height of 1,35 m, below the threshold of the guild.
  - Long side climb broken down. The long-range motors run to 1,6 s, then the body rolls another 0,4–1,1 s. With `armsRest` 0,1 c and `armsYield` 0,2 with even waiting for lift returns to the previous (1884 opportunistic 1850 without)protection, there are no forced uplifts (0 from 12 against 1 from 12). The default numbers did not change: waiting for the user's eyes on the video "accepted | hands let go earlier".
  - Slope and wall filmed by script `ragdoll-brace-places`. On the slope, the head blow falls in one and a half to five times. Forward to the wall, the defense does not give anything: the second pose is made underground, the head hit is the same, 2,4 m / s. On the slope, the body with protection waits longer (up the slope of 1,6 → 2,2–2,8 s), early let go of hands is not a cure. Stairs not removed: the search for places gives stairs inside houses, the city steps look like a grassy slope.
- **2026-11-15.** User accepted early release of hands ("Yes, change") on the video "accepted | hands let go earlier". Default numbers `armsRest` 0,25 → 0,1 s `armsYield` 0,4 → 0,2 s No forced rises on the level (0 from 12 vs 1 from 12), expecting 1884 ms to rise against 1850 without protection; no-lose.
- **2026-11-15.** The user took rollers of the slope and walls. Physics step with two simultaneously falling bodies: p95 1,62 ms with protection and 1,73 ms without it at the threshold of 2 ms (measurement on a busy machine). Open step 1: staircase, falling forward into the wall, late climb on the slope, debt [#1382](https://github.com/kaifaty/GothicAI/issues/1382).  2 solution – the fall of the hero from a height – now for the user.
- **2026-11-15.** [Step note 2](../reports/physics/2026-11-15-run-bumps/README.md): standard of cutting with numbers, other people's decisions, what the engine knows, measuring "as now", method and acceptance. Hero speeds: 332 cm/s (263–435), step 140 cm/s up (to 196). Now the root stops in one or two frames, the running cycle plays in place, the body tilts back to 2,5–4° via 130–270 ms. Amendments to the step 2:
  - the signal is taken from the result of the controller’s movement, not from the listener of contacts: he does not see the walls of the world or people;
  - the hero responds with a procedural passage, not `queueHit`: the hero does not have a living frame;
  - the response force is continuous, the threshold at the angle is replaced by a cosine in the impact velocity;
  - height of the obstacle is taken by rays: the point of contact at the vertical wall lies in 8 cm from the stops.
- **2026-11-15.** The engine part of the 2 step: the result of the stroke carries a separate horizontal normal of the obstacle and a sign of a mobile body, including the steps and the person from the `clipNpc`; `steepContact` former. `game/bumpsignal.*` stores the received speeds for 300 ms, the beginning of contact and pause 500 ms, gives `u`, angle, loss and strength. `Npc::bumpReaction` receives `wall`, `waist`, `person` or oncoming `pushed` and causes `flinch` with predetermined stub numbers.  `[GAME] bump_reactions` (default 1), Marvin, `BUMP_REACTIONS` and `bump` event near the `brace`; contract — `gothic-bump-contract`. Root, AI, protocol, and saves don’t change. View, sound and reception remain a separate task Claude.
- **2026-11-15.**  2 step view: stub replaced by body response. In the `Flinch` passage, separate cutting springs (`Flinch::bump`, `Flinch::BumpForm` forms) appeared: peak through 55–80 ms, to 300 ms the remainder is less 2°;  `Flinch` numbers for blade strikes are not touched. In the first comparison on frames, the forms are reinforced one and a half times: with the force of 0,5, the body goes to 12° from the wall. The man who is being pushed responds as he runs; people with a living frame push and motors. The path of the hero’s root with and without the flag coincided to 0,00 cm in nine takes against the wall, a man and a movable rack; doubles of the table at the end of a long script diverge, the same doubles in a fresh game coincide - the reason is in the state of previous doubles, not clarified. On shorter routes, the test bench (stairs up and down, door, tavern) has no `bump` events. In passing: signal speed ring 300 → 64 recording, in the contract the exact limits of the pause and the threshold of loss. [Numbers and scenario](../reports/physics/2026-11-15-run-bumps/README.md#type-of-response).
- **2026-11-15.** The user did not accept the 2 step: It is visually "difficult to distinguish the difference."; he expected the hero to put his hands in front of the wall, to lean into it and not to run in place. PR  2 step is infused as the basis. User's solution: Doing hands and stopping running with one job is a step 3. [Step note 3](../reports/physics/2026-11-15-reach-wall/README.md): hand 150–250 ms, hand before touching at 90 % arm length; stopping the run is possible only by the view, because the hero’s course is the animation itself; the wall is spoken of in advance by the rays; hand solver one, on the bones of Gothic, the hero of the wrist rig go after him. Amendments to the 3 step: it included a running stop; the switch is the flag of the `wall_reach` game, not the switch `JIVAT_REACH`; the answer of the body against the wall can change the sign when the hands on the wall.
- **2026-11-15.** First round of step 3.  `game/reachsignal.*` signals ( `gothic-reach-contract` contract), `graphics/mesh/reach.*` hand pass, test bench instead of `Pose::setHalt` run, open palm in hero's rig, body shape `braced`. Measured on the new body of the hero, running into the wall in the forehead: warning for 233–267 ms to stop the root, palms on the wall for 122–167 ms, gap and palm shift 0,0 cm, wrist to 59°, rack completely through 100–144 ms; root path with and without flag coincided to 0,00 cm in 15 doubles. There are no false lifts of hands in the test environments (stairs up and down, door, tavern) and on the run along the wall in 70 cm from it. Findings: "Resisted" should be counted along the entire passed move, and not on the loss of forward - otherwise the hero sliding along the wall seemed standing; the radius of the human capsule 8 cm, the root rises in 23,5 cm from the wall, so the elbows in the rack are bent to the wall 57–64°;  Gothic body hand – fist, palm opens only at the new body of the hero; the 2 step test bench point was uneven (the pillar and the window niche), the wall turned on the side of the wall 13°. Not done: palm on the table and on the person, the battle test bench against the wall. Open solution: when hitting the forehead, the controller leads the hero along the wall (75 cm / s with 13°), this is not treated with the form;  `[GAME] wall_stop` (off) stops the hero at a flat wall at an angle to 25° - this changes the movement, you need user consent. [Numbers and scenario](../reports/physics/2026-11-15-reach-wall/README.md#work-completed).
- **2026-11-15.** Stop at the wall is enabled by the user's decision (debt #1430 closed). Rule made in net `ReachSignal::flatWall`/`stops` with contract; the wall is checked by four glances - on the sides of the body and in 45 cm in both directions, so that the door and corner of the house in step from the hero leave the same slip.  Marvin `toggle wall_stop`, `wall_stop` event, column added `rc_stop`. Measurement of `WALL_STOP=1` vs. `0`: under 13° and 20° the hero test benchs (without a stop moves to 82–119 cm per take) under 35° and 45° and at the corner of the house the path coincided to 0,00 cm, the forehead differs by 0,15 cm, on the routes the test bench stop did not work once. The hands, the test bench and the stop are no longer dependent on the flag `bump_reactions`. Door joint not removed outside. [Table](../reports/physics/2026-11-15-reach-wall/README.md#work-completed).
- **2026-11-15.** The user took the form of the first round of the step 3 ("I Accept") on the clips "was | became": hands to the wall, a test bench instead of running on the spot, stop against the wall. Outside the first circle, there is a palm on the table lid and on the person, a combat rack with a one-handed weapon against the wall, touching the wall on the move, fists at NPC and the old body Gothic, a door joint outside and a long staircase in the test environment.
- **2026-12-02.** Completed [Active Ragdoll v2](../reports/physics/2026-12-02-active-ragdoll-v2/README.md) (PR #1966–#1991, default). Prepared [note-research and specification of stages 1–5](../reports/physics/2026-12-02-traversal-and-falls/README.md) to close the plan: (1) tails of the 3 step (hands on the belt obstacles/tables and a battle rack against the wall) (2) fall from height >5 m `RagdollFall` for all  `damageFall` precision and camera without `markCut()`, (3) engine foundation parkour (`TraversalSignal` 3-point probe `FrontLedge`/`BackLedge`/`BackFloor`, `150 мс` jump key buffer, `Motion Warping` root without teleport, external `Reach v2`, `[GAME] traversal`), (4) a complete set of new Kimodo clips (`T_VAULT_L/R`, `T_MANTLE_LOW`, `T_MANTLE_MID`) on `own-animations`, (5) `traversal` booth and Khorinis Achievability Verification. User decisions adopted 2026-12-02.
