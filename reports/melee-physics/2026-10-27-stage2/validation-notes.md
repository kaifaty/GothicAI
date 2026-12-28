# Physical combat, stage 2 - magnet 2, result

 `b26362a9d` code: Protective waste runs until the end of the current swing, including without preview and after contact/term of scheduled assistance. **The second check of the same fuse passed: OFF 0 intersections, ON 0.** There are no new changes in mechanics after it. P30 ON remedied, two new clips recorded. P3 with the temporary log folder fixed in `9dea02950` and re-checked.

## OFF/ON outcome

Native — fresh **64 OFF + 64 ON at 60 s**, `100000…100063` seats, former alternating sides, 300 HP and gear. P30 ON - fresh **64  30 with**;  P30 OFF is clearly historical, with `4b573db92` adopted, and has not been repeated in this round. P30  16 fights with 250/300/350/400 cm, native fights with 400 cm. Average time includes timeouts. "Net miss" excludes accepted hits, blocks and biases; OFF uses a valid legacy, ON is a physical solution, not a shadow OFF result.

| Management/role | Mode | Wins/Losses/Timeouts | Medium, with | Zamaha | Pure misses | HP / swing |
|---|---|---:|---:|---:|---:|---:|
| native, BDT | OFF | 39 / 25 / 0 | 16,471 | 444 | 84 / 444 = 18,92% | 31,315 |
| native, BDT | ON | 31 / 33 / 0 | 18,492 | 536 | 194 / 536 = 36,19% | 22,119 |
| native, PAL | OFF | 25 / 39 / 0 | 16,471 | 346 | 93 / 346 = 26,88% | 28,231 |
| native, PAL | ON | 33 / 31 / 0 | 18,492 | 581 | 239 / 581 = 41,14% | 20,222 |
| P30, BDT | OFF, `4b573db92` | 64 / 0 / 0 | 9,753 | 504 | 9 / 504 = 1,79% | 38,095 |
| P30, BDT | ON | 60 / 0 / 4 | 14,399 | 735 | 240 / 735 = 32,65% | 25,657 |
| P30, PAL | ON | 0 / 60 / 4 | 14,399 | 239 | 102 / 239 = 42,68% | 15,372 |

All right **6 fresh-line** coincided with the actual route HP and the number of damaging contacts. Native OFF in all **64/64** episodes coincided with the first seed, side, steps, game time, outcomes, fighters and damage checks. Damageless duels — **0 OFF / 0 ON**. The total frequency of the windows of both **0,749406 → 0,943839/with** fighters, i.e **125,94% OFF**; frequency BDT **0,421185 → 0,452907/with**. P30 fallback — **0**, checkpoint `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`; models, signs and training have not changed.

## Magnet: Distributions and Limitations

Feeding is the sum of positive or negative CV commands per swing, not their mutually extinguished sum. It is not an exact separate movement of the body after joint root and help solution. In the table, only non-zero directions; injuries with gross forward/backward or dover.

| Management/Role of ON | Let's go: n; median / p95 / max, cm | Back up: n; median / p95 / max, cm | Getting hit with/without help |
|---|---|---|---|
| native, BDT | 270; 26,395 / 59,797 / 72,000 | 13; 9,892 / 34,264 / 35,660 | 337/429 = 78,55% / 3/107 = 2,80% |
| native, PAL | 277; 24,000 / 57,469 / 72,000 | 9; 2,567 / 20,161 / 28,058 | 338/439 = 76,99% / 0/142 = 0% |
| P30, BDT | 409; 27,883 / 65,659 / 72,000 | 37; 13,215 / 40,000 / 40,000 | 458/551 = 83,12% / 30/184 = 16,30% |
| P30, PAL | 131; 33,493 / 65,188 / 80,400 | 6; 11,972 / 30,450 / 33,333 | 100/173 = 57,80% / 2/66 = 3,03% |

These are descriptive groups with different initial conditions, not causal assessment of assistance. Raw query ≥120 cm: native **0/1117**, P30 BDT **20/735 = 2,72%**, PAL **0/239**;  120 cm - **0** in all groups, limits the time to contact.  P30 BDT **9** swings exhausted 40 cm of departure. Peak command speed - **600,000061 sm** (rounding float about 6 m/s). Ranges of the final dock native BDT **−4,454…+4,380°**, PAL **−4,719…+5,706°**; P30 BDT **−4,744…+4,824°**, PAL **−4,585…+3,761°**. Peak angular velocity native **109,091°/with**, P30 **122,966°/with**, below 180°/s.

Native: fuse checked on **29 373** frames; **26 654** of these, without planned assistance, **128** such personnel had only protective withdrawal. Total **1522** positive, **159** negative and **27 692** zero teams. Speed disturbances, 40/120 cm, do-over, scheduled care deadline/contact, re- preview, late positive command ban and reduced gap by withdrawal — **0**. Consolidated P30 Limitations also gave **0** breaches.

## What is not achieved and the limits of the result

- Native ON still misses more often and shoots less HP per swing than OFF: BDT **36,19% / 22,119 HP** vs **18,92% / 31,315 HP**. Previous estimated miss/timeout thresholds have been removed Claude; damage multiplier failed to fit. P30 ON has **4 timeout**, historic OFF — 0; fresh OFF P30 not requested.
- 18 cm - reserve of the safety command, not a rigid distance of bodies on the whole frame: the regular movement of the root and the target continues. Minimum native ON clearance after animation is **7,243 cm**, no intersections. The numbers refer to the 64 -sedes, not to any possible oncoming motions.
- Mac FPS- **it is not repeated at the user's direction**: New conventional computing remains inside the magnet. Former **−4,408% FPS / p95 0,456 ms** pertain `4b573db92`; they don't have a goalless test bench preview. Previous `m5b` ON **13/14**, `free_fight: no npc_idle` per 60,3 s; it didn’t happen again and the script didn’t change.
- The new slowmo has no servings ≥60 cm, maximum **37,782 cm**. This is a pitch in a regular clip: **70,291 cm**. The appearance of the movement evaluates Claude; it's just track data and shooting settings.

## Torses crossings and closed cases

| Mode | All runner's footage/steps | Footage with both live | Crossings | Percentage of live personnel | Minimum clearance, see |
|---|---:|---:|---:|---:|---:|
| OFF | 31 625 / 31 625 | 31 561 | 0 | 0% | 51,123 |
| ON | 35 504 / 35 504 | 35 504 | 0 | 0% | 7,243 |

**The strict criterion ON ≤1,10×OFF is met without a tolerance "of near zero".** All runner steps covered; missed/unilateral recordings and preparation errors — **0**. Metrica takes the first recording of a disordered couple on a game tick after the animation streams are completed, until the first fighter's contacts are resolved; its signs of life/gap are not replaced by the minimum or maximum of subsequent records. The body is the `HitZones::Body` capsule in XZ, the distance between the axes minus both radii; head/limbs excluded. Maximum radii BDT/PAL — **21,80 / 23,98 cm**.  18 cm stock added over them; starting-point pelvis/spine have 14–15 size 160 cm with further scale and fitting to the mesh.

The first `7ef38b66d`, `gq ed57e708affe`, was a **failed: OFF 0 /ON 72** frame, maximum depth **16,902 cm**. All the intersections were in the following `S_1HATTACK` without previewAfter the previous submission has been completed; NPC moved the regular MAN root. The user allowed the negative fuse to the end of the swing and marked the current check as the second of the same mechanism.

| Previously problematic seed | Results of the verification 2 | Swing without preview | Protective retreat | Scheduled forward feed |
|---|---|---|---|---|
| `100034` | 0/1146 staff; min 7,243 cm | BDT #10 / #17 | 35,660 cm/ 11,576 cm | 0 / 0 cm |
| `100059` | 0/646 staff; min 9,591 cm | PAL #4 | 28,058 cm | 0 cm |

## Rules of planning and protection

Native FightAlgo, selecting the impact, closeup and approach keep the old rules in both modes. At the beginning of a human attack, one preview of the actual MAN root and AnimBlend fixes the target at ±60°, line, offset, turnaround and contact moment. Armed contact is planned on **0,5–0,85 blade**, with the expected gap of the torso ≥18 cm; contact blade remains complete. This is the expected point for the frozen target, no guarantee of blade fraction in real movement: actual touches may be closer to the tip/handle or elsewhere in the body.

Scheduled filing `min(120 см вперёд / 40 см назад, 6 м/с × время до контакта)` and dowry ≤30°/180F/s complete at first contact or the predicted moment. The animation and window are not delayed. Each frame positive command is limited to `max(0, torso_gap − 18 см)` and no longer resumes after activation forward. **Only a defensive negative command can continue until the end of the current swing, even without preview and after the deadline/contact**, past-frozen; total gross output ≤40 cm, speed ≤6 m/s, gap does not decrease. It's a no-crossing, no-goal recalculation. All movement passes a single CharacterVirtual together with the state root, collisions and supports. On the OFF, it's not.

`melee_magnet_step`  `planned_ms` and `yaw_step_deg`: with a zero planned part, positive command and dover are prohibited. `last_assist_time_ms` in summary saves time of last **planned** help; late protective discharge is checked on the frame-by-frame track.

## New clips magnet2

Catalogue: `~/.local/share/gothic-ai/saves/melee/2026-10-27-stage2/magnet2/`. Two fresh BDT/PAL pairs on the net reference field `NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02`, seed `100000`, recording with 1000 HP of both for continuous shooting (metric duels above — 300 HP). In front of the `clear 3000` pair, the camera on the side `cam follow 650 180 90`, `cam look 90`, `toggle melee_blade_draw`, `ui on`.  Codex footage did not view; settings and events confirmed by the journal.

| File | Video/sound | Swings and outcomes | Intersections/staff; min gap |
|---|---|---|---|
| `magnet-native-duel.mp4` | 30,000 s, 900 of personnel, 1600×1200, H264 30 FPS; AAC 48 kHz stereo | 23: 11 hit 11 slip-up 1 block | 0/900; 10,471 cm |
| `magnet-slowmo.mp4` | 60,000 s, 1800 of personnel, 1600×1200, H264 30 FPS; `slowmo 2`, no audio stream | 24: 12 hit 12 slip-up | 0/1800; 16,722 cm |

Time code on the left is **stroke-off**, on the right is contact; all BDT lines, binding error to the record **0 ms**:

| clip | Start/Contact | Zama | Exodus and delivery |
|---|---|---|---|
| native | **00:06.133 / 00:06.267** | #5 `S_1HATTACK` |  77 HP, **+70,291 cm**, peak 585,757 cm/s |
| native | 00:08.467 / — | #7 `T_1HATTACKL` | miss, +24 cm |
| native | 00:09.233 / — | #8 `S_1HATTACK` | miss without preview, protective waste −4,843 cm |
| native | 00:12.333 / — | #11 `S_1HATTACK` | miss without preview, protective waste −23,059 cm |
| slowmo | 00:04.367 / — | #3 `T_1HATTACKL` | miss, +24 cm |
| slowmo | 00:12.467 / — | #7 `S_1HATTACK` | miss without preview, protective waste −12,112 cm |
| slowmo | **00:26.467 / 00:26.700** | #13 `S_1HATTACK` |  6 HP, **+37,782 cm**, maximum clip |

Normal WAV contains **2 877 907** non-zero counts, peak **17195**; slowmo WAV completely zero, there is no sound in the finished MP4. Nearby - `magnet2-numeric-summary.json/.txt`, `events.jsonl`, `run/melee-blade-shadow.jsonl`, `.bench` and `source-binary-sha256.txt`. No post-record play.

## Checks and artifacts

