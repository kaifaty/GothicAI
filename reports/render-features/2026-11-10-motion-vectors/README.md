# Vectors of the movement of objects: research and design (10.11.2026)

Stepping 1b [schedule](../../../docs/graphics-plan.md). General about TAA - in [ 1 study](../2026-11-03-taa/README.md); here is only what is not there: how to know where the point of the moving object was framed back.

## Goal

Each pixel of the frame knows where it was the frame back, taking into account the movement of the object itself, not just the camera. This is immediately fixed by the TAA plume behind NPC and the blurring of NPC itself in motion. The same vectors are needed for SSAO history, future SSGI and SSR and time scale.

## Reference

- **The still scene:** the picture doesn't change at all. The static vector remains what is in 1.
- **Coming NPC, camera standing:** there is no translucent trace longer than 2–3 frames (the background of the story does not have, it is restrained by pruning, as it is now).  NPC itself is as clear in motion as standing: its story follows it.
- **Hero runs, camera follows:** hero is clear, the world does not reach for him.
- **Weapons, fabric, flags, trees in the wind:** edgeless.
- **Cost:** measure on our frame `perf.sh`. Guideline - no more than 0,5 ms GPU on Mac in game resolution and 0,2 ms on 3080 in game resolution 1080p. We return with numbers, not picking up.

## How others do and where are the traps

