# Fire: How to render realistically and inexpensively

2026-11-01. User request after fire under Edda's boiler (`city-hearth`)How "realistic and relatively inexpensive is it to render a fire to make it look cool... what API it works well... which is supported at the engine level". Search for reports and analyses was made by a separate agent; engine code checked from files. Tags: **[Source]** from source (list below), **[Inference]** from output or score.

## 1. How it's done in games

- **Fire almost everywhere - flat cards and particles, not volume [Source].**
  - Lara's torch in Tomb Raider - looped prerender on the plane. At an acute angle, the plane goes out, and particles appear instead [12].
  - Fire on UE4 parsingly 80.lv — 14 emitters 6 flame, 3 coals, 1 marsh, 2 smoke, 2 light [6].
  - Epic advise 3D-netting Niagara Fluids only for "hero" effects and videos. In the game, they're baked in flipbooks [9].
- **Flipbook from simulation [Source].** The flame is counted in EmberGen or Houdini and baked in the frame atlas.
  -  Afonseca 288 simulation frames averaged by 4. So in the frames sewn motion grease, and without this 72 frame flickered.
  - Bottom line 72 texture 2048², by ~340 px framed.  BC7 compression is good, DXT5 is near rough [5].
  - Norm from forums: 16 frames on 2K, at explosions of 64 frames on 4K [1].
- **Vectors of movement between frames [Source].** Mixing neighboring frames on the optical stream makes 16 frames visible ~36. Price is another texture reading [1][3].
- **Color by temperature [Source].** Simulation gives temperature and density. Shader translates temperature into color along the gradient of the black body: hot core white-yellow, edges orange-red. Density gives soot opacity [2][5].
- **Soft particles [Source].** `fade = saturate(k·(глубина_сцены − глубина_частицы))` multiplied by alpha; you need one depth sample per pixel [4][7].
  - It is better not just to extinguish the alpha, but to "eat" the flame at the threshold. Then the fire flows around the log, and not cloudy on the touch line [5].
  - This is exactly our case with the boiler: a straight seam where the sprite cuts geometry.
- **HDR and tonmapping [Source].**
  - The brightest part of the candle flame is ~16 kkd / m² [11]. V Unreal emission in cd/m² in the example of fire 3000 cd² [15].
  - Flat view of fire - from tonmapping: the ACES curve drives bright saturated orange into flat yellow, not white. Treat with AgX or Neutral curves and HDR buffer bloom [16].
- **Light of fire [].**
  - Point light without shadows. The shadow of the spot light is up to 6 of the shadow map passes, so games are kept on the screen ≤3 of such light [17].
  - The flicker of Valve is a string of brightnesses played at 10 Hz [19].
  - Physics: Fires "puff" with frequency ∝ D^-½. A flame a few centimeters away ~10 Hz [20], campfire 0,5 near 2 Hz [Inference].
  -  1800–2000 K Color: Candle Near 1900 K [21].
- **Smoke, haze, sparks [Source].**
  - Smoke is a separate emitter: slower, larger, darker.
  - Marevo - a biased sample from a copy of the frame according to the noise normal, with a soft mask [6][22].
  - Sparks are particles stretched out in speed. They are born invisible and appear so that there is no jerk [6].

## 2. Graphic API

- **For fire API irrelevant [Inference].** All of these are done the same on Vulkan, Metal and DirectX 12: you need depth available in the transparent passageway compute with indirect rendering for particles on GPU and BC texture, and their Apple Silicon supports.
- **Mesh-shaders are everywhere [Source]:** DirectX 12 SM 6.5, Vulkan `EXT_mesh_shader`, Metal 3 on Apple7, that's M1 [23]. Particles don't need them [Inference].
- **asynchronous compute driver-dependent [Source].**  Apple software queues are divided by one hardware [24].
- **Ordinarily dependent transparency (OIT) [Source]:** in DX12 — ROVin Vulkan — interlockin Metal — raster order groups [25]. Fire, which is mostly folded, order is almost irrelevant [Inference].

**We have:**  Jivat draws through its Tempest library, which contains all three backends (`lib/Tempest/Engine/gapi/`: `vulkan`, `directx12`, `metal`). Shaders alone, GLSL → SPIR-V, for Metal translated. Mesh-shaders are already being used for clusters (`drawclusters`). You don’t need to change API for fire.

## 3. What our engine can do (by code)

