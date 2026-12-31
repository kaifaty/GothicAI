# One retail portion to go (#3345)

## How it works now

In [the village runner](../scripts/society_village.py), use
`--profile experimental --single-portion`. See the [v12 retest](society-portion-energy.md). The original runs below use
[current v11](society-village.md#current-v11). Keep the [two-portion planning
trial](society-packed-meals.md) separate. See also [portion energy and
possible products](society-food-variety.md).

The [social menu](../Jivat/common/society/social.cpp) keeps the existing
retail visit, merchant rules, personal budget and free-time stock limit.
Only if the pair costs too much or takes protected food can the same
seller quote a single. Require at least one portion above the protected
quarter of target stock. Add these choices last, inside the original
four economy slots. Existing choices keep their places and scores.
The usual Teacher stock preference applies. Read `single_portion` in
comparison.csv and `single_start`, `single_paid`, `single_failed` in
society-market.csv. The daily `shop_bulk` and `food_bought` count portions.

One costs the full meal price, base 6 versus 8 for two. Two singles would
cost 12 at base prices. There is no aid discount, lot splitting for sale
or conversion of personal food back to sale cargo. A shop receives the
price less the usual rounded eighth. At 6, five coins stay with the
shop and one goes to the treasury. Consumption and energy credit wait
until eating. A personal purchase cannot spend a shared balance.
The pending activity retains quantity. Arrival rechecks availability,
current price, protected stock and capacity. The social contract covers
a contested last serving, failed payments, age, provenance and travel.

### Limitations

Only shop stock supports single portions. Peer trade, commission,
contracts and exports retain existing lots. Dated stock carries the
original age and payee. Village stock uses daily losses without unit IDs.
An observed meal after purchase cannot establish which portion was eaten.
Exact menu and intake observations below used disposable probes.
Annual outcomes and completed sales are available from the normal runner.

## Plan and log

Base 21b0c3d08792035e7735446eb82b99fac0c769a6. Teacher, strict economy,
30 residents per world, six known seeds, both layouts, unchanged #3038
criteria. No holdouts or Khorinis. Predict fewer critical hours and
depleted days among cash-constrained shoppers, especially in free.
Reject adoption by layout for failed accounts, drift, severe displacement
or no overall gain. Compare to historical #3038 critical hours of
39,049.58 assigned and 811,012.08 free and to v11. The #3344 pair
incentive reached 3,641.08 and 20,687.33 respectively.

```sh
python3 scripts/society_village.py --runner ./day --out control --profile experimental --portion-kcal 1000
python3 scripts/society_village.py --runner ./day --out spare --profile experimental --portion-kcal 1000 --single-portion
python3 scripts/society_nutrition.py spare spare.csv
```

### Comparisons and replay

* **control** is v11. Matched #3344 output byte for byte without probe logs.
  At elapsed second 2788227, assigned 41/29 has 6 coins, quote 6/8 from
  shop 7 with 23 portions. Immediate meal settlement still fails as unavailable.
  The size barrier is real, but a smaller offering cannot reopen the shop.
* **single** was the first implementation. In the retail lambda call
  `purchase(other,targetPt,ahead+tr,0,mp,1)` immediately instead of
  buffering. Assigned 1 loses a sale offer on day one before its first
  single payment. Its first changed food choice replaces peer trade.
  Free private completions rise from 15 to 77 but critical hours rise
  to 27,409.33. Even nonbuyer 1/26 loses 381.75 hours.
* **bare** adds `!ss.hasRation(npc)` to that immediate offer. This tests
  whether households are buying unnecessary reserves. Free hunger
  improves relative to single but remains above control. Assigned
  depletion climbs to 1,250 days.
* **spare** is the submitted implementation. Test whether protecting
  other menu choices preserves livelihoods. In assigned 1, slot 24 now
  replaces an immediate meal with takeaway at second 97619. The shop
  retains six portions. The next observed personal intake is at 176792.
  Assigned coverage gains 89 hours, but critical guard hours on duty
  rise from 20.08 to 28. Assigned 41/27 buys 23 singles while paid meals
  fall from 218 to 127. Critical hours rise by 236.5. Free 102/22 eats
  less, loses 531 in sales and adds 460.33 critical hours. Free 102/28
  loses 408 hours and all six wage coins. Control had no passes to lose.
  The gain in assigned world 1 comes with higher total hunger in both layouts.
* **six** and **sixplus** repeat control and spare with the economy
  limit raised from four to six. Change the comparisons and push limits
  on `econUsed` using four and the size of the pending array. Leave the
  earlier peer cutoff of two and total width unchanged. The [original
  allocation](../reports/society/2026-12-15-social-policy-architecture/README.md)
  budgeted one routine, ten objects, eight social choices, four economic
  choices, four tasks, three safety choices and two reserve slots. It
  predates the current range of trade and work options. These are bucket
  limits, not guaranteed occupancy. Predict fewer saturated menus, more
  receipts and lower hunger. Compare sixplus to six as well as spare.

### Decision

Retain v11 in both layouts and spare as an experimental capability.
Without singles, raising the limit cut quota flags from 59,976 to
1,854 assigned and 10,323 to 113 free. This verifies the constraint.
Gross retail receipts fell in both layouts. Free depleted days fell
slightly from 26,421 to 26,210, but severe cases rose from three to four.
In free it raised private completions from 15 to 62, yet critical hours
rose from 20,687 to 23,018. With singles the wider menu helps free
relative to spare alone but still trails control. Assigned hunger gets
worse at either quantity. Neither enlarging the menu nor excluding
households with food explains away displacement.

The immediate meal was present in all 4,495 decisions choosing a single
in spare, though possibly at a different shop. Of 4,188 completed
singles, 4,121 had a personal intake within the observation window.
In free, 1,349 singles came with 870 fewer paid meals and 398 fewer
pairs, a net loss of 317 retail portions. Paid access is a poor proxy
for additional nutrition. At this price, two successive single visits
also spend four extra coins relative to one pair at base rates.

The [earlier trip study](society-early-meals.md) distinguishes information
from real stock at settlement. Here most single purchases actually settle.
The [food composition data](society-food-variety.md) suggest another
test. The current smallest item still costs a full meal. Compare the same
996 kcal basket whole and divided, with no change to total cost, time
budget, tax or starting supply. If affordability dominates, poorer buyers
should miss fewer meals. If timing dominates, they may defer eating again.
Reject displaced deficits and check shop revenue, partner outcomes, sleep,
duty and conservation on these seeds before promotion.

The plain executable replayed seed 101 in both layouts. The final trace
index fix reproduced the entire spare sweep including diagnostics.

### Shop access before settlement

Market menus while unanchored with fewer than four personal portions. Count rows with each signal, including overlapping sellers. No shops means none scanned. Remote and too far are distinct filters. Failed meals are attempts to eat at a shop.

| Layout | Arm | Menus | No shops | Closed | Hostile | Remote | No route | Too far | Quota | Failed meals |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 1878083 | 176 | 1096209 | 81527 | 1369078 | 0 | 0 | 59976 | 3522 |
| assigned | single | 1885971 | 222 | 1092640 | 55388 | 1374655 | 0 | 0 | 70520 | 3191 |
| assigned | bare | 1854133 | 194 | 1080307 | 70572 | 1357688 | 0 | 0 | 60422 | 3513 |
| assigned | spare | 1881505 | 179 | 1094333 | 77658 | 1375370 | 0 | 0 | 69374 | 2918 |
| free | control | 2649956 | 97352 | 953111 | 249775 | 1154759 | 0 | 0 | 10323 | 867 |
| free | single | 2610278 | 108970 | 951560 | 259866 | 1093685 | 0 | 0 | 15223 | 814 |
| free | bare | 2561026 | 98072 | 915233 | 203109 | 1155024 | 0 | 0 | 10487 | 811 |
| free | spare | 2568135 | 98572 | 938253 | 164249 | 1161637 | 0 | 0 | 15019 | 775 |
| assigned | six | 1839545 | 133 | 1075018 | 58586 | 1363921 | 0 | 0 | 1854 | 3265 |
| assigned | sixplus | 1870265 | 169 | 1089220 | 85040 | 1363129 | 0 | 0 | 1960 | 2954 |
| free | six | 2623784 | 112710 | 962703 | 253503 | 1096654 | 0 | 0 | 113 | 850 |
| free | sixplus | 2588424 | 105619 | 947935 | 252066 | 1101036 | 0 | 0 | 74 | 808 |

### Retail stock constraints

Counts are seller evaluations for residents considering stock during free time with fewer than four personal portions. A pair fails at this quote. Classify in order as empty shelf, only protected stock, insufficient personal cash even for one, then one possible due to pair price alone, last releasable portion alone or both. Bare is the subset of feasible singles with no personal food. Repeated decisions and multiple sellers can count many times. Capacity in the final menu and settlement are separate.

| Layout | Arm | Blocked | Empty | Protected | Broke | Price | Last | Both | Bare |
|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 158213 | 3126 | 13757 | 108936 | 29245 | 2685 | 464 | 7175 |
| assigned | single | 167615 | 3130 | 14326 | 119734 | 27810 | 2181 | 434 | 5797 |
| assigned | bare | 157874 | 3219 | 13673 | 109197 | 28638 | 2660 | 487 | 6986 |
| assigned | spare | 168606 | 1874 | 15489 | 121655 | 27402 | 1829 | 357 | 5530 |
| free | control | 177694 | 8517 | 22486 | 133393 | 12371 | 455 | 472 | 3223 |
| free | single | 182095 | 19247 | 42768 | 109036 | 10306 | 349 | 389 | 2432 |
| free | bare | 173682 | 402 | 23948 | 137439 | 11069 | 399 | 425 | 2836 |
| free | spare | 190837 | 7335 | 47564 | 124674 | 10418 | 356 | 490 | 2366 |
| assigned | six | 158282 | 1573 | 15057 | 111551 | 27824 | 1910 | 367 | 7450 |
| assigned | sixplus | 164551 | 3835 | 14962 | 118184 | 25550 | 1768 | 252 | 5495 |
| free | six | 181267 | 14580 | 36816 | 116336 | 12239 | 527 | 769 | 3279 |
| free | sixplus | 168186 | 6411 | 28971 | 121826 | 10110 | 399 | 469 | 2416 |

Offered counts decisions with at least one selectable single. Also counts other options on the same menu when choosing a single, possibly at another seller. Local covers barter and consignment too. Rejections are cash, stock, capacity and unavailable at settlement. Paid counts completed singles. Buyers are distinct seed/slots. Next counts the first personal ration consumed by that buyer within 24 hours of payment and before another single. Eaters counts such buyers. Stock is fungible and may be shared. No exact unit attribution. Gross and levy cover singles only.

| Layout | Arm | Offered | Chosen | Meal-also | Pair-also | Local-also | Cash | Stock | Capacity | Away | Paid | Buyers | Next | Eaters | Gross | Levy |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | single | 29768 | 3291 | 3291 | 6 | 1407 | 2 | 2 | 0 | 231 | 3056 | 157 | 2985 | 157 | 19157 | 3056 |
| assigned | bare | 783 | 320 | 320 | 0 | 125 | 2 | 0 | 0 | 16 | 302 | 87 | 299 | 86 | 1871 | 302 |
| assigned | spare | 26984 | 3082 | 3082 | 10 | 1186 | 3 | 4 | 0 | 236 | 2839 | 149 | 2775 | 149 | 17677 | 2839 |
| free | control | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | single | 10962 | 1465 | 1465 | 0 | 871 | 3 | 1 | 0 | 59 | 1402 | 165 | 1391 | 165 | 9251 | 1402 |
| free | bare | 1060 | 661 | 661 | 0 | 395 | 0 | 0 | 0 | 22 | 639 | 153 | 637 | 153 | 4328 | 639 |
| free | spare | 10933 | 1413 | 1413 | 0 | 817 | 2 | 0 | 0 | 62 | 1349 | 168 | 1346 | 168 | 8881 | 1349 |
| assigned | six | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | sixplus | 27209 | 3140 | 3140 | 19 | 1186 | 4 | 4 | 0 | 228 | 2904 | 146 | 2842 | 146 | 18077 | 2904 |
| free | six | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | sixplus | 10978 | 1421 | 1421 | 0 | 884 | 1 | 0 | 0 | 48 | 1372 | 166 | 1364 | 166 | 9126 | 1372 |

Annual paid meals, pairs and singles at shops, personal rations eaten from all sources, gross shop receipts and sales tax on these three channels. Poor fixes residents ever flagged poor_7d in control. Differences include subsequent changes in production and demand.

| Layout | Arm | Cohort | N | Meals | Pairs | Singles | Eaten | Gross | Levy | Hunger-h |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | all | 180 | 23214 | 10976 | 0 | 153700 | 238344 | 34190 | 3018.58 |
| assigned | control | poor | 92 | 11479 | 5209 | 0 | 75249 | 115547 | 16688 | 2460.58 |
| assigned | single | all | 180 | 21953 | 10205 | 3056 | 154756 | 243723 | 35214 | 3696.42 |
| assigned | single | poor | 92 | 10836 | 4645 | 2346 | 75792 | 121696 | 17827 | 3262.33 |
| assigned | bare | all | 180 | 22878 | 10947 | 302 | 153755 | 238129 | 34127 | 3818.92 |
| assigned | bare | poor | 92 | 11220 | 5131 | 234 | 75282 | 114857 | 16585 | 3224.58 |
| assigned | spare | all | 180 | 22086 | 10370 | 2839 | 154897 | 243790 | 35295 | 3950.0 |
| assigned | spare | poor | 92 | 11054 | 4721 | 2124 | 75340 | 121959 | 17899 | 3283.83 |
| free | control | all | 180 | 6439 | 1789 | 0 | 155461 | 58537 | 8228 | 20687.33 |
| free | control | poor | 177 | 6352 | 1789 | 0 | 153655 | 57935 | 8141 | 20680.25 |
| free | single | all | 180 | 5730 | 1302 | 1402 | 153715 | 58329 | 8434 | 27409.33 |
| free | single | poor | 177 | 5691 | 1294 | 1388 | 151388 | 57893 | 8373 | 27352.58 |
| free | bare | all | 180 | 6301 | 1583 | 639 | 153860 | 60150 | 8523 | 23973.83 |
| free | bare | poor | 177 | 6224 | 1580 | 639 | 151925 | 59595 | 8443 | 23927.75 |
| free | spare | all | 180 | 5569 | 1391 | 1349 | 153614 | 57652 | 8309 | 26811.83 |
| free | spare | poor | 177 | 5521 | 1390 | 1346 | 151559 | 57293 | 8257 | 26782.08 |
| assigned | six | all | 180 | 22090 | 10953 | 0 | 153861 | 229005 | 33043 | 4105.08 |
| assigned | six | poor | 92 | 10845 | 4800 | 0 | 75235 | 107208 | 15645 | 3454.67 |
| assigned | sixplus | all | 180 | 21176 | 10325 | 2904 | 155671 | 236963 | 34405 | 4655.0 |
| assigned | sixplus | poor | 92 | 10288 | 4640 | 2179 | 76029 | 116281 | 17107 | 4050.83 |
| free | six | all | 180 | 6563 | 1613 | 0 | 154449 | 57214 | 8176 | 23018.0 |
| free | six | poor | 177 | 6506 | 1609 | 0 | 152285 | 56785 | 8115 | 22949.92 |
| free | sixplus | all | 180 | 5554 | 1362 | 1372 | 153715 | 57671 | 8288 | 26018.83 |
| free | sixplus | poor | 177 | 5512 | 1358 | 1372 | 151789 | 57349 | 8242 | 25787.83 |

