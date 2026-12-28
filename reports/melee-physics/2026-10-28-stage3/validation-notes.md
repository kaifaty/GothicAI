# Physical combat, phase 3 - logic

**Status: done.** The Battle Matrix, FPS and the three videos below are shot on the `e80226368`; subsequent revision corrections are checked separately at the end of the report. The 300 ms low speed window and start in 3 with retained, forced share threshold removed. View evaluates Claude.

## Implemented features

- `[GAME] melee_posture=1` default; `=0` / Marvin `toggle melee_posture` return to their former behavior. `MELEE_POSTURE` pass through `bench.sh`, `e2e.sh`, `ryzen.sh`.
- Total `MeleeImpact::impulse`: `J = velocity_cm_s / 100 × mass × (0,5 + 0,5 × sin(angle))`, limit **60 Nh**; fist/one-handed/two-handed with hand — **1,5 / 2,5 / 4 kg**. Contact keeps world speed. Legacy: `0,7 × MAN_peak`, without bladed flags – **500 / 800 / 1000 sm**, direction from attacker to target, angle 90°.
- People and Hero: `100 × |J| / (120 × physicsMass()/75)`, 30/s recovery after 1,5 with no impacts. Block doesn't change the scale; StumbleA/B preserved; monsters excluded.  100: Live ragdoll without changing HP/KO, with previous return protection NPC. Reclining does not attack/block, normal damage remains. After raising the 0 scale, 4 immunity with a limit 60.
- Start of climb through the standard `recoverRagdoll`, not earlier **1200 ms**. After the KO gate failure, the speed of each part is sufficient **≤20 cm/s and ≤0,5 rad/s continuously 300 ms**;  **3000 ms** is forced to start. Management returns after full control `S_WOUNDED/B → T_WOUNDED/B_2_STAND → Idle`. Transitions have 34/40 frames at 10 FPS, without `next`;  Idle restored after empty layers. Total cutoff 4 removed, animation speed did not change.
- `melee-posture.jsonl`: each stroke, including the final KO/death; pulse, zone, before/after scale, knockdown. `getup_start` write down the drop, start and `forced`; `recover` — start and return to the protective point. OFF in the middle of a fall writes `cancel`, without a false completed transition. HP when creating a body, it checks `knockdown_health`.
- P30, signs, training, protocol, server, ragdoll/Pose and body image parameters did not change. Review corrections do not change weights, thresholds, or staffing durations.

##  Ryzen duels: The final comparison

Hits ON in both modes;  **64 duel**, **100000…100063**, 300 HP, alternating sides distance 250/300/350/400 cm, limit **60 with** for native and P30. P30 — former offline frozen-policy collector, checkpoint SHA256 `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`, temperature 0;  OFF/ON parameters matched, fallback 0.

| Mode | Wins/Losses/Timeouts BDT | Medium, with | Knockdowns/duel | Fallen lost for 3 s | Forced / fall |
|---|---:|---:|---:|---:|---:|
| native OFF | 31 / 33 / 0 | 18,491641 | 0 | — | — |
| native ON | 33 / 31 / 0 | 22,542734 | 67/64 = 1,046875 | 4/67 = 5,970% | 24/67 = 35,821% |
| P30 OFF | 63 / 1 / 0 | 14,553109 | 0 | — | — |
| P30 ON | 63 / 1 / 0 | 21,983281 | 80/64 = 1,25 | 3/80 = 3,750% | 22/80 = 27,500% |

**Native 1,047 higher-point 0,2–0,8; numbers left by the user, J and scale not adjusted.** Used saved final native run, new repeats 0. OFF removed to edit only active ON-path.

| ON | Falls/Starts/Completions | Before kick-off, MS: min /median / max | Staff transition, MS: min /median / max |
|---|---:|---:|---:|
| native | 67 / 64 / 56 | 1200 / 2483,5 / 3000 | 3433 / 4033 / 4034 |
| P30 | 80 / 77 / 70 | 1200 / 2400 / 3000 | 3433 / 3434 / 4034 |

