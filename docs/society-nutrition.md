# Annual nutrition audit (#3330)

## How it works now

Keep [v11](society-village.md#current-v11) as the research baseline.
Zero of twelve known villages pass. The three free residents above the
historical risk threshold all live in world 101. Slots 23 and 29 accumulate
447.75 and 381.83 critical food hours without any uncovered expenditure.
Only 27 also suffers prolonged depletion. In contrast, 137 free residents
have prolonged depletion below 365 hours. Free 73/2 spends 326 consecutive
closes depleted despite just 35 minutes of critical hunger.

Use [society_nutrition.py](../scripts/society_nutrition.py) offline on a
complete annual sweep. It joins daily energy and resident reports by day
and slot and checks the energy identity. It changes no decisions.
For year acceptance use the unchanged [score](../scripts/society_viability_sweep.py):
gross production at least 115% of consumption, positive treasury and no
missed pay, poverty at most 5%, mean Gini at most 0.75, food critical time
at most 5% and final 30 days no worse than the opening 30. A resident
risk flag cannot substitute for any of these.

## Plan and log

Base `11225e1ac2e305ec69cbbaddc9f431fa244e4273`, strict Teacher, 30 people,
six known seeds per layout. Before replay, using prior #3329 results, we
expected v10 to retain one pass with or without measurement. We expected
v11 to reduce severe hunger and chronic deficits while leaving more free
residents depleted. A reversal would challenge the workload explanation.
Closing trade should help if diversion dominates and hurt if earnings
dominate. Stop on broken balances or drift. This audit makes no rule
change and leaves independent seeds and Khorinis for #3294.

Freeze the following before reading results.

- H means at least 365 accumulated hours at critical appetite from five-minute
  marks. D means at least seven consecutive positive depletion closes.
  H+D measures intersection by resident over the year, not simultaneous events.
- Chronic requires seven consecutive days with increases in cumulative
  unmet expenditure. One uncovered second on each day qualifies. Stored
  depletion can persist after the deficit ends.
- Recovery is elapsed days from the first positive close to the seventh
  consecutive clear close. Report the median among confirmed cases only.
  Censor at year end. A later relapse is possible. End counts positive
  final closes independently. A dash means no confirmed recovery.
- Gap includes year edges. Partial gathering resets the timer. Pay is
  coin earnings from work, shifts and private jobs. Sales are gross shop,
  goods and peer receipts. Losses sum individual decreases without netting
  gains. Neither measures disposable income.

### Reproduce

Run from the root with a fresh output directory for each arm.

```sh
python3 scripts/society_village.py --runner "$DAY" --out v10 --profile experimental --energy-plan off
python3 scripts/society_village.py --runner "$DAY" --out work --profile experimental --energy-plan off --depletion-work
python3 scripts/society_village.py --runner "$DAY" --out current
python3 scripts/society_village.py --runner "$DAY" --out feedback --profile experimental --depletion-work
python3 scripts/society_village.py --runner "$DAY" --out closed --profile experimental --export-policy closed
for arm in v10 work current feedback closed; do
  python3 scripts/society_nutrition.py "$arm" "$arm.csv"
done
```

For the sixth sweep rebuild a disposable copy with only the conditional
around `startEnergy(sim)` in [societyflows.h](../Jivat/game/societyflows.h)
set to false. Repeat v10. Every other file matched byte for byte.
Thus v10 in the tables is the measured replay of the same decisions.
Current and feedback reproduced the saved #3329 runs. The separate
menu observer below also preserved all ordinary current files. Checked
matched world, cards, skills and config, weekly wallets, food and energy
balances, work plus gathering time, paired job transfers, obligations,
escrow and settled advances. No missed payroll. Compare work and current
against v10, feedback and closed against current.

### What changes the result

- **Measurement.** Both v10 runs pass only assigned 103. Its critical
  hours fall from 28.08 in month one to 11.58 in the final 30 days.
  With slower production the trend is 43.83 → 88.50 and poverty 5.04%.
  Current fails only trend there (23.33 → 41.58), despite poverty of
  4.61%. Closed also fails poverty at 5.25% and trend at 36.25 → 52.17.
- **Planning.** From v10 to v11, free severe hunger falls from 36 to
  three residents and chronic deficits from 101 to 87. Days of depletion
  rise from 22,832 to 26,421. Only 87 of 139 ever depleted confirm
  recovery. Some relapse, with 121 depleted at year end. Assigned chronic
  cases drop from 46 to 14. Relative to the [#3038 reference](society-village.md#current-v7)
  critical hours fall from 39,049.58 to 3,018.58 assigned and 811,012.08
  to 20,687.33 free. Both endpoints still have zero annual passes.
- **Production.** Feedback restores the assigned 103 pass (23.33 → 5.58)
  while adding ten severe free cases and 7,889.34 free critical hours.
  Keep it experimental. Current changes willingness to start work in
  free villages. Only work and feedback apply the productivity penalty.
  A depleted close does not demonstrate a lost job or an unpaid shift.
- **Trade.** Closing exports raises hunger by 820.50 assigned and
  11,705.75 free hours. In free 1 the first different daily totals
  are on day seven, with two export lots and 19 coins removed. Across
  free villages private completions fall from 15 to four and pay from
  94 to 26. Yet 46 residents improve on hunger. Closing simultaneously
  removes funding and demand. These totals cannot identify displacement
  at an individual shipment.

### What to investigate next

**#3292, earned access.** Compare repeat earners 1/28 and 73/28 with
single-job 41/14 and 102/28, then with the three focal residents who
complete no private job. Free 41/14 earns six coins but spends 313
closes depleted. Check each payment against the next reachable price,
expenses, alternatives forgone, owned portions, actual consumption and
the next shift. Reject an insufficient wage explanation where money
and food were already available. Compare both partners after each job.

**#3293, local demand.** Against closed trade, free 41/18 suffers about
140 additional critical hours, buys 15 rather than 28 meals and has
lower sales, yet less unmet energy. Contrast 73/19, whose hunger rises
by 1,638.33 hours when exports stop despite working 738 more hours.
Trace last shipment, affordable refused orders, seller inventory and
subsequent replenishment. A local allocation test must preserve payment,
expiry, exporter income and the partner's access. Check unmet demand
before attributing any change to the port.

### Revisit #3287 through #3291

- [#3287](society-access.md) and [#3288](society-household.md).
  In free 73/19 uncovered expenditure starts on day 110 with 313 available
  coins and two personal plus four shared portions at opening. Critical
  hunger first appears on day 265. In the last month 86 of 94 critical
  menus lack either stock and 69 of these still have base-price funds.
  Attributing all failures to cash or all to transfers misses the change.
  In 101/27 the partner switches from 16 at the initial failure to 22
  during the longest gap. Follow the actual partner on each date.
- [#3289](society-early-meals.md). An earlier route cannot guarantee
  stock. Free 101/27 has 235 empty critical menus in the last month,
  only 30 with base-price funds and no meal offers. On the first acute
  day the same resident had food. Test preparation and purchasing power
  in separate windows.
- [#3290](society-cooking-time.md). In 102/9 the longest gap ends before
  the first uncovered expenditure. The partner closes day 164 with
  32,873 kcal against 64 for slot 9. Verify household allocation and
  completion before spoilage. These data do not establish that cooking
  could have saved a specific lot.
- [#3291](society-duty-meals.md). Under [v11](society-energy-plan.md#duty-and-food-access)
  guards still have a personal portion for just 0.75 of 20.08 critical
  hours on duty. Shifting meal time can displace hunger outside duty.
  No forced meal, transfer or cooking variant was reintroduced here.

### Food to go

A resident already carries purchased portions. [TradeBuyFood](../Jivat/common/society/social.cpp)
covers two-portion offers from shops, peers and consignments, including
barter where available. Eligibility depends on terms, time, seller stock
and menu space. The counts below pool all sources.
[Meal scoring](../Jivat/common/society/decide.cpp) favors immediate eating.
The household fallback can withdraw from shared stock without visiting
a physical cellar. Reserving that stock may deprive the partner.

A read-only observation immediately before `Society::act` grouped by
seed, slot and upcoming shift counted distinct starts with a decision
in the preceding hour. Use the next whole hour for duty entry, 08:00
for seller 6 and the reserved evening opening for the selected relief.
Empty means no personal portion in at least one such menu. Risk projects
current food minus decay to shift end at or below critical with no refill.
Count eligible unmasked TradeBuyFood and selected options in those same
empty, at-risk menus. Selection does not guarantee settlement or return
in time. Missing menus are excluded.

| Role | Observed starts | Empty | Neither stock | Empty at risk | Offered at risk | Chosen at risk |
|---|---:|---:|---:|---:|---:|---:|
| Guards | 3861 | 214 | 51 | 28 | 10 | 5 |
| Seller 6 | 1774 | 560 | 119 | 378 | 4 | 3 |
| Relief 28 | 845 | 92 | 10 | 5 | 0 | 0 |
| Relief 29 | 864 | 96 | 30 | 12 | 1 | 0 |

First test voluntary purchase earlier in the day when no personal
portion is expected to last through duty. Use the existing paid offer,
allow travel and return, retain expiry and release any reservation on
urgent hunger. Never take employer stock or the partner's last portion.
Compare with v11 on the same seeds. If offers stay rare, a score change
alone cannot solve access. Test a single paid portion separately.
Measure successful arrival, consumption, waste, missed duty, service,
partner hunger and off-duty losses. Reject new severe cases, lost work
credit, broken accounting or increased total hunger. No such intervention
was simulated here.

The [activity and refeeding evidence](society-duty-meals.md#research-and-proposed-separation)
supports separating appetite and reserve. The 1,000 kcal portion, activity
rates, initial reserve, depletion onset and recovery above 2,400 kcal
are simulation parameters. They affect classification and behavior.
These trials cannot establish biological thresholds or transfer readiness.

## Annual cohorts

Days sums depleted closes. Longest is the maximum consecutive run.
Clear/ever counts first confirmed recovery among ever depleted residents.
Median is days to confirmation. Gap gives hours and the seed/slot.

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | v10 | all | 0 | 0 | 57 | 46 | 11596 | 346 | 39 | 39 / 58 | 38.0 | 29.77 @ 102/17 | 0 | 0 |
| assigned | work | all | 0 | 0 | 55 | 49 | 12692 | 346 | 43 | 30 / 56 | 78.0 | 36.92 @ 101/15 | 824 | 31914 |
| assigned | current | all | 0 | 0 | 9 | 14 | 1011 | 197 | 2 | 31 / 32 | 9.0 | 30.69 @ 101/21 | 744 | 24383 |
| assigned | feedback | all | 0 | 0 | 13 | 19 | 1473 | 322 | 6 | 29 / 31 | 7.0 | 30.66 @ 1/24 | 638 | 33692 |
| assigned | closed | all | 0 | 1 | 8 | 12 | 1349 | 140 | 4 | 34 / 35 | 7.0 | 34.3 @ 102/25 | 765 | 47102 |
| free | v10 | all | 21 | 15 | 93 | 101 | 22832 | 342 | 106 | 40 / 118 | 30.0 | 88.54 @ 102/9 | 0 | 0 |
| free | work | all | 32 | 17 | 77 | 99 | 23158 | 342 | 97 | 36 / 109 | 71.5 | 64.93 @ 101/27 | 38 | 37583 |
| free | current | all | 1 | 2 | 137 | 87 | 26421 | 342 | 121 | 87 / 139 | 30.0 | 61.22 @ 1/19 | 50 | 36068 |
| free | feedback | all | 9 | 3 | 119 | 100 | 24352 | 342 | 120 | 76 / 132 | 31.0 | 54.38 @ 1/27 | 50 | 23894 |
| free | closed | all | 9 | 1 | 161 | 118 | 35206 | 342 | 155 | 94 / 171 | 35.0 | 102.25 @ 73/19 | 68 | 133284 |

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | v10 | 1 | 0 | 0 | 10 | 9 | 2489 | 328 | 7 | 6 / 10 | 81.0 | 29.43 @ 1/24 | 0 | 0 |
| assigned | v10 | 41 | 0 | 0 | 13 | 8 | 1943 | 341 | 8 | 8 / 13 | 29.0 | 28.14 @ 41/25 | 0 | 0 |
| assigned | v10 | 73 | 0 | 0 | 10 | 7 | 1811 | 333 | 6 | 9 / 10 | 14.0 | 28.14 @ 73/19 | 0 | 0 |
| assigned | v10 | 101 | 0 | 0 | 6 | 5 | 1229 | 333 | 5 | 6 / 7 | 13.5 | 27.11 @ 101/29 | 0 | 0 |
| assigned | v10 | 102 | 0 | 0 | 6 | 6 | 1573 | 346 | 5 | 4 / 6 | 100.0 | 29.77 @ 102/17 | 0 | 0 |
| assigned | v10 | 103 | 0 | 0 | 12 | 11 | 2551 | 346 | 8 | 6 / 12 | 82.5 | 26.76 @ 103/25 | 0 | 0 |
| assigned | work | 1 | 0 | 0 | 9 | 9 | 2613 | 338 | 9 | 3 / 10 | 15.0 | 27.48 @ 1/24 | 176 | 4007 |
| assigned | work | 41 | 0 | 0 | 12 | 8 | 2060 | 328 | 8 | 7 / 12 | 102.0 | 24.06 @ 41/11 | 291 | 4192 |
| assigned | work | 73 | 0 | 0 | 9 | 9 | 1897 | 331 | 7 | 7 / 9 | 89.0 | 29.42 @ 73/27 | 14 | 4813 |
| assigned | work | 101 | 0 | 0 | 6 | 5 | 1409 | 325 | 5 | 3 / 6 | 27.0 | 36.92 @ 101/15 | 63 | 6908 |
| assigned | work | 102 | 0 | 0 | 6 | 5 | 1538 | 346 | 6 | 3 / 6 | 76.0 | 27.39 @ 102/20 | 0 | 4899 |
| assigned | work | 103 | 0 | 0 | 13 | 13 | 3175 | 346 | 8 | 7 / 13 | 80.0 | 33.9 @ 103/23 | 280 | 7095 |
| assigned | current | 1 | 0 | 0 | 1 | 4 | 359 | 197 | 1 | 7 / 7 | 9.0 | 21.85 @ 1/24 | 109 | 2280 |
| assigned | current | 41 | 0 | 0 | 2 | 3 | 139 | 13 | 0 | 4 / 4 | 13.5 | 24.68 @ 41/11 | 284 | 2680 |
| assigned | current | 73 | 0 | 0 | 2 | 1 | 97 | 9 | 0 | 6 / 6 | 8.5 | 25.44 @ 73/13 | 117 | 3899 |
| assigned | current | 101 | 0 | 0 | 2 | 1 | 103 | 10 | 0 | 4 / 5 | 8.0 | 30.69 @ 101/21 | 40 | 5044 |
| assigned | current | 102 | 0 | 0 | 1 | 2 | 186 | 45 | 0 | 3 / 3 | 12.0 | 25.17 @ 102/22 | 88 | 4047 |
| assigned | current | 103 | 0 | 0 | 1 | 3 | 127 | 28 | 1 | 7 / 7 | 8.0 | 27.08 @ 103/24 | 106 | 6433 |
| assigned | feedback | 1 | 0 | 0 | 3 | 4 | 412 | 322 | 1 | 4 / 5 | 7.0 | 30.66 @ 1/24 | 112 | 7142 |
| assigned | feedback | 41 | 0 | 0 | 3 | 5 | 339 | 188 | 2 | 5 / 6 | 7.0 | 25.09 @ 41/11 | 47 | 4446 |
| assigned | feedback | 73 | 0 | 0 | 2 | 3 | 115 | 37 | 0 | 5 / 5 | 7.0 | 26.51 @ 73/24 | 182 | 11120 |
| assigned | feedback | 101 | 0 | 0 | 2 | 2 | 174 | 20 | 1 | 5 / 5 | 8.0 | 25.9 @ 101/21 | 107 | 4825 |
| assigned | feedback | 102 | 0 | 0 | 2 | 3 | 228 | 51 | 1 | 3 / 3 | 7.0 | 24.03 @ 102/20 | 140 | 2574 |
| assigned | feedback | 103 | 0 | 0 | 1 | 2 | 205 | 63 | 1 | 7 / 7 | 7.0 | 27.08 @ 103/24 | 50 | 3585 |
| assigned | closed | 1 | 0 | 0 | 2 | 5 | 373 | 140 | 1 | 6 / 7 | 7.0 | 24.1 @ 1/0 | 110 | 4472 |
| assigned | closed | 41 | 0 | 0 | 2 | 2 | 440 | 59 | 1 | 7 / 7 | 7.0 | 25.95 @ 41/27 | 159 | 8071 |
| assigned | closed | 73 | 0 | 0 | 1 | 1 | 61 | 8 | 1 | 5 / 5 | 7.0 | 28.95 @ 73/17 | 54 | 10337 |
| assigned | closed | 101 | 0 | 0 | 1 | 1 | 68 | 14 | 0 | 5 / 5 | 7.0 | 25.69 @ 101/18 | 237 | 7353 |
| assigned | closed | 102 | 0 | 1 | 1 | 0 | 186 | 30 | 0 | 4 / 4 | 9.0 | 34.3 @ 102/25 | 73 | 9055 |
| assigned | closed | 103 | 0 | 0 | 1 | 3 | 221 | 68 | 1 | 7 / 7 | 7.0 | 31.31 @ 103/25 | 132 | 7814 |
| free | v10 | 1 | 5 | 2 | 16 | 19 | 3646 | 329 | 22 | 4 / 23 | 55.5 | 82.68 @ 1/26 | 0 | 0 |
| free | v10 | 41 | 5 | 1 | 19 | 24 | 6195 | 341 | 22 | 8 / 25 | 59.5 | 56.03 @ 41/27 | 0 | 0 |
| free | v10 | 73 | 1 | 1 | 14 | 14 | 3282 | 320 | 13 | 8 / 15 | 49.0 | 63.93 @ 73/19 | 0 | 0 |
| free | v10 | 101 | 4 | 5 | 13 | 13 | 2282 | 322 | 18 | 2 / 18 | 32.0 | 50.67 @ 101/29 | 0 | 0 |
| free | v10 | 102 | 1 | 4 | 15 | 13 | 2700 | 338 | 15 | 8 / 16 | 25.5 | 88.54 @ 102/9 | 0 | 0 |
| free | v10 | 103 | 5 | 2 | 16 | 18 | 4727 | 342 | 16 | 10 / 21 | 41.5 | 52.31 @ 103/25 | 0 | 0 |
| free | work | 1 | 6 | 3 | 14 | 18 | 3739 | 338 | 20 | 3 / 20 | 71.0 | 60.38 @ 1/13 | 6 | 6267 |
| free | work | 41 | 11 | 2 | 13 | 24 | 6009 | 341 | 24 | 4 / 24 | 55.5 | 53.86 @ 41/21 | 6 | 7882 |
| free | work | 73 | 1 | 2 | 11 | 11 | 2814 | 335 | 9 | 6 / 12 | 107.0 | 56.98 @ 73/19 | 0 | 3252 |
| free | work | 101 | 3 | 3 | 11 | 11 | 1995 | 308 | 12 | 7 / 14 | 52.0 | 64.93 @ 101/27 | 26 | 3403 |
| free | work | 102 | 4 | 5 | 14 | 15 | 3529 | 338 | 11 | 9 / 18 | 82.0 | 49.07 @ 102/22 | 0 | 11090 |
| free | work | 103 | 7 | 2 | 14 | 20 | 5072 | 342 | 21 | 7 / 21 | 22.0 | 59.85 @ 103/29 | 0 | 5689 |
| free | current | 1 | 0 | 0 | 27 | 20 | 4166 | 327 | 24 | 11 / 27 | 30.0 | 61.22 @ 1/19 | 18 | 4175 |
| free | current | 41 | 0 | 0 | 26 | 20 | 6765 | 325 | 24 | 13 / 26 | 39.0 | 37.13 @ 41/28 | 6 | 7481 |
| free | current | 73 | 0 | 0 | 17 | 12 | 3611 | 326 | 16 | 14 / 17 | 28.5 | 38.63 @ 73/14 | 0 | 7246 |
| free | current | 101 | 1 | 2 | 20 | 9 | 2343 | 231 | 22 | 15 / 22 | 32.0 | 43.01 @ 101/26 | 26 | 3835 |
| free | current | 102 | 0 | 0 | 20 | 7 | 3030 | 328 | 10 | 18 / 20 | 26.0 | 43.55 @ 102/27 | 0 | 4481 |
| free | current | 103 | 0 | 0 | 27 | 19 | 6506 | 342 | 25 | 16 / 27 | 36.5 | 44.01 @ 103/24 | 0 | 8850 |
| free | feedback | 1 | 2 | 0 | 22 | 19 | 4116 | 326 | 25 | 10 / 25 | 42.0 | 54.38 @ 1/27 | 12 | 4993 |
| free | feedback | 41 | 1 | 0 | 23 | 23 | 5839 | 334 | 23 | 15 / 24 | 29.0 | 39.45 @ 41/22 | 6 | 2663 |
| free | feedback | 73 | 0 | 0 | 18 | 9 | 2816 | 222 | 15 | 15 / 18 | 22.0 | 41.51 @ 73/19 | 14 | 2768 |
| free | feedback | 101 | 1 | 2 | 18 | 12 | 2223 | 194 | 16 | 7 / 19 | 28.0 | 48.12 @ 101/12 | 0 | 2921 |
| free | feedback | 102 | 3 | 1 | 15 | 15 | 3278 | 314 | 20 | 13 / 21 | 31.0 | 42.38 @ 102/19 | 18 | 6820 |
| free | feedback | 103 | 2 | 0 | 23 | 22 | 6080 | 342 | 21 | 16 / 25 | 37.5 | 44.32 @ 103/14 | 0 | 3729 |
| free | closed | 1 | 1 | 0 | 29 | 23 | 6379 | 332 | 30 | 12 / 30 | 38.5 | 47.15 @ 1/26 | 12 | 30054 |
| free | closed | 41 | 0 | 0 | 27 | 22 | 6906 | 328 | 26 | 12 / 27 | 29.5 | 34.7 @ 41/19 | 6 | 9162 |
| free | closed | 73 | 3 | 0 | 27 | 18 | 5427 | 301 | 29 | 13 / 30 | 34.0 | 102.25 @ 73/19 | 14 | 27513 |
| free | closed | 101 | 5 | 1 | 23 | 16 | 4684 | 260 | 25 | 20 / 29 | 40.5 | 66.29 @ 101/27 | 0 | 25914 |
| free | closed | 102 | 0 | 0 | 25 | 12 | 4274 | 317 | 16 | 19 / 25 | 30.0 | 35.51 @ 102/25 | 18 | 20015 |
| free | closed | 103 | 0 | 0 | 30 | 27 | 7536 | 342 | 29 | 18 / 30 | 60.0 | 38.88 @ 103/25 | 18 | 20626 |

## Free residents for #3292 and #3293

Current / closed. Include the three households and partners at year end, 41/18, 73/2, 101/7, all current private finishers and all losses of at least 365 additional hours with trade. Intake and unmet are thousands of kcal.

| Seed/slot | Hunger-h | Poor-days | Work-h | Jobs | Pay | Sales | Meals | Intake | Unmet | Days |
|---|---|---|---|---|---|---|---|---|---|---|
| 1/28 | 122.0 / 122.2 | 113.0 / 190.0 | 1690.6 / 1675.3 | 2.0 / 0.0 | 12.0 / 0.0 | 1273.0 / 616.0 | 24.0 / 31.0 | 1098.6 / 1082.0 | 4.7 / 19.2 | 42.0 / 117.0 |
| 41/14 | 68.3 / 25.6 | 174.0 / 188.0 | 1332.8 / 1525.5 | 1.0 / 0.0 | 6.0 / 0.0 | 1595.0 / 1348.0 | 38.0 / 17.0 | 951.1 / 927.0 | 79.2 / 160.1 | 313.0 / 318.0 |
| 41/18 | 200.4 / 60.7 | 195.0 / 109.0 | 1917.9 / 2046.8 | 0.0 / 0.0 | 0.0 / 0.0 | 1890.0 / 2407.0 | 15.0 / 28.0 | 1038.0 / 1053.9 | 20.9 / 36.9 | 103.0 / 253.0 |
| 73/2 | 0.6 / 17.4 | 0.0 / 146.0 | 726.6 / 1290.3 | 0.0 / 0.0 | 0.0 / 0.0 | 1444.0 / 1352.0 | 87.0 / 44.0 | 710.7 / 853.9 | 91.4 / 50.0 | 326.0 / 199.0 |
| 73/19 | 96.2 / 1734.6 | 22.0 / 92.0 | 878.2 / 1615.9 | 0.0 / 0.0 | 0.0 / 0.0 | 10528.0 / 6158.0 | 0.0 / 0.0 | 840.3 / 683.6 | 34.0 / 324.4 | 204.0 / 242.0 |
| 73/20 | 74.7 / 122.5 | 52.0 / 177.0 | 2043.8 / 2086.0 | 0.0 / 0.0 | 0.0 / 0.0 | 2810.0 / 1798.0 | 260.0 / 152.0 | 1032.8 / 1000.0 | 0.0 / 31.3 | 0.0 / 194.0 |
| 73/28 | 296.6 / 567.1 | 262.0 / 76.0 | 1677.4 / 1488.1 | 2.0 / 0.0 | 14.0 / 0.0 | 1417.0 / 661.0 | 6.0 / 4.0 | 1025.0 / 970.0 | 0.0 / 4.8 | 0.0 / 11.0 |
| 101/7 | 305.8 / 258.3 | 189.0 / 240.0 | 1810.1 / 1845.5 | 0.0 / 0.0 | 0.0 / 0.0 | 2228.0 / 1272.0 | 20.0 / 15.0 | 1062.1 / 1004.4 | 15.1 / 22.1 | 75.0 / 146.0 |
| 101/22 | 237.9 / 533.8 | 150.0 / 246.0 | 1970.7 / 1657.2 | 0.0 / 0.0 | 0.0 / 0.0 | 2468.0 / 1403.0 | 49.0 / 18.0 | 1074.3 / 996.5 | 21.9 / 19.9 | 97.0 / 154.0 |
| 101/27 | 493.2 / 1522.4 | 93.0 / 144.0 | 841.6 / 1204.2 | 0.0 / 0.0 | 0.0 / 0.0 | 10801.0 / 6015.0 | 0.0 / 0.0 | 725.0 / 661.3 | 112.8 / 243.9 | 288.0 / 312.0 |
| 102/6 | 86.4 / 126.9 | 37.0 / 158.0 | 1834.6 / 1786.6 | 2.0 / 0.0 | 12.0 / 0.0 | 1724.0 / 1429.0 | 26.0 / 18.0 | 1048.1 / 1026.5 | 15.6 / 31.8 | 66.0 / 125.0 |
| 102/9 | 94.8 / 169.8 | 109.0 / 278.0 | 1409.7 / 1301.4 | 0.0 / 0.0 | 0.0 / 0.0 | 2103.0 / 989.0 | 36.0 / 13.0 | 926.5 / 893.3 | 4.5 / 20.7 | 51.0 / 133.0 |
| 102/11 | 76.0 / 299.8 | 137.0 / 217.0 | 1788.8 / 1795.2 | 1.0 / 1.0 | 7.0 / 7.0 | 2386.0 / 1825.0 | 39.0 / 36.0 | 1154.1 / 1039.6 | 0.0 / 7.3 | 0.0 / 44.0 |
| 102/21 | 202.4 / 275.0 | 116.0 / 261.0 | 1814.3 / 1862.6 | 1.0 / 1.0 | 7.0 / 7.0 | 2231.0 / 1513.0 | 35.0 / 25.0 | 1067.4 / 1013.7 | 0.0 / 11.7 | 0.0 / 63.0 |
| 102/22 | 239.1 / 316.4 | 216.0 / 226.0 | 1843.7 / 1941.9 | 0.0 / 0.0 | 0.0 / 0.0 | 1850.0 / 1599.0 | 17.0 / 16.0 | 1052.0 / 1027.0 | 0.0 / 0.0 | 0.0 / 0.0 |
| 102/28 | 264.6 / 248.3 | 188.0 / 255.0 | 1409.6 / 1332.0 | 1.0 / 0.0 | 6.0 / 0.0 | 1653.0 / 1112.0 | 21.0 / 15.0 | 936.6 / 913.9 | 30.5 / 37.3 | 200.0 / 213.0 |
| 103/9 | 13.1 / 22.0 | 114.0 / 222.0 | 1402.7 / 1422.8 | 1.0 / 0.0 | 6.0 / 0.0 | 1716.0 / 862.0 | 44.0 / 22.0 | 977.5 / 998.2 | 50.8 / 56.9 | 290.0 / 281.0 |
| 103/16 | 42.4 / 54.2 | 113.0 / 268.0 | 1671.8 / 1584.3 | 2.0 / 0.0 | 12.0 / 0.0 | 1526.0 / 744.0 | 41.0 / 20.0 | 1031.1 / 990.1 | 72.8 / 112.0 | 303.0 / 311.0 |
| 103/18 | 189.7 / 187.7 | 124.0 / 178.0 | 2157.8 / 2019.2 | 2.0 / 2.0 | 12.0 / 12.0 | 1974.0 / 1356.0 | 42.0 / 53.0 | 1020.2 / 994.6 | 29.9 / 33.1 | 166.0 / 194.0 |

## Three free households

A is the first day with any five-minute sample of critical appetite. U is the first day with any uncovered expenditure, even if a meal later restores reserves. D is the first depleted close. Zero is the first day with no intake. Gap gives the longest interval without recorded intake in hours and the first close reporting it, including open ends. Hours and depleted closes are annual. Energy uses kcal.

| Seed/slot | Arm | A | U | D | Zero | Gap/day | Hours | Depleted | Unmet |
|---|---|---|---|---|---|---|---|---|---|
| 73/19 | v10 | 145 | 223 | 231 | 298 | 63.93 / 345 | 814.75 | 135 | 184868.0 |
| 73/19 | v11 | 265 | 110 | 111 | 360 | 31.15 / 361 | 96.25 | 204 | 33992.9 |
| 73/19 | closed | 79 | 123 | 124 | 174 | 102.25 / 316 | 1734.58 | 242 | 324447.5 |
| 101/27 | v10 | 86 | 43 | 44 | 215 | 43.3 / 329 | 626.25 | 322 | 180097.5 |
| 101/27 | v11 | 47 | 60 | 61 | 236 | 42.59 / 282 | 493.17 | 288 | 112786.0 |
| 101/27 | closed | 42 | 42 | 42 | 162 | 66.29 / 246 | 1522.42 | 312 | 243919.4 |
| 102/9 | v10 | 42 | 244 | – | 290 | 88.54 / 360 | 263.08 | 0 | 120.6 |
| 102/9 | v11 | 76 | 164 | 165 | – | 32.25 / 154 | 94.83 | 51 | 4477.8 |
| 102/9 | closed | 58 | 176 | 184 | – | 30.41 / 103 | 169.75 | 133 | 20653.5 |

### First failures and longest gaps

Show the focal slot followed by actual partners at opening or closing of A, U and maximum-gap day G. Pair lists partner slots at those two boundaries. A dash means no partner. A same-day split or new pair limits attribution. Figures are daily, not a reconstruction of order within the day.

Pay and sales are coin wages and gross shop, goods and peer receipts. Funds include the home pool at opening. Stock shows personal and shared portions at opening. Menus count critical decisions, then those with personal food, only shared food or any meal offer. Offers can overlap food holdings. Home counts portions received and sent. Meals count eaten stock and ready meals bought. Intake includes partial gathering. Reserve shows opening and closing energy. Level is closing depletion, not a measured productivity loss.

| Seed/slot | Arm | Day | Slot | Pair | Hunger-h | Work-h | Pay/sales | Funds | Stock | Menus | Home | Meals | Intake/spent | Reserve | Unmet | Level |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 73/19 | v10 | A145 | 19 | 20 / 20 | 0.08 | 1.58 | 0 / 51 | 277 | 2 / 4 | 1 / 1 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2139.2 | 7447.9 / 7308.8 | 0.0 | 0 |
| 73/19 | v10 | A145 | 20 | 19 / 19 | 0.0 | 3.17 | 0 / 7 | 17 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 1 / 2 | 4000.0 / 2471.5 | 28239.5 / 29768.0 | 0.0 | 0 |
| 73/19 | v10 | U223 | 19 | 20 / 20 | 0.0 | 2.0 | 0 / 30 | 172 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 1 | 2 / 0 | 2000.0 / 2333.3 | 1045.4 / 730.5 | 18.4 | 0 |
| 73/19 | v10 | U223 | 20 | 19 / 19 | 0.0 | 8.75 | 0 / 0 | 11 | 0 / 4 | 0 / 0 / 0 / 0 | 2 / 0 | 2 / 1 | 3000.0 / 3333.4 | 31270.8 / 30937.4 | 0.0 | 0 |
| 73/19 | v10 | G345 | 19 | – / – | 23.75 | 11.58 | 0 / 0 | 0 | 0 / 0 | 57 / 1 / 0 / 0 | 0 / 0 | 1 / 0 | 1000.0 / 4082.8 | 0.0 / 976.6 | 4059.4 | 7 |
| 73/19 | v11 | U110 | 19 | 20 / 20 | 0.0 | 2.5 | 0 / 14 | 313 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2411.0 | 275.4 / 0.0 | 135.7 | 0 |
| 73/19 | v11 | U110 | 20 | 19 / 19 | 0.0 | 3.33 | 0 / 7 | 11 | 1 / 4 | 1 / 1 / 0 / 1 | 0 / 0 | 2 / 1 | 3000.0 / 2367.6 | 28275.9 / 28908.3 | 0.0 | 0 |
| 73/19 | v11 | A265 | 19 | 20 / 20 | 1.92 | 9.0 | 0 / 0 | 7 | 1 / 0 | 5 / 1 / 0 / 0 | 1 / 0 | 3 / 0 | 3000.0 / 3493.6 | 0.0 / 1406.3 | 1899.9 | 1 |
| 73/19 | v11 | A265 | 20 | 19 / 19 | 0.0 | 3.08 | 0 / 7 | 1 | 0 / 0 | 0 / 0 / 0 / 0 | 0 / 2 | 1 / 0 | 2000.0 / 2500.3 | 18096.6 / 17596.3 | 0.0 | 0 |
| 73/19 | v11 | G361 | 19 | 20 / 20 | 4.92 | 1.75 | 0 / 0 | 6 | 0 / 0 | 16 / 0 / 1 / 0 | 1 / 0 | 3 / 0 | 3000.0 / 2539.2 | 0.0 / 1264.3 | 803.5 | 7 |
| 73/19 | v11 | G361 | 20 | 19 / 19 | 1.58 | 7.67 | 0 / 0 | 6 | 0 / 0 | 3 / 0 / 1 / 0 | 1 / 2 | 3 / 0 | 3000.0 / 3350.9 | 11362.4 / 11011.6 | 0.0 | 0 |
| 73/19 | closed | A79 | 19 | 20 / 20 | 0.17 | 0.5 | 0 / 14 | 241 | 2 / 4 | 1 / 1 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 1881.6 | 7093.6 / 7212.0 | 0.0 | 0 |
| 73/19 | closed | A79 | 20 | 19 / 19 | 0.0 | 12.0 | 0 / 14 | 18 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 1 / 1 | 2000.0 / 4009.1 | 18186.4 / 16177.4 | 0.0 | 0 |
| 73/19 | closed | U123 | 19 | 20 / 20 | 0.0 | 2.17 | 0 / 28 | 119 | 2 / 3 | 0 / 0 / 0 / 0 | 0 / 1 | 2 / 0 | 2000.0 / 2331.0 | 983.5 / 783.7 | 131.2 | 0 |
| 73/19 | closed | U123 | 20 | 19 / 19 | 0.0 | 3.0 | 0 / 13 | 11 | 0 / 3 | 0 / 0 / 0 / 0 | 1 / 1 | 1 / 2 | 4000.0 / 2438.3 | 5382.4 / 6944.2 | 0.0 | 0 |
| 73/19 | closed | G316 | 19 | – / – | 18.25 | 10.0 | 0 / 0 | 0 | 0 / 0 | 37 / 0 / 0 / 0 | 0 / 0 | 0 / 0 | 1000.0 / 3713.2 | 0.0 / 626.1 | 3339.3 | 7 |
| 101/27 | v10 | U43 | 27 | 16 / 16 | 0.0 | 1.83 | 0 / 67 | 159 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2126.1 | 29.2 / 125.9 | 222.8 | 0 |
| 101/27 | v10 | U43 | 16 | 27 / 27 | 0.0 | 6.67 | 0 / 6 | 15 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 3 / 0 | 3000.0 / 3307.7 | 11680.8 / 11373.1 | 0.0 | 0 |
| 101/27 | v10 | A86 | 27 | 16 / 16 | 0.25 | 1.42 | 0 / 52 | 219 | 1 / 4 | 1 / 1 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2100.4 | 99.3 / 529.5 | 530.6 | 7 |
| 101/27 | v10 | A86 | 16 | 27 / 27 | 0.0 | 11.75 | 0 / 7 | 12 | 1 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 4089.1 | 1045.0 / 0.0 | 1044.0 | 5 |
| 101/27 | v10 | G329 | 27 | 17 / 17 | 21.08 | 0.0 | 0 / 0 | 1 | 0 / 0 | 31 / 0 / 1 / 0 | 1 / 0 | 1 / 0 | 1000.0 / 1844.5 | 0.0 / 743.9 | 1588.3 | 7 |
| 101/27 | v10 | G329 | 17 | 27 / 27 | 5.58 | 4.75 | 0 / 0 | 0 | 0 / 0 | 10 / 0 / 0 / 0 | 0 / 2 | 1 / 0 | 2000.0 / 2855.9 | 13820.7 / 12964.8 | 0.0 | 0 |
| 101/27 | v11 | A47 | 27 | 16 / 16 | 0.25 | 1.5 | 0 / 42 | 143 | 2 / 4 | 1 / 1 / 0 / 0 | 0 / 0 | 1 / 0 | 1543.9 / 2121.7 | 4058.2 / 3480.3 | 0.0 | 0 |
| 101/27 | v11 | A47 | 16 | 27 / 27 | 0.0 | 1.83 | 0 / 0 | 18 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 4000.0 / 2660.2 | 11836.8 / 13176.6 | 0.0 | 0 |
| 101/27 | v11 | U60 | 27 | 16 / 16 | 0.0 | 2.75 | 0 / 14 | 209 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 1 / 0 | 1000.0 / 2291.3 | 1034.1 / 0.0 | 257.2 | 0 |
| 101/27 | v11 | U60 | 16 | 27 / 27 | 0.0 | 7.17 | 0 / 0 | 20 | 1 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 1 / 1 | 2000.0 / 3259.2 | 14478.5 / 13219.3 | 0.0 | 0 |
| 101/27 | v11 | G282 | 27 | 22 / 22 | 5.17 | 2.92 | 0 / 0 | 4 | 0 / 0 | 7 / 1 / 0 / 0 | 1 / 0 | 2 / 0 | 3000.0 / 2567.8 | 0.0 / 1024.6 | 592.4 | 7 |
| 101/27 | v11 | G282 | 22 | 27 / 27 | 4.58 | 2.92 | 0 / 0 | 5 | 0 / 0 | 11 / 1 / 1 / 0 | 1 / 2 | 3 / 0 | 3000.0 / 2593.5 | 1186.8 / 1593.3 | 0.0 | 3 |
| 101/27 | closed | AU42 | 27 | 16 / 16 | 0.25 | 2.33 | 0 / 24 | 71 | 2 / 4 | 1 / 1 / 0 / 0 | 0 / 0 | 1 / 0 | 1000.0 / 2257.9 | 833.5 / 82.6 | 507.1 | 1 |
| 101/27 | closed | AU42 | 16 | 27 / 27 | 0.0 | 1.58 | 0 / 0 | 100 | 2 / 4 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2284.6 | 12688.5 / 12403.9 | 0.0 | 0 |
| 101/27 | closed | G246 | 27 | 17 / 17 | 4.08 | 1.75 | 0 / 0 | 6 | 0 / 0 | 7 / 0 / 2 / 0 | 3 / 0 | 3 / 0 | 3000.0 / 2155.4 | 0.0 / 1328.3 | 483.7 | 7 |
| 101/27 | closed | G246 | 17 | 27 / 27 | 0.0 | 5.58 | 0 / 0 | 5 | 0 / 0 | 1 / 0 / 1 / 0 | 1 / 4 | 3 / 0 | 3000.0 / 2843.2 | 16875.8 / 17032.6 | 0.0 | 0 |
| 102/9 | v10 | A42 | 9 | 22 / 22 | 1.58 | 0.92 | 0 / 0 | 5 | 0 / 1 | 2 / 0 / 0 / 0 | 1 / 0 | 1 / 0 | 2000.0 / 2049.5 | 5428.3 / 5378.8 | 0.0 | 0 |
| 102/9 | v10 | A42 | 22 | 9 / 9 | 6.42 | 2.5 | 0 / 0 | 2 | 0 / 1 | 14 / 0 / 1 / 0 | 2 / 2 | 2 / 0 | 2000.0 / 2239.5 | 23836.3 / 23596.7 | 0.0 | 0 |
| 102/9 | v10 | U244 | 9 | 22 / 22 | 0.0 | 5.08 | 0 / 7 | 0 | 0 / 0 | 0 / 0 / 0 / 0 | 0 / 2 | 2 / 0 | 2000.0 / 2874.5 | 1440.6 / 686.6 | 120.6 | 0 |
| 102/9 | v10 | U244 | 22 | 9 / 9 | 0.0 | 7.17 | 0 / 0 | 0 | 0 / 0 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 3122.9 | 29144.2 / 28021.2 | 0.0 | 0 |
| 102/9 | v10 | G360 | 9 | 22 / 22 | 2.0 | 2.25 | 0 / 0 | 0 | 0 / 0 | 4 / 0 / 1 / 0 | 2 / 2 | 2 / 0 | 2000.0 / 2197.6 | 7082.5 / 6884.9 | 0.0 | 0 |
| 102/9 | v10 | G360 | 22 | 9 / 9 | 1.58 | 3.33 | 0 / 6 | 0 | 0 / 0 | 2 / 1 / 0 / 0 | 0 / 0 | 2 / 0 | 3000.0 / 2604.8 | 12032.9 / 12428.1 | 0.0 | 0 |
| 102/9 | v11 | A76 | 9 | 22 / 22 | 0.83 | 3.5 | 0 / 0 | 2 | 0 / 0 | 2 / 1 / 0 / 0 | 1 / 2 | 2 / 0 | 2000.0 / 2474.2 | 8740.5 / 8266.2 | 0.0 | 0 |
| 102/9 | v11 | A76 | 22 | 9 / 9 | 0.0 | 5.75 | 0 / 7 | 2 | 1 / 0 | 0 / 0 / 0 / 0 | 1 / 0 | 4 / 0 | 4000.0 / 2928.5 | 27239.4 / 28310.9 | 0.0 | 0 |
| 102/9 | v11 | G154 | 9 | 22 / 22 | 16.67 | 3.0 | 0 / 7 | 0 | 0 / 0 | 26 / 1 / 0 / 0 | 0 / 3 | 1 / 0 | 1000.0 / 2447.8 | 3246.3 / 1798.5 | 0.0 | 0 |
| 102/9 | v11 | G154 | 22 | 9 / 9 | 2.0 | 7.75 | 0 / 0 | 0 | 0 / 0 | 3 / 1 / 0 / 0 | 1 / 0 | 3 / 0 | 3000.0 / 3255.9 | 31231.3 / 30975.4 | 0.0 | 0 |
| 102/9 | v11 | U164 | 9 | 22 / 22 | 0.0 | 4.0 | 0 / 14 | 7 | 1 / 2 | 0 / 0 / 0 / 0 | 0 / 0 | 2 / 0 | 2000.0 / 2727.4 | 500.7 / 64.2 | 290.9 | 0 |
| 102/9 | v11 | U164 | 22 | 9 / 9 | 0.0 | 5.5 | 0 / 7 | 0 | 0 / 2 | 0 / 0 / 0 / 0 | 1 / 0 | 2 / 0 | 3000.0 / 2916.6 | 33506.0 / 32872.6 | 0.0 | 0 |
| 102/9 | closed | A58 | 9 | 22 / 22 | 2.58 | 7.5 | 0 / 7 | 1 | 0 / 0 | 4 / 0 / 1 / 0 | 2 / 2 | 3 / 0 | 3000.0 / 3178.2 | 19012.3 / 18834.1 | 0.0 | 0 |
| 102/9 | closed | A58 | 22 | 9 / 9 | 0.0 | 6.67 | 0 / 7 | 1 | 1 / 0 | 0 / 0 / 0 / 0 | 0 / 0 | 3 / 0 | 3000.0 / 3131.1 | 32307.0 / 32175.9 | 0.0 | 0 |
| 102/9 | closed | G103 | 9 | 22 / 22 | 7.92 | 4.83 | 0 / 6 | 1 | 0 / 0 | 10 / 0 / 1 / 0 | 1 / 2 | 3 / 0 | 3000.0 / 2731.2 | 18617.9 / 18886.7 | 0.0 | 0 |
| 102/9 | closed | G103 | 22 | 9 / 9 | 0.58 | 2.5 | 0 / 6 | 2 | 0 / 0 | 1 / 1 / 0 / 0 | 1 / 0 | 2 / 0 | 2000.0 / 2352.3 | 30190.0 / 29837.7 | 0.0 | 0 |
| 102/9 | closed | U176 | 9 | 22 / 22 | 7.42 | 3.17 | 0 / 0 | 0 | 0 / 0 | 11 / 0 / 1 / 0 | 2 / 2 | 2 / 0 | 2000.0 / 2411.4 | 342.5 / 643.4 | 712.3 | 0 |
| 102/9 | closed | U176 | 22 | 9 / 9 | 0.0 | 2.67 | 0 / 7 | 0 | 1 / 0 | 0 / 0 / 0 / 0 | 0 / 0 | 3 / 0 | 3000.0 / 2452.7 | 24259.3 / 24806.6 | 0.0 | 0 |

### Last month and portable food

Partner counts use daily closes. Empty counts urgent menus with neither ration, followed by the subset with base-price funds. Menus measure opportunities, not time or distinct missed meals. Personal food is already carried. A shared portion is not a second personal portion. Withdrawing one changes the partner’s access. When both stocks are empty, a carry rule needs an earlier source and cannot by itself create food. Zero counts whole days without intake.

| Seed/slot | Arm | Partners | Hunger-h | Pay/sales | Home-in | Menus | Empty/funded | Zero | Unmet |
|---|---|---|---|---|---|---|---|---|---|
| 73/19 | v10 | – (30) | 366.5 | 0 / 0 | 0 | 849 / 9 / 0 / 0 | 840 / 0 | 5 | 82528.7 |
| 73/19 | v11 | 20 (30) | 36.25 | 0 / 150 | 20 | 94 / 6 / 2 / 0 | 86 / 69 | 1 | 7482.8 |
| 73/19 | closed | – (30) | 395.33 | 0 / 7 | 0 | 764 / 7 / 0 / 0 | 757 / 125 | 6 | 75058.6 |
| 101/27 | v10 | 17 (30) | 168.83 | 0 / 43 | 28 | 267 / 2 / 11 / 0 | 254 / 11 | 2 | 33653.0 |
| 101/27 | v11 | 22 (30) | 134.83 | 0 / 96 | 23 | 244 / 4 / 5 / 0 | 235 / 30 | 3 | 22218.8 |
| 101/27 | closed | 17 (30) | 169.08 | 0 / 0 | 31 | 315 / 0 / 12 / 0 | 303 / 0 | 1 | 35138.0 |
| 102/9 | v10 | 22 (30) | 131.42 | 0 / 49 | 33 | 209 / 3 / 5 / 0 | 201 / 0 | 4 | 0.0 |
| 102/9 | v11 | 22 (30) | 0.0 | 0 / 203 | 13 | 0 / 0 / 0 / 0 | 0 / 0 | 0 | 0.0 |
| 102/9 | closed | 22 (30) | 0.0 | 0 / 28 | 45 | 4 / 3 / 1 / 0 | 0 / 0 | 0 | 1658.6 |

## Economy and individual losses

Hours are person-hours. Gross and losses use portion equivalents. Repeat means two or more private completions. Price averages paid meals. First is the first changed world close. Large counts hunger increases of at least 365 hours. Long counts D. Resident pairs show comparator / arm. Eaten includes gathering in 1,000 kcal units.

### Totals at 7, 30 and 365 days

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | v10 | 9.58 / 178.67 / 3363.08 | 1 | 258357 | 189559 | 67153 | 820978 | 348838 | 13 | 13 | 2 | 91 | 0 | 201305 | 0 |
| assigned | current | 9.58 / 197.17 / 3018.58 | 0 | 259689 | 192991 | 65046 | 835411 | 347578 | 13 | 13 | 2 | 91 | 0 | 201728 | 0 |
| free | v10 | 2.08 / 181.58 / 43247.08 | 0 | 230196 | 173571 | 56454 | 378241 | 295015 | 29 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | current | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |
| assigned | work | 9.58 / 188.33 / 4417.58 | 0 | 253539 | 189207 | 62675 | 813219 | 349420 | 13 | 13 | 2 | 91 | 0 | 201015 | 0 |
| free | work | 2.08 / 181.42 / 51520.33 | 0 | 221949 | 171556 | 50327 | 354960 | 295125 | 143 | 60 | 18 | 388 | 0 | 0 | 0 |
| assigned | feedback | 9.58 / 193.0 / 3395.25 | 1 | 259892 | 191804 | 66454 | 826781 | 348176 | 13 | 13 | 2 | 91 | 0 | 201606 | 0 |
| free | feedback | 2.08 / 225.92 / 28576.67 | 0 | 234845 | 176813 | 57835 | 370476 | 291655 | 23 | 13 | 3 | 80 | 0 | 0 | 0 |
| assigned | closed | 9.58 / 224.58 / 3839.08 | 0 | 258794 | 193388 | 65325 | 814527 | 348470 | 13 | 13 | 2 | 91 | 0 | 201685 | 0 |
| free | closed | 2.08 / 191.42 / 32393.08 | 0 | 242349 | 172783 | 70151 | 242128 | 285358 | 5 | 4 | 1 | 26 | 0 | 0 | 0 |

### Other critical needs

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | v10 | 48656.5 | 1163.33 | 239.83 | 262.75 | 29.42 | 0.0 | 0.0 |
| assigned | current | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| free | v10 | 84151.83 | 33.33 | 37.5 | 90.0 | 3.08 | 0.0 | 0.0 |
| free | current | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| assigned | work | 52015.08 | 1206.33 | 185.75 | 283.25 | 24.25 | 0.08 | 0.0 |
| free | work | 81338.17 | 74.42 | 35.83 | 86.42 | 14.42 | 0.0 | 0.0 |
| assigned | feedback | 46614.42 | 1248.25 | 107.42 | 303.25 | 48.58 | 0.75 | 0.0 |
| free | feedback | 48772.42 | 29.83 | 46.42 | 79.0 | 7.08 | 0.0 | 0.0 |
| assigned | closed | 46837.67 | 1195.33 | 171.25 | 260.17 | 36.17 | 0.5 | 0.0 |
| free | closed | 32315.0 | 30.0 | 44.25 | 70.42 | 1.67 | 0.0 | 0.0 |

### Matched resident changes

| Arm | Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| current | assigned | 74 | 93 | 0 | 0 | 0 | 0 | 48 | 0 | 37 | 0 | 0 |
| current | free | 10 | 170 | 0 | 33 | 0 | 25 | 1 | 26 | 11 | 3 | 3 |
| work | assigned | 98 | 75 | 0 | 0 | 0 | 4 | 6 | 12 | 8 | 0 | 0 |
| work | free | 116 | 64 | 22 | 9 | 6 | 9 | 14 | 11 | 20 | 15 | 2 |
| feedback | assigned | 91 | 80 | 0 | 0 | 0 | 4 | 0 | 4 | 0 | 0 | 0 |
| feedback | free | 132 | 48 | 10 | 1 | 0 | 4 | 14 | 18 | 19 | 1 | 3 |
| closed | assigned | 96 | 75 | 1 | 0 | 0 | 2 | 3 | 2 | 0 | 0 | 0 |
| closed | free | 134 | 46 | 7 | 0 | 4 | 33 | 1 | 39 | 5 | 0 | 4 |

### Largest increases and watch case

| Arm | Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| current | assigned | hunger | 41/11 | 28.42 / 199.58 | 290 / 58 | 290 / 13 | 0 / 4 | 1058.67 / 1282.42 | 0 / 0 | 368 / 348 | 119 / 77 | 862.06 / 1028.15 | 144144.55 / 31316.16 |
| current | assigned | days | 103/1 | 8.42 / 9.75 | 0 / 6 | 0 / 1 | 0 / 0 | 3268.83 / 3309.67 | 0 / 0 | 5472 / 5630 | 61 / 50 | 1275.05 / 1204.64 | 0.0 / 34443.47 |
| current | assigned | unmet | 103/1 | 8.42 / 9.75 | 0 / 6 | 0 / 1 | 0 / 0 | 3268.83 / 3309.67 | 0 / 0 | 5472 / 5630 | 61 / 50 | 1275.05 / 1204.64 | 0.0 / 34443.47 |
| current | assigned | watch | 103/28 | 1.5 / 3.75 | 327 / 3 | 327 / 1 | 0 / 0 | 763.42 / 725.83 | 3376 / 3463 | 1647 / 683 | 245 / 109 | 705.23 / 844.0 | 132795.0 / 2816.77 |
| current | free | hunger | 101/7 | 227.83 / 305.75 | 0 / 75 | 0 / 61 | 157 / 189 | 1659.83 / 1810.08 | 0 / 0 | 1964 / 2228 | 20 / 20 | 1052.46 / 1062.07 | 0.0 / 15104.47 |
| current | free | days | 73/2 | 3.0 / 0.58 | 77 / 326 | 77 / 326 | 41 / 0 | 1029.17 / 726.58 | 0 / 0 | 1681 / 1444 | 77 / 87 | 909.21 / 710.73 | 17550.82 / 91396.46 |
| current | free | unmet | 73/2 | 3.0 / 0.58 | 77 / 326 | 77 / 326 | 41 / 0 | 1029.17 / 726.58 | 0 / 0 | 1681 / 1444 | 77 / 87 | 909.21 / 710.73 | 17550.82 / 91396.46 |
| current | free | watch | 103/28 | 106.17 / 26.25 | 339 / 337 | 339 / 337 | 96 / 171 | 1318.08 / 1007.67 | 0 / 0 | 662 / 338 | 44 / 52 | 823.0 / 866.0 | 203199.65 / 122548.52 |
| work | assigned | hunger | 103/24 | 29.58 / 154.67 | 30 / 271 | 30 / 271 | 30 / 58 | 1436.33 / 1579.33 | 0 / 0 | 2205 / 1751 | 86 / 69 | 908.0 / 862.0 | 8020.37 / 70084.91 |
| work | assigned | days | 103/24 | 29.58 / 154.67 | 30 / 271 | 30 / 271 | 30 / 58 | 1436.33 / 1579.33 | 0 / 0 | 2205 / 1751 | 86 / 69 | 908.0 / 862.0 | 8020.37 / 70084.91 |
| work | assigned | unmet | 101/27 | 14.08 / 62.67 | 305 / 319 | 202 / 319 | 70 / 65 | 1738.67 / 1911.83 | 0 / 0 | 3605 / 2398 | 134 / 92 | 928.0 / 869.37 | 68549.88 / 150504.53 |
| work | assigned | watch | 103/28 | 1.5 / 3.25 | 327 / 322 | 327 / 322 | 0 / 0 | 763.42 / 898.83 | 3376 / 3101 | 1647 / 1044 | 245 / 271 | 705.23 / 708.75 | 132795.0 / 155753.67 |
| work | free | hunger | 41/25 | 510.0 / 1289.0 | 175 / 127 | 175 / 103 | 161 / 225 | 1578.83 / 1289.0 | 0 / 0 | 1545 / 1039 | 14 / 9 | 960.1 / 873.22 | 58496.63 / 91249.14 |
| work | free | days | 102/12 | 71.75 / 289.42 | 12 / 229 | 7 / 122 | 92 / 169 | 1334.92 / 1347.75 | 0 / 20 | 2036 / 1567 | 83 / 62 | 890.06 / 841.19 | 3702.83 / 67123.37 |
| work | free | unmet | 103/12 | 73.92 / 193.75 | 203 / 273 | 203 / 273 | 74 / 80 | 1998.75 / 2999.17 | 0 / 0 | 2726 / 1905 | 90 / 92 | 1050.98 / 910.84 | 72267.74 / 378671.24 |
| work | free | watch | 103/28 | 106.17 / 199.92 | 339 / 339 | 339 / 339 | 96 / 168 | 1318.08 / 1541.67 | 0 / 0 | 662 / 619 | 44 / 35 | 823.0 / 816.0 | 203199.65 / 257022.61 |
| feedback | assigned | hunger | 102/20 | 124.5 / 297.0 | 0 / 0 | 0 / 0 | 18 / 30 | 1170.33 / 1412.75 | 0 / 0 | 890 / 626 | 26 / 31 | 985.0 / 991.0 | 0.0 / 0.0 |
| feedback | assigned | days | 41/0 | 0.08 / 31.58 | 30 / 226 | 2 / 188 | 0 / 12 | 3278.42 / 3811.92 | 0 / 0 | 6784 / 4276 | 174 / 136 | 1156.0 / 1199.92 | 87096.2 / 133284.02 |
| feedback | assigned | unmet | 1/0 | 113.75 / 203.33 | 302 / 324 | 197 / 322 | 15 / 30 | 3950.5 / 4027.5 | 0 / 0 | 2902 / 1925 | 8 / 10 | 1241.3 / 1125.46 | 110139.1 / 239165.63 |
| feedback | assigned | watch | 103/28 | 3.75 / 0.0 | 3 / 0 | 1 / 0 | 0 / 0 | 725.83 / 768.42 | 3463 / 3538 | 683 / 1268 | 109 / 181 | 844.0 / 852.0 | 2816.77 / 2632.97 |
| feedback | free | hunger | 102/28 | 264.58 / 557.17 | 200 / 263 | 83 / 151 | 188 / 232 | 1409.58 / 1357.08 | 6 / 0 | 1653 / 1059 | 21 / 19 | 936.56 / 885.63 | 30474.12 / 63185.46 |
| feedback | free | days | 101/6 | 63.67 / 50.33 | 110 / 232 | 42 / 81 | 75 / 86 | 2179.92 / 1928.17 | 0 / 0 | 2105 / 1705 | 185 / 140 | 1081.87 / 1054.0 | 29908.74 / 41863.99 |
| feedback | free | unmet | 41/14 | 68.33 / 177.0 | 313 / 305 | 313 / 305 | 174 / 220 | 1332.83 / 1880.0 | 6 / 0 | 1595 / 1362 | 38 / 36 | 951.13 / 887.52 | 79154.43 / 233331.56 |
| feedback | free | watch | 103/28 | 26.25 / 48.83 | 337 / 339 | 337 / 339 | 171 / 152 | 1007.67 / 1157.58 | 0 / 0 | 338 / 219 | 52 / 28 | 866.0 / 858.0 | 122548.52 / 172232.18 |
| closed | assigned | hunger | 102/20 | 124.5 / 412.58 | 0 / 0 | 0 / 0 | 18 / 57 | 1170.33 / 1322.0 | 0 / 0 | 890 / 599 | 26 / 16 | 985.0 / 968.0 | 0.0 / 0.0 |
| closed | assigned | days | 41/0 | 0.08 / 54.58 | 30 / 260 | 2 / 59 | 0 / 29 | 3278.42 / 3751.17 | 0 / 0 | 6784 / 3883 | 174 / 133 | 1156.0 / 1212.46 | 87096.2 / 110776.68 |
| closed | assigned | unmet | 41/4 | 27.08 / 107.33 | 24 / 124 | 8 / 43 | 6 / 22 | 3464.58 / 3705.83 | 0 / 0 | 3519 / 2002 | 83 / 25 | 1251.48 / 1258.36 | 24905.52 / 60922.13 |
| closed | assigned | watch | 103/28 | 3.75 / 0.42 | 3 / 3 | 1 / 1 | 0 / 0 | 725.83 / 731.83 | 3463 / 3373 | 683 / 1161 | 109 / 155 | 844.0 / 831.0 | 2816.77 / 2096.89 |
| closed | free | hunger | 73/19 | 96.25 / 1734.58 | 204 / 242 | 144 / 242 | 22 / 92 | 878.25 / 1615.92 | 0 / 0 | 10528 / 6158 | 0 / 0 | 840.26 / 683.57 | 33992.94 / 324447.47 |
| closed | free | days | 73/20 | 74.67 / 122.5 | 0 / 194 | 0 / 129 | 52 / 177 | 2043.75 / 2086.0 | 0 / 0 | 2810 / 1798 | 260 / 152 | 1032.85 / 1000.0 | 0.0 / 31259.14 |
| closed | free | unmet | 73/19 | 96.25 / 1734.58 | 204 / 242 | 144 / 242 | 22 / 92 | 878.25 / 1615.92 | 0 / 0 | 10528 / 6158 | 0 / 0 | 840.26 / 683.57 | 33992.94 / 324447.47 |
| closed | free | watch | 103/28 | 26.25 / 96.83 | 337 / 331 | 337 / 331 | 171 / 185 | 1007.67 / 1075.58 | 0 / 0 | 338 / 212 | 52 / 24 | 866.0 / 860.0 | 122548.52 / 165662.76 |

### World results and cumulative exposure at 7, 30 and 365 days

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | v10 | 5.33 / 9.33 / 362.5 | 0 / 1 / 10 | 10 | 7 | 4.7 | 0.66 | 57761 | 43770 | 11640 | 6.43 | 4288 | – | hunger |
| assigned | 1 | current | 5.33 / 9.25 / 334.33 | 0 / 0 / 7 | 1 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 6.44 | 4403 | 28 | hunger |
| assigned | 41 | v10 | 1.0 / 75.75 / 873.25 | 0 / 1 / 13 | 13 | 8 | 8.05 | 0.719 | 58196 | 41875 | 10404 | 6.3 | 3658 | – | poverty |
| assigned | 41 | current | 1.0 / 51.17 / 590.58 | 0 / 1 / 4 | 2 | 0 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 6.29 | 3373 | 25 | poverty |
| assigned | 73 | v10 | 0.33 / 27.17 / 589.33 | 0 / 1 / 10 | 10 | 6 | 8.04 | 0.71 | 58074 | 42879 | 11307 | 6.33 | 3733 | – | poverty hunger |
| assigned | 73 | current | 0.33 / 84.17 / 620.08 | 0 / 1 / 6 | 2 | 0 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 6.38 | 4015 | 19 | poverty |
| assigned | 101 | v10 | 2.58 / 27.42 / 638.08 | 0 / 1 / 7 | 6 | 5 | 4.61 | 0.682 | 58644 | 44106 | 11681 | 6.15 | 4319 | – | hunger |
| assigned | 101 | current | 2.58 / 23.5 / 746.75 | 0 / 1 / 5 | 2 | 0 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 6.11 | 4216 | 20 | hunger |
| assigned | 102 | v10 | 0.0 / 10.92 / 653.92 | 0 / 2 / 6 | 6 | 5 | 3.74 | 0.669 | 58006 | 42537 | 10415 | 6.5 | 4070 | – | hunger |
| assigned | 102 | current | 0.0 / 5.75 / 322.17 | 0 / 1 / 3 | 1 | 0 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 6.52 | 4099 | 19 | hunger |
| assigned | 103 | v10 | 0.33 / 28.08 / 246.0 | 0 / 1 / 12 | 12 | 8 | 4.47 | 0.661 | 58155 | 43191 | 11706 | 6.21 | 3631 | – | pass |
| assigned | 103 | current | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | 18 | hunger |
| free | 1 | v10 | 0.17 / 23.92 / 8532.5 | 0 / 1 / 23 | 21 | 22 | 37.91 | 0.733 | 48861 | 38773 | 9877 | 6.54 | 1097 | – | poverty hunger |
| free | 1 | current | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | 29 | poverty hunger |
| free | 41 | v10 | 0.08 / 80.83 / 7143.75 | 0 / 2 / 25 | 24 | 22 | 37.86 | 0.873 | 49177 | 37598 | 9492 | 6.68 | 998 | – | poverty inequality hunger |
| free | 41 | current | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | 25 | poverty inequality hunger |
| free | 73 | v10 | 0.33 / 29.5 / 5206.0 | 0 / 2 / 15 | 15 | 13 | 34.83 | 0.776 | 49126 | 38370 | 8847 | 6.71 | 1162 | – | poverty inequality hunger |
| free | 73 | current | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | 28 | poverty inequality hunger |
| free | 101 | v10 | 0.08 / 8.42 / 9635.17 | 0 / 0 / 18 | 17 | 18 | 40.41 | 0.733 | 49256 | 38228 | 8867 | 6.53 | 1147 | – | poverty hunger |
| free | 101 | current | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | 40 | poverty hunger |
| free | 102 | v10 | 0.08 / 0.92 / 6858.33 | 0 / 1 / 16 | 16 | 15 | 32.55 | 0.795 | 49390 | 38886 | 9479 | 6.76 | 1129 | – | poverty inequality hunger |
| free | 102 | current | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | 28 | poverty inequality hunger |
| free | 103 | v10 | 1.33 / 38.0 / 5871.33 | 0 / 3 / 21 | 21 | 16 | 34.58 | 0.821 | 49206 | 38342 | 9892 | 6.67 | 1123 | – | poverty inequality hunger |
| free | 103 | current | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | 26 | poverty inequality hunger |
| assigned | 1 | work | 5.33 / 9.33 / 518.83 | 0 / 1 / 10 | 9 | 9 | 4.91 | 0.673 | 58013 | 42551 | 10090 | 6.45 | 4228 | 28 | hunger |
| assigned | 41 | work | 1.0 / 75.75 / 671.08 | 0 / 1 / 12 | 12 | 8 | 7.46 | 0.719 | 58168 | 41101 | 9640 | 6.34 | 3460 | 34 | poverty |
| assigned | 73 | work | 0.33 / 27.17 / 897.25 | 0 / 1 / 9 | 9 | 7 | 7.8 | 0.709 | 58131 | 42710 | 10980 | 6.33 | 3803 | 30 | poverty hunger |
| assigned | 101 | work | 2.58 / 27.58 / 943.17 | 0 / 1 / 6 | 6 | 5 | 4.2 | 0.681 | 58635 | 43474 | 11224 | 6.2 | 4171 | 25 | hunger |
| assigned | 102 | work | 0.0 / 4.67 / 651.25 | 0 / 2 / 6 | 6 | 6 | 3.3 | 0.661 | 58036 | 41579 | 9835 | 6.53 | 4212 | 20 | hunger |
| assigned | 103 | work | 0.33 / 43.83 / 736.0 | 0 / 1 / 13 | 13 | 8 | 5.04 | 0.666 | 58438 | 42123 | 10906 | 6.21 | 3402 | 28 | poverty hunger |
| free | 1 | work | 0.17 / 23.92 / 9700.92 | 0 / 1 / 20 | 20 | 20 | 41.53 | 0.72 | 48998 | 37399 | 8901 | 6.52 | 1045 | 29 | poverty hunger |
| free | 41 | work | 0.08 / 69.42 / 12081.83 | 0 / 2 / 24 | 24 | 24 | 43.96 | 0.883 | 49283 | 34725 | 7616 | 6.63 | 931 | 27 | poverty inequality hunger |
| free | 73 | work | 0.33 / 41.42 / 4367.25 | 0 / 1 / 12 | 12 | 9 | 29.84 | 0.797 | 49083 | 38031 | 8303 | 6.8 | 1129 | 28 | poverty inequality hunger |
| free | 101 | work | 0.08 / 8.42 / 8566.92 | 0 / 0 / 14 | 14 | 12 | 38.43 | 0.685 | 49334 | 37939 | 8407 | 6.49 | 1100 | 40 | poverty hunger |
| free | 102 | work | 0.08 / 1.58 / 8442.83 | 0 / 1 / 18 | 18 | 11 | 42.58 | 0.641 | 49091 | 37458 | 8489 | 6.38 | 961 | 28 | poverty hunger |
| free | 103 | work | 1.33 / 36.67 / 8360.58 | 0 / 3 / 21 | 21 | 21 | 36.06 | 0.801 | 49336 | 36398 | 8611 | 6.59 | 1065 | 25 | poverty inequality hunger |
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
| assigned | 1 | closed | 5.33 / 13.08 / 362.75 | 0 / 1 / 7 | 2 | 1 | 4.22 | 0.604 | 57542 | 43906 | 11202 | 6.45 | 4382 | 7 | hunger |
| assigned | 41 | closed | 1.0 / 67.08 / 682.33 | 0 / 1 / 7 | 2 | 1 | 6.74 | 0.687 | 58150 | 41675 | 9558 | 6.31 | 3218 | 7 | poverty |
| assigned | 73 | closed | 0.33 / 62.83 / 670.42 | 0 / 1 / 5 | 1 | 1 | 6.64 | 0.649 | 57843 | 42683 | 10525 | 6.29 | 3717 | 7 | poverty |
| assigned | 101 | closed | 2.58 / 39.92 / 665.75 | 0 / 1 / 5 | 1 | 0 | 5.4 | 0.645 | 58651 | 44194 | 11571 | 6.15 | 4009 | 7 | poverty hunger |
| assigned | 102 | closed | 0.0 / 5.42 / 929.42 | 0 / 1 / 4 | 1 | 0 | 4.76 | 0.624 | 58101 | 43074 | 10803 | 6.49 | 3977 | 7 | hunger |
| assigned | 103 | closed | 0.33 / 36.25 / 528.42 | 0 / 1 / 7 | 1 | 1 | 5.25 | 0.614 | 58184 | 43262 | 11666 | 6.17 | 3089 | 7 | poverty hunger |
| free | 1 | closed | 0.17 / 3.42 / 5030.42 | 0 / 0 / 30 | 30 | 30 | 62.16 | 0.795 | 47090 | 41818 | 13170 | 6.37 | 713 | 7 | poverty inequality hunger |
| free | 41 | closed | 0.08 / 115.08 / 2483.58 | 0 / 3 / 27 | 27 | 26 | 43.48 | 0.745 | 46807 | 40850 | 11639 | 6.66 | 675 | 7 | poverty hunger |
| free | 73 | closed | 0.33 / 27.75 / 6838.67 | 0 / 1 / 30 | 30 | 29 | 53.11 | 0.776 | 47983 | 39312 | 11028 | 6.75 | 729 | 7 | poverty inequality hunger |
| free | 101 | closed | 0.08 / 5.25 / 8818.5 | 0 / 1 / 29 | 28 | 25 | 60.77 | 0.76 | 48701 | 39327 | 10585 | 6.51 | 731 | 7 | poverty inequality hunger |
| free | 102 | closed | 0.08 / 26.67 / 5155.08 | 0 / 1 / 25 | 25 | 16 | 54.05 | 0.736 | 48737 | 39885 | 10659 | 6.53 | 685 | 14 | poverty hunger |
| free | 103 | closed | 1.33 / 13.25 / 4066.83 | 0 / 1 / 30 | 30 | 29 | 56.93 | 0.745 | 46039 | 41157 | 13070 | 6.52 | 705 | 7 | poverty hunger |

### Entrants into H or D and individual losses of 365 hours or more

| Arm | Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|---|
| current | free | 1/4 | 2 / 86 | 2 / 86 | 147.33 / 58.75 | 186 / 104 | 0 / 0 | 18 / 24 |
| current | free | 1/6 | 0 / 45 | 0 / 45 | 217.17 / 135.25 | 123 / 124 | 0 / 0 | 28 / 17 |
| current | free | 1/9 | 0 / 125 | 0 / 125 | 289.42 / 60.33 | 158 / 99 | 0 / 0 | 30 / 58 |
| current | free | 1/17 | 0 / 95 | 0 / 95 | 305.25 / 59.08 | 123 / 115 | 0 / 0 | 29 / 33 |
| current | free | 1/23 | 3 / 42 | 3 / 20 | 186.83 / 60.08 | 176 / 89 | 0 / 0 | 34 / 39 |
| current | free | 1/28 | 0 / 42 | 0 / 42 | 154.67 / 122.0 | 105 / 113 | 0 / 12 | 46 / 24 |
| current | free | 41/5 | 0 / 118 | 0 / 113 | 177.42 / 76.5 | 198 / 120 | 0 / 0 | 12 / 22 |
| current | free | 41/17 | 3 / 137 | 3 / 51 | 545.67 / 188.75 | 129 / 114 | 0 / 0 | 22 / 38 |
| current | free | 73/11 | 0 / 62 | 0 / 28 | 225.17 / 88.33 | 187 / 86 | 0 / 0 | 11 / 21 |
| current | free | 73/14 | 0 / 145 | 0 / 44 | 275.92 / 235.75 | 175 / 102 | 0 / 0 | 7 / 16 |
| current | free | 101/0 | 0 / 35 | 0 / 35 | 89.17 / 42.5 | 173 / 103 | 0 / 0 | 24 / 53 |
| current | free | 101/7 | 0 / 75 | 0 / 61 | 227.83 / 305.75 | 157 / 189 | 0 / 0 | 20 / 20 |
| current | free | 101/9 | 0 / 25 | 0 / 17 | 357.92 / 239.67 | 175 / 177 | 0 / 0 | 30 / 29 |
| current | free | 101/13 | 0 / 29 | 0 / 29 | 150.17 / 163.33 | 159 / 105 | 0 / 0 | 24 / 23 |
| current | free | 101/15 | 0 / 29 | 0 / 18 | 303.58 / 188.83 | 138 / 178 | 0 / 0 | 17 / 15 |
| current | free | 102/2 | 0 / 46 | 0 / 18 | 82.58 / 60.67 | 68 / 35 | 0 / 0 | 50 / 55 |
| current | free | 102/9 | 0 / 51 | 0 / 32 | 263.08 / 94.83 | 244 / 109 | 0 / 0 | 12 / 36 |
| current | free | 102/16 | 0 / 69 | 0 / 24 | 275.42 / 148.67 | 119 / 176 | 0 / 0 | 28 / 13 |
| current | free | 102/20 | 0 / 38 | 0 / 16 | 214.75 / 185.33 | 79 / 99 | 0 / 0 | 1 / 1 |
| current | free | 103/2 | 0 / 143 | 0 / 39 | 13.92 / 60.17 | 76 / 112 | 0 / 0 | 46 / 28 |
| current | free | 103/3 | 0 / 39 | 0 / 26 | 18.58 / 3.5 | 129 / 56 | 0 / 0 | 45 / 61 |
| current | free | 103/7 | 0 / 96 | 0 / 32 | 91.08 / 72.75 | 121 / 118 | 0 / 0 | 30 / 42 |
| current | free | 103/8 | 0 / 132 | 0 / 47 | 22.0 / 7.83 | 155 / 88 | 0 / 0 | 34 / 56 |
| current | free | 103/26 | 0 / 171 | 0 / 136 | 210.67 / 82.42 | 119 / 121 | 0 / 0 | 41 / 49 |
| current | free | 103/27 | 0 / 225 | 0 / 37 | 486.92 / 217.42 | 176 / 173 | 0 / 0 | 11 / 26 |
| work | assigned | 41/14 | 0 / 95 | 0 / 95 | 0.0 / 1.0 | 0 / 7 | 0 / 0 | 268 / 205 |
| work | assigned | 41/16 | 0 / 30 | 0 / 23 | 2.0 / 5.17 | 8 / 19 | 0 / 0 | 176 / 144 |
| work | assigned | 102/12 | 0 / 32 | 0 / 32 | 0.0 / 0.0 | 0 / 2 | 0 / 0 | 125 / 130 |
| work | assigned | 103/1 | 0 / 193 | 0 / 132 | 8.42 / 11.25 | 0 / 4 | 0 / 0 | 61 / 64 |
| work | free | 1/4 | 2 / 19 | 2 / 19 | 147.33 / 131.33 | 186 / 165 | 0 / 0 | 18 / 30 |
| work | free | 1/9 | 0 / 100 | 0 / 100 | 289.42 / 288.75 | 158 / 141 | 0 / 0 | 30 / 30 |
| work | free | 1/19 | 264 / 280 | 181 / 215 | 254.58 / 522.58 | 200 / 167 | 0 / 0 | 25 / 19 |
| work | free | 1/27 | 323 / 338 | 164 / 338 | 310.33 / 449.17 | 221 / 242 | 0 / 0 | 16 / 12 |
| work | free | 41/12 | 0 / 0 | 0 / 0 | 216.83 / 455.5 | 169 / 194 | 0 / 0 | 13 / 10 |
| work | free | 41/16 | 329 / 317 | 329 / 317 | 251.17 / 479.58 | 134 / 183 | 0 / 0 | 19 / 26 |
| work | free | 41/19 | 297 / 176 | 297 / 176 | 217.42 / 398.83 | 142 / 191 | 0 / 0 | 23 / 17 |
| work | free | 41/20 | 327 / 327 | 327 / 327 | 274.25 / 420.75 | 205 / 219 | 0 / 0 | 9 / 18 |
| work | free | 41/21 | 205 / 166 | 60 / 83 | 328.0 / 959.5 | 149 / 243 | 0 / 0 | 22 / 32 |
| work | free | 41/22 | 298 / 320 | 298 / 320 | 285.58 / 734.5 | 182 / 233 | 0 / 0 | 24 / 20 |
| work | free | 41/23 | 294 / 156 | 294 / 94 | 217.92 / 426.5 | 131 / 158 | 0 / 0 | 80 / 93 |
| work | free | 41/25 | 175 / 127 | 175 / 103 | 510.0 / 1289.0 | 161 / 225 | 0 / 0 | 14 / 9 |
| work | free | 41/28 | 341 / 341 | 341 / 341 | 214.75 / 433.25 | 139 / 211 | 0 / 0 | 46 / 35 |
| work | free | 73/23 | 268 / 215 | 177 / 121 | 353.42 / 370.08 | 178 / 232 | 0 / 0 | 14 / 11 |
| work | free | 73/26 | 0 / 0 | 0 / 0 | 312.92 / 380.25 | 194 / 181 | 0 / 0 | 18 / 13 |
| work | free | 101/15 | 0 / 72 | 0 / 55 | 303.58 / 487.42 | 138 / 175 | 0 / 0 | 17 / 15 |
| work | free | 101/27 | 322 / 299 | 322 / 194 | 626.25 / 1255.17 | 71 / 65 | 0 / 0 | 0 / 0 |
| work | free | 102/2 | 0 / 80 | 0 / 71 | 82.58 / 132.17 | 68 / 136 | 0 / 19 | 50 / 56 |
| work | free | 102/9 | 0 / 162 | 0 / 142 | 263.08 / 365.67 | 244 / 207 | 0 / 0 | 12 / 18 |
| work | free | 102/11 | 0 / 0 | 0 / 0 | 199.17 / 464.42 | 122 / 153 | 7 / 13 | 48 / 55 |
| work | free | 102/13 | 54 / 184 | 54 / 184 | 249.42 / 406.33 | 142 / 165 | 0 / 19 | 43 / 71 |
| work | free | 102/15 | 319 / 312 | 319 / 312 | 313.0 / 516.0 | 220 / 221 | 0 / 0 | 14 / 23 |
| work | free | 102/16 | 0 / 148 | 0 / 102 | 275.42 / 249.67 | 119 / 162 | 0 / 14 | 28 / 18 |
| work | free | 102/21 | 0 / 69 | 0 / 69 | 363.58 / 690.17 | 163 / 173 | 7 / 14 | 40 / 45 |
| work | free | 102/24 | 89 / 0 | 89 / 0 | 274.83 / 501.08 | 102 / 185 | 0 / 25 | 33 / 17 |
| work | free | 103/19 | 282 / 283 | 278 / 283 | 272.33 / 380.08 | 109 / 184 | 0 / 0 | 32 / 32 |
| work | free | 103/20 | 328 / 321 | 328 / 321 | 172.0 / 579.92 | 112 / 147 | 0 / 0 | 21 / 13 |
| work | free | 103/26 | 0 / 75 | 0 / 75 | 210.67 / 95.67 | 119 / 53 | 0 / 0 | 41 / 53 |
| work | free | 103/27 | 0 / 200 | 0 / 145 | 486.92 / 903.33 | 176 / 181 | 0 / 0 | 11 / 19 |
| work | free | 103/29 | 234 / 282 | 124 / 267 | 314.92 / 369.08 | 121 / 179 | 0 / 0 | 17 / 15 |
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
| closed | assigned | 1/2 | 3 / 28 | 2 / 11 | 13.75 / 56.75 | 0 / 0 | 0 / 0 | 48 / 61 |
| closed | assigned | 41/0 | 30 / 260 | 2 / 59 | 0.08 / 54.58 | 0 / 29 | 0 / 0 | 174 / 133 |
| closed | assigned | 102/20 | 0 / 0 | 0 / 0 | 124.5 / 412.58 | 18 / 57 | 0 / 0 | 26 / 16 |
| closed | free | 1/2 | 0 / 118 | 0 / 60 | 110.08 / 241.25 | 105 / 205 | 0 / 0 | 51 / 46 |
| closed | free | 1/12 | 0 / 110 | 0 / 55 | 93.58 / 254.42 | 119 / 213 | 0 / 0 | 130 / 86 |
| closed | free | 1/24 | 0 / 147 | 0 / 76 | 282.75 / 243.17 | 123 / 228 | 0 / 0 | 8 / 6 |
| closed | free | 1/26 | 298 / 305 | 153 / 305 | 333.75 / 970.17 | 75 / 142 | 0 / 0 | 0 / 0 |
| closed | free | 41/2 | 0 / 55 | 0 / 33 | 5.58 / 15.17 | 128 / 86 | 0 / 0 | 18 / 17 |
| closed | free | 41/3 | 0 / 8 | 0 / 8 | 12.42 / 13.83 | 64 / 98 | 0 / 0 | 53 / 39 |
| closed | free | 73/0 | 0 / 122 | 0 / 122 | 2.83 / 50.0 | 40 / 145 | 0 / 0 | 9 / 17 |
| closed | free | 73/1 | 0 / 56 | 0 / 36 | 4.33 / 73.58 | 32 / 147 | 0 / 0 | 35 / 21 |
| closed | free | 73/3 | 0 / 115 | 0 / 103 | 33.42 / 100.75 | 71 / 104 | 0 / 0 | 6 / 14 |
| closed | free | 73/4 | 0 / 90 | 0 / 44 | 0.0 / 20.58 | 31 / 170 | 0 / 0 | 82 / 60 |
| closed | free | 73/5 | 0 / 109 | 0 / 81 | 9.92 / 49.5 | 51 / 179 | 0 / 0 | 44 / 16 |
| closed | free | 73/6 | 0 / 145 | 0 / 145 | 19.33 / 93.42 | 56 / 163 | 0 / 0 | 54 / 36 |
| closed | free | 73/7 | 0 / 110 | 0 / 110 | 56.25 / 183.42 | 77 / 171 | 0 / 0 | 21 / 11 |
| closed | free | 73/8 | 0 / 100 | 0 / 100 | 37.25 / 194.75 | 24 / 139 | 0 / 0 | 143 / 101 |
| closed | free | 73/12 | 0 / 77 | 0 / 77 | 29.5 / 182.58 | 100 / 256 | 0 / 0 | 17 / 8 |
| closed | free | 73/15 | 0 / 85 | 0 / 54 | 109.33 / 240.0 | 137 / 141 | 0 / 0 | 34 / 23 |
| closed | free | 73/18 | 161 / 180 | 64 / 167 | 232.75 / 415.08 | 224 / 278 | 0 / 0 | 7 / 3 |
| closed | free | 73/19 | 204 / 242 | 144 / 242 | 96.25 / 1734.58 | 22 / 92 | 0 / 0 | 0 / 0 |
| closed | free | 73/20 | 0 / 194 | 0 / 129 | 74.67 / 122.5 | 52 / 177 | 0 / 0 | 260 / 152 |
| closed | free | 73/26 | 0 / 106 | 0 / 89 | 348.92 / 260.83 | 160 / 262 | 0 / 0 | 13 / 2 |
| closed | free | 73/28 | 0 / 11 | 0 / 11 | 296.58 / 567.08 | 262 / 76 | 14 / 0 | 6 / 4 |
| closed | free | 101/5 | 0 / 119 | 0 / 48 | 23.5 / 140.92 | 125 / 214 | 0 / 0 | 45 / 38 |
| closed | free | 101/10 | 0 / 64 | 0 / 38 | 349.0 / 342.5 | 234 / 231 | 0 / 0 | 5 / 14 |
| closed | free | 101/11 | 4 / 96 | 3 / 27 | 164.42 / 234.75 | 151 / 221 | 0 / 0 | 8 / 8 |
| closed | free | 101/17 | 0 / 73 | 0 / 29 | 75.08 / 218.25 | 80 / 123 | 0 / 0 | 38 / 32 |
| closed | free | 101/19 | 0 / 142 | 0 / 142 | 263.67 / 760.75 | 112 / 252 | 0 / 0 | 18 / 13 |
| closed | free | 101/22 | 97 / 154 | 73 / 52 | 237.92 / 533.83 | 150 / 246 | 0 / 0 | 49 / 18 |
| closed | free | 101/23 | 0 / 37 | 0 / 22 | 447.75 / 390.42 | 153 / 265 | 0 / 0 | 20 / 12 |
| closed | free | 101/25 | 0 / 6 | 0 / 6 | 201.67 / 380.83 | 96 / 199 | 0 / 0 | 18 / 12 |
| closed | free | 101/27 | 288 / 312 | 153 / 237 | 493.17 / 1522.42 | 93 / 144 | 0 / 0 | 0 / 0 |
| closed | free | 101/29 | 0 / 7 | 0 / 7 | 381.83 / 601.0 | 261 / 112 | 0 / 0 | 13 / 6 |
| closed | free | 102/3 | 0 / 96 | 0 / 22 | 64.58 / 99.0 | 144 / 208 | 0 / 0 | 36 / 19 |
| closed | free | 102/11 | 0 / 44 | 0 / 39 | 76.0 / 299.83 | 137 / 217 | 7 / 7 | 39 / 36 |
| closed | free | 102/17 | 0 / 9 | 0 / 9 | 135.17 / 96.58 | 54 / 131 | 0 / 0 | 22 / 13 |
| closed | free | 102/21 | 0 / 63 | 0 / 22 | 202.42 / 275.0 | 116 / 261 | 7 / 7 | 35 / 25 |
| closed | free | 102/23 | 0 / 69 | 0 / 24 | 169.92 / 279.0 | 125 / 147 | 0 / 0 | 51 / 37 |
| closed | free | 103/5 | 0 / 127 | 0 / 87 | 40.75 / 191.58 | 96 / 220 | 0 / 0 | 38 / 11 |
| closed | free | 103/6 | 0 / 103 | 0 / 36 | 63.33 / 85.0 | 63 / 118 | 0 / 0 | 0 / 0 |
| closed | free | 103/14 | 0 / 137 | 0 / 55 | 114.25 / 295.0 | 107 / 195 | 0 / 0 | 21 / 12 |
