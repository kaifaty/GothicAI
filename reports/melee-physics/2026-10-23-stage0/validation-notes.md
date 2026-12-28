# Physical combat: 0 stage - the price of engines and blade

Date: 23 October 2026. All the main tables and recommendations below are calculated by repeat measurements of v2 on the current joint setting after the main merger `ff76c823a1932f17e7dd025f5fa67b68183eefb8`. The choice of hybrid and game limits is left to the user.

**Before the merger main:** 10 chains / 60 Hz - p95 0,560 ms, FPS −1,90%; 2  2×120 — p95 0,712 ms, FPS −1,82% to a faster base; 10  60 Hz – FPS −5,58%, / 2×120 — p95 2,112/2,673 ms (kin/din pelvis); Ryzen blade/blade + motors - 1,759/2,554 ms per tick and 32,744/22,544 solutions/s; maximum error of the 171,19 posture cm RMS 60,87 cm.

## Recommendation on measured budgets

- **10 simultaneous chains of the arm and body with kinematic pelvis on 60 Hz are placed in the budget.** This is the maximum group tested, no more 10 was measured. In the p95 pair control step **0.706 ms**, p95 full call **0.765 ms**, **55.74 FPS**. Loss of FPS **0.63%** to mid-base and **1.08%** to faster; both thresholds (p95 ≤2 ms and loss of FPS ≤5%) met. For dynamic pelvis, there is a full matrix, there is no separate FPS pair confirmation.
- **Two full human rigs with kinematic pelvis pass both thresholds with two steps.** Control: p95 step **0.722 ms**, call **0.736 ms**, **54.89 FPS**, loss of **2.60%** to mid-base/ **3.51%** to faster. This is a budget estimate of the hero and one opponent on two identical NPC-rigs; hero `CharacterVirtual`. Change of before/after bases — -1.87%.
- **Ten full bodies don't go through both budgets at the same time.** On 60 Hz with kinematic pelvis p95 step **1.313 ms**, call **1.363 ms**,  FPS **5.84%** loss to mid-base/ **6.26%** loss to faster. With two steps, the p95 step exceeds 2 ms: **2.104 ms** with kinematic pelvis and **2.378 ms** with dynamic pelvis; the last p95 full call **2.424 ms**.
- **The mandatory two steps are not confirmed.** At 60 Hz, all measured motor modes retain numerical stability and support. For group reaction, the starting point 60 Hz; two steps are permissible for two full bodies at a measured price. In the main matrix, two complete bodies with a kinematic pelvis give 0.437 → 0.911 ms p95, and the average price of ten blade castes is 0.037 → 0.056 ms per quantum. The need for 120 Hz for the accuracy of real impacts requires separate hit checks.
- **For accurate follow-up of the full body of the author's pose, further engine settings are needed.** On the current joints with the normal settings of the reaction to the arrow, the maximum of part error is **169.38 cm**, the maximum of aggregated RMS — **59.38 cm**. The price of two rigs fits into the budget, the quality of holding the pose is not confirmed by this.

## What exactly is included behind the flag

Without `JIVAT_MELEE_BENCH`, the old ways of physics and game behavior are preserved. Flag is not saved in game settings. `fixture` includes only bench commands; `blade`  `blade-motors` connects the sample to two watched participants in the existing arena runner. No damage, block or combo calls from the sample.

Used actual anatomical restrictions, joint friction and binding of the collarbone to the chest from the chest main; cadaver muscle attenuation is kept separate from the permanent motors of the live bench. Human HitZones: 24  NPC, native ragdoll joints and SwingTwist position motors. In `full`, dynamic 23 parts at the kinematic pelvis or all 24 at dynamic. In `chain`, all spinal segments and right collarbone/shoulder/forearm/hand/fingers are active: 8 parts, with dynamic pelvis — 9. The rest of the chain regime kinematic. Motors work constantly, without attenuation of the reaction, do not fall asleep and are drawn to the current author's pose; physical posture is not mixed into the image. The shock pulse is not specifically applied: the constantly active frame is measured, not the form of reaction to a particular impact.

