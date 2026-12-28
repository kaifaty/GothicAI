# Reactivity mask TAA for particles and semi-transparent (graphic plan 1in)

Status: Research and Design, 2026-11-10. Substep 1 in [schedule](../../../docs/graphics-plan.md), continuation of [TAA 1?](../2026-11-03-taa/README.md) and [vector 1b](../2026-11-10-motion-vectors/README.md).

## Goal

The fire, sparks, smoke and magic in the TAA frame look as vivid as it does without TAA, and everything else remains smoothed out.

- **Sparks** never lose light.  TAA is now eating about two-thirds of the world's population ([torch-measuring](../../content/remaster/wall-torch/README.md)).
- **Flames** it moves sharply, the tongue does not pull a soft trail.
- **Smoke and steam** do not smear in the background when turning the camera.
- **Immovable** the picture without particles with and without a mask matches exactly. Glass, webs and other translucent without animation remain smoothed.

## What it looks like now - numbers

Particles and translucent mesh are drawn after lighting, depth is not written. The resolution (`shader/antialiasing/taa_resolve.frag`) takes the background vector for them and mixes the frame with the story: the proportion of the new frame 0,1, the weight by reverse brightness.

- **Spark in her frame.** Brightness spark 5, background 0,2. Weight of frame 0,1/(1+5) = 0,017weight of history 0,9/(1+0,2) = 0,75. The pixel gets 0,30 instead of 5: above the background remains 2 % of the light spark. In the next frame, the spark is already in another pixel, and here the story clip erases these 2 %. Light accumulates only a slow spark, which stands in a pixel a few frames.
- **Frozen on the torch** (1080p, zone above the flame, excess red above the background, 30/60/120/150)frames: c TAA 52, 47, 45, 54; without TAA 153, 161, 117, 97. Bright pixels without TAA are three times larger.
- **Reverse brightness weight** conceived against single emissions ("one bright spark doesn't burn history"). It's a real spark, it's quenching it too.
- **Water** (`Renderer::drawGWater`), her story goes behind the camera correctly. She doesn't need a mask; we just check that the water has not changed.

## How other projects handle this