First differing recorded choice on menus with a food trade (elapsed second/slot and purchase type). An added menu can shift the two streams. Separately show first successful single, quote time with personal stock, money, one/pair prices and shelf, payment time and buyer → seller, paid price, remaining shelf and first qualifying intake for this buyer. Times are seconds from start.

| Layout | Arm | Seed | Difference | Quote | Settlement | Price | Left | Intake |
|---|---|---|---|---|---|---|---|---|
| assigned | single | 1 | 87799/17 peer/consignment → 87799/17 single | 87799 @ 1, 27, 7/9, 7 | 87799 17 → 7 | 7 | 6 | 125230 |
| assigned | bare | 1 | 127701/10 other → 127701/10 single | 127701 @ 0, 40, 7/9, 7 | 127701 10 → 7 | 7 | 6 | 127821 |
| assigned | spare | 1 | 97619/24 meal → 97619/24 single | 97619 @ 1, 25, 7/9, 7 | 97619 24 → 7 | 7 | 6 | 176792 |
| assigned | single | 41 | 113059/10 other → 113059/10 single | 113059 @ 0, 40, 7/9, 7 | 113059 10 → 6 | 7 | 6 | 165600 |
| assigned | bare | 41 | 760943/0 other → 760943/0 single | 760943 @ 0, 7, 6/8, 19 | 760943 0 → 7 | 6 | 18 | 831637 |
| assigned | spare | 41 | 113059/10 other → 113059/10 single | 113059 @ 0, 40, 7/9, 7 | 113059 10 → 6 | 7 | 6 | 165600 |
| assigned | single | 73 | 90200/11 peer/consignment → 90200/11 single | 90200 @ 1, 21, 7/9, 7 | 90200 11 → 7 | 7 | 6 | 144020 |
| assigned | bare | 73 | 1577087/15 other → 1577087/15 single | 1904028 @ 0, 6, 6/8, 24 | 1904028 22 → 7 | 6 | 23 | 1904148 |
| assigned | spare | 73 | 437622/21 other → 437622/21 single | 437622 @ 0, 7, 6/8, 21 | 437622 21 → 7 | 6 | 20 | 457483 |
| assigned | single | 101 | 213661/22 peer/consignment → 213661/22 single | 213661 @ 1, 8, 7/9, 9 | 213661 22 → 6 | 7 | 8 | 407657 |
| assigned | bare | 101 | 1248204/22 peer/consignment → 1248204/22 single | 1248204 @ 0, 7, 6/9, 15 | 1248204 22 → 7 | 6 | 14 | 1252142 |
| assigned | spare | 101 | 213661/22 peer/consignment → 213661/22 single | 213661 @ 1, 8, 7/9, 9 | 213661 22 → 6 | 7 | 8 | 407657 |
| assigned | single | 102 | 196881/15 other → 196881/15 single | 196881 @ 0, 24, 7/9, 7 | 196881 15 → 7 | 7 | 6 | 270621 |
| assigned | bare | 102 | 889914/22 peer/consignment → 889914/22 single | 889914 @ 0, 7, 6/9, 16 | 889914 22 → 6 | 6 | 15 | 915687 |
| assigned | spare | 102 | 196881/15 other → 196881/15 single | 196881 @ 0, 24, 7/9, 7 | 196881 15 → 7 | 7 | 6 | 1367878 |
| assigned | single | 103 | 197863/12 other → 197863/12 single | 197863 @ 1, 14, 7/9, 7 | 197863 12 → 6 | 7 | 6 | 277896 |
| assigned | bare | 103 | 5960638/22 peer/consignment → 5960638/22 single | 6320820 @ 0, 7, 7/9, 14 | 6320820 24 → 7 | 7 | 13 | 6360034 |
| assigned | spare | 103 | 197863/12 other → 197863/12 single | 197863 @ 1, 14, 7/9, 7 | 197863 12 → 6 | 7 | 6 | 277896 |
| free | single | 1 | 282441/27 peer/consignment → 282441/27 peer/consignment | 391813 @ 0, 7, 7/9, 12 | 391813 18 → 26 | 7 | 11 | 414799 |
| free | bare | 1 | 2919428/24 other → 2919428/24 single | 2919428 @ 0, 6, 6/8, 19 | 2919428 24 → 26 | 6 | 18 | 2941052 |
| free | spare | 1 | 845278/29 other → 845278/29 single | 845278 @ 0, 6, 6/8, 21 | 845278 29 → 26 | 6 | 20 | 889661 |
| free | single | 41 | 244541/23 other → 244541/23 other | 287315 @ 1, 31, 7/9, 7 | 287315 3 → 6 | 7 | 6 | 310569 |
| free | bare | 41 | 1483736/28 meal → 1483736/28 single | 1483736 @ 0, 7, 6/9, 16 | 1483736 28 → 6 | 6 | 15 | 1483954 |
| free | spare | 41 | 591623/24 peer/consignment → 591623/24 single | 591623 @ 0, 6, 6/8, 24 | 591623 24 → 6 | 6 | 23 | 625090 |
| free | single | 73 | 501634/28 other → 501634/28 other | 545928 @ 1, 8, 6/9, 15 | 545928 27 → 19 | 6 | 14 | 567035 |
| free | bare | 73 | 2183954/18 peer/consignment → 2183954/18 single | 2183954 @ 0, 6, 6/9, 15 | 2183954 18 → 19 | 6 | 14 | 2212116 |
| free | spare | 73 | 849740/22 peer/consignment → 849740/22 single | 849740 @ 1, 8, 7/9, 12 | 849740 22 → 19 | 7 | 11 | 884445 |
| free | single | 101 | 342911/28 peer/consignment → 342911/28 single | 342911 @ 1, 8, 7/9, 12 | 342911 28 → 27 | 7 | 11 | 367744 |
| free | bare | 101 | 2043554/29 peer/consignment → 2043554/29 single | 2043554 @ 0, 7, 7/9, 13 | 2043554 29 → 27 | 7 | 12 | 2072098 |
| free | spare | 101 | 342911/28 peer/consignment → 342911/28 single | 342911 @ 1, 8, 7/9, 12 | 342911 28 → 27 | 7 | 11 | 367744 |
| free | single | 102 | 339837/22 other → 339837/22 meal | 740835 @ 0, 6, 6/8, 18 | 740835 26 → 4 | 6 | 17 | 763745 |
| free | bare | 102 | 1305696/28 other → 1305696/28 single | 1305696 @ 0, 6, 6/8, 20 | 1305696 28 → 4 | 6 | 19 | 1326225 |
| free | spare | 102 | 465981/7 peer/consignment → 465981/7 peer/consignment | 557347 @ 0, 6, 6/9, 16 | 557347 16 → 4 | 6 | 15 | 618581 |
| free | single | 103 | 311349/16 other → 311349/16 other | 400319 @ 0, 6, 6/8, 23 | 400319 25 → 1 | 6 | 22 | 454185 |
| free | bare | 103 | 1928762/24 other → 1928762/24 single | 1928762 @ 0, 6, 6/8, 24 | 1928762 24 → 1 | 6 | 23 | 1953651 |
| free | spare | 103 | 543099/18 other → 543099/18 single | 543099 @ 0, 6, 6/8, 19 | 543099 18 → 1 | 6 | 18 | 572064 |
| assigned | six | 1 | 31871/10 other → 31871/10 other | – | – | – | – | – |
| assigned | sixplus | 1 | 31871/10 other → 31871/10 other | 186733 @ 0, 14, 7/9, 7 | 186733 27 → 6 | 7 | 6 | 259386 |
| assigned | six | 41 | 69053/2 peer/consignment → 69053/2 peer/consignment | – | – | – | – | – |
| assigned | sixplus | 41 | 69053/2 peer/consignment → 69053/2 peer/consignment | 141268 @ 0, 27, 7/9, 7 | 141268 3 → 7 | 7 | 6 | 156676 |
| assigned | six | 73 | 75660/27 other → 75660/27 other | – | – | – | – | – |
| assigned | sixplus | 73 | 75660/27 other → 75660/27 other | 245939 @ 0, 7, 6/8, 24 | 245939 2 → 7 | 6 | 23 | 290035 |
| assigned | six | 101 | 78967/8 peer/consignment → 78967/8 other | – | – | – | – | – |
| assigned | sixplus | 101 | 78967/8 peer/consignment → 78967/8 other | 103837 @ 1, 26, 7/9, 7 | 103837 16 → 7 | 7 | 6 | 130717 |
| assigned | six | 102 | 35007/3 other → 35007/3 other | – | – | – | – | – |
| assigned | sixplus | 102 | 35007/3 other → 35007/3 other | 341347 @ 0, 7, 6/8, 22 | 341347 0 → 7 | 6 | 21 | 397441 |
| assigned | six | 103 | 55610/2 other → 55610/2 other | – | – | – | – | – |
| assigned | sixplus | 103 | 55610/2 other → 55610/2 other | 124139 @ 0, 14, 7/9, 7 | 124139 13 → 7 | 7 | 6 | 168256 |
| free | six | 1 | 331731/5 other → 331731/5 other | – | – | – | – | – |
| free | sixplus | 1 | 282441/27 peer/consignment → 282441/27 peer/consignment | 853962 @ 0, 6, 6/8, 18 | 853962 13 → 26 | 6 | 17 | 896540 |
| free | six | 41 | 336908/23 other → 336908/23 other | – | – | – | – | – |
| free | sixplus | 41 | 336908/23 other → 336908/23 other | 633201 @ 0, 7, 7/9, 12 | 633201 24 → 6 | 7 | 11 | 657594 |
| free | six | 73 | 313809/11 other → 313809/11 other | – | – | – | – | – |
| free | sixplus | 73 | 313809/11 other → 313809/11 other | 601590 @ 0, 7, 6/9, 15 | 601590 27 → 19 | 6 | 14 | 625621 |
| free | six | 101 | 283101/11 meal → 283101/11 other | – | – | – | – | – |
| free | sixplus | 101 | 283101/11 meal → 283101/11 other | 353468 @ 1, 10, 7/9, 7 | 353468 18 → 27 | 7 | 6 | 384023 |
| free | six | 102 | 221008/18 other → 221008/18 other | – | – | – | – | – |
| free | sixplus | 102 | 221008/18 other → 221008/18 other | 238001 @ 1, 24, 7/9, 7 | 238001 29 → 4 | 7 | 6 | 268377 |
| free | six | 103 | 241786/10 other → 241786/10 other | – | – | – | – | – |
| free | sixplus | 103 | 241786/10 other → 241786/10 other | 478591 @ 0, 7, 6/9, 15 | 478591 13 → 1 | 6 | 14 | 527883 |

Matched residents by single purchase in the trial. Worse counts more critical hours, fewer counts a decline in personal rations eaten plus paid meals. Report the largest hunger increase by cohort, control / trial. These associations do not isolate displacement from other changes.

| Layout | Arm | Cohort | N | Worse | Fewer | Seed/slot | Hunger-h | Poor-days | Meals | Pairs | Singles | Eaten | Next |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | single | buyers | 157 | 82 | 84 | 41/27 | 11.25 / 164.0 | 17 / 159 | 218 / 77 | 60 / 59 | 0 / 60 | 800 / 889 | 0 / 58 |
| assigned | single | others | 23 | 13 | 16 | 41/4 | 27.08 / 235.67 | 6 / 46 | 83 / 29 | 63 / 1 | 0 / 0 | 1155 / 1165 | 0 / 0 |
| assigned | bare | buyers | 87 | 45 | 43 | 73/26 | 63.58 / 247.33 | 73 / 94 | 86 / 48 | 38 / 38 | 0 / 5 | 911 / 914 | 0 / 5 |
| assigned | bare | others | 93 | 52 | 48 | 41/4 | 27.08 / 120.67 | 6 / 22 | 83 / 46 | 63 / 16 | 0 / 0 | 1155 / 1186 | 0 / 0 |
| assigned | spare | buyers | 149 | 89 | 69 | 41/27 | 11.25 / 247.75 | 17 / 64 | 218 / 127 | 60 / 68 | 0 / 23 | 800 / 804 | 0 / 23 |
| assigned | spare | others | 31 | 14 | 17 | 1/2 | 13.75 / 30.0 | 0 / 2 | 48 / 63 | 45 / 38 | 0 / 0 | 1129 / 1093 | 0 / 0 |
| free | single | buyers | 165 | 112 | 113 | 101/23 | 447.75 / 755.58 | 153 / 247 | 20 / 3 | 4 / 5 | 0 / 8 | 941 / 906 | 0 / 8 |
| free | single | others | 15 | 8 | 9 | 1/26 | 333.75 / 715.5 | 75 / 53 | 0 / 0 | 0 / 0 | 0 / 0 | 601 / 614 | 0 / 0 |
| free | bare | buyers | 153 | 96 | 97 | 102/22 | 239.08 / 418.08 | 216 / 254 | 17 / 13 | 10 / 8 | 0 / 2 | 977 / 934 | 0 / 2 |
| free | bare | others | 27 | 19 | 18 | 101/27 | 493.17 / 646.25 | 93 / 48 | 0 / 0 | 0 / 0 | 0 / 0 | 565 / 562 | 0 / 0 |
| free | spare | buyers | 168 | 119 | 123 | 102/22 | 239.08 / 699.42 | 216 / 241 | 17 / 6 | 10 / 7 | 0 / 6 | 977 / 915 | 0 / 6 |
| free | spare | others | 12 | 6 | 3 | 73/19 | 96.25 / 268.42 | 22 / 61 | 0 / 0 | 0 / 0 | 0 / 0 | 730 / 669 | 0 / 0 |
| assigned | six | others | 180 | 105 | 99 | 41/4 | 27.08 / 241.92 | 6 / 87 | 83 / 19 | 63 / 1 | 0 / 0 | 1155 / 1159 | 0 / 0 |
| assigned | sixplus | buyers | 146 | 85 | 76 | 102/20 | 124.5 / 331.83 | 18 / 33 | 26 / 15 | 16 / 17 | 0 / 2 | 864 / 904 | 0 / 2 |
| assigned | sixplus | others | 34 | 20 | 23 | 41/4 | 27.08 / 240.0 | 6 / 68 | 83 / 31 | 63 / 2 | 0 / 0 | 1155 / 1158 | 0 / 0 |
| free | six | others | 180 | 106 | 100 | 1/26 | 333.75 / 654.42 | 75 / 77 | 0 / 0 | 0 / 0 | 0 / 0 | 601 / 632 | 0 / 0 |
| free | sixplus | buyers | 166 | 109 | 116 | 103/22 | 5.92 / 241.92 | 140 / 231 | 76 / 13 | 8 / 2 | 0 / 4 | 766 / 695 | 0 / 4 |
| free | sixplus | others | 14 | 9 | 7 | 73/19 | 96.25 / 741.5 | 22 / 34 | 0 / 0 | 0 / 0 | 0 / 0 | 730 / 711 | 0 / 0 |

