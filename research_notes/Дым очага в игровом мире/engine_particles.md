# Rendering particles of our OpenGothic: what it can and can not for smoke

Source: only local code worktree `elastic-shirley-52e9ff` on `main` (`c2169a5b7`). References – `путь:строка` relative to the root of the repository (links in parentheses lead to the same from this folder). Everything that is deduced by reasoning or arithmetic, and not read directly in the code, is in sections "Inferences".

Short file designations:
- `pfxbucket.cpp` = `OpenGothic/common/graphics/pfx/pfxbucket.cpp`; `particlefx.*` = `OpenGothic/common/graphics/pfx/particlefx.*`; `pfxobjects.*` = `OpenGothic/common/graphics/pfx/pfxobjects.*`
- `main.frag`, `pfx.vert`, `materials_common.glsl` = `OpenGothic/shader/materials/…`
- `common.glsl` = `OpenGothic/shader/common.glsl`; `tonemapping.glsl`, `ambient_light.frag`, `sky_exposure.comp` = `OpenGothic/shader/lighting/…`
- `shaders.cpp`, `material.cpp`, `renderer.cpp`, `sceneglobals.*`, `objvisual.cpp` = `OpenGothic/common/graphics/…`; `sky.cpp` = `OpenGothic/common/graphics/sky/sky.cpp`
- `resources.cpp` = `OpenGothic/common/resources.cpp`; `parser.cpp` = `OpenGothic/common/utils/parser.cpp`
- `particlecontent.cpp`, `particlesdefinitions.cpp` = `OpenGothic/common/game/definitions/…`; `pfxemitter.cpp` = `OpenGothic/common/world/objects/pfxemitter.cpp`; `voblayer.cpp` = `OpenGothic/common/world/voblayer.cpp`; `worldwind.h` = `OpenGothic/common/physics/worldwind.h`

## 1. Lighting: how the color of the particle shades and why gray smoke at night is purple and brighter than the sky

### Takeaway
`BLEND`-particles are drawn by a separate forward shader without point sources, without celestial illumination and without AO: light = sun × Heny-Greenstein phase × shadow + **doubled** surrounding component, which includes the constant `NightAmbient = (0.3, 0.26, 1)·0.36` - blue-violet. At night, the sun is zeroed and the particle receives only `2 × NightAmbient`, whereas the world receives it once (plus the warm light of the bonfires through the delayed illumination), and the night sky is only a fraction of `NightAmbient` through atmospheric scattering. From here, purple smoke, which glows brighter than the sky and walls. `ADD`  `MUL` is not illuminated (emission) and does not depend on exposure.

