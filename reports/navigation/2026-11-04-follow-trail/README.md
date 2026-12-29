# Follow-up of the object

2026-11-04.  follow carrots now follow the trail of NPC, not the straight line to it;  follow teacher always runs.

Summary:

- **v5 without retraining, final rules (after review, `main` after merger, one runner):**  44,4% vs. 45,1% with a straight line  5 m – 38,1% vs. 38,0% contacts vs. 3547 contacts 4450. Pairs along the routes: −1,4 ± 2,2 p.p +0,8 ± 2,7 p.p., −8,9 ± 3,4 contact per episode. Before the revision edits, there was +3,5 ± 1,7 pp of the band: the winnings in the strip were eaten by the "loss" chain (section "Review Editing"), fewer contacts remained.
- **v5 lively 03-follow-hero** — three-way seed spread more than difference: strip 34,8% against 40,9%contacts 79 against 105.
- **The teacher with the trail is unqualified:** on validation 77,9% at the threshold 80%; former teacher — 80,2%. Both attempts rest on the memory teacher's long-standing deadlock of "no starter cell," not the trail.

## Discussion

**How other projects do it.**

- **Games.** The companion goes directly to the player while it sees him. When the player has disappeared, the companion goes through the "bread crumbs" – points that the player left behind ([case jacket Unity](https://assetstore.unity.com/packages/slug/18364)). Once the player is seen again, the companion is directly moving again.
  - Traps: The exact trail is too strict and repeats every zigzag of the player ([forum Godot](https://forum.godotengine.org/t/rpg-breadcrumb-style-party-following/141551)); the hard track is expensive in calculations ([FlowLab](https://community.flowlab.io/t/simplest-pathfinding-player-follow-enemy-chase-ai/43083)).
  - The point of succession is placed with a shift behind the player ([Advanced Companion AI](https://labgames-studio.gitbook.io/advanced-companion-ai-documentation/documentation/included-follow-modes)). The path is not counted on every frame ([forum Construct](https://www.construct.net/en/forum/construct-2/how-do-i-18/path-findingfollow-sprite-123590)).
- **Robots that follow humans.** The main problem is the loss of a goal around the corner or an obstacle ([SciTePress, 2005](https://scitepress.org/Papers/2005/11861/pdf/index.html)). What's being done about it:
  - looking for the last known point;
  - predict a corner turn in the history of the path ([Applied Sciences, 2021](https://mdpi.com/2076-3417/11/9/4165));
  - switch between "goal trajectory" and "search" ([patent USPTO](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/12093054));
  - search through map-built ([RPF-Search](https://arxiv.org/html/2503.02188v2)).

  The path itself is usually tracked according to the pure pursuit rule: the robot travels to a point on the path that lies at a given distance forward. The further away that point, the more the robot cuts corners; the closer it gets, the more it rocks.

**Like we did** (`guidanceFor` in [`navdemos.cpp`](../../../Jivat/common/navdemos.cpp)):

- the follow carrot stood straight from NPC to the object, 2,5 m to the object;
- memory teacher ([`navmemoryteacher.cpp`](../../../Jivat/common/navmemoryteacher.cpp)) built to this point A* by near/far-card. The wall blocks the path only if the teacher has already seen it, and the unknown cell is 4 (). So around the corner, the plan stretched straight through the house;
- the teacher chose the pace by the observed movement of the goal: running further than 4 m, step closer to 3 m;
- lively 03-follow-hero teacher held the strip 2–5 m 28,3% horizon ([kit](../2026-10-30-live-suite/README.md)).  v5 and HD also had 105 and 82 contact for 3 run  41% band and 55% ([pace-v5](../2026-11-04-pace-v5/README.md)).

**What Engines and Tools Can Do** (coded):

- **ray.** `DynamicWorld::navigationRay` — same ray as the eye ([`navigationeye.cpp`](../../../Jivat/common/game/navigationeye.cpp)). He sees the world, static and moving objects, NPC rigs and water, and does not see his own rig;
- **near-map** — 64×64 cells on 25 cm in the axes of the (body right = (−f.z, 0, f.x)). When reading, the turn transfers the cells pointwise, so on diagonals some of the cells are empty. The rule "every cell under the line is seen free" is not valid;
- **carrot** ([`knownroads.cpp`](../../../Jivat/common/game/knownroads.cpp)): preventing 6 m along the broken, progress does not decrease. It is not touched; it is changed by a parallel task nav-carrot;
- **gaps.** There is no field of view (cone) – it is one ray without a sector. It is impossible to know by the beam whose ring is touched, so getting into NPC no further than 80 cm from the object body is considered to be "seeing the object".

## Rules

 [`common/game/followtrail.*`](../../../Jivat/common/game/followtrail.h) module – pure geometry, without access to the world. The test bench in `guidanceFor` gives a beam of visibility and transmits the module the same near card that the student sees. There are no new network inputs, only carrots change.

1. **Vision** — one `navigationRay` beam from the eyes of the next (`navigationEyePose`) to the body of the object (legs + 100 cm). The object is visible if the beam did not hit or hit the NPC rig no further than 80 cm from this point.
2. **Track.** A point is added when an object is visible and moved ≥25 cm from the last point. Until the object is visible, the last point seen remains the end of the trail. Memory is short: ≤40 m of track is stored. Progress is the projection of the next on the broken, it does not decrease; points passed are forgotten.
3. **Carrots**, rule-of-order:
   - **hold** — next closer to 2,5 m to the object: carrot where it stands;
   - **direct** — a point in a line beyond 2,5 m to the object if the near card sees the passage to it free;
   - **loss** — no trace (object not yet visible) or the next one has reached the last point seen and the object never sees; the mode is maintained until the object appears again. The direction of a hidden object is **companion**: it knows where the object is, but it doesn’t see it. The carrot of loss never crosses the static hazard seen (as with trail rollback, the unknown cell does not close the path):
     - **unseen** — a straight point 2,5 m to the object, if the path to it is not closed; if the object has never been seen and the path is closed – by ear: the direction to the object is turned in steps along 15° in both directions to 90°, the first unclosed point in 6 m is taken; if everything is closed, straight, shortened to the wall;
     - **heading** — otherwise the continuation of the last direction of movement of the object seen at 6 m from the last point seen, if the path is not closed and the point is not closer to 2,5 m to the object;
     - **last_seen** — otherwise last-seen;
   - **line** — the same straight point if there is no point in 2,5 m ahead of the track: the object is approaching or has not yet moved away to 2,5 m;
   - **cut** — the far point of the trail after the advance, if the near card sees the passage to it free;
   - **trail** — point in 6 m along the trace from the projection. If the near card has already seen a static hazard between the next and this point, the carrot moves back down the trail to the nearest point without it, but no closer to 1 m to the next.

   No carrot of trail or cut is closer to a 2,5 m object. The far edge is the first point ahead of progress, where the trail enters the 2,5 m circle around the object: the trail loop near the object breaks off the suitable site before the end. In case of rounding, the last insurance is the last one - such a carrot is replaced by a direct one (`line`).
4. **Passage clear**, if for every 12,5 cm of path within the radius of 20 cm there is at least one free cell seen and there is no observed static danger: wall, ledge, cliff or water. Familiar cells (`familiar`) are not considered free. First 25 cm under feet not checked. Outside of the near card, nothing is seen. For the rollback of the carrot **trail** enough absence of the seen static danger: unknown cell path does not close.

   The mobile (people and their own traces of the object, which the memory remembers as mobile) choice of carrots does not block: it is bypassed by the teacher’s planner, who has his own rigid prohibition on mobile. In the first attempt, the mobile blocked, and this was a mistake - see "Living place".
5. **Tempo.**  follow teacher always runs: v3 and v2 put `walk=0` on after their decision. Politics runs through imposed run pace as before.
6. **Comparison.** `navdemos follow-guidance line` returns the previous straight carrot and the teacher's previous pace to measure "to" on the same binary. Default — `trail`.

Student gets carrots through former fields (`carrot_direction`, `carrot_distance`, `beyond_known=0`). The module checks [contract](../../../Jivat/tests/followtrail_contract.cpp) `gothic-followtrail-contract` (`check-followtrail`):

- the object goes around the wall and hides behind it; the next one is on the trail without a line of sight, and none of his carrots crosses the wall;
- invisible positions do not fall behind;
- without memory, a carrot is a point of preemption along the trail, not a straight line;
- the cut is taken only if the path is visible free, and the holes of the turn do not interfere with it;
- traces of the object marked movable, do not pull the carrot to the legs, and the wall seen on the corner takes it back along the trail no closer than 1 m and without crossing the wall;
- "lost at the end of the" track holds until a new look. The carrot of loss does not cross the wall seen. Case of the review: wall x = 400…600, z = 100…120, next in (480, 0, 0), last seen point (500, 0, 0), object hidden in the (500, 0, 1500). The carrot goes in the last direction, and if it is closed, it goes to the last point seen. Without a wall, as before, direct "to hear";
- two loops of the trail from the review, F2 and F8: the carrot stops at the first entry of the trail into the circle 2,5 m and does not come closer to the object;
- short memory and pass-through checked.

## Follow validation: before and after

102  `follow_below_gate` from validation (`/mnt/shared/gothic-ai/nav-demos-v5/manifest.json`), action seed 18102027, CV, 240.  `follow-687632923ed6c185` production rejected by previous selection. Base `032e902aee6f…`.

- **"Do"** — direct carrot (`follow-guidance line`) with the same pace of the teacher.
- **"After"** — trail; teacher always runs.
- **Attempt 1** — trail-book. **Attempt 2** — after correcting the rollback (movable does not block, rollback is not closer than 1)m, see "Living place".
- **v5** — `/mnt/shared/gothic-ai/nav-pace-v5/run/policy.navbc` without retraining, imposed run pace, sampling softmax.

Shares - the time after the first convergence (≤5 m), folded by episodes. Contacts are the fronts of native CV contact between decisions over the entire run. "≥80%"are episodes where the band is not below the threshold of the previous qualification of the teacher.

| Configuration | Episodes | With convergence | ≥80% striped | The 2–5 m band | Further 5 m | Closer 2 m | Contacts | Contacts per minute | Object visible |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| teacher, direct (as it was) | 102 | 96 | 69 | 80,2% | 14,7% | 5,1% | 344 | 0,86 | 78,2% |
| teacher, trail, attempt 1 | 102 | 97 | 66 | 79,6% | 16,2% | 4,1% | 460 | 1,15 | 82,2% |
| teacher, trail, attempt 2 | 102 | 97 | 60 | **77,9%** | 17,0% | 5,1% | 524 | 1,31 | 81,4% |
| v5, straight | 102 | 101 | 1 | 45,2% | 38,0% | 16,8% | 4449 | 11,05 | 65,8% |
| v5, trail 1 | 102 | 99 | 0 | 48,4% | 33,5% | 18,1% | 3311 | 8,26 | 73,1% |
| v5, trail 2 | 102 | 99 | 1 | **48,9%** | **33,2%** | 17,8% | **3460** | 8,62 | 71,9% |

Differences between routes (average ± SE; convergence routes in both configurations, for contacts - all):

| | Strip, p. | Further 5 m, p.p. | Contacts for the episode |
|---|---:|---:|---:|
| teacher: 2 attempt - direct | −1,2 ± 2,9 (93) | +1,3 ± 2,7 (93) | +1,76 ± 0,55 (102) |
| teacher: Attempting 2 - Attempting to 1 | −1,7 ± 1,6 (97) | +0,8 ± 1,6 (97) | +0,63 ± 0,30 (102) |
| v5:  2 attempt - direct | **+3,5 ± 1,7** (99) | **−4,4 ± 2,1** (99) | **−9,70 ± 2,47** (102) |
| v5:  2 attempt - an attempt to 1 | +0,7 ± 1,6 (99) | −0,4 ± 1,9 (99) | +1,46 ± 1,65 (102) |

Footprint carrot sources, 2 (attempt share of solutions):

| | hold | direct | cut | trail | line | unseen |
|---|---:|---:|---:|---:|---:|---:|
| teacher | 34,1% | 41,8% | 1,5% | 11,4% | 3,8% | 7,4% |
| v5 | 25,9% | 39,7% | 4,6% | 12,4% | 8,9% | 8,5% |

Binary runner:

- `a7f3e6aaf21b` — direct (teacher and v5) and v5 with a trace in an attempt 1;
- `7c8698e01958` — teacher with a track in an attempt 1 (two versions of the engine earlier, the difference is only the diagnostic fields of the track and the test bench switches; rechecking two routes on the newer engine yielded the same shares to the last sign: 0,6299 and 0,3354);
- `3b7e3dc383ff` — try 2.

The direct carrot code between these versions has not changed.

 gq applications, seconds:

| Run | Teacher | v5 |
|---|---:|---:|
| straight | 5224 | 5503 |
| trail 1 | 4987 | 89 episodes before the test bench failure (below) + 13 episodes per 1809 s |
| trail 2 | 4979 | 5000 |

## Living place 03-follow-hero

Frozen Live Dial (`/mnt/shared/gothic-ai/nav-live/baseline/extension/943431e2590c-a2964efaf4f4/suite.json`): VLK_497_BUERGERIN follows hero through market and streets. The hero goes in step 100 cm / s with pauses 2 s, horizon 180 s Seed 18102027–18102029, CV, window.  `Gothic2Notr` game is from the same build as runner: `1c48a5cf9a45` (direct and attempt 1), `3046836637f5` (attempt 2). Base `032e902aee6f…`.

The teacher is enrolled in all three seednot just the first one, as in the pace-v5. Approximation is from the first decision, so the shares after convergence coincide with the band for the entire horizon to 0,1 p. Contacts are the fronts of the native contact CV, they coincide with `obstacle_contacts` from the `summary.json`.

| Configuration | The 2–5 m band | Further 5 m | Closer 2 m | Contacts (3 seed) | Object visible |
|---|---:|---:|---:|---:|---:|
| teacher, direct (as it was) | 48,2% | 50,2% | 1,5% | 61 | 69,1% |
| teacher, trail, attempt 1 | 19,7% | 79,7% | 0,5% | 16 | 44,3% |
| teacher, trail, attempt 2 | 22,5% | 76,9% | 0,5% | 18 | 41,6% |
| v5, straight | 40,9% | 47,9% | 11,2% | 105 | 65,8% |
| v5, trail 1 | 43,6% | 48,1% | 8,3% | 79 | 78,6% |
| v5, trail 2 | 34,8% | 56,0% | 9,2% | 79 | 70,5% |

By seed, band 2–5 m/farther 5 m/pins:

| Configuration | 18102027 | 18102028 | 18102029 |
|---|---|---|---|
| teacher, straight | 41,7% / 56,8% / 26 | 49,8% / 48,7% / 18 | 53,2% / 45,2% / 17 |
| teacher, trail, attempt 1 | 20,3% / 79,2% / 4 | 18,6% / 80,8% / 8 | 20,3% / 79,2% / 4 |
| teacher, trail, attempt 2 | 22,5% / 76,9% / 6 | 22,5% / 76,9% / 6 | 22,5% / 76,9% / 6 |
| v5, straight | 39,7% / 53,9% / 63 | 55,8% / 24,6% / 23 | 27,3% / 65,3% / 19 |
| v5, trail 1 | 59,2% / 29,8% / 23 | 46,7% / 46,0% / 33 | 24,7% / 68,5% / 23 |
| v5, trail 2 | 48,2% / 40,8% / 23 | 52,3% / 32,0% / 33 | 4,1% / 95,2% / 23 |

The video, top view and timeline of each recording lie in the `/mnt/shared/gothic-ai/nav-follow-trail/live/{line,trail-attempt1,trail}/{teacher,v5}/seed-*/` (`source.mp4`, `topdown.mp4`, `timeline.png`). Briefings — `live/{line,trail-attempt1,trail}-summary.json`.  1 attempts indicate the `directory` path is the same name `live/trail/`.

**Discussion of the attempt 1.**  `live-decisions.jsonl` (Teacher, seed 18102027): in 934 solutions from 1800 (52%) the teacher stands object is further than 5 m, and the carrot is closer than 50 cm.

Reason: The Rule of Recoil. Checking "no seen danger" took into account the mobile, and the memory marks mobile and the crowd of the market, and the hero along his trail. Each segment to the points of the trail was "closed", and the rollback reached the nearest point in 25–50 cm. The memory teacher with a moving target and a carrot closer to 50 cm stands still - so he keeps the distance for 2,5 m to the object. Correction in 2 attempt: mobile carrot selection does not block, rollback does not bring it closer to 1 m.

**Discussion of the attempt 2.** Same seed: teacher costs 1291 solution, object further 5 m, carrot `trail` in 3–21 m. All of these solutions are `start_not_found` (1296 per episode), a longstanding memory teacher deadlock described below.  v5 seed 18102029 band 4,1%: the model lagged behind from the beginning and did not catch up with the hero. Video — `live/trail/v5/seed-18102029/`.

## Teacher: Why not 80%

The decisive contribution is the memory teacher's long-standing deadlock, not the carrot. The teacher stands until the end of the episode if he does not find the starting cell (`start_not_found`): the memory has marked the cells under or around the body as a wall or cliff, and in 125 cm there is no free cell with a clean segment.

| Teacher on the validation | Episodes from >200 decision-making `start_not_found` | The stripes in them | The rest of us | The other lanes | ≥80% amongst others |
|---|---:|---:|---:|---:|---:|
| straight as it was | 13 | 16,4% | 89 | 85,9% | 69 |
| trail 1 | 10 | 20,9% | 92 | 83,9% | 66 |
| trail 2 | 12 | 30,1% | 90 | 82,5% | 59 |

Which episodes get stuck changes from configuration to configuration. There is a stuck and the former teacher, and with a direct carrot. In the second attempt, it holds the 72% teacher's decision.

**How to sort it out.** First, they took the five worst episodes of 1 attempts and shot frame-by-frame tracks: position, carrot, source, cells under the body, start status. Carrot and pace were changed separately (`navdemos follow-run on|off`):

| Route | straight, your pace | footprint | straight-line | track + run |
|---|---|---|---|---|
| `follow-05959f69` | 0,95 | 0,91 | no convergence; `snf` 2259 | no convergence; `snf` 2259 |
| `follow-05fb207a` | 0,98 | 0,98 | 0,80 | 0,63 |
| `follow-0a83609b` | 0,96 | 0,96 | 0,91 | 0,34; `snf` 1418 |
| `follow-10b1e160` | 0,76 | 0,70 | 0,16; `snf` 2311 | 0,16; `snf` 2311 |
| `follow-1f37006f` | 0,12; `snf` 1958 | 0,10; `snf` 1957 | 0,10; `snf` 1464 | 0,10; `snf` 1951 |

Numbers – the proportion of time in the band after convergence; `snf` — solution without a starter cell.

**What the tracks showed:**

- **Where it's stuck.** On these five tracks at the same pace is not worse than the straight line, and with running the teacher gets stuck in the same places at both carrots. On `follow-05959f69` (12,7–14,1 s), he exited the occupied start cage with a streak on the run. The former teacher in this branch and in the exit from the stuck himself goes to the step (`out.walk=true`). The body entered the cells with `wall` 254–255 and `drop` 254–255 and remained there on 2259 solutions.
- **The "movable" hypothesis was not confirmed.** We checked whether the teacher does not interfere with his own traces of the object, marked with memory as mobile. Under the body in moments of getting stuck - only static `wall` and `drop`.
- **The sample was shifted**: five routes were taken from the worst episodes of the track with running. On all 102 routes, the former teacher is also stuck (table above).
- **A diagnosis that didn’t help:** running everywhere except for the two branches where the teacher walks himself, on the first 41 route gave 68,8% vs. 75,3% at the run and 79,1% at the former teacher; remote.

**Conclusion: neither constant running nor trail in itself is the cause.** Stuckness is a memory teacher defect that beats around 10% episodes of follow in any configuration; in a live place, it provokes a trail. To keep the teacher stable ≥80%, you need a way out "of the no start". This is a general memory teacher (`NavMemoryTeacher::decide`) edit, and it changes the behavior of the teacher in all families. Two attempts of the rules of the trail did not qualify, the third round of the selection did not begin.

**Failure of the test bench during measurement.** Two applications simultaneously recreated a common reference to the base (`ln -sfn` is not atomized), and the v5 running with a trace (1 attempt) for a moment disappeared the database file. The launcher is corrected: each stage has its own link. Run continued with 89 pre-ordered episodes.

## Editing the audit

The review found two defects of the carrot and four in the launcher.

**Carrots.**

1. **Loss at the end of the trail went through the wall seen** (F1/F7). The `unseen` branch returned a straight line to a hidden object, even when the near card saw the wall in that segment. Now, the direction to the hidden object is the companion's ear, but the loss carrot never crosses the static hazard seen. Order: Direct if not closed (`unseen`); continuation of the last observed direction of the object at 6 m from the last seen point (`heading`); otherwise (`last_seen`).

   For an object that has never been seen, there is no final point. The first version shortened the straight to the wall, and in smoke the teacher stood all 200 solutions behind the wall, and did not see the object (before editing - 125 solutions from 200 with visibility). Therefore, a straight line to an object not yet visible is turned in steps along 15° in both directions to 90°, and the first unclosed point in 6 m is taken; if everything is closed, straight, shortened to the wall. With this in smoke, the teacher sees the object again in the 141 solution from the 200.
2. **On the trail loop, the carrot came closer to 2,5 m** (F2/F8). `standoffArc` took the last crossing of the boundary 2,5 m, and the loop could have previously passed near the object. Now limit - the first entry of the trail in the circle 2,5 m ahead of progress, plus final insurance: trail or cut closer 2,5 m replaced by direct.

Contract: wall from review (x = 400…600, z = 100…120; next (480, 0, 0), last seen (500, 0, 0), object hidden in (500, 0, 1500)) – the carrot does not cross the wall and goes to `heading`, when closed and it – in the wall `last_seen`. Previous case without a wall left: direct "to hear". Two loops from the revue F2 (trace (100,0,0)→(1100,0,0)→(1100,0,600)→(500,0,600)→(500,0,0), next (0,0,0)) and F8 ((0,0,0)→(1000,0,0)→(1000,0,1000)→(700,0,1000)→(700,0,150), next (100,0,0)): Carrots - (250,0,0) and (500,0,0), exactly 2,5 m to the object; the previous rule gave 200 and 150 cm. Both checks fall if you return to the same behavior.

**Launcher** `scripts/nav-follow-remote.sh`:

- **F3** — application reads the base on the immutable fingerprint path, no general links;
- **F4** —  diagnose has its own directory for each set of `NAV_FOLLOW_IDS` (hash set), running does not delete anything; one application (local lock) is written in one results directory, temporary JSON files are unique;
- **F5** — `game.env` written into a temporary file and transferred `mv`;
- **F6** — `clean` refuses to submit applications until the owner has completed gq applications. Checked on a live case: failure when working smoke, folder intact.

**Measurement.** v5 with a trail and v5 with a straight line, 102 route validation, seed 18102027, one runner `929cffa58f0a` (`main` after merger), base `032e902aee6f…`. The former was then re-examined before (the merger). The straight line itself has hardly changed 45,1% against 45,2%contacts 4450 against 4449.

| | Episodes | With convergence | The 2–5 m band | Further 5 m | Closer 2 m | Contacts | Contacts per minute | Object visible |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| v5, straight | 102 | 101 | 45,1% | 38,0% | 16,9% | 4450 | 11,05 | 65,7% |
| v5, trail (review corrections) | 102 | 99 | 44,4% | 38,1% | 17,6% | 3547 | 8,84 | 67,1% |

Pairs "track - straight" along the routes: band −1,4 ± 2,2 p.p. (99), further 5 m +0,8 ± 2,7 p.p. (99),  −8,85 ± 3,41 per episode (102). Applications: 4960 with and 5049 s

**How many decisions have been changed** (from 240 744 solutions trail):

| Change | Decisions | Share | Episodes |
|---|---:|---:|---:|
| 1: the source was changed from "direct to" hear `heading` | 58 | 0,02% | 19 |
| 1: the source was changed from "direct to" hear `last_seen` | 9 686 | 4,0% | 27 |
| 1: direct to an object not yet visible closed - bypass or stop (source `unseen` former) | 13 973 | 5,8% | 76 |
| 2: loop shifted the limit trail/cut | 13 096 | 5,4% | — |
| 2: because of the loop, trail/cut has changed to `line` | 198 | 0,08% | 13 |
| final insurance 2,5 m | 0 | 0 | 0 |

Footprint sources: hold 24,3%, direct 36,3%, cut 4,2%, trail 13,4%, line 10,3%, unseen 7,4%, heading 0,02%, last_seen 4,0%.

**Where the lane went.** The comparison with the 2 attempt is indicative, but not rigorous: runner is different, although the straight line on it has not changed.

| Episodes | Episodes | Stripes: edits/attempt 2 |  5 m: edits / attempt 2 |
|---|---:|---:|---:|
| with `last_seen` | 27 | 30,8% / 37,9% | 60,2% / 50,2% |
| traversed to the unseen, without `last_seen` | 52 | 49,3% / 54,6% | 31,7% / 27,2% |
| neither | 23 | 49,0% / 49,3% | 27,2% / 27,6% |

The strip is taken by a chain of loss: parking at the last point seen and bypassing instead of a direct "by ear". The loop's not affecting her. Teachers didn't measure.

## Checks and cleaning

- **Contract** `gothic-followtrail-contract`, Mac: pass. Bypassing the wall, the 16 object is not visible, and all 16 is next on the trail; final distance 250 cm.
- **Assemblies:**
  - Mac: `Gothic2Notr`, `gothic-body-runner`, `gothic-followtrail-contract` (RelWithDebInfo) assembled;
  - Ryzen: the same objectives and `content-convert` under `nav_job.py` in smoke;
  - `gothic-navmemoryteacher-contract --self-test`: 38 self-checking, 0 discrepancies.
- **Smoke on Ryzen** on each version of the engine: two short episodes (teacher and v5, 20 s the engine). The sum of sources is equal to the number of decisions, step decisions 0. The new version of the engine gave the same number.
- **Python:** `python3 scripts/check.py run` — no test is selected for the diff.
- **Merger with main.** Measurements of 2 attempt made on a branch before merging with `main` (committee engine `97a239e3`). `main` then I brought CharacterVirtual edits, carrots and renders. On the merged tree Mac-assembly (`Gothic2Notr`, `gothic-body-runner`) and the contract pass; measurements never repeated.
- **All runs** —  `gq` applications `scripts/nav_job.py`. Results: `/mnt/shared/gothic-ai/nav-follow-trail/` (~780 MB mostly video). Summary - `report.json`, tables — `nav_follow_trail.py report`.
- **Editing of the review:** Mac-build, `gothic-followtrail-contract` (including mutations: former limit rule and former straight line on loss of a rolling contract), `bash -n` launcher; smoke  Ryzen under `nav_job.py`; two v5 validations – gq applications `nav_job.py`.
- **Cleaning:**  Ryzen (`~/gothic-ai/nav-follow-trail`: assemblies, venv, caches) is deleted by `nav-follow-remote.sh clean` after each circle; after the last free 132 GB `/`. Results remain NAS.
