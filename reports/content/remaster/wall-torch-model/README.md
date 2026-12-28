# Wall Torch: its own model with winding and heat

Asset `wall-torch-model`.  13.11.2026 user: "The fire looks cool, but the torch itself looks bad because it’s still the 2002 torch of the year.". [Study](research.md), [originalism](intent.md), [concept](concept.md), [decision](decisions.md). Fire, light and soot — [note-up](../wall-torch/README.md).

**Status on 16.11.2026.** The model stands on 143 of 145 main world wall torches - at the Red "Lantern, at the"Xardas Tower and on the 119 torches of the rest of the island - and included in the game's work content with the `working-24` (`working-20`, where `torch-model-8` took the place of `torch-model-12`: island, light with soft swaying and soot from simulation frames). Inclusions - by the user: "Yes, turn it on" about the sample, "Let's turn on the Sardas tower and measure the performance" about the tower, "Yes turn on" the island of "Yes, turn" on the stationary lamp again "Yes, turn on" about soft swaying and Yes, "turn on" about fires and new smoke (16.11.2026). Separate verdict in appearance (gate B3) the user did not. The layer of the island is included without shooting and measuring: in the game no one saw it. [Cost](#cost) measured in the tower: on Mac the difference is not within the range, on RTX 3080 - about +0,14 ms per frame in 8,2 ms.

![Day: Original, now in play, new model](pairs-day.jpg)

![Night: Original, now in play, new model](pairs-night.jpg)

## Work completed

