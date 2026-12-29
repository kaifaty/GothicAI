# NPC decision scheduler

## How it works now

Free NPC Solutions Choose [decider-service](../decider-service/README.md), [`NpcPlanner`](../server/src/gothic_ai/brain/planner.py) Collects Applications, Bridge Controls Body [`npcobserver.cpp`](../Jivat/ai_bridge/npcobserver.cpp). Planner turns off `gothic-ai serve --no-brain`. Responses to threats go through `brain/reflex.py`First words after `approach_talk` through `initiative.py`.

In both the (`plan` and `do`) menus, your activities and habits are checked against the `routine.event_activities` from the game. The selected option goes to `start_activity` with `catalog_only`. The engine checks the record before changing the state of NPC, leads to the place, disassembles the employment and at the end returns to the schedule. `JIVAT_ACTIVITY_EVENTS=0`  `JIVAT_ACTIVITY_RECORDS=0` gives the scheduler an empty directory. Old bridges without this field use the old menu. `--no-apply-day` it leaves `do` in the shadow and applies `plan`. `m5c` checks the choice and refusal of VM class request. [Protocol](protocol.md#planner-npc-v5) · [Eh4](../reports/engine/2026-11-14-npc-data/d4-event-executor.md#eh4-choosing-an-ai-class)

## Plan and log

 1–3 steps made 2026-10-11. The plan remains load check along with speech recognition and 4–6 acceleration points.

Below is the draft from 2026-10-11. The number of levels and thresholds in it could have gone away from the code: the current values are `TierConfig` in `brain/tiers.py` and `PlannerConfig` in Q `brain/planner.py`.

Ground:
- [ decision model measurements and loads](../evals/npc-decisions/README.md);
- [ decision Modeling](../research_notes/npc_decision_models.md);
- two 2026-10-11 studies (AI in Games Schedulers, decider Acceleration), their findings below with links.

## Task

 300 NPC islands must respond to the world and the hero themselves, without the need to be able to respond to the world `gpt-6.1-sol`.  Strands Decider 2B solves on one RTX 3090. He shares a video card with Gemma 4 12B.

Goals:
- **neighbor-reaction NPC** —  0,3 s (p95) from event to decision;
- **load decider** — no more than half the power, the second half - a reserve for bursts and speech recognition;
- **denial safe**: no response, overdue or uncertain – NPC continues its native routine.

What is not there: a conversation with a hero `gpt-6.1-sol`. Threats and crimes remain in the game’s scripts: decider fails on them. According to the M5 ([npc-agent.md](npc-agent.md)) plan, the fast model should become the basis for both threats and daily routines, and where it is weak, it is further trained (M5c, M5d).  NPC reactions are controlled (listening to the hero in the conversation or following him) with M5a is solved by the same decider: `brain/reflex.py`, urgent lane. While NPC is in conversation with the hero (M5e, `talk.py`), the planner does not touch his body, except threats: the pose in the conversation chooses the question `posture`.

## What's already in the engine

| Distance to hero | What it does Jivat | Source |
|---|---|---|
| up to 30 m | `AiNormal`: active and passive perceptions | `common/world/worldobjects.cpp` ~222–262 |
| 30–60 m | `AiFar`: no perceptions, long SVM lines are skipped | there |
| further than 60 m | `AiFar2`: without sound or effects, a simplified cycle of states | there |

**Script perceptions G2** (`Perception.d`, `AI_Constants.d`):
-  0,3 with NPC with important information and gate guards, 1 with others;
- range of senses: 20 m;
- conversation and Nude Weapons: 5 m;
- threat, theft and damage to others: 10 m;
- combat sounds: 30 m.

**Conclusion.** The levels of the scheduler repeat the engine boundaries. Further 30 m NPC the world does not perceive, and frequent solutions to it do not need.

## Principles

Taken from games and model servers:
1. **Decide rarely and bring to the end.** The model asks when:
   -  NPC has an empty line of action;
   - action failed;
   - happened.

   Not on every tic of perception. The decision is executed without rechecking (Zubek, "1000 NPCs at 60 FPS"; Lyfe Agents).
2. **Separate "who thinks how much" from "when he thinks".**
   - Tight NPC levels protect budget as crowds gather around hero.
   - Events and timers with a random phase determine the moment (LOD Trader, Unreal Mass LOD).
3. **One application NPC.** A new event merges with a pending application, rather than creating a second one.
4. **Each application has a deadline and version of the status.** Overdue and outdated is thrown away: when sampling from the queue and again before applying the answer.
5. **Two lanes.**
   - Urgent lane overtakes background.
   - Background pack is limited in execution time: an urgent request waits no longer than one pack. The GPU pass is not interrupted, so it is the pack limit that determines the worst delay (Triton, vLLM).

## Levels

| Level | Whoa | When we ask | Questions | Term | Limit |
|---|---|---|---|---|---|
| **T0 urgently** | NPC, the one who was in the conversation (before the conversation); NPC near a notable event about the hero (come close, enter the house, give or throw the object) | immediately | `react`, then `attitude` background | 300 ms | — |
| **T1 near** | up to 20 m or field of view up to 30 m | eventual; rechecking when the action line is empty, but not more often in 2 with and at least once in 10 with | `react` | 1 with | 12 NPC |
| **T2 farther** | 20–30 m | notable events; check-up once in 30–60 s | `react` | 5 s | 30 NPC |
| **T3 farther** |  30 m (the engine does not perceive) | once in the game hour, it is ≈ 4 real-time min (`GameSession::multTime` = 14,5): "what to do" (scheduling, placement); when you move to T1/T2, one solution is to catch "up with the world" | `plan` (variant) | 30 s | no limit, just background |

- **Hysteresis 10–20% at the borders**,  NPC at the border does not jump between levels: for example, entering T2 at 30 m, exiting 35 m.
- **Level limit overflowing** (crowd-crowd)? Excess NPC temporarily drops below in importance.
- **Importance** determines the order within the level and who will remain in the crowd T1:
  - distance;
  - heroic;
  - hero’s attention: looks, aims, says – fades in seconds;
  - recent communication with the hero: fades with half-period around 30 s;
  - story-weight NPC;
  - how long does the application take (to ensure that no one is hungry).

## Application and developments

One application NPC:

```
Pending {
  npc, tier, urgency          # urgentness – maximum of the merged events
  deadline                    # earliest-time
  stimuli[≤5]                 # the most important fresh events, each with an expiration date
  snapshot_version            #  NPC version of the state on which the application is collected
  questions                   # react / attitude / plan
}
```

- ** NPC Event That Already Has an Application**, updates it: increases urgency, shortens time, adds stimulus, takes a fresh picture. A burst of events within ~200 ms collapses into a single application.
- **Incentives are getting older.** "Hero bared a weapon" lives for a few seconds, "the hero" spoke until the next line. Outdated applications are removed.
- **Timers.**  T1/T2 rechecks lie in one heap over the time of the next check, with a random phase. When a lot of NPC enters the zone at once (the hero has come to the market), the first checks are smeared over the period so that there is no peak.
- **Before shipment** the application is thrown out if it is overdue, NPC has gone beyond its level, taken into conversation or is already acting on a fresh decision.
- **Before the application of the reply** if NPC has changed a lot (new event, other place, conversation) the answer is thrown away.

## queue decider

Decider — separate service on dev-ubuntu, similar to `asr-service`: model, packs, bands. The scheduler (levels, events, mergers) lives in the AI server because he knows the world. The service doesn't know anything about the game.

**API service** (WebSocket, JSON):
- `decide{id, lane, priority, deadline_ms, state, questions}` → `answers{id, answers, queue_ms, infer_ms}` or `expired{id}`;
- `cancel{id}` — application replaced or no longer needed.

**Inside:**
- **Two lines**: `urgent` (T0) and `background` (T1–T3). In each order of priority, then by the deadline. Before the passage, all expired items are thrown away.
- **Urgent goes first**,  1–4 -pack.
- **The background pack is collected by cost estimate, not by number of requests**: strings × tokens. Goal: Passage no longer than ~150 ms. Now it is ~1800 tokens (≈ 11,5 thousand tokens per second × 0,15 s), that is, ~10 queries with one question on the short state.
- **The limit of the pack adjusts itself** (AIMD,  Clipper): If p95 is urgently higher than 300 ms, the limit is reduced by 10%; if you have a stock, it grows a little bit.
- **Budget**: background band is not larger than ~50% of GPU time (token basket in GPU-MS). When overloading, T3 degrades first, then T2: rechecks are less frequent, terms are shorter, excess is thrown away.
- **Warming up at start**: passes on typical sizes of packs and lengths, permanent cache Triton. Otherwise, the first queries of the new form give the 0,7–1,4 emissions we saw in the test.

## What to expect from the bridge in the game

- **The composition of NPC hero.** Once in ~0,5 s: who is within 60 m, distance, in sight or not, whether engaged in conversation. From here on out the levels.
- ** NPC perceptions without capture.** Now they only come after `attach`. Notable events are needed for NPC up to 30 m with a filter on the game side: weapons, theft, house entrance, hero line near, damage, body.
- ** NPC 's queue of action empty** — event `idle{npc}`. The main reason to ask is the model.
- **Soft action without long grip.** NPC performs one action or a short chain and returns to the routine:
  - `say_svm` — eulogist;
  - `turn_to`, `go_to`, `gesture`, `give_item`;
  - `set_routine` — decision-making T3.

## Calculation of load

On measurement with cores ([island_test.py](../evals/npc-decisions/island_test.py)), one question in the query:

| level | NPC | frequency | request |
|---|---|---|---|
| T0 | 0–3 | burst | ≤ 3 |
| T1 | ≤ 12 | time 2–10 s | 1,2–6 |
| T2 | ≤ 30 | time 30–60 s | 0,5–1 |
| T3 | ~250 | once in the game hour, (≈ 4 min) | ~1 |
| **total** | | | **≤ ~11** |

The limit with one question is 42–82 query per second depending on the length of the state. So, the loading is less 25%.

The close-up scenario (288 NPC, 13,6 query per second) in the test gave p95 less 0,2 with at all levels even without two bands.

## Acceleration of decider (in order)

Now the work rests on the calculation: ~11,5 thousand tokens per second, approximately 45% peak 3090 in the second bf16. The power ≈ 11,5 thousand ÷ tokens in the request, so the main levers are less than tokens, INT8 and a smaller model. The other engine will give no more 1,3–1,6 times.

| № | What | Expected gains | Labour costs |
|---|---|---|---|
| 1 | Don't ask `think`; `attitude` — background-apply | ~1,5× | minute |
| 2 | Infuse LoRA into weight (`merge_and_unload`, via fp32) | 1,08–1,15×, more on single-questions | hour |
| 3 | Fixed pack sizes and lengths + warming up + permanent cache Triton | remove 0,7–1,4 emissions from, ~1,15× | half-day |
| 4 | Common prefix between requests: all states in one pass with left padding, then all questions in one pass | 1,25× on short 1,75× long | 1–2 day-day |
| 5 | CUDA graphs small-pack |  ~33 → ~15 ms | 2–3 day-day |
| 6 | INT8 W8A8:  3090 INT8 is four times faster than bf16 s fp32 storage | 1,4–1,8× | 2–4 check the accuracy and thresholds of the day |
| 7 | Check Strands `2B-qwen3.5-v1-2610`: 180/231 on JevBench vs 167 on our v19, same price | the accuracy margin for 6 and 9 | hour eval |
| 8 | In short, our descriptions of options (model template do not touch) | ~1,2× | clockwork + eval |
| 9 | Apprentice 0.8Bdistilled on our scenes | 1,5–2,5×, but −3…−10 p. | week-long |

Paragraphs 1–4 together 6 - optimistically ~2,5× above the current. This is not necessary for the island: the stock is already there. Acceleration is important for T0 (latency) and for future issues such as NPC conversations.

Refused:
- **vLLM** — there is no Qwen3.5 registration for pooling, and the hybrid model prefix cache works in blocks over ~530 tokens;
- **TensorRT-LLM** — no reuse of KV for Qwen3.5  Ampere;
- **W4A16** — nothing on the computational load.

## Work plan

1. ✅ 2026-10-11. **Service decider** ([decider-service/](../decider-service/README.md)): model with cores, two bands, packs by cost, timing, `cancel`, warming up, metrics (`queue_ms`, `infer_ms`, loading). Right now, 1–3 acceleration points.
   - Model - Strands `v1-2610`: it is better than v19 in Russian and in calibration.
   - Deployed to dev-ubuntu (`gothic-decider`, port 47832; `scripts/deploy-gpu.sh decider`, address: `GOTHIC_DECIDER_URL` in `.env`).
   -  Mac delay at 25 requests/s: p95 urgent 47 ms, background 62 ms.
2. ✅ 2026-10-11. **Planner in an AI server** ([server/src/gothic_ai/brain/](../server/src/gothic_ai/brain/), `NpcPlanner`, 28 fake-test decider). All of the following is done.

   Added by simulation results:
   - **No unprovoked inspections are done.** Timer rechecks and the "empty line" signal only go to the model if NPC has a fresh event or desire (`agenda`). Otherwise, the model chooses to "come up and talk" with confidence around 0,25 – there is no use.
   - **The plan of the day goes by its own timer** (`plan_period_s`, near-game-hour). (`agenda`) does not cancel it: NPC reacts with desire every 6–10 c and still thinks about its hour once a period. The plan waits as long as the events are alive (and scripted: they are now answered by scripts), and until NPC does what the schedule dictates the state (of the roster is equal to the state of the current record). Without schedule and playing time, there is no plan. The schedule is asked in the game in the background, again in 10 min (scripts change the routines), after an error - with a pause of 10, 30, 120, 300 s, and not at every check; loading save it resets it.
   - **Thresholds of action**: "see" 0,25, "nod" 0,3, "come and talk" 0,6, the rest 0,5.
   - **Couldown to repeat one act**: "come and speak" no more often than once in 120 s, "nod" - in 30 s Without it, the guard willingly approached 9 once for 30 s a.

   End-to-end verification ([planner_sim.py](../evals/npc-decisions/planner_sim.py)): synthetic island from 288 NPC vs. live service, 60 vs. live service.
   - 3,6 query per second, all answerable for 33–44 ms;
   - 49 checks missed without cause, 33 replay cut off by cooldown;
   -  5 solutions are applied, one on each NPC.

   Solutions seen by the console team `brain`. In the game, they are performed by a bridge (step 3).

   The weak spot is content. With a common menu of options, the model almost always chooses "between" "continue and go and talk.". You need a menu under the type NPC (trader, guard, blacksmith) and voiced SVM-lines. We'll do it with the bridge.

   Initial step plan:
   - levels with hysteresis and limits;
   - importance;
   - merger applications, terms and versions;
   - time-load;
   - budgeting and degradation;
   - decision-making.

   Tests on a fake service.
3. ✅ 2026-10-11. **Bridge** ([Jivat/ai_bridge/npcobserver.cpp](../Jivat/ai_bridge/npcobserver.cpp); [protocol.md](protocol.md#planner-npc-v5)).
   - **New module `npcobserver`.** Communications `npc_roster`, `npc_event`, `npc_act` / `npc_act_result`, `npc_idle`.
   - **Editing in the engine - 3 lines.**  `Gothic::onObservedPerception` signal in `Npc::perceptionProcess`: a copy of NPC perceptions that live on scripts.
   - **Soft action.** Get in line AI in the same way as scripts, and NPC itself returns to routine: native voiced SVM lines, turn, look, animation, come, look away.
   - **On the server.** `GameApplier` translating `npc_act`. The phrases of the hero "hear" NPC closer to 10 m, except for the addressee (`talk.py`).
   - **Verification.**  `SAVE=… SCENARIO=m4 scripts/e2e.sh` scenario on preservation at Xardas Tower: 10 from 10. All soft actions completed, NPC back to routine. Captured NPC tagged and rejects action.  `player_near` event has arrived. The scheduler made 5 requests live decider. Regression: m0 7/7, m2 11/11.
   - **What's turned out along the way:**
     - the bridge only handles messages in the tick of the world, so during the video and pause, the game does not respond. New game with starting dialogues for autotest is inconvenient: check better with saving (`SAVE=`);
     - `player_near`  `npc_roster` must follow, otherwise the scheduler does not yet know NPC and discards the event.
   - **Not done:**
     - there are no events about the abandoned object, about the fact that the hero sat down or lay down: for them there are no perceptions in the engine;
     - no `set_routine` action for long-distance NPC;
     - `approach_talk` — just come and turn around; the first NPC can't speak yet.
4. **Testing the load through the entire chain** on city-saving, parallel to speech recognition: check that Voxtral is not slowing down.
5. **Points 4–6 of acceleration** — necessary.

## Sources

**Games:**
- OpenGothic, `common/world/worldobjects.cpp`, [`objects/npc_perception.cpp`](../Jivat/common/world/objects/npc_perception.cpp); [PR #720](https://github.com/Try/OpenGothic/pull/720);
- script G2 [g2_classic](https://github.com/dosinabox/g2_classic) (`Perception.d`, `AI_Constants.d`);
- [LOD Trader, Game AI Pro slur. 14](http://www.gameaipro.com/GameAIPro/GameAIPro_Chapter14_Phenomenal_AI_Level-of-Detail_Control_with_the_LOD_Trader.pdf);
- [1000 NPCs at 60 FPS](http://www.gameaipro.com/GameAIPro3/GameAIPro3_Chapter34_1000_NPCs_at_60_FPS.pdf);
- [Efficient Event-Based Simulations](http://www.gameaipro.com/GameAIProOnlineEdition2021/GameAIProOnlineEdition2021_Chapter02_Efficient_Event_Based_Simulations.pdf);
- [Unreal Mass LOD](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/MassLOD/FMassSimulationLODParameters), [Significance Manager](https://dev.epicgames.com/documentation/en-us/unreal-engine/significance-manager-in-unreal-engine);
- [Mantella](https://github.com/art-from-the-machine/Mantella-Spell), [CHIM](https://github.com/Dwemer-Dynamics/HerikaServer);
- [Lyfe Agents](https://arxiv.org/abs/2310.02172), [Generative Agents](https://arxiv.org/abs/2304.03442).

**Model servers:**
- [Triton dynamic batcher](https://github.com/triton-inference-server/server/blob/main/docs/user_guide/batcher.md);
- [vLLM scheduler](https://docs.vllm.ai/en/latest/api/vllm/config/scheduler.html);
- [Clipper](https://arxiv.org/abs/1612.03079).

**Acceleration:**
- [strands-decider](https://github.com/strands-labs/strands-decider);
- [GA102 whitepaper](https://images.nvidia.com/aem-dam/en-zz/Solutions/geforce/ampere/pdf/NVIDIA-ampere-GA102-GPU-Architecture-Whitepaper-V1.pdf);
- [PEFT LoRA](https://huggingface.co/docs/peft/main/conceptual_guides/lora);
- [vLLM: cache of hybrid model prefix](https://github.com/vllm-project/vllm/issues/40696);
- [SGLang hybrid](https://pytorch.org/blog/hybrid-models-meet-sglang-more-than-full-attention/);
- [W8A8 INT8](https://docs.vllm.ai/en/v0.19.0/features/quantization/int8/).
