# Nutrition calibration for Society Lab (#3326)

Use [v10](../../../docs/society-village.md#current-v10) at
`c13a99fb437136f6aba38bf719d85ad9f718d523`. This is a measurement
contract for #3327. Keep decisions, hunger thresholds, water and
economic accounting intact. Assume water available for the estimates.
There is no mortality model.

## Energy per day

Use metabolizable kcal as the accounting unit. [FAO/WHO/UNU Table 5.1](https://www.fao.org/4/y5686e/y5686e07.htm)
uses basal rates of 1,290 to 1,745 kcal/day in its worked examples.
Choose 1,500 as one game reference, or 62.5 per hour. Use the table's
ratios for sleep (1), unloaded walking (3.2) and manual farming (4.1).
Use [Annex 5](https://www.fao.org/4/Y5686E/y5686e0e.htm) for quiet
rest (1.2) and a stationary guard (standing, 1.4). A walking guard
pays for walking only. Standing service with light loads could use
the table's composite 2.2. A job title alone cannot identify effort.

For disjoint activities covering a day, charge 1,500 plus
62.5 × sum(hours × (ratio − 1)). Equivalently charge the full ratio
for each interval without a separate base. Use elapsed simulation
time, including sleep and travel, across midnight and interruptions.
Do not add a separate digestion surcharge to this approximation.

| Example | Sleep h | Rest h | Walk h | Post h | Field h | kcal | Portions at 800 / 1,000 / 1,200 kcal |
|---|---:|---:|---:|---:|---:|---:|---|
| Quiet | 8 | 16 | 0 | 0 | 0 | 1,700 | 2.13 / 1.70 / 1.42 |
| Errands | 8 | 14 | 2 | 0 | 0 | 1,950 | 2.44 / 1.95 / 1.63 |
| Guard | 8 | 6 | 2 | 8 | 0 | 2,050 | 2.56 / 2.05 / 1.71 |
| Farm | 8 | 8 | 2 | 0 | 6 | 3,037.5 | 3.80 / 3.04 / 2.53 |

These simplified days omit other work. FAO's full examples include
chores and personal care. Keep the unrounded balance across days.
At 1,000 per portion, two portions leave a guard 50 kcal short.
Three leave a field worker 37.5 short. Neither implies acute harm.

## Intake and reserve

A reference day at activity level 1.6 costs 2,400 kcal. Split it
across two to three full meal equivalents for 800–1,200 kcal per
portion, midpoint 1,000. This is a design interval. v10 lacks food
weights and composition. It assigns the same appetite increment
to a ration, a purchased meal and a full gather. Use equal energy
provisionally even when the appetite meter saturates.

- Count personal and household rations at debit and shop meals at
  settlement. Exclude bulk purchases, sales, transfers and spoiled food.
- In strict v10, each completed gathering block supplies one equivalent.
  Add cumulative partial gathering seconds divided by 1,800. For
  example, 450 seconds supply 250 kcal at the midpoint. Take daily
  differences of all four cumulative counters before conversion.
  See [decide.cpp](../../../Jivat/common/society/decide.cpp) and
  [social.cpp](../../../Jivat/common/society/social.cpp).

[The prior research](../../../docs/society-duty-meals.md#what-critical-hunger-measures)
distinguishes appetite, overlapping use of stored fuels and gradual
recovery. [Table 1 of this review](https://pmc.ncbi.nlm.nih.gov/articles/PMC12107714/)
illustrates roughly 100,000 kcal in fat for a 70 kg example.
Model only a limited accessible buffer. Preserve the earlier seven
and fourteen reference days as initial stock and capacity, respectively.
At 2,400 kcal/day these are 16,800 and 33,600 kcal. Hold both fixed
when effort changes. Scale both together by 0.5 and 1.5 to test
uncertainty (start 8,400–25,200, cap 16,800–50,400). These are game
horizons for observing repeated deficits, without an estimate of
individual body fat, survival time or clinical depletion.

## Replay

From the repository root with a built Society Lab runner, use a fresh
output directory. No external Python dependencies are required.

```sh
python3 scripts/society_village.py --runner "$RUNNER" --out "$OUT"
python3 reports/society/2026-12-30-nutrition/replay.py "$OUT"
```

[Replay](replay.py) checks daily coverage, monotone intake counters
and agreement with world totals. Update once at day close by adding
intake and subtracting expenditure, clipping at capacity. Record the
first nonpositive close for each resident. Historical rows use two
units per portion and 3, 4 or 5 units of daily cost to avoid floating
point drift. The other rows use kcal. Output lists cost, energy per
portion, start, cap, cumulative counts, annual counts in seed order
1, 41, 73, 101, 102, 103 and earliest (day, seed, slot).

## Paired observations

The prediction was unchanged journals and the historical counts below.
All twelve full Teacher strict villages matched the archived #3291
control byte for byte except for the excluded temporary event probe.
Seed 101 repeated exactly in both layouts. The [world, resident and
balance comparisons](../../../docs/society-duty-meals.md#village-outcomes)
therefore still apply, including the sole annual pass in assigned 103.
No changes to money, work, meal settlement, other needs or obligations.
The historical group with at least 365 critical hours remains 0 / 36.
There were 2 / 259 zero-intake resident-days among 65,700 per layout.

Residents ever reaching zero at a daily close, out of 180 per layout.
Each cell shows cumulative counts by day 7 / 30 / 365.

| Daily cost or portion | Start / cap | Assigned | Free |
|---|---|---|---|
| 1.5 portions/day | 7 / 14 days | 0 / 0 / 0 | 0 / 0 / 0 |
| 2 portions/day | 7 / 14 days | 0 / 0 / 1 | 0 / 0 / 4 |
| 2.5 portions/day | 7 / 14 days | 0 / 1 / 30 | 0 / 7 / 65 |
| 800 kcal/portion | 16800 / 33600 kcal | 0 / 24 / 111 | 0 / 55 / 164 |
| 1000 kcal/portion | 16800 / 33600 kcal | 0 / 0 / 17 | 0 / 3 / 39 |
| 1200 kcal/portion | 16800 / 33600 kcal | 0 / 0 / 1 | 0 / 0 / 4 |
| 1000 kcal/portion | 8400 / 16800 kcal | 0 / 8 / 27 | 0 / 22 / 62 |
| 1000 kcal/portion | 25200 / 50400 kcal | 0 / 0 / 14 | 0 / 0 / 30 |

All kcal rows impose **2,400 kcal/day on everyone**. The first three
rows reproduce #3291. The 1,200 kcal row is an exact unit conversion
of the two-portion case. None of these counts measure actual depletion.
The daily data cannot resolve within-day clipping or reconstruct
exclusive activity spans. Meal size alone changes the result enough
to preclude fitting a threshold to annual passes.

At the midpoint, slot 28 in seed 103 reaches zero first in each layout.
In assigned, 62 portions over 33 days and zero critical hours still
leave a 17,200 kcal cumulative gap. In free, 48 portions over 27 days
and 0.25 critical hours leave a 16,800 kcal gap. Both ate at least
one equivalent every day through that close. The same slot need not
have the same job. Compare actual activity for both before attributing
this to low pay or imposing a work penalty.

## Acceptance examples for #3327

For every interval reconcile
`opening + ingested − spent = closing + overflow − unmet demand`. With capacity 33,600 and zero elapsed
time, a portion at 33,000 adds 600 and spills 400 at the midpoint.
An hour of walking from 100 costs 200 and leaves 100 unmet. A trip
ending in a failed purchase still costs energy. Test split intervals,
save/resume, a meal across midnight and an interrupted gather. Require
identical outcomes for identical activity and total intake under
different meal timing away from either bound. Keep old journals and
decisions reproducible before introducing feedback in #3328.
