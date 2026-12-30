# Depletion and physical work (#3328)

## How it works now

Current v10 includes depletion in the [energy journal](society-village.md#energy-journal-3327).
Unlike critical hunger, this measures accumulated time without energy
reserves. A resident can eat every day and still run a deficit.

- In `sim.cpp`, each whole second at zero adds four ticks. Each whole
  second above 2,400 kcal removes one. Between these bounds the counter
  holds. Skip fractional boundary seconds. Clamp to 0–604,800 ticks.
  Each 86,400 ticks adds a level, from zero to seven. This represents
  six empty hours per level and 24 hours of replenishment to undo them.
  A meal can ease immediate hunger but cannot erase accumulated ticks.
  These are game parameters, not clinical thresholds.
- Read `depletion` and `depletion_ticks` in society-energy.csv.
  Checkpoint v16 stores ticks and the level at activity start. Earlier
  energy checkpoints start with zero depletion. Restore the same runner
  options. No change to meal planning, disease, survival or thirst.
- Only the experimental arm reduces new skilled field output, delivery
  progress and personal market harvest in `social.cpp`. Lock the rate at
  activity start. Subtract five percent per level, up to 35 percent,
  using differences of cumulative whole seconds so splitting an interval
  costs nothing extra. Keep earned credit, real attendance, practice
  and contracted rates. No second sleep, hunger or fatigue multiplier.
  Gathering, household subsistence and shop restocking keep their rates.
  Delivery estimates still assume ordinary speed.

## Plan and log

Base `acc776c6c7f45e379deb008639abb5732d13b745`, Teacher, strict economy,
30 residents per world. Before running we expected unchanged v10 control
decisions, lower output with slower work and more persistent deficits
among poor workers. Reject accounting or replay drift, lost progress,
new severe cases, individual losses of at least 365 hunger hours or
spreading persistent depletion. Use known seeds only. No holdouts or
Khorinis. Run the same day binary twice with fresh output directories.

```sh
python3 scripts/society_village.py --runner "$RUNNER" --out "$CONTROL" --profile experimental --energy-plan off
python3 scripts/society_village.py --runner "$RUNNER" --out "$WORK" --profile experimental --energy-plan off --depletion-work
```

The social contract holds idle cost at 1,800 kcal/day from 16,800 kcal.
Two 1,000 kcal portions each morning avoid depletion. Without food the
resident reaches level two on day ten. With one portion the reserve
reaches zero at the end of day 21, level one follows on day 22 and
level seven on day 25. Three daily portions then bring the level to
six after one day and zero after seven. Residual ticks clear by day
eight. At zero the next activity receives the full rate. A separate
shift probe preserves 189,000 units from a healthy first half and adds
122,850 at level seven instead of 189,000, with full pay and practice.
Three 35-minute visits retain 1,365 then 2,730 seconds across a save
and finish a personal lot on the third visit.

## Decision and individual outcomes

State alone reproduced the prior village results across 12 years apart
from the appended columns. The work replay matched both layouts on seed
101. Historical #3038 had 39,049.58 assigned and 811,012.08 free critical
person-hours with no passes. Both new arms retain much of that gain.
Use state as the next baseline. Keep the work arm reproducible.

In assigned 1 on day 28 and free 1 on day 29, fewer full supply visits
and more slow visits appear in the first changed world totals. Assigned
103 loses the sole pass. Poverty rises from 4.47% to 5.04% above the 5%
limit. Opening and closing 30-day hunger goes from 28.08 → 11.58 hours
to 43.83 → 88.50. Slot 24 works 143 more hours but harvests 441 instead
of 532 and spends 271 consecutive closes depleted instead of 30.

Free villages complete 60 private jobs instead of 15, yet sell less and
lose 8,273.25 hours to additional critical hunger. Free 41 slot 25 loses
779 hours, harvest falls from 514 to 368 and sales receipts from 1,545
to 1,039. Fewer depleted days here do not imply better food access.

Of 108 free residents both poor and depleted under slower work, 39 later
reach level zero. Only two finish the last week clear of both conditions.
In free 102, slot 12 receives six coins by day 168 and 20 cumulatively
by day 350. Last positive level is day 327. Slot 28 receives seven by
day 294 and 21 by day 308 while still at level seven. Last positive
level is day 351. They end with 15,633 and 2,101 kcal respectively.
Neither completes a control job, but slot 12 also recovers in control.
A job can coexist with recovery. These observations cannot establish
that wages caused it or that a deficit at year end is irreversible.

### Follow-up isolation

To separate paid work from personal production, rebuild the work arm
with `Time productive = durationSec;` in the personal harvest branch
of `socialOnNeedFilled` and repeat all 12 worlds. Assigned totals stay
unchanged from control. Free critical hours fall to 42,106.75, mainly
in seed 101 (9,635.17 → 8,450.25). Private completions fall to 14 and
pay to 88. Four new long spells and two new severe cases still breach
the bounds. Free 1 slots 9 and 19 move from 289.42 and 254.58 hours to
389.17 and 393.75. No individual loses 365 additional hours. The hiring
increase did not survive removing the personal penalty. In #3329 test
whether earlier replenishment can prevent the long deficits before
retesting work. Track repeat hires and individual losses separately.

## Paired results

State is current and work applies both slowdowns. Access measures a
ration or enough funds at base price, without guaranteeing service.
Missed is denominated in coins. Resident IDs are zero-based slots.

All 24 village-years reconciled food, energy, transfers and weekly wallets. Jobs count private contracts. Repeat counts workers completing at least two. Missed sums unpaid shift and work amounts.

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 9.58 / 178.67 / 3363.08 | 1 | 258357 | 189559 | 67153 | 820978 | 348838 | 13 | 13 | 2 | 91 | 0 | 201305 | 0 |
| assigned | work | 9.58 / 188.33 / 4417.58 | 0 | 253539 | 189207 | 62675 | 813219 | 349420 | 13 | 13 | 2 | 91 | 0 | 201015 | 0 |
| free | state | 2.08 / 181.58 / 43247.08 | 0 | 230196 | 173571 | 56454 | 378241 | 295015 | 29 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | work | 2.08 / 181.42 / 51520.33 | 0 | 221949 | 171556 | 50327 | 354960 | 295125 | 143 | 60 | 18 | 388 | 0 | 0 | 0 |

Critical person-hours for other needs.

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | state | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| assigned | work | 52015.08 | 1206.33 | 185.75 | 283.25 | 24.25 | 0.08 | 0.0 |
| free | state | 84151.83 | 33.33 | 37.5 | 90.0 | 3.08 | 0.0 | 0.0 |
| free | work | 81338.17 | 74.42 | 35.83 | 86.42 | 14.42 | 0.0 | 0.0 |

Ever counts slots with positive depletion at a close. Days sum such closes. Long requires seven in a row. DailyLong also requires intake every day. End is positive on day 365. Stable ends with at least seven clear closes after depletion. Overlap requires positive depletion and poor_7d together. From the next day, count any ration or base-price funds, a return to zero, at least one and at least two completed private jobs. Escape requires clear and nonpoor for the final seven days after overlap. PaidEscape additionally completed a later contract. Unmet is in kcal.

| Layout | Arm | Ever | Days | Long | DailyLong | End | Stable | Overlap | Access | Return | DoneAfter | TwiceAfter | Escape | PaidEscape | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 58 | 11596 | 57 | 57 | 39 | 16 | 23 | 23 | 17 | 0 | 0 | 5 | 0 | 5017768 |
| assigned | work | 56 | 12692 | 55 | 55 | 43 | 12 | 27 | 27 | 12 | 0 | 0 | 4 | 0 | 5811611 |
| free | state | 118 | 22832 | 114 | 44 | 106 | 8 | 114 | 112 | 38 | 3 | 1 | 1 | 0 | 11755203 |
| free | work | 109 | 23158 | 109 | 43 | 97 | 11 | 108 | 108 | 39 | 10 | 7 | 2 | 2 | 14576870 |

Matched residents. Count worsening and improving hunger, entrants and exits at 365 critical hours, increases of 365 hours, long spells, ending depleted and repeat work.

| Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 98 | 75 | 0 | 0 | 0 | 4 | 6 | 12 | 8 | 0 | 0 |
| free | 116 | 64 | 22 | 9 | 6 | 9 | 14 | 11 | 20 | 15 | 2 |

Matched cohorts fixed by whether poor_7d ever triggered in state. Pay includes work, shifts and private coin wages. Sales sum shop, goods and peer receipts.

| Layout | Cohort | N | Arm | Days | Long | End | Poor-days | Hunger-h | Work-h | Pay | Sales | Meals | Jobs | Repeat |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | poor in state | 93 | state | 5097 | 29 | 18 | 3681 | 2983.33 | 157527.17 | 10009 | 333387 | 12062 | 8 | 1 |
| assigned | poor in state | 93 | work | 5968 | 27 | 21 | 3552 | 3922.92 | 157714.67 | 9984 | 328563 | 11522 | 8 | 1 |
| assigned | others | 87 | state | 6499 | 28 | 21 | 0 | 379.75 | 191310.33 | 191387 | 487591 | 11637 | 5 | 1 |
| assigned | others | 87 | work | 6724 | 28 | 22 | 30 | 494.67 | 191705.75 | 191122 | 484656 | 11754 | 5 | 1 |
| free | poor in state | 179 | state | 22597 | 113 | 105 | 23887 | 43239.42 | 294293.5 | 94 | 367437 | 6656 | 15 | 5 |
| free | poor in state | 179 | work | 22974 | 108 | 96 | 25433 | 51445.5 | 294356.92 | 388 | 344163 | 6231 | 60 | 18 |
| free | others | 1 | state | 235 | 1 | 1 | 0 | 7.67 | 721.67 | 0 | 10804 | 0 | 0 | 0 |
| free | others | 1 | work | 184 | 1 | 1 | 15 | 74.83 | 768.42 | 0 | 10797 | 0 | 0 | 0 |

Largest annual increases and watch case. State / work.

| Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | hunger | 103/24 | 29.58 / 154.67 | 30 / 271 | 30 / 271 | 30 / 58 | 1436.33 / 1579.33 | 0 / 0 | 2205 / 1751 | 86 / 69 | 908.0 / 862.0 | 8020.37 / 70084.91 |
| assigned | days | 103/24 | 29.58 / 154.67 | 30 / 271 | 30 / 271 | 30 / 58 | 1436.33 / 1579.33 | 0 / 0 | 2205 / 1751 | 86 / 69 | 908.0 / 862.0 | 8020.37 / 70084.91 |
| assigned | unmet | 101/27 | 14.08 / 62.67 | 305 / 319 | 202 / 319 | 70 / 65 | 1738.67 / 1911.83 | 0 / 0 | 3605 / 2398 | 134 / 92 | 928.0 / 869.37 | 68549.88 / 150504.53 |
| assigned | watch | 103/28 | 1.5 / 3.25 | 327 / 322 | 327 / 322 | 0 / 0 | 763.42 / 898.83 | 3376 / 3101 | 1647 / 1044 | 245 / 271 | 705.23 / 708.75 | 132795.0 / 155753.67 |
| free | hunger | 41/25 | 510.0 / 1289.0 | 175 / 127 | 175 / 103 | 161 / 225 | 1578.83 / 1289.0 | 0 / 0 | 1545 / 1039 | 14 / 9 | 960.1 / 873.22 | 58496.63 / 91249.14 |
| free | days | 102/12 | 71.75 / 289.42 | 12 / 229 | 7 / 122 | 92 / 169 | 1334.92 / 1347.75 | 0 / 20 | 2036 / 1567 | 83 / 62 | 890.06 / 841.19 | 3702.83 / 67123.37 |
| free | unmet | 103/12 | 73.92 / 193.75 | 203 / 273 | 203 / 273 | 74 / 80 | 1998.75 / 2999.17 | 0 / 0 | 2726 / 1905 | 90 / 92 | 1050.98 / 910.84 | 72267.74 / 378671.24 |
| free | watch | 103/28 | 106.17 / 199.92 | 339 / 339 | 339 / 339 | 96 / 168 | 1318.08 / 1541.67 | 0 / 0 | 662 / 619 | 44 / 35 | 823.0 / 816.0 | 203199.65 / 257022.61 |

Critical food hours and ever depleted at days 7 / 30 / 365. First marks the first changed daily world row.

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | state | 5.33 / 9.33 / 362.5 | 0 / 1 / 10 | 10 | 7 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | – | hunger |
| assigned | 1 | work | 5.33 / 9.33 / 518.83 | 0 / 1 / 10 | 9 | 9 | 4.91 | 0.673 | 58013 | 42551 | 10090 | 6.45 | 4228 | 28 | hunger |
| assigned | 41 | state | 1.0 / 75.75 / 873.25 | 0 / 1 / 13 | 13 | 8 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | – | poverty |
| assigned | 41 | work | 1.0 / 75.75 / 671.08 | 0 / 1 / 12 | 12 | 8 | 7.46 | 0.719 | 58168 | 41101 | 9640 | 6.34 | 3460 | 34 | poverty |
| assigned | 73 | state | 0.33 / 27.17 / 589.33 | 0 / 1 / 10 | 10 | 6 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | – | poverty hunger |
| assigned | 73 | work | 0.33 / 27.17 / 897.25 | 0 / 1 / 9 | 9 | 7 | 7.8 | 0.709 | 58131 | 42710 | 10980 | 6.33 | 3803 | 30 | poverty hunger |
| assigned | 101 | state | 2.58 / 27.42 / 638.08 | 0 / 1 / 7 | 6 | 5 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | – | hunger |
| assigned | 101 | work | 2.58 / 27.58 / 943.17 | 0 / 1 / 6 | 6 | 5 | 4.2 | 0.681 | 58635 | 43474 | 11224 | 6.2 | 4171 | 25 | hunger |
| assigned | 102 | state | 0.0 / 10.92 / 653.92 | 0 / 2 / 6 | 6 | 5 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | – | hunger |
| assigned | 102 | work | 0.0 / 4.67 / 651.25 | 0 / 2 / 6 | 6 | 6 | 3.3 | 0.661 | 58036 | 41579 | 9835 | 6.53 | 4212 | 20 | hunger |
| assigned | 103 | state | 0.33 / 28.08 / 246.0 | 0 / 1 / 12 | 12 | 8 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | – | pass |
| assigned | 103 | work | 0.33 / 43.83 / 736.0 | 0 / 1 / 13 | 13 | 8 | 5.04 | 0.666 | 58438 | 42123 | 10906 | 6.21 | 3402 | 28 | poverty hunger |
| free | 1 | state | 0.17 / 23.92 / 8532.5 | 0 / 1 / 23 | 21 | 22 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | – | poverty hunger |
| free | 1 | work | 0.17 / 23.92 / 9700.92 | 0 / 1 / 20 | 20 | 20 | 41.53 | 0.72 | 48998 | 37399 | 8901 | 6.52 | 1045 | 29 | poverty hunger |
| free | 41 | state | 0.08 / 80.83 / 7143.75 | 0 / 2 / 25 | 24 | 22 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | – | poverty inequality hunger |
| free | 41 | work | 0.08 / 69.42 / 12081.83 | 0 / 2 / 24 | 24 | 24 | 43.96 | 0.883 | 49283 | 34725 | 7616 | 6.63 | 931 | 27 | poverty inequality hunger |
| free | 73 | state | 0.33 / 29.5 / 5206.0 | 0 / 2 / 15 | 15 | 13 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | – | poverty inequality hunger |
| free | 73 | work | 0.33 / 41.42 / 4367.25 | 0 / 1 / 12 | 12 | 9 | 29.84 | 0.797 | 49083 | 38031 | 8303 | 6.8 | 1129 | 28 | poverty inequality hunger |
| free | 101 | state | 0.08 / 8.42 / 9635.17 | 0 / 0 / 18 | 17 | 18 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | – | poverty hunger |
| free | 101 | work | 0.08 / 8.42 / 8566.92 | 0 / 0 / 14 | 14 | 12 | 38.43 | 0.685 | 49334 | 37939 | 8407 | 6.49 | 1100 | 40 | poverty hunger |
| free | 102 | state | 0.08 / 0.92 / 6858.33 | 0 / 1 / 16 | 16 | 15 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | – | poverty inequality hunger |
| free | 102 | work | 0.08 / 1.58 / 8442.83 | 0 / 1 / 18 | 18 | 11 | 42.58 | 0.641 | 49091 | 37458 | 8489 | 6.38 | 961 | 28 | poverty hunger |
| free | 103 | state | 1.33 / 38.0 / 5871.33 | 0 / 3 / 21 | 21 | 16 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | – | poverty inequality hunger |
| free | 103 | work | 1.33 / 36.67 / 8360.58 | 0 / 3 / 21 | 21 | 21 | 36.06 | 0.801 | 49336 | 36398 | 8611 | 6.59 | 1065 | 25 | poverty inequality hunger |

All new long and severe cases or hunger increases of at least 365 hours.

| Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|
| assigned | 41/14 | 0 / 95 | 0 / 95 | 0.0 / 1.0 | 0 / 7 | 0 / 0 | 268 / 205 |
| assigned | 41/16 | 0 / 30 | 0 / 23 | 2.0 / 5.17 | 8 / 19 | 0 / 0 | 176 / 144 |
| assigned | 102/12 | 0 / 32 | 0 / 32 | 0.0 / 0.0 | 0 / 2 | 0 / 0 | 125 / 130 |
| assigned | 103/1 | 0 / 193 | 0 / 132 | 8.42 / 11.25 | 0 / 4 | 0 / 0 | 61 / 64 |
| free | 1/4 | 2 / 19 | 2 / 19 | 147.33 / 131.33 | 186 / 165 | 0 / 0 | 18 / 30 |
| free | 1/9 | 0 / 100 | 0 / 100 | 289.42 / 288.75 | 158 / 141 | 0 / 0 | 30 / 30 |
| free | 1/19 | 264 / 280 | 181 / 215 | 254.58 / 522.58 | 200 / 167 | 0 / 0 | 25 / 19 |
| free | 1/27 | 323 / 338 | 164 / 338 | 310.33 / 449.17 | 221 / 242 | 0 / 0 | 16 / 12 |
| free | 41/12 | 0 / 0 | 0 / 0 | 216.83 / 455.5 | 169 / 194 | 0 / 0 | 13 / 10 |
| free | 41/16 | 329 / 317 | 329 / 317 | 251.17 / 479.58 | 134 / 183 | 0 / 0 | 19 / 26 |
| free | 41/19 | 297 / 176 | 297 / 176 | 217.42 / 398.83 | 142 / 191 | 0 / 0 | 23 / 17 |
| free | 41/20 | 327 / 327 | 327 / 327 | 274.25 / 420.75 | 205 / 219 | 0 / 0 | 9 / 18 |
| free | 41/21 | 205 / 166 | 60 / 83 | 328.0 / 959.5 | 149 / 243 | 0 / 0 | 22 / 32 |
| free | 41/22 | 298 / 320 | 298 / 320 | 285.58 / 734.5 | 182 / 233 | 0 / 0 | 24 / 20 |
| free | 41/23 | 294 / 156 | 294 / 94 | 217.92 / 426.5 | 131 / 158 | 0 / 0 | 80 / 93 |
| free | 41/25 | 175 / 127 | 175 / 103 | 510.0 / 1289.0 | 161 / 225 | 0 / 0 | 14 / 9 |
| free | 41/28 | 341 / 341 | 341 / 341 | 214.75 / 433.25 | 139 / 211 | 0 / 0 | 46 / 35 |
| free | 73/23 | 268 / 215 | 177 / 121 | 353.42 / 370.08 | 178 / 232 | 0 / 0 | 14 / 11 |
| free | 73/26 | 0 / 0 | 0 / 0 | 312.92 / 380.25 | 194 / 181 | 0 / 0 | 18 / 13 |
| free | 101/15 | 0 / 72 | 0 / 55 | 303.58 / 487.42 | 138 / 175 | 0 / 0 | 17 / 15 |
| free | 101/27 | 322 / 299 | 322 / 194 | 626.25 / 1255.17 | 71 / 65 | 0 / 0 | 0 / 0 |
| free | 102/2 | 0 / 80 | 0 / 71 | 82.58 / 132.17 | 68 / 136 | 0 / 19 | 50 / 56 |
| free | 102/9 | 0 / 162 | 0 / 142 | 263.08 / 365.67 | 244 / 207 | 0 / 0 | 12 / 18 |
| free | 102/11 | 0 / 0 | 0 / 0 | 199.17 / 464.42 | 122 / 153 | 7 / 13 | 48 / 55 |
| free | 102/13 | 54 / 184 | 54 / 184 | 249.42 / 406.33 | 142 / 165 | 0 / 19 | 43 / 71 |
| free | 102/15 | 319 / 312 | 319 / 312 | 313.0 / 516.0 | 220 / 221 | 0 / 0 | 14 / 23 |
| free | 102/16 | 0 / 148 | 0 / 102 | 275.42 / 249.67 | 119 / 162 | 0 / 14 | 28 / 18 |
| free | 102/21 | 0 / 69 | 0 / 69 | 363.58 / 690.17 | 163 / 173 | 7 / 14 | 40 / 45 |
| free | 102/24 | 89 / 0 | 89 / 0 | 274.83 / 501.08 | 102 / 185 | 0 / 25 | 33 / 17 |
| free | 103/19 | 282 / 283 | 278 / 283 | 272.33 / 380.08 | 109 / 184 | 0 / 0 | 32 / 32 |
| free | 103/20 | 328 / 321 | 328 / 321 | 172.0 / 579.92 | 112 / 147 | 0 / 0 | 21 / 13 |
| free | 103/26 | 0 / 75 | 0 / 75 | 210.67 / 95.67 | 119 / 53 | 0 / 0 | 41 / 53 |
| free | 103/27 | 0 / 200 | 0 / 145 | 486.92 / 903.33 | 176 / 181 | 0 / 0 | 11 / 19 |
| free | 103/29 | 234 / 282 | 124 / 267 | 314.92 / 369.08 | 121 / 179 | 0 / 0 | 17 / 15 |
