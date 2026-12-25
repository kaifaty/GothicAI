# `common/society/` — NPC society simulation core

Core `society-core` Stand Society ([`docs/society-sim.md`](../../../docs/society-sim.md)): World of Events on Unloading
`society-world` (v1, v2 and v3), the schedule according to the rules of the engine, magazine, pictures; customized
([`data/society/config.json`](../../../data/society/config.json)) — people's needs, and with its `decisions` section, the choice
classes: menus, masks, teacher-utility and random politics.

**Folder rule: nothing from the engine.** Only the standard library is included here C++ and rapidjson neither `Tempest`neither
`world/`, no `game/` or other files `common/`. So the test bench assembles the core in a separate library, and then the engine
will assemble the same nucleus in its own. The build follows the rule itself: the `society-core` goal in the paths of inclusion has only this one
folder and rapidjson, and the engine’s general source list (`OpenGothic`) skips this folder.

- `society.h` — the entire open interface: world, state, events, engine rules (`StartDelay`, `SettleDelay`,
  `StartStateSeconds`, `NearPointCm`, `FollowStates`), `loadWorld`, `makeSim`, `reset`, `advance`, `save`/`restore`,
  `drainEvents`, `stateEndAt`, `startStateAt`, length-transfer;
- `world.cpp` — reading v1/v2/v3 upload, rooms and owners and settings file (needs, `ZS_*` table, types of items,
   `characters.json`)character, daily schedule of each NPC, `Npc::endTime` end of state, schedule
  monster;
- `sim.cpp` — the order of events, the rules "only schedule", needs (segments, crossing thresholds in the queue), the path to the
  edges and path points for positions in marks;
- `decide.cpp` — solutions: decision points, menus and masks, places around the point (`Nearby`), armor, place of order
  (`routinePlace`) and eviction of selected classes, selected classes and their end, teacher (`teacherScores`,
  `teacher`) and `randomPolicy`;
- `social.h`, `social.cpp`, `social_teacher.cpp` — S6-a social simulation core (disabled unless `config.social.enabled == true`): compact
  social memory (`RelationSlot` 12 B, `BeliefSlot` 16 B, `Task` 32 B), universal `DutyGroup` shifts with proportional
  pay and `ShiftHandoff`, 3-resource economy (`gold`, `food_stock`, `goods_stock`) with dynamic prices and merchant
  refusal (`aff <= -50`), Class I/II paired protocol (`Approach -> 2-option Respond [Accept, Decline] -> PairedActivity`,
  `JoinChat` up to 4), personality-gated `Steal`, validated `Patch` API, `Traveler` v2 migration (up to 4 beliefs),
  Social Teacher and human-readable `--trace` formatting;
- `placeindex.cpp` — queues by place and type, available for seat issuance and selected holders; re-indication;
- `reach.cpp` — what the `decisions` section gives the world when it loads: the locations of variants on the points of the network with their views (in the
  number of rooms and spaces `places.json`), the place of order at each point (`World::spots`: mobsi points and free spaces
  points in 8 m,)access by appearance, business needs and list "nothing to satisfy";
- `core.h` — rules common to `sim.cpp`, `decide.cpp`, `social.cpp` and `reach.cpp` (not interface);
- `journal.h`, `journal.cpp` —  v2 (v3 with needs, v6 with solutions, v8 with S6-a social events and action masks) and five-minute CSV scores with positions,
  levels of need and source and purpose of employment.

Utility - `game/societyday.cpp` (`gothic-society-day`, with `--trace`), verification — `tests/society_core_contract.cpp`
(`gothic-society-core-contract`) and `tests/society_social_contract.cpp` (`gothic-society-social-contract`), reconciliation with the engine’s native day – [`scripts/society_parity.py`](../../../scripts/society_parity.py), a needs map under the schedule —
[`scripts/society_needs_report.py`](../../../scripts/society_needs_report.py), fence-book —
[`scripts/society_day_report.py`](../../../scripts/society_day_report.py).
