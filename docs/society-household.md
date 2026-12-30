# Can an earlier household deposit prevent hunger? (#3288)

**Keep both v9 layouts.** In free villages the deposit saved 9,687
critical person-hours, but four residents entered severe hunger and
101/27 lost another 591.75 hours. In assigned villages even total
hunger rose. A missing partner is a hard limit on this intervention.

## What happened to free 73/19

At elapsed second 26,092,800 (day 302), affinity and trust from 19 to
20 were 127 and 255. In reverse they were 69 and **125**. Both must
reach 10 affinity and 128 trust. In `settleHomes`, 20 therefore left.
This identifies the immediate trigger. It does not identify which
earlier interactions changed trust.

The shared balance immediately before division was two portions and
one coin. Slot 20 took one portion, 19 took one and the odd coin.
The pool then held nothing. Both closed with one personal portion.
All 366.50 critical hours for 19 in days 336–365 came after separation
without a partner. The [38 portions in the closed economy](society-access.md)
came with a different partner. There was no missed transfer from 20
in that month.

In the pantry run the first actual deposit in free 73 was from 1 to 0
at second 8,215,579. None of its four experimental deposits involved
19 or 20. They stayed together all year. Their improvement therefore
cannot be credited to a direct delivery. Changed schedules and later
relationships are part of the treatment.

## Matched experiment

Freeze `fd4cf1b600a48a5535b9de24dbff1377ff335138`. Before running,
expect little reach after separation and a possible gain for intact
pairs with spare portions. Reject if there is no eligible surplus,
if hunger moves to partners, aggregate hunger or severe counts rise,
a resident loses at least 365 additional hours, or accounting or replay fails.
Use only the six known seeds, 30 residents each, Teacher, strict
economy, both full layouts. Keep guardianship for #2777.

Reproduce with a temporary instrumented Society Lab runner using
`python3 scripts/society_village.py --runner RUNNER --out DIR` per arm.
Leave ordinary daily pooling and all v9 switches intact.

1. In `societyday.cpp`, immediately before `act`, inspect each selected
   `WorkTrial::task` (field, sale, hire or delivery). Require a partner
   without personal or pooled food, two personal portions for the
   donor, donor food level above 0.45 and an unmasked `HelpShareFood`
   option targeting that partner. This retains proximity, response,
   affinity and cooldown checks. Current logs only.
2. In pantry and hand, choose that option instead, tag the selected
   slot of `sim.s.batch.menu` and use ordinary travel, proposal,
   acceptance and two-minute interaction. At tagged settlement in
   `social.cpp` recheck membership, empty recipient stock including
   home, donor reserve and donor need. On success move one portion
   via `moveFood`, decrement personal stock and increment the lower
   slot's home pool with `homeFoodOut` (pantry), or the recipient's
   stock with paired help flows (hand). No relief, extra relationship
   bonus or free time. The recipient can decline. A choice without
   settlement need not be a refusal.
3. Log both directed relationships and the single pool before
   `leaveHome`. At each five-minute critical food mark record partner,
   ration access, partner stock and food level. Sum split returns
   against pre-split balances and check deposits less withdrawals
   against the single world pool at each close. Separate ordinary
   withdrawals from returns, including any capacity loss in spoilage.

## Reach and cost

These are mutually exclusive **five-minute samples** in current,
not independent requests. First two columns have no partner, before
any observed split and after a split respectively. For intact pairs
check the hungry resident's ration first. Otherwise classify partner
stock. With two or more portions separate the donor's low food level
from the optimistic upper bound on spare stock.

| Layout | Before | After | Has ration | Zero | One | Donor needs food | Spare |
|---|---|---|---|---|---|---|---|
| assigned | 62 | 27283 | 3113 | 7883 | 2623 | 329 | 1650 |
| free | 2814 | 168897 | 14608 | 245313 | 76156 | 2274 | 8903 |

Only six samples for free 73/19 all year met that upper bound.
Assigned 41/29 had 32 samples with food, 65 with an empty partner
and 28 with one portion. None had spare stock. The changing roster
in the closed control makes resident identity essential.

Offers can occur before critical hunger. At the work decision, current
had 66 eligible assigned choices and 65 free. Pantry changed 22 and
51 along its own paths, with 11 and 38 completed deposits. Planned
walks summed to 7,881 and 15,144 seconds, respectively. Hand changed
23 and 54 with 11 and 39 deliveries and 8,494 and 15,651 seconds of
planned travel. These are route quotes. Annual work below reflects
actual schedules, including interruptions and displaced work.