SwingTwist: staffed for reaction to the arrow 6 Hz damping 1, torque limit `partMass * 8` Nm. The dynamic pelvis holds SixDOF position motor to the author's world position 6 Hz, damping 1, force limit `totalMass * 50` H for each axis and moment `totalMass * 10` N·mm; 12 velocity / 10 position iterations override. It's a limited force, not a teleport. The roots of NPC remain in the `CharacterVirtual`.

 `C_ActiveBody` masks: Active parts do not make physical contact with other active or living bodies. Contact with the world/objects remains. So the result doesn't measure the mutual collisions of ten physical puppets in a pile.

Blade - a separate kinematic sensor-body, capsule radius 2 cm, from `ZS_RIGHTHAND` along the local −X weapon. The length of the negative X limit of weapon mesh: 52,5 cm in NPC Mac and 90,2 cm in swords runner. At each step, cast is performed on the HitZones capsules of all foreign bodies and the world, your body is excluded. For rotation, cast is divided into intervals ≤5° with a conservative radius increase covering the arc; this is wider than precise rotational sweep and can give unnecessary contacts. Counters – raw caste contacts, including replays, not unique game hits. They are only stored and recorded after the window.

## Conditions and definition of numbers

MacBook M1 Pro: 10 CPU-cores (8 performance), 32 GiB, macOS 27.0.1; staffed 6 Jolt workers. `RelWithDebInfo`, AppCadence enabled. Customer window requested 800×600, `clock=normal`, 30 wall seconds, no video/screenshots. Thermal and power warnings `pmset` I didn't say. Local models were not launched.

The usual `NEWWORLD.ZEN`, the hero next to the NPC; the same supported `NW_PATH_TO_MONASTERY_08` staff area, `[39174.5156, 4381.84033, 12351.749]` centre cm, normal support ≥0,98. The fixed camera is the same for all group sizes. Existing local resource swaps have not changed: the download log contains 394 textures, 14 materials and the content 1 mesh; ray query=1, GI=0, AA=0. It is a normal game world with current resources, not a synthetic plane and not a render measurement.

Each NPC cycles, stands and executes native Attack (4 s, 12 s cycle, phases shifted between the two NPC). No changes to the author's clips or render. The empty physical base contains 0/1/2/4/10 of the same animated NPC without living-rigs, while stored `CharacterVirtual`; it's not a kinematic body base. In the lines `blade` ten NPC already 240 kinematic parts and ten blades.

`1×60` — one Jolt Update with 1/60; `2×120` — two-way Update by 1/120 one-quantum 1/60 s. Kinematic goals interpolated between the steps.  **full-quantum 1/60 with** is compared to frequencies, not half of its cost:

- **Step mean / p95**:  prepare (including kinematics and castes), Jolt, finish per quanta 1/60 s; from `.steps.csv`. The price of castes does not need to be added again.
- **A challenge p95**: all existing physics challenge of the world with `CharacterVirtual`, can contain 0/1/2 fixed quantum; numerical diagnosis excluded. This is another sample, its p95 does not have to be higher than the p95 step. Both numbers are checked for recommendation.
- **FPS**: all staff/amount `interval_ns` AppCadence. Includes updates to motor targets, rest of the game and numerical diagnostics. The diagnosis of speeds/postures/stop rays is removed after each step, excluded from the physical timer, but not subtracted from the physical timer FPS. Bench telemetry buffered; there is no file record inside the measured window.
- p95 — nearest rank `ceil(0.95*N)-1`, mean — numerical; zero physical calls are included in the call statistics, but do not replace fixed steps.

The main matrix of v2: **44 × 30 with**, 78 059 fixed quanta and 147 568 lines of telemetry. Windows 30.0002–30.0628 s; 1716–1793 window-quanta.  catch-up is limited to two quanta per call and discards excess when delayed; his algorithm hasn't changed.

FPS base-matrix — 53.39–55.44;  CPU background load has changed. For budget conclusions, 7 paired controls with pre- and post-bases were used, without adjusting the linear body price. Driver checks executable `Gothic2Notr` and waits for someone else's game; one game is launched simultaneously. The entire v2 matrix and all controls were successfully completed on a single binary.

## Mac: corporeal

