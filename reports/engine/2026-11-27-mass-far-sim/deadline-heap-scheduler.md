# Architectural step 3A: a single `IndexedDeadlineHeap` and event `WorldScheduler`

Date: 2026-12-02<br>
Basic committ: `32d1edb25` (after PR #1985, #1988, #1993, #1997).

## 1. Audit of current queues of timers and polling in the engine

 `Jivat/common/world/` code reveals 7 independent red-black trees (`std::set` / `std::multimap`) and frame-by-frame polling of mob schedules:

| Subsystem | Current container | The problem with growing to 100k–1M NPC |
|---|---|---|
| `WorldObjects::FarIdleState::deadlines` | `std::set<std::pair<uint64_t, uint32_t>>` | ~48–64 B heap-node to write, `malloc`/`free` for each step and redevelopment |
| `WorldObjects::FarIdleState::routineDeadlines` | `std::set<std::pair<int64_t, uint32_t>>` | A separate RB tree, duplicates the logic of deadlines |
| `WorldObjects::walkEnds` | `std::set<std::pair<uint64_t, Npc*>>` | ~48–64 B heap-node, O(log N) search by value at cancellation |
| `WorldObjects::walkWorldEnds` | `std::set<std::pair<gtime, Npc*>>` | A separate RB tree on game time |
| `WorldObjects::farStrikes` | `std::multimap<uint64_t, Npc*>` | Stores 8-byte `iterator` in `Npc::farStrikeSlot`, `extract`/`insert` by pointers in the heap |
| `SocietyProjection::deadlines` / `routineDeadlines` | 2 × `std::set<std::pair<..., uint32_t>>` |  48–64 B heap nodes on sleeping actors |
| `WorldObjects::routines` (`MobStates`) | Fact-taking `for (auto& i : routines)` |  `stateByTime(owner.time())` checks on all 178 759 ticks of the day, although the change occurs several times in the game day |

In addition, the engine does not have a single primitive event planner (`WorldScheduler`), which can rely on future gaming games mechanics (/DOT status/effects, cooldowns, mod timers, AI awakenings) without new RB trees or frame-by-frame cycles `O(N)`.

## 2. How it's solved and the traps

### Part A: `IndexedDeadlineHeap<Time, Payload, TieKey>` (`common/utils/deadlineheap.h`, layer `platform`)
- Continuous **4-linen min-heap** (`std::vector<Node>`) + dense handle (`std::vector<uint32_t> posByHandle` + free-list released handle).
- **Zero heap allocations per record** after warming up, dense placement in memory (`~24–32 B` on an active timer instead of `~64–80 B` in `std::set`/`std::multimap`, minimum cache misses when `push`/`update`/`pop`).
- **O(1)** `peek()` / `peekTime()` / `empty()` / `size()`, **O(log₄ N)** `push` / `pop` / `erase(handle)` / `update(handle, newTime, newTieKey)` spot-on.
- ** 1 Trap – Strict Determinism with Equal Time Labels (tie-breaking):**
  - `std::set<std::pair<Time, uint32_t>>` (`farIdle`, `SocietyProjection`) set up equal deadlines for `seq` (`TieKey = uint32_t`).
  - `std::set<std::pair<Time, Npc*>>` (`walkEnds`, `walkWorldEnds`) — by `uintptr_t(npc)`.
  - `std::multimap<uint64_t, Npc*>` (`farStrikes`) — inserted (including `extract` + `insert` at the end of the group with the same `due`); it is a monotonously growing `uint64_t nextSeq++` in the `TieKey`.
  -  `saveFarFights` Saving sorts a copy of records by `(due, tieKey)` before writing – 100% save format byte-in-byte.
- ** 2 Trap – mutation of the heap during bypass (e.g., `prepareSocietyWalk` when changing the camera):**
  - `forEach` at mass cancellation first collects the necessary pointers in the time vector or goes through the picture / tail without breaking the invariants of the heap.
- **The 3 Trap - Events `WorldObjects::routines` (`MobStates`):**
  - In `addMobRoutine` / `load` /time transition (`setTime` or `owner.time() < lastMobRoutineTime` jump), `nextMobRoutineAt` is reset, and in a normal tick one comparison is checked `owner.time() < nextMobRoutineAt`. When triggered, only the changed states are updated and the next moment of transition is calculated for all `MobStates`.

### Part B: Unified `WorldScheduler` (`common/world/simscheduler.{h,cpp}`, layer `rpg`)
- Two independent timelines over the top `IndexedDeadlineHeap`:
  - monotonous simulation (`uint64_t simMs`, step of the world tick);
  - play-time (`int64_t gameTime`, `gtime::toInt()`).
- Supports one-time and periodic timers (`scheduleAt`, `scheduleAfter`, `scheduleRepeating`, `scheduleAtGameTime`, `reschedule`, `cancel`), safe reenterability (colleback can schedule and cancel other timers right during `advance`) and `O(1)` output when queuing empty (~0.5 ns per frame).
- Connected to `WorldObjects::tick()` as the basis for the 3B (step sparse status effects, modifiers, mechanic and mod timers).

## 3. Implementation plan

1. `Jivat/common/utils/deadlineheap.h` —  `IndexedDeadlineHeap<Time, Payload, TieKey>` template without engine dependencies.
2. `Jivat/common/world/simscheduler.{h,cpp}` — `WorldScheduler` with two time scales and reenterable `advance()`.
3. Migration of all 7 RB trees `FarIdleState`, `WorldObjects::{walkEnds,walkWorldEnds,farStrikes}` (`Npc::farStrikeHandle` instead of 8 byte `iterator`), `SocietyProjection`; event `nextMobRoutineAt` for `WorldObjects::routines`; connection `WorldScheduler` in `WorldObjects::tick()`.
4.  `gothic-scheduler-contract` (`Jivat/tests/scheduler_contract.cpp`) contract: randomized order reconciliation against `std::set` and `std::multimap`,  `WorldScheduler` tests and the scaling benchmark on **100k and 1M timers** (`IndexedDeadlineHeap` vs. Q `std::set`).

## 4. Acceptance criteria

- **100% parity:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` non-timed differences `FrameProfile`, byte-in-byte `day30` (`npc-day.csv` / `npc-day-events.csv`).
  - 24h `npc-day-parity` (`dev-ubuntu`): byte-byte `npc-day.csv` (`5dcf93ad69210be0`) and `npc-day-events.csv` (`7c700f8a7530de76`), nonregression `wall_s`.
- **Scaling and contracts:**
  - `gothic-scheduler-contract` (including 100k / 1M timers against `std::set`), `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-wayheights-contract`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`.
  - `debt.py`, `engine_layers.py` (`+0`), `commit_identity.py`, `scripts/check.py run`.

## 5. Measurement results

### Scaling `IndexedDeadlineHeap` vs `std::set` (`gothic-scheduler-contract`)

| Timer volume | `IndexedDeadlineHeap` (4-ary, handle) | `std::set<std::pair<uint64_t, uint32_t>>` | Acceleration / RAM |
|---|---|---|---|
| **100k** (`100k` push + `100k` update + `100k` pop) | **`14.1 мс`** (`push 1.3`, `upd 2.4`, `pop 10.4`), **`2.7 МиБ`** | `58.6 мс` (`push 16.1`, `upd 39.9`, `pop 2.6`), `~6.1 МиБ` | **`4.15×` faster**, **`2.29×` less RAM** |
| **1M** (`1M` push + `100k` update + `100k` pop) | **`42.1 мс`** (`push 12.5`, `upd 6.9`, `pop 22.8`), **`26.7 МиБ`** | `648.6 мс` (`push 497.0`, `upd 146.3`, `pop 5.4`), `~61.0 МиБ` | **`15.40×` faster** (`push 39.8×`, `upd 21.2×`), **`2.29×` less RAM (`-34.3 МиБ`)** |

- Checksum for 100k and 1M the timers are completely consistent with `std::set`; randomized fuzz (24 000 step-up `std::set` and `std::multimap` frequent duplicates of time stamps) and reenterable `WorldScheduler` (`SimMs` + `GameTime`, cancellation/redevelopment from callback, generation-checking of reused slots) – all passed.

### Mac A/B against `32d1edb25` (2 of intermittent passageway, `lockstep`, `--game-parity`)

| Scenario | `world_logic_ns` median (before → after) | `npc_pre_tick_ns` | `parallel_animation_ns` | Naiming diffs |
|---|---|---|---|---|
| **`day30`** (3726 staff) | `371.8 → 374.7 мкс` (`+0.78%`) | `11.2 → 10.7 мкс` (`-4.64%`) | `225.2 → 221.4 мкс` (`-1.72%`) | **`0`** (CSV byte-byte: `2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`) |
| **`city`** (241 frame) | **`1066.6 → 951.0 мкс` (`-10.83%`, `sum -6.98%`)** | `29.0 → 26.2 мкс` (`-9.50%`) | `596.5 → 528.0 мкс` (`-11.48%`) | **`0`** |
| **`tower`** (241 frame) | `714.0 → 728.1 мкс` (`sum +0.41%`) | `21.2 → 21.5 мкс` | `362.1 → 366.0 мкс` | **`0`** |
| **`city_scale`** (1500+ NPC, 241 frame) | `6664.0 → 6641.1 мкс` (`-0.34%`, `sum -2.37%`) | `1350.3 → 1303.1 мкс` (`-3.50%`, `sum -5.02%`) | `2659.8 → 2596.5 мкс` (`-2.38%`) | **`0`** |

### 24 ch `npc-day-parity`  `dev-ubuntu` (6 vCPU, headless lockstep)

- `wall_s`: `189.88 s` (`main` `32d1edb25`) → `191.36 s` (`212634`, noiselessly `0.8%`).
- **100% byte-byte parity:** `npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76`.

### Contracts and guardians

- `gothic-scheduler-contract`, `gothic-workers-test` (`9`), `gothic-archery-contract`, `gothic-render-rig-test` (`38 233`), `gothic-physics-contract`, `engine-platform-link`, `engine-rpg-link` — green-eyed.
- `debt.py`, `engine_layers.py` (`2 → 2 (+0)`, `0` platform-file VM), `commit_identity.py`, `scripts/check.py run --all` (`57 passed`).
