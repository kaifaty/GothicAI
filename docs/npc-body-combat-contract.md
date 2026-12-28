# Combat contract for NPC body control

Date: 13 October 2026 of the year. Contract of the stage 1 [plan GRU](npc-body-control-plan.md). This document captures the mechanics of reference Jivat and the dictionary of the first melee policy. Headless runner implemented 2: [runtime](npc-body-headless-runner.md), [ baseline verification and resources](../reports/npc-body/2026-10-13-headless/headless-report.md).  3 adds [numerical observations](npc-body-observations.md) with information availability mask; [server-check](../reports/npc-body/2026-10-13-observations/body-observe.md). External commands, authoritative masks and ownership are described in the following paragraphs [combat API phase 4](npc-body-api.md); the descriptions of native below refer to the reference path with external control off.

The first task is a duel between two people with the same one-handed weapon, fixed characteristics and regular weapons `FightAlgo`. Model chooses combat primitive; motion, animation windows, collisions and damage remain in the real engine. The reference baseline numerical results and configuration are kept separate from the contract. Neither model delays nor windows of a specific animation can be output from this table without running with selected assets.

## 1. How the fighting is now taking place

Path native AI:

```text
Daedalus AI_Attack
  → FightAlgo::fetchInstructions
  → choice FightAiMove from the table of tactics through RNG
  → nextFromQueue: unfolding line up MV_*
  → Npc::implAttack: gates, turn, checks, call-up
  → Pose: beginning/continuation/animation-free
  → consumeAction: shift, including without the beginning of action
  → subsequent animation tics and OPTIMAL_FRAME
  → commitDamage: new-range
  → takeDamage: block/rebound
```

Sources: [`AI_Attack` in `Npc::nextAiAction`](../Jivat/common/world/objects/npc_aiqueue.cpp), [`FightAlgo`](../Jivat/common/game/fightalgo.cpp), [`Npc::implAttack`](../Jivat/common/world/objects/npc_attack.cpp) and [`commitDamage`](../Jivat/common/world/objects/npc_damage.cpp), [`Pose`](../Jivat/common/graphics/mesh/pose.cpp).

There are two stages: script `aiQueue` and internal combat `FightAlgo::tr`. Before execution, `implAttack` yields to non-empty `aiQueue`. Repeated external [`NpcController::action`](../Jivat/ai_bridge/npccontroller.cpp) request can cancel the long-acting and clear script queue. Therefore, this endpoint is not suitable for the 20 Hz. The future provider will replace the source of the next combat solution in the engine, while retaining one common performer.

`nextFromQueue`  getter is not pure: when the queue is empty, it materializes a new instruction, sometimes with a new queue RNG. It cannot be re-called for logging, mask or observation. `consumeAction` shifting the line of six elements. `MV_MAX=6`  enum means capacity, not number of options; concurring `MV_ATTACKR`.

## 2. The complete native dictionary and boundaries MVP

 policy IDs will be a separate versioned dictionary, not ordinal values C++ enum. The complete existing enum is given so that recorder does not lose rare or unsupported values. Source: [`fightalgo.h`](../Jivat/common/game/fightalgo.h).

