# Hair on cards in our render

2026-11-10. Hair Shader Study: 4 [pipeline NPC](../../../docs/npc-pipeline.md#4-hair-and-beard) Stage and Step 7 [head-plan](../2026-11-hero-head/engine-plan.md#7-shaders-of-skin-eyes-and-hair).  2026-11-10 user decision: hair and beards are made with strands on hair shader cards, not with stucco volume. Shader needs hairstyle library before hairstyles: without it, hairstyles have nothing to take.

There's no code in this job. The note answers three questions of "the new-first-research rule" ([`AGENTS.md`](../../../AGENTS.md)). At the end, you have the chosen method, steps, acceptance, and what you need from the content for the first trial.

## Goal

The hero’s hair and beard, and then any NPC, look like strands in the game, not a drawn hat:
- edge of hairstyle against the background of the sky and the wall - torn and soft, without stairs and without "lace" alpha test;
-  **two-piece** is used in hair: white and colored hair. They move when turning the head and camera;
- against the torch or sun-edge **glows through**;
- under TAA, hair does not boil or flicker, while running, no plume is pulled;
- the same works for three lights from [head-plan](../2026-11-hero-head/intent.md#place): a day outside, a night at a torch or a fire, an interior with a candle.

For Nameless ([design](../2026-11-hero-head/intent.md#save)): slicked back hair without a pan, short tail, dark brown with olive-gold strands (`#5c4b2d` on top, `#463825` on temples). The hair is unwashed, with fat: lie strands and **glitter**. Short beard with a mustache `#7e5c4a`.

## 1. How this works in practice

### Two glares

Hair is a dielectric cylinder with cuticle scales tilted to the tip. The light escapes from him in three ways ([Marschner etc. 2003](https://graphics.stanford.edu/papers/hair/)):
- **R** — reflection. White Blonde: Light does not enter the hair;
- **TT** — passageway. Light is pigmented. It is visible when the light behind the hair: it is a lumen in the counterlight;
- **TRT** — entrance, reflection from the back wall, exit. Light is more colored than TT: it passes through the hair twice. It's the second, colored glare.

The flakes tilt shifts the R and TRT glares in different directions along the hair. Therefore, they are visible separately: white is closer to the tip, colored is closer to the root. Model numbers - from the 1 table of the (article confirmed by text PDF):

| Parameter | R (white-coloured) | TT (lumen) | TRT (coloured) |
|---|---|---|---|
| Shift along the hair α | −10…−5° | −α_R/2, that is +2,5…+5° | −3α_R/2, that is +7,5…+15° |
| Width β (standard deviation) | 5…10° | β_R/2: 2,5…5° | 2β_R: 10…20° |

Hair refractive index — 1,55. The glare "sparkles" (glints) forcefully k_G = 0,5…5 These are caustics inside the hair.

What does this mean for the species:
- colored glare is 2 times wider than white and 1,5 times further removed from the mirror direction;
- **black hair has no colored glare**: the pigment absorbs light on two passages (ibid.). The dark blond hair of the hero has it, but dull and warm - the tone of the hair, not yellow;
- white glare wraps the hair entirely, colored - only from the direction of the world.

### The light is in the backlight

The TT path is already R twice (β_TT = β_R/2) and looks almost straight in the direction of light. Therefore, it is visible when the source is almost behind the head: the edge of the hairstyle, outstretched strands and a thin tail glows. The thick layer of hair does not let light through. Karis  UE calculates this absorption along the length of the light path through the volume of hair taken from the shadow ([slides 2016](https://blog.selfshadow.com/publications/s2016-shading-course/karis/s2016_pbs_epic_hair.pdf), slide 39). We have this night at the campfire: light from below and side, the hero between the campfire and the camera.

### Rows and sizes

- **Hair thickness** on the head - 60–80 μm in Europeans, according to different samples up to 85 μm ([BioNumbers](https://bionumbers.hms.harvard.edu/bionumber.aspx?id=114258)). Cuticula – plates about 50 μm long and 0,5 μm thick ([BioNumbers](https://bionumbers.hms.harvard.edu/bionumber.aspx?id=114259)).
- **Hair is smaller than a pixel at any distance.** The game's camera is about 67° vertically (`cameraFov` in [`gothic.h`](../../../Jivat/common/gothic.h), from the `VerticalFOV`). V 1080p on 40 see the close-up of the dialogue, pixel - about 0,5 mm: hair takes up 0,14 pixel. From the back with a 3–4 m pixel - about 4–5 mm. So, a single hair is never drawn. Texel card is the fraction of the coating of several hairs, and alpha is a partial coating. Hence the main difficulty: how to show the share of coverage without sorting.
- **Hairstyle of the game level – hundreds of cards.** The UE card generator puts on a beam usually three cards ([documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/hair-card-generator-for-grooms-in-unreal-engine)).  MetaHuman has a LOD0 card with about 15 thousand triangles LOD1 — 3–5 thousand, further than the cap-mesh on the 500 and 150 triangles ([forum Epic](https://forums.unrealengine.com/t/custom-npc-hair-fur-feathers-best-practice/2248563)). Master AAA-hairstyle builds volume three layers of bundles and another one or two layers of broken strands; a beard has three layers ([80.lv, Sosa](https://80.lv/articles/making-hair-and-beards-for-aaa-games/)).
- **atlas** — 2048² or 4096², it 8–12 types of bundles: straight, wavy, thin strands along the edge. Beam maps: alpha, root → tip, strand number, depth, normal ([80.lv, Sosa](https://80.lv/articles/making-hair-and-beards-for-aaa-games/): `Alpha, ID, Depth, Root, Normal`). Advice from the "same: the fewer fully transparent seats, the better for the engine".

**Our measure for a hero** (derived from these numbers, not taken)ready-made: short licked hairstyle with a tail - 150–250 cards, 4–6 thousand triangles; beard with mustache – 80–150 cards, 1,5–2,5 thousand triangles; satin 2048². This is between LOD1 and LOD0 MetaHuman: the head itself is 4 151 ([head-note](../2026-11-hero-head/README.md)), The "expensive" hair next to her will be strangers. The plan asks for a measure of detail "like a good remake," not a cinema.

## 2. How others do and where are the traps

### Models of glare

- **Kajiya-Kay (1989)** — glare along the angle between the tangent hair and the semivector: `sin(T,H)^p`. One white flare, diffuse by `sin(T,L)`. Cheap, but flat: there is no second glare and lumen, and energy is not stored, and the diffuse glows where the hair is not illuminated.
- **Scheuermann, ATI (2004)** — two copies of Kajiya-Kay, shifted along the normal: white to the tip, color to the root. Color multiplied by a noise mask for sparks. Shift - from the texture to make strands different ([report SIGGRAPH 2004](https://history.siggraph.org/wp-content/uploads/2022/12/2004-Talks-Scheuermann_Practical-Real-Time-Hair-Rendering-and-Shading.pdf)). This is the 2005–2015 standard of games. Trap: the number of shifts and degrees are picked up by the eye under one light and disperse with another.
- **Marschner (2003)** and its simplification **Karis in UE (2016)** - three lobes R, TT and TRT, each - a product of the longitudinal function M (Gaussian with shift α and width β) and azimuthal N ([slides](https://blog.selfshadow.com/publications/s2016-shading-course/karis/s2016_pbs_epic_hair.pdf)):
  - N  R — `cos(φ/2)` with Fresnel, without inverse trigonometric functions;
  - TT and TRT - one Gaussian petal from `cos φ`, absorption - from hair color (BaseColor), refractive index sewn as 1,55;
  - multiple scattering - wrapped Lambert with absorption along the length of the path of light through the volume taken from the shadow.  Karis calls this part "artistic" based on photos;
  - normal is not set: instead of it, the "false" normal from the tangent and direction of the gaze. This saves the artist’s work and space in the G buffer;
  - **shadows**: without them, the model does not "work, it is visible if you turn them" off (slides 44). Shadow filtered by PCF with exponential decline, not hard comparison.

  Numbers are one for all the world, so the model does not need to be reconfigured for the day and torch. Price: Dozens of instructions for light and pixel hair.

### Transparency: mixing, alpha test or hash

- **Mixing with sorting.** The edges are soft, but the cards need to be sorted, and the order inside the hairstyle still breaks down. Transparent does not write depth, so it has no delayed lighting, SSAO and motion vectors. ATI I drew my hair in two aisles: first the opaque middle, then the transparent edges ([Scheuermann 2004](https://history.siggraph.org/wp-content/uploads/2022/12/2004-Talks-Scheuermann_Practical-Real-Time-Hair-Rendering-and-Shading.pdf)).
- **Alpha Threshold Test 0,5.** Order is not needed, depth is written. But the Texel coated with 0,3 disappears, and with 0,7 becomes solid: the strands become chopped, the edge - a ladder. In distant mipas, the average coating falls, and the hair thins to baldness. It's the same problem as the foliage.
- **Hashed alpha** ([Wyman, McGuire 2017](https://research.nvidia.com/labs/rtr/publication/wyman2017hashed)). The threshold is not taken 0,5, but from the hash coordinates, so the fraction of the remaining pixels is equal to alpha. The hash is calculated from the coordinates **in space-space**, quantized by the size of the pixel: then the noise is glued to the surface and does not boil when moving. With TAA, noise is averaged to the proportion of coverage ([improved 2019](https://research.nvidia.com/labs/rtr/publication/wyman2019improved) directly disassembles the bundle with the surface TAA). [Slides GDC 2017](https://developer.download.nvidia.com/assets/gameworks/downloads/regular/GDC17/RealTimeRenderingAdvances_HashedAlphaTesting_GDC2017_FINAL.pdf) explain why a simple random threshold for each frame flickers, and a hash does not.
- **How they do it now.** Cards in UE - masked material with smoothing on frames.  Frostbite and RE4 line hair are also held on TAA, and Capcom directly writes about the limits of TAA for hair ([analysis RE4](https://image.docswell.com/s/CAPCOM_RandD/KVVYN3-RE2023), [Frostbite, Tafuri 2019](https://www.advances.realtimerendering.com/s2019/hair_presentation_final.pdf)).

### Traps under TAA

- **Cutting history eats up the fine.** Our solution cuts the history of the 3×3 dispersion box in YCoCg (`VarianceGamma = 1.0`, [`taa_resolve.frag`](../../../Jivat/shader/antialiasing/taa_resolve.frag)). A thin, light strand on a dark background in part of the frames falls out of the box. Her story is cut and she's flickering. Therefore, the hash must change the **loop-frame TAA** threshold so that the strand is in the neighbor’s box and in "empty" frames. Then the box sees her scattering as legitimate.
- **Traffic brings back noise.** On the walking head, the story is re-projected worse, the weight of the current frame grows, and the hash is again visible in grain. Mera - clip of running from the back.
- **Trail by edge.** The solution takes the vector of the nearest point in depth from 3×3. At the edge of the hairstyle, it's a head vector, and the background behind it is slightly stretching. This is permissible as long as the plume is not longer than 2–3 frames: the same limit as the one used for NPC in the frames is valid [study TAA](../../render-features/2026-11-03-taa/README.md#acceptance).
- **Without TAA, the hash is just noise.**  `-taa 0` (CMAA2) requires the same threshold 0,5.

### Shadows and self-shading

- Hair without self-shading looks plastic: the light passes to the scalp, and the whole hairstyle glows exactly. Karis: shadow is the main thing in the form ([slides](https://blog.selfshadow.com/publications/s2016-shading-course/karis/s2016_pbs_epic_hair.pdf), slide 44).
- Classic of self-shading - **opaqueness** layers: Nalu in NVIDIA — 16 layers ([GPU Gems 2, slur. 23](https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-23-hair-animation-and-rendering-nalu-demo)), later [depth-maps](https://cemyuksel.com/research/deepopacity/) (Yuksel, Keyser 2008). It is a separate passage of shadows only for hair.
- Cheap way cards – **corn-deepness** in texture: the inner layers are darker, the roots are darker than the tips. Plus the shadow of the overall shadow map that sees the cards with the alpha test.

### Motion vectors and depth

Hash writes depth and vector for the remaining pixels, the ejected remains the background. That’s right: the pixel is really what you see below it. Transparent with mixing writes neither, and TAA pulls a plume behind it. That's another hash argument.

### Apple GPU

On GPU Apple tiles, removing hidden surfaces works best for opaque. Apple it is recommended to draw first opaque, then alpha and `discard`, then transparent and not mix them ([WWDC20, session 10631](https://developer.apple.com/videos/play/wwdc2020/10631/)). For hairstyles with 3–5 layers of cards, this means: how many layers, how many times the shader of the G buffer is counted in the pixel of the hair.

## 3. Our engine's capabilities

Verified by code 2026-11-10, branch from `98b818fc1`.

### G-buffer and bits

[`Renderer`](../../../Jivat/common/graphics/renderer.cpp) (`gbufDiffuse` and neighbors, ~592–598) strings hold four attachments:

| Investment | Format | What lies |
|---|---|---|
| `gbufDiffuse` | RGBA8 | colour; `a` — bit-tips |
| `gbufNormal` | R32U | normal, octahedron 2×16 bit (`encodeNormal`, [`common.glsl`](../../../Jivat/shader/common.glsl)) |
| `gbufOrm` | RGBA8, only with their own materials | `r` — shading `g` - roughness `b` - metal `a` - "his material" (>0,5) and the proportion of coal heat (`1 − 0,49·share`) |
| `gbufMotion` | RG16F (or RGBA16F) | residue of object movement (stepping 1b) |

Bits of hint writes `encodeHintBits()` in [`main.frag`](../../../Jivat/shader/materials/main.frag): bit 1 is a flat facet, bit 2 is an alpha test, bit 3 is (water back side). ** 0 and 4–7 bits are free.** Read them `decodeBits`/`isGBufFlat`/`isGBufWater` in `common.glsl` and passages of light, shadows and samples.

**There is no tangent in the G buffer.** For hair, you need one value above normal. The tangent strand lies in a plane perpendicular to normal, so it is given by **corner** around the normal from the base built on the normal itself. 8 bits give a step of 1,4° - more precisely than it is necessary for a glare width 5–10°. Hair metal is always 0, so the angle falls into `orm.b`, without touching the format.

### Where there's already a strand direction

There are no tangents in Gothic. `mappedNormal()`  `main.frag` builds the basis for derivatives and UV (cotangent frame):  `b` is the direction of growth of `v` on the surface. If the strands lie along `v` in the atlas, the direction of the strand has already been calculated, without new attributes of the vertices.  glTF `TANGENT` bootloader does not read ([`gltfmesh.cpp`](../../../Jivat/common/gltfmesh.cpp)) and is not required for hair. For curls, you can add a flow map by rotating `b` in the plane of the card.

### Lighting

The light is counted in three shaders, and all three take their material from `orm.a > 0,5` and `materialBrdf()`  [`material_brdf.glsl`](../../../Jivat/shader/lighting/material_brdf.glsl) (GGX):
- sun - [`direct_light.frag`](../../../Jivat/shader/lighting/direct_light.frag), with `-DVIRTUAL_SHADOW` under VSM;
- lamps - [`light.frag`](../../../Jivat/shader/lighting/light.frag), volumes of light;
- diffuse light and sample — [`ambient_light.frag`](../../../Jivat/shader/lighting/ambient_light.frag).

So hair is a `hairBrdf()` branch next to `materialBrdf()` in the same three bits of "hair".

**A separate passage forward is not suitable for hair.**  `mainForward()` 's direct passageway into `main.frag` only illuminates with the sun and scattered light (`diffuseLight()`): no lamps in it. The lamps are only considered to be delayed. The hairstyle in that passageway wouldn't be shining from the torch, and that's one of the three acceptance lights. The engine does not have its own list of lamps per pixel for direct passage.

### Alpha test and transparency

- `Material::Transparent` is drawn by straight passage with `SrcAlpha / OneMinusSrcAlpha` mixing, without depth recording ([`shaders.cpp`](../../../Jivat/common/graphics/shaders.cpp), assembly line selection by `alpha`). So no lamps, SSAO and vectors.
- `Material::AlphaTest` goes in G buffer variant `_g_at` and in the shadow options `_d_at`/`_v_at`. Threshold rigid: `if(t.a<0.5) discard;` in `main()` shader `main.frag`.
-  `MASK` material from glTF becomes alpha test ([`convertMaterial`, `gltfmesh.cpp`](../../../Jivat/common/gltfmesh.cpp), flag `mesh.alpha_test`). `BLEND` loader only lets for water.
- All materials are drawn with one cut-off mode (`CullMode::Front` when choosing a pipeline), the material has no sign of bilaterality. Hair cards will have to be done with both sides in the grid or add a sign.

**Eyebrows and eyelashes of the hero's head are already alpha test cards.** These are MPFB materials in `characters/hero/head.glb`, they have 22 and 32 forms ([head-note](../2026-11-hero-head/README.md)). Hashed alpha will improve them first.

### TAA and vectors

- TAA default: Holton offset to 8 phase, depth history, variance trimming in YCoCg, luminance weight, RCAS 0,75, shifting meeps −0,5 ([schedule](../../../docs/graphics-plan.md#how-it-works-now)).
- In the shader come `scene.taaFrame` (frame number TAA, they already rotate the pattern of lamp shadows) and `scene.taaActive` ([`scene.glsl`](../../../Jivat/shader/scene.glsl)). This is enough to have the hash change over the TAA cycle and fall to the threshold of 0,5 without the hash changing TAA.
- Vectors of objects (stepping 1b) writes `motionResidual()` passway G-buffers. The head is tied to the `BIP01 HEAD` ([`MdlVisual::setVisualBody`](../../../Jivat/common/graphics/mdlvisual.cpp)) bone, so the cards that are in its glTF get the head vector without new work.
- Semi-transparent without reactivity mask is the open step of 1 in. Hesh doesn't want him.

### Shadows

- VSM default to Vulkan: 128 pages of texels, 32×32 page table to level, 16 levels ([`vsm_common.glsl`](../../../Jivat/shader/virtual_shadow/vsm_common.glsl)). The lamp shadows are soft (PCSS).
-  Mac VSM is switched off by default: Sun – two 2048 cascade cards, lamp shadows are rigid in one sample ([schedule](../../../docs/graphics-plan.md)). There will be no shallow self-shading of strands on Mac from shadow maps: on Mac it is given only by baked depth of strands.
- The cards cast shadows with an alpha test (`_v_at`, `_d_at`) with the same threshold 0,5. Under soft PCSS, the hash in the shadow map turns into a translucent shadow. When the shadow is hard on Mac - in noise, so there is a threshold in the shadows 0,5.

### My head from glTF

- `Resources::loadCharacterHead` ([`resources.cpp`](../../../Jivat/common/resources.cpp)) build your head on the `characters/characters.json` recording `loadGltfHeadMesh` ([`gltfmesh.*`](../../../Jivat/common/gltfmesh.h)). Head parts are rigid primitives with morph targets, skin (`JOINTS_0`) deviates to step 8 ([`own-content.md`](../../../docs/own-content.md)).
- Hairstyle first sample - another primitive of the same `head.glb` material `MASK`. Hair on the skull from the shape of the face almost do not depend on. A beard needs mouth shapes like eyebrows and eyelashes: it attaches itself to skin triangles in the same way as it does to eyebrows and eyelashes.
-  `materials/materials.json` connects its maps of material by texture name: `albedo`, `normal`, `orm` ([`own-content.md`](../../../docs/own-content.md)). The sign of "hair" is naturally put there: a new basket flag next to `BK_NORMAL`/`BK_ORM` (`scene.glsl`, free `0x200`).
-  ORM attachment is only available with your content with materials (`Resources::materialMapsEnabled`). The hero's head is his content, but without it, the hair should fall on the regular Lambert.

### What's not

- Touch in G buffer and "bit hair".
- Bilateral submissions.
- Threshold of alpha other than 0,5 and hash.
- Separate map of hair shadows and contact shadows.
- Close-up locations in `scripts/perf.sh`: places there are `market harbour harbour-night forest interior combat shot`, the head on the whole screen is not removed.

Finding along the way: Jolt, which is already in `lib/`, has a simulation of hair strands on it GPU ([`Jolt/Physics/Hair/Hair.h`](../../../Jivat/lib/JoltPhysics/Jolt/Physics/Hair/Hair.h)). The author marks it as "still in development": there is no LOD, wind, collisions with non-convex shells. For the tail of the 8 step is worth a look, but not now.

## The method chosen

**Cards in a common G buffer with hashed alpha under TAA; A simplified Marschner over Karis; direction of the strand - angle in `orm.b`, sign of hair - bit 4 clues.**

Why is that:
- **Delayed lighting already counts lamps**, we can't see the straight path.  G buffer hair glows from a torch and candle without new light system.
- **Hash gives a fraction of the coverage without sorting** and it's writing depth and vectors. SSAO,  TAA and shadow work with hair like any alpha test.
- **The direction of the strand is placed without new attachments.** Normal remains true, so the shifting of the lamp shadows to normal (`NormalBias` to `light.frag`), SSAO and blood decals read it as before. UE it puts a tangent instead of a normal, but we have this normal read passages, which would tangent it would spoil. Angle around normal – 8 bit in the channel that is empty in the hair (metal = 0).
- **Marschner by Karis** — one number for all the world, colored glare and lumen of hair color. Kajiya-Kay I would have to pick up a torch and a candle.

Packaging for hair pixel (bit 4 in `gbufDiffuse.a`):
- `gbufNormal` — normal shell hairstyle, not a flat card: it gives the normal tops of the cards, transferred from a smooth shell above the skull;
- `orm.r` — shading: the depth of the strand and the root is darker than the tip;
- `orm.g` — shift of the glare of a particular (strand variation α by strand number);
- `orm.b` — strand-corner;
- `orm.a` — 1, "material".

Hair roughness (β) and base shift α are permanent hair material in the basket, they do not need to be stored per pixel.

**Backup option.** If the hash under TAA does not pass through the clips (grain on the run, flickering thin strands), the cards remain in the same G buffer with the same glare but with the usual alpha test and preserving the mipa coating: the alpha of each mipa is selected so that the fraction of pixels above 0,5 equals the average alpha ([Castaño 2010](http://the-witness.net/news/2010/09/computing-alpha-mipmaps/), reception for foliage). The edges are rougher, but steady. The second spare - the opaque middle in the G buffer and the transparent border with a straight passage - requires lamps in the straight passage, so only if the first two do not pass through.

## Steps

Every step ends with what you see in the game. Does Claude Opus: shaders and look - work Claude ([`AGENTS.md`](../../../AGENTS.md)).

1. **Hashed alpha for `MASK` of your content.** Hash according to the coordinates of the object, quantized by pixel; threshold changes `taaFrame`; without TAA — 0,5. In shadows under soft PCSS - hash, in hard shadows Mac — 0,5. Close-up location for `perf.sh` (`perf-face.bench`:camera `cam face`like-in `hero-head.bench`).
   **You can see:** eyebrows and eyelashes of the hero in the close-up clip are soft, without a ladder; video: " 0,5 | hash threshold".
   It was done differently in the section ["Step 1: How to do it"](#step-1-how-to-do-it).
2. **The first hairstyle on the cards, while with normal light.** Content in the section below; double-card; hero from the back and in close-up.
   **You can see:** silhouette of hairstyle and tail against the sky, no baldness in distant mips, no boiling on the run.
3. **Hair sign and direction of strand.** Basket flag from `materials.json`, bit 4, angle to `orm.b`; colour-view.
   **You can see:** in debugging form, the color flows along the strands from forehead to tail, without breaks at the edges of the cards.
4. **Blink: R, TT, TRT by Karis**  `direct_light.frag` (both shadow paths), `light.frag` and diffuse light `ambient_light.frag`.
   **You can see:** two glares along strands at three lights; when they fly around the camera slowly, they glide through the hair, not jump.
5. **Self-shading and lumen.** Shading from the depth of the strand in `orm.r`, absorption of the lumen through the shadow and depth;  Mac - only the baked part.
   **You can see:** video by the fire, fire by hero - glowing edge of hairstyle and tail, not the whole head.
6. **Beard and eyebrows on the hair shader.** The beard is tied to the skin and follows the shape of the mouth.
   **You can see:** clip of the line is large - the beard moves with the jaw and shines just like hair.

After the 1–6 steps and acceptance, the hairstyle library begins (4 stage of the NPC pipeline), the tail bones - step 8 of the head plan.

## Step 1: How to do it

**What's in the code.** The alpha test threshold counts `alphaThreshold()` in [`main.frag`](../../../Jivat/shader/materials/main.frag). In the G buffer, the `BK_HASHED_ALPHA` basket under TAA has such a threshold:

```
порог = fract(IGN(пиксель) + хеш(ячейка UV 1/256) + 0,618 · (taaFrame mod 64))
```

- `IGN` — pixel noise (interleaved gradient noise, already in use [`common.glsl`](../../../Jivat/shader/common.glsl)). Neighboring pixels get different thresholds, so the 3×3 box of the TAA resol takes the scatter and doesn't crop history.
- Step of the Golden Ratio for each frame TAA. One pixel has thresholds per frames laid evenly, and the story averages the edge to a texel coating.
- The hash of a texture cell gives different cards over one pixel different thresholds. Without it, the front strand would close the back strand, and the coatings would not fold.

**How different is the plan above.**
- **Noise on screen, not in the coordinates of the object, as in the Wyman.** The fragmented version of the G buffer is common to all types of interference, and the top version of the `_g` is common to the opaque and alpha test. The coordinate of the object would have to be handed over to each object in the world for a few baskets. At the threshold step on each frame, the binding of noise to the surface gives almost nothing: the pattern is still new in each frame. The TAA masking process is done and UE (`DitherTemporalAA`).
- **The Occluder Pass HiZ.** It draws in the same depth as the G buffer (`Renderer::drawHiZ`) before it. If he drew a card with a 0,5, G buffer would find its depth in front of the skin that the hash opened, and there would be a hole in the eyebrows. Therefore, in HiZ, hashed baskets write only alpha texels ≈1.
- **Shadows remain on 0,5 threshold on step 1.** The shadow of the eyebrows and eyelashes is less than a pixel, they do not estimate the hash in the shadows. The solution is on the step 2, by the shadow of the hairstyle.
- **There was a mistake in the field sense.** `scene.taaActive` it was not "frame smooths TAA" but "shadows of VSM lights rotate samples across the frame" (`JIVAT_VSM_LAMP_TAA`, default switched off). `taaFrame` it was 0, and the first hash run did not include it. Now the signs of the species lie in `scene.viewFlags` (`VF_HIZ`, `VF_TAA`), `taaFrame` goes on TAAeh `taaActive` it's still just lamps.

**Flag.** `BK_HASHED_ALPHA` it is only used in `MASK` from glTF (`Material::isAlphaTestRequired`). Alpha test of the original, such as foliage, remains on 0,5. Switch: `-hashalpha 0`, for test benchs `JIVAT_HASHED_ALPHA=0`.

**Shooting.** Stand [`hair-clips.bench`](../../../scripts/bench/hair-clips.bench): the hero's face at three lights (noon at the market, midnight on the harbour street, a house with a hearth and a candle), three angles.  `JIVAT_HASHED_ALPHA=0` runs and `=1`. Clips lie outside git: `~/.local/share/gothic-ai/remaster/npc-hair/step1/`, comparison — `compare/mac-brows-0.5-vs-hash.mp4`.

![Mac, 75 % with MetalFX: 0,5 threshold on left, hash on right; candle house, day, candle in three quarters](step1-mac-brows.jpg)

What do you see Mac:
- at the threshold of 0,5, the eyebrow is a ragged dark line: only the dense middle remains from the texture. With a hash, the entire eyebrow is visible - a soft rare stripe in the shape of an eyebrow. Eyelashes are thinner, without black teeth;
-  MPFB eyebrows themselves are light and rare: their texture is designed to mix. It's a matter of content, not shader.  6 will make its eyebrow step on hair cards;
- during the day, the eyebrow is almost invisible either so or so: on the upper eyebrow lies a dark shadow of the eye socket (it can be seen without a hash, noted in the scalp [head-note](../2026-11-hero-head/README.md)).

**Flickering by numbers.** Average brightness difference of adjacent frames in the eye area on a fixed camera (0–255):

| clip | Mac, 0,5 | Mac, hash | Ryzen, 0,5 | Ryzen, hash |
|---|---|---|---|---|
| day, front | 0,05 | 0,21 | 0,21 | 0,33 |
| day, three-quarters | 0,22 | 0,35 | 0,29 | 0,37 |
| candle, front | 0,85 | 1,42 | 1,10 | 1,55 |
| candle, three-quarters | 0,54 | 1,00 | 0,71 | 1,08 |
| candle, profile | 0,44 | 1,07 | 0,66 | 1,07 |

Mac removed at 75 % with MetalFX (1440×810), Ryzen — 1920×1080 s VSM. On Ryzen, the hash flickers 1,3–1,6 times, on Mac it flickers 1,5–4: there the grain is larger, as expected.

![Ryzen, 1920×1080: left threshold 0,5, right hash](step1-ryzen-brows.jpg)

On Ryzen in both versions on the eyelid of the right eye, a small oblique mesh is visible. It's not dependent on hash; it looks like a VSM lamp shadow in the century. A separate task, not this step. The same net on the back of the head under the tail was dismantled and corrected by 2026-11-14: it was drawn by searching for a barrier in the soft shadow of the lamp ([parsing and editing](../../render-features/2026-11-14-lamp-stipple/README.md)); eyelid not separately checked.

The limiter from the "Acceptance" section – "no higher than the eyebrows before the hash" – is not passed by the numbers: the hash leaves a small grain that changes from frame to frame.  TAA history takes a new frame with a weight of 0,1, so the Texel with alpha 0,5 share in the pixel walks about a half of the time ±0,1. The whole difference is the proportion of the brightness level in the area; clip-eye. If the grain is noticeable, there are two moves, both cheap:
- holton's 8 threshold step instead of the golden ratio: for each displacement cycle, the pixel sees exactly 8 thresholds;
- for eyebrows and eyelashes - threshold without step on frames (spatial hash): the grain stands still and is averaged only by displacement TAA.

##  3–4 Steps: How to Do It

Made Together: A Hair Without Glare Sign Changes Nothing on Screen Other Than a Debugging Appearance.

**Sign and direction (step 3).**
- Recording material in `materials.json` receives `"hair": true`; in the `orm` slot, she has a map of the satin hair (R - shading, G - strand number, B - strand depth). The basket gets the flag `BK_HAIR`.
- In G buffer (`main.frag`), this basket has a 4 bit of clues, and in `orm.b` instead of metal, the angle of the strand around the normal is written. Direction of the strand – where on the surface `v` grows: the `b` vector of the same basis that builds `mappedNormal()`. The root in the satin is on top, so it's the direction from root to tip.
- Basis around normal (`hairFrame`, `common.glsl`) - without branches Duff 2017. It flips where `n.z` changes sign, so the shader of the G buffer takes the normal as it decodes the passage of light, not the original.
-  `JIVAT_HAIR_DEBUG=1` - hair shows the direction of the strand with color instead of light (`VF_HAIR_DEBUG` in `scene.viewFlags`).

![Direction of strands in color: Xardas Tower in front and behind, market, house with candle](step3-direction.jpg)

The color flows from the forehead and temples to the tail knot. In this frame, part of the curls of the upper layers is an additional color: the card, which is located from the surface of the hairstyle, the normal top looks slightly from the camera, and the basis for derivatives is turned over. Sign corrected (`dot(n, cross(dpdx, dpdy))`), the frame after editing will not be reshooted: Ryzen queue was occupied.

**Blick (step 4)** — [`hair_brdf.glsl`](../../../Jivat/shader/lighting/hair_brdf.glsl),  Karis formulas for Unreal: R, TT, TRT and soft diffuse term.  `hairBrdf()` stands next to `materialBrdf()` in the passages of the sun (`direct_light.frag`) and lamps (`light.frag`). Sky and samples (`ambient_light.frag`, `probe_ambient.frag`) illuminate hair as a matte surface of their color: the ORM channels in the hair are their own, metal and baked shading in them there is no.

How different is it Karis:
- **The color of the card is the visible color of the hair, not the pigment.** The scattered member returns it as it is, and the paths through the hair (TT, TRT) take its square: in Karis, scattering is the root of the base color.
- **Light doesn't pass through the head.** We don’t have shadows that know the thickness of hairstyle: shadow maps see alpha-test cards. Therefore, light is taken along the cosine of the surface of the hairstyle with a small twist for the terminator (`hairShell`), and the lumen and sliding reflection are taken only where the light goes along the surface (`hairBacklit`). Without this, the lamp in front of the hero illuminated the back of the head with its color: with a sliding coal, Fresnel reflects almost all the light.
- **Permanent** one in all the world: roughness 0,40, slope of scales 0,035 happy with a shift in the number of strands. At 0,52, white glare was three times weaker than diffused light and could not be read.

Turn off: Remove `hair` from the recording material – the cards are illuminated as before.

**Shooting.**  [`hair-light.bench`](../../../scripts/bench/hair-light.bench) test bench: torches of Xardas Tower, sun at noon in the market square, house with hearth and candle in the 22:00; under every light, three-quarters front and back, and round-the-head camera steps on 45°, still running from the back. Ryzen, 1920×1080, VSM. Clips outside git: `~/.local/share/gothic-ai/remaster/npc-hair/step4/`, comparisons "former light | glare" — `compare/*-lambert-vs-hair.mp4`.

![From above the old light, from below the glare: the tower, the market in the sun, the house with a candle - front and back](step4-light.jpg)

What do you see:
- the glare is restrained: the hair is slightly lighter and smoother along the strands, in the sun from the back a light stripe on the back of the head is read;
- the candle on the back is a warm edge;
- in the shadow and under the sky, the hair is the same as before: only the sun and lamps give glare;
- there are no two separate glares, as in the photo of clean hair: with roughness of 0,40, they merge into one wide band.

**Not done.**  `scripts/perf.sh face` price not measured: Ryzen queue is occupied by other people's measurements. Self-shading and lumen in the depth of the strand - a step 5; `orm.r` hair charts are not yet readable.  Mac wasn't filmed.

## Acceptance

View takes the user eyes on clips, numbers - limiters ([rule](../../../AGENTS.md)).

**Clips** —  `hero-head.bench` booth with new scenes, with three lights from the [design](../2026-11-hero-head/intent.md#place):
- day on the street Khorinis: the sun on top and side;
- night at the torch or fire: warm light from below and from the side, and separately - source after hero, for the lumen;
- candle-light.

In every light, close-up, three-quarters, from the back, slow flyby of the camera around the head and running from the back. Next Next post: Current "Head: Now | Hair". Color is checked against the original frame from the same camera, not against a gray background.

**Restrictions:**
- flickering: the average difference in brightness of adjacent frames on a fixed camera in the hair area is not higher than that of the eyebrows before the hash - the same measure as in the [study TAA](../../render-features/2026-11-03-taa/README.md#acceptance);
- the train behind the head on the run - no longer than 2–3 frames;
- **price**  `scripts/perf.sh` in a new close-up location, with and without hair. Target (mys, no freeze) +0,3 ms GPU on 3080 in 1440p and to +1 m m on M1 Pro at 75 %. In normal locations (`market`, `interior`) – within noise limits.

## What you need from the content for the first trial

One hero hairstyle on cards and a beard, for `characters/hero/head.glb` in test content `hero-head-1`. Makes Claude in Blender on a skill level [`blender-3d`](../../../.agents/skills/blender-3d/SKILL.md).

**Form** (by [design](../2026-11-hero-head/intent.md#save)):
- hair licked back without a prostration, tightened into a short tail with a lace or leather strip; whiskey is not shaved, tail is not lower than the collar;
- three layers: the lower one lies on the skull, the middle one gives volume, the upper one - unwashed adhesive strands and several knocked out along the edge;
- under the cards, the skin of the skull is painted in the color of the roots so that there is no pink skin in the lumens;
- bald-bearded; jaw - bristles with skin texture, not cards.

**Grid:**
- hairstyle – 150–250 cards, 4–6 thousand triangles; beard – 80–150 cards, 1,5–2,5 thousand.;
- two-sided cards: two faces in the grid until the material has a sign;
- normal vertices transferred from a smooth shell above the skull: the card is illuminated as part of the volume of the hairstyle, not as a plane;
- tail - a separate part to hang it on the bones at the step 8;
- the beard is tied to the triangles of the skin in the same way as the eyebrows and eyelashes, and bears the shape of the mouth.

**atlas 2048²**, strands lie along `v`, the root on top (`v = 0`), the same in all bundles. 8–12 bundles: straight wide for the lower layer, narrow and wavy for the upper, individual hairs for the edge. Maps:

| Map | Channels | What's on the phone |
|---|---|---|
| albedo + alpha | RGB — strain color: dark brown `#5c4b2d`…`#463825` with olive-gold strands; A - coating | colour; alpha without any extra transparent fields |
| hair (map `orm`) | R — shading: the root is darker than the tip and the depth of the layer; G — strand number, random 0–1; B — strand-deepness | self-shading, scattering of glare across strands, lumen |
| direction not (required for the first test) | RG — card-plane | curls only; slick hair gives direction `v` |

Normal map is not needed: Karis did not find any use for it in good shadows, and a small volume gives alpha.

## User decisions (2026-11-10)

- **The pattern of glare is No.** Dull glare of unwashed hair is taken by clips for the eye.
- **Mac — it's easier, and it's fine.** On Mac there is no self-shading from shadow maps (baked only), a hash on 75 % with a spatial upscale gives a grain larger.
- **The Quran is a Blender script from the Quran**, not MPFB cards: This script will grow a hairstyle library.
- **Step 1 to begin** — hashed alpha on eyebrows and eyelashes.
- **Hash accepted** the [card-cut](cards.md#in-game) "Threshold 0,5 | hash"; brows on 1 step clips rejected and remade as [hair-paper](brows.md). Next is the glare (steps 3–4).

## Sources

- Marschner, Jensen, Cammarano, Worley, Hanrahan. [Light Scattering from Human Hair Fibers](https://graphics.stanford.edu/papers/hair/), SIGGRAPH 2003 —  1 table with numbers α, β, η.
- Karis. [Physically Based Hair Shading in Unreal](https://blog.selfshadow.com/publications/s2016-shading-course/karis/s2016_pbs_epic_hair.pdf), SIGGRAPH 2016, course PBS.
- Scheuermann. [Practical Real-Time Hair Rendering and Shading](https://history.siggraph.org/wp-content/uploads/2022/12/2004-Talks-Scheuermann_Practical-Real-Time-Hair-Rendering-and-Shading.pdf), SIGGRAPH 2004.
- Wyman, McGuire. [Hashed Alpha Testing](https://research.nvidia.com/labs/rtr/publication/wyman2017hashed), I3D 2017; [slides GDC 2017](https://developer.download.nvidia.com/assets/gameworks/downloads/regular/GDC17/RealTimeRenderingAdvances_HashedAlphaTesting_GDC2017_FINAL.pdf); [Improved Alpha Testing Using Hashed Sampling](https://research.nvidia.com/labs/rtr/publication/wyman2019improved), TVCG 2019.
- Tafuri. [Strand-based Hair Rendering in Frostbite](https://www.advances.realtimerendering.com/s2019/hair_presentation_final.pdf), SIGGRAPH 2019.
- Capcom. [Resident Evil 4 Hair Discussion](https://image.docswell.com/s/CAPCOM_RandD/KVVYN3-RE2023), 2023.
- Nguyen, Donnelly. [Hair Animation and Rendering in the Nalu Demo](https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-23-hair-animation-and-rendering-nalu-demo), GPU Gems 2, 2005.
- Yuksel, Keyser. [Deep Opacity Maps](https://cemyuksel.com/research/deepopacity/), 2008.
- Epic. [Hair Card Generator](https://dev.epicgames.com/documentation/en-us/unreal-engine/hair-card-generator-for-grooms-in-unreal-engine); [ LOD MetaHuman number on the forum](https://forums.unrealengine.com/t/custom-npc-hair-fur-feathers-best-practice/2248563).
- Castaño. [Computing Alpha Mipmaps](http://the-witness.net/news/2010/09/computing-alpha-mipmaps/), 2010.
- Sosa. [Making Hair and Beards for AAA Games](https://80.lv/articles/making-hair-and-beards-for-aaa-games/), 80.lv.
- Apple. [Optimize Metal Performance for Apple silicon Macs](https://developer.apple.com/videos/play/wwdc2020/10631/), WWDC 2020.
- BioNumbers: [hair-piece](https://bionumbers.hms.harvard.edu/bionumber.aspx?id=114258), [cuticle](https://bionumbers.hms.harvard.edu/bionumber.aspx?id=114259).

## Log

- 2026-11-10 — note written: method, steps, acceptance and content of the first trial. Shader code is not started: it is run after the user reads the note.
- 2026-11-10 — user answers: glare on clips on the eye, on Mac easier - suits, strands - with their script of curves, step 1 started.
- 2026-11-10 —  1 step: hashed alpha of their `MASK` under TAA, `hair-clips.bench` test benchs and `perf-face.bench`. Found and corrected: `taaActive` meant VSM lamps, Mac hash not turned on.  Mac and Ryzen clips removed, flickering in numbers higher than when 0,5 (Ryzen ×1,3–1,6, Mac ×1,5–4); acceptance user-eye.
- 2026-11-10 — the user took a hash and hairstyle on the cards (2, [cards.md](cards.md)) and asked for a glare. The price of the hash on Mac is not domeren (run without a hash fell on timeout); the price of hair is measured with glare.
- 2026-11-10 —  3–4 steps: a sign of hair in the material and basket, a strand angle in `orm.b`, a bit of 4 clues, a glare over Karis in the passages of the sun and lamps;  `hair-light.bench` test bench, debugging view `JIVAT_HAIR_DEBUG=1`. Found: without limiting the surface of the hairstyle, a sliding reflection illuminates the back of the head with the light of the lamp in front.
- 2026-11-10 — user rejected the look of the hairstyle on the frames of the 2 step and "glare: stitched over textures". Analysis of causes and review of technologies — [quality.md](quality.md); proposed hairstyle strands and strands in the game with tapes, the decision is up to the user.
- 2026-11-10 — user selected strands.  1: [strand-hair](groom.md) in Blender and its render in Cycles next to the concept – the standard hair type; user-acceptance.
- 2026-11-11 — the user took the form of hairstyle strands and pointed to the artifacts of the beard. [Beard, mustache and hair bristles](beard.md): `beard.py` grow them by the color of the skin map and the indentations of the model's beard, the sheath from the render is removed, the painted beard is removed from the skin map. Acceptance of the user.
- 2026-11-11 — the user took a beard and said, "Come in.". [Ribbon in the game](strands.md):  `groom_export.py` export (count of strands, normal hairstyle, baked self-shade), loader of strands on the bones of the head, tape to the eye in the top shader with coating through hashed alpha, shadows of strands lobes. The three-light and three-light scenes are on Ryzen; user-acceptance. The price of the frame is not measured, the beard does not follow facial expressions.
- 2026-11-11 — the user asked why the face in the game is worse than the render, and answered: "skin and joint". [Head skin in play and neck joint](skin.md): `skin_material.py` — head tone on the skin of the body, color transition at the cut, roughness in the areas of the face, folds and pores in the map of normals, skin instead of painted hair under strands; the head is cut flat on the bottom of the original head. The test bench also takes off its face in the sun. Acceptance of the user; the engine's shadow and exposure are untouched.
- 2026-11-11 — the user said, Let's "measure it.". [Price of strands in the frame](cost.md):  `perf.sh face` booth and new `face-far` (1,2–15 m), Ryzen and Mac. The whole line - 1,5–2,6 ms 3080 graphics card per head, with a distance the price almost does not fall: more than half - weeding out the slugs and shadows that pay for all strands.  Mac has one head, 93 → 38 frames per second. Your head, skin maps and cards in the frame are worth nothing. Offered a rare shadow list, levels start list and hat away; not done.
- 2026-11-11 — to "do rare shadows and levels?" the user replied, "Yes, do it.". [Strand detail levels](lod.md): the number of strands across the strand on the screen is the beginning of a uniformly distributed list, the shadow is the eighth part of the drawing. The ridges at the face are 0,55–0,75 ms instead of 2,1–2,6, with 1,2 ms - 0,2 ms, in the distance - zero; shadow - 0,1 ms instead 1,0. The user took the form of default levels on the frame sheet and the travel clip.