### Duty and food access

Six assigned villages. Coverage is guard group hours and attendance counts demanded posts. Clerk service shows staffed hours and the subset with food. Bulk counts take-home portions and failures count rejected meal settlements at 6. Free has no designated counter or guard groups.

| Arm | Covered/required | Attended/demand | 6 | 28 | 29 | Meals | Bulk | Failures |
|---|---|---|---|---|---|---|---|---|
| control | 43889.92 / 52560.0 | 43889.92 / 52560.0 | 4055.33 / 3782.17 | 3469.08 / 3076.33 | 3197.0 / 2828.67 | 4298 | 3102 | 73 |
| single | 44087.0 / 52560.0 | 44087.0 / 52560.0 | 3402.42 / 3157.92 | 3369.42 / 2884.42 | 3169.75 / 2701.58 | 3760 | 2783 | 27 |
| bare | 43538.33 / 52560.0 | 43538.33 / 52560.0 | 4243.0 / 3892.33 | 3385.0 / 2962.58 | 3267.92 / 2837.5 | 4293 | 3164 | 43 |
| spare | 43979.17 / 52560.0 | 43979.17 / 52560.0 | 4214.17 / 4060.58 | 3401.33 / 3114.67 | 3229.83 / 2980.25 | 4212 | 3600 | 40 |
| six | 43416.67 / 52560.0 | 43416.67 / 52560.0 | 5070.75 / 4943.33 | 3379.17 / 3122.33 | 3201.42 / 2968.75 | 4646 | 3650 | 45 |
| sixplus | 44149.08 / 52560.0 | 44149.08 / 52560.0 | 4365.42 / 4048.5 | 3379.5 / 2837.17 | 3193.17 / 2656.75 | 4037 | 3590 | 54 |

As in #3291, late and absent use complete windows with two hours on both sides. Delay totals late appearances in hours. First stationary routine presence at the post or near the counter measures arrival, not a sale. Other columns use all five-minute marks including partial windows. On and off show critical hunger hours. Own and none split out critical hours on duty with personal food or without either a personal or household portion. Sleep counts hours asleep during duty.

| Arm | Group | Shifts | Late | Absent | Delay | On/off | Own/none | Sleep |
|---|---|---|---|---|---|---|---|---|
| control | guards | 6564 | 4192 | 878 | 1297.5 | 20.08 / 108.67 | 0.75 / 19.33 | 33.67 |
| control | 6 | 2184 | 1707 | 477 | 6646.33 | 3.5 / 1.42 | 3.0 / 0.08 | 7264.67 |
| control | 28 | 1100 | 1067 | 33 | 653.33 | 2.5 / 19.83 | 2.25 / 0.0 | 389.33 |
| control | 29 | 1087 | 1024 | 63 | 687.08 | 8.92 / 39.42 | 4.17 / 4.75 | 548.92 |
| single | guards | 6564 | 4161 | 865 | 1236.25 | 26.08 / 104.5 | 0.42 / 25.67 | 31.83 |
| single | 6 | 2184 | 1655 | 529 | 6961.33 | 0.92 / 1.0 | 0.42 / 0.5 | 7476.75 |
| single | 28 | 1110 | 1057 | 53 | 666.42 | 6.25 / 5.0 | 5.08 / 1.17 | 493.58 |
| single | 29 | 1077 | 1019 | 58 | 696.5 | 2.75 / 49.58 | 2.33 / 0.42 | 535.25 |
| bare | guards | 6564 | 4194 | 925 | 1297.83 | 47.42 / 113.92 | 0.08 / 46.83 | 30.25 |
| bare | 6 | 2184 | 1703 | 481 | 6520.42 | 0.5 / 1.42 | 0.17 / 0.0 | 7090.67 |
| bare | 28 | 1093 | 1044 | 49 | 636.58 | 0.92 / 9.17 | 0.92 / 0.0 | 415.58 |
| bare | 29 | 1096 | 1044 | 52 | 718.75 | 3.33 / 10.42 | 3.33 / 0.0 | 507.83 |
| spare | guards | 6564 | 4214 | 871 | 1260.08 | 28.0 / 118.83 | 0.42 / 27.58 | 23.92 |
| spare | 6 | 2184 | 1707 | 477 | 6183.33 | 1.5 / 1.42 | 1.08 / 0.17 | 7068.42 |
| spare | 28 | 1095 | 1050 | 45 | 617.25 | 5.92 / 5.17 | 5.92 / 0.0 | 435.42 |
| spare | 29 | 1093 | 1040 | 53 | 708.42 | 6.33 / 84.08 | 6.33 / 0.0 | 504.83 |
| six | guards | 6564 | 4153 | 953 | 1210.42 | 47.17 / 137.25 | 0.5 / 45.25 | 24.92 |
| six | 6 | 2184 | 1712 | 472 | 5091.0 | 2.0 / 1.5 | 2.0 / 0.0 | 6786.08 |
| six | 28 | 1114 | 1068 | 46 | 719.33 | 6.25 / 31.0 | 6.25 / 0.0 | 464.92 |
| six | 29 | 1074 | 1029 | 45 | 705.25 | 7.17 / 122.92 | 4.33 / 2.83 | 475.83 |
| sixplus | guards | 6564 | 4192 | 855 | 1236.0 | 26.58 / 119.75 | 0.0 / 26.58 | 31.75 |
| sixplus | 6 | 2184 | 1672 | 512 | 5773.17 | 3.67 / 5.25 | 1.58 / 2.08 | 7074.17 |
| sixplus | 28 | 1094 | 1051 | 43 | 639.33 | 2.0 / 5.75 | 2.0 / 0.0 | 432.17 |
| sixplus | 29 | 1094 | 1036 | 58 | 708.25 | 7.67 / 101.42 | 3.67 / 4.0 | 518.67 |

Fix annual cohorts in control by seed and slot. Any and Half+ bought at least one or at least half their retail portions at 6 respectively. Partnered counts unique residents with a partner at a daily close. Worse counts more critical hours than control. Fast counts days without any energy intake, not skipped scheduled meals. Low counts depleted closes, Clear counts ever-depleted residents clear at the last seven closes. Unmet is in thousands of kcal. Sleep and work are hours. Wages include work, shift and private coin payments. Sales count gross shop, goods and peer receipts. Fewer counts residents obtaining fewer portions at 6.

| Layout | Arm | Group | N | Hunger-h | Worse | Fast | Low | Clear | Unmet | Sleep | Work | Wages | Sales | At-6 | Fewer |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | guards | 18 | 128.75 | 0 | 0 | 0 | 0 | 0.0 | 45273.33 | 55418.0 | 161216 | 11943 | 818 | 0 |
| assigned | control | 6 | 6 | 4.92 | 0 | 0 | 0 | 0 | 0.0 | 14793.33 | 10247.33 | 0 | 58672 | 0 | 0 |
| assigned | control | 28 | 6 | 22.33 | 0 | 0 | 3 | 1 | 3.3 | 14814.67 | 4835.33 | 21101 | 10498 | 438 | 0 |
| assigned | control | 29 | 6 | 48.33 | 0 | 0 | 0 | 0 | 0.5 | 15480.67 | 5462.25 | 19425 | 12573 | 341 | 0 |
| assigned | control | Any | 157 | 2770.75 | 0 | 0 | 627 | 18 | 931.7 | 398794.92 | 285612.08 | 183975 | 698804 | 7400 | 0 |
| assigned | control | Half+ | 15 | 660.92 | 0 | 0 | 69 | 1 | 77.8 | 38469.5 | 22341.25 | 8977 | 223245 | 1330 | 0 |
| assigned | control | Partnered | 180 | 3018.58 | 0 | 0 | 1011 | 22 | 1353.8 | 455737.75 | 347577.83 | 201819 | 835411 | 7400 | 0 |
| assigned | single | guards | 18 | 130.58 | 8 | 0 | 0 | 0 | 0.0 | 45276.83 | 55268.58 | 161386 | 11566 | 713 | 10 |
| assigned | single | 6 | 6 | 1.92 | 1 | 0 | 0 | 0 | 0.0 | 14861.17 | 11434.42 | 0 | 57446 | 0 | 0 |
| assigned | single | 28 | 6 | 11.25 | 3 | 0 | 2 | 1 | 2.7 | 14770.5 | 4876.92 | 20511 | 10675 | 315 | 6 |
| assigned | single | 29 | 6 | 52.33 | 3 | 0 | 0 | 0 | 0.7 | 15472.0 | 5536.25 | 19247 | 12647 | 312 | 3 |
| assigned | single | Any | 157 | 3530.67 | 85 | 1 | 837 | 20 | 1000.5 | 399679.75 | 286311.42 | 183280 | 692105 | 6518 | 103 |
| assigned | single | Half+ | 15 | 597.83 | 8 | 0 | 41 | 3 | 93.1 | 38455.5 | 22179.25 | 8952 | 231794 | 1127 | 11 |
| assigned | single | Partnered | 180 | 3696.42 | 95 | 1 | 944 | 23 | 1394.9 | 456686.5 | 348622.25 | 201221 | 829967 | 6543 | 103 |
| assigned | bare | guards | 18 | 161.33 | 15 | 0 | 0 | 0 | 0.0 | 45266.67 | 55470.25 | 161344 | 11889 | 857 | 8 |
| assigned | bare | 6 | 6 | 1.92 | 1 | 0 | 0 | 0 | 0.0 | 14789.92 | 10305.25 | 0 | 59146 | 0 | 0 |
| assigned | bare | 28 | 6 | 10.08 | 2 | 0 | 3 | 1 | 3.3 | 14797.5 | 4802.33 | 20606 | 10323 | 361 | 4 |
| assigned | bare | 29 | 6 | 13.75 | 2 | 0 | 0 | 0 | 1.4 | 15473.92 | 5277.0 | 19846 | 12307 | 336 | 2 |
| assigned | bare | Any | 157 | 3426.92 | 85 | 0 | 765 | 21 | 950.2 | 398996.92 | 286498.33 | 183924 | 694338 | 7443 | 73 |
| assigned | bare | Half+ | 15 | 945.08 | 9 | 0 | 101 | 2 | 90.0 | 38501.0 | 22923.5 | 8951 | 222663 | 1323 | 7 |
| assigned | bare | Partnered | 180 | 3818.92 | 97 | 0 | 1250 | 27 | 1420.0 | 455923.0 | 348451.67 | 201873 | 829299 | 7457 | 73 |
| assigned | spare | guards | 18 | 146.83 | 9 | 0 | 0 | 0 | 0.0 | 45285.42 | 55033.08 | 161241 | 10770 | 924 | 6 |
| assigned | spare | 6 | 6 | 2.92 | 1 | 0 | 0 | 0 | 0.0 | 14781.92 | 9908.42 | 0 | 60086 | 0 | 0 |
| assigned | spare | 28 | 6 | 11.08 | 3 | 0 | 5 | 1 | 4.1 | 14863.17 | 4813.17 | 20690 | 9709 | 466 | 2 |
| assigned | spare | 29 | 6 | 90.42 | 4 | 0 | 0 | 0 | 0.7 | 15474.42 | 5423.92 | 19608 | 12246 | 392 | 3 |
| assigned | spare | Any | 157 | 3602.83 | 94 | 3 | 789 | 20 | 990.9 | 399689.83 | 287980.17 | 183718 | 690533 | 7789 | 68 |
| assigned | spare | Half+ | 15 | 713.67 | 11 | 0 | 41 | 2 | 81.9 | 38491.42 | 21941.42 | 8977 | 226442 | 1304 | 8 |
| assigned | spare | Partnered | 180 | 3950.0 | 103 | 3 | 1026 | 23 | 1384.7 | 456626.33 | 348700.75 | 201616 | 829001 | 7812 | 68 |
| free | control | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | control | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | control | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | control | Partnered | 180 | 20687.33 | 0 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |
| free | single | 73/19 | 1 | 406.33 | 1 | 4 | 211 | 0 | 84.9 | 2440.33 | 930.92 | 0 | 10882 | 0 | 0 |
| free | single | 73/20 | 1 | 102.5 | 1 | 2 | 106 | 0 | 30.6 | 2602.33 | 2236.25 | 0 | 2708 | 0 | 0 |
| free | single | 101/27 | 1 | 705.0 | 1 | 5 | 322 | 0 | 132.9 | 2677.58 | 901.42 | 0 | 10576 | 0 | 0 |
| free | single | Partnered | 180 | 27409.33 | 120 | 99 | 27699 | 1 | 6420.5 | 459503.92 | 289436.83 | 492 | 340907 | 0 | 0 |
| free | bare | 73/19 | 1 | 134.42 | 1 | 0 | 236 | 0 | 42.9 | 2432.67 | 742.33 | 0 | 10881 | 0 | 0 |
| free | bare | 73/20 | 1 | 29.67 | 0 | 0 | 0 | 0 | 0.0 | 2620.67 | 2190.0 | 0 | 3158 | 0 | 0 |
| free | bare | 101/27 | 1 | 646.25 | 1 | 6 | 319 | 0 | 131.7 | 2623.83 | 853.75 | 0 | 10845 | 0 | 0 |
| free | bare | Partnered | 180 | 23973.83 | 115 | 70 | 27281 | 2 | 6139.2 | 459387.25 | 289962.0 | 92 | 360689 | 0 | 0 |
| free | spare | 73/19 | 1 | 268.42 | 1 | 3 | 247 | 0 | 81.7 | 2440.25 | 899.08 | 0 | 9839 | 0 | 0 |
| free | spare | 73/20 | 1 | 62.83 | 0 | 1 | 55 | 0 | 14.4 | 2609.17 | 2202.83 | 0 | 3062 | 0 | 0 |
| free | spare | 101/27 | 1 | 354.5 | 0 | 1 | 292 | 0 | 76.5 | 2649.17 | 854.58 | 0 | 10618 | 0 | 0 |
| free | spare | Partnered | 180 | 26811.83 | 125 | 66 | 29274 | 9 | 6431.5 | 459631.33 | 289410.25 | 273 | 336193 | 0 | 0 |
| assigned | six | guards | 18 | 184.42 | 11 | 0 | 0 | 0 | 0.0 | 45280.92 | 55820.08 | 161416 | 13200 | 1096 | 4 |
| assigned | six | 6 | 6 | 3.5 | 3 | 0 | 0 | 0 | 0.0 | 14774.25 | 8966.42 | 0 | 59363 | 0 | 0 |
| assigned | six | 28 | 6 | 37.25 | 4 | 0 | 5 | 2 | 6.3 | 14783.08 | 4935.42 | 20568 | 9871 | 360 | 5 |
| assigned | six | 29 | 6 | 130.08 | 5 | 0 | 0 | 0 | 0.5 | 15491.83 | 5693.17 | 19450 | 12875 | 407 | 4 |
| assigned | six | Any | 157 | 3960.5 | 92 | 2 | 1071 | 18 | 1068.2 | 399087.83 | 288765.33 | 183577 | 673190 | 8271 | 67 |
| assigned | six | Half+ | 15 | 637.42 | 4 | 0 | 33 | 3 | 75.5 | 38445.17 | 22538.83 | 8944 | 212616 | 1448 | 5 |
| assigned | six | Partnered | 180 | 4105.08 | 105 | 2 | 1156 | 24 | 1414.6 | 456014.42 | 348142.42 | 201504 | 816241 | 8296 | 67 |
| assigned | sixplus | guards | 18 | 146.33 | 10 | 0 | 0 | 0 | 0.0 | 45275.67 | 55452.0 | 161307 | 12017 | 908 | 8 |
| assigned | sixplus | 6 | 6 | 8.92 | 4 | 0 | 0 | 0 | 0.0 | 14796.25 | 10003.42 | 0 | 58928 | 0 | 0 |
| assigned | sixplus | 28 | 6 | 7.75 | 3 | 0 | 0 | 0 | 2.4 | 14779.83 | 4743.58 | 20573 | 10071 | 403 | 4 |
| assigned | sixplus | 29 | 6 | 109.08 | 3 | 0 | 0 | 0 | 0.2 | 15478.0 | 5310.42 | 19382 | 12079 | 365 | 4 |
| assigned | sixplus | Any | 157 | 4433.0 | 91 | 2 | 965 | 22 | 1035.4 | 399715.58 | 287785.5 | 183475 | 680673 | 7624 | 87 |
| assigned | sixplus | Half+ | 15 | 854.33 | 10 | 0 | 69 | 2 | 105.0 | 38523.42 | 22576.92 | 8987 | 222184 | 1373 | 9 |
| assigned | sixplus | Partnered | 180 | 4655.0 | 105 | 2 | 1077 | 28 | 1413.8 | 456666.17 | 348735.33 | 201332 | 819613 | 7627 | 87 |
| free | six | 73/19 | 1 | 73.42 | 0 | 1 | 147 | 0 | 25.6 | 2433.58 | 761.67 | 0 | 10418 | 0 | 0 |
| free | six | 73/20 | 1 | 34.92 | 0 | 0 | 0 | 0 | 0.0 | 2629.92 | 2108.08 | 0 | 3252 | 0 | 0 |
| free | six | 101/27 | 1 | 706.58 | 1 | 9 | 298 | 0 | 159.6 | 2618.0 | 947.67 | 0 | 10947 | 0 | 0 |
| free | six | Partnered | 180 | 23018.0 | 106 | 67 | 26210 | 16 | 6266.4 | 459014.58 | 289570.08 | 388 | 365316 | 0 | 0 |
| free | sixplus | 73/19 | 1 | 741.5 | 1 | 16 | 120 | 0 | 125.8 | 2444.75 | 1255.33 | 0 | 10830 | 0 | 0 |
| free | sixplus | 73/20 | 1 | 160.0 | 1 | 0 | 35 | 1 | 8.1 | 2618.92 | 1992.42 | 0 | 2783 | 0 | 0 |
| free | sixplus | 101/27 | 1 | 660.17 | 1 | 5 | 290 | 0 | 139.3 | 2620.83 | 914.17 | 0 | 10459 | 0 | 0 |
| free | sixplus | Partnered | 180 | 26018.83 | 118 | 82 | 28307 | 15 | 6835.9 | 458814.92 | 289030.58 | 158 | 343898 | 0 | 0 |