- Linux `gq 1db672c0fe8a`, exit **0**: `Gothic2Notr`, `gothic-body-runner`, `gothic-body-watch-test`, `check-physics`, `check-ragdoll`, ragdoll save contracts — **PASS**. Seven contracts of torso geometry from the first part are saved.
- `gq 92aecad9febf`, exit **0**: body-watch **26 cases / 318 inspections**,  `melee-blade-shadow*.jsonl` magazines in cwd **0**; all fixture runs in its time folder and restores cwd when successful or mistaken.
- Native `gq 1bb747de788b`, exit **0**: **128/128** episodes, second check; full coverage and invariants PASS.
- P30 `gq 6803b37d2668`, exit **0**: **64/64**  fallback **0**, checkpoint SHA unchanged.
- Mac build exit **0**, both recordings and numerical verification of video / sound exit **0**, **2/2** clip. FPS-the pair did not repeat themselves under the terms of this round.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/magnet2-2026-10-28/attempt2/` (on Mac `/Volumes/shared/gothic-ai/melee-2-stage2/magnet2-2026-10-28/attempt2/`). In `duels/` — `bench.json`, `magnet-stats.json`, `magnet-guard-stats.json`, `torso-overlap-stats.json`, `closed-failure-seeds.json`, `final-summary.json`, raw Events/Observations and Journal. First check is kept in the neighbouring `attempt1/`.

SHA-256: `npc.cpp` **6c9c0f611f681ebc0c2ca3f959e206ab4832c02fb8e17c34beba55998bcb05e7**; Linux runner **e0e5cdfd237fe81fbe0767cccca0d997dfa2f849b8abe02dc373fe8ae29056c6**; Mac game **f2de521648954727ae6bb6cc8204cd4c03abeb74c5c8b76e194fb19f05b81955**. Native MP4 **f91d84687d126bc2f79d1e2f5980a28c100bb920b9bb140dbef450bee3a61987**, slowmo MP4 **1478ff79a58f50bbb03b33564eb7280ad4f0523c7b8f2eed47df43b04ea9edef**.

## Previous checks

Below are the results of the original magnet and past rounds of reviews; they are not the current result of a magnet inspection2.

## Accepted contact magnet to safety (4b573db92)

** `4b573db92` Mechanics adopted by Claude without further changes.** Estimated thresholds ≤8 timeouts and ≤30% misses removed by his decision. The final measurements below relate to the accepted `4b573db92` source with the unchanged runner and checkpoint P30. After these, the minimum corrections to the two rounds of reviews described below are made; parameters and scheduling of the magnet did not change, the full dueling /FPS runs were not repeated.

## OFF/ON outcome

 **64 unique `100000…100063`** on mode, former alternating sides and characteristics. Average time includes all 64 combat, including timeouts. In the table, the outcome and shock statistics of the main fighter `BDT_1003_BANDIT_M`; counter-fighter — `PAL_255_RITTER`. Native starts with 400 cm, P30 - 16 battles with 250/300/350/400 cm, so OFF/ON is compared within one control. In OFF, miss/damage is taken on the current legacy-path, in ON - on a physical solution. The `miss` result includes a standard bias: it is not always the absence of geometric touch.

| Management | Hitting | Limit, with | Wins/Losses/Timeouts | Medium, with | Windows | Mistakes | HP / swing |
|---|---|---:|---:|---:|---:|---:|---:|
| native | OFF | 60 | 39 / 25 / 0 | 16,471 | 444 | 84 / 444 = 18,92% | 31,315 |
| native | ON | 60 | 33 / 31 / 0 | 22,321 | 645 | 229 / 645 = 35,50% | 19,798 |
| P30 | OFF | 30 | 64 / 0 / 0 | 9,753 | 504 | 9 / 504 = 1,79% | 38,095 |
| P30 | ON | 30 | 58 / 1 / 5 | 16,761 | 839 | 336 / 839 = 40,05% | 21,987 |

**Total 256 duels, `gq f40c09df018b`, exit 0.** P30 fallback — **0 / 0** in OFF/ON. All 14 of previous native ON timeouts in 30 with completed at new limit; maximum ON - **44,4 with**, OFF — **31,067 with**. For **50/50**, the previous native ON-fights matched all eight quality fields, including time, outcome and damage: limit changed, mechanics unchanged.


For the enemy (native in both types of control):

| Set | Windows | Mistakes | HP / swing |
|---|---:|---:|---:|
| native OFF | 346 | 93 / 346 = 26.88% | 28,231 |
| native ON | 710 | 249 / 710 = 35.07% | 18,885 |
| P30 OFF | 32 | 22 / 32 = 68.75% | 13,875 |
| P30 ON | 326 | 128 / 326 = 39.26% | 14,939 |

 native window frequency in new comparison of 60 s: main **0,421185 → 0,451512/with (+7,20%)**, opponent **0,328221 → 0,497013/with (+51,43%)**. It's the frequency of the game time, not the comparison of raw swing numbers.

## ON magnet statistics

"Submitted" – the iconic `offered_cm` team in one CharacterVirtual solve with a staff root; this is not the exact separation of the accepted motion of the magnet from the movement of the root after the collision. In the back lines, the negative command module is indicated. Quantiles - among non-zero teams of the corresponding direction. Help means non-zero **or** doll.

| Management/role | Windows | Let's go: n; median / p95 / max, cm | Back up: n; median / p95 / max, cm | Door min…max, ° | Request/submitted 120 cm | Hitting by means of | No help |
|---|---:|---|---|---|---|---|---|
| native, basic | 645 | 353; 36,00 / 120,00 / 120,00 | 21; 14,90 / 40,00 / 40,00 | -5,15…4,95 | 29/645 (4,50%) / 20/645 (3,10%) | 382/607 (62,93%) | 22/38 (57,89%) |
| native, counter-fighter | 710 | 336; 36,00 / 120,00 / 120,00 | 29; 15,58 / 40,00 / 40,00 | -7,45…6,59 | 18/710 (2,54%) / 18/710 (2,54%) | 420/637 (65,93%) | 27/73 (36,99%) |
| P30, basic | 839 | 479; 26,61 / 79,70 / 120,00 | 8; 18,41 / 33,42 / 35,24 | -4,97…4,51 | 5/839 (0,60%) / 4/839 (0,48%) | 449/685 (65,55%) | 36/154 (23,38%) |
| P30, counter-fighter | 326 | 176; 25,55 / 91,30 / 120,00 | 16; 25,43 / 37,63 / 40,00 | -7,23…6,89 | 3/326 (0,92%) / 1/326 (0,31%) | 141/291 (48,45%) | 17/35 (48,57%) |

Native in both roles: raw ≥120 cm - **186/1355 (13,73%)**, request exactly 120 — **47/1355 (3,47%)**, submitted 120 — **38/1355 (2,80%)**. Getting hits with **802/1244 (64,47%)**, without it — **49/111 (44,14%)**. Groups differ in initial posture and distance: these are descriptive statistics, not causal assessment of the effect of a magnet.

Team Peak in all ON sets – **600,000061 sm** (rounding float). Maximum angular speed native **122,545 / 109,879°/with**, P30 **109,091 / 109,091°/with** in roles, below 180° / s.  **2520 ON-windows** in all eight checks of feed/overtake limits, preview reruns and stop times — **0 breach**. Native: all **790/790 OFF** and **1355/1355 ON** windows are matched to the received layers; in all eight lines of statistics, the log and the track coincide in damage and contacts.

## What is not achieved and the limits of the result

- **`m5b`: 13/14**, `free_fight` didn't get a `npc_idle` for **60,3 with**. There was one run on, the script didn't change; the absence of a human beat log does not prove a causal link to a magnet. Details below.
- Previous assessment thresholds native with **30 with** not achieved: on the same `4b573db92` was **24/26/14**, miss **36,07% / 35,02%**. These grades are withdrawn Claude; with a new fair comparison **60 c There are no timeouts in both modes**.
- Native ON still misses more often and applies less HP per swing: **35,50% against 18,92%**, **19,798 against 31,315**. P30 without retraining: wins **64 → 58**, appeared **1 defeat and 5 timeouts**, misses **1,79% → 40,05%**, HP / swing **38,095 → 21,987**. These numbers were not corrected by damage settings, models or scenarios.
- Fixed Mac pair does not assign `currentTarget`: in every **0 eligible / 60 window**, preview magnet is not executed. Her FPS budget is the same composition of fighters; the cost of preview live attacks and the movement of the magnet are separately visible in clip logs, without causal comparison of FPS on them.
- Appearance of feed, slide and jerks scores Claude on video; Codex no-film-over.

## Mac: fixed pair

One `scripts/melee_physics_bench.py --hits-pair`, **exit 0** run, no replays and no optimizations. Ten fighters: **4  3 Standing / 3 Attacking**; `steady_mix=true`, launch **57 / 57**.

| Metric | OFF | ON |
|---|---:|---:|
| FPS | 47,122238 | 45,045042 |
| The real window, with | 30,0071 | 30,0366 |
| Playing window, with | 30,003 | 29,807 |
| p95 frame physics, ms | 0,380709 | 0,455834 |
| p95 fixed-step, ms | 0,283458 | 0,320375 |

**Loss of loss FPS 4,408103% ≤5%; p95 ≤2 ms — PASS.** In both modes, one Mac binary SHA `d4cfb0eb0f07513b8b52b0978c98a482c379c9e432e9fdfa37782035c4103a0c`. Background load is high: load average to the **171,58 / 175,33 / 245,50** pair, after **264,69 / 232,79 / 254,29**; other people's processes were not affected. Source cadences, counters and load pictures are saved: `.bench/melee2/accepted-magnet-mac-final/`, `accepted-magnet-mac-host-before.txt`, `…-after.txt`.

## Three clips for Claude

folder: `~/.local/share/gothic-ai/saves/melee/2026-10-27-stage2/magnet/`. One launch of the **exit 0** booth, the same Mac binary `d4cfb0eb…`, `toggle melee_blade_draw`, `ui on`;  **1 / 1 / 2** speed, for slowmo camera sideways (`cam follow 500 180 90`, `cam look 90`). No footage was viewed and the appearance of the submission was not evaluated. Script, `events.jsonl`, `metrics.csv`, `bench.log`, `run/melee-blade-shadow.jsonl` and full `magnet-numeric-summary.json` are saved side by side.

| clip | Duration/staffing | Format | Sound | Human swings: hit / miss / wall |
|---|---|---|---|---:|
| `magnet-native-duel.mp4` | 30,0 s / 900 | 1600×1200, 30 FPS | 48 kHz stereo AAC; WAV peak 22836 | 16 / 10 / 0 |
| `magnet-live-wolves-bandit.mp4` | 21,8 s / 654 | 1600×1200, 30 FPS | 48 kHz stereo AAC; WAV peak 22567 | 13 / 7 / 2 |
| `magnet-slowmo.mp4` | 43,6 s / 1308 | 1600×1200, 30 FPS | No sound by the user's decision; WAV peak 0 | 15 / 5 / 1 |

V native- Two people fighting in a regular fight FightAlgo, HP both **1000** only for continuous recording of the 30 s; in the evaluation duels above the previous **300 HP**. In live and slowmo, the hero is immortal, next to **two-wolf and a bandit** on the same wall. These two productions repeat seed, the arrangement (the difference in initial positions ≤0,01 cm) and the sequence of commands, but are not frame-by-frame replay: the slow-motion gave 21 a human swing instead of a human swing 22. Conventional MP4 received recorded WAV game via stream-copy video and AAC, without changing the video frames. Slowmo left soundless.

### Time codes for the start of the swing

Received from the nearest `frame/fps` body event plus offset game time slowmo; error of binding event **0 ms**, viewing accuracy - one frame, contact occurs later inside the swing. Filing – **A team/conservative assessment of the contribution received**, not complete root movement. All commands ≥60 cm are included below; added hits and touches to the wall.

| Clip/time | Attack/swing | Filing/evaluation, see para | Outcome |
|---|---|---:|---|
| `magnet-native-duel` **00:01.10** | `BDT_1003_BANDIT_M` #2 | 84,00 / 81,25 | miss |
| `magnet-native-duel` **00:01.87** | `BDT_1003_BANDIT_M` #3 | 0,00 / 0,00 | hit; hit PAL_255_RITTER 35 HP |
| `magnet-native-duel` **00:03.03** | `BDT_1003_BANDIT_M` #4 | 18,33 / 18,33 | hit; hit PAL_255_RITTER 82 HP |
| `magnet-native-duel` **00:12.10** | `PAL_255_RITTER` #2 | 60,00 / 59,31 | miss |
| `magnet-native-duel` **00:20.73** | `PAL_255_RITTER` #9 | 120,00 / 114,59 | miss |
| `magnet-native-duel` **00:27.17** | `PAL_255_RITTER` #14 | 101,31 / 94,15 | miss |
| `magnet-live-wolves-bandit` **00:01.43** | `PC_HERO` #2 | 60,00 / 0,00 | miss |
| `magnet-live-wolves-bandit` **00:04.23** | `PC_HERO` #3 | 80,40 / 79,95 | hit; hit BDT_1013_BANDIT_L 68 HP |
| `magnet-live-wolves-bandit` **00:07.03** | `PC_HERO` #5 | 72,00 / 70,47 | miss |
| `magnet-live-wolves-bandit` **00:11.23** | `PC_HERO` #8 | 5,40 / 5,13 | wall |
| `magnet-live-wolves-bandit` **00:14.03** | `PC_HERO` #9 | 84,00 / 83,63 | miss; evaded BDT_1013_BANDIT_L 0 HP — slant-slant, not geometrical miss |
| `magnet-slowmo` **00:02.83** | `PC_HERO` #11 | 72,00 / 18,52 | miss |
| `magnet-slowmo` **00:05.63** | `PC_HERO` #12 | 49,02 / 48,72 | hit; hit BDT_1013_BANDIT_L 10 HP |
| `magnet-slowmo` **00:14.03** | `PC_HERO` #15 | 72,00 / 70,86 | miss |
| `magnet-slowmo` **00:22.43** | `PC_HERO` #18 | 0,00 / 0,00 | wall; hit BDT_1013_BANDIT_L 6 HP, hit WOLF 8 HP |
| `magnet-slowmo` **00:25.23** | `PC_HERO` #19 | 72,00 / 39,61 | miss |

At `wall`, the received **up to** wall bodies are possible: in slowmo **00:22.43**, hero #18thug **6 HP** wolf **8 HP**then stop by the wall. Live **00:14.03**, hero #9The blade physically touched the target, but the old slope gave `evaded`/0 HP bottom-up `miss`. A blow to an immortal hero can also give a chance `hit`/0 HP. These cases are not mixed with geometrical blunder.

Separate cost of actual preview on Mac (not FPS comparison; single-time):

| clip | Requests | median / p95 / max, ms |
|---|---:|---:|
| `magnet-native-duel` | 26 | 0,214062 / 0,275500 / 0,282875 |
| `magnet-live-wolves-bandit` | 22 | 0,264937 / 0,312041 / 0,364709 |
| `magnet-slowmo` | 21 | 0,265958 / 0,342125 / 0,346042 |

## m5b ON - one run

`MELEE_PHYSICS_HITS=1 MELEE_BLADE_SHADOW=1 SCENARIO=m5b LLM=fake TTS=fake ASR=fake scripts/ryzen.sh e2e`, via `gq` queue, explicit own base/cache/store, autocleaning disabled. **One launch, 13/14 PASS, launcher exit 1.** Preparation engine/storygraph — `ninja: no work to do`; the actual cached copy has the same SHA `8dc890…`.

 **`free_fight`**: `no npc_idle` over **60,3 with** failed after wolf check in **14 m**. First `$DIEMONSTER` — game **4886 ms**, `$MONSTERKILLED` — **65210 ms**. **`attached_fight` PASS  4,9 with**, target down, Xardas **760/760 HP**; others 12 checks have also been made. There are no `melee-blade-shadow.jsonl` human strokes in the run: there is no direct evidence of failure due to a new hit, no causal relationship is established. Previous OFF 14/14 control is removed on another binary and is not issued as a new control `4b573db92`.

Game PID **1297082**, checks **01:00:19–01:01:43**; after the checks, the staff cleanup completed the game **SIGTERM 15 / status143**. **SIGKILL, infra76, there was no replay or scripting.** Engine hashes, `npc.cpp` and P30 match before/after. Logs: `/mnt/shared/gothic-ai/melee-2-stage2/final-accepted-m5b/` (`server.log`, `e2e.log`, `launcher-local.log`), local copy `.bench/melee2/final-accepted-m5b/`.

## Reproduction of the final

Linux game SHA `8dc89013298f229669e54dcd9540967b131b212754f20daf28bdef81e356f600`; runner `ff3832c01c07dba0feece735a8a08d69ce74fd5828076f8c3b2785c63a4f97cc`; `npc.cpp` `65ffcbcf7b2214efcf4cc00f821826698937a8b327db5fad26101a9fa763e080`. P30 checkpoint unchanged: `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`. Assemblies and `check-physics`, `check-ragdoll/save` on this source passed before the final measurements; the mechanics didn't change after them.

 256 duels: `/mnt/shared/gothic-ai/melee-2-stage2/final-accepted-2026-10-28/` (`bench.json`, `magnet-stats.json`, `attack-intervals.csv`, source logs). On Mac, the same directory is mounted under `/Volumes/shared/gothic-ai/`. Protocol, server, monster attacks, P30/signs/training, animations and renderings did not change. Cleaning up `scripts/ryzen.sh clean` - after the merger PR; not yet implemented.

## Code revision corrections F1–F7

- **F1:**  `ally_skipped` filter applies only to accidentally hit allies. `currentTarget` receives the usual physical contact processing even with NEUTRAL/ANGRY, general guild or squad. Use of existing `GameScript::isFriendlyFire`; A separate case of two NPC orders is preserved because this method does not cover it.
- **F2 / F6:** duplication. existing `physics_contract.cpp` eight checks have been added to the NPC pure rule: random guild/detachment/relationship allies are skipped, enemy and hero allies are processed, current targets are not missed. It's a pre-damage solution contract, not a new live test bench NPC.
- **F3:** an unsupported attack without a humanoid skeleton or an optimal MAN window no longer completes the preparation silently: a clear error, as for already verifiable incorrect hand/frames/FPS. Distance spare damage not added.
- **F4:** the minimum option allowed in the find is selected: both consecutive passes use indexes and addresses of NPC, not iterators / vector references. After deleting the current NPC, the shifted entry is not skipped; if the remaining NPC has changed the index, the bypass continues. Use of contacts at the end of the old window is saved; A separate line of deferred windows was not introduced.
- **F5:** `physicsHits`, saved at the beginning of the window, determines `commitDamage`, physical contacts, recoil, feed and suppression of the regular dover. In a normal `melee_blade_shadow=1`, the flag switching is effective from the next window. **Out of scope Minimum Editing:** if both OFF flags are launched, the activation of physics after the legacy Uron creates a later physical window; disabling both flags in the middle of an ON attack removes the target's body. The complete solution requires additional account of the attack and the lifetime of the bodies; these combinations switch between attacks. No new mechanism has been added to them.
- **F7 rejected:** the index of goals is now reset with a new window and grows only after the ally/fallen goal/world is eliminated, in the absence of a block and a deviation. No code defect; A separate index integration contract would require new access to the live NPC state or accounting mechanism just for the sake of the test. The gap in such coverage is clearly left.

Checking for fixes on Ryzen, via `gq`, one game run:

- `cmake --build ~/gothic-ai/e2e/claude-melee-2/build --target Gothic2Notr check-physics check-ragdoll --parallel 2` — PASS, exit 0;  `gq baedc53e2b6d` 's final build did indeed recompile `npc.cpp` and relink the game/contracts. `check-physics` includes eight new ally checks; `check-ragdoll` and ragdoll-save passed.
- Short novideo test bench by existing teams via `scripts/bench.sh`, `gq 41431c815bf6`, 2 stream/ 4 GB, separate screen — PASS, exit 0, **one launch, 37 from the game**.  **51 window: 30 ON/ 21 OFF**, **0** cases of legacy damage at ON or physical damage at OFF.
- Hero: **6 windows, 6 damage events**. Three on: **6 + 58 + 6 = 70 HP physics, 0 legacy**; three-off: **11 + 11 + 11 = 33 HP legacy, 0 physics**. Four hits switches with the shadow turned on are **4/4 quiver**, of which **2/4 active-space**. Switching times of **reconstructed** over recorded `melee_shadow_target`, the 30 FPS: `4134`, `8934`, `11434`, `13834` ms game time. There is no direct timestamp marker for the team; the constant shift of the clock is checked on **15284/15284** events of movement.
- Two native NPC staffed BDT-instance for 16 s: `BDT_1003_BANDIT_M → BDT_1013_BANDIT_L` — **7 windows, 5 contacts (4 hit / 1 blocked), 50 HP**; backwards — **7 windows, 5 contacts (3 hit / 2 blocked), 13 HP**. On the counter target **0 `ally_skipped`**. `legacy.target` it is confirmed in **11/14** windows; three interrupted until optimal.  runtime guild-id numbers are not written by this test bench; equal guild rule separately verified by contract. Insert/remove NPC from the damage script was not separately reproduced; ASan / `_GLIBCXX_DEBUG` never-started.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/review-findings-2026-10-28/` (on Mac `/Volumes/shared/gothic-ai/melee-2-stage2/review-findings-2026-10-28/`), final assembly log `final-build-contracts-recompiled.log`;  `bench/` - the original scenario, launcher, `review-findings-summary.json`, `events.jsonl`, `bench.log`, `metrics.csv`, `run/melee-blade-shadow.jsonl`. After the game, the hashes are unchanged: the game `31cac3853e9b4c070a48e29cb74604bf52d98d8b40edce6bc8fe4171ecfc8c73`, `npc.cpp` `98b25319a5c2b2d8fcbca5f51e9958b3a3b10a35a29a86edc76695d20f210230`. P30, signs, training, /preview parameters of the magnet, animation and rendering did not change.

