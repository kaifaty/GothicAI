# A neural network for controlling NPCs in Gothic

Study on 13 October 2026. The task is to choose the architecture of a small learning model for combat, tactical movement and obstacle avoidance, taking into account the current LLM, Strands Decider and remote `dev-ubuntu` server with the help of the computer RTX 3090.

**For the first version, I would take a specialized policy network: numerical state signs → small encoder → GRU → choice of acceptable combat action and target.** The initial range is approximately 0,5–2 million parameters, one or two memory layers, total weights for NPC, and a separate memory state for each. Training: first simulate an existing controller and human actions, then recurrent PPO in limited combat scenarios. This is a design choice for Gothic to be tested, not a benchmark-set winner.

**The main alternative candidate — Mamba-2.** The newer architectures are particularly interesting xLSTM and Mamba-3.  Mamba-3 has a significant practical caveat: the official fast step-by-step inference has been tested only for the first time H100. Therefore, starting with the dependence on it on RTX 3090 is more risky than with the development of the new model GRU. [Mamba-3 paper](https://arxiv.org/abs/2603.15569), [formal `step`](https://github.com/state-spaces/mamba/blob/main/mamba_ssm/modules/mamba3.py).

Global Path Search, Physics, Collisions and Animation Performance is Reasonably Keep in the Engine. The neural network selects **how to fight and where to move**, and the engine provides the feasibility of the action.  LLM remains the master intelligence, and Strands remains the fast semantic control layer. No new network by itself replaces a dataset, learning environment, and access to a battle state.

## What's in the project now

The name of the model in the repository is **Strands Decider**, then Strands. She receives a text description of the situation and typed questions, in one pass evaluates the proposed answers. Short reactions during a conversation are arranged as a choice of `voice` category, after which the server selects the finished line. This mechanism is suitable for "aha,"hmm, "gesture and decision to escalate to the LLM. [Description of the service](../decider-service/README.md), [reflexes](../server/src/gothic_ai/brain/reflex.py).

Current backbone already used Gated DeltaNet: integration includes appropriate fused kernels. The question therefore is one of choice **small Specialized Policy for the Numerical State**Not just replacing the usual Transformer on Mamba. The default model and the actual deployed pre-trained checkpoint can differ; for architectural choice, this is irrelevant. [Model engine code](../decider-service/src/gothic_decider/engines/strands.py), [installation kernels](../decider-service/deploy/install.sh).

Measured 20–30 ms cannot be automatically transferred to multi-many combat control NPC.  11 Documented Measurement October – Mac query via Tailscale, one question `react`; the network occupies about 5 ms.  10 urgent p50/p95 queries are 29/31 ms;  40 requests/s are 33/88 ms, and background p95 reaches 188 ms. The existing scheduler is based on 11 requests/s **whole-island**. [Measurements](../decider-service/README.md), [planner](../docs/npc-scheduler.md).

 `fight` is now running `ZS_ATTACK` `flee` — `ZS_FLEE`. Next, the native AI works. `FightAlgo` already knows how to choose movement, rebound, kicks, steps to the sides, block, waiting and turning. This is a natural boundary for connecting learnable tactics. `ArcherAi` shows useful separation: the top controller decides to shoot, and the bottom each frame aims and executes the shot. [Bridge actions](../Jivat/ai_bridge/npcobserver.cpp), [primitive `FightAlgo`](../Jivat/common/game/fightalgo.h), [primitiveness](../Jivat/common/game/fightalgo.cpp), [ArcherAi](../Jivat/common/game/archerai.h).

The main gap now is observations and commands for a new layer. Automatic `snapshot` attached to NPC and `npc_roster` are updated once in 500 ms `npc_views` - once in 1000 ms; snapshot free NPC can be requested separately.  bridge does not have an interface for selecting individual blocks, impact options, or local steering with a mask of acceptable actions. Combat policy will require more frequent numerical observations, animation phases, speed, geometry and newer features action API. The presence of a fast network does not close this gap. [Snapshot](../Jivat/ai_bridge/npccontroller.cpp), [Roster](../Jivat/ai_bridge/npcobserver.cpp), [Views](../Jivat/ai_bridge/npcview.cpp).

## Proposed management layers

```mermaid
flowchart TD
    Audio["Player's speech"] --> ASR["ASR"]
    ASR --> LLM["Big LLM: Talk, Goals, Tools"]
    ASR --> Strands["Strands: reactions, short lines, escalation"]
    LLM --> Goal["Structured purpose, constraints, style"]
    Strands --> Goal
    Strands --> LLM
    Obs["Observations from the game: combat, environment, geometry"] --> Policy["Small neural policy: Tactics and local actions"]
    Obs --> Situation["Brief description of the situation"]
    Situation --> Strands
    Goal --> Policy
    Policy --> Exec["Arbitrator and engine performer"]
    Policy --> Route["Route purpose and preferences"]
    Route --> Search["Staffed search for paths by graph"]
    Search --> Exec
    Exec --> Game["Movement, animations, collisions, combat"]
    Game --> Obs
    Policy --> Events["Events: stuck, target unavailable, new task needed"]
    Events --> Strands
```

Below are the initial frequencies for the prototype, which you need to pick up on attack windows and animations Gothic.

| Layer | Responsibility | When it works |
|---|---|---|
| ASR | Understanding Speech Through Text | The flow of speech |
| Large LLM | Conversation, Intent, Plan, and Complex Tools | On handling and escalation |
| Strands | Social reaction, short line, behavior, necessity LLM | On events and rare inspections |
| Tactical controller | Choosing an opponent, position, skill, local goal | For example, 2–5 Hz and events |
| Fast policy | Blow, block, retreat, step to the side, local bypass | First 10–20 Hz for active combat |
| Executive | Physics, animation restrictions, route traffic | Every play shot |

Tactical and fast controllers can be a single network with different heads. A separate hierarchy of networks should be introduced when measurements show that tasks interfere with each other. The structured goal already sets a slower scale of management.

Example: LLM sets the task "of Show the hero to the monastery, avoid combat, protect him in danger.". Strands it is clear that the situation has become dangerous. Policy chooses a position between the hero and the enemy, blocks the blow and retreats to the available point. Finding a way to get to this point. If the passage is not available, policy reports the event to the top; you don’t need to understand the new text.

The body must have one owner of the control. Prohibitions and admissibility of actions are checked by the engine; combat reaction can interrupt the speaking posture. LLM changes the target asynchronously, without waiting for its response in each battle tick. The memory of the character and relationships remains in the semantic layer, the exact HP, cooldowns and the state of the doors - in the game.

## Comparison of neural network architectures

Here's a time-span comparison policy. Encoder geometry or neighboring NPC can be combined with any of these architectures. Priorities - Engineering Assessment for our project.

| Architecture | The strong side | Limitation for Gothic | Place in choice |
|---|---|---|---|
| **MLP current-state** | The easiest one-way | Can't remember hidden events; quality depends on completeness of signs | Mandatory baseline |
| **MLP  4–8 -based observations** | A short story without recurrent state | The window is limited, the entrance grows with its length | Mandatory baseline |
| **GRU or LSTM** | Compact nonlinear memory, mature runtime | Long sequence training sequentially; memory | **GRU — first-hand**, LSTM — proven alternative |
| **minGRU or minLSTM** | Simple Update, parallel scan in Learning | Simplified gates; big-time training speedup does not guarantee the fastest step | Cheap additional experiment |
| **Mamba-1** | Selective SSM, fixed-state | There are more new options;  RL quality depends on the task and implementation | Historical base |
| **Mamba-2** | SSD, effective sequence learning, constant over the length of history cache | Cache maybe more GRU; the advantage of short step should be measured | **Top SSM candidate** |
| **Mamba-3** | Improved state tracking, SISO/MIMO, design under inference | The official `step` is only checked for H100 | Candidate after kernels test on 3090 |
| **xLSTM** | sLSTM for nonlinear memory, mLSTM for matrix associative memory | More complex kernels and configuration choices; action benchmarks larger than our network | Strong next candidate |
| **RWKV-7** | Recurrent matrix state, generalized delta rule | The main evidence base relates to language models | Second round of research |
| **Gated DeltaNet, KDA, GDN-2** | Associative reading and memory update | The success of long text retrieval does not prove the success of the fight | Second round of research |
| **Small one Transformer** | Clear access to the history window; convenient connections between entities | Temporary cache grows with window, more attention to the latency | A useful comparative candidate |
| **TCN causal 1D CNN** | Limited history and simple feed-forward performance | No memory beyond receptive field | If a short story is enough |
| **CfC and liquid networks** | Working with time dependencies and irregular intervals | Need a separate control benchmark, finished Gothic policy no | For a specific time problem |

Primary primary sources: [GRU runtime](https://docs.pytorch.org/docs/stable/generated/torch.nn.GRU.html), [minGRU](https://arxiv.org/abs/2410.01201), [Mamba](https://arxiv.org/abs/2312.00752), [Mamba-2](https://arxiv.org/abs/2405.21060), [Mamba-3](https://arxiv.org/abs/2603.15569), [xLSTM](https://arxiv.org/abs/2405.04517), [RWKV-7](https://arxiv.org/abs/2503.14456), [Gated DeltaNet](https://arxiv.org/abs/2412.06464), [Kimi Linear](https://arxiv.org/abs/2510.26692), [GDN-2](https://arxiv.org/abs/2605.22791), [TCN](https://arxiv.org/abs/1803.01271), [CfC](https://arxiv.org/abs/2106.13898).

**GNN  attention by entities solves the other part of the problem.** They help to represent the relationship between multiple adversaries, allies, obstacles or points of the graph. You can use entity attention → GRU  graph encoder → Mamba. For the first version, a total MLP is sufficient for each visible entity and pooling; complication is justified if policy is confusing or poorly coordinated in the group. AlphaStar used entity encoder and recurrent memory together. [AlphaStar](https://deepmind.google/blog/alphastar-mastering-the-real-time-strategy-game-starcraft-ii/).

## Why Mamba doesn’t automatically become a winner

Mamba-2 published by 31 May 2024 of the year. Its SSD formulation and acceleration relative to the first Mamba are useful primarily for sequence computation.  2–8 claims are related to SSM core in their conditions. For our task, one new shot of the game should update the memory and immediately give the action. GRU it does this without going through history again. [Mamba-2](https://arxiv.org/abs/2405.21060).

When the network is small, it is important to start kernels, data transfer, packet, queue and network. Asymptotic advantage on thousands of tokens may have little effect on policy with one new state vector. This is the reason to compare architectures on a real interface Gothic.

### Relevance of Mamba-3 and support 3090

Mamba-3  16 published on March 2026 and presented at ICLR 2026. It changes the recurrent update, uses the complex state and MIMO formulation; the authors show improvements in state tracking and language tasks. The decode benchmark uses their **H100, batch 128, model 1,5B, width 2048**. These figures are not tiny policy scores 3090. [Full text, 4.4 section and annex G](https://arxiv.org/html/2603.15569v1).

Official `Mamba3.step()` contains a warning "Only tested on H100"and use CuTe DSL.  Mamba-3 implementation in Flash Linear Attention imports the same step kernel. This is **not prove incompatibility with 3090**, but support for the desired mode cannot be considered confirmed. First, you need a little one smoke test recurrent inference on the server, including consistency `forward` and `step`. [Official code](https://github.com/state-spaces/mamba/blob/main/mamba_ssm/modules/mamba3.py), [FLA layer](https://github.com/fla-org/flash-linear-attention/blob/main/fla/layers/mamba3.py).

### Permanent memory can be very large

Below is the calculation for the selected sizes, **not measuring or comparing the same quality**. Only cache is counted, without weights and runtime.

| Example of model | Cache one-off NPC |
|---|---:|
| GRU, 2 layer, hidden 256, FP32 | 2 KiB |
| Mamba-2, 2 layer, width 256, expand 2, head 64, state 64, FP32 | 256 KiB SSM state plus convolution cache |
| Transformer, 2 layer, width 256, 64 window, conventional MHA, FP16 | 128 KiB KV cache |

Formulas: GRU — `layers × hidden × bytes`; Mamba-2 — `layers × heads × head_dim × state_dim × bytes`; common Transformer — `2 × layers × window × width × bytes`. For 300 NPC, the Mamba cache is about 75 MiB. This is a moderate volume, but shows that constant memory means independence from history length, not less memory at any settings. [Mamba-2 allocation](https://github.com/state-spaces/mamba/blob/main/mamba_ssm/modules/mamba2.py).

### What do the new recurrent models offer

minGRU/minLSTM it simplifies gates and allows you to parallel scan. Their loud learning accelerations are obtained on T4 and long sequences, with separate implementations of the compared sequences RNN; it is not a promise of superiority optimized single-step GRU. It should be included as an inexpensive experiment. [Were RNNs All We Needed](https://arxiv.org/html/2410.01201v3).

For xLSTM, there is a action-model **A Large Recurrent Action Model**, ICLR 2025: comparisons on Atari, Procgen, robotic and other tasks. But these are models 16M–206Mand the delay measurements are made to A100. The result supports xLSTM research, especially sLSTM, but does not establish our superiority 1M policy.  sLSTM CUDA kernels requires compute capability from 8.0 and provide architecture 8.6. [LRAM](https://arxiv.org/abs/2410.22391), [xLSTM runtime](https://github.com/NX-AI/xlstm).

CfC — A useful individual candidate if observations come at irregular intervals. Unlike the Liquid Time-constant Networks, CfC avoids ODE solver numerical and explicitly uses time in the update. That's an advantage over ODE-based model, not the acceleration of the GRU. First, check out the regular GRU with `Δt` at the entrance; continuous-time the model does not compensate for outdated surveillance. [CfC, Nature Machine Intelligence 2022](https://www.nature.com/articles/s42256-022-00556-7), [code](https://github.com/raminmh/CfC).

RWKV-7, KDA  GDN-2 develops matrix memory and updates delta rule. GDN-2 — fresh work from May 2026 year. The results are mainly language modeling and retrieval.  numeric combat policy has no reason to choose them before GRU/Mamba-2. When choosing a implementation, you also need to check the license NVIDIA GDN-2 repository uses a NC license FLA – a separate MIT implementation. [RWKV-7](https://arxiv.org/abs/2503.14456), [KDA](https://arxiv.org/abs/2510.26692), [GDN-2 paper](https://arxiv.org/abs/2605.22791), [GDN-2 repository](https://github.com/NVlabs/GatedDeltaNet-2), [FLA](https://github.com/fla-org/flash-linear-attention).

Recurrent status does not guarantee accurate storage of any history. Theoretical constraints depend on the specific type of transition, gates, and arithmetic; early diagonal SSM results cannot be transferred to newer models. For Gothic, the practical consequence is simple: accurate counters and known facts are transmitted from the engine, and hidden state is used for temporal regularities and incomplete perception. [The Illusion of State](https://arxiv.org/abs/2404.08819), [On the Expressiveness of State Space Models via Temporal Logics, 2026](https://arxiv.org/abs/2601.19467).

## What game studies confirm

| Work | The authors' results | What's portable in Gothic |
|---|---|---|
| **Human-like Bots for Tactical Shooters**, modl.ai and Riot Games, 2024/2025 | Radiation sensors and structured features → CNN/dense → LSTM; minimum model of 628 thousand parameters. Inferencing 1,95 ± 0,35 ms per i7-10700KF; BC  48,6 hour human game | Small network with memory and gaming sensors – realistic design. Minimum option is the fastest; larger models are better in terms of similarity metrics of behavior. This is not 3090 or a remote full cycle measurement. [Paper](https://arxiv.org/html/2501.00078v1) |
| **MLMove**, 2024 | Entity Transformer manages the movement of ten players CS:GO. One request - median 6,9 ms Intel 8375C; called once in 125 ms. Shooting and shooting remain the rules | Spatial attention hybrid performance is useful.  0,5 ms claimed on game pitch - amortised time, not latency request. Training limited to Dust2 and post-bomb phase; bot is assessed in Retakes. [Paper](https://arxiv.org/html/2408.13934v1) |
| **AMD Schola BT+RL**, preprint 2025 | BT switch off skills; MLP width 64, depth 2; 2–12 millions of steps. Against aggressive opponent win rate BT 0,59, hybrid 0,53, monolithic curriculum 0,41 | Modular skills help manage complexity. Neural network does not have to exceed quality scripted AI. [Paper](https://arxiv.org/html/2510.14154v1) |
| **OpenAI Five**, 2019 | Structured observations, LSTM, PPO, self-play partly scripted mechanics |  recurrent actor, a choice of structured actions and a pool of opponents are useful. Model 159M the scale of the training is not suitable for us. [Paper](https://cdn.openai.com/dota-2.pdf) |
| **AlphaStar**, 2019 | Entity representation, recurrent core, imitation and multi-agent RL | To separate the representation of entities, memory and action heads; target accessible. The full stack is too big for our first version. [Description of authors](https://deepmind.google/blog/alphastar-mastering-the-real-time-strategy-game-starcraft-ii/) |

 **Memory Gym, JMLR 2025** GRU is substantially exceeds Transformer-XL on endless memory tasks,  Transformer-XL wins only with additional tasks reconstruction objective. This shows that architecture and learning mode work together; the modernity of the model does not determine the winner. [Memory Gym](https://www.jmlr.org/papers/v26/24-0043.html).

Direct comparative preprint **RLBenchNet** use PPO with MLP, GRU, LSTM, Transformer and Mamba. His "Mamba is faster in 4,5 times" refers to the training throughput. Average inference latency in the table: GRU 0,971 ms LSTM 1,006 ms, Mamba 1,304 ms Mamba-2 1,489 ms, on A5000/Xeon. Moreover, the authors acknowledge the lack of correct Mamba state reset between episodes and the possible leakage of information. Therefore, the work is useful as a preliminary guideline, but not enough to choose a winner;  ICLR 2026 acceptance status not confirmed. [RLBenchNet, section 3.1, 4.5, 4.8](https://arxiv.org/html/2505.15040v1).

## Specific network for the first prototype

**Project configuration:**  actor for people with conditioning in weapons, skill and style; separate policy for a significantly different monster mechanics, you can add later. The first task is to limit the duel with melee weapons.

```text
Yours NPC                  → small MLP ─────────────┐
Visible entities           → shared MLP + pooling ──────┤
Local geometry        → rays/features encoder ────┼→ MLP → GRU 256
Task and style            → categorical embeddings ───┤           │
Previous action and Δt  ────────────────────────────┘           ├→ primitive
                                                                 ├→ target
                                                                 ├→ locality
                                                                 ├→ steering
                                                                 └→ value, learning
```

Starting dimensions: hidden MLP 64–256, GRU hidden 256, first one layer; 8 nearest Relevant Entities with Masks; 16–32 ray or other compact set of obstacles. The range of 0,5–2M parameters is the experimental budget, it must be specified according to the final input scheme. Game picture and text tokens in a fast cycle are not needed.

We also keep the goals for the selection ** embeddings entities up to pooling**. Scorer, conditioned  GRU and action, evaluates each valid goal; ID used to compare the answer to the object of the game. One pooled view does not retain a binding to a particular opponent. In the first duel, the target can be fixed and this head added when moving to multiple opponents.

### Observations

| Group | Signs for the first version |
|---|---|
| Same as himself NPC | HP, weapons, skill, speed, direction, current primitive, attack/recovery phase, interruptibility |
| Opponent | Relative position and speed, distance, direction, visibility, weapon, observed phase of swing/block |
| Circumstances | Nearest walls and free directions, height difference, support availability, current route point |
| Task | `fight`, `protect`, `retreat`, `follow`, target ID, permissible zone, restrictions on aggression |
| Style | Courage, aggressiveness, desired distance, skill level |
| History | Previous action and result actually taken, time since the last event, `Δt` |

Coordinates – predominantly relative to NPC, values normalized, missing entities masked. Don’t pass on a character’s absolute ID as the only way to learn their behavior. This ID allows you to remember specific duels instead of mechanics.

You need to define an honest boundary of perception: policy should not see a target behind a wall just because the engine knows its coordinates. The last known position and the time of its observation may come from external memory. If privileged observations is used for critic in training, actor in production should receive the same available set of features as during training.

### Actions and limitations

The first policy chooses from ready-made primitives `FightAlgo`: approach, rebound back, step to the side, kick, block, turn, wait. Here the rebound is short `MV_JUMPBACK`/`MoveBack`; long-term tactical retreat will require separate movement control, `RUN_BACK` is noted as TODO. Primitives exist inside the engine, but they still need to be put through a new one API. The specific list and duration depend on the executive interface. The network does not calculate the position of each joint and does not retrain animations.

Action mask eliminates really impossible options: a block without the right weapon, a blow in an incompatible phase of animation, a disappeared target, movement through impassable geometry. Strategically unsuccessful but acceptable actions remain for learning. After the response, the engine rechecks the admissibility: the world could have changed during the request.

 `action` and `target` heads must be considered for their relationship. You can’t independently choose a strike and an inappropriate target. A simple option is to evaluate the set of acceptable pairs `(primitive, target)`;  conditional heads and the other masks.  PPO mask must be the same for sampling and the calculation log-probability. [Invalid Action Masking](https://arxiv.org/abs/2006.14171).

The initiated strike or movement has conditions of termination and interruption. Re-selecting a team every tick doesn't have to reset animation. For new tasks, you can use skills with explicit initiation, termination and interrupt conditions - a temporary level abstraction options. [Options framework](https://www.sciencedirect.com/science/article/pii/S0004370299000521).

## Navigation and circumvention of obstacles

 `World::wayTo` now selects the available starting point, and `WayMatrix::wayTo` looks for a route by the link graph based on the length of the link. There is already a transition to waypoint pathfinding in combat, with the NPC barrier between the target and the target. It's an existing useful performer. [World navigation](../Jivat/common/world/world.cpp), [WayMatrix](../Jivat/common/world/waymatrix.cpp), [battle](../Jivat/common/world/objects/npc.cpp).

For Gothic, it makes sense to separate three tasks:

1. **Choosing appointments and preferences.** Policy decides to take a side position, retreat to an ally, bypass a dangerous area or stay close to the hero.
2. **Global route.** Staff search builds path on available graph. Later, the network can rank candidate points or add non-negative values of dangerous edges.
3. **Local execution.** Engine follows route, checks collisions; policy helps you choose the side of the bypass, recover from getting stuck, give way to another NPC.

Use the information available to assess the risk NPC. The base geometric value remains positive; adding a threat changes the task of the search, but does not mean that the network guarantees the optimal or achievable path.

Neural A* - Example of training guidance retaining the search procedure rather than replacing the card with one recurrent net.  Ubisoft Study on RL Navigation Useful for Complex Ability such as Jumping and Teleportation; the result does not mean that the normal Gothic route should be learned from scratch. Recast/Detour  path queries and crowd avoidance are separated, but its connection would require geometry integration. [Neural A*](https://arxiv.org/abs/2009.07476), [Deep RL for Navigation in AAA Video Games](https://arxiv.org/abs/2011.04764), [Recast/Detour](https://github.com/recastnavigation/recastnavigation).

## How to teach policy

### Environment and data

Prior to long-term learning, you need reproducible scripts, reset, fixed step or exact timestamps, terminal flags and a log of actually performed actions. Main Trajectory: `(observation, valid_actions, requested_action, accepted_action, outcome, next_observation)` plus task and episode versions.

For PPO, additionally save log-probability **selected policy action**, mask and version behavior policy. `accepted_action` the report states that the performer did the actual work, but does not replace sampled action in the calculation PPO ratio. If the engine rejects the command or switches to fallback, you can’t record the action of native AI as if it was chosen by the network. Use these episodes separately for BC/assessment or explicitly model rejection, delay, and fallback as part of a learning environment.

Write is native combat AI, specifically specified scripted opponents and human control, if available this method of markup. Talk logs and LLM toolcalls do not contain sufficient demonstrations of block or obstacle bypass moment.  LLM itself is more useful for generating scenario descriptions and high-level verification tasks than as a teacher of each battle tick.

You cannot accidentally mix adjacent frames of a duel between train and the test. Separation – by encounter, position on the map, enemy, weapons and individual passes. We also need states after our own mistakes policy: leaned into the corner, lost the goal, was between opponents.

### Sequence of learning

1. **Behavioral cloning.** Learn MLP with short stack and GRU with the same demonstrations. Check the quality of the entire duel and route, not just the coincidence of individual actions.
2. **DAgger readily available teacher.** Learner visits new states, the teacher marks them. This helps correct the accumulation of errors and the shift of distribution relative to the original demonstrations. [DAgger](https://arxiv.org/abs/1011.0686).
3. **Recurrent PPO.** First, going out on the distance, then defense, attack and duel; after that several opponents, different types of weapons, close passes and escorts. PPO optimizes rewards in the environment; GRU/Mamba —  policy architecture is different levels of choice. [PPO](https://arxiv.org/abs/1707.06347).
4. **Pool of opponents.** Native AI, scripted styles, old checkpoints and current policy. Only latest-vs-latest can give a narrow strategy and forgetting former opponents.
5. **Complicating memory.** For BC, use a shared dataset. For on-policy PPO, each network collects its own rollouts under the same scenarios, seeds and interaction budget; compare minGRU, Mamba-2then xLSTM small Transformer. Complicating observation encoder separately from temporal backbone.

Recurrent PPO must be trained on sequences with correct hidden states and reset at episode boundaries. Neighboring steps cannot be arbitrarily mixed as independent strings. You can start with the 32–64 steps and burn-in training snippets, increasing the horizon for the observed memory errors. A short piece of learning does not guarantee a good memory for minutes.

### Awards and playful credibility

Basic rewards: task success, survival, useful damage done and received, progress to the goal, penalty for prolonged stuckness. Check endless evasion, standing for survival, hitting the wall, fluctuating between goals and exploiting animations.

Reward for each switch or hit attempt can stimulate spam. Progress along the route is better considered relative to the agreed goal and geometry, so that running in a circle does not give infinite benefits. The ratios should be selected according to scenarios, not considered universal.

"Smart NPC"for the game is not equal to the maximum win rate. Set the skill level and style through inputs, available actions and reaction delay. A guard, a coward and an experienced fighter can use common weights, but different weights are not available conditioning. Biography and relationships do not need to be encoded in hidden state body.

### Budget of training

The biggest unknown is the rate of experience generation. If one game gives 10 solutions/s for one trained agent  1 million transitions is collected by **27,8 hour**, 10 million – **11,6 day-day**, excluding reset and updates. This is an arithmetic example, not a requirement for a sufficient dataset. In several active agents, transitions is summed up, but it can be correlated.

A separate technical step is required to measure simulator steps/s and verify the accelerated or headless mode. A simple combat simulator can speed up the start, but the final check is needed in the real Gothic: the exact durations of animations, hitboxes, walls and interrupts are important. According to the current rules of the project, you can not just run many copies of the game in parallel Mac.

Sample Factory the throughput environment is highly useful, but its published FPS is not a prediction for the future of the environment Gothic. For the first prototype is quite clear PPO implementation tested sequences, masks and reset. V SB3 staffed RecurrentPPO and MaskablePPO you cannot automatically combine MaskablePPO supportive recurrent policies. [Sample Factory](https://proceedings.mlr.press/v119/petrenko20a.html), [RecurrentPPO](https://sb3-contrib.readthedocs.io/en/master/modules/ppo_recurrent.html), [MaskablePPO](https://sb3-contrib.readthedocs.io/en/master/modules/ppo_mask.html).

## Accommodation and delay

A single read-only snapshot of `nvidia-smi` 13 October 2026 around **12:50 MSC**: RTX 3090, total 24576 MiB, occupied by 22081 MiB, free 2044 MiB, utilization 100%. It shows the state at the time of the request, not the steady load. Therefore, it is impossible to plan training based on "four free gigabytes".

Actor the 2M parameters have only about 4 MB weights in FP16/BF16,  CUDA context, allocator, activation and kernels take up additional memory. In training, gradients, optimizer state and sequence buffers are added. Even if you're in VRAM policy may worsen ASR/TTS competition GPU.

All models are executed on `dev-ubuntu`. For such a small network, it makes sense to compare **CPU server** and RTX 3090: in the modl.ai/Riot study, small networks were sensitive to the problem of the network GPU overhead. This is not a proposal to run a model on Mac. The choice of the execution site should be done on the basis of complete delay and impact on existing services, not on the number of parameters. [Tactical shooter paper, inference measurements](https://arxiv.org/html/2501.00078v1).

The complete reaction is formed from:

```text
expectation + serialization + network + line
+ inference + play-ticking + teamwork
```

When observed once in 500 ms, the gain from 2 ms to 0,5 ms on the model almost does not solve the block problem. The 10–20 Hz state update also adds to 50–100 ms waiting for the next shot; critical events such as the beginning of the swing should be sent additionally. Higher frequency to choose after measuring real battle windows.

The service requires total weights, separate recurrent states NPC and short batches of active fighters. Gather all ready NPC one request is more useful than making a separate one RPC each. Unlike the background semantic queue, the fast circuit doesn’t have to wait tens of milliseconds for a big one batch.

 policy tick needs active NPC near combat. Distant characters continue to live according to routine; the limit of active fighters and the decrease in frequency during overload are determined by the full cycle budget.

The team pack contains `npc_id`, Generation/Episode, `observation_seq`, `goal_version`, Relevance Term and action. Overdue command does not apply. When reset, death, world loading, or generational change, memory is reset. Lost answers and cancellations should not dissynchronize the story: the following snapshot reports the last actually taken action.  hidden state update should be sequential and idempotent over `observation_seq`: repeat RPC does not update memory a second time, the old generation response does not replace it.

When you skip deadline, the performer brings the current permissible primitive or passes the choice of the next action to the family AI. Owner switching cancels legacy neural commands and saves animation lock; two queues should not be managed simultaneously NPC. Repeated block on the outdated state is more dangerous than the failure of the decision. The current 600 ms window for semantic threat takeover is not suitable as a timeout low-level battle layer. [Threat fallback](../Jivat/ai_bridge/npcobserver.cpp).

## How to Choose a Winner by Experiment

First, there are four models: MLP with current state, MLP with stack, GRU, Mamba-2. Next: minGRU, xLSTM and Transformer with window 32/64. Mamba-3 add after checking the step-by-step runtime to 3090. For comparison, record encoder, actions, environment and evaluation conditions;  BC dataset, on-policy rollouts with the same budget. Give each architecture a reasonable setting, not just someone else's default hyperparameters.

| Verification | What to measure |
|---|---|
| ensemble | B1/8/32, warm p50/p95/p99, cold start separate, dedicated and reserved memory |
| Complete cycle | Observation-to-accepted-action and event-to-applied-action, age of the image, missed deadlines |
| Joint loading | The same metrics for ASR, TTS and Strands; delaying existing services |
| Fight | Winning on equal terms, damage, successful defenses, task execution, repeatable exploits |
| Navigation | Share of goals achieved, time, track length, stuck rate, recovery and collisions |
| Transfer | Unknown positions, opponents and weapons; closed door, crowd, loss of visibility |
| Memory | Enemy missing around the corner, repetitive tactics, revamped task, long episode |
| Player perception | Likelihood, diversity, lack of dishonest omniscience and twitching |

For the prototype, you can put ** p95 target of own model step to 5 ms** and **from ready observation to command acceptance to 20 ms** at the specified load. These are criteria for design, unmeasured results. Total event-to-action delay will be greater due to sampling and game tick; the limit is determined by the mechanics of the battle.

Use a few things seeds and enough episodes to make a slight difference win rate was not an accident. Compare not only models with the same number of parameters, but also the best quality with the same number of parameters latency budget. If MLP with the stack is already solving the problem, you don’t need to add memory for the name. If GRU passes the criteria, the next step is new skills and data, not a mandatory change backbone.

## Stages for our project

1. **Battle Contract and Measurement of the Environment.** Frequent observations, primitives, masks, command confirmation, trajectories recording, reproducible reset. Check the possibility of accelerated collection of experience.
2. **One melee duel policy.** MLP  GRU, BC on native AI/demonstrations. First shadow mode, then run in a separate script.
3. **Refining behaviour.** DAgger and recurrent PPO; new adversaries and conditions; plausibility control and exploits.
4. **Comparison backbone.** Mamba-2 same-scenario; minGRU and xLSTM as required.  Mamba-3 Testing with a Small Experiment.
5. **Navigation skills.** Local position, bypass, stuck recovery, maintenance and tactical cost of the route over the standard search.
6. **Integration of layers.**  LLM/Strands goals, single body arbiter, interruption of conversation threat and active budget NPC.

Complete retraining of physical motor skills, large world models or all NPC of the island is not a condition for the first useful result.

## When other approaches are needed

**DreamerV3 and Mamba world models** it is useful if real-world interactions are very expensive and the dynamics model can help learning. DRAMA  Mamba world model on Atari100k, but this is not proof of Mamba 's superiority as a combat vehicle actor. This stack adds learning, imagination and prediction errors. First you need to get a working controller with the present engine state. [DreamerV3, Nature 2025](https://www.nature.com/articles/s41586-025-08744-2), [DRAMA, ICLR 2025](https://proceedings.iclr.cc/paper_files/paper/2025/hash/bc968adbdff4a2551649d464b83f264a-Abstract-Conference.html).

**Decision Transformer large action models** it is more interesting with a rich dataset of various trajectories. They don’t create the missing examples. **Diffusion Policy** it is well motivated for continuous multimodal movements, but iterative action chunks generation adds complexity to the small range of options attack/block/move. [Decision Transformer](https://arxiv.org/abs/2106.01345), [Diffusion Policy](https://arxiv.org/abs/2303.04137).

**DeepMimic and AMP** are physically simulated motor skills and motion priors. If the goal is ever to "teach the body how to move its joints," you’ll need a articulated physics environment and more action space. To select existing Gothic animations, this step is not required. [DeepMimic](https://arxiv.org/abs/1804.02717), [AMP](https://arxiv.org/abs/2104.02180).

## Solution

**First training MLP/entity encoder + GRU-256 + masked action heads, approximately 0,5–2M parameters, BC → recurrent PPO.** Large LLM sets tasks, Strands leads fast semantic reactions, the new policy controls combat tactics and local actions, the engine retains execution and global navigation.

**Mamba-2 — comparatively strong candidate; xLSTM — next candidate for complex memory; Mamba-3 — research variant after verification kernels.** There is no evidence that Mamba is faster or better than GRU in Gothic on 3090. The main confidence is in layer separation and structured observations;  backbone is selected by measurement.

**Next PostNext Work: observation/action interface and Dueling Dateset.** They allow you to check all of these architectures without rewriting the rest of the NPC intelligence.