| Value | Native primitive | The real execution now | Decision for MVP |
|---|---|---|---|
| 0 | `MV_NULL` | Lack of instruction; the walking line is there, but usually cut off `hasInstructions()` | Record; not teach as consciously `wait` |
| 1 | `MV_MOVEG` | Announced; no producer/execution branch in `implAttack` | Delete |
| 2 | `MV_MOVE` | Approach to the current target, including through waypoint path at the barrier | `approach` |
| 3 | `MV_JUMPBACK` | `Anim::MoveBack`, snapshot | `jump_back` |
| 4 | `MV_ATTACK` | Frontline attack, possible out of the running | `attack_front` |
| 5 | `MV_ATTACKL` | Side attack on the left; for the fists is reduced to the front | `attack_left`, chosen only sword mode |
| 6 | `MV_ATTACKR` | Side attack on the right; for the fists is reduced to the front | `attack_right`, chosen only sword mode |
| 7 | `MV_STRAFEL` | `Anim::MoveL` | `strafe_left` |
| 8 | `MV_STRAFER` | `Anim::MoveR` | `strafe_right` |
| 9 | `MV_BLOCK` | Fist block or sword `AttackBlock` | `block`, MVP only sword mode |
| 10 | `MV_WAIT` | Expectation of 200 gaming MS or rebound at close distance | Native intent preserve; policy `wait_200` post-community resolver |
| 11 | `MV_WAITLONG` | Waiting for 300 gaming MS | `wait_300` |
| 12 | `MV_TURN2HIT` | Turn to the target before the turn is completed | `turn_to_target` |
| 13 | `MV_TURN` | Followed by a common approach; at a close distance becomes a rebound | Native intent preserve; countenance straight-turn |
| 14 | `MV_TURNG` | Announced; no producer/execution branch | Delete |
| 15 | `MV_STRAFE_E` | Completion of the side step through `Anim::Idle` | Inside strafe; single-choice policy |

`continue` it means not "to assign a new primitive, to execute the current primitive.". This is a service version of policy, not a `MV_NULL`. MVP vocabulary: `continue`, `approach`, `turn_to_target`, `strafe_left`, `strafe_right`, `jump_back`, `attack_front`, `attack_left`, `attack_right`, `block`, `wait_200`, `wait_300`. Stage 4 publishes this dictionary as IDs 0–11 common resolver and body API.

The native intent vocabulary is derived from [`zenkit::FightAiMove`](../Jivat/lib/ZenKit/include/zenkit/addon/daedalus.hh). Producer [`FightAlgo::nextFromQueue`](../Jivat/common/game/fightalgo.cpp) unfold it like this:

| Script intent | Native queue |
|---|---|
| `NOP` | No instructions |
| `RUN` | `MV_MOVE` |
| `RUN_BACK` | `MV_NULL`; `TODO` in the source, there is no running back performer |
| `JUMP_BACK` | `MV_JUMPBACK` |
| `TURN` | `MV_TURN` |
| `STRAFE` | RNG then you choose `MV_STRAFEL` or `MV_STRAFER` `MV_STRAFE_E` |
| `ATTACK` | `MV_ATTACK` |
| `ATTACK_SIDE` | `MV_ATTACKL`, `MV_ATTACKR` |
| `ATTACK_FRONT` | RNG then you choose `MV_ATTACKL` or `MV_ATTACKR` `MV_ATTACK` |
| `ATTACK_TRIPLE` | RNG: front/right/left either left/right/front |
| `ATTACK_WHIRL` | left/right/left/right |
| `ATTACK_MASTER` | left/right/front/front/front/front |
| `TURN_TO_HIT` | `MV_TURN2HIT` |
| `PARRY` | `MV_BLOCK` |
| `STAND_UP` | Doesn't add primitive; it's not a realized action of standing up |
| `WAIT`, `WAIT_EXT` | `MV_WAIT` |
| `WAIT_LONGER` | `MV_WAITLONG` |

`RUN_BACK`  `STAND_UP` is excluded from the student action space. The `MoveBack` rebound does not replace the full `AI_Flee` run: it has a different execution path and a different runway waypoint logic.

## 3. Intent, Effective Primitive and Life Cycle

For the trajectory, separate stages are needed. `intent` —  script -selected instruction or command provider; `queued_primitive` — `MV_*` after materialization; `effective_primitive` — the operation the performer is actually trying to perform in this tick. The selected kick can give `turn_to_target` several tics in a row before the first attempt of the strike. The chosen waiting may be `jump_back`.