| NPC | Frequency | Step mean, ms | Step p95, ms |  p95 challenge, MS | FPS |
|---:|---|---:|---:|---:|---:|
| 0 | 1×60 | 0.193 | 0.265 | 0.287 | 54.37 |
| 0 | 2×120 | 0.222 | 0.306 | 0.313 | 55.44 |
| 1 | 1×60 | 0.193 | 0.269 | 0.298 | 53.72 |
| 1 | 2×120 | 0.220 | 0.304 | 0.329 | 53.68 |
| 2 | 1×60 | 0.195 | 0.257 | 0.293 | 54.04 |
| 2 | 2×120 | 0.209 | 0.291 | 0.315 | 54.18 |
| 4 | 1×60 | 0.190 | 0.253 | 0.302 | 54.00 |
| 4 | 2×120 | 0.210 | 0.286 | 0.325 | 53.39 |
| 10 | 1×60 | 0.188 | 0.254 | 0.322 | 54.55 |
| 10 | 2×120 | 0.213 | 0.291 | 0.345 | 54.12 |

## Mac: motors

Kin. / Din. – Kinematic / Dynamic Pash. The number of NPC is not equal to the number of parts.

| NPC | Mode | taze | Frequency | Step mean, ms | Step p95, ms |  p95 challenge, MS | FPS |
|---:|---|---|---|---:|---:|---:|---:|
| 1 | All parts | kin. | 1×60 | 0.279 | 0.392 | 0.414 | 53.81 |
| 1 | All parts | kin. | 2×120 | 0.452 | 0.600 | 0.597 | 54.46 |
| 1 | All parts | Din. | 1×60 | 0.285 | 0.391 | 0.418 | 54.57 |
| 1 | All parts | Din. | 2×120 | 0.527 | 0.746 | 0.741 | 53.48 |
| 1 | Hand + body | kin. | 1×60 | 0.260 | 0.382 | 0.410 | 52.59 |
| 1 | Hand + body | kin. | 2×120 | 0.417 | 0.548 | 0.564 | 54.05 |
| 1 | Hand + body | Din. | 1×60 | 0.249 | 0.340 | 0.366 | 55.89 |
| 1 | Hand + body | Din. | 2×120 | 0.419 | 0.533 | 0.539 | 56.40 |
| 2 | All parts | kin. | 1×60 | 0.326 | 0.437 | 0.458 | 56.13 |
| 2 | All parts | kin. | 2×120 | 0.631 | 0.911 | 0.939 | 50.74 |
| 2 | All parts | Din. | 1×60 | 0.348 | 0.490 | 0.517 | 53.89 |
| 2 | All parts | Din. | 2×120 | 0.674 | 1.021 | 1.031 | 50.23 |
| 2 | Hand + body | kin. | 1×60 | 0.288 | 0.418 | 0.473 | 51.67 |
| 2 | Hand + body | kin. | 2×120 | 0.544 | 0.827 | 0.855 | 47.52 |
| 2 | Hand + body | Din. | 1×60 | 0.294 | 0.430 | 0.467 | 52.98 |
| 2 | Hand + body | Din. | 2×120 | 0.475 | 0.643 | 0.653 | 54.30 |
| 4 | All parts | kin. | 1×60 | 0.375 | 0.605 | 0.605 | 54.95 |
| 4 | All parts | kin. | 2×120 | 0.648 | 0.914 | 0.877 | 55.17 |
| 4 | All parts | Din. | 1×60 | 0.415 | 0.591 | 0.589 | 54.97 |
| 4 | All parts | Din. | 2×120 | 0.662 | 0.987 | 0.911 | 57.42 |
| 4 | Hand + body | kin. | 1×60 | 0.311 | 0.434 | 0.476 | 57.11 |
| 4 | Hand + body | kin. | 2×120 | 0.543 | 0.749 | 0.775 | 54.56 |
| 4 | Hand + body | Din. | 1×60 | 0.303 | 0.418 | 0.456 | 56.64 |
| 4 | Hand + body | Din. | 2×120 | 0.571 | 0.768 | 0.789 | 55.29 |
| 10 | All parts | kin. | 1×60 | 0.586 | 1.150 | 1.055 | 55.24 |
| 10 | All parts | kin. | 2×120 | 1.133 | 2.104 | 1.850 | 53.71 |
| 10 | All parts | Din. | 1×60 | 0.627 | 1.195 | 1.057 | 54.32 |
| 10 | All parts | Din. | 2×120 | 1.432 | 2.378 | 2.424 | 52.16 |
| 10 | Hand + body | kin. | 1×60 | 0.502 | 0.751 | 0.839 | 53.01 |
| 10 | Hand + body | kin. | 2×120 | 0.846 | 1.278 | 1.314 | 52.34 |
| 10 | Hand + body | Din. | 1×60 | 0.423 | 0.629 | 0.655 | 55.69 |
| 10 | Hand + body | Din. | 2×120 | 1.024 | 1.667 | 1.670 | 51.95 |

