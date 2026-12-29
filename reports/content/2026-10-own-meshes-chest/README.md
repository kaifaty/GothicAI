#  MOB: GLB chest and original — 2026-10-20

Both run [`own-mesh-chest.bench`](../../../scripts/bench/own-mesh-chest.bench) on Ryzen through `bench.sh` / `gq quick` — **exit 0**. The hero opened the chest and took 32 gold.  GLB lid moves with its node; the world's GLB and original matrices matched exactly. Cross-loading of saves went both ways.

## Player's place and path

`NEWWORLD.ZEN`, `CHESTBIG_NW_NORMAL_OPEN.MDS`, ZEN id **23109** (prop-survey №20369), position `(7654.307129, 126.205124, 1238.297241)` cm, yaw `65.997707°`. In the test bench runtime mob id — 714. The chest is unlocked;  `ItMi_Gold:32` source content, no items added (`seeded_gold=false`).

Hero put on free floor in front of original `ZS_POS0`: `(7785.75049,128.07651,1295.33582)` cm; socket `(7726.12256,223.83511,1269.46094)` cm. The usual focus chose this chest.  `own-mesh-chest open` command calls in `PlayerControl::interact → InventoryMenu::open → Npc::setInteraction`; the MOB staff itself brings the hero to the socket and loses `T_S0_2_S1 → S_S1`. `take` causes the same `Npc::addItem(id,chest,count)` as `InventoryMenu::onTakeStuff`, with actual removal from the container and inventory growth check.

| Verification | GLB | Original |
|---|---:|---:|
| Closed/open | `S_S0` / `S_S1` | `S_S0` / `S_S1` |
|  `T_S0_2_S1` transition observed | yes | yes |
| Turning the lid | 35.207400° | 35.207400° |
| Lifting the control edge | 28.674637 cm | 28.674637 cm |
| Hero's gold | 0 → 32 | 0 → 32 |
| Gold in the chest | 32 → 0 | 32 → 0 |
| The string of substitution of the chest mix/errors | 1 / 0 | 0 / 0 |

In the original closed MOB, the internal `state=-1`, when used - `0`, after opening — `1`. The frame is opened via 6000 ms after interaction. Camera in both runs `(7752.10254,291.20514,1389.74402)` cm, target `(7654.30713,191.20512,1238.29724)` cm; seed 73013, noon, 800×600, no UI. JPG  640×480, downsizing only and JPEG conversion.

## Matrix and edge

The world matrix of the `BIP01 CHEST_BIG_1` node is the same for GLB and the original in both states maximum difference of all 16 numbers **0**, transfer of **0 cm**, rotation of **0°** (tolerance of 0,1 cm / 0,1°). Below the matrix in rows, coordinates in centimeters.

Closed `S_S0`:

```text
  -0.401194185    0.000000000   -0.915992498 7627.214360000
   0.000000000    1.000000000    0.000000000  176.306992000
   0.915992498    0.000000000   -0.401194185 1226.430300000
   0.000000000    0.000000000    0.000000000    1.000000000
```

Open-ended `S_S1`:

```text
  -0.401194185   -0.528103232   -0.748431206 7627.214360000
   0.000000000    0.817071319   -0.576536655  176.306992000
   0.915992498   -0.231303155   -0.327804267 1226.430300000
   0.000000000    0.000000000    0.000000000    1.000000000
```

 `(0,27.36672,−58.41916)` checkpoint cm - the middle of the upper front edge of the bbox original cover in the local space of its node, not a statement about the top GLB. Its world coordinates: `(7680.72607,203.673706,1249.86768)` → `(7656.48486,232.348343,1239.25037)` cm. Expected ≈30 cm / ≈35°.

## Census and save

GLB: line `mesh`, `CHESTBIG_NW_NORMAL_OPEN.MDM → meshes/mesh3d-chest-atlas/model.glb`, `opens=1`; two more lines of `OWN_CHEST_NORMAL_WOOD.TGA` textures and `OWN_CHEST_NORMAL_IRON.TGA`. No index `replacements=[]`. There is no `meshes: unable to replace` in both logs for this chest. The content hasn't changed; GLB contains a 442 body and a 767 triangle cover.

| Save → download | Exit | Status/animation | Hero's gold | Chest |
|---|---:|---|---:|---|
| GLB → indexless | 0 | 1 / `S_S1` | 32 | flat |
| Original → GLB | 0 | 1 / `S_S1` | 32 | flat |

Complete `GameSession::save` — 9835218 / 9835218 bytes. Before and after the download matched the entire inventory of the hero and all 16 numbers matrix cover. `reload` only finds the original ZEN id and reads the state, without preparing, moving or adding items. The code and format of the saves have not changed.

## Pictures

| State | GLB | Original |
|---|---|---|
| Closed | ![GLB: closed](glb-closed.jpg) | ![Original: Closed](original-closed.jpg) |
| Open | ![GLB: open-minded](glb-opened.jpg) | ![Original: open](original-opened.jpg) |

## Repeat and check

Main run (repeat with `JIVAT_CONTENT=` and other `out` for original):

```bash
out="$PWD/.bench/own-mesh-chest-glb"
BENCH_HOST=ryzen RYZEN_WORKTREE=mob-chest RYZEN_CLEAN_IDLE_HOURS=0 \
WORLD=NEWWORLD.ZEN GOTHIC_AI=0 JIVAT_TEXTURES= JIVAT_FRACTURE= \
JIVAT_CONTENT="$HOME/.local/share/gothic-ai/content-staging/mesh3d-chest-atlas" \
JIVAT_CENSUS="$out/census.json" MOVABLE_VOBS=0 \
TEMPEST_WINDOW_SIZE=800x600 TIMEOUT=180 scripts/bench.sh own-mesh-chest "$out"
```

For cross-load - A new process `bench.sh`, `SAVE=<другой прогон>/session-opened.sav` instead `WORLD`opposite `JIVAT_CONTENT`. Time scenario: `own-mesh-chest reload 7654 126 1238 23109`, then `rec own-mesh-chest-loaded novideo`, `wait 100`, `own-mesh-chest snapshot reloaded`, `stop`, `census`.

 `mob-chest/check.sh` — exit 0: **7990** checks for mesh **133** Materials Testing and **14** Python Tests. Both main and both cross-load runs — exit 0. Another successful GLB run was required before the camera approached; mechanical failures of opening/cover — **0**. Builds and games went through `gq`, build files — in `~/gothic-ai/mob-chest/`. The game was not launched on Mac. Nothing is on by default.
