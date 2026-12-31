# Food by purchase unit (#3355)

## How it works now

[Village current v12](society-village.md#current-v12) assigns energy at
checkout in [food.cpp](../Jivat/common/society/food.cpp). We chose package
sizes and used [reference food data](society-food-variety.md) for density.

| Transaction | Model units | kcal |
|---|---|---:|
| Single takeaway (#3345 trial) | 500 g rye loaf | 1,300 |
| Pair including peer sales | Loaf and 400 g dry salami | 1,300 + 1,480 |
| Served meal | 250 g rye, 150 g dry salami, 50 g cheddar, 250 mL whole milk | 650 + 555 + 202 + 155 = 1,562 |

Shelves still hold interchangeable units. Personal and household stocks
carry FIFO energy through transfers, sharing and waste. Eating consumes a
whole unit. Only the served meal counts immediately. See products_eaten
and product_kcal in the energy ledger. No independent product supply,
choice, cutting, product shelf lives or save migration. Keep dated stock
and in-kind pay separate from product runs. A wage trial inherits the
ordinary energy settings but drops product tags.

Initial and nonmarket food uses 1,800 kcal assigned and 2,000 free,
prorated for partial gathers. These are fitted meal equivalents. We kept
the same physical products across layouts. [Satiety varies even at equal
energy](https://pubmed.ncbi.nlm.nih.gov/7498104/). We varied appetite
separately as a gameplay assumption. Once cumulative intake reaches one
ordinary portion, food need decays at 100/120 or 100/150 of the old rate
respectively for resident NPCs. This persists across meals. It is not a
timer for each item. A full portion still restores 0.75 appetite units.
Prices and harvest effort stay at their previous settings.

## Plan and log

Run the [village matrix](society-village.md) with the Teacher in strict
economy, 30 residents, assigned and free, seeds 1, 41, 73, 101–103.
Use distinct output directories. With a built day runner, for example

```sh
python3 scripts/society_village.py --runner ./day --out base --profile experimental --portion-kcal 1000
python3 scripts/society_village.py --runner ./day --out current
python3 scripts/society_village.py --runner ./day --out one --profile experimental --single-portion
python3 scripts/society_nutrition.py current current.csv
```

Add --single-portion to base for oldone. For each sweep use experimental
with --portion-kcal N. kN holds appetite constant, sN adds --satiety-percent
N/10 and mN_X sets it to X/10. pN_P sets it to P and adds --product-meals.
Pack uses experimental --pack-meals. Two isolated sensitivity runs changed
the served/pair bids from 6/8 to 9/11 (prices) or multiplied harvestSeconds
and FieldLot by 1.5 (labor). These probes do not model recipe costs.

### Decision

We expected larger meals to reduce depletion, especially for workers.
Screen for accounting errors and new severe hunger first. Then compare
week-long depletion, depleted days, critical hunger and distribution.
Keep annual acceptance separate. These are tuning worlds without holdouts.
The historical #3038 comparison was 39,049.58 / 811,012.08 critical hours.
Both v11 and v12 pass **0/12** annual gates. All selected layouts replayed
the corresponding product runs. The uniform control and oldone reproduced
the previous #3345 runs. We checked food, time, obligations, escrow,
wallets and energy balances, including overflow and product intake.

* Extra energy alone can worsen food access. Free k1500 has 36 severe
  cases. Scaling satiety proportionally cuts purchases and can leave
  long energy deficits. Uniform m2000_1500 gave only six prolonged cases
  free. Replacing those purchases with measured units raises that to 38.
  This cost matters when interpreting the product model.
* Assigned p1800_120 eliminates prolonged cases. p1500_110 leaves one.
  p1800_150 passes seed 102 (37.92 critical hours versus 147) and reduces
  hunger further but raises depleted days from 96 to 492 and chronic
  cases from one to six. Free p1800_120 leaves four severe cases.
  p2000_150 avoids those and beats p1800_150 on prolonged depletion.
* Guard coverage improves, yet counter 6 sells fewer meals and bulk
  portions. Assigned poverty rises and free wealth concentrates.
  Reserve overflow rises to 53.9M / 30.8M kcal. Extra food can be wasted
  while other residents still lack cash or access. Free 103/25 reaches
  a 68-hour gap. Inspect work and cash timing before raising energy again.
* #3345 improves on its old run but increases critical hours against v12
  in both layouts and introduces a severe assigned case. Free prolonged
  cases fall to 27 while poverty rises to 37.72%. Keep optional. Test
  selling a fraction of a loaf with proportional relief, stock and price
  next. Track displaced hunger and seller income. Packing alone does not
  resolve free access. Higher prices reduce free depleted days but raise
  poverty. Slower harvest leaves 40 prolonged cases free.

## Evidence

Days counts depleted resident-days. Pass uses the existing village score.
The first four sweeps show layout totals. Detailed adoption and sensitivity
tables follow. Duty and retail counts come from diagnostic probes.

## Uniform energy

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 9.58 / 197.17 / 3018.58 | 0 | 0 / 12 / 1011 | 0 | 9 | 0 | 0 | 9 | 14 | 2 | 4.63 | 0.679 |
| assigned | k1200 | 9.58 / 178.67 / 3607.67 | 0 | 0 / 0 / 301 | 0 | 3 | 0 | 0 | 3 | 2 | 1 | 5.64 | 0.679 |
| assigned | k1500 | 9.58 / 178.67 / 3363.08 | 1 | 0 / 0 / 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 5.6 | 0.684 |
| assigned | k1800 | 9.58 / 178.67 / 3363.08 | 1 | 0 / 0 / 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 5.6 | 0.684 |
| assigned | k2000 | 9.58 / 178.67 / 3363.08 | 1 | 0 / 0 / 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 5.6 | 0.684 |
| free | base | 2.08 / 242.17 / 20687.33 | 0 | 0 / 28 / 26421 | 3 | 138 | 1 | 2 | 137 | 87 | 121 | 36.34 | 0.784 |
| free | k1200 | 2.08 / 181.58 / 37169.25 | 0 | 0 / 0 / 2675 | 25 | 27 | 4 | 21 | 23 | 10 | 22 | 36.72 | 0.784 |
| free | k1500 | 2.08 / 181.58 / 41841.25 | 0 | 0 / 0 / 414 | 36 | 5 | 2 | 34 | 3 | 1 | 4 | 36.18 | 0.789 |
| free | k1800 | 2.08 / 181.58 / 43179.25 | 0 | 0 / 0 / 57 | 36 | 1 | 1 | 35 | 0 | 0 | 2 | 36.68 | 0.79 |
| free | k2000 | 2.08 / 181.58 / 43290.08 | 0 | 0 / 0 / 24 | 36 | 1 | 1 | 35 | 0 | 0 | 1 | 36.39 | 0.788 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 192990614 | 15313672 | 177676942 | 178089709 | 1353777 | 32 | 31 | 1 | 9 | 2 | 197 | 30.69 @ 101/21 |
| assigned | k1200 | 226835577 | 46404740 | 180430837 | 178155460 | 372599 | 7 | 7 | 0 | 7 | 1 | 16 | 35.02 @ 1/24 |
| assigned | k1500 | 284338728 | 103210748 | 181127980 | 178221043 | 0 | 0 | 0 | 0 | – | 0 | 0 | 29.77 @ 102/17 |
| assigned | k1800 | 341206474 | 160061164 | 181145310 | 178221043 | 0 | 0 | 0 | 0 | – | 0 | 0 | 29.77 @ 102/17 |
| assigned | k2000 | 379118304 | 197971545 | 181146760 | 178221043 | 0 | 0 | 0 | 0 | – | 0 | 0 | 29.77 @ 102/17 |
| free | base | 178318791 | 3673238 | 174645553 | 182509516 | 6002486 | 139 | 87 | 52 | 30 | 71 | 342 | 61.22 @ 1/19 |
| free | k1200 | 209508501 | 26630998 | 182877503 | 182148575 | 735455 | 32 | 12 | 20 | 18.0 | 4 | 249 | 82.68 @ 1/26 |
| free | k1500 | 260937728 | 76579096 | 184358632 | 181843680 | 144499 | 6 | 2 | 4 | 11.5 | 1 | 44 | 82.68 @ 1/26 |
| free | k1800 | 312453725 | 128029665 | 184424060 | 181670890 | 45115 | 3 | 1 | 2 | 18 | 0 | 28 | 88.54 @ 102/9 |
| free | k2000 | 346993577 | 162458633 | 184534944 | 181680267 | 26500 | 1 | 1 | 0 | 16 | 1 | 14 | 88.54 @ 102/9 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 259689 | 192991 | 65046 | 347578 | 43890 | 13 | 13 | 201819 | 0 | 23214 | 49590 | 5.16 | 256040 | 36402 | 3588 | 835411 |
| assigned | k1200 | 258894 | 189030 | 68215 | 348698 | 43568 | 13 | 13 | 201668 | 0 | 23838 | 48410 | 5.2 | 251501 | 36124 | 3589 | 818110 |
| assigned | k1500 | 258357 | 189559 | 67153 | 348838 | 43730 | 13 | 13 | 201396 | 0 | 23699 | 48607 | 5.2 | 252979 | 36153 | 3591 | 820978 |
| assigned | k1800 | 258357 | 189559 | 67153 | 348838 | 43730 | 13 | 13 | 201396 | 0 | 23699 | 48607 | 5.2 | 252979 | 36153 | 3591 | 820978 |
| assigned | k2000 | 258357 | 189559 | 67153 | 348838 | 43730 | 13 | 13 | 201396 | 0 | 23699 | 48607 | 5.2 | 252979 | 36153 | 3591 | 820978 |
| free | base | 244013 | 178319 | 65442 | 289797 | 0 | 24 | 15 | 94 | 0 | 6439 | 10211 | 5.81 | 59313 | 8325 | 3545 | 371769 |
| free | k1200 | 232783 | 174590 | 57998 | 294655 | 0 | 21 | 13 | 80 | 0 | 6607 | 10283 | 5.83 | 59913 | 8445 | 3546 | 373830 |
| free | k1500 | 230719 | 173958 | 56563 | 294934 | 0 | 29 | 15 | 94 | 0 | 6617 | 10321 | 5.83 | 60165 | 8469 | 3523 | 378750 |
| free | k1800 | 230373 | 173585 | 56600 | 294999 | 0 | 29 | 15 | 94 | 0 | 6645 | 10337 | 5.83 | 60296 | 8491 | 3520 | 377878 |
| free | k2000 | 230154 | 173497 | 56493 | 295012 | 0 | 29 | 15 | 94 | 0 | 6656 | 10350 | 5.84 | 60393 | 8503 | 3520 | 377380 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | base | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | k1200 | 48896.17 | 1161.5 | 124.0 | 270.92 | 36.33 | 0.0 | 0.0 |
| assigned | k1500 | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| assigned | k1800 | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| assigned | k2000 | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| free | base | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | k1200 | 75360.83 | 29.67 | 30.83 | 86.25 | 6.92 | 0.0 | 0.0 |
| free | k1500 | 82038.58 | 27.33 | 42.5 | 85.17 | 6.5 | 0.0 | 0.0 |
| free | k1800 | 83883.17 | 32.42 | 33.42 | 90.5 | 2.92 | 0.0 | 0.0 |
| free | k2000 | 84049.17 | 33.0 | 36.67 | 90.0 | 3.08 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | poor | 92 | 3045 | 2460.58 | 537 | 423994 | 153492 | 7 | 10323 | 339382 | 11479 |
| assigned | base | others | 88 | 0 | 558.0 | 474 | 929783 | 194086 | 6 | 191496 | 496029 | 11735 |
| assigned | k1200 | poor | 92 | 3674 | 3007.17 | 168 | 132299 | 155312 | 7 | 10236 | 327374 | 11880 |
| assigned | k1200 | others | 88 | 34 | 600.5 | 133 | 240300 | 193386 | 6 | 191432 | 490736 | 11958 |
| assigned | k1500 | poor | 92 | 3631 | 2921.17 | 0 | 0 | 154543 | 7 | 10266 | 324330 | 11818 |
| assigned | k1500 | others | 88 | 50 | 441.92 | 0 | 0 | 194295 | 6 | 191130 | 496648 | 11881 |
| assigned | k1800 | poor | 92 | 3631 | 2921.17 | 0 | 0 | 154543 | 7 | 10266 | 324330 | 11818 |
| assigned | k1800 | others | 88 | 50 | 441.92 | 0 | 0 | 194295 | 6 | 191130 | 496648 | 11881 |
| assigned | k2000 | poor | 92 | 3631 | 2921.17 | 0 | 0 | 154543 | 7 | 10266 | 324330 | 11818 |
| assigned | k2000 | others | 88 | 50 | 441.92 | 0 | 0 | 194295 | 6 | 191130 | 496648 | 11881 |
| free | base | poor | 177 | 23876 | 20680.25 | 25529 | 5678880 | 287447 | 15 | 94 | 350525 | 6352 |
| free | base | others | 3 | 0 | 7.08 | 892 | 323606 | 2350 | 0 | 0 | 21244 | 87 |
| free | k1200 | poor | 177 | 24050 | 37094.17 | 2673 | 734263 | 292091 | 13 | 80 | 352211 | 6530 |
| free | k1200 | others | 3 | 76 | 75.08 | 2 | 1192 | 2563 | 0 | 0 | 21619 | 77 |
| free | k1500 | poor | 177 | 23701 | 41795.42 | 414 | 144499 | 292378 | 15 | 94 | 357006 | 6540 |
| free | k1500 | others | 3 | 66 | 45.83 | 0 | 0 | 2556 | 0 | 0 | 21744 | 77 |
| free | k1800 | poor | 177 | 24036 | 43133.25 | 57 | 45115 | 292467 | 15 | 94 | 355972 | 6568 |
| free | k1800 | others | 3 | 63 | 46.0 | 0 | 0 | 2532 | 0 | 0 | 21906 | 77 |
| free | k2000 | poor | 177 | 23844 | 43234.42 | 24 | 26500 | 292474 | 15 | 94 | 355354 | 6579 |
| free | k2000 | others | 3 | 62 | 55.67 | 0 | 0 | 2539 | 0 | 0 | 22026 | 77 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | k1200 | 88 | 79 | 0 | 0 | 0 | 0 | 6 | 1083 | 40938 |
| assigned | k1500 | 93 | 74 | 0 | 0 | 0 | 0 | 9 | 1167 | 38816 |
| assigned | k1800 | 93 | 74 | 0 | 0 | 0 | 0 | 9 | 1167 | 38816 |
| assigned | k2000 | 93 | 74 | 0 | 0 | 0 | 0 | 9 | 1167 | 38816 |
| free | k1200 | 162 | 18 | 22 | 0 | 5 | 0 | 111 | 50 | 28270 |
| free | k1500 | 170 | 9 | 33 | 0 | 7 | 0 | 133 | 50 | 28972 |
| free | k1800 | 172 | 8 | 33 | 0 | 8 | 0 | 137 | 50 | 30054 |
| free | k2000 | 169 | 11 | 33 | 0 | 8 | 0 | 137 | 50 | 29977 |

## Proportional duration

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 9.58 / 197.17 / 3018.58 | 0 | 0 / 12 / 1011 | 0 | 9 | 0 | 0 | 9 | 14 | 2 | 4.63 | 0.679 |
| assigned | s1200 | 3.33 / 81.75 / 1721.17 | 0 | 0 / 21 / 999 | 0 | 6 | 0 | 0 | 6 | 1 | 6 | 7.23 | 0.687 |
| assigned | s1500 | 2.75 / 50.83 / 516.0 | 0 | 0 / 3 / 419 | 0 | 3 | 0 | 0 | 3 | 30 | 3 | 8.92 | 0.697 |
| assigned | s1800 | 1.75 / 9.25 / 223.42 | 0 | 0 / 46 / 1098 | 0 | 4 | 0 | 0 | 4 | 6 | 5 | 9.63 | 0.706 |
| assigned | s2000 | 2.33 / 12.33 / 183.5 | 0 | 0 / 38 / 985 | 0 | 2 | 0 | 0 | 2 | 0 | 3 | 10.57 | 0.71 |
| free | base | 2.08 / 242.17 / 20687.33 | 0 | 0 / 28 / 26421 | 3 | 138 | 1 | 2 | 137 | 87 | 121 | 36.34 | 0.784 |
| free | s1200 | 1.83 / 54.67 / 9498.5 | 0 | 0 / 24 / 18655 | 1 | 112 | 0 | 1 | 112 | 47 | 79 | 34.41 | 0.867 |
| free | s1500 | 0.92 / 21.17 / 4516.75 | 0 | 0 / 38 / 14234 | 0 | 92 | 0 | 0 | 92 | 35 | 57 | 35.84 | 0.841 |
| free | s1800 | 1.33 / 14.33 / 2450.5 | 0 | 0 / 14 / 9066 | 0 | 71 | 0 | 0 | 71 | 24 | 39 | 37.35 | 0.86 |
| free | s2000 | 0.33 / 3.83 / 1303.92 | 0 | 0 / 16 / 8205 | 0 | 68 | 0 | 0 | 68 | 18 | 42 | 38.53 | 0.858 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 192990614 | 15313672 | 177676942 | 178089709 | 1353777 | 32 | 31 | 1 | 9 | 2 | 197 | 30.69 @ 101/21 |
| assigned | s1200 | 191681037 | 15220250 | 176460787 | 177508667 | 2190649 | 30 | 30 | 0 | 7.0 | 6 | 16 | 46.23 @ 103/25 |
| assigned | s1500 | 192699397 | 16842109 | 175857288 | 177198741 | 2344767 | 32 | 32 | 0 | 7.0 | 3 | 14 | 37.5 @ 73/23 |
| assigned | s1800 | 195184632 | 19593331 | 175591301 | 177407496 | 3003395 | 33 | 33 | 0 | 7 | 5 | 28 | 41.11 @ 101/21 |
| assigned | s2000 | 195787209 | 21001226 | 174785983 | 177012518 | 3622684 | 37 | 37 | 0 | 7 | 3 | 7 | 39.94 @ 103/13 |
| free | base | 178318791 | 3673238 | 174645553 | 182509516 | 6002486 | 139 | 87 | 52 | 30 | 71 | 342 | 61.22 @ 1/19 |
| free | s1200 | 183362559 | 5875951 | 177486607 | 182579896 | 4221815 | 112 | 85 | 27 | 30 | 53 | 335 | 47.75 @ 101/22 |
| free | s1500 | 188458867 | 10007566 | 178451301 | 182223148 | 3569633 | 97 | 82 | 15 | 21.5 | 45 | 327 | 58.7 @ 101/24 |
| free | s1800 | 194399936 | 14013032 | 180386904 | 182535858 | 2601589 | 81 | 75 | 6 | 19 | 34 | 168 | 58.74 @ 73/24 |
| free | s2000 | 195521487 | 15433572 | 180087915 | 182487377 | 2838178 | 73 | 65 | 8 | 19 | 36 | 309 | 54.5 @ 101/29 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 259689 | 192991 | 65046 | 347578 | 43890 | 13 | 13 | 201819 | 0 | 23214 | 49590 | 5.16 | 256040 | 36402 | 3588 | 835411 |
| assigned | s1200 | 237309 | 159734 | 75795 | 348236 | 45033 | 13 | 13 | 202515 | 0 | 21068 | 39292 | 5.21 | 204749 | 30180 | 3597 | 678783 |
| assigned | s1500 | 216197 | 128466 | 85935 | 348725 | 45226 | 13 | 13 | 201603 | 0 | 18745 | 32157 | 5.26 | 169306 | 25451 | 3590 | 548552 |
| assigned | s1800 | 200790 | 108436 | 90632 | 349162 | 46419 | 14 | 14 | 200692 | 0 | 17738 | 28386 | 5.34 | 151509 | 23062 | 3591 | 474807 |
| assigned | s2000 | 193389 | 97894 | 93663 | 349502 | 46072 | 12 | 12 | 201247 | 0 | 17138 | 26276 | 5.39 | 141611 | 21707 | 3593 | 436382 |
| free | base | 244013 | 178319 | 65442 | 289797 | 0 | 24 | 15 | 94 | 0 | 6439 | 10211 | 5.81 | 59313 | 8325 | 3545 | 371769 |
| free | s1200 | 223481 | 152802 | 70391 | 292081 | 0 | 12 | 7 | 44 | 0 | 5624 | 8282 | 6.02 | 49839 | 6953 | 3568 | 319468 |
| free | s1500 | 203074 | 125639 | 77106 | 293805 | 0 | 6 | 5 | 32 | 0 | 6218 | 8578 | 6.1 | 52362 | 7398 | 3564 | 280733 |
| free | s1800 | 190501 | 108000 | 82126 | 294778 | 0 | 8 | 7 | 46 | 0 | 5629 | 7661 | 6.15 | 47086 | 6645 | 3561 | 232953 |
| free | s2000 | 183572 | 97761 | 85527 | 295361 | 0 | 8 | 6 | 36 | 0 | 4943 | 6561 | 6.2 | 40692 | 5752 | 3484 | 207811 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | base | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | s1200 | 55815.25 | 1138.0 | 195.42 | 271.67 | 42.25 | 0.0 | 0.0 |
| assigned | s1500 | 61316.08 | 911.17 | 110.5 | 299.0 | 35.92 | 0.0 | 0.0 |
| assigned | s1800 | 69688.25 | 852.17 | 184.5 | 273.75 | 37.75 | 0.0 | 0.0 |
| assigned | s2000 | 73731.17 | 933.33 | 322.42 | 294.92 | 40.67 | 0.0 | 0.0 |
| free | base | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | s1200 | 55626.42 | 21.58 | 14.67 | 75.67 | 4.67 | 0.0 | 0.0 |
| free | s1500 | 80310.5 | 9.92 | 62.58 | 76.58 | 3.25 | 0.0 | 0.0 |
| free | s1800 | 88381.92 | 6.58 | 34.58 | 55.17 | 0.67 | 0.0 | 0.0 |
| free | s2000 | 105227.67 | 8.08 | 104.67 | 63.17 | 1.25 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | poor | 92 | 3045 | 2460.58 | 537 | 423994 | 153492 | 7 | 10323 | 339382 | 11479 |
| assigned | base | others | 88 | 0 | 558.0 | 474 | 929783 | 194086 | 6 | 191496 | 496029 | 11735 |
| assigned | s1200 | poor | 92 | 4632 | 1478.08 | 421 | 577413 | 156615 | 7 | 9945 | 273455 | 10641 |
| assigned | s1200 | others | 88 | 120 | 243.08 | 578 | 1613237 | 191621 | 6 | 192570 | 405328 | 10427 |
| assigned | s1500 | poor | 92 | 5561 | 437.58 | 122 | 579344 | 156892 | 7 | 9790 | 215039 | 8934 |
| assigned | s1500 | others | 88 | 302 | 78.42 | 297 | 1765423 | 191833 | 6 | 191813 | 333513 | 9811 |
| assigned | s1800 | poor | 92 | 5956 | 162.42 | 183 | 635300 | 157233 | 8 | 9629 | 181717 | 8191 |
| assigned | s1800 | others | 88 | 370 | 61.0 | 915 | 2368095 | 191929 | 6 | 191063 | 293090 | 9547 |
| assigned | s2000 | poor | 92 | 6448 | 135.75 | 231 | 772967 | 159108 | 7 | 9571 | 162909 | 7659 |
| assigned | s2000 | others | 88 | 495 | 47.75 | 754 | 2849717 | 190394 | 5 | 191676 | 273473 | 9479 |
| free | base | poor | 177 | 23876 | 20680.25 | 25529 | 5678880 | 287447 | 15 | 94 | 350525 | 6352 |
| free | base | others | 3 | 0 | 7.08 | 892 | 323606 | 2350 | 0 | 0 | 21244 | 87 |
| free | s1200 | poor | 177 | 22379 | 9472.17 | 18143 | 4040959 | 287973 | 7 | 44 | 306916 | 5599 |
| free | s1200 | others | 3 | 228 | 26.33 | 512 | 180856 | 4108 | 0 | 0 | 12552 | 25 |
| free | s1500 | poor | 177 | 23328 | 4515.5 | 13907 | 3515749 | 290945 | 5 | 32 | 270789 | 6169 |
| free | s1500 | others | 3 | 220 | 1.25 | 327 | 53883 | 2860 | 0 | 0 | 9944 | 49 |
| free | s1800 | poor | 177 | 24333 | 2446.92 | 8800 | 2549642 | 291604 | 7 | 46 | 222823 | 5589 |
| free | s1800 | others | 3 | 208 | 3.58 | 266 | 51947 | 3174 | 0 | 0 | 10130 | 40 |
| free | s2000 | poor | 177 | 25076 | 1302.42 | 8077 | 2801863 | 292596 | 6 | 36 | 200091 | 4899 |
| free | s2000 | others | 3 | 240 | 1.5 | 128 | 36315 | 2764 | 0 | 0 | 7720 | 44 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | s1200 | 65 | 100 | 0 | 0 | 0 | 1 | 4 | 814 | 164097 |
| assigned | s1500 | 29 | 135 | 0 | 0 | 0 | 1 | 7 | 1263 | 288968 |
| assigned | s1800 | 15 | 150 | 0 | 0 | 0 | 2 | 7 | 1946 | 361680 |
| assigned | s2000 | 14 | 148 | 0 | 0 | 0 | 1 | 8 | 1649 | 399576 |
| free | s1200 | 27 | 153 | 1 | 3 | 0 | 3 | 29 | 87 | 95739 |
| free | s1500 | 4 | 174 | 0 | 3 | 0 | 0 | 46 | 94 | 113643 |
| free | s1800 | 3 | 177 | 0 | 3 | 0 | 3 | 70 | 94 | 156430 |
| free | s2000 | 2 | 176 | 0 | 3 | 0 | 2 | 72 | 94 | 177787 |

## Intermediate duration

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 9.58 / 197.17 / 3018.58 | 0 | 0 / 12 / 1011 | 0 | 9 | 0 | 0 | 9 | 14 | 2 | 4.63 | 0.679 |
| assigned | m1500_1100 | 8.67 / 137.92 / 1814.0 | 0 | 0 / 0 / 6 | 0 | 0 | 0 | 0 | 0 | 3 | 0 | 6.09 | 0.69 |
| assigned | m1500_1200 | 3.33 / 121.83 / 2034.75 | 0 | 0 / 0 / 100 | 1 | 1 | 0 | 1 | 1 | 13 | 0 | 7.79 | 0.686 |
| assigned | m1800_1200 | 3.33 / 120.58 / 1922.08 | 0 | 0 / 0 / 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 7.46 | 0.69 |
| assigned | m2000_1200 | 3.33 / 120.58 / 1895.5 | 0 | 0 / 0 / 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 7.52 | 0.69 |
| assigned | m2000_1500 | 2.75 / 43.17 / 426.58 | 0 | 0 / 0 / 10 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 9.38 | 0.705 |
| free | base | 2.08 / 242.17 / 20687.33 | 0 | 0 / 28 / 26421 | 3 | 138 | 1 | 2 | 137 | 87 | 121 | 36.34 | 0.784 |
| free | m1500_1100 | 1.08 / 77.58 / 20534.33 | 0 | 0 / 0 / 705 | 6 | 5 | 0 | 6 | 5 | 1 | 4 | 33.66 | 0.819 |
| free | m1500_1200 | 1.83 / 56.5 / 16274.42 | 0 | 0 / 1 / 1471 | 6 | 14 | 0 | 6 | 14 | 4 | 6 | 33.88 | 0.863 |
| free | m1800_1200 | 1.83 / 56.5 / 16144.17 | 0 | 0 / 0 / 251 | 6 | 3 | 0 | 6 | 3 | 0 | 2 | 33.73 | 0.867 |
| free | m2000_1200 | 1.83 / 56.5 / 16023.0 | 0 | 0 / 0 / 69 | 5 | 1 | 0 | 5 | 1 | 0 | 0 | 33.61 | 0.866 |
| free | m2000_1500 | 0.92 / 23.33 / 6781.17 | 0 | 0 / 0 / 513 | 0 | 6 | 0 | 0 | 6 | 1 | 3 | 34.98 | 0.836 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 192990614 | 15313672 | 177676942 | 178089709 | 1353777 | 32 | 31 | 1 | 9 | 2 | 197 | 30.69 @ 101/21 |
| assigned | m1500_1100 | 257324497 | 76664086 | 180660410 | 178066477 | 141083 | 2 | 2 | 0 | 7.0 | 0 | 1 | 37.18 @ 41/26 |
| assigned | m1500_1200 | 233994368 | 54596254 | 179398115 | 177670539 | 660532 | 10 | 10 | 0 | 7.0 | 0 | 20 | 37.88 @ 73/9 |
| assigned | m1800_1200 | 280442946 | 99878514 | 180564432 | 177692156 | 1669 | 0 | 0 | 0 | – | 0 | 0 | 39.01 @ 41/26 |
| assigned | m2000_1200 | 311637311 | 131037969 | 180599342 | 177693247 | 0 | 0 | 0 | 0 | – | 0 | 0 | 39.01 @ 41/26 |
| assigned | m2000_1500 | 251616277 | 71604056 | 180012220 | 177544184 | 185890 | 2 | 2 | 0 | 8.5 | 0 | 2 | 36.03 @ 41/10 |
| free | base | 178318791 | 3673238 | 174645553 | 182509516 | 6002486 | 139 | 87 | 52 | 30 | 71 | 342 | 61.22 @ 1/19 |
| free | m1500_1100 | 244697570 | 60134446 | 184563124 | 182157225 | 160857 | 5 | 2 | 3 | 62.0 | 1 | 64 | 65.09 @ 102/24 |
| free | m1500_1200 | 225756069 | 41534274 | 184221795 | 182304824 | 388312 | 14 | 13 | 1 | 19 | 5 | 98 | 68.57 @ 102/26 |
| free | m1800_1200 | 271091156 | 86258620 | 184832536 | 182195433 | 89521 | 4 | 4 | 0 | 15.0 | 2 | 18 | 61.07 @ 103/21 |
| free | m2000_1200 | 301108671 | 116162604 | 184946067 | 182143812 | 27177 | 1 | 1 | 0 | 13 | 0 | 13 | 60.76 @ 102/27 |
| free | m2000_1500 | 248775889 | 64242861 | 184533028 | 182236841 | 200137 | 8 | 7 | 1 | 43 | 3 | 24 | 63.19 @ 103/21 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 259689 | 192991 | 65046 | 347578 | 43890 | 13 | 13 | 201819 | 0 | 23214 | 49590 | 5.16 | 256040 | 36402 | 3588 | 835411 |
| assigned | m1500_1100 | 244943 | 171550 | 71690 | 348592 | 44434 | 13 | 13 | 201853 | 0 | 22332 | 43870 | 5.2 | 228231 | 33101 | 3582 | 742782 |
| assigned | m1500_1200 | 234164 | 155996 | 76383 | 348689 | 44357 | 13 | 13 | 203155 | 0 | 20340 | 38266 | 5.2 | 199153 | 29303 | 3588 | 663988 |
| assigned | m1800_1200 | 234078 | 155802 | 76552 | 348963 | 44684 | 13 | 13 | 203036 | 0 | 20954 | 38802 | 5.21 | 202096 | 29878 | 3588 | 666727 |
| assigned | m2000_1200 | 234034 | 155819 | 76508 | 348941 | 44725 | 13 | 13 | 203000 | 0 | 20980 | 38986 | 5.2 | 202917 | 29983 | 3585 | 668007 |
| assigned | m2000_1500 | 214109 | 125808 | 86489 | 349604 | 45522 | 13 | 13 | 200705 | 0 | 19411 | 31933 | 5.33 | 170108 | 25672 | 3593 | 541816 |
| free | base | 244013 | 178319 | 65442 | 289797 | 0 | 24 | 15 | 94 | 0 | 6439 | 10211 | 5.81 | 59313 | 8325 | 3545 | 371769 |
| free | m1500_1100 | 224165 | 163132 | 60830 | 294901 | 0 | 68 | 28 | 187 | 0 | 6235 | 9327 | 5.95 | 55496 | 7781 | 3412 | 369776 |
| free | m1500_1200 | 215938 | 150504 | 65084 | 295268 | 0 | 6 | 4 | 26 | 0 | 5978 | 8794 | 6.04 | 53104 | 7386 | 3572 | 322351 |
| free | m1800_1200 | 215581 | 150606 | 64737 | 295363 | 0 | 6 | 4 | 26 | 0 | 5734 | 8488 | 6.02 | 51104 | 7111 | 3575 | 320780 |
| free | m2000_1200 | 215203 | 150554 | 64365 | 295389 | 0 | 6 | 4 | 26 | 0 | 5773 | 8481 | 6.03 | 51140 | 7127 | 3573 | 321373 |
| free | m2000_1500 | 198074 | 124388 | 73440 | 295686 | 0 | 5 | 4 | 26 | 0 | 6162 | 8418 | 6.11 | 51466 | 7290 | 3515 | 277098 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | base | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | m1500_1100 | 51952.42 | 1168.17 | 166.17 | 235.25 | 32.25 | 0.0 | 0.0 |
| assigned | m1500_1200 | 55305.17 | 1121.67 | 210.58 | 262.17 | 33.83 | 0.0 | 0.0 |
| assigned | m1800_1200 | 57369.33 | 1051.5 | 190.75 | 251.67 | 25.17 | 0.0 | 0.0 |
| assigned | m2000_1200 | 57222.33 | 1039.08 | 172.58 | 246.75 | 25.67 | 0.0 | 0.0 |
| assigned | m2000_1500 | 64307.33 | 767.67 | 94.25 | 224.83 | 30.75 | 0.0 | 0.0 |
| free | base | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | m1500_1100 | 79850.42 | 19.08 | 21.58 | 64.42 | 3.75 | 0.0 | 0.0 |
| free | m1500_1200 | 88245.58 | 22.67 | 20.5 | 72.75 | 5.75 | 0.0 | 0.0 |
| free | m1800_1200 | 88308.75 | 22.75 | 21.5 | 75.75 | 5.08 | 0.0 | 0.0 |
| free | m2000_1200 | 88353.25 | 19.83 | 19.17 | 74.17 | 4.67 | 0.0 | 0.0 |
| free | m2000_1500 | 104480.25 | 12.42 | 40.92 | 73.42 | 0.33 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | poor | 92 | 3045 | 2460.58 | 537 | 423994 | 153492 | 7 | 10323 | 339382 | 11479 |
| assigned | base | others | 88 | 0 | 558.0 | 474 | 929783 | 194086 | 6 | 191496 | 496029 | 11735 |
| assigned | m1500_1100 | poor | 92 | 3932 | 1581.33 | 0 | 3465 | 156621 | 7 | 10013 | 295878 | 11202 |
| assigned | m1500_1100 | others | 88 | 68 | 232.67 | 6 | 137618 | 191970 | 6 | 191840 | 446904 | 11130 |
| assigned | m1500_1200 | poor | 92 | 4960 | 1379.83 | 17 | 140160 | 157699 | 7 | 10208 | 266114 | 10032 |
| assigned | m1500_1200 | others | 88 | 161 | 654.92 | 83 | 520371 | 190990 | 6 | 192947 | 397874 | 10308 |
| assigned | m1800_1200 | poor | 92 | 4759 | 1359.75 | 0 | 0 | 157681 | 7 | 10230 | 261059 | 10190 |
| assigned | m1800_1200 | others | 88 | 140 | 562.33 | 0 | 1669 | 191282 | 6 | 192806 | 405668 | 10764 |
| assigned | m2000_1200 | poor | 92 | 4807 | 1338.92 | 0 | 0 | 157591 | 7 | 10230 | 261680 | 10176 |
| assigned | m2000_1200 | others | 88 | 135 | 556.58 | 0 | 0 | 191350 | 6 | 192770 | 406327 | 10804 |
| assigned | m2000_1500 | poor | 92 | 5760 | 272.33 | 0 | 9625 | 157581 | 7 | 9662 | 209824 | 9086 |
| assigned | m2000_1500 | others | 88 | 403 | 154.25 | 10 | 176265 | 192023 | 6 | 191043 | 331992 | 10325 |
| free | base | poor | 177 | 23876 | 20680.25 | 25529 | 5678880 | 287447 | 15 | 94 | 350525 | 6352 |
| free | base | others | 3 | 0 | 7.08 | 892 | 323606 | 2350 | 0 | 0 | 21244 | 87 |
| free | m1500_1100 | poor | 177 | 21707 | 20479.17 | 705 | 160857 | 290282 | 28 | 187 | 363235 | 6202 |
| free | m1500_1100 | others | 3 | 405 | 55.17 | 0 | 0 | 4619 | 0 | 0 | 6541 | 33 |
| free | m1500_1200 | poor | 177 | 22025 | 16260.33 | 1471 | 388312 | 291247 | 4 | 26 | 309402 | 5948 |
| free | m1500_1200 | others | 3 | 237 | 14.08 | 0 | 0 | 4021 | 0 | 0 | 12949 | 30 |
| free | m1800_1200 | poor | 177 | 21872 | 15994.42 | 251 | 89521 | 291312 | 4 | 26 | 308644 | 5704 |
| free | m1800_1200 | others | 3 | 288 | 149.75 | 0 | 0 | 4051 | 0 | 0 | 12136 | 30 |
| free | m2000_1200 | poor | 177 | 21826 | 15976.17 | 69 | 27177 | 291358 | 4 | 26 | 308873 | 5743 |
| free | m2000_1200 | others | 3 | 257 | 46.83 | 0 | 0 | 4031 | 0 | 0 | 12500 | 30 |
| free | m2000_1500 | poor | 177 | 22723 | 6755.83 | 513 | 200137 | 292813 | 4 | 26 | 267047 | 6121 |
| free | m2000_1500 | others | 3 | 258 | 25.33 | 0 | 0 | 2873 | 0 | 0 | 10051 | 41 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | m1500_1100 | 76 | 100 | 0 | 0 | 0 | 0 | 9 | 1023 | 101524 |
| assigned | m1500_1200 | 68 | 100 | 1 | 0 | 1 | 0 | 8 | 838 | 177665 |
| assigned | m1800_1200 | 69 | 105 | 0 | 0 | 0 | 0 | 9 | 528 | 175034 |
| assigned | m2000_1200 | 69 | 104 | 0 | 0 | 0 | 0 | 9 | 538 | 173612 |
| assigned | m2000_1500 | 34 | 137 | 0 | 0 | 0 | 0 | 9 | 2121 | 294533 |
| free | m1500_1100 | 94 | 86 | 5 | 2 | 0 | 0 | 133 | 94 | 72141 |
| free | m1500_1200 | 61 | 119 | 6 | 3 | 1 | 0 | 124 | 87 | 99460 |
| free | m1800_1200 | 72 | 108 | 5 | 2 | 0 | 0 | 135 | 87 | 98942 |
| free | m2000_1200 | 72 | 107 | 4 | 2 | 1 | 0 | 137 | 87 | 98796 |
| free | m2000_1500 | 15 | 164 | 0 | 3 | 0 | 0 | 132 | 94 | 118126 |

## Measured purchases

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 9.58 / 197.17 / 3018.58 | 0 | 0 / 12 / 1011 | 0 | 9 | 0 | 0 | 9 | 14 | 2 | 4.63 | 0.679 |
| assigned | p1000_100 | 9.58 / 178.67 / 3534.83 | 1 | 0 / 0 / 250 | 0 | 3 | 0 | 0 | 3 | 1 | 0 | 5.41 | 0.682 |
| assigned | p1500_110 | 8.67 / 137.92 / 1849.83 | 0 | 0 / 0 / 74 | 0 | 1 | 0 | 0 | 1 | 1 | 1 | 6.68 | 0.695 |
| assigned | p1800_120 | 6.17 / 77.33 / 1672.17 | 0 | 0 / 0 / 96 | 0 | 0 | 0 | 0 | 0 | 1 | 1 | 8.38 | 0.691 |
| assigned | p1800_150 | 0.92 / 32.83 / 557.5 | 1 | 0 / 13 / 492 | 0 | 0 | 0 | 0 | 0 | 6 | 0 | 8.43 | 0.7 |
| assigned | p2000_150 | 0.92 / 29.92 / 614.25 | 0 | 0 / 11 / 444 | 0 | 0 | 0 | 0 | 0 | 5 | 2 | 9.21 | 0.701 |
| free | base | 2.08 / 242.17 / 20687.33 | 0 | 0 / 28 / 26421 | 3 | 138 | 1 | 2 | 137 | 87 | 121 | 36.34 | 0.784 |
| free | p1000_100 | 2.08 / 181.58 / 31912.08 | 0 | 0 / 0 / 4424 | 22 | 48 | 6 | 16 | 42 | 30 | 45 | 36.02 | 0.791 |
| free | p1500_110 | 1.08 / 77.58 / 23666.33 | 0 | 0 / 0 / 821 | 7 | 10 | 0 | 7 | 10 | 4 | 5 | 34.32 | 0.814 |
| free | p1800_120 | 1.83 / 56.5 / 15959.92 | 0 | 0 / 0 / 392 | 4 | 4 | 0 | 4 | 4 | 0 | 1 | 33.56 | 0.868 |
| free | p1800_150 | 0.92 / 13.17 / 5007.17 | 0 | 0 / 28 / 5584 | 0 | 59 | 0 | 0 | 59 | 11 | 22 | 35.2 | 0.851 |
| free | p2000_150 | 0.92 / 14.25 / 5594.92 | 0 | 0 / 23 / 2303 | 0 | 38 | 0 | 0 | 38 | 6 | 10 | 32.82 | 0.833 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Products | Product-kcal | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 0 | 0 | 192990614 | 15313672 | 177676942 | 178089709 | 1353777 | 32 | 31 | 1 | 9 | 2 | 197 | 30.69 @ 101/21 |
| assigned | p1000_100 | 154475 | 218363974 | 253449822 | 72673806 | 180776017 | 178257515 | 209607 | 5 | 5 | 0 | 9 | 0 | 39 | 33.04 @ 41/26 |
| assigned | p1500_110 | 140121 | 198252896 | 245733805 | 65488741 | 180245064 | 178021389 | 396911 | 8 | 8 | 0 | 7.0 | 1 | 8 | 33.41 @ 73/24 |
| assigned | p1800_120 | 123113 | 174272562 | 232858444 | 53932347 | 178926097 | 177590801 | 994553 | 16 | 16 | 0 | 7.0 | 1 | 5 | 36.59 @ 103/24 |
| assigned | p1800_150 | 100383 | 142524138 | 194916038 | 19334056 | 175581982 | 177228803 | 2898101 | 39 | 38 | 1 | 7.0 | 0 | 6 | 36.92 @ 73/9 |
| assigned | p2000_150 | 99290 | 140865814 | 199966198 | 24029398 | 175936800 | 177247847 | 2744991 | 36 | 36 | 0 | 7.0 | 2 | 3 | 46.43 @ 103/25 |
| free | base | 0 | 0 | 178318791 | 3673238 | 174645553 | 182509516 | 6002486 | 139 | 87 | 52 | 30 | 71 | 342 | 61.22 @ 1/19 |
| free | p1000_100 | 88115 | 123669368 | 211400989 | 30188733 | 181212255 | 182304865 | 1511341 | 48 | 23 | 25 | 22 | 20 | 277 | 60.82 @ 73/14 |
| free | p1500_110 | 83536 | 117207342 | 235455169 | 51032320 | 184422850 | 182254376 | 195657 | 10 | 4 | 6 | 33.5 | 2 | 38 | 65.09 @ 102/24 |
| free | p1800_120 | 71745 | 100711192 | 242564582 | 57753386 | 184811196 | 182301800 | 128175 | 7 | 6 | 1 | 18.0 | 1 | 41 | 54.07 @ 102/29 |
| free | p1800_150 | 59494 | 83716826 | 202245791 | 20428219 | 181817572 | 182472191 | 1806658 | 67 | 66 | 1 | 20.0 | 21 | 213 | 49.02 @ 102/14 |
| free | p2000_150 | 60119 | 84617076 | 213983637 | 30812606 | 183171031 | 182277848 | 868714 | 47 | 45 | 2 | 16 | 8 | 61 | 68.08 @ 103/25 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 259689 | 192991 | 65046 | 347578 | 43890 | 13 | 13 | 201819 | 0 | 23214 | 49590 | 5.16 | 256040 | 36402 | 3588 | 835411 |
| assigned | p1000_100 | 258511 | 189561 | 67279 | 348862 | 43315 | 13 | 13 | 201308 | 0 | 23717 | 48473 | 5.2 | 252160 | 36095 | 3589 | 818649 |
| assigned | p1500_110 | 245442 | 171775 | 71969 | 349123 | 44546 | 13 | 13 | 201822 | 0 | 22298 | 43282 | 5.21 | 225647 | 32790 | 3593 | 741355 |
| assigned | p1800_120 | 234005 | 155661 | 76631 | 348643 | 45196 | 13 | 13 | 202508 | 0 | 20071 | 38219 | 5.19 | 198190 | 29145 | 3594 | 658535 |
| assigned | p1800_150 | 216438 | 129490 | 85191 | 348377 | 44409 | 13 | 13 | 201177 | 0 | 19599 | 33387 | 5.28 | 176351 | 26493 | 3585 | 564355 |
| assigned | p2000_150 | 215378 | 128840 | 84798 | 348882 | 45105 | 13 | 13 | 201199 | 0 | 18587 | 31953 | 5.26 | 168193 | 25270 | 3589 | 552711 |
| free | base | 244013 | 178319 | 65442 | 289797 | 0 | 24 | 15 | 94 | 0 | 6439 | 10211 | 5.81 | 59313 | 8325 | 3545 | 371769 |
| free | p1000_100 | 234307 | 175847 | 58316 | 294382 | 0 | 17 | 9 | 56 | 0 | 6684 | 10364 | 5.84 | 60549 | 8524 | 3540 | 381806 |
| free | p1500_110 | 223316 | 162368 | 60768 | 295139 | 0 | 23 | 14 | 89 | 0 | 6281 | 9421 | 5.94 | 56006 | 7851 | 3527 | 362238 |
| free | p1800_120 | 215670 | 150552 | 64862 | 295282 | 0 | 9 | 5 | 32 | 0 | 5596 | 8258 | 6.02 | 49733 | 6927 | 3567 | 317250 |
| free | p1800_150 | 199839 | 125343 | 74201 | 294867 | 0 | 6 | 5 | 32 | 0 | 5983 | 8325 | 6.11 | 50825 | 7154 | 3561 | 277144 |
| free | p2000_150 | 199332 | 124802 | 74223 | 295217 | 0 | 8 | 5 | 32 | 0 | 6208 | 8422 | 6.14 | 51726 | 7315 | 3561 | 281397 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | base | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | p1000_100 | 49764.33 | 1171.5 | 126.5 | 272.33 | 34.25 | 0.0 | 0.0 |
| assigned | p1500_110 | 52380.83 | 1184.42 | 219.25 | 259.33 | 36.25 | 0.0 | 0.0 |
| assigned | p1800_120 | 55625.83 | 1176.67 | 179.25 | 260.08 | 27.25 | 0.0 | 0.0 |
| assigned | p1800_150 | 60965.5 | 922.58 | 146.08 | 331.17 | 46.75 | 0.0 | 0.0 |
| assigned | p2000_150 | 61446.33 | 871.67 | 163.75 | 311.67 | 37.83 | 0.0 | 0.0 |
| free | base | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | p1000_100 | 71013.92 | 23.0 | 31.58 | 79.0 | 2.08 | 0.0 | 0.0 |
| free | p1500_110 | 81893.75 | 23.67 | 25.0 | 68.25 | 5.42 | 0.0 | 0.0 |
| free | p1800_120 | 87750.33 | 18.92 | 31.58 | 67.83 | 5.08 | 0.0 | 0.0 |
| free | p1800_150 | 91262.75 | 16.0 | 34.5 | 75.92 | 2.0 | 0.0 | 0.0 |
| free | p2000_150 | 96122.5 | 12.92 | 22.17 | 82.5 | 5.25 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | poor | 92 | 3045 | 2460.58 | 537 | 423994 | 153492 | 7 | 10323 | 339382 | 11479 |
| assigned | base | others | 88 | 0 | 558.0 | 474 | 929783 | 194086 | 6 | 191496 | 496029 | 11735 |
| assigned | p1000_100 | poor | 92 | 3523 | 3058.25 | 174 | 109770 | 154210 | 7 | 10099 | 324065 | 11656 |
| assigned | p1000_100 | others | 88 | 30 | 476.58 | 76 | 99837 | 194651 | 6 | 191209 | 494584 | 12061 |
| assigned | p1500_110 | poor | 92 | 4315 | 1414.0 | 8 | 88247 | 156209 | 7 | 10184 | 294713 | 11309 |
| assigned | p1500_110 | others | 88 | 72 | 435.83 | 66 | 308664 | 192914 | 6 | 191638 | 446642 | 10989 |
| assigned | p1800_120 | poor | 92 | 5271 | 1448.58 | 22 | 190336 | 157279 | 7 | 10331 | 260155 | 9597 |
| assigned | p1800_120 | others | 88 | 237 | 223.58 | 74 | 804217 | 191364 | 6 | 192177 | 398380 | 10474 |
| assigned | p1800_150 | poor | 92 | 5099 | 362.67 | 102 | 603187 | 155558 | 7 | 9704 | 220300 | 9634 |
| assigned | p1800_150 | others | 88 | 439 | 194.83 | 390 | 2294914 | 192818 | 6 | 191473 | 344055 | 9965 |
| assigned | p2000_150 | poor | 92 | 5655 | 549.58 | 81 | 558225 | 157055 | 7 | 9794 | 217768 | 8871 |
| assigned | p2000_150 | others | 88 | 393 | 64.67 | 363 | 2186766 | 191827 | 6 | 191405 | 334943 | 9716 |
| free | base | poor | 177 | 23876 | 20680.25 | 25529 | 5678880 | 287447 | 15 | 94 | 350525 | 6352 |
| free | base | others | 3 | 0 | 7.08 | 892 | 323606 | 2350 | 0 | 0 | 21244 | 87 |
| free | p1000_100 | poor | 177 | 23617 | 31877.58 | 4424 | 1511341 | 291825 | 9 | 56 | 359296 | 6610 |
| free | p1000_100 | others | 3 | 51 | 34.5 | 0 | 0 | 2557 | 0 | 0 | 22510 | 74 |
| free | p1500_110 | poor | 177 | 22127 | 23520.83 | 821 | 195657 | 290637 | 14 | 89 | 356061 | 6249 |
| free | p1500_110 | others | 3 | 424 | 145.5 | 0 | 0 | 4502 | 0 | 0 | 6177 | 32 |
| free | p1800_120 | poor | 177 | 21799 | 15907.25 | 392 | 128175 | 291253 | 5 | 32 | 304863 | 5566 |
| free | p1800_120 | others | 3 | 253 | 52.67 | 0 | 0 | 4028 | 0 | 0 | 12387 | 30 |
| free | p1800_150 | poor | 177 | 22876 | 4987.25 | 5475 | 1778383 | 291912 | 5 | 32 | 266546 | 5939 |
| free | p1800_150 | others | 3 | 253 | 19.92 | 109 | 28275 | 2955 | 0 | 0 | 10598 | 44 |
| free | p2000_150 | poor | 177 | 21349 | 5589.0 | 2263 | 859806 | 292275 | 5 | 32 | 271540 | 6161 |
| free | p2000_150 | others | 3 | 215 | 5.92 | 40 | 8908 | 2942 | 0 | 0 | 9857 | 47 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | p1000_100 | 104 | 69 | 0 | 0 | 0 | 0 | 6 | 973 | 39166 |
| assigned | p1500_110 | 84 | 92 | 0 | 0 | 0 | 0 | 8 | 917 | 105116 |
| assigned | p1800_120 | 70 | 98 | 0 | 0 | 0 | 0 | 9 | 851 | 181231 |
| assigned | p1800_150 | 34 | 134 | 0 | 0 | 0 | 0 | 9 | 1546 | 273113 |
| assigned | p2000_150 | 28 | 138 | 0 | 0 | 0 | 0 | 9 | 1626 | 284098 |
| free | p1000_100 | 145 | 35 | 19 | 0 | 0 | 0 | 90 | 50 | 24106 |
| free | p1500_110 | 105 | 75 | 6 | 2 | 1 | 0 | 128 | 94 | 77253 |
| free | p1800_120 | 70 | 109 | 3 | 2 | 0 | 0 | 134 | 87 | 100189 |
| free | p1800_150 | 10 | 169 | 0 | 3 | 0 | 1 | 80 | 94 | 117779 |
| free | p2000_150 | 10 | 169 | 0 | 3 | 0 | 1 | 101 | 94 | 115918 |

## Adoption and single sales

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 9.58 / 197.17 / 3018.58 | 0 | 0 / 12 / 1011 | 0 | 9 | 0 | 0 | 9 | 14 | 2 | 4.63 | 0.679 |
| assigned | oldone | 5.5 / 215.33 / 3950.0 | 1 | 0 / 9 / 1026 | 0 | 8 | 0 | 0 | 8 | 15 | 2 | 5.53 | 0.686 |
| assigned | current | 6.17 / 77.33 / 1672.17 | 0 | 0 / 0 / 96 | 0 | 0 | 0 | 0 | 0 | 1 | 1 | 8.38 | 0.691 |
| assigned | one | 4.33 / 106.75 / 2839.25 | 0 | 0 / 0 / 119 | 1 | 0 | 0 | 1 | 0 | 2 | 0 | 8.37 | 0.709 |
| free | base | 2.08 / 242.17 / 20687.33 | 0 | 0 / 28 / 26421 | 3 | 138 | 1 | 2 | 137 | 87 | 121 | 36.34 | 0.784 |
| free | oldone | 2.58 / 160.92 / 26811.83 | 0 | 0 / 19 / 29274 | 11 | 149 | 7 | 4 | 142 | 94 | 135 | 40.96 | 0.769 |
| free | current | 0.92 / 14.25 / 5594.92 | 0 | 0 / 23 / 2303 | 0 | 38 | 0 | 0 | 38 | 6 | 10 | 32.82 | 0.833 |
| free | one | 0.83 / 30.67 / 7692.67 | 0 | 0 / 5 / 2203 | 0 | 27 | 0 | 0 | 27 | 4 | 8 | 37.72 | 0.832 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Products | Product-kcal | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 0 | 0 | 192990614 | 15313672 | 177676942 | 178089709 | 1353777 | 32 | 31 | 1 | 9 | 2 | 197 | 30.69 @ 101/21 |
| assigned | oldone | 0 | 0 | 193137444 | 15582912 | 177554532 | 178090505 | 1384691 | 34 | 34 | 0 | 8.0 | 2 | 130 | 44.39 @ 101/17 |
| assigned | current | 123113 | 174272562 | 232858444 | 53932347 | 178926097 | 177590801 | 994553 | 16 | 16 | 0 | 7.0 | 1 | 5 | 36.59 @ 103/24 |
| assigned | one | 121240 | 171411914 | 235635285 | 56053451 | 179581834 | 178201755 | 975274 | 15 | 15 | 0 | 7 | 0 | 5 | 52.31 @ 73/9 |
| free | base | 0 | 0 | 178318791 | 3673238 | 174645553 | 182509516 | 6002486 | 139 | 87 | 52 | 30 | 71 | 342 | 61.22 @ 1/19 |
| free | oldone | 0 | 0 | 175587378 | 2712672 | 172874706 | 181559419 | 6431498 | 152 | 87 | 65 | 35 | 72 | 331 | 51.89 @ 101/29 |
| free | current | 60119 | 84617076 | 213983637 | 30812606 | 183171031 | 182277848 | 868714 | 47 | 45 | 2 | 16 | 8 | 61 | 68.08 @ 103/25 |
| free | one | 54834 | 77084322 | 216453508 | 32892761 | 183560747 | 182409809 | 840732 | 37 | 35 | 2 | 15 | 7 | 58 | 55.51 @ 101/18 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 259689 | 192991 | 65046 | 347578 | 43890 | 13 | 13 | 201819 | 0 | 23214 | 49590 | 5.16 | 256040 | 36402 | 3588 | 835411 |
| assigned | oldone | 260506 | 193137 | 65728 | 348701 | 43979 | 13 | 13 | 201616 | 0 | 22086 | 49785 | 5.23 | 260270 | 37355 | 3596 | 829001 |
| assigned | current | 234005 | 155661 | 76631 | 348643 | 45196 | 13 | 13 | 202508 | 0 | 20071 | 38219 | 5.19 | 198190 | 29145 | 3594 | 658535 |
| assigned | one | 233801 | 156920 | 75213 | 349674 | 44848 | 13 | 13 | 201688 | 0 | 19627 | 39692 | 5.24 | 208170 | 30870 | 3587 | 658065 |
| free | base | 244013 | 178319 | 65442 | 289797 | 0 | 24 | 15 | 94 | 0 | 6439 | 10211 | 5.81 | 59313 | 8325 | 3545 | 371769 |
| free | oldone | 241344 | 175587 | 65580 | 289410 | 0 | 67 | 45 | 273 | 0 | 5569 | 9886 | 5.91 | 58396 | 8402 | 3410 | 336193 |
| free | current | 199332 | 124802 | 74223 | 295217 | 0 | 8 | 5 | 32 | 0 | 6208 | 8422 | 6.14 | 51726 | 7315 | 3561 | 281397 |
| free | one | 199478 | 124519 | 74652 | 295614 | 0 | 4 | 4 | 26 | 0 | 5661 | 9050 | 6.13 | 55514 | 7892 | 3558 | 264553 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | base | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | oldone | 49470.58 | 1192.0 | 112.42 | 279.0 | 36.25 | 0.0 | 0.0 |
| assigned | current | 55625.83 | 1176.67 | 179.25 | 260.08 | 27.25 | 0.0 | 0.0 |
| assigned | one | 60046.25 | 1119.83 | 188.0 | 247.25 | 32.75 | 0.0 | 0.0 |
| free | base | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | oldone | 45142.5 | 21.0 | 44.83 | 84.33 | 3.58 | 0.0 | 0.0 |
| free | current | 96122.5 | 12.92 | 22.17 | 82.5 | 5.25 | 0.0 | 0.0 |
| free | one | 94400.75 | 10.08 | 28.17 | 70.08 | 2.92 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | poor | 92 | 3045 | 2460.58 | 537 | 423994 | 153492 | 7 | 10323 | 339382 | 11479 |
| assigned | base | others | 88 | 0 | 558.0 | 474 | 929783 | 194086 | 6 | 191496 | 496029 | 11735 |
| assigned | oldone | poor | 92 | 3572 | 3283.83 | 511 | 436036 | 153765 | 7 | 10408 | 333462 | 11054 |
| assigned | oldone | others | 88 | 63 | 666.17 | 515 | 948655 | 194936 | 6 | 191208 | 495539 | 11032 |
| assigned | current | poor | 92 | 5271 | 1448.58 | 22 | 190336 | 157279 | 7 | 10331 | 260155 | 9597 |
| assigned | current | others | 88 | 237 | 223.58 | 74 | 804217 | 191364 | 6 | 192177 | 398380 | 10474 |
| assigned | one | poor | 92 | 5193 | 1730.42 | 24 | 185729 | 155476 | 7 | 9994 | 255308 | 9585 |
| assigned | one | others | 88 | 307 | 1108.83 | 95 | 789545 | 194198 | 6 | 191694 | 402757 | 10042 |
| free | base | poor | 177 | 23876 | 20680.25 | 25529 | 5678880 | 287447 | 15 | 94 | 350525 | 6352 |
| free | base | others | 3 | 0 | 7.08 | 892 | 323606 | 2350 | 0 | 0 | 21244 | 87 |
| free | oldone | poor | 177 | 26819 | 26782.08 | 28644 | 6220380 | 286685 | 45 | 273 | 314296 | 5521 |
| free | oldone | others | 3 | 90 | 29.75 | 630 | 211118 | 2725 | 0 | 0 | 21897 | 48 |
| free | current | poor | 177 | 21349 | 5589.0 | 2263 | 859806 | 292275 | 5 | 32 | 271540 | 6161 |
| free | current | others | 3 | 215 | 5.92 | 40 | 8908 | 2942 | 0 | 0 | 9857 | 47 |
| free | one | poor | 177 | 24532 | 7681.0 | 2171 | 832517 | 292247 | 4 | 26 | 253012 | 5621 |
| free | one | others | 3 | 253 | 11.67 | 32 | 8215 | 3368 | 0 | 0 | 11541 | 40 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | oldone | 103 | 69 | 0 | 0 | 0 | 1 | 2 | 903 | 36815 |
| assigned | current | 70 | 98 | 0 | 0 | 0 | 0 | 9 | 851 | 181231 |
| assigned | one | 73 | 97 | 1 | 0 | 1 | 0 | 9 | 1286 | 182398 |
| free | oldone | 125 | 54 | 9 | 1 | 2 | 15 | 4 | 70 | 44902 |
| free | current | 10 | 169 | 0 | 3 | 0 | 1 | 101 | 94 | 115918 |
| free | one | 16 | 163 | 0 | 3 | 0 | 0 | 111 | 94 | 131258 |

### World outcomes

Opening and Last are hunger in the first and final 30 days. First is the first differing daily world flow row.

| Layout | Arm | Seed | kcal | Hunger-h | Opening | Last | Days | H | D | Poor-% | Gini | Work-h | Gross | Spoiled | Sold | Unit | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 1 | 1000 | 5.33 / 9.25 / 334.33 | 9.25 | 17.58 | 0 / 0 / 359 | 0 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 9641 | 5.21 | – | hunger |
| assigned | base | 41 | 1000 | 1.0 / 51.17 / 590.58 | 51.17 | 37.25 | 0 / 2 / 139 | 0 | 2 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 7555 | 5.08 | – | poverty |
| assigned | base | 73 | 1000 | 0.33 / 84.17 / 620.08 | 84.17 | 49.75 | 0 / 1 / 97 | 0 | 2 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 8465 | 5.21 | – | poverty |
| assigned | base | 101 | 1000 | 2.58 / 23.5 / 746.75 | 23.5 | 146.92 | 0 / 3 / 103 | 0 | 2 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 8228 | 5.11 | – | hunger |
| assigned | base | 102 | 1000 | 0.0 / 5.75 / 322.17 | 5.75 | 39.5 | 0 / 5 / 186 | 0 | 1 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 8355 | 5.35 | – | hunger |
| assigned | base | 103 | 1000 | 0.33 / 23.33 / 404.67 | 23.33 | 41.58 | 0 / 1 / 127 | 0 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 7346 | 4.97 | – | hunger |
| assigned | oldone | 1 | 1000 | 0.67 / 27.0 / 436.42 | 27.0 | 23.42 | 0 / 0 / 236 | 0 | 2 | 4.5 | 0.67 | 57892 | 44336 | 11475 | 9346 | 5.3 | 2 | pass |
| assigned | oldone | 41 | 1000 | 1.67 / 64.83 / 865.83 | 64.83 | 56.0 | 0 / 2 / 281 | 0 | 1 | 7.52 | 0.715 | 58126 | 42711 | 10725 | 7607 | 5.21 | 2 | poverty |
| assigned | oldone | 73 | 1000 | 0.33 / 68.17 / 577.5 | 68.17 | 24.92 | 0 / 0 / 107 | 0 | 1 | 6.79 | 0.72 | 58129 | 42676 | 10086 | 8204 | 5.25 | 6 | poverty |
| assigned | oldone | 101 | 1000 | 2.58 / 35.25 / 1175.75 | 35.25 | 118.5 | 0 / 0 / 104 | 0 | 2 | 6.6 | 0.685 | 58673 | 44933 | 11929 | 8533 | 5.24 | 3 | poverty hunger |
| assigned | oldone | 102 | 1000 | 0.0 / 13.42 / 613.25 | 13.42 | 43.92 | 0 / 5 / 140 | 0 | 1 | 3.42 | 0.665 | 57571 | 42789 | 10651 | 8423 | 5.27 | 3 | hunger |
| assigned | oldone | 103 | 1000 | 0.25 / 6.67 / 281.25 | 6.67 | 19.5 | 0 / 2 / 158 | 0 | 1 | 4.37 | 0.659 | 58310 | 43060 | 10862 | 7672 | 5.07 | 3 | hunger |
| assigned | current | 1 | 1800 | 1.5 / 16.67 / 207.0 | 16.67 | 8.75 | 0 / 0 / 27 | 0 | 0 | 8.9 | 0.686 | 58071 | 39814 | 13337 | 6980 | 5.18 | 1 | poverty |
| assigned | current | 41 | 1800 | 1.42 / 20.08 / 270.67 | 20.08 | 42.92 | 0 / 0 / 8 | 0 | 0 | 9.48 | 0.728 | 58284 | 37986 | 12011 | 6012 | 5.21 | 1 | poverty hunger |
| assigned | current | 73 | 1800 | 0.92 / 13.58 / 362.5 | 13.58 | 10.58 | 0 / 0 / 2 | 0 | 0 | 10.72 | 0.704 | 57910 | 39001 | 12825 | 6142 | 5.19 | 1 | poverty |
| assigned | current | 101 | 1800 | 0.83 / 6.58 / 280.33 | 6.58 | 19.92 | 0 / 0 / 6 | 0 | 0 | 7.21 | 0.686 | 58554 | 40275 | 13193 | 7171 | 5.13 | 1 | poverty hunger |
| assigned | current | 102 | 1800 | 0.08 / 3.42 / 147.0 | 3.42 | 18.08 | 0 / 0 / 25 | 0 | 0 | 4.39 | 0.651 | 57334 | 38700 | 12762 | 7151 | 5.23 | 1 | hunger |
| assigned | current | 103 | 1800 | 1.42 / 17.0 / 404.67 | 17.0 | 26.25 | 0 / 0 / 28 | 0 | 0 | 9.59 | 0.693 | 58490 | 38228 | 12503 | 4763 | 5.17 | 1 | poverty hunger |
| assigned | one | 1 | 1800 | 1.33 / 12.33 / 218.17 | 12.33 | 19.5 | 0 / 0 / 8 | 0 | 0 | 7.11 | 0.701 | 58125 | 39359 | 12790 | 7874 | 5.26 | 1 | poverty hunger |
| assigned | one | 41 | 1800 | 0.08 / 24.17 / 351.67 | 24.17 | 25.92 | 0 / 0 / 16 | 0 | 0 | 8.68 | 0.741 | 58409 | 38822 | 12657 | 6595 | 5.34 | 1 | poverty hunger |
| assigned | one | 73 | 1800 | 0.67 / 23.25 / 1098.5 | 23.25 | 218.83 | 0 / 0 / 10 | 1 | 0 | 10.64 | 0.734 | 58131 | 38506 | 11847 | 6932 | 5.2 | 1 | poverty hunger |
| assigned | one | 101 | 1800 | 0.75 / 13.5 / 442.58 | 13.5 | 35.25 | 0 / 0 / 11 | 0 | 0 | 8.01 | 0.68 | 58669 | 41115 | 14320 | 6179 | 5.23 | 1 | poverty hunger |
| assigned | one | 102 | 1800 | 0.08 / 4.92 / 223.92 | 4.92 | 17.67 | 0 / 0 / 27 | 0 | 0 | 4.61 | 0.678 | 57623 | 38589 | 12155 | 7155 | 5.23 | 1 | hunger |
| assigned | one | 103 | 1800 | 1.42 / 28.58 / 504.42 | 28.58 | 56.33 | 0 / 0 / 47 | 0 | 0 | 11.17 | 0.719 | 58717 | 37409 | 11444 | 4957 | 5.2 | 1 | poverty hunger |
| free | base | 1 | 1000 | 0.17 / 20.25 / 3203.75 | 20.25 | 478.17 | 0 / 3 / 4166 | 0 | 27 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 1823 | 5.68 | – | poverty hunger |
| free | base | 41 | 1000 | 0.08 / 140.17 / 2928.67 | 140.17 | 201.33 | 0 / 9 / 6765 | 0 | 26 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 1562 | 5.91 | – | poverty inequality hunger |
| free | base | 73 | 1000 | 0.33 / 28.0 / 3080.08 | 28.0 | 333.25 | 0 / 4 / 3611 | 0 | 17 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 1654 | 6.01 | – | poverty inequality hunger |
| free | base | 101 | 1000 | 0.08 / 8.42 / 5371.67 | 8.42 | 676.0 | 0 / 0 / 2343 | 3 | 21 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 1784 | 5.72 | – | poverty hunger |
| free | base | 102 | 1000 | 0.08 / 2.83 / 3604.75 | 2.83 | 308.92 | 0 / 3 / 3030 | 0 | 20 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 1771 | 5.77 | – | poverty inequality hunger |
| free | base | 103 | 1000 | 1.33 / 42.5 / 2498.42 | 42.5 | 109.92 | 0 / 9 / 6506 | 0 | 27 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 1617 | 5.8 | – | poverty inequality hunger |
| free | oldone | 1 | 1000 | 0.17 / 1.5 / 3699.08 | 1.5 | 441.83 | 0 / 1 / 5043 | 0 | 28 | 41.62 | 0.715 | 47961 | 41360 | 11849 | 1723 | 5.71 | 10 | poverty hunger |
| free | oldone | 41 | 1000 | 0.08 / 68.83 / 3625.67 | 68.83 | 340.17 | 0 / 4 / 7332 | 2 | 29 | 42.53 | 0.879 | 47301 | 40618 | 11707 | 1618 | 5.97 | 7 | poverty inequality hunger |
| free | oldone | 73 | 1000 | 0.33 / 52.5 / 2924.92 | 52.5 | 429.33 | 0 / 7 / 3604 | 0 | 21 | 33.44 | 0.821 | 48652 | 39498 | 9949 | 1520 | 6.08 | 10 | poverty inequality hunger |
| free | oldone | 101 | 1000 | 0.08 / 17.83 / 6976.42 | 17.83 | 913.25 | 0 / 0 / 2888 | 5 | 21 | 43.74 | 0.717 | 48998 | 39702 | 9954 | 1710 | 5.87 | 4 | poverty hunger |
| free | oldone | 102 | 1000 | 0.58 / 13.58 / 6533.17 | 13.58 | 1049.67 | 0 / 0 / 3687 | 4 | 20 | 41.02 | 0.808 | 49172 | 39337 | 10032 | 1701 | 6.0 | 6 | poverty inequality hunger |
| free | oldone | 103 | 1000 | 1.33 / 6.67 / 3052.58 | 6.67 | 148.92 | 0 / 7 / 6720 | 0 | 30 | 43.39 | 0.673 | 47326 | 40830 | 12089 | 1614 | 5.83 | 7 | poverty hunger |
| free | current | 1 | 2000 | 0.0 / 2.0 / 575.0 | 2.0 | 27.92 | 0 / 6 / 730 | 0 | 9 | 29.7 | 0.804 | 48773 | 33968 | 12876 | 1629 | 6.01 | 1 | poverty inequality hunger |
| free | current | 41 | 2000 | 0.0 / 2.67 / 670.75 | 2.67 | 124.67 | 0 / 0 / 552 | 0 | 8 | 31.11 | 0.816 | 49049 | 33123 | 12662 | 1520 | 6.19 | 1 | poverty inequality hunger |
| free | current | 73 | 2000 | 0.33 / 4.42 / 1137.25 | 4.42 | 130.75 | 0 / 0 / 180 | 0 | 5 | 36.84 | 0.877 | 49392 | 32315 | 11614 | 1099 | 6.19 | 1 | poverty inequality hunger |
| free | current | 101 | 2000 | 0.58 / 2.17 / 667.08 | 2.17 | 54.83 | 0 / 17 / 260 | 0 | 5 | 29.34 | 0.845 | 49421 | 33584 | 11908 | 1454 | 6.3 | 1 | poverty inequality hunger |
| free | current | 102 | 2000 | 0.0 / 1.5 / 1270.92 | 1.5 | 83.08 | 0 / 0 / 279 | 0 | 4 | 32.48 | 0.786 | 49272 | 33652 | 12649 | 1594 | 6.06 | 1 | poverty inequality hunger |
| free | current | 103 | 2000 | 0.0 / 1.5 / 1273.92 | 1.5 | 125.92 | 0 / 0 / 302 | 0 | 7 | 37.45 | 0.87 | 49310 | 32691 | 12514 | 1126 | 6.13 | 1 | poverty inequality hunger |
| free | one | 1 | 2000 | 0.0 / 0.33 / 1142.17 | 0.33 | 345.75 | 0 / 1 / 565 | 0 | 7 | 36.56 | 0.821 | 49001 | 33764 | 12881 | 1584 | 6.06 | 1 | poverty inequality hunger |
| free | one | 41 | 2000 | 0.0 / 3.5 / 1728.08 | 3.5 | 319.83 | 0 / 4 / 467 | 0 | 7 | 38.63 | 0.787 | 49170 | 33159 | 12880 | 1644 | 6.19 | 1 | poverty inequality hunger |
| free | one | 73 | 2000 | 0.33 / 15.0 / 938.33 | 15.0 | 68.33 | 0 / 0 / 196 | 0 | 3 | 39.31 | 0.871 | 49363 | 32498 | 11705 | 1448 | 6.28 | 1 | poverty inequality hunger |
| free | one | 101 | 2000 | 0.5 / 8.67 / 927.5 | 8.67 | 98.75 | 0 / 0 / 130 | 0 | 4 | 35.92 | 0.859 | 49371 | 33663 | 11950 | 1411 | 6.15 | 1 | poverty inequality hunger |
| free | one | 102 | 2000 | 0.0 / 1.83 / 1517.92 | 1.83 | 136.33 | 0 / 0 / 321 | 0 | 2 | 39.61 | 0.837 | 49427 | 33503 | 12441 | 1483 | 6.09 | 1 | poverty inequality hunger |
| free | one | 103 | 2000 | 0.0 / 1.33 / 1438.67 | 1.33 | 114.33 | 0 / 0 / 524 | 0 | 4 | 36.33 | 0.819 | 49282 | 32891 | 12795 | 1480 | 6.05 | 1 | poverty inequality hunger |

### Resident exceptions

All new severe and large cases plus largest increases in critical hours, depleted days and unmet kcal and largest sales drop. First arm / trial.

| Layout | Arm | Seed/slot | By | Hunger-h | Poor-days | Days | Run | Unmet | Work-h | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | oldone | 41/4 | days unmet sales | 27.08 / 160.83 | 6 / 61 | 24 / 233 | 8 / 130 | 24905.52 / 101670.69 | 3464.58 / 3763.75 | 0 / 0 | 3519 / 848 | 83 / 18 |
| assigned | oldone | 41/27 | h | 11.25 / 247.75 | 17 / 64 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1657.92 / 1557.58 | 7 / 7 | 3472 / 2556 | 218 / 127 |
| assigned | current | 1/4 | unmet | 0.08 / 0.75 | 0 / 0 | 1 / 6 | 1 / 2 | 46136.4 / 70017.95 | 3027.17 / 3047.5 | 0 / 0 | 5983 / 4545 | 33 / 13 |
| assigned | current | 1/7 | sales | 1.0 / 0.83 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 710.17 / 683.33 | 0 / 0 | 38470 / 26758 | 128 / 143 |
| assigned | current | 73/26 | h | 63.58 / 153.5 | 73 / 124 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1522.75 / 1698.33 | 0 / 0 | 2931 / 1257 | 86 / 67 |
| assigned | current | 103/3 | days | 2.5 / 3.08 | 0 / 0 | 1 / 9 | 1 / 1 | 42448.38 / 46764.4 | 3111.42 / 3081.67 | 0 / 0 | 6412 / 4997 | 153 / 124 |
| assigned | one | 73/4 | unmet | 0.0 / 0.0 | 0 / 0 | 6 / 5 | 2 / 1 | 61460.47 / 79019.75 | 3109.42 / 2977.92 | 0 / 0 | 5207 / 4402 | 59 / 28 |
| assigned | one | 73/9 | h new large | 5.58 / 782.08 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 2892.25 / 3105.5 | 8943 / 8933 | 38 / 88 | 82 / 9 |
| assigned | one | 101/7 | sales | 0.92 / 0.5 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 659.75 / 649.83 | 0 / 0 | 29483 / 22264 | 108 / 103 |
| assigned | one | 103/3 | days | 2.5 / 3.67 | 0 / 0 | 1 / 4 | 1 / 1 | 42448.38 / 44995.89 | 3111.42 / 3039.58 | 0 / 0 | 6412 / 4815 | 153 / 121 |
| free | oldone | 1/17 | sales | 59.08 / 149.33 | 115 / 206 | 95 / 130 | 95 / 43 | 17278.69 / 19615.39 | 2018.0 / 1914.58 | 0 / 0 | 2559 / 1550 | 33 / 15 |
| free | oldone | 41/25 | new | 283.5 / 529.08 | 226 / 247 | 198 / 190 | 69 / 79 | 33456.58 / 26951.7 | 1544.92 / 1330.17 | 0 / 0 | 1240 / 899 | 4 / 4 |
| free | oldone | 41/29 | new | 310.83 / 379.08 | 235 / 218 | 294 / 282 | 294 / 146 | 63312.17 / 56354.51 | 1058.0 / 1035.58 | 0 / 0 | 807 / 565 | 11 / 8 |
| free | oldone | 73/19 | unmet | 96.25 / 268.42 | 22 / 61 | 204 / 247 | 144 / 175 | 33992.94 / 81745.92 | 878.25 / 899.08 | 0 / 0 | 10528 / 9839 | 0 / 0 |
| free | oldone | 101/10 | new | 349.0 / 397.17 | 234 / 211 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1511.08 / 1587.33 | 0 / 0 | 1584 / 1576 | 5 / 10 |
| free | oldone | 101/19 | new | 263.67 / 519.5 | 112 / 200 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1491.67 / 1287.42 | 0 / 0 | 1808 / 1229 | 18 / 16 |
| free | oldone | 101/22 | new | 237.92 / 443.17 | 150 / 208 | 97 / 37 | 73 / 31 | 21906.12 / 5792.38 | 1970.67 / 1773.25 | 0 / 12 | 2468 / 2083 | 49 / 37 |
| free | oldone | 102/21 | new | 202.42 / 370.83 | 116 / 207 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1814.33 / 1817.58 | 7 / 0 | 2231 / 1857 | 35 / 33 |
| free | oldone | 102/22 | h new large | 239.08 / 699.42 | 216 / 241 | 0 / 29 | 0 / 29 | 0.0 / 6567.51 | 1843.67 / 1733.17 | 0 / 0 | 1850 / 1319 | 17 / 6 |
| free | oldone | 102/25 | new | 266.67 / 373.17 | 224 / 238 | 245 / 296 | 134 / 137 | 35983.02 / 41344.59 | 1254.42 / 1108.0 | 0 / 0 | 654 / 662 | 8 / 3 |
| free | oldone | 102/28 | new large | 264.58 / 672.5 | 188 / 208 | 200 / 229 | 83 / 80 | 30474.12 / 46399.73 | 1409.58 / 1121.92 | 6 / 0 | 1653 / 906 | 21 / 8 |
| free | oldone | 103/14 | days | 114.25 / 103.92 | 107 / 80 | 0 / 175 | 0 / 120 | 0.0 / 30241.8 | 1801.67 / 2139.17 | 0 / 24 | 1670 / 1890 | 21 / 37 |
| free | current | 1/7 | unmet | 36.0 / 33.25 | 144 / 168 | 150 / 171 | 129 / 24 | 30622.65 / 64850.26 | 1454.5 / 2644.42 | 0 / 0 | 1874 / 864 | 23 / 56 |
| free | current | 73/5 | days | 9.92 / 2.67 | 51 / 94 | 0 / 36 | 0 / 11 | 0.0 / 12796.79 | 2061.33 / 2278.58 | 0 / 0 | 3474 / 2007 | 44 / 13 |
| free | current | 101/27 | sales | 493.17 / 30.5 | 93 / 130 | 288 / 15 | 153 / 7 | 112785.97 / 6631.54 | 841.58 / 2068.92 | 0 / 0 | 10801 / 1707 | 0 / 26 |
| free | current | 103/22 | h | 5.92 / 130.08 | 140 / 193 | 151 / 0 | 50 / 0 | 15255.97 / 0.0 | 1520.67 / 938.5 | 0 / 0 | 1357 / 566 | 76 / 3 |
| free | one | 1/7 | unmet | 36.0 / 21.5 | 144 / 53 | 150 / 120 | 129 / 17 | 30622.65 / 46779.54 | 1454.5 / 2452.17 | 0 / 0 | 1874 / 1859 | 23 / 82 |
| free | one | 101/27 | sales | 493.17 / 21.75 | 93 / 210 | 288 / 18 | 153 / 14 | 112785.97 / 6984.78 | 841.58 / 1919.5 | 0 / 0 | 10801 / 1262 | 0 / 16 |
| free | one | 103/22 | h | 5.92 / 100.75 | 140 / 187 | 151 / 0 | 50 / 0 | 15255.97 / 0.0 | 1520.67 / 1101.83 | 0 / 0 | 1357 / 765 | 76 / 2 |

## Sensitivity

### Annual resident outcomes

Six villages per layout. H marks at least 365 critical food hours. D requires seven consecutive depleted closes. Chronic requires new unmet expenditure for seven consecutive days. End counts depleted final closes. Triples cover cumulative days 7, 30 and 365. Poor is the percent of resident-days flagged poor_7d.

| Layout | Arm | Hunger-h | Pass | Days | H | D | H+D | H-only | D-only | Chronic | End | Poor-% | Gini |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 6.17 / 77.33 / 1672.17 | 0 | 0 / 0 / 96 | 0 | 0 | 0 | 0 | 0 | 1 | 1 | 8.38 | 0.691 |
| assigned | one | 4.33 / 106.75 / 2839.25 | 0 | 0 / 0 / 119 | 1 | 0 | 0 | 1 | 0 | 2 | 0 | 8.37 | 0.709 |
| assigned | pack | 6.17 / 77.08 / 1726.75 | 0 | 0 / 0 / 100 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 8.4 | 0.688 |
| assigned | prices | 3.0 / 266.08 / 2095.33 | 0 | 0 / 0 / 96 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 10.59 | 0.674 |
| assigned | labor | 0.5 / 225.92 / 2047.67 | 0 | 0 / 0 / 112 | 0 | 0 | 0 | 0 | 0 | 2 | 0 | 7.35 | 0.687 |
| free | current | 0.92 / 14.25 / 5594.92 | 0 | 0 / 23 / 2303 | 0 | 38 | 0 | 0 | 38 | 6 | 10 | 32.82 | 0.833 |
| free | one | 0.83 / 30.67 / 7692.67 | 0 | 0 / 5 / 2203 | 0 | 27 | 0 | 0 | 27 | 4 | 8 | 37.72 | 0.832 |
| free | pack | 0.92 / 14.25 / 5594.92 | 0 | 0 / 23 / 2303 | 0 | 38 | 0 | 0 | 38 | 6 | 10 | 32.82 | 0.833 |
| free | prices | 1.83 / 45.67 / 6293.25 | 0 | 0 / 8 / 1532 | 0 | 28 | 0 | 0 | 28 | 6 | 4 | 39.31 | 0.809 |
| free | labor | 1.08 / 30.83 / 5524.92 | 0 | 0 / 22 / 2429 | 0 | 40 | 0 | 0 | 40 | 5 | 10 | 32.95 | 0.838 |

Intake, overflow, retained intake, expenditure and unmet expenditure are kcal rounded after summation. Recovery is the first seven clear closes after onset. Median elapsed days exclude unresolved cases. Relapse counts recovered residents depleted at year end. Run is the longest depleted spell in days. Gap includes boundary intervals in hours.

| Layout | Arm | Products | Product-kcal | Intake | Overflow | Retained | Spent | Unmet | Ever | Recovered | Unresolved | Median | Relapse | Run | Gap@seed/slot |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 123113 | 174272562 | 232858444 | 53932347 | 178926097 | 177590801 | 994553 | 16 | 16 | 0 | 7.0 | 1 | 5 | 36.59 @ 103/24 |
| assigned | one | 121240 | 171411914 | 235635285 | 56053451 | 179581834 | 178201755 | 975274 | 15 | 15 | 0 | 7 | 0 | 5 | 52.31 @ 73/9 |
| assigned | pack | 122622 | 173613774 | 232752604 | 53805684 | 178946920 | 177626743 | 993238 | 16 | 16 | 0 | 7.0 | 1 | 5 | 36.59 @ 103/24 |
| assigned | prices | 121327 | 171274816 | 236762400 | 57603695 | 179158705 | 177864888 | 1059208 | 16 | 16 | 0 | 7.0 | 1 | 4 | 34.2 @ 73/20 |
| assigned | labor | 121366 | 171896748 | 234144663 | 55061630 | 179083033 | 177761733 | 1003477 | 14 | 14 | 0 | 7.0 | 0 | 3 | 33.44 @ 41/26 |
| free | current | 60119 | 84617076 | 213983637 | 30812606 | 183171031 | 182277848 | 868714 | 47 | 45 | 2 | 16 | 8 | 61 | 68.08 @ 103/25 |
| free | one | 54834 | 77084322 | 216453508 | 32892761 | 183560747 | 182409809 | 840732 | 37 | 35 | 2 | 15 | 7 | 58 | 55.51 @ 101/18 |
| free | pack | 60119 | 84617076 | 213983637 | 30812606 | 183171031 | 182277848 | 868714 | 47 | 45 | 2 | 16 | 8 | 61 | 68.08 @ 103/25 |
| free | prices | 59457 | 83488362 | 215790225 | 31991559 | 183798666 | 182308160 | 618374 | 33 | 32 | 1 | 15.0 | 4 | 68 | 59.76 @ 1/26 |
| free | labor | 60817 | 85595412 | 213168006 | 29998661 | 183169346 | 182298463 | 908740 | 50 | 47 | 3 | 15 | 7 | 80 | 68.08 @ 103/25 |

Gross, consumption and spoilage are portion equivalents. Covered is guard group hours. Jobs are private. Pay includes work, shifts and private coin payments. Sold counts immediate meals, takeaways and consigned portions. Unit is blended shop revenue per sold portion, including consignment.

| Layout | Arm | Gross | Eaten | Spoiled | Work-h | Covered | Started | Done | Pay | Missed | Meals | Sold | Unit | Receipts | Levy | Export | Turnover |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 234005 | 155661 | 76631 | 348643 | 45196 | 13 | 13 | 202508 | 0 | 20071 | 38219 | 5.19 | 198190 | 29145 | 3594 | 658535 |
| assigned | one | 233801 | 156920 | 75213 | 349674 | 44848 | 13 | 13 | 201688 | 0 | 19627 | 39692 | 5.24 | 208170 | 30870 | 3587 | 658065 |
| assigned | pack | 234112 | 155477 | 76955 | 348753 | 44743 | 13 | 13 | 202291 | 0 | 20247 | 38093 | 5.19 | 197812 | 29170 | 3588 | 656983 |
| assigned | prices | 234093 | 157709 | 74769 | 348753 | 44738 | 17 | 15 | 200090 | 0 | 16848 | 34084 | 7.44 | 253507 | 27243 | 3588 | 876743 |
| assigned | labor | 235539 | 155948 | 77844 | 348315 | 44503 | 18 | 18 | 202115 | 0 | 20414 | 38260 | 5.19 | 198671 | 29337 | 3588 | 651981 |
| free | current | 199332 | 124802 | 74223 | 295217 | 0 | 8 | 5 | 32 | 0 | 6208 | 8422 | 6.14 | 51726 | 7315 | 3561 | 281397 |
| free | one | 199478 | 124519 | 74652 | 295614 | 0 | 4 | 4 | 26 | 0 | 5661 | 9050 | 6.13 | 55514 | 7892 | 3558 | 264553 |
| free | pack | 199332 | 124802 | 74223 | 295217 | 0 | 8 | 5 | 32 | 0 | 6208 | 8422 | 6.14 | 51726 | 7315 | 3561 | 281397 |
| free | prices | 198783 | 125608 | 72873 | 294570 | 0 | 19 | 13 | 117 | 0 | 4791 | 7255 | 8.63 | 62628 | 7210 | 3528 | 382712 |
| free | labor | 198853 | 124603 | 73904 | 295206 | 0 | 8 | 6 | 38 | 0 | 6206 | 8558 | 6.14 | 52512 | 7382 | 3557 | 284218 |

Critical hours for other needs.

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | current | 55625.83 | 1176.67 | 179.25 | 260.08 | 27.25 | 0.0 | 0.0 |
| assigned | one | 60046.25 | 1119.83 | 188.0 | 247.25 | 32.75 | 0.0 | 0.0 |
| assigned | pack | 56356.5 | 1119.58 | 185.25 | 250.5 | 27.67 | 0.0 | 0.0 |
| assigned | prices | 51876.33 | 1064.83 | 261.08 | 251.17 | 33.67 | 0.0 | 0.0 |
| assigned | labor | 56664.75 | 1085.92 | 232.92 | 259.67 | 35.17 | 0.0 | 0.0 |
| free | current | 96122.5 | 12.92 | 22.17 | 82.5 | 5.25 | 0.0 | 0.0 |
| free | one | 94400.75 | 10.08 | 28.17 | 70.08 | 2.92 | 0.0 | 0.0 |
| free | pack | 96122.5 | 12.92 | 22.17 | 82.5 | 5.25 | 0.0 | 0.0 |
| free | prices | 82059.83 | 12.67 | 14.0 | 79.25 | 1.08 | 0.0 | 0.0 |
| free | labor | 98809.75 | 10.83 | 32.92 | 80.83 | 6.25 | 0.0 | 0.0 |

Cohorts fixed by any poor_7d close in the first arm. Poverty and depletion are resident-days. Sales combine shop, goods and peer receipts.

| Layout | Arm | Cohort | N | Poverty | Hunger-h | Days | Unmet | Work-h | Jobs | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | poor | 104 | 5508 | 1512.83 | 9 | 43458 | 174753 | 8 | 14128 | 294315 | 11387 |
| assigned | current | others | 76 | 0 | 159.33 | 87 | 951095 | 173890 | 5 | 188380 | 364220 | 8684 |
| assigned | one | poor | 104 | 5394 | 1815.75 | 0 | 6083 | 172949 | 8 | 13755 | 290519 | 11374 |
| assigned | one | others | 76 | 106 | 1023.5 | 119 | 969191 | 176724 | 5 | 187933 | 367546 | 8253 |
| assigned | pack | poor | 104 | 5515 | 1581.75 | 3 | 34327 | 174962 | 8 | 13897 | 293972 | 11572 |
| assigned | pack | others | 76 | 1 | 145.0 | 97 | 958911 | 173791 | 5 | 188394 | 363011 | 8675 |
| assigned | prices | poor | 104 | 6795 | 1825.0 | 4 | 77588 | 170247 | 8 | 12855 | 390723 | 8920 |
| assigned | prices | others | 76 | 160 | 270.33 | 92 | 981620 | 178507 | 7 | 187235 | 486020 | 7928 |
| assigned | labor | poor | 104 | 4721 | 1869.42 | 0 | 44479 | 172131 | 13 | 13678 | 290478 | 12006 |
| assigned | labor | others | 76 | 108 | 178.25 | 112 | 958998 | 176184 | 5 | 188437 | 361503 | 8408 |
| free | current | poor | 175 | 21564 | 5588.0 | 2265 | 860339 | 291694 | 5 | 32 | 246264 | 6207 |
| free | current | others | 5 | 0 | 6.92 | 38 | 8375 | 3523 | 0 | 0 | 35133 | 1 |
| free | one | poor | 175 | 24706 | 7636.67 | 2154 | 830543 | 291866 | 4 | 26 | 225460 | 5564 |
| free | one | others | 5 | 79 | 56.0 | 49 | 10188 | 3749 | 0 | 0 | 39093 | 97 |
| free | pack | poor | 175 | 21564 | 5588.0 | 2265 | 860339 | 291694 | 5 | 32 | 246264 | 6207 |
| free | pack | others | 5 | 0 | 6.92 | 38 | 8375 | 3523 | 0 | 0 | 35133 | 1 |
| free | prices | poor | 175 | 25420 | 6186.17 | 1471 | 601389 | 288151 | 13 | 117 | 365745 | 4718 |
| free | prices | others | 5 | 408 | 107.08 | 61 | 16985 | 6419 | 0 | 0 | 16967 | 73 |
| free | labor | poor | 175 | 21646 | 5516.5 | 2371 | 894505 | 291735 | 6 | 38 | 247806 | 6205 |
| free | labor | others | 5 | 0 | 8.42 | 58 | 14235 | 3471 | 0 | 0 | 36412 | 1 |

Matched residents against the first arm. Worse and better count critical food hours changing. Large means at least 365 additional hours. Pay and sales losses sum individual declines.

| Layout | Arm | Worse | Better | H+ | H- | Large | D+ | D- | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | one | 93 | 74 | 1 | 0 | 1 | 0 | 0 | 1572 | 37782 |
| assigned | pack | 62 | 64 | 0 | 0 | 0 | 0 | 0 | 787 | 10707 |
| assigned | prices | 92 | 73 | 0 | 0 | 0 | 0 | 0 | 3101 | 3595 |
| assigned | labor | 75 | 95 | 0 | 0 | 0 | 0 | 0 | 968 | 38426 |
| free | one | 116 | 60 | 0 | 0 | 0 | 6 | 17 | 6 | 34654 |
| free | pack | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | prices | 107 | 70 | 0 | 0 | 0 | 14 | 24 | 32 | 43060 |
| free | labor | 44 | 45 | 0 | 0 | 0 | 9 | 7 | 6 | 8641 |

### World outcomes

Opening and Last are hunger in the first and final 30 days. First is the first differing daily world flow row.

| Layout | Arm | Seed | kcal | Hunger-h | Opening | Last | Days | H | D | Poor-% | Gini | Work-h | Gross | Spoiled | Sold | Unit | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 1 | 1800 | 1.5 / 16.67 / 207.0 | 16.67 | 8.75 | 0 / 0 / 27 | 0 | 0 | 8.9 | 0.686 | 58071 | 39814 | 13337 | 6980 | 5.18 | – | poverty |
| assigned | current | 41 | 1800 | 1.42 / 20.08 / 270.67 | 20.08 | 42.92 | 0 / 0 / 8 | 0 | 0 | 9.48 | 0.728 | 58284 | 37986 | 12011 | 6012 | 5.21 | – | poverty hunger |
| assigned | current | 73 | 1800 | 0.92 / 13.58 / 362.5 | 13.58 | 10.58 | 0 / 0 / 2 | 0 | 0 | 10.72 | 0.704 | 57910 | 39001 | 12825 | 6142 | 5.19 | – | poverty |
| assigned | current | 101 | 1800 | 0.83 / 6.58 / 280.33 | 6.58 | 19.92 | 0 / 0 / 6 | 0 | 0 | 7.21 | 0.686 | 58554 | 40275 | 13193 | 7171 | 5.13 | – | poverty hunger |
| assigned | current | 102 | 1800 | 0.08 / 3.42 / 147.0 | 3.42 | 18.08 | 0 / 0 / 25 | 0 | 0 | 4.39 | 0.651 | 57334 | 38700 | 12762 | 7151 | 5.23 | – | hunger |
| assigned | current | 103 | 1800 | 1.42 / 17.0 / 404.67 | 17.0 | 26.25 | 0 / 0 / 28 | 0 | 0 | 9.59 | 0.693 | 58490 | 38228 | 12503 | 4763 | 5.17 | – | poverty hunger |
| assigned | one | 1 | 1800 | 1.33 / 12.33 / 218.17 | 12.33 | 19.5 | 0 / 0 / 8 | 0 | 0 | 7.11 | 0.701 | 58125 | 39359 | 12790 | 7874 | 5.26 | 2 | poverty hunger |
| assigned | one | 41 | 1800 | 0.08 / 24.17 / 351.67 | 24.17 | 25.92 | 0 / 0 / 16 | 0 | 0 | 8.68 | 0.741 | 58409 | 38822 | 12657 | 6595 | 5.34 | 3 | poverty hunger |
| assigned | one | 73 | 1800 | 0.67 / 23.25 / 1098.5 | 23.25 | 218.83 | 0 / 0 / 10 | 1 | 0 | 10.64 | 0.734 | 58131 | 38506 | 11847 | 6932 | 5.2 | 3 | poverty hunger |
| assigned | one | 101 | 1800 | 0.75 / 13.5 / 442.58 | 13.5 | 35.25 | 0 / 0 / 11 | 0 | 0 | 8.01 | 0.68 | 58669 | 41115 | 14320 | 6179 | 5.23 | 2 | poverty hunger |
| assigned | one | 102 | 1800 | 0.08 / 4.92 / 223.92 | 4.92 | 17.67 | 0 / 0 / 27 | 0 | 0 | 4.61 | 0.678 | 57623 | 38589 | 12155 | 7155 | 5.23 | 2 | hunger |
| assigned | one | 103 | 1800 | 1.42 / 28.58 / 504.42 | 28.58 | 56.33 | 0 / 0 / 47 | 0 | 0 | 11.17 | 0.719 | 58717 | 37409 | 11444 | 4957 | 5.2 | 8 | poverty hunger |
| assigned | pack | 1 | 1800 | 1.5 / 16.42 / 297.0 | 16.42 | 32.33 | 0 / 0 / 16 | 0 | 0 | 8.33 | 0.679 | 58078 | 40112 | 13711 | 6821 | 5.25 | 29 | poverty hunger |
| assigned | pack | 41 | 1800 | 1.42 / 20.08 / 275.0 | 20.08 | 25.0 | 0 / 0 / 9 | 0 | 0 | 10.29 | 0.724 | 58266 | 37973 | 12026 | 5984 | 5.21 | 186 | poverty hunger |
| assigned | pack | 73 | 1800 | 0.92 / 13.58 / 379.75 | 13.58 | 29.42 | 0 / 0 / 9 | 0 | 0 | 10.61 | 0.706 | 58102 | 39016 | 12844 | 6291 | 5.16 | 114 | poverty hunger |
| assigned | pack | 101 | 1800 | 0.83 / 6.58 / 282.83 | 6.58 | 12.58 | 0 / 0 / 14 | 0 | 0 | 7.23 | 0.678 | 58534 | 40279 | 13310 | 7041 | 5.12 | 123 | poverty hunger |
| assigned | pack | 102 | 1800 | 0.08 / 3.42 / 147.0 | 3.42 | 18.08 | 0 / 0 / 25 | 0 | 0 | 4.39 | 0.651 | 57334 | 38700 | 12762 | 7151 | 5.23 | – | hunger |
| assigned | pack | 103 | 1800 | 1.42 / 17.0 / 345.17 | 17.0 | 7.83 | 0 / 0 / 27 | 0 | 0 | 9.52 | 0.693 | 58439 | 38031 | 12302 | 4805 | 5.18 | 282 | poverty |
| assigned | prices | 1 | 1800 | 0.92 / 21.67 / 277.08 | 21.67 | 43.25 | 0 / 0 / 18 | 0 | 0 | 10.88 | 0.671 | 57982 | 39808 | 12934 | 6769 | 7.4 | 1 | poverty hunger |
| assigned | prices | 41 | 1800 | 0.33 / 109.17 / 526.0 | 109.17 | 20.0 | 0 / 0 / 11 | 0 | 0 | 13.62 | 0.713 | 58159 | 38071 | 11876 | 5350 | 7.25 | 1 | poverty |
| assigned | prices | 73 | 1800 | 0.58 / 34.33 / 474.83 | 34.33 | 43.92 | 0 / 0 / 10 | 0 | 0 | 13.42 | 0.69 | 58109 | 38455 | 11972 | 5072 | 7.46 | 1 | poverty hunger |
| assigned | prices | 101 | 1800 | 0.58 / 38.08 / 417.08 | 38.08 | 7.17 | 0 / 0 / 10 | 0 | 0 | 9.32 | 0.66 | 58665 | 40639 | 13496 | 5568 | 7.49 | 1 | poverty |
| assigned | prices | 102 | 1800 | 0.0 / 40.67 / 198.83 | 40.67 | 16.42 | 0 / 0 / 24 | 0 | 0 | 6.02 | 0.652 | 57619 | 38745 | 12106 | 6376 | 7.57 | 1 | poverty |
| assigned | prices | 103 | 1800 | 0.58 / 22.17 / 201.5 | 22.17 | 12.5 | 0 / 0 / 23 | 0 | 0 | 10.26 | 0.657 | 58218 | 38374 | 12385 | 4949 | 7.44 | 1 | poverty |
| assigned | labor | 1 | 1800 | 0.0 / 9.17 / 191.5 | 9.17 | 26.67 | 0 / 0 / 21 | 0 | 0 | 6.22 | 0.681 | 57713 | 39280 | 12666 | 7122 | 5.13 | 1 | poverty hunger |
| assigned | labor | 41 | 1800 | 0.0 / 88.5 / 620.92 | 88.5 | 44.17 | 0 / 0 / 19 | 0 | 0 | 11.75 | 0.73 | 58324 | 38853 | 12689 | 5800 | 5.18 | 1 | poverty |
| assigned | labor | 73 | 1800 | 0.08 / 46.0 / 294.92 | 46.0 | 20.25 | 0 / 0 / 8 | 0 | 0 | 8.05 | 0.692 | 57885 | 38600 | 12204 | 6476 | 5.2 | 1 | poverty |
| assigned | labor | 101 | 1800 | 0.17 / 42.25 / 307.25 | 42.25 | 13.17 | 0 / 0 / 7 | 0 | 0 | 5.05 | 0.676 | 58494 | 41153 | 14445 | 6644 | 5.22 | 1 | poverty |
| assigned | labor | 102 | 1800 | 0.0 / 14.75 / 139.25 | 14.75 | 20.42 | 0 / 0 / 27 | 0 | 0 | 4.16 | 0.662 | 57588 | 39024 | 12803 | 7177 | 5.27 | 1 | hunger |
| assigned | labor | 103 | 1800 | 0.25 / 25.25 / 493.83 | 25.25 | 42.58 | 0 / 0 / 30 | 0 | 0 | 8.86 | 0.681 | 58312 | 38629 | 13037 | 5041 | 5.15 | 1 | poverty hunger |
| free | current | 1 | 2000 | 0.0 / 2.0 / 575.0 | 2.0 | 27.92 | 0 / 6 / 730 | 0 | 9 | 29.7 | 0.804 | 48773 | 33968 | 12876 | 1629 | 6.01 | – | poverty inequality hunger |
| free | current | 41 | 2000 | 0.0 / 2.67 / 670.75 | 2.67 | 124.67 | 0 / 0 / 552 | 0 | 8 | 31.11 | 0.816 | 49049 | 33123 | 12662 | 1520 | 6.19 | – | poverty inequality hunger |
| free | current | 73 | 2000 | 0.33 / 4.42 / 1137.25 | 4.42 | 130.75 | 0 / 0 / 180 | 0 | 5 | 36.84 | 0.877 | 49392 | 32315 | 11614 | 1099 | 6.19 | – | poverty inequality hunger |
| free | current | 101 | 2000 | 0.58 / 2.17 / 667.08 | 2.17 | 54.83 | 0 / 17 / 260 | 0 | 5 | 29.34 | 0.845 | 49421 | 33584 | 11908 | 1454 | 6.3 | – | poverty inequality hunger |
| free | current | 102 | 2000 | 0.0 / 1.5 / 1270.92 | 1.5 | 83.08 | 0 / 0 / 279 | 0 | 4 | 32.48 | 0.786 | 49272 | 33652 | 12649 | 1594 | 6.06 | – | poverty inequality hunger |
| free | current | 103 | 2000 | 0.0 / 1.5 / 1273.92 | 1.5 | 125.92 | 0 / 0 / 302 | 0 | 7 | 37.45 | 0.87 | 49310 | 32691 | 12514 | 1126 | 6.13 | – | poverty inequality hunger |
| free | one | 1 | 2000 | 0.0 / 0.33 / 1142.17 | 0.33 | 345.75 | 0 / 1 / 565 | 0 | 7 | 36.56 | 0.821 | 49001 | 33764 | 12881 | 1584 | 6.06 | 15 | poverty inequality hunger |
| free | one | 41 | 2000 | 0.0 / 3.5 / 1728.08 | 3.5 | 319.83 | 0 / 4 / 467 | 0 | 7 | 38.63 | 0.787 | 49170 | 33159 | 12880 | 1644 | 6.19 | 6 | poverty inequality hunger |
| free | one | 73 | 2000 | 0.33 / 15.0 / 938.33 | 15.0 | 68.33 | 0 / 0 / 196 | 0 | 3 | 39.31 | 0.871 | 49363 | 32498 | 11705 | 1448 | 6.28 | 14 | poverty inequality hunger |
| free | one | 101 | 2000 | 0.5 / 8.67 / 927.5 | 8.67 | 98.75 | 0 / 0 / 130 | 0 | 4 | 35.92 | 0.859 | 49371 | 33663 | 11950 | 1411 | 6.15 | 3 | poverty inequality hunger |
| free | one | 102 | 2000 | 0.0 / 1.83 / 1517.92 | 1.83 | 136.33 | 0 / 0 / 321 | 0 | 2 | 39.61 | 0.837 | 49427 | 33503 | 12441 | 1483 | 6.09 | 8 | poverty inequality hunger |
| free | one | 103 | 2000 | 0.0 / 1.33 / 1438.67 | 1.33 | 114.33 | 0 / 0 / 524 | 0 | 4 | 36.33 | 0.819 | 49282 | 32891 | 12795 | 1480 | 6.05 | 9 | poverty inequality hunger |
| free | pack | 1 | 2000 | 0.0 / 2.0 / 575.0 | 2.0 | 27.92 | 0 / 6 / 730 | 0 | 9 | 29.7 | 0.804 | 48773 | 33968 | 12876 | 1629 | 6.01 | – | poverty inequality hunger |
| free | pack | 41 | 2000 | 0.0 / 2.67 / 670.75 | 2.67 | 124.67 | 0 / 0 / 552 | 0 | 8 | 31.11 | 0.816 | 49049 | 33123 | 12662 | 1520 | 6.19 | – | poverty inequality hunger |
| free | pack | 73 | 2000 | 0.33 / 4.42 / 1137.25 | 4.42 | 130.75 | 0 / 0 / 180 | 0 | 5 | 36.84 | 0.877 | 49392 | 32315 | 11614 | 1099 | 6.19 | – | poverty inequality hunger |
| free | pack | 101 | 2000 | 0.58 / 2.17 / 667.08 | 2.17 | 54.83 | 0 / 17 / 260 | 0 | 5 | 29.34 | 0.845 | 49421 | 33584 | 11908 | 1454 | 6.3 | – | poverty inequality hunger |
| free | pack | 102 | 2000 | 0.0 / 1.5 / 1270.92 | 1.5 | 83.08 | 0 / 0 / 279 | 0 | 4 | 32.48 | 0.786 | 49272 | 33652 | 12649 | 1594 | 6.06 | – | poverty inequality hunger |
| free | pack | 103 | 2000 | 0.0 / 1.5 / 1273.92 | 1.5 | 125.92 | 0 / 0 / 302 | 0 | 7 | 37.45 | 0.87 | 49310 | 32691 | 12514 | 1126 | 6.13 | – | poverty inequality hunger |
| free | prices | 1 | 2000 | 0.33 / 1.42 / 907.25 | 1.42 | 192.25 | 0 / 0 / 215 | 0 | 4 | 37.42 | 0.77 | 49063 | 33646 | 12356 | 1421 | 8.61 | 1 | poverty inequality hunger |
| free | prices | 41 | 2000 | 0.5 / 11.75 / 1552.75 | 11.75 | 319.5 | 0 / 0 / 492 | 0 | 8 | 46.26 | 0.857 | 49101 | 32536 | 12346 | 930 | 8.45 | 1 | poverty inequality hunger |
| free | prices | 73 | 2000 | 0.42 / 2.0 / 628.17 | 2.0 | 108.17 | 0 / 0 / 168 | 0 | 6 | 36.19 | 0.825 | 49176 | 32611 | 11657 | 1268 | 8.47 | 1 | poverty inequality hunger |
| free | prices | 101 | 2000 | 0.0 / 11.42 / 1193.33 | 11.42 | 70.83 | 0 / 0 / 113 | 0 | 2 | 44.17 | 0.841 | 49304 | 33380 | 11823 | 1231 | 8.86 | 1 | poverty inequality hunger |
| free | prices | 102 | 2000 | 0.08 / 0.5 / 382.5 | 0.5 | 93.08 | 0 / 7 / 357 | 0 | 4 | 28.78 | 0.7 | 48622 | 33747 | 12100 | 1287 | 8.48 | 1 | poverty hunger |
| free | prices | 103 | 2000 | 0.5 / 18.58 / 1629.25 | 18.58 | 116.33 | 0 / 1 / 187 | 0 | 4 | 43.05 | 0.861 | 49304 | 32863 | 12591 | 1118 | 8.92 | 1 | poverty inequality hunger |
| free | labor | 1 | 2000 | 0.0 / 2.0 / 575.0 | 2.0 | 27.92 | 0 / 6 / 730 | 0 | 9 | 29.7 | 0.804 | 48773 | 33968 | 12876 | 1629 | 6.01 | – | poverty inequality hunger |
| free | labor | 41 | 2000 | 0.0 / 2.67 / 670.75 | 2.67 | 124.67 | 0 / 0 / 552 | 0 | 8 | 31.11 | 0.816 | 49049 | 33123 | 12662 | 1520 | 6.19 | – | poverty inequality hunger |
| free | labor | 73 | 2000 | 0.58 / 14.17 / 1318.17 | 14.17 | 110.33 | 0 / 10 / 334 | 0 | 7 | 33.19 | 0.864 | 49540 | 32085 | 11597 | 1291 | 6.26 | 3 | poverty inequality hunger |
| free | labor | 101 | 2000 | 0.25 / 9.08 / 696.75 | 9.08 | 68.75 | 0 / 0 / 140 | 0 | 3 | 31.6 | 0.847 | 49393 | 33489 | 11797 | 1478 | 6.2 | 3 | poverty inequality hunger |
| free | labor | 102 | 2000 | 0.25 / 1.42 / 990.33 | 1.42 | 68.75 | 0 / 6 / 371 | 0 | 6 | 34.63 | 0.824 | 49140 | 33498 | 12458 | 1514 | 6.05 | 3 | poverty inequality hunger |
| free | labor | 103 | 2000 | 0.0 / 1.5 / 1273.92 | 1.5 | 125.92 | 0 / 0 / 302 | 0 | 7 | 37.45 | 0.87 | 49310 | 32691 | 12514 | 1126 | 6.13 | – | poverty inequality hunger |

### Resident exceptions

All new severe and large cases plus largest increases in critical hours, depleted days and unmet kcal and largest sales drop. First arm / trial.

| Layout | Arm | Seed/slot | By | Hunger-h | Poor-days | Days | Run | Unmet | Work-h | Pay | Sales | Meals |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | one | 73/9 | h new large | 2.92 / 782.08 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 2884.67 / 3105.5 | 8997 / 8933 | 13 / 88 | 65 / 9 |
| assigned | one | 101/3 | unmet | 0.5 / 1.33 | 0 / 0 | 0 / 6 | 0 / 1 | 26887.34 / 49408.42 | 3160.67 / 3039.75 | 0 / 0 | 3565 / 5275 | 32 / 32 |
| assigned | one | 101/7 | sales | 0.75 / 0.5 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 656.42 / 649.83 | 0 / 0 | 26804 / 22264 | 78 / 103 |
| assigned | one | 103/0 | days | 5.75 / 45.83 | 0 / 76 | 18 / 41 | 2 / 5 | 79857.31 / 90491.98 | 3669.0 / 3809.67 | 0 / 0 | 3773 / 1856 | 35 / 2 |
| assigned | pack | 1/18 | sales | 1.08 / 5.67 | 35 / 16 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 2076.75 / 1877.83 | 0 / 0 | 2886 / 2117 | 105 / 101 |
| assigned | pack | 1/24 | h | 94.08 / 151.0 | 99 / 108 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1457.08 / 1464.75 | 0 / 0 | 1323 / 1205 | 39 / 35 |
| assigned | pack | 101/1 | days | 0.0 / 0.0 | 0 / 0 | 6 / 11 | 1 / 4 | 62251.11 / 58351.08 | 3613.42 / 3684.42 | 0 / 0 | 5059 / 5136 | 51 / 56 |
| assigned | pack | 101/3 | unmet | 0.5 / 2.58 | 0 / 0 | 0 / 3 | 0 / 2 | 26887.34 / 45041.82 | 3160.67 / 3175.67 | 0 / 0 | 3565 / 3577 | 32 / 34 |
| assigned | prices | 73/2 | days | 0.33 / 0.0 | 0 / 0 | 1 / 8 | 1 / 1 | 80310.26 / 76750.12 | 2996.25 / 3028.25 | 0 / 0 | 4960 / 5412 | 8 / 2 |
| assigned | prices | 73/3 | unmet | 9.92 / 1.5 | 3 / 0 | 0 / 0 | 0 / 0 | 0.0 / 31805.64 | 3514.75 / 2983.58 | 0 / 0 | 2533 / 4926 | 1 / 3 |
| assigned | prices | 73/13 | sales | 0.5 / 15.75 | 0 / 11 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 813.17 / 1032.83 | 0 / 0 | 1585 / 288 | 105 / 25 |
| assigned | prices | 101/20 | h | 2.42 / 63.75 | 36 / 65 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1855.92 / 1463.92 | 0 / 0 | 2795 / 2581 | 106 / 71 |
| assigned | labor | 41/0 | unmet | 1.67 / 0.0 | 0 / 0 | 3 / 9 | 1 / 1 | 50519.99 / 64722.04 | 3330.75 / 3135.75 | 0 / 0 | 6080 / 6255 | 176 / 174 |
| assigned | labor | 41/25 | h | 23.08 / 132.5 | 49 / 89 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1653.67 / 1579.33 | 0 / 0 | 2538 / 2058 | 142 / 64 |
| assigned | labor | 101/7 | sales | 0.75 / 0.33 | 0 / 0 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 656.42 / 657.58 | 0 / 0 | 26804 / 23112 | 78 / 102 |
| assigned | labor | 103/0 | days | 5.75 / 44.25 | 0 / 92 | 18 / 28 | 2 / 3 | 79857.31 / 89453.95 | 3669.0 / 3739.33 | 0 / 0 | 3773 / 2396 | 35 / 20 |
| free | one | 41/26 | h | 84.5 / 281.67 | 158 / 209 | 32 / 2 | 10 / 2 | 13377.69 / 1982.15 | 1989.83 / 1608.58 | 0 / 0 | 1355 / 972 | 59 / 33 |
| free | one | 101/0 | sales | 6.08 / 14.5 | 11 / 92 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 2577.0 / 1913.5 | 0 / 0 | 3135 / 2011 | 85 / 27 |
| free | one | 103/0 | days unmet | 28.75 / 23.42 | 225 / 302 | 24 / 229 | 7 / 25 | 13387.8 / 88520.64 | 2103.25 / 2388.17 | 0 / 0 | 611 / 546 | 35 / 22 |
| free | prices | 101/15 | sales | 0.58 / 33.42 | 0 / 169 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 641.33 / 1240.25 | 0 / 0 | 9752 / 817 | 0 / 18 |
| free | prices | 101/27 | unmet | 30.5 / 50.58 | 130 / 252 | 15 / 90 | 7 / 13 | 6631.54 / 37892.73 | 2068.92 / 2188.83 | 0 / 0 | 1707 / 1954 | 26 / 17 |
| free | prices | 102/27 | days | 19.83 / 30.17 | 117 / 175 | 16 / 107 | 9 / 19 | 8593.08 / 36534.67 | 1992.42 / 1909.75 | 0 / 0 | 1339 / 2375 | 105 / 13 |
| free | prices | 103/18 | h | 54.17 / 270.5 | 154 / 178 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 1829.42 / 1753.08 | 0 / 0 | 1000 / 1144 | 29 / 9 |
| free | labor | 73/22 | unmet | 27.5 / 82.33 | 182 / 191 | 0 / 88 | 0 / 19 | 0.0 / 40898.4 | 1582.83 / 2043.92 | 0 / 0 | 988 / 1335 | 12 / 16 |
| free | labor | 73/23 | h | 12.5 / 92.92 | 109 / 193 | 0 / 0 | 0 / 0 | 0.0 / 0.0 | 2311.08 / 1815.17 | 0 / 0 | 1576 / 1369 | 35 / 5 |
| free | labor | 73/27 | days | 26.0 / 66.5 | 249 / 136 | 0 / 99 | 0 / 25 | 869.4 / 37545.45 | 1985.67 / 2224.83 | 0 / 0 | 1315 / 1224 | 12 / 16 |
| free | labor | 101/28 | sales | 16.5 / 14.5 | 183 / 202 | 108 / 19 | 16 / 5 | 49358.08 / 12794.95 | 2395.08 / 1646.33 | 0 / 0 | 1462 / 760 | 24 / 7 |

## Service

### Duty and food access

Six assigned villages. Coverage is guard group hours and attendance counts demanded posts. Clerk service shows staffed hours and the subset with food. Bulk counts take-home portions and failures count rejected meal settlements at 6. Free has no designated counter or guard groups.

| Arm | Covered/required | Attended/demand | 6 | 28 | 29 | Meals | Bulk | Failures |
|---|---|---|---|---|---|---|---|---|
| base | 43889.92 / 52560.0 | 43889.92 / 52560.0 | 4055.33 / 3782.17 | 3469.08 / 3076.33 | 3197.0 / 2828.67 | 4298 | 3102 | 73 |
| oldone | 43979.17 / 52560.0 | 43979.17 / 52560.0 | 4214.17 / 4060.58 | 3401.33 / 3114.67 | 3229.83 / 2980.25 | 4212 | 3600 | 40 |
| current | 45196.33 / 52560.0 | 45196.33 / 52560.0 | 3708.5 / 3444.67 | 3369.0 / 2944.5 | 3284.17 / 2881.75 | 3605 | 1772 | 19 |
| one | 44848.17 / 52560.0 | 44848.17 / 52560.0 | 3979.0 / 3685.75 | 3352.75 / 2918.33 | 3187.75 / 2674.75 | 3401 | 2206 | 14 |

As in #3291, late and absent use complete windows with two hours on both sides. Delay totals late appearances in hours. First stationary routine presence at the post or near the counter measures arrival, not a sale. Other columns use all five-minute marks including partial windows. On and off show critical hunger hours. Own and none split out critical hours on duty with personal food or without either a personal or household portion. Sleep counts hours asleep during duty.

| Arm | Group | Shifts | Late | Absent | Delay | On/off | Own/none | Sleep |
|---|---|---|---|---|---|---|---|---|
| base | guards | 6564 | 4192 | 878 | 1297.5 | 20.08 / 108.67 | 0.75 / 19.33 | 33.67 |
| base | 6 | 2184 | 1707 | 477 | 6646.33 | 3.5 / 1.42 | 3.0 / 0.08 | 7264.67 |
| base | 28 | 1100 | 1067 | 33 | 653.33 | 2.5 / 19.83 | 2.25 / 0.0 | 389.33 |
| base | 29 | 1087 | 1024 | 63 | 687.08 | 8.92 / 39.42 | 4.17 / 4.75 | 548.92 |
| oldone | guards | 6564 | 4214 | 871 | 1260.08 | 28.0 / 118.83 | 0.42 / 27.58 | 23.92 |
| oldone | 6 | 2184 | 1707 | 477 | 6183.33 | 1.5 / 1.42 | 1.08 / 0.17 | 7068.42 |
| oldone | 28 | 1095 | 1050 | 45 | 617.25 | 5.92 / 5.17 | 5.92 / 0.0 | 435.42 |
| oldone | 29 | 1093 | 1040 | 53 | 708.42 | 6.33 / 84.08 | 6.33 / 0.0 | 504.83 |
| current | guards | 6564 | 4030 | 758 | 1110.58 | 2.17 / 46.58 | 0.0 / 2.17 | 6.5 |
| current | 6 | 2184 | 1662 | 522 | 6416.42 | 17.92 / 7.33 | 0.33 / 17.58 | 7574.0 |
| current | 28 | 1085 | 1040 | 45 | 621.0 | 3.5 / 25.17 | 2.5 / 0.25 | 433.92 |
| current | 29 | 1103 | 1039 | 64 | 675.92 | 4.83 / 16.67 | 4.83 / 0.0 | 523.33 |
| one | guards | 6564 | 4080 | 783 | 1195.17 | 226.83 / 608.75 | 0.0 / 226.83 | 18.33 |
| one | 6 | 2184 | 1662 | 522 | 5895.08 | 7.42 / 4.17 | 0.33 / 7.08 | 7311.17 |
| one | 28 | 1095 | 1045 | 50 | 612.42 | 4.17 / 3.58 | 4.17 / 0.0 | 428.5 |
| one | 29 | 1088 | 1027 | 61 | 733.92 | 4.83 / 30.67 | 3.58 / 1.25 | 577.17 |

Fix annual cohorts in control by seed and slot. Any and Half+ bought at least one or at least half their retail portions at 6 respectively. Partnered counts unique residents with a partner at a daily close. Worse counts more critical hours than control. Fast counts days without any energy intake, not skipped scheduled meals. Low counts depleted closes, Clear counts ever-depleted residents clear at the last seven closes. Unmet is in thousands of kcal. Sleep and work are hours. Wages include work, shift and private coin payments. Sales count gross shop, goods and peer receipts. Fewer counts residents obtaining fewer portions at 6.

| Layout | Arm | Group | N | Hunger-h | Worse | Fast | Low | Clear | Unmet | Sleep | Work | Wages | Sales | At-6 | Fewer |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | guards | 18 | 128.75 | 0 | 0 | 0 | 0 | 0.0 | 45273.33 | 55418.0 | 161216 | 11943 | 818 | 0 |
| assigned | base | 6 | 6 | 4.92 | 0 | 0 | 0 | 0 | 0.0 | 14793.33 | 10247.33 | 0 | 58672 | 0 | 0 |
| assigned | base | 28 | 6 | 22.33 | 0 | 0 | 3 | 1 | 3.3 | 14814.67 | 4835.33 | 21101 | 10498 | 438 | 0 |
| assigned | base | 29 | 6 | 48.33 | 0 | 0 | 0 | 0 | 0.5 | 15480.67 | 5462.25 | 19425 | 12573 | 341 | 0 |
| assigned | base | Any | 157 | 2770.75 | 0 | 0 | 627 | 18 | 931.7 | 398794.92 | 285612.08 | 183975 | 698804 | 7400 | 0 |
| assigned | base | Half+ | 15 | 660.92 | 0 | 0 | 69 | 1 | 77.8 | 38469.5 | 22341.25 | 8977 | 223245 | 1330 | 0 |
| assigned | base | Partnered | 180 | 3018.58 | 0 | 0 | 1011 | 22 | 1353.8 | 455737.75 | 347577.83 | 201819 | 835411 | 7400 | 0 |
| assigned | oldone | guards | 18 | 146.83 | 9 | 0 | 0 | 0 | 0.0 | 45285.42 | 55033.08 | 161241 | 10770 | 924 | 6 |
| assigned | oldone | 6 | 6 | 2.92 | 1 | 0 | 0 | 0 | 0.0 | 14781.92 | 9908.42 | 0 | 60086 | 0 | 0 |
| assigned | oldone | 28 | 6 | 11.08 | 3 | 0 | 5 | 1 | 4.1 | 14863.17 | 4813.17 | 20690 | 9709 | 466 | 2 |
| assigned | oldone | 29 | 6 | 90.42 | 4 | 0 | 0 | 0 | 0.7 | 15474.42 | 5423.92 | 19608 | 12246 | 392 | 3 |
| assigned | oldone | Any | 157 | 3602.83 | 94 | 3 | 789 | 20 | 990.9 | 399689.83 | 287980.17 | 183718 | 690533 | 7789 | 68 |
| assigned | oldone | Half+ | 15 | 713.67 | 11 | 0 | 41 | 2 | 81.9 | 38491.42 | 21941.42 | 8977 | 226442 | 1304 | 8 |
| assigned | oldone | Partnered | 180 | 3950.0 | 103 | 3 | 1026 | 23 | 1384.7 | 456626.33 | 348700.75 | 201616 | 829001 | 7812 | 68 |
| assigned | current | guards | 18 | 48.75 | 5 | 0 | 0 | 0 | 0.0 | 45285.75 | 55049.75 | 161992 | 9899 | 462 | 14 |
| assigned | current | 6 | 6 | 25.25 | 2 | 0 | 0 | 0 | 0.0 | 14863.0 | 11552.25 | 0 | 45058 | 0 | 0 |
| assigned | current | 28 | 6 | 28.67 | 3 | 0 | 0 | 0 | 0.0 | 14809.5 | 4675.83 | 20511 | 8751 | 285 | 6 |
| assigned | current | 29 | 6 | 21.5 | 2 | 0 | 0 | 0 | 0.0 | 15469.33 | 4818.83 | 19928 | 9604 | 327 | 4 |
| assigned | current | Any | 157 | 1561.58 | 61 | 1 | 72 | 7 | 662.0 | 400177.67 | 286959.5 | 184537 | 547507 | 5369 | 119 |
| assigned | current | Half+ | 15 | 170.67 | 6 | 0 | 9 | 1 | 46.8 | 38415.92 | 21556.42 | 8940 | 173954 | 1036 | 14 |
| assigned | current | Partnered | 180 | 1672.17 | 70 | 1 | 96 | 12 | 994.6 | 457186.42 | 348642.67 | 202508 | 658535 | 5377 | 119 |
| assigned | one | guards | 18 | 835.58 | 7 | 5 | 0 | 0 | 0.0 | 45282.92 | 55330.67 | 161839 | 10180 | 555 | 15 |
| assigned | one | 6 | 6 | 11.58 | 2 | 0 | 0 | 0 | 0.0 | 14821.42 | 11086.25 | 0 | 44761 | 0 | 0 |
| assigned | one | 28 | 6 | 7.75 | 2 | 0 | 0 | 0 | 0.0 | 14792.67 | 4518.92 | 20412 | 8044 | 271 | 6 |
| assigned | one | 29 | 6 | 35.5 | 4 | 0 | 0 | 0 | 0.0 | 15488.67 | 4991.25 | 19360 | 9207 | 278 | 5 |
| assigned | one | Any | 157 | 1944.83 | 67 | 5 | 100 | 11 | 697.0 | 400793.17 | 287448.5 | 183761 | 547440 | 5596 | 116 |
| assigned | one | Half+ | 15 | 233.75 | 5 | 0 | 4 | 1 | 45.0 | 38497.5 | 21567.92 | 8952 | 185319 | 1122 | 11 |
| assigned | one | Partnered | 180 | 2839.25 | 73 | 10 | 119 | 15 | 975.3 | 457761.25 | 349673.75 | 201688 | 658065 | 5607 | 116 |
| free | base | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | base | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | base | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | base | Partnered | 180 | 20687.33 | 0 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |
| free | oldone | 73/19 | 1 | 268.42 | 1 | 3 | 247 | 0 | 81.7 | 2440.25 | 899.08 | 0 | 9839 | 0 | 0 |
| free | oldone | 73/20 | 1 | 62.83 | 0 | 1 | 55 | 0 | 14.4 | 2609.17 | 2202.83 | 0 | 3062 | 0 | 0 |
| free | oldone | 101/27 | 1 | 354.5 | 0 | 1 | 292 | 0 | 76.5 | 2649.17 | 854.58 | 0 | 10618 | 0 | 0 |
| free | oldone | Partnered | 180 | 26811.83 | 125 | 66 | 29274 | 9 | 6431.5 | 459631.33 | 289410.25 | 273 | 336193 | 0 | 0 |
| free | current | 73/19 | 1 | 1.0 | 0 | 0 | 0 | 0 | 0.0 | 2434.17 | 653.17 | 0 | 7404 | 0 | 0 |
| free | current | 73/20 | 1 | 82.25 | 1 | 1 | 0 | 0 | 0.0 | 2677.75 | 1758.75 | 6 | 1669 | 0 | 0 |
| free | current | 101/27 | 1 | 30.5 | 0 | 1 | 15 | 0 | 6.6 | 2641.5 | 2068.92 | 0 | 1707 | 0 | 0 |
| free | current | Partnered | 180 | 5594.92 | 10 | 81 | 2303 | 33 | 868.7 | 466137.58 | 295217.42 | 32 | 281397 | 0 | 0 |
| free | one | 73/19 | 1 | 1.83 | 0 | 0 | 0 | 0 | 0.0 | 2431.58 | 614.33 | 0 | 9686 | 0 | 0 |
| free | one | 73/20 | 1 | 0.92 | 0 | 0 | 0 | 0 | 0.0 | 2635.42 | 2473.83 | 0 | 2086 | 0 | 0 |
| free | one | 101/27 | 1 | 21.75 | 0 | 1 | 18 | 1 | 7.0 | 2618.33 | 1919.5 | 0 | 1262 | 0 | 0 |
| free | one | Partnered | 180 | 7692.67 | 16 | 126 | 2203 | 26 | 840.7 | 466987.0 | 295614.5 | 26 | 264553 | 0 | 0 |

Distinct pairs at control closes. Opposed counts one partner gaining and one losing on annual hunger. Show the largest individual loss among opposed pairs when available, shared closes in both arms and both hunger changes in hours. Residents can change partners.

| Layout | Arm | Pairs | Opposed | Seed/slots | Closes | First | Second |
|---|---|---|---|---|---|---|---|
| assigned | oldone | 165 | 72 | 41/27+28 | 327 / 0 | 236.5 | -1.0 |
| assigned | current | 165 | 56 | 73/23+26 | 365 / 27 | -23.83 | 89.92 |
| assigned | one | 165 | 58 | 73/9+10 | 365 / 40 | 776.5 | -1.92 |
| free | oldone | 243 | 81 | 41/15+25 | 96 / 365 | -25.17 | 245.58 |
| free | current | 243 | 19 | 103/22+25 | 10 / 0 | 124.17 | -17.58 |
| free | one | 243 | 26 | 103/22+25 | 10 / 0 | 94.83 | -63.92 |

## Access

### Retail stock constraints

Counts are seller evaluations for residents considering stock during free time with fewer than four personal portions. A pair fails at this quote. Classify in order as empty shelf, only protected stock, insufficient personal cash even for one, then one possible due to pair price alone, last releasable portion alone or both. Bare is the subset of feasible singles with no personal food. Repeated decisions and multiple sellers can count many times. Capacity in the final menu and settlement are separate.

| Layout | Arm | Blocked | Empty | Protected | Broke | Price | Last | Both | Bare |
|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 158213 | 3126 | 13757 | 108936 | 29245 | 2685 | 464 | 7175 |
| assigned | oldone | 168606 | 1874 | 15489 | 121655 | 27402 | 1829 | 357 | 5530 |
| assigned | current | 148524 | 2829 | 3838 | 114126 | 26663 | 923 | 145 | 6021 |
| assigned | one | 161926 | 3082 | 4997 | 126003 | 26930 | 747 | 167 | 4931 |
| free | base | 177694 | 8517 | 22486 | 133393 | 12371 | 455 | 472 | 3223 |
| free | oldone | 190837 | 7335 | 47564 | 124674 | 10418 | 356 | 490 | 2366 |
| free | current | 143356 | 42 | 6614 | 122956 | 12386 | 658 | 700 | 2194 |
| free | one | 156848 | 42 | 12048 | 132821 | 11244 | 315 | 378 | 1850 |

Offered counts decisions with at least one selectable single. Also counts other options on the same menu when choosing a single, possibly at another seller. Local covers barter and consignment too. Rejections are cash, stock, capacity and unavailable at settlement. Paid counts completed singles. Buyers are distinct seed/slots. Next counts the first personal ration consumed by that buyer within 24 hours of payment and before another single. Eaters counts such buyers. Stock is fungible and may be shared. No exact unit attribution. Gross and levy cover singles only.

| Layout | Arm | Offered | Chosen | Meal-also | Pair-also | Local-also | Cash | Stock | Capacity | Away | Paid | Buyers | Next | Eaters | Gross | Levy |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | oldone | 26984 | 3082 | 3082 | 10 | 1186 | 3 | 4 | 0 | 236 | 2839 | 149 | 2775 | 149 | 17677 | 2839 |
| assigned | current | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | one | 25461 | 2579 | 2579 | 3 | 1112 | 3 | 0 | 0 | 155 | 2421 | 140 | 2296 | 139 | 14833 | 2421 |
| free | base | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | oldone | 10933 | 1413 | 1413 | 0 | 817 | 2 | 0 | 0 | 62 | 1349 | 168 | 1346 | 168 | 8881 | 1349 |
| free | current | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | one | 11658 | 1115 | 1115 | 0 | 675 | 0 | 0 | 0 | 42 | 1073 | 160 | 1020 | 160 | 7222 | 1073 |

Annual paid meals, pairs and singles at shops, personal rations eaten from all sources, gross shop receipts and sales tax on these three channels. Poor fixes residents ever flagged poor_7d in control. Differences include subsequent changes in production and demand.

| Layout | Arm | Cohort | N | Meals | Pairs | Singles | Eaten | Gross | Levy | Hunger-h |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | base | all | 180 | 23214 | 10976 | 0 | 153700 | 238344 | 34190 | 3018.58 |
| assigned | base | poor | 92 | 11479 | 5209 | 0 | 75249 | 115547 | 16688 | 2460.58 |
| assigned | oldone | all | 180 | 22086 | 10370 | 2839 | 154897 | 243790 | 35295 | 3950.0 |
| assigned | oldone | poor | 92 | 11054 | 4721 | 2124 | 75340 | 121959 | 17899 | 3283.83 |
| assigned | current | all | 180 | 20071 | 7350 | 0 | 119313 | 184398 | 27421 | 1672.17 |
| assigned | current | poor | 92 | 9597 | 3240 | 0 | 60385 | 85724 | 12837 | 1448.58 |
| assigned | one | all | 180 | 19627 | 7276 | 2421 | 120990 | 195802 | 29324 | 2839.25 |
| assigned | one | poor | 92 | 9585 | 3335 | 1857 | 60715 | 97726 | 14777 | 1730.42 |
| free | base | all | 180 | 6439 | 1789 | 0 | 155461 | 58537 | 8228 | 20687.33 |
| free | base | poor | 177 | 6352 | 1789 | 0 | 153655 | 57935 | 8141 | 20680.25 |
| free | oldone | all | 180 | 5569 | 1391 | 1349 | 153614 | 57652 | 8309 | 26811.83 |
| free | oldone | poor | 177 | 5521 | 1390 | 1346 | 151559 | 57293 | 8257 | 26782.08 |
| free | current | all | 180 | 6208 | 1072 | 0 | 102326 | 51446 | 7280 | 5594.92 |
| free | current | poor | 177 | 6161 | 1060 | 0 | 100916 | 51014 | 7221 | 5589.0 |
| free | one | all | 180 | 5661 | 1136 | 1073 | 102558 | 55338 | 7870 | 7692.67 |
| free | one | poor | 177 | 5621 | 1125 | 1063 | 101065 | 54894 | 7809 | 7681.0 |

First differing recorded choice on menus with a food trade (elapsed second/slot and purchase type). An added menu can shift the two streams. Separately show first successful single, quote time with personal stock, money, one/pair prices and shelf, payment time and buyer → seller, paid price, remaining shelf and first qualifying intake for this buyer. Times are seconds from start.

| Layout | Arm | Seed | Difference | Quote | Settlement | Price | Left | Intake |
|---|---|---|---|---|---|---|---|---|
| assigned | oldone | 1 | 97619/24 meal → 97619/24 single | 97619 @ 1, 25, 7/9, 7 | 97619 24 → 7 | 7 | 6 | 176792 |
| assigned | current | 1 | 41645/6 meal → 41645/6 other | – | – | – | – | – |
| assigned | one | 1 | 41645/6 meal → 41645/6 other | 142936 @ 0, 31, 7/9, 7 | 142936 2 → 7 | 7 | 6 | 153958 |
| assigned | oldone | 41 | 113059/10 other → 113059/10 single | 113059 @ 0, 40, 7/9, 7 | 113059 10 → 6 | 7 | 6 | 165600 |
| assigned | current | 41 | 49316/13 other → 49316/13 other | – | – | – | – | – |
| assigned | one | 41 | 49316/13 other → 49316/13 other | 203152 @ 0, 19, 7/9, 7 | 203152 18 → 7 | 7 | 6 | 252429 |
| assigned | oldone | 73 | 437622/21 other → 437622/21 single | 437622 @ 0, 7, 6/8, 21 | 437622 21 → 7 | 6 | 20 | 457483 |
| assigned | current | 73 | 23400/10 other → 23400/10 other | – | – | – | – | – |
| assigned | one | 73 | 23400/10 other → 23400/10 other | 201025 @ 1, 8, 7/9, 11 | 201025 14 → 7 | 7 | 10 | 243882 |
| assigned | oldone | 101 | 213661/22 peer/consignment → 213661/22 single | 213661 @ 1, 8, 7/9, 9 | 213661 22 → 6 | 7 | 8 | 407657 |
| assigned | current | 101 | 44679/8 other → 44679/8 other | – | – | – | – | – |
| assigned | one | 101 | 44679/8 other → 44679/8 other | 86586 @ 1, 15, 7/9, 7 | 86586 22 → 7 | 7 | 6 | 270603 |
| assigned | oldone | 102 | 196881/15 other → 196881/15 single | 196881 @ 0, 24, 7/9, 7 | 196881 15 → 7 | 7 | 6 | 1367878 |
| assigned | current | 102 | 43891/10 other → 43957/14 other | – | – | – | – | – |
| assigned | one | 102 | 43891/10 other → 43957/14 other | 647057 @ 1, 8, 7/9, 10 | 647057 23 → 6 | 7 | 9 | 675722 |
| assigned | oldone | 103 | 197863/12 other → 197863/12 single | 197863 @ 1, 14, 7/9, 7 | 197863 12 → 6 | 7 | 6 | 277896 |
| assigned | current | 103 | 46235/10 other → 46265/8 other | – | – | – | – | – |
| assigned | one | 103 | 46235/10 other → 46265/8 other | 657292 @ 0, 6, 6/8, 23 | 657292 15 → 7 | 6 | 22 | 677100 |
| free | oldone | 1 | 845278/29 other → 845278/29 single | 845278 @ 0, 6, 6/8, 21 | 845278 29 → 26 | 6 | 20 | 889661 |
| free | current | 1 | 64820/28 other → 64820/28 other | – | – | – | – | – |
| free | one | 1 | 64820/28 other → 64820/28 other | 1375814 @ 0, 7, 6/8, 18 | 1375814 27 → 26 | 6 | 17 | 1433901 |
| free | oldone | 41 | 591623/24 peer/consignment → 591623/24 single | 591623 @ 0, 6, 6/8, 24 | 591623 24 → 6 | 6 | 23 | 625090 |
| free | current | 41 | 53044/20 other → 53044/20 other | – | – | – | – | – |
| free | one | 41 | 53044/20 other → 53044/20 other | 470635 @ 1, 8, 6/9, 16 | 470635 23 → 15 | 6 | 15 | 513124 |
| free | oldone | 73 | 849740/22 peer/consignment → 849740/22 single | 849740 @ 1, 8, 7/9, 12 | 849740 22 → 19 | 7 | 11 | 884445 |
| free | current | 73 | 59891/6 other → 59891/6 other | – | – | – | – | – |
| free | one | 73 | 59891/6 other → 59891/6 other | 1162749 @ 0, 6, 6/8, 18 | 1162749 29 → 19 | 6 | 17 | 1187329 |
| free | oldone | 101 | 342911/28 peer/consignment → 342911/28 single | 342911 @ 1, 8, 7/9, 12 | 342911 28 → 27 | 7 | 11 | 367744 |
| free | current | 101 | 66736/21 other → 66736/21 other | – | – | – | – | – |
| free | one | 101 | 66736/21 other → 66736/21 other | 186630 @ 1, 23, 7/9, 7 | 186630 7 → 15 | 7 | 6 | 200812 |
| free | oldone | 102 | 465981/7 peer/consignment → 465981/7 peer/consignment | 557347 @ 0, 6, 6/9, 16 | 557347 16 → 4 | 6 | 15 | 618581 |
| free | current | 102 | 52162/7 other → 52162/7 other | – | – | – | – | – |
| free | one | 102 | 52162/7 other → 52162/7 other | 683111 @ 0, 7, 6/8, 17 | 683111 28 → 4 | 6 | 16 | 724515 |
| free | oldone | 103 | 543099/18 other → 543099/18 single | 543099 @ 0, 6, 6/8, 19 | 543099 18 → 1 | 6 | 18 | 572064 |
| free | current | 103 | 70336/7 other → 70510/11 other | – | – | – | – | – |
| free | one | 103 | 70336/7 other → 70510/11 other | 704586 @ 0, 7, 7/9, 7 | 704586 14 → 1 | 7 | 6 | 739980 |

Matched residents by single purchase in the trial. Worse counts more critical hours, fewer counts a decline in personal rations eaten plus paid meals. Report the largest hunger increase by cohort, control / trial. These associations do not isolate displacement from other changes.

| Layout | Arm | Cohort | N | Worse | Fewer | Seed/slot | Hunger-h | Poor-days | Meals | Pairs | Singles | Eaten | Next |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | oldone | buyers | 149 | 89 | 69 | 41/27 | 11.25 / 247.75 | 17 / 64 | 218 / 127 | 60 / 68 | 0 / 23 | 800 / 804 | 0 / 23 |
| assigned | oldone | others | 31 | 14 | 17 | 1/2 | 13.75 / 30.0 | 0 / 2 | 48 / 63 | 45 / 38 | 0 / 0 | 1129 / 1093 | 0 / 0 |
| assigned | current | others | 180 | 70 | 179 | 73/26 | 63.58 / 153.5 | 73 / 124 | 86 / 67 | 38 / 19 | 0 / 0 | 911 / 747 | 0 / 0 |
| assigned | one | buyers | 140 | 56 | 140 | 101/20 | 8.17 / 55.75 | 29 / 102 | 62 / 64 | 60 / 38 | 0 / 23 | 835 / 655 | 0 / 23 |
| assigned | one | others | 40 | 17 | 40 | 73/9 | 5.58 / 782.08 | 0 / 0 | 82 / 9 | 228 / 8 | 0 / 0 | 1042 / 616 | 0 / 0 |
| free | oldone | buyers | 168 | 119 | 123 | 102/22 | 239.08 / 699.42 | 216 / 241 | 17 / 6 | 10 / 7 | 0 / 6 | 977 / 915 | 0 / 6 |
| free | oldone | others | 12 | 6 | 3 | 73/19 | 96.25 / 268.42 | 22 / 61 | 0 / 0 | 0 / 0 | 0 / 0 | 730 / 669 | 0 / 0 |
| free | current | others | 180 | 10 | 180 | 103/22 | 5.92 / 130.08 | 140 / 193 | 76 / 3 | 8 / 2 | 0 / 0 | 766 / 509 | 0 / 0 |
| free | one | buyers | 160 | 16 | 160 | 103/22 | 5.92 / 100.75 | 140 / 187 | 76 / 2 | 8 / 5 | 0 / 6 | 766 / 507 | 0 / 6 |
| free | one | others | 20 | 0 | 20 | 1/22 | 34.25 / 33.17 | 101 / 99 | 20 / 17 | 14 / 6 | 0 / 0 | 855 / 517 | 0 / 0 |