Distinct pairs at control closes. Opposed counts one partner gaining and one losing on annual hunger. Show the largest individual loss among opposed pairs when available, shared closes in both arms and both hunger changes in hours. Residents can change partners.

| Layout | Arm | Pairs | Opposed | Seed/slots | Closes | First | Second |
|---|---|---|---|---|---|---|---|
| assigned | single | 165 | 71 | 102/20+24 | 9 / 9 | 148.83 | -1.5 |
| assigned | bare | 165 | 74 | 73/23+26 | 365 / 44 | -10.58 | 183.75 |
| assigned | spare | 165 | 72 | 41/27+28 | 327 / 0 | 236.5 | -1.0 |
| free | single | 243 | 97 | 1/26+28 | 18 / 23 | 381.75 | -21.83 |
| free | bare | 243 | 94 | 102/22+25 | 16 / 16 | 179.0 | -12.42 |
| free | spare | 243 | 81 | 41/15+25 | 96 / 365 | -25.17 | 245.58 |
| assigned | six | 165 | 72 | 41/4+13 | 76 / 0 | 214.83 | -1.33 |
| assigned | sixplus | 165 | 69 | 41/4+13 | 76 / 0 | 212.92 | -1.42 |
| free | six | 243 | 127 | 1/26+28 | 18 / 150 | 320.67 | -46.42 |
| free | sixplus | 243 | 109 | 1/26+28 | 18 / 75 | 260.0 | -61.08 |

### Nutrition and recovery

H means at least 365 critical hours, D at least seven consecutive depleted closes. Chronic counts seven consecutive days with new unmet expenditure. Clear requires seven clear closes after onset. Median days to first recovery exclude censored cases. Gap is hours between intakes or at a boundary. Loss sums individual declines against control.

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | all | 0 | 0 | 9 | 14 | 1011 | 197 | 2 | 31 / 32 | 9.0 | 30.69 @ 101/21 | 0 | 0 |
| assigned | single | all | 0 | 0 | 8 | 13 | 944 | 84 | 7 | 35 / 35 | 8.0 | 37.13 @ 1/24 | 1278 | 38155 |
| assigned | bare | all | 0 | 0 | 7 | 14 | 1250 | 322 | 4 | 35 / 35 | 8.0 | 30.42 @ 103/25 | 711 | 32070 |
| assigned | spare | all | 0 | 0 | 8 | 15 | 1026 | 130 | 2 | 34 / 34 | 8.0 | 44.39 @ 101/17 | 903 | 36815 |
| assigned | six | all | 0 | 0 | 9 | 18 | 1156 | 157 | 5 | 36 / 36 | 8.0 | 33.1 @ 73/25 | 927 | 48689 |
| assigned | sixplus | all | 0 | 0 | 9 | 17 | 1077 | 179 | 4 | 36 / 36 | 7.0 | 31.29 @ 101/24 | 1076 | 43294 |
| free | control | all | 1 | 2 | 137 | 87 | 26421 | 342 | 121 | 87 / 139 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | single | all | 8 | 4 | 142 | 94 | 27699 | 341 | 146 | 96 / 152 | 29.5 | 54.77 @ 41/29 | 70 | 50521 |
| free | bare | all | 7 | 5 | 132 | 92 | 27281 | 338 | 132 | 87 / 142 | 33.0 | 48.07 @ 102/29 | 44 | 26366 |
| free | spare | all | 7 | 4 | 142 | 94 | 29274 | 331 | 135 | 87 / 152 | 35.0 | 51.89 @ 101/29 | 70 | 44902 |
| free | six | all | 3 | 1 | 139 | 86 | 26210 | 333 | 117 | 85 / 144 | 29.0 | 54.74 @ 73/14 | 82 | 28028 |
| free | sixplus | all | 5 | 3 | 140 | 99 | 28307 | 331 | 128 | 83 / 149 | 27.0 | 97.73 @ 73/19 | 82 | 40674 |

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 1 | 0 | 0 | 1 | 4 | 359 | 197 | 1 | 7 / 7 | 9.0 | 21.85 @ 1/24 | 0 | 0 |
| assigned | control | 41 | 0 | 0 | 2 | 3 | 139 | 13 | 0 | 4 / 4 | 13.5 | 24.68 @ 41/11 | 0 | 0 |
| assigned | control | 73 | 0 | 0 | 2 | 1 | 97 | 9 | 0 | 6 / 6 | 8.5 | 25.44 @ 73/13 | 0 | 0 |
| assigned | control | 101 | 0 | 0 | 2 | 1 | 103 | 10 | 0 | 4 / 5 | 8.0 | 30.69 @ 101/21 | 0 | 0 |
| assigned | control | 102 | 0 | 0 | 1 | 2 | 186 | 45 | 0 | 3 / 3 | 12.0 | 25.17 @ 102/22 | 0 | 0 |
| assigned | control | 103 | 0 | 0 | 1 | 3 | 127 | 28 | 1 | 7 / 7 | 8.0 | 27.08 @ 103/24 | 0 | 0 |
| assigned | single | 1 | 0 | 0 | 0 | 3 | 61 | 6 | 2 | 6 / 6 | 7.5 | 37.13 @ 1/24 | 256 | 7035 |
| assigned | single | 41 | 0 | 0 | 3 | 2 | 396 | 84 | 2 | 6 / 6 | 10.5 | 31.63 @ 41/25 | 152 | 8690 |
| assigned | single | 73 | 0 | 0 | 1 | 2 | 98 | 12 | 1 | 6 / 6 | 8.0 | 25.55 @ 73/25 | 144 | 7563 |
| assigned | single | 101 | 0 | 0 | 2 | 1 | 119 | 14 | 0 | 4 / 4 | 7.5 | 27.39 @ 101/26 | 340 | 5692 |
| assigned | single | 102 | 0 | 0 | 1 | 2 | 145 | 11 | 1 | 4 / 4 | 12.0 | 24.58 @ 102/20 | 0 | 4602 |
| assigned | single | 103 | 0 | 0 | 1 | 3 | 125 | 15 | 1 | 9 / 9 | 7.0 | 27.33 @ 103/24 | 386 | 4573 |
| assigned | bare | 1 | 0 | 0 | 1 | 4 | 376 | 322 | 2 | 5 / 5 | 7.0 | 26.31 @ 1/24 | 143 | 5327 |
| assigned | bare | 41 | 0 | 0 | 3 | 3 | 403 | 59 | 1 | 6 / 6 | 18.0 | 26.66 @ 41/26 | 183 | 5573 |
| assigned | bare | 73 | 0 | 0 | 1 | 2 | 140 | 25 | 0 | 7 / 7 | 7.0 | 29.15 @ 73/16 | 130 | 10122 |
| assigned | bare | 101 | 0 | 0 | 1 | 1 | 101 | 13 | 1 | 5 / 5 | 8.0 | 29.13 @ 101/26 | 1 | 4749 |
| assigned | bare | 102 | 0 | 0 | 1 | 1 | 143 | 16 | 0 | 3 / 3 | 8.0 | 21.33 @ 102/20 | 107 | 3181 |
| assigned | bare | 103 | 0 | 0 | 0 | 3 | 87 | 6 | 0 | 9 / 9 | 8.0 | 30.42 @ 103/25 | 147 | 3118 |
| assigned | spare | 1 | 0 | 0 | 2 | 5 | 236 | 43 | 1 | 5 / 5 | 8.0 | 23.16 @ 1/24 | 211 | 5867 |
| assigned | spare | 41 | 0 | 0 | 1 | 3 | 281 | 130 | 1 | 6 / 6 | 9.5 | 35.92 @ 41/27 | 194 | 6527 |
| assigned | spare | 73 | 0 | 0 | 1 | 1 | 107 | 16 | 0 | 7 / 7 | 8.0 | 32.6 @ 73/24 | 178 | 6733 |
| assigned | spare | 101 | 0 | 0 | 2 | 2 | 104 | 17 | 0 | 4 / 4 | 8.5 | 44.39 @ 101/17 | 104 | 4546 |
| assigned | spare | 102 | 0 | 0 | 1 | 2 | 140 | 19 | 0 | 5 / 5 | 7.0 | 26.61 @ 102/20 | 80 | 8670 |
| assigned | spare | 103 | 0 | 0 | 1 | 2 | 158 | 23 | 0 | 7 / 7 | 7.0 | 24.75 @ 103/25 | 136 | 4472 |
| assigned | six | 1 | 0 | 0 | 2 | 3 | 134 | 21 | 1 | 8 / 8 | 8.5 | 32.11 @ 1/19 | 357 | 13846 |
| assigned | six | 41 | 0 | 0 | 2 | 3 | 385 | 157 | 2 | 7 / 7 | 8.0 | 29.97 @ 41/26 | 98 | 7269 |
| assigned | six | 73 | 0 | 0 | 0 | 3 | 43 | 3 | 0 | 3 / 3 | 9.0 | 33.1 @ 73/25 | 121 | 8139 |
| assigned | six | 101 | 0 | 0 | 2 | 3 | 74 | 11 | 0 | 5 / 5 | 7.0 | 30.96 @ 101/26 | 101 | 5988 |
| assigned | six | 102 | 0 | 0 | 1 | 1 | 200 | 11 | 1 | 3 / 3 | 7.0 | 27.73 @ 102/26 | 73 | 4016 |
| assigned | six | 103 | 0 | 0 | 2 | 5 | 320 | 122 | 1 | 10 / 10 | 7.5 | 31.03 @ 103/22 | 177 | 9431 |
| assigned | sixplus | 1 | 0 | 0 | 0 | 4 | 70 | 6 | 0 | 7 / 7 | 7.0 | 26.66 @ 1/24 | 321 | 9554 |
| assigned | sixplus | 41 | 0 | 0 | 2 | 3 | 360 | 97 | 2 | 6 / 6 | 8.0 | 29.87 @ 41/26 | 273 | 7193 |
| assigned | sixplus | 73 | 0 | 0 | 1 | 2 | 60 | 7 | 0 | 6 / 6 | 7.0 | 27.25 @ 73/17 | 0 | 5517 |
| assigned | sixplus | 101 | 0 | 0 | 3 | 2 | 117 | 15 | 0 | 4 / 4 | 7.5 | 31.29 @ 101/24 | 219 | 9386 |
| assigned | sixplus | 102 | 0 | 0 | 2 | 2 | 305 | 179 | 1 | 4 / 4 | 7.5 | 31.21 @ 102/20 | 179 | 5006 |
| assigned | sixplus | 103 | 0 | 0 | 1 | 4 | 165 | 24 | 1 | 9 / 9 | 7.0 | 29.64 @ 103/25 | 84 | 6638 |
| free | control | 1 | 0 | 0 | 27 | 20 | 4166 | 327 | 24 | 11 / 27 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | control | 41 | 0 | 0 | 26 | 20 | 6765 | 325 | 24 | 13 / 26 | 39.0 | 37.13 @ 41/28 | 0 | 0 |
| free | control | 73 | 0 | 0 | 17 | 12 | 3611 | 326 | 16 | 14 / 17 | 28.5 | 38.63 @ 73/14 | 0 | 0 |
| free | control | 101 | 1 | 2 | 20 | 9 | 2343 | 231 | 22 | 15 / 22 | 32.0 | 43.01 @ 101/26 | 0 | 0 |
| free | control | 102 | 0 | 0 | 20 | 7 | 3030 | 328 | 10 | 18 / 20 | 26.0 | 43.55 @ 102/27 | 0 | 0 |
| free | control | 103 | 0 | 0 | 27 | 19 | 6506 | 342 | 25 | 16 / 27 | 36.5 | 44.01 @ 103/24 | 0 | 0 |
| free | single | 1 | 1 | 0 | 27 | 21 | 5652 | 323 | 27 | 13 / 28 | 25.0 | 50.97 @ 1/24 | 12 | 13254 |
| free | single | 41 | 1 | 0 | 26 | 25 | 7077 | 341 | 27 | 16 / 27 | 34.5 | 54.77 @ 41/29 | 6 | 3702 |
| free | single | 73 | 1 | 0 | 25 | 12 | 4245 | 331 | 25 | 19 / 26 | 29.0 | 41.09 @ 73/19 | 14 | 11398 |
| free | single | 101 | 3 | 3 | 17 | 7 | 2619 | 322 | 19 | 14 / 20 | 29.5 | 53.28 @ 101/29 | 0 | 7801 |
| free | single | 102 | 2 | 1 | 22 | 14 | 3376 | 321 | 23 | 13 / 25 | 23.0 | 38.37 @ 102/24 | 32 | 11552 |
| free | single | 103 | 0 | 0 | 25 | 15 | 4730 | 337 | 25 | 21 / 26 | 34.0 | 35.32 @ 103/15 | 6 | 2814 |
| free | bare | 1 | 1 | 0 | 26 | 20 | 4617 | 257 | 27 | 14 / 28 | 26.0 | 38.13 @ 1/16 | 12 | 5176 |
| free | bare | 41 | 1 | 0 | 25 | 20 | 6602 | 337 | 24 | 15 / 26 | 43.0 | 36.85 @ 41/26 | 6 | 2927 |
| free | bare | 73 | 1 | 0 | 19 | 10 | 3745 | 293 | 16 | 17 / 20 | 29.0 | 39.95 @ 73/26 | 14 | 3791 |
| free | bare | 101 | 2 | 3 | 17 | 9 | 2232 | 319 | 19 | 9 / 20 | 31.0 | 42.89 @ 101/27 | 0 | 3144 |
| free | bare | 102 | 2 | 2 | 17 | 12 | 3581 | 330 | 20 | 17 / 20 | 34.0 | 48.07 @ 102/29 | 12 | 6591 |
| free | bare | 103 | 0 | 0 | 28 | 21 | 6504 | 338 | 26 | 15 / 28 | 40.0 | 34.0 @ 103/20 | 0 | 4737 |
| free | spare | 1 | 0 | 0 | 28 | 21 | 5043 | 328 | 27 | 6 / 28 | 41.5 | 47.05 @ 1/19 | 12 | 11460 |
| free | spare | 41 | 2 | 0 | 27 | 20 | 7332 | 327 | 28 | 13 / 29 | 52.0 | 40.65 @ 41/28 | 6 | 7257 |
| free | spare | 73 | 0 | 0 | 21 | 8 | 3604 | 288 | 17 | 17 / 21 | 40.0 | 40.53 @ 73/19 | 14 | 4499 |
| free | spare | 101 | 2 | 3 | 19 | 11 | 2888 | 264 | 17 | 18 / 22 | 30.0 | 51.89 @ 101/29 | 0 | 6931 |
| free | spare | 102 | 3 | 1 | 17 | 12 | 3687 | 276 | 22 | 13 / 22 | 44.0 | 42.48 @ 102/22 | 32 | 8671 |
| free | spare | 103 | 0 | 0 | 30 | 22 | 6720 | 331 | 24 | 20 / 30 | 28.5 | 43.8 @ 103/24 | 6 | 6084 |
| free | six | 1 | 1 | 0 | 27 | 20 | 4886 | 333 | 21 | 12 / 28 | 33.5 | 48.41 @ 1/26 | 12 | 9618 |
| free | six | 41 | 0 | 0 | 28 | 21 | 7157 | 324 | 28 | 13 / 28 | 29.0 | 36.98 @ 41/29 | 6 | 3775 |
| free | six | 73 | 0 | 0 | 15 | 10 | 3025 | 283 | 11 | 14 / 16 | 30.0 | 54.74 @ 73/14 | 14 | 1515 |
| free | six | 101 | 2 | 0 | 21 | 7 | 2012 | 236 | 21 | 11 / 23 | 23.0 | 51.02 @ 101/27 | 0 | 2822 |
| free | six | 102 | 0 | 1 | 19 | 9 | 2809 | 318 | 16 | 15 / 20 | 24.0 | 45.01 @ 102/24 | 32 | 2966 |
| free | six | 103 | 0 | 0 | 29 | 19 | 6321 | 328 | 20 | 20 / 29 | 39.0 | 33.25 @ 103/27 | 18 | 7332 |
| free | sixplus | 1 | 1 | 0 | 26 | 19 | 5197 | 303 | 25 | 10 / 27 | 19.5 | 38.23 @ 1/26 | 12 | 10780 |
| free | sixplus | 41 | 1 | 0 | 29 | 25 | 7254 | 331 | 30 | 10 / 30 | 51.0 | 41.78 @ 41/17 | 6 | 8164 |
| free | sixplus | 73 | 1 | 0 | 23 | 16 | 3737 | 262 | 23 | 18 / 26 | 31.5 | 97.73 @ 73/19 | 14 | 7782 |
| free | sixplus | 101 | 2 | 3 | 18 | 9 | 2389 | 247 | 17 | 13 / 21 | 19.0 | 64.86 @ 101/27 | 0 | 5919 |
| free | sixplus | 102 | 0 | 0 | 16 | 10 | 3138 | 331 | 11 | 14 / 16 | 21.5 | 36.13 @ 102/15 | 32 | 4326 |
| free | sixplus | 103 | 0 | 0 | 28 | 20 | 6592 | 325 | 22 | 18 / 29 | 30.5 | 36.91 @ 103/24 | 18 | 3703 |

