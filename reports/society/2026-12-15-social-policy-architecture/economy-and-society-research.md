# Economy, Social Institutions & Emergent Quests Research

**Date:** 2026-12-15  
**Parent spec:** [NPC Social Simulation Policy Architecture](README.md)  
**Purpose:** Move beyond rough sketches of economy and social structure by extracting concrete, battle-tested mechanisms from Agent-Based Computational Economics (ACE), historical demography, institutional economics (Ostrom), criminology/unrest ABMs, and systemic game postmortems — filtered for **1K–1M NPCs at 120 FPS** and **zero runtime LLM**.

---

## 1. Sources & Reference Literature

| Domain | Key Works / Games | Primary Lesson for GothicAI |
|---|---|---|
| **Game Market Price Discovery** | Doran & Parberry (2012), *Emergent Economies for Role Playing Games* (`BazaarBot`) | Subjective price beliefs + failed-trade adaptation + dynamic profession switching create self-correcting markets without hardcoded prices. |
| **Macro Closed-Loop Stability** | Lengnick (2013) Baseline ABM; Delli Gatti, Gualdi & Bouchaud (*Mark-0*) | Closed-loop economies have sharp **phase boundaries** (stable vs oscillatory collapse / debt-deflation). Price/wage adjustment speeds ($\gamma_p, \gamma_w$) and credit caps ($\Theta$) must be damped or the system explodes. |
| **Game Economy Postmortems** | *Victoria 3*, *X4: Foundations*, *Mount & Blade: Bannerlord*, *Dwarf Fortress*, *Starsector* | Strict **faucets vs sinks**, **logistics as a hidden valve** (blocked transit = local famine amidst surplus), **stockpile buffers** for shock elasticity, and avoiding rigid fixed costs that trigger bankruptcy death spirals. |
| **Pre-Industrial Demography & Grain** | Medieval European urban/rural demography & municipal granaries | Subsistence floor, **food spoilage** (5–10% raw vs 1–2% granary), 3–6 month/multi-day safety buffers, credit/debt smoothing vs debt traps, and explicit calibration of `yield_per_producer` under RPG map compression. |
| **Institutions & Collective Action** | Elinor Ostrom, *IAD Framework* & *8 Design Principles*; NormMAS | **Polycentric governance** (nested autonomous institutions), local **monitoring**, and **graduated sanctions** (warning/fine → shame/labor → exile) outperform harsh binary punishment and prevent retaliation spirals. |
| **Reputation, Crime & Unrest** | Nowak & Sigmund (*Indirect Reciprocity*), Gary Becker (*Rational Crime*), Joshua Epstein (*Civil Violence ABM*) | Public reputation enables cooperation beyond pairwise ties; crime emerges from hardship vs perceived capture risk; prolonged hardship + low institutional legitimacy trigger **grievance → unrest** (giving rulers a real survival incentive to fix crises). |
| **Emergent Quests & Epistemics** | *Talk of the Town* (Ryan & Mateas), *Shadows of Doubt*, *S.T.A.L.K.E.R. A-Life*, *RimWorld* | Quests work only when **causally anchored in physical history** with **localized knowledge (fog of war)** and **player-readable signals** (prices, empty stalls, rumors, notices) — never random RNG quests. |

---

## 2. Deep Dive: Economy Mechanisms (From "Rough Sketch" to Closed-Loop Model)

Phase 1 (`society-core` S6-a) implemented 3 resources (`gold`, `food_stock`, `goods_stock`) with soft merchant restock. That is sufficient for 7–30 day micro-behavior tests, but **will drift or collapse over 1–10 years under `strict_economy`** without six specific mechanisms proven in ACE and game postmortems:

### 2.1. Strict Conservation: Faucets, Sinks & Spoilage
Every unit of food, goods, and gold must obey an explicit conservation ledger (`produced − consumed − spoiled = Δstock`):
- **Food spoilage (mandatory sink):**
  - Personal / unstored `food_stock` decays at **10–15% per day** (or 1 unit after 2–3 days); merchant/granary reserves decay slowly (**1–2% per day**).
  - *Why (Doran & Parberry + pre-industrial):* prevents infinite food hoarding, forces liquidation during gluts, and creates a real economic reason for **granaries / storage hubs** and daily trade.
