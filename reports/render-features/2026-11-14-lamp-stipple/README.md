# Grid of dots in the shade of a lamp under the hair (14.11.2026)

In the frame of his hero's head with a torch ([similarity sheet](../../content/2026-11-npc-pipeline/likeness.md#blender-the-game-why-the-head-looks-different-2026-11-14)), the skin of the back of the head under the tail is covered with a small frequent grid of dark and light dots. There is no skin in the map, Cycles does not draw it with the same map, and it is not in the same place in the sun.  2026-11-14"user: Yes, let's figure it out".

Reason and correction. The shadows of the lamps are the accepted step of [schedule](../../../docs/graphics-plan.md), so at first it was only a parsing. User: "Can we fix it?" - edited the same day, section ["Editing in game"](#editing-in-game). The user received the view with editing by pairs 2026-11-14 ("Accepted").

## Summary

- **The grid is drawn by a filter of the soft shadow of the lamp.** Not a map of the skin, not strands in the frame and not smoothing over time: without the shadows of the lamps, the back of the head is flat, without smoothing the mesh remains.
- **The shadow on the back of the head is real:** it's thrown by tail strands. Head without hair, back of head lit up; with a reference filter (32 + 64 of the sample) in this place smooth soft shadow.
- **The search for a barrier is noisy.** The first step of the filter reads four samples in 5–12 cm from the point and, if empty, considers the point illuminated without looking directly above it. The barrier is smaller than this circle and close to the surface - hair above the skin - samples are touched, then no.
- **Grid — because the samples are rotated by the noise of the pixel,** and the turn from frame to frame does not change. Neighboring pixels are "lit" and "in the shade" mixed, and the pattern is in place: eight frames for 2,4 with the same as the one in the pixels 99 %.
- **Reason confirmed by interference.**  `own` adds four Texels to the point itself. The grain on the back of the head falls from 0,231 to 0,034 (standard - 0,027), and the frame coincides with the reference more 8 level 0,0003 % pixels with 120 sm 0,0045 percentage 60 cm.
- **Editing in game:** the first step of the search reads and texes the point itself. The tower is different from the standard 0,001 percent 0,007 % pixels instead of 0,039 percent 0,368 %, in the harbor house-- 0,07–0,09 percentage 0,31–0,40 %; night-harbour unchanged. The price -- 0,05–0,14 ms video card per frame (+2–4 per) cent 1440p on RTX 3080.

## What do you see

Xardas Tower, hero in profile with 120 cm and behind the ear with 60 cm  3840×2160, Ryzen (Vulkan, VSM, soft lamp shadows). Scenario — [`tools/lamp-stipple.bench`](tools/lamp-stipple.bench).

![Head with 120 cm: game, response of lamp shadows with color, no lamp shadows, head without hair, hard shadow, standard](1-cause.jpg)

*Same portion of the 200×200 pixel frame, tripled without smoothing. "Light shadow response" is a debugging view of `vsm study 4`: face color and shadow response (dark in the shade, light in the light), without textures.*

- **Game:** on the back of the head under the tail and behind the ear - a frequent oblique net. The boundaries of the grid spots are straight: these are the edges of the neck of the head and the collar of the body under the cut.
- **The shadow of lamps:** same grid in the shadow's answer. Light, textures and skin material have nothing to do with it.
- **No lamp shadows** (`JIVAT_VSM=0`): flat-headed. You can see some dark dots near the hairline - they are in the skin map ([analysis](../../content/2026-11-npc-pipeline/likeness.md#blender-the-game-why-the-head-looks-different-2026-11-14)), do not belong to the grid.
- **Head without hair:** occipital light and flat. So the shadow on it is from strands.
- **Hard shadow** (one sample:)no grid, shadow torn, steps on 10 pixels of the frame. The pixel of the frame on the head is 0,74 mm, which means the shadow map texel is about 0,7 cm.
- **Reference** (32 search and 64 filter samples, no early outputs:)smooth soft shadow. The map of shadows is correct - the rating on it makes noise.

Numbers - on the back of the neck, rectangle 56×50 pixels of the frame with 120 cm ([`tools/stipple.py`](tools/stipple.py)). Grain - the average deviation of a pixel from the average in its cell 3×3, in fractions of average brightness; linearity, 0–1.

| Variant | Switcher | Grain | Brightness |
|---|---|---|---|
| Game | — | 0,231 | 0,053 |
| Same pattern in the shader of measurement | `JIVAT_VSM_LAMP_EXP=still` | 0,231 | 0,053 |
| No time-aliasing | `JIVAT_TAA=0` | 0,207 | 0,052 |
| Sample pattern changes by personnel | `JIVAT_VSM_LAMP_TAA=1` | 0,105 | 0,072 |
| The lamps only keep the far side | `JIVAT_VSM_LAMP_SIDES=1` | 0,067 | 0,077 |
| Hard shadow | `JIVAT_VSM_LAMP_SOFT=0` | 0,032 | 0,040 |
| Reference | `JIVAT_VSM_LAMP=truth` | 0,027 | 0,041 |
| Experience: Your own point in search | `JIVAT_VSM_LAMP_EXP=still,own` | 0,034 | 0,042 |
| Head without hair | content `groom` | 0,027 | 0,090 |
| No lamp shadows | `JIVAT_VSM=0` | 0,025 | 0,085 |

What follows:

- **No smoothing or hashed alpha hair.** Without TAA, the hash is turned off and the grid remains: 0,207. With TAA, the grain is even higher - probably from its sharpness (0,75); it wasn't independently tested.
- **The pattern is worth it.** In an eight-frame series via 0,3 s ([`tools/lamp-stipple-series.bench`](tools/lamp-stipple-series.bench)) a 0,30–0,31 grain, the frames match the first on 0,985–0,994 (correlation of brightness on the same rectangle). Frozen torch flicker (`JIVAT_LIGHT_FREEZE=1`) - same numbers. In the series, the grain is higher than in the table (0,23): the head there stands on a pixel to the side, and the rectangle covers a little different skin.
- **The game is lighter than the standard 28 %:** 0,053 against 0,041. A grid is a pixel that the filter mistakenly thinks is illuminated.
- **The pattern on the staff grid does not cure.** The grain falls by half, but the back of the head lightens to 0,072 at 0,041 at the reference: light flows into the shadow. The same result was in [ 5 parsing November](../2026-11-04-lamp-pcss/step-2d-why.md), so this mode is turned off.
- **With the edges of "only the far side" the shadow of strands on the back of the head is not at all** (0,077 — almost as if without)shadows: the strand is turned to the lamp face, and such a face does not keep it. This is not an edit: this is how light leaks return through one-way surfaces corrected by [10](../2026-11-10-lamp-one-sided/README.md) and the stainless surfaces [11 november](../2026-11-11-lamp-objects-two-sided/README.md).

## Reason

The lamp shadow counts `omniShadow` in [`light.frag`](../../../Jivat/shader/lighting/light.frag): search for the barrier, it is the width of the penumbra, then the filter. The grid gives three things together.

**1. Search looks far away from the point and rarely.** Search radius is `2·S/dist` from the lamp, where `S` is the size of the flame. On the surface is a circle with a radius of `2·S`: 12 cm with a flame 6 cm (silence), at whatever distance the lamp stands. The radius is designed to block in the fifth part of the way from the lamp. The first step takes four samples from eight, at 0,43–0,97 radius, that is, in 5–12 cm from the point; each reads four texes. If all sixteen are empty, the dot is considered illuminated and the rest of the sample is not readable. The first step does not read the first step.

**2. The fence is small and lies close.** The rows cast shadows with tapes on 2 mm ([`vertex_process.glsl`](../../../Jivat/shader/materials/vertex_process.glsl), `strandShadowRibbon`), and the lamp card texel at the head is about 0,7 cm: the cube face is not larger than 512 texels, and the markup of the pages is not smaller than four pixels of the frame. A tape thinner than texel lies in the map with dotted. The tail and hair at the edge of the hairstyle are already searchable, so four samples either get in or out. Caught - the filter reaches the point and gives a shadow. Not hit - "lit up".

**3. Samples are rotated by pixel noise, and the rotation does not change in frames.** The angle is taken from `interleavedGradientNoise` by pixel coordinate. The neighboring pixels have different angles, so "caught" and "not hit" alternate from pixel to pixel, oblique rows of this noise. A pixel is about ten times smaller than a shadow texel, so the grid is frequent. The angle is the same, and the time smoothing averages the same frames.

In the sun there is no grid: the sun filter has no search with early output, no turn of samples - 4×4 texel around the point. On Mac it should not be: VSM is turned off by default, and with `-vsm 1` the lamp shadows are rigid, in one sample.  Mac wasn't filmed.

The kind of filter paths (`JIVAT_VSM_LAMP_EXP=still,paths`) that support, but it doesn't prove: dark grid pixels have a higher red channel than light (224 vs. 198 – they reached the filter), but the color of several lamps is added in the frame, and the path of one lamp cannot be read. Evidence - experience below.

## Experience: Your own point in search

In the shader measurement (`light_vsm_probe`) was added the `own` experience to `JIVAT_VSM_LAMP_EXP`: the first step of the search reads four more texels of the point itself. "Lighted" means that they are empty and they are not visible. In the game, this shader does not work, it is turned on only by measurement variables. With editing in-game, experience is removed from the code: what he did became the behavior of the game.

![Game, experience and benchmark: the back of the head with 120 cm and the neck behind the ear with 60 cm](2-own.jpg)

- **No net**, the shadow under the tail and behind the ear is smooth and soft, like a standard. Grain 0,231 → 0,034brightness 0,053 → 0,042 (standard 0,027 and 0,041).
- **The frame matches the reference.** The frames of different runs are repeated: the game and its pattern in the shader of measurement with 60 cm coincide to the pixel, with 120 cm differ no more than on 5 levels. Therefore, the comparison is accurate:

| Pair | Type | They differ more than in 8 levels | More than that 24 |
|---|---|---|---|
| Playing | 120 cm | 0,030 % pixel | 0,005 % |
| Experience → benchmark | 120 cm | 0,0003 % | 0 |
| Playing | 60 cm | 0,354 % | 0,064 % |
| Experience → benchmark | 60 cm | 0,0045 % | 0 |

- **It's not just the back of the head that changes.** The same grid was on the hero's back under the gate and on the edge of the torch shadow on the wall; at the base of the column, light flowed on the stone. With experience, these places are smooth and darker. All changes are in the dark side, the rest of the frame is the same.
- **Remainder:** in the small triangle of the neck at the collar, a weak net is visible with experience and on the head without hair. It's nothing to do with this; where she came from, I didn't know.

## Editing in game

The first step of searching for a screen in `omniShadow` ([`light.frag`](../../../Jivat/shader/lighting/light.frag)) reads five samples: four of the previous ones and the Texels of the point itself. "Lighted" means that all twenty Texels are empty, "in the shadows" - that all twenty are closed. The rest of the filter is old.

- Previous search returns `vsm study 16` booth command, for the entire run — `JIVAT_VSM_STUDY=16`.
- Hard shadow lamps (silence on Metal) editing does not apply: there and so one sample at the point.
- The shadows of the sun is considered by another shader, their editing does not touch.

### Type

 [`tools/lamp-own.bench`](tools/lamp-own.bench) script, 2560×1440, Ryzen, light frozen. Each view is shot three times with one camera: former search, current, again old. The standard is the same run with `JIVAT_VSM_LAMP=truth`.

The world between the pictures of one kind is not worth it: flame, smoke, the breath of the hero. But two runs repeat each other in the picture, so each shot is compared with a reference shot of the same moment ([`tools/own_pairs.py`](tools/own_pairs.py)).

![Tower: head with 120 cm and neck behind ear with 60 cm - before, after, standard](3-own-tower.jpg)

![Harbor House with Game Content: A shot where the previous search diverges from the benchmark, and the largest such place is before, after, the benchmark](4-own-views.jpg)

*In the second column, blue is the game lighter than the standard, red is darker. The yellow frame on the frame is the space enlarged on the right.*

The proportion of pixels of a frame that differ from the reference more than on the 8 levels of the frame 255:

| Type | Content | Do | After | Until again |
|---|---|---|---|---|
| Tower, back of head with 120 cm | original world, head 3a | 0,039 % | 0,001 % | 0,040 % |
| Tower, from behind the ear with 60 cm | original world, head 3a | 0,368 % | 0,007 % | 0,376 % |
| Harbor house, view 2 | original world, head 3a | 0,064 % | 0,045 % | 0,063 % |
| Harbor house, view 3 | original world, head 3a | 0,272 % | 0,085 % | 0,264 % |
| Harbor house, view 4 | original world, head 3a | 0,340 % | 0,105 % | 0,338 % |
| Harbor house, view 3 | playful | 0,404 % | 0,065 % | 0,404 % |
| Harbor house, view 4 | playful | 0,312 % | 0,093 % | 0,360 % |
| Harbour roast, midnight | playful | 0,637 % | 0,688 % | 0,704 % |
| Harbour at midnight, four views | playful | ≤ 0,001 % | 0 | 0 |

- **Tower:** no net on the back of the head and behind the ear, a shadow like a standard.
- **Harbor house:** the same net was on the shadow of a feather on the table, at the boot and on the hero's hand, at the edge of the shadow of the beam. With the edit, the shadow is flat. The residue after editing (0,05–0,1 %) is grain at the edges of the wide penumbra: there is 12 of the turned filter samples against 64 at the standard. It was before the edit, it is a known filter restriction ([ 5 analysis November](../2026-11-04-lamp-pcss/step-2d-why.md)).
- **The harbor doesn't change at night.** All three numbers are the same: smoke and fire, particles between runs do not repeat. In the four night lamps in the frame almost no.
- **View of 1 at home** looks at the dark wall, there is no difference before or after. ** 2 with game content**  1,2 % in all three columns - fire and smoke of the focus.
- **The rest of the collar.** In a small triangle of the neck, a weak grid is visible and after editing, the standard does not have it. It's the noise of a narrow filter of four samples, not a search; reason not understood.
- **Acceptance.** The edit reduces the frame to the benchmark on 64 samples, and the small shadows at the lamps became darker throughout the game - as the standard. This is the type of user received by pairs 2026-11-14 ("I accept").

### Price in the frame

One build, two sides: `JIVAT_VSM_STUDY=16` – former search, `0` – current search. Test setup `scripts/perf.sh`, Ryzen with RTX 3080window 2560×1440The lights are frozen two repetitions per side, the `interior` (harbour house) and `harbour-night`.

The frame in both places is waiting for the processor (8,4 ms frame vs 2,5–4,3 ms graphics card), so the price is visible in the own time of the graphics card:

| Place, view | Video card, middle: former → current | Δ ms | Δ % | Repeats: former/current |
|---|---|---|---|---|
| interior, look 1 | 2,482 → 2,531 ms | +0,049 | +2,0 % | 2,491 and 2,473 / 2,543 and 2,519 |
| interior, look 2 | 2,807 → 2,875 ms | +0,068 | +2,4 % | 2,797 and 2,817 / 2,873 and 2,878 |
| interior, look 3 | 4,145 → 4,269 ms | +0,124 | +3,0 % | 4,130 and 4,160 / 4,262 and 4,277 |
| interior, look 4 | 3,895 → 4,037 ms | +0,143 | +3,7 % | 3,882 and 3,907 / 4,031 and 4,044 |
| harbour-night, look 1 | 2,350 → 2,470 ms | +0,120 | +5,1 % | 2,373 and 2,327 / 2,533 and 2,409 |
| harbour-night, look 2 | 2,527 → 2,604 ms | +0,077 | +3,1 % | 2,566 and 2,489 / 2,584 and 2,623 |
| harbour-night, look 3 | 2,795 → 2,846 ms | +0,052 | +1,8 % | 2,770 and 2,820 / 2,866 and 2,827 |
| harbour-night, look 4 | 2,626 → 2,696 ms | +0,070 | +2,7 % | 2,635 and 2,617 / 2,708 and 2,685 |

- **Repetitions of the parties are not overlapped in any form.** Average location: interior 3,291 → 3,386 ms (+0,095, +2,9 %), night harbor 2,562 → 2,644 ms (+0,082, +3,2 %).
- **This is the fifth depth sample** for each "lamp-pixel pair that"reached the search. The most expensive types are those where lamps illuminate most of the frame (3 and 4 types at home).
- **FPS:**  119,7 → 118,8, Night Harbor 119,4 → 116,1. In the harbor, this is more than the increase in the graphics card (0,08 ms at a frame 8,4 ms - 1 %): the frame is waiting for the processor, and in the difference FPS there is a noise of the test bench.
- Night Harbor in the test environment - with the original lamps: no layer of light of game content on Ryzen.
- If the price is important, you can replace one of the four distant samples with your point instead of adding a fifth sample. Not checked.

Measurement taken on a separate copy of the test bench. The `perf-stand` test bench is divided into sessions on Ryzen, and between loading, assembly and running, it twice contained the engine of another session (debt [#1361](https://github.com/kaifaty/GothicAI/issues/1361)). Signs of its build: the `vsm: study bits = 16` string in the journal of the "former" side (the engine without edits trims bits to 15) and one checksum of the binary on both sides.

### What's not covered

- **Mac never filmed.** VSM there is a default switched off, and with `-vsm 1`, the lamp shadows are rigid - editing them does not concern them. With soft shadows on Mac (`vsmLampSoft=1`) price not removed.
- Pattern of samples by frames, hard shadow and facets "only the far side as a" replacement are not suitable (the table of options above). Wide strips of strands in lamp maps were not checked.

## How to reproduce

Discussion of the cause:

```bash
TEMPEST_WINDOW_SIZE=3840x2160 BENCH_HOST=ryzen JIVAT_CONTENT=<контент головы> \
  scripts/bench.sh reports/render-features/2026-11-14-lamp-stipple/tools/lamp-stipple.bench .bench/clean-base
```

Options – the same run with a switch from table to folder `.bench/clean-<вариант>` (`still`, `own`, `truth`, `hard`, `nohair`, `notaa`, `lamptaa`, `novsm`, `sides1`). Head content 3a — `~/.local/share/gothic-ai/mpfb/work/build/hero-3a/content`; "hairless" - its copy without the string `groom` in `characters.json`. The `own` variant was shot with an experience that is no longer in the code: with editing it is the game itself, and the previous search is a variant of `base` with a new version of the game `JIVAT_VSM_STUDY=16`. Sheets and numbers:

```bash
~/.local/share/gothic-ai/mpfb/venv/bin/python reports/render-features/2026-11-14-lamp-stipple/tools/stipple.py .bench reports/render-features/2026-11-14-lamp-stipple
```

The second pair (of the two the second run of each pair `JIVAT_VSM_LAMP=truth`; playful — `~/.local/share/gothic-ai/content`):

```bash
TEMPEST_WINDOW_SIZE=2560x1440 JIVAT_LIGHT_FREEZE=1 BENCH_HOST=ryzen JIVAT_CONTENT=<контент> \
  scripts/bench.sh reports/render-features/2026-11-14-lamp-stipple/tools/lamp-own.bench .bench/own-game
```

```bash
~/.local/share/gothic-ai/mpfb/venv/bin/python reports/render-features/2026-11-14-lamp-stipple/tools/own_pairs.py .bench/own-game .bench/own-truth reports/render-features/2026-11-14-lamp-stipple
```

Interior sheet – the same two runs with game content and views at the end of the team: `own_pairs.py .bench/own-game-full .bench/own-truth-full <папка> interior-3 interior-4`.

Price (second side - `JIVAT_VSM_STUDY=0` and `NO_BUILD=1`; before you believe the numbers, check the `vsm: study bits = 16` string in `game.log` first-side):

```bash
PERF_WINDOW=2560x1440 PERF_REPEAT=2 BENCH_HOST=ryzen PERF_ENV='JIVAT_VSM_STUDY=16 JIVAT_LIGHT_FREEZE=1' scripts/perf.sh interior harbour-night
```

## Limitations

- The reason: one scene, one head, two kinds. Editing shot in eleven views: tower, house in the harbor, night harbor. The city was not filmed in the day: the shadows of the sun is considered by another shader. The grid on the century at the candle from [hair-mark](../../content/2026-11-npc-hair/README.md) was not checked; according to the description, it is of the same kind.
- On Ryzen without game content, the harbour lamps don’t burn: a layer of light lies in the content, and the default content folder isn’t there. The first run of the harbor pairs came out dark and will be reshooted from `JIVAT_CONTENT` with Mac.
- The size of the tower torch flames is taken by default (6 cm); the layer of the world was untested.
- **The first batch of footage was taken incorrectly.** The frame of the `shot` team is taken a few frames after it, and the switch in the script was immediately behind it - the footage came out with the already switched mode and a mixture with the history of smoothing. The grain "of the" game was on them 0,107 instead 0,23–0,31. The entire table is recalculated in the second batch, where after `shot` stands `wait`.