### Annual accounts

Each 24 village-year comparison reconciled food, energy, transfers and weekly wallets. Jobs count private contracts. Repeat counts workers completing at least two. Missed sums unpaid shift and work amounts.

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 9.58 / 197.17 / 3018.58 | 0 | 259689 | 192991 | 65046 | 835411 | 347578 | 13 | 13 | 2 | 91 | 0 | 201728 | 0 |
| assigned | single | 6.0 / 178.42 / 3696.42 | 1 | 260390 | 192827 | 65925 | 829967 | 348622 | 13 | 13 | 2 | 91 | 0 | 201130 | 0 |
| free | control | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | single | 3.17 / 166.92 / 27409.33 | 0 | 240887 | 175812 | 64974 | 340907 | 289437 | 128 | 77 | 21 | 492 | 0 | 0 | 0 |
| assigned | bare | 5.67 / 299.75 / 3818.92 | 1 | 260016 | 192725 | 65647 | 829299 | 348452 | 13 | 13 | 2 | 91 | 0 | 201782 | 0 |
| free | bare | 2.08 / 201.0 / 23973.83 | 0 | 240553 | 176558 | 63803 | 360689 | 289962 | 21 | 15 | 3 | 92 | 0 | 0 | 0 |
| assigned | spare | 5.5 / 215.33 / 3950.0 | 1 | 260506 | 193137 | 65728 | 829001 | 348701 | 13 | 13 | 2 | 91 | 0 | 201525 | 0 |
| free | spare | 2.58 / 160.92 / 26811.83 | 0 | 241344 | 175587 | 65580 | 336193 | 289410 | 67 | 45 | 15 | 273 | 0 | 0 | 0 |
| assigned | six | 18.08 / 299.58 / 4105.08 | 0 | 259722 | 192099 | 65903 | 816241 | 348142 | 12 | 12 | 1 | 84 | 0 | 201420 | 0 |
| free | six | 3.42 / 145.42 / 23018.0 | 0 | 240887 | 177371 | 63366 | 365316 | 289570 | 101 | 62 | 17 | 388 | 0 | 0 | 0 |
| assigned | sixplus | 4.33 / 294.92 / 4655.0 | 0 | 258011 | 192954 | 63456 | 819613 | 348735 | 12 | 12 | 1 | 84 | 0 | 201248 | 0 |
| free | sixplus | 2.83 / 152.5 / 26018.83 | 0 | 241167 | 175670 | 65327 | 343898 | 289031 | 37 | 26 | 8 | 158 | 0 | 0 | 0 |

Critical person-hours for other needs.

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | control | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | single | 47593.5 | 1177.17 | 141.42 | 284.25 | 37.67 | 0.0 | 0.0 |
| free | control | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | single | 43622.0 | 21.92 | 33.17 | 71.17 | 3.25 | 0.0 | 0.0 |
| assigned | bare | 48309.67 | 1252.0 | 123.92 | 295.58 | 36.58 | 0.0 | 0.0 |
| free | bare | 47009.75 | 30.67 | 26.92 | 85.42 | 4.42 | 0.0 | 0.0 |
| assigned | spare | 49470.58 | 1192.0 | 112.42 | 279.0 | 36.25 | 0.0 | 0.0 |
| free | spare | 45142.5 | 21.0 | 44.83 | 84.33 | 3.58 | 0.0 | 0.0 |
| assigned | six | 49020.17 | 1229.67 | 181.42 | 315.75 | 37.58 | 0.0 | 0.0 |
| free | six | 45858.67 | 16.25 | 21.0 | 63.58 | 3.33 | 0.0 | 0.0 |
| assigned | sixplus | 48302.58 | 1209.0 | 117.67 | 282.83 | 33.08 | 0.25 | 0.0 |
| free | sixplus | 43855.67 | 23.75 | 48.08 | 74.17 | 5.17 | 0.0 | 0.0 |

Ever counts slots with positive depletion at a close. Days sum such closes. Long requires seven in a row. DailyLong also requires intake every day. End is positive on day 365. Stable ends with at least seven clear closes after depletion. Overlap requires positive depletion and poor_7d together. From the next day, count any ration or base-price funds, a return to zero, one or two completed private jobs. Escape requires clear and nonpoor for the final seven days after overlap. PaidEscape additionally completed a later contract. Unmet is in kcal.

| Layout | Arm | Ever | Days | Long | DailyLong | End | Stable | Overlap | Access | Return | DoneAfter | TwiceAfter | Escape | PaidEscape | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 32 | 1011 | 9 | 9 | 2 | 22 | 9 | 9 | 9 | 0 | 0 | 5 | 0 | 1353777 |
| assigned | single | 35 | 944 | 8 | 8 | 7 | 23 | 13 | 12 | 12 | 0 | 0 | 6 | 0 | 1394862 |
| free | control | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |
| free | single | 152 | 27699 | 150 | 105 | 146 | 1 | 149 | 148 | 112 | 21 | 13 | 1 | 0 | 6420519 |
| assigned | bare | 35 | 1250 | 7 | 7 | 4 | 27 | 11 | 11 | 10 | 0 | 0 | 5 | 0 | 1420046 |
| free | bare | 142 | 27281 | 139 | 103 | 132 | 2 | 141 | 139 | 106 | 3 | 1 | 0 | 0 | 6139225 |
| assigned | spare | 34 | 1026 | 8 | 8 | 2 | 23 | 10 | 10 | 10 | 0 | 0 | 7 | 0 | 1384691 |
| free | spare | 152 | 29274 | 149 | 108 | 135 | 9 | 150 | 150 | 125 | 15 | 10 | 4 | 0 | 6431498 |
| assigned | six | 36 | 1156 | 9 | 9 | 5 | 24 | 13 | 13 | 12 | 0 | 0 | 6 | 0 | 1414582 |
| free | six | 144 | 26210 | 142 | 102 | 117 | 16 | 141 | 141 | 107 | 18 | 13 | 5 | 2 | 6266369 |
| assigned | sixplus | 36 | 1077 | 9 | 9 | 4 | 28 | 13 | 13 | 12 | 0 | 0 | 6 | 0 | 1413823 |
| free | sixplus | 149 | 28307 | 145 | 114 | 128 | 15 | 146 | 145 | 109 | 8 | 3 | 6 | 0 | 6835878 |

Matched residents. Count worsening and improving hunger, entrants and exits at 365 critical hours, increases of 365 hours, long spells, ending depleted and repeat work.

| Trial | Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| single | assigned | 95 | 77 | 0 | 0 | 0 | 2 | 3 | 5 | 0 | 0 | 0 |
| single | free | 120 | 60 | 9 | 0 | 1 | 19 | 7 | 34 | 9 | 19 | 3 |
| bare | assigned | 97 | 71 | 0 | 0 | 0 | 2 | 4 | 3 | 1 | 0 | 0 |
| bare | free | 115 | 65 | 10 | 1 | 0 | 7 | 6 | 20 | 9 | 1 | 3 |
| spare | assigned | 103 | 69 | 0 | 0 | 0 | 1 | 2 | 1 | 1 | 0 | 0 |
| spare | free | 125 | 54 | 9 | 1 | 2 | 15 | 4 | 29 | 15 | 13 | 3 |
| six | assigned | 105 | 67 | 0 | 0 | 0 | 3 | 3 | 4 | 1 | 0 | 1 |
| six | free | 106 | 74 | 3 | 2 | 0 | 8 | 4 | 17 | 21 | 16 | 4 |
| sixplus | assigned | 105 | 67 | 0 | 0 | 0 | 2 | 2 | 3 | 1 | 0 | 1 |
| sixplus | free | 118 | 62 | 5 | 0 | 1 | 13 | 6 | 20 | 13 | 7 | 4 |

Matched cohorts fixed by whether poor_7d ever triggered in control. Pay includes work, shifts and private coin wages. Sales sum shop, goods and peer receipts.

| Layout | Cohort | N | Arm | Days | Long | End | Poor-days | Hunger-h | Work-h | Pay | Sales | Meals | Jobs | Repeat |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | poor in control | 92 | control | 537 | 5 | 1 | 3045 | 2460.58 | 153491.83 | 10323 | 339382 | 11479 | 7 | 1 |
| assigned | poor in control | 92 | single | 467 | 4 | 3 | 3754 | 3262.33 | 154816.92 | 10184 | 326064 | 10836 | 7 | 1 |
| assigned | others | 88 | control | 474 | 4 | 1 | 0 | 558.0 | 194086.0 | 191496 | 496029 | 11735 | 6 | 1 |
| assigned | others | 88 | single | 477 | 4 | 4 | 66 | 434.08 | 193805.33 | 191037 | 503903 | 11117 | 6 | 1 |
| free | poor in control | 177 | control | 25529 | 135 | 118 | 23876 | 20680.25 | 287447.17 | 94 | 350525 | 6352 | 15 | 5 |
| free | poor in control | 177 | single | 27221 | 147 | 143 | 26418 | 27352.58 | 285342.67 | 492 | 318824 | 5691 | 77 | 21 |
| free | others | 3 | control | 892 | 3 | 3 | 0 | 7.08 | 2350.17 | 0 | 21244 | 87 | 0 | 0 |
| free | others | 3 | single | 478 | 3 | 3 | 170 | 56.75 | 4094.17 | 0 | 22083 | 39 | 0 | 0 |
| assigned | poor in control | 92 | bare | 645 | 4 | 3 | 3402 | 3224.58 | 154305.83 | 10121 | 335918 | 11220 | 7 | 1 |
| assigned | others | 88 | bare | 605 | 3 | 1 | 73 | 594.33 | 194145.83 | 191752 | 493381 | 11658 | 6 | 1 |
| free | poor in control | 177 | bare | 26544 | 136 | 130 | 25195 | 23927.75 | 287286.92 | 92 | 338104 | 6224 | 15 | 3 |
| free | others | 3 | bare | 737 | 3 | 2 | 50 | 46.08 | 2675.08 | 0 | 22585 | 77 | 0 | 0 |
| assigned | poor in control | 92 | spare | 511 | 3 | 2 | 3572 | 3283.83 | 153764.92 | 10408 | 333462 | 11054 | 7 | 1 |
| assigned | others | 88 | spare | 515 | 5 | 0 | 63 | 666.17 | 194935.83 | 191208 | 495539 | 11032 | 6 | 1 |
| free | poor in control | 177 | spare | 28644 | 146 | 132 | 26819 | 26782.08 | 286684.83 | 273 | 314296 | 5521 | 45 | 15 |
| free | others | 3 | spare | 630 | 3 | 3 | 90 | 29.75 | 2725.42 | 0 | 21897 | 48 | 0 | 0 |
| assigned | poor in control | 92 | six | 533 | 5 | 2 | 3701 | 3454.67 | 152688.75 | 10464 | 328867 | 10845 | 7 | 1 |
| assigned | others | 88 | six | 623 | 4 | 3 | 113 | 650.42 | 195453.67 | 191040 | 487374 | 11245 | 5 | 0 |
| free | poor in control | 177 | six | 25567 | 139 | 115 | 24895 | 22949.92 | 286349.75 | 388 | 344252 | 6506 | 62 | 17 |
| free | others | 3 | six | 643 | 3 | 2 | 101 | 68.08 | 3220.33 | 0 | 21064 | 57 | 0 | 0 |
| assigned | poor in control | 92 | sixplus | 507 | 6 | 2 | 4155 | 4050.83 | 153371.25 | 10072 | 327177 | 10288 | 7 | 1 |
| assigned | others | 88 | sixplus | 570 | 3 | 2 | 119 | 604.17 | 195364.08 | 191260 | 492436 | 10888 | 5 | 0 |
| free | poor in control | 177 | sixplus | 27472 | 142 | 125 | 25689 | 25787.83 | 286360.92 | 158 | 322920 | 5512 | 26 | 8 |
| free | others | 3 | sixplus | 835 | 3 | 3 | 86 | 231.0 | 2669.67 | 0 | 20978 | 42 | 0 | 0 |

