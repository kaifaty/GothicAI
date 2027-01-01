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

The audit retains counter-only candidates separately. It never rewrites
a reference, selects the nearest entity, substitutes a template or treats
a frequent ID as a null sentinel.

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
links remain in the control. A useful next comparison is to observe a
named routine change with a counter-only match in a running world and
check the resulting proxy before any anchor or reservation logic.
