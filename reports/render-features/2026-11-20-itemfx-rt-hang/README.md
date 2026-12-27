# Hanging video card with rays after the third fire arrow

Discussion and editing, 2026-11-20. On RTX 3080 (Vulkan, rays and GI samples by default), the game lost its device
(`DeviceLostException`) after the third fire arrow hit the ground. In the journal kernels in the same
 `NVRM: Xid 109 … CTX SWITCH TIMEOUT` was created from the game.

## Outcome

**The reason is the wrong lamp tree in GI samples.** Samples look for lamps at the point of hitting the tree frame lamps. This tree
each frame is built on the graphics card three shaders: `lights_morton.comp`, `lights_topology.comp` and `lights_bvh.comp`
(`Renderer::prepareLightsBvh`, `common/graphics/renderer_gi.cpp`). The topology is based on the Carras algorithm (2012)
morton code: 1024 cells on the axis of all lamps in the world. The lamps of the world are scattered for hundreds of meters, so that the cage —
centimeters or more. Three arrows stuck within 15 cm of each other, and their lamps were the same code.

Equal codes of `delta` function in
[`lights_topology.comp`](../../../Jivat/shader/lighting/lightstree/lights_topology.comp) numbered
lamp (`morton[i].id`). But biton sorting in `lights_morton.comp` only organizes codes, and lamps with one code
leaves numbers in any order. Carras' algorithm requires the key to grow along with the order of sorting. Two
equal codes order is irrelevant. With three or more, if the numbers are not in order, the node has two parents, a lamp
falls out of the tree and the tree can be closed in a cycle. Tree bypass in `localLight` from
[`probe_lighting.comp`](../../../Jivat/shader/lighting/rt/probe_lighting.comp) (`while(true)` counterless)
the test beside the arrows goes through this cycle without end. Video card stops responding, driver takes context
timeout (Xid 109) and the game gets `DeviceLostException`.

**Why we need angles 1–3.** Whether the tree will deteriorate, decide the numbers of arrow lamps and neighboring lamps in sorting, not the place
strap.  `LightGroup::alloc` takes the free lamp number from `freeList`: the last number released is issued first
([`lightgroup.cpp`](../../../Jivat/common/graphics/lightgroup.cpp)).  1–3 perspectives effects of objects
start and give the lamps, so to the angle of 4 arrow lamps receive numbers not in order. A short script from one
 4 stuck arrows at the same points, but with a different history of numbers, and passed through the.

**The second defect is the excess flows of topology.** The streams on the nodes-frames should be n−1where n number of lamps with
range.  `i > numActiveLights` testing allowed two more.  `i = n−1` stream took the entire range as the root, and
he wrote himself as the parent of the children of the root over the root. Then the assembly of the frames from the bottom up (`lights_bvh.comp`) went through
node-lamp, the root frames remained from past frames, and the `parentbits` bits that do not zero out between frames,
they also went down to the next staff. This defect does not give hanging, but it spoils the same tree, so it is corrected along with the
first.

## Evidence

 Ryzen: RTX 3080, 1728 × 1117, `RYZEN_DISPLAY_EXCLUSIVE=1`, `fb-view-45` content set, script
`itemfx-rt-hang.bench`. Five game launches from budget 12.

| Run | Scheider topology | Mode | Outcome |
|---|---|---|---|
| 1 | `main` | default: `ray query = 1`, `gi = 1` | `DeviceLostException`  47 second, immediately after `arrow stuck world` third arrow; Xid 109 `CTX SWITCH TIMEOUT` kernel-journal |
| 2 | `main` | `JIVAT_GI=0`: `ray query = 1`, `gi = 0` | the script reached `done`, 4 arrows |
| 3–5 | edited | default: `ray query = 1`, `gi = 1` | 3  3 reached `done`, 4 arrow, no new Xid  |

The arrows in all five runs were all in the same spot: x = 43498,93 / 43493,53 / 43486,43 (fourth — 43493,99). Run 2
turns off the entire GI, not just one tree of lamps. What is the fault of the tree, shows the test below.