Largest annual increases and watch case. Control / trial.

| Trial | Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| single | assigned | hunger | 41/4 | 27.08 / 235.67 | 24 / 265 | 8 / 84 | 6 / 46 | 3464.58 / 3703.83 | 0 / 0 | 3519 / 901 | 83 / 29 | 1251.48 / 1231.43 | 24905.52 / 98035.07 |
| single | assigned | days | 41/4 | 27.08 / 235.67 | 24 / 265 | 8 / 84 | 6 / 46 | 3464.58 / 3703.83 | 0 / 0 | 3519 / 901 | 83 / 29 | 1251.48 / 1231.43 | 24905.52 / 98035.07 |
| single | assigned | unmet | 41/4 | 27.08 / 235.67 | 24 / 265 | 8 / 84 | 6 / 46 | 3464.58 / 3703.83 | 0 / 0 | 3519 / 901 | 83 / 29 | 1251.48 / 1231.43 | 24905.52 / 98035.07 |
| single | assigned | watch | 103/28 | 3.75 / 0.0 | 3 / 2 | 1 / 1 | 0 / 0 | 725.83 / 814.67 | 3463 / 3332 | 683 / 1498 | 109 / 165 | 844.0 / 869.0 | 2816.77 / 1911.15 |
| single | free | hunger | 1/26 | 333.75 / 715.5 | 298 / 323 | 153 / 323 | 75 / 53 | 846.83 / 980.75 | 0 / 0 | 10918 / 10379 | 0 / 0 | 772.78 / 733.72 | 128466.99 / 192645.92 |
| single | free | days | 41/18 | 200.42 / 131.33 | 103 / 274 | 34 / 154 | 195 / 94 | 1917.92 / 2223.08 | 0 / 0 | 1890 / 2283 | 15 / 41 | 1038.0 / 1067.73 | 20862.37 / 46814.26 |
| single | free | unmet | 41/10 | 8.17 / 1.25 | 325 / 341 | 325 / 341 | 90 / 20 | 1024.83 / 966.67 | 0 / 0 | 475 / 217 | 54 / 0 | 895.0 / 750.0 | 136401.15 / 252302.36 |
| single | free | watch | 103/28 | 26.25 / 35.67 | 337 / 337 | 337 / 337 | 171 / 123 | 1007.67 / 931.25 | 0 / 0 | 338 / 109 | 52 / 4 | 866.0 / 841.05 | 122548.52 / 130429.47 |
| bare | assigned | hunger | 73/26 | 63.58 / 247.33 | 0 / 0 | 0 / 0 | 73 / 94 | 1522.75 / 1474.92 | 0 / 0 | 2931 / 1873 | 86 / 48 | 1127.98 / 1048.96 | 0.0 / 0.0 |
| bare | assigned | days | 41/0 | 0.08 / 39.25 | 30 / 207 | 2 / 59 | 0 / 24 | 3278.42 / 3688.33 | 0 / 0 | 6784 / 4415 | 174 / 134 | 1156.0 / 1212.46 | 87096.2 / 102307.91 |
| bare | assigned | unmet | 73/0 | 35.92 / 153.0 | 0 / 99 | 0 / 25 | 0 / 5 | 3659.08 / 3730.92 | 0 / 0 | 4621 / 3732 | 60 / 39 | 1409.88 / 1258.17 | 0.0 / 56910.55 |
| bare | assigned | watch | 103/28 | 3.75 / 6.33 | 3 / 3 | 1 / 3 | 0 / 0 | 725.83 / 763.17 | 3463 / 3394 | 683 / 846 | 109 / 110 | 844.0 / 855.0 | 2816.77 / 2991.75 |
| bare | free | hunger | 102/22 | 239.08 / 418.08 | 0 / 0 | 0 / 0 | 216 / 254 | 1843.67 / 1823.67 | 0 / 0 | 1850 / 1525 | 17 / 13 | 1051.99 / 1011.93 | 0.0 / 0.0 |
| bare | free | days | 102/9 | 94.83 / 133.33 | 51 / 218 | 32 / 73 | 109 / 232 | 1409.67 / 1281.33 | 0 / 0 | 2103 / 1225 | 36 / 12 | 926.54 / 878.71 | 4477.76 / 28041.0 |
| bare | free | unmet | 41/11 | 7.92 / 0.42 | 270 / 294 | 170 / 164 | 93 / 11 | 1334.83 / 1051.25 | 0 / 0 | 688 / 241 | 98 / 3 | 1054.0 / 898.0 | 34952.49 / 108883.63 |
| bare | free | watch | 103/28 | 26.25 / 40.5 | 337 / 338 | 337 / 338 | 171 / 156 | 1007.67 / 1049.83 | 0 / 0 | 338 / 241 | 52 / 27 | 866.0 / 867.0 | 122548.52 / 134686.53 |
| spare | assigned | hunger | 41/27 | 11.25 / 247.75 | 0 / 0 | 0 / 0 | 17 / 64 | 1657.92 / 1557.58 | 7 / 7 | 3472 / 2556 | 218 / 127 | 1108.87 / 983.0 | 0.0 / 0.0 |
| spare | assigned | days | 41/4 | 27.08 / 160.83 | 24 / 233 | 8 / 130 | 6 / 61 | 3464.58 / 3763.75 | 0 / 0 | 3519 / 848 | 83 / 18 | 1251.48 / 1246.0 | 24905.52 / 101670.69 |
| spare | assigned | unmet | 41/4 | 27.08 / 160.83 | 24 / 233 | 8 / 130 | 6 / 61 | 3464.58 / 3763.75 | 0 / 0 | 3519 / 848 | 83 / 18 | 1251.48 / 1246.0 | 24905.52 / 101670.69 |
| spare | assigned | watch | 103/28 | 3.75 / 0.83 | 3 / 5 | 1 / 1 | 0 / 0 | 725.83 / 674.08 | 3463 / 3430 | 683 / 261 | 109 / 48 | 844.0 / 850.23 | 2816.77 / 3991.79 |
| spare | free | hunger | 102/22 | 239.08 / 699.42 | 0 / 29 | 0 / 29 | 216 / 241 | 1843.67 / 1733.17 | 0 / 0 | 1850 / 1319 | 17 / 6 | 1051.99 / 987.47 | 0.0 / 6567.51 |
| spare | free | days | 103/14 | 114.25 / 103.92 | 0 / 175 | 0 / 120 | 107 / 80 | 1801.67 / 2139.17 | 0 / 24 | 1670 / 1890 | 21 / 37 | 1036.0 / 1045.48 | 0.0 / 30241.8 |
| spare | free | unmet | 73/19 | 96.25 / 268.42 | 204 / 247 | 144 / 175 | 22 / 61 | 878.25 / 899.08 | 0 / 0 | 10528 / 9839 | 0 / 0 | 840.26 / 813.94 | 33992.94 / 81745.92 |
| spare | free | watch | 103/28 | 26.25 / 89.25 | 337 / 309 | 337 / 309 | 171 / 157 | 1007.67 / 1056.58 | 0 / 12 | 338 / 333 | 52 / 31 | 866.0 / 873.0 | 122548.52 / 131951.82 |
| six | assigned | hunger | 41/4 | 27.08 / 241.92 | 24 / 283 | 8 / 157 | 6 / 87 | 3464.58 / 3748.08 | 0 / 0 | 3519 / 1000 | 83 / 19 | 1251.48 / 1237.0 | 24905.52 / 108910.88 |
| six | assigned | days | 41/4 | 27.08 / 241.92 | 24 / 283 | 8 / 157 | 6 / 87 | 3464.58 / 3748.08 | 0 / 0 | 3519 / 1000 | 83 / 19 | 1251.48 / 1237.0 | 24905.52 / 108910.88 |
| six | assigned | unmet | 41/4 | 27.08 / 241.92 | 24 / 283 | 8 / 157 | 6 / 87 | 3464.58 / 3748.08 | 0 / 0 | 3519 / 1000 | 83 / 19 | 1251.48 / 1237.0 | 24905.52 / 108910.88 |
| six | assigned | watch | 103/28 | 3.75 / 0.58 | 3 / 2 | 1 / 1 | 0 / 0 | 725.83 / 725.5 | 3463 / 3311 | 683 / 1277 | 109 / 189 | 844.0 / 834.0 | 2816.77 / 2186.87 |
| six | free | hunger | 1/26 | 333.75 / 654.42 | 298 / 314 | 153 / 314 | 75 / 77 | 846.83 / 999.58 | 0 / 0 | 10918 / 10137 | 0 / 0 | 772.78 / 755.16 | 128466.99 / 179422.41 |
| six | free | days | 41/2 | 5.58 / 23.67 | 0 / 229 | 0 / 101 | 128 / 64 | 1834.17 / 2049.08 | 0 / 0 | 2422 / 2411 | 18 / 30 | 1014.08 / 1011.72 | 0.0 / 36164.78 |
| six | free | unmet | 41/11 | 7.92 / 3.25 | 270 / 308 | 170 / 303 | 93 / 1 | 1334.83 / 1007.0 | 0 / 0 | 688 / 125 | 98 / 1 | 1054.0 / 798.0 | 34952.49 / 179323.21 |
| six | free | watch | 103/28 | 26.25 / 17.75 | 337 / 328 | 337 / 328 | 171 / 167 | 1007.67 / 1042.83 | 0 / 25 | 338 / 263 | 52 / 32 | 866.0 / 864.0 | 122548.52 / 131170.43 |
| sixplus | assigned | hunger | 41/4 | 27.08 / 240.0 | 24 / 273 | 8 / 97 | 6 / 68 | 3464.58 / 3704.0 | 0 / 0 | 3519 / 913 | 83 / 31 | 1251.48 / 1228.94 | 24905.52 / 101397.34 |
| sixplus | assigned | days | 41/4 | 27.08 / 240.0 | 24 / 273 | 8 / 97 | 6 / 68 | 3464.58 / 3704.0 | 0 / 0 | 3519 / 913 | 83 / 31 | 1251.48 / 1228.94 | 24905.52 / 101397.34 |
| sixplus | assigned | unmet | 41/4 | 27.08 / 240.0 | 24 / 273 | 8 / 97 | 6 / 68 | 3464.58 / 3704.0 | 0 / 0 | 3519 / 913 | 83 / 31 | 1251.48 / 1228.94 | 24905.52 / 101397.34 |
| sixplus | assigned | watch | 103/28 | 3.75 / 0.17 | 3 / 0 | 1 / 0 | 0 / 0 | 725.83 / 694.25 | 3463 / 3534 | 683 / 728 | 109 / 105 | 844.0 / 837.0 | 2816.77 / 1957.56 |
| sixplus | free | hunger | 73/19 | 96.25 / 741.5 | 204 / 120 | 144 / 65 | 22 / 34 | 878.25 / 1255.33 | 0 / 0 | 10528 / 10830 | 0 / 0 | 840.26 / 809.22 | 33992.94 / 125840.07 |
| sixplus | free | days | 41/2 | 5.58 / 26.58 | 0 / 197 | 0 / 84 | 128 / 158 | 1834.17 / 1887.33 | 0 / 0 | 2422 / 2346 | 18 / 16 | 1014.08 / 991.54 | 0.0 / 30584.25 |
| sixplus | free | unmet | 41/10 | 8.17 / 3.67 | 325 / 328 | 325 / 328 | 90 / 3 | 1024.83 / 975.83 | 0 / 0 | 475 / 132 | 54 / 4 | 895.0 / 684.0 | 136401.15 / 266646.6 |
| sixplus | free | watch | 103/28 | 26.25 / 77.67 | 337 / 316 | 337 / 316 | 171 / 194 | 1007.67 / 1063.5 | 0 / 0 | 338 / 170 | 52 / 5 | 866.0 / 867.59 | 122548.52 / 123444.27 |