## Mac: sword-lade

All ten rigs are kinematic; the move already includes caste. The caste price includes owner filter, Jolt query, counting results and MoveKinematic sensor body.

| Frequency | Step mean, ms | Step p95, ms |  p95 challenge, MS | Caste mean/quantum, ms | Caste p95/quantum, ms | FPS | caste | Contact bodies | Contact the world |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1×60 | 0.367 | 0.478 | 0.564 | 0.037 | 0.059 | 55.09 | 24285 | 2696 | 0 |
| 2×120 | 0.658 | 0.823 | 0.886 | 0.056 | 0.080 | 56.29 | 40022 | 3801 | 0 |

These are separate blade windows. Joint mode of blade and motors tested in duel Ryzen; the joint FPS of ten ten-blade motor rigs on the Mac was not measured. Quantiles of different windows do not add up; recommendations refer to measured regimes.

##  FPS paired controls on final assembly

A: Ten NPC / 60 Hz. B: two NPC /two steps. The databases are compared within their group. For 5% threshold, a stricter comparison with a faster base is tested.

| Window | Step mean, ms | Step p95, ms |  p95 challenge, MS | FPS |
|---|---:|---:|---:|---:|
| a-base-before | 0.190 | 0.253 | 0.325 | 56.34 |
| a-chain10 | 0.450 | 0.706 | 0.765 | 55.74 |
| a-full10 | 0.793 | 1.313 | 1.363 | 52.82 |
| a-base-after | 0.188 | 0.254 | 0.324 | 55.84 |
| b-base-before | 0.196 | 0.246 | 0.271 | 56.88 |
| b-full2 | 0.522 | 0.722 | 0.736 | 54.89 |
| b-base-after | 0.206 | 0.289 | 0.314 | 55.82 |

A: Average base 56.09 FPS, change after relative to -0.90%; loss chain10 0.63% / full10 5.84%. B:  56.35 FPS average base, change in -1.87%, loss full2 2.60%. To a faster loss base, respectively, 1.08%, 6.26% and 3.51%. All 7 windows are full, 30.0066–30.0150 s, on the same site.

## Numerical stability

In all **51 window** (44 matrix + 7 controls) finite failures **0**, reference rays skips **0**, overflow **0**, incomplete **0**. Numbers of parts and steps coincide with the task; error events  **0** bench, court is the same. Total 90 533 fixed quanta and 171 251 lines telemetry. Comparison of quarters of windows showed no unlimited speed growth or posture error; visual evaluation was not performed.

Speeds - maximum in parts / steps / window, cm / s and rad / s. RMS — maximum in time of weighted average quadratic error of the world origins of all active parts of all NPC. Max pose — maximum error of the active part, see. Foot drop — deviation of the lower bound of AABB FOOT/TOE downward from the animation target; penetration — how far below the surface is found, cm. The last three lines are paired controls.

