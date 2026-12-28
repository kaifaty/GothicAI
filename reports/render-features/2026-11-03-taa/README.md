# Temporary Agape (TAA) and Temporary Upscale: A Study (3.11.2026)

Stage 1 [schedule](../../../docs/graphics-plan.md).  TAA has not yet been done, there is no prescription in `docs/`, so first, the rule study [AGENTS.md](../../../AGENTS.md).

## Goal

Picture without flickering edges, foliage and highlights, comparable in clarity to supersampling. This is the basis for the next steps:
- SSAO, fog and future SSGI and SSR can be counted with fewer samples and saved by frames;
- reduced resolution ceases to be soap: a temporary upscale collects a full frame of several offset.

The second is important Mac. On Retina M1 Pro street stands 25–41 ms GPU per frame  50 % resolution reduces this to 15–19 ms ([performance.md](../../../docs/performance.md)). Now, the reduced resolution stretches MetalFX Spatial, without new details.

## Reference

- **Still frame:** converging TAA is close to supersampling 8–16 samples per pixel. Each frame is shifted by a fraction of a pixel by the Holton sequence (2, 3), the story accumulates with a weight of about 0,9: a new frame gives a new picture of the camera ~10 %. After ~16 frames, the contribution of the first frame is less 20 % ([Karis 2014](#sources)).
- **Movement:** edges do not "crawl the ladder", foliage and thin lines (ropes, railings, branches) do not flicker. There is no plume behind the moving NPC: in the frame where the background opened, it is not cloudy longer than a few frames.
- **Cost:** one full screen pass: current frame 3×3 window and bicubic history sampling. We measure our prices through `perf.sh` and `JIVAT_GPU_SKIP`. We don’t trust other people’s Metal numbers.

## How others do and where are the traps

- **Scheme UE4** ([Karis 2014](#sources)) became the standard:
  - subpixelation;
  - history is reprojected by vectors of motion;
  - the vector is taken from the nearest pixel depth of the 3×3 window, otherwise the edges of moving objects lose their vector;
  - the story is read by Catmull-Rom filter, not bilinear, otherwise every frame is washed;
  - the story is cut by the colors of the surrounding area YCoCg;
  - the weight of the frame is in reverse brightness: one bright spark does not burn through the story.
- **Dispersion trimming** ([Salvi 2016](https://developer.download.nvidia.com/gameworks/events/GDC2016/msalvi_temporal_supersampling.pdf)): the color box is built on the average and deviation of the window, it is closer AABB. Trap - parameter γ. High γ gives plumes, low returns tremors. New works offer even tighter shells ([Ikkala 2024](https://webpages.tuni.fi/vga/publications/k_DOP_clipping_Ikkala2024.pdf)). Overview of techniques and their failures — [Yang, Liu, Salvi 2020](https://research.nvidia.com/labs/rtr/publication/yang2020survey).
- **The main sources of marriage** ([survey](https://research.nvidia.com/labs/rtr/publication/yang2020survey)):
  - background-opening (disocclusion);
  - subtle geometry: it is in some displacements and disappears in others;
  - misvector. The object moved, and the vector is calculated only by the camera - it turns out a plume.
- **Semi-transparent** it does not write depth and has no vectors: smoke, fire, particles, water. FSR2 it uses a mask of reactivity (how much you can’t trust history) and a mask of transparency. The mask can be obtained yourself: compare a copy of the frame to a semitransparent with the result ([FSR2](https://gpuopen.com/?p=61401)).
- **Sharp frame changes** — changing the camera in the dialogue, teleporting, downloading – require resetting the story, otherwise one frame will be a ghost of the past.
- **Soap.** Even a good TAA blurs. Usually, there is a slight increase in sharpness after it (CAS or RCAS). Separately check that textures do not lose detail: shifting the mips to −0,5…−1 when using the scale.
- **MetalFX Temporal** ([Apple](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscalerdescriptor/isoutputresolutionmotionvectorsenabled.md)):  Apple upscaler with the same input – color, depth, motion vectors, camera displacement, reactivity mask, exposure.  `MTLFXTemporalScaler.hpp` headers are already in `lib/Tempest/Engine/thirdparty/metal-cpp/MetalFX/`, Spatial version is already connected. On Vulkan on his own 3080 at GPU A large stock, enough of your own TAAU, FSR needless.

## Our engine's capabilities

Code-checked.

| Need to | There is | Location |
|---|---|---|
| Shifting projection | no. `Renderer::updateCamera` takes `camera.projective()` and `viewProj()` as is | `common/graphics/renderer.cpp` |
| The camera's past matrix | no. `SceneGlobals` only the current `viewProject`/`viewProjectInv` and its variants are stored LWC | `sceneglobals.*` |
| Motion vectors | no. G-buffer: `gbufDiffuse` RGBA8, `gbufNormal` R32U, `gbufOrm` RGBA8, depth | `renderer.cpp`, `shader/materials/main.frag` |
| Past object and bone matrices | no. `InstanceStorage` — one SSBO, edits put in `patch.comp`. There is no previous copy, when streaming Id are allocated and released | `instancestorage.*` |
| No-matrices motion | wind at static meds, Görstner waves at water, tissue, facial morphs | `vertex_process.glsl`, `water/`, `clothvisual.*` |
| Resolve location | there: after a translucent and underwater passage, to the bloom and tonmapping, in a linear `sceneLinear` R11G11B10 | `Renderer::draw` |
| Copy of the frame to semitransparent | there's a point before `drawTranslucent` | `Renderer::draw` |
| Reduced resolution and upscale | is `vidResIndex` 75 % and 50 %; MetalFX Spatial (`cmd.upscale`) or Lanczos in tonmapping | `renderer.cpp`, `gapi/metal/mtcommandbuffer.cpp` |
| CMAA2 | there is, `-aa 1` by default.  TAA turns off | `drawCMAA2` |
| Shooting and measuring | `shot`, `rec`, `perf.sh`,  GPU intervals Metal | `testbench.cpp`, `scripts/` |

Gaps: camera displacement, past camera and object matrices, motion vector in G buffer, history and reset, semitransparent mask.

## How to do it - stepping

Each substep, a PR, is switched on with a flag until the user has taken the form.

1. **1a - TAA on camera.**
   - Holton displacement (8 phase) only in the main projection. Shadows, past frame HiZ and UI are not shifted.
   - Past camera matrix without bias.
   - The static vector is considered in a resol from the depth.
   -  Karis + Salvi resolution: nearest vector 3×3, Catmull-Rom, cropping in YCoCg, weight by brightness.
   - Resetting history when changing camera, teleport and loading. CMAA2 when TAA is off.

   The plumes are for NPC here are expected: they are restrained by pruning, and repair 1b.
2. **1b - vectors of movement of objects.**
   - Including RG16F in a G buffer; the top shader also considers the previous position.
   - Past object and bone matrices - copy of `InstanceStorage` before editing the frame. New Id gets past = current.
   - Wind and waves - in the past. Both branches: top and mesh-shader (`-ms`).
3. **1c - translucent and sharpness.**
   - Reactivity mask from the difference in frame before and after the translucent.
   - RCAS post-resolution −0,5 transferred 1a (review of clips 2026-11-04, [ 1 report](step-1a.md#sharp-measured-by-clips)); here is the shift of the mips to a lower resolution.
4. **1d-time scale.**
   - MetalFX Temporal  Mac: same input, vectors and mask.
   - Your TAAU on Vulkan.
   - Preset Mac — 67 % or 50 % of internal resolution, by measurement.
5. **1d - tonmapper and grade.** Separate short study. Reverse ACES in `textureAlbedo()` keeps the original textures in view, so changing the curve should not move them.

## Acceptance

View takes the user on the clip "CMAA2 | TAA" next to, not on the stop frame. Numbers are limiters.

- **Test setup** (substep 0 graphics plan:) `rec` clips of the same places.
  - Market: Hero goes for a `cam follow` camera, around passers-by.
  - Forest road: foliage and wind.
  - Slow camera turn in place: edges of roofs, ropes, railings.
  - Night at the roast: fire and smoke.
  - Plus the stop frames `perf-shot`.
- **Twinkle:** at a still camera on a still scene, the average difference in the brightness of adjacent frames.  TAA should be significantly lower than that of CMAA2. The leaves that swing themselves, exclude the mask.
- **Clarity** converged stop frame: the energy of the gradient is not lower than ~0,9 from CMAA2, after CAS.
- **schleife:** behind the NPC on a contrasting background - by clip, by eye. After 1b no longer 2–3 staff.
- **Cost:** GPU- `perf.sh` (market, forest, interior) with and without TAA. On Mac, the pass price is also subtracted. For 1d - winning frame on 67 percent 50 % of the view the user has received.

## Sources

- Brian Karis, "High Quality Temporal Supersampling", SIGGRAPH 2014, course Advances in Real-Time Rendering.
- Marco Salvi, [«An Excursion in Temporal Supersampling»](https://developer.download.nvidia.com/gameworks/events/GDC2016/msalvi_temporal_supersampling.pdf), GDC 2016.
- Lei Yang, Shiqiu Liu, Marco Salvi, [«A Survey of Temporal Antialiasing Techniques»](https://research.nvidia.com/labs/rtr/publication/yang2020survey), Computer Graphics Forum 2020.
- Ikkala etc., ["k-DOP Clipping"](https://webpages.tuni.fi/vga/publications/k_DOP_clipping_Ikkala2024.pdf), SIGGRAPH Asia 2024 Technical Communications.
- AMD, [FidelityFX Super Resolution 2](https://gpuopen.com/?p=61401): vectors of motion, masks of reactivity and transparency, their automatic receipt.
- Apple, [MetalFX: `MTLFXTemporalScaler`](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscalerdescriptor/isoutputresolutionmotionvectorsenabled.md);  metal-cpp headers `lib/Tempest/Engine/thirdparty/metal-cpp/MetalFX/`.
