# Item wake — 29–30.10.2026

 **done** status according to the specified criteria: `pile-far` search, two event windows, functional cases with shells and boxes, three native contracts passed. Artificial `pile` is given separately and does not affect acceptance.

## What's changed

- Before the fixed step Jolt active dynamic bodies look for objects in their AABB +50 cm. Circle traversal is limited to 32 queries and 8 created bodies per step. Search is based on existing `SpaceIndex`; the creation of bodies is performed after bypassing the index.
- `[GAME] item_wake=1` default;  Marvin `toggle item_wake` and `ITEM_WAKE` are available in launchers. OFF retains the previous rule. New bodies are created by sleepers; existing retain mass, sleep and speed. Keeping physical steps on 8 leaves time for normal contact Jolt.
- The subject below the lower limit of the world at 100 m or with infinite coordinates returns to the full matrix of the last dream, and before the first dream - the creation of the dream. Both speeds are zero, the body is asleep, the `item recovered` event is written in a journal. Returns are valid for both flag values. Format of the save as before; after loading, the reserve position becomes loaded.
- `origin/main` with PR #561 squash merge-committee `1b038f758`. Shells, their stock 1 cm, Jolt and `docs/physics.md` task did not change. The Item Diagnostic Physical Framework takes into account the reference points of an existing convex shape instead of empty wide frame angles Jolt; search frame and water boundaries are maintained.
- `docs/features.md` the project map contains a flag and a test bench. The latest sequel changes only the preparation of the game test bench and this report; prepared physics, contracts, water and destruction preserved.

## Preparation and measurement

Ryzen 3950X / RTX 3080, via `gq quiet`, `RYZEN_CLEAN_IDLE_HOURS=0`; world `NEWWORLD.ZEN`, seed 73013. All four game runs use one build `4cdde1eacd8a`. Four types of Item: coin, bottle, sword, apple. Hero is further than 10 m from each subject.

The only repetition of preparation with the separation of the heights of the release again gave the bottle failure, although the initial intersections were 0. By the solution of the problem director, further search for the cause is stopped: 50 items are placed by the grid 10×5.  **98,828125 cm** is the maximum size of the physical frame X/Z **93,828125 cm +5 cm**. Each object is created sleeping on a +0,05 cm support, with the full matrix and zero speed being maintained. The 8 is naturally removed from the body; before the first event all 50 objects without bodies. Initial 0 intersections in all productions. Four objects of functional cases still fall and fall asleep naturally.

For load `slowmo 4` gives game frames 8/9 ms. Native step counter excludes frames with zero steps and prohibits frames with several steps. The timer is taken only from the frame that has advanced one physical step; the pictures and rays of the test bench are not included in it. `pile-far` contains 720 counts, each event window - 180 counts for exactly 3000 game MS.

## Three functional cases ON/OFF

All 12 checks have been completed. Before each exposure, four objects without bodies; in OFF, the moving body passes without waking them, in ON, the normal contact moves objects.

| `ITEM_HULLS` | Impacts | Moved >5 see OFF/ON | OFF/ON bodies created | Immersion >5 see OFF/ON | Below the world of OFF/ON |
|---|---|---:|---:|---:|---:|
| 1 | Falling NPC | 0 / 2 | 0 / 4 | 0 / 0 | 0 / 0 |
| 1 | The wreckage of the box | 0 / 1 | 0 / 4 | 0 / 0 | 0 / 0 |
| 1 | rolling object | 0 / 1 | 0 / 4 | 0 / 0 | 0 / 0 |
| 0 | Falling NPC | 0 / 1 | 0 / 4 | 0 / 0 | 0 / 0 |
| 0 | The wreckage of the box | 0 / 2 | 0 / 4 | 0 / 0 | 0 / 0 |
| 0 | rolling object | 0 / 1 | 0 / 3 | 0 / 0 | 0 / 0 |

Maximum immersion of the physical framework in these cases: **2,387 cm**. The test bench requires contact with at least one object, not the creation of all four bodies.

## Cost of search: `pile-far`

The same six ragdolls and pulses every 100 ms; the grid of objects moved to 3 m for the original aggregate AABB bodies. During the entire interval, no item was included in the extended search area.

| Indicator | OFF | ON | Criterion |
|---|---:|---:|---|
| p95 one step, ms | 1,396018 | 1,396831 | ON−OFF ≤0,2 ms |
| Difference ON-OFF, MS | — | **+0,000813** | passed |
| Native countdowns | 720 | 720 | countdown |
| Bodies-free objects in the beginning | 50 | 50 | 50 |
| Crossing the search area / created bodies | 0 / 0 | 0 / 0 | 0 / 0 |
| Minimum gap in the frame, see | 326,813 | 326,820 | >50 |
| Immersion >5 cm/below world | 0 / 0 | 0 / 0 | 0 / 0 |

The first one was packed with a lot of stock; no re-averaging was required. Older `slowmo 2` measurements are not used: one count could include 0 or 2 physical step.

## Realistic developments: `event`

