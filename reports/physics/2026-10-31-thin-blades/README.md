# Thin blades: the deepest point of contact Item

2026-10-31. **PASS: 4/4 native contract and 8/8 gaming diagnostics, all exit 0.** The depth comparison preserves the deep EPA pair at thin blades and the initial face-to-face contact angles. The full `gothic-physics-contract` is carried out with monster push; pass through `gothic-ragdoll-contract`, `gothic-ragdoll-save-contract` and `gothic-placed-items-contract`. All game launches are performed consistently on Ryzen via gq: He holds both swords in the scene and control maximum <5 see and no returns; OFF plays one return in each of the four launches. Only native contracts were launched on Mac.

Logs of contracts: `.bench/thin-blades/depth-physics.log`, `depth-ragdoll.log`, `depth-ragdoll-save.log`, `depth-placed-items.log`.

## Cause and change

In the finished diagnosis, Claude EPA found a deep pair of dots correctly.  Jolt then selected a supportive face of the shell in the direction of normal. In a long thin body, this facet may be at one end, although the deepest point is already at the other. If the trimming of the edge in the triangle gave at least one point, the original pair EPA was lost. The solver held one end and allowed the other to turn through the support; after the COM was completed, it was `recoverTunneledItems`.

When touching two flat faces, EPA can lie in the center at the same depth as the pruning angles. Adding a center with a fifth point causes `PruneContactPoints` to throw out the angle and narrows the fulcrum spot. Therefore, the first patch of the Jolt 5.6.0 vendor compares depths: on the normalized axis, a scalar product of the difference of points of each pair is taken; EPA is added only if it is deeper than the maximum of newly cropped pairs than at 1 mm and both arrays have space. `PhysicsSettings::mDeepestContactLayers` default 0; all three calls, including CCD LinearCast, receive `false` at zero mask. The engine only includes `1u << C_Item`. `[GAME] item_deepest_contact=1` switched on by default, Marvin `toggle item_deepest_contact` changes the mode of the next native step, test benchs accept `ITEM_DEEPEST_CONTACT=0|1`.

Shells, returns, slop, speculative distance, other layers, census rules and reader did not change. From the current `known-exceptions.csv` cleaned OLDWORLD 1644 and ADDONWORLD 6863; left the bottle NEWWORLD 18261. The second census of the four worlds was held: 637/660 (96,515%), except for a maximum of 72,51 cm, 0 returns (section "Census").

## Diagnostics ON/OFF

| Peace / ZEN-ID | Variant | ON: steps/maximum, cm/returns | OFF: steps/maximum, cm/returns |
|---|---|---|---|
| OLDWORLD / 1644 | scene | 300 / 0,660280 / 0 | 300 / 4,011675 / 1 |
| OLDWORLD / 1644 | control | 300 / 0,660280 / 0 | 300 / 4,011675 / 1 |
| ADDONWORLD / 6863 | scene | 300 / 1,267906 / 0 | 300 / 5,868164 / 1 |
| ADDONWORLD / 6863 | control | 300 / 1,267906 / 0 | 300 / 5,868164 / 1 |

Total **2400 native steps and 5000 lines of tracks**: 300 steps and 625 lines to run, maximum gap 1, `trace_complete=true`. In each pair of scene/control, the numbers matched. Data — `.bench/thin-blades/{OLDWORLD-1644,ADDONWORLD-6863}-{scene,control}-{on,off}-depth-valid/`. All eight processes use one cache binary `05080923f854`.

Team of First Diagnostics:

```bash
WORLD=OLDWORLD.ZEN PLACED_ITEMS=1 ITEM_DEEPEST_CONTACT=1 \
  BENCH_HOST=ryzen RYZEN_LOCK_WAIT=3600 RYZEN_MAX=75m \
  RYZEN_CLEAN_IDLE_HOURS=0 scripts/bench.sh placed-items-diagnose-1644 \
  "$PWD/.bench/thin-blades/OLDWORLD-1644-scene-on-depth-valid"
```

Eight consecutive launches through the queue Ryzen:

