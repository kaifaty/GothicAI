# Wall torch: level fire Unreal (5.11.2026)

The solution of the user 2026-11-05: fire in the game is weaker than the standard from Unreal (frying with sparks, fire with dense sparks), we do the same. The pilot is a brazier first, then, according to the user's word, the torch: "It can probably be used in the port". Continue [fire-fighting](../../../engine/2026-11-01-fire-rendering.md) and [edda](../city-hearth/fire-composition.md), stage 6 [schedule](../../../../docs/graphics-plan.md).

Tags: **[Source]** from source (list below), **[Inference]** from output or score.

## Why the torch

 `vobs.json` Khorinis census:
- **Wall torch `OW_MISC_WALL_TORCH_01`** — 145 the most frequent fire in the game:
  - xardas Tower – 23, the first scene of the game;
  - temple in the lands of trolls - about 50;
  - monastery — 11;
  - crypt — 9.
- **The port has a torch** — at the entrance "to the Red Lantern" (`NW_CITY_HABOUR_PUFF_ENTRANCE`, position 420, 94, −3086).
- **Port roasts** —  `OC_LOB_LIGHTER_HUGE3` stone pillar with a height of 2,8 m with fire at the top: 43 in Khorinis, nine in the port. He doesn’t look like an iron basket, so he doesn’t seem to be remembered.
- **One effect on everything.** All 145 torches and all braziers burn with one PFX `FIRE_MEDIUM`, a flame of about 40 cm ([concept M5](../harbour-motion/concept.md)). For a torch, it's a little big.

The original torch - four separate vob sideways:

| Vob | What | Location |
|---|---|---|
| snag `OW_MISC_WALL_TORCH_01` | stick-holder, 0,75 m | — |
| PFX `FIRE_MEDIUM` | flame | in 31 smug |
| `zCVobLight` `FIRESMALL` | spotlight 4 m, `quality LOW`; brightness changes 4 once per second, color - 2 times, smoothly |  36 cm |
| decal `ZFLARE6.TGA` | halo, facing the camera |  38 cm |
| `zCVobSound` `TORCH_BURN` | crack, radius 6 m |  14 cm |

## Goal

The torch at night near (1–3 m) is read by live fire, as in the standard Unreal:
- the core of the flame is almost white, the edges are orange, without a flat yellow;
- flame-tongue "puffs", the tips shaking;
- rare sparks fly out of the flame, burning tar drips, dark soot stretches over the flame;
- the wall and the ground are illuminated by a warm light that flickers in the stroke of flame, with the shadow of the holder;
- air quivers over the fire.

At 10–25 m, fire is still fire, but cheap. The price of 30 torches in the frame does not break the frame Mac.

## The standard: what it looks like in life

- **Torch** — stick with a cloth or pacli head impregnated with resin, tar or fat. horite 20–60 mine pot-smoking [Source 5][Source 6][Source 39]. Flames are rich in fuel: yellow-orange, almost no blue at the base [Inference].
- **The flame is almost transparent** — passes 80–93 % of the background; it's made by the brightness [Inference].  2026-11-13, previously there "was an opaque".
- **Height of flame** heskestad L = 0,235·Q^0,4 − 1,02·D [Source 4]. Head D ≈ 7 cm gives L = 20–35 cm with 1,5–3,5 kW; it's a tenth of a brazier [Inference]. L — the height where the flames are seen half the time. Continuous body - only up to 9–13 cm, higher languages and clubs up to 23–33 cm i.e., no [Source 38][Inference].  2026-11-13: "Tall solid language" reads with too much fire ([analysis](flame-sim.md#exploration-after-three-circles-a-real-torch)).
- **Light of the torch** — like a small fire 3–4 cd 22 pluck 40 cm [Source 39].
- **Pulse** f ≈ 1,5–1,7·D^−½ [Source 1][Source 2]. The head of 6–8 cm is **5,5–7 Hz**, three times more often than the brazier (2,2–2,5 Hz). On top, the tips jitter 10–15 Hz [Inference]. Take "puffing" brazier for the torch can not be.
- **sap** — dark gray threads from the tips, not bluish wood smoke [Inference].
- **Drops of resin.** Part of the drops falls burning: small lights 0,3–0,6 s, fall with acceleration g, smoke near the ground. About 0,2–1 momentarily [Inference].
- **Sparks** the torch is rare: 0–5 in the air, 2–8 per second. They are 0,1–1 mm, live 0,6–1,5 s, glow at 1000–1300 K, from dull red to orange. They're going upstream 1–3 m/s, large ones make a loop and fall [Inference][Source 9][Source 10].
- **Slope.** From step to 1,4 m / s the flame is inclined to 20–35°, from running - to 50–65° and bursts [Inference][Source 8]. It's for the torch in the hand, not for the wall.
- **Brightness.** Flames near 10³–10⁴ cd/m² wall-in 1 from him 5–30 cd². Flames brighter than walls 8–11 exposure levels, so the core should go white, and the wall should remain medium gray [Inference].
- **Light** near 1800–2000 K, fluctuation of brightness ±15–25 % [Inference].