| Primitive | Conditions/transformations native | When the queue shifts | What to consider as a completion in the future API |
|---|---|---|---|
| Attack | At the angle of more than 5°, first turn without consume. Side attack  W-range is not allowed except in case of `bodyState()==BS_RUN`. Melee ray  collision centers with barrier misses impact. Needed drawn fist/1H/2H mode | `doAttack=true`; also swim/dive, wall,  weapon mode and side outside of range are capable of consume without impact | Completion of the selected attack segment/its lock, cancellation of damage reaction or change owner. Hit — singularity |
| Block | Needed focus ±30°. `blockSword` trigger `doAttack(AttackBlock, BS_PARADE)`. No active weapon or impossible animation stays in line | Success of block function;  focus/Improper mode → consume without a block | End of segment/Security window to be fixed separately; taking block does not mean a reflected impact |
| Strafe | Attempt `MoveL/MoveR`; the animation turns off in 0. Lack of animation bypasses soft-lock | If successful, FAI wait is set for full animation time; in the absence of anim, too consume | Closing of movement and internal `MV_STRAFE_E` or cancelling |
| `MV_STRAFE_E` | `Idle`; `setAnim=false` returns false from `implAttack` | After success Idle | Internal finalization strafe |
| Jump back | Also, the `MV_WAIT/MV_TURN` score for closeup+focus. In water and at `BS_PARADE`, skip;  focus is passed and accelerated script loop | After successful `MoveBack` or listed skip | End of lock/segment or cancellation; protection is active only on `Pose::isJumpBack` and angle |
| Move/turn | Outside G-range at the barrier can transfer control pathfinding.  W-range stops walking and turns around; does step | When W-range is reached, the G-range or body state score changes, and focus ±5°; script loop is called in the same tick | Achieving resolver, Losing a Target or Cancelling. Time is not known in advance |
| Turn-to-hit | Turning to target | When `implTurnTo=false` | Achieved orientation or cancellation |
| Wait | `MV_WAIT` without promotion: 200 ms; long: 300 ms; stop-walk | Immediately after appointment wait | When it's off wait gate; consume earlier |

Source of the entire table: [`Npc::implAttack`](../Jivat/common/world/objects/npc_attack.cpp). The exact duration of the segments is determined by MDS/MAN assets, overlays, combo and speed, not by the constant "impact duration".

The current native pathway lacks the RPC stage `accepted/started/completed`. When using tools, they cannot be invented `consumeAction`. Future external API must be distinguished:

- `accepted`: the referee took over a particular generation team; the action may not yet begin.
- `started`: the new animation/movement has really started; `continued` it also notes the continuation of the existing segment/combo.
- `rejected`: before acceptance of the owner/generation/TTL/mask/target conditions are not met.
- `cancelled`: A previously accepted/launched command is stopped by reset, change of ownership, target, deadline, or hit reaction.
- `completed`:  execution segment is completed under engine condition. Consume queue, expiration FAI waitend of the protective window and end animation - different events.

`Pose::startAnim=true` this can mean an already existing sequence with the same combination: it does not restart. `continueCombo` it can also continue the previous sequence, change the combo/start time, or run a new one. Therefore, the point of true `started` requires a comparison of the `(sequence, combination, start_time, combo)` layer or an explicit one engine execution ID. Changing `animNames` is not enough. Sources: [`Pose::startAnim` and `continueCombo`](../Jivat/common/graphics/mesh/pose.cpp).

## 4. Battle windows and interruptibility

In assets, window times are translated from frames to MS. `Sequence::totalTime = numFrames × 1000 / fpsRate`. On the effective time is equal to `start + (t_game − start) × speed`; comparisons of windows are taken into account speed. `Pose::animationTotalTime`  `atkTotalTime` returns full duration, not remaining time. Sources: [`animation.cpp`](../Jivat/common/graphics/mesh/animation.cpp), [`pose.cpp`](../Jivat/common/graphics/mesh/pose.cpp).

