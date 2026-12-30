# Planning a meal before critical hunger (#3289)

**Adopt early trips in assigned villages only.** In six matched
years they added 133 paid meals and reduced critical hunger by
215.50 person-hours. Assigned 103 passed all annual gates. No resident
entered severe hunger and no world lost a pass. In free villages,
12 residents newly crossed 365 hours and 101/27 lost 645.42 hours
despite buying zero meals in both runs. Keep free on its v9 behavior.

## Question and test

Freeze `c3b4edfb88dbbd5661bb9a63682f30c70fa7055b` and the
[v9 rules](society-village.md#current-v9). Predict that some residents
without a local price could reach a stocked seller, especially in
assigned 102. If stale information or absence of staff dominates,
earlier departures may waste time without raising sales. Require
more paid meals and check hunger, severe cases, individual losses
of at least 365 hours, lost annual passes, sleep and displaced work.
Stop on serious harm, accounting error or replay drift.

[Jensen's fisheries study](https://academic.oup.com/qje/article-abstract/122/3/879/1879540)
motivates checking whether market information can redirect a trip.
Here a buyer has a stale quote, no live communications and no right
to reserve goods. The [#3029 critical-only trial](society-sim.md#remembered-meal-trips-3029)
paid on 73 of 633 starts but lost 118 meals overall. Those assigned
worlds used older rules. Use them for context, not as the control.

Run `python3 scripts/society_village.py --runner RUNNER --out DIR`
with a disposable instrumented runner for each arm. Use Teacher,
strict economy, 30 residents, six known seeds, both full layouts.
Leave independent worlds and Khorinis sealed.

- **Current** retains v9. In `appendSocialOptions` immediately after
  counting the counter meal, record all merchant and innkeeper
  slots plus the public counter for each low or critical food menu
  with no ration in the last 30 days. Include the buyer's own shelf
  and a placeholder if no seller exists. Use the actual origin,
  predicted destination, `walkTime`, committed time and price.
  This census never feeds a choice.
- **Early** adds only a remembered trip option. Allocate the existing
  `mealTrips` scratch state. Use `observeShop` for private sellers.
  For the municipal shop, use its posted point and only update the
  quote when nearby and staffed for retail. Keep one personal stocked
  observation for less than a day. Seeing the remembered shop empty
  clears it. Keep the existing travel limit, capacity, economic menu
  quota, price check against household funds and Teacher scoring.
- Replace the critical-only condition of the trip experiment with
  low but noncritical food, no ration, no local meal offer and no
  duty anchor. Require positive travel. For the town require departure
  during service and arrival before the 18:00 change or 22:00 close.
  A solo counter has no evening service. Private sellers have no posted schedule. No live remote search.
  Use the original walk and settlement, rechecking availability,
  price, money and stock. For the town check the clerk at the
  posted counter instead of the owner's personal position.
- Record trip and sleep rows in both arms using the existing
  `societyday.cpp` summary writer. Record five-minute critical food
  samples as in [#3287](society-access.md). Compare equal slots
  and daily closes. One `meal_paid` consumes one shelf portion and
  immediately adjusts the buyer's food level. Count it once, apart
  from later eating from personal stock.

For replay in the delivered runner use `--profile experimental --meal-plan off`
for both controls and `--profile experimental --meal-plan early` for both
treatments. Default `current` takes assigned from early and free from
control. The full seller census and spell samples were temporary.
Ordinary early runs retain `society-trips.csv`.

## Where the last month breaks down

In assigned 102, all 94 urgent decisions had a stocked seller other
than the buyer. Only 55 had staff and only 22 retained a willing
seller. Eight could afford a timely trip at the actual price, even
though 45 held at least the six-coin base price. Seven of the eight
led to the municipal counter and one to a private seller. None was
nearby. Before the critical threshold there were 33 potential trips
in 218 decisions but only two local offers.

Free 73 had no eligible stocked seller in 1,877 urgent or 2,445 low
menus. For seller 19, all 840 urgent decisions lacked both six coins
and stock on their own shelf. Granting access to that shelf could
not supply a meal in those observations. Elsewhere, free sellers
had their own merchandise in 841 urgent decisions. These are repeated
decisions, not 841 portions. Consuming shop inventory would require
an explicit withdrawal and would remove a portion from sale.

### Matched menu census

Days 336–365 of current. Urgent means critical, low excludes critical.
Each row counts decisions without personal or shared rations.
The 73/19 row is a subset. ≥6 and Own (positive own shelf) are
independent counts. From Stock through Ready each step requires at
least one **same seller** passing all preceding filters.

- Stock excludes self and the serving clerk buying from that counter.
  Staff requires an awake, stationary, active private merchant or an
  eligible clerk at the posted point. Accept excludes private refusal
  at the configured affinity cutoff. The town ignores dislike.
- Route includes time already committed and the one-hour travel cap.
  Timely requires arrival before the public shift boundary. Private
  sellers may move or close during travel. Funds uses the actual quote.
- Ready also excludes anchored nonurgent buyers and stock exhausted
  if outstanding meal and bulk trips settle first. There is no reserved
  queue. Public and private counts overlap. Local adds proximity.
  Offered counts actual meal options before experimental trips.
  Neither remote reach nor physical proximity guarantees settlement.

For each urgent buyer and second on days 337–365, look back 24 hours
for a low Ready menu of that resident. Exclude day 336 to avoid
truncating the lookback. In assigned villages 67 of 574 such decisions
had an earlier opportunity, none local. In assigned 102 that was
22 of 41 for slot 20 and 14 of 46 for slot 17. Slot 2 had none in
seven. In free villages it was 99 of 13,093, with 11 local, and
none in free 73. A single earlier opportunity may precede several
urgent decisions. These upper bounds do not imply the buyer knew
the location or that one meal would prevent all subsequent hunger.

| Layout | Seed | Stage | Menus | ≥6 | Own | Stock | Staff | Accept | Route | Timely | Funds | Ready | Public/private | Local | Offered |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | urgent | 63 | 11 | 0 | 63 | 44 | 28 | 28 | 27 | 0 | 0 | 0 / 0 | 0 | 0 |
| assigned | 1 | low | 117 | 10 | 0 | 117 | 74 | 61 | 61 | 60 | 4 | 4 | 1 / 4 | 1 | 1 |
| assigned | 41 | urgent | 255 | 22 | 0 | 255 | 167 | 68 | 68 | 67 | 5 | 5 | 1 / 4 | 2 | 2 |
| assigned | 41 | low | 475 | 77 | 0 | 475 | 289 | 195 | 195 | 195 | 32 | 31 | 16 / 21 | 4 | 4 |
| assigned | 73 | urgent | 37 | 12 | 0 | 37 | 25 | 25 | 25 | 25 | 7 | 7 | 0 / 7 | 0 | 0 |
| assigned | 73 | low | 89 | 33 | 0 | 89 | 55 | 55 | 55 | 55 | 11 | 11 | 0 / 11 | 1 | 1 |
| assigned | 101 | urgent | 87 | 27 | 0 | 87 | 59 | 46 | 46 | 46 | 19 | 19 | 2 / 18 | 1 | 1 |
| assigned | 101 | low | 213 | 69 | 0 | 213 | 159 | 124 | 124 | 121 | 52 | 51 | 16 / 44 | 5 | 5 |
| assigned | 102 | urgent | 94 | 45 | 0 | 94 | 55 | 22 | 22 | 22 | 8 | 8 | 7 / 1 | 0 | 0 |
| assigned | 102 | low | 218 | 81 | 0 | 218 | 132 | 73 | 73 | 73 | 34 | 33 | 20 / 15 | 2 | 2 |
| assigned | 103 | urgent | 43 | 3 | 0 | 43 | 30 | 26 | 26 | 26 | 1 | 1 | 0 / 1 | 1 | 1 |
| assigned | 103 | low | 178 | 51 | 5 | 178 | 114 | 80 | 80 | 80 | 16 | 16 | 7 / 14 | 5 | 5 |
| free | 1 | urgent | 3565 | 393 | 452 | 3113 | 1738 | 1534 | 1534 | 1534 | 5 | 5 | 0 / 5 | 1 | 1 |
| free | 1 | low | 4912 | 406 | 310 | 4602 | 2705 | 2405 | 2405 | 2405 | 22 | 22 | 0 / 22 | 2 | 2 |
| free | 41 | urgent | 1576 | 297 | 73 | 1503 | 813 | 705 | 705 | 705 | 7 | 7 | 0 / 7 | 1 | 1 |
| free | 41 | low | 2965 | 480 | 148 | 2817 | 1454 | 1246 | 1246 | 1246 | 19 | 19 | 0 / 19 | 1 | 1 |
| free | 73 | urgent | 1877 | 89 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 / 0 | 0 | 0 |
| free | 73 | low | 2445 | 140 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 / 0 | 0 | 0 |
| free | 73 | urgent 19 | 840 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 / 0 | 0 | 0 |
| free | 101 | urgent | 3146 | 237 | 254 | 2892 | 1894 | 1867 | 1867 | 1867 | 9 | 9 | 0 / 9 | 0 | 0 |
| free | 101 | low | 3862 | 245 | 212 | 3650 | 2286 | 2239 | 2239 | 2239 | 15 | 15 | 0 / 15 | 0 | 0 |
| free | 102 | urgent | 2626 | 270 | 51 | 2575 | 1495 | 1455 | 1455 | 1455 | 13 | 13 | 0 / 13 | 1 | 1 |
| free | 102 | low | 3414 | 311 | 106 | 3308 | 2006 | 1868 | 1868 | 1868 | 23 | 23 | 0 / 23 | 5 | 5 |
| free | 103 | urgent | 903 | 175 | 11 | 892 | 513 | 467 | 467 | 467 | 3 | 3 | 0 / 3 | 1 | 1 |
| free | 103 | low | 2160 | 491 | 44 | 2116 | 1190 | 994 | 994 | 994 | 31 | 31 | 0 / 31 | 7 | 7 |

In assigned 102 the eight urgent options cost 6–7 coins for buyers
holding 7–11. The walks took 222–401 planned seconds. The shortest
remaining public shift was 2,713 seconds. No buyer was ahead and
the economic quota was still open in each case. Across all assigned
urgent menus, the shift boundary removed two otherwise reachable
decisions before checking funds. Four local offers in each layout
reproduce [the earlier count](society-access.md).

## Trips and later customers

Assigned buyers paid on 30 of 231 starts. Public trips paid 13 of
39 versus 17 of 192 private. Of the 175 private failures, 103 sellers
moved, 71 closed and one trip was interrupted. The 26 unsuccessful
town visits failed availability. The experimental journal could label
an absent clerk as a moving owner. The delivered reporter groups
such counter failures under closed. In free villages 49 of 381 starts
paid and the remaining sellers moved (219) or closed (113).
Walk seconds are quoted at departure. A failed visit can still cost
time. Pending counts starts without a recorded outcome.

| Layout | Seed | Offered | Starts | Paid | Public | Failed | Pending | Walk-sec |
|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 71 | 20 | 2 | 0 | 18 | 0 | 5155 |
| assigned | 41 | 109 | 44 | 5 | 1 | 39 | 0 | 18656 |
| assigned | 73 | 152 | 56 | 4 | 1 | 52 | 0 | 23418 |
| assigned | 101 | 164 | 53 | 9 | 6 | 44 | 0 | 17925 |
| assigned | 102 | 80 | 28 | 4 | 2 | 24 | 0 | 9941 |
| assigned | 103 | 73 | 30 | 6 | 3 | 24 | 0 | 7690 |
| free | 1 | 237 | 61 | 4 | 0 | 57 | 0 | 19364 |
| free | 41 | 363 | 89 | 21 | 0 | 68 | 0 | 29303 |
| free | 73 | 233 | 60 | 5 | 0 | 55 | 0 | 20540 |
| free | 101 | 197 | 47 | 3 | 0 | 44 | 0 | 16993 |
| free | 102 | 298 | 79 | 11 | 0 | 68 | 0 | 26292 |
| free | 103 | 217 | 45 | 5 | 0 | 40 | 0 | 18599 |

For every paid early trip, use the same seller and second in both
runs. Look for the first strictly later settled or failed meal attempt
by a different buyer. In assigned villages the next buyer paid in
28 of 30 control windows and 26 of 30 early windows. In free villages
the counts were 44 of 49 and 38 of 49. No next attempt failed for
empty stock. Windows may overlap and the next buyer can differ.
The drop does not prove that the earlier buyer took the last portion.

## Distribution and decision

The intended example worsened. Assigned 102 lost 98 paid meals
and 17's critical hunger rose by 63.58 hours despite consuming
four more equivalents. Timing matters. The largest assigned loss
was 71.75 hours for 73/24, with 69.5 fewer equivalents and lower
sales. Assigned poverty rose 0.12 percentage points. Total sleep
increased but critical sleep time also rose by 14 hours. Keep those
costs visible alongside the new pass. The free aggregate hides
large losses, including a resident with no checkout in either arm.
Do not give everyone live knowledge. Investigate how lost earnings
and household supplies affect nonbuyers. Test earlier preparation
of available raw food under #3290, starting from the new defaults.

Annual current / early values and changes from current. Each meal payment
matches a meal consumed at settlement and a seller's meal sale. Losses and
gains sum negative and positive changes separately across matched resident
slots. They include later changes of income, schedule and food source.
They cannot identify displacement by any specific earlier buyer. Critical
sleep records time at a low sleep level. Slept counts time actually asleep
if the trip journal is present.

| Layout | Seed | Paid | Residents buying fewer | Lost | Gained | Critical sleep h | Δ slept h | Severe |
|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 4300 / 4288 | 14 | 164 | 152 | 233.75 / 220.08 | +5.67 | 0 / 0 |
| assigned | 41 | 3590 / 3658 | 15 | 266 | 334 | 184.17 / 191.50 | -57.17 | 0 / 0 |
| assigned | 73 | 3752 / 3733 | 15 | 286 | 267 | 246.75 / 239.50 | +148.92 | 0 / 0 |
| assigned | 101 | 4370 / 4319 | 14 | 389 | 338 | 153.83 / 197.92 | +167.08 | 0 / 0 |
| assigned | 102 | 4168 / 4070 | 19 | 229 | 131 | 148.00 / 154.42 | +139.25 | 0 / 0 |
| assigned | 103 | 3386 / 3631 | 9 | 114 | 359 | 182.83 / 159.92 | -109.00 | 0 / 0 |
| assigned | All | 23566 / 23699 | 86 | 1448 | 1581 | 1149.33 / 1163.33 | +294.75 | 0 / 0 |
| free | 1 | 1097 / 1092 | 13 | 114 | 109 | 7.92 / 2.42 | +27.33 | 7 / 9 |
| free | 41 | 998 / 1018 | 14 | 101 | 121 | 3.83 / 3.75 | -15.50 | 6 / 5 |
| free | 73 | 1162 / 1172 | 10 | 304 | 314 | 5.00 / 3.75 | -384.17 | 2 / 2 |
| free | 101 | 1147 / 1108 | 11 | 106 | 67 | 4.58 / 2.58 | -117.25 | 9 / 9 |
| free | 102 | 1129 / 1134 | 13 | 105 | 110 | 6.08 / 2.75 | -97.75 | 5 / 6 |
| free | 103 | 1123 / 1154 | 12 | 184 | 215 | 5.92 / 6.08 | -7.75 | 7 / 8 |
| free | All | 6656 / 6678 | 73 | 914 | 936 | 33.33 / 21.33 | -595.08 | 36 / 39 |

Longest continuous critical food spell by slot / first sample in elapsed seconds / hours. Five-minute samples span midnight. Earliest spell and then lower slot break ties.

| Layout | Seed | current | early |
|---|---|---|---|
| assigned | 1 | 24 / 30013800 / 11.83 | 24 / 18726600 / 17.17 |
| assigned | 41 | 26 / 13080000 / 20.08 | 25 / 26827800 / 15.67 |
| assigned | 73 | 20 / 16853400 / 11.75 | 19 / 6940800 / 16.08 |
| assigned | 101 | 26 / 25412700 / 16.83 | 29 / 13929600 / 15.08 |
| assigned | 102 | 20 / 25780200 / 11.58 | 17 / 11410200 / 16.75 |
| assigned | 103 | 24 / 25563300 / 23.25 | 14 / 24603600 / 13.00 |
| free | 1 | 26 / 20149200 / 67.50 | 26 / 25728000 / 38.17 |
| free | 41 | 27 / 5750100 / 43.25 | 25 / 5687100 / 34.83 |
| free | 73 | 19 / 29611500 / 54.33 | 16 / 30876000 / 40.42 |
| free | 101 | 29 / 29221500 / 38.67 | 19 / 25410900 / 46.58 |
| free | 102 | 9 / 30762300 / 72.92 | 8 / 28330800 / 35.08 |
| free | 103 | 25 / 24479400 / 37.92 | 27 / 21798300 / 65.67 |

Consumption includes stock, meals and fractional forage. Sales sum shop,
goods and peer receipts in coins. Poor counts resident-days. Worse counts
residents with more critical hunger. Severe starts at 365 annual critical
food hours. Large losses add at least 365 hours.

| Layout | Paid meals | N | Hunger h | Worse | Δ eaten | Δ sales | Δ poor | Δ slept h | Enter severe | Exit severe | Large losses |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3578.58 / 3363.08 | 83 | -374.7 | -5 | 79 | +294.75 | 0 | 0 | 0 |
| assigned | Fewer meals | 86 | 1952.50 / 2088.75 | 44 | -251.8 | -6725 | 116 | +308.50 | 0 | 0 | 0 |
| assigned | More meals | 89 | 1589.92 / 1247.58 | 37 | -62.3 | 6450 | -55 | -31.33 | 0 | 0 | 0 |
| assigned | Unchanged | 5 | 36.17 / 26.75 | 2 | -60.5 | 270 | 18 | +17.58 | 0 | 0 | 0 |
| free | All | 180 | 43247.08 / 42188.25 | 88 | -378.0 | -5017 | -38 | -595.08 | 12 | 9 | 1 |
| free | Fewer meals | 73 | 14796.75 / 16044.75 | 42 | -287.3 | -8155 | 1081 | +115.00 | 9 | 3 | 0 |
| free | More meals | 93 | 23156.17 / 21261.67 | 41 | -163.0 | 3463 | -1075 | -739.42 | 3 | 4 | 0 |
| free | Unchanged | 14 | 5294.17 / 4881.83 | 5 | +72.3 | -325 | -44 | +29.33 | 0 | 2 | 1 |

All new severe cases and large losses, the two largest hunger increases and the largest paid meal loss per layout.

| Layout | Seed/slot | Paid | Hunger h | Δ h | Δ eaten | Δ sales | Δ poor | Δ slept h |
|---|---|---|---|---|---|---|---|---|
| assigned | 73/24 | 110 / 102 | 6.50 / 78.25 | +71.75 | -69.5 | -505 | -20 | -24.25 |
| assigned | 101/22 | 353 / 249 | 1.50 / 3.58 | +2.08 | +0.2 | 103 | -8 | +2.67 |
| assigned | 102/17 | 21 / 20 | 114.58 / 178.17 | +63.58 | +4.0 | -73 | 31 | +5.42 |
| free | 1/19 | 25 / 28 | 254.58 / 576.50 | +321.92 | -42.3 | -111 | -22 | -85.67 |
| free | 1/20 | 13 / 10 | 177.42 / 407.00 | +229.58 | -36.2 | -438 | -74 | -8.75 |
| free | 1/27 | 16 / 14 | 310.33 / 408.58 | +98.25 | -40.6 | -346 | -6 | -13.75 |
| free | 1/28 | 46 / 38 | 154.67 / 393.17 | +238.50 | -33.7 | 257 | 56 | +1.50 |
| free | 41/24 | 25 / 18 | 234.75 / 422.75 | +188.00 | +6.0 | 76 | 56 | +5.33 |
| free | 73/18 | 9 / 7 | 326.33 / 459.67 | +133.33 | -16.1 | -138 | -16 | -11.75 |
| free | 73/20 | 289 / 172 | 177.17 / 206.33 | +29.17 | -15.7 | -387 | -30 | -2.75 |
| free | 101/7 | 20 / 25 | 227.83 / 409.25 | +181.42 | -14.5 | 167 | 21 | -13.50 |
| free | 101/12 | 73 / 59 | 360.92 / 366.33 | +5.42 | -5.8 | 79 | 53 | +16.08 |
| free | 101/27 | 0 / 0 | 626.25 / 1271.67 | +645.42 | -65.4 | 230 | 12 | -29.92 |
| free | 102/24 | 33 / 42 | 274.83 / 393.17 | +118.33 | +8.8 | -125 | 36 | -4.17 |
| free | 102/28 | 34 / 32 | 289.92 / 415.50 | +125.58 | -34.6 | -50 | 20 | +1.50 |
| free | 103/19 | 32 / 24 | 272.33 / 416.17 | +143.83 | -35.7 | -474 | 62 | +10.50 |
| free | 103/29 | 17 / 7 | 314.92 / 402.92 | +88.00 | -3.0 | -85 | 160 | -61.25 |

## World outcomes and accounting

Current in the tables means the frozen v9 control. Early means the
same intervention in both layouts. For [#3038](society-transfer.md),
annual hunger was 39,049.58 assigned and 811,012.08 free hours with
no passes. Compare the new assigned pass with that reference and
with v9 separately. One pass in 12 villages does not establish
transfer readiness.

Use the [annual gates and units](society-transfer.md). The second
table gives other critical person-hours. First Δ is the first
different world close. All input hashes matched. Current reproduced
the archived v9 outputs excluding extra traces. Early seed 102
repeated byte for byte. Daily ready balances include two portions
per port shipment, consumption, losses and closing stores. Weekly
cash reports reconcile resident, household, treasury and escrow
flows. No unpaid shift, missed work pay, open escrow or unsettled
advance remained at year end. Work plus forage stayed within available
person-time. Five-minute hunger totals matched each resident.

| Layout | Arm | Critical food h at 7 / 30 / 365 | Poor % | Gini | Work h | Price | Meals | Turnover | Gross | Spoiled | Passes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 7.67 / 185.67 / 3578.58 | 5.48 | 0.683 | 348436 | 6.33 | 23566 | 820983 | 258494 | 66908 | 0 |
| assigned | early | 9.58 / 178.67 / 3363.08 | 5.6 | 0.684 | 348838 | 6.32 | 23699 | 820978 | 258357 | 67153 | 1 |
| free | current | 2.08 / 181.58 / 43247.08 | 36.36 | 0.789 | 295015 | 6.65 | 6656 | 378241 | 230196 | 56454 | 0 |
| free | early | 2.08 / 174.92 / 42188.25 | 36.3 | 0.788 | 295102 | 6.64 | 6678 | 373224 | 230248 | 56927 | 0 |

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | current | 49513.7 | 1149.3 | 199.6 | 225.4 | 33.3 | 0.0 | 0.0 |
| assigned | early | 48656.5 | 1163.3 | 239.8 | 262.8 | 29.4 | 0.0 | 0.0 |
| free | current | 84151.8 | 33.3 | 37.5 | 90.0 | 3.1 | 0.0 | 0.0 |
| free | early | 82387.5 | 21.3 | 32.9 | 91.5 | 6.6 | 0.0 | 0.0 |

| Layout | Seed | Arm | Hunger h at 7 / 30 / 365 | Poor % | Gini | Work h | Gross | Spoiled | Price | Meals | First Δ day | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | current | 5.33 / 8.5 / 398.08 | 4.6 | 0.662 | 57758 | 43762 | 11703 | 6.46 | 4300 | - | hunger |
| assigned | 41 | current | 1.0 / 73.67 / 907.5 | 8.12 | 0.721 | 58152 | 42050 | 10545 | 6.36 | 3590 | - | poverty hunger |
| assigned | 73 | current | 0.33 / 48.5 / 589.33 | 8.21 | 0.702 | 57963 | 43046 | 11454 | 6.25 | 3752 | - | poverty |
| assigned | 101 | current | 0.67 / 25.75 / 605.42 | 4.37 | 0.683 | 58448 | 44334 | 11343 | 6.14 | 4370 | - | hunger |
| assigned | 102 | current | 0.0 / 1.17 / 519.33 | 2.82 | 0.654 | 57755 | 42583 | 10751 | 6.54 | 4168 | - | hunger |
| assigned | 103 | current | 0.33 / 28.08 / 558.92 | 4.78 | 0.678 | 58361 | 42719 | 11112 | 6.19 | 3386 | - | hunger |
| assigned | 1 | early | 5.33 / 9.33 / 362.5 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | 19 | hunger |
| assigned | 41 | early | 1.0 / 75.75 / 873.25 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | 17 | poverty |
| assigned | 73 | early | 0.33 / 27.17 / 589.33 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | 9 | poverty hunger |
| assigned | 101 | early | 2.58 / 27.42 / 638.08 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | 3 | hunger |
| assigned | 102 | early | 0.0 / 10.92 / 653.92 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | 19 | hunger |
| assigned | 103 | early | 0.33 / 28.08 / 246.0 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | 92 | pass |
| free | 1 | current | 0.17 / 23.92 / 8532.5 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | - | poverty hunger |
| free | 41 | current | 0.08 / 80.83 / 7143.75 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | - | poverty inequality hunger |
| free | 73 | current | 0.33 / 29.5 / 5206.0 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | - | poverty inequality hunger |
| free | 101 | current | 0.08 / 8.42 / 9635.17 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | - | poverty hunger |
| free | 102 | current | 0.08 / 0.92 / 6858.33 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | - | poverty inequality hunger |
| free | 103 | current | 1.33 / 38.0 / 5871.33 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | - | poverty inequality hunger |
| free | 1 | early | 0.17 / 23.92 / 9239.25 | 41.29 | 0.722 | 48991 | 38538 | 10078 | 6.46 | 1092 | 32 | poverty hunger |
| free | 41 | early | 0.08 / 78.5 / 6077.67 | 38.86 | 0.858 | 49107 | 37814 | 9542 | 6.67 | 1018 | 18 | poverty inequality hunger |
| free | 73 | early | 0.33 / 46.17 / 4242.83 | 27.2 | 0.801 | 49233 | 38534 | 9254 | 6.86 | 1172 | 22 | poverty inequality hunger |
| free | 101 | early | 0.08 / 8.42 / 10355.33 | 39.93 | 0.756 | 49273 | 38056 | 8695 | 6.53 | 1108 | 58 | poverty inequality hunger |
| free | 102 | early | 0.08 / 3.92 / 6129.5 | 34.21 | 0.78 | 49312 | 38955 | 9411 | 6.69 | 1134 | 20 | poverty inequality hunger |
| free | 103 | early | 1.33 / 14.0 / 6143.67 | 36.32 | 0.812 | 49186 | 38351 | 9947 | 6.63 | 1154 | 23 | poverty inequality hunger |
