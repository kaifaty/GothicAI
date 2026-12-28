# Familiar roads NPC

2026-10-16. [ 4 navigation phase](../../../docs/navigation.md). Implemented `KnownRoads`, so far only for the teams of the test bench. Graph taken from `WayMatrix`, the book of places read unchanged.  NPC movement, eye, memory, navigation grid and bridge protocol were unchanged.

**Larez builds a path through the familiar side passage 136,85 m goal-point. A stranger from the same gate passes 142,42 m through familiar streets, then remains 14,06 m "with eyes".** The full network gives 113,94 m: even the local does not know all the abbreviations. After adding the city tavern, Lobart's remainder falls **7,80 → 0 m**. Ryzen, 50 NPC:  **371/885 µs** knowledge building, one **8,59/32,87 µs** request, median/p95.

## Design

[KnownRoads](../../../Jivat/common/game/knownroads.h) stores a common immutable graph and separate masks of familiar nodes and ribs on NPC. [Implementation](../../../Jivat/common/game/knownroads.cpp) does not address the world, physics or grid. Coordinates and lengths inside - centimeters, regular rib lengths are preserved.

- All TA per day is read by existing `Npc::forEachRoutine`, sorted by time; the transition from the last point to the first point is also taken into account. The free point TA is tied to the nearest real node of the network. Between the neighboring TA remembers the shortest path on the staff graph. Every TA is marked with nodes up to **40 m net** and the edges between them.
- Large rib – both ends have `kind=road|street` through `places.json: points[name] → places[index]`. The radius of **300 m net** is considered to be from the entire 40-meter neighborhood TA; only large ribs and their nodes are added. The radius distance can pass through a small edge, but it itself does not become familiar from this.
- NPC without the current world's TA allowed or with an explicit `stranger` gets only large roads within a **300 m from the point of origin** radius, with no TA neighborhood and no daily routes.
- `add` for vapoint opens its 40-meter neighborhood; for the place - the neighborhood of all related nodes in (their absence, the nearest node to the anchor / center is used). The shortest **only on the big roads** connector is added to the previous knowledge, without being limited to the original 300 m. If no such connector exists, the neighborhood remains a separate familiar site, the team returns the site `major_connection=false`.

Search starts at the nearest **familiar** node. Dijkstra misses any unfamiliar rib; among the attainable familiar nodes is chosen closest to the goal in a straight line. The answer contains nodes and edges, the length of the rough part, the displacement from a predetermined start to the first node, the straight residue and the single direction to the target. `goal_in_known` means matching the target with a familiar node with a tolerance **1 cm**; familiar but disconnected area is not attainable. If there is no knowledge, the whole straight residue is given to the eyes.

When requested, unknown coordinates and topology are not involved in the choice of path, remnant and flag. A complete network is used to acquire knowledge; A separate standard of the full network calculates only the test bench.

## One start, one goal: local and stranger

[Scenario](acceptance.bench), NEWWORLD, preservation of the first chapter, time 12:00, seed 7. The beginning of both **request** — `NW_CITY_ENTRANCE_MAIN`; target `NW_CITY_HABOUR_PUFF_02_01` in the port quarter. The test bench transmits the same coordinates, NPC is not teleported and do not go this route: it is the rough path that is checked.

Local -- **Larez**, `VLK_449_LARES`both TA are `NW_CITY_HABOUR_02_B`. Alien - `VLK_458_RUPERT`, clearly labeled `stranger` with appearance at main gate; his own TA is ignored when building knowledge.

| Knowledge | Reber's on his way | Rough way, m | Looking further, m | Target in the familiar | Start shift, m |
|---|---:|---:|---:|---|---:|
| Full network | 18 | **113,94** | 0 | yes | 0 |
| Larez | 19 | **136,85** | **0** | yes | 0 |
| Stranger | 22 | **142,42** | **14,0554** | no | 0 |