- **Goods wear & upkeep (mandatory sink):**
  - Crafted `goods` are not just infinite gold-printers: households, workshops, guards, and infrastructure consume `goods` via **maintenance/upkeep** (tools, clothing, armor repair, housing upkeep) on a slow weekly cadence.
- **Closed gold circulation:**
  - Gold enters/exits a settlement **only** via external trade routes (harbor ship / mountain caravan) or mines, never by thin-air merchant printing. Inside the settlement, gold circulates in a closed loop:
    `Consumers → Merchants → Producers & Taxes → Institution Treasury → DutyGroup Wages & Bounties → Consumers`.
  - To prevent *Bannerlord*-style death spirals from rigid fixed costs, taxes are **proportional** (percentage of turnover/income, not flat head tax on starving paupers), and shift pay can temporarily flex within `[0.6×, 1.5×]` base rate according to treasury health and urgency.

### 2.2. Data-Driven Commodity & Recipe System (`N ≤ 16` Categories + `UniqueRelic` + `ExternalTrade`)
*Victoria 3* / *X4* graphs of 50+ rigid commodities are fragile and overkill for an RPG, while 3 resources cannot model weapons, armor, arrows, jewelry, potions, or magic. The right abstraction is a **data-driven table (`commodities.json` + `recipes.json`, up to 16 categories)** where Society Lab can run either a minimal 5-commodity preset or the full **14-category RPG baseline** on the exact same C++ code:

| Group | Categories | Producers (`WorldSite` / craft) | Real Sinks |
|---|---|---|---|
| **Food** | `FoodRaw`, `FoodMeal` | Farms, pastures, fishing, hunting → bakers, inns | Daily hunger + **spoilage** (10–15%/d personal, 1–2%/d granary) |
| **Raw Inputs** | `WoodTimber`, `OreMetal`, `HideCloth`, `HerbsAlchemy`, `GemsPrecious` | Logging, mines, hunting/flocks, herbalists, deep veins/imports | Consumed by craft recipes |
| **Everyday** | `ToolsGoods` | Smiths, carpenters, tailors (`Wood + Ore/Hide`) | **Work/household wear & upkeep** (low tools degrade farm/mine yield & `mood`) |
| **Combat & Guard** | `Weapons`, `Armor`, `Ammo` | Smiths, armorers, fletchers (`Ore + Wood/Hide`) | `Ammo`: fast consumable (hunting, patrols, training, skirmishes); `Weapons/Armor`: repair wear, recruitment, combat loss |
| **Alchemy** | `Potions` | Alchemists, monastery (`HerbsAlchemy`) | Injury/illness recovery, skirmish patrols, mage usage |
| **Luxury & Magic** | `JewelryLuxury`, `ScrollsArtifacts` | Jewelers (`Gems + Ore`), mages (`Herbs + Gems/Ore`) | **Elite wealth sink** (returns hoarded gold from nobles/merchants back into circulation) + institutional defense |

- **1M-NPC memory trick (~6 B/resident hot):** ordinary residents do **not** carry a 16-slot array; they store `food_stock` (1 B), `gear_tier + wear` (2 B), combat/hunter `consumables` (1 B), and current profession output `{workKind: u8, workQty: u8}` (2 B). Only market hubs, shops, workshops, and granaries (~2–5% of entities → ~2 MB at 1M) hold full `Stock[16]` + `Price[16]`.
- **60 m Player Bubble projection:** abstract shop stock (`Stock[Weapons]`, `Stock[Potions]`, `Stock[Jewelry]`, `Stock[Ammo]`) projects deterministically onto real Gothic items (`ItMw_*`, `ItRw_Arrow`, `ItPo_*`, `ItRi_*`, `ItSc_*`) by merchant tier — so an ore shortage physically empties the blacksmith's sword and arrow shelves.
- **Two-tier artifacts:** mass consumables/runes live in `ScrollsArtifacts`; rare named relics live in a tiny discrete table **`UniqueRelic`** (10–100 per region: `{id, ownerOrSite, status: Owned|Lost|Stolen|Researching, value, factionInterest}`), capable of triggering thefts, expeditions, and `CollectiveIssue` quests.
- **`ExternalTrade` (harbor ship / regional caravan):** periodic external market node that buys regional surpluses (e.g., ore, jewelry, weapons) and brings scarce imports, providing controlled macro gold/goods inflow-outflow — and creating a real trade-crisis lever if a harbor or mountain pass is blockaded.

