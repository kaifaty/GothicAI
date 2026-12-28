# Body from Tripo in the game: a sample of the species

The user asked 2026-11-08 to process the Tripo hero model and watch it in the game. It is a sample of the kind, not accepted content. The rule " 3D generator is only the standard shape of the head" remains in force. Files are outside git, in the test folder of content, working content is not touched.

 Hi3D model cannot be taken: download on the free plan is closed. So you take GLB from Tripo ([tripo.md](tripo.md)).

## Engine capabilities

Checked by code, no engine editing needed.

- **Smack-switching.** Model records are searched first in `<JIVAT_CONTENT>/models/models.json`, then in the database. It's about and MDM (`Resources::loadModelRecord`, `common/resources.cpp`).  `ARMOR_PRISONER.MDM` in base format (`kind: mesh`, `common/modeldata.cpp`) will replace the convict’s clothing – a `ITAR_PRISONER` subject with visuals `Armor_Prisoner.asc`. In the new hero game, another visual, so the test bench puts on this object itself.
- **Skin.** In soft skin format at each top up to 4 scales. Each weight is the number of the node `HUMANS.MDH` (byte) and the position of the vertex in the system of this node. Shader considers `Σ w·(M_кости·p_локальная)`, so you can choose your anchor position: A-pose is suitable.
- **Normal skin bones don't turn.** In `vertex_process.glsl`, normal is taken as is, only with the matrix of the object. So, normals should be written in the resting position `HUMANS.MDH`, where the hands are lowered, like the original. With the raised hand, the light on it will be incorrect, just like the original models.
- **Maps.** Animated Mixtures Have a Path With Material Maps (`main_ani_orm`). Albedo, normal  ORM is connected via `materials/materials.json` by texture name.  DDS packing shared with `pack_materials.py`: green channel normal flips, UV as in glTF.
- **Limits to the record.** Position indices and wedge 16-bit: up to 65 535 per mere medley. Triangles in Gothic are clockwise relative to the external normal; tested `ARMOR_PRISONER.MDM`.
- **Head.** The head is a separate bag on `BIP01 HEAD`. The Tripo model has its own head, so the hero’s head through `characters/characters.json` replaces the hidden triangle in 1 mm. The GLB head assembly must be called one of its parts (`face`, `hair`, etc.), otherwise the bootloader will fail.

## The skeleton of the original

`HUMANS.MDH` in the resting position: pelvis at the beginning of coordinates, feet at −100 cm, head knot at +61 cm, height about 183 cm. Hands down, hand at the thigh. Face to +Z, left side to −X.

## Approach

1. In Blender on Mac remove the types of model with a grid. They find joints: shoulder, elbow, wrist, hip, knee, ankle, neck and head.
2. Put the Gothic skeleton in the A-position of the model: rotate the bones in the direction of the segments, leave the lengths as in Gothic, because they are set by animations. Fitting the model to the joints of the skeleton with a smooth shift (TPS).
3. On Ryzen: simplify the grid from 1,91 million triangles to about 40 thousand, bake normals from full grid to simplified in 2K, count the weights on the bones in the Blender. On top, leave to 4 scales.
4. Write `ARMOR_PRISONER.MDM` in base format, textures in DDS 2K. It'll make a test folder `content-tests/hero-body-tripo-1`.
5. To shoot the `hero-body.bench` booth on Ryzen twice - with the original and with our model, with the same cameras. Foresights: front, side, rear in full growth, running from the back in the city.

## Acceptance

The user decides, on the frames and clip of running next to the original. Restrictions:
- the model does not disappear or turn away;
- joints bend in their places: elbows, knees, shoulders without severe fracture;
- foot-stopping;
- the hero's head does not shine through the head of the model.

## What's not gonna happen in the trial

- clothing separate from the body: model - one shell;
- facial facial expressions and lips: the head Tripo has no shapes;
- weapons in hand and belt: `ZS_*` points remain from the original, so the sword can enter the clothing.

## Outcome 2026-11-08

The Tripo model in the game works. The substitution was carried out without editing the engine, only with content. The model stands on the ground, on the step and running the joints bend in their places.  Gothic head doesn't shine through.

![Standing: top original, bottom model Tripo](ingame-stills.jpg)

![Side step](ingame-walk.jpg)

![Run from the back](ingame-run.jpg)

![Close: profile, front, run](ingame-close.jpg)

Foldings in Blender before the game: arm raised and bent, leg bent in hip and knee, body tilted, head turned.

![Peace and a test of posture in Blender](blender-skin-test.jpg)

**What happened:**
- sleeveless with lace, wrists, belt with valve, knee pads and shields are read from the playing distance;
- the face and tail are no longer a set of planes, but the head of a person;
- the color is darker and deafer than the original: pants are not green khaki, but dark olive-gray. The brightness of the original texture did not match. According to the rules of content, it is taken from replaceable texture – this is a step in case the model goes further.

**What's not:**
- the face and lips do not move: the head Tripo formless;
- FPS non-measured. In the 40 model, thousands of triangles, the original has 724, for one hero it is not much;
- no posture in battle, with weapons and with raised hands. Normals in these poses are incorrect, this is the engine limitation (see above);
- clips of step and run lie outside git: `~/.local/share/gothic-ai/remaster/hero-body/{orig-2,tripo-2}`.

## Implementation

Scripts — [`scripts/content/hero_body/`](../../../scripts/content/hero_body/):
1. `views.py` and `grid.py` capture orthogonal grid-like species. `landmarks.py` find the centers of joints in the cross section of the grid, the result — `tripo-body-v1.landmarks.json`.
2. `fit.py`: the model is increased by 1,9 times to 186,3 cm. The bones of the hands and feet are turned to the joints of the model, the lengths are left as in the Gothic. Model fitted to joints spliced TPS. The biggest shift is 4,4 cm: knees rose to 3,4 cm, shoulders and neck went forward to 2–4 cm. The shoes did not move: the ankle of Gothic on 3 cm above the ankle of the model, so the foot turns slightly above the real joint.
3. `build.py` — Blender  Ryzen via `gq batch`, about a minute:
   - simplification to 40 000 triangles;
   - seams on the islands Tripo, new sweep with packaging;
   - baking from a full grid in 2K: color, normal, roughness, metal and AO with 8 cm;
   -  Blender weight by bone (bone heat).

   The first Smart UV sample split the scan into thousands of islands, it was replaced by a new model.
4. `write_mdm.py` — recording `ARMOR_PRISONER.MDM` and DDS through a shared packer `test-material.py`:
   - to 4 scales to the top;
   - normals are put into a resting position;
   - 19 970 vertices, 25 768 wedge vertices, 40 000 triangles.

   Test folder — `~/.local/share/gothic-ai/content-tests/hero-body-tripo-2`.
5.  [`hero-body.bench`](../../../scripts/bench/hero-body.bench) and `compare.py` test bench – "Original | is ours sheets".
