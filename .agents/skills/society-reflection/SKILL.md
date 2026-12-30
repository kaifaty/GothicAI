---
name: society-reflection
description: Research and interpret Society Lab simulations when developing NPC behavior, institutions or economic rules. Use before changing a mechanism and after each experiment, including passing runs, regressions and requests to explain strict_economy or village stability.
---

# Society Lab reflection

Read [the simulation guide](../../../docs/society-sim.md), the relevant issue or scenario contract and the previous experiment. Before changing behavior, record the predicted observation, baseline, success criterion, a disconfirming result and what harm would block adoption. For historical data, label retrospective hypotheses. Never invent a prior prediction.

## Village comparisons

Start from the latest accepted `current` in the [village log](../../../docs/society-village.md). Keep `reference` frozen at #3038 to measure cumulative change. Each `experimental` run inherits the defaults of its layout. Record the resolved rules in each run. Compare one change against `current` on matched inputs. For combinations, also isolate each component where feasible. If `current` changes, repeat pending comparisons and revisit earlier deferrals affected by the change. Evaluate NPC capabilities separately from institutional policies and their funding.

Before running, name the expected benefit, who should gain, what local losses would be tolerable and what would block adoption. Compare totals with outcomes by seed and resident, including new severe cases and the worst loss. Investigate any lost annual pass and report the failing criterion and its magnitude. A lost pass alone does not veto adoption.

## Nutrition and work

For annual villages run [the nutrition audit](../../../docs/society-nutrition.md) on each matched arm. Keep #3038 gates unchanged. Cross 365 accumulated critical food hours with seven consecutive depleted closes, including both mismatches. Separately count seven consecutive increases in cumulative unmet expenditure. Record the longest intake gap, elapsed days from first depletion to a week clear, unresolved cases and relapse at year end. A daily close is not an interval. An unmet increment is not a permanent state. Treat energy parameters as game assumptions.

Separate measurement, choice and work speed. Use the same market settings for behavioral controls, then compare closed trade separately. Trace the first acute and uncovered days, shifts, both partners, receipts versus wages, offers, settlement and actual intake. A portable portion must come from an existing stock or paid trade. Distinguish menu observations from unique shifts and check displaced hunger, spoilage and counter coverage. Recheck the named residents from #3330 when investigating #3292 or #3293.

## After every experiment

For Khorinis, trace CSV fields through [the audit](../../../scripts/society_khorinis_audit.py) and journal statistics through [the day report](../../../scripts/society_day_report.py). Distinguish direct observations, published summaries and fresh replays. A world hash alone does not establish the binary revision.

Complete this review before recommending a fix, starting the next iteration or declaring success. A planned seed sweep can share one review if each run's outcome and exceptions remain visible. For a failed launch record the missing evidence and stop economic interpretation.

1. **Check the comparison.** Identify revision, world, cohort, policy, enabled rules, seeds, horizon and source artifacts. Verify units and denominators in the reporter. Separate snapshots from flows, increments from cumulative totals and individual tails from averages. Mark missing or confounded comparisons. Check a passing result for displaced costs, excluded people and dependence on starting stock.
2. **Reconstruct a failure or near miss.** Locate the first divergence or worst episode and a comparable success where available. Follow need → perceived options → eligibility and access → decision → execution → outcome. Trace the relevant stocks, counterparties, time and replenishment. Check feasibility bounds before tuning. Identify exactly where the evidence ends and which event or counter would resolve it.
3. **Research the mechanism.** Inspect the implementation, prior trials and a relevant primary study or documented comparable system. Cite the source, the transferable idea, an assumption that differs and a prediction it changes. Reuse verified research when assumptions still match. If unavailable, state the gap and keep recommendations provisional. Never send private traces to external services.
4. **Challenge the explanation.** Compare at least two falsifiable causes using evidence for and against. Check measurement and scenario defects first. Ask what an NPC could know or do, how households, firms or public institutions could coordinate, and what physical or accounting rule limits them. Distinguish absent actions from actions that are masked, unaffordable, interrupted or ineffective. For a proposed mechanic name the actor, information, cost, resource source, beneficiary and likely loser or exploit. Say when no new mechanic is justified.
5. **Decide.** State what surprised you, which assumption to revise, what to keep or reject and why. Choose the cheapest discriminating observation or paired test. Specify one change, matched controls and seeds, opposite predictions, acceptance and stop conditions, and guardrails for other needs, distribution and conservation. Test general changes in the lab first. Keep Khorinis as a transfer check and map repairs in the game package. Preserve strict accounting and original thresholds.

## Record the decision

Summarize findings that affect the decision. Include evidence links, observed versus expected results, competing explanations, uncertainty and the next test. Append the review to the relevant experiment log during development. For analysis alone report in chat. Separate software checks from simulation acceptance. The review grants no permission to run extra jobs, publish or change the model.

For each village change, record the SHA, inputs, rules and outcomes by world in the village log. Compare with the previous version and `reference` on hunger, poverty, inequality, production, spoilage, employment, prices, sales and other needs. Identify the worst losses and who bears them. Explain what residents gained, which earlier actions became more or less effective, what new problem appeared and whether evidence points to implementation, choices or institutions. State what becomes possible next.

Promote demonstrated improvements into the next `current` for each applicable layout. Block adoption for broken accounting, duplicate resource or labor use, nondeterminism, incorrect mechanics or serious regressions. For local losses document scale, cause and follow-up. If a capability is misused, inspect decision making and access before removing it. Explain each deferral or rejection against the stated criteria. Assess whole-system stability and transfer separately under #3131.

On promotion, update the runner defaults and log the new version, inherited rules and replay command for the previous version. Add regression coverage for default and explicit `current`, unmodified `experimental`, unaffected layouts and historical profiles. Verify matched replays against the accepted experiment.