## How other projects handle this

- **Layers** [Source 12][Source 17]:
  - flame body – flipbook on cards or a mix with running noise;
  - nucleus;
  - particle-spark;
  - smoke;
  - marevo;
  - light.
- **Wealth – on several scales of movement at once** [Inference]:
  - "slow-puff";
  - clap-noise;
  - sparks that wind in the vortices (curl noise);
  - dark-smoke behind a light-fire.
- **Flipbook cards** they give out a loop if they are flat [Source 12]. The edges are "eating" the alpha threshold, the tips move stronger than the base [Source 15][Source 16].
- **Sparks** pulling out on speed on 1/60–1/30 from the path. Spark at a speed of 2 m / s becomes a feature of 3–7 cm. The whirlwind 0,5–2 m/s² step-by-step 2–6 period per meter, air resistance 1–3 s. Minimum size 1,5 pxotherwise TAA eat them [Inference][Source 20][Source 21].
- **marev** [Source 22][Source 23][Source 24]:
  - shift of the sample from the copy of the frame, the mask - at the place of the effect;
  - shift is thrown where the depth at the sampling point is closer to the particle, otherwise the foreground is tightened in the marsh;
  - the edges of the UV screen are mirrored;
  - 2–6 px with 1080p near-in [Inference];
  - quench 0,5–1 m from the camera 15 m [Inference];
  - for the torch wall, only near [Inference].
- **tonmapping** [Source 25][Source 26][Source 27][Source 28]:
  - AgX smoothly leads bright into white;
  - Khronos Neutral it keeps color, but the bright fire turns pink;
  - the Unreal orange curve does not extinguish;
  -  Unreal Bloom Default: −1 Threshold (all pixels), Force 0,675. We're a mixer 5 %.
- **Light** [Source 29][Source 30][Source 31]:
  - one spot lamp, brightness and position quiver at the same noise as the flame;
  - soft-source;
  - shadows;
  - at the wall torch the light is carried out at 10–15 cm from the wall and the holder, otherwise the shadow of the holder is laid by artifacts.
- **TAA particle** [Source 33][Source 34][Source 35]:
  - FSR 2 takes alpha particles into the reactivity mask, no higher 0,9;
  - Unreal — flag Responsive AA;
  - without a mask sparks melt, and after the fire stretches a plume.
- **Cost** [Source 36][Source 37]:
  - GPU-the particles pay off only on large emitters; smaller CPU;
  -  GPU road is a translucent redrawing, not a number of particles.

## Current implementation in code