### 2.3. Decentralized Price Discovery & Damped Adaptation (`BazaarBot`-lite + `Mark-0`)
- Each local market hub (merchant or settlement market) tracks `stock`, `target_stock` (e.g., 5–7 days of local demand), and recent **unmet demand / unsold surplus** (`fill_ratio`).
- Price updates smoothly once per shift/day with **damped speed $\gamma_p \in [0.05, 0.15]$** and safety bounds (`[0.4×, 4.0×]` base price):
  - `stock < target_stock` or unmet buyers → price nudges up.
  - `stock > target_stock` or approaching spoilage → price nudges down.
- *Mark-0 lesson:* never allow instantaneous 1-tick price/wage jumps ($\gamma_p > 0.5$); over-reactive pricing causes cobweb oscillations and mass bankruptcies.
- **RPG Population Compression Calibration:** Historically, 80–90% of pre-industrial people farmed so 10–20% could live in towns. RPG maps like Khorinis compress rural farms into ~15–25% of NPCs. Therefore every world config explicitly exposes `yield_per_producer_day` and Society Lab verifies a **≥ 15–20% structural food surplus margin** (`total_capacity >= 1.15 × population_consumption`) under healthy conditions so normal spoilage and minor disruptions don't instantly trigger famine.

### 2.4. Logistics & Strategic Reserves (Granaries + Haulers)
- *X4 / Bannerlord / Medieval grain lesson:* food sitting on Onar's or Lobart's farm does **not** feed Khorinis harbor unless moved.
- Model **Supply Edges** (`Farm/FishingSite → Market/Granary`) serviced by **Hauler/Caravan duties** (either individual NPCs on a `DutyGroup` route inside a district, or abstracted `Traveler` / caravan packets between distant regions).
- Each settlement/institution maintains a **Granary / Reserve Stockpile** (target: 5–10 days of food). If a supply edge is blocked by `Threat` (wolves/bandits), the granary absorbs the first 2–4 days while prices slowly rise and rumors spread — giving society (and the player!) a realistic **window to react** before mass starvation hits.

