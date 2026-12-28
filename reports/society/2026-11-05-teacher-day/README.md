# Teacher-Usefulness: report of the day with fences

Date: 5 November 2026. Step C3 [community-test bench](../../../docs/society-sim.md#construction-arrangements)People have a choice of activities – menus, masks and teacher-utility in the spirit of The Sims and Keramati–Gutkin ([behavior](../../Модель%20поведения%20для%20симуляции%20общества.md#how-to-build-frame-utility-small-network-llm-on-events)). How it works - section ["Solutions: as done in C3"](../../../docs/society-sim.md#solutions-as-done-in-c3). This is the second run: after the leader's decisions on the first run ([below](#the-leaders-decisions-and-what-they-have-given)).

- **Peace:**  `society-world` v3 Khorinis ( `1ae01e72…`), 1053 NPC, 370 of people.
- **Setting up:** [`data/society/config.json`](../../../data/society/config.json),  `c098cb3f…` hash, partitioned `decisions`.
- **People:**
  - needs to have 347 people;  23 orcs don't have them (`no_needs_guilds`);
  - solve 305 people by core. The fences include 261: without 44, the guards have all the routines — posts — as long as `posts_release_for_needs` is off, they never decide to ever;
  - decide not 20 protected People in (the World 21 protected NPC from 57 records `protected.json`), and 22 bandit out of order.
- **Runs:**  0 grain, from day 0, 08:00, start-up needs — 1.
  - `routine`  `teacher` – day and 7 of days, `random` — 7 of days;
  - teacher for a day seven more times, with one zeroed at the start of the need for all;
  - teacher on 7 days without character cards;
  -  7 day teacher with `posts_release_for_needs: true` to address user.
- **Figures:** [`day-report.md`](day-report.md)  [`day-report.json`](day-report.json) – run 2026-11-12 after repeating the decision and going back ([below](#repeat-the-decision-and-go-back-2026-11-12)); slate "Result" - run 11-05.  [`scripts/society_day_report.py`](../../../scripts/society_day_report.py) writes them on v3/v4 magazines, marks and list `society-needs-unmet.csv`. The selections are out of the mask and capacity it checks again by unloading and setting, not by the core code. Needs not in the case (below) in the hours "critical" do not enter.

## Outcome

**The teacher closes the needs of the majority, the fences of correctness hold. Maximum hours in "critical" and anchor share for a week rapids do not hold.** Median hours in "critical" - 0 for each need, and per day, and for a week. Tail holds three things:
- guards who are not released;
- lack of free beds;
- people who do not have free time.

The thresholds are not loosened; what is unattainable and why is below.

| The fence | Threshold | Days | 7 day-day |
|---|---|---|---|
| hours in "critical" per day, median man-day, each need | ≤ 1 h | 0 | 0 (toilet 0,001) |
| same, at most | ≤ 4 h | **no:**  8,0 food, 8,2 sleep, toilet 8,7; keep 2,8 communication, 0 case, 0 belief, leisure 2,9 | **no:**  22,4 food, 24 sleep, 16,4 toilet, 21,2 communication, 24 belief, leisure 19,9; keeper 1,5 |
| snatch | 0 | 0 | 0 (`random` — 0) |
| excess capacity with armour | 0 | 0 | 0 (`random` — 0); most holders – 4 at capacity 4 |
| the protected mark is the same as `routine` | 100% | 100% (6069 line) | 100% (42 357 line) |
| anchor time according to the schedule, all the decisive | ≥ 95% | 95,3% | **no: 83,6%** |
|  < 2 free hours (44 people) / ≥ 2 h (217 people.) | — | 91,3% / 98,1% | 71,0% / 92,8% |
| change of class to NPC during game hour, p95 | ≤ 3 | 2 | 3 (p99 — 4) |
| sensitivity: Time for zeroed need increases | everywhere | yes, in all seven | — |
| characterization | visible | — | yeah (lower) |
| speed: Worldwide Day, One Flow | ≤ 0,5 s | 105 ms (contract: 45–222 ms, Mac under load) | 80–87 ms per day (`random` — 134–193 ms) |

Total 41 check out of 51.

**No solutions, as before.** `--policy routine` vs. binary `main` (`b41e09fc`) on the same unload gives a journal and bytes in bytes:
- untuned and with `"needs": []`;
- with `main` setting, per day (grain 0) and on 7 day (grain 5).

`society_parity.py --check`  `day-headless-full` gives previous 99,76% / 99,77% / 0,37 min.

**Teacher's day.** 3616  3262 of these solutions, with a choice of; in the rest, only the schedule is allowed. Most often choose a toilet on the street, routine, stove, bed, sleep on the ground, chatter and food at home. 1818 classes ended at the set, 316 - at the most time, 166 is cut short by another choice, 56 - the beginning of anchor recording. 31 the choice rested on the place that was taken in the same package before.

**Sensitivity** (the first day, the hours of all decisive in the states that fill the need):

| Need | Usually, h | Zeroed, h | Growth |
|---|---|---|---|
| food | 773 | 985 | +27% |
| sleep | 1551 | 2668 | +72% |
| toilet | 51 | 56 | +11% |
| intercourse | 957 | 1171 | +22% |
| case | 1962 | 2279 | +16% |
| faith | 35 | 157 | +346% |
| leisure | 898 | 1408 | +57% |

**Characteristics.** From the character so far taken one talkativeness: +15% to decrease communication per point. Without cards, the chosen time for communication shifts towards talkativeness in 76 from 87 decisive, in which it is not 3 (87%). In 96% from 460 pairs of one guild with the difference in talkability from 2, the more talkative shift is greater.

## Why do not hold the maximums and anchors

In the "critical" longer 4 h at least on one day of the week - 86 from 261 decisive (in the first run — 114). Of these, 19 has posts, 27 has less 2 free hours. Those who (are more than 4 h):

- **Posts don't let go.** This is a 53% of such hours at meals, 81% at the toilet, 58% at communication, 59% at leisure. U 64 guards with posts in routine, while the posts are kept, toilet, food, sleep, communication and leisure in "critical" 24 h median.
  - With a `posts_release_for_needs: true` median of these 64 people, no more than 1,8 hours for each need, maximum toilet - 4,4 h.
  - But the anchor share of all decisive drops from 83,6% to 71,5%.
- **There are not enough free beds.** Sleep longer than 4 h in 63 people - townspeople, settlers, militias, paladins. In 763 from 3131 solutions for critical sleep, there is no free bed on the menu: there are no beds in an hour’s drive, or everyone is busy. Sleep on earth is not allowed for all guilds. Other needs have a free way in the menu with critical "was almost" always: food - in the Critical 2482 from 2484 decisions, faith in 830 from 899.
- **No time off.**  44 has fewer 2 hours of free time per day, while 38 has none work (and sleep). They only need to be stopped by interrupting the anchor recording. Their anchor share is 71,0% per week, the rest of them — 92,8%. On the first day, while the needs begin with 1, — 91,3% and QQ are the first to be used 98,1%. Anchor interruptions in a week ate 2868 man-hours, most of all on bed, fire, ground sleep, stove and food at home.

Two thresholds argue: interrupting anchor keeps need out of "critically" cost of anchor time. Penalty of the way 0,002 instead 0,005 reduces the tail to "critically" 75 man, but the anchor lobe falls to 81,8%. So I didn't take the edit.

## Nothing to quench

49  37 people’s needs are not in business: neither in the routine nor among the places open to them there is no way to satisfy them in an hour’s journey from the points of routine. This need does not decrease and does not enter the fences. These are content gaps, a complete list with the closest way and time to travel – in the [`day-report.md`](day-report.md#nothing-to-satisfy-49-needs-without-a-way-within-the-path-of-the-scheduling-points). Mainstream:
- **faith — 25:** 14 peasants (the nearest shrine is in 60–76 mines), 4 Water magician (68–71 min), 4 ship guard paladin (61–67 min), three other;
- **leisure — 7:** 6 water magicians (shop in 129–152 min) and settler;
- **case — 7:** 6 guild-man;
- **intercourse — 6** and **food — 4:** bandits and loners in the wilderness (Xardas, Cavalorn).

## The Leader's Decisions and What They Have Given

After the first run, the host decided so all (are recorded in the "Plan and Journal" [`docs/society-sim.md`](../../../docs/society-sim.md#plan-and-log)):

1. **Orcs without need** — they're not in the journal, the notes, the reports.
2. **Food in your house, by the fire and in the tavern** (`ZS_STAND_EATING`), stoves and boilers remain. All 25 people in the monastery now have food in their rooms, but no one had it in the first run. p90 eating in a weekly "critical" 1,4 instead of a weekly 12,2.
3. **Only if you have something to satisfy it** — list.
4. **Preventiveness** — 85 weekly decisions according to forecast. The decision to start a free record forecast already sees.
5. **The anchor fence - for all decisive** by groups of free time.
6. **Posts** — `false`,  `true` variant - a separate line.

And two edits to parse the run after the decisions:
- **Order of the menu.** Species became 32 on the 31 place on the menu: the first are now the species that satisfy the need for "low", "critical" or forecast.
- **Teacher's window** not shorter than the distance and the hour of class, the comparison is with the schedule in the same window. Food in 55 minutes the teacher has never chosen before. After the correction, the case holds for a week 4 h longer 4 h in "critically" 86 substitute 97.

## Corrections to the figures (first run)

- ** 15 → 60 game minutes.** For 15 minutes – about 70 m – from 261 the decisive shrine is not 210, leisure time is 117, food is not at all 64. Za 60 minute 46, 84 and 3;
- **food for 1 h instead of 2 h** at `ZS_STAND_EATING` and cooking. For 2 h for full food needs 3,4 h per day;
- **leisure sitting behind 3 h** at the bench, chair, `FP_SIT` and fire;
- **capacity of stove, pan, boiler, skewer and shrine 1 → 4**.

Checked and not taken: teacher's window 240 min, penalty 0,002 path and 0,001.

## Rechecking 2026-11-11

PR pour `main` 2026-11-11. The kernel code, utility, report and configuration did not change after the merger. Report recalculated by the same command on the unloading of the current engine (Mac): **40  51 check** instead 41. The `day-report.*` files of that run were not saved; now in the folder - run after editing places (below).

- (`routine-1`, `teacher-1`) and `routine-7` coincided with 11-05 in all but the time. The lists of people and "nothing to satisfy" also coincided.
-  7 day runs with the teacher and `random` diverged: the world unloading is collected by another engine and base, and the 7 day decisions are sensitive to small differences in the world. Repeat on one unloading coincides with byte in byte.
- New unpassed fence - maximum "critical" in the case for the week: 7,3 h (was 1,5 h, threshold 4 h). Now in a week, no need is kept at the maximum. Other weekly highs: 20,2 food, 24,  16,4 toilet, 18,1 communication, 24 belief, 20,3 leisure h. The anchor portion of the week - 83,6% (was 83,6%).

## Places of order and the whole way (2026-11-11)

After S3 reviewer Codex confirmed on the unloading of Khorinis four defects in the decisions. Three corrected as done - in ["Solutions: as done in C3"](../../../docs/society-sim.md#solutions-as-done-in-c3):
- **F1, schedule.** The teacher gave the bed where NPC sleeps according to the routine: the seat holders considered only the selected classes. Now the user of the routine holds the place of the species in which he makes his state: mobsi of his point or free point of view in 8 m, as the engine. The selected lesson on it is inferior to the user who came the schedule. If all the seats are held by other users of the schedule, the person who comes waits and takes the first released. While NPC waits for a decision at the beginning of the new record, it doesn't hold the old place. Both things were added after the branch review: without them, the teacher scored 1438 five-minute marks for a week, where NPC was on a routine stand at the place without armor (the first is `VLK_473_BUERGERIN#0` at the time of the first one `FP_SMALLTALK_21`); now — 0.
- **F2, the closed spaces concealed the far-reaching permitted.** Four near strangers or full beds occupied the entire view limit on the menu. Now the menu has up to four allowed and up to two closed places of each type. The reviewer's example `PAL_230_RITTER#0` in 23:48 first day (t=85724) critically asleep. Now there is a permitted bed on his menu928 (`NW_CITY_BED_BRAHIM_WEIB`, 426 path).
- **F3, limit of the road - all the way.** The remainder of the passing limit was not included, and the teacher chose places beyond 60 min. The report fence only looked at `travel_started` per second of selection. Now it measures the entire path itself: the remainder of the ongoing transition through the magazine plus the path from its end to the unloading place. Path - Dijkstra on the ribs, the segment to the free point in its position, its speed NPC and rounding `travelSeconds`, as in the menu of the core. On 101 751, the choice of the four NPC magazines of the week (`main` and branch is selected `teacher` and `random`) coincided with the kernel transition to a second. On `main` magazines with this fence unloading finds 20 such selections per 7 day teacher like a reviewer (first--- `VLK_461_CARL#0`, t=139554) and 281 at `random`. Previous vetting caught 275: she waited for `travel_started` to the seat and missed elections thrown to the end of the transition. Among the six missed are two `BAU_913_THEKLA#0`: t=156620 (3558 + 234 = 3792 s) and t=163820 (3558 + 902 = 4460 s). On the branch — 0.
- **F4 not taken:** anchoring occupation lasts until the needs of the "low" are out, this is the decision of the leading. Take only the reason for the end: such an occupation ends with `AboveLow` ("higher low"), not with a scorching scoring `Setpoint`.

Journal Became v5: `place_held` and `place_released` Events, "Reasons 'Evicted'" "and 'Above Low'". The script of the report reads v5, considers the holders of seats and users of the schedule, and the path measures the whole. Beyond that, his access mask is now the same as the core: the street and `places.json` seats are open to everyone, their rooms are only their own and guild rooms.

**Report on the same fresh unloading** ( `6c87848b…` hash, setting `c098cb3f…`; `main` — scripter `main`):

| | `main` | editing |
|---|---|---|
| check-ups passed | 41 from 51 | **40 from 51** |
| maximum "critical" week, h: food/sleep/toilet/communication/deed/faith/leisure | 22,4 / 24 / 16,4 / 21,2 / 1,5 / 24 / 19,9 | 24 / 24 / 16,4 / 21,7 / **7,8** / 24 / 20,4 |
| same thing on the first day | 8,0 / 8,2 / 8,7 / 2,8 / 0 / 0 / 2,9 | 8,1 / 8,2 / 8,7 / 3,1 / 0,2 / 0 / 2,8 |
|  4 hours in "critical" at least one day of the week | 86 from 261 | 89 from 261 |
| anchor lobe: day/week | 95,3% / 83,6% | 95,3% / 82,4% |
| same weekly: < 2 / ≥ 2 free h | 71,0% / 92,8% | 70,4% / 91,1% |
| elections outside the mask: teacher 1 and 7 days, `random` 7 | 0 / 0 / 0 (the roadblock saw only the beginning of the road) | 0 / 0 / 0 |
| excess capacity | 0 (userless) | 0 (with) |
| teacher-day decisions | 3616 | 3699 |
| day of utility, MS: teacher / `random` (Mac under load) | 83–163 / 134–258 | 105–186 / 155–263 |

Medians "critical" - 0, protected match on 100%, changes p95 — 3, sensitivity and character are similar to the other `main`. How many places and how many places have taken the schedule [`day-report.md`](day-report.md#places-and-ends-of-classes). The teacher's week routine took 8844 places twice.  94 selected classes on the way and 390 on the spot. 3985 anchor classes ended above low - before "they" were written as at the command "of the office".

**New unpassed fence - case in a week, 7,8 h.** She is held by one person, `VLK_458_RUPERT#0`, on the fifth day; the rest have a maximum of 1,2 h. The tails of the week hold two features of C solutions3which the editing did not touch. They are opened by other trajectories: the same unloading and grain are given with `main` and editing for different weeks. Menus restored by running the core to the right hour, with teacher grades.
- **There is no new solution point in a long-term routine.** V 104,04 eh `RUPERT` critical toilet (0,01) and (0,10). The teacher chooses the schedule: it is `ZS_PEE` (+0,05 for started, the rest is below zero), it cleans the toilet. The engine rule states the write state before the order hole (13:30–14:00) lasts until the same hour tomorrow. The matter is already critical, there is no new threshold down, and the next decision comes only through 6,9 h - on food.
- **Teacher's window with no way back.** After class, the remainder of the window is considered a state of routine where NPC stands, without a path to the point of order. `BAU_912_PEPE#0` ( `ZS_STAND_EATING`) – the chain of short choices goes to 40 mines from its point. Next, the teacher with food 0 chooses a bed or toilet next to him (+0,32) instead of returning (+0,05): "eat according to routine" in his window can and on the spot. He has food in "'critical'" with 21,8 hours for the rest of the week. In the run to the finish of waiting for seats, he also stuck at the shelter of Malak, then with business (9,0 h).

Both are written in restrictions [document](../../../docs/society-sim.md#how-it-works-now); closed 2026-11-12 ([below](#repeat-the-decision-and-go-back-2026-11-12)). Shifts of the anchor lobe (−1,2 pp) and the number of people longer than 4 h (89 instead of 86) were not understood by people.

## Repeat the decision and go back (2026-11-12)

Both of the features of the decisions of the previous section are closed, as is done in the ["Solutions: as done in C3"](../../../docs/society-sim.md#solutions-as-done-in-c3):
- **Repeated decision.** If a person has a need for a "low" or "critical" that is not filled by what they are doing, they are asked again via `recheck_min` = 60 min after the last decision. This is the same as the teacher's window: past decision is assessed on this window. The masks are the same: anchor recording is only a critical need, guards at the post are not asked. New Cause of `decision_requested` — 128, Journal v6. The way is chosen "repeat over the limit" rather than "the order ends as an occupation": one rule closes both Rupert and any order taken for a need that he does not fill. The second way would be closed only when the routine fills one of the needs.
- **The way back in the teacher's window.** After the session, the rest of the window is the path from place to place of order (only decreasing), then its state. If the way back is longer than the rest, the rest is the way. The length takes the menu from the `Nearby` list of the ordering point (`Option::back`). It's the same limited Dijkstra, once a point, without his search for a solution.  `Nearby` coverage is now the limit of the path or the teacher's window, which is longer. With current 60 and 60 mins, the lists and menus are the same.

**Report on the same unloading.** Unloading is fresh ( `3f4b6f3c…` hash): from the `6c87848b…` of the previous run it differs only by the engine commit string.  `1df858a2…`: `recheck_min` field added and two notes corrected. The previous run was repeated by the `main` binary and script on this upload: the same 40 from 51 and the same numbers except time.

| | 2026-11-11 (placement) | editing |
|---|---|---|
| check-ups passed | 40 from 51 | **41 from 51** |
| maximum "critical" week, h: food/sleep/toilet/communication/deed/faith/leisure | 24 / 24 / 16,4 / 21,7 / 7,8 / 24 / 20,4 | 22,2 / 24 / 16,4 / 20,1 / **0,5** / 24 / 17,7 |
| same thing on the first day | 8,1 / 8,2 / 8,7 / 3,1 / 0,2 / 0 / 2,8 | 4,8 / 8,1 / 8,7 / 2,8 / 0 / 0 / 1,5 |
|  4 hours in "critical" at least one day of the week | 89 from 261 | 74 from 261 |
| anchor lobe: day/week | 95,3% / 82,4% | 95,2% / 82,8% |
| same weekly: < 2 / ≥ 2 free h | 70,4% / 91,1% | 69,8% / 92,2% |
| change of class per hour: p95 / p99 / average, week | 3 / 5 / 0,82 | 3 / 4 / 0,81 |
| excessive capacity and mask: 1 and 7 teacher of the day, `random` 7 | 0 | 0 |
| decisions: day/week of the teacher/week `random` | 3699 / 34 214 / 48 116 | 3615 / 34 340 / 59 245 |
| repeat | — | 119 / 1923 / 11 957 |
| day of utility, MS: teacher / `random` (Mac under load, load average 80–125) | 162–172 / 324 | 130–198 / 304–388 |

**Rupert and Pepe.**
- `VLK_458_RUPERT#0`: maximum "critical" in the case per day 0,49 h instead 7,8in a week 1,1 h instead 9,4. In the schedule hole, his condition is still `ZS_PEE` until tomorrow, but an hour after the decision he is asked again. For example, on the third day in 06:12 (46 h from start), the resolution sends it to the stove, in 07:12 - chat.
- `BAU_912_PEPE#0`: eating at "critical" – 0 hours per week instead of 24 hours per day (146 hours per week). The toilet and bed next to it no longer give "eat according to routine" on the spot, and it does not leave its point.

**What each edit gives one** (same runs, the other of the two is off; it's not in the branch):

| | back-up | repeat | both |
|---|---|---|---|
| check-ups passed | 40 from 51 | 40 from 51 | 41 from 51 |
| maximum "critical" in the case for a week, h | 8,6 (rupert) | 15,4 (Pepe) | 0,5 |
| maximum "critical" food per week, h | 24 | 20,2 | 22,2 |
| Rupert, case, h. maximum per day | 8,6 | 0,25 | 0,49 |
| Pepe, food, h: maximum per day | 0 | 13,3 | 0 |
|  4 hours in "critical" at least one day of the week | 87 | 77 | 74 |
| anchor-part of the week | 82,6% | 82,8% | 82,8% |

Each edit closes its case. Repeating without going back hurts Pepe: the teacher asks him every hour and each time chooses a class nearby, as a result, he is hungry for food, business, sleep and communication (up to 13–17 hours per day).

**What got worse and why** (teacher's journal):
- **The anchor lobe y 44 people < 2 free time 69,8% instead 70,4%.** Repeat in anchor recording asks only in critical need. During a week of such 502 repetitions, the teacher chose the lesson in 238, the schedule in 257, the same occupation in 7. The classes chosen by repeat took these people 124 anchor hours. The rest of the interruptions were shorter by 82 h, totaling +42 h. For all decisive anchor share has increased: the classes have gone 3012 anchor clock instead 3083- The share 82,8% instead 82,4%. This is the same price as the interruption of the anchor: critical need is closed due to anchor time.
- **Breaks of the selected classes by another choice - 3826 instead 3149.** Repeat comes during the chosen session, if it does not fill another need in the danger zone. Isa 1923 week-long 1234 they gave me a new job 297 left the same 392 back-to-order. Change of class p95 same 3 at an hour p99 — 4 instead 5.
- **`random`: anchor-part of the week 53,4% instead 61,6%.** Random policy received 11 957 repeats and chooses equally likely from the mask, in the anchor recording with a critical need too. It's a check of menus and masks, not a fence.
- **Difference of character**  75 from 87 instead of 77 from 84,  90,8% instead of 93,9% (threshold 75%). Repeat changes the trajectories of both runs, with and without cards. The comparison includes 87 people instead of 84: so many people have a choice of time to communicate with and without cards differs.

**Where are the tails now.** Food, toilet and leisure for a week keeps `VLK_413_BOSPER#0`, sleep - `BAU_913_THEKLA#0`, communication — `BAU_954_MALETH#0`. All three of them have their whole routine – fasting and sleep, there are no free hours.  24 H Faith Keeps `BAU_905_BAUER#0` as It Was. The reasons are the same: fasts are not released, there are not enough beds, there is no free time ([higher](#why-do-not-hold-the-maximums-and-anchors)).

**Verified.**
- The contract fixes every rule in its small world:
  - repeat - a world of four NPC: `ZS_PEE` routine taken on a critical toilet does not fill the case - ask every 30 min (`recheck_min` of the world); in a free record, and in one need in "a low"; in anchor recording – nothing until the need is only "low", and repeat through 30 min after the decision on the critical; guard-- never;
  - the way back - the world from one NPC to 40 min from the point of order: the way back of the toilet in a minute from it - 2460 s, behind the coverage `Nearby` — `FarBack`. No way back, toilet wins (+0,453 vs. 0) with it, routine (−0,091 vs. Q 0). The estimates of both toilets are the same as the rule calculated from the sections to the 10⁻⁵: path back it's just a waning, far-out toilet V the entire rest of the window (36 min) - path.

  Each case falls on a `main` core assembled with the same checks and one announcement of new values.
- `--policy routine` vs `main` binary on fresh unloading - journal and byte-byte markings in five cases without setting (days  0 — 272 501 and 32 484 335 byte; 7 day  5 — 1 700 117 and 228 065 961), with `"needs": []` (272 501 and 32 484 335), with `main` setting (day - 346 370 and 40 183 952; 7  5 — 1 872 458 and 281 802 954). The standard branch setting gives the same marks and journal except for the 8 byte hash setting in the header.
- Speed: by processor time 7 of the day teacher utility — 2,63–2,68 vs 2,57–2,64 vs `main`, 112–117 ms per day vs 113–122 ms.

## What to decide to the user

- **Posts** (`posts_release_for_needs`): keep guards awake, without food or toilet or let them go. Vacation covers their needs, but the anchor share of all the decisive falls to the 71,5%.
- **Beds:** sleeping space for those who lack them (bench, sleep on the ground for more guilds, shared bedrooms), or more beds in content.
- **The gaps "nothing to fill":** shrines at farms and magicians of Water, leisure of magicians of Water.

## As received

```sh
gothic-body-runner -g "$GOTHIC_DIR" --world NEWWORLD.ZEN --society-export "$PWD/world.json"
python3 scripts/society_day_report.py --world world.json --config data/society/config.json \
  --tool Jivat/build/jivat/gothic-society-day --out reports/society/2026-11-05-teacher-day
```

The script itself runs `gothic-society-day`: 14 runs about 30 with Mac M1 Pro (2026-11-11 — 25 with loaded Mac). With `--check`, it comes with 1 code if the threshold is not passed.

Regression against `main` and parity were launched separately by teams from the [`docs/society-sim.md`](../../../docs/society-sim.md#how-it-works-now). In addition, once considered by the same magazines, it is not included in the script:
- tail analysis by people and position (post, anchor, free recording, chosen occupation);
- solutions without free way in the menu;
- anchor clocks that went on interruption.