## Re-review: NPC removal and re-entry from damage

- **F1 corrected:** `clearMeleeShadow` (destructor and `suspendRagdoll`) completes the window with the remaining contacts discarded. In `meleeShadowSuspended`, synchronization also does not resolve damage. Only the records that have not been processed are received `result="discarded"`; the already used hits are preserved. Discarded contacts do not cause `takeDamage`, scripts, sound or recoil. A discarded wall is not classified as a stoppage of impact.
- **F2 corrected:** contact is copied before `takeDamage`; after the synchronous script, `id` and the presence of a window are checked, then the record is taken again by the index. Completion of the swing also checks the window after the contact resolution so as not to close it a second time. If the script removed NPC from the world, synchronization does not open the next window.
-  NPC withdrawal by a regular `Wld_RemoveNpc` keeps the object in `npcRemoved`, so starting before a callback `takeDamage` can safely end with a copy of the contact. The log entry on such a callback is closed until the current damage is returned; the current HP of your contact may remain zero. A new mechanism for the postponed journal for this case is not added.

Check this round on Ryzen via `gq`, without repeats:

- `cmake --build ~/gothic-ai/e2e/claude-melee-2/build --target Gothic2Notr gothic-body-watch-test check-physics check-ragdoll --parallel 2` — **PASS, exit 0**, `gq c8622926ac60`; physics, ragdoll and ragdoll-save passed.
- Existing headless `gothic-body-watch-test --scenario scripts/bench/body-api.bench` — **PASS, exit 0**, `gq 6f0c5866fbf3`, **26 cases / 318 inspections**.  **3 case / 22 verification** added to existing file: delete until contact resolution (HP goals unchanged, `discarded`); removal from the processor of damage `resolveMeleeContacts`; deletion when moving to the next attack. Repeated resolve/finish do not create an empty line or a new remote window NPC. Real `Npc` and existing `interceptPerception` are used, without new API/class/script. The contact geometry is set in a regular physical queue above the map to check the life cycle.
- In the magazine **9 line**; the last three are new cases: one `discarded` with **0 HP** and two of the first to be removed from the callback. The log is closed until the damage is returned, so their records are HP not used as a measurement of actual damage. **ASan / GDB never-started**; these are functional regressions, not instrumental memory checks. Failed launches — **0**.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/teardown-review-2026-10-28/` (on Mac `/Volumes/shared/gothic-ai/melee-2-stage2/teardown-review-2026-10-28/`): `body-watch-result.json`, `body-watch.log`, `build-contracts.log`, and the original commands SHA, `run/melee-blade-shadow.jsonl`. SHA game — `ccfa61769d407d1dbdc78b6a3b64bb9044a796ef343c186d4ae9a31de619625d`; `npc.cpp` — `752d74a18e9e846ff9bb8b717ffdc6614bfd0944272940ff655eafc5dce35125`; test-file — `1751041d99183f466c9f8045c38fd4e2afafee981c2151de8a0c072ec0f892a4`.

## Development history and previous inspections

Below are the previous versions, stops and intermediate measurements. Their `blocked` statuses are from past decisions and are not the current status of accepted mechanics.

** blocked after two contact magnet checks.** By the user's decision, the help goes to the first contact with the body / obstacle or the predicted moment, the plan is frozen, the speed ≤6 m / s. Native solutions saved, animations and windows not moved.  64 / 30 with **26/26/12 → 24/26/14** (win/defeat/timeout). Second check: **610 / 654 window-hole**, **36,07% / 35,02%** misses, frequency **108,35% / 149,50% OFF**. The ≤30% requirement for misses is not met; after the second failure of the same mechanism, all game checks and edits are stopped. Final OFF/P30, Mac pair, `m5b` and new videos not launched. Exact numbers in the last section.

Primary acceptance – `5f9f29891` + `e85394723`: contacts before fixing the outcome of the duel, `applied` regular event for P30, final blade request in frame-by-frame physics. Subsequent analyses of AI geometry and cycles are saved below as history. Their native distance editing is removed by a new user decision: the current code retains the previous FightAlgo in both modes, and preview uses only for the magnet of the swing started. P30, its features, training, protocol, server, monster attacks, animations and renderings have not changed.

## Mechanics and numbers

`[GAME] melee_physics_hits=1` default. `=0`  Marvin `toggle melee_physics_hits` returns to range and focus, without magnet. The shadow journal is written in both modes; `decision`  `comparison` describes the physical solution, `legacy` retains the old one. With OFF, physical contacts are not removed HP.

People, including the hero, use active windows and stage blade/fist 1. Bodies are treated in order of contacts, each no more than once for a swing. Block and slope keep old windows of poses and angles; block. NPC they let the same guild pass, their detachment pass and do not hostile to them without causing damage and reaction; he applies the usual `takeDamage` path, perception, witnesses and crimes to all affected.

For each adopted goal, the former G2 formula is called once with its crit, RNG, protection and minimum 5. Before removing HP, the result is multiplied by:

```text
typical_speed = 0.7 * MAN_peak
speed        = contact_speed / max(typical_speed, 1 cm/s)
lever        = 0.5 + 0.5 * clamp(blade_fraction, 0, 1)
edge         = 0.5 + 0.5 * sin(clamp(edge_angle, 0°, 90°))
physical     = clamp(speed * lever * edge, 0.5, 1.5)
multiplier   = physical * 0.6^n
damage       = round(G2_damage * multiplier)
```

`MAN_peak` — maximum speed of the tip in the segment of this animation; typical speed is fixed by MAN, does not adjust to the results of the battle. `contact_speed` — contact-point speed cm/s. `blade_fraction` it goes from the handle (0) to the tip (1). `edge_angle` — angle of normal plane blade and surface: the sliding contact receives a lower coefficient. `n` — number of previously adopted goals; allies, the bloc and the deviation do not increase it. The second target receives an additional ×0,6, the third ×0,36. The head and body of the additional multipliers do not have. The minimum G2 is applied to the physical coefficient; no repeat RNG or repeat minimum after multiplication.

Earth and surface with `normal.y >= cos(slide_angle)` are written as `ground` and do not stop the blade. The wall, steep surface and large object give `wall`, regular `StumbleB` and `addLandHitEffect` material. Free objects, debris and movable vob less than 50 cm in the highest dimension do not stop the swing. No contact behind the wall. `world_contacts` it also preserves the land before the next wall.

In the current native, the "Come/Attack/Step away/ closeup"and the Attack option use the old code in both modes. Preview of the actual pose of the attack with `AnimBlend` and MAN root is saved for the magnet; previous preview gate, post-stop copy and substep 60 cm/ 200 ms deleted. The current diagram before the predicted contact and its acceptance are given in the last section; previous Zero-training conflict left in history. Windows, combos, `faiWaitTime`, animations and damage formula did not change.

## Assembly and contracts

- Mac: `cmake --build Jivat/build --target Gothic2Notr -j 6` — **exit 0**.
- Linux  `gq quick`: `cmake --build ~/gothic-ai/e2e/claude-melee-2/build --target Gothic2Notr gothic-body-runner check-physics check-ragdoll --parallel 12` — **exit 0**, including ragdoll-save.
- `physics_contract.cpp`: crossed bodies in order of contacts, miss the displaced body, no repetitions, the ground with `normal.y > 0.99` does not interrupt the passage through two targets, the wall hides the next target;  0,5/1,5 multiplier boundaries and second/third target weakening 0,6/0,36.
- Allies checked by game log below: **21 pass, 0 HP damage** from these contacts; the reaction path is not called upon when passed.

Log Linux: `/mnt/shared/gothic-ai/melee-2-stage2/linux-build-contracts.log`. Full pytest and e2e regression not triggered according to brief.

## Map by the wall and video for Claude

Main entry: `~/.local/share/gothic-ai/saves/melee/2026-10-27-stage2/controlled/map/`. Next to `controlled/melee-blade-shadow.bench`, the exact script is saved. **13 MP4**,  WAV, `events.jsonl`, `metrics.csv`, `bench.log`, and `run/melee-blade-shadow.jsonl`.  `toggle melee_blade_draw`, `ui on`, sound included; speed play-off (`slowmo 1`).  Codex 's footage did not rate; viewing Claude.

Place is `NW_CITY_MERCHANT_PATH_09`, then `corner right go 5`; real wall and land map `NEWWORLD.ZEN`. Hero, two `WOLF`, `BDT_1013_BANDIT_L`; in the series of allies, two more `BDT_1003_BANDIT_M`. Attacks – Normal keys and native AI, without forced damage. Hero in god mode, three original targets have 100000 HP for repeatable swipes.

The journal contains **57  55 ON and 2 OFF**. Hero on the ON **28 swing: 14 hit, 11 miss, 3 wall**;  24 contact targets. U NPC **27 swing: 13 hit, 2 miss, 2 wall, 10 ally_skipped**;  18 contact targets. All on — **42 contact**, **21 zero-loss ally**, **4 touch**. In both settings, there is no re-acceptance of one body in one swing; contact coefficients correspond to the boundaries taking into account `0.6^n`.

In the table, the outcome is the final `decision.outcome`: hitting the next wall refers to the `wall`. In addition to the last line, the swings of the hero are considered; last — NPC. A step can be combined with a miss.

| clip | Zamaha | Got it | Failure | The wall | Ally passes, contacts | Step, swing |
|---|---:|---:|---:|---:|---:|---:|
| `blade-1h-wolf` | 4 | 3 | 1 | 0 | 0 | 0 |
| `blade-1h-bandit-wall` | 3 | 2 | 0 | 1 | 0 | 0 |
| `stage2-wall` | 3 | 0 | 1 | 2 | 0 | 0 |
| `stage2-legacy-off` (shadow-outcome) | 2 | 2 | 0 | 0 | 0 | 0 |
| `stage2-reach-170` | 2 | 2 | 0 | 0 | 0 | 0 |
| `stage2-reach-200` | 2 | 2 | 0 | 0 | 0 | 0 |
| `stage2-reach-230` | 2 | 1 | 1 | 0 | 0 | 2 |
| `stage2-reach-260` | 2 | 1 | 1 | 0 | 0 | 2 |
| `stage2-reach-300` | 2 | 0 | 2 | 0 | 0 | 0 |
| `stage2-reach-340` | 2 | 0 | 2 | 0 | 0 | 0 |
| `stage2-reach-380` | 2 | 0 | 2 | 0 | 0 | 0 |
| `stage2-live-wolves-bandit` (hero) | 4 | 3 | 1 | 0 | 0 | 2 |
| `stage2-allies` (NPC) | 20 | 8 | 2 | 0 | 18 | 3 |

 `stage2-allies`: The remaining 10 outcomes — `ally_skipped`. Three more Allied passes recorded before this clip begins; two NPC swings started between clips. In the live-clip additional five strokes NPC (3 hit, 2 wall).  170–380 numbers are the distance between the roots when staging, not the distance to the surface of the capsule. Hero has six steps: **6,592758; 21,211624; 42,369812; 24,148865; 9,534256; 59,611313 cm**; the requested and passed in these cases coincided.

Time codes - the beginning of an interesting swing on the magazine, relative to the corresponding MP4; the exact contact may be later inside the active window:

| Clip and time | What to check |
|---|---|
| `blade-1h-wolf.mp4`, **00:01.20–00:02.40** | The old way would count as a hit; the blade passed the body, there is only `ground`, no damage. The Earth doesn't stop swinging. |
| `blade-1h-wolf.mp4`, **00:03.80–00:06.13** | One swing touches the wolf and the bandit: multipliers 0,859545 and 0,439943, HP −95 and −5. |
| `blade-1h-bandit-wall.mp4`, **00:02.40–00:03.80** | The wolf receives 7 HP damage, then the blade stops the wall (material 3). |
| `stage2-wall.mp4`, **00:00.00–00:01.40**, **00:02.80–00:04.20** | Wall, regular recoil and sound of the material; no contact bodies. The average swing only touches the ground. |
| `stage2-legacy-off.mp4`, **00:00.00–00:02.80** | OFF: former gangster target gets 115 and 11 HP damage; predicted physical contacts have damage=0. |
| `stage2-reach-230.mp4`, **00:00.00–00:01.40** | Substep 6,59 see, three goals: multipliers **1,276646 → 0,9 → 0,201061**, HP **−13/−10/−2**. Two wolves have different things NPC ID. |
| `stage2-reach-260.mp4`, **00:00.00–00:02.80** | Substeps 42,37 and 24,15 cm; the first swing hit three bodies, the second physically missed despite stepping. |
| `stage2-reach-300.mp4`, **00:00.00–00:02.80** | Two misses outside the step tolerance; displacement not requested. |
| `stage2-live-wolves-bandit.mp4`, **00:00.00–00:01.40** | Earth and successful hit in one swing, 55 HP damages wolf. |
| `stage2-live-wolves-bandit.mp4`, **00:04.20–00:05.60** | The step of the hero **59,61 cm**, hitting the wolf. |
| `stage2-allies.mp4`, **00:01.23–00:03.97** | Blades of bandits cross allies of the same guild: one/two missing bodies, HP damage 0; the attack on the hero continues. |

The first preparatory record is saved in the neighboring `map/`: **319 swing**, 253 pass allies. `clear` it was standing before the transfer of `corner`, so the city residents entered the scene, and the pure series of stepping did not work out. The main record removes residents after transfer and holds the already selected target of the action keys when changing distance. The engine between the records didn't change; it's two test bench stagings, not two mechanical failures.

## 64 native + 64 P30 every-mode, Ryzen

**256 duel, exit 0.** `gq batch`, one environment/one runner at a time, no render window, with exclusive display resource.  **100000–100063** sedes, sides alternate, limit **30000 ms**. Main fighter - `BDT_1003_BANDIT_M`, opponent — `PAL_255_RITTER`; hero. Native starts with a 400 cm; P30 —  16 duels with 250/300/350/400 cm. Therefore, the ON/OFF within each control is compared, not the advantage of P30 over native at the same distances.

P30 greedy, checkpoint unchanged, fallback **0/0** (OFF/ON). In every set **64/64 magazine-part**; all **8/8** sums of HP shots and damaging contacts numbers (two fighters × two modes × two controls) matched the damage tracks exactly. Contact after fixing the outcome is not lost or added.

| Management | Mode | Victories | Defeat | timeouts | Zamaha | The damage of everything | Damage/swing | Damage/damaging contact | Pure misses | No withdrawal HP |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| native | OFF | 39 | 24 | 1 | 444 | 13904 | 31,3153 | 39,5000 | 84/444 — 18,9189% | 92/444 — 20,7207% |
| native | ON | 13 | 26 | 25 | 540 | 8392 | 15,5407 | 45,3622 | 350/540 — 64,8148% | 355/540 — 65,7407% |
| P30 | OFF | 64 | 0 | 0 | 504 | 19200 | 38,0952 | 38,7879 | 9/504 — 1,7857% | 9/504 — 1,7857% |
| P30 | ON | 61 | 0 | 3 | 811 | 18616 | 22,9544 | 41,2772 | 353/811 — 43,5265% | 360/811 — 44,3896% |

Damage/smack includes all windows started, including those then interrupted. "Without removing HP" includes block, slant and other zero outcomes. A clean OFF blunder — `no_optimal_frame`, `no_target`, `out_of_range`, `out_of_focus`, `target_down`; ON - `miss` without acceptance `hit/blocked/evaded`. These are different algorithms, not an attempt to equalize their results. Average P30 damage per swing dropped at around 39,7%, net misses rose from 1,79% to 43,53%; retraining and policy adjustment was not.

ON: native Main/Adversary **26/43**, P30 **78/12**. Requested/passed by the main fighter: native **261,46/241,29 cm**, P30 **520,97/520,97 cm** total; OFF – 0 in all four series.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/duels/{bench.json,duel-stats.json,launcher.log}`, `hits-off/`, `hits-on/` catalogs with both controls, magazines and tracks. Measurement - `scripts/body_sim_bench.py --variants hits-off,hits-on --episodes 64 --seed 100000 --timeout-ms 30000 --checkpoint .../p30/best.pt`, through `gq`.

