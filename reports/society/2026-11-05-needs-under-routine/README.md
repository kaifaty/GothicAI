# The need for a routine: where the schedule does not close them

Date: 5 November 2026. Step C3 [community-test bench](../../../docs/society-sim.md#construction-arrangements)first part. People have needs. No solution: everyone lives according to their own schedule. The report shows where the schedule of need does not close. There is need and will have to influence behavior – the main lesson of Humanoid Agents  [behavioral model](../../Модель%20поведения%20для%20симуляции%20общества.md#psychology-gives-a-set-of-needs-and-a-formula-but-not-a-pyramid).

- **Peace:**  `society-world` v2 ( `d61da635…`), 370 people, including 23 orca.  v3 offloading from `main` adds rooms and owners; they don't affect needs. The contract on fresh unloading v3 gave the same 3496 intersections per day, the threshold in the threshold.
- **Setting up:** [`data/society/config.json`](../../../data/society/config.json), hash `40427f4d…`. Seven Needs, 57 Table of `ZS_*` States, Character on 198 Cards: Card found in 201 person. Numbers - draft brief with three solutions of the (presenter "section Decisions on draft numbers" below).
- **Runs:** day and 7 days, grain 0, day 0, 08:00. At the start, all needs are equal 1.
- **Tables:** [`needs.md`](needs.md) all-in [`needs.json`](needs.json). They're written by [`scripts/society_needs_report.py`](../../../scripts/society_needs_report.py) on the magazine v3. The clocks in "low" and "critical" are counted exactly according to the events `need_threshold`The state of the day at this time is `activity_started`.

## Outcome

**The schedule covers the need almost only for those who have it in the day. Who has it, closes it in most cases.** Where it does not close, the reason is a long break between classes: eating one block a day, short sleep, working half a day. A week, 370 people. "Do" - for a run at least once fulfilled a state that satisfies this need "Critical" in 7-e day –" how many of them were in "critical" in the last day: after the first day, starting from the 1 level does not affect the quality of the first day.

| Need | Do | In the "Critical" 7 day | Don't | In the "Critical" 7 day |
|---|---|---|---|---|
| toilet | 2 | 1 | 368 | 368 |
| food | 51 | 20 | 319 | 319 |
| leisure | 42 | 6 | 328 | 325 |
| sleep | 105 | 32 | 265 | 265 |
| intercourse | 120 | 3 | 250 | 248 |
| case | 185 | 33 | 185 | 183 |
| faith | 13 | 0 | 357 | 252 (99 weight of faith 0) |

Was on the numbers of the draft (sleep 1/18 per hour, communication, business, faith and leisure decrease and in sleep, drinking and cooking - 4 h for a full meal) "Do" / "do not" in "critical" on the 7 day: toilet 1 / 368, food 23 / 319, leisure 10 / 328, sleep 48 / 265,  10 / 250 communication, 46 / 185 case, faith 0 / 258.

Where the order does not cover the need, as the decrease:

1. **No one has a toilet.** `ZS_PEE` there are only three people in the order, two perform it.  `VLK_4201_WIRT` Trainer – Twice a Day for 5 Minutes. Rupert's out of control all day.  `VLK_489_BUERGER` 's 21:00–21:05 record is blocked by earlier 19:15–02:30 drinking record and is not effective. The rest of 368 people spend in the first day in "critical" 16,8 h in the median, then all the time. Places for need in the world are: 6 free points `FP_PEE`.
2. **Food - 86% people have.** Eating, drinking or cooking according to the routine can only 51 person. The rest of 319 are hungry from the evening of the first day. Isa 51 "Critical" by the end of the week 20: drinkers- 10 from 20, cooks at the stove - 7 from 17, eating standing - 3 from 12. The speed of drinking and cooking is now the same as food, and it's not about it, it's about half-time. Food falls from 1 "critically" 0,15 for 13,6 h. These 20 the longest break between meals 16,2 h in the median, not less 11 h. In the satiated it is 7,5 h in the median, no more than 14 h. One block of food per day is not enough if it is shorter than ~10 h.  23 Orcs in `mm_schedule` watches have a food window, but the dispatcher does not choose it: before there is a fermentation window with a fermentation window `OnlyRoutine`. Orcs do not eat or sleep.
3. **Leisure is at 89%.** Lute, dance, smoking, book, drink are 42 people, of which in the "critical" 6, all six are drinkers. Of 328, no leisure time is available on the "critical" 7 day three two people sleep all week because of a hole in their routine (`BDT_1067_BANDIT_L`, `VLK_482_BUERGERIN`), paladin `PAL_208_PALADIN` sleeps 91% time.
4. **Sleep 72%.** Do not sleep 265 person.  263 has no sleep record: round-the-clock posts (34 paladin, 21 militiaman), 49 bandits from 50, orcs sitting by the fire. Two more - Rupert and `VLK_430_BUERGERIN` - the hole in the routine keeps the whole day in a different state.  105 sleepers reach critical levels before "bedtime" 32. All 32 sleep less than 8 h, in the median 5 h per night, 29 of them are citizens. For example, Haakon has a bed with 00:10 to 05:10. Night in 5 h raises sleep on 0,63, and 19 h wakefulness is removed 0,95. So these people are sleep-deprived by routine, not by numbers.
5. **Communication, y 68%.** `ZS_SMALLTALK`,  120 people have a fire or dance, and they have enough of it: in the "critical" only 3.  250 has nothing, and by the end of the first day or the second they are in "the critical". Two people don't sleep all week.
6. **Half the case.**  185 people work: posts, crafts, field, cooking, throne.  185: chatterboxes (`ZS_SMALLTALK` – the main occupation of the day for 56 people), standing idle, sitting by the fire, bandits, orcs. From workers to "critical" 33, they work half a day. The people sitting on the throne are 9 from 20, the cooks at the stove are 6 from 12, field 4 from 12blizzards 4 from 9- Saw 3 from 7. The longest break between work they have 13,2 h in the median, the rest – 5 h. Case drops from 1 to threshold of "'critically'" 0,1 per 10,8 hour of wakefulness.
7. **Faith - 93% of believers** (252  271 weighs more 0).  13 people pray: 10 novices, Watras by preaching, one fire magician and one paladin. The weight of faith by guild: in paladins and magicians 1, "critically" comes through 43 hours of wakefulness. The townspeople and others 0,5through 86 h. In a day, no one’s faith falls. The week before the "critical" reach 95% paladins, 91% fire magicians, all the magicians of Water and 98% citizens. Those who sleep half a day or more do not reach: Onar, Hodges, Hilda, Wine, `PAL_208_PALADIN`, `VLK_482_BUERGERIN`. Bandits, mercenaries, pirates and orcs have weight 0.

**Guilds** worst of all orcs and bandits: 22 bandits and all orcs have no routine, only `start_aistate`. By the end of the week, Orcs spend in "critical" 21–23 hours a day for every need, except faith, bandits – 16–23 h. They are better than other novices: they pray and sleep more often. A week before the "critical" in faith and sleep reach 29% of them. Communication and leisure are not closed: to "critical" reach 86% and 93%.

**Class of the day.** The guards on the post (`ZS_STAND_GUARDING` - the main occupation of 61 person) the case is closed: 0,1 h in "critical" per day. Other needs besides belief in "critical" 17–23 hours per day. In chatterboxes (`ZS_SMALLTALK`, 56 people) on the contrary: communication is closed, the matter is "critical" 19,2 hours per day. The most "important" human clock is `ZS_STAND_GUARDING` and `ZS_SMALLTALK`. Sleep is also in the top five for almost all needs: in sleep, the level does not grow, and food and toilet also fall.

## Decisions on draft numbers

The first run was on the Brief numbers. Three places where the picture was determined by the draft, not the schedule, the presenter decided so (5 November 2026, recorded in "the Plan and Journal" [`docs/society-sim.md`](../../../docs/society-sim.md#plan-and-log)):

- **Sleep: 1/20 in waking hours instead of 1/18.** At 1/18 after normal 16 hours of wakefulness remained 0,11, at the very threshold of "the critical" 0,1. Noise ±15% pushed 48 from 105 sleepers over the threshold. At 1/20, the retardation is about 0,2. In the "critical" reach 32 sleepers, and all have short sleep schedule (point 4).
- **Communication, work, faith and leisure in a dream do not decrease (`"awake_only": true`).** Black speeds are designed for 16 hours of wakefulness: no work for 16 hours in reality  1 − 16/12 < 0, and 8 hours of sleep in the decrease in sleep was lost even more 2/3. Now in the "critical" to 7 days, 33 working instead of 46, 3 speaking 10, 6 resting-place 10.
- **Drinking and cooking satisfy food for 2 h for full use, like standing food (was 4 h).** At 4 h, half of the drinkers and cooks were hungry. Now hungry among those who eat, drink or cook, 20 from 51 instead 23. The remaining keep "in a critical" break between meals, not speed (point 2).

Safety and fishing were not taken (2026-11-05 user decision): there are no threats in the test environment, there are no places for fishing and animations.

## What does that mean for the next task

Menu, masks and teacher get clear map. Toilet, food, sleep and leisure are not closed for most people. So, the choice of classes in their spare hours will be needed by almost everyone, not only those who have disrupted the routine. Those who have an occupation, it does not cover the need, if between classes a long break: food once a day, sleep 5 h, work half a day. It's the second place to choose. There is something in the world to satisfy these needs. Free points: 6 `FP_PEE`, 59 `FP_CAMPFIRE`, 138 `FP_SMALLTALK`. Mobsi: 170 beds, 36 plates, 6 hookahs, 16 shrines of Innos and 5 points `FP_PRAY`. Types of items are already in the settings file ([table](../../../docs/society-sim.md#8-setting-file)).

Open questions to the user, the report does not solve them:

- whether to keep round-the-clock guards on post without sleep and food according to routine, or the mask "post" lets them go for short needs;
- orcs need their needs: they have no sleep or food, and the Guild considers them human.

## As received

```sh
gothic-body-runner -g "$GOTHIC_DIR" -g2 --world NEWWORLD.ZEN --society-export "$PWD/world.json"
python3 scripts/society_needs_report.py --world world.json --config data/society/config.json \
  --tool Jivat/build/jivat/gothic-society-day --out reports/society/2026-11-05-needs-under-routine
```

The script itself runs `gothic-society-day --config` for a day and on 7 days. Numbers "was -" the same command on setting up before the decisions of the presenter (committee `e6ab3e30`). Analysis by the state of sizing and the longest breaks between classes were considered one-time according to the 7 magazine of the day, they are not included in the script.
