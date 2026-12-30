# Society Lab village decisions

## Run a village

Use the [day runner](society-sim.md#how-it-works-now) from the revision under test. Choose fresh output directories. Each command runs strict Teacher for 365 days with 30 residents, assigned and free, on seeds 1, 41, 73, 101, 102 and 103. Use `--seed 41` for one pair or `--days 30` for a prefix.

```sh
python3 scripts/society_village.py --runner "$DAY" --out current
python3 scripts/society_village.py --runner "$DAY" --out reference --profile reference
python3 scripts/society_village.py --runner "$DAY" --out cook --profile experimental --pantry control
python3 scripts/society_village.py --runner "$DAY" --out solo --profile experimental --hearth control
```

- `current` is [v12](#current-v12). Use `--profile experimental --portion-kcal 1000` for [v11](#current-v11). Include `--portion-kcal 1000` in all older experimental replays. Use `--profile experimental --portion-kcal 1000 --energy-plan off` for [v10](#current-v10). Keep `--energy-plan off` for all earlier experimental replays. Add `--meal-plan off` for v9 and retain `--meal-plan off` for all earlier replays. Both layouts [compare nearby jobs](#local-employers-3167), cook and harvest for themselves. Free adds [port advances](#port-payroll-advances). Use `--profile experimental --export-policy v8` for v8. Add `--local-offers first` for v7. Keep `--export-policy v8` through v5. Include `--local-offers first` when replaying earlier versions. Assigned uses skilled field shifts at the posted bid and adds seller 6 with [daily renewable evening shifts](#renewable-evening-service-3164) for 29 and 28 with the alternate approached first and no checkout aid. Assigned also sells ready lots at [weekly pickup](#advance-export-orders-3163) with no raw reserve. Free retains delivery contracts and uses [local demand](#local-demand-and-hiring-3162) without a designated seller. Use `--profile experimental --counter solo` for daytime civic sales only, `--profile experimental --counter daily` for v6, or `--profile experimental --counter relay` for v5, use `--export-policy closed` instead for v4, add `--demand-plan shelf` for v3, add `--delivery` for v2. For v1 replace `--counter relay` with `--counter off` in the v2 command. By default `experimental` inherits v12. Override only the rule being studied. The two examples keep cooking and solo production respectively. Control switches retain diagnostics. Omitting all overrides must reproduce current simulation files.
- `reference` reproduces the [#3038 contract-credit arm](society-sim.md#annual-transfer-decision-3038) without either switch. For an immutable replay use revision `13de64320e7480f4144eadad97b7efd9692abae1` for both executables. The input test pins the two SHA-256 digests from #3038. Future runner changes must also be compared with the archived outputs since identical inputs alone do not freeze behavior.
- `--profile paired` preserves [#2773](society-sim.md#paired-village-protocol-2773), including the older three seeds, four modes and CSV schema. Use the raw runner for the separate historical policies below. Other experiments, the game and Khorinis do not inherit these village defaults.
- `comparison.csv` records the profile, resolved food, meal plan, seller, counter, aid, pay, demand, local offers and export settings at days 7, 30 and the final day. Each `SEED/full/LAYOUT` holds generated inputs and reports. With `--access`, `society-critical.csv` counts world person-seconds per need over the preceding day using five-minute left endpoints for present, living people with needs. Needs can overlap. Do not equate these samples with exact journal crossings.

### Generated inputs

- `--pair` fixes the village at 30. Both groups share the same graph, private homes, speeds, field access, cards and personal supplies. Everyone has guild 0. Free residents have only a neutral home routine. Assigned occupations come from explicit schedules and a merchant list. `social.uniform_start` gives everyone the configured wallet and rations plus one nonfood good, with zero shop food. Omit it or set it false for the original shop capital, food and producer bonuses.
- Keep `scenario.json` and replay with the same seed, policy and revision. `cards.json` supplies six traits. [society_village.py](../scripts/society_village.py) maps farming, trade and local knowledge from `skills.json` to `social.farming_skill`, `social.trade_skill` and `social.local_knowledge` by resident ID. Craft is unused.

**Historical commands.** Through #3130, `current` in the logs below means v1. On the v6 runner add `--counter relay` to replay the v2–v5 appointment unless testing another counter rule. Use `--export-policy closed` for pre-export experiments unless using legacy `--export-market`. Also add `--demand-plan shelf` to experimental replays through #3161. Replay v1 with `--profile experimental --export-policy closed --demand-plan shelf --counter off` and keep any other experimental overrides. Add `--delivery` unless testing field shifts. Raw day commands are unchanged.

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

## Cash, food and mixed shifts (#3129)

**Prediction.** A ready ration handed over in the field should reduce critical hunger in the next seven full days if workers cannot buy food after a shift. Compare the same recipients on the same calendar days. A stocked household or very rare employment could erase the benefit. Reject on accounting or replay failure, more severe cases, an individual setback of at least 365 additional hours or losing a previous annual pass. Check gains against current and the frozen reference. These are development worlds, with transfer reserved for #3131.

At `2c03247ea3d35cb63cc8723f1853714f15fed64c` run current and #3128 as above. Add these three matched arms.

```sh
for pay in cash food mixed
do
  python3 scripts/society_village.py --runner "$DAY" --out "$pay" --profile experimental --field-shift --shift-pay "$pay"
done
```

**Agreement and custody.** Same Teacher, 30 residents, strict accounting, two slots at 12 coins each and the #3128 field hour. Fix one portion at the base meal price of six, independent of the later retail quote. Offer 12 coins, two portions or six coins plus one portion. The seven-coin shift and current delivery are comparators at different terms. Only the three 12-coin arms isolate payment form. The Teacher values a portion at 0.60 without ration access and 0.10 with access versus 0.06 per coin. Workers can choose another action. They do not jointly negotiate a rate.

The shop locks 24 coins per order, then physically removes the agreed ready portions from its **personal** stores when signing. This adds an inventory constraint even at equal face value. No shelf, raw cargo or shared food is pledged. At settlement floor the earned coin value once. Hand over affordable whole portions on site, paying the remainder in cash, including when a ration expired or the worker lacks space. Refund unused coins and return unearned fresh portions with their dates subject to capacity. No second trip. The contract test covers cancellation, shortage, partial work, dated expiry and full payment. Standard worlds use ordinary daily losses.

**What happened.** Six years per row. Menu counts show offers / not selected at that instant / rejected starts. Repeated offers are possible. A missing selection does not prove a preference. Short counts missing-stock checks before signing. Pay shows coins + portions, then realized value. Shelf is mean merchant stock at daily close. Eaten tracks the worker / others using FIFO tags in personal and shared stores. A home withdrawal can be followed by consumption and must not be added again.

| Layout | Pay | Menu | Short | Completed | Workers paid | Coins + portions | Value | Home withdrawals | Eaten | Shelf |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| assigned | cash | 30/6/0 | 0 | 24 | 12 | 288 + 0 | 288 | 0 | – | 40.32 |
| assigned | food | 85/72/0 | 0 | 13 | 9 | 0 + 26 | 156 | 7 | 12/6 | 39.20 |
| assigned | mixed | 39/16/0 | 0 | 23 | 12 | 138 + 23 | 276 | 9 | 14/6 | 38.55 |
| free | cash | 22/5/5 | 0 | 12 | 12 | 144 + 0 | 144 | 0 | – | 10.38 |
| free | food | 36/29/0 | 78 | 7 | 7 | 0 + 14 | 84 | 2 | 9/1 | 12.41 |
| free | mixed | 20/5/4 | 41 | 11 | 11 | 66 + 11 | 132 | 2 | 6/2 | 10.15 |

In society-jobs.csv read ration_paid.wage as portions and shift_paid.wage as coins. For ration_eaten and ration_home the worker is the payee and shop identifies the consumer or withdrawing resident. Of 74 portions, 41 reached the payee's stomach and 15 another resident's. Daily partner IDs near the meal linked one of seven other eaters' meals in food and five of eight in mixed to a partner. The remaining 18 untraced portions cannot be counted as meals or classified as spoilage from this trace alone.

Assigned seed 1 diverged at second 3,806. NPC 13 accepted cash at shop 6, delayed mixed until 3,926 and passed on food. NPC 19 signed the food contract at 4,335 and received two portions at 8,148. Cash versus food or mixed first differed in common daily counters on day one assigned and day two free. All matched payments arrived by day two. Every first subsequent menu showed food at home or on hand. Of 36 cash payments only eight saw a meal offer, all affordable with the wage. Of 34 mixed payments six saw one, all affordable with available funds but none with the cash component alone.

| Recipients | Critical hours in current / cash / own arm over next week | Closes with ration in cash → own | Closes with base price funds in cash → own |
|---|---:|---:|---:|
| assigned food | 0 / 0 / 0 | 63 → 63 | 62 → 62 |
| free food | 0.08 / 0 / 0.17 | 48 → 49 | 45 → 49 |
| assigned mixed | 0 / 0.33 / 0.67 | 84 → 82 | 83 → 84 |
| free mixed | 0.17 / 0.33 / 0 | 77 → 77 | 77 → 77 |

**Decision.** Keep version 1. Food failed the near-term prediction. Mixed saved 20 minutes in free versus cash and lost 20 in assigned. The annual changes reflect different hires and subsequent paths. They cannot establish that the rations relieved hunger directly.

| Layout and pay | Annual hours | Difference from reference | Severe | Worse than current | Worse by ≥365 h | Fewer purchases with more hunger | Annual passes |
|---|---:|---:|---:|---:|---:|---:|---:|
| assigned cash | 7,982 | −31,067.58 | 3 | 85 | 0 | 12 | 1 (1) |
| assigned food | 8,041.25 | −31,008.33 | 2 | 87 | 0 | 14 | 1 (102) |
| assigned mixed | 7,228.08 | −31,821.50 | 2 | 86 | 0 | 18 | 0 |
| free cash | 109,328.75 | −701,683.33 | 140 | 87 | 4 | 5 | 0 |
| free food | 121,843 | −689,169.08 | 151 | 108 | 9 | 12 | 0 |
| free mixed | 101,146.83 | −709,865.25 | 127 | 63 | 3 | 10 | 0 |

The purchase proxy follows current buyers of more portions than twice their local lots sold. It cannot identify a specific denied sale. In free 101, shopkeeper 27 paid four portions instead of seven coins. Work rose from 1,873 to 2,142 hours, purchases fell from 394 to 316, household receipts fell from 223 to 79 and hunger rose 1,450.83 hours. In free 73, employer 19 lost 1,035.17 hours under mixed despite fewer poor days (238 → 221). Assigned 1 failed the mixed trend test (6.92 first month, 26.33 last). Eight of twelve assigned mixed recipients lost ground over the year. Eight of eleven free recipients improved.

Daily wallet, treasury, escrow, stocks and weekly cash reconciled. No unpaid earnings. All five arms used identical world, config, cards and skills per pair. Current and shift reproduced #3128 files. Mixed seed 101 reproduced both layouts byte for byte including on the export build. See [units](#by-world) above.

| Seed | Pay | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| assigned 1 | current | 2.0/40.1/512.1 | 2.85 | 0.665 | 45096.2 | 12078 | 58157 | 6.15 | 15282 | 191.1/13.2/24.3/8252.2/1.4/0.0/0.0 |
| assigned 1 | shift | 1.5/5.2/411.7 | 2.93 | 0.655 | 45451.5 | 12679 | 57866 | 6.20 | 15193 | 234.2/1.9/27.2/6668.3/0.6/0.0/0.0 |
| assigned 1 | cash | 1.4/57.0/825.7 | 4.83 | 0.647 | 44774.9 | 12377 | 58015 | 6.09 | 14807 | 210.7/3.9/34.7/9466.5/2.1/0.0/0.0 |
| assigned 1 | food | 0.8/32.2/931.1 | 3.86 | 0.684 | 44521.6 | 11758 | 58182 | 6.08 | 14879 | 230.1/10.2/28.4/10317.7/7.0/0.0/0.0 |
| assigned 1 | mixed | 0.7/6.9/615.0 | 4.28 | 0.683 | 44954.5 | 11809 | 58141 | 6.26 | 15300 | 212.2/17.0/25.2/8238.3/3.1/0.0/0.0 |
| assigned 41 | current | 1.8/70.2/937.6 | 9.91 | 0.741 | 43223.1 | 11345 | 58111 | 6.29 | 13837 | 180.9/1.0/26.7/7984.5/2.9/0.0/0.0 |
| assigned 41 | shift | 0.8/281.9/2090.5 | 13.25 | 0.748 | 42610.8 | 10842 | 58412 | 6.25 | 13197 | 171.8/0.2/24.2/10940.2/5.1/0.0/0.0 |
| assigned 41 | cash | 0.8/76.3/728.2 | 9.34 | 0.748 | 43092.9 | 10996 | 58202 | 6.22 | 13832 | 155.6/1.3/22.3/8231.8/6.1/0.0/0.0 |
| assigned 41 | food | 0.7/44.7/741.2 | 7.89 | 0.757 | 42678.1 | 10815 | 57996 | 6.40 | 13954 | 171.6/0.1/25.5/7324.8/3.4/0.0/0.4 |
| assigned 41 | mixed | 0.4/96.2/835.8 | 8.12 | 0.723 | 44074.3 | 12106 | 58076 | 6.16 | 13848 | 193.1/2.5/22.2/8066.0/4.9/0.0/0.0 |
| assigned 73 | current | 2.2/74.8/992.1 | 7.33 | 0.712 | 44518.5 | 11964 | 58420 | 6.23 | 13742 | 214.3/5.3/27.0/7991.9/3.2/0.0/0.0 |
| assigned 73 | shift | 0.9/94.0/980.9 | 8.60 | 0.716 | 44525.7 | 12728 | 58375 | 6.26 | 13226 | 217.8/3.0/29.7/7980.3/1.8/0.0/0.0 |
| assigned 73 | cash | 0.3/53.7/816.1 | 8.19 | 0.704 | 44757.2 | 12369 | 58361 | 6.20 | 13930 | 200.1/3.7/26.3/8032.3/1.8/0.0/0.0 |
| assigned 73 | food | 0.6/3.9/959.3 | 8.50 | 0.697 | 44449.6 | 12567 | 58490 | 6.28 | 13297 | 234.9/4.7/30.1/7761.6/4.5/0.0/0.0 |
| assigned 73 | mixed | 4.2/35.2/928.8 | 8.83 | 0.713 | 44290.6 | 12152 | 58459 | 6.30 | 13756 | 247.0/3.8/25.4/7438.2/10.2/0.0/0.0 |
| assigned 101 | current | 1.2/177.7/3428.6 | 13.43 | 0.713 | 44172.4 | 11846 | 58956 | 6.03 | 12678 | 163.8/4.2/51.8/10790.2/1.3/0.0/0.0 |
| assigned 101 | shift | 0.6/118.7/2916.2 | 10.67 | 0.712 | 44482.8 | 11739 | 59099 | 6.05 | 12889 | 161.2/5.5/47.3/11692.9/2.8/0.0/0.0 |
| assigned 101 | cash | 1.2/123.5/2979.9 | 10.96 | 0.701 | 44590.6 | 12058 | 58970 | 6.05 | 12855 | 178.9/7.4/43.1/10487.4/2.4/0.0/0.0 |
| assigned 101 | food | 2.0/193.8/2791.5 | 11.12 | 0.701 | 44738.7 | 11831 | 58940 | 6.06 | 13587 | 159.4/13.4/48.4/11134.5/1.4/0.0/0.0 |
| assigned 101 | mixed | 0.4/83.2/2603.2 | 11.86 | 0.701 | 44743.1 | 12307 | 59002 | 6.04 | 12799 | 158.6/10.1/45.5/10888.5/3.0/0.0/0.0 |
| assigned 102 | current | 0.1/44.2/699.1 | 3.58 | 0.667 | 44090.9 | 11595 | 58123 | 6.37 | 14437 | 128.5/57.7/31.9/7477.7/2.3/0.0/0.0 |
| assigned 102 | shift | 0.0/16.5/865.8 | 3.34 | 0.680 | 44215.4 | 11754 | 58242 | 6.35 | 14209 | 120.7/33.0/33.6/7489.2/1.3/0.0/0.0 |
| assigned 102 | cash | 1.4/64.1/908.6 | 4.14 | 0.661 | 44192.1 | 11971 | 57953 | 6.32 | 13976 | 132.2/59.0/37.8/7140.9/2.2/0.0/0.0 |
| assigned 102 | food | 1.8/52.2/808.3 | 4.28 | 0.652 | 44232.5 | 12018 | 57857 | 6.31 | 14031 | 138.7/146.1/41.9/7774.7/3.2/0.0/0.0 |
| assigned 102 | mixed | 3.2/40.7/1008.9 | 4.91 | 0.672 | 44825.9 | 12365 | 58090 | 6.29 | 14224 | 139.2/59.3/39.1/7108.1/2.2/0.0/0.0 |
| assigned 103 | current | 0.9/77.2/2064.8 | 11.75 | 0.697 | 43436.7 | 12327 | 58672 | 6.03 | 12458 | 152.3/7.7/63.1/10493.1/2.8/0.0/0.0 |
| assigned 103 | shift | 0.4/27.0/1263.4 | 9.62 | 0.721 | 43058.9 | 11194 | 58635 | 6.16 | 13464 | 164.1/3.5/70.6/8881.4/1.2/0.0/0.0 |
| assigned 103 | cash | 0.5/95.7/1723.6 | 9.48 | 0.675 | 44165.0 | 12911 | 58489 | 6.04 | 12958 | 164.8/5.3/83.0/10960.7/4.6/0.0/0.0 |
| assigned 103 | food | 1.8/45.8/1809.8 | 10.79 | 0.690 | 43886.7 | 12490 | 58530 | 6.03 | 12829 | 153.4/7.1/54.2/10364.4/5.0/0.0/0.0 |
| assigned 103 | mixed | 1.3/29.3/1236.2 | 9.76 | 0.714 | 43236.5 | 11864 | 58545 | 6.23 | 12665 | 187.9/4.8/86.7/7478.6/3.2/0.0/0.0 |

| Seed | Pay | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| free 1 | current | 0.2/6.2/17939.2 | 65.66 | 0.807 | 36241.8 | 9822 | 49268 | 6.24 | 3648 | 5.7/5.6/20.0/15618.1/1.7/0.0/0.0 |
| free 1 | shift | 0.2/1.2/17413.3 | 62.47 | 0.800 | 36545.8 | 9738 | 49297 | 6.38 | 4124 | 7.0/1.0/18.3/14520.2/2.0/0.0/0.0 |
| free 1 | cash | 0.2/1.2/16331.5 | 64.43 | 0.821 | 36656.8 | 9999 | 49304 | 6.26 | 3811 | 7.4/5.6/16.7/14615.9/4.5/0.0/0.0 |
| free 1 | food | 0.8/1.6/19289.4 | 61.19 | 0.793 | 36080.5 | 9802 | 49257 | 6.22 | 3963 | 4.7/4.8/11.8/15074.4/1.5/0.0/0.0 |
| free 1 | mixed | 0.2/6.1/17822.3 | 66.77 | 0.801 | 36281.4 | 9828 | 49406 | 6.21 | 3559 | 3.7/2.0/16.4/16125.7/2.5/0.0/0.0 |
| free 41 | current | 0.0/62.1/17443.8 | 60.03 | 0.868 | 35183.6 | 9592 | 49398 | 6.14 | 3996 | 10.9/1.2/11.8/19699.0/1.5/0.0/0.0 |
| free 41 | shift | 0.6/40.5/15384.9 | 59.73 | 0.795 | 35645.3 | 9419 | 49344 | 6.14 | 3888 | 6.1/0.0/16.8/16489.9/0.1/0.0/0.0 |
| free 41 | cash | 0.5/72.9/17177.8 | 60.91 | 0.812 | 35406.9 | 9483 | 49443 | 6.12 | 3936 | 10.1/0.7/14.1/19591.1/1.0/0.0/0.0 |
| free 41 | food | 0.1/55.1/18501.3 | 63.66 | 0.820 | 35319.6 | 9702 | 49377 | 6.13 | 3564 | 5.4/0.2/15.3/19112.0/0.8/0.0/0.0 |
| free 41 | mixed | 0.2/97.1/13331.2 | 59.31 | 0.819 | 36212.3 | 9684 | 49173 | 6.15 | 4661 | 5.9/0.0/7.3/15354.3/0.3/0.0/0.0 |
| free 73 | current | 0.8/30.0/17774.0 | 60.08 | 0.752 | 35378.7 | 9082 | 49480 | 6.25 | 4444 | 7.1/3.7/19.8/17032.6/4.4/0.0/0.0 |
| free 73 | shift | 0.4/9.8/16524.8 | 56.19 | 0.787 | 35747.8 | 9211 | 49492 | 6.30 | 4482 | 3.1/4.6/14.2/15968.0/0.4/0.0/0.0 |
| free 73 | cash | 0.2/6.9/17707.8 | 60.19 | 0.743 | 35460.8 | 8989 | 49484 | 6.25 | 4696 | 7.1/3.9/16.4/16508.0/0.7/0.0/0.0 |
| free 73 | food | 0.7/22.1/19071.2 | 61.76 | 0.776 | 35140.5 | 8933 | 49498 | 6.25 | 4188 | 3.1/10.1/11.6/16705.5/0.4/0.0/0.0 |
| free 73 | mixed | 0.9/22.0/17928.1 | 55.10 | 0.735 | 35364.4 | 8830 | 49393 | 6.17 | 4780 | 7.3/6.1/16.6/16008.7/1.9/0.0/0.0 |
| free 101 | current | 0.6/1.5/20358.3 | 64.32 | 0.798 | 35577.7 | 8785 | 49476 | 6.30 | 3962 | 3.5/6.7/14.8/16217.3/1.0/0.0/0.0 |
| free 101 | shift | 0.8/8.8/20558.4 | 65.79 | 0.811 | 35557.8 | 8759 | 49545 | 6.18 | 3969 | 7.5/12.5/15.6/16871.5/1.2/0.0/0.0 |
| free 101 | cash | 0.3/5.8/20085.4 | 66.30 | 0.789 | 35666.8 | 8839 | 49460 | 6.18 | 3560 | 5.8/12.7/16.7/15131.8/1.1/0.0/0.0 |
| free 101 | food | 0.3/1.7/24091.6 | 64.39 | 0.805 | 35023.7 | 8822 | 49455 | 6.10 | 3558 | 3.8/14.2/19.7/18285.3/0.8/0.0/0.0 |
| free 101 | mixed | 0.9/9.1/12913.5 | 61.12 | 0.753 | 37332.0 | 9129 | 49279 | 6.29 | 4542 | 2.2/26.3/10.2/10545.3/3.7/0.0/0.0 |
| free 102 | current | 0.2/6.0/19300.2 | 63.42 | 0.770 | 35791.9 | 9159 | 49505 | 6.10 | 3527 | 5.7/17.0/17.9/16984.5/0.2/0.0/0.0 |
| free 102 | shift | 0.3/5.6/19752.8 | 68.86 | 0.768 | 35495.3 | 9048 | 49502 | 6.15 | 3041 | 7.0/45.0/16.1/14958.3/3.4/0.0/0.0 |
| free 102 | cash | 0.2/1.9/20213.1 | 67.45 | 0.826 | 35552.4 | 9116 | 49585 | 6.10 | 3272 | 4.2/16.5/13.9/17219.3/3.8/0.0/0.0 |
| free 102 | food | 0.8/14.2/21069.7 | 64.36 | 0.769 | 35239.5 | 8974 | 49532 | 6.13 | 3190 | 7.2/38.2/16.4/16605.6/2.3/0.0/0.0 |
| free 102 | mixed | 0.1/2.5/21163.4 | 69.94 | 0.788 | 35139.7 | 9052 | 49545 | 6.13 | 2922 | 5.7/36.3/16.0/16714.5/4.2/0.0/0.0 |
| free 103 | current | 0.7/1.6/20122.3 | 70.71 | 0.806 | 34698.2 | 9437 | 49525 | 6.11 | 2994 | 5.1/11.1/15.9/19333.9/1.6/0.0/0.0 |
| free 103 | shift | 0.7/6.2/18680.0 | 67.90 | 0.810 | 35115.0 | 9516 | 49400 | 6.12 | 3229 | 9.9/16.9/24.2/19080.0/1.2/0.0/0.0 |
| free 103 | cash | 0.6/5.8/17813.2 | 70.20 | 0.809 | 35260.6 | 9706 | 49485 | 6.15 | 3265 | 10.8/7.2/14.7/19425.8/3.6/0.0/0.0 |
| free 103 | food | 0.2/8.4/19819.8 | 68.05 | 0.812 | 34786.1 | 9601 | 49496 | 6.08 | 2956 | 9.4/5.7/12.6/19948.2/0.4/0.0/0.0 |
| free 103 | mixed | 0.8/3.5/17988.2 | 68.86 | 0.779 | 35147.6 | 9573 | 49425 | 6.14 | 3043 | 8.4/11.5/24.6/17794.2/0.6/0.0/0.0 |

## Weekly export of surplus

At `e320eb04d57310c1f2ecd4388f147bbfba1057a3` isolate the effect of an outside buyer on current delivery contracts. Expect sales before spoilage to reduce waste and potentially open later orders. Apply the same harm limits as #3129. A pickup cannot test [advance orders or retention](society-employment.md).

```sh
python3 scripts/society_village.py --runner "$DAY" --out export --profile experimental --export-market
```

Every seventh day before ordinary losses, rotate the first producer by one position. Buy one raw lot each from up to four active residents holding at least two lots and two personal portions, skipping private jobs and cooking. Automatic collection pays 6, 5, 4 and 3 coins net in sequence from a separate 600-coin purse per world. Less than six remaining prevents the next visit. The retained lot can spoil that same day. No freight, dates, imports, checkpoints, simulated destination or forward commitment. Keep #2964 separate.

`export_lots` and `export_revenue` are subsets of goods sold and revenue. No local ready output. The first trade timestamp still describes local exchange. Check every market export against the visit cap, distinct sellers, retained stock, bids and cumulative flows. Daily village money equals 10,900 plus export receipts. Including the buyer it stays 11,500. Both seed 101 layouts replayed byte for byte. Inputs matched current. Zero days below mean no sale.

| World | Lots / coins | First / last sale day | Jobs done | Hunger h 7 30 365 | Severe | Raw cargo lost | Meal price | Work h | Poor % |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| assigned 1 | 49 / 278 | 7 / 357 | 2 | 2.0 14.92 745.17 | 0 | 4539 | 6.18 | 58134 | 4.25 |
| assigned 41 | 47 / 260 | 7 / 364 | 2 | 1.75 76.33 1511.58 | 0 | 4403 | 6.11 | 58399 | 10.17 |
| assigned 73 | 72 / 398 | 7 / 364 | 2 | 2.25 106.58 1201.92 | 0 | 5035 | 6.26 | 58519 | 8.76 |
| assigned 101 | 37 / 208 | 7 / 364 | 1 | 1.17 125.83 3003.92 | 3 | 4618 | 6.05 | 58998 | 10.58 |
| assigned 102 | 45 / 256 | 7 / 364 | 2 | 0.08 11.67 1033.67 | 1 | 4480 | 6.33 | 58201 | 4.13 |
| assigned 103 | 52 / 293 | 7 / 350 | 1 | 0.92 48.33 918.58 | 0 | 4571 | 6.17 | 58450 | 9.35 |
| free 1 | 4 / 24 | 7 / 56 | 1 | 0.17 0.75 17584.42 | 23 | 4580 | 6.23 | 49301 | 65.5 |
| free 41 | 2 / 12 | 7 / 21 | 1 | 0.0 34.33 16069.92 | 22 | 4411 | 6.10 | 49334 | 60.37 |
| free 73 | 0 / 0 | 0 / 0 | 2 | 0.83 30.0 17774.0 | 25 | 4223 | 6.25 | 49480 | 60.08 |
| free 101 | 1 / 6 | 49 / 49 | 1 | 0.58 1.5 19953.25 | 24 | 4119 | 6.16 | 49443 | 67.01 |
| free 102 | 0 / 0 | 0 / 0 | 2 | 0.17 6.0 19300.17 | 25 | 4281 | 6.10 | 49505 | 63.42 |
| free 103 | 1 / 6 | 35 / 35 | 2 | 0.67 1.58 20062.42 | 23 | 4415 | 6.13 | 49498 | 68.34 |

**Do not promote.** Assigned exported 302 lots for 1,693 coins but lost 27,646 raw lots versus 27,404. Free exported eight for 48 and lost 26,029 versus 26,089. Nobody exhausted the purse. Completed contracts stayed at ten and nine respectively. Hunger fell to 8,414.83 and 110,744.17 hours (about 30,635 and 700,268 below reference). Severe counts became four and 142. No annual passes. In free three residents lost at least 365 additional hours, worst 103/27 at +797.42.

Without a local bid, independent harvest normally stops after one speculative lot. A buyer requiring two sees little of that production. Next measure paid service gaps (#3130) and compare advance external orders against pickup at equal volume. Let skilled staff accumulate more progress per hour and compare renewal against replacement and shorter hours at equal saleable demand. Test lost local meals, margin after logistics and recovery when the buyer leaves before changing current.

## Evening municipal counter (#3130)

**Prediction.** If the missing clerk alone prevents a sale, an evening shift should reduce the time hungry buyers spend nearby with sufficient funds and unsold stock. If the binding constraint is distance or cash, opening longer alone should do little. Look for actual extra sales, the public cost and changes in hunger among customers and workers. Reject adoption if ledgers or replay fail, wages go unpaid, severe cases increase, someone loses 365 additional hours or a previous annual pass disappears.

**Design.** At `a7b8cbe9d15a013a535d4b446f208adb8e822c87`, use the archived current inputs above. Repeat both relay arms and the combined seed 101 replay at `2c7be460d01c4b14013b6507cafee1fa2c02a4a3` after the rounding fix. The other arms never use the relief payroll. Use the same six assigned inputs for four annual combinations of rules. Free has no designated merchant. Retain the #3149 cooking and solo harvest choices. For each seed use the following command, setting `src` to its current `full/assigned` directory and choosing a fresh `out`.

```sh
"$DAY" --world "$src/world.json" --config "$src/config.json" --seed "$seed" --policy teacher \
  --days 365 --summary-only --flows --access --hearth cook --pantry solo \
  --civic-seller 'R_00006#0' --counter solo --out "$out"
```

| Arm | Counter | Add --meal-aid | Compare with |
|---|---|---|---|
| current | omit both seller and counter flags | no | #3149 |
| civic | solo | no | current |
| relief | relay | no | civic |
| aid | solo | yes | civic |
| both | relay | yes | aid |

**Scope.** In #3087 buyers could encounter a seller away from the stall. Both counter arms post the same square and timetable. This is assumed public information. Residents can inspect retail offers only nearby, subject to normal menu capacity. There is no long-distance trip planner. Seller 6 serves 08–18. Only relay assigns resident 29 a second routine entry at the same square from 18–22. The ordinary planner can interrupt either routine. The handover is automatic at 18, with a service gap until the replacement arrives. No sales during travel, sleep or other activities. Check the clerk again at settlement. One shelf, price, till and levy account stay with 6. Private suppliers, consignment, shop 7 and replacement businesses retain their own rules. No second stall or deliveries.

**Accounting.** At 22 the treasury owes one coin per complete ten minutes of attended evening service, carrying remaining seconds forward to the next evening. The clerk can earn six coins per hour. This tests a municipal appointment, including the risk of unpaid time if funding fails. It does not test voluntary hiring or automatic renewal. In society-jobs.csv, counter_due records actual seconds and the full amount owed. Match it against the worker's shift_pay and shift_miss. Routine standing is separate from sampled work hours.

**Access.** In society-market.csv, counter gives the clerk (target, NoNpc if closed), stock (amount) and quote each five minutes. counter_access samples awake stationary residents in critical food need without rations, excluding the owner and serving clerk. A gap requires no clerk, proximity, positive stock and enough accessible money at full price. This measures physical opportunity, not a guaranteed sale. counter_menu separately records overlapping barriers at actual critical decisions including route, capacity and the meal offer. Hostility at the civic counter is diagnostic only. The ordinary menu can also describe suppliers and private shops. With aid, its reason explains the lowest stocked quote at a critical decision without a ration. A visible private quote cannot claim municipal aid.

### What changed after the first run

The first relay at `a7b8cbe9d` discarded fractional earnings at each close. Across six years 28 positive shifts without aid and 31 with aid lasted under ten minutes. In the latter group, worker 29 in 101 attended for only 52 seconds on day three. Paying only whole coins per day silently erased that work. The final rule carries the balance. A contract test splits an hour across two evenings (59 minutes plus one) and checks the full six coins, travel exclusion, closing and a treasury shortfall. In the rerun, cumulative wages owed always equalled the floor of cumulative seconds divided by 600.

**Historical replay.** For #3109 use seed 101 with civic seller 6 and aid, omitting counter, hearth and pantry. On day 341 resident 21 had 24 critical hours. All 50 critical decisions without a ration had raw cargo, zero accessible cash and no meal or sale option. There was no stocked quote at 47. At elapsed seconds 29,376,186 and 29,379,500 the seven-coin municipal meal was still inside the 24-hour limit after a grant at 29,293,595. At 29,439,590 the treasury floor blocked aid. The option quota was open all three times. Under current the resident ate two portions and had five critical minutes. This historical failure cannot be attributed solely to missing staff.

[Allcott et al.](https://www.nber.org/papers/w24094) separate differences in retail supply from household demand in US nutrition. Here the outcomes are simulated hunger and feasible purchases. Separate staffed hours, money, offers and actual consumption before attributing an effect to opening hours.

### Access, costs and distribution

Totals across six village years. The access columns are overlapping person-hours. The last two columns count critical menus, not hours. A hostile owner cannot veto civic retail. Quota is measured immediately before checking the posted counter. Clerk-only menus require stock, funds, proximity, feasible route and spare menu capacity. The evening subset covers 18–22.

| Arm | Sampled need | Closed | Remote | No stock | Insufficient funds | Hostile owner | Clerk gap / evening | Quota | Clerk only / evening |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| civic | 5531.75 | 5036.50 | 4674.00 | 1270.92 | 4634.92 | 1316.83 | 58.67 / 14.83 | 11 | 154 / 38 |
| relief | 3792.17 | 3309.33 | 3210.67 | 1396.75 | 3188.58 | 1071.42 | 40.92 / 7.33 | 11 | 107 / 16 |
| aid | 5683.00 | 5275.17 | 4781.08 | 2199.00 | 4696.00 | 1395.58 | 45.83 / 10.33 | 8 | 128 / 30 |
| both | 4151.33 | 3645.75 | 3436.25 | 1638.42 | 3404.75 | 1271.75 | 52.42 / 12.50 | 6 | 152 / 33 |

**Service.** The prediction held without aid but reversed with aid. A larger payroll changes the worker's own food access and subsequent trading. Even eliminating all initial evening gaps could not directly explain thousands of hours of improvement. The matched paths diverged on day one. In seed 1 the evening roster changed cash, inventory and shift coverage. The separate switch from current to civic already changed the stock mask at day zero.

**Repeat work.** Without aid the clerk actually served 1,939.74 of 8,760 scheduled hours, received 11,635 coins over 1,076 days and earned 11,479 after day two. With aid the corresponding numbers were 2,005.96 hours, 12,032 coins, 1,107 days and 11,876 coins after day two. No missed payroll. The clerk's gross production dropped by 951.51 and 761.46 portions versus the respective solo arms. Aggregate production rose by 293.16 and 1,378.18. Other needs also changed. Critical work need rose from 52,990 hours in current to 55,145 in relief and 54,932 in both. Sleep rose from 1,031 to 1,049 and 1,101 hours.

**Who pays.** Relative to solo the additional 531 and 666 municipal meals came with 4,926 and 5,977 more coins in municipal retail receipts. Even these gross receipts were below payroll. They accrue to the existing seller, while the treasury pays wages. Private meal sales rose by 1,320 and 1,274, so there was no aggregate displacement between those arms. Evening receipts alone were 5,847 and 6,113. With aid, 12 evening grants cost 46 coins. Across all hours only four meals were fully covered versus six without the replacement. Without aid no cashless critical menu lacking a ration offered a meal.

Shop 6 is private in current. Take-home counts portions. Gross uses the [same units](#by-world) as above. The last column gives critical hours for the owner, the designated replacement and everyone else.

| Arm | Shop 6 meals / take-home / sales | Others meals / take-home / sales | Grants / coins / fully covered | 29 pay / days after day 2 | 29 gross | Hunger 6 / 29 / others |
|---|---:|---:|---:|---:|---:|---:|
| current | 13553 / 12718 / 136123 | 13385 / 10234 / 125329 | 0 / 0 / 0 | 0 / 0 | 9678.0 | 5.8 / 1368.4 / 7260.0 |
| civic | 1292 / 812 / 12355 | 16585 / 16462 / 169280 | 0 / 0 / 0 | 0 / 0 | 9483.0 | 15.8 / 1035.8 / 7297.4 |
| aid | 1193 / 756 / 11467 | 16437 / 16932 / 170128 | 23 / 127 / 6 | 0 / 0 | 9445.6 | 19.3 / 1087.8 / 7500.8 |
| relief | 1823 / 1172 / 17281 | 17905 / 18388 / 186365 | 0 / 0 / 0 | 11635 / 1064 | 8531.5 | 21.1 / 72.4 / 5767.5 |
| both | 1859 / 1098 / 17444 | 17711 / 18512 / 186049 | 25 / 102 / 4 | 12032 / 1095 | 8684.2 | 18.4 / 175.4 / 6147.8 |

**Distribution.** Without aid, 109 residents improved and 68 worsened versus solo. Of 49 initial net buyers, 28 improved and 20 worsened. The owner lost 5.33 hours, the replacement gained 963.42 and the other 28 residents per village gained 1,529.92 in aggregate. With aid 112 improved and 67 worsened. Among 47 initial net buyers 25 improved and 22 worsened. Compared with current, 90 lost ground without aid and 96 with it. In 41/4 under both, gross production fell from 2,073 to 1,555 portions and goods plus peer receipts from 4,626 to 863 coins despite 652 more hours worked. Meals bought fell from 201 to 22. Hunger rose from 14 to 488.5 hours. Restricting mobile sales, job income and household changes all affect this comparison.

**Original decision for #3168 (superseded by [v2](#current-v2)).** Keep v1. Across six worlds relief reduced hunger to 5,861 hours and both to 6,341.58, respectively 2,773.17 and 2,292.58 below current and 33,188.58 and 32,708 below reference. Yet none of the counter variants passed. In the previously passing seed 1, hunger grew from 6.50 hours in the opening month to 74.08 without aid and 21.83 with it. Lower annual totals alone would conceal the reversal. The experiment covers an assigned village only. There is no game or transfer approval here.

**For #3162.** Use paid orders, staffed minutes, visible refusals, unsold stock and the till as local signals. A closed clerk cannot observe absent buyers. Reserve the hidden need samples for evaluation. Next hold the same funded attendance and wage schedule constant and vary whether the worker can serve customers. This separates income redistribution from extra service. Compare the same shift at actual peak demand before extending hours.

### Matched village years

All control reports matched the archived current runs. The combined seed 101 replay matched byte for byte. Daily balances, household and weekly cash, grants and actual pay reconciled. First day denotes the first difference in common world columns against the comparator above. A dash means no difference or no comparator. Severe counts residents with at least 365 critical hours.

| Seed | Arm | Critical h 7/30/365 | Severe | Poor % | Gini | Gross | Loss | Work h | Meal price | Shop 6 / other meals | Aid coins | First day |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | current | 2.0/40.1/512.1 | 0 | 2.85 | 0.665 | 45096.2 | 12078 | 58157 | 6.15 | 2682 / 2786 | 0 | – |
| 1 | civic | 3.8/11.4/731.2 | 0 | 5.21 | 0.697 | 42329.2 | 9532 | 58042 | 6.29 | 132 / 3300 | 0 | 0 |
| 1 | aid | 3.8/11.4/731.2 | 0 | 5.21 | 0.697 | 42329.2 | 9532 | 58042 | 6.29 | 132 / 3300 | 0 | – |
| 1 | relief | 2.2/6.5/483.9 | 0 | 5.00 | 0.701 | 41843.1 | 9014 | 58013 | 6.30 | 120 / 3614 | 0 | 1 |
| 1 | both | 2.2/6.5/510.7 | 0 | 4.81 | 0.694 | 42052.6 | 9269 | 57928 | 6.32 | 210 / 3478 | 0 | 1 |
| 41 | current | 1.8/70.2/937.6 | 0 | 9.91 | 0.741 | 43223.1 | 11345 | 58111 | 6.29 | 2081 / 2017 | 0 | – |
| 41 | civic | 0.8/131.7/1814.7 | 1 | 11.50 | 0.742 | 40674.9 | 9109 | 58413 | 6.15 | 69 / 2690 | 0 | 0 |
| 41 | aid | 0.8/131.7/2267.0 | 1 | 11.84 | 0.754 | 40450.5 | 9158 | 58435 | 6.14 | 61 / 2479 | 6 | 38 |
| 41 | relief | 0.6/149.6/1770.5 | 0 | 10.79 | 0.748 | 41088.6 | 9540 | 58386 | 6.14 | 72 / 2613 | 0 | 1 |
| 41 | both | 0.6/149.6/1996.5 | 1 | 10.55 | 0.750 | 41128.4 | 9671 | 58373 | 6.15 | 68 / 2728 | 0 | 1 |
| 73 | current | 2.2/74.8/992.1 | 0 | 7.33 | 0.712 | 44518.5 | 11964 | 58420 | 6.23 | 2434 / 2746 | 0 | – |
| 73 | civic | 0.2/192.1/1485.8 | 1 | 11.13 | 0.723 | 41573.2 | 9457 | 58489 | 6.12 | 79 / 2925 | 0 | 0 |
| 73 | aid | 0.2/114.8/1501.2 | 0 | 12.15 | 0.743 | 41435.3 | 9023 | 58348 | 6.12 | 35 / 2985 | 12 | 21 |
| 73 | relief | 0.1/76.8/1247.2 | 0 | 9.36 | 0.711 | 41512.0 | 9494 | 58285 | 6.15 | 66 / 3164 | 0 | 1 |
| 73 | both | 0.1/113.1/1070.9 | 0 | 8.62 | 0.709 | 41702.3 | 9482 | 58045 | 6.21 | 28 / 3270 | 2 | 1 |
| 101 | current | 1.2/177.7/3428.6 | 3 | 13.43 | 0.713 | 44172.4 | 11846 | 58956 | 6.03 | 1932 / 1700 | 0 | – |
| 101 | civic | 4.0/46.3/2157.2 | 1 | 8.79 | 0.718 | 43224.3 | 10176 | 58901 | 6.12 | 470 / 2568 | 0 | 0 |
| 101 | aid | 4.0/35.2/2080.4 | 1 | 10.68 | 0.711 | 42905.9 | 10197 | 58998 | 6.12 | 425 / 2432 | 78 | 20 |
| 101 | relief | 5.9/32.4/1164.9 | 0 | 8.98 | 0.699 | 43299.2 | 10368 | 58998 | 6.17 | 563 / 2853 | 0 | 1 |
| 101 | both | 5.9/32.4/1238.7 | 0 | 8.90 | 0.688 | 43308.1 | 10473 | 58978 | 6.20 | 573 / 2685 | 62 | 1 |
| 102 | current | 0.1/44.2/699.1 | 0 | 3.58 | 0.667 | 44090.9 | 11595 | 58123 | 6.37 | 2564 / 2580 | 0 | – |
| 102 | civic | 0.8/56.2/1227.7 | 1 | 5.72 | 0.686 | 41945.6 | 9804 | 58425 | 6.28 | 250 / 2702 | 0 | 0 |
| 102 | aid | 0.8/56.2/1230.3 | 0 | 5.85 | 0.676 | 42049.3 | 9986 | 58400 | 6.25 | 271 / 2796 | 20 | 37 |
| 102 | relief | 0.0/13.6/764.3 | 1 | 4.62 | 0.664 | 42024.2 | 9867 | 58226 | 6.39 | 513 / 3074 | 0 | 1 |
| 102 | both | 0.0/13.6/1027.8 | 1 | 4.98 | 0.660 | 42119.6 | 10065 | 58244 | 6.38 | 548 / 3069 | 25 | 1 |
| 103 | current | 0.9/77.2/2064.8 | 0 | 11.75 | 0.697 | 43436.7 | 12327 | 58672 | 6.03 | 1860 / 1556 | 0 | – |
| 103 | civic | 0.0/62.9/932.5 | 0 | 7.12 | 0.679 | 42205.4 | 10407 | 58506 | 6.17 | 292 / 2400 | 0 | 0 |
| 103 | aid | 0.0/62.9/797.8 | 0 | 6.56 | 0.679 | 42208.6 | 10359 | 58549 | 6.18 | 269 / 2445 | 11 | 113 |
| 103 | relief | 0.8/17.8/430.2 | 0 | 6.26 | 0.646 | 42478.7 | 10858 | 58372 | 6.19 | 489 / 2587 | 0 | 1 |
| 103 | both | 0.8/17.8/497.1 | 0 | 7.21 | 0.653 | 42446.1 | 10891 | 58313 | 6.20 | 432 / 2481 | 13 | 1 |

## Current v2

**Adoption.** Accept #3130 relief without aid for assigned villages. Keep cooking, personal production and delivery contracts. Free lacks a scheduled seller and retains v1. This is a funded municipal job at a shared stall. It does not show that a private shop can profitably retain a clerk. The annual thresholds remain unchanged for #3131.

**Reassessment.** At `457612226947ae6f15d7fc4db3294cd6f3d46ef1` run the default command above and repeat with fresh directories and the following options on the same twelve inputs. On v3 use `--delivery` to replay the v2 control and add `--counter off` to that for v1. The historical #3128 and #3129 comparisons used v1. A longer retail window could make cash wages easier to spend and change demand for field labor. Look for actual paid hours and better food access in the week after payment. Accept local tradeoffs if severe deprivation falls and no resident loses another 365 critical hours. Check accounting, attendance and deterministic replay. A passing year that changes status requires diagnosis. It does not decide the lab profile.

| Arm | Options after `--profile experimental` |
|---|---|
| v1 | `--counter off` |
| current | none |
| shift (#3128) | `--field-shift` |
| cash, food, mixed (#3129) | `--field-shift --shift-pay cash`, substitute `food` or `mixed` for the other arms |

The counter appointment is separate from all private contracts. The treasury pays the clerk, the owner receives retail revenue and the private employer funds field wages. For the incremental cost use #3130 solo as the counterfactual. The 4,926 extra coins of gross municipal sales fall short of the 11,635 paid. Switching from v1 to v2 also changes the location and civic sale rule. The full hunger reduction cannot be attributed to extra evening sales alone.

**Verification.** All six assigned years matched the corrected relief outputs byte for byte. All 30 free years matched their respective v1 arms. Seed 101 also matched for explicit current, inherited experimental, v1 with the counter off and repeated mixed pay. A 14-day export smoke run on that pair exercised compatibility only. Daily and weekly cash, private escrow, ration transfers and attended counter wages reconciled. No unpaid earnings.

### Who gained

Against #3038, assigned hunger fell from 39,049.58 to 5,861 hours and free from 811,012.08 to 112,937.92. Against v1 the assigned reduction was 2,773.17 hours. Persistent poverty fell from 5,350 to 4,929 person-days, mean Gini from 0.699 to 0.695. Production fell by 12,292 portions alongside 12,014 fewer losses. Unmet work need rose by 2,155 hours. The six clerks lost 1,721 sampled work hours and 1,147 gross portions while their hunger fell from 1,368 to 72 hours. Other residents together saved 1,477 hours.

Across 180 assigned residents, 88 improved, 90 worsened and two tied. Three left severe hunger and 102/20 entered it. Worlds 41, 73 and 102 worsened. Resident 41/4 went from 14 to 359.58 hours despite 530 more hours worked. Production fell from 2,073 to 1,527 portions and goods plus peer receipts from 4,626 to 1,024 coins. Track market access for producers and net buyers in #3162 and #3168. Annual passes fell from one to zero. Assigned 1 improved from 512 to 484 hours but the closing month exceeded the opening month (74.08 vs 6.50), with 548 poor days out of 10,950 just above 5%.

### Reconsidering field pay

**#3128.** Assigned shift pay saved 153.50 hours in total but added 70 poor days. The eleven paid workers spent 35 minutes in critical hunger in the next seven full days versus 30 for those same residents and days under delivery. Resident 102/20 received no private wage in either run. Hunger rose from 367.67 to 634.33 hours, goods and peer receipts fell from 479 to 325 and purchased food portions from 258 to 148 despite higher output. In free, eight residents lost at least 365 additional hours each, including 1/26 (+699.75). Keep delivery as the default. The modest assigned aggregate gain did not reach the paid cohort in the predicted window and the worst existing case deteriorated.

**#3129.** Compared with v2, assigned cash, food and mixed pay raised annual hunger by 972, 850 and 667 hours respectively. Mixed removed the single severe case and passed in 103, but 100 residents worsened and poverty rose by 261 days. During the same seven-day comparison, mixed recipients had 15 critical minutes versus 30 on delivery and five on cash. Food recipients had zero versus zero on delivery. The cohorts differ across offers. In free, mixed saved 11,791 hours and reduced severe cases from 147 to 127, but three residents lost at least 365 hours each, including 73/19 (+1,035). Keep mixed as a comparison in #3164. None of the four wage policies sustained private pay beyond day two. Test demand and productivity in #3162 and #3161 before requiring a particular wage form. A recurring municipal wage does not solve private demand.

Six assigned years per row. Private hires include incomplete contracts. Time is elapsed seconds of the latest hire and day of the latest payment. Eaten counts traced wage portions.

| Layout | Arm | Hires / done / paid people | Latest hire (s) / pay day | Private coins + portions | Eaten worker / other | Counter h / due / paid / missed | 29 gross / work h / hunger h | Shop 6 / other retail receipts |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| assigned | current | 11 / 10 / 8 | 34084 / 1 | 70 + 0 | 0 / 0 | 1939.7 / 11635 / 11635 / 0 | 8531.5 / 7680.9 / 72.4 | 17281 / 186365 |
| assigned | shift | 12 / 12 / 11 | 33921 / 1 | 84 + 0 | 0 / 0 | 1935.9 / 11613 / 11613 / 0 | 8595.3 / 7623.4 / 241.2 | 17194 / 188737 |
| assigned | cash | 24 / 24 / 12 | 11033 / 1 | 288 + 0 | 0 / 0 | 2057.8 / 12345 / 12345 / 0 | 8244.0 / 7322.6 / 124.8 | 18057 / 176863 |
| assigned | food | 15 / 15 / 11 | 111124 / 2 | 0 + 30 | 21 / 4 | 2143.3 / 12857 / 12857 / 0 | 8381.7 / 7451.6 / 211.3 | 17717 / 181225 |
| assigned | mixed | 23 / 23 / 12 | 11153 / 1 | 138 + 23 | 11 / 10 | 1917.1 / 11500 / 11500 / 0 | 8602.6 / 7689.3 / 164.5 | 19388 / 178036 |

Annual totals and per-world detail use the [v1 definitions](#by-world). Free retains the figures in #3128 and #3129 above.

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| assigned | current | 9.67/296.67/5861.00 | 1 | 4929 | 7.50 | 0.695 | 252245.8 | 59141 | 350279 | 6.23 | 81796 | 1049.2/116.7/226.3/55144.6/21.8/0.0/0.0 |
| assigned | shift | 12.58/436.75/5707.50 | 1 | 4999 | 7.61 | 0.693 | 252686.8 | 59208 | 350326 | 6.23 | 83271 | 1062.8/120.4/224.1/54894.2/13.8/0.0/0.0 |
| assigned | cash | 6.67/303.67/6832.92 | 1 | 5138 | 7.82 | 0.692 | 252952.3 | 60111 | 350080 | 6.21 | 82223 | 1081.0/128.8/226.7/54796.0/14.5/0.0/0.0 |
| assigned | food | 8.17/451.25/6710.83 | 1 | 5147 | 7.83 | 0.692 | 252638.9 | 59970 | 350090 | 6.22 | 82070 | 1046.1/120.3/214.9/54640.0/11.6/0.0/0.0 |
| assigned | mixed | 10.50/401.08/6528.25 | 0 | 5190 | 7.90 | 0.695 | 252640.9 | 59703 | 350230 | 6.23 | 81983 | 1109.6/119.9/225.4/56218.6/19.2/0.0/0.0 |

| Layout seed | Arm | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| assigned 1 | current | 2.2/6.5/483.9 | 5.00 | 0.701 | 41843.1 | 9014 | 58013 | 6.30 | 14241 | 194.2/2.9/28.2/8203.1/4.9/0.0/0.0 |
| assigned 1 | shift | 0.5/22.9/267.8 | 5.59 | 0.681 | 42369.9 | 9589 | 57967 | 6.30 | 14752 | 187.3/5.2/31.3/8434.7/1.7/0.0/0.0 |
| assigned 1 | cash | 1.2/21.2/645.7 | 5.99 | 0.693 | 42524.3 | 9684 | 58052 | 6.29 | 14483 | 197.0/1.8/27.3/8292.0/4.5/0.0/0.0 |
| assigned 1 | food | 1.3/23.0/690.9 | 5.54 | 0.688 | 42529.4 | 9557 | 58004 | 6.26 | 14660 | 188.5/5.0/29.0/8128.5/2.2/0.0/0.0 |
| assigned 1 | mixed | 1.8/15.8/723.6 | 5.87 | 0.679 | 42809.9 | 10397 | 57990 | 6.28 | 14329 | 216.7/5.8/35.4/8232.9/3.9/0.0/0.0 |
| assigned 41 | current | 0.6/149.6/1770.5 | 10.79 | 0.748 | 41088.6 | 9540 | 58386 | 6.14 | 12401 | 195.7/3.3/29.0/11771.7/7.7/0.0/0.0 |
| assigned 41 | shift | 0.3/163.5/1388.2 | 10.68 | 0.745 | 40751.5 | 8999 | 58270 | 6.17 | 12860 | 175.0/2.9/27.7/10185.3/5.1/0.0/0.0 |
| assigned 41 | cash | 0.5/106.8/1698.2 | 11.08 | 0.745 | 40536.4 | 9025 | 58374 | 6.14 | 12623 | 161.5/0.8/23.0/11658.2/1.9/0.0/0.0 |
| assigned 41 | food | 1.9/154.2/1172.1 | 10.06 | 0.731 | 40806.5 | 8915 | 58222 | 6.17 | 13205 | 161.6/0.5/24.4/10575.0/1.8/0.0/0.0 |
| assigned 41 | mixed | 0.1/164.2/1732.2 | 11.08 | 0.749 | 40428.3 | 8748 | 58334 | 6.16 | 12579 | 181.8/1.0/24.6/11274.0/2.4/0.0/0.0 |
| assigned 73 | current | 0.1/76.8/1247.2 | 9.36 | 0.711 | 41512.0 | 9494 | 58285 | 6.15 | 12926 | 198.3/3.0/26.2/8031.4/1.3/0.0/0.0 |
| assigned 73 | shift | 1.1/131.1/1173.2 | 10.71 | 0.722 | 42054.3 | 9703 | 58354 | 6.16 | 13011 | 209.3/3.1/20.6/7235.5/2.4/0.0/0.0 |
| assigned 73 | cash | 0.5/120.2/1564.2 | 9.84 | 0.725 | 41604.7 | 9553 | 58295 | 6.13 | 13226 | 217.6/2.0/27.2/7643.7/2.1/0.0/0.0 |
| assigned 73 | food | 1.1/107.2/1810.6 | 10.14 | 0.722 | 41853.9 | 10124 | 58332 | 6.20 | 12681 | 225.2/4.0/25.7/7578.0/2.5/0.0/0.0 |
| assigned 73 | mixed | 0.7/89.8/1416.6 | 11.02 | 0.725 | 41600.0 | 9282 | 58282 | 6.17 | 13506 | 220.3/3.2/23.3/8494.5/1.5/0.0/0.0 |
| assigned 101 | current | 5.9/32.4/1164.9 | 8.98 | 0.699 | 43299.2 | 10368 | 58998 | 6.17 | 13859 | 175.0/2.6/46.2/8607.3/2.6/0.0/0.0 |
| assigned 101 | shift | 6.4/37.0/1226.9 | 7.52 | 0.688 | 43395.7 | 10614 | 58818 | 6.15 | 14236 | 175.6/3.2/42.4/9636.7/1.7/0.0/0.0 |
| assigned 101 | cash | 1.8/20.5/1249.8 | 8.34 | 0.690 | 43307.0 | 10502 | 58847 | 6.14 | 14287 | 173.5/1.9/44.7/9068.2/2.6/0.0/0.0 |
| assigned 101 | food | 2.2/42.4/1383.4 | 7.67 | 0.694 | 43491.3 | 11042 | 58952 | 6.11 | 13579 | 189.5/1.5/44.8/8286.1/1.7/0.0/0.0 |
| assigned 101 | mixed | 1.2/39.0/1528.4 | 9.00 | 0.698 | 43302.4 | 10593 | 58959 | 6.16 | 13463 | 171.5/5.2/45.0/10282.2/3.2/0.0/0.0 |
| assigned 102 | current | 0.0/13.6/764.3 | 4.62 | 0.664 | 42024.2 | 9867 | 58226 | 6.39 | 14062 | 143.4/102.5/33.6/9584.5/3.7/0.0/0.0 |
| assigned 102 | shift | 1.2/56.3/1327.2 | 5.35 | 0.662 | 42196.4 | 10044 | 58335 | 6.37 | 13985 | 145.1/102.6/39.8/9572.8/2.2/0.0/0.0 |
| assigned 102 | cash | 1.4/16.6/977.4 | 5.22 | 0.646 | 42416.4 | 10200 | 58145 | 6.37 | 13763 | 144.5/119.3/31.2/9237.2/1.0/0.0/0.0 |
| assigned 102 | food | 0.6/28.8/984.0 | 5.47 | 0.646 | 41989.2 | 10138 | 58129 | 6.37 | 13826 | 130.1/104.2/37.3/10121.0/1.7/0.0/0.0 |
| assigned 102 | mixed | 3.2/33.1/741.6 | 5.53 | 0.664 | 42028.4 | 10047 | 58374 | 6.38 | 13822 | 150.8/101.2/34.8/9137.3/3.6/0.0/0.0 |
| assigned 103 | current | 0.8/17.8/430.2 | 6.26 | 0.646 | 42478.7 | 10858 | 58372 | 6.19 | 14307 | 142.7/2.4/63.1/8946.6/1.7/0.0/0.0 |
| assigned 103 | shift | 3.0/25.9/324.3 | 5.81 | 0.661 | 41918.9 | 10259 | 58582 | 6.22 | 14427 | 170.6/3.5/62.3/9829.2/0.8/0.0/0.0 |
| assigned 103 | cash | 1.3/18.5/697.5 | 6.46 | 0.650 | 42563.6 | 11147 | 58366 | 6.19 | 13841 | 186.9/3.1/73.2/8896.7/2.4/0.0/0.0 |
| assigned 103 | food | 1.1/95.6/669.8 | 8.12 | 0.670 | 41968.6 | 10194 | 58451 | 6.18 | 14119 | 151.2/5.2/53.8/9951.4/1.7/0.0/0.0 |
| assigned 103 | mixed | 3.5/59.2/385.9 | 4.89 | 0.658 | 42472.0 | 10636 | 58291 | 6.21 | 14284 | 168.6/3.3/62.3/8797.7/4.6/0.0/0.0 |

## Skill and paid field output (#3161)

**Before the run.** Expect an expert to earn the same hourly wage and finish twice as many lots as a novice when both have room. Only buyers can turn this into receipts. Under limited demand expect the extra crop to remain unsold. Equal output with ample storage or more sales without a buyer would refute the model. In the six paired villages compare v2 delivery, fixed shifts and skilled shifts at the posted bid. Expect little repeat employment because shops already restock without contracts. Require exact pay, time, stock and replay. For default adoption look for improved access without increased severe hunger or individual losses of 365 hours or more. Check other needs and the incidence of gains. Keep artificial demand separate.

**Method.** Use the day runner and Python launcher at `d58f4b3d732851da8f4b62b135972ea9ff161334`. Run the default command for the v2 control (on v3 specify `--profile experimental --delivery`). Use two additional directories with `--profile experimental --field-shift` (fixed) and the same options plus `--skilled-shift` (skilled). Both retain assigned evening service and the same private wage bid. Delivery retains its original skill curve and credit on handover. Following the [learning-by-doing comparison](society-employment.md#what-to-test-from-the-literature), separate portable practice from work left at the site. Unlike the assembly study, this trial gives the worker all skill gains and models no organizational learning.

**Rules.** Each field contract covers at most 3,600 attended seconds. Practice follows the worker across jobs. Each complete hour adds one experience point up to five. Initial skill plus experience caps at five. Each second adds 1/3600, 1/3150, 1/2700, 1/2250 or 1/1800 of a lot at the current level. Integer units of 1/378000 avoid rounding. A change of level applies only to future seconds. The employer keeps incomplete progress at that field across contracts until closure. A substitute contributes at their own rate. Hire reserves four shelf portions plus two per whole lot equivalent already spread across unfinished fields, in addition to consignment space. Settlement, including interruption, hands over whole lots once and pays for actual time. Each lot becomes two portions. Field harvest creates the crop directly. No separate seed stock or tool requirement exists. Personal tools and raw cargo remain untouched.

**Audit.** Match `work` to `shift_paid` or `shift_partial` in the jobs file and count `field_lot` handovers against resident and world `field_lots`. Completed jobs count paid hours only for full shifts. Keep `counter_due` out of private payroll. The day experiment has no checkpoint support.

**Correction.** In the first replay at `96051cea7`, worker 19 in assigned 1 was in the field at 8,342 elapsed seconds. The one-site restriction skipped 1,800 seconds after a change of field. Discard these skilled runs. Accumulate time across fields and keep the fractions separate. The contract test now verifies full pay and practice with two half lots on different sites, completion by a substitute, rate changes on the next hour and no double credit after settlement. The v2 and fixed controls were unchanged by this correction.

**Artificial demand.** In the social contract, post the same seven-coin wage to a novice and a master with one tool and one personal cargo lot each. A separate buyer requests meals at seven coins including a one-coin levy. There is no spoilage during this immediate sale. Margin here is receipts less levy and wages.

| Skill | Hours | Lots | Hours per lot | Wage | Requests | Sold portions | Left | Margin |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 1 | 7 | 2 | 2 | 0 | 5 |
| 5 | 1 | 2 | 0.5 | 7 | 2 | 2 | 2 | 5 |
| 1 | 1 | 1 | 1 | 7 | 4 | 2 | 0 | 5 |
| 5 | 1 | 2 | 0.5 | 7 | 4 | 4 | 0 | 17 |

### Village evidence

All six assigned and six free inputs match across arms. Daily balances, weekly cash, private pay, completed and lapsed jobs, escrow and ration transfers reconciled. Full hours and partial shifts together account for 48,626 seconds in assigned and 36,000 in free under skilled pay. No missed payroll or open escrow. Last private hire at 49,391 and 142,208 seconds respectively. The v2 and fixed replays matched #3190. The repeated skilled pair 101 matched byte for byte.

For each layout hold the set of shops fixed across arms using every shop that hired in at least one arm. Count all field seconds including interrupted work. Margin is shop receipts including commissions less goods purchases, private wages and sales tax. Sales count portions from the shop's own shelf. Spoilage covers all its shelf stock. These annual figures cannot isolate receipts or spoilage of a particular hired lot.

| Layout | Arm | Hiring / cohort | Hires | Field h | Accepted lots | h/lot | Wages | Sold / spoiled | Receipts / purchases / tax | Margin |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| assigned | v2 | 11 / 12 | 11 | 9.320 | 10 | 0.932 | 70 | 39288 / 2943 | 223886 / 150711 / 32038 | 41067 |
| assigned | shift | 11 / 12 | 12 | 12.000 | 12 | 1.000 | 84 | 39786 / 2911 | 225675 / 152127 / 32251 | 41213 |
| assigned | skilled | 12 / 12 | 14 | 13.507 | 14 | 0.965 | 94 | 39281 / 2967 | 222853 / 150387 / 31997 | 40375 |
| free | v2 | 6 / 6 | 11 | 13.264 | 9 | 1.474 | 63 | 5670 / 597 | 34136 / 22351 / 5204 | 6518 |
| free | shift | 6 / 6 | 11 | 11.000 | 11 | 1.000 | 77 | 5905 / 585 | 34994 / 22886 / 5295 | 6736 |
| free | skilled | 6 / 6 | 10 | 10.000 | 11 | 0.909 | 70 | 5871 / 574 | 35079 / 22846 / 5295 | 6868 |

**First divergence.** Assigned 1 paid worker 19 seven coins at elapsed second 8,342 in both hourly arms. Skilled delivered two lots instead of one. Worker 28 produced one at 8,832. By day one the shops had received three field lots instead of two and independent cargo sales fell from 13 to 11. Assigned 101 and 102 also diverged on day one. Free 103 diverged on day two. Worker 12 delivered two lots to shop 1 at 104,236 seconds. The second hire of worker 3 at 104,976 disappeared. All other paired daily world totals matched between the two hourly arms. The gain per hour can displace paid work when demand is shallow. The fixed comparison changes the production rule including capacity reservation, so only the controlled sale above isolates initial skill.

Annual totals, mean Gini and poverty share use [v1 definitions](#by-world). Reference rows use the rounded #3038 world tables including an unweighted mean of world prices. Other prices weight by paid meals.

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| assigned | v2 | 9.67/296.67/5861.00 | 1 | 4929 | 7.50 | 0.695 | 252245.8 | 59141 | 350279 | 6.23 | 81796 | 1049.2/116.7/226.3/55144.6/21.8/0.0/0.0 |
| assigned | shift | 12.58/436.75/5707.50 | 1 | 4999 | 7.61 | 0.693 | 252686.8 | 59208 | 350326 | 6.23 | 83271 | 1062.8/120.4/224.1/54894.2/13.8/0.0/0.0 |
| assigned | skilled | 8.83/488.25/5475.25 | 0 | 5206 | 7.92 | 0.692 | 254294.1 | 60521 | 350257 | 6.22 | 83385 | 1037.3/64.0/217.7/54110.6/17.9/0.0/0.0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |
| free | v2 | 2.42/107.33/112937.92 | 147 | 42073 | 64.04 | 0.800 | 212871.9 | 55877 | 296652 | 6.19 | 22571 | 37.9/45.3/100.2/104885.4/10.4/0.0/0.0 |
| free | shift | 3.00/72.17/108314.17 | 137 | 41712 | 63.49 | 0.795 | 214107.0 | 55691 | 296580 | 6.21 | 22733 | 40.6/80.0/105.2/97887.9/8.4/0.0/0.0 |
| free | skilled | 3.83/74.00/107818.42 | 136 | 41960 | 63.87 | 0.791 | 214143.7 | 55772 | 296648 | 6.22 | 22580 | 36.3/71.8/91.7/96964.3/9.2/0.0/0.0 |

| Seed | Arm | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| assigned 1 | v2 | 2.2/6.5/483.9 | 5.00 | 0.701 | 41843.1 | 9014 | 58013 | 6.30 | 14241 | 194.2/2.9/28.2/8203.1/4.9/0.0/0.0 |
| assigned 1 | shift | 0.5/22.9/267.8 | 5.59 | 0.681 | 42369.9 | 9589 | 57967 | 6.30 | 14752 | 187.3/5.2/31.3/8434.7/1.7/0.0/0.0 |
| assigned 1 | skilled | 0.8/32.0/525.4 | 5.55 | 0.678 | 43477.4 | 10663 | 58008 | 6.28 | 14785 | 169.7/5.1/26.0/7902.6/1.7/0.0/0.0 |
| assigned 41 | v2 | 0.6/149.6/1770.5 | 10.79 | 0.748 | 41088.6 | 9540 | 58386 | 6.14 | 12401 | 195.7/3.3/29.0/11771.7/7.7/0.0/0.0 |
| assigned 41 | shift | 0.3/163.5/1388.2 | 10.68 | 0.745 | 40751.5 | 8999 | 58270 | 6.17 | 12860 | 175.0/2.9/27.7/10185.3/5.1/0.0/0.0 |
| assigned 41 | skilled | 0.3/163.5/1388.2 | 10.68 | 0.745 | 40751.5 | 8999 | 58270 | 6.17 | 12860 | 175.0/2.9/27.7/10185.3/5.1/0.0/0.0 |
| assigned 73 | v2 | 0.1/76.8/1247.2 | 9.36 | 0.711 | 41512.0 | 9494 | 58285 | 6.15 | 12926 | 198.3/3.0/26.2/8031.4/1.3/0.0/0.0 |
| assigned 73 | shift | 1.1/131.1/1173.2 | 10.71 | 0.722 | 42054.3 | 9703 | 58354 | 6.16 | 13011 | 209.3/3.1/20.6/7235.5/2.4/0.0/0.0 |
| assigned 73 | skilled | 1.1/131.1/1173.2 | 10.71 | 0.722 | 42054.3 | 9703 | 58354 | 6.16 | 13011 | 209.3/3.1/20.6/7235.5/2.4/0.0/0.0 |
| assigned 101 | v2 | 5.9/32.4/1164.9 | 8.98 | 0.699 | 43299.2 | 10368 | 58998 | 6.17 | 13859 | 175.0/2.6/46.2/8607.3/2.6/0.0/0.0 |
| assigned 101 | shift | 6.4/37.0/1226.9 | 7.52 | 0.688 | 43395.7 | 10614 | 58818 | 6.15 | 14236 | 175.6/3.2/42.4/9636.7/1.7/0.0/0.0 |
| assigned 101 | skilled | 2.6/121.7/1465.5 | 10.19 | 0.694 | 43692.1 | 10890 | 58964 | 6.14 | 14101 | 178.8/4.7/52.6/9160.7/3.0/0.0/0.0 |
| assigned 102 | v2 | 0.0/13.6/764.3 | 4.62 | 0.664 | 42024.2 | 9867 | 58226 | 6.39 | 14062 | 143.4/102.5/33.6/9584.5/3.7/0.0/0.0 |
| assigned 102 | shift | 1.2/56.3/1327.2 | 5.35 | 0.662 | 42196.4 | 10044 | 58335 | 6.37 | 13985 | 145.1/102.6/39.8/9572.8/2.2/0.0/0.0 |
| assigned 102 | skilled | 1.1/14.1/598.7 | 4.60 | 0.650 | 42399.8 | 10007 | 58079 | 6.32 | 14201 | 134.0/44.7/28.6/9797.3/5.0/0.0/0.0 |
| assigned 103 | v2 | 0.8/17.8/430.2 | 6.26 | 0.646 | 42478.7 | 10858 | 58372 | 6.19 | 14307 | 142.7/2.4/63.1/8946.6/1.7/0.0/0.0 |
| assigned 103 | shift | 3.0/25.9/324.3 | 5.81 | 0.661 | 41918.9 | 10259 | 58582 | 6.22 | 14427 | 170.6/3.5/62.3/9829.2/0.8/0.0/0.0 |
| assigned 103 | skilled | 3.0/25.9/324.3 | 5.81 | 0.661 | 41918.9 | 10259 | 58582 | 6.22 | 14427 | 170.6/3.5/62.3/9829.2/0.8/0.0/0.0 |
| free 1 | v2 | 0.2/6.2/17939.2 | 65.66 | 0.807 | 36241.8 | 9822 | 49268 | 6.24 | 3648 | 5.7/5.6/20.0/15618.1/1.7/0.0/0.0 |
| free 1 | shift | 0.2/1.2/17413.3 | 62.47 | 0.800 | 36545.8 | 9738 | 49297 | 6.38 | 4124 | 7.0/1.0/18.3/14520.2/2.0/0.0/0.0 |
| free 1 | skilled | 0.2/1.2/17413.3 | 62.47 | 0.800 | 36545.8 | 9738 | 49297 | 6.38 | 4124 | 7.0/1.0/18.3/14520.2/2.0/0.0/0.0 |
| free 41 | v2 | 0.0/62.1/17443.8 | 60.03 | 0.868 | 35183.6 | 9592 | 49398 | 6.14 | 3996 | 10.9/1.2/11.8/19699.0/1.5/0.0/0.0 |
| free 41 | shift | 0.6/40.5/15384.9 | 59.73 | 0.795 | 35645.3 | 9419 | 49344 | 6.14 | 3888 | 6.1/0.0/16.8/16489.9/0.1/0.0/0.0 |
| free 41 | skilled | 0.6/40.5/15384.9 | 59.73 | 0.795 | 35645.3 | 9419 | 49344 | 6.14 | 3888 | 6.1/0.0/16.8/16489.9/0.1/0.0/0.0 |
| free 73 | v2 | 0.8/30.0/17774.0 | 60.08 | 0.752 | 35378.7 | 9082 | 49480 | 6.25 | 4444 | 7.1/3.7/19.8/17032.6/4.4/0.0/0.0 |
| free 73 | shift | 0.4/9.8/16524.8 | 56.19 | 0.787 | 35747.8 | 9211 | 49492 | 6.30 | 4482 | 3.1/4.6/14.2/15968.0/0.4/0.0/0.0 |
| free 73 | skilled | 0.4/9.8/16524.8 | 56.19 | 0.787 | 35747.8 | 9211 | 49492 | 6.30 | 4482 | 3.1/4.6/14.2/15968.0/0.4/0.0/0.0 |
| free 101 | v2 | 0.6/1.5/20358.3 | 64.32 | 0.798 | 35577.7 | 8785 | 49476 | 6.30 | 3962 | 3.5/6.7/14.8/16217.3/1.0/0.0/0.0 |
| free 101 | shift | 0.8/8.8/20558.4 | 65.79 | 0.811 | 35557.8 | 8759 | 49545 | 6.18 | 3969 | 7.5/12.5/15.6/16871.5/1.2/0.0/0.0 |
| free 101 | skilled | 0.8/8.8/20558.4 | 65.79 | 0.811 | 35557.8 | 8759 | 49545 | 6.18 | 3969 | 7.5/12.5/15.6/16871.5/1.2/0.0/0.0 |
| free 102 | v2 | 0.2/6.0/19300.2 | 63.42 | 0.770 | 35791.9 | 9159 | 49505 | 6.10 | 3527 | 5.7/17.0/17.9/16984.5/0.2/0.0/0.0 |
| free 102 | shift | 0.3/5.6/19752.8 | 68.86 | 0.768 | 35495.3 | 9048 | 49502 | 6.15 | 3041 | 7.0/45.0/16.1/14958.3/3.4/0.0/0.0 |
| free 102 | skilled | 0.3/5.6/19752.8 | 68.86 | 0.768 | 35495.3 | 9048 | 49502 | 6.15 | 3041 | 7.0/45.0/16.1/14958.3/3.4/0.0/0.0 |
| free 103 | v2 | 0.7/1.6/20122.3 | 70.71 | 0.806 | 34698.2 | 9437 | 49525 | 6.11 | 2994 | 5.1/11.1/15.9/19333.9/1.6/0.0/0.0 |
| free 103 | shift | 0.7/6.2/18680.0 | 67.90 | 0.810 | 35115.0 | 9516 | 49400 | 6.12 | 3229 | 9.9/16.9/24.2/19080.0/1.2/0.0/0.0 |
| free 103 | skilled | 1.5/8.1/18184.2 | 70.16 | 0.784 | 35151.7 | 9597 | 49468 | 6.15 | 3076 | 5.7/8.8/10.8/18156.4/2.0/0.0/0.0 |

## Current v3

**Assigned adopts skilled hours at the posted bid.** Against v2, 90 improved, 85 worsened, five tied. The last severe case left that group and nobody lost 365 additional hours. Annual hunger fell by 385.75 hours, including 232.25 relative to fixed hours. The first month was worse, poverty rose by 277 days and the six evening clerks together lost 191.25 hours to hunger while their public payroll rose from 11,635 to 12,105 coins. Resident 41/26 went from 144.75 to 339.50 hours. No private wage in either run. Goods and peer receipts fell from 2,045 to 1,267 and household food received from 321 to 45. Of 490 urgent menus without a ration, 479 lacked a quote. Fixed shifts already had the same outcome in that world. Relative to fixed hours alone the worst loss was 240.75 hours at 1/24.

**Free retains delivery.** Despite 108 gains, 72 losses and 11 fewer severe cases versus v2, six people newly reached severe hunger and seven lost at least 365 additional hours each. Shopkeeper 1/26 gained 87 coins of margin but lost 699.75 hours, received 100 fewer household portions and bought no meals. Fixed and skilled outcomes coincide there. Against fixed pay alone two people lost at least 365 hours, worst at 103/1 (+579.33). The shop paid one worker instead of two for the same two lots. All 2,521 urgent menus without a ration lacked a quote. Check the owner's ability to feed themselves separately from business cash flow.

Neither layout lost an annual pass. All twelve v3 villages still fail #3131 criteria. In #3162 test whether repeated demand raises realized margins before spending money on retention. In #3164 compare the wage forms again on skilled hours. Explicit `--field-shift` alone replays fixed hours in both layouts. Add `--skilled-shift` to test skilled hours in both. The historical export trial still implies delivery, so compare it with `--delivery` and report that change of baseline.

**Profile replay.** All twelve default years matched their selected arms byte for byte in the seed directories. Both layouts of 101 reproduced default, explicit current, inherited experimental, v2, fixed and skilled outputs. The historical control and paired profiles retain their original contract rules.

## Local demand and hiring (#3162)

**Before the run.** With v3 and the shelf rule, independent deliveries usually arrive before a shop reaches its two-portion trigger. Expect a short history of paid sales and funded failures to reveal additional profitable work after day two. If recent deliveries already cover demand or stockouts are actually cash and service failures, payroll should stay near zero. Compare a three-day forecast with the existing rule on identical inputs, separate observed requests from hidden needs and track realized margins, supply, spoilage and severe hunger. Require exact ledgers, time and replay. Adopt by layout only with more paid work after day two and sustained food access, without higher severe counts, individual losses of 365 hours or more, or a comparable cost shifted to other needs. Evaluate the throughput and margin prediction separately from annual transfer.

**Design.** At `39a84b9e44b6ed98d7a9fe5dd232fb2a2796279a` run the village command above twice with `--profile experimental --demand-plan shelf` and `--profile experimental --demand-plan history` in fresh directories. Both start with assigned skilled shifts plus the municipal relay and free delivery. No exports, wage overrides, checkout grants or dated inventory. The first-hour emergency posting is identical. The control keeps the two-portion reorder point.

**Information.** [Anupindi, Dada and Gupta](https://ideas.repec.org/a/inm/ormksc/v17y1998i4p406-423.html) study substitution during vending stockouts. Here the seller can observe attempted purchases, but residents can also trade elsewhere or never approach a shop. Expect sales alone to miss some demand. At settlement count shelf meals and bulk portions. A funded stock refusal replaces that buyer's previous unfilled request at this shop for the day. A sale clears it. Unavailable service and insufficient funds are separate attempt counts and never enter the forecast. This does not infer demand from menus, hidden hunger, other shops, future orders or ration use.

**Reading society-demand.csv.** One row per active shop at daily review. Day d closes realized sales, unfilled portions, cash and service failures, independent deliveries and actual owner output. Forecast for d+1 rounds up the mean of sold plus outstanding funded portions over at most three completed days. Expected independent arrivals round down the matching supply mean. Score against the next observation. This is a forecast of visible demand only. The shelf rule is a stock threshold, so use yesterday's observed demand as the naive forecast on each path.

**Choice.** Shelf inventory loses one portion at review above half the capacity under the undated village rule. The reserve is measured after weekly loss. The target protects the six-portion bulk buffer when the forecast is positive and keeps two portions otherwise, capped at shelf capacity. Deduct usable shelf stock, reserve and funded slots once, then expected independent arrivals. The wallet excludes escrow. Compare one lot's conservative proceeds after levy (lower of bulk or two meals) to the current bid, two-slot cash commitment and owner time valued at the wage for the skill-adjusted harvest duration. A small residual of one or two can justify one cheaper owner block. Only actual uninterrupted field work stocks it, with no second wage or personal cargo. A residual and forecast both at least three can fund two hires. Otherwise accept affordable lots as needed or wait. Buying is a bid, not an instant delivery. Pause describes the closing decision. Spot bids can still fill gaps in accessible shelf stock after allowing for funded slots and planned owner work, unless the daily affordability check disabled purchases. Reserve releases only below two portions. Consignment and stock constraints still apply.

**Recheck.** The first comparison counted pending orders at review, when yesterday's contracts normally had already closed. Between reviews a spot purchase could still cover the same target as newly funded slots. Count two portions per remaining slot when accepting spot bids as well, without blocking delivery against that slot. Recheck both layouts against v3. Expect the largest changes around new hires and no effect on a shop without an active posting.

**Results.** At `39a84b9` assigned hunger rose to 5,723.33 hours. Counting posted slots at purchase in `7b849deb80517dfa581cd413bd43544f2842c015` reduced this to 5,606.17. Free totals held. Below, shelf is v3 and forecast is history after the correction. All 24 strict Teacher years passed the daily accounting checks. The shelf outputs match archived v3 simulation files except for the new demand report. History replayed seed 101 byte for byte. No artificial demand entered these worlds. The social contract separately switches sales from six to zero and back for three days each.

| Seed | Arm | Hunger h 7/30/365 | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned 1 | shelf | 0.8/32.0/525.4 | 5.55 | 0.678 | 43477.4 | 10663 | 58008 | 6.28 | 14785 | 169.7/5.1/26.0/7902.6/1.7/0.0/0.0 |
| assigned 1 | forecast | 0.8/21.9/618.2 | 5.91 | 0.668 | 42837.2 | 10122 | 57881 | 6.32 | 14615 | 201.3/0.6/23.3/8206.0/2.3/0.0/0.0 |
| assigned 41 | shelf | 0.3/163.5/1388.2 | 10.68 | 0.745 | 40751.5 | 8999 | 58270 | 6.17 | 12860 | 175.0/2.9/27.7/10185.3/5.1/0.0/0.0 |
| assigned 41 | forecast | 0.8/101.7/1053.4 | 9.40 | 0.735 | 40327.6 | 8617 | 58252 | 6.29 | 13037 | 159.2/0.1/27.0/10065.3/1.8/0.0/0.0 |
| assigned 73 | shelf | 1.1/131.1/1173.2 | 10.71 | 0.722 | 42054.3 | 9703 | 58354 | 6.16 | 13011 | 209.3/3.1/20.6/7235.5/2.4/0.0/0.0 |
| assigned 73 | forecast | 0.4/104.2/1100.9 | 8.71 | 0.716 | 41296.7 | 9005 | 58273 | 6.23 | 13438 | 166.5/4.1/27.0/7604.7/2.3/0.0/0.0 |
| assigned 101 | shelf | 2.6/121.7/1465.5 | 10.19 | 0.694 | 43692.1 | 10890 | 58964 | 6.14 | 14101 | 178.8/4.7/52.6/9160.7/3.0/0.0/0.0 |
| assigned 101 | forecast | 4.1/78.8/1561.6 | 7.48 | 0.682 | 43580.9 | 10884 | 58872 | 6.38 | 13886 | 188.3/7.6/51.0/9762.3/1.6/0.0/0.0 |
| assigned 102 | shelf | 1.1/14.1/598.7 | 4.60 | 0.650 | 42399.8 | 10007 | 58079 | 6.32 | 14201 | 134.0/44.7/28.6/9797.3/5.0/0.0/0.0 |
| assigned 102 | forecast | 1.2/11.9/812.6 | 3.63 | 0.663 | 40773.1 | 8520 | 58104 | 6.37 | 13531 | 119.2/153.0/34.6/9755.3/3.2/0.0/0.0 |
| assigned 103 | shelf | 3.0/25.9/324.3 | 5.81 | 0.661 | 41918.9 | 10259 | 58582 | 6.22 | 14427 | 170.6/3.5/62.3/9829.2/0.8/0.0/0.0 |
| assigned 103 | forecast | 0.8/16.8/459.5 | 4.50 | 0.651 | 41992.3 | 10484 | 58071 | 6.36 | 13866 | 162.7/3.7/58.9/8549.5/3.4/0.0/0.0 |
| free 1 | shelf | 0.2/6.2/17939.2 | 65.66 | 0.807 | 36241.8 | 9822 | 49268 | 6.24 | 3648 | 5.7/5.6/20.0/15618.1/1.7/0.0/0.0 |
| free 1 | forecast | 0.2/3.4/11987.2 | 53.98 | 0.789 | 37452.4 | 9751 | 49020 | 6.36 | 5503 | 7.1/4.2/17.3/11413.1/1.2/0.0/0.0 |
| free 41 | shelf | 0.0/62.1/17443.8 | 60.03 | 0.868 | 35183.6 | 9592 | 49398 | 6.14 | 3996 | 10.9/1.2/11.8/19699.0/1.5/0.0/0.0 |
| free 41 | forecast | 0.1/103.4/5595.4 | 44.12 | 0.751 | 37889.4 | 9434 | 49007 | 6.58 | 7278 | 1.9/0.2/12.2/13199.2/1.8/0.0/0.0 |
| free 73 | shelf | 0.8/30.0/17774.0 | 60.08 | 0.752 | 35378.7 | 9082 | 49480 | 6.25 | 4444 | 7.1/3.7/19.8/17032.6/4.4/0.0/0.0 |
| free 73 | forecast | 0.3/48.2/8763.0 | 48.16 | 0.780 | 37139.4 | 8884 | 49312 | 6.82 | 6823 | 5.7/2.8/10.8/13239.3/1.1/0.0/0.0 |
| free 101 | shelf | 0.6/1.5/20358.3 | 64.32 | 0.798 | 35577.7 | 8785 | 49476 | 6.30 | 3962 | 3.5/6.7/14.8/16217.3/1.0/0.0/0.0 |
| free 101 | forecast | 0.1/5.2/18732.6 | 60.88 | 0.788 | 36026.6 | 8861 | 49478 | 6.53 | 4367 | 3.9/27.1/19.0/16572.1/1.7/0.0/0.0 |
| free 102 | shelf | 0.2/6.0/19300.2 | 63.42 | 0.770 | 35791.9 | 9159 | 49505 | 6.10 | 3527 | 5.7/17.0/17.9/16984.5/0.2/0.0/0.0 |
| free 102 | forecast | 0.1/20.8/11511.8 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 |
| free 103 | shelf | 0.7/1.6/20122.3 | 70.71 | 0.806 | 34698.2 | 9437 | 49525 | 6.11 | 2994 | 5.1/11.1/15.9/19333.9/1.6/0.0/0.0 |
| free 103 | forecast | 1.3/24.2/9909.3 | 52.21 | 0.775 | 37000.4 | 9810 | 49228 | 6.49 | 5309 | 5.2/5.4/12.7/15710.8/0.3/0.0/0.0 |

Use the same definitions and archived #3038 reference as #3161. Severe means at least 365 hunger hours per resident. Poor days sum daily seven-day poverty flags. Gini is averaged over six worlds. Gross is food equivalent, loss includes spoilage and lots cover the wider market. Needs can overlap.

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | shelf | 8.83/488.25/5475.25 | 0 | 5206 | 7.92 | 0.692 | 254294.1 | 60521 | 350257 | 6.22 | 83385 | 1037.3/64.0/217.7/54110.6/17.9/0.0/0.0 |
| assigned | forecast | 8.00/335.25/5606.17 | 1 | 4340 | 6.61 | 0.686 | 250807.7 | 57632 | 349455 | 6.33 | 82373 | 997.1/169.0/221.8/53943.0/14.6/0.0/0.0 |
| free | shelf | 2.42/107.33/112937.92 | 147 | 42073 | 64.04 | 0.800 | 212871.9 | 55877 | 296652 | 6.19 | 22571 | 37.9/45.3/100.2/104885.4/10.4/0.0/0.0 |
| free | forecast | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

**Private contracts.** Paid hours follow actual work intervals of paid jobs intersected with each window. Margin is gross shop receipts including consignment sales less levy, goods purchases, remittances to consignors and private job payments. Shop 6 and other retail receipts below exclude consignment, as does the forecast. It excludes imputed owner time and the public clerk.

| Layout | Arm | Shops with hires / matched shops | Hires | Field hours | Accepted lots | h / lot | Payroll | Shelf sales / lost (portions) | Revenue / purchases / levy | Margin |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | shelf | 12 / 12 | 14 | 13.507 | 14 | 0.965 | 94 | 39281 / 2967 | 222853 / 150387 / 31997 | 40375 |
| assigned | forecast | 12 / 12 | 25 | 22.463 | 26 | 0.864 | 148 | 38440 / 2208 | 203145 / 131596 / 28883 | 42518 |
| free | shelf | 6 / 6 | 11 | 13.264 | 9 | 1.474 | 63 | 5670 / 597 | 34136 / 22351 / 5204 | 6518 |
| free | forecast | 2 / 6 | 5 | 4.786 | 4 | 1.197 | 26 | 5904 / 357 | 35429 / 20642 / 5117 | 9644 |

| Layout | Arm | Total field h | Paid contract h | Field h after day 2 | Paid h days 3–7 / 3–30 / 3–365 | Jobs / workers with paid work after day 2 | Coins paid after day 2 | Last hire (s) | Last pay day | End escrow |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | shelf | 13.507 | 13.507 | 0.000 | 0.000 / 0.000 / 0.000 | 0 / 0 | 0 | 49391 | 1 | 0 |
| assigned | forecast | 22.463 | 22.463 | 8.956 | 3.330 / 5.330 / 8.956 | 10 / 8 | 54 | 12483630 | 145 | 0 |
| free | shelf | 13.264 | 10.251 | 2.257 | 2.257 / 2.257 / 2.257 | 2 / 2 | 14 | 206131 | 3 | 0 |
| free | forecast | 4.786 | 3.786 | 4.786 | 1.668 / 3.786 / 3.786 | 4 / 3 | 26 | 829455 | 10 | 0 |

| Layout | Arm | Hires / done / paid people | Latest hire (s) / pay day | Private coins + portions | Eaten worker / other | Counter h / due / paid / missed | 29 gross / work h / hunger h | Shop 6 / other retail receipts |
|---|---|---|---|---|---|---|---|---|
| assigned | shelf | 14 / 13 / 12 | 49391 / 1 | 94 + 0 | 0 / 0 | 2017.9 / 12105 / 12105 / 0 | 8410.1 / 7381.5 / 263.7 | 20072 / 183437 |
| assigned | forecast | 25 / 21 / 19 | 12483630 / 145 | 148 + 0 | 0 / 0 | 2071.0 / 12424 / 12424 / 0 | 8651.9 / 7469.5 / 231.7 | 15120 / 186073 |
| free | shelf | 11 / 9 / 7 | 206131 / 3 | 63 + 0 | 0 / 0 | 0.0 / 0 / 0 / 0 | 6586.9 / 9261.5 / 4867.5 | 4995 / 27085 |
| free | forecast | 5 / 4 / 3 | 829455 / 10 | 26 + 0 | 0 / 0 | 0.0 / 0 / 0 / 0 | 7045.1 / 9450.5 / 3687.0 | 5387 / 29498 |

**Observed changes.** Score shop days 4–365 after three observations. A drop halves visible demand or more from at least four portions. Rebound reaches the pre-drop level the next day. These subsets depend on the arm. MAE compares yesterday's three-day projection and yesterday's demand against today's sales plus funded shortfall. Report outstanding portions and empty closes as totals, excess above the history target after loss, cash margin and paid hours as daily means.

| Layout | Arm | Event | Days | MAE history / naive | Short / empty | Excess | Margin | Paid h |
|---|---|---|---|---|---|---|---|---|
| assigned | shelf | all | 4344 | 3.105 / 3.786 | 5 / 509 | 1.982 | 9.332 | 0.000 |
| assigned | shelf | drop | 423 | 5.998 / 8.348 | 0 / 0 | 3.314 | 3.376 | 0.000 |
| assigned | shelf | rebound | 97 | 5.258 / 9.804 | 0 / 0 | 2.546 | 17.041 | 0.000 |
| assigned | forecast | all | 4344 | 2.775 / 3.355 | 12 / 1308 | 0.234 | 9.813 | 0.002 |
| assigned | forecast | drop | 330 | 7.142 / 9.200 | 0 / 1 | 0.894 | 1.773 | 0.009 |
| assigned | forecast | rebound | 79 | 4.722 / 9.987 | 2 / 0 | 0.241 | 23.544 | 0.000 |
| free | shelf | all | 2172 | 1.216 / 1.380 | 0 / 0 | 3.607 | 3.037 | 0.000 |
| free | shelf | drop | 121 | 4.975 / 6.529 | 0 / 0 | 5.223 | 3.231 | 0.000 |
| free | shelf | rebound | 34 | 3.559 / 6.794 | 0 / 0 | 6.147 | 12.118 | 0.000 |
| free | forecast | all | 2172 | 1.292 / 1.500 | 2 / 860 | 0.713 | 4.447 | 0.001 |
| free | forecast | drop | 165 | 4.073 / 5.600 | 0 / 1 | 0.855 | 1.970 | 0.013 |
| free | forecast | rebound | 37 | 3.730 / 6.378 | 0 / 0 | 0.054 | 18.243 | 0.000 |

Assigned history recorded 3,841 pauses, 482 buy decisions, 16 owner plans and five postings over this window. Free recorded 2,098, 62, 11 and one respectively. Owners actually supplied 26 and 18 portions. Cash and unavailable attempts moved from 4/3,748 to 6/3,746 assigned and 0/739 to 1/561 free. Three-day smoothing beats persistence within each path but free forecast error rises across arms. Empty closes increase even where sales rise. The rule buys less speculative stock and accepts the risk of missing a later buyer.

## Current v4

**Free adopts history.** Hunger rose at day 30 but fell by 46,438.67 hours at year end. Across 180 residents, 164 gained and 16 lost. Sixty-seven left severe hunger and 101/5 entered it. Nobody lost another 365 hours. At the first divergence in 101 the shelf shop locked 14 coins at day one close and history skipped that posting. Worst loss 101/20 went from 708.83 to 1,040 hours despite buying 328 bulk portions versus 280 and receiving 1,229 versus 1,040 in goods and peer sales. Household outflow rose from 24 to 511, intake from 65 to 301, food eaten fell from 791 to 756 and urgent menus without quotes rose from 881 to 1,353. Check access and household sharing before assuming wage relief reaches this resident. Neither arm paid them private contract wages.

Sales and margin rose and shop loss fell. Overall paid hours fell. After day two two workers on seed 73 gave way to three workers on 102 and 103, with no pay beyond day ten. This supports a food access improvement but cannot establish sustained employment or isolate the effect of any single procurement action.

**Assigned keeps the shelf rule.** In seed 1 cargo sales diverged on day two (21 versus 18). History generated paid work after day two only on 101 and 103. Margin improved but shelf sales fell, hunger rose 130.92 hours, social need rose 105 hours and 101/21 became severe. Of 180 residents 87 improved, 89 worsened and four tied. Best change 73/26 saved 204 hours. Worst loss 101/28 rose from 83.75 to 226.33 hours. No additional loss reached 365 hours. Neither layout gained or lost an annual pass. All twelve selected worlds still fail the transfer criteria.

**Replay and next test.** All twelve default years reproduced the selected outputs. Seed 101 matched explicit current and inherited experimental, and both forced rules replayed. Export and mixed skilled pay completed separate 14-day smoke runs. For #3163 compare finite external orders with matched delivery rules and measure household displacement. For #3164 separate recurring public service from sporadic field work. Reserve independent worlds and transfer for #3131.

## Advance export orders (#3163)

**Before the run.** Starting at `17648896093e89a4badb9acc27d0ef87fcbc8632`, keep current v4 including skilled assigned shifts. Run the village command in five fresh directories with `--profile experimental --export-policy POLICY`. Closed has no buyer. Spot collects ready stock. Advance posts binding one-lot bids a day before the same pickup. The suffix `-open` removes only the one raw lot left behind in spot and advance. Keep two personal portions in every export arm. Use six matched seeds, both layouts, strict Teacher and 7/30/365 cuts. No imports, shipping or replenishment.

**Prediction.** The [export order experiment](society-employment.md) motivated testing access to demand. Unlike rug producers, villagers can eat their harvest and have no modeled quality premium. Expect producers without a local bid to spend field time on a second lot and earn more than under spot, particularly in free villages. If removing the stock floor alone unlocks exports and advance contracts mostly expire, the binding constraint is disposable inventory or labor. Test repeat local hiring separately. Adopt per layout for improved food access and sustained producer gains with reconciled stocks, time, obligations, deterministic replay and no serious displacement. Tolerate small individual losses but stop for an increase in severe counts, any additional 365 hunger hours per resident, comparable harm to other needs or broken accounting. Check lost annual passes separately from adoption.

**Mechanism at `2d9b0f599817a06de1d13797796ec5913b37722e`.** One visiting buyer starts with 600 coins per world. Every seventh day the buyer can take at most four lots, at most one per seller, for 6, 5, 4 and 3 coins in rotating order. Stop when the next bid exceeds available funds. The old `--export-market` still pairs spot with delivery contracts. Use the new policy switch to keep current labor.

Spot visits before ordinary daily spoilage. Advance makes the same trip but fills its list one day earlier from people with cargo or previous harvests. A missing seller, fewer than two personal portions, an active private job, cooking or a higher remembered local bid can prevent acceptance. Acceptance encumbers one slot and its price inside the purse. A missed pickup never rolls over or gets a replacement seller that week. In `society-market.csv`, pair `export_accept` with `export`, `export_cancel` or `export_expire` by producer, price and next collection day. Refused terms use `export_refuse`. Only collection debits real cargo, credits the producer and reduces the purse. A locally sold or cooked lot cannot be paid for twice.

Without a local bid, one planned export above the usual single speculative lot can use a second hour of actual independent field labor, once per order. `export_work` reports these extra seconds, including work on orders that subsequently fail. No wage, extra speed, automatic field trip or guaranteed payment. With the floor removed a single lot already meets the order. The order then changes who can sell at pickup, without raising that production cap. A retained lot can spoil in the very next maintenance step. It is not a guaranteed local meal.

**Evidence.** All 60 years used identical inputs within each matched comparison. Closed reproduced v4 seed files. Both advance policies repeated 101 byte for byte. Daily village assets including homes, treasury and local escrow were 10,900 plus realized export revenue. The visitor retained 600 minus that revenue, including any outstanding bids. Every accepted bid matched exactly one pickup, cancellation or expiry by seller, date and price. All ended settled. Resident sales and physical outflow matched market events. Private contract intervals and wage transfers reconciled. The contract test separately forces shortage, actual work, an unsafe collection, late pickup and a spent purse. No scenario creates a port.

<details>
<summary>All matched village years</summary>

| World | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) | Export lots / coins | Jobs done | Retail margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned 1 | closed | 0.75/32.00/525.42 | 0 | 608 | 5.55 | 0.678 | 43477.4 | 10663 | 58008 | 6.28 | 14785 | 169.7/5.1/26.0/7902.6/1.7/0.0/0.0 | 0 / 0 | 2 | 8700 |
| assigned 1 | spot | 0.75/18.25/642.67 | 0 | 608 | 5.55 | 0.677 | 43553.1 | 10951 | 58089 | 6.33 | 14831 | 199.3/35.2/30.2/7958.7/3.2/0.0/0.0 | 38 / 207 | 2 | 8562 |
| assigned 1 | spot-open | 0.75/14.92/564.92 | 0 | 503 | 4.59 | 0.699 | 43020.4 | 10466 | 57988 | 6.36 | 14759 | 224.8/12.7/28.8/8148.9/5.7/0.0/0.0 | 128 / 596 | 2 | 9174 |
| assigned 1 | advance | 0.75/9.33/588.17 | 0 | 547 | 5.00 | 0.657 | 43413.9 | 11057 | 57876 | 6.33 | 14447 | 230.1/23.8/32.2/7691.7/4.0/0.0/0.0 | 11 / 50 | 2 | 8730 |
| assigned 1 | advance-open | 0.75/5.92/695.42 | 0 | 587 | 5.36 | 0.695 | 42469.0 | 9987 | 58129 | 6.31 | 14336 | 211.7/9.3/28.8/8447.3/4.9/0.0/0.0 | 42 / 197 | 2 | 8669 |
| assigned 41 | closed | 0.33/163.50/1388.17 | 0 | 1169 | 10.68 | 0.745 | 40751.5 | 8999 | 58270 | 6.17 | 12860 | 175.0/2.9/27.7/10185.3/5.1/0.0/0.0 | 0 / 0 | 2 | 6911 |
| assigned 41 | spot | 0.33/185.58/1544.33 | 0 | 1160 | 10.59 | 0.751 | 40887.0 | 8993 | 58316 | 6.17 | 13033 | 154.2/1.5/26.4/10897.7/2.7/0.0/0.0 | 18 / 104 | 2 | 6267 |
| assigned 41 | spot-open | 0.33/117.33/1672.50 | 0 | 1293 | 11.81 | 0.764 | 41992.4 | 10439 | 58256 | 6.18 | 12800 | 175.8/0.7/24.8/11222.8/4.4/0.0/0.0 | 122 / 598 | 2 | 5927 |
| assigned 41 | advance | 0.33/137.17/1424.00 | 0 | 999 | 9.12 | 0.738 | 40781.5 | 9002 | 58230 | 6.18 | 13104 | 179.2/0.7/24.9/10852.8/3.4/0.0/0.0 | 18 / 83 | 2 | 6256 |
| assigned 41 | advance-open | 0.33/162.08/1180.67 | 0 | 1032 | 9.42 | 0.740 | 41241.1 | 9512 | 58261 | 6.18 | 13157 | 160.9/2.0/26.7/9880.6/4.4/0.0/0.0 | 45 / 199 | 2 | 6264 |
| assigned 73 | closed | 1.08/131.08/1173.17 | 0 | 1173 | 10.71 | 0.722 | 42054.3 | 9703 | 58354 | 6.16 | 13011 | 209.3/3.1/20.6/7235.5/2.4/0.0/0.0 | 0 / 0 | 2 | 6296 |
| assigned 73 | spot | 1.08/130.33/960.92 | 0 | 1017 | 9.29 | 0.724 | 42038.3 | 9682 | 58129 | 6.25 | 13636 | 241.8/0.4/25.1/6786.6/2.4/0.0/0.0 | 29 / 167 | 2 | 7666 |
| assigned 73 | spot-open | 1.08/110.08/1244.00 | 0 | 1037 | 9.47 | 0.746 | 41915.0 | 9784 | 58285 | 6.17 | 12981 | 237.0/0.7/26.4/7587.1/6.8/0.0/0.0 | 125 / 596 | 2 | 6721 |
| assigned 73 | advance | 1.08/115.67/1176.25 | 0 | 1013 | 9.25 | 0.721 | 42011.4 | 9706 | 58265 | 6.18 | 13322 | 240.8/2.5/23.9/6901.8/3.3/0.0/0.0 | 16 / 70 | 2 | 6681 |
| assigned 73 | advance-open | 1.08/134.75/1248.67 | 0 | 1120 | 10.23 | 0.723 | 41883.1 | 9734 | 58299 | 6.19 | 13181 | 228.1/2.1/28.7/7109.0/1.5/0.0/0.0 | 45 / 195 | 2 | 6459 |
| assigned 101 | closed | 2.58/121.67/1465.50 | 0 | 1116 | 10.19 | 0.694 | 43692.1 | 10890 | 58964 | 6.14 | 14101 | 178.8/4.7/52.6/9160.7/3.0/0.0/0.0 | 0 / 0 | 2 | 5497 |
| assigned 101 | spot | 2.58/105.08/1749.42 | 0 | 1058 | 9.66 | 0.720 | 43444.1 | 10699 | 58802 | 6.09 | 13662 | 177.9/4.3/42.1/9320.0/3.8/0.0/0.0 | 28 / 163 | 2 | 4837 |
| assigned 101 | spot-open | 2.58/35.92/907.50 | 0 | 861 | 7.86 | 0.707 | 43760.7 | 11114 | 58794 | 6.16 | 14074 | 160.9/2.2/49.8/8891.0/2.2/0.0/0.0 | 126 / 596 | 2 | 6147 |
| assigned 101 | advance | 2.58/144.75/1841.33 | 0 | 1006 | 9.19 | 0.692 | 43306.8 | 10837 | 58847 | 6.09 | 13979 | 173.8/2.0/52.6/10455.8/3.9/0.0/0.0 | 9 / 39 | 2 | 4837 |
| assigned 101 | advance-open | 2.58/86.58/1429.83 | 0 | 1035 | 9.45 | 0.714 | 43660.1 | 10610 | 59013 | 6.13 | 14078 | 172.9/1.2/49.5/8927.7/2.4/0.0/0.0 | 53 / 236 | 2 | 5513 |
| assigned 102 | closed | 1.08/14.08/598.67 | 0 | 504 | 4.60 | 0.650 | 42399.8 | 10007 | 58079 | 6.32 | 14201 | 134.0/44.7/28.6/9797.3/5.0/0.0/0.0 | 0 / 0 | 2 | 7335 |
| assigned 102 | spot | 1.08/40.83/928.33 | 1 | 549 | 5.01 | 0.655 | 42196.8 | 10327 | 58165 | 6.39 | 13599 | 139.2/49.3/33.0/9882.0/3.2/0.0/0.0 | 24 / 142 | 2 | 7729 |
| assigned 102 | spot-open | 1.08/25.50/654.92 | 0 | 428 | 3.91 | 0.690 | 42282.8 | 10046 | 57982 | 6.41 | 13816 | 147.0/140.8/34.3/10164.8/2.5/0.0/0.0 | 129 / 598 | 2 | 8092 |
| assigned 102 | advance | 1.08/16.92/923.08 | 0 | 517 | 4.72 | 0.656 | 42151.5 | 10023 | 58298 | 6.34 | 13747 | 157.5/180.9/33.0/10038.5/3.3/0.0/0.0 | 9 / 37 | 2 | 7356 |
| assigned 102 | advance-open | 1.08/9.67/775.83 | 1 | 489 | 4.47 | 0.665 | 42029.8 | 10086 | 58202 | 6.36 | 13889 | 140.5/115.1/36.2/9560.2/3.4/0.0/0.0 | 40 / 179 | 2 | 7859 |
| assigned 103 | closed | 3.00/25.92/324.33 | 0 | 636 | 5.81 | 0.661 | 41918.9 | 10259 | 58582 | 6.22 | 14427 | 170.6/3.5/62.3/9829.2/0.8/0.0/0.0 | 0 / 0 | 3 | 5636 |
| assigned 103 | spot | 3.00/15.50/368.25 | 0 | 509 | 4.65 | 0.656 | 42968.8 | 11450 | 58160 | 6.19 | 14324 | 164.7/3.3/85.1/8423.5/4.7/0.0/0.0 | 53 / 293 | 3 | 5516 |
| assigned 103 | spot-open | 3.00/20.75/284.42 | 0 | 551 | 5.03 | 0.680 | 42554.3 | 10909 | 58080 | 6.23 | 14564 | 169.9/3.5/72.7/8030.8/6.1/0.0/0.0 | 129 / 597 | 3 | 6307 |
| assigned 103 | advance | 3.00/50.67/693.00 | 0 | 605 | 5.53 | 0.647 | 43110.6 | 11706 | 58345 | 6.17 | 13991 | 162.4/5.7/77.3/9023.4/3.7/0.0/0.0 | 16 / 58 | 3 | 5209 |
| assigned 103 | advance-open | 3.00/26.25/414.75 | 0 | 740 | 6.76 | 0.681 | 42457.9 | 10647 | 58399 | 6.20 | 14483 | 153.7/3.4/58.2/8238.0/3.5/0.0/0.0 | 49 / 216 | 3 | 5478 |
| free 1 | closed | 0.17/3.42/11987.17 | 14 | 5911 | 53.98 | 0.789 | 37452.4 | 9751 | 49020 | 6.36 | 5503 | 7.1/4.2/17.3/11413.1/1.2/0.0/0.0 | 0 / 0 | 0 | 1487 |
| free 1 | spot | 0.17/3.42/16928.50 | 22 | 7062 | 64.49 | 0.819 | 36186.9 | 9516 | 49281 | 6.30 | 4055 | 8.2/1.2/12.9/15750.9/3.2/0.0/0.0 | 1 / 6 | 0 | 1446 |
| free 1 | spot-open | 0.17/2.17/12653.33 | 15 | 5363 | 48.98 | 0.749 | 37635.3 | 9853 | 49185 | 6.36 | 5689 | 6.2/1.0/9.6/14074.8/0.1/0.0/0.0 | 60 / 316 | 0 | 2002 |
| free 1 | advance | 0.50/13.42/16629.67 | 19 | 6926 | 63.25 | 0.787 | 36586.5 | 9857 | 49150 | 6.35 | 4031 | 7.1/7.5/17.7/13815.2/2.5/0.0/0.0 | 1 / 4 | 0 | 1454 |
| free 1 | advance-open | 0.17/1.92/10762.58 | 11 | 5940 | 54.25 | 0.765 | 37739.2 | 9995 | 49057 | 6.30 | 5647 | 5.0/3.3/15.0/13245.8/2.4/0.0/0.0 | 10 / 50 | 0 | 1507 |
| free 41 | closed | 0.08/103.42/5595.42 | 5 | 4831 | 44.12 | 0.751 | 37889.4 | 9434 | 49007 | 6.58 | 7278 | 1.9/0.2/12.2/13199.2/1.8/0.0/0.0 | 0 / 0 | 0 | 1525 |
| free 41 | spot | 0.08/103.08/12547.92 | 15 | 5865 | 53.56 | 0.792 | 36254.4 | 9439 | 49325 | 6.63 | 4904 | 8.2/1.1/14.0/17270.8/0.7/0.0/0.0 | 1 / 6 | 0 | 1710 |
| free 41 | spot-open | 0.08/79.08/7137.67 | 6 | 4762 | 43.49 | 0.809 | 37452.1 | 9360 | 49159 | 6.68 | 6843 | 2.1/0.1/7.5/16116.5/0.2/0.0/0.0 | 48 / 262 | 0 | 2152 |
| free 41 | advance | 0.08/103.08/11508.08 | 14 | 5615 | 51.28 | 0.777 | 36282.8 | 9430 | 49285 | 6.66 | 5161 | 4.0/2.8/15.5/17025.2/2.3/0.0/0.0 | 1 / 4 | 0 | 1662 |
| free 41 | advance-open | 0.08/103.42/8870.25 | 8 | 5078 | 46.37 | 0.801 | 36797.6 | 9210 | 49200 | 6.62 | 6113 | 6.8/0.4/10.4/16280.3/0.5/0.0/0.0 | 15 / 72 | 0 | 1652 |
| free 73 | closed | 0.33/48.17/8763.00 | 10 | 5274 | 48.16 | 0.780 | 37139.4 | 8884 | 49312 | 6.82 | 6823 | 5.7/2.8/10.8/13239.3/1.1/0.0/0.0 | 0 / 0 | 0 | 1861 |
| free 73 | spot | 0.33/53.50/10568.58 | 15 | 5716 | 52.20 | 0.768 | 36751.6 | 9128 | 49313 | 6.79 | 5728 | 3.5/2.0/12.0/14094.2/1.1/0.0/0.0 | 2 / 12 | 3 | 1845 |
| free 73 | spot-open | 0.33/50.42/4740.83 | 3 | 3539 | 32.32 | 0.702 | 38612.1 | 9155 | 49091 | 6.72 | 8813 | 2.2/0.7/13.8/11728.9/0.4/0.0/0.0 | 55 / 298 | 0 | 2072 |
| free 73 | advance | 0.33/11.83/5964.00 | 3 | 4297 | 39.24 | 0.725 | 38033.4 | 9084 | 49085 | 6.78 | 7505 | 6.9/2.8/15.2/10288.0/0.1/0.0/0.0 | 1 / 6 | 0 | 1725 |
| free 73 | advance-open | 0.33/59.00/6446.67 | 6 | 4193 | 38.29 | 0.776 | 37892.9 | 8925 | 49181 | 6.77 | 8292 | 1.7/1.2/9.4/12802.1/0.6/0.0/0.0 | 13 / 60 | 0 | 1634 |
| free 101 | closed | 0.08/5.25/18732.58 | 24 | 6666 | 60.88 | 0.788 | 36026.6 | 8861 | 49478 | 6.53 | 4367 | 3.9/27.1/19.0/16572.1/1.7/0.0/0.0 | 0 / 0 | 0 | 1681 |
| free 101 | spot | 0.08/5.25/17460.08 | 21 | 6431 | 58.73 | 0.773 | 36145.7 | 8772 | 49462 | 6.53 | 4505 | 5.7/8.6/15.2/15613.1/2.2/0.0/0.0 | 1 / 6 | 0 | 1680 |
| free 101 | spot-open | 0.08/6.83/14166.42 | 18 | 5673 | 51.81 | 0.735 | 37093.2 | 8981 | 49322 | 6.41 | 5180 | 8.8/35.0/16.3/13492.1/1.8/0.0/0.0 | 43 / 220 | 0 | 1882 |
| free 101 | advance | 0.08/8.67/19249.25 | 22 | 6662 | 60.84 | 0.742 | 35843.3 | 8669 | 49426 | 6.54 | 4458 | 5.7/11.8/18.6/16966.4/1.4/0.0/0.0 | 5 / 27 | 2 | 1673 |
| free 101 | advance-open | 0.08/3.00/18324.33 | 24 | 6375 | 58.22 | 0.793 | 35950.3 | 8560 | 49456 | 6.60 | 4948 | 8.2/28.7/28.2/16710.3/4.6/0.0/0.0 | 10 / 44 | 2 | 1768 |
| free 102 | closed | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 102 | spot | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 102 | spot-open | 0.08/8.25/15806.58 | 22 | 6230 | 56.89 | 0.747 | 36279.9 | 8936 | 49552 | 6.51 | 5100 | 2.6/50.4/14.3/17410.2/0.5/0.0/0.0 | 36 / 182 | 0 | 1951 |
| free 102 | advance | 0.08/4.08/13537.67 | 16 | 6051 | 55.26 | 0.742 | 37074.8 | 9422 | 49390 | 6.44 | 5077 | 4.5/17.2/11.1/14363.9/0.1/0.0/0.0 | 2 / 9 | 2 | 1497 |
| free 102 | advance-open | 0.08/20.83/3360.42 | 1 | 3637 | 33.21 | 0.603 | 39630.8 | 9386 | 48812 | 6.52 | 8439 | 4.2/14.1/9.4/7744.3/0.1/0.0/0.0 | 24 / 115 | 2 | 1512 |
| free 103 | closed | 1.33/24.17/9909.33 | 13 | 5717 | 52.21 | 0.775 | 37000.4 | 9810 | 49228 | 6.49 | 5309 | 5.2/5.4/12.7/15710.8/0.3/0.0/0.0 | 0 / 0 | 2 | 1524 |
| free 103 | spot | 1.33/8.00/13861.00 | 18 | 6332 | 57.83 | 0.786 | 35739.2 | 9349 | 49379 | 6.46 | 4104 | 7.7/12.6/17.7/18416.7/3.2/0.0/0.0 | 1 / 6 | 2 | 1517 |
| free 103 | spot-open | 1.33/12.00/4180.08 | 1 | 3405 | 31.10 | 0.666 | 38536.8 | 9498 | 48895 | 6.49 | 8147 | 4.2/4.1/16.0/11898.2/0.6/0.0/0.0 | 70 / 365 | 2 | 1837 |
| free 103 | advance | 1.33/11.17/9200.25 | 8 | 6771 | 61.84 | 0.742 | 37207.6 | 9905 | 48982 | 6.26 | 5184 | 4.0/32.7/13.7/10842.8/1.5/0.0/0.0 | 0 / 0 | 2 | 1392 |
| free 103 | advance-open | 1.33/26.42/8734.83 | 9 | 5212 | 47.60 | 0.783 | 37073.0 | 9529 | 49213 | 6.47 | 6081 | 5.0/3.6/14.2/15419.2/0.7/0.0/0.0 | 16 / 79 | 2 | 1618 |

</details>

**Totals.** Same units as #3162, including archived #3038 reference. Gross includes harvest before disposal. Local lots exclude export. Ready counts domestic output available for consumption. Retail margin uses #3162 cash accounting. Rehires count subsequent hires of a worker after day two, including a separate count with the same employer.

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | closed | 8.83/488.25/5475.25 | 0 | 5206 | 7.92 | 0.692 | 254294.1 | 60521 | 350257 | 6.22 | 83385 | 1037.3/64.0/217.7/54110.6/17.9/0.0/0.0 |
| assigned | spot | 8.83/495.58/6193.92 | 1 | 4901 | 7.46 | 0.697 | 255088.2 | 62102 | 349660 | 6.24 | 83085 | 1077.2/94.2/241.9/53268.4/20.0/0.0/0.0 |
| assigned | spot-open | 8.83/324.50/5328.25 | 0 | 4673 | 7.11 | 0.714 | 255525.6 | 62758 | 349386 | 6.26 | 82994 | 1115.5/160.6/236.8/54045.5/27.6/0.0/0.0 |
| assigned | advance | 8.83/474.50/6645.83 | 0 | 4687 | 7.13 | 0.685 | 254775.7 | 62331 | 349860 | 6.22 | 82590 | 1143.8/215.5/243.8/54964.1/21.6/0.0/0.0 |
| assigned | advance-open | 8.83/425.25/5745.17 | 1 | 5003 | 7.61 | 0.703 | 253740.9 | 60576 | 350303 | 6.23 | 83124 | 1067.8/133.2/228.2/52162.7/20.2/0.0/0.0 |
| free | closed | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| free | spot | 2.08/194.08/82877.83 | 106 | 37500 | 57.08 | 0.786 | 218421.1 | 55680 | 296038 | 6.54 | 28136 | 41.9/41.7/86.4/93605.9/11.8/0.0/0.0 |
| free | spot-open | 2.08/158.75/58684.92 | 65 | 28972 | 44.10 | 0.735 | 225609.4 | 55783 | 295204 | 6.52 | 39772 | 26.2/91.2/77.4/84720.7/3.5/0.0/0.0 |
| free | advance | 2.42/152.25/76088.92 | 82 | 36322 | 55.28 | 0.752 | 221028.5 | 56367 | 295320 | 6.50 | 31416 | 32.2/74.8/91.7/83301.6/7.9/0.0/0.0 |
| free | advance-open | 2.08/214.58/56499.08 | 59 | 30435 | 46.32 | 0.753 | 225083.9 | 55605 | 294919 | 6.54 | 39520 | 30.8/51.3/86.7/82202.0/8.8/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

| Layout | Arm | Export lots / coins | Sellers | Hires / done / after day 2 | Rehires after day 2 / same shop | Paid h total / after day 2 | Last pay day | Payroll | Retail margin | Raw lots lost | Local ready | Shelf sales |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | closed | 0 / 0 | 0 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 40375 | 23443 | 207380.1 | 39281 |
| assigned | spot | 190 / 1076 | 58 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 40577 | 23810 | 207060.2 | 39407 |
| assigned | spot-open | 759 / 3581 | 149 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 42368 | 23727 | 206529.6 | 39707 |
| assigned | advance | 79 / 337 | 42 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 39069 | 23780 | 207031.7 | 38521 |
| assigned | advance-open | 274 / 1222 | 95 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 40242 | 23142 | 206866.9 | 38698 |
| free | closed | 0 / 0 | 0 | 5 / 4 / 5 | 1 / 1 | 3.786 / 3.786 | 10 | 26 | 9644 | 26234 | 170383.6 | 5904 |
| free | spot | 6 / 36 | 6 | 10 / 7 / 10 | 3 / 3 | 6.835 / 6.835 | 169 | 44 | 9764 | 26000 | 166407.1 | 6092 |
| free | spot-open | 312 / 1643 | 115 | 2 / 2 / 2 | 1 / 1 | 1.668 / 1.668 | 3 | 12 | 11896 | 25756 | 173471.4 | 7289 |
| free | advance | 10 / 50 | 8 | 10 / 6 / 10 | 3 / 3 | 5.918 / 5.918 | 25 | 38 | 9403 | 26316 | 168376.5 | 5964 |
| free | advance-open | 88 / 420 | 48 | 7 / 6 / 7 | 2 / 2 | 5.786 / 5.786 | 12 | 38 | 9691 | 25692 | 173523.9 | 5978 |

**Distribution.** Hold the first arm's net food buyers fixed within each contrast. Their purchases in portions exceeded twice their local raw lots sold. Severe means 365 hours in a year. Lost ≥365 means an increase of that size. No annual passes in any arm.

| Layout | Contrast | Δ hunger h | Better / worse | Severe in / out | Lost ≥365 h | Worst loss h | Passes lost / gained | Prior net buyers | Buyer hunger h before / after |
|---|---|---|---|---|---|---|---|---|---|
| assigned | closed → spot | +718.67 | 90 / 84 | 1 / 0 | 0 | 102/20 (+182.83) | 0 / 0 | 55 | 1563.42 / 1998.75 |
| assigned | closed → spot-open | -147.00 | 92 / 83 | 0 / 0 | 0 | 41/24 (+134.50) | 0 / 0 | 55 | 1563.42 / 1276.92 |
| assigned | closed → advance | +1170.58 | 79 / 93 | 0 / 0 | 0 | 41/27 (+196.92) | 0 / 0 | 55 | 1563.42 / 1933.75 |
| assigned | closed → advance-open | +269.92 | 75 / 96 | 1 / 0 | 0 | 102/20 (+131.25) | 0 / 0 | 55 | 1563.42 / 1693.50 |
| assigned | spot → spot-open | -865.67 | 96 / 81 | 0 / 1 | 0 | 41/23 (+168.50) | 0 / 0 | 53 | 1847.50 / 1095.00 |
| assigned | spot → advance | +451.92 | 83 / 92 | 0 / 1 | 0 | 103/27 (+206.00) | 0 / 0 | 53 | 1847.50 / 1754.92 |
| assigned | spot → advance-open | -448.75 | 81 / 96 | 0 / 0 | 0 | 73/24 (+120.17) | 0 / 0 | 53 | 1847.50 / 1608.75 |
| assigned | spot-open → advance-open | +416.92 | 68 / 110 | 1 / 0 | 0 | 101/21 (+169.83) | 0 / 0 | 54 | 1411.42 / 1834.00 |
| assigned | advance → advance-open | -900.67 | 86 / 87 | 1 / 0 | 0 | 73/20 (+127.75) | 0 / 0 | 52 | 1904.50 / 1656.67 |
| free | closed → spot | +16378.58 | 36 / 114 | 31 / 6 | 11 | 41/25 (+523.92) | 0 / 0 | 50 | 20694.83 / 24554.83 |
| free | closed → spot-open | -7814.33 | 108 / 72 | 13 / 29 | 4 | 41/26 (+484.92) | 0 / 0 | 50 | 20694.83 / 18200.25 |
| free | closed → advance | +9589.67 | 75 / 105 | 20 / 19 | 7 | 101/10 (+907.08) | 0 / 0 | 50 | 20694.83 / 23970.58 |
| free | closed → advance-open | -10000.17 | 116 / 64 | 5 / 27 | 3 | 73/19 (+403.92) | 0 / 0 | 50 | 20694.83 / 19026.42 |
| free | spot → spot-open | -24192.92 | 137 / 43 | 11 / 52 | 3 | 102/4 (+437.50) | 0 / 0 | 48 | 24366.50 / 16267.08 |
| free | spot → advance | -6788.92 | 113 / 67 | 9 / 33 | 1 | 101/10 (+781.33) | 0 / 0 | 48 | 24366.50 / 21444.00 |
| free | spot → advance-open | -26378.75 | 150 / 30 | 5 / 52 | 1 | 101/27 (+440.83) | 0 / 0 | 48 | 24366.50 / 17772.75 |
| free | spot-open → advance-open | -2185.83 | 73 / 106 | 22 / 28 | 5 | 101/27 (+906.83) | 0 / 0 | 47 | 17771.25 / 17546.08 |
| free | advance → advance-open | -19589.83 | 130 / 50 | 11 / 34 | 0 | 101/11 (+248.83) | 0 / 0 | 47 | 21123.92 / 17598.67 |

**Where the orders went.** Locked and released are cumulative flows. The same coins can be reused after a failed order. Extra hours count work above the usual one-lot limit. Paid orders in that subset measure conversion of the commitment, without identifying which physical lot was sold.

| Layout | Advance policy | Accepted | Expired | Cancelled | Paid | Locked / released coins | Extra hours | Paid after extra work / coins |
|---|---|---|---|---|---|---|---|---|
| assigned | reserve | 1240 | 1114 | 47 | 79 | 5591 / 5254 | 276 | 15 / 66 |
| assigned | open | 1238 | 801 | 163 | 274 | 5582 / 4360 | 0 | 0 / 0 |
| free | reserve | 657 | 617 | 30 | 10 | 3228 / 3178 | 165 | 8 / 41 |
| free | open | 790 | 526 | 176 | 88 | 3855 / 3435 | 0 | 0 / 0 |

In free 1 the advance rule raised harvest from 324 to 325 lots by day seven, with 1,200 additional hungry seconds already visible. The mechanism can unlock work. Yet 129 of the 165 free extra hours ended in expired orders and 28 more in cancellations. Even valuing a field hour at just one coin leaves 41 − 165 = −124 coins on those commitments, and 66 − 276 = −210 assigned. This sensitivity excludes any local reuse. It is not a debit in the ledger. Only assigned spot-open brought all six purses below the next six-coin first bid. The scarcity of paid orders elsewhere cannot be explained by exhausted funds. Advance picks recipients before seeing the next day's stock and forfeits unfilled slots. Dropping the floor let spot buyers collect the last lot 307 times in free, out of 312 sales.

## Current v5

**Assigned adopts spot-open.** On day seven in seed 1 four pickups paid 18 coins and three fewer lots spoiled. In six years combined the 149 sellers received 3,581 coins from exports including 610 repeat sales, 1,258 coins after day 180. Their local sales receipts fell from 515,976 to 512,818, leaving only 423 additional coins in combined receipts. Their poverty days fell from 2,880 to 2,408. Net buyers saved 286.50 hunger hours. Village hunger fell 147 hours, poverty fell 533 days and no severe case appeared. The tradeoffs include more spoilage, Gini up 0.022, another 78.2 hours of critical sleep need and 96.6 of social need. Track these costs alongside food access. At 41/24 local receipts fell from 2,898 to 2,305, exports earned 17 and household food received fell from 314 to 184. This resident lost 134.5 hunger hours. No new private field hiring followed. Treat the gain as modest and specific to the development worlds.

**Free retains closed.** Advance-open saved 10,000.17 hours and helped 116 people. Even non-exporter 102/23 gained 549.67 hours with local receipts rising from 1,265 to 2,779. However 1/18, 73/19 and 101/27 lost at least 365 additional hours each. Shopkeeper 73/19 worked 641 more hours, lost 227 margin and had no quote on all 2,863 urgent menus. Spot-open crossed the same loss limit at 1/18, 41/26, 102/4 and 102/29. Both reserve arms increased aggregate hunger. The worst loss across all trials was free advance 101/10 (+907.08 hours). This resident exported nothing, sent 415 portions home versus 32 and cooked 85 times versus 144. Check who can draw on shared stores before increasing outside volume. Finite pickups benefit some producers but do not support permanent payroll. For #3164 separate recurring service from field contracts. Compare any future shipping cost in #2964 with this pickup baseline. Leave independent worlds to #3131.

**Default replay.** All twelve v5 seed directories matched the selected arms byte for byte. Explicit current and inherited experimental reproduced both layouts at seed 101. Forced closed replayed v4 there and the legacy export command matched its archived 14-day smoke run.

## Renewable evening service (#3164)

**Before the run.** At `eb92e937ca3ee09cf3278811b318aee6b8aa9013` v5 paid no assigned field hires after day two and only four completed free orders all year. Use the real recurring vacancy at civic shop 6. Compare the existing appointment with one-shift and seven-shift offers to residents 29 and 28, at the same hours, rate, public budget and tasks. Free has no civic shop and must replay unchanged. Do not invent field demand. Use the six development worlds per layout under strict Teacher at 7/30/365 days.

**Prediction.** The [retail turnover study](society-employment.md#what-to-test-from-the-literature) motivates measuring lost service before attributing value to retention. Here there is no recruiting fee. Weekly commitments should reduce interruptions, stabilize income and improve staffed hours versus daily re-hiring. If a replacement is readily available, longer terms may just redistribute earnings or tie up treasury funds. Require reconciled time, goods, cash, wages and deterministic replay. Prefer the better voluntary rule for access and funding if it improves hunger or poverty over v5 without materially worse service, higher severe counts, any additional 365 hunger hours per person or comparable harm to other needs. Track both applicants and the owner separately from aggregate results. Leave independent worlds to #3131.

**Accounting recheck.** The first implementation (`882137afc953a3b29f17ad11a55d187158dbdcdf`) withheld payroll from the same balance used to trigger district replenishment. That could tax households just for moving funds into a weekly reserve. Keep the reserve unavailable for spending but include it when comparing public assets with the opening treasury. Expect no change to daily contracts at midnight settlement and possible changes to weekly results. Repeat the matched runs and compare before choosing a rule.

**Design.** Use the village command above with no overrides for v5, then `--profile experimental --counter daily` and `--profile experimental --counter weekly` in fresh directories. The two voluntary arms give both eligible citizens the same evening routine boundaries. Only the appointed clerk travels to the square, the other entry points home. V5 has only resident 29 on this timetable and a fixed appointment. Treat the comparison between voluntary arms as the estimate of term length. Comparisons with v5 also change eligibility, timetable and fractional settlement. Free has no post. No artificial sales or additional openings are assumed.

**Offer.** At 08:00 the city offers 18:00–22:00 at six coins per hour for one or seven evenings, capped at the remaining trial days. Resident 29 is approached first initially. At expiry the city prefers the previous clerk after at least two hours of service, approaches the alternate first after a shorter shift and skips a no-show for one round. The city declines an unavailable shop or unaffordable term. The worker declines if out of personal food with less than a meal in accessible cash, or if a remembered local raw lot bid exceeds six. Absence, another job, active task, shop ownership or shift duties preclude appointment. Private jobs whose eight-hour window intersects a signed shift are blocked. Existing terms can end early after absence, lost availability or shop closure. No separate illness model is assumed. The alternate can start the next evening. There is no instant substitute within a shift.

**Ledger.** `counter_sign` and `counter_replace` in `society-jobs.csv` record scheduled seconds and maximum pay moved out of spendable funds. `counter_decline` records a skipped candidate. `counter_cancel` releases future pay. At 22:00 each `counter_due` consumes 24 reserved coins, paying attendance and returning the rest. Travel, sleep, other activities and absence earn nothing. For each clerk round cumulative seconds up to the next ten-minute coin and pay only the difference, including on exit. This advances less than a coin per worker, with no reset on replacement. Historical relay rounds down. The treasury column includes the restricted balance. Shop 6 keeps its own receipts and the city pays the wage. Shop margin below excludes that subsidy.

**Attendance hypothesis.** In the first comparison weekly covered 2,031.88 hours versus 1,801.34 daily and 2,408.97 appointed. Weekly had 905 no-shows in 2,037 appointments. The calendar changes where the routine goes, but a signed commitment has no weight in the Teacher's next menu. After the accounting recheck, give the funded counter routine priority only within the shift, with enough time left to arrive, no ongoing chosen activity and no critical non-work need. Compare each term to its previous rule. Expect more staffed time and fewer cancellations. If absences persist, check actual menu availability and prior activities. Reject a rollout that buys attendance by shifting severe hunger or comparable harm to other needs. Track public spending and displaced earnings.

**Work accounting hypothesis.** Signed priority at `fd140fbde0c090877c52887e8540a3229d668c55` reduced weekly hunger by 803.50 hours against v5 but critical work need rose by 1,557.8 hours. The counter uses an idle standing state even while actually serving. Test credit for verified service at settlement, using the existing two-hour work fill of the village field and yard. No extra pay, production or credit for travel or missed hours. Expect less unmet work and fewer competing tasks. If hunger or severe counts rise, examine who lost access and reject unsafe defaults. Keep the existing sampled work-state metric separate from exact attended counter hours for comparison with historical runs.

**Intermediate checks.** All rows use six assigned villages. The replenishment fix at `e912d8c36ba6f14b0734ee8932cdeec65659c1ac` left daily seed files unchanged and changed weekly. Scheduling alone left many signed shifts empty. Only the next two rows give the accepted shift priority over discretionary activities. The final experiment below also credits service toward the work need at 22:00.

| Treatment | Term | Service h | Missed shifts | Wage | Hunger h | Severe | Poor days |
|---|---|---|---|---|---|---|---|
| Calendar only, before replenishment fix | Weekly | 2031.88 | 905 | 12196 | 6186.33 | 0 | 4551 |
| Calendar only, corrected | Daily | 1801.34 | 958 | 10815 | 6494.42 | 1 | 4593 |
| Calendar only, corrected | Weekly | 1924.85 | 910 | 11555 | 6821.75 | 0 | 5557 |
| Priority only, corrected | Daily | 6874.30 | 83 | 41253 | 4860.08 | 0 | 3939 |
| Priority only, corrected | Weekly | 6898.23 | 89 | 41395 | 4524.75 | 0 | 4247 |

**Reading the comparison.** `current` in the tables is v5. The two contract arms use `2960957a59588821b5f06c6ac2efd19bfb10532f`. A decline includes unavailability and a skipped renewal after absence. A replacement is a change of contract holder. Worker changes count actual switches between attended shifts. Repeat signs after day two require at least one previous agreement with the same person. Missed shifts have zero credited seconds. Anything under four hours is partial, including time lost to normal travel. Idle hours cover all unstaffed time inside the 2,190 four-hour windows. Private field jobs are reported separately.

For each clerk, report the mean and population standard deviation of weekly counter pay over 52 complete weeks, averaged across worlds. Zero weeks and days on which pay alone covers one or two meals at the configured base price are counts summed over worlds. This measures purchasing power, not actual access. Total receipts include local and external sales and private wages. Critical needs can overlap. Gross, local lots, severe hunger and prior net buyer definitions follow #3163.

<details>
<summary>Annual development worlds and critical hours at days 7, 30 and 365</summary>

| World | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) | Export lots / coins | Jobs done | Retail margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned 1 | current | 0.75/14.92/564.92 | 0 | 503 | 4.59 | 0.699 | 43020.4 | 10466 | 57988 | 6.36 | 14759 | 224.8/12.7/28.8/8148.9/5.7/0.0/0.0 | 128 / 596 | 2 | 9174 |
| assigned 1 | daily | 1.08/13.17/401.00 | 0 | 511 | 4.67 | 0.661 | 43905.5 | 11609 | 57872 | 6.39 | 15128 | 227.9/7.0/29.7/7626.9/2.7/0.0/0.0 | 130 / 598 | 2 | 9660 |
| assigned 1 | weekly | 0.75/17.58/348.17 | 0 | 568 | 5.19 | 0.664 | 44174.0 | 11753 | 57794 | 6.36 | 14963 | 236.9/5.2/26.3/7114.6/2.8/0.0/0.0 | 130 / 596 | 2 | 9733 |
| assigned 41 | current | 0.33/117.33/1672.50 | 0 | 1293 | 11.81 | 0.764 | 41992.4 | 10439 | 58256 | 6.18 | 12800 | 175.8/0.7/24.8/11222.8/4.4/0.0/0.0 | 122 / 598 | 2 | 5927 |
| assigned 41 | daily | 0.75/29.58/965.25 | 0 | 1031 | 9.42 | 0.709 | 42668.3 | 11128 | 58171 | 6.28 | 13594 | 198.5/5.4/30.8/9498.6/8.9/0.0/0.0 | 127 / 597 | 2 | 7372 |
| assigned 41 | weekly | 0.75/29.58/1016.08 | 0 | 997 | 9.11 | 0.708 | 42455.8 | 11035 | 58164 | 6.26 | 13598 | 194.0/6.8/27.0/9809.9/6.7/0.0/0.0 | 130 / 599 | 2 | 7360 |
| assigned 73 | current | 1.08/110.08/1244.00 | 0 | 1037 | 9.47 | 0.746 | 41915.0 | 9784 | 58285 | 6.17 | 12981 | 237.0/0.7/26.4/7587.1/6.8/0.0/0.0 | 125 / 596 | 2 | 6721 |
| assigned 73 | daily | 0.17/85.58/951.33 | 0 | 834 | 7.62 | 0.720 | 42603.8 | 10750 | 58199 | 6.30 | 13403 | 219.1/1.2/27.9/6895.4/3.2/0.0/0.0 | 128 / 596 | 2 | 8852 |
| assigned 73 | weekly | 0.58/34.33/733.50 | 0 | 1046 | 9.55 | 0.722 | 42339.5 | 10418 | 58249 | 6.23 | 13611 | 204.6/2.4/25.0/6710.4/3.8/0.0/0.0 | 123 / 600 | 2 | 7990 |
| assigned 101 | current | 2.58/35.92/907.50 | 0 | 861 | 7.86 | 0.707 | 43760.7 | 11114 | 58794 | 6.16 | 14074 | 160.9/2.2/49.8/8891.0/2.2/0.0/0.0 | 126 / 596 | 2 | 6147 |
| assigned 101 | daily | 1.17/25.42/1155.25 | 0 | 625 | 5.71 | 0.686 | 44082.8 | 11472 | 58836 | 6.18 | 14468 | 175.7/3.0/64.0/8941.8/8.3/0.0/0.0 | 126 / 597 | 2 | 7449 |
| assigned 101 | weekly | 1.17/29.25/938.67 | 0 | 621 | 5.67 | 0.686 | 44005.9 | 11032 | 58753 | 6.16 | 14652 | 173.4/4.8/54.9/8006.8/5.2/0.0/0.0 | 129 / 599 | 2 | 6859 |
| assigned 102 | current | 1.08/25.50/654.92 | 0 | 428 | 3.91 | 0.690 | 42282.8 | 10046 | 57982 | 6.41 | 13816 | 147.0/140.8/34.3/10164.8/2.5/0.0/0.0 | 129 / 598 | 2 | 8092 |
| assigned 102 | daily | 0.00/22.33/562.92 | 0 | 327 | 2.99 | 0.653 | 42282.0 | 10464 | 57955 | 6.49 | 14698 | 141.2/117.4/37.9/9410.1/1.9/0.0/0.0 | 128 / 598 | 2 | 9938 |
| assigned 102 | weekly | 0.00/25.42/672.92 | 0 | 440 | 4.02 | 0.655 | 42881.0 | 10995 | 57968 | 6.45 | 14313 | 154.7/53.2/43.2/8559.0/3.4/0.0/0.0 | 128 / 598 | 2 | 9263 |
| assigned 103 | current | 3.00/20.75/284.42 | 0 | 551 | 5.03 | 0.680 | 42554.3 | 10909 | 58080 | 6.23 | 14564 | 169.9/3.5/72.7/8030.8/6.1/0.0/0.0 | 129 / 597 | 3 | 6307 |
| assigned 103 | daily | 0.42/30.75/331.33 | 0 | 491 | 4.48 | 0.662 | 42158.7 | 10487 | 58217 | 6.20 | 14285 | 171.2/3.8/71.6/8025.4/8.3/0.0/0.0 | 127 / 596 | 3 | 5699 |
| assigned 103 | weekly | 0.58/50.42/581.75 | 0 | 619 | 5.65 | 0.670 | 42558.5 | 11103 | 58300 | 6.22 | 14088 | 175.9/4.7/82.4/9012.9/4.8/0.0/0.0 | 130 / 598 | 3 | 5352 |
| free 1 | current | 0.17/3.42/11987.17 | 14 | 5911 | 53.98 | 0.789 | 37452.4 | 9751 | 49020 | 6.36 | 5503 | 7.1/4.2/17.3/11413.1/1.2/0.0/0.0 | 0 / 0 | 0 | 1487 |
| free 1 | daily | 0.17/3.42/11987.17 | 14 | 5911 | 53.98 | 0.789 | 37452.4 | 9751 | 49020 | 6.36 | 5503 | 7.1/4.2/17.3/11413.1/1.2/0.0/0.0 | 0 / 0 | 0 | 1487 |
| free 1 | weekly | 0.17/3.42/11987.17 | 14 | 5911 | 53.98 | 0.789 | 37452.4 | 9751 | 49020 | 6.36 | 5503 | 7.1/4.2/17.3/11413.1/1.2/0.0/0.0 | 0 / 0 | 0 | 1487 |
| free 41 | current | 0.08/103.42/5595.42 | 5 | 4831 | 44.12 | 0.751 | 37889.4 | 9434 | 49007 | 6.58 | 7278 | 1.9/0.2/12.2/13199.2/1.8/0.0/0.0 | 0 / 0 | 0 | 1525 |
| free 41 | daily | 0.08/103.42/5595.42 | 5 | 4831 | 44.12 | 0.751 | 37889.4 | 9434 | 49007 | 6.58 | 7278 | 1.9/0.2/12.2/13199.2/1.8/0.0/0.0 | 0 / 0 | 0 | 1525 |
| free 41 | weekly | 0.08/103.42/5595.42 | 5 | 4831 | 44.12 | 0.751 | 37889.4 | 9434 | 49007 | 6.58 | 7278 | 1.9/0.2/12.2/13199.2/1.8/0.0/0.0 | 0 / 0 | 0 | 1525 |
| free 73 | current | 0.33/48.17/8763.00 | 10 | 5274 | 48.16 | 0.780 | 37139.4 | 8884 | 49312 | 6.82 | 6823 | 5.7/2.8/10.8/13239.3/1.1/0.0/0.0 | 0 / 0 | 0 | 1861 |
| free 73 | daily | 0.33/48.17/8763.00 | 10 | 5274 | 48.16 | 0.780 | 37139.4 | 8884 | 49312 | 6.82 | 6823 | 5.7/2.8/10.8/13239.3/1.1/0.0/0.0 | 0 / 0 | 0 | 1861 |
| free 73 | weekly | 0.33/48.17/8763.00 | 10 | 5274 | 48.16 | 0.780 | 37139.4 | 8884 | 49312 | 6.82 | 6823 | 5.7/2.8/10.8/13239.3/1.1/0.0/0.0 | 0 / 0 | 0 | 1861 |
| free 101 | current | 0.08/5.25/18732.58 | 24 | 6666 | 60.88 | 0.788 | 36026.6 | 8861 | 49478 | 6.53 | 4367 | 3.9/27.1/19.0/16572.1/1.7/0.0/0.0 | 0 / 0 | 0 | 1681 |
| free 101 | daily | 0.08/5.25/18732.58 | 24 | 6666 | 60.88 | 0.788 | 36026.6 | 8861 | 49478 | 6.53 | 4367 | 3.9/27.1/19.0/16572.1/1.7/0.0/0.0 | 0 / 0 | 0 | 1681 |
| free 101 | weekly | 0.08/5.25/18732.58 | 24 | 6666 | 60.88 | 0.788 | 36026.6 | 8861 | 49478 | 6.53 | 4367 | 3.9/27.1/19.0/16572.1/1.7/0.0/0.0 | 0 / 0 | 0 | 1681 |
| free 102 | current | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 102 | daily | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 102 | weekly | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 103 | current | 1.33/24.17/9909.33 | 13 | 5717 | 52.21 | 0.775 | 37000.4 | 9810 | 49228 | 6.49 | 5309 | 5.2/5.4/12.7/15710.8/0.3/0.0/0.0 | 0 / 0 | 2 | 1524 |
| free 103 | daily | 1.33/24.17/9909.33 | 13 | 5717 | 52.21 | 0.775 | 37000.4 | 9810 | 49228 | 6.49 | 5309 | 5.2/5.4/12.7/15710.8/0.3/0.0/0.0 | 0 / 0 | 2 | 1524 |
| free 103 | weekly | 1.33/24.17/9909.33 | 13 | 5717 | 52.21 | 0.775 | 37000.4 | 9810 | 49228 | 6.49 | 5309 | 5.2/5.4/12.7/15710.8/0.3/0.0/0.0 | 0 / 0 | 2 | 1524 |

</details>

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 8.83/324.50/5328.25 | 0 | 4673 | 7.11 | 0.714 | 255525.6 | 62758 | 349386 | 6.26 | 82994 | 1115.5/160.6/236.8/54045.5/27.6/0.0/0.0 |
| assigned | daily | 3.58/206.83/4367.08 | 0 | 3819 | 5.81 | 0.682 | 257701.1 | 65910 | 349250 | 6.31 | 85576 | 1133.7/137.7/261.9/50398.2/33.5/0.0/0.0 |
| assigned | weekly | 3.83/186.58/4291.08 | 0 | 4291 | 6.53 | 0.684 | 258414.7 | 66336 | 349229 | 6.29 | 85225 | 1139.6/77.0/258.8/49213.7/26.8/0.0/0.0 |
| free | current | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| free | daily | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| free | weekly | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

| Layout | Arm | Export lots / coins | Sellers | Hires / done / after day 2 | Rehires after day 2 / same shop | Paid h total / after day 2 | Last pay day | Payroll | Retail margin | Raw lots lost | Local ready | Shelf sales |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 759 / 3581 | 149 | 14 / 13 / 0 | 0 / 0 | 13.507 / 0.000 | 1 | 94 | 42368 | 23727 | 206529.6 | 39707 |
| assigned | daily | 766 / 3582 | 142 | 13 / 13 / 0 | 0 / 0 | 13.000 / 0.000 | 1 | 91 | 48970 | 24431 | 207275.1 | 43525 |
| assigned | weekly | 770 / 3590 | 142 | 13 / 13 / 0 | 0 / 0 | 13.000 / 0.000 | 1 | 91 | 46557 | 24589 | 207672.7 | 42699 |
| free | current | 0 / 0 | 0 | 5 / 4 / 5 | 1 / 1 | 3.786 / 3.786 | 10 | 26 | 9644 | 26234 | 170383.6 | 5904 |
| free | daily | 0 / 0 | 0 | 5 / 4 / 5 | 1 / 1 | 3.786 / 3.786 | 10 | 26 | 9644 | 26234 | 170383.6 | 5904 |
| free | weekly | 0 / 0 | 0 | 5 / 4 / 5 | 1 / 1 | 3.786 / 3.786 | 10 | 26 | 9644 | 26234 | 170383.6 | 5904 |

| Layout | Contrast | Δ hunger h | Better / worse | Severe in / out | Lost ≥365 h | Worst loss h | Passes lost / gained | Prior net buyers | Buyer hunger h before / after |
|---|---|---|---|---|---|---|---|---|---|
| assigned | current → daily | -961.17 | 99 / 78 | 0 / 0 | 0 | 101/29 (+145.17) | 0 / 1 | 54 | 1411.42 / 1335.75 |
| assigned | current → weekly | -1037.17 | 97 / 78 | 0 / 0 | 0 | 41/27 (+98.08) | 0 / 0 | 54 | 1411.42 / 1809.67 |
| assigned | daily → weekly | -76.00 | 84 / 88 | 0 / 0 | 0 | 101/21 (+121.50) | 1 / 0 | 55 | 1192.08 / 1574.83 |
| free | current → daily | +0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 0 / 0 | 50 | 20694.83 / 20694.83 |
| free | current → weekly | +0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 0 / 0 | 50 | 20694.83 / 20694.83 |
| free | daily → weekly | +0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 0 / 0 | 50 | 20694.83 / 20694.83 |

| Arm | Signed | Repeat signs after day 2 | Declines | Cancels | Replacements | Full / partial / absent / unassigned | Worker changes | Repeat service after day 2 | Staffed / idle h | Treasury pay | Shop 6 sales | Shop 6 margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| current | 0 | 0 | 0 | 0 | 0 | 0 / 1272 / 918 / 0 | 0 | 1263 | 2408.97 / 6351.03 | 14450 | 21443 | 6130 |
| daily | 2185 | 2168 | 21 | 0 | 268 | 0 / 2111 / 74 / 5 | 260 | 2096 | 6868.99 / 1891.01 | 41218 | 37384 | 9690 |
| weekly | 350 | 338 | 28 | 71 | 89 | 0 / 2099 / 79 / 12 | 91 | 2084 | 6813.85 / 1946.15 | 40890 | 36018 | 9428 |

| Arm | Worker | Counter h | Pay | Paid days | Mean / SD per week | Zero weeks | Days covering one / two meals | Goods and peer receipts plus private and counter pay | Poor days | Hunger h | Gross |
|---|---|---|---|---|---|---|---|---|---|---|---|
| current | 28 | 0.00 | 0 | 0 | 0.00 / 0.00 | 312 | 0 / 0 | 14738 | 315 | 398.00 | 8949.7 |
| current | 29 | 2408.97 | 14450 | 1254 | 46.21 / 23.04 | 17 | 1019 / 592 | 29683 | 94 | 237.42 | 8339.0 |
| daily | 28 | 3904.89 | 23432 | 1188 | 74.87 / 51.27 | 60 | 1168 / 1100 | 32600 | 52 | 60.67 | 5383.8 |
| daily | 29 | 2964.10 | 17786 | 921 | 56.89 / 50.31 | 87 | 896 / 835 | 30024 | 56 | 222.67 | 6904.2 |
| weekly | 28 | 3826.98 | 22965 | 1171 | 73.41 / 56.41 | 108 | 1142 / 1081 | 32179 | 82 | 115.83 | 5695.2 |
| weekly | 29 | 2986.87 | 17925 | 926 | 57.24 / 54.81 | 142 | 907 / 841 | 30570 | 110 | 269.08 | 7202.6 |

**Time and money.** Reconciled daily wallets, goods, public funds, private shifts, exports and every contract in the 36 years. No overlapping private field labor for the two candidates, missed pay or outstanding commitments. Of 52,440 coins committed over daily terms, 41,218 went to workers and 11,222 were released. Weekly committed 58,224, paid 40,890, returned 5,952 on cancellation of 248 future shifts and released 11,382 for unattended time. Neither spent the full signed maximum. The contract test separately exercised insufficient funds, a repeated partial attendance callback, absence and replacement with prior earnings preserved.

**First divergence.** In assigned 1 the new timetable and policy already changed day-one cargo sales from 11 to 13 versus v5. Daily and weekly paid the same 14 and 10 coins for 8,391 and 5,485 seconds on the first two evenings. Below two hours on evening two, daily offered the next shift to 28. Weekly kept 29. Evening three yielded 14,075 versus 13,019 staffed seconds. A signature is not attendance. All three groups lost some time even on attended evenings.

**Who benefits.** Evening receipts at shop 6 rose from 7,859 coins for 1,310 portions to 21,861 for 3,712 daily and 21,050 for 3,559 weekly. Annual shop margin rose by 3,560 daily, but public pay rose by 26,768. Charging the full wage to the owner would leave a loss of 31,528. This is a public service and cannot establish the profitability of an equivalent private contract. No assigned field hire after day two emerged.

**Who loses.** Under daily offers 73/28 earned 2,279 in new clerk pay. Their local sales receipts fell from 2,350 to 2,102, but bulk purchases rose from 580 to 900 portions and hunger fell by 189.17 hours. The worst loss was the original clerk 101/29 (+145.17 hours). Their pay fell from 2,961 to 2,419, meal purchases from 216 to 169 and local receipts from 2,054 to 1,710. Of 260 urgent menus without rations, 236 lacked a quote. Even across all six worlds the original clerk now has 87 weeks without counter pay versus 17 under the fixed appointment.

## Current v6

**Adopt daily renewal in assigned.** The daily rule reduced hunger by 961.17 hours, reduced poverty by 854 person-days, and brought 99 individual gains, 78 losses and three ties. No severe case appeared. Critical sleep and water rose 18.2 and 25.1 hours. Work need fell 3,647.25 hours. Free has no eligible vacancy and all its seed files matched v5.

Weekly saved another 76 hunger hours over daily and reduced actual clerk switches from 260 to 91. It also left the two candidates with 250 unpaid weeks combined versus 147 daily, larger within-worker weekly pay deviations, 472 more poverty days across the village cohort and 55.14 fewer staffed hours. The net buyers identified under v5 got worse under weekly. Predictable tenure for one worker can lock the other out. Keep weekly as a comparison. The main improvement came from honoring accepted work, not the length of the promise.

Assigned 103 passed all annual gates under daily. V5 missed the 5% poverty ceiling at 5.03%. Daily reached 4.48% with 22.83 closing versus 30.75 opening hunger hours, despite more annual hunger than v5. Weekly lost this pass at 5.65% poverty and 72.08 versus 50.42 hours. Eleven selected worlds still fail. No independent transfer claim follows. Before extending the arrangement to private firms under #2645, test whether actual revenue and avoided replacement costs cover the full wage. For #3131 check service funding and non-clerk food access on unseen worlds.

**Replay.** All twelve v6 years matched the selected seed outputs byte for byte. Seed 101 reproduced default, explicit current, inherited experimental, forced v5 and both contract trials. Historical delivery completed a 14-day smoke run, and the legacy export trial with relay reproduced the previous 14 days.

## Field mentoring (#3165)

**Before the run.** Relative to v6 expect few or no matches. A novice needs an
uninterrupted paid hour alongside a more skilled independent grower. Repeated
matches after day two would contradict the demand constraint. With identical
funded hours expect a faster second shift, positive returns only after enough
extra sales, no recovery for an owner losing the trainee immediately and no
double harvest by the mentor. Reject broken balances, divergent replays, new
severe hunger or individual losses of 365 hours. Accept small local losses only
with better overall access and an explanation of the cost. Compare both layouts
on the six established seeds. Keep controlled buyers outside the village runs.

**Revision before the second run.** The control recorded 13 paid hours, all
split across two visits. A single hour-long callback therefore rules out every
lesson. Keep practice and pay tied to a complete shift but allow the independent
grower to spend their current field visit on a final demonstration (at least
15 minutes within the last paid visit). Keep the flat fee. This admits
staggered half-hour activities. Expect few matches even now because the expert
must exceed the learner's level after ordinary practice and be at the same
field. Matches with sustained sales would challenge that prediction.

**Method.** At `9ecc7a97409015e3ddf868a42f52940ed67af9c4` run the default command
above and repeat with a fresh destination and `--profile experimental --mentoring`.
Use strict Teacher, 30 adults and the six seeds in both layouts. The second
command inherits v6, so free retains delivery. To isolate skilled shifts in
both layouts explicitly add `--field-shift --skilled-shift` to both experimental
arms. Such a free run would change two conditions relative to v6.

**Standing terms.** A cash shop offers a flat fee equal to the posted wage
from its free wallet at settlement. Wage escrow stays intact. A learner
accepts free instruction at nonnegative affinity. An independent expert
requires reciprocal nonnegative affinity and at least the base meal price.
Neither needs a friendship. Both must be active. Exclude merchants, duty
members, relief clerks, task holders and hired workers as tutors. The first
eligible resident in slot order must still be working at the same field.
The unsettled visit must begin within the final paid interval. Equal end
times depend on callback order. No one travels to arrange a lesson.

Credit ordinary work first. A full hour, including interrupted visits, can
earn one extra practice level only below five and only from a strictly
better grower. This affects future output. An unfinished shift earns normal
practice and proportional wages only. Match `mentored` and `mentor_paid`
by time and shop in the jobs file. They describe the same transfer. The
teacher's clock advances through the visit so the next state transition
cannot also harvest those seconds. See `mentorShift` and `creditShift` in
`social.cpp`, and `setState` in `sim.cpp`.

**Controlled orders, separate from the villages.** The social contract
compares a level-one worker on the same field for 60 and 45 minutes. Both
shops post two seven-coin shifts each. The level-four tutor spends the first
hour teaching or harvesting. The second shift stops early in both arms.
The buyer requests two or four meals at seven coins with one coin tax each.

| Per retained worker | Practice | With instruction |
|---|---:|---:|
| Practice level after hour one | 2 | 3 |
| Worker pay, coins | 7 + 5 | 7 + 5 |
| Tutor pay / personal lots | 0 / 2 | 7 / 0 |
| Delivered lots / portions | 1 / 2 | 2 / 4 |
| Net shop receipts after tax and wages, two requested | 0 | −7 |
| Net shop receipts after tax and wages, four requested | 0 | +5 |

The first lot takes 3,600 seconds either way. The next needs 3,150 versus
2,700 seconds. Retention saves 450 seconds (0.125 hours) for equal output.
The comparison pays for identical time, so do not add these savings to
sales. At seven coins per hour the fee equals one labor hour. The single
saving alone cannot repay it. Both paths eventually hit the same speed cap.
With sufficient demand the extra lot finishes at minute 105 and the second
extra portion sold recovers the fee (six coins per portion). With weak
demand two portions remain unsold and the owner never recovers the fee in
this trial. On departure after one hour the first shop keeps one lot in
both arms and loses seven coins relative to practice. Shop two pays five
coins either way and receives the extra lot with the trained hire. No
second sale is assumed. The learner earns no premium. The tutor exchanges
two potential private lots for seven certain coins. The owner's gain alone
cannot establish a social surplus.

The [training evidence](society-employment.md#what-to-test-from-the-literature)
motivates counting the instructor's alternative work. The study measured
managerial help in an agency. The duration, fee and skill increment here
are hypotheses about farming, without a measured learning curve.

**Village results.** The original full-block run and the revised rule each
reproduced v6 in all 120 per-world CSV reports. The 12 controls matched
archived v6. Seed 101 repeated exactly and seed 1 replayed after the CLI
validation change at `a28601be8aa16186f6ecff533de1459e15c609cd`.
Use the per-seed daily rows in [#3164](#renewable-evening-service-3164)
for both arms. Totals below use the same definitions and archived reference.
Loss includes spoilage. Other needs follow sleep/social/water/work/leisure/safety/faith.

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | v6 and mentoring | 3.58/206.83/4367.08 | 0 | 3819 | 5.81 | 0.682 | 257701.1 | 65910 | 349250 | 6.31 | 85576 | 1133.7/137.7/261.9/50398.2/33.5/0.0/0.0 |
| free | v6 and mentoring | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

**Why no lessons?** All 13 assigned shifts finished on day one. They used
46,800 worker seconds and paid 91 coins, with two repeat hires and only one
repeat at the same shop. No new credit, unpaid fees or stock transfers
occurred. Cash, stock and escrow checks passed. Both layouts closed with
zero outstanding order escrow. Assigned counter pay matched receipts at
41,218 coins. Free paid 26 coins for deliveries. All 360 residents tied
their own controls. Worst hunger change was zero. No new severe case or
lost pass occurred. Only assigned 103 passed.

Four shifts already reached level five. Comparing final paid intervals to
`own_field` visits without requiring the same site gives three timing matches.
Only one grower had a higher level. In assigned 1 at elapsed second 8,832,
worker 28 reached level two and grower 13 had level three. A diagnostic
replay at settlement showed field targets 5 and 9, neutral affinity both
ways and only three free coins at shop 7 against a fee of seven. Either
distance or liquidity alone would block instruction. Removing the affinity
test would not fix this case. No economic divergence followed.

**Decision.** Keep v6. The controlled gain depends on selling the extra
lot, while the tutor can forgo two. There is no demonstrated gain from
automatically spending a shop's cash on chance meetings. Keep the matched
trial reproducible. Next test arranging a meeting at hire against the same
orders with a funded second shift. If meetings rise without additional
sales, demand still limits recovery. Reserve independent worlds and transfer
for #3131.

## Retention and replacement (#3166)

**Before the run.** Expect offering the daily clerk shift to the substitute
first to spread earnings but raise turnover and reduce coverage relative
to v6. More coverage with less hunger would contradict that prediction.
Keep funding, eligibility, refusal and actual attendance pay fixed. Check
free for exact parity. Require replay, time, money, food and commitment
balances. Reject new severe hunger or a resident losing at least 365 hunger
hours. Accept smaller losses only for explained gains in overall access.
Separately expect no tenure premium against an immediately available equal
worker on identical orders. Test whether search, learning and short shifts
change the answer. Reject any return requiring unsold stock as revenue.

**Two comparisons.** The rolling [counter](#renewable-evening-service-3164)
has repeat work but no productivity bonus. The six assigned villages still
had only 13 private paid field hours, all on day one. Free used deliveries.
Use the counter to measure access and distribution. Use separate controlled
orders for skill, vacancy cost and premiums. Following the [retail turnover
study](society-employment.md#what-to-test-from-the-literature), isolate search
time. The village has neither a recruiting department nor measured search
fees. The synthetic vacancy length is a sensitivity assumption.

### Controlled field orders

Run `python3 scripts/society_retention.py` from `5bea1e3908de0022c1ab2688397c1069124ad597`.
Each column starts anew with 50 coins and four one-hour windows. Steady
requests two lots each time, slump one each time and recovery one, one, two,
two. A missed sale expires. Stock carries without spoilage and is worth zero
until sold. Allocate it first. Payment arrives at close. No work if stock
covers the order. The #3161 contract observed one novice lot or two expert
lots per hour, worth 12 coins each after tax under #3165 prices. Carry
fractional work and advance one level per completed hour. An optional
future lesson costs seven once, with the mentor's lost output outside the
owner ledger. No charge for prior training.

Each cell gives employer profit / idle minutes out of 240 / paid visits.
Idle includes both vacancies and unneeded hours. The last number also
counts visits paying enough for one six-coin meal after one coin of travel.
It measures purchasing power. Actual food access is measured below.

| Staffing | Steady | Slump | Recovery |
|---|---|---|---|
| Renew expert at 9 | 60 / 0 / 4 | 30 / 120 / 2 | 45 / 60 / 3 |
| Same, guarantee 7 for a half hour when one lot is missing | 60 / 0 / 4 | 20 / 120 / 4 | 40 / 60 / 4 |
| Immediate equal replacement at 7 | 68 / 0 / 4 | 34 / 120 / 2 | 51 / 60 / 3 |
| Immediate novice at 7 | 32 / 0 / 4 | 20 / 0 / 4 | 32 / 0 / 4 |
| Equal replacement after one window | 51 / 60 / 3 | 22 / 120 / 2 | 39 / 60 / 3 |
| Novice after one window | 15 / 60 / 3 | 15 / 60 / 3 | 15 / 60 / 3 |
| Same with future training | 8 / 60 / 3 | 8 / 60 / 3 | 8 / 60 / 3 |
| Pause two windows then search one for an expert | 17 / 180 / 1 | 5 / 180 / 1 | 17 / 180 / 1 |

A complete pause yields zero profit and no wages. Renewal keeps the same
worker. Each replacement changes the worker once. Retaining the expert
excludes the immediate novice from 28 coins of potential wages, or 21
after search. The trained novice produces more partial work but still only
three whole lots in three hours. In a slump the expert can serve all four
orders in two visits. Four shorter guarantees save the same time but cost
ten more coins and two more journeys. In recovery short renewal beats a
delayed equal replacement by one coin and adds one paid visit.

**Offer bounds.** With equal immediate supply the skill and attendance
match leaves zero for tenure. Against a one-window search the break-even
premiums per attended full shift are 4.25, 6 and 4 coins respectively.
For steady sales, missing the first shift reduces base profit to 51 and
the ceiling to zero. If the first absence has probability p and subsequent
attendance is certain, the ceiling is 17(1−p)/(4−p). At a premium of two
the owner gains only for p below 0.6. A wallet of eight cannot open a
nine-coin shift, blocking all four receipts from empty stock. The worker
accepts when wages cover travel, a meal and the available net alternative.
Nine covers travel of one and a two-coin alternative, but fails with travel
of two. These are controlled offers, with no automatic tenure premium.

### Annual clerk comparison

At `cde439b9b14d3dc0a651af02b9752b4892132f5a` run the default command
and a second directory with `--profile experimental --counter rotate`.
Use the six standard seeds, both layouts, Teacher, strict economy, 30
residents and 365 days. Only daily offer order changes in `planCounter`.
A substitute can decline. The incumbent remains eligible after positive
attendance. Pay, travel, alternatives and treasury rules follow #3164.
The first offer difference is 28 instead of 29 on day two in five assigned
worlds and day three in 73. Both offers lock 24 coins for four hours.
The change follows all paid field work, leaving #3165's access problem intact.

The per-world rows show the new assigned outcomes. See the daily rows in
[#3164](#renewable-evening-service-3164) for v6 and for both free arms
(all six free directories matched byte for byte). The same units apply
below, including the archived #3038 reference and food-equivalent losses.

| World | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) | Export lots / coins | Jobs done | Retail margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned 1 | rotate | 5.33/8.50/398.08 | 0 | 504 | 4.60 | 0.662 | 43761.7 | 11703 | 57758 | 6.46 | 15041 | 233.8/3.3/33.2/7477.3/5.4/0.0/0.0 | 132 / 599 | 2 | 10174 |
| assigned 41 | rotate | 1.00/73.67/907.50 | 0 | 889 | 8.12 | 0.721 | 42050.2 | 10545 | 58152 | 6.36 | 13828 | 184.2/3.6/25.2/10240.2/6.1/0.0/0.0 | 128 / 600 | 2 | 8346 |
| assigned 73 | rotate | 0.33/48.50/589.33 | 0 | 899 | 8.21 | 0.702 | 43045.9 | 11454 | 57963 | 6.25 | 13654 | 246.7/5.7/27.7/6254.7/7.5/0.0/0.0 | 130 / 600 | 2 | 8025 |
| assigned 101 | rotate | 0.67/25.75/605.42 | 0 | 478 | 4.37 | 0.683 | 44334.5 | 11343 | 58448 | 6.14 | 15152 | 153.8/7.1/51.3/7996.2/4.6/0.0/0.0 | 131 / 598 | 2 | 7697 |
| assigned 102 | rotate | 0.00/1.17/519.33 | 0 | 309 | 2.82 | 0.654 | 42582.6 | 10751 | 57755 | 6.54 | 14621 | 148.0/166.6/34.7/8733.5/4.2/0.0/0.0 | 129 / 599 | 2 | 10158 |
| assigned 103 | rotate | 0.33/28.08/558.92 | 0 | 523 | 4.78 | 0.678 | 42719.0 | 11112 | 58361 | 6.19 | 14025 | 182.8/13.3/53.3/8811.8/5.5/0.0/0.0 | 129 / 597 | 3 | 5767 |

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | v6 | 3.58/206.83/4367.08 | 0 | 3819 | 5.81 | 0.682 | 257701.1 | 65910 | 349250 | 6.31 | 85576 | 1133.7/137.7/261.9/50398.2/33.5/0.0/0.0 |
| assigned | rotate | 7.67/185.67/3578.58 | 0 | 3602 | 5.48 | 0.683 | 258493.8 | 66908 | 348436 | 6.33 | 86321 | 1149.3/199.6/225.4/49513.7/33.3/0.0/0.0 |
| free | v6 | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| free | rotate | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

| Arm | Signed | Repeat signs after day 2 | Declines | Cancels | Replacements | Full / partial / absent / unassigned | Worker changes | Repeat service after day 2 | Staffed / idle h | Treasury pay | Shop 6 sales | Shop 6 margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| v6 | 2185 | 2168 | 21 | 0 | 268 | 0 / 2111 / 74 / 5 | 260 | 2096 | 6868.99 / 1891.01 | 41218 | 37384 | 9690 |
| rotate | 2189 | 2177 | 50 | 0 | 2135 | 0 / 2111 / 78 / 1 | 1986 | 2099 | 6756.52 / 2003.48 | 40546 | 38999 | 9935 |

| Arm | Worker | Counter h | Pay | Paid days | Mean / SD per week | Zero weeks | Days covering one / two meals | Goods and peer receipts plus private and counter pay | Poor days | Hunger h | Gross |
|---|---|---|---|---|---|---|---|---|---|---|---|
| v6 | 28 | 3904.89 | 23432 | 1188 | 74.87 / 51.27 | 60 | 1168 / 1100 | 32600 | 52 | 60.67 | 5383.8 |
| v6 | 29 | 2964.10 | 17786 | 921 | 56.89 / 50.31 | 87 | 896 / 835 | 30024 | 56 | 222.67 | 6904.2 |
| rotate | 28 | 3487.54 | 20929 | 1073 | 67.01 / 15.68 | 0 | 1037 / 979 | 32197 | 0 | 10.83 | 5848.8 |
| rotate | 29 | 3268.98 | 19617 | 1037 | 62.63 / 15.29 | 0 | 1003 / 915 | 31899 | 8 | 18.25 | 6425.2 |

## Current v7

**Adopt rotation for the assigned public post.** Hunger fell by 788.50
hours across the six worlds and poverty by 217 person-days. Of 180
residents, 103 improved, 71 worsened and six tied on hunger. No new severe
cases or losses of 365 hours appeared. Among the 55 prior net buyers,
hunger fell from 1,192.08 to 970.83 hours. Counter pay fell by 672 coins
and coverage by 112.47 hours. Both clerks had paid work in every complete
week. Their combined poor days fell from 108 to eight. This supports
spreading earnings. Longer opening hours cannot explain the gain.
Turnover here counts changes between attending clerks, not dismissals.

The counter still costs more than its shop margin. Margin before public
pay rose from 9,690 to 9,935. Treasury commitments of 52,536 reconcile to
40,546 paid and 11,990 released. No unpaid shifts or residual reserves
remained. Both arms closed with zero private escrow. The 13 private hours
paid 91 coins in each. Daily stock, transfers, field lots and wage checks
passed. Free kept 81 severe cases. Assigned losses rose by 998 food
equivalents and critical social time rose by 61.9 hours.

**Worst loss.** Resident 101/21 worked 48.33 more hours yet sold 162
lots against 335. Local sale receipts fell from 2,120 to 1,064 and meals bought
from 125 to 76. Hunger rose from 61.75 to 219.50 hours. On day 214 the
resident had two coins at close, bought no meal and spent 15.5 hours
critical versus zero in v6. A ration at close does not establish access
earlier. Of 396 urgent observations, 371 lacked a quote and 23 showed
insufficient money. These traces cannot isolate which changed sale caused
the loss. Check reachable alternatives in #3167.

**Lost pass.** Assigned 103 suffered 227.58 additional hunger hours and 32 poor days.
The last 30 days reached 29.83 hours against 28.08 in the first 30,
exceeding the trend limit by 1.75 hours. Poverty remained below 5%.
Across both layouts the annual count fell from one pass to zero.
Keep this regression visible for #3131. No threshold changed.

**Replay.** At `b44219fa83f4bf80a245b3143422704d935ad064` the default
uses rotation. All twelve default years matched the selected arm byte for byte. Seed 101 reproduced explicit current, inherited experimental, rotation and the prior default. Use `--profile experimental --counter daily` to restore v6.
Weekly service still concentrates access. No automatic private premium
follows from sharing public hours. See [the decision for #2963](society-employment.md#retention-decision-for-2963).

## Local employers (#3167)

**Before the run.** Against v7's first eligible shop, expect more visible
funded choices but little additional pay because both shops usually post
the same bid and private work ends early. Recurring transfers or wage
growth after day two would contradict that prediction. Compare a final
slot counteroffer separately against choice alone. Expect a gain only
when a previous worker sees a rival before the order expires. Keep orders
and cash fixed in the controlled comparison. For each layout require
repeatable time, food, coin and escrow accounting. Stop on new severe
hunger or an individual loss of 365 hours. Accept smaller explained local
losses for better overall access. Inspect the prior buyer cohort and both
shops even when total hunger improves.

**Control before the second run.** The first sweep changed notice reach
and the number of offers together. Expect the one-hop single-offer control
to reproduce most of the damage, and multiple nearby offers to preserve
v7. A change between single and compare would isolate competition. Give
the job group one economic menu allowance in every arm.

**Method.** Replay `a992d46c9c3da974f33de7def0f4a19c55e6243b` with
`python3 scripts/society_village.py --runner ./day --out current`.
For each row use a separate output directory and append
`--profile experimental --local-offers MODE`. Use the default six
seeds, both 30-person layouts, Teacher, strict economy, 7/30/365 days.
The exploratory run at `6221197c5` mixed visibility and choice. Use the
second run below for the decision.

| Mode | Visibility | Offers | Guard |
|---|---|---|---|
| first (v7) | Same or nearby | First | Existing checks |
| nearby | Same or nearby | Up to four | Check travel, deadline and duties |
| single | Also one graph edge | First | Same as nearby |
| compare | Also one graph edge | Up to four | Same as nearby |
| counter | As compare | As compare | One extra coin on the last slot for a returning worker facing another bid |

In `appendSocialOptions` the local candidate list, relation threshold,
travel cap and remaining menu space still apply. A funded order reserves
two wages. A posting lasts to the day boundary. An eight-hour contract
must fit after arrival. A worker can take another action or rank wages
against walking time, affinity and immediate needs using the existing
Teacher score. Walking costs time, with no cash fare. All base offers
have equal payment security. Availability can change en route. Check the
worker, shop, duties and funds again on arrival. The supplement requires
free cash and enters escrow only on acceptance. No bidding loop or
persistent job promise. This trial uses fixed village indices and cash
wages. Inspect `society-jobs.csv` for offers, trips, hires and settlements.

**Controlled work, outside the village totals.** Following the
[employment research](society-employment.md#what-to-test-from-the-literature),
separate portable skill from waiting for a replacement. The social contract
forces choices on the same pair of funded orders. Both target eight portions. Without a reserve the usual four-portion threshold would close the order after one master hour. The village can put one portion into reserve on delivery. One quote becomes two.
Retaining the level-five worker for the second hour costs one extra coin
and puts eight portions on the original shelf across two hours. If the
worker leaves, the new shop gets four portions and the first shop gets
six in total after a level-one replacement starts ten minutes later. The
master keeps both wages and two hours of experience. The latter case
uses an additional worker-hour. It measures the old shop's exposure,
not an aggregate productivity gain. The waiting time is imposed. No
recruiting cost is inferred from real retail data.

## Current v8

**Adopt nearby offers in both layouts.** All v7 rules carry forward.
For v7 use `--profile experimental --local-offers first`. Food and mixed
wage trials retain first-offer hiring. The first change is at second 3926
in assigned 1. Resident 13 sees both shops at seven coins with no walk,
takes neither, and sees them again at 4046. At 4335 resident 19 sees
both and takes shop 6. These three extra quotes
change no hire. In assigned 102 the duty check removes six conflicting
offers to guard 9, leaving 43 assigned quotes across 40 decisions
versus 46 across 46 in v7. Daily resident rows match v7 except for offer counts.
Free has no simultaneous local bids. This enables comparison without
claiming a raise or an improvement in hunger.

**What constrained choice?** In assigned, 12 of 154 requests could fund
two slots. Shop 6 failed to finance 142. Each shop locked 84 coins for
six first-day postings. The initial signing window lasts 15 hours.
Resident 18 in assigned 102 took seven coins at shop 7 at second 9015,
then signed with shop 6 at 36096 with level four and the same wage.
No private hire followed day one. Free 102 replaced worker 21 with 11
after 3302 seconds at shop 4. Nobody flagged poor over the preceding seven days
at the previous close saw a bid in either layout. This classification misses day-one hardship.
One free hire had personal cash below the base meal price, two with
wider notices. Household funds can differ.

With one-edge notices, single and compare yield the same resident
outcomes. Seven assigned decisions show simultaneous bids, all equal.
No returning worker gets a rival bid in time to trigger a supplement.
The first extra assigned 41 hire starts walking at second 9608. Worker
23 signs again at shop 6 at 9724. The increase in pay for initial
beginners comes from more hours across workers. All assigned wages
remain seven per hour. In free, only two worlds hire, each with a single
employer. The extra order follows changed sales and cannot establish a
return to competition.

| Layout and reach | Hires / paid | Pay total | Initial level 1 / 5 pay | Paid lots | Mean hiring HHI | Locked / returned |
|---|---|---|---|---|---|---|
| Assigned local | 13 / 13 | 91 | 35 / 14 | 14 | 0.509 | 168 / 77 |
| Assigned wider | 15 / 15 | 105 | 49 / 14 | 17 | 0.528 | 168 / 63 |
| Free local | 5 / 4 | 26 | 0 / 12 | 4 | 1 | 26 / 0 |
| Free wider | 7 / 5 | 33 | 0 / 26 | 5 | 1 | 40 / 7 |

HHI averages the sum of squared shop hire shares over hiring worlds.
Each layout starts with 38 beginners and 29 masters across six seeds.
Free pay is per delivery. Expired attempts can leave a slot open.
Group buyers by most portions bought in v7, breaking ties by lower
shop index. Prices below use completed meal sales. Wait is mean seconds
from posting to first hire. Values show local then wider reach.

| Shop | Hires | Wait | Meal price | Fixed buyers | Buyer hunger h |
|---|---|---|---|---|---|
| Assigned 6 | 7 → 9 | 10817 → 1341 | 6.63 → 6.68 | 15 | 418.58 → 497.67 |
| Assigned 7 | 6 → 6 | 775 → 775 | 6.26 → 6.23 | 165 | 3160 → 3887.67 |
| Free 1 | 2 → 2 | 255 → 255 | 6.49 → 6.49 | 28 | 9569.92 → 9569.92 |
| Free 4 | 3 → 5 | 8712 → 4390 | 6.52 → 6.46 | 29 | 11347.33 → 13581.25 |

**Reject wider notices.** In assigned, 35 people gain and 53 lose on
hunger. Resident 41/4 gains 99 hours. Resident 41/25 loses 245.67,
sells 354 instead of 467 lots and spends 95 instead of 50 days poor.
On day 165 two coins and no ration coincide with 17.67 critical hours.
In free 102, worker 25 takes both early deliveries instead of a failed
attempt by 29 and later completions by 21 and 11. Seven residents gain
(including 26 by 202.17 hours), 23 lose. Residents 6, 9 and 27 enter
severe hunger. Residents 27 and 28 lose 469.92 and 366.92 hours.
Resident 27 changes partners from 21 to 28, sends 368 instead of 39
portions home and buys 302 instead of 414 food units. On day 259 one
coin and no ration accompany a full day of hunger, against two portions
eaten in v7. Later household changes prevent attribution to any one
missed shift. Cheaper meals and a better day 30 masked the annual loss.
No annual passes were gained or lost.

**Matched results.** Local covers v7 and v8. Wider covers single,
compare and counter. Only the four worlds below change economic
outcomes. Assigned 1, 73, 103 and free 1, 41, 73, 101, 103 match local.
Reference rows reuse the published #3038 comparison.

| World | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) | Export lots / coins | Jobs done | Retail margin |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned 41 | local | 1.00/73.67/907.50 | 0 | 889 | 8.12 | 0.721 | 42050.2 | 10545 | 58152 | 6.36 | 13828 | 184.2/3.6/25.2/10240.2/6.1/0.0/0.0 | 128 / 600 | 2 | 8346 |
| assigned 41 | wider | 0.08/140.50/1502.25 | 0 | 1159 | 10.58 | 0.721 | 42727.5 | 11575 | 58323 | 6.23 | 13608 | 206.6/4.1/31.5/10770.8/10.2/0.0/0.8 | 126 / 595 | 3 | 6557 |
| assigned 101 | local | 0.67/25.75/605.42 | 0 | 478 | 4.37 | 0.683 | 44334.5 | 11343 | 58448 | 6.14 | 15152 | 153.8/7.1/51.3/7996.2/4.6/0.0/0.0 | 131 / 598 | 2 | 7697 |
| assigned 101 | wider | 3.83/49.58/671.92 | 0 | 480 | 4.38 | 0.687 | 44175.0 | 11540 | 58442 | 6.19 | 14581 | 188.3/10.6/57.4/8064.3/7.8/0.0/0.0 | 131 / 600 | 3 | 7206 |
| assigned 102 | local | 0.00/1.17/519.33 | 0 | 309 | 2.82 | 0.654 | 42582.6 | 10751 | 57755 | 6.54 | 14621 | 148.0/166.6/34.7/8733.5/4.2/0.0/0.0 | 129 / 599 | 2 | 10158 |
| assigned 102 | wider | 0.42/8.25/664.83 | 0 | 490 | 4.47 | 0.671 | 42567.4 | 10728 | 57970 | 6.50 | 14424 | 159.6/80.3/30.2/8647.3/1.5/0.0/0.0 | 129 / 598 | 2 | 9595 |
| free 102 | local | 0.08/20.83/11511.75 | 15 | 6094 | 55.65 | 0.779 | 37343.4 | 9476 | 49277 | 6.52 | 4840 | 8.7/16.2/14.7/12460.3/1.5/0.0/0.0 | 0 / 0 | 2 | 1566 |
| free 102 | wider | 0.08/1.75/13787.58 | 18 | 6655 | 60.78 | 0.737 | 36889.1 | 9472 | 49272 | 6.46 | 4486 | 6.7/20.3/10.3/12891.6/0.7/0.0/0.0 | 0 / 0 | 3 | 1526 |

| Layout | Arm | Hunger h 7/30/365 | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Price | Local lots | Other needs h (sleep/social/water/work/leisure/safety/faith) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | local | 7.67/185.67/3578.58 | 0 | 3602 | 5.48 | 0.683 | 258493.8 | 66908 | 348436 | 6.33 | 86321 | 1149.3/199.6/225.4/49513.7/33.3/0.0/0.0 |
| assigned | wider | 10.33/283.42/4385.33 | 0 | 4055 | 6.17 | 0.687 | 258996.4 | 68112 | 348817 | 6.31 | 85333 | 1217.8/117.3/233.3/50026.3/37.8/0.0/0.8 |
| free | local | 2.08/205.25/66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323 | 6.55 | 34120 | 32.5/55.8/86.7/82594.8/7.6/0.0/0.0 |
| free | wider | 2.08/186.17/68775.08 | 84 | 35054 | 53.35 | 0.770 | 222397.3 | 56212 | 295318 | 6.54 | 33766 | 30.6/60.0/82.3/83026.1/6.8/0.0/0.0 |
| assigned | reference | 4.1/1282.8/39049.58 | 25 | – | 8.94 | 0.70 | 258184.5 | 68033 | 350580 | 6.20 | 89378 | 1045.3/122.7/215.7/55267.4/15.4/0/0 |
| free | reference | 2.3/717.2/811012.08 | 180 | – | 65.09 | 0.84 | 157808.8 | 75366 | 301504 | 6.12 | 24263 | 17.9/2376.8/84.7/252572.1/0.6/0/0 |

**Verification.** The default v8 and explicit first-offer replays
matched the corresponding twelve world directories byte for byte.
Explicit current and inherited experimental matched v8 in both layouts
on 101. Compare and counter also repeated on 101. The v7 control matched
the previous archive. Daily food, cash, labor, public commitments and
private escrow checks use the flow, resident, market and job files.
No outstanding wages or private escrow remained at year end.
For a future retention test, vary only funded repeat demand and hold
reach fixed. A premium requires overlapping bids while a second slot
remains valuable. Keep independent validation and transfer in #3131.

## Visiting port traders

**Before the run.** Relative to v8, a weekly buyer of shop output should
create private paid work after day two. If shops already have enough
stock or cannot prepay two workers, shipment alone will not create jobs.
Compare closed, v8, port pickup from stock and the same visits with
advance hiring. Expect producers to gain at the risk of dearer meals
for buyers. Test both layouts and six development seeds at 7/30/365
days. Reject a default on accounting drift, a new severe case, a loss
of 365 hunger hours or more for anyone, or worse aggregate hunger.
Require repeatable paid work beyond the opening days for adoption.

**Run.** Use the day runner built at `37f2b851c1c16cbefe50c1bd9b56110d2cd6319f`.
With the same generated worlds, Teacher and strict accounting, run the
default village command and then each policy in its own directory.

```sh
for policy in closed port-stock port; do
  python3 scripts/society_village.py --runner "$DAY" --out "$policy" \
    --profile experimental --export-policy "$policy"
done
```

**How orders work.** Two traders with 300 coins each take turns visiting
every seventh day. One shop gets the call per voyage in rotating order.
On the preceding day the trader offers ten coins for the first two
portions and nine for the next two, up to the remaining purse. These
are trial prices for prepared portions. Both exceed a typical seven-coin
field wage. The [earlier pickup](#advance-export-orders-3163) buys raw
lots from individuals at different prices. Only the two port policies
share the same wholesale terms.

A shop keeps a quarter of target stock for local meals. On collection
day the trader pays only for whole pairs above that floor. A missed
sailing expires unpaid. Local purchases remain possible until collection.
The single open order gives the buyer no other use for committed cash.
No port fee, physical trip, outside region, import or credit is simulated.
The shop shelf serves as the port handover point. The visiting traders
are outside counterparties and leave the population at 30. Like the
earlier export experiments, this runs in an uninterrupted village session.

With `port-stock` the shop follows its local replenishment policy.
With `port` it can also post two jobs when the shelf is at or below
the protected quantity, both bids are backed and total proceeds exceed
both wages. The shop must reserve its own coins first. The pending
shipment raises the stock threshold for closing work at the selected
shop. Count direct vacancies from `port_demand` followed by `posted`
in `society-jobs.csv`. Distinguish those from local hiring in response
to a depleted shelf. Check `port_order`, `port_sale` and `port_expire`
by trader in `society-market.csv`. Each `port_lots` unit is already
in `export_lots` and debits two shop portions, never personal cargo.

[Previous research on export orders](society-employment.md#what-to-test-from-the-literature)
motivates measuring work after access to a buyer. The village has no
quality premium or foreign training. A sale can simply move existing
inventory, so revenue alone cannot demonstrate extra employment.

**Before the reserve check.** The quarter buffer cut free hunger by
22,497 hours, but free 1/16 and 41/18 entered severe hunger. Test a
half-shelf floor for collection alone, at the existing spoilage boundary.
Hold the invitation and hiring rules fixed. Expect fewer shipments and
less displacement. Reject on the same personal and aggregate limits.
Also correct the expiry log when the buyer can afford just one bid.

**Results.** Across six matched years per layout the effect of selling
inventory dominates. In assigned all 21 extra port requests failed to
fund two wages. In free, stock pickup alone increased hires after day
two from five to nine. The additional hiring rule produced two more
starts and six coins of pay. It changed only free 41, adding 593.33
hours of hunger there against pickup alone.

On day 238 in free 41 shop 6 had 236 coins and locked 12. Resident 13
started with no personal coins, completed one delivery for six and
failed to reach a field in time for the second. Both export lots expired
at collection. A guaranteed wage paid for real work even when the shop
could no longer supply the ship. Neither hire went to someone classified
as poor at the preceding close, though 13 had previously been poor.

With advance hiring, free local sales rose from 34,120 to 45,697 lots.
The drop in hunger therefore coincided with increased local trade, while
extra direct wages alone could not explain it. Critical work need rose
from 82,595 to 83,615 hours, water fell from 86.7 to 80.3, sleep from
32.5 to 27.6 and social from 55.8 to 35.8. Assigned critical work fell
from 49,514 to 49,349 hours and water rose from 225.4 to 241.6.
Compare the published [#3038 reference](#current-v7) separately from v8.

| Seed | Assigned hunger h, v8 → port | Free hunger h, v8 → port | Free severe, v8 → port |
|---|---|---|---|
| 1 | 398.08 → 480.83 | 11987.17 → 9377.42 | 14 → 9 |
| 41 | 907.50 → 649.25 | 5595.42 → 7143.75 | 5 → 6 |
| 73 | 589.33 → 784.58 | 8763 → 5206 | 10 → 2 |
| 101 | 605.42 → 973.25 | 18732.58 → 9545.42 | 24 → 9 |
| 102 | 519.33 → 567.75 | 11511.75 → 6858.33 | 15 → 5 |
| 103 | 558.92 → 395.17 | 9909.33 → 5871.33 | 13 → 7 |

In free 143 residents gained and 37 lost on hunger. Resident 101/27
gained 1,065.25 hours. The worst loss was 317.83 hours for 41/27.
Local sales fell from 211 to 146 lots and purchases from 432 to 297
portions. Day 246 passed entirely in critical hunger with five coins
and no ration at close. Two others crossed 365 hours, 1/16 from 141.25
to 430.25 and 41/18 from 160.08 to 392.75. The former sold and bought
more, so lower annual income cannot explain every loss. In assigned 77
improved and 96 worsened. The largest loss was 120.25 hours for 73/26.
Neither layout lost an annual pass or had a personal loss of 365 hours.

The table sums six worlds at each cut. Price is the mean paid per meal.
Turnover includes local transactions and exports. Starts include failed
attempts that reached a signed contract. Poor status uses seven days below
the base meal price. Ever poor includes any earlier qualifying close.

| Layout | Arm | Days | Hunger h | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Meal price | Local lots | Turnover | Export lots / coins | Port lots | Hires after day 2 / pay after day 2 | Last pay day | Hires while poor / ever poor |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 7 | 7.67 | 0 | 4 | 0.32 | 0.395 | 4921.0 | 1396 | 6309.1 | 6.82 | 1735 | 15634 | 23 / 105 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 7 | 7.67 | 0 | 0 | 0.00 | 0.394 | 4921.0 | 1428 | 6309.1 | 6.82 | 1735 | 15615 | 9 / 86 | 9 | 0 / 0 | 1 | 0 / 0 |
| assigned | current | 30 | 185.67 | 0 | 306 | 5.67 | 0.568 | 21332.3 | 6059 | 28120.8 | 6.39 | 7228 | 67404 | 83 / 386 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 30 | 212.75 | 0 | 210 | 3.89 | 0.565 | 21411.0 | 6236 | 28113.8 | 6.40 | 7248 | 67253 | 43 / 409 | 43 | 0 / 0 | 1 | 0 / 0 |
| assigned | current | 365 | 3578.58 | 0 | 3602 | 5.48 | 0.683 | 258493.8 | 66908 | 348436.2 | 6.33 | 86321 | 820983 | 779 / 3593 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | closed | 365 | 4218.92 | 0 | 3557 | 5.41 | 0.644 | 256623.8 | 66899 | 348787.8 | 6.31 | 85372 | 807270 | 0 / 0 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port-stock | 365 | 3850.83 | 0 | 3293 | 5.01 | 0.684 | 260721.7 | 69911 | 348544.0 | 6.30 | 86265 | 813546 | 351 / 3343 | 351 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 365 | 3850.83 | 0 | 3293 | 5.01 | 0.684 | 260721.7 | 69911 | 348544.0 | 6.30 | 86265 | 813546 | 351 / 3343 | 351 | 0 / 0 | 1 | 0 / 0 |
| free | current | 7 | 2.08 | 0 | 0 | 0.00 | 0.367 | 4335.3 | 1398 | 4147.7 | 6.77 | 1582 | 12532 | 0 / 0 | 0 | 2 / 12 | 3 | 0 / 0 |
| free | port | 7 | 2.08 | 0 | 0 | 0.00 | 0.367 | 4335.3 | 1397 | 4147.7 | 6.77 | 1582 | 12627 | 10 / 95 | 10 | 2 / 12 | 3 | 0 / 0 |
| free | current | 30 | 205.25 | 0 | 325 | 6.02 | 0.594 | 19622.6 | 6018 | 22135.3 | 6.29 | 6331 | 54540 | 0 / 0 | 0 | 5 / 26 | 10 | 0 / 0 |
| free | port | 30 | 181.58 | 0 | 316 | 5.85 | 0.595 | 19784.9 | 6071 | 22080.9 | 6.33 | 6427 | 55320 | 46 / 437 | 46 | 9 / 44 | 12 | 0 / 0 |
| free | current | 365 | 66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323.2 | 6.55 | 34120 | 269267 | 0 / 0 | 0 | 5 / 26 | 10 | 0 / 0 |
| free | closed | 365 | 66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323.2 | 6.55 | 34120 | 269267 | 0 / 0 | 0 | 5 / 26 | 10 | 0 / 0 |
| free | port-stock | 365 | 43408.92 | 38 | 24125 | 36.72 | 0.789 | 230338.2 | 56680 | 294965.9 | 6.65 | 45850 | 376488 | 365 / 3489 | 365 | 9 / 44 | 12 | 0 / 0 |
| free | port | 365 | 44002.25 | 38 | 24320 | 37.02 | 0.790 | 230166.7 | 56664 | 294990.2 | 6.65 | 45697 | 375350 | 365 / 3490 | 365 | 11 / 50 | 238 | 0 / 2 |

**Decision.** Keep the quarter buffer in the port experiment. A diagnostic
build at `d970a00a2` changing only the collection floor to half of
target stock raised hunger to 4,254.83 hours in assigned and 69,607.75
in free. Free sold just 78 port lots for 747 coins. Severe cases rose
to 87, and 1/18 lost 494.17 hours. Extra protection at the shelf does
not guarantee access for a household.

Before testing advances we kept v8. Assigned hunger rose by 272.25 hours with the port.
Both port variants improved aggregate free hunger but introduced the same
two severe cases. The evidence supports a larger market for local sales
in free, with very little paid work linked directly to the port. The
next discriminating test is to back wages from the existing trader
purse against delivery, tracking defaults and lost local supply. Compare
against the same orders without finance. Keep both parties' downside
visible, including any diversion from households.

**Reconciliation.** At `d970a00a2` repeat 101 matched both layouts
byte for byte. All 24 port and stock-only flow, resident and job files
matched the first run after correcting expiry events. Default v8 matched
its archive. Daily participant balances, shop portions, treasury, escrow,
trader purses and cargo reconciled. Assigned settled 351 of 420 bids for
3,343 coins. Free settled 365 of 481 for 3,490. The remaining 69 and 116
expired. Respectively 227 and 305 sold lots left on days with some
critical hunger, which does not establish that local buyers could have
afforded those lots. Of 47 direct port hiring requests, 46 lacked funds
(21 assigned and 25 free). One shop posted a funded pair.

## Port payroll advances

**Before the run.** At the same prices, visits and initial purses as
port, let a trader cover only the shortfall for a viable two-slot export
order. Expect more paid starts after day two, particularly in assigned,
where 21 requests lacked funding. No increase in paid jobs despite
funded postings would implicate matching or delivery instead. Check
the two layouts separately against port and current v8 on the same six
seeds at days 7, 30 and 365. Require balanced escrows and wallets, replay,
more paid work and no aggregate hunger increase versus current for
adoption. Inspect new severe cases, poor buyers and lost passes.
Block serious displacement, including any individual loss of 365 hours.

**Method.** Compare `--profile experimental --export-policy port-advance`
with `port` and the v8 default at `8f4ea539c`. Final implementation
`7c1be44ab` also handles a shop closing before pickup. The trader earmarks
the original bids. Only the gap between the shop wallet and two wages
goes directly to payroll. A partial shift or closed order returns unused
escrow to the trader first. At pickup any remaining advance reduces the
balance due. If sales fall short, the buyer bears the loss. No wage debt
follows the worker. The two merchants have no recourse or credit history.

The job journal records `port_advance`, `port_return`, `port_offset` and
`port_loss` in the wage column. At any close the inflow to the village
equals gross export sales plus advances less returns and offsets. Loss
is already included. Unsettled principal plus losses must match advances
less returns and offsets. Weekly turnover excludes financing. Check
`society_weekly_cash.py` and the social contract, including departure,
missed collection, unused escrow and partial recovery.

| Layout | Financed orders | Advanced | Returned | Offset | Lost | Starts | Wage receipts | Wages |
|---|---|---|---|---|---|---|---|---|
| Assigned | 16 | 167 | 48 | 62 | 57 | 36 | 25 | 144 |
| Free | 9 | 97 | 58 | 20 | 19 | 18 | 7 | 44 |

These rows count financed orders only. In assigned 1 on day 160 shop 6
had no cash. A 12-coin advance funded two slots. Worker 23 received
six coins. The unused six returned to the buyer, who lost the other
six at pickup. The number of orders changes with later inventory and
cash. The original 46 unfunded requests are not a fixed backlog.

| Seed | Assigned hunger h | Free hunger h | Free severe | First financing difference day, assigned / free |
|---|---|---|---|---|
| 1 | 352.67 | 8532.50 | 7 | 160 / 244 |
| 41 | 710.75 | 7143.75 | 6 | 104 / – |
| 73 | 1154.17 | 5206.00 | 2 | 6 / – |
| 101 | 973.25 | 9635.17 | 9 | – / 244 |
| 102 | 567.75 | 6858.33 | 5 | – / – |
| 103 | 395.17 | 5871.33 | 7 | – / – |

The following rows use the same definitions as the port comparison.
Current means v8. Advance here means port payroll financing, distinct
from the older raw cargo advance order.

| Layout | Arm | Days | Hunger h | Severe | Poor days | Poor % | Gini | Gross | Loss | Work h | Meal price | Local lots | Turnover | Export lots / coins | Port lots | Hires after day 2 / pay after day 2 | Last pay day | Hires while poor / ever poor |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | current | 7 | 7.67 | 0 | 4 | 0.32 | 0.395 | 4921.0 | 1396 | 6309.1 | 6.82 | 1735 | 15634 | 23 / 105 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 7 | 7.67 | 0 | 0 | 0.00 | 0.394 | 4921.0 | 1428 | 6309.1 | 6.82 | 1735 | 15615 | 9 / 86 | 9 | 0 / 0 | 1 | 0 / 0 |
| assigned | advance | 7 | 7.67 | 0 | 0 | 0.00 | 0.395 | 4925.5 | 1426 | 6307.9 | 6.81 | 1734 | 15619 | 10 / 96 | 10 | 1 / 6 | 7 | 0 / 0 |
| assigned | current | 30 | 185.67 | 0 | 306 | 5.67 | 0.568 | 21332.3 | 6059 | 28120.8 | 6.39 | 7228 | 67404 | 83 / 386 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 30 | 212.75 | 0 | 210 | 3.89 | 0.565 | 21411.0 | 6236 | 28113.8 | 6.40 | 7248 | 67253 | 43 / 409 | 43 | 0 / 0 | 1 | 0 / 0 |
| assigned | advance | 30 | 163.08 | 0 | 197 | 3.65 | 0.567 | 21363.6 | 6201 | 28109.3 | 6.41 | 7269 | 67647 | 44 / 419 | 44 | 1 / 6 | 7 | 0 / 0 |
| assigned | current | 365 | 3578.58 | 0 | 3602 | 5.48 | 0.683 | 258493.8 | 66908 | 348436.2 | 6.33 | 86321 | 820983 | 779 / 3593 | 0 | 0 / 0 | 1 | 0 / 0 |
| assigned | port | 365 | 3850.83 | 0 | 3293 | 5.01 | 0.684 | 260721.7 | 69911 | 348544.0 | 6.30 | 86265 | 813546 | 351 / 3343 | 351 | 0 / 0 | 1 | 0 / 0 |
| assigned | advance | 365 | 4153.75 | 0 | 3508 | 5.34 | 0.690 | 259848.9 | 69287 | 348701.9 | 6.30 | 86301 | 813776 | 354 / 3372 | 354 | 36 / 144 | 343 | 7 / 27 |
| free | current | 7 | 2.08 | 0 | 0 | 0.00 | 0.367 | 4335.3 | 1398 | 4147.7 | 6.77 | 1582 | 12532 | 0 / 0 | 0 | 2 / 12 | 3 | 0 / 0 |
| free | port | 7 | 2.08 | 0 | 0 | 0.00 | 0.367 | 4335.3 | 1397 | 4147.7 | 6.77 | 1582 | 12627 | 10 / 95 | 10 | 2 / 12 | 3 | 0 / 0 |
| free | advance | 7 | 2.08 | 0 | 0 | 0.00 | 0.367 | 4335.3 | 1397 | 4147.7 | 6.77 | 1582 | 12627 | 10 / 95 | 10 | 2 / 12 | 3 | 0 / 0 |
| free | current | 30 | 205.25 | 0 | 325 | 6.02 | 0.594 | 19622.6 | 6018 | 22135.3 | 6.29 | 6331 | 54540 | 0 / 0 | 0 | 5 / 26 | 10 | 0 / 0 |
| free | port | 30 | 181.58 | 0 | 316 | 5.85 | 0.595 | 19784.9 | 6071 | 22080.9 | 6.33 | 6427 | 55320 | 46 / 437 | 46 | 9 / 44 | 12 | 0 / 0 |
| free | advance | 30 | 181.58 | 0 | 316 | 5.85 | 0.595 | 19784.9 | 6071 | 22080.9 | 6.33 | 6427 | 55320 | 46 / 437 | 46 | 9 / 44 | 12 | 0 / 0 |
| free | current | 365 | 66499.25 | 81 | 34493 | 52.50 | 0.777 | 222851.6 | 56216 | 295323.2 | 6.55 | 34120 | 269267 | 0 / 0 | 0 | 5 / 26 | 10 | 0 / 0 |
| free | port | 365 | 44002.25 | 38 | 24320 | 37.02 | 0.790 | 230166.7 | 56664 | 294990.2 | 6.65 | 45697 | 375350 | 365 / 3490 | 365 | 11 / 50 | 238 | 0 / 2 |
| free | advance | 365 | 43247.08 | 36 | 23887 | 36.36 | 0.789 | 230195.8 | 56454 | 295015.2 | 6.65 | 46070 | 378241 | 368 / 3520 | 368 | 29 / 94 | 322 | 7 / 20 |

## Current v9

**Adopt port advances in free only.** Against v8, 144 residents improved
and 36 worsened on hunger. Severe cases fell from 81 to 36. No individual
lost 365 hours and no annual pass was lost. The gain for prior net buyers
was 6,758.25 hours. Most of the aggregate improvement came from the port
itself. Financing reduced hunger by another 755.17 hours against port
and increased private payments after day two from eight to fifteen.
Seven starts went to residents already poor at the preceding close.
Last pay was day 322. The effect is concentrated in two seeds.

**Distribution.** The new severe case versus v8 is 41/18, from 160.08 to
392.75 hours. Free 41 had no advance. The worst loss of 317.83 hours
for 41/27 and the contraction of peer sales there already occurred
in the port control. Against port alone, 101/17 crossed from 352.67
to 370.58 hours while three others left severe hunger. Resident 101/22
lost 171.17 hours and spent 22.92 hours hungry on day 355, ending with
three coins and no ration. Inspect access to meals during shipping weeks
before attributing those losses to a specific sale. Free critical work
need increased to 84,151.8 hours against 82,594.8 in v8. Water, social
and sleep were 90.0, 37.5 and 33.3 hours. The improvement does not
establish annual stability or transfer to other worlds.

**Keep assigned on v8 pickup.** Financing created 36 starts after day
two, but hunger rose 302.92 hours versus port and 575.17 versus v8.
Prior net buyers account for 500.08 hours of the latter. Assigned 73/9
lost 294.75 hours versus v8 and bought 944 portions versus 1,122 under
port alone. Day 343 ended with 200 coins, no ration and 19.33 critical
hours. A cash shortage alone cannot explain this. Critical work need
rose to 50,077.9 hours. A next test could tie collection to outstanding
local meal requests and compare access for buyers at the same purse.

Replay v8 with `--profile experimental --export-policy v8`.
The assigned market and v7 local hiring controls remain available.
Recheck earlier free decisions against the new baseline before combining
them. The port scenarios do not implement land shipment or imports in
#2964. Independent validation remains under #3131.

## Phase 1.5.1 review (#3168)

The [annual comparison](society-rollup.md) freezes v9 and its closed
control for #3131. Both reduce hunger versus v1 in both layouts.
Assigned 1 lost its pass on the closing trend. Free still has 36 severe
cases under v9. Keep the cumulative rules for research. This review
adds no rule, changes no threshold and grants no transfer approval.

## Transfer review (#3131)

[The frozen v9 replay](society-transfer.md) passed production and
funding in every village. Eleven worlds failed the closing hunger
trend and the other failed poverty. Keep v9 in the lab and #2644
blocked. Independent validation remains unopened.

## Closing hunger (#3287)

The [meal access audit](society-access.md) matched the v9 and closed
replays. In free 73/19 the household paths diverged before the final
month. Start #3288 with the earlier split and track both partners.
Keep current unchanged.

## Household support (#3288)

[Earlier deposits](society-household.md) reduced free hunger overall
but added 591.75 hours for one recipient. Direct delivery repeated
the loss. Keep v9 and trace the first lost meal in free 101/27.

## Current v10

[Early meal trips](society-early-meals.md) (#3289) extend [v9](#current-v9)
in assigned only. The day runner uses `--meal-trip early` to offer a
low-food buyer a walk to a personally observed shop before hunger
becomes critical. The public counter requires arrival within the
posted shift. Recheck on arrival. No reservation or checkout aid.

Use `--profile experimental --meal-plan off` for v9 or `--meal-plan early`
with that experimental profile to try both layouts. Check the
`meal_plan` column, trip journal, social contract and village profile
tests. Assigned 103 passed. Free retains v9 after twelve new severe
cases in the trial. Neither independent validation nor transfer to
Khorinis is authorized by this result.

## Cooking before spoilage (#3290)

[Forecasting hunger at completion](society-cooking-time.md) reached
none of the 15 lost lots in free 101 on day 198 along the control
path. Across the year the change lost the assigned 103 pass and
introduced nine new severe free cases. Keep v10 voluntary cooking.

## Meals around duty (#3291)

[Two shift meal trials](society-duty-meals.md) raised annual critical
food hours from 3,363.08 to 4,080.50 before departure or 3,879.50 with
a carried portion in assigned villages. Carry lost the only pass.
Keep v10. Critical food measures appetite. The exploratory energy
balance has no effect on resident behavior.

## Nutrition calibration (#3326)

[Daily replay and activity budgets](../reports/society/2026-12-30-nutrition/README.md)
reproduced #3291. At a fixed 2,400 kcal/day and 1,000 per portion,
17 assigned and 39 free residents exhausted the illustrative reserve.
Seed 103 slot 28 reached zero first in both layouts despite daily
intake. Trace actual activity in #3327. Keep v10 decisions unchanged.

## Energy journal (#3327)

Strict decisions with `--flows` (including normal village runs) write
`society-energy.csv`. Omit flows to disable it. The ledger observes
native residents with needs. It does not feed Teacher or alter appetite,
productivity, prices, mortality or the annual criteria.

- Join on day and npc. Divide reserve, minimum, spent, intake, overflow
  and unmet by 2,880 for kcal. Start at 16,800 and cap at 33,600.
  Minimum includes dips just before a meal. Cumulative intake counts
  1,000 per ration or paid meal and the worked fraction of a gather.
  Take differences of spent minus intake for a period's net deficit.
  Unmet counts demand beyond the remaining reserve. Overflow is
  surplus that could not be stored. Check each close with
  `initial + intake + unmet = reserve + overflow + spent`.
- Last and lastMeal are absolute simulation seconds (lastMeal starts
  at −1). MaxGap includes open gaps from the start and through the
  current close. Even a small partial gather ends a gap. LowSeconds
  accumulates seconds at or below low food, including critical time.
  The original five-minute critical samples are unchanged.
- [sim.cpp](../Jivat/common/society/sim.cpp) integrates disjoint needs
  segments and flushes before settlement and at daily boundaries.
  [Calibration](../reports/society/2026-12-30-nutrition/README.md)
  sets basal expenditure to 1,500 kcal/day. Use one multiplier at
  a time. Walking 3.2 overrides the destination. Sleep costs 1.0,
  guard posts 1.4, active hearth cooking 2.1, gathering and food
  production work 4.1, other work 2.2 and idle time 1.2. Neutral
  standing alone cannot establish counter service or cooking.
- The in-memory snapshot includes the ledger. Binary checkpoints
  with it use v16 (v15 loads with zero depletion), otherwise the prior layout stays unchanged.
  Earlier checkpoints lack energy history. Use the same configuration
  on restore. This single-world measurement does not transfer energy
  across regions or persist the day runner's experimental controls.

### Activity replay

Base `2e52182c3f8238636af38e725ef710d2aabcff22`, strict Teacher,
default villages. Expect unchanged v10 files and fewer depleted
sedentary residents than under the flat budget, with more risk for
field workers. Reject any earlier output drift or balance mismatch.
A first implementation mistook neutral standing for cooking because
both share a state. The results here count the active hearth interval
only. The contract now checks that distinction.

Run `python3 scripts/society_village.py --runner "$RUNNER" --out "$OUT"`.
Across 12 village-years all previous output files matched #3326
byte for byte. Seed 101 repeated in both layouts including the new
file. All 131,760 resident rows including opening balances matched
ration debits, paid meals and full plus fractional gathers in
`society-residents.csv`. The [v10 economic and needs comparisons](society-duty-meals.md#village-outcomes)
still apply. Assigned 103 retained its pass. No changes in severe
cases, obligations or individual critical hours.

Counts per 30 residents. Zero means minimum reserve reached zero by
days 7 / 30 / 365. Net counts residents whose cumulative expenditure
exceeded intake by those dates. Daily zero counts residents with
positive intake in each of 365 daily differences who ever hit zero.
Flat is the prior 2,400 kcal daily close model at 1,000 per portion.
Both counts the intersection with the new zero group.

| Layout | Seed | Zero | Net | Daily zero | Flat | Both |
|---|---:|---|---|---:|---:|---:|
| assigned | 1 | 0 / 1 / 10 | 18 / 15 / 11 | 10 | 3 | 1 |
| assigned | 41 | 0 / 2 / 13 | 20 / 13 / 13 | 13 | 4 | 3 |
| assigned | 73 | 0 / 1 / 10 | 18 / 13 / 10 | 10 | 3 | 2 |
| assigned | 101 | 0 / 1 / 7 | 17 / 11 / 7 | 7 | 1 | 1 |
| assigned | 102 | 0 / 2 / 6 | 14 / 11 / 6 | 6 | 2 | 1 |
| assigned | 103 | 0 / 1 / 12 | 18 / 17 / 11 | 12 | 4 | 4 |
| free | 1 | 0 / 1 / 23 | 25 / 15 / 19 | 8 | 8 | 8 |
| free | 41 | 0 / 2 / 25 | 24 / 20 / 25 | 11 | 7 | 7 |
| free | 73 | 0 / 3 / 15 | 20 / 17 / 15 | 6 | 7 | 7 |
| free | 101 | 0 / 0 / 18 | 20 / 12 / 16 | 3 | 4 | 4 |
| free | 102 | 0 / 1 / 17 | 20 / 14 / 17 | 8 | 6 | 6 |
| free | 103 | 0 / 3 / 21 | 24 / 19 / 22 | 10 | 7 | 7 |

Of 180 per layout, 58 assigned and 119 free reached zero. Among
daily eaters, 58 assigned and 41 free spent more than they ate
over the year. Only 23 of the 36 severe free appetite cases reached
zero. Slot 0 had the largest unmet demand in each layout, assigned
102 (3,788 spent vs 2,691 eaten per day) and free 103 (3,578 vs
2,072). Both ate daily. At the #3326 first-empty dates for slot 28
in world 103, assigned still had about 2,198 kcal on day 33. Free
had already hit zero and refilled to about 798 kcal by day 27.

The comparison changes both activity costs and settlement timing.
It cannot isolate their effects or establish clinical depletion.
Before adding fatigue in #3328, separate brief dips from sustained
unmet demand and test recovery with the same meal times. Check
actual productive time within long field routines and sensitivity
to portion energy before inferring a wage shortfall.

## Depletion and recovery (#3328)

Current v10 now records sustained depletion and gradual recovery for every
resident with an energy ledger. [Paired trials](society-depletion.md)
show why field speed stays unchanged. Slower work increased hiring but
cost the only annual pass and introduced 22 severe cases in free villages.

## Current v11

[Energy planning](society-energy-plan.md) (#3329) adds meal scoring in
assigned and workload scoring in free to [v10](#current-v10). Check
`energy_plan` in comparison.csv. To reproduce v10 use
`--profile experimental --portion-kcal 1000 --energy-plan off`. Keep the old meal trip
settings. Scoring uses existing actions and ordinary settlement.

Annual critical hunger fell from 3,363 to 3,019 hours in assigned and
43,247 to 20,687 in free. Assigned 103 lost its trend pass. Free had
more depleted closes despite fewer days of unmet expenditure. The linked
report covers losses, access, replays and the field slowdown retest.

## Annual nutrition review (#3330)

Keep [v11](#current-v11) as the research baseline. The [annual audit](society-nutrition.md)
reproduces v10 at 1/12 and v11 at 0/12. Neither changing measurement
nor closing exports resolves the failures. Of 138 free residents with
a week of depletion, only one reached 365 critical food hours. Follow
earnings in #3292 and local sales in #3293 before the transfer decision
in #3294. The audit changes no decision, threshold or market rule.

## Preparing for duty (#3344)

Use `--profile experimental --pack-meals` for voluntary two-portion purchases before duty. Both [food-to-go trials](society-packed-meals.md) increased critical hunger on guard duty and overall. This trial retained v11.

## Single takeaway portions (#3345)

Use `--profile experimental --single-portion` to test one retail serving when the pair is unavailable. See [market access and menu limits](society-single-portion.md) and [food variety and energy](society-food-variety.md). This trial used v11.

## Current v12

[Purchase energy and annual results](society-portion-energy.md) cover
#3355 and the #3345 retest. Both layouts use the same loaf, sausage and
served meal. Ordinary meals and appetite duration use 1,800 kcal and
120% assigned, 2,000 kcal and 150% free. Single sales remain experimental.