| Need to | There is | Location |
|---|---|---|
| Flipbook of flames from simulation | yes: atlas to 8×8, frame for each particle, mixing adjacent frames, vertical `yaw` cards, permanent language `steady` | `particles.d` `flipbook`, `pfxbucket.cpp`, `pfx.vert`; `scripts/content/fire/` (Mantaflow  Blender on Ryzen) |
| Soft particles | yeah, 15 cm | `main.frag` `softParticle` |
| HDR-particle-emission | yes, with exposure and ceiling ×6 | `main.frag` |
| Bloom | yeah, soft, 5 % | `renderer.cpp`, `shader/bloom/` |
| Tonmapping, holding the tone | no ACES stains the orange into yellow (stepping 1ed) | `tonemapping.glsl` |
| Spotlight lights on smoke | yeah, to 3 m | `LightGroup::nearLights`, `mainForward` |
| Shadows of lamps | VSM: soft on Vulkan, hard on Mac;  Mac VSM is still off | `light.frag` |
| Light flickering | layer lamps `color_ani`/`range_ani`: step list, not associated with flame | `lightsource.cpp`, `voblayer` |
| The heat of the mesh | yes, `materials.json` `"emissive"` (fireplace coals) | `main.frag` |
| Particle vortex | no: `C_PARTICLEFX` has gravity and directions, no noise | `pfxbucket.cpp` |
| Pulling at speed | orientation `VELO`; length of the stretch and minimum size in pixels check | `pfx.vert` |
| Drops with a drop | the gravity of `flyGravity` is; child emitter at death (`ppsCreateEm`) – check | `pfxbucket.cpp` |
| marev | no; A copy of the `sceneColor` frame is available, it uses water | `main.frag` |
| Reactivity mask TAA | no (stepping 1in) | `taa_resolve.frag` |
| Replacement of torch fire | your PFX is put in a layer; global `FIRE_MEDIUM` substitution will affect the roasters | `vobs.d`, `particles.d` |

## Approach

**Engine** — the code will be shared by all the lights. It's shaders and renderers, so it makes them Claude Opus.

1. **Particle vortex.** Field `particles.d` `curl` {`strength`, `frequency`}, curl noise on CPU in `pfxbucket.cpp`. Plus air resistance `drag`.
2. **Sparks.** Speed pull length (`stretch`, in seconds of travel), minimum size in pixels, brightness by age from 1300 to 900 K.
3. **Flames in HDR.**
   - Core – up to 30–80× white scene before exposure; ceiling ×6 to raise for fire.
   - The tone of fire is the path that keeps the shade: the bright goes into white, not flat yellow.
   - Bloom is stronger for bright emission (brightness above ≈4× white), and not by mixing the entire frame.

   Full tonmapper frame - stepping 1e I have a separate pair "of | after".

   A test of its fire showed that first you need the limit of light of the lamp near: the wall behind the torch burned white, and the flame on it was lost. Discussion, three steps and acceptance — [flame-wall](fire-on-wall.md).
4. **Light in the stroke of flame.** The lamp reads the same "puffing" signal as the emitter flame: 5,5–7 Hz and shivering ±15–25 %. Position shakes at 1–3 cm, radius of 5–8 cm source, light is made on 10–15 cm from the wall.
5. **marev** photocopy. Mask - particles of the marsh, checking the depth at the sampling point, 2–6 px; fade at the camera and further 15 m.
6. **Reactivity mask for particles**  TAA (1 in step): particles write alpha × emission weight in R8, the resolute cuts history and expands the mask clip.

**Content:**

7. **Torch flames - a ready-made simulation.**  SmallFlame01 sequence from Unity Labs (CC0, counted in Houdini), user choice 13.11.2026 ([note](flame-sim.md)):
   - card 21,75 × 33,6 sm centre head ⌀ 7 see, down 3,5 see below its top;
   - solid flame body to ~14 cm, languages to 25 cm part time; yellow core, orange edges;
   -  64 frame loop, 8×8, 65 cells/s.

   There is no pulse of 5,5–7 Hz in the loop itself: it is given by the `flicker` emitter. His simulation in Mantaflow for five circles of the kind of flame did not give.
8. **The effect `OWN_TORCH_FIRE`:**
   - 2–3 vertical flipbook cards and bright core;
   - sparks: 2–8 per second, life 0,6–1,5 s, vortex;
   - drops of resin: 0,2–1 per second, with gravity;
   - soot: 3–8 dark clubs on 1,5–3 s, from 10 to 40 cm.