Critical food hours and ever depleted at days 7 / 30 / 365. First marks the first changed daily world row.

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | control | 5.33 / 9.25 / 334.33 | 0 / 0 / 7 | 1 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 6.44 | 4403 | – | hunger |
| assigned | 1 | single | 0.83 / 21.67 / 410.5 | 0 / 1 / 6 | 0 | 2 | 4.92 | 0.686 | 57930 | 44148 | 11193 | 6.42 | 3902 | 1 | hunger |
| assigned | 41 | control | 1.0 / 51.17 / 590.58 | 0 / 1 / 4 | 2 | 0 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 6.29 | 3373 | – | poverty |
| assigned | 41 | single | 0.67 / 52.5 / 1155.5 | 0 / 0 / 6 | 3 | 2 | 9.29 | 0.719 | 58149 | 43047 | 11117 | 6.33 | 3142 | 2 | poverty |
| assigned | 73 | control | 0.33 / 84.17 / 620.08 | 0 / 1 / 6 | 2 | 0 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 6.38 | 4015 | – | poverty |
| assigned | 73 | single | 0.58 / 30.83 / 457.67 | 0 / 1 / 6 | 1 | 1 | 5.83 | 0.716 | 57775 | 42646 | 10645 | 6.3 | 3671 | 2 | poverty |
| assigned | 101 | control | 2.58 / 23.5 / 746.75 | 0 / 1 / 5 | 2 | 0 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 6.11 | 4216 | – | hunger |
| assigned | 101 | single | 3.58 / 13.17 / 709.92 | 0 / 0 / 4 | 2 | 0 | 5.72 | 0.702 | 58620 | 44452 | 11572 | 6.21 | 4150 | 3 | poverty hunger |
| assigned | 102 | control | 0.0 / 5.75 / 322.17 | 0 / 1 / 3 | 1 | 0 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 6.52 | 4099 | – | hunger |
| assigned | 102 | single | 0.33 / 46.25 / 597.83 | 0 / 1 / 4 | 1 | 1 | 3.74 | 0.684 | 57877 | 42775 | 10310 | 6.54 | 4022 | 3 | pass |
| assigned | 103 | control | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | – | hunger |
| assigned | 103 | single | 0.0 / 14.0 / 365.0 | 0 / 1 / 9 | 1 | 1 | 5.4 | 0.67 | 58272 | 43322 | 11088 | 6.23 | 3066 | 3 | poverty hunger |
| free | 1 | control | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | – | poverty hunger |
| free | 1 | single | 0.17 / 1.17 / 4266.67 | 0 / 0 / 28 | 28 | 27 | 41.69 | 0.675 | 47528 | 41530 | 12407 | 6.5 | 920 | 4 | poverty hunger |
| free | 41 | control | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | – | poverty inequality hunger |
| free | 41 | single | 0.58 / 106.0 / 2736.25 | 0 / 3 / 27 | 27 | 27 | 34.44 | 0.832 | 47231 | 40752 | 11627 | 6.66 | 841 | 3 | poverty inequality hunger |
| free | 73 | control | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | – | poverty inequality hunger |
| free | 73 | single | 0.75 / 27.25 / 4800.83 | 0 / 0 / 26 | 26 | 25 | 40.96 | 0.804 | 48704 | 39116 | 10045 | 6.83 | 1029 | 6 | poverty inequality hunger |
| free | 101 | control | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | – | poverty hunger |
| free | 101 | single | 0.08 / 8.33 / 6911.58 | 0 / 1 / 20 | 20 | 19 | 44.05 | 0.721 | 48930 | 39288 | 9520 | 6.55 | 990 | 4 | poverty hunger |
| free | 102 | control | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | – | poverty inequality hunger |
| free | 102 | single | 0.17 / 21.25 / 6008.42 | 0 / 0 / 25 | 24 | 23 | 41.01 | 0.784 | 49169 | 39821 | 10427 | 6.6 | 941 | 4 | poverty inequality hunger |
| free | 103 | control | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | – | poverty inequality hunger |
| free | 103 | single | 1.42 / 2.92 / 2685.58 | 0 / 1 / 26 | 25 | 25 | 40.66 | 0.615 | 47875 | 40379 | 10948 | 6.37 | 1009 | 4 | poverty hunger |
| assigned | 1 | bare | 1.42 / 25.75 / 398.58 | 0 / 0 / 5 | 1 | 2 | 4.68 | 0.658 | 57712 | 44346 | 11436 | 6.43 | 4154 | 2 | hunger |
| assigned | 41 | bare | 1.0 / 137.75 / 718.75 | 0 / 1 / 6 | 3 | 1 | 7.61 | 0.716 | 58212 | 42261 | 10017 | 6.35 | 3479 | 9 | poverty |
| assigned | 73 | bare | 0.33 / 64.58 / 876.42 | 0 / 0 / 7 | 1 | 0 | 7.55 | 0.715 | 58135 | 42573 | 10678 | 6.32 | 3631 | 19 | poverty |
| assigned | 101 | bare | 2.58 / 45.0 / 895.42 | 0 / 0 / 5 | 1 | 1 | 4.26 | 0.676 | 58548 | 44964 | 12139 | 6.13 | 4364 | 15 | hunger |
| assigned | 102 | bare | 0.0 / 3.33 / 518.58 | 0 / 1 / 3 | 1 | 0 | 3.64 | 0.662 | 57826 | 42539 | 10262 | 6.52 | 4171 | 11 | hunger |
| assigned | 103 | bare | 0.33 / 23.33 / 411.17 | 0 / 1 / 9 | 0 | 0 | 4.0 | 0.647 | 58019 | 43333 | 11115 | 6.22 | 3079 | 69 | pass |
| free | 1 | bare | 0.17 / 20.25 / 3570.08 | 0 / 1 / 28 | 27 | 27 | 41.11 | 0.731 | 47865 | 40916 | 11370 | 6.54 | 1071 | 34 | poverty hunger |
| free | 41 | bare | 0.08 / 86.5 / 2666.25 | 0 / 3 / 26 | 26 | 24 | 35.1 | 0.867 | 47359 | 40626 | 11299 | 6.75 | 926 | 18 | poverty inequality hunger |
| free | 73 | bare | 0.33 / 40.42 / 3233.75 | 0 / 1 / 20 | 20 | 16 | 34.9 | 0.792 | 48793 | 39441 | 9833 | 6.82 | 1123 | 26 | poverty inequality hunger |
| free | 101 | bare | 0.08 / 5.67 / 6149.92 | 0 / 0 / 20 | 19 | 19 | 40.32 | 0.706 | 49053 | 39611 | 9558 | 6.55 | 1089 | 24 | poverty hunger |
| free | 102 | bare | 0.08 / 29.67 / 5283.25 | 0 / 1 / 20 | 19 | 20 | 37.14 | 0.77 | 48944 | 39485 | 10020 | 6.66 | 1044 | 16 | poverty inequality hunger |
| free | 103 | bare | 1.33 / 18.5 / 3070.58 | 0 / 2 / 28 | 28 | 26 | 41.97 | 0.799 | 47950 | 40473 | 11723 | 6.59 | 1048 | 23 | poverty inequality hunger |
| assigned | 1 | spare | 0.67 / 27.0 / 436.42 | 0 / 0 / 5 | 2 | 1 | 4.5 | 0.67 | 57892 | 44336 | 11475 | 6.48 | 4024 | 2 | pass |
| assigned | 41 | spare | 1.67 / 64.83 / 865.83 | 0 / 1 / 6 | 1 | 1 | 7.52 | 0.715 | 58126 | 42711 | 10725 | 6.31 | 3302 | 2 | poverty |
| assigned | 73 | spare | 0.33 / 68.17 / 577.5 | 0 / 0 / 7 | 1 | 0 | 6.79 | 0.72 | 58129 | 42676 | 10086 | 6.35 | 3762 | 6 | poverty |
| assigned | 101 | spare | 2.58 / 35.25 / 1175.75 | 0 / 0 / 4 | 2 | 0 | 6.6 | 0.685 | 58673 | 44933 | 11929 | 6.11 | 4310 | 3 | poverty hunger |
| assigned | 102 | spare | 0.0 / 13.42 / 613.25 | 0 / 1 / 5 | 1 | 0 | 3.42 | 0.665 | 57571 | 42789 | 10651 | 6.45 | 3666 | 3 | hunger |
| assigned | 103 | spare | 0.25 / 6.67 / 281.25 | 0 / 1 / 7 | 1 | 0 | 4.37 | 0.659 | 58310 | 43060 | 10862 | 6.21 | 3022 | 3 | hunger |
| free | 1 | spare | 0.17 / 1.5 / 3699.08 | 0 / 1 / 28 | 28 | 27 | 41.62 | 0.715 | 47961 | 41360 | 11849 | 6.39 | 903 | 10 | poverty hunger |
| free | 41 | spare | 0.08 / 68.83 / 3625.67 | 0 / 1 / 29 | 29 | 28 | 42.53 | 0.879 | 47301 | 40618 | 11707 | 6.66 | 840 | 7 | poverty inequality hunger |
| free | 73 | spare | 0.33 / 52.5 / 2924.92 | 0 / 2 / 21 | 21 | 17 | 33.44 | 0.821 | 48652 | 39498 | 9949 | 6.78 | 909 | 10 | poverty inequality hunger |
| free | 101 | spare | 0.08 / 17.83 / 6976.42 | 0 / 0 / 22 | 21 | 17 | 43.74 | 0.717 | 48998 | 39702 | 9954 | 6.53 | 996 | 4 | poverty hunger |
| free | 102 | spare | 0.58 / 13.58 / 6533.17 | 0 / 0 / 22 | 20 | 22 | 41.02 | 0.808 | 49172 | 39337 | 10032 | 6.67 | 966 | 6 | poverty inequality hunger |
| free | 103 | spare | 1.33 / 6.67 / 3052.58 | 0 / 1 / 30 | 30 | 24 | 43.39 | 0.673 | 47326 | 40830 | 12089 | 6.47 | 955 | 7 | poverty hunger |
| assigned | 1 | six | 2.0 / 43.08 / 651.42 | 0 / 1 / 8 | 2 | 1 | 5.49 | 0.663 | 57706 | 43828 | 10994 | 6.44 | 3814 | 1 | poverty hunger |
| assigned | 41 | six | 0.75 / 105.58 / 995.08 | 0 / 1 / 7 | 2 | 2 | 8.71 | 0.71 | 58147 | 42556 | 10498 | 6.3 | 3368 | 1 | poverty |
| assigned | 73 | six | 0.25 / 43.58 / 426.75 | 0 / 0 / 3 | 0 | 0 | 6.89 | 0.696 | 57782 | 42333 | 10410 | 6.24 | 3754 | 1 | poverty |
| assigned | 101 | six | 8.92 / 47.25 / 984.08 | 0 / 0 / 5 | 2 | 0 | 5.2 | 0.677 | 58514 | 44510 | 11662 | 6.11 | 3994 | 1 | poverty hunger |
| assigned | 102 | six | 0.33 / 43.92 / 568.25 | 0 / 1 / 3 | 1 | 1 | 4.02 | 0.657 | 57740 | 42513 | 10160 | 6.41 | 3971 | 1 | hunger |
| assigned | 103 | six | 5.83 / 16.17 / 479.5 | 0 / 0 / 10 | 2 | 1 | 4.52 | 0.635 | 58254 | 43983 | 12179 | 6.08 | 3189 | 1 | hunger |
| free | 1 | six | 0.75 / 17.67 / 3974.5 | 0 / 0 / 28 | 28 | 21 | 42.91 | 0.738 | 47779 | 41183 | 11629 | 6.39 | 1040 | 3 | poverty hunger |
| free | 41 | six | 0.08 / 89.83 / 3110.42 | 0 / 1 / 28 | 28 | 28 | 34.5 | 0.86 | 47545 | 40282 | 11347 | 6.71 | 1015 | 3 | poverty inequality hunger |
| free | 73 | six | 0.5 / 14.08 / 2534.83 | 0 / 0 / 16 | 15 | 11 | 29.32 | 0.799 | 48852 | 39292 | 9420 | 6.8 | 1119 | 4 | poverty inequality hunger |
| free | 101 | six | 0.08 / 7.75 / 6053.75 | 0 / 0 / 23 | 23 | 21 | 39.5 | 0.73 | 48948 | 39620 | 9305 | 6.56 | 1151 | 4 | poverty hunger |
| free | 102 | six | 0.0 / 5.08 / 4253.08 | 0 / 0 / 20 | 19 | 16 | 36.89 | 0.769 | 49065 | 39859 | 9820 | 6.61 | 1151 | 3 | poverty inequality hunger |
| free | 103 | six | 2.0 / 11.0 / 3091.42 | 0 / 0 / 29 | 29 | 20 | 45.15 | 0.67 | 47381 | 40652 | 11845 | 6.35 | 1087 | 3 | poverty hunger |
| assigned | 1 | sixplus | 1.67 / 19.42 / 457.58 | 0 / 0 / 7 | 0 | 0 | 4.87 | 0.66 | 57833 | 43873 | 11021 | 6.42 | 3745 | 1 | hunger |
| assigned | 41 | sixplus | 0.25 / 136.33 / 1237.42 | 0 / 2 / 6 | 2 | 2 | 9.77 | 0.723 | 58184 | 42290 | 10166 | 6.29 | 3059 | 1 | poverty hunger |
| assigned | 73 | sixplus | 0.25 / 91.25 / 515.5 | 0 / 1 / 6 | 1 | 0 | 5.88 | 0.718 | 57843 | 42084 | 9726 | 6.29 | 3756 | 1 | poverty |
| assigned | 101 | sixplus | 1.17 / 25.83 / 1323.42 | 0 / 0 / 4 | 3 | 0 | 7.59 | 0.689 | 58670 | 44701 | 11964 | 6.08 | 3913 | 1 | poverty hunger |
| assigned | 102 | sixplus | 0.5 / 6.25 / 605.0 | 0 / 1 / 4 | 2 | 1 | 4.36 | 0.67 | 57907 | 42068 | 9621 | 6.47 | 3877 | 1 | hunger |
| assigned | 103 | sixplus | 0.5 / 15.83 / 516.08 | 0 / 0 / 9 | 1 | 1 | 6.57 | 0.664 | 58298 | 42995 | 10958 | 6.18 | 2826 | 1 | poverty hunger |
| free | 1 | sixplus | 0.17 / 2.08 / 4541.33 | 0 / 0 / 27 | 27 | 25 | 42.26 | 0.704 | 47817 | 40984 | 11692 | 6.43 | 984 | 3 | poverty hunger |
| free | 41 | sixplus | 0.08 / 84.92 / 3779.0 | 0 / 0 / 30 | 30 | 30 | 41.42 | 0.868 | 46743 | 40270 | 11821 | 6.67 | 750 | 3 | poverty inequality hunger |
| free | 73 | sixplus | 0.5 / 14.33 / 5174.67 | 0 / 1 / 26 | 24 | 23 | 39.17 | 0.782 | 48793 | 39147 | 10040 | 6.73 | 985 | 4 | poverty inequality hunger |
| free | 101 | sixplus | 0.42 / 3.33 / 6303.17 | 0 / 1 / 21 | 20 | 17 | 39.11 | 0.718 | 48966 | 39767 | 9776 | 6.5 | 964 | 4 | poverty hunger |
| free | 102 | sixplus | 0.0 / 36.92 / 3221.17 | 0 / 0 / 16 | 16 | 11 | 33.3 | 0.792 | 49018 | 40227 | 10151 | 6.62 | 889 | 3 | poverty inequality hunger |
| free | 103 | sixplus | 1.67 / 10.92 / 2999.5 | 0 / 0 / 29 | 28 | 22 | 40.13 | 0.796 | 47694 | 40772 | 11847 | 6.65 | 982 | 3 | poverty inequality hunger |

All new long and severe cases or hunger increases of at least 365 hours.