Preparation: one attempt stopped **pre-episode 0** with `fork-reset requires a single-threaded template`: base imports were still published in background stream. With an explicit `JIVAT_BASE` pointing to the already imported base of this task, the same binarys completed all 256 duels. The runner's code hasn't changed. After the linking, the disc descended to **19,8 GiB**; symbols of only three contract binary tasks transferred to its storage, the queue continued at the time of the **21,0 GiB**. Alien files were not deleted.

## `m5b`, single-launch

`SCENARIO=m5b LLM=fake TTS=fake ASR=fake MELEE_PHYSICS_HITS=1 scripts/ryzen.sh e2e`  Ryzen via `gq`: **exit 1, 13/14**, script not changed or repeated.

Failed to pass **`free_fight`**: `no npc_idle` for **60,3 with**. First `$DIEMONSTER` — game 4896 ms, `$MONSTERKILLED` — 65220 ms; after the timeout, the first wolf is listed in 14 m. All human `melee-blade-shadow.jsonl` is missing from this run: Xardas used spells. This does not prove the inconsistency of the timeout with the 2 stage: the OFF control of the review below passed. `attached_fight` passed: target defeated for **5,4 with**, Xardas **760/760 HP**. The remaining 13 checks were completed.

`SIGTERM 15`, status 143  **19:19:20 MSK** – regular game cleanup after the script, not a test bench error 76. Logs: `/mnt/shared/gothic-ai/melee-2-stage2/m5b/` and `m5b-wrapper.log`.

## Ten fighters on Mac: two rejections FPS

Apple M1 Pro, 32 GiB, default 800×600 window, normal app cadence without video, 10 armed models near hero. Existing `10:base:kinematic:2` production: standard walking/rest/attack animations, no motors; shadow ON in both settings.  Mac was running one game at the same time. The first couple waited for another session before the OFF and between OFF/ON; repeat after completing the recording of this task. There were no assembly, video processing and models of this task during measurements.

Both pairs are performed `scripts/melee_physics_bench.py OUT --hits-pair` on **one unaltered binary**, in separate fresh processes. p95 framed `physics_ms`; final blade request included. Separately shown p95 fixed step.

| Pair | Mode | Footage/seconds | FPS | p95 physics, MS | p95 fixed-step, ms |
|---|---|---:|---:|---:|---:|
| First first | OFF | 1558 / 30,0058 | 51,9233 | 0,363081 | 0,282582 |
| First first | ON | 1426 / 30,0217 | 47,4990 | 0,418460 | 0,293583 |
| Repeated unchanged | OFF | 1625 / 30,0179 | 54,1344 | 0,356961 | 0,292208 |
| Repeated unchanged | ON | 1480 / 30,0104 | 49,3163 | 0,411666 | 0,332083 |

First loss of FPS — **8,5208%**, repeat — **8,9003%**. Both above **5%**; both p95 physics below **2 ms**. The cause of the remaining loss of FPS is not established. After the second failure, profiling, optimization and new runs were not performed. The preliminary pair before the correction of the final contact does not replace these results.

