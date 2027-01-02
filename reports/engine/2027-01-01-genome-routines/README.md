# Gothic III routine point selection on Community Patch 1.75.14

[Issue #2919](https://github.com/kaifaty/GothicAI/issues/2919) · [Import profile](../../../docs/asset-migration-converter.md#gothic-iii-reference-installation) · [Report fields](../../../sdk/content/mapping.md#routine-selection)

## Question and method

Which archived points feed the original destination helper, and when can
a different counter explain a missing link? The control is the English,
standard-balance [CP audit](../../../docs/asset-migration-converter.md#community-patch-17514-results-and-gaps).
Keep all source IDs and all diagnostics. Count a candidate as exact only
when one placement matches all 20 bytes and its core is unique.

The reference installation uses executable build 1.75.20108.14. Check
the libraries against the installation inventory. For static inspection
use the Visual Studio tools `dumpbin /exports`, `/imports` and
`/disasm:nobytes`. The table gives hexadecimal offsets from each module's
preferred image base. The findings apply to these binaries. No game
process, saves or script hooks are required. No traces of live NPC
movement were collected.

| Module and offset | Observed operation |
|---|---|
| Game.dll `10DE50` | `gCNavigation_PS::OnPostRead` seeds the work, relax and sleep proxies from the scalar fields. When all four lists are empty it first builds a row from those fields. |
| Script.dll `9A40`, `A030` | `PSNavigation::SetRoutine` checks the name list and returns false for an absent name. |
| Game.dll `10ADC0`, branch at `10B2CF` | The property change handler looks up the routine name and passes three IDs at the same row index to the point setters. Each list has a 20-byte stride. |
| Script.dll `9800`, `9840`, `9880` | The getters for work, relaxation and sleep call the corresponding entity proxies. |
| Script_Game.dll `A99D0`, `A9BC4`, `A9BD8` | `GetRoutineTime` dispatches on species and world time. The second and third offsets locate the branch and species tables. |
| Script_Game.dll `A7467`, `8600` | A path in `SelectRoutineDestination` calls the helper. It requests sleep for phase 0 or relaxation for phase 2. If the result is still None, it asks for work. Phase 1 goes straight to work. |
| Game.dll `1205A0`, `12060E` | The periodic routine dispatcher has a roam or patrol exception and a branch counting valid scalar IDs. The latter requires more than one valid ID. |

[g3dit's editor](https://github.com/georgeto/g3dit/blob/0b31aabbcc900f81acb7643540186f44a7dfbf5e/g3dit/src/main/java/de/george/g3dit/tab/archive/views/entity/NavigationTab.java#L78-L117) displays scalar points in place
of the matching row. Comparing just that display would hide differences.
The [SDK helper](https://github.com/georgeto/gothic3sdk/blob/90bfd344de4510dda7ac9da7461cc7f1eac911f7/util/ScriptCommon/src/ScriptUtil.cpp#L200-L210) illustrates the phase numbers.
The [Android port](https://github.com/matixds99/Gothic-3-Android/blob/b9a9e6802fbb2777538a6183dd20d6cae5d36b50/src/npc_day.cpp#L413-L455) suggested checking the work fallback.
It occurs in the CP helper itself. The dispatcher checks ID validity,
which does not imply the referenced entity exists.

## Matching IDs

The [Reforged investigation](https://github.com/HenrySchwerdt/gothic-reforged/blob/ad8c561515b5c93f978e46704df4c492fa8a8656/docs/research/WIRING_NPC_STATUS.md#L43-L67) motivated a separate
comparison of the first 16 bytes. On this CP build the comparison is
only one step of the lookup.

1. `SharedBase.dll` at `5D810` tests whether any of the four 32-bit
   core words is nonzero. A nonzero counter alone cannot make an ID valid.
   The equality operator at `EA00` compares those four words.
2. On a cache miss, `Engine.dll` at `5370` checks validity.
   `eCEntityProxy::ResolveEntity` at `22E470` passes the property ID
   to the map lookup at `1F0F20`. This selects a bucket before comparing
   keys within it.
3. `SharedBase.dll` at `5D340` adds the counter at byte offset 16 to
   the first unsigned 32-bit word shifted right by three. Consequently,
   identical cores can select different buckets. A unique matching core
   in an offline scan cannot prove the lookup succeeds.

The audit retains counter-only candidates separately. The importer stores
the placement IDs for named routines alongside the original references.
It never selects the nearest entity, substitutes a template or treats a
frequent ID as a null sentinel.

## Archive replay

Run the [audit and verification commands](../../../docs/asset-migration-converter.md#gothic-iii-coverage-audit)
in a fresh private output directory. Inspect `routine_points.selection`
in `coverage.json`. The [synthetic test](../../../scripts/tests/test_content_package.py)
covers phase boundaries and an example where a named work ID differs
from its scalar counterpart.

The world contained 7624 NPC records with navigation. Two had ambiguous
owner IDs. Among 7622 remaining NPCs, each starting name occurred once
in the stored list. The named rows across those NPCs contained 7819
triples. The two sets of slots overlap.

| Input | Slots | Exact | Counter only | Missing core | Unset |
|---|---:|---:|---:|---:|---:|
| Initial scalar fields | 22866 | 5602 | 0 | 17141 | 123 |
| All named rows | 23457 | 5373 | 759 | 17260 | 65 |

Of the 759 named candidates, 615 had an exact scalar counterpart for
the same start name and role. Three frequent missing cores accounted for
16870 named slots. This is a count by core over unique owners, distinct
from the older count by full ID across placements and templates.

### Clock and fallback

Each interval includes its lower bound and excludes its upper bound.
Outside the listed intervals the helper requests work.

| Species code | Sleep | Relax |
|---|---|---|
| 0, 5 (humans and orcs) | 00–06 | 20–24 |
| 9, 11, 14, 15, 33, 34 | 23–24 and 00–05 | None |
| 10, 12, 16 | 04–06 | None |
| 13 | 06–20 | None |
| Other | None | None |

For the 2569 humans and orcs, treating missing archive targets as None
and leaving the initial routine unchanged gives the following candidates.

| Phase | Direct | Via work | No candidate |
|---|---:|---:|---:|
| Sleep | 1463 | 907 | 199 |
| Work | 2346 | 0 | 223 |
| Relax | 1493 | 887 | 189 |

This isolates the helper. It does not predict whether the dispatcher runs,
whether a sector is loaded, which reservation succeeds, or where the NPC
eventually moves. Script changes, patrols, roaming, interaction anchors
and occupancy can change the outcome. The 42778 unresolved navigation
links remain in the control.

## Live comparison on CP 1.75.14

Start a new game with standard balance. Before the first test switch,
compare every nonempty named slot with the same index, name and role
in the NPC's live navigation arrays. Query the archived ID and the
unique placement ID separately through the script entity lookup.

| Named slots | Archived | Read in game | Found by archived ID | Found by placement ID |
|---|---:|---:|---:|---:|
| Exact | 5373 | 5370 | 5364 | 5364 |
| Counter only | 759 | 759 | 0 | 759 |
| Missing core | 17260 | 17185 | 0 | No candidate |

All 23314 readable values matched the original 20 bytes. The game could
not find the owning NPC for 78 slots at this point. Six exact slots had
unavailable destinations even though the owning NPC was present.

For 48 NPCs with two distinct, available destinations, switch from A to B
and back to A. Check the routine name and read the point proxy ID before
calling the role getter. Compare the proxy object and the getter result
with the controlled entity, then confirm both targets are still present.
All 96 switches passed, including 51 with a different archived counter.
The proxy carried the placement's full ID at the time of observation.
This result concerns `SetRoutine` and does not change general ID lookup.

### All named rows

In a fresh session, group the 7819 rows by NPC, visit the alternate
names first and request the initial name last. Check all three roles
after each call. The game accepted 7793 requests and reported the
requested name each time. Of these, 342 changed the active name and
7451 repeated it. The 26 unavailable owners came from five patch
quest layers. Their 78 slots include three exact IDs and 75 missing cores.

| Counter-only slots | Changed name | Same name | Matching object |
|---|---:|---:|---:|
| Work | 54 | 267 | 321 |
| Relax | 47 | 172 | 219 |
| Sleep | 48 | 171 | 219 |
| Total | 149 | 610 | 759 |

All 759 proxies held the placement ID and returned the same object as
the placement lookup before and after the call. Repeating a name can
retain an existing point, so only the changed-name column demonstrates
a transition. The six unavailable exact targets were static objects in
six different world files. Keep them as archive bindings without assuming
they are available to the NPC at runtime.

None of the 17185 missing-core or 65 empty slots returned an object.
Of the missing-core slots, 16795 used the three most frequent cores.
In 1766 of those cases a missing sleep or relaxation point had a working
point available. The probe checked the inputs to the work fallback.
It did not observe path selection or reservations. The game returned
exit code 1 after the probe finished and requested exit. The complete
trace accounts for all 23457 slots, including unavailable owners.

## Choosing work when sleep or relaxation is unavailable

The next experiment called the original CP destination helper in a new
standard-balance game. Set the world clock to hours 2, 4, 5, 6, 12, 20,
22 and 23 in turn. At each hour apply every named row with `SetRoutine`,
read `GetRoutineTime`, and compare the helper's returned entity with the
three point getters. Check that the getters stay stable across the call.
The same 26 rows were unavailable at every hour. All 62344 calls for the
other 7793 rows agreed with the live rule. Choose the requested point
when present, otherwise try work, then return no destination if work
is missing too. The game returned 1 after the complete trace and exit
request. This experiment stops before movement and reservations.

Count a row once for each phase it reached across the eight hours.

| Requested phase | Direct point | Used work instead | Neither |
|---|---:|---:|---:|
| Sleep | 1673 | 975 | 1650 |
| Relax | 1657 | 912 | 195 |

Across all hours 5640 calls used work instead. In 957 sleep and 621
relaxation rows both points were available and distinct. The requested
point won every time. Of the 1766 cases identified for the three frequent
missing cores, 1705 reached the corresponding phase. The other 61 involved
species whose schedule never requests that role.

The catalogue records 1954 unbound roles with a working point in the same
row. Of these, 1893 can occur on the species clock. The game used work
for 1885 of those. Four unavailable work targets ruled out both roles
on their respective rows. Two other rows had an exact sleep or relaxation
binding that was unavailable, so the helper used work there too.

Assuming every archived binding is available gave 38 incorrect predictions
across the eight hours. Supplying the resolvable placement IDs to
`named_destination` accounts for those six objects without changing the
archive graph or hard-coding exceptions for individual NPCs.

## Static targets near the player

Group the 6132 named bindings by the source file of the target placement.
At startup the game resolved all 4546 `shyb.node` and 1577 `.lrentdat`
slots with available owners. Three more `shyb.node` slots belonged to
unavailable owners. The six remaining slots each pointed into a different
`cstat.node` file. They referenced three meshes, two trees and a light.

For each target, read its world transform from the verified member.
One mesh has an identity transform and bounds far from the origin. Use
a nearby placement inside those bounds as the visit location. Select six
other objects from the same file, including three with the same component
list, and three dynamic points that resolved at startup. Require unique
nonzero cores and unique placement records for the controls.

In a new standard-balance game, use `Entity::Teleport` to visit each
routine owner. Check all six rows at startup and five times per visit,
about 2.5 seconds apart. Apply the same routine name and request the
affected role at 12 for work, 2 for sleep or 22 for relaxation. Compare
a fresh lookup of the target ID, the navigation getter and the destination
helper. Restore the clock after each call. Finally move only the player
back to the start with `MoveTo` and take five more samples of each row.

All six targets were absent at startup. During all 30 local samples the
camera was within three metres of the player. The target and all six
same-file controls resolved and were cached. The helper picked the target
in every case. The sleep target also resolved during a neighbouring visit,
disappeared on a distant visit and returned on the local visit. When only
the player moved back, the camera stayed over 700 metres away and the
last target remained available. A separate run using only `MoveTo`
resolved no static controls. Its 216 observations cannot demonstrate
local availability.

| Decision in the teleport run | Calls |
|---|---:|
| Requested static point | 55 |
| Work instead of sleep or relaxation | 52 |
| No work point available | 109 |

Using all archive bindings as live IDs misses 161 of the 216 decisions.
Excluding all static points misses 55. Requiring `IsCachedIn()` on the
static point misses 15, and requiring `HasProcessingRangeEntered()`
misses 20. Passing the currently resolvable IDs to `named_destination`
matches all 216. Keep the existing bindings and refresh availability
at selection time. These visits establish neither a streaming radius
nor whether an NPC can reach or use the chosen object. Both runs
returned exit code 1 after the complete traces and exit requests.

## Quest sectors and routine owners

The 26 missing rows belong to 26 different NPCs. To reproduce the
grouping, take the full owner IDs that failed lookup in the initial
[named row check](#all-named-rows). Find each placement in the private
catalogue and group by `records.source`. For each of the five resulting
`.lrentdat` files, check the layer name in the adjacent `.secdat`
member and look up its sector in `[Sector.List]` in the world's
`.wrldatasc`. Read the members through the verified payload index.
Keep the original spelling of sector names for the game API.

Bind a JSON array of the distinct absent owner IDs in lowercase hex
to `?` in this read-only query. It returns one row per source without
printing IDs or paths. The owner counts and routine counts both came
back as 1, 3, 5, 8 and 9.

```sql
SELECT count(*) AS owners, sum(json_array_length(r.fields, '$.routines')) AS named_rows
FROM records AS r
JOIN json_each(?) AS ids ON ids.value = r.key
WHERE r.category = 'placement'
GROUP BY r.source
ORDER BY owners;
```

### Registration and activation

Start two new games in separate copies of the reference installation.
Set the `ge3.ini` preset `ExtendedContent` to true in one and false in the
other. In each, enumerate `gCWorld::GetSectorAt` and check each sector by
name with `GetSector`. Request each sector on and off separately, then
all five on and off together through `World::SetSectorStatus`. Take six
samples before the first request and three after each of the twelve
individual or grouped changes requested. Resolve all 7819 row owners
afresh by full placement ID before attempting to set a routine.

| Observation before any folder or import request | Preset on | Preset off |
|---|---:|---:|
| Registered sectors at startup | 274 | 274 |
| Target sectors registered | 0 of 5 | 0 of 5 |
| Sector status requests accepted | 0 of 20 | 0 of 20 |
| Samples | 42 | 42 |
| Target owners found per sample | 0 of 26 | 0 of 26 |
| Other rows with a resolvable owner per sample | 7793 | 7793 |

With the preset off, also check one available NPC from each of the
32 other sectors with named owners and a stored `false` value. All
32 sectors were registered and disabled. `GetSectorForEntity` matched
the expected sector for every control. Filtering out all placements
with that stored value would drop 535 available NPCs.

In the same disposable session, `EnableSectorFolder` returned success
but the folder still reported disabled. Direct `ImportSector` calls
with the five virtual `.sec` paths returned no sectors. The registry
still held 274 sectors. A second round of status requests in that
session left all 26 owners unavailable.

Keep the archive rows. Check the owner before evaluating its points.
This accounts for the 78 untested slots at startup, including three
exact bindings on one NPC. The other 75 slots still lack matching cores.
Neither preset registered the five sectors. Both completed runs
returned 1 after the exit request. An earlier probe stopped at the
first missing sector and is excluded.

### Local sector list

The tested installation contains two different lists for the main world.
Check `Ini/G3_World_01_local.wrldatasc` alongside the packed `.wrldatasc`.
Within `[Sector.List]`, ignore commented lines, match keys to the base
names of the 296 main-world `.sec` files case-insensitively and keep
absent keys distinct from `false`. Count only keys with a sector file.

| Local entry | Packed entry | Sectors | Registered at startup |
|---|---|---:|---:|
| true | true | 226 | 226 enabled |
| false | false | 48 | 48 disabled |
| absent | true | 1 | 0 |
| absent | false | 5 | 0 |
| absent | absent | 16 | 0 |

Use fresh, disposable copies with alternative balancing off. After the
hero can move, enumerate the registry and check each entry by name,
virtual path and enabled state. Read both files of each sector
(`.sec`, `.secdat`), the five quest layer pairs (`.lrent`, `.lrentdat`)
and the packed world list through Genome's archive manager. All 603
reads matched the offline sizes and 32-bit FNV-1a checksums in each
run. The sector count stayed the same across each read pass.

In the second copy, insert only two keys into the local list. Set the
quest sector with one owner to `false` and the one with three to `true`.
The registry grew from 274 to 276 by exactly those sectors. All four
owners resolved to the expected sectors. Only the three in the enabled
sector returned true from `IsEnabled()`. The remaining 22 owners
stayed absent.

In the third copy, omit the local file. The 280 registered sectors
matched the packed list, including the six omitted locally. All 26
owners resolved in the five disabled quest sectors. Enable all five
with `World::SetSectorStatus`, then disable them again. All ten calls
succeeded. Take three samples per state. The number of enabled owners
went from 0 to 26 and back to 0. All 26 remained addressable throughout.
The other 7793 rows retained resolvable owners in all three runs.

At the last sample of each state, call `SetRoutine` for every target
owner and compare the three getters with direct ID lookup. In each
state all 26 calls selected the requested name. One NPC returned all
three expected points. The other 25 returned no points in any role,
consistent with 75 slots lacking a matching core. These calls test the bindings.
They do not establish which quest activates a sector or where an NPC
walks. All three probes completed before the game returned 1 on exit.

For new-game replay, record whether the local file is present and
which sector names it lists. In these runs Genome used the local list
in full, without filling gaps from the packed list. For these 26 NPCs,
registration governed owner lookup. The boolean
governed activation. Keep both observations separate from archive
coverage and retain the original installation unchanged.

### Origins of the 75 unresolved slots

All 25 owners with missing points store the same three nonzero IDs,
one per role. Each has one named routine. The three scalar start
fields repeat the corresponding list entries byte for byte. The other
owner in this 26-row sample uses one existing placement for all three roles.

To reproduce the grouping, bind the same 26 owner IDs as in the
[sector query](#quest-sectors-and-routine-owners). Group the named
slots by their full 20-byte destination. Three destinations
occur 25 times each. The control contributes three slots for a fourth
destination.

```sql
SELECT count(*) AS slots, count(DISTINCT l.key) AS owners
FROM links AS l
JOIN json_each(?) AS ids ON ids.value = l.key
WHERE l.category = 'placement'
  AND l.relation IN ('gCNavigation_PS.WorkingPoints',
                     'gCNavigation_PS.RelaxingPoints',
                     'gCNavigation_PS.SleepingPoints')
GROUP BY l.destination
ORDER BY slots;
```

All three repeated IDs have a zero counter and distinct nonzero
16-byte cores. Over the 7819 named rows in the [archive replay](#archive-replay),
4350 owners use the same ordered triple of full IDs. These cores also
account for all 16870 slots in the three most frequent missing-core
groups. Count each role once per named row, excluding scalar fields.

| Role | Same full ID | Same core, other counter |
|---|---:|---:|
| Work | 4355 | 670 |
| Relax | 5147 | 767 |
| Sleep | 5165 | 766 |

Follow each placement's full creator ID. Compare the start fields
and the named lists separately by routine name and role. For 24 NPCs,
all 72 named slots match their 17 unique creator templates exactly.
One more NPC references a duplicated creator ID. Read both headers
from the template members, since the catalogue retains only the first.
Both carry the same routine and all six matching fields. Keep the
creator ambiguous. As a control, all three resolved slots on the
remaining NPC differ from its creator's points even by core.

In the effective template archives of 1.60.25931.29, 1006 NPC headers
already carry this full triple in both the start fields and the sole
named row. CP 1.75.14 has 1046 such headers. Count headers with NPC
and navigation components, a matching start name and no helper or
deletion flag. No placement parsed from the older world had any of
the 25 owner IDs.

Check all generations of `Projects_compiled` and `Templates` in both
installations with `pak.entries`, including superseded members. No
placement or template definition read by `world.catalog_entities`
matched any of the three cores.

A separate scan of the decoded member bytes found 156 additional
core occurrences in two CP `.lrentdat` files with a zero string table
offset. They form 26 groups of six, with the same role order twice.
The spacing of the IDs fits three scalar properties followed by
three single-entry arrays. Neither file contains any of the 25 owner
cores. Without the string tables we cannot confirm the field names.
Keep these byte matches out of the parsed counts.

The evidence supports shared template defaults. It does not show
that the engine reserves these IDs as null values or that 75 world
objects were deleted. Preserve the references as unresolved. In the
[activation experiment](#local-sector-list), the three point getters
returned no object for any of the 25 owners even with all five sectors
enabled.
