# Pipeline NPC: through passage to the hero 3a

Plan — [`docs/npc-pipeline.md`](../../../docs/npc-pipeline.md). Here is what was done in the 0 stage and what was found. Data and circles lie outside git, in `~/.local/share/gothic-ai/mpfb/work/regb3a/` and `~/.local/share/gothic-ai/remaster/hero-head/`.

## Facial shape: steps 1–3 (2026-11-10)

The goal of the circle is the head of the hero according to the 3a concept without hand dots on the face. The user receives a sheet on the camera concept.

![Concept 3a, it is bald and shaved, a new stretch, the former stretch](slice-3a-shape.jpg)

![New head on top of the concept: face, profile; three-quarter](slice-3a-overlay.jpg)

### Step 1. "Bald" species

`image_gen`  `ortho-3a` leaves: removes hair, tail, mustache, beard and bristles, the rest leaves. Prompt - [`prompt3-bald.txt`](../2026-11-hero-head/concept/prompt3-bald.txt), two runs.

![Top of the 3a concept, below two runs](bald-3a.jpg)

The face, frame and scale are preserved in both. The detector’s facial points between the concept and the "bald" look diverge on average by 0,9 and 1,1 mm – this is the noise of the detector itself. Chin on the "bald" view on 6 mm above: so much added beard. First run taken into operation.

### Step 2. Dense model

Pixal3D two "bald" views, the same cameras and seed 1: 3,1 million vertices, 153 s, a window on `dev-ubuntu` about three minutes.

Found **the generator sets the model on its own boundaries.** The head without a tail was moved to 13,5 mm sideways from the concept, the former full model 1,2–3 mm. [`place_ref.py`](../../../scripts/content/npc/place_ref.py) it sets the model along the contours of two types of concept: one scale and shift.

![The outline of the model on the concept: red - as the generator gave out, green - after staging](place-3a.jpg)

### Step 3. Stretching

The pattern is the same MPFB head as in the circle r4. The previous solver, [`reg_solve.py`](../2026-11-hero-head/fit/reg/reg_solve.py), schedule [`sched9.json`](../2026-11-hero-head/fit/reg/sched9.json).

What changed:
- **Data all over the head** (`"bald": true`): there are no masks of mustache, beard and hairline, the skull is registered entirely.
- **Face points put on the detector** — MediaPipe Face Landmarker, [`face_points.py`](../../../scripts/content/npc/face_points.py).  [`auto_targets.py`](../../../scripts/content/npc/auto_targets.py) collects goals: eyelids - along the chains of the edge of the template century, the mouth - at four points. No nose, eyebrows and jaw dots do not get: on the bald model it is a normal surface.
- Ears are still on the hand points of the r4 circle: the ear detector does not give.

What we found on the way:
- **Normal generator models look inward at 42 % of the surface**, on top of the head 75 %. The solver checked the normals with the sign and discarded the data there; that's what circles were supposed to be r1–r4. With the reconciliation without a sign, the skin lay on the model in an average of 0,17 mm, 95 % - up to 1,1 mm (was 0,5 and 5,3 mm).
- **The former head held eyebrows at 6–11 mm ahead of the model, and whiskey - up to 3 cm**: there was no data under the hair masks.
- **The generator sculpts the eyes half-closed**:  2–3 mm disclosure against 7 mm on the concept. The eye is cut only from the concept.
- **Detector on clay render is wrong by millimeters**: on a dense model, he did not find an eye, on the template he circles the cut by 3 mm wider than the edge of the century on each side. The tops of the template cannot be chosen for it - the lip breaks. Therefore, on the pattern, the detector only measures its correction.
- **The matching camera stood in front of his head**, and stretching them moves (3a - 6 mm back). [`render_views.py`](../2026-11-hero-head/fit/render_views.py) now he can stand on the template point.

### Figures

| Merca | New stretch | The old one (r4) |
|---|---|---|
| Contour full face against the "bald" concept: the coincidence of squares | 0,930 | 0,903 |
| Profile contour: overlapping areas | 0,923 | 0,860 |
| Profile outline: average distance | 3,0 mm | 7,1 mm |
| Skin's twisted triangles | 70 | 38 |

Measurement by facial points on clay render circles does not distinguish (2,0 vs. 2,1 mm on average): it will work on a render with skin.

### What is not done and what is seen

- Patch at the inner corner of the left eye and 70 of the inverted triangles: the skin fell on the wrinkles of the model too tightly.
- Ears are thinner and more flat than on the concept.
- The face of the concept is on 1,4 mm to the left of the axis of the head, the eyes moved asymmetrically (−5,2 and +1,7 mm). So in the picture; whether to level out - not decided.
- The forms of facial expressions on the new head are not transferred, it was not unloaded into the game.
- Color, hair and beard – the next steps of the stage 0.

## Skull under your hair (2026-11-10)

