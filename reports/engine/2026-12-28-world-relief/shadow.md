# Grass fringe shadow on the Khorinis ledge (#2943)

## Decision

Keep physical self-shadowing on the displaced rock. The owner accepted
this approach subject to a motion check. Watch the grass through the
3.02 m lateral move from `ledge` through `slide` to `end`. Check for a
jump, flicker or detachment from the rock as the camera moves. The two
endpoints alone cannot establish temporal stability.

## Where the wedge comes from

At noon the first dark wedge on the right of the grass band and its
surrounding ring both fall inside NEWWORLD L0 face 226357
(`NW_NATURE_STEIN_02.TGA`). No point on its outline falls within three
pixels of a source edge. The original face has **N·L = 0.095** throughout.
The displaced surface turns away from the grazing sun within the wedge.

| Height source | Median centre xyz (cm), end | Depth N·L ≤ 0 inside / ring | Median sRGB luma inside / ring, noon → 17:30 |
| --- | --- | --- | --- |
| Scan | 35312, 4042, 1444 | 98.8% / 0.6% | 21 / 62 → 41 / 44 |
| Tatami | 35331, 4028, 1453 | 100% / 0.7% | 20 / 60 → 48 / 48 |

At both cameras the median distance from the observed outline to the
zero crossing of depth-derived N·L is 1–1.4 pixels. Local rays towards
the noon sun hit the reconstructed relief in 98.5–100% of core samples.
No other L0 face blocked the sampled core or ring. At 17:30 both regions
face away from the sun and the contrast largely disappears. These results
support local self-shadowing. The contact gaps in `contacts42.log` concern
the wall and road (#2942), separate from this interior patch.

## Reproduce from the saved frames

The local archive is `~/.local/share/gothic-ai/relief2938/2939/`.
Use the two 2560×1440 captures from `probes.bench` (seed 73013).
In a scratch directory stage `shadow43.py`, `result-scan/` and
`result-tatami/` under `world85-2939/.bench-out/`. Put the original
[NEWWORLD inventory](README.md#reproduce) in the sibling directory
`world85-2940/.bench-out/NEWWORLD.npz`. With the inventory dependencies
run `python3 .bench-out/shadow43.py` from `world85-2939/`.
Compare stdout with `shadow43.log` and the images under
`.bench-out/inspect/` with the archived `43-result-scan-end.png` and peers.

The script unprojects opaque depth with the matching previous VP from
`tree-hidden-{3,4}.previous.{f32,txt}`. It segments the dark patch from a
fixed seed and compares its eroded core with a ring 5–13 pixels outside.
The third panel overlays the cyan boundary and red L0 edges. In the light
panels red marks N·L ≤ 0, green a local ray hit and blue another L0 blocker.

## Limits

In the first pair only `end-low` is a reliable low-sun control. Both logs record the noon
reset before the `ledge-low` capture despite the scenario order. Directions
use nominal game times. The logs show ray queries enabled and VSM active.
[Direct sunlight selects VSM first](../../../Jivat/common/graphics/renderer_settings.cpp#L405).
The archive lacks the shadow pages and final shading normals. The cropped
depth mesh covers visible geometry only, and the atlas excludes props.
This check cannot establish exact VSM visibility or rule out filtering
artifacts at the boundary.

## Motion check and outcome

In the [second pair](profile.md#in-game-with-height), the camera slides
3.02 m, then backs away across the 8–16 m fade. Both low-light shots
precede the noon reset this time. The scan and the light settings are
the same in both variants. The boundary fix and arch edit are enabled
on the second side. Neither changes how the grass is lit.

| Corrected scene | Local noon occlusion, core / ring | Luma, noon → 17:30 |
|---|---:|---:|
| Ledge | 99.0% / 0.5% | 20 / 62 → 40 / 43 |
| End | 98.6% / 0.4% | 19 / 63 → 39 / 44 |

At the end, 93% of the outline lies within 3 px of the back-facing or
locally occluded region. The wedge stays on the grass in the three
sampled lateral views. It loses contrast at low sun and is no longer
distinct from the distant band. No detached triangle crosses the bare
rock at the shoulder. The captures sample motion and cannot exclude
flicker between shots. Keep physical self-shadowing and its angular
silhouette. There is no separate grass shading correction or change
to the shadow cache. The decision concerns this wedge alone.

See `~/.local/share/gothic-ai/relief2938/2941/` for `shape.bench`,
`pair1.jpg` through `pair4.jpg`, `shadow.log` and the two result folders.