Current divided 348 portions and 876 coins over 130 assigned splits,
373 and 545 over 290 free splits. Pantry divided 436 and 975 over
165 assigned splits, 374 and 553 over 257 free splits. Gross returns
matched pre-split balances in every world and arm.

## Who gained and who paid

No resident remained single all year in current. Match days with
no partner at both closes and no intervening join in current.
Across 13,584 such assigned resident-days, hunger was 2,255.08 /
2,065.92 / 2,072.50 hours in current / pantry / hand. Across 18,325
free days it was 14,114.17 / 11,139.33 / 11,755.83. These controls
can experience indirect effects or form pairs in a treatment.

For free 73/19 and 20, annual consumption rose from 739.00 and
1,060.32 to 779.94 and 1,080.61 portions with pantry. Sales went
from 10,852 and 2,870 to 10,817 and 3,203 coins. In free 101, slot
16 delivered three times to 27. Their hunger changed from 78.17 and
626.25 to 37 and 1,218 hours. Consumption fell from 998 and 698.00 to
944.65 and 646.54, while sales changed from 1,726 and 10,700 to 2,058
and 10,656. Hand reproduced the same large hunger loss. The data do
not establish that receiving a portion caused it.

### Pantry

Annual current / trial totals. Deltas subtract current. Never paired means no current household at any close or recorded join or exit. Gave and Received follow observed trial transfers. Either counts participants once. Others are nonparticipants in the same worlds. Never paired may overlap any role. Consumption includes fractional forage, lots count local sales and receipts include exports. Poor counts resident-days and severe counts residents with at least 365 critical food hours.

| Layout | Group | N | Hunger h | Δ h | Δ eaten | Δ lots | Δ receipts | Poor | Severe | Worse | Worst loss h |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3578.58 / 3738.33 | +159.75 | -629.1 | -681 | -5878 | 3602 / 3439 | 0 / 0 | 80 | 101/23 (+104.25) |
| assigned | Never paired | 0 | 0.00 / 0.00 | +0.00 | +0.0 | 0 | 0 | 0 / 0 | 0 / 0 | 0 | – |
| assigned | Gave | 7 | 86.50 / 150.25 | +63.75 | +62.1 | 32 | -630 | 90 / 50 | 0 / 0 | 4 | 41/24 (+37.25) |
| assigned | Received | 7 | 79.67 / 98.75 | +19.08 | +45.2 | -3 | 844 | 748 / 714 | 0 / 0 | 3 | 103/0 (+36.08) |
| assigned | Either | 12 | 94.08 / 169.75 | +75.67 | +83.1 | -13 | -67 | 765 / 739 | 0 / 0 | 6 | 41/24 (+37.25) |
| assigned | Others | 168 | 3484.50 / 3568.58 | +84.08 | -712.2 | -668 | -5811 | 2837 / 2700 | 0 / 0 | 74 | 101/23 (+104.25) |
| free | All | 180 | 43247.08 / 33560.00 | -9687.08 | +1492.4 | 830 | 5024 | 23887 / 22681 | 36 / 27 | 38 | 101/27 (+591.75) |
| free | Never paired | 0 | 0.00 / 0.00 | +0.00 | +0.0 | 0 | 0 | 0 / 0 | 0 / 0 | 0 | – |
| free | Gave | 30 | 6357.75 / 4775.00 | -1582.75 | +412.0 | 488 | 3355 | 4071 / 4234 | 6 / 4 | 7 | 41/21 (+117.50) |
| free | Received | 29 | 6186.75 / 5340.08 | -846.67 | +331.4 | 329 | 2243 | 3792 / 3737 | 4 / 3 | 7 | 101/27 (+591.75) |
| free | Either | 53 | 11567.08 / 9393.17 | -2173.92 | +664.7 | 772 | 5265 | 7233 / 7186 | 10 / 7 | 13 | 101/27 (+591.75) |
| free | Others | 127 | 31680.00 / 24166.83 | -7513.17 | +827.7 | 58 | -241 | 16654 / 15495 | 26 / 20 | 25 | 1/17 (+114.67) |