No live NPC with suspended/cut transition; the defeat or end of an episode interrupts part of the cycles and is not considered to be the end of the cycle. HP when creating a knockdown, **67/67 native and 80/80 P30** is unchanged, stunned 0. The final melee strikes are compared to posture hit **64/64 in each series**; deaths during 11 native knockdown and 10 P30.  P30: One HP0 hits damage magazine before death flag update (**63/64**); the same thing happens in OFF. Recalculation of lesions by HP0 and the outcome of the episode retains **3/80** (controversial case via 7934 ms after the fall).

Archives with reconciliation in `/mnt/shared/gothic-ai/e2e/claude-melee-3-posture/runs/`: `duels-stage3-resume-off` **700 670 307 byte**, `duels-stage3-slow-parts-on` **469 831 219 byte**, `duels-stage3-final-p30-on` **439 718 726 byte/ 526 files**. Local Data – `.bench/melee3/` with the same names, `native-result.json` / `p30-result.json` and journals. P30-only: `bash .bench/melee3/run-p30-only.sh`, existing `body_sim_bench.run_policy` through gq **01eb12b20e03, exit 0**; training not started.

## Mac: review-model

Binary SHA256 **ff8371cd8cad8fa0567d6fa4b537292a41aac60475d41a63bb27e5804a22d009**. Six native near the hero 30 s hits ON; `python3 scripts/melee_physics_bench.py "$PWD/.bench/melee3/mac-six-brawl-accepted-final" --posture-pair`, exit 0.

| Metric | OFF | ON |
|---|---:|---:|
| FPS | 45,715 | 44,098 |
| p95 frame physics, ms | 0,526 | 1,229 |
| p95 fixed-step, ms | 0,312 | 1,014 |

Loss of FPS **3,539%**, budgets ≤5% and ≤2 ms passed. In both 6/6 modes live, duplicate/error test bench 0. ON: **6  6 starts / 5 finishes, forced 0/6**;  1418/1994,5/2045 ms expectation, 3406/4003/4037 ms. The last transition is cut off by the end of the measurement. HP unchanged 6/6, stunned 0. Previous six forced returns for the total cutoff 4 with no. Artifacts `.bench/melee3/mac-six-brawl-accepted-final/`.

## Three entries for Claude

All on the **ff8371…d009** acceptance version, on the wall of `NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02`: H264, 800×600, 30 FPS, three exit 0, test bench errors 0. **4 drop/ 4 start/ 4 finish, forced 0, returned=false**, HP unchanged 4/4, stunned 0. Time codes are tied to accurate recorded frames via `body_combat.t_game` (accuracy one frame); body image was not assessed or tuned.

| Video | Fall → beginning of rise → management | Forced-start |
|---|---|---|
| [Hero, two-handed](~/.local/share/gothic-ai/saves/melee/2026-10-28-stage3/logic-ready-ff8371-2h/posture-hero-2h.mp4), 31,4 s | 00:01.100 → 00:03.833 → 00:07.867; 00:13.433 → 00:15.600 → 00:19.633 | no, both of them |
| [Hero, one-handed](~/.local/share/gothic-ai/saves/melee/2026-10-28-stage3/logic-ready-ff8371-1h/posture-hero-1h.mp4), 31,4 s | 00:17.033 → 00:19.033 → 00:23.067 | no |
| [Two NPCone-handed](~/.local/share/gothic-ai/saves/melee/2026-10-28-stage3/logic-ready-ff8371-npc/posture-npc-1h.mp4), 21,6 s | 00:13.833 → 00:16.567 → 00:20.600 | no |

Videos were run sequentially over `scripts/bench.sh melee-posture-2h <out>` (similar to `1h`, `npc`) `BENCH_HOST=local NO_BUILD=1 WORLD=NEWWORLD.ZEN MELEE_BLADE_SHADOW=1 MELEE_PHYSICS_HITS=1 MELEE_POSTURE=1 GOTHIC_AI=0 JIVAT_BODY_TRACE=1`; before — `until ! pgrep -x Gothic2Notr >/dev/null; do sleep 5; done`.

## Other checks

