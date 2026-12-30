# Can workers prepare for a shift? (#3291)

**Keep v10.** Eating before departure added 272.75 hours of guard
coverage but shifted hunger outside duty. Total guard critical time
rose from 128.92 to 145 hours. Eating on site lost 18.58 covered
hours and increased hunger both on and off shift.

Guards had personal stock during only 45 minutes of 30.67 critical
hours on shift in the control. Earlier use can still matter. Both
relief clerks together went from 13 to 1.08 critical hours in their
complete service windows with carry. Among the 17 customers relying
on this shop for at least half their retail portions, hunger fell
by 341.50 hours. Yet six of them worsened and the wider group of
162 buyers suffered 346 more hours. More meals sold did not guarantee
broader access.

Next, separate [appetite from energy depletion](#what-critical-hunger-measures)
before changing work priorities again. Check whether a relief clerk
with enough daily intake needs different meal timing or more food.

## Paired experiment

Base `016dc3bc93e23fc5b9a80ef3e9a98661f3e8ce7a`, [v10](society-village.md#current-v10).
Teacher, strict economy, 30 residents, assigned and free villages,
seeds 1, 41, 73, 101, 102, 103. Use [the village runner](../scripts/society_village.py)
with a temporary decision probe immediately before `Society::act`.
Run each intervention alone for a year. Keep rates, calendars, hiring
and shop stock rules fixed. No new runtime flag. These are forced
priorities at ordinary decisions, not a new voluntary policy.

- **Before** tests whether a resident can prepare in time. Off shift,
  check the next two whole hours for a shift start. Project food to
  the end at the resident's decay rate. If critical or below, take
  the first allowed ration meal in menu order that fits both walks
  and the full meal before opening. Use existing personal or household
  access. No retail diversion.
- **Carry** tests whether a portion already in personal inventory
  can help on site. At or below low food, stationary in routine on
  a scheduled guard post or at the counter or its vicinity, require
  a routine first option, a free menu slot and spare point capacity.
  Prioritize a private eat_ration at the current point with zero walk.
  Use normal duration, interruptions and stock settlement. Eating
  takes time away from duty. No packing from home or employer subsidy.

Forecast before running: earlier meals might reduce hunger but delay
arrival. Eating at the post risks lost coverage. Reject lost coverage,
displaced hunger, new severe cases, individual increases of 365 hours,
lost passes or broken accounting or replay. Compare with #3038
(39,049.58 assigned and 811,012.08 free critical hours, zero passes)
for historical scale only. The increase from 9.08 to 62.50 hours of
on-shift hunger with 1,058 more covered hours motivated this test
under [v9](society-rollup.md). Recompute effects against v10.

The instrumented control reproduced the prior village files apart
from diagnostic events. Both trials repeated seed 101 byte for byte
in both layouts. All six free worlds reproduced the control including
events in each trial. No independent validation seeds were used.

### Guard coverage

Annual hours across the six assigned villages. Duty groups cover guards 8–10. Seller and relief service are separate. Free villages had no duty groups in any arm. Hunger counts critical guard person-hours during and outside assigned shifts. Travel counts all movement on shift. Missing hours exclude vacant slots and use the journal's priority order. They do not measure late arrivals.

| Arm | Required | Covered | Vacant | Demand | Attended | Hunger on / off | Travel | Missing by sleep / hunger / no route / travel / other |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| current | 52560.00 | 43729.75 | 0.00 | 52560.00 | 43729.75 | 30.67 / 98.25 | 597.67 | 31.08 / 8.58 / 0.00 / 594.67 / 8195.92 |
| before | 52560.00 | 44002.50 | 0.00 | 52560.00 | 44002.50 | 23.33 / 121.67 | 623.08 | 24.92 / 7.08 / 0.00 / 621.00 / 7904.50 |
| carry | 52560.00 | 43711.17 | 0.00 | 52560.00 | 43711.17 | 34.33 / 121.33 | 611.67 | 34.00 / 5.67 / 0.00 / 608.17 / 8201.00 |

Coverage by seed in current / before / carry order. Each change shows cumulative hours relative to current through days 7, 30 and 365.

| Seed | Covered h | Before Δ | Carry Δ | On-shift hunger h |
| --- | --- | --- | --- | --- |
| 1 | 8013.50 / 8187.50 / 7837.67 | 6.50 / -11.08 / 174.00 | 6.83 / -41.17 / -175.83 | 1.83 / 1.83 / 0.00 |
| 41 | 7476.33 / 7623.25 / 7450.33 | 8.92 / 23.58 / 146.92 | 2.42 / 1.92 / -26.00 | 0.33 / 0.08 / 2.67 |
| 73 | 7097.33 / 7135.42 / 6923.17 | 16.83 / 47.42 / 38.08 | 15.83 / 86.58 / -174.17 | 5.00 / 0.50 / 3.25 |
| 101 | 7077.00 / 7096.42 / 7109.67 | -38.08 / -118.00 / 19.42 | 15.33 / 26.08 / 32.67 | 23.50 / 20.08 / 22.17 |
| 102 | 7804.17 / 7770.08 / 7825.50 | -2.75 / 74.33 / -34.08 | -1.75 / 97.83 / 21.33 | 0.00 / 0.58 / 0.00 |
| 103 | 6261.42 / 6189.83 / 6564.83 | 7.92 / 70.92 / -71.58 | 22.92 / 88.17 / 303.42 | 0.00 / 0.25 / 6.25 |

- Before gained 5192.75 h over 1082 village-days and lost 4920.00 h over 1056 others. The largest loss was 22.83 h in seed 103 on day 233.
- Carry gained 5341.33 h over 1026 village-days and lost 5359.92 h over 1096 others. The largest loss was 23.83 h in seed 101 on day 77.

### Arrival and access

Use five-minute samples for complete shifts with two hours on each
side. Guards start at 06, 14 and 22 for eight hours. Observe 6 from
08 to 18 and the designated relief from 18 to 22. These are service
windows. A relief slot can change across arms. Late counts first
stationary routine presence after opening at the scheduled guard
post or at or near the counter. Absent means no such sample. Delay
sums lateness only among appearances. This proximity test cannot
prove a sale was possible. Use the separate service journal below.

Overrides count changed decisions across the full year. Immediate
counts a ration debit at the same instant, so a walk can separate a
decision from settlement. All 1,577 carry choices debited immediately.
Phase columns are hours. Hungry+own is the overlap of critical food
and personal stock. No-ration excludes household access too.

| Arm | Group | Overrides | Immediate | Shifts | Late | Absent | Delay-h |
|---|---|---|---|---|---|---|---|
| current | guards | 0 | 0 | 6564 | 4190 | 912 | 1224.17 |
| current | 6 | 0 | 0 | 2184 | 1546 | 638 | 6133.75 |
| current | 28 | 0 | 0 | 1100 | 1049 | 51 | 656.75 |
| current | 29 | 0 | 0 | 1088 | 1041 | 47 | 723.92 |
| before | guards | 103 | 82 | 6564 | 4254 | 850 | 1417.5 |
| before | 6 | 1372 | 1299 | 2184 | 1696 | 488 | 6352.0 |
| before | 28 | 338 | 310 | 1125 | 1059 | 66 | 612.83 |
| before | 29 | 217 | 205 | 1061 | 1008 | 53 | 658.5 |
| carry | guards | 643 | 643 | 6564 | 4250 | 901 | 1231.42 |
| carry | 6 | 97 | 97 | 2184 | 1640 | 544 | 6111.83 |
| carry | 28 | 427 | 427 | 1101 | 1060 | 41 | 683.08 |
| carry | 29 | 410 | 410 | 1086 | 1037 | 49 | 691.42 |

| Arm | Group | Phase | Hours | Hungry | Hungry+own | Own | No-ration | Travelling | Sleeping |
|---|---|---|---|---|---|---|---|---|---|
| current | guards | pre | 13128.0 | 0.0 | 0.0 | 12393.92 | 194.58 | 573.83 | 567.0 |
| current | guards | on | 52512.0 | 30.67 | 0.75 | 50203.58 | 610.08 | 596.92 | 29.25 |
| current | guards | post | 13128.0 | 70.42 | 46.75 | 12030.33 | 261.5 | 773.58 | 4225.0 |
| current | 6 | pre | 4368.0 | 0.17 | 0.17 | 2920.25 | 209.75 | 289.33 | 1141.08 |
| current | 6 | on | 21840.0 | 1.92 | 1.25 | 11549.25 | 731.17 | 1991.92 | 7432.75 |
| current | 6 | post | 4368.0 | 0.08 | 0.08 | 2421.58 | 212.0 | 395.58 | 775.75 |
| current | 28 | pre | 2200.0 | 0.42 | 0.42 | 1998.58 | 37.25 | 135.08 | 486.92 |
| current | 28 | on | 4400.0 | 3.67 | 3.67 | 3990.25 | 65.17 | 90.5 | 486.5 |
| current | 28 | post | 2200.0 | 0.92 | 0.92 | 2153.17 | 9.75 | 187.58 | 329.0 |
| current | 29 | pre | 2176.0 | 0.0 | 0.0 | 1889.92 | 110.42 | 97.0 | 557.5 |
| current | 29 | on | 4352.0 | 9.33 | 6.17 | 3813.25 | 177.58 | 100.0 | 476.25 |
| current | 29 | post | 2176.0 | 1.42 | 1.25 | 2114.42 | 15.42 | 174.42 | 331.42 |
| before | guards | pre | 13128.0 | 0.0 | 0.0 | 12318.5 | 289.67 | 594.17 | 588.25 |
| before | guards | on | 52512.0 | 23.33 | 0.17 | 49939.67 | 961.67 | 622.25 | 23.83 |
| before | guards | post | 13128.0 | 66.33 | 41.92 | 11934.75 | 396.33 | 785.75 | 4184.42 |
| before | 6 | pre | 4368.0 | 0.33 | 0.0 | 2284.17 | 612.92 | 304.33 | 1070.17 |
| before | 6 | on | 21840.0 | 9.33 | 0.0 | 9577.42 | 2060.75 | 1944.67 | 7547.17 |
| before | 6 | post | 4368.0 | 2.17 | 0.0 | 2456.67 | 433.08 | 404.5 | 794.08 |
| before | 28 | pre | 2250.0 | 0.0 | 0.0 | 2038.42 | 21.42 | 147.5 | 467.92 |
| before | 28 | on | 4500.0 | 0.17 | 0.17 | 4125.92 | 32.58 | 90.08 | 492.75 |
| before | 28 | post | 2250.0 | 0.58 | 0.58 | 2196.67 | 11.5 | 210.83 | 358.17 |
| before | 29 | pre | 2122.0 | 2.0 | 0.0 | 1722.5 | 107.67 | 102.58 | 510.33 |
| before | 29 | on | 4244.0 | 7.58 | 1.42 | 3546.42 | 137.83 | 87.67 | 500.58 |
| before | 29 | post | 2122.0 | 3.25 | 1.42 | 2053.33 | 17.25 | 169.67 | 302.83 |
| carry | guards | pre | 13128.0 | 1.92 | 0.0 | 12422.92 | 267.5 | 577.75 | 537.42 |
| carry | guards | on | 52512.0 | 34.33 | 0.08 | 50362.83 | 835.42 | 611.08 | 31.42 |
| carry | guards | post | 13128.0 | 67.83 | 34.75 | 11964.42 | 367.0 | 792.0 | 4344.17 |
| carry | 6 | pre | 4368.0 | 1.08 | 0.0 | 2980.67 | 318.5 | 266.5 | 1207.75 |
| carry | 6 | on | 21840.0 | 3.25 | 1.92 | 11778.58 | 1260.17 | 1947.58 | 7198.92 |
| carry | 6 | post | 4368.0 | 0.42 | 0.0 | 2553.25 | 283.83 | 417.75 | 711.58 |
| carry | 28 | pre | 2202.0 | 1.0 | 1.0 | 1887.33 | 40.92 | 125.67 | 550.25 |
| carry | 28 | on | 4404.0 | 0.5 | 0.5 | 3733.08 | 73.92 | 93.33 | 455.33 |
| carry | 28 | post | 2202.0 | 0.0 | 0.0 | 2141.0 | 9.67 | 222.33 | 294.08 |
| carry | 29 | pre | 2172.0 | 0.0 | 0.0 | 1822.08 | 37.92 | 92.58 | 520.58 |
| carry | 29 | on | 4344.0 | 0.58 | 0.58 | 3553.33 | 78.5 | 89.83 | 467.75 |
| carry | 29 | post | 2172.0 | 0.0 | 0.0 | 2084.67 | 15.25 | 178.17 | 333.33 |

### Counter service and matched customers

Six worlds per layout. In assigned villages the counter belongs to 6.
Each clerk column shows staffed hours / staffed hours with at least one
portion, sampled every five minutes. Meals are settled, bulk counts
take-home portions, failures are rejected meal settlements targeting 6.
Customers are distinct seed/slot pairs.

| Arm | 6 | 28 | 29 | Meals | Bulk | Failures | Customers |
|---|---|---|---|---|---|---|---|
| current | 3538.33 / 3316.33 | 3334.25 / 3022.42 | 3242.92 / 2931.50 | 4168 | 2712 | 31 | 162 |
| before | 3950.42 / 3699.17 | 3475.00 / 3119.58 | 3227.08 / 2892.75 | 4231 | 2874 | 35 | 154 |
| carry | 3964.17 / 3698.08 | 3229.25 / 2919.00 | 3113.75 / 2769.75 | 4403 | 2924 | 28 | 155 |

Fix cohorts in current. Any bought at least one portion from 6.
Half+ bought at least half their retail portions there. Retail includes
all paid meals and two portions per shop bulk purchase. Lost sums individual
declines at 6 without netting gains. Fewer counts those buyers. Worse
counts increased annual critical food time and Both the intersection.
Eaten includes personal portions, paid meals and fractional forage.
Matched losses can also follow altered income or demand.

| Customers | Arm | N | At 6 | Lost | Fewer | Retail | Eaten | Hunger h | Worse | Both | Worst loss h |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Any | current | 162 | 6880 | 0 | 0 | 41314 | 167800.3 | 3042.67 | 0 | 0 | – |
| Half+ | current | 17 | 1427 | 0 | 0 | 2022 | 16869.7 | 1081.25 | 0 | 0 | – |
| Any | before | 162 | 7101 | 788 | 82 | 40718 | 167489.5 | 3851.75 | 89 | 50 | 41/27 (+264.25) |
| Half+ | before | 17 | 1430 | 112 | 9 | 2021 | 16861.4 | 1064.25 | 10 | 6 | 101/21 (+62.08) |
| Any | carry | 162 | 7316 | 662 | 81 | 40230 | 167353.9 | 3388.67 | 81 | 44 | 101/20 (+115.58) |
| Half+ | carry | 17 | 1703 | 64 | 7 | 2467 | 16794.6 | 739.75 | 6 | 3 | 103/3 (+1.75) |

Same slots across layouts. Free has no designated counter. Worst shows the largest annual increase by seed/slot.

| Layout | Slot | Arm | Hunger h | Retail | Eaten | Worse | Worst loss h |
|---|---|---|---|---|---|---|---|
| assigned | 6 | current | 4.25 | 1379 | 7482.8 | 0 | – |
| assigned | 28 | current | 22.58 | 2330 | 4973.1 | 0 | – |
| assigned | 29 | current | 72.92 | 2712 | 5139.8 | 0 | – |
| assigned | 6 | before | 12.67 | 1367 | 8151.4 | 2 | 103/6 (+8.58) |
| assigned | 28 | before | 4.42 | 2159 | 4946.4 | 0 | – |
| assigned | 29 | before | 125.92 | 2667 | 5288.4 | 3 | 41/29 (+31.42) |
| assigned | 6 | carry | 5.75 | 1341 | 7372.1 | 4 | 101/6 (+1.25) |
| assigned | 28 | carry | 11.33 | 2276 | 5152.2 | 1 | 73/28 (+6.25) |
| assigned | 29 | carry | 9.58 | 2571 | 5253.5 | 0 | – |
| free | 6 | current | 718.25 | 502 | 6133.2 | 0 | – |
| free | 28 | current | 1596.33 | 333 | 5593.0 | 0 | – |
| free | 29 | current | 2700.92 | 186 | 5481.7 | 0 | – |
| free | 6 | before | 718.25 | 502 | 6133.2 | 0 | – |
| free | 28 | before | 1596.33 | 333 | 5593.0 | 0 | – |
| free | 29 | before | 2700.92 | 186 | 5481.7 | 0 | – |
| free | 6 | carry | 718.25 | 502 | 6133.2 | 0 | – |
| free | 28 | carry | 1596.33 | 333 | 5593.0 | 0 | – |
| free | 29 | carry | 2700.92 | 186 | 5481.7 | 0 | – |

New cases at 365 critical food hours or a loss of at least 365 hours among baseline customers or the three tracked slots.

None.

## Village outcomes

Use [annual criteria and units](society-transfer.md). First Δ is the
first changed daily world row. Poor and Gini are averaged across seeds
in the aggregate. Price is the mean paid per meal. Other needs show
critical person-hours. Free rows repeat exactly and appear once.
Daily ready food including port withdrawals balanced. Weekly wallets,
fiscal flows, work payments and year-end advance and order balances
were checked. Work plus gathering stayed within aggregate person-time.
The five-minute hunger trace reconciled to every resident's journal.

| Layout | Arm | Critical food h at 7 / 30 / 365 | Poor % | Gini | Work h | Price | Meals | Turnover | Gross | Spoiled | Passes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 9.58 / 178.67 / 3363.08 | 5.6 | 0.684 | 348838 | 6.32 | 23699 | 820978 | 258357 | 67153 | 1 |
| assigned | before | 10.58 / 185.08 / 4080.5 | 5.82 | 0.684 | 348153 | 6.32 | 23306 | 819960 | 259307 | 66684 | 1 |
| assigned | carry | 6.83 / 186.67 / 3879.5 | 5.63 | 0.68 | 348238 | 6.31 | 23268 | 811139 | 259038 | 68243 | 0 |
| free | current | 2.08 / 181.58 / 43247.08 | 36.36 | 0.789 | 295015 | 6.65 | 6656 | 378241 | 230196 | 56454 | 0 |

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | current | 48656.5 | 1163.3 | 239.8 | 262.8 | 29.4 | 0.0 | 0.0 |
| assigned | before | 47907.9 | 1190.0 | 115.6 | 244.0 | 26.6 | 0.0 | 0.0 |
| assigned | carry | 50104.0 | 1194.8 | 176.7 | 273.9 | 34.4 | 0.0 | 0.0 |
| free | current | 84151.8 | 33.3 | 37.5 | 90.0 | 3.1 | 0.0 | 0.0 |

| Layout | Seed | Arm | Hunger h at 7 / 30 / 365 | Poor % | Gini | Work h | Gross | Spoiled | Price | Meals | First Δ day | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | current | 5.33 / 9.33 / 362.5 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | - | hunger |
| assigned | 41 | current | 1.0 / 75.75 / 873.25 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | - | poverty |
| assigned | 73 | current | 0.33 / 27.17 / 589.33 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | - | poverty hunger |
| assigned | 101 | current | 2.58 / 27.42 / 638.08 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | - | hunger |
| assigned | 102 | current | 0.0 / 10.92 / 653.92 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | - | hunger |
| assigned | 103 | current | 0.33 / 28.08 / 246.0 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | - | pass |
| assigned | 1 | before | 1.58 / 12.67 / 449.58 | 5.53 | 0.675 | 57776 | 44266 | 11657 | 6.41 | 4264 | 1 | poverty hunger |
| assigned | 41 | before | 0.83 / 67.25 / 980.0 | 7.76 | 0.724 | 58228 | 42623 | 10749 | 6.28 | 3620 | 1 | poverty hunger |
| assigned | 73 | before | 1.5 / 22.67 / 447.17 | 6.7 | 0.706 | 57784 | 43059 | 11195 | 6.28 | 3832 | 2 | poverty hunger |
| assigned | 101 | before | 4.0 / 34.17 / 1262.08 | 7.13 | 0.696 | 58576 | 44272 | 11426 | 6.17 | 4171 | 1 | poverty hunger |
| assigned | 102 | before | 2.25 / 15.17 / 606.67 | 3.98 | 0.66 | 57851 | 42290 | 10378 | 6.57 | 4075 | 1 | hunger |
| assigned | 103 | before | 0.42 / 33.17 / 335.0 | 3.84 | 0.644 | 57939 | 42797 | 11279 | 6.18 | 3344 | 1 | pass |
| assigned | 1 | carry | 0.58 / 6.83 / 390.33 | 3.99 | 0.662 | 57763 | 43712 | 11298 | 6.42 | 4378 | 1 | hunger |
| assigned | 41 | carry | 1.83 / 20.67 / 764.33 | 7.1 | 0.712 | 58002 | 42699 | 11328 | 6.3 | 3630 | 1 | poverty hunger |
| assigned | 73 | carry | 0.5 / 63.92 / 908.75 | 9.03 | 0.721 | 58200 | 42504 | 10840 | 6.29 | 3682 | 3 | poverty hunger |
| assigned | 101 | carry | 1.75 / 12.67 / 845.67 | 4.86 | 0.661 | 58388 | 45085 | 12980 | 6.09 | 4334 | 1 | hunger |
| assigned | 102 | carry | 1.33 / 30.0 / 477.08 | 3.53 | 0.651 | 57594 | 42192 | 10512 | 6.61 | 3970 | 1 | hunger |
| assigned | 103 | carry | 0.83 / 52.58 / 493.33 | 5.31 | 0.671 | 58292 | 42846 | 11285 | 6.15 | 3274 | 1 | poverty |
| free | 1 | current | 0.17 / 23.92 / 8532.5 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | - | poverty hunger |
| free | 41 | current | 0.08 / 80.83 / 7143.75 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | - | poverty inequality hunger |
| free | 73 | current | 0.33 / 29.5 / 5206.0 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | - | poverty inequality hunger |
| free | 101 | current | 0.08 / 8.42 / 9635.17 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | - | poverty hunger |
| free | 102 | current | 0.08 / 0.92 / 6858.33 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | - | poverty inequality hunger |
| free | 103 | current | 1.33 / 38.0 / 5871.33 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | - | poverty inequality hunger |

### Matched residents in assigned villages (before)

Annual current / before values and changes from current. Each meal payment
matches a meal consumed at settlement and a seller's meal sale. Losses and
gains sum negative and positive changes separately across matched resident
slots. They include later changes of income, schedule and food source.
They cannot identify displacement by any specific earlier buyer. Critical
sleep records time at a low sleep level. Slept counts time actually asleep
if the trip journal is present.

| Layout | Seed | Paid | Residents buying fewer | Lost | Gained | Critical sleep h | Δ slept h | Severe |
|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 4288 / 4264 | 15 | 358 | 334 | 220.08 / 277.92 | -11.50 | 0 / 0 |
| assigned | 41 | 3658 / 3620 | 16 | 333 | 295 | 191.50 / 184.00 | +28.17 | 0 / 0 |
| assigned | 73 | 3733 / 3832 | 13 | 246 | 345 | 239.50 / 220.75 | -128.50 | 0 / 0 |
| assigned | 101 | 4319 / 4171 | 20 | 403 | 255 | 197.92 / 170.00 | +229.42 | 0 / 0 |
| assigned | 102 | 4070 / 4075 | 17 | 293 | 298 | 154.42 / 163.17 | -228.92 | 0 / 0 |
| assigned | 103 | 3631 / 3344 | 14 | 475 | 188 | 159.92 / 174.17 | -175.58 | 0 / 0 |
| assigned | All | 23699 / 23306 | 95 | 2108 | 1715 | 1163.33 / 1190.00 | -286.92 | 0 / 0 |

Longest continuous critical food spell by slot / first sample in elapsed seconds / hours. Five-minute samples span midnight. Earliest spell and then lower slot break ties.

| Layout | Seed | current | before |
|---|---|---|---|
| assigned | 1 | 24 / 18726600 / 17.17 | 24 / 29732100 / 15.67 |
| assigned | 41 | 25 / 26827800 / 15.67 | 29 / 17314200 / 18.75 |
| assigned | 73 | 19 / 6940800 / 16.08 | 27 / 25434000 / 11.75 |
| assigned | 101 | 29 / 13929600 / 15.08 | 23 / 23943600 / 19.08 |
| assigned | 102 | 17 / 11410200 / 16.75 | 17 / 22785300 / 18.17 |
| assigned | 103 | 14 / 24603600 / 13.00 | 18 / 4759200 / 12.00 |

Consumption includes stock, meals and fractional forage. Sales sum shop,
goods and peer receipts in coins. Poor counts resident-days. Worse counts
residents with more critical hunger. Severe starts at 365 annual critical
food hours. Large losses add at least 365 hours.

| Layout | Paid meals | N | Hunger h | Worse | Δ eaten | Δ sales | Δ poor | Δ slept h | Enter severe | Exit severe | Large losses |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3363.08 / 4080.50 | 94 | +1413.6 | -1018 | 145 | -286.92 | 0 | 0 | 0 |
| assigned | Fewer meals | 95 | 1324.42 / 1818.75 | 53 | +825.0 | -13287 | 472 | +175.25 | 0 | 0 | 0 |
| assigned | More meals | 82 | 2004.42 / 2212.92 | 39 | +470.1 | 10271 | -283 | -455.42 | 0 | 0 | 0 |
| assigned | Unchanged | 3 | 34.25 / 48.83 | 2 | +118.4 | 1998 | -44 | -6.75 | 0 | 0 | 0 |

All new severe cases and large losses, the two largest hunger increases and the largest paid meal loss per layout.

| Layout | Seed/slot | Paid | Hunger h | Δ h | Δ eaten | Δ sales | Δ poor | Δ slept h |
|---|---|---|---|---|---|---|---|---|
| assigned | 41/27 | 90 / 149 | 37.08 / 301.33 | +264.25 | -58.8 | -704 | 10 | +3.50 |
| assigned | 101/26 | 155 / 112 | 33.00 / 210.17 | +177.17 | -61.0 | -1031 | 25 | -11.17 |
| assigned | 103/28 | 245 / 152 | 1.50 / 1.50 | +0.00 | +4.8 | -1107 | 0 | +2.67 |

### Matched residents in assigned villages (carry)

Annual current / carry values and changes from current. Each meal payment
matches a meal consumed at settlement and a seller's meal sale. Losses and
gains sum negative and positive changes separately across matched resident
slots. They include later changes of income, schedule and food source.
They cannot identify displacement by any specific earlier buyer. Critical
sleep records time at a low sleep level. Slept counts time actually asleep
if the trip journal is present.

| Layout | Seed | Paid | Residents buying fewer | Lost | Gained | Critical sleep h | Δ slept h | Severe |
|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 4288 / 4378 | 11 | 235 | 325 | 220.08 / 251.83 | -29.58 | 0 / 0 |
| assigned | 41 | 3658 / 3630 | 19 | 431 | 403 | 191.50 / 184.58 | +15.00 | 0 / 0 |
| assigned | 73 | 3733 / 3682 | 19 | 332 | 281 | 239.50 / 230.17 | +121.25 | 0 / 0 |
| assigned | 101 | 4319 / 4334 | 14 | 367 | 382 | 197.92 / 187.83 | -215.08 | 0 / 0 |
| assigned | 102 | 4070 / 3970 | 18 | 371 | 271 | 154.42 / 149.17 | -321.67 | 0 / 0 |
| assigned | 103 | 3631 / 3274 | 21 | 493 | 136 | 159.92 / 191.17 | +154.25 | 0 / 0 |
| assigned | All | 23699 / 23268 | 102 | 2229 | 1798 | 1163.33 / 1194.75 | -275.83 | 0 / 0 |

Longest continuous critical food spell by slot / first sample in elapsed seconds / hours. Five-minute samples span midnight. Earliest spell and then lower slot break ties.

| Layout | Seed | current | carry |
|---|---|---|---|
| assigned | 1 | 24 / 18726600 / 17.17 | 24 / 27387900 / 14.25 |
| assigned | 41 | 25 / 26827800 / 15.67 | 17 / 19363800 / 21.33 |
| assigned | 73 | 19 / 6940800 / 16.08 | 20 / 10022400 / 14.08 |
| assigned | 101 | 29 / 13929600 / 15.08 | 20 / 11238600 / 13.08 |
| assigned | 102 | 17 / 11410200 / 16.75 | 20 / 29473200 / 11.83 |
| assigned | 103 | 14 / 24603600 / 13.00 | 18 / 10651800 / 21.17 |

Consumption includes stock, meals and fractional forage. Sales sum shop,
goods and peer receipts in coins. Poor counts resident-days. Worse counts
residents with more critical hunger. Severe starts at 365 annual critical
food hours. Large losses add at least 365 hours.

| Layout | Paid meals | N | Hunger h | Worse | Δ eaten | Δ sales | Δ poor | Δ slept h | Enter severe | Exit severe | Large losses |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3363.08 / 3879.50 | 92 | -429.5 | -9839 | 21 | -275.83 | 0 | 0 | 0 |
| assigned | Fewer meals | 102 | 1606.83 / 2352.67 | 59 | -289.6 | -12884 | 386 | -44.50 | 0 | 0 | 0 |
| assigned | More meals | 76 | 1752.50 / 1519.83 | 32 | -158.8 | 2947 | -365 | -227.75 | 0 | 0 | 0 |
| assigned | Unchanged | 2 | 3.75 / 7.00 | 1 | +18.9 | 98 | 0 | -3.58 | 0 | 0 | 0 |

All new severe cases and large losses, the two largest hunger increases and the largest paid meal loss per layout.

| Layout | Seed/slot | Paid | Hunger h | Δ h | Δ eaten | Δ sales | Δ poor | Δ slept h |
|---|---|---|---|---|---|---|---|---|
| assigned | 41/13 | 296 / 130 | 3.25 / 3.58 | +0.33 | -5.7 | -74 | 2 | +4.25 |
| assigned | 73/0 | 58 / 56 | 7.08 / 172.25 | +165.17 | -198.3 | -1523 | 5 | -0.50 |
| assigned | 101/20 | 131 / 63 | 0.58 / 116.17 | +115.58 | -12.1 | -434 | 24 | -41.33 |

## What critical hunger measures

In [the village config](../scripts/society_village.py) the food meter
starts full. Its nominal empty time is 16 hours, low is 0.40 and
critical is 0.15. From full, low begins at 9 h 36 min and critical at
13 h 36 min. The configured ±15% decay variation gives approximately
11 h 50 min to 16 h from full to critical. Food decays during sleep too.
One ration or shop meal adds 0.75 up to the cap. From empty that leaves
only 9 h 36 min to the nominal critical threshold. A full gathering
action supplies the same increment and partial work can supply less.
Excess above the cap cannot replenish a longer-term body reserve.
See [need decay](../Jivat/common/society/sim.cpp),
[ration and gathering settlement](../Jivat/common/society/decide.cpp)
and [shop settlement](../Jivat/common/society/social.cpp).
Water is already a separate village need. Assume water available
for the physiology comparison. No thirst rules changed.

### Replay of the food gaps

Use the matched [v10 control](society-cooking-time.md) events for
strict ration debits, paid meals and forage settlement. Count elapsed
time since the latest such event at every five-minute critical mark.
A small forage increment resets this clock. No claim about its energy
content follows. The longest gap excludes the open edges of the year.
Count complete simulation days with no recorded intake separately.

| Six years per layout | Assigned | Free |
|---|---:|---:|
| Critical food hours | 3,363.08 | 43,247.08 |
| Critical hours at least 24 h since intake | 53.33 | 5,325.25 |
| Critical hours at least 48 h since intake | 0 | 153.58 |
| Longest gap between recorded intakes | 29 h 46 min (102/17) | 88 h 33 min (102/9) |
| Zero intake days out of 65,700 resident-days | 2 | 259 |
| Days with critical hunger | 2,100 | 10,463 |
| Of those, days with at least two equivalents | 2,051 | 8,845 |

A severe case in the existing reports means **365 accumulated
critical hours in a year**. It does not imply a continuous fast or a
diagnosis of malnutrition. Timing matters even on days with ample food.
Free 73/19 had eleven zero-intake days and 814.75 critical hours.
Free 101/27 had six such days and 626.25 critical hours.

### Research and proposed separation

- [Cummings et al.](https://pubmed.ncbi.nlm.nih.gov/11473029/) measured
  a pre-meal ghrelin rise in ten adults with scheduled meals. A short
  appetite signal can drive planning well before reserves are depleted.
  This small study does not set a universal hunger threshold.
- [The fasting physiology review](https://pmc.ncbi.nlm.nih.gov/articles/PMC9423781/)
  describes overlapping use of glycogen and fat in the first day.
  Liver glycogen can be largely mobilized while substantial energy
  remains elsewhere. A separate [review of historical observations](https://onlinelibrary.wiley.com/doi/10.1111/j.1467-789X.2006.00266.x)
  reports fatal outcomes after 57–73 days in one hunger strike.
  These observations are neither a safe duration nor a survival timer.
- [Müller et al.](https://pubmed.ncbi.nlm.nih.gov/26399868/) observed
  metabolic adaptation during restriction and partial weight recovery
  during refeeding. Repeated small deficits and gradual recovery matter
  even if a resident eats every day. [FAO/WHO/UNU](https://www.fao.org/4/y5686e/y5686e07.htm)
  relates energy needs to basal expenditure and activity. A field
  worker and a resting resident need not consume identical amounts.

Keep the existing food level as an appetite and scheduling signal.
Prototype a separate energy account without changing decisions first.
Credit energy only at ingestion, including the actual fraction gathered.
Charge elapsed time once, with a basal cost plus incremental cost for
the observed activity. Draw a deficit from a bounded reserve and refill
it from surplus. Report the unmet remainder and sustained depletion
separately. Do not equate this simplified store with measured fat mass.
Track depletion over days before testing fatigue and gradual recovery.
One meal can satisfy appetite without reversing prolonged depletion.

A sensitivity check used only daily journals. Start at seven days of
energy, cap at fourteen, and update daily by consumed equivalents
divided by assumed daily requirement minus one, clamped to the bounds.
These are illustrative bounds, not human parameters. There is no
work penalty, mortality, or behavior feedback in this replay.

| Assumed portions per day | Assigned ever at zero / 180 | Free ever at zero / 180 |
|---|---:|---:|
| 1.5 | 0 | 0 |
| 2 | 1 | 4 |
| 2.5 | 30 | 65 |

At two portions, only three of 36 severe free cases reached zero.
Calibrate meal energy, initial reserve and activity expenditure before
using this as a gate. Test equal energy with different meal timing,
equal timing with different energy, and a matched recovery period.
Only the latter two should materially alter long-run energy balance.
Keep the original indicators for comparison.