| Predicate/window | Exact value in code | Limitation of interpretation |
|---|---|---|
| `isAttackAnim` | In sequence, there is at least one `OPTIMAL_FRAME` | It doesn’t mean that the damage is active right now |
| `isPrehit` | At least one `OPTIMAL_FRAME` is ahead of the current one animation frame | In sequence, it’s not just the first swing; after the first blow, it may remain true |
| Combo `defWindow` | For combo index: `begin < elapsed <= end` | Not identical to the common defense window |
| `isDefWindow` | Any couple `begin <= elapsed < end` | It doesn't check on its own `BS_PARADE` |
| `isDefence` | The `BS_PARADE` layer and `isDefWindow` | The real melee block still requires focus ±30° and an acceptable attacker |
| `isJumpBack` | `BS_PARADE` with an empty `defWindow` or active `defWindow` |  incoming melee protection is still required facing ±90° |
| `isDefParWindow` | Two marks exactly `defParFrame`, `begin <= elapsed < end` | Do not substitute for the `isDefence` predicate used for damage |
| `isFinished` | `elapsed > defHitEnd[combo]` either `elapsed > totalTime` | Pose consider transition/loop/next sequence |

A conventional `Pose::startAnim` does not replace a layer unless the current sequence is finished and `canInterrupt=false`. Transition  `defWindow/defHitEnd` allows interrupt after the window starts; without this data, only completion or force.  sequence interrupt is forbidden inside combo window.  `continueCombo` allows hit→block via `Force`, a hit→hit - by combo window. This is animation capability, not the complete rule of choice native action.

 native NPC has previously triggered gates in [`Npc::tick`](../Jivat/common/world/objects/npc.cpp) and [`implAttack`](../Jivat/common/world/objects/npc_attack.cpp):

- `waitTime >= t`, `aniWaitTime >= t`, `outWaitTime > t` keep tick in `WaitMove`.
- No target, player actor, conversation, down target or unempty script queue do not give the usual attempt of combat primitiveness.
- Melee `BS_HIT` turns/moves and returns control to `nextFromQueue`.
- `BS_LIE` try Idle; stumble/fall/air continue movement; FAI wait hold the decision until `faiWaitTime < t`.
- Successful melee attack assigns `faiWaitTime = t + atkTotalTime + 1`; squashing is additionally assigned `aniWaitTime`. Block does not assign such wait in its branch.
- The resulting damage calls `FightAlgo::onTakeHit`, clears the battle queue and exposes FAI wait to the current one `t`;  stumble/interrupt depends on body flags and script override. In the reflected block, this damage calculation branch is not called.

 `BS_FLAG_INTERRUPTABLE`, `canInterrupt(sequence)` and `can_decide` cannot be merged into one boolean. Native AI do not select an instant block during a normal `BS_HIT` just because Pose can force transition. For refactor, first save gates, order queue, and RNG. Changes in combat response after baseline require separate comparison.

## 5. Phases of tick and time of observations

In the current window game, the order is:

1. `MainWindow::tick`: pause/load check-up wall dt; bench replace it with a fixed step.
2. `Gothic::tick`: `onTick(dt)` — bridge commands  roster/views is working **up to** game tick.
3. `GameSession::tick`: scaleTime/timeMul, rise `ticks`, script tick, world tick.
4. `WorldObjects::tick`: actor ticks successively `handle().id`. Inside `Npc::tick` first animation events/layersthen waits and `implAttack`.
5. Player focus/input/move after game tick; later `updateAnimation`, camera.
6. `TestBench::tick`: scenario commands  captures after animation update.

Sources: [`MainWindow::tick/render`](../Jivat/common/mainwindow.cpp), [`Gothic::tick`](../Jivat/common/gothic.cpp), [`GameSession::tick`](../Jivat/common/game/gamesession.cpp), [`WorldObjects::tick`](../Jivat/common/world/worldobjects.cpp), [`AiBridge::onTick`](../Jivat/ai_bridge/aibridge.cpp).