```bash
set -e
for deepest in 1 0; do
  if [[ "$deepest" == 1 ]]; then mode=on; else mode=off; fi
  for id in 1644 6863; do
    if [[ "$id" == 1644 ]]; then world=OLDWORLD; else world=ADDONWORLD; fi
    for variant in scene control; do
      scenario="placed-items-diagnose-$id"
      if [[ "$variant" == control ]]; then scenario+="-control"; fi
      WORLD="$world.ZEN" PLACED_ITEMS=1 ITEM_DEEPEST_CONTACT="$deepest" \
        BENCH_HOST=ryzen RYZEN_LOCK_WAIT=3600 RYZEN_MAX=75m \
        RYZEN_CLEAN_IDLE_HOURS=0 scripts/bench.sh "$scenario" \
        "$PWD/.bench/thin-blades/$world-$id-$variant-$mode-depth-valid"
    done
  done
done
```

If there is no 60 minute clearance or the test bench has returned 75, allowed `BENCH_HOST=local`. Before each game, check `LC_ALL=C pgrep -fl '[G]othic2Notr' || echo absent`, wait for the completion of someone else's game and run strictly one by one. Matching with assemblage/agent commands to distinguish additional gameplay `LC_ALL=C pgrep -x Gothic2Notr`.

The maximum in the table is counted for all `position_cm` from `placed-items-diagnose.jsonl` relative to `origin_cm` event `placed_items_diagnose` (original position census). It added a distance to each `from` pose in `game.log`, as in the reader report #604. The final event itself can hide the reset inside the step. He demands 300 native steps, maximum <5 sm 0 returns at each launch; OFF – 1 returns on each of the same four launches. ON: minimum COM over the support +1,5547 cm on the cane and +3,2039 cm on the rapier. OFF before discharge: −2,4524/−0,5994 cm. The regular maximum after the discharge would be 0,620786/4,074995 this does not replace the maximum with `from`.

Body posture before reset in OFF (same in the scene/control):

- OLDWORLD 1644: `from=-12603.880859,2951.933350,-33644.546875` cm.
- ADDONWORLD 6863: `from=4271.922852,-3260.166260,25873.888672` cm.

## Native contract and inspections

existing `Jivat/tests/physics_contract.cpp` added `testItemDeepestContact`: both finished shells (75 and 92 vertices in the frame of the body, meters), quaternions, positions and mass `7800 × исходный объём`. All **167/167 top** checked with unloadings unchanged. Volume of cane/rapier — **0,00205267756 / 0,00332153379 m³**. Each support is one initial horizontal triangle: `C_Object` for the cane shelf and `C_Landscape` for the rapier. Uses real `CollisionWorld` with its settings and native step 1/60 s; the form is not built again from game assets.

ON leaves full-time refunds on, counts messages `item recovered`checks 300 steps, maximum <5 sm COM flat-foot. OFF only disables insurance refunds of intersections through existing `setItemWakeEnabled(false)`To see your own dynamics Jolt: for 20 stepping-step COM must pass under the plane. The solver parameters in OFF remain standard.

Results of new case in full contract with depth rule:

| Shell | Mode | Steps | Shift maximum, see | Minimum COM above the support, cm | Step of passage COM | Returns |
|---|---|---:|---:|---:|---:|---:|
| OLDWORLD 1644 | ON | 300 | 0,656105 | +1,554932 | no | 0 |
| OLDWORLD 1644 | OFF | 20 | 35,202251 | −41,043945 | 7 | 0, insurance off |
| ADDONWORLD 6863 | ON | 300 | 1,241524 | +3,203125 | no | 0 |
| ADDONWORLD 6863 | OFF | 20 | 53,966980 | −42,909668 | 7 | 0, insurance off |

| Verification | Result |
|---|---|
| `bash -n scripts/bench.sh scripts/ryzen.sh` | PASS, exit 0 |
| `git diff --check` | PASS, exit 0 |
| Reconciling the tops of the contract with two dump | PASS, 75/75 and 92/92 |
| Assembling `gothic-physics-contract` on Mac, `--parallel 2` | PASS, exit 0 |
| A new case of swords inside `gothic-physics-contract` | PASS: 2 shells × 2 mode; ON 300 steps, OFF pass on step 7 |
| Full `gothic-physics-contract`, including monster push | PASS, exit 0 |
| Gathering a game | PASS, exit 0 |
| 8 diagnostics through gq on Ryzen | PASS, 8/8 exit 0; 4 ON with 0 returns, 4 OFF with 1 returns each |
| `gothic-ragdoll-contract` | PASS, exit 0 |
| `gothic-ragdoll-save-contract` | PASS, exit 0 |
| `gothic-placed-items-contract` | PASS, exit 0 |

