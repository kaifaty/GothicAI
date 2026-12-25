# NPC Social Simulation Policy Architecture

**Date:** 2026-12-15
**Status:** Phase 1 (`society-core` S6-a) implemented on `feat/society-s6a-social-core`; roadmap expanded with Stage 1.5 (Society Lab) & Stage 1.6 (Macro Institutions & Emergent Quests); detailed research in [`economy-and-society-research.md`](economy-and-society-research.md)
**Codebase foundation:** [`docs/society-sim.md`](../../../docs/society-sim.md), [`OpenGothic/common/society/`](../../../OpenGothic/common/society/README.md), [`OpenGothic/common/nets/smallnet.h`](../../../OpenGothic/common/nets/smallnet.h), [`reports/engine/2026-12-04-society-1m-scale/README.md`](../../engine/2026-12-04-society-1m-scale/README.md), [`decider-service/README.md`](../../../decider-service/README.md)

---

## 1. Goal, Constraints, and Locked Baseline

Design and build a **fast, self-contained C++ neural policy stack** over `society-core` so the world feels alive and runs its own social and economic life across both Khorinis (~370 humans / 1 053 NPCs) and multi-region scale (**1 000 000 individual residents at 120 FPS**, `p99 ≤ 8.33 ms`, already validated for routine/teacher simulation in [`2026-12-04-society-1m-windowed`](../../engine/2026-12-04-society-1m-windowed/README.md)).

### Locked design decisions (2026-12-15)

1. **Zero LLM under the simulation hood.** All autonomous world behavior executes in deterministic C++ and compact `SmallNet` policies over **finite typed interfaces**. Local (`Gemma`) and cloud (`Sol`) LLMs connect **only when the player is in frame** (dialogue, rare high-salience voiced scenes, validated `Patch` writes).
2. **Complete retirement of `Strands Decider 2B`.** `gothic-decider` (`Qwen3.5-2B`, 4.7 GiB VRAM, 30–100 ms/req) is temporary and will be deleted once `SocPolicy` + `ReactPolicy` match or exceed it on the 76+ reference scenes and E2E regressions.
3. **All NPCs are simulated equally.** There are no static "plot-immune" exemptions from daily life (`protected.json` is retired as a simulation ban). Guards, mages, faction leaders, and quest characters are living NPCs; engine safety is enforced solely by the runtime body arbitrator during active player dialogues, cutscenes, or active script escorts.
4. **Universal shift/duty system (`DutyGroup`).** Guard posts are simply one instance of a generic profession/shift mechanism reusable for any role with duties (guards, mages, mercenaries, merchants, innkeepers, craftsmen, and non-Khorinis world packs).
5. **Baseline needs & personality:**
   - **Needs:** `food` (bound to `gold` + `food_stock`), `thirst` (wells/springs/water carriers/tavern drinks), `sleep`, `hygiene` (washing at basins/wells/rivers/bathhouses — class-sensitive social filter & health factor), `relief` (tied to intake, routed to latrines/secluded cover — drives `DistrictSanitation`), `illness` (lightweight status from contaminated water/poor sanitation, cured by rest or `Potions`), situational `safety` (threat/night/violence driven, not a linear timer), paired `social` (with a specific NPC, not an empty point), `livelihood` (work → income/goods), `leisure`, `faith`.
   - **Personality & mood:** all 6 character scales (`greed`, `honesty`, `courage`, `talk`, `pushy`, `strangers`) modulate decisions via FiLM, plus a derived scalar `mood`.
6. **Offline distillation teacher:** **Astra 6.3** (offline only, zero runtime LLM calls).
7. **World-first viability & engine-free Society Lab:** Policies are trained and stress-tested over **abstract numeric worlds** (`society-world` v3 graphs with zero 3D/engine overhead) across **multi-year horizons (1–10+ game years)** under strict resource conservation (`strict_economy`). When a real game map (such as Khorinis) exhibits structural collapse or unmet needs, we fix the **world** (add food sources, beds, workstations, trade links, roles) rather than adding brittle workarounds to the society model.
8. **Collective institutional problem-solving & emergent quests (fog of war + autonomous world):** Authorities/guilds (`Institution`) detect real societal symptoms (food deficit, price spikes, tax drop, `Belief` complaints) without omniscience, diagnose unknown root causes via `Investigate`, and act on `WorldSite`s (reallocate labor, clear threats, open `Potential` food/housing sources). Open problems surface as real `Task`/quests for the player with visible simulation impact upon resolution — and if the player ignores them, the institution still attempts to solve them autonomously (slower, costly, with failure risk). Leader personality bias and inter-institution political rivalry follow in v2.

---

## 2. Why This Architecture (Literature & Engine Audit)