- **Two tracks.** UE default draws speeds with a separate pass only for mobile, and with `r.BasePassOutputsVelocity` writes them in a G buffer in the main pass ([forum UE](https://forums.unrealengine.com/t/4-24-previousframeswitch-and-shadowpassswitch-not-working/140113)). A separate passage repeats the top work, the recording in the main passage adds an attachment to all.
- **Any shift of the top is counted twice.** If the current peak is shifted by skinning, morph, wind or tessellation, the past one must go the same way with the past data. Otherwise, the vector is also in the standing object, and the frame trembles ([bug Unity](https://issuetracker.unity3d.com/issues/motion-vectors-are-displayed-when-phong-tessellation-is-used-on-the-material-and-skinned-motion-vectors-are-enabled-on-the-gameobjects-skinned-mesh-renderer-component)). In UE, the "static" foliage with wind is lubricated without such calculation ([forum UE](https://forums.unrealengine.com/t/foliage-wpo-velocity-for-taa-smearing/148166)).
- **Past bones must exist.** In UE 4.22, an array of past bones once fell out of a shader, and the skinning vectors disappeared silently ([forum UE](https://forums.unrealengine.com/t/skinned-mesh-per-bone-motion-blur-not-working/461674)). You need a check that catches it: debugging view of vectors and a test for data.
- **The camera shift in the vector does not fall.** FSR2 waiting for the vector from the current position to the past in screen coordinates, without jitter, or with a subtraction flag ([FSR2](https://gpuopen.com/manuals/fsr_sdk/techniques/super-resolution-temporal/)). MetalFX — equally ([1s](../2026-11-05-upscale/README.md)).
- **New facility and teleport.** For an object without a past frame, the vector should be zero, not garbage from someone else’s memory.
- **Missed skeleton update** gives a zero vector in this frame and doubles in the next. This is true: the vector describes what is drawn.
- **Edge of moving object** takes the vector of the nearest pixel depth of the 3×3 (window we already have so in the resolution).

## Our engine's capabilities

Code-checked 10.11.2026.

| Question | Answer | Location |
|---|---|---|
| Who carries history | TAA, SSAO  MetalFX input: each one by itself, by camera, from depth and matrix `Taa::reprojection` | `taa_resolve.frag`, `ssao.comp`, `motion_camera.frag` |
| Data from the facility GPU | one `instanceMem` buffer: object recording (4×3, `fatness`, `animPtr`, `deformPtr`, `deformCount`), bone palette, morph descriptions, tissue tops | `InstanceStorage`, `materials_common.glsl` |
| How the buffer is updated | CPU marks the changed blocks by 64 byte, `commit` sends the patch, `patch.comp` spreads it. No previous copy | `instancestorage.cpp` |
| Skinning | in the top shader, the matrix of bones is already in world coordinates | `vertex_process.glsl` |
| Wind |  CPU: each frame is a new object matrix (`WorldWind::shaderMatrix`). There's no time in the shader | `VisualObjects::preFrameUpdateWind` |
| Morphs faces | description (frames, proportion, strength) in `instanceMem`, samples unchanged | `preFrameUpdateMorph`, `morphOffset` |
| Fabric | the vertices in the coordinates of the object lie in `instanceMem`  `deformPtr` | `clothvisual.*`, `vertex_process.glsl` |
| Physical bodies, objects | object-matrix | `updateInstance` |
| G-buffer | `gbufDiffuse` RGBA8, `gbufNormal` R32U, `gbufOrm` RGBA8 (in the material maps), depth | `Renderer::drawGBuffer` |
| Who writes a G buffer | `main.frag` with `GBUFFER`: landscape, objects, skinning, morphs; vertex and mesh shader, slot and bindless | `shader/CMakeLists.txt` |
| Water, particles, ghosts | draw after G buffer, vectors are not written | `drawGWater`, `drawTranslucent` |
| jitter | inside the main `scene.viewProject`  | `SceneGlobals::jittered` |

The conclusion: everything that moves itself and writes depth is completely described by the contents `instanceMem`. The shader doesn’t need past time – it needs a past copy of this buffer.

## Design intent

### 1. In the texture is only its own movement

 `gbufMotion` RG16F attachment stores **leftover**: How different is the on-screen vector of the point from the same point vector if only the camera was moving. Units are coordinates of texture, from current position to past, as in the MetalFX.

- Statics have a zero-point balance. Consumers still count the camera vector from the depth and add the remainder. The picture of the still scene does not change, the accuracy 1(coordinates from the camera) are retained.
- Cleaning is zero, no special values. The sky, water and particles are getting what they are now.
- Landscape writes constant 0 without new varying.

Calculation in the top shader (`d` - world displacement of the top per frame, `прошлая − текущая`):

```
clipCur    = scene.viewProject * vec4(pos, 1)        // как сейчас
prevStatic = scene.reprojectClip * clipCur           // та же точка, если бы она стояла
prevDelta  = scene.viewProjectPrev * vec4(d, 0)      // только линейная часть: без переноса и больших координат
```

 `prevStatic.xyw` and `prevDelta.xyw` go into fragment, division is there:

```
motion = ((prevStatic.xy + prevDelta.xy)/(prevStatic.w + prevDelta.w) - prevStatic.xy/prevStatic.w) * 0.5
```

Built (step 1b): the same formula under one denominator, `(d.xy*w0 - s.xy*d.w)/(w0*w1)*0.5`. Two separate fractions near the plane are rounded apart, and the fixed triangle gave noise to the 3,7 px; the common denominator gives exactly 0 when `d = 0`.

Both matrices carry a jitter of the current frame, so there is no difference between them. `reprojectClip` — same `Taa::reprojection` as the resol; on the camera slice it is single, and `viewProjectPrev` is equal to the current.

### 2. Past copy `instanceMem`

Second `dataGpuPrev` buffer of the same size. The rule of one frame N in `InstanceStorage::commit`:

1. **Save.** For blocks modified in the frame N or framed N−1, copy GPU `cur → prev` patchy. At this moment `cur` still-storage N−1, so `prev` become a state N−1 everywhere block that changed into N−1 and freeze in N, too, catching up.
2. **A patch**  N in `cur` as it is now.
3. **New.** For blocks highlighted in the N (`alloc`, `realloc` with the move), copy `cur → prev` after patching: the new Id has a past equal to the current, the vector is zero.

As the buffer grows, both are created anew from a CPU copy: one frame without movement of its own. It's built like this; copies make `patch_copy.comp`, lists are in the frame patch buffer ([step 1](step-1b.md)). Lists of ranges go by headings in the patch buffer of this frame; no tyre data added. Buffers patches of past frames scheme does not read.

Shader reads **current-indicator**'s past: the object's record - by the same `instanceId`, bones, morphs and tissue - by current `animPtr` and `deformPtr`, but from `prev`. The range moved by the 3 rule is equal to the current one, there can be no other data there.

History is only enabled with `instanceMem` and only when vectors are turned on.  `prev` is tied to `cur` itself: the remaining zero, consumers do not need a flag.

### 3. The last peak

`vertex_process.glsl` in the top versions of the G buffer passage (built as separate `main_obj_g`, `main_ani_g`, `main_mph_g` and their `_orm`: conventional `main_obj`/`ani`/`mph` without maps of materials share still passages of glow, multiplication and ghosts) finds position for the second time with data from the data `prev`:

- skinning - past bones, the same additive `fatness`;
- object – past matrix (this is both wind and physics), past vertices of the fabric;
- morph - past description of morph.

Normals, UV and color are not counted for the second time. With `scene.motionVectors==0`, the branch is skipped.

 `d` is not considered as the difference between two world positions, but as the difference in inputs - `(prev.mat − mat)·local′ + mat·(local′ − local)`, in skinning `Σ wᵢ·(prevBᵢ − Bᵢ)·pᵢ`. So the stationary has exactly 0 (the difference of positions gave the dust FMA) and the accuracy does not depend on the distance from the beginning of the world.

### 4. Consumers

- `taa_resolve.frag`: the remainder is read at the nearest pixel depth of the 3×3 window and added to the camera vector.
- `ssao.comp`: re-projection; ±0,1 clip remains, its weakening is a separate circle after the clips.
- `motion_camera.frag` (MetalFX): same.
- Debugging view of vectors – so that the loss of past bones is visible immediately.

### Outside of that step

- Particles, fire, smoke, water, ghosts: no depth or record in G buffer. This is 1, the reactivity mask.
- Cutting off history by the difference in speeds on the open background. We watch the clips first.
- Tessellation: It's only by the water.

## Risks

- **The price of the investment Mac.** Fourth attachment - plus 4 bytes per pixel to 16. If the measurement is above the benchmark, the spare path is a separate passage of speeds only for skinning and morphs with a depth test equal to "the test"; static objects with wind are left without vectors.
- **Second position for all objects.** `T_OBJ` — it's thousands of fixed objects. Reading the second matrix (12 words) to the top is cheap, but we measure: `JIVAT_GPU_SKIP` and G buffer pass intervals.
- **Number of investments**  Tempest on Metal and Vulkan – check to shaders. Checked out: four colors and depth pass;  RG16F Tempest was only known on Metal (it was added to MetalFX), mapping Vulkan (`VK_FORMAT_R16G16_SFLOAT`) and DX12 step-in 1b.

## Acceptance

View takes the user by clips, numbers - only fences.

- **Clips "without | vectors with vectors"**, 1920×1080, complement `scripts/bench/taa-clips.bench`:
  - NPC it's going across the frame on a contrasting background, the camera is standing;
  - hero runs, camera follows;
  - battle: flapping weapons close;
  - flags, fabric and trees in the wind.
- **A still scene without a scene NPC:**  Ryzen stop frames with and without vectors coincide by byte.
- **plume:** in the band beyond NPC, the difference with the frame of the same moment without TAA is lower than without vectors.
- ** NPC clarity in motion:** gradient NPC not lower than without vectors (`metrics.py` step 1).
- **Tests:** `InstanceStorage` — three-step rule on range lists (without device); `gothic-taa-test` — formula residue against direct projection of the `p` and `p+d` point by the previous camera, zero at `d=0`.
- **Cost:** `perf.sh` market, forest, interior on Mac and Ryzen, before and after.

Before accepting the form, the vectors were turned off by default. The user took the form 10.11.2026; since then, they have been turned on, turned off by `-mv 0`, `[INTERNAL] motionVectors=0`, or `JIVAT_MOTION_VECTORS=0`.
