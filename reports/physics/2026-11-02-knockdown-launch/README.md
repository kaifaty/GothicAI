# The birth of ragdoll and the drift of the stunned

## Study

**How is that.** A two-handed hit knocks a person: the top of the body goes away at the speed of the impact, the legs remain in place, the body overturns through the feet. In the game, the pulse of the impact is set by `Ragdoll::knockOff`: 1,4–2,6 m / from the top of the body, 40% pelvis. For the first 300 ms, free fall adds no more than 2,9 m/s (g × 0,3 s a free fall). In our diagnosis without binding the attacking median peaks for 300 ms - 2,4/2,7/3,5 m / s (pelvis / back / head). The defect gave 15,2/17,7/18,4 m / s, this is faster than the sprinter’s record (about 12,4 m / s). Acceptance threshold: median ≤4 m/s and no peak above 8 m/s.

**How other projects solve this.**
- Unreal. Ragdoll usually disables the response to the `Pawn` channel: live characters pass through lying and do not throw them ([forum Epic](https://forums.unrealengine.com/t/how-can-i-have-characters-ignore-a-ragdoll/1177214)). Trap: The character stops pushing the bodies at all.
- Unity/PhysX. The body born inside the collider is pushed out no faster [`Rigidbody.maxDepenetrationVelocity`](https://docs.unity3d.com/ScriptReference/Rigidbody-maxDepenetrationVelocity.html). This limit limits only the exit from penetration. Our push is different: contact with the kinematic body causes the ragdoll to move along with the surface of the arm (6,9 m / s center and 40 rad / s), and the limit of its ejection does not remove it.
- Urho3D/Bullet. To prevent the bodies from pushing each other, they put collision masks or filter the pairs in the colback ([discussion](https://discourse-urho3d.github.io/t/prevent-rigidbody-from-pushing-each-other/6638)). It is the same "all-or-nothing choice"as in Unreal.
- Jolt ([`ContactListener`](https://jrouwe.github.io/JoltPhysics/class_contact_listener.html)).  `OnContactValidate` denial is cached for a pair of bodies, and colbacks no longer come on it. Without colbacks, the discrepancy cannot be seen and the protection cannot be removed. `OnContactAdded/Persisted`  `ContactSettings`: `mIsSensor` removes the answer in both discrete path and in the CCD. In this case, the manifold sensors are cached, and `Persisted` comes every step, even in the still bodies. The `mInvMassScale` field in the kinematic body does not change anything: its reverse mass is zero.

**What our engine can do (by code).**
- Each `Ragdoll`, including live kinematic bindings, has its own collision group (`CollisionWorld::registerRagdoll`). The group does not change in `ensureMotors`/`restore`, so the pair "ragdoll - tie" can be identified by two group numbers.
- Layers: `C_Ragdoll` Ragdoll, `C_LivingBody` live binding, dynamic reaction binding `C_ActiveBody`. Live bindings do not collide with each other, so in close combat, the hands of the attacker are inside the target binding. New ragdoll target is born there, with penetration to 12 cm.
- Contacts go through `CollisionWorld::Impl::onContact` from workflows Jolt. Tables that change the main stream between `Update` can be read from there without locking.
- Space: No finite mass for kinematic contact. It remains only to clamping the speed after the step, and this would change the legal tremors by tying objects and lying bodies. They're being held by a "moving live capsules must transfer motion to a dynamic item".

**Choice.** Sensor only for the bandages that the new body touched in the first step, and only until the divergence. The pulse of the impact has already passed `knockOff`, and the overlap is an artifact that the bandages pass through each other, so the second time the impact is not considered to be a second blow. Rejected:
- ragdoll, as in Unreal: would have lost the push of the legs of the lying bodies;
-  `OnContactValidate` denial: pair's cache;
- `mInvMassScale`: it does not affect the kinematic body;
- speed clip after step: rules and legal tremors;
- delayed creation of ragdoll: changes the time of knockdown.

**Acceptance.** Native contracts on a synthetic skeleton: birth inside the bandage at 12 m / s, removal after separation, extraneous bandage, sleep in the overlap. Plus the double test bench in the game: the same experience that found the defect, by 20 knockdowns for every distance in ON and OFF.

## Outcome

- **Birth defense takes away the throw.** Close (30–40 cm): medians of pelvic/back/head peaks OFF 15,8/17,9/18,7 m/s, 20 from 20 above 8 m/s; ON 2,3/2,7/3,5 m/s, 0 of 20. Average (50–90 cm) the defect was also: OFF 11 from 20 higher 8 m/s, ON 0 from 20. Far (100–170 cm) protection is not enabled and ON coincides with OFF to the third digit.
- **The approach to 34 cm in duel is not explained by this experience.** Stunning on a flat spot and on the slope of the duel leads the target away from the source on 48 and 18 cm, without sliding and flying.
- **Found a separate defect of stunning:** second cycle (`T_STUMBLE`) in humans does not play in any of the 10 samples. The magnet and stunning did not change in this task.

## Reason

In the initial diagnosis, SLD_826 s `ITMW_2H_SLD_AXE` (W2H) knocked a stunned SLD_815: 20 knockdown per cell. Live bands pass through each other, so the new `C_Ragdoll` was born inside the `C_LivingBody` attacker. The kinematic body has an infinite mass; when penetrating to 12 cm and shoulder speed 6,9 m / s center, 40 rad / s Jolt transmitted the swing speed again. `knockOff` it's already transmitting the impact pulse, up to 2,6 m/s.

Median peaks COM in the diagnosis of pelvis/back/head for 300 ms with binding in 30–40 cm - **15,2/17,7/18,4 m/s**, 20/20 above 8 m / s; touch-contact — **2,4/2,7/3,5 m/s**; strapped 100–170 cm — **2,1/3,0/4,0 m/s**. Diagnostic code remains in `codex/knockdown-launch`, raw materials — `/mnt/shared/gothic-ai/knockdown-launch/diagnostic-20261102/`. His tracing into the working branch was not transferred.

## Protection

Every new non-kinematic ragdoll gets a birth phase for the first non-zero `Update`.
Contacts with live groups (`C_LivingBody`/`C_ActiveBody`) become sensors in this step; groups are kept to a step without touching.
Sleeping Ragdoll retains protection until the active part confirms the discrepancy; sensory contact does not write jolt or noise.
`[GAME] ragdoll_birth_guard=0` removes all protections, inclusion is valid for the next birth. Late strapping pushes with infinite mass, as before.

## Couples experience

Place and preparation are taken from `npc-probe.bench`: `NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02`, `corner right go 0`, W2H, `T_2HATTACKL` on 100 ms. Before `strike`, the target is rearranged without the accumulated root velocity and receives `stun ... posture`. In each 60 mode, fresh pairs: close/medium/far alternates 20 times. Near and far grains saved from diagnosis, medium — 84000–84019. The drift samples at the end of the same file are the same as in the separate `knockdown-drift.bench` (below).

`ragdoll_birth_peak` strip **center-of-mass** each part after each `Update` with dt>0Main stream after completion of workflows. The usual step is 1/60 s, inside it two collision step; the intermediate peaks between them are not measured. In the path of close combat, each individual is removed `Update`. Age is the accumulated time of physics, not frame/render time; one-on-body event after 300 ms. Back, top of all `SPINE*`. For each protected group, the first step of withdrawal is recorded; `null` it is still protected on 300 ms. Consolidated time - the moment of the withdrawal of the last group; OFF and lack of protection are not involved in its median. For peaks >8 m/s the contacted living parts from the native cache of contacts and their sign of protection are preserved; it is the observation of contact, not the proof of the sole cause of the impulse.

Runs: ON – `20261102T124900Z-on`, OFF – `20261102T141756Z-off`, 60 from 60 knockdowns. Raw materials on NAS in `/mnt/shared/gothic-ai/knockdown-launch/<метка>/`, not in git. Median and maximum of all parts in [`summary.csv`](summary.csv). Both runs were on `knockdown-launch.bench` from the committ `488ffb700`; the knockdowns in it coincide with the current file, and only the drift block has changed (see below).

| Mode | Distance | Knockdowns | Median pelvis / back / head, m / s | Head maximum, m/s | Above 8 m/s | Median de-protection, MS |
|---|---|---:|---|---:|---:|---:|
| OFF | 30–40 cm | 20 | 15,77 / 17,86 / 18,70 | 28,22 | 20 | — |
| ON | 30–40 cm | 20 | 2,33 / 2,65 / 3,48 | 4,73 | 0 | 183 |
| OFF | 50–90 cm | 20 | 4,87 / 6,50 / 8,58 | 22,36 | 11 | — |
| ON | 50–90 cm | 20 | 2,06 / 2,67 / 3,95 | 5,88 | 0 | 100 |
| OFF | 100–170 cm | 20 | 2,07 / 3,00 / 4,03 | 4,37 | 0 | — |
| ON | 100–170 cm | 20 | 2,07 / 3,00 / 4,03 | 4,37 | 0 | — |

Acceptance passed:
- OFF produces a defect;
- ON holds the median ≤4 m/s close, and no knockdown is higher than 8 m/s;
- the protection was never activated (the bandages did not touch the body at birth), and the peaks of ON and OFF coincide;
- in the middle cell, the defense removed 11 throws from the 20.

Median head ON close and far - 3,5–4,0 m/s: this is a fall and `knockOff`, not a tying push.

## Drift and 34 cm in duel

**Convergence on the slope is not reproduced. The second bar in humans in these samples does not play: 0/10.** The stunning from the rest in the coordinates of the duel was not enough to explain 34 cm. The initial approach cannot be attributed to the slip, fall or root of the second bar from this experience.

In the original `melee-posture.jsonl` (`/mnt/shared/gothic-ai/far-fight/far-fight-run/duels-002/run/`) between `stagger` on 338894 and knockdown on 340327 passed **1433 ms**. The SLD_815 target moved from `(65138,5; 2379,98; −12072,3)` to `(65193,8; 2295,54; −12219,6)`: **157,15 cm to the initial position of the attacker**, 157,34 cm horizontally and **84,44 down**. The attacker started in `(65184,6; 2315,5; −12179)`, at 64,48 cm below the target; it moved to 75,49 cm. The distance of the roots has been reduced with **116,23 up to 33,93 cm**. In 6/7 strokes, the magnet spent on 40 cm of waste, the minimum clearance of −50,27/−40,88 cm. Its target 18 cm - the gap of the enclosures; exit limit does not prohibit the goal from continuing to converge.

### New sample

A separate `scripts/bench/knockdown-drift.bench` from the same generator does not start knockdowns: five samples "evenly" and five "slope duel", mixed, grains 85000–85009. In both groups, `stun SLD_815_SOELDNER posture` is a hero; he's a second argument `stun-drift ... player`. SLD_826 laid-back 40 m. Target before stunning is freed from external control (`freeze ... off`), before that its AI and queue cleared. The checkpoint is "evenly" saved from the previous probe, the hero is set to the target in 120 cm.

`put-at <npc|player> <x> <y> <z>` puts on the ground by accurate X/Z with short rays from above; NPC stare. On the slope the initial roots after being tied to the ground and calming the hero: the goal of `(65138,50; 2377,71; −12072,30)`, the hero `(65184,75; 2315,17; −12179,72)`. X/Z the goal coincides with the duel, the hero differs less than 1 cm; target 62,54 cm above it. It is a putting on the ground from rest, without the preceding blow and the history of the movement of the original duel.

 `stun_drift` slices go ** 100 ms from 0 to 1600 ms**, 17 to sample: total **170/170**, actual time coincided with the requested. Zero slice - directly in front of the stun command, the rest - in the first suitable frame. The roots of both participants are preserved, the initial horizontal axis "goal-to-hero", the projection of the displacement on it, the horizontal module, height, animation, `stunned`, `isSlide()`, `isInAir()` and the original flag `meleeStunBeat` through the constant reading method. Plus means moving towards the hero. External control is turned off in all 170 slices;  100–1400 ms stunning is really active.

Median five samples, see:

| Group | Time, ms | To the hero | horizontal | Height | Animation |
|---|---:|---:|---:|---:|---|
| Exactly | 300 | −31,64 | 31,64 | −9,41 | `T_STUMBLEB` |
| Exactly | 700 | −47,90 | 48,00 | −15,96 | `T_STUMBLEB` |
| Exactly | 1000 | −47,90 | 48,00 | −15,96 | `S_RUN` |
| Exactly | 1500 | −47,90 | 48,00 | −15,96 | `S_RUN` |
| Slope of duel | 300 | −14,78 | 15,18 | +12,63 | `T_STUMBLEB` |
| Slope of duel | 700 | −17,57 | 19,01 | +14,11 | `T_STUMBLEB` |
| Slope of duel | 1000 | −17,57 | 19,01 | +14,11 | `S_RUN` |
| Slope of duel | 1500 | −17,57 | 19,01 | +14,11 | `S_RUN` |

| Group | Second clip, sample | Flag of the second bar when stunned, samples | `slide`, slice | `in_air`, slice |
|---|---:|---:|---:|---:|
| Exactly | 0/5 (0%) | 5/5 (100%) | 0/85 (0%) | 0/85 (0%) |
| Slope of duel | 0/5 (0%) | 5/5 (100%) | 0/85 (0%) | 0/85 (0%) |

### Second bar

Corrected later in the day: second bar plays in 10 from 10 and then he's drifting with him [second-stroke](../2026-11-02-stun-second-beat/README.md).

V [AnimationSolver](../../../Jivat/common/graphics/mesh/animationsolver.cpp) `Anim::StumbleA` correspondently name **`T_STUMBLE`**not `T_STUMBLEA`; analyzer takes into account both names. None of them met. In all ten samples on 600 ms still `T_STUMBLEB` and the flag false, on 700 ms the same clip and already true;  800 to 1400 ms is `S_RUN`, although NPC is still stunned. The root from 700 to 1500 ms did not move.

The reason for the skip is visible in [Npc::tickMeleeStunLook](../../../Jivat/common/world/objects/npc.cpp): the first attempt begins at 700 ms  `T_STUMBLEB` duration 360 ms at 0,5 speed ends only around 720 ms. [Pose::startAnim](../../../Jivat/common/graphics/mesh/pose.cpp) refuses to complete the uncompleted transition without permissioned interruption. After a failure, the person still gets `meleeStunBeat=true`, so there is no repeat attempt;  `nullptr` is only for the animal. Flag means the attempt made, not the actual second bar played. The `freeze` withdrawal did not change this result; stunning treatment is located before the external control gate. The logic of stunning didn't work out. The conclusion refers to the measured rhythm of the update: the original duel does not contain a personnel log of the victim's animations, so it is impossible to confirm or exclude the second clip separately from it.

### Conclusion 34 cm

On the ground at the duel point, the target for 1500 ms went ** 17,57 cm from hero**, and not at least on 50 cm to it; rise to 14,11 cm instead of fall to 84,44 cm. Distance to hero increased to 134,72 cm. There is no sliding or `in_air` cut. The measured displacement is accounted for by the first `T_STUMBLEB` and its permitted motion on the ground; the second bar could not give advance here, because it did not start. **The slope from rest does not reproduce the initial convergence, the mechanism of the initial 157 this experience has not been established.** The previous strike, speed and state of movement in the present duel were not reproduced; to declare them as a cause without separate measurement.

What's left to check. The 002 duel was far from the hero: both fighters led the way of ranged combat (`MeleeFighter`), with `CharacterVirtual` and live bandages outside the hero's ring. The test was next to the hero, the source of stunning. In addition, in a duel, the target before `stagger` itself moved and attacked. The next experience is a repetition of the duel 002 with a frame-by-frame log of the root, animation and flags of the victim's movement, or a test on the slope of a duel with a hero further than 20 m. The cause of 157 cm is not established.

### Repeat drift and raw materials

Run on Ryzen: `20261102T142521Z-drift`, 10/10 samples, code 0, 23 from the game run (waiting for the `gq` — 1095 window with the game run). Raw materials: `/mnt/shared/gothic-ai/knockdown-launch/20261102T142521Z-drift/`; `events.jsonl`  NAS is the same as local SHA-256.  `--drift` analysis ended with 0 code, knockdown strings in `summary.csv` do not change. The requested Ryzen and Mac build has been completed.

```bash
python3 reports/physics/2026-11-02-knockdown-launch/generate.py
drift_stamp=$(date -u +%Y%m%dT%H%M%SZ)
drift_out="$PWD/.bench/knockdown-launch/${drift_stamp}-drift"
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN RAGDOLL_BIRTH_GUARD=1 GOTHIC_AI=0 JIVAT_BODY_TRACE=1 JIVAT_PHYSICS_THREADS=0 RYZEN_BENCH_CLASS=quick RYZEN_BENCH_ARCHIVE="/home/kaifaty/gothic-ai/knockdown-launch/${drift_stamp}-drift" scripts/bench.sh knockdown-drift "$drift_out"
python3 reports/physics/2026-11-02-knockdown-launch/analyze.py --drift "$drift_out"
MAC_BUILD=1 RUN_TARGETS=0 ~/.codex/checks/gothic/engine-targets.sh . Gothic2Notr
```

## Verifications carried out

- `engine-targets.sh . gothic-ragdoll-contract gothic-physics-contract`: both native contracts (2/2), then build the game on Mac - successfully. Synthetic birth: ON 2,886 m/s, OFF 14,487 m/s; stepway - OFF 13,034 m/s. Pelvic error after removal of protection - 0, error of trajectories of an outside contact — 0; sleeper-overlap 0.
- Selected Python tests via `gq`: 181 test and 128 subtests, successfully.
- Stand ON and OFF: code 0, by 60 knockdowns; `analyze.py ON OFF` — "Acceptance passed: 120 knockdowns".
- Drift test bench: 10 from 10 samples, 170 slices.

## How to reproduce

```bash
python3 reports/physics/2026-11-02-knockdown-launch/generate.py
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN RAGDOLL_BIRTH_GUARD=1 GOTHIC_AI=0 JIVAT_BODY_TRACE=1 JIVAT_PHYSICS_THREADS=0 RYZEN_LOCK_WAIT=14400 RYZEN_MAX=40m TIMEOUT=1200 scripts/bench.sh knockdown-launch "$PWD/.bench/knockdown-launch/on"
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN RAGDOLL_BIRTH_GUARD=0 GOTHIC_AI=0 JIVAT_BODY_TRACE=1 JIVAT_PHYSICS_THREADS=0 RYZEN_LOCK_WAIT=14400 RYZEN_MAX=40m TIMEOUT=1200 scripts/bench.sh knockdown-launch "$PWD/.bench/knockdown-launch/off"
python3 reports/physics/2026-11-02-knockdown-launch/analyze.py .bench/knockdown-launch/on .bench/knockdown-launch/off
~/.codex/checks/gothic/engine-targets.sh . gothic-ragdoll-contract gothic-physics-contract
```

To write to NAS, both runs also transmit `RYZEN_BENCH_ARCHIVE=/home/kaifaty/gothic-ai/knockdown-launch/<UTC>-on` or `-off`: after copying the results, `gq` transfers this folder to `/mnt/shared/gothic-ai/knockdown-launch/` with reconciliation.  git only saves the generator, script, analyzer, summary and this report.