| Component | Design choice | Rationale & trade-offs |
|---|---|---|
| **Entity & action representation** | Single-stage unified candidate pointer (`X_opt[K × F]`, `K ≤ 32`, hard-masked) with `O(K)` Query-Guided Set Pooling | Avoids `O(K²)` full self-attention (AlphaStar / Neural MMO style costs 2–5M MACs = 200–800 µs on 1 CPU core) because pairwise `(self, target)` features are read in `O(1)` from `RelationSlot`. Beats two-stage `Intent → Target`, which picks intent blind to nearby people/distances. |
| **Personality conditioning** | Shared population weights + **FiLM** (`γ ⊙ LN(h) + β`) from the 6 trait scales | Proven in Persona-Conditioned Shared Policies (PCSP): multiplicative gating separates characters cleanly (e.g., `honesty` gates theft, `courage` scales threat, `greed` scales `help` vs `gold`) without per-archetype models. |
| **Recurrent temporal memory** | **`minGRU`** (`z_t = σ(W_z x_t)`, `h̃_t = W_h x_t`, `h_t = (1 − z_t) ⊙ h_{t-1} + z_t ⊙ h̃_t`) with `log1p(dt_minutes)` input, stored in a **cold buffer** (`fp16` for dim 64 or `int8` for dim 128 = **128 B/resident**) | Preserves multi-step intent and failure memory (confirmed necessary in `ForageWorld` and POMDP RL), cuts per-step recurrent compute ~9× vs classic `GRU-128` (`8K–16K` MACs ≈ **1–2 µs**), enables parallel-scan training without sequential BPTT (as in PufferLib 4.0), and keeps hot state ≤ 200 B. Ablated across `dim = 0 / 64 / 128`. |
| **Runtime scoring** | **Pure neural network** (no runtime heuristic `teacherScores` lookahead) | Hard C++ masks guarantee legality; dropping lookahead makes neural inference **faster than the current C++ teacher** (37.8 ms for 2 004 mass-shift events in [`million-at-120.md`](../../engine/2026-11-27-mass-far-sim/million-at-120.md#L61) drops to ~24 ms on 1 thread / ~2.4 ms on 10 threads). |
| **Training paradigm** | 4-phase: C++ Social Teacher → BC + DAgger → **Astra 6.3** offline distillation → Trait-conditioned **KL-PPO (MARL)** | Prevents pure-RL reward hacking and homogeneous collapse (Neural MMO / AI Economist / Melting Pot) via SVO trait-shaped rewards, drive-drop gating, hard masks, and `-β · KL(π || π_prior)`. |

---

## 3. System Topology: `SocPolicy`, `ReactPolicy`, and LLM Isolation

```mermaid
flowchart TB
    subgraph Core["C++ society-core (1K – 1M NPCs, zero LLM)"]
        State["Compact World State<br/>Hot ≤ 200 B + Cold minGRU + Sparse Relations / Beliefs / Tasks"]
        Menu["Deterministic Menu Builder<br/>K ≤ 32 typed Options + Hard Masks"]
        SocNet["SocPolicy (.socnet v2)<br/>FiLM-SetPointer + minGRU · ~35K params · 10–18 µs SIMD"]
        Apply["Event Executor<br/>Atomic transitions · Economy · DutyGroup · Paired Protocol"]
        State --> Menu --> SocNet --> Apply --> State
    end

    subgraph Near["Player Bubble (≤ 60 m, live bodies)"]
        Stim["Engine Stimuli<br/>noise, threat, enter_room, speech, trace_found"]
        ReactNet["ReactPolicy (.socnet v2)<br/>~15K params · < 15 µs SIMD<br/>(fully replaces Strands Decider 2B)"]
        Stim --> ReactNet
        ReactNet -- "react / posture / gesture / interject" --> Body["OpenGothic Body Arbitrator"]
    end

    subgraph FrameLLM["Only When Player Is In Frame"]
        Gate{"escalate ≥ threshold<br/>or active dialogue?"}
        LLM["Gemma 4 12B / Sol<br/>dialogue, rare voiced scenes, director"]
        PatchVal["Patch Validator<br/>rights, budget, seq check"]
        ReactNet -- "escalate ∈ 0..4" --> Gate
        Gate -- "No (95%+ events)" --> Body
        Gate -- "Yes (+ Budget)" --> LLM
        State -. "Read-only projection<br/>(needs, mood, relations, beliefs)" .-> LLM
        LLM -- "Finite Patch commands" --> PatchVal --> Apply
    end
```

### 3.1. Single Body Arbitrator (strict priority order, top to bottom)

1. **Story / Cutscene** — active script cutscene or active script escort (`ZS_GUIDE`, `ZS_FOLLOW`).
2. **Combat / Immediate Threat** — `Society::Combat`, native `FightAlgo`, or urgent threat reaction from `ReactPolicy`.
3. **Active Player Dialogue** — `TalkDesk` holds the body until the conversation ends.
4. **`ReactPolicy`** — short 2–15 s micro-reaction near the player (turn toward noise, greet, gesture, step away).
5. **`SocPolicy`** — active social primitive, task, duty shift handoff, or need-driven activity.
6. **`Routine`** — baseline `TA_*` schedule.

`SocPolicy` never interrupts tiers 1–4. When tiers 1–4 release the body, `society-core` receives a `resumed` event and re-evaluates cleanly.

### 3.2. `SocPolicy` Forward Pass (`FiLM-SetPointer + minGRU`, `D = 64`)

Feature encoding lives strictly in C++ (`OpenGothic/common/society/encode.cpp`, `feature_version = 2`), shared bit-for-bit by the engine, `gothic-society-day`, and `VecSociety`.

- **`x_self` (~52 floats):** time (`sin`, `cos`), `log1p(dt_minutes)` since last decision, 6–7 needs × 4 (`level`, `active`, `decay_h`, `rate_h`), `mood`, `safety_threat`, `log1p(gold)`, `food_stock / 4`, `goods_stock / 4`, affordability flag, guild/role encoding, current activity flags (`moving`, `chosen`, `elapsed`, `remaining`, `anchor`, `on_shift`, `shift_left`), active task urgency, last-3 action summary.
- **`x_ctx` (~12 floats, fixed local summary — no quadratic entity attention):** `outdoors`, `night`, local crowd count, nearby acquaintances count, nearby guards count, nearby witnesses count, active local threat/fight flag, distance to nearest shelter.
- **`x_persona` (6 floats):** normalized `[-1, +1]` `[greed, honesty, courage, talk, pushy, strangers]`.
- **`X_opt` (`K × F_opt`, `K ≤ 32`, `F_opt ≈ 48` floats) + `mask[K]`:** encoded and evaluated **only for `mask[j] == 1`** (typical `K_valid = 8–18`). Fields:
  - `action_type` one-hot (12 types),
  - geometry & cost (`travel_min`, `return_min`, `far_back`, `duration_min`, `gold_delta`, `food_delta`, `goods_delta`, `free_slots`, access flags, `is_current`),
  - need fills (`food`, `sleep`, `social`, `livelihood`, `leisure`, `faith`, `safety`),
  - relational target block (`fam`, `aff`, `trust`, `debt`, `same_guild`, `same_household`, `is_boss`, `is_shift_partner`, `target_is_guard`, `target_hungry`, `target_mood`, `target_free`),
  - payload block (`belief_kind`, `belief_strength`, `belief_age`, `target_knows_subject`, `target_aff_to_subject`, `task_urgency`, `task_reward`).

```text
1. Persona FiLM:     [γ, β]   = Linear(x_persona → 128)                       // 0.8K MACs
2. Self Encoder:     h0       = ReLU(Linear([x_self, x_ctx] → 64))            // 4.1K MACs
                     h_in     = ReLU(γ ⊙ LayerNorm(Linear(h0 → 64)) + β)      // 4.1K MACs
3. Temporal Memory:  z_t      = sigmoid(Linear_z(h_in → D_h))                 // 4.1K–8.2K MACs
                     h_tilde  = Linear_h(h_in → D_h)                          // 4.1K–8.2K MACs
                     h_t      = (1 − z_t) ⊙ h_{t-1} + z_t ⊙ h_tilde          // O(D_h)
                     h_self   = Linear_proj(h_t → 64)                         // 4.1K–8.2K MACs (id if D_h=64)
4. Option Encoder:   e_j      = ReLU(Linear(x_opt_j → 64))    ∀ valid j       // 16 × 3.1K = 49K MACs
5. Set Context O(K): q_pool   = Linear(h_self → 64)                           // 4.1K MACs
                     α_j      = softmax_valid((q_pool · e_j) / 8)             // 1.0K MACs
                     c_set    = Σ_j α_j · e_j                                 // 1.0K MACs
                     q_final  = ReLU(Linear([h_self, c_set] → 64))            // 8.2K MACs
6. Pointer Head:     k_j      = Linear(e_j → 64)              ∀ valid j       // 16 × 4.1K = 65K MACs
                     logit_j  = (q_final · k_j) / 8                           // 1.0K MACs
                     choice   = masked_categorical(logit / T, mask)
```

### 3.3. Compute & Latency Budget (`K_valid = 16`, `D = 64`, `D_h = 64–128`)

| Metric | `FiLM-SetPointer + minGRU-64` | `FiLM-SetPointer + minGRU-128` | 2-Layer Entity Transformer (`O(K²)`, rejected) |
|---|---:|---:|---:|
| Parameters / weight footprint | ~35K (~140 KB, fits in L2) | ~52K (~208 KB, fits in L2) | ~180K (~720 KB) |
| MACs per decision | ~148K | ~164K | ~2.8M |
| 1-core latency (scalar / SIMD AVX2-NEON) | 28–48 µs / **8–16 µs** | 32–55 µs / **10–18 µs** | 450–900 µs / 120–250 µs |
| Cold neural RAM for 1M NPCs | **128 MB** (`fp16`) / **64 MB** (`int8`) | **128 MB** (`int8`) | 0 MB |
| CPU load at 1M NPCs (~5 000 dec/real-s) | ~60–80 ms/s total → **< 1% across 10 `PrepPool` threads**, **0 ms main thread** | ~70–90 ms/s total → **< 1% across 10 threads** | 1–4 full CPU cores |

### 3.4. `SmallNet` Extensions (`OpenGothic/common/nets/smallnet.{h,cpp}`)

Keep zero external ML runtime dependencies:
1. Replace heap-allocating `std::vector<float> linear(...)` with buffer-writing `linear(in, out, layer, relu)` over a stack `Scratch` (~8 KB).
2. Add `layerNorm(...)`, `film(...)`, and `minGruStep(...)` (~60 lines total).
3. Add NEON (Apple Silicon) + AVX2/FMA (Ryzen) paths to `dot(...)` with strict `PyTorch ↔ NumPy ↔ C++` contract verification (`max |diff| < 1e-5`).
4. Optional post-profiling: per-channel `int8` weight quantization for `Linear` (~35–50 KB total weights, fits in L1D).

---

## 4. Retiring `Strands Decider 2B` Completely

Every call site of `decider.decide(...)` in [`server/src/gothic_ai/brain/`](../../../server/src/gothic_ai/brain/situation.py) maps cleanly to `SocPolicy` or `ReactPolicy`:

| Current Strands question | Replacement | Notes |
|---|---|---|
| `plan`, `do` (next hour + `chat`/`pray`/`tavern`) | **`SocPolicy`** | Subsumed by the 8 social primitives + needs + `DutyGroup`. |
| `talk_to` (pass news to nearby acquaintance) | **`SocPolicy`** (`Gossip`) | First-class menu option driven by `BeliefSlot`, `aff`, and `talk`. |
| `react` (body reaction to `noise`, `enter_room`, `monster_near`, `fight_nearby`, `trace_found`, `item_given`) | **`ReactPolicy`** (~15K params, < 15 µs) | Same `FiLM-SetPointer` over valid `REACT_OPTIONS` (6–10 options). |
| `posture` (`listen`, `keep_working`, `walk_with`, `leave`) | **`ReactPolicy`** (4-class head) | Invoked only when the player addresses a free NPC. |
| `gesture` (`none`, `nod`, `shake_head`, `shrug`, `come_here`, `dismiss`) | **`ReactPolicy`** (6-class head) | Invoked in the pause before speech. |
| `interject` (`silent`, `word`, `step_in`) | **`ReactPolicy`** (3-class head) | Invoked only for NPCs within overhear radius of player talk. |
| `attitude` (5-level shift toward hero) | **Deterministic facts + `ReactPolicy`** | Concrete events (`item_given`, `crime`, `help`) update `RelationSlot(PlayerId)` directly; dialogue tone handled by auxiliary head or `Sol`. |
| `escalate` (0..4: whether to wake LLM) | **`ReactPolicy`** (5-class calibrated head) | **The sole gate** deciding when background player-in-frame events justify waking `Gemma`/`Sol`. |

---

## 5. Compact Social Memory, Economy, and Multi-Region State

### 5.1. Memory Layout (within ≤ 256 B hot state and ≤ 2 GiB total RSS at 1M)

| Layer | Layout | Bytes / resident | 1M residents |
|---|---|---:|---:|
| **Hot State** (SoA) | Existing 153 B + `gold` (4 B), `food_stock` (1 B), `goods/work` (3 B), `gear/consumables` (3 B), `thirst/hygiene/relief/illness` (5 B), `civic/underworld_rep` (2 B), `mood` (2 B `i16`), `safety` (2 B `u16`), `last_actions[3]` (3 B), `duty_flags` (1 B), `active_task_head` (4 B) | **~183 B** (≤ 256 B) | **~183 MB** |
| **Cold `minGRU` State** | `fp16` (dim 64) or `int8` (dim 128), touched only on decision | **64–128 B** | **64–128 MB** |
| **Sparse `RelationSlot` Pool** (12 B/slot) | `{otherId: u32, fam: u8, aff: i8, trust: u8, roleBits: u8, debt: i16, lastDay: u16}`; cap **16** for ordinary residents, **32** for social hubs (innkeepers, merchants, leaders) | **~72–144 B** avg | **~72–144 MB** |
| **Sparse `BeliefSlot` Pool** (16 B/slot, cap 8) | `{subject: u32, object: u32, timeMin: u32, kind: u8, source: u8, strength: u8, flags: u8}` (lazy pool) | **~24–64 B** avg | **~24–64 MB** |
| **Active `Task` Pool** (32 B/task) | `{id, parentId, kind, giver, targetNpc, targetObj, deadline, reward, status}` (~5–10% active) | **~3 B** avg | **~3 MB** |
| **Total dynamic social footprint** | Well inside the ≤ 2 GiB RSS budget | **~334–510 B** | **~334–510 MB** |

### 5.2. Graph, Belief, and Migration Rules

- **Single source of truth:** `PlayerId = 0xFFFFFFFE` lives in the same `RelationSlot` table. Server `social.py` and `trust.py` become thin read projections + `Patch` emitters.
- **Relation eviction & seeding:** `Pinned` (household, shift partners, bosses), `debt != 0`, and active-task links are never evicted. Others evict by lowest `|aff| + 0.5·fam + 0.5·|trust − 128| − decay(days_unseen)`. World load seeds initial relations from rooms (`Household`), `DutyGroup` (`ShiftPartner`), routine overlap (`fam`), and shared dealings.
- **Belief anti-spam, lies & TTL:** max 3 retellings (`toldCount ≤ 3`), deduplication by `(kind, subject, object, time_bucket)` (masked out if listener already knows with `≥ strength`), `isLie` bit hidden from `SocPolicy` (compatibility with `blame.py` / `npc-wave3.md`), hard TTL of **3 game days** for everyday gossip and **14 game days** for major crimes/deaths.
- **`Traveler` v2 (immediate):** carries `gold`, `food_stock`, `goods_stock`, `mood`, `safety`, compressed `minGRU`, active `Task`, and **up to 4 freshest `BeliefSlot`s** across region borders so news propagates naturally between districts. Full `RelationSlot` stays home and merges new travel acquaintances on `returnHome`.

### 5.3. Closed-Loop Micro-Economy & Criminal Outlet

- **3 resources:** `gold` (syncs with `ITMI_GOLD` & `deals.py` inside 60 m), `food_stock` (maps to non-mission basic rations inside 60 m), `goods_stock` (logical in `society-core` to prevent knockout loot exploits).
- **4 roles:** Producers (`work → goods_stock/food_stock → Trade(sell_goods)`), Salaried/Duty (`DutyGroup → payPerShift`), Hubs/Merchants (`Trade` buy/sell + soft background restock + **supply-driven price fluctuation** + district treasury sink), Citizens/Outlaws (tasks/work, plus off-city outlaw income for bandits/mercenaries).
- **Criminal outlet (`Steal`):** masked in `SocPolicy` strictly by personality: `honesty ≤ 2` AND (`greed ≥ 4` OR critical hunger with `gold == 0, food_stock == 0`), plus cooldown. Because `x_ctx` includes `nearby_guards` and `nearby_witnesses`, the policy learns when to steal without being seen. Executes via `NpcSteal` / `npc_crimes.py` inside 60 m or atomically afar, generating `Belief(Theft)` for witnesses.

---

## 6. Paired Interactions Protocol, `K = 32` Quotas, and `DutyGroup`

### 6.1. Finite Action Primitives & Two-Class Execution

- **Class I (Unilateral / Service — zero extra negotiation overhead):**
  - `Trade(merchant)`: open merchants/innkeepers act as service slots (`capacity = 2..4`) with an `O(1)` hard mask **`aff > -50`** (hostile customers are refused service).
  - `AlertGuard`, `Conflict(accuse|argue)`, short `Gossip`: applied immediately on contact with an awake target, triggering `decision_requested` on the target.
- **Class II (Bilateral Paired — `Chat`, `JoinChat`, `Help`, `DelegateTask`, `ShiftHandoff`, `Conflict(amends)`):**
  1. **Approach:** initiator walks to target's predicted point (current point or destination if target arrives sooner) with a strict timeout — zero infinite chasing.
  2. **Respond (`Accept` / `Decline`):** on arrival (`≤ 5 m`), target runs the **same `SocPolicy`** on a 2-option menu `[Accept, Decline]` (`K_valid = 2` → **~3 µs**). Simultaneous mutual choices merge automatically; refusal applies a 60–120 min per-pair cooldown.
  3. **PairedActivity:** shared deadline in the event queue; interruption of either party cleanly releases the other. `JoinChat` allows up to **4 people** at taverns/campfires.

### 6.2. `O(1)` Candidate Search & `K = 32` Menu Quotas

`NearbyPeople` combines: (1) `O(1)` lookup of `s.place[other]` for all own `RelationSlot`s (always finds friends/partners even in a crowd) and (2) bounded spatial-cell scan (≤ 32–48 people) for merchants, guards, needy neighbors, and 1–2 strangers. Approach caps: **10–15 min** casual chat, **30 min** acquaintance/gossip, **60 min** `Task`.

| Menu bucket | Slots | Contents |
|---|---:|---|
| `Routine` | **1** | Baseline schedule (always slot `0`). |
| Need Objects | **10** | Beds, stoves, shrines, benches, campfires, work points (low/critical first). |
| Social (NPC) | **8** | `Chat`/`JoinChat`, `Gossip`, `Help`, `Conflict` (acquaintances/salient first + 1–2 strangers). |
| Economy | **4** | Open merchants/innkeepers (`buy_meal`, `buy_food`, `sell_goods`). |
| Tasks & Shifts | **4** | Active `Task`, `DelegateTask`, `ShiftHandoff`. |
| Safety & Crime | **3** | `shelter`, `alert_guard`, `intervene`, gated `Steal`. |
| Dynamic Reserve | **2** | Overflow or `[Accept, Decline]` during incoming `Respond`. |

### 6.3. Universal `DutyGroup` (Any Shift-Based Profession)

```cpp
struct DutyGroup {
  uint8_t  roleKind;         // Guard | Mage | Mercenary | Merchant | Innkeeper | Craftsman | ...
  uint32_t workPoints[4];    // 1..4 posts/counters/altars/stations
  uint32_t members[8];       // assigned NPCs (mutually Pinned | ShiftPartner)
  uint8_t  minActive;        // minimum concurrent coverage (e.g. 1 at city gate)
  uint8_t  shiftHours;       // default 8h staggered shifts
  uint16_t payPerShift;      // full pay scaled proportionally by actual duty coverage
  bool     handoffBeliefs;   // transfer fresh Beliefs during ShiftHandoff
};
```

- Auto-groups 24/7 vanilla duty routines by guild/locality into staggered shifts (with optional `config.json` overrides), naturally resolving barracks bed contention (day/night shifts share bunks).
- During `ShiftHandoff`, outgoing workers pass fresh `Belief`s (crime alerts, rumors, shortages) to incoming partners.
- Pay scales proportionally with completed shift time (simple, robust economic incentive without rank/promotion complexity in v1).

### 6.4. Finite `Patch` Interface (Player / LLM → World)

All external writes from player dialogue, `Gemma`, `Sol`, or Director pass through one validated `Patch` contract with `seq` version check:
- `CreateTask{giver, executor, kind, target, deadline, reward}`
- `TransferResource{from, to, gold, foodDelta, reason}`
- `AdjustRelation{a, b, dAff, dTrust, dDebt, reason}`
- `InjectBelief{npc, kind, subject, object, source, strength}`
- `OverrideActivity{npc, state, waypoint, minutes, priority}`

---

## 7. Society Lab: Abstract Worlds, Multi-Year Viability & World-First Design

Because `OpenGothic/common/society/` already operates purely on numeric graphs (`society-world` JSON v3 — points, rooms, edges, waypoints, objects, residents, roles, with zero engine or 3D dependencies), we can study **what makes a society structurally sustainable** and train policies across hundreds of synthetic worlds before transferring zero-shot to Khorinis.

### 7.1. Abstract Procedural World Generator (`scripts/society_worldgen.py`)

Generates parametric `society-world` v3 topologies directly in numbers (no 3D meshes, no ZEN, no engine startup):
- **Archetypes:** small farming village (30–80 NPCs), port town (150–400 NPCs), fortress/barracks, monastery, frontier camp, multi-district region (1 000+ NPCs).
- **Controllable parameters:** population size, role ratios (producers / merchants / duty shifts / citizens / outlaws), bed-to-resident ratio, food-production capacity per capita, market distance & travel time, starting wealth distribution, tax & shift-pay rates, crime/guard density, and trait distributions.
- **Zero-shot domain randomization:** Varying these topologies during Phase 2–4 training prevents `SocPolicy` from overfitting to Khorinis coordinates and teaches general economic/social reasoning.

### 7.2. Multi-Year Viability Engine (`strict_economy` + `--summary-only`)

Current integer capacities already support multi-decade simulation without overflow (`SimTime` `i32` sec = **68 years**, `BeliefSlot::timeMin` `u32` = **8 171 years**, `RelationSlot::lastDay` `u16` = **179 years**). To measure long-horizon collapse honestly:
- **`strict_economy` flag:** disables soft merchant auto-restock and unbounded negative district treasury so every unit of food and coin must come from closed-loop production → trade → tax → duty wages.
- **Fast summary runner (`--summary-only`):** skips per-event Journal/CSV I/O and aggregates monthly/yearly snapshots (1 game year on 100–300 NPCs runs in ~1–2 s on 1 CPU thread; 10 years in ~15–20 s; sweeps parallelize linearly across Ryzen threads).
- **Sustainability horizons:**
  - **Level A (1–5 years, stationary stability):** verifies no starvation spiral, hyperinflation/deflation, wealth black-hole (Gini), merchant exhaustion, social polarization/conflict spiral, or duty-coverage collapse.
  - **Level B (10–50 years, optional macro turnover):** later extension with aging, retirement/replacement of roles, and seasonal/shock disturbances once Level A is solid.
- **Automated World Deficit Diagnostics:** flags concrete structural bottlenecks (e.g., `food_produced < food_consumed`, `bed_capacity < peak_sleepers`, `merchant_throughput_bottleneck`, `unreached_need_by_zone`, `treasury_drain > tax_inflow`).

### 7.3. Khorinis World Viability Audit

Run `NEWWORLD.ZEN` for **1–3 game years** under `strict_economy` and export a concrete **World Fix Backlog**: which districts lack beds, food production sources (fishing/hunting/farms/stoves), shrines, workstations, or role coverage — feeding directly into GothicAI level/mod improvements so Khorinis satisfies real societal requirements naturally.

### 7.4. Stage 1.6 — Macro Institutions, `WorldSite`s & Emergent Quests

Grounded in the [economy & society research](economy-and-society-research.md) (ACE `BazaarBot`/`Mark-0`, Ostrom IAD & graduated sanctions, Becker/Epstein crime & unrest, *Shadows of Doubt* / *Starsector* causal quests):
- **Closed-loop economic stabilizers:** data-driven `commodities.json` + `recipes.json` (up to 16 categories: 5-commodity fast preset and 14-commodity full RPG baseline covering food, raw materials, tools, weapons, armor, ammo, potions, jewelry, and scrolls/magic, plus discrete `UniqueRelic` and periodic `ExternalTrade` harbor/caravan nodes), food spoilage + gear/tools upkeep + luxury wealth sinks, granary reserve buffers, rural-to-urban supply edges/haulers, damped inventory/clearing pricing ($\gamma_p \in [0.05, 0.15]$), and a **5-rung survival ladder** (savings → household/guild help → informal `RelationSlot::debt` credit → day-labor mobility → gated theft).
- **Water, Hygiene, Sanitation & Illness (+5 B hot SoA):** base loop covers `thirst` (`WaterSource`: wells, springs, fountains, tavern drinks), `hygiene` (dirt from heavy labor/combat/weather → washing at troughs/wells/rivers or paid `Bathhouse`; low hygiene penalizes social acceptance in upper/guild quarters), `relief` (intake-driven, using enclosed `Latrine`s or secluded cover — visible and natural in the 60 m bubble), `DistrictSanitation`, and `illness` (dirty water or neglected sanitation triggers outbreaks → lower work output, higher fatigue, rising `Potions` demand, and fog-of-war `Investigate` crises for the Institution). Industrial water inputs and nightsoil-to-farm fertilizer bonuses are deferred to v2.
- **Physical `WorldSite` nodes (~24 B/site):** `Farm`, `Pasture`, `Fishing`, `Hunting`, `Mine`, `TradeRoute`, `Housing`, `Workshop`, `WaterSource`, `Bathhouse`, `Latrine` with typed states (`Active | Degraded | Blocked | Potential`) and root causes (`ThreatBeasts | ThreatBandits | BlightOrFault | Contaminated | Unstaffed | Depleted`).
- **Polycentric `Institution`s & Ostrom Order:** separate institutions per settlement/estate/guild (own `leader`, `treasury`, `WorldSite`s, `DutyGroup`s, `Legitimacy/Grievance`), 3-tier **graduated sanctions** (warning/restitution → fine/exclusion/shame → outlaw bounty), and 2-byte public reputation (`civic_rep` / `underworld_rep`) for indirect reciprocity.
- **4-Stage `CollectiveIssue` Lifecycle (Fog of War + Autonomous Fallback):**
  1. *Symptom Detected:* prices spike, granary drops `< 3` days, tax falls, or `Belief` complaints reach the leader (capped at 1–2 active issues/institution).
  2. *Investigation (`Investigate`):* root cause is hidden (`causeKnownMask`) until an NPC scout or the **Player** inspects the site and reports back.
  3. *Intervention:* leader deploys finite levers (raise shift pay / recruit day-laborers, fund `EstablishSite` on a `Potential` fishing/housing node, post `ClearThreat` / `RestoreSite` bounty). If the player ignores it, NPCs attempt it themselves (slower, costly, may fail → crisis deepens and bounty grows).
  4. *Closed-Loop Recovery:* resolving the site via `Patch` restores real production → granaries & merchants refill → prices, hunger, and theft drop → `Belief` & `civic_rep` spread so the player sees tangible world recovery.
- **v2 extension (second step):** leader character scales (`greed`, `honesty`, `courage`) biasing tax/bounty/delegation choices and inter-institution rivalry.

---

## 8. Training Pipeline & Recommended Phased Delivery

### Recommended execution order (lowest risk, fastest visual validation)

1. **Phase 1 — `society-core` S6-a + C++ Social Teacher (no ML yet) — _Implemented on `feat/society-s6a-social-core`_:**
   - Implemented hot/sparse state, `DutyGroup`, 3-resource economy, 8 primitives, paired protocol, equal simulation (retire static `protected.json` ban), `Traveler` v2, Journal v8, checkpoint v5, and C++ Social Teacher.
   - Built **`society_day_report.py` v2** (7-day & 30-day metrics) and **`--trace <resident>`** (`society-trace.txt`).
   - Historical pre-review run on clean 1 053-NPC `NEWWORLD.ZEN` (7-day & 30-day runs: `142–211 ms/day`, 42/51 checks green, `out_of_mask=0`, `over_capacity=0`, bit-for-bit checkpoint replay).
2. **Stage 1.5 — Society Lab: Abstract Worlds, Multi-Year Viability & Khorinis World Audit:**
   - Add `strict_economy` mode (conservation, food spoilage, goods upkeep sink, damped pricing, granary buffers, informal `debt` credit, day-labor mobility) and `--summary-only` monthly/yearly telemetry runner in a new modular `.cpp` file (keeping `social.cpp` below the 2 500-line hotspot threshold).
   - Build `scripts/society_worldgen.py` (procedural numeric worlds) + sweep/diagnostic report script (`scripts/society_viability_sweep.py`).
   - Run 1–10 year parameter sweeps to map stable vs collapsing phase boundaries across world archetypes, then run a **1-year strict-economy Viability Audit of Khorinis (`NEWWORLD.ZEN`)** to produce an actionable World Fix Backlog (food sources, beds, haulers, roles).
3. **Stage 1.6 — Macro Institutions, `WorldSite`s & Emergent Quests:**
   - Implement `WorldSite`, polycentric `Institution`, 3-tier graduated sanctions, 2-byte public reputation, `Grievance/Legitimacy`, and the 4-stage fog-of-war `CollectiveIssue` lifecycle (with autonomous NPC fallback + `Patch` hooks for player intervention).
   - Stress-test **shock resilience** in Society Lab (e.g., Year-2 pasture threat or harvest blight → society diagnoses, reallocates/opens backup site, and recovers) before neural training.
   - v2 follow-up: leader personality bias on policy choices & inter-institution competition.
4. **Phase 2 — `SmallNet` SIMD + `SocPolicy` (`FiLM-SetPointer + minGRU`) + Astra 6.3 Distillation:**
   - Implement zero-alloc SIMD `SmallNet` + `encode.cpp` v2 (`PyTorch ↔ NumPy ↔ C++` contract `< 1e-5`).
   - Run **BC + DAgger** in `VecSociety` over **domain-randomized procedural worlds** from Society Lab (including institutional crises & tasks) and ablate `minGRU` width (`0` vs `64 fp16` vs `128 int8`).
   - Generate 5–10K nuanced social dilemmas offline, label once with **Astra 6.3** (soft-targets), and co-train `L = L_KL(Astra) + λ · L_teacher`.
   - Validate **zero-shot transfer** on Khorinis (`NEWWORLD.ZEN`), 1M RSS + 120 FPS, and accelerated Khorinis clips.
5. **Phase 3 — `ReactPolicy` + Astra 6.3 Distillation → Delete `Strands Decider 2B`:**
   - Reuse the battle-tested `SmallNet` + Astra 6.3 pipeline for `ReactPolicy` (~15K params, < 15 µs) using the 76+ Strands scenes, recorded traces, and 5–10K offline stimulus scenes labeled with **Astra 6.3** soft-targets (critical for calibrating `escalate`).
   - Verify regression parity on all 76+ scenes and E2E scenarios, then **delete `gothic-decider` (-4.7 GiB VRAM)**.
6. **Phase 4 — Trait-Conditioned KL-PPO (MARL) in `VecSociety`:**
   - Fine-tune `SocPolicy` across procedural Society Lab worlds for multi-day economic & social planning (`work → sell → tavern`, `help → trust → favor`, shift timing, institutional crisis response, threat avoidance).
   - **Anti-exploit reward structure:**
     - `Help` / `Trade` / `Chat` reward paid **only on real need-drive reduction** (no ping-pong coin/chat farming) + per-pair cooldown.
     - **SVO reward weights parameterized by all 6 character scales** (prevents population collapse into one homogeneous strategy).
     - **KL penalty `-β · KL(π || π_prior)`** to Phase 2 prior + completion-only reward + permanent hard C++ masks.

---

## 9. Acceptance Gates

| Area | Metric | Target |
|---|---|---|
| **CPU Latency** | `SocPolicy` (1 core, `K_valid = 16`) / `ReactPolicy` | ≤ 18 µs SIMD / ≤ 15 µs SIMD |
| **1M / 120 FPS** | Hot state / dynamic social RSS / main-thread sync | ≤ 200 B hot / ≤ 550 MB social RSS (total ≤ 2 GiB) / ≤ 0.25 ms sync, `p99 ≤ 8.33 ms` |
| **Numeric Parity** | `SmallNet` C++ vs PyTorch/NumPy | `max |logit_diff| < 1e-5`, argmax match ≥ 99.99% |
| **Liveness** | 30-day median / p95 critical-need hours (all NPCs incl. shifts & plot) | Median 0 h, p95 ≤ 2 h; `DutyGroup` coverage ≥ 95% |
| **Multi-Year Viability** | 1–5 year `strict_economy` stability on reference Society Lab archetypes | Zero starvation/bankruptcy death spirals, bounded Gini, food production ≥ 1.15× consumption, treasury solvent |
| **Shock & Quest Loop** | Injected `WorldSite` threat/blight shock in Society Lab & Khorinis | Institution detects symptom → investigates cause → resolves (autonomous or via Player `Patch`) with measurable drop in prices & hunger |
| **Zero-Shot Transfer** | `SocPolicy` trained on procedural worlds evaluated on Khorinis | Matches/beats Khorinis-tuned baseline without per-map hacks |
| **Social Life** | Paired `social` share; character-pair divergence across all 6 scales | ≥ 85% paired; ≥ 80% pairs diverge in expected direction |
| **Economy** | 30-day & 1-year closed loop (`work → goods → gold → food`) | 0 infinite-gold leaks, ≤ 5% bankruptcy |
| **Strands Removal** | 76+ reference scenes (`do`, `react`, `escalate`) + E2E suite | ≥ 88% `do` (matching/beating `g9d`), comparable `escalate` recall |
| **Visual Acceptance** | Accelerated Khorinis quarter clips (morning/day/evening/night) | User eye-check sign-off |
