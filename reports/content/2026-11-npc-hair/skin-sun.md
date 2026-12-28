# Skin of the head in the sun

2026-11-13. [Second-person check in the game](../2026-11-npc-pipeline/likeness.md#in-game-2026-11-13) showed: when the torch the face is read, and in the sun the scalp is pink-purple and shiny, the neck of the body is orange and matte. User: Yes, "let's cut our skin in the sun". Here - analysis of the causes and correction of the skin step [`skin_material.py`](../../../scripts/content/npc/skin_material.py). How the step is arranged in general — [skin-note](skin.md).

![It was and is: a torch, sun in the face, sun above and behind](skin-sun-face2-before-after.jpg)

*The game frames as is, reshot 2026-11-13 after [editing SSAO](../../engine/2026-11-13-ssao-behind-camera/README.md) and without stretching the brightness of the test bench - see. [calculation](#recalculation-at-this-exhibition).*

## Goal and acceptance

The head and neck of the body under the same light can be read by the skin of one person; the sun is not whiter than the other face than the light; there is a glare, but not white stripes. The user's eye receives the sheet "was | became" at three lights. Restrictions that are measured by personnel:

- the cheeks and neck in one light diverge in the proportions of green and blue to red no more than on the 0,07;
- pixels of the face, where both red and green are knocked out, are smaller 1 %. This limiter was empty: in the frame of the game the face does not knock out at all, knocked out his stretching of the brightness of the test bench ([calculation](#recalculation-at-this-exhibition)).

**Copy that 2026-11-13.** On the sheets "Was | become" and [ladder-ladder](#the-roughness-ladder-at-this-exposition), taken by the game frame, the user answered: "Yes, take skin with 0,66" roughness? ", 0,66".

## What is seen and what is measured

Scenario [`npc-head-look.bench`](../../../scripts/bench/npc-head-look.bench), Ryzen, 1920×1080. To it were added shots with the sun in the face in the open market: in the previous shots the sun stood from above and behind, the face was in its own shadow, and the neck was in the light, and it was impossible to compare them.

The reasons are shared by experience: the same head is removed with copies of content, each replaced with one map.

![For reasons: how it happened; glareless; shade body; shade glitter; and the lights are off the map](skin-sun-face2-causes.jpg)

*From above the sun to the face, in the middle the sun from above, from behind, from below the torch. This sheet is taken with the stretching of the brightness of the test bench and before editing SSAO: the differences between the columns are the same as in the game, the absolute brightness and spots in the middle row - no.*

| Reason | What's measured | What does it do with a pull |
|---|---|---|
| **Tint of map.** The step brought the head with the body one brightness, the shade remained from the generator model | open scalp (183, 129, 104), body — (181, 130, 93). The engine recalculates the color of the texture in the albedo nonlinearly (`textureAlbedo`): blue at the head comes out to 17 % more | in the direct sun, the head from a pale pink becomes tanned like a neck; shade of blue in the cheeks 0,53 → 0,45 (neck 0,49) |
| **The light of the concept in the map.** Color removed from generator model along with concept light | head in the card is 1,86 times lighter cheek; after adjusting the brightness it is 1,8 times lighter than the skin of the body (0,49 vs 0,27) | the forehead in the sun was much lighter cheek: in the game frame (227, 185, 157) with the cheeks (127, 82, 68); lightless — (195, 151, 113) |
| **Blind at full strength.**  0,52 skin roughness, and the engine extinguishes the glare of its material from 0,5 to 0,8 | at the peak, the glare adds to the diffuse 11 % red, 21 % green, 35 % blue: the skin turns white. Reflection of the sky in the shadow: the proportion of blue in the cheeks 0,53 → 0,49 without glare | white stripes on the wrinkles of the forehead under the low sun and a white spot on the cheek at the torch |
| **Light engine** — no touch | in the shadow, the light comes only from the sky, it is blue; there is no light reflected from the earth | — |

The glare was the lesser of the reasons: the option "no glare" in the direct sun is almost no different from the original. The main thing is the shade and baked light.

## How other projects solve this

- **Albedo lights are not stored.** The scans it is removed in a separate step: [De-Lighting Tool](https://github.com/Unity-Technologies/DeLightingTool) Unity removes large brightness differences and leaves a small pattern. We have a source – not a scan, and a model of the generator on the drawn concept, but the trouble is the same.
- **Skin glare is weaker than that of other dielectrics.** Epic puts the skin Specular 0,35 — this is 2,8 % reflection in the forehead — and roughness [from 0,4](https://dev.epicgames.com/documentation/unreal-engine/creating-human-skin-in-unreal-engine), in digital people — [two-piece](https://docs.unrealengine.com/4.26/Resources/Showcases/DigitalHumans).
- **The reflection of the environment is blurred by roughness.**  [Filament](https://google.github.io/filament/Filament.html) blur level – `r·(2 − r)`: with 0,57 it is the 0,82 path to complete blur.

## Engine capabilities

-  GGX, reflection of 4 % in the forehead for all dielectrics;  1 glare weight to 0,5 and 0 roughness 0,8 ([`material_brdf.glsl`](../../../Jivat/shader/lighting/material_brdf.glsl)). Body of the original - without recording material: only diffuse.
- The reflection of the sky in ambient light is a mixture of sharp sky and scattered with weight `r²` ([`ambient_light.frag`](../../../Jivat/shader/lighting/ambient_light.frag)): with 0,57 of a sharp sky, 68 % remains, with Filament with the same roughness, the reflection is almost completely blurred. Vertical face reflects the sky at the horizon, the brightest.
- There is no separate skin sign in the G buffer: it is recorded in [step 7 of the engine plan](../2026-11-hero-head/engine-plan.md#7-shaders-of-skin-eyes-and-hair) along with scattering.

Conclusion: in the current light of the engine, the physically true roughness of the skin (0,4–0,55) gives a more glare than that of real skin, and next to the matte body it is read with plastic. While the skin does not have its shader, its roughness is inside the strip, where the engine extinguishes the glare.

## Work completed

All in [`skin_material.py`](../../../scripts/content/npc/skin_material.py), three edits.

1. **Lights off the map.** With open skin removed 75 % brightness difference larger than 12 mm; hues unchanged. Thinner 12 mm - lines of wrinkles, eyelids, bags under the eyes - remains as it is. Forehead now lighter cheek 1,21 times.
2. **Tone through the channels.** The open face gets the color of the skin of the body: both brightness and hue. The magnification is one for the whole head, so the lips, cheeks and shadows retain their difference. The reference zone is wider than the former: forehead, cheeks, nose instead of a strip under the eyes. The bristles painted on the map receive only brightness: with a skin tone, the gray bristles are green.
3. **Roughness of open skin 0,66** instead 0,52. Selected by the 0,52 / 0,60 / 0,66 / 0,72 / 0,90: with 0,60, the white stripes on the forehead are still visible, with 0,72, the face is already matte. Nose and forehead still smoother on 0,05–0,07, lips — 0,38. With the sun in the face, glare now adds 1–5 % to the skin instead of 2–13 %, under sliding light – 3–5 times less than before. The game is re-shot, the same choice: [below](#the-roughness-ladder-at-this-exposition).

![Character Color Map: It Was and Became](skin-sun-face2-maps.jpg)

## What happened

The second person reassembled by the assembler; skin step counts as 44 s The numbers of this table are taken from the frames stretched by the test bench - the correct ones in the section ["Recalculation at this exhibition"](#recalculation-at-this-exhibition).

| What | It was | Stallo | The neck of the body |
|---|---|---|---|
| Sun to face: forehead | (255, 255, 225) | (255, 228, 175) | (255, 214, 150) |
| Sun in the face: knocked out pixels of the face | 2,7 % | 0,3 % | — |
| Sun to face, illuminated skin without broken red: green and blue to red | 0,44 and 0,28 | 0,45 and 0,23 | 0,43–0,45 and 0,19–0,20 |
| Sun from top to back, cheeks in shade: green and blue to red | 0,53 and 0,53 | 0,57–0,60 and 0,42–0,44 | 0,61 and 0,49 |
| Sun from top to back: the pixels of the face | 3,2 % | 0,9 % | — |
| Torch, cheeks: green and blue to red | 0,41 and 0,28–0,30 | 0,43–0,47 and 0,24–0,27 | 0,50 and 0,27 |
| Map: forehead to cheeks in brightness | 1,86 | 1,21 | — |
| Roughness of open skin, median with relief | 0,57 | 0,69 | 0,90 |

Restrictions are fulfilled: the discrepancy of the cheeks and neck is no more than 0,07, the pixels are knocked out less 1 %. The engine exposure adjusts to the frame, so you can only compare the relationship within one frame, and not the brightness between frames.

What do you see:
- in the sun head and neck - one tanned tone, pale pink mask is not;
- brow is light, but with color and wrinkles;
- with the torch went white spot on the cheek of the ear, the glare on the nose and forehead remained soft;
- under the sun from above and behind, the face is still darker and colder than the neck in the light - this is the engine light, see below;
- there are dark spots on the face. Here they were first recorded on the light of the engine — this is wrong: they were drawn by [mistake SSAO](../../engine/2026-11-13-ssao-behind-camera/README.md), they do not depend on the skin and its maps. Corrected the same day; the footage of this note is taken before editing.

## Recalculation at this exhibition

2026-11-13, after the user's question about the frame "the sun above and behind". There were two mistakes in the shooting, both not in the skin.

- **The test bench stretched the brightness.** The overlay test bench by default pulls the frame so that the brightest 2 % becomes almost white (`overlay bright`), and the [`npc-head-look.bench`](../../../scripts/bench/npc-head-look.bench) script does not turn it off. The footage above in this note and in [face-check](../2026-11-npc-pipeline/likeness.md#in-game-2026-11-13) was lighter than the game frame, and the "knocked out" forehead and neck is the work of stretching, not the engine exposure. The script now turns off overlay.
- **Spots on the face in the shadows** draws [mistake SSAO](../../engine/2026-11-13-ssao-behind-camera/README.md), corrected.

Both heads – with cards to skin editing and with current ones – are shot again in the same scenario: game frame, SSAO corrected. Median frame zones 1920×1080.

| What | It was | Stallo | The neck of the body |
|---|---|---|---|
| Sun to face: forehead | (227, 185, 157) | (195, 151, 113) | (104–125, 67–80, 49–57) |
| Sun to face: cheeks | (125–130, 81–84, 67–70) | (119–123, 78–80, 56–57) | same |
| Sun to face, cheeks: green and blue to red | 0,40 and 0,27 | 0,41 and 0,21 | 0,39–0,41 and 0,20–0,22 |
| Sun to face: forehead brighter cheek |  4,9 -fold |  3,5 -fold | — |
| Sun from top to back, cheeks in shade: green and blue to red | 0,56–0,58 and 0,59–0,61 | 0,59 and 0,48 | 0,64 and 0,51 |
| Torch, cheeks: green and blue to red | 0,43–0,52 and 0,33–0,43 | 0,45–0,53 and 0,27–0,34 | 0,50 and 0,29 |
| The pixels of the face knocked out | 0 % | 0 % | — |

What it changes in the conclusions:

- **Shade reduced** — the conclusion is the same and pure frames more precisely: cheeks and neck diverge no more than on 0,05 with all three lights, before the editing of blue cheeks was more on the side 0,04–0,14.
- **The forehead didn't burn out.** In the frame of the game, he did not reach white, either before editing or after. The baked light made it 4,9 times brighter than its cheeks, now in the 3,5. The residue is 1,21 in the map itself and the sunshine from above, to which the forehead is turned more strongly by the cheeks; single-handedly.
- **Numbers of the "table What happened"** about the forehead, neck and pixels knocked out are removed from stretched frames and absolute values are incorrect. The portions of the channels are compressed by stretching equally at the head and neck, the comparison between them remains in force.
- **Roughness 0,66** I was drawn from the stretched frames with the spots SSAO. The ladder reshot the game – [next section](#the-roughness-ladder-at-this-exposition): the choice was confirmed.

## The Roughness Ladder at this Exposition

2026-11-13. The user asked if he could re-shoot the ladder: Yes, "come on.". The roughness of 0,66 was selected from the frames that the test bench stretched in brightness, and with SSAO spots on the face.

Five copies of second-person content. In each step, the skin is counted again with its roughness of open skin: 0,52 / 0,60 / 0,66 / 0,72 / 0,90; everything else. A copy of 0,66 matched the collected head by byte. Each shot with [`npc-head-look.bench`](../../../scripts/bench/npc-head-look.bench) script: game frame, SSAO corrected, Ryzen, 1920×1080.

Two runs of the same content gave the same frames: the average face pixel difference is no more than 0,11 level from 255, pixels with a difference of no more than 4 levels 0,04 %. Therefore, the step is compared to matte straight on pixels. Matte – 0,90: the engine extinguishes the glare of its material completely from 0,8.

![Skin roughness ladder: 0,52, 0,60, 0,66, 0,72, 0,90](skin-sun-face2-ladder.jpg)

*Top down: Sun in the face; sun from above, back, temple; same forehead; torch, cheek to ear. Game footage as is.*

What the glare adds to the skin is the middle zone in linear light, plus the matte frame, red/green/blue:

| What | 0,52 | 0,60 | 0,66 | 0,72 |
|---|---|---|---|---|
| Sun to face: forehead, nose, cheeks, all channels | 2–13 % | 1–8 % | 1–5 % | 0–3 % |
| Sun from top to back: forehead | 33 / 61 / 78 % | 20 / 35 / 44 % | 10 / 18 / 22 % | 4 / 6 / 7 % |
| Sun from top to back: cheeks | 7 / 16 / 27 % | 4 / 8 / 14 % | 2 / 4 / 6 % | 0 / 1 / 2 % |
| Torch: cheeks | 10 / 23 / 34 % | 5 / 11 / 17 % | 2 / 5 / 7 % | 1 / 1 / 2 % |
| Pixels face brighter matte one and a half times and more, the worst of 11 frames | 1,8 % | 1,0 % | 0,4 % | 0,01 % |
| Same thing, double brighter and bigger | 1,0 % | 0,5 % | 0,02 % | 0 % |
| The brightest place to matt, the worst frame |  6,7 -fold |  4,1 -fold |  2,4 -fold |  1,5 -fold |
| Cheeks in the shade: blue to (red neck 0,51; matte 0,45) | 0,51 | 0,51 | 0,48 | 0,45 |
| The cheeks of the torch: blue to (red neck 0,29; matte 0,27) | 0,33 | 0,32 | 0,30 | 0,28 |

What do you see:

- **Under the direct sun in the face steps are almost not different.** Blik adds no more than 13 % to the face area and 0,52; there are no white stripes on the forehead at any step.
- **White gives you a sliding light.** The sun from above and behind touches the forehead and temple, the torch touches the cheek at the ear. With 0,52, there are white spots and stripes on wrinkles, 4–7 times brighter than matte skin.  0,60 is smaller, but still white.
- **Primary 0,66** there is a soft light on the temple of the skin color, on the cheek at the torch - a barely noticeable light stripe. No white.
- **Primary 0,72** there is almost no light, the face is matte, as in 0,90 and as a body.
- **The shade** the step varies slightly: the cheeks diverge from the neck no more than on 0,06 in steps from 0,52 to 0,72; matte 0,90 in the shade - on 0,08 in green. The reflection of the sky adds to the cheeks in the shade of blue, and with a shine they are blue closer to the neck.

 **0,66 remains** is the first step without white, and the skin on it is not yet matte. Previous choice for stretched frames coincided: stretching changed the brightness of the frame, but not the order of steps. The content hasn't changed.

## Head of 3a hero with accepted skin

2026-11-14. After the skin is taken on the second person, the user is asked whether to reassemble the head of the 3a hero: "Yes, reassemble the head of the character". The head of 3a was assembled by 12 on November - before the skin edits and before the shape steps added later.

Reassembled by the assembler as is, one team, with manual 3a (`params-3a.json`, `picks-3a.json`) and ready-made generator models. Previous assembly saved by a copy: `~/.local/share/gothic-ai/mpfb/work/build-backup/hero-3a-20261112`. Both shot with [`npc-head-look.bench`](../../../scripts/bench/npc-head-look.bench) script: game frame, SSAO corrected, body of original.

![ 3a Head: It Was and Became in Three Lights](skin-sun-3a-before-after.jpg)

*On top of the assembly 12 November, bottom of the reassembly. Game footage as is.*

Skin step on 3a: forehead in the card lighter cheek in 1,50 times → 1,14; channelization 1,32 / 1,50 / 1,25; roughness of open skin 0,66, with median relief 0,67.

Green and blue to red, medians of frame areas:

| What | It was | Stallo | The neck of the body |
|---|---|---|---|
| Sun to face: forehead | 0,54 and 0,36 | 0,53 and 0,27 | 0,52 and 0,24 |
| Sun to face: cheeks | 0,38 and 0,23 | 0,43 and 0,22 | same |
| Sun to face: forehead brighter cheek |  1,74 -fold |  1,29 -fold | — |
| Sun from top to back: forehead | 0,43 and 0,41 | 0,59 and 0,49 | 0,65 and 0,49 |
| Sun from top to back: cheeks | 0,41 and 0,41 | 0,53 and 0,43 | same |
| Torch: forehead | 0,35 and 0,24 | 0,45 and 0,27 | 0,50 and 0,29 |
| Torch: cheeks | 0,34 and 0,25 | 0,42 and 0,26 | same |

What you see and what comes out of the limiter:

- **Head and neck in the sun - one tanned tone.** There is no pale pink head above the orange neck, the white forehead has gone.
- **Forehead's in the neck:** the difference is not greater than 0,06 at all three lights 0,22.
- **The cheeks are redder than the neck above the limiter.** In green, they diverge from the neck to 0,09 in the sun, 0,12 in the shade and 0,08 in the torch with the limiter 0,07; was 0,14, 0,24, and 0,15. The 3a concept has cheeks that are more rosy than the forehead, and the step of the skin gives one gain over the whole head and saves the difference of zones. The second person has the cheeks and forehead of the same tone, there is no discrepancy.

Reassembly changes not only the skin - the assembler completely recalculated the head with current steps:

![ 3a similarity sheet: November 12 build and reassembly](skin-sun-3a-likeness.jpg)

*On top of the assembly 12 November, bottom of the reassembly. Columns: concept, model generator, our head in the Cycles. On this sheet, Cycles still draws a map to the skin step; from the same day the leaf [game-play](../2026-11-npc-pipeline/likeness.md#leaf-draws-games-skin-map).*

- **relief.** Forehead folds and nasolabial folds are now in the tops and in the map of normals. The shape measures are the same or slightly better: face points to the concept - median 2,4 → 2,3 mm, nose 2,9 → 2,3 mm.
- **Hair is darker.** The strand color scale is now removed from the concept: its light edge was (175, 125, 70), became the first of its kind (106, 77, 55). On the similarity sheet, the hair is darker and grayer than the concept.
- **Eyes greyer.** The previous iris was painted with a blue texture; the new one comes from the concept and comes out gray-blue.
- **Beard is lighter and less frequent.** In the sun, it is read with light bristles, the concept of the beard is dense and darker. Rare beard marked in the second person.
- **Head slice at the neck** the dark band of the eyebrows was and remained under the ear.

Trying the substitution: reassembled head with the same scale of hair color. Not good - new strands read the scale in their own way, hair and beard come out yellow-red.

## Remaining work

- **Light engine.** In the shadows, the face is illuminated only by the blue sky, there is no light reflected from the earth. It's the light of the whole game: [schedule](../../../docs/graphics-plan.md).
- **Skin shader** ([step 7 of the engine plan](../2026-11-hero-head/engine-plan.md#7-shaders-of-skin-eyes-and-hair)): skin sign, reflection 2,8 % instead of 4 %, blurring of the reflection of the sky in roughness, scattering. With it, roughness can be returned to measured for the skin.
- **Ears** they are red on the map, the overall shade does not bring them down.
- **nose** darker and redder cheek is the color of the concept, it is left behind.
- **Slice of the head** the neck is visible under the ear: the neck — [step 6 of form transfer](../2026-11-npc-pipeline/shape.md#approach).
- Tested on two faces and on the body of the original; hero's body was not tested.
- The head 3a cheeks redder neck over the limiter: the step of the skin reduces the tone with one strengthening of the whole head.
-  Cycles Reconciliation Sheet is drawn with the original color map and has not changed.
- The "for reasons" sheet will not be re-exposed at this exhibition.
- The roughness ladder is removed at noon and at the torch on one face. The low sun of morning and evening and the city lamps at night were not removed.

## Commands

```
W=~/.local/share/gothic-ai/mpfb/work/build/face2
python scripts/content/npc/build_head.py ~/.local/share/gothic-ai/content-sources/npc/face2
TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen JIVAT_CONTENT=$W/content scripts/bench.sh npc-head-look <папка>
```

A comparison option is a copy of `$W/content`, which replaces one card in `materials/head/` (packaging — `texpack`).

Roughness Ladder: Skin step is started as it is started by the collector (team – in `$W/material/log.txt`), with another `ROUGH` and in its folder;  `skin_orm.png` is packed into a copy of the content. Meter and sheet on run folders:

```
python reports/content/2026-11-npc-hair/tools/skin_ladder.py <лист.jpg> --matte 0,90 0,52=<папка> 0,60=<папка> 0,66=<папка> 0,72=<папка> 0,90=<папка>
```

## Log

- 2026-11-13 — parsing and editing. Seven content options are filmed in the game: the original, no glare, with a body tint, both together, a ladder of roughness 0,60 / 0,66 / 0,72. Reasons for waning: map hue, concept light in the map, full-blown glare. Skin step removes light from the map, reduces color with the body through the channels, roughness 0,66. Second person reassembled and removed; waiting for the user's evaluation.
- 2026-11-13 — the user asked about the frame "the sun from above and behind": what a strange face. Dark spots were not the light of the engine, and the error SSAO – the sample behind the camera read from the screen. [Discussion and editing](../../engine/2026-11-13-ssao-behind-camera/README.md).
- 2026-11-13 — recalculation in the present exposure: the test script did not turn off the stretching of the brightness of the test bench. "Was" and "became" reshot the game frame with the corrected SSAO. Shade reduced - confirmed; the forehead in the game did not burn out, the knocked out pixels were stretching.
- 2026-11-13 — the roughness ladder is reshot with the game frame: 0,52 / 0,60 / 0,66 / 0,72 / 0,90 at three lights. White glare gives a sliding light - the sun from above and behind on the forehead and temple, a torch on the cheek;  0,52 and 0,60 it is white, 0,66 leaves the skin color ray, 0,72 face matte. 0,66 confirmed, the content has not changed.
- 2026-11-13 — users took skin with 0,66 roughness: "Yes, 0,66".
- 2026-11-14 —  3a hero's head reassembled by a collector with accepted skin and filmed "was | became a". Head and neck in the sun of the same tone, forehead converged with neck; cheeks redder than neck on 0,08–0,12 green. Together with the skin, the relief, color of hair and eyes, beard changed. Waiting for user evaluations.
