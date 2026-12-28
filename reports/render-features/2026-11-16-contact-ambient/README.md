# Footage in the shade: short shading over the light of the samples

Status: Research and First Circle, 2026-11-16. View received by user via clips 2026-11-16.

Continuation [contact shadow measurement](../2026-11-15-night-interiors/README.md#3-step-measurement-of-contact-shadows). From its output, the user chose "Standard in the shadow": where direct light does not reach, the foot with the ground does not connect anything.

## Summary

- **Reason.** With GI tests, scattered light does not shade near at all. Samples are grid with a step 25 cm camera and further half as often on each stage, and see only the grid of the world and fixed objects. There are no heroes, people or objects for them. SSAO with samples turned off completely so as not to shade the corners twice.
- **Like life.** Under the cloudy sky and in the shade, the ground at the foot is darker by 20–35 %, between the feet - by 40–50 %, and this fades to nothing for half a meter.
- **Like others.** Rough scattered light is almost always supplemented by short shading on the screen Lumen — "Short Range AO", DDGI — AO rays. Separate reception for the characters - shadows from capsules on the bones.
- **Approach.** Same SSAO pass, but with a 25 sphere instead of a meter, and only when the samples are running. Meter shading remains the sample, short takes what they don't see.

## What you see now

 2026-11-15, RTX 3080, 2560×1440: Hero in the Evening Shadow of the Market.

- The earth at the foot is the same brightness as a meter away from it. Leg "hangs".
- With `JIVAT_GI=0`, the scattered light takes SSAO, and the ground at the foot is darker on the surface 5–17 %. This is not enough: SSAO considers the sphere 50–150 cm, the foot in it occupies a small fraction.

## Real-world appearance

Scattered light comes from all over the sky. The shadow at the support is the fraction of the hemisphere, closed by an object, with a cosine weight to normal.

| Point on the ground | That the sky is closed | Darker on |
|---|---|---|
| long-walled | half-sphere | 50 % |
| a third of the height of the wall | (1 − cos(atan 3))/2 | 34 % |
| wall-high | (1 − cos 45°)/2 | 15 % |
| between the feet of a standing man | two legs on 6 cm in 10 cm from the point and the torso above it | 40–50 % |
|  3 cm from the side of the shoe |  10 shoe cm and lower leg above it | 20–35 % |
| half-meter | body at an angle of about 60° from the zenith, narrow | up to 5 % |

Numbers - calculation by the formula of the fraction of the hemisphere, not a measurement by photography. They set the order: tens of percent close, almost nothing in half a meter.

## How other projects solve this

- **Short shading on the screen over the rough GI.** In Lumen, screen samples are coarser than a pixel, and a fine detail is returned by a pixel pass "Short Range AO" with a curved normal ([analysis](https://howuerenderacube.super.site/short-range-ao-with-bent-normal)).  DDGI documentation from NVIDIA advises taking samples for scattered light and combining them with AO rays ([algorithm](https://git.tdem.in/NVIDIAGameWorks/RTXGI-DDGI/blob/main/docs/Algorithms.md), mirror repository).
- **The trap is double shading.** If AO is long, the angle of the room is darkened and the samples are taken AO. The Contact GI work notes the opposite: AO on top of samples extinguishes reflected light where there is a brightly lit surface nearby ([article](https://arxiv.org/pdf/2007.14394)).
- **GTAO.** More accurate than our SSAO on thin objects. XeGTAO (MIT, archive) is about 0,56 ms 1080p on RTX 2060 and 1,4 ms in 4K on RTX 3070 high quality ([repository](https://github.com/GameTechDev/XeGTAO)). It's a new pass; we have our own, with a staffing accumulation and half size.
- **Shadows from capsules.** In Unreal, the character is given capsules over the bones, and in places with one reflected light, they cast a soft shadow towards the strongest scattered light ([documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/capsule-shadows-overview-in-unreal-engine)). Price increases with the number of capsules and the area of shadow. This is a shadow wider than half a meter, which on-screen AO will not give.
- **Rays.** AO it's accurate, but we don't have a hero, people, or objects in the ray scene. Adding skinning to it is a separate big job.

## Our engine's capabilities

- **Samples** (`shader/lighting/rt/probe_*`):  25 cm grid stride at camera (`probeGridStep`), each step half as rare. Rays of the sample go on the scene of rays - the grid of the world and fixed objects.
- **SSAO** (`shader/ssao/ssao.comp`): 32 samples on the hemispheric with cosine weight, at a distance of 50–150 cm from the point, on 8 per frame with accumulation; half size, blurring with depth in mind. The hit weighs a 2,6 miss close - so fit the view without samples.
- **Turn off the sample** (`Renderer::prepareSSAO`): the passage was not considered at all, `probe_ambient.frag` shading did not take.
- **Gap:** everything that is closer to the step of the samples, and everything mobile in scattered light is not obscured in any way.

## Approach

The SSAO pass with samples is considered, but with the sphere of 25 see: samples on 12–37 cm from the point. `probe_ambient.frag` he is the light of the sky and the light of the sky.

- **Radio 25 cm** — test-piece camera. What's bigger, the samples see for themselves.
- **A hit weighs like a miss.** Samples are distributed along the cosine, so the share of the fallen is the fraction of light of the sky, which the object closed. So shading converges with the table above without fitting.
- **Distant object is not considered.** The weight of the hit falls when the barrier is further than the radius: the leg against the background of the far wall does not darken the wall.
- **The reflection of the sky in the eye** the eye is not shading, as it is without tests: the eye has its shadow for centuries.
- **Leaves and grass do not take shading.** The blade of grass has its shading at the root (`grass.frag`), the leaf has its own in the crown; it would have been a second time on the cards in the depth buffer. The earth between the grasses is shaded.
- **Nothing changes without trial:** meter sphere, weight of the former.

Switch: `[INTERNAL] giContactAo=0`, `JIVAT_GI_CONTACT_AO=0|1` stronger.

## Acceptance

- **The eye, in the clips "turned off | on":** the hero walks and stands in the shade, the table in the house during the day, the forest and the meadow in motion. Stop frames - only sheets with a difference.
- **Number fences:**
  - the ground at the foot is darker in the shadow 15–45 %;
  - the open ground is no more dark than the 2 %;
  - no pixels are getting brighter;
  - pass-in 1440p on RTX 3080 - within 0,5 ms.
- **What to watch on the move:** flickering in the grass and foliage, trail behind the walking hero, halo around the hero against the background of the far wall.

## First round: what happened

RTX 3080, 2560×1440, [`tools/contact-ambient.bench`](tools/contact-ambient.bench) two rounds, without shading (`JIVAT_GI_CONTACT_AO=0`) and with it. Leafs: left without shading, in the middle with it, on the right the difference ×4 ([`tools/contact_ambient_sheets.py`](tools/contact_ambient_sheets.py)).

### What do you see

| Type | What's added |
|---|---|
| Feet in the Evening Shadow of the Market | soft dark spot around the feet, darkest closest to the sole |
| Legs in the morning, alone in the shade | dimming only where there is no sun; nothing on the illuminated pavement |
| Table by day, light from the window | shadow at the base of the mug, under the edge of the plate and candle stand |
| Cup by the wall | base of the cup, the bowl from the inside, the joint of the table with the wall |
| A hero from behind in the shadows | volume: armpits, neck under the tail of hair, folds of shirt |
| Grass in the evening | grass-plated; the land between them is a little darker |
| Room with bed | floor at the feet and a strip of floor along the bed |
| Gaming camera with 3 m | almost nothing: feet are small in the frame, the spot is narrow |

![Feet in the shade](contact-ambient-shade-feet.jpg)

![Feet in the morning](contact-ambient-morning-feet.jpg)

![Daytime table](contact-ambient-table-day.jpg)

![Cup](contact-ambient-cup-day.jpg)

![A hero from the back](contact-ambient-shade-face.jpg)

![Grass in the evening](contact-ambient-grass-low.jpg)

![Room](contact-ambient-tower-feet.jpg)

### Fences

| Fence | Goal | It's out |
|---|---|---|
| foot-land | darkened 15–45 % | 12–20 % in the band 15 cm at the foot, up to 28 % close |
| flat-earth | more 2 % | 0,0–0,4 % |
| it doesn't get brighter | no pixel | up to 0,02 % of the cutout; in the grass 2,5 % - it is pumped by the wind between runs |
| pass-price | before 0,5 ms | 0,22–0,32 ms |

### Cost

RTX 3080, 2560×1440, the four of them are the four (of them, and the two of them are)the one of them.  `SSAO-depth`, `SSAO` and `SSAO-blur` passes together:

| Place | Passes SSAO, ms | All the video card without a c, ms |
|---|---|---|
| market, four kinds | 0,22–0,26 | 2,82 → 3,03; 3,31 → 3,51; 5,40 → 5,49; 3,65 → 3,86 |
| interior, four kinds | 0,25–0,28 | 3,02 → 3,26; 4,06 → 4,26; 6,06 → 6,14; 5,70 → 5,95 |
| grassland, four species | 0,22–0,26 | 3,10 → 3,30; 3,50 → 3,71; 3,70 → 3,94; 4,05 → 4,31 |
| forest | 0,24–0,32 | 3,35 → 3,67; 2,82 → 3,12; 3,88 → 4,13; 3,82 → 4,07 |

The frame rests on the processor: its time with shading and without coincides within the noise limits (7,1–8,9 ms).

### What's on the go

- **grass.** In the first sample, the shading also fell on the blades of grass: the meadow darkened on average in the evening 17 %. The grass has its own shading at the root, and the meadow view is accepted by the user, so the leaves and grass are excluded. After editing, the same frame is darker at 3 % - this is the ground between the blades of grass.
- **Double shading in fixed things.** The floor along the bed darkens on a strip near 30 cm, although the bed sample is seen. Samples are through 25 cm and such a narrow shadow do not give; in the frame, the stripe reads like a shadow from the bed. Left as is.

### Acceptance

The user took the form of 2026-11-16 on the clips "without shading | with shading": the hero stands and walks in the shadow of the market, the table during the day, the meadow and the forest in motion ([`tools/contact-ambient-clips.bench`](tools/contact-ambient-clips.bench), gluing — `../2026-11-15-night-interiors/tools/lamp_contact_clips.py --labels … --prefix contact-ambient-`). Shading remains on by default.

### Not done or tested

- **From the game camera, the effect is almost invisible.** The spot at the foot is narrow, like in life; the broad soft shadow under a person in diffuse light does not replace the. It is given by the shadows of the capsules on the bones - this is a separate step.
- **The force didn't fit in.** Shading is considered an honest fraction of the closed sky. If you need to be more visible, it is a matter of taste, not error.
- **Forest is poorly filmed:** stop frames hit the bush, in the clip the trail is dark. The foliage flickering in the clip is not visible, but the view is weak.
- **Mac untested:** the samples are turned off by default, the passage does not change.
- **NPC big-shot.**