| NPC | Mode | taze | Frequency | v max, sm | ω max, rad/s | RMS max, cm | Pose max, cm | Foot drop max, cm | Foot penetration max, cm |
|---:|---|---|---|---:|---:|---:|---:|---:|---:|
| 1 | All parts | kin. | 1×60 | 778.53 | 17.50 | 49.04 | 115.75 | 6.73 | 2.04 |
| 1 | All parts | kin. | 2×120 | 792.58 | 17.93 | 50.06 | 116.74 | 6.64 | 1.62 |
| 1 | All parts | Din. | 1×60 | 604.56 | 14.59 | 53.65 | 124.93 | 5.67 | 2.15 |
| 1 | All parts | Din. | 2×120 | 601.01 | 13.96 | 53.17 | 126.13 | 5.29 | 2.03 |
| 1 | Hand + body | kin. | 1×60 | 652.95 | 12.79 | 51.58 | 103.04 | 0.00 | 8.30 |
| 1 | Hand + body | kin. | 2×120 | 668.19 | 14.25 | 52.18 | 104.95 | 1.96 | 8.44 |
| 1 | Hand + body | Din. | 1×60 | 619.82 | 10.01 | 51.62 | 99.08 | 0.00 | 8.43 |
| 1 | Hand + body | Din. | 2×120 | 656.04 | 11.48 | 54.84 | 107.20 | 1.98 | 8.32 |
| 2 | All parts | kin. | 1×60 | 960.23 | 18.95 | 46.25 | 139.22 | 14.12 | 2.38 |
| 2 | All parts | kin. | 2×120 | 1088.52 | 31.89 | 46.50 | 141.43 | 14.98 | 2.36 |
| 2 | All parts | Din. | 1×60 | 786.09 | 16.75 | 58.16 | 166.40 | 16.40 | 2.83 |
| 2 | All parts | Din. | 2×120 | 866.28 | 26.20 | 58.24 | 168.93 | 17.27 | 2.50 |
| 2 | Hand + body | kin. | 1×60 | 734.00 | 27.98 | 54.18 | 141.82 | 0.00 | 14.12 |
| 2 | Hand + body | kin. | 2×120 | 814.83 | 37.45 | 54.60 | 144.25 | 3.55 | 11.14 |
| 2 | Hand + body | Din. | 1×60 | 657.01 | 17.30 | 57.88 | 154.68 | 0.00 | 14.03 |
| 2 | Hand + body | Din. | 2×120 | 680.68 | 18.43 | 59.38 | 155.60 | 2.33 | 14.11 |
| 4 | All parts | kin. | 1×60 | 958.71 | 21.71 | 43.35 | 138.48 | 15.28 | 2.40 |
| 4 | All parts | kin. | 2×120 | 1014.25 | 23.04 | 42.73 | 140.85 | 13.72 | 2.35 |
| 4 | All parts | Din. | 1×60 | 795.55 | 20.01 | 50.90 | 168.28 | 19.21 | 2.79 |
| 4 | All parts | Din. | 2×120 | 859.74 | 22.32 | 50.34 | 167.39 | 20.16 | 2.50 |
| 4 | Hand + body | kin. | 1×60 | 707.26 | 29.65 | 47.10 | 141.10 | 0.00 | 15.48 |
| 4 | Hand + body | kin. | 2×120 | 801.07 | 34.09 | 47.10 | 143.22 | 4.49 | 15.15 |
| 4 | Hand + body | Din. | 1×60 | 661.51 | 17.43 | 51.02 | 154.05 | 0.00 | 15.44 |
| 4 | Hand + body | Din. | 2×120 | 722.08 | 18.58 | 52.83 | 154.60 | 3.47 | 15.44 |
| 10 | All parts | kin. | 1×60 | 960.97 | 22.30 | 41.99 | 138.66 | 33.49 | 2.94 |
| 10 | All parts | kin. | 2×120 | 1010.27 | 25.96 | 42.09 | 144.85 | 26.58 | 2.63 |
| 10 | All parts | Din. | 1×60 | 797.20 | 27.93 | 52.57 | 169.38 | 23.49 | 2.78 |
| 10 | All parts | Din. | 2×120 | 863.94 | 23.11 | 52.66 | 168.75 | 18.10 | 2.52 |
| 10 | Hand + body | kin. | 1×60 | 794.61 | 37.18 | 48.83 | 141.60 | 0.00 | 16.30 |
| 10 | Hand + body | kin. | 2×120 | 824.96 | 32.31 | 49.19 | 143.68 | 5.31 | 15.26 |
| 10 | Hand + body | Din. | 1×60 | 690.51 | 17.64 | 51.24 | 155.02 | 0.00 | 15.10 |
| 10 | Hand + body | Din. | 2×120 | 775.34 | 19.68 | 53.21 | 155.52 | 4.52 | 15.18 |
| 10 | Hand + body (a-chain10) | kin. | 1×60 | 702.16 | 26.47 | 48.48 | 140.49 | 0.00 | 16.48 |
| 10 | All parts (a-full10) | kin. | 1×60 | 957.38 | 21.48 | 42.78 | 139.50 | 27.88 | 2.54 |
| 2 | All parts (b-full2) | kin. | 2×120 | 1008.45 | 22.36 | 45.70 | 142.71 | 14.62 | 2.35 |