| What | There is? | Location |
|---|---|---|
| HDR-scene-buffer | yes, floating-point `R11G11B10`  | `common/graphics/renderer.cpp` (`sceneLinear`, `sceneOpaque`) |
| Emission of particles in HDR |  `textureEmmisive` = reverse ACES × 3 from 8-bit texture; the exposure does not multiply, so the fire is the same day and night | `shader/lighting/tonemapping.glsl`, `materials/main.frag` `mainEmissive` |
| Bloom | no | — |
| tonmapping | ACES (Narkowicz) | `tonemapping.glsl` |
| Soft particles (deep attenuation) | no: only water can read depth | `materials/main.frag` |
| Mixing | addition (One, One) and direct alpha; multiplied | `common/graphics/shaders.cpp` |
| particle flipbook |  `_A0…_An` frames from the `visTexAniFPS` database, stepwise, without mixing adjacent frames | `common/graphics/pfx/` |
| Original fire textures | 64–256 px, DXT1 alpha-free, 8–20 frames | base, `FIRE*_A*.dds` |
| Particle simulation | on CPU | `common/graphics/pfx/pfxbucket.cpp` |
| Lightning | spot, flickering with a step-by-step list of flowers from presets Gothic; shadows with RT (only off) | `common/graphics/lightsource.cpp` |
| Refractive frame | eat, it uses water | `sceneColor` in `main.frag` |

## 4. What I offer, for the benefit of "view of the price"

1. **Soft particles with "eating" the flame in depth and attenuation at the camera.**
   - How: One sample of depth in a particle pixel;  10–20 cm range for flame and ~50 cm for smoke.
   - Price: almost zero.
   - What gives: Removes seams where the sprit cuts a boiler, log or stone, a view that the user called "empty decoration".
   - Work: engine, shader `pfx` and `main.frag` with depth in the transparent aisle.
2. **A true HDR emission of fire and bloom.**
   - How: The core of the flame at night on 10–14 EV is brighter than the surfaces illuminated by it, taking into account the exposure. Tonmapping takes hot to white rather than flat yellow (AgX or Neutral or tone shift only for emission). Bloom – one pass of reduced copies from HDR buffer.
   - Price: Bloom ~0,2–0,4 pr M1 Pro [Inference].
   - What it does: the fire will cease to be "a sticker" and will light up.
3. **His Flipbook of Fire from Simulation.**
   - How: 64–72 frames on 256–340 px, temperature, density and alpha channels. Shader converts temperature to color by 800–2000 K gradient, mixing multiplied.
   - Where to get: simulations need to be found or counted; the tools are Blender (Mantaflow) or EmberGen. It's content, not engine.
   - Price: 1–2 texture reading, ~4–6 MB for flipbook.
   - What it does: The main increase in species;  64 pixel frames of the year 2002.
4. **Light flickering at the same signal as flame.**
   - How: slow "puffing" ~2 Hz and fast trembling ±10–20 % on 8–12 Hz, shift by a couple of centimeters, color ~1900 K. Shadows are only in 1–2 of the nearest lights, and then if we turn on the shadows of point light.
   - Price: Light without shadows is cheap.
5. **Mixing Flipbook frames by motion vectors.**
   - Price: Another reading of the texture; you need half or four times less staff.
6. **Range and details.**
   - Sparks: 20–60 pieces closer to 30 m.
   - Marevo: from an existing copy of the frame, closer to 15 m.
   - Cutting the quads of the flipbook on the frame contour: Epic claims to 3× by redrawing [27].
   - Far away, fewer layers, no haze and sparks.

**Don't be right now:** volumetric fire, ray-march and 3D grids for multiple lights – except for one "hero" fire [9][10]. Particles in a reduced buffer make sense only when they are redrawn in large volumes, more than 3–4 million pixels of particles per frame [7].

**The price of fire on screen [Inference].** Fire in 2 m takes 10–15 % of the frame 1440p. At 6–8 layers, it is 3–5 million mixable pixels, ~0,1–0,3 ms per M1 Pro. Fire in 20 m is almost free. Limit the redrawing close and the number of spot lights, not the number of lights.

## 5. Acceptance

- **Clip, not stop frame:** 10 from the overflight of the Edda boiler and a pile of logs with 1–3 m, at normal speed and in 0,25×. There are no straight seams where the flame touches geometry, no flickering and no visible point of repetition.
- **Night clip with recorded exposure:** the core is white and yellow, the edges are orange-red, nothing merges into a flat yellow.
- **Wall and face next to fire:** the flickering of light is read by fire, not by a strobe, and coincides with the pulse of the flame.
- **Tags GPU** for 1, 10 and 30 lights on M1 Pro, plus a clip of the city pass.