The user rejected the shape: the skull is too tall, it is taken as if the hair has no volume. Measure confirmed this - [`skull_check.py`](../../../scripts/content/npc/skull_check.py) compares the bald look with the concept: under the hairstyle remained 3,4 mm on top and 6 mm on the sides. Picture generator, removing hair, fills the contour of the hairstyle with a skull.

The prompt added a requirement: hair is above the skin at 1–1,5 cm, the skull is noticeably lower and the contour of the hairstyle, eyes - in the middle of the height of the head. Two new runs:

![From above, the concept and the first bald look; two runs from the bottom with a new prompt](bald-3a-skull.jpg)

| Bald-looking | Skull over eyes to face under them | Place under the hair: top / side / back, mm | Face points from the concept, the median |
|---|---|---|---|
| first (past round) | 1,06 | 3,4 / 6,1 / 15,1 | 0,9 mm |
| third-quarter | 0,85 | 28,5 / 11,4 / 32,9 | 1,5 mm |
| **fourth** | 0,92 | 20,9 / 11,2 / 33,6 | 0,8 mm |

Take the fourth. The entire chain from bald sheet to head render was held in one run, without editing with hands.

![Concept, new bald look, new head, head of the previous circle, contours of heads on the concept with hair](skull-3a.jpg)

The skull over the eyes became 104 mm instead of 118. Under the hairstyle of the concept, the new head remains 26 mm on top, 15 mm on the side and 36 mm on the back. The skin lies on a dense model in an average 0,16 mm, twisted triangles 66.

The height of the skull is now a handle: the bald appearance is checked by a measure before the generation of the model, and the necessary stock for the hair is set by the words in the prompt.

## Color, hair and beard, head in play (2026-11-10)

User assumed skull height. This circle the through passage is closed: the head of the 3a hero is collected with all seven steps and stands in the game. The goal of the circle is not quality, but a list of weak points by step.

![Concept, full generator model, our head on the same cameras](slice-3a-colour.jpg)

![Our head: full face, three quarters, profile](slice-3a-colour-views.jpg)

![In the game: peace, anger, line, back view](slice-3a-ingame.jpg)

### Work completed

Tools lie in [`skin/`](../2026-11-hero-head/skin/) head notes; the first two circles of the skin, in [`skin.md`](../2026-11-hero-head/skin.md).

- **The full model has got a new head.** Head stretched on the bald model, and the color, hair and beard are taken from the full. `place_ref.py` it puts the full model on the concept in the same way: the scale of 0,989 and the shift to 1,7–2 mm. After that, the forehead of the two models diverges on average by 0,8 mm, the nose and cheeks by 1,1 mm.
- **The tone of the model is brought to the concept** — [`tone_ref.py`](../2026-11-hero-head/skin/tone_ref.py). The color at the tops of the model is darker and richer than the picture with which it is made: forehead 166/109/85 vs 184/126/104. In front of the curve is selected for each channel.
- **Skin color** — [`bake_ref.py`](../2026-11-hero-head/skin/bake_ref.py): texel takes the color of the nearest points of the model. The eye band and eyebrows are taken from the concept, the front view: the generator sculpts the eyes half-closed, and the eyelids of the head are stretched along the lines of the concept century.
- **beard** — [`beard_shell.py`](../2026-11-hero-head/skin/beard_shell.py). On the shaved chin, the full model beard stands above the skin at 5 mm on average and up to 12 mm, its silhouette cannot be taken with paint. Shell - a copy of the triangles of the skin of the lower face, brought to the surface of the beard by rays from the middle of the jaw; edge cuts down. Unloading binds the shell to the skin: it follows 50 forms of facial expressions.
- **Hair** — former `hair_cut.py`: hat and tail, hard part.
- **Unloading** — `export_test_head.py` with a `--hair` key and `--beard`. Forms of facial expressions and blinking are transferred in shifts, like the former head.

### Figures

| Merca | Value |
|---|---|
| Color on the leaf, concept / our head: forehead | 189/132/110 and 191/134/107 |
| cheek | 165/110/85 and 160/108/86 |
| beard | 93/68/50 and 89/70/55 |
| Skin map | 4096 px,  3,0 million Texels, 75 % taken from the model, the rest filled from neighbors |
| beard | 509 vertices, 846 triangles, 50 shapes |
| Hair | 9 453 vertices, 18 220 triangles |
| Head in play | `head.glb` 7,4 MB, 9 parts, 67 forms of face |

### Weak spots on the steps

That's the end of the stage 0. The most common marriage is the 5 step and 4.

