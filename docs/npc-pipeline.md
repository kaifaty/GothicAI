# NPC pipeline from concept to in-game facial animation

Status: plan, 2026-11-10. The user asked for a scheme by which NPC gets into the game on the concept picture immediately with facial animation, and told him to start. Work on the species -- y Claude ([rule](../AGENTS.md)).

The format for external viewing and the stages of game import are described in [character-play](character-tool-plan.md).

Frameworks - user decisions 2026-11-10:
- the instrument is based on what has already been written for the hero's head;
- hair - strands on cards with a shader of hair, not a stucco volume;
- automation is built for hundreds of faces: the more automated, the more unique NPC;
- free and Local Tools; there are no paid services with a head charge.

## How it works now

Offline build comes as a Python package `character-tool`. In the source catalog, you can call `character-tool head` for the head, `body` for body and clothing, `anim` for skeletal movements and `face` for facial expression tracks. ICT-assembler (`build_ict_head.py`, `ict_export.py`) b supports the export of any NPC (`--instance`, `--slug`), reduction of the neck joint by body texture (`--body-tex`), skin tagging for SSS (`"skin": true`) and safe installation in working content by merging indexes (`head_install.py [--characters-only]`). [Installation, examples and external data](../character-tool/README.md)

The pass through: the head of the 3a [squatted](../reports/content/2026-11-npc-pipeline/README.md) hero and stands in a game with facial expressions, in the test catalog of content. The shape of the face is put without manual points; color, hair and beard removed from tight model as temporary. Head on the folder of the concept collects [team](../reports/content/2026-11-npc-pipeline/build.md) `build_head.py` – from frames of the concept to the head with strands in the content catalog, reconciliation sheet and measurements, without manual dots; dense models it generates on `dev-ubuntu` at the user's permission, only the hero can unload. The color of the strands and iris she removes from the concept. What's there:

