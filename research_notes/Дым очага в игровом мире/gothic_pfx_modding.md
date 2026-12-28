#  ZenGin (C_PARTICLEFX / zCParticleFX) particle system and how modders make smoke

Note on sources.  Gothic II scripts are quoted from the source mirror in the `auronen/Gothic-2-localization` repository (line numbers per file), `C_PARTICLEFX` class - by file `dosinabox/g2nr_unofficial_update`.  OpenGothic behavior is verified by forking the engine in this repository (`OpenGothic/` next to this folder; references). With the upstream `Try/OpenGothic` line did not check. The meanings of scripts are given as is. If the field in the instance is not set, the engine takes 0 or an empty line. For example `FIRE_SMOKE` no `visalphaend`So there 0.

## 1. What do C_PARTICLEFX fields mean and how do they add up

### Takeaway
Time in all fields in milliseconds, distances in centimeters, angles in degrees.  `velAvg` speed - in cm/ms: 0,04 = 40 cm/s. Gravity `flyGravity_S` — in cm/ms² 0,0001 = 1 m/s². Alpha is given by a number from 0 to 255. The size, color and alpha particles change linearly over its lifetime, from the value of "Start" to the value of the particle "End".  OpenGothic: `m_bIsAmbientPFX`, `timeStartEnd_S` and `flockMode` are readable but not applied anywhere.

