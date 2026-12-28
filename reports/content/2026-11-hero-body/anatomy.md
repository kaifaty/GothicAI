# Harmonious male figure: a study

2026-11-08. Users did not accept the circle 6 of the naked body ([pilot](naked-body.md)): the figure "is not very harmonious". This is the second unaccepted circle of proportions after the 2 circle, so according to the project rule, selection is stopped. First, we will explore how a harmonious figure is arranged, how it is made in Blender and what prevents us from doing it.

## Summary

Volume isn't the main thing. Three things break a figure:

1. ** Gothic knee stands 5–8 cm taller than human.** The hip comes out on 12% shorter, the lower leg on 12% longer. We put MPFB joints on the Gothic skeleton, and the body adopted this proportion: short, thick thighs on long shins.
2. **My local edits over macros MPFB.**  MPFB macros themselves produce a coherent body. Twenty local targets – V silhouette, girth rings, homemade trapezoid – this coherence is destroyed.  2–6 circles were chosen by them.
3. **Neck and torso fitting with splice.** Neck goes back to 8 cm.

A native MPFB without fitting to the skeleton looks harmonious at any addition (sheets below). So the way is this: the addition is only macros MPFB, and the knee is solved on the side of the skeleton.

## How it works

**Anthropometry.** Share of H growth in an adult male, according to the table Drillis–Contini (1966) in retelling Winter, *Biomechanics and Motor Control of Human Movement*. Figures are given from memory: the search confirmed the source, but not the table. Therefore, there is an independent reconciliation next to it – a native MPFB person with ideal proportions, the growth of 174 cm.

| point | share H (Winter) | MPFB, native | Gothic, H ≈ 184 |
|---|---|---|---|
| hip-joint | 0,530 | 0,541 | 0,543 |
| knee | 0,285 | 0,298 | **0,330** |
| ankle | 0,039 | 0,041 | foot node 0,068, at 5 cm above ankle |
| hip, joint - knee | 0,245 | 0,243 | **0,214** |
| tibia, knee, ankle | 0,246 | 0,257 | **0,288** |

The rise of Gothic 's hero - an estimate. Head node at 161,2 cm, plus about 23 cm of skull. With an increase in 180–186 cm knee above the human at 5–8 cm. The pelvis, shoulders, elbows and wrists of Gothic are close to a person.

![ MPFB is a native person with joint lines: red - Gothic, green - person; on the right, our circle body 6](anatomy-knee.jpg)

**Canon of Artists.** Loomis' ideal figure - around 8 heads ([Proko](https://www.proko.com/course-lesson/human-proportions-idealistic-figures/notes)):
- nipples on the head below the chin, navel on the head, groin on another one - mid-growth;
- knee around the 6 head;
- shoulder-width 2⅓ head, pelvis — 1,5.