- **User choice** — option B of three concepts: "B. Winding". This departure from the original on the 5a save list, recorded in [plan-sheet](intent.md#deviations).
- **Model** — `scripts/content/mesh3d/blender/wall_torch.py`, 2676 triangles of 3000 (original 134), 40 closed parts:
  - hewn pine baton 80 cm, 7 cm at the koml and 12 cm at the top, with axe edges and light curvature;
  - two forged rings with teeth on the lower edge, each with its own pin; a crutch and a crutch that goes into the wall;
  - winding: clumpy coma 14 cm across on top 28 cm, torn lower edge, dome on top;
  - three uneven twists of wire with twists, seven frozen resin sludges.

  Length, thickness, tilt of 24,4°, belts and pins - from the measurement of the original, not from the concept.
- **Materials** — satin 1024² on three-piece (`OWN_WALL_TORCH_WOOD`, `_IRON`, `_FIRE`):
  - surfaces of wood and windings - two `image_gen` tiles, iron and resin - procedural;
  - middle colors of wood and iron - from the measurement of the textures of the original through its scan;
  - heat - mask in alpha ORM: folds of the upper part of the winding (`torch_tiles.py`, zone `OWN_TORCH_TOW_HOT`), `"emissive": 0.5`.
- **Flame on the head** — effluents [content/](content/):
  - the main flame card is wider (34 × 44 cm) and starts at 8 cm below the top of the winding;
  - two side flames on the edge of the top and small tongues born in a ring around the winding (`OWN_TORCH_FLAME_SIDE`, `OWN_TORCH_LICKS`);
  -  4,5 Hz pulse instead of 6: head thicker;
  - sparks, drops and soot are rearranged under the winding.
- **Engine** — two-layer ([format](../../../../docs/asset-migration.md#world-data)):
  -  `visual` editing: Base item shows a model of content in its place. The torch lamp is the daughter object of its mesh, so the layer does not allow to remove the mesh;
  -  `offset_cm` editing field `light`: the light of the base lamp is away from it. The base lamp was inside the new winding, and the layer cannot move the lamps.

  Both edits do not change ID, the location and tree of the subject, saves are suitable.
- **Places** — `wall_torch_set.py places --base <база>` writes a place layer on a `vobs.json` base, one file per place. First place - Xardas Tower, 23 torch, `wall-torch-xardas.json`. Every torch has:
  - the model changes in place, the flames, sparks and halo of the original go away (`FIRE_MEDIUM`, `FIRE_SPARKS`, `ZFLARE6`);
  - seven emitters of their fire stand in the torch position; each flame has its own seat, the torches do not blink in time;
  - the torch lamp (not static) moves into the flame and follows its signal: color (230, 84, 15), limit near 8, range remains from the base; lamp flickers brightly and sways slowly. In the tower of such 20: 16 lamp stood in 79 cm in front of the wall, 4 - at the flames;
  - the torch without its lamp is added to the flame by light of 200 range, the total range of the tower lamps. In the tower of such 3: two have only static illumination base, one lamp does not have. Static lamps-lighting base not touched;
  - second place - the rest of the island, `wall-torch-khorinis.json` (15.11.2026): all `NEWWORLD` torches not occupied by break and tower, 119 pieces.  51 has its own `FIRESMALL` (lamp range 250–500).  48 temple torches in the lands of the trolls only light – static lamp `FIRE_STAT` range 700–900: it is considered to be a lamp of the torch and also moves into the flame with its color and signal, the range remains. 20 lamps without lamps receive light at range 250.
- **Set** — `scripts/content/mesh3d/wall_torch_set.py`: tiles, model, baking, layers, packaging part `torch-model-N`. Part replaces `torch-fire-1`: the workset is assembled from the set before it (`working-15`) and the new part.

## What the game showed

Mac, window 1728 × 1117, render 75 %,  `torch-model-view-7` (`working-15` + `torch-model-7`) set, branch binary.

- **The layer applied:** `added=7 removed=2 lit=1 visual=1`, no missing files. Offline `check-particles` (8 effects) and `check-vob-layer` tests of three layers.
- **The light on the wall is the same:** average brightness of 158,5 plaster spot against 158,7 in `working-16`, range ±3,4 % vs ±3,2 %.
- **The flames are wider:** brightness in the flame frame from the front 87 vs 73.
- **Heat** visible at night by threads in the folds of the upper third; day - separate dark orange strokes.

**In working content (14.11.2026).** `building_set.py compose working-17 working-15 torch-model-7`, later `enable working-17`; the set coincides with the removed `torch-model-view-7` bytes in byte, except for the name in `composition.json`. Game on Mac with default content and binary `main` (`9717d2c3b`):
- new game: layer of torch `added=7 removed=2 lit=1 visual=1`; the brightness range in the flame frame in front of 86,7, with 3 m 80,3 - as in the sample;
- the old preservation was loaded, the layer was applied as well;  84,7 range and 82,4.

Files - `wall-torch/model/working-17/` on storage: clips and frames of two runs, sheet `check.png`.

**Xardas Tower (14.11.2026).** Part `torch-model-8` - same `torch-model-7` and tower layer; `working-18` differs from `working-17` by a single layer file.
- Offline: `check-vob-layer` tower layer – 164 added (161 emitter and 3 light), 69 removed.
- Game on Mac with default content and binary `main`: layer of tower `added=164 removed=69 lit=20 visual=23`, missing files; and with the old storage, it's loaded.
- Footage and clips of "Was | Became" four places - `wall-torch/model/working-18/pairs/` on the vault: the launch room, the entrance passage, the lower hall, the top of the tower.

![Tower of Xardas at night: torches of the original on the left, to the right](pairs-tower.jpg)

What you can see in the footage: the halo of the original has gone, the flame is smaller than its spot. The light comes from the flame, not from a point in 79 cm in front of the wall, and carries the color of the sample lamp (230, 84, 15) instead of the original yellow-orange (211, 127, 60). By measuring the frames, the wall area around the torch became redder and darker: at 6–12 % in the starting room and lower hall, at 33 % at the near torch of the passage (in the frame of the original, this area includes a bright halo disk). Gender unchanged (within 1 %).

**Color of light decided by the user (14.11.2026).** When asked "Leave the red light of the sample in the tower or return the yellow-orange color of the original? on the sheet" and clips of the tower, he replied: Leave the red "light of the original.". The color (230, 84, 15) remains at the tower lamps. The script sets the same color in the following places; there is no separate decision on them. It's a decision about the color of light, not a decision about the torch.

Circles of its settings by game (frames none was shown to the user as ready-made):

| Circle | What was wrong | Changed |
|---|---|---|
| 1 | heat occupied a third of the coil and was read with a spotted skin; flame-thin | heat mask: 16 % tile instead of 30 %, only upper zone, `emissive` 0,5; winding; flames wider, side flames and tongues; thickness |
| 2 | head-line flat-top | top dome, bigger coma |
| 3 | the belt is dark and lost, the original light | iron is lighter, more erased edges |
| 4 | blind reviewers R3 (set `torch-model-5`): iron in a spotted crust with red specks is readable with a head and four times darker than the original;  15,5 cm head with 14 on concept; during the day, no fire can be seen on the sides of the winding | iron tile is larger and smoother, weaker relief, the proportion of metal 0,3, the purpose of the color is lighter; winding 14 cm; the languages are larger and larger |
| 5 | second-run R3 (set `torch-model-6`): the probe breaks in front of the wall; squirt iron | crutches 20 cm; iron is its own flat wrought-iron tile; tree-toned |

## Cost

Xardas Tower at midnight, `xardas` [test bench](../../../../docs/performance.md): four views of 8 s A - `working-17`, in the tower of the original torch; B — same-layer. Order A B B A on one binary, animated models hidden on both sides.

| Type | What's in the shot |
|---|---|
| 1 | starting room, two torches in 5 m |
| 2 | entrance, three torches |
| 3 | lower room, one torch |
| 4 | staircase torch in 1,3 m, flame large |

**Mac M1 Pro, Metal,  1728 × 1117 window, render 75 % (like a player's):**

| Type | Screenshot p50, ms: A | B | Δ | Screenshot p95, ms: A | B | GPU, MS: A | B | Δ |
|---|---|---|---|---|---|---|---|---|
| 1 | 11,78 | 11,72 | −0,06 | 14,29 | 14,07 | 16,11 | 15,88 | −0,23 |
| 2 | 10,18 | 10,20 | +0,02 | 13,52 | 13,43 | 13,34 | 13,04 | −0,30 |
| 3 | 10,53 | 10,61 | +0,08 | 13,91 | 13,71 | 14,31 | 14,12 | −0,19 |
| 4 | 10,74 | 10,95 | +0,22 | 14,21 | 14,21 | 14,36 | 14,61 | +0,25 |

GPU — average command buffer frame time; it is larger than the frame interval because the frames on GPU overlap. Medians of two runs on one side diverge on 0,05 ms in the types 1–3 and 0,22 ms in the form of 4: the difference of the sides from this scatter does not come out. Calls to the picture frame - 62 instead 58.  [note-mark](../wall-torch/README.md#acceptance) enclosure "tower - no more than ≈1,5 ms GPU beyond the original" completed.

**Ryzen, RTX 3080, Vulkan, 1728 × 1117, rendering 100 %** (`scripts/perf-content.sh working-17 torch-model-view-8 xardas`):

| | A | B | Δ |
|---|---|---|---|
| Frame p50, ms | 8,20 | 8,34 | +0,14 (+1,7 %) |
| Frame p95, ms | 9,35 | 9,47 | +0,12 (+1,3 %) |
| Triangles on frame, all passages | 535 thousand. | 619 thousand. | +84 thousand. |
| Calls to the frame | 65 | 69 | +4 |

 p95 test bench "verdict –" in (noise noise threshold 2 %). The sign is the same in all forms and in both pairs of runs: the median of the B frame is higher at 0,22 ms in the form of 1, on 0,19 as 2,  0,12 as 3 and 0,04 as 4, when running one side of the 0,09–0,14 ms. That is, the price of 3080 is, about 0,1–0,2 ms per frame in 8 ms (122 → 120 frames per second). Waiting for a fire note for 3080 — 0,3–0,6 ms.

Not measured: temple in troll lands (near 50 torches), breakdown of GPU by aisles, render 100 % by Mac. Data - `wall-torch/model/working-18/{perf-mac,perf-ryzen}/` on storage, CSV attempts Ryzen — `perf-content-worktrees/runs/perf-content-20261114T105753Z-21500/`.

**Temple in the Troll Lands (15.11.2026).** Place `temple` test bench: hall through 13 m, torch in 3 m, torch at the wall with two behind the opening, torch on carved frieze. A — `working-20`, B — `working-21`, order A B B A, Ryzen with RTX 3080: median of the frame 7,87 → 7,94 ms (+0,8 %), p95 9,27 → 9,24 ms, the verdict of the test bench in "the noise"; +78 thousand triangles and +6 draw calls per frame.

## What's not done and not verified

- **Acceptances of (view gate B3) no.** The color of the light is chosen: "Leave the red one.". The sample is included in the game with "his words yes, turn it" into a game after the final sheets and clips, the tower "with the words Let's turn on the Sardas tower and measure performance."; gateway3 not recorded, rolling to other places waiting for acceptance.
- **The tower didn't pass the reviewer:** footage "was | I was" just watching.
- **Reviewer R3first run** (`reviews/r3-side`, `r3-far`,  `torch-model-5` set, two orders of)magnitude: two passes and two failures. Failures – the thickness of the head (1a) and the 5a question, which in a blind pair pointed to the original. Notes on iron, head thickness and fire on the sides are corrected in `torch-model-6`;  1a and 5a in the save list are rewritten so that they can be measured in a blind pair.
- **Reviewer R3second run** (`reviews/r3b-side`, `r3b-far`,  `torch-model-6`)set: on the save list, all four reviewers put a "yes" on each item they saw; silhouette, main detail, wear, tone, material and integrity - better than the original. The result according to the pipeline rule is still "rejected": our frame has not fulfilled the properties:
  - P5 — day with 3 m fire on the sides of the winding is not visible, the flame is read by a pole above the end at (night the tongues on the sides are visible). Marked in both runs; after the second selection is terminated;
  - P1 — with 3 m the baton is read with a flat spotty tube: the tiles fiber is too small for this distance. Notes in both runs, selection terminated;
  - P3 — the end of the pin broke in front of the wall: the "Red Lantern" wall is further than the end of the pin of the original. In `torch-model-7`, the crutch is elongated from 9 to 20 cm;
  - red crotches on iron and wood were read by coals on cold parts. In `torch-model-7`, iron is a flat wrought-iron tiles without rust, the tone of the tree is colder.

  After `torch-model-7` edits, the reviewer did not restart.
- **Items 1a, 3b, 4 and 7** on the frame side not checked: the comet behind the edge of the frame. The bottom pin is closed with a baton on all frames.
- **The winding is more like bark**, than fudges and rags: the fibers sticking out of it, the model does not have.
- **Reviewer R1 rejected leaflet**  17° tilt instead of 24°, light tone and takeaway; in the model, these values are taken from measurement ([concept](concept.md#types-of-winding-sheet-and-reviewer)).
- **Shadow under the torch – 15.11.2026 user’s comment, not closed:** "the shadow under the torch twitches and twitches very unnaturally"; "in reality, the shadow should be shaking, but not so... too sharply shakes. And it's kind of dark under the torch". The reason for the shaking: the lamp stood in 10 cm above the winding and shook at ±1,5 cm 12 once per second, the baton obscures it almost closely, and the edge of the shadow a meter below went to 10–15 cm. In layers with 15.11.2026 (`torch-model-10`), the lamp stands still and only flickers brightness: the pitch of the center of the shadow between the frames of the clip fell from 0,53 to 0,07 pixel (frame 400 pixels). It's an intermediate measure; in the working content, it stood 16.11.2026 (`working-22`) until it was replaced by a soft swaying.
  - **Mild shake (16.11.2026, `torch-model-11`, in working content as `working-23`).** Layer lamp added `sway_hz` field - its own frequency of trembling position ([formats](../../../../docs/asset-migration.md)). The torch lamp swings at 0,6 cm at 1,5 Hz and stands in 22 cm above the head. On the temple clip, the center of the shadow walks smoothly: scatter 0,39 pixel-step 0,07Like a fixed lamp a (shaking lamp 12 Hz 0,67 and 0,53). The set needs a binary with this field: the old layer will not read.
  - **Darkness under the torch – not solved, no need to remove the shadow.**  16.11.2026"user: I don't have a goal in itself to make no shadows. The shadow looks, in principle, like a good thing". The Ryzen frames are traced and GI, and the shadow under the torch is still darker than the wall next to it by about a 5–20 time (rough measurement);  Mac tracing and GI no reflected light from the wall. The question of shadow strength on Mac is open - the task of the light engine, not the torch. Light lifting from 10 to 22 cm did not remove it: the proportion of dark pixels in the lower half of frames is the same (5,4 → 6,1 %, 28,2 → 31,0 %, 40,3 → 40,1 %). Reason: The head stands between the light and the wall under the torch at any height of the point. In a real torch, a flame about 30 cm high covers the head and shines on the wall and floor from the sides; the shadow beneath it is only the soft shadow of the shaft. A single point light above the head cannot do this. Selection of position stopped; method - the head and baton do not obscure their lamp (correction of the passage of the lamp shadows in the engine) or a fraction of light in the shadow of this lamp. On Metal, the lamp shadow is hard by default, so a soft edge of shadow (`source_cm`) won't help there.
- **Island in play (Ryzen, 15.11.2026).** Nine species old and new set, frame and clip: three in the temple, the temple hall, two dungeons, cave, tavern, cave with a lamp 500 (storage `wall-torch/model/working-21`). Layer applied: 119 models, 99 lamps. The temple’s frames became darker at 18–57 % and red (R/G 2,1–2,4 → 2,6–3,8): the halo has gone, and the limit of light near extinguishes the wall near the torch. In bright places (tavern) flames are poorly read - the same remark of the reviewer P5. The reviewer didn't look at the island.
- **Two torches of the island remain original:** 3047 (36663, 5346, 29601) and 7860 (49034, 5148, 17802). Under their fire, there are other objects in the database — two barrels under sparks and a lamp under a flame — and the layer cannot remove such a fire. You need a layer operation "to hide the visual in place".
- **Copy – from simulation frames (16.11.2026, `torch-model-12`, not included).**  `OWN_TORCH_SOOT` effect plays `OWN_SMOKE_WISPY.TGA` thin club of `smoke-*` part instead of port smoke sprit; color and density recalculated under gray atlas ([smoke-note](../smoke/README.md)). The set needs a piece `smoke-*`.
- **The heat breathes slowly** (`emberBreath`), flashing. If it is not read live - the engine is modified.
- **No ragged fibers:** on the concept from the winding sticks out the pile, the model edge is torn only by geometry.
- **Other worlds** —  `ADDONWORLD` 170 wall torches, `DRAGONISLAND` 88,  `OLDWORLD` 21: The layers are written only for the `NEWWORLD`.

## How to reassemble

```sh
W="uv run --no-project --with numpy --with pillow --with scipy python scripts/content/mesh3d/wall_torch_set.py"
$W tiles && $W model && $W bake && $W layer
$W places --base ~/.cache/gothic-ai/base/<отпечаток>
$W pack --set torch-model-13
uv run --no-project --with numpy --with pillow --with scipy python scripts/content/building_set.py \
  compose torch-model-view-13 working-15 torch-model-13
```

The game reads the set `JIVAT_CONTENT=~/.local/share/gothic-ai/content-staging/torch-model-view-13`; you need a binary with edits of the `visual` and `offset_cm` (`main` from the 14.11.2026). Including in the working content – the user’s decision: `compose working-<n> working-15 torch-model-13`, then `enable working-<n>`. Cost — `scripts/perf-content.sh <набор без места> <набор с ним> xardas`.

## Wherever there is

-  `image_gen` — `~/.local/share/gothic-ai/content-sources/wall-torch-model/`: 1–8 concepts, tiles `OWN_TORCH_WOOD`, `OWN_TORCH_TOW`.
- Assembly - `~/.local/share/gothic-ai/content-staging/wall-torch-model/{tiles,build/torch}`, parts `torch-model-1…11`.
- Footage and clips - storage, `wall-torch/model/`.
- Recording of the model — `data/content/prop-models.jsonl`, `wall-torch-model`.