Each distinct unordered pair compares both members’ full-year hunger. A resident may change partners. Net hours count each participant only once across all pairs. Opposed counts distinct directed links with a worse giver and improved receiver. These comparisons include all subsequent decisions.

| Layout | Events | Pairs | Both roles | Better | Same | Worse | Opposed | Worst pair loss h | Net h |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 11 | 6 | 2 | 1 | 0 | 5 | 3 | 41/16+24 (+34.92) | +75.67 |
| free | 38 | 28 | 6 | 21 | 0 | 7 | 2 | 101/16+27 (+550.58) | -2173.92 |

Two largest positive losses per layout plus every entry into severe hunger or additional loss of at least 365 hours.

| Layout | Seed/slot | Role | Hunger h | Δ h | Δ eaten | Δ poor days | Δ receipts |
|---|---|---|---|---|---|---|---|
| assigned | 101/23 | other | 13.83 / 118.08 | +104.25 | -86.0 | 11 | -971 |
| assigned | 101/24 | other | 35.92 / 102.75 | +66.83 | -19.0 | 2 | -145 |
| free | 1/17 | other | 305.25 / 419.92 | +114.67 | -29.5 | 8 | 64 |
| free | 41/21 | giver | 328.00 / 445.50 | +117.50 | -20.4 | 48 | 65 |
| free | 101/27 | receiver | 626.25 / 1218.00 | +591.75 | -51.5 | 15 | -44 |
| free | 102/28 | other | 289.92 / 384.33 | +94.42 | -39.6 | -28 | -107 |
| free | 103/29 | other | 314.92 / 383.17 | +68.25 | -6.0 | 79 | 100 |

### Hand

Use the same denominators and definitions as for pantry.

| Layout | Group | N | Hunger h | Δ h | Δ eaten | Δ lots | Δ receipts | Poor | Severe | Worse | Worst loss h |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | All | 180 | 3578.58 / 3734.83 | +156.25 | -593.5 | -713 | -6913 | 3602 / 3426 | 0 / 0 | 79 | 101/23 (+104.25) |
| assigned | Never paired | 0 | 0.00 / 0.00 | +0.00 | +0.0 | 0 | 0 | 0 / 0 | 0 / 0 | 0 | – |
| assigned | Gave | 9 | 90.00 / 152.42 | +62.42 | +3.8 | 45 | -955 | 398 / 392 | 0 / 0 | 5 | 41/24 (+37.25) |
| assigned | Received | 9 | 83.92 / 111.17 | +27.25 | +37.1 | 0 | 212 | 760 / 749 | 0 / 0 | 6 | 103/0 (+36.08) |
| assigned | Either | 14 | 100.42 / 179.50 | +79.08 | +42.2 | -23 | -773 | 780 / 774 | 0 / 0 | 8 | 41/24 (+37.25) |
| assigned | Others | 166 | 3478.17 / 3555.33 | +77.17 | -635.7 | -690 | -6140 | 2822 / 2652 | 0 / 0 | 71 | 101/23 (+104.25) |
| free | All | 180 | 43247.08 / 35676.67 | -7570.42 | +1377.5 | 710 | 4066 | 23887 / 22706 | 36 / 32 | 46 | 101/27 (+591.75) |
| free | Never paired | 0 | 0.00 / 0.00 | +0.00 | +0.0 | 0 | 0 | 0 / 0 | 0 / 0 | 0 | – |
| free | Gave | 34 | 6628.50 / 5086.67 | -1541.83 | +363.3 | 564 | 3827 | 4195 / 4069 | 6 / 4 | 7 | 41/21 (+117.50) |
| free | Received | 33 | 6584.83 / 6207.33 | -377.50 | +365.7 | 336 | 2340 | 4520 / 4690 | 4 / 4 | 8 | 101/27 (+591.75) |
| free | Either | 59 | 12283.33 / 10611.33 | -1672.00 | +577.0 | 840 | 5747 | 8008 / 8018 | 10 / 8 | 14 | 101/27 (+591.75) |
| free | Others | 121 | 30963.75 / 25065.33 | -5898.42 | +800.5 | -130 | -1681 | 15879 / 14688 | 26 / 24 | 32 | 1/26 (+169.00) |

Each distinct unordered pair compares both members’ full-year hunger. A resident may change partners. Net hours count each participant only once across all pairs. Opposed counts distinct directed links with a worse giver and improved receiver. These comparisons include all subsequent decisions.