| Step | It's bad | What heals |
|---|---|---|
| 1. Concept | Bald appearance fills the contour of hairstyle with the skull | stock under hair in the prompt and `skull_check.py` - made |
| 2. Dense model | Eyes half closed; the beard is not sculpted and shaded; hair is a torn layered shell; darker than concept; round-trip; model stands by its own boundaries | eye incision and eye band - from the concept; tone and staging - done; hair and beard from the model are only suitable as temporary |
| 3. Stretching | Ears are thinner and more area than the concept and stand on hand dots; patching left-eye; the forms of facial expressions are shifted |  2 (ears) and 1 (deformity transfer) |
| 4. Skin | In color remained the light of the concept: shadows under the eyebrows, nose and lip. The band of eyes reads slightly darker than the face, at the temples its edge is visible. No normal card. The neck of the head and body of the original are of different colors, the seam is visible |  3 stage: color without light, normal, general neck and body tone |
| 5. Hair and beard | Hair cap - helmet with smeared texture, behind the ears tears, at the tip of the tail gray spots of the shirt, 18 thousand triangles. Beard - soft shell with a dark bottom and a hard edge |  4 stage: hair shader and card library |
| 6. Build | Nine teams with hands. Hair differs from skin in color, the thresholds are removed from this model: for black, light and gray hair, they are not suitable | stage 5; separate hair and beard in shape - where the full model stands above the bald |
| 7. In game | Under the torch, the face is darker and grayer than in the Blender; flatbeard | skin-and-hair shaders |

Find for the step 6: dark bottom of the beard color threshold took for a gray shirt, and the beard broke off on the chin. The difference between the two models - bald and full - separates hair without rapids in color; it's the next way.

## Commands

Form:

```
W=~/.local/share/gothic-ai/mpfb/work; D=$W/regb3a; F=reports/content/2026-11-hero-head/fit; S=scripts/content/npc
PY=~/.local/share/gothic-ai/mpfb/venv/bin/python; MP=~/.local/share/gothic-ai/mpfb/venv-mp/bin/python

python $F/cutout.py bald.png views/view00_azim000.png 0 0 887; python $F/cutout.py bald.png views/view01_azim090.png 887 0 887
scripts/content/mesh3d/run-mesh3d.sh --model pixal3d --views views --seed 1 --min-free-mib 21000 --max-downtime 1500 --authorization <метка>
blender -b $W/fit3a/base/fit.blend -P $F/reg/reg_export.py -- raw.npz $F/params-3a.json $D
$PY $F/reg/concept_frame.py $D $F/params-3a.json front.png profile.png
$PY $S/place_ref.py $D $F/params-3a.json raw.npz front.png profile.png
$MP $S/face_points.py $D/points concept_front=$D/concept_front.png tmpl_front=$D/lm_mpfb_front.png
$PY $F/reg/lm_pick.py $D $F/reg/picks-3a.json $F/reg/lm_fixed.json 5.8
$PY $S/auto_targets.py $D $D/lid_chains.json $D/points/concept_front.json $D/points/tmpl_front.json $D/lm_fixed.json $D/lm_fixed.json 5.8
$PY $F/reg/reg_solve.py $D $F/reg/sched9.json
```

The detector lives in a separate environment `venv-mp` (`uv pip install mediapipe`), the model `face_landmarker.task` (3,7 MB) - in the `~/.local/share/gothic-ai/models/mediapipe/`.

Color, hair, beard and unloading (`K` – folder of a circle, `R=$W/regc3a` – stretch, `F3=$W/regf3a` – staging of a full model, `RAW` — `raw.npz` – full model):

```
H=reports/content/2026-11-hero-head; M="--place $F3/place.json --tone $F3/tone.json"
$PY $S/place_ref.py $F3 $H/fit/params-3a.json $RAW front_ref.png profile_ref.png   # ref.npz full model, views.json and hair concept frames
$PY $H/skin/tone_ref.py $R/views.json $H/fit/params-3a.json $RAW front_ref.png $F3/tone.json --place $F3/place.json
blender -b $R/c1/reg.blend -P $H/skin/dump_uv.py -- uv.npz
$PY $H/skin/beard_shell.py uv.npz $R/groups.npz $R/views.json $H/fit/params-3a.json $RAW $K 1024 $M
$PY $H/skin/bake_ref.py uv.npz $R/groups.npz $R/views.json $H/fit/params-3a.json $RAW <кожа MPFB>.png $K 4096 $M \
  --offsets $K/beard.npz --front front_ref.png $R/lid_chains.json
$PY $H/skin/hair_cut.py $R/views.json $H/fit/params-3a.json $RAW $K 2048 $M
blender -b $R/c1/reg_sub.blend -P $H/skin/render_skin.py -- $R/views.json $K/skin.png $K s \
  $K/hair.npz $K/hair.png $K/beard.npz $K/beard.png --eye eye.png
$PY $H/skin/likeness.py $R/views.json $H/fit/params-3a.json $RAW front_ref.png profile_ref.png $K $K/likeness.jpg $M
blender -b $W/probe.blend -P $H/mpfb/export_test_head.py -- <каталог контента> --hero $R/c1 $R eye.png \
  --skin $K/skin.png --brows brows_none.png --hair $K/hair.npz $K/hair.png --beard $K/beard.npz $K/beard.png
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen JIVAT_CONTENT=<каталог контента> \
  scripts/bench.sh scripts/bench/hero-head.bench <папка клипов>
```