9. **Torch in the port layered.** "The Red Lantern":
   - instead of `FIRE_MEDIUM`, its effect;
   - light - `FIRESMALL` with new flickering;
   - end of head smoldering: heat of the mesh `emissive`. The texture of the head is common with braziers, so the heat in it is not drawn. We do not do the end patch: according to the user 13.11.2026 ("the torch itself looks bad because it is still the 2002 torch of the year"), the torch gets its model with the heat of the burning part and the flame that covers it [`wall-torch-model`](../wall-torch-model/research.md).

**Range** [Inference]:
- further ≈25 m - one card, without sparks and haze, light without shadow;
- further ≈60 m - only a halo.

**Unrolling** — afterpilot:
- 145 the torch layer according to the rule "PFX next to the torch mix";
- torch in the hero's hand (`ITLSTORCHBURNING`) in a separate step: flame in local axes, tilt in speed, sparks along the path traveled, light with a shadow from the body without a hand;
- brazier effectually pole-size.

## Acceptance

View decides the user by clips, numbers - only fences.

- **Clips at night "at the Red Lantern",** player-permission Mac:
  - still camera on 1 and 3 m;
  - pass-by torch at 8 m;
  - each next to the original `FIRE_MEDIUM` and the user reference picture.
- **What to watch:**
  - kernel white, edges orange;
  - pulse without a strobe and no visible loop joint;
  - sparks visible and do not melt in TAA, there is no plume behind the flame;
  - soot dark;
  - the light on the wall flickers with the flame;
  - no stitch at the holder;
  - the mareze doesn't pull the foreground.
- **Xardas Tower** (23 torch:)clip and price of many lights.
- **Cost** — Mac M1 Pro, `perf.sh`, `JIVAT_GPU_PASSES=1`:
  - one torch near - no more than ≈0,5 ms GPU;
  - xardas Tower - no more than ≈1,5 ms GPU over the original;
  - CPU particles, no more than 0,1 ms.

  On 3080 [Inference] — 0,3–0,6 ms.

## Procedure

-  Ryzen flame simulation and engine code (1–6 points) do not require Mac play: they can be started immediately.
- Shoot and freeze on Mac – after measuring the night price of VSM, because Mac is playing one game at a time.

## Sources

1. https://repository.lboro.ac.uk/articles/journal_contribution/A_review_of_research_and_experimental_study_on_the_pulsation_of_buoyant_diffusion_flames_and_pool_fires/9547682
2. https://ira.lib.polyu.edu.hk/bitstream/10397/106470/1/Xia_Vortex-Dynamical_Scaling_Theory.pdf
4. https://homo-deus-lab.pages.dev/lab/fire-engineering/fire-plume/
5. https://altierra.guidesite.co.uk/index.php/Lighting
6. https://pmc.ncbi.nlm.nih.gov/articles/PMC5579016
8. https://doaj.org/article/e1f6150375d34550b932dcc1b91f1c36
9. https://www.frontiersin.org/articles/10.3389/fmech.2021.651135/pdf
10. https://cameo.mfa.org/wiki/Color_temperature
12. https://polycount.com/discussion/comment/1136845
15. https://realtimevfx.com/t/bruno-afonseca-sketch-48/19028/24
16. https://realtimevfx.com/t/justin-cherry-realtime-vfx-reels-2021-back-4-blood/18495
17. https://simonschreibt.de/gat/battlefront-ii-layered-explosion/
20. https://lilys.ai/es/notes/unreal-engine-5-20251128/fire-simulation-fx-unreal-niagara (lesson retelling, weak source)
21. https://forums.unrealengine.com/t/4-22-niagara-curl-noise-force-broken/124765
22. https://developer.nvidia.com/gpugems/gpugems2/part-ii-shading-lighting-and-shadows/chapter-19-generic-refraction-simulation
23. https://community.khronos.org/t/problem-building-a-heat-effect-using-a-particle-engine-with-screenshots/36776?page=3
24. https://www.froyok.fr/blog/2024-12-refraction
25. https://github.com/ReForge-MMD/ray-mmd-reforge/wiki/Color-Grading-&-Tonemapping
26. https://forums.unrealengine.com/t/strange-color-differences-4-19/108109
27. https://dev.epicgames.com/documentation/unreal-engine/color-grading-and-the-filmic-tonemapper-in-unreal-engine
28. https://docs.unrealengine.com/4.26/en-US/PythonAPI/class/GaussianSumBloomSettings.html
29. https://developer.valvesoftware.com/wiki/Lightstyle
30. https://forums.unrealengine.com/t/niagara-flame-not-casting-shadows/1643513
31. https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/Components/UPointLightComponent/SoftSourceRadius?application_version=5.4
33. https://gpuopen.com/manuals/fidelityfx_sdk2/techniques/super-resolution-temporal/
34. https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-material-properties?lang=en-US
35. https://realtimevfx.com/t/ue-5-1-temporal-super-resolution-ghosting/21610
36. https://dev.epicgames.com/documentation/unreal-engine/scalability-and-best-practices-for-niagara
37. https://forums.unrealengine.com/t/best-practices-for-optimizing-niagara-vfx-for-performance-in-ue5/2656339
38. https://nvlpubs.nist.gov/nistpubs/Legacy/IR/nbsir79-1910.pdf (McCaffrey, flame-zone)
39. https://journals.plos.org/plosone/article?id=10.1371/journal.pone.0250497 (Medina-Alcaide  2021, and experimental torches)