| Layout | Events | Pairs | Both roles | Better | Same | Worse | Opposed | Worst pair loss h | Net h |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 11 | 7 | 4 | 1 | 0 | 6 | 2 | 41/16+24 (+34.92) | +79.08 |
| free | 39 | 31 | 8 | 24 | 0 | 7 | 4 | 101/16+27 (+550.58) | -1672.00 |

Two largest positive losses per layout plus every entry into severe hunger or additional loss of at least 365 hours.

| Layout | Seed/slot | Role | Hunger h | Δ h | Δ eaten | Δ poor days | Δ receipts |
|---|---|---|---|---|---|---|---|
| assigned | 101/23 | other | 13.83 / 118.08 | +104.25 | -88.5 | 11 | -909 |
| assigned | 101/24 | other | 35.92 / 102.75 | +66.83 | -20.0 | 2 | -114 |
| free | 1/9 | other | 289.42 / 376.83 | +87.42 | -17.4 | 0 | -119 |
| free | 1/26 | other | 871.58 / 1040.58 | +169.00 | -18.5 | -6 | -309 |
| free | 1/27 | other | 310.33 / 393.58 | +83.25 | -21.0 | -7 | -129 |
| free | 41/21 | giver | 328.00 / 445.50 | +117.50 | -20.4 | 48 | 65 |
| free | 73/26 | other | 312.92 / 392.50 | +79.58 | -18.5 | -3 | -370 |
| free | 101/27 | receiver | 626.25 / 1218.00 | +591.75 | -51.5 | 15 | -44 |
| free | 102/28 | other | 289.92 / 405.33 | +115.42 | -45.2 | -23 | -105 |
| free | 103/25 | receiver | 271.42 / 365.33 | +93.92 | -21.3 | 40 | 235 |

## World outcomes and checks

Use [the same gates and units](society-transfer.md) as #3131.
Against #3038 (39,049.58 assigned and 811,012.08 free annual hours)
all three arms retain major gains. None gained or lost a passing
year relative to v9. The second table reports other critical
person-hours. First Δ is the first changed world close against
current. Peak is the longest consecutive critical food spell.
Current choices indicate opportunities without an override.

All inputs matched across arms. Current replay matched archived v9
outputs and pantry seed 73 repeated byte for byte in both layouts.
Weekly cash checks reconciled wallets, tax, treasury, payroll and
escrow. No missed pay, year-end escrow or unsettled trader advance
remained. At each close, opening 120 plus ready output reconciled
to consumption, ready losses, two portions per port lot and the
personal, shared, shelf and reserve balances. Forage cancels on
both sides. Work plus forage stayed within available person-time.
Critical food samples matched the annual duration totals.

| Layout | Arm | Hunger h at 7 / 30 / 365 | Poor % | Gini | Work h | Price | Meals | Turnover | Gross | Spoiled | Passes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 7.67 / 185.67 / 3578.58 | 5.48 | 0.683 | 348436 | 6.33 | 23566 | 820983 | 258494 | 66908 | 0 |
| assigned | pantry | 7.67 / 181.75 / 3738.33 | 5.23 | 0.679 | 348407 | 6.33 | 23718 | 815105 | 259459 | 68455 | 0 |
| assigned | hand | 7.67 / 181.75 / 3734.83 | 5.21 | 0.68 | 348396 | 6.32 | 23536 | 814070 | 259245 | 68195 | 0 |
| free | current | 2.08 / 181.58 / 43247.08 | 36.36 | 0.789 | 295015 | 6.65 | 6656 | 378241 | 230196 | 56454 | 0 |
| free | pantry | 2.08 / 181.58 / 33560.0 | 34.52 | 0.785 | 294697 | 6.66 | 6587 | 383265 | 232071 | 56863 | 0 |
| free | hand | 2.08 / 181.58 / 35676.67 | 34.56 | 0.793 | 294756 | 6.67 | 6563 | 382307 | 232283 | 57133 | 0 |