Monster push with a `C_Item` box on the box-floor passes: WOLF shifts the body of 1/122 kg to 243,692169/−0,000397 cm; TROLL — at 325,538452/10,259537 cm. All four lines monster pushThe coordinates of the characters are the same as the main 5040e23. The full physics and placed-items contract does not have an external fracture cache; the corresponding section reports `Destruction cache unavailable`, the result of both — exit 0.

Before the run-through, the base after #621 reimported to the task folder and synchronized through `scripts/ryzen.sh setup`:  `7d2c94ec6ffd4acf53f7c78db00f390b92298c0013fc1f90d52155fb7b3ee3e4` print, copy and verify Ryzen — 109 s Old print and compilation error in first source shot were eliminated before valid simulations. It's preparation, not failures of proven mechanics. The maximum window wait among eight launches is 2177 s (36 min 17 s); no need to switch to Mac.

## Offline test bench

[bladerepro/](bladerepro/) copied from the finished diagnosis.  CMake pathways are tied to this repository;  `manifoldMode` 0/1 now specifies the mask of the moving layer through the `mDeepestContactLayers`. Original `experiment-manifold.patch` saved as an experiment history; the working assembly uses a Jolt vendor from this PR.

Build command from the root of the repository (on Ryzen - inside its `gq` application, with an absolute build catalogue):

```bash
cmake -S reports/physics/2026-10-31-thin-blades/bladerepro \
  -B "$PWD/.bench/thin-blades/build-bladerepro" -G Ninja \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build "$PWD/.bench/thin-blades/build-bladerepro" --parallel 4
```

The test bench reads the original `Data/*.VDF` from `GOTHIC_DIR`. Coordinates of arguments - centimeters; after the triangle, there are 0/1 mode, 0 shell variant, number of detailed steps, 300 steps and friction:

```bash
"$PWD/.bench/thin-blades/build-bladerepro/bladerepro" \
  "$GOTHIC_DIR" OLDWORLD.ZEN ITMW_065_1H_SWORDCANE_02.MRM \
  -12604.3779 2955.90576 -33644.2891 \
  -12662.5645 2952.96582 -33685.8516 \
  -12550.6016 2952.96582 -33566.0703 \
  -12533.5527 2952.96582 -33597.7812 1 0 10 300 0.5
"$PWD/.bench/thin-blades/build-bladerepro/bladerepro" \
  "$GOTHIC_DIR" ADDONWORLD.ZEN ITMW_050_1H_SWORD_RAPIER_01.MRM \
  4271.98438 -3254.3125 25873.4824 \
  4245.82031 -3258.76465 25742.9688 \
  4087.59204 -3258.76465 26070.0645 \
  4358.33301 -3258.76465 25964.2266 1 0 10 300 0.5
```

Offline test bench in this task was not started: the diagnosis was accepted ready.

## Inventory

**PASS.** Branch after merger with `origin/main` (`58b78c882`), `ITEM_DEEPEST_CONTACT=1`, four fresh worlds via `scripts/bench.sh placed-items-census` on Ryzen, reader with current `known-exceptions.csv` (vial only NEWWORLD 18261). The rules of admission have not changed: the same is allowed **660**.

| Peace | Allowed | <5 cm | Maximum, cm | Returns |
|---|---:|---:|---:|---:|
| NEWWORLD | 227 | 216 | 123,08754 (bottle 18261; exceptionlessly 38,29) | 0 |
| OLDWORLD | 185 | 179 | 34,92 | 0 |
| ADDONWORLD | 195 | 189 | 72,51 | 0 |
| DRAGONISLAND | 53 | 53 | 3,93 | 0 |
| **Totally** | **660** | **637 (96,515%)** | exceptionlessly **72,51** | **0** |

Prior to the editing was 636/660 (96,364%), except for 74,73 cm and 2 returns.  OLDWORLD 1644 — 0,660 cm  ADDONWORLD 6863 — 1,268 cm, both without return. No new items larger than 1 m. The same four contracts on the merged branch: exit 0.

The runs were off `JIVAT_BASE_FINGERPRINT=7d2c94ec…`: that night common `~/gothic-ai/game-base.json` on Ryzen pointed `3f6b…` other importer format from the branch (outside the branch `main`), and the game refused to start with `base importer format differs`. The base format inputs between `d73a55aa7` and `main` have not changed.