Artifacts: `.bench/melee2/mac-performance-final/` and `.bench/melee2/mac-performance-repeat/`, each `summary.csv`, `comparison.json`, `hits-{off,on}/appcadence.csv`, `melee-physics.csv`, `.steps.csv`, magazines and information about ten live models.

## Identity of assemblies and remaining

SHA-256:

```text
Mac Gothic2Notr:   807a40df1dd6dd0cffc0bad3a6b027600b41cacb522827df317908bc986511cd
Linux Gothic2Notr: 37ba3d676b477c44219f2ee25a5a3608afeee1c49895c29374c2fb8e6f19c1a1
Linux body runner: fc1214a90e9a3055f1a6e671655eeb5ba4a7c2843722ff445a55d8b8e6b281d8
P30 best.pt:      edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a
```

It's the identity of the initial acceptance; results of the continuation of the review are given below. Claude I have already viewed the original video and confirmed the geometry of the contacts. PR #491 never merged; `scripts/ryzen.sh clean` is executed after the merger, before it, the data and the assembly of the task are stored.

## Review review PR #491: before correcting the behavior

Claude I watched the original video and confirmed the detection: the hero’s misses at the 2–3 distance are real. Next, the native distance planning is checked, not the expansion of the collision for the sake of hitting.

### Geometry native ON

In the source log there are no capsules and the path of the blade on the window boundary: from the roots alone, you can not restore the direction of the miss. Therefore, before changing behavior, a compact diagnosis was added to the existing journal, which was included only with the following `JIVAT_BODY_TRACE=1`and repeated **64 native ON** on the same seed and 30 through `gq`. Repeat **64/64 matched** with initial side, number of steps, game time, outcomes, HP and damage.  **13/26/25**, **540 pitch-off**, and other **350 miss, 185 hit, 5 blocked**; jockey — **1316 swing, 844 miss**. Assembling, `check-physics`, `check-ragdoll` and ragdoll-save passed, exit 0.

`initial_gap_cm` here is the distance in XZ from the attacker's root to the nearest segment of the target capsule minus its radius and minus **radial maximum** of the MAN tip. "In" means only this old calculation, not the actual forward reach. All 844 misses had their first active test matched the start of the window: **0 ms delay**. Blade/capsule samples are taken from real published active poses; the minimum gap characterizes these poses, not the continuous mathematical minimum between them.

| Gap relative to previous radial reach | Main fighter, 350 misses | Opponent, 494 | Totally, 844 |
|---|---:|---:|---:|
| ≤0 see nominally close/within | 331 | 462 | 793 |
| (0;60] see: step tolerance | 19 | 30 | 49 |
| >60 far away | 0 | 2 | 2 |

Direction - the largest module component of the vector between the nearest points of the blade and capsule for the active window. It's a separate breakdown of the same misses, not additional cases:

| Where the blade passed in relation to the target | Basic | Opponent | Totally |
|---|---:|---:|---:|
| I didn't get it | 277 | 401 | 678 |
| Sideways | 51 | 70 | 121 |
| Higher | 20 | 21 | 41 |
| Below | 2 | 2 | 4 |

For the main fighter, all 350 blade/body gaps are positive: minimum **2,40 cm**, median **41,84 cm**, p95 **125,08 cm**, maximum **168,78 cm**. Former radial reach of MAN **157,72–163,23 cm**, median `initial_gap_cm` **−22,40 cm**. Of the 793 's allegedly available **632** targets missing forward, 118 side, 39 above and 4 below. The radial maximum includes a swing to the sides and overestimates the ability to get the enemy in front of you.

Crossing signs, unproven only causes:

| Sign of an active window | Basic | Opponent | Totally |
|---|---:|---:|---:|
| The target had a pose jumpback | 25 | 35 | 60 |
| The target has indeed retreated along the initial direction ≥10 cm | 0 | 6 | 6 |
| The swing ended before the end of the active window | 16 | 23 | 39 |

The reason is — **lack of forward reach, hidden by the MAN radial maximum and the old distance FightAlgo**. Retreat and premature window closure do not explain the bulk of the misses. Required editing: the reach of a particular selected forward attack, the native approach agreed with it and the attack verification, then step up to contact; adding 60 cm to the previous radius is not enough.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/review-native-diagnostic/`; baseline `duels/hits-on/`. Equivalence checks made before change FightAlgo.

###  319 source map and video-free replay

In the old Mac record, **319 swing / 64 miss**, all misses — NPC. Of these, the old path would count **42 applied**, more **14 no_optimal_frame, 5 out_of_range, 2 out_of_focus, 1 blocked**. Seven windows were completed before the active part began, fourteen before the end. There is no geometric data for the precise breakdown of these 64 capsules; they cannot be recovered from a saved log.

Precise saved scenario repeated on Ryzen with `novideo`, no behavior change. Because of the platform/order of the world after checking the stable identity of the diagnostic target, it is **372**, not 319 swings: **81 miss, 84 hit, 61 wall, 141 ally_skipped, 5 blocked**. So it's a re-staging test, not a substitution of the original 319 records.  81 miss **72** have an active geometric sample, **5** completed before it began, **4** completed after the trace closes and have a `diagnostic:null`. Two hero misses and 79 NPC; archway: 67 applied, 3 out_of_range, 3 out_of_focus, 8 no_optimal_frame.

|  72 partitioning of measured remap misses | Number |
|---|---:|
| Clearance ≤0 / (0;60] / >60 cm | 24 / 23 / 25 |
| Not getting ahead / side / higher / lower / forward for the goal | 54 / 4 / 11 / 2 / 1 |
| Test at the window boundary / via 13 ms / via 14 ms | 58 / 9 / 5 |

All 72 measured gaps are positive: minimum **1,16 cm**, median **50,65 cm**, p95 **168,78 cm**, maximum **195,82 cm**. From 77 non-empty diagnostics: jumpback **0**, indentation ≥10 cm **8**, window interrupted until end **9**; cross-section. Artifacts — `/mnt/shared/gothic-ai/melee-2-stage2/review-map-diagnostic-identity/`. The purpose of the diagnosis is stored by a verified pointer: the NPC array index may change when inserted / deleted.  native does not change the cast of actors; its exact equivalence and the table above are retained. No new video of this map has been created.

### Control of m5b OFF

The revision performed exactly **single** `MELEE_PHYSICS_HITS=0` on this branch and the same Linux binary (`37ba3d…`), the script did not change: **exit 0, 14/14**. `free_fight` **17,3 with**, `attached_fight` **6,4 with**, Xardas **760/760 HP**. First `$DIEMONSTER` game **4886 ms**, `$MONSTERKILLED` **22145 ms**. There is no human journal of the blade in the OFF. Observable comparison: ON is 60,3 timeout with, OFF is 17,3 success with. Conclusion about the inconsistency of the previous failure with the 2 stage removed; one undeterministic pair does not establish a specific causal chain.

Artifacts - `/mnt/shared/gothic-ai/melee-2-stage2/review-m5b-off/` and `review-m5b-off-wrapper.log`.  **20:09:19,577 MSK** queue completion, **20:09:17**, `SIGTERM 15/status 143` – routine cleaning, exact signal label not written by shell.

### First check of corrected distance: goal not met

After separate native range and maximum projection approach MAN forward completed the first 64 native ON test set: **15 winnings / 8 defeats / 41 timeout**, **397/632 slip-up — 62,8165%**, damage **8582**, **13,5791 swing**. The enemy **381/565 slip-up — 67,4336%**. It's **first-failure inspection after editing**; P30 and OFF did not start on this version.

The main 258 fighter had misses inside the new calculated reach, 139 - in the tolerance of the step, far away — 0. Of the 397 misses, 334 misses forward, 37 sideways, 16 above and 10 below. The median of real division **52,15 cm**; the steps were mostly the distance requested. The mere movement of the step does not explain the failure.

 MAN **155–158 cm** scalar maximum remains an unsuitable contact limit: it can be sideways or at a different height. In addition, these maximums are accounted for by **80 ms** at side impacts and **120 ms** at the front, inside the existing `AnimBlend` duration **150–300 ms**. The physical blade uses a mixed posture and does not reach the raw MAN maximum at this point. For example, the right hit only **7/126** times: the median of the initial distance when hitting **98,26 cm**, when misses **192,65 cm**. The last test requires the capsule crossing when the actual postures are transitioned, not another range reduction coefficient.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/review-native-candidate1/`, Assembly and Contracts — `review-native-fix-build-contracts.log`. The scenario, the seats, the time limit and the damage parameters did not change.

### Second edit: real posture and crossing capsules

Instead of independent scalar projections, a private copy of the actual attack posture is used `AnimBlend`. It goes through the usual removal of the layer of rotation and the same `continueCombo/startAnim`; the current animations, root and events of the character do not change. The preview includes a landmark MAN broadcast through the standard turn and speed of `MoveAlgo`, then Jolt looks for the displacement of the blade capsules to the target capsules. Native the approach, resolution of the selected attack and the present step use one result with a limited time available to the contact. Raw MAN windows, damage speed, combos and RNG saved.

The root cannot be simply added as a universal reserve: in the first diagnostic duel, the frontal strike was advanced approximately on **54 cm**, the left on **23 cm**, the right shifted to the frontal strike **−2,6 cm**. On 623 suitable windows of the first variant, the frontal displacement median is almost the same for hits and misses — **54,13/53,97 cm**. A big back movement is not the main reason; the normal movement with its sign is maintained, and the achievable contact of the entire trajectory is checked.

Build Mac `cmake --build Jivat/build --target Gothic2Notr -j2` — **exit 0**. Linux game/runner, `check-physics`, `check-ragdoll` and ragdoll-save through `gq` — **exit 0**, **137,7 with**, OOM **0**; log `/mnt/shared/gothic-ai/melee-2-stage2/review-coupled-reach-build-contracts.log`. One block has been added to the existing physical contract: contact via 22 cm, insufficient pass, side and altitude misses, the nearest capsule and initial crossing. This checks for a defect that is not detected by the maximum projection of the tip.

```text
Mac Gothic2Notr:   04fa614c03dfcf4ad1e4a45ca306e3b9cca5afc46bd904b29a9be9a94dd6cfac
Linux Gothic2Notr: 97ab0acbd64aae14103a5a1a175ac96e5e614299a891908897b78305ababc645
Linux body runner: cf3335425ce979abdfccdd52c5b8faa49db34f863502a71d1395faf8aa2655ac
```

 **native ON, 64 episodes, 100000–100063, 30 with** final test, via `gq`: **exit 0** process, **FAIL** acceptance, second failure after editing. Duration of application **101,9 with**. Results:

| Fighter | Wins/Losses/Timeouts of the Main | Zamaha | Pure misses | Damage | Damage/swing | Damage/damaging contact | Stepping |
|---|---:|---:|---:|---:|---:|---:|---:|
| Basic | 3 / 7 / 54 | 328 | 58 — 17,6829% | 6518 | 19,8720 | 26,9339 (242 contact) | 138 |
| Opponent | — | 316 | 60 — 18,9873% | 6791 | 21,4905 | 29,9163 (227 contact) | 119 |

The threshold of misses is fulfilled, the combat capability of native is not restored: the share of completed battles fell. This is not a success for one share of failures. Artifacts – `/mnt/shared/gothic-ai/melee-2-stage2/review-native-candidate2/`, original `bench.json`, episodes, magazines and tracks saved. The OFF and P30 numbers in the original table refer to the original build; the last OFF/P30 fix did not start.

In **16/64** episodes, the damage list is empty. Timeouts refer to the 30 gaming limit with: **1,33117 ms** runner average pitch, real-time **25,0406×** speed. Slowing down calculations is not the reason for ending the game limit; requires analysis of the hanging of combat behavior, and not recognition of a decrease in the number of misses restored combat capability.

 **15/54** timeouts on track do not have a recorded attack phase of both fighters. Among the timeouts are the number of recorded animation starts of the main average **4,78** (median **4**), the opponent of **4,41** (median **3**). This is an auxiliary `phase_snapshot` score: it sees all the **326/328** physical windows of the main and **316/316** opponent. Saved events show repeating approach/turn/expectation: `attack_approach_blade_reach` **948**, `attack_turn_to_focus` **964**, `fai_or_script_wait` **1956**, `no_instructions` **2979**. These are the number of events with elimination of repetitions, not a fraction of time. Elections: TURN **3490**, MOVE **2062**, **1952**,  **226/89/96** forward/left/right attacks, expectations **198**.  0 episode without recorded attack — 66 `no_instructions`, 64 `fai_or_script_wait`, 4 `script_queue`; for example TURN chosen game **16461 ms**consumed in **16494 ms**. The new geometrical tolerance reduced the share of misses, but the interaction of the tolerance with the previous queue and turns did not ensure the beginning and end of the battle. After the second rejection, this problem was not corrected.

 preview cost on the last accumulated counters of each actor in the episode:

| Fighter | Episodes with attack log | Requests | In sum, Ms | Average/query, MS | Maximum, Ms | p95 preview selected attack, MS |
|---|---:|---:|---:|---:|---:|---:|
| Basic | 48/64 | 9671 | 2137,770 | 0,221049 | 0,466609 | 0,293192 |
| Opponent | 47/64 | 8642 | 1788,702 | 0,206978 | 0,427816 | 0,288884 |

