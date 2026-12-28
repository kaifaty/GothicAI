# Eh2: classes at free points on events - research and plan

Note to step E2 plan [d4-event-executor.md](d4-event-executor.md).  2026-11-20 user "solution: Yes, start E2".  2026-11-20 study: bytecode and engine code read by Codex scout, noise measured recalculated on archival journals without new runs.

**Eh2.3 I have a fire, crossed arms, a stand at the route point and PEE.** Together with the guard and seven classes at the objects of events, 12 from 55 people's classes work. Four new classes switched from 322 924 script Loop calls to 0 and passed through 12/12 with both standards VM. [Verified builds and results](#retesting-e23-after-review) · [Three windows of the ship's watch-room](#decision-on-the-guard).

**Readiness E2.1decision of the lead 2026-11-22 (PR #1700):** preparation is accepted for strict acceptance of E2.2 same seed **73106**. Profile requires **0 lost shifts and 0 stuck NPC** at each run. In the control days, E2.1 the guard was imported and the phases were executed VM. Intergrain reconciliation of the original - observation **10/12**: 31585 marks, 341 coming control p95/max 0/5 minutes, three PAL_227 windows on SHIP_DECK_29 /one NPC by yardstick. This is not a 3 tolerance or proof of actual hovering between marks. Both self-comparisons pass 12/12 (341/342 parish). Derivatives and uncertainty generators are retained; [decision, results and limitations](e2-tolerance.md). There were no new game launches.

## Summary

- First pilot – **guard** (`ZS_STAND_GUARDING`): the most expensive occupation of people (9,3 million instructions from ≈58 million per day, 1398 routines) and the most complete mechanics: occupied point, spare rack, gesture on the timer.
- Then **fire** (`ZS_SIT_CAMPFIRE`, 6,6 million) and **cross-handed** (`ZS_STAND_ARMSCROSSED`, 6,6 million). Three people – about 39 % of people’s instructions.
- When the guard is captured, checks employment `FpLock`. The release of the post by the last owner wakes the waiting one up.
- The format of the base changes: one re-import per machine.

## How to organize classes in the original

 42 phase 14 classes tested, instruction section verified with installed `GOTHIC.DAT`.

**Guard, crossed arms and `PEE`.** Init calls `Perception_Set_Normal` and `B_ResetAll`, puts a step and `AI_GotoWP(self.wp)`, if the ordering point is further away 500. At the beginning of Loop, these three forms choose a point like this:

1. NPC it's already on a free-to-play point with the right name → `AI_AlignToFP`;
2. otherwise available → `AI_GotoFP`, `AI_StandUp`, `AI_AlignToFP`;
3.  `AI_AlignToWP`: Stand at the point of order until the place is vacant.

 `self.aivar[19]` (`AIV_TAPOSITION`) field leads the stage: 2 - comes, 1 - has come or no place, 0 - has taken the pose. Gesture timer – whole seconds `Npc_GetStateTime`, reset after gesture.

| Class | Over and above the general part | It fits in a pattern |
|---|---|---|
| `ZS_STAND_GUARDING` | Point `STAND`, entrance `T_STAND_2_HGUARD`. Primary t>5 throw-out 10on 0 — `T_HGUARD_LOOKAROUND`; timer is reset at any outcome | yes, pilot |
| `ZS_STAND_ARMSCROSSED` | Point `STAND`, entrance to `LGUARD`. In the pose t>5 throw-out 7 by gesture, then from 200 on the plot condition below | yeah, plus a story challenge |
| `ZS_SIT_CAMPFIRE` |  `CAMPFIRE` point, `T_STAND_2_SIT` landing with body condition `BS_SIT`. No throws, no `[19]` spelling | yeah, no-show uniform |
| `ZS_STAND_WP` | Without a free point: stand at the point of order, three gestures | yeah, no point picking |
| `ZS_PEE` |  `PEE` point, entry from point only, no timer | yeah, no-show uniform |
| `ZS_STAND_DRINKING`, `_EATING`, `ZS_SMOKE_JOINT` | The thing in the hand (`AI_UseItemToState`), creating the object in the hand Init | no, things are in hand |
| `ZS_RAKE_FP`, `ZS_SWEEP_FP`, `ZS_STAND_SWEEPING` | Tool in hand, no timers | no, things are in hand |
| `ZS_PICK_FP` | Throw each Loop, move to the next point | no, it's logical |
| `ZS_PRAY_INNOS_FP` | Gesture every Loop without throw | no, it's logical |
| `ZS_PRACTICE_SWORD` | Weapons, strikes and returns each Loop | no, it's logical |

**The "pattern of dot-dot work"** parameterized: approach method, point name (or "without a point"), behavior at a occupied point, input and output animation with the state of the body, timer threshold, gesture table with weights.

## The E notes2.3

 `definitions/<SHA программы>/activities.json` file, version 3. The recording symbol represents Init, `_LOOP` and `_END` suffixes, the remaining phases.  [PointActivity](../../../Jivat/common/asset/activitydefinitions.h) and `parameters.form` field are given order below. Animation lines and dot names - bytes of the program. Import extracts arguments and checks questions, commands, stage appeals, story readings and Loop performance result DAT. The discrepancy preserves the cause in `uncaptured`. [Recognition and recording](../../../Jivat/common/import/activitydefinitions.cpp) · [Session reader](../../../Jivat/common/activitydefinitions.cpp).

In the established "Night of the Raven" all four Init start `perceptions=PERCEPTION_SET_NORMAL` in VM, check the purpose of the gaze `AI_StopLookAt` with a valid purpose and `AI_RemoveWeapon`. All right Loop return `loop_result=0`. End always puts an output animation, including after waiting for a place.

| Form | Init | Loop | End |
|---|---|---|---|
| `campfire` | Outside `BS_SIT` stake WALK and goes `self.wp` distance >500 cm. No stage records. | Reads the body, then `IsOnFP(CAMPFIRE)`. Standing on his FP performs AlignToFP → PlayAniBS(`T_STAND_2_SIT`, `BS_SIT`). Re-reading the body and asking for availability. Only standing with a free point receives GotoFP → StandUp → AlignToFP. When busy or sitting, the queue is empty. | PlayAniBS(`T_SIT_2_STAND`, `BS_STAND`) |
| `arms_crossed` | WALK, with >500 cm GotoWPstage 1. | Choosing FP `STAND` as a guard. In stage 1, including waiting in WP, StandUp → `T_STAND_2_LGUARD`  0. Then the timer, gesture and plot below. | `T_LGUARD_2_STAND` |
| `waypoint` | WALK → GotoWP(`self.wp`) → AlignToWP →  1 at any distance. |  1 is playing `T_STAND_2_LGUARD`, according to the report 0. Then a timer and gesture. No appeals to FP. | `T_LGUARD_2_STAND` |
| `pee` | WALK, with >500 cm GotoWPstage 1. | Choosing FP `PEE` as a guard. Repeated IsOnFP → Reading the Stage.  FP only in 1 performs AlignToFP → StandUp → `T_STAND_2_PEE` stage 0. Timer's gone. | `T_PEE_2_STAND` |

`approach=distance` carries `approach_distance`, `point` and `occupied` (`wait` at the campfire, `align_waypoint` at the rest FP). At the counter `approach=goto_align_waypoint`.  `aivar_19` is recorded with `initial` and `pose`. For stage FP `walking=2` is written after GotoFP → StandUp → AlignToFP, `arrived=1` – 2 after AlignToFP on site or AlignToWP on employment. The fire instead of the block of stages stores `enter_body_state=65547` and `leave_body_state=98304` from the DAT. The seat check uses the original mask `C_BodyStateContains`. `enter_animation`  `leave_animation` – arguments of commands in the table.

In both racks, after the stage check, VM asks for whole seconds even outside the pose. In the 0 stage, at a time strictly greater than `timer_seconds=5`, a throw from `roll_range` selects the `gestures` element by index.  0/1/2 outcomes play `T_LGUARD_SCRATCH`, `T_LGUARD_STRETCH`, `T_LGUARD_CHANGELEG`. Until the end of the range, animation is empty.  WP has 10 range at the hands 7. In NotR, the hand is followed by a gesture, even on a busy FP, a second throw is taken. VM read `self.guild`, `RAVENISDEAD`, `CURRENTLEVEL` in this order. `portal_event` sets the `roll_range=200`, `trigger_roll=1`, `world=4` (`ADDONWORLD_ZEN`) world, `raven_dead=0` value and excluded guild `excluded_guild=13` (`GIL_PIR`). When the match is called `function=B_EVENT_PORTAL_EARTHQUAKE` in VM. The effect on the hero, the nested throw from 4 and the sounds belong to this assistant. After the entire branch, each `reset_timer=true` outcome causes SetStateTime(0). In DAT at the hands of `MOVI` on the shift of 318 from the beginning of Loop writes the result of the gesture in `RANDOM` in both versions.  NotR `MOVI` on 437 writes second toss in `EVENTRANDY` before reading terms. Imports compare the name, meaning and order of these records to fresh ones VM. The performer updates the same locales and `GameScript::saveVar` stores them as named integers. At the WP rack, import also checks the recording of the gesture result in `RANDOM` before selecting animation. [Recording of locales performed by E2.3](https://github.com/kaifaty/GothicAI/blob/68f542018ae11f96cae5a83ebbbb87e00fdabc56/OpenGothic/common/game/gamescript_activities.cpp).

In the tested Russian G2 Classic, the entrance, free-point operation and the output at the hands coincide with the NotR.  Loop after reading the stage and time is `AND` (shifts of 280–298 from the beginning of the function). Only in the stage 0 timelessly >5 run `Hlp_Random(7)` (308), then a 0/1/2 gesture or an empty outcome 3–6. All seven paths converge on `Npc_SetStateTime(self,0)` (432), followed by a return `LOOP_CONTINUE` (437–442). Previous `portal draw` failure occurred on this transition to reset. The Classic program does not have `B_EVENT_PORTAL_EARTHQUAKE`, and `RAVENISDEAD`. Import checks this before allowing a single-throw shape and checks the order of all three phases with the VM.

**Performer.** The `parameters.portal_event` field is required to `arms_crossed`.  `null` in Classic means switching from gesture to timer reset. The RNG consumption per such stroke is exactly one throw.  NotR requires a second toss and reading three conditions before reset, including bars with a blank gesture. The selection is taken from the recording of a specific program.

This installation is a regular request `GOTHIC.DAT` in all nine variants of the language (−1…7) select one source from `_work/Data/Scripts/_compiled` with DAT NotR. The index includes eight programs, among which there are no SHA Classic. Her separate DAT is taken from `Data/ModVDF/g2_classic_ru.mod`. Staff selection of the database excludes MOD from the list of archives without a selected mod. Only this program and its schedules are used to check Classic. [Selection of the program by session](../../../Jivat/common/game/definitions/baseprogram.cpp) · [Installation of the database archives](../../../Jivat/common/resources_base.cpp).

When changing the print, `content-convert resolve-base` selects a compatible base or reimports the installation. Reader supports v2 section with guard. In the game, seven object classes and five verified forms at the points are available events.  v2 section contains only the guard record.  `JIVAT_ACTIVITY_EVENTS=0` switch returns script phases to point-based classes. [Selection of the base](../../../Jivat/common/basestore.cpp) · [Selection of game phases](../../../Jivat/common/game/activitydefinitionruntime.cpp) · [Contract](../../../Jivat/tests/npc_snapshot_contract.cpp).

### Checking records Ryzen

The `6816f208635e92eeb2d9ecf1aea37b7f38d1a2c6` code contains `Gothic2Notr`, `gothic-body-runner`, `content-convert` and QQ `gothic-npc-snapshot-contract`. One contract run via `gq` (`d3838ad445d8`, 193 s exit 0) has completed 58 579 statements with this database E2.2 routinely Classic.

Staffed `content-convert resolve-base` prepare NotR with `activities.json` v3 for 551 s Her fingerprint — `d0108a58763a6bfd14e85052571910906ba7ea2a6adcd1d35cede7b8cce66336`, `format_sha256` — `1b849228d166b8e8ab8c1bf8bb57eea5f79f2bdc3030b59045ae236791ebaf3b`. The `base.json` container has a 2 version and SHA-256 `4c106d1aa249019a25f91eadae1d40124252c16ed7fed803dae0d17e879080ce`.

First game run #1721 used this published database.

```sh
export JIVAT_BASE=/mnt/shared/gothic-ai/npc-events-e23-records/store/base/d0108a58763a6bfd14e85052571910906ba7ea2a6adcd1d35cede7b8cce66336
```

Selector opened the way.  `definitions/a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c/activities.json` (22 668 byte) file matched in Ryzen cache and storage. His SHA-256 matched the result of fresh imports in a C++ contract. The clear choice of the accepted base E2.2 printlessly `base importer format differs`. The standard reading of its v2 section is verified separately in the same C++ contract.

| Section | Point-point | Objective | VM | Reconciliation situations v3 | SHA-256 file `activities.json` |
|---|---:|---:|---:|---:|---|
| NotR v3 | 5 | 8 | 42 | 6078 | `e001cf892eb93e67a04c8deefe96a339e536018725d5773ffa08ea0cbfb981c9` |
| G2 Classic v3 | 5 | 8 | 33 | 4552 | `5db3c4e62124acb72d4502b073b474f55e9ecce30f14d1a3a74ce45b0c9e9579` |
| NotR v2, base-reading | 1 | 8 | 46 | — | `849be31ccb904f17ff89a2315ac076b9afcf04168403bbf1f8c7e577278c9596` |

In NotR, all 55 states received a record, including `ZS_WASH_FP` with cause `uses FP WASH`. V 46 routine Classic no laundry.  NotR Import on Original HEAD PR `575e867bc` Gave Same File v3. The reader of the session on real v2 kept the guard and all eight object records, and for four new classes returned the former reasons for execution to the guard VM.

Substitutions were made in four copies of the NotR program with a recalculated identity. Replacing `AND` with `OR` at the campfire and `PEE`, removing AlignToWP at the rack and replacing the equality of the world with `>=` at the hands gave four failures. With the world of `INT_MAX`, 0 guild, live Crow and second-throw 1 VM sparked the plot before resetting the timer. The initial condition is challenged in world 4. Removing one call and skipping the entire story branch gave two more failures. When replacing the successful outcome of the throw from 1 to 3, the import recorded `trigger_roll=3` and compared both outcomes with fresh VM.

 NotR SHA-256 has the original DAT `b6cd55ed7e9963ba24251f8484a510d39a1b36e3883af978f1ea2917a14d530b`, SHA program `a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c`.  Classic is equal to `c8ba548e7e9e14a610abe935cc92d80c8222a1d8fad2034c46af3295c88fb7ec` and `3645a9dc9265c37aa036d851cf078f238d6b81c6647ff84b6a9955abf745d691`. Logs of assembly, phase analysis and results lie in `/mnt/shared/gothic-ai/npc-events-e23-records/6816f2086/`. The `contract/classic-activities.json` file contains a separate section Classic. For re-checking, the contract accepts the Classic program and routine directory on Ryzen with a single positional argument — `~/gothic-ai/npc-events-e23-records/classic-base`. SHA-256  `contract/snapshot.log` is equal to `d5a51f96d744743d5414ff798f470c6298ac4d12699f27e42f51253c7a4f18c5`, the log `import/resolve-base.log` — `c0ba968d10d4b519373384c5da82b4dcb4e50131e0a4d9671d6633683abb6907`.

#### Check after F1–F3

On the `189eafcd7940540bad3d60e9b6358803b945a7ac` code, Ryzen `d4806666ecb7` collected `content-convert` and `gothic-npc-snapshot-contract`. One snapshot- same contract DAT passed 58 586 claim 156 s For v2, many of the recorded characters completely coincided with the real order - 55, including 8 object, 1 guard and 46 failures. NotR  Classic gave 6204 and 4552 matching scenarios VM.

 NotR at stage 0, time 6 s, guild 0, `RAVENISDEAD=0` and second cast of 1 original sparks story in the world 4. In the 1 (`NEWWORLD_ZEN`), 2 (`OLDWORLD_ZEN`) and 3 (`DRAGONISLAND_ZEN`) VM immediately reset the timer. Substituting the logic of equality for the admission of worlds 1–4 kept the outcome in 0, 4 and `INT_MAX`. Imports rejected substitution on extra challenge in the world 1.

Substitution of `RANDOM` and `EVENTRANDY` in NotR readings and recordings left the branches the same. VM recorded `EVENTRANDY=0` after a throw from 7, where expected `RANDOM=0`. In Classic, transferring recordings and readings of gestures to another locale retained animation choices. VM I put a gesture in line without the expected recording `RANDOM=0`. Both substitutions remained in VM.

One full `resolve-base` took 519 s a. His print — `ffd35b623f95731df9eb2073071a6d5ef7151a49834e43bb9173ca1de500d62a`.  `5fb023c8aad708924f07de50623cd47b7ee271e84ce8cdd8f1a8211a614e4123` hash includes updated import reconciliation. Section version — 3. SHA-256 new `base.json` — `02e7d56937f260eb4ca17dc8d827c57f31f8c602b9821c82851530663698c1b0`.

On Ryzen, the selector opened a published database along the way `/mnt/shared/gothic-ai/npc-events-e23-records/store/base/ffd35b623f95731df9eb2073071a6d5ef7151a49834e43bb9173ca1de500d62a`. Publication took 173 s  `d4806666ecb7` ’s application compared both v3 sections and manifest to artifacts `6816f2086`. For NotR and manifest, the published `d0108a…` database was used and separately compared with the local database `import/selected-base.txt`. For Classic, they used `contract/classic-activities.json`. Both sections coincided with SHA in the table, including the reasons for all 42 rejection NotR and 33 Classic.  `base-files.json` Manifest is the same for all 37 354 files, SHA-256 `004789af4bc53d2eb47599c0ce732b7bace54cca51e3b8837ab2f8f3034cb087`.

The logs and both final sections are in `/mnt/shared/gothic-ai/npc-events-e23-records/189eafcd7/`. SHA-256 den `snapshot.log` — `17c45694ec0fd61ae731d0af7bfbbdae5ae82c859e617878a95445cad709e7c3`. Comparison of paths and hashes in `comparison.txt` with SHA-256 `72b23eb78412cbad2f135043f1fa733f714482500421aa0feb6a5030b35e7e7b`. The application ended with the code 0 for 887 s Game days, e2e windows and clips in this application — 0.

On `1522621f6`, both source programs kept the same sections v3. Renaming `ZS_STAND_WP_LOOP.RANDOM` in each copy of DAT saved the gesture and changed the recorded locale. The import left both modified racks in VM. Contract passes 58 592 approval.

Full import and selection of the base from the storage were in the application `8e6cafb50135`. The final basis for the game is in `/mnt/shared/gothic-ai/npc-events-e23-records/store/base/3062f50e990739f2365f1c905662b75da24c5aa8279ec97c011c4aeccca2b6ee`. Hash format — `575db2c507c91fcbe56c78750feda003ce3ea8d5f0e62a2fd5b429323b76184d`.  NotR and Classic sections matched the above SHA-256, and the manifest of all 37 354 files coincided with the first import. Comparison and journals are saved in `/mnt/shared/gothic-ai/npc-events-e23-records/1522621f6/`.

For v2, `0dbba34ea` checked the entire section, including 46 reasons for returning to VM, against its entry in the original manifest.  `f6a7c064d7e7` ’s final contract passes 58 594 approval. Log — `/mnt/shared/gothic-ai/npc-events-e23-records/0dbba34ea/snapshot.log`.

 2026-11-23 Verification Requires a Manifest for Archival Section Verification v2. On the same sealed base and DAT of both editions, the contract passed 58 595 statements, including SHA of the entire section v2. Log — `/mnt/shared/gothic-ai/npc-events-e23-records/manifest-b0eb0c42a87d/snapshot.log`.

## How the engine drove free dots to E2.2

- **Search:** `findFreePoint` returns its suitable point, otherwise the nearest visible unlocked name in radius 800 (`world.cpp:1964`, `waymatrix.cpp:314`).
- **Castle:** `AI_GotoFP` selects a point when setting a command, and `FpLock` is taken later, when performing a move (`npc_aiqueue.cpp:115`, `npc_movement.cpp:738`, `fplock.cpp:14`). **Between picking and grabbing, two can choose one point.**
- **Liberation** no one wakes up: the next one learns about the free point on his own Loop.
- **Conservation:** queue, move, current point and lock by name, `aivar`, `aiState` with `sTime`. When loading, the lock is taken again. For the points of the same name, the nearest to the saved position is selected only with simplified movement (`npc_save.cpp:46`, `serialize.cpp:31`).

## Design intent

1. **The lock of the point remains `FpLock`.** Add a recheck at the capture (lost – event "failed") and awakening waiting for the same point when it is released by the last owner. `MobReservations` we do not extend it to points: it is tied to objects, and the points have their counter.
2. **Automatic:** the approach → the choice of point → move and capture → the pose holds. Spare branch: stand at the point of order and waiting for the "event point freed".
3. **Timer gesture - the reason for waking up "time gesture"**  `sTime + 6000 мс` on tick clocks (not world time: it goes 14,5 times faster). Between the timeframes – a number comparison, without Loop and without questioning the point. Throws go inside the event in order of the original; generality of throws relative to others NPC it's gonna change, like in A1.
4. **Loading - check, without guessing in turn** (lesson1). The machine waits until the saved turn and stroke run out, then checks the name and proximity of the point in the same way as `Npc_IsOnFP` and the pose `[19]`. Gesture time restored from `sTime`, no new throw. No new fields in save.
5. **Imports:** separate recording type and new section version. The recognizer checks the order of commands and changes in `[19]` on the branches "on-site / available / occupied", at the timer boundary and at each throw outcome. What is not recognized remains VM. The base print is changing.
6. **The story challenge "Hands crossed"** it is a challenge to the function of the script from the machine: it is an event of the world, not an occupation.

## Merilo - initial gaps 2026-11-20

Recalculation of noise in archives (seed 73106 vs 73107):

| Classes | Same point of the way | Metrics of the object | Stuck |
|---|---:|---|---:|
| `ZS_STAND_GUARDING` | 98,69 % (99 % threshold does not pass) | empty | 0 |
| `ZS_STAND_ARMSCROSSED` | 99,80 % | empty | 0 |
| `ZS_SIT_CAMPFIRE` | 99,76 % | empty | 0 |
| the other 11 candidates are together | 99,24 % | empty | 0 |

What's missing:

- time metrics at the object and lateness for classes without the object are not defined and drop the profile;
- "stuck 0"is obtained and with complete loss of occupation;
- "the same point" of the path compares the nearest point in coordinates, not the free point held.

What to add: in the log of the day - a free point with coordinates, the sign "came" and the pose; c reconciliation - time in pose, first arrival, missed segments, two on one point, frequency of gestures. Legal stand at the spare point to count separately, not a mistake. The threshold "same point" for the guard - according to the measured noise, not common 99 %.

New fields of the journal required a new control run of the day. In A2.1 two full journals taken; their derivatives with the corrected TA target are re-adopted by 2026-11-22 without additional days. Current metrics and limitations in the [calibration](e2-tolerance.md).

## Breaking

| Step | What | Ready when | Runs |
|---|---|---|---|
| Eh2.1 - preparation accepted by the leader | Recording and recognition of the guard in imports; new journal fields and reconciliation metrics. The game's behavior hasn't changed | Contract and substitutions vetted; control 73106 ready for strict E2.2 same seed, shift losses and stuck 0 without exception. A pair of different grains - observation 10/12 | Completed 2 full day; new launches in the design of the decision 0 |
| Eh2.2 - Accepted by the user | Event guard: awakening of those waiting at `FpLock`, automatic, gesture timer, loading with verification | Two share the same point; waiting notices; loading; gesture Loop; switchback | Day, 1 e2e and a couple of clips on `79e2aee7e`. One day of re-repeated code on the corrected code |
| Eh2.3 Four forms of events | Fire, crossed arms, stand on WP and PEE | Landing and vacating the seat, both plot branches, switch and queue restoration | Two days, one pair of clips on the first. Window loading on the first run and after the final edits. [Results](#retesting-e23-after-review) |

Initial budget E2 included 4 day-drive (~68 minutes queue Ryzen), 2 e2e, 2 pair clips. More than that, only after a question to the user.

With things in hand and with logic (9) in E2 they don’t get in; they need a different template.

## Testing of candidate E2.2, 2026-11-22

The branch includes E2.1 from `main` (`cf93c5b6f`). In mergers `30e0a0139` everything 31 file2.2 in Jivat coincident `2101d98eb`. The contract for this version on NEWWORLD and OLDWORLD was passed with the code 0. Seven sessions1 gave 1428 events concurrent with VM. The journal is saved in `/mnt/shared/gothic-ai/npc-events-e22/contract-2101d98/`.

Review finds loss of external `AI_GotoWP` when loading old queue. Game code correction — `6f8979c7e7548141370f0294697f31f241261f86`. The first contract required the next team to have a look immediately after downloading, and ended with a code 1. Simplified move is entitled to leave your team in the head of the queue. On `79e2aee7ed94f9b9c0c02c31fef262ca08aa386e`, the contract checks the place of the gaze. In two saves, before and after the start of the `FP_STAND_CITY_10`, NPC performed a look at the target point. After returning to the line, the former owner remained one lock. The full contract was held on two cards with the code 0, including 1428 matching events1. Both journals are stored in `/mnt/shared/gothic-ai/npc-events-e22/contract-6f8979c7e/` and `contract-79e2aee7e/`.

Candidate's vault database — `/mnt/shared/gothic-ai/npc-events-e22/store/base/e6e117cbf9a561464b41d87720b2693ad08795aaab3944a977ca0a437be5dc46`. After the merger, the importer’s imprint changed.  `2101d98eb` 's base matched the 21 original archive 257 individual source files and SHA-256 statements all 37 354 result files.  `activities.json` v2 at the guard confirmed `point` recording with the name of the dot `STAND`.

The assembly was used to receive the `79e2aee7ed94f9b9c0c02c31fef262ca08aa386e`. SHA-256  `gothic-body-runner` — `7c662da8cb728922c3ba406bebc3678632e9a884531fe38a347e536f567f1ca3` – working games — `adfd25f2d043c2dd7c94c4d76f910a181b308d1707126170c19b04d87d813f18`. Both matched binaries from the full contract archive.

`load_rewind`  `79e2aee7e` has been on Ryzen since its first launch, gq `57788b1f57ef`, `LLM=off`, `TTS=fake`, `ASR=fake`. Za 48 passed 4 check-up 4 - rollback 30,335 c. presentations NPC, the story world and death NPC. Exit code 0. Journals and `result.json` are saved in `/mnt/shared/gothic-ai/npc-events-e22/load_rewind/`.

### Canonical day 73106

One screenless launch on Ryzen, gq `a5a736f73fe6`.  B candidate has events and records turned on by default. Control A - the accepted derivative E2.1 corrected `on_routine_wp` and `JIVAT_ACTIVITY_EVENTS=0`. Both sides started in fresh `NEWWORLD.ZEN` with `auto` and streaming. Candidate teams — `seed 73106`, `cheat god`, `world-check NEWWORLD.ZEN`, `goto NW_XARDAS_TOWER_VALLEY_091`, `npcday 1440 5 shared probe`. The control has the same sequence without `probe`.

Both magazines ended at 1440,003 game minutes. In each 289 sample, 304317 strings and 1053 NPC with hero. For reconciliation, there are 304028 common marks without hero, one-way marks and missing at the end NPC — 0.  12264 candidate has events per 1049,723 s, insertions, deletions and deaths — 0.  `npc_day_parity.py` and its tests matched `bd34d1ef438e56304a5f753743495792cbceb89d`, all 12 thresholds of `points` profile matched in value.

| Measurement | Only `ZS_STAND_GUARDING` | All five forms |
|---|---:|---:|
| Regular markings A | 15421 | 31585 |
| The same FP held by coordinates | 9130 / 9142 (99,868738 %) | 20393 / 20406 (99,936293 %) |
| For purposes A / B | 9127 / 9122 | 22320 / 22322 |
| In A/ B position, including legitimate expectations | 14169 / 14160 | 29887 / 29886 |
| Comparable poses B /A | 9116 / 9125 (99,901370 %) | 22279 / 22280 (99,995512 %) |
| Legitimate expectations A / B | 5084 / 5087 | 7657 / 7660 |
| Comparison of physical parishes / reference parishes | 177 / 178 | 340 / 341 |
| Delayed arrival of p95 / max, game minutes | 0 / 0 | 0 / 5 |
| Missed segments / stuck NPC by meter / double classes | **15 / 3 / 0** | **15 / 3 / 0** |
| Thresholds passed | **10 / 12** | **10 / 12** |

Both `max_point_missed_segments` and `max_activity_stuck` are required 0. The other four forms are 12/12. For comparison, on two different control grains, the guards matched 99,945307 % of posts, had 5084 / 5080 legitimate expectations. All three missing segments of the archive pair were PAL_227  `SHIP_DECK_29`. [Measurement of E2.1](e2-tolerance.md).

| NPC goal | Missed segments, minutes from the beginning | What you see on the same seed |
|---|---|---|
| `PAL_227_SCHIFFSWACHE#0`, `SHIP_DECK_29` | 50–55, 110–115 |  B is still `SHIP_DECK_08` in the first window and `SHIP_DECK_16`. On 110-One minute B hold `FP_STAND_SHIP_01` formerly `SHIP_DECK_20`on 115- Still coming. In both windows, I managed to take a spare stand. These two lines coincide with the intergrain. In the third archive window, 170–175 B took the right stance for the 175 minute. |
| `PAL_228_SCHIFFSWACHE#0`, `SHIP_DECK_03` | 90–95, 170–175, 230–235, 290–295, 350–355, 410–415, 470–475, 590–595, 650–655, 710–715, 770–775, 1430–1435 | In all 12 windows, A ends in the legal rack on `SHIP_DECK_03`.  B has no post grab, no legal rack. In seven windows, B is already at the first mark within 500 cm of the target `body=1`. At the second mark of all 12 windows, it is still in motion. All 12 segments are new. |
| `KDW_1404_ADDON_RIORDIAN_NW#0`, `NW_TROLLAREA_PORTALTEMPEL_34` | 1440–1440 | At the last mark, the coordinates of the body in A and B coincide. A holds `FP_STAND_RIO`.  B at `zs_end` has already released the post, `fp_available=1`, `on_routine_wp=0`. This is one new physical parish pass on the magazine's edge. |

In 14 of the 15 missed segments A fulfilled the condition of arrival of the spare rack. On the ship, the moments of starting states differ at the same change time TA. For example, PAL_227 ’s target switched to `SHIP_DECK_29`  t=49,9929. V B condition beginning t=48,2367 on the previous line in- t=50,5163 already new. U PAL_228 target `SHIP_DECK_03` in t=89,9967, between-start B in t=88,6675 and start A in t=90,7538. Results for `zs_start` — 83 / 84  PAL_227 and 84 / 90 in PAL_228 in A / B.

On `79e2aee7e` starting-point Loop could have done something before End, and eventual `Npc::tickRoutine` finish-up `tickActivityEvents`. Riordian's observation is limited to the last mark of the day. The duration of the downtime after it is unknown.

 `VLK_413_BOSPER#0` has both 0 pass profiles. On t=0–955 both sides 192 legitimate expectations and 191 pose on t=1260–1440 — 36 expectations 36 pose. Availability options for four controversial cross-arm markings recalculated from archive. In all 16 combinations, the guard and the five forms have the same refusal 15 / 3. For all forms, the number of expectations A varied from 7657 to 7661 at 7660 at y B.

 `npc-day-script.json` at the 1398 Guard.  Init / Loop / End — **466 / 0 / 470**, from the recording performed 466 Init and 470 End. Archival landmark D4 scoot shared-flowing — **459 / 287811 / 463**.  `npc-day.json` at the guard 572 step of post selection, 466 entrances, 551 wake up at the end of the queue 3 on release, 470 on line endings, 49153 on gesture casting time and 18 on visibility rechecks. Causes of `loaded`, `attached`, `attach_failed`, `detached`, `interrupted`, `watchdog` slack 0. The total counters of the watchman, expired with armor, armor without a living owner and double occupation are also equal 0. [Profiling D4](d4-baseline.md).

Seven object classes E1 profile `tolerances-activity` **15/15**. Of the 3837 marks in 3796, both sides held the same object, discrepancies of the 0 object, time on the object B/A = 1.  386 parishes p95/max equal 0/0 minutes stuck 0.

Primary journals are in the `/mnt/shared/gothic-ai/npc-events-e22/seed-73106/`. Near `analysis-73106/` are stored `guard.json`, `points.json`, `e1.json`, their Markdown and 1 / 1 / 0, `candidate-16.json` and SHA-256 inputs.  `npc-details-73106/npc-differences.json` contains the paired marks and events of each pass. A local copy of these catalogues and `load_rewind/` — `.bench-out/e22/acceptance-79e2aee7e/`. Control used from `/mnt/shared/gothic-ai/npc-events-e2/accepted-calibration/seed-73106/`.

Pablo pair prepared for `79e2aee7e`.  `/mnt/shared/gothic-ai/npc-events-e22-replay/pablo-guard-events-off.mp4` and `/mnt/shared/gothic-ai/npc-events-e22-replay/pablo-guard-events-default.mp4` files contain 40 with and 1200 frames.

### Line at the end of the line and post transfer

In journals of the same seed median from `zs_end` to the next `zs_start` y both ship guards are equal to 0,4672 minutes in VM and 0,2175 on the ship `79e2aee7e`. For PAL_227 beforehand t=50 paused 1,0551 / 0,2175 minutes (VM /candidate) for PAL_228 before t=90 — 0,4671 / 0,2175.  Init takes the line that is acting after the queue. Of the 12 passes, PAL_228 's one covers a string it completely missed. In six cases, he selected the desired string after 7,91–8,15 minutes after it began, in five - after 0,14–0,29 minutes, while still at the previous post.

In `guardActivityWorld` on `SHIP_DECK_29` and `SHIP_DECK_03`, the guard is within approach radius, his previous conventional WP is different from the target, and the posts are occupied. VM stake `AlignToWp → T_STAND_2_HGUARD`. If a line expires in this bar, then it follows `T_HGUARD_2_STAND`. On the `79e2aee7e` code, both guards received an extra `GoToPoint` in the first case, in the second - only an output. In `e3c1d4cd353ad7c06a4259f3bb0f3c098633070a` fix, the usual wait and final step put teams in order VM. Return after external transfer and release of the previous place at the campfire are checked separately. The daily archive contains ZS marks and events, but not a personal track of teams and throws. It is not possible to determine from this archive what contributions these teams made to each of the 14 ship windows.

Riordian's 20:00–08:00 and 08:00–20:00 set the same guard on the line `NW_TROLLAREA_PORTALTEMPEL_34`. End puts out animation. On the border t=1440 old-timer `FP_STAND_RIO` at the same coordinates of the body as in VM. The fix holds the post to Init of the next line, including when the last queue loads. The new Init is still checking the distance to the WP. A real move from a post or a transition to dialogue frees the lock. After this interruption, the external stroke receives a regular lock. The downloader distinguishes these cases by marking the current guard in the hours not used before Init next Loop. The composition of the save fields is the former.

Red playback on the former game code - `shift-rows-before/contract.log` (gq `5a46aca97bc5`, code 1). The first check of the corrected queue was held on both cards (`c164db9b5ac8`, code 0). Extended verification required to hold the post up to the re-rack (`d0ca77708111`, code 1). Stack in `shift-lock-release/trace.log` shows lock removed started `GoToPoint`. In `720900ee0167e09c1f3edfb93e3e612f184442bc`, the contract separately checks the transfer between the lines and the progress of the new contract Init. The game code matches the `e3c1d4cd3`.

 `720900ee0` contract passes through `gothic-placed-items-contract`  NEWWORLD and OLDWORLD (gq `382285d300fd`, code 0). In `guardActivityWorld`, one lock is preserved until the next Init. The distance from the post to the point of the new line was 509 cm at the threshold of the approach 500 cm. New Init starts and releases post. The magazine is in `/mnt/shared/gothic-ai/npc-events-e22/contract-720900ee0/contract.log`, play and runner for Linux - `/mnt/shared/gothic-ai/npc-events-e22/build-e3c1d4cd3/`. The daily result above relates to `79e2aee7e`.

### Repeat after correction seed 73106

**Strict result: 3 missed segment in one NPC with a 0 tolerance for both indicators.**  15 has disappeared from the previous 13 passes, two have survived and one has been added. Guards separately and all five forms passed 10 from 12 checks.  `max_point_missed_segments` thresholds are exceeded and `max_activity_stuck`. Each NPC with a missed segment gets into the counter once.

In direct diagnostic check of the `recheck-720900ee0` (seed 73106) guard with the original 73107 passed 12/12 checks at zero passes stuck NPC and collisions, maximum delay in 0 minutes and matching FP held in 99,945325 % of cases (`/mnt/shared/gothic-ai/npc-events-e22/recheck-original-73107/guard-vs-original-73107.{json,md}`).

The only allowed repeat was in gq `78f81714bc34` on Ryzen with the code 0. HEAD at launch time – `35f081b10c4c163afae326fb943effa550cd3b08`, game code – `e3c1d4cd353ad7c06a4259f3bb0f3c098633070a`, contract assembly — `720900ee0167e09c1f3edfb93e3e612f184442bc`. SHA-256  `f723a9db135a58fb40e4e0ccca3c633d7ea882c434ac6ee54e06cf149471449b`, working headless runner (PID 711785) — `6f593ef2264b64d581fe8bf13c2719f09caaab6ddc0eda2fae5623ab14d822d1`. Both amounts matched the contract archive.

Control A - the same accepted derivative 73106.  B candidate has v2 `e6e117cbf9a561464b41d87720b2693ad08795aaab3944a977ca0a437be5dc46` database with `point/STAND` record, events and default records. The script file matched the first candidate.  `NEWWORLD.ZEN` in `auto` and streaming are performed `seed 73106`, `cheat god`, `world-check NEWWORLD.ZEN`, `goto NW_XARDAS_TOWER_VALLEY_091`, `npcday 1440 5 shared probe`.  B has 988,410 with 1440,003 minutes of game minutes, recorded 289 samples 304317 lines, 1053 NPC with hero and 12242 events. Unilateral markings missing at the end of NPC, insertions, deletions and deaths 0.  304028 scores without a hero.

| Merillo | guardool | Five forms |
|---|---:|---:|
| Regular markings A | 15421 | 31585 |
| Same held FP | 9136 / 9142 (99,934369 %) | 20396 / 20406 (99,950995 %) |
| For purposes A / B | 9127 / 9126 | 22320 / 22324 |
| In A/ B position, including legitimate expectations | 14169 / 14165 | 29887 / 29891 |
| Comparable poses B /A | 9112 / 9116 (99,956121 %) | 22275 / 22271 (100,017961 %) |
| Legitimate expectations A / B | 5084 / 5082 | 7657 / 7655 |
| Comparison of physical parishes / reference parishes | 178 / 178 | 341 / 341 |
| Delayed arrival of p95 / max, game minutes | 0 / 0 | 0 / 5 |
| Missed segments / stuck NPC by meter / double classes | **3 / 1 / 0** | **3 / 1 / 0** |

| NPC | Passes on the first candidate on repeat | What the repeat log showed |
|---|---:|---|
| `PAL_227_SCHIFFSWACHE#0`, `SHIP_DECK_29` | 2 → 3 |  50–55 has survived and 110–115. Added 170–175. On t=55, 115 and 175 control is at the goal  B is still coming. Nearby WP at B these three moments — `SHIP_DECK_22`, `SHIP_CREW_CAPTAIN`, `SHIP_DECK_12`. On t=170 B still holds `FP_STAND_SHIP_01` formerly `SHIP_DECK_20`. |
| `PAL_228_SCHIFFSWACHE#0`, `SHIP_DECK_03` | 12 → 0 | All of them 12 the former windows with a beginning on t=90, 170, 230, 290, 350, 410, 470, 590, 650, 710, 770 and 1430 second mark shows legal rack on `SHIP_DECK_03`  `fp_available=0`. |
| `KDW_1404_ADDON_RIORDIAN_NW#0`, `NW_TROLLAREA_PORTALTEMPEL_34` | 1 → 0 | On the right border t=1440 A and B matching coordinates NPC and retained `FP_STAND_RIO`. |

Three PAL_227 windows match the original grain-interview 73106 → 73107. On the same seed, all three are considered passes. Both ship guards have a median interval from End to the next Init returned from 0,2175 game minute to benchmark 0,4672.  PAL_227 has a `SHIP_DECK_29` string in the first window began B on t=58,8379A has a t=50,5163. In the third window B started on t=170,3267before A (171,7122), ce t=175 still from the previous post. The journal establishes the divergence of route and phase on the marks. To determine the first team to disperse, you need a personal queue and throws between marks.

All 16 combinations of the four controversial availability marks give 3 a pass for one NPC on guard and in five forms. Across the five, the number of legitimate expectations A varies from 7657 to 7661, while B has the same number 7655. The other four forms are individually 12/12 in all combinations. Bosper has 0 passes in both profiles. In both samples on t=0–955 recorded 192 legitimate expectations and 191 mark in pose on t=1260–1440 — 36 expectations 36 posture.

 `npc-day-script.json` at the 1398 Guard. Init / Loop / End — **460 / 0 / 464**, from the recording is made 460 Init and 464 End. Historical landmark D4 scoot shared-flowing — 459 / 287811 / 463. The machine performed the 992 step of post selection. In the journal 460 entries, 659 awakenings after queue, 1 upon release 464 end-of-line, 49284 gesture deadline and 18 revisited visibility checks.  `loaded`, `attached`, `attach_failed`, `detached`, `interrupted` and `watchdog`  0. The common counters of the watchman, expired with armor, armor without a living owner and double occupation are equal 0.

Seven sessions1 passed **15/15**. On 3837, 3796 scores in cases A and B held the same object. Distinctions between object and stuck NPC — 0, time on object B/A = 1. Compared 386 parishes, p95/max = 0/0 game minutes. One game day, e2e windows and new video recordings were spent on repeating — 0. `load_rewind` and both of Pablo's 40-second clips above are related to `79e2aee7e`.

Source logs and verified binary hashes lie in `/mnt/shared/gothic-ai/npc-events-e22/recheck-720900ee0/`.  `recheck-analysis-720900ee0/` is stored near `guard.json`, `points.json`, `e1.json` with 1/1/0, `candidate-16.json`, `npc-differences.json` with marks and events, `segment-changes.json` with a difference of two candidates, calculation team and SHA-256. Local copy — `.bench-out/e22/recheck-720900ee0/{day,analysis}/`. The 5 of candidate inputs, 3 of control input and 17 calculation files are checked on the storage.

### Decision on the guard

 2026-11-22 user "solution – Accept only these three windows as a scatter of the original and pour after checks". It refers to `PAL_227_SCHIFFSWACHE#0` on `SHIP_DECK_29` in **50–55, 110–115 and 170–175** minutes from the beginning of the day. Another NPC, goal, line boundary or other threshold failure - reason to reject the result. The strict profile on 73106 still gives **10/12** for the guard and for five forms (3 pass, 1 NPC). A direct comparison of the same guard with the original 73107 gives **12/12**, seven E-classes1 — **15/15**.

Machine reconciliation confirmed the exact match of all three entries in `recheck-analysis-720900ee0/{guard,points}.json` and in the calibration of the original 73106 → 73107 (`npc-events-e2/review-f1-f4/noise.json`). The original couple had the same routine for everyone 304028 the following is the case, so the clarification of E2.1 target-linkage WP keeps this list. In all 16 accessibility variants, the guard and five forms have the same two failures, the other four forms separately — 12/12. The result with the lists of windows and hashes of the original JSON is recorded in the storage `/mnt/shared/gothic-ai/npc-events-e22/acceptance-720900ee0/verified.json`. It is played by the neighboring `verify.py` team `python3 verify.py /mnt/shared/gothic-ai`.

## Engineering inspection E2.3

Instructions section of the established `GOTHIC.DAT` (SHA-256 `b6cd55ed7e9963ba24251f8484a510d39a1b36e3883af978f1ea2917a14d530b`) matched the E archive2 everywhere 2 248 339 bytes. In a normal game, five consistent records are recorded `point` with seven classes of E1 give 12 from 55. For daily reception, 73106 control and the previous decision on three windows of the guard are in effect.

Merillo now checks the routine at the counter `ZS_STAND_WP`. For `ZS_PEE`, the posture is counted only on its physical point. On the archive pairs 73106 → 73107, 73106 Eh2.2 and 73107 Eh2.2 four forms were separately completed 12/12.  51 matched arrival to the fire, 88 matched to crossed arms 22 on the rack on WP and 2 on PEE in each pair. The first two pairs have the same 10/12 in all five forms and the same three `PAL_227` windows on the top of the top `SHIP_DECK_29`. Third couple 12/12. Profile and thresholds maintained.

### Base and assembly for the first run

The short contract, `load_rewind` and both technical records share a common NotR base with `activities.json` v3 and a print `d0108a58763a6bfd14e85052571910906ba7ea2a6adcd1d35cede7b8cce66336`. In all nine language variants, the game chose the program `a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c`. Its v3 section contains point records `ZS_SIT_CAMPFIRE`, `ZS_STAND_ARMSCROSSED`, `ZS_STAND_WP`, `ZS_PEE` and `ZS_STAND_GUARDING`. SHA-256 description of the program - `37f8a07f776628aefb86fb0e1200813db9450f2fd28ba0e791cef164b91b89c1`, its binary file — `e8b24e3b2eab1dd8661ca0a68241204286a9e2cceed6a440340dc94e0467e412`. [Base Catalog, Section Hashes and C++ Verification](#checking-records-ryzen).

The format fingerprint depends on all `activitydefinitions.h` bytes, including comments. On `64e410d3a4d178dbda22ca490d200a89476b0bfc`, the headline matched the importer. The game code is left out `68f542018ae11f96cae5a83ebbbb87e00fdabc56`. The game, runner, build log and `contract.log` lie in `/mnt/shared/gothic-ai/npc-events-e23/contract-927d87452/`.

| Programme Linux | SHA-256 |
|---|---|
| `Gothic2Notr` | `5fecfe89fc44b7dd1aa01994a4335a90799c2beff057691a933a7e43a9536932` |
| `gothic-body-runner` | `4531e477b6fb7186712689ccf4f8029bc23da1ee3c0ff63ae0c1fd3065446368` |
| `gothic-placed-items-contract` with `b6d7c6625` checks and `927d87452` | `45f76b1975cfc5bb1bc3b6a54961b0bc2b66194206e096d4fb5acdd3f547aee3` |

The short Ryzen game contract passed 357 s (gq `934d6c3f1db3`, code 0, NEWWORLD and OLDWORLD). The number of Loop calls coincided with the number of inputs to the VM. In order "bonfire, crossed arms, stand on WP, PEE" with `JIVAT_ACTIVITY_EVENTS=0` obtained **8 / 10 / 6 / 4**, with events included — **0 / 0 / 0 / 0**. In three forms with FP, release awakened the waiter once, at the stand on the back of the sack WP — 0. In both modes, the original story assistant caused one earthquake.

A typical window game was completed by `load_rewind` in one run (gq `85d6050241e8`, 4/4, code 0). Downloaded time back from 30 345 to 101 ms, to 30,244 from back. Restored performances NPC, story world and death NPC. The game process is checked SHA-256, base, key `-window`, `LLM=off`, `ASR=fake` and `TTS=fake`. Script log and process shot — `/mnt/shared/gothic-ai/npc-events-e23/load-rewind-64e410d3a/{e2e.log,process.txt}`.

Summary of two technical records `bauer965-campfire` captures 1200 frames for 40 s NPC in view of all 1200 frames of each recording, `occl=0`. At 25 second and until the last frame, a sitting position at the campfire is recorded. The game hashes and base metadata in both launches matched with a short check.

| Mode | Application gq | File in storage | SHA-256 MP4 |
|---|---|---|---|
| `JIVAT_ACTIVITY_EVENTS=0` | `5f206c396b27` | `/mnt/shared/gothic-ai/npc-events-e23-replay/off/bauer965-campfire.mp4` | `ec4be94ac9e1c5c41b2811e61d8e65703bd59c2d6050d101dc3bd848c46e74a2` |
| Default events | `43eb3e803907` | `/mnt/shared/gothic-ai/npc-events-e23-replay/default/bauer965-campfire.mp4` | `fff3c698d687bc738b2e2ed1b7c329303b75db097baab50add931c2f7f984724` |

### Daily reconciliation E2.3

First run before revision corrections. One B run on Ryzen (gq `4d8121fda7b6`,  0) passed 1440,003 game minute for 1020,371 s  289 samples are recorded, 304 317 strings are recorded 1053 NPC with hero and 12 241 event. Inserts, removals and deaths - by 0. In the fresh NEWWORLD with seed 73106, `auto` and streaming worked out the script `npcday 1440 5 shared probe`. His file matched by a bit with `recheck-720900ee0`. SHA-256 the runner process (PID 857192) coincided with the archival binary. The path to programs in the game log contains the same baseprint as the window launch (PID 857307). Source logs, including `npc-day-script.json`, launch files, and `process.txt`, are found in the `/mnt/shared/gothic-ai/npc-events-e23/day-64e410d3a/`.

The Loop table shows the engine calls and VM instructions from `npc-day-script.json`. In the previous day, E2.2 four new forms were still in operation VM. In B, the recordings executed each Init call and End. The Init Challenges Remained. Seven sessions of E1 from the records 374 Init and 377 End, calls and instructions Loop — 0. Watchdog awakenings, expired armor, armor without a living owner and double B classes 0.

| Form | Loop Eh2.2, calls/instructions | Loop B, call/instructions | Init / End in B | Steps of location selection / timing of gesture in B |
|---|---:|---:|---:|---:|
| `ZS_SIT_CAMPFIRE` | 100 660 / 6 642 591 | 0 / 0 | 37 / 28 | 157 / 0 |
| `ZS_STAND_ARMSCROSSED` | 178 686 / 6 551 964 | 0 / 0 | 64 / 69 | 256 / 30 930 |
| `ZS_STAND_WP` | 38 842 / 784 989 | 0 / 0 | 10 / 11 | 28 / 6638 |
| `ZS_PEE` | 4736 / 109 008 | 0 / 0 | 4 / 3 | 10 / 0 |
| `ZS_STAND_GUARDING` | 0 / 0 | 0 / 0 | 460 / 464 | 992 / 49 276 |

The fire in B has one End more than both VM and E controls2.2. Up to the last tick, all four journals have the same number of inputs and outputs for each NPC from the `ZS_SIT_CAMPFIRE`. On t=1440,003 at `BAU_969_BAUER#0` line-up `ZS_PICK_FP NW_FARM3_FIELD_01`.  B already has End fire, body still sitting (`BS_SIT`), lock removed. In A2.2 this border is maintained `FP_CAMPFIRE_NW_FARM3_REST_08`.

#### Points, poses and missed segments

Each VM archive has all 304 028 scores matched without a hero. The acceptance criteria is given by VM 73106 control and the previous list of three guard windows. VM 73107 it is used to diagnose the differences between the grains. In the FP table, comparable poses are given for the main control of A. "Same FP" means the coordinates of the physical point being held match. The WP stand does not occupy a free point.

| Form | Mark A | Same one FP | Postures A / B | Parishes |  p95 delay/max., min | Checks with VM 73106 | Checks with VM 73107 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Fire | 4939 | 4757 / 4850 | 4844 / 4844 | 51 | 0 / 0 | 12/12 | **11/12** |
| Crossed arms | 9188 | 6335 / 6401 | 6377 / 6386 | 88 | 0 / 0 | 12/12 | 12/12 |
| Stand on WP | 2021 | — | 1921 / 1921 | 22 | 0 / 0 | 12/12 | 12/12 |
| PEE | 16 | 13 / 13 | 13 / 13 | 2 | 0 / 0 | 12/12 | 12/12 |
| guardool | 15 421 | 9132 / 9142 | 9113 / 9110 | 178 | 0 / 5 | **10/12** | 12/12 |
| Five forms | 31 585 | 20 237 / 20 406 | 22 268 / 22 274 | 341 | 0 / 5 | **10/12** | 12/12 |

The guard and the five forms of the 73106 only two zero thresholds in terms of the number of missed segments are exceeded (2) and the number of people stuck NPC yardstick (1). It's `PAL_227_SCHIFFSWACHE#0` on `SHIP_DECK_29`, **110–115 and 170–175**. On t=115 and 175 control is at the target when employed FP, the nearest WP candidate is `SHIP_DECK_16` and `SHIP_DECK_11`. Window 50–55 it was due to a legitimate expectation of t=50, when B was on target WP when it was not available FP. In all **16/16** combinations of four undefined visibility features, the omissions and profile results matched. On five forms, A from 7657 to 7661 has the legal expectation mark B — 7656. Double-tasking — 0.  73107 control matched 342 arrivals of five forms, passes — 0.

Eh1 passed **15/15 every-watch**. With 73106 matched 386 parishes, p95 and maximum latency equal to 0 stuck NPC — 0.  3795 of 3796 occupied marks saves the same object. The only difference is the `VLK_404_LUTERO#0`. On t=735 control holds the puppeteer `BOOK`, B picks him up t=740. With 73107 matched 383 parish and 3792 from 3793 occupied marks.

#### Difference between fire and VM 73107

 VM 73106 coincided with **4757 from 4850 FP (98,08 %)** and all 51 parishes.  VM 73107 matched **4524 from 4849 FP (93,30 %)** at threshold **94 %**. Of 51, 50 parish pairs matched in time, and `BAU_934_BABERA#0` arrived at `NW_FARM4_REST_02` from the candidate five game minutes earlier. In both 0 checks, passes and double classes.  325 inconsistencies in 232 are in `BAU_967_BAUER#0` and `BAU_968_BAUER#0`. In VM 73107, they swapped `FARM3_REST_06` and `FARM3_REST_09` at the same campfire (12683),  116 scores for each. On t=870 at `BAU_938_BAUER#0` both controls have been recorded `FP_CAMPFIRE_FARM4_01`.  B 's field is still empty. NPC in all three records, it goes t=875 he's sitting on this one FP. The same difference is seen in E2.2where VM 73107 coincident 4616 from 4849 place (95,1949 %).

Others **92 mark** belong `BAU_943_BAUER#0` on `NW_FARM2_OUT_09`, t=800–1255. Both controls and E2.2 choose `FP_CAMPFIRE_NW_FARM2_REST_03`, B choose `FP_CAMPFIRE_NW_FARM2_REST_01`. Both places by the fire 15657. On all 92 marks, NPC sits at a selected point in `BS_SIT` with an empty queue. In all four entries, Init began with the t=772,0929. Do t=795 inclusively NPC and the route matches.  FP is available at this mark, NPC itself is still coming, `BAU_944_EHNIM#0` is next door `REST_02`. On t=800 both versions have already landed the farmer. Both VM and the machine select the nearest free visible point from the position NPC through the `World::findFreePoint`. The difference is localized between the end of the approach and the choice of place to t=795–800. Five-minute logs give the query interval limits.

Profiles, visibility options, name passes with neighboring marks, phases and hashes of inputs lie in the `/mnt/shared/gothic-ai/npc-events-e23/analysis-64e410d3a/`. Nearby, an analysis of all 325 inconsistencies with coordinates in `diagnosis-campfire-64e410d3a/campfire-fp.json` and the march to the fire on four archives in the `diagnosis-farm2-64e410d3a/farm2-approach.csv`.  73107 Reconciliation Keeps Diagnostic Failure at Same Threshold 94 %.

### Retesting E2.3 after-review

In NPC with crossed arms and in the stand on WP, the gesture is played out on the first stroke of perception, when at least 6 seconds have passed since the beginning or reset of the timer. The NPC rising from the fire retains its place until it leaves. After the cancellation of the approach, four classes continue from the current situation. A second-time shifted NPC, which has already reset the link to the dot, is again looking for an available place next to it.

In the repeated day used assembly `96edfff5d3ce180f5e5e230af4c35cf815def1c7`. On Ryzen, she opened a base `3062f50e990739f2365f1c905662b75da24c5aa8279ec97c011c4aeccca2b6ee`.  NEWWORLD and OLDWORLD game contract passed over 392,938  (gq `99462860a800`). For fire, crossed arms, stand on WP and PEE in the original the mode was 12 / 12 / 8 / 5 inputs to the scripting Loop. In the event mode, each class had them 0. The original story assistant worked once in both modes. On the real game tact, the timer boundary and order of throws are checked, the transfer of the seat after getting up, the continuation of the interrupted approach and the return of the waiting NPC to the free point. Stand on WP queued up move to its waypoint and alignment.

The game, runner and contract journal lie in `/mnt/shared/gothic-ai/npc-events-e23/qualified-96edfff5d3ce/`. SHA-256 games - `d468df620e74e4ac6f007741139546a0fc8207b9fea8ae7eadb9e2bdf3bfe5fa`, runner - `ffdfee2b7e54c6744a85abee9f7c6dbc827152fe4a543480dbd105d37dc3b8c6`, contract — `da88f4f03be4c5d1d9d76053b308841d5b36175c363f84c5ce8dd13db8a407b0`.  `process.json` records the path to the downloaded database and the hash of the executable process file.

Permitted repeat on seed 73106 (gq `4092d3361d63`)  1440,003 minutes of gameplay for 1175,665 s In 289 304 317 samples, the 1053 character with the hero 12 249 events, 0 insertions, deletions and deaths. All four service meters are equal to 0, including double seating and watch period activation. In the `npcday 1440 5 shared probe` scenario, NEWWORLD is used, and the automatic selection of detail is used streaming. The primary journals and hash of the process that worked are in `/mnt/shared/gothic-ai/npc-events-e23/day-96edfff5d3ce/`.

| Class |  Loop challenges in E2.2 |  Loop calls/ VM instructions in repeat | Init / End note-book | Place checks | Timeline of the gesture |
|---|---:|---:|---:|---:|---:|
| Fire | 100 660 | 0 / 0 | 37 / 27 | 156 | 0 |
| Crossed arms | 178 686 | 0 / 0 | 64 / 70 | 257 | 30 570 |
| Stand on WP | 38 842 | 0 / 0 | 10 / 12 | 29 | 6580 |
| PEE | 4736 | 0 / 0 | 4 / 3 | 10 | 0 |

In the previous day, E2.2 the cross-handed 30 491 timer reset, at the rack on WP — 6584. In the first run of the A2.3 was 30 930 and 6638. A short contract separately checks the exact stroke of the first draw in the same pose. At the end of the repeat day, `BAU_969_BAUER#0` kept `FP_CAMPFIRE_NW_FARM3_REST_08` with a body in `BS_SIT` as in E2.2.

Both VM benchmarks are matched to repeat across all 304 028 marks without a hero. For each of the new forms, all 12 criteria with each standard are passed. The WP rack occupies the route point and does not participate in the calculation FP.

| Class | Coming from VM 73106 / 73107 | Same FP with the same VM 73106 | Same FP with the same VM 73107 |  p95 /max delay with VM 73106, min |
|---|---:|---:|---:|---:|
| Fire | 51 / 51 | 4849 / 4850 | 4616 / 4849 | 0 / 0 |
| Crossed arms | 88 / 89 | 6397 / 6401 | 6405 / 6408 | 0 / 5 |
| Stand on WP | 22 / 22 | — | — | 0 / 0 |
| PEE | 2 / 2 | 13 / 13 | 13 / 13 | 0 / 0 |

On the main standard 73106 at the guard and the general sample on the 10/12. Both failures occur in three previously agreed windows of one `PAL_227_SCHIFFSWACHE#0` on `SHIP_DECK_29` in 50–55, 110–115 and 170–175 minutes.  VM 73107 at the guard and the total sample at the guard 12/12. Seven object classes E1 passed 15/15 each VM. At the fire, the coincidence of places was 99,98 % with the main standard and 95,19 % with the second at the same threshold 94 %.

In all 16 visibility variants, four new forms passed 12/12, and the guard repeated exactly three accepted windows. In both comparisons, NPC came to the same fire in all cases (51 of the study 51).  VM 73106 coincides with the time of each arrival. With VM 73107 matching 50 arrivals, one NPC came five game minutes early. Previous 92 place differences from `BAU_943_BAUER#0` farmer disappear. On the main standard, only one mark differs `BAU_938_BAUER#0`. With another seed, two farmers swapped adjacent seats by the same fire. Both reports, 16 combinations of visibility, differences in NPC and the correspondence of fires to objects of the world lie in the `/mnt/shared/gothic-ai/npc-events-e23/analysis-96edfff5d3ce/`.

**Recent corrections.**  `b0eb0c42a87de7f69404279289c15d8a71aa3e23` build keeps FP busy even when boarding and standing are scheduled in one stroke. When the racks are interrupted, the point remains occupied until the exit. V NEWWORLD check-out NPC on 135 between `FP_STAND_SPIELPLATZ_05` and `_06`. From a new position, NPC finds a spot at the fire. After turning to physical noise, the arm-crossed rack is aligned again at its post. The contract reproduces these cases in both regimes. For four new VM classes, it was 14 / 13 / 8 / 5 inputs to Loop, with events — 0 / 0 / 0 / 0.

The contract with NEWWORLD and OLDWORLD on this assembly passed 423,349 s the (gq `9ba490698e07`). The executable game file has SHA-256 `220f291c98c796571fa8123165885559908335be125b47f763264e5d0ae5ad04`. Verified source, base, process hashes and log are saved in `/mnt/shared/gothic-ai/npc-events-e23/qualified-b0eb0c42a87d/`.

A normal `b0eb0c42a87d` window game has been played `load_rewind` (gq `7b0673fb45a3`, 4/4). Downloading brings back time from 30 115 to 101 ms. Checked the picture NPC, the state of the story world and the event of death.  `/mnt/shared/gothic-ai/npc-events-e23/rewind-b0eb0c42a87d/` contains `e2e.log`, the hash of the game and the print of the actually open base. The summary of the two builds reproduces `verify-results.py` in `/mnt/shared/gothic-ai/npc-events-e23/acceptance-96edfff5d3ce-b0eb0c42a87d/`.

The user’s solution from 2026-11-23 is to accept the daily `96edfff5d3ce` build reconciliation along with the game check of the latest `b0eb0c42a87d` fixes and pour after the normal download and CI. Full day measured on the first of these two assemblies.

## Risks of the original plan

- **Race for a point.** Now it is hidden by poll: the loser on the next Loop just chooses again. In the event scheme, the loser is obliged to receive the event, otherwise it is up to the watchdog period.
- **Same-name points when loading.** The castle is being restored by name; in normal motion, the wrong one may take the same two names. Checking proximity after loading catches it, but the lock itself may be at a nearby point. Check in with the A2.2 code-to-code.
- **Nearest noise WP** guard (98,7) Percent disassembled in E2.1: mainly different phases of movement between posts on a five-minute grid, rather than different held FP. Names and 201 mark are given in [report](e2-tolerance.md); the threshold was not met by this number.
- **Throwing order** the generator will move more than in the1There are many guards, and each throws once in a while 6 seconds.