Maximums of all windows: speed 1088.52 cm / s, angular speed 37.45 rad / s, error of part 169.38 cm, aggregated RMS 59.38 cm. Full dynamic legs maintained support: maximum AABB penetration 2.94 cm; lag behind the raised animation target - 33.49 cm. In the chains of the legs kinematic: penetration to 16.48 cm is comparable to purely kinematic blade mode (16.62 cm), so this indicator does not mean dynamic foot failure.

The check is limited to 30 windows with no specially applied shock pulse, inclined support and physical contact of live rigs with each other. The accuracy of the author’s pose and real hits requires a separate stage. Headless- Ryzen does not retain these numerical stability metrics; they use the Mac matrix of the same setting.

## Ryzen: deterministic duel with unchanged P30

Ryzen 3950X, 30 GiB, Linux; render and GPU turned off. Own copy of `~/gothic-ai/melee-0/source` source, assembly `~/gothic-ai/melee-0/build`. Jolt flow-driven (`JIVAT_PHYSICS_THREADS=0`), native workers serial; collector `workers=1`, `envs_per_worker=1`, Torch intra-op 1. Affinity  `2-15,18-31` queues, `0,1,16,17` body reserve excluded.  2 threads means queue reserve, CPU quota not asked.

Existing LeanRunner/LeanEnv and `body_rl_collect.py`, frozen checkpoint, greedy `temperature=0`, sampling seed 1, four seed 100000–100003 duels per variant, timeout 30000 ms. No changes to P30, model or service. Tick  30 Hz games (33/33/34 ms); fixed physics 60 Hz, both blade variants make two 1/120 steps with per quantum. `blade-motors`: two rigs on 24 part, on 23 dynamic, pelvis kinematic, two sensor blades. In `blade` parts kinematic.

Speed of decisions – the number of policy decisions / wall time rollout; tick time - rollout wall /number native ticks. Start, fork/reset and warm-up are excluded from these two numbers. In all three variants: **4 duels, 74 solutions, 1285 tics, 0 fallback**.

| Variant | Decisions/c rollout | Mean tick with P30, ms | Wall rollout, with | Mean native tic without P30 call, ms |
|---|---:|---:|---:|---:|
| Base frozen-prefix | 34.782 | 1.656 | 2.127540 | 1.180 |
| Blade | 33.073 | 1.741 | 2.237497 | 1.304 |
| Blade + motors of both bodies | 21.384 | 2.693 | 3.460527 | 2.130 |

Motors over the blade added **0.952 ms/tick (+54.66%)**; throughput decisions have declined **35.34%**. For the last column, separate four native duels per variant are performed (1817 ticks each); they don't mix with P30-rollout. Total 24 duels completed, exit 0.  arena/watch state is the same between variants; the arena's own observation subscription may be retained.

All four P30 duels paired up with action, masks, game decision times, HP of both sides, outcomes, decision numbers and tics. Normalized observations differ in columns 49/51/93/95/97/99/101/103 (yaw/distance/relative position/speed), maximum on 0,20354 for the blade and 0,20186 motor-driven. Complete beat identity of physical states is not claimed. The blade does not damage, the counters are not used by politics.

## Reproduction and stored data

Sources of all repeated measurements: commit `ff76c823a1932f17e7dd025f5fa67b68183eefb8`, including main `0688bbe125e44a894d95f6b47dd6df7956eb7cb5`. Current anatomical limitations, friction and binding of the collarbone are used. All 44 strings of Mac and 7 controls are shot on a single binary; changes after measurements affect only the report.

SHA-256:

- Mac, matrix: `7a515eded345fb585da23c3a0709cd09f88fc51c9a31bea52312d3b56b2326f8`.
- Linux runner v2: `e40fc6c5b101b8bd3c08554237be6cdcce110a59e1de27e3a7fbddb5c1ce94d2`.
- Unchanged P30 checkpoint: `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`.

Mac root worktree:

```sh
cmake -S Jivat -B Jivat/build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DJIVAT_ENABLE_APP_CADENCE=ON
cmake --build Jivat/build --target Gothic2Notr check-physics check-ragdoll -j 4
BENCH_HOST=local python3 scripts/melee_physics_bench.py .bench/melee-stage0-reproduce
# Single case; use a fresh output directory:
BENCH_HOST=local python3 scripts/melee_physics_bench.py .bench/melee-stage0-single \
  --case 2:full:kinematic:2
```