Episodes without attacks and requests after the last recording are not fully covered: sums are lower bounds, p95 refers only to the preview selected for the recorded swing, not all requests. Numbers obtained by reading existing journals after stopping, without new runs.

###  Mac Profile and the Same Phase Composition

 `--hits-pair` is launched with `sample PID 10 5 -file …` separately in OFF and ON inside the 30 second window. Binary profile: `e544926e…`; results and full stacks — `.bench/melee2/review-profile/`.  **398 running**, load average **364**, CPU idle **0%**, compressor **14 GiB**; other people's processes didn't stop. In this context, the profile pair gave **37,3786 → 40,9096 FPS**, that is, ON was ** 9,45% faster**. This is a diagnostic pair, not proof of negative code price.

| Main stream stack, included samples without recounting the nested frame | OFF, OF 431 | ON, OF 603 |
|---|---:|---:|
| `Npc::updateMeleeShadow` — capsule/blade release `physics_ms` | 77 — 17,87% | 94 — 15,59% |
| `finishMeleeShadowSwing` — completion | 2 — 0,46% | 0 |
| `flushShadowBlades` / nested `stepShadowBlades` | 0 | 1 — 0,17% |
| `consumeMeleeContacts`, `meleeStep` | 0 | 0 |

Zero sampling does not mean zero cost. The profile shows major overall work of publishing bodies in both modes, but does not confirm additional 1,8 ms ON in the journal or substep.

The difference of the task itself was found: `MainWindow::tick` limits the long frame of 50 ms, and 4-second phases of the test environment were switched by game time. For the same 30 from real time profile OFF performed **26,248 from the game / 46 swings**, ON — **29,574 c/ 55 swings**. Such a comparison cannot separate the price of the flag from the composition of animations and the system background.

 `--hits-pair` adds a specific `melee-physics steady` play: the entire **4 character Walking, 3 Standing, 3 Attacking** window, without changing the line-up by game time. The game engine and its time limiter for the sake of measurement have not changed. The summary now retains the duration of the game and the number of attacks actually started.

On the first variant of the fix of the battle, this pair passed: **56,9416 → 54,3986 FPS, loss 4,4659%**, p95 physics **0,326790 → 0,349249 ms**, fixed step **0,239959 → 0,264125 ms**. In both **57 launch** modes, **30,013 / 29,989 with** game time, all 10 models are alive. Binary `8ca43e77e7566d00ada3f2be2080f7458327d13de1a564bd6cf15f0c4013f694`; artifact `.bench/melee2/review-steady-final/`. This is a method check on the first version of the code; the final version of the fight requires a pair of.

The final `.bench/melee2/review-steady-fix2/` pair is started in parallel with the last duels, but upon receiving a second failure, native is stopped by **27 october, 21:48:13 MSK**, until the full measurement window. There is no completed pair and final FPS; this is a cancellation of the inspection, not a second refusal FPS. Only the verified group of processes of the task is stopped: Python **8308**, bench **8318**, game **8338**, `SIGTERM 15`, exit **143**.  `pgrep` confirmed no game after stoppage. The fixed test bench uses full-time animations with a given composition and does not measure ten autonomous solutions of the new native-planner simultaneously;  preview is also included in `physics_ms` and dueling diagnosis.

## What's left after the stoppage

- Restore the completion of native-fights: the last option gives **54/64 timeout** at five permissible. Two options have not passed, new corrections and runs after the second result are not available.
- Repeat native ON/OFF and P30 ON/OFF on the final code. Model, signs and learning remain unchanged.
- Complete the Mac pair on the final code with the limits **≤5% FPS / ≤2 ms p95 physics**.
- Write only the new `stage2-native-duel` with blade draw, `ui on` and hit/miss time codes. Screenplay prepared, the clip was not launched; previous videos have not been re-shooted.
- Review and merger PR #491 make-up Claude. After the merger, perform `scripts/ryzen.sh clean`; the data of this task is preserved before him.

## Review: native does not start attacks

User resets stop for new mechanism - attack losses. New targets: **≤8/64 timeout**, **≤30% slip-up**, number of attacks per **less than a 80% OFF** duel, same seats and 30 limit with. If the attacks are restored and the timeouts are explained by damage, the same set on 60 is separately compared with no multiplier change. First collected **without changing the source or the behavior of the battle** diagnosis on frozen binary second edits (`97ab0acb…` / `cf333542…`).

### Coupled 10 seed ON/OFF

 **100000, 100001, 100004–100009, 100012, 100013** Sides, original side retained. Through `gq`, three **2 + 6 + 2** bands are performed with `--variants hits-on,hits-off --timeout-ms 30000`. All ten ONs matched the previous candidate2 in sed, side, steps, game time, outcome, HP and damage tracks. This is a diagnostic reproduction of a known failure, not a post-correction check.

| The magnitude | ON | OFF |
|---|---:|---:|
| timeouts | 10/10 | 0/10 |
| Fight time, average | 30 s | 14,3465 s (11,833–15,800) |
| No damage episodes | 4/10 | 0/10 |
| Physical windows of swings in the magazine | 66 | 103 |
| Damage lines | 43 | 80 |
| Stepping | 19 | 0 |
| Step, requested/passed | 363,792 / 348,601 cm | 0 / 0 |

On: **43 hit, 18 miss, 5 blocked**.  19 step query is equal to `preview_advance`; **13/19** completed, total **95,8%**, average **19,147 → 18,347 cm**, range of request **0,102–42,794 cm**. This characterizes only the beginning of the strokes, does not prove the correctness of admitting attacks that were not started.

### Checking three suspicions

| Suspicion | Measurement | Conclusion |
|---|---|---|
| The approach rests on the separation of two bodies | Roots-wise >210 see 8545 moving steps 6 NPC collisions (**0,070%**), **96,52%** requested advance.  100000/100001/100006 lows XZ **276,81/253,55/250,90 cm**, **6/0/0** collisions, promotion **98,49/97,20/98,34%**. | The long-range cycle is not created by collisions of bodies. |
| The admission requires you to go deeper than "the zone too close" | At roots ≤90 see: 2698 moving steps, 755 NPC collisions (**27,98%**), advance **53,70%**. Here is **755/761** of all NPC collisions ON.  223 `attack_approach_blade_reach` **182** events are inside ≤90 cm. | In the near branch, the approach and the old indentation zone do overlap. |
| Preview it does not take into account the real root and step | On the far side, with nearly identical ~298 roots, the tread attack predicts contact via **580 ms** with the **33,28 cm**, standing – via **100 ms** with the required displacement of **134,47 cm**, only 30 cm. The real steps of the attacks that have started pass the **95,8%** request. | A far-off defect is a change in the most predicted animation when stopped, rather than the absence of root movement in the formula. The audit does not confirm the accuracy of preview of all unintentioned attacks. |
| The enemy is always on the move | When the actual approach of one second is removed **1468/3360 — 43,69% ON**, **955/2713 — 35,20% OFF**; traffic-demand **34,50/35,77%**. For three long-range ON- **70,39/67,33/59,88%**, not 100%. | There is mutual drift, but independent "always running away" data doesn't confirm. |

The threshold of radial motion — **±0,1 cm for 33–34 ms**. Both are actually being removed **60,112 from 300 ON**, **8,868 from 143,465 OFF**; jockey **14,417/14,464 with**. On the same horizon before the end of the pair OFF average final displacement of the center of the pair **5,414 m ON/ 3,186 m OFF**, maximum excursion **11,374 / 4,929 m**. Raw amounts of action and full 30 c cannot be directly compared to short completed OFF fights as frequencies.

 Jolt capsules do not define minimum separation between live people: CV mask eliminates `C_LivingBody`. Before CV, the previous check of the turned bbox ellipsoids is valid; allowable increase in depth **0,01 cm**, that is, total overlap **0,02 cm**. The actual dimensions of bbox in the old journal are not recorded, so the minimum distance is not issued beyond the measured analytical limit. Old FightAlgo: **W 210  G 310 cm, closeup 90 cm**, distance in code three-dimensional; above XZMinimums do not replace it (for example, the 100000 minimum 3D **278,25 cm**).

### Actual tolerance cycle

On frozen ELF, GDB reads memory, parameters and return values; game methods, RNG or new physical queries the debugger does not cause. External scripts are only in the ignored `.bench/melee2/`. `traceCombatGate`  **until replay is eliminated** is intercepted, so the reason for each call is recorded. Ordinary journals are supplemented with the values of actually executed preview, without adding features or changing the training runner. OFF does not perform physical preview: its old range **210 cm**, new fields there **N/A**, not zeros.

An exact example of 100000, the main fighter; D — distance when called, not position after movement:

| Game, ms | Context | D, cm | Returned range, see | Remainder of approach, see | Contact time, MS |
|---|---|---:|---:|---:|---:|
| 17527 | To `setMove`, standing attack | 304,263 | 202,995 | +101,268 | 160 |
| 17527 | After `setMove`, `T_1HATTACKMOVE` | 301,233 | 361,233 | −60 | 560 |
| 17561 | Tread position until the stop | 301,194 | 361,194 | −60 | 560 |
| 17561 | After `stopWalkAnim`, `S_1HATTACK` | 301,194 | 178,720 | +122,474 | 100 |

 MOVE is "close enough" to be consumed; TURN stops running and reduces the reachable range in the same position; the next MOVE increases it again. Attack won't get out. On the first two, GDB sees **1148/1148** physical preview matched to the actual native result **546** running (543 available), **602** standing (0 available); **331** change of animation with change of result within one tick.  preview **0** launch failures – `preview=false → approach=0` hypothesis for this long-range cycle disproved. In 492 footage of the MOVE/TURN consumption of three long-range seats, both fighters already looked at the target with an error ≤5°; the lack of a turnaround does not explain these episodes.

The near branch is a separate misinterpretation of the direction. In 100004/100005 sidings at D≤90, the selected attack yielded **24 infinity pass-through**; no cases "of window is over or no passages". Of these, **22** is a running attack. For example at 100004/PAL in game **41294 ms**, D **68,03 cm**, all 7 samples found no contact further forward; in the first active blade sample, the blades are already ahead of the target on **117,8 cm**, blade/body gap **110,84 cm**, from root to capsule surface **26,09 cm**. This is not proof that all the samples are behind the target, but the absence of a positive pass through the entire window cannot be interpreted as a need to continue the convergence inside closeup.  infinity values here do not mean an infinitely distant goal.