## Done

**With 14.11.2026 in Work Content – Set `working-18`:** fire on [torch-model](../wall-torch-model/README.md) with winding and heat - the same flame atlas, the card is wider, side flames and tongues are added on the winding; part of `torch-model-8` took place `torch-fire-1`. Except "for the Red Lantern," it burns 23 torch of the tower of Xardas, and 15.11.2026 (set `working-21`part `torch-model-9`;  16.11.2026 — `working-22`, `torch-model-10`, lamp without) trembling - 119 torches of the rest of the island, without shooting and measuring; [tower](../wall-torch-model/README.md#cost) measured: on Mac, there is no difference within the range, on RTX 3080 - about +0,14 ms per frame in 8,2 ms. The entry below is about recruitment `working-16`.

**Torch in Work Content (13.11.2026): 9 "Method", without head heat.** The fire of the torch of the "Red Lantern" is included in the work content of the game `working-16`.

- **Part of the set** — `torch-fire-1`: `scripts/content/fire/torch_fire_content.py --set torch-fire-1 --atlas smallflame01.dds` puts in staging effects, flame layer and atlas. The soot takes the texture of `OWN_HUT_SMOKE` from the part of the `motion-5` port: the texture lives in one part.
- **Set** — `building_set.py compose working-16 working-15 torch-fire-1`, later `enable working-16`.  `working-15` files unchanged, three torch files added ([pipeline-book](../../../../docs/remaster-pipeline.md#plan-and-log)).
- **In the real world** same look as the sample. The pairs of "`working-15` | `working-16`"at night on Mac in player resolution brightness span in the flame frame at the front 8,2 → 73,3, with 3 m 8,7 → 80,4; torch-plaster (219, 201, 182) → (183, 128, 67).
- **Playing with Default Content and Old Saving:** three layers applied, `lit=1` torch, saving loaded.
- **You need a binary no older than that 13.11.2026.** The older one does not know the `hdr` and `light` fields, skips the torch files and shows the old torch; the rest of the content works.
- **Not done: heat of the head.** The torch head takes the texture of `MOMEBRAZIER`, common with braziers and other torches of the world, so the heat mask in it is not drawn. I need my own little model-twisted end with material `emissive`; it's a separate step with your acceptance.

Files - `wall-torch/fire/working-16/` on storage: pairs `pairs.png`, clips `pair-*.mp4`, the sheet of the day `day.png`, runs in `runs/`.

**Light of the torch: base lamp from the layer (13.11.2026)paragraph 3, step 3in.** View received by 13.11.2026 user by pairs and clips with Ryzen. Before the infusion, the same views are filmed on Mac in player resolution: the numbers matched with the Ryzen ([journal](fire-on-wall.md#3c-shooting-mac-2026-11-13)).

- **Editing the base lamp on site** — operation of `light` layer `vobs.d` on id lamp: color, range, its light limit near `near`, flame size, flickering on the emitter signal (`flicker_from`, `jitter_cm`). Places and classes of lamps record does not change, so saves open as before.
- **The torch lamp "of the Red Lantern"** (id 20160): in the database, she flashed between pale pink (184, 122, 107) and dark red (152, 54, 54) in its beat. Now the color (230, 84, 15), the limit near 8 instead of the total 30, the brightness follows the flame signal, the light trembles at 1,5 cm.
- **Outcome.** The plaster on the torch became orange and darker, (181, 126, 65) instead of (210, 194, 174), and the flame reads from the front and from 3 m. The brightness span in the flame frame increased from 39 to 74 at the front and from 47 to 78 s 3 m. The lamps on the poles have not changed.
- **What's wrong.** In the daytime, the wall at the torch also became yellower: the light of the lamps during the day the engine does not extinguish, before it was almost white and did not catch the eye. At dusk, it is true, at noon, it is not. Total balance of lamps and daylight in 3clunker.

Analysis, numbers and samples — [flame-wall](fire-on-wall.md#3c-analysis-and-method).

**Flame: form of amplification and glow (13.11.2026)paragraph 3, step 3b.** It was not accepted separately: it is included in the accepted form 3in. On Mac removed 3in.

- **Form of night amplification** —  `hdr` field of its effect (`particles.d`): the edges of the flame take 6 % of night gain and remain orange, the core takes everything and reaches 128 white.  `OWN_TORCH_FLAME` — `{"from": 1, "to": 10, "edge": 0.06}`, the color of the 255 particle instead of Q 210.
- **Glow** — the first step of the blomb gives pixels brighter than the 2–6 white frame to ×11 of their light: a halo around the core of the flame instead of the removed one `ZFLARE6`. General editing, switch `JIVAT_BLOOM_GLARE=0`.
- **Outcome.** Against a dark background, the flame turned orange with a hot core and a warm halo. On light plaster it did not get better: the wall is almost white, additive flames have nowhere to add. A sample with an orange light of the lamp showed that the 3 in step solves there.

Analysis, numbers and samples — [flame-wall](fire-on-wall.md#3b-analysis-and-method).

**Limit of light of the lamp near (13.11.2026)paragraph 3, step 3.** The light of the lamp on the surface above the 0,4 limit is smoothly bent and the limit does not exceed the limit;  30 units of light at the edge of the range. The wall in 40 cm from the torch no longer fades into white, the light of the lanterns at 1 m and does not change further. `JIVAT_LAMP_KNEE=0` returns. View accepted by user 13.11.2026. On Mac removed 3in. Disassembly and sampling — [flame-wall](fire-on-wall.md).

**Torch effect, sample (13.11.2026): item 8 "Method".** Fire at the Red "Lantern Torch". The type of flame and light is accepted with step 3 in the working content - with the set `working-16`; general reception of the torch (soot, drops, passage at 8 m, Xardas Tower, price) ahead.

- **Effects** — [`fire/content/particles.d/wall-torch-fire.json`](fire/content/particles.d/wall-torch-fire.json):
  - `OWN_TORCH_FLAME` — one vertical card 21,75 × 33,6 cm with atlas SmallFlame01, 65 frames/s, `steady`;
  - `OWN_TORCH_SPARKS` — 5 sparks per second, life 0,6–1,5 s, vortex and resistance, as in the mechanics show;
  - `OWN_TORCH_DROPS` — drop of resin once every two seconds, falls with g, life 0,65 s;
  - `OWN_TORCH_SOOT` — soot: 2,5 clubs per second on 2,2 s, from 10 to 40 cm, smoke texture of huts.
- **Layer** — [`fire/content/worlds/NEWWORLD/vobs.d/wall-torch-fire.json`](fire/content/worlds/NEWWORLD/vobs.d/wall-torch-fire.json): removes `FIRE_MEDIUM` (id 20158) and the halo of `ZFLARE6` (id 20161), puts four emitters, with the step 3 in ruled by the torch lamp (id 20160). Flame - with `flicker` 6 Hz ± 20 %. Center of the card of the flame - `406.4 144.3 -3086.5`: its bottom on 3,5 cm below the top of the head. The situation is adjusted by personnel from both sides.
- **Installation in the content folder** — `scripts/content/fire/torch_fire_content.py <папка> --atlas smallflame01.dds`. The script does not write to the installed content: the torch gets there as part of the working set (`--set`, the record above).
- **Shooting** — `scripts/content/wall-torch-fire.bench`: night, three views with clips on 6 s - along the wall with 1 m, front with 1 m, three quarters with 3 m. Filmed on Ryzen in 1920 × 1080, original (`JIVAT_CONTENT=`) and our. On Mac this script was shot later, with stepping 3in.

**What the footage showed.**
- **In a dark background, the flame reads.** View along the wall: languages with clear edges, yellow core, orange edges, standing on the head. The original has a rainbow halo ring and a blurred yellow spot on this spot.
- **On the illuminated wall, the flames disappear.** View from the front and with 3 m: plaster behind the torch is carved into white, the additive flame on it is almost not visible, the head looks unlit. The light of the lamps on surfaces grows with no ceiling at night exposure (`light.frag`, `max(1, exposure)`), and the brightness of the flame is limited `EmissiveMaxGain` = 6 (`main.frag`). The original hides it with a halo.  3: "Method": fire in HDR, tone and exposure.
- **The color of the particle is almost not affected.** The flame with 210, 110 and 55 color looks the same: it is behind the white dot of the tonmapper.
- **The torch light remained the original.** The layer does not remove or move the base lamps: they are referred to by the save. The second lamp with a `flicker_from` over the original illuminates the wall even more strongly. Light in the stroke of the flame needs a signal binding to the base lamp - reworking the layer in the engine. Made step by step 3in.
- **You can't see the soot at night** on a dark background, drops of tar in the frames did not get. They need to be checked by a separate type.
- **A screenshot of the script is taken on a later frame.** Without `wait`, the following view enters the file between `shot` and changing the camera.

Files - `wall-torch/fire/` on storage: pairs of `pairs.png`, videos `pair-side-1m.mp4`, `pair-front-1m.mp4`, `pair-far-3m.mp4` ("original | ours,")runs in the `runs/`.

**Flame (13.11.2026): item 7 "Method".** The flame atlas is assembled from the finished SmallFlame01 (Unity Labs, CC0): `scripts/content/fire/flame_cells.py` puts frames into a cell `fire_atlas.py` packs, `flame_pulse.py` measures flame zones, pulse and lift, `flipbook_clip.py` shows loop as engine. Atlas – `wall-torch/flame-sim/ready/smallflame01.dds` on storage, it is not yet installed in the game: this is a point 8. Progress, five circles of its simulation and measurements — [flame-note](flame-sim.md).

**Engine, part 1 (5.11.2026): 1, 2 and 4 ".** Fields of Effects `particles.d` layer lamps; format — [world-view](../../../../docs/asset-migration.md#world-data). The effects of the base and their without new fields go the same way.

- `curl` {`strength` m/s², `frequency` periods per metre `speed` m/s} - divergent field: the rotor of the sum of six flat waves according to the world position of the particle, on CPU (`graphics/pfx/pfxmotion.*`).
- `drag` (1/) c speed attenuates to zero. A step with `curl` or `drag` is divided into steps up to 20 ms, resistance and gravity on the step are considered exactly.
- `stretch` (c) - orientation of 3 to `pfx.vert`: the card looks at the camera and stretches along the apparent speed, length = size + |v|·stretch.
- `minPixels` — the smaller sprites are drawn by this size, the alpha falls in relation to the area.
- `flicker` emitter {`pulse_hz`, `jitter_hz`, `amount`, `seed`} multiplies the brightness of its particles when unloaded. Lamp with `flicker_from` takes the same signal, with `jitter_cm` shaking position. Journal of both — `JIVAT_FLICKER_LOG=1`.

**Checks.**
- `gothic-vob-layer-test`: 3115 check-up. The path at 15–144 k / s differs from the step 1 ms less than by 5 %.
- Price 2000 particles with a vortex - 0,062 ms CPU per frame 17 ms, three runs in a row Mac. There were no games on it, the average load of 14–38 from other people's processes;  280–380 was previously under 0,058–0,064 ms.
- Flickering: in the run-up display, flame and lamp signals are in 469 total frames, the largest difference is 0, signal 0,82–1,17.

**Without their fields, the frames don't change.** Binary branch versus binary of its base in `main` (`208fcbe8`) and the "noise binary branch twice", Mac, 800×600. Number of pixels that differ by one and the largest difference (0–255):

| Footage | branch ↔ main | branch () |
|---|---|---|
| `city-hearth-fire-fb`, 10 edda-field | 8 non-distinguished; `edda-12`  `edda-12-b` — 391 and 308 pixels, up to 2 and 4 | 6 non-distinguished; `edda-12`  `edda-12-b` — 70 and 66 pixels, up to 2; `edda-12-close(-b)` — 1 and 2 pixel |
| `harbour-night-1..4`, `JIVAT_VSM=0` | 5, 0, 1, 50 pixels, before 1, 0, 1, 16 | 2, 0, 17, 61 pixel, before 2, 0, 2, 5 |

The difference lies in fire and particles, where the noise; in the first run of the harbor, `harbour-night-1` noise gave 95 pixels to the pixels 74. The harbour angles are shot with `harbour-night.bench` screenshot ( `harbour-night-1..4` angles from the `vsm-clips`). Script, `cmp2.py` comparison and frames of all runs - in `wall-torch/particles/compare/` on storage.

**Mechanics display** — `scripts/content/wall-torch-particles.bench`, layer and effect — [`particles/content`](particles/content). Night, 2 m, camera along the wall, a little closer to it than the flame: behind the torch dark rock and sky. Filmed in 1920×1080 (`BENCH_VID_RES=0 TEMPEST_WINDOW_SIZE=960x540`), in the same content: the original `FIRE_MEDIUM` and the same with `OWN_TORCH_SPARKS_DEMO` from the `FIRE_SPARKS`. Sparks: 8 per second, 3 mm, `minPixels` 1,5, `stretch` 1/40 s `curl` 1,5 m/s² × 4 period per metre `drag` 2/s  1300 → 900 K (`255 95 10` → `255 50 0`, alpha to the end 1/4ok T⁴), life 0,7–1,5 s Files on `/Volumes/shared/gothic-ai/wall-torch/particles/`:
- `torch-2m-orig-vs-demo.mp4` — video by 6 s "Original | ", 3840×1080;
- `torch-2m-orig-vs-demo-crop.mp4` — the same is the 640×720 cutout around the flame;
- `torch-2m-orig-vs-demo-taa0-crop.mp4` — showing with `JIVAT_TAA=0` vs. the original;
- `torch-2m-orig-vs-demo.png`, `torch-2m-b-orig-vs-demo.png` — two-shot;
- `runs/` — source footage, clips and flicker magazine.

 `demo/` and `orig/` folders are also in the same place – the first shot with an illuminated wall behind a torch.

**What the footage showed.**
- **Sparks need a lifting stream.** `drag` it is fast, but the particles have no flow over the flame. Gravity-wise `FIRE_SPARKS` (−1,5 m/s²) and `drag` 2/c spark drops at speed 0,75 m/s it rises to ~30 cm and returns to the flames. In the show, the flow is set by the acceleration upwards `flyGravity_S` `0 0.0002 0`: at `drag` 2 / s, the spark carries upwards ~1 m / s, the vortex rocks it.  `OWN_TORCH_FIRE` needs the same reception or flow field.
- **TAA eats about two-thirds of the light spark.** The greatest excess of red above the background in the area above the flame 1080p,frames 30/60/120/150 TAA — 52, 47, 45, 54; without TAA — 153, 161, 117, 97, bright pixels three times larger. `minPixels` retains a spark light less than a pixel, but does not protect it from cutting off history in a resolution. Reactivity mask of particles (point 6 ").
- **The ceiling of brightness.** Color of the particle - 8 bit, fire intensification at night - up to ×6 (`EmissiveMaxGain`).  1300 K spark (nearly pure red, low brightness) with alpha less than 1 remains dim. This is 3 "Method" - fire in HDR.

Tone of fire, bloom, marsh and mask TAA - the next task.
