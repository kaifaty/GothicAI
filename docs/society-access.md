# Where meals were lost in the last month (#3287)

**Keep v9. Start with household continuity and timely retail access.**
In free villages the port reduced annual hunger from 66,499 to 43,247
hours, yet the last 30 days got worse, from 7,496 to 8,243 hours.
Only eight of 14,272 urgent menus across both current layouts offered
a retail meal. All eight led to payment. Looking only at decisions
after an offer would miss almost the entire problem. No rule changed.
The [transfer decision](society-transfer.md) stands.

## A seller loses both income and support

Free 73/19 had 28 critical spells in the final month and 840 urgent
menus. None inspected another seller or had six coins available.
There was no harvest, private wage, public pay, incoming household
food or shop revenue in that window. The resident had neither a ration
nor base meal funds for 366.25 of 366.50 critical hours. No sampled
shortage without a ration coincided with personal crop cargo or food
on this seller's shelf. Simply permitting this seller to take from
the shelf at those moments would have reached zero observed hours.

On day 336 the closed run received three portions from partner 25's
household. The financed run had no partner at the preceding close.
Shared stock first differed on day 41.
The first different daily withdrawal
was on day 173, well before the first different partner on day 302.
Thus the 38 missing portions cannot be interpreted as 38 refusals by
the same partner. The journals do not prove why the partnership ended
or that any particular export displaced food.

### Household chronology for free 73/19

First observed differences at daily close. Cells give partner slot (– if absent), shared food and coins, personal food and coins, then portions drawn from home that day. A withdrawal can include a split. The same day in another run need not represent the same partner or opportunity.

| Day | Event | Closed | Current |
|---|---|---|---|
| 41 | Different shared food | 20/2/12/1/290/0 | 20/4/12/2/272/0 |
| 173 | Different withdrawals | 20/4/2/1/4/1 | 20/4/12/2/265/0 |
| 302 | Different partner | 20/0/2/1/4/2 | –/0/0/1/3/1 |
| 335 | Snapshot | 25/0/0/0/6/1 | –/0/0/0/0/0 |
| 336 | First closing-month shortfall vs closed, Snapshot | 25/2/0/2/6/3 | –/0/0/0/0/0 |
| 365 | Snapshot | 25/0/2/0/0/1 | –/0/0/0/0/0 |

Last positive daily change, with that day's total in parentheses. Purchases cover meals and food portions. Shop sales count meal and bulk portions. Other sales sum goods and peer receipts in coins. Pay combines private wages, shift and work pay. Dashes mean no such inflow all year.

| Arm | Purchased | Shop sales | Other sales | Pay | Home food in | Last partner day |
|---|---|---|---|---|---|---|
| closed | 340 (+2) | 223 (+1) | – | – | 365 (+1) | 365 |
| current | 322 (+2) | 317 (+2) | 238 (+10) | – | 302 (+1) | 301 |

| Days 336–365 | Hunger h | Days with partner | Home in / out | Split food received | Bought | Food eaten from stock | Shop receipts | Closes without ration |
|---|---|---|---|---|---|---|---|---|
| closed | 68.08 | 30 | 38 / 1 | 0 | 4 | 59 | 0 | 17 |
| current | 366.5 | 0 | 0 / 0 | 0 | 0 | 14 | 0 | 29 |

## Protocol and limits