### Cited Findings
**Complete list of class fields**  Gothic II (order as in script):
`ppsvalue, ppsscalekeys_s, ppsislooping, ppsissmooth, ppsfps, ppscreateem_s, ppscreateemdelay, shptype_s, shpfor_s, shpoffsetvec_s, shpdistribtype_s, shpdistribwalkspeed, shpisvolume, shpdim_s, shpmesh_s, shpmeshrender_b, shpscalekeys_s, shpscaleislooping, shpscaleissmooth, shpscalefps, dirmode_s, dirfor_s, dirmodetargetfor_s, dirmodetargetpos_s, diranglehead, dirangleheadvar, dirangleelev, dirangleelevvar, velavg, velvar, lsppartavg, lsppartvar, flygravity_s, flycolldet_b, visname_s, visorientation_s, vistexisquadpoly, vistexanifps, vistexaniislooping, vistexcolorstart_s, vistexcolorend_s, vissizestart_s, vissizeendscale, visalphafunc_s, visalphastart, visalphaend, trlfadespeed, trltexture_s, trlwidth, mrkfadespeed, mrktexture_s, mrksize, flockmode, flockstrength, useemittersfor, timestartend_s, m_bisambientpfx`.  `m_bDontKillPFXWhenDone` field in class G2 is not. — [ParticleFX.d (g2nr_unofficial_update)](https://github.com/dosinabox/g2nr_unofficial_update/blob/HEAD/PrjPARTICLEFX/_Intern/ParticleFX.d)

**Units and meaning of fields on wiki OpenGothic** (table-retelling):
- **Release.** `ppsValue` — particle-second. `ppsScaleKeys_S` — a series of factors to `ppsValue`, which passes during the operation of the effect. `ppsIsLooping` — after the last key, the series begins again. `ppsIsSmooth` — between keys smooth transition, not leap. `ppsFPS` — how many keys are passed in a second. — [OpenGothic wiki: Particles](https://github.com/Try/OpenGothic/wiki/Particles)
- **Shape of emitter.** `shpType_S`: POINT, LINE, CIRCLE, BOX, SPHERE or MESH. `shpFOR_S`: WORLD or OBJECT. `shpOffsetVec_S` — centimetre displacement. `shpDim_S` — diameter, length or three ribs, in centimeters. `shpIsVolume` —  BOX and SPHERE particles are born in the entire volume, not just on the surface. `shpDistribType_S` — for LINE and CIRCLE: WALK (uniform traversal of the figure) or RAND. — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **Direction and speed.** `dirMode_S`:
  - DIR — direction angled;
  - RAND — casual;
  - TARGET — point-on.

  `dirAngleHead` — horizontal angle, plus left. `dirAngleElev` — vertical angle, plus up. To both `…Var` adds a scattering ±. `velAvg` and `velVar` - cm/ms. — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **Lifetime.** `lspPartAvg` and `lspPartVar` in milliseconds, scattering ±. — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **Flight.** `flyGravity_S` — triplet in cm/ms² world-axis X, Y, Zwithout the choice of coordinate system. `flyCollDet_B`: 0 — without collisions, 1 to slow down and reflect, 2 to accelerate and reflect, 3 to stop, 4 to remove. — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **particle-like.**
  - `visName_S` — texture.
  - `visOrientation_S`: NONE — always face to camera; VELO and VELO3D - stretched out in speed.
  - `visTexAniFPS` — frames per second for animated texture with frames `_A0`, `_A1`…
  - `visTexColorStart_S`  `visTexColorEnd_S` is the RGB multiplier from 0 to Q 255; 255 255 255 texture-free. Color goes from the beginning to the end linearly.
  - `visSizeStart_S` — centimetre.  NONE is X and Y, otherwise the second value goes along the flight.
  - `visSizeEndScale` — the size multiplier at the end of life, grows linearly.
  - `visAlphaFunc_S`: NONE, BLEND, ADD or MUL.
  - `visAlphaStart` and `visAlphaEnd`, from 0 to 255.

  — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **Trace and tags.** The track is switched on `trlFadeSpeed > 0`; width of `trlWidth` - in centimeters. The tags (`mrk*`) remain on the geometry when colliding if `flyCollDet_B ≠ 0`. — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles)
- **Others.** `useEmittersFOR` — the particles move with the emitter. `timeStartEnd_S` — hours when the effect is visible, for example, only at night. `m_bIsAmbientPFX` — ambient effect, the player can turn it off in the settings (gothic.ini). — [OpenGothic wiki](https://github.com/Try/OpenGothic/wiki/Particles); [Gothic Modding Community: first-effect.md](https://github.com/Sefaris/gothic-modding-wiki/blob/HEAD/docs/modding-basics-daedalus/first-effect.md)
- **Assembly of effects.** The effects are not collected through `Gothic.src`and through a separate `ParticleFX.src` (`_intern\ParticleFx.d`, `Pfx\PfxInstEngine.d`, `Pfx\PfxInst.d`, `Pfx\PfxInstMagic.d`). Modder files at the end of the list. — [first-effect.md](https://github.com/Sefaris/gothic-modding-wiki/blob/HEAD/docs/modding-basics-daedalus/first-effect.md); [GothicFreeAim wiki](https://github.com/szapp/GothicFreeAim/wiki/Installation-Steps-for-Gothic-2/bc8e175ae03566cf1cae26e0dd5b392afc4cbd1a)

**How OpenGothic counts a particle** (fork):
- **Movement.** Each frame of `pos += dir*dt; dir += flyGravity*dt`, where `dt` is in milliseconds. This confirms the units of cm/ms and cm/ms². — [pfxbucket.cpp, tick, strap. ~456–461](../../Jivat/common/graphics/pfx/pfxbucket.cpp)
- **Lifetime** stored in `uint16_t`: more 65 535 ms (~65 s) can not be written, the value will overflow. — [pfxbucket.cpp, init, strap. ~275](../../Jivat/common/graphics/pfx/pfxbucket.cpp)
- **Scattering** `randf(base,var)` uniform `base ± var`. — [pfxbucket.cpp, strap. 263–264](../../Jivat/common/graphics/pfx/pfxbucket.cpp)
- **Direction DIR.** The course is considered as `head = 90 + dirAngleHead ± Var`, the rise is as `elev = dirAngleElev ± Var`. vector: `(cos e·cos h, sin e, cos e·sin h)`. At `dirFOR_S = OBJECT` it rotates the axes of the emitter, at WORLD (default) it does not. Huck: If `dirAngleHeadVar` or `dirAngleElevVar` ≥ 180The scattering is zeroed out so (done for the sake of it STARGATE_PARTICLES). — [pfxbucket.cpp, strap. 374–404](../../Jivat/common/graphics/pfx/pfxbucket.cpp); default — [particlefx.cpp, strap. 28](../../Jivat/common/graphics/pfx/particlefx.cpp)
- **Speed.** The vector of direction is normalized and multiplied by `velAvg ± velVar`. — [pfxbucket.cpp, strap. ~432–436](../../Jivat/common/graphics/pfx/pfxbucket.cpp)
- **Keys to release.** The index of the key is considered as `fps*time/1000`. In `smooth`, the value is interpolated linearly, otherwise the nearest key is taken. At `loop`, the index is modulose. For `ppsFPS ≤ 0` is substituted 1. — [particlefx.cpp, fetchScaleKey, strap. 292–315; strap. 45](../../Jivat/common/graphics/pfx/particlefx.cpp)
- **Color, size and alpha for life.** Colour `= start·(1−a) + end·a`. Scope `= 1·(1−a) + a·visSizeEndScale`. Alpha takes `visAlphaStart/255` and `visAlphaEnd/255` with smooth appearance and disappearance on the first and last 10 % of life. The author left a comment: in the original particles and with a sharp transition seem to appear a little and fade away. — [pfxbucket.cpp, buildSsbo, strap. 609–655](../../Jivat/common/graphics/pfx/pfxbucket.cpp); [particlefx.cpp, strap. 90–91](../../Jivat/common/graphics/pfx/particlefx.cpp)
- **Mixing regimes.** `NONE` → AlphaTest, `BLEND` → Transparent, `ADD` → AdditiveLight, `MUL` → Multiply. — [parser.cpp, loadAlpha, strap. 44–53](../../Jivat/common/utils/parser.cpp)
  - Transparent: `SrcAlpha / OneMinusSrcAlpha`, without depth recording, separate shader `_f`.
  - AdditiveLight: `SrcAlpha / One`; pre-multiplied by alpha.
  - Multiply: `DstColor / SrcColor`, result = 2·src·dst. ADD  MUL is drawn by the shader `_e` (mainEmissive) and no lighting is received.

  — [shaders.cpp, strap. 519–534 and 590–613](../../Jivat/common/graphics/shaders.cpp); [pfxbucket.cpp, strap. 648–660](../../Jivat/common/graphics/pfx/pfxbucket.cpp)
- **Read but unused fields.** `m_bIsAmbientPFX`  `timeStartEnd_S` is loaded ([particlefx.cpp, strap. 106–107](../../Jivat/common/graphics/pfx/particlefx.cpp)), but `common/` searched for no other accesses. `flockMode`  `flockStrength` is recorded in script parsing ([definitiontypes.cpp, strap. 129–131](../../Jivat/common/game/definitions/definitiontypes.cpp)), but is not portable in `ParticleFx`. Previous articleThe wind demolition (`flock_mode=WIND`) engine reads but does not apply. — [harbour-motion README](../../reports/content/remaster/harbour-motion/README.md)
- **Distribution by form** (`shpDistribType` and `shpDistribWalkSpeed`) in OpenGothic marked TODOthat is WALK not implemented. — [pfxbucket.cpp, strap. ~279](../../Jivat/common/graphics/pfx/pfxbucket.cpp)

### Inferences
- **Number of living particles** radiator ≈ `ppsValue × множитель ключа × lspPartAvg/1000`.  `LIGHTSMOKE` is 5 × 8 = 40,  `FIRE_SMOKE` — 10 × 5,5 = 55 (calculation).
- **The height of the column without gravity** ≈ `velAvg × lspPartAvg`.  `FIRE_SMOKE` and `LIGHTSMOKE` have 0,04 cm/ms speed, i.e. 40 cm/s. For 5,5, the pole rises to 2,2 m, for 8 c - to 3,2 m (calculation).
- **Gravity in recipes stronger than it seems.** `flyGravity_S = "0 0.0001 0"` — it 1 m/s² upward. In the wiki recipe, the rise for 2,5 with from "gravity" ≈ ½·1·2,5² ≈ 3,1 m a from the initial speed 0,02 cm / ms - total 0,5 m. The signed a little "up in" fact the main engine of the pole (calculation).
- **Vertical DIR gives a fan, not a cone.** With `dirAngleElev = 90` and `dirAngleElevVar = 20`, the angle of rise lies in 70°–110°, and when passing beyond 90°, the horizontal component changes sign. Together with `dirAngleHeadVar = 50`, particles fly in two opposite sectors along 100°, rather than in a circular cone. The plume from such flattened on one horizontal axis, rotated by the axes of the emitter. It's a formula OpenGothic; does it repeat ZenGin, not verified.
- **Wiki recipe in OpenGothic loses spread on course.** There's `dirAngleHeadVar = 180`, and the OpenGothic hack zeroes out that scatter. For a circular cone in OpenGothic, you must set 179 (output from the code).
- **Animation footage.**  `visTexAniFPS` is likely to only affect textures with the `_A0` suffix, for example `SMK_16BIT_A0.TGA`.  `FIRESMOKE.TGA` has no suffix, and in `FIRE_SMOKE` the `vistexanifps = 5` string probably does nothing. It's a guess on the naming agreement, untested.

### Gaps
- As the original ZenGin (zCParticleFX, DX7) counts alpha (linear, whether there is the same substrate 10 %), whether BLEND particles illuminate and how WALK behaves is not confirmed by primary sources.  ZenGin source is not found, only the words of the author of OpenGothic (section 5).
-  `flockMode = "WIND"` (How ZenGin Mixes Force and Wind) Documentation Not Found.

## 2. How the original Gothic II scripts make smoke and whether the game has pipes

### Takeaway
In Gothic II, all "household" smokes are copies of one pattern: a dot or a circle  90° ±20°, 40 cm/s, life 3–8 s, gray 140–150 → white, `BLEND`. They differ in size, particle growth and texture. No smoke from pipes in standard PFX. In the port, according to the project census, there are no pipes on the roofs: fires of fire smoke inside houses (`FIRE_SMOKE`).

### Cited Findings
The values below - from [PfxInst.d Gothic II](https://github.com/auronen/Gothic-2-localization/blob/HEAD/Scripts/System/PFX/PfxInst.d); zero and empty fields are not listed.

- **`FIRE_SMOKE`** (strap. 3859) — fire-smoke.
  - Release: `ppsvalue = 10`, `ppsscalekeys_s = "1.0"`.
  - Form: `shptype_s = "CIRCLE"`, `shpfor_s = "object"`, `shpoffsetvec_s = "0 1 0"`, `shpdistribtype_s = "RAND"`, `shpisvolume = 1`, `shpdim_s = "25"`.
  - Direction: `dirmode_s = "DIR"`, `dirangleheadvar = 50`, `dirangleelev = 90`, `dirangleelevvar = 20`, `velavg = 0.04`.
  - Life: `lsppartavg = 5500`, `lsppartvar = 400`.
  - Type: `visname_s = "FIRESMOKE.TGA"`, `vistexisquadpoly = 1`, `vistexanifps = 5`, `vistexcolorstart_s = "140 140 140"`, `vistexcolorend_s = "255 255 255"`, `vissizestart_s = "20 20"`, `vissizeendscale = 2`, `visalphafunc_s = "BLEND"`, `visalphastart = 150`. `visalphaend` it's not set, that is 0.
  - `flygravity_s = "0 0 0"`, `visorientation_s = "NONE"`.
  - Before the incident are German comments developers: `FIRE_SMOKE` is still the same as `LIGHTSMOKE`, and for smoke fire is proposed `SMK_FIRE.TGA`.
- **`TORCH_SMOKE`** (strap. 3933) — torch-fire.
  - Release: `ppsvalue = 8`, `"0.2 1 0.4 2 0.6 2.4 1.2 3 0.5"` keys at `ppsfps = 4`, smoothly, in a circle. The output pulses from 1,6 to 24 particles per second.
  - Form: `POINT`, `shpdim_s = "10"`.
  - Direction: 90 ±20 rise, course ±50, `velavg = 0.04`.
  - Life: 3000 ±400.
  - View `SMK_FIRE.TGA`, color 150 → 255, size `"5 5"` ×5, `BLEND`, `visalphastart = 80`.
- **`LIGHTSMOKE`** (strap. 4450) — "smoke".
  - Release: `ppsvalue = 5`.
  - Form: `POINT`, `shpdim_s = "10"`, `shpoffsetvec_s = "0 1 0"`.
  - Direction: `dirfor_s = "object"`, 90 ±20 rise, course ±50, `velavg = 0.04`.
  - Life: 8000 ±400.
  - View: **`visname_s = "GROUNDFOG.TGA"`**, no animation, color 150 → 255, size `"10 10"`, **`vissizeendscale = 30`**, `BLEND`, `visalphastart = 255`.
  - **`flockmode = "WIND"`, `flockstrength = 0.05`.**
- **`WATERVAPOUR`** (strap. 4411) — pair.
  - Release: `ppsvalue = 20`.
  - Form: `CIRCLE`, `shpdim_s = "10"`.
  - Speed: `velavg = 0.04`, `velvar = 0.01`.
  - Life: 2000 ±400.
  - View: **`SMK_16BIT_A0.TGA`** - animated, 5 frames / s, in a circle. Color 150 → 255, size `"10 10"` ×2, `BLEND`, `visalphastart = 255`, `visorientation_s = "NONE"`.
- **`MAGICPOTIONSMOKE`** (strap. 4491).
  - Release: 5 particles/s. Form: `CIRCLE` 15.
  - Life: 5500. View: `SMK_16BIT_A0.TGA`, size `"2 2"` ×30, `BLEND`, α 150.
  - Comment: Also a copy for now `LIGHTSMOKE`.
- **`PSILAB_SMOKE`** (strap. 2966).
  - Life: 4000. View: `LABSMOKE.TGA`, size `"10 10"` ×10, **`ADD`**, α 70.
  - The only "household" smoke with additive mixing: glowing smoke of the laboratory.
- **`GreenSmoke`** (strap. 3973).
  - Release: 1 particle/s with keys `"0.1 0.2 0.1 0 0.3 0.2"`. Form: `CIRCLE` 200.
  - Speed: `velavg = 0.02`. Life: 8000.
  - View: `GREENSMOKE.TGA`, size 2 ×40, `BLEND`, α 150.
- **`AMBIENTFOG`** (strap. 4011).
  - Release 20 particle/s x key 5 = 100 particle.
  - Form: `SPHERE` 2000 cm, in volume.
  - Speed: 0,02. Life: 8000.
  - View: `SMK_16BIT_A0.TGA`, size `"400 400"` ×3, `BLEND`, α 200.
- **`SMOKE1`** ([PfxInstMagic.d, strap. 10293](https://github.com/auronen/Gothic-2-localization/blob/HEAD/Scripts/System/PFX/PfxInstMagic.d#L10293)) — magic poof, "not household smoke.
  - Form: `BOX` 50×50×50, `shpfor_s = "world"`.
  - Release keys and shapes pulse.
  - Life: 800 ±200. Gravity `"0 0.001 0"`that is 10 m/s² upward.
  - View: `PUFF5.TGA`, size `"10 20"` ×10, **`MUL`**.
- **Textures of household smoke**,  `visname_s` by file: `FIRESMOKE.TGA` (fire, lava, and everything `GROUNDFOG*`), `SMK_FIRE.TGA`, `SMK_16BIT_A0.TGA`, `GROUNDFOG.TGA`, `LABSMOKE.TGA`, `GREENSMOKE.TGA`, `PUFF5.TGA`. — [PfxInst.d](https://github.com/auronen/Gothic-2-localization/blob/HEAD/Scripts/System/PFX/PfxInst.d)
- **`flockmode = "WIND"`**  14 has `LIGHTSMOKE` (0,05), `LEAVES` (0,5), `BUTTERFLY`, `BUTTERFLY_2`, `FOCUS_HIGHLIGHT2`and everyone else `GROUNDFOG*_OUTDOOR_*` and `GROUNDFOGNIGHT_OUTDOOR_*` (0,01–0,025). — [PfxInst.d](https://github.com/auronen/Gothic-2-localization/blob/HEAD/Scripts/System/PFX/PfxInst.d)
- **`m_bIsAmbientPFX = 1`**  26 instances. Among them are `GROUNDFOG*`, `LAVAFOG_*`, `LEAVES`, `BUTTERFLY*`, `WOOD_LIGHT*`, `PFX_WATERLIGHT`, `DRAGONLOCATION_*`. Fire smokes, torches and `LIGHTSMOKE` this flag is not there. **`timeStartEnd_S`**  `GROUNDFOGNIGHT_OUTDOOR_*` (`"23 9"` is a fog at night), `ICE_BLINK_*` (`"11 16"`), `PFX_WATERSPLASH_SEA` (`"8 18"`). — [PfxInst.d](https://github.com/auronen/Gothic-2-localization/blob/HEAD/Scripts/System/PFX/PfxInst.d)
- **Gothic I** it also has `LightSmoke` and `SMOKE1` ( `PFX.d` and `PfxMagic.d`), meaning the template has moved from the first part. — [gothic-1-community-patch PFX.d](https://github.com/AmProsius/gothic-1-community-patch/blob/HEAD/scriptbase/_work/Data/Scripts/System/PFX/PFX.d)
- **Pipes in the port of Khorinis.** According to the project census (port, NEWWORLD) there are no pipes on the roofs: over all 17 hearths and furnaces of the quarter, immediately the roof in 1,6–4,3 m. 13 fires smoke inside houses (`FIRE_SMOKE`), nine `OC_LOB_LIGHTER_HUGE3` roasters burn around the clock. — [harbour-motion intent.md](../../reports/content/remaster/harbour-motion/intent.md), [README](../../reports/content/remaster/harbour-motion/README.md)

### Inferences
- **The developers did not make a separate "smoke at a distance".** All household smokes - copy-paste `LIGHTSMOKE` (as it is said directly in the comments of the script), calculated on the view from 2–5 m. Hence the conclusion of the project: with 11–15 m, `LIGHTSMOKE` is almost invisible, and `FIRE_SMOKE` is not visible at all.
- **Smoke keeps two things away:** light windshift (`flock WIND` 0,01–0,05) and animated texture `SMK_16BIT_A0`.

### Gaps
- Whether there are smoke pipes elsewhere in Gothic II /Crow Nights (upper quarter, Onara Farm, Yarkendar), not checked. The draft census covers only the port. No reliable source of "no smoke pipes in G2 " found.
- Direct descriptions of textures (size, frames `SMK_16BIT_A0…An`, alpha channel) in open sources have not been found. They should be watched in `Textures.vdf` games.

## 3.  Gothic Modder Community Knowledge of Smoke

### Takeaway
In the open access there is essentially one detailed smoke recipe - the Gothic Modding Community: `BLEND`, large `visSizeEndScale`, `visAlphaEnd = 0`, slow speed and light lifting "gravity". Discussions of pipes and smoke from Returning, L'Hiver, Odyssey and Chronicles of Myrtana were not found.

### Cited Findings
- **Recipe "Simple Smoke"** textbook GMC.
  - Release: `ppsValue = 30`, `ppsScaleKeys_S = "1"`, `ppsIsLooping = 1`.
  - Form: `shpType_S = "POINT"`, `shpFOR_S = "OBJECT"`.
  - Direction: `dirMode_S = "DIR"`, `dirFOR_S = "OBJECT"`, `dirAngleElev = 90`, `dirAngleElevVar = 15`, `dirAngleHeadVar = 180`, `velAvg = 0.02`, `velVar = 0.01`.
  - Life: `lspPartAvg = 2500`, `lspPartVar = 500`. Wake up: `flyGravity_S = "0 0.0001 0"`.
  - View: `visName_S = "SMOKE1.TGA"`, `visOrientation_S = "NONE"`, `"150 150 150"` → `"80 80 80"` (darkens towards the end), size `"10 10"`, `visSizeEndScale = 5`, `visAlphaFunc_S = "BLEND"`, `visAlphaStart = 180`, `visAlphaEnd = 0`.

  — [first-effect.md (Gothic Modding Community)](https://github.com/Sefaris/gothic-modding-wiki/blob/HEAD/docs/modding-basics-daedalus/first-effect.md)
- **Summary of the same textbook.**
  - Smoke: BLEND, big `visSizeEndScale`, `visAlphaEnd = 0`.
  - Fire: ADD, animated texture, short life.
  - Modes: BLEND - for smoke, fog, dust; ADD — for fire, sparks, magic; MUL — shadow-and-black.

  — [first-effect.md](https://github.com/Sefaris/gothic-modding-wiki/blob/HEAD/docs/modding-basics-daedalus/first-effect.md)
- **Book-to-book rakes.**
  - More `ppsValue` - More load.
  - `flyCollDet_B` multi-particle CPU; the most expensive combination is with `useEmittersFOR = 1`.
  - `ppsCreateEm_S` creates a new emitter for each particle.
  - If you don’t see any effect, check `visAlphaStart > 0` if the `visSizeStart_S` is too small and if there is texture.
  - Effects with `m_bIsAmbientPFX = 1` player can turn off.

  — [first-effect.md](https://github.com/Sefaris/gothic-modding-wiki/blob/HEAD/docs/modding-basics-daedalus/first-effect.md)
- **New PFX Modders Added to a Separate File**  `PFX.src` or `ParticleFX.src` (example: `PfxInstGFA_G2.d` in Q GothicFreeAim). — [GothicFreeAim wiki](https://github.com/szapp/GothicFreeAim/wiki/Installation-Steps-for-Gothic-2/bc8e175ae03566cf1cae26e0dd5b392afc4cbd1a)
- **Unofficial G2NR Update and Polish Scripts**  `PfxInst.d` and `PfxInstMagic.d` are the same `DRAGON_BREATH_SMOKE`, `TORCH_SMOKE`, `SMOKE1`. A separate "smoke from the pipes" search code GitHub did not find `gh search code "C_PARTICLEFX" "SMOKE"`: [g2nr_unofficial_update](https://github.com/dosinabox/g2nr_unofficial_update), [G2MDK-PolishScripts](https://github.com/Fabiosek/G2MDK-PolishScripts)
- **Gothic II Remaster on Nexus** states reworked and augmented scripts of particles, sounds and visual effects. No details on the smoke on the page are visible (from the search snippet). — [Nexus Gothic 2 mod 46](https://www.nexusmods.com/gothic2/mods/46)

### Inferences
-  GMC recipe with a darkening color to the end (150 → 80) is closer to what the project measured – the color is "darker than the sky". Original smokes, on the contrary, lighten from 140–150 to 255. In the bright sky, such smoke dissolves.
- The GMC (30 particles/s, 2,5 s, 10 → 50 cm) are smoke near the fire, visible from the vicinity. To smoke pipes read with 15–50 m, they need to scale: longer life, larger particle, darker color.

### Gaps
-  World of Gothic, Returning, L'Hiver, Odyssey and Chronicles of Myrtana (Archolos) search found no threads or configs about pipe smoke. Whether there are pipes with smoke and what their parameters are unknown. You can unpack the `.mod` of these mods and make grep by `PfxInst*.d` or compiled `ParticleFX.dat`.
-  gothic-modding-community.github.io website did not open directly. The citations are taken from the source of the GitHub (Sefaris/gothic-modding-wiki), which appears to be the wiki.

## 4. How remasters and game mods of the same era added smoke from pipes

### Takeaway
The typical path in the Morrowind and Skyrim mods is as follows: put pipe mixes on the roofs and attach a ready-made smoke emitter to them. Where there is no pipe, smoke is let out of the opening (in the roof Skyrim). Some modes make vanilla smoke quieter and clearer or make it respond to wind and weather. OpenMW it "gives soft particles" in depth. I didn’t find any solutions for the night.

### Cited Findings
- **OpenMW, soft-particle.** Included via `soft particles = true` in `[Shaders]` and automatically applied to all particle systems. Documentation gives examples: steam over a hot spring and low fog in dungeons. `size` (default 45) sets the softness of the transition, more value - softer edge. `falloff` it dampens the geometry when the camera comes close; `falloffDepth` default 300 units. — [OpenMW docs: Custom Shader Effects](https://openmw.readthedocs.io/en/latest/reference/modding/custom-shader-effects.html)
- **OpenMW, particle-colored.** Due to the error in `NiParticleColorModifier`, the smoke-like particles in `furn_6th_ashstatue` were noticeably denser than in the original Morrowind, where the effect is thinner. This is an example of how the engine port changes the way smoke is produced. — [OpenMW issue #3676](https://gitlab.com/OpenMW/openmw/-/issues/3676)
- **Morrowind: Subtle Smoke (wazabear)** makes many smoke effects 'calmer "and softer for the eyes'". There are no technical details on the page. — [modding-openmw.com: Subtle Smoke](https://modding-openmw.com/mods/subtle-smoke)
- **Morrowind: OpenMW Dynamic Candle Smoke** hung smoke on candles, generating VFX objects scripted, without ESP. — [modding-openmw.com](https://modding-openmw.com/mods/openmw-dynamic-candle-smoke)
- **Morrowind: chimneys** (Nexus 45766) add pipe-mix. Does the mod give smoke, the page does not say (from the snippet). — [Nexus Morrowind 45766](https://www.nexusmods.com/morrowind/mods/45766)
- **Skyrim SE, fashion 78495.** Vanilla smoke responds to wind direction and strength, and therefore to weather. Smoke brightness adjusts via ENB particle intensity (Search Snippet; Nexus gave 403). — [Nexus Skyrim SE 78495](https://nexusmods.com/skyrimspecialedition/mods/78495)
- **Skyrim SE, fashion 84271.** Adds smoke pipes to vanilla farms and pipe to Solitude homes. At the houses of Vaitran with a hearth, smoke comes from the opening in the roof (according to the snippet). — [Nexus Skyrim SE 84271](https://nexusmods.com/skyrimspecialedition/mods/84271)
- **Skyrim SE, Farmhouse Chimney (8766).** Added option of pipe mix without smoke, so that the smoke can be selected separately from (the snippet). — [Nexus Skyrim SE 8766](https://nexusmods.com/skyrimspecialedition/mods/8766)
- **Skyrim, fashion 58424.** Reverse direction: makes the smoke of most fire sources transparent (snippet). — [Nexus Skyrim 58424](https://www.nexusmods.com/skyrim/mods/58424)
- **Skyrim, fashion 113228.** High-resolution smoke, coal and ash retexture with options for weak (PCs snippet). — [Nexus Skyrim 113228](https://www.nexusmods.com/skyrim/mods/113228)
- **GD3D11** (DX11- Gothic)renderer: Search found no soft particles or smoke edits. The particle notes found only mention the translation of rain particles to compute shaders. — [GD3D11](https://github.com/degenerated1123/GD3D11)

### Inferences
- **Vaitran's decision coincides with the draft decision.** Smoke from the roof opening instead of a new pipe is the choice of the project for the port huts without pipes.
- **Vanilla smoke fashions** it is more likely to be quieter (Subtle Smoke, 58424) than louder. The reason is not overloaded: visibility is better to get shape and color (dark pillar, wind), and not opacity and the number of particles.
- **Soft particles in depth** (OpenMW `soft_effect`) — standard reception against sharp edges of smoke on the roof and walls. It is not present in OpenGothic (section 5), and it could hide the line where the plume is cut by the skate.

### Gaps
- I didn't find how Oblivion mods added smoke from pipes.
- Technical details of the Skyrim and Morrowind (NIF emitters, particle lighting flags, night) could not be obtained: Nexus gives the best of the modes 403. The information above - from the snippets of search.
- I have not found a fashion that separately changes the smoke at (night light from the hearth, glowing bottom of the pole).

## 5.  OpenGothic features: soft particles, lighting, mixing, wind, differences from the original

### Takeaway
In OpenGothic, `BLEND` particles are illuminated by the sun through the Henyi-Greenstein phase function, by the sun’s shadows and by the surrounding light. Therefore, during the day against the sun, dense smoke becomes gray-blue, and at night - dark gray. `ADD` and `MUL` is not illuminated. No soft particles. Particle wind, clock mode and ambience flag not working. `MUL` (`SMOKE1`) black-sketch. Magical fog on the emitter is not implemented.

### Cited Findings
- **Particle illumination BLEND.** They're drawn in a straight passage (`mainForward`): `color = albedo × diffuseLight(alpha) × exposure`. For particles (`T_PFX`), the light of the sun is taken by the phase function `henyeyGreenstein(-dot(view, sunDir), a*0.63)`, where `a` is the alpha particle. The shadow of the sun, `calcShadow`, `scene.ambient` and `NightAmbient`. — [main.frag, strap. 105–130 and 443–458](../../Jivat/shader/materials/main.frag)
- **No soft particles.**  `mainForward` does not have a depth sample of the scene. The depth buffer is only read in `mainGhost`. — [main.frag, strap. 443–510](../../Jivat/shader/materials/main.frag)
- **Author's words OpenGothic (Try) in issue #906.** The game tunes the particles as alpha-blended, so in OpenGothic they get shadow from the mountain and depend on the direction of light. At night, they are closer to the original DX7, but the 1:1 will not match. The short quote is "they do receive shadowing, from the mountain and affected by light direction". — [OpenGothic issue #906](https://github.com/Try/OpenGothic/issues/906)
- **Issue #871.** Magical fog around objects – a system of particles with a mesh emitter. It was not implemented due to doubts in performance: particles are considered on CPU, and with a long range of viewing, there are many of them. Ibid.: the lights of the world have no units of brightness, and the render bypasses the exposure of the hackami. — [OpenGothic issue #871](https://github.com/Try/OpenGothic/issues/871)
- **Ready PFX in the port, project measurements.**
  - `LIGHTSMOKE` with 11–15 m is almost invisible: gray haze behind the skate. `FIRE_SMOKE` with 15 m not visible at all. At night, the smoke is dark gray and does not glow.
  - `SMOKE1` (`MUL`) the engine draws with opaque black rectangles.
  - During the day, the dense smoke converges to gray-blue, RGB ≈ 50–60, 55–75, 55–95, and this is almost the brightness of the sky. The rise in the number of emitters from 13 to 40 has raised the contrast to the sky from only +5 to +7,5 levels.
  - Conclusions for your PFX: gray 60–90 instead 150 → 255; particle growth 4–6 times instead of 30; life is more than 8.
  - The turn of the `LIGHTSMOKE` emitter (he has `dirFOR = object`) tilts the plume in the wind of the world.

  — [harbour-motion README, section "](../../reports/content/remaster/harbour-motion/README.md)
- ** PFX without reassembling programs.** The project already has a mechanism `particles.d/*.json`: his effect inherits `base` and redefines the original fields `C_PARTICLEFX` via `set`. Bench tested for `OWN_VOB_LAYER_SMOKE` from `FIRE_SMOKE`. — [docs/world-detail-plan.md, D2b](../../docs/world-detail-plan.md)
- **Mixing modes and size in OpenGothic** — section 1: `BLEND` = SrcAlpha/1−SrcAlpha; `ADD` = SrcAlpha/One, lightless; `MUL` = DstColor/SrcColor, lightless. — [shaders.cpp](../../Jivat/common/graphics/shaders.cpp)

### Inferences
- **Why is the night smoke in OpenGothic dark, but the original probably not.** If, as Try, DX7 original did not illuminate the BLEND particles with the sun, the original smoke remained "texture × visTexColor" at night, meaning light gray. In OpenGothic, he drowns in the nighttime ambient light. This is a guess: there is no direct confirmation of ZenGin behavior.
- **How to read smoke at night get in the OpenGothic** (project options, not verified):
  - noticeable smoke at night - illumination from below: a separate weak `ADD` layer at the opening, the "light of the hearth";
  - or assume that at night the smoke is almost invisible, as in life.
- **No soft particles** the edge of the plume cuts against the roof and the skate. Giving birth to particles is just above the opening or make them small at the base (`visSizeStart` small, height ×4–6), so that the intersection with the roof was imperceptible.
- **Demolition by wind** (`flockMode WIND`) does not work, so the smoke is wind-induced by the tilt of the emitter (`dirFOR_S = OBJECT` + rotation vob) or a small horizontal component `flyGravity_S`. Gravity is set in the world axes and equally demolishes all emitters output (from the code and wiki).

### Gaps
- Whether the code of particles and shader in the upstream `Try/OpenGothic` from the fork of the project, not checked.
- Others issue OpenGothic the smoke is different from the original, the search for the (`smoke`, `particle`) found no. There's only one #906 (particle illumination) and #871 (magic mist).