Larez completes the route through `NW_CITY_HABOUR_POOR_AREA_01 → NW_CITY_HABOUR_PUFF_03 → NW_CITY_HABOUR_PUFF_02_01`. The latest **two ribs small**: He knows this side passage around his routine. The stranger walks down the street along the harbor and ends up in **`HAFEN`**. Its remainder is **14,0554 m**, direction XYZ **`[-0,590526; -0,000445; -0,807018]`**. All his 22 ribs are big.

An important feature of the original book: **`CITY_HABOUR_POOR` whole-face `street`**, so the stranger knows many port lanes. The difference here is given by a real side passage and the surroundings of Lares; no special filtering by the name of the lanes. A shorter route to the full network also doesn't mix with local knowledge.

## How much does anyone know

Totally `WayMatrix` **2 959  3 402 unique undirected edges**. Free points are not included, isolated staff nodes are included in the denominator. Big ribs **1 035 (30,42%)**. Shares are lower – from the entire network, to any additions.

| NPC | Node | Percentage of nodes | rueber | Rib fraction |
|---|---:|---:|---:|---:|
| Lobart, `BAU_950_LOBART` | 455 | 15,38% | 549 | 16,14% |
| mallet, `BAU_954_MALETH` | 428 | 14,46% | 517 | 15,20% |
| Guard of the main gate, `MIL_309_STADTWACHE` | 495 | 16,73% | 587 | 17,25% |
| Yora's market merchant, `VLK_408_JORA` | 593 | 20,04% | 691 | 20,31% |
| Xardas, `NONE_100_XARDAS` | 47 | 1,59% | 47 | 1,38% |
| Larez | 502 | 16,97% | 606 | 17,81% |
| Stranger at the gate | 471 | 15,92% | 563 | 16,55% |

The guard has two TA in `NW_CITY_ENTRANCE_GUARD_01`; Yora – hotel bed, retail outlet and beer area; Xardas TA in `NW_XARDAS_TOWER_IN1_28`. Full names and times of TA are saved in the images.

## Added space and honesty of the way

Lobart's been handed over **`CITY_HABOUR_TAVERN01`**. Start of both queries – `NW_FARM1_LOBART`, the purpose of the place — `NW_CITY_HABOUR_TAVERN01_01`. Before adding the target node, he is unknown; after the addition, a complete familiar path appeared.

| Lobart | Familiar knots/ribs | Rough way, m | Remainder, m | Endpoint |
|---|---:|---:|---:|---|
| Do | 455 / 549 | 291,86 | **7,7967** | `NW_CITY_PATH_HABOUR_12` |
| After `roads add` | 492 / 598 | 276,03 | **0** | `NW_CITY_HABOUR_TAVERN01_01` |
| Full network | 2 959 / 3 402 | 236,85 | 0 | same-goal |

Added **37 nodes and 49 ribs**, `major_connection=true`. The previous knowledge is fully preserved.

In four recorded paths, **all 127 rib-passing** is independently matched to the mask of knowledge of the corresponding image: **0 rib-streak**. Additionally checked the neighborhood of each pair of nodes, the sum of lengths and the shortest path in the familiar subgraph. For the local and the outsider, a separate round confirmed that the endpoint has a minimum straight residue among all achievable familiar nodes. [Verification and drawing](render.py), [starting-way](raw/roads-paths.jsonl), [knowledge-mask](raw/roads-snapshots.jsonl).

## Maps from above

Gray shows the entire staff network, blue - familiar to Larez, orange - a stranger. The thick line is the rough path, the black dotted line is the standard of a complete network; red dotted - the remainder of the eyes. A circle is the same start, a star is the same goal. Axes - world X/Z in meters, floors are superimposed in projections.

![Knowledge in the world](world.png)

![City and two routes](city.png)

## Price and checks

Ryzen 9 3950X, **16 cores/ 32 flow**, GCC **15.2.0**, RelWithDebInfo, `gothic-body-runner --mode lockstep`, windowless and graphical. All assemblies and runs are made under a common `body-simulation.lock`, separate packs; file-only `~/gothic-ai/nav-roads/`.