| Trial | Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|---|
| single | assigned | 41/0 | 30 / 100 | 2 / 38 | 0.08 / 21.17 | 0 / 13 | 0 / 0 | 174 / 161 |
| single | assigned | 101/3 | 24 / 30 | 4 / 14 | 26.92 / 42.08 | 1 / 8 | 0 / 0 | 42 / 48 |
| single | free | 1/2 | 0 / 30 | 0 / 30 | 110.08 / 135.0 | 105 / 182 | 0 / 0 | 51 / 5 |
| single | free | 1/26 | 298 / 323 | 153 / 323 | 333.75 / 715.5 | 75 / 53 | 0 / 0 | 0 / 0 |
| single | free | 41/2 | 0 / 149 | 0 / 47 | 5.58 / 14.42 | 128 / 151 | 0 / 0 | 18 / 15 |
| single | free | 41/29 | 294 / 283 | 294 / 86 | 310.83 / 377.83 | 235 / 226 | 0 / 0 | 11 / 6 |
| single | free | 73/0 | 0 / 31 | 0 / 31 | 2.83 / 28.0 | 40 / 59 | 0 / 0 | 9 / 31 |
| single | free | 73/3 | 0 / 68 | 0 / 18 | 33.42 / 65.58 | 71 / 130 | 0 / 0 | 6 / 11 |
| single | free | 73/4 | 0 / 20 | 0 / 20 | 0.0 / 49.0 | 31 / 129 | 0 / 0 | 82 / 55 |
| single | free | 73/5 | 0 / 29 | 0 / 20 | 9.92 / 41.5 | 51 / 76 | 0 / 0 | 44 / 50 |
| single | free | 73/6 | 0 / 96 | 0 / 76 | 19.33 / 83.58 | 56 / 77 | 0 / 0 | 54 / 60 |
| single | free | 73/7 | 0 / 9 | 0 / 9 | 56.25 / 125.0 | 77 / 170 | 0 / 0 | 21 / 19 |
| single | free | 73/8 | 0 / 70 | 0 / 39 | 37.25 / 82.42 | 24 / 36 | 0 / 0 | 143 / 166 |
| single | free | 73/19 | 204 / 211 | 144 / 101 | 96.25 / 406.33 | 22 / 17 | 0 / 0 | 0 / 0 |
| single | free | 73/20 | 0 / 106 | 0 / 78 | 74.67 / 102.5 | 52 / 80 | 0 / 0 | 260 / 264 |
| single | free | 73/26 | 0 / 73 | 0 / 64 | 348.92 / 358.92 | 160 / 259 | 0 / 0 | 13 / 4 |
| single | free | 73/28 | 0 / 88 | 0 / 49 | 296.58 / 313.75 | 262 / 146 | 14 / 0 | 6 / 12 |
| single | free | 101/10 | 0 / 0 | 0 / 0 | 349.0 / 366.67 | 234 / 195 | 0 / 0 | 5 / 17 |
| single | free | 101/11 | 4 / 43 | 3 / 43 | 164.42 / 131.58 | 151 / 85 | 0 / 0 | 8 / 51 |
| single | free | 101/19 | 0 / 75 | 0 / 61 | 263.67 / 439.67 | 112 / 167 | 0 / 0 | 18 / 14 |
| single | free | 101/22 | 97 / 84 | 73 / 56 | 237.92 / 442.42 | 150 / 153 | 0 / 0 | 49 / 11 |
| single | free | 102/8 | 0 / 15 | 0 / 15 | 233.92 / 257.08 | 149 / 120 | 0 / 0 | 14 / 25 |
| single | free | 102/19 | 0 / 10 | 0 / 10 | 89.83 / 102.08 | 60 / 53 | 0 / 0 | 20 / 56 |
| single | free | 102/21 | 0 / 32 | 0 / 17 | 202.42 / 290.08 | 116 / 129 | 7 / 0 | 35 / 32 |
| single | free | 102/22 | 0 / 0 | 0 / 0 | 239.08 / 526.5 | 216 / 231 | 0 / 0 | 17 / 10 |
| single | free | 102/23 | 0 / 7 | 0 / 7 | 169.92 / 330.92 | 125 / 165 | 0 / 0 | 51 / 42 |
| single | free | 102/24 | 139 / 151 | 51 / 47 | 233.33 / 447.42 | 135 / 191 | 0 / 0 | 24 / 33 |
| single | free | 102/29 | 93 / 9 | 35 / 9 | 144.25 / 445.17 | 76 / 245 | 0 / 0 | 38 / 13 |
| single | free | 103/6 | 0 / 14 | 0 / 8 | 63.33 / 51.42 | 63 / 72 | 0 / 0 | 0 / 46 |
| bare | assigned | 41/0 | 30 / 207 | 2 / 59 | 0.08 / 39.25 | 0 / 24 | 0 / 0 | 174 / 134 |
| bare | assigned | 73/0 | 0 / 99 | 0 / 25 | 35.92 / 153.0 | 0 / 5 | 0 / 0 | 60 / 39 |
| bare | free | 1/24 | 0 / 32 | 0 / 32 | 282.75 / 297.08 | 123 / 171 | 0 / 0 | 8 / 5 |
| bare | free | 1/26 | 298 / 304 | 153 / 194 | 333.75 / 373.25 | 75 / 52 | 0 / 0 | 0 / 0 |
| bare | free | 41/2 | 0 / 66 | 0 / 22 | 5.58 / 13.33 | 128 / 136 | 0 / 0 | 18 / 23 |
| bare | free | 41/25 | 198 / 147 | 69 / 37 | 283.5 / 394.5 | 226 / 257 | 0 / 0 | 4 / 7 |
| bare | free | 73/6 | 0 / 94 | 0 / 41 | 19.33 / 31.33 | 56 / 60 | 0 / 0 | 54 / 70 |
| bare | free | 73/26 | 0 / 24 | 0 / 14 | 348.92 / 386.08 | 160 / 227 | 0 / 0 | 13 / 7 |
| bare | free | 73/28 | 0 / 49 | 0 / 35 | 296.58 / 147.83 | 262 / 208 | 14 / 0 | 6 / 13 |
| bare | free | 101/10 | 0 / 0 | 0 / 0 | 349.0 / 378.17 | 234 / 180 | 0 / 0 | 5 / 11 |
| bare | free | 101/19 | 0 / 0 | 0 / 0 | 263.67 / 427.58 | 112 / 186 | 0 / 0 | 18 / 13 |
| bare | free | 101/26 | 42 / 109 | 42 / 42 | 287.33 / 442.25 | 180 / 239 | 0 / 0 | 6 / 11 |
| bare | free | 102/21 | 0 / 92 | 0 / 60 | 202.42 / 369.0 | 116 / 192 | 7 / 7 | 35 / 36 |
| bare | free | 102/22 | 0 / 0 | 0 / 0 | 239.08 / 418.08 | 216 / 254 | 0 / 0 | 17 / 13 |
| bare | free | 102/26 | 0 / 0 | 0 / 0 | 231.83 / 368.83 | 163 / 177 | 0 / 0 | 25 / 16 |
| bare | free | 102/27 | 322 / 316 | 189 / 202 | 198.33 / 373.58 | 200 / 213 | 0 / 0 | 31 / 22 |
| bare | free | 103/14 | 0 / 29 | 0 / 29 | 114.25 / 103.75 | 107 / 131 | 0 / 0 | 21 / 24 |
| spare | assigned | 1/2 | 3 / 23 | 2 / 11 | 13.75 / 30.0 | 0 / 2 | 0 / 0 | 48 / 63 |
| spare | free | 1/12 | 0 / 59 | 0 / 48 | 93.58 / 189.83 | 119 / 210 | 0 / 0 | 130 / 92 |
| spare | free | 41/2 | 0 / 131 | 0 / 33 | 5.58 / 21.08 | 128 / 176 | 0 / 0 | 18 / 15 |
| spare | free | 41/8 | 0 / 12 | 0 / 12 | 43.25 / 31.83 | 96 / 79 | 0 / 0 | 26 / 13 |
| spare | free | 41/12 | 0 / 99 | 0 / 26 | 149.42 / 218.58 | 140 / 169 | 0 / 0 | 10 / 11 |
| spare | free | 41/25 | 198 / 190 | 69 / 79 | 283.5 / 529.08 | 226 / 247 | 0 / 0 | 4 / 4 |
| spare | free | 41/29 | 294 / 282 | 294 / 146 | 310.83 / 379.08 | 235 / 218 | 0 / 0 | 11 / 8 |
| spare | free | 73/6 | 0 / 68 | 0 / 30 | 19.33 / 31.33 | 56 / 73 | 0 / 0 | 54 / 31 |
| spare | free | 73/20 | 0 / 55 | 0 / 34 | 74.67 / 62.83 | 52 / 29 | 0 / 0 | 260 / 251 |
| spare | free | 73/26 | 0 / 14 | 0 / 14 | 348.92 / 270.0 | 160 / 206 | 0 / 0 | 13 / 11 |
| spare | free | 73/28 | 0 / 101 | 0 / 82 | 296.58 / 197.58 | 262 / 202 | 14 / 0 | 6 / 16 |
| spare | free | 101/10 | 0 / 0 | 0 / 0 | 349.0 / 397.17 | 234 / 211 | 0 / 0 | 5 / 10 |
| spare | free | 101/11 | 4 / 80 | 3 / 68 | 164.42 / 259.0 | 151 / 121 | 0 / 0 | 8 / 50 |
| spare | free | 101/19 | 0 / 0 | 0 / 0 | 263.67 / 519.5 | 112 / 200 | 0 / 0 | 18 / 16 |
| spare | free | 101/22 | 97 / 37 | 73 / 31 | 237.92 / 443.17 | 150 / 208 | 0 / 12 | 49 / 37 |
| spare | free | 101/29 | 0 / 89 | 0 / 46 | 381.83 / 493.58 | 261 / 149 | 0 / 0 | 13 / 24 |
| spare | free | 102/19 | 0 / 53 | 0 / 26 | 89.83 / 140.08 | 60 / 90 | 0 / 0 | 20 / 37 |
| spare | free | 102/21 | 0 / 0 | 0 / 0 | 202.42 / 370.83 | 116 / 207 | 7 / 0 | 35 / 33 |
| spare | free | 102/22 | 0 / 29 | 0 / 29 | 239.08 / 699.42 | 216 / 241 | 0 / 0 | 17 / 6 |
| spare | free | 102/25 | 245 / 296 | 134 / 137 | 266.67 / 373.17 | 224 / 238 | 0 / 0 | 8 / 3 |
| spare | free | 102/28 | 200 / 229 | 83 / 80 | 264.58 / 672.5 | 188 / 208 | 6 / 0 | 21 / 8 |
| spare | free | 103/5 | 0 / 19 | 0 / 19 | 40.75 / 76.75 | 96 / 125 | 0 / 0 | 38 / 24 |
| spare | free | 103/6 | 0 / 47 | 0 / 13 | 63.33 / 80.58 | 63 / 96 | 0 / 0 | 0 / 0 |
| spare | free | 103/14 | 0 / 175 | 0 / 120 | 114.25 / 103.92 | 107 / 80 | 0 / 24 | 21 / 37 |
| six | assigned | 1/22 | 3 / 50 | 3 / 15 | 5.83 / 100.17 | 4 / 20 | 0 / 0 | 106 / 65 |
| six | assigned | 41/0 | 30 / 81 | 2 / 28 | 0.08 / 7.83 | 0 / 7 | 0 / 0 | 174 / 156 |
| six | assigned | 103/24 | 0 / 18 | 0 / 7 | 52.58 / 162.08 | 65 / 85 | 0 / 0 | 78 / 51 |
| six | free | 1/24 | 0 / 39 | 0 / 22 | 282.75 / 219.75 | 123 / 179 | 0 / 6 | 8 / 11 |
| six | free | 1/26 | 298 / 314 | 153 / 314 | 333.75 / 654.42 | 75 / 77 | 0 / 0 | 0 / 0 |
| six | free | 41/2 | 0 / 229 | 0 / 101 | 5.58 / 23.67 | 128 / 64 | 0 / 0 | 18 / 30 |
| six | free | 41/12 | 0 / 152 | 0 / 53 | 149.42 / 60.17 | 140 / 54 | 0 / 0 | 10 / 41 |
| six | free | 101/11 | 4 / 16 | 3 / 8 | 164.42 / 180.5 | 151 / 123 | 0 / 0 | 8 / 38 |
| six | free | 101/19 | 0 / 31 | 0 / 31 | 263.67 / 447.17 | 112 / 149 | 0 / 0 | 18 / 27 |
| six | free | 101/29 | 0 / 23 | 0 / 14 | 381.83 / 278.42 | 261 / 136 | 0 / 0 | 13 / 38 |
| six | free | 102/22 | 0 / 0 | 0 / 0 | 239.08 / 465.33 | 216 / 187 | 0 / 0 | 17 / 13 |
| six | free | 103/6 | 0 / 19 | 0 / 8 | 63.33 / 59.08 | 63 / 67 | 0 / 0 | 0 / 1 |
| six | free | 103/14 | 0 / 153 | 0 / 53 | 114.25 / 162.92 | 107 / 204 | 0 / 0 | 21 / 27 |
| sixplus | assigned | 101/27 | 10 / 27 | 4 / 7 | 33.67 / 75.42 | 86 / 124 | 0 / 0 | 105 / 79 |
| sixplus | assigned | 102/1 | 32 / 35 | 6 / 14 | 9.0 / 4.17 | 2 / 0 | 0 / 0 | 29 / 18 |
| sixplus | free | 1/26 | 298 / 304 | 153 / 230 | 333.75 / 593.75 | 75 / 78 | 0 / 0 | 0 / 0 |
| sixplus | free | 41/2 | 0 / 197 | 0 / 84 | 5.58 / 26.58 | 128 / 158 | 0 / 0 | 18 / 16 |
| sixplus | free | 41/3 | 0 / 13 | 0 / 13 | 12.42 / 31.58 | 64 / 88 | 0 / 0 | 53 / 60 |
| sixplus | free | 41/8 | 0 / 21 | 0 / 21 | 43.25 / 44.58 | 96 / 161 | 0 / 0 | 26 / 5 |
| sixplus | free | 41/12 | 0 / 10 | 0 / 10 | 149.42 / 104.83 | 140 / 133 | 0 / 0 | 10 / 4 |
| sixplus | free | 41/27 | 169 / 190 | 39 / 46 | 187.83 / 409.5 | 194 / 179 | 0 / 0 | 3 / 6 |
| sixplus | free | 73/4 | 0 / 23 | 0 / 23 | 0.0 / 37.42 | 31 / 101 | 0 / 0 | 82 / 49 |
| sixplus | free | 73/5 | 0 / 51 | 0 / 51 | 9.92 / 55.42 | 51 / 92 | 0 / 0 | 44 / 55 |
| sixplus | free | 73/6 | 0 / 21 | 0 / 21 | 19.33 / 45.08 | 56 / 140 | 0 / 0 | 54 / 46 |
| sixplus | free | 73/8 | 0 / 39 | 0 / 21 | 37.25 / 139.92 | 24 / 77 | 0 / 0 | 143 / 107 |
| sixplus | free | 73/19 | 204 / 120 | 144 / 65 | 96.25 / 741.5 | 22 / 34 | 0 / 0 | 0 / 0 |
| sixplus | free | 73/20 | 0 / 35 | 0 / 18 | 74.67 / 160.0 | 52 / 93 | 0 / 0 | 260 / 215 |
| sixplus | free | 73/26 | 0 / 36 | 0 / 13 | 348.92 / 291.58 | 160 / 252 | 0 / 0 | 13 / 2 |
| sixplus | free | 73/28 | 0 / 110 | 0 / 39 | 296.58 / 290.17 | 262 / 134 | 14 / 0 | 6 / 21 |
| sixplus | free | 101/11 | 4 / 48 | 3 / 38 | 164.42 / 220.67 | 151 / 165 | 0 / 0 | 8 / 8 |
| sixplus | free | 101/19 | 0 / 0 | 0 / 0 | 263.67 / 406.58 | 112 / 185 | 0 / 0 | 18 / 18 |
| sixplus | free | 101/26 | 42 / 63 | 42 / 27 | 287.33 / 424.17 | 180 / 267 | 0 / 0 | 6 / 12 |
| sixplus | free | 103/14 | 0 / 167 | 0 / 90 | 114.25 / 65.08 | 107 / 67 | 0 / 0 | 21 / 108 |