| Layout | Arm | Work | Sleep | Social | Water | Leisure | Faith | Safety |
|---|---|---|---|---|---|---|---|---|
| assigned | current | 49513.7 | 1149.3 | 199.6 | 225.4 | 33.3 | 0.0 | 0.0 |
| assigned | pantry | 50840.4 | 1139.5 | 192.9 | 250.3 | 34.4 | 0.0 | 0.0 |
| assigned | hand | 50650.1 | 1133.0 | 192.7 | 254.7 | 34.3 | 0.0 | 0.0 |
| free | current | 84151.8 | 33.3 | 37.5 | 90.0 | 3.1 | 0.0 | 0.0 |
| free | pantry | 78671.3 | 24.6 | 45.5 | 87.8 | 9.0 | 0.0 | 0.0 |
| free | hand | 78818.0 | 22.7 | 49.4 | 96.2 | 5.5 | 0.0 | 0.0 |

| Layout | Seed | Arm | Hunger h at 7 / 30 / 365 | Poor % | Gini | Work h | Gross | Spoiled | Price | Meals | Choices / gifts | First Δ day | Peak slot / h | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | current | 5.33 / 8.5 / 398.08 | 4.6 | 0.662 | 57758 | 43762 | 11703 | 6.46 | 4300 | 3 / 0 | - | 24 / 11.83 | hunger |
| assigned | 41 | current | 1.0 / 73.67 / 907.5 | 8.12 | 0.721 | 58152 | 42050 | 10545 | 6.36 | 3590 | 6 / 0 | - | 26 / 20.08 | poverty hunger |
| assigned | 73 | current | 0.33 / 48.5 / 589.33 | 8.21 | 0.702 | 57963 | 43046 | 11454 | 6.25 | 3752 | 1 / 0 | - | 20 / 11.75 | poverty |
| assigned | 101 | current | 0.67 / 25.75 / 605.42 | 4.37 | 0.683 | 58448 | 44334 | 11343 | 6.14 | 4370 | 50 / 0 | - | 26 / 16.83 | hunger |
| assigned | 102 | current | 0.0 / 1.17 / 519.33 | 2.82 | 0.654 | 57755 | 42583 | 10751 | 6.54 | 4168 | 0 / 0 | - | 20 / 11.58 | hunger |
| assigned | 103 | current | 0.33 / 28.08 / 558.92 | 4.78 | 0.678 | 58361 | 42719 | 11112 | 6.19 | 3386 | 6 / 0 | - | 24 / 23.25 | hunger |
| assigned | 1 | pantry | 5.33 / 8.5 / 429.67 | 4.56 | 0.664 | 57779 | 43872 | 11821 | 6.47 | 4254 | 3 / 2 | 149 | 24 / 10.83 | hunger |
| assigned | 41 | pantry | 1.0 / 73.67 / 917.42 | 7.82 | 0.71 | 58172 | 42257 | 10798 | 6.35 | 3644 | 2 / 1 | 87 | 23 / 15.25 | poverty |
| assigned | 73 | pantry | 0.33 / 48.5 / 661.5 | 7.76 | 0.707 | 58035 | 42955 | 11430 | 6.29 | 3902 | 5 / 5 | 79 | 18 / 14.25 | poverty |
| assigned | 101 | pantry | 0.67 / 21.83 / 658.42 | 3.48 | 0.662 | 58360 | 45227 | 12708 | 6.1 | 4482 | 10 / 1 | 7 | 23 / 13.92 | hunger |
| assigned | 102 | pantry | 0.0 / 1.17 / 519.33 | 2.82 | 0.654 | 57755 | 42583 | 10751 | 6.54 | 4168 | 0 / 0 | - | 20 / 11.58 | hunger |
| assigned | 103 | pantry | 0.33 / 28.08 / 552.0 | 4.97 | 0.68 | 58306 | 42564 | 10947 | 6.21 | 3268 | 2 / 2 | 204 | 18 / 15.42 | hunger |
| assigned | 1 | hand | 5.33 / 8.5 / 429.67 | 4.56 | 0.664 | 57779 | 43872 | 11821 | 6.47 | 4254 | 3 / 2 | 149 | 24 / 10.83 | hunger |
| assigned | 41 | hand | 1.0 / 73.67 / 917.42 | 7.82 | 0.71 | 58172 | 42257 | 10798 | 6.35 | 3644 | 2 / 1 | 87 | 23 / 15.25 | poverty |
| assigned | 73 | hand | 0.33 / 48.5 / 659.0 | 7.63 | 0.713 | 58038 | 42718 | 11168 | 6.24 | 3729 | 6 / 5 | 79 | 17 / 14.75 | poverty |
| assigned | 101 | hand | 0.67 / 21.83 / 657.42 | 3.49 | 0.662 | 58347 | 45251 | 12710 | 6.1 | 4473 | 10 / 1 | 7 | 23 / 13.92 | hunger |
| assigned | 102 | hand | 0.0 / 1.17 / 519.33 | 2.82 | 0.654 | 57755 | 42583 | 10751 | 6.54 | 4168 | 0 / 0 | - | 20 / 11.58 | hunger |
| assigned | 103 | hand | 0.33 / 28.08 / 552.0 | 4.97 | 0.68 | 58306 | 42564 | 10947 | 6.21 | 3268 | 2 / 2 | 204 | 18 / 15.42 | hunger |
| free | 1 | current | 0.17 / 23.92 / 8532.5 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | 7 / 0 | - | 26 / 67.5 | poverty hunger |
| free | 41 | current | 0.08 / 80.83 / 7143.75 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | 15 / 0 | - | 27 / 43.25 | poverty inequality hunger |
| free | 73 | current | 0.33 / 29.5 / 5206.0 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | 15 / 0 | - | 19 / 54.33 | poverty inequality hunger |
| free | 101 | current | 0.08 / 8.42 / 9635.17 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | 9 / 0 | - | 29 / 38.67 | poverty hunger |
| free | 102 | current | 0.08 / 0.92 / 6858.33 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | 9 / 0 | - | 9 / 72.92 | poverty inequality hunger |
| free | 103 | current | 1.33 / 38.0 / 5871.33 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | 10 / 0 | - | 25 / 37.92 | poverty inequality hunger |
| free | 1 | pantry | 0.17 / 23.92 / 7065.83 | 38.08 | 0.728 | 48826 | 38820 | 9874 | 6.52 | 1090 | 10 / 8 | 117 | 26 / 54.0 | poverty hunger |
| free | 41 | pantry | 0.08 / 80.83 / 6477.75 | 37.97 | 0.868 | 49168 | 37596 | 9422 | 6.67 | 992 | 5 / 3 | 150 | 27 / 43.25 | poverty inequality hunger |
| free | 73 | pantry | 0.33 / 29.5 / 3002.67 | 28.91 | 0.808 | 49079 | 38978 | 9197 | 6.84 | 1180 | 5 / 4 | 34 | 18 / 59.83 | poverty inequality hunger |
| free | 101 | pantry | 0.08 / 8.42 / 7190.42 | 36.5 | 0.697 | 49132 | 38899 | 8880 | 6.53 | 1126 | 15 / 10 | 135 | 27 / 53.5 | poverty hunger |
| free | 102 | pantry | 0.08 / 0.92 / 4626.67 | 30.05 | 0.794 | 49268 | 39627 | 9722 | 6.76 | 1109 | 11 / 9 | 49 | 22 / 32.83 | poverty inequality hunger |
| free | 103 | pantry | 1.33 / 38.0 / 5196.67 | 35.61 | 0.818 | 49223 | 38151 | 9768 | 6.65 | 1090 | 5 / 4 | 44 | 27 / 40.17 | poverty inequality hunger |
| free | 1 | hand | 0.17 / 23.92 / 8379.75 | 40.69 | 0.734 | 48868 | 38958 | 10101 | 6.51 | 1068 | 7 / 5 | 117 | 16 / 50.58 | poverty hunger |
| free | 41 | hand | 0.08 / 80.83 / 6477.75 | 37.97 | 0.868 | 49168 | 37596 | 9422 | 6.67 | 992 | 5 / 3 | 150 | 27 / 43.25 | poverty inequality hunger |
| free | 73 | hand | 0.33 / 29.5 / 3045.42 | 28.14 | 0.828 | 49071 | 38973 | 9167 | 6.87 | 1208 | 6 / 5 | 34 | 24 / 31.5 | poverty inequality hunger |
| free | 101 | hand | 0.08 / 8.42 / 7190.42 | 36.5 | 0.697 | 49132 | 38899 | 8880 | 6.53 | 1126 | 15 / 10 | 135 | 27 / 53.5 | poverty hunger |
| free | 102 | hand | 0.08 / 0.92 / 4650.5 | 29.51 | 0.803 | 49294 | 39493 | 9627 | 6.76 | 1125 | 11 / 9 | 49 | 22 / 32.83 | poverty inequality hunger |
| free | 103 | hand | 1.33 / 38.0 / 5932.83 | 34.55 | 0.83 | 49222 | 38365 | 9936 | 6.64 | 1044 | 10 / 7 | 44 | 14 / 43.75 | poverty inequality hunger |

