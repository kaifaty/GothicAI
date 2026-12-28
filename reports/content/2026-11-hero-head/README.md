# Hero's head

Status: research, 2026-11-05. The user chose to start improving the hero from the head. This is the first character of the project: the 5 [schedule](../../../docs/graphics-plan.md) stage and the first step of the phase 3 [play](../../../docs/own-content.md#stage-3-people). The head design – [intent.md](intent.md), concept — [concept.md](concept.md).

Target: A head that is recognized as Nameless, made modern. It has real volume, hair, eyes, skin and facial expressions, and the skeleton of the original and all our systems remain as they are.

## Original

![Original: full face, three quarters, profile, back, from behind, from behind;  VISEME 7 and 15, eyes closed, anger, friendliness](original.jpg)

 [`render_original.py`](render_original.py) removed from imported base.

| What | Number |
|---|---|
| Mesh | `HUM_HEAD_PONY.MMB`: 294 triangle (262 head, mouth 20, teeth 12), 156 vertices |
| Size | 27,3 cm high, 19,9 cm wide with ears, 30,7 cm deep with tail |
| The hero's face | `HUM_HEAD_V18_C0`, 256 × 128 (`FACE_N_PLAYER` = 18 scripted).  `HUM_MOUTH_V0` 128 × 128 mouth, teeth `HUM_TEETH_V0` |
| The hero's body | `HUM_BODY_NAKED_V8_C0` (`BODYTEX_PLAYER` = 8). The neck is not in the head, it gives the body, so the color of the skin on the seam determines the body |
| Mimicry | 10 morph animations: `S_NEUTRAL`, `S_FRIENDLY`, `S_ANGRY`, `S_HOSTILE`, `S_FRIGHTENED`, `S_EYESCLOSED`, `R_EYESBLINK`, `T_EAT`, `T_HURT`, `VISEME` (16 frames from closed mouth to open, 56 vertices) |
| Hair, eyes | texture. Tail - a flat triangle at the back |

**Head shared.** `Hum_Head_Pony` is in 46 calls scripts: the hero and about 45 NPC. Faces differ only in texture. Six male heads (`BALD` 288, `FATBALD` 145, `FIGHTER` 97, `THIEF` 48, `PONY` 46, `PSIONIC` 40) share one face layout. Substituting `HUM_HEAD_PONY` by name would change the head with all of this NPC. Therefore, the new head is tied to the hero, not to the name of the mesh.

 `V18` (sRGB, 256 × 128) – limiters, not the target:

| Place | Colour |
|---|---|
| forehead | `#c09679` |
| cheek | `#b28767` |
| nose | `#b79379` |
| lips | `#724e44` |
| vertex | `#5c4b2d` |
| temple-hair | `#463825` |
| beard | `#7e5c4a` |
| mustache | `#5e4535` |

Eyes gray-blue. The texture of the light is drawn from above: shadows under the eyebrows and nose, at the wrinkles of the forehead.

## The standard: what is the head in life

- **The size of the adult male head**: length (from nose to head) about 19,5–20 cm, width about 15–15,5 cm, height from chin to crown about 23 cm. The original 27 cm in height, but with hair and lower jaw under the seam of the neck. We compare the sizes on the model by skull, not by box frame.
- **Eyes eye**: apple about 24 mm, iris about 11,7 mm. Above the iris is a transparent cornea, at the end of the century - a wet edge. Hence live glare: an eye without glare and without movement looks dead.
- **Skin** transmits light: red is scattered by a few millimeters, blue - less than a millimeter. Therefore, the boundary of light and shadow on the face is soft and reddish, and the ears and nostrils glow against the light. Without scattering, the skin looks plastic, with excessive - waxy.
- **Hair** — thousands of strands with two glares: white and colored, shifted to the root. Slicked back hair, tightened into the tail, lie in strands in the shape of the skull and do not hold the shape of the cap.
- **Facial expressions are checked in motion**: blinking, eyes that look at the interlocutor, mouth by sounds. You can't see if the head's still alive.

## How other projects handle this

- **MetaHuman** (Epic): head LOD0 – near 24 000 vertices, 669 blends and 713 bones;  LOD7 remains 130 tops ([specification LOD](https://dev.epicgames.com/documentation/en-us/metahuman/platform-support-and-lod-specifications-for-metahumans)). Rig thinks RigLogic, we don't have it. Since June, 2025 MetaHuman can be used in other engines ([CG Channel](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/)), but the face is made in Epic tools and under their license. For us, it is a reference point of scale, not a source.
- **Playing practice**: the hero’s head – tens of thousands of triangles, textures 2–4K. Skin, eyes, hair and clothing - separate materials ([debate Polycount](https://polycount.com/discussion/174532/optimal-next-gen-character)). The eye is a separate apple, a transparent cornea, the edge of tears and a shadow shell at the eyelids. Hair - alpha cards.
- **Mouth to sound**:  Meta 15 forms — `sil`, `PP`, `FF`, `TH`, `DD`, `kk`, `CH`, `SS`, `nn`, `RR`, `aa`, `E`, `ih`, `oh`, `ou` ([OVRLipSync](https://developers.meta.com/horizon/documentation/unreal/audio-ovrlipsync/)). Facial expressions are often given 52 forms ARKit.
- **MPFB 2** (MakeHuman  Blender): parametric body and head. The models he made go under CC0, the code - under GPLv3. It has a set of 15 mouth shapes Meta (`visemes02`), 22 forms Microsoft and 54 form facial expressions ARKit (`faceunits01`) - ready-made shape-keys ([MPFB 2.0.15](https://static.makehumancommunity.org/mpfb/releases/release_2015.html), [survey](https://www.cgchannel.com/2025/03/check-out-open-source-blender-character-generation-plugin-mpfb-2)). This is not a neural network-generator, but a parametric model with a topology for animation. Individual eyes, eyelashes and eyebrows are also there. Before working, check the conditions of the Assets sets.
- **Gothic Remake** (Alkimia): the new Nameless was scolded for pretentious appearance, the face was called faceless. The developers asked fans not to be angry and repeated that it is the same hero ([FictionTalk](https://fictiontalk.com/?p=4439), [Steam](https://steamcommunity.com/app/1297900/discussions/0/5350815203285798391)). Sources: forums and columns, i.e. opinions, not surveys. But the trap is clear: the hero ceases to recognize.

Pitfalls:
- **"Sinister Valley"**: realistic face with poor facial expressions looks worse than rude. So eyes and facial expressions go into the pilot, not put off.
- **Glossy clean skin** — "Person of advertising"and not a convict from the colony. You need dirt, tan, bristles and wrinkles, as in the texture of the original.
- **Waxy skin** scattering.
- **Card hair flickering** non-aliasing. Now we have TAA, but the clip will check.
- **Neck suture**: the color and normality of the head and body should converge, and the body is still original.
- **Hair and helmets**: in heavy armor (`ARMOR_PAL_H`, `ARMOR_DJG_H`) the helmet enters the armor mesh. The swelling tail can pass through it.

**Forms of facial expressions from other persons** — [comparison of MPFB, ICT-FaceKit and Mark from Audio2Face](face-shapes.md): the net and head shape remain of MPFB, the ARKit forms are transferred from another person.

**Facial gestures and leakage when lying** — [research](face-cues.md): doubt, grin, flash of eyebrows and a short break of real feeling over the face in sound; gestures model puts marks in the text of the lines, as the mood.

## Our engine's capabilities

Code-checked 2026-11-05.

| What | Like now | Gap |
|---|---|---|
| Head | `Npc::setVisualBody`  `<head>.MMB` with face and teeth numbers. Texture of the face - a variant of the name `_V<n>_C<c>` (`Resources::textureVariantName`). The head is sitting on the bone `BIP01 HEAD` | new head only for the hero: the path of substitution is not by name of the mesh |
| morphos | `T_MORPH`, morph on GPU (`vertex_process.glsl`): up to 4 layers simultaneously (`MAX_MORPH_LAYERS`), between animation frames - interpolation. Only positions morph | normals do not morph: on the open mouth and in the grimace, the light will remain from the neutral face |
| Your smudge | glTF 2.0 static substitutions by name (`gltfmesh.*`, `gothicglb.*`). The material carries a map of normals and ORM, light GGX |  glTF morph targets are not readable. The mesh of the head skinning does not require: it is hard on one bone |
| morgania | `EyeBlink` it starts `R_EYESBLINK`, does not blink at `S_EYESCLOSED` | — |
| Lips | `LipSync`:  `VISEME` is selected by the volume of the syllable, the mouth closes in pauses | no-sound. Does the hero's lips move when the player speaks |
| Looking | `Gaze` turns his head, then his chest and his belt, and "eyes aside," when NPC thinks, that's also a head turn | there are no bones or eye meds: the eyes do not move themselves |
| Skin | there is no shader: its materials are GGX, originals - Lambert | no scattering under the skin |
| Hair | — | there are no hair cards with anisotropic glare. Tissue (`ClothVisual`) and Jolt are: spring chain for the tail build on them |

## Basis: MPFB 2

Supplied by 2026-11-05 with user permission. Checked out what works in Blender 5.2.0 LTS.

- **Location.** Everything outside git, on Mac, in `~/.local/share/gothic-ai/mpfb/`:
  - `downloads/` — archive;
  - `blender/` —  Blender profile: normal user profile is not affected;
  - `work/` — sample.

  Launch -- with `BLENDER_USER_RESOURCES=~/.local/share/gothic-ai/mpfb/blender`.
- **What's downloaded:**

  | File | Wherefore | Size | License |
  |---|---|---|---|
  | MPFB 2.0.18 | extensions.blender.org, SHA-256 `c075b3e9…2dad` catalogue-checked | 46 MB | GPLv3 (code) |
  | `makehuman_system_assets_cc0.zip` | files2.makehumancommunity.org | 281 MB | CC0 |
  | `visemes02.zip` | there | 0,1 MB | CC0 |
  | `faceunits01.zip` | there | 0,3 MB | CC0 |

  The last two in the archives have no license. CC0 for the entire functional set section is indicated on [kit-page](https://static.makehumancommunity.org/assets/assetpacks/index.html).
- **Installation.** The supplement puts `blender --command extension install-file`. The kits are [`mpfb/install_packs.py`](mpfb/install_packs.py), it first runs the audit of the archives itself MPFB.
- **Testing** — [`mpfb/probe_head.py`](mpfb/probe_head.py)  [`mpfb/render_probe.py`](mpfb/render_probe.py): male about 35 years, European, muscles 0,6. It has `high-poly` eyes, `eyebrow006` eyebrows, eyelashes, teeth and tongue connected to it.

![ MPFB sample: four types; below is viseme_aa, viseme_O, viseme_FF, "distrust," grin, blink](mpfb-probe.jpg)

What the test gave:
- **Forms**: 81 shape-cake.  15 forms of mouth (`viseme_sil`, `PP`, `FF`, `TH`, `DD`, `kk`, `CH`, `SS`, `nn`, `RR`, `aa`, `E`, `I`, `O`, `U`) and 54 form of facial expressions ARKit, and then there's the blinking, the squinting, the gaze with each "eye, and" the (mistrust eybrows down, squints, clenched)lips, the grin and the blinking are all gathered together.
- **Triangles**: head-on neck-joint — 8 706. Separately:
  - eyes - 1 020 quadrangles;
  - eyebrow — 96;
  - eyelashes — 184;
  - tongue — 224;
  - teeth – 3 560, heavier than the rest. They will have to be simplified: the mouth is almost always closed.

  Together, it's on the budget 10–15 thousand.
- **The trap was confirmed**: out of the box face face faceless and young, without eyebrows, squint and heavy jaw. The nameless is given by the parameters of the face MakeHuman (`head`, `nose`, `chin`, `cheek`, `forehead`, `eyes`, `ears`, `mouth`) and manual shape-finding on the concept. I make my own hair, beard and skin.
- **Skin** MPFB it's connected by a `ENHANCED_SSS` shader, but that's only for Blender: our cards will go into the game, and our shader will give the scattering.

## Shape fitting

Accepted concept — 2b ([concept.md](concept.md)). It is made orthogonal types for sculpting: face and left profile, face neutral. Prompt — [`concept/prompt-ortho2.txt`](concept/prompt-ortho2.txt).

![orthogonal species 2b](ortho-2b.jpg)

How's the fitting going ([`fit/fit_head.py`](fit/fit_head.py), [`fit/compare.sh`](fit/compare.sh)):
- MPFB builds a man with facial parameters from JSON ([`fit/params-3.json`](fit/params-3.json));
- clay rendering goes in an orthogonal chamber. Scale - by distance between the pupils: 153 px on the form, 6,15 cm on the model. Eyes are placed on the pupils of the concept, so the beard does not knock the mark of the chin;
- clay is superimposed on the view with transparency 55 %.

The scripts are waiting for `front_ref.png` and `profile_ref.png` species next to them: these are half of `ortho-2b.png`, according to the authors 887 × 887.

![Circle 3: concept, overlay, clay - face and profile](fit-r3.jpg)

![Three Quarters: The 2b Concept and the Clay of the Circle 3](fit-r3-quarter.jpg)

Three rounds:
-  MPFB parameters gave proportions: jaw and neck width, large protruding nose, ear position;
- you need separate goals for both sides: the eyes and cheekbones of MPFB set the goals of `l-` and the scalp `r-`. The script puts both when the name is given without a side, and falls on an unknown name, rather than being silent;
- **character**. In three quarters of the clay is a mannequin: small eye sockets, no overhanging eyebrows, flat cheekbones, no folds at the nose and mouth. This is the trap of "the faceless middle person". Parameters move proportions, but do not mold large shapes.

Next, the sculpting of large shapes on top MPFB. These are my own goals-shifting of the tops in the areas of the face: sockets, eyebrows, cheekbones, nasolabial folds, jawline. They are checked by the same overlay and three-quarter view. Wrinkles and pores will come by map of normals, not geometry.  MPFB goals for mouth and facial expressions remain: these are shifts, and they lie on top of the new shape.

## Generator's standard form

 2026-11-05 user decision: the hero's head can be shaped from the 3D generator, but only as a standard shape. The MPFB head is stretched in the test environmentard, and the grid, sweep, eyes and facial expressions remain her ([AGENTS.md](../../../AGENTS.md)).

Implementation:
- **Entrances.** Two types of concept, `ortho-2b`, with the background cut out. Cuts [`fit/cutout.py`](fit/cutout.py) with a fill from the edges of the frame. A simple key by color knocked out the whites of the eyes and shadows; RMBG not used: he has a license CC BY-NC.  887 px around the same head point on both views. Cameras - [`fit/pixal3d-views-transforms.json`](fit/pixal3d-views-transforms.json): front face, side profile on the left, viewing angle 0,349 and distance 3,119, as in the run of furniture.
- **Pixal3D**, multi-species, `run-mesh3d.sh --model pixal3d --views`, seed 1:
  -  1024, 305 s, peak video memory 16,3 GB, 11 million vertices;
  - the first run fell on a memory shortage: the window stopped only Gemma. Now the runner has `--min-free-mib`, with 21000 he stops and he's got a runner Strands. Both services are working again after the window;
  - the raw grid comes with a +Y up and +Z forward axis, not as written in the `meta.json`.
- **The production.** The standard is placed on the head of MPFB on the same cameras from which the views are taken ([`fit/ref_view.py`](fit/ref_view.py)). Eyes, nose and ears were all on the concept for both.

![From left to right: 2b concept, Pixal3D, MPFB after stretching (circle 4); top three-quarters, bottom full face](pixal3d-wrap.jpg)

What the standard gave: it has everything that the parameters lacked. Overhanging eyebrows, deep-set eyes, cheekbones, nasolabial folds, ears, strands and tail. But the standard is coarser and older than the concept: the wrinkles drawn by the generator were cut into geometry by deep furrows. Therefore, only large forms are transferred from the standard.

**Stretching** ([`fit/wrap_head4.py`](fit/wrap_head4.py)) — four passes, none of them converged:
- from each top of the skin MPFB is a beam along the normal to the standard;
- shifts act only on the visible skin and smooth over the grid;
- the profile and nose became closer to the concept, but the face is still a dummy and the eyes look like glasses.

| Passage | What changed | Outcome |
|---|---|---|
| 1 | mask without eyelids, mouth and beard, 8 steps smoothing | change is barely visible |
| 2 | 3 step, ring of the eyelids | the eyelids went into the eye sockets of the standard, the eyeballs came out |
| 3 | oval ring, eyebrows stretched | boundary of the mask by the eye steps |
| 4 | apples moved back by 9 mm, eyelids stretched | eyes like glasses, little resemblance |

 [`fit/eye_depth.py`](fit/eye_depth.py): The face of MPFB is flat. The cheekbones and skin under the eyes are 8–10 mm ahead of the reference, and the surface of the eye at the reference is 9 mm deeper than the front point of the apple MPFB. Rays along the normal and mask with rings - a rough substitute for normal registration. They do not know where the standard has corners of the eyes, edges of the eyelids and lips, so they tear their face at the borders of the mask.

Further, according to the project rule, not the fifth pass by selection, but the study. Studios do this by light registration (non-rigid ICP, R3DS Wrap) at reference points: corners of the eyes, edges of the eyelids, tip of the nose, corners of the mouth, chin, ears. At the same time, it is worth once to divide the face grid: the head of MPFB has about 2 thousand peaks on the face. The small relief of the standard will go to the map of normals baked from it for scanning MPFB.

## The stretch on the reference points: a study

 2026-11-05 study, after four unaccepted passes by rays.

**Goal.** Head MPFB with its grid and facial expressions receives large forms of the standard: eyebrows, depth of sockets, cheekbones, nose, lips, jaw, ears. The eyelids fit the apple, the mouth close, and the forms of MPFB (blinking, smiling, sounds) work on a new form without tearing.

**How other projects handle this.**
- [R3DS Wrap](https://www.versluis.com/2021/11/r3ds-wrap/), studio standard for stretching the base head on the scan. First set pairs of points "base - scan". [Management Reallusion](https://wiki.reallusion.com/Content_Dev:Scan_to_CC3+_Wrap_Procedures) requires them on the eyebrows, ears, outer edge of the lips (otherwise the mouth is compressed), one in each nostril, on the nasolabial fold, four on the outer and inner edge of each century. Then it goes from hard to soft. Eyeballs and mouth cavity from the stretch are excluded by the choice of polygons and put after: a grille for the new ages or manually. The last step is the brush: relax the net and correct the eyes. A frequent trap from user reports is apples squeezed out of the face after a stretch. It happened in the second passage.
- [Optimal Step Non-rigid ICP](https://shapemodelling.cs.unibas.ch/gravis-literature/publications/2007/CVPR07_Amberg.pdf) (Amberg  2007), etc., is the open basis of the same technique. Each vertex has its own affinity transformation. Stiffness between neighbors decreases in steps: first the head moves completely, to the end - locally. The pivot points pull the most in the first steps. Correspondences at the edge of the standard and with normals in different directions are discarded. Implementation: [MATLAB](https://mathworks.com/matlabcentral/fileexchange/54077-optimal-step-nonrigid-icp), [PyTorch face-patterned BFM](https://github.com/wuhaozhe/pytorch-nicp).  trimesh 5.2 has `registration.nricp_amberg`.
- Small relief scan in the grid is not pulled, it is baked in the map of normals. The grid of the base retains its loops around the eyes and mouth, otherwise the facial expressions break.

**Current implementation.**
- Blender 5.2 s MPFB 2.0.18. Eye assistants (`helper-l-eye`, `helper-r-eye`) and joint groups give reference points on the MPFB side by vertices numbers, without manual marking.
- Forms of facial expressions MPFB (facial targets, vizems, ARKit) are shifts of the vertices of the base grid. As long as the number and order of the vertices are the same, they fall on a new shape. So the grid at the stretch of **non-divisible**: the unit would break all the shapes. Density is needed only for the species, it will give the unit at the output, and the relief is a map of normals. My previous offer to divide the face is cancelled.
-  Pixal3D: 11 million tops, in the right place after the `R` turn and fixed `ref_origin`.
-  Python Blender is not scipy. Therefore, a separate environment `~/.local/share/gothic-ai/mpfb/venv`: numpy, scipy 1.18 and trimesh 5.2 from uv cache, no network. Blender unloads the net and masks to `.npz`, registration is considered in the environment, the result is returned to Blender form `hero_reg`. Ready `nricp_amberg` not take: it does not know the weight on the tops, and we need it. Without rtree, she's still looking for neighbors `cKDTree`. We write our own according to the same formula: stiffness, data with weight on the top, reference points.
- I put reference points on the benchmark on the renders of the full face and profile with a grid. The point in the picture is carried by the beam to the surface of the standard.

**Approach.**
1. Support points, near 40 pairs: corners and two or three at the edge of each century, eyebrows, nose, tip and wings of the nose, nostrils, corners and edges of the lips, chin, corners of the jaw, goat and upper ear.
2. Only the scalp is recorded. Apples, teeth, tongue, eyelashes and eyebrow proxies - no. Data weight is zero at the inner edge of the eyelids and lips, at the nostrils inside, at the beard and hair of the standard (there is the surface of the hair, not the skin). These peaks are rigid, their position is set by the reference points.
3. Stiffness in steps, according to Amberg: from 100 up to 1, weight of reference points from 10 up to 1. In the last steps - the distance threshold (2 cm) and the failure at normal values is greater 60°.
4. Apples are placed after stretching: a sphere with a radius of MPFB so that the edge of the eyelid lies on it with a gap of up to 0,5 mm.
5. The trifle of the standard outside the form, for example, cut wrinkles, does not move the grid: the stiffness of the last step does not fall below the level at which the bands with a width of 3–4 mm cease to pass into the grid.

**Acceptance** — the user's eye on the sheet: the concept 2b, the reference and our head in full face, three-quarters and profile. Separately, the same head with three facial expressions (blinking, smiling, "o"): nothing breaks or fails. Numbers are limiters:
- distance of the skin to the standard: median to 1,5 mm, 95 % to 4 mm;
- gap between the edge of the century and the apple - up to 0,5 mm, without intersections;
- lip-close.

## The stretch on the reference points: the first result

Scripts - [`fit/reg/`](fit/reg/), in order:
1. `reg_export.py`: unloading of MPFB skin and reference, frames for markup;
2. `lm.json`: 36 pairs of reference points, of which 4 on the middle line are themselves;
3. `reg_solve.py`: registration;
4. `reg_apply.py`:  `hero_reg` form and apple shift.

I put points on the benchmark not on its gray grid, but on the concept of 2b, transferred into the frame of the standard. The coincidence of the concept and the superimposition standard is within the pixel, and the eyes and lips on the concept are read exactly. The depth of the point is given by the standard.

![Top down: full face, profile, three quarters. From left to right: 2b concept, Pixal3D standard, r7 stretch, fitting parameters r3](reg-r7.jpg)

From left to right: 2b concept, Pixal3D standard, r7 stretch with one division level in rendering, previous fitting with parameters r3.

**What's transpired.** Heavy eyebrows, deep sockets, wide cheekbones, nose folds, square jaw, ears on 2 see further back and above. Facial skin on average in 0,45 mm from the reference, 95 % - up to 3 mm: the limiter from the note is made. Reference points in average 1 mm from the target. The grid and the number of vertices of MPFB are the same, so the facial expressions form a new head.

**Racks found along the way**, all corrected in `reg_solve.py`:
-  MPFB mouth, vestibule between lips and gums and eye socket lining - part of the skin. In a stretch, affinity transformations carried them through the cheeks on 4 cm. Now they are out of the solution and follow the skin: the mouth - at the nearest peaks, the eye socket - along with the apple;
-  MPFB (`JointCubes`) joint cubes are not included in the `HelperGeometry`. The skin is a group `body`;
- the tops that look inside the head, and folds, where the ray normally rests on the head, data do not receive;
- angular spots on the cheeks - shadows of EEVEE at large polygons. No unit.

**What's not decided: eyes.** Apples are shifted where they put the eyelids of the reference: 5–8 mm back, 2–6 mm up and 3–4 mm to the middle. But the eyelids break when stretched. In soft eyelids (r7), eyes are snapped. With a strong weight of the reference points of the eyelids (r8, r9), the edges of the eyelids fold and pass through the apple: 86–102 inverted triangle against the apple 41.

![Eyes: r7, r8, r9](reg-eyes.jpg)

This is the same trap that Wrap users write about: eyes are repaired separately after stretching. I will not be able to gain weight for the fourth time. Next step: The eye as a separate block:
- the apple, eye socket and eyelids to the edge of the orbit move together, in one shift and scale. The connection of the eyelids with the apple MPFB is maintained;
- registration is only responsible for the skin around;
- the incision of the eye opens with the shapes of the MPFB (`eye-*` and facial targets), rather than a stretch.

## Eyes in a block

The solution is the 2026-11-05 (user"solution Yes, make eyes"). Scripts lie in [`fit/reg/`](fit/reg/), launch — `reg_solve.py <папка> sched7.json`.

1. **Incision shape - targets MPFB.** The shifts of goals are linear, so their values are selected by the problem of the least squares with the boundaries of 0.1 (`lsq_linear`) at the reference points of the century. The selection is in the face plane (x, z), the depth decides the next step. Goals:
   - `eye-trans`, `eye-scale`, `eye-height1..3`, `eye-corner1/2` — shifts `eye_deltas.py`;
   -  ARKit `eyeBlink` and `eyeSquint` units read them `fu_deltas.py`. They lead the eyelid through the apple, not through it;
   - `eyeWide`, `push`, they are the ones who have been slapped and slapped, and they are the ones who have been arguing with others.

   Rebound: 0,22–0,25 blink and 0,19 squint entered the form of rest. It's a "light squint, a glimpse of the underside" of [design](intent.md).
2. **Depth - block.** Apple, eye socket, eyelids, eye joints and assistants up to 6 mm from the apple move together, at 7,5–10 mm back. Further, to 16 mm, the shift gradually disappears. Registration does not touch the core of the block, and the weight of data at its edge increases by 8 mm. The skin around me is stiff.
3. **The strong points of the century stand at the edge of the century.** I took the previous dots from the picture: "the front layer of the pixel". In fact, it was a fold over the edge of the century, so the eye opened at 10 mm instead of the crease 6. Now the edges of the century are selected by the eyes according to the grid pattern, where the vertices are marked at the boundary of the cut vertices 6838, 7748, 13358, 7762, 7761, 7760, 7770 angle and symmetrical on the right. The outer corner goes back over the edge, I removed its point. All reference points are stored with MPFB vertices in [`lm_fixed.json`](fit/reg/lm_fixed.json), so the new fit does not knock them down.

![Top down: full face, profile, three quarters. From left to right: 2b concept, reference, stretch with eye-block r14, fitting parameters r3](reg-r14.jpg)

![Eyes: concept, stretch without r9 block, with block r14](reg-eyes2.jpg)

Outcome r14:
- the eyelids are on the apple, there is no skin inside the apple;
- the upper eyelid covers the iris from above, as on the concept;
-  54 vs. 86–102 triangles in r8–r9, ears, nostrils and mouth angle;
- face skin in average 0,5 mm from the standard, 95 % - up to 4,6 mm;
- reference points outside the eye on average 0,7 mm from the target.

Selection of goals of the eye is poorly conditioned: when the goals are shifted to 0,005 mm, the decision changes, and individual tops go to 5 mm. There is no difference in appearance (r14 and r15).

**Mimicry** on the new head - facial forms of ARKit from MPFB over `hero_reg`, `expr.py`:

![From left to right: peace, blinking, smile, "oh," anger; full face and three-quarters](reg-expr.jpg)

Smile, oh "and" anger don't tear anything away. Morgania closes the eye, but the edge of the upper eyelid at the right eye when closed shrinks. The shifts of ARKit are designed for the original cut, and the resting shape already carries a blink of 0,23 and a fitting incision.

## Morgan and eyes

 2026-11-05 (user"solution Blinking and Eyes").

**morgania** reassembled under our head, script [`fit/reg/blink_build.py`](fit/reg/blink_build.py):
1. The basis is `eyeBlink` from MPFB with `1 − b0`: `b0` = 0,22–0,25, it is a blink that has already entered the form of rest.
2. The edge of the upper eyelid lies on the edge of the lower arc length, at 0,15 mm above. The edge chains are removed manually from the grid pattern ([`lid_chains.json`](fit/reg/lid_chains.json)), the right is checked by a mirror: the shift is exactly 1,7 mm, this is asymmetry of the face. The edge selection rule found only pieces of loop. Closure ARKit I didn't get to the bottom of the line 5–6 mm.
3. The amendment is harmoniously extended throughout the ages. The edge of the century and the border of the region stand still.
4. The skin of the eyelid is pushed out of the apple, including the cornea, to a gap of 0,3 mm. Expulsion alternates with smoothing.
5. The open-closed "mix cuts" the apple. So there are intermediate frames of 0,25, 0,5 and 0,75, each pushed separately. The lining of the century goes after the skin, not by itself. For the engine, these are frames of morph animation blinking: `R_EYESBLINK` and so animation from frames.

Bottom line: in all frames, the skin of the eyelid outside the apple, the gap is not less than 0,2 mm. Edges close with gap 0,17 mm. The lining goes into the apple to 0,9 mm, it is not visible: at rest it is already lying behind the apple.

clip: [blink.mp4](blink.mp4). Top-down: Open, 0,25, 0,5, 0,75, Closed.

![Morgania by personnel, full face and three-quarters](blink-frames.jpg)

Famous flaw: in 0,25–0,5 frames at the middle of the upper edge, a dark dot of a couple of pixels is visible. It's a lining, it looks out over the edge. These shots do not go into the (game section "Head in the game").

**Eyes.** The gray-blue iris is made of CC0 texture MPFB `lightblue`: the iris at 75 % is reduced to the cold gray of its brightness and darkened by 15 %, the average color `#616f78`. Protein and texture transparency preserved. Without alpha, the cornea becomes opaque and black – and so it happened with the first version. Recipe — [`fit/reg/eye_tex.py`](fit/reg/eye_tex.py). PNG how the Asset Source Will Go to content-sources Along With Skin Textures.

## Head in play

 2026-11-05 (user"solution Yes,")put: our head gets into the game instead of the game [test-case](test-head.md).

**Unloading** — same [`mpfb/export_test_head.py`](mpfb/export_test_head.py) with key `--hero`. He takes a MPFB sample and turns it into a hero's head:
- resting-form r15 (`reg.npz`);
- `eyeBlinkLeft`  `eyeBlinkRight` is a closed frame of our blink, each has its own side;
- the apples are where the blinking was built around them;
- iris blue-gray;
- teeth and tongue are tied to their own teeth MPFB.

Eyebrows and eyelashes MPFB are tied to the auxiliary mesh, and its stretch did not form. With this binding, eyelashes hung over the eyelid and did not follow the blink. So they're tied to the skin itself: each vertex stores the skin's closest triangle and the shift in its axes. In this connection, they are built on a new form and on every form of facial expressions.

```sh
W=~/.local/share/gothic-ai/mpfb/work/reg
BLENDER_USER_RESOURCES=~/.local/share/gothic-ai/mpfb/blender \
  blender -b ~/.local/share/gothic-ai/mpfb/work/probe.blend -P export_test_head.py -- \
  ~/.local/share/gothic-ai/content-tests/hero-head-1 --hero $W/r15 $W $W/eye_greyblue.png
```

What comes out: `characters/hero/head.glb`, 6,3 MB, `head.face.json` facial profile (copy of the test head profile: the same shape names) and materials `OWN_HERO_HEAD_*`.  4 151 top and 67 forms. In addition, 22 shapes in the eyebrows, 32 in the eyelashes, 12 in the teeth and 13 in the tongue. Test catalogue, outside of working content. In the GothicMOD package, the head will go along with its textures.

**One form of blinking instead of frames.** The engine profile mixes shapes linearly, so blinking in the game is one form, a closed frame. Intermediate 0,25–0,75 footage does not go to the unloading, along with them, the lining point has gone. The price is this: halfway the eyelid goes into the apple at 1–2 vertices, no deeper than 0,8 mm. For comparison, in the frames built, the gap was not less than 0,25 mm.

If it becomes noticeable, there is a better way: intermediate frames can be made in separate forms and passed through them with animation frames `R_EYESBLINK`. Profile already knows how to do it.

**Shooting** — `hero-head.bench`  Ryzen, 1920×1080, clips lie outside git in `~/.local/share/gothic-ai/remaster/hero-head/hero-1/`:

```sh
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen JIVAT_CONTENT=~/.local/share/gothic-ai/content-tests/hero-head-1 \
  scripts/bench.sh scripts/bench/hero-head.bench ~/.local/share/gothic-ai/remaster/hero-head/hero-1
```

In game log: `loaded head for PC_HERO: 7 parts, 10004 vertices, 67 targets`, profile on 10 animations.

![From above the original, from below our head: peace, anger, fear, (pain frame in a second)](ingame-hero-1.jpg)

Morgania in the game: the eyelid closes behind the 2–3 frame at 30 frames per second and also opens.

![Morgania in peace clip, footage 122–132](ingame-blink-1.jpg)

![Remark in dialogue: from above the original, from below our](ingame-speak-1.jpg)

What do you see:
- shape is maintained: eyebrows, deep sockets, wide nose and cheekbones are the same as in the test environmentard. Anger, fear and pain read;
- **eyes too bright and bright**. In the light of the torch, the iris comes out blue, although the card asks "for gray-blue, not bright".  Blender has the same texture darker. In the game, the eye has no cornea, no eyelid shadow on the apple, this is a step of the 7 plan. The iris should be darkened now, and the final color should be selected together with the shader of the eye;
- in the closed eye at the seam, a thin blue line is visible: the gap 0,17 mm between the edges of the eyelids with an increase in the size of the eyelids 1,16;
- at the inner corner of the eye and under the eyebrow, the skin is covered with a small dot pattern. The test head doesn't have one. It is most likely a shadow in the deep socket, not a grid. Check the engine;
- the outer corner of the right eye is a red dot of a couple of pixels;
- skin, eyebrows and eyelashes so far from MPFB: head bald, pink and clean, no beard. The proportion and jaw next to the original can only be estimated with a beard and hair.

**Next steps:**
- **Head textures** on the concept of 2b: skin with tan, dirt and bristles, a map of normals from the standard (small relief of the standard in the grid is not transferred, it must be baked), eyebrows.
- **Hair with tail and beard** — first study: strand maps on our engine have not yet been made.
- **Iris is darker**, then the eye with the shader (step 7).

## A concept-driven draught 3a (2026-11-10)

The concept was changed to 3a ([concept.md](concept.md#circle-3)), so the head is retended in the same way. Data outside git, in `~/.local/share/gothic-ai/mpfb/work/reg3a/`, circle r4.

- **Reference.**  `ortho-3a` species cut out by `cutout.py` (anface frame 887 px from x=30, profile x=887)- same cameras. Pixal3D, multi-species mode, seed 1: 3,9 million vertices, window on `dev-ubuntu` about 3 minutes. The net lies in `~/.local/share/gothic-ai/remaster/hero-head/gen/pixal3d-mv-3a/`. The concept standard lay within a pair of pixels on both types.
- **Basis** — [`fit/params-3a.json`](fit/params-3a.json):  r3 parameters without asymmetry goals, they were selected for the 2b.
- **Reference points** put on the concept laid in the frames of markup ([`fit/reg/concept_frame.py`](fit/reg/concept_frame.py)), on a grid with a step 10 px ([`zoom.py`](fit/reg/zoom.py)). Pixels in [`picks-3a.json`](fit/reg/picks-3a.json), in points in the test environmentard they translate [`lm_pick.py`](fit/reg/lm_pick.py). The MPFB vertices are the same as the previous ones, from `lm_fixed.json`.
- **Running:** `reg_export.py`, `concept_frame.py`, `lm_pick.py <папка> picks-3a.json lm_fixed.json 5.8`, `reg_solve.py <папка> sched8.json`, `reg_apply.py`, `blink_build.py`, `expr.py`.

**Two finds.**
- **The depth of the eyelids cannot be taken from the standard.** The generator sculpts the eye with a bulge: the surface of the reference in the center of the eye at 2,6 mm in front of the cornea of the concept on the profile. With such a depth, the block of the eye remained in place, and the skin around it went back - the eyes came out flat (r1). Now the eyelids take the depth of the MPFB century with a shift back to 5,8 mm: this is the distance from the MPFB cornea to the cornea of the concept on the profile. The 2b standard, on the contrary, was 3 mm deeper than the concept, and the error was not visible.
- **The Selection of the Century Goals Differs.** At almost identical points, the left eye received a blink of 0,11, the right eye received a blink of 0,44 (r2, r3): the vertices of the eyelids on the right and left are selected manually and not mirrored, and the task is poorly conditioned.  `reg_solve.py` has a `eye_sym` ([`sched8.json`](fit/reg/sched8.json)) key: the same values of the targets for both eyes. Now the blinking at rest 0,29 for both.

**Outcome r4:**
- face skin in average 0,5 mm from the standard, 95 % - up to 4,1 mm; reference points outside the eye average 0,6 mm from the target, the worst – 2,3 mm;
-  0,3–3,3 mm from the target (2b had 1,3–7,0 mm);
- apples went 5,7 mm back and 5,3 mm up;
- the triangles of 38 were turned (2b had a 54);
- blinking: the edge of the upper eyelid passes 6,2 mm, the skin of the eyelid enters the apple no deeper than 0,17 mm, as in the former head.

![From left to right: 3a concept, Pixal3D standard, stretch r4; top-down face, profile, three-quarters](reg-3a.jpg)

![ MPFB facial expressions on r4: peace, blink, smile, "oh", anger](reg-3a-expr.jpg)

**(2026-11-10): Form r4 accepted, head goes to game.**

**In game.** Downloading is the same `export_test_head.py --hero` with a `reg3a/r4` circle, the `~/.local/share/gothic-ai/content-tests/hero-head-3a-1`: `head.glb` 6,3 MB, represented by 4 191 top and 67 forms MPFB. Shooting - `hero-head.bench` on Ryzen, clips outside git in `~/.local/share/gothic-ai/remaster/hero-head/hero-3a-1/`. In the game log: `loaded head for PC_HERO: 7 parts, 10049 vertices, 67 targets`.

![Top Down: Original, Head 2b, Head to Head 3a; from left to right, peace, anger, pain](ingame-hero-3a.jpg)

What you can see: the face is wider and calmer than that of 2b, eyebrows are not reduced, eyes are deeper and covered more closely. Anger and pain read, teeth and eyelids in place.

**Not done:**
-  Mark forms are not transferred to the new form: in the game, as before, the forms are still in the game MPFB;
- eyebrows to the outer edge fall, at rest the face is more sad than calm;
- the right eyelid with blinking and the bumps under the jaw on the left the fold of (the neck of the standard);
- skin, beard and hair – the next steps.

## Pilot

Procedure:
0. **Basis for comparison.** Clips of the original in the game: close-up on the dialogue camera (conversation with NPC, blinking, lips) and running from the back in the third person. The same cameras then take ours off.
1. **Design intent** — [intent.md](intent.md), it's being watched by a user.
2. **Concept** `image_gen`: two to three face options, a reversal (an face, three quarters, profile, from the back) and a frame in a dialogue scene. Color - from the table above.
3. **Model in Blender** — my job. The base is the head MPFB 2 (user decision 2026-11-05). She has a ready topology for animation, shapes of the mouth and facial expressions. I bring the form to the Nameless by concept, the textures make their own. The rejected option is modeling from scratch on the concept, as in objects: for a realistic face this is a new and riskiest technique.

   Budget – limiter: head 10–15 thousand triangles, eyes separately, hair – cards 5–10 thousand. Face 2048 × 2048: Color, Normals, ORM and Scattering Mask.
4. **morphos**: the same 10 names as the original, then blinking, moods and lips will catch their head without edits. `VISEME` — 16 increased disclosure shots collected from forms by sounds. Lips by sounds, not volume, is the next step, it is prepared by these shapes.
5. **Engine.** Downloader morph-goals glTF, his head hero on the basis of the player, the bones of the eyes that lead `Gaze`. The downloader is not a visual part, it can be given to the performer. Shaker skin, eyes and hair I do.
6. **Acceptance** — the 0 video, "The original | is ours.". User watching. Numbers - only limiters: neck seam, frame price on Mac and Ryzen  `perf.sh`.

**Sample** (2026-11-05)user decision: concept is made with the original face as a sample.  `image_gen` only has the texture of `HUM_HEAD_V18_C0` 's face as ESRGAN ×4, 1024 × 512, PNG in an empty intelligence catalog. Footage and insurrections don't go. The head is derived from the original:
- she's in the register `original texture HUM_HEAD_V18_C0`;
- in the distribution it goes into a separate package under GothicMOD, as redrawn originals ([content-delivery](../../../docs/content-delivery.md)).
