# Temporary apscale on Mac (stepping 1d): study (5.11.2026)

Stage 1 [schedule](../../../docs/graphics-plan.md), step 1s. Continues [research TAA](../2026-11-03-taa/README.md) and [step 1](../2026-11-03-taa/step-1a.md).

 2026-11-05 user decision: lights on Mac are cheaper through the upscale, not further through the filter. [Step 2in](../2026-11-04-lamp-pcss/step-2c.md) lever-locked 1 (−16 %). Pattern by personnel [I didn't pass the view](../2026-11-04-lamp-pcss/step-2d-why.md). VSM on Mac turn on 1s.

## Goal

Mac the scene is drawn in 50–67 % resolution, and the full frame collects a temporary upscale. With VSM enabled, the frame is no more expensive than it is now without it, and looks no worse - in the eye of the user.

"Now," what the player gets for the game Mac:
- internal resolution of 75 % (`vidResIndex=1`, silence on the Metal);
- TAA 1a In the internal authorization;
- tonmapping, then stretching MetalFX Spatial to the screen;
- VSM switched off.

Price now - Mac M1 Pro, frame 3456×1918, `GPU mean` in ms ([performance.md](../../../docs/performance.md), 2026-10-29before TAA and VSM):

| Place | 100 % | 75 % | 50 % |
|---|---:|---:|---:|
| market | 25,7 | 20,8 | 19,5 |
| forest | 37,9 | 27,1 | 18,9 |
| interior | 39,1 | 25,9 | 15,3 |

The lamp shadow filter is counted for every pixel. In the interior, it costs ≈11,4 ms per 9,8 million pixels ([step 2](../2026-11-04-lamp-pcss/step-2c.md)), that is, ≈1,2 ms per million. Estimate by the number of pixels for a frame 3456×1918 (6,6 million) - it must be measured:

| Permission | Pixels, million | Lamp filter, ms |
|---|---:|---:|
| 100 % | 6,6 | ≈7,7 |
| 75 % | 3,7 | ≈4,4 |
| 67 % | 2,9 | ≈3,5 |
| 50 % | 1,7 | ≈1,9 |

 VSM "pages and hard" sample also get cheaper with the number of pixels.

## Standard: What it looks like

- **On a still cell.** The converged time scale with 50 % is almost indistinguishable from the full resolution: each output pixel collects ≈8 of offset samples per 32 frame. These are "quality regimes" (67 %) and "productivity" (50 per) cent DLSS and FSR.
- **In motion** upscale has three weaknesses:
  - the open background of the first frames is softer;
  - fine geometry (ropes, grass, fences) can shimmer;
  - anything that has no vector of motion or that is semi-transparent leaves a plume.
- **Sign of correct displacements** (Apple): the still scene does not move, the fine lines with each frame become clearer.

## How other projects handle this

**MetalFX Temporal** ([WWDC22, session 10103](https://developer.apple.com/videos/play/wwdc2022/10103/), [`MTLFXTemporalScaler`](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscaler)):
- **Input:**
  - camera-shift;
  - depth;
  - vectors of motion in pixels of internal resolution, from current position to past;
  - vector-scale (`motionVectorScale`);
  - camera displacement in pixels – pixel center minus sampling point, from −0,5 to 0,5.

  The story is being held by the Apskeiler himself.
- **Displacement.** Halton (2, 3), phase 8 × (exit / input)²: for 2× this 32 phase.
- **Shifting the mips** — log2(entrance/exit) - 1: with 2× this −2.  Apple Warning: On frequent texture, −2 gave moire and flicker, −1 nearly removed it.
- **Scene in the shot** — before post-processing (bloom, tonmapping, UI).
- **Resetting history** (`reset`) — on the first frame and when changing the scene.
- **Upscaler object** it is created only at the start and change of permission: it is expensive.
- **Reactivity mask** — for translucent, with macOS 15. Exposure is given texture or automatically, for HDR input.
- **Price not officially published.** That's the biggest risk:
  - on M1 Pro, the developer measured ≈10 ms on stage from 1904×1370 to 2856×2055 under light load;
  - on M1 Max — ≈4 ms with 768² up to 1536²;
  - it is also noted that the time is almost independent of resolution, and with light load GPU keeps a low frequency ([forum Apple](https://developer.apple.com/forums/thread/728545)).

  Our frame is heavy, the frequency will be high, but the number must be obtained on your frame first of all the rest of the image.

**FSR 2** ([leadership AMD](https://github.com/GPUOpen-Effects/FidelityFX-FSR2)) — same entrance and same traps:
- motion vectors without displacement of the chamber;
- reactivity and transparency masks for translucent;
- exposure 1×1;
- shifting of the mips only in the textures of the scene, not in the UI;
- every moving object writes its own vector, otherwise it is followed by a plume.

**Yours TAAU** (as TAAU in Unreal Engine 4): our resolution 1a keeps the story in output resolution and reads the input with offset.
- It also works on Vulkan, where it is needed according to plan.
- Probably cheaper than MetalFX (1 resolution costs about a millisecond), but easier in quality.

The traps that follow from this:
- **No object vectors** (step 1b. not done). Behind the NPC will remain a plume, and with the apscale it is more noticeable. Acceptance on the move without 1b. do not conduct.
- **Semi-transparent** — fire, smoke, particles, water - without a mask (stepping 1in).
- **8 phase displacement.** Current `Taa::Phases = 8`;  2 x requires 32, and 1,5× — 18.
- **Shifting the mips.** Current −0,5. When using the formula, you need −1,6…−2, but frequent original textures can give moire – we select from the clips.
- **What remains in the internal resolution.** SSAO and the fog is already halfway: at 50 %, it is a quarter of the output on each axis. Check if it's rude SSAO.
- **Post-processing in output resolution.** Bloom, tonmapping and UI will be more expensive than now in the domestic market. Tonmapping now with CMAA2 — ≈1,4 ms at 100 %.
- **Color at the entrance.** `sceneLinear`  R11G11B10: Check if it will be accepted by MetalFX, or if you need a copy of it RGBA16F. The exhibition is in `scene.exposure` (`sky_exposure.comp`).

## Current implementation in code

| Need to | There is | Location |
|---|---|---|
| Reduced permission | `vidResIndex` 0 / 1 / 2 — 100 / 75 / 50 %; on Metal by default 75 %; 67 % no | `Renderer::internalResolution`, `renderer.cpp` |
| Apscale | MetalFX Spatial after tonmapping (`cmd.upscale`, `MtDevice::spatialScaler`), otherwise Lanczos in tonmapping | `renderer.cpp` `drawUpscale`; `lib/Tempest/Engine/gapi/metal/mtdevice.mm`, `mtcommandbuffer.cpp` |
| MetalFX Temporal |  metal-cpp headers are: reset, offset, vector scale, `depthReversed`, reactivity mask, scale limits `supportedInputContentMin/MaxScale`; the framework is already connected.  Tempest has no call or device property `temporalUpscale` | `lib/Tempest/Engine/thirdparty/metal-cpp/MetalFX/MTLFXTemporalScaler.hpp`, `encoder.h` |
| TAA | 1a in internal resolution: Halton 8 phase, history RGBA16F, resolution to the bloom, RCAS, reset on slices | `common/graphics/taa.*`, `shader/antialiasing/taa_resolve.frag`, `Renderer::drawTaa` |
| Motion vectors | no texture. The camera vector is considered by depth (`Taa::reprojection`) inside itself | `taa_resolve.frag` |
| Depth | `Depth32F`, (straight = 1,0) → `depthReversed = false` | `renderer.cpp`, `direct_light.frag` |
| Measurement | encoder intervals (`JIVAT_GPU_PASSES=1`), `perf.sh` with `PERF_VID_RES`, frames and clips of the test bench | `scripts/perf.sh`, `scripts/bench.sh` |

## Way: Steps

1. **The price of MetalFX Temporal on our frame is the first.** Done: [≈5–6 ms at 50 %, the frame is not cheaper, softer](step-1g-0.md) - further yours TAAU.
   - **Yours TAAU** (14.11.2026): [built-in behind the switch, the still frame is closer to 100 % than "the now"; squirrel](step-1g-1-taau.md).
   - Minimum insert behind the switch: MetalFX stands in place of the TAA resolution, post-processing is in the output resolution.
   - Vectors are only cameras: the passage through the depth writes RG16F.
   - Displacement 8 × (exit / entrance) phase; formula-shifting.
   - Measurement on Mac in player frame 3456×1918, 50 / 67 / 75 %:
     -  MetalFX and `GPU mean` encoder interval "vs. now";
     - market, forest and interior;
     - VSM off and on.
   - Fixed frames: clarity vs. 100 % and vs. "now".
   - Rule of choice: if MetalFX at 50 % is not more than ≈2 ms and gives a win frame, go to them. Or, your TAAU (common with Vulkan) with your measurement.
2. **1b - vectors of movement of objects.** Common step with TAA on PC. Without him, there's no acceptance in motion.
3. **1c - mask of semi-transparent.**  MetalFX (reactivity mask or its input TAAU).
4. **preset Mac.**
   - 50  67 % - by measurement and clips; clips.
   -  VSM then defaults to Mac if the frame is no more expensive "now".

Not in this step: yours TAAU on Vulkan (on 3080 stock available), generation of personnel MetalFX- Tonmapper (1ed).

## Acceptance

- **View is decided by the user** now "(75 %, TAA + Spatial) | Upscale".
  - Clips are filmed in player's permission. Shown by 1:1 clippings, not a reduced frame: the decrease hides the difference.
  - Places: market (hero goes behind the camera, passers-by), forest road (folios), turn the camera in the house with a candle when VSM is turned on, brazier in the night harbor.
  - See: edges and textures are not softer, foliage and thin lines do not flicker, behind NPC and in the fire there is no plume.
- **Numbers are fences, not the goal:**
  - `GPU mean` preset with VSM – no more than "now" without VSM: market, forest, interior;
  - the clarity of the converged frame is not lower than "now" and not lower than 0,9 from the 100 %;
  - behind NPC plume no longer 2–3 personnel (after 1b);
  - the glimmering of a still scene is no higher "than now".