### Cited Findings
- The alpha function of the particle is taken from the `visAlphaFunc_S` string without texture heuristics `NONE`→`AlphaTest`, `BLEND`→`Transparent`, `ADD`→`AdditiveLight`, `MUL`→`Multiply`, everything else → `Solid` — [material.cpp:88-94](../../Jivat/common/graphics/material.cpp#L88), [parser.cpp:44-54](../../Jivat/common/utils/parser.cpp#L44).
- Shaders on alpha function: `Transparent` → `_f` (FORWARD), `Multiply`/`Multiply2`/`AdditiveLight` → `_e` (EMISSIVE), `Solid`/`AlphaTest` → `_g`/`_g_at` (recording to G buffer) — [shaders.cpp:580-620](../../Jivat/common/graphics/shaders.cpp#L580); particle options are assembled with `-DMESH_TYPE=4` — [OpenGothic/shader/CMakeLists.txt:211-229](../../Jivat/shader/CMakeLists.txt#L211).
- Forward-path (`BLEND`): `color = textureAlbedo(rgb); color *= diffuseLight(alpha); color *= scene.exposure` — [main.frag:443-456](../../Jivat/shader/materials/main.frag#L443).
- `diffuseLight` for particles (`MESH_TYPE==T_PFX`): instead of Lambert, the Heny-Greenstein phase of `henyeyGreenstein(-dot(view,sunDir), a*0.63)`, where `a` is the alpha fragment; sunshine `sunColor*light*shadow`; surrounding `ambient = scene.ambient + (norm.y*0.25+0.75)*NightAmbient*Fd_Lambert`; `sky = vec3(0); // TODO: irradiance`; return `lcolor + ambient + ambient` — [main.frag:117-132](../../Jivat/shader/materials/main.frag#L117).
- The normal billboard-a is `-depth` camera (`v.normal = -depth`), i.e. one for the entire sprite and depends only on the camera tilt — [pfx.vert:92-102](../../Jivat/shader/materials/pfx.vert#L92).
- Constants: `GMoonIntensity = 0.36`, `NightAmbient = vec3(0.3, 0.26, 1)*GMoonIntensity` (commentary "in vanilla game night time attenuated as rgb{18 16 60}"), `Fd_Lambert = 1/π` — [common.glsl:18-23](../../Jivat/shader/common.glsl#L18).
- `textureAlbedo(rgb) = acesTonemapInv(srgbDecode(rgb)*0.78+0.001)*5.0` («HACK: need to preserve look-and-fill of original graphics») — [tonemapping.glsl:43-56](../../Jivat/shader/lighting/tonemapping.glsl#L43); `srgbDecode = pow(c, 2.2)` — [common.glsl:94-96](../../Jivat/shader/common.glsl#L94).
- The color of the top is multiplied by texture **up to** `textureAlbedo`: `t *= shInp.color` — [main.frag:589-591](../../Jivat/shader/materials/main.frag#L589).
- At night, direct light is turned off: `scene.sunColor = sunColor * clouds * push.sunOcclusion`, `sunOcclusion = smoothstep(0, 0.01, sunDir.y)` — [sky_exposure.comp:106-117](../../Jivat/shader/lighting/sky_exposure.comp#L106), [renderer.cpp:2575](../../Jivat/common/graphics/renderer.cpp#L2575).
- `scene.ambient` on CPU: `DirectSunLux/π·0.3·sunOcclude + DirectMoonLux/π·0.3`, then `×0.68 ×0.5 ×2π ×1/π ×0.3`, `DirectMoonLux = 0.32` — [sky.cpp:31-32](../../Jivat/common/graphics/sky/sky.cpp#L31), [sky.cpp:133-149](../../Jivat/common/graphics/sky/sky.cpp#L133); shader `× transmittance(sunDir) × clouds` — [sky_exposure.comp:98-117](../../Jivat/shader/lighting/sky_exposure.comp#L98).
- Exposition: `exposure = 1/max(lum*1.25 + baseL, …)`, `lum = max(objLum*2.5, skyLum*clouds*1.5)` — [sky_exposure.comp:109-118](../../Jivat/shader/lighting/sky_exposure.comp#L109); `baseL = 0 + add`, `add = 1.5` — [renderer.cpp:2570-2581](../../Jivat/common/graphics/renderer.cpp#L2570).
- Peace (G-buffer ambient-passage) `ambient + sky*0.8 + (norm.y*0.25+0.75)*NightAmbient*Fd_Lambert` — `NightAmbient` once and plus the skylights — [ambient_light.frag:69-82](../../Jivat/shader/lighting/ambient_light.frag#L69); later `color *= ao; color *= scene.exposure` — [ambient_light.frag:119-134](../../Jivat/shader/lighting/ambient_light.frag#L119); point sources – separate deferred passage of `drawLights` on the G buffer, to transparent — [renderer.cpp:722-739](../../Jivat/common/graphics/renderer.cpp#L722).
- In the forward particle shader, there is no point source cycle, no light cluster/tree reading: only the shadows of the sun (`L_Shadow0/1`) are connected and, for water/ghosts, the color and depth of the scene is connected — [materials_common.glsl:143-151](../../Jivat/shader/materials/materials_common.glsl#L143), [pfxbucket.cpp:838-846](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L838).
- The shadows of the sun only take `BLEND`: `isShadowmapRequired` = forward neither `AdditiveLight`/`Multiply`/`Multiply2`/`Water` — [material.cpp:140-144](../../Jivat/common/graphics/material.cpp#L140);  `BLEND` itself does not cast a shadow — [shaders.cpp:485-487](../../Jivat/common/graphics/shaders.cpp#L485), [pfxbucket.cpp:781-787](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L781).
- Night Sky: The Moon's Light in LUT Sky = `raymarchScattering(…, normalize(vec3(-1,1,0)), …) * scene.isNight * NightAmbient/DirectSunLux` — [OpenGothic/shader/sky/sky_view_lut.frag:62-94](../../Jivat/shader/sky/sky_view_lut.frag#L62); sky-shot `(sky − maxFog) → облака → ×GSunIntensity ×exposure` — [OpenGothic/shader/sky/sky.frag:98-117](../../Jivat/shader/sky/sky.frag#L98).
- Emission (`ADD`, `MUL`): `outColor = vec4(textureEmmisive(t.rgb), t.a)` without multiplication by exposure and without illumination — [main.frag:459-463](../../Jivat/shader/materials/main.frag#L459); `textureEmmisive = acesTonemapInv(srgbDecode(rgb))*3` — [tonemapping.glsl:38-41](../../Jivat/shader/lighting/tonemapping.glsl#L38).
- `NONE` (`AlphaTest`) the particles are written in a G buffer (`drawGBuffer` for `Solid`/`AlphaTest`) and thus pass through the usual delayed lighting; they're drawn in a shadow map — [pfxbucket.cpp:774-787](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L774), [main.frag:366-372](../../Jivat/shader/materials/main.frag#L366).
- The fog is applied after all the scenes that are transparent in depth **opaque**: `drawTranslucent` → … → `drawFog` — [renderer.cpp:739-763](../../Jivat/common/graphics/renderer.cpp#L739); the fog takes the `depth` pixel and mixes it `lum + dst·tr` (`One, OneMinusSrcAlpha`, `alpha = 1−tr`) — [OpenGothic/shader/sky/fog.frag:182-204](../../Jivat/shader/sky/fog.frag#L182), [shaders.cpp:726-735](../../Jivat/common/graphics/shaders.cpp#L726).
- Phase function of sky and fog - `miePhase(dot(rayDir, sunDir))` (peak when looking at the sun) — [OpenGothic/shader/sky/sky_view_lut.frag:22-26](../../Jivat/shader/sky/sky_view_lut.frag#L22), [OpenGothic/shader/sky/sky_common.glsl:23-30](../../Jivat/shader/sky/sky_common.glsl#L23); particle-argument — `-dot(view, sunDir)` — [main.frag:120-121](../../Jivat/shader/materials/main.frag#L120).

### Inferences
- **Numbers of (night arithmetic by constants higher).** `NightAmbient·Fd_Lambert = (0.034, 0.030, 0.115)`. A particle at a horizontal view (`norm.y≈0` → 0.75 multiplier) gets `2·0.75 = 1.5×` of this particle: `(0.052, 0.045, 0.172)`. The Earth of the same albedo (`norm.y=1`) — `1.0×`, the wall (`norm.y=0`) — `0.75×`, and both are still weakened SSAO. The total `BLEND` particle at night is 1,5 times lighter than the earth and 2 times lighter than the walls of the same color. The `norm.y` sign depends on the camera's tilt, the multiplier walks within the range 0.5–1.0.
- **Where's the purple.** At night, `scene.sunColor = 0` (sunOcclusion) and `scene.ambient` is already on CPU near 0.006 and is further multiplied by bandwidth the atmosphere towards the sun below the horizon (probably ≈0 — LUT transmission did not read the). So the only light at night is `NightAmbient` with a R:G:B = 0.30:0.26:1.0 ratio: blue is three times stronger than red, and red is more than green is a blue-violet hue. The gray texture of this shade only repeats. The world around the hearth is additionally illuminated by warm point sources (postponed passage), and the smoke is not, so the contrast "orange wall / purple smoke" is maximum at the fire.
- **Why is the sky brighter.** The sky at night = the fraction of the scattering of the atmosphere from the "moon" × `NightAmbient`, and from it is still subtracted `maxFog`. The daily ratio in `sky.cpp:20-27` (sky ~6000–20000 LC vs. sun 128000) suggests that this fraction is of the order of the day 0.05–0.15. The particle ≈ `0.48·A·NightAmbient` (A is the albedo after the `textureAlbedo`; for gray 128 is ≈0.63, for white 255 ≈4.5 is calculated by the formula ACES-inversion). The gray particle is 2–6 times brighter than the night sky behind it. Figures for the sky - an estimate, not a measurement.
- **Exposition at night** ≈ `1/(1.25·lum + 1.5) ≤ 0.67`: `baseL = 1.5` dominates with low `lum` and prevents the eye "from getting" used to it. This is the same for the world and particles, the ratio of brightness does not affect the.
- **Daytime** particles have no `sky*0.8` (sky illumination is not connected), but `scene.ambient` is doubled. The Sun gives them the Heny-Greenstein phase with an argument `-dot(view,sunDir)`. Under `sunDir` =, the direction of the sun (also in `lambert`) peaks at the view of the sun’s **from**: the smoke is brightest when the sun is behind it, and darkest in the counterlight. The real smoke and the fog in this engine are the opposite. Probably inverted; this is a conclusion from the comparison with the `miePhase` of the sky and fog, not a test in the frame.
- **Data** lighting cannot be corrected: you can only darken `visTexColorStart_S`/`End_S`. The color of the top is multiplied to `pow 2.2` and ACES inversion, so that the color reduction halves the brightness by about a factor of 4–5. But it darkens during the day, and the night shift of the shade with a warm color will distort the daytime view. The engine needs to work: remove the `ambient + ambient` doubling, add `skyIrradiance`, feed point sources to the forward shader (or illuminate particles through the light buffer/clusters) and apparently correct the phase sign.
- `NONE` (`AlphaTest`) — the only way to "data" to the particles that light up the fires and which themselves cast shadow, but they have a hard cut on `alpha < 0.5` and no semitransparency. For smoke, it is suitable only for dense soot flakes.

### Gaps
- The LUT transmittance (`transLut`) value at the sun under the horizon is not read: that `scene.ambient` at night is strictly ≈0 - the conclusion.
- Absolute brightness of the night sky ( `raymarchScattering` integral and `textureNightL0/L1` cloud textures at night) cannot be estimated without measurement in the frame. Smoke/sky "comparison" – order of magnitude.
- Why `ambient + ambient` particles and the phase sign are intentional (vanilla fit) or an error, the code is not explained.

## 2. Mixing: Which visAlphaFunc is supported and why MUL draws black squares

### Takeaway
Supported by `BLEND` (ordinary "over", illuminated), `ADD` (additive, emitting, etc. without lighting,) `MUL` (multiply, emit) and `NONE` (alpha test in G buffer). `MUL2`, `SUB` and all the other lines become silently opaque `Solid`. `MUL` broken for conventional textures: `DstColor·src + SrcColor·dst = 2·src·dst` mixing ignores alpha, and `src` goes through ACES inversion ×3. The black background of the texture gives a black square, white - re-light about 40 times; "neutral"  ≈ 134/255.

### Cited Findings
- The alpha-function strings of particles: only `NONE`, `BLEND`, `ADD`, `MUL`; otherwise `Solid` — [parser.cpp:44-54](../../Jivat/common/utils/parser.cpp#L44). `Multiply2`  `Ghost` from the description of PFX can not be obtained (for `MULTIPLY_ALT` → `Multiply2` is, but it is another bootloader — [material.cpp:174-179](../../Jivat/common/graphics/material.cpp#L174)).
- Mixing state: `Transparent` → `SrcAlpha, OneMinusSrcAlpha`, without depth recording (comment "premultiply in shader", but no premultiplication in shader); `AdditiveLight` → `SrcAlpha, One`; `Multiply`/`Multiply2` → `DstColor, SrcColor`; the depth is checked everywhere by `LEqual` and not written — [shaders.cpp:500-535](../../Jivat/common/graphics/shaders.cpp#L500).
- `Multiply`  `AdditiveLight` uses an emissive fragment shader `_e` — [shaders.cpp:603-611](../../Jivat/common/graphics/shaders.cpp#L603); he's out `textureEmmisive(t.rgb)` = `acesTonemapInv(pow(rgb,2.2))*3` — [main.frag:459-463](../../Jivat/shader/materials/main.frag#L459), [tonemapping.glsl:28-41](../../Jivat/shader/lighting/tonemapping.glsl#L28).
- Top color on CPU: `AdditiveLight` RGB multiplied by alpha life, `a = 255`; for others (including `MUL`) `rgb = visTexColor`The alpha of life only goes into `.a` — [pfxbucket.cpp:648-658](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L648).
- Order of drawing of transparent groups inside the bucket: `Multiply, Multiply2, Transparent, AdditiveLight, Ghost` (water commented on); the bucket is drawn only if its alpha matches — [pfxbucket.cpp:789-802](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L789).
- `Solid`/`AlphaTest` particles are drawn in a G buffer and in shadow — [pfxbucket.cpp:774-787](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L774); in G buffer, alpha is only involved in the discarding `t.a < 0.5` — [main.frag:580-583](../../Jivat/shader/materials/main.frag#L580).

### Inferences
- **MUL = black squares (arithmetic).** The result of the `= 2·src·dst` pixel, where `src = 3·acesInv(rgb^2.2)` textures × the color of the top. `acesInv(0) = 0` → where RGB is black (the usual background of the smoke alpha texture), the pixel turns black regardless of the alpha. Alpha and Smooth Appearance/Disappearance `MUL` they do not work at all: factors `DstColor`/`SrcColor` alpha is not used, but the color of the top is `MUL` alpha doesn't multiply. "Never changes background" `src = 0.5`that is `acesInv(lin) = 1/6`, `lin ≈ 0.244`, `rgb ≈ 0.527` (~134/255). White 255 gives `src ≈ 21.7` - background light ~43×. Vanilla MUL textures (white = neutral) are not suitable here. You can only draw your texture with a ~134 background instead of black, but even then the particle will appear and disappear in a leap.
- **ADD smoke-bad.** Brightness is formed without saturation and does not depend on the exposure and time of day: at night, gray additive smoke glows, during the day it is almost not visible against the background of the pre-exposed sky.
- **BLEND — the only practical smoke regimen.** It is the only semi-transparent and illuminated, with section restrictions 1.
- Through `NONE` you can get "hard" flakes with delayed lighting and shadow, but without translucence.

### Gaps
- How exactly MUL looks in the frame, the code cannot be checked; black background textures – assumptions about typical smoke textures. Specific TGA databases were not opened.

## 3. Soft particles: is there attenuation at the intersection with geometry

### Takeaway
No. The particle is a flat, parallel-screen quad with `LEqual` depth testing and no reading of the depth buffer in the particle shader, so a roof or wall cuts the sprit with a hard line. `visZBias`, which shifts the sprit to the camera, from the descriptions of PFX is not specified.

### Cited Findings
- Particle pipeline state: `ZTestMode::LEqual`, depth not written for `BLEND/ADD/MUL` — [shaders.cpp:500-535](../../Jivat/common/graphics/shaders.cpp#L500).
- The depth and color of the scene are only attached to the shader if `isSceneInfoRequired` is only `Water` and the color is the color of the scene `Ghost` — [material.cpp:136-138](../../Jivat/common/graphics/material.cpp#L136), [pfxbucket.cpp:843-846](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L843);  `sceneColor`/`gbufferDepth` is only available under `WATER || GHOST` — [materials_common.glsl:148-151](../../Jivat/shader/materials/materials_common.glsl#L148). In the forward branch of particles (`mainForward`) there is no depth reference — [main.frag:442-456](../../Jivat/shader/materials/main.frag#L442).
- Quad orientation – the `pfxLeft/pfxTop/pfxDepth` vectors common to the frame (from the matrix of the view parallel "to the screen, not" to the camera for each particle) — [OpenGothic/common/graphics/sceneglobals.cpp:103-105](../../Jivat/common/graphics/sceneglobals.cpp#L103), [pfx.vert:90-99](../../Jivat/shader/materials/pfx.vert#L90).
- `visZBias` shifts the tops on `size.z` to the camera (`size.z = 0.1·средний размер`) — [pfx.vert:154-155](../../Jivat/shader/materials/pfx.vert#L154), [pfxbucket.cpp:639](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L639); it is only available in the Sprites-Wob designer (`vob.bias != 0`) — [particlefx.cpp:34](../../Jivat/common/graphics/pfx/particlefx.cpp#L34); the designer of the PFX description does not (touch it by default `false`) — [particlefx.h:111](../../Jivat/common/graphics/pfx/particlefx.h#L111), [particlefx.cpp:39-110](../../Jivat/common/graphics/pfx/particlefx.cpp#L39).
- Built-in appearance and disappearance – only by time of life (section 5), not by depth — [pfxbucket.cpp:633-634](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L633).
- A copy of the depth of the scene for transparent already exists (`stashSceneAux` before water and transparent ones; `scene.sceneDepth` tethered to water/ghosts) — [renderer.cpp:729-739](../../Jivat/common/graphics/renderer.cpp#L729), [pfxbucket.cpp:843-846](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L843).

### Inferences
- Soft particles are a work in the engine, but small: bind `L_GDepth` to the forward variant of the particles and multiply alpha by `saturate((z_scene − z_particle)/fadeDist)`. The mechanism of binding the copy of depth already exists in water and ghosts.
- Without this, the data remains: raise the emitter above the roof edge (`shpOffsetVec_S` or layer position), reduce the initial size (`visSizeStart_S`) and height (`visSizeEndScale`) so that young particles do not cross the roof. Built-in alpha buildup in first 10 % of life (5 section) slightly hides the cut near the tube.

### Gaps
- It is not verified whether `scene.sceneDepth` is compatible with resolution and time with transparent passage when the apscale is turned on; to assess the complexity, it is worth reading in `stashSceneAux`.

## 4. Sorting and redrawing: how density accumulates

### Takeaway
There is no sorting between buckets or inside the bucket. Particles are drawn by a single instanced call in the order of slots, and new particles occupy the first free slots, so that the order does not depend on depth or even age. Density builds up with normal density "over": `покрытие = 1 − (1−α)^N`. There is no self-shading and absorption inside the plume: all particles are illuminated in the same way, so the smoke thickness does not darken, but only becomes opaque.

### Cited Findings
- Buckets (one for the PFX definition) are stored in `std::list` and drawn in order of creation — [pfxobjects.cpp:81-92](../../Jivat/common/graphics/pfx/pfxobjects.cpp#L81); transparent mesh is drawn whole to all particles — [OpenGothic/common/graphics/worldview.cpp:499-502](../../Jivat/common/graphics/worldview.cpp#L499).
- All bucket – one `draw(…, 6, 0, count)` call across all slots, dead slots are sized 0 — [pfxbucket.cpp:851](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L851), [pfxbucket.cpp:625-628](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L625).
- Release of new particles every tick begins the search for a free slot with an index 1 (`id%blockSize`) — [pfxbucket.cpp:586-604](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L586).
- Words `sort`, `cull`, `frustum` catalogue `graphics/pfx` no (verified `grep` by `OpenGothic/common/graphics/pfx/*`).
- The light of each particle depends only on its fragment: the phase, the shadow of the sun at the point and the surrounding constant; no neighbors density, no depth inside the cloud — [main.frag:117-132](../../Jivat/shader/materials/main.frag#L117).

### Inferences
- With the same color of all particles, the order errors in "over"are almost invisible. But if the color or alpha changes over a lifetime (for example, dark at the pipe → light at the top), the order of the slots gives flickering and "jumping" layers, especially when viewed from the bottom up or from top down along the pole.
- To make the plume look voluminous, only color gradients and alphas in life are available. True self-shading (top lighter, bottom and core darker) requires work in the engine.
- Each overlapping pixel is another complete passage of a fragmented shader with a shadow; dense smoke from many large sprites of roads to fill. There is no global limit (section 9).

### Gaps
- The cost of re-drawing on M1 Pro was not measured; no performance numbers for smoke.

## 5. Size, Alpha and Color for Life; turn-off

### Takeaway
Color and size are only linear interpolation of "beginnings by ends". Alpha is linear, but with sutured attenuations: it increases from scratch during the first 10 % of life and falls to zero during the last 10 %, it is not configured. There is no random sprite rotation, time rotation and random size; only the time of life, speed and direction are random (evenly in the direction of the `avg ± var`).

### Cited Findings
- Age `a = 1 − life/maxLife` (0 at birth, 1 at death) — [pfxbucket.cpp:31-33](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L31).
- Colour: `cl = colorS·(1−a) + colorE·a` — [pfxbucket.cpp:631](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L631).
- Alpha: `clA = (min(a,0.1)/0.1)·αS·(1−a) + (min(1−a,0.1)/0.1)·αE·a`, with the comment that vanilla particles also seem to be smoothly appearing and disappearing — [pfxbucket.cpp:632-634](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L632); `visAlphaStart/End` divide 255 — [particlefx.cpp:90-91](../../Jivat/common/graphics/pfx/particlefx.cpp#L90).
- Size: `scale = (1−a) + a·visSizeEndScale`; `szX/szY = visSizeStart·scale` — [pfxbucket.cpp:636-639](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L636). Size in shader - the total width of the quad (`±0.5`) — [pfx.vert:78-79](../../Jivat/shader/materials/pfx.vert#L78), [pfx.vert:149-150](../../Jivat/shader/materials/pfx.vert#L149).
- Color and alpha at the top – `uint8_t` without limit from the top — [pfxbucket.cpp:641-658](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L641).
- Accident: `randf(base,var) = base + var·(2u−1)`, `u` – with step 1/10000 — [pfxbucket.cpp:259-265](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L259); it is applied to life – [pfxbucket.cpp:275](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L275), to speed – [pfxbucket.cpp:432-436](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L432), to angles — [pfxbucket.cpp:384-385](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L384). The size and color of the accident are not — [pfxbucket.cpp:609-662](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L609).
- Orientation: `NONE` (over screen), `VELO` (turning on the screen speed projection and stretching `1.5·(1−|dir.z|)`), `VELO3D` (along the speed); time-turn or random angle is absent — [pfx.vert:123-147](../../Jivat/shader/materials/pfx.vert#L123), [particlefx.cpp:282-290](../../Jivat/common/graphics/pfx/particlefx.cpp#L282).
- `visYawAlign` (only a rotation around the vertical) is exhibited only for sprites-wobs — [particlefx.cpp:33](../../Jivat/common/graphics/pfx/particlefx.cpp#L33).
- `visTexIsQuadPoly = 0` gives a triangle instead of a quad — [pfx.vert:81-82](../../Jivat/shader/materials/pfx.vert#L81), [pfx.vert:149-152](../../Jivat/shader/materials/pfx.vert#L149).

### Inferences
- There are no curves (multiple keys for size, color, or alpha) – only two dots. The nonlinear view of the data can be simulated by **emitter-chain** (`ppsCreateEm_S`, partition 7) or **superimposition** of several of its definitions with different lifetimes and sizes. Curves from the age of the particles so do not get.
- Built-in 10 % attenuation is good for smoke: the "pipe has no pop-up". But if `visAlphaStart` is small and `visAlphaEnd` is large, the peak will be late, and the build-up – the first 10 % – from zero to the already interpolated value.
- The uniformity of equally rotated sprites with data is broken only by a few of its textures (pre-rotated versions) in different definitions superimposed on each other. Random turn and particle size spread – work in the engine: there is a place in `PfxState`, but the shader does not read it.
- Negative or zero life gives `uint16_t` from negative float (undefined behavior) - `lspPartVar` should not exceed `lspPartAvg`.

### Gaps
- Key curves in the original ZenGin (if there were any) are not reflected in the code; there is no comparison with vanilla.

## 6. Texture animation and textures in visName_S

### Takeaway
The `_A0.._An` sequence is cyclically played at `visTexAniFPS`, but **one-shot** (all particles of all emitters of that PFX simultaneously) is played over the global clock scene. No random particle frame, no age flipbook, `visTexAniIsLooping` ignored. You can only put your smoke texture through `JIVAT_TEXTURES` (DDS/PNG by name) or in a database.  `content/materials` maps for **not** particles apply: particle material constructor causes `loadTexture`, not Q `loadMaterialAlbedo`.

### Cited Findings
- Footage: `loadFrames(vis_name_s, vis_tex_ani_fps)`, `//TODO: visTexAniIsLooping` — [material.cpp:88-94](../../Jivat/common/graphics/material.cpp#L88); `texAniFPSInv = 1000/fps`,  `fps ≤ 0`: The entire sequence per second — [material.cpp:216-223](../../Jivat/common/graphics/material.cpp#L216).
- Search for frames: the name must contain `_A0`, the `_A0,_A1,…` frames are taken while `hasTexture` finds them — [resources.cpp:2204-2235](../../Jivat/common/resources.cpp#L2204); `hasTexture`  `.TGA` extension and only searches in `hdTextures` and base textures — [resources.cpp:2196-2202](../../Jivat/common/resources.cpp#L2196).
- Frame selection when rendering: `frame = (itm.timeShift + scene.tickCount)/mat.texAniFPSInv`, one `L_Diffuse` binding to call — [pfxbucket.cpp:827-830](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L827); `timeShift` no one is assigned (by default 0) — [pfxbucket.h:123](../../Jivat/common/graphics/pfx/pfxbucket.h#L123).
- UV-animation (`texAniMapDirPeriod`) and `alphaWeight` for particles turned off (`MESH_TYPE==T_PFX`) — [main.frag:253-259](../../Jivat/shader/materials/main.frag#L253).
- The texture of the particle is `Resources::loadTexture(src.vis_name_s,false,false)` — [material.cpp:89](../../Jivat/common/graphics/material.cpp#L89) → `implLoadTexture` → `implDecodeTexture`: first `hdTextures` (`JIVAT_TEXTURES`, key – a name without `.TGA`), then the textures of the base, otherwise error and `nullptr` — [resources.cpp:2153-2156](../../Jivat/common/resources.cpp#L2153), [resources.cpp:1275-1318](../../Jivat/common/resources.cpp#L1275);  `JIVAT_TEXTURES` indexes `.DDS`/`.PNG` by stema, DDS is preferred — [resources.cpp:793-815](../../Jivat/common/resources.cpp#L793).
-  `content/materials/materials.json` replacements are available through `loadMaterialMaps`/`loadMaterialAlbedo` — [resources.cpp:1148-1185](../../Jivat/common/resources.cpp#L1148), [resources.cpp:2277-2286](../../Jivat/common/resources.cpp#L2277); the path of the particles does not cause (them see above). The document says about textures in general: " `content/materials` and `JIVAT_TEXTURES` maps" — [docs/asset-migration.md:33](../../docs/asset-migration.md).
- If the particle texture is not found (`visMaterial.tex == nullptr`), the emitter is not created — [pfxemitter.cpp:32-34](../../Jivat/common/world/objects/pfxemitter.cpp#L32), [pfxemitter.cpp:51-54](../../Jivat/common/world/objects/pfxemitter.cpp#L51).
- Animation frames are included in the "demand" of texture residency along with the main — [resources.cpp:1432-1439](../../Jivat/common/resources.cpp#L1432).

### Inferences
- The animated smoke texture will "pulse" synchronously across all particles and all foci with this PFX – it harms rather than helps. This synchronicity is broken only by several of its definitions (each - its own bucket) with different sequences or different sequences `visTexAniFPS`; within a definition, the frame is still general.
- Flipbook by age of a particle or random start frame - work in the engine: for example, write a frame index in `PfxState` and choose a layer of texture array in the shader, because now the frame is a separate binding for the entire call.
- The texture of smoke is "pure content" (in the `content/`) is not possible now: it is necessary `JIVAT_TEXTURES` or a little bit of engine editing `loadMaterialAlbedo` in `Material(const Def::ParticleEffect&)`so `materials.json` worked for particles.
- The name in `visName_S` must end in `.TGA`, even if the file is DDS/PNG from `JIVAT_TEXTURES`: `hdTextures` search only works for the name with the extension TGA.

### Gaps
- How Content Packaging (`building_set.py compose`, `JIVAT_CONTENT`) Delivers Particle Textures, Untested. There may be another way to plan, except for `JIVAT_TEXTURES`.

## 7. Wind, direction, dirMode/dirFOR and turn of the emitter layer

### Takeaway
Wind on particles does not work at all: `WorldWind` uses only tissue and vegetation. Motion - clear Euler: `pos += vel·dt; vel += flyGravity·dt` (cm/ms), without air resistance, turbulence and collisions. Direction: `RAND` (sphere), `DIR` (course angle and elevation angle ± spread, course shifted to +90°), `TARGET`. At `dirFOR = OBJECT`, the direction is rotated by the emitter matrix, and the rotation of the layer (`rotation`/`yaw_deg`) reaches it. Issuer shape (box/circle/sphere/line) **not** turning around, just `shpOffsetVec`.

### Cited Findings
- Integration: `ps.pos += ps.dir*dt; ps.dir += decl.flyGravity*dt` — [pfxbucket.cpp:456-461](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L456); no other force.
- `WorldWind::sample`/`shaderMatrix` they are caused only by tissue and vegetation — [worldwind.h:9-43](../../Jivat/common/physics/worldwind.h#L9), [OpenGothic/common/physics/dynamicworld.cpp:2815-2821](../../Jivat/common/physics/dynamicworld.cpp#L2815), [OpenGothic/common/graphics/visualobjects.cpp:824-831](../../Jivat/common/graphics/visualobjects.cpp#L824);  `graphics/pfx`, `pfxemitter.*` and `pfx.vert` do not have the word "wind" except for a comment `MFX_WINDFIST_CAST` — [pfxbucket.cpp:415](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L415).
- `flyCollDet_B`  [particlefx.cpp:79](../../Jivat/common/graphics/pfx/particlefx.cpp#L79) (`grep flyCollDet` outside `particlefx.*` is empty).
- `DIR`: `head = 90 + randf(dirAngleHead, var)`, `elev = randf(dirAngleElev, var)`, vector `(cos e·cos h, sin e, cos e·sin h)`; the spread ≥180° is zeroed (hack `STARGATE_PARTICLES`) — [pfxbucket.cpp:374-390](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L374).  `dirFOR` `OBJECT`/`object` multiplies the vector by the strings of the emitter matrix, while `WORLD` does not — [pfxbucket.cpp:391-403](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L391). The `"object"` line in lowercase means `Node` — [particlefx.cpp:250-258](../../Jivat/common/graphics/pfx/particlefx.cpp#L250).
- `RAND`: spherely — [pfxbucket.cpp:364-373](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L364). After the selection, the direction is normalized and multiplied by `randf(velAvg, velVar)` — [pfxbucket.cpp:432-436](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L432).
- Form: `BOX/SPHERE/CIRCLE/LINE` points are built in local coordinates and scaled by `shpDim·shpScale(t)` on world axes; the emitter matrix does not apply to them (except for the `MESH`); when `shpFOR = OBJECT` is turned, it is only turned `shpOffsetVec` — [pfxbucket.cpp:280-361](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L280). `CIRCLE` flat-faced XZ — [pfxbucket.cpp:316-325](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L316). `shpDistribType`/`shpDistribWalkSpeed` — TODO, `BOX` surface of =  — [pfxbucket.cpp:279](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L279), [pfxbucket.cpp:290-302](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L290).
- `useEmittersFOR = 1`: the positions of the particles are local and move with the emitter; `0` — the particle gets world position at birth — [pfxbucket.cpp:429-430](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L429), [pfxbucket.cpp:688-692](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L688).
- Rotation of the emitter layer: `emitter` receives `rotation` or `yaw_deg` — [voblayer.cpp:363-371](../../Jivat/common/world/voblayer.cpp#L363), [voblayer.cpp:387](../../Jivat/common/world/voblayer.cpp#L387);  PFX -capable cocoase creates looped active emitter — [objvisual.cpp:329-335](../../Jivat/common/graphics/objvisual.cpp#L329); `setObjMatrix` → `setPosition` + `setDirection` (3×3 matrix strings) — [objvisual.cpp:362-363](../../Jivat/common/graphics/objvisual.cpp#L362), [pfxemitter.cpp:138-149](../../Jivat/common/world/objects/pfxemitter.cpp#L138), [pfxemitter.cpp:258-262](../../Jivat/common/world/objects/pfxemitter.cpp#L258).
-  `ppsCreateEm_S` chain: a child emitter is created in a tick with the position, activity and fixation of the parent, but **without** `setDirection` — [pfxbucket.cpp:520-526](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L520); `setDirection` it is only passed on to a child if it already exists — [pfxemitter.cpp:147-148](../../Jivat/common/world/objects/pfxemitter.cpp#L147). Default direction - single matrix — [pfxbucket.h:36](../../Jivat/common/graphics/pfx/pfxbucket.h#L36).

### Inferences
- **Wind with data:** continuous demolition – horizontal component `flyGravity_S` (e.g `"0.00002 0.00004 0"` cm/ms²) lean `dirAngleElev`/`dirAngleHead`; turning the entire plume to the direction of the street - `dirFOR = "OBJECT"` + `yaw_deg` in the layer. Gusts and change of direction in time are impossible: `ppsScaleKeys` changes only the rate of release, and `shpScaleKeys` only the size of the shape.
- **Rise without slowing down.**  = buoyancy positive `y` in `flyGravity`, but speed increases without limit; when it is negative, it slows down and turns down. The real plume (fast at the pipe, at the top almost stands and spreads) is transmitted only by the fact that `visSizeEndScale` grows, and `velAvg` is small. Air resistance and noise (curl noise) – engine work;  `WorldWind::sample` is easily presented as a force in `PfxBucket::tick`.
- The spinning emitter daughter of the layer probably releases particles in the world base: the `setObjMatrix` of the static vab is called upon to create, before the daughter is produced. That a static ox is the only challenge is a conclusion, untested.
- Smoke passes through roofs and canopies: no collisions of particles.

### Gaps
- It is not read whether `ObjVisual::setObjMatrix` is called for static layer wobs repeatedly (this solves the issue with the rotation of the subsidiary emitter).

## 8. Time of day: Can you make PFX different day and night

### Takeaway
No Hooks. `m_bIsAmbientPFX`  `timeStartEnd_S` is read in `ParticleFx` and is not used anywhere else; emitters of wobs and layers are always active and looped. Day and night only the lighting of `BLEND` particles (changes section 1). `ADD`/`MUL` they look the same at any time.

### Cited Findings
- Fields are read — [particlefx.cpp:106-107](../../Jivat/common/graphics/pfx/particlefx.cpp#L106); Daedalus- `TIMESTARTEND_S`/`M_BISAMBIENTPFX` binding is only available if the program declares them to be [OpenGothic/common/game/definitions/definitiontypes.cpp:129-134](../../Jivat/common/game/definitions/definitiontypes.cpp#L129) (block `if(s.find_symbol_by_name("C_PARTICLEFX.FLOCKMODE"))`); there are no other `m_bIsAmbientPFX`/`timeStartEnd_S` references in `OpenGothic/common` (verified `grep`).
-  PFX-bow emitters are created with `setActive(true)`, `setLooped(true)` — [objvisual.cpp:329-335](../../Jivat/common/graphics/objvisual.cpp#L329); the emitter layer has no time fields - only permissible `key, kind, position, rotation, yaw_deg, pfx` — [voblayer.cpp:364](../../Jivat/common/world/voblayer.cpp#L364).
- The emission path is not multiplied by exposure and is not illuminated — [main.frag:459-463](../../Jivat/shader/materials/main.frag#L459).
-  `particles.d` descriptions are read once when a particle definition database is created; after editing, we need to restart — [particlesdefinitions.cpp:11-15](../../Jivat/common/game/definitions/particlesdefinitions.cpp#L11), [docs/asset-migration.md:195](../../docs/asset-migration.md).

### Inferences
- Make the smoke darker at night and without a purple hue, and during the day lighter, you can only in the engine. Options: (a) fix particle illumination (section 1) – then one PFX will look right at any time; () b support `timeStartEnd_S` (set and turn off the emitter at game hour) and supply two emitters; () c add the emitter's time field to the layer. Option (a) is better: it treats the cause and does not double the number of emitters.
- `m_bIsAmbientPFX` in the sense of vanilla ZenGin - "environmental effect", but as the vanilla engine used it, the local code does not show.

### Gaps
-  `timeStartEnd_S`/`m_bIsAmbientPFX` semantics in the original ZenGin (who reads the line format) in the repository are not documented.

## 9. Other limitations of realism: number of particles, range, LOD

### Takeaway
The main practical limitation is the radius of **40 m from the camera**: the emitter does not release particles, and the plume disappears after one time of life. When it approaches, it grows again from scratch, there is no preliminary warming up. Number of particles per = `ceil((lspPartAvg+lspPartVar)·maxPps/1000)` emitter, and when slots are scarce, the output is silently skipped. Lifetime is stored in `uint16`, a maximum of ~65,5 s LOD, distance attenuation and cut off on the pyramid of visibility to the particle.

### Cited Findings
- `viewRage = 4000.f` (cm) — [pfxobjects.h:22](../../Jivat/common/graphics/pfx/pfxobjects.h#L22); release-only `nearby` — [pfxbucket.cpp:517-518](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L517), [pfxbucket.cpp:549-553](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L549); the empty block is released if the emitter is far away — [pfxbucket.cpp:536-545](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L536); starting point - camera position `camera.originLwc()` (`origin+shake`) — [OpenGothic/common/graphics/worldview.cpp:391](../../Jivat/common/graphics/worldview.cpp#L391), [OpenGothic/common/camera.h:135](../../Jivat/common/camera.h#L135).
- The new block starts with `timeTotal = 0` — [pfxbucket.cpp:148-173](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L148); tick-out = `ppsScale(t1)·ppsValue·dt` — [pfxbucket.cpp:16-29](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L16).
- Block size: `lt = lspPartAvg+lspPartVar`, `pps = ceil(maxPps())` (maximum keys `ppsScaleKeys`·`ppsValue`), `blockSize = ceil(lt·pps/1000)` — [pfxbucket.cpp:43-48](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L43), [particlefx.cpp:155-179](../../Jivat/common/graphics/pfx/particlefx.cpp#L155); in the absence of a free slot, the release is terminated — [pfxbucket.cpp:598-603](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L598).
- Life — `uint16_t life, maxLife` — [pfxbucket.h:109-116](../../Jivat/common/graphics/pfx/pfxbucket.h#L109), [pfxbucket.cpp:275-276](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L275).
- Simulation and Buffer Assembly Go to CPU for All Buckets Every Tick — [pfxobjects.cpp:30-51](../../Jivat/common/graphics/pfx/pfxobjects.cpp#L30); buffer – `Upload` memory, each frame is updated — [pfxbucket.cpp:747-762](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L747).
- The pace can be modulated by keys: `ppsScaleKeys_S`, `ppsIsLooping`, `ppsIsSmooth`, `ppsFPS` (linear or stepwise) — [particlefx.cpp:41-45](../../Jivat/common/graphics/pfx/particlefx.cpp#L41), [particlefx.cpp:292-315](../../Jivat/common/graphics/pfx/particlefx.cpp#L292); shape size - `shpScaleKeys_S` by emitter time — [particlefx.cpp:181-184](../../Jivat/common/graphics/pfx/particlefx.cpp#L181), [pfxbucket.cpp:341-347](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L341).
- Their descriptions: `particles.d/*.json`, `{"format":1,"effects":[{"name","base","set"}]}`;  `set`: Any `C_PARTICLEFX` members with type verification (int/float/string);  `[A-Z0-9_]+` name, without conflict with the base; the error rejects the entire file — [particlecontent.cpp:47-79](../../Jivat/common/game/definitions/particlecontent.cpp#L47), [particlecontent.cpp:121-173](../../Jivat/common/game/definitions/particlecontent.cpp#L121).

### Inferences
- Smoke over the quarter from a distance (from a hill, from a wall) is not visible if the camera is further than 40 m from the pipe. For "the Smoking City," this is the main gap, and it requires engine work: increase `viewRage` for individual effects, warm up at the entrance to the radius (release particles beyond `maxLifetime` forward) or simplify long-range LOD.
- The data available "breathing" tube: `ppsScaleKeys_S` with multiple values, `ppsIsLooping = 1`, `ppsIsSmooth = 1` and small `ppsFPS` give clubs. Slow expansion of the base — `shpScaleKeys_S`. It works because the wob emitters are looped.
- With long-lived particles (12–20 s) and moderate `ppsValue` (5–15), the block is 60–300 particles on the emitter. The limit is screen filling, not CPU, but this is an estimate, not frozen.

### Gaps
- Smoke performance (overdraw on M1 Pro, cost of CPU-assembly for dozens of emitters) was not measured.

## 10. Summary: What data can do (`particles.d` + layer) and what requires an engine or shader

### Takeaway
The data available shape, pace (including pulsation), direction and rotation through the layer, constant demolition and buoyancy through `flyGravity`, point-to-point color, size and alpha, `BLEND` with built-in attenuation and the overlay of several of its definitions. Engine work requires particle lighting (double purple ambient, no point sources and sky, questionable phase sign), soft particles, sorting, random rotation, size and frame scattering flipbook by age, curves more than two points, wind and resistance, collisions, day and night mode, range greater than 40 m with warming, serviceable `MUL`, as well as its particle textures from `content/materials`.

### Cited Findings
- Data ( `C_PARTICLEFX` fields via `set`): `ppsValue`, `ppsScaleKeys_S`, `ppsIsLooping`, `ppsIsSmooth`, `ppsFPS`, `ppsCreateEm_S`, `shpType_S`, `shpFOR_S`, `shpOffsetVec_S`, `shpDim_S`, `shpIsVolume`, `shpScaleKeys_S`, `dirMode_S`, `dirFOR_S`, `dirAngle*`, `velAvg/Var`, `lspPartAvg/Var`, `flyGravity_S`, `visName_S`, `visOrientation_S`, `visTexAniFPS`, `visTexColorStart_S/End_S`, `visSizeStart_S`, `visSizeEndScale`, `visAlphaFunc_S`, `visAlphaStart/End`, `useEmittersFOR` – all read in [particlefx.cpp:39-110](../../Jivat/common/graphics/pfx/particlefx.cpp#L39) and apply in `pfxbucket.cpp` (sections 5, 7, 9).
- Readable, but **don't**: `shpDistribType_S`, `shpDistribWalkSpeed` ([pfxbucket.cpp:279](../../Jivat/common/graphics/pfx/pfxbucket.cpp#L279)), `flyCollDet_B`, `visTexAniIsLooping` ([material.cpp:92](../../Jivat/common/graphics/material.cpp#L92)), `mrk*` (markers), `flockMode/Strength`, `timeStartEnd_S`, `m_bIsAmbientPFX` (search for addresses outside of `particlefx.*` is empty); `visZBias`/`visYawAlign`  PFX is not specified ([particlefx.cpp:33-34](../../Jivat/common/graphics/pfx/particlefx.cpp#L33)).
- Alpha functions: smoke-only work `BLEND`; `ADD` — emitter; `MUL` —  `2·src·dst` emission without alpha; `NONE` — solid alpha test with delayed light; elsewhere — `Solid` ([parser.cpp:44-54](../../Jivat/common/utils/parser.cpp#L44), [shaders.cpp:513-535](../../Jivat/common/graphics/shaders.cpp#L513)).

### Inferences
- Order of work in the engine for the recoil for the smoke of the hearth (estimation): 1) lighting `BLEND` particles - one `ambient`, `skyIrradiance`, point sources, checking the phase sign; healing "purple and brighter than the sky"; 2) soft-particles by copying depth; 3) radius 40 m and warming; 4) random rotation, size and frame per particle (fields in the `PfxState`); 5) wind (`WorldWind`) and resistance in `PfxBucket::tick`; 6) `loadMaterialAlbedo` for the textures of particles (their smoke from the `content/materials`); 7) sorting by depth inside the bucket if the life gradients give visible artifacts of order.
- Before the engine changes reasonable setting data: `visAlphaFunc_S = "BLEND"`;  `visTexColor*` (40–90 - Consider the 2.2 degree and doubled ambient); slow rise (`velAvg` small, `flyGravity_S` with small positive `y` and demolition x/z); big-time `visSizeEndScale`; `ppsScaleKeys` club-house; emitter raised above the roof; two or three imposed definitions with different sizes and times of life against monotony. The purple shade cannot be removed at night.

### Gaps
- No conclusion verified by frame from the game in this work: footage `vob-layer-day.png`/`vob-layer-night.png` banch-d2b ([docs/asset-migration.md:553](../../docs/asset-migration.md)) not opened.