Diagnostic artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/review-native-stall-diagnostic/`. Time-lapse CSV both of the fighters are close to GDB-magazines `gdb-v3-seed-group-*/hits-{on,off}/reach-frames.csv`: state/primitive, roots and movement, causes, all range requests of the same tick, reach, capsule gap and origin of data. The age of the transferred values is indicated separately; geometry is considered fresh only when the real request in the same tick. By combining different journals, the order of events inside the tick is not stated; the exact order in the example above is taken from a single GDB tape.

Full capture of **20/20** coincided with normal pair runs across all exit fields, **exit 0, capture_error 0**. The `reach-frames-on.csv` / `reach-frames-off.csv` totals contain **18000 / 8608** strings from both fighters; duplicate `(seed, actor, step)` and negative ages **0**. The actual range is fresh in **4012** the lines are retained with age in **13908**Not yet asked to **80**; capsule-geometry **3314 / 14496 / 190**. OFF physical preview was not executed on all 8608 strings.  GDB records **8039** returns of native range **807** far older limits 210 cm and **7232** physical preview. The latter include **5799** successful computations, **421** startup failure and **1012** repeat cache readings. Inside a single **492** tick shift RUN→standing  **386** standing→RUN changes the result of the tolerance.

From **1990** physical tolerance calls at D≤90 cm **1691** give infinity, **50** – final positive residue of the approach, **249** – tolerance; these are challenges, not footage or attacks. V 100013/PAL, game **22127 ms**, D **50,59 cm**, the surface of the capsules already covers the root (**−6,18 cm**), a the first active blade of the running attack ahead of the target on **120,57 cm**, blade/body clearance **112,81 cm**; all 7 samples do not find a positive pass. In the late branch of this 15–26 seed with **660** calls with MOVE remain infinity, the median of the roots of **107,07 cm**, rotation error to the **87,88°** target: the current trajectory is not allowed to move to the standard turn. This does not negate the measured correct long-range orientation; after a short period of time, a second seizure occurs.

Preparation of GDB required to fix only ignored-assistant: after the release of the fork-episode to resume the live process-template. Early batch ended with EOF on reset after first episode; it's a failure to prepare for a capture, without a fight being edited and without a new acceptance attempt. In the full set of life cycle and reconciliation of all 20 outcomes passed. CPU- GDB is not used as the price of mechanics.

The following edit follows this data: the overall tolerance of the approach should evaluate the posture after the stop and turn provided by the performer, and the selected attack should assess its actual posture, including tread animation, root movement and stepping. In the old closeup zone, the forward approach should not be followed.  FAI selection, real animations, windows, combos, RNG, waiting times, P30 and OFF path are saved.

### Correction of tolerance and first check of the new mechanism

The six files share the total post-stop preview (`MV_NULL`, individual cache) and actual preview of the selected attack; squatting actual. The total copy repeats `stopWalkAnim` and Idle/BS_STAND in void.  native human melee ON is prior to approach, and the previous closeup takes priority over MOVE and the selected attack: a MoveBack standard with `animationTotalTime` is used, the selected strike is saved. There are no new waiting times, RNG/AI calls, animations, and root changes; OFF, Monsters and BodyController bypass new branches.

 Mac/Linux, `check-physics`, `check-ragdoll` and ragdoll-save builds, exit 0. Log Linux — `review-native-stall-candidate1-build-contracts.log`. Heshi:

```text
Mac Gothic2Notr:   266f40835b2566a5226835ef324684d397bac96ecfdfed57f9973f3a520fc024
Linux Gothic2Notr: 8d94e48682f0ddf295d66eb1464527c6095fffe78ecd51b38dcd939d90c3c3d9
Linux body runner:11782105d8047f93891afcfa7a8629e9adc0f1c2f5ad76d2eded1e34b3234bc8
```

The first acceptance attempt of the new mechanism is **64 native ON**, the same seats / sides /30 s: **exit 0** process, timeout criterion **FAIL**. **23 winnings / 14 defeats / 27 timeouts**. Basic: **489  70 misses – 14,3149%, 12554 HP damage 25,6728/window, 34,5840/damaging contact (363)**. Opponent: **409 window, 81 miss - 19,8044%, 9430 HP, 23,0562/window, 35,0558/contact (269)**. Stepping **239/174**. Artifacts — `review-native-stall-candidate1/`.

The OFF control on the same assembly – **39/24/1**, **64/64** of the output fields exactly matched the original OFF. Basic: **444 windows, 84 misses – 18,9189%, 13904 HP, 31,3153/window**; counter-fighter **345 windows, 93 misses – 26,9565%, 9702 HP, 28,1217/window**. Artifacts — `review-native-stall-off-control/`. The volume of ON is **110,14% OFF**, but the fights are longer: average **22,988 / 16,4547 with**, frequency of windows **0,33237 / 0,42161 per second - 78,83% OFF**; for counter-fighter **84,86% OFF**. The total amount of attacks alone does not prove a normal rate of attack.

 27 timeouts **168/145** windows and **3717/2544 HP** damage; median of the largest pause, taking into account the boundaries of the episode **18,100/19,767 with**. **23/27** have at least one fighter pause ≥10 s, **15/27** ≥20 s. Seven of 54 's timeout roles didn't open the window at all.  **100020/100021** sedes without damage;  100021 has no windows for both fighters. Therefore, the condition "attacks are going normally, only low DPS remained" is not met, the run on 60 has not yet been launched.

Residual cycle localized: **8591/8593** deviations of right `do_attack` are on `T_1HRUN_2_1HRUNL`, median distance **274,60 cm**. If preview fails, the previous fallback sets `approach=0`, that is, formally allows an attack at the current distance and interrupts the approach. After the transition, the algorithm is again converging, then goes on closeup with the saved right attack. Successful right-hand strikes of **86** were launched from stable `S_1HRUNL` (**67**) or Idle (**19**),  **90,66–159,18 cm**, median **108,97 cm**: Achievable bandwidth above closeup exists. It's a new measured role fallback; in the initial long-range cycle of the first two failures preview was not.

The second edit of this mechanism is minimal: when unavailable animation preview retains the original infinity instead of zero residue. AI continues the standard approach in the transition of running; selected attack, damage, root and expectations do not change. This is the second acceptance attempt of the availability mechanism, not the change in the damage multiplier.

### Second check: stop under two-failure rule

Both assemblies and all required contracts have passed again, exit 0. Log Linux — `/mnt/shared/gothic-ai/melee-2-stage2/review-native-stall-candidate2-build-contracts.log`. The assembly waited for the memory of the queue; cancelled only your own application has not yet begun, a new application **4 stream / 12 GiB** is allowed next to someone else's **4 stream / 6 GiB** at a total limit 20 GiB. Other people's work hasn't changed. This is not a mechanical acceptance attempt.

```text
Mac Gothic2Notr:   a589ec98c2c2a4f3ae4e8209b82e6549c50297be3711095c401bbc0c0e9ce3fe
Linux Gothic2Notr: 921877789e6018df6169454a41910471563b689899ee54f1804e724239b2e0ec
Linux body runner:3ba3a56d8f8c415086dd7680aef044870427ad18ed7d4be6cc83a10cd1e8cd48
```

**64 native ON, 100000–100063, former sides, 30 with**,  **exit 0** process, acceptance **FAIL second-hand**:

| Fighter | Wins/Losses/Timeouts of the Main | Zamaha | Mistakes | Damage | Damage/swing | Damage/damaging contact | Stepping |
|---|---:|---:|---:|---:|---:|---:|---:|
| Basic | 11 / 5 / 48 | 435 | 86 — 19,7701% | 8983 | 20,6506 | 34,4176 (261) | 217 |
| Opponent | — | 364 | 63 — 17,3077% | 7023 | 19,2940 | 32,3641 (217) | 134 |

The threshold of misses and total volume is fulfilled: **435/444 — 97,97% OFF**. Timeout threshold not met. **799/799** physical windows are accurately matched with the start of the accepted layer of attack, discrepancies **0**. Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/review-native-stall-candidate2/`, `bench.json`, `launcher.log` and episodes of both fighters.

 48 timeouts **295/249** swings, **4903/4586 HP** damage, **16,62/18,42 HP swing**. But the **19/96** of timeout fighters didn't swing at all; **60/96** have a maximum pause ≥10 s, **37/96** ≥20 s, **29/96** ≥25 s. In **18/48**, both fighters did not start the last 10 swings with the first two. **10/64** harmless; in 26 the best fighter has done less 150 HP for 30 s. This is not a normal battle with only reduced damage, so the condition of additional run on 60 c is not met.

Continued motion with unavailable preview eliminated the false stop, but did not coordinate movement with the time of animation readiness. In ten episodes without damage **575** events backoff; the last published position **563** in front of them go from `T_1HRUN_2_1HRUNL`, **562** - before the end of this transition (**440 ms**, median age **367 ms**). The pair already crosses closeup 90 cm and departs before the opportunity to execute the selected attack.

For example 100011on **+1600 ms** chosen R/L fit in **329,70/332,82 cm**;  **+1933 ms** is still in the transition **333/440 ms**, D **105,04 cm**;  **+1967 ms** already backoff at **77,08 cm**, age **367/440 ms**. The **+2633 ms** approach starts again with **327,95/331,07 cm**;  **+3000 ms** is the next backoff at **89,26 cm**, again **367/440 ms**.  30 s **58 backoff**, `do_attack` is not called by any fighter, HP **300/300**.  100021 also has **58 backoff** from the unfinished transition and zero `do_attack`; median approach/backoff **331,54/82,87 cm**. These repetitions confirm the availability freeze. Complete decomposition of each infinity on animated failure and geometry new magazines do not give; after the second refusal, there was no further seizure and corrections.

All checks stopped. New **192** duels OFF/P30 on the latest code, final Mac pair, `stage2-native-duel` and only `m5b` ON requested **never-started**. Previous OFF-control refers to the first version of this continuation; previous P30/FPS/Video/`m5b` results remain historical results, not a acceptance of the latest binary. To continue, eliminate the cycle "approach during the transition → closeup/backoff until the attack is ready", then perform the remaining acceptance. Changes and artifacts of this variant were preserved; PR not merged, `scripts/ryzen.sh clean` was not executed before the merger.


## The impact magnet is a continuation of the new user decision

 native solutions restored: `fightalgo.cpp` and `.h` coincide by byte with merge-base `origin/main`;  `GoTo` and `implAttack` are used again `isInWRange`/`prefferedAttackDistance`.  preview, post-stop Position and Related Approach/Priority Removed closeup. On an ON human attack with a valid target and positive preparation time, the NPC automatic rotation is suppressed in order not to bypass the magnet’s limitations; the decision and choice of the attack at the same time the previous. With OFF, unacceptable goal or zero preparation, the previous automatic rotation remains.

Magnet prepared for hero and NPC people ON. At the beginning of the swing, the current goal is fixed within ±60° and the line to it. A copy of the actual pose of the selected attack with root and planned dover checks the blade capsules against the nearest capsules of the current pose of the target back and forth, step half of the MAN frame, select the minimum modulus offset in the active window. The estimated value is maintained until the limits; command is limited to −40…+120 cm. The feed is distributed over the remaining preparation to the active window through one standard CharacterVirtual solve with the root, ≤400 cm/s. Dover - ≤30° and ≤180°/s. At the beginning of the active window, both help is turned off; target not tracked again. For 120 cm at the maximum speed you need at least **300 ms**, for 40 cm - **100 ms**, for 30° — **166,667 ms**.

`decision.magnet` saves `raw_cm`, `requested_cm`, `offered_cm`, `windup_ms`, command speed peak, requested/filed dover and signs of 120/40 cm. `accepted_combined_cm` — the accepted projection of the total movement of the root by. `estimated_moved_cm` — A clearly marked `accepted_projection_minus_forward_root` score limited by the team;  **not** is the exact separation of the root and magnet contributions after a collision. There is no second CV solve counterfactual. The proportion of hits with / without a feed was planned to be considered separately within the ON with clear denominators, without inference about the causal effect.

### Why is the reception stopped before the first run

Source - previously removed immutable OFF-control on 64 seats `100000…100063`, 30 s: `/mnt/shared/gothic-ai/melee-2-stage2/review-native-stall-off-control/hits-off/run/melee-blade-shadow.jsonl`. Table obtained by re-reading the data, **there's no new game**. Independent inspection confirms all borders. The preparation time is considered as `max(0, diagnostic.active_begin_ms − game_time_ms)`; the speed of animation in all lines is equal to 1.

| Animation | Main/Adversary | All the windows | First / optimal / Last frame | Beginning / optimal / end of window, MS | Time to active window, MS |
|---|---:|---:|---|---|---:|
| `S_1HATTACK` | 290 / 227 | 517 | 0 / 3 / 8 | 0 / 120 / 360 | 0 |
| `T_1HATTACKL` | 68 / 63 | 131 | 0 / 2 / 9 | 0 / 80 / 400 | 0 |
| `T_1HATTACKR` | 86 / 55 | 141 | 0 / 0 / 9 | 0 / 0 / 400 | 0 |
| **Totally** | **444 / 345** | **789** | | | **0 everywhere 789** |

Lag in synchronization of the start of the swing: min/median/p95/max **0/0/0/0 ms** in all three animations. It is not a mistake of mixing absolute and relative time and not later detection of an attack. `cacheMeleeShadowWindows` maintains the same 1 step rule: the `max(100 см/с, 25% MAN_peak)` tip speed threshold, extending the window back from optimal to low speed, `speed[0]=speed[1]`. The left and right impact movement is already quite fast in the first frame. Right optimal results in zero frame under existing rule `Sequence::processEvents`; changing this tag alone will not prepare the other two attacks. The previous 1 report already shows the same windows. The `T_1HATTACKMOVE` has 120 ms training, but these 789 control windows don't have it; this is not a solution for conventional native attacks.

Therefore, with the current brief, the feed and additional turnaround in these attacks must remain zero. Transferring the magnet to the active window would violate the chosen condition of an honest miss once it has started. Separate preparation before an animation launch or revision of the beginning of the physical window changes behavior that is not decided upon. No windows, no animations, no damage multiplier for the sake of passing did not change.

### Checks and remaining

- `git diff --check` — exit 0;  diff independent reading found dover bypass in the common `wait/aniWait` branch, it corrected before assembly.
- One pair of backpass checks is added to the existing `physics_contract.cpp`: target behind the blade is not reached forward, back contact on 22 cm. No new file/class of tests was created.
- Mac: `cmake --build Jivat/build --target Gothic2Notr -j2` magnetized — **exit 0**. SHA binary: `1c9284d9571dfdb50ff00614bab5b7a398b1dd7eb8156994429ee18ec20fadee`. After refining the dover protections for zero preparation and removing the unused field, the final reassembly is stopped by the agent's own SIGINT after finding the missing solution: **exit 130**, without compiler errors. This binary is not the final check of all stored sources. Final assembly and contracts remain after the decision; it's not a mechanical failure.
- Ryzen- `73930e9e54d6` application cancelled by **line up**, `start:null`, **112,173486 with** waiting, **0 with** execution, code **143**. Linux-the assembly and contracts were not launched; the job of others hasn't changed. Sources are synchronized, distant binary is still the same and do not correspond to the magnet.
- Native ON/OFF  P30 ON/OFF, conditional 60 s Mac `--hits-pair`, `m5b` ON and three videos **never-started**. Checks of the new **0** mechanism, the two-failure rule not spent. For the new code, there is no measured feed distribution, speed, turnaround or hit proportions; the number of older options above does not replace its acceptance.
- Prepared a script of three clips in `~/.local/share/gothic-ai/saves/melee/2026-10-27-stage2/magnet/melee-blade-shadow.bench`, without viewing the footage and without launching. Ordinary clips are tuned with sound;  `slowmo 2` recording silence instead of game sound, this clip also requires a choice of recording method.

