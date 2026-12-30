# Village employment and trade review (#3168)

## Decision for #3131

Keep the existing v9 research candidate at `acae275e3b9f`. No new
default follows from this review. Annual hunger fell by 5,055.58 hours
in assigned and 69,690.83 in free against #3149. No resident lost
365 additional hours against v1. None of the twelve current worlds
passed all annual gates. Leave independent worlds sealed and #2644
blocked pending #3131.

Use these two commands on the known worlds. Freeze the same rule sets
before independent validation. Both include cooking, solo harvesting
and nearby job comparisons. Assigned uses skilled field hours at bid,
shelf planning, seller 6 and daily rotating evening relief (29 and 28)
without aid. Free uses delivery, demand history and no civic seller.
Only the first command allows assigned weekly spot pickup without a
raw lot reserve and free port traders with payroll advances.

```sh
python3 scripts/society_village.py --runner "$DAY" --out current
python3 scripts/society_village.py --runner "$DAY" --out closed --profile experimental --export-policy closed
```

**Experience helps even without trade.** With the port closed, skilled
field shifts delivered 14 lots for 91 coins against 12 for 84 on fixed
shifts, saving 395.08 hunger hours. All private pay in assigned stopped
on day one. Daily renewal with rotation saved 1,256.33 hours against
a single relief clerk under closure. This combines renewal and priority.
With pickup, renewal alone saved 961.17 hours and rotation another
788.50. Daily incumbent priority and disabling cooking each rescued
the annual pass in assigned 103 but increased aggregate hunger.

**Employment remains intermittent.** Free had five starts after day
two when closed, nine under stock pickup, eleven with port requests
and 29 with financing. Only 15 financed-arm jobs finished. Seven starts
were by residents poor at the preceding close. No lesson was funded
in these profiles. In the controlled test below, renewing beats waiting
for an equal worker by nine coins with steady sales but loses four
with a limited buyer. Immediate equal replacement wins both. The
[employment research](society-employment.md) motivates distinguishing
search delay from skill. These villages provide no evidence for a
universal retention premium.

**Where to investigate next.** Turning off solo production increased
free hunger by 16,084 hours, yet 1/26, 73/19 and 101/27 each lost over
365 hours when it was enabled. For 1/26 purchases rose from 523 to 820
and poor days fell from 177 to 64 as hunger rose by 535.25 hours.
Demand history also helped overall but cost 101/23 another 469.08 hours
despite private pay rising from six to twelve coins. These comparisons
change the paths of entire markets. Keep the capabilities and check
whether sellers can eat from available stocks when their own needs
turn critical. Compare the same sellers' duty, household withdrawals
and affordable menus before changing wages or expanding orders.

## What changed for residents

**The improvement survives closure.** Both layouts beat v1 and reference
on hunger and persistent poverty with zero external receipts. Free looked
worse than v1 at day 30 and much better at year end. Assigned produced
less than v1 and spoiled fewer portions. Free sold more meals but still
lost more food to spoilage than v1. The free port reduced poverty against
closure while mean Gini rose from 0.777 to 0.789 and critical work need
rose by 1,557 hours. In assigned the 49 original net buyers spent 1,768
days below the persistent cash threshold against 713 in v1, even as
their combined hunger fell. Cash and food access can move apart.

**The lost pass is real.** Assigned 1 passed v1 with 40.08 opening
and 30.25 closing hours. Its annual total fell from 512.08 to 398.08,
but the closing month exceeded the opening month by 40.75 hours in v9.
Closure also failed this trend (19.92 to 70.75). Assigned 103 missed
by 1.75 hours. Assigned 73 improved its trend but failed poverty.
Every free world failed both poverty and hunger.

**First differences.** In assigned 1 the initial stock mask changed
from eight to four between v1 and v9. By day one close shift pay rose from 67 to 81 and job offers from three to ten. In free 1 at day one close,
v1 posted an order and locked 14 coins, v9 kept them liquid.
Against closed in seed 1 the first different world totals came on
day seven in both layouts. Assigned sold four lots for 18 coins and
lost two fewer cargo lots to spoilage. Free sold two for 19. These
are observed paths, insufficient to attribute a year of outcomes to
the initial sale.

**Watch list.** The weekly advance order reproduced the losses against
closure. Free 73/19 reached 1,302.25 hours (+403.92) and 101/27 reached
2,379.17 (+372.75). The third large loss was 1/18. Weekly spot instead
gave the two watched residents 683 and 1,472.33 hours, respectively.
The financed port improved both against closure, yet both remained
severe. Every urgent menu for both lacked a quoted meal, including
96 for 101/27 with funds at least equal to the base price. For that
resident purchased portions rose from 478 to 820 while household
withdrawals fell from 222 to 151. Counting income alone misses these
changes in access.

**Timing matters.** Across current worlds the last sale abroad fell
on days 238–280 in assigned and 238–315 in free. The weekly buyers spent
3,593 of the six buyers' combined 3,600 coins on goods, with two
purses exactly exhausted. Free gross sales reached 3,520. A last sale
does not by itself prove a zero balance. In free 101 the last private
payment was on day 322, after the last export on day 273.

**Who lost access.** Against v1, assigned 41/4 went from 14 to 271.42
hours. The resident worked 451.25 more hours but sold 315 lots instead
of 730, bought 560 portions instead of 1,069 and received no private
wages in either run. Day 320 added 8.58 hours and closed with zero
meal funds and no ration. In free the worst change against closure was
41/27 (+317.83 hours). Sales fell from 211 to 146 lots and purchases
from 432 to 297 portions. The entire day 246 passed in critical hunger,
with five coins and no ration at close. Free 41/18 crossed into severe
hunger (160.08 to 392.75 hours) while 46 others left it.

**Accounting.** All 12 current years matched the archived v9 output
byte for byte. Across the 174 world-years we checked the four inputs,
daily public and private money, household and escrow balances, food
and cargo flows, duty time, job events, resident pay and critical time.
Fixed shifts count one lot per complete shift. Only skilled shifts
log individual field lots. Treating the missing event as zero output
in a first analysis failed the cross-check. Recounting fixed output
from full shifts reconciled it without changing any simulation.
Current assigned and free ended with zero private escrow. The port
advanced 97 coins, recovered 58 by refund and 20 by offset, and lost
19. Gross sales plus that loss brought 3,539 new coins into free
villages. Counting advances again would inflate receipts.

### How long is a replacement worth waiting for?

