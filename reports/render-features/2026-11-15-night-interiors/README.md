# Night and interiors: research before the first step

Status: research, 2026-11-15; [step 0](#step-0-done-2026-11-15) the same day, [step-pilot 1](#step-1-windows-pilot-on-the-house-near-the-market) and [step 2](#step-2-one-state-of-the-house) were made at the same time; the type of step 2 the user received on the frame sheets; [contact shadow measurement](#3-step-measurement-of-contact-shadows) done at the same time; [lamp-light](#step-4-screen-beam-of-lamps) built, the view of the user took the clips.  1 [kickback](../../../docs/graphics-plan.md#procedure-for-impact): windows glow by the time of day, lamps shine in the air, contact shadows. The user said to start ("Yes, start"). There's no code in the study itself;  0 step is described at the end of the.

Sources: Engine code audit (links to files)below, two open source reviews (links in text). Where number is an estimate, not a measurement, it is said.

## Summary

- **fix first.** The glow of their materials on the PC by default was not drawn: it was added only by `ambient_light.frag`, and with GI samples works `probe_ambient.frag`, where this additive was not. Confirmed in frame and corrected — [step 0](#step-0-done-2026-11-15).
- **Windows is the first and most noticeable step.** The real window is dull at night: on 3–7 steps brighter than the walls under the moon. We have a lighting mechanism, but it's made under the charcoal; it needs window mode, curved by time of day and masks in the textures of windows.
- **Contact shadows – the second step, to start with measurement.** The shadows of the sun we have already with the texel 0,5 cm close. The gap was expected at the lamps and grass. [Measurement](#3-step-measurement-of-contact-shadows) he said, The sun is the light of the light, and the light of the light.; lacks small shadows on the face under the lamp, shadows of grasses and shading at the support where direct light does not reach.
- **Lamps in the air - not now.** In clear air, the halo of the lamp is the glare of the eye and lens, it is already made by the bloom. Volume light is only visible in the haze and fog, and we do not have weather with haze. The step makes sense along with the decision about weather or smoke in the premises.

## Purpose and framework

The goal is a night city and rooms in which the light tells about life: where they do not sleep, there is a window that shines; the candlestick is on the table, not hanging above it.

Frames of [art-bible](../../../docs/khorinis-art-bible.md):

- "The city is dark in the shade day and night. Do not lighten or add light that was not".
- At night, glow: windows of taverns and hotels, lead windows of the upper quarter ("stronger than in the lower city", [plan](../../../docs/world-detail-plan.md)), waterfront lanterns.
- In the lower city, windows are small closed shutters. There is only light in the cracks.
- The main detail of the port huts is a large lead window (model `NW_CITY_WINDOW_WOOD_OUT_01`, 43 in the city).

## 1. Windows

### Reference

Measured and cited:

- Candle - about 1 cd, 1850 K; the brightest spot of the flame is about 16 000 cd/m² ([light-light](https://compuphase.com/electronics/candela_lumen.htm), [color-temperature](https://en.wikipedia.org/wiki/Color_temperature), [flame-brightness](https://amper.ped.muni.cz/light/luminance/candle/)).
- The full moon gives 0,05–0,3 lux, the moonless clear sky - about 0,002 lux ([moonlight](https://en.wikipedia.org/wiki/Moonlight)).
- Glass was expensive. Windows were tightened with oily cloth or parchment, horn plates were inserted, small glasses in lead ([survey](https://buildingconservation.com/articles/histwindowglass/histwindowglass.html)). The shutters were locked at night; by 21–22 hours lay down, the fire was covered, not extinguished ([Ekirch in retelling](https://humanprogress.org/grim-old-days-roger-ekirchs-at-days-close-part-2/)).

Reconnaissance assessment (brightness of L = E·τ/π window when passed 0,3; there were no reliable numbers of horn and fabric transmission):

| Chance | Brightness, cd/m² |
|---|---:|
| Candle in the meter outside the window | ≈ 0,1 |
| Candle in 2–3 m | 0,01–0,03 |
| A hearth and a few lights, a tavern | 0,5–2 |
| Plastered wall under the full moon | ≈ 0,01 |
| The wall under the stars | ≈ 0,0003 |

The conclusion for us: the window is brighter than the lunar wall by 10–100 times, that is, on the 3–7 exposure stages. Light from a window on the ground two meters away – about 0,07 lc, full moon level: faint spot on a moonless night, under the moon almost nothing.

### How other projects handle this

- **Mask of glow and chance at the window.**  City Sample from Epic has the proportion of windows turned off, the range of brightness and color, a random number per instance ([analysis](https://www.versluis.com/2025/10/how-to-change-the-distribution-of-lit-windows-in-epics-city-sample-project/)). A common recipe is a window number or hash against a time threshold.
- **False interiors** (interior mapping) — large-sized ([receptionist](https://joostdevblog.blogspot.com/2018/09/interior-mapping-real-rooms-without.html)). A small window with a horn or shutters is not needed: parallax behind it is not visible.
- **Light from the window.** Lumen it takes the glow of surfaces in GI, but small bright sources make noise ([documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine)).  ELFX mod for Skyrim came up with the rule of "light only where there is a source" and removed false lights outside the windows.
- **Away.** GTA V draws distant lights with thousands of small cards ([frame-review](https://www.adriancourreges.com/blog/2015/11/02/gta-v-graphics-study-part-2/)).
- No primary sources on how the windows are made in "the Witcher 3", Kingdom Come, and RDR2 are available.

Pitfalls:

- all the windows light up at once and the same;
- the window is shining and the inside of the house is dark;
- the light is set for the day, burns out at (night City Sample);
- the exposure swings when the window enters the frame;
- squirrels of light flicker under TAA;
- the light disappears on far-flung levels, and the city loses its night silhouette.

### Our engine's capabilities

Aye (ways from `Jivat/`):

-  `"emissive"` 0–1 in `materials.json` (`common/resources_textures.cpp:220`), only in materials with a map ORM (`common/graphics/material.cpp:93`). Mask alpha ORM.
-  G buffer: `shader/materials/main.frag:615` - the proportion of the glow goes to alpha ORM, the albedo darkens on this share, the share "breathes" spots (`emberBreath`).
- Addition of light: `shader/lighting/ambient_light.frag:166` - color on the heat scale (`emberColour`), gain under exposure to ×6.
- The sign of night `isNight` and the direction of the sun are in the common block of the scene (`shader/scene.glsl`), but the materials do not read them. There's no game hour in the block.
- Including the time of day is only the hearths and lanterns of the original (`Wld_SetMobRoutine`, `common/world/objects/fireplace.cpp:23`). The lamps of their layer burn around the clock (`common/world/voblayer.cpp:459`).

Gaps:

1. **Glow under GI samples.** `probe_ambient.frag` he didn't add it. With 2026-11-15, the sample is silent on RTX, and the PC heat didn't glow, remaining darkened by the albedo. Corrected in step 0.
2. **Coal mode.** Color is a heat scale, not a glass color; albedo dimming and "breathing" windows are not needed.
3. **No random phase on the window.** In the fragmentary shader comes the number of the basket of material and the place in the world. The phase can be taken hashem from the place, as if `emberBreath`.
4. **The glowing lights nothing.** Samples illuminate hits with the sun, lamps and sky (`shader/lighting/rt/probe_lighting.comp`). In the scene of rays in geometry only diffuse texture (`common/graphics/rtscene.h:47`).
5. **The mask is not in textures.** The original windows are painted in the walls (`NW_CITY_WINDOW_03`, `NW_CITY_RICH_WINDOW_01`, `NW_CITY_FACHWERKBASEMENT_WINDOW_01`). Glow only works on its ORM materials, so each window waits for its texture with a mask.
6. **No benchmark.** The track track tracker does not know the glowing surfaces (`shader/lighting/pt/pathtrace.frag`).

### Approach

- **Step 0, done.** A frame with and without samples on Ryzen; glow additive transferred to the common place of both paths of ambient light.
- **Step 1, pilot in one house with a real window** (lead-window):
  - window mode of the material: color - albedo of glass with a warm shade 1700–2000 K, without dimming and "breathing", slow flickering 5–15 %;
  - curved in height of the sun and hash from the window: windows light up at dusk at random, go out in the class - house, tavern, guard post, empty house;
  - brightness is given relative to the night wall: 3–7 steps, the window of the house below the threshold of the luminosity of the bloom (2–6 white frame), the tavern can touch it;
  - no glowing.
- **Step 2, One State of the House.** The window and lights inside lead to one source. To do this, the layer lamps need a schedule, and the hour of the game - a place in the block of the stage so that the shader and the processor read the same hash. Who sets the time off is a game, not a plan.
- **Step 3, light from the window.** One cheap lamp with no shadow at the nearby windows of the first floor, (weak moon level). Glow in sample hits will require ORM in the ray scene - delayed.
- **Later:** glow at far-flung levels (step D6 [landscape-plan](../../../docs/landscape-plan.md)), light in the crevices of the shutters of the lower city.

### Acceptance

View is taken by the user on clips:

- twilight from a still camera, 17:00–23:00 accelerated: windows light up and go out at random;
- walkway on the moon and moonless night;
- entrance to a house with light and to a dark house: outside and inside converge;
- noon: no glow.

Limiters: brightness of the window to the wall in the steps on the HDR frame; exposure trail when turning the camera through the window; price 0,3 sms-card 1440p on RTX 3080.

## 2. Contact shadows

### Standard and experience

- The gap of the shadow at the support gives a shift that grows with the size of the map's texel ([Microsoft](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/common-techniques-to-improve-shadow-depth-maps)).
- Epic with virtual maps, contact shadows for sharp contact are no "longer needed"; they are left for what is not drawn in cards, and for grass ([documentation VSM](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine)).
- Screen beam on the depth buffer: Unity HDRP 0,5–1,3 ms at PS4 in 1080p ([documentation](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@14.0/manual/Override-Contact-Shadows.html)).  Bend Studio (Days Gone) — 60 samples without noise, open source code under the Apache 2.0 ([description](https://bendstudio.com/blog/inside-bend-screen-space-shadows)).
- Simple beam with noise on RTX 3080 in 4K: 8 samples - about 0,23 ms, 32 — 0,95 ms ([modder measurement](https://frostbone25.github.io/p/ff7-rebirth-contact-shadows/)).

Traps: the thickness of the surface in the depth (buffer little - light leaks, much - false shadow); the screen behind the screen does not give a shadow; double-dimming SSAO; the object in the hand in front of the camera casts a false shadow on the world.

### Our engine's capabilities

- Sun: Texel VSM near 0,5 cm, filter 4×4 with receiver plane (`shader/virtual_shadow/vsm_sun_shadow.glsl:58`). Here the gap should be small.
- Lamps: The receiver plane is shifted to the bulb at 0,5 cm and Texel, and reports directly call this a weakening of the contact shadow ([one-sided](../2026-11-10-lamp-one-sided/README.md), [shadow-shatter](../2026-11-11-facet-shards/README.md)). On Mac, the lamp shadow is rigid, in one sample.
- There is room for the screen beam: `direct_light.frag` already reads depth and restores the point of the world (`shadowFactor`, `:216`). Buffers of depth, normals and movement on this passageway are available.
- SSAO only obscures ambient light and is off under samples (`common/graphics/renderer.cpp:1268`), so there will be no double dimming on the PC.
- Rays: hero, NPC and grass in the scene no rays. A short beam on it will not give shadows from the legs and face, and the path tracer for characters is not a benchmark.

### Approach

- **Step 0, freeze.** Couples of close-ups "as now | standard": a mug on the table by the candle, feet on the pavement at noon and in low sun, face under the torch, grass against the wall. For fixed objects, the standard is a track tracer with one direct light; for characters, a shadow with a large number of samples. The bottom line is where the gap is visible to the eye.
- **Step 1.** The screen beam where the measurement showed the gap. Waiting: first lamps (close to pixel, 12–16 samples with noise under TAA), sun for grass. The result multiplies the direct light of its lamp only.
- Short rays on the scene of rays - after it hits the characters; we're not taking it now.

### Acceptance

Clips "off | on with a" flyby: mugs and plates at the candle, feet on the pavement, face large, grass against the wall, weapons in hand in front of the camera no (false shadow, the)character on the edge of the screen (shadow does not pop out). The limiter is the price RTX 3080 on Mac.

## 3. Lamps in the air

### Reference

- The range of visibility and attenuation are related to the Koschmider formula: V = 3,912/σ ([appearance](https://en.wikipedia.com/wiki/Visibility)). Score: clear night - σ about 0,0001–0,0002 1/m, haze - 0,002–0,004, fog — 0,02–0,08.
- Visible halo around the source - multiple scattering; at optical thickness to 1 ", halo is not visible" ([Narasimhan and Nayar, 2003](https://cave.cs.columbia.edu/old/publications/pdfs/Narasimhan_CVPR03.pdf)).
- Intelligence assessment: the brightness of the air on the beam in a meter from the lamp relative to the white wall at the same distance - about σ·π·d/4. This is 3 % in thick fog, 0,3 % in haze and 0,02 % in clear air.

Conclusion: on a clear night, the halo around the torch is the glare of the eye and lens. It is given by the bloom, and we have it (glow from places brighter than 2–6 whites).

### Our engine's capabilities

- The fog counts only the sun and the sky (`shader/sky/fog_view_lut.comp`). Its volume is 128×64×32 for the entire range of the view, the layers are linear in range: there are almost no layers per meters of the lamp.
- Air density – atmospheric constants (`shader/sky/sky_common.glsl:9`), the path of the beam is stretched by 50 times. In my estimation, this is 0,0002–0,002 1/m near the ground: clear air and a light haze. I didn't check the units in the frame.
- Lamps are drawn in volumes of one, there is no list of lamps on tiles; at night, you can see them in the harbor 1 591 ([measurement](../2026-11-03-lamp-shadows/step-2a.md)).
- Weather with haze or fog is not; rain-drawing engine.

### How other projects handle this

- Volume of cells with lamps: AC4 - about 1,1 ms on Xbox One, lamps without shadows ([Wronski, 2014](https://www.advances.realtimerendering.com/s2014/wronski/bwronski_volumetric_fog_siggraph2014.pdf)); Frostbite — 2,95 ms on PS4 s 14 lamps ([Hillaire, 2015](https://www.slideshare.net/DICEStudio/physically-based-and-unified-volumetric-rendering-in-frostbite)). I need a list of cell lamps; moving and flickering lamps leave a plume.
- Formula for a lamp without volume: scattering of a point source in a homogeneous medium is considered in a closed form ([Sun etc., 2005](https://cave.cs.columbia.edu/old/publications/pdfs/Sun_TOG05.pdf)). No shadows, price - a few operations per lamp pixel.
- Traps: light of the lamp in the air behind the wall, "milk" frame, different flickering of air and walls.

### Conclusion

With the present air, the honest contribution of lamps to the fog is not visible to the eye. Building a volume with lamps now - work without results on the screen. The step comes back with one of the solutions:

- weather with haze or fog night (haze of the port);
- smoke in the premises (tavern, forge).

Then the formula goes first to the lamp in its passage of light: it falls on our drawing of lamps in volumes and costs nothing in clear air. The volume of cells - only if the formula is not enough.

## Order of steps

| № | Step | Ready when |
|---|---|---|
| 0 | Glowing of their materials under GI-samples - made | the heat of the torch on the PC by default glows the same as without samples |
| 1 | Windows: mode, schedule for the hour of the day, the pilot at the house at the market - the code and the frames are available | twilight and Night Street clips accepted by the user |
| 2 | Windows: one state of the house - made, the view is taken on frame sheets | entrance to the house with light and to the dark house converges with the view from the outside |
| 3 | Contact shadows: measurement of the gap - made, sheets are | the pairs are shown to the user, where to do |
| 4 | Contact shadows: on-screen beam of lamps - made, view accepted 2026-11-15 | videos " \| off" accepted |
| — | Lamps in the air | after the decision on the weather or smoke in the premises |

Shader code and window textures - work Claude ([rules](../../../AGENTS.md)).

## What we don't know

- What windows have been replaced by their own and how many have ORM.
- Passing horn, cloth and old glass: numbers - estimate.
- How the eye will behave with bright windows in the frame: the measurement goes through the window of the histogram 50–95 %, the windows should remain above it.
- The density of our air in units 1 / m - estimate by shader constants.
- Price of short beam on RTX 3080: published numbers not found.

## Step 0, done 2026-11-15

**Previous state.** With GI tests, the heat of its meddlings did not glow. In the working content (`working-18`), the glow is given to one material - the head of the wall torch `OWN_WALL_TORCH_FIRE` (heat in the folds of the winding); the stains in the work set do not have it. Therefore, the check was on the torch "at the Red Lantern".

**Change.** The glow counts one function of `emissiveMeshGlow` in `Jivat/shader/common.glsl`. It is caused by both shaders of ambient light: `lighting/ambient_light.frag` (formula former) and `lighting/rt/probe_ambient.frag` (additives have not been previously available).

**Verification.** Ryzen, RTX 3080, Vulkan,  1280×720 window, midnight, four types of torch head, particles hidden, lamp flicker frozen (`JIVAT_LIGHT_FREEZE=1`). Stand - [`emissive-probes.bench`](emissive-probes.bench), comparison — [`emissive_probes_compare.py`](emissive_probes_compare.py). One run per variant.

| Type | With the sample: pixels of heat | Adding red, levels from 255 | The pixels of the frame have changed | No rays: the pixels have changed |
|---|---:|---:|---:|---:|
| `side-close` | 4 624 | +61,5 | 0,84 % | 0 |
| `front-close` | 4 251 | +60,4 | 0,63 % | 0 |
| `side-1m` | 1 452 | +48,7 | 0,23 % | 0 |
| `front-1m` | 1 872 | +46,4 | 0,28 % | 0 |

- **The test heats up**, and only on the winding: the difference "to | after" lies in the frame of the torch head.
- **Without the rays, the frame hasn't changed** no pixels: the exact transfer of the formula.
- **The brightness of the heat converged with the path without rays.** In the same pixels, the average red channel with samples after editing is 86–111, without rays - 78–94 (before editing with samples was 36–51). The light is a little more intense, and the heat is a little more intense.

![Before editing, after editing and the difference ×8: four types of torch head with samples](emissive-probes-sheet.jpg)

From left to right: before editing, after editing, the difference ×8; top-down — `side-close`, `front-close`, `side-1m`, `front-1m`.

**What I noticed along the way.** With the samples, the torch winding on the side is flooded with gold reflected light of the wall, and the heat on it is read weaker than on a dark winding without rays. This is the type of torch under GI, not the glow error; that's not changed.

**Not checked:** Mac (the samples are turned off, and `ambient_light.frag` considers the same formula through a common function - the frame on Metal did not shoot); phosphorus.

## Step 1: windows, pilot on the house near the market

Status: code and staff — 2026-11-15. The user left the glow with a base layer (choice "Glow + step 2"); there was no separate verdict on the Twilight clip. In working content from the set `working-20` ([switching](#incorporation-into-working-content)).

**Why is the house at the market, "not the real" window.** There are two of their ORM windows in the working set, both on this house: closed shutters in the half-timbered field (`NW_CITY_WINDOW_03`) and an opening in the stone base (`NW_CITY_FACHWERKBASEMENT_WINDOW_01`). Lead window of the port hut and windows of the upper quarter - original; they need a remaster circle with a concept. The shutters are appropriate only light in the cracks - and requires an art Bible for the lower city.

**Work completed.**

- **Field `window`**  `materials.json` records next to `emissive`: `{"lit": 0.6, "until": 23.5}` is the fraction of windows that light up at all and the hour by which half goes out. Record numbers and one-window evening — `Jivat/common/graphics/windowglow.h`.
- **One window, one repetition of texture.** Three of its numbers (whether lit, when, when extinguished) are taken from the repeat number and smooth noise from the wall site, so that two walls with the same repeats do not burn the same way. The middle of the repetition in the world is considered derivative; its error is near (estimated to ~10 cm in a meter from the wall; unmeasured) shifts numbers by hundredths and does not divide the window.
- **Schedule.** The first candles are in 21:15 (the sun sets in 21:33), the last one is an hour later; go out within an hour of `until`; rise and Extinction – 12 minutes; no one survives until dawn (04:45) except for `until` records 28,75. Candle sways slightly: up to 18 % brightness, each window at its own time.
- **The window light.** Warm candlelight (1,0; 0,45; 0,10) instead of a heat scale, the albedo doesn't darken. In G buffer, a 7 bit of clues next to the fraction of glow in alpha ORM; add both shaders of ambient light (`emissiveMeshGlow`).
- **Hour of the day** in the scene block (`dayHour`): occupied one of two free alignment fields, the block size is the same. The window numbers lie in the field of the `foliage` basket under the flag `BK_WINDOW` - the step of the basket array is the former.
- **Masks.** `scripts/content/window_glow.py pilot` clones a content folder, writes a mask into the alpha ORM of two textures, and adds fields to the recording; file doesn't touch. Mask is taken from the albedo: the light comes out where the picture gap. The sleeves are the slits between the sleeves (solid), the gap along the perimeter of the segments, the open joints of the boards, the knot. The base has a dark depth of the opening with a drawing of stones of the far wall.

![Masks: albedo, mask, albedo with light](window-glow-masks.jpg)

**Circles.** The first circle - the cracks were read by a neon grid: too bright, almost white, each joint shone to the full height, and candles lit up in the day sky the beginning (stood on the sky 20:15). Second – the evening is shifted to sunset, the brightness is lower by a third, the color is warmer, the joints of the boards shine only where the gap in the texture is opened. Third, the gap along the perimeter in segments, the opening of the cap is duller.

**Footage.** Ryzen, RTX 3080, Vulkan, 1280×720, default rays and tests, NPC hidden.  `scripts/content/window-glow.bench` test bench: four views of the house in seven moments.

![Side view: 12:00, 21:00, 21:45, 22:30, 23:30, 00:30, 02:00](window-glow-evening.jpg)

Left to right, top to bottom: 12:00, 21:00, 21:45, 22:30, 23:30, 00:30, 02:00.

![Without glow and glow in 22:30: side view and facade](window-glow-pairs.jpg)

On the left is the work content, on the right is the pilot; side view, bottom facade, 22:30.

The proportion of pixels in a frame that are warmer and brighter than with working content (red +10 levels and more blue) is one run:

| Hour | Sideways | facade | Front | At the base |
|---|---:|---:|---:|---:|
| 12:00 | 0 | 0 | 0 | 0 |
| 21:00 | 0 | 0 | 0 | 0 |
| 21:45 | 0,085 % | 0,152 % | 0,057 % | 0,150 % |
| 22:30 | 0,141 % | 0,375 % | 0,095 % | 0,258 % |
| 23:30 | 0,076 % | 0,361 % | 0,083 % | 0,248 % |
| 00:30 | 0 | 0 | 0 | 0 |
| 02:00 | 0 | 0 | 0 | 0 |

- **After midnight and day, the same shot as without light:** differences greater than 8 levels – no more than 0,0008 % pixels, this is the noise of the test bench.
- **Brightness of the slit to the wall** (facade, 22:30, brightness on the)screen: on average, 6 times brighter than the plaster field (2,6 step) the brightest 5 % - 31 times (4,9 step). Fence of study - 3–7 steps.
- **Twilight clip** — side view from 21:00 to 00:30, frame every three game minutes (`window-glow-dusk.bench`, build `window_glow.py clip`).  git is not lying.

**Checks.** `gothic-window-glow-test` (parsing and packaging of recordings, evening windows) – locally on Mac, 19 339 statements;  Ryzen was not intended for the target. The engine with shaders was assembled on Ryzen. After the early outputs in the shader (the window numbers are counted only on the mask texels and only from 21:15 before dawn), the same 28 frames were shot again and coincided with the third circle: differences greater than 8 levels - no more than 0,0005 % pixels.

**What I noticed along the way.**

- In the basement of this house is a lead window, a model of the original with dark glass, and inside is a lamp, and you can see it through the door. This discrepancy of "inside light, window dark" is treated with its material for the window model – step 2 and circle remaster.
- Light modest intentionally: from the square house at night - a dark silhouette with warm contours shutters. The glass windows of the tavern and the upper quarter will be noticeable.

**Not done or tested.**

- There was no separate acceptance of the view on the twilight clip: the user left the glow with a base layer and took the 2 step, in the frames of which these windows are.
- Price in frame not measured. Windows numbers are only counted on mask texels and only with 21:15 before dawn.
- Mac never filmed.
- Windows-objects with a single replay will receive the same numbers with neighbors: they need the object number in the fragmented shader.
- Light from window to street and one state of the house with lights inside – steps 2 and 3.
- The mask is written on top of ORM, which is decoded and compressed again; A set of source maps should write it from them.

## Step 2: One state of the house

Status: code and staff — 2026-11-15; view received by the user on the same day on the frame sheets ("I accept, pour in"). In working content from the set `working-20` ([switching](#incorporation-into-working-content)).

**User decision 2026-11-15.** When asked that the glow of the window is a substitution (the shutters themselves glow, the light from the room does not pass through the wall), the answer was yes, and the user chose: the glow remains the base layer, and the window communicates with the lights of the house. Real openings with light from the inside - only at houses that are rebuilt by the remaster.

### What's in the data

- **Lights inside houses - the lamps of the original**, there's almost no layer of lamps. Candle - model `NW_CITY_CANDLE_01` with three children: a picture of flame (decal `FIRE_COMPLETE_A0`) and two lamps, smooth and flickering. Oil lamp - model and two lamps. The focus is a lamp with `FIRE.pfx` particles, smoke and sound and a second lamp next to it.  `AMBIENCE_*` and `*_DARKBLUE` fills engine extinguishes when booting (`common/world/voblight.cpp`).
- **The original room does not feature the house.** The volume of rooms in the world 154, but their boxes overlap, and the neighboring houses are the same (`BOGNER` and `GRITTA` - one box); the interior walls of the shop and the hotel near the market are marked with sectors `ZURIS` and `HOTEL`, which divide one house on floors. The house describes a record in our content.
- **House by the market - two farms.** The first floor under the front half - Zuris's shop; the floor above it and the back half is a hotel.

### Work completed

- **Recording at home** —  `worlds/<МИР>/houses.d/*.json` content files (at first it was one of the files `houses.json`; folder appeared when included in the working content, so that each part of the set brings its own houses:)key, box center, (size, turn around the vertical and the) hour of quitting `until`. Without `until`, the house lies between 23:00 and 00:30 on its own key. Numbers and rules — `Jivat/common/graphics/houselights.h`.
- **Lamps.** The lamp of the world, which stands deeper than 20 cm inside the box, belongs to the house (`common/graphics/houselamps.*`). Lamps closer 80 cm to each other - one lamp. The lamps of the house go out one after another for nine game minutes before the break, the last one is exactly in the distance; in the morning, they return 05:30 and 06:30. Day and night the lamps burn as before.
- **Flames.** A picture of a flame next to a lamp disappears with it and returns in the morning.
- **Fireplace** he had fire and lamps burning all night long, and he had a fire, but not a fire.
- **Windows.** The window with the `window` field, whose middle lies in the box of the house (with the 50 field outside under the takeaway floor), goes out in the same nine minutes and to the end of the dark. Shader reads from the house block of the stage (up to 32 houses, three vectors) and the same hour of day as the lamps. The window outside all houses lives on its schedule, as if in step 1.
- **Lighting up the lamp.** `LightGroup::Light::setEnabled(true)` I've been out of range for years; now the lamp is returning its range.

### Pilot

`scripts/content/window_glow.py pilot` writes two houses: `market-zuris-shop` (23:00 retraction) and `market-inn` (retraction 00:30). The shop is in the file first: the dot takes the first house in order. `window_glow.py lamps --base <база>` prints lamps of the base in each house: in the shop of their 6 (candle, oil lamp and hearth - two), in the hotel 20.

Footage: Ryzen, RTX 3080, Vulkan, 1280×720, default rays and tests, NPC hidden.  `scripts/content/house-lights.bench` test bench: shop on both sides, hotel room, facade and basement at seven moments of the day. One run at a time.

![Inside: a shop on both sides and a hotel room in 22:30, 23:20, 00:50 and 06:40](house-state-inside.jpg)

From top to bottom: shop from the facade, shop from the back wall, hotel room; left-hand 22:30, 23:20, 00:50, 06:40.

![Outside: facade and basement in 22:30, 23:20 and 00:50](house-state-outside.jpg)

Average brightness of the frame, levels from 255:

| Type | 12:00 | 22:30 | 23:20 | 00:20 | 00:50 | 03:00 | 06:40 |
|---|---:|---:|---:|---:|---:|---:|---:|
| The facade shop | 51,8 | 37,8 | 14,9 | 14,9 | 14,8 | 14,9 | 50,9 |
| Backside shop | 45,1 | 36,2 | 25,3 | 25,2 | 25,3 | 25,3 | 45,4 |
| Hotel room | 49,8 | 34,0 | 35,4 | 34,1 | 21,8 | 21,7 | 50,0 |

- **Shop** after 23:00 darkens and remains in the light of the hearth; candle-light. **Hotel** light to 00:30, then also remains at the focus. K 06:40 the lights are back on both farms.
- **Outside**  22:30 glows the shutters and the doorway of the bench. In 23:20, only the light of the hearth is visible in the opening, the shutters of the hotel above the bench still glow.  00:50 all shutters are dark.
- **Previous windows** (`window-glow.bench`) before 22:30 matched the 1 step frames: differences greater than 8 levels – no more than 0,0005 % pixels. Then only what is different is what is gone. This run is taken to the edges of the flame and hearth.
- **Street lights** the frames of the house are the same: the lights of the square and the light on the pavement have not changed.

### Checks

`gothic-window-glow-test` complete with the house: the analysis of records of houses, a turned box with fields for windows and lamps, the lamps go out in turn and come back in the morning, the window of the house does not glow without a lamp inside, the house without a break. Locally on Mac — 26 385 statements.

### Not done or tested

- Clip of the passage to the house with light and to the dark house there: the view is taken on the sheets of frames.
- The record sets the retreat, not the tenants: Zuris and the guests do not know about it. To break away from the NPC routine is game logic, it is not included in the (graphics plan user decision 2026-11-15); the engine takes an hour to record `until` at home.
- The lamp goes out at once, without fading; the light in GI samples goes away in their normal time.
- The lamp is defined by the distance 80 cm, the flame is the name of the decal `FIRE*`. The lamp model's own glow, if it appears in its models, is not associated with the house.
- The fire is burning at full strength all night, it does not look covered.
- Houses are set by hand, one per remaster lap; more 32 houses block scene does not carry.
- Price in the frame measured later, it is within the noise — [measurement](#the-price-of-windows-and-houses-in-the-frame).
- Mac never filmed. Preservations were not checked: the state of the lamps is considered from one hour of the day and is not written in preservation.

## Incorporation into working content

2026-11-15, user: "Yes, turn it on".

- **Houses in parts.** The engine reads all `worlds/<МИР>/houses.d/*.json` files in order of names: each part of the set brings its own homes. Keys between files do not repeat, there are no more houses 32; the file that violates this is rejected entirely.
- **Part of the house is in the market** — `market-16`: copy of `market-15` with masks in alpha ORM of two window textures, `emissive` and `window` fields and file `houses.d/market-house.json` (`scripts/content/window_glow.py part --from market-15 --set market-16`).
- **Set** — `building_set.py compose working-20 working-19 market-16 --without market-15`. The `--without` key is new: part of the workset is left behind, and a new one takes its place. The collector transfers `houses.d` files along with a portion of the.
- **Bridging.** `working-20` different `working-19` four files (two ORM window `materials.json`, `composition.json`) and the added house file. The `house-lights.bench` shot with this set on Ryzen coincided with the pilot: the average brightness of the views from the inside is the same up to a tenth of the level.

What's not:

- Layers of meadow earth (`ground.sward`, `ground.earth`) collector from `main` does not tolerate: it adds an open source PR [#1426](https://github.com/kaifaty/GothicAI/pull/1426). The set is assembled with its edit applied at the time of assembly; merger #1426 assembly repeated by one team.
- The mask is still written over decoded ORM, not from the source cards of the asset.
- On Mac with working content, the game was not launched or filmed.

### The price of windows and houses in the frame

RTX 3080, 2560×1440,  `house-night` seat frame test bench (`scripts/bench/perf-house-night.bench`): house by the market in 22:05, windows glow, bench lamps and hotels are lit. Four runs interspersed - `working-20` and `working-19` (the same set without window masks and without house records), two each set:

| Type | G-window buffer, Ms | G-windowless buffer, Ms |
|---|---|---|
| square | 0,567 / 0,600 | 0,734 / 0,657 |
| cap-hole | 0,435 / 0,436 | 0,428 / 0,433 |
| shop-house | 0,276 / 0,271 | 0,290 / 0,278 |
| hotel-floor | 0,632 / 0,633 | 0,661 / 0,645 |

The glow is considered in the passage of the G buffer. On the view where windows occupy the most frame, it is more expensive on 0,005–0,01 ms; the difference between the sets is less than the spread between runs of one set. The time of the entire graphics card with windows is not higher (7,9–8,1 vs. 8,5–8,7 ms on the facade), the frame rests on the processor - 8,6–9,4 ms in both sets. The limiter in 0,3 ms is sustained.

```bash
BENCH_HOST=ryzen PERF_WINDOW=2560x1440 PERF_ENV='JIVAT_CONTENT=<набор на Ryzen> JIVAT_GPU_PASSES=1' scripts/perf.sh house-night
```

##  3 step: Measurement of contact shadows

2026-11-15, user: "Yes, contact shadows".  0 [method](#approach-1): Where shadow is missing from eye support. The code in the game didn't change that move.

### How it's taken

RTX 3080, 2560×1440,  `working-20` working content, lights frozen (`JIVAT_LIGHT_FREEZE=1`). Scenario: [`tools/contact-shadow.bench`](tools/contact-shadow.bench), 26 frames, three runs of the same types:

- **play** — how to draw by default: maps of shadows, rays, GI samples;
- **standard** — `JIVAT_VSM=0`: the lamps and the sun take a shadow with a precise ray on the scene of the rays;
- **without GI** — `JIVAT_GI=0`: ambient light gets SSAO instead of samples.

Sheets up [`tools/contact_sheets.py`](tools/contact_sheets.py). Before that, there was an exploration passage on 38 frames; it removed the extra views and added legs at the lantern, feet at the torch and the hero in the grass.

**The standard is not for everything.** In the ray scene there is a grid of the world and static objects. Picked objects (a circle, a cup, food), a hero and grass in it is not: in the standard they do not cast shadows. They are concluded by eye on the frame of the game.

### What do you see

| Chance | What's in the shot | List |
|---|---|---|
| Legs on paving stones, sunshine at noon | the shadow begins from the sole, there is no tear | [hold on](contact-holds.jpg) |
| Legs at the lamp at night, feet at the torch in the tower | same | [hold on](contact-holds.jpg) |
| A cup and a cup by the candle | shadow begins from the base; the core of the shadow of the circle is uneven, spots in 1–2 cm | [candle](contact-candle.jpg), [cup](contact-cup.jpg) |
| Candle stand | there is a shadow under the edge, but it is torn: the standard under the stand has a smooth dark stripe, in the game from it there are fragments | [candle](contact-candle.jpg) |
| Face at torch | there are no small shadows: from the nose on the cheek, from the chin on the neck, from the gate on the chest; the neck under the chin is lit in the same way as the face | [person](contact-face.jpg) |
| Feet in the shadow of houses (market in 20:30, no direct light) | there is no blackout under the sole, the foot is not tied to the ground | [shadow](contact-shade.jpg) |
| Hero in the grass | the grasses do not shade the ground at the root or each other; hero's shadow falls on the grass | [grass](contact-grass.jpg) |

![Contact held: sun, lantern, torch](contact-holds.jpg)

![Face of the torch: no small shadows](contact-face.jpg)

![In the shadow of the foot is not tied to the ground: play and run without GI](contact-shade.jpg)

![Grass: Grass grasses do not give shade](contact-grass.jpg)

### Why is that

- **There's no gap at the foothold.** The sun has no shift in normal, texel near 0,5 cm. The lamps plane receiver shifted to 0,5 cm and texel, but the face of the cube of the lamp near the camera gets to 512 texels (`vsm_mark_omni_pages.comp`: four pages on 128, one texel per four pixels of the screen): a meter from the lamp Texel about 0,4 cm. A shift of less than a centimeter eats the shadow only from the bottom of the object, and it is not read by eye.
- **Small shadows of lamps are lost in the filter.** The same texel and soft penumbra PCSS is not enough for details in 1–3 see: nose, chin, edge of the stand. From here, the fragments instead of a flat shadow under the stand and a smooth face.
- **Grass in shadow maps is not drawn.** The earth beneath it is darkened by a material multiplier (0,65 under standing grass), this dimming has no shape.
- **There's nothing to darken in the light of the support.** S GI-probation SSAO turned off: the samples consider the barrier themselves (`renderer.cpp`, `prepareSSAO`). But they consider him on the scene of rays, where there is no hero, NPC and objects. Therefore, in the shadows and in a room without direct light, the character stands on the floor without a spot under his feet.
- **Return SSAO as is little.** In a run without GI, the ground at the foot is darker than the far one at 5–17 % (the ratio of frame brightnesses "without GI / game" in the strips at the sole, normalized to the far ground); there is no blackout under the sole. The difference is barely visible on the sheet.

### Conclusion

Screen beam to the light source is not needed where the study was waiting for it:

1. **Character lamps.** Nose, chin, gate, fingers, folds of clothes. A short beam (10–20 cm) to the lamp over the depth buffer, the result multiplies the light of only this lamp. At the same time, he aligns the shadow under small objects at the candle.
2. **Sun on the grass.** A ray in 10–15 cm to the sun for pixels of grass and the earth below: the shadow of grass on the ground and on each other.
3. **Sun and lamps at the feet and at objects on stone** — no need: the shadow is already adjoining.

Dimming at the support in the ambient light is a separate task, the beam to the source does not solve it. She needs her own short research: shading a small radius over samples or shadow capsules of characters; ready-made SSAO gives too little.

### Not done or tested

- View assessed by still footage; no clips.
- There is no standard for objects, hero and grass: there are no rays in the scene.
- Face shot on the head of the original in one scene (Xardas Tower, torch in 2–3 m). On his hero's head and under a candle near unchecked.
- Mac not removed: there the shadow of the lamp is hard, in one sample, and the picture may differ.
- The price of the screen beam is not measured: the 4 step begins with it.

## Step 4: Screen beam of lamps

2026-11-15, users have selected from [measurement](#conclusion): "Character lamps". He took the view on the same day on the clips "without a | beam" I ("accept").

### Work completed

Short beam from illuminated point to lamp on depth buffer – `shader/lighting/lamp_contact.glsl`, call in light passage (`light.frag`) immediately after shadow from the map.

- **length of 20 cm, up to 12 steps.** Steps more often at the very point. The beginning of the step is shifted by noise on the pixel and frame, TAA smooths the edge.
- **Only his lamp darkens.** The beam counts where the shadow map said "lit," and multiplies the light of one of that lamp.
- **What you can't see is illuminated.** Beyond the edge of the screen, the beam breaks off. The surface closer to the eye than the beam, more than on the 10 cm is considered a foreign object in front of both: the sword in front of the camera, the hand against the background of the far wall do not give shadows.
- **The edge doesn't shadow itself.** In a low grid, the face is rib or back to the lamp, while the smoothed normal still takes light. The beam goes under the plane of such a boundary; the surface at the depth of this plane is the edge itself, not the barrier. Without this amendment, the edge of the shadow went steps along the edges.
- **Weak light without beam.** The light of the lamp is weaker than 3 % white to the tonmapper shallow shadow will not show; these pixels are most of the lamps. The beam is shorter than the 12 pixels on the screen is also not considered.
- **Hair without a beam:** hair cards take light by the shell, not the surface.
- **The lamp valves are stopping the beam**  30 cm to the lamp, as well as the shadow map.

Switch: `[INTERNAL] lampContact=0`, `JIVAT_LAMP_CONTACT=0|1` stronger.  Metal is off by default: the price of Mac is not measured.  `vsm study 32` test bench team shows frame without beam.

### What do you see

RTX 3080, 2560×1440, [`tools/lamp-contact.bench`](tools/lamp-contact.bench) two rounds, without a beam (`JIVAT_VSM_STUDY=32`) and with it. Runs are repeated moment by moment: no kind becomes brighter with the beam (up to 0,02 % of the pixels of the cutout), darker — 0,1–2,7 %.

| Type | What's the beam |
|---|---|
| Hero one step from the lantern, front | lip-shade |
| Chest big, torch | shadow of lace on the skin, strip under the chin |
| Head in profile at the lighthouse | shadow of the ear and tail of hair on the neck, edge gate |
| Candle stand | flat-line edge-on |
| Cup, mug, plate by candle | shadow base-on |
| The very face of the original head | almost nothing: the relief is small, the nose does not give shadow on the cheek |
| General plan with 3 m | the differences are barely noticeable |

![Hand by the lamp](lamp-contact-lantern-front.jpg)

![Lace and neck at the torch](lamp-contact-face-near.jpg)

![Profile by the lamp](lamp-contact-lantern-face-side.jpg)

![Candle stand](lamp-contact-table-candle.jpg)

![Cup](lamp-contact-cup-a.jpg)

Traps are filmed in the same scenario: a naked sword in front of the game camera and a hero at the edge of the frame of false shadows on the pavement do not give; the beam adds only small shadows on the hero himself, on the guard and in the bush foliage.

### Cost

RTX 3080, 2560×1440,  `Point lights` pass, four interspersed runs (with, without, without, with a beam), the average of two:

| Place, view | No beam, Ms | With the beam, Ms | Difference, Ms |
|---|---|---|---|
| interior 1 | 0,36 | 0,36 | 0,00 |
| interior 2 | 0,91 | 1,02 | +0,11 |
| interior 3 | 2,39 | 2,75 | +0,35 |
| interior 4 | 2,07 | 2,37 | +0,30 |
| xardas Tower, view 1 | 2,86 | 3,30 | +0,44 |
| xardas Tower, view 2 | 1,05 | 1,23 | +0,18 |
| xardas Tower, view 3 | 1,73 | 2,07 | +0,34 |
| xardas Tower, view 4 | 1,77 | 2,34 | +0,57 |
| night-harbour, four species | 0,02–0,07 | 0,02–0,07 | 0,00 |

The frame rests on the processor, and its time with and without the beam coincides within the noise. The exception is the heaviest type of tower (23 torch), where the video card is occupied as much as the frame: there it is longer at 0,3–0,5 ms.

The first option cost 0,7–1,3 ms: the beam was considered for each pair of "pixel-lamp", and almost all the price went to the weak light of far lamps. The weak light threshold has taken two-thirds of the price, the view unchanged. A step less often (8 pixels instead of 4) the price did not decrease: indoors almost all the rays are long on the screen and take all the 12 steps.

### Acceptance

The user took the form of 2026-11-15 on four clips "without a | beam with a beam": a turn at the lantern, a turn in the tower at the torches, a drive along the table with a candle, a game camera with a naked sword ([`tools/lamp-contact-clips.bench`](tools/lamp-contact-clips.bench), gluing — `tools/lamp_contact_clips.py`). Both sides are filmed on the same assembly.

### Not done or tested

- **The effect is subtle.** From a playing distance, he can be seen on his hands and clothes at a close lamp; there is almost nothing added to the original head.
- **Hero's head and NPC not removed:** in the script, the hero with the head of the original.
- **Mac unmeasured,** ray off.
- **Leaves:** in the bush at the lantern, the beam gives small points of shadow between the leaves; in wind traffic not checked.
- **Sun and grass** — next step of measurement, not included here.