Freeze `97ebe2e21bd76d03d3804d0a7fd91b411d950db2`. Based on
[#3131](society-transfer.md), expect household access to diverge
before day 336 and missing prices to overlap with insufficient funds.
Matching household histories or mostly affordable quotes would
contradict these predictions. Reject the measurement on any ledger
failure or replay drift. This is a retrospective diagnosis on known
worlds. No holdouts or balance changes.

Run both [v9 commands](society-rollup.md#decision-for-3131) with
strict Teacher for 365 days on 30 residents, assigned and free,
seeds 1, 41, 73, 101, 102 and 103. Use the same four inputs for each
pair. All pre-existing files in both output trees, including daily
balances and the 7/30/365 summaries, matched the archived #3168 runs
byte for byte. Hence the [annual results](society-rollup.md#annual-comparison-and-early-hunger)
and [other needs](society-rollup.md#economic-and-other-needs) apply
unchanged. Use the same #3038 archive for fixed cohorts. Current
versus closed first differed in seed 1 on day seven at pickup.
Assigned sold four lots for 18 coins and free sold two for 19.

The original journals resolve hunger only to the day per resident.
To reproduce the finer measurement, in a disposable build include
`<cstdio>` and insert this observation just after
`hungry[npc] += Marks::Period;` in
[`societyduration.h`](../Jivat/game/societyduration.h). Save stderr
per world. No policy consumes these records.

```cpp
if(sim.traceMarket) {
  auto it = s.social.merchantFood.find(npc);
  std::fprintf(stderr,"H,%lld,%u,%d,%d,%d,%d,%d\n",
               static_cast<long long>(s.now-w.startTime()),unsigned(npc),
               int(s.social.hasRation(npc)),int(s.social.mealFunds(npc)),
               int(s.social.foodCargo[npc]),int(it==s.social.merchantFood.end()?0:it->second),
               int(bool(s.flags[npc] & Moving)));
  }
```

Group H rows by NPC and elapsed day. Each row represents five
minutes. Their sum matched every resident-day in both runs. Count
a spell at the first sample in the window or after a gap longer than
300 seconds. A continuous spell crossing into the window counts once.

## What reached the buyer

Days 336–365. One row per current world plus a separate drill-down
for 73/19 in each arm. Spells include all critical food samples.
Menus count critical food decisions with no personal or shared ration.
Offered means a meal choice was inserted. Match a meal start to the
latest menu of that resident at the same second. No start means an
offered option did not lead to an observed attempt. It cannot establish
intent. Follow each attempt to its paid or failed event in order.
Open means no recorded outcome. Paid is a settled meal, distinct from
a bulk purchase. Spells and menu events have different denominators.

| Layout | Arm | Seed | Spells | Menus | Offered | No start | Starts | Paid | Failed | Open |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 1 | 37 | 63 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | current | 41 | 55 | 255 | 2 | 0 | 2 | 2 | 0 | 0 |
| assigned | current | 73 | 19 | 37 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | current | 101 | 37 | 87 | 1 | 0 | 1 | 1 | 0 | 0 |
| assigned | current | 102 | 35 | 94 | 0 | 0 | 0 | 0 | 0 | 0 |
| assigned | current | 103 | 31 | 43 | 1 | 0 | 1 | 1 | 0 | 0 |
| free | closed | 73/19 | 15 | 122 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | current | 1 | 406 | 3565 | 1 | 0 | 1 | 1 | 0 | 0 |
| free | current | 41 | 204 | 1576 | 1 | 0 | 1 | 1 | 0 | 0 |
| free | current | 73 | 196 | 1877 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | current | 73/19 | 28 | 840 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | current | 101 | 376 | 3146 | 0 | 0 | 0 | 0 | 0 | 0 |
| free | current | 102 | 302 | 2626 | 1 | 0 | 1 | 1 | 0 | 0 |
| free | current | 103 | 153 | 903 | 1 | 0 | 1 | 1 | 0 | 0 |

## Exposure in critical hours

For each hungry sample at time t with no ration, use only the last
menu of that NPC in (t − 300 seconds, t]. Require it to be urgent.
Assign the sample once to no stocked quote, quote above personal plus
pooled funds, or affordable quote. Everything else stays unexplained
(residual), including hungry samples with a ration. A promptly settled
meal can leave no critical sample at all. Never multiply menu counts
by time. For 73/19 only 65.83 hours followed an urgent decision this
closely. The remaining 300.67 hours cannot be charged to a seller.

Short means below six coins. No price and short uses menu funds.
Short at sample, cargo and own shelf use the sample state without a
ration. A seller's merchandise is distinct from a personal ration.
Stock alone establishes neither ownership rights nor a legal action.

| Layout | Arm | Seed | Total | No price | Too dear | Affordable | Residual | No price and short | Short at sample | Cargo | Own shelf |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 1 | 49.25 | 4.25 | 0.00 | 0.00 | 45.00 | 3.50 | 35.08 | 3.58 | 0.00 |
| assigned | current | 41 | 107.92 | 15.92 | 1.33 | 0.00 | 90.67 | 14.50 | 82.42 | 0.00 | 0.00 |
| assigned | current | 73 | 25.83 | 2.67 | 0.00 | 0.00 | 23.17 | 1.75 | 13.00 | 8.08 | 0.00 |
| assigned | current | 101 | 56.25 | 6.08 | 0.00 | 0.00 | 50.17 | 4.25 | 31.58 | 5.58 | 0.00 |
| assigned | current | 102 | 63.17 | 6.92 | 0.00 | 0.00 | 56.25 | 3.75 | 29.83 | 1.25 | 0.00 |
| assigned | current | 103 | 29.83 | 2.33 | 0.25 | 0.00 | 27.25 | 2.17 | 20.25 | 0.00 | 0.00 |
| free | closed | 73/19 | 68.08 | 9.58 | 0.00 | 0.00 | 58.50 | 8.50 | 57.33 | 0.00 | 0.00 |
| free | current | 1 | 1968.50 | 258.00 | 9.75 | 0.00 | 1700.75 | 229.58 | 1722.67 | 235.58 | 209.17 |
| free | current | 41 | 885.25 | 113.67 | 4.92 | 0.00 | 766.67 | 91.92 | 704.92 | 112.42 | 22.00 |
| free | current | 73 | 1047.08 | 145.00 | 0.00 | 0.00 | 902.08 | 138.25 | 954.92 | 52.92 | 0.00 |
| free | current | 73/19 | 366.50 | 65.83 | 0.00 | 0.00 | 300.67 | 65.83 | 366.25 | 0.00 | 0.00 |
| free | current | 101 | 2146.42 | 229.83 | 9.92 | 0.00 | 1906.67 | 213.00 | 1908.75 | 128.33 | 162.67 |
| free | current | 102 | 1658.17 | 187.08 | 11.83 | 0.00 | 1459.25 | 166.75 | 1429.67 | 132.17 | 21.08 |
| free | current | 103 | 537.92 | 63.92 | 4.25 | 0.00 | 469.75 | 52.00 | 423.75 | 64.25 | 4.17 |

The following no-price indicators overlap across examined sellers.
No seller means no inspected merchant in the candidate loop. Closed
includes inactive, moving or sleeping sellers. Travel counts no route
or over-budget travel. Veto is personal refusal. Locality is the
remaining availability filter. Empty proxy requires more inspected
shops than these exclusions combined and no quota flag. It suggests
empty stock but cannot resolve a separate municipal counter check.
No price never proves a village-wide stockout. Ration and moving
use all critical samples. Moving does not imply a failed shopping trip.

| Layout | Arm | Total | No price | No seller | Closed | Travel | Veto | Locality | Empty proxy | No price and short | Too dear | Affordable | Residual | Ration | Moving |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | closed | 472.00 | 50.83 | 0.00 | 31.17 | 0.00 | 13.92 | 36.42 | 1.42 | 30.00 | 2.33 | 0.00 | 418.83 | 56.25 | 16.83 |
| assigned | current | 332.25 | 38.17 | 0.00 | 25.00 | 0.00 | 13.08 | 24.92 | 1.00 | 29.92 | 1.58 | 0.00 | 292.50 | 60.58 | 12.00 |
| free | closed | 7496.33 | 913.00 | 111.00 | 312.67 | 0.00 | 26.83 | 427.00 | 35.50 | 792.00 | 10.33 | 0.00 | 6573.00 | 352.92 | 428.08 |
| free | current | 8243.33 | 997.50 | 147.67 | 362.33 | 0.00 | 33.67 | 448.67 | 5.17 | 891.50 | 40.67 | 0.00 | 7205.17 | 334.17 | 486.17 |

## Who bore the loss

Free 41/18 became severe despite receiving more household food.
Free 41/27 had a partner throughout the final month yet bought fewer
portions. Free 101/27 improved despite having only two purchased
portions that month. Assigned 41/4 gained over the year but lost
42.42 hours in the last month. Assigned 103 missed its trend by
1.75 hours. Slot 18 alone worsened by five hours between opening and
closing months, though its closing result improved against closure.
These are different comparisons. Annual totals can conceal late losses.

Each slash separates days 1–30 and 336–365. Groups overlap. Original zero and original net buyers use #3038 annual harvest and purchases. Net buyers bought more portions than twice their local lots sold. New zero harvested in reference but had no harvest in v9. Closing partners had a partner at one or more final-month closes under closure. Compare the same residents across all arms. Worse counts more final-month hunger in v9 than under closure. Severe counts at least 365 annual critical hours in v9.

| Layout | Group | N | Reference h | Closed h | v9 h | Worse | Severe |
|---|---|---|---|---|---|---|---|
| assigned | Original zero | 12 | 1.50 / 0.08 | 2.83 / 0.33 | 0.50 / 0.42 | 2 | 0 |
| assigned | New zero | 0 | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 | 0 | 0 |
| assigned | Original buyers | 47 | 30.67 / 1381.67 | 17.83 / 171.42 | 15.42 / 139.75 | 15 | 0 |
| assigned | Closing partners | 148 | 863.25 / 1832.00 | 150.08 / 198.00 | 156.58 / 152.33 | 45 | 0 |
| assigned | World 103 | 30 | 140.25 / 799.42 | 35.83 / 82.33 | 28.08 / 29.83 | 9 | 0 |
| free | Original zero | 0 | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 | 0 | 0 |
| free | New zero | 3 | 0.00 / 1703.83 | 0.42 / 93.83 | 0.00 / 393.75 | 2 | 1 |
| free | Original buyers | 42 | 166.58 / 24894.25 | 16.83 / 1485.25 | 12.50 / 1962.42 | 20 | 6 |
| free | Closing partners | 125 | 322.75 / 69553.33 | 169.17 / 5656.25 | 138.33 / 6015.83 | 58 | 28 |
| free | World 103 | 30 | 117.25 / 16669.75 | 24.17 / 1228.42 | 38.00 / 537.92 | 5 | 7 |

Arrows compare closed → v9. The 103 rows follow the worst v9 closing slot in each layout. Partner and empty count closes with a partner and without an accessible ration respectively. Short is the subset of empty closes below the base meal price including shared cash. Home receipts and purchases count portions.

| Layout | Seed/slot | Closed h | v9 h | Year h | Partner | Home receipts | Bought | Empty | Short |
|---|---|---|---|---|---|---|---|---|---|
| assigned | 1/24 | 6.50 / 51.67 | 0.00 / 27.50 | 210.83 → 160.08 | 16 / 1 → 9 / 0 | 13 / 1 → 4 / 0 | 62 / 36 → 62 / 27 | 1 / 4 → 1 / 8 | 0 / 4 → 1 / 8 |
| assigned | 41/4 | 0.00 / 13.33 | 0.00 / 55.75 | 306.83 → 271.42 | 2 / 0 → 13 / 0 | 2 / 0 → 3 / 0 | 97 / 8 → 97 / 13 | 0 / 17 → 0 / 23 | 0 / 12 → 0 / 19 |
| assigned | 41/29 | 0.00 / 0.00 | 0.00 / 2.92 | 1.42 → 10.42 | 23 / 0 → 19 / 30 | 2 / 0 → 2 / 15 | 71 / 78 → 75 / 88 | 0 / 1 → 0 / 2 | 0 / 0 → 0 / 2 |
| assigned | 101/21 | 0.00 / 3.83 | 0.00 / 15.33 | 119.75 → 219.50 | 23 / 0 → 21 / 0 | 9 / 0 → 9 / 0 | 62 / 20 → 68 / 18 | 0 / 6 → 0 / 12 | 0 / 6 → 0 / 10 |
| assigned | 103/18 | 4.00 / 7.08 | 0.50 / 5.50 | 79.42 → 173.67 | 10 / 15 → 26 / 3 | 8 / 11 → 26 / 1 | 61 / 51 → 68 / 43 | 5 / 1 → 0 / 4 | 5 / 1 → 0 / 4 |
| free | 73/19 | 0.25 / 68.08 | 0.00 / 366.50 | 898.33 → 814.75 | 30 / 30 → 30 / 0 | 0 / 38 → 0 / 0 | 48 / 4 → 48 / 0 | 0 / 17 → 0 / 29 | 0 / 15 → 0 / 29 |
| free | 101/27 | 0.00 / 370.75 | 0.00 / 168.83 | 2006.42 → 626.25 | 29 / 30 → 29 / 30 | 0 / 21 → 0 / 28 | 148 / 0 → 146 / 2 | 0 / 23 → 0 / 21 | 0 / 1 → 0 / 19 |
| free | 41/18 | 0.58 / 7.42 | 8.00 / 38.00 | 160.08 → 392.75 | 30 / 30 → 25 / 30 | 6 / 13 → 14 / 21 | 85 / 60 → 66 / 29 | 2 / 6 → 4 / 10 | 0 / 1 → 3 / 8 |
| free | 41/27 | 10.75 / 21.42 | 0.00 / 90.42 | 366.75 → 684.58 | 2 / 0 → 0 / 30 | 3 / 0 → 0 / 22 | 29 / 42 → 28 / 32 | 7 / 15 → 1 / 16 | 7 / 12 → 1 / 16 |
| free | 103/18 | 0.50 / 110.25 | 3.67 / 105.92 | 637.42 → 510.08 | 30 / 30 → 30 / 30 | 8 / 14 → 16 / 24 | 90 / 12 → 92 / 17 | 0 / 18 → 2 / 17 | 0 / 18 → 0 / 17 |
| free | 102/4 | 0.00 / 12.33 | 0.00 / 21.92 | 164.42 → 26.25 | 30 / 30 → 30 / 30 | 0 / 27 → 0 / 27 | 186 / 0 → 180 / 18 | 0 / 21 → 0 / 15 | 0 / 0 → 0 / 13 |
| free | 103/1 | 0.17 / 13.42 | 0.00 / 5.33 | 163.33 → 7.67 | 30 / 30 → 25 / 30 | 0 / 24 → 1 / 8 | 110 / 0 → 168 / 58 | 0 / 23 → 0 / 6 | 0 / 23 → 0 / 5 |

## Order of experiments

These are observed exposure limits for narrowly targeted decisions.
They cannot predict hours saved by an earlier intervention.

1. **Household access (#3288).** Start before day 302. Check the
   separation, stock and needs of both partners. Restoring even all
   38 control portions is an optimistic comparison, contingent on
   partner formation and actual surplus. Reject a transfer that merely
   relocates hunger. Follow 41/18 and 41/27 as counterexamples.
2. **Retail (#3289) and income (#3292).** In free, 891.50 of 997.50
   no-price hours also had less than six coins at decision time.
   Changing only affordability at existing quotes directly addresses
   at most 40.67 linked hours. A better search alone cannot supply
   funds. Test an earlier reachable visit with local knowledge and
   separately trace earnings before the last purchase. Compare the
   same windows without exports.
3. **Conversion (#3290) and shifts (#3291).** Free 101 had 128.33
   hours with raw cargo and no ration. Check which lots were free
   for cooking before expiry. Assigned had 60.58 critical hours with
   a ration. Check duty and eating opportunities before assuming
   absence of stock. Use the [62.50 annual on-shift hours](society-transfer.md#residents-and-duties)
   as the direct ceiling for relieving on-duty hunger alone.
4. **Trade (#3293).** Only after matching local requests and earnings
   to shipments test whether serving outstanding orders before export
   protects buyers. The free closing gap of 747 hours is a net
   contrast across six worlds. It does not count displaced sales.
   Keep the purse fixed and measure producers after demand ends.