**Reference trace record the phase of each record.** Snapshot `npc_pre_tick_animation_tags`  actor tick already has a new `t_game`,  events/layer transitions of this actor has not yet been processed. Part of the other actors it's already updated, part's not there yet. It's not homogeneous post-world snapshot. Native selection/Trying Within `implAttack` – Separate decision boundary; generic snapshot you can’t just stick it to the same thing timestamp.

For the 3 step, design a general `post_simulation_post_animation` image after completion world/player/animation updates. For the k step, the action record is associated with `observation_seq`, the pre-solution state and the subsequent transition; events within the step keep their phase/substep. V headless the same processing mechanics must be maintained animation events, movement and pose update; just removing render is not enough.

Existing bench uses 30 Hz: 33/33/34 ms. `JIVAT_BENCH_REALTIME` additionally tie-in wall clock;  fixed simulated dt does not guarantee a given acceleration factor. At 30 Hz, the found edges of boolean windows are quantized by step; "first/Last true"does not give an exact duration assets. The window that lies between the pictures can be missed. For precise intervals, you need metadata windows or event crossings for each window sim step. Source: [`TestBench::frameDt`](../Jivat/common/testbench.cpp).

## 6. Numerical observation: fields, units, availability

This is the target diagram of the 3"stage. Eat in the" engine does not "mean already sent externally policy". Runtime/queue/animation details  baseline — privileged telemetry for analysis. The enemy's non-visibility state or the exact future hit-frame times are not included by default actor input; availability is negotiated separately for a fixed arena.

| Field | Unit/meaning | Source and status |
|---|---|---|
| `t_game_ms`, `dt_game_ms`, `phase`, `sim_step` | Playing MS; dt post-apply scaling; phase higher | `GameSession::ticks`, `World::tickCount`; phase/step — trace future runner |
| `entity_id`, `target_id`, `script_symbol` | Runtime instance separately | For baseline, allowable trace-only lifetime ID; symbol existing bridge is not unique to copies NPC |
| `position_world_cm[3]`, `relative_target_cm[3]` | x/z horizontal, y height; relative = target − self | `Npc::position`; world-coordinates in cm |
| `yaw_rad`, `target_yaw_error_rad` | Radiant; yaw 0 directed at +x, π/2 at +z; error wrap in [−π, π] | `rotationRad`; future relative error the collision-center direction is used as a `FightAlgo::angleTest` |
| `fight_distance_cm` | The length of the three-dimensional `fightDistanceTo` between transformed skeleton roots | `Npc::fightDistanceTo`; do not replace the usual `qDistTo`/horizontal distance |
| `attack_range_cm`, `g_range_cm`, `closeup_range_cm` |  attack threshold, threshold G, `0.75 × baseDistance` | `FightAlgo::prefferedAttackDistance/prefferedGDistance/baseDistance`; depend guild, weapon length, script values |
| `in_w_range`, `in_g_range`, `in_closeup`, `focus_30`, `focus_5` | Engine bool precisely | `FightAlgo`; privileged  baseline, input availability to resolve explicitly |
| `hp`, `hp_max`, `hp_fraction` | Script integer points; fraction = hp/hp_max with hp_max>0 | `Npc::attribute`; opponent exact HP privileged, visible score |
| `weapon_state`, `weapon_symbol`, `fight_tactic`, `skill`, `protection` | Enum / script points / instance | `WeaponState`, inventory, handle; fix in episode manifest, not hidden constants recorder |
| `body_state_raw`, `body_state_base`, `body_flags` | Raw uint32; base = raw & BS_MAX; flags separately | `Npc::bodyState`; `bodyStateMasked()` retain flagsIt's not "pure" base ID |
| `is_dead`, `is_unconscious`, `is_in_air`, `is_swim`, `is_down` | Boolean, down join terminal incapacitation | `Npc`; own state input, opponent conspicuously |
| `anim_names`, `attack_anim`, `prehit`, `defence_active`, `jumpback_active` | Current sequence/engine predicates | `Npc`/`Pose`;  baseline edge tracing is not sufficient for execution ID |
| `layers[].name/start_game_ms/speed/elapsed_ms/combo` | Start in game ms; elapsed in effective animation ms | `Pose`; private internals demand read-only probe. Privileged baseline; full RPC is not currently available |
| `fai_wait_remaining_ms`, `ani_wait_remaining_ms`, `ai_wait_remaining_ms`, `out_wait_remaining_ms` | max(deadline − t, 0), plus gate boolean for boundaries `>=`/`>` | Private Npc deadlines; cut-off remaining=0 maybe gated precisely t |
| `intent`, `queued_primitive`, `effective_primitive`, `last_result` | Versed categories and execution link | Trace/API sectionally 3; non-equal |
| `can_decide`, `action_mask` | Admissibility of a new decision and each policy action | **Designed**, there is no pure resolver in the world |
| `target_seen`, `line_of_sight`, `local_obstacles` | Engine perception and local geometry | `canSeeNpc`, ray queries; stage-work 3/11. Don’t run an expensive new ray for everyone debug field |
| `linear_velocity_cm_s` | The difference is the same phase snapshots / dt ×1000 | Derivative field;  `animMoveSpeed` returns animation displacement to dt, not world speed |

