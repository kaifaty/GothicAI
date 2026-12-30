# Can earlier cooking prevent raw food losses? (#3290)

**Keep v10, including voluntary cooking.** Bringing the choice forward
lost the only annual pass in assigned villages. In free villages it
saved 5,521.67 critical person-hours but nine residents entered severe
hunger. The six free villages actually cooked **72 fewer portions**.
The gain came with more direct production and local sales.

## Free 101 on day 198

The control reproduced 98 gross portions, 68 ready, 79 consumed
and 15 cargo lots lost. None of those 15 was reserved at loss.
Six owners (3, 5, 7, 17, 21, 23) had a decision with no ration,
a free hearth and enough time. Slot 6 could reach the hearth too
late. The remaining eight never had a rationless menu with that lot.
Even the six timely owners would still be above low food after
the walk and hour. The proposed rule could reach **zero** of those
lost lots on the observed path.

All 15 next food events after loss were rations. The owner with
the shortest wait ate after 3,174 seconds and the longest waited
42,466. An owner with a long wait need not be hungry at loss.
The early run diverged on day 24. On day 198 it sold 30 local lots
instead of eight, cooked two portions instead of eight and lost 13
lots. Comparing calendar days cannot identify two specific rescues.

## Protocol

Freeze `cadab6bdba9a382313fbbcaafb980ea136ecdbe9`.
Use the [v10 defaults](society-village.md#current-v10), including
assigned early shop trips and free port advances. Six known seeds
(1, 41, 73, 101, 102, 103), both full layouts, 30 residents, Teacher,
strict economy, 365 days. No independent worlds or Khorinis.

Before replay, predict that few lost lots will be eligible long enough
to cook. If the threshold is the main constraint, earlier access
should save raw food, raise useful consumption and reduce hunger.
Reject on broken accounting or replay, lost passes, new severe cases,
individual losses of at least 365 hours or serious harm elsewhere.

[Monsivais et al.](https://pubmed.ncbi.nlm.nih.gov/25245799/) associated
preparation time with food choices in a cross-sectional survey.
Here an hour at the hearth competes with sales, work and gathering.
Measure displacement directly. The study cannot supply a game
threshold. [#3033](society-sim.md#home-cooking-3033) forced cooking
on older inputs and reduced hunger even when assigned raw spoilage
rose. Use [#3126](society-sim.md#voluntary-home-cooking-3126) for the
actual choice and existing safeguards.

Run `python3 scripts/society_village.py --runner RUNNER --out DIR`
twice. For the temporary early runner in `appendSocialOptions` in
`Jivat/common/society/social.cpp`, retain all guards and the original
low-food branch. Also allow the hearth option when the owner would
reach low food by completion and finish before daily maintenance.
Use the normal walk to the owner's start point. With nonnegative
`tr = walkTime(point)`, the additional condition is

```cpp
const auto duration = ahead + tr + 3600;
const bool early = duration < ss.nextDailyAt - sim.s.now &&
    curFood - needDecay(sim,npc,foodNeed) * double(duration) <= w.config.needs.low[foodNeed];
```

This projects awake decay during travel and one hour of neutral work.
Teacher still compares selling, foraging and other options. There is
no score bonus, extra bid, free kitchen time or new recipe. Recheck
ownership and the absence of a ration on completion. One undisturbed lot yields two
personal portions. Eating is a separate action.

## Which losses could the owner prevent?

V10 has no individual expiry dates. Daily maintenance removes one
remaining cargo lot per owner at 08:00 after other transactions.
Do not infer the age of an ingredient from this clock. For the
diagnostic, log owner and the sum of `cargoSold`, `cargoSpoiled`,
`peerSold`, `deposited`, `exportLots` and `cooked` before loss and at
every menu with cargo. This identifies the front of the owner's
queue between removals. A returned consignment starts a new custody
interval. A posted sale or export is not a second ingredient.

At each loss exclude harvested contract cargo. For the rest count
a head once if it ever reached each successive stage.

- Menu means the owner had a decision with that head. Empty means
  no ration in personal or shared stock. Free applies `freeIngredient`
  including jobs, duties, pending interactions, merchant status and
  consignments. The journal's free loss label alone does not do this.
- Hearth also requires an unanchored choice, menu space and an
  unoccupied home point. Route requires `canCook`. Time requires
  travel plus an uninterrupted hour strictly before loss.
- Low is already eligible at that moment. Earlier counts heads
  qualifying under the projection with no timely low decision.
  These are opportunities, not a guarantee of choosing or finishing
  the action. Each stage requires a single menu meeting all conditions.


Across control years, 1,508 of 24,675 lost heads in assigned (6.1%)
and 9,143 of 25,747 in free (35.5%) had time. Most of those owners
were still fed well enough to defer. The forecast adds only 37 and
806 previously unreachable heads respectively, 0.15% and 3.13%
of losses. At loss itself 23,568 assigned and 16,894 free owners
had a ration, counting each loss separately. A proactive decision
can also divert lots that would otherwise sell or cook later.

| Layout | Arm | Seed | Lost | Reserved | Menu | Empty | Free | Hearth | Route | Time | Low | Earlier |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 1 | 4321 | 0 | 3862 | 197 | 191 | 191 | 191 | 151 | 2 | 6 |
| assigned | current | 41 | 4000 | 0 | 3588 | 464 | 452 | 451 | 451 | 412 | 10 | 12 |
| assigned | current | 73 | 4376 | 0 | 3930 | 413 | 381 | 381 | 381 | 311 | 9 | 3 |
| assigned | current | 101 | 4229 | 0 | 3818 | 336 | 327 | 327 | 327 | 270 | 8 | 5 |
| assigned | current | 102 | 3587 | 0 | 3149 | 278 | 271 | 270 | 270 | 229 | 9 | 9 |
| assigned | current | 103 | 4162 | 0 | 3748 | 180 | 172 | 172 | 172 | 135 | 5 | 2 |
| assigned | early | 1 | 4368 | 0 | 3880 | 226 | 221 | 221 | 221 | 180 | 2 | 5 |
| assigned | early | 41 | 3991 | 0 | 3571 | 321 | 312 | 311 | 311 | 274 | 7 | 6 |
| assigned | early | 73 | 4341 | 0 | 3935 | 388 | 341 | 340 | 340 | 282 | 11 | 8 |
| assigned | early | 101 | 4564 | 0 | 4150 | 372 | 361 | 361 | 361 | 311 | 8 | 5 |
| assigned | early | 102 | 3544 | 0 | 3135 | 262 | 256 | 255 | 255 | 200 | 4 | 0 |
| assigned | early | 103 | 4064 | 0 | 3625 | 209 | 193 | 193 | 193 | 159 | 2 | 2 |
| free | current | 1 | 4521 | 0 | 4298 | 1936 | 1884 | 1878 | 1878 | 1664 | 228 | 159 |
| free | current | 41 | 4374 | 0 | 4164 | 2009 | 1996 | 1995 | 1995 | 1742 | 237 | 147 |
| free | current | 73 | 4017 | 0 | 3781 | 1400 | 1393 | 1390 | 1390 | 1199 | 127 | 104 |
| free | current | 101 | 4037 | 0 | 3822 | 1518 | 1486 | 1479 | 1479 | 1292 | 147 | 119 |
| free | current | 102 | 4284 | 0 | 4054 | 1727 | 1714 | 1709 | 1709 | 1512 | 177 | 131 |
| free | current | 103 | 4514 | 0 | 4314 | 1954 | 1951 | 1948 | 1948 | 1734 | 197 | 146 |
| free | early | 1 | 4399 | 0 | 4157 | 1834 | 1805 | 1802 | 1802 | 1576 | 170 | 142 |
| free | early | 41 | 4238 | 0 | 4037 | 1806 | 1805 | 1803 | 1803 | 1560 | 170 | 123 |
| free | early | 73 | 4018 | 0 | 3782 | 1278 | 1274 | 1269 | 1269 | 1097 | 81 | 65 |
| free | early | 101 | 4007 | 0 | 3772 | 1447 | 1422 | 1419 | 1419 | 1228 | 131 | 106 |
| free | early | 102 | 4132 | 0 | 3912 | 1607 | 1606 | 1599 | 1599 | 1395 | 133 | 94 |
| free | early | 103 | 4385 | 0 | 4198 | 1706 | 1704 | 1699 | 1699 | 1495 | 113 | 122 |

For Time heads, Sooner counts an actual food event before the first
possible completion, measured from the first qualifying menu.
Ration, Paid and Gather classify the first food event at or after
loss. Count partial gathering when it supplies food. Censored means
the run ended first. Record events at strict ration debit, meal
payment and forage settlement. From Extra onward the population
changes to **all cargo**, including heads never lost. Extra counts
owner-seconds eligible only by projection. Offers counts menu rows,
which can repeat within a second. Match cook starts to these same
owner-seconds and follow the next completion or failure. Walk is
planned seconds. Actual access can change during work.

| Layout | Arm | Time | Sooner | Ration | Paid | Gather | Censored | Extra | Offers | Starts | Done | Failed | Walk-s |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 1508 | 147 | 1184 | 111 | 208 | 5 | 644 | 0 | 0 | 0 | 0 | 0 |
| assigned | early | 1406 | 133 | 1090 | 84 | 227 | 5 | 543 | 552 | 145 | 122 | 23 | 45775 |
| free | current | 9143 | 396 | 7942 | 140 | 1015 | 46 | 19411 | 0 | 0 | 0 | 0 | 0 |
| free | early | 8351 | 306 | 7321 | 148 | 851 | 31 | 11323 | 11482 | 4265 | 3121 | 1144 | 1059988 |

### The fifteen control losses

Head is the removal counter before loss. Cargo and ration are the
owner's raw count and ration access at loss. Stages lists observed
opportunities. Walk and remaining seconds refer to the first timely
decision. Next food shows seconds after loss (r denotes a ration).

| Slot | Head | Cargo | Reserved | Ration | Stages | Walk/remaining-s | Next-food-s |
|---|---|---|---|---|---|---|---|
| 1 | 478 | 1 | 0 | 1 | menu | – | r +7348 |
| 3 | 277 | 1 | 0 | 0 | empty free home menu route time | (504, 5302) | r +19479 |
| 4 | 357 | 1 | 0 | 1 | menu | – | r +3174 |
| 5 | 289 | 1 | 0 | 0 | empty free home menu route time | (325, 7794) | r +24742 |
| 6 | 385 | 1 | 0 | 1 | empty free home menu route | – | r +20190 |
| 7 | 293 | 1 | 0 | 0 | empty free home menu route time | (129, 27080) | r +23152 |
| 9 | 252 | 1 | 0 | 0 | menu | – | r +30329 |
| 14 | 293 | 1 | 0 | 1 | menu | – | r +42466 |
| 15 | 197 | 1 | 0 | 1 | menu | – | r +14431 |
| 16 | 346 | 1 | 0 | 1 | menu | – | r +19389 |
| 17 | 232 | 1 | 0 | 0 | empty free home menu route time | (285, 62985) | r +20751 |
| 20 | 357 | 1 | 0 | 1 | menu | – | r +9397 |
| 21 | 229 | 1 | 0 | 0 | empty free home menu route time | (116, 11483) | r +19153 |
| 23 | 297 | 1 | 0 | 0 | empty free home menu route time | (285, 26482) | r +21774 |
| 24 | 294 | 1 | 0 | 1 | menu | – | r +5962 |

## What changed in the food supply

Free ready output rose by 1,224.68 portions. Direct production added
696, local sales added 646 and five extra own lots added ten.
Fewer hearth completions cost 72 and gathering fell by 55.32.
Consumption rose by 1,104.68 (943 more rations, 217 more shop meals
and the gathering change). Losses fell by 568 raw lots but rose by
111 ready portions. The 3,121 completions associated with earlier
menus cannot be counted as extra recipes. Annual completions fell
by 36. These totals reconcile the changes but cannot identify which
alternative the cook would have chosen in a different history.

Assigned lost 395 local sales, more than offsetting 67 additional
recipes. Sales revenue fell by 5,733 coins. Assigned 103 started with
28.08 hours of hunger in both first months. Final-month hunger rose
from 11.58 to 33.42 hours, failing the trend gate. Over the full year, slot 18 lost
350 coins of sales and added 30 hours of hunger there.

The biggest free hunger increase was 1/6. That grower cooked 12
more portions but sold 45 fewer local lots, lost 302 coins of sales
and ate 34.6 fewer equivalents. Fifteen free residents exited severe
hunger and nine entered it. None added 365 hours. Follow up by
checking the next realistic sale and its purchasing power for the
same owner before changing priorities. If lost sales precede the
missed meals, compare the cost of missing a known bid with the value
of cooking. Keep recipes and storage separate under #2932.

Annual current / early. Ready and eaten include fractional forage. Dishes count two portions per completed recipe. Raw losses count cargo and consignment lots. Ready losses cover all prepared stock including reserves. Individual cooked portions cannot be tracked to a specific meal or loss. Lots are local cargo, peer and consignment sales. Field lots go directly to employers. Port shipments are included in export lots. Sales include export revenue.

| Layout | Seed | Ready | Eaten | Dishes | Raw-loss | Ready-loss | Lots | Field | Exports | Port | Export-coins | Sales |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 207415.15 / 207355.68 | 189559.15 / 189428.68 | 674 / 808 | 24675 / 24872 | 17803 / 17872 | 86136 / 85741 | 14 / 14 | 776 / 779 | 0 / 0 | 3591 / 3593 | 820978 / 815245 |
| free | All | 178697.79 / 179922.48 | 173570.79 / 174675.48 | 19504 / 19432 | 25747 / 25179 | 4960 / 5071 | 46070 / 46393 | 0 / 0 | 368 / 370 | 368 / 370 | 3520 / 3539 | 378241 / 381623 |
| assigned | 1 | 34857.71 / 34976.25 | 31842.71 / 31752.25 | 40 / 46 | 4321 / 4368 | 2998 / 3193 | 15065 / 15172 | 3 / 3 | 132 / 132 | 0 / 0 | 600 / 598 | 147825 / 149197 |
| assigned | 41 | 33620.72 / 33908.39 | 31208.72 / 31603.39 | 168 / 126 | 4000 / 3991 | 2404 / 2311 | 13842 / 14220 | 2 / 2 | 126 / 126 | 0 / 0 | 598 / 600 | 129340 / 132175 |
| assigned | 73 | 33850.95 / 33709.11 | 31311.95 / 31172.11 | 152 / 184 | 4376 / 4341 | 2555 / 2546 | 13511 / 13451 | 2 / 2 | 131 / 130 | 0 / 0 | 599 / 597 | 129297 / 128390 |
| assigned | 101 | 35381.87 / 35366.31 | 32138.87 / 31946.31 | 166 / 204 | 4229 / 4564 | 3223 / 3387 | 14779 / 14304 | 2 / 2 | 128 / 131 | 0 / 0 | 599 / 599 | 141188 / 135587 |
| assigned | 102 | 35103.22 / 34904.60 | 31856.22 / 31674.60 | 116 / 186 | 3587 / 3544 | 3241 / 3233 | 14597 / 14496 | 2 / 2 | 129 / 129 | 0 / 0 | 597 / 600 | 140666 / 140281 |
| assigned | 103 | 34600.68 / 34491.03 | 31200.68 / 31280.03 | 32 / 62 | 4162 / 4064 | 3382 / 3202 | 14342 / 14098 | 3 / 3 | 130 / 131 | 0 / 0 | 598 / 599 | 132662 / 129615 |
| free | 1 | 29730.66 / 29761.74 | 28873.66 / 28912.74 | 4320 / 4686 | 4521 / 4399 | 835 / 824 | 7731 / 7362 | 0 / 0 | 61 / 60 | 61 / 60 | 583 / 571 | 63720 / 60949 |
| free | 41 | 28847.79 / 29327.99 | 28058.79 / 28528.99 | 3838 / 3546 | 4374 / 4238 | 744 / 761 | 7092 / 7439 | 0 / 0 | 62 / 62 | 62 / 62 | 597 / 595 | 58139 / 61639 |
| free | 73 | 30335.90 / 30431.54 | 29496.90 / 29551.54 | 2268 / 2170 | 4017 / 4018 | 813 / 844 | 8787 / 8769 | 0 / 0 | 62 / 62 | 62 / 62 | 591 / 593 | 71065 / 70839 |
| free | 101 | 30154.03 / 30559.09 | 29332.03 / 29594.09 | 3482 / 3512 | 4037 / 4007 | 793 / 940 | 7670 / 7757 | 0 / 0 | 59 / 62 | 59 / 62 | 564 / 591 | 62946 / 63889 |
| free | 102 | 30317.67 / 30582.50 | 29386.67 / 29701.50 | 2698 / 2672 | 4284 / 4132 | 911 / 860 | 7738 / 7822 | 0 / 0 | 62 / 62 | 62 / 62 | 592 / 596 | 63702 / 64236 |
| free | 103 | 29311.74 / 29259.63 | 28422.74 / 28386.63 | 2898 / 2846 | 4514 / 4385 | 864 / 842 | 7052 / 7244 | 0 / 0 | 62 / 62 | 62 / 62 | 593 / 593 | 58669 / 60071 |

Each completion requires one uninterrupted hour. Walk counts planned hours on starts, excluding time at the hearth. Interrupted work is not included in completed hours. Gathering is measured in portions and hours.

| Layout | Offers | Starts | Completed | Failed | Walk | Gather | Forage-h | Jobs |
|---|---|---|---|---|---|---|---|---|
| assigned | 1128 / 1604 | 468 / 535 | 337 / 404 | 131 / 131 | 30.21 / 44.28 | 16085.15 / 16065.68 | 8044.75 / 8034.25 | 13 / 13 |
| free | 23431 / 28435 | 13252 / 13375 | 9752 / 9716 | 3494 / 3658 | 820.21 / 826.83 | 16267.79 / 16212.48 | 8134.92 / 8102.33 | 15 / 9 |

Largest annual changes among matched residents per layout.

| Layout | Selection | Seed/slot | Dishes | Raw-loss | Lots | Gather | Eaten | Sales | Hunger-h |
|---|---|---|---|---|---|---|---|---|---|
| assigned | Most added dishes | 102/20 | 68 / 138 | 194 / 165 | 120 / 85 | 113.00 / 98.00 | 1021.00 / 1010.00 | 848 / 610 | 306.67 / 253.67 |
| assigned | Largest decline sales | 101/7 | 0 / 0 | 0 / 0 | 0 / 0 | 206.10 / 179.77 | 926.10 / 911.77 | 30988 / 29371 | 1.00 / 1.92 |
| assigned | Most added h | 73/26 | 46 / 50 | 216 / 196 | 321 / 282 | 153.92 / 113.37 | 1106.92 / 1050.37 | 2104 / 1892 | 85.58 / 299.17 |
| free | Most added dishes | 41/13 | 90 / 292 | 189 / 255 | 335 / 250 | 116.29 / 67.81 | 979.29 / 912.81 | 2298 / 1714 | 94.75 / 52.50 |
| free | Largest decline sales | 73/25 | 82 / 26 | 184 / 152 | 442 / 292 | 72.00 / 48.00 | 890.00 / 912.00 | 3004 / 1955 | 135.08 / 48.83 |
| free | Most added h | 1/6 | 100 / 112 | 156 / 123 | 316 / 271 | 103.83 / 97.20 | 1140.83 / 1106.20 | 2170 / 1868 | 217.17 / 409.08 |

Free 101 day 198, all residents and slots with a raw loss or completion in either arm. Ready output is shown only at world level because the resident journal omits own lots.

| Slot | Gross | Ready | Eaten | Dishes | Raw-loss | Lots | Gather | Sales | Hunger-h |
|---|---|---|---|---|---|---|---|---|---|
| All | 98.00 / 121.92 | 68.00 / 99.92 | 79.00 / 86.92 | 8 / 2 | 15 / 13 | 8 / 30 | 8.00 / 7.92 | 83 / 228 | 32.08 / 3.33 |
| 1 | 10.00 / 6.00 | – | 2.00 / 3.00 | 0 / 0 | 1 / 0 | 3 / 2 | 0.00 / 0.00 | 19 / 13 | 1.17 / 0.00 |
| 2 | 2.00 / 4.00 | – | 3.00 / 3.00 | 0 / 0 | 0 / 1 | 0 / 0 | 0.00 / 0.00 | 0 / 0 | 0.00 / 0.00 |
| 3 | 4.00 / 6.00 | – | 2.00 / 3.00 | 0 / 0 | 1 / 0 | 0 / 1 | 0.00 / 0.00 | 0 / 7 | 0.00 / 0.00 |
| 4 | 5.00 / 0.00 | – | 3.00 / 3.00 | 0 / 0 | 1 / 0 | 1 / 0 | 1.00 / 0.00 | 7 / 0 | 0.00 / 0.00 |
| 5 | 2.00 / 3.92 | – | 3.00 / 3.92 | 0 / 0 | 1 / 1 | 0 / 0 | 0.00 / 1.92 | 0 / 0 | 0.00 / 0.00 |
| 6 | 7.00 / 9.00 | – | 3.00 / 3.00 | 0 / 0 | 1 / 1 | 1 / 2 | 1.00 / 1.00 | 6 / 13 | 0.00 / 0.00 |
| 7 | 4.00 / 4.00 | – | 2.00 / 3.00 | 0 / 0 | 1 / 1 | 0 / 1 | 0.00 / 0.00 | 0 / 7 | 0.67 / 0.00 |
| 9 | 4.00 / 2.00 | – | 2.00 / 3.00 | 0 / 0 | 1 / 0 | 0 / 1 | 0.00 / 0.00 | 0 / 7 | 0.00 / 0.00 |
| 11 | 2.00 / 4.00 | – | 2.00 / 2.00 | 2 / 0 | 0 / 1 | 0 / 1 | 0.00 / 0.00 | 0 / 7 | 6.50 / 0.00 |
| 13 | 2.00 / 3.00 | – | 2.00 / 3.00 | 2 / 0 | 0 / 1 | 0 / 0 | 0.00 / 1.00 | 0 / 0 | 1.00 / 0.00 |
| 14 | 5.00 / 6.00 | – | 3.00 / 4.00 | 0 / 0 | 1 / 1 | 0 / 2 | 1.00 / 0.00 | 0 / 13 | 0.00 / 0.00 |
| 15 | 6.00 / 4.00 | – | 3.00 / 3.00 | 0 / 0 | 1 / 0 | 0 / 0 | 0.00 / 0.00 | 0 / 0 | 0.00 / 0.00 |
| 16 | 4.00 / 4.00 | – | 3.00 / 3.00 | 0 / 0 | 1 / 1 | 1 / 1 | 0.00 / 0.00 | 6 / 7 | 0.00 / 0.00 |
| 17 | 4.00 / 0.00 | – | 5.00 / 3.00 | 0 / 0 | 1 / 0 | 0 / 0 | 0.00 / 0.00 | 0 / 0 | 0.00 / 0.00 |
| 18 | 4.00 / 4.00 | – | 3.00 / 2.00 | 0 / 0 | 0 / 1 | 0 / 1 | 0.00 / 0.00 | 0 / 6 | 0.00 / 0.00 |
| 19 | 0.00 / 8.00 | – | 2.00 / 3.00 | 0 / 0 | 0 / 1 | 0 / 3 | 0.00 / 0.00 | 0 / 21 | 0.08 / 0.00 |
| 20 | 3.00 / 2.00 | – | 3.00 / 2.00 | 0 / 0 | 1 / 0 | 0 / 1 | 1.00 / 0.00 | 0 / 7 | 0.00 / 0.00 |
| 21 | 4.00 / 5.00 | – | 3.00 / 2.00 | 0 / 2 | 1 / 0 | 0 / 0 | 0.00 / 1.00 | 0 / 0 | 0.00 / 3.33 |
| 22 | 4.00 / 6.00 | – | 3.00 / 3.00 | 0 / 0 | 0 / 1 | 0 / 2 | 0.00 / 0.00 | 0 / 14 | 0.00 / 0.00 |
| 23 | 4.00 / 3.00 | – | 4.00 / 4.00 | 2 / 0 | 1 / 0 | 0 / 3 | 0.00 / 1.00 | 0 / 20 | 0.00 / 0.00 |
| 24 | 4.00 / 6.00 | – | 3.00 / 2.00 | 0 / 0 | 1 / 1 | 1 / 1 | 0.00 / 0.00 | 7 / 7 | 0.00 / 0.00 |
| 26 | 2.00 / 2.00 | – | 2.00 / 3.00 | 0 / 0 | 0 / 1 | 0 / 0 | 2.00 / 0.00 | 0 / 0 | 4.67 / 0.00 |
| 29 | 2.00 / 4.00 | – | 2.00 / 3.00 | 2 / 0 | 0 / 0 | 0 / 2 | 0.00 / 0.00 | 0 / 14 | 0.00 / 0.00 |

## Distribution and validation

Use [the annual gates and units](society-transfer.md). Against #3038
(39,049.58 assigned and 811,012.08 free annual hours) both runs
preserve large reductions. The adoption comparison is against v10.
Both arms used identical inputs. The control matched the archived
v10 simulation outputs and early seed 101 repeated byte for byte
in both layouts. Daily ready balances including port withdrawals,
weekly wallets, fiscal flows and escrow reconciled. No unpaid shift,
missed work pay or unsettled year-end advance remained. Recorded
work plus gathering stayed within person-time. Hunger samples matched
each slot. Actual sleep is recorded only in assigned, where v10
enables the meal trip journal. Critical sleep is available in both.

Annual current / early values and changes from current. Each meal payment
matches a meal consumed at settlement and a seller's meal sale. Losses and
gains sum negative and positive changes separately across matched resident
slots. They include later changes of income, schedule and food source.
They cannot identify displacement by any specific earlier buyer. Critical
sleep records time at a low sleep level. Slept counts time actually asleep
if the trip journal is present.

| Layout | Seed | Paid | Residents buying fewer | Lost | Gained | Critical sleep h | Δ slept h | Severe |
|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 4288 / 4465 | 12 | 142 | 319 | 220.08 / 222.50 | -97.00 | 0 / 0 |
| assigned | 41 | 3658 / 3639 | 17 | 380 | 361 | 191.50 / 206.08 | +96.58 | 0 / 0 |
| assigned | 73 | 3733 / 3701 | 12 | 336 | 304 | 239.50 / 248.00 | -138.75 | 0 / 0 |
| assigned | 101 | 4319 / 4212 | 19 | 334 | 227 | 197.92 / 169.50 | -79.50 | 0 / 0 |
| assigned | 102 | 4070 / 4066 | 16 | 193 | 189 | 154.42 / 167.75 | -90.75 | 0 / 0 |
| assigned | 103 | 3631 / 3460 | 16 | 252 | 81 | 159.92 / 163.83 | +125.83 | 0 / 0 |
| assigned | All | 23699 / 23543 | 92 | 1637 | 1481 | 1163.33 / 1177.67 | -183.58 | 0 / 0 |
| free | 1 | 1097 / 1148 | 12 | 134 | 185 | 7.92 / 3.75 | – | 7 / 7 |
| free | 41 | 998 / 1109 | 12 | 108 | 219 | 3.83 / 5.67 | – | 6 / 5 |
| free | 73 | 1162 / 1174 | 14 | 106 | 118 | 5.00 / 3.08 | – | 2 / 1 |
| free | 101 | 1147 / 1171 | 12 | 95 | 119 | 4.58 / 5.08 | – | 9 / 8 |
| free | 102 | 1129 / 1154 | 18 | 99 | 124 | 6.08 / 4.92 | – | 5 / 4 |
| free | 103 | 1123 / 1117 | 12 | 241 | 235 | 5.92 / 6.75 | – | 7 / 5 |
| free | All | 6656 / 6873 | 80 | 783 | 1000 | 33.33 / 29.25 | – | 36 / 30 |

Longest continuous critical food spell by slot / first sample in elapsed seconds / hours. Five-minute samples span midnight. Earliest spell and then lower slot break ties.

| Layout | Seed | current | early |
|---|---|---|---|
| assigned | 1 | 24 / 18726600 / 17.17 | 24 / 19633800 / 16.33 |
| assigned | 41 | 25 / 26827800 / 15.67 | 23 / 14902500 / 17.67 |
| assigned | 73 | 19 / 6940800 / 16.08 | 26 / 17635500 / 16.83 |
| assigned | 101 | 29 / 13929600 / 15.08 | 10 / 10690800 / 16.75 |
| assigned | 102 | 17 / 11410200 / 16.75 | 20 / 28262100 / 13.83 |
| assigned | 103 | 14 / 24603600 / 13.00 | 23 / 21094200 / 16.92 |
| free | 1 | 26 / 20149200 / 67.50 | 26 / 30325500 / 41.67 |
| free | 41 | 27 / 5750100 / 43.25 | 18 / 26790300 / 35.33 |
| free | 73 | 19 / 29611500 / 54.33 | 14 / 26973600 / 36.00 |
| free | 101 | 29 / 29221500 / 38.67 | 29 / 20445900 / 52.25 |
| free | 102 | 9 / 30762300 / 72.92 | 22 / 24629400 / 29.75 |
| free | 103 | 25 / 24479400 / 37.92 | 29 / 4629900 / 51.50 |

Consumption includes stock, meals and fractional forage. Sales sum shop,
goods and peer receipts in coins. Poor counts resident-days. Worse counts
residents with more critical hunger. Severe starts at 365 annual critical
food hours. Large losses add at least 365 hours.

| Layout | Paid meals | N | Hunger h | Worse | Δ eaten | Δ sales | Δ poor | Δ slept h | Enter severe | Exit severe | Large losses |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3363.08 / 3696.08 | 97 | -130.5 | -5733 | -40 | -183.58 | 0 | 0 | 0 |
| assigned | Fewer meals | 92 | 1758.00 / 1882.83 | 53 | +66.9 | -7402 | 252 | +92.08 | 0 | 0 | 0 |
| assigned | More meals | 86 | 1587.33 / 1799.83 | 44 | -201.6 | 2618 | -288 | -276.50 | 0 | 0 | 0 |
| assigned | Unchanged | 2 | 17.75 / 13.42 | 0 | +4.2 | -949 | -4 | +0.83 | 0 | 0 | 0 |
| free | All | 180 | 43247.08 / 37725.42 | 70 | +1104.7 | 3382 | -644 | – | 9 | 15 | 0 |
| free | Fewer meals | 80 | 16596.17 / 15909.67 | 37 | +129.1 | -8792 | 619 | – | 6 | 3 | 0 |
| free | More meals | 85 | 22201.25 / 17777.17 | 26 | +1021.5 | 10963 | -1183 | – | 3 | 11 | 0 |
| free | Unchanged | 15 | 4449.67 / 4038.58 | 7 | -45.9 | 1211 | -80 | – | 0 | 1 | 0 |

All new severe cases and large losses, the two largest hunger increases and the largest paid meal loss per layout.

| Layout | Seed/slot | Paid | Hunger h | Δ h | Δ eaten | Δ sales | Δ poor | Δ slept h |
|---|---|---|---|---|---|---|---|---|
| assigned | 1/24 | 78 / 76 | 156.17 / 258.25 | +102.08 | -17.0 | -36 | 11 | -12.08 |
| assigned | 73/13 | 134 / 12 | 1.08 / 5.92 | +4.83 | -100.3 | -1513 | 0 | +1.08 |
| assigned | 73/26 | 38 / 43 | 85.58 / 299.17 | +213.58 | -56.5 | -212 | -24 | -8.17 |
| free | 1/6 | 28 / 13 | 217.17 / 409.08 | +191.92 | -34.6 | -302 | 18 | – |
| free | 1/19 | 25 / 10 | 254.58 / 416.33 | +161.75 | -36.9 | -429 | 33 | – |
| free | 1/27 | 16 / 18 | 310.33 / 475.83 | +165.50 | -41.3 | -422 | -22 | – |
| free | 73/26 | 18 / 9 | 312.92 / 397.50 | +84.58 | -16.2 | -734 | -3 | – |
| free | 101/7 | 20 / 27 | 227.83 / 398.00 | +170.17 | -11.3 | 161 | -16 | – |
| free | 101/9 | 30 / 33 | 357.92 / 366.17 | +8.25 | +27.3 | -9 | -32 | – |
| free | 101/10 | 6 / 6 | 525.33 / 696.00 | +170.67 | -35.9 | -81 | 32 | – |
| free | 101/12 | 73 / 69 | 360.92 / 376.08 | +15.17 | -5.3 | -154 | 35 | – |
| free | 101/14 | 21 / 12 | 261.58 / 375.75 | +114.17 | +21.3 | -269 | -65 | – |
| free | 103/22 | 91 / 24 | 24.33 / 187.83 | +163.50 | -90.8 | 6 | -2 | – |
| free | 103/29 | 17 / 10 | 314.92 / 469.83 | +154.92 | -14.0 | -158 | 108 | – |

### World comparisons

The second table counts critical person-hours for other needs. First
Δ marks the first changed world close. Spoiled includes raw lots
at two portions each plus ready losses.

| Layout | Arm | Critical food h at 7 / 30 / 365 | Poor % | Gini | Work h | Price | Meals | Turnover | Gross | Spoiled | Passes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 9.58 / 178.67 / 3363.08 | 5.6 | 0.684 | 348838 | 6.32 | 23699 | 820978 | 258357 | 67153 | 1 |
| assigned | early | 9.58 / 211.92 / 3696.08 | 5.54 | 0.682 | 348372 | 6.3 | 23543 | 815245 | 258700 | 67616 | 0 |
| free | current | 2.08 / 181.58 / 43247.08 | 36.36 | 0.789 | 295015 | 6.65 | 6656 | 378241 | 230196 | 56454 | 0 |
| free | early | 2.08 / 115.92 / 37725.42 | 35.38 | 0.793 | 295059 | 6.66 | 6873 | 381623 | 230282 | 55429 | 0 |

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | current | 48656.5 | 1163.3 | 239.8 | 262.8 | 29.4 | 0.0 | 0.0 |
| assigned | early | 49459.8 | 1177.7 | 99.8 | 253.7 | 35.0 | 0.2 | 0.0 |
| free | current | 84151.8 | 33.3 | 37.5 | 90.0 | 3.1 | 0.0 | 0.0 |
| free | early | 84161.9 | 29.2 | 25.3 | 90.7 | 7.1 | 0.0 | 0.0 |

| Layout | Seed | Arm | Hunger h at 7 / 30 / 365 | Poor % | Gini | Work h | Gross | Spoiled | Price | Meals | First Δ day | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | current | 5.33 / 9.33 / 362.5 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | - | hunger |
| assigned | 41 | current | 1.0 / 75.75 / 873.25 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | - | poverty |
| assigned | 73 | current | 0.33 / 27.17 / 589.33 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | - | poverty hunger |
| assigned | 101 | current | 2.58 / 27.42 / 638.08 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | - | hunger |
| assigned | 102 | current | 0.0 / 10.92 / 653.92 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | - | hunger |
| assigned | 103 | current | 0.33 / 28.08 / 246.0 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | - | pass |
| assigned | 1 | early | 5.33 / 9.33 / 472.0 | 4.68 | 0.657 | 57644 | 43978 | 11929 | 6.42 | 4465 | 111 | hunger |
| assigned | 41 | early | 1.0 / 53.83 / 552.5 | 6.99 | 0.722 | 58250 | 42148 | 10293 | 6.28 | 3639 | 12 | poverty |
| assigned | 73 | early | 0.33 / 99.5 / 982.08 | 8.65 | 0.712 | 57853 | 42657 | 11228 | 6.26 | 3701 | 9 | poverty |
| assigned | 101 | early | 2.58 / 15.58 / 784.0 | 4.58 | 0.669 | 58467 | 44768 | 12515 | 6.12 | 4212 | 17 | hunger |
| assigned | 102 | early | 0.0 / 5.58 / 504.67 | 3.84 | 0.665 | 57966 | 42261 | 10321 | 6.51 | 4066 | 27 | hunger |
| assigned | 103 | early | 0.33 / 28.08 / 400.83 | 4.51 | 0.665 | 58193 | 42887 | 11330 | 6.2 | 3460 | 129 | hunger |
| free | 1 | current | 0.17 / 23.92 / 8532.5 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | - | poverty hunger |
| free | 41 | current | 0.08 / 80.83 / 7143.75 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | - | poverty inequality hunger |
| free | 73 | current | 0.33 / 29.5 / 5206.0 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | - | poverty inequality hunger |
| free | 101 | current | 0.08 / 8.42 / 9635.17 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | - | poverty hunger |
| free | 102 | current | 0.08 / 0.92 / 6858.33 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | - | poverty inequality hunger |
| free | 103 | current | 1.33 / 38.0 / 5871.33 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | - | poverty inequality hunger |
| free | 1 | early | 0.17 / 2.92 / 8007.42 | 39.95 | 0.749 | 48864 | 38560 | 9622 | 6.5 | 1148 | 26 | poverty hunger |
| free | 41 | early | 0.08 / 43.75 / 6065.83 | 38.55 | 0.854 | 49187 | 37806 | 9237 | 6.68 | 1109 | 23 | poverty inequality hunger |
| free | 73 | early | 0.33 / 29.5 / 3684.0 | 32.46 | 0.798 | 49054 | 38468 | 8880 | 6.75 | 1174 | 34 | poverty inequality hunger |
| free | 101 | early | 0.08 / 4.25 / 8648.42 | 37.57 | 0.721 | 49189 | 38573 | 8954 | 6.61 | 1171 | 24 | poverty hunger |
| free | 102 | early | 0.08 / 6.08 / 5699.67 | 31.21 | 0.825 | 49436 | 38846 | 9124 | 6.76 | 1154 | 18 | poverty inequality hunger |
| free | 103 | early | 1.33 / 29.42 / 5620.08 | 32.53 | 0.812 | 49329 | 38030 | 9612 | 6.68 | 1117 | 11 | poverty inequality hunger |