## Sources

1. https://realtimevfx.com/t/increasing-flipbook-based-effects-duration/27592 ; https://realtimevfx.com/t/embergen-resolution-issue/14270/4
2. https://realtimevfx.com/t/embergen-alpha-real-time-volumetric-fluid-simulations-for-vfx-artists/9915
3. https://realtimevfx.com/t/motion-vectors-for-animated-textures-how-do-you-generate-them/575?page=4 ; https://80.lv/articles/tutorial-motion-vectors-for-time-warping-image-sequences
4. https://developer.download.nvidia.com/whitepapers/2007/SDK10/SoftParticles_hi.pdf
5. https://realtimevfx.com/t/bruno-afonseca-sketch-48/19028
6. https://80.lv/articles/creating-a-campfire-vfx-in-ue4
7. https://developer.nvidia.com/gpugems/gpugems3/part-iv-image-effects/chapter-23-high-speed-screen-particles
8. https://www.anisopteragames.com/hdr-effects/ ; https://realtimevfx.com/t/small-vfx-tips/923
9. https://dev.epicgames.com/documentation/unreal-engine/niagara-fluids-reference-in-unreal-engine
10. https://www.strayspark.studio/blog/niagara-fluids-for-gameplay-beyond-vfx-2026 (untested); https://forums.unrealengine.com/t/low-performance-with-cached-gas-simulations-niagara-fluids-3d-gas-sim/2177751
11. https://amper.ped.muni.cz/jenik/letters/radiometry/msg00023.html
12. https://simonschreibt.de/gat/tomb-raider-laras-hot-secrets
15. https://dev.epicgames.com/documentation/en-us/unreal-engine/using-physical-lighting-units-in-unreal-engine
16. https://sharktacos.github.io/OpenColorIO-configs/docs/highlight.html ; https://github.com/godotengine/godot/pull/52476
17. https://developer.playcanvas.com/user-manual/graphics/lighting/clustered-lighting/ ; https://www.humus.name/Articles/PracticalClusteredShading.pdf
19. https://www.alanzucconi.com/2021/06/15/valve-flickering-lights/
20. https://arxiv.org/pdf/1803.10400
21. https://glossar.item24.com/en/glossary-index/article/item//colour-temperature.html
22. https://gamedev.net/shaderlab/38-heat-haze-distortion/
23. https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf
24. https://diligentgraphics.github.io/docs/d9/d14/DiligentSamples_Tutorials_Tutorial23_CommandQueues_readme.html
25. https://developer.apple.com/videos/play/tech-talks/605
27. https://docs.unrealengine.com/4.27/en-US/API/Plugins/Niagara/UNiagaraSpriteRendererProperties/BoundingMode/index.html

## 6. Done 2026-11-01 (paragraphs 1 and 2)

User: "Yes, with them".

**Soft particles.**  `main_pfx_f` and `main_pfx_e` particles read a copy of the depth of the opaque `sceneDepth` (scene `pfxbucket.cpp`). Alpha goes off for 15 cm to the scene behind the sprite and 0,3–1 m from the camera: `softParticle` in `materials/main.frag`.

**Emission of particles with exposure.** `color *= min(1.7 · GSunIntensity · exposure, 6)`. Coefficient 1,7 formulae `sky_exposure.comp` and the most visible is the one that is the most 2000 pixels of noon fire 184,8 → 187,4in 19:00 172,9 → 178,9.
- Without a ceiling, the night frame became white: the exposure at night is hundreds of times larger than the daytime, and the fire itself does not enter it.
- With a ceiling ×6 at night, the core of the flame is white and yellow: Edda's Cauldron 148,6 → 207,5, tripod 225,6 → 236,4.
- Night Harbor with braziers not overlit.

**Bloom.**
- 6 reduction levels, first with a Caris filter, reverse awning.
- Mixed 5 % in `sceneLinear` before tonmapping, so the same for the normal path, CMAA2 and upscale.
-  `JIVAT_BLOOM=0` switch, in the journal - a line `render: … bloom = 1`.
- Bloom soft: during the day almost not visible, at night by the fire gives a halo.

**The restriction that came out.** The light of (the) sun is only visible and the light is not visible. Therefore, the night pair is stained with lunar purple. While it's hidden by the warm color of the couple; the present correction is point light in `mainForward` for particles.