Sources of units and enum: [`npcview.cpp`](../Jivat/ai_bridge/npcview.cpp) explicitly uses cm; [`Npc::rotationRad/fightDistanceTo/bodyState`](../Jivat/common/world/objects/npc.cpp); [`constants.h`](../Jivat/common/game/constants.h); [`FightAlgo` range/angle methods](../Jivat/common/game/fightalgo.cpp).

Existing [`npc_roster`](../Jivat/ai_bridge/npcobserver.cpp) comes out once in 500 ms, [`npc_views`](../Jivat/ai_bridge/npcview.cpp) - once in 1000 ms. They aggregate body/weapon and are not combat surveillance.  view body is usually a battle with the `stand`; it does not replace `BS_HIT/BS_PARADE` and animation windows.

## 7. Action masks  RPC: Proposed Specification

Total resolver/mask not implemented in the phase 1. The goal is to test native/scripted/neural solutions without side effects:  RNG, `setAnim`, queue mutation and changes `loopNextTime`. At the start, you need to repeat the check; the mask does not guarantee damage or damage.

 melee MVP `can_decide=false` without owner lease, pause/load, terminal self/target, stale observation, script-body ownership, unsupported weapon mode and active gates. `continue` supports the safe execution of the current segment. Per-action checks use orientation/range, availability of anim, jump/swim/parade and actual interruptibility. The decision on what to do with attacks that require turn/approach first is made in one common resolver: ban now or return it explicit effective primitive.  neural path alone should not receive hidden other behavior.

Projected request/result IDs: `session_epoch`, `world_epoch`, `control_generation`, `entity_id`, `goal_version`, `observation_seq`, `decision_id`, `command_id`. Reconnect/load/reset/owner change disable the previous management, the duplicate command does not repeat start,  observation does not update GRU hidden state for the second time. Trace `seq`/actor lifetime ID the 1 **not** phase is the runtime guarantees.

`ticks` it is saved in save game, starts again in the new session and scales `timeMul`. It's not monotonic network clock.  TTL is then considered by local age engine snapshot and game time; watchdog — locally `steady_clock`. There is no comparison between Mac and server monotonic timestamps.  lockstep simulated time stands while actor responds; wall timeout considered infrastructure failure. The artificial delay in the reaction is given by the explicit simulation steps and recorded in the manifest. Source: [`GameSession::load/save/tick`](../Jivat/common/game/gamesession.cpp).

## 8. Reference trace, measurements and stage readiness 1

Reference native run it is made on `dev-ubuntu` without LLM and models; Mac does not run a series of simulations. The Linux baseline window under virtual display, if applied before the 2 step, remains a window engine with a window engine renderer. His success does not prove his existence CPU-only headless runner absenteeism renderer VRAM.