| What | Location | State |
|---|---|---|
| Hero's head in the game: parts, 67 forms, facial expression profile | [`own-content.md`](own-content.md), [head-note](../reports/content/2026-11-hero-head/README.md) | work; head of the through passage - with skin, hair and beard, waiting for the user's assessment |
| Facial expressions in the engine: `FaceRig`, eyes, blinking, gestures, face by sound | [head-plan](../reports/content/2026-11-hero-head/engine-plan.md), [Audio2Face](../reports/content/2026-11-hero-head/audio2face.md) | it works for any head on the same grid |
| Traction of the head MPFB on a dense model | [`fit/reg/`](../reports/content/2026-11-hero-head/fit/reg/), [`scripts/content/npc/`](../scripts/content/npc/) | it works on a bald model: the point of the eyelids and mouth puts the detector, the model is put on the concept by the contours of whole species; data - all skin of the model to the gate, the fabric is separated by color; ears - at the edge points (`ear_points.py`) or at the hand; the lines read from the very concept (`eye_lines.py`); after stretching, the relief of the model (folding, eyebrow) is transferred to the tops (`head_relief.py`), then the outline of the head is placed on the contour of the concept ([shape-measurement](../reports/content/2026-11-npc-pipeline/shape.md), [creases and eyes](../reports/content/2026-11-npc-pipeline/likeness.md)) |
| Forms of facial expressions Mark on the head | [`shapes/`](../reports/content/2026-11-hero-head/shapes/), [analysis](../reports/content/2026-11-hero-head/face-shapes.md#mark-shapes-in-play-2026-11-13);  `shapes` step of the assembler on the `"shapes": "mark"` key to `npc.json` | works on the hero 3a and head Wine: the reference points of the mouth, chin and eyelids coincide with Mark, skin in 1,0–1,2 mm from the skin Mark, eyelids do not enter the apple; face profile is recalculated under the size of the forms; heads with NVIDIA data are out git |
| Dense model by type of concept | Pixal3D on `dev-ubuntu`, `scripts/content/mesh3d/run-mesh3d.sh` | work; model carries color at the tops |
| Skin color with a dense model; hair and beard layer between head and full model | [`skin/`](../reports/content/2026-11-hero-head/skin/) head-notes, [`scripts/content/npc/hair/`](../scripts/content/npc/hair/) | the color of the concept is still the light of the concept. The full model is placed on the head on the open face, the scale is on the contour of the head with hair on the concept (`place_face.py`). Hair – where the full model is above the scalp at 3 mm; tail shaped (`hair_layer.py`); strands fill the layer to its surface (`groom.py`). Beard - the same layer above the skin of the lower face (`beard_layer.py`); it grows where the skin map is in hair color ([measurement](../reports/content/2026-11-npc-pipeline/shape.md#4-and-5-steps-hair-and-beard-layer-between-head-and-full-model-2026-11-13)); brows - [hair-paper](../reports/content/2026-11-npc-hair/brows.md) on the eyebrow concept |
| Skin material for play and head cut at the neck | [`skin_material.py`](../scripts/content/npc/skin_material.py), [note](../reports/content/2026-11-npc-hair/skin.md) | sample on the hero 3a and the second person: the light of the concept is removed from the color map, head color on the skin of the body (brightness and shade), color transition at the cut, roughness in the areas of the face inside the strip where the engine extinguishes the glare ([sun-skin](../reports/content/2026-11-npc-hair/skin-sun.md)), in the map of normals - the relief of the bald model is smaller than the faces, folds in color and pores, wrinkled skin is rougher; cut-off - the plane at the bottom of the original head;  0,66 rough skin accepted by 2026-11-13 user, rest awaits evaluation |
| Shaders of skin, eyes and hair, bones for hair |  7 and 8 steps of the head engine plan | no; hair-cut [chosen](../reports/content/2026-11-npc-hair/README.md) |

Limitations: no levels of detail of the head, mixing forms goes to CPU, heads NPC are listed in `characters.json` one by one.

## Principle

NPC — set, not a separate model: face shape, skin, hair, beard, body, clothing, voice. Grid, sweep, facial expressions, eyes and teeth all have the same - this is **pattern**. All facial animation is done for the template once, the new head gets it without handmade.

Similarity to the concept is determined by waning: silhouette with hair and beard, color, facial proportions, small shape. The 3a head circles were coming from the end, so the order of work below starts with a through passage, rather than with the accuracy of one step.

## Scheme

| Step | What's going on | Than | There is? |
|---|---|---|---|
| 1. Concept | Views of the front and side in two sets: full image and the same face bald, shaved, with a neutral expression | `image_gen` | yes |
| 2. Dense shape | Dense model for each set of species: bald gives a skull and jaw, full - color, hair and beard | Pixal3D on `dev-ubuntu` | yes |
| 3. Stretching | The pattern sits on a bald model on the supporting points of the face, the forms of facial expressions are adjusted to the proportions | tool | form - yes, facial expressions - shifts |
| 4. Skin | Color baked from a dense model into a pattern sweep; from it - the material of the game: tone on the body, roughness, normal | patron, `skin_material.py` | color and material - sample; normal with a dense model - no |
| 5. Hair and beard | Hairstyle and beard from a library of cards tied to a template; color - from the concept | library |  [card-hair](../reports/content/2026-11-npc-hair/cards.md) on the surface of the hair of a dense model; beard - cutout from model |
| 6. Assembly and inspection | One team collects a head, calculates the measurements of marriage and puts a sheet of reconciliation with the concept on one camera | `build_head.py` | yes; unloading any NPC except the hero |
| 7. In game | Face by sound, look, blink, gestures | engine | yes |

## Stages

Each stage ends with what is visible to the user. Acceptance of the view - through his eyes: a checklist on the concept camera and a video from the game.

### 0. A through-the-curve passage on the hero 3a

All seven steps in the simplest form on one head. The goal is not quality, but list: which step brings the most marriage.

- "Bald" 3a species via `image_gen`; check that the person is the same.
- A dense bald model; stretching the pattern on it with automatic face points.
- Color - baking with a full model; hair and beard - temporarily cut out of it, to the library.
- Briefing sheet and clip in game.

Ready when you have a head in the game and a list of weak spots by step. Passed 2026-11-10: [list](../reports/content/2026-11-npc-pipeline/README.md#weak-spots-on-the-steps). Most marriages are given by hair with a beard and light of the concept in skin color.

### 1. Template

It is done once and does not change without a reason.

-  Mark shapes on a pattern grid with exact matching at the mouth and eyelids - made by 2026-11-13: reference points of the mouth, chin and eyelid at Mark points, step `shapes` of the assembler.
- Transfer of forms to a new head – transfer of deformation on the same grid, not shifts.
- Eyes, teeth and tongue stand on the supporting points themselves; eyelid doesn't fit into an apple.
- Levels of detail and places of fastening of hair.
- Pattern options for women, the elderly and full - parameters MPFB.

### 2. Handless stretch

- Facial reference points are placed by the detector (MediaPipe Face Mesh, open, several megabytes) on the template renders and the dense model and on the concept itself.
- Marriage measures: distance to the model, twisted triangles, eyelid gap, lip closure, discrepancy of facial points between the concept and the render.

### 3. Skin

- Color with a dense model without baked light.
- Map of normals with a dense model: wrinkles and eyebrows without grid growth.
- A general library of pure skin, under which the tone of the neck and body is adjusted.

### 4. Hair and beard

New to the project, begins with research.

- Engine: hair shader (hashed alpha under TAA, glare along the strand) - step 7 plan head engine; long hair bones - step 8.
- Content: a library of hairstyles and beards on template-bound cards; choosing hairstyle and color according to the concept.
- Shader is needed before the library: without it, hairstyles are not available.

### 5. Assembling by one team

Entrance – the folder of the concept, output – head in the content, entry in `characters.json`, checklist and measurements. Step failure stops assembly with cause. Key key `"shapes": "mark"` in `npc.json` mimicizes the head Mark instead MPFB and the recalculated face profile (step `shapes` after `export`; keyless assembly of the former).

### 6. Package

- Source of faces – heads and textures of NPC original faces: the concept is obtained from them according to one template of the prompt.
- Testing for 5 NPC, then 30. Marriage rate decides how many people make unique.
- Acceptance by levels: story - each separately; name - lists on 20–30 persons; squatting by standards and selectively.

### 7. A lot of head-on engine

Step 9 of the head engine plan: mixing shapes on GPU, levels of detail, loading textures of faces over distance, writing NPC in a packet instead of listing one at a time.

## Procedure

Stage 0 is in its first phase. Two streams down the line:
- **content**: 1 → 2 → 3 → 5 → 6;
- **engine**: hair shader (4), then skin and eyes, hair bones, stage 7.

Hairstyle Library (4) starts when hair shader is adopted.

## Risks and open questions

- **Marriage rate of automation** stage-delayed 6. With a high proportion of unique faces will be less, the rest – a mixture of ready-made.
- **"Bald" species**: on the hero 3a `image_gen` face saved (difference of facial points about 1 mm); not checked on other persons. Removing the hair, he fills the contour of the hairstyle with a skull: the supply for the hair is set in the prompt and checked `skull_check.py`.
- **License Mark**: form - derived from the data of the model NVIDIA, when handing out the game you need a notification on NVIDIA Open Model License. The user decides. The spare set is ICT-FaceKit (MIT), in comparison it is worse on the lips.
- **Memory**: face-size; whether the engine can load textures of characters over distance, not checked.
- **Video card window**: the generator is running on `dev-ubuntu` while the game models are stopped.
- **Off the map**: orcs, beasts and other non-human heads.

## Log

- 2026-12-04 — dynamic 4 zone maps of facial wrinkles for ICT heads ([`ict_wrinkles.py`](../character-tool/src/character_tool/head/ict/ict_wrinkles.py), unittest `test_ict_wrinkles.py`): canonical non-intersecting RGBA-Mask (`forehead`, `glabella`, `crows_feet`, `nasolabial`) + tangent DXT5nm fold map autogenesis `ict_bake.py --compose`export `wrinkle_zones` in `head.face.json` block `"wrinkle"` in `materials.json` (`ict_export.py`). Tested A/B in Khorinis (`JIVAT_WRINKLE_MAPS=0|1`) on 6 emotions (`S_NEUTRAL` diff `0.00`, `S_FRIGHTENED` max `33`, `S_ANGRY` `21`, `S_HOSTILE` `17`, `S_FRIENDLY` `14`, `T_HURT` `23`).
- 2026-12-04 — integration of ICT head with MPFB body (`HUM_BODY_HERO.MDM`), helmets and multi-featured export added automatic concealment of hair / tail / tie under closed helmets and hoods in the engine (`HairHelmet::bodyCoversHead`, `setScalpHidden`, `setHeadPartVisible`, switch `JIVAT_HELMET_HIDE_HAIR=0`; pirated triangular and open armor retain hairstyle, beard/bristles visible in open)helmets, added `head_install.py` (`--characters-only`, `--dry`, unit `test_head_install.py`), support for `--instance`/`--slug`/`--body-tex` and `"skin": true` in `build_ict_head.py`/`ict_export.py`/`ict_bake.py`, lower neck edge removed `OWN_HERO_BODY_MPFB.TGA`.
- 2026-12-04 — completed completely free NVIDIA Mark Fipeline of the hero's head on **ICT-FaceKit (MIT) + 3-gram Blender 5.3 Hair Curves** ([report](../reports/content/2026-12-04-ict-hero-head/README.md)):  `character-tool/src/character_tool/head/ict/{ict_io,ict_fit,ict_bake,ict_export,groom_shell,hair_curves_groom,facial_hair,build_ict_head}.py`, 3D-baking PBR-cards of the oral cavity (`teeth{,_orm}`, `tongue{,_orm}`), 7-disc dynamic tail (`9 421` strand, 16 coherent guides) with static scalp/back of the head and `SkinAttached` bristles/beard/eybrows. Tested in Khorinis on live speech Audio2Face v3.0 (`lips corr = 0.91`, `0%` Lip Fly, `0.00°` Eye Flight,) 6 Emotions and Tail Movement.
- 2026-11-22 — the sleeves and their sleeves are set in place `character-tool`. Previous script paths saved for existing recipes and test benchs. [Management](../character-tool/README.md)

- 2026-11-10 — plan accepted.  3a head after stretching and first texture rejected by the user: not similar to the concept. Review of ready-made tools: paid rejected, free "picture → head with facial shapes" was not found.
- 2026-11-10 —  0 stage, face shape: "bald" 3a species, dense model, stretch with detector points ([report](../reports/content/2026-11-npc-pipeline/README.md)). The profile contour converged with the concept twice as close as the previous one (3,0 vs. 7,1 mm). Found a solver error, which was in the previous circles: the model generator normal look inward at 42 % of the surface, and the data there were discarded. Hair Shader proposed by a separate session.
- 2026-11-10 — user rejected the shape: the skull is too high, there is no room for hair under the hairstyle (3,4 mm on top). Bald appearance redesigned with the requirement of stock under the hair, added a measure `skull_check.py`; skull of the eyes 104 mm instead of 118 ([report](../reports/content/2026-11-npc-pipeline/README.md#skull-under-your-hair-2026-11-10)).
- 2026-11-10 — stage 4: [card-testing](../reports/content/2026-11-npc-hair/README.md). Selected: cards in the common G buffer with hashed alpha under TAA,  R/TT/TRT glare over Karis, direction of strand - angle in `orm.b`, sign of hair - bit 4 clues. A straight passage is not good: there are no lamps in it. Six steps with reception by clips at three lights; the shader is waiting for the user to read.
- 2026-11-10 — user assumed skull height. The 0 stage is passed before the game: the full model is put on a new head and brought to the tone of the concept, the skin color is baked, the beard is made with a shell over the skin and follows facial expressions, hair – a hat; head unloaded and filmed in play ([report](../reports/content/2026-11-npc-pipeline/README.md#color-hair-and-beard-head-in-play-2026-11-10)). Weaknesses are painted by step; hair should be separated from the skin by the difference between bald and full models, not by color.
- 2026-11-10 — the user chose the next step hair and deflected eyebrows on clips of the 1 shader step: MPFB cards give a line. [Eyebrow research](../reports/content/2026-11-npc-hair/brows.md): eyebrows - hairs in the skin map by contour, thickness and eyebrow color of the concept (`brow_paint.py`), later a rare layer of cards on the shader of hair.  3a head test shot in game.
- 2026-11-10 — user took eyebrows as a basis.  2 step of hair shader: [first-card hairstyle](../reports/content/2026-11-npc-hair/cards.md) - atlas of strands from Blender and layout of 320 cards on the surface of the hair model of the generator; shot in a game with 0,5 threshold and hash of a step branch 1. Received by the user by clips.
- 2026-11-10 —  4 stage, hair, [step 1](../reports/content/2026-11-npc-hair/README.md#step-1-how-to-do-it): hashed alpha of their `MASK` from glTF under TAA (hero's eyebrows and eyelashes), switch `-hashalpha 0`;  `hair-clips.bench` clips at three lights, the place of `face` at `perf.sh`. The user received a hash on clips of hairstyles on cards (" 0,5 | hash threshold").
- 2026-11-10 — the user took the hairstyle on the cards and hash and asked for a glare.  3–4 hair shader steps: hair sign in material (`hair: true`), direction of strand in G buffer, glare in Karis in sun aisles and lamps ([done](../reports/content/2026-11-npc-hair/README.md#34-steps-how-to-do-it)); videos of "former light | glare" at three lights — `hair-light.bench`. Received by the user by clips.
- 2026-11-10 — user rejected the look of hairstyle on cards and glare. [Analysis and review of hair technology](../reports/content/2026-11-npc-hair/quality.md): bad atlas without hairstyle source and lack of self-shading; offered hairstyle strands in Blender and strands in the game with ribbons. Decision by the user.
- 2026-11-10 — users choose strands instead of cards.  1: [strand-hair](../reports/content/2026-11-npc-hair/groom.md) — `groom.py` builds ~90 thousand hairs over the measured hairstyle surface, `groom_render.py` renders the reference in the hairstyle Cycles. There's no strands in the game yet.
- 2026-11-11 — user took the form of hairstyle strands. [Beard, mustache and hair bristles](../reports/content/2026-11-npc-hair/beard.md): `beard.py` grows ~12 thousand hairs by color of the skin map and beard indentations of the generator model; the seams gave a beard shell, "dirty" - the painted bristles under it. The standard in Cycles, in the game of the beard the former.
- 2026-11-11 — user adopts a beard.  2 strand step: [strand](../reports/content/2026-11-npc-hair/strands.md) — `groom_export.py` writes a strand file with baked self-shading the engine draws them with tapes to the camera in a common G buffer (`characters.json` → `groom`, material `strand: true`). Shots and clips of the hero at the torch, sun and candle. Next – the price of the frame and levels of detail, beard on facial expressions.
- 2026-11-11 — users ask why the face in the game is worse than the render; [analysis](../reports/content/2026-11-npc-hair/strands.md#why-the-face-in-the-game-is-worse-than-the-render): sun behind the back in frames test bench, black shadow engine, skin without material, head darker than body. On "skin and joint" - [skin-skin](../reports/content/2026-11-npc-hair/skin.md): `skin_material.py` adjusts the tone of the head to the skin of the body, makes the transition of color at the cut, roughness map and map of normals; the head is cut by a plane at the bottom of the head of the original instead of a horizontal with a jagged edge; the hair test bench removes and face in the sun. Shadow and engine exposure untouched.
- 2026-11-11 —  3 strand step, freeze: [frame-price](../reports/content/2026-11-npc-hair/cost.md). One head with strands - 1,5–2,6 ms RTX 3080 graphics card and more than half of the frame rate on the video Mac; the price comes from the number of smacks and shadows, not from pixels, and with distance almost does not fall. For hundreds NPC you need strand counting levels, a rare shadow and a hat in the distance - the next step.
- 2026-11-11 — to "do rare shadows and levels?" the user replied, "Yes, do it.". [Strand detail levels](../reports/content/2026-11-npc-hair/lod.md): the number of strands across the strand on the screen is the beginning of a uniformly distributed list, the shadow is the eighth part of the drawing. The ridges at the face are 0,55–0,75 ms instead of 2,1–2,6, with 1,2 ms - 0,2 ms, in the distance - zero; shadow - 0,1 ms instead 1,0. The user took the form of default levels on the frame sheet and the travel clip.
- 2026-11-12 — step 5, [single-team](../reports/content/2026-11-npc-pipeline/build.md): `build_head.py` passes 16 steps in 14 minutes on Mac and skips finished steps. On the head, 3a repeated the adopted head, and without manual files (`auto_params.py`: a frame of the concept by the detector and silhouette, ears without dots) collected it no worse: the face points from the concept average 1,5 mm vs. 2,4, the inverted triangles 48 vs 78.
- 2026-11-12 — [second-person](../reports/content/2026-11-npc-pipeline/build.md#circle-b-second-person-2026-11-12) assembled by one team with model generation. Shape recognizes. Hair and eye color sewn under 3a, skin stained from model light - list of marriage steps in note.
- 2026-11-12 —  5, [concept](../reports/content/2026-11-npc-pipeline/build.md#hair-beard-and-eye-color-from-the-concept) step: `colour` (`concept_colours.py`) step takes the color of each strand and iris off the concept instead of the scale and eye map 3a. In the second person, the hair became dark with gray instead of red, the eyes - brown.
- 2026-11-12 — [shift](../reports/content/2026-11-npc-pipeline/shape.md): on the second face measured by the steps where the form leaves. The face and skull are transferred from the model to 0,2–0,4 mm; ears and corners of the jaw are not reached (in the face the head below the eyes is already a concept at 15–22 mm); hair, beard and skin color were with a shift of 15 mm due to an error of the collector - corrected, face reassembled. Measurements of form — `shape_report.py`.
- 2026-11-12 — [step 2 of form transfer](../reports/content/2026-11-npc-pipeline/shape.md#step-2-stretching-all-over-bald-head-made-2026-11-12): stretch pulls to the bald model the entire scalp, ears are placed on automatic points of the edge (`ear_points.py`), hairstyle does not fall on the ears. Width of the second face in face - in 0–2,4 mm to the side of the model; it was already 15–22 mm.
- 2026-11-13 — [ 4 and 5 form transfer steps](../reports/content/2026-11-npc-pipeline/shape.md#4-and-5-steps-hair-and-beard-layer-between-head-and-full-model-2026-11-13): the hair and beard are taken between the head and the full model, with no color thresholds. The full model is placed on the head on the open face, the scale - on the contour of the hair on the whole types of concept; tail shaped; strands. Second-person contour with hair – average 2,2–2,3 mm from concept instead of 4,6–6,9. Opened: head in profile on 2 mm less than the concept, because the frame of the production of the model cuts the theme and back of the head.
- 2026-11-13 — [ Mark forms on the head](../reports/content/2026-11-hero-head/face-shapes.md#mark-shapes-in-play-2026-11-13): stretch with support on the lips, chin and edges of the eyelids (were 16–21 mm, now the dots coincide, facial skin in 1,0–1,2 mm from the skin of Mark), eyelids and eyebrows from Mark without crease and tear, the skin is not included in the apple. Key `"shapes": "mark"` collector, face profile is recalculated under the size of the forms Mark.
- 2026-11-13 — [ Mark forms, second circle](../reports/content/2026-11-hero-head/face-shapes.md#second-round-2026-11-13): corrected limiter; eyelid slides across the apple, "wide" opens the eye as Mark, a funnel without teeth, symmetrical profile. Step `shapes` of the assembler checks the test `scripts/content/npc/test_build_head_shapes.py`.
- 2026-11-13 — [ Mark forms, third circle](../reports/content/2026-11-hero-head/face-shapes.md#third-circle-2026-11-13): the inside of the lips goes behind its lip - there is no flap in front of the teeth on the jaw; lip-side-down — `lip_inside.py`.
- 2026-11-13 — [step 3 of form transfer](../reports/content/2026-11-npc-pipeline/shape.md#step-3-head-on-the-contour-of-the-concept-2026-11-13): the bald and full models are put on the concept along the contours of entire species, and the new step of the assembler `outline` puts the edges of the skull on the model and the contour of the head - on the contour of the concept. On the second person, the outline of the bald head in 0,6 mm from the concept in the face and in 0,45 mm in the profile (were 1,3 and 1,7), the lower chin and lower lip were on the concept (were on the 4 and 2–5 mm behind). The head of 3a hero was not reassembled.
- 2026-11-13 — [creases and eyes](../reports/content/2026-11-npc-pipeline/likeness.md): the user notices a loss of similarity after transferring to 3D. The stretch covered the folds already on the edges, the eyelids were placed according to the difference between the two readings of the detector, the iris of the pattern was one for all. Step `relief` brings the relief of the model to the tops and the map of normals, eyelids and iris are taken from the concept. On the second person, the opening of the 5,3 → 6,5 mm (concept 6,6),  12,4 → 10,4 mm, nasolabial fold 2,1 → 0,97 mm from the model. The game's untested.
- 2026-11-13 — [second-person](../reports/content/2026-11-npc-pipeline/likeness.md#in-game-2026-11-13):  `npc-head-look.bench` scenario, torch and sun shots with control. Shape and eyes hold; the stains of the new stains are stained with stains. Found and untouched: tone and gloss of the scalp in the sun against the body of the original, cut at the neck.
- 2026-11-13 — [sun-skin](../reports/content/2026-11-npc-hair/skin-sun.md): the head was pale pink over the orange neck of the body. Reasons for experience with copies of content: map shade, concept light in the map (forehead 1,86 times lighter cheek), glare in full force. Skin step removes light from the map, reduces color with the body through the channels, roughness 0,66. Engine light in shadow and skin shader untouched. Dark spots on the face in the shadows were [mistake SSAO](../reports/engine/2026-11-13-ssao-behind-camera/README.md), corrected the same day. Checkup footage to 2026-11-13 was stretched in brightness by test bench overlay; [play-count](../reports/content/2026-11-npc-hair/skin-sun.md#recalculation-at-this-exhibition) the stain was confirmed, and the forehead was stretched out. [The Roughwood Ladder](../reports/content/2026-11-npc-hair/skin-sun.md#the-roughness-ladder-at-this-exposition) reshot of the game: 0,66 confirmed and accepted by the user.
- 2026-11-14 — [ 3a hero's head reassembled](../reports/content/2026-11-npc-hair/skin-sun.md#head-of-3a-hero-with-accepted-skin) current collector with adopted skin: head and neck in the sun of the same tone, forehead converged with neck, cheeks redder neck on 0,08–0,12 on green. Together with the skin, the relief, color of hair and eyes, beard changed; waiting for the user's evaluation. Collector: `measures` and `shape` steps get the frame parameters file clearly - on the head with manual `params` they fell.
- 2026-11-14 — [Blender play](../reports/content/2026-11-npc-pipeline/likeness.md#blender-the-game-why-the-head-looks-different-2026-11-14): the user asked why the head in the game does not look like a similarity sheet. The engine draws the same head; the difference is given by a close-up lens (38 cm), hard light without filling shadows, the original map of the skin on the sheet, the scale for the beard and the body.  `npc-head-sheet.bench` script takes its head off in sheet frame.
- 2026-11-14 — [similarity sheet draws game's skin map](../reports/content/2026-11-npc-pipeline/likeness.md#leaf-draws-games-skin-map): by the user. Skin step writes `skin_sheet.png` - head as in the game, neck and shoulders of the Blender body color of the game;  `sheet` draws it instead of a map to the skin step. Game files are not changed. The sheet now shows and flaws of the game card: points of shadow near the hairline on the back of the head.