First, one NPC killed falls on a portion of a grid of 50 bodyless items. Then a box with a gap of 20 cm to the edge of the grid breaks next to it; the same 50 items are retained. There's no constant pulse. After falling into ON, seven bodies still exist, so the second window starts with 43 objects without bodies.

| Window 3 s | p95 OFF/ON, MS | OFF/ON bodies created | Moved >5 see OFF/ON | Immersion >5 see OFF/ON | Below the world of OFF/ON |
|---|---:|---:|---:|---:|---:|
| `event-ragdoll` | 0,864839 / **0,874418** | 0 / 7 | 0 / 2 | 0 / 0 | 0 / 0 |
| `event-debris` | 1,333249 / **1,333000** | 0 / 6 | 0 / 3 | 0 / 0 | 0 / 0 |

In each of the four 180 windows, the last countdown is on 3000 ms. Both events fit into **p95 ≤2 ms**. Maximum immersion ON: 0,290 cm after NPC and 3,962 cm after debris.

## Artificial `pile`: Information only

Six bodies with repeated pulses and the same grid of 50 items, 12 game seconds; 720 native-counting. This regime also measures the cost of these contacts and does not affect the cost of the contact exit code.

| Indicator | OFF | ON |
|---|---:|---:|
| p95 step, ms | 1,363767 | **2,566022** |
| Object bodies created | 0 | 25 |
| Moved >5 cm | 0 | 11 |
|  AABB dives deeper than 5 cm | 0 | **1** |
| Maximum immersion, see | 0 | **10,515625** |
| Objects below the world | 0 | 0 |

`floor_falls` — A conservative signal of the lower bound of physical AABB sinking deeper than 5 cm under the floor below its center, not just a complete failure of the body. Exceedings in artificial `pile` are retained in the results; it does not apply to the mandatory event windows. All four game runs have no `item recovered` recordings.

## Contracts, assemblies and previous inspections

 `engine-targets.sh` final launch after grid change: **exit 0**, all three contracts passed;  Linux and macOS builds have passed. In the existing 16 physical contract, OFF/ON combinations × four source categories × shell/boxes;  32/8 limits checked, state preservation and return.

The water and destruction code from the previous sequel is saved. Native water tests are again in the final contract; the game's destruction test bench has not been re-started:

| Verification | Result |
|---|---|
| Sleeping Item in the water | it preserves the body at OFF and ON |
| Deep water, 30 s | there is no false return; the subject sleeps on −14987,012 cm (box) / −14984,000 cm (shell); these checks are included in the final contract |
| `destruction.bench` + `destruction_compare.py functional` | both exit 0, `pass=true`: 24 debris  15000 ms sleep, destruction after 4 arrows;  1/5 drops m checked |

`water.bench` not fixed or re-started: the user confirmed defective main training (4,27 cm). Temporary debugging output of training removed; refundable logbook retained.

## Launch teams

From the root worktree:

```sh
RYZEN_CLEAN_IDLE_HOURS=0 \
REMOTE_ENV='JIVAT_BASE_CACHE=/home/kaifaty/gothic-ai/item-wake/base-cache JIVAT_BASE_STORE=/mnt/shared/gothic-ai/item-wake/base-store' \
  ~/.codex/checks/gothic/engine-targets.sh . \
  gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract

export BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet RYZEN_CLEAN_IDLE_HOURS=0
export RYZEN_LOCK_WAIT=3600 TIMEOUT=600 WORLD=NEWWORLD.ZEN
export JIVAT_BASE_CACHE=/home/kaifaty/gothic-ai/item-wake/base-cache
export JIVAT_BASE_STORE=/mnt/shared/gothic-ai/item-wake/base-store
ITEM_WAKE=0 ITEM_HULLS=1 scripts/bench.sh item-wake "$PWD/.bench/item-wake-20261030-resume/off-grid"
ITEM_WAKE=1 ITEM_HULLS=1 scripts/bench.sh item-wake "$PWD/.bench/item-wake-20261030-resume/on-grid"

# Only the first three functional cases; file name saves the launch without intro.
mkdir -p .bench/item-wake-20261030-resume/legacy
awk '/^slowmo 4/{exit} {print}' scripts/bench/item-wake.bench > .bench/item-wake-20261030-resume/legacy/item-wake.bench
ITEM_WAKE=0 ITEM_HULLS=0 scripts/bench.sh "$PWD/.bench/item-wake-20261030-resume/legacy/item-wake.bench" "$PWD/.bench/item-wake-20261030-resume/legacy-off"
ITEM_WAKE=1 ITEM_HULLS=0 scripts/bench.sh "$PWD/.bench/item-wake-20261030-resume/legacy/item-wake.bench" "$PWD/.bench/item-wake-20261030-resume/legacy-on"
rm .bench/item-wake-20261030-resume/legacy/item-wake.bench
```

Initial results are not added to git: `.bench/item-wake-20261030-resume/{off-grid,on-grid,legacy-off,legacy-on}/events.jsonl`, run logs near and `contracts-final.log`. The results of the destruction: `.bench/item-wake-20261030/destruction/` and `destruction-functional.json`. All four game launches have been completed with exit 0. Last preparation committee — `f7a7d1070`.