**Not checked.** Shader and C++ builds are only checked on Mac (Metal). Vulkan  DirectX 12 and price in ms on GPU tags were not measured.

## 7. Light of fire on smoke and steam

User: "Light on smoke and steam".
- **How:** for each emitter of transparent particles (`Transparent`: smoke, vapor) `LightGroup::nearLights` selects sources within 3 m. The illumination at the point of each particle is considered to be the formula `light.frag`: one-half of surface facing light, at the source itself no more than ×50without shadow. It is placed in the unused sprites field `colorB` (RGB9E5), `pfx.vert` transmits it further, and `mainForward` adds `albedo · E · max(1, exposure) · 1/π · 0,25`, like a point light on the surface.
- **First option** (½ and the limit ×200) made the steam above the fire day yellow and thick like a lantern. With a quarter and limit ×50 during the day the lower pair is warm, at night the steam is white with a weak warm hue, and the purple moon color has gone. The warm color of the pair I used to cover the purple is no longer needed.
- **Night harbor:** smoke above the braziers, previously invisible, is now illuminated from below in orange. The average brightness of the remaining frames has not changed (20,5 → 20,9 in fishermen, the rest are equal).
- **Cost:** circumventing lights on the emitter on CPU and calculating the particle by 1–3 near sources; on GPU one unpacking to the top. I didn't.

## 8. Plan for a custom flame flipbook

User: "Yes, flipbook".

**Goal.** Fire and fire under a boiler with a live tongue and without step change of frames. Close to (2 m) it reads like fire, not like 64 pixel animation of the year 2002 (8–20 frames DXT1).

**Engine** (done in the same work):
- effect `particles.d` eat `flipbook` {`cols`, `rows`, `frames`, `fps`},atlas before 8×8;
- each particle plays an atlas from its frame (slot hash and birth time), according to age;
- two adjacent frames mixing;
- frame, next frame and the share of transition lie in free bits `bits0`.

**Content:**
- Mantaflow in Blender 5.2 on Ryzen: domain 0,9 × 0,9 × 1,6 m resolution around 160, fire source - a flat "heap of logs" with noise supply of fuel.
- 200 personnel at 48 k/s.  Cycles renderer on GPU, side view ortho, 256 × 512 per frame.
- Color - emission on `flame` with black body color on `temperature` (800–2000 K), background black (fire is added to the background).
- Pairs of frames are averaged (motion lubrication) → 80 frames. Loop – 64 frame with the transition of the last 16 to the first 16.
- Atlas 8 × 8 cells 256 × 512 = 2048 × 4096, DXT5. Effect – 2–3 large fixed cards with different beginnings and smooth appearance and extinction.

**Acceptance:**
-  10 c at 2 m and in 0,25 x: no flickering, no visible loop joint, flame tongue moves continuously;
- next to the previous `FIRE_HOT` on the same camera;
- edda's cauldron and tripod's.

### 8.1. First run (r1) and what changed

r1: fuel was supplied via a 0,36 m disk, emission force ×12, 16-bit PNG with the view Standard. Simulation and rendering on Ryzen went 7 minutes, 160 frames. The flame came out as a pillar candle:
- 22 % frame-pixel saturated;
- at the base is a solid yellow plate in the entire width of the fuel. The side view summarizes the 0,36 m emission of a dense flame, and PNG cut it into a plane;
- there is no blue channel at all, there is no white-yellow core.

At a real fire, the flames depart with tongues from individual logs, between them there are lumens visible. The core is lighter and yellower, the tips are orange-red and dull.

r2:
- three-crossed log 9 centimetre 44 see, the fuel comes from their surface through the moving noise;
- strength ×4;
-  EXR half float linear without trimming;
- `fire_atlas.py` he puts the soft shoulder `1 − e^(−kx)` on the channels. k the 99 percentile of the brightest channel is selected to fall on 0,95: the red is saturated first, and the core goes into yellow and white, like a living fire.

The effect `OWN_POT_FIRE_FB`:
- six fixed vertical 44 × 88 cm cards on a 46 cm ring around the boiler;
- `flipbook.yaw`: the card rotates behind the camera only around the vertical, so that the flame does not lie on top;
-  2,4 ± 0,4 s life, appearance and extinction - standard 10 % of life at each edge.

Card by boiler is closed by its wall in depth. The side goes beyond the front wall and extinguishes with a soft particle. Fire through metal, like `FIRE_HOT` inside the boiler, should not be.