Use the [#3166 order book](society-village.md#controlled-field-orders) with four hourly windows,
one worker and two lots requested per window at 12 coins net per sale.
Each cell gives employer profit / paid hours / lots sold. Reset the shop to
50 coins in each cell except the last. Equal replacements have the expert's
productivity at seven per hour. Search costs one initial vacancy where shown.
Only the lesson adds seven tuition, once. No prior training is charged.

| Staffing | Steady | Buyer limited to 48 | Stop after two windows | Shop starts with 8 |
|---|---:|---:|---:|---:|
| Renew at 9 | 60 / 4 / 8 | 30 / 2 / 4 | 30 / 2 / 4 | 0 / 0 / 0 |
| Equal now | 68 / 4 / 8 | 34 / 2 / 4 | 34 / 2 / 4 | 68 / 4 / 8 |
| Equal after one | 51 / 3 / 6 | 34 / 2 / 4 | 17 / 1 / 2 | 51 / 3 / 6 |
| Novice after one | 15 / 3 / 3 | 15 / 3 / 3 | 5 / 1 / 1 | 15 / 3 / 3 |
| Same with lesson | 8 / 3 / 3 | 8 / 3 / 3 | -2 / 1 / 1 | 0 / 0 / 0 |

A finite buyer restricts the next order to whole lots still affordable.
A missed sale leaves cash for a later window. With four funded lots the
delayed expert can catch up and avoid the renewal premium. When demand
stops after window two the same vacancy loses two sales permanently.
An eight-coin shop cannot start a nine-coin shift or fund wages plus tuition.
After the stop or exhaustion, no further shift earns a return.

This sensitivity uses the #3166 price and no spoilage, freight, advances
or merchant rotation. It is separate from village and port outcomes.
The lesson excludes the mentor's lost output. The replacement cost is
foregone margin during search, with no hiring fee. Paid hours measure
opportunities to earn a meal after travel, without proof of food access.

## Replay protocol

At `acae275e3b9f811efacafec93049c0dca6b8897a` use the
[day runner and village command](society-village.md#run-a-village).
Run strict Teacher with 30 residents for 365 days on 1, 41, 73, 101, 102
and 103. Use a fresh directory per row. Keep the four generated inputs
identical across arms for each seed and layout. Read cumulative results
at days 7, 30 and 365. The comparisons reconstruct rules with the same
engine so differences between builds cannot explain the results.

Before replay we expected less annual hunger than v1 and reference in
both layouts, some benefit from skill even without exports and a smaller
return to retention when buyers run out of money or stop ordering.
A reversal in a matched pair contradicts the corresponding prediction.
Stop promotion on accounting or replay failure. Review every new severe
case, loss of a pass and displacement to other needs before adoption.

| Arm | Arguments following the output directory | Read |
|---|---|---|
| reference | `--profile reference` | #3038 |
| baseline | `--profile experimental --delivery --counter off --demand-plan shelf --export-policy closed --local-offers first` | #3149 v1 |
| current | none | v9 |
| closed, spot-open, advance-open | `--profile experimental --export-policy ARM` | Both layouts |
| noCook, noSolo | `--profile experimental --hearth control` or `--profile experimental --pantry control` | Both |
| first | `--profile experimental --local-offers first` | Both |
| off, solo, relay, daily | `--profile experimental --counter ARM` | Assigned only |
| fixed, delivery | `--profile experimental --field-shift` or `--profile experimental --delivery` | Assigned only |
| noSkillClosed, relayClosed | Add `--export-policy closed` to fixed or relay | Assigned only |
| shelf | `--profile experimental --demand-plan shelf` | Free only |
| stock, port | `--profile experimental --export-policy port-stock` or `--profile experimental --export-policy port` | Free only |

Read ARM as the row's individual policy name. Compare off with solo for
the daytime seller, solo with relay for evening relief, relay with daily
for renewals and daily with current for priority. Rolling back an earlier
step removes dependent features. Compare delivery with fixed for paid
time and fixed with current for practice. In free, stock permits pickup,
port adds requests for labor and current finances them.

The [weekly buyer](society-village.md#advance-export-orders-3163)
has 600 coins per world under either open policy. Both protect two
personal portions. Only advance-open posts a binding order ahead of
pickup. The [port](society-village.md#visiting-port-traders) splits
the same initial budget across two traders and changes the terms.
An advance against payroll differs from advance notice. Closed prevents
all outside spending. No purse refills.

## Measurements

Use [score](../scripts/society_viability_sweep.py) on world rows and
[weekly cash](../scripts/society_weekly_cash.py) on the same folders.
Sum critical food seconds by resident before applying the 365-hour
threshold. A loss of 365 hours is a change, distinct from crossing that
threshold. A pass requires all annual gates including the opening versus
closing 30-day trend. Poor days sum the seven-day poverty flag.
Late starts and payments use separate event times from hour 48 onward
in private jobs. Public clerk duty is separate. Exports show gross sales.

### Village profile decisions

Each row names the merge into `main`. Accepted changes carry forward within the named layout until superseded. Experimental variants remain comparisons. Rejected means ruled out as a default on the stated evidence. Hunger changes are annual critical person-hours summed over six 30-resident villages per layout against that trial’s control. Severe hunger means at least 365 hours for one resident. Adoption here concerns development worlds only. Independent validation remains under #3131.

| Issue or trial | PR · merge SHA | Decision | Evidence and scope |
|---|---|---|---|
| #3149, #3126, #3127 | #3151 · `41fb7c14511a` | Accepted v1 | Both layouts add cooking and solo production to #3038. Severe cases fell from 25 to 3 in assigned and 180 to 147 in free. |
| #3128 | #3154 · `a8d93ee27f06` | Experimental | Fixed field hours generated no pay after day two. Eight free residents lost at least 365 hours each. |
| #3129 | #3158 · `c6d8f21e854d` | Experimental | Two-meal cash, food and mixed wages gave no consistent immediate relief. The separate surplus pickup left three free residents at least 365 hours worse off. |
| #3130 trial | #3170 · `02ae04d78d09` | Experimental at merge | Evening relief improved access, but no counter variant passed the annual gates. The later adoption review separated those gates from lab progress. |
| #3130 reassessment | #3190 · `588d508cff9d` | Accepted v2 | Assigned added a paid evening clerk without checkout aid, saving 2,773.17 hours and 421 poor days. Free had no designated seller. |
| #3161 | #3199 · `e72006b11948` | Accepted v3 | Assigned skilled field hours at the posted bid saved 385.75 hours and removed the last severe case. Free retained delivery after seven losses of at least 365 hours. |
| #3162 | #3216 · `17648896093e` | Accepted v4 | Free adopted demand history, saving 46,438.67 hours. Assigned kept shelf-based purchasing because history added 130.92 hours and one severe case. |
| #3163 | #3220 · `eb92e937ca3e` | Accepted v5 | Assigned allowed weekly pickup of the last available lot, saving 147 hours and 533 poor days. Free kept exports closed after large individual losses. |
| #3164 | #3237 · `bb34de3f52e9` | Accepted v6 | Assigned daily clerk renewals saved 961.17 hours. Weekly terms left 250 unpaid clerk-weeks against 147 with daily terms. |
| #3165 | #3239 · `fe52a3f16598` | Experimental | No funded field lesson occurred. Controlled training earned five extra coins only if both extra portions sold. |
| #3166 | #3248 · `50dcc806361b` | Accepted v7 | Assigned offered the daily shift to the alternate first. Hunger fell 788.50 hours and unpaid clerk-weeks reached zero. Seed 103 lost its pass by 1.75 hours on the closing-month trend. |
| #3167 | #3254 · `510f4b6b76ec` | Accepted v8 | Both layouts allow nearby offer comparison. It removed six conflicting duty offers without changing pay or hunger. |
| #3167 wider notices | #3254 · `510f4b6b76ec` | Rejected | Wider reach added three severe cases in free 102. Two residents lost over 365 hours. Counterbids gave no measured wage gain. |
| Port pickup without advances | #3261 · `acae275e3b9f` | Experimental | Of 47 direct port hiring requests, 46 lacked funds. Assigned hunger rose by 272.25 hours. Both free variants introduced two severe cases. |
| Port payroll advances | #3261 · `acae275e3b9f` | Accepted v9 | Free adopted financed orders. Severe cases fell from 81 to 36 against v8, with one new case. Advances saved 755.17 hours beyond pickup alone. Assigned retained v8 because financing added 575.17 hours against v8. |

## Annual comparison and early hunger

| Layout | Arm | Hunger h at 7 / 30 / 365 | Severe | Poor days | Late starts | Late pay | Exports (coins) | Passes |
|---|---|---|---|---|---|---|---|---|
| assigned | reference | 4.08 / 1282.83 / 39049.58 | 25 | 5874 | 0 | 0 | 0 | 0 |
| assigned | baseline | 8.17 / 484.17 / 8634.17 | 3 | 5350 | 0 | 0 | 0 | 1 |
| assigned | closed | 7.67 / 178.67 / 4218.92 | 0 | 3557 | 0 | 0 | 0 | 0 |
| assigned | spot-open | 7.67 / 185.67 / 3578.58 | 0 | 3602 | 0 | 0 | 3593 | 0 |
| assigned | advance-open | 7.67 / 287.08 / 4134.00 | 1 | 3756 | 0 | 0 | 1358 | 0 |
| assigned | current | 7.67 / 185.67 / 3578.58 | 0 | 3602 | 0 | 0 | 3593 | 0 |
| assigned | noCook | 7.67 / 304.83 / 4890.92 | 2 | 3610 | 0 | 0 | 3585 | 1 |
| assigned | noSolo | 15.17 / 337.25 / 7609.42 | 7 | 3851 | 0 | 0 | 3594 | 0 |
| assigned | first | 7.67 / 185.67 / 3578.58 | 0 | 3602 | 0 | 0 | 3593 | 0 |
| assigned | off | 5.42 / 704.42 / 10668.75 | 3 | 5462 | 0 | 0 | 3591 | 0 |
| assigned | solo | 16.75 / 502.25 / 8112.92 | 2 | 5501 | 0 | 0 | 3399 | 0 |
| assigned | relay | 8.83 / 324.50 / 5328.25 | 0 | 4673 | 0 | 0 | 3581 | 0 |
| assigned | daily | 3.58 / 206.83 / 4367.08 | 0 | 3819 | 0 | 0 | 3582 | 1 |
| assigned | fixed | 7.75 / 214.67 / 3879.58 | 0 | 3874 | 0 | 0 | 3588 | 0 |
| assigned | delivery | 11.08 / 266.08 / 4199.75 | 0 | 4007 | 0 | 0 | 3583 | 0 |
| assigned | noSkillClosed | 7.75 / 182.08 / 4614.00 | 0 | 3866 | 0 | 0 | 0 | 0 |
| assigned | relayClosed | 8.83 / 488.25 / 5475.25 | 0 | 5206 | 0 | 0 | 0 | 0 |
| free | reference | 2.42 / 717.25 / 811012.08 | 180 | 42763 | 0 | 0 | 0 | 0 |
| free | baseline | 2.42 / 107.33 / 112937.92 | 147 | 42073 | 2 | 14 | 0 | 0 |
| free | closed | 2.08 / 205.25 / 66499.25 | 81 | 34493 | 5 | 26 | 0 | 0 |
| free | spot-open | 2.08 / 158.75 / 58684.92 | 65 | 28972 | 2 | 12 | 1643 | 0 |
| free | advance-open | 2.08 / 214.58 / 56499.08 | 59 | 30435 | 7 | 38 | 420 | 0 |
| free | current | 2.08 / 181.58 / 43247.08 | 36 | 23887 | 29 | 94 | 3520 | 0 |
| free | noCook | 2.08 / 374.67 / 167599.58 | 143 | 24564 | 86 | 222 | 3323 | 0 |
| free | noSolo | 0.92 / 212.58 / 59331.08 | 65 | 24757 | 11 | 56 | 3551 | 0 |
| free | first | 2.08 / 181.58 / 43247.08 | 36 | 23887 | 29 | 94 | 3520 | 0 |
| free | shelf | 2.42 / 123.58 / 59209.67 | 64 | 27478 | 69 | 224 | 3372 | 0 |
| free | stock | 2.08 / 181.58 / 43408.92 | 38 | 24125 | 9 | 44 | 3489 | 0 |
| free | port | 2.08 / 181.58 / 44002.25 | 38 | 24320 | 11 | 50 | 3490 | 0 |

### By world

The first six results are annual critical food hours. Subsequent columns describe v9 alone.

| Layout | Seed | Reference | v1 | Closed | Spot | Order | v9 | Severe | Poor days | First / last month h | Late starts / exports (coins) | Pass |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | 1 | 2032.92 | 512.08 | 517.00 | 398.08 | 488.92 | 398.08 | 0 | 504 | 8.50 / 49.25 | 0 / 599 | 0 |
| assigned | 41 | 6245.92 | 937.58 | 918.00 | 907.50 | 606.50 | 907.50 | 0 | 889 | 73.67 / 107.92 | 0 / 600 | 0 |
| assigned | 73 | 4202.50 | 992.08 | 914.08 | 589.33 | 912.75 | 589.33 | 0 | 899 | 48.50 / 25.83 | 0 / 600 | 0 |
| assigned | 101 | 15128.42 | 3428.58 | 683.50 | 605.42 | 936.50 | 605.42 | 0 | 478 | 25.75 / 56.25 | 0 / 598 | 0 |
| assigned | 102 | 5021.00 | 699.08 | 523.00 | 519.33 | 737.75 | 519.33 | 0 | 309 | 1.17 / 63.17 | 0 / 599 | 0 |
| assigned | 103 | 6418.83 | 2064.75 | 663.33 | 558.92 | 451.58 | 558.92 | 0 | 523 | 28.08 / 29.83 | 0 / 597 | 0 |
| free | 1 | 148738.25 | 17939.25 | 11987.17 | 12653.33 | 10762.58 | 8532.50 | 7 | 4151 | 23.92 / 1968.50 | 6 / 583 | 0 |
| free | 41 | 135813.83 | 17443.83 | 5595.42 | 7137.67 | 8870.25 | 7143.75 | 6 | 4146 | 80.83 / 885.25 | 2 / 597 | 0 |
| free | 73 | 113704.67 | 17774.00 | 8763.00 | 4740.83 | 6446.67 | 5206.00 | 2 | 3814 | 29.50 / 1047.08 | 0 / 591 | 0 |
| free | 101 | 136250.33 | 20358.33 | 18732.58 | 14166.42 | 18324.33 | 9635.17 | 9 | 4425 | 8.42 / 2146.42 | 12 / 564 | 0 |
| free | 102 | 139309.92 | 19300.17 | 11511.75 | 15806.58 | 3360.42 | 6858.33 | 5 | 3564 | 0.92 / 1658.17 | 3 / 592 | 0 |
| free | 103 | 137195.08 | 20122.33 | 9909.33 | 4180.08 | 8734.83 | 5871.33 | 7 | 3787 | 38.00 / 537.92 | 6 / 593 | 0 |

### Resident changes

Subtract the left arm from the right before rounding. Best and worst give seed/resident and signed hours. Ties are omitted from better and worse. Read a zero change for everyone as a tie.

| Layout | Change | Δ hours | Better / worse | Enter / exit severe | Loss ≥365 h | Best | Worst | Lost pass |
|---|---|---|---|---|---|---|---|---|
| assigned | reference → current | -35471.00 | 125 / 50 | 0 / 25 | 0 | 101/21 (-4152.33) | 1/0 (+129.33) | – |
| assigned | baseline → current | -5055.58 | 115 / 57 | 0 / 3 | 0 | 101/29 (-868.33) | 41/4 (+257.42) | 1 |
| assigned | closed → current | -640.33 | 95 / 81 | 0 / 0 | 0 | 103/9 (-262.25) | 101/21 (+99.75) | – |
| assigned | spot-open → current | 0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 1/0 (+0.00) | – |
| assigned | advance-open → current | -555.42 | 92 / 84 | 0 / 1 | 0 | 102/20 (-153.92) | 41/4 (+140.33) | – |
| assigned | noCook → current | -1312.33 | 88 / 87 | 0 / 2 | 0 | 101/21 (-383.42) | 41/23 (+111.75) | 103 |
| assigned | noSolo → current | -4030.83 | 110 / 62 | 0 / 7 | 0 | 41/11 (-474.75) | 103/18 (+164.42) | – |
| assigned | first → current | 0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 1/0 (+0.00) | – |
| assigned | off → current | -7090.17 | 130 / 44 | 0 / 3 | 0 | 73/9 (-1567.42) | 41/4 (+162.58) | – |
| assigned | solo → current | -4534.33 | 129 / 46 | 0 / 2 | 0 | 101/29 (-410.33) | 1/0 (+137.00) | – |
| assigned | relay → current | -1749.67 | 110 / 66 | 0 / 0 | 0 | 73/28 (-200.50) | 103/18 (+154.75) | – |
| assigned | daily → current | -788.50 | 103 / 71 | 0 / 0 | 0 | 101/29 (-177.75) | 101/21 (+157.75) | 103 |
| assigned | fixed → current | -301.00 | 48 / 37 | 0 / 0 | 0 | 101/29 (-160.08) | 1/0 (+73.17) | – |
| assigned | delivery → current | -621.17 | 101 / 74 | 0 / 0 | 0 | 41/27 (-166.33) | 101/21 (+143.25) | – |
| assigned | noSkillClosed → current | -1035.42 | 107 / 71 | 0 / 0 | 0 | 103/9 (-262.25) | 41/23 (+95.83) | – |
| assigned | relayClosed → current | -1896.67 | 112 / 59 | 0 / 0 | 0 | 73/26 (-211.83) | 103/18 (+146.58) | – |
| assigned | closed → spot-open | -640.33 | 95 / 81 | 0 / 0 | 0 | 103/9 (-262.25) | 101/21 (+99.75) | – |
| assigned | closed → advance-open | -84.92 | 82 / 89 | 1 / 0 | 0 | 103/9 (-291.25) | 101/21 (+88.08) | – |
| assigned | spot-open → advance-open | 555.42 | 84 / 92 | 1 / 0 | 0 | 41/4 (-140.33) | 102/20 (+153.92) | – |
| assigned | noSkillClosed → closed | -395.08 | 51 / 33 | 0 / 0 | 0 | 101/21 (-101.17) | 1/2 (+59.67) | – |
| assigned | relayClosed → closed | -1256.33 | 108 / 67 | 0 / 0 | 0 | 41/26 (-209.25) | 103/9 (+290.92) | – |
| assigned | off → solo | -2555.83 | 88 / 89 | 1 / 2 | 0 | 73/9 (-1552.00) | 73/26 (+236.75) | – |
| assigned | solo → relay | -2784.67 | 121 / 58 | 0 / 2 | 0 | 101/29 (-377.75) | 41/23 (+190.83) | – |
| assigned | delivery → fixed | -320.17 | 94 / 82 | 0 / 0 | 0 | 41/27 (-166.33) | 101/29 (+150.25) | – |
| assigned | relay → daily | -961.17 | 99 / 78 | 0 / 0 | 0 | 73/28 (-189.17) | 101/29 (+145.17) | – |
| free | reference → current | -767765.00 | 180 / 0 | 0 / 144 | 0 | 1/28 (-5831.42) | 73/2 (-2510.50) | – |
| free | baseline → current | -69690.83 | 178 / 2 | 0 / 111 | 0 | 101/27 (-1578.25) | 41/10 (+33.33) | – |
| free | closed → current | -23252.17 | 144 / 36 | 1 / 46 | 0 | 101/27 (-1380.17) | 41/27 (+317.83) | – |
| free | spot-open → current | -15437.83 | 118 / 62 | 7 / 36 | 0 | 101/27 (-846.08) | 103/18 (+307.92) | – |
| free | advance-open → current | -13252.00 | 114 / 66 | 7 / 30 | 0 | 101/27 (-1752.92) | 102/22 (+321.58) | – |
| free | noCook → current | -124352.50 | 169 / 11 | 1 / 108 | 0 | 103/0 (-3070.00) | 102/8 (+237.33) | – |
| free | noSolo → current | -16084.00 | 117 / 63 | 8 / 37 | 3 | 103/16 (-1083.42) | 1/26 (+535.25) | – |
| free | first → current | 0.00 | 0 / 0 | 0 / 0 | 0 | 1/0 (+0.00) | 1/0 (+0.00) | – |
| free | shelf → current | -15962.58 | 141 / 39 | 4 / 32 | 1 | 41/6 (-1387.17) | 101/23 (+469.08) | – |
| free | stock → current | -161.83 | 44 / 46 | 1 / 3 | 0 | 101/27 (-314.92) | 101/22 (+171.17) | – |
| free | port → current | -755.17 | 34 / 26 | 1 / 3 | 0 | 101/27 (-314.92) | 101/22 (+171.17) | – |
| free | closed → spot-open | -7814.33 | 108 / 72 | 13 / 29 | 4 | 101/27 (-534.08) | 41/26 (+484.92) | – |
| free | closed → advance-open | -10000.17 | 116 / 64 | 5 / 27 | 3 | 102/23 (-549.67) | 73/19 (+403.92) | – |
| free | spot-open → advance-open | -2185.83 | 73 / 106 | 22 / 28 | 5 | 102/26 (-714.25) | 101/27 (+906.83) | – |
| free | stock → port | 593.33 | 10 / 20 | 0 / 0 | 0 | 41/14 (-37.92) | 41/17 (+102.50) | – |

## Workers, households and access

Annual totals across six worlds per layout. Overlapping cohorts are fixed by seed and slot in v1. Beginners and masters start at farming levels one and five. Employers posted a funded order and private hires signed at least one. Household members joined or left during the year. Net buyers bought more meal and food portions than twice their local lots sold. Worse counts increased hunger against v1. Poor days use seven consecutive closes below the meal price in personal cash.

| Layout | Cohort | N | #3038 hunger h | v1 h | Closed h | Current h | Worse | Poor days v1 → current |
|---|---|---|---|---|---|---|---|---|
| assigned | Beginner | 38 | 7843.42 | 1663.00 | 920.50 | 1097.00 | 18 | 1240 → 749 |
| assigned | Master | 29 | 4810.58 | 999.75 | 469.83 | 413.58 | 9 | 710 → 544 |
| assigned | Private hire | 8 | 586.75 | 214.25 | 131.75 | 186.50 | 2 | 374 → 191 |
| assigned | Employer | 12 | 10.83 | 12.17 | 13.58 | 11.00 | 5 | 168 → 1616 |
| assigned | Household member | 180 | 39049.58 | 8634.17 | 4218.92 | 3578.58 | 57 | 5350 → 3602 |
| assigned | Former partner | 98 | 36901.08 | 7093.50 | 3365.08 | 2855.33 | 25 | 4101 → 2519 |
| assigned | Net buyer | 49 | 13566.75 | 1410.42 | 1214.33 | 975.08 | 21 | 713 → 1768 |
| assigned | Clerk candidates | 12 | 9343.67 | 1847.67 | 74.42 | 29.08 | 1 | 979 → 8 |
| free | Beginner | 38 | 172047.50 | 23004.17 | 13854.17 | 9899.50 | 0 | 8754 → 5181 |
| free | Master | 29 | 133928.75 | 17447.50 | 11027.25 | 6651.00 | 0 | 6700 → 3803 |
| free | Private hire | 9 | 38112.83 | 5972.17 | 3506.17 | 1981.08 | 0 | 2052 → 1170 |
| free | Employer | 6 | 24963.00 | 8665.83 | 5152.33 | 2385.17 | 0 | 1549 → 233 |
| free | Household member | 180 | 811012.08 | 112937.92 | 66499.25 | 43247.08 | 2 | 42073 → 23887 |
| free | Former partner | 147 | 678428.33 | 90752.25 | 53153.17 | 36256.67 | 2 | 34094 → 19574 |
| free | Net buyer | 44 | 212043.42 | 28878.50 | 17897.58 | 11410.50 | 2 | 9395 → 4995 |

Private starts include failed deliveries. Late means after day two by event time. Return and move compare each signature to the last settled employer. Poor status at hire uses the preceding close. The last column groups private pay by initial skill.

| Layout | Arm | Starts / done / earners | Late starts / pay | Return / move | Pay / tuition | Poor starts | Beginner / master pay |
|---|---|---|---|---|---|---|---|
| assigned | #3038 | 10 / 10 / 8 | 0 / 0 | 0 / 2 | 70 / 0 | 0 | 14 / 28 |
| assigned | v1 | 10 / 10 / 8 | 0 / 0 | 0 / 2 | 70 / 0 | 0 | 14 / 28 |
| assigned | closed | 13 / 13 / 11 | 0 / 0 | 1 / 1 | 91 / 0 | 0 | 35 / 14 |
| assigned | current | 13 / 13 / 11 | 0 / 0 | 1 / 1 | 91 / 0 | 0 | 35 / 14 |
| free | #3038 | 10 / 8 / 7 | 0 / 0 | 3 / 0 | 56 / 0 | 0 | 28 / 14 |
| free | v1 | 11 / 9 / 7 | 2 / 14 | 2 / 0 | 63 / 0 | 0 | 7 / 14 |
| free | closed | 5 / 4 / 3 | 5 / 26 | 1 / 0 | 26 / 0 | 0 | 0 / 12 |
| free | current | 29 / 15 / 10 | 29 / 94 | 7 / 0 | 94 / 0 | 7 | 6 / 26 |

Assigned shops are grouped by index. Free pools observed sellers and shops requesting work in each run, so membership changes. N counts shop residents. Margin is shop receipts less purchases, private payroll and sales tax. Port sales and public wages are separate.

| Layout | Arm | Shop | N | Posts / unfunded | Hires / late | Wages / lots received | Meals / bulk portions | Meal price | Margin | Port lots | Owner hunger h |
|---|---|---|---|---|---|---|---|---|---|---|---|
| assigned | #3038 | 6 | 6 | 6 / 0 | 4 / 0 | 28 / 4 | 14119 / 13112 | 6.21 | 28727 | 0 | 5.00 |
| assigned | #3038 | 7 | 6 | 6 / 0 | 6 / 0 | 42 / 6 | 13669 / 11564 | 6.20 | 26456 | 0 | 5.83 |
| assigned | v1 | 6 | 6 | 6 / 0 | 4 / 0 | 28 / 4 | 13553 / 12718 | 6.18 | 25969 | 0 | 5.75 |
| assigned | v1 | 7 | 6 | 6 / 0 | 6 / 0 | 42 / 6 | 13385 / 10234 | 6.21 | 25770 | 0 | 6.42 |
| assigned | closed | 6 | 6 | 6 / 211 | 7 / 0 | 49 / 7 | 4137 / 2414 | 6.59 | 9519 | 0 | 2.17 |
| assigned | closed | 7 | 6 | 6 / 0 | 6 / 0 | 42 / 7 | 18855 / 18074 | 6.25 | 39028 | 0 | 11.42 |
| assigned | current | 6 | 6 | 6 / 142 | 7 / 0 | 49 / 7 | 4212 / 2548 | 6.63 | 9935 | 0 | 2.33 |
| assigned | current | 7 | 6 | 6 / 0 | 6 / 0 | 42 / 7 | 19354 / 17870 | 6.26 | 40232 | 0 | 8.67 |
| free | #3038 | all | 6 | 6 / 0 | 10 / 0 | 56 / 8 | 4197 / 2100 | 6.12 | 5849 | 0 | 24174.08 |
| free | v1 | all | 6 | 7 / 0 | 11 / 2 | 63 / 9 | 4224 / 1446 | 6.19 | 6518 | 0 | 8665.83 |
| free | closed | all | 6 | 2 / 0 | 5 / 5 | 26 / 4 | 4194 / 1710 | 6.55 | 9644 | 0 | 5152.33 |
| free | current | all | 6 | 14 / 0 | 29 / 29 | 94 / 15 | 6656 / 3452 | 6.65 | 14253 | 368 | 2385.17 |

Count individual household transitions and portions moved to and from shared stores. Stock at close is never summed across partners.

| Layout | Arm | Joins / exits | Home out / in | Family work | Cooked | Bought portions / sold lots |
|---|---|---|---|---|---|---|
| assigned | #3038 | 462 / 322 | 21347 / 21099 | 5086 | 0 | 173608 / 89378 |
| assigned | v1 | 468 / 328 | 22387 / 22153 | 5415 | 726 | 159672 / 82434 |
| assigned | closed | 452 / 318 | 17601 / 17374 | 3113 | 401 | 166676 / 85372 |
| assigned | current | 400 / 260 | 16913 / 16663 | 2846 | 364 | 168546 / 86321 |
| free | #3038 | 600 / 542 | 22279 / 22279 | 9920 | 0 | 47475 / 24263 |
| free | v1 | 742 / 630 | 30743 / 30726 | 13917 | 22565 | 44216 / 22571 |
| free | closed | 634 / 518 | 30138 / 30111 | 12943 | 15474 | 67694 / 34120 |
| free | current | 702 / 580 | 29857 / 29822 | 11913 | 9752 | 90424 / 46070 |

Urgent menus are critical food decisions with no personal or shared ration. No quote means no observed stocked meal price. Cash without quote is a subset with personal plus shared funds covering the base meal price. Priced out and affordable use the actual observed price. Offers count menus with a meal option. These are decisions, not hours or distinct residents.

| Layout | Arm | Urgent | No quote | Cash without quote | Priced out | Affordable | Offered |
|---|---|---|---|---|---|---|---|
| assigned | #3038 | 73956 | 70002 | 22688 | 3293 | 661 | 661 |
| assigned | v1 | 12657 | 11599 | 1034 | 985 | 73 | 73 |
| assigned | closed | 6896 | 6515 | 2189 | 330 | 51 | 51 |
| assigned | current | 5567 | 5272 | 1265 | 255 | 40 | 40 |
| free | #3038 | 1661269 | 1590730 | 94269 | 70149 | 390 | 390 |
| free | v1 | 185500 | 176032 | 13550 | 9446 | 22 | 22 |
| free | closed | 106167 | 103645 | 12486 | 2500 | 22 | 22 |
| free | current | 70211 | 67297 | 8982 | 2872 | 42 | 42 |

Free watch list. Local receipts exclude exports. Household flows are from the resident’s perspective.

| Resident | Arm | Hunger h | Poor days | Work h | Local receipts | Shop margin | Bought / sold | Home out / in | Cooked | Urgent / no quote / cash without quote / priced out |
|---|---|---|---|---|---|---|---|---|---|---|
| 73/19 | #3038 | 3362.83 | 230 | 2004.5 | 7 | 1084 | 348 / 1 | 24 / 158 | 0 | 7442 / 7442 / 114 / 0 |
| 101/27 | #3038 | 3280.00 | 297 | 1935.2 | 739 | 0 | 211 / 110 | 105 / 270 | 0 | 5210 / 4998 / 64 / 209 |
| 73/19 | v1 | 1633.83 | 238 | 1727.1 | 0 | 1150 | 384 / 0 | 29 / 211 | 0 | 3325 / 3325 / 6 / 0 |
| 101/27 | v1 | 2204.50 | 269 | 1873.2 | 0 | 1246 | 394 / 0 | 19 / 223 | 0 | 3348 / 3348 / 24 / 0 |
| 73/19 | closed | 898.33 | 117 | 1338.3 | 0 | 1861 | 522 / 0 | 61 / 163 | 0 | 1646 / 1646 / 491 / 0 |
| 101/27 | closed | 2006.42 | 79 | 1308.2 | 0 | 1681 | 478 / 0 | 13 / 222 | 0 | 2945 / 2945 / 2020 / 0 |
| 73/19 | current | 814.75 | 64 | 1240.8 | 0 | 2553 | 770 / 0 | 87 / 25 | 0 | 1786 / 1786 / 82 / 0 |
| 101/27 | current | 626.25 | 71 | 1174.7 | 0 | 2364 | 820 / 0 | 43 / 151 | 0 | 943 / 943 / 96 / 0 |

## Economic and other needs

Mean daily Gini, resident work hours and realized mean meal price. Turnover sums shop, goods and peer receipts including exports. Gross includes harvest and fractional forage. Spoilage counts portions including two per spoiled lot. Work need is time at critical unmet need, distinct from hours worked.

| Layout | Arm | Day | Gini | Work h | Meal price | Meals sold | Turnover | Gross portions | Loss | Other critical h (work / water / social / sleep / safety / faith / leisure) |
|---|---|---|---|---|---|---|---|---|---|---|
| assigned | reference | 7 | 0.412 | 6310.08 | 6.71 | 627 | 17359 | 5208.03 | 1628 | 446.2 / 5.4 / 0.6 / 18.8 / 0.0 / 0.0 / 1.0 |
| assigned | reference | 30 | 0.619 | 28217.33 | 6.32 | 2456 | 70710 | 21628.12 | 6430 | 3555.7 / 18.9 / 4.1 / 92.4 / 0.0 / 0.0 / 2.2 |
| assigned | reference | 365 | 0.705 | 350579.08 | 6.21 | 27788 | 862735 | 258184.50 | 68033 | 55267.4 / 215.7 / 122.7 / 1045.2 / 0.0 / 0.0 / 15.3 |
| assigned | baseline | 7 | 0.410 | 6361.50 | 6.69 | 661 | 17045 | 5200.01 | 1591 | 337.0 / 5.6 / 1.9 / 14.6 / 0.0 / 0.0 / 0.6 |
| assigned | baseline | 30 | 0.616 | 28329.08 | 6.28 | 2377 | 67389 | 21886.21 | 6604 | 2905.3 / 23.8 / 4.8 / 89.3 / 0.0 / 0.0 / 2.4 |
| assigned | baseline | 365 | 0.699 | 350438.17 | 6.20 | 26938 | 803622 | 264537.76 | 71155 | 52989.7 / 224.9 / 89.1 / 1031.0 / 0.0 / 0.0 / 13.9 |
| assigned | closed | 7 | 0.396 | 6309.08 | 6.82 | 472 | 15529 | 4921.00 | 1430 | 491.7 / 6.2 / 0.8 / 17.7 / 0.0 / 0.0 / 0.0 |
| assigned | closed | 30 | 0.568 | 28176.50 | 6.42 | 2039 | 67400 | 21345.75 | 6168 | 3101.0 / 24.7 / 2.4 / 100.8 / 0.0 / 0.0 / 1.7 |
| assigned | closed | 365 | 0.644 | 348787.83 | 6.31 | 22992 | 807270 | 256623.83 | 66899 | 50012.4 / 257.2 / 152.3 / 1090.2 / 0.0 / 0.0 / 23.9 |
| assigned | spot-open | 7 | 0.395 | 6309.08 | 6.82 | 472 | 15634 | 4921.00 | 1396 | 491.7 / 6.2 / 0.8 / 17.7 / 0.0 / 0.0 / 0.0 |
| assigned | spot-open | 30 | 0.568 | 28120.75 | 6.39 | 2080 | 67404 | 21332.28 | 6059 | 3013.9 / 25.1 / 9.0 / 96.9 / 0.0 / 0.0 / 1.2 |
| assigned | spot-open | 365 | 0.683 | 348436.17 | 6.33 | 23566 | 820983 | 258493.81 | 66908 | 49513.7 / 225.4 / 199.6 / 1149.3 / 0.0 / 0.0 / 33.3 |
| assigned | advance-open | 7 | 0.396 | 6309.08 | 6.82 | 472 | 15556 | 4921.00 | 1422 | 491.7 / 6.2 / 0.8 / 17.7 / 0.0 / 0.0 / 0.0 |
| assigned | advance-open | 30 | 0.573 | 28164.83 | 6.39 | 2050 | 66285 | 21261.94 | 6041 | 3304.8 / 21.5 / 4.1 / 83.7 / 0.0 / 0.0 / 2.6 |
| assigned | advance-open | 365 | 0.654 | 348657.08 | 6.30 | 22737 | 803417 | 257766.78 | 67525 | 51075.8 / 243.3 / 150.8 / 1161.6 / 0.0 / 0.0 / 29.8 |
| assigned | current | 7 | 0.395 | 6309.08 | 6.82 | 472 | 15634 | 4921.00 | 1396 | 491.7 / 6.2 / 0.8 / 17.7 / 0.0 / 0.0 / 0.0 |
| assigned | current | 30 | 0.568 | 28120.75 | 6.39 | 2080 | 67404 | 21332.28 | 6059 | 3013.9 / 25.1 / 9.0 / 96.9 / 0.0 / 0.0 / 1.2 |
| assigned | current | 365 | 0.683 | 348436.17 | 6.33 | 23566 | 820983 | 258493.81 | 66908 | 49513.7 / 225.4 / 199.6 / 1149.3 / 0.0 / 0.0 / 33.3 |
| free | reference | 7 | 0.363 | 4212.83 | 6.46 | 320 | 12790 | 4273.81 | 1338 | 20.8 / 4.5 / 0.2 / 0.8 / 0.0 / 0.0 / 0.0 |
| free | reference | 30 | 0.583 | 22104.08 | 6.10 | 1642 | 58349 | 19343.73 | 5743 | 3045.6 / 14.6 / 2.9 / 1.5 / 0.0 / 0.0 / 0.0 |
| free | reference | 365 | 0.838 | 301502.67 | 6.12 | 4197 | 199529 | 157808.85 | 75366 | 252572.0 / 84.6 / 2376.8 / 17.8 / 0.0 / 0.0 / 0.7 |
| free | baseline | 7 | 0.377 | 4228.83 | 6.59 | 317 | 12486 | 4336.33 | 1322 | 17.6 / 5.6 / 0.1 / 0.8 / 0.0 / 0.0 / 0.2 |
| free | baseline | 30 | 0.573 | 22050.75 | 6.11 | 1793 | 56518 | 19784.41 | 6060 | 2452.1 / 15.0 / 0.4 / 1.8 / 0.0 / 0.0 / 0.2 |
| free | baseline | 365 | 0.800 | 296651.67 | 6.19 | 4224 | 186583 | 212871.93 | 55877 | 104885.4 / 100.2 / 45.3 / 37.9 / 0.0 / 0.0 / 10.4 |
| free | closed | 7 | 0.367 | 4147.67 | 6.77 | 329 | 12532 | 4335.34 | 1398 | 33.4 / 6.4 / 0.0 / 0.2 / 0.0 / 0.0 / 0.0 |
| free | closed | 30 | 0.594 | 22135.33 | 6.29 | 1664 | 54540 | 19622.57 | 6018 | 3049.2 / 18.2 / 0.0 / 4.7 / 0.0 / 0.0 / 0.2 |
| free | closed | 365 | 0.777 | 295323.25 | 6.55 | 4194 | 269267 | 222851.58 | 56216 | 82594.8 / 86.7 / 55.8 / 32.5 / 0.0 / 0.0 / 7.6 |
| free | spot-open | 7 | 0.367 | 4147.67 | 6.77 | 329 | 12640 | 4335.34 | 1350 | 33.4 / 6.4 / 0.0 / 0.2 / 0.0 / 0.0 / 0.0 |
| free | spot-open | 30 | 0.579 | 22083.58 | 6.24 | 1831 | 57305 | 19670.73 | 5857 | 3079.9 / 16.8 / 0.5 / 2.0 / 0.0 / 0.0 / 0.2 |
| free | spot-open | 365 | 0.735 | 295203.92 | 6.52 | 5179 | 318001 | 225609.36 | 55783 | 84720.7 / 77.4 / 91.2 / 26.2 / 0.0 / 0.0 / 3.5 |
| free | advance-open | 7 | 0.367 | 4147.67 | 6.77 | 329 | 12560 | 4335.34 | 1386 | 33.4 / 6.4 / 0.0 / 0.2 / 0.0 / 0.0 / 0.0 |
| free | advance-open | 30 | 0.588 | 22102.50 | 6.32 | 1666 | 55455 | 19565.99 | 5925 | 2800.3 / 16.7 / 0.0 / 5.8 / 0.0 / 0.0 / 0.4 |
| free | advance-open | 365 | 0.753 | 294918.58 | 6.54 | 4230 | 307820 | 225083.93 | 55605 | 82202.0 / 86.7 / 51.3 / 30.8 / 0.0 / 0.0 / 8.8 |
| free | current | 7 | 0.367 | 4147.67 | 6.77 | 329 | 12627 | 4335.34 | 1397 | 33.4 / 6.4 / 0.0 / 0.2 / 0.0 / 0.0 / 0.0 |
| free | current | 30 | 0.595 | 22080.92 | 6.33 | 1632 | 55320 | 19784.90 | 6071 | 3001.1 / 14.8 / 1.2 / 4.2 / 0.0 / 0.0 / 1.0 |
| free | current | 365 | 0.789 | 295015.17 | 6.65 | 6656 | 378241 | 230195.79 | 56454 | 84151.8 / 90.0 / 37.5 / 33.3 / 0.0 / 0.0 / 3.1 |

## Per-world sensitivity

Each cell reports annual hunger hours / severe residents. A check mark indicates an annual pass.

| Layout | Arm | 1 | 41 | 73 | 101 | 102 | 103 |
|---|---|---|---|---|---|---|---|
| assigned | reference | 2032.92 / 1 | 6245.92 / 4 | 4202.50 / 4 | 15128.42 / 8 | 5021.00 / 4 | 6418.83 / 4 |
| assigned | baseline | 512.08 / 0 ✓ | 937.58 / 0 | 992.08 / 0 | 3428.58 / 3 | 699.08 / 0 | 2064.75 / 0 |
| assigned | closed | 517.00 / 0 | 918.00 / 0 | 914.08 / 0 | 683.50 / 0 | 523.00 / 0 | 663.33 / 0 |
| assigned | spot-open | 398.08 / 0 | 907.50 / 0 | 589.33 / 0 | 605.42 / 0 | 519.33 / 0 | 558.92 / 0 |
| assigned | advance-open | 488.92 / 0 | 606.50 / 0 | 912.75 / 0 | 936.50 / 0 | 737.75 / 1 | 451.58 / 0 |
| assigned | current | 398.08 / 0 | 907.50 / 0 | 589.33 / 0 | 605.42 / 0 | 519.33 / 0 | 558.92 / 0 |
| assigned | noCook | 407.50 / 0 | 1099.08 / 0 | 983.25 / 0 | 1307.67 / 1 | 642.50 / 1 | 450.92 / 0 ✓ |
| assigned | noSolo | 1313.33 / 2 | 1905.50 / 3 | 1082.75 / 0 | 1415.67 / 1 | 1197.08 / 1 | 695.08 / 0 |
| assigned | first | 398.08 / 0 | 907.50 / 0 | 589.33 / 0 | 605.42 / 0 | 519.33 / 0 | 558.92 / 0 |
| assigned | off | 710.75 / 0 | 1742.42 / 0 | 2695.50 / 1 | 2533.58 / 1 | 1040.50 / 1 | 1946.00 / 0 |
| assigned | solo | 759.25 / 0 | 1741.33 / 0 | 1773.42 / 1 | 1861.75 / 1 | 1243.58 / 0 | 733.58 / 0 |
| assigned | relay | 564.92 / 0 | 1672.50 / 0 | 1244.00 / 0 | 907.50 / 0 | 654.92 / 0 | 284.42 / 0 |
| assigned | daily | 401.00 / 0 | 965.25 / 0 | 951.33 / 0 | 1155.25 / 0 | 562.92 / 0 | 331.33 / 0 ✓ |
| assigned | fixed | 467.67 / 0 | 907.50 / 0 | 589.33 / 0 | 982.92 / 0 | 373.25 / 0 | 558.92 / 0 |
| assigned | delivery | 404.25 / 0 | 912.92 / 0 | 672.17 / 0 | 1109.50 / 0 | 469.58 / 0 | 631.33 / 0 |
| assigned | noSkillClosed | 447.25 / 0 | 918.00 / 0 | 914.08 / 0 | 1182.42 / 0 | 488.92 / 0 | 663.33 / 0 |
| assigned | relayClosed | 525.42 / 0 | 1388.17 / 0 | 1173.17 / 0 | 1465.50 / 0 | 598.67 / 0 | 324.33 / 0 |
| free | reference | 148738.25 / 30 | 135813.83 / 30 | 113704.67 / 30 | 136250.33 / 30 | 139309.92 / 30 | 137195.08 / 30 |
| free | baseline | 17939.25 / 23 | 17443.83 / 23 | 17774.00 / 25 | 20358.33 / 25 | 19300.17 / 25 | 20122.33 / 26 |
| free | closed | 11987.17 / 14 | 5595.42 / 5 | 8763.00 / 10 | 18732.58 / 24 | 11511.75 / 15 | 9909.33 / 13 |
| free | spot-open | 12653.33 / 15 | 7137.67 / 6 | 4740.83 / 3 | 14166.42 / 18 | 15806.58 / 22 | 4180.08 / 1 |
| free | advance-open | 10762.58 / 11 | 8870.25 / 8 | 6446.67 / 6 | 18324.33 / 24 | 3360.42 / 1 | 8734.83 / 9 |
| free | current | 8532.50 / 7 | 7143.75 / 6 | 5206.00 / 2 | 9635.17 / 9 | 6858.33 / 5 | 5871.33 / 7 |
| free | noCook | 44553.08 / 30 | 25484.00 / 25 | 20101.75 / 23 | 38984.58 / 30 | 13295.00 / 12 | 25181.17 / 23 |
| free | noSolo | 9798.83 / 10 | 9859.33 / 12 | 9200.58 / 9 | 8552.33 / 11 | 8269.58 / 7 | 13650.42 / 16 |
| free | first | 8532.50 / 7 | 7143.75 / 6 | 5206.00 / 2 | 9635.17 / 9 | 6858.33 / 5 | 5871.33 / 7 |
| free | shelf | 10787.75 / 14 | 10898.75 / 11 | 7611.83 / 6 | 8002.67 / 6 | 10382.25 / 13 | 11526.42 / 14 |
| free | stock | 9377.42 / 9 | 6550.42 / 6 | 5206.00 / 2 | 9545.42 / 9 | 6858.33 / 5 | 5871.33 / 7 |
| free | port | 9377.42 / 9 | 7143.75 / 6 | 5206.00 / 2 | 9545.42 / 9 | 6858.33 / 5 | 5871.33 / 7 |