Driver's transmitting `NO_BUILD=1`, `GOTHIC_AI=0`, `WORLD=NEWWORLD.ZEN`, `JIVAT_MELEE_BENCH=fixture`; scripture — [`melee-physics.bench`](../../../scripts/bench/melee-physics.bench). For paired windows, separate new directories for repeating databases are needed. Driver waiting for free Mac-game, does not complete other people's processes.

Ryzen was allowed through `scripts/gq`: build **b617098715a7**, `quick --threads 8 --mem 8G --max 40m`; measurement **f8b89d19e055**, `quiet --threads 2 --mem 4G --display-exclusive --max 20m`. Both exit 0. The machine had one duel at a time, all three window slots were exclusively occupied. Assembling GNU C++ 15.2.0, Ninja, C++20, RelWithDebInfo `-O2 -g -DNDEBUG`, target `gothic-body-runner`, `JIVAT_JOLT_X86=x86-64-v3`, single precision, deterministic ON, FMADD/IPO OFF, Vulkan SDK 1.4.341.0 of total read-only toolchain.

The command inside the allowed quiet-job (paths - existing training fixture):

```sh
task_root="$HOME/gothic-ai/melee-0"
reference="$HOME/gothic-ai/body-baseline/runs/melee-reference-stage1-v4"
PYTHONPATH="$task_root/source/body-service/src:$task_root/source/scripts" \
DISPLAY= WAYLAND_DISPLAY= GOTHIC_AI=0 JIVAT_TEXTURES= \
VK_DRIVER_FILES=/nonexistent/no-vulkan.json VK_ICD_FILENAMES=/nonexistent/no-vulkan.json \
"$HOME/gothic-ai/body/.venv/bin/python" "$task_root/source/scripts/body_sim_bench.py" \
  --runner "$task_root/build/jivat/gothic-body-runner" \
  --assets "$HOME/gothic-ai/body-baseline/assets" \
  --save "$reference/run/save_slot_1.sav" --reference "$reference" \
  --scenario "$task_root/source/scripts/bench/body-arena.bench" \
  --checkpoint "$HOME/gothic-ai/body/models/p30/best.pt" \
  --output /mnt/shared/gothic-ai/melee-0-stage0/reproduce \
  --episodes 4 --seed 100000 --timeout-ms 30000 \
  --variants frozen-prefix,melee-blade,melee-blade-motors
```

Raw data Mac: `.bench/melee-stage0-current-matrix`, `.bench/melee-stage0-current-controls`; checksum-verified copy of 420 files / 20 796 363 byte – `/mnt/shared/gothic-ai/melee-0-stage0/mac-2026-10-23-v2`, discrepancies 0.  runner v2 — `/mnt/shared/gothic-ai/melee-0-stage0/2026-10-23-v2` (`bench.json`, policy episodes and logs); localization — `.bench/melee-stage0-ryzen-bench-v2.json`. Artifacts of build, weight and video are not added to git.

## Checks and boundaries PR

- On this version of the engine previously successfully assembled `Gothic2Notr`, `check-physics`, `check-ragdoll` and ragdoll-save contracts; exit 0, journal `.bench/melee-stage0-merge-build.log`. After that, the engine and bench code did not change.
- Repeated matrix v2: 44 string and 7 controls, all windows ≥30 s;  finite/floor/overflow/complete checks, number of parts and substeps passed. Old smoke windows in tables are not mixed.
- Ryzen v2: build `b617098715a7` and quiet bench `f8b89d19e055`, exit 0; 24 duel, fallback 0.
- When updating the document, only saved ones are used CSV/JSON; new assemblies, tests and runs were not started. Full pytest, UI/e2e regression and live LLM runs were not required.

After the change in the joints in main reshooted all the main tables and recalculated budget conclusions.  PR changes relative to main — benchmark hooks/timers of physics and NPC, bench script/driver, variants of existing `body_sim_bench.py` and documentation. Damage, game hits, combos, block, `commitDamage`/`takeDamage`, P30, `CharacterVirtual`, protocol, server, render and author animations did not change. When merging, the joint settings and the muscles of the corpse are preserved from the main. Recommendations remain the user’s decision.

After the PR merger, you need to run `scripts/ryzen.sh clean` from that worktree and only delete your own temporary folder `~/gothic-ai/melee-0`;  NAS raw data is retained.