- **FSR 2** ([documentation](https://gpuopen.com/?p=61596), [field of inquiry](https://gpuopen.com/manuals/fidelityfx_sdk/reference_documentation/structs/ffx_fsr2_dispatch_description/)): reactivity mask – "alpha reactive objects of the scene", written when rendering a translucent. The higher the value, the less faith history has. The alternate way is to get the mask yourself from the difference of the frame without translucent and with it (`ffxFsr2ContextGenerateReactiveMask`); AMD it is a starting point, not a replacement. Automatic masks have scale, threshold and ceiling.
- **MetalFX Temporal** ([WWDC25, session 211](https://developer.apple.com/br/videos/play/wwdc2025/211/), [ Apple response on the forum](https://developer.apple.com/forums/thread/790642)): `reactiveMaskTexture` "particle systems that quickly appear and disappear". In Apple, the material is given the value: 1,0 sparks, 0,0 rain, the rest 0,8.
- **Unreal** ([forum: Responsive AA](https://forums.unrealengine.com/t/responsive-aa-for-opaque/2663231), [particle TAA](https://forums.unrealengine.com/t/why-does-temporal-aa-mess-with-my-particle-effects/288538)):  Responsive AA flag on semi-transparent material; labeled pixels take more than a new frame. It only works for the semi-transparent. Users write that small fast particles still melt: the flag is binary and does not remove weight in brightness.

**Pitfalls.**
- **The jet pixel is not smoothed out.** It shows one biased frame. You can't see it on soft flames, on a clear texture and in the background behind rare smoke, it's a shiver. Hence the ceiling below 1 and the weight of opacity, not one for the whole card.
- **The mask "is all translucent"** removes smoothing from fixed glass. Reactive should be that the very same changes every frame.
- **Rain and snow** — thousands of tiny particles across the screen. With a mask, the entire frame loses smoothing.  Apple is getting rain 0.
- **Mask of the difference in personnel** does not distinguish a fixed glass from a flame and requires a copy of the frame: on Mac it is an extra rupture of the passageway.

## Our engine's capabilities

Code-checked `origin/main` (915a429e8).

| Need to | There is | Location |
|---|---|---|
| Passage of semi-transparent | one, after reflections and fog: intersections of `Ghost`, `AdditiveLight`, `Transparent`, then particles `Transparent`, `AdditiveLight`, `Ghost`; target: `sceneLinear` and depth | `Renderer::draw` (line 824), `VisualObjects::drawTranslucent`, `PfxBucket::drawTranslucent` |
| `Multiply` | before the fog, before the fog; it darkens the surface, it does not flicker | `WorldView::drawMultiply` |
| Second investment in the aisle | possible; mixing in Tempest one on all pipeline attachments (`RenderState::setBlendSource/Dest`) | `lib/Tempest/Engine/include/Tempest/RenderState` |
| Mixing materials | `Transparent`: SrcAlpha, 1−SrcAlpha; `AdditiveLight`: SrcAlpha, One; `Ghost`: mixless | `Shaders::materialPipeline` |
| Shader's exit | `mainForward`  `mainEmissive` is written `outColor = vec4(color, alpha)`; the color of the fire is multiplied by the exposure | `shader/materials/main.frag` |
| Animation of material | texture frames (`hasFrameAnimation`) and scrolling UV (`hasUvAnimation`); the scroll period is in the basket data | `material.h`, `drawbuckets.cpp` |
| Free Channel in History |  `taa.history` RGBA16F alpha is now written there 1 | `renderer.cpp`, `taa_resolve.frag` |
| Debugging view patterned | `JIVAT_MOTION_VIEW`, `motion_view.frag` | `renderer_post.cpp` |
| Input MetalFX Temporal | he doesn't take the mask: `upscaleTemporal(color, depth, motion, dst, desc)` | `gapi/metal/mtcommandbuffer.h` |
| Shifting the mips to a reduced resolution | there's a temporary apscale (`Taa::upscaleMipBias`);  MetalFX Spatial Main view holds −0,5 | `taa.cpp`, `renderer_post.cpp` |

Gaps: attachment of the mask, recording it from shaders of translucent, weight of the material, accounting for the mask in the resolution.

## Design intent

### 1. Mask - the second attachment of the passage of a semitransparent

`taa.reactive`, R8, internal resolution, zero cleaning. No copy of the frame and no new passage.

Mixing at attachments is common, so the output is selected under the material mode so that the mask accumulates itself:

| Mode | Exiting the mask attachment | What's going on |
|---|---|---|
| `Transparent` | `vec4(w, 0, 0, alpha)` | `mask = w·a + mask·(1−a)`: accumulated opacity of reactive. The non-reactive surface at the front (w = 0) extinguishes the mask behind it |
| `AdditiveLight` | `vec4(w·e, 0, 0, alpha)`, `e = saturate(яркость цвета / Lref)` | `mask += w·e·a`: fractional `Lref`. The faint glow is almost non-reactive, the visible flame reaches the ceiling |
| `Ghost` | 0 | write depth and draw first |

The color of the fire is already in units after exposure, so `Lref` is the brightness on the screen; start 0,25.

** `w` weight sets the material:**
- particle — 1;
- rain — 0;
- meds – 1 only in the material with texture animation (frames or scrolling UV: waterfalls, barrier, fire-mesh), otherwise 0.

The number of shader options does not grow: output is added to existing ones `_f`, `_e`, `_x`.

Check for Vulkan and Metal:
-  SrcAlpha multiplier for the second attachment is taken from the alpha of its output;
- all the pipelines that draw in this passage, write both exits;
- debugging passages after translucent go already with one attachment.

### 2. Resolution

```glsl
float r     = min(texelFetch(reactive, pix, 0).r, ReactiveMax);   // 0.9
float rPrev = history.a at histUv;                           // past-frame mask
float k     = max(r, rPrev);
float a     = mix(push.alpha, 1.0, k);
float wCur  = a      /(1.0 + (1.0-k)*lumCur);
float wHist = (1.0-a)/(1.0 + (1.0-k)*lumHist);
outHistory  = vec4(res, r);
```

- The proportion of the new frame grows with a mask to 0,91.
- Weight in reverse brightness fades with it: a spark of brightness 5 background 0,2 masked 0,9 receiver 87 The percent of light in place of 2 %.
- `rPrev` releases the back edge: the pixel from which the flame went, stores an unsmoothed story, and you do not need to believe it another frame. Alpha is written with a current frame mask, not `k`, so the tail lasts exactly the frame.
- With the 0 mask, the formulas are the same as the current ones.

Expansion of the mask through the 3×3 window is not done: behind the past spark, the story is cut off so the pruning around the neighborhood. Return to him if there is a trace in the clips.

### 3. Switch and debug

- Included by default from acceptance 2026-11-10; `[INTERNAL] taaReactive=0` or `JIVAT_TAA_REACTIVE=0` is off. The line in the journal: `render: taa reactive = 0|1`.
- Disabled mask: the resolute does not read it, the frame coincides with `main` bytes per byte. The attachment remains in the aisle: pipelines write both exits.
- `JIVAT_TAA_REACTIVE_VIEW=1` he shows a mask instead of a frame.
- Ceiling and `Lref` — `JIVAT_TAA_REACTIVE_MAX`, `JIVAT_TAA_REACTIVE_LREF` for the test bench.

### 4. What's not in

- **MetalFX Temporal** the mask does not receive: the temporary upscale is turned off ([1d 1](../2026-11-05-upscale/step-1g-0.md)), and the entrance requires editing Tempest. Come back with me 1s.
- **Shifting the mips to a reduced resolution** remain 1s. Without a temporary upscale sharper mip gives only ripples, and for him the displacement is already considered (`Taa::upscaleMipBias`).
- **Particle motion vectors** fire has no fixed point beyond which history would go.
- **Water** changeless.

## Risks

- **Shaking under the mask.** Background behind rare smoke loses some of its smoothing. Keeping the weight down by opacity and ceiling. If the clip trembles - reduce the weight of smoke, not the ceiling of the fire.
- **The fire will be brighter than the accepted one.** The sparks will bring back the light, the bloom will grow around them. This is the goal of the step, but the user took the torch with TAA: show a pair.
- **An investment is always in the aisle.** Like vectors 1b on Mac this is the price of cleaning and preservation even when the mask is off. Measure.
- **Interior of inventory and preview of items** draw with their pipelines: check that translucent do not get there with two exits.

## Acceptance

View is taken by the user in the clips "without a mask | mask with a mask", 1920×1080, Ryzen. Numbers are limiters.

**Clips.**
1. Night, wall torch or brazier in 2 m, camera stands: flames and sparks.
2. Same fire, camera goes by: flame against wall, parallax.
3. A fire with smoke during the day on a light background: the camera stands, then the hero passes by.
4. Spell: Fireball flight and hit flash.
5. Control: Waterfall or other animated translucent mesh; beach; rain. Water and rain must not change.

For each clip - the same frame in the form of a mask.

**Restrictions.**
- Light sparks by the method of measuring the torch: not lower than 0,8 from the frame without a frame TAA.
- Frame without particles: with and without a mask matches exactly. With mask off – byte to byte with `main` (market, harbor, forest).
- Trembling at a still camera in the background area behind the smoke: near the level without a mask, the number in the report.
- Price Ryzen 1080p up to +0,1 ms GPU; on Mac affected passes (semi-transparent, TAA) to +0,2 ms.
- `gothic-taa-test` passes, Vulkan check for synchronization clean.

Stop rule: one circle of ceiling setting, `Lref` and smoke weight by clips. If the view does not converge - stop and analysis of the cause, without the third round of selection.

## Assembly departures

The first move code (2026-11-10) has departed from the design in such places; the reason - every point.

- **How weight comes to the shader.** Meshings have a `reactive` field in the basket data (`Bucket` in `scene.glsl`, `BucketGpu`): it occupied free `padding2`, the basket size did not change. The basket particles do not have a shader, so the weight is transmitted by the 4 byte of the push fragment shader data `main_pfx_f`/`main_pfx_e` (`PfxBucket::drawCommon`). `Lref` it goes like `1/Lref` on the spot `motionPad0`. No new shader options.
- **Sprites and decals of wobs.** They are drawn through baskets of particles, but these are fixed cards: crown of the torch, glare, inscriptions. According to the plan, the particles get 1, but then the smoothing would also lose the fixed sprites. So the sprites (`ParticleFx::isDecal`) take weight according to the rule of the mesh: 1 only with texture animation. In the torch frame, the crown gives 0, and with a forced unit - 51 642 extra pixel mask.
- **Rain and snow are known by the name of the effect.** This is `SNOW` and all with `RAIN` without `FIRE`: `MFX_THUNDERSTORM_RAIN` gives 0, fire rain `MFX_FIRERAIN_*` — 1. Weather in the engine is not (`wld_israining` is not implemented), rain is only near the rune of a thunderstorm. Her spell works (`T_MAGRUN_2_STMSHOOT`), but drops Jivat does not draw: to take a shot of rain nothing.
- **There's always a mask.** The attachment is created without TAA: pipelines of the translucent always write two outputs. Debugging passes GI, which used to draw in the open passage of the translucent, now put the passage with one attachment.
- **Ghosts** (`_x`)  0 without mixing: behind them you can see a copy of the scene before the fog, not fire.
- **Resolution.** `rPrev` taken bilinearly from the alpha of history at a point `histUv`. When the mask is on, reset the story and go behind the screen write in alpha `r`not 1. Otherwise, the first frame after the reset would read `rPrev = 1` across the screen.
- **Opaque with texture animation** the mask does not receive: it is written only in the passage of the translucent. The waterfall under the tower of Xardas marked splashes and foam, and the jets themselves, opaque with scrolling UV, remain black. This is beyond the 1's design.

## Sources

- AMD, [FidelityFX Super Resolution 2](https://gpuopen.com/?p=61596); [`FfxFsr2DispatchDescription`](https://gpuopen.com/manuals/fidelityfx_sdk/reference_documentation/structs/ffx_fsr2_dispatch_description/).
- Apple, [WWDC25, session 211](https://developer.apple.com/br/videos/play/wwdc2025/211/); [forum, reactiveMaskTexture](https://developer.apple.com/forums/thread/790642).
- Forum Unreal Engine: [Responsive AA for Opaque](https://forums.unrealengine.com/t/responsive-aa-for-opaque/2663231), [Why does temporal AA mess with my particle effects?](https://forums.unrealengine.com/t/why-does-temporal-aa-mess-with-my-particle-effects/288538).
- Brian Karis, "High Quality Temporal Supersampling", SIGGRAPH 2014: retroluminance.
- Theirs: [spark-measuring TAA](../../content/remaster/wall-torch/README.md), [ 1 report](../2026-11-03-taa/step-1a.md), [report 1b](../2026-11-10-motion-vectors/step-1b.md).
