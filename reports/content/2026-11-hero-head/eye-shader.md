# Eye Shader: A Study

2026-11-12.  7 [head-plan](engine-plan.md#7-shaders-of-skin-eyes-and-hair) step, part "of the eye". Scattered skin and hair remain behind [pipeline NPC](../../../docs/npc-pipeline.md) (flow user decision 2026-11-12). The note answers three questions of the rule "new – first research" ([`AGENTS.md`](../../../AGENTS.md)): what is the eye in reality, how others do it, what does our engine know how to do it. In the end, method, order and acceptance.

## What's wrong now

The torch has the iris of 3a ’s hero light blue and glows as if; wine has squirrels and iris dark, and `roll` at its peak is read by squints ([face-cues.md](face-cues.md#eye-gestures-2026-11-11)). Reasons - by code:
- **No cornea.** The bootloader does not take translucent materials other than water (`gltfmesh.cpp:149-157`), the opaque MPFB cornea was painted black, and the export left only an apple out of sight (`export_test_head.py:273-287`).
- **The eye is pure Lambert.** The material of the eye is only `albedo`; ORM by default (1, 1, 0), the roughness of 1 extinguishes the entire glare (`material_brdf.glsl:16-18`). There is no glare on the eye from the sun, lamp or sky.
- **The squirrel glows in the half-darkness, but does not radiate.** `scene.ambient`  `NightAmbient` is placed on it without any shading (`ambient_light.frag:110-113`), and protein is the lightest albedo of the face: about 0,8 versus 0,3–0,5 in the skin. The shadow of the sun and lamps is too rough for the eyelid (VSM texel is about 0,5 cm), SSAO measures the spheres of 50–150 cm. Under the upper eyelid, the apple does not darken with anything.

## What the eye looks like in reality

Close-up dialogue: camera 40 see 1080p, 67° vertically – 1 mm face around 2 pixels.

| What | Number | pixels |
|---|---|---|
| Apple | 24 mm | ~49 |
| Cornea and visible iris | 11,5 mm; radius of curvature 7,7–7,8 mm, bulge above the sclera 1,65–1,77 mm | ~24 |
| Iris under the top of the cornea | 3,0 mm; the cornea increases it by 1,13 times | — |
| Pupil | 2–4 mm in light, 4–8 mm in darkness | 4–16 |
| Refractive index |  1,376 cornea, 1,336 moisture, tear 1,337 | — |
| Blizzle in the forehead (F0) |  0,021 tear film, bare cornea 0,025 | — |
| Limb (dark ring) | 1–2 mm; A dark, clear ring makes your face look more attractive, thinner with age | 2–4 |
| Lower eyelid tear meniscus | 0,24 mm | ~0,5: just the glare line |
| sclera | warm, not white: photo given about sRGB (125, 110, 98) - hue and fraction of the skin, not absolute albedo; darker and yellower with age | — |

The roughness of the sclera and cornea no one measured; engine-driven 0,0–0,1 (Epic), 0,045 (Reallusion), 0,083 (Heretic). The darkness of the shadow of the century was not measured either; Heretic multiplies albedo in the century to 0,65.

"The" living eye, according to all sources, holds five things: the eye in the light (of the face shadow of the eyelid,)without its glow, a wet sharp glare on the cornea, an iris deep under the dome, a dark limb and a non-white sclera, a wet seam at the eyelid.

Sources - at the end of the note.

## How others do and traps

- **Unreal (Eye, MetaHuman).** One surface-dome on an "egg-shaped" mix. Blick-- GGX normal corneal F0 = Specular × 0,08 (around 0,021). Diffuse goes through scattering, the iris has its concave normal and fake caustics. Refraction – shift of UV in the material: IoR 1,336, depth 1,0–1,4. Shadow of the century - a separate translucent sheet over the open century; when it's made unlit or radiant, **eyes glowing in the dark** is the same problem that we have. Wet seam - a thin shiny strip.
- **Unity HDRP Eye.** Two layers: corneal glare and iris sclera diffuse. Refraction – `refract()` and intersection with the plane of the iris; limb and cheap caustics - formulas ("completely empirically,"says the code).
- **Unity, The Heretic.** Shadow of the **smoothly** century: four points on the eyelids each frame defines the anisotropic spherical Gaussian on the apple, it gives AO and albedo × 0,65. Wet seam - blurring the normal and smoothness of the G buffer in the mask of the century: suitable for delayed lighting.
- **Activision (Jimenez, 2012–13).** Physical refraction of the UV of the iris (`refract`, distance to the plane of the iris, restriction ±6 mm), AO of the eye, shading of the reflection, tear fluid; the eyes were worth 2–3 percent of the frame.
- **Pitfalls:** too white sclera "glows" and does not accept the shadow of the century; refraction "breaks" at sliding angles - the shift is limited; in close-up, the glare in the 1–3 pixel flickers under TAA - roughness not below the threshold.

Refraction against simple parallax on our plane: when viewed under 30° iris shifts 3,5 pixelless and on 2,5 under 45° — 6,1 and 3,8. Depth is required (without it the iris is drawn), full refraction adds 1–2 pixel accuracy, but costs the same as parallax.

## Our engine's capabilities

- **Materials** (`resources_textures.cpp:174-250`): `albedo`, `normal`, `orm`, `emissive`, `hair`, `strand`, `scale`. Transparency is only from GLB (OPAQUE, MASK; BLEND — water).
- **Head** — hard attachment to `BIP01 HEAD`, drawn in delayed G buffer. `FaceRig` rotates the tops of apples to CPU (`facerig.cpp:1375-1397`) and sends them through `setDeformation` - the turn is visible in all aisles, the TAA motion vectors take into account it. At each top of the strain there is **numeral** (`normal.w`, `at+7` slot): there you can put your sign on top.
- **G-buffer:** the albedo has 8 bit-in-chiefs  0, 5, 6, 7 (4 free); ORM — r shading, g roughness, b metal, a - a sign of its material.
- **Blizzle** — GGX, Smith, Shlick, F0 always 0,04; roughness ~0,045. The reflection of the sky is always a street sky, without local reflections.
- **Straight passage** for translucent - only the Lambert of the sun, without lamps and without maps: for the cornea worse than the postponed.
- **The pattern is hair** (PR #1165 and on:)feature in `materials.json` → `Material` → bit of the `BK_HAIR` basket → bit of 4 in the G buffer  ORM channels reused, branches in passages of sun, lamps and environments. I didn't need my own passage.
- **Geometry of the eye** MPFB: we have 276 vertices per apple, the iris is already sunk by a disk at ~2 mm under the sphere of the sclera. One texture on both eyes, mirrored; iris centers in UV near (0,29; 0,70) and (0,70; 0,29), radius ~0,11 UV.

## Approach

All in a long way, patterned on hair; no new passage.

1. **The sign of "the eye".** `eye`  `materials.json` → `Material` → `BK_EYE` basket → 5 G buffer bit. Your ORM eyes.
2. **Wet glare.** In the eye branch F0 = 0,021; roughness from ORM: cornea ~0,06, sclera ~0,1 (lower threshold - for TAA, checked by clip). The sun, lamps and sky give glare through the available GGX.
3. **The shadow of the century on the apple.** `FaceRig` at every turn and blink, he rewrites the tops of apples. He also counts for each vertex how much it is closed by the eyelid: by the position of the edge of the eyelids of the face already deformed by forms (as the point of the eyelids in Heretic, but from the grid itself), and writes it in free form `normal.w`. In the shader, this is the shading of the eye: multiplies **whole** ambient light (`scene.ambient`, `NightAmbient`, sky), the reflection of the sky and partially direct light; plus albedo in the shadow of the century before ~0,65. Shading map in UV is not suitable: the apple goes under the centuries to the ages ±35°.
4. **Skler and limbo.** Map of eye color: the sclera is warm, in brightness - the fraction of the scalp, not white; pinkish corners, dark limb 1–2 mm. This is a content step ([`skin_material.py`](../../../scripts/content/npc/skin_material.py) already measures the scalp).
5. **Iris in the deep.** Exports display iris on the dome of the cornea (convex surface, normal dome), depth to the plane of the iris - in the b ORM channel of (the eye the eye has no metal). Shader shifts the UV albedo over the refracted beam (Jimenez: `refract`, `height / dot(n, −r)`, constraint), before writing to the G buffer.
6. **Wet seam.** Thin strip along the lower eyelid, tied to the shapes of the face, MASK with hashed alpha and low roughness - glare for nothing, the engine does not change. If the strip is not read, later - blurring of normality and smoothness in the eyelid, as in the case of the Heretic. **Delayed** (2026-11-12)user decision: the strip did not read as a wet edge, see. [finish 2](#outcome-of-the-task-2-2026-11-12).

The caustics of the iris and the second normal of the iris are not made: on our plane they are visible only under a strong key light, and there is no place under the second normal in the G buffer.

**Compatibility.** Pipeline head collector NPC (`scripts/content/npc/build_head.py`, #1232) calls for export with an eye map and copies `test-head.face.json`. New Eye Cards: Non-binding Export Arguments; without them, the head is assembled as it is now (the eye without the sign of `eye` is the former Lambert).

## Procedure

- **Task 1:**  1–4 points - sign, glare, shadow of the eyelid, sclera and limb. These are the first two places of the "living eye" according to all sources and the cause of the glow itself.
- **Task 2:**  5–6 points - iris in depth and wet seam. After accepting the 1 problem: the type of eyelid shadow and glare depends on how noticeable the depth is.

Both - visual work: Claude performer on Opus, review Claude.

## Acceptance

The user’s eye on clips, not on the stop frame: the glare and shadow of the century live in motion.
- Head of 3a hero and Wine with head `hero-head-2`, three lights test bench [`hair-light.bench`](../../../scripts/bench/hair-light.bench): torch at night, midday sun, candle in the house. Camera bypasses face, eyes make `glance` and `roll`, blink. Next to the same clip without a sign `eye`.
- Staff limiters: protein at the torch and at candlelight is not brighter than the illuminated skin of the cheek; under the upper eyelid, the apple is darker than the lower one; every light has a glare on the cornea and does not flicker under TAA when turning the head.
- Price: `perf.sh` measurement on the `face-far` site and close-up.

## Outcome of the task 1 (2026-11-12)

**Accepted by the user 2026-11-12** leaf-and-clip `eye-shader-1` (#1244). The 1–4 points of the method are made; how to turn off and how to turn off – [characterization](../../../docs/own-content-characters.md) (point "Shader of the eye").

**Implementation.**
- Sign of `eye: true` in `materials.json` → `Material::eye` → `BK_EYE` (0x1000)  5 bit prompts G buffer. In `gbufOrm`, the eyes are: r – shadowing of the map, g – roughness, b – the fraction of light left by the eyelids.
- Blik (`shader/lighting/eye_brdf.glsl`): GGX with F0 = 0,021, roughness of the ORM eye (cornea 0,06, sclera 0,10), without attenuation of the petal, with smoothing of the glare by changing the normal in the pixel (Kaplanyan–Tokuyoshi). Threshold 0,045 at GGX his, below the map.
- The shadow of the century is `LidShade` (`common/graphics/mesh/lidshade.*`) inside `FaceRig`. The eyelid triangles are once taken from a neutral skin mesh: the stripe is no further than 25 % of the radius from the apple, in the 3a hero - on the 486 triangles at each eye (the 0,45 band of the radius gave 690 with the same edge). From the center of the apple, each triangle closes the tilt segment in the yaw columns (71 column via 2°), the gap between them is the incision of the eye. Separate vertices of the edge of the eyelids are not sought: the MPFB grid does not have a hole in the eye, the skin wraps inside the socket, and the edge on the topology is not located. Share of light at the top of an apple - smooth steps from the edges of two centuries. It is written in `normal.w` deformation and reaches `main.frag` in the length of the normal.
- Skler and limbo — `scripts/content/npc/eye_material.py`. The sclera is the warm white color of the brightness of the cheek of this head, the cheek measured on its skin map under the apples of the exported head. Pinkish, dark limb - 12 % of iris diameter. The iris receives the same brightness multiplier as the sclera: otherwise, Wine has a light iris on a darkened protein was brightest in the eye. Exports take ORM eyes optional `--eye-orm`.
-  `eyes.lid_shade` section writes in head export profile and only together with `--eye-orm` (`LID_SHADE` in `export_test_head.py`). In the general template `test-head.face.json` section is not: the head of the old call - without a sign and without a shadow, the face goes to rest as before. Values: upper eyelid - 0,3 cm, at the edge 0,25; bottom - 0,08 cm, at the edge 0,8. Albedo in the shadow of the century - before 0,65. Direct light shadow of the century takes up to 0,85, surrounding and reflection of the sky - the whole. The reflection of the sky with the eye goes over SSAO: the spheres of SSAO in 50–150 cm quench the entire socket.

**What the footage showed** (`eye-light.bench`, Ryzen, 1920×1080,  3a and `hero-head-2` heads with and without switch; outside git — `~/.local/share/gothic-ai/remaster/hero-head/eye-shader-1/`: `sheet.jpg`, `key.txt`, `clips/`):
- The squirrel no longer glows. Average linear protein brightness in the 0,026 and 0,021 torch in 3a, 0,014 and 0,011 in Wine; cheeklight — 0,035, 0,023, 0,019, 0,012. Without a shader, the protein was 0,050 on the cheek 0,035.  3a has a candlelight 0,33 protein on the cheek 0,36. Wine has the protein of one eye at candlelight (0,29) equal to the skin around the eye but brighter than the cheek under it (0,20): head down, cheek in the shade of the fold, and candle white shines straight.
- Under the upper eyelid, the apple is darker than the lower eyelid, with all 12 eyes up (to the bottom 0,46–0,93); without shader - vice versa or equally.
- The glare on the cornea is in the torch and candles. The torch has a point on the pupil and a strip on the edge of the iris disc, and the candle has a point on the squirrel. On the roundabout it holds: on the frontal angle of the peak 0,13–0,17 vs. 0,08 without a shader, the frame to the frame is no more ×1,2. Horse racing - only on changing camera angles.
- **Noon on the market - no clear glare.** The sun above the eyebrow, the eye in its shadow. Iris is at MPFB a flat disc slightly downwards, and it reflects the sky near the horizon and below: pupil with shader 0,0039without — 0,0041. The glare of the sky will give the dome of the cornea with its normals (point 5, task 2).
- Previous export head without `eye` sign with switch and without looks the same (`run3/old-on`, `old-off`).

**Circles.** 1 — mouth-camera, eye-skin. 2 — camera over the eyes, reflection of the sky over SSAO. The torch top of the protein was lighter than the bottom (0,0205 vs. 0,0178): the torch hangs from above, and the direct light of the shadow of the eyelid took only on the top of the torch 0,6. 3 — direct-light 0,85. 4 — the shadow of the lower eyelid is thinner and lighter: the present lower eyelid has almost no canopy. After that, the top is darker than the bottom of all eyes.

**Verification** `gothic-facerig-test`: shadow grows when blinking, squinting and looking up under the eyelid, under the upper eyelid is darker; without a section (head of the old export) and with `JIVAT_EYE_SHADER=0` - there is no shadow, the blinking does not write it, the face goes to rest; disassembly failures, including `*_cm` greater than apple radius; the fold of skin behind the apple is not taken forever. Every check blushes with its code breakdown. Independence from head rotation is not separately checked: `FaceRig` and `LidShade` do not have a head matrix. The edge of the eyelids and the tops of the apple are considered in the frame of the head bone by the deformation of its grid, the turn of the head in the world does not reach them.

**Cost.** `FaceRig` head 3a (CPU, Mac): mixing forms of speech - 75–90 μs without shadow, 160–180 μs with shadow, if the edge of the eyelid is recalculated. The edge is recalculated only when the tops of the eyelids have moved more than 0,1 mm;  MPFB 's speech patterns shift them. `scripts/perf.sh face face-far`  Ryzen (3080, 1920×1080, two repeats, head 3a with strands, shader on and `JIVAT_EYE_SHADER=0`):
  - close-up `face`: 118,8 and 119,5 frame / s, 2,78 graphics card and 2,75 ms; on the form of 38 cm front - 2,95 and 2,90 ms;
  - `face-far`: 119,6 and 121,1 frame / s, 2,68 and 2,64 ms.

  Repeats of one variant diverge on 1–2 frame / s, so the difference is within the noise: no more than +0,05 ms of the graphics card. Measurement removed with a strip of seam and up to the (shear limit one scalar product); stripless frame is no more expensive. Reports outside git — `perf/` next to frames.

**Limitations of the task 1** (audited 2026-11-12):
- Under the midday sun, there is no clear glare on the cornea. The glare of the sky is given to the task 2: the dome of the cornea with its normal.
- At candlelight, the white of one eye Wine (0,29) is equal to the skin around the eye, but brighter than the cheek under it (0,20): head lowered, cheek in the shade of the fold.

**Not done.**
- The flare strip on the edge of the iris disk at the torch is a stepping stone of MPFB geometry (the disc is recessed at ~2 mm). Leave with the dome.
- The `build_head.py` assembler does not call for an eye step: the pipeline heads are assembled without the sign of `eye`, as before. Step – `eye_material.py` on the head after step `cut` and export with `--eye-orm`; it'll add a flow of collectors.

## Outcome of the task 2 (2026-11-12)

**Accepted by the user 2026-11-12** on the sheet and clips of `eye-shader-2` without strip (#1252). Point 5 of the method is made, point 6 (wet seam) is postponed by the user's decision. How to work and how to turn off - [characterization](../../../docs/own-content-characters.md) (item "Shader of the"eye, "Iris under the cornea").

**Implementation.**
- Dome - [`scripts/content/npc/eye_cornea.py`](../../../scripts/content/npc/eye_cornea.py), right on the GLB head. The protein sphere is adjusted along the tops of the apple outside the iris, the axis of the eye to the center of the iris, the limb is the middle of the dark ring `eye_material.py` in UV, translated into distance from the axis of the axis. Dome - the sphere 0,646 of the radius of an apple (7,75 from 12 mm), passes through the limb on the protein and is reduced to the protein by a smooth maximum (±0,6 mm), without a step. The apple MPFB: protein 1,851 cm, limb 0,786 cm from the axis, dome 1,196 cm, depth of the iris in the center of 2,95 mm.
- 115 the tops of the recessed iris rise along the axis to the sphere of protein (the view from the front does not change), about the 120 of the front tops the dome normals are obtained.
- Depth – `eye_material.py --depth`: distance from the dome to the plane of the limb for each iris texel (distance from the axis is interpolated along the triangles of the apple in the sweep), 0 at the limb, in b ORM eyes, 0,5 cm at the 1. Without `--depth` b as before, 0.
- Shift - `main.frag`, branch `BK_EYE`: the beam to the camera is refracted according to the normal dome (`refract`, n = 1/1,336), stroke length - depth / cos of the angle of the refracted beam with normal the color is taken where the stroke ends: shift in UV - along the gradients u and v on the surface (cotangent frame, like the map of normals). The sign of mirror eyes is given by the gradients themselves. Limit: the refracted beam departs from the normal no more than at 48,5°, the course along the surface is no more than 1,13 depth; where the normal looks sideways from the camera (cosine less than 0,25: the edge of the dome under the eyelid, the sliding glance at the limb), the shift gradually fades to the 0. Difference from Jimenez: instead of the normal plane of the iris, the surface is normal (the axis of the eye in the G buffer is not present); they're in the middle, and the limb is in the depth 0.
- Export: `--cornea <eye_material.json>` causes `eye_cornea.py` on recorded GLB. Without it, the trial head is collected by the bait as in `main`. `build_head.py` no changes, nothing added to the profile template.

**Derogations adopted** (user-generated 2026-11-12).
- **The dome is only in normals and depth, not in geometry.** The eyelids of MPFB heads are adjusted to the protein sphere: in 3a, the skin of the eyelids was neutralized in the eyelids 5–10° from the axis - at 0,82 mm above the protein  10–15° – 0,36, 15–20° – 0,03 mm; the wine is already on the 0,38 mm inside. The dome on the table stands above the protein at 1,0 mm at the center and at 0,4–0,6 mm halfway to the limb and would punch the eyelids without blinking; a dome in geometry would require the shape of an eyelid on it. Consequence: the center of the apple at `FaceRig` (fitting along all vertices) without the disc cavity moved to 1,09 mm forward - to the center of the protein sphere; the eye turns around him and is considered the shadow of the century.
- **There's no glare in the sky at noon.** Peak in the iris circle in the sun: 3a 0,027 → 0,029, 0,041 → 0,041; Wine 0,042 → 0,039, 0,043 → 0,045. In the test bench position, the eyes look down at 4,5°, the upper eyelid 3a covers everything higher than 4,5° from the axis; the visible part of the cornea is tilted to the horizon (up to +2,5°) and below and reflects the horizon and the ground in front of the face, and the reflection of the horizon with F0 0,021 on the iris does not test bench out. Shadow of the century is not the reason: debugging assembly without it on the reflection gave the same peaks, except for one eye (0,049 → 0,058).

**Wet seam - tried, postponed.** Strip along the lower eyelid: part of the head with the shapes of the edge of the century (edge - like `LidShade`), three rows from the century up the apple at 0,8 mm, MASK with hashed alpha, roughness 0,05, its material.
-  1 – light (sRGB 205/178/168, coating 0,85): visible, walks with blinking and rolling eyes, but reads with a pale border of its color, Wine on stop frames – (grainy hashed alpha). The strip does not receive an eye and the eye shadow does not receive: in the sun its pixels 0,13–0,15 vs. 0,03 near - 3–5 times brighter than the cheek.
-  2 Circle – dark, shaded protein (120/100/95, 0,6 coating): not visible, 0,014–0,042 vs. 0,012–0,031 without it.
- Why didn't it work: the real tear meniscus is 0,24 mm, on our plane about a 0,5 pixel; it's only visible in glare. The opaque strip in the G buffer replaces the protein with its color and its normal, and its glare (the narrow smooth tape in the 2–3 pixel) almost never coincides with the source of the protein.
- Next (later): without its geometry - smoothing the normal and roughness at the edge of the century right in a G buffer, like The Heretic, so that the edge of the protein at the century gave a wet glare.

**What the footage showed** (`eye-light.bench`, Ryzen, 1920×1080, head 3a and Wine, " 1 | problem 2" on a single build, plus 2 problem with switch; outside git — `~/.local/share/gothic-ai/remaster/hero-head/eye-shader-2/`: `sheet.jpg`, `key.txt`, `clips/`). The test bench has added frames of bypassing −50°, 0°, +50° (`<свет>-left`, `-mid`, `-right`): No −50° circumvention recording.
- The flare strip on the edge of the iris disk at the torch has gone: the peak in the ring of the iris edge 3a 0,049 → 0,032 and 0,032 → 0,019.
- Iris moves under the dome. The pupil of the 2 task is measured against the same head with the switch: the limb is in place, the difference is only refraction. The angle of the beam to the axis of the eye is taken by the problem 1 of the same frame: its disk is a 2,57 mm pit without a cornea, and its shift is equal to 2,57·sin α. On 26 eyes and angles, frozen to expectation by refraction (2,95·tan(asin(sin α/1,336))·cos α): median 0,97, quartile 0,67–1,29. For example, 3a in the sun, α 51°: expectation of 1,33 mm, measured 1,27. The edge of the iris on the frames ±50° intact, the limb ring does not break.
- The glare of the cornea at the lamps became a point on the cornea: at the candle it appeared on the iris, the 1 problem does not have it there. On the bypass it does not flicker: the change in the peak in the eyes frame to frame inside the angle (95 percentile) in the problem 2 ×1,03–×1,07 vs × 1,04–×1,09 in the problem 1 at five of the six light-heads. Exception - Wine at the torch, type +25°: the point of glare in 1 pixel at the bottom edge of the iris flashes frame to frame (0,025 ↔ 0,05; ×1,72, 8 jumps greater than × 1,2 from 96).  1 has a strip of the edge of the disk.
- The protein did not lighten in any frame: to the 1 problem with the 1,00–1,05,  1,00 candle, 0,92–0,93 sun in 3a and 1,00 wine.  1 problem constraints hold.
- The head of the 1 problem on this assembly is the same: within the eyes of the torch, the average difference with the frames of the task is the same 1 — 0,0000.

**Verification.** `gothic-facerig-test`  `gothic-mesh-gltf-test` is unchanged (2 does not affect `FaceRig` or parsing). Exports without new arguments - by the way `main`.

**Cost.** `scripts/perf.sh face face-far`  Ryzen (3080, 1920×1080, two repeats, head 3a with strands, etc.  1 and 2 tasks on a single assembly) close-up of `face` — 120,3 and 119,0 frame/s  2,738 and 2,768 ms (the largest type - 2,778 and 2,834 ms); `face-far` — 118,6 and 118,8 frame / s, 2,662 and 2,674 ms. Shifting the iris - one reading of the texture per pixel of the eye: no more than +0,06 ms on close-up, in the distance +0,01; s/s - in the noise of repetitions (1–2). Reports outside git — `perf/` next to frames.

**Limitations of the task 2.**
- The dome is not in geometry: the corneal silhouette in profile does not appear.
- The sky is not in the test bench at noon.
- The century has no wet seam.
- The shift is along the normal surface, not along the axis of the eye; there is no caustics and the second normal iris (by the method).

**Not done.**
- `build_head.py` it does not call a step of the eye of the 1 problem, nor a dome: it is the flow of the assembler (`eye_material.py --depth` on the head after `cut`, export with `--eye-orm` and the scaling of the head `--cornea`).

## Sources

- Anatomy and optics: [Wikipedia: Human eye](https://en.wikipedia.org/wiki/Human_eye), [Cornea](https://en.wikipedia.org/wiki/Cornea); [eye-notes MSU](https://web.pa.msu.edu/courses/2010fall/PHY431/PostNotes/PHY431-Notes-Eyes.pdf); [CL Spectrum, corneal](https://clspectrum.com/issues/2012/november/contact-lens-case-reports/); [NCBI, pupil](https://www.ncbi.nlm.nih.gov/books/NBK381/); [limbo](https://pmc.ncbi.nlm.nih.gov/articles/PMC6082326); [Peshek et al. 2011, limbal ring](https://escholarship.org/uc/item/0964610k); [Aston 2021, tear-meniscus](https://publications.aston.ac.uk/id/eprint/42843/1/TMH_methods_PURE_2021.pdf); [Russell et al. 2014, sclerose](https://pubmed.ncbi.nlm.nih.gov/25244481/).
- Engines: [Epic, Photorealistic Character 4.27](https://dev.epicgames.com/documentation/en-us/unreal-engine/photorealistic-character?application_version=4.27); [ MetaHuman Forum on Light Eyes](https://forums.unrealengine.com/t/metahuman-eye-occlusion-shader/541004); [Unity HDRP, eyes](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@16.0/manual/understand-eyes.html); [The Heretic: digital human](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human), [blog](https://unity.com/blog/technology/making-of-the-heretic-digital-human-character-gawain); [Jimenez, course SIGGRAPH 2012](https://www.advances.realtimerendering.com/s2012/index.html); [UnityEyes, Wood 2015](https://arxiv.org/pdf/1505.05916); [Reallusion, tear-stitch](https://manual.reallusion.com/character-creator-4/content/enu/4.0/15_Digital_Human_Shader/Eyes/Digital-Human-Tearline-Shader.htm).
