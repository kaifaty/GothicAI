# Planning meals and workload (#3329)

## How it works now

The village runner selects **meal** for assigned and **load** for free.
The Teacher updates the resident's energy ledger at menu construction
and adjusts scores in `Jivat/common/society/decide.cpp` after eligibility.
It never changes masks, transfers stock or assumes a future sale.
At critical food levels all planning adjustments stop.

- **Meal.** In free time compare reserve to an hour of field expenditure.
  For an anchor beginning within the hour, budget the time until departure
  as walking and the anchor at the ordinary work rate through release.
  This estimates the next break. It cannot guarantee a shop will open.
  Below budget, or depleted with at most 2,400 kcal, value an eligible
  ration or affordable meal. Discount for travel and share of funds spent.
- **Load.** Above the low appetite threshold, a depleted worker discounts
  starting optional production by level divided by seven. Protect work
  underway and existing private contracts. A guard with low appetite,
  over 2,400 kcal, no depletion and a safe 30-minute forecast gets a
  half-point incentive to finish duty in the last half hour. Existing
  anchor masks already restrict eating. The contract checks a score
  change, not proof this alone changed departures.
- These are game estimates. Reuse the [activity and refeeding research](society-duty-meals.md#research-and-proposed-separation)
  behind #3327. Activity changes demand and appetite can precede depletion.
  The simulation uses one rate per activity and identical portions.
  This predicts different responses to rest and meal timing, without
  claiming the score weights describe human physiology.

## Plan and log

Base `fd056a7522c94ab14339dc7f67c208de9ab92cee`. Teacher, strict economy,
30 residents per world. Before running, predicted fewer depleted days
from meals, lower unmet demand and better coverage from workload choice,
with possible lost earnings. Accept improvements by layout. Stop on
broken accounting or replay, lost essential service, spreading sustained
deficits, new cases at 365 critical hours or individual losses of 365 hours.
Keep annual tests unchanged. No holdouts or Khorinis.

```sh
python3 scripts/society_village.py --runner "$DAY" --out current
for arm in off meal load both; do
  python3 scripts/society_village.py --runner "$DAY" --out "$arm" --profile experimental --energy-plan "$arm"
done
python3 scripts/society_village.py --runner "$DAY" --out slower --profile experimental --energy-plan both --depletion-work
python3 scripts/society_village.py --runner "$DAY" --out feedback --profile experimental --depletion-work
```

Control (off) reproduced #3328. Five-minute observation of presence,
sleep and hunger followed [#3291](society-duty-meals.md#paired-experiment)
in a separate diagnostic build. Raw presence marks are not standard CSV
columns. The ordinary runner reproduced both on seed 101 and all twelve
selected annual runs byte for byte excluding diagnostic marks and the
profile manifest. Daily balances, weekly wallets, incoming and outgoing
job payments, working time bounds and port advances reconciled.

### Decision

**Assigned takes meal.** Hunger falls 344.50 person-hours and depleted
closes fall 91%. Guard coverage gains 160.17 hours. On-duty hunger drops
10.59 hours but off-duty hunger rises 10.42. Guards never close depleted.
The gain comes elsewhere. Relief clerks 28 and 29 together drop from
895 depleted closes to three. The 17 dependent buyers save 344.08 hunger
hours though seven worsen. Rejected checkouts rise from 31 to 73.

Assigned 103 loses the sole pass. First and final 30-day hunger moves
from 28.08 → 11.58 hours to 23.33 → 41.58. Poverty stays below 5%.
Both preserves that pass (12.33 → 6.75) but adds 332.34 hours over meal
and leaves six instead of two depleted at year end. Load alone fails
poverty at 5.53% and trend at 9.42 → 16.83. No new severe cases in
assigned. At the first changed close in assigned 1, day 28, bulk sales
rise from 928 to 933 transactions and cargo sales fall from 382 to 378.

**Free takes load.** Hunger drops in all six worlds, improving 170 of 180
residents. Thirty-three leave severe hunger and nobody enters. Days
without intake fall from 259 to 68. Production rises despite 5,218 fewer
work hours. Spoilage increases by 8,988 portions. In free 1 the first
different close is day 29 with 212 rather than 213 cargo sales and four
fewer portions in personal stocks.

A surprise is that depletion persists longer even as new deficits shrink.
Positive closes rise from 22,832 to 26,421 and 121 residents end depleted
versus 106. Count days when cumulative unmet kcal actually increase.
These fall from 15,903 to 12,509. Residents with seven consecutive such
days fall from 101 to 87, thirty days from 26 to nine, ninety days from
four to zero. Total unmet kcal nearly halve. The recovery rule requires
sustained surplus above 2,400 kcal. Preventing further losses alone
does not clear old debt. Slot 73/2 spends 326 instead of 77 days depleted
and loses 73,846 more kcal despite less than an hour of critical hunger.
This is the principal risk to track in the next comparison.

**Why not both everywhere?** Meal alone in free raises private completions
from 15 to 62 and cuts depleted closes to 5,900 but creates 12 severe
cases. Both creates eight and costs slot 103/27 another 422.75 hours.
The slowdown from #3328 with both plans creates 20 severe cases and loses
assigned 103 (12.33 → 37.08). Against selected v11 the slowdown adds
376.67 assigned and 7,889.34 free hours, creating ten severe cases in
free despite restoring the assigned pass. Keep slowdown experimental.
All selected totals remain below #3038 (39,049.58 and 811,012.08 hours,
zero passes). No annual pass remains in v11.

### Is there an option to eat?

Count critical menu observations, not minutes or unique meals. In assigned
41 slot 11, critical menus rise from 150 to 814. Only 64 of 814 show
personal or household food and four show meal offers. This resident buys
42 fewer meals yet consumes more total energy. Partner 13 gains just
1.83 hours. In free 101 slot 7, 518 critical menus show 69 with food
and zero meal offers despite 17 stocked observations. Partner 8 saves
118.92 hours. Annual partner deltas include time apart.

By contrast free 73 slot 2 has food in all 61 critical menus under load.
A blocked purchase cannot explain every episode. A portion may be at
home, insufficient or too late. For the rejected free meal trial, 101/27
loses 544.58 hours with no meal offer across 1,967 critical menus.
Scoring alone cannot create a reachable meal. Next compare reserving
one already owned portion for a depleted resident against v11 on these
same seeds. If timing dominates, repeated deficits should fall among
holders. If access dominates, empty households should see little change.
Check both partners, displaced purchases, guard service and all severe
losses before extending the rule.

## Matched outcomes

Control, meal, load, both and slower use v10 as comparator. Feedback uses
v11 (assigned meal and free load). Days count positive depletion closes.
Long means at least seven consecutive positive closes. DailyLong also
requires intake every day. End means positive at day 365. Stable means
seven clear final closes after depletion. Overlap requires poverty and
depletion together. After overlap, Access counts a ration or base-price
funds, Return a clear close, DoneAfter and TwiceAfter at least one or two
completed jobs. Escape requires clear and nonpoor for the final week.
PaidEscape also requires a later completed job. Unmet is in kcal.

### Annual totals and critical hunger at days 7, 30 and 365

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 9.58 / 178.67 / 3363.08 | 1 | 258357 | 189559 | 67153 | 820978 | 348838 | 13 | 13 | 2 | 91 | 0 | 201305 | 0 |
| assigned | meal | 9.58 / 197.17 / 3018.58 | 0 | 259689 | 192991 | 65046 | 835411 | 347578 | 13 | 13 | 2 | 91 | 0 | 201728 | 0 |
| free | control | 2.08 / 181.58 / 43247.08 | 0 | 230196 | 173571 | 56454 | 378241 | 295015 | 29 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | meal | 2.08 / 133.67 / 42581.5 | 0 | 237589 | 182682 | 54810 | 393769 | 293852 | 124 | 62 | 22 | 401 | 0 | 0 | 0 |
| assigned | load | 9.58 / 123.83 / 3573.83 | 0 | 258873 | 189404 | 67774 | 812229 | 346652 | 13 | 13 | 2 | 91 | 0 | 201589 | 0 |
| free | load | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |
| assigned | both | 9.58 / 162.33 / 3350.92 | 1 | 260670 | 192216 | 66814 | 821608 | 348017 | 13 | 13 | 2 | 91 | 0 | 201383 | 0 |
| free | both | 2.08 / 137.5 / 38916.0 | 0 | 238775 | 183033 | 55599 | 402340 | 293792 | 40 | 21 | 5 | 128 | 0 | 0 | 0 |
| assigned | slower | 9.58 / 176.17 / 3201.33 | 0 | 260134 | 192352 | 66117 | 826893 | 347749 | 13 | 13 | 2 | 91 | 0 | 201443 | 0 |
| free | slower | 2.08 / 147.0 / 49029.5 | 0 | 236726 | 182055 | 54608 | 377283 | 293633 | 93 | 39 | 9 | 236 | 0 | 0 | 0 |
| assigned | feedback | 9.58 / 193.0 / 3395.25 | 1 | 259892 | 191804 | 66454 | 826781 | 348176 | 13 | 13 | 2 | 91 | 0 | 201606 | 0 |
| free | feedback | 2.08 / 225.92 / 28576.67 | 0 | 234845 | 176813 | 57835 | 370476 | 291655 | 23 | 13 | 3 | 80 | 0 | 0 | 0 |

### Other critical needs in person-hours

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | control | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| assigned | meal | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| free | control | 84151.83 | 33.33 | 37.5 | 90.0 | 3.08 | 0.0 | 0.0 |
| free | meal | 65758.17 | 48.83 | 34.25 | 88.0 | 12.83 | 0.0 | 0.0 |
| assigned | load | 47242.5 | 1138.67 | 121.83 | 264.08 | 25.5 | 0.0 | 0.0 |
| free | load | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| assigned | both | 47392.5 | 1204.75 | 106.25 | 287.5 | 33.92 | 0.0 | 0.0 |
| free | both | 65853.0 | 32.08 | 49.33 | 72.92 | 5.75 | 0.0 | 0.0 |
| assigned | slower | 45562.83 | 1182.83 | 148.33 | 295.92 | 41.0 | 0.0 | 0.0 |
| free | slower | 64823.33 | 48.0 | 61.33 | 70.75 | 11.25 | 0.0 | 0.0 |
| assigned | feedback | 46614.42 | 1248.25 | 107.42 | 303.25 | 48.58 | 0.75 | 0.0 |
| free | feedback | 48772.42 | 29.83 | 46.42 | 79.0 | 7.08 | 0.0 | 0.0 |

### Depletion and recovery

| Layout | Arm | Ever | Days | Long | DailyLong | End | Stable | Overlap | Access | Return | DoneAfter | TwiceAfter | Escape | PaidEscape | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 58 | 11596 | 57 | 57 | 39 | 16 | 23 | 23 | 17 | 0 | 0 | 5 | 0 | 5017768 |
| assigned | meal | 32 | 1011 | 9 | 9 | 2 | 22 | 9 | 9 | 9 | 0 | 0 | 5 | 0 | 1353777 |
| free | control | 118 | 22832 | 114 | 44 | 106 | 8 | 114 | 112 | 38 | 3 | 1 | 1 | 0 | 11755203 |
| free | meal | 106 | 5900 | 76 | 31 | 38 | 36 | 103 | 101 | 101 | 15 | 8 | 10 | 1 | 2823758 |
| assigned | load | 65 | 10969 | 62 | 60 | 39 | 22 | 33 | 33 | 26 | 0 | 0 | 11 | 0 | 3472508 |
| free | load | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |
| assigned | both | 29 | 970 | 6 | 6 | 6 | 19 | 9 | 9 | 8 | 0 | 0 | 3 | 0 | 1427925 |
| free | both | 115 | 5517 | 73 | 30 | 46 | 29 | 114 | 111 | 112 | 4 | 2 | 7 | 0 | 2530482 |
| assigned | slower | 32 | 1230 | 10 | 10 | 4 | 26 | 11 | 11 | 9 | 0 | 0 | 7 | 0 | 1583316 |
| free | slower | 120 | 7198 | 88 | 32 | 54 | 23 | 119 | 117 | 115 | 10 | 4 | 7 | 1 | 2925956 |
| assigned | feedback | 31 | 1473 | 13 | 13 | 6 | 24 | 14 | 14 | 12 | 0 | 0 | 7 | 0 | 1609136 |
| free | feedback | 132 | 24352 | 128 | 83 | 120 | 10 | 126 | 125 | 89 | 3 | 0 | 1 | 0 | 7767083 |

### Matched changes at 365 hunger hours and seven depleted days

Severe counts threshold crossings, Large counts increases of at least 365 hours. Repeat requires two completed jobs.

| Arm | Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| meal | assigned | 74 | 93 | 0 | 0 | 0 | 0 | 48 | 0 | 37 | 0 | 0 |
| meal | free | 89 | 90 | 12 | 15 | 1 | 6 | 44 | 4 | 72 | 20 | 3 |
| load | assigned | 99 | 75 | 0 | 0 | 0 | 10 | 5 | 12 | 12 | 0 | 0 |
| load | free | 10 | 170 | 0 | 33 | 0 | 25 | 1 | 26 | 11 | 3 | 3 |
| both | assigned | 81 | 91 | 0 | 0 | 0 | 0 | 51 | 0 | 33 | 0 | 0 |
| both | free | 83 | 97 | 8 | 14 | 1 | 3 | 44 | 7 | 67 | 3 | 3 |
| slower | assigned | 70 | 100 | 0 | 0 | 0 | 0 | 47 | 0 | 35 | 0 | 0 |
| slower | free | 109 | 71 | 20 | 9 | 2 | 7 | 33 | 8 | 60 | 7 | 3 |
| feedback | assigned | 91 | 80 | 0 | 0 | 0 | 4 | 0 | 4 | 0 | 0 | 0 |
| feedback | free | 132 | 48 | 10 | 1 | 0 | 4 | 14 | 18 | 19 | 1 | 3 |

### Largest increases by measure and watch case 103/28

Pairs show comparator / trial. Pay sums work, shift and private coin wages. Meals are purchased meals. Eaten includes gathering in 1,000 kcal units.

| Arm | Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| meal | assigned | hunger | 41/11 | 28.42 / 199.58 | 290 / 58 | 290 / 13 | 0 / 4 | 1058.67 / 1282.42 | 0 / 0 | 368 / 348 | 119 / 77 | 862.06 / 1028.15 | 144144.55 / 31316.16 |
| meal | assigned | days | 103/1 | 8.42 / 9.75 | 0 / 6 | 0 / 1 | 0 / 0 | 3268.83 / 3309.67 | 0 / 0 | 5472 / 5630 | 61 / 50 | 1275.05 / 1204.64 | 0.0 / 34443.47 |
| meal | assigned | unmet | 103/1 | 8.42 / 9.75 | 0 / 6 | 0 / 1 | 0 / 0 | 3268.83 / 3309.67 | 0 / 0 | 5472 / 5630 | 61 / 50 | 1275.05 / 1204.64 | 0.0 / 34443.47 |
| meal | assigned | watch | 103/28 | 1.5 / 3.75 | 327 / 3 | 327 / 1 | 0 / 0 | 763.42 / 725.83 | 3376 / 3463 | 1647 / 683 | 245 / 109 | 705.23 / 844.0 | 132795.0 / 2816.77 |
| meal | free | hunger | 101/27 | 626.25 / 1170.83 | 322 / 167 | 322 / 124 | 71 / 60 | 1174.67 / 1372.42 | 0 / 0 | 10700 / 10515 | 0 / 0 | 698.0 / 769.94 | 180097.49 / 152124.71 |
| meal | free | days | 1/9 | 289.42 / 269.67 | 0 / 80 | 0 / 20 | 158 / 150 | 1245.33 / 1940.83 | 0 / 0 | 1733 / 1991 | 30 / 49 | 1069.85 / 1111.32 | 0.0 / 26407.86 |
| meal | free | unmet | 1/9 | 289.42 / 269.67 | 0 / 80 | 0 / 20 | 158 / 150 | 1245.33 / 1940.83 | 0 / 0 | 1733 / 1991 | 30 / 49 | 1069.85 / 1111.32 | 0.0 / 26407.86 |
| meal | free | watch | 103/28 | 106.17 / 99.08 | 339 / 98 | 339 / 11 | 96 / 133 | 1318.08 / 1446.0 | 0 / 0 | 662 / 693 | 44 / 31 | 823.0 / 1004.2 | 203199.65 / 41110.83 |
| load | assigned | hunger | 73/20 | 131.58 / 260.5 | 0 / 0 | 0 / 0 | 89 / 92 | 1420.25 / 1487.25 | 0 / 0 | 2129 / 1933 | 53 / 65 | 1008.66 / 1009.0 | 0.0 / 0.0 |
| load | assigned | days | 102/12 | 0.0 / 1.0 | 0 / 156 | 0 / 40 | 0 / 0 | 1210.0 / 1016.5 | 0 / 0 | 3521 / 3138 | 125 / 170 | 905.23 / 801.89 | 0.0 / 32964.44 |
| load | assigned | unmet | 103/0 | 15.33 / 76.5 | 346 / 347 | 346 / 347 | 4 / 106 | 3725.83 / 3445.58 | 0 / 0 | 4466 / 1835 | 76 / 7 | 960.81 / 878.25 | 376701.09 / 434779.93 |
| load | assigned | watch | 103/28 | 1.5 / 1.83 | 327 / 309 | 327 / 309 | 0 / 0 | 763.42 / 589.67 | 3376 / 3268 | 1647 / 1763 | 245 / 245 | 705.23 / 729.97 | 132795.0 / 83457.57 |
| load | free | hunger | 101/7 | 227.83 / 305.75 | 0 / 75 | 0 / 61 | 157 / 189 | 1659.83 / 1810.08 | 0 / 0 | 1964 / 2228 | 20 / 20 | 1052.46 / 1062.07 | 0.0 / 15104.47 |
| load | free | days | 73/2 | 3.0 / 0.58 | 77 / 326 | 77 / 326 | 41 / 0 | 1029.17 / 726.58 | 0 / 0 | 1681 / 1444 | 77 / 87 | 909.21 / 710.73 | 17550.82 / 91396.46 |
| load | free | unmet | 73/2 | 3.0 / 0.58 | 77 / 326 | 77 / 326 | 41 / 0 | 1029.17 / 726.58 | 0 / 0 | 1681 / 1444 | 77 / 87 | 909.21 / 710.73 | 17550.82 / 91396.46 |
| load | free | watch | 103/28 | 106.17 / 26.25 | 339 / 337 | 339 / 337 | 96 / 171 | 1318.08 / 1007.67 | 0 / 0 | 662 / 338 | 44 / 52 | 823.0 / 866.0 | 203199.65 / 122548.52 |
| both | assigned | hunger | 1/0 | 117.0 / 228.75 | 328 / 314 | 328 / 302 | 7 / 116 | 3807.08 / 3561.25 | 0 / 0 | 3116 / 1507 | 22 / 11 | 1018.86 / 1161.23 | 305866.28 / 144730.27 |
| both | assigned | days | 41/14 | 0.0 / 2.25 | 0 / 3 | 0 / 3 | 0 / 1 | 1665.75 / 1611.58 | 0 / 0 | 3970 / 3182 | 268 / 156 | 1061.28 / 1041.61 | 0.0 / 2328.51 |
| both | assigned | unmet | 103/1 | 8.42 / 5.67 | 0 / 0 | 0 / 0 | 0 / 0 | 3268.83 / 3203.83 | 0 / 0 | 5472 / 5726 | 61 / 68 | 1275.05 / 1211.93 | 0.0 / 17279.93 |
| both | assigned | watch | 103/28 | 1.5 / 0.5 | 327 / 1 | 327 / 1 | 0 / 0 | 763.42 / 736.33 | 3376 / 3342 | 1647 / 1351 | 245 / 182 | 705.23 / 831.0 | 132795.0 / 1785.0 |
| both | free | hunger | 103/27 | 486.92 / 909.67 | 0 / 76 | 0 / 30 | 176 / 175 | 1471.42 / 1502.17 | 0 / 0 | 1476 / 1598 | 11 / 23 | 977.2 / 945.55 | 0.0 / 23222.57 |
| both | free | days | 103/27 | 486.92 / 909.67 | 0 / 76 | 0 / 30 | 176 / 175 | 1471.42 / 1502.17 | 0 / 0 | 1476 / 1598 | 11 / 23 | 977.2 / 945.55 | 0.0 / 23222.57 |
| both | free | unmet | 103/27 | 486.92 / 909.67 | 0 / 76 | 0 / 30 | 176 / 175 | 1471.42 / 1502.17 | 0 / 0 | 1476 / 1598 | 11 / 23 | 977.2 / 945.55 | 0.0 / 23222.57 |
| both | free | watch | 103/28 | 106.17 / 162.25 | 339 / 115 | 339 / 11 | 96 / 129 | 1318.08 / 1282.58 | 0 / 0 | 662 / 569 | 44 / 22 | 823.0 / 986.0 | 203199.65 / 47128.41 |
| slower | assigned | hunger | 1/0 | 117.0 / 270.0 | 328 / 318 | 328 / 316 | 7 / 162 | 3807.08 / 3664.33 | 0 / 0 | 3116 / 1132 | 22 / 11 | 1018.86 / 1123.09 | 305866.28 / 197547.51 |
| slower | assigned | days | 103/1 | 8.42 / 3.25 | 0 / 2 | 0 / 1 | 0 / 0 | 3268.83 / 3262.42 | 0 / 0 | 5472 / 5690 | 61 / 54 | 1275.05 / 1201.59 | 0.0 / 34874.99 |
| slower | assigned | unmet | 103/1 | 8.42 / 3.25 | 0 / 2 | 0 / 1 | 0 / 0 | 3268.83 / 3262.42 | 0 / 0 | 5472 / 5690 | 61 / 54 | 1275.05 / 1201.59 | 0.0 / 34874.99 |
| slower | assigned | watch | 103/28 | 1.5 / 0.58 | 327 / 1 | 327 / 1 | 0 / 0 | 763.42 / 751.33 | 3376 / 3283 | 1647 / 1865 | 245 / 179 | 705.23 / 836.0 | 132795.0 / 2365.71 |
| slower | free | hunger | 103/22 | 24.33 / 460.08 | 48 / 83 | 48 / 28 | 149 / 201 | 1214.5 / 1294.58 | 0 / 0 | 1491 / 1250 | 91 / 18 | 939.13 / 875.6 | 14915.6 / 29771.83 |
| slower | free | days | 102/9 | 263.08 / 329.67 | 0 / 71 | 0 / 12 | 244 / 222 | 1119.5 / 1540.83 | 0 / 0 | 1230 / 1444 | 12 / 26 | 874.8 / 926.5 | 120.57 / 25790.5 |
| slower | free | unmet | 102/9 | 263.08 / 329.67 | 0 / 71 | 0 / 12 | 244 / 222 | 1119.5 / 1540.83 | 0 / 0 | 1230 / 1444 | 12 / 26 | 874.8 / 926.5 | 120.57 / 25790.5 |
| slower | free | watch | 103/28 | 106.17 / 130.58 | 339 / 110 | 339 / 12 | 96 / 114 | 1318.08 / 1398.42 | 0 / 0 | 662 / 541 | 44 / 32 | 823.0 / 1018.0 | 203199.65 / 38689.71 |
| feedback | assigned | hunger | 102/20 | 124.5 / 297.0 | 0 / 0 | 0 / 0 | 18 / 30 | 1170.33 / 1412.75 | 0 / 0 | 890 / 626 | 26 / 31 | 985.0 / 991.0 | 0.0 / 0.0 |
| feedback | assigned | days | 41/0 | 0.08 / 31.58 | 30 / 226 | 2 / 188 | 0 / 12 | 3278.42 / 3811.92 | 0 / 0 | 6784 / 4276 | 174 / 136 | 1156.0 / 1199.92 | 87096.2 / 133284.02 |
| feedback | assigned | unmet | 1/0 | 113.75 / 203.33 | 302 / 324 | 197 / 322 | 15 / 30 | 3950.5 / 4027.5 | 0 / 0 | 2902 / 1925 | 8 / 10 | 1241.3 / 1125.46 | 110139.1 / 239165.63 |
| feedback | assigned | watch | 103/28 | 3.75 / 0.0 | 3 / 0 | 1 / 0 | 0 / 0 | 725.83 / 768.42 | 3463 / 3538 | 683 / 1268 | 109 / 181 | 844.0 / 852.0 | 2816.77 / 2632.97 |
| feedback | free | hunger | 102/28 | 264.58 / 557.17 | 200 / 263 | 83 / 151 | 188 / 232 | 1409.58 / 1357.08 | 6 / 0 | 1653 / 1059 | 21 / 19 | 936.56 / 885.63 | 30474.12 / 63185.46 |
| feedback | free | days | 101/6 | 63.67 / 50.33 | 110 / 232 | 42 / 81 | 75 / 86 | 2179.92 / 1928.17 | 0 / 0 | 2105 / 1705 | 185 / 140 | 1081.87 / 1054.0 | 29908.74 / 41863.99 |
| feedback | free | unmet | 41/14 | 68.33 / 177.0 | 313 / 305 | 313 / 305 | 174 / 220 | 1332.83 / 1880.0 | 6 / 0 | 1595 / 1362 | 38 / 36 | 951.13 / 887.52 | 79154.43 / 233331.56 |
| feedback | free | watch | 103/28 | 26.25 / 48.83 | 337 / 339 | 337 / 339 | 171 / 152 | 1007.67 / 1157.58 | 0 / 0 | 338 / 219 | 52 / 28 | 866.0 / 858.0 | 122548.52 / 172232.18 |

### World results at days 7, 30 and 365

Ever counts residents with a positive close by each horizon. Price averages paid meals. First is the first changed daily world row.

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | control | 5.33 / 9.33 / 362.5 | 0 / 1 / 10 | 10 | 7 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | – | hunger |
| assigned | 1 | meal | 5.33 / 9.25 / 334.33 | 0 / 0 / 7 | 1 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 6.44 | 4403 | 28 | hunger |
| assigned | 41 | control | 1.0 / 75.75 / 873.25 | 0 / 1 / 13 | 13 | 8 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | – | poverty |
| assigned | 41 | meal | 1.0 / 51.17 / 590.58 | 0 / 1 / 4 | 2 | 0 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 6.29 | 3373 | 25 | poverty |
| assigned | 73 | control | 0.33 / 27.17 / 589.33 | 0 / 1 / 10 | 10 | 6 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | – | poverty hunger |
| assigned | 73 | meal | 0.33 / 84.17 / 620.08 | 0 / 1 / 6 | 2 | 0 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 6.38 | 4015 | 19 | poverty |
| assigned | 101 | control | 2.58 / 27.42 / 638.08 | 0 / 1 / 7 | 6 | 5 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | – | hunger |
| assigned | 101 | meal | 2.58 / 23.5 / 746.75 | 0 / 1 / 5 | 2 | 0 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 6.11 | 4216 | 20 | hunger |
| assigned | 102 | control | 0.0 / 10.92 / 653.92 | 0 / 2 / 6 | 6 | 5 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | – | hunger |
| assigned | 102 | meal | 0.0 / 5.75 / 322.17 | 0 / 1 / 3 | 1 | 0 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 6.52 | 4099 | 19 | hunger |
| assigned | 103 | control | 0.33 / 28.08 / 246.0 | 0 / 1 / 12 | 12 | 8 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | – | pass |
| assigned | 103 | meal | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | 18 | hunger |
| free | 1 | control | 0.17 / 23.92 / 8532.5 | 0 / 1 / 23 | 21 | 22 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | – | poverty hunger |
| free | 1 | meal | 0.17 / 12.58 / 9816.75 | 0 / 1 / 21 | 18 | 13 | 36.84 | 0.739 | 48859 | 39840 | 9374 | 6.5 | 1110 | 27 | poverty hunger |
| free | 41 | control | 0.08 / 80.83 / 7143.75 | 0 / 2 / 25 | 24 | 22 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | – | poverty inequality hunger |
| free | 41 | meal | 0.08 / 46.42 / 7523.0 | 0 / 1 / 24 | 19 | 13 | 36.62 | 0.817 | 49019 | 39610 | 9066 | 6.66 | 1096 | 25 | poverty inequality hunger |
| free | 73 | control | 0.33 / 29.5 / 5206.0 | 0 / 2 / 15 | 15 | 13 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | – | poverty inequality hunger |
| free | 73 | meal | 0.33 / 30.58 / 3716.0 | 0 / 0 / 12 | 6 | 3 | 29.67 | 0.793 | 48975 | 39446 | 8908 | 6.81 | 1137 | 26 | poverty inequality hunger |
| free | 101 | control | 0.08 / 8.42 / 9635.17 | 0 / 0 / 18 | 17 | 18 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | – | poverty hunger |
| free | 101 | meal | 0.08 / 8.42 / 11265.75 | 0 / 0 / 22 | 15 | 4 | 40.16 | 0.717 | 49191 | 38643 | 8486 | 6.48 | 1115 | 36 | poverty hunger |
| free | 102 | control | 0.08 / 0.92 / 6858.33 | 0 / 1 / 16 | 16 | 15 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | – | poverty inequality hunger |
| free | 102 | meal | 0.08 / 2.0 / 5134.25 | 0 / 0 / 11 | 6 | 2 | 37.79 | 0.659 | 48772 | 40173 | 9517 | 6.43 | 1001 | 24 | poverty hunger |
| free | 103 | control | 1.33 / 38.0 / 5871.33 | 0 / 3 / 21 | 21 | 16 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | – | poverty inequality hunger |
| free | 103 | meal | 1.33 / 33.67 / 5125.75 | 0 / 1 / 16 | 12 | 3 | 32.44 | 0.792 | 49036 | 39877 | 9459 | 6.64 | 1126 | 22 | poverty inequality hunger |
| assigned | 1 | load | 5.33 / 9.33 / 370.33 | 0 / 1 / 11 | 11 | 8 | 4.99 | 0.666 | 57290 | 43748 | 11510 | 6.46 | 4361 | 31 | hunger |
| assigned | 41 | load | 1.0 / 40.92 / 656.33 | 0 / 1 / 14 | 13 | 9 | 7.76 | 0.716 | 57963 | 41857 | 10278 | 6.31 | 3485 | 14 | poverty hunger |
| assigned | 73 | load | 0.33 / 30.33 / 905.33 | 0 / 1 / 9 | 8 | 4 | 8.6 | 0.716 | 58057 | 42857 | 11018 | 6.29 | 3693 | 21 | poverty |
| assigned | 101 | load | 2.58 / 16.67 / 834.5 | 0 / 1 / 9 | 9 | 5 | 5.95 | 0.683 | 58378 | 44902 | 12502 | 6.06 | 4152 | 7 | poverty hunger |
| assigned | 102 | load | 0.0 / 17.17 / 463.92 | 0 / 2 / 9 | 9 | 6 | 3.46 | 0.663 | 57378 | 42528 | 10655 | 6.5 | 4134 | 11 | hunger |
| assigned | 103 | load | 0.33 / 9.42 / 343.42 | 0 / 1 / 13 | 12 | 7 | 5.53 | 0.668 | 57586 | 42981 | 11811 | 6.27 | 3718 | 17 | poverty hunger |
| free | 1 | load | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | 29 | poverty hunger |
| free | 41 | load | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | 25 | poverty inequality hunger |
| free | 73 | load | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | 28 | poverty inequality hunger |
| free | 101 | load | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | 40 | poverty hunger |
| free | 102 | load | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | 28 | poverty inequality hunger |
| free | 103 | load | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | 26 | poverty inequality hunger |
| assigned | 1 | both | 5.33 / 9.25 / 437.08 | 0 / 0 / 4 | 2 | 1 | 4.76 | 0.671 | 57671 | 43675 | 10953 | 6.5 | 4164 | 28 | hunger |
| assigned | 41 | both | 1.0 / 31.25 / 680.25 | 0 / 0 / 7 | 1 | 3 | 6.92 | 0.716 | 58055 | 42514 | 10333 | 6.32 | 3600 | 14 | poverty hunger |
| assigned | 73 | both | 0.33 / 84.17 / 655.67 | 0 / 1 / 4 | 1 | 0 | 8.86 | 0.7 | 58148 | 43674 | 11680 | 6.28 | 3828 | 19 | poverty |
| assigned | 101 | both | 2.58 / 15.92 / 760.5 | 0 / 0 / 4 | 0 | 0 | 5.53 | 0.678 | 58510 | 44571 | 12092 | 6.15 | 4222 | 7 | poverty hunger |
| assigned | 102 | both | 0.0 / 9.42 / 468.75 | 0 / 2 / 3 | 1 | 1 | 3.41 | 0.661 | 57806 | 42637 | 10271 | 6.56 | 4013 | 11 | hunger |
| assigned | 103 | both | 0.33 / 12.33 / 348.67 | 0 / 1 / 7 | 1 | 1 | 4.81 | 0.65 | 57828 | 43599 | 11485 | 6.21 | 3155 | 17 | pass |
| free | 1 | both | 0.17 / 16.42 / 6965.92 | 0 / 1 / 22 | 16 | 12 | 32.6 | 0.732 | 48712 | 40435 | 9677 | 6.55 | 1122 | 27 | poverty hunger |
| free | 41 | both | 0.08 / 46.42 / 6515.08 | 0 / 1 / 23 | 16 | 10 | 36.41 | 0.823 | 48919 | 39768 | 9106 | 6.66 | 1102 | 25 | poverty inequality hunger |
| free | 73 | both | 0.33 / 30.58 / 3324.25 | 0 / 0 / 13 | 4 | 2 | 25.95 | 0.795 | 48910 | 39783 | 9134 | 6.82 | 1062 | 26 | poverty inequality hunger |
| free | 101 | both | 0.08 / 8.42 / 8034.0 | 0 / 0 / 20 | 11 | 10 | 38.89 | 0.716 | 49064 | 39259 | 8654 | 6.57 | 1116 | 36 | poverty hunger |
| free | 102 | both | 0.08 / 2.0 / 7151.58 | 0 / 0 / 16 | 12 | 6 | 35.41 | 0.703 | 49109 | 39766 | 9466 | 6.58 | 1098 | 24 | poverty hunger |
| free | 103 | both | 1.33 / 33.67 / 6925.17 | 0 / 1 / 21 | 14 | 6 | 34.83 | 0.795 | 49078 | 39764 | 9562 | 6.64 | 1125 | 22 | poverty inequality hunger |
| assigned | 1 | slower | 5.33 / 9.25 / 508.67 | 0 / 0 / 7 | 3 | 1 | 5.21 | 0.654 | 57621 | 43789 | 11319 | 6.53 | 4153 | 28 | poverty hunger |
| assigned | 41 | slower | 1.0 / 31.25 / 752.92 | 0 / 0 / 6 | 3 | 1 | 8.0 | 0.713 | 58023 | 42657 | 10398 | 6.3 | 3544 | 14 | poverty hunger |
| assigned | 73 | slower | 0.33 / 84.17 / 613.58 | 0 / 1 / 5 | 1 | 0 | 7.52 | 0.705 | 58007 | 43239 | 11226 | 6.28 | 3794 | 19 | poverty |
| assigned | 101 | slower | 2.58 / 15.92 / 575.92 | 0 / 0 / 3 | 1 | 0 | 5.01 | 0.687 | 58389 | 44357 | 11474 | 6.15 | 4271 | 7 | poverty |
| assigned | 102 | slower | 0.0 / 23.25 / 302.5 | 0 / 1 / 4 | 1 | 1 | 3.22 | 0.656 | 57748 | 42899 | 10575 | 6.55 | 4228 | 11 | hunger |
| assigned | 103 | slower | 0.33 / 12.33 / 447.75 | 0 / 1 / 7 | 1 | 1 | 4.88 | 0.655 | 57962 | 43194 | 11125 | 6.2 | 3110 | 17 | hunger |
| free | 1 | slower | 0.17 / 14.5 / 10803.0 | 0 / 1 / 22 | 20 | 6 | 40.56 | 0.737 | 48781 | 39762 | 9327 | 6.46 | 1091 | 27 | poverty hunger |
| free | 41 | slower | 0.08 / 56.0 / 8305.25 | 0 / 1 / 25 | 22 | 15 | 39.85 | 0.808 | 48893 | 39349 | 8957 | 6.61 | 1108 | 25 | poverty inequality hunger |
| free | 73 | slower | 0.33 / 30.58 / 3347.0 | 0 / 0 / 13 | 5 | 7 | 28.23 | 0.782 | 48916 | 39685 | 9211 | 6.82 | 1140 | 26 | poverty inequality hunger |
| free | 101 | slower | 0.08 / 8.42 / 9169.67 | 0 / 0 / 20 | 11 | 8 | 37.68 | 0.712 | 49098 | 39182 | 8634 | 6.56 | 1096 | 36 | poverty hunger |
| free | 102 | slower | 0.08 / 2.0 / 9424.33 | 0 / 0 / 19 | 16 | 7 | 45.52 | 0.663 | 48869 | 39251 | 9234 | 6.44 | 1028 | 24 | poverty hunger |
| free | 103 | slower | 1.33 / 35.5 / 7980.25 | 0 / 1 / 21 | 14 | 11 | 37.09 | 0.802 | 49075 | 39497 | 9245 | 6.62 | 1117 | 22 | poverty inequality hunger |
| assigned | 1 | feedback | 5.33 / 9.25 / 540.92 | 0 / 0 / 5 | 3 | 1 | 4.79 | 0.654 | 57768 | 43848 | 11453 | 6.47 | 4227 | 42 | hunger |
| assigned | 41 | feedback | 1.0 / 51.17 / 573.67 | 0 / 1 / 6 | 3 | 2 | 6.58 | 0.71 | 58043 | 42313 | 10130 | 6.34 | 3488 | 52 | poverty hunger |
| assigned | 73 | feedback | 0.33 / 84.17 / 605.17 | 0 / 1 / 5 | 2 | 0 | 7.37 | 0.697 | 57933 | 43460 | 11485 | 6.32 | 3836 | 59 | poverty |
| assigned | 101 | feedback | 2.58 / 19.0 / 764.58 | 0 / 1 / 5 | 2 | 1 | 4.95 | 0.674 | 58485 | 44491 | 12031 | 6.17 | 4217 | 25 | hunger |
| assigned | 102 | feedback | 0.0 / 6.08 / 533.67 | 0 / 2 / 3 | 2 | 1 | 3.63 | 0.667 | 57939 | 42490 | 10201 | 6.58 | 4162 | 26 | hunger |
| assigned | 103 | feedback | 0.33 / 23.33 / 377.25 | 0 / 1 / 7 | 1 | 1 | 3.47 | 0.659 | 58008 | 43289 | 11154 | 6.21 | 3326 | 32 | pass |
| free | 1 | feedback | 0.17 / 20.25 / 5337.5 | 0 / 1 / 25 | 24 | 25 | 39.28 | 0.737 | 48379 | 39645 | 10191 | 6.53 | 1086 | 29 | poverty hunger |
| free | 41 | feedback | 0.08 / 140.17 / 3496.58 | 0 / 2 / 24 | 24 | 23 | 38.24 | 0.887 | 48060 | 38740 | 9372 | 6.76 | 966 | 26 | poverty inequality hunger |
| free | 73 | feedback | 0.33 / 28.17 / 3271.17 | 0 / 2 / 18 | 18 | 15 | 34.62 | 0.791 | 48775 | 39004 | 9085 | 6.79 | 1172 | 28 | poverty inequality hunger |
| free | 101 | feedback | 0.08 / 8.42 / 6043.0 | 0 / 0 / 19 | 19 | 16 | 38.56 | 0.72 | 48956 | 39634 | 9476 | 6.54 | 1131 | 40 | poverty hunger |
| free | 102 | feedback | 0.08 / 0.92 / 6422.17 | 0 / 1 / 21 | 18 | 20 | 36.65 | 0.76 | 49033 | 39019 | 9683 | 6.63 | 1120 | 28 | poverty inequality hunger |
| free | 103 | feedback | 1.33 / 28.0 / 4006.25 | 0 / 2 / 25 | 25 | 21 | 40.78 | 0.845 | 48452 | 38803 | 10028 | 6.6 | 1036 | 25 | poverty inequality hunger |

### All new long or severe cases and losses of at least 365 hours

Pairs show comparator / trial. Pay sums work, shift and private coin wages. Meals are purchased meals. Eaten includes gathering in 1,000 kcal units.

| Arm | Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|---|
| meal | free | 1/2 | 0 / 0 | 0 / 0 | 243.42 / 439.67 | 110 / 154 | 0 / 0 | 47 / 47 |
| meal | free | 1/9 | 0 / 80 | 0 / 20 | 289.42 / 269.67 | 158 / 150 | 0 / 0 | 30 / 49 |
| meal | free | 1/17 | 0 / 70 | 0 / 27 | 305.25 / 313.17 | 123 / 108 | 0 / 0 | 29 / 42 |
| meal | free | 1/19 | 264 / 121 | 181 / 61 | 254.58 / 510.75 | 200 / 199 | 0 / 0 | 25 / 22 |
| meal | free | 41/21 | 205 / 33 | 60 / 14 | 328.0 / 373.58 | 149 / 171 | 0 / 0 | 22 / 25 |
| meal | free | 41/22 | 298 / 56 | 298 / 12 | 285.58 / 374.08 | 182 / 160 | 0 / 0 | 24 / 32 |
| meal | free | 101/7 | 0 / 22 | 0 / 8 | 227.83 / 405.42 | 157 / 147 | 0 / 6 | 20 / 25 |
| meal | free | 101/8 | 113 / 109 | 113 / 35 | 274.25 / 488.0 | 132 / 185 | 0 / 0 | 14 / 14 |
| meal | free | 101/9 | 0 / 5 | 0 / 3 | 357.92 / 416.33 | 175 / 198 | 0 / 0 | 30 / 37 |
| meal | free | 101/10 | 0 / 19 | 0 / 13 | 525.33 / 665.17 | 202 / 189 | 0 / 6 | 6 / 11 |
| meal | free | 101/11 | 0 / 0 | 0 / 0 | 217.58 / 375.08 | 211 / 136 | 0 / 0 | 12 / 11 |
| meal | free | 101/15 | 0 / 18 | 0 / 10 | 303.58 / 358.58 | 138 / 107 | 0 / 0 | 17 / 20 |
| meal | free | 101/18 | 216 / 52 | 216 / 10 | 237.33 / 381.42 | 221 / 121 | 0 / 0 | 10 / 10 |
| meal | free | 101/20 | 101 / 43 | 97 / 13 | 289.58 / 407.58 | 98 / 148 | 14 / 0 | 36 / 45 |
| meal | free | 101/27 | 322 / 167 | 322 / 124 | 626.25 / 1170.83 | 71 / 60 | 0 / 0 | 0 / 0 |
| meal | free | 102/9 | 0 / 21 | 0 / 11 | 263.08 / 168.75 | 244 / 199 | 0 / 0 | 12 / 23 |
| meal | free | 102/24 | 89 / 0 | 89 / 0 | 274.83 / 454.0 | 102 / 237 | 0 / 12 | 33 / 21 |
| meal | free | 102/28 | 131 / 25 | 72 / 7 | 289.92 / 410.33 | 143 / 214 | 0 / 21 | 34 / 16 |
| load | assigned | 1/19 | 0 / 61 | 0 / 31 | 0.08 / 0.33 | 9 / 2 | 7 / 7 | 219 / 242 |
| load | assigned | 41/16 | 0 / 65 | 0 / 38 | 2.0 / 1.92 | 8 / 14 | 0 / 0 | 176 / 121 |
| load | assigned | 41/24 | 0 / 24 | 0 / 24 | 20.92 / 14.83 | 31 / 34 | 0 / 0 | 188 / 113 |
| load | assigned | 101/4 | 8 / 22 | 5 / 12 | 0.92 / 1.42 | 0 / 0 | 0 / 0 | 164 / 217 |
| load | assigned | 101/6 | 0 / 36 | 0 / 33 | 0.33 / 1.25 | 97 / 3 | 0 / 0 | 172 / 13 |
| load | assigned | 101/26 | 0 / 32 | 0 / 14 | 33.0 / 120.67 | 48 / 111 | 0 / 0 | 155 / 75 |
| load | assigned | 102/2 | 0 / 51 | 0 / 18 | 11.0 / 46.75 | 2 / 4 | 0 / 0 | 43 / 48 |
| load | assigned | 102/12 | 0 / 156 | 0 / 40 | 0.0 / 1.0 | 0 / 0 | 0 / 0 | 125 / 170 |
| load | assigned | 102/28 | 0 / 12 | 0 / 12 | 1.58 / 1.0 | 0 / 0 | 3337 / 3203 | 263 / 275 |
| load | assigned | 103/1 | 0 / 112 | 0 / 28 | 8.42 / 10.42 | 0 / 0 | 0 / 0 | 61 / 74 |
| load | free | 1/4 | 2 / 86 | 2 / 86 | 147.33 / 58.75 | 186 / 104 | 0 / 0 | 18 / 24 |
| load | free | 1/6 | 0 / 45 | 0 / 45 | 217.17 / 135.25 | 123 / 124 | 0 / 0 | 28 / 17 |
| load | free | 1/9 | 0 / 125 | 0 / 125 | 289.42 / 60.33 | 158 / 99 | 0 / 0 | 30 / 58 |
| load | free | 1/17 | 0 / 95 | 0 / 95 | 305.25 / 59.08 | 123 / 115 | 0 / 0 | 29 / 33 |
| load | free | 1/23 | 3 / 42 | 3 / 20 | 186.83 / 60.08 | 176 / 89 | 0 / 0 | 34 / 39 |
| load | free | 1/28 | 0 / 42 | 0 / 42 | 154.67 / 122.0 | 105 / 113 | 0 / 12 | 46 / 24 |
| load | free | 41/5 | 0 / 118 | 0 / 113 | 177.42 / 76.5 | 198 / 120 | 0 / 0 | 12 / 22 |
| load | free | 41/17 | 3 / 137 | 3 / 51 | 545.67 / 188.75 | 129 / 114 | 0 / 0 | 22 / 38 |
| load | free | 73/11 | 0 / 62 | 0 / 28 | 225.17 / 88.33 | 187 / 86 | 0 / 0 | 11 / 21 |
| load | free | 73/14 | 0 / 145 | 0 / 44 | 275.92 / 235.75 | 175 / 102 | 0 / 0 | 7 / 16 |
| load | free | 101/0 | 0 / 35 | 0 / 35 | 89.17 / 42.5 | 173 / 103 | 0 / 0 | 24 / 53 |
| load | free | 101/7 | 0 / 75 | 0 / 61 | 227.83 / 305.75 | 157 / 189 | 0 / 0 | 20 / 20 |
| load | free | 101/9 | 0 / 25 | 0 / 17 | 357.92 / 239.67 | 175 / 177 | 0 / 0 | 30 / 29 |
| load | free | 101/13 | 0 / 29 | 0 / 29 | 150.17 / 163.33 | 159 / 105 | 0 / 0 | 24 / 23 |
| load | free | 101/15 | 0 / 29 | 0 / 18 | 303.58 / 188.83 | 138 / 178 | 0 / 0 | 17 / 15 |
| load | free | 102/2 | 0 / 46 | 0 / 18 | 82.58 / 60.67 | 68 / 35 | 0 / 0 | 50 / 55 |
| load | free | 102/9 | 0 / 51 | 0 / 32 | 263.08 / 94.83 | 244 / 109 | 0 / 0 | 12 / 36 |
| load | free | 102/16 | 0 / 69 | 0 / 24 | 275.42 / 148.67 | 119 / 176 | 0 / 0 | 28 / 13 |
| load | free | 102/20 | 0 / 38 | 0 / 16 | 214.75 / 185.33 | 79 / 99 | 0 / 0 | 1 / 1 |
| load | free | 103/2 | 0 / 143 | 0 / 39 | 13.92 / 60.17 | 76 / 112 | 0 / 0 | 46 / 28 |
| load | free | 103/3 | 0 / 39 | 0 / 26 | 18.58 / 3.5 | 129 / 56 | 0 / 0 | 45 / 61 |
| load | free | 103/7 | 0 / 96 | 0 / 32 | 91.08 / 72.75 | 121 / 118 | 0 / 0 | 30 / 42 |
| load | free | 103/8 | 0 / 132 | 0 / 47 | 22.0 / 7.83 | 155 / 88 | 0 / 0 | 34 / 56 |
| load | free | 103/26 | 0 / 171 | 0 / 136 | 210.67 / 82.42 | 119 / 121 | 0 / 0 | 41 / 49 |
| load | free | 103/27 | 0 / 225 | 0 / 37 | 486.92 / 217.42 | 176 / 173 | 0 / 0 | 11 / 26 |
| both | free | 1/19 | 264 / 51 | 181 / 19 | 254.58 / 401.17 | 200 / 225 | 0 / 0 | 25 / 14 |
| both | free | 41/21 | 205 / 26 | 60 / 18 | 328.0 / 483.75 | 149 / 161 | 0 / 0 | 22 / 27 |
| both | free | 41/23 | 294 / 62 | 294 / 11 | 217.92 / 378.92 | 131 / 126 | 0 / 0 | 80 / 102 |
| both | free | 101/8 | 113 / 86 | 113 / 44 | 274.25 / 391.42 | 132 / 213 | 0 / 0 | 14 / 11 |
| both | free | 101/10 | 0 / 10 | 0 / 9 | 525.33 / 475.0 | 202 / 156 | 0 / 0 | 6 / 10 |
| both | free | 101/13 | 0 / 16 | 0 / 7 | 150.17 / 194.75 | 159 / 168 | 0 / 0 | 24 / 24 |
| both | free | 102/21 | 0 / 0 | 0 / 0 | 363.58 / 383.92 | 163 / 190 | 7 / 7 | 40 / 40 |
| both | free | 102/24 | 89 / 40 | 89 / 13 | 274.83 / 394.58 | 102 / 164 | 0 / 0 | 33 / 26 |
| both | free | 102/28 | 131 / 78 | 72 / 17 | 289.92 / 572.75 | 143 / 247 | 0 / 6 | 34 / 24 |
| both | free | 103/25 | 278 / 57 | 147 / 15 | 271.42 / 375.25 | 187 / 242 | 0 / 0 | 16 / 8 |
| both | free | 103/27 | 0 / 76 | 0 / 30 | 486.92 / 909.67 | 176 / 175 | 0 / 0 | 11 / 23 |
| slower | free | 1/2 | 0 / 0 | 0 / 0 | 243.42 / 472.0 | 110 / 157 | 0 / 0 | 47 / 49 |
| slower | free | 1/9 | 0 / 63 | 0 / 37 | 289.42 / 559.0 | 158 / 153 | 0 / 6 | 30 / 40 |
| slower | free | 1/14 | 189 / 96 | 189 / 38 | 151.5 / 409.0 | 92 / 111 | 0 / 0 | 51 / 70 |
| slower | free | 1/19 | 264 / 132 | 181 / 30 | 254.58 / 618.92 | 200 / 221 | 0 / 0 | 25 / 14 |
| slower | free | 1/27 | 323 / 117 | 164 / 20 | 310.33 / 711.0 | 221 / 286 | 0 / 0 | 16 / 12 |
| slower | free | 41/22 | 298 / 20 | 298 / 7 | 285.58 / 472.58 | 182 / 194 | 0 / 0 | 24 / 25 |
| slower | free | 41/23 | 294 / 60 | 294 / 23 | 217.92 / 371.33 | 131 / 138 | 0 / 0 | 80 / 97 |
| slower | free | 41/28 | 341 / 153 | 341 / 25 | 214.75 / 444.17 | 139 / 227 | 0 / 0 | 46 / 40 |
| slower | free | 101/7 | 0 / 11 | 0 / 11 | 227.83 / 339.33 | 157 / 169 | 0 / 0 | 20 / 29 |
| slower | free | 101/8 | 113 / 85 | 113 / 37 | 274.25 / 401.08 | 132 / 188 | 0 / 0 | 14 / 14 |
| slower | free | 101/9 | 0 / 0 | 0 / 0 | 357.92 / 369.33 | 175 / 167 | 0 / 0 | 30 / 32 |
| slower | free | 101/15 | 0 / 27 | 0 / 12 | 303.58 / 279.25 | 138 / 153 | 0 / 0 | 17 / 13 |
| slower | free | 102/5 | 0 / 0 | 0 / 0 | 131.25 / 388.33 | 157 / 203 | 0 / 0 | 31 / 45 |
| slower | free | 102/9 | 0 / 71 | 0 / 12 | 263.08 / 329.67 | 244 / 222 | 0 / 0 | 12 / 26 |
| slower | free | 102/11 | 0 / 0 | 0 / 0 | 199.17 / 468.08 | 122 / 131 | 7 / 25 | 48 / 60 |
| slower | free | 102/13 | 54 / 43 | 54 / 8 | 249.42 / 506.58 | 142 / 171 | 0 / 0 | 43 / 55 |
| slower | free | 102/16 | 0 / 19 | 0 / 11 | 275.42 / 227.33 | 119 / 87 | 0 / 0 | 28 / 17 |
| slower | free | 102/20 | 0 / 25 | 0 / 11 | 214.75 / 308.83 | 79 / 129 | 0 / 0 | 1 / 1 |
| slower | free | 102/21 | 0 / 0 | 0 / 0 | 363.58 / 539.42 | 163 / 189 | 7 / 7 | 40 / 29 |
| slower | free | 102/24 | 89 / 18 | 89 / 4 | 274.83 / 439.58 | 102 / 232 | 0 / 0 | 33 / 20 |
| slower | free | 102/27 | 338 / 148 | 338 / 48 | 212.5 / 563.83 | 144 / 264 | 0 / 0 | 51 / 17 |
| slower | free | 102/28 | 131 / 73 | 72 / 15 | 289.92 / 628.0 | 143 / 255 | 0 / 0 | 34 / 20 |
| slower | free | 103/20 | 328 / 103 | 328 / 28 | 172.0 / 402.17 | 112 / 164 | 0 / 0 | 21 / 22 |
| slower | free | 103/22 | 48 / 83 | 48 / 28 | 24.33 / 460.08 | 149 / 201 | 0 / 0 | 91 / 18 |
| slower | free | 103/27 | 0 / 50 | 0 / 23 | 486.92 / 819.33 | 176 / 111 | 0 / 0 | 11 / 25 |
| slower | free | 103/29 | 234 / 31 | 124 / 16 | 314.92 / 506.25 | 121 / 191 | 0 / 0 | 17 / 11 |
| feedback | assigned | 1/1 | 40 / 34 | 4 / 7 | 14.75 / 9.33 | 4 / 1 | 0 / 0 | 31 / 31 |
| feedback | assigned | 1/2 | 3 / 49 | 2 / 25 | 13.75 / 52.42 | 0 / 4 | 0 / 0 | 48 / 52 |
| feedback | assigned | 41/0 | 30 / 226 | 2 / 188 | 0.08 / 31.58 | 0 / 12 | 0 / 0 | 174 / 136 |
| feedback | assigned | 102/1 | 32 / 32 | 6 / 7 | 9.0 / 7.25 | 2 / 0 | 0 / 0 | 29 / 36 |
| feedback | free | 1/26 | 298 / 300 | 153 / 170 | 333.75 / 530.5 | 75 / 82 | 0 / 0 | 0 / 0 |
| feedback | free | 1/27 | 255 / 248 | 118 / 177 | 141.83 / 387.0 | 288 / 223 | 0 / 6 | 12 / 11 |
| feedback | free | 41/29 | 294 / 280 | 294 / 280 | 310.83 / 497.17 | 235 / 260 | 0 / 0 | 11 / 14 |
| feedback | free | 73/26 | 0 / 16 | 0 / 9 | 348.92 / 223.33 | 160 / 117 | 0 / 0 | 13 / 19 |
| feedback | free | 73/28 | 0 / 9 | 0 / 7 | 296.58 / 237.75 | 262 / 211 | 14 / 0 | 6 / 12 |
| feedback | free | 101/10 | 0 / 0 | 0 / 0 | 349.0 / 371.67 | 234 / 182 | 0 / 0 | 5 / 5 |
| feedback | free | 101/19 | 0 / 12 | 0 / 12 | 263.67 / 355.75 | 112 / 124 | 0 / 0 | 18 / 32 |
| feedback | free | 102/9 | 51 / 133 | 32 / 108 | 94.83 / 367.58 | 109 / 229 | 0 / 0 | 36 / 21 |
| feedback | free | 102/19 | 0 / 7 | 0 / 7 | 89.83 / 150.17 | 60 / 85 | 0 / 0 | 20 / 39 |
| feedback | free | 102/22 | 0 / 0 | 0 / 0 | 239.08 / 399.33 | 216 / 202 | 0 / 0 | 17 / 18 |
| feedback | free | 102/27 | 322 / 327 | 189 / 229 | 198.33 / 424.33 | 200 / 188 | 0 / 0 | 31 / 26 |
| feedback | free | 102/28 | 200 / 263 | 83 / 151 | 264.58 / 557.17 | 188 / 232 | 6 / 0 | 21 / 19 |
| feedback | free | 103/19 | 281 / 277 | 176 / 155 | 114.5 / 376.58 | 130 / 188 | 0 / 0 | 39 / 17 |
| feedback | free | 103/27 | 225 / 139 | 37 / 36 | 217.42 / 390.42 | 173 / 145 | 0 / 0 | 26 / 23 |

### Duty and food access

Six assigned villages. Coverage is guard group hours and attendance counts demanded posts. Clerk service shows staffed hours and the subset with food. Bulk counts take-home portions and failures count rejected meal settlements at 6. Free has no designated counter or guard groups.

| Arm | Covered/required | Attended/demand | 6 | 28 | 29 | Meals | Bulk | Failures |
|---|---|---|---|---|---|---|---|---|
| control | 43729.75 / 52560.0 | 43729.75 / 52560.0 | 3538.33 / 3316.33 | 3334.25 / 3022.42 | 3242.92 / 2931.5 | 4168 | 2712 | 31 |
| meal | 43889.92 / 52560.0 | 43889.92 / 52560.0 | 4055.33 / 3782.17 | 3469.08 / 3076.33 | 3197.0 / 2828.67 | 4298 | 3102 | 73 |
| load | 44234.0 / 52560.0 | 44234.0 / 52560.0 | 4128.58 / 3935.75 | 3366.67 / 3078.83 | 3265.83 / 3009.08 | 4455 | 2938 | 37 |
| both | 44050.17 / 52560.0 | 44050.17 / 52560.0 | 4061.5 / 4049.83 | 3353.17 / 3343.83 | 3241.5 / 3226.33 | 4255 | 3116 | 49 |
| slower | 43749.92 / 52560.0 | 43749.92 / 52560.0 | 3668.5 / 3520.42 | 3363.5 / 3135.17 | 3242.75 / 3030.58 | 4216 | 2758 | 48 |

As in #3291, late and absent use complete windows with two hours on both sides. Delay totals late appearances in hours. First stationary routine presence at the post or near the counter measures arrival, not a sale. Other columns use all five-minute marks including partial windows. On and off show critical hunger hours. Own and none split out critical hours on duty with personal food or without either a personal or household portion. Sleep counts hours asleep during duty.

| Arm | Group | Shifts | Late | Absent | Delay | On/off | Own/none | Sleep |
|---|---|---|---|---|---|---|---|---|
| control | guards | 6564 | 4190 | 912 | 1224.17 | 30.67 / 98.25 | 0.75 / 29.92 | 29.25 |
| control | 6 | 2184 | 1546 | 638 | 6133.75 | 1.92 / 2.33 | 1.25 / 0.58 | 7432.75 |
| control | 28 | 1100 | 1049 | 51 | 656.75 | 3.67 / 18.92 | 3.67 / 0.0 | 486.5 |
| control | 29 | 1088 | 1041 | 47 | 723.92 | 9.33 / 63.58 | 6.17 / 3.17 | 476.25 |
| meal | guards | 6564 | 4192 | 878 | 1297.5 | 20.08 / 108.67 | 0.75 / 19.33 | 33.67 |
| meal | 6 | 2184 | 1707 | 477 | 6646.33 | 3.5 / 1.42 | 3.0 / 0.08 | 7264.67 |
| meal | 28 | 1100 | 1067 | 33 | 653.33 | 2.5 / 19.83 | 2.25 / 0.0 | 389.33 |
| meal | 29 | 1087 | 1024 | 63 | 687.08 | 8.92 / 39.42 | 4.17 / 4.75 | 548.92 |
| load | guards | 6564 | 4332 | 835 | 1311.25 | 32.92 / 140.33 | 0.25 / 32.25 | 23.92 |
| load | 6 | 2184 | 1629 | 555 | 6313.83 | 1.83 / 2.25 | 0.83 / 0.0 | 7255.17 |
| load | 28 | 1103 | 1060 | 43 | 669.58 | 4.5 / 14.0 | 4.5 / 0.0 | 453.25 |
| load | 29 | 1084 | 1034 | 50 | 672.58 | 10.5 / 36.08 | 8.42 / 1.67 | 452.75 |
| both | guards | 6564 | 4194 | 858 | 1316.67 | 23.58 / 103.67 | 0.42 / 23.17 | 27.0 |
| both | 6 | 2184 | 1662 | 522 | 6373.33 | 1.25 / 1.08 | 0.42 / 0.42 | 7268.17 |
| both | 28 | 1094 | 1064 | 30 | 708.0 | 3.83 / 2.25 | 3.83 / 0.0 | 462.08 |
| both | 29 | 1095 | 1042 | 53 | 704.33 | 5.25 / 15.67 | 4.75 / 0.5 | 524.58 |
| slower | guards | 6564 | 4262 | 895 | 1331.17 | 58.58 / 113.67 | 0.58 / 58.0 | 22.25 |
| slower | 6 | 2184 | 1604 | 580 | 6473.42 | 1.67 / 0.17 | 0.0 / 1.67 | 7336.17 |
| slower | 28 | 1098 | 1066 | 32 | 701.0 | 1.58 / 2.83 | 1.58 / 0.0 | 433.67 |
| slower | 29 | 1091 | 1031 | 60 | 684.92 | 7.0 / 17.92 | 5.75 / 1.25 | 517.42 |

Fix annual cohorts in control by seed and slot. Any and Half+ bought at least one or at least half their retail portions at 6 respectively. Partnered counts unique residents with a partner at a daily close. Worse counts more critical hours than control. Fast counts days without any energy intake, not skipped scheduled meals. Low counts depleted closes, Clear counts ever-depleted residents clear at the last seven closes. Unmet is in thousands of kcal. Sleep and work are hours. Wages include work, shift and private coin payments. Sales count gross shop, goods and peer receipts. Fewer counts residents obtaining fewer portions at 6.

| Layout | Arm | Group | N | Hunger-h | Worse | Fast | Low | Clear | Unmet | Sleep | Work | Wages | Sales | At-6 | Fewer |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | guards | 18 | 128.92 | 0 | 0 | 0 | 0 | 0.0 | 45269.42 | 55361.25 | 161319 | 11427 | 791 | 0 |
| assigned | control | 6 | 6 | 4.25 | 0 | 0 | 26 | 0 | 5.8 | 14784.5 | 11140.75 | 0 | 56315 | 0 | 0 |
| assigned | control | 28 | 6 | 22.58 | 0 | 0 | 591 | 1 | 188.8 | 14765.08 | 4800.17 | 20295 | 10830 | 320 | 0 |
| assigned | control | 29 | 6 | 72.92 | 0 | 0 | 304 | 1 | 65.8 | 15470.5 | 5319.58 | 19705 | 11704 | 310 | 0 |
| assigned | control | Any | 162 | 3042.67 | 0 | 2 | 10473 | 14 | 4306.1 | 412118.83 | 298197.5 | 183483 | 709890 | 6880 | 0 |
| assigned | control | Half+ | 17 | 1081.25 | 0 | 0 | 1025 | 1 | 555.9 | 43426.67 | 29561.42 | 17976 | 223641 | 1427 | 0 |
| assigned | control | Partnered | 180 | 3363.08 | 0 | 2 | 11596 | 16 | 5017.8 | 456415.08 | 348837.5 | 201396 | 820978 | 6880 | 0 |
| assigned | meal | guards | 18 | 128.75 | 6 | 0 | 0 | 0 | 0.0 | 45273.33 | 55418.0 | 161216 | 11943 | 818 | 6 |
| assigned | meal | 6 | 6 | 4.92 | 2 | 0 | 0 | 0 | 0.0 | 14793.33 | 10247.33 | 0 | 58672 | 0 | 0 |
| assigned | meal | 28 | 6 | 22.33 | 2 | 0 | 3 | 1 | 3.3 | 14814.67 | 4835.33 | 21101 | 10498 | 438 | 2 |
| assigned | meal | 29 | 6 | 48.33 | 3 | 0 | 0 | 0 | 0.5 | 15480.67 | 5462.25 | 19425 | 12573 | 341 | 2 |
| assigned | meal | Any | 162 | 2702.0 | 67 | 0 | 664 | 19 | 1108.9 | 411436.42 | 297329.92 | 183952 | 721422 | 7395 | 60 |
| assigned | meal | Half+ | 17 | 737.17 | 7 | 0 | 93 | 1 | 102.7 | 43374.08 | 28865.08 | 17962 | 226972 | 1540 | 4 |
| assigned | meal | Partnered | 180 | 3018.58 | 74 | 0 | 1011 | 22 | 1353.8 | 455737.75 | 347577.83 | 201819 | 835411 | 7400 | 60 |
| assigned | load | guards | 18 | 173.25 | 9 | 0 | 0 | 0 | 0.0 | 45275.92 | 55820.5 | 161283 | 13154 | 872 | 4 |
| assigned | load | 6 | 6 | 4.08 | 3 | 0 | 117 | 0 | 20.1 | 14754.58 | 10716.08 | 0 | 58171 | 0 | 0 |
| assigned | load | 28 | 6 | 18.5 | 2 | 0 | 657 | 2 | 122.0 | 14815.92 | 4581.67 | 20489 | 10970 | 327 | 1 |
| assigned | load | 29 | 6 | 46.58 | 4 | 0 | 280 | 0 | 17.5 | 15484.25 | 5373.42 | 19831 | 12501 | 378 | 2 |
| assigned | load | Any | 162 | 3261.33 | 90 | 2 | 9726 | 19 | 2825.0 | 411588.17 | 296584.17 | 183779 | 699244 | 7386 | 56 |
| assigned | load | Half+ | 17 | 652.58 | 8 | 0 | 891 | 0 | 265.5 | 43352.08 | 28528.17 | 17981 | 222562 | 1604 | 6 |
| assigned | load | Partnered | 180 | 3573.83 | 99 | 2 | 10969 | 22 | 3472.5 | 455854.17 | 346652.33 | 201680 | 812229 | 7393 | 56 |
| assigned | both | guards | 18 | 127.25 | 8 | 0 | 0 | 0 | 0.0 | 45282.42 | 55571.0 | 161308 | 12303 | 801 | 6 |
| assigned | both | 6 | 6 | 2.33 | 2 | 0 | 0 | 0 | 0.0 | 14792.42 | 10696.25 | 0 | 57876 | 0 | 0 |
| assigned | both | 28 | 6 | 6.08 | 2 | 0 | 1 | 1 | 2.5 | 14777.0 | 4842.67 | 20414 | 10687 | 393 | 1 |
| assigned | both | 29 | 6 | 20.92 | 2 | 0 | 0 | 0 | 0.8 | 15435.17 | 5404.75 | 19675 | 12650 | 382 | 2 |
| assigned | both | Any | 162 | 2953.42 | 75 | 2 | 592 | 16 | 1104.2 | 411466.17 | 298065.17 | 183582 | 708552 | 7360 | 67 |
| assigned | both | Half+ | 17 | 893.83 | 8 | 0 | 195 | 3 | 172.5 | 43393.17 | 29270.17 | 17958 | 220358 | 1528 | 5 |
| assigned | both | Partnered | 180 | 3350.92 | 81 | 2 | 970 | 19 | 1427.9 | 455766.42 | 348016.92 | 201474 | 821608 | 7371 | 67 |
| assigned | slower | guards | 18 | 172.25 | 9 | 0 | 0 | 0 | 0.0 | 45275.5 | 55604.17 | 161291 | 12507 | 779 | 8 |
| assigned | slower | 6 | 6 | 1.83 | 2 | 0 | 0 | 0 | 0.0 | 14804.25 | 11278.83 | 0 | 57266 | 0 | 0 |
| assigned | slower | 28 | 6 | 4.42 | 2 | 0 | 1 | 1 | 3.3 | 14769.42 | 4860.58 | 20472 | 11316 | 338 | 1 |
| assigned | slower | 29 | 6 | 24.92 | 1 | 0 | 0 | 0 | 0.4 | 15443.67 | 5322.75 | 19694 | 12293 | 304 | 3 |
| assigned | slower | Any | 162 | 2771.42 | 65 | 2 | 845 | 22 | 1195.4 | 411407.08 | 296892.5 | 183630 | 715497 | 6966 | 73 |
| assigned | slower | Half+ | 17 | 816.0 | 9 | 0 | 224 | 3 | 139.3 | 43381.0 | 29420.58 | 17942 | 222705 | 1488 | 6 |
| assigned | slower | Partnered | 180 | 3201.33 | 70 | 2 | 1230 | 26 | 1583.3 | 455721.67 | 347748.83 | 201534 | 826893 | 6974 | 73 |
| free | control | 73/19 | 1 | 814.75 | 0 | 11 | 135 | 0 | 184.9 | 2431.0 | 1240.75 | 0 | 10852 | 0 | 0 |
| free | control | 73/20 | 1 | 177.17 | 0 | 2 | 0 | 0 | 0.0 | 2647.25 | 1779.58 | 0 | 2870 | 0 | 0 |
| free | control | 101/27 | 1 | 626.25 | 0 | 6 | 322 | 0 | 180.1 | 2622.25 | 1174.67 | 0 | 10700 | 0 | 0 |
| free | control | Partnered | 180 | 43247.08 | 0 | 259 | 22832 | 8 | 11755.2 | 463775.83 | 295015.17 | 94 | 378241 | 0 | 0 |
| free | meal | 73/19 | 1 | 321.5 | 0 | 7 | 34 | 0 | 58.6 | 2433.58 | 959.25 | 0 | 10976 | 0 | 0 |
| free | meal | 73/20 | 1 | 93.25 | 0 | 0 | 0 | 0 | 0.0 | 2632.17 | 1895.92 | 0 | 3120 | 0 | 0 |
| free | meal | 101/27 | 1 | 1170.83 | 1 | 26 | 167 | 0 | 152.1 | 2610.25 | 1372.42 | 0 | 10515 | 0 | 0 |
| free | meal | Partnered | 180 | 42581.5 | 89 | 221 | 5900 | 36 | 2823.8 | 461918.92 | 293851.75 | 401 | 393769 | 0 | 0 |
| free | load | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | load | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | load | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | load | Partnered | 180 | 20687.33 | 10 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |
| free | both | 73/19 | 1 | 183.08 | 0 | 1 | 41 | 0 | 28.5 | 2433.83 | 884.75 | 0 | 9873 | 0 | 0 |
| free | both | 73/20 | 1 | 90.25 | 0 | 0 | 0 | 0 | 0.0 | 2624.83 | 1776.67 | 0 | 2952 | 0 | 0 |
| free | both | 101/27 | 1 | 909.0 | 1 | 13 | 135 | 0 | 99.6 | 2618.67 | 975.75 | 0 | 10913 | 0 | 0 |
| free | both | Partnered | 180 | 38916.0 | 83 | 190 | 5517 | 29 | 2530.5 | 461809.92 | 293792.25 | 128 | 402340 | 0 | 0 |
| free | slower | 73/19 | 1 | 75.92 | 0 | 0 | 15 | 0 | 9.4 | 2435.42 | 791.67 | 0 | 11074 | 0 | 0 |
| free | slower | 73/20 | 1 | 28.83 | 0 | 0 | 0 | 0 | 0.0 | 2634.25 | 1912.92 | 0 | 3543 | 0 | 0 |
| free | slower | 101/27 | 1 | 965.5 | 1 | 15 | 132 | 0 | 101.6 | 2612.92 | 1075.0 | 0 | 10537 | 0 | 0 |
| free | slower | Partnered | 180 | 49029.5 | 109 | 246 | 7198 | 23 | 2926.0 | 461317.75 | 293632.83 | 236 | 377283 | 0 | 0 |

Distinct pairs at control closes. Opposed counts one partner gaining and one losing on annual hunger. Show the largest individual loss among opposed pairs when available, shared closes in both arms and both hunger changes in hours. Residents can change partners.

| Layout | Arm | Pairs | Opposed | Seed/slots | Closes | First | Second |
|---|---|---|---|---|---|---|---|
| assigned | meal | 190 | 72 | 41/11+13 | 20 / 20 | 171.17 | -1.83 |
| assigned | load | 190 | 79 | 101/23+26 | 56 / 46 | -37.58 | 87.67 |
| assigned | both | 190 | 87 | 41/11+13 | 20 / 29 | 81.58 | -3.25 |
| assigned | slower | 190 | 77 | 41/11+13 | 20 / 29 | 134.67 | -3.25 |
| free | meal | 246 | 108 | 101/17+27 | 132 / 98 | -122.92 | 544.58 |
| free | load | 246 | 19 | 101/7+8 | 9 / 9 | 77.92 | -118.92 |
| free | both | 246 | 108 | 103/26+27 | 11 / 0 | -114.58 | 422.75 |
| free | slower | 246 | 98 | 103/22+25 | 10 / 0 | 435.75 | -40.92 |
