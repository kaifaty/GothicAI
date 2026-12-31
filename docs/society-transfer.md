# Village transfer decision (#3131)

**Keep #2644 blocked.** All twelve v9 villages produced more than
115% of consumption, retained a positive treasury, paid wages without
a miss and stayed below 5% critical hunger over the year. Eleven failed
the closing trend. The twelfth, assigned 73, failed poverty. The
closed control also passed zero years. Keep the cumulative capabilities
in Society Lab. No new rule qualifies for transfer.

## Frozen candidate and stopping rule

Before running, freeze `c2c23d50382f9a828a9a71b8a2adbb4225d8a119`
with unchanged simulation sources since `acae275e3b9f`. We expected
less hunger than #3038 and v1 but no annual pass because of late hunger
and persistent poverty. A reversal or any pass would contradict that
prediction. Stop on accounting or replay failure. Require every known
world to pass before testing persistence and generalization.

Use [the v9 decision and commands](society-rollup.md#decision-for-3131)
for current and closed. Run strict Teacher, 30 residents, world v3,
config v1, seeds 1, 41, 73, 101, 102 and 103 in each layout. The four
input files in [#3038 order](society-sim.md#annual-transfer-decision-3038)
reproduced both published SHA-256 digests in each matched comparison.
The 101 new annual runs cover 12 current, 24 original pairs by mode
and layout, 36 cooking, solo and municipal comparisons, 12 helper
reward variants and 17 annual sweep cases.
The fresh twelve current directories matched #3168 byte for byte.
Reuse the matched #3168 reference, v1 and closed journals. Recheck
resident and treasury flows, shared money, private escrow and external
cash using [weekly cash](../scripts/society_weekly_cash.py). The runner
checks food, goods, orders and duty accounting. No ledger failure.

Run only the annual stage. The [#2931 protocol](society-sim.md#matched-village-stability-2931)
excludes failing scenarios from independent validation. No evidence of
tuning on 701, 709 or 719 appeared in the village reports or Society Lab
scripts. The runner restricts selection to the known seeds. No independent
world was generated or inspected. Skip five years and the ten-year
boundary run on 41. No training or testing in Khorinis.

## Annual gates by world

Apply [score](../scripts/society_viability_sweep.py) to world rows
for days 1–365. Require positive consumption, gross supply ≥115% of
consumption, daily treasury above zero, no missed wages, poverty ≤5%
of resident-days, mean daily Gini ≤0.75, critical hunger ≤5% of
resident-time and no increase from first to last 30 days. Hunger
failures below are entirely due to that last condition. Early cuts
are descriptive. The minimum treasury excludes the opening balance.

| Layout | Seed | Gross % | Min treasury | Missed | Poor % | Gini | Hunger % | Opening / closing h | Failed |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 137.67 | 10001 | 0 | 4.6 | 0.6619 | 0.15 | 8.5 / 49.25 | hunger |
| assigned | 41 | 134.62 | 10000 | 0 | 8.12 | 0.721 | 0.35 | 73.67 / 107.92 | poverty hunger |
| assigned | 73 | 137.37 | 10001 | 0 | 8.21 | 0.7016 | 0.22 | 48.5 / 25.83 | poverty |
| assigned | 101 | 135.56 | 10000 | 0 | 4.37 | 0.6831 | 0.23 | 25.75 / 56.25 | hunger |
| assigned | 102 | 134.96 | 10000 | 0 | 2.82 | 0.6538 | 0.2 | 1.17 / 63.17 | hunger |
| assigned | 103 | 136.4 | 10000 | 0 | 4.78 | 0.6781 | 0.21 | 28.08 / 29.83 | hunger |
| free | 1 | 134.28 | 10000 | 0 | 37.91 | 0.7334 | 3.25 | 23.92 / 1968.5 | poverty hunger |
| free | 41 | 134.0 | 10000 | 0 | 37.86 | 0.8734 | 2.72 | 80.83 / 885.25 | poverty inequality hunger |
| free | 73 | 130.08 | 10000 | 0 | 34.83 | 0.7756 | 1.98 | 29.5 / 1047.08 | poverty inequality hunger |
| free | 101 | 130.33 | 10000 | 0 | 40.41 | 0.7331 | 3.67 | 8.42 / 2146.42 | poverty hunger |
| free | 102 | 132.32 | 10000 | 0 | 32.55 | 0.7954 | 2.61 | 0.92 / 1658.17 | poverty inequality hunger |
| free | 103 | 134.9 | 10000 | 0 | 34.58 | 0.8206 | 2.23 | 38.0 / 537.92 | poverty inequality hunger |

## Decisions by rule

- **#3126 and #3127.** With the reference day command, compare
  `--hearth cook --pantry control` and `--hearth control --pantry solo`.
  Combining the two in #3149 v1 reduced hunger beyond either alone in
  each layout. Solo alone passed only assigned 102. The combination
  passed only assigned 1. Its opening and closing months went from
  40.08 to 30.25 hours. That pass disappeared in v9 despite lower
  annual hunger. Keep both capabilities in the lab.
- **#3087 and #3109.** Only in assigned, add `--civic-seller 'R_00006#0'`
  to the reference day command with `--access`, then add `--meal-aid`.
  A duty to sell reduced aggregate hunger. Adding aid helped 101/21
  and 41/4 but 41/29 went from 351.58 to 1,633.42 hours despite 108
  aided purchases. The separate `--relief-trial` paid helpers. Alone
  it yielded 4.08 / 1,376.33 / 36,030 hours and with the civic seller
  3.92 / 1,251.83 / 39,801.17 at 7 / 30 / 365 days. Neither passed a
  year. Keep the assigned civic seller with evening service. Exclude
  both subsidies. These historical tests do not combine aid with v9.
- **#3128–#3130 and #3161–#3167.** Follow the
  [per-rule decisions and isolated comparisons](society-rollup.md#village-profile-decisions).
  Keep nearby jobs in both layouts. Assigned retains skilled hours at
  the bid, shelf planning and rotating daily relief without checkout
  aid. Free retains delivery and demand history. No general two-meal
  wage, weekly tenure, subsidized lessons or wider bidding. Experience
  saved 395.08 assigned hours under closure, but all private pay there
  ended on day one. Retaining an expert helps when replacement delays
  a sale. The premium loses its advantage when a
  cheaper replacement can fill the same finite orders.
- **Trade.** Keep weekly spot pickup in assigned and payroll advances
  through the port in free for research. Free private starts after day
  two rose from five under closure to 29, of which 15 finished. The
  last sale abroad fell on days 238–315. No purse refills. Free 73/19
  and 101/27 recovered relative to closure but both remain severe.
  Resident 41/18 newly crossed 365 hours against closure. Do not
  export these rules to the game or substitute an open-ended buyer.

## Matched outcomes

Each arm covers six villages per applicable layout. Work is observed resident
hours, price is mean paid meal price, turnover includes exports.
Gross includes fractional forage. Spoilage counts portions including
two per spoiled lot. The second table gives critical hours by other
need. In seed 1 the first assigned difference from reference was the
opening stock mask (8 to 4). In free, day one bulk fills fell from
eight to three and spoiled cargo from eight lots to seven. The first
difference alone cannot explain the later outcomes.

| Layout | Arm | Critical food h at 7 / 30 / 365 | Poor % | Gini | Work h | Price | Meals | Turnover | Gross | Spoiled | Passes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | reference | 4.08 / 1282.83 / 39049.58 | 8.94 | 0.705 | 350579 | 6.21 | 27788 | 862735 | 258185 | 68033 | 0 |
| assigned | cook | 4.08 / 599.0 / 15016.25 | 9.34 | 0.7 | 349694 | 6.22 | 27987 | 853549 | 262333 | 69111 | 0 |
| assigned | solo | 8.17 / 692.25 / 13795.08 | 8.29 | 0.697 | 350663 | 6.18 | 26695 | 790734 | 264525 | 72433 | 1 |
| assigned | v1 | 8.17 / 484.17 / 8634.17 | 8.14 | 0.699 | 350438 | 6.2 | 26938 | 803622 | 264538 | 71155 | 1 |
| assigned | closed | 7.67 / 178.67 / 4218.92 | 5.41 | 0.644 | 348788 | 6.31 | 22992 | 807270 | 256624 | 66899 | 0 |
| assigned | current | 7.67 / 185.67 / 3578.58 | 5.48 | 0.683 | 348436 | 6.33 | 23566 | 820983 | 258494 | 66908 | 0 |
| assigned | civic | 3.92 / 1286.75 / 36256.67 | 9.23 | 0.711 | 351096 | 6.19 | 29138 | 875122 | 258534 | 67800 | 0 |
| assigned | aid | 3.92 / 1177.17 / 30171.25 | 9.43 | 0.708 | 351121 | 6.2 | 30345 | 884114 | 259261 | 68840 | 0 |
| free | reference | 2.42 / 717.25 / 811012.08 | 65.09 | 0.838 | 301503 | 6.12 | 4197 | 199529 | 157809 | 75366 | 0 |
| free | cook | 2.42 / 161.83 / 134318.25 | 62.71 | 0.809 | 296726 | 6.15 | 4085 | 212318 | 206026 | 52232 | 0 |
| free | solo | 2.42 / 236.58 / 486462.83 | 64.01 | 0.829 | 298662 | 6.18 | 4222 | 193236 | 188744 | 71595 | 0 |
| free | v1 | 2.42 / 107.33 / 112937.92 | 64.04 | 0.8 | 296652 | 6.19 | 4224 | 186583 | 212872 | 55877 | 0 |
| free | closed | 2.08 / 205.25 / 66499.25 | 52.5 | 0.777 | 295323 | 6.55 | 4194 | 269267 | 222852 | 56216 | 0 |
| free | current | 2.08 / 181.58 / 43247.08 | 36.36 | 0.789 | 295015 | 6.65 | 6656 | 378241 | 230196 | 56454 | 0 |

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | reference | 55267.4 | 1045.3 | 122.7 | 215.7 | 15.3 | 0.0 | 0.0 |
| assigned | cook | 47330.0 | 1074.4 | 108.6 | 216.3 | 17.7 | 0.0 | 0.0 |
| assigned | solo | 57473.8 | 1077.8 | 207.9 | 229.8 | 14.1 | 0.0 | 0.0 |
| assigned | v1 | 52989.7 | 1031.0 | 89.1 | 224.9 | 13.9 | 0.0 | 0.0 |
| assigned | closed | 50012.4 | 1090.2 | 152.3 | 257.2 | 23.9 | 0.0 | 0.0 |
| assigned | current | 49513.7 | 1149.3 | 199.6 | 225.4 | 33.3 | 0.0 | 0.0 |
| assigned | civic | 57814.4 | 1005.2 | 92.6 | 201.8 | 9.3 | 0.0 | 0.0 |
| assigned | aid | 58138.9 | 1069.8 | 117.6 | 206.3 | 16.6 | 0.0 | 0.0 |
| free | reference | 252572.0 | 17.8 | 2376.7 | 84.6 | 0.7 | 0.0 | 0.0 |
| free | cook | 101334.9 | 32.9 | 120.2 | 101.2 | 8.0 | 0.0 | 0.0 |
| free | solo | 164944.9 | 33.7 | 669.7 | 89.7 | 4.8 | 0.0 | 0.0 |
| free | v1 | 104885.4 | 37.9 | 45.3 | 100.2 | 10.4 | 0.0 | 0.0 |
| free | closed | 82594.8 | 32.5 | 55.8 | 86.7 | 7.6 | 0.0 | 0.0 |
| free | current | 84151.8 | 33.3 | 37.5 | 90.0 | 3.1 | 0.0 | 0.0 |


## The closing month

No assigned village dropped below 30 ready portions at close. All
six free villages did. Five first shortages showed gross production
covering consumption but too little ready output. In free 101 on day
198, gross was 98 portions, ready inflow 68 and consumption 79.
Fifteen cargo lots spoiled. In free 1 even ready inflow covered use
on the first low day. Annual production hides timing and distribution.

For days 336–365, the worst slot and hours identify one resident.
All menu counts cover the entire village. Count critical decisions
without a personal or shared ration. A missing price means no stocked
retail quote reached that decision. Cash means at least six coins
including the household pool. Too dear compares the observed price
with funds. Offer, closed and stocked count menus with at least one
such observation and can overlap. A missing quote cannot distinguish
an empty village from a failure to find an available seller.

| Layout | Seed | Worst slot | Hours | Menus | No price | Cash but no price | Too dear | Offer | Closed | Stocked |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 24 | 27.5 | 63 | 62 | 11 | 1 | 0 | 44 | 1 |
| assigned | 41 | 4 | 55.75 | 255 | 234 | 20 | 19 | 2 | 181 | 21 |
| assigned | 73 | 20 | 9.83 | 37 | 37 | 12 | 0 | 0 | 13 | 0 |
| assigned | 101 | 21 | 15.33 | 87 | 85 | 26 | 1 | 1 | 46 | 2 |
| assigned | 102 | 17 | 27.83 | 94 | 94 | 45 | 0 | 0 | 65 | 0 |
| assigned | 103 | 18 | 5.5 | 43 | 38 | 2 | 4 | 1 | 29 | 5 |
| free | 1 | 26 | 215.67 | 3565 | 3435 | 374 | 129 | 1 | 1250 | 130 |
| free | 41 | 27 | 90.42 | 1576 | 1502 | 289 | 73 | 1 | 675 | 74 |
| free | 73 | 19 | 366.5 | 1877 | 1877 | 89 | 0 | 0 | 423 | 0 |
| free | 101 | 19 | 176.67 | 3146 | 3010 | 222 | 136 | 0 | 988 | 136 |
| free | 102 | 9 | 131.42 | 2626 | 2463 | 265 | 162 | 1 | 1080 | 163 |
| free | 103 | 18 | 105.92 | 903 | 843 | 165 | 59 | 1 | 379 | 60 |

**Next falsifiable test.** Free 73/19 had less annual hunger with the
port yet suffered 366.50 hours in the last month against 68.08 under
closure. Of the village's 1,877 urgent menus, 840 belonged to this
resident. None inspected another shop or had six coins available.
There were no purchases, harvests, shop receipts or incoming household
portions in those 30 days. The closed run recorded 38 incoming home
portions and four purchased portions. Rations were absent at 29 closes
against 17. This shows concurrent failures of income and access.
It does not establish that exports caused a particular missed meal.

Trace the first lost household transfer and the last usable retail
opportunity with the same known inputs. Compare partner stock, duty,
distance, seller availability and buyer funds before changing pay.
If the household had no transferable surplus, test conversion of raw
stock first. If reachable meals were routinely offered and unaffordable,
prioritize earnings. Reject a remedy that merely moves hunger to the
partner or introduces new severe cases.

## Residents and duties

The fixed group without harvest in assigned contains twelve residents.
Five worsened slightly against reference, none became severe. Free had
no such residents in reference but gained three, including 73/19.
The assigned posts gained 1,058 covered hours against reference while
on-shift hunger grew from 9.08 to 62.50 hours. Uncovered time can
include travel, sleep and other activities even without a vacancy.
Assigned social and sleep distress also rose. No mortality is modeled.

Six worlds per layout, 180 matched residents and 65,700 resident-days. Changes compare each arm with reference. Severe means at least 365 critical food hours in one year. Large losses add at least 365 hours. Peak lists the first tied seed/slot and its earliest maximum day. The last columns count resident-days.

| Layout | Arm | Better | Worse | Severe | Enter / exit | Large losses | Worst loss h | Peak day (h) | >4 h | 24 h |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | reference | 0 | 0 | 25 | 0 / 0 | 0 | – | 1/24 D332 (24.00) | 3328 | 109 |
| assigned | v1 | 112 | 63 | 3 | 1 / 23 | 0 | 103/18 (+93.50) | 101/18 D347 (24.00) | 778 | 2 |
| assigned | closed | 128 | 49 | 0 | 0 / 25 | 0 | 103/9 (+292.75) | 1/24 D336 (22.83) | 330 | 0 |
| assigned | current | 125 | 50 | 0 | 0 / 25 | 0 | 1/0 (+129.33) | 103/24 D297 (20.17) | 303 | 0 |
| assigned | civic | 89 | 80 | 23 | 4 / 6 | 2 | 102/19 (+501.83) | 41/4 D98 (24.00) | 3080 | 99 |
| assigned | aid | 93 | 77 | 23 | 4 / 6 | 7 | 41/29 (+1194.50) | 1/24 D68 (24.00) | 2722 | 31 |
| assigned | cook | 113 | 61 | 14 | 1 / 12 | 1 | 41/13 (+774.08) | 41/13 D267 (24.00) | 1421 | 1 |
| assigned | solo | 105 | 71 | 8 | 2 / 19 | 0 | 101/23 (+360.50) | 101/21 D83 (23.67) | 1251 | 0 |
| free | reference | 0 | 0 | 180 | 0 / 0 | 0 | – | 1/0 D118 (24.00) | 44611 | 17912 |
| free | v1 | 180 | 0 | 147 | 0 / 33 | 0 | – | 1/13 D107 (24.00) | 10015 | 112 |
| free | closed | 180 | 0 | 81 | 0 / 99 | 0 | – | 1/13 D246 (24.00) | 5975 | 41 |
| free | current | 180 | 0 | 36 | 0 / 144 | 0 | – | 1/18 D251 (24.00) | 3833 | 27 |
| free | cook | 180 | 0 | 162 | 0 / 18 | 0 | – | 1/8 D152 (24.00) | 11863 | 192 |
| free | solo | 176 | 4 | 180 | 0 / 0 | 2 | 102/23 (+547.50) | 1/0 D124 (24.00) | 34640 | 3931 |

Flagged residents only. A single arm denotes reference → arm. Explicit arrows give additional comparisons.

| Layout | Change | Entered severe | Lost ≥365 h |
|---|---|---|---|
| assigned | v1 | 101/23 | – |
| assigned | civic | 73/3, 73/27, 102/19, 103/24 | 41/4, 102/19 |
| assigned | aid | 1/15, 1/29, 102/14, 103/24 | 1/15, 1/29, 41/26, 41/29, 102/14, 102/20, 103/29 |
| assigned | cook | 41/13 | 41/13 |
| assigned | solo | 101/23, 103/24 | – |
| free | solo | – | 102/13, 102/23 |
| free | closed → current | 41/18 | – |

Zero harvest means no increase in harvested lots over the year. Each cohort cell shows residents / critical hours / severe cases. Fixed follows the same reference non-harvesters even if they later harvest. Worse and started harvesting refer to this fixed group. New excludes everyone already in the fixed group.

| Layout | Arm | Fixed | Worse | Started harvesting | New zero | All zero |
|---|---|---|---|---|---|---|
| assigned | reference | 12 / 10.83 / 0 | 0 | 0 | – | 12 / 10.83 / 0 |
| assigned | v1 | 12 / 12.17 / 0 | 7 | 0 | – | 12 / 12.17 / 0 |
| assigned | closed | 12 / 13.58 / 0 | 4 | 0 | – | 12 / 13.58 / 0 |
| assigned | current | 12 / 11.00 / 0 | 5 | 0 | – | 12 / 11.00 / 0 |
| assigned | civic | 12 / 11.08 / 0 | 4 | 0 | – | 12 / 11.08 / 0 |
| assigned | aid | 12 / 11.08 / 0 | 4 | 0 | – | 12 / 11.08 / 0 |
| assigned | cook | 12 / 10.58 / 0 | 5 | 0 | – | 12 / 10.58 / 0 |
| assigned | solo | 12 / 11.42 / 0 | 5 | 0 | – | 12 / 11.42 / 0 |
| free | reference | – | 0 | 0 | – | – |
| free | v1 | – | 0 | 0 | 6 / 8665.83 / 5 | 6 / 8665.83 / 5 |
| free | closed | – | 0 | 0 | 3 / 1226.08 / 1 | 3 / 1226.08 / 1 |
| free | current | – | 0 | 0 | 3 / 848.67 / 1 | 3 / 848.67 / 1 |
| free | cook | – | 0 | 0 | – | – |
| free | solo | – | 0 | 0 | 6 / 18459.83 / 6 | 6 / 18459.83 / 6 |

Tracked residents. Poor counts days below the personal cash threshold for at least seven consecutive closes. Empty counts closes without a personal or shared ration. Short is the subset also lacking pooled funds for a base meal. These snapshots cannot establish menu availability. Aided purchases are included in bought portions. Net home food is inflow less outflow. Pay is in coins.

| Layout | Seed/slot | Arm | Critical h | Poor | Empty / short | Harvest / cooked / solo | Bought / aided | Net home food | Shift / private pay |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 101/21 | reference | 4371.83 | 70 | 314 / 95 | 355 / 0 / 0 | 125 / 0 | -6 | 0 / 0 |
| assigned | 101/21 | v1 | 350.58 | 79 | 127 / 98 | 315 / 43 / 274 | 215 / 0 | 0 | 0 / 0 |
| assigned | 101/21 | closed | 119.75 | 39 | 66 / 58 | 497 / 21 / 160 | 546 / 0 | -16 | 0 / 0 |
| assigned | 101/21 | current | 219.50 | 69 | 91 / 83 | 431 / 51 / 199 | 386 / 0 | -6 | 0 / 0 |
| assigned | 101/21 | civic | 3493.83 | 239 | 296 / 287 | 386 / 0 / 0 | 194 / 0 | 17 | 0 / 0 |
| assigned | 101/21 | aid | 2336.67 | 270 | 288 / 281 | 424 / 0 / 0 | 375 / 126 | 0 | 0 / 0 |
| assigned | 101/21 | cook | 781.00 | 184 | 184 / 166 | 496 / 227 / 0 | 270 / 0 | -8 | 0 / 0 |
| assigned | 101/21 | solo | 791.75 | 89 | 143 / 127 | 350 / 0 / 245 | 304 / 0 | 0 | 0 / 0 |
| assigned | 41/29 | reference | 438.92 | 88 | 111 / 99 | 552 / 0 / 0 | 614 / 0 | 66 | 0 / 0 |
| assigned | 41/29 | v1 | 185.33 | 152 | 49 / 46 | 550 / 26 / 10 | 587 / 0 | 92 | 0 / 0 |
| assigned | 41/29 | closed | 1.42 | 0 | 3 / 1 | 324 / 0 / 73 | 1002 / 0 | 3 | 3095 / 0 |
| assigned | 41/29 | current | 10.42 | 8 | 6 / 5 | 408 / 3 / 3 | 1123 / 0 | -75 | 3034 / 0 |
| assigned | 41/29 | civic | 351.58 | 121 | 69 / 65 | 534 / 0 / 0 | 738 / 0 | 87 | 0 / 0 |
| assigned | 41/29 | aid | 1633.42 | 200 | 281 / 258 | 492 / 0 / 0 | 507 / 108 | 0 | 0 / 0 |
| assigned | 41/29 | cook | 315.08 | 112 | 101 / 90 | 572 / 60 / 0 | 529 / 0 | 92 | 0 / 0 |
| assigned | 41/29 | solo | 237.42 | 153 | 57 / 53 | 538 / 0 / 10 | 579 / 0 | 106 | 0 / 0 |
| assigned | 41/4 | reference | 2231.25 | 59 | 231 / 183 | 549 / 0 / 0 | 527 / 0 | -16 | 0 / 0 |
| assigned | 41/4 | v1 | 14.00 | 18 | 35 / 27 | 936 / 3 / 94 | 1069 / 0 | -10 | 0 / 0 |
| assigned | 41/4 | closed | 306.83 | 52 | 222 / 153 | 415 / 11 / 336 | 266 / 0 | 0 | 0 / 0 |
| assigned | 41/4 | current | 271.42 | 71 | 160 / 123 | 585 / 6 / 214 | 560 / 0 | 10 | 0 / 0 |
| assigned | 41/4 | civic | 2692.67 | 160 | 249 / 231 | 560 / 0 / 0 | 497 / 0 | -16 | 0 / 0 |
| assigned | 41/4 | aid | 408.17 | 89 | 125 / 114 | 788 / 0 / 0 | 1037 / 60 | -9 | 0 / 0 |
| assigned | 41/4 | cook | 602.17 | 60 | 142 / 111 | 703 / 108 / 0 | 787 / 0 | 2 | 0 / 0 |
| assigned | 41/4 | solo | 138.00 | 27 | 73 / 62 | 794 / 0 / 137 | 904 / 0 | -30 | 0 / 0 |
| free | 101/27 | reference | 3280.00 | 297 | 267 / 262 | 342 / 0 / 0 | 211 / 0 | 165 | 0 / 0 |
| free | 101/27 | v1 | 2204.50 | 269 | 234 / 233 | 0 / 0 / 0 | 394 / 0 | 204 | 0 / 0 |
| free | 101/27 | closed | 2006.42 | 79 | 184 / 63 | 9 / 0 / 0 | 478 / 0 | 209 | 0 / 0 |
| free | 101/27 | current | 626.25 | 71 | 103 / 83 | 3 / 0 / 0 | 820 / 0 | 108 | 0 / 0 |
| free | 101/27 | cook | 761.08 | 310 | 190 / 181 | 424 / 152 / 0 | 263 / 0 | 66 | 0 / 0 |
| free | 101/27 | solo | 3128.00 | 263 | 254 / 249 | 0 / 0 / 0 | 406 / 0 | 169 | 0 / 0 |
| free | 73/19 | reference | 3362.83 | 230 | 233 / 229 | 1 / 0 / 0 | 348 / 0 | 134 | 0 / 0 |
| free | 73/19 | v1 | 1633.83 | 238 | 196 / 194 | 0 / 0 / 0 | 384 / 0 | 182 | 0 / 0 |
| free | 73/19 | closed | 898.33 | 117 | 134 / 91 | 0 / 0 / 0 | 522 / 0 | 102 | 0 / 0 |
| free | 73/19 | current | 814.75 | 64 | 74 / 67 | 0 / 0 / 0 | 770 / 0 | -62 | 0 / 0 |
| free | 73/19 | cook | 2038.58 | 203 | 200 / 191 | 1 / 0 / 0 | 366 / 0 | 159 | 0 / 0 |
| free | 73/19 | solo | 3030.42 | 205 | 222 / 216 | 0 / 0 / 0 | 392 / 0 | 126 | 0 / 0 |

Assigned duty hours across six worlds. Required post time and scheduled demand have different denominators.

| Arm | Required | Covered | Vacant | Demand | Attended | On-shift hunger |
|---|---|---|---|---|---|---|
| reference | 52560.00 | 43227.00 | 0.00 | 52560.00 | 43227.00 | 9.08 |
| v1 | 52560.00 | 43763.00 | 0.00 | 52560.00 | 43763.00 | 30.17 |
| closed | 52560.00 | 44651.17 | 0.00 | 52560.00 | 44651.17 | 103.58 |
| current | 52560.00 | 44285.00 | 0.00 | 52560.00 | 44285.00 | 62.50 |
| civic | 52560.00 | 43540.17 | 0.00 | 52560.00 | 43540.17 | 7.75 |
| aid | 52560.00 | 43488.33 | 0.00 | 52560.00 | 43488.33 | 10.75 |
| cook | 52560.00 | 44183.08 | 0.00 | 52560.00 | 44183.08 | 5.67 |
| solo | 52560.00 | 43608.42 | 0.00 | 52560.00 | 43608.42 | 11.17 |

## Original protocols

Repeat [#2773](society-sim.md#paired-village-protocol-2773) with
`python3 scripts/society_village.py --runner "$DAY" --out paired --profile paired`.
These original controls omit v9. The runner rejects incompatible
market removals and opening shocks with the new labor rules.
Full pairs matched reference hunger at all three cuts. Without exchange
all six pairs of seed and layout reached low stock on day two.
Removing contracts had mixed effects. Removing memory increased
annual hunger in all six despite short-term gains in several.

Stock days divide closing portions by 60. Low is the first day below
30 portions. Recovery requires at least 60 within seven days and again
the following day. Stable producers worked on output on five distinct
days in each of the last two weeks. Repeat traders exchanged on three
days in the final week. Workers/day excludes gathering.

| Layout | Seed | Mode | Hunger h at 7 / 30 / 365 | Stock days | Low | Recovery delay | Workers/day | Stable | Repeat |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | full | 1.0 / 120.83 / 2032.92 | 2.65 | – | – | 29.88 | 25 | 30 |
| assigned | 1 | no_exchange | 1876.17 / 11839.67 / 192724.58 | 0.1 | 2 | – | 28.67 | 16 | 0 |
| assigned | 1 | no_hiring | 1.0 / 149.17 / 3064.5 | 2.317 | – | – | 29.83 | 25 | 30 |
| assigned | 1 | no_memory | 0.5 / 2.42 / 5069.92 | 1.483 | – | – | 30.0 | 25 | 26 |
| assigned | 41 | full | 0.5 / 289.08 / 6245.92 | 2.233 | – | – | 29.9 | 24 | 28 |
| assigned | 41 | no_exchange | 1726.75 / 11022.83 / 201614.42 | 0.1 | 2 | – | 28.99 | 15 | 0 |
| assigned | 41 | no_hiring | 0.33 / 344.08 / 9678.08 | 2.083 | – | – | 29.76 | 24 | 28 |
| assigned | 41 | no_memory | 0.33 / 61.5 / 18532.92 | 0.9 | – | – | 30.0 | 26 | 25 |
| assigned | 73 | full | 0.58 / 96.08 / 4202.5 | 2.05 | – | – | 29.86 | 25 | 29 |
| assigned | 73 | no_exchange | 1692.17 / 11477.75 / 158019.58 | 0.1 | 2 | – | 29.28 | 18 | 0 |
| assigned | 73 | no_hiring | 1.17 / 108.42 / 4030.5 | 2.183 | – | – | 29.85 | 25 | 30 |
| assigned | 73 | no_memory | 0.0 / 13.83 / 5724.67 | 0.967 | – | – | 30.0 | 25 | 27 |
| free | 1 | full | 0.25 / 18.83 / 148738.25 | 0.133 | 105 | – | 26.4 | 14 | 0 |
| free | 1 | no_exchange | 1623.67 / 12570.08 / 213513.67 | 0.05 | 2 | – | 26.38 | 17 | 0 |
| free | 1 | no_hiring | 0.25 / 77.08 / 134253.08 | 0.15 | 123 | – | 26.48 | 18 | 0 |
| free | 1 | no_memory | 0.0 / 31.0 / 193548.17 | 0.2 | 41 | – | 30.0 | 13 | 0 |
| free | 41 | full | 1.42 / 193.0 / 135813.83 | 0.183 | 107 | – | 26.67 | 19 | 0 |
| free | 41 | no_exchange | 1583.08 / 12390.83 / 210256.67 | 0.05 | 2 | – | 27.98 | 18 | 0 |
| free | 41 | no_hiring | 0.58 / 51.33 / 147543.58 | 0.167 | 91 | – | 26.67 | 16 | 0 |
| free | 41 | no_memory | 0.0 / 10.5 / 180501.08 | 0.183 | 41 | – | 30.0 | 10 | 0 |
| free | 73 | full | 0.0 / 139.67 / 113704.67 | 0.167 | 133 | – | 26.81 | 15 | 0 |
| free | 73 | no_exchange | 1305.58 / 11377.92 / 197613.83 | 0.05 | 2 | – | 27.91 | 17 | 0 |
| free | 73 | no_hiring | 0.0 / 54.42 / 115402.33 | 0.217 | 115 | – | 26.59 | 13 | 0 |
| free | 73 | no_memory | 0.25 / 41.42 / 154351.33 | 0.2 | 42 | – | 30.0 | 24 | 0 |

### Original #2643 annual stresses

Use only the one-year batch of the viability sweep, six reference
years and each CHANGES case on assigned 1. The stock script otherwise
continues to longer horizons. Confirmed is the first day completing
14 consecutive passing rolling 30-day windows. It does not imply an
annual pass. Scarcity is deliberate. Empty treasury missed 67 coins.
Extra forage confirmed recovery on day 67 but still failed hunger.

| Stress | First low | Confirmed | Annual hunger h | Missed | Failed |
|---|---|---|---|---|---|
| empty-treasury | – | 305 | 2412.42 | 67 | funding hunger |
| concentration | – | 186 | 2734.08 | 0 | hunger |
| empty-wallets | – | 107 | 1703.75 | 0 | poverty hunger |
| no-merchants | – | 261 | 2189.92 | 0 | hunger |
| no-exchange | 2 | – | 192724.58 | 0 | poverty hunger |
| no-memory | – | – | 5069.92 | 0 | poverty hunger |
| no-households | – | – | 6513.58 | 0 | poverty hunger |
| no-contracts | – | 253 | 3064.5 | 0 | poverty hunger |
| fixed-careers | – | 354 | 2396.75 | 0 | hunger |
| more-forage | – | 67 | 474.92 | 0 | hunger |
| scarce | 0 | – | 8557.25 | 0 | poverty hunger |
