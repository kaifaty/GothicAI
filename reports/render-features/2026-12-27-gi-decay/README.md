# Light after switch-off

[Investigation #2687](https://github.com/kaifaty/GothicAI/issues/2687) follows the [lamp sequence](../2026-12-27-gi-updates/README.md) on `bee8728f535d45f79b5626064bdb4e3382d0b803`. The six-second observation there included tone mapping. Here Y is Rec.709 luminance of the linear, exposed ambient contribution before postprocessing. A second cleared target receives only the direct lamp pass.

## Reproduction

Apply [study.patch](study.patch) to the specified revision on a test runner. It includes the indirect-only PT capture from [the baseline](../2026-12-26-gi-baseline/README.md) and a single-room light handle. The handle is valid for one world lifetime only. Use a fresh process for each run. Keep both diagnostic targets out of timing runs.

Generate the [room](../2026-12-26-gi-baseline/room.py) with the red-side lamp. For the neutral room copy GI_WHITE.PNG over GI_RED.PNG before opening the package. For dark controls set the generated world.json lights array to empty before loading. Use the same camera and seed at 640×480, Vulkan offscreen RTX 3090, half-resolution GI, contact AO and stable relighting on. Set OPENGOTHIC_GI=1, OPENGOTHIC_RT=1, OPENGOTHIC_EYE=0, OPENGOTHIC_LINEAR_SHOT=1 and OPENGOTHIC_RENDER_PIPELINE=0. The offscreen cap is 5 FPS in wall time. The bench advances 30 steps per simulated second.

With LAMP_EVENTS=1 the white lamp moves from X = −205 to 115 cm after the first shot and switches off after the second. Run [decay.bench](decay.bench). Times are nominal waits. Use the logged GI frame differences for exact counts because taking a shot can advance GI. For the shorter experiments stop after d40 or d12 and retain the final 300 ms wait. For dark controls unset LAMP_EVENTS, take shots after 11 and 16 seconds and finish. For PT insert `toggle pathtrace` before setting time and verify the 331 and 481 frame counts. Use `python3 measure.py <run directories>` with NumPy to regenerate the [measurements](measurements.csv). The [rectangles](measure.py) include the top and underside of different thin boards visible from the same camera.

## What retains the light

In the red room the mean direct lamp contribution in the narrow gap went from 0.004319 to zero within the first three GI frames after switch-off. Ambient remained at 0.08327 against 0.08372 before the switch. Isolate one change per run with GI_STUDY. The interventions are diagnostic. Removing the bounce also removes hit-driven requests, and dropping self-light changes steady brightness.

| Run | GI_STUDY | Narrow Y before | +6 s | +12 s |
|---|---:|---:|---:|---:|
| red, normal | 0 | .083718 | .023204 | .006897 |
| once, no bounce | 1 | .002121 | .000000 | .000000 |
| nosky, zero sky miss radiance | 2 | .083690 | .023545 | .006932 |
| instant, current SH estimate only | 3 | .082303 | .015274 | .003646 |
| full, relight all directions on scheduled frames | 4 | .084013 | .004684 | .000372 |
| noself, zero bounce when no neighbouring probe is found | 5 | .071130 | .013562 | .002277 |

The remaining energy passes through the previous frame's spherical harmonics, including the fallback to the same probe when there is no suitable neighbour. A visible probe refreshes directions in groups. Probes outside the view skip alternate frames. Blending the SH estimate with its history adds delay. No single history reset flushes all stored directions. Removing all bounces makes the gap dark within 15 GI frames but also loses most of the lit signal.

## Convergence and controls

The [albedo conversion](../../../OpenGothic/shader/lighting/tonemapping.glsl) maps nominal texture bytes 200 and 212 to about 1.58 and 1.89. [Probe hits](../../../OpenGothic/shader/lighting/rt/probe_lighting.comp) clamp both to 0.95. Bytes 43 and 34 give about 0.134 and 0.099. The red channel therefore survives over many bounces in either room, while the other two lose much more energy at the red wall. For a lower reflectance control (matte), change only the GI_WHITE source RGB from (200,200,200) to (128,128,128) in the generator. At nominal albedo 0.629 the gap went from .002448 before switch-off to .000810 after 1 s, .000206 after 2 s and zero at 6 s. Texture conversion, material response and initial illumination all change in this control.

| Narrow gap | Before | +6 s | +12 s | +16 s | +56 s | +72 s | +88 s | Never lit, 16 s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| longred | .083716 | .023578 | .006975 | .003462 | .000039 | .000039 | .000039 | .000000 |
| longgrey | .179567 | .081322 | .030574 | .015803 | .000119 | .000119 | .000119 | .000008 |

Use the last dark or grey control sample as the floor. The response threshold for this study is the larger of 0.0004 linear Y and 10% of the pre-switch excess over that floor. The first sampled point inside this band that stayed inside was 12 s for red (outside at 8 s) and 16 s for neutral (outside at 12 s). These are bounds for this high-reflectance fixture. They do not predict fast changes outdoors. The mean red-room underside and top were .023891 and .024724 at 6 s, .000038 and .000040 at 88 s. In neutral they were .083511 and .095121, then .000128 and .000136. The plateau is small, not exactly zero.

The lamp-free PT controls (pt, ptgrey) were black in all measured areas at 481 frames. The seam remained at .015198 in longred and .015322 in longgrey after 88 s, comparable to .015275 and .015335 without a lamp. In skyless (dark room with GI_STUDY=2) the seam was zero. In once it was .014618 after 12 s. This isolates a separate sky contribution, tracked by [#2693](https://github.com/kaifaty/GothicAI/issues/2693).

Fifteen launches cover two 40 s series, two 88 s repeats, the four lamp-free controls, five isolated interventions, matte and skyless. The red and neutral rows are the shorter series. The residual red in the gap at six seconds is slow convergence under high reflectance. No persistent lamp contribution above the working tolerance was found. Keep the existing scheduler, material mapping and exposure. The diagnostic changes are excluded from builds.