**Test on the shaders of the engine.** `lightsBvhRecords` in `gothic-material-texture-test`
([`tests/lights_bvh_test.h`](../../../Jivat/tests/lights_bvh_test.h)) it runs three shaders of the tree in that order and
with those attachments that `Renderer::prepareLightsBvh`. lamp 12:
- five lamps;
- bow-fire;
- three arrow lamps in one cage, in 0, 1 and 4 slots - sorting leaves them in order 0, 4, 1;
- a small lamp in a neighboring cell, the code for 1 is larger than that of arrows: the shattering next to it is decided by the places of arrows in the sorting;
- two freed slots with range 0.

The tree and parents of the nodes read back, and the bypass on CPU checks:
- each frame is reached from the root once, each lamp once;
- the frame of the node is equal to the ranges of the lamps of her children;
- both of the children of the node frame call him their parent;
- the assembly does not write parents behind the nodes of lamps: so writes the extra stream of the old check, and the correct flows there are not written
  never. The parental reconciliation itself catches an extra flow not always: it chases with the right one for one record, and
  the winner depends on the video card;
- after assembly, all bits of nodes are again 0, two frames in a row on the same bits.

Build targets on Ryzen with different shaders of topology:

| Shayder | Test result |
|---|---|
| `main` | " box node is reached twice - a cycle or two parents" |
| editing | passes exit 0, 2 546 749 target checks |
| editing without 32 at equal codes (`31 − findMSB(i ^ j)`) | falls: "a box node is reached twice" |
| editing arch-test `i > numActiveLights` | falls "none past them writes a parent past the lamps' nodes"; parental reconciliation on RTX 3080 passed |

**Model for CPU** — same sorting and topology on Python, during parsing; it's not in the repository.
- 3000 random sets of lamps with repeat codes: with a number breakdown - 326 cycles; spot-by-place
   0 of the Infidel Trees.
- 2346 random sets, where equal codes are not more than two: 0 incorrect trees and when divided by numbers. Therefore
  the third lamp in the cage is the third arrow that spoils the tree.
- A test set without a lamp of the neighboring cell (it was added after the review), all 1320 layouts of three arrow lamps on 12 slots: 168 layouts give the wrong tree, with editing - neither
  single-handed.
- In the layout of the dough without a lamp of the neighboring cell in the tree `main` cycle 5 → 1 → 2 → 3 → 4 → 5 through arrow knots and bow lamps, and one arrow lamp in the
  tree doesn't get.

**Verification layer Vulkan** never-start. The infinite cycle in the API shader correct layer does not catch, GPU-AV - also.
So the proof is a run with the part off and a test.

## Change

[`lights_topology.comp`](../../../Jivat/shader/lighting/lightstree/lights_topology.comp):
- `delta` distinguishes equal codes by lamp locations in sorting: `32 + 31 − findMSB(i ^ j)`, as in Carras' article. Places
  they are unique and grow with order, so the key "code, place" strictly increases in any order of numbers;
- flow only works n−1 frame-piece: `if(i + 1 >= numActiveLights) return`.

The effects of objects, their light and rays remain on by default. Particle view, content sets, and the rule of rays
touched. Bypass `localLight` counter did not receive: on the right tree he visits each node once and is finite. Same one
topology builds a stochastic track tracer tree (`lights_tree.comp`, `toggle pathtrace`) and a surf tree
`-gi 2`, so the editing cures them, too. Separately, they did not run in the game.

## How to reproduce

- Test: `MAC_BUILD=0 ~/.codex/checks/gothic/engine-targets.sh . gothic-material-texture-test` (Assembly and Launch on the Ryzen).
- Scenario: `BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN RYZEN_BENCH_WINDOW=1 RYZEN_DISPLAY_EXCLUSIVE=1 TEMPEST_WINDOW_SIZE=1728x1117 TIMEOUT=300 JIVAT_CONTENT=$HOME/.local/share/gothic-ai/content-staging/fb-view-45 scripts/bench.sh <сценарий> <пустая папка>`.
  Script: A copy of `scripts/bench/perf-itemfx.bench` without measurement; it is outside the repository, the host.
  `RYZEN_DISPLAY_EXCLUSIVE=1` it is necessary that the hanging does not affect other people's games.

## What didn't fit

-  17.11 hovering on the same machine in someone else's launch is probably of the same kind, but his log was not taken apart.
- Price did not measure: editing does not change the number of passes and construction operations.