### Matched residents and household changes

Partner numbers and inclusive days reflect the last observation each day.
A household can form and dissolve between closes. Follow the same slots
across runs, including every observed closing partner of assigned 41/29.
Partner totals include days outside the named pair.

| Resident | Arm | Partner (days) |
|---|---|---|
| free 73/19 | current | 20 (1–301) |
| free 73/19 | closed | 20 (1–308), 25 (310–365) |
| free 73/19 | pantry | 20 (1–365) |
| assigned 41/29 | current | 28 (8–24), 27 (29–365) |
| assigned 41/29 | closed | 28 (8–34), 23 (37–38), 0 (85–85), 28 (124–124), 0 (224–224), 3 (252–252), 8 (274–299) |
| assigned 41/29 | pantry | 28 (8–24), 27 (29–365) |

Annual flows. Food and coins show deposits / withdrawals during membership /
gross returns at division. Returns are already subtracted from withdrawals.
Bought includes meals and food portions. Eaten counts consumption from
personal stock only. Receipts show shop sales / goods and peer sales,
including exports, before costs. The last month covers days 336–365.

| Resident | Arm | Hunger h year / last month | Paired closes | Home food | Home coins | Bought / eaten | Receipts |
|---|---|---|---|---|---|---|---|
| free 73/19 | current | 814.75 / 366.50 | 301 | 87 / 24 / 1 | 875 / 0 / 1 | 770 / 598 | 10261 / 591 |
| free 73/19 | closed | 898.33 / 68.08 | 364 | 61 / 163 / 0 | 395 / 0 / 1 | 522 / 644 | 6192 / 0 |
| free 73/19 | pantry | 75.58 / 73.25 | 365 | 106 / 22 / 0 | 895 / 0 / 0 | 842 / 689 | 10226 / 591 |
| free 73/20 | current | 177.17 / 63.00 | 326 | 65 / 132 / 1 | 11 / 885 / 0 | 807 / 703 | 0 / 2870 |
| free 73/20 | closed | 447.08 / 39.00 | 308 | 182 / 140 / 1 | 9 / 402 / 1 | 613 / 715 | 0 / 2272 |
| free 73/20 | pantry | 49.17 / 48.25 | 365 | 50 / 132 / 0 | 11 / 906 / 0 | 871 / 636 | 0 / 3203 |
| free 73/25 | current | 135.08 / 49.42 | 346 | 155 / 124 / 4 | 25 / 12 / 6 | 732 / 684 | 0 / 3004 |
| free 73/25 | closed | 261.08 / 46.17 | 74 | 111 / 46 / 5 | 20 / 11 / 18 | 423 / 697 | 0 / 1755 |
| free 73/25 | pantry | 138.33 / 40.92 | 19 | 5 / 0 / 6 | 9 / 1 / 7 | 358 / 752 | 0 / 1562 |
| assigned 41/29 | current | 10.42 / 2.92 | 354 | 168 / 91 / 2 | 423 / 83 / 0 | 1123 / 686 | 0 / 1718 |
| assigned 41/29 | closed | 1.42 / 0.00 | 59 | 11 / 6 / 8 | 45 / 41 / 29 | 1002 / 608 | 0 / 1214 |
| assigned 41/29 | pantry | 9.33 / 0.17 | 354 | 166 / 57 / 2 | 490 / 144 / 0 | 1210 / 669 | 0 / 1812 |
| assigned 41/0 | current | 10.83 / 0.00 | 4 | 8 / 6 / 2 | 12 / 0 / 12 | 988 / 759 | 0 / 5464 |
| assigned 41/0 | closed | 7.67 / 0.00 | 9 | 10 / 3 / 8 | 27 / 3 / 33 | 1047 / 785 | 0 / 5855 |
| assigned 41/0 | pantry | 7.25 / 0.17 | 10 | 8 / 3 / 8 | 13 / 0 / 18 | 983 / 769 | 0 / 5391 |
| assigned 41/3 | current | 2.67 / 0.00 | 25 | 17 / 3 / 6 | 47 / 0 / 18 | 1234 / 923 | 0 / 6763 |
| assigned 41/3 | closed | 4.00 / 0.83 | 22 | 12 / 3 / 5 | 24 / 0 / 21 | 1204 / 934 | 0 / 6462 |
| assigned 41/3 | pantry | 2.83 / 0.58 | 35 | 26 / 5 / 10 | 71 / 0 / 30 | 1191 / 931 | 0 / 6512 |
| assigned 41/8 | current | 5.00 / 1.50 | 186 | 25 / 4 / 2 | 18 / 0 / 9 | 1237 / 1057 | 0 / 680 |
| assigned 41/8 | closed | 6.67 / 0.50 | 321 | 44 / 17 / 6 | 54 / 0 / 18 | 1240 / 1093 | 0 / 585 |
| assigned 41/8 | pantry | 5.00 / 1.17 | 318 | 42 / 16 / 3 | 12 / 0 / 12 | 1264 / 1099 | 0 / 669 |
| assigned 41/23 | current | 138.42 / 15.33 | 41 | 25 / 21 / 7 | 6 / 44 / 10 | 583 / 812 | 0 / 2322 |
| assigned 41/23 | closed | 42.58 / 5.92 | 339 | 252 / 176 / 3 | 66 / 55 / 0 | 836 / 777 | 0 / 3234 |
| assigned 41/23 | pantry | 160.92 / 0.75 | 44 | 37 / 23 / 12 | 11 / 38 / 17 | 641 / 806 | 0 / 2484 |
| assigned 41/27 | current | 29.17 / 4.67 | 365 | 236 / 301 / 2 | 30 / 352 / 1 | 851 / 831 | 0 / 3047 |
| assigned 41/27 | closed | 80.75 / 2.58 | 364 | 231 / 312 / 2 | 43 / 57 / 2 | 800 / 889 | 0 / 3032 |
| assigned 41/27 | pantry | 22.08 / 0.00 | 365 | 155 / 252 / 2 | 50 / 366 / 1 | 932 / 818 | 0 / 3403 |
| assigned 41/28 | current | 1.17 / 0.00 | 309 | 77 / 10 / 7 | 467 / 165 / 13 | 1295 / 539 | 0 / 1901 |
| assigned 41/28 | closed | 2.25 / 0.58 | 62 | 20 / 3 / 13 | 58 / 28 / 44 | 1120 / 542 | 0 / 1765 |
| assigned 41/28 | pantry | 1.17 / 0.33 | 323 | 82 / 5 / 6 | 466 / 118 / 12 | 1235 / 535 | 0 / 1803 |
| free 41/18 | current | 392.75 / 38.00 | 324 | 55 / 274 / 0 | 6 / 9 / 1 | 444 / 915 | 0 / 1609 |
| free 41/18 | closed | 160.08 / 7.42 | 365 | 252 / 202 / 0 | 12 / 7 / 0 | 665 / 911 | 0 / 2362 |
| free 41/18 | pantry | 348.25 / 45.75 | 229 | 48 / 186 / 0 | 6 / 8 / 1 | 446 / 922 | 0 / 1613 |
| free 41/27 | current | 684.58 / 90.42 | 104 | 61 / 74 / 4 | 0 / 0 / 0 | 297 / 870 | 0 / 1007 |
| free 41/27 | closed | 366.75 / 21.42 | 173 | 147 / 157 / 0 | 0 / 0 / 0 | 432 / 936 | 0 / 1469 |
| free 41/27 | pantry | 488.33 / 62.83 | 154 | 72 / 106 / 1 | 3 / 8 / 0 | 337 / 883 | 0 / 1172 |

## Decision and next test

[Udry (1996)](https://ideas.repec.org/a/ucp/jpolec/v104y1996i5p1010-46.html)
examined unequal input use on plots controlled by different members
of one household. Here the resource is food and members can leave.
The transferable prediction is that a household total can conceal
individual losses. Private delivery tests whether control over the
portion resolves them. Both destinations failed on the same pair.

Do not change trust thresholds or force sharing on this evidence.
Before extending help, trace free 101/27 from the first changed
choice on day 135 to the first lost meal. Compare earnings, access
to a staffed seller, household withdrawals and who consumed the
three portions (requires provenance tracing). If the shortfall precedes receipt, test access
at the earlier missed opportunity. Test staffed access in #3289. Keep independent worlds sealed.
