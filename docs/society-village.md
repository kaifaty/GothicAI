# Society Lab village decisions

## Run a village

Use the [day runner](society-sim.md#how-it-works-now) from the revision under test. Choose fresh output directories. Each command runs strict Teacher for 365 days with 30 residents, assigned and free, on seeds 1, 41, 73, 101, 102 and 103. Use `--seed 41` for one pair or `--days 30` for a prefix.

```sh
python3 scripts/society_village.py --runner "$DAY" --out current
python3 scripts/society_village.py --runner "$DAY" --out reference --profile reference
python3 scripts/society_village.py --runner "$DAY" --out cook --profile experimental --pantry control
python3 scripts/society_village.py --runner "$DAY" --out solo --profile experimental --hearth control
```

- `current` is the accepted baseline. `experimental` inherits it. Override only the rule being studied. The two examples keep cooking and solo production respectively. Control switches retain diagnostics. Omitting both overrides must reproduce current simulation files.
- `reference` reproduces the [#3038 contract-credit arm](society-sim.md#annual-transfer-decision-3038) without either switch. For an immutable replay use revision `13de64320e7480f4144eadad97b7efd9692abae1` for both executables. The input test pins the two SHA-256 digests from #3038. Future runner changes must also be compared with the archived outputs since identical inputs alone do not freeze behavior.
- `--profile paired` preserves [#2773](society-sim.md#paired-village-protocol-2773), including the older three seeds, four modes and CSV schema. Use the raw runner for the separate historical policies below. Other experiments, the game and Khorinis do not inherit these village defaults.
- `comparison.csv` records the profile, resolved food switches and economic settings at days 7, 30 and the final day. Each `SEED/full/LAYOUT` holds generated inputs and reports. With `--access`, `society-critical.csv` counts world person-seconds per need over the preceding day using five-minute left endpoints for present, living people with needs. Needs can overlap. Do not equate these samples with exact journal crossings.

### Generated inputs

- `--pair` fixes the village at 30. Both groups share the same graph, private homes, speeds, field access, cards and personal supplies. Everyone has guild 0. Free residents have only a neutral home routine. Assigned occupations come from explicit schedules and a merchant list. `social.uniform_start` gives everyone the configured wallet and rations plus one nonfood good, with zero shop food. Omit it or set it false for the original shop capital, food and producer bonuses.
- Keep `scenario.json` and replay with the same seed, policy and revision. `cards.json` supplies six traits. [society_village.py](../scripts/society_village.py) maps farming, trade and local knowledge from `skills.json` to `social.farming_skill`, `social.trade_skill` and `social.local_knowledge` by resident ID. Craft is unused.

## Inventory before consolidation (#3149)

This inventory covers the 30-person lab at `fca30037d`. The decisions below concern village runs only. The [annual transfer decision](society-sim.md#annual-transfer-decision-3038) still bars transfer to Khorinis pending #3131. Historical trials used different controls. Compare each result with its own control, especially the personal-only reconstruction of #2950 versus the contract credit in #3038.

[Full inputs](../scripts/society_village.py) enable exchange, economic memory, households, private hiring, harvest contracts, supply orders and food reserves. Free removes assigned routines and designated merchants while retaining these capabilities. [Settlement](../Jivat/common/society/social.cpp) already credits interrupted work. The [day runner](../Jivat/game/societyday.cpp) previously offered neither hearths nor solo production without explicit options. The other trial switches below were also absent by default. Prototypes require the historical experiments described in the linked reports. They have no corresponding runtime switch.

### Actions and observations

| Evidence | Who acts, constraints and cost | Decision |
|---|---|---|
| [#2925](society-sim.md#interrupted-field-work-2925) | A strict grower can finish a partial visit of at least 30 minutes at the same plot that day. Demand and space still constrain output. | Keep. Assigned critical hunger fell from 147,580 to 40,436 hours, but more output went unsold. |
| [#2927](society-sim.md#contract-work-2927) | A hired worker carries field seconds across plots within one private job. One delivery spends escrow once. A lapse loses credit. Disabling `harvest_contracts` stops new contracts. | Keep credit. Hunger fell 3.4% but 54 residents worsened. Reject earlier posting and protection alone. Delivery still carries risk for the worker. |
| [#2926](society-sim.md#resident-access-2926), [#3027](society-sim.md#buyer-access-3027) | `--access` observes Teacher menus without giving NPCs more information or buying power. Use `--trace` for one buyer. | Keep diagnostics. In 290 of 394 critical decisions without rations near a full shelf, no meal was offered. Reject a larger menu as a fix. |
| [#2928](society-sim.md#food-age-2928) | Strict `social.food_lifetime_hours` replaces legacy losses with dated expiry across stores and travel. Trading cannot refresh stock. | Leave unset. The 72-hour experiment harmed 49 residents and lost 9,861 reserve portions. Incompatible with the price trial. |
| [#2962](society-sim.md#work-selection-2962), [#2931](society-sim.md#matched-village-stability-2931) | `--work-trial` ranks legal work by expected hourly earnings including travel and switching. Requires memory and private hiring. | Reject as default. Hunger rose for 81 assigned residents. Combining with direct discounts missed the direct-only result. |
| [#3029](society-sim.md#remembered-meal-trips-3029) | `--meal-trip visit` lets a buyer spend time reaching a remembered shop. Requires exchange and memory. Offer and funds are checked again. | Experimental. No such trip paid for 73/13. More travel cannot guarantee access. |
| [#3034](society-sim.md#who-sees-paid-harvest-orders-3034) | In a prototype the worker can travel one edge toward a paid posting without reserving it. | Reject notices alone. Four seeds were unchanged and 20 residents worsened. |
| [#3033](society-sim.md#home-cooking-3033), [#3126](society-sim.md#voluntary-home-cooking-3126) | Replace automatic diversion in the prototype with `--hearth cook`. An available hungry grower without rations spends travel plus one uninterrupted hour at a private home hearth. One uncommitted lot becomes two portions, preserving dates when present. | Candidate. All 180 free residents improved but 61 assigned residents worsened. Check lost income and access for buyers. |
| [#3127](society-sim.md#personal-pantry-3127) | With `--pantry solo`, an available unpaired grower below two portions spends a whole qualifying field block on two portions instead of wages or a saleable lot. Existing pair rules remain. | Candidate alongside cooking. Additional hunger reductions were 42.5% assigned and 15.9% free. Sales fell in both. |

### Institutions and market rules

| Evidence | Who acts, constraints and cost | Decision |
|---|---|---|
| [#2929](society-sim.md#storage-replay-2929), [#3037](society-sim.md#live-public-stock-3037) | [Replay](../scripts/society_storage.py) compares depositor, family and public rights. The live prototype requires trips, donated cargo, four slots, a 48-hour deadline and one treasury coin per completed operation. | Keep replay for diagnosis. Reject automatic priority. Live use served 493 fewer portions than replay and displaced paid work. |
| [#2930](society-sim.md#duty-demand-and-relief-2930), [#3036](society-sim.md#feasibility-before-changing-relief-3036) | `--flows` distinguishes demand and attendance. `--duty-trial meal` uses an existing ration before duty, `handoff` spends time coordinating relief. Extra staff displace field work. | Keep measurements. Neither preference reliably closes gaps. Even the preparation prototype missed 95% by 505.5 hours on one staffed post. |
| [#2961](society-sim.md#seller-prices-2961), [#3035](society-sim.md#separate-retail-discounts-from-crop-bids-3035) | `--price-trial direct` discounts old personal cargo. `shelf` cuts retail and the crop bid, `both` combines them. Protecting bids in a prototype shifted cost to the till. | Keep ordinary prices. Direct worsened assigned seed 73. Shelf raised poor person-days from 6,041 to 8,932. Protected bids more than doubled cash refusals. |
| [#3028](society-sim.md#village-factors-3028), [#3031](society-sim.md#shop-attendance-and-voluntary-entry-3031) | [Factor runs](../scripts/society_factors.py) vary paid posts, sellers and routines. Prototypes cost a seller an hour at noon or require a solvent new entrant responding to nearby unmet demand. | Preserve assigned and free separately. Paid service mattered, but designation alone failed. Only four critical menus without rations offered two meals in the entry study. |
| [#3030](society-sim.md#merchant-refusal-and-reputation-3030) | Prototypes let buyers pay full price despite private hostility, with or without a recent theft veto. | Reject both. More meals coincided with losses elsewhere. Private refusals remain possible. |
| [#3032](society-sim.md#weekly-village-cash-3032), [#3087](society-sim.md#civic-food-service-3087) | Compare a levy waiver and fixed aid budget in prototypes. `--relief-trial` pays helpers six coins per eligible delivery from collected levies above the opening reserve, once per recipient per 24 hours. | Experimental. [Weekly cash](../scripts/society_weekly_cash.py) reveals lost circulation. Even with funded relief, mean free poverty reached 26.3%. |
| [#3087](society-sim.md#civic-food-service-3087), [#3109](society-sim.md#municipal-meal-aid-3109) | `--civic-seller 'R_00006#0'` removes one assigned retailer's personal veto for meals and packs. `--meal-aid` requires that seller and funds an eligible single meal shortfall after household funds, subject to the levy limit and daily cooldown. | Experimental. Access still needs stock, proximity and opening hours. All six aided villages ended hungrier than they began. Free has no designated counter. |

For the historical comparisons, use strict Teacher with `--summary-only --flows --access`. Both food actions require exchange and memory in these villages. Cooking needs neutral home activity at HOME_ points and the pantry requires households. Their `control` values disable the respective actions while retaining trial measurements. They can run together and with the civic seller and checkout aid. Neither combines with the helper reward, price, work, duty, remembered trip or opening shock trials. Checkout aid and the helper reward exclude each other. Preserve those distinctions when interpreting older reports.

## Version 1 · #3149

**Decision.** Accept cooking and personal production together for the village. In this first entry the previous baseline and reference coincide. Version 1 becomes the control for #3128. No government aid or price intervention was added. Keep #2644 blocked. Only assigned 1 passed the annual criteria in [#3038](society-sim.md#annual-transfer-decision-3038), compared with zero controls. Even after adoption, free villages accumulated 14,142 critical hours in the last month against 107 in the first.

**Prediction and limits.** This is a replay of known worlds. Based on #3127, expect less annual hunger in both layouts despite fewer sales. Require fewer residents reaching 365 critical hours per year in each layout as well. Block adoption on broken accounting, duplicate work, missed pay, replay drift or a shift of comparable harm to other needs. Track individual losses separately. The severe threshold is the #3109 diagnostic, distinct from the annual gate. Keep 701, 709 and 719 sealed.

**Evidence.** Run the four commands above at `13de64320`. The two middle columns below isolate each action. Each value sums annual critical person-hours across six worlds. All twelve current runs diverged from reference on day one. The seven-day assigned total initially doubled from 4.1 to 8.2 hours.

| Layout | Reference | Cooking only | Solo only | Both | Residents at or above 365 h |
|---|---:|---:|---:|---:|---:|
| Assigned | 39,049.6 | 15,016.3 | 13,795.1 | 8,634.2 | 25 → 3 |
| Free | 811,012.1 | 134,318.3 | 486,462.8 | 112,937.9 | 180 → 147 |

Daily ledgers reconciled, including 10,900 coins, no missed wages and two portions per personal or household production block. Cooking completions matched converted lots. Food person-seconds matched the flow report. Existing reference CSVs matched the archived contract runs byte for byte. All three other configurations reproduced their #3127 files. For seed 101 both layouts reproduced the default simulation files with explicit current and again with experimental without overrides.

### By world

Read each pair as reference → current. Hunger sums person-hours through days 7/30/365. All other columns cover the year. Poor is the percentage of person-days after seven consecutive low personal cash closes. Gini averages daily values. Use [score](../scripts/society_viability_sweep.py) for gross portions including unsold crops, [losses](../scripts/society_stability.py) for lost portions including reserve and two per lost lot, and sampled hours for work. Price is coins per paid meal from meal_paid observations. Lots sum cargo, peer and consignment sales. Other needs show critical person-hours, including unmet work need separately from time worked.


| Layout seed | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| assigned 1 | 1.0/120.8/2032.9 → 2.0/40.1/512.1 | 4.34 → 2.85 | 0.666 → 0.665 | 44790.9 → 45096.2 | 11780 → 12078 | 58028 → 58157 | 6.17 → 6.15 | 15834 → 15282 |
| assigned 41 | 0.5/289.1/6245.9 → 1.8/70.2/937.6 | 8.79 → 9.91 | 0.752 → 0.741 | 42498.6 → 43223.1 | 11180 → 11345 | 58066 → 58111 | 6.29 → 6.29 | 14623 → 13837 |
| assigned 73 | 0.6/96.1/4202.5 → 2.2/74.8/992.1 | 8.55 → 7.33 | 0.712 → 0.712 | 43494.3 → 44518.5 | 11487 → 11964 | 58359 → 58420 | 6.28 → 6.23 | 15228 → 13742 |
| assigned 101 | 1.5/469.1/15128.4 → 1.2/177.7/3428.6 | 13.27 → 13.43 | 0.713 → 0.713 | 41982.0 → 44172.4 | 10942 → 11846 | 59121 → 58956 | 6.05 → 6.03 | 14076 → 12678 |
| assigned 102 | 0.1/167.5/5021.0 → 0.1/44.2/699.1 | 7.04 → 3.58 | 0.689 → 0.667 | 43051.0 → 44090.9 | 11226 → 11595 | 58285 → 58123 | 6.36 → 6.37 | 15334 → 14437 |
| assigned 103 | 0.4/140.2/6418.8 → 0.9/77.2/2064.8 | 11.66 → 11.75 | 0.696 → 0.697 | 42367.7 → 43436.7 | 11418 → 12327 | 58721 → 58672 | 6.05 → 6.03 | 14283 → 12458 |

| Layout seed | faith | leisure | safety | sleep | social | water | work |
|---|---:|---:|---:|---:|---:|---:|---:|
| assigned 1 | 0.0 → 0.0 | 2.8 → 1.4 | 0.0 → 0.0 | 191.2 → 191.1 | 4.1 → 13.2 | 25.2 → 24.3 | 8286.7 → 8252.2 |
| assigned 41 | 0.0 → 0.0 | 2.6 → 2.9 | 0.0 → 0.0 | 160.3 → 180.9 | 10.5 → 1.0 | 22.7 → 26.7 | 6717.2 → 7984.5 |
| assigned 73 | 0.0 → 0.0 | 1.8 → 3.2 | 0.0 → 0.0 | 217.9 → 214.3 | 5.2 → 5.3 | 26.4 → 27.0 | 7686.2 → 7991.9 |
| assigned 101 | 0.0 → 0.0 | 2.9 → 1.3 | 0.0 → 0.0 | 173.2 → 163.8 | 23.7 → 4.2 | 41.2 → 51.8 | 13661.4 → 10790.2 |
| assigned 102 | 0.0 → 0.0 | 1.8 → 2.3 | 0.0 → 0.0 | 140.1 → 128.5 | 71.2 → 57.7 | 38.4 → 31.9 | 7975.1 → 7477.7 |
| assigned 103 | 0.0 → 0.0 | 3.5 → 2.8 | 0.0 → 0.0 | 162.6 → 152.3 | 8.0 → 7.7 | 61.8 → 63.1 | 10940.8 → 10493.1 |

| Layout seed | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| free 1 | 0.2/18.8/148738.2 → 0.2/6.2/17939.2 | 66.99 → 65.66 | 0.867 → 0.807 | 25853.9 → 36241.8 | 13572 → 9822 | 50269 → 49268 | 6.09 → 6.24 | 3625 → 3648 |
| free 41 | 1.4/193.0/135813.8 → 0.0/62.1/17443.8 | 65.26 → 60.03 | 0.819 → 0.868 | 26483.4 → 35183.6 | 13155 → 9592 | 50247 → 49398 | 6.09 → 6.14 | 3610 → 3996 |
| free 73 | 0.0/139.7/113704.7 → 0.8/30.0/17774.0 | 61.36 → 60.08 | 0.759 → 0.752 | 27960.6 → 35378.7 | 11745 → 9082 | 50019 → 49480 | 6.26 → 6.25 | 5025 → 4444 |
| free 101 | 0.5/177.6/136250.3 → 0.6/1.5/20358.3 | 67.22 → 64.32 | 0.865 → 0.798 | 26029.0 → 35577.7 | 12158 → 8785 | 50405 → 49476 | 6.12 → 6.30 | 3938 → 3962 |
| free 102 | 0.0/70.9/139309.9 → 0.2/6.0/19300.2 | 61.89 → 63.42 | 0.863 → 0.770 | 25912.0 → 35791.9 | 12318 → 9159 | 50349 → 49505 | 6.07 → 6.10 | 4282 → 3527 |
| free 103 | 0.2/117.2/137195.1 → 0.7/1.6/20122.3 | 67.81 → 70.71 | 0.853 → 0.806 | 25569.9 → 34698.2 | 12418 → 9437 | 50215 → 49525 | 6.10 → 6.11 | 3783 → 2994 |

| Layout seed | faith | leisure | safety | sleep | social | water | work |
|---|---:|---:|---:|---:|---:|---:|---:|
| free 1 | 0.0 → 0.0 | 0.0 → 1.7 | 0.0 → 0.0 | 3.7 → 5.7 | 181.7 → 5.6 | 11.8 → 20.0 | 40042.7 → 15618.1 |
| free 41 | 0.0 → 0.0 | 0.2 → 1.5 | 0.0 → 0.0 | 1.7 → 10.9 | 13.2 → 1.2 | 12.3 → 11.8 | 41507.7 → 19699.0 |
| free 73 | 0.0 → 0.0 | 0.0 → 4.4 | 0.0 → 0.0 | 4.2 → 7.1 | 141.7 → 3.7 | 14.1 → 19.8 | 36024.5 → 17032.6 |
| free 101 | 0.0 → 0.0 | 0.0 → 1.0 | 0.0 → 0.0 | 3.1 → 3.5 | 499.0 → 6.7 | 19.3 → 14.8 | 45320.2 → 16217.3 |
| free 102 | 0.0 → 0.0 | 0.2 → 0.2 | 0.0 → 0.0 | 2.2 → 5.7 | 1012.5 → 17.0 | 12.6 → 17.9 | 44909.5 → 16984.5 |
| free 103 | 0.0 → 0.0 | 0.2 → 1.6 | 0.0 → 0.0 | 3.0 → 5.1 | 528.7 → 11.1 | 14.6 → 15.9 | 44767.5 → 19333.9 |

### Who gained and who lost

[Sen's distinction between supply and entitlements](https://academic.oup.com/qje/article-abstract/96/3/433/1881025) suggests checking whether a resident can turn work into food even with adequate aggregate output. In this model, travel, the decision menu and uninterrupted work also limit that conversion. If price alone explained the gain, paid meal prices should have fallen substantially. They barely moved in assigned and rose in free. Direct production and cooking bypassed some purchases. Free residents cooked 22,565 lots against 726 assigned. Mean daily workers rose from 26.26 to 28.94 free and 29.82 to 29.86 assigned. A higher headcount can coexist with fewer hours.

Assigned commercial harvest fell from 115,754 to 110,569 lots. Sales fell from 89,378 to 82,434, receipts from 578,970 to 533,690 coins and losses rose from 68,033 to 71,155 potential portions. Free harvest grew from 60,480 to 71,231 lots while sales fell from 24,263 to 22,571. Cooking could absorb unsold goods there. Free losses fell from 75,366 to 55,877. These changes include feedback through trade and pairing. They cannot identify the destination of every displaced lot.

Fix overlapping cohorts in reference by layout, seed and slot. Net buyers bought more meals and portions than twice their sold lots. Former partners left at least one household during the year. The comparison covers their entire year, not just the week after separation studied in #3127.

| Cohort | Assigned worse / total | Assigned hours | Free worse / total | Free hours |
|---|---:|---:|---:|---:|
| All | 63 / 180 | 39,050 → 8,634 | 0 / 180 | 811,012 → 112,938 |
| Net buyers | 18 / 47 | 13,486 → 1,307 | 0 / 42 | 200,692 → 22,000 |
| Former partners | 24 / 97 | 37,255 → 6,996 | 0 / 163 | 745,608 → 101,453 |
| No commercial harvest | 7 / 12 | 10.83 → 12.17 | No cases | — |

**Worst loss.** Assigned 103/18 worked 1,544 → 1,546 hours, sold 443 → 336 lots and earned 2,937 → 2,207 coins from sales. Despite 21 batches cooked, paid meals fell from 112 to 72 and critical hours rose from 164.7 to 258.2. Day 59 alone cost 13.83 hours. In all 18 critical menus the resident had one coin, no shared funds, no cargo and no meal offer. Two reported a price of six. No work time was recorded that day. This rules out immediately cooking stock at those decisions. It does not explain why no paid work occurred.

**New severe case.** Assigned 101/23 crossed from 303 to 379.83 hours while 23 others left the severe group. Family blocks rose from 112 to 159, but receipts fell from 3,000 to 2,027 and poor days rose from 76 to 195. No resident lost as much as 365 additional hours. Free sleep and water deficits increased by about 20 and 16 hours respectively across six years. The gains do not establish financial stability.

**Next test.** In #3128 compare pay for completed time with delivery risk against this baseline. Trace 103/18, 101/23, net buyers and non-growers. If wages close the cash gap, affordable offers should increase. If stores lack stock or attendance, cash can rise without restoring offers. Track employer liquidity, unsold lots and service hours before deciding whether to adopt the change.

## Paid field hours (#3128)

**Question.** Does an otherwise eligible worker miss wages because of unsold cargo or the need to deliver? If so, letting shops buy field time should reach residents with severe hunger and improve their access to meals. If shops rarely need extra stock, easier settlement may only pay a few opening shifts. [Lazear's study](https://www.nber.org/papers/w5672) motivates separating who takes a job from what each hire produces. It studied a switch in the opposite direction. Here the Teacher chooses from a local menu, effort is scripted and the experiment changes custody and eligibility alongside compensation.

**Protocol.** At `c2d4b9d3b251d82a3e1a9cfca887939c04ea86f2` repeat the current command above, then run the following command on the same twelve inputs. Match by layout, seed and NPC. Keep cooking, personal production, exchange, memory, taxes and prices unchanged. Require consistent ledgers and replay, increased pay reaching the severely hungry, improved access and no serious displacement before adoption. Keep the #3131 transfer gate separate.

```sh
python3 scripts/society_village.py --runner "$DAY" --out shift --profile experimental --field-shift
```

**Contract.** A shop below two portions must still lock two bids before posting. Each slot offers one field hour within the existing eight-hour window. A worker can accept with private cargo. Both parties can have only one active contract. Travel and time off the field earn nothing. Accumulate disjoint field intervals up to one hour, settling on activity exit or termination. An interrupted shift pays the floor of bid × credited seconds / 3,600 once, refunding the difference. Very short work can therefore pay zero. No work leaves the slot available until cancellation or expiry. A complete hour transfers two portions to reserved shelf space without touching personal cargo. This models immediate employer collection, with no transport cost. Work beyond the contracted hour in the same activity earns no second lot. The shop bears the risk of spoilage and no resale.

**Reading the trace.** In `society-jobs.csv`, demand, posted and unfunded use the shop as both IDs. A blocked_cargo observation precedes the route and menu checks. It is not a guaranteed offer. offer_cargo and hired_cargo are subsets of offer and hired. shift_paid and shift_partial record credited seconds and coins paid. In `society-flows.csv`, field_lots counts completed shifts already in harvested and job_done. They bypass cargo_sold. Count them once as ready output. order_filled measures exhausted slots, including partial settlements. Use shift events for payment timing rather than delivery timestamps.

### Hiring and purchasing power

Six village years per row. Offers count menu appearances, choices count starts of hiring interactions, attendance requires positive recorded work, and paid hours count credited shift time. Piece contracts pay for delivered lots. Here the hours column for delivery shows field time on successful jobs, excluding travel and negotiation.

| Layout and contract | Demand / funded orders | Offers / choices | Signed / attended | Completed / partial payments | Hours | Locked / paid / refunded coins | Distinct paid residents |
|---|---:|---:|---:|---:|---:|---:|---:|
| Assigned delivery | 12 / 12 | 23 / 10 | 10 / 10 | 10 / 0 | 8.00 | 168 / 70 / 98 | 8 |
| Assigned shift | 12 / 12 | 54 / 13 | 13 / 13 | 12 / 1 | 12.46 | 168 / 87 / 81 | 11 |
| Free delivery | 7 / 7 | 33 / 14 | 11 / 11 | 9 / 0 | 10.25 | 98 / 63 / 35 | 7 |
| Free shift | 6 / 6 | 36 / 13 | 11 / 11 | 11 / 0 | 11.00 | 84 / 77 / 7 | 11 |

- Delivery excluded loaded candidates 35 times assigned and nine free before route checks. In the trial, 33 of 54 assigned offers and seven of 36 free offers reached loaded workers. They signed nine and two shifts, earning 59 and 14 coins respectively. Empty workers signed four and nine. The one interruption paid three coins for 1,658 seconds. Two free delivery hires in control worked but never collected.
- All full shifts paid seven coins. At 70 of 90 shift offers a stocked seller quoted a meal, always seven coins. In the first later menu after payment, only four of 24 had meal offers. The other 20 had no recorded quote. These observations describe what the worker could see, not every shop in town. Mean paid meal prices over the year were 6.22 assigned and 6.21 free.
- Across all workers, days with work but no sale receipts changed from 19,273/65,397 to 19,220/65,364 assigned and 47,549/63,378 to 47,545/63,525 free. Among these trial days only one assigned and zero free recorded private pay. Excluding public wages too leaves 13,962 and 47,545 days. This includes household production and does not imply wage arrears.
- Fix the severely hungry cohort in current at 365 annual critical hours or more. None of three assigned residents received private pay in either run. One saw a shift offer. Of 147 free residents, delivery paid six and shifts paid ten. In the trial they faced 158,827 critical menus without rations. Of these, 151,006 had no quote, 7,796 lacked funds at the quoted price and 25 offered a meal. Access and frequency dominate the nominal hourly rate.
- No demand check failed for lack of cash. No shop posted on a later day after paying. One free control shop posted twice. Across paying shop-years in the trial, sales less goods purchases, private wages and sales tax were positive for all 12 assigned and six free shops, totaling 53,421 and 6,736 coins respectively. Their shelves lost 4,157 and 585 portions. These are shop totals. Mixed stocks prevent attributing particular losses to a hired worker's harvest.

### Outcomes by world

Read current → shift using [the same units as version 1](#by-world). First common world counters diverged on day one assigned and day two free. Daily money, stock, job and escrow checks passed. All twelve current runs reproduced the prior village flows, market, work, residents, summary, prices and duty files. Both shift layouts repeated byte for byte on seed 101. No sealed seed was opened.

| Layout seed | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| assigned 1 | 2.0/40.1/512.1 → 1.5/5.2/411.7 | 2.85 → 2.93 | 0.665 → 0.655 | 45096.2 → 45451.5 | 12078 → 12679 | 58157 → 57866 | 6.15 → 6.20 | 15282 → 15193 |
| assigned 41 | 1.8/70.2/937.6 → 0.8/281.9/2090.5 | 9.91 → 13.25 | 0.741 → 0.748 | 43223.1 → 42610.8 | 11345 → 10842 | 58111 → 58412 | 6.29 → 6.25 | 13837 → 13197 |
| assigned 73 | 2.2/74.8/992.1 → 0.9/94.0/980.9 | 7.33 → 8.60 | 0.712 → 0.716 | 44518.5 → 44525.7 | 11964 → 12728 | 58420 → 58375 | 6.23 → 6.26 | 13742 → 13226 |
| assigned 101 | 1.2/177.7/3428.6 → 0.6/118.7/2916.2 | 13.43 → 10.67 | 0.713 → 0.712 | 44172.4 → 44482.8 | 11846 → 11739 | 58956 → 59099 | 6.03 → 6.05 | 12678 → 12889 |
| assigned 102 | 0.1/44.2/699.1 → 0.0/16.5/865.8 | 3.58 → 3.34 | 0.667 → 0.680 | 44090.9 → 44215.4 | 11595 → 11754 | 58123 → 58242 | 6.37 → 6.35 | 14437 → 14209 |
| assigned 103 | 0.9/77.2/2064.8 → 0.4/27.0/1263.4 | 11.75 → 9.62 | 0.697 → 0.721 | 43436.7 → 43058.9 | 12327 → 11194 | 58672 → 58635 | 6.03 → 6.16 | 12458 → 13464 |

| Layout seed | faith | leisure | safety | sleep | social | water | work |
|---|---:|---:|---:|---:|---:|---:|---:|
| assigned 1 | 0.0 → 0.0 | 1.4 → 0.6 | 0.0 → 0.0 | 191.1 → 234.2 | 13.2 → 1.9 | 24.3 → 27.2 | 8252.2 → 6668.3 |
| assigned 41 | 0.0 → 0.0 | 2.9 → 5.1 | 0.0 → 0.0 | 180.9 → 171.8 | 1.0 → 0.2 | 26.7 → 24.2 | 7984.5 → 10940.2 |
| assigned 73 | 0.0 → 0.0 | 3.2 → 1.8 | 0.0 → 0.0 | 214.3 → 217.8 | 5.3 → 3.0 | 27.0 → 29.7 | 7991.9 → 7980.3 |
| assigned 101 | 0.0 → 0.0 | 1.3 → 2.8 | 0.0 → 0.0 | 163.8 → 161.2 | 4.2 → 5.5 | 51.8 → 47.3 | 10790.2 → 11692.9 |
| assigned 102 | 0.0 → 0.0 | 2.3 → 1.3 | 0.0 → 0.0 | 128.5 → 120.7 | 57.7 → 33.0 | 31.9 → 33.6 | 7477.7 → 7489.2 |
| assigned 103 | 0.0 → 0.0 | 2.8 → 1.2 | 0.0 → 0.0 | 152.3 → 164.1 | 7.7 → 3.5 | 63.1 → 70.6 | 10493.1 → 8881.4 |

| Layout seed | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| free 1 | 0.2/6.2/17939.2 → 0.2/1.2/17413.3 | 65.66 → 62.47 | 0.807 → 0.800 | 36241.8 → 36545.8 | 9822 → 9738 | 49268 → 49297 | 6.24 → 6.38 | 3648 → 4124 |
| free 41 | 0.0/62.1/17443.8 → 0.6/40.5/15384.9 | 60.03 → 59.73 | 0.868 → 0.795 | 35183.6 → 35645.3 | 9592 → 9419 | 49398 → 49344 | 6.14 → 6.14 | 3996 → 3888 |
| free 73 | 0.8/30.0/17774.0 → 0.4/9.8/16524.8 | 60.08 → 56.19 | 0.752 → 0.787 | 35378.7 → 35747.8 | 9082 → 9211 | 49480 → 49492 | 6.25 → 6.30 | 4444 → 4482 |
| free 101 | 0.6/1.5/20358.3 → 0.8/8.8/20558.4 | 64.32 → 65.79 | 0.798 → 0.811 | 35577.7 → 35557.8 | 8785 → 8759 | 49476 → 49545 | 6.30 → 6.18 | 3962 → 3969 |
| free 102 | 0.2/6.0/19300.2 → 0.3/5.6/19752.8 | 63.42 → 68.86 | 0.770 → 0.768 | 35791.9 → 35495.3 | 9159 → 9048 | 49505 → 49502 | 6.10 → 6.15 | 3527 → 3041 |
| free 103 | 0.7/1.6/20122.3 → 0.7/6.2/18680.0 | 70.71 → 67.90 | 0.806 → 0.810 | 34698.2 → 35115.0 | 9437 → 9516 | 49525 → 49400 | 6.11 → 6.12 | 2994 → 3229 |

| Layout seed | faith | leisure | safety | sleep | social | water | work |
|---|---:|---:|---:|---:|---:|---:|---:|
| free 1 | 0.0 → 0.0 | 1.7 → 2.0 | 0.0 → 0.0 | 5.7 → 7.0 | 5.6 → 1.0 | 20.0 → 18.3 | 15618.1 → 14520.2 |
| free 41 | 0.0 → 0.0 | 1.5 → 0.1 | 0.0 → 0.0 | 10.9 → 6.1 | 1.2 → 0.0 | 11.8 → 16.8 | 19699.0 → 16489.9 |
| free 73 | 0.0 → 0.0 | 4.4 → 0.4 | 0.0 → 0.0 | 7.1 → 3.1 | 3.7 → 4.6 | 19.8 → 14.2 | 17032.6 → 15968.0 |
| free 101 | 0.0 → 0.0 | 1.0 → 1.2 | 0.0 → 0.0 | 3.5 → 7.5 | 6.7 → 12.5 | 14.8 → 15.6 | 16217.3 → 16871.5 |
| free 102 | 0.0 → 0.0 | 0.2 → 3.4 | 0.0 → 0.0 | 5.7 → 7.0 | 17.0 → 45.0 | 17.9 → 16.1 | 16984.5 → 14958.3 |
| free 103 | 0.0 → 0.0 | 1.6 → 1.2 | 0.0 → 0.0 | 5.1 → 9.9 | 11.1 → 16.9 | 15.9 → 24.2 | 19333.9 → 19080.0 |

### Decision and follow-up

**Keep version 1 as current.** Assigned hunger fell from 8,634.2 to 8,528.5 hours and free from 112,937.9 to 108,314.2 (30,521 and 702,698 hours below #3038 respectively). Severe cases changed from 3 to 3 and 147 to 137. But 92 assigned and 74 free residents lost ground, including eight free losses of at least 365 additional hours. The only previous annual pass, assigned 1, failed the trend test (5.25 hours in the first month versus 23.5 in the last). No shift village passed.

**Timing explains the weak reach.** All assigned trial orders appeared at elapsed second 3,600 and all free orders at 86,400. The final payment was at second 146,798. The remaining 363 days offered no shift income. The rule tests thin shelves at review time. It does not create demand whenever a worker needs cash. The absence of unfunded orders says nothing about shops' ability to expand later. The experiment removed a cargo barrier but did not establish recurring work.

**Individual checks.** Assigned 41/27 signed at second 4,072 with 44 coins, worked twice for 1,800 seconds and received seven at second 7,918. Annual private job pay was also seven in control, yet sale receipts fell from 2,716 to 1,771 and hunger rose from 73.67 to 388.75 hours. Conversely 103/18 and 101/23 improved by 138.42 and 288.83 hours with no private pay in either run. Their sale receipts rose from 2,207 to 2,695 and 2,027 to 2,784. These changes cannot be credited to wages.

**Largest loss.** Free 1/26 was the employer. Shop wages doubled from seven to fourteen coins. Retail margin rose from 1,233 to 1,320, but household food draws fell from 276 to 176 and critical hunger rose from 1,861.67 to 2,561.42 hours. On day 228 this resident worked 31,800 seconds without a sale and spent the entire day critical. Both closes showed two coins and zero personal or shared portions. None of the year's 6,219 critical menus without rations showed a meal quote. A profitable annual margin cannot establish access at the moment of need. Household changes and trading feedback prevent assigning the loss to the seven extra coins.

**Next.** Keep hourly work available for #3129 and #3130. Compare coin and ration pay with the same finite budget and record which workers would otherwise have no meal offer. If the binding constraint is recurring vacancies, changing payment form alone cannot provide late income. Test recurring service demand separately from field restocking.