Minimum trace separates native choice, effective attempt, consume, animation start/continue, phase edges, incoming hit attempt, defensive result and damage. Each record contains phase, game time, step, actor instance and target instance. Observation and action result are clearly linked;  timestamp connection only ambiguous due to multiple actors/attempts in one tick.  logging itself does not change queue, RNG, perception, deadlines, or native performance.

Reference manifest contains engine Git revision and dirty patch hash, assembly/compiler world/assets hashes, script and its hash, fixed dt/timeMul, RNG seed or an honest sign of seed control, configuration of participants, CPU/RAM/render backend and location of raw materials trace. Analysis separately reports:

- outcome of duel, HP/received and inflicted damage, duration, timeout/loss of goal;
-  **new** native solutions and repeat intervals execution attempts;
- observable prehit/defence/jumpback windows with 30 Hz;
- accepted function return,  segment start/continue and consume without start as different counters;
- simulation wall speed and the resource burden, without any claims to neural latency;
- what is left uncovered: other weapons/skills/overlaysseveral active NPC,exactly asset windows, RPC and accelerated headless parity.

Accepted initial budgets prior to training:

| Metric | Criterion | What the stage confirms 1 |
|---|---|---|
| Period of observation | 20 Hz, 50 gaming MS; supplement cross-walk | Measuring native windows; sufficiency for the reaction still requires API/realtime verification |
| Warm model step | p95 ≤ 5 wall server | No model, budget not measured yet |
| Local collector: ready snapshot → sending a team | p95 ≤ 20 wall ms IPC | Collector/API absent |
| Engine snapshot → arbitration result | p95 ≤ 100 wall MS in realtime, including transport and tics | Beginning/Ending animation lock is measured separately; it's not neural latency |
| Observations work for four NPC | p95 ≤ 2 ms simulation thread, drop headless substeps/s ≤ 5% | The four observed NPC and headless will be measured in stages 2–3 |
| Influence on ASR/TTS/Strands | Degradation of the selected p95 metric ≤ 10% under a joint fixed load | Native baseline no requests to models; unit statuses are not substituted latency test |

 50 period of gaming MS is not equal to wall delay of response policy. Full budget 100 ms aligned with phase 8 plan; A new frame or animation lock can separately delay the actual start. Budgets change only in measurements with explanation, before the choice checkpoint.

**Phase 1 completed:** [reference report](../reports/npc-body/2026-10-13-melee-reference/body-baseline.md), [numerical](../reports/npc-body/2026-10-13-melee-reference/body-baseline.json), [provenance and limitations](../reports/npc-body/2026-10-13-melee-reference/run-notes.md). Seeds 17/29/43 ended with the death of one of the two NPCwithout timeout; terminal HP 0/300, 300/0, 300/0.  lifetime IDs, setup, native selection /consume, melee damage and six guard fields at p95/max snapshot interval 66 ms.

 trace: Complete observed `prehit` intervals 66–1134 ms `defence` 466–467 ms, `def_window` 33–767 ms; `def_par_window` never active. These are combined ranges for specific assets/skills, not universal attack durations. Metadata  `T_1HPARADE_0*`: 25 fps, 600 ms total, window `[0,480]`; `S_1HATTACK`: 4560 ms. total and several hit/combo windows. Minimum observed guard 33 the Committee confirms that periodic 20 Hz alone does not cover every short window: events are needed/edges and re-check executor. `isJumpBack` here is also true at block; `MV_JUMPBACK` this series is not consume, so the individual rebound has not yet been verified.

Animation hooks include draw/idle/hit reaction and carry current/last queue choice ID;  counts/delays is not equal to the number of policy solutions or command start latency. All hooks repeats recorded. The exact remaining recovery/interruptibility and future masks are so far specified by the /metadata code, rather than being proven by the forced attempts of each primitive.

 2–4 stages will add headless parity, frequent observations, total resolver and external combat API. This trace is used to verify the native behavior, not as a pre-made BC dataset. The model, four controlled by NPC, network latency and accelerated simulation throughput not yet measured.