-  `e80226368`: Mac `scripts/build-engine.sh` **exit 0**, Linux game/runner, `check-physics`, `check-ragdoll`, ragdoll-save **exit 0**; source digest **243faa1f8eeed4fb669353b195a9f3003ee3fb75c44e7279aa11667122ab9943**. Current builds after revision corrections - below. Hermetic contracts formula/clamp, accumulation/recovery, threshold, immunity, block and OFF passed. No separate Npc-fixture infrastructure was added.
- Cold save passed earlier: PAL in live knockdown, **24 part**, HP **99971→99971**, without stunning. New `dt=0` process: no /ragdoll knockdown, HP/position match; via 33 shift **0,0011 cm**. Both exit 0; `.bench/melee3/mac-cold-save-resume/{save-pal,load-pal}/`.
- On **ff8371…d009** Marvin OFF during the fall KD=true, 24 part 100 ms KD=false,  0, HP **99849→99849** parts, without stunning. `cancel/feature_disabled`, falsely `getup_duration_ms`; exit 0, stand-up 0. `.bench/melee3/posture-toggle-off-final/`.
- `m5b` **13/14**, `attached_fight` timeout60,1 c with HP760/760 and already dead wolf, there are no knockdowns: the user took it as unrelated to the task. Never again.
- `bash -n`, Python compile, `git diff --check` — exit 0. There are no gq games/tasks left; build/cache preserved merge.
- Outside of the task: standalone storygraph on pure `main f66b322da` plays **6 undefined references to VideoData**. Preparation used the existing video library in the generated link; the source of this problem has not been corrected.

## Audit corrections F1–F5

- **F1:** rapid `setInteraction(nullptr,true)` and `attachToPoint(nullptr)` are called before the body is created, as in KO. Real CHAIR: After two strokes tied; the third in 40 N·s gives 100 equilibrium and untied NPC. HP body-building **99964→99964**; the fourth regular strike takes another shot 12 HP. After mob rises, NPC does not hold, movement works. Staff transition **3433 ms**.  detach also releases the output that has already started; this branch is limited to ON. Final test bench exit from the chair: OFF kept the tether after trying fast detach, ON took it off on the third stroke; post-rise KD=falseparts 0, normal movement works.
- **F2/F5 (double):**  **8 MiB** limit and one previous modeled on a shadow magazine, without a new logger. The boundary is checked by a pre-filled file: previous **8 388 608 byte**, new **2300 byte**, all **8 expected** valid; old previous replaced.
- **F3:** correction of wounded posture when loading is fenced `meleePosture`. OFF save with HP positive in `S_WOUNDEDB`, new OFF process with **dt=0** left `S_WOUNDEDB`, HP **99952**, KD/ false stuns, parts 0. Through 100 ms, the usual tick translated into `S_RUN`; posture loading didn't rewrite.
- **F4:**  **6 c after the commencement** Unfinished Ascent Removes Blockage Through `stopAllAnim → Idle` `reason=getup_timeout`; `forced` it still only applies to the start. Checking the regular looped layer of `T_RUNTURNL`: start **17467**, return **23467 ms**, exactly **6000 ms**; HP unchanged KD=falseparts 0.  NPC then passed **209,512 cm for 1500 ms** on the team.
- Five **exit 0** game runs, test bench errors 0; the first attempt to introduce a wounded posture was rejected by animation and did not count as a test F3/F4. Only existing commands were used, no new Npc-fixture/animations/options were added. Artifacts `.bench/melee3/review-{seat,getup-loop,wounded-off-load,seat-exit,seat-exit-gated}-runtime/`. The final F1 — `review-seat-exit-gated-runtime`, Mac SHA, and is listed below.
- Finals Mac `scripts/build-engine.sh`, `check-physics`, `check-ragdoll`/save **exit 0**, SHA **e8cabf6cc656014675ed79449ada524043e73ca571774bbef84901cbbb5aaffb**. After editing `Npc` Ryzen gq **36bddc26ec35** also passed the game and these contracts are for the first time **48 with**; source digest **24bf86be3078699a97562bf6b1c49cd7e67cfd627fb21049bf112bf7ddb58e85**,  `.bench/melee3/review-f1-f5-build/`, NAS archive **5 files / 25097 byte**.  quick-detach 's latest edit checked on Mac: Linux re-order cancelled in queue before launch. Full Matrix, Video and m5b never re-started.