### 2.5. Subsistence Ladder, Informal Credit & Labor Mobility
Instead of a brittle binary jump (`broke → starve/steal`), NPCs descend a realistic **5-rung survival ladder** (matching pre-industrial & *Mark-0* mechanics):
1. **Normal income & savings:** salary (`DutyGroup`) or selling `food_raw`/`goods`.
2. **Household & Guild Safety Net:** share food/gold with `Household` members (`same_household`) or request `Help` from high-`aff` friends / guild peers.
3. **Informal Credit / Debt:** borrow food or gold from a friend, merchant, or patron — recorded directly in existing `RelationSlot::debt`! Creates real social obligations (and debt-work tasks) without any new per-NPC memory.
4. **Dynamic Labor Mobility (Day-Labor / Role Switching):** if an NPC's craft is unprofitable or they have `gold == 0` for ≥ 2 days, they accept open **day-labor / emergency shifts** (farming, fishing, hauling, militia) whose wages automatically rise when `WorldSite`s are understaffed. *(Doran & Parberry proved role reallocation is the #1 stabilizer of multi-year economies.)*
5. **Desperation Outlet:** begging / petty `Steal` (gated by `honesty` and Becker's capture risk) or desertion to outlaws/bandits if hardship persists.

---

## 3. Deep Dive: Social Organization, Order & Institutions

### 3.1. Polycentric Governance (`Ostrom` Principle #8)
A realistic world is **not** one monolithic city AI. It consists of multiple autonomous **Institutions** with overlapping or adjacent territories, separate treasuries, and distinct priorities:
- Examples in Khorinis: **City Council / Militia**, **Merchant Guild**, **Farm Estates (Lobart, Onar/Mercenaries)**, **Fire Monastery**, **Bandit Camp**.
- Examples in arbitrary worlds: **Town Council**, **Mining Syndicate**, **Border Garrison**, **Temple Order**, **Smuggler Ring**.
- Each `Institution` owns a set of `WorldSite`s, `DutyGroup`s, a `treasury`, a `leader` (+ deputy succession if leader is unavailable), and a **Public Order / Legitimacy** state.

### 3.2. Monitoring & Graduated Sanctions (`Ostrom` Principles #4 & #5)
Instead of binary "ignore crime vs permanent hostility/combat", implement a **3-tier graduated sanction ladder** tracked per `(offender, institution)`:
1. **Tier 1 (First petty offense — caught stealing food/coins):** verbal confrontation, return stolen value + small fine (or recorded `debt` / community labor shift if broke), minor `aff`/`trust` hit.
2. **Tier 2 (Repeat offense or unpaid fine):** heavier fine, temporary exclusion from guild/merchant service (`aff <= -50`), public shame (`Belief(Crime)` broadcast → lowers public standing), guard watch/detention.
3. **Tier 3 (Violent crime or chronic recidivist):** outlaw flag in that institution's jurisdiction (`bounty` issued as a `Task` to guards or player; exile to outlaw camps).
- *Why (Ostrom ABMs):* Tier-1 forgiveness/restitution keeps desperate citizens inside the productive workforce instead of permanently turning half the town into hostile outlaws after one bad week.

### 3.3. Indirect Reciprocity & Public Reputation (`Nowak & Sigmund`)
- Keep pairwise `RelationSlot(a, b)` for personal history, and add a tiny **2-byte `reputation` scalar** (or per-district standing `i8` × 2: `civic_rep`, `underworld_rep`) in hot/cold state:
  - Public prosocial acts (`Help`, completing an Institution `Task`, `AlertGuard`, honoring debts) raise `civic_rep` when witnessed or gossiped about.
  - Caught crimes, broken debts, or unprovoked violence lower `civic_rep` (and may raise `underworld_rep` among outlaws).
- *Payoff:* strangers and merchants immediately bias initial trust, credit access, and job offers using `civic_rep` — solving the "nobody cares that I just saved the farm" problem in 2 bytes per NPC!

### 3.4. Crime & Collective Grievance (`Becker` + `Epstein Civil Violence`)
- **Micro crime decision (already compatible with `SocPolicy`):** `expected_benefit (hunger/greed) − P(caught | guards, witnesses) × expected_sanction_tier − honesty_penalty`.
- **Macro Grievance / Legitimacy (per Institution):**
  - Track rolling 7-day **Hardship** (`avg_critical_hunger + avg_bankruptcy + crime_rate + tax_burden`).
  - If Hardship stays high while the Institution fails to respond (or raises taxes without fixing food/safety), **Legitimacy drops** and citizens generate `Belief(Grievance)` in taverns/markets:
    - Mild grievance → grumbling gossip, lower tax compliance.
    - Severe grievance → work slowdowns, migration/flight to rival institutions (e.g., farmers leaving city orbit for mercenaries), or bread riots/strikes.
  - This closes the **political feedback loop**: institutions aren't altruistic by magic — ignoring starving people destroys their tax base, labor force, and order!

---

## 4. Water, Hygiene, Sanitation & Illness Loop

Rather than an isolated, repetitive "toilet timer", drinking, washing, and relief form one grounded physical/social/medical loop costing only **+5 B/resident** in hot SoA (`thirst` 2 B, `hygiene` 1 B, `relief` 1 B, `illness` 1 B):

1. **Drinking (`thirst` + `WorldSite::WaterSource`):**
   - Free communal water at wells, fountains, rivers/springs (with `capacity` and `waterQuality ∈ 0..100`) plus household buckets/pitchers (`WaterCarrier` duties) and commercial tavern drinks (water/ale/wine also refill `leisure`/`social`/`mood`).
   - Wells/streams can dry up, collapse, or become **`Contaminated`** (poor nearby sanitation, animal carcass upstream, sabotage).
2. **Washing (`hygiene` + `WashPoint` / `Bathhouse`):**
   - Dirt accumulates slowly at rest and rapidly during heavy work (mining, smithing, farming, hunting/butchering), combat, or rain.
   - Cleared via short washing at yard basins/troughs/wells/rivers or at a paid **`Bathhouse`** (consumes `WoodTimber` + `ToolsGoods/HerbsAlchemy`, also boosts `leisure`/`social`/`mood`).
   - **Social & health impact:** dirty NPCs face higher social/trade `Decline` rates in upper quarters, guilds, and mages (softer threshold in harbor/farms/mercenaries); chronic filth raises `illness` risk.
3. **Relief & Sanitation (`relief` + `WorldSite::Latrine` + `DistrictSanitation`):**
   - `relief` accumulates proportionally to food/drink intake (1–2×/day, 2–4 min; never interrupts combat, dialogue, or urgent duties).
   - Uses enclosed `Latrine`/privy stalls (with capacity + maintenance by cleaners) or secluded cover outside town — fully observable and natural inside the 60 m player bubble.
   - Missing or unmaintained latrines force improvised relief → Tier-1 normative sanction + `civic_rep` hit if witnessed in respectable quarters, and falling `DistrictSanitation` → contaminates nearby `WaterSource`s (`waterQuality` ↓).
4. **Lightweight Illness Loop (`illness`):**
   - Triggered by drinking contaminated water or chronic sanitation/hygiene failure (no instant extinction plague in v1).
   - Lowers work output and increases fatigue; cured by rest or **`Potions`** (driving real alchemy/monastery demand).
   - Mass illness spikes create a fog-of-war **`CollectiveIssue`** (*"Harbor citizens are falling ill and potion prices doubled"*) → `Investigate` reveals contaminated well / overflowing latrines / upstream threat → fixing the root cause visibly ends the outbreak.
5. **v2 expansion (deferred after base loop stabilizes):** industrial water inputs for bakeries/alchemy/bathhouses and nightsoil-to-farm fertilizer yield bonuses.

---

## 5. Deep Dive: Collective Problem-Solving & Emergent Quests

Drawing from *Talk of the Town* (epistemic locality), *Shadows of Doubt* (physical causal history), *Starsector* (systemic faction contracts), and *S.T.A.L.K.E.R. A-Life* (autonomous world actors):

### 4.1. `WorldSite` & Real Disruptors (~24 B per site)
```cpp
struct WorldSite {
  uint32_t id;
  uint32_t placeId;          // waypoint/zone in society-world
  uint16_t institutionId;    // owning Institution (or 0 = unclaimed)
  uint8_t  kind;             // Farm | Pasture | Fishing | Hunting | Mine | TradeRoute | Housing | Workshop
  uint8_t  status;           // Active | Degraded | Blocked | Potential
  uint8_t  cause;            // None | ThreatBeasts | ThreatBandits | BlightOrFault | Unstaffed | Depleted
  uint8_t  causeKnownMask;   // bitmask of institutions that have diagnosed the true cause (fog of war)
  uint8_t  yieldPct;         // 0..100 actual output multiplier
  uint8_t  workerTarget;     // desired active workers
  uint16_t setupCostGold;    // treasury cost to activate a Potential site
  uint16_t reserveStock;     // local buffer / granary if hub
};
```

### 4.2. The 4-Stage Institutional Issue Lifecycle (Fog of War + Autonomous Fallback)

1. **Stage 1 — Symptom Detection (Grounded, Zero Omniscience):**
   - Institution checks local telemetry daily: granary days-of-cover `< 3`, market food price `> 1.5×`, `Unstaffed` work sites, rising `Belief(Threat / Theft / Grievance)` delivered by citizens or `ShiftHandoff`, or falling tax receipts.
   - Opens a typed `CollectiveIssue{kind, severity, targetSiteOrZone, stage = SymptomDetected, bountyGold}` (capped at **1–2 concurrent major issues per institution** to prevent quest spam).
2. **Stage 2 — Diagnosis (`Investigate` — Fog of War):**
   - If the true `cause` of a degraded/blocked site is NOT in `causeKnownMask`, the leader **does not magically know why harvest dropped**.
   - Leader issues `Task(Investigate, site)` — assignable to an NPC scout/guard OR offered to the **Player** as an investigation quest (*"Grain deliveries stopped 3 days ago; find out what happened at the pasture"*).
   - Completing investigation reveals `cause` (adds institution to `causeKnownMask`) and spawns a `Belief(SiteCause)` delivered back to the leader.
3. **Stage 3 — Intervention (Autonomous NPCs AND/OR Player Contract):**
   - Based on diagnosed `cause`, Institution picks a finite lever:
     - `Unstaffed` → raise shift wage / recruit idle day-laborers into `DutyGroup`.
     - `ThreatBeasts` / `ThreatBandits` → post `Task(ClearThreat, site)` with `bountyGold` from `treasury`; simultaneously, if unresolved after `T_wait` days, dispatch own guards/mercenaries (slower, costs treasury, non-zero failure/injury risk!).
     - `BlightOrFault` → `Task(RestoreSite, site)` (fetch cure/parts/mage/craftsman) + emergency rationing/imports.
     - Structural capacity deficit (all active sites healthy, yet `production < consumption`) → scout & fund a **`Potential` site** (`EstablishSite` — e.g., open a new fishing cove, build/open barracks beds, hire fishermen).
   - **If the player ignores it:** the world never freezes. Either the institution's own NPCs eventually resolve it (at a cost) OR they fail, severity escalates, prices climb further, and the bounty increases.
4. **Stage 4 — Resolution, Visible World Recovery & Readability:**
   - When the player (or an NPC team) resolves the cause, one validated `Patch` updates `WorldSite` (`status = Active`, `yieldPct = 100`).
   - Within 1–2 game days: workers return → `food_raw`/`food_meal` output climbs → granary & merchants restock → prices fall → critical hunger & theft drop → `Belief(CrisisResolved, solver)` spreads through taverns & markets → solver gains `civic_rep` and leader trust.
   - **Readability guarantee:** every link in the chain is inspectable via gossip (`Belief`), merchant stock/prices, notice boards, and LLM dialogue projections (no hidden black-box modifiers).

---

## 6. Take / Adapt / Reject Summary for GothicAI

| Mechanism | Decision | Where It Lands |
|---|---|---|
| Strict conservation + **food spoilage** + **goods upkeep sink** | **TAKE** | Stage 1.5 (`strict_economy`) |
| **14-category data-driven commodities & recipes** (`commodities.json` + `recipes.json`, weapons/armor/ammo/tools/potions/jewelry/scrolls) + `UniqueRelic` + `ExternalTrade` | **TAKE** (5-commodity fast preset + 14-commodity full RPG preset on same C++ code) | Stage 1.5 / 1.6 |
| **Water, Hygiene, Sanitation & Illness base loop** (`thirst`, `hygiene`, `relief`, `illness`, `WaterSource`, `Bathhouse`, `Latrine`, `DistrictSanitation`, contamination outbreaks) | **TAKE** (industrial water & fertilizer loop deferred to v2) | Stage 1.5 / 1.6 |
| Damped inventory/clearing price discovery (`BazaarBot`-lite + `Mark-0` $\gamma_p$) | **TAKE** | Stage 1.5 |
| **Granary buffers** + **Supply Edges / Haulers** between rural sites & town markets | **TAKE** | Stage 1.5 / 1.6 |
| **5-rung survival ladder** (savings → household/guild → `RelationSlot::debt` credit → day-labor mobility → theft) | **TAKE** | Stage 1.5 |
| **Ostrom Graduated Sanctions** (3 tiers) + **Polycentric Institutions** | **TAKE** | Stage 1.6 |
| **Public Reputation** (2 B `civic_rep` / `underworld_rep`, indirect reciprocity) | **TAKE** | Stage 1.6 |
| **Becker crime risk + Epstein Grievance/Legitimacy** | **TAKE** | Stage 1.6 |
| **Fog-of-war 4-stage `CollectiveIssue`** (Symptom → Investigate → Autonomous/Player Intervention → Recovery) | **TAKE** | Stage 1.6 |
| Leader personality bias on institutional policy (`greed`/`honesty`/`courage`) & inter-institution rivalry | **DEFER to Stage 1.6 v2** | After v1 rational institutions stabilize |
| 30–50 commodity industrial supply graphs (*Victoria 3* / *X4*) | **REJECT** | Unnecessary fragility & overhead for RPGs |
| Global Walrasian auction / per-tick double auctions at 1M scale | **REJECT** | Unrealistic for medieval locality & too slow |
| Generational aging / births / mortality | **DEFER to Level B (10–50y)** | Only after Level A (1–5y stationary + shocks) is rock-solid |
