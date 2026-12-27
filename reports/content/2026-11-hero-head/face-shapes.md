# Forms of facial expressions: from what to take them

2026-11-09. User question: can you improve the quality of facial expressions, leaving MPFB. The net, the shape of the Nameless and the head sweep remain from MPFB. The forms of facial expressions are shifts of peaks. They can be taken from another person and transferred to our grid, and `FaceRig` reads the forms by the names ARKit and the replacement will not notice.

## Goal

The face (Audio2Face v3.0, [step 10 plan](engine-plan.md#10-face-in-full-sound-after-step-7)) on the hero’s head without lip failure, and the mouth, cheeks and eyebrows are aliveer than they are now. Three sets of forms are compared on one grid and one scale:
- **MPFB `faceunits01`** — play-in;
- **ICT-FaceKit** (USC ICT, MIT) — 53 shapes with the names ARKit on the face from scans, 26 719 vertices ([repository](https://github.com/ICT-VGL/ICT-FaceKit));
- **Mark** from Audio2Face v3.0 (NVIDIA Open Model License) — 52 shape ARKit on 24 002 vertices. According to them, the Audio2Face solver translates the movement of the face into weight.

## Like it is

- On "m", "p", "b" the lips close completely, without a slit and without a turn inwards. The lower lip is turned only on the "f" and "b".
- On the "y" and "o" lips stretch forward, the corners converge.
- When smiling, cheeks rise, nasolabial folds deepen, lower eyelids slightly rise.
- The jaw opens with a turn: the chin goes down and back, not straight down.

## How other projects handle this

- **Deformation transfer** (Sumner, Popović 2004): The matching of two grids, then each shape is transferred to the target grid. That's what studio instruments do: R3DS Wrap, Faceit, Polywink. They generate 52 shape ARKit for any head.
- **Pitfalls**:
  - lips and eyelids: the top of the upper lip can find a match on the lower, and then the mouth tears;
  - eye: The transferred eyelid goes through the apple;
  - scale: shifts of another person's head of another size.

  Therefore, the correspondence in the mouth and eyelids are searched separately for the top and bottom, and the eyelids after transfer are checked by apple.

## Current implementation

- **Hero's head** — `characters/hero/head.glb`  `hero-head-1` content: 4 151 top and 67 shapes, individual eyebrows, eyelashes, teeth and tongue with their own shapes.
- **The Amberg stretch** already written ([`fit/reg/reg_solve.py`](fit/reg/reg_solve.py)). In the `~/.local/share/gothic-ai/mpfb/venv` environment, there are numpy, scipy and trimesh 5.2 s `registration.nricp_amberg`.
- **Mark**: in the supply of the model only the vertices (neutral and 52 shape), no triangles. Match is searched for the nearest points, 24 002 points on the face are quite dense.
- **ICT**: OBJ faceted, shaped, separate OBJ.
- **Libra**:  Audio2Face v3.0 runs on six Russian lines ([check-up](audio2face.md#testing-on-russian-speech-2026-11-05)) outside git in `~/.local/share/gothic-ai/remaster/hero-head/a2f-check-1/weights/` - without amendment (art`*.v3.csv`) and with lip correction (`*.v3fix.csv`). Rendering — [`a2f/render_a2f.py`](a2f/render_a2f.py).

## Approach

1. **Likeness.** Support points on both faces: corners of the eyes and mouth, tip of the nose, chin. The source is being fitted to our head by twist, shift and scale.
2. **Stretching.** The skin of our face is stretched on the skin of the source along the Amberg, with reference points. So at each of our tops there is a place on the face of the source.
3. **Conformity.** For each peak, the nearest source points are taken. In the mouth and eyelids, the search is only in its half, upper or lower. The shape itself sets the half: what goes down to `jawOpen` is down.
4. **Transfer.** The shift of each source shape is multiplied by the scale of similarity and falls on our top.
   - The molding and the gaze (`eyeBlink*`, `eyeLook*`) remain ours: the Audio2Face weights are already discarded. The squint and wide-open eyes (`eyeSquint*`, `eyeWide*`) are also ours, and the apple’s shift is smoothly transferred to ours: eyelids were built around our apple.
   - Eyebrows and eyelashes are built on their binding to the triangle of the skin, as when unloading.
   - Lower teeth and tongue go behind the chin in jaw shapes.
5. **Roller.** Six lines, four columns:
   1. MPFB lip correction, as it is now in the plan;
   2. MPFB amendable;
   3. ICT amendable;
   4. Mark amendable.

## Acceptance

The user receives - by eye, by roller with sound. Restrictions:
- lip failure: the proportion of frames where the lower lip goes beyond the upper lip with almost closed jaw;
- the skin of the eyelid outside the apple in all frames;
- there are no breaks and twisted triangles that are not at rest.

If Mark wins, the license issue remains: the forms transferred from the NVIDIA,  NVIDIA Open Model License requires notification when distributed. This is decided by the user before unloading into the game. We do not put ICT and Mark data in git, they are in the `~/.local/share/gothic-ai/face-sources/`.

## Outcome (2026-11-09)

Scripts — [`shapes/`](shapes/):
- `dump_glb.py` — head-off `npz`;
- `transfer.py` — transfer;
- `apply_shapes.py` — new `head.glb`;
- `render_shapes.py` and `sheet.py` - form sheets;
- `compare.sh` and `label.py` -- roller;
- `lip_gap.py` — lip-limiter.

Data and heads are outside git, in the `~/.local/share/gothic-ai/mpfb/work/shapes/`.

**What had to change in the way:**
- **The reference points are found by the forms themselves**, same on all three faces:
  - mid-end of the upper century - by blinking;
  - corners of the mouth - by smile;
  - middle of the lips "- by tube";
  - tip of the nose - on a ledge above the "line lids - lip";
  - chin.

  The wings of the nose on `noseSneer` are discarded: in MPFB this shape wrinkles the nose, and in ICT – wings. The eyes of the hero are deep, the plane of the "eyes – mouth" is tilted forward, so the tip of the nose is not searched for it.
- **Mark  ICT for stretching – point clouds.** Mark only keeps the tops. The closest point on the ICT triangles requires `rtree`, but it is not in the surroundings.
- **Half of the mouth** (top and bottom) sets the proportion of chin movement in `jawOpen`: more 40 % - lower. The edge of the upper lip MPFB when opening the mouth shifts by several millimeters and at the threshold of "12 % of maximum" went down with the jaw.
- **Oral cavity** (bag, vestibule, inside of the lips) takes its MPFB motion plus a correction from the outer vertices that moved in MPFB as well. Simple "behind the nearest outer top" tore the inside of the upper lip down.

**Stretching.** Face skin averages 1,9 mm from source skin, 95 % to 5–5,4 mm. Similarity scale: Mark 0,0125, ICT 0,0124 (centimeters per meter, our head is 1,16 times the size of life).

**The main finding: `mouthClose` means different.** The shape should close the lips over the open jaw, but draw it in different ways:

| Shape, shift point, mm | MPFB | ICT | Mark |
|---|---|---|---|
| `jawOpen`: chin/lower lip | 43,6 / 44,6 | 51,2 / 49,8 | 30,7 / 22,0 |
| `mouthClose`: chin/lower lip | 7,2 / 36,7 | 8,1 / 51,5 | 2,6 / 1,3 |
| `mouthRollLower`: lower lip | 6,9 | 15,5 | 2,9 |

 MPFB and ICT `mouthClose` raises the lower lip to almost the entire height of the open mouth.  Mark is at 1,3 mm and Mark Audio2Face counts weights. Therefore, on `mouthClose` 0,3 with a nearly closed jaw, the MPFB lip passes through the upper one by a centimeter: this is the "breaking of the lip" from the lip [test-up](audio2face.md#testing-on-russian-speech-2026-11-05). The `mouthClose ≤ jawOpen` rule was just that. So it's not the "depth" of MPFB forms, but the sense of one form. ICT it is designed as MPFB, so in the video it comes with the same weight correction.

**Lip limiter** (`lip_gap.py`): the weight of the six lines is played at the points of closure along the middle line. The proportion of frames with a nearly closed jaw (`jawOpen` < 0,15) is considered, where the lower lip goes beyond the upper one more than 2 mm.

| Weight gain and weight gain | Percentage of staff | Worst shot |
|---|---|---|
| MPFB, corrected (now) | 9,6 % | 4,5 mm |
| MPFB, amendable | 35,3 % | 35,6 mm |
| ICT, corrected | 17,1 % | 6,9 mm |
| ICT, amendable | 39,4 % | 45,6 mm |
| **Mark, amendable** | **3,1 %** | 4,8 mm |

Part of this frame is a legitimate lower lip tilt into "f" and "c," so it's a limiter, not an estimate.

![Forms on three sets, full face: peace, jaw, jaw with closing, smile, tube, funnel, turnip, eyebrows up, eyebrows down](face-shapes-sheet.jpg)

![Mouth large: jaw 0,7, smile, crater with jaw 0,3, close with the doorway](face-shapes-mouth.jpg)

What you see on the sheets:
- **Cranberry**:  MPFB mouth is reduced by a sharp tick, ICT and Mark - round ".
- **Closing the gate**: MPFB gives a wave and a fold, Mark lips are only slightly open.
- **Smile**: MPFB pulls his mouth wide and smoothly. ICT smiles softer, Mark cheeks rise.
- **Jaw**:  Mark opens its mouth smaller at one weight, that's its scale. Audio2Face under him.
- **Eyebrows up**: all three have a fold in the upper eyelid, ICT and Mark have a sharper fold, where their shift shift into our own.
- **The snuff of the head itself**: the top under the nose falls in rest and in all forms, in all three sets. It's not a transfer.

**Roller** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/face-shapes-1/face-shapes.mp4`. It has six lines and four columns: MPFB amended, MPFB uncorrected, ICT amended, Mark uncorrected. Accepted by the user.

**Not checked:**
- (`tongueOut` and 16 Audio2Face scales are not used);
- neck-stitch;
- view in the light of the game - sheets and videos are filmed in Workbench.

The number of face vertices is the same (4 151) so that only shapes are compared.

## The solver fits our forms (2026-11-09)

**Thought.**  Audio2Face Network gives the movement of facial points Mark. The solver selects a mixture of forms from the file to it `bs_skin_Mark.npz`. Therefore, weights always speak the language of Mark forms, and any other set plays them like strangers: hence the breaking "of the lip". If you put our forms in this file, which were transferred to the Mark grid, the solver will pick up the mixture right under our head. Then the weights are not needed, and nothing goes into the game Mark.

**Implementation.**
- Reverse transfer – step 6 in [`shapes/transfer.py`](shapes/transfer.py): `python transfer.py mark <work dir> mpfb,ict,mark`. Each Mark point takes the shift of the nearest points of the hero’s strained skin, in the mouth and eyelids – only from its half. The shift is then turned back into the Mark system and translated into centimeters.
- On `dev-ubuntu` - copy of the model v3.0 in `~/gothic-ai/a2f/solver-probe/v3-<набор>/`: all references to `gen/v3`except `bs_skin_Mark.npz`. Service and `gen/v3` untouched. Face - Mark (2 number, it was considered to be a test on Russian speech; the second run gave the same weights to the last sign).
- **Controlling**:  Mark forms transferred to the hero and back. The solver gave them almost the same weights - on average, 0,008 by weight. So the solver reads our file, and the reverse transfer saves the forms.
- Speed: 0,8–1,1 with on the line 9 s

**Lips.** [`lip_gap.py`](shapes/lip_gap.py) second-rate. The benchmark is what the network has drawn: the shapes of Mark on our heads with its weights. Where the lip is closed (the gap is less than 1 mm), the set should also close them. A set that never turns the lip over the top may just never close the mouth.

| Weight gain and weight gain | Lip behind the top > 2 mm, proportion of almost closed frames | Worst shot |  > 3 mm open where Mark closed | Average gap difference with Mark |
|---|---|---|---|---|
| MPFB, corrected (now) | 9,6 % | 4,5 mm | 0 % | 4,5 mm |
| ICT, corrected | 17,1 % | 6,9 mm | 0 % | 4,7 mm |
| **Mark, amendable** (standard) | 3,1 % | 4,8 mm | — | — |
| MPFB, solver MPFB | 0 % | 0,8 mm | 27,6 % | 2,6 mm |
| ICT, solver ICT | 11,2 % | 5,6 mm | 0 % | 1,8 mm |

**Is there enough shapes.** The solver hits the weight limit when our shapes are not enough to replicate the network's movement. The percentage of personnel where at least one weight has reached 1,0:
- weight Mark: 1 %;
- ICT: 2,4 %;
- MPFB: 44 %, among `mouthLowerDown` — 41 %.

The network often opens the mouth in a way that MPFB can not: Mark lower lip when opened lags behind the chin, MPFB goes level. The solver takes this `mouthLowerDown` and `jawForward`, and `mouthClose` MPFB never takes it.  MPFB eyebrows are twice as weak as Mark (`browInnerUp` 6 mm vs. 14), that’s why their weight is 0,46 versus 0,17 in Mark, and it’s also as high as their weight 1,0.

![Mouth with closed lips Mark: four columns, six lines](face-shapes-solver-mouth.jpg)

![Mouth in Speech, where Mark has strong mouthClose: four columns, six lines](face-shapes-solver-open.jpg)

**What you see in the video and on the sheets.**
- **MPFB under-decider**: on "m", "p", "b" lips close, through the upper lip the lower does not pass. But in speech the lower lip is pulled, and the lower teeth are visible - the hero seems to be grinning. That's `mouthLowerDown` at the limit.
- **ICT under-decider**: the mouth is closest to the network pattern (1,8 mm on average), closes where Mark. But the failure under the nose, the sin of the head itself, on its scales grows into a noticeable sharp comb.
- **Mark** remains ahead of the lip behind the top: 3,1 % vs. 11,2 % ICT.

**A stretch at the mouth.** Now `transfer.py` prints where the hero's reference points ended up after a stretch relative to the same points Mark:

| Point | The tip of the nose | Corners of the mouth | Centuries | Lips | Chin |
|---|---|---|---|---|---|
| The discrepancy, mm | 5 | 2 and 10 | 9 and 14 | 16–21 | 16 |

To the skin of Mark on average about 2 mm, so the grid of the hero slides along the face. In the middle line profile, the lower part of the hero’s face is shorter than that of Mark, and the chin rises above the chin Mark. Part of the lip discrepancy can give different choices of "middle lip" on two faces; it's not sorted out. The inaccuracy is the same for all sets transferred from Mark or to Mark, including the previous form transfer Mark. Therefore, it does not sway the comparison, but the accuracy of the mouth limits. A stretch with support on the lips and chin should be completed before the selected set goes into the game.

**Outcome.**
-  MPFB is not a solver: MPFB forms do not know how to move the way the network draws.
- For ICT, it's a way to take its shapes without adjusting the weights. It is better than ICT corrected, but inferior to the Mark forms lip-by-lip and gives a comb under the nose.
- Selection of a set - for the user by roller. If you take ICT, you need a Audio2Face service with a ICT form file instead of `bs_skin_Mark.npz` and fix the blunder under your nose.

**Roller** — outside git, `~/.local/share/gothic-ai/remaster/hero-head/face-shapes-2/face-shapes-solver.mp4`: six lines, four columns - MPFB corrected Mark without correction, MPFB under its solver, ICT under its solver. The weight of all options - in the same place, in `weights/`. The video collects [`shapes/compare.sh`](shapes/compare.sh) with `COLS="mpfb v3fix,mark v3,mpfb smpfb,ict sict"`.

## Solution (2026-11-09)

And then the work goes on forms Mark. The user asked to add eyes and eyebrows to them. [Emotions Audio2Face](audio2face.md#emotions-at-the-entrance-2026-11-09) and [facial expressions](face-cues.md#test-without-engine-2026-11-09) are filmed on the head with these shapes and "adopted: for our game is quite usable.".

Before offloading into play:
- **A stretch at the mouth.** Lips and chin of the hero after stretching diverge from Mark points at 16–21 mm.
- **Sins by the eyelids.** Folding on the upper eyelid with raised eyebrows and tears in the corners of the eyelids: squint and wide-open eyes are taken from MPFB, eyebrows - from Mark.
- **License – decided by 2026-11-13 user: distributed with notification.** Forms are derived from model data NVIDIA (`bs_skin_Mark.npz`). [NVIDIA Open Model License](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-license/) allows commercial use and distribution of derivatives without request and registration. The condition is one: the package or assembly containing the head with these forms carries a copy of the license text and a `NOTICE` file with the line "Licensed by NVIDIA Corporation under the NVIDIA Open Model License".  NVIDIA name and signs – only to indicate where the forms come from.  Audio2Face scales are the output of the model, not the derivative, they are not subject to the condition. Public git forms and heads with them are not put: there are only scripts, profile and documents.


##  Mark shapes in play (2026-11-13)

User confirms the forms Mark 2026-11-13. The task is to put them on the head of the hero (`hero-3a`) and the test head of Wine (`hero-head-2`) without lip failure, and the rest of the facial expressions should be no worse than now.

### What was wrong with the stretch

- **"The middle of the" lip on the two faces was different.** The lip reference point is the top that moves most in "the pipe".  Mark has the inside of the lips: the model stores the mouth, and the dot lay on the 17 mm deeper than the front surface. The hero has a line of closure.
- **Chin** it was taken as the most forward point of the strip under the mouth. Both the hero and the Mark chin in front is flat at 15–20 mm, so the dot walked in height.
- **The hero's eyelids weren't skin.**  `reg_solve.py` stretch with `eye_block` keeps the entire core around the apple still and writes it in a smog `interior`. Transfer moved this nucleus like a mouth cavity: its motion MPFB plus correction of neighbors. Hence the fold on the upper eyelid with raised eyebrows. 456 the tops of the headlids 3a was "lining".
- **Reference points of the century** they were taking the maximum shift in blinking. The hero has the outer corner of the century, Mark has the middle of the edge.

### Implementation

[`shapes/transfer.py`](shapes/transfer.py), [`shapes/head_shapes.py`](shapes/head_shapes.py), record GLB without Blender — [`shapes/head_glb.py`](shapes/head_glb.py).

- **The reference points are the same on both faces, 14 pieces.**
  - On the outer profile of the middle line, in the axes of the hero: the tip of the nose, the tray point, the most protruding points of the upper and lower lip, the lower point of the upper lip and the upper point of the lower (luctations), the groove above the chin, the chin. Profile is the most advanced point in each 1/90 eye-to-mouth "height". The protrusions and troughs are sought from the chord between adjacent points, and not on one axis.
  - The corners of the mouth – where the smile moves most.
  - The edge of the upper eyelid is the lower row of what drops in blinking, in the middle of the eye. The hero has skin lying on an apple above the middle of the iris. The edge of the lower eyelid is the place where the closed upper comes.

   Mark axes - hero axes carried by likeness. Faces are differently inclined to the plane of the "eyes - corners of the mouth", and the protrusion of the chin is visible only from the side in some axes.
- **Stretching.**
  1. Similarity in reference points.
  2. A thin plate translates the hero's reference points into points Mark.
  3. Amberg with dot retention to the end: weight 3, three more steps of low stiffness.
  4. Local smooth correction (Wendland, radius of a quarter of the distance between the eyes) closes the remainder at the points.
- **Eyelids and eyebrows - from one source, Mark.** The squint and wide eyes also from Mark; the blink and the look remain ours, they were built around our apples.
  - Shift smoothed over the grid at the eyelids: up to 10 mm from the whole apple, to 20 mm - no. Otherwise, the neighboring peaks of the edge of the century are found at Mark then the edge, then its back side and tear the eyelid. The edges of the eyelids (`lid_margins()`) are smoothed only along themselves and hold, the rest of the eye is averaged to them, and in addition to the ribs of the grid are connected and the tops are closer to 2,5 mm to each other (second circle, below).
  - The eyelid on the apple slides over it (`slide_on_balls()`): the skin to 1,5 mm from the apple at rest keeps the distance to it in each shape, to 4 mm – at nought.
  - The lining of the eye socket (the tops of the apple looking at it) goes behind the nearest skin, at the edge of the century.
  -  `lid_guard()` limiter – insurance: skin that would approach the apple closer to 0,3 mm (or closer than at rest), it removes along the beam from the center. He does not move any tops on either head.
  - Eyebrows and eyelashes - their MPFB shift plus the skin change underneath, without turning. The binding to one triangle turned the eyelashes at the rise of the eyelid.
- **The lip-side down** at the mouth (internal sides of the lips, the vestibule, up to a quarter to a third of the distance between the eyes from the center of the mouth) - its movement MPFB plus correction of the nearest outer skin of the lip, according to the position; half of "the" upper/lower movement with the jaw MPFB. Free edge of the lips (in the markup of the stretch it is cavity, but looks forward) - as before the rule. Third circle, below.
- **Half a century** divides the line in the middle of the gap between the edges, not blinking. The fold over the century of the hero in blinking also moves and fell into the "top", and the neighbors – no.

### Traction at the mouth: before and after

The discrepancy of the reference point of the hero after a stretch with the same point Mark, mm.

| Point | Previous transfer, former points (3a) | Previous transfer, new points (3a) | 3a: like the Ambert, the result | Wine: similarity → Amberg → the result |
|---|---|---|---|---|
| The tip of the nose | 3,6 | 3,3 | 8,6 → 0,8 → 0 | 7,1 → 2,0 → 0 |
| The tray-point | — | 3,8 | 7,7 → 0,4 → 0 | 5,3 → 1,9 → 0 |
| Upper/lower lip | 9,3 / 15,3 | 4,6 / 5,7 | 3,1 / 1,4 → 0,8 / 0,5 → 0 | 5,3 / 7,2 → 1,3 / 1,0 → 0 |
| Closing up/down | — | 5,3 / 5,7 | 2,5 / 3,2 → 1,1 / 0,4 → 0 | 8,2 / 7,1 → 1,6 / 1,1 → 0 |
| Corners of the mouth | 6,4 / 3,1 | 6,0 / 3,2 | 14,6 / 8,1 → 1,2 / 2,1 → 0 | 14,9 / 1,5 → 2,2 / 2,7 → 0 |
| Stripe/chin | — / 17,1 | 16,3 / 15,7 | 8,8 / 10,2 → 0,6 / 0,3 → 0 | 11,6 / 15,7 → 1,0 / 0,5 → 0 |
| Upper century edge | 21,1 / 20,8 | it was not stretched (the kernel at the apple) | 3,9 / 9,6 → 2,4 / 1,9 → 0 | 8,8 / 12,0 → 3,5 / 1,4 → 0 |
| The edge of the lower century | — | loose-knit | 13,5 / 11,8 → 1,6 / 1,6 → 0 | 12,3 / 11,4 → 2,7 / 1,8 → 0 |
| Face skin to skin Mark, median / 95 % | 1,7 / 4,1 | — | 0,95 / 2,4 | 1,21 / 2,7 |

The similarity leaves 8–15 mm: the hero has a wider mouth, and the chin is closer to the mouth than the one in the chin Mark. It is proportions, not a point-selection error.

### Second round (2026-11-13)

The review found an error of the eyelid limiter, and on the sheets - teeth on the funnel and too "weak wide". Everything that depended on them was recalculated.

- **The limiter was flipped.** `np.minimum(-gap, d0)` instead of `np.maximum`: the skin within 2 cm of the apple could not approach it in any form, the edge of the century pushed out even in `jawOpen`, and the eyelid test gave 0,00 mm trivially.
  - Without a limiter, the previous transfer turned the skin into an apple up to 0,25 mm in `eyeWide` and up to 1,5 mm in a "mixture of wide + eyebrows up + look down".
  - Now the eyelid holds the transfer itself: a slide on the apple. With it, the skin does not enter the apple in any form and at any limit, even without a limiter (0,00 mm). The limiter is corrected and left by insurance: on 3a and Wine it does not move any tops.
- **"Widely" almost did not open his eyes because of the smoothing of the eyelids, not because of the shape itself.** The gap between the edges of the eyelids is revealed:

  | | 3a, left/right | Wine, left/right |
  |---|---|---|
  |  Mark (head scale) | 2,0 / 2,9 mm | |
  | at MPFB | 3,5 / 4,3 mm | 4,4 / 4,4 mm |
  | first round, smoothing | 1,2 / 1,5 mm | |
  | smooth-out | 2,4 / 3,4 mm | |
  | now | 2,5 / 2,7 mm | 2,8 / 3,2 mm |

  The smoothing averaged the edge of the century with the skin above it. Now the edges of the century hold on.

  The squint closes the gap at 3,2 mm on 3a and at 4,8 mm on Wine.  Mark — 4,1 mm, MPFB — 1,9 and 3,9 mm.
- **Folding over the eyelid.** The head 3a fold over the upper eyelid is a separate layer of the grid, connected to the eyelid below it only in depth. If you keep everything at the apple, with raised eyebrows, the fold rose, and the layer under it did not, and under the fold a gap opened. Therefore, only the edges of the eyelids are held, and smoothing at the eyes connects the vertices closer to 2,5 mm. The narrow dark slit under the fold is visible at rest, and MPFB with raised eyebrows is a grid device 3a.
- **Cranberry.** The inside of the lips took its MPFB movement plus the neighbors' correction.  MPFB funnel - sharp "tick", and the inside did not converge with the outer lip from Mark: the inner edge was teethed. In the second round, `fill_lips()` smoothed the inside out - the edge became smooth, but the smoothing broke (the jaw third circle, below).
  - The complete harmonic pouring from the outer lip to the depth of the mouth made the inside of the lower lip a flat flap in front of the teeth - so 15 steps rather than the end.
  -  Mark itself has no teeth. It doesn't have triangles, but its dots are smooth, and we have a little bit of a denture MPFB.
- **Stretching more than 1,8 times the ribs** longer than 0,5 mm in the eyelids in ten shapes of eyes and eyebrows 0 on 3a (MPFB 7) and 6 on Wine (Wine MPFB 2). More than turned on 78° eyelid triangle 7 and 1 (ooh MPFB 57 and 24).

### Third circle (2026-11-13)

On the sheet of the second circle (`mark-shapes-2`, "jaw" and "jaw + smack"), the inside of the lower lip rose above its outer edge and closed the lower incisors. It looked like a second lip or a flap in front of your teeth. On the smile at the seam of the lips was a double line. In speech, the jaw opens to 0,73 (p99 0,55–0,59), the mouth opens and in `S_FRIGHTENED`, `T_HURT`, eating and breaking through pain.

**Reason.** `fill_lips()` the second round smoothed the shift of the inside out on the grid. The lower lip lies between the outer edge of the lip (in `jawOpen` it drops by 25,7 mm) and the depth of the vestibule of the same lower half (21,6 mm: closer to the jaw rotation axis). Averaging flattened this legal drop: the inside down to 0,75 from its lip (the worst peak is on 0,66), in MPFB and without smoothing — 0,96–0,98. Double line on a smile is the same reason.

**What's gone.**
- **Hypothesis "mixing through the seam with the upper lip and bag of mouth".** The smearing of the inside of the house has not changed anything — 0,75. The gradient lies inside the lower half.
- **Smoothing not shift, but motion correction MPFB.** Jaw corrected (1,04–1,17), but the close was broken. `mouthClose` MPFB lifts the lower lip at 37 mm, Mark at 1,3 mm. The correction of the inside was diluted by correction of the depth of the mouth, and the inside remained above the lip at 4,4–8,6 mm.

**Change.** The inside of each lip is its MPFB movement plus correction of the nearest outer skin of its lip, in position, without smoothing. The teeth of the funnel were corrected by a similar movement of MPFB (different vertices in neighbors), and not the lack of smoothing. The free edge of the lips, looking forward, remains the same rule: so closing the lips outside the game on 3a is no worse than the first round.

**Measurement** — [`shapes/lip_inside.py`](shapes/lip_inside.py), it's written down `head_shapes.py`.
- Lip is divided by normal at rest: external - that looks forward, inside - that looks into the mouth (within 8 mm from the outside).
- The edge of the lip in the face - envelope of the outer tops: the upper lower lips and the lower upper ones in the window ± 3 mm, between them - linearly.
- The inside is considered to be how much it has risen above the edge of the lower lip (or fallen below the edge of the upper) beyond rest, in an average 60 % of the width of the mouth.
- Forms `jawOpen` 0 / 0,3 / 0,5 / 0,7 / 1, separately and with the funnel with a straw, `mouthClose` 0,5, smile and turn-around - 29 cases.

**The 0,5 mm threshold does not stand and MPFB:**  17 cases from 29 on both heads, to 4,1 mm on 3a and 5,4 mm on Wine. The inside of the lower lip MPFB when stretching the lip rolls over the edge: on the jaw 1 - on 1,6 mm, on the funnel - on 4,1 mm. So, there is a comparison with MPFB: how many cases are worse than 0,5 mm.

| Head | Set | Worse MPFB > 0,5 mm: bottom/top, cases from 29 | Worst excess over edge: bottom/top, mm | Jaw 0,5 / 0,7 / 1 without mixture: bottom, mm |
|---|---|---|---|---|
| 3a | MPFB | — | 4,1 / 3,6 | 0,8 / 1,1 / 1,6 |
| 3a | MARK1 | 12 / 1 | 7,3 / 2,7 | 0,5 / 0,8 / 1,1 |
| 3a | MARK2 | 27 / 17 | 16,0 / 5,3 | 4,4 / 6,2 / 8,8 |
| 3a | **MARK3** | **3 / 1** | **2,1 / 2,2** | **0,5 / 0,8 / 1,1** |
| Wine | MPFB | — | 5,4 / 3,6 | 0,7 / 1,0 / 1,4 |
| Wine | MARK1 | 9 / 0 | 6,2 / 1,9 | |
| Wine | MARK2 | 25 / 8 | 12,6 / 4,0 | |
| Wine | **MARK3** | **1 / 0** | **3,4 / 1,1** | **0,5 / 0,8 / 1,1** |

The remaining cases are worse than MPFB - no more than 0,6 mm, except for one: Wine, `mouthClose` 0,5 without jaw, +1,8 mm. There, the lips of MARK3 are closed, and the inside at the line of closure is closed;  MPFB in this form, the lower lip runs into the upper lip. Detailed cases — `mark-shapes-3/shapes/lip_inside.txt`.

**Smile.** There's no double line. There's a strip of teeth between the lips  Mark 's own face opens his lips in a smile at 2,4 mm MARK3 - on 1,9 mm (MARK1 - on 1,4 mm).

**Profile** the outside of the lips is the same. Wine profile matched to value, 3a has three breakout weights different to 0,001 - selection noise. Therefore, the gestures of the eyes and eyebrows were not removed separately;  `face-cues.bench` run shot entirely.

Lists, `lip_gap.py`, profile and shooting in the game below - according to the forms of the third circle. Out git — `~/.local/share/gothic-ai/remaster/hero-head/mark-shapes-3/`; second round: `mark-shapes-2/`, first round — `mark-shapes-1/`.

### Leafs

Head 3a, three lines: MPFB (now), Mark first circle (`mark-shapes-1`), Mark corrected. Workbench, without eyebrow or eyelash cards: He draws their alpha cards solid, and they look like shards above the eye. Full face, full face and three-quarters out git, `mark-shapes-2/shapes/`.

![Eyes: peace, eyebrows up and down, squint, wide, blink, look up 25°, down 30°, sideways 35°](face-shapes-mark-eyes.jpg)

![Mouth, MARK1, MARK2, MARK3: rest, jaw 0,5, 0,7 and 1, jaw-closing, smile, tube, funnel, turn-up](face-shapes-mark-mouth.jpg)

- **Eyebrows up.** The eyelid rises in one leaf, without a step and tear. Under the fold above the eyelid is the same narrow slit as that of MPFB (3a"grid, Second Circle").
- **Squint and wide.** Eyelids from Mark, no tears in the corners. "Wide" opens the eye almost like itself Mark.
- **Roth.** Smile lifts corners, tube pulls lips forward.
  - Funnel opens teeth, inner edge of lips smooth;  Mark first lap he was walking with teeth.
  - On the jaw, the lower teeth are open, the edge of the lower lip is clean - like that of the MARK1.  MARK2 had a lower lip inside that was flap in front of its teeth.
  - Mouth leaf - three lines: MARK1, MARK2, MARK3 (`mark-shapes-3/shapes/`). The leaves of the eyes and faces - according to the forms of the second circle, the third circle did not change the shape of the eyes.
- **The sins of the head**,  MPFB has a dark tooth in the inner corner of the right (on the leaf) eye when blinking and looking down.

**Eyelids and apples.**  `head_shapes.py` test takes skin from an apple and convex shell of an apple. The apple rotates to the limits of the `limits_deg` profile (up 25°, down 30°, inward and outward 35°) along with the shapes of the eyelids of this direction `eyes.lids`.

Each shape with a weight of 1 is tested separately and together with the expressions that move the eyelids most strongly: squint with eyebrows down, wide with eyebrows up, blinking with squint, cheeks with a smile.

Results on 3a and Wine - skin nowhere goes into apple, 0,00 mm.  MPFB was up to 0,11 and 0,19 mm. This is without the help of a limiter: it has not moved a single vertex (`lid_guard_moved` in the vertex `info-*.json`).

### Lips off-limits

[`shapes/lip_gap.py`](shapes/lip_gap.py), six-piece ([weight](audio2face.md#testing-on-russian-speech-2026-11-05)). The standard of closure is the own face of Mark with the same weights, the gap from rest on the scale of the head.

| Head | Weight gain and weight gain | Lip behind the top > 2 mm, proportion of almost closed frames | Worst shot, mm |  > 1 mm open, where Mark closes | Average gap difference with Mark, mm |
|---|---|---|---|---|---|
| Wine | MPFB corrected (now) | 9,6 % | −4,5 | 5,1 % | 4,5 |
| Wine | Mark first-round | 1,8 % | −4,4 | 4,2 % | 0,5 |
| Wine | Mark second-round | 1,5 % | −4,5 | 1,2 % | 0,9 |
| Wine | **Mark third-round** | **1,8 %** | −4,4 | **4,2 %** | 0,5 |
| Wine | Mark third-round, `mouthClose` ×1,4 | 1,9 % | −4,7 | 2,7 % | 0,6 |
| 3a | MPFB corrected (now) | 2,1 % | −3,4 | 5,3 % | 3,7 |
| 3a | Mark first-round | 1,5 % | −4,0 | 0,2 % | 0,8 |
| 3a | Mark second-round | 1,2 % | −3,8 | 0,0 % | 0,8 |
| 3a | **Mark third-round** | **1,5 %** | −4,0 | **0,2 %** | 0,8 |
| 3a | Mark third-round, `mouthClose` ×1,4 | 1,7 % | −4,4 | 0,0 % | 0,9 |

The third circle closes the lips exactly like the first: the points of closure follow the same rule. The second circle closed better due to the same breakdown - smoothing pulled the edge of the lower lip up.

No more 3 mm is open Mark. Previous Mark transfer gave the old head 3,1 % of the lip behind the upper head.

### Profile Mark

[`shapes/mark_profile.py`](shapes/mark_profile.py), hero-shot 3a — [`mpfb/mark.face.json`](mpfb/mark.face.json).  MPFB [`test-head.face.json`](mpfb/test-head.face.json) is not affected.

**What's recalculated.**  `anims` weights (except `VISEME`: Mark head visagems are former MPFB), `cues` gestures, `leaks` breakthrough and speech eyebrows `speech_brows`.

Measure - the average shift of points of the zone: eyebrows (inside, middle, outside), edges of the eyelids, cheeks, wings and tip of the nose, mouth (corners, lips, closing), chin.

**How weights are picked.**
1. Multiplier per shape, one on both sides. It is taken in the zone where the shape is moved and MPFB, and Mark.
2. Selection of a set for all zones at once, with the smallest squares of relative deviations of the scale:
   - one multiplier per pair "left / right", the aspect ratio of the template is maintained;
   - the main zone of the set weighs in 25 times more, the neighboring ones - 1, almost stationary at the same time MPFB — ¼;
   - the main area is the zone that MPFB moves the most and to which the Mark forms of the set reach at least half the distance;
   - weight 0.1.

**No counts** blinking, Looking and `eyes.lids`: These Are Our Shapes, Alone on Both Heads.

**`speech_face`** without `cap`, with one `mouthClose` ×1,4 rule for in-game measurement (below).

**Each head has its own profile.**  MPFB is different in 3a and Wine, so the collector counts the profile for each head from its own (`--face` in `head_shapes.py`) and writes a spreadsheet next to it.

**What was wrong in the first round.**
- The multiplier was taken in the zone where the form moves most strongly MPFB. The squint is the cheek that the Mark squint does not move (0,0 mm on its own face Mark). The multiplier rested on 4, and the century in `frown`, `S_ANGRY`, `S_HOSTILE` received +70…+260 %.
- The explanation for "`browDown` Mark lowers the eyelid" was wrong: the Mark `browDown` ’s face does not move the eyelid.

**Smash, head 3a** (MPFB → Mark, mm; full-sheet — `mark-shapes-2/shapes/reach-3a.md`).

Main area of the set - within ±20 %, except for a grin (mouth −21 %). Eyebrows in `S_ANGRY` −16 %, smile in `S_FRIENDLY` −18 %; eyelids, eyebrows, breakthrough and eyebrows of speech — 0…±10 %.

Deviations in neighboring zones are what shapes of Mark move differently. Each is tested on its own face Mark with the same weights: the sweep is the same as on our head.

| Zone and kits | MPFB → our head is Mark, mm | Why |
|---|---|---|
| Chin: `press`, `S_HOSTILE`, grin | 3,9 → 8,2 → 8,2; 1,8 → 4,3 → 4,3; 2,9 → 4,2 → 4,2 | `mouthShrugLower`  `mouthPress` Mark lifts the chin (porticular muscle) `mouthShrugLower` at Mark chin-shift 9,2 mm, y MPFB - on 3,7 mm |
| Cheeks: `squint`, `doubt`, upper breakout, `T_HURT` | 1,6 → 0,1 → 0,0; 2,2 → 1,5 → 1,6 | `eyeSquint` Mark does not raise the cheek (0,0 mm vs. 0,7 y MPFB) |
| Nose: `S_FRIENDLY`, grin, `T_HURT`, food | 0,4 → 1,1 → 1,1 | smile Mark squirts 1,3 mm, y MPFB - on 0,7 |
| Centuries: `S_ANGRY` | 1,0 → 1,4 → 1,8 |  Mark squint more closes the gap with the same eyebrows |
| Roth: `chin`, `S_ANGRY`, `T_EAT` | 2,8 → 2,0 → 1,7; 1,9 → 1,3 → 1,5; 2,6 → 3,3 → 2,8 |  Mark has less chin tightening of the lips; `mouthClose` Mark it hardly lifts the lip (1,3 mm vs 37 in MPFB), so the lips are slightly opened when eating |

### Clip in play

Test setup [`speech-face-clip.bench`](../../../scripts/bench/README.md#speech-face-clip), Ryzen. Wine with corrected Mark forms and profile, the same four lines and tracks as in `speech-face-1`: run neutral, run `anger:0.8` and run "was" (`JIVAT_SPEECH_FACE=0`).

Expressions, gestures, blinking and gaze are filmed on the head of the 3a hero by [`hero-head.bench`](../../../scripts/bench/hero-head.bench) test benchs and [`face-cues.bench`](../../../scripts/bench/face-cues.bench).  MPFB runs - from `mark-shapes-1`. Roller and leaf collects [`shapes/mark_clip.py`](shapes/mark_clip.py).

Lips - [`a2f/lip_gap_game.py`](a2f/lip_gap_game.py) by `face.csv`. New script keys:
- `--contact` — the line of closure is searched over the head of the MPFB of the same grid;
- `--mark` — second measure on Mark's own face, with track weights to rules.

| Run | Lip behind the top > 2 mm, proportion of almost closed frames | Worst shot | Where Mark closed: > 1 mm | Worst crack there |
|---|---|---|---|---|
| MPFB corrected, neutrally (`speech-face-1`) | 11,7 % from 515 | −4,7 mm | 0 % (lip pass upper-facing) | |
| MPFB corrected, `anger:0.8` | 7,6 % from 722 | −4,7 mm | 0 % | |
| Mark, first round, neutral/angry | 1,6 / 1,0 % | −3,7 mm | 1,3 / 5,2 % | 1,21 mm |
| Mark, second round, neutral/angry | 1,6 / 1,0 % | −3,6 mm | 0 from 77 / 0 from 77 | 0,98 mm |
| **Mark, third circle, neutral** | **1,6 %** | −3,7 mm | **2 from 77** | **1,09 mm** |
| **Mark, third-round, `anger:0.8`** | **1,0 %** | −3,7 mm | **4 from 77** | **1,21 mm** |

**The point "gap < 1 mm where Mark closed" in the third round is not fully executed:** above the 6 threshold of 154 frames, at 1,06–1,21 mm. Median −0,07 and −0,19 mm, more than 3 mm – not a single. This is the level of the first circle: 5 frames from 155 to 1,09–1,21 mm.

The second circle gave 0 from 154, but due to the same breakdown as the flap: smoothing pulled the inside out and the edge of the lower lip up. After cleaning up the problem, I returned the half-millimeter. Selection under the threshold did not begin: the third round of edits of one place, first you need to analyze with the user.

**Rule `mouthClose` ×1,4** left. On forms of the third round outside the game, it reduces the share of open shots on Wine with the game 4,2 up to 2,7 %, on 3a c 0,2 up to 0 %; lip behind the top is almost unchanged: 1,8 → 1,9 % and 1,5 → 1,7 %.

Outside git — `~/.local/share/gothic-ai/remaster/hero-head/mark-shapes-3/` (second circle - `mark-shapes-2/`, there are runs with an asymmetrical profile in the same area `run-asym/`):
- `clip.mp4` — "MPFB | Mark" side by side, face large, sound of running Mark; line voicing;
- `sheet.jpg` — 44 pair "MPFB | Mark":
  - moments of the tracks: "m / p / b", "y", the peak of the eyebrows up and, with anger, down;
  - expressions of the hero `S_ANGRY`, `S_HOSTILE`, `S_FRIGHTENED`, `S_FRIENDLY`, `T_HURT`, peace, look down and up;
  - peak gesture;
- `key.txt` — where each segment and frame, lip measurements in and out of the game;
- `mark/` — the Mark "video became | " (`speech_clip.py`);
- `shapes/` — mouth sheets, `info-*.json` stretches, eyelid checks and lingerie lips, `lip_inside.txt`, `lip_gap.txt`;
- `run/` — run-book.

What you see on the sheet:
- **On "m/p/b"**  Mark lips are closed, without turning through the upper.
- **"On"**  Mark lips are rounder and forward, MPFB lips are compressed.
- **Hero expressions**  Mark symmetrical and of the same size.
  -  `S_FRIGHTENED` and `T_HURT` have slightly higher eyebrows.
  - He was squinting "and curled" without lifting his cheeks.
- **Eyelids on the look** up and down, without a fold and without an apple through the eyelid.

**Accepted by the user 2026-11-13** by the `mark-shapes-3` ("Accept video"). Six frames from 154 with a slit 1,06–1,21 mm where Mark closes the lips, taken as is: in the video they are not visible.
