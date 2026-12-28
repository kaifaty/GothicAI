# Ribbon in the game

2026-11-11. Step 2 path from [parsing](quality.md#what-do-i-suggest). The user took the form of [hairstyle](groom.md) and [beard](beard.md) in Cycles and said, Yes, "put it in the game.". Here - how strands get into the engine and what are drawn.

## Goal

The hairstyle and beard of the hero in the game are the same hairs as in the Cycles standard: each hair is a tape turned to the camera, in a general G buffer, with lamp light, hair glare and baked self-shading. Reception – the user’s eye on frames and clips at three lights next to the render Cycles. Limiter – frame price (`scripts/perf.sh face`), step 3.

## What's taken from others

Numbers and sources in [parsing](quality.md#as-done-in-games-and-in-unreal). It's important to tapes:
- **The tape is not thinner than a pixel, the coating is the share of hair in it.**  0,08 mm hair from half a meter is the sixth part of the pixel. Frostbite and idTech will strip such strands with its compute pass; we draw a pixel-wide tape and cut it with hashed alpha under it TAA.
- **Levels of detail - by strand count** (idTech): the strands are randomly placed, the beginning of the list is taken, the remaining strands are thicker.
- **Self-shading baked** (idTech): "Without good self-shading, hair cannot be read".

## Implementation

**Exports** — [`groom_export.py`](../../../scripts/content/npc/hair/groom_export.py), numpy. Entrance - strands `groom.py` and `beard.py` and the head frame, which writes the export of the head (`head.frame.json`). The engine only draws, so everything counts here:
- **Account.** Long hair mixed, first 40 thousand taken from 80, each twice as wide. Hair – 16 points, short – 6, beard – 8, bristles — 3.
- **Normal hairstyle surface** at each point: against the gradient of blurred density of hair and head. The light considers hair as the surface of a hairstyle.
- **Self-shading**: how much light reaches the point through the hair above it. Five rays come from the point - normal and 40° to the side - and count the hair on the way. The grid density is not suitable for this: a millimeter of combed hair already delays half of the light.
- **Colour** — hair Ramp (`hair_ramp.png`): The game takes the color of the strand by its shade.

 `head.groom` file: Groups of strands with one number of dots; on the 32 point of the byte - place, direction of the strand, half-width, normal, light and shade.

**Engine.**
- `characters.json` receiver `"groom": "hero/head.groom"`. The loader ([`groommesh.cpp`](../../../Jivat/common/graphics/mesh/groommesh.cpp)) makes two vertices from each point in one place and puts whole strands into the 64 vertices. The head grid is not suitable for this: it has a limit of 65 thousand vertices.
- A ridge is a separate object on the head bone (`MdlVisual::groom`), without physics and without tracing structures.
- Material – `materials.json` recording with `"strand": true` ( `BK_STRAND`), `albedo` – ramp.
- **Top shader** (`strandRibbon`, [`vertex_process.glsl`](../../../Jivat/shader/materials/vertex_process.glsl)) he draws two vertices across the strand at right angles to the eye. Width is not less than a pixel at this depth, the coating is the fraction of the hair in it.
- **Fragmented shader** ([`main.frag`](../../../Jivat/shader/materials/main.frag)) it takes color from the ramp, it cuts with hashed alpha. In the G buffer are normal hairstyle surface, bit hair, angle of strand and baked light (`orm.r`). The direction of the strand is taken by derivatives: along the tape, the coordinate "edge" does not change.
- **Light**: hair-flare ([stepping-step 3–4](README.md#34-steps-how-to-do-it)); baked light multiplies the sun, lamps and sky (`hairShade`).
- **Shadows.** The hair is thinner than the texel of the shadow map, so the shadow casts the fraction of strands selected by a random number of strands, tapes with a width of 2 mm, turned to light. The gateway (HiZ) is not covered by any strands.
- `JIVAT_GROOM_SHARE=0.25` — a quarter of strands four times wider: for measuring the price and distant heads.

Turn off: Remove `groom` from `characters.json`.

## Testing 1

Head of 3a hero without cards and without beard shell, with a map of skin without a drawn beard; content git: `~/.local/share/gothic-ai/content-tests/hero-head-3a-strands1`. Test setup [`hair-light.bench`](../../../scripts/bench/hair-light.bench), Ryzen, 1920×1080, VSM. Clips outside git: `~/.local/share/gothic-ai/remaster/npc-hair/strands/r1/`, next to cards — `strands/compare/*-cards-vs-strands.mp4`.

![Torch, sun, candle: three-quarters, large, from the back](strands-3a-ingame.jpg)

![ Cycles benchmark and sun game: three-quarters and from the back](strands-3a-vs-cycles.jpg)

58 898  40 000 long hair (from 80 597, twice as wide) 6 453 short 6 194 beard and mustache, 6 251 bristles. 747  1,38 million triangles, 23 466 meshlets, 24 MB. Exports count self-shading 3,5 minutes.

What do you see:
- hairstyle, tail, beard, mustache and bristles in the game - hairs, as in the standard: comb, golden strands, dark gaps between curls;
- the light of lamps and the sun falls on the hair, the glare goes along the strands; the candle from the back of the hair glows at the edge;
- in the game, hair is darker and contrasting than the standard: in Cycles, the light is scattered inside the hairstyle, we have this one number (`hairShade`);
- there are no seams and "sweeping" of cards: comparison - in clips `compare/`.

Findings:
- **Line direction sign.** The first sample wrote the direction from the tip to the root; the debugging appearance (`JIVAT_HAIR_DEBUG=1`) showed this immediately: the tail and beard that look down were green. After editing, the color flows correctly and without the inverted spots that the cards had.

![Direction of strands in color: down - purple, up - green, back - blue](strands-3a-direction.jpg)

- **A density grid is not suitable for self-shading.** At the 2,5 mm cell, all hair, except for the knocked out, came out black: the combed hair is denser than the grid allows. Counting the hair above the point gave the upper layer light, the depth – dark.
- **The color of the ramp is not the color Cycles.** In Cycles, three numbers are the pigment of the hair, the light inside the hairstyle makes it lighter. In the game, the ramp is a visible color, so it is lighter and yellower.
- **Haircut shadow on the forehead** when the sun is from above large steps: this is the resolution of the shadow map on the face, the tape in the shadow map with a width of 2 mm.
- **Orange sparks on the face at the candle** and there were cards: these are the shadows of the lamp on the head grid, don't strand.

## Why the face in the game is worse than the render

User question on the pair " Cycles | frame game in the sun". Analysis of the 1 sample and one reshoot (`strands/face1`, the hero is turned to the sun by the team `turn 180`).

![Cycles; play face-to-face; play, sun behind](face-light-3a.jpg)

Brightness in linear lobes (0 – black, 1 – white), approximately in one place of the face:

| Place | Cycles | Game, sunshine in the face | Game, sun behind you |
|---|---|---|---|
| lob | 0,33 | 0,10 | 0,005–0,02 |
| Cheek | 0,10 | 0,04 | 0,015 |
| Eyeglass | bright | 0,008 | 0,005 |

Reasons, from the main:
- **Different lights.**  Cycles is a studio: three lamps on three sides and a flat gray sky, no shadow side. In the frames of the test bench, the sun stood behind the hero, his face was in his own shadow. The merchant next to him in the same shadow is just as dark (0,019). It's a test bench error: he never took his face off in the sun.
- **The shadow in the game is almost black.** In the shadow only the light of the sky (`ambient_light.frag`: `scene.ambient + sky*0.8`) works, there is no light reflected from the earth. Shadow 10–20 times darker than the sun; outside on a clear day, the difference is 5–10 times, and the ground below illuminates the eye sockets and chin. Therefore, in the sun, the sockets are black dips.
- **The shot is generally dark.** Sunlit forehead in the game - 0,4 from the color of the skin map, in Cycles — 1,3. It's the general exposure of the game, not the head.
- **Skin has no material.** In `materials.json`, the head has one color map: the engine considers it matte (Lambert) - no glare, no map of normals with pores. In Cycles, skin has glare (`Specular 0.3`, `Roughness 0.6`) and soft sun with a width of 14°: shadows with a blurred edge. In the game the edge of the shadow is hard and steps.
- **Head darker than body.** In the sun, the neck of the head reflects 0,56 from the neck of the body: (145, 106, 81) vs (189, 139, 96). Hence a dark head on a light neck and a ragged joint. Corrected: [skin](skin.md).
- **Spots on the forehead and cheek** — no strands: without strands they are the same. Discussion is in [skinmark](skin.md#findings).

There is no subsurface scattering in Cycles or the game: it is not the difference.

## Outstanding work

- **Beard doesn't mimic**: strands sit rigidly on the bones of the head. When the hero speaks, the beard and mustache do not move with the lips and jaw.
- Tail doesn't swing; there is no tail lace in the game (in Cycles it is a separate grid).
- The whole rows were worth [1,5–2,6 ms 3080 video card on the head](cost.md) at any distance. Now their number is the size of the head on the screen, and the shadow takes the eighth part: 0,55–0,75 ms at the face, 0,2 ms at 1,2 m, zero at a distance ([level](lod.md)). The user has adopted the default level view.
- On Mac, strands are drawn correctly, but one head takes more than half of the frame rate ([measurement](cost.md#figures-mac)); no video clips on Mac were filmed.