Taken **50 different NPC with TA**, first by name instance, **20 repetition**, total **1 000 knowledge and 1 000 Query** to one port target.  NPC 's starting positions differ. The timer of the building includes the allocation of masks and the search for routes of routine, surroundings and roads; reading TA and binding their names to a graph prepared in advance. Copying general `WayMatrix`, reading a book, full network benchmark, and writing JSON are excluded from timers. [Every measurement](raw/roads-timing.jsonl).

| Operation on NPC | Median, Mx | p95, µs | Medium, mx |
|---|---:|---:|---:|
| Building knowledge | **371,28** | **885,42** | 403,94 |
| One request for a way | **8,586** | **32,872** | 11,386 |

By Average: Building Knowledge for All 50 — **20,20 ms**one request for each — **0,569 ms**. It is the price of this set of routines and goals, without movement, eye, or memory.  Mac was not started: for the price is enough Ryzen.

A separate goal **`check-navigation-roads`** assembles only module and [graph](../../../Jivat/tests/navigation_roads_contract.cpp), without the engine and game assets. [Contract passed](raw/contract.txt): boundary 40/300 m over the network, short in a straight long-distance bypass, daily cycle, explicit and automatic stranger, adding space and long-distance connector, unfamiliar gap between large roads, disconnected familiar island, empty graph, **16 similarly**. Replacing unknown coordinates and edges with very profitable abbreviations does not change the response of the query.

Assemblies **`Gothic2Notr`  `gothic-body-runner` 's on the Ryzen have passed**. Final compilation of **`Gothic2Notr`  Mac passed through** (RelWithDebInfo, two build tasks, game not running).  pytest and e2e did not run: server Python and the common protocol did not change.

## Commands and repetition

[Stand teams](../../../Jivat/common/game/knownroadsbench.cpp):

```text
roads load <absolute_places.json>
roads on <instance|id:N|eye-index|player> [spawn_waypoint]
roads stranger <actor> [spawn_waypoint]
roads add <actor> <place|waypoint>
roads path <actor> <place|waypoint> [start_waypoint]
roads snapshot <tag> <actor>
roads actors [instance-substring]
roads bench 50 <goal> [repeats]
```

`on` reconstructing knowledge from TA, `stranger` – without them; additions live until the next rebuilding/loading of the world. Optional start and appearance set the coordinates of the calculation and do not move NPC. After downloading another world, you need to re-load it again `roads load`. The graph is written once in `roads-graph.json`, the rest of the data is — JSONL.

On Ryzen, place this checkout in `~/gothic-ai/nav-roads/source/`, copy the book in `~/gothic-ai/nav-roads/places.json`, save `save_slot_1.sav` next to it; general assets are read from `~/gothic-ai/game/`. Isa checkout:

```bash
bash reports/navigation/2026-10-16-roads/run.sh build
# When 124 code repeat: 90-second pack releases the common lock.
OUT="$HOME/gothic-ai/nav-roads/runs/repeat" \
  bash reports/navigation/2026-10-16-roads/run.sh run \
  "$PWD/reports/navigation/2026-10-16-roads/acceptance.bench"
```

Conclusions and inputs absolute; `OUT` must be new. `TASK`, `BUILD`, `SAVE`, `PLACES`, `GOTHIC_DIR` can be redefine. For the final compilation on Mac: `BUILD="$PWD/Jivat/build" bash reports/navigation/2026-10-16-roads/run.sh build`.

Copy `roads-*` from output to `raw/`, then `uv run --no-project --with matplotlib python reports/navigation/2026-10-16-roads/render.py reports/navigation/2026-10-16-roads/raw`. The initial data together with the contract withdrawal are **457 783 byte**, less than 1 MB; [summaries](summary.json) and PNG is reproduced from them.
