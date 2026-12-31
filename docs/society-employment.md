# Recurring employment and export demand in Society Lab

Research proposal for [#2636](https://github.com/kaifaty/GothicAI/issues/2636). The evidence below uses the village at `a8d93ee27`. The employer decisions, experiments and port described here are prospective. The [village log](society-village.md) records which rules actually run.

## Why employment ends

In [#3128](society-village.md#paid-field-hours-3128) all 18 trial orders across twelve village years had funding. The last wage arrived before day three. One hour paid seven coins, enough for a quoted meal at every offer where a stocked seller quoted a price. Yet only four of 24 first menus after payment offered a meal. Changing the form of payment in #3129 can help an existing hire eat. It cannot create next month's vacancy.

Three separate decisions matter in [social.cpp](../Jivat/common/society/social.cpp).

1. In assigned villages the shelf rule in `reviewSupply` skips shops with at least two portions or an open order. A qualifying shop must fund two slots. In [#3034](society-sim.md#who-sees-paid-harvest-orders-3034), independent deliveries kept later checks above the trigger. Extra advertising raised appearances without sustaining demand. [Local demand planning](society-village.md#local-demand-and-hiring-3162) in free villages extends payments to day ten. A full shelf can coexist with hunger if residents cannot reach or afford it.
2. `farming` combines starting skill with career experience up to level five. `harvestSeconds` requires 3,600 seconds at level one and 1,800 at level five. A completed delivery in `privateTrade` increments experience. This can shorten the next contract if the worker gets one.
3. `creditShift` and `settleShift` in #3128 use a fixed hour for one lot regardless of skill. They grant no delivery experience. Independent production uses a separate bid-dependent threshold. This fixed-rate control remains available alongside the [skill comparison](society-village.md#skill-and-paid-field-output-3161).

## What to test from the literature

| Evidence | Implication for the village | Limit |
|---|---|---|
| [Levitt, List and Syverson, learning by doing in auto assembly](https://www.nber.org/papers/w18017) trace rapid improvements to production processes. | Move a trained worker between enterprises and replace them at the original workplace. Track which gains travel with them and which survive replacement. | A farm may have fewer transferable routines than an assembly line. Start with personal experience alone. |
| [Training and communication in an organization](https://www.nber.org/papers/w30224) reports higher trainee output and fewer requests for managerial help after randomized training. | Charge a mentor's time against real work, then measure whether the trainee frees that time later. | The study concerns a government agency. Only model assistance where a task actually consumes it. |
| [How Costly is Turnover?](https://www.nber.org/papers/w26179) finds that retail replacement costs depend on staffing gaps and recruiting effort. | Compare retention with actual available substitutes. A trained substitute nearby should reduce the premium an owner will pay. | A village may have no comparable substitute. Measure vacancy time locally. |
| [Atkin, Khandelwal and Osman, randomized access to export orders](https://www.nber.org/papers/w20690) find that Egyptian rug producers improved quality through export experience. | Record sales margins and rejected shipments separately from output per hour. A buyer can reward reliable delivery or freshness. | Grain and rugs differ. Use existing dates and delivery terms before considering new quality attributes. |

These studies motivate comparisons. Their measured effect sizes do not set game parameters.

## When keeping a worker pays

For [#2645](https://github.com/kaifaty/GothicAI/issues/2645), let the owner compare renewing the next block of shifts, hiring a replacement, buying goods locally and leaving the position vacant. Use only visible bids, recent sales and refusals, current stock, expiry dates, signed orders and the worker's observed attendance and output. Record hidden demand only for retrospective analysis.

- For each alternative, estimate receipts from **saleable** output before expiry, net of inputs, lost stock, wages, transport, taxes and future recruiting or instruction time. Include existing inventory and competing deliveries when estimating the remaining demand. Do not book stock creation as revenue.
- Renew when the expected gain exceeds the best alternative, the worker accepts and the next commitment is funded. The gain before extra wages bounds a retention premium. Never pay for the same avoided loss twice. Past training expense is sunk. Expected replacement time still matters.
- The NPC compares the offer with attainable alternatives after travel, meals and household needs. Offer predictable hours or a share of the expected gain. Preserve the right to refuse, move or leave with earned pay. Keep portable farming experience on the worker. Credit actual practice once, never a signature, repeated callback or idle day.
- With hourly pay, accrue production progress at the observed skill rate independently from the wage clock. Carry incomplete work at the employer's site. Reserve inputs and storage for the actual number of lots. Keep one owner for each lot. If demand is exhausted, test shorter future shifts or useful alternative work under [#2963](https://github.com/kaifaty/GothicAI/issues/2963).

**Illustration, not a measured return.** Use #3128's seven-coin hourly wage, the delivery skill times above and a hypothetical four-hour block. Assume no downtime and ten coins of contribution per sold lot after all costs except labor. A novice could produce four lots for 28 coins. An expert could produce eight at a premium wage of nine, costing 36. If only four lots sell, their respective margins are 12 and 4 coins before any extra spoilage. If eight sell, margins are 12 and 44. If hours can be shortened, the expert could fill four orders in two hours for 18 coins and leave time for another job. This is a reason to preserve the employment relationship even when the owner cannot justify a full shift.

A new training program costing 16 coins in lost mentor output would recover its cost after two additional sales contributing ten coins each at unchanged wages. With a premium, subtract the premium over the same period first. Compare expected contribution over the worker's likelihood of staying through each shift. Do not treat already trained staff as a reason to keep making unsold goods.

## A finite market beyond the port

For [#2964](https://github.com/kaifaty/GothicAI/issues/2964), a ship can represent an external buyer without simulating another region. Producers, including independent growers, can compare local offers with the net price after carriage, handling, waiting, rejection risk and likely spoilage. An owner may hire against a confirmed shipment only if local funds cover payroll before settlement.

1. The buyer posts a dated order with a finite purse, quantity tiers, declining bids, departure time, capacity and acceptable condition. Reserve buyer funds and freight space on acceptance. Never promise the same cargo locally and abroad.
2. The producer moves an identified surplus through storage and a carrier to the port. Preserve age and charge work and travel. Compare free export with an explicit local reserve covering committed meals and near-term consumption. Record unmet demand from poor residents even when no purchase occurred.
3. On departure, transfer accepted cargo and settle each order once. Return rejected lots with their actual age, record spoilage, pay agreed fees and release unused funds. Handle cancellation, blocked routes and save/load at each handover. The merchant bears the contractual risk.
4. Keep a separate external account. Reconcile coins across village, buyer, carrier and escrow, counting each balance once. Reconcile goods including transit, consumption, processing and losses. Test export-only until funds run out, then a separate two-way case where actual purchases of finite imports replenish the buyer's purse. No automatic daily refill.

## Experiment order and decision

Use the accepted `current` as the matched control and report cumulative changes against `reference`. Keep annual transfer and held-out worlds under #3131 separate. Follow [the reflection procedure](../.agents/skills/society-reflection/SKILL.md) on both positive and negative outcomes.

| Step | Matched comparison | What would disprove the proposed benefit |
|---|---|---|
| 1. Find recurring work | Replay actual orders and remaining stock after day two. Compare [daily and weekly contracts](society-village.md#renewable-evening-service-3164) for the actual #3130 seller vacancy. | No sustained order backlog or paid service gap exists. Do not manufacture jobs to reach a headcount target. |
| 2. Separate skill from selection | At identical funded demand and equipment compare fixed productivity with skill-based progress. Compare [matched novices and mentor time](society-village.md#field-mentoring-3165). Compare renewal with replacement by a novice and by an equally skilled worker. | Incremental sales or saved labor fail to cover training, wage premiums and idle time. A gain equally large with a trained substitute does not establish a special benefit of tenure. |
| 3. Stress the relationship | Hold demand steady, then interrupt orders and restore them. Compare retaining staff, voluntary reassignment, shorter hours and separation followed by rehiring. | Retention drains cash, shifts hunger to apprentices or leaves trained staff idle despite available alternatives. |
| 4. Isolate the external buyer | Use [pickup with and without a reserve](society-village.md#advance-export-orders-3163) as the export control before comparing two-way trade. Repeat renewal versus replacement within each arm. Exhaust the purse and block a sailing. | Gains disappear after freight, persist with an empty buyer wallet, or increase local hunger and prices without improving access for households at risk. |

Use the same six development seeds and both layouts, with 7/30/365-day cuts. If natural orders are too scarce, label the controlled demand test separately. Compare the same paid hours and feasible outside options. Record repeat hires after day two, completed and idle hours, time to replace, accepted lots per paid hour, cash margin, wage coverage of meals, displaced local sales, meals lost to export, spoilage and time to recovery. Follow workers, non-hired households, buyers and owners including free 1/26. Separate changes in worker mix from changes for the same worker.

Require exact accounting, deterministic replay, no duplicate labor and no unpaid earned wages. Predeclare acceptable losses before each run. Reject gains that depend on unlimited demand or serious hunger displacement. Promote a rule only after showing who paid for the benefit and whether it survived the shock.

## Retention decision for #2963

[Matched orders and village results](society-village.md#retention-and-replacement-3166)
give two different reasons to renew. A skilled worker completes a lot sooner.
An available worker avoids a vacancy. An equally productive replacement who
can start now removes both advantages. Track staffing gaps separately from
skills when comparing reassignment and layoffs.

For the next financed order horizon, subtract the best attainable alternative's
expected cash margin from renewal margin at the base wage. Include a pause
among the alternatives. Divide a positive difference by expected attended
shifts for a per-shift premium ceiling. Check the cash balance before each
opening and the worker's net alternative separately. Recompute if the premium
changes attendance. Under limited demand compare fewer visits against shorter
visits. Count savings once, through lower payroll or through actual extra sales.
Keep past tuition out of the decision.

## Local outside options

The [vacancy experiment](society-village.md#local-employers-3167)
separates access to a second employer from hearing about a distant opening.
Check the residual order first. When a master fills the shelf, the owner
can release the second wage. Skill transfers to the next farm, but the
first farm has no reason to bid for another hour without further demand.