P30 checkpoint checked without modification: `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`. PR #491 it's not edited or merged; `scripts/ryzen.sh clean` it is now in operation after the merger, but has not been launched.


## Contact magnet – solution from 28 October 2026

The user has allowed assistance inside the previous active window on the frozen plan to **predicted moment of contact**, without delay animation and without changing the window. Three clips are being shot on the same assignment;  `slowmo 2` silence is clearly accepted by the user.

At the beginning of each stroke of a person ON, the current goal within ±60°, its posture / capsules and the line to it are fixed once. A copy of the actual attack pose passes through the active window with half-frame increments MAN. For each possible point of contact, preview takes into account the usual MAN translation of the root and the gradual doverage of this plan. Jolt looks for the blade to move back and forth to the nearest capsule. First, the reachable contact is selected, then the minimum modulus supply is selected. After correcting fallback among the unattainable, a positive period with a non-zero feed is first preferred, then a smaller residual gap after the restriction, with equality - a large partial feed. True intersection at zero time is permissible without help. Therefore, an unattainable contact on the zero frame does not displace the achievable later.

For the selected `T` time, the command is limited `[-min(40 см, 600 см/с × T), +min(120 см, 600 см/с × T)]`. The door is limited `min(30°, 180°/с × T)`. The feed and the turnaround are evenly distributed from start to `T` via one ground CharacterVirtual solve along with the state root. The rotation is applied before calculating the MAN root of the current step. The frame interval is cut off by time; the lost time is not compensated beyond the speed limit. For 120 cm, a minimum of **200 ms** is required, for 40 cm — **66,667 ms**.

After the first physical contact with the body (including an ally, block or slope), the blocking wall/object or the predicted time of the help is no longer available. Passable ground retains the same rule: touch is journaled, but does not break swing or serve. Plan not updated when the target is moving. Additional NPC automatic support suppressed at all permissible strokes, including zero term; the hero's regular auto turn is already off during his attack. With OFF, all these branches are turned off, FightAlgo remains the same in both modes.

`decision.magnet` now it contains `duration_ms`, `predicted_contact_time_ms`, `last_assist_time_ms`, `contact_observed_time_ms`, `stop_reason`, `preview_feasible`, `time_limited` and `peak_yaw_deg_s` in addition to the iconic pitch and its limitations. Last moment of help - end of the integrable interval, contact observation - frame processing time; these are different time stamps. `estimated_moved_cm` the assessment of the contribution of assistance after the CV solveeh `offered_cm` - actually submitted by the team. All replay and requests are included `physics_ms`.


### First check of the contact magnet

Assemblies: Mac `cmake --build Jivat/build --target Gothic2Notr -j2` — **exit 0**, SHA `18ee782dea92f8e1f343e62bbde3f74a41fc23d0aec1e317730e5c377dc2a6bb`; Linux  `gq quick` — **exit 0**, `check-physics`, `check-ragdoll` and ragdoll-save. Linux game SHA `70f1eb8abfb445fa59f7bcd993cd2c819fd72a9026aa03321df84a461e4fc20e`, runner SHA `2a6c610c75914c15f7db6b8a7876cae33d60ed06095f079bbcd114c51dfc8f20`. Log: `/mnt/shared/gothic-ai/melee-2-stage2/contact-magnet-attempt1-build-contracts.log`.

Native ON, former 64 side/side and 30 s – **exit 0** process but acceptance **failed, attempted 1/2**. **26 winnings / 26 defeats / 12 timeouts**, total **1316,201 with** game combat, duels without damage **0**.

| Role of the role | Windows | Windows/s | To the old OFF | Pure misses | Damage/window |
|---|---:|---:|---:|---:|---:|
| Basic | 619 | 0,470293 | 111,55% | 223 / 619 = 36,03% | 12393 / 619 = 20,021 |
| Opponent | 643 | 0,488527 | 149,12% | 221 / 643 = 34,37% | 12664 / 643 = 19,695 |
| Together | 1262 | 0,958820 | 127,98% | 444 / 1262 = 35,18% | 25057 / 1262 = 19,855 |

Violations of feed/speed/angular restrictions, repeat preview, predicted time and observed contact - **0  1262 windows** (for float speed rounding is taken into account: maximum **600,000061 sm**). The frequency of attacks has been restored, but it is not only a lack of damage: the share of misses is higher than 30%, so the conditional run of 60 has not yet been performed.

Of the **444** misses, **105** has a zero-selected term: **11** without preview and **94** with a final positive required feed. For example, a direct hit selects `T=0`, raw **65,56 / 69,81 / 74,45 cm**, feasible=falseand serves **0 cm**. This is fallback at minimum residual clearance, not proven zero tangent. From 330 non-zero queries in **313 (94,85%)** misses received ≥95% command, **259** - estimated ≥90% move. CharacterVirtual does not explain the main amount of loss. Achievable preview was **104/444** misses; the spatial limit affected 162, the temporal limit affected 277, the classes intersected; jumpback — 58.

Artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/contact-magnet-attempt1/`, full statistics `magnet-stats.json`. The other three final sets, Mac pair, `m5b` and video are held to one fallback selection and re-acceptance adjustment. Animations, windows, limits and damages do not change.


###  fallback Correction and Second Verification

Only the candidates comparator has been changed: the achievable contacts retain priority and the previous choice of the minimum submission; among the unattainable, a non-zero-filing final positive term is preferable to an instantaneous request. Next, the residual gap is compared, with equality - the value of the available feed. Confirmed cause: **94** misses with final positive raw and 0 (**43 / 51** by role), median raw **82,93 cm**, range **16,76…224,40 cm**. Zero term with the present intersection has not changed. Other reasons and ranking of achievable contacts were not adjusted.

Final assembly: Mac — **exit 0**, SHA `d4cfb0eb0f07513b8b52b0978c98a482c379c9e432e9fdfa37782035c4103a0c`; Linux `gq cbbe5cd5ef1e` — **exit 0**, `check-physics`, `check-ragdoll` and ragdoll-save passed. Linux game SHA `8dc89013298f229669e54dcd9540967b131b212754f20daf28bdef81e356f600`, runner SHA `ff3832c01c07dba0feece735a8a08d69ce74fd5828076f8c3b2785c63a4f97cc`. Log: `/mnt/shared/gothic-ai/melee-2-stage2/contact-magnet-attempt2-build-contracts.log`. Limits, windows, animations, root, AI and damage didn't change.


The second native ON test on the same 64 sids/sides and 30 s is the **exit 0** process, but acceptance **failed, attempted 2/2**. **24 winnings / 26 defeats / 14 timeouts**, total **1335,368 with**, no damage duels **0**.

| Role of the role | Windows | Windows/s | To the old OFF | Pure misses | Damage/window |
|---|---:|---:|---:|---:|---:|
| Basic | 610 | 0,456803 | 108,35% | 220 / 610 = 36,066% | 12259 / 610 = 20,097 |
| Opponent | 654 | 0,489753 | 149,50% | 229 / 654 = 35,015% | 12582 / 654 = 19,239 |
| Together | 1264 | 0,946556 | 126,34% | 449 / 1264 = 35,522% | 24841 / 1264 = 19,653 |

OFF control for frequency ratios – previously removed **444 / 345 windows over 1053,101 with**, not the new final OFF in this binary. **1264/1264** physical windows are compared to the accepted layers; no damage/contacts with the track. In all eight **0 breach** limits and deadline checks: time/distance filing, feed rate, call-up limit/speed, over-query filing, preview repeat, help after predicted deadline or contact observation. Maximum float speed **600,000061 sm**, rounding is not considered to be exceeding.

### Magnet numbers on the last code

Here is "submitted" - `offered_cm`, command in one CV solve along with the root. Assessment of the contribution of assistance received is given separately; it does not pass for precise separation of motion after a collision. In the rows back, the negative feed module is indicated. Quantiles are counted only among non-zero commands of the corresponding direction.

| Metric | Main (610 windows) | Opponent (654 windows) |
|---|---:|---:|
| Requested ahead: n; min / median / p95 / max, cm | 335; 1,05 / 39,89 / 120 / 120 | 319; 0,064 / 36 / 120 / 120 |
| Served forward: n; min / median / p95 / max, cm | 335; 1,01 / 36 / 120 / 120 | 312; 0,061 / 36 / 120 / 120 |
| Requested back: n; min / median / p95 / max, cm | 17; 0,015 / 13,80 / 34,99 / 40 | 29; 0,535 / 20,65 / 40 / 40 |
| Filed back: n; min / median / p95 / max, cm | 17; 0,015 / 13,80 / 34,99 / 40 | 29; 0,437 / 15,58 / 40 / 40 |
| Evaluation of progress: n; median / max, cm | 334; 35,94 / 116,06 | 311; 35,96 / 116,06 |
| Evaluating backward movement: n; median / max, cm | 13; 6,13 / 18,83 | 21; 14,65 / 24,32 |
| Peak feed speed: p95 / max, cm/s | 600,000061 / 600,000061 | 600,000061 / 600,000061 |
| The door served: min / median / max, ° | −5,147 / −0,036 / +4,949 | −6,940 / −0,042 / +6,593 |
| Peak angular velocity: max, °/s | 122,545 | 109,879 |
| Plan Term: median / p95 / max, MS | 120 / 200 / 359 | 120 / 180 / 359 |
| Raw ≥120 forward | 84 / 610 = 13,77% | 94 / 654 = 14,37% |
|  120 cm | 29 / 610 = 4,75% | 18 / 654 = 2,75% |
| Served exactly 120 cm | 20 / 610 = 3,28% | 18 / 654 = 2,75% |
| Time limit worked | 154 / 610 = 25,25% | 168 / 654 = 25,69% |
| Getting hit with help (filing **or** dope) | 361 / 573 = 63,00% | 388 / 591 = 65,65% |
| Unaided hits | 21 / 37 = 56,76% | 23 / 63 = 36,51% |

Together with 1264 windows: raw ≥120 cm - **178/1264 (14,08%)**,  120 — **47/1264 (3,72%)**, submitted 120 — **38/1264 (3,01%)**. Getting hits with **749/1164 (64,35%)**, without it — **44/100 (44,00%)**.

Comparison of groups with / without it is observational: initial distances and postures differ, this is not a causal assessment of the effect of a magnet.  native ’s initial focus is usually already within 5°, so the full 30° dover limit in these duels was not reached.

### Stopping after second refusal

Attack frequency restored, but misses remain above threshold. V **449** slip-up **105** attainable preview: **344/449 (76,61%)** in the initial picture, they are not covered by the chosen plan and restrictions or do not have any preview. In misses, the median of the required **93,23 / 101,28 cm** feed, the median of the **48 / 36 cm** request, the median of the term **100 / 100 ms**;  100 m limit allows 60 cm. Median of Minimum Physical Gap **14,79 / 22,63 cm**. The projection of the target indentation along the strike line has a median of **0 cm** in both roles this (is not the complete target path); jumpback marked in **31 / 32** misses. This is not due only to less damage and does not give grounds to continue the conditional set of 60 s the.

Precise analysis of 449 errors on the initial preview:

| Class class | Failure |
|---|---:|
| Preview it was possible, but there was no physical contact | 105 |
| No final preview | 10 |
| It is not enough to have a spatial limit | 49 |
| Not enough time for 6 m/s | 156 |
| There is not enough time and space limit | 129 |
| **Totally** | **449** |

After the correction, the number of zero-term misses decreased **105 → 47**, with a final positive raw feed at zero term — **94 → 37**. According to the comparator rule, the remaining candidate is not replaced by the later final candidate with a non-zero filing: therefore, no suitable late candidate has been found. The fix eliminated some of the zero plans, but the overall share of misses didn't improve. In 449, the time limit affects **285**, the space limit affects **178**, both of which are — **129**; classes do not exclude geometrical unattainability. From **393** non-zero queries in **373 (94,91%)** misses received ≥95% command, **318** - estimated ≥90% move. **105** achievable initial preview errors remain a separate undisassembled class; the reasons are not limited to limits. Further assumptions were not verified after the shutdown.

 14 timeouts **391** window and **5563 HP** total damage, median **14 the windows for the 30 fighter with**.  **0** fighters with no attack windows; none 14 both fighters did not stop attacking the last duels 10 s Some large pauses were preserved: 18/28 roles had an interval of ≥10 s, 4/28 — ≥20 s The new frequency and absence of undamaged duels do not confirm the previous cycle of complete abandonment of attack.

After the second failure of the same mechanism, further edits and games are stopped by the user rule.  **192** final duels OFF/P30, conditional 60 s Mac `--hits-pair`, the only new `m5b` ON and three videos. Scripts and numerical assistants are prepared, but there are no new MP4/WAV and timecodes. Previous videos and FPS −4,47% are old code and do not replace current acceptance; slowmo 2 without sound authorised by the user. The fixed `--hits-pair` does not set currentTarget targets and does not cause magnet preview, which is the known limit of its coverage if the test continues.

Second set artifacts: `/mnt/shared/gothic-ai/melee-2-stage2/contact-magnet-attempt2/`, full `magnet-stats.json` and source journals. Models, signs, training, monster attacks, protocol, server, windows, and animations didn’t change. PR #491 it's not edited or merged;  Ryzen cleaning remains after merger.