Realistic "average" person – 7,5 of the head ([Proko, middle-figure](https://www.proko.com/human-figure-proportions-average-richer)).

**What makes a figure harmonious** (summary of sculptor parsings: [Creative Bloq, counselling Scott Eaton](https://www.creativebloq.com/10-anatomy-tips-3d-artists-3113091), parsings on [Polycount](https://polycount.com/discussion/comment/2325140) and [ZBrushCentral](https://www.zbrushcentral.com/t/my-human-anatomy-look-wrong/317773)):
- **the bone landmarks are visible and standing in place:** clavicle, acromion, pelvic comb, patella, ankles; muscles attach to them;
- **delta** and it doesn't hit your shoulder too high;
- **trapezoid:** strength is not shown by a neck thickened before disappearing;
- **thigh goes from pelvis to knee with an inclination;**
- **limb-line:** the bulge outside is not where it is inside, not so that both sides are swelling in the same way;
- **silhouette tested with flat casting** in orthogonal forms, by photo or scan.

## How other projects do it

- **MPFB / MakeHuman.**
  - Macroses – sex, age, muscle, mass, proportions, height – mix ready-made statistically consistent forms. These are the combinations of "gender-age-muscle-mass-proportion" in `macro.json`.
  - "Proportions of" 0,5 - Neutral, 1,0 — `idealproportions`. We had 0,8.
  - Local goals for the little things.  `measure-*-circ` targets fit one ring under the tape, on the hips they gave balls.
  - [Documentation MakeHuman](https://static.makehumancommunity.org/makehuman/docs/modeling_the_body.html), [MPFB](https://static.makehumancommunity.org/mpfb/docs/getting_started.html).
- **Sculpting on top of the base.** Order: base, then landmarks, masses, muscles on multires, silhouette reconciliation with reference from the front and side. It's the way of hand-molding. It gives you better anatomy, but it's long.
- **Free anatomical bases.** [Human Base Meshes](https://www.cgchannel.com/2023/06/download-blender-studios-free-human-base-meshes) from Blender Studio, CC0, 17 meds. With Blender 4.0, a realistic man is made by scanning ([note-notes 4.0](https://developer.blender.org/docs/release_notes/4.0/asset_bundles/)). Suitable as a standard of anatomy or as a surface on which the MPFB grid with its weights is pulled, as with the head.
- **Paid generators** (Human Generator, Character Creator)  MetaHuman is not CC0 or is tied to its own engine. We do not take for a public repository.
- **Animation on the skeleton of a different proportion.** In Unreal, retargeting takes only turns from animation, and bone lengths from the target skeleton. The pelvis is taken from animation with scale, root and bones of weapons - as is, hands with objects are brought IK ([Epic, retargeting](https://www.unrealengine.com/blog/intro-to-animation-retargeting-in-ue4)).

![Native addition MPFB, ideal proportions, without fitting to the skeleton: A - athlete, B - strong, B - strong, B - strong](anatomy-builds.jpg)

## What our engine and tools can do

- **Bone lengths sewn into each animation.** The bone matrix in pose is built from the rotation and shift of the animation frame ([`pose.cpp`](../../../Jivat/common/graphics/mesh/pose.cpp), `implMkSkeleton`; [`animmath.cpp`](../../../Jivat/common/graphics/mesh/animmath.cpp), `mkMatrix`). Therefore, it is not possible to change `HUMANS.MDH`.
- **To lower the knee, the engine must replace the shifts.** For the nodes of the leg - thigh, shin, foot - shifts from the frame are replaced by the lengths of our skeleton, like the Skeleton mode in the scalp Unreal. The substitution is only necessary for visuals that are built on this skeleton. Original NPC Interferences are tied to old lengths and should stay on them.
- **Legs then bring IK foot.** It is already in the engine (`footik.cpp`) and puts the foot on the ground. The length of the outstretched leg almost does not change: the knee falls, the thigh lengthens, the shin is shortened.
- **body pipeline** (`mpfb_body.py`) can put the joints MPFB on any skeleton. With a human knee, fitting will become soft - move the joints by centimeters, rather than reshaping the legs.

## Approach

1. **Addition - only macros MPFB**, proportions 1,0. No girth rings, homemade trapezoids and V silhouette, only groin volume. The type of addition is selected by the user by native types: sheet A / B / B above or another.
2. **Knee.** Two options, user choice:
   - **I recommend the human knee for our bodies.** The visual engine on our skeleton takes the length of the leg bones from this skeleton, turns from Gothic animations, puts the foot on the foot IK.
     -  MPFB 's body stands on the skeleton with almost no deformation.
     - Every one of our clothes is built on the same skeleton, it's the same as the clothes.
     - The work is an animation engine module, my. Check - clips of step, running, hitting, sitting and stairs and measuring the slip of the foot in the test environment.
   - **B: Leave the skeleton Gothic.** Body - macros plus only fitting of joints, without editing the volume.
     - Cheap.
     - The knee will remain high, the naked body will remain long-legged. In clothes, pants and boots, it is almost not visible, so it was the original.
   - **Not an option: Change `HUMANS.MDH` to all people.** Will break all the original NPC bodies and armor until they are replaced by their own (Phase 3 of their game plan).
3. **Anatomy deeper than MPFB – at will, after step 2.** Compare the figure with a realistic Human Base Meshes man or pull a net over him MPFB. The file swings with blender.org; I'll ask before I load.

The user suggested a broader move from the skeletons of Gothic to modern: [study](../../engine/2026-11-modern-skeleton/README.md). Render skeleton from this plan closes and knee.

## Acceptance

- **Addition:** user's eye by native views in front, side and back.
- **After step 2:**
  -  Blender species with canon lines: 0,28–0,30 H, 0,53–0,54 H, thigh - shin - are landmarks, not a target;
  - video in the game - step, run, kick, raised hand - in the eye of the user;
  - the foot slip in the test environment is not worse than the current.

Script of native species - [`mpfb_native.py`](../../../scripts/content/hero_body/mpfb_native.py), measurements — [`measure.py`](../../../scripts/content/hero_body/measure.py).
