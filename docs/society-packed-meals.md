# Food to go before duty (#3344)

## How it works now

Keep [current v11](society-village.md#current-v11). Earlier purchases help some
villages pass and shorten depletion, but both trials increase hunger on duty
and across the assigned population. Neither changes free outcomes.

In the experimental Teacher, [buildRow](../Jivat/common/society/decide.cpp)
marks existing unmasked TradeBuyFood offers while free.
[canPackForShift](../Jivat/common/society/social_teacher.cpp) looks up the
next guard post, the regular counter opening or a funded relief appointment.
Within four hours, require empty personal stock, own funds, noncritical
appetite, and time for outbound travel, two minutes of trade and the walk
to the post. Project to release without a meal. If appetite crosses critical
or reserve falls short of walking, waiting and duty costs, add
1 / (1 + outbound hours + share of wallet) to the normal score. The four
hours and weight are trial assumptions. No future stock information enters
the decision. Return is feasible at the quote, never guaranteed. Normal
emergency search, settlement, sharing, breaks and duty remain in force.

### Limitations

Use daily spoilage only. The first two personal portions are protected.
Subsequent transactions can expose excess to loss. Dated stock is rejected.
A relief appointment may change and a resident can eat before reporting.
The [research rationale](society-duty-meals.md#research-and-proposed-separation)
motivates separate appetite and reserve signals. It does not calibrate this
window. See [the prior audit](society-nutrition.md#food-to-go) for definitions.

## Plan and log

Base 13881cd4940151c6fa642a0c409d4af1e0d31322. Predict more early purchases,
less guard hunger and less total assigned hunger, unchanged free. Reject
displacement to other residents or hours, serious coverage loss, new severe
cases, increases of 365 hours, drift or broken accounts. Use the same
#3038 gates and historical assigned/free hours 39,049.58 / 811,012.08.
Teacher, strict economy, 30 residents, six known seeds, both layouts.
No independent worlds or Khorinis. Run with the Society Lab day executable.

```sh
python3 scripts/society_village.py --runner ./day --out control
python3 scripts/society_village.py --runner ./day --out prep --profile experimental --pack-meals
python3 scripts/society_nutrition.py prep prep.csv
```

Omit the override to disable. For the follow-up (safe), replace
`ss.foodStock[npc]` with `ss.hasRation(npc)` only in the first condition of
`canPackForShift`, rebuild and repeat prep in a fresh directory. This tests
whether declining the incentive when shared food exists limits disruption.
The name identifies the hypothesis only. Control matched the prior sweep
byte for byte. Plain prep reproduced the observed seed 101 in both layouts.
The fine-grained tables below use temporary read-only probes at menu,
settlement, consumption and spoilage plus five-minute duty samples.
Standard CSVs reproduce annual outcomes without those probes.

### Decision

* The last-hour observations reproduce #3330 across all four roles. The
  earlier guard window has 181 successful starts in control and 202 in prep.
  Only 9 and 11 respectively see personal food eaten on duty. Most already
  eat before the shift. Seller 6 rarely even sees an offer.
* First changed pre-shift choice in world 1 at elapsed second 123655.
  Guard 10 has no personal or shared ration and chooses the previously
  passed-over peer offer. Settlement with 12 succeeds at 123892. At 123900
  the guard has two portions for the shift starting at 136800.
* Prep passes worlds 1 and 102, safe passes 1, no prior passes lost. Yet
  guard hunger on duty rises from 20.08 to 33.33 and 59.33 hours respectively.
  Coverage falls by 1,435 and 304 hours (rounded). Assigned depleted days
  fall from 1,011 to 780 and 884. Neither creates a new 365-hour case.
  The largest village increase in prep is 103 (+432 hours). In safe it is
  73 (+377). The largest individual loss in both is 73/26. Sales fall
  from 2,931 to 2,062 and 1,798 and retail meals from 86 to 65 and 50,
  without depletion. These are associated changes in diverging economies.
* For #3345 replay assigned control 41/29 at 2788227, before start 2800800.
  Personal cash 6 covers the quoted meal at 7 (6 coins, 23 in stock)
  but falls short of the pair at the same multiplier. The immediate meal
  fails as unavailable on settlement. Separate stale availability from
  affordability and compare one portable portion with the normal pair
  on the same seller visit. Keep shared food visible (two here).
  Check early consumption and lost attendance before increasing priority.

### Preparing a meal to go

Distinct planned starts in six assigned villages. Compare the last hour (1h) and the preceding three hours (early). Missing counts actual starts after the initial four hours without an observed decision about that upcoming shift, including appointments not yet made. Observed counts forecast starts with decisions, including partial windows and changed appointments. Empty and Neither mean no personal stock or no personal or shared stock in at least one menu. Risk requires an empty personal stock and predicted critical hunger by shift end without eating. Offer through Paid count starts with qualifying menus, attempted settlement and completed acquisition before the shift respectively. Active requires a subsequent on-duty opening sample. Stock is personal food then. Walk counts sampled approaches after payment immediately before first stationary presence, Depart counts those with personal food at the first moving sample. EarlyEat and DutyEat indicate actual personal stock consumption before and during the shift. Loss counts observed personal spoilage from acquisition through shift end. Food is fungible. These observations refer to the buyer after purchase and cannot identify which of two portions was eaten, shared or spoiled.

| Arm | Role | Window | Missing | Observed | Empty | Neither | Risk | Offer | Choose | Arrive | Paid | Active | Stock | Walk | Depart | EarlyEat | DutyEat | Loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| control | guards | 1h | 2709 | 3861 | 214 | 51 | 28 | 10 | 5 | 5 | 5 | 5 | 5 | 3 | 3 | 5 | 0 | 0 |
| control | guards | early | 1011 | 5559 | 1219 | 238 | 389 | 213 | 192 | 192 | 181 | 181 | 180 | 98 | 97 | 171 | 9 | 19 |
| control | 6 | 1h | 415 | 1774 | 560 | 119 | 378 | 4 | 3 | 3 | 3 | 3 | 3 | 1 | 1 | 1 | 2 | 0 |
| control | 6 | early | 143 | 2046 | 677 | 144 | 604 | 13 | 10 | 10 | 10 | 10 | 10 | 6 | 5 | 0 | 8 | 0 |
| control | 28 | 1h | 255 | 845 | 92 | 10 | 5 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| control | 28 | early | 60 | 1040 | 159 | 9 | 13 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 1 | 0 |
| control | 29 | 1h | 223 | 864 | 96 | 30 | 12 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| control | 29 | early | 86 | 1001 | 142 | 42 | 19 | 2 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 0 | 0 |
| prep | guards | 1h | 2764 | 3806 | 188 | 64 | 27 | 9 | 7 | 7 | 6 | 6 | 6 | 2 | 2 | 5 | 1 | 0 |
| prep | guards | early | 988 | 5582 | 1201 | 354 | 366 | 209 | 209 | 209 | 202 | 202 | 200 | 114 | 112 | 189 | 11 | 21 |
| prep | 6 | 1h | 332 | 1857 | 480 | 53 | 322 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| prep | 6 | early | 133 | 2057 | 567 | 63 | 504 | 9 | 9 | 9 | 9 | 9 | 9 | 4 | 2 | 2 | 7 | 0 |
| prep | 28 | 1h | 247 | 855 | 87 | 7 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| prep | 28 | early | 82 | 1020 | 149 | 9 | 12 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 0 | 0 | 0 | 0 |
| prep | 29 | 1h | 229 | 857 | 105 | 27 | 10 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 0 |
| prep | 29 | early | 90 | 996 | 147 | 30 | 19 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| safe | guards | 1h | 2818 | 3752 | 249 | 103 | 48 | 13 | 8 | 8 | 7 | 7 | 7 | 6 | 6 | 7 | 0 | 0 |
| safe | guards | early | 1053 | 5517 | 1272 | 408 | 438 | 254 | 233 | 233 | 226 | 226 | 225 | 131 | 130 | 205 | 18 | 47 |
| safe | 6 | 1h | 414 | 1775 | 580 | 134 | 406 | 4 | 3 | 3 | 3 | 3 | 3 | 1 | 1 | 0 | 2 | 0 |
| safe | 6 | early | 145 | 2045 | 691 | 154 | 617 | 16 | 9 | 9 | 9 | 9 | 9 | 6 | 4 | 1 | 8 | 0 |
| safe | 28 | 1h | 253 | 834 | 80 | 13 | 6 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 0 |
| safe | 28 | early | 74 | 1013 | 122 | 18 | 16 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 0 | 0 | 0 | 0 |
| safe | 29 | 1h | 228 | 873 | 77 | 39 | 8 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| safe | 29 | early | 110 | 991 | 120 | 53 | 22 | 4 | 4 | 4 | 4 | 4 | 4 | 3 | 3 | 2 | 1 | 0 |

At-risk menus without a stock offer. Signals overlap. Anchor limits action. NoShop indicates no candidate merchant scanned and no retail quote examined. Route includes missing or overlong walks. Cash and Shelf record insufficient personal money or stock below the bulk threshold at any examined retail quote. Quota flags a full economic bucket or menu, not proof that another offer would have qualified. Unknown means no linked market observation. These are decision counts, not shifts. Peer and consignment constraints may also apply.

| Arm | Role | Window | None | Anchor | NoShop | Route | Cash | Shelf | Quota | Unknown |
|---|---|---|---|---|---|---|---|---|---|---|
| control | guards | 1h | 31 | 0 | 0 | 0 | 0 | 1 | 0 | 17 |
| control | guards | early | 408 | 0 | 0 | 0 | 0 | 6 | 0 | 70 |
| control | 6 | 1h | 846 | 0 | 0 | 0 | 50 | 0 | 0 | 128 |
| control | 6 | early | 3102 | 0 | 0 | 0 | 219 | 3 | 0 | 530 |
| control | 28 | 1h | 6 | 0 | 0 | 0 | 1 | 0 | 0 | 0 |
| control | 28 | early | 29 | 0 | 0 | 0 | 3 | 1 | 0 | 0 |
| control | 29 | 1h | 16 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| control | 29 | early | 54 | 0 | 0 | 0 | 4 | 0 | 0 | 0 |
| prep | guards | 1h | 31 | 0 | 0 | 0 | 0 | 0 | 0 | 12 |
| prep | guards | early | 372 | 0 | 0 | 0 | 0 | 2 | 0 | 48 |
| prep | 6 | 1h | 688 | 0 | 0 | 0 | 40 | 1 | 0 | 129 |
| prep | 6 | early | 2572 | 0 | 0 | 0 | 189 | 2 | 0 | 435 |
| prep | 28 | 1h | 7 | 0 | 0 | 0 | 1 | 1 | 0 | 0 |
| prep | 28 | early | 42 | 0 | 0 | 0 | 8 | 3 | 0 | 0 |
| prep | 29 | 1h | 12 | 0 | 0 | 0 | 1 | 0 | 0 | 0 |
| prep | 29 | early | 53 | 0 | 0 | 0 | 7 | 1 | 0 | 1 |
| safe | guards | 1h | 79 | 0 | 0 | 0 | 0 | 0 | 0 | 15 |
| safe | guards | early | 524 | 0 | 0 | 0 | 0 | 4 | 0 | 56 |
| safe | 6 | 1h | 879 | 0 | 0 | 0 | 51 | 0 | 0 | 163 |
| safe | 6 | early | 3200 | 0 | 0 | 0 | 193 | 0 | 0 | 541 |
| safe | 28 | 1h | 7 | 0 | 0 | 0 | 2 | 0 | 0 | 0 |
| safe | 28 | early | 36 | 0 | 0 | 0 | 1 | 1 | 0 | 2 |
| safe | 29 | 1h | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| safe | 29 | early | 53 | 0 | 0 | 0 | 7 | 0 | 0 | 1 |

At-risk decisions by source. Offer counts a source once per decision. Arrive means a settlement check with the selected seller. Settled includes barter and late acquisitions. Before restricts settlement to the interval before the shift. Omit sources without any eligible offer.

| Arm | Role | Window | Source | Offer | Choose | Arrive | Settled | Before |
|---|---|---|---|---|---|---|---|---|
| control | guards | 1h | shop | 2 | 1 | 1 | 1 | 1 |
| control | guards | 1h | peer | 10 | 4 | 4 | 4 | 4 |
| control | guards | early | shop | 83 | 53 | 53 | 44 | 44 |
| control | guards | early | peer | 269 | 147 | 147 | 132 | 132 |
| control | guards | early | consigned | 17 | 7 | 7 | 5 | 5 |
| control | 6 | 1h | peer | 4 | 3 | 3 | 3 | 3 |
| control | 6 | early | peer | 17 | 10 | 10 | 10 | 10 |
| control | 28 | early | peer | 1 | 1 | 1 | 1 | 1 |
| control | 29 | 1h | peer | 1 | 0 | 0 | 0 | 0 |
| control | 29 | early | shop | 1 | 1 | 1 | 1 | 1 |
| control | 29 | early | peer | 2 | 0 | 0 | 0 | 0 |
| prep | guards | 1h | shop | 2 | 2 | 2 | 1 | 1 |
| prep | guards | 1h | peer | 9 | 7 | 7 | 5 | 5 |
| prep | guards | early | shop | 63 | 53 | 53 | 47 | 47 |
| prep | guards | early | peer | 179 | 157 | 157 | 150 | 150 |
| prep | guards | early | consigned | 9 | 7 | 7 | 5 | 5 |
| prep | 6 | early | peer | 10 | 10 | 10 | 9 | 9 |
| prep | 28 | early | peer | 1 | 1 | 1 | 1 | 1 |
| prep | 29 | 1h | peer | 1 | 1 | 1 | 1 | 1 |
| safe | guards | 1h | shop | 1 | 0 | 0 | 0 | 0 |
| safe | guards | 1h | peer | 12 | 6 | 6 | 6 | 6 |
| safe | guards | 1h | consigned | 2 | 2 | 2 | 1 | 1 |
| safe | guards | early | shop | 86 | 57 | 57 | 50 | 50 |
| safe | guards | early | peer | 261 | 179 | 179 | 167 | 167 |
| safe | guards | early | consigned | 15 | 10 | 10 | 9 | 9 |
| safe | 6 | 1h | peer | 4 | 3 | 3 | 3 | 3 |
| safe | 6 | early | peer | 21 | 9 | 9 | 9 | 9 |
| safe | 28 | 1h | peer | 1 | 1 | 1 | 1 | 1 |
| safe | 28 | early | peer | 2 | 2 | 2 | 1 | 1 |
| safe | 29 | 1h | peer | 1 | 0 | 0 | 0 | 0 |
| safe | 29 | early | shop | 1 | 1 | 1 | 1 | 1 |
| safe | 29 | early | peer | 4 | 3 | 3 | 3 | 3 |

### Duty and food access

Six assigned villages. Coverage is guard group hours and attendance counts demanded posts. Clerk service shows staffed hours and the subset with food. Bulk counts take-home portions and failures count rejected meal settlements at 6. Free has no designated counter or guard groups.

| Arm | Covered/required | Attended/demand | 6 | 28 | 29 | Meals | Bulk | Failures |
|---|---|---|---|---|---|---|---|---|
| control | 43889.92 / 52560.0 | 43889.92 / 52560.0 | 4055.33 / 3782.17 | 3469.08 / 3076.33 | 3197.0 / 2828.67 | 4298 | 3102 | 73 |
| prep | 42455.33 / 52560.0 | 42455.33 / 52560.0 | 4780.67 / 4576.75 | 3420.25 / 3080.33 | 3203.92 / 2886.67 | 4567 | 3682 | 43 |
| safe | 43586.42 / 52560.0 | 43586.42 / 52560.0 | 4094.58 / 3869.42 | 3345.33 / 3065.92 | 3263.0 / 2980.17 | 4304 | 3032 | 65 |

As in #3291, late and absent use complete windows with two hours on both sides. Delay totals late appearances in hours. First stationary routine presence at the post or near the counter measures arrival, not a sale. Other columns use all five-minute marks including partial windows. On and off show critical hunger hours. Own and none split out critical hours on duty with personal food or without either a personal or household portion. Sleep counts hours asleep during duty.

| Arm | Group | Shifts | Late | Absent | Delay | On/off | Own/none | Sleep |
|---|---|---|---|---|---|---|---|---|
| control | guards | 6564 | 4192 | 878 | 1297.5 | 20.08 / 108.67 | 0.75 / 19.33 | 33.67 |
| control | 6 | 2184 | 1707 | 477 | 6646.33 | 3.5 / 1.42 | 3.0 / 0.08 | 7264.67 |
| control | 28 | 1100 | 1067 | 33 | 653.33 | 2.5 / 19.83 | 2.25 / 0.0 | 389.33 |
| control | 29 | 1087 | 1024 | 63 | 687.08 | 8.92 / 39.42 | 4.17 / 4.75 | 548.92 |
| prep | guards | 6564 | 4070 | 1064 | 1270.42 | 33.33 / 100.5 | 0.58 / 32.75 | 34.0 |
| prep | 6 | 2184 | 1661 | 523 | 5496.5 | 3.08 / 2.33 | 3.08 / 0.0 | 6987.83 |
| prep | 28 | 1102 | 1054 | 48 | 646.75 | 7.58 / 4.75 | 7.58 / 0.0 | 422.42 |
| prep | 29 | 1086 | 1042 | 44 | 783.83 | 9.0 / 78.58 | 7.17 / 1.33 | 522.0 |
| safe | guards | 6564 | 4224 | 918 | 1304.08 | 59.33 / 167.33 | 0.08 / 59.25 | 35.75 |
| safe | 6 | 2184 | 1633 | 551 | 6317.17 | 5.33 / 7.75 | 0.67 / 4.17 | 7282.0 |
| safe | 28 | 1087 | 1035 | 52 | 632.75 | 1.5 / 18.17 | 1.25 / 0.0 | 455.08 |
| safe | 29 | 1101 | 1039 | 62 | 681.25 | 7.75 / 62.33 | 6.75 / 1.0 | 524.67 |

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
| assigned | prep | guards | 18 | 133.83 | 11 | 0 | 0 | 0 | 0.0 | 45274.0 | 55618.0 | 161313 | 12603 | 1048 | 9 |
| assigned | prep | 6 | 6 | 5.42 | 3 | 0 | 0 | 0 | 0.0 | 14767.17 | 9301.5 | 0 | 60029 | 0 | 0 |
| assigned | prep | 28 | 6 | 12.33 | 3 | 0 | 1 | 1 | 2.5 | 14788.17 | 4870.58 | 20821 | 10659 | 471 | 4 |
| assigned | prep | 29 | 6 | 87.58 | 4 | 0 | 2 | 1 | 1.9 | 15520.92 | 5496.75 | 19462 | 12036 | 359 | 3 |
| assigned | prep | Any | 157 | 3397.08 | 78 | 1 | 586 | 22 | 954.7 | 398821.17 | 287302.75 | 183769 | 677348 | 8228 | 66 |
| assigned | prep | Half+ | 15 | 589.42 | 7 | 0 | 43 | 1 | 65.1 | 38463.33 | 22224.5 | 8940 | 211984 | 1406 | 5 |
| assigned | prep | Partnered | 180 | 3641.08 | 90 | 1 | 780 | 28 | 1385.7 | 455737.5 | 347934.25 | 201673 | 816660 | 8249 | 66 |
| assigned | safe | guards | 18 | 226.67 | 8 | 0 | 0 | 0 | 0.0 | 45271.5 | 55670.92 | 161261 | 12602 | 810 | 7 |
| assigned | safe | 6 | 6 | 13.08 | 2 | 0 | 32 | 1 | 14.8 | 14774.42 | 10495.08 | 0 | 58537 | 0 | 0 |
| assigned | safe | 28 | 6 | 19.67 | 2 | 0 | 3 | 1 | 3.4 | 14801.08 | 4928.92 | 20357 | 10283 | 444 | 2 |
| assigned | safe | 29 | 6 | 70.08 | 3 | 0 | 0 | 0 | 0.7 | 15478.58 | 5373.33 | 19819 | 11821 | 315 | 4 |
| assigned | safe | Any | 157 | 2872.5 | 68 | 0 | 574 | 20 | 943.6 | 398955.08 | 285494.17 | 183667 | 687403 | 7320 | 65 |
| assigned | safe | Half+ | 15 | 410.33 | 5 | 0 | 42 | 2 | 67.5 | 38450.33 | 22190.17 | 8969 | 217997 | 1349 | 7 |
| assigned | safe | Partnered | 180 | 3220.67 | 80 | 0 | 884 | 26 | 1389.3 | 455871.5 | 347850.75 | 201514 | 823629 | 7336 | 65 |
| free | control | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | control | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | control | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | control | Partnered | 180 | 20687.33 | 0 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |
| free | prep | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | prep | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | prep | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | prep | Partnered | 180 | 20687.33 | 0 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |
| free | safe | 73/19 | 1 | 96.25 | 0 | 1 | 204 | 0 | 34.0 | 2435.67 | 878.25 | 0 | 10528 | 0 | 0 |
| free | safe | 73/20 | 1 | 74.67 | 0 | 0 | 0 | 0 | 0.0 | 2622.92 | 2043.75 | 0 | 2810 | 0 | 0 |
| free | safe | 101/27 | 1 | 493.17 | 0 | 7 | 288 | 0 | 112.8 | 2628.83 | 841.58 | 0 | 10801 | 0 | 0 |
| free | safe | Partnered | 180 | 20687.33 | 0 | 68 | 26421 | 12 | 6002.5 | 458323.5 | 289797.33 | 94 | 371769 | 0 | 0 |

Distinct pairs at control closes. Opposed counts one partner gaining and one losing on annual hunger. Show the largest individual loss among opposed pairs when available, shared closes in both arms and both hunger changes in hours. Residents can change partners.

| Layout | Arm | Pairs | Opposed | Seed/slots | Closes | First | Second |
|---|---|---|---|---|---|---|---|
| assigned | prep | 165 | 67 | 73/23+26 | 365 / 9 | -29.33 | 135.83 |
| free | prep | 243 | 0 | 103/28+29 | 9 / 9 | 0.0 | 0.0 |
| assigned | safe | 165 | 58 | 73/3+24 | 59 / 51 | 70.67 | -0.92 |
| free | safe | 243 | 0 | 103/28+29 | 9 / 9 | 0.0 | 0.0 |

### Resident recovery

H means at least 365 critical hours, D at least seven consecutive depleted closes. Chronic counts seven consecutive days with new unmet expenditure. Clear requires seven clear closes after onset. Median days to that first recovery exclude censored cases. Gap is hours between intakes or at a boundary. Loss sums individual declines against control.

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | all | 0 | 0 | 9 | 14 | 1011 | 197 | 2 | 31 / 32 | 9.0 | 30.69 @ 101/21 | 0 | 0 |
| assigned | prep | all | 0 | 0 | 9 | 15 | 780 | 33 | 3 | 37 / 37 | 7.0 | 33.44 @ 101/27 | 816 | 44406 |
| assigned | safe | all | 0 | 0 | 7 | 15 | 884 | 33 | 4 | 33 / 33 | 7.0 | 38.66 @ 41/24 | 951 | 30916 |
| free | control | all | 1 | 2 | 137 | 87 | 26421 | 342 | 121 | 87 / 139 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | prep | all | 1 | 2 | 137 | 87 | 26421 | 342 | 121 | 87 / 139 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | safe | all | 1 | 2 | 137 | 87 | 26421 | 342 | 121 | 87 / 139 | 30.0 | 61.22 @ 1/19 | 0 | 0 |

| Layout | Arm | Seed | H+D | H-only | D-only | Chronic | Days | Longest | End | Clear/ever | Median | Gap@slot | Pay-loss | Sales-loss |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | control | 1 | 0 | 0 | 1 | 4 | 359 | 197 | 1 | 7 / 7 | 9.0 | 21.85 @ 1/24 | 0 | 0 |
| assigned | control | 41 | 0 | 0 | 2 | 3 | 139 | 13 | 0 | 4 / 4 | 13.5 | 24.68 @ 41/11 | 0 | 0 |
| assigned | control | 73 | 0 | 0 | 2 | 1 | 97 | 9 | 0 | 6 / 6 | 8.5 | 25.44 @ 73/13 | 0 | 0 |
| assigned | control | 101 | 0 | 0 | 2 | 1 | 103 | 10 | 0 | 4 / 5 | 8.0 | 30.69 @ 101/21 | 0 | 0 |
| assigned | control | 102 | 0 | 0 | 1 | 2 | 186 | 45 | 0 | 3 / 3 | 12.0 | 25.17 @ 102/22 | 0 | 0 |
| assigned | control | 103 | 0 | 0 | 1 | 3 | 127 | 28 | 1 | 7 / 7 | 8.0 | 27.08 @ 103/24 | 0 | 0 |
| assigned | prep | 1 | 0 | 0 | 2 | 3 | 116 | 25 | 0 | 7 / 7 | 7.0 | 25.66 @ 1/24 | 220 | 9332 |
| assigned | prep | 41 | 0 | 0 | 3 | 2 | 278 | 33 | 2 | 7 / 7 | 7.0 | 29.58 @ 41/26 | 260 | 4846 |
| assigned | prep | 73 | 0 | 0 | 2 | 3 | 115 | 21 | 1 | 5 / 5 | 13.0 | 31.07 @ 73/27 | 138 | 9970 |
| assigned | prep | 101 | 0 | 0 | 1 | 1 | 58 | 14 | 0 | 3 / 3 | 7.0 | 33.44 @ 101/27 | 139 | 5525 |
| assigned | prep | 102 | 0 | 0 | 1 | 2 | 120 | 11 | 0 | 3 / 3 | 7.0 | 29.67 @ 102/20 | 23 | 3387 |
| assigned | prep | 103 | 0 | 0 | 0 | 4 | 93 | 6 | 0 | 12 / 12 | 7.0 | 31.17 @ 103/18 | 36 | 11346 |
| assigned | safe | 1 | 0 | 0 | 1 | 4 | 181 | 33 | 1 | 6 / 6 | 7.5 | 26.12 @ 1/24 | 275 | 7313 |
| assigned | safe | 41 | 0 | 0 | 3 | 1 | 242 | 31 | 0 | 6 / 6 | 7.0 | 38.66 @ 41/24 | 519 | 4157 |
| assigned | safe | 73 | 0 | 0 | 1 | 3 | 114 | 25 | 0 | 7 / 7 | 7.0 | 36.38 @ 73/18 | 40 | 12861 |
| assigned | safe | 101 | 0 | 0 | 0 | 2 | 62 | 6 | 1 | 3 / 3 | 8.0 | 30.77 @ 101/24 | 110 | 4721 |
| assigned | safe | 102 | 0 | 0 | 1 | 2 | 158 | 15 | 1 | 4 / 4 | 9.5 | 19.14 @ 102/20 | 7 | 1864 |
| assigned | safe | 103 | 0 | 0 | 1 | 3 | 127 | 28 | 1 | 7 / 7 | 8.0 | 27.08 @ 103/24 | 0 | 0 |
| free | control | 1 | 0 | 0 | 27 | 20 | 4166 | 327 | 24 | 11 / 27 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | control | 41 | 0 | 0 | 26 | 20 | 6765 | 325 | 24 | 13 / 26 | 39.0 | 37.13 @ 41/28 | 0 | 0 |
| free | control | 73 | 0 | 0 | 17 | 12 | 3611 | 326 | 16 | 14 / 17 | 28.5 | 38.63 @ 73/14 | 0 | 0 |
| free | control | 101 | 1 | 2 | 20 | 9 | 2343 | 231 | 22 | 15 / 22 | 32.0 | 43.01 @ 101/26 | 0 | 0 |
| free | control | 102 | 0 | 0 | 20 | 7 | 3030 | 328 | 10 | 18 / 20 | 26.0 | 43.55 @ 102/27 | 0 | 0 |
| free | control | 103 | 0 | 0 | 27 | 19 | 6506 | 342 | 25 | 16 / 27 | 36.5 | 44.01 @ 103/24 | 0 | 0 |
| free | prep | 1 | 0 | 0 | 27 | 20 | 4166 | 327 | 24 | 11 / 27 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | prep | 41 | 0 | 0 | 26 | 20 | 6765 | 325 | 24 | 13 / 26 | 39.0 | 37.13 @ 41/28 | 0 | 0 |
| free | prep | 73 | 0 | 0 | 17 | 12 | 3611 | 326 | 16 | 14 / 17 | 28.5 | 38.63 @ 73/14 | 0 | 0 |
| free | prep | 101 | 1 | 2 | 20 | 9 | 2343 | 231 | 22 | 15 / 22 | 32.0 | 43.01 @ 101/26 | 0 | 0 |
| free | prep | 102 | 0 | 0 | 20 | 7 | 3030 | 328 | 10 | 18 / 20 | 26.0 | 43.55 @ 102/27 | 0 | 0 |
| free | prep | 103 | 0 | 0 | 27 | 19 | 6506 | 342 | 25 | 16 / 27 | 36.5 | 44.01 @ 103/24 | 0 | 0 |
| free | safe | 1 | 0 | 0 | 27 | 20 | 4166 | 327 | 24 | 11 / 27 | 30.0 | 61.22 @ 1/19 | 0 | 0 |
| free | safe | 41 | 0 | 0 | 26 | 20 | 6765 | 325 | 24 | 13 / 26 | 39.0 | 37.13 @ 41/28 | 0 | 0 |
| free | safe | 73 | 0 | 0 | 17 | 12 | 3611 | 326 | 16 | 14 / 17 | 28.5 | 38.63 @ 73/14 | 0 | 0 |
| free | safe | 101 | 1 | 2 | 20 | 9 | 2343 | 231 | 22 | 15 / 22 | 32.0 | 43.01 @ 101/26 | 0 | 0 |
| free | safe | 102 | 0 | 0 | 20 | 7 | 3030 | 328 | 10 | 18 / 20 | 26.0 | 43.55 @ 102/27 | 0 | 0 |
| free | safe | 103 | 0 | 0 | 27 | 19 | 6506 | 342 | 25 | 16 / 27 | 36.5 | 44.01 @ 103/24 | 0 | 0 |

### Annual accounts for prep

State is control. Work is prep.

All 24 village-years reconciled food, energy, transfers and weekly wallets. Jobs count private contracts. Repeat counts workers completing at least two. Missed sums unpaid shift and work amounts.

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 9.58 / 197.17 / 3018.58 | 0 | 259689 | 192991 | 65046 | 835411 | 347578 | 13 | 13 | 2 | 91 | 0 | 201728 | 0 |
| assigned | work | 5.33 / 245.08 / 3641.08 | 2 | 261809 | 192057 | 68067 | 816660 | 347934 | 13 | 13 | 2 | 91 | 0 | 201582 | 0 |
| free | state | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | work | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |

Critical person-hours for other needs.

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | state | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | work | 47721.92 | 1211.25 | 110.0 | 293.92 | 37.0 | 0.0 | 0.0 |
| free | state | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | work | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |

Ever counts slots with positive depletion at a close. Days sum such closes. Long requires seven in a row. DailyLong also requires intake every day. End is positive on day 365. Stable ends with at least seven clear closes after depletion. Overlap requires positive depletion and poor_7d together. From the next day, count any ration or base-price funds, a return to zero, one or two completed private jobs. Escape requires clear and nonpoor for the final seven days after overlap. PaidEscape additionally completed a later contract. Unmet is in kcal.

| Layout | Arm | Ever | Days | Long | DailyLong | End | Stable | Overlap | Access | Return | DoneAfter | TwiceAfter | Escape | PaidEscape | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 32 | 1011 | 9 | 9 | 2 | 22 | 9 | 9 | 9 | 0 | 0 | 5 | 0 | 1353777 |
| assigned | work | 37 | 780 | 9 | 9 | 3 | 28 | 8 | 8 | 8 | 0 | 0 | 4 | 0 | 1385658 |
| free | state | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |
| free | work | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |

Matched residents. Count worsening and improving hunger, entrants and exits at 365 critical hours, increases of 365 hours, long spells, ending depleted and repeat work.

| Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 90 | 79 | 0 | 0 | 0 | 3 | 3 | 3 | 2 | 0 | 0 |
| free | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

Matched cohorts fixed by whether poor_7d ever triggered in state. Pay includes work, shifts and private coin wages. Sales sum shop, goods and peer receipts.

| Layout | Cohort | N | Arm | Days | Long | End | Poor-days | Hunger-h | Work-h | Pay | Sales | Meals | Jobs | Repeat |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | poor in state | 92 | state | 537 | 5 | 1 | 3045 | 2460.58 | 153491.83 | 10323 | 339382 | 11479 | 7 | 1 |
| assigned | poor in state | 92 | work | 352 | 5 | 2 | 3208 | 3120.25 | 153555.0 | 10218 | 333359 | 11414 | 7 | 1 |
| assigned | others | 88 | state | 474 | 4 | 1 | 0 | 558.0 | 194086.0 | 191496 | 496029 | 11735 | 6 | 1 |
| assigned | others | 88 | work | 428 | 4 | 1 | 47 | 520.83 | 194379.25 | 191455 | 483301 | 11196 | 6 | 1 |
| free | poor in state | 177 | state | 25529 | 135 | 118 | 23876 | 20680.25 | 287447.17 | 94 | 350525 | 6352 | 15 | 5 |
| free | poor in state | 177 | work | 25529 | 135 | 118 | 23876 | 20680.25 | 287447.17 | 94 | 350525 | 6352 | 15 | 5 |
| free | others | 3 | state | 892 | 3 | 3 | 0 | 7.08 | 2350.17 | 0 | 21244 | 87 | 0 | 0 |
| free | others | 3 | work | 892 | 3 | 3 | 0 | 7.08 | 2350.17 | 0 | 21244 | 87 | 0 | 0 |

Largest annual increases and watch case. State / work.

| Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | hunger | 73/26 | 63.58 / 199.42 | 0 / 0 | 0 / 0 | 73 / 64 | 1522.75 / 1460.83 | 0 / 0 | 2931 / 2062 | 86 / 65 | 1127.98 / 1043.0 | 0.0 / 0.0 |
| assigned | days | 41/0 | 0.08 / 15.92 | 30 / 128 | 2 / 33 | 0 / 0 | 3278.42 / 3605.67 | 0 / 0 | 6784 / 5543 | 174 / 141 | 1156.0 / 1202.54 | 87096.2 / 101101.97 |
| assigned | unmet | 41/4 | 27.08 / 113.58 | 24 / 77 | 8 / 12 | 6 / 41 | 3464.58 / 3541.67 | 0 / 0 | 3519 / 2310 | 83 / 39 | 1251.48 / 1245.77 | 24905.52 / 51240.95 |
| assigned | watch | 103/28 | 3.75 / 0.67 | 3 / 1 | 1 / 1 | 0 / 0 | 725.83 / 683.58 | 3463 / 3542 | 683 / 969 | 109 / 169 | 844.0 / 831.0 | 2816.77 / 2129.73 |
| free | hunger | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | days | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | unmet | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | watch | 103/28 | 26.25 / 26.25 | 337 / 337 | 337 / 337 | 171 / 171 | 1007.67 / 1007.67 | 0 / 0 | 338 / 338 | 52 / 52 | 866.0 / 866.0 | 122548.52 / 122548.52 |

Critical food hours and ever depleted at days 7 / 30 / 365. First marks the first changed daily world row.

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | state | 5.33 / 9.25 / 334.33 | 0 / 0 / 7 | 1 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 6.44 | 4403 | – | hunger |
| assigned | 1 | work | 1.25 / 24.08 / 406.25 | 0 / 0 / 7 | 2 | 0 | 4.79 | 0.651 | 57706 | 44422 | 11528 | 6.42 | 3905 | 2 | pass |
| assigned | 41 | state | 1.0 / 51.17 / 590.58 | 0 / 1 / 4 | 2 | 0 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 6.29 | 3373 | – | poverty |
| assigned | 41 | work | 1.0 / 51.17 / 633.5 | 0 / 1 / 7 | 3 | 2 | 6.37 | 0.706 | 58077 | 42297 | 10173 | 6.37 | 3556 | 51 | poverty |
| assigned | 73 | state | 0.33 / 84.17 / 620.08 | 0 / 1 / 6 | 2 | 0 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 6.38 | 4015 | – | poverty |
| assigned | 73 | work | 0.67 / 37.5 / 675.5 | 0 / 1 / 5 | 2 | 1 | 5.81 | 0.702 | 57979 | 42855 | 10852 | 6.33 | 3838 | 3 | poverty hunger |
| assigned | 101 | state | 2.58 / 23.5 / 746.75 | 0 / 1 / 5 | 2 | 0 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 6.11 | 4216 | – | hunger |
| assigned | 101 | work | 2.08 / 78.17 / 746.5 | 0 / 1 / 3 | 1 | 0 | 5.46 | 0.68 | 58449 | 45213 | 12600 | 6.09 | 4283 | 6 | poverty |
| assigned | 102 | state | 0.0 / 5.75 / 322.17 | 0 / 1 / 3 | 1 | 0 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 6.52 | 4099 | – | hunger |
| assigned | 102 | work | 0.0 / 26.17 / 342.33 | 0 / 1 / 3 | 1 | 0 | 2.83 | 0.644 | 57659 | 42812 | 10421 | 6.53 | 3915 | 20 | pass |
| assigned | 103 | state | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | – | hunger |
| assigned | 103 | work | 0.33 / 28.0 / 837.0 | 0 / 0 / 12 | 0 | 0 | 4.46 | 0.639 | 58064 | 44210 | 12493 | 6.08 | 3113 | 9 | hunger |
| free | 1 | state | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | – | poverty hunger |
| free | 1 | work | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | – | poverty hunger |
| free | 41 | state | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | – | poverty inequality hunger |
| free | 41 | work | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | – | poverty inequality hunger |
| free | 73 | state | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | – | poverty inequality hunger |
| free | 73 | work | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | – | poverty inequality hunger |
| free | 101 | state | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | – | poverty hunger |
| free | 101 | work | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | – | poverty hunger |
| free | 102 | state | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | – | poverty inequality hunger |
| free | 102 | work | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | – | poverty inequality hunger |
| free | 103 | state | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | – | poverty inequality hunger |
| free | 103 | work | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | – | poverty inequality hunger |

All new long and severe cases or hunger increases of at least 365 hours.

| Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|
| assigned | 1/2 | 3 / 16 | 2 / 12 | 13.75 / 33.67 | 0 / 2 | 0 / 0 | 48 / 40 |
| assigned | 41/0 | 30 / 128 | 2 / 33 | 0.08 / 15.92 | 0 / 0 | 0 / 0 | 174 / 141 |
| assigned | 73/25 | 4 / 18 | 4 / 18 | 40.33 / 71.33 | 26 / 35 | 0 / 0 | 66 / 74 |

### Annual accounts for safe

State is control. Work is safe.

All 24 village-years reconciled food, energy, transfers and weekly wallets. Jobs count private contracts. Repeat counts workers completing at least two. Missed sums unpaid shift and work amounts.

| Layout | Arm | Hunger-7/30/365 | Pass | Gross | Eaten | Spoiled | Turnover | Work-h | Started | Done | Repeat | Private-coins | Private-food | Public-pay | Missed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 9.58 / 197.17 / 3018.58 | 0 | 259689 | 192991 | 65046 | 835411 | 347578 | 13 | 13 | 2 | 91 | 0 | 201728 | 0 |
| assigned | work | 6.33 / 227.75 / 3220.67 | 1 | 260818 | 192676 | 66471 | 823629 | 347851 | 13 | 13 | 2 | 91 | 0 | 201423 | 0 |
| free | state | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |
| free | work | 2.08 / 242.17 / 20687.33 | 0 | 244013 | 178319 | 65442 | 371769 | 289797 | 24 | 15 | 5 | 94 | 0 | 0 | 0 |

Critical person-hours for other needs.

| Layout | Arm | work | sleep | social | water | leisure | faith | safety |
|---|---|---|---|---|---|---|---|---|
| assigned | state | 46171.42 | 1168.42 | 173.67 | 286.58 | 30.83 | 0.08 | 0.0 |
| assigned | work | 47105.17 | 1232.08 | 132.42 | 286.83 | 43.08 | 0.0 | 0.0 |
| free | state | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |
| free | work | 44704.42 | 20.5 | 36.67 | 78.83 | 2.83 | 0.0 | 0.0 |

Ever counts slots with positive depletion at a close. Days sum such closes. Long requires seven in a row. DailyLong also requires intake every day. End is positive on day 365. Stable ends with at least seven clear closes after depletion. Overlap requires positive depletion and poor_7d together. From the next day, count any ration or base-price funds, a return to zero, one or two completed private jobs. Escape requires clear and nonpoor for the final seven days after overlap. PaidEscape additionally completed a later contract. Unmet is in kcal.

| Layout | Arm | Ever | Days | Long | DailyLong | End | Stable | Overlap | Access | Return | DoneAfter | TwiceAfter | Escape | PaidEscape | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | state | 32 | 1011 | 9 | 9 | 2 | 22 | 9 | 9 | 9 | 0 | 0 | 5 | 0 | 1353777 |
| assigned | work | 33 | 884 | 7 | 7 | 4 | 26 | 10 | 10 | 10 | 0 | 0 | 6 | 0 | 1389286 |
| free | state | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |
| free | work | 139 | 26421 | 138 | 106 | 121 | 12 | 135 | 135 | 108 | 1 | 0 | 7 | 0 | 6002486 |

Matched residents. Count worsening and improving hunger, entrants and exits at 365 critical hours, increases of 365 hours, long spells, ending depleted and repeat work.

| Layout | Worse | Better | Severe+ | Severe- | Large | Long+ | Long- | End+ | End- | Repeat+ | Repeat- |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 80 | 65 | 0 | 0 | 0 | 1 | 3 | 2 | 0 | 0 | 0 |
| free | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

Matched cohorts fixed by whether poor_7d ever triggered in state. Pay includes work, shifts and private coin wages. Sales sum shop, goods and peer receipts.

| Layout | Cohort | N | Arm | Days | Long | End | Poor-days | Hunger-h | Work-h | Pay | Sales | Meals | Jobs | Repeat |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | poor in state | 92 | state | 537 | 5 | 1 | 3045 | 2460.58 | 153491.83 | 10323 | 339382 | 11479 | 7 | 1 |
| assigned | poor in state | 92 | work | 476 | 4 | 1 | 3306 | 2697.83 | 153633.42 | 10165 | 335483 | 11273 | 7 | 1 |
| assigned | others | 88 | state | 474 | 4 | 1 | 0 | 558.0 | 194086.0 | 191496 | 496029 | 11735 | 6 | 1 |
| assigned | others | 88 | work | 408 | 3 | 3 | 16 | 522.83 | 194217.33 | 191349 | 488146 | 11397 | 6 | 1 |
| free | poor in state | 177 | state | 25529 | 135 | 118 | 23876 | 20680.25 | 287447.17 | 94 | 350525 | 6352 | 15 | 5 |
| free | poor in state | 177 | work | 25529 | 135 | 118 | 23876 | 20680.25 | 287447.17 | 94 | 350525 | 6352 | 15 | 5 |
| free | others | 3 | state | 892 | 3 | 3 | 0 | 7.08 | 2350.17 | 0 | 21244 | 87 | 0 | 0 |
| free | others | 3 | work | 892 | 3 | 3 | 0 | 7.08 | 2350.17 | 0 | 21244 | 87 | 0 | 0 |

Largest annual increases and watch case. State / work.

| Layout | By | Seed/slot | Hunger-h | Days | Longest | Poor-days | Work-h | Pay | Sales | Meals | Eaten | Unmet |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | hunger | 73/26 | 63.58 / 248.08 | 0 / 0 | 0 / 0 | 73 / 118 | 1522.75 / 1485.5 | 0 / 0 | 2931 / 1798 | 86 / 50 | 1127.98 / 1063.87 | 0.0 / 0.0 |
| assigned | days | 41/4 | 27.08 / 96.08 | 24 / 101 | 8 / 31 | 6 / 44 | 3464.58 / 3557.83 | 0 / 0 | 3519 / 2527 | 83 / 28 | 1251.48 / 1235.45 | 24905.52 / 58580.49 |
| assigned | unmet | 41/4 | 27.08 / 96.08 | 24 / 101 | 8 / 31 | 6 / 44 | 3464.58 / 3557.83 | 0 / 0 | 3519 / 2527 | 83 / 28 | 1251.48 / 1235.45 | 24905.52 / 58580.49 |
| assigned | watch | 103/28 | 3.75 / 3.75 | 3 / 3 | 1 / 1 | 0 / 0 | 725.83 / 725.83 | 3463 / 3463 | 683 / 683 | 109 / 109 | 844.0 / 844.0 | 2816.77 / 2816.77 |
| free | hunger | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | days | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | unmet | 1/0 | 59.92 / 59.92 | 101 / 101 | 101 / 101 | 81 / 81 | 2040.33 / 2040.33 | 0 / 0 | 3261 / 3261 | 82 / 82 | 1065.92 / 1065.92 | 20879.23 / 20879.23 |
| free | watch | 103/28 | 26.25 / 26.25 | 337 / 337 | 337 / 337 | 171 / 171 | 1007.67 / 1007.67 | 0 / 0 | 338 / 338 | 52 / 52 | 866.0 / 866.0 | 122548.52 / 122548.52 |

Critical food hours and ever depleted at days 7 / 30 / 365. First marks the first changed daily world row.

| Layout | Seed | Arm | Hunger-h | Ever | Long | End | Poor-% | Gini | Work-h | Gross | Spoiled | Price | Meals | First | Failed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | state | 5.33 / 9.25 / 334.33 | 0 / 0 / 7 | 1 | 1 | 3.99 | 0.67 | 57726 | 44147 | 11095 | 6.44 | 4403 | – | hunger |
| assigned | 1 | work | 2.58 / 27.25 / 372.08 | 0 / 0 / 6 | 1 | 1 | 4.74 | 0.666 | 57826 | 44203 | 11361 | 6.44 | 3967 | 2 | pass |
| assigned | 41 | state | 1.0 / 51.17 / 590.58 | 0 / 1 / 4 | 2 | 0 | 6.45 | 0.722 | 58086 | 42443 | 10285 | 6.29 | 3373 | – | poverty |
| assigned | 41 | work | 1.0 / 51.17 / 600.17 | 0 / 1 / 6 | 3 | 0 | 6.72 | 0.711 | 58030 | 42299 | 9911 | 6.31 | 3432 | 51 | poverty hunger |
| assigned | 73 | state | 0.33 / 84.17 / 620.08 | 0 / 1 / 6 | 2 | 0 | 5.7 | 0.713 | 57810 | 42387 | 9875 | 6.38 | 4015 | – | poverty |
| assigned | 73 | work | 0.33 / 84.17 / 997.42 | 0 / 1 / 7 | 1 | 0 | 7.06 | 0.712 | 58014 | 43269 | 11279 | 6.28 | 3708 | 75 | poverty hunger |
| assigned | 101 | state | 2.58 / 23.5 / 746.75 | 0 / 1 / 5 | 2 | 0 | 3.97 | 0.673 | 58370 | 44708 | 12213 | 6.11 | 4216 | – | hunger |
| assigned | 101 | work | 2.08 / 36.08 / 619.0 | 0 / 1 / 3 | 0 | 1 | 4.46 | 0.68 | 58503 | 45143 | 12315 | 6.11 | 4363 | 6 | hunger |
| assigned | 102 | state | 0.0 / 5.75 / 322.17 | 0 / 1 / 3 | 1 | 0 | 3.09 | 0.65 | 57665 | 42710 | 10439 | 6.52 | 4099 | – | hunger |
| assigned | 102 | work | 0.0 / 5.75 / 227.33 | 0 / 1 / 4 | 1 | 1 | 2.75 | 0.643 | 57556 | 42611 | 10466 | 6.53 | 4092 | 227 | hunger |
| assigned | 103 | state | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | – | hunger |
| assigned | 103 | work | 0.33 / 23.33 / 404.67 | 0 / 1 / 7 | 1 | 1 | 4.61 | 0.648 | 57921 | 43293 | 11139 | 6.17 | 3108 | – | hunger |
| free | 1 | state | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | – | poverty hunger |
| free | 1 | work | 0.17 / 20.25 / 3203.75 | 0 / 1 / 27 | 27 | 24 | 37.7 | 0.74 | 47956 | 41299 | 11378 | 6.56 | 1099 | – | poverty hunger |
| free | 41 | state | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | – | poverty inequality hunger |
| free | 41 | work | 0.08 / 140.17 / 2928.67 | 0 / 2 / 26 | 26 | 24 | 39.33 | 0.878 | 47591 | 40990 | 11672 | 6.7 | 1014 | – | poverty inequality hunger |
| free | 73 | state | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | – | poverty inequality hunger |
| free | 73 | work | 0.33 / 28.0 / 3080.08 | 0 / 1 / 17 | 17 | 16 | 31.53 | 0.79 | 48680 | 39514 | 9869 | 6.83 | 1086 | – | poverty inequality hunger |
| free | 101 | state | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | – | poverty hunger |
| free | 101 | work | 0.08 / 8.42 / 5371.67 | 0 / 0 / 22 | 21 | 22 | 39.21 | 0.697 | 48827 | 40253 | 9928 | 6.53 | 1112 | – | poverty hunger |
| free | 102 | state | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | – | poverty inequality hunger |
| free | 102 | work | 0.08 / 2.83 / 3604.75 | 0 / 1 / 20 | 20 | 10 | 32.74 | 0.759 | 48967 | 40474 | 10299 | 6.65 | 1093 | – | poverty inequality hunger |
| free | 103 | state | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | – | poverty inequality hunger |
| free | 103 | work | 1.33 / 42.5 / 2498.42 | 0 / 2 / 27 | 27 | 25 | 37.54 | 0.838 | 47776 | 41483 | 12296 | 6.61 | 1035 | – | poverty inequality hunger |

All new long and severe cases or hunger increases of at least 365 hours.

| Layout | Seed/slot | Days | Longest | Hunger-h | Poor-days | Pay | Meals |
|---|---|---|---|---|---|---|---|
| assigned | 41/0 | 30 / 45 | 2 / 10 | 0.08 / 0.58 | 0 / 0 | 0 / 0 | 174 / 161 |

### Seller availability

Match empty at-risk decisions without a stock offer to market menus by elapsed second and resident in recorded order. Missing market rows remain unclassified. Count matched menus and overlapping signals of closed, remote or hostile sellers, and menus with all scanned shops closed. A scanned seller need not be reachable or willing. These signals do not explain all refusals.

| Arm | Role | Window | Matched | Closed | Remote | Hostile | All closed |
|---|---|---|---|---|---|---|---|
| control | 28 | 1h | 6 | 2 | 6 | 0 | 0 |
| control | 28 | early | 29 | 17 | 22 | 0 | 3 |
| control | 29 | 1h | 16 | 8 | 15 | 0 | 1 |
| control | 29 | early | 54 | 38 | 37 | 0 | 15 |
| control | 6 | 1h | 718 | 250 | 350 | 68 | 250 |
| control | 6 | early | 2572 | 954 | 1224 | 175 | 954 |
| control | guards | 1h | 14 | 5 | 13 | 0 | 0 |
| control | guards | early | 338 | 244 | 219 | 11 | 96 |
| prep | 28 | 1h | 7 | 4 | 5 | 0 | 1 |
| prep | 28 | early | 42 | 29 | 28 | 0 | 4 |
| prep | 29 | 1h | 12 | 5 | 9 | 0 | 2 |
| prep | 29 | early | 52 | 24 | 46 | 0 | 3 |
| prep | 6 | 1h | 559 | 203 | 316 | 0 | 203 |
| prep | 6 | early | 2137 | 740 | 1208 | 0 | 740 |
| prep | guards | 1h | 19 | 15 | 14 | 0 | 3 |
| prep | guards | early | 324 | 239 | 234 | 6 | 80 |
| safe | 28 | 1h | 7 | 2 | 7 | 0 | 0 |
| safe | 28 | early | 34 | 26 | 28 | 0 | 3 |
| safe | 29 | 1h | 7 | 6 | 3 | 0 | 4 |
| safe | 29 | early | 52 | 25 | 44 | 0 | 6 |
| safe | 6 | 1h | 716 | 264 | 339 | 62 | 264 |
| safe | 6 | early | 2659 | 943 | 1361 | 162 | 943 |
| safe | guards | 1h | 64 | 43 | 41 | 22 | 10 |
| safe | guards | early | 468 | 318 | 290 | 105 | 93 |
